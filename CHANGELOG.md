# Changelog

> 本 fork（**Arris**，上游为 [GuitaristRin/Ncrust](https://github.com/GuitaristRin/Ncrust)）的完整版本历史。
> [README](README.md) 的「版本历史」只列一句话亮点，**逐版本详解在这里**。
>
## desktop-v1.0.1-preview.1 — 桌面歌词锁定穿透修复、右上角解锁图标与更新器加固（2027-01-02）

桌面端 · Windows 10/11、Windows 7 SP1 x64 Legacy & Linux (Arch / Debian / RPM) · 预发布测试包（内部版本沿用 `1.0.1`，供手动覆盖安装）

- **桌面歌词锁定 / 解锁修复**：
  - 移除每次锁定切换时销毁窗口 / `QWaylandLayerSurface` 的 `QWidget::setWindowFlags()` 调用，改为通过 `windowHandle()->setFlag(Qt::WindowTransparentForInput, locked)` 原地切换穿透；
  - Windows 下显式增删 `WS_EX_TRANSPARENT` 并调用 `SetWindowPos(..., SWP_FRAMECHANGED)`，未锁定时铺 `alpha=1` 透明底保证 DWM 命中稳定，并使用手动拖拽替代 `startSystemMove()`；
  - Linux Wayland 下修复 `m_hoverLeaveTimer` 误判（改用 `!underMouse()`）。
- **右上角常驻可点击锁图标**：锁定且歌词窗口可见时，在右上角保留独立非穿透顶层圆形锁图标（`LockHandleWindow`，`28×28` px，Wayland `LayerOverlay` / Windows `HWND_TOPMOST`），单击即可直接解锁（设置与托盘入口保留）。
- **Windows 更新器与打包加固**：改进 `DesktopUpdater`（`QSaveFile` 原子落盘、直接拉起安装器与测试注入）、`UpdateDialog`、`installer.nsi` 与 Win7 兼容校验脚本。
- **验证**：Linux 桌面 10/10、Apple 源码 11/11、Wine Win10 / Win7 各 10/10 `ctest` 及 100%/150% HiDPI 3 轮锁图标解锁拖动持久化通过；Win7 35 个二进制 15,483 项导入检查通过。
- **校验和**：
  - `Arris-Setup-x64.exe`：`7e72db58bac5157447e168e41bc4b432e879f40fe6aea44d8c024d7172c1b8b5`
  - `Arris-Windows-x64.zip`：`ed5d8ce827c8ab42c617b486e9077ee42e064d1ff4328c696600aaedaef67518`
  - `Arris-Legacy-Win7-Setup-x64.exe`：`491768fc1184a6a4c958d09a9e3a2e2d4db8861d17a963bee9b71a5c6b6523a6`
  - `Arris-Legacy-Win7-x64.zip`：`9f769ad16721f94950f147d7fa20f4c6351095f1791a6fb92d083b69ec873628`
  - `arris-desktop_1.0.1-1_amd64.deb`：`0f4fded3ae3210896fbfe1b302baa6b8a3f1abcac17ebe6107e55bbbdafc6d54`
  - `arris-desktop-1.0.1-1.x86_64.rpm`：`75f2244e96bdbc310973f1e08c6df9a60d7f9a7567dd70660f9a881cb188dae3`

## apple-v1.0.1-preview.2 — macOS 桌面歌词锁定修复与右上角解锁图标（2027-01-02）

Apple 预览版 · macOS 14.4+（Apple 芯片 / Intel）· 预发布测试包（iOS IPA 无改动，仍沿用 `apple-v1.0.1-preview.1`）

- **同步桌面歌词锁定 / 解锁修复与右上角锁图标**：与 `desktop-v1.0.1-preview.1` 同源修复，归档内仅主程序变化。
- **校验和**：
  - `Arris-1.0.1-macOS-arm64-lyrics-preview.zip`：`b217e677eff2237dc44de892a1cc0a064541edce106e92ee95dbca242f65e5c1`
  - `Arris-1.0.1-macOS-x86_64-lyrics-preview.zip`：`76603f04fb74c08a86533251b098cec3669b100e790b1dd7bac2c97c6a84f2a7`
  - `Arris-1.0.1-macOS-lyrics-source.zip`：`425e845b73300ddf0968f27f1750f0c0057562496a1ba828ffcea34be7536a05`

## v4.2.2-gpl — 一起听丝滑同步与非 CF 多源更新器（2026-12-31）

主线 · Android 10 及以上 · versionCode 252

- **一起听跟随端播放丝滑修复**：优化在线位置外推与播放态判定，消除同步过程中频繁硬 seek 导致的断音卡顿，并配合桌面端修复房间曲目一致性。
- **应用内更新器重构**：
  - 移除失效/慢速 Cloudflare 节点（`ghfast.top`、`gh-proxy.com`），切换为非 Cloudflare 优先的多节点池（`github.chenc.dev`、`ghproxy.net`、`hub.glowp.xyz`、`ghproxy.monkeyray.net`、`gh-proxy.org`）；
  - 探测增加独立 `probeBatch` 与 `450ms` 短宽限窗口，凑够可用源或超时立即取消慢连接；
  - 若最快分段源低于 `150 KB/s` 且 Gitee 可用，直接回落 Gitee 国内 CDN；单流回退优先走 Gitee。
- **同步桌面端 `desktop-cpp` v1.0.1**：包含 Wayland `LayerShellQt` 桌面歌词定位修复、分辨率无关比例记忆位置、对称三段式悬停工具栏，以及全新桌面端应用内更新检查（Windows 一键更新 + Linux 命令引导）。

## desktop-v1.0.1 — 桌面端应用内更新器与 Wayland 桌面歌词定位重构（2026-12-31）

桌面端 · Windows 10/11、Windows 7 兼容版 & Linux (Arch / Debian / RPM) · C++20 / Qt6 / libmpv

- **应用内更新检查与 Windows 一键更新**：
  - 新增 `DesktopUpdater`、`UpdateDialog` 与设置「关于」页「版本与更新」卡片（支持启动后静默检查与手动检查开关）；
  - Windows 安装版（含 Win7 兼容安装版）支持弹窗一键下载、文件大小与 SHA-256 校验后自动退出并拉起 NSIS 覆盖安装（加固 `installer.nsi` 中 `CheckClosed` 进程等待重试）；便携版下载 ZIP 后自动打开所在目录；
  - Linux 自动识别发行版（Arch / Debian / Fedora / Other），在更新弹窗中提供对应更新命令、一键复制与官网下载页跳转；
  - 优先查询 `https://arris.de5.net/api/desktop/latest`（失败自动回退 GitHub Releases API），采用非 Cloudflare 优先多镜像池与 12s 停滞看门狗自动切换。
- **桌面歌词定位与交互重构**：
  - 引入 Wayland `LayerShellQt` 锚点定位，改用分辨率无关的归一化比例记忆位置 `(0.50, 0.92)`，修复跨分辨率与 KDE Wayland 下重置后歌词居中或消失的问题；
  - 重排悬停控制条为对称三段式（上一首 / 播放 / 下一首居中，字号与译文 / 锁定 / 关闭分列两侧）。
- **校验和**：
  | 平台 / 版本 | 文件名 | 大小 | SHA-256 |
  |---|---|---|---|
  | Windows 10/11 x64 安装版 | `Arris-Setup-x64.exe` | 65.9 MiB | `c7efdb3ed15f3c0f337ecad9d40420313d6a15fcb0294ad8ff0d12c77f353060` |
  | Windows 10/11 x64 免安装 | `Arris-Windows-x64.zip` | 99.7 MiB | `72e78b861425a07928e43a3140da7bdc64310b88598c5878d102f073a895a35d` |
  | Windows 7 兼容版 x64 安装版 | `Arris-Legacy-Win7-Setup-x64.exe` | 23.0 MiB | `fc60777205aed1ecdfb01c50b9e803dbb7dcbae5b49b0d70d7dcaddb1cb12daf` |
  | Windows 7 兼容版 x64 免安装 | `Arris-Legacy-Win7-x64.zip` | 31.2 MiB | `b68d4a79c31e837527897bdcbdcbec386a6afd2f53878aacd5dbca50f7105ea4` |
  | Linux Debian / Ubuntu | `arris-desktop_1.0.1-1_amd64.deb` | 1.5 MiB | `73d7c5c056d910bc5abf891c9b5d2734c03aa992b6d1f13c3b25748c4a9a8516` |
  | Linux Fedora / RPM | `arris-desktop-1.0.1-1.x86_64.rpm` | 1.6 MiB | `e94d5aebdf5a94a924212a8cd8f2f3b07e6ac309f632f8d2a7b6e7e8fb9cf51c` |

## v4.2.1-gpl — 同步桌面端二级菜单与设置设计（2026-12-30）

主线 · Android 10 及以上 · versionCode 251 · 准备发布

- **设置与二级菜单同步桌面端设计**：将桌面端的分组卡片与二级菜单规范回移至手机端（不改动已重构的五个主页面）：
  - `SettingsGroupScreen` 新增 `partitionSettingsSections`，按分组渲染 `arrisSurface()` 卡片、6dp 圆角存储进度条与药丸形系统强调色刷新按钮；
  - 统一 `DetailScaffold`、`SettingsRows`、`LiveUpdateSettingsRow`、`SettingsAccountSection`、`BiliAccountBlock`、`EqualizerScreen`、`UpdateScreen` 的二级页面层次与留白；
  - 重排 `SongMenuSheet`、`AddToPlaylistSheet`、`EditPlaylistDialog`、`CreatePlaylistDialog` 的操作弹层与弹窗视觉。
- **主仓库收录桌面端**：新增 [`desktop-cpp/`](desktop-cpp/) 目录，收录 Windows 与 Linux 桌面端 v1.0.0 完整源码与打包脚本。
- **测试**：新增 `SettingsSectionGroupingTest.kt`，`testDebugUnitTest`、`compileDebugAndroidTestKotlin` 与 `:app:assembleDebug` 离线构建均通过。

## desktop-v1.0.0 — Windows / Linux 原生桌面端首个正式版（2026-12-30）

桌面端 · Windows 10/11 & Linux (Arch / Debian / RPM) · C++20 / Qt6 / libmpv

- **多音源与核心播放**：网易云音乐、QQ 音乐、B站三音源直连，支持高音质无损 / Hi-Res 阶梯降级、逐字歌词与桌面悬浮歌词、听歌识曲（Linux PipeWire/PulseAudio，Windows WASAPI）、本地音乐扫描与均衡器。
- **一起听（RoomWire 中继 + 局域网直连）**：协议对齐 Android 端 `RoomWire.kt` / `relay/src/index.mjs`，修复房主切歌/成员入房广播同步与时钟偏移门禁；修复部分 Linux 发行版上 `FixedFont` 命中 `PowerlineSymbols` 导致房间码显示为方框 `□` 的问题。
- **桌面端 UI 与交互**：设置中心 Hub + 7 个二级页面（含关于页链接对比度与圆形 Tux 徽章）；恢复原版简洁音乐库布局（导入本地音乐 + 听歌识曲），新增歌单右键菜单（导入本地库、收藏全部、复制歌单名/链接、本地歌单重命名/删除）。
- **跨平台打包**：
  - Linux：Arch `PKGBUILD`（`arris-desktop-git`）、Debian `.deb` 与 RPM `.rpm` 打包支持；
  - Windows：NSIS 安装器模板（`packaging/windows/installer.nsi`）与 `arris.rc` 自动同步 CMake 版本号、WASAPI 采集与 Windows 媒体控制（SMTC）集成。
- **验证**：桌面端 `ctest` **9/9 测试通过**；Arch 包 `arris-desktop-git 0.1.0.r10.gec99ec8-1`（含字体修复）及 `v1.0.0` 构建已验证。

## v4.2.0-gpl — 界面重绘与桌面小组件：唱片、声波统一整套体验（2026-12-29）

主线 · Android 10 及以上 · versionCode 250 · 正式版

**这不是一次补丁，是 4.1.15 之后 90 个提交攒出来的一代。** 两件大事：五套主页面按「唱片 + 声波」重绘，以及全新的桌面小组件。

- **界面重绘**：深色音乐库 / 播放页 / 底栏换新——墨色底、薄荷绿、月夜封套（浅色仍是米白 + 松绿 + 日景）；发现、音乐库、搜索、听歌识曲、一起听五个主页面统一视觉语言，封面取色打柔光（`CoverLight`）、静态唱片套（`RecordArt`）、歌单用真实封面与独立播放键；队列歌曲行统一大圆角，迷你播放器播放键与展开态主按钮一致。窄屏 / 短屏 / 大字体（1.6 倍）/ 横屏分栏逐项对齐：分栏三键至少 48 dp、封面避让均衡器、底栏按最宽标签成组定字号、缺图用静态唱片。
- **桌面小组件（全新一套）**：桌面唱片卡按尺寸自适应（<250 dp 窄条、≥250×110 中卡、≥156 dp 独立歌词区、≥190 dp 多显示下一句），显示封面、逐字高亮与进度；两格桌面歌词横条（柔和过渡 + 长按添加入口）与快捷方式；「我的 → 桌面小组件」四档歌词模式（跟随播放器 / 逐字 / 逐行 / 关闭）；桌面冷启动可直接续播、切歌，服务退出后仍可控；升级时识别桌面已有实例并收起添加提示。
- **播放链路加固**：切后台时核对前台服务（缺失就补回）、媒体键重启时恢复播放断点、缓冲期保留暂停入口并拦截迟到的播放请求、可恢复的音频输出异常不再清空队列、后台缓冲重试与换网续播按当前加载任务交接、曲首断流快速回填、长失焦耗尽保留期后及时重新取链、音质切换尊重暂停和音频焦点、等待首条链接时保留前台通知并响应耳机暂停。
- **一起听 / 识曲 / 搜索**：邀请与房间操作进入首屏并适配多语言大字；识曲入口与提示跟随语言、大字下保留主操作；搜索提示与离线缓存入口在大字下完整显示。
- **账号与网络**：网易云凭据轮换按请求来源与会话版本保存、会话失效时保留本地凭据、扫码申请与轮询沿用同一二维码的 NMTID、统一 xeapi 客户端版本、区分取链接口与单曲的 404。
- **i18n / 无障碍**：补齐八种语言的播放进度读屏名称（可调进度条，取消拖动会撤回预览）；多处大字体布局修复；深色界面相邻歌词与译文对比度提高（深色 2.40 → 10.21、浅色 1.67 → 6.42）。
- **其它**：去掉后台波形处理里的整块 PCM 拷贝；按实际播放区间结算网易云听歌时长；拦截缓冲振荡造成的媒体通知风暴（`LyricNotifyGate` 最小间隔提高到 2000 ms）。

验证：全量 JVM **3874 例 / 0 失败 / 5 跳过**（385 suites）；`assembleRelease` 通过，v2 签名通过。真机本轮未做（无设备连接）；界面与小组件有专用静音模拟器的 46+ 项离屏验收（见 `docs/design/browse-and-play.md`、`docs/design/desktop-widget.md`）与后台播放模拟器验收（[docs/verification/v4.1.15-background-fix](docs/verification/v4.1.15-background-fix/)）。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.2.0-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.2.0-gpl.apk) · SHA-256 `77cc5061dcbd2dc736b3ec6d4d49a76e9affbe52ec5ec2b7e41ad1b819159ae2`

## v4.1.15-gpl — 熄屏 + 耳机间歇掉播：一次读超时不再判死整首歌（2026-12-11）

主线 · Android 10 及以上 · versionCode 249 · 正式版

- **一次 10 s 读超时不再清空整首歌**：media3 默认策略是 3 次重试、间隔 0/1/2 s，配 `MediaHttp` 的 10 s 读超时，约 **10–16 s** 就走 `onPlayerError`，服务随即 `stop() + clearMediaItems()` —— 把还剩 30~60 s 的缓冲、队列和音频焦点一起扔掉。熄屏后 Wi-Fi 省电 / 复用连接被 NAT 静默丢弃正好触发这条链，用户听到的就是「播几秒，十几秒后掉」。新增 `PlaybackLoadPolicy`：瞬时传输错误按 1/2/4/8/16/30 s 继续等（最多 6 次，合计 61 s ≈ 满 buffer 窗口），403/404/416 这类确定性失败仍立刻交回上层去重新取链。
- **卡顿自愈不再和 loader 抢**：12 s 卡顿判据原本会在 loader 重试期间 `stop → seekTo → prepare`，把整条重试链作废、把「等 30 s 网络回来自动续上」变成「重新取链」。现在判据在「刚报过 load error + 仍 BUFFERING」的 90 s 窗口内让路，只留一条 `stall deferred` 日志。
- **出声不再清零复活退避**：旧实现 `if (isPlaying) resetPlaybackRecovery()` 把 `attempts` 与 30 分钟窗口一起清掉，「播几秒 → 断十几秒 → 再播几秒」的链路里退避永远停在 15 s 一档，复活退化成每 15 秒一次的换链节拍器。现在出声只记健康起点，**连续健康播放 ≥60 s** 才把下一次故障当成新事件；熄屏没有触摸去重置取链额度时，阶梯终于能累进。
- **熄屏强制关闭 audio offload**：media3 在 offload 睡眠期间会主动放掉 partial wake lock（`stayAwake = playWhenReady && !isSleepingForOffload()`）。用户关掉「音频可视化 / 界面动效」后 offload 会在运行中打开，熄屏时一旦 offload 回调迟到，硬件缓冲排空、位置冻结，正好落进 12 s 判据。现在熄屏一律走软件解码，ExoPlayer 持续持锁，代价只是熄屏时几个百分点的 CPU。
- **可观测性**：新增 `onLoadError` 日志（错误类型 / 第几次 / 下一次退避或放弃）与 `screen interactive=...` 日志，下一次真机复现可以一眼分清「在读超时重试」和「已经判死重取链」。
- **主线并入源码重构线**：`refactor/arris-source` 的 172 个提交合并进 master（车机离线点播 / 追加 / 换源、默认网络交接后的重新取链、服务重建后的续播断点与离线缓存归属），与上面四条播放修复同批出包。

验证：全量 JVM **3812 例 / 0 失败 / 6 跳过**（374 suites）；`lintDebug` 零 error、`compileReleaseKotlin` 与 `assembleRelease` 通过。真机「熄屏 + 耳机」对照**未做**（本轮无可用设备），复现步骤与必看字段见 [docs/verification/v4.1.15/VERIFICATION.md](docs/verification/v4.1.15/VERIFICATION.md)。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.15-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.15-gpl.apk)

## v4.1.14-gpl — 后台播放的复活链路：退避不再被清零、网络恢复立刻重试（2026-11-27）

主线 · Android 10 及以上 · versionCode 248 · 正式版

- **网络恢复立刻重试**：真机现场（23:43–23:45）取链连续超时导致 `pause_failed` 把播放按停，复活按 15s→180s 退避重试；而网络可能在 10 秒后就恢复了，用户看到的是「网早好了、歌一直不放」。现在服务订阅 `DefaultNetworkObserver.changes()`，路由一旦 online 就把退避清零，2 秒内的下一次 tick 立刻重试。实测：断网 → 切歌触发 `pause_failed` → 恢复网络 → **1.5 秒内恢复播放**（`ok in 1186ms`）。
- **复活退避不再被「重推同一首」清零**：`updateTrackMetadata` 原来无条件清 `resurrectAttempt`，而 UI 侧重试会把同一首重推一次 ⇒ 日志里 `attempt=2` 之后又变回 `attempt=1`，退避永远停在 15 秒一档，每次复活都白付 2×8 秒连接超时。改成只有**曲目身份真的变了**才清零。
- **播放启停日志一次说全**：`playWhenReady` 的 `reason` 现在打名字（USER_REQUEST / AUDIO_FOCUS_LOSS / BECOMING_NOISY / REMOTE / END_OF_MEDIA_ITEM），并附 `suppression` 与 `playbackState`；`suppression` 变化单独记一条。此前现场只留下 `reason=1` 这种裸数字，分不清「媒体键 / 焦点被抢 / 自己按停」——本轮就有一条是把 adb 注入的媒体键误当成 App 卡的。
- 顺带把设备 logd 环形缓冲调到 16 MiB 用于排障（设备侧设置，不在安装包里）。

验证：全量 JVM **3795 例 / 0 失败 / 6 跳过**（373 suites）；`assembleRelease` 成功；发布包与手机上的测试包**同哈希**（`07ea76d8…`）。真机（PLC110 / Android 17 / ColorOS 16）断网/恢复实验见上。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.14-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.14-gpl.apk) · SHA-256 `07ea76d8c3cd41bb49af11181aeb16702ebfc8853a97671b53c3d72fbeade4d8`

## v4.1.13-gpl — 修搜索页筛选档浮在结果行上（2026-11-25）

主线 · Android 10 及以上 · versionCode 246 · 正式版

- **搜索页筛选档回到结果上方**：v4.1.12 给搜索页加悬浮下拉指示器时，把整个 `when (currentType)` 包进了 `Box`，于是那一支里的兄弟节点（筛选档、加载行、结果列表）从「竖着排」变成「叠着放」——`只看 ncm / 只看 qm / 只看 B站` 三个胶囊直接压在第一行结果上（用户截图）。现在 `Box` 只当悬浮指示器的画布，里面再包一层 `Column` 恢复竖排，视觉与 v4.1.10 一致、指示器仍是悬浮层。
- 其余内容与 v4.1.12 完全相同（库页表头收起、单曲搜索与加载更多、艺人页单曲取全、识曲点按即播/长按搜索、后台复活）。**4.1.12 请直接跳过。**

验证：全量 JVM **3795 例 / 0 失败 / 6 跳过**（373 suites）；真机（PLC110 / Android 17 / ColorOS 16）搜「love」确认筛选档在统计行下方、结果从它下面开始。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.13-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.13-gpl.apk) · SHA-256 `202f1d6d503cdbe142d6c5e3aca1620b13d59852bb55c795e39f3615cabd1c4b`

## v4.1.12-gpl — 库页表头随拖动收起、单曲搜索与加载更多、艺人页单曲取全（2026-11-25）

主线 · Android 10 及以上 · versionCode 245 · 正式版

- **库页表头随拖动收起**：`听歌识曲 / 一起听 / 单曲·歌单·专辑·离线` 这一整块现在跟着列表一起滑走（下拉到顶再展开），单曲 tab 的搜索框与计数行也搬进列表当首项跟着滚。真机实测表头原本占掉 1272×2800 屏上的约 1180px，收起后列表拿回整屏。实现是「高度缩 + 整体上滑出 + 裁顶边」，不是从底部压扁（压扁会把 tab 条拦腰截断）；`collapsePx` 只在 layout 与 nestedScroll 回调里读，拖动期间零重组。三处真机修：惯性段必须参与收起（否则一甩就停在半收起）、手势结束吸附到两端（否则出现「看得见 tab 条、往下拉没反应」的死区）、吸附按甩动方向（否则往下拉出一半松手又被吸回去）。
- **单曲 tab 的「加载更多」**：原来是滚到末尾自动拉下一批，现在改成列表末尾一个显式按钮（加载中显示「正在加载更多…」并禁用重复点击），只在未搜索且还有未加载曲目时出现 —— 搜索态下列表是已加载集合的子集，底部再放按钮会让人以为搜索能翻页。
- **单曲 tab 本地搜索**：只过滤已收藏的 `savedSongs`，一个请求都不发；歌名 / 艺人 / 专辑三段分别匹配、多词 AND、大小写不带 Locale（土耳其语系统的 `I` 不会折成 `ı`）、折叠全角空格。两档空态分开（「库里没有歌」vs「这次没搜到」），搜索框在两档里都保留 —— 没命中也得有一个能清关键词的出口。
- **艺人页单曲不再只有 30 首**：根因不是显示截断，而是取数走的是「按艺人名搜索 limit=30」——① 上限 30；② 按名字召回，同名与翻唱会混进来；③ 搜索相关性 ≠ 艺人热门排序。改成 `/eapi/v1/artist/songs`（按艺人 id，实测一页上限 200、offset 分页有效且不重复），策略是「一页 100、最多两页 = 200 首，短页/失败即停」，取不到才回落到名字搜索并记日志。响应体量实测 30 首 ≈149KB / 100 首 ≈438KB / 200 首 ≈845KB。连带把 `PROBE_LIMIT` 从「两侧合计 60」改成「每侧 100」——否则 QQ 一侧会被 pcm 挤出的那 100 首整个挤出探测预算，`preferredSource` 的跨源判定会静默失效。
- **识曲结果点按即播、长按去搜索**：结果卡整块 `combinedClickable`；点按拿 `providerTrackId`（网易识曲返回的就是 ncm 歌曲 id）换详情直接入队，先领播放意图代次，迟到的播放不抢用户刚点的歌；长按切到搜索页并预填关键词。取不到详情时退到搜索，不给点了没反应的死按钮。
- **下拉刷新指示器改成悬浮层**：旧实现是列表第一项、靠 `translationY` 往上滑出槽位，真机上被 header 切掉一半，且 `reveal` 有 0.15 下限导致手指一动就插一项 40dp 进列表、内容上下各跳。现在是不占布局的 40dp 悬浮小方块，内容零跳动。
- **后台「死掉」时服务自己重新取链续播**：两条既有恢复路径都有次数上限（服务侧同曲目只试一次且不换 URL；UI 侧预算用尽就 `pause_failed` 停掉），于是网络抖两三分钟这种会自愈的场景在熄屏后台停在最后一步。新增 `PlaybackRecovery`（判死 15 秒 + 退避 15s→30s→60s→120s→180s 封顶、不设次数上限 + 30 分钟总窗口），复活 = `SourceRouter` 重新取链 → 从断点续播。区分「失败型暂停」与「用户暂停」是关键：`pause_failed` 也会 `player.pause()`，以 `playWhenReady` 为准会把最该救的那种死法判成用户不想听。

验证：全量 JVM **3795 例 / 0 失败 / 6 跳过**（373 suites）；`assembleRelease` 成功，制品 SHA-256 `b27ff8e4…`。真机（PLC110 / Android 17 / ColorOS 16）逐项看过：表头上滑收起、下拉展开、甩动后不再停在半收起、歌曲占满整屏。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.12-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.12-gpl.apk) · SHA-256 `b27ff8e437f4dd09ac79d7379e0f17bc6e9d0f538df542e621a809a6c95de1b7`

## v4.1.10-gpl — 取链不再被死地址拖死：地址族回退、流级重试与请求去重（2026-11-22）

主线 · Android 10 及以上 · versionCode 243 · 正式版

- **取链失败换地址族重试**：`AddressPreference` 在连接层失败后进入 3 分钟 IPv6 优先窗口，重试用尽进 3 分钟冷却、期间不再来回翻面，换网（`clearFailoverState`）一并清空。根因是真机现场量到的：`interface3.music.163.com` 的 A 记录 `117.135.207.67:443` 被 SYN 黑洞（8/8 超时），同域 AAAA `2409:8c6a:b021:1400:0:4:0:3` 可以连（`nc` exit=0）；旧逻辑「有 IPv4 就丢掉 IPv6」把客户端钉死在死地址上，每首歌付 2×8s 后判 `failure=NETWORK`、把播放按停。`interface` / `interfacepc` / `interface3` 三个主机名解析到同一条 A 记录，换域名不解决问题。修后同一坏窗口：`conn=3271ms tls=72ms`、`level=jymaster ok in 10045ms`（正常网络 1259ms）。
- **地址族健康记忆**（`network/AddressHealth.kt`）：按 host 记住哪一族成功/失败（记忆 10 分钟、pending 2 分钟），判定抽成纯函数 `FailoverVerdict`；失败日志带 `fam=` 与 `failover=ok/fail`，回退胜负可统计。真机 v4 时通时断的那段窗口实测胜率 **2/4**。
- **同一 `(songId, level)` 的在飞请求合并**（`player/InFlightCoalescer.kt`）：预载与正式播放两路取链此前零去重，同一首歌并发两次；现在单飞、发起方代管、等待方接管，同一首歌三次跳曲的请求数 2.0 → 1.67。
- **`REFUSED_STREAM` 按流级重试，能力探测不再取消请求**：`fetchQualityCapability` 的 1.2 秒 `withTimeoutOrNull` 会把在飞连接直接砍掉，服务端因此回 `CANCEL`；现在预算不变但不取消请求，`REFUSED_STREAM` 归流级可重试，见过复位的 host 5 分钟内直接走 h1（`network/StreamResetMemo.kt`）。3 分钟窗口内复位日志 3 → 1。
- **复用连接上的流级复位换新连接重试一次**（`player/ReusedConnectionRetry.kt` 判定表）；失败日志里的 `reused=` 改为粘性记录本次 call 是否复用过连接 —— 此前 OkHttp 换新连接会把 `reused` 覆盖成 false，正好抹掉证据。这一项同时证伪了「熄屏期间是复用连接被对端悄悄关掉」的猜测：整段会话 245 次失败全是新建连接，8 次 `reused=true` 全是流级复位，没有一次「复用 + SocketException」。
- **诊断**：`NcrustNetDiag` 一行给出 host、解析出的全部地址与异常（release 可见，按 host 5 秒、5 分钟 20 条限流）；`HttpTimingListener` 输出 dns / conn / tls 分段并带 `addr=` `fam=` `tried=`。

验证：全量 JVM **3758 例 / 0 失败 / 15 跳过**（369 suites）；真机（PLC110 / Android 17 / ColorOS 16）装 243 后同一坏窗口取链成功、`media_session` 持续 PLAYING。v4.1.9-gpl 为内部测试包，未发布，内容全部并入本版。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.10-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.10-gpl.apk) · SHA-256 `a561a5569c120f8c08d5437bfb603855b97387d1c7a94ad72b22761e4803bb46`

## v4.1.8-gpl — 后台播放保护引导、播放卡顿自愈与通知节流（2026-11-22）

主线 · Android 10 及以上 · versionCode 240 · 正式版

- **后台播放保护引导页**（设置 → 通用 → 后台播放保护）：按机型识别 ColorOS / HyperOS / OriginOS / HarmonyOS / EMUI / MagicOS / Flyme / One UI，给出该厂商的三步说明与最近任务锁定方式，并把「关闭电池优化」做成系统授权对话框（真正改变 Doze 白名单的动作）。ColorOS 上「自启动」与「应用耗电管理」两页带签名权限、第三方无法直跳（实测结论已写进代码注释），因此按钮退到设置首页与应用详情页，这两处是系统允许的极限。
- **播放卡顿自愈**：旧实现只在 `STATE_BUFFERING` 时观察卡顿，READY 但时钟不前进这一支从没人管，且恢复回调挂在 ViewModel 上（后台/熄屏时为空）。现在改为服务侧常驻 2 秒判据（有播放意图 + 位置 N 秒不前进 + 非用户暂停），先由服务自己 `stop → seekTo → prepare`，ViewModel 回调只作补充；同一次卡顿只报一次。
- **网络抖动不再永久暂停**：取链网络失败改为 2s→5s→10s→20s→30s 退避，窗口内不设次数上限（10 分钟才交回用户），窗口从第一次失败起算；当前项仍在出声时不按停。
- **通知节流**：状态类更新立即发，内容类（歌词行 / 进度）≥5 秒一档，被限流的一次补发不丢行。真机实测通知重建由 12.3 次/分降到 10.1 次/分，密集段从 1–2 秒收到严格 5 秒（ColorOS 的 `OplusNotificationFixHelper` 每次 `notify()` 触发 2 行日志，之前被误读成 OEM 轮询）。
- **诊断**：每 15 秒一条 `tick state=… position=… buffered=… suppression=… stalledFor=…`，用来分辨"时钟不前进"与"数据源卡住"；`stalledFor` 持续增长时带 ` STALLED`。

验证：全量 JVM **3717 例 / 0 失败 / 6 跳过**；真机（PLC110 / Android 17 / ColorOS）两次 10 分钟熄屏后台播放 tick 无空洞、`stalledFor` 全程 0；断网实验按 v4.1.7 的退避自动续播。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.8-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.8-gpl.apk) · SHA-256 `20f7c00282332c02a29f894050ed7aac6065e0a8302bb4d973b921699b33e36b`

## v4.1.6-gpl — 生日祝福视觉重构、扫码登录可靠性与 WebView 闪烁（2026-11-20）

主线 · Android 10 及以上 · versionCode 233 · 正式版

- **生日祝福视觉重构**：新增 `CelebrationDesign` 设计层——午夜深林到极光幽绿的夜空渐变（`#07130D → #132B1F`）、香槟金系统（`#FFE9C8 → #F3C486`）、微光磨砂玻璃背板与金丝描边、统一药丸胶囊按钮。吹蜡烛阶段加入声波呼吸环；祝福语改为双层信笺卡片、三行错峰淡入，核心一句加粗暖金；自由听众席升级为音乐典藏卡（波形微标 + 高亮曲名 + 就听这首/换一首/继续听歌）；迟到的生日祝福改为「时光生日信函」；日期选择对话框改用极圆角容器。
- **舞台几何恒定**：`footerReserve` 固定（生日 210dp / 听众 140dp）、`footerLift` 恒为 0，Tux、蛋糕与背景在全流程不再上下跳动或缩放。灭烛到暗幕平滑承接（0.67 → 全暗），不再白屏闪一下。
- **WebView 祝福页去掉石台抬升**：`#svg-scene` 改为静态 `translateX(-50%)`，删除 `--final-rise` / `--final-shrink` 与 `motion.js` 里 1.7s 的 `--final-frame` 补间。原先每帧亚像素偏移让整张 SVG（石台、石阶高光缝、高斯渐变池）重栅格化，表现为高频抖动。
- **QQ 扫码登录可靠性**：切后台/断连不再误判失败——ping 失败先重连、新增 `Disconnected` 分支、回到前台立刻做一次状态探测；后台期间失败不计入降级计数，阈值从 3 次/6 秒放宽到 15 次/30 秒；带跳转凭证时跳过 `removeAllCookies`；Cookie 注入覆盖 `ssl.ptlogin2.qq.com`、`graph.qq.com` 并设 `.qq.com` 根域，探测时合并 `y.qq.com` 与 `qq.com` 两域。

验证：全量 JVM 通过，`assembleRelease` 成功，APK Signature Scheme v2 校验通过。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.6-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.6-gpl.apk) · SHA-256 `49eddb14a1d2090951c3b4d0c596ca16673815665e9d0521502b5ca3f3a43265`

## v3.7.38-gpl（LTS）— 回移多选、封面与下拉刷新（2026-11-20）

LTS · Android 7 及以上 · versionCode 231 · 正式版

- **歌单长按多选**（云端与本地）：`PlaylistSelection` 状态机、顶部选择条（已选 N 首 / 全选 / 取消全选 / 移出歌单）、行尾「⋯」单条菜单；非自建歌单的批量动作是「添加到下一首播放」，本地歌单是「从本地歌单移除」。
- **歌单封面**：没有封面时取第一首歌的专辑图；空歌单退回名字首字占位。详情页、库界面卡片式与列表式三处统一。
- **下拉刷新**：指示器改为纯跟手并加半透明底板与分隔线；修掉「刷新后一直转圈」「拉不下来」；本地歌单页移除下拉刷新（没有可同步的远端来源）。
- **离线可播状态**：失败标记下沉到 `OfflineUrlStore` 并跟随 URL；只有服务端拒绝型错误才记失败，真正出声即解除，换号/登出清空。
- **生日祝福视觉重构与 WebView 闪烁修复**：与主线同源。
- **QQ 扫码登录可靠性**：与主线同源（切后台/断连不误判、Cookie 两域合并）。

验证：3465 项 JVM 测试通过（4 条既有探针守卫跳过），`assembleRelease` 成功，v2 签名校验通过。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v3.7.38-gpl) · [官网直链](https://arris.de5.net/get/Arris-v3.7.38-gpl.apk) · SHA-256 `0b199665e2cf5fcddec1a16293fd5fdf9fd059d0b9cc95d89dc945066f96e1f4`

## v4.1.5-gpl — 歌单多选、离线可播状态与点击反馈（2026-11-15）

主线 · Android 10 及以上 · versionCode 230 · 正式版

- **歌单长按多选**：云端歌单详情长按任意曲目即进入多选（原来长按弹单条菜单），顶部选择条含「已选 N 首 / 全选 / 取消全选 / 移出歌单」，他人与收藏的歌单换成「添加到下一首播放」；单条菜单挪到行尾「⋯」，四项内容不变。本应用内新建的本地歌单同样支持，批量动作为「从本地歌单移除」。
- **歌单封面**：自建歌单服务端不给封面时，库界面（卡片式与列表式）与详情页统一取**第一首歌的专辑图**；空歌单才退回名字首字占位。本地歌单不再显示通用的播放列表图标。
- **离线 URL 可播状态**：起播失败时只有「服务端拒绝这条 URL」那一类错误（4xx / 文件缺失 / 无权限 / 内容类型不符 / 解析失败）才把该 URL 记为不可播，离线挑选档位时跳过；真正出声、解析出新 URL、重新写入字节都会恢复。网络抖动、解码器不支持、音频 sink 失败**不记**——否则一次地铁里听歌就会把离线回放禁到进程结束。标记只在内存，换号、清空缓存、删歌、LRU 淘汰都会清理。
- **点击反馈不再排队**：Kanesumi 默认交互反馈由串行 `collect` 改成 `collectLatest`，连点只播最新一次（迷你播放条的上一首/暂停/下一首、分段控件、列表行、对话框按钮都受益）；分段控件与多选条另走可打断的一次性动画。
- **下拉刷新**：指示器改为纯跟手（不再有可重播的时间轴动画）、加半透明底板与分隔线；修掉「专辑页/歌手页刷新后指示器一直转圈」「本地歌单拉不下来」；**本地歌单彻底移除下拉刷新**（没有可同步的远端来源，同步入口只在右上角）。
- **输入框**：Kanesumi `MetroTextField` 的输入区铺满宽度，点框任意位置都能聚焦（原来只有点到 placeholder 文字才进输入态）。
- **上游夹具**：接入 Ncrust 1.4.3 的 `spec/fixtures/{quality,queue,lrc}`（与上游逐字节一致），新增 18 条走生产实现的一致性断言。

验证：全量 JVM 3,689 项（3,683 通过、6 跳过、零失败，359 个类）、签名构建通过。**真机弱网、胶囊外观与厂商进程冻结仍待复测。**

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.5-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.5-gpl.apk) · SHA-256 `eaa98029c7a8bd87f5e4c107fd5628759aa5aedcd89f9df227c7eb37cba9bea9`

## v4.1.4-gpl — 后台服务恢复、实时通知与离线起播（2026-11-15）

主线 · Android 10 及以上 · versionCode 229 · 正式版

- **后台播放恢复**：播放与换曲期间由媒体前台服务维持链路，沿用 Media3 的唤醒锁。系统重建服务时按原曲、队列和断点恢复；Android 14 隔离测试从队列第二首的 8 秒位置续播，重新预载了下一首，也确认手动暂停后不会自行播放。
- **实时通知（Android 16 起）**：设置 → 播放与音质 → 实时通知 显示「不支持／未提升／已提升」，点击进入本应用的系统通知设置；发布后约 600 ms 回读 `FLAG_PROMOTED_ONGOING`，从系统设置返回时重新读取。播放卡显示歌名、歌手、可确认的音质与有数据时的专辑名，长曲由系统计时。整曲缓存、安装包下载、识曲进行中和一起听等待都接入，任务结束或取消后撤回；整曲缓存从歌曲菜单发起，支持网易云与 QQ 已获准播放的完整音频。
- **歌词**：媒体会话按实际展示的内容更新歌词（主行切换与翻译来源不同步的问题）；网易云歌词预取与起播共用一次请求；提取歌词读取的并发共享；换号期间按实际登录代次接收歌词，旧账号的响应不再写进新会话。
- **离线缓存**：离线起播按优先级查找缓存档位，不再逐档探测；复用离线库已排序的曲目快照；离线索引的锁归属明确到单层。
- **网络与预取**：旧网络的取链失败不再冷却新线路；等线路刷新后再补发下一曲预取；整曲缓存立即取消时也释放任务槽位。
- **波形**：批次间隔改用柱序号差计算，长会话下不再随时间漂移。

验证：离线全量 JVM 3,622 项（3,618 通过、4 跳过、零失败，352 个类）、Lint 0 错误 93 警告、Release Kotlin 编译与签名构建通过；上一轮交接记录里 Android 14 隔离测试 14 项通过、Android 16.1 模拟器实测系统给出 `FLAG_PROMOTED_ONGOING`。**荣耀/小米胶囊外观、厂商系统冻结进程时的后台表现、弱网与频繁切网仍待真机复测。**

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.4-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.4-gpl.apk) · SHA-256 `7f24b6fcf84da8b462fa3e4bd227e5508cf14d2ffb7757325477713b11d7dac7`

## v4.1.3-gpl — 源码重构、队列持久化与缓存对账（2026-11-13）

主线 · Android 10 及以上 · versionCode 228 · 正式版

这一版没有新界面，全部是内部结构与性能修复：46 个提交里 172 个生产文件动过。改动面按文件算是 37.1%，可以理解成一多半的核心代码被重新梳理了一遍。

- **后台队列**：队列、游标和随机轮次同批保存，恢复时不会读到不同步的状态；游标更新只写游标键，5,000 首队列连续移动三次游标的整列写入从 4 次降到 1 次；播放整张歌单时若续播记录为空就跳过队列遍历。移除最近任务后由播放器接续队列，恢复队列时对齐后台已切换的曲目，顺序队尾停止时统一「下一首」选中状态。
- **前台服务与取链**：取链和曲终交接期间保留前台服务；后台直接交接待取链状态，不再重建；音频回到前台预热复用实际媒体连接池，媒体项解析出的曲目身份和码率采样依据都复用同一份结果。
- **收藏与离线缓存**：收藏写入绑定发起时的登录账号，同曲串行、批量按曲目去重，已完成任务及时回收；离线列表等首个音频片段落盘后再显示曲目；离线起播检查复用 Media3 的缓存区间查询。
- **缓存对账**：对账不再用旧快照删掉新曲目，占用统计复用媒体缓存的字节查询，首页快照写入只读取归属字段。
- **歌词**：AMLL 预取与实际起播共享同一次下载（起播时镜像请求 2 次 → 1 次）；歌词发布省去仅供旧诊断的缓存写入；歌词请求只保留实际使用的身份与代次，按音源枚举分派；单曲页合并重复详情请求、歌词独立加载。
- **列表与统计**：列表封面按 URL 去重并限制总并发，切页取消预取时把任务交给仍可见的列表；首页与预热共享同一栏目的在途请求；播放统计取快照不等待磁盘提交，单曲重播重新开始收听计时；搜索历史按受影响分区更新；清掉队列与预取里没有调用方的代码。

验证：离线全量 JVM 3,611 项（3,607 通过、4 跳过、零失败）、Debug Lint 0 错误 90 警告、Release Kotlin 编译与签名构建通过；上一轮隔离 Android 14 模拟器 14 项通过。**真机弱网与频繁切网仍待复测**。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.3-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.3-gpl.apk) · SHA-256 `7febd644f26437ddaec815c486a067f6cc2ba03048771a309c6f48bb1b52d30b`

## v4.1.2-gpl — 均衡器预设文件、音质档位与无缝接续的下一首（2026-11-12）

主线 · Android 10 及以上 · versionCode 227 · 正式版

4.1.1 是同一轮的内部测试包，没有单独发布；这一轮的改动合并记在这里。

- 均衡器预设可以用系统文件选择器导入、导出为 Arris JSON。导入时校验格式版本、十段频率和增益范围，任一频段越界就整份拒绝；同名不同曲线保留两份，互不覆盖。横屏、竖屏和跟唱页共用一份可滚动预设菜单，选中即应用并启用均衡器，详细调节入口仍然保留。
- 音质把「曲库没有这一档」「账号权限不足」和「暂时无法确证」分开显示。网易云读取曲库上限和当前登录的可播档位，QQ 音乐用同一批音频文件的结果；无法确证的档位显示原名，实际码率继续按文件参数标注。
- 前后台交接时核对媒体前台服务。播放或主动缓冲期间移除最近任务仍保留媒体项，从通知栏或蓝牙唤醒沿用 Media3；播放位置与缓冲停止推进时按原曲断点尝试恢复，用户主动暂停和音频焦点被抑制期间不触发自动恢复。
- 开启无缝播放时，当前曲播放期间提前解析下一首链接，并保留一个真正的 Media3 待播项。开头 12 秒按当前加载状态预缓冲，音频读写走现有缓存，当前曲加载优先；长曲临近切换时复核链接有效期，旧队列和旧账号的预取结果不接管新队列。
- 下一首的封面与音频链接并行加载。自然切歌复用已完成或在途的封面任务，位图下采样和通知栏 JPEG 编码放到 IO 线程，切换后只发布当前曲的封面。

包后还有两处源码修复（真实换曲后的重试额度与档位、由后台播放服务保存曲目与断点）已通过 JVM 与 Release 编译，但未进入本包，等真机复测后再发版。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v4.1.2-gpl) · [官网直链](https://arris.de5.net/get/Arris-v4.1.2-gpl.apk) · SHA-256 `4fee33d82fd50daa0c17f2dc25096c0bd5f081b0bc54da836a45868749497f15`

## v4.1.0-gpl — 均衡器面板、波形跟随音量与首次引导（2026-11-10）

主线 · Android 10 及以上 · versionCode 223 · 正式版

- 均衡器改为独立面板，入口在播放器顶栏（窄屏、宽屏、大屏与跟唱页各有入口）。横竖屏播放中都能打开、调节、返回，迷你播放器不再盖住 16 kHz 滑杆；进度区还给音质与时间。播放中开启均衡器当首即生效，不必等下一首。
- 波形跟随媒体音量。同一首歌把系统音量从 15 降到 3，波形与峰值随之收小，降到 0 只留基线；拍手、军鼓这类短促中高频起音单独检测，底鼓的短峰值也保留。
- 界面律动可单独开关（用户 → 外观与动效），控制背景呼吸、封面浮动、歌词与控制条脉冲；冲击波、光晕、粒子仍由动效强度调节。原先用简洁档且未单独设置过律动的用户，升级后保持静态观感。
- 首次启动引导接入账号登录、播放与音质、外观与动效三个入口。可配置后回到引导，也可直接跳过；只在新装首次打开时出现。

## v3.7.37-gpl（LTS）— 均衡器面板与波形跟随音量（2026-11-10）

LTS 正式版 · Android 7.0 及以上 · versionCode 225

- 与 4.1.0 同步的能力回移：均衡器独立面板、波形跟随媒体音量、界面律动开关、首次启动引导。
- LTS 的均衡器入口放在播放器顶栏右侧（LTS 左上角是收起的封面，主线那套封面右移的落点不在这一线）。跟唱页入口在返回键旁。
- 设置新增「均衡器」入口（外观与动效页），八种界面语言同步补齐。

## v3.7.36-gpl（LTS）— 每日推荐歌单与登录、离线修复（2026-11-10）

LTS 正式版 · Android 7.0 及以上 · versionCode 224

- 首页的「每日推荐」可打开完整歌单，选中哪首就从哪首开始播放。详情支持插播、追加和收藏到库，首页保留播放全部。
- QQ 音乐 App 扫码等待由进程持有。同一进程内页面重建后沿用原二维码，后台确认后可保存登录态。
- 首页断网且仅有榜单缓存时，仍能浏览已有榜单。无缓存时显示离线提示和重试入口。

[GitHub Release](https://github.com/yaxiaiyuting/Arris/releases/tag/v3.7.36-gpl) · [官网直链](https://arris.de5.net/get/Arris-v3.7.36-gpl.apk)

## v4.0.19-gpl — 日推歌单和系统声音识曲（2026-11-09）

主线 · Android 10 及以上 · versionCode 222 · 正式版

- 首页点每日推荐主卡可打开完整曲目列表，独立的「播放全部」按钮继续一键开播。列表中点哪首就从哪首开始，也可加到库、插播或追加。
- 听歌识曲可以选择麦克风或系统声音。经 Android 授权后采集约十秒可录制的播放声，由现有网易云识曲服务匹配。系统不允许录制的音源会提示未采到声音。
- 修正识曲误报账号状态变化的问题。录音和匹配使用同一份会话校验，授权期间同账号续期后可以正常继续。

## v4.0.18-gpl — 跟手导航与首页布局（2026-11-09）

主线 · Android 10 及以上 · versionCode 221 · 本地签名验收版

- 滑动主界面时，底栏高亮随页面一起移动。划到一半松手回弹时，高亮也回到原标签。
- 首页把每日推荐做成带封面和播放入口的主卡。单曲用紧凑横滑条目，榜单两条一组，私人 FM 独立展示，推荐歌单保留封面浏览。
- 首页断网且没有缓存时保留 Tux 页头、原因说明和重试按钮。只有榜单缓存时仍可浏览榜单。

## v4.0.17-gpl — 内页哑光层次与统一交互（2026-11-09）

主线 · Android 10 及以上 · versionCode 220 · 本地签名验收版

- 整合 4.0.16 的内页改造：统一炭灰/暖白、细边缘、设置分组列表及分类选择器。首页保留 Tux，减少标题周围的装饰容器。
- 库、搜索、主题模式和主题色来源使用同一套分段控件，恢复完整的选中淡入淡出。
- 主题色改为带名称与选中语义的 48dp 色板按钮；素白、琥珀等配色下的小字和图标保持可读。Android 10/11 的系统取色说明不再过度淡化。
- 搜索输入为尾部按钮留出空间；重试与清除动作补足触控区域。关于页的长地址/许可使用全行，统计时长完整换行。
- 设置与关于页顶部跟随明暗主题，不再在浅色页面叠加黑色遮罩；窄屏大字号下，关于页的单独操作名称使用整行宽度。
- 识曲、一起听、统计页使用统一表面与排版。保留已认可的哑光播放器、切歌与歌词行为。
- 保留 dsh 的 QQ 扫码会话修复：会话由进程持有，避免 Activity 重建直接取消扫码等待。本轮未使用真实账号验证。

## v4.0.15-gpl — 哑光播放器与滑动切换（2026-11-07）

主线 · Android 10 及以上 · versionCode 218

- 播放器采用哑光配色。深色背景接近炭黑，浅色背景偏暖白。播放键改为纯色，封面收紧圆角与阴影。
- 展开时背景、内容和控件依次出现。切歌时保留上一张封面，新图加载成功后再交叉淡入。
- 主界面可左右滑动切换首页、库、搜索、用户和播放统计。底栏与宽屏侧栏同步选中标签。
- 「关于」页新增致谢名单成员 quit。

## v3.7.34-gpl（LTS）— 恢复应用内更新与 Android 7 收藏确认（2026-11-06）

LTS · Android 7.0 及以上 · versionCode 216

- 3.7.32 可识别并下载 3.7.34 的正式包。新版也能识别历史 `-lts-gpl` 资产名。
- 冷启动恢复更新提示时复核通道与构建类型，清除跨线的旧提示并允许重新检查。
- Android 7 的网易云收藏与取消收藏 EAPI 回退直接解密响应字节，保留明文业务码识别。
- 播放中短距离往回拖动进度条时，歌词按跳转后的位置切句。
- 跟唱页可以切换原文与译文的主行，没有该句译文时显示原文。

## v3.7.33-gpl（LTS）— 回移歌词切句同步修复（2026-11-06）

LTS · Android 7.0 及以上 · versionCode 215

- 回移主线 4.0.14 的歌词慢半拍修复。普通歌词和独立跟唱共用行起点与播放时钟。逐字轨的首字早于整行时间戳时，切句和点歌词跳播对齐首字。
- 收到新的播放位置后立即检查已跨过的歌词边界，拖动进度后及时重新定位。译文继续按原行的源时间戳配对。
- Android 7 的跟唱页可从系统设置读取动画开关。
- 已在 Android 7.0（API 24）模拟器上使用签名包覆盖 3.7.32，核对离线播放、普通歌词、点句跳播和独立跟唱。

## v4.0.14-gpl — 修复部分歌曲的歌词切句延迟（2026-11-06）

主线 · Android 10 及以上 · versionCode 214

- 部分逐字歌词的首字早于整行时间戳。切句、逐字高亮和点歌词跳播现在使用校正后的首字起点，原文和译文仍按源时间戳配对。
- 收到新的播放位置后，歌词计时器立即检查已经跨过的边界，再安排下一次唤醒。拖动进度或播放位置跳变后，歌词更快跟上。
- 签名包已在 PLC110 覆盖安装实测。《Dream On》约 1:46 的一次交接比旧版早约 0.6 秒。《Numb》抽查的两处换句差在 50 毫秒以内。

## v4.0.13-gpl — 歌词跨行连续交接（2026-11-05）

主线 · Android 10 及以上 · versionCode 213

- 当前句缩小、淡出时，下一句同步放大并变清晰，列表滚动、亮度和侧边光轨跟随同一段 360 毫秒缓动。
- 连续短句从画面已经到达的位置接续。拖动进度跨越多句时，用淡入淡出衔接新位置。
- 保留卡拉 OK 逐字高亮、双语歌词和三点入唱提示。切换原文或译文主行、调整字号后，按新排版重新定位。
- 景深在字形绘制时完成，减少整行模糊滤镜的开销。签名包已在 PLC110 上覆盖安装并试听。

## v4.0.5-gpl — 播放页、跟唱与背景呼吸

主线 · Android 10 及以上 · versionCode 205

- 更新 Tux 启动图标和播放器按钮，把进度条与传输键放回整页背景。
- 歌词页新增全屏跟唱。按现有时间轴显示逐字高亮或 LRC 整行高亮，预显下一句，有译文时可切换主行。
- 背景呼吸从封面取色。低频改变色光范围，中高频轻推亮度；Android 13 及以上可选流体样式。
- 主线与 LTS 各自独立入口。

## v4.0.4-gpl — 播放与更新稳定性、一起听协议修复（2026-11-05）

主线正式版 · Android 10 及以上 · versionCode 204

- **播放与续播**。保存进度时检查写入代次，快速切歌或拖动后，后台旧快照无法覆盖新进度。网易云同一会话里，只有两个不同曲目明确拒绝同一档音质时，才暂时跳过该档。
- **应用内更新**。取消和重试只影响所属下载，旧任务不能发布 APK。分段严格核对完整长度、区间和强 ETag，不能确认同一文件时改用单流。检查更新逐源校验并在总预算内回退，LTS 和主线安装包分开选取。
- **一起听**。公网房主使用独立凭据；成员无法伪造房主的快照或关闭通知；房主离开后移除房间。P2P 握手、数据和确认报文加入认证。成员跟随按房间和曲目归属，正确跟随暂停与恢复，并在可用时预备房主的下一首。
- **听歌识曲**。退出或取消识曲会取消在途请求；先按 HTTP 状态判定登录或服务端错误，再决定是否读取正文。
- **官网直链与试听**。统一处理范围请求、缓存验证和滚动下载链接。

**一起听兼容性**。公网和 P2P 的新协议需要参与者都更新到 4.0.4，并重新建房或加入。建议使用新复制的房间码。

## v3.7.27-gpl — LTS 续播与更新稳定性（2026-11-05）

- 回移续播快照提交代次、网易云音质拒绝判定、下载任务隔离和分段实体校验、更新源预算与回退、按 LTS 通道选择 APK。Android 7.0 起，versionCode 114。

## v3.7.21-gpl — LTS 与主线同构（2026-11-02）

- **`AppHttp` 统一网络入口**：IPv4 优先 DNS、连接 8s / 读 15s、`retryOnConnectionFailure`、
  进程级共享连接池；LTS 里 10 个文件 12 处 builder 全部改走它，裸 `OkHttpClient.Builder()` 绝迹。
- **封面 / 艺人头像 / 专辑图**：Coil ImageLoader 补 IPv4 优先（LTS 用户同样受 IPv6 不通影响）。
- **彩蛋推荐一首**：自由听众席从本地收藏随机推一首，「就听这首」进播放队列，「换一首」重新抽。
- **分段下载**：4 段并发 + 任一段失败回落单流（服务端 `/get/` 支持 Range）。
- **防回归**：`HttpClientDnsAuditTest` 扫描源码，裸建 OkHttpClient 即失败。


## v3.7.30-gpl（LTS）— 回移竖屏跟唱（2026-11-05）

主线 4.0.8 的跟唱页移植到 LTS，**全屏档**。

回移方式不是 cherry-pick（同一组提交在 LTS 上 18 处冲突），而是按依赖逐个补齐：

- 新增 `KaraokeTimeline`（`KaraokeCue` / 间奏判定）+ 单测
- 新增 `PlayerGlyphs`（24 单位网格描边图标，含 Karaoke 标记）
- 新增 `KaraokeScreen`：文案收敛为本地 `KaraokeCopy`（LTS 不扩 i18n 面）、
  `CompactTransportControls` 改为页内 `KaraokeTransport`（LTS 的 `transportSurface` 是 private）
- `NcrustLyricsPanel` 补 `focusIndex` / `focusedRow`；`LyricLineBody` 提升为 internal
- `PlayerCardState` 补 `showKaraoke`；`LyricsView` 工具条加「跟唱」入口；
  `PlayerCardExpanded` 打开时渲染全屏 `KaraokeScreen` + BackHandler 退出

LTS 只做全屏档；主线竖屏的「嵌入歌词面板」形态需要改播放器纵向分区，不在本次范围。

构建与签名（v2）通过。

## v4.0.12-gpl — 歌词换行过渡合一、下载探测并行（2026-11-05）

- **跨行过渡合成一个连续量** `act = 1 - |index - smoothCurrentIndex|`：缩放 0.82→1、透明度 0.55→1、
  位移 ±4dp、模糊只挂行程中的行（API 31+）。4.0.11 那套「缩放一套 + 颜色瞬切一套」不同步，
  观感就是硬切。
- 索引动画 180ms → **420ms** 强减速；相邻行滚动改为同长分帧推进。
- **下载不再卡 0%**：镜像探测从串行改为**并行 + 单条 2.5s 预算 + 拿到第一条可用源就开跑**。
- 系统关闭动画时只取消位移，缩放/透明度仍跟随播放进度。

3532 项单测 / 0 失败。

## v3.7.32-gpl（LTS）— 歌词跨行改成连续交接（2026-11-05）

把主线 `d4bf83e` 那套结构搬到 LTS（不是调参）：

- 一个 `LyricHandoff = tween(360, CoverFade.easing)` **同帧**推进列表位置与聚焦进度
- `LyricFocusFrame` 的 `source → target` 交叉：密集短句被打断从**当前画面**接续；
  跨段 seek 只点亮起终点，不点亮被跳过的行
- 每句保留自己的排版，放大只发生在绘制层（行高恒定 ⇒ 位置可预测）
- 景深放在**字形绘制**（8 方向低透明重画），不再逐行新建 `RenderEffect`
  ⇒ 切句无滤镜重装、长句首次接入不停顿；minSdk 24 因此也不需要 API 守卫

LTS 适配：跟唱文案走本地 `KaraokeCopy`（不扩 8 语言面）；传输键留在页内。

3420 项单测 / 0 失败 / 4 跳过；签名 v2 通过。

## v3.7.31-gpl（LTS）— 与主线同源同修

歌词过渡合一、横屏竖条、收藏底表判定 + 502 视为成功、关于页发送反馈。
LTS minSdk 24 ⇒ 模糊仅在 API 31+ 生效。3420 项单测 / 0 失败 / 4 跳过。

## v4.0.11-gpl — 歌词交接动画、横屏竖条、反馈通道、收藏不再被反手取消（2026-11-05）

### 歌词

- 跨行"交接"动画：当前句切换时新句从「略模糊、偏下、略小」收到「清晰、就位」，
  320ms 强减速；全程只写 `graphicsLayer`（API 31+ 用 `RenderEffect` 做模糊），零重组；
  系统关动画时跳过。
- 横屏/宽屏歌词面板补当前句左侧竖条（`currentMarker`），短面板里不必靠字号差找当前句。

### 收藏（数据完整性，回移上游 `293430c` + `c84c0fd`）

- `isSongSaved` 改为**红心 id 底表优先**（仅 ncm 源），超出已加载页的收藏不再显示白心。
- `saveSong` / `saveSongs` / `removeSong` 的乐观更新同时维护底表与已加载表。
- xeapi 收藏写入补官方 9.6.13 的五个字段（`rqRefer` / `songRqRefer` / `mode` / `subMode` / `source`）。
- 新增 `isLikeWriteAccepted(200|502)`，**只用于 xeapi 通道**；weapi/eapi 仍严格只认 200。
  把 502 当失败会让「已收藏的歌」掉进老通道，可能被风控 `524 已取消喜欢` 反手撤销。

### 反馈

- 关于页「发送反馈」→ 自有中转 → `gitee.com/yaxiaiyuting/arris-feedback` 仓库 `feedback/*.md`。
- 发送前可见完整诊断信息；只带版本 / 机型 / 系统 / 语言主题 / 音质档 / 登录布尔。
- 失败可一键复制全文手动提交。

### 其他

- 回移上游 `f648d99`：更新说明里的表格与链接正常渲染。

3532 项单测 / 0 失败；签名 v2 通过。

## v4.0.10-gpl — Gitee 进入镜像队列（2026-11-05）

- 整仓已镜像到 **https://gitee.com/yaxiaiyuting/arris**（17 分支 + 148 tag，公开）
  并配好 Gitee 侧 Pull 镜像（GitHub → Gitee，webhook 自动触发），实测连续四次提交全部自动跟上
- 下载源顺序：本站 → **Gitee Release 附件** → ghfast.top → gh-proxy.com → ghproxy.net
- 新增 `SegmentedDownload.probeAll`：分段前逐个探测，**只让支持 206 的源参与轮转**
- 单流回退改为按镜像逐个试
- `tools/gitee` 修掉 body 必填导致的 400/404

### 实测：Gitee 不支持 Range

| 源 | Range | 用途 |
|---|---|---|
| 本站 / ghproxy | 206 | 参与分段轮转 |
| Gitee 附件 | 忽略 Range，回 200 全量 | 只做单流回退 |

匿名下载校验（本机直连）：`HTTP 200`、10,490,856 B / 9.6s ≈ **1.09 MB/s**，
下载包 SHA-256 与本地构建一致。

## v4.0.9-gpl — 多镜像下载（2026-11-05）

国内直链走 Cloudflare 会忽快忽慢，单源单线路无法解决。这版把下载改成多源：

- 新增 `UpdateMirrors`：本站 `/get/` → Gitee（配置 `GITEE_BASE` 后）→ ghproxy 若干
  （ghfast.top / gh-proxy.com / ghproxy.net），顺序即优先级
- `SegmentedDownload` 支持多源：段与源**轮转分配**；某段失败**换下一条源重试这一段**，
  不再整批回落单流
- 保留 I04 校验：每段核对 `Content-Range`（起止 + 总长）
- 失败重试时把已写字节从进度里回退（`segWritten`），进度不虚高

3521 项单测 / 0 失败 / 4 跳过。

## v4.0.8-gpl — 竖屏留白跟唱（2026-11-05）

- **竖屏留白跟唱**：歌词页右上角进入。保留歌名与歌手，当前句大字显示、下一句提前出现；
  有逐字时间戳时随音乐扫亮，只有 LRC 时整行高亮；有译文时可切「原文／译文」主行
- **竖屏歌词与进度条合并**：同一套纵向分区，不再各自占位
- **切歌只挂载一个歌词视口**：去掉 Crossfade 期间的双视口

构建与签名校验通过（`apksigner` v2 scheme），产物见 `dist/v4.0.8-test`。


## v3.7.29-gpl（LTS）

- 回移 `ca22988`：切歌时只挂载一个歌词视口
- **跟唱未回移**：`KaraokeScreen` / `PortraitFocusLyrics` / `KaraokeTimeline` 依赖主线 4.0.7 的
  播放器布局重构，cherry-pick 在 LTS 产生 18 处冲突，需要单独立项

## v4.0.6-gpl — 控制栏展开时的歌词比例（2026-11-05）

真机截图确认：竖屏全屏播放器**控制栏没收起**时，歌词挤在上半屏、下面空出一条；
收起控制栏反而正常。

根因是 4.0.2 给歌词面板加的底部留白（`waveBackdropHeightDp × 0.75` ≈ 90dp ≈ 275px）。
它本意是「歌词别压住底部可视条」，但这段 padding 是从**歌词视口**里扣走的；
而「当前行落在视口 36% 高处」是相对视口的锚点，视口一矮，锚点在屏幕上就整体上移。

现在面板占满可用高度：可视条是背景层，本来就画在面板之下，面板底部自带
`background → Transparent` 渐隐，两者不再互相遮挡。

真机验证：展开态当前行落在视口 36%（此前约 17%），下方不再有空白带；收起态无回归。
JVM 3521 项 / 0 失败 / 4 跳过。**LTS 3.7.28** 同源同修。

## v4.0.3-gpl — 审查清单落地（2026-11-05）

按 `docs/reviews/2026-11-04-confirmed-bugs.md` 逐条修，本版落地 12 条：

- **I01** 私人 FM：模式不再提前改；加载非空且仍属当前请求才一次性提交
  「换队列 + 进 INFINITY + FM 来源」。顺带修掉 4.0.2 的回归 ——
  `replaceQueueAndPlay` 的"退出无限模式"会把刚设好的 INFINITY 顶回去。
- **I03** 分段下载取消：登记并 `cancel()` 在途 Call；临时文件按代次命名；
  代次变了就丢弃产物，**不回落单流、不改名**。
- **I04** 分段校验：逐段核对 `Content-Range`（起止 + 总长）与 ETag。
- **I05** Worker Range：先处理 `If-Range` / `If-None-Match`；`bytes=-N` 按后缀换算；
  `latest.apk` / `lts-latest.apk` 不再 `immutable` 一年。
- **I07** `AppHttp` 登记派生连接池，切网一起驱逐。
- **I08** 音质拒绝记忆按会话代次键控，只计不同曲目。
- **I10** 更新资产：通道/变体过滤下沉到每个资产，再取最高版本。
- **I11/I12** 房间：房主唯一由服务端保证；成员 `snapshot` 拒转；房主离开关闭成员连接。
- **I14** P2P：只有校验通过的 HELLO / HELLO-ACK 才确定对端地址，握手前丢弃 DATA/ACK。
- **I15/I16** 识曲：Call 绑协程 Job；先按非 2xx 分流再解析正文。

未纳入：**I02**（持久化提交代次）、**I09**（更新源预算与单源校验完整改造）、
**I13 / I17 / I18**（一起听跟随的房间代次与暂停语义）。

**LTS 3.7.26** 同源同步了 I01 与 I07。

## v4.0.2-gpl — 退出无限模式 / 上一首可用 / 新队列从 0（2026-11-04）

三个症状同一个根：`replaceQueueAndPlay` 只把 `fmMode` 置 false，`playMode` 仍是 `INFINITY`。

- **退出无限模式**：新增 `lastNonInfinityMode`，换队列时 `applyPlayMode(...)` 恢复
- **上一首恒可用**：UI 不再按模式置灰（`playbackQueue.isNotEmpty()`），
  `playPrevious()` 删掉 INFINITY 早退，按线性队列回退
- **全新队列从 0 播**：新增 `PlaybackStateManager.clearSongPositions()`，
  歌单/专辑「播放全部」不再从上次中段开始
- **致谢重写**：去掉 SaltPlayerSource 等实际没发挥作用的；
  新增 NeriPlayer 音理 (GPL-3.0)、Media3/ExoPlayer、Netease_url (MIT)、Apple Music、Tux
- **LTS 3.7.25 同步**：同源同修 + 致谢同步

## v4.0.1-gpl — 主线瘦身 + 首页两处补修（2026-11-03）

- **APK 16.28 MB → 9.90 MB（−39%）**：去掉 `org.jellyfin.media3:media3-ffmpeg-decoder`
  （4 个 ABI 的 `libffmpegJNI.so`，合计 5.58 MB，占原包 34%）
- 它唯一的作用是给「平台没有 FLAC 解码器」的设备兜底；主线 minSdk 已是 29，
  平台自带 FLAC / Opus / AAC，音源给的也是 flac / mp3 / m4a
- `deviceCanDecodeFlac` 改为只认平台解码器；平台真解不了时仍走既有自动降级
- **LTS 3.7.24 不动**：minSdk 24，24–26 上确实存在缺解码器的 ROM
- **日推刷新键删除**：服务端按天生成，点多少次都是同一份 → 标题右侧写明「每日 6:00 更新」，
  换批交给 `DailyRecommendation`（凌晨沿用前一天）
- **设置 → 关于 → 检查更新**（就放在「自动检查更新」上面，不用再翻）：显式入口（检查中显示「检查中…」并禁用，发现新版本直接进更新页）
- **歌词非当前行模糊**：距离越远越糊（上限 0.9dp）；API < 31 自动 no-op，老机器退回透明度/缩放层次
- **榜单卡用榜一那首歌的封面**：此前只在网络回调里拉，而首屏常命中缓存榜单 ⇒ 永远不补；
  改成 `LaunchedEffect(toplists)`，缓存路径也覆盖

## v4.0.0-gpl — 跨代：均衡器 / 工具链 / 歌词体验（2026-11-02）

跳过 3.9.x。

**均衡器（新）**
- `AudioEffect.Equalizer` 挂 ExoPlayer 的 audio session（`onAudioSessionIdChanged`）；
  **关闭时不创建任何 effect**，默认听感与 3.8.18 一致
- 5 预设（平直/流行/摇滚/人声/低音）+ 10 段可拖推子 + 自绘曲线（直角细线，不引 material Slider）
- 只存每段增益与预设名，不存设备 preset 索引（各厂商频段数不同）
- 入口：设置 → 播放与音质 → 均衡器

**工具链**
- Kotlin 1.9.24 → **2.0.21**（Compose 编译器插件随 Kotlin 发布，`composeOptions` 移除）
- Compose BOM 2024.12.01 → **2025.06.01**；media3 1.6.1 → **1.9.0**（FFmpeg 扩展 1.9.0+1）

**歌词体验**
- **间奏呼吸点**：当前行唱完到下一句之前，三个直角小方块按相位呼吸（只在当前行挂载）
- 动态字号改按**名次分档**（30%/70% 分位），放大前校验不折行，当前行不叠加倍率
- 面板视口高度变化后重新摆放当前行（收起/展开播放栏不再偏离中心）
- **竖屏字号上限**：按「一行至少 9.5 个全角字」反推字号上限（只降不升），
  修掉"横屏正常、竖屏长句撑成 3~4 行"

**修复**
- 收起态悬浮播放键被整行「歌名/歌手」点击区盖住 → `.zIndex(2f)`，并区分"纯点击 vs 拖拽取消"
- 日推删除刷新键，改每日 6:00 自动换批（凌晨沿用前一天）
- 榜单卡改用「榜一那首歌」的专辑图



## v3.8.18-gpl — 音频三段计时 + 补掉最后一个裸客户端（2026-11-02）

- `MediaHttp` 挂 `EventListener`：每条音频请求的**建连 / 响应头 / 结束**耗时进 logcat（tag=MediaHttp），
  下次「前几秒卡住」能直接看出是链路、CDN 还是解码。
- **TTML 歌词客户端**（`AmllTtmlClient`）此前是 `OkHttpClient().newBuilder()` —— 唯一一个绕过
  `AppHttp` 的裸客户端，本机 IPv6 不通时会白等到超时（表现为「歌词一直不出来」）。现已并入 `AppHttp`。
- `HttpClientDnsAuditTest` 扩容：`OkHttpClient()` 与 `.newBuilder()` 也一并禁止（就是从这个缝里漏过去的）。

## v3.7.23-gpl — LTS 对齐（2026-11-02）

- 同上的 TTML 客户端修复与音频三段计时；审计测试同步扩容。
- 与主线保持同构：`AppHttp` 统一网络入口、彩蛋推荐、分段下载。

## v3.8.17-gpl — 音源不可播不再静默（2026-11-02）

- `MusicSourceProvider.resolveUrlOutcome` 在 provider 返回 null 时补一条 W 级日志：
  `resolveUrl returned null source=… id=… level=…（可能是该音源未启用、未登录，或该档位没有可播 URL）`。
  此前这里直接构造 `UNKNOWN` 且不打日志，真机上只剩一行 `no playable url … code=-`，无法定位。
- 记录：本轮 B站/QQ 失效的真实根因是**设备端 `ncrust_settings.xml` 被清空**
  （`bilibili_enabled` 丢失 ⇒ B站按设计默认关闭；QQ 亦受影响），已恢复并验证。

## v3.8.16-gpl — 彩蛋推荐 + 网络客户端统一接管（2026-11-02）

- **彩蛋「推荐一首」**：自由听众席里从**本地收藏**随机挑一首（连续两次不重复），
  可「就听这首」直接进播放队列或「换一首」；收藏为空时如实提示「收藏里还没有歌」。
  播放走 `AboutScreen → VersionEggRow → CelebrationOverlay` 回调 → `PlayerViewModel.playSong`。
- **网络客户端统一入口**：新增 `network/AppHttp`，默认就带 IPv4 优先 DNS、连接 8s / 读 15s、
  `retryOnConnectionFailure`、进程级共享连接池；**15 个文件 18 处** builder 全部改为 `AppHttp.builder()`。
- **补齐漏掉的客户端**：Coil（封面/艺人头像/专辑图）、QqClient×2、QqQrClient、
  MqttWebSocketTransport、NeteaseRecognizeProvider、163cn.tv 短链 HEAD。
- **防回归**：`HttpClientDnsAuditTest` 扫描源码，主源码里出现裸 `OkHttpClient.Builder()` 即失败；
  `AddressPreference.ipv4First` 改为具名类 `IPv4FirstDns` 以便断言。

## v3.8.15-gpl — 应用内多线程下载（2026-11-02）

- **分段并发**：新增 `SegmentedDownload`，探测 `Range`（`bytes=0-0` 拿总长与 ETag）后并发 4 段下载，
  每段用独立 `RandomAccessFile` seek 到自己的区间；收尾校验长度与 ETag（资产被替换则不认）。
- **分流**：服务端不支持 `Range` / 体积 ≤4MB / 存在可续传残包 → 仍走原单流下载器；
  任一段失败或取消 → 全体放弃并回落单流。快是加分项，下载成功是底线。
- **服务端**：`/api/releases` 与 `/api/latest` 的资产地址从 `/dl/` 改为 `/get/`
  （`/dl/` 是 Cloudflare 静态直出，不认 Range；`/get/` 走 Worker，返回 206）。

## v3.8.14-gpl — 一起听不再一同步就暂停（2026-11-02）

- 成员侧漂移容差 800ms → **5s**：窗口内完全不动；5–12s 只对进度不动播放态；≥12s 强制对齐。
- 播放/暂停态需**连续两次快照一致**才跟随（`TRANSPORT_CONFIRMATIONS=2`），房主瞬时缓冲不会把成员一起停掉。
- 新增 `DriftWindowTest` 6 例钉住边界。

## v3.8.13-gpl — 应用内下载首次必失败（2026-11-02）

- `UpdateDownloader` 的 OkHttp 缺 `AddressPreference`：第一次下载把 20s 预算全花在不通的 IPv6 上，
  重试才走 IPv4（用户看到的「失败一次、第二次成功」）。现补 IPv4 优先，连接超时 20s → 10s。
- 新增下载诊断日志：`start` / `response code/len/elapsed` / `failed`。

## v3.7.11-gpl — 正式整合版（2026-10-29）

- 整合既有3.7.11工作区与双语媒体歌词：默认原文上、译文下，可切换主行，缺译文单行回退；单语保留歌名/歌手，双语附加歌曲信息由系统决定如何呈现。
- 修复收藏身份归一、歌单删除/转存失败事务、QQ分页会话归属、网易写操作凭据钉住、队列清空旧提交、最新开播意图和重复队列条目拖拽。
- 搜索失败页不再跳过，业务错误不冒充空结果；补齐歌单列表分页、QQ重登入口、卡片冷启动恢复、封面和背景导入交接、缓存失败提示与分享海报永久保存保护。
- 核心范围343个文件审查收口并删除审阅定时任务。内部versionCode99高于旧3.7.12测试包98，旧包/标签不覆盖。正式验证及已知限制见docs/verification/v3.7.11-formal。

## v3.7.12-gpl — 双语媒体歌词测试版

- 系统播放面板、锁屏媒体通知与 Live Updates 使用同一组同步的原文/译文；默认原文在上、译文在下，可切换主行。
- 没有译文、译文为空或与原文重复时回退原文单行；无歌词时显示歌曲信息。可关闭双语以恢复旧排布。
- 译文迟到、拖动进度、切歌清空与暂停中切换设置均更新对应显示，保留原有通知限流。
- versionCode 98，三源核对最大已有值 97；本地测试包，未创建或上传 Release。

## v3.7.9-gpl（2026-10-27）

第二轮审查修复（H/J/K/E 系列 40+ 条 + 上次续审 R1–R4）。要点：
收藏意图按账号/曲目/序号隔离、专辑写入串行与刷新修订号、歌单写出口统一钉住会话、播放上报钉住快照；
部分同步不再虚报成功、远程读取区分失败与不完整、缓存失败不清索引、统计清空与快照共用提交闸；
暂停 seek 刷新桌面卡片、续播越界撤销、在播身份独立落定、队列拖拽按身份、播放意图代次闸门；
跨源候选证据、QQ 主源补网易侧、B站凭据按域、字幕 100 分钟、AV/AU 身份分区、配对回传 MAC。
已知未修：H13、J15 后半（与官方端口 parity）、H10/H21 上游、J10/H14/E10 残余。详见
`docs/verification/v3.7.9/RELEASE_NOTES.md`。

## v3.7.10-gpl（2026-10-27）

把 v3.7.9 的「已知未修」全部落地：H13 单曲路由带载荷（QQ 详情可播、缺载荷行禁用）、
J15 两处（剪枝按簇号读距离 + `maximize` Int 平方溢出，八色图 8 色全还原）、
H10 `PlaylistDetailResult` 暴露完整性、H21 游标改原始条目数与 `songlist` 存在性、
J10 `qq_songid` 落盘 + 旧散列 id 幂等迁移、H14 收藏/队列/单曲状态的 AV 补位、
E10 队列重排按身份、K05 收藏修订可观察（删除组件局部 tick）。
详见 `docs/verification/v3.7.10/RELEASE_NOTES.md`。

> **日期口径**：该版本 git tag 的创建时间（`git for-each-ref --format='%(creatordate:short)' refs/tags`）。
> `v1.4.0` 起是 fork 的 `-gpl` 版本线；`v1.3.1` 及以前是上游版本（本 fork 基于 `v1.3.1`）。
> `v1.4.1` / `v1.4.2` 是 `v1.4.0` 的补丁；**`v2.7.x` 从未存在**（`v2.6.2` 之后直接是 `v2.8.0`）。
>
> ⚠️ `v1.1.0` / `v1.2.0` / `v1.3.0` 这三个版本号**上游和本 fork 各有一个**：
> 不带后缀的是**上游**版本（保留在这里交代来处），带 `-gpl` 的是本 fork 的。
> 它们的内容完全不同，别把两者当成同一个版本。
>
> ⚠️ 早期若干版本（`v1.0.4` / `v1.1.1` / `v1.4.1` / `v1.4.2`）仓库内没有独立的发布说明，
> 它们的详解是从 **git tag 注释 / `AGENTS.md` / 提交记录** 里重建的，正文里写明了来源与
> 「资料未记录」的部分 —— 不要把重建内容当成当版发布说明来引用。

---

## v0.1.0-beta — 2026-04-26

初始 MVP，核心播放流程跑通

## v1.0.0 — 2026-04-29

首个正式版：多屏幕适配、状态持久化、队列管理

## v1.0.1 ~ v1.0.3 — 2026-05-04

零重组修复、主题色系统、多语言框架、歌单页闪退与 WebView 登录修复

## v1.0.4-gpl — 2026-09-21

仓库内**没有**该版本的 release notes、`docs/verification/v1.0.4/` 目录或 `AGENTS.md` 的 `## v1.0.4 新增` 小节，可用的只有 tag 注释本身。tag 注释写明：这是**第一个 GPLv3 fork 版本**，修补了**音质切换**与**红心歌单分页**两处；许可证从 MIT 改为 GPLv3（原始代码仍为 MIT 且 `LICENSE-MIT` 完整保留，本 fork 的修改与新增部分以 GPLv3 分发、整体以 GPLv3 分发）；基线是上游 `GuitaristRin/Ncrust @ a35a73c`（v1.3.1，versionCode 6）。`docs/verification/v2.2.1/p0-quality-loop/version-bisect.md` 记载它是 fork 首发 tag、versionCode **7**，并指出「无上限降档重试」与「`onUnplayable` 直接跳下一首、无计数器」这两个缺陷自该 tag 起就带着（对应提交 `ed6b92c` / `8806bb6`，两个提交都早于 fork，属上游继承）。`AGENTS.md`（v1.8.1 一节）另记 release 签名证书 SHA-256 `e75af3ff…5511` 自 v1.0.4 起历次发布为同一张。**改前症状、根因、修法细节与任何实测数据均未记录**（资料未记录）。

## v1.1.0 — 2026-05-05

收藏 / 队列 / 音质完善

## v1.1.0-gpl — 2026-09-21

**Android 7.0/7.1 真无损 + 3GB 机型低配优化 + 进度记忆断点续播**，versionCode **8**，基于上游 `GuitaristRin/Ncrust @ a35a73c`（v1.3.1）在 v1.0.4-gpl 之上。

三件事：① **引入 FFmpeg 解码扩展**（`org.jellyfin.media3:media3-ffmpeg-decoder`，GPL-3.0，与本项目 GPLv3 兼容）—— 补上 API 24–26 缺失的 `audio/flac` 解码器，让 Android 7.x 也能真无损（此前是「有进度没声音」）；② **低配优化**：缓冲策略按**物理内存分档**（3 GB 机型峰值缓冲减半）、禁用流内嵌 ID3 元数据解析（省下封面解析内存）、加入音频 offload 能力探测日志（**刻意不启用**）；③ **每首歌的进度记忆与断点续播**，并保证进度与歌词对齐。

## v1.1.1-gpl — 2026-09-21

仓库内没有该版本的发布说明，唯一记录来自 tag 注释「v1.1.1-gpl 热修复：展开态关闭歌词后底部按钮失效」与 `AGENTS.md`「Compose 触摸陷阱」第 3 条。症状：**展开态下关掉歌词后，底部播放控制栏与底部导航栏一起失效**（歌词开着反而正常），且动画进行中判断「点是否落在卡片可见区」会读到旧值。根因是两个独立问题叠加：① 卡片根节点在 `progress > 0.99f` 时吞掉所有事件，唯一的豁免区 `isOverPanel` 却挂在 `isPanelInteractive` 上、进而挂在 `lyricsEnabled` 上 —— 关歌词 ⇒ 豁免区整个消失 ⇒ 全吞；② `graphicsLayer` 的平移不重新触发布局，`onGloballyPositioned` 写下的坐标在动画期间是滞后的。修法：把「豁免区」按语义拆成两个函数，`isOverPanel`（面板语义，只给拖拽检测器用，依赖 `isPanelInteractive` 是对的）与 `isOverCardVisibleArea`（几何语义，只给「展开态吞事件」的消费者用），几何计算改用 `cardRootOrigin.y * (1f - progress.value)` **插值**，不直接读 `cardRootOrigin.y`。`AGENTS.md` 标注该修复落在 v1.1.1 的提交 `709c20b`（`git log --oneline v1.0.4-gpl..v1.1.1-gpl` 里也能看到它与版本号提交 `c8deff9 build: 升级至 v1.1.1-gpl (versionCode 9)`）。除这条以外，该版本的其它内容与任何实测数据**资料未记录**。

## v1.1.4 — 2026-05-17

无缝播放元数据同步、URL 缓存去重、多语言扩充

## v1.2.0 — 2026-07-28

Sokuou 动画系统、ContentCache + Crossfade、专辑收藏、批量入队

## v1.2.0-gpl — 2026-09-21

**取链身份对齐 / 超清母带档位 / 音质角标按文件判定 / 主题色来源三选一 / 榜单入口**，versionCode **10**。

- **A1 取链身份对齐**：修「Hi-Res / 母带被服务端封顶到无损」—— 症结是取链时用的客户端身份与请求的档位不匹配；
- **A2 新增「超清母带」`jymaster` 档位**：音质表从 7 档扩到 **8 档**，并带**旧索引一次性迁移**（否则老用户选的档位会整体错位）；
- **A3 音质角标改按实际文件参数判定**：修掉降级误报与档位越界（这之前角标信的是服务端标签，标签写高时界面会挂着一个用户听不到的档位）；
- **B 内存**：空闲时释放预载封面位图、通知栏封面改用降采样；**B3 自定义背景图**；
- **C/D 主题色来源三选一**（预设 / 跟随封面 / 跟随系统，含颜色处理与 API 31+ 系统取色，并支持配置变化重读 + 手动刷新入口）；
- **E 首页榜单卡片 + 搜索页空态榜单**（复用歌单解析与缓存）。

## v1.2.1 — 2026-07-29

Kanesumi 化收官、冷启动预热、播放器重组归零、R8（25 MB → 4.1 MB）

## v1.2.2 — 2026-08-04

全页面 Kanesumi 统一、底部导航与迷你条衔接、登录统一为浏览器方式

## v1.3.0 — 2026-09-10

平板 / 大屏 Sidebar 与宽屏两栏、唯一封面、弱网缓冲、AudioSink 降档兜底、歌词竞态与定位修复、队列拖拽重排、私人 FM 续播

## v1.3.0-gpl — 2026-09-22

**播放器「死带」修复 + 歌单管理（创建 / 编辑 / 删除 / 增删曲）**，versionCode **11**。

- **折叠态不挂载隐藏子树**：详情页在屏幕下半部有一条**肉眼看不见却照样吃事件**的「死带」（折叠态播放器卡片的 `fillMaxSize` 根 Box 被 `graphicsLayer` 平移到屏幕底部，命中区跟着一起搬走）。修法是折叠态不挂载展开态子树，并给根 Box 加一个 statusBar 高的 top padding 收窄命中区、再用等量 `offset` 把子节点放回原位（**视觉与布局零变化**）。同一批还修了「无播放时不挂载 `PlayerCardOverlay`」，清空队列后不再残留命中层。
- **歌单管理 B2–B5**：创建 / 删除 / 增删曲 / 改名 / 改描述 / 改隐私全部走 `PlaylistEditApi`；入口固定四处（保存当前队列为歌单、收藏页「＋」新建、任意歌曲长按「加入歌单」、歌单详情页顶部 scrim 的「⋮」）。
- 两条踩坑记在 `AGENTS.md` 里：**写操作 `op` 只认 `add`**（任何非 `add` 的值都会被服务端当成删除执行）；**归属判定必须用 `creator.userId == 我 && !subscribed`**（收藏的歌单里 `userId` 是原作者）。

## v1.3.1 — 2026-09-11

车机（Android Auto / AAOS）媒体源与浏览树、浅色模式与主题模式切换、扫码登录重构（平板扫码 + 手机扫码授权平板 + weapi 加密修正）、冷启动与歌词性能优化、播放卡与浅色修复

## v1.4.0-gpl — 2026-09-22

底部控制栏可收起（`Animatable` + `graphicsLayer`，动画帧零重组）、暂停态拖动进度条立即生效、首页「播放全部」先播后补、音乐人推荐卡片（纯本地判定，配置默认全空）

## v1.4.1-gpl — 2026-09-22

`README.md` 脚注把 v1.4.1 记为 v1.4.0 的补丁，主题是「暂停态 seek 歌词即时同步」，未在表内单列。`git log --oneline v1.4.0-gpl..v1.4.2-gpl` 里该版本的提交是 `9a514ca fix(player): 暂停态 seek 后歌词立刻同步（此前要按一下播放/暂停才跟上）` 与 `370885f build: 升级至 v1.4.1-gpl (versionCode 13)`。`AGENTS.md` 的 v1.5.0 一节多处引用它：`LyricsView` 的「**按需唤醒**」循环由 v1.4.1 引入，用于**跨行精确对齐 + 暂停态 seek 立即同步**，并配 **2Hz 采样 + 漂移外推**（该节标题即「与 v1.4.1 的 2Hz 采样 / 漂移外推如何共存」，并注明 v1.5.0 细化唤醒表时「v1.4.1 的漂移对齐逻辑一行未动」）。同一节还以它为回归基准：关掉逐字开关时，行内渲染要退回「与 v1.4.1 **逐字节一致**」的整行 `MetroText`。tag 注释只有一句 `Ncrust v1.4.1-gpl (versionCode 13)`；**帧时间、耗时等实测数据未记录**。

## v1.4.2-gpl — 2026-09-22

`README.md` 脚注把 v1.4.2 记为 v1.4.0 的补丁，主题是「控制栏把手」；`README.md` 功能一节另记「v1.4.2 起常驻把手（上拖收起 / 下拖恢复 / 点按切换）」。`git log --oneline v1.4.0-gpl..v1.4.2-gpl` 里的提交是 `094675e feat(player): 控制栏加常驻拖拽把手（收起后能划回来）`、`b513359 fix(player): 把手恢复手势不再被整卡拖拽抢走 + 恢复阈值放宽到 5%`、`d1a6166 build: 升级至 v1.4.2-gpl (versionCode 14)`。`AGENTS.md` 触摸陷阱第 7 条给出细节：把手视觉是 40×3dp 的小横条，用户反馈「找不到 / 划不动」（S6 上「划下去就划不上来」），修法是把命中区做成「只增不减」—— 外层全宽 × 24dp 拖拽带（宽度故意不缩到 48dp，因为 1440px 宽的 S6 上 48dp 只有 192px）+ 内层显式 48×24dp 点按命中盒（命中区显式化与 `contentDescription` 无障碍语义是 v1.5.0 · C2 才补齐的）。tag 注释只有一句 `Ncrust v1.4.2-gpl (versionCode 14)`；**帧时间等实测数据未记录**。

## v1.5.0-gpl — 2026-09-22

yrc 逐字歌词（`drawWithContent` 双层渲染、零重组）与行级翻译双语、音乐人推荐自动锚点收敛（去重 / 频次排序 / 截断 20）、离线下载调研与架构选型（D1 + D2，实现留后续版本）

## v1.5.1-gpl — 2026-09-22

歌词字号调节（设置页五档 + 界面 A-/A+）、媒体控制中心显示当前歌词行、逐字动画三模式（渐变 / 硬切 / 关闭，修 API 36 无效果）、控制栏把手排除系统手势区

## v1.5.2-gpl — 2026-09-22

逐字渐变重做（`SweepTrack` 连续光标 + 逐帧推进 + 窄离屏软边）、渐变质量三档（自动 / 高级 / 兼容）、待播槽位不变量修「显示下一首、耳朵还是上一首」串台、冷启动不再等网络（最长 30 s → 本地阶段）

## v1.6.0-gpl — 2026-09-22

逐字覆盖率提升（可用歌 37 → 42 / 100，行级挂载 77.9% → 90.0%，`YrcAligner` LCS 对齐）、离线缓存 Phase 1（已播放音频落盘 + 断网回放）、Android 16 实时更新（Live Updates，代码路径就绪；实测机型不允许第三方提升通知，未验证）

## v1.6.1-gpl — 2026-09-23

媒体面板 / 通知栏 / 实时更新三处统一为「第一行当前歌词、第二行歌名 · 艺人」

## v1.7.0-gpl — 2026-09-23

修「收起播放器只能拖下去不能拖上来」（手势吸附阈值 + 甩动判据 + `PlayerDragSnap`）、横屏大屏模式（左大封面 + 右歌词 + 就地音质）、M3 理念美化（层级色槽 / 对比度 / TalkBack 与 48dp 点击目标）

## v1.8.0-gpl — 2026-09-23

应用内自动旋转开关（竖转横自动进大屏）、大屏沉浸式（自动收起状态栏）、竖屏就地音质选择器、大屏音频可视化（`TeeAudioProcessor`，零新增权限）、API 24 状态栏歌词随行刷新

## v1.8.1-gpl — 2026-09-23

大屏可视化提帧（数据 20 → 30 柱/秒、重绘 20 → 60fps、柱高时间常数平滑；PCL110 实测 ~20fps → 61fps / Janky 0.00%）

## v1.9.0-gpl — 2026-09-23

AMLL TTML 逐字歌词源 + TTML → YRC → LRC 三级回退链（自研纯 Kotlin 扫描器，渲染层零改动）；实测 TTML 覆盖率 10.2%，逐字覆盖率 40.8% → 45.9%（+5.1pp）

## v1.9.1-gpl — 2026-09-23

歌词镜像回退修正（非权威镜像 jsdelivr 的 404/403 不再被判成「这首歌没有 TTML」，改为继续试下一面）+ 「歌词源 … picked=」可观测性日志

## v1.9.2-gpl — 2026-09-23

译文 / 音译轨分轨合并：TTML 胜出时不再整轨丢弃 ncm 的翻译与音译（按文本 / 行序对齐、失败逐行丢弃、渲染层零改动）；修掉 `22704409` 丢翻译与 `1959528822` 丢音译；ncm `romalrc` 音译轨接入缓存，并记译文 / 音译来源

## v1.9.3-gpl — 2026-09-24

歌词音译显示（罗马音 / 粤拼，可选开关默认关）：渲染层受控解禁，只加音译行渲染（原文 → 译文 → 音译），`SweepTrack` 核心算法与 v1.9.2 数据层一个字节未改；默认关时渲染路径与 v1.9.2 逐字节一致；S6 实测帧时间无劣化（p50 14.9 vs 15.2 ms），版本号改由 `tools/next-version.sh` 三源交叉校验确定

## v2.0.0-gpl — 2026-09-24

离线缓存 Phase 2（离线曲目管理页：列表 / 单曲删除 / 容量上限 + 占用分项，去掉图片缓存双计；离线优先取链；过期的 TTML 歌词离线兜底）；修三个用户报告的 bug：大屏模式在自动旋转关闭时保持横屏（推翻 v1.8.0「绝不长期锁横屏」契约）、乱序播放不再静默退回顺序播放（`play_mode` 落盘 + 轮末不再重播 + 游标同步 + 相邻不同艺人）、歌词加载期控制栏问题未复现未能定位（如实记录）；新增播放时禁止熄屏；新增实验性动态字号（默认关，`SweepTrack` 零改动）

## v2.0.1-gpl — 2026-09-24

hotfix：大屏模式下逐字歌词在「还没进入第一句」时被拉到最顶端、第一句看不见。根因 = 歌词面板固定 200dp 的顶部留白在大屏右栏（面板实高约 260dp）里占掉 77%，而前奏期间三条自动定位路径全部提前返回；修法 = 顶部留白按视口夹取（`min(200dp, 36% × 视口)`）+「没有当前行」也按第一句定位，滚动定位抽成纯函数 `LyricsPanelScroll` 并加 JVM 单测；`SweepTrack` 核心算法一个字节未改

## v2.0.2-gpl — 2026-09-25

媒体通知专项 hotfix（华为/荣耀）：① 「双通知栏」—— media3 `MediaSessionService` 默认实现会在应用自己那条之外再自动 post 一条媒体通知（id=1001 / channel=`default_channel_id`），两个 id 不同谁也覆盖不了谁；且那条正文取自 media3 会话 metadata，手动起播时是空的、预载时也无歌词。修法 = 覆盖双参 `onUpdateNotification` 且不调 super（media3 官方留的口子）+ 升级时清掉旧版遗留的 id=1001。② 「通知栏歌词只有暂停/播放才刷新」—— 跨行重 post 被 v1.8.0 的 `SDK_INT < P` 闸门关掉，而「API 28+ 系统会自己重建」这个前提不成立（SystemUI 只在通知被 post 那一刻读一次会话 metadata，之后不轮询）；修法 = 删掉版本闸门，判定收敛成纯逻辑 `LyricNotifyGate` + 17 个 JVM 单测，限流从「丢弃」改为「延后重试」。华为 WGR-W09（HarmonyOS 4.2 / API 31）与荣耀 AGT-AN00（MagicOS 9 / API 35）真机验证：通知条数 2 → 1、下拉卡片第一行随歌词实时推进；AOSP API 34/24 模拟器回归通过；`SweepTrack` 零改动

## v2.1.0-gpl — 2026-09-25

ncm + qm 双音源并存，各自独立登录。架构上引入 `MusicSourceProvider` 抽象与 `SourceRouter`（全应用唯一按音源分叉的地方）；qm 的数字 id 用 `1L shl 62` 标志位与 ncm 的 id 空间结构性隔离，因此离线缓存 key / 歌词缓存 key / 续播进度表 / 队列判重这些既有结构一个都没改、也没有任何数据迁移。QQ 取链一次请求批量问所有档位再按优先级挑（服务端不会自动降级），文件名只能用 `file.media_mid`（用错时服务端照样返回 purl，直到 CDN 才 404）；搜索主通道走实测稳定的旧版 GET（新版被按 IP 限流，6 次成功 1 次）。QRC 逐字歌词：实测 QQ 用的不是标准 3DES（密钥扩展 PC-2 有一处 `-27` 偏移，标准 `DESede` 解不出来），移植了该变体并用另一份独立实现的真实样本逐字节比对验证；`qrc=0` 的歌解出来是行级 LRC，已自动回落。双账号：QQ cookie 存独立的 `ncrust_qq_prefs`，登出一家不影响另一家。设置页新增 qm 账号卡，`SongCard` 加音源标识（只有非 ncm 才显示）。合规：档位表不含 VIP 专享的 O801 轨道（有单测钉住）、无任何 DRM 解密/解灰/试听拼接。单测 483 个通过（新增 81，含打真实 QQ 服务端的探针与跨实现黄金样本比对）；权限 11 条与 v2.0.2 逐条一致、签名未变；`SweepTrack` 一个字节未改

## v2.1.1-gpl — 2026-09-25

QQ 扫码登录「网络不稳定」的真根因（v2.1.0 判错了）+ 手机号登录 + 播放页音源角标。根因不是 v2.1.0 判定的「IP 级 WAF 风控」，而是两个代码 bug：① `ptqrtoken` 的 `hash33` 初值抄成了 `g_tk` 的 5381，官方是 0 —— 每一次轮询都被 WAF 判成畸形请求直接 403（同一 `qrsig`/同一 IP/同一 Header 的对照实验 3/3 复现：初值 0 → `200 + ptuiCB('66',…)`，初值 5381 → `403 + 空 body`）；② 扫码状态码 65/67 映射反了（65=过期、67=已扫描），用户一扫界面就报「二维码已过期」并停止轮询。证据是腾讯自己的生产 JS `c_login_2.js` 的 `hash33` 实现与 `ptuiCB` 的 `case` 分支，以及服务端实际接受过的三组 `qrsig → ptqrtoken` 向量（v2.1.0 的注释里写着「没有真实向量可钉」，所以 5381 从来没被验证过 —— 教训：所有变体都失败时先怀疑共同的不变量，不是先怀疑环境）。同时把轮询失败从「一律 null」改成三态：服务端明确回绝（403/空 body）累计 3 次就停止重试并自动切网页登录，只有真网络异常才提示「网络不稳定」——上一版会把恒定的 403 显示成网络问题并重试满 14 分钟。新增手机号验证码登录：微信用户没有 QQ 号、又没法同机扫「网站应用」二维码（微信不认相册里的登录码），而官方那种一键微信登录要求 appid 与签名在腾讯侧配对注册，fork 结构上做不到 —— 手机号是纯 HTTP、单机可完成。实测钉住三个「写错了服务端不报错」的坑：`areaCode` 必须是字符串（传数字 → `10006`）、`comm.tmeLoginMethod=3` 在 `Login` 上硬必需（在 `SendPhoneAuthCode` 上完全不需要）、假验证码返回 `1000` + 完整 35 字段骨架（不能靠「有没有 data」判成功）。播放界面新增音源角标（`歌手 · ncm` / `歌手 · qm`，两个音源都标）。合规：不读短信（验证码手输）、不存手机号、不存密码，权限仍是 11 条、一条未新增；`applicationId`、签名未动；单测 525 个全绿（新增 42）；⚠️ 扫码确认成功那一跳与手机号登录的成功路径均未实测（前者需要真人扫码、后者需要真实短信），详见发布说明的「未验证项」

## v2.1.2-gpl — 2026-09-25

手机号登录的图形验证码（`20276`）走通了；v2.1.1 的 tag 从未发布，内容全在本版。真机反馈「点发送验证码直接回 20276，界面却说这条路走不通」—— 而 `20276` 不是错误，是风控在正常工作：官方客户端遇到它也是弹一个 WebView 让用户滑一下。本版换了个不依赖验证页 DOM 的做法：从 `data.securityURL` 取验证页地址（这个 key 在实测的 `104400` 响应里就在、只是空串，所以字段位置是钉死的）→ 开在 WebView 里让用户过验证 → 把 WebView 的 cookie 读出来回传（`QqClient.musicuLogin(extraCookie=…)`）→ 重发时带上它。第 3/4 步是整个流程的关键：验证是会话级的、结果落在 cookie 上，而 OkHttp 与 WebView 有各自独立的 cookie store —— 少了这两步，用户看到的就是「验证完了还要再验证」（那是我们自己没接上，不是腾讯刁难）。完成检测用「cookie store 里出现了新 cookie」（不猜 DOM），基线的取法有个坑：必须在首次 `onPageFinished` 之后才取，否则验证页一进来写的会话 cookie 会被误判成「验证完成」，拿一份没验证过的 cookie 去重试 → 被再次要求验证的死循环；另加 2 次轮次上限兜底。明确不做：不去伪造/获取设备指纹（QIMEI）降低风控等级 —— 合成的 `qimei36` 很可能就是诱因之一，但「不模拟设备指纹、不绕过风控」是本项目红线。真机已验证：v2.1.0 → v2.1.2 在三台设备上覆盖升级（release 对 release、debug 对 debug，签名一致、权限仍 11 条），冷启动无崩溃；S6 上打开扫码浮层连续 9 次 `ptqrlogin http=200 body=ptuiCB('66',…)`（修复前是连续 403）；播放页音源角标与设置页新入口都在真机 UI 层级里读到。单测 528 全绿。⚠️ 真人扫码那一跳、手机号登录的成功路径与验证码端到端仍未验证（前者需要真人扫码、后者需要真实短信）

## v2.1.3-gpl — 2026-09-25

修用户当场报出的文案 bug：短信验证码登录失败时显示「扫码登录失败」。根因是跨功能文案复用 —— 手机号登录的三个失败分支都抓了扫码那条链路的 `sourceQrFailed`，而短信登录与扫码登录是两条完全不同的链路，那句话在任何情况下都是错的（教训：兜底分支最容易随手抓一个现成的字符串，跨功能文案一律不要复用）。同时 `classifyLogin` 不再是「一律 else」：`20271`/`20261`→验证码错、`20277`/`20278`/`20450`→账号受限、`20279`→设备数超限、`104604`→过于频繁、认不出的码一律中性作答（上一版就是猜错原因才说出「扫码登录失败」这种话）；手机号登录有了自己的 5 条失败文案（8 语言）。真机日志同时证明了图形验证码那条路是通的：`20276`（`c.y.qq.com` 验证页）→ 用户过验证 → `req.code=0`，短信真的发出去了；坏掉的只是「失败之后说什么」。单测 530 全绿。（v2.1.1 / v2.1.2 的 tag 保留为历史检查点，均未发布，内容全在本版。）

## v2.1.4-gpl — 2026-09-25

报障原话是「QQ 超级 VIP 在音质上开不了母带，只能开极高，和免费用户没区别」。逐档位取链实测（PCL110 / 登录态 / 《稻香》周杰伦）：`AI00`（臻品母带）、`RS01`（Hi-Res）、`F000`（FLAC 无损）三档全是 `result=104003`、`purl` 为空，而 `M800`（320k mp3）、`M500`（128k mp3）是 `result=0`、`purl` 有值，服务端 `VipLogin.VipLoginInter / vip_login_base` 的账号权益与之完全吻合（`music_lev_hq=1`、`music_lev_sq=0`、`music_lev_hires=0`、`music_lev_dolby=0`、`identity.vip=1`、`identity.HugeVip=0`、`identity.btn_msg="续费绿钻"`）⇒ **服务端是按账号权益如实下发**，可能性 A（档位映射错）/ B（`ct/cv` 错）/ D（服务端限制第三方客户端）全部被实测否定。真正的缺陷是客户端角标撒谎：`QualityAssessment.assess` 原先取 `maxOf(标签, 实测)`，对「标签写低了」是对的、对「标签写高了」是错的，而降级时服务端回的标签就是请求档位，于是 320k 的 mp3 在界面上写成「超清母带」，用户只能得出「开了母带和免费用户没区别」。修法两条一起做才成立：① 展示档位改成「拿得到实测参数就以实测为准」，不受请求档位封顶；② QQ 侧补 `QqQuality.knownBitrateOf`（vkey 响应没有 `br`，而 `M500`/`M800`/`C400` 由档位定义就确定是 128k/320k mp3 与 96k AAC），没有这一步规则①在 QQ 上不会生效。另补 `comm.authst`（PHASE0 报告要求的字段；本机 A/B 五行结果完全相同，**没能证明这条修复是必需的**，排查时不要当成根因），并把取链做成可观测：`vkey.diag` 逐档位日志、`QqClient` 记录 Cookie 字段名与打码 uin、设置页仅 debug 包的入口、release 也能读的 `quality verdict` `Log.i`（安全红线：日志不得出现 Cookie 值、`purl`、`vkey`）。聚合搜索按会员排序：只有 QQ 会员时 QQ 会员专享 → QQ 其余 → ncm，只有 ncm 会员时 ncm 会员专享 → ncm 其余 → QQ，两家都有则**交错**，都没有 / 未登录时**一个字节都不改**；规则在 `search/SearchRanking.kt`（纯逻辑、泛型 `RankedSong<T>`、13 个单测），`fee` 语义实测为 `0` 免费、`8` 免费播放但高音质需会员、`1` VIP 专享、`4` 数字专辑，另补 `auth/NeteaseVipStore.kt`（此前全仓库没有任何「ncm 会员」概念），判据走 `/api/music-vip-membership/front/vip/info` 的 `redVipLevel > 0`（实测 = 7，同路径走 `/eapi/` 到 `interface.music.163.com` 返回 404，必须用明文 GET）。未验证项：报障账号本身没有实测过（在别人的设备上），`comm.authst` 的效果未被证明，`identity.HugeVip` / `music_lev_*` 仍未接入 UI，ncm 侧未做回归测试。

## v2.1.5-gpl — 2026-09-25

报障是「QQ 播完自动切到 ncm，音频已变但歌词还是 QQ 那首」，根因不是「旧歌词没清」而是**取词问错了平台**：自动接续那条路只更新了 `songId`，「当前歌属于哪个音源」还停在上一首，于是拿上一首 QQ 曲目的 songmid 去问 QQ，拿回来的自然是上一首的词，而且它通过了当时所有防串台闸门（那确实是「当前代」的响应）。结构性修法四条：①「当前播放的是谁」只能有一个写入点 —— v2.1.4 之前是三个并列 `var`（`currentSongSourceKey` / `currentSongSourceId` / `currentSongMediaId`）而只有 `playSong()` 会写，本版收成一个 `currentTrack: TrackKey?`，三个旧名字退化成只读派生值；② 路由依据必须是参数 —— `fetchLyrics(songId)` 按全局字段分支（`if (currentSongSourceKey == "qqmusic")`）改成 `fetchLyrics(track: TrackKey)`，问错平台在物理上不可能；③ `TrackKey` 的相等性只看 `(source, id)`，不含 `sourceId` / `mediaId`（那两个是取链载荷不是身份，算进去会把同一首歌在不同路径上判成「切歌了」）；④ 媒体项 mediaId 必须过 `SourceIds.mediaId(source, id)` —— v1.5.2 的 transition 守卫只比裸 id，所以 QQ 的预载项永远过不了守卫（gapless 静默失效）。真机才暴露两个坑：**去重与世代互相锁死**（`MainActivity` 的切歌回调会再调 `fetchLyricsForSong(当前 id)` 并无条件 `onTrackChanged` 让世代前进、作废在途请求，同时 `fetchLyrics` 的按曲目去重又挡掉重发 ⇒ 两边都不干活；修法是去重判据加上「那次请求仍是当前世代」，且 `fetchLyricsForSong` 对同一首歌不作废在途请求并原样沿用现有身份），以及 `catch (e: Exception)` **吃掉 `CancellationException`**（真机日志实证 `playJob?.cancel()` 后打出 `JobCancellationException` 被报成故障，取消必须原样抛出）。媒体面板（P1）的结论是「能力边界」不是 bug：应用已经**把当前歌词行发布到 `METADATA_KEY_TITLE`**（v1.6.0 的用户约定），华为 SystemUI 的 `MediaDataManager` 确实消费了它（`dumpsys` 里能看到 `song=<歌词行>`），但平台上不存在专门的歌词 metadata key（华为 SystemUI.apk、`MediaMetadataCompat` 1.7.0、media3-common 1.5.0 三处键集扫描均 0 命中，media3 1.5.0 也没有 `setLyrics()`），控制中心卡片肉眼是否显示、是否实时 **adb 无法判定**，本版刻意不动 v2.0.2 刚稳定的通知重 post 路径。dex 指标：release 产物（R8 minify）**单 dex、29,369 个方法、`max registers_size = 248`、0 个方法超 255**；debug 产物 24 dex、**11 个方法超 255**（`registers_size` 最高 500，集中在 i18n 那个约 165 属性的 `Strings` data class 与 `PlayerCard`）；「`registers_size = 500` ⇒ ART 必然验证失败」被实测反驳（那份 debug 构建就在 SM-G9209 / Android 7.0 上跑完了整条跨源切歌验证）⇒ **>255 计数 = 0 是健康信号，不是硬门槛**。未验证项：华为控制中心的屏幕侧结论、真机跨源连切 20 次没跑成（真机完成的是一次完整的 QQ → ncm 自然完播接续，A/B 各一次）、反向（ncm → QQ）真机 A/B 未做、API 24 上 `dumpsys media_session` 里没有 Ncrust 会话、release 包没有在 Android 7.0 / API 24 上装过。

## v2.1.6-gpl — 2026-09-25

Ncrust 同时向系统暴露了**两条 MediaSession**（应用自己建的 `NcrustSession` 与 media3 的 `androidx.media3.session.id.`），两条都 `active=true`、都注册了 media button receiver，于是 ROM 的「当前播放器」在两者之间反复横跳（`I MediaSessionService: Media button session is changed to …`），而官方 ncm 与华为音乐都**只有一条**；这不只是日志难看 ——「谁是当前播放器」正是控制中心媒体卡与蓝牙 AVRCP 要回答的第一个问题。改法三处承重点缺一不可：① 删掉 legacy `MediaSessionCompat` 及其 `setMetadata` / `setPlaybackState` / `isActive` / `release`，只留 media3 那一条；② 通知的 MediaStyle 改指向合并后的会话（`setMediaSession(mediaSession?.sessionCompatToken)`，`getSessionCompatToken()` 是 media3 官方给「应用自己发 MediaStyle 通知」留的口子）；③ 新增 `onPlayerCommandRequest` 拦截上一首 / 下一首 —— 不补的话 media3 默认会把 `COMMAND_SEEK_TO_NEXT_MEDIA_ITEM` 当成 `player.seekToNextMediaItem()`，而 ExoPlayer 的播放列表按 v1.5.2 的待播槽位不变量只有「当前项 + 至多一首预载项」，会把「下一首」退化成「跳到预载那首」并造成串台（判定抽成纯逻辑 `MediaSessionMerge.route()`，9 条 JVM 单测，含「少接一条命令」与「上一下一写反」两种静默错误）。会话 metadata 改从当前 `MediaItem` 写（media3 没有「直接给会话 setMetadata」的公开 API，只能 `player.replaceMediaItem(当前项, 只换 metadata)`），并用真机验证了「替换当前项只换 metadata、不会重新缓冲」这个承重假设：连续跨多个歌词行 position 单调推进 `221609 → 227707`、全程 `state=3`、**没有一次 BUFFERING**。回归表（WGR-W09 / HarmonyOS 4.2 / API 31 与 SM-G9209 / Android 7.0 / API 24，基线/改动后共用同一份脚本与同一批场景）：本包 MediaSession 条数 **2 → 1**，通知随歌词刷新、蓝牙/耳机按键（下一首 晴天 → 屋顶 变成 屋顶 → 晴天）、上一首、播放/暂停立即刷新、息屏控制、非华为媒体面板链均无回归，并**顺手修掉一个既有 bug**（暂停时 speed 从谎报 `state=2, speed=1.0` 变成 `state=2, speed=0.0`）。构建与装机：`./gradlew testDebugUnitTest` **596 通过 / 0 失败**（含新增 `MediaSessionMergeTest` 9 条），`lint` **0 error**，`assembleDebug` / `assembleRelease` 成功，三台真机 `install -r` 覆盖安装数据与登录态未丢，签名证书 SHA-256 与 v2.1.5 相同（`e75af3ff…5511`）。**华为控制中心媒体卡本版没有修好，而且它本来就不该由这一版修好**：根因是 ROM 侧一份包名白名单（`/system/emui/base/thirdappfilter/third_app_filter.xml`，`<feature name="mediaplaybackcontroller">` → `<function name="mediasession">` 共 **51** 条 `<enable>`，`com.takahashirinta.ncrust` 不在内），用名单里用户自装的抖音做 A/B 证死了「唯一判据就是包名」（同时排除签名、清单声明、session 条数与 metadata），合并会话对卡片**无效**（同脚本 A/B 前后都是 `music_item content-desc="未在播放"`），改包名冒充名单内应用被明确拒绝（会顶掉真正的 ncm 且违反项目铁律）。未验证项：车机（Android Auto / Automotive）未真机验证、小米/vivo 控制中心与 Pixel/AOSP 媒体面板未验证、蓝牙 AVRCP 是代理观测（`input keyevent`）不是真蓝牙链路、耳机按键只验证了单击、锁屏歌词未做肉眼端到端确认、OPPO PLC110 未取到有效回归整表（只验证了安装与启动正常）。

## v2.2.0-gpl — 2026-09-25

qm 歌单与用户信息同步（只读）。 探针四轮真机实测、148 次请求、写接口零调用。三条硬结论：① 同一份数据两套命名 —— `GetPlaylistByUin` 是 camelCase（`dirId`/`dirName`/`songNum`/`tid`），`CgiGetDiss` 的 `dirinfo` 是下划线（`dirid`/`songnum`/`encrypt_uin`），照抄参考实现的字段别名在真实响应上全部拿到 null；② 歌曲身份有两个 mid —— `songlist[].mid`（vkey 的 `songmid`）与 `file.media_mid`（vkey 的 `filename`）实测 10 首里 6 首不同；③ `GetPlaylistByUin` 不是登录接口（票据改坏、甚至不带 cookie 都照样返回 `code=0` + 数据），判登录态只能用 `GetLoginUserInfo`（无 cookie ⇒ `code=1000`）。歌单缓存 key = `source + ownerId + playlistId`，带 schema 迁移（缺 `ownerId` 的老条目丢弃而不是补默认账号 —— 那会让 A 的歌单在 B 下显示）；加载竞态用 `generation + ownerId + key` 三重判据。真机上暴露并修掉三个 release-only 问题：R8 丢掉 `playlist.` 的泛型签名 ⇒ Gson 把 `List<PlaylistDto>` 当裸 `List` ⇒ 元素变 `LinkedTreeMap` ⇒ 点进歌单页必崩（debug 完全正常；修法 = 内层数组存字符串 + 编译期捕获的 `TypeToken` + `-keep`）；「登录过期」永远不会出现（只有 `GetLoginUserInfo` 能判失效，而原实现只映射 `fetchOwnedPlaylists` 的 `1000`，那条分支永远走不到）；QQ 入口被 ncm 的加载状态绑架。「最近播放」15 个候选接口全部不存在、「我喜欢」= 固定 `dirId=201`、`202/203` 语义未确认 ⇒ 都不实现

## v2.2.1-gpl — 2026-09-25

P0 级联故障：QQ 循环切音质 / 自动切歌 / 音频焦点被抢 —— 本项目最重要的一次事故复盘。 根因一句话：可视化把 AudioSink 打挂了。可视化 tee `WaveformAudioBufferSink(…, 1, …)` 把输出声明成单声道 → QQ「臻品音质」档（统一档位表的 `dolby`）回的是 6 声道 FLAC（`Q001…flac`）→ media3 的 `ChannelMixingMatrix` 只实现 `N→N / 1→2 / 2→1`，6→1 抛 `UnsupportedOperationException` → AudioSink 进入不可恢复状态（`Disable failed` / `Reset failed`）→ 同一 player 实例之后每一档都失败（连立体声 Hi-Res 与 128k mp3 都报同一个错）→ 无上限降档走完 8 档（每次 `play()` = 一次 `requestAudioFocus`）→ 跳歌 → 下一首继续。真机 35 秒内实测 18 次播放错误、16 次降档、1 次跳歌、72 次 6→1 异常。修法三道闸（纯逻辑 `PlaybackGuard` + 单测，铁律：失败处理必须有界）：单曲自动重试 ≤ 3 次、连续自动跳歌 ≤ 5 次、两次自动重取间隔 ≥ 10 s；音质切换失败 ≠ 播放失败（`maySkipOnUrlFailure`，音质来源取不到链只能回退最后成功档位或暂停 + 错误态，永远不跳歌）；「确实播出声了」是唯一的成功判据（进度前进 ≥ 3 s，写成「起播成功」会让「起播即失败」的曲目把计数冲掉、熔断永远不生效）；应用侧不得再插第二个 `requestAudioFocus`（那本身就是焦点争抢），失败即 `player.stop()`（media3 唯一会 reset AudioSink + `abandonAudioFocus` 的入口），10 s 内不重复自动重取

## v2.3.0-gpl — 2026-09-25

库界面重构 / 本地歌单 / 音源与版权标注 / 横屏歌词自动居中。 库页分类顺序改「单曲 / 歌单 / 专辑」，歌单 tab 按源分三段（本地 / ncm / QQ）互不合并、QQ 歌单直接平铺，一个音源转圈或报错不再挡住另一个；本地歌单（`ncrust_local_playlists`，单表 ≤ 2000 条 / ≤ 100 张）遵守「只加不减 + tombstone」—— 手动删掉的歌同步时不会复活、远程新增追加到末尾、手动重新加回会清除「删过」的记录，`tombstone` 必须留在列表里（谁顺手加一句 `filterNot`，删掉的歌下次同步就复活），缺 `tombstoned` 的老条目补 false（补 true 会让用户从没删过的歌全被当成「已删」）。搜索 / 艺人 / 单曲每行都标音源，版权角标「能确证的才标」：`privilege.pl > 0` ⇒ 可播放（30/30，假阳性 0）、`st == 0 && pl == 0 && fee ∈ {1,4}` ⇒ 需会员、`st == -200` 或 `noCopyrightRcmd` ⇒ 无版权（覆盖率仅 0.3%），`st == -1` 绝不可当判据（30 首里 15 可播 / 15 不可播）；QQ 侧一个可用字段都没有（`action.switch` bit0 在 130/130 上恒为 1，零区分度）⇒ 不标任何版权与版本标签。横屏歌词「5 s 无触碰回正」的根因是超时分支只有状态重置、没有滚动调用，而唯一的跟随路径只在换行时跑 ⇒ 暂停 / 间奏 / 长句时永久停在用户放手的位置（真机静置 8.57 s 与 20.61 s 两张截图 md5 相同）；修法把「计时」与「回正」绑在同一次用户交互上（世代号 + `pointerDown` 检查、有界，世代号回绕到 1 而不是 0），横屏目标从 0.36 改成 0.5（横屏 3 行视口下 36% 视觉偏上；竖屏一个像素未动）。真机上还抓到 R8 把本地歌单落盘字段名混淆成单字母（`{"a":"netease","b":"…"}`）—— 同一 APK 内自洽所以不崩，但下一次构建映射一变用户数据就静默消失

## v2.4.0-gpl — 2026-09-25

艺人 / 专辑 / 单曲双源聚合 + 版权可用性优先。 三个页面都能同时展示两个音源并逐行标来源，可切「双源 / 只看 ncm / 只看 QQ」；合并后的那一行归属可播放的那一源，平级时才保持主源。跨源身份匹配有置信度分级（`MatchConfidence` 的 `EXACT/HIGH/MEDIUM/LOW/NONE`，`mergeable` 取 ≥ MEDIUM，是全应用唯一的合并阈值，阈值不许在调用方重写）；判据必须是结构性的（专辑列表重合 / 曲目名集合重合 / 时长容差 2000 ms），名字只能用来召回 —— 探针实测「归一化名称完全相等」会把 `邓紫棋` 锚到 ncm 的仿冒号（62017015，1 张专辑），而真身 `G.E.M.邓紫棋`（专辑重合 54 张）明明是 `EXACT`（名字对了不等于身份对了）。匹配不准时宁可分开展示：低于阈值的行两侧各出现一次（既不能合并、也不能消失）。可用性不落盘（与账号和时刻绑定，落盘必然出现「上周探测过能播、今天点下去 404」），只有匹配结果进 `ncrust_match_cache`（≤ 400 条 / TTL 7 天，带 `SCHEMA_VERSION` + `ALGORITHM_VERSION` 双版本号 —— 算法一变旧结论整体作废，低于 `MEDIUM` 的结果不允许编码）；艺人页不逐张专辑探测版权（44 张 × 2 源 = 88 次请求），改为探测该艺人的曲目列表（≤ 60 首，1~3 次请求），按艺人级可播放比例决定专辑行的默认源；`UNKNOWN` 排在 `MEMBER_ONLY` / `NO_COPYRIGHT` 之前（「不知道」不等于「不能播」）

## v2.5.0-gpl — 2026-09-25

UI 视觉规范（`AppShapes` / `AppMotion`）/ 专辑封面边框 / 添加到下一首播放。 `ui/theme/AppShapes.kt` 是圆角 token 的唯一落点（4 / 8 / 12 / 16 / 28 / full 50%，`AppShapesSingleSourceTest` 断言圆角构造器只能出现在这个文件里），`ui/theme/AppMotion.kt` 是动效 token 的唯一落点（官方 M3 Expressive 六个弹簧 + 本项目既有 tween 词汇；`AppMotionSpecTest` 逐值 + 断言 `playerExpand`/`playerCollapse` 的 `dampingRatio >= 1.0` + `spring(` 只能来自这里 —— 播放器卡片的 `progress` 同时是命中测试开关，会过冲的弹簧会让子树挂载抖动）；封面边框按渲染边长分两档：≥ 160dp 用 16dp 圆角、< 160dp 用 8dp（16dp 放在 56dp 缩略图上会吃掉边长的一半），都带 1dp `outlineVariant` 描边，通知栏封面不动；取色改用纯 Kotlin 的 HCT 多角色调色板（不 import `android.`，可在 JVM 单测里真跑）、`extract` 永不抛异常、失败静默回落预设主题。「添加到下一首播放」的四条队列边界（纯逻辑 `QueueInsert` + 单测）：队列为空 ⇒ 必须真的起播（旧实现只改队列不起播 = 用户点了没反应）；当前歌是最后一首 ⇒ `coerceIn` 到队尾、不写模式特例；随机模式 ⇒ 必须同时修正编排序列，保证不了合法排列就重洗一轮（宁可随机性变一次，也绝不给出一个错的播放顺序）；同一首已在下一首 ⇒ 去重且幂等；除 `SINGLE` 外都必须重同步待播槽位（不重同步会出现「队列显示 C、耳朵里是 B」，即 v1.5.2 串台的形状；而 `SINGLE` 重同步会静默把单曲循环变成顺序播放）。本版还修正了任务书三处前提（SPlayer-Next 是 Electron + Vue 3 + Rust 桌面端、「M3 Expressive 四档」实为三种速度 × 两种类型的六个弹簧、`player.addMediaItem` 会破坏 v1.5.2 待播槽位不变量）

## v2.5.1-gpl — 2026-09-25

页面切换动效用户可配（默认启用）。 v2.5.0 把四个页面转场一刀切关掉，理由是「低端机上转场是主要掉帧源」—— 理由成立、处置不成立：那等于用产品决策替代了用户决策（高端机用户白丢一个体验，低端机用户也没得选）。本版改为「默认开 + 可持久化开关」：唯一读写入口 `ui/theme/PageTransitionSetting.kt`（键名 / 默认值 / 缺键迁移 / 脏键回落 / 关闭 = 0 ms），10 例单测钉住键名契约、迁移与「关掉必须逐字节回到没有这个动效」；转场关闭时用 `EnterTransition.None` 而不是 `tween(0)`（后者仍会挂一个 Transition 对象并逐帧回调）。动效参数一轮都没调：改成纯不透明位移（去 alpha 混合）后「仅返回」的 90 分位中位 34 ms → 40 ms 更差，于是回退 —— 瓶颈不在混合而在整页绘制。顺带修好歌曲菜单在 S6 上最后几行够不着（`SongMenuSheetLayout` 最大高度纯逻辑 + 8 例单测）。新纪律：debug 包的性能数据不得作为性能基线，对外声称的性能结论必须标注 `versionCode` 与 `buildType` 且必须是 release（本版数据来自 release 包 + `dumpsys gfxinfo` framestats）。⚠️ 灰度封面 / 三模式的真机验证本轮未做（用户中途指示停止设备测试），如实写进 `EVIDENCE.md`，不用单测冒充真机证据

## v2.5.2-gpl — 2026-09-25

歌词「整条居中」的几何修正（用户紧急反馈）。 根因：`LyricsPanelScroll.leadOffsetPx` 从 v1.5.0 起把条目顶边放在目标高度上，而一个 `LazyColumn` 条目是「原句 + 译文 + 音译（含折行）」的整块 —— 行数越多整块越往下坠。真机实测（S6 / 大屏模式 / 带翻译的歌）：条目中心落在面板 67.6% 处，而顶边在 54.3%（所以肉眼看「第一行确实居中了」，这正是用户描述的形状）。修法 = 按整条的中点定位，并保留「先用旧行为摆一次 → 量高度 → 同一帧纠正」的兜底路径；高度未知时 `blockOffsetPx` 直接回落 `leadOffsetPx`，旧行为逐字节不变；高条目宁可不完美居中也不进渐隐带（当前行发灰比差几十像素严重得多）。另一条通用纪律当场落地：上下渐隐带高度 `min(100dp, 30% 视口)` 从 v1.7.0 起内联、一直只有一个消费者，本版面板自己也要用它 ⇒ 立刻抽成 `LyricsPanelScroll.fadeHeightPx` 并加「逐值与旧公式一致」的回归单测（搬家 ≠ 改行为）。`LyricsPanelScrollTest` 31 例（+14）；竖屏比例 0.36 一个数没改（本版改的是「居中对象」，不是「目标比例」）

## v2.5.3-gpl — 2026-09-26

`Strings` 拆分 + 队列去重改用 `TrackKey`。 上帝类 `Strings` 的主构造参数从 v2.3.0 起一直是 245（`1 + 245 + 8 mask + 1 marker = 255` 用满，余量 0，每加一条文案都要先搬家一次 —— 那不是「快满了」，是「一直在满」），本版一次拆够：245 → 128，拆出 `SettingsStrings` / `AboutStrings` / `PlayerUiStrings`（64 / 25 / 31）与 120 条转发属性，并给这类上帝类定下预算 150 与逐组监控（`StringsConstructorBudgetTest` 逐个 `Class.forName` 加载并断言参数数 —— 超限的表现是类加载期 `ClassFormatError`，编译全绿、真机启动即崩，不能把「能不能发现」交给运气）。队列身份从裸 `song.id` 换成 `TrackKey`（`source` 参与相等性），身份运算（判重 / 重定位 / 批量剔除 / 重建）从 14 处内联表达式收敛到 `player/QueueKeys.kt`；统一走 `TrackKey.ofSong`（`source` 为空时按 bit62 推断，认得出 QQ —— 只存 id 的持久化路径会把 QQ 曲目恢复成 `source = null`）；`QueueInsert.plan` 的入参强类型化到编译期能挡（有反射断言钉住签名）；边界判据写死「同源同 id 去重、跨源同 id 不去重、重复调用幂等」。换的理由不是发现了 bug —— 探针实测跨源裸 id 撞号的实际发生率是 0（`1L shl 62` 与 ncm 1e6~3e9 的区间在 64 位整数上不可能相交），换是因为那个 0 依赖一条纪律（「每个 id 生产者都记得走 `qqId`」），而纪律破过一次；换完之后判据由类型承载。不写队列迁移（快照落的是全量 `SongItem`，没有旧 key 形状），改为写「无需迁移」的证明性单测。另如实记录：release APK 不可逐字节复现，差异只在 VCS 戳，内容条目 CRC 全同

## v2.5.4-gpl — 2026-09-26

转发属性量化 / 搜索历史音源修复 / QQ 兜底统计 / 平板横屏波浪条 / 竖屏托盘。 给 120 条转发属性的开销建立基线：release 里 0 条留方法体，上界是每次 2 条 `iget`（本版只声称「建立基线」，不声称因果）。搜索历史音源修复：真机 `search_history.xml` 落的是 `{"a":4611686018530183086,"b":"残酷な天使のテーゼ",…}`（与 `mapping/release/mapping.txt` 的 `id→a, title→b, …` 逐字对得上），修法是「写路径只经 DTO + 每个字段显式 `@SerializedName("稳定名字")`」+ 读路径认三种形状（稳定名 / 已知单字母按字母逐个查、绝不按位置 / 未知 key 按声明顺序兜底）+ 坏数据逐条丢弃（旧写法 `catch { mutableListOf() }` 是「一个字节坏了，用户整份搜索历史消失」）；音源只能靠 bit62 推断（id 区间启发式必须放弃 —— QQ 裸 songid 与 ncm 同为 9~10 位十进制、区间重叠；散列兜底造出来的合成 id 不可逆，任何启发式都不许补），补不回 `songmid` 的老条目显式降级（独立去重键、点击不静默入队、明说「已为你重新搜索」—— 悄悄跳歌是最差的降级）。QQ 兜底统计：判据是纯函数 `SourceIds.isSynthesizedQqId`（不存 `lastXxx` 旁路字段 —— 那是 last-write-wins，跨源切歌必错）、`AtomicLong` 自增、埋点不做 IO、单独一个 `ncrust_qq_probe` prefs、新增代码里零网络类型。平板横屏波浪条的 bug 形状是「某一格没有挂载」：判据抽成纯函数 `PlayerLayout.visualizerSlot` + KDoc 里的六格 A/B 表 + 11 例单测，区分「平板」与「横过来的手机」只能用 `smallestScreenWidthDp`（`screenWidthDp >= 600` 在手机横屏与平板横竖都成立），可视化收敛成 `AudioVisualizerSlot` 一个挂载点。竖屏托盘改成「第一行实时歌词 / 第二行 歌名 · 作者 · 音源」（`TrayLayout` / `TrayLyric` 纯逻辑 + 含节流比 10:1 的 11 例单测）

## v2.5.5-gpl — 2026-09-26

R8 字段名系统性修复 / 跨源上报闸门 / 托盘上一首与三层布局 / 搜索加载态。 「持久化结构字段名被 R8 混淆成单字母」一次性找到 7 个实例并升级成独立铁律 + 机器守卫（`PersistenceFieldNameContractTest` = DTO 注册表 + `@SerializedName` 契约 + 全仓源码扫描 + 反证用例）：`local.`（本地歌单静默消失）、`playlist.`（泛型签名丢失 ⇒ release 崩溃）、`crosssource.`（匹配缓存静默失效）、`library.SearchHistoryCodec$EntryDto`、`cache.OfflineTrack`（真机形状 `{"a","b","e","f","g","i"}` —— `h` 值为 null 被 Gson 省掉，按位置解必然错位）、`player.PlaybackStateManager$PositionEntry`（续播「位置↔时间戳对调」）、`library.AlbumInfo`（`albumId` 读成 0 ⇒ `LazyColumn` 重复 key 抛异常）；共同形状是「同一 APK 内读写自洽 ⇒ 不崩，只在下一次混淆映射变化时静默丢数据」，「靠 code review 发现」是无效的（第 6、7 个就藏在最显眼的地方）；不许用「加一条 `-keep class …`」当首选手段 —— 那会改掉全局混淆映射，把一个类的静默丢失换成另一个类的。跨源上报闸门：真机复现 QQ 合成 id 被 POST 给 ncm webLog，根因是结构性的（`SourceIds.qqId` 用 `1L shl 62` 造正数，旧卫语句里的 `songId > 0` 在数学上不可能拦住它），闸门挂在唯一的网络出口 `PlayReporter.reportPlay` 最外层（cookie 判断之前 return、不起线程）、两个方向都定义且有双向对称单测，拦截计数单开 `ncrust_report_gate`。托盘上一首：探针推翻了「v2.5.4 把它删了」的前提（`git log -S "SkipPrevious"` 零命中 —— 它从来没有存在过），按「补一个从未实现的核心功能」做：控制按钮清单与顺序是具名常量 `TrayLayout.controls` + 逐个存在性与顺序断言 + 图标 `contentDescription`（旧代码两个按钮都传 `null`，对 TalkBack 用户等于不存在）；托盘 56 → 80dp、封面固定 56dp、三层文本。搜索加载态用 `SourceCounts` 区分 `PENDING` 与 `DONE + 0`，QQ 超时后不自动重试（会在用户已经往下翻的时候突然往列表里插结果），改成可点的手动重试；平板 ⤢ 入口的挂载判据收进 `PlayerLayout.bigScreenEntrySlot`

## v2.5.6-gpl — 2026-09-26

baseline profile 生成管线 / 搜索首帧解阻塞 / 平板控制条命中区 / 离线索引收尾。 探针推翻任务书前提：`androidx.profileinstaller` 早在 v1.2.1（`f9d45f4`）就在（API 24 真机 `RESULT_INSTALL_SUCCESS`、`DROP_SHADER_CACHE` 返回 `result=14`），真正缺的是内容与管线 —— `baseline-prof.txt` 是 91 行手写的 class-only 清单（class-only 只让 ART 提前加载/校验类，拿不到 AOT 的主要收益；而手写清单不会随代码演进更新，profile 过期在构建日志里完全安静）。本版补采样器（7 条旅程：冷启动到首页 / 进入搜索 / 进入库 / 进入播放器 / 播放开始 / 切歌 / 列表滚动，逐条 `OK` / `SKIP(原因)` 打进 logcat）+ 一条命令重生成的脚本（一条都没 OK 时拒绝覆盖，有界失败）+ CI 只能是自托管 runner + `workflow_dispatch`（写成 push 即跑会让「profile 已随代码更新」变成假绿）+ 采样必须在 release 包上做。搜索首帧：探针给旧埋点判了死刑（全仓 `EventListener`/TTFB 0 命中，搜索链路上只有「请求前 / 全部结束后」两个时间戳，只能回答「一共多久」、回答不了「花在哪」），补 `HttpTimingListener`（真 TTFB）与 `SearchLatencyTrace`（`ttfr` = dispatch → 第一次上屏，release 里也无条件打）；真机抓到 `elapsed=30006ms netease=0 qq=30` —— 首帧被 ncm硬阻塞 30 s，本版解掉它（而「状态写入 → QQ 计数上屏」的渲染段 P50 只有 41.5 ms（占总量 1.4%），在那个量级上做占位屏是拿真复杂度换噪声）。平板控制条命中区：EMUI 完全采纳旋转请求（受控 A/B，`wm get-ignore-orientation-request=false`），真因是竖屏下控制条三组重叠 65 dp（352 dp 容器里左组 8~168、传输组 103~247），而 Compose 里后声明的赢命中测试 ⇒ 点 ⤢ 实际触发的是「播放/暂停」（图标画得好好的，只是点不到）；修法是顺序 `Row`（结构上不可能重叠）+ 宽度预算 + uiautomator 断言 bounds 不相交。离线索引：对账判据只能是「缓存里有没有」，不是「urls 里有没有」；PLC110 上那条注入记录无音频、无 URL ⇒ 功能上惰性，归为设备状态收尾（v2.5.5 那条「走清空离线缓存即可」的建议会删掉用户真实的 2.3 GB / 50 首离线数据，本版在文档里改正）。新铁律：无数据不声称优化；「计数为 0」的结论必须同时留 stderr 与退出码（v2.5.5 的「仓库根本没有依赖 profileinstaller」正是被一条失败的命令伪装成的阴性结果）

## v2.6.0-gpl — 2026-09-26

QQ 入库丢失 / 歌手「全部播放」/ 布局切换 / 歌单折叠。 「加入库」以前写的是ncm 红心歌单的镜像，而 `refreshFromCloud` 用云端 `likedIds` 顺序重建整张表 ⇒ 「用户手动加的」与「云端删掉的」在同步时完全同形（都是「id 不在 `likedIds` 里」），而 QQ 曲目 id 由 `SourceIds.qqId` 合成（bit62 恒置位）100% 命中这条路径 ⇒ 表现为「入库 → 短暂可见 → 刷新消失」。修法是把 `local/`（用户自建歌单）从 v2.3.0 起就存在的「只加不减 + tombstone」纪律补到漏掉的收藏库上：内存真源换成带 `origin`/`tombstoned` 的 `SavedSongEntry`（不再维护第二份平行的 `List<SongItem>` 视图 —— 两份视图必然漂移，而这里漂移的后果是用户的收藏被静默删掉）、七条同步规则（云端只负责追加，删除只能由用户动作产生）、用户明确动作走 `flushNow` 跳过 300 ms 去抖（加完歌立刻从最近任务划掉是真实场景）、`null`（没加载过）与空表分开判断（旧写法会让任何一次没加载过收藏单曲的 flush 把整张表写成 `[]`）、`saveSong`/`removeSong` 返回真实结果（旧代码两个函数都返回 `Unit`，8 个调用点全部无条件弹「已加入库」—— UI 说的成败与真实成败完全脱钩）；跨源 id 不许发给非本源服务（写操作闸门与 `ReportGate` 共用同一个谓词 `SourceIds.isQqId`，并有一条「两条链路逐值一致」的对称单测）。歌手页「全部播放」复用 v2.4.0 的匹配判据（`mergeable` ≥ MEDIUM，不许另写「歌名 + 歌手字符串相等就合并」的捷径）并补上一条正交轴（同源同号用 `TrackKey`）；「误杀比漏合并严重一个数量级」写进规则（漏合并只是多听一遍，误杀是用户想听的那一首消失了且他不知道为什么；实测「艺人一致但时长差 > 30 s」的 15 条全部是同名不同版本 ⇒ 那一档必须是 `LOW`），21 例单测里「不许合并」的用例数多于「必须合并」的。布局切换只换 `columns`（`GridCells.Adaptive(160.dp)` ↔ `GridCells.Fixed(1)`）—— 换容器会丢滚动位置并真的重发一次网络请求；偏好存 Int 索引并过白名单（真机上类型错配是 `ClassCastException` 崩溃，而它只是一个显示偏好）；默认取 `CARD`（本页是三个按源分区，不存在零行为变化的默认值）。歌单折叠是区块级、状态归 prefs（只放 `remember` 会在 `AnimatedContent` 切走再切回时静默展开），唯一状态迁移 API + 反射单测钉住「白名单外的公开方法出现即失败」

## v2.6.1-gpl — 2026-09-26

P0 hotfix：QQ 曲目「转到歌手」跳到错误艺人。 QQ 曲目《稻香》的「转到歌手」把用户送到 ncm 的马洪波，链条三段每一段单独看都「合理」：① `QqSongMapper` 只取 `singer[].id`、丢掉同一个对象上的 `singer[].mid`（singerMID，base62）；② 跳转层只读 `artists[0].id`、从不读 `song.musicSource`；③ 旧路由 `artist/{id}` 把 `sourceKey` 写死成 ncm。实测撞号（2026-09 匿名可复现）：周杰伦 `4558` → 马洪波（专辑 1 / 单曲 32 —— 页面看起来完全正常）、林俊杰 `4286` → 刘子译（0 / 0）、陈奕迅 `143` → 404。修法 = 身份必须是 `(source, id)` 一对：艺人走 `ArtistKey` / `ArtistNav.Direct(source, id)`，曲目走 `TrackKey`，路由必须带源段（`artist/{source}/{artistId}`），并有扫源码的守卫 `ArtistRouteContractTest` 把违规行报出来；「形状不同就是最好的闸门」—— ncm 艺人是十进制、QQ 艺人是 base62 的 `singerMID`，而 QQ 的数字 `singerID` 在 QQ 域不是合法身份（它是诊断/排序用的），`ArtistNavigator.idDomainMatches` 因此能结构性拦下「传错域」。置信度不足时宁可跳搜索：`crossSourceJump` 要求 ① `mergeable` ② 目标源内有一个该源值域合法的身份，任一不满足即返回 null ⇒ 调用方跳搜索 + 一句 snackbar + 一条 `Log.i`（旧行为是静默失败，那正是这个 P0 拖到用户报告才被发现的原因之一）；类型上不存在第四种「跳到另一个源」。规则：跳转错误比找不到更严重（跳到真人会让用户以为「这个应用的艺人数据是错的」→ 对整个数据层失去信任）。同机交叉 A/B 还证伪了「机型差异」：force-stop 后冷启动恢复的曲目只有 `name`、`id == null` ⇒ 没反应；搜索结果里点同一行 ⇒ 跳到马洪波 —— 分界不是机型，是数据形状

## v2.6.2-gpl — 2026-09-27

P0 hotfix：QQ 曲目「转到专辑」跳到错误专辑（v2.6.1 的孪生缺陷，四个环节一一对应）。 ① `album.mid` 只喂给了封面 URL；② 跳转层只读 `album.id`、不看 `song.musicSource`；③ 老路由 `album/{id}` 把源写死成 ncm；④ 身份不可信时连回落都没有 ⇒ 直接 no-op（连网络请求都不发）。实测撞号：富士山下 / 陈奕迅《What's Going On...?》`22276` → 《百万金曲 陈小云2 苦恋梦 免失志》/ 陈小云（页面完全正常）、葡萄成熟时 `7879` → 《爱的供养》/ 邓杰、晴天 `8220` → 404（静默失败）。新铁律 29：值域判据（「这个 id 属于哪个源」）只能有一份实现 —— 搬到 `source/SourceIdDomain.kt`，两个 Navigator 都委托它，`SourceIdDomainTest` 穷举断言两边逐值一致（分叉即红），搬迁行为零变化（v2.6.1 的既有用例一行没动地作为回归网）。三个坑写进 KDoc 与单测：QQ 的 `pmid` 不是专辑身份而是封面照片 id（`<albumMid>_<封面序号>`，如 `004Z85XP1c25b7_5`；服务端碰巧能容忍把它当 `albumMid` 传，但那是服务端的宽容、不是契约 —— 身份只认 `mid`，闸门把 `pmid` 挡下）；老缓存里连专辑名都没有（S6 真机条目 `{"al":{"picUrl":"…"}}` —— 没有 `id`、没有 `name`），所以「跳搜索」这个动作本身也需要回落链专辑名 → 「曲名 + 艺人名」，没有它这些曲目会退化成第二种症状「点了没反应」；可空字段不许写出可见的 key（「字段缺失（老数据）」与「字段是 null（新数据）」必须能被分开）。入口收敛：动作 1 个构造点、宿主页面 9 个、出口 1 个 —— 出口正确则 9 个入口自动正确（本版因此不需要像 v2.6.1 那样逐个入口改代码）。未修：折叠态播放器卡的命中带会吞掉二级菜单最后几行（WGR-W09 实测 `y=648` 可点、`y≥1320` 打不到），与本 P0 无关，如实记入未修清单

## v2.8.0-gpl — 2026-09-27

波形效果分级（简洁 / 精致 / 炫技三档 + C 档细分开关 + 帧时间自动降一级）+ 设置界面二级菜单（7 分组卡片 + 二级页）。 三档：简洁 = 圆角柱 + 柱间距 + 峰值保持 + 缓动衰减（低内存机型 / 3 GB 级 / Android 7.x 默认）；精致 = 简洁 + 渐变流动 + 柱顶光点 + 呼吸（其余设备默认）；炫技 = 精致 + 冲击波 + 粒子 + 3D 透视（另有「炫技效果」总开关与其下的细分开关，默认关；拖拽交互降级为点按切换）。默认档不写盘。同一页如实说明「波形亮度表示的是时间新旧，不是频谱」—— 本版没有频域数据，不画任何会被读成频谱的东西（真 FFT 要么把逐样本计算搬上音频线程、与 v2.2.1 P0 同级风险，要么重做数据层）。顺手修掉三处底层问题：v2.2.1 的异常隔离只做了一半（RMS 计算包了 `runCatching`，而把结果交给 `WaveformStore.onBar` 的那一行留在外面 —— 那是唯一还能把播放打挂的路径），现在「计算 + 回调」收进同一个 try、失败只丢这一根柱、绝不补 0（补 0 会在画面上画出假的静音凹陷）；「关掉可视化 = 零开销」由代码结构保证（开关判断在计算之前；音频线程上不许读 SharedPreferences，开关量是进程内 `@Volatile` 镜像）；音频线程每个缓冲的 2 次堆分配消掉（改用绝对下标读字节，数值与旧实现逐样本对齐）。性能兜底有界：60 帧窗口里 ≥ 24 帧超过 16.67 ms 就自动下调一档（每进程最多降一次、降完写回档位），S6 实测真的会触发。⚠️ 如实记录：S6 的简洁档比 v2.6.2 的旧实现更贵（P50 20 / P90 27 / P99 46 ms vs 基线 15 / 25 / 31 ms；PCL110 精致档 P50 7 / P90 9 / P99 14 ms、60 fps、janky 0.27%）—— 本条的验收口径是「有数字、方向明确、缓解措施落地」，不是「必须与旧版打平」。设置界面改成一级 7 张分组卡片 + 二级详情页（账号与登录 / 通用 / 外观与动效 / 播放与音质 / 歌词 / 存储与缓存 / 关于）：卡片与行由 `SettingsRenderPlan` 驱动，页面与单测调用同一个函数（「一级页少一张卡」会被单测抓住）；42 个既有键 + 7 个波形新键，单测做双向 key 等值（既挡丢项、也挡夹带无关功能项），默认值逐条对齐生产常量与真实读路径，读写继续走既有入口；依赖门控走「不挂载或置灰 + 原因」，绝不靠 `alpha`（`alpha` 不退出命中测试）。⚠️ 本版换了 release 签名（旧密钥永久丢失），从任何旧版本升级都必须先完全卸载，否则 `INSTALL_FAILED_UPDATE_INCOMPATIBLE` —— 代价是登录态、离线缓存与全部设置被清掉

## v2.9.0-gpl — 2026-09-27

统一「动效强度」：一个档位同时驱动波形与界面动效（versionCode 52）。 ⚠️ 其中的「三级自动降级阶梯」已在 v3.0.0 整个删除（见下一行）。 对外只有一个设置项 `motion_tier`（0 简洁 / 1 精致 / 2 炫技），对内是两张能力位表（波形那份仍由 `VisualizerEffects` 拥有，v2.8.0 的渲染代码一行不改），两张表的唯一交汇点是 `MotionEffects.of(...)`；判断一个改动是否违规只需问一句「用户能不能把波形调到炫技、而界面动效留在简洁」—— 能，就是又造了第二套档位。A 档（基础界面动效，默认开、另有独立总开关 `ui_motion_enabled`）：封面背景模糊、背景随音量呼吸、封面浮起阴影、切歌淡入；关掉 = A/B/C 三层全部不挂载（背景回纯色、零帧时钟），而波形档位完全不受影响（「关掉开关 = 零开销」由代码结构保证，`clockNeeded` 为 false 时帧循环直接 return；隐藏一律走不挂载，绝不靠 `alpha`）。B 档：全屏背景级波形、当前歌词行律动（只让当前行那一层失效）、控制条节拍脉冲、拖拽视差；幅度 token 进 `AppMotion`（亮度 ±5% / 缩放 ±1% / 浮动 ±2dp / 视差 6% / 歌词 3% / 播放条 2% / 3D 6°）。C 档（默认关）：背景粒子、强拍光晕扩散、封面 3D 旋转。背景模糊必须用低分辨率降采样：顺序是「先降采样（32×32 盒式平均）→ 再模糊（三遍可分离盒式，Clamp 边界）→ 最后上采样铺满」，绝不反过来 —— 原图直接高斯模糊在 S6 上是几百毫秒量级，而 `RenderEffect` 那条路是每帧对全屏图层做一遍（背景每首歌只变一次）；实现是纯 Kotlin 整数运算（不依赖 `RenderEffect` / `Modifier.blur` / RenderScript，所以 API 24 上就是完整效果），缓存以封面 URL 为键（不是 bitmap 身份哈希，4 条 × 4 KB LRU），未命中在 `Dispatchers.Default` 上算，每首歌只算一次；失败一律回退纯色背景（全程 `runCatching`），模糊图之上必须压一层主题背景色（歌词可读性优先）。横屏动效不再局限左侧：额外一层背景带铺满整宽（卡片底部整宽、`alpha=0.32`、画在所有前景内容之下），左栏那条波形与全部布局一行未动。自动降级改成三级阶梯（显式表 `MotionDegrade`，写成一串散落的 `if` 会让「先砍谁」变成不可断言的口头约定）：0 → 1 先砍 B 档界面动效 → 2 再砍 A 档 → 3 最后把波形档位降一级，到顶即止；每进程最多推进一级（复用 v2.8.0 的 `FrameBudgetPolicy`，每实例只判定一次）、总共最多三级，用户手动改档位时重置为 0，到第 3 级时把降级后的档位写回 `motion_tier`（设置页显示的必须永远是「实际在渲染的那一档」）；帧监控复用 `VisualizerFrameMonitor`，但注册点必须跟着 `MotionClock` 走 —— 只挂在波形组件里的话，竖屏用户（波形根本不挂载）永远触发不了降级。v2.8.0 → v2.9.0 的键迁移按「保住用户实际看到的东西」做：`visualizer_tier` → `motion_tier` 时 `tier==2 && !showcase` 搬到 1（v2.8.0 的 C 档要求 `tier==2` 且 `showcase==true`，而 `showcase` 默认 false ⇒ 这些盘渲染出来本来就是精致档，照抄 2 会让他们突然多出冲击波/粒子），缺 key ⇒ 不写新键（保留「用户没选过」）；`visualizer_auto_downgraded` → `motion_degrade_level` 映射到 1（v2.8.0 的降级结果已经写在 `visualizer_tier` 里，再扣一次波形就是重复处罚）；五个 C 档细分键不再参与渲染、registry 里标 `internal + legacyV290`（留着不删是纪律，但不能有 UI 入口 —— 两个键都能改档位 = 双轨）；水位 `VERSION_PRE_V290 = 0` 表示「未迁移」而不是「搬到 0」（v1.9.3「缺失 vs 空」的同一教训）。另一处结构性改动：帧循环从 `AudioVisualizerBars` 搬进全仓库唯一的 `MotionFrameClock` —— 原来 `WaveformStore.pump` 同一帧被调用两次时，`consumePending` 是幂等的但动画相位（渐变流动 / 呼吸）会每帧前进两次（流动速度直接翻倍），而这个 bug 只在横屏 / 平板上出现（竖屏波形不挂载，竖屏测不出来）。本版明确不做：真 FFT / 多频段频谱（v2.8.0 的结论未被推翻，不翻案）、覆盖已有布局的「全宽波形」（改为额外一层背景带）、手势拖拽交互、`Modifier.blur` / `RenderEffect`。⚠️ 未验证项如实记录：WGR-W09 验证时处于锁屏且无 root ⇒ 该设备上的界面动效与帧时间未验证；S6 上三级阶梯的实际推进速度只有一次实测样本；音频线程增量（`handleBuffer`）本版未测；Perfetto 归因（「到底是谁把帧顶起来的」）未做

## v3.0.0-gpl — 2026-09-28

音频特征驱动的动效（无 FFT）+ 取消自动降级（versionCode 53）。 动效从「按固定节奏播放的装饰」换成由真实音频特征驱动：从播放链路上旁路的一份 PCM 里一次遍历算出全带响度、低 / 中 / 高频带能量、频谱质心近似与瞬态——没有分帧、没有窗函数、没有频域变换、没有 PCM 环，只有两个一阶低通（150 Hz / 2 kHz，与 v2.9.0 已有的低频通道共用同一次遍历），三频段由「低通之差 / 高通」得到；音频线程每样本约 17 flop、每次回调零分配（状态在 `configure` 时分配一次，≤128 B），S6 上 4096 帧立体声一次 `process` 实测 574 µs = 162 倍实时。绑定：冲击波 / 光晕 ↔ 瞬态（幅度随力度、炫技档双圈、出生点随机）、粒子 ↔ 中高频能量（生成速率与能量线性正相关、低于门槛恒为 0）、波形 ↔ 多频段（逐柱按那一刻的频带占比着色 + 炫技档三条频带能量条；横轴仍是时间，`spectrumColoring` 仍恒为 false）、背景呼吸 ↔ 全带 RMS。铁律 25 的可执行判据是静音下所有随时间变化的量收敛到精确的 0 且收敛后不再排帧（`MotionBindingsTest`）——它在实现过程中真的抓出一个缺陷：响度包络没有吸附阈值 ⇒ 无限逼近 0 但永不等于 0 ⇒ 音乐放着、画面已全黑，帧时钟还在 60fps 空转。自动降级整个删除：判据（60 帧窗口 40% 超标）不知道是谁把帧顶起来的（归因要 Perfetto），却会改写 `motion_tier` ⇒ 设置页显示的档位与用户点的那一档不再一致、「为什么这台机器少一层特效」在代码里找不到答案；现在渲染的输入只剩用户选的档位 + 界面动效总开关 + 五个独立开关（两条反射断言守住：`MotionEffects` 上不存在降级水位字段、`MotionPrefs` 上不存在推进水位的方法），性能兜底改为「设备判据只决定初始档、永不覆盖用户选择 + 逐项开关 + 每个动效自身的硬上界（池容量 / 寿命 / 冷却 / 每帧上限）」；历史键 `motion_degrade_level` / `motion_degrade_log` 保留不删（回滚安装不丢数据），迁移（水位 3 → 4）会补一条「机制已移除 + 旧水位是什么」的可读说明。真机实测改变了两条设计：音频旁路的缓冲粒度是 100 ms（4410 帧 / 11 Hz，两台设备两种采样率完全一致），不是注释里假定的「几十 Hz」⇒ ①所有时间基准必须从「帧数 ÷ 声道数 ÷ 采样率」现算（固定步长会让 0.8 s 的基线漂到 3.5 s）；②判据不能只按「一个缓冲一次」结算（10 ms 的击打会被 100 ms 的整缓冲 RMS 稀释 √10 ≈ 3.2 倍，幅度 0.4 的击打会漏检）⇒ 引入 10 ms 子帧结算，每样本只多两次加法。顺带修掉两个真缺陷：交错 PCM 的滤波状态必须每声道一份（v2.9.0 只有一个状态标量，有效截止频率被乘以声道数：标称 150 Hz 在立体声是 300、6 声道 FLAC 上是 900 —— 不崩不报错，只是「低频带」悄悄变成「中低频带」）、「关掉音频可视化」不再掐掉界面动效的节拍数据（原来两者共用一个开关，关掉波形会让背景呼吸与节拍脉冲静默失效）。设置项分组修正（用户反馈）：动效 / 波形相关的 8 个可见项从「播放与音质」搬到「外观与动效」——它们控制的是画面不是音质；只改 `group` 与声明位置，键名 / 语义 / 默认值一个都没动。冲击波 / 光晕的出生点随机化（用户反馈）：不再永远从屏幕正中炸开，每次瞬态取一个随机点（同一击的多圈同心，区间 x ∈ 0.18~0.82 / y ∈ 0.28~0.72，避开标题栏与底部控制条）。帧时间（release 包 + `dumpsys gfxinfo` 30 秒稳态）：S6（Android 7.0）简洁 19 / 22 / 26 / 34 ms、精致（默认）26 / 38 / 40 / 53 ms、炫技 26 / 36 / 42 / 57 ms；PCL110（Android 16）简洁 8 / 9 / 10 / 14、精致 8 / 10 / 11 / 15、炫技 9 / 12 / 15 / 21。⚠️ 如实记录：S6 的 P99 从 v2.9.0 的 150 ms 降到 53 ms，但 P50 从 21 ms 涨到 26 ms —— 因为任务书要求的档位表把 v2.9.0 只有炫技档才有的那几类特效收进了精致档（不是同一条曲线）；简洁档与 v2.8.0 持平略好（P50 −1~+2 ms、P99 −6~−12 ms），把五个开关全关是 P50 25 / P90 34 ms。⚠️ 本版明确不做：真 FFT / 按频段分色画柱子（`spectrumColoring` 仍恒为 false）、`RuntimeShader`（API 33，而验收机 S6 是 API 24 ⇒ 在验收机上该效果根本不存在，任何「没掉帧」都无法取证）、`android.media.audiofx.Visualizer`（需 RECORD_AUDIO + 8-bit FFT + 2 的幂 capture size；调研的 7 个开源播放器零采用）、`drawPoints` 画粒子（`List<Offset>` 必装箱且底层逐点绘制）、以及照抄 NeriPlayer 的 `BgEffectPainter.java`（其文件头署名 HyperCeiler，而 HyperCeiler 是 AGPL-3.0，与 GPLv3 不可调和）。⚠️ 未验证项如实记录：WGR-W09 本轮根本不在 adb 列表里（不是锁屏）⇒ 横屏 / 平板路径空白；S6 横屏未测；音画同步延迟未量化（数据通路决定的结构性上界是「一个缓冲 + 一帧」≈ 100~133 ms，PCM 每 100 ms 才到齐）；逐柱着色的 GPU 代价未单独归因；浅色主题下的对比度未复核；真机播放下的音频线程欠载率未采集；瞬态判据的两个阈值（峰值记忆比 1.6 / 冷却 90 ms）未做多曲风 A/B

## v3.1.0-gpl — 2026-09-28

并行预加载 + B站音源（versionCode 54）。 ① 切歌更快：取链不再阻塞歌词与封面 —— 三件事改成同时发起（带硬上限 4 的并行原语）；下一首的预载从「只有 URL + TTML」扩到 URL + LRC + TTML + 封面，切歌瞬间歌词与封面已经在盘上；进入搜索结果 / 专辑 / 歌单 / 艺人页会预取前 N 首的封面（WiFi 5 / 移动数据 2 / 离线 0，绝不预取 URL —— URL 有时效）。待播槽位不变量一行未改（`player/PreloadSlot.kt` 逐字节未动，19 条守卫单测继续守着它）。② B站音源（默认关闭，可在「设置 → 通用」里打开）：搜索 / 聚合 / 播放 / 歌词接入第三个音源，走「两条腿」——视频搜索负责「按关键词找到东西」，音频区负责「能播、有 LRC 歌词」（音频区没有搜索接口，穷举 10 个候选全部 404，任务书里的原方案被实测证伪）。实现了 Wbi 签名（四条官方向量 + 服务端 A/B 实测），匿名可拿 320K，歌词是标准 LRC 可直接喂现有解析器。关掉开关时一个请求都不发、统计行与 v3.0.0 逐字相同、收藏页分组也不变；B站的 Referer 只按 host 白名单注入，ncm 与 QQ 的请求头与缓存键一个字节未改。⚠️ 如实记录：B站曲目的播放未验证 —— 探针期间出口 CDN 风控导致 ExoPlayer 取流一律 403（同一条直链用裸请求带 Referer 是 206），因此本版不声称「B站可以播放」；匿名没有 FLAC（`qn=3` 静默降级为 320K）；B站歌词不进歌词缓存（断网无词）。单测 142 suite / 1945 用例全绿（v3.0.0 是 141 / 1940），lint 0 error，release 包在 API 24 模拟器 / API 33 模拟器 / 真机 S6 上安装冷启无崩溃（⚠️ 模拟器走宿主机网络栈，不代表真实移动网络）

## v3.2.0-gpl — 2026-09-28

版权判定与失败路径的修复 + 界面律动开关 + B站登录（当前版本，versionCode 55）。 ① P0 · qm VIP 歌曲不再被说成「无版权」：旧版把「需要登录 / 需要会员 / 需要单曲购买 / 网络失败 / 该档位没有文件」五种结果折叠成一个 `null`，然后一律提示「此源无版权」并自动跳下一首。现在按服务端 `result` 码逐档位分类（`104003` = 需要登录或会员，实测匿名态 8/8 档复现），只有结构性取不到才允许跳歌；网络失败有界重试（每首 2 次），权限 / 版权类失败停下并说清原因。⚠️ 如实记录：用有效 VIP 票据 12 首 × 8 档 = 96 次取链零次复现「取不到链」，缺陷由源码链路的四条事实证明、触发条件是概率的。② P0 · B站搜不到歌 / 切「只搜 B站」卡死：根因是 B站的网络调用在主线程做 socket IO（平台毫秒级抛 `NetworkOnMainThreadException`，被 `runCatching` 静默吞成「0 条」），现已全部挪到 IO 线程；筛选档原先画在会被自己过滤掉的列表里，点「只看 B站」后它会自己消失、无路可退 —— 现已移出列表常驻，并补了加载态与下拉刷新（复用既有组件）。③ P0 · 歌词全屏左上角迷你封面错位：封面按收起态托盘（80dp）的中心摆，而全屏顶栏只有 56dp，真机实测低 45px ≈ 11.6dp；几何已收敛到 `TrayLayout` 的单一来源。④ P0 · 「简洁」档仍然抖：封面的逐帧浮动门控用了「静态阴影」那个能力位（简洁档恒真），背景呼吸也留在简洁档 —— 现在简洁档是真正的静态档，波形帧推进与界面动效解耦（否则波形会被冻住）。⑤ P1 · 界面律动独立开关：新增「界面律动」总闸 + 封面浮动 / 歌词律动 / 控制条脉冲三个细粒度开关（复用既有的「背景呼吸」），关掉只掐律动类，冲击波 / 光晕 / 粒子不受影响。⑥ P1 · B站扫码登录（默认不影响音源开关）：复用既有扫码登录框架（状态机与 QQ 侧同构），独立凭据存储、过期可重新扫码；⚠️ 登录后能否获得无损尚未验证，本版不作承诺（UI 也如实这么写）。单测 151 suite / 2099 用例全绿，lint 0 error，debug 与 release 均构建成功。

## v3.2.1-gpl — 2026-09-28

这一版**没有新功能**，只做三个 P0 修复与一套代码体积监控（versionCode 56）。①「放着歌突然闪退」：播放器卡片原来是一个**单个方法就有 9092 条指令**的巨无霸（编译它一个方法要分配 **45MB** 内存），从 v2.0.0 一路带下来的结构性问题；本版按「三个布局分支 + 托盘 + 封面 + 背景 + 状态」拆成 **15 个部分**，最大的一块只剩 **1972 条指令**（−78%），真机验收 **S6 上 10 次冷启动全部无崩溃**（历史复现率约 5 次崩 2 次）。②「宽度算出 0 就直接崩」：播放器左右两栏的宽度按比例算，**右栏有最小宽度保险、左栏没有**，一旦比例算出 0，不是「宽度变成 0」而是**整个 App 崩掉**（`Modifier.weight` 内部是 `require(w > 0.0)`）；本版两侧都装上保险，并**显式挡 NaN**（`Float.NaN.coerceIn/coerceAtLeast` 都返回 NaN，即「加了 coerce 还是会崩」），下限收敛成 `PlayerLayout.MIN_SPLIT_FRACTION` 一个常量和对称出口 `wideLeftFraction` / `wideRightFraction`。③「B站登录一打开就显示『二维码已失效』」：界面把「申请二维码」与「轮询到终态」串成一次阻塞调用（`state = login.start { … }` 之后才 `generateQrBitmap`，而 `start()` 只在终态返回）⇒ 位图在 180 秒内不可能出现；二维码区又把「非 LOADING 且无位图」一律显示成「二维码已失效，请刷新」（首帧 `IDLE` 就命中）。修法是状态机新增 `poll(onState)`、界面改成 **prepare → 渲染 → poll**，`renderFailed` 独立成档显示「二维码获取失败，请重试」，并抽出三档可断言的纯函数 `biliQrPanel(state, hasBitmap, renderFailed)`；真机已验证 S6 上二维码正常显示、日志顺序是「二维码已渲染」→「开始有界轮询」（该设备上 B站首次申请二维码约需 60 秒，老版本这 60 秒显示「已失效」，新版本显示「加载中…」）。④ 新增 `tools/method-size/method_size.py`（读 DEX `code_item.insns_size`，与 `dexdump` 交叉验证过同一个数，阈值 2000 / 预警 1200，退出码 1 可直接当门禁），顺手报出还有 **7 个方法超线**（`MainScreen` 7317、`SettingsRegistry.<init>` 3026、`FullPlayerControls` 2795、`LyricsView` 2744 等，明确不在本版范围）。测试与证据：JVM 单测 **2126 个用例全绿**、`lint` 0 error、真机 A/B **7/7 形态逐节点完全一致**（折叠/歌词/队列/大屏/宽屏单栏/宽屏两栏/平板竖屏）。未验证：**`invalid weight 0.0` 的 JIT 对照实验本轮未能复现**（正常 JIT 下 6 次冷启动全绿），所以**不声称**「已证明原因并修好」；B站「扫码 → 登录成功」没有真机验证（需要真实账号扫码，状态机与文案有 33 个 JVM 用例覆盖）；没有碰华为/荣耀控制中心卡片；没有做 B站 CDN 取流验证。

## v3.2.2-gpl — 2026-09-28

横屏大屏（以及竖屏全屏波形背景）里的波形从 28 根跳动的柱子改成按横轴三等分的**三条频带泳道**：左 = 低频（鼓 / 贝斯）、中 = 中频（人声 / 吉他）、右 = 高频（镲片 / 齿音），三块**各自滚动**但**首尾无缝拼接**成一条连续点序列（同一套 PCHIP 切线连接，接缝处曲线连续、点距与段内一致），颜色由一条横向渐变 Brush 给出、两个接缝处各留 5% 宽的过渡带做混合；三段**不做跨频带的插值平均**（左块高度只由低频决定、右块只由高频决定），三条泳道还各有显示增益（低 **2.6** / 中 **3.5** / 高 **6.6**，把各自实测 p95 标定到 ≈0.9，否则高频段 p95 只有低频段的 40%、在画面上永远是一条贴中线的直线）。曲线用**单调三次插值（PCHIP）**：在 5 首真实歌曲 / **19055 帧** / **8 250 815 个采样点**上实测，Catmull-Rom **在 224 帧里画出负高度**（4066 个采样点），「中心差分 + 圆条件」的朴素单调三次**仍在 70% 的帧里过冲 1.3%**，只有把**保号切线**与**圆条件**两条一起用上才得到 **0 过冲 / 0 负高度**，守卫用例 `WaveformCurveTest` 含 1000 组对抗性随机输入。颜色由主题色经 **HCT** 推导（色相两两相隔 120°、彩度 48、tone 与主题色相同 —— 只换色相与彩度、不换亮度），实测三色之间最小感知色差（CAM16-UCS ΔE）**10.1**，而 Material 默认的 a1/a2/a3 只有 **5.1**（36 个真实种子里 0 个达到「一眼分辨」）。「哪条泳道主导（满亮度，另两条 0.78）」的切换走**三级防闪**：5 首 / **1219 秒**实测裸 `argmax` 切换频率 **1.258 次/秒**（电子乐 2.009、23ms 缓冲 4.260，远超「> 3 次/秒 = 不合格」），加 EMA τ=300ms 后 0.308、加滞回 20% 后 0.118、加静音闸门 0.06 后最短驻留 300ms、再加 **100ms 过渡**后最终 **0.103 次/秒、零闪断**，每帧最大色差从 **17.58 压到 7.13**；两条被实测**否决**的做法（smoothstep 缓动让 80ms 档从 8.13 涨到 9.33、过渡期间允许再切换）已留档。三档**都画三条泳道**（着色与档位解耦，只由 `motion_wave_bands` 一个开关管；`ui_motion_enabled` 与 `motion_rhythm_enabled` 都不影响波形），音频特征不可用时**退回 v3.2.1 的单条曲线**而不是把没数据的泳道画成贴中线的直线（「没测到」不许画成「是零」）。本版**零新键 / 零新迁移 / 零新文案**（守卫测试逐字钉住 `VisualizerPrefs` 的键集合与迁移水位），音频线程**新增代码 0 行**（复用既有 `AudioFeatureExtractor` 每缓冲算一次的三频带输出），并给每帧更新的波形补了两层异常隔离（组合期的 `BandColorRoles.paletteFor` 自带 try/catch、退路是三色合一；draw 期的 `WaveformIsolation.isolateFrame` 失败只丢这一帧、不向上抛、不重试、计数留痕 `WaveformStore.droppedCurveFrames()`）。未验证：PCL110（Android 16）不在线（`adb devices` 只有 S6 与 API 33 模拟器），三档观感只有真机截图与逐档帧时间、没有用户 A/B 数据；不断言主题色本身的对比度问题（36 个样本里有 5 个对比度不足，属既有性质）。

## v3.2.3-gpl — 2026-09-29

这一版**不是计划内版本** —— 两条反馈都在 `v3.2.2-gpl` 的 tag 推上去之后才到，按本仓库「不移动已推的 tag」纪律另起版本号（与 v2.1.1/v2.1.2 折进 v2.1.3 是同一处置）。反馈①「没有做出左中右分别代表低中高频率的感觉」：根因不是渲染而是**门槛** —— 多频段调制当时挂在 `refinedPlus`（界面动效总闸开且档位 ≥ 精致）上，而**低端机的默认档就是简洁档**（S6 / API 24 由 `VisualizerTier.defaultTier` 判定）⇒ 那台设备的默认体验是一条单色曲线；处置是频带着色**与档位解耦**，只由它自己的开关 `motion_wave_bands` 管（**三档都生效**），代价是低端机的音频线程也要算三频带（实测 **574 µs/缓冲、约 162× 实时**），S6 简洁档的帧时间已复测。反馈②「感觉刷新率好低」有**两个独立原因**（都不是「画得慢」）：其一是三条泳道的**形状每 100ms 整条跳一格**（音频数据每 100ms 一块，柱高有 22/130ms 时间常数抹平而历史窗口没有）⇒ 改成**亚格插值**（记「距上一根柱过了多久」与柱间隔滑动平均，渲染层用比值在**相邻两格之间**取值——插的是「两格之间」不是「未来」，没有假数据）；其二是 S6 这类老系统被静态判据**一刀切钉在 30fps**（`SDK_INT < 26 ⇒ 33ms`），而它实测 p50 19ms / p90 26ms、本来跑得动 ~50fps ⇒ 删掉 `SDK_INT < 26`，只保留 `isLowRamDevice`（真的内存不够才降帧）。实测（简洁档 / S6 / release 包 / 3~4 次 30 秒窗口）：30 秒渲染帧数 **1227 → 1784（+45%，约 41fps → 59.5fps）**，代价是单帧延迟 p50 19→23ms、p95 29→32ms（吞吐换延迟，用户要的正是刷新率）；「不空转」契约没破（静音 / 放完 / 暂停既不排帧也不推进相位，`WaveformRingScrollTest` 5 条用例钉住）。另补一条口径（写给下一个读帧时间的人）：本轮采样跨越约 1.5 小时，**同一配置相隔 10 分钟就能差 7ms**（有同配置 on/off 对照为证）⇒ 帧时间结论**只采信时间相邻的配对**，跨小时对比必须给出漂移证据。未验证：PCL110（Android 16）仍未验证（那台设备不在线）；老系统上 60fps 的发热与耗电没有测长跑功耗（只量了帧时间，真觉得费电可在设置里把动效强度降到简洁档）。

## v3.2.4-gpl — 2026-09-29

versionCode 59、基线 v3.2.3-gpl（versionCode 58）；**P0「B 站的歌点播放就是不出声」**（要么一直转圈缓冲、要么直接报错，日志里看不出问题：取链成功、URL 也拿到了）：B 站的音频服务器对每一条取音频的请求要**同时**验两样东西 —— `Referer` 必须是 B 站域名，`User-Agent` 必须存在、而且**不能带「android」字样**（子串黑名单 `android` / `dalvik` / `curl` / `python` / `vlc`，大小写不敏感）；上一版只补了 Referer，而播放器默认发出的 User-Agent 恰好是安卓系统默认值（`Dalvik/2.1.0 (Linux; U; Android 13; …)`）—— 一句话里同时踩了两个雷，服务器直接 **403**。更硬的一点：`DefaultHttpDataSource.userAgent` 是 `final` 字段且在 `makeConnection` 里最后写入，会**覆盖 `DataSpec.httpRequestHeaders` 里的同名头**，「把 UA 塞进 DataSpec」这条路在 media3 上是**死的**，只能从**工厂**给（`DefaultHttpDataSource.Factory().setUserAgent(...)`，并按 URI 换数据源）。修法：`BiliCdn.USER_AGENT`（桌面 Chrome UA，与取链身份同一个常量）+ `requestHeaders()` 带上 UA，`OfflineAudioCache.dataSourceFactory` 的上游换成 `SourceRoutingDataSource`（按 URI 逐次选数据源：B 站媒体用带 UA 的工厂，其余用 media3 默认裸工厂 —— ncm/QQ **逐字节不变**），判据从「host 后缀白名单」扩成「白名单 ∪ **取链见过的 host**」（`BiliCdn.markStream`，有界 LRU 64）。实测：同一台设备、同一条链接、**只改这一个头** —— 修复前 **403**，修复后 **206 + 真实音频字节**；release 包上实际播放 B 站歌曲，播放状态 `PLAYING`、进度正常推进。**P1「120Hz 新手机上音频条一抖一抖」**：根因是波形的重绘节拍被**写死成 16 毫秒**、从来没读过屏幕刷新率 —— 60Hz 的 vsync 是 16.667ms，16ms 的节拍**每一帧都能满足**（每帧都推进、没有量化，所以 S6 平滑）；120Hz 的 vsync 是 8.333ms，16ms 的节拍变成「每两帧才推进一次」，而 16ms 与两帧的 16.667ms 只差 **0.667ms**，frame pacing 一抖就变成「三帧才推进一次」（25ms）⇒ 单帧位移在 16.7ms 与 25ms 之间反复跳（**+49%**；仿真 `Δφ_CV` 0.021 → 0.125，6 倍）。修法是「**数帧**不数时间」+ 读真实刷新率：新增 `ui/player/motion/DisplayRefresh.kt`（`sanitizeHz` / `frameIntervalMs` / `strideFor`（非低内存 = **1**，低内存 = `ceil(33ms / 帧间隔)`）/ `FrameStride` 数帧计数器 / `rememberDisplayRefreshRate()` 读 `View.display.refreshRate` 并跟随面板切换与 LTPO 变频），`MotionFrameClock` 的闸门从「时间阈值」改成「帧步长」，`dtMs` 仍取真实帧时间戳之差。实测：同一份判据在 60 / 90 / 120 / 144Hz 四档上的确定性测试，120Hz 的「单帧位移离散度」从 **0.125 降到 0.042**（约 1/3）且**不再出现 25ms 的跳变帧**；60Hz 上新旧判据**逐帧完全等价**（推进时刻逐个相等）⇒ 老设备零回归。四条**实测否决**（「播放失败是 Referer 没加」——错，v3.1.0 已加 Referer 且其探针在裸 `HttpURLConnection` 那一臂手工写死了合格 UA、把生产链路的 403 误归因成出口风控；「要带 Cookie」——不需要；「必须换 phone UA / BiliDroid UA」——错且是 403，同一串 BiliDroid 把 `os/android` 换成 `os/ios` 就是 206，判据是 UA 里的 `android` 字样；「抖动是插值不够 / 音频缓冲太粗」——都不是）已留档；未验证：高刷真机（90 / 120Hz）未验证（环境只有 60.000004Hz 的模拟器，代偿是四档确定性单测 + 60Hz release 包不回归测量）；S6（Android 7.0）未验证（设备不在线）；B 站登录态播放未验证（无账号，B 站不在登录音源列表里）；PCDN 第三方域名本轮没抓到实流。

## v3.3.0-gpl — 2026-10-03

versionCode **60**、基于 v3.2.4-gpl，全量单测 **2477 用例 / 0 失败 / 184 个测试类**，`lintDebug` 与 `lintVitalRelease` 零 error，处理了 **10 条用户反馈与建议**。修的两条离线缺陷：**自动接续的歌永远进不了离线兜底**（症状是「连播一张歌单后断网，只有当初手点的那几首能放，自动接续的下一首全『暂时无法播放』，可设置→离线缓存管理里它们都在」）—— URL 清单的唯一写入点是 `playUrl`，而**无缝接续**走 `preload_next` → `onMediaItemTransition`，于是那些歌的音频字节**已经落盘**、离线曲目索引**也已经写了**、**唯独 URL 清单是空的**，而离线兜底要求两个清单同时命中（管理页看得到它们是因为那一页读的是曲目索引，两个清单口径不同步），修法是在槽位守卫之后补记「真正起播那一项」的 URL；以及**「有任何片段」被当成「能从头播」** —— 旧判据只问「缓存里有没有这个 key 的片段」而播放器是**从 position 0 读**的，缓存只有中段时（seek 过去听过、或上次缓冲到一半就切歌）它会放行 ⇒ 起播正常、播到洞的位置**突然卡死**再弹降级（比直接说放不了更糟，因为它先给了承诺），判据换成「position 0 是否被连续覆盖」（`coversStart`，纯函数 + 11 条单测），允许缓存不完整但要求**从 0 起连续**。新功能：**歌词搜索**（做成两路原生聚合：ncm `cloudsearch/pc` 的 `type=1006` 实测搜「让我掉下眼泪的」→ 60 条、首条《成都》- 赵雷；qm 旧版 `client_search_cp` 的 `t=7`、条目在 `data.lyric.list`、首条同为《成都》- 赵雷；B 站**没有这个能力**；搜索页新增「歌词」tab）、**桌面 App Widget**（单 provider + 运行时按尺寸换布局，小 2×1 / 中 4×1 / 大 4×2；选 `RemoteViews` 而不是 `Glance`，因为后者要求 Kotlin 2.x 且同样没有 Canvas；推送节流是硬约束：只在播放/暂停切换、切歌、整数秒变化、尺寸变化、封面有无变化时推，**暂停时一律不推**，桌面没有卡片时一次 Binder 都不发；封面先压到卡片像素尺寸再跨进程传，因为 Binder 事务约 1MB 硬限；**波形在小组件上不做** —— `RemoteViews` 是「快照 + apply」，宿主不跑我们的代码、没有自绘通道）、**歌词复制 / 分享 / 生成图片**（复制默认不带时间戳但弹层里有开关「导出 LRC 片段」、带歌名/歌手出处；出图 1080×1920 用 `Canvas` + `StaticLayout` 手绘、零新依赖、API 24 稳，字号 10 档自适应、最小档仍放不下就从**尾部**丢行且**永远保住当前行**，三级降级：带封面 → 无封面 → 720×1280 → 放弃出图并自动改为分享纯文本；分享走 `FileProvider`；API ≤28 的「保存到相册」**有意隐藏**，因为写相册需要存储权限而本版清单预算只允许加 FileProvider）、**播放统计页面**（底部导航新增第 5 个 tab；「有效收听时长」= **播放器位置的正向增量**、绝不拿歌曲时长当收听时长，用「增量 vs 墙上时钟」挡 seek 前跳，暂停停表、拖动不计入、单曲循环分别计、**被系统强杀最多丢 30 秒**（有界，页面上写明）；维度是各平台 / 单曲 Top 20 / 按天，「曲风 / 语种」**如实不做**因为接口不下发这两个字段，页面里因此不显示空维度）、以及额外建议的**离线歌单独界面**（库页新增第 4 个 tab「离线」，点一行就播这一首，正在播放的那一行锁住删除，设置页的全屏管理弹窗保留，两个宿主共用同一套读取/对账/点播语义）。顺带修掉三处：B 站视频音轨**其实有歌词**（字幕，v3.1.0 的「没有歌词数据源」结论是错的；实测登录态下 `player/wbi/v2` 只需 `bvid` + `cid` 就能列字幕、匿名列表恒为空，绝大多数是 B 站 AI 自动生成的 `ai-zh`，抽样 12 条音乐视频里 8 条有字幕、其中 5 条判定为歌词，判据用服务端的 `music` 字段而不是「有没有 ♪ 符号」，过滤按比例而不是绝对条数）；歌词按钮因「网络失败/风控」与「这首确实没有词」**折叠成同一个 null** 而永久置灰、无法重试，改为显式三义结果（取不到 ⇒ 可重试的失败；确实没有 ⇒ 稳定空态）；以及**所有音源共用**的 LRC 解析器 P0 缺陷 —— LRC 允许一行挂多个时间戳（副歌重复）而旧实现**只取第一个**、把后面的 `[02:44.32]` 当成歌词正文，结果是**副歌在 02:44 / 03:15 / 03:50 / 04:47 整段消失、且屏上出现方括号字面量**，真实样本 22 行里 13 行是多戳、44 个时间点里丢了 21 个，已修并补 13 条单测（此前**没有**这个解析器的测试）。未验证（发布说明要求「不要当成已实现」）：小组件的真机渲染（三档排版观感、`Chronometer` 在各家桌面是否自走秒、进度条在 OEM 桌面的表现、`previewLayout` 在 API 31+ 选择器的效果）、**冷启动时点小组件按钮**（应用与服务都没起，走 `PendingIntent.getService`，Android 8+ 的后台服务启动限制可能拒绝它 —— 这是本版**最需要实测的假设**，若失败不要简单改成 `getForegroundService`）、分享出图的实际观感与 `FileProvider` 授权链路、**统计采集端的运行时行为一次没跑过**、B 站字幕链路的端到端与 QQ 歌词搜索的应用内端到端（模拟器未登录），以及**本版没有任何 release 包性能数据**。

## v3.3.1-gpl — 2026-10-03

patch 版、只修一个 P0，versionCode **61**，全量单测 **2485 用例 / 0 失败**；用户反馈「B站歌词在这个版本还是拉取不上啊，我已经登陆账号了啊」—— 确认是 **v3.3.0 引入的缺陷，而且那条链路一次请求都没发过**。根因：视频搜索接口**不返回 cid**（它只给 bvid/aid），所以曲目的 `sourceId` 是 `bv:<bvid>:**0**`，解析回来时 `cid` 就是 `null` —— **正常播放路径下它恒为 null**；取流那条路早就知道这件事，写的是 `payload.cid ?: 去问一次 view`，而取词那条路只写了「没有 cid 就直接返回」（v3.3.0 源码逐行可核：`val cid = payload.cid ?: return null` 必然在这里返回）⇒ 静默返回「无词」⇒ 界面显示「暂无歌词」，与「这首歌确实没有字幕」**完全同形**，用户无法分辨。这也是流程失误：给字幕的解析与判据写了 20 条单测，但**没有一条守着「请求到底发出去了没有」**，所以全绿而功能完全不通。顺带修正一处语义（不是回归，是 v3.3.0 设计得不够好）：「请求失败/风控」（可重试）与「这个视频没有字幕」（稳定属性、重试不会变）原本被折叠成同一个「无词」，折叠之后「视频本来就没字幕」的用户会看到一个永远点不出结果的按钮（那正是 v3.3.0 从另一头修掉的缺陷形状），现在两者分开：传输失败 ⇒ 可重试（按钮保持可点），列表确认为空 ⇒ 稳定空态。新增 **8 条端到端、完全离线的回归防线**，判据**不是**「解析对不对」，而是上一版唯一没人守着的那一环 —— **请求到底发出去了没有、cid 有没有被补问出来**（含「搜索路径的 `sourceId`（cid 位为 0）也必须真的去取字幕」这条核心判据、「补问之后 `player` 请求里带的是**真的 cid**」（cid 传 0 服务端会回空列表，与「没有字幕」同形，所以判据落到参数值上）、「cid 已在载荷里时不再多问一次 `view`」、「返回的必须是歌词、6 条 MV 开场对白要被滤掉」、「未登录 → 空串（确实没有）与网络失败 → null（取不到）必须分开」、「开关关闭 → 零请求」、「`sourceId` 不可解析 → 不请求也不崩」）。已实测复核（真实登录态、curl、2026-10）：同一个视频**匿名 → `subtitles=0`，登录 → `subtitles=1 lan=ai-zh`**（这也解释了最初的观察「B站的歌大多没有字幕」—— 其实**多数是登录后才有的**）；用**应用自己的 URL 形状 + 真实登录态**打真实接口 → `code:0`、`subtitles=1`、`subtitle_url=//aisubtitle.hdslb.com/…` ⇒ HTTP 层没有阻塞。已验：v3.3.1 在 API 33 模拟器上安装、冷启、无崩溃，全量 2485 用例 / 0 失败，lint 零 error。**仍未验证**：模拟器上没有 B 站登录态，所以「点开某个 MV 看到歌词上屏」这一步没有端到端跑过（修的是一个**确定性**缺陷，但只有真机实测才算闭环）；发布说明同时给出了 `adb logcat -s BiliSource` 的五种期望日志用于区分「没发请求 / 没字幕 / 判定为非歌词」。

## v3.4.0-gpl — 2026-10-04

versionCode **62**，全量单测 **2538 用例 / 0 失败 / 191 个测试类**，`lintDebug` 零 error。① **全仓库品牌改名**（网易云 → `ncm`，QQ 音乐 → `qm`），含代码、注释、文档、release 说明，共 **621 个文件 / 6348 处**；一条红线守住了：`MusicSource` 里的 `"netease"` / `"qqmusic"` 是**落盘契约**（收藏库、播放队列、离线索引、搜索结果缓存里存的就是这两个字符串），改掉它们**不会报错**、只会让所有老数据认不出来（收藏清空、队列失效、离线失效），所以本次只动**展示字样**、两个取值一个字节未改，每一轮都用 `grep -c '"netease"' MusicSource.kt` 前后对比自证（恒为 1）并额外做了 **264 条字符串字面量逐条比对（0 处变化）**；一处边界要知道：搜索页的「网易云古典榜 / 网易云电音榜」这类**榜单名称**来自服务端接口（`/eapi/toplist`），客户端改名改不了服务端下发的内容。② **专辑页音源角标 + 筛选**：专辑卡片与专辑详情显示音源角标（与搜索结果页同一套样式与文案），专辑列表支持「全部 / 只看 ncm / 只看 qm」筛选，筛选档**常驻**、不会因为筛完是空列表就一起消失（否则没有路径点回「全部」）；技术发现是收藏专辑**不能**用 `albumId` 反推音源 —— 收藏这一侧存的是**服务端给的裸数字 albumID**，两源编号量级相同（陈奕迅《What's Going On...?》：QQ `22276` vs ncm `6451`），没有任何标志位可区分，拿它反推会把 qm 专辑说成 ncm，所以改用 `mid`（albumMID 只可能来自 QQ）+ 标志位判定，**判不了时角标返回 null ⇒ 不画角标、不显示「未知」、绝不回落成 ncm**（筛选里未知源只在「全部」档出现），并如实说明目前**没有任何代码路径能把 QQ 专辑写进收藏表**、所以真机上每张收藏专辑都会显示 `ncm`、「只看 qm」今天必然为空（功能**正确但前瞻**）。③ 修掉的真实缺陷：`playSongItem` 在队列装配失败时会走 `if (idx >= 0) playFromQueue(idx)` 的**静默 return** —— 这是整条链上**唯一**「点了什么都不发生、连 `playSong` 日志都不打」的分支（抽成纯函数 `QueueKeys.planPlayItem`，15 例单测，兜底成「追加队尾并播它」+ warning 日志），另给两处**以前完全静默**的结果丢弃加了日志（`fetch result DISCARDED (superseded)`、`preload result DROPPED (stale, no takeover)`）；`ConnectionWarmup` **从未预热到业务真正用的连接**（两个缺陷缺一不可：它自己 `build()` 了一个 client ⇒ 自有连接池，而业务走 `plainClient`（eapi，含取链）与 `restClient`（REST，含歌词）；而且光共享池子还不够 —— OkHttp 的 `Address` 比较含 `sslSocketFactory`/`certificatePinner`，而 `build()` 会给每个 client 各造一份 ⇒ 两个各自 build 的 client `Address` 永不相等），另外预热原来排在 8s 预算的首页预取**之后**、最晚冷启动后 8 秒才跑；修后同口径实测（真实 host、取链那条通、n=5）业务请求「真的重连」**5/5 → 0/5**、`conn+queue` 中位数 **139 ms → 1 ms**，设备侧这笔代价的量级是 **148~205 ms/host** —— 但如实说：**这条缺陷是 v3.1.0 时代就存在的、不是 v3.3.0 的回归**，「冷启动性能」假设**没有得到数据支持**（冷启动本身只有 1271 ms，而这笔建连代价不是冷启动独有：连接池空闲 5 分钟后每次 host 首通都要再付一次）；B 站视频轨歌词取不到（v3.3.0 引入、本版修正，补齐 cid 并用 8 条端到端测试钉住「请求到底发出去了没有」）；以及歌词一行多时间戳被截断、无缝接续的歌进不了离线兜底、「有片段」被当成「能从头播」、账号持久性改为轮询 cookie（原来是等 `onPageFinished`，在 hash 路由 SPA 上经常不触发）。④ **未确认 / 未解决（请不要当成已修好）**：用户报的「点其他歌不切换」**未定位、未复现**（模拟器上 9/9 连点实测每次都 `playSong` + `Playing:` 都在、`media_session` 元数据每次跟着换），发布说明明确「**我没有编一个看起来合理的根因**」，只修掉了上面那条静默分支；用户报的「歌词刷不出来 / 等好久」**没有解释、没有修**（真机实测歌词是持久缓存命中 0~1 ms，更可能的机制是 AMLL/TTML 镜像探测 `AmllTtml: 无此歌词 code=404` 出现在请求后 **+2.6 s**、是一次大概率可跳过的串行等待，未量化）；**波形抖动这一版不为它背书**（作者在这个组件上连续失败过 6 次、判据的测量口径错过三次、最后把 v3.3.0 的改动**整体回退**到 v3.2.4，本版又有一轮改动但没有在真机上量过「逐帧可见位移」）。⑤ 顺带发现（未修）：冷启动时每个收藏库端点被**发了两遍**（`user/playlist`、`playlist/detail`、`song/detail`、`album/sublist` 各 2 次，其中两次 `playlist/detail` 的 TTFB 分别是 **1020 ms** 与 **891 ms**）⇒ **每次冷启动约 2.7 秒的重复网络**。验收记录：API 33 模拟器安装 release 包**冷启 724 ms**、无崩溃、无 E 级日志；逐项确认库页 4 个 tab、离线空态文案、播放统计页、设置页「后台运行」两态回显（与 `dumpsys deviceidle whitelist` 真实状态一致）；R8 mapping 已归档。

## v3.4.1-gpl — 2026-10-04

patch 版、只修一个 P0，versionCode **63**，全量单测 **2556 用例 / 0 失败 / 192 个测试类**；用户反馈「波形条会**尖端变平滑再变回去**」并确认「就是 v3.4.0」—— 发布说明明确这一条 v3.4.0 **确实没修**，它修的是另一条（横向顿-冲），两者是**独立缺陷**。根因是**相位被用错了地方**：旧写法 `val v = window[i] + (window[i + 1] - window[i]) * phase` 看起来像「在相邻两格之间平滑滚动」，但它在数学上是**把两个相邻时刻的信号线性混合** —— **时域模糊，不是平移**；相位描述的是**位置**，却被拿去插**取值**。同口径实测（一段带尖峰的幅度、扫 12 个相位，判据 = 峰尖度）：值插值（旧）在相位 0.167 / 0.250 / 0.667 / 0.750 处分别给出 **0.0068 / 0.0034 / 0.0337 / 0.0339**（相位 0.000 的基准是 0.0191），**波动 90%**，摆动周期正好是柱间隔（约 100ms）—— 那就是用户看到的「尖端变圆、再变尖」；几何平移（新）在所有相位恒为 0.0191，**波动 0%**。修法：取值**直接取整格**（形状完全保真，不做任何时域混合），亚格相位交给 **x 平移** —— 复用渲染层早就有的 `xShift` 参数（渐变色流动用的就是它），x 范围多延伸一格补上左移露出的缺口，**不需要多采历史**；用户最初的提议「只在左右两端做平滑、中间写死」被实测否决 —— 那会让画面退回 **10Hz 整格跳变**，抖动率从 **57.8% 升到 166.9%**、单帧跳变 **100px**，比现状更抖，本修法**同时**做到形状保真与平滑滑动（逐帧位移仍是 0.167 格 ≈ 16.7px）。新增长期守卫：`位置平移的峰尖度不随相位变化`（要求波动 = 0%）与 `值插值确实会让峰尖度随相位摆动`（要求 > 30%）互为对照 —— 若有人把生产路径改回值插值，第一条会红，第二条记录「为什么不能改回去」。与 v3.4.0 那条的区别（发布说明专门列了对照表，避免混淆）：v3.4.0 修的现象是「画面顿一下再冲一下」、层次是**位移**、根因是「柱间隔在 UI 消费处倒推、被 vsync 量化 ⇒ 永不收敛 ⇒ 相位撞上限幅停住」；本条修的现象是「尖端变圆再变尖」、层次是**形状**、根因是「相位拿去插取值 ⇒ 时域模糊」，两者都会表现为「抖」但机制与修法完全不同。验证：API 33 模拟器 release 包装机**冷启 815 ms**、无崩溃，实际播放一首歌后波形绘制失败计数（`droppedCurveFrames`）为 **0**。**未验证**：**没有做视觉确认**（量的是 `heights[]` 与位移序列，不是看画面，最终仍需肉眼 smoke test —— 作者自述「我在这块组件上已经错过 6 次」，所以不把「仿真/单测绿灯」当成「你看到的抖动消失了」）；120Hz 未验证（环境没有高刷设备，模拟器 `fps=60.000004`，新公式里不存在与刷新率挂钩的阈值但这是推理不是实测）；模拟器用 SwiftShader 软件渲染、其帧时间不可作为真机结论。

## v3.4.2-gpl — 2026-10-04

**紧急修复 v3.4.1 的播放闪退**，versionCode **64**，全量单测 **2556 用例 / 0 失败**，发布说明开篇即写「这个闪退是我造成的」「如果你已经装了 v3.4.1，请尽快换成本版」。两个错误叠在一起：① **越界写 ⇒ 崩溃** —— v3.4.1 为补「位置平移后右边缘露出的缺口」写了 `heights[total] = heights[total - 1]` 与 `peaks[total] = peaks[total - 1]`，而三个数组的容量当时**不一致**（`total = barCount × 3 = 84`）：`heights` / `tangents` 容量是 `pointCount = 84`（够），**`peaks` 只有 `barCount = 28`**（需要 84，不够）⇒ `ArrayIndexOutOfBoundsException`；而且**只在三泳道 + 真的在出声时才走到**，所以「冷启不崩」完全不能说明问题。② **容量被静默夹掉**（修完错误一才暴露）—— 渲染函数会 `val n = minOf(count, heights.size, tangents.size)` 把点数**静默夹到数组容量**，所以即使把三个数组都改成 84、传 `count = 85`，那个延伸点也**根本画不出来**，会得到一个「看起来修好了、其实右边缘缺口还在」的版本；正确容量是 `pointCount + 1`。修法：新增 `geomCount = pointCount + 1`，三个几何数组一律取它，并在声明处写明「凡与 `heights` 同下标的数组，容量必须取 `geomCount`」；延伸前**显式检查**三个数组都容得下，容不下就**不延伸**（少画最右一格，画面几乎无差别）、绘制点数跟着走 —— **渲染层的失误绝不该升级成崩溃**。发布说明把「流程漏洞」看得比 bug 本身更值得记：上一版明确写了「未做视觉确认」，但**没有把「播放一次」当成必做验收步骤**，而离线构建 + 冷启无崩溃**不足以**证明渲染路径没问题（这次的越界只在播放时触发，而 2556 个单测全绿：`AudioVisualizer` 是 `DrawScope` 渲染代码、没有单测，`pointCount : barCount = 3 : 1` 这个比例也没有任何用例覆盖）⇒ 已改进为「**涉及渲染路径的改动，验收清单里必须包含『实际播放一首歌并观察』**」。已验证：全量单测 2556 / 0 失败、`assembleRelease` 通过、API 33 模拟器装机**冷启 786 ms**、无崩溃、**实际播放一首歌 37 秒以上无崩溃**、波形绘制失败计数 `droppedCurveFrames` 为 **0**。**没做到**：仍然没有可视化确认 —— 波形只在**横屏大屏 / 平板宽屏**的播放器左栏挂载（`AudioVisualizerSlot` 的 KDoc 写明那是唯一落点），而本环境的模拟器是 1080×2340 手机尺寸、应用对它锁竖屏 ⇒ **这条渲染路径在本环境根本跑不到**，所以本版的依据是「错误一是确定性越界（算术即可判定已消除）、错误二由 `minOf` 的语义直接推出（已改为 `geomCount`）」，**不是「跑过了所以没问题」**。v3.4.1 的波形形状修复**仍然生效**并保留（相位从插值取值改成几何平移，峰尖度波动 90% → 0%），而且修容量时把那条修复真正做完整了（延伸点现在能画出来了）⇒ 平板 / 横屏上应该同时得到「尖端不再变圆变尖 + 右边缘没有缺口」。

## v3.4.3-gpl — 2026-10-04

patch 版、只修一条波形回归，versionCode **65**，全量单测 **2564 用例 / 0 失败 / 194 个测试类**；用户这次给了 **146fps 的横屏录像**（2378×1080），逐帧量后定位到一条**在三泳道改造里造成的回归**：**三泳道分支从未走过起音 / 回落** —— v3.2.2 把三泳道的几何取值接到了 `lowTargets/midTargets/highTargets`（那是**原始**窗口，逐格等于音频缓冲值），而 v1.8.1 就有的 **22ms 起音 / 130ms 回落只作用在 `bars[]` 上**，并且只有**单条曲线**分支读它（`sqrt(bars[i])`）⇒ 三泳道把整条弹道绕过去了。后果：每格的高度是**瞬时赋值**（涨是硬跳、落也是硬跳，而柱间隔是 82.6ms ⇒ **12.1Hz 的阶梯**），画在色带顶边上的圆点（用户说的「小球」）在它整个可见寿命里**高度恒定**、过一格换一个值 ⇒「没有弹起来的感觉」，而「一口一口拼上去 / 吃回去」正是这种瞬时涨落。修法：新增三条**画面值窗口**（`lowBars/midBars/highBars`），它们与原始窗口**逐格同步平移**，在平移后的坐标系里做**同一套** 22ms 起音 / 130ms 回落，输出改为**画面值**（原始窗口保留，所以「改前」仍然可测）；平移与平滑**刻意分开**，这样 v3.4.1 修掉的「时域模糊」（把相邻两格的值混合）不会回来 —— **形状仍是刚性平移**、不会重新引入尖端变形。改前 / 改后（同一把尺子 = ring 自己输出的画面值窗口；工况 **146.2fps / 82.6ms 柱**）：新柱落点达到新值 90% 所需帧数 **1 帧（硬跳）→ 8 帧**；进柱后第一帧的格内变化（整格落差 0.9）**0.9（100%）→ 0.240（26.7%）**；回落到 1/e 从 1 帧变成 **≥80ms**；60Hz 与 146.2Hz 同一条曲线最大差 **0.0028**（与刷新率无关）。同时**推翻了两个自己的假设**（如实记录）：①「帧率不够高」**不是掉帧** —— 146.2fps 采集下 1421 个帧间里只有 **17 个（1.2%）**像素几乎不变，如果应用只跑 60Hz，146fps 采集应该出现约 **59%** 的重复帧、120Hz 约 18%，实测 1.2% ⇒ 应用几乎每个采集帧都在出图，此前用 30fps 那份录像量到的「只走一半」是**采样混叠伪影**、不是真实缺陷（作者明确更正了自己的判断）；②「往回拖动」**没能证实也没能修** —— 模型的到达帧位移 = `名义 + (L_next − L_prev)/T` 恒 ≥ 0、录像里倒退帧也是 0，两个独立估计器在到达帧上结论不一致，最后几秒色带塌成 **~2px 平线**、录音 RMS 掉到 **−54dB**，「真的冻住」与「平线本来就没东西可跟」分不开，这三条都如实记为未解决。另有一个原本准备发布的「排帧门」实验经独立评估后**建议不要用并被否掉**（前提不成立：`consumePending()` 每根柱都会置 `changed=true`、安静段退化成 12.1Hz 阶跃、不可能无限冻住；录像显示没有掉帧，安静段多排帧**不可能**提高交付帧率、只会多烧 GPU；而本次修复已覆盖它的动机）。**未验证**：① **没有视觉验证**（环境无法渲染这个 Composable，「弹起感是否真的回来了」只有数字、没有眼睛，数值方向是对的但**观感必须由用户确认**）；② 到达帧的**周期位移不匀**未修；③ 「最后几秒冻住」未证实；④ 一处代码疑点未定位（`frameClockMs += dtForPhase.toLong()` 看着该用四舍五入，`dtMs` 是 6.84ms、向下取整会让帧时钟比 `uptimeMillis()` 慢 4–12%，但改成四舍五入后项目自己的两条判据同时变红（最大步 5.88× 名义、相位停在顶棚 478/1080 帧）⇒ 说明向下取整现在在替某处系统性偏差打掩护，偏差定位前不要动这一行）；⑤ 小球在**单条曲线降级路径**下的行为未量（本次只覆盖三泳道 = 生产路径）。复现材料在 `.scratch/wf-measure/FINDINGS.md` 与同目录脚本（`zncc.py` / `sub.py` / `unamb.py` / `beads.py`）。

## v3.4.4-gpl — 2026-10-04

versionCode **66**，全量单测 **2604 用例 / 0 失败 / 198 个测试类**，`lintDebug` BUILD SUCCESSFUL，按用户定的两处观感改；① **小球：从「匀速下落 + 落地黏住」改成牛顿落体 + 弹性碰撞** —— 改前是 `PEAK_FALL_PER_SECOND = 0.9f`（匀速下落，恒定速度、不是重力）加 `if (fallen < bar) fallen = bar`（落到柱高就停、永不反弹），所以弹不起来；现在是 `v ← v − g·dt`（重力 **g = 32 /s²**，由「满幅下落 250ms」反解：`2×1.0 / 0.25² = 32`）与柱顶作为地面的弹性碰撞 `v ← −e·v`（恢复系数 **e = 0.45**）。e = 0.45 的读法是：每次碰撞保留 45% 的速度 ⇒ **顶点高度剩 e² = 20%**，第一次反弹是落差的 20%、第二次 4%、第三次 0.8%，**三次内收敛**，既有「弹」的感觉又不会在柱顶上永远振铃（`e → 1` 就是用户说的「抖动」）。实测：落体加速度中位数 **+0.00 /s² → −32.00 /s²**，自由落体帧占比 **0% → 100%**，贴地反弹次数 **0 → 85**，一次滞空 **126 帧（0.86 秒，慢飘）→ 27 帧（0.18 秒，短促起落）**；顶点按用户指定的 **0.2**，实测 **0.19999999**，并加了看门狗测试 `顶起目标的实测顶点接近用户要求的零点二`（断言跑出来的顶点 ±0.02 而不是常量，这样以后谁改常量、观感变了测试会立刻红）。② **短横与圆点错开**（用户选的方案）：改前两者**共用同一个 `ballHalf`** —— 圆点圆心是 `centerY − ballHalf − r`，短横矩形是 `[centerY − peakHalf − cap, centerY − peakHalf]` 而 `peakHalf = ballHalf`，短横正好落在圆点的半径范围内 ⇒ **被完全遮住**，于是 `peaks` + `dots` 都开的档位上那条粉色虚线变成「一串小球」；推导出不重叠条件 `peakHalf ≥ ballHalf + 2r`，抬升量取 **`2r + cap`**（再 +cap 是让两者之间留出**自身厚度**那么大的空隙，而不是「刚好贴着」——贴着在低分辨率屏上仍会读成一坨），并且错开量与柱高**无关**（有不变式测试断言，若随柱高缩放则高柱上又会重叠、等于没修），`separate = false` 时逐值退化成旧行为供 A/B 与「为什么不能改回去」的对照测试。流程记录（如实）：第一版把抬升量写成 `r + cap`（**少算一个半径**），测试当场抓住（半高 0 处空隙 = **−1.8**，即重叠），这条几何很容易差一个半径、已在代码注释和测试里都留了记录。物理判据可独立复算：自由落体 `t=0.1s` 仿真 **0.8384** vs `½gt² = 0.84` ✓；反弹 **−2.0 → +0.9144**（期望 0.9）✓；4000 帧随机地面**最大穿透 0.0** ✓。新增 `BandBallisticsTest`（物理）、`BandMarkerGeometryTest`（错开几何）、`WaveformBallisticsAbTest`（改前/改后同口径对照）。**未验证**：① **没有视觉验证**（无法在本环境渲染这个 Composable —— 波形只在横屏大屏 / 平板宽屏挂载，模拟器对手机尺寸锁竖屏）⇒「**弹起感是否自然**」「**错开之后好不好看**」**只有数字、没有眼睛**，必须由用户真机确认；② 上一版留下的两条**未解决项原样保留**（到达帧的周期间位移不匀；`frameClockMs += dtForPhase.toLong()` 的取整疑点 —— 有人改成四舍五入后项目自己的两条判据立刻变红（最大步 5.88× 名义、相位停顶棚 478/1080 帧）⇒ **向下取整正在替某处未定位的系统偏差打掩护**，已在原位留注释警告）；③ 小球在**单条曲线降级路径**下的行为未量（本次只覆盖三泳道 = 生产路径）。

## v3.4.5-gpl — 2026-10-05

patch 版、**纯修复无新功能**，versionCode **67**，全量 JVM 单测 **2620 用例 / 0 失败 / 199 个测试类**，`lintDebug` 零 error，`assembleRelease` 成功后用 `aapt2` 复核 `versionCode='67' versionName='3.4.5-gpl'`，R8 mapping 已归档；三条改动里有两条来自对上游 `GuitaristRin/Ncrust` **124 个落后 commit** 的分诊。① **P0 · B 站曲目的收藏与播放上报被发给了网易云**（这条是本次分诊上游时在**本仓库自己的代码里**查出来的，**上游没有对应 commit**）：现象是用 B 站音源播歌、点收藏（或心形按钮）会往网易云的 `/eapi/radio/like` 发一条 `trackId=2305843009213817408` 这样的请求，自然播完时还会把同一个 id 当 `id` 发进网易云的 webLog；根因是 B 站曲目 id 是 `BILI_ID_FLAG or auid`（**bit61 置位、bit62 清零**），而 v2.5.5 / v2.6.0 立的两道跨源闸门判据都是**负向**的「`id > 0` 且**不是** QQ 合成 id」—— 写闸门时只有两个音源，「不是 QQ」恰好等价于「是 ncm」，而 **B 站音源是两天后（v3.1.0）才进来的**，没人知道还有第二处要同步改，于是 B 站 id 一路放行（两条可达路径都实测确认过调用链：搜索页「加入曲库」对三源聚合结果一视同仁、全屏播放器的心形按钮存的是正在播的那首；`PlayReporter` 走 `ReportGate.blockReason(NETEASE_WEBLOG, …)`、判据同样是 `!isQq`）。修法是把判据从「**不是 QQ**」改成「**是 ncm**」（正向白名单 `fun isNeteaseId(id: Long): Boolean = id > 0L && sourceOfId(id) == MusicSource.NETEASE`），用正向而不是「排除 QQ 再排除 B 站」是因为**下一个音源进来时它默认被挡住**而不是默认放行 —— 后者正是这次漏掉 B 站的机制；两条链路（上报 + 写接口）都改为委托这一个谓词，单测用穷举钉住它们不会分叉。配套两处诚实性修正：契约从「**恰好**被一个目标接受」改为「**至多**被一个目标接受」（B 站没有上报目标，所以两个方向都拒绝 —— 上报本就无处可去，丢掉才是对的）；拦截计数新增「B站→ncm」独立分栏（不并进 QQ 那栏，否则下一个看日志的人会把 B 站的量当成 QQ 的存量），老快照缺这个 key 时归零、不崩；**反证过**：把谓词临时改回旧的负向判据，其中 **5 条用例变红**，不是假防线。② **收藏链路三处**（移植上游 `de193ff` 与 `6b5b470` 读端；前两处的代码在本仓库里与分叉点（上游 v1.3.1）**逐字节相同**、从未被本地改过）：**读端取错了歌单** —— `getLikedPlaylistId` 取「**第一个** `specialType != 0`」当红心歌单，这个谓词**不唯一**，账号里只要还有别的特殊歌单且排在前面，读端拿到的 `trackIds` 就与 like 的**写入目标**（服务端固定的红心歌单）不是同一个；本仓库的后果比上游记的「收藏后隔天消失」更脏 —— 收藏库是**只加不减**的（云端只负责追加），所以错歌单的 id 会被当成「云端有、本地没有」而**追加进本地收藏**，把别的歌单的歌**导入**「我的收藏」，同时 `liked_ids` 底表、收藏计数、「播放全部」全部以错歌单为准；改为三级精确兜底（抽成纯函数、JVM 可单测）：**名称**（含「我喜欢的音乐」或「喜欢的音乐」）→ `specialType == 5` → 任意特殊歌单，名称最可靠因为服务端固定的那个名字**用户改不了**；**`like` 的 `time` 不是时间戳、通道也换了** —— `likeSong` 把 `time` 当 Unix 秒级时间戳发（`System.currentTimeMillis()/1000` ≈ 1.7e9），而官方/参考实现固定为**试听秒数 `3`**，主通道原本也只有 eapi 客户端协议；现在主通道走 weapi `/api/radio/like`（`time=3`），非 200（含风控 `-460`）才回退 eapi、回退同样用 `time=3`，并补上 eapi 路径的脱敏可观测化（HTTP 状态 / 业务码 / 耗时，**不记录** Cookie 与 CSRF）；这条**不会让歌从列表里消失**（只加不减挡住了那个可见症状），它修的是「这条 like 有没有真正落到云端」—— 没落地 ⇒ 换机/重装/清数据后丢失、官方客户端与网页看不到、也不喂推荐；**读失败不再清空「我喜欢的音乐」底表** —— `getLikedTrackIds` 把三种语义压进同一个 `emptyList()`（服务端**权威确认收藏为空** / 业务码非 200 / 结构异常），调用方无法区分，于是后两者会覆盖底表**并落盘**（一次抖动就让收藏页表头显示「0 首」、分页变空，且**重启后仍然是空**，直到下一次成功刷新；收藏单曲本体不会丢，只加不减保住了），改为显式 `Success / Failure` 并**显式校验业务码**（旧实现从不看 `code`，所以 `-460` / 未登录都长成「收藏为空」），只在 `Success` 时写底表、`Failure` 保留旧值**且不触发落盘**；同时**保留**了本仓库自有的截断补齐逻辑（`trackCount` 校验 + 分页补齐）而没有整文件套上游版本（上游那个 commit 不含这段），也**没有拿**上游那套「云端权威才覆盖本地」的覆盖语义（那会把只加不减换回「云端为真源」、复活 v2.6.0 修掉的「QQ 曲目加入库后刷新消失」）。③ `check.sh` **移出源码目录**：它随早年多语言提交误入库、落在 `app/src/main/java` 的 Kotlin 源码树里，且 `BASE_DIR` 硬编码了**另一台开发机**的绝对路径（`/home/rain/…`）、换机即失效；现已移到 `scripts/`、改为按脚本自身位置推导仓库根（任何机器克隆后直接 `bash scripts/check.sh` 即可，已实跑验证）。**未验证项（如实记录）**：① **真机未验证**（本版全部改动是纯逻辑与协议参数），`like` 改 weapi 后**能否真正落到云端**只有在真机 + 有效登录态下才能确认（上游把「服务端先接受、例行审核再回滚」写在 commit message 里，那是**服务端侧推断**，本次没有做任何网络请求去验证、也无法给出触发概率）；② **红心歌单缺陷的触发率未测**（取决于真实账号的 `/eapi/user/playlist` 里是否存在「另一个 `specialType != 0` 且排在红心歌单之前」的歌单，代码事实确定、触发概率不是）；③ **B 站闸门缺陷的实际发生次数未知**（修复前没有埋点，无法回溯有多少条 B 站 id 曾经发出去过；修复后新计数只在本地私有目录累加、**绝不上报**）。有意跳过的：上游的「分享歌曲链接 + 外部链接直达」（照抄会产生**错误链接**，因为本仓库的 QQ/B 站 id 带 `2^62`/`2^61` 标志位）与上游的播放会话信封（本仓库不在那个风险路径上，已用真实 release `mapping.txt` 验证 `SongItem` 与 `TypeToken` 子类都没被改名）。

## v3.4.6-gpl — 2026-10-06

patch 版（纯修复与观感调整、无新功能，不改持久化结构、不改包名与签名，可直接覆盖安装 v3.4.5），versionCode **68**，全量单测 **2641 用例 / 0 失败 / 200 个测试类**，`lintDebug` 零 error，`aapt2` 复核 `versionCode='68' versionName='3.4.6-gpl'`；按用户三条反馈（小球、短横、竖屏顶满）加一条要求（播放码率）改，其中小球那条查下去是**三处问题叠在一起**、没有一处是「参数没调好」；① **小球被焊死在柱顶上** —— 旧代码在「静止在地面上」那一支里**无条件** `位置 = 地面; 速度 = 0`，柱子怎么动小球就怎么平移；物理上柱顶只能**推**小球、不能**拉**它，地面下落得比自由落体快时小球必须留在原处开始下落，现在多了「脱离地面」这一支（地面上升得够快 ⇒ 被顶起；地面下落得够快 ⇒ 脱离、走自由落体；地面几乎不动 ⇒ 被托着走，保住「能停住 / 不空烧帧」两条契约）。② **碰撞时机错了** —— 旧写法是「穿进地面之后把位置夹回来」，每帧补 `½·g·穿透深度` 而每跳只损失 `e²`，于是存在一个**稳定极限环**：小球在柱顶上永远微跳、永不停止（实测该停在 0.4，实际 600 帧都还在 `0.4006 ± 0.006` 之间循环），旧参数 `e=0.45` 只是**刚好**把这个环压到「看不见」的阈值以下才没暴露 —— 也就是说「能停住」一直是靠调参数凑出来的、不是算法保证的；现在改成解析求出**接触时刻**、碰撞发生在地面**上**，就没有瞬移、也不再有额外能量，顺带轨迹对帧时间**精确**（实测 30 / 60 / 90 / 120 / 146Hz 分别在 52 / 103 / 154 / 205 / 250 帧静止，物理时长都是 **~1.72 秒**，真正与刷新率无关），能不能停住由「反弹顶点是否低于阈值」这条真判据决定、与 `e` 取值解耦。③ **参数按正确的口径重标定** —— 旧的 `g = 32` 是按「满幅 1.0 落到 0 用 250ms」反解的，但**那个口径测错了对象**（小球日常只有一个顶点 0.2 的行程，按 32 算只有 **112ms ≈ 6.7 帧**，一帧走 4.6% 的画幅，肉眼读到的就是「跳了一下」），现在按**顶点行程的滞空时间**定标：`g` **32 → 10**（顶点 0.2 的上升段 112ms → **200ms**）、`e` **0.45 → 0.7**，后继顶点（从 0.2 起跳）从 0.040 / 0.008 / 0.0016 变成 0.098 / 0.048 / 0.024 / 0.011 / 0.006，按 2% 满幅的感知门槛**看得见的弹跳次数 1 次 → 3 次**，整串收敛时间 ~0.45s → **~0.82s**；用户定的**顶点 0.2 没有改**，单测仍断言「实测顶点 = 0.2」。④ **短横从「小球的影子」改成真正的峰值保持** —— 它自己的代码注释一直写着它是「**这一格曾经到过的最高点**」，但实现是 `小球位置 + 固定偏移`，所以它和小球**永远同步移动**、只是一条被抬高的影子（这正是用户说的「它和小短线是一样的」）；现在补上那份状态：短横记住这一格到过的最高点，并按 **0.5/秒**缓慢回落（满幅回落用 2 秒 ≈ 20 根柱），于是小球在下面弹、短横压着它到过的最高处慢慢下来，小球弹回接近最高点时由既有的错开量兜住不重叠。⑤ **竖屏「很容易顶满」** —— 全链唯一的显示增益是三泳道的 `[2.6, 3.5, 6.6]`（低/中/高），它让**高频带在输入 0.152 就饱和**，而实测高频 RMS 的 **p95 = 0.137、max = 0.228** ⇒ 高峰必然撞到 1.0、柱顶与它上面的光点/短横一起贴死在画布上沿，「顶满」是常态而不是极端情况；新增一个**振幅余量 0.88**，只作用于「归一化值 → 像素振幅」这一步（4 处），`centerY`、曲线控制点、横向几何仍用满幅（不动归一化值域、不动物理、不动泳道增益标定、不动背景带高度），取值依据是最坏情况（小球顶到 1.0、短横再抬 `2×光点半径 + 短横厚度`）在 120dp 的竖屏背景带上要求 `f ≤ 0.91`、取 0.88 留出约 7dp 余量。⑥ **音质标签旁显示实际播放码率**（用户要求）—— 取链侧本来就解析了码率（单位 bit/s），只是**一直只进诊断日志**，现在复用「实际在播音质」那条既有链路推给 UI、没有新造平行状态（换歌、整链取链失败、离线缓存兜底三处一律置 0）；**拿不到就不显示，绝不显示 `0kbps`**（那串字符会被当成一次测量结果读，写一个假的比不写更糟；走这条的路径不少：离线缓存、B 站音频区、取链失败、不带码率字段的老缓存条目），**向下取整而不是四舍五入**（判据里 `≥ 1,400,000` 才算高解析，而 1,399,600 四舍五入会写成 `1400kbps` —— 数字看起来够到高解析、标签却写「无损」，同一行自相矛盾；整除写成 `1399kbps` 就一致了），码率排在「档位名 → 状态角标」**之后**（宽度不够时最后声明的先被省略号挤掉，而「已降级 / 无权限 / 该曲无此档位」那几个诚实角标不能被一个可选的数字挤掉），`Strings` 与 8 个语言文件**一个字节未动**；附带修掉一个既有缺陷 —— B 站音频区那条响应里的 `size` 是**文件字节数**（实测 `10374528` = 一个 10MB 的 m4a），旧代码却把它读成 bit/s ⇒ 界面会显示 `10374kbps`、档位判定里还会被读成「5 Mbps 以上的母带级文件」，那条响应里确实**没有码率字段**、所以如实填「未知」（影响面已核：容器默认是 `m4a`，而档位判定只认 `mp4/flac/mp3` ⇒ 旧值对档位角标无影响，只是会显示一个假数字；B 站 DASH 那条路用的是真带宽、不受影响）。**未验证项（如实记录）**：① **观感只能在真机上看** —— 小球弹跳、短横保持、振幅余量这三条都是**观感**改动，本版**没有真机 / 截图验证**、只跑了编译与 JVM 单测（物理量有单测钉住，但「好不好看」必须用户自己看）；② **横屏波形条的短横仍可能越出上沿**（32~56dp 的窄带按同一条余量公式要求 `f ≤ 0.86 / 0.76`，而本次取 0.88 是为 120dp 的竖屏背景带定的；彻底不越界要上 `clipToBounds`，属另一个改动、本次没做）；③ **宽屏控制条的音质片宽度预算没调**（加上码率后窄条（平板竖屏 352dp）尾部可能被省略号截掉，没调大那个常量是因为调大会让「手机竖屏 360dp 也放得下」的既有单测翻红）；④ **QQ 音源会显示「档位定义值」**（如 `320kbps`），那是档位名本身就等于码率、不是实测，FLAC 档位返回 0 ⇒ 不显示；⑤ B 站音频区的码率一律不显示（响应里确实没有这个字段）。另外**反证过**关键修复：把小球判据临时改回旧写法，「脱离地面」那条用例会红；码率与档位判据的同向性也有专门用例钉着。

## v3.4.7-gpl — 2026-10-06

patch 版、只修三泳道波形的横向滚动（不改持久化结构、不改包名与签名，可直接覆盖安装 v3.4.6），versionCode **69**，全量 JVM 单测 **2645 用例 / 0 失败 / 201 个测试类**（v3.4.6 是 2641 / 200），`lintDebug` 零 error，`aapt2` 复核 `versionCode='69' versionName='3.4.7-gpl'`；症状（用户给的探针数据，发布说明原样记下）：相位每 5 帧走 `0.206 × 5`、第 6 帧被覆盖回 0（`sinceBarMs` 只在 `{0.00, 41.18}` 两个值之间跳），逐帧位移不匀（每帧 `0.206` 格、第 6 帧一次 `1.176` 格），每次归零都让画面向右回退（`0.824 → 0.000`）。根因就是用户收窄到的那句话 —— 锚点式子 `frameClockMs − clockOffsetMs − pendingArrivalMs` **拿两个时钟相减**：`frameClockMs` 是 `WaveformRing` **自己按 `dt` 累加**出来的（`frameClockMs += dtForPhase.toLong()`，每帧截断一次），而 `pendingArrivalMs` 是音频线程用 `SystemClock.uptimeMillis()` 打的，差值里就带着累加时钟的**系统性偏慢**（60Hz 每帧丢 0.667ms ⇒ **4.0%**、120Hz 每帧丢 0.333ms ⇒ **4.0%**、146.2Hz 每帧丢 0.840ms ⇒ **12.3%**），差值单调跑负 ⇒ 相位被钉在 0 或顶棚上跳、**每一格都丢掉一帧的位移**、下一格再补回来 —— 这正是量到的 `{0.00, 41.18}` 与 `0.824 → 0.000`。上一版会把它当成「有意的补偿」，是因为 v3.4.4 留下的注释写着「把 `.toLong()` 改成四舍五入后项目自己的两条判据**同时变红**（最大步 5.88 倍名义、相位停顶棚 478/1080 帧）」；现在真相是：**那个偏差就是它自己** —— 分母（柱间隔）曾在 UI 消费处被 vsync 量化成 100/116.7/133.3ms，而帧时钟又在被截断，**两处偏差在互相抵消一部分**，谁单独改都会让另一处露出来，所以「删掉锚点」和「只改取整」都被同一批判据否掉（不是判据太严，是模型里同时存在两个错）。修法三条：① **环不再攒任何时钟** —— `frameClockMs` / `clockOffsetMs` / `pendingArrivalMs` 三个字段整个删掉；② `pump` 多收一个 `nowMs` —— 帧循环把它自己那一帧的时间戳原样传下去（`withFrameNanos` 的 `frameTimeNanos / 1e6`，它与音频线程的 `SystemClock.uptimeMillis()` **是同一个单调时钟基准**，本轮探针在真机口径上实测差值 **≤ 1ms**，就是回调延迟）；③ 相位 = `nowMs − 最后一根被消费的柱的到达时刻`，**不折回、不清零**。第③条是用户点出来的关键约束、也是本次唯一一处**判据口径**的修订：到达帧上相位 =（这一帧比那根柱晚了多少）÷ 柱间隔，本来就该是个小正数，要求它严格为 0 会把这一帧的位移丢掉（少一截、下一帧再补回来），所以新判据不是「相位不许超过 1」而是「**到达帧的位移必须 ≈ 名义步长**」；`foldScrollPhase` 与它的单测**保留**（调用方不给帧时钟时（老调用点 / 单测）仍走那条累加路径）。改前 / 改后（同一把尺子：`位移 = Δ窗口平移格 + ΔscrollPhase01()`；改前跑在 `git worktree add v3.4.6-gpl` 的**原样代码**上，脚本与改后逐字相同）：**146.2Hz / 82.6ms**（屏幕录像量到的真机工况）抖动率 **8.01% → 6.52%**、顿帧 **5 → 0**、到达帧位移 **0%~113% → 73%~118%**；**120Hz / 41.2ms**（用户报告的那台）**10.60% → 6.63%**、顿帧 0 → 0、到达帧位移 **92%~200% → 82%~120%**；**60Hz / 100ms**（S6 形态）**9.13% → 2.83%**、顿帧 **1 → 0**、到达帧位移 **0%~200% → 96%~102%** ——「到达帧位移 0%」就是用户量到的那个形状，改后它回到名义步长附近、顿帧归零、抖动率降到 **1/3**（原始日志见 `docs/verification/v3.4.7/ab-same-ruler.log`）。真机探针（API 33 模拟器 · 1080×2340 · 60.000004Hz；柱由**独立线程**按自己的节拍 push、时间戳取 `SystemClock.uptimeMillis()`（与生产里 ExoPlayer 播放线程同构），帧用 **Choreographer 的真实 vsync**）：柱间隔 100.0ms / 82.6ms / 41.2ms 的**同源抖动率**分别是 **3.30% / 3.16% / 3.34%**、同源到达帧位移 96%~109% / 89%~108% / 88%~108%、顿 / 倒退 0 / 0（累加臂抖动率分别是 9.08% / 3.27% / —），同源臂每一帧的位移都落在名义附近（含到达帧）、**没有一帧是 0**（完整输出见 `docs/verification/v3.4.7/probe-vsync-emu33.log`）。**未验证项（如实）**：① **没有真机** —— 本轮开工时原设备已从 `adb devices` 消失，探针数据全部来自 API 33 模拟器，模拟器的 vsync 是合成的、`dt` 实测 sd = 0.000ms ⇒「帧时间抖动下相位是否仍然匀速」只有 JVM 仿真的支持、**没有真机证据**；② **没有肉眼观感验证**（本环境无法渲染这条波形，它只在横屏大屏 / 平板宽屏挂载，「抽搐是否消失、顺不顺」最终要靠用户看）；③ **release 包没有做帧时间测量**（纯逻辑改动，没有新增逐帧分配与绘制，但不声称任何 release 包帧时间结论）；④ 相位在「柱子迟到」时**仍会短暂停在 1.0 顶棚**（等到下一根柱到达）—— 这是诚实的「等待」而不是缺陷，JVM 仿真理想时间线上出现 0~2% 的帧，旧模型是 0（因为它把相位清零、代价是丢位移），真机上这个比例取决于音频回调的抖动、**未测**；⑤ **只有三泳道这一条渲染路径是改到的**，单条曲线降级路径不读相位（它走屏幕坐标系的平滑），行为未变、也未复测；发布说明另记与上一轮「不发新包」决定的关系：上一轮把波形回退到 v3.4.6、不发新包，理由是「剩下预算不足以把第四个模型做完并用探针验证」，这个判断在当时是对的（**前三个模型确实都不成立**，而不是实现没调好）；本版把第四个模型做完，并补上了两样上一轮缺的东西 —— **一个能判定「这一帧位移有没有被丢掉」的判据**，以及**同一把尺子下的改前基线**。

## v3.4.8-gpl — 2026-10-07

versionCode **70**、`versionName 3.4.8-gpl`。本版四件事，**没有一条改动持久化结构或包名**（可直接覆盖安装 v3.4.7，数据零迁移；`RenameGuardTest` 把这条钉死在测试里）：

① **改名：Ncrust → Arris**（建筑术语，两个面相交的那条锐棱）。显示名 / 8 个语言的 6 条品牌文案 / 图标 / README / CHANGELOG / 402 个源文件头部的 **fork 归属行**。三条边界**刻意不动**：`applicationId`（`com.takahashirinta.ncrust`，改了老用户无法覆盖安装且数据全丢）、`namespace`、以及 **24 个 SharedPreferences 文件名**（改了 = 设置 / 三家账号 cookie / 收藏 / 歌词缓存 / 离线索引全部读不到）；`NcrustWidgetProvider` 这类**类名**也保留 —— 它在 manifest 里注册，改了**桌面已放置的小组件会失效**，而这是一个纯装饰性收益换来的真实功能损失。源文件头部的 `* Ncrust —— ncm 第三方客户端` 是**上游作品名**，按 GPLv3 §5 保留；它下面那行才是本 fork 的名字。

② **新图标**：正圆唱片 + 内嵌朝右直角三角（播放）+ 圆心孔。整块字形是**一条** `fill-rule="evenodd"` 的路径 —— 「圆心孔只在三角内部才亮得起来」是它的直接推论（圆盘① + 三角② + 点③ = 奇 ⇒ 填充），所以**不能把三角右移到圆心之外**，那样点会变成偶数层而彻底消失（本版试过那一版，白圆盘上一个点都看不见）。顺带修掉一个**自 v1.0.x 就存在的真实缺陷**：`mipmap/ic_launcher` 此前**只有 `(anydpi-v26)` 一个配置**，而 `minSdk = 24` ⇒ **Android 7.0/7.1 上 launcher 解析不到图标、回落到系统默认图标**（`aapt2 dump resources` 实测）；本版补齐 5 个密度桶的 PNG 回落，并把启动窗口底色与图标底色**解耦**（两者原先共用 `@color/ic_launcher_background`，改图标会连带把 OLED 纯黑的启动底改掉、冷启动闪一下）。另补 `<monochrome>` —— Android 13+ 的主题图标此前会显示成系统给的灰底占位图。

③ **B 站大会员 Hi-Res 无损**（用户报「无论如何都播放的是 mp3 普通版本」）。根因是一行代码：`BiliParse.parseDashAudio` **只读 `dash.audio[]`**，而大会员 Hi-Res 在 **`dash.flac.audio`**（另一个字段）—— 匿名时该字段恒为 `null`，登录 + 大会员才有内容（实测 `id=30251`、`bandwidth=2247494`、`codecs=fLaC`，下载前 2 MB 用 ffprobe 解出 **flac / 96000 Hz / 2029320 bps**）。同时视频轨**完全不看请求档位**（`toResult(null)`），所以就算读到也没人用。修法是 `parseDashAudio` → `parseDashAudios`（返回全部候选）+ 纯函数 `BiliQuality.selectStream`（无损档要 FLAC、有损档**不去碰** FLAC）。顺带修掉音频区「界面写无损、耳朵听 320K」：服务端会把 `qn=3` 静默降级成 `-320k.m4a`，而旧实现回显的是**请求档位** —— 与 v2.1.4 修掉的「标签写高」是同一缺陷形状。另修一处词表事故：`"lossless" != "FLAC"` 曾让**每一次成功拿到 FLAC 都被记成一次降级**。

④ **字幕语言可选 + 两个用户参数**。实测同一个视频最多有 **60 条**语言轨，而旧实现写死「优先含 `zh` 的那条」；现在是七档可选（自动 / 简 / 繁 / 英 / 日 / 韩 / **不抓取**），「自动」跟随应用语言。「不抓取」是**真的一发不发**（在取 cid 之前返回），有单测用「请求条数 == 0」钉住。参数两个：`bilibili_quality_cap`（跟随播放音质 / 允许无损与 Hi-Res / 最高 320K / 最高 192K 省流，默认跟随 = 对既有行为零影响）与 `bilibili_prefer_flac`（默认开），二者都只影响**选择**，拿不到时仍按降级阶梯兜底并如实标「已降级」。此外修掉 `PlaybackService` 被系统单独拉起（Android Auto / 媒体按钮）时四个进程内镜像从没播种的问题 —— 那条路径上恒匿名、**恒拿不到 Hi-Res**，表现恰好就是用户报的那句。

验收：全量 JVM 单测 **2713 用例 / 0 失败**；`assembleDebug` + `assembleRelease`（R8）均通过，`aapt2 dump badging` 复核 `versionCode='70' versionName='3.4.8-gpl'`、`label='Arris'`、`mipmap/ic_launcher` 有 **6 个配置**（5 个密度桶 + anydpi-v26）、自适应图标三层齐全。**未验证**：真机播放 Hi-Res FLAC 出声（测试机施工期间从 USB 掉线）、Android Auto 路径、以及别的账号上 `dash.flac.audio` 的稳定性 —— 逐条写在 `docs/verification/v3.4.8/README.md` §四。

## v3.6.0-gpl — 2026-10-22

生日庆祝与 Tux 彩蛋（versionCode **76**）：在「用户 → 外观与动效」设置本地生日月日，生日当天进入首页时每年庆祝一次，也可随时预览；2 月 29 日在非闰年按 2 月 28 日庆祝。Tux 送来蛋糕、点燃蜡烛，点按或主动授权麦克风后吹气熄灭，随后黑场、七组彩色烟花和三句祝福。麦克风只在前台这次许愿的短窗口中使用，不保存或上传音频，关闭/后台立即释放。尊重系统与应用的减少动效设置，并提供独立彩蛋动效开关。关于页版本信息连续点击七次打开「自由听众席」，支持辅助功能操作。八种语言文案与 Tux 原作者鸣谢同步补齐。

测试版反馈修正：生日页和听众席共用测量后的标题/插画/按钮布局，插画等比适配剩余空间，小屏可滚动；底部按钮留在系统安全区域。吹气改为较短校准、较低的自适应门槛和短间断容忍，保留点按路径。实际吹气识别率与耳机路由仍待用户后续真机反馈；修正版按用户要求不再进行真机测试。

## v3.6.1-gpl — 2026-10-22

审查修复（versionCode **77**）：QQ 并发续期调用等待在飞请求提交后再检查，取链若使用了旧票，在检测到凭证版本更新后最多用新票重试一次；歌单写操作的两秒节流与 QQ 冷却窗口改用单调时间，系统时间回拨不会把等待拉长；播放上报改为累计实际 isPlaying 时间，暂停、缓冲、拖动进度和恢复位置不增加听歌时长，曲终也按真实值结算。覆盖并发/取消/登出、时间回拨、seek/恢复/重播和换音质边界。生日动画仍为 v3.6.0 版本，重构由另一项任务处理。本轮按用户要求不做真机测试。

## v3.6.2-gpl — 2026-10-22

versionCode **78**。修复搜索翻页失败后跳页：候选页成功发布才推进，失败/取消保持原页；修复本地歌单元数据与曲目分两次提交，改为一次写入及容量淘汰，失败上报并还原内存中的旧同步时间。接入维护者完成的 48 秒 HTML/SVG/CSS/JavaScript 生日动画，竖屏适配、横屏保留成片构图；许愿段等待真实吹气或点按，再继续黑场、烟花和祝福。沿用生日设置、年度去重、麦克风授权与七击原生彩蛋，关闭动效或网页加载失败时保留原生回退。资源全部离线，不在应用中播放固定 MP4。用户要求不做实机测试。

迟来的祝福：在本地生日后的第 1～7 天，若当年生日当天未打开应用且未展示过当年祝福，先显示实际迟到天数，再进入生日动画。跨年窗口按原生日年份去重；2 月 29 日沿用非闰年 2 月 28 日的规则。记录从本版开始，旧版已展示过的年度标记继续有效；不会假称能回溯未记录的历史打开行为。迟到说明可提前确认，自动停留 4.2 秒后继续；显式关闭尊重本次选择，后台打断且动画未可见时不提前消耗年度标记。

## v3.6.3-gpl — 2026-10-23

versionCode **79**。三条用户反馈的修复，均为**显示层**改动，持久化结构、包名与签名保持原样，可直接覆盖安装 v3.6.2。

① **波形条「一阵子动一下一阵子停止」**。根因不是刷新率、不是插值：真实音频链路会把**多根柱放进同一次回调**（同一个 `uptimeMillis()`），而 v3.4.7 的模型有两个隐含前提 —— 窗口一帧最多平移一格、相位按「距最后一根柱的到达时刻」算。成批到达把两个前提都破了：窗口在一帧里平移 N 格、相位只按最后一根算，下一批又要等 N 个格周期。同一份仿真（60Hz）量到 3 根/300ms 时 **8 帧位移 0.0000 + 一帧 2.00 格**、2 根/200ms 时 **3 帧 0.0000 + 一帧 1.08 格**。修法是把滚动改成**波形自己的播放队列**：① 柱间隔按批折算 —— `(最新批起点 − 最早批起点) ÷ 中间各批柱数之和`，3 根/300ms 读出 100ms/根，不再读成 300ms（按相邻两根）或 50ms（只除上一批柱数）；② 画面时间每帧只按真实帧间隔推进，跨过一个格周期才消费**一根**柱，一批 3 根在 3 个周期里被逐根取走；③ 重绘门槛从「最新一格有信号」改为「可见窗口里还有任何内容」，安静缓冲落在最右格时不再停绘 1~3 帧；④ 首帧把环里最新一屏一次填满，长卡顿（>250ms）或积压超过一屏时重建到最新，避免旧实现「一帧全消费」的一次大跳，也避免新模型把积压慢慢播导致永久滞后。改后同一份仿真：**0.16~0.17 格/帧、0 顿帧、最大步 1.0 倍名义**；新增 `WaveformScrollBatchArrivalTest`（成批到达、一帧最多一格、积压重建）并保留 v3.4.7 的相位判据（已按新模型改写为「Δ平移 + Δ相位 = dt/间隔」）。⚠️ 未做真机验证：本条的依据是 JVM 仿真与单测，实际观感仍需用户确认。

② **生日庆祝动画「直接开始闪屏」**。量化后不是周期性闪烁：4.2s 逐帧亮度 σ=0.21、|Δ|≤0.23/255，`bloom`/`blackout`/`lighting.flash` 在前 4s 都没参与。可复现的是**开屏单帧硬切**：320×568 首帧只有底色（mean 21.43）→ 次帧整幅场景（31.86），142ms 内亮度 +10.43。修法是 `#stage` 加 350ms CSS 淡入（从 WebView 的 `#08160f` 底色亮起来，不是白闪）；同时修掉 resize 的放大器 —— 旧代码每次 resize 都 `VFX.seek(0)+VFX.seek(t)`，`resetSim()` 清空 flashes 后重放会给每朵烟花再补一次 `Lighting.flash`（实测 extFlashes 0→2、整体变亮），现在 resize 去抖 120ms、尺寸未变直接返回、只 `resize()+repaint(t)` 不 seek。无头浏览器复测：opacity 350ms 内 0→1（0.17→0.49→0.78→1.0），14 个语言/尺寸组合与 puff/hold/replay/dispose 生命周期检查全绿。

③ **Tux 七击彩蛋错位 / 按钮出屏**。320×568dp（系统栏 92dp ⇒ 视口 476dp）实测：标题 153 + WAITING footer 152~176 + 旧代码的 **200dp 插画硬地板** = 505~529dp，溢出 29~53dp，「手动吹灭」掉到折线以下；同时 footer 从 12dp 长到 176dp 时，插画在同一个 layout pass 里被挤小 43%（383→219dp），标题不动 —— 这就是「错位」。修法：footer 预留高度按阶段给（Tux 彩蛋 88dp；生日 WAITING 200dp / 祝福与完成 216dp）并用 320ms 动画过渡，内容底对齐（按钮留在原地、插画让空间）；插画地板 200→**72dp**（`celebrationArtHeightPx` 纯函数 + 单测：320×568 上插画 123dp、总高恰好 476）；`CelebrationArtView` 首帧不再用「屏幕居中 400×360」兜底，未量到舞台时只画底色，消除第一次 `onGloballyPositioned` 后的整幅瞬移。⚠️ 未做真机验证（本环境无 adb 设备）：几何有单测，动画观感需用户确认。

验收：全量 JVM 单测 **2994 用例 / 0 失败 / 238 个测试类**；`assembleRelease` 通过（R8 + lintVital），`aapt2` 复核 `versionCode='79' versionName='3.6.3-gpl'`；生日页集成检查（Playwright）覆盖 320×568 / 360×640 / 390×844 / 430×932 / 844×390 / 1600×900 六档与 14 个本地化布局。**未验证**：真机波形观感、真机 WebView surface 重建（Compose Dialog inset 抖动导致的黑闪）、真机 Tux 动画观感 —— 按用户要求本轮不做真机测试。

## v3.6.4-gpl — 2026-10-23

versionCode **80**。只修生日庆祝页在 WebView 上的**成块缺画**（用户录像：右上角「关闭」稳定、字幕继续，但背景成块消失再出现）。v3.6.3 的淡入与 resize 去抖没有触及这一层。

**根因（模拟器复现 + Chromium 日志）**：生日页在应用内被 WebView 渲染时，`logcat` 持续报
`chromium: tile_manager.cc: WARNING: tile memory limits exceeded, some content may not draw`。
逐层量到 9 个 **1082×1859 的整屏合成层** + 一个 **2391×1500 的场景层**：`main.js` 给 9 个 `data-depth` SVG 组
逐帧写 CSS transform（每层都提成合成层），`lighting.js` 的两层全屏 SVG 用 `mix-blend-mode: screen`，
`finish.js` 的三层全屏 `lighten/soft-light/screen` 再叠一层，`.grain` 又是整屏。图块预算被击穿后
Chromium 丢弃部分 tile、后续帧再补 —— 就是录像里的矩形缺块。

**修法（只在应用内 `?app=1`；浏览器预览保持原效果）**：
① `main.js`：应用内**不再逐帧变换 9 个舞台层**，去掉 `will-change`；舞台静态，Tux / 蛋糕自身的 GSAP 动画、
字幕、吹气、烟花全部保留。
② `arris.css`：`#svg-env` / `#svg-scene` 所有后代与 `#lx-light` / `#lx-ember` 的
`mix-blend-mode` 改为 `normal`（渐变本身带 alpha，光感仍在，但不再为每层分配整屏混合图块）；
隐藏 `.grain` 与 `.fin-*`。
③ `finish.js`：应用内不创建三层全屏调色层。
模拟器同一份 10 秒录像：tile 警告 **120+ → 2**（两次独立复测均为 2），画面不再缺块；Tux 仍从右侧走入。
浏览器 QA（6 种尺寸 × 8 个时间点 + 14 组本地化竖屏布局）仍全绿，puff/hold/replay/dispose 生命周期不变。

**代价 / 未验证**：应用内舞台的相机视差与手持漂移被去掉（背景改为静态），这是拿「不闪」换「不晃」；
浏览器预览不受影响。真机（PLC110）本轮只通过录像确认现象，未在真机上做逐帧复测；模拟器为 API 33 / 1080×1920。

## v3.6.5-gpl — 2026-10-23

versionCode **81**。三条用户报告，均先复现再改：

**① 波形小球 / 横条闪现**。根因在缺样列（v3.6.3 的「数据迟到继续滚动」）：平移窗口时
只移了窗口值与画面值，没有移**画面值速度**与**三泳道短横**，新进入的最右格会继承上一格
的上升速度与旧峰值；缺样列又没有柱，下一帧 `coerceIn(ground,1)` 把继承来的高点压下去，
就是右边缘闪一下。修法：`displayVel` / `ball` / `ballVel` / `dash` 与格子一起平移；
新格从地面 0 起步；缺样列的 `display` 直接置 0，不留 130ms 假回落。新增
`blank underrun column carries no stale ball or dash` 回归。

**② 音频没加载完，歌词先唱**。歌词外推只看 `isPlaying`：按下播放时缓冲中也是 true，
外推从 0 开始跑。`LyricsView` 新增 `isBufferingFlow`（传 StateFlow 引用，不带动播放器
整树重组），缓冲中 / 首条位置采样到达前不外推；音频真正出声后再跟。

**③ 横屏曲终，音频到下一首但播放界面不换**。音频已到下一首、队列里却找不到该项时
（预载槽位 / 跨源接续 / 队列尚未追加），`currentSong` 仍停在上一首。现在用 ViewModel 的
`currentTrackKey` + 名称/作者/封面兜底构造，界面与音频一致；队列索引保持原样，下一次
正常推进自行对齐。

验证：**2999 JVM tests / 0 失败 / 239 类**；波形缺样、静音收敛、暂停、安静波形重绘
全绿。真机未复测（PLC110 本轮不在线），模拟器 API 33 只做了手动切歌与队列核对；
③ 的「队列外接续」兜底以代码路径与日志为准，仍建议在真机横屏自然曲终再确认一次。

## v3.6.9-gpl — 2026-10-23

versionCode **85**。只修波形「小球 / 短横闪现」，这次把**滚动速度**这个变量纳入了判据。

**用户实测**：滚动快时小球正常，滚动慢时小球闪现。根因不是缺样列（v3.6.5 已修的是
新进入格继承旧峰值），而是**峰值标记的采样相位**：三泳道为了密度用 `markerStride = 2`
（隔一格画一个），起点固定为 0。窗口每滚动一格，同一格数据在窗口里的下标就变一位
（偶数 ↔ 奇数），它的小球/短横被**灭掉**，邻居的被点亮。于是每滚一格，标记图案就
重新采样一次；滚动慢时 100ms 一次，肉眼就是「小球闪一下」，滚动快时变化太快反而
不容易察觉。

**修法**：采样起点跟着窗口平移数走 —— `start = shiftedCells % stride`。同一格数据
（数据下标 `S + i`）无论滚到哪一格，被采样的奇偶性都保持不变，小球跟着同一格数据
连续左移，不再被重新采样。`BandMarkerGeometry.markerStart` 是唯一实现，新增
「同一数据格跨平移保持采样状态」回归；全量 **3003 JVM tests / 0 失败 / 239 类**。

**未验证**：真机 PLC110 不在线；模拟器上未做慢速滚动的逐帧放大对比。该修复只改
采样起点，不改峰值数据、球物理或音频链路，风险面限定在标记绘制。

## v3.7.0-gpl — 2026-10-23

versionCode **86**。v3.6.9 修了峰值标记的采样相位；本版按用户要求把**横向滚动速度**
做成可选项：0.5× / 0.75× / 1× / 1.5× / 2×，默认 **1.5×**。

**实现**：
- 设置页「外观与动效 → 波形滚动速度」（`visualizer_speed_step`，0..4，默认 1.5×）。
  `VisualizerPrefs.SPEED_FACTORS` 是唯一倍速表；`WaveformRing.setScrollSpeedFactor`
  只改 UI 消费节拍，不碰音频线程。
- >1× 时数据会先被取完；`pump` 的缺样分支改为**重复最后一列**（hold），避免把加速
  做成空白断层；`bassTarget` 在 hold 列保持上一根真实值，节拍/粒子不会误判静音。
  1× 及以下仍保持「缺失位置留空」。
- 倍速写入后立即 `WaveformStore.setSpeed`，启动时由 `VisualizerSetting.read` 从盘恢复。

**文案**：`WaveformStrings` 新增 `visualizerSpeedLabel` / `visualizerSpeedDescription`
（8 种语言），说明写清 >1× 会重复最后一列、形状会拉伸；单测预算从 38 条更新到 40 条。

验证：**3007 JVM tests / 0 失败 / 240 类**；新增倍速夹取、二倍速消费约两倍历史、
缺样 hold 与设置默认/往返读写回归。真机未复测（PLC110 不在线）；模拟器 5554 已断开。

## v3.7.1-gpl — 2026-10-24

versionCode **87**。五组修复，主题是「别把等待当成播放、别把估算当事实」。

- **歌词计时**：断网缓冲、暂停或后台恢复期间不再把等待时间计入播放进度。恢复后以真实播放位置重新锚定，
  过期采样最多外推 750 ms；迟到的旧曲目取词任务在开始前必须确认完整 `TrackKey`，不得重新取得当前请求身份。
- **会员到期显示**：账号页显示 qm 绿钻 / SVIP 与 B站大会员到期日期。qm 保留完整时分秒并按北京时间解析，
  普通绿钻取 `identity.overdate`、SVIP 取 `data.send`，缺失时不借用另一种权益；B站 `vip.due_date` 归一为毫秒
  并新增日期缓存，旧数据缺失显示「未知」。资料刷新失败保留缓存，qm 写回受当前会话版本保护。
- **码率补齐**：除接口值外，使用当前选中音频轨道、完整文件长度与时长补齐，覆盖离线播放等接口不返回码率的路径；
  禁止用缓存片段长度或 PCM 输出参数冒充文件码率。预载下一首不覆盖当前歌曲。接口与流都缺元数据时仍省略。
- **缓存容量**：默认 512 MiB → **1 GiB**，新增 12 / 16 GiB 档位，上限 16 GiB；用户明确设过的容量保留，
  设置页与缓存浮层共用候选，容量调整下次启动生效。
- **随机播放**：改为按可选歌曲数随机抽取，必要时才优先占多数的艺人，减少每轮开头偏向同一批艺人；
  按完整队列身份保存整轮顺序与游标（`shuffle_round_v1`，字段全部 `SerializedName`），重启后继续未播完的一轮；
  轮末手动下一首复用已预排顺序，与无缝预载一致。

验证：**3027 JVM tests / 245 类 / 0 失败**；Lint 0 error（55 warning）；debug/release 构建成功，版本号与正式签名核对通过。未做真机测试。

## v3.7.2-gpl — 2026-10-24

versionCode **88**。只改庆祝页布局，不动播放链路。

- Tux 彩蛋与原生生日结束页的「继续听歌」在空间允许时**上移 48dp**，短屏按可用空间缩小间距，
  不新增溢出；标题、插画与按钮的相对关系保持。
- 网页生日结束区同步上移：祝福组略上移、动作行间距缩小，底部至少保留 48–72 px，
  竖屏 / 横屏 / 短屏三种形态都复核过。
- 继续 / 重播交互、生日时间线与吹气门控保持既有行为。
- 模拟器 720×1560 实测：按钮距底部导航栏 132 px，点击后正常退出彩蛋。

验证：**3029 JVM tests / 0 失败**；Lint 0 error（55 warning）；正式包签名、版本、对齐检查通过。未做真机测试。

## v3.7.3-gpl — 2026-10-25

versionCode **89**。会话与鉴权修复版，不加新功能。

**① 会话代次隔离（P1）**
`auth/NeteaseSessionGuard` 给凭证加单调 `revision` 与「登录代次」：登录、登出、同号重登都推进登录代次，
**续期只推进 revision**（换票不算换人，同账号的在飞读取不作废）。`CookieManager` 的 `snapshot / ifCurrent /
advanceGeneration / commitRefresh` 与 Cookie 落盘在同一把锁内完成，写失败回滚。
`network/RetrofitClient` 给请求打上会话快照标签（`cookieOverride` 路径不打，避免把「验票请求」误认成当前会话）；
`PlaylistApi.reportBusinessCode(code, response)` 必须携带请求身份；`SessionMonitor.markExpired` 只在
`ifCurrent(started)` 内清 Cookie。于是：A 的迟到 301 不会清掉 B 的登录态；A 的会员查询结果也不会写回
`NeteaseVipStore` 影响 B 的搜索排序判据。

**② ncm 按需续期**
`auth/NeteaseTokenRefresher`：启动 / 回前台 / 实际使用时按需触发；`Mutex` 共享在飞刷新（同一时刻只有一个）；
会话级冷却（失败 60 s、成功 10 min）；**续期后先用 `w/nuser/account/get` 验证返回的票据再落盘**，
落盘前再校验一次请求身份；只有业务码 301 判 `AUTH_EXPIRED`，其余失败一律按可重试处理 —— 断网不再清凭证。
`auth/NeteaseSessionRequests.renewRead` 是纯编排缝：首次读取 → 判定是否被拒 → 共享续期 → 最多重试一次；
换号期间抛 `NeteaseSessionChangedException`（**不是** `CancellationException` —— 后者会被调用方当成协程取消吞掉，
让会话监视器停摆）。

**③ qm 歌单鉴权续期（P2）**
`qq/QqPlaylistAuth.playlistAuthFailure` 保留完整分类：`Network` / 未知业务码 → `OFFLINE`，
只有 `NeedLogin` → `NEED_LOGIN`。列表与详情两条路径都改用它，断网刷新歌单不再误报「需要重新登录」。
`checkLoginValid()` 返回完整结果而不是 Boolean；`fetchUserInfo` 走既有的 `QqRefreshRetry`（共享在飞、冷却、
成功静默期、迟到响应保护），只对明确的 `NeedLogin` 续期并重试一次。写缓存前在 `QqAuthStore.withAuthLock`
内复核 owner。

**④ 队列编辑即时撤销旧预载**
`player/PreloadGeneration` 给「下一首计划」一个单调代次；12 处队列变更都在改队列前调用 `invalidatePreload()`
（取消在飞任务、清空槽位、`PlaybackService.discardPreload()` 清待播项与封面预取），Service 处理
`preload_next` 时核对 Intent 里的代次，过期直接丢弃。队列 / 播放模式变化后按最新计划重排一次预载。

**⑤ 离线回退与试听归属**
`OfflineUrlIndex.recallRecord` 按「请求档位优先 → 同曲其它档位」排序，并对每个候选做可用性判定
（本会话失败过的不再喂、`coversStart` 覆盖 position 0），首选档位失效不再放弃整首歌。
`cache/OfflineContent` 把 full / 试听（含起止秒）随文件持久化，冷启动命中离线文件时能还原 `Trial` 徽标与提示。
**兼容性取舍**：`FULL` 沿用历史 key `song:<id>:<level>`，只有试听才加 `~trial_<start>_<end>` ——
否则升级后既有下载全部 miss；旧清单（纯字符串）迁移为「未标注」，仍可播放，但不计入完整收听的证据。

验证：**3058 JVM tests / 249 类 / 0 失败**（新增 4 个测试类 20 例）；Lint **0 error**（60 warning，17 条按 baseline 过滤）；
release/debug 构建成功，`versionCode` 89，签名证书 SHA-256 与 v3.7.2 相同（`e62eca39…bbec82`），`zipalign` 通过。
**未做真机测试**，也没有向真实账号发送续期、收藏或播放上报请求；以上结论来自源码构造状态的单元测试与静态检查。

## v3.7.5-gpl — 2026-10-25

versionCode **91**。修「网易云的歌点不动 / 卡很久」——**不是网络问题**。

**现象**：点「下一首」卡 30 s+；收藏点开 ncm 歌等 ~5 s；竖屏播放页加载中按钮点了没反应；
下一首只有歌词变、播放界面与音源不动；偶发「已降级」。

**根因**：`/eapi/song/enhance/player/url/v1`（`interface3.music.163.com`）的 **HTTP/2** 请求被
服务端以 `REFUSED_STREAM` 拒收（TTFB 永远 `-1`，只能等超时）。真机对照：同一设备同一路径
`curl`(HTTP/1.1) **200 / 0.40 s**，而 App(h2) 一直失败；保留 h2 但每次请求前 `evictAll()`
强制全新连接仍被拒 —— 排除连接复用，是服务端/CDN 对这条链路 h2 流直接拒收。
qm 用自己的 `QqClient`（h2）取链正常，说明不是设备/运营商整体禁用 h2。

**修复**：
- ncm 客户端强制 `Protocol.HTTP_1_1`（qm 不受影响）；h1 与 h2 同层 TLS，不降低安全等级。
- 每主机并发 5 → 12（`ttfb=96ms / total=30162ms` 的排队来源）。
- 取链 `callTimeout` 8 s；新增 `eapiPostCancellable`（`Call.cancel()`），切歌真正取消在飞请求。
- 阶梯 `catch` 分离 `CancellationException` / `IOException`：取消原样抛出；连接层失败弃连接后
  原档重试一次即放弃，1 次故障不再放大成 6 次。
- 传输失败归类 `NETWORK`（有界重试，不再当成结构性不可播去跳歌）+ 3 s 全局冷却。
  修复前同类误判在 53 s 内自动跳了 240 首。

**实测**：点击到拿到 URL 130 ms，首档命中母带 FLAC、无降级提示；用户确认真机恢复正常。
验证：3074 JVM tests / 250 类 / 0 失败；Lint 0 error；签名与对齐通过。未做其它运营商/地区复测。

## v3.7.6-gpl — 2026-10-25

versionCode **92**。纠正 v3.7.5 的一个误判，并补两处边界。

**① 撤销「ncm 强制 HTTP/1.1」**。v3.7.5 依据 `REFUSED_STREAM` 判断 h2 不可用，这个结论是错的。
真机探针（`src/debug/.../ProtocolProbeActivity`）在同一设备上做了 8 组对照：h2 + 完整头 + 真实
eapi 参数 = 200/343 ms，与应用真实 client 配置（共享连接池 / 计时监听 / perHost=12）同样 200；
与 h1 对照逐字节一致（1067 B）。此前的拒流是**请求风暴限流**：一次点击跑 6 档阶梯、
`catch (Exception)` 吞掉取消、失败被误判成「结构性不可播」触发自动跳歌，53 秒 2064 个请求。
风暴当天做的 h2/h1 对照仍处在限流窗口内，因此得出了错误结论。

现已恢复协议协商（h2 优先）。防雪崩修复保留：`eapiPostCancellable`、连接层失败弃连接 +
原档重试一次、3 s 全局冷却、传输失败归类 `NETWORK`、perHost 5→12。
实测：真实取链连取 10 首 **1895 ms**，8 首 jymaster，无 StreamReset。

**② 登录页 404 兜底**：部分运营商出口对 `music.163.com/` 返回 404（`/login` → `y.music.163.com/m/login`
为 200，换 UA 无效），WebView 命中 404/403 时自动换 `/login`，只换一次。

**③ `saveCookie` 会话闸门**：半截会话（只有 `JSESSIONID`）不得覆盖完整会话（含 `MUSIC_U`）。

验证：3074 JVM tests / 250 类 / 0 失败；Lint 0 error；签名与对齐通过；探针不在正式包内。
