# Arris Desktop

## Apple preview

[试装说明](packaging/apple/INSTALL.zh-CN.md) · [源码与构建](packaging/apple/README.md) · [交叉编译与限制](packaging/apple/preview/README.md)

The macOS and iOS packages are experimental ad hoc builds. Launch, signing acceptance, networking and audio on Apple hardware remain unverified.

## Desktop

**Arris** is a native C++20 / Qt 6 music player for Linux and Windows x64. Both builds share the player, music services, library and dark and light themes.

**Windows 10/11 x64** — [运行、构建和打包说明](packaging/windows/README.md). Run `Arris-Setup-x64.exe` for a per-user install, or extract the entire `Arris-Windows-x64.zip` and launch `arris-desktop.exe`.

> Reference Android codebase: `https://github.com/yaxiaiyuting/Arris` (read-only).

## Features

- **Multi-Source Playback**: Unified search, browsing, and streaming across **NetEase Cloud Music**, **QQ Music**, **Bilibili**, and **Local Files**, backed by `libmpv` with per-track HTTP headers and gapless playback.
- **Synced Bilingual Lyrics**: Word-by-word and line-synced lyrics with support for **LRC**, **YRC**, **QRC** (custom QQ 3DES decryption), and **TTML**, plus translation display, font scaling, and an LRU lyrics cache.
- **10-Band Equalizer**: Real-time `lavfi` 10-band equalizer with live frequency-response curve visualization and JSON preset import/export.
- **Listen Together Relay**: Real-time synchronized listening rooms over WebSocket (`https://arris.de5.net`).
- **Local Library & Sync**: Recursive TagLib audio scanner with embedded cover art extraction, local playlists, saved songs, and add-only tombstone sync rules.
- **Listening Stats**: Play history tracking and a 14-day listening activity chart.
- **Offline Audio Cache**: Configurable disk cache in the platform's application data directory.
- **Desktop Integration**: System tray, floating lyrics, MPRIS2 and a freedesktop launcher on Linux, Windows System Media Transport Controls on supported Windows desktops.
- **Song recognition**: Capture the default output or microphone through WASAPI on Windows or PulseAudio/PipeWire on Linux. FFmpeg handles local files.
- **Theming**: Dark charcoal (`#0C1114`) and warm light (`#F5F5F0`) themes, 6 accent presets (云杉 Spruce, 钴蓝 Cobalt, 绯红 Crimson, 琥珀 Amber, 堇紫 Violet, 素白 White), optional dynamic cover-art palette extraction, and WCAG ≥ 4.5 contrast clamping via `arrisAccentInk()`.

## Linux Dependencies

| Dependency | Minimum / Notes | Purpose |
|---|---|---|
| CMake | `>= 3.22` | Build configuration |
| Ninja | recommended | Build generator |
| C++ compiler | GCC 11+ / Clang 14+ (C++20) | Compilation |
| pkg-config | required | Locates native C/C++ libraries |
| Qt 6 | Core, Gui, Widgets, Svg, Network, WebSockets, DBus, Concurrent, Test | UI, networking, D-Bus, testing |
| `libmpv` | pkg-config: `mpv` | Audio playback & 10-band `lavfi` EQ |
| `TagLib` | pkg-config: `taglib` | Local metadata scanning & cover art extraction |
| OpenSSL | pkg-config: `openssl` | Crypto (EAPI/WEAPI, MD5, SHA-256, HMAC, RSA) |
| `zlib` | pkg-config: `zlib` | Compression / lyric decompression |
| `libqrencode` | pkg-config: `libqrencode` | QR code generation |
| `ffmpeg` | command-line program | File recognition and full offline audio tests |

### Install Commands

#### Arch Linux / CachyOS

```bash
sudo pacman -S --needed \
  cmake ninja base-devel pkgconf \
  qt6-base qt6-svg qt6-websockets \
  mpv taglib openssl zlib qrencode
```

#### Debian / Ubuntu

```bash
sudo apt update && sudo apt install -y \
  cmake ninja-build build-essential pkg-config \
  qt6-base-dev qt6-svg-dev qt6-websockets-dev \
  libmpv-dev libtag1-dev libssl-dev zlib1g-dev libqrencode-dev
```

*(Note: on newer Ubuntu/Debian releases, `libtag-dev` may replace `libtag1-dev`.)*

#### Fedora

```bash
sudo dnf install -y \
  cmake ninja-build gcc-c++ pkgconf-pkg-config \
  qt6-qtbase-devel qt6-qtsvg-devel qt6-qtwebsockets-devel \
  mpv-libs-devel taglib-devel openssl-devel zlib-devel qrencode-devel
```

## Build, Test, and Install on Linux

From `desktop-cpp`:

```bash
# Configure
cmake -B build -G Ninja

# Build
cmake --build build

# Run offline test suite
ctest --test-dir build --output-on-failure

# Install (add sudo if installing to /usr/local)
cmake --install build
```

To stage an install for packaging or verification without touching the system prefix:

```bash
DESTDIR=/tmp/arris-install-check cmake --install build
```

Installed files (relative to `CMAKE_INSTALL_PREFIX`):

- `bin/arris-desktop`
- `share/applications/arris-desktop.desktop`
- `share/icons/hicolor/scalable/apps/arris-desktop.svg`

## Usage

```bash
arris-desktop [options] [paths...]
```

### CLI Flags

| Flag / Argument | Description |
|---|---|
| `--screenshot-dir <dir>` | Capture dark & light QA screenshots into `<dir>` using isolated `_data`/`_cfg`/`_cache` subdirectories and null audio output, then exit. |
| `--no-tray` | Disable the system tray icon. |
| `[paths...]` | Optional local audio files or folders to scan, open, and play on launch. |
| `-h`, `--help` | Show command-line help. |
| `-v`, `--version` | Show application version. |

### Drag and Drop

Drag local audio files or folders directly onto the Arris window to scan metadata/cover art and open them for playback.

### Keyboard Shortcuts

| Shortcut | Action |
|---|---|
| `Space` | Play / Pause *(ignored while typing in a text field)* |
| `Ctrl+K` / `Ctrl+F` | Switch to Search and focus the search field |
| `Ctrl+Left` / `Ctrl+Right` | Previous / Next track |
| `Ctrl+Up` / `Ctrl+Down` | Volume +5% / −5% |
| `Ctrl+L` | Toggle Now Playing / Lyrics view |
| `Ctrl+Q` | Toggle playback queue panel in Now Playing |
| `Alt+1` … `Alt+6` | Switch tabs: Home, Library, Search, Stats, Together, Settings |
| `Esc` | Close Now Playing overlay, or go back from a detail page |

### Windows Storage Paths

Both Windows packages use `%LOCALAPPDATA%\Arris\arris-desktop\`. Settings and per-user DPAPI-protected credentials are in `config`, the library and offline audio are in `data`, and artwork and lyrics are in `cache`. Uninstalling keeps these directories.

### Linux XDG Storage Paths

| Purpose | Path | Contents |
|---|---|---|
| Config | `$XDG_CONFIG_HOME/arris-desktop/` *(default `~/.config/arris-desktop/`)* | `settings.json`, credentials |
| Data | `$XDG_DATA_HOME/arris-desktop/` *(default `~/.local/share/arris-desktop/`)* | `local_library.json`, `local_playlists.json`, `saved_songs.json`, `search_history.json`, `stats.json`, `offline/audio/` |
| Cache | `$XDG_CACHE_HOME/arris-desktop/` *(default `~/.cache/arris-desktop/`)* | `artwork/`, `covers/`, `lyrics_cache.json` |

## Testing & Verification

All tests run via `ctest --test-dir build --output-on-failure` are designed to run offline:

- **Core unit tests**: `test_queue_eq`, `test_lyrics`, `test_storage_stats`
- **Provider & crypto tests**: `test_providers_crypto`, `test_bili_together`
- **Audio, desktop controls & playback tests**: `test_audio_mpris` (`ARRIS_AUDIO_NULL=1`), `test_playback_controller`, `test_e2e_local_audio` (`ARRIS_AUDIO_NULL=1`)
- **Offscreen UI smoke test**: `test_ui_smoke` (`QT_QPA_PLATFORM=offscreen;ARRIS_AUDIO_NULL=1`)

The optional **`arris-live-smoke`** target is excluded from the default build, offline tests and Windows packages. It queries live public endpoints (NetEase, QQ Music, Bilibili, and the Together relay). To test upstream connectivity explicitly on Linux, run:

```bash
cmake --build build --target arris-live-smoke
./build/tests/arris-live-smoke
```

## Architecture

See [ARCHITECTURE.md](ARCHITECTURE.md) for module targets (`arris_core`, `arris_providers`, `arris_audio`, `arris_ui`), 64-bit ID space partitioning, and design system tokens.
