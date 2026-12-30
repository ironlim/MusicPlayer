note:
this project was built together by me with Gemini Hydrogen helping out on the dev side, so there might still be some bugs here and there.

how it work:
windows music player written in c++20 with directx 11 and imgui ui.
it use ffmpeg to decode audio files and miniaudio for playback.
got local library database (sqlite3), album art loader, metadata reader (taglib), lrc lyrics and desktop lyrics, spectrum and waveform view, mini player, dsp window, cloud downloader, and an optional web remote controller (cpp-httplib).
also support windows media keys / taskbar buttons and system tray.

third-party libraries used:
these are NOT written by me, full credit goes to their authors:
- miniaudio (miniaudio.h) - audio playback
- cpp-httplib (httplib.h) - web remote controller server
- readerwriterqueue & atomicops.h (cameron314) - lock-free queue
- Dear ImGui (Win32 + DirectX 11 backend) - UI
- FFmpeg (libavcodec, libavformat, libavutil) - audio decoding
- SQLite3 - local music library database
- TagLib - audio tags & album art metadata
- nlohmann/json - JSON config / locales / web API
- Microsoft.AI.DirectML (1.15.4, NuGet)
- Microsoft.ML.OnnxRuntime.DirectML (1.24.4, NuGet)
- Font Awesome (fa-solid-900.ttf) - UI icons

runtime files / assets location:
put the `assets` folder from this repo into:
%APPDATA%\IRONMUSICPLAYER\assets

inside it:
- fonts/     (fa-solid-900.ttf, lyrics.ttf)
- locales/   (en_US.json, ja_JP.json, ms_MY.json, zh_CN.json)
- presets/   (radios.json)
- webroot/   (app.js, index.html, style.css for web remote)

what u need to build:
- Windows 10/11
- Visual Studio 2026 (v145 toolset, C++20, Windows SDK 10.0)
- vcpkg with triplet `x64-windows-static` (project uses static linking for vcpkg deps):
  imgui[win32-binding,dx11-binding], ffmpeg, sqlite3, taglib, nlohmann-json
- NuGet package restore (Visual Studio restores Microsoft.AI.DirectML & Microsoft.ML.OnnxRuntime.DirectML from packages.config)
- open MusicPlayer.slnx, pick Release | x64 and build.
