# Streamlink Multistream

Windows desktop viewer built with C++17, Qt 6 and libVLC. Streamlink resolves Twitch and Kick stream URLs; VLC renders playback inside the application.

## Features

- Twitch and Kick channel list with saved quality per channel; live channels are moved to the top.
- Expandable NASRAL event with Twitch, Kick, VK Video Live and GoodGame streams; W.TV links open in the browser.
- Live/offline status refreshes on startup, on channel addition and every 30 seconds.
- Grayscale offline avatars and green circular live indicators.
- Channel metadata and circular avatars.
- Streamlink quality selection and fallback qualities.
- Embedded VLC playback, pause, volume, mute and fullscreen.
- Collapsible sidebar, frameless window, animated controls and add-channel modal.
- `channels.json` is stored beside the executable.

## Windows package

The GitHub Actions workflow builds a portable x64 package containing the application, Qt runtime, VLC runtime and a reduced portable Streamlink runtime. Download the `Streamlink-Multistream-Windows` artifact from the latest successful **Build Windows** workflow run.

Run `StreamlinkMultistream.exe`. The first run creates `channels.json` next to the executable. Twitch and Kick URLs can be added from the plus button.

NASRAL event artwork is bundled into the executable. Platform indicators are enabled only after a live stream is detected; offline channels cannot be opened. Twitch, Kick, VK Video Live and GoodGame are checked with their platform metadata or Streamlink. W.TV remains disabled because Streamlink has no built-in plugin for it.

## Build requirements

- Windows 10/11 x64
- Visual Studio 2022 C++ toolchain
- Qt 6.8 Core, Widgets, Network and Svg
- VLC 3.x Windows runtime
- CMake 3.24+

```powershell
cmake -S C++ -B build -A x64
cmake --build build --config Release
```

The runtime package must also contain the VLC DLLs and plugins, plus Streamlink under `tools/streamlink`. The standalone FFmpeg executable from the Streamlink portable distribution is omitted: this app uses `--stream-url` and sends the resolved URL directly to VLC, avoiding FFmpeg muxing for ordinary Twitch/Kick HLS playback. Streamlink documents FFmpeg as optional and required when separate audio/video streams must be muxed. VLC is loaded dynamically, so no VLC SDK or import library is required to build the application.

## Python snapshot

The pre-port Python source is preserved in [`archive/python-v1.zip`](archive/python-v1.zip). It is kept as an archive and is not used by the C++ build.

## Notes

The provided Python source has one active VLC playback surface. The channel list can contain multiple Twitch/Kick channels, but playback switches between channels rather than showing simultaneous video tiles. This C++ port preserves that existing behavior.
