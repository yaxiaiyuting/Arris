# Arris Desktop (C++20 / Qt6) Architecture

Native Linux and Windows x64 builds of Arris share the Qt Widgets application and the playback, service and storage layers.

## Technology Stack

- **Language & Build**: C++20, CMake >= 3.22, Ninja
- **GUI**: Qt 6 (Core, Gui, Widgets, Svg, Network, WebSockets, Concurrent, Test), plus Qt DBus on Linux
- **Audio Engine**: `libmpv` (local files + streaming URLs, per-track HTTP headers, gapless playback, 10-band `lavfi` equalizer)
- **Metadata**: `TagLib` (recursive local audio scan + embedded cover art extraction)
- **Crypto / Compression / QR**: OpenSSL (`libcrypto`/`libssl`), `zlib`, `libqrencode`
- **System integration** uses `QSystemTrayIcon` on both platforms, MPRIS2 over D-Bus on Linux and WinRT media controls on Windows.

## Module Layout

| Target | Path | Responsibility |
|---|---|---|
| `arris_core` | `src/core/` | Domain models (`TrackKey`, `SongItem`, `Playlist`, `LyricBundle`), 64-bit ID partitioning, `QualityLadder`, `QueueEngine` (5 modes + Fenwick artist-dispersed shuffle), 10-band `EqualizerModel`, `QqDes` (QQ custom 3DES), `LyricsEngine` (LRC/YRC/QRC/TTML/clock/LRU cache), `SettingsStore`, `LocalScanner`, `LocalStore` (7 add-only tombstone sync rules), `StatsTracker`, `CrossSourceMatcher` |
| `arris_providers` | `src/providers/` | `CryptoUtils` (EAPI/WEAPI/MD5/SHA-256/HMAC/RSA), `NeteaseClient`, `QqClient`, `BiliClient`, `ProviderManager`, `ArtworkCache`, `OfflineAudioCache`, `TogetherClient` (WebSocket relay `https://arris.de5.net`) |
| `arris_audio` | `src/audio/` | `IAudioEngine`, `MpvAudioEngine` (`LC_NUMERIC=C` safe, `ARRIS_AUDIO_NULL=1` headless mode), `PlaybackController`, `MediaControls`, `AudioCapture` |
| `arris_ui` | `src/ui/` | `ThemeManager` (`NcrustColors`, `AppShapes`, `arrisAccentInk`, 6 accent presets, cover palette), reusable widgets (`ArrisWidgets`), pages (`HomePage`, `SearchPage`, `LibraryPage`, `LocalPlaylistDetailPage`, `DetailPages`, `StatsPage`, `TogetherPage`, `SettingsPage`), player (`MiniPlayerTray`, `LyricsCanvasWidget`, `QueuePanel`, `EqualizerDialog`, `NowPlayingView`), `MainWindow` |
| `arris-desktop` | `src/main.cpp` | Entry point, sets `LC_NUMERIC=C` after `QApplication`, wires modules, supports `--screenshot-dir` and `--no-tray` |

## 64-Bit ID Space Partitioning

Detection precedence MUST check bit 62, then bit 61, then bit 59:
- **QQ Music**: bit 62 (`QQ_ID_FLAG = 1LL << 62`)
- **Bilibili**: bit 61 (`BILI_ID_FLAG = 1LL << 61`), video leg also sets bit 60 (`BILI_AV_PARTITION_FLAG = 1LL << 60`)
- **Local Files**: bit 59 (`LOCAL_ID_FLAG = 1LL << 59`)
- **NetEase**: `[1, 1LL << 40)` with none of the above flags

`TrackKey` identity equality and hashing use **only `(source, id)`** — never `sourceId` or `mediaId`.

## Design System Fidelity

- **Dark Mode (炭灰)**: bg `#0C1114`, surface `#182125`, surfaceVariant `#222F33`, onSurface `#F1F6F5`, onSurfaceVariant `#AFBEBF`, primary (Spruce) `#8DE2BF`
- **Light Mode (暖白)**: bg `#F5F5F0`, surface `#FFFEFA`, surfaceVariant `#ECEFE5`, onSurface `#202A23`, onSurfaceVariant `#606A5D`, primary (Spruce) `#274B36`
- **Accent Presets**: 云杉 `#274B36/#8DE2BF`, 钴蓝 `#3B82F6`, 绯红 `#EF4444`, 琥珀 `#F59E0B`, 堇紫 `#8B5CF6`, 素白 `#FFFFFF`
- **Contrast Safety**: `arrisAccentInk()` enforces WCAG >= 4.5 against `background`, `surface`, and `surfaceContainerHighest`, falling back to `onBackground`.
- **Shapes (`AppShapes`)**: XS=4, S=8, M=12, L=16, XL=28 px; cover radius `>= 160px -> 16px`, `< 160px -> 8px`.
- **Icons**: Tux SVG masters embedded from `:/icons/tux-launcher.svg` and `:/icons/tux-monochrome.svg`.

## Platform integration

- `PlaybackController` sends track, timeline and capability changes through `MediaControls`. Linux implements the interface in `Mpris2Service`. On Windows, `WindowsMediaControls` attaches to the main HWND before playback restoration. WinRT commands are queued onto the Qt thread. Local playback also works without a media session.
- `AudioCapture` reads files through FFmpeg. Live capture uses PulseAudio/PipeWire processes on Linux. On Windows, `WasapiCapture` owns the audio client on a dedicated thread, captures the default output in loopback mode or the default microphone, and uses libswresample to produce the same 8 kHz mono float PCM. A generation number discards queued data after cancellation.
- `SettingsStore` selects the storage roots. `CredentialStore` centralizes account persistence for the GUI and the optional live test. Windows uses per-user DPAPI and `config/credentials.dat`. Linux uses owner-only `credentials.json`. Screenshot mode uses a separate directory tree.
- The Windows package includes the transitive runtime DLLs, Qt plugins, translations, FFmpeg and license inventory. See [Windows builds](packaging/windows/README.md).

## Windows storage

Settings and account data, library files and artwork caches live under `%LOCALAPPDATA%\Arris\arris-desktop\` in `config`, `data` and `cache`, respectively. The per-user installer places only program files under `%LOCALAPPDATA%\Programs\Arris Desktop`.

## Linux XDG storage

- Config: `$XDG_CONFIG_HOME/arris-desktop/` (`settings.json`, credentials)
- Data: `$XDG_DATA_HOME/arris-desktop/` (local playlists, saved songs, stats, playback state, search history, offline audio cache `offline/audio/`)
- Cache: `$XDG_CACHE_HOME/arris-desktop/` (artwork cache, extracted local covers, lyrics cache)
