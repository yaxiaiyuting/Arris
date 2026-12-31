# 给 iPhone 或 iPad 安装 Arris 预览版

适用 **iOS / iPadOS 18.0 及以上，ARM64**。当前为 [1.0.1 Preview 1](https://github.com/yaxiaiyuting/Arris/releases/tag/apple-v1.0.1-preview.1)。这是 Linux 交叉编译的临时签名包，未通过 Apple 官方签名验证，尚未在真机启动。个人重签、联网、后台音频和锁屏切歌还需要实测。请先备份数据。

## 已经装了 LiveContainer 或 SideStore

**推荐只添加一次应用源。** 在 LiveContainer 的 Sources（源）里打开管理并添加，或在 SideStore 的 Sources 里点加号。粘贴下面的网址，在列表中找到 **Arris**，再确认安装。用合体版时，想装进容器就从 LiveContainer 的 Sources 操作。

```text
https://raw.githubusercontent.com/yaxiaiyuting/Arris/master/docs/ios/source.json
```

安装新版本时先刷新源。添加源用于查找新包，个人签名仍要按时续签。直接用 SideStore 安装会单独占用免费账号的 App 名额，数据目录也与容器内的副本分开。

如果正在电脑上阅读，可用手机扫描对应二维码。每行只选一种操作。请先装好并配置该行的宿主，确认下载地址为本仓库后再继续。

| 已有的宿主 | 添加 Arris 预览源 | 只导入 1.0.1 Preview 1 |
|---|---|---|
| LiveContainer（含合体版） | [![用 LiveContainer 添加源](livecontainer-source.png)](livecontainer-source.png) | [![导入容器](livecontainer.png)](livecontainer.png) |
| 独立 SideStore | [![用 SideStore 添加源](sidestore-source.png)](sidestore-source.png) | [![单独安装](sidestore.png)](sidestore.png) |

相机或浏览器可能无法打开自定义协议。可以复制上面的源地址。只想试一次时，LiveContainer 的 Apps → ＋ → 从 URL 安装也可以直接粘贴下面的 IPA 地址。若版本没有这个选项，下载到「文件」，再用宿主的 ＋ 导入。

```text
https://github.com/yaxiaiyuting/Arris/releases/download/apple-v1.0.1-preview.1/Arris-1.0.1-iOS-arm64-preview.ipa
```

## 第一次侧载

- **只想试一次**　可以在 Linux、Windows 或 Mac 使用[官方 iloader](https://github.com/nab138/iloader#how-to-use)。用 USB 连接并在手机上确认信任，在本机自行登录自己的 Apple 账号，选择导入 IPA，选取上面的 [Arris 文件](https://github.com/yaxiaiyuting/Arris/releases/download/apple-v1.0.1-preview.1/Arris-1.0.1-iOS-arm64-preview.ipa)。Linux 需要 usbmuxd。按 iOS 提示处理开发者信任和开发者模式。此方式需要定期用电脑重签。
- **以后还想持续试用**　用 iloader 安装 [LiveContainer + SideStore 合体版](https://livecontainer.github.io/docs/installation/lc_sidestore)。按[完整试装步骤](https://github.com/yaxiaiyuting/Arris/blob/apple-v1.0.1-preview.1/desktop-cpp/packaging/apple/INSTALL.zh-CN.md)完成个人签名、本地 VPN、刷新宿主、导入自己的证书和 JIT-Less 诊断，再回到本页添加源。SideStore 负责个人签名与续签，LiveContainer 导入和运行客体。已有独立 SideStore 且有空余名额也可以直接单装。

[Apple 免费账号](https://developer.apple.com/help/account/basics/about-your-developer-account/)的描述文件有效期为 7 天，每台设备同时最多安装 3 个 App。安装源无法延长有效期。无需购买证书，也请勿把密码、验证码、配对文件或证书交给别人。

## 核对文件和验证范围

本次 IPA 为 **9,354,573 字节**，标识符 `net.de5.arris.mobile`。重签前可用 `sha256sum` 或 `shasum -a 256` 核对原始文件。

```text
a430050a636f1ca1ee12480bcbbfa398ce91e6d761fe55fa7b4b457bf74c630a
```

二维码内容已解码核对。链接格式依据 LiveContainer 3.8.0 的[远程安装](https://github.com/LiveContainer/LiveContainer/blob/3.8.0/LiveContainerSwiftUI/Views/AppList/LCAppListView.swift#L1236-L1249)和[添加源](https://github.com/LiveContainer/LiveContainer/blob/3.8.0/LiveContainerSwiftUI/Views/LCAltStoreSourcesView.swift#L709-L724)，以及 [SideStore 官方协议](https://docs.sidestore.io/docs/advanced/url-schema)。未在 iOS 相机、宿主或 Apple 签名服务上完成端到端测试。三个 Apple 包的 `rcodesign verify` 均报告空 CMS 解析错误。若出现加载或签名错误，请保留错误内容，删除个人信息后再反馈。
