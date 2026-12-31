# Arris 1.0.1 · Apple 构建

本预览版的桌面源码基线为 `b3b0dd7b1223c346ad04a87df8a44d2b71443274`。交付的二进制文件是 Linux 交叉编译预览版。本次交叉编译的[构建记录、脚本与依赖源码](preview/README.md)另附。下列脚本用于有真实 SDK 的 Mac 重新构建。脚本仅做过语法、依赖配置和非 Mac 环境拦截检查，Xcode 实编译仍待验证。个人安装见 [试装说明](INSTALL.zh-CN.md)。

## 用 Xcode 本地重建

准备 macOS、带对应设备 SDK 的 Xcode、CMake、Perl、Qt 6.12.1 的 macOS 套件和 WebSockets、SVG。iOS 还需要相同版本的 Qt for iOS device。建议使用与 Qt 套件匹配的 Xcode 26。对照 [Qt for macOS](https://doc.qt.io/qt-6/macos.html) 和 [Qt for iOS](https://doc.qt.io/qt-6/ios.html)。不需要在脚本中设置 Apple ID、开发者团队或证书。以下命令在源码根目录运行。根据实际 Qt 目录设置路径，把 target 换成所需的单个目标。

```bash
export QT_MACOS="$HOME/Qt/6.12.1/macos"
export QT_IOS="$HOME/Qt/6.12.1/ios"
target=macos-x86_64
bash packaging/apple/prepare-deps.sh "$target"
bash packaging/apple/build-native.sh "$target"
```

| target | SDK | 产物 |
| --- | --- | --- |
| macos-x86_64 | macosx | Intel ZIP，14.4+ |
| macos-arm64 | macosx | Apple 芯片 ZIP，14.4+ |
| ios-arm64 | iphoneos | 真机 IPA，18.0+ |

- 默认输出到 `build/apple/<target>/`。可用 `ARRIS_APPLE_BUILD` 指向其他磁盘。默认并发 2，可用 `JOBS` 调整。每次只构建所选目标。
- 依赖沿用 `packaging/windows/legacy/sources.lock` 中的上游源码地址和 SHA-256。只取 TagLib、utfcpp、OpenSSL 和 Mac 用的 qrencode。原生路径使用 SDK 自带的 zlib。已有缓存时，`ARRIS_ARCHIVE_CACHE` 可指向包含 `deps-taglib`、`deps-utfcpp`、`deps-openssl`、`deps-qrencode` 的目录。脚本在用户构建目录安装静态库，不修改系统包。
- `build-native.sh` 使用 Xcode Release，关闭自动开发者签名，在本地用 `codesign --sign -` 生成临时签名。Mac 还运行 macdeployqt。打包前检查架构、依赖和 Apple 签名，生成独立的 `*-local.*` 与 SHA-256。脚本不使用付费服务，不上传、不公证。
- 遇到系统库或符号错误，优先用源码和真实 SDK 复现。Mac 上可运行 `xcrun vtool -show-build`、`otool -L` 和 `codesign --verify --deep --strict --verbose=4`。iOS 不在模拟器上安装真机 IPA。

## 复核本次交付原件

`verify_preview.py` 针对这三份交叉构建的固定布局和最小系统版本，依赖 Python 3.9+ 标准库。用能保留符号链接和可执行位的工具解压到不同目录后执行。单独重签过的包、原生重建包和不同版本不适用。

```bash
python3 packaging/apple/verify_preview.py intel/Arris.app --arch x86_64 --report intel.json
python3 packaging/apple/verify_preview.py silicon/Arris.app --arch arm64 --report silicon.json
python3 packaging/apple/verify_preview.py mobile/Payload/Arris.app --arch arm64 --report ios.json
```

它验证 CPU、平台、最小版本、入口、动态库引用和资源路径，并核对 CodeDirectory 的 SHA-256 代码页、Info.plist、CodeResources 及嵌套签名。它不验证 Apple 的信任链、系统动态链接、重签结果或实际运行。

## 离线回归

Linux 上按原项目安装 Qt 6、mpv、TagLib、qrencode、OpenSSL、zlib 和测试依赖。用以下命令在本副本单独运行。新增的 test_apple_mobile 用 Qt 的 offscreen 平台和 mpv 空音频输出。测试 WAV 为临时生成的静音样本。可设置 `ARRIS_APPLE_PREVIEW_DIR` 为已有的空目录以保存手机尺寸截图。

```bash
cmake -S . -B build/host -G Ninja -DBUILD_TESTING=ON -DARRIS_ENABLE_LAYER_SHELL=OFF
cmake --build build/host --parallel 2
ctest --test-dir build/host --output-on-failure
```
