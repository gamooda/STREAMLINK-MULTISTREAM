mod models;
mod native_video;
mod storage;
mod streamlink;
mod vlc;

use crate::models::{normalize_channel_url, nasral_streamers, streamlink_supports, AppSnapshot, ChannelEntry, ChannelMeta};
use crate::native_video::NativeVideo;
use crate::storage::{data_directory, image_data_uri, load_cached_avatar, load_channels, save_cached_avatar, save_channels};
use crate::vlc::VlcPlayer;
use futures_util::stream::{self, StreamExt};
use regex::Regex;
use reqwest::header::{ACCEPT, ACCEPT_LANGUAGE, ORIGIN, REFERER, USER_AGENT};
use reqwest::Client;
use serde_json::{json, Value};
use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use tauri::{AppHandle, Emitter, Manager, State, WebviewWindow};
use tokio::time::sleep;

const USER_AGENT_VALUE: &str = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
const TWITCH_CLIENT_ID: &str = "kimne78kx3ncx6brgo4mv6wki5h1ko";

struct AppState {
    directory: PathBuf,
    install_directory: PathBuf,
    channels: Mutex<Vec<ChannelEntry>>,
    metadata: Mutex<HashMap<String, ChannelMeta>>,
    native_video: Mutex<Option<NativeVideo>>,
    vlc: Mutex<Option<VlcPlayer>>,
    startup_error: Mutex<Option<String>>,
    client: Client,
    session: AtomicU64,
    volume: AtomicU8,
    paused: AtomicBool,
    nasral_running: AtomicBool
}

impl AppState {
    fn new(directory: PathBuf) -> Self {
        let channels = load_channels(&directory);
        let client = Client::builder()
            .user_agent(USER_AGENT_VALUE)
            .timeout(Duration::from_secs(12))
            .redirect(reqwest::redirect::Policy::limited(8))
            .build()
            .unwrap_or_else(|_| Client::new());
        let install_directory = std::env::current_exe().ok().and_then(|path| path.parent().map(PathBuf::from)).unwrap_or_else(|| directory.clone());
        Self {
            directory,
            install_directory,
            channels: Mutex::new(channels),
            metadata: Mutex::new(HashMap::new()),
            native_video: Mutex::new(None),
            vlc: Mutex::new(None),
            startup_error: Mutex::new(None),
            client,
            session: AtomicU64::new(0),
            volume: AtomicU8::new(80),
            paused: AtomicBool::new(false),
            nasral_running: AtomicBool::new(false)
        }
    }

    fn snapshot(&self) -> AppSnapshot {
        AppSnapshot {
            channels: self.channels.lock().unwrap_or_else(|error| error.into_inner()).clone(),
            metadata: self.metadata.lock().unwrap_or_else(|error| error.into_inner()).clone(),
            nasral: nasral_streamers(),
            volume: self.volume.load(Ordering::Acquire)
        }
    }

    fn emit_channel(&self, app: &AppHandle, url: &str) {
        let meta = self.metadata.lock().unwrap_or_else(|error| error.into_inner()).get(url).cloned();
        if let Some(meta) = meta {
            let _ = app.emit("channel-updated", json!({ "url": url, "meta": meta }));
        }
    }

    fn update_metadata(&self, url: &str, mut meta: ChannelMeta) {
        meta.name = crate::models::parse_channel_name(url);
        self.metadata.lock().unwrap_or_else(|error| error.into_inner()).insert(url.to_string(), meta);
    }

    fn is_live(&self, url: &str) -> bool {
        self.metadata.lock().unwrap_or_else(|error| error.into_inner())
            .get(url)
            .map(|meta| meta.status_known && meta.is_live)
            .unwrap_or(false)
    }

    fn resort_channels(&self) {
        let metadata = self.metadata.lock().unwrap_or_else(|error| error.into_inner()).clone();
        let mut channels = self.channels.lock().unwrap_or_else(|error| error.into_inner());
        channels.sort_by_key(|entry| {
            let live = metadata.get(&entry.url).map(|meta| meta.status_known && meta.is_live).unwrap_or(false);
            !live
        });
        let _ = save_channels(&self.directory, &channels);
    }
}

async fn fetch_channel_metadata(state: &AppState, url: &str) -> ChannelMeta {
    let mut meta = ChannelMeta {
        name: crate::models::parse_channel_name(url),
        ..ChannelMeta::default()
    };
    load_cached_avatar(&state.directory, url, &mut meta);
    let host = url::Url::parse(url).ok().and_then(|value| value.host_str().map(str::to_lowercase)).unwrap_or_default();
    if host.contains("twitch.tv") {
        fetch_twitch(&state.client, &state.directory, url, meta).await
    } else if host.contains("kick.com") {
        fetch_kick(&state.client, &state.directory, &state.install_directory, url, meta).await
    } else if streamlink_supports(url) {
        let (live, _) = streamlink::is_live(&state.install_directory, url).await;
        meta.status_known = true;
        meta.is_live = live;
        meta
    } else {
        meta.status_known = true;
        meta.is_live = false;
        meta
    }
}

async fn fetch_twitch(client: &Client, directory: &std::path::Path, url: &str, mut meta: ChannelMeta) -> ChannelMeta {
    let query = format!(
        "query {{ user(login: \"{}\") {{ profileImageURL(width: 70) stream {{ title game {{ name }} }} }} }}",
        meta.name
    );
    let response = client
        .post("https://gql.twitch.tv/gql")
        .header("Client-Id", TWITCH_CLIENT_ID)
        .header(ACCEPT, "application/json")
        .json(&json!({ "query": query }))
        .send()
        .await;

    if let Ok(response) = response {
        if let Ok(root) = response.json::<Value>().await {
            if let Some(user) = root.pointer("/data/user") {
                meta.avatar_url = user.get("profileImageURL").and_then(Value::as_str).unwrap_or_default().to_string();
                if let Some(stream) = user.get("stream") {
                    meta.status_known = true;
                    meta.is_live = !stream.is_null();
                    meta.title = stream.get("title").and_then(Value::as_str).unwrap_or_default().to_string();
                    meta.category = stream.pointer("/game/name").and_then(Value::as_str).unwrap_or_default().to_string();
                }
            }
        }
    }

    if !meta.status_known {
        if meta.avatar_url.is_empty() {
            let fallback = format!("https://decapi.me/twitch/avatar/{}", meta.name);
            if let Ok(response) = client.get(fallback).send().await {
                if let Ok(value) = response.text().await {
                    if value.starts_with("http") {
                        meta.avatar_url = value.trim().to_string();
                    }
                }
            }
        }
        if let Ok(response) = client.get(format!("https://decapi.me/twitch/title/{}", meta.name)).send().await {
            if let Ok(value) = response.text().await {
                let value = value.trim();
                if !value.is_empty() && !value.to_lowercase().contains("not") {
                    meta.title = value.to_string();
                    meta.is_live = true;
                }
            }
        }
        if let Ok(response) = client.get(format!("https://decapi.me/twitch/game/{}", meta.name)).send().await {
            if let Ok(value) = response.text().await {
                let value = value.trim();
                if meta.is_live && !value.is_empty() && !value.to_lowercase().contains("not") {
                    meta.category = value.to_string();
                }
            }
        }
        meta.status_known = true;
    }

    if !meta.avatar_cache_fresh && !meta.avatar_url.is_empty() {
        let avatar_url = meta.avatar_url.clone();
        fetch_avatar(client, directory, url, &avatar_url, false, &mut meta).await;
    }
    meta
}

async fn fetch_kick(client: &Client, directory: &std::path::Path, install_directory: &std::path::Path, url: &str, mut meta: ChannelMeta) -> ChannelMeta {
    for version in [2, 1] {
        let endpoint = format!("https://kick.com/api/v{version}/channels/{}", meta.name);
        let response = client
            .get(endpoint)
            .header(ACCEPT, "application/json")
            .header(ORIGIN, "https://kick.com")
            .header(REFERER, format!("https://kick.com/{}", meta.name))
            .header(ACCEPT_LANGUAGE, "en-US,en;q=0.9")
            .send()
            .await;
        let Ok(response) = response else {
            continue;
        };
        let Ok(root) = response.json::<Value>().await else {
            continue;
        };
        let channel = root.get("channel").unwrap_or(&Value::Null);
        let data = root.get("data").unwrap_or(&Value::Null);
        let mut user = root.get("user").unwrap_or(&Value::Null);
        if user.is_null() { user = channel.get("user").unwrap_or(&Value::Null); }
        if user.is_null() { user = channel.get("broadcaster_user").unwrap_or(&Value::Null); }
        if user.is_null() { user = root.get("broadcaster_user").unwrap_or(&Value::Null); }
        if user.is_null() { user = data.get("user").unwrap_or(&Value::Null); }
        let avatar_keys = ["profile_pic", "profilepic", "profile_pic_url", "profile_picture", "profilePicture", "avatar", "avatar_url"];
        let mut avatar = String::new();
        for object in [user, channel, &root, data] {
            for key in avatar_keys {
                if let Some(value) = object.get(key).and_then(Value::as_str) {
                    if !value.trim().is_empty() {
                        avatar = value.trim().to_string();
                        break;
                    }
                }
            }
            if !avatar.is_empty() { break; }
        }
        if avatar.starts_with("//") { avatar = format!("https:{avatar}"); }
        if !avatar.is_empty() { meta.avatar_url = avatar; }
        let mut livestream = root.get("livestream").unwrap_or(&Value::Null);
        if livestream.is_null() { livestream = channel.get("livestream").unwrap_or(&Value::Null); }
        if livestream.is_null() { livestream = data.get("livestream").unwrap_or(&Value::Null); }
        if root.get("livestream").is_some() || root.get("user").is_some() || channel.get("livestream").is_some() || !user.is_null() {
            meta.status_known = true;
            meta.is_live = !livestream.is_null();
            meta.title = livestream.get("session_title").and_then(Value::as_str).or_else(|| livestream.get("title").and_then(Value::as_str)).unwrap_or_default().to_string();
            meta.category = livestream.get("categories").and_then(Value::as_array)
                .and_then(|categories| categories.first())
                .and_then(|category| category.get("name"))
                .and_then(Value::as_str)
                .or_else(|| livestream.pointer("/category/name").and_then(Value::as_str))
                .unwrap_or_default().to_string();
        }
        if !meta.avatar_url.is_empty() {
            break;
        }
    }

    if meta.avatar_url.is_empty() {
        if let Ok(response) = client
            .get(format!("https://kick.com/{}", meta.name))
            .header(ACCEPT, "text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8")
            .header(ACCEPT_LANGUAGE, "en-US,en;q=0.9")
            .send()
            .await
        {
            if let Ok(html) = response.text().await {
                if let Ok(tags) = Regex::new(r"(?is)<meta\b[^>]*>") {
                    if let Ok(content_pattern) = Regex::new(r#"(?is)content\s*=\s*["']([^"']+)["']"#) {
                        for tag in tags.find_iter(&html) {
                            let lowered = tag.as_str().to_lowercase();
                            if lowered.contains("og:image") || lowered.contains("twitter:image") {
                                if let Some(capture) = content_pattern.captures(tag.as_str()) {
                                    meta.avatar_url = capture.get(1).map(|value| value.as_str().replace("&amp;", "&")).unwrap_or_default();
                                    break;
                                }
                            }
                        }
                    }
                }
                if meta.avatar_url.is_empty() {
                    let fallback = Regex::new(r#"(?i)(?:https?:)?//files\.kick\.com/images/user/[^\s"'<>\\]+"#).ok();
                    if let Some(capture) = fallback.and_then(|pattern| pattern.find(&html)) {
                        meta.avatar_url = capture.as_str().to_string();
                    }
                }
            }
        }
    }

    if meta.avatar_url.is_empty() {
        meta.avatar_url = format!("https://unavatar.io/kick/{}", meta.name.to_lowercase());
    }
    if !meta.avatar_cache_fresh {
        let avatar_url = meta.avatar_url.clone();
        fetch_avatar(client, directory, url, &avatar_url, true, &mut meta).await;
    }
    if !meta.status_known {
        meta.status_known = true;
        let (live, _) = streamlink::is_live(install_directory, url).await;
        meta.is_live = live;
    }
    meta
}

async fn fetch_avatar(client: &Client, directory: &std::path::Path, channel_url: &str, avatar_url: &str, kick: bool, meta: &mut ChannelMeta) {
    let mut request = client.get(avatar_url).header(ACCEPT, "image/avif,image/webp,image/apng,image/svg+xml,image/*,*/*;q=0.8");
    if kick {
        request = request.header(REFERER, "https://kick.com/").header(ORIGIN, "https://kick.com");
    }
    let mut content = match request.send().await {
        Ok(response) => response.bytes().await.map(|bytes| bytes.to_vec()).unwrap_or_default(),
        Err(_) => Vec::new()
    };
    if content.is_empty() || image_mime(&content).is_none() {
        let proxy = format!("https://images.weserv.nl/?url={}&output=png", url::form_urlencoded::byte_serialize(avatar_url.as_bytes()).collect::<String>());
        content = match client.get(proxy).header(ACCEPT, "image/png,image/*,*/*;q=0.8").send().await {
            Ok(response) => response.bytes().await.map(|bytes| bytes.to_vec()).unwrap_or_default(),
            Err(_) => Vec::new()
        };
    }
    if let Some(mime) = image_mime(&content) {
        meta.avatar_data = image_data_uri(&content, mime);
        meta.avatar_cache_fresh = true;
        save_cached_avatar(directory, channel_url, avatar_url, &content);
    }
}

fn image_mime(bytes: &[u8]) -> Option<&'static str> {
    if bytes.starts_with(b"\x89PNG\r\n\x1a\n") {
        Some("image/png")
    } else if bytes.starts_with(b"\xff\xd8\xff") {
        Some("image/jpeg")
    } else if bytes.starts_with(b"RIFF") && bytes.get(8..12) == Some(b"WEBP") {
        Some("image/webp")
    } else if bytes.starts_with(b"GIF8") {
        Some("image/gif")
    } else {
        None
    }
}

fn emit_error(app: &AppHandle, message: impl Into<String>) {
    let _ = app.emit("app-error", json!({ "message": message.into() }));
}

#[tauri::command]
fn get_initial_state(state: State<'_, Arc<AppState>>) -> AppSnapshot {
    let snapshot = state.snapshot();
    snapshot
}

#[tauri::command]
fn get_startup_error(state: State<'_, Arc<AppState>>) -> Option<String> {
    state.startup_error.lock().unwrap_or_else(|error| error.into_inner()).clone()
}

#[tauri::command]
async fn add_channel(raw: String, state: State<'_, Arc<AppState>>, app: AppHandle) -> Result<(), String> {
    let (url, name) = normalize_channel_url(&raw)?;
    {
        let mut channels = state.channels.lock().unwrap_or_else(|error| error.into_inner());
        if channels.iter().any(|entry| entry.url.eq_ignore_ascii_case(&url)) {
            return Err("Этот канал уже добавлен.".to_string());
        }
        channels.push(ChannelEntry { name: name.clone(), url: url.clone(), quality: "best".to_string() });
        save_channels(&state.directory, &channels)?;
    }
    let _ = app.emit("channels-changed", ());
    let meta = fetch_channel_metadata(&state, &url).await;
    state.update_metadata(&url, meta);
    state.resort_channels();
    state.emit_channel(&app, &url);
    let _ = app.emit("channels-changed", ());
    Ok(())
}

#[tauri::command]
fn delete_channel(url: String, state: State<'_, Arc<AppState>>, app: AppHandle) -> Result<(), String> {
    {
        let mut channels = state.channels.lock().unwrap_or_else(|error| error.into_inner());
        channels.retain(|entry| entry.url != url);
        save_channels(&state.directory, &channels)?;
    }
    state.metadata.lock().unwrap_or_else(|error| error.into_inner()).remove(&url);
    let _ = app.emit("channels-changed", ());
    Ok(())
}

#[tauri::command]
fn set_channel_quality(url: String, quality: String, state: State<'_, Arc<AppState>>) -> Result<(), String> {
    {
        let mut channels = state.channels.lock().unwrap_or_else(|error| error.into_inner());
        let entry = channels.iter_mut().find(|entry| entry.url == url).ok_or_else(|| "Канал не найден.".to_string())?;
        entry.quality = quality;
        save_channels(&state.directory, &channels)?;
    }
    Ok(())
}

#[tauri::command]
async fn refresh_channels(state: State<'_, Arc<AppState>>, app: AppHandle) -> Result<(), String> {
    let channels = state.channels.lock().unwrap_or_else(|error| error.into_inner()).clone();
    let state_ref = Arc::clone(state.inner());
    let app_ref = app.clone();
    stream::iter(channels)
        .map(|entry| {
            let state = Arc::clone(&state_ref);
            let app = app_ref.clone();
            async move {
                let meta = fetch_channel_metadata(&state, &entry.url).await;
                state.update_metadata(&entry.url, meta);
                state.emit_channel(&app, &entry.url);
            }
        })
        .buffer_unordered(4)
        .collect::<Vec<_>>()
        .await;
    state.resort_channels();
    let _ = app.emit("channels-changed", ());
    Ok(())
}

#[tauri::command]
async fn refresh_nasral(state: State<'_, Arc<AppState>>, app: AppHandle) -> Result<(), String> {
    if state.nasral_running.swap(true, Ordering::AcqRel) {
        return Ok(());
    }
    let streamers = nasral_streamers();
    for streamer in streamers {
        for url in streamer.urls.iter().filter(|url| streamlink_supports(url)) {
            let _ = app.emit("nasral-loading", json!({ "name": streamer.name, "url": url, "loading": true }));
            let meta = fetch_channel_metadata(&state, url).await;
            state.update_metadata(url, meta);
            state.emit_channel(&app, url);
            let _ = app.emit("nasral-loading", json!({ "name": streamer.name, "url": url, "loading": false }));
            sleep(Duration::from_millis(180)).await;
        }
    }
    state.nasral_running.store(false, Ordering::Release);
    Ok(())
}

#[tauri::command]
async fn start_stream(url: String, quality: String, state: State<'_, Arc<AppState>>, app: AppHandle) -> Result<(), String> {
    if !state.is_live(&url) {
        return Err("Канал не подтверждён как находящийся в эфире. Обновите статус.".to_string());
    }
    let session = state.session.fetch_add(1, Ordering::AcqRel) + 1;
    let _ = app.emit("playback-state", json!({ "state": "loading", "url": url }));
    if let Some(video) = state.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
        video.set_visible(false);
    }
    state.paused.store(false, Ordering::Release);
    if let Some(mut player) = state.vlc.lock().unwrap_or_else(|error| error.into_inner()).as_mut() {
        player.stop();
    }
    let stream_url = streamlink::resolve(&state.install_directory, &url, &quality).await?;
    if state.session.load(Ordering::Acquire) != session {
        return Ok(());
    }
    {
        let mut player = state.vlc.lock().unwrap_or_else(|error| error.into_inner());
        let player = player.as_mut().ok_or_else(|| state.startup_error.lock().unwrap_or_else(|error| error.into_inner()).clone().unwrap_or_else(|| "VLC не инициализирован.".to_string()))?;
        player.open(&stream_url, state.volume.load(Ordering::Acquire))?;
    }
    let state_ref = Arc::clone(state.inner());
    let app_ref = app.clone();
    tokio::spawn(async move {
        let started_at = Instant::now();
        let mut started = false;
        loop {
            if state_ref.session.load(Ordering::Acquire) != session {
                break;
            }
            sleep(Duration::from_millis(200)).await;
            let info = {
                let player = state_ref.vlc.lock().unwrap_or_else(|error| error.into_inner());
                player.as_ref().map(VlcPlayer::playback_info)
            };
            let Some(info) = info else {
                break;
            };
            let ready = if quality == "audio_only" {
                info.time > 0
            } else {
                info.time > 0 && info.has_video
            };
            if !started && (ready || info.state == 3) {
                started = true;
                if let Some(video) = state_ref.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
                    video.set_visible(quality != "audio_only");
                }
                let _ = app_ref.emit("playback-state", json!({ "state": "playing", "url": url }));
            }
            if info.state == 7 {
                if let Some(video) = state_ref.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
                    video.set_visible(false);
                }
                let _ = app_ref.emit("playback-state", json!({ "state": "error", "message": "VLC сообщает об ошибке воспроизведения." }));
                break;
            }
            if info.state == 6 && started {
                if let Some(video) = state_ref.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
                    video.set_visible(false);
                }
                let _ = app_ref.emit("playback-state", json!({ "state": "stopped" }));
                break;
            }
            if !started && started_at.elapsed() > Duration::from_secs(45) {
                if let Some(mut player) = state_ref.vlc.lock().unwrap_or_else(|error| error.into_inner()).as_mut() {
                    player.stop();
                }
                if let Some(video) = state_ref.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
                    video.set_visible(false);
                }
                let _ = app_ref.emit("playback-state", json!({ "state": "error", "message": "VLC не начал воспроизведение (таймаут 45 секунд)." }));
                break;
            }
        }
    });
    Ok(())
}

#[tauri::command]
fn stop_stream(state: State<'_, Arc<AppState>>, app: AppHandle) {
    state.session.fetch_add(1, Ordering::AcqRel);
    state.paused.store(false, Ordering::Release);
    if let Some(mut player) = state.vlc.lock().unwrap_or_else(|error| error.into_inner()).as_mut() {
        player.stop();
    }
    if let Some(video) = state.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
        video.set_visible(false);
    }
    let _ = app.emit("playback-state", json!({ "state": "stopped" }));
}

#[tauri::command]
fn toggle_pause(state: State<'_, Arc<AppState>>, app: AppHandle) -> Result<bool, String> {
    let session = state.session.load(Ordering::Acquire);
    if session == 0 {
        return Err("Поток ещё не запущен.".to_string());
    }
    let paused = !state.paused.fetch_xor(true, Ordering::AcqRel);
    if let Some(mut player) = state.vlc.lock().unwrap_or_else(|error| error.into_inner()).as_mut() {
        player.pause(paused);
    } else {
        return Err("VLC не инициализирован.".to_string());
    }
    let _ = app.emit("playback-state", json!({ "state": if paused { "paused" } else { "playing" } }));
    Ok(paused)
}


#[tauri::command]
fn set_volume(value: u8, state: State<'_, Arc<AppState>>) -> u8 {
    let value = value.min(100);
    state.volume.store(value, Ordering::Release);
    if let Some(mut player) = state.vlc.lock().unwrap_or_else(|error| error.into_inner()).as_mut() {
        player.set_volume(value);
    }
    value
}

#[tauri::command]
fn update_video_surface(x: f64, y: f64, width: f64, height: f64, window: WebviewWindow, state: State<'_, Arc<AppState>>) {
    let scale = window.scale_factor().unwrap_or(1.0);
    if let Some(video) = state.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
        video.set_bounds(
            (x * scale).round() as i32,
            (y * scale).round() as i32,
            (width * scale).round() as i32,
            (height * scale).round() as i32
        );
    }
}

#[tauri::command]
fn set_video_visible(visible: bool, state: State<'_, Arc<AppState>>) {
    if let Some(video) = state.native_video.lock().unwrap_or_else(|error| error.into_inner()).as_ref() {
        video.set_visible(visible);
    }
}

#[tauri::command]
fn window_minimize(window: WebviewWindow) -> Result<(), String> {
    window.minimize().map_err(|error| error.to_string())
}

#[tauri::command]
fn window_toggle_maximize(window: WebviewWindow) -> Result<bool, String> {
    let maximized = window.is_maximized().map_err(|error| error.to_string())?;
    if maximized {
        window.unmaximize().map_err(|error| error.to_string())?;
        Ok(false)
    } else {
        window.maximize().map_err(|error| error.to_string())?;
        Ok(true)
    }
}

#[tauri::command]
fn window_close(window: WebviewWindow) -> Result<(), String> {
    window.close().map_err(|error| error.to_string())
}

#[tauri::command]
fn window_toggle_fullscreen(window: WebviewWindow) -> Result<bool, String> {
    let fullscreen = window.is_fullscreen().map_err(|error| error.to_string())?;
    window.set_fullscreen(!fullscreen).map_err(|error| error.to_string())?;
    Ok(!fullscreen)
}

#[tauri::command]
fn window_start_dragging(window: WebviewWindow) -> Result<(), String> {
    window.start_dragging().map_err(|error| error.to_string())
}

pub fn run_vlc_smoke_test() -> Result<(), String> {
    let directory = std::env::current_exe()
        .ok()
        .and_then(|path| path.parent().map(PathBuf::from))
        .ok_or_else(|| "Не удалось определить каталог приложения.".to_string())?;
    let vlc_directory = directory.join("resources").join("vlc");
    let _player = VlcPlayer::create(&vlc_directory, std::ptr::null_mut(), 80)?;
    let log_path = directory.join("streamlink-multistream.log");
    std::fs::write(log_path, "VLC initialized successfully.\\n").map_err(|error| error.to_string())?;
    Ok(())
}

pub fn run() {
    let directory = data_directory();
    let state = Arc::new(AppState::new(directory));
    let setup_state = Arc::clone(&state);

    tauri::Builder::default()
        .manage(state)
        .setup(move |app| {
            let window = app.get_webview_window("main").ok_or_else(|| std::io::Error::new(std::io::ErrorKind::NotFound, "Главное окно не найдено."))?;
            match NativeVideo::create(&window) {
                Ok(video) => {
                    let hwnd = video.hwnd();
                    *setup_state.native_video.lock().unwrap_or_else(|error| error.into_inner()) = Some(video);
                    let vlc_directory = setup_state.install_directory.join("resources").join("vlc");
                    match VlcPlayer::create(&vlc_directory, hwnd, setup_state.volume.load(Ordering::Acquire)) {
                        Ok(player) => {
                            *setup_state.vlc.lock().unwrap_or_else(|error| error.into_inner()) = Some(player);
                        }
                        Err(error) => {
                            *setup_state.startup_error.lock().unwrap_or_else(|value| value.into_inner()) = Some(error);
                        }
                    }
                }
                Err(error) => {
                    *setup_state.startup_error.lock().unwrap_or_else(|value| value.into_inner()) = Some(error);
                }
            }
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            get_initial_state,
            get_startup_error,
            add_channel,
            delete_channel,
            set_channel_quality,
            refresh_channels,
            refresh_nasral,
            start_stream,
            stop_stream,
            toggle_pause,
            set_volume,
            update_video_surface,
            set_video_visible,
            window_minimize,
            window_toggle_maximize,
            window_close,
            window_toggle_fullscreen,
            window_start_dragging
        ])
        .run(tauri::generate_context!())
        .expect("Ошибка запуска Streamlink Multistream");
}
