#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

fn main() {
    if std::env::args().any(|argument| argument == "--smoke-test") {
        match streamlink_multistream_app::run_vlc_smoke_test() {
            Ok(()) => std::process::exit(0),
            Err(error) => {
                let log = std::env::current_exe().ok().and_then(|path| path.parent().map(|directory| directory.join("streamlink-multistream.log")));
                if let Some(path) = log {
                    let _ = std::fs::write(path, error.as_bytes());
                }
                eprintln!("{error}");
                std::process::exit(2);
            }
        }
    }
    streamlink_multistream_app::run();
}
