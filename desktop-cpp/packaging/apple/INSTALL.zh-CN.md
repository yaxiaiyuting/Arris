# Arris 1.0.1 · Apple 个人试装

三份包都来自 Linux 上的交叉编译。已核对架构、包内依赖和签名页摘要。没有在 Mac 或 iPhone 上启动过，Apple 系统库的实际符号解析、签名接受、音频和联网均待真机确认。仅作本地测试，请保留原文件和曲库备份。

| 设备 | 应该拿的文件 | 最低系统 |
| --- | --- | --- |
| Intel Mac 或 x64 黑苹果 | `Arris-1.0.1-macOS-x86_64-preview.zip` | macOS 14.4 |
| Apple 芯片 Mac | `Arris-1.0.1-macOS-arm64-preview.zip` | macOS 14.4 |
| ARM64 iPhone / iPad | `Arris-1.0.1-iOS-arm64-preview.ipa` | iOS / iPadOS 18.0 |

请使用[本次 Release 的 SHA256SUMS.txt](https://github.com/yaxiaiyuting/Arris/releases/download/apple-v1.0.1-preview.1/SHA256SUMS.txt)。Mac 包加入了播放器失败后的恢复，IPA 补齐了 Qt 界面资源。若在 Linux 上下载本次发布的全部五个附件和清单，可以先运行 `sha256sum -c SHA256SUMS.txt`。只下载单个文件时，运行 `shasum -a 256 文件名` 并比对对应行。

## iPhone / iPad 个人侧载

优先选官方 **LiveContainer + SideStore 合体稳定版**。SideStore 管理你自己的个人签名和宿主续签。LiveContainer 使用导入的个人证书在无 JIT 模式下处理客体，并在容器内启动 Arris。这里提供的 IPA 只有临时本地签名，不能直接点开安装。无需付费开发者账号。免费账号同一设备最多 3 个已安装 App，描述文件从签发起有效 7 天，合体宿主占 1 个名额。见 [Apple 免费账号限制](https://developer.apple.com/help/account/basics/about-your-developer-account/) 和 [LiveContainer 合体版指南](https://livecontainer.github.io/docs/installation/lc_sidestore)。

1. 准备带密码的设备、数据线和 Wi-Fi。按 [SideStore 前置步骤](https://docs.sidestore.io/docs/installation/prerequisites) 获取最新版 iloader 和官方本地 VPN 配置。Linux 可用对应发行版的软件包或 AppImage。已有 LocalDevVPN 或 StosVPN 时可沿用。使用 WireGuard 时只导入官方 SideStore 配置。
2. USB 连接并在手机上确认信任自己的电脑。在 iloader 本机界面亲自登录自己的 Apple 账号，选设备，选择 **LiveContainer + SideStore** 稳定版。此时先装合体宿主。不要把密码、验证码、配对文件或证书传给他人，也不要使用共享证书。
3. 在 iOS「设置 → 通用 → VPN 与设备管理」核对并信任自己的开发者身份。按系统提示在「隐私与安全性 → 开发者模式」开启，重启并确认。详见 [SideStore 安装步骤](https://docs.sidestore.io/docs/installation/install)。
4. 保持 Wi-Fi，启用上面的本地 VPN。打开 LiveContainer，在 Apps 左上角进入内置 SideStore。若使用 WireGuard，按官方步骤在 Settings → User Customizations 启用 EMProxy (WireGuard) Server 并重启 SideStore。用同一账号登录，在 My Apps 执行 **Refresh All**，确认宿主的到期时间已刷新。
5. 退出内置 SideStore，回到 LiveContainer → Settings，点 **Import Certificate from SideStore**，并确认 **JIT-Less Mode Diagnose** 通过。若找不到证书，按[合体版故障排查](https://livecontainer.github.io/docs/installation/lc_sidestore)重新登录内置 SideStore 和刷新宿主，无需购买证书。
6. 将 Arris 的原始 `.ipa` 存到手机「文件」，不要改名解压。在 LiveContainer 的 Apps 页面点加号，从文件导入该 IPA，点 Arris 启动。续签时打开本地 VPN，使用内置 SideStore，在到期前刷新合体宿主。重装宿主前备份个人数据。

**权限和后台播放**　Arris 没有内嵌证书、描述文件、Team ID 或额外 entitlements。后台播放通过 `UIBackgroundModes = audio` 和 `AVAudioSessionCategoryPlayback` 请求。客体不能给宿主增加权限。核对的上游源码中，[宿主](https://github.com/LiveContainer/LiveContainer/blob/527ea7ec64b4a2ac9de4016cc7d20969a32e81f1/LiveContainer/Info.plist)和[客体进程](https://github.com/LiveContainer/LiveContainer/blob/527ea7ec64b4a2ac9de4016cc7d20969a32e81f1/LiveProcess/Info.plist)都声明了 audio。实际安装的版本、重签结果和 iOS 对后台的处理仍可能不同。参见 [LiveContainer 运行限制](https://github.com/LiveContainer/LiveContainer) 和 [Apple 音频会话指南](https://developer.apple.com/library/archive/documentation/AudioVideo/Conceptual/MediaPlaybackGuide/Contents/Resources/en.lproj/ConfiguringAudioSettings/ConfiguringAudioSettings.html)。

**第一次试装**　先在曲库中从「文件」选两首自己有权使用的本地 MP3 或 M4A。应用会复制到自己的 Documents/Music，占用额外空间。验证离线播放、拖动进度、收藏、切歌和重启恢复。保持播放并锁屏 5 分钟，跨过一次曲目切换，再检查锁屏暂停、上一首、耳机断开及来电结束后的状态。随后测试在线搜索、封面、歌词和合法可播放的 HTTPS 音源。手机端未提供桌面扫码登录、听歌识曲、均衡器、一起听房间和桌面更新器。

如果容器内闪退，先记录 iOS 版本、宿主版本和错误类型。已有空闲名额时可用 SideStore 直接对该 IPA 做个人签名并单独安装，以区分容器和应用问题。单装会用独立数据目录。遇到 `dyld: Symbol not found`、`Library not loaded` 或同一启动错误，应改用 Xcode 和真实 SDK 重建。不要反复换证书。分享故障信息前先去掉账号、文件路径和凭据。

## macOS

在黑苹果上先运行 `sw_vers -productVersion` 和 `uname -m`。若是 x86_64 且系统为 14.4 或更新，可用以下命令检查 Intel 包。Apple 芯片改用 arm64 文件。用 Finder 展开也能保留框架链接。

```bash
mkdir -p "$HOME/Applications"
dest="$(mktemp -d "$HOME/Applications/Arris-preview.XXXXXX")"
ditto -x -k Arris-1.0.1-macOS-x86_64-preview.zip "$dest"
app="$dest/Arris.app"
file "$app/Contents/MacOS/Arris"
codesign --verify --deep --strict --verbose=2 "$app"
spctl --assess --type execute --verbose=4 "$app"
```

没有 Developer ID 签名或 Apple 公证，系统策略可能拒绝。Linux 上 `rcodesign verify` 报空 CMS 解析错误，尚未用 Apple 的 `codesign` 验证。若检查失败或系统阻止打开，保留错误信息，在自己的 Mac 上使用随附源码重建。请保留 Gatekeeper 的系统设置。检查通过并确认来源后再从 Finder 打开。

首次建议测试本地播放、从 Finder 打开文件、菜单栏控制、暂停与切歌，以及播放失败后选择另一首重试。Mac 预览版保留桌面曲库、在线业务和歌词。未启用桌面更新器、录音识曲和 mpv 均衡器。桌面音乐服务的登录会话沿用只允许当前用户读写的本地 JSON，未接入钥匙串，试装建议先用免登录功能。

## 网络和签名边界

播放器把 HTTP 播放地址升级到 HTTPS，不为整个应用关闭 ATS。需要 User-Agent 或 Referer 的曲目使用 Qt 下载到临时文件，单文件上限 256 MiB，等待下载完成后播放。仅支持 HTTP 的源、鉴权受限内容和系统不支持的编码可能失败。Linux 上公开元数据请求成功，不能据此认定 Apple TLS 或音乐平台播放成功。

校验值仅供核对交付原件。SideStore 或 LiveContainer 使用个人身份重签后，文件内容和签名都会变化。包内哈希一致也不能证明 Apple 系统会接受签名。
