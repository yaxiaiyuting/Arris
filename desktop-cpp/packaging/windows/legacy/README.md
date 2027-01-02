# Arris Legacy · Windows 7 SP1 x64

免安装包完整解压后打开 `arris-desktop.exe`。Legacy 的配置、数据和缓存位于
`%LOCALAPPDATA%\Arris\arris-desktop-legacy`，可以和普通版并排安装。
使用前台媒体键和 WASAPI，禁用 WinRT 系统媒体控件。

## 在 Linux x86_64 上交叉构建

[标准 Qt 6.8 支持的平台](https://doc.qt.io/qt-6.8/windows.html)中不含 Windows 7。
此版使用 [Qt 6.8.6 社区兼容补丁](https://github.com/crystalidea/qt6windows7/tree/8149ae10285f9d97223ce3cde63903ff652e6ac6)
和独立的 MinGW-w64 POSIX 工具链。仅打开 CMake 开关不足以让新版 Qt 在 Win7 运行。

从项目根目录运行。需要 Bash、GNU 工具、curl、bsdtar、xz、Clang、CMake、Ninja、Meson、
pkg-config、Perl、make、Python 3、Jinja2、pefile、Vulkan 头文件及 Qt 6 lrelease。
用 `LRELEASE` 可指定翻译工具。打安装包时需将生成 64 位安装器的 makensis 和 7-Zip（`7z` 或 `7zz`）放入 PATH，
并指定 NSIS 的 COPYING 文件。使用依赖 MSVCRT 的 NSIS 插件，本次验证使用 MSYS2 MINGW64 的
`mingw-w64-x86_64-nsis 3.13-3`。CLANG64 版的 `System.dll` 依赖额外的 Universal CRT。
构建目录会写入第三方库的构建信息，建议用独立的临时目录。

```bash
src="$PWD"
scripts="$src/packaging/windows/legacy"
sdk=$(mktemp -d /var/tmp/arris-win7.XXXXXXXX)
"$scripts/prepare.sh" "$sdk"
"$scripts/build-base.sh" "$sdk"
"$scripts/build-audio.sh" "$sdk"
"$scripts/build-qt.sh" "$sdk"
(
    source "$scripts/env.sh" "$sdk"
    "$scripts/notices.sh" "${NSIS_LICENSE:?Set NSIS_LICENSE to the NSIS COPYING file}"
    cmake -S "$src" -B app "${cross[@]}" -DARRIS_LEGACY_WIN7=ON -DQT_HOST_PATH="$SDK/host" \
        -DOPENSSL_ROOT_DIR="$PREFIX" -DZLIB_ROOT="$PREFIX" \
        -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG -ffile-prefix-map=$src=. -ffile-prefix-map=$SDK=."
    cmake --build app --parallel "$jobs"
    python3 "$scripts/../package.py" --build app --prefix "$PREFIX" --installer
)
```

## 验证

可向打包命令重复传入 `--win7-system 目录`，指定从 Windows 7 SP1 x64 提取的
System32 和对应 Common Controls 6 目录。检查普通导入和延迟导入、版本、位数及随包 DLL 的导出。
打包时还会检查安装器本身，并解出内嵌的 NSIS 插件（包括等待播放器退出的 `System.dll`）逐一核对。
已有安装包可以单独验证：

```bash
python3 packaging/windows/legacy/verify.py --installer Arris-Legacy-Win7-Setup-x64.exe \
    --win7-system "$WIN7_SYSTEM32" --win7-system "$WIN7_COMCTL32"
```

未提供系统文件时只核对系统库名单、少数桌面接口及随包依赖，无法完整核对系统函数。
[WinPE 3.1](https://www.microsoft.com/en-US/download/details.aspx?id=5188) 中缺少的桌面接口按
[DirectWrite](https://learn.microsoft.com/en-us/windows/win32/api/dwrite/nf-dwrite-dwritecreatefactory)、
[Direct3D 11](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-d3d11createdevice)、
[Direct3D 9](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-direct3dcreate9) 和
[AVRT](https://learn.microsoft.com/en-us/windows/win32/api/avrt/nf-avrt-avsetmmthreadcharacteristicsw)
核对。系统文件仅作本机校验，不随包分发。

验证实际运行时需另测中文路径、多次启动、播放和暂停、媒体键、回录、安装和卸载。
Wine 的 Windows 7 模式不覆盖真实系统、驱动和证书环境。
