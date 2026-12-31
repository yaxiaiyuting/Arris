# Apple 1.0.1 preview.1 构建记录

请先看[试装限制](../INSTALL.zh-CN.md)。有 Xcode 时优先用[原生构建脚本](../README.md)。本目录记录了这三个试验包使用的 Linux 交叉构建流程。Qt、系统声明和工具均需单独准备。目录中不含 SDK、私有证书、用户数据或第三方二进制文件。

## 来源与许可

Arris 桌面代码按 [GPL-3.0-or-later](../../../LICENSE) 发布，第三方许可见应用包内的 `Licenses` 和[项目声明](../../../THIRD_PARTY_NOTICES.md)。iOS 静态链接 Qt，Mac 随附单架构 Qt 框架。这里列出本次使用的开源组件和对应源代码。

- Qt 6.12.1 源码由 Qt 提供，含 [qtbase](https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qtbase-everywhere-src-6.12.1.tar.xz)、[qtsvg](https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qtsvg-everywhere-src-6.12.1.tar.xz)、[qtwebsockets](https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qtwebsockets-everywhere-src-6.12.1.tar.xz) 和 [qttranslations](https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qttranslations-everywhere-src-6.12.1.tar.xz)。[历史版本目录](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/)保留同名源码。使用 GPLv3 兼容的开源许可。Qt 源码未打补丁。打包时提取目标 CPU 的 Mach-O 切片、调整插件运行路径并做临时签名。
- [依赖源码地址与 SHA-256](../../windows/legacy/sources.lock) 中的 `deps/taglib` 2.2.1、`deps/utfcpp` 4.0.6、`deps/openssl` 3.5.10（仅 libcrypto）、`deps/zlib` 1.3.1 和 Mac 的 `deps/qrencode` 4.1.1。解压到 `srcDeps/<库名>`，去掉外层版本目录。
- Linux 构建机采用 Clang / LLD 23.1.7、LLVM 工具、CMake、Ninja、Perl、make、Python 3、zip，Qt 6.12.1 主机工具、简体中文翻译及许可文件。脚本假设 Arch 的安装路径。工具的原始校验值见 [tool-inputs.sha256](tool-inputs.sha256)，其中 ABI 清单用来分析导入符号，复核时直接使用已记录的导入表。

## 复核交叉构建

在 `desktop-cpp` 根目录执行。路径应为没有空格及 shell 特殊字符的绝对路径。每次使用空目录，先手动准备所选目标的依赖。

```bash
export A="$PWD"
export W="$(mktemp -d)"
cp -R "$A/packaging/apple/preview/." "$W/"
cd "$W"
```

1. 将 [Zig 0.15.2 源码](https://ziglang.org/download/0.15.2/zig-0.15.2.tar.xz) 中 `lib/` 的内容放在 `$W/zig/`。在 `zig/libc/include/any-macos-any/CommonCrypto/` 中补齐 Apple 开源的 [CommonRandom.h](https://raw.githubusercontent.com/apple-oss-distributions/CommonCrypto/main/include/CommonRandom.h) 和 [CommonCryptoError.h](https://raw.githubusercontent.com/apple-oss-distributions/CommonCrypto/main/include/CommonCryptoError.h)。两个头文件的 SHA-256 分别为 `81dbaeb9c2dabd7abdd79f5eba1bdf8c1dbd3549ea203b64632357fa389bd17d` 和 `19b7b69a7eb2d4b968acef158ec64de311e398bbe692464e62f1d1c35c090c2c`。
2. 按 [Qt 包地址](qt-sources.txt) 与工具校验值核对并解压选定目标的三个 Qt 包。Mac 的 `lib/`、`plugins/` 等目录放在 `$W/qt/`，iOS device 对应 `$W/iqt/`。保留完整插件目录、头文件、入口库及 iOS 的 `lib/objects-Release/`。准备好前述 `srcDeps/`，将 [rcodesign 0.29.0](https://github.com/indygreg/apple-platform-rs/releases/tag/apple-codesign%2F0.29.0) 放为 `$W/rc/rcodesign`。
3. 选择一个目标。`mac` 对应 ARM64 Mac，`intel` 对应 x86_64 Mac，`ios` 对应 ARM64 iPhone/iPad。

```bash
target=intel
python3 configure.py
bash buildbase "$target"
bash buildcrypto "$target"
bash runbuild "$target"
python3 link "$target"
python3 pack "$target"
```

`bridge/` 只声明用到的公开接口。构建时依据 Qt 导入、libc++ ABI 和 API 名称推断系统框架，复核脚本用 [imports/](imports/) 中当时的导入表生成链接器声明。`configure.py` 将 Zig 的 macOS libSystem 声明改标为目标平台供试验链接，未检查 iOS 是否提供相同的每个符号。Mach-O 中的 SDK 26.0 字段来自 Qt 构建目标。所有系统实现仍由设备提供，链接成功不能证明可加载。

为便于复核，脚本改用可变工作路径，保留原构建目标、依赖和参数。Intel 包修正许可文本中误写的架构并重新做临时签名，程序代码未变。整理后的脚本只复核了配置、命令生成、依赖映射和语法，未用它们重新从头交叉编译。压缩时间、链接布局及重新签名都会影响文件哈希。

## 验证边界

Linux 上的 Qt 离屏测试通过 11/11。用 [verify_preview.py](../verify_preview.py) 核对三个应用包的 Mach-O、入口、资源和代码页。两个 Mac 包还用 [check_qt_imports.py](../check_qt_imports.py) 核对了包内 Qt 引用。`rcodesign verify` 对三份临时签名均返回 1，报告空 CMS 解析失败。请使用 Apple 的 `codesign`、实际系统及设备独立验证。Gatekeeper、dyld、个人重签、启动、联网、后台音频与锁屏操作均未在真机确认。
