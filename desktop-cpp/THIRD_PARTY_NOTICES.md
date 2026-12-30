# Third-Party Notices & Open-Source Attribution

Arris Desktop (`arris-desktop`) is licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)**.

## Referenced / Derived Open-Source Projects

1. **Arris (Android)**
   - Local reference repository: `Arris-ui-refresh`
   - License: GNU General Public License v3.0 (`GPL-3.0`)
   - Contribution: Original Arris design system, multi-source protocol architecture, queue/equalizer/lyrics engine specifications, and Listen Together relay protocol.

2. **NeteaseCloudMusic-Audio-Recognize-Reverse**
   - Upstream: https://github.com/XiaoMengXinX/NeteaseCloudMusic-Audio-Recognize-Reverse
   - License: GNU General Public License v3.0 (`GPL-3.0`)
   - Contribution: Clean-room reference for the `shazam_v2` audio fingerprinting DSP pipeline ported to native C++20 in `src/core/AudioFingerprint.{hpp,cpp}`.

3. **SPlayer / SPlayer-Next**
   - Upstream: https://github.com/SPlayer-Dev/SPlayer-Next
   - Contribution: UX inspiration for independent floating desktop lyrics (lock/click-through, hover controls) and desktop audio-capture song recognition workflow. No AGPL-3.0 source code or binary assets are copied into this repository.

## Linked System Libraries

- **Qt 6** (`Qt6::Core`, `Qt6::Gui`, `Qt6::Widgets`, `Qt6::Svg`, `Qt6::Network`, `Qt6::WebSockets`, `Qt6::Concurrent` and, on Linux, `Qt6::DBus`) — LGPLv3 / GPLv3
- **libmpv** — GPLv2+ / LGPLv2.1+
- **TagLib** — LGPLv2.1 / MPL 1.1
- **OpenSSL** — Apache-2.0
- **zlib / zlib-ng** — zlib License
- **libqrencode** — LGPLv2.1+

## Windows packages

- [Microsoft C++/WinRT](https://github.com/microsoft/cppwinrt) — MIT. The Windows media controls use the C++ headers.
- [FFmpeg](https://ffmpeg.org/) supplies libavutil and libswresample for audio capture and the separate `ffmpeg.exe` for file recognition. The CLANG64 build used for local testing reports GPL-3.0-or-later.
- [NSIS](https://nsis.sourceforge.io/) creates the optional per-user installer.

The Windows packages include a generated `licenses/MSYS2.txt` inventory with versions, upstream URLs and license identifiers, plus the license files that the corresponding MSYS2 packages provide. Before public redistribution, review the selected binaries and their corresponding source and license requirements.
