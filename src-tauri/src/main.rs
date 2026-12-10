#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod backend;
mod video_host;
mod vlc;

use backend::{ChannelEntry, ChannelMeta};
use reqwest::Client;
use base64::Engine;
use sha2::{Digest, Sha256};
use std::fs;
use serde::Serialize;
use std::collections::{HashMap, HashSet};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU64, Ordering};
use std::sync::{Mutex, MutexGuard};
use std::ptr::null_mut;
use std::time::{Duration, Instant};
use sysinfo::{Networks, Pid, ProcessRefreshKind, ProcessesToUpdate, System};
use tokio::process::Child;
use tauri::{AppHandle, Emitter, Manager, PhysicalPosition, PhysicalSize, RunEvent, State};
use tauri::webview::WebviewWindow;
use video_host::VideoHost;
use vlc::{PlaybackState, VlcPlayer};

#[cfg(target_os = "windows")]
use windows_sys::Win32::Foundation::HWND;
#[cfg(target_os = "windows")]
use windows_sys::Win32::UI::Shell::ShellExecuteW;
#[cfg(target_os = "windows")]
use windows_sys::Win32::UI::WindowsAndMessaging::{
    GetWindowLongPtrW, SetWindowLongPtrW, SetWindowPos, GWLP_HWNDPARENT, GWL_EXSTYLE, SWP_FRAMECHANGED,
    SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOSIZE, SWP_NOZORDER, SW_SHOWNORMAL,
    WS_EX_NOACTIVATE, WS_EX_TOOLWINDOW,
};

struct AppState {
    app_dir: PathBuf,
    client: Client,
    channels: Mutex<Vec<ChannelEntry>>,
    metadata: Mutex<HashMap<String, ChannelMeta>>,
    player: Mutex<VlcPlayer>,
    streamlink: Mutex<Option<Child>>,
    video: Mutex<Option<VideoHost>>,
    session: AtomicU64,
    current_url: Mutex<Option<String>>,
    audio_only: AtomicBool,
    volume: AtomicI32,
    global_quality: Mutex<String>,
    system: Mutex<System>,
    system_stats: Mutex<SystemStats>,
    networks: Mutex<Networks>,
    last_network_sample: Mutex<Instant>,
    network_session_download_bytes: AtomicU64,
    network_session_upload_bytes: AtomicU64,
    internet_known: AtomicBool,
    internet_online: AtomicBool,
    internet_latency_ms: AtomicU64,
    last_diagnostic_log: Mutex<Instant>,
}

#[derive(Clone, Serialize)]
#[serde(rename_all = "camelCase")]
struct NasralStreamer {
    name: &'static str,
    urls: &'static [&'static str],
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct StartupInfo {
    ready: bool,
    error: Option<String>,
}

#[derive(Clone, Default, Serialize)]
#[serde(rename_all = "camelCase")]
struct SystemStats {
    app_cpu_percent: f32,
    app_ram_mb: u64,
    main_process_cpu_percent: f32,
    main_process_ram_mb: u64,
    webview2_cpu_percent: f32,
    webview2_ram_mb: u64,
    webview2_process_count: usize,
    streamlink_cpu_percent: f32,
    streamlink_ram_mb: u64,
    cpu_cores: usize,
    process_count: usize,
    streamlink_running: bool,
    internet_known: bool,
    internet_online: bool,
    internet_latency_ms: u64,
    network_download_bytes_sec: u64,
    network_upload_bytes_sec: u64,
    network_session_download_mb: u64,
    network_session_upload_mb: u64,
}

const NASRAL: [NasralStreamer; 16] = [
    NasralStreamer { name: "mistaFaker", urls: &["https://www.twitch.tv/mistafaker"] },
    NasralStreamer { name: "melharucos", urls: &["https://www.twitch.tv/melharucos", "https://w.tv/kuboeb"] },
    NasralStreamer { name: "KarmikKoala", urls: &["https://www.twitch.tv/karmikkoala"] },
    NasralStreamer { name: "VJLinktopgamer", urls: &["https://kick.com/vjlinktopgamer", "https://live.vkvideo.ru/vjlinklive"] },
    NasralStreamer { name: "Lasqa", urls: &["https://live.vkvideo.ru/lasqa", "https://www.twitch.tv/lasqa"] },
    NasralStreamer { name: "Praden", urls: &["https://www.twitch.tv/praden", "https://w.tv/praden"] },
    NasralStreamer { name: "Maddyson", urls: &["https://kick.com/maddyson", "https://w.tv/maddyson"] },
    NasralStreamer { name: "Dunduk", urls: &["https://www.twitch.tv/dunduk", "https://w.tv/dunduk"] },
    NasralStreamer { name: "Arrowwoods", urls: &["https://www.twitch.tv/arrowwoods", "https://goodgame.ru/Arrowwood/"] },
    NasralStreamer { name: "ViktorZu", urls: &["https://www.twitch.tv/viktorzu", "https://live.vkvideo.ru/viktorzu"] },
    NasralStreamer { name: "Dawgonosik", urls: &["https://www.twitch.tv/Dawgonosik", "https://w.tv/mishamedvedka"] },
    NasralStreamer { name: "AlinaRinRin", urls: &["https://www.twitch.tv/alinarinrin", "https://live.vkvideo.ru/alinarin"] },
    NasralStreamer { name: "Charmy_Games", urls: &["https://kick.com/charmy-games", "https://live.vkvideo.ru/charmygames"] },
    NasralStreamer { name: "nenormova", urls: &["https://www.twitch.tv/nenormova", "https://w.tv/nenormova"] },
    NasralStreamer { name: "GladValakas", urls: &["https://kick.com/gladvalakaspwnz"] },
    NasralStreamer { name: "ozon689games3", urls: &["https://kick.com/ozon689games3"] },
];

#[derive(Debug)]
struct SetupError(String);

impl std::fmt::Display for SetupError {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        formatter.write_str(&self.0)
    }
}

impl std::error::Error for SetupError {}

fn terminate_streamlink_child(child: &mut Child) {
    if let Some(pid) = child.id() {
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
            let _ = child.start_kill();
        }
    } else {
        let _ = child.start_kill();
    }
}

fn preserve_previous_metadata(current: &mut ChannelMeta, previous: Option<&ChannelMeta>) {
    let Some(previous) = previous else {
        return;
    };
    if !current.status_known {
        current.status_known = previous.status_known;
        current.is_live = previous.is_live;
        if current.title.is_empty() {
            current.title = previous.title.clone();
        }
        if current.category.is_empty() {
            current.category = previous.category.clone();
        }
    }
    if current.is_live && current.live_started_at.is_none() {
        current.live_started_at = previous.live_started_at.clone();
    }
    if current.is_live && current.viewer_count.is_none() {
        current.viewer_count = previous.viewer_count;
    }
    if current.avatar_url.is_empty() {
        current.avatar_url = previous.avatar_url.clone();
    }
    if current.avatar_data.is_none()
        && (current.avatar_url == previous.avatar_url || current.avatar_url.is_empty())
    {
        current.avatar_data = previous.avatar_data.clone();
    }
}

fn lock<'a, T>(mutex: &'a Mutex<T>) -> Result<MutexGuard<'a, T>, String> {
    mutex.lock().map_err(|_| "Внутренняя блокировка приложения повреждена".to_string())
}

fn main_window(app: &AppHandle) -> Result<WebviewWindow, String> {
    app.get_webview_window("main").ok_or_else(|| "Главное окно не найдено".to_string())
}

#[tauri::command]
fn get_channels(state: State<'_, AppState>) -> Result<Vec<ChannelEntry>, String> {
    Ok(lock(&state.channels)?.clone())
}

#[tauri::command]
fn get_nasral() -> Vec<NasralStreamer> {
    NASRAL.to_vec()
}

#[tauri::command]
fn get_metadata(state: State<'_, AppState>) -> Result<Vec<ChannelMeta>, String> {
    let metadata = lock(&state.metadata)?;
    Ok(metadata.values().cloned().collect())
}

#[tauri::command]
fn get_startup_info(state: State<'_, AppState>) -> Result<StartupInfo, String> {
    let plugin_dir = if state.app_dir.join("vlc").join("plugins").is_dir() {
        state.app_dir.join("vlc").join("plugins")
    } else {
        state.app_dir.join("plugins")
    };
    let ready = state.app_dir.join("libvlc.dll").is_file()
        && state.app_dir.join("libvlccore.dll").is_file()
        && plugin_dir.is_dir();
    Ok(StartupInfo {
        ready,
        error: if ready { None } else { Some("Не найдены файлы VLC или папка plugins рядом с приложением".to_string()) },
    })
}

#[tauri::command]
fn add_channel(raw: String, state: State<'_, AppState>) -> Result<ChannelEntry, String> {
    let url = backend::normalize_url(&raw)?;
    let name = backend::channel_name(&url);
    if name.is_empty() {
        return Err("Не удалось определить имя канала из ссылки".to_string());
    }
    let quality = lock(&state.global_quality)?.clone();
    let mut channels = lock(&state.channels)?;
    if channels.iter().any(|entry| entry.url.eq_ignore_ascii_case(&url)) {
        return Err("Этот канал уже добавлен".to_string());
    }
    let entry = ChannelEntry {
        name,
        url,
        quality,
    };
    channels.push(entry.clone());
    backend::save_channels(&state.app_dir, &channels)?;
    Ok(entry)
}

#[tauri::command]
fn delete_channel(url: String, state: State<'_, AppState>) -> Result<(), String> {
    {
        let mut channels = lock(&state.channels)?;
        channels.retain(|entry| entry.url != url);
        backend::save_channels(&state.app_dir, &channels)?;
    }
    lock(&state.metadata)?.remove(&url);
    let mut current = lock(&state.current_url)?;
    if current.as_deref() == Some(&url) {
        state.session.fetch_add(1, Ordering::AcqRel);
        lock(&state.player)?.stop();
        if let Some(mut child) = lock(&state.streamlink)?.take() {
            terminate_streamlink_child(&mut child);
        }
        if let Some(video) = lock(&state.video)?.as_ref() {
            video.set_visible(false);
        }
        *current = None;
        state.audio_only.store(false, Ordering::Release);
    }
    Ok(())
}

#[tauri::command]
fn get_global_quality(state: State<'_, AppState>) -> Result<String, String> {
    Ok(lock(&state.global_quality)?.clone())
}

#[tauri::command]
fn set_global_quality(quality: String, state: State<'_, AppState>) -> Result<(), String> {
    if !backend::valid_quality(&quality) {
        return Err("Неизвестное качество потока".to_string());
    }
    {
        let mut channels = lock(&state.channels)?;
        for entry in channels.iter_mut() {
            entry.quality = quality.clone();
        }
        backend::save_channels(&state.app_dir, &channels)?;
    }
    backend::save_global_quality(&state.app_dir, &quality)?;
    *lock(&state.global_quality)? = quality;
    Ok(())
}

#[tauri::command]
async fn refresh_channel(url: String, state: State<'_, AppState>) -> Result<ChannelMeta, String> {
    let client = state.client.clone();
    let app_dir = state.app_dir.clone();
    let allow_status_probe = lock(&state.current_url)?.is_none();
    let mut meta = backend::refresh_channel(&client, &app_dir, &url, allow_status_probe).await;
    {
        let mut metadata = lock(&state.metadata)?;
        preserve_previous_metadata(&mut meta, metadata.get(&url));
        metadata.insert(url, meta.clone());
    }
    Ok(meta)
}

#[tauri::command]
async fn refresh_all(state: State<'_, AppState>) -> Result<Vec<ChannelMeta>, String> {
    let urls = lock(&state.channels)?.iter().map(|entry| entry.url.clone()).collect::<Vec<_>>();
    let client = state.client.clone();
    let app_dir = state.app_dir.clone();
    let mut results = Vec::with_capacity(urls.len());
    let allow_status_probe = lock(&state.current_url)?.is_none();
    for url in urls {
        let mut meta = backend::refresh_channel(&client, &app_dir, &url, allow_status_probe).await;
        {
            let mut metadata = lock(&state.metadata)?;
            preserve_previous_metadata(&mut meta, metadata.get(&url));
            metadata.insert(url, meta.clone());
        }
        results.push(meta);
    }
    Ok(results)
}

#[tauri::command]
async fn play_stream(url: String, quality: Option<String>, live_edge: Option<bool>, app: AppHandle, state: State<'_, AppState>) -> Result<String, String> {
    let selected_quality = match quality {
        Some(value) => value,
        None => lock(&state.global_quality)?.clone(),
    };
    if !backend::valid_quality(&selected_quality) {
        return Err("Неизвестное качество потока".to_string());
    }
    let (platform, supported) = backend::platform_for_url(&url);
    if !supported {
        return Err(format!("{platform} пока нельзя воспроизвести через Streamlink"));
    }
    {
        let metadata = lock(&state.metadata)?;
        let meta = metadata.get(&url).ok_or_else(|| "Сначала дождись проверки эфира".to_string())?;
        if !meta.status_known || !meta.is_live {
            return Err("Канал сейчас не в эфире".to_string());
        }
    }

    let session = state.session.fetch_add(1, Ordering::AcqRel) + 1;
    let app_dir = state.app_dir.clone();
    if let Some(mut previous) = lock(&state.streamlink)?.take() {
        terminate_streamlink_child(&mut previous);
    }
    let (mut streamlink_child, stream_url) = match backend::start_streamlink_proxy(&app_dir, &url, &selected_quality, live_edge.unwrap_or(false)).await {
        Ok(result) => result,
        Err(error) => {
            backend::write_log(&app_dir, &format!("Playback: Streamlink local relay failed: {error}"));
            return Err(error);
        }
    };
    if state.session.load(Ordering::Acquire) != session {
        let _ = streamlink_child.start_kill();
        return Err("Запуск потока отменён".to_string());
    }

    let volume = state.volume.load(Ordering::Acquire);
    let video_hwnd = {
        let mut video = lock(&state.video)?;
        if video.is_none() {
            let window = main_window(&app)?;
            backend::write_log(&app_dir, "Playback: requesting native video surface on the main thread");
            let created = create_video_host_on_main_thread(&window)?;
            backend::write_log(&app_dir, "Playback: native video surface created on the main thread");
            if let Some(error) = created.overlay_error() {
                backend::write_log(&app_dir, &format!("Playback: native control overlay unavailable (Win32 error {error}); continuing with video-only surface"));
            }
            created.set_visible(false);
            *video = Some(created);
            video_host::set_app_handle(app.clone());
            backend::write_log(&app_dir, "Playback: native video surface created");
        }
        video.as_ref().ok_or_else(|| "Не удалось создать видеоповерхность".to_string())?.video_hwnd()
    };
    {
        let mut player = lock(&state.player)?;
        if !player.is_ready() {
            backend::write_log(&app_dir, "Playback: loading VLC runtime");
            let mut initialized = VlcPlayer::new(&app_dir)?;
            backend::write_log(&app_dir, "Playback: VLC runtime initialized");
            initialized.set_hwnd(video_hwnd)?;
            backend::write_log(&app_dir, "Playback: VLC connected to the native video surface");
            *player = initialized;
        }
        if let Err(error) = player.open_stream(&stream_url, volume) {
            backend::write_log(&app_dir, &format!("Playback: VLC could not open stream: {error}"));
            return Err(error);
        }
        backend::write_log(&app_dir, "Playback: VLC accepted the resolved stream URL");
    }
    if state.session.load(Ordering::Acquire) != session {
        lock(&state.player)?.stop();
        let _ = streamlink_child.start_kill();
        return Err("Запуск потока отменён".to_string());
    }
    if let Some(mut previous) = lock(&state.streamlink)?.replace(streamlink_child) {
        terminate_streamlink_child(&mut previous);
    }
    *lock(&state.current_url)? = Some(url);
    state.audio_only.store(selected_quality == "audio_only", Ordering::Release);
    Ok(stream_url)
}

#[tauri::command]
fn stop_stream(state: State<'_, AppState>) -> Result<(), String> {
    state.session.fetch_add(1, Ordering::AcqRel);
    lock(&state.player)?.stop();
    if let Some(mut child) = lock(&state.streamlink)?.take() {
        terminate_streamlink_child(&mut child);
    }
    if let Some(video) = lock(&state.video)?.as_ref() {
        video.set_visible(false);
    }
    *lock(&state.current_url)? = None;
    state.audio_only.store(false, Ordering::Release);
    Ok(())
}

fn last_frame_path(app_dir: &PathBuf, url: &str) -> PathBuf {
    let digest = Sha256::digest(url.as_bytes());
    let key = digest.iter().map(|byte| format!("{byte:02x}")).collect::<String>();
    app_dir.join("cache").join("last_frames").join(format!("{key}.png"))
}

fn read_last_frame(path: &PathBuf) -> Result<Option<String>, String> {
    if !path.is_file() {
        return Ok(None);
    }
    let bytes = fs::read(path).map_err(|error| format!("Не удалось прочитать сохранённый кадр: {error}"))?;
    if bytes.is_empty() {
        return Ok(None);
    }
    Ok(Some(format!("data:image/png;base64,{}", base64::engine::general_purpose::STANDARD.encode(bytes))))
}

#[tauri::command]
async fn capture_last_frame(state: State<'_, AppState>) -> Result<bool, String> {
    let Some(url) = lock(&state.current_url)?.clone() else {
        return Ok(false);
    };
    let path = last_frame_path(&state.app_dir, &url);
    let parent = path.parent().ok_or_else(|| "Не удалось определить папку снимков".to_string())?;
    fs::create_dir_all(parent).map_err(|error| format!("Не удалось создать папку снимков: {error}"))?;
    let temporary = path.with_file_name(format!(
        "{}.pending-{}.png",
        path.file_stem().and_then(|value| value.to_str()).unwrap_or("frame"),
        std::process::id()
    ));
    let _ = fs::remove_file(&temporary);
    {
        let player = lock(&state.player)?;
        let playback = player.state(state.audio_only.load(Ordering::Acquire));
        if !playback.has_video || playback.displayed_video_frames <= 0 {
            return Ok(path.is_file());
        }
        if let Err(error) = player.take_snapshot(&temporary) {
            backend::write_log(&state.app_dir, &format!("Snapshot: capture request failed for {url}: {error}"));
            return Ok(path.is_file());
        }
    }
    let mut previous_size = 0u64;
    let mut stable_reads = 0u8;
    let mut ready = false;
    for _ in 0..32 {
        tokio::time::sleep(Duration::from_millis(40)).await;
        let size = fs::metadata(&temporary).map(|metadata| metadata.len()).unwrap_or(0);
        if size > 128 && size == previous_size {
            stable_reads = stable_reads.saturating_add(1);
            if stable_reads >= 2 {
                ready = true;
                break;
            }
        } else {
            stable_reads = 0;
        }
        previous_size = size;
    }
    if !ready {
        let _ = fs::remove_file(&temporary);
        backend::write_log(&state.app_dir, &format!("Snapshot: timed out waiting for VLC image for {url}; keeping previous frame"));
        return Ok(path.is_file());
    }
    fs::copy(&temporary, &path).map_err(|error| format!("Не удалось сохранить последний кадр: {error}"))?;
    let _ = fs::remove_file(&temporary);
    backend::write_log(&state.app_dir, &format!("Snapshot: saved stable last frame for {url}"));
    Ok(true)
}

#[tauri::command]
fn get_last_frame(url: String, state: State<'_, AppState>) -> Result<Option<String>, String> {
    read_last_frame(&last_frame_path(&state.app_dir, &url))
}

#[tauri::command]
fn toggle_pause(state: State<'_, AppState>) -> Result<bool, String> {
    let player = lock(&state.player)?;
    let current = player.state(state.audio_only.load(Ordering::Acquire)).paused;
    drop(player);
    lock(&state.player)?.set_paused(!current)
}

#[tauri::command]
fn set_volume(value: i32, state: State<'_, AppState>) -> Result<i32, String> {
    let volume = value.clamp(0, 100);
    state.volume.store(volume, Ordering::Release);
    lock(&state.player)?.set_volume(volume)?;
    Ok(volume)
}

#[tauri::command]
fn get_volume(state: State<'_, AppState>) -> i32 {
    state.volume.load(Ordering::Acquire)
}

#[tauri::command]
fn log_playback_timing(
    stage: String,
    elapsed_ms: u64,
    width: u32,
    height: u32,
    displayed_frames: u32,
    state: State<'_, AppState>,
) -> Result<(), String> {
    if !matches!(
        stage.as_str(),
        "previous_stream_stopped" | "streamlink_vlc_started" | "video_ready" | "audio_playing" | "playback_error" | "playback_start_timeout"
    ) {
        return Err("Неизвестный этап диагностики воспроизведения".to_string());
    }
    backend::write_log(
        &state.app_dir,
        &format!("PLAYBACK_TIMING stage={stage} elapsed_ms={elapsed_ms} resolution={width}x{height} displayed_frames={displayed_frames}"),
    );
    Ok(())
}

#[tauri::command]
fn get_playback_state(state: State<'_, AppState>) -> Result<PlaybackState, String> {
    let player = lock(&state.player)?;
    Ok(player.state(state.audio_only.load(Ordering::Acquire)))
}

#[tauri::command]
fn get_system_stats(state: State<'_, AppState>) -> Result<SystemStats, String> {
    let mut stats = lock(&state.system_stats)?.clone();
    stats.internet_known = state.internet_known.load(Ordering::Acquire);
    stats.internet_online = state.internet_online.load(Ordering::Acquire);
    stats.internet_latency_ms = state.internet_latency_ms.load(Ordering::Acquire);
    Ok(stats)
}

async fn probe_connectivity(client: &Client, url: &str) -> Option<u64> {
    let started = Instant::now();
    let response = client.get(url).timeout(Duration::from_millis(1200)).send().await.ok()?;
    if response.status().is_success() {
        Some(started.elapsed().as_millis().max(1) as u64)
    } else {
        None
    }
}

async fn check_internet(client: &Client) -> (bool, u64) {
    let (google, cloudflare, github) = tokio::join!(
        probe_connectivity(client, "https://www.google.com/generate_204"),
        probe_connectivity(client, "https://www.cloudflare.com/cdn-cgi/trace"),
        probe_connectivity(client, "https://api.github.com/")
    );
    match [google, cloudflare, github].into_iter().flatten().min() {
        Some(latency) => (true, latency),
        None => (false, 0),
    }
}

fn collect_system_stats(state: &AppState) -> Result<(), String> {
    let (download_delta, upload_delta) = {
        let mut networks = lock(&state.networks)?;
        networks.refresh(true);
        networks.iter().fold((0u64, 0u64), |(download, upload), (_, data)| {
            (download.saturating_add(data.received()), upload.saturating_add(data.transmitted()))
        })
    };
    state.network_session_download_bytes.fetch_add(download_delta, Ordering::AcqRel);
    state.network_session_upload_bytes.fetch_add(upload_delta, Ordering::AcqRel);
    let network_elapsed = {
        let mut previous = lock(&state.last_network_sample)?;
        let elapsed = previous.elapsed().as_secs_f64().max(0.001);
        *previous = Instant::now();
        elapsed
    };
    let download_rate = (download_delta as f64 / network_elapsed) as u64;
    let upload_rate = (upload_delta as f64 / network_elapsed) as u64;
    let streamlink_pid = lock(&state.streamlink)?.as_ref().and_then(|child| child.id()).map(Pid::from_u32);
    let app_pid = Pid::from_u32(std::process::id());

    let (stats, process_details) = {
        let mut system = lock(&state.system)?;
        system.refresh_processes_specifics(
            ProcessesToUpdate::All,
            true,
            ProcessRefreshKind::nothing().with_cpu().with_memory(),
        );

        let cores = system.cpus().len().max(1);
        let processes = system.processes();
        let mut application_pids = HashSet::new();
        application_pids.insert(app_pid);
        if let Some(pid) = streamlink_pid {
            application_pids.insert(pid);
        }

        loop {
            let additions = processes.iter()
                .filter_map(|(pid, process)| {
                    if application_pids.contains(pid) {
                        return None;
                    }
                    process.parent()
                        .filter(|parent| application_pids.contains(parent))
                        .map(|_| *pid)
                })
                .collect::<Vec<_>>();
            if additions.is_empty() {
                break;
            }
            let previous_count = application_pids.len();
            application_pids.extend(additions);
            if application_pids.len() == previous_count {
                break;
            }
        }

        let main_process = system.process(app_pid);
        let streamlink_process = streamlink_pid.and_then(|pid| system.process(pid));
        let main_cpu = main_process.map(|process| process.cpu_usage() / cores as f32).unwrap_or(0.0);
        let main_memory = main_process.map(|process| process.memory() / 1024 / 1024).unwrap_or(0);
        let streamlink_cpu = streamlink_process.map(|process| process.cpu_usage() / cores as f32).unwrap_or(0.0);
        let streamlink_memory = streamlink_process.map(|process| process.memory() / 1024 / 1024).unwrap_or(0);

        let mut app_cpu_total = 0.0;
        let mut app_memory_total = 0u64;
        let mut webview_cpu_total = 0.0;
        let mut webview_memory_total = 0u64;
        let mut webview_count = 0usize;
        let mut details = Vec::new();

        for pid in &application_pids {
            let Some(process) = system.process(*pid) else {
                continue;
            };
            let cpu = process.cpu_usage();
            let memory = process.memory();
            app_cpu_total += cpu;
            app_memory_total += memory;
            if process.name().to_string_lossy().eq_ignore_ascii_case("msedgewebview2.exe") {
                webview_cpu_total += cpu;
                webview_memory_total += memory;
                webview_count += 1;
            }
            let parent = process.parent().map(|value| value.to_string()).unwrap_or_else(|| "none".to_string());
            details.push(format!(
                "pid={} parent={} name={} cpu={:.1}% ram={}MB",
                pid,
                parent,
                process.name().to_string_lossy(),
                cpu / cores as f32,
                memory / 1024 / 1024
            ));
        }
        details.sort();

        let stats = SystemStats {
            app_cpu_percent: app_cpu_total / cores as f32,
            app_ram_mb: app_memory_total / 1024 / 1024,
            main_process_cpu_percent: main_cpu,
            main_process_ram_mb: main_memory,
            webview2_cpu_percent: webview_cpu_total / cores as f32,
            webview2_ram_mb: webview_memory_total / 1024 / 1024,
            webview2_process_count: webview_count,
            streamlink_cpu_percent: streamlink_cpu,
            streamlink_ram_mb: streamlink_memory,
            cpu_cores: cores,
            process_count: application_pids.len(),
            streamlink_running: streamlink_process.is_some(),
            internet_known: state.internet_known.load(Ordering::Acquire),
            internet_online: state.internet_online.load(Ordering::Acquire),
            internet_latency_ms: state.internet_latency_ms.load(Ordering::Acquire),
            network_download_bytes_sec: download_rate,
            network_upload_bytes_sec: upload_rate,
            network_session_download_mb: state.network_session_download_bytes.load(Ordering::Acquire) / 1024 / 1024,
            network_session_upload_mb: state.network_session_upload_bytes.load(Ordering::Acquire) / 1024 / 1024,
        };
        (stats, details)
    };

    *lock(&state.system_stats)? = stats.clone();
    let should_log = {
        let mut last = lock(&state.last_diagnostic_log)?;
        if last.elapsed() >= Duration::from_secs(60) {
            *last = Instant::now();
            true
        } else {
            false
        }
    };

    if should_log {
        let current_url = lock(&state.current_url)?.clone();
        let quality = lock(&state.global_quality)?.clone();
        let audio_only = state.audio_only.load(Ordering::Acquire);
        let playback = lock(&state.player)?.state(audio_only);
        let active_channel = current_url.as_deref().map(|url| {
            let (platform, _) = backend::platform_for_url(url);
            format!("{platform}/{}", backend::channel_name(url))
        }).unwrap_or_else(|| "none".to_string());
        backend::write_log(&state.app_dir, &format!(
            "DIAGNOSTICS app_cpu={:.1}% app_ram={}MB processes={} main_cpu={:.1}% main_ram={}MB webview2_processes={} webview2_cpu={:.1}% webview2_ram={}MB streamlink_running={} streamlink_cpu={:.1}% streamlink_ram={}MB cores={} channel={} quality={} vlc_state={} vlc_time_ms={} video={}x{} playing={} paused={} has_time={} vlc_stats={} decoded_frames={} displayed_frames={} lost_frames={} demux_discontinuities={} demux_corrupted={} error={}",
            stats.app_cpu_percent,
            stats.app_ram_mb,
            stats.process_count,
            stats.main_process_cpu_percent,
            stats.main_process_ram_mb,
            stats.webview2_process_count,
            stats.webview2_cpu_percent,
            stats.webview2_ram_mb,
            stats.streamlink_running,
            stats.streamlink_cpu_percent,
            stats.streamlink_ram_mb,
            stats.cpu_cores,
            active_channel,
            quality,
            playback.native_state,
            playback.time_ms,
            playback.video_width,
            playback.video_height,
            playback.playing,
            playback.paused,
            playback.has_time,
            playback.stats_available,
            playback.decoded_video_frames,
            playback.displayed_video_frames,
            playback.lost_video_frames,
            playback.demux_discontinuities,
            playback.demux_corrupted,
            playback.error.as_deref().unwrap_or("none")
        ));
        for detail in process_details {
            backend::write_log(&state.app_dir, &format!("APP_PROCESS {detail}"));
        }
    }
    Ok(())
}

#[tauri::command]
fn set_video_bounds(x: i32, y: i32, width: i32, height: i32, state: State<'_, AppState>) -> Result<(), String> {
    if let Some(video) = lock(&state.video)?.as_ref() {
        video.set_bounds(x, y, width, height);
    }
    Ok(())
}

#[tauri::command]
fn set_video_visible(visible: bool, state: State<'_, AppState>) -> Result<(), String> {
    if let Some(video) = lock(&state.video)?.as_ref() {
        video.set_visible(visible);
    }
    Ok(())
}

#[tauri::command]
fn set_player_overlay_bounds(
    x: i32,
    y: i32,
    width: i32,
    height: i32,
    visible: bool,
    app: AppHandle,
) -> Result<(), String> {
    let overlay = app.get_webview_window("player-overlay").ok_or_else(|| "Окно управления плеером не найдено".to_string())?;
    overlay.set_position(PhysicalPosition::new(x, y)).map_err(|error| error.to_string())?;
    overlay.set_size(PhysicalSize::new(width.max(1) as u32, height.max(1) as u32)).map_err(|error| error.to_string())?;
    if visible {
        overlay.show().map_err(|error| error.to_string())?;
    } else {
        overlay.hide().map_err(|error| error.to_string())?;
    }
    Ok(())
}

#[tauri::command]
fn window_minimize(app: AppHandle) -> Result<(), String> {
    main_window(&app)?.minimize().map_err(|error| error.to_string())
}

#[tauri::command]
fn window_toggle_maximize(app: AppHandle) -> Result<bool, String> {
    let window = main_window(&app)?;
    let maximized = window.is_maximized().map_err(|error| error.to_string())?;
    if maximized {
        window.unmaximize().map_err(|error| error.to_string())?;
    } else {
        window.maximize().map_err(|error| error.to_string())?;
    }
    Ok(!maximized)
}

#[tauri::command]
fn window_toggle_fullscreen(fullscreen: bool, app: AppHandle) -> Result<(), String> {
    main_window(&app)?.set_fullscreen(fullscreen).map_err(|error| error.to_string())
}

#[tauri::command]
async fn go_live(app: AppHandle, state: State<'_, AppState>) -> Result<String, String> {
    let url = lock(&state.current_url)?.clone().ok_or_else(|| "Сейчас нет активного потока".to_string())?;
    play_stream(url, None, Some(true), app, state).await
}

#[tauri::command]
fn window_close(app: AppHandle) -> Result<(), String> {
    main_window(&app)?.close().map_err(|error| error.to_string())
}

#[tauri::command]
fn open_external(url: String) -> Result<(), String> {
    let parsed = url::Url::parse(&url).map_err(|_| "Некорректная ссылка".to_string())?;
    if !matches!(parsed.scheme(), "http" | "https") {
        return Err("Разрешены только HTTP- и HTTPS-ссылки".to_string());
    }

    #[cfg(target_os = "windows")]
    {
        use std::ptr::null;
        let operation = "open".encode_utf16().chain(std::iter::once(0)).collect::<Vec<_>>();
        let target = url.encode_utf16().chain(std::iter::once(0)).collect::<Vec<_>>();
        let result = unsafe {
            ShellExecuteW(
                std::ptr::null_mut(),
                operation.as_ptr(),
                target.as_ptr(),
                null(),
                null(),
                SW_SHOWNORMAL,
            )
        };
        if (result as isize) <= 32 {
            return Err("Windows не смог открыть ссылку в браузере".to_string());
        }
        return Ok(());
    }

    #[cfg(not(target_os = "windows"))]
    Err("Открытие внешних ссылок поддерживается в Windows-сборке".to_string())
}

#[cfg(target_os = "windows")]
fn configure_player_overlay(window: &WebviewWindow, owner: &WebviewWindow) -> Result<(), String> {
    let handle = window.hwnd().map_err(|error| error.to_string())?;
    let owner_handle = owner.hwnd().map_err(|error| error.to_string())?;
    let hwnd = handle.0 as HWND;
    unsafe {
        let style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style | WS_EX_NOACTIVATE as isize | WS_EX_TOOLWINDOW as isize);
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, owner_handle.0 as isize);
        SetWindowPos(
            hwnd,
            null_mut(),
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE,
        );
    }
    Ok(())
}

#[cfg(not(target_os = "windows"))]
fn configure_player_overlay(_: &WebviewWindow, _: &WebviewWindow) -> Result<(), String> {
    Ok(())
}

#[cfg(target_os = "windows")]
fn create_video_host(window: &WebviewWindow) -> Result<VideoHost, String> {
    let handle = window.hwnd().map_err(|error| error.to_string())?;
    let parent = handle.0 as HWND;
    VideoHost::new(parent)
}

#[cfg(not(target_os = "windows"))]
fn create_video_host(_: &WebviewWindow) -> Result<VideoHost, String> {
    Err("Видеоповерхность поддерживается только в Windows-сборке".to_string())
}

fn create_video_host_on_main_thread(window: &WebviewWindow) -> Result<VideoHost, String> {
    let window_for_main_thread = window.clone();
    let (sender, receiver) = std::sync::mpsc::sync_channel(1);
    window.run_on_main_thread(move || {
        let result = create_video_host(&window_for_main_thread);
        let _ = sender.send(result);
    }).map_err(|error| format!("Не удалось передать создание видеоповерхности главному потоку: {error}"))?;
    receiver.recv_timeout(Duration::from_secs(10))
        .map_err(|error| format!("Главный поток не создал видеоповерхность: {error}"))?
}

fn startup_log(message: &str) {
    if let Ok(executable) = std::env::current_exe() {
        if let Some(directory) = executable.parent() {
            backend::write_log(directory, message);
        }
    }
}

fn install_panic_logger() {
    let previous = std::panic::take_hook();
    std::panic::set_hook(Box::new(move |info| {
        let details = format!("PANIC: {info}\n{}", std::backtrace::Backtrace::force_capture());
        startup_log(&details);
        previous(info);
    }));
}

fn smoke_test() -> i32 {
    let app_dir = match backend::app_directory() {
        Ok(path) => path,
        Err(error) => {
            eprintln!("{error}");
            return 1;
        }
    };
    match VlcPlayer::new(&app_dir) {
        Ok(mut player) => {
            player.shutdown();
            println!("VLC initialized successfully");
            0
        }
        Err(error) => {
            eprintln!("{error}");
            1
        }
    }
}

fn initialize_app_state() -> Result<AppState, String> {
    let app_dir = backend::app_directory()?;
    backend::write_log(&app_dir, "Tauri setup: application directory resolved");
    let client = backend::http_client()?;
    backend::write_log(&app_dir, "Tauri setup: HTTP client created");
    let mut channels = backend::load_channels(&app_dir);
    let migration_quality = channels.first().map(|entry| entry.quality.as_str()).unwrap_or("best");
    let global_quality = backend::load_global_quality(&app_dir, migration_quality);
    for entry in channels.iter_mut() {
        entry.quality = global_quality.clone();
    }
    backend::save_channels(&app_dir, &channels)?;
    let player = VlcPlayer::uninitialized();
    let system = System::new_all();
    let networks = Networks::new_with_refreshed_list();
    backend::write_log(&app_dir, &format!("Diagnostics: monitoring enabled; app_pid={} os={} arch={}", std::process::id(), std::env::consts::OS, std::env::consts::ARCH));
    backend::write_log(&app_dir, "Tauri setup: VLC and native video surface deferred until first playback");
    Ok(AppState {
        app_dir,
        client,
        channels: Mutex::new(channels),
        metadata: Mutex::new(HashMap::new()),
        player: Mutex::new(player),
        streamlink: Mutex::new(None),
        video: Mutex::new(None),
        session: AtomicU64::new(0),
        current_url: Mutex::new(None),
        audio_only: AtomicBool::new(false),
        volume: AtomicI32::new(80),
        global_quality: Mutex::new(global_quality),
        system: Mutex::new(system),
        system_stats: Mutex::new(SystemStats::default()),
        networks: Mutex::new(networks),
        last_network_sample: Mutex::new(Instant::now()),
        network_session_download_bytes: AtomicU64::new(0),
        network_session_upload_bytes: AtomicU64::new(0),
        internet_known: AtomicBool::new(false),
        internet_online: AtomicBool::new(false),
        internet_latency_ms: AtomicU64::new(0),
        last_diagnostic_log: Mutex::new(Instant::now()),
    })
}

fn main() {
    install_panic_logger();
    startup_log(&format!("Application process started pid={}", std::process::id()));
    if std::env::args().any(|argument| argument == "--smoke-test") {
        std::process::exit(smoke_test());
    }

    let app_state = match initialize_app_state() {
        Ok(state) => state,
        Err(error) => {
            startup_log(&format!("Application state initialization failed: {error}"));
            eprintln!("Application state initialization failed: {error}");
            std::process::exit(1);
        }
    };
    let app_dir = app_state.app_dir.clone();
    let builder = tauri::Builder::default()
        .manage(app_state)
        .on_page_load(|webview, payload| {
            if webview.label() == "main"
                && matches!(payload.event(), tauri::webview::PageLoadEvent::Finished)
            {
                startup_log("Frontend page loaded; showing main window");
                let _ = webview.window().show();
            }
        })
        .setup(move |app| {
            startup_log("Tauri setup entered");
            if let Some(overlay) = app.get_webview_window("player-overlay") {
                let owner = app.get_webview_window("main").ok_or_else(|| SetupError("Главное окно не найдено".to_string()))?;
                overlay.set_always_on_top(false).map_err(|error| SetupError(error.to_string()))?;
                configure_player_overlay(&overlay, &owner).map_err(SetupError)?;
                overlay.hide().map_err(|error| SetupError(error.to_string()))?;
            }
            let monitor_app = app.handle().clone();
            tauri::async_runtime::spawn(async move {
                let mut interval = tokio::time::interval(Duration::from_secs(2));
                let mut last_connectivity_check: Option<Instant> = None;
                loop {
                    interval.tick().await;
                    let state = monitor_app.state::<AppState>();
                    if let Err(error) = collect_system_stats(&state) {
                        startup_log(&format!("Diagnostics collection failed: {error}"));
                    }
                    if last_connectivity_check.map(|last| last.elapsed() >= Duration::from_secs(2)).unwrap_or(true) {
                        last_connectivity_check = Some(Instant::now());
                        let (online, latency) = check_internet(&state.client).await;
                        let was_known = state.internet_known.swap(true, Ordering::AcqRel);
                        let was_online = state.internet_online.swap(online, Ordering::AcqRel);
                        state.internet_latency_ms.store(latency, Ordering::Release);
                        if !was_known || was_online != online {
                            let _ = monitor_app.emit("internet-status", serde_json::json!({
                                "known": true,
                                "online": online,
                                "latencyMs": latency
                            }));
                            startup_log(if online { "Internet connection is available" } else { "Internet connection was lost" });
                        }
                    }
                }
            });
            backend::write_log(&app_dir, "Tauri setup completed");
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            get_channels,
            get_nasral,
            get_metadata,
            get_startup_info,
            add_channel,
            delete_channel,
            get_global_quality,
            set_global_quality,
            refresh_channel,
            refresh_all,
            play_stream,
            stop_stream,
            capture_last_frame,
            get_last_frame,
            log_playback_timing,
            toggle_pause,
            set_volume,
            get_volume,
            get_playback_state,
            get_system_stats,
            set_video_bounds,
            set_player_overlay_bounds,
            set_video_visible,
            window_minimize,
            window_toggle_maximize,
            window_toggle_fullscreen,
            go_live,
            window_close,
            open_external
        ]);

    startup_log("Tauri event loop starting");
    match builder.build(tauri::generate_context!()) {
        Ok(app) => app.run(|app, event| {
            if matches!(event, RunEvent::Exit) {
                startup_log("Application exit: terminating Streamlink process tree");
                let state = app.state::<AppState>();
                if let Ok(mut streamlink) = state.streamlink.lock() {
                    if let Some(mut child) = streamlink.take() {
                        terminate_streamlink_child(&mut child);
                    }
                }
                if let Ok(mut player) = state.player.lock() {
                    player.shutdown();
                }
                if let Ok(video) = state.video.lock() {
                    if let Some(video) = video.as_ref() {
                        video.set_visible(false);
                    }
                };
            }
        }),
        Err(error) => {
            startup_log(&format!("Application startup failed: {error}"));
            eprintln!("Application startup failed: {error}");
            std::process::exit(1);
        }
    }
}