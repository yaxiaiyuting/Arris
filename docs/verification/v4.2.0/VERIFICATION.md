# Arris 4.2.0-gpl 验收：界面重绘 + 桌面小组件

2026-12-29。Android 10 及以上，versionCode `250`，versionName `4.2.0-gpl`。

- APK 11,114,800 字节（10.60 MiB），SHA-256 `77cc5061dcbd2dc736b3ec6d4d49a76e9affbe52ec5ec2b7e41ad1b819159ae2`。
- 签名：v2 通过，证书 `e62eca39b7e5e36bc9a05f83688dcfecc11fc5589a4097f7dbbaaa7ddfbbec82`（与 4.1.0–4.1.15 同一把）。
- `aapt2 dump badging`：`versionCode='250' versionName='4.2.0-gpl'`，`targetSdkVersion:'36'`，`minSdk 29`。
- R8 mapping 校验：`c41879341f4476bfa74fb490cb4c3a8677efbe4d011e6aa0c87a7eb52ae6047a`（`mapping.txt`，随 4.2.0 release 归档）。

## 范围

4.1.15 之后 90 个提交（fix 53 / feat 15 / docs 14 / test 6 / style 1 / refactor 1），194 个文件 +11,168 / −4,182。两条主线：

1. **界面重绘**：深色音乐库 / 播放页 / 底栏重做（墨色 + 薄荷绿 + 月夜封套；浅色沿用米白 + 松绿 + 日景）；发现、音乐库、搜索、听歌识曲、一起听五页统一「唱片 + 声波」视觉；封面取色柔光（`CoverLight`）、静态唱片套（`RecordArt`）、歌单真实封面与独立播放键；队列行统一大圆角；短屏 / 大字（1.6 倍）/ 横屏分栏逐项对齐（分栏三键 ≥48 dp、封面避让均衡器、底栏按最宽标签成组定字号）。
2. **桌面小组件**：桌面唱片卡按尺寸自适应（<250 dp 窄条、≥250×110 中卡、≥156 dp 歌词区、≥190 dp 下一句），显示封面 / 逐字高亮 / 进度；两格歌词横条（柔和过渡 + 长按添加）与快捷方式；「我的 → 桌面小组件」四档歌词模式（跟随播放器 / 逐字 / 逐行 / 关闭）；桌面冷启动续播与切歌；服务退出后仍可控；升级时识别已有实例并收起添加提示。
3. 伴随的播放 / 账号 / i18n 修复见 `CHANGELOG.md` 的 v4.2.0 条目。

设计文档：`docs/design/browse-and-play.md`、`docs/design/desktop-widget.md`。

## 验证

- 全量 JVM **3874 例 / 0 失败 / 5 跳过**（385 suites），`./gradlew :app:testDebugUnitTest :app:assembleRelease --offline` 通过。
- `assembleRelease` 通过；`aapt2 dump badging` 与 `apksigner verify --print-certs` 校验如上。
- 界面 / 小组件：仓库内记录了专用静音模拟器（Android 13 / 16）的离屏验收，逐项条目见 `docs/design/browse-and-play.md` 与 `docs/design/desktop-widget.md`（视觉复核、窄屏大字、小组件宿主重建、熄屏短测、冷启动续播等）。
- 后台播放：模拟器验证记录见 `docs/verification/v4.1.15-background-fix/`（含 2026-12-18 ～ 2026-12-28 的 7 份 FOLLOWUP，覆盖首曲/曲中断流、临时与永久失焦、换网、通知与队列）。

## 边界（如实）

- **本轮无真机验证**：构建时没有连接的设备（`adb devices` 为空）；以上均为 JVM、构建产物与仓库内模拟器验收记录。
- 模拟器静音只能说明状态与进度，不能代替可闻音频、厂商省电、长期锁屏与真实内存回收的现场。
- 小组件在第三方桌面（尤其国产 ROM 桌面）上的实际尺寸与刷新节奏没有覆盖。
