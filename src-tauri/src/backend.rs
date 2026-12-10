use base64::engine::general_purpose::STANDARD;
use base64::Engine;
use regex::Regex;
use reqwest::header::{ACCEPT, CONTENT_TYPE, ORIGIN, REFERER, USER_AGENT};
use reqwest::Client;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::ExitStatus;
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};
use tokio::io::{AsyncBufReadExt, AsyncRead, AsyncReadExt, BufReader};
use tokio::process::{Child, Command};
use tokio::sync::mpsc;
use tokio::time::timeout;
use url::Url;

const USER_AGENT_VALUE: &str = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
const QUALITIES: [&str; 7] = ["best", "1080p60", "720p60", "480p30", "360p30", "160p30", "audio_only"];
const KICK_USER_AGENT_VALUE: &str = "Mozilla/5.0";
const AVATAR_CACHE_VERSION: u64 = 4;
const AVATAR_CACHE_TTL_SECONDS: u64 = 21600;
const AVATAR_CACHE_MISS_TTL_SECONDS: u64 = 300;
static STATUS_PROBE_RETRIES: OnceLock<Mutex<HashMap<String, Instant>>> = OnceLock::new();

fn reserve_status_probe(url: &str) -> bool {
    let now = Instant::now();
    let mut retries = STATUS_PROBE_RETRIES
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap_or_else(|error| error.into_inner());
    retries.retain(|_, retry_at| *retry_at > now);
    if retries.contains_key(url) {
        return false;
    }
    retries.insert(url.to_string(), now + Duration::from_secs(60));
    true
}

fn terminate_process_tree(pid: u32) {
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        let _ = std::process::Command::new("taskkill")
            .args(["/PID", &pid.to_string(), "/T", "/F"])
            .creation_flags(0x08000000)
            .status();
    }
    #[cfg(not(windows))]
    {
        let _ = pid;
    }
}

#[derive(Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ChannelEntry {
    pub name: String,
    pub url: String,
    #[serde(default = "default_quality")]
    pub quality: String,
}

#[derive(Clone, Default, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ChannelMeta {
    pub name: String,
    pub url: String,
    pub platform: String,
    pub avatar_data: Option<String>,
    pub avatar_url: String,
    pub title: String,
    pub category: String,
    pub live_started_at: Option<String>,
    pub viewer_count: Option<u64>,
    pub is_live: bool,
    pub status_known: bool,
    pub supported: bool,
}

struct ProcessOutput {
    status: ExitStatus,
    stdout: Vec<u8>,
    stderr: Vec<u8>,
}

struct AvatarCache {
    data: Option<String>,
    url: String,
    missing: bool,
}

fn default_quality() -> String {
    "best".to_string()
}

pub fn valid_quality(value: &str) -> bool {
    QUALITIES.contains(&value)
}

pub fn load_global_quality(app_dir: &Path, fallback: &str) -> String {
    let path = app_dir.join("settings.json");
    if let Ok(contents) = fs::read_to_string(path) {
        if let Ok(value) = serde_json::from_str::<Value>(&contents) {
            if let Some(quality) = value.get("quality").and_then(Value::as_str) {
                if valid_quality(quality) {
                    return quality.to_string();
                }
            }
        }
    }
    let quality = if valid_quality(fallback) { fallback } else { "best" };
    let _ = save_global_quality(app_dir, quality);
    quality.to_string()
}

pub fn save_global_quality(app_dir: &Path, quality: &str) -> Result<(), String> {
    if !valid_quality(quality) {
        return Err("Неизвестное качество потока".to_string());
    }
    let path = app_dir.join("settings.json");
    let temporary = app_dir.join("settings.json.tmp");
    let bytes = serde_json::to_vec_pretty(&json!({"quality":quality})).map_err(|error| error.to_string())?;
    fs::write(&temporary, bytes).map_err(|error| format!("Не удалось записать settings.json: {error}"))?;
    if path.exists() {
        fs::remove_file(&path).map_err(|error| format!("Не удалось заменить settings.json: {error}"))?;
    }
    fs::rename(&temporary, &path).map_err(|error| format!("Не удалось сохранить settings.json: {error}"))
}

pub fn load_channels(app_dir: &Path) -> Vec<ChannelEntry> {
    let path = app_dir.join("channels.json");
    let Ok(bytes) = fs::read(path) else {
        return Vec::new();
    };
    let Ok(mut entries) = serde_json::from_slice::<Vec<ChannelEntry>>(&bytes) else {
        return Vec::new();
    };
    entries.retain(|entry| {
        !entry.url.eq_ignore_ascii_case("https://www.twitch.tv/dunduk")
            && !entry.name.eq_ignore_ascii_case("dunduk")
            && !entry.url.trim().is_empty()
    });
    entries
}

pub fn save_channels(app_dir: &Path, entries: &[ChannelEntry]) -> Result<(), String> {
    let path = app_dir.join("channels.json");
    let temporary = app_dir.join("channels.json.tmp");
    let bytes = serde_json::to_vec_pretty(entries).map_err(|error| error.to_string())?;
    fs::write(&temporary, bytes).map_err(|error| format!("Не удалось записать channels.json: {error}"))?;
    if path.exists() {
        fs::remove_file(&path).map_err(|error| format!("Не удалось заменить channels.json: {error}"))?;
    }
    fs::rename(&temporary, &path).map_err(|error| format!("Не удалось сохранить channels.json: {error}"))
}

pub fn normalize_url(raw: &str) -> Result<String, String> {
    let mut value = raw.trim().to_string();
    if value.is_empty() {
        return Err("Вставь ссылку на канал".to_string());
    }
    if !value.starts_with("http://") && !value.starts_with("https://") {
        value = format!("https://{value}");
    }
    while value.ends_with('/') {
        value.pop();
    }
    let parsed = Url::parse(&value).map_err(|_| "Некорректная ссылка".to_string())?;
    if !matches!(parsed.scheme(), "http" | "https") || parsed.host_str().is_none() {
        return Err("Поддерживаются только HTTP- и HTTPS-ссылки".to_string());
    }
    Ok(value)
}

pub fn channel_name(url: &str) -> String {
    Url::parse(url)
        .ok()
        .and_then(|parsed| parsed.path_segments().and_then(|mut segments| segments.find(|item| !item.is_empty())).map(str::to_string))
        .unwrap_or_default()
        .trim()
        .to_string()
}

pub fn platform_for_url(url: &str) -> (String, bool) {
    let host = Url::parse(url).ok().and_then(|parsed| parsed.host_str().map(str::to_lowercase)).unwrap_or_default();
    if host == "twitch.tv" || host.ends_with(".twitch.tv") {
        ("Twitch".to_string(), true)
    } else if host == "kick.com" || host.ends_with(".kick.com") {
        ("Kick".to_string(), true)
    } else if host == "live.vkvideo.ru" || host == "live.vkplay.ru" || host == "vkplay.live" {
        ("VK Video Live".to_string(), true)
    } else if host == "goodgame.ru" || host.ends_with(".goodgame.ru") {
        ("GoodGame".to_string(), true)
    } else if host == "w.tv" || host.ends_with(".w.tv") {
        ("W.TV".to_string(), false)
    } else {
        ("Другой сайт".to_string(), false)
    }
}

pub async fn refresh_channel(client: &Client, app_dir: &Path, url: &str, allow_status_probe: bool) -> ChannelMeta {
    let (platform, supported) = platform_for_url(url);
    let mut meta = ChannelMeta {
        name: channel_name(url),
        url: url.to_string(),
        platform,
        supported,
        ..ChannelMeta::default()
    };

    let cached_avatar = load_avatar_cache(app_dir, url);
    if let Some(cached) = &cached_avatar {
        meta.avatar_data = cached.data.clone();
        meta.avatar_url = cached.url.clone();
    }

    match meta.platform.as_str() {
        "Twitch" => refresh_twitch(client, &mut meta).await,
        "Kick" => refresh_kick(client, app_dir, &mut meta).await,
        "VK Video Live" | "GoodGame" => {}
        _ => {
            meta.status_known = true;
            meta.is_live = false;
        }
    }

    if allow_status_probe && meta.supported && !meta.status_known && reserve_status_probe(url) {
        let probe_started = Instant::now();
        write_log(app_dir, &format!("STATUS_PROBE started url={url}"));
        match streamlink_status(app_dir, url).await {
            Ok(live) => {
                meta.status_known = true;
                meta.is_live = live;
                write_log(app_dir, &format!("STATUS_PROBE completed url={url} live={live} elapsed_ms={}", probe_started.elapsed().as_millis()));
            }
            Err(error) => {
                write_log(app_dir, &format!("STATUS_PROBE failed url={url} elapsed_ms={} error={error}", probe_started.elapsed().as_millis()));
            }
        }
    }

    if meta.avatar_data.is_none() {
        let should_download = cached_avatar
            .as_ref()
            .map(|cached| !cached.missing || cached.url != meta.avatar_url)
            .unwrap_or(true);
        if should_download {
            download_avatar(client, app_dir, url, &mut meta).await;
        }
    }

    if !meta.is_live {
        meta.title.clear();
        meta.category.clear();
        meta.viewer_count = None;
    }
    meta
}

async fn refresh_twitch(client: &Client, meta: &mut ChannelMeta) {
    let escaped = meta.name.replace('\\', "\\\\").replace('"', "\\\"");
    let query = format!("query {{ user(login: \"{escaped}\") {{ profileImageURL(width: 70) stream {{ title createdAt viewersCount game {{ name }} }} }} }}");
    let result = client
        .post("https://gql.twitch.tv/gql")
        .header(CONTENT_TYPE, "application/json")
        .header("Client-Id", "kimne78kx3ncx6brgo4mv6wki5h1ko")
        .json(&json!({ "query": query }))
        .send()
        .await;

    if let Ok(response) = result {
        if response.status().is_success() {
            if let Ok(root) = response.json::<Value>().await {
                if let Some(user) = root.pointer("/data/user").filter(|value| value.is_object()) {
                    meta.avatar_url = value_string(user, &["profileImageURL"]).unwrap_or_default();
                    let empty = Value::Null;
                    let stream = user.get("stream").unwrap_or(&empty);
                    meta.status_known = true;
                    meta.is_live = stream.is_object() && !stream.is_null();
                    meta.title = value_string(stream, &["title"]).unwrap_or_default();
                    meta.live_started_at = value_string(stream, &["createdAt", "created_at"]);
                    meta.viewer_count = value_u64(stream, &["viewersCount", "viewerCount", "viewer_count"]);
                    meta.category = stream.pointer("/game/name").and_then(Value::as_str).unwrap_or_default().to_string();
                }
            }
        }
    }

    if meta.avatar_url.is_empty() {
        let avatar = client
            .get(format!("https://decapi.me/twitch/avatar/{}", meta.name))
            .send()
            .await;
        if let Ok(response) = avatar {
            if let Ok(value) = response.text().await {
                if value.trim().starts_with("http") {
                    meta.avatar_url = value.trim().to_string();
                }
            }
        }
    }

    if meta.title.is_empty() {
        let title = client
            .get(format!("https://decapi.me/twitch/title/{}", meta.name))
            .send()
            .await;
        if let Ok(response) = title {
            if let Ok(value) = response.text().await {
                let value = value.trim();
                if !value.is_empty() && !value.to_lowercase().contains("not") {
                    meta.title = value.to_string();
                }
            }
        }
    }

    if !meta.title.is_empty() && !meta.status_known {
        meta.is_live = true;
    }

    if meta.category.is_empty() && meta.is_live {
        let category = client
            .get(format!("https://decapi.me/twitch/game/{}", meta.name))
            .send()
            .await;
        if let Ok(response) = category {
            if let Ok(value) = response.text().await {
                let value = value.trim();
                if !value.is_empty() && !value.to_lowercase().contains("not") {
                    meta.category = value.to_string();
                }
            }
        }
    }
}

async fn refresh_kick(client: &Client, app_dir: &Path, meta: &mut ChannelMeta) {
    for version in [2, 1] {
        let endpoint = format!("https://kick.com/api/v{version}/channels/{}", meta.name);
        let response = client
            .get(endpoint)
            .header(USER_AGENT, KICK_USER_AGENT_VALUE)
            .header(ACCEPT, "application/json")
            .header(ORIGIN, "https://kick.com")
            .header(REFERER, format!("https://kick.com/{}", meta.name))
            .send()
            .await;

        let Ok(response) = response else {
            write_log(app_dir, &format!("Kick channel API v{version} request failed for {}.", meta.name));
            continue;
        };
        if !response.status().is_success() {
            write_log(app_dir, &format!("Kick channel API v{version} returned HTTP {} for {}.", response.status(), meta.name));
            continue;
        }
        let Ok(root) = response.json::<Value>().await else {
            write_log(app_dir, &format!("Kick channel API v{version} returned invalid JSON for {}.", meta.name));
            continue;
        };

        if let Some(avatar) = find_kick_avatar(&root) {
            if meta.avatar_url != avatar {
                meta.avatar_url = avatar;
                meta.avatar_data = None;
            }
        }

        let empty = Value::Null;
        let channel = root.get("channel").or_else(|| root.pointer("/data/channel")).unwrap_or(&root);
        let livestream_value = channel.get("livestream")
            .or_else(|| root.get("livestream"))
            .or_else(|| root.pointer("/data/livestream"));
        let livestream = livestream_value.unwrap_or(&empty);
        let live_flag = channel.get("is_live").and_then(Value::as_bool)
            .or_else(|| root.get("is_live").and_then(Value::as_bool))
            .or_else(|| root.pointer("/data/is_live").and_then(Value::as_bool));

        if live_flag.is_some() || livestream_value.is_some() {
            meta.status_known = true;
            meta.is_live = live_flag.unwrap_or_else(|| livestream.is_object() && !livestream.is_null());
            meta.title = value_string(livestream, &["session_title", "title"]).unwrap_or_default();
            meta.live_started_at = value_timestamp(livestream, &["started_at", "start_time", "created_at"]);
            meta.viewer_count = value_u64(livestream, &["viewer_count", "viewersCount", "viewerCount", "viewers"]);
            meta.category = livestream.pointer("/categories/0/name")
                .and_then(Value::as_str)
                .or_else(|| livestream.pointer("/category/name").and_then(Value::as_str))
                .or_else(|| livestream.pointer("/category").and_then(Value::as_str))
                .unwrap_or_default()
                .to_string();
        }

        if meta.status_known {
            break;
        }
    }

    if !meta.avatar_url.contains("files.kick.com") && !meta.avatar_url.contains("images.kick.com") {
        let page = client
            .get(format!("https://kick.com/{}", meta.name))
            .header(USER_AGENT, KICK_USER_AGENT_VALUE)
            .header(ACCEPT, "text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8")
            .header("Accept-Language", "en-US,en;q=0.9")
            .send()
            .await;

        if let Ok(response) = page {
            if response.status().is_success() {
                if let Ok(html) = response.text().await {
                let normalized = html
                    .replace("\\/", "/")
                    .replace("\\u002F", "/")
                    .replace("\\u003A", ":")
                    .replace("&amp;", "&")
                    .replace("&quot;", "\"");
                if let Ok(pattern) = Regex::new(r#"(?i)(?:https?:)?//(?:files|images)\.kick\.com/(?:images/)?user/[^\s"'<>\\]+"#) {
                    if let Some(found) = pattern.find(&normalized) {
                        if let Some(url) = normalize_kick_url(found.as_str()) {
                            meta.avatar_url = url;
                        }
                    }
                }
                if meta.avatar_url.is_empty() {
                    if let Ok(field_pattern) = Regex::new(r#"(?i)"(?:profile_pic|profile_picture|profile_pic_url|profile_picture_url|profilepicture|profilepictureurl|avatar_url|avatar|profile_photo_url)"\s*:\s*"([^"]+)""#) {
                        if let Some(found) = field_pattern.captures(&normalized).and_then(|capture| capture.get(1)) {
                            if let Some(url) = normalize_kick_url(found.as_str()) {
                                meta.avatar_url = url;
                            }
                        }
                    }
                }
                if meta.avatar_url.is_empty() {
                    if let (Ok(tag_pattern), Ok(type_pattern), Ok(content_pattern)) = (
                        Regex::new(r#"(?is)<meta\b[^>]*>"#),
                        Regex::new(r#"(?is)(?:property|name)\s*=\s*["'](?:og:image(?::secure_url)?|twitter:image)["']"#),
                        Regex::new(r#"(?is)content\s*=\s*["']([^"']+)["']"#),
                    ) {
                        for tag in tag_pattern.find_iter(&normalized) {
                            let tag = tag.as_str();
                            if type_pattern.is_match(tag) {
                                if let Some(found) = content_pattern.captures(tag).and_then(|capture| capture.get(1)) {
                                    if let Some(url) = normalize_kick_url(found.as_str()) {
                                        meta.avatar_url = url;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
                }
            } else {
                write_log(app_dir, &format!("Kick profile page returned HTTP {} for {}.", response.status(), meta.name));
            }
        }
    }

    if meta.avatar_url.starts_with("//") {
        meta.avatar_url = format!("https:{}", meta.avatar_url);
    }
    if meta.avatar_url.is_empty() {
        meta.avatar_url = format!("https://unavatar.io/kick/{}?fallback=false", meta.name.to_lowercase());
    }
}

async fn download_avatar(client: &Client, app_dir: &Path, channel_url: &str, meta: &mut ChannelMeta) {
    let mut candidate = meta.avatar_url.clone();
    if candidate.is_empty() && meta.platform == "Kick" {
        candidate = format!("https://unavatar.io/kick/{}?fallback=false", meta.name.to_lowercase());
    }
    if candidate.is_empty() {
        return;
    }

    let mut candidates = vec![(candidate.clone(), meta.platform == "Kick")];
    if meta.platform == "Kick" {
        let fallback = format!("https://unavatar.io/kick/{}?fallback=false", meta.name.to_lowercase());
        for source in [candidate.clone(), fallback.clone()] {
            for proxy in ["https://images.weserv.nl/", "https://wsrv.nl/"] {
                if let Ok(proxy_url) = Url::parse_with_params(
                    proxy,
                    &[("url", source.as_str()), ("output", "png")],
                ) {
                    candidates.push((proxy_url.to_string(), false));
                }
            }
        }
        if !candidate.contains("unavatar.io") {
            candidates.push((fallback, false));
        }
    }

    let mut downloaded = None;
    for (url, kick_headers) in candidates {
        if let Some(bytes) = fetch_image(client, &url, kick_headers).await {
            downloaded = Some(bytes);
            break;
        }
    }

    let directory = app_dir.join("avatars");
    if fs::create_dir_all(&directory).is_err() {
        return;
    }
    let key = hash_url(channel_url);
    let image_path = directory.join(format!("{key}.img"));
    let info_path = directory.join(format!("{key}.json"));

    let Some(bytes) = downloaded else {
        if meta.platform == "Kick" {
            write_log(app_dir, &format!("Kick avatar download failed for {} from {}.", meta.name, candidate));
        }
        meta.avatar_url = candidate.clone();
        let info = serde_json::to_vec(&json!({
            "avatar_url": candidate,
            "updated_at": unix_time(),
            "version": AVATAR_CACHE_VERSION,
            "missing": true
        })).unwrap_or_default();
        let _ = fs::write(info_path, info);
        return;
    };
    if !is_image(&bytes) {
        return;
    }

    meta.avatar_url = candidate.clone();
    if fs::write(&image_path, &bytes).is_ok() {
        let info = serde_json::to_vec(&json!({
            "avatar_url": candidate,
            "updated_at": unix_time(),
            "version": AVATAR_CACHE_VERSION,
            "missing": false
        })).unwrap_or_default();
        let _ = fs::write(info_path, info);
    }
    let mime = image_mime(&bytes);
    if meta.platform == "Kick" {
        write_log(app_dir, &format!("Kick avatar downloaded for {}.", meta.name));
    }
    meta.avatar_data = Some(format!("data:{mime};base64,{}", STANDARD.encode(bytes)));
}

async fn fetch_image(client: &Client, url: &str, kick: bool) -> Option<Vec<u8>> {
    let agent = if kick { KICK_USER_AGENT_VALUE } else { USER_AGENT_VALUE };
    let mut request = client
        .get(url)
        .header(USER_AGENT, agent)
        .header(ACCEPT, "image/avif,image/webp,image/apng,image/svg+xml,image/*,*/*;q=0.8");
    if kick {
        request = request.header(REFERER, "https://kick.com/").header(ORIGIN, "https://kick.com");
    }
    let response = request.send().await.ok()?;
    if !response.status().is_success() {
        return None;
    }
    let bytes = response.bytes().await.ok()?.to_vec();
    if is_image(&bytes) {
        Some(bytes)
    } else {
        None
    }
}

fn load_avatar_cache(app_dir: &Path, channel_url: &str) -> Option<AvatarCache> {
    let key = hash_url(channel_url);
    let directory = app_dir.join("avatars");
    let image_path = directory.join(format!("{key}.img"));
    let info_path = directory.join(format!("{key}.json"));
    let info: Value = serde_json::from_slice(&fs::read(info_path).ok()?).ok()?;
    let version = info.get("version").and_then(Value::as_u64)?;
    if version != AVATAR_CACHE_VERSION {
        return None;
    }
    let updated_at = info.get("updated_at").and_then(Value::as_u64)?;
    let avatar_url = info.get("avatar_url").and_then(Value::as_str).unwrap_or_default().to_string();
    let missing = info.get("missing").and_then(Value::as_bool).unwrap_or(false);
    let max_age = if missing { AVATAR_CACHE_MISS_TTL_SECONDS } else { AVATAR_CACHE_TTL_SECONDS };
    if unix_time().saturating_sub(updated_at) > max_age {
        return None;
    }
    if missing {
        return Some(AvatarCache {
            data: None,
            url: avatar_url,
            missing: true,
        });
    }
    let bytes = fs::read(image_path).ok()?;
    if !is_image(&bytes) {
        return None;
    }
    let data = format!("data:{};base64,{}", image_mime(&bytes), STANDARD.encode(bytes));
    Some(AvatarCache {
        data: Some(data),
        url: avatar_url,
        missing: false,
    })
}

fn hash_url(url: &str) -> String {
    let mut hasher = Sha256::new();
    hasher.update(url.as_bytes());
    format!("{:x}", hasher.finalize())
}

fn unix_time() -> u64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs()
}

fn is_image(bytes: &[u8]) -> bool {
    bytes.starts_with(b"\x89PNG\r\n\x1a\n")
        || bytes.starts_with(b"\xff\xd8\xff")
        || bytes.starts_with(b"GIF87a")
        || bytes.starts_with(b"GIF89a")
        || (bytes.len() > 12 && &bytes[0..4] == b"RIFF" && &bytes[8..12] == b"WEBP")
        || (bytes.len() > 12 && &bytes[4..8] == b"ftyp" && (&bytes[8..12] == b"avif" || &bytes[8..12] == b"avis"))
        || bytes.starts_with(b"<svg")
        || bytes.starts_with(b"<?xml")
}

fn image_mime(bytes: &[u8]) -> &'static str {
    if bytes.starts_with(b"\x89PNG\r\n\x1a\n") {
        "image/png"
    } else if bytes.starts_with(b"\xff\xd8\xff") {
        "image/jpeg"
    } else if bytes.starts_with(b"GIF87a") || bytes.starts_with(b"GIF89a") {
        "image/gif"
    } else if bytes.len() > 12 && &bytes[0..4] == b"RIFF" && &bytes[8..12] == b"WEBP" {
        "image/webp"
    } else if bytes.len() > 12 && &bytes[4..8] == b"ftyp" && (&bytes[8..12] == b"avif" || &bytes[8..12] == b"avis") {
        "image/avif"
    } else {
        "image/svg+xml"
    }
}

fn normalize_kick_url(raw: &str) -> Option<String> {
    let value = raw
        .trim()
        .trim_matches(|character| character == '"' || character == '\'' || character == ' ')
        .replace("\\/", "/")
        .replace("&amp;", "&")
        .replace("&quot;", "\"");
    if value.starts_with("//") {
        Some(format!("https:{value}"))
    } else if value.starts_with("http://") || value.starts_with("https://") {
        Some(value)
    } else if value.starts_with("files.kick.com/") || value.starts_with("images.kick.com/") {
        Some(format!("https://{value}"))
    } else {
        None
    }
}

fn find_kick_avatar(value: &Value) -> Option<String> {
    let keys = [
        "profile_pic", "profile_pic_url", "profile_picture", "profile_picture_url",
        "profilePicture", "profilePictureUrl", "profilepicture", "profilepictureurl",
        "profilepic", "profilepic_url", "profile_image", "profile_image_url",
        "profileImage", "profileImageUrl", "profileImageURL", "profile_photo",
        "profile_photo_url", "profilePhoto", "user_avatar", "userAvatar",
        "avatar_url", "avatarUrl", "avatar",
    ];

    if let Some(object) = value.as_object() {
        for key in keys {
            if let Some(candidate) = object.get(key) {
                if let Some(url) = candidate.as_str().and_then(normalize_kick_url) {
                    return Some(url);
                }
                if let Some(url) = value_string(candidate, &["url", "src", "original", "large", "medium", "small"]).and_then(|value| normalize_kick_url(&value)) {
                    return Some(url);
                }
            }
        }
        for child in object.values() {
            if let Some(url) = find_kick_avatar(child) {
                return Some(url);
            }
        }
    } else if let Some(array) = value.as_array() {
        for child in array {
            if let Some(url) = find_kick_avatar(child) {
                return Some(url);
            }
        }
    }
    None
}

fn normalize_kick_timestamp(raw: &str) -> String {
    let mut value = raw.trim().to_string();
    let time_start = value.find('T').or_else(|| value.find(' ')).map(|index| index + 1);
    if let Some(index) = time_start {
        let time = &value[index..];
        let has_timezone = time.ends_with('Z') || time.ends_with('z') || time.contains('+') || time.rfind('-').is_some();
        if !has_timezone && time.contains(':') {
            value = value.replace(' ', "T");
            value.push('Z');
        }
    }
    value
}

fn value_timestamp(value: &Value, keys: &[&str]) -> Option<String> {
    for key in keys {
        let Some(candidate) = value.get(*key) else { continue; };
        if let Some(text) = candidate.as_str() {
            return Some(normalize_kick_timestamp(text));
        }
        if let Some(number) = candidate.as_u64() {
            return Some(number.to_string());
        }
        if let Some(number) = candidate.as_i64() {
            if number >= 0 { return Some(number.to_string()); }
        }
    }
    None
}

fn value_u64(value: &Value, keys: &[&str]) -> Option<u64> {
    for key in keys {
        let Some(candidate) = value.get(*key) else { continue; };
        if let Some(number) = candidate.as_u64() { return Some(number); }
        if let Some(number) = candidate.as_i64() {
            if number >= 0 { return Some(number as u64); }
        }
        if let Some(number) = candidate.as_str().and_then(|text| text.parse::<u64>().ok()) {
            return Some(number);
        }
    }
    None
}

fn value_string(value: &Value, keys: &[&str]) -> Option<String> {
    for key in keys {
        if let Some(text) = value.get(*key).and_then(Value::as_str) {
            let text = text.trim();
            if !text.is_empty() {
                return Some(text.to_string());
            }
        }
    }
    None
}

async fn streamlink_status(app_dir: &Path, url: &str) -> Result<bool, String> {
    let executable = find_streamlink(app_dir).ok_or_else(|| "Streamlink не найден".to_string())?;
    let output = run_streamlink(
        &executable,
        &["--webbrowser", "yes", "--webbrowser-timeout", "30", "--json", "--loglevel", "none", url],
        Duration::from_secs(45),
    ).await?;
    if !output.status.success() {
        let details = format!("{}\n{}", String::from_utf8_lossy(&output.stderr), String::from_utf8_lossy(&output.stdout));
        let lowered = details.to_lowercase();
        if lowered.contains("no playable streams found")
            || lowered.contains("no streams found")
            || lowered.contains("no streams available")
        {
            return Ok(false);
        }
        return Err(details.lines().find(|line| !line.trim().is_empty()).unwrap_or("Streamlink не смог проверить эфир").trim().to_string());
    }
    let document: Value = serde_json::from_slice(&output.stdout)
        .map_err(|error| format!("Streamlink вернул некорректный JSON статуса: {error}"))?;
    let streams = document.get("streams").and_then(Value::as_object)
        .ok_or_else(|| "Streamlink не вернул список доступных потоков".to_string())?;
    Ok(!streams.is_empty())
}

pub async fn resolve_stream(app_dir: &Path, url: &str, quality: &str) -> Result<String, String> {
    if !valid_quality(quality) {
        return Err("Неизвестное качество потока".to_string());
    }
    let executable = find_streamlink(app_dir).ok_or_else(|| "Streamlink не найден в tools/streamlink и PATH".to_string())?;
    let selected_quality = match quality {
        "480p30" => "480p30,480p,worst",
        "360p30" => "360p30,360p,worst",
        "160p30" => "160p30,160p,worst",
        _ => quality,
    };
    write_log(app_dir, &format!("Streamlink: resolving {url} at {selected_quality} using {}", executable.display()));
    let output = run_streamlink(&executable, &["--stream-url", url, selected_quality], Duration::from_secs(45)).await?;
    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
        let stdout = String::from_utf8_lossy(&output.stdout).trim().to_string();
        let message = stderr.lines().next().or_else(|| stdout.lines().next()).unwrap_or_default().trim().to_string();
        write_log(app_dir, &format!("Streamlink failed with exit code {}: {}", output.status.code().unwrap_or(-1), message));
        return Err(if message.is_empty() {
            format!("Streamlink завершился с кодом {}", output.status.code().unwrap_or(-1))
        } else {
            message
        });
    }
    let resolved = String::from_utf8_lossy(&output.stdout)
        .lines()
        .find(|line| !line.trim().is_empty())
        .unwrap_or_default()
        .trim()
        .to_string();
    if resolved.is_empty() {
        write_log(app_dir, "Streamlink returned an empty stream URL");
        return Err("Streamlink вернул пустой URL потока".to_string());
    }
    write_log(app_dir, "Streamlink: stream URL resolved successfully");
    Ok(resolved)
}


pub async fn start_streamlink_proxy(app_dir: &Path, url: &str, quality: &str, jump_to_live: bool) -> Result<(Child, String), String> {
    let started_at = Instant::now();
    if !valid_quality(quality) {
        return Err("Неизвестное качество потока".to_string());
    }
    let executable = find_streamlink_cli(app_dir).ok_or_else(|| "Streamlink CLI не найден".to_string())?;
    let selected_quality = match quality {
        "480p30" => "480p30,480p,worst",
        "360p30" => "360p30,360p,worst",
        "160p30" => "160p30,160p,worst",
        _ => quality,
    };
    write_log(app_dir, &format!("Streamlink: starting local HTTP relay for {url} at {selected_quality}; segment_threads=default(1), ringbuffer=default(16M), hls_live_edge=default(3), VLC_network_cache=1000ms; executable={}", executable.display()));
    let mut command = Command::new(&executable);
    if jump_to_live {
        command.args(["--hls-live-edge", "1"]);
    }
    command.args([
        "--loglevel", "info",
        "--player-external-http",
        "--player-external-http-interface", "127.0.0.1",
        "--player-external-http-port", "0",
        "--player-external-http-continuous", "yes",
        url,
        selected_quality,
    ]).stdout(std::process::Stdio::piped()).stderr(std::process::Stdio::piped());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        command.as_std_mut().creation_flags(0x08000000);
    }
    let mut child = command.kill_on_drop(true).spawn().map_err(|error| format!("Не удалось запустить Streamlink: {error}"))?;
    let stdout = child.stdout.take().ok_or_else(|| "Не удалось открыть stdout Streamlink".to_string())?;
    let stderr = child.stderr.take().ok_or_else(|| "Не удалось открыть stderr Streamlink".to_string())?;
    let (sender, mut receiver) = mpsc::unbounded_channel();
    spawn_proxy_output(stdout, app_dir.to_path_buf(), "stdout", sender.clone());
    spawn_proxy_output(stderr, app_dir.to_path_buf(), "stderr", sender);
    let local_url = match timeout(Duration::from_secs(30), receiver.recv()).await {
        Ok(Some(value)) => value,
        Ok(None) => {
            let _ = child.kill().await;
            return Err("Streamlink завершился до запуска локального видеопотока".to_string());
        }
        Err(_) => {
            let _ = child.kill().await;
            write_log(app_dir, "Streamlink: timed out while waiting for local HTTP server URL in stdout and stderr");
            return Err("Streamlink не сообщил адрес локального видеопотока. Проверьте streamlink-multistream.log".to_string());
        }
    };
    write_log(app_dir, &format!("Streamlink: local HTTP relay ready at {local_url}; elapsed_ms={}", started_at.elapsed().as_millis()));
    Ok((child, local_url))
}

fn spawn_proxy_output<R>(output: R, app_dir: PathBuf, channel: &'static str, sender: mpsc::UnboundedSender<String>)
where
    R: AsyncRead + Unpin + Send + 'static,
{
    tokio::spawn(async move {
        let mut lines = BufReader::new(output).lines();
        while let Ok(Some(line)) = lines.next_line().await {
            write_log(&app_dir, &format!("Streamlink {channel}: {line}"));
            if let Some(url) = extract_external_http_url(&line) {
                let _ = sender.send(url);
            }
        }
    });
}

fn extract_external_http_url(line: &str) -> Option<String> {
    let marker = "http://127.0.0.1:";
    let start = line.find(marker)?;
    let value = &line[start..];
    let end = value.find(|character: char| character.is_whitespace() || character == '\u{1b}' || character == '\'' || character == '"').unwrap_or(value.len());
    let url = value[..end].trim_end_matches([',', ';', ')', ']']);
    if url.starts_with(marker) && url[marker.len()..].chars().take_while(|character| character.is_ascii_digit()).count() > 0 {
        Some(url.to_string())
    } else {
        None
    }
}

fn terminate_streamlink_process_tree(child: &mut Child) {
    if let Some(pid) = child.id() {
        terminate_process_tree(pid);
    }
}

async fn run_streamlink(executable: &Path, arguments: &[&str], limit: Duration) -> Result<ProcessOutput, String> {
    let mut command = Command::new(executable);
    command
        .args(arguments)
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped());

    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        command.as_std_mut().creation_flags(0x08000000);
    }

    let mut child = command
        .kill_on_drop(true)
        .spawn()
        .map_err(|error| format!("Не удалось запустить Streamlink: {error}"))?;

    let mut stdout = child.stdout.take().ok_or_else(|| "Не удалось открыть stdout Streamlink".to_string())?;
    let mut stderr = child.stderr.take().ok_or_else(|| "Не удалось открыть stderr Streamlink".to_string())?;
    let stdout_task = tokio::spawn(async move {
        let mut bytes = Vec::new();
        let _ = stdout.read_to_end(&mut bytes).await;
        bytes
    });
    let stderr_task = tokio::spawn(async move {
        let mut bytes = Vec::new();
        let _ = stderr.read_to_end(&mut bytes).await;
        bytes
    });

    let status = match timeout(limit, child.wait()).await {
        Ok(Ok(status)) => status,
        Ok(Err(error)) => {
            terminate_streamlink_process_tree(&mut child);
            let _ = child.kill().await;
            let _ = child.wait().await;
            let _ = stdout_task.await;
            let _ = stderr_task.await;
            return Err(format!("Ошибка ожидания Streamlink: {error}"));
        }
        Err(_) => {
            terminate_streamlink_process_tree(&mut child);
            let _ = child.kill().await;
            let _ = child.wait().await;
            let _ = stdout_task.await;
            let _ = stderr_task.await;
            return Err("Истекло время ожидания Streamlink".to_string());
        }
    };

    let stdout = stdout_task.await.unwrap_or_default();
    let stderr = stderr_task.await.unwrap_or_default();
    Ok(ProcessOutput { status, stdout, stderr })
}

fn find_streamlink_cli(app_dir: &Path) -> Option<PathBuf> {
    let direct = [
        app_dir.join("tools").join("streamlink").join("streamlink.exe"),
        app_dir.join("tools").join("streamlink").join("bin").join("streamlink.exe"),
        app_dir.join("streamlink.exe"),
    ];
    for path in direct {
        if path.is_file() {
            return Some(path);
        }
    }
    let root = app_dir.join("tools").join("streamlink");
    if root.is_dir() {
        let mut pending = vec![root];
        while let Some(directory) = pending.pop() {
            if let Ok(entries) = fs::read_dir(directory) {
                for entry in entries.flatten() {
                    let path = entry.path();
                    if path.is_file() && path.file_name().and_then(|name| name.to_str()).map(|name| name.eq_ignore_ascii_case("streamlink.exe")).unwrap_or(false) {
                        return Some(path);
                    }
                    if path.is_dir() {
                        pending.push(path);
                    }
                }
            }
        }
    }
    std::env::var_os("PATH").and_then(|path| {
        std::env::split_paths(&path).map(|directory| directory.join("streamlink.exe")).find(|candidate| candidate.is_file())
    })
}

fn find_streamlink(app_dir: &Path) -> Option<PathBuf> {
    let direct = [
        app_dir.join("tools").join("streamlink").join("streamlinkw.exe"),
        app_dir.join("tools").join("streamlink").join("streamlink.exe"),
        app_dir.join("tools").join("streamlink").join("bin").join("streamlinkw.exe"),
        app_dir.join("tools").join("streamlink").join("bin").join("streamlink.exe"),
        app_dir.join("streamlinkw.exe"),
        app_dir.join("streamlink.exe"),
    ];
    for path in direct {
        if path.is_file() {
            return Some(path);
        }
    }

    let root = app_dir.join("tools").join("streamlink");
    let mut console_fallback = None;
    if root.is_dir() {
        let mut pending = vec![root];
        while let Some(directory) = pending.pop() {
            let entries = fs::read_dir(directory).ok()?;
            for entry in entries.flatten() {
                let path = entry.path();
                if path.is_file() {
                    match path.file_name().and_then(|name| name.to_str()).map(str::to_ascii_lowercase).as_deref() {
                        Some("streamlinkw.exe") => return Some(path),
                        Some("streamlink.exe") if console_fallback.is_none() => console_fallback = Some(path),
                        _ => {}
                    }
                } else if path.is_dir() {
                    pending.push(path);
                }
            }
        }
    }
    if console_fallback.is_some() {
        return console_fallback;
    }

    std::env::var_os("PATH").and_then(|path| {
        std::env::split_paths(&path)
            .flat_map(|directory| [directory.join("streamlinkw.exe"), directory.join("streamlink.exe")])
            .find(|candidate| candidate.is_file())
    })
}

pub fn http_client() -> Result<Client, String> {
    Client::builder()
        .user_agent(USER_AGENT_VALUE)
        .redirect(reqwest::redirect::Policy::limited(8))
        .timeout(Duration::from_secs(15))
        .build()
        .map_err(|error| format!("Не удалось создать HTTP-клиент: {error}"))
}

pub fn app_directory() -> Result<PathBuf, String> {
    let executable = std::env::current_exe().map_err(|error| error.to_string())?;
    executable.parent().map(Path::to_path_buf).ok_or_else(|| "Не удалось определить каталог приложения".to_string())
}

pub fn write_log(app_dir: &Path, message: &str) {
    use std::io::Write;
    use std::sync::{Mutex, OnceLock};
    static LOG_LOCK: OnceLock<Mutex<()>> = OnceLock::new();
    static SECRET_QUERY: OnceLock<Regex> = OnceLock::new();
    let guard = LOG_LOCK.get_or_init(|| Mutex::new(())).lock().unwrap_or_else(|error| error.into_inner());
    let logs_dir = app_dir.join("logs");
    if fs::create_dir_all(&logs_dir).is_err() {
        drop(guard);
        return;
    }
    let path = logs_dir.join("streamlink-multistream.log");
    let backup = logs_dir.join("streamlink-multistream.previous.log");
    if fs::metadata(&path).map(|metadata| metadata.len() >= 12 * 1024 * 1024).unwrap_or(false) {
        let _ = fs::remove_file(&backup);
        let _ = fs::rename(&path, &backup);
    }
    let sanitized = SECRET_QUERY.get_or_init(|| {
        Regex::new(r"(?i)([?&](?:access_token|token|sig|signature|auth|authorization|jwt|key|session|password)=)[^&\s]+").unwrap()
    }).replace_all(message, "$1[redacted]");
    if let Ok(mut file) = fs::OpenOptions::new().create(true).append(true).open(path) {
        let stamp = chrono_like_timestamp();
        let _ = writeln!(file, "[{stamp}] {sanitized}");
    }
    drop(guard);
}

fn chrono_like_timestamp() -> String {
    let elapsed = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default();
    format!("unix:{}.{:03}", elapsed.as_secs(), elapsed.subsec_millis())
}