use crate::models::{ChannelEntry, ChannelMeta};
use base64::engine::general_purpose::STANDARD;
use base64::Engine;
use serde_json::json;
use sha2::{Digest, Sha256};
use std::fs;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

pub fn data_directory() -> PathBuf {
    let executable = std::env::current_exe().ok();
    if let Some(parent) = executable.as_ref().and_then(|path| path.parent()) {
        if fs::create_dir_all(parent).is_ok() {
            let probe = parent.join(".write-test");
            if fs::write(&probe, b"ok").is_ok() {
                let _ = fs::remove_file(probe);
                return parent.to_path_buf();
            }
        }
    }
    let base = std::env::var_os("APPDATA")
        .map(PathBuf::from)
        .unwrap_or_else(std::env::temp_dir);
    let directory = base.join("Gamoda").join("Streamlink Multistream");
    let _ = fs::create_dir_all(&directory);
    directory
}

pub fn load_channels(directory: &Path) -> Vec<ChannelEntry> {
    let path = directory.join("channels.json");
    let Ok(bytes) = fs::read(path) else {
        return Vec::new();
    };
    let Ok(mut channels) = serde_json::from_slice::<Vec<ChannelEntry>>(&bytes) else {
        return Vec::new();
    };
    channels.retain(|entry| {
        !entry.url.eq_ignore_ascii_case("https://www.twitch.tv/dunduk")
            && !entry.name.eq_ignore_ascii_case("dunduk")
    });
    channels
}

pub fn save_channels(directory: &Path, channels: &[ChannelEntry]) -> Result<(), String> {
    fs::create_dir_all(directory).map_err(|error| error.to_string())?;
    let path = directory.join("channels.json");
    let temporary = directory.join("channels.json.tmp");
    let bytes = serde_json::to_vec_pretty(channels).map_err(|error| error.to_string())?;
    fs::write(&temporary, bytes).map_err(|error| error.to_string())?;
    if path.exists() {
        let _ = fs::remove_file(&path);
    }
    fs::rename(temporary, path).map_err(|error| error.to_string())
}

fn avatar_hash(url: &str) -> String {
    format!("{:x}", Sha256::digest(url.as_bytes()))
}

pub fn load_cached_avatar(directory: &Path, channel_url: &str, meta: &mut ChannelMeta) {
    let folder = directory.join("avatars");
    let hash = avatar_hash(channel_url);
    let info_path = folder.join(format!("{hash}.json"));
    let image_path = folder.join(format!("{hash}.img"));
    if let Ok(bytes) = fs::read(info_path) {
        if let Ok(info) = serde_json::from_slice::<serde_json::Value>(&bytes) {
            if let Some(url) = info.get("avatar_url").and_then(|value| value.as_str()) {
                meta.avatar_url = url.to_string();
            }
        }
    }
    if let Ok(bytes) = fs::read(&image_path) {
        if !bytes.is_empty() {
            let mime = if bytes.starts_with(b"\x89PNG\r\n\x1a\n") {
                "image/png"
            } else if bytes.starts_with(b"\xff\xd8\xff") {
                "image/jpeg"
            } else if bytes.starts_with(b"RIFF") && bytes.get(8..12) == Some(&b"WEBP"[..]) {
                "image/webp"
            } else if bytes.starts_with(b"GIF8") {
                "image/gif"
            } else {
                "image/png"
            };
            meta.avatar_data = image_data_uri(&bytes, mime);
        }
        let fresh = fs::metadata(&image_path)
            .and_then(|metadata| metadata.modified())
            .ok()
            .and_then(|modified| modified.duration_since(UNIX_EPOCH).ok())
            .map(|age| SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_secs().saturating_sub(age.as_secs()) < 21600)
            .unwrap_or(false);
        meta.avatar_cache_fresh = fresh && !meta.avatar_data.is_empty();
    }
}

pub fn save_cached_avatar(directory: &Path, channel_url: &str, avatar_url: &str, bytes: &[u8]) {
    if bytes.is_empty() {
        return;
    }
    let folder = directory.join("avatars");
    if fs::create_dir_all(&folder).is_err() {
        return;
    }
    let hash = avatar_hash(channel_url);
    let image_path = folder.join(format!("{hash}.img"));
    let info_path = folder.join(format!("{hash}.json"));
    let temporary = folder.join(format!("{hash}.tmp"));
    if fs::write(&temporary, bytes).is_ok() {
        let _ = fs::rename(temporary, image_path);
    }
    let info = json!({
        "avatar_url": avatar_url,
        "updated_at": SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_secs()
    });
    if let Ok(encoded) = serde_json::to_vec(&info) {
        let _ = fs::write(info_path, encoded);
    }
}

pub fn image_data_uri(bytes: &[u8], content_type: &str) -> String {
    let kind = match content_type {
        "image/jpeg" | "image/jpg" => "image/jpeg",
        "image/webp" => "image/webp",
        "image/gif" => "image/gif",
        _ => "image/png"
    };
    format!("data:{kind};base64,{}", STANDARD.encode(bytes))
}
