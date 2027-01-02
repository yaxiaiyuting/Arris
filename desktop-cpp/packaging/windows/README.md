# Arris Desktop · Windows x64

目标平台为 Windows 10 22H2 和 Windows 11 的 x64 桌面。Windows 与 Linux 共用 C++20、Qt 6 Widgets、libmpv、TagLib 和业务代码。当前提供未签名的本地测试包。
Windows 7 SP1 x64 请使用独立的 [Legacy 版](legacy/README.md)。


## 运行

两种方式选一种即可，都自带运行库和 FFmpeg。

- **安装版** 运行 `Arris-Setup-x64.exe`，之后从开始菜单打开 Arris Desktop。安装到当前用户的 `%LOCALAPPDATA%\Programs\Arris Desktop`。手动覆盖安装前先在托盘退出。可从 Windows 的“已安装的应用”卸载。
- **免安装版** 将 `Arris-Windows-x64.zip` 完整解压到可写目录，打开其中的 `arris-desktop.exe`。请保留旁边的 DLL、`ffmpeg.exe`、`qt.conf`、`plugins` 和 `translations`。

拖入本地歌曲或目录即可播放。空格控制播放和暂停，`Ctrl+L` 打开播放页，`Ctrl+Shift+Q` 退出。托盘可用时，关闭主窗口默认会将它隐藏到托盘。

两种方式共用 `%LOCALAPPDATA%\Arris\arris-desktop`。卸载会保留这里的个人文件。

| 子目录 | 内容 |
|---|---|
| `config` | 设置、由当前 Windows 用户的 [DPAPI](https://learn.microsoft.com/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata) 保护的 `credentials.dat` |
| `data` | 本地音乐索引、歌单、收藏、历史记录、播放状态、离线音频 |
| `cache` | 封面和歌词缓存 |

换电脑或从 Linux 切换过来时请重新登录、重新扫描本地音乐。Windows 盘符路径与 Linux 路径不同。复制程序目录不会带走个人数据。

## 应用内更新

从 1.0.0 升级需手动安装或解压一次。1.0.1 起可在「设置 → 关于 → 版本与更新」检查更新或切换启动时自动检查。
普通版和 Legacy 各自匹配安装版或便携版，下载前检查包名、平台、大小和 SHA-256，下载失败或校验不符时自动切换节点。

- 安装版校验成功后退出播放器并打开安装向导，安装程序等待原进程退出。按向导完成覆盖安装。
- 便携版校验成功后打开 ZIP 所在目录。先退出播放器，再解压覆盖原程序目录。

发布时使用 `desktop-vX.Y.Z` 标签，保留下面的文件名。客户端优先查询
[`/api/desktop/latest`](https://arris.de5.net/api/desktop/latest)，查询失败时回退到 GitHub Releases。
接口需提供字节数和 SHA-256。GitHub 结果优先读取附件的 `digest`，也支持从发布正文的校验表或 `sha256sum` 清单提取。
缺少有效校验信息时只提供官网下载入口。

| 版本 | 安装版 | 便携版 |
|---|---|---|
| 普通版 | `Arris-Setup-x64.exe` | `Arris-Windows-x64.zip` |
| Win7 Legacy | `Arris-Legacy-Win7-Setup-x64.exe` | `Arris-Legacy-Win7-x64.zip` |

## 在 Windows 构建

使用 [MSYS2 CLANG64](https://www.msys2.org/docs/environments/) 终端，先运行 `pacman -Syu`。如果提示重开终端，在新的 CLANG64 终端继续更新。安装同一套工具链与依赖，避免混用其他 Qt 发行版。

```bash
pacman -S --needed \
  mingw-w64-clang-x86_64-{clang,cmake,ninja,cppwinrt} \
  mingw-w64-clang-x86_64-{qt6-base,qt6-svg,qt6-imageformats,qt6-websockets,qt6-translations} \
  mingw-w64-clang-x86_64-{mpv,taglib,openssl,zlib,qrencode,ffmpeg} \
  mingw-w64-clang-x86_64-{python,python-pefile,nsis}
```

在项目根目录执行下列命令。低内存机器可先设置 `export CMAKE_BUILD_PARALLEL_LEVEL=2`。

```bash
bash packaging/windows/build.sh --installer
```

脚本配置 Release、编译程序并运行 10 组离线测试。通过后在 `build/windows/` 生成 ZIP 和安装版 EXE。只需 ZIP 时可省略 `--installer` 和 NSIS 依赖。开发时可以在 CLANG64 终端直接运行 `./build/windows/arris-desktop.exe --no-tray`。

`package.py` 从干净的临时目录开始，检查 x64 PE 导入和延迟导入，加入 Qt 平台、图像、网络和 TLS 插件、中文翻译与 FFmpeg，核对 MSYS2 包归属并检验 ZIP 的 CRC。详细清单在 `licenses/MSYS2.txt`。单独执行 `cmake --install` 只暂存程序和项目许可证，完整部署请用上面的构建脚本。

## 验收

- 在没有开发工具的 Windows 用户环境下分别启动安装版和解压版。将带中文、空格和 `#` 的 FLAC、MP3 文件拖入窗口，检查封面、时长、播放、暂停、定位、切歌和重启恢复。
- 播放时检查托盘、桌面歌词、耳机媒体键与 [Windows 媒体控件](https://learn.microsoft.com/windows/win32/api/systemmediatransportcontrolsinterop/nf-systemmediatransportcontrolsinterop-isystemmediatransportcontrolsinterop-getforwindow) 的曲名和进度。系统服务不可用时，Arris 在前台也能接收媒体键。
- 识曲的系统声音使用默认播放设备的 [WASAPI 回环](https://learn.microsoft.com/windows/win32/coreaudio/loopback-recording)。麦克风使用默认录音设备，需要 Windows 允许桌面应用使用麦克风。分别检查音量波形、取消、重试和无设备时的错误提示。在线识曲会向相应服务提交指纹。
- 测试卸载后确认开始菜单入口已移除，个人歌单和设置仍在。登录、在线播放和房间联机需要另行验证，默认测试不使用真实账号。

如需批量检查界面，在解压后的程序目录中运行以下 PowerShell 命令。截图模式使用隔离的数据目录和空音频输出，不能用于确认真实设备播放。

```powershell
Start-Process .\arris-desktop.exe -ArgumentList '--screenshot-dir', '.\qa' -Wait
```
