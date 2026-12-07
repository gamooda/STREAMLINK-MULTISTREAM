use serde::{Deserialize, Serialize};
use std::collections::HashMap;

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct ChannelEntry {
    pub name: String,
    pub url: String,
    #[serde(default = "default_quality")]
    pub quality: String,
}

fn default_quality() -> String {
    "best".to_string()
}

#[derive(Clone, Debug, Default, Serialize, Deserialize)]
pub struct ChannelMeta {
    pub name: String,
    #[serde(default)]
    pub avatar_url: String,
    #[serde(default)]
    pub avatar_data: String,
    #[serde(default)]
    pub avatar_cache_fresh: bool,
    #[serde(default)]
    pub title: String,
    #[serde(default)]
    pub category: String,
    #[serde(default)]
    pub is_live: bool,
    #[serde(default)]
    pub status_known: bool,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct NasralStreamer {
    pub name: String,
    pub urls: Vec<String>,
}

#[derive(Clone, Debug, Serialize)]
pub struct AppSnapshot {
    pub channels: Vec<ChannelEntry>,
    pub metadata: HashMap<String, ChannelMeta>,
    pub nasral: Vec<NasralStreamer>,
    pub volume: u8,
}

pub fn parse_channel_name(raw: &str) -> String {
    let value = raw.trim();
    let normalized = if let Some((_, rest)) = value.split_once("://") {
        rest
    } else {
        value
    };
    let normalized = normalized.strip_prefix("www.").unwrap_or(normalized);
    let path = normalized.split(|character| character == '?' || character == '#').next().unwrap_or(normalized);
    let segments: Vec<&str> = path.split('/').filter(|part| !part.is_empty()).collect();
    if segments.len() > 1 {
        segments[1].to_lowercase()
    } else {
        segments.first().unwrap_or(&"").to_lowercase()
    }
}

pub fn normalize_channel_url(raw: &str) -> Result<(String, String), String> {
    let mut value = raw.trim().to_string();
    if value.is_empty() {
        return Err("Введите ссылку на канал.".to_string());
    }
    if !value.contains("://") {
        value = format!("https://{value}");
    }
    let parsed = url::Url::parse(&value).map_err(|_| "Некорректная ссылка.".to_string())?;
    let host = parsed.host_str().unwrap_or_default().to_lowercase();
    let allowed = host == "twitch.tv"
        || host.ends_with(".twitch.tv")
        || host == "kick.com"
        || host.ends_with(".kick.com")
        || host == "live.vkvideo.ru"
        || host == "live.vkplay.ru"
        || host == "vkplay.live"
        || host == "goodgame.ru"
        || host.ends_with(".goodgame.ru")
        || host == "w.tv";
    if !allowed {
        return Err("Поддерживаются Twitch, Kick, VK Video Live, GoodGame и W.TV.".to_string());
    }
    let name = parse_channel_name(&value);
    if name.is_empty() {
        return Err("Не удалось определить имя канала из ссылки.".to_string());
    }
    let mut cleaned = parsed;
    cleaned.set_query(None);
    cleaned.set_fragment(None);
    let mut output = cleaned.to_string();
    while output.ends_with('/') {
        output.pop();
    }
    Ok((output, name))
}

pub fn streamlink_supports(url: &str) -> bool {
    let host = url::Url::parse(url)
        .ok()
        .and_then(|parsed| parsed.host_str().map(str::to_lowercase))
        .unwrap_or_default();
    host.contains("twitch.tv")
        || host.contains("kick.com")
        || host.contains("live.vkvideo.ru")
        || host.contains("live.vkplay.ru")
        || host.contains("vkplay.live")
        || host.contains("goodgame.ru")
}

pub fn platform_label(url: &str) -> &'static str {
    let host = url::Url::parse(url)
        .ok()
        .and_then(|parsed| parsed.host_str().map(str::to_lowercase))
        .unwrap_or_default();
    if host.contains("twitch.tv") {
        "Twitch"
    } else if host.contains("kick.com") {
        "Kick"
    } else if host.contains("vkvideo") || host.contains("vkplay") {
        "VK Video Live"
    } else if host.contains("goodgame.ru") {
        "GoodGame"
    } else if host == "w.tv" {
        "W.TV"
    } else {
        "Платформа"
    }
}

pub fn nasral_streamers() -> Vec<NasralStreamer> {
    vec![
        NasralStreamer { name: "melharucos".into(), urls: vec!["https://www.twitch.tv/melharucos".into(), "https://w.tv/kuboeb".into()] },
        NasralStreamer { name: "KarmikKoala".into(), urls: vec!["https://www.twitch.tv/karmikkoala".into()] },
        NasralStreamer { name: "VJLinktopgamer".into(), urls: vec!["https://kick.com/vjlinktopgamer".into(), "https://live.vkvideo.ru/vjlinklive".into()] },
        NasralStreamer { name: "Lasqa".into(), urls: vec!["https://live.vkvideo.ru/lasqa".into(), "https://www.twitch.tv/lasqa".into()] },
        NasralStreamer { name: "Praden".into(), urls: vec!["https://www.twitch.tv/praden".into(), "https://w.tv/praden".into()] },
        NasralStreamer { name: "Maddyson".into(), urls: vec!["https://kick.com/maddyson".into(), "https://w.tv/maddyson".into()] },
        NasralStreamer { name: "Dunduk".into(), urls: vec!["https://www.twitch.tv/dunduk".into(), "https://w.tv/dunduk".into()] },
        NasralStreamer { name: "Arrowwoods".into(), urls: vec!["https://www.twitch.tv/arrowwoods".into(), "https://goodgame.ru/Arrowwood/".into()] },
        NasralStreamer { name: "ViktorZu".into(), urls: vec!["https://www.twitch.tv/viktorzu".into(), "https://live.vkvideo.ru/viktorzu".into()] },
        NasralStreamer { name: "Dawgonosik".into(), urls: vec!["https://www.twitch.tv/Dawgonosik".into(), "https://w.tv/mishamedvedka".into()] },
        NasralStreamer { name: "AlinaRinRin".into(), urls: vec!["https://www.twitch.tv/alinarinrin".into(), "https://live.vkvideo.ru/alinarin".into()] },
        NasralStreamer { name: "Charmy_Games".into(), urls: vec!["https://kick.com/charmy-games".into(), "https://live.vkvideo.ru/charmygames".into()] },
        NasralStreamer { name: "nenormova".into(), urls: vec!["https://www.twitch.tv/nenormova".into(), "https://w.tv/nenormova".into()] },
        NasralStreamer { name: "GladValakas".into(), urls: vec!["https://kick.com/gladvalakaspwnz".into()] },
        NasralStreamer { name: "ozon689games3".into(), urls: vec!["https://kick.com/ozon689games3".into()] }
    ]
}
