use serde_json::Value;
use std::path::{Path, PathBuf};
use tokio::process::Command;
use tokio::time::{timeout, Duration};

pub fn find_executable(directory: &Path) -> Option<PathBuf> {
    let roots = [
        directory.join("resources").join("streamlink"),
        directory.join("tools").join("streamlink"),
        directory.to_path_buf()
    ];
    for root in roots {
        let candidates = [
            root.join("streamlink.exe"),
            root.join("streamlinkw.exe"),
            root.join("bin").join("streamlink.exe")
        ];
        if let Some(found) = candidates.into_iter().find(|path| path.is_file()) {
            return Some(found);
        }
        if let Ok(entries) = std::fs::read_dir(&root) {
            for entry in entries.flatten() {
                let path = entry.path();
                if path.is_dir() {
                    if let Some(found) = find_recursive(&path) {
                        return Some(found);
                    }
                }
            }
        }
    }
    if let Some(path) = std::env::var_os("PATH") {
        for folder in std::env::split_paths(&path) {
            for name in ["streamlink.exe", "streamlink"] {
                let candidate = folder.join(name);
                if candidate.is_file() {
                    return Some(candidate);
                }
            }
        }
    }
    None
}

fn find_recursive(directory: &Path) -> Option<PathBuf> {
    let entries = std::fs::read_dir(directory).ok()?;
    for entry in entries.flatten() {
        let path = entry.path();
        if path.is_file() && path.file_name().and_then(|name| name.to_str()).map(|name| name.eq_ignore_ascii_case("streamlink.exe")).unwrap_or(false) {
            return Some(path);
        }
        if path.is_dir() {
            if let Some(found) = find_recursive(&path) {
                return Some(found);
            }
        }
    }
    None
}

pub fn quality_argument(quality: &str) -> &str {
    match quality {
        "480p30" => "480p30,480p,worst",
        "360p30" => "360p30,360p,worst",
        "160p30" => "160p30,160p,worst",
        value => value
    }
}

pub async fn resolve(directory: &Path, url: &str, quality: &str) -> Result<String, String> {
    let executable = find_executable(directory).ok_or_else(|| "Streamlink не найден в tools/streamlink или PATH.".to_string())?;
    let mut child = Command::new(executable)
        .args(["--stream-url", url, quality_argument(quality)])
        .kill_on_drop(true)
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped())
        .spawn()
        .map_err(|error| format!("Не удалось запустить Streamlink: {error}"))?;
    let output = timeout(Duration::from_secs(30), child.wait_with_output())
        .await
        .map_err(|_| "Таймаут Streamlink (30 секунд).".to_string())?
        .map_err(|error| format!("Ошибка Streamlink: {error}"))?;
    let stdout = String::from_utf8_lossy(&output.stdout);
    let stderr = String::from_utf8_lossy(&output.stderr);
    if !output.status.success() {
        return Err(first_line(stderr.as_ref()).or_else(|| first_line(stdout.as_ref())).unwrap_or_else(|| format!("Streamlink завершился с кодом {}.", output.status.code().unwrap_or(-1))));
    }
    first_line(stdout.as_ref()).ok_or_else(|| "Streamlink вернул пустой адрес потока.".to_string())
}

pub async fn is_live(directory: &Path, url: &str) -> (bool, String) {
    let Some(executable) = find_executable(directory) else {
        return (false, "Streamlink не найден".to_string());
    };
    let mut child = match Command::new(executable)
        .args(["--json", "--loglevel", "none", url])
        .kill_on_drop(true)
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped())
        .spawn()
    {
        Ok(child) => child,
        Err(error) => return (false, error.to_string())
    };
    let output = match timeout(Duration::from_secs(18), child.wait_with_output()).await {
        Ok(Ok(output)) => output,
        Ok(Err(error)) => return (false, error.to_string()),
        Err(_) => return (false, "Таймаут проверки эфира".to_string())
    };
    if !output.status.success() {
        return (false, String::from_utf8_lossy(&output.stderr).trim().to_string());
    }
    let document: Value = serde_json::from_slice(&output.stdout).unwrap_or(Value::Null);
    let live = document.get("streams").and_then(Value::as_object).map(|streams| !streams.is_empty()).unwrap_or(false);
    (live, String::new())
}

fn first_line(value: &str) -> Option<String> {
    value.lines().map(str::trim).find(|line| !line.is_empty()).map(str::to_string)
}
