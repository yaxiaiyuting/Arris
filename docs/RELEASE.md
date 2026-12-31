# Arris 四线发布清单

每次只发布有实际更新的线。四条线独立编号，Win7 Legacy 跟随桌面线。已经公开的 tag 和同名二进制保持不变。历史的 `lts-3.7` 只供旧客户端和存档读取。

| 发布线 | 标签与标题示例 | GitHub 发布属性 | 附件和更新入口 |
|---|---|---|---|
| Android 主线 | `v4.2.2-gpl` · Arris 4.2.2-gpl | 正式版，唯一可用 `--latest` 的线 | `Arris-v4.2.2-gpl.apk`，`/api/latest` 和 `/get/latest.apk` |
| Linux / Windows | `desktop-v1.0.1` · Arris Desktop v1.0.1 | 正式版，`--latest=false` | Windows 标准版和 Win7 的 EXE、ZIP，Linux 安装包。`/api/desktop/latest` |
| Android LTS | `v3.7.38-gpl` · Arris 3.7.38-gpl (LTS) | 正式版，`--latest=false` | `Arris-v3.7.38-gpl.apk`，`/api/releases` 中的 3.7.x 和 `/get/lts-latest.apk` |
| Apple | `apple-v1.0.1-preview.1` · Arris Apple 1.0.1 Preview 1 | 预览版，`--prerelease --latest=false` | Mac Intel / ARM64 ZIP、iOS ARM64 IPA、说明、源码和清单。iOS [应用源](ios/source.json) |

Apple 正式版预留 `apple-vX.Y.Z`，仍使用 `--latest=false`。发布 Apple 时不要使用 `desktop-v` 前缀。桌面和 Apple 的 Release 都不附加 APK。两个 Android 通道分开维护下载别名。编辑历史 Release 时也要核对 Latest。

## 共同步骤

1. 从干净工作区构建，核对目标提交、版本、最低系统、架构和依赖。只提交当前线相关的文件。核查源码对应关系、第三方许可、私有路径和凭据。证书私钥、开发者登录态、描述文件、配对文件和本机测试数据不得上传。
2. 在产出这批包的提交上打新的附注标签。用 `git show` 核实版本和内容，推送指定标签，核对远端实际提交。需要发布项目代码时单独核对分支差异。
3. 用 `gh release create "$tag" --verify-tag --draft --latest=false --title "$title" --notes-file notes.md` 建草稿，预览版追加 `--prerelease`。用 `gh release upload` 明确列出要传的文件。核对草稿附件名、字节数、SHA-256 和安装说明，检查失败时保留草稿。重试前先核查已上传的附件。
4. 通过 `gh release edit "$tag" --draft=false` 发布时显式加表内的 Latest 选项。Apple 预览版还要加 `--prerelease`。核对公开页面和实际下载。禁止移动已发布的标签，后续修订用新版本或新的预览序号。
5. 对照当前线更新 README、发布说明及下载入口。先跑下方回归。只有需要同步官网且部署已获授权时才部署 Worker。只发 Apple 包时，Android 下载别名和桌面接口维持原值。

## 桌面与 Apple

- 桌面使用 `desktop-vX.Y.Z` 数字标签。Windows 固定命名为 `Arris-Setup-x64.exe`、`Arris-Windows-x64.zip`、`Arris-Legacy-Win7-Setup-x64.exe`、`Arris-Legacy-Win7-x64.zip`。在正文前 6000 字符中为 EXE、ZIP、DEB、RPM 放置含文件名、大小和完整 SHA-256 的表格。接口从正文取摘要。Arch 的 `.pkg.tar.zst` 和源码 `.tar.gz` 放在 GitHub 手动下载。说明签名状态、目标运行库及 Wine 和原生系统的验证范围。
- Apple 预览请从对应 Apple tag 的 `desktop-cpp` 开始。参阅 [1.0.1 预览构建](https://github.com/yaxiaiyuting/Arris/blob/apple-v1.0.1-preview.1/desktop-cpp/packaging/apple/README.md)。分别核对包内 Mach-O、最低系统、加载路径、后台音频声明、签名、entitlements 和测试结果。明确未通过的验证，保留试装说明和原件校验值。
- 发布 iOS 时，按 IPA 的 `Info.plist` 更新 `docs/ios/source.json`。新版本排在 `versions` 第一位，`version` 对应 `CFBundleShortVersionString`，`buildVersion` 和 `buildNumber` 均对应 `CFBundleVersion`。后续同版本的预览须递增构建号，不能只改 tag。核实日期、字节数、原件哈希、权限、图标及 GitHub 固定下载地址，旧客户端的顶层字段保持一致。没有新版 IPA 时，保留原源文件。
- [试装说明](ios/README.md)中的四个二维码分别使用 `livecontainer://` 或 `sidestore://`，动作为 `install?url=` 或 `source?url=`。将完整 HTTPS 地址编码成单个查询参数，再用 `qrencode` 生成 PNG。源地址保持不变。用 `python3 tools/verify-ios-source.py /path/to/release.ipa` 反向检查，需安装 ZBar 的 `zbarimg`。另行核对签名、权限和真机运行，静态检查不能替代试装。

## Android 定号

核对目标线的 `app/build.gradle.kts`、远端标签、实际 APK 版本和签名。用维护环境中的 `tools/next-version.sh` 带 fetch 复核，避免重复使用已发布的 versionCode。LTS 版本从最新 3.7.x 正式 tag 核实，旧分支可能落后。只改桌面或 Apple 时不用重编 APK。

## Android 构建

```bash
JAVA_HOME=/usr/lib/jvm/java-21-openjdk ./gradlew :app:assembleRelease --offline \
  -Pkotlin.daemon.jvmargs=-Xmx4g -Dorg.gradle.jvmargs=-Xmx9g
apk=app/build/outputs/apk/release/app-release.apk
sha256sum "$apk"
aapt2 dump badging "$apk" | head -1
apksigner verify --print-certs "$apk"
```

## Android 官网同步

部署前先确认 `public/dl/` 中两条线的 APK 都齐全，避免从空目录生成下载清单。只替换目标线的滚动别名。

```bash
cd relay
# 先把要发布的 APK 按版本命名并放入 public/dl/。只更新对应别名。
# 例：cp public/dl/Arris-v4.2.2-gpl.apk public/dl/latest.apk
# LTS：cp public/dl/Arris-v3.7.38-gpl.apk public/dl/lts-latest.apk
node tools/sync-dl-manifest.mjs     # 让 /api/releases 知道本站托管了哪些文件
node tools/snapshot-releases.mjs    # 静态快照兜底（GitHub 被限流时用）
# 首页文案：版本号、一句总结、release-grid 四张卡片（最新一版放最左）
node tools/sync-homepage.mjs
wrangler deploy
curl -fsSL https://arris.de5.net/get/latest.apk | sha256sum
curl -fsSL https://arris.de5.net/get/lts-latest.apk | sha256sum
```

### 官网部署后同步索引

`wrangler deploy` 完成后，从仓库根目录执行索引提交。

```bash
tools/indexnow-submit.sh
```

它会向 `https://www.bing.com/indexnow`、`https://yandex.com/indexnow`、
`https://api.indexnow.org/indexnow` 三个端点推送 `/`、`/llms.txt`、`/llms-full.txt`、
`/feed.xml`、`/api/releases`，逐条打印状态。`200/202` 即送达，`429` 说明出口 IP
被限流（换网络或隔几小时再跑一次）。

另保留 `/feed.xml` 和站点地图供搜索引擎抓取。

### Android README

- 顶部徽章：version / APK 体积
- **版本历史**里补一行（日期 + 一句话）
- 若默认下载地址或最低系统变了，同步改「发布通道」章节

## 发布后回归

从仓库根目录运行以下命令。对照 GitHub 各自的标签和附件，检查主线与 LTS 别名跳转和实际哈希。客户端分别以旧版本和当前版本测试更新，保留失败项与未验证项。

```bash
node relay/test/release-lines.mjs
node relay/test/release-boundaries.mjs
gh api repos/yaxiaiyuting/Arris/releases/latest --jq .tag_name
curl -fsS 'https://arris.de5.net/api/latest?nocache=1' | jq '.version,.apk'
curl -fsS 'https://arris.de5.net/api/releases?nocache=1' | jq '[.[] | select(.tag_name | startswith("v3.7."))][0]'
curl -fsS 'https://arris.de5.net/api/desktop/latest?nocache=1' | jq '.tag,.assets'
curl -fsS 'https://raw.githubusercontent.com/yaxiaiyuting/Arris/master/docs/ios/source.json' | jq '.apps[0].versions[0]'
```

Android 真机验证时可用 `adb logcat -s UpdateService:* UpdateDownloader:* SongUrlFetcher:* MediaHttp:*` 查看流程，保存日志前移除账号和私有信息。
