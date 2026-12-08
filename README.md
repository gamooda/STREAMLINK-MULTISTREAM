# Streamlink Multistream

Windows x64 desktop player built with Rust and Tauri v2. The interface uses static HTML, CSS and JavaScript without React, Node.js or a frontend build step. Streamlink resolves streams and libVLC renders video in a native child window inside the application.

## Features

- Twitch and Kick channel lists with saved stream quality and live-first sorting.
- NASRAL event list with 15 streamers, platform icons, avatars and sequential live checks.
- Twitch, Kick, VK Video Live and GoodGame status checks.
- Cached profile images and channel metadata.
- Live-only playback actions.
- Embedded VLC playback, pause, volume, mute and fullscreen.
- Compact sidebar, collapsible NASRAL group, hover-only channel actions and add-channel dialog.
- Window controls and frameless window.
- channels.json and avatars cache stored beside the executable.

The application keeps one active video player. Selecting another channel switches the current stream. VLC initializes on the first playback instead of during startup. W.TV entries are displayed but cannot be checked or played through Streamlink. Startup and panic diagnostics are written to streamlink-multistream.log beside the executable.

## Windows package

The Build Windows workflow creates a portable ZIP containing the Rust/Tauri application, VLC runtime and a reduced portable Streamlink distribution. The executable is optimized for size; VLC and Streamlink remain separate runtime files.

Extract the ZIP and run StreamlinkMultistream.exe. Microsoft Edge WebView2 Runtime is required. Modern Windows 10/11 installations generally include the runtime.

## Build

Requirements:

- Windows 10/11 x64
- Rust stable
- Visual Studio 2022 C++ Build Tools
- Microsoft Edge WebView2 Runtime
- VLC 3.x runtime and plugins
- Portable Streamlink distribution

~~~powershell
cargo build --manifest-path src-tauri/Cargo.toml --release --target x86_64-pc-windows-msvc
~~~

The generated executable is src-tauri/target/x86_64-pc-windows-msvc/release/streamlink_multistream.exe. The release workflow stages VLC and Streamlink beside it and publishes Streamlink-Multistream-Windows.zip to GitHub Releases.

## Source layout

- src/index.html — application structure
- src/app.css — dark interface styling
- src/app.js — UI and event handling
- src-tauri/src/backend.rs — channels, metadata, avatars and Streamlink
- src-tauri/src/vlc.rs — dynamic libVLC integration
- src-tauri/src/video_host.rs — native Windows video surface
- src-tauri/src/main.rs — Tauri commands and application state

The previous Qt/C++ source is retained in the repository history.
