# Arris 主线源码查验与交接

## 2026-12-11：重构线并入主线并出 4.1.15

`refactor/arris-source` 的 172 个提交已并入 `master`（合并提交 `0ab4ba8`，零冲突），主线随后发布
`v4.1.15-gpl`（versionCode 249）。该版本同时带上本轮熄屏掉播修复：一次 10 s 读超时不再
`stop()+clearMediaItems()` 判死整首、卡顿判据在 loader 重试窗口内让路、出声不再清零复活退避、
熄屏强制关闭 audio offload 以持续持有 partial wake lock。根因、修法与未验证边界见
[docs/verification/v4.1.15/VERIFICATION.md](../verification/v4.1.15/VERIFICATION.md)。
实体车机与真实蜂窝弱网仍待验收。

## 12 月 4 日晚间车机换源与队列编辑

`0991166` 的全量已结束。Android 16 的后台队列 213 项全过。Android 14 通过 212 项，1 项手机队列的续播期限用例未在 8 秒内观察到第二次取链。两代另各通过缓存清理 3 项、媒体服务传输 3 项和播放归属 2 项。Android 16 的实时通知通过 1 项，系统限制导致 1 项跳过。[Android 14 全量](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-full-background-api34.log) [Android 16 全量](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-full-background-api36.log) [Android 16 通知](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-full-realtime-api36.log)

`76dce8e` 修复同曲换源令等待中的车机追加丢失。换源保留队列条目的定位身份，原后续列表按已有期限补齐。已经缓存的追加继续等待重建后的原下一首。两种场景在 Android 14 修复前均复现，两代无声模拟器各通过 10 项定向回归。此前 Android 14 的手机续播期限用例在本提交单独复测通过。[修复前](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/red-api34.log) [Android 14](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/green-api34.log) [Android 16](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/green-api36.log) [续播期限复测](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/phone-retry-recheck-api34.log)

`0991166` 的原安装包在 Android 14 与前序两项一起复测，3 项全部通过。原全量的单次超时暂未再次出现。`76dce8e` 在仅启用回环的环境完成 3800 项 JVM 测试，零失败，跳过 15 项，Debug Lint、Release Kotlin 编译、Release Lint 和 R8 均通过。[原安装包复测](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/phone-retry-prior-context-api34.log) [隔离 JVM](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/offline-jvm.log) [报告计数](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/offline-jvm-counts.log) [Debug Lint 与编译](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/lint-compile.log) [Release Lint 与 R8](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/release-lint-r8.log)

`5b2c249` 修复移动已加载曲目或从当前位置之前插入新条目时，取消原列表仍在进行的取链。补齐位置跟随原本在它前方且仍保留的曲目，续播队列记录新的可见顺序。Android 14 修复前复现两项，两代无声模拟器各通过 12 项定向回归。[修复前](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/edit-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/edit-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/edit-green-api36.log)

`47182a5` 修复原下一首已补齐时，较早曲目的取链仍会拖住已缓存追加的问题。后续曲目补齐后即可接入追加，前序曲目可以随后回填。两代无声模拟器各通过 15 项定向回归，包含同曲换源、取消、离线曲终和重建服务的交叉场景。对应安装包的全量验收已在两代启动。[修复前](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-green-api36.log) [Android 14 全量](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-full-background-api34.log) [Android 16 全量](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-full-background-api36.log)

`47182a5` 在仅启用回环的环境完成 3800 项 JVM 测试，零失败，跳过 15 项。Debug Lint、Release Kotlin 编译、Release Lint 和 R8 均通过。[隔离 JVM](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-offline-jvm.log) [报告计数](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-offline-jvm-counts.log) [Debug Lint 与编译](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-lint-compile.log) [Release Lint 与 R8](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-release-lint-r8.log)

`ad9f600` 修复替换可见队尾时原下一首被取消。位于待补齐位置前方的已加载条目仍保留时，续播队列保留原下一首，再接用户刚换入的曲目。Android 16 修复前复现，两代无声模拟器各通过 10 项定向回归。[修复前](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/suffix-red-api36.log) [Android 14](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/suffix-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/suffix-green-api36.log)

下一轮先收回 `47182a5` 的两代全量。该提交的 JVM 和构建流水线已启动，结束后核对结果。实体车机和真实蜂窝弱网仍待验收。[Android 14 全量](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-full-background-api34.log) [Android 16 全量](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/history-full-background-api36.log) [最新隔离 JVM](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/suffix-offline-jvm.log) [最新 Debug Lint 与编译](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/suffix-lint-compile.log) [最新 Release Lint 与 R8](/home/duanjb666/.cache/arris-link-replace-NM1SNJ3z/suffix-release-lint-r8.log)

## 12 月 4 日车机离线队列编辑

`538e402` 修复已建立队列的离线追加。用户用媒体 ID 追加时，可以在原 15 秒查链期限内等默认网络或完整可播缓存。服务接管等待，同一控制器可以立即暂停、切歌或继续编辑。无声模拟器验证了曲终后补齐、指定位置插入和原本可用的替换操作。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-green-api36.log)

`538e402` 的双版本全量已结束。Android 14 和 16 各通过后台队列 194 项、缓存清理 3 项、媒体服务 3 项与播放归属 2 项。Android 16 实时通知通过 1 项，系统限制导致另 1 项跳过。[Android 14 后台队列](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-base-full-background-api34.log) [Android 16 后台队列](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-base-full-background-api36.log) [Android 16 实时通知](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-base-full-realtime-api36.log)

`820f04e` 让同一批次和连续追加按请求顺序逐步入队。先找到可播文件的条目先可见，后续条目按相邻曲目接回原来的位置。普通替换使用当次可播放的结果。`fd7891a` 覆盖删除原队尾时的重新定位，以及清空整个队列时取消在途等待。Android 14 和 16 各通过 18 项选曲、追加与换网的交叉验证。[部分可用的复现](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-order-red-api34.log) [删除与清空的复现](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-edits-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-edits-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-edits-green-api36.log)

`6cb418b` 修复原车机列表在部分缓存可用时丢失未就绪后续曲目。已可播放的连续曲目及时入队，遇到缺项会按原查链期限等待。到期仍可接续已经解析的后续曲目。Android 14 和 16 各通过 12 项定向验证，覆盖运行中缓存写入、到期回退、切网和暂停后的队列补齐。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/controller-tail-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/controller-tail-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/controller-tail-green-api36.log)

`69d4fe4` 修复离线时已缓存的追加曲目在曲终越过原下一首的问题。接续优先从原下一首开始，原等待到期后再接已就绪的追加。Android 14 和 16 各通过 12 项定向回归。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-precedence-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-precedence-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-precedence-green-api36.log)

`2cf4f3e` 把排在原下一首之后的已可播追加项写入续播队列。两代无声模拟器各通过 13 项验证，覆盖显式停止旧服务、从约 10 秒接续，以及原下一首和追加曲目依次恢复。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-resume-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-resume-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-resume-green-api36.log)

`2cf4f3e` 在仅启用回环接口的网络命名空间运行了 3800 项 JVM 测试，零失败，跳过 15 项。该环境允许本地测试服务器通信。此前 host Gradle 运行中的 3 项失败来自真实 QQ 探针响应。[隔离 JVM](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-resume-offline-jvm.log) [早期含探针的日志](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/controller-tail-jvm-lint-compile.log)

`9462413` 修复同一车机离线选曲后紧接着追加时，追加项随旧时间线消失的问题。新选择就绪后，追加项按原位置和查链期限接入新队列。两代无声模拟器各通过 10 项定向验证，包括新选曲指定断点、追加后的切歌、暂停和普通替换。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/selection-append-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/selection-append-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/selection-append-green-api36.log)

`9462413` 的 Debug Lint、Release Kotlin 编译、Release Lint 和 R8 均通过。[Debug Lint 与 Release Kotlin](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/selection-append-lint-compile.log) [Release Lint 与 R8](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/selection-append-release-lint-r8.log)

`85211d2` 修复清空车机队列后恢复网络会重新写入旧选曲的问题。删除最后一段和用空列表替换最后一段都撤销在途的选曲及其追加。两代无声模拟器各通过 14 项定向回归，包含旧流结束、旧流断开和同一车机的暂停及替换。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/clear-selection-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/clear-selection-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/clear-selection-green-api36.log)

`5a53331` 修复延后添加的音频已被删除时仍把旧地址写进播放队列的问题。入队前复核起播缓存，文件被删除时在原期限内等待重新落盘或取新地址。两代无声模拟器各通过 19 项定向验证，覆盖新选曲和原下一首两种等待场景，以及恢复网络后重新取链。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/eviction-append-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/eviction-append-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/eviction-append-green-api36.log)

`0991166` 修复断网后的原下一首正在恢复取链时，新追加曲目在曲终抢播的问题。原下一首保留接续位置。Android 14 和 16 各通过 23 项定向验证，覆盖复网、默认网络交接、查链到期和普通在线追加的即时入队。[修复前](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-green-api36.log)

`0991166` 在仅启用回环接口的网络命名空间完成 373 组共 3800 项 JVM 测试，零失败，跳过 15 项。Debug Lint、Release Kotlin 编译、Release Lint 和 R8 均通过。[隔离 JVM](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-offline-jvm.log) [报告计数](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-offline-jvm-counts.log) [Debug Lint 与 Release Kotlin](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-lint-compile.log) [Release Lint 与 R8](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-release-lint-r8.log)

`2cf4f3e` 的 Android 14 较早全量在第 108 项停止。该模拟器启用 Wi-Fi 后没有默认网络，14 项在夹具的 Wi-Fi 就绪检查中超时。同为 Android 14 的另一台无声模拟器在 `0991166` 上复测这 14 项，全部通过。最新安装包已在 Android 14 和 16 启动全量验收。[早期失败日志](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-resume-full-background-api34.log) [模拟网络状态](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/append-resume-api34-wifi-evidence.log) [Android 14 复测](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-wifi-recheck-api34.log) [最新 Android 14 全量](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-full-background-api34.log) [最新 Android 16 全量](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/reconnect-append-full-background-api36.log)

下一轮从 `0991166` 的当前曲换源接续。Android 14 用无声测试文件复现了只剩当前曲时，替换同一首曲目的播放地址后，正等待缓存的离线追加无法入队。测试已确认新地址开始播放，随后写入追加曲目的缓存仍未恢复队列。检查同一队列条目的身份在地址替换前后的连续性，并覆盖原下一首也在等待的情况。实体车机及真实蜂窝弱网仍待验收。[复现日志](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/link-replacement-red-api34.log) [可应用的复现补丁](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/link-replacement-repro.patch)

同一安装包第二次运行再次出现丢失追加，四项离线对照全部通过。追加位置依赖 `BrowseMediaDetails` 的对象身份，当前曲换源会创建新的对象，并取消、重建原列表的补齐任务。后续验收需覆盖仅有当前曲，以及原下一首与追加曲目同时等待的两种时间线。[Android 14 对照](/home/duanjb666/.cache/arris-queue-append-f222BBbZ/link-replacement-red-controls-api34.log) [追加定位](/home/duanjb666/deepseek/arris/repos/Arris-refactor/app/src/main/java/com/takahashirinta/ncrust/player/PlaybackService.kt:2278) [更新当前曲的播放地址](/home/duanjb666/deepseek/arris/repos/Arris-refactor/app/src/main/java/com/takahashirinta/ncrust/player/PlaybackService.kt:2999)

## 12 月 4 日上午车机离线点播

`0ad6180` 的全量回归已结束。Android 14 和 16 各通过后台队列 189 项、缓存清理 3 项、独立媒体服务 3 项和播放归属 2 项。Android 16 的实时通知通过 1 项，系统限制导致 1 项跳过。离线 JVM 共 3800 项，零失败，跳过 6 项。Debug Lint、Release Kotlin 编译、Release Lint 和 R8 均通过。[Android 14 后台队列](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-background-api34.log) [Android 16 后台队列](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-background-api36.log) [JVM、Lint 与编译](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-jvm-lint-compile.log) [Release Lint 与 R8](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-release-lint-r8.log)

`0ad6180` 修复 Android 16 全量中发现的两处续播问题。迟到的音质失败出现在服务重建前，曾撤销保存的续播资格。旧文件打开失败且时间线已清空时，手机侧取链曾把车机队列的 4 秒断点改为 0。本轮让车机服务处理其默认网络恢复，并保护新服务中的保存状态。最新安装包在两代无声模拟器各通过 4 项定向验证，两套全量后台播放回归已启动。离线追加和实体车机、真实移动弱网是剩余验证项。[全量中断证据](/home/duanjb666/.cache/arris-offline-car-e1R1q6/stale-restart-broad-evidence-api36.log) [断点日志](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-recovery-offset-broad-evidence-api36.log) [Android 14 定向](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-focus-api34.log) [Android 16 定向](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-focus-api36.log) [Android 14 全量](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-background-api34.log) [Android 16 全量](/home/duanjb666/.cache/arris-offline-car-e1R1q6/controller-resume-final-background-api36.log)

车机只提供媒体 ID、默认网络不可用且所选曲目没有本地音频时，服务在原有 15 秒查链期限内等待默认网络或可播缓存。选曲仍使用原位置和后续曲目。等待开始后撤销旧曲的系统自动续播资格。当前曲有缓存时，原下一首也可在同一期限内等待，当前曲已到结尾时随下一首就绪接续。相应本地提交为 `b6df617`、`d93a061` 和 `dc9ff7e`。[首次选曲 Android 14](/home/duanjb666/.cache/arris-offline-car-e1R1q6/offline-selection-compat-api34.log) [下一首 Android 16](/home/duanjb666/.cache/arris-offline-car-e1R1q6/offline-successor-green-api36.log)

同一个车机控制器发出暂停或新选曲时，原先会排在离线查找之后。`4ccb987` 让播放服务接管等待，车机继续接收控制指令。Android 14 和 16 的无声模拟器各通过 12 项定向验收，包括同一和不同控制器撤销、旧版接口按媒体 ID 播放、运行中落盘缓存、保存的起播位置与下一首。[修复前 Android 14](/home/duanjb666/.cache/arris-offline-car-e1R1q6/same-controller-red-api34.log) [修复后 Android 14](/home/duanjb666/.cache/arris-offline-car-e1R1q6/same-controller-green-api34.log) [修复后 Android 16](/home/duanjb666/.cache/arris-offline-car-e1R1q6/same-controller-green-api36.log)

旧手机曲目可以播到末尾。等待期间，由最新车机选择保留播放权，旧手机队列的预载和自动下一首不会接管会话。`6c92211` 覆盖有预载、无预载两种情况。`16b3bc8` 另外保护已恢复播放的车机当前曲，避免迟到的音质失败让实际在播的队列进入暂停。Android 14 的两组定向验收分别通过 20 项和 8 项，Android 16 的联合验收通过 16 项。[Android 14 曲终](/home/duanjb666/.cache/arris-offline-car-e1R1q6/offline-completion-green-api34.log) [Android 14 音质重试](/home/duanjb666/.cache/arris-offline-car-e1R1q6/late-quality-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-offline-car-e1R1q6/offline-ownership-green-api36.log)

环回 HTTP 503 复现旧流在等待新选曲时断开，旧流仍进入恢复流程。`6a280ed` 让显式车机选曲接管旧恢复任务，网络恢复后原样播放新选择。Android 14 的复现单项和 26 项交叉回归通过，Android 16 的 6 项交叉回归通过。[修复前](/home/duanjb666/.cache/arris-offline-car-e1R1q6/old-cut-red-api34.log) [Android 14](/home/duanjb666/.cache/arris-offline-car-e1R1q6/old-cut-compat-api34.log) [Android 16](/home/duanjb666/.cache/arris-offline-car-e1R1q6/old-cut-green-api36.log)

离线替换请求完全缺少可播来源时，Media3 曾把空结果应用成删除。`f2e7abc` 保留该次替换涉及的原曲，并通过显式删除和后续有效追加的测试。Android 14 和 16 各通过 8 项定向验证。[修复前 Android 16](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-red-api36.log) [修复后 Android 14](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-green-api34.log) [修复后 Android 16](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-green-api36.log)

离线队列追加另有两个可重跑的失败用例。恢复 Wi-Fi 后，对新增曲目观测到 0 次取链。离线时写入完整缓存后，队列长度为 2。Media3 的追加和替换共用 `onAddMediaItems`，实际插入位置由播放器命令传入。[Android 14](/home/duanjb666/.cache/arris-offline-car-e1R1q6/offline-append-red-api34.log) [Android 16](/home/duanjb666/.cache/arris-offline-car-e1R1q6/offline-append-confirm-api36.log) [复现补丁](/home/duanjb666/.cache/arris-offline-car-e1R1q6/offline-append-regression.patch) [Media3 会话实现](https://github.com/androidx/media/blob/1.9.0/libraries/session/src/main/java/androidx/media3/session/MediaSessionStub.java)

`f2e7abc` 的离线 JVM 共 3800 项，零失败，跳过 6 项。Debug Lint、Release Kotlin 编译、Release Lint 与 R8 通过。Android 14 和 16 的缓存清理各通过 3 项，独立媒体服务换网各通过 3 项，播放归属各通过 2 项。Android 16 的实时通知通过 1 项，系统限制导致 1 项跳过。[JVM、Lint 与编译](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-final-jvm-lint-compile.log) [Release Lint 与 R8](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-final-release-lint-r8.log) [Android 14 换网](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-support-transport-api34.log) [Android 16 换网](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-support-transport-api36.log) [Android 16 实时通知](/home/duanjb666/.cache/arris-offline-car-e1R1q6/replacement-support-realtime-api36.log)

## 12 月 4 日断流续播与选曲交接

无声模拟器从蜂窝切到 Wi-Fi 后，环回 HTTP 测试服务器主动切断正在读取的 WAV 音频，播放器收到连接中断和后续 503。修复后自动恢复沿用中断时的位置、文件版本、车机队列和原到期时间。替代链接尚未返回时再次重建服务也能续播。手动暂停保留断点，播放键才会接续。Android 14 和 16 均通过定向验证。[Android 14](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/repeat-restart-settled-api34.log) [Android 16](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/repeat-restart-final-api36.log)

首个音频字节到来前失去默认网络也进入等待。离线期间保留队列和断点，完整缓存或默认网络就绪后恢复。Android 14 和 16 用延迟 HTTP 响应复现当时没有缓存，验证离线期间没有重新取链，恢复 Wi-Fi 后仍播放原曲及原下一首。[Android 14](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/first-byte-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/first-byte-green-api36.log)

重建服务把取链交给手机队列后，查找和重试继续使用原到期时间。Android 14 验证第二次重建可从已保存的位置恢复，到期会取消挂起的查找。新车机选曲开始取链时即撤销上述旧意图，也取消已在查找替代链的车机断流恢复。独立媒体服务的暂停和停止会取消另一控制器尚未完成的选曲。[手机队列](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/phone-recovery-verified-api34.log) [选曲交接](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/takeover-green-api34.log) [独立媒体服务](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/headless-interrupt-green-api34.log)

即使 Media3 仍处于 HTTP 缓冲，尚未给出失败回调，恢复循环也会等默认网络重新可用。无声 Android 14 的 5 项定向验证覆盖挂起响应、首字节前断网和原有后台恢复。另用真实 TCP 重置确认没有 HTTP 状态码时仍能从断点恢复，并确认服务端明确返回 403 后会撤销自动续播资格。[缓冲回归](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/offline-buffering-final-api34.log) [TCP 重置与 HTTP 状态](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/audio-failure-types-api34.log)

当前实现的离线 JVM 共 3800 项，零失败，跳过 6 项。Debug Lint 零错误，Release Kotlin 编译、Release Lint 与 R8 通过。[JVM 和构建](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/latest-jvm-lint-compile.log) [Release Lint 和 R8](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/latest-release-lint-r8.log)

Android 16 在 `e12de3e` 通过后台队列 163 项、缓存清理 3 项、独立媒体服务双向换网 1 项和前台播放归属 2 项。实时通知通过 1 项，另 1 项因系统未开放晋升通知跳过。实体车机和真实移动弱网待验证。[后台队列](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/broad-background-api36.log) [实时通知](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/broad-realtime-api36.log)

Android 14 在 `89f55a5` 通过后台队列 168 项、缓存清理 3 项、独立媒体服务 3 项和前台播放归属 2 项，各组零失败。[后台队列](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/final-background-api34.log) [独立媒体服务](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/final-transport-api34.log)

同一份安装包 `ccdae2e` 在 Android 14 和 Android 16 各通过后台队列 171 项、缓存清理 3 项、独立媒体服务 3 项和前台播放归属 2 项，两套全量均已结束且零失败。Android 16 实时通知通过 1 项，系统未开放晋升通知的 1 项跳过。[Android 14 后台队列](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/current-background-api34.log) [Android 16 后台队列](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/current-background-api36.log) [Android 16 实时通知](/home/duanjb666/.cache/arris-stream-handover-xnk3fz48/current-realtime-api36.log)

下一轮先回收最新全量回归，再核对车机仅凭媒体 ID 在离线且无可播缓存时的首次选曲。`ControllerMediaResolver` 的该分支会直接调用音源。现有模拟器用例中部分音源返回本地测试音频，仍需验证真实离线入口和恢复默认网络后的行为。

## 12 月 3 日晚间换网验证与交接

离线 JVM 共 3800 项，零失败，跳过 6 项。Debug Lint 零错误，Release Kotlin 编译、Release Lint 与 R8 通过。[JVM 和构建日志](/home/duanjb666/.cache/arris-handover-u06yd9st/final-jvm-lint-release-compile.log) [Release Lint 和 R8](/home/duanjb666/.cache/arris-handover-u06yd9st/final-release-lint-r8.log)

Android 14 和 16 无声模拟器各通过后台队列 159 项、缓存清理 3 项、前台播放归属 2 项和独立媒体服务双向换网 1 项。Android 16 实时通知另通过 1 项，系统未开放晋升通知的 1 项跳过。下一轮核对换网时已有的音频连接中断后能否保留断点。实体车机和真实移动弱网待验证。[Android 14 后台队列](/home/duanjb666/.cache/arris-handover-u06yd9st/final-background-api34.log) [Android 16 后台队列](/home/duanjb666/.cache/arris-handover-u06yd9st/final-background-api36.log)

## 12 月 3 日车机待补齐的后续曲目随新默认网取链

无声 Android 14 复现车机当前曲目已起播、原下一首的蜂窝取链仍挂起，切到 Wi-Fi 后下一首无法及时入队。前后待补齐的曲目现在按当前默认网络解析，并沿用原查找期限。Android 14 和 16 各通过 5 项定向验证，确认当前进度持续前进、下一首就绪后按原顺序接续，以及更后面的慢请求保持独立。[Android 14](/home/duanjb666/.cache/arris-handover-u06yd9st/successor-handover-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-handover-u06yd9st/successor-handover-green-api36.log)

## 12 月 3 日普通播放错误的在线恢复会随默认网切换

无声 Android 14 复现车机在普通媒体读取失败后在线重新取链，从蜂窝切到 Wi-Fi 时旧请求仍挂起。现在所有已在线发起的服务恢复请求都核对发起时的默认路由。Android 14 和 16 各通过 5 项定向验证，确认切网后沿原 4 秒断点和队列继续，账号切换、缓存缺口恢复及暂停重建也通过。[Android 14](/home/duanjb666/.cache/arris-handover-u06yd9st/ordinary-recovery-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-handover-u06yd9st/ordinary-recovery-green-api36.log)

## 12 月 3 日换网时车机追加项可继续入队

无声 Android 14 复现车机追加一首歌时蜂窝取链一直挂起，切到 Wi-Fi 后追加迟迟没有完成。追加现在与点播共用按默认网络取链的入口，沿用原查找期限。Android 14 和 16 各通过 5 项定向验证，确认当前歌曲的进度持续前进，新曲只追加一次，原来的下一首仍排在新曲之前。[Android 14](/home/duanjb666/.cache/arris-handover-u06yd9st/append-handover-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-handover-u06yd9st/append-handover-green-api36.log)

## 12 月 3 日迟到的连接结果归属发起时的默认网络

离线 JVM 用 OkHttp 拦截器挂起一个取链请求，刷新路由记录后才返回 HTTP/2 流重置。旧实现把这个失败写进新路由的协议偏好，并发起额外的 HTTP/1.1 读取。现在协议回退和地址族记录都核对请求发起时的路由代次。28 项定向 JVM 验证通过，覆盖迟到结果、同路由回退和新路由的地址族偏好。[离线 JVM 日志](/home/duanjb666/.cache/arris-handover-u06yd9st/late-transport-green-jvm.log)

## 12 月 3 日车机独立运行也会刷新换网前的传输记录

无声 Android 14 仅绑定媒体服务，复现蜂窝切到 Wi-Fi 后仍继续沿用前一张网的地址族和 HTTP/1.1 偏好。媒体服务和手机播放共用按默认网络刷新连接的入口，车机重新取链前会先准备当前路由。Android 14 和 16 各通过独立媒体服务双向切网及 5 项队列回归。默认网丢失回调直接撤销旧查找，系统暂时阻止访问时仍保留该网络身份。[Android 14 媒体服务](/home/duanjb666/.cache/arris-handover-u06yd9st/headless-handover-final-api34.log) [Android 16 媒体服务](/home/duanjb666/.cache/arris-handover-u06yd9st/headless-handover-final-api36.log)

## 12 月 3 日车机点播取链会随默认网络交接

无声 Android 14 复现车机新选曲仍在蜂窝取链，切换到 Wi-Fi 后请求继续挂起。点播现在沿用一个取链时限，按当前默认网络重试同一个选曲意图。Android 14 和 16 各通过 7 项定向验证，覆盖等待期间上一首继续播放、链接就绪后从指定的 8 秒起播、继续下一首，以及账号变化和迟到的手机选曲。[Android 14](/home/duanjb666/.cache/arris-handover-u06yd9st/selection-handover-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-handover-u06yd9st/selection-handover-green-api36.log)

## 12 月 3 日运行中的缓存缺口恢复会跟随默认网络交接

无声 Android 14 复现运行中的车机队列从缓存缺口联网恢复，蜂窝取链在切到 Wi-Fi 后仍挂起。服务现在放弃旧路由的取链和迟到结果，使用新路由继续恢复。Android 14 和 16 各通过 5 项定向验证，覆盖原断点和下一首、真正断网、离线补缓存和暂停后恢复。JVM 核对只有验证状态变化时不会把同一默认网当作新路由。[Android 14](/home/duanjb666/.cache/arris-handover-u06yd9st/live-handover-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-handover-u06yd9st/live-handover-green-api36.log)

## 12 月 3 日蜂窝切到 Wi-Fi 时车机重建会重新取链

无声 Android 14 复现车机重建时的蜂窝取链挂起。默认网络切到 Wi-Fi 且应用收到的路由全程在线，原请求仍未取消。重建现在按实际默认网络重试，连续在线的交接共用原取链时限。Android 14 和 16 各通过 6 项定向验证，新取链使用 Wi-Fi 音质，从原 8 秒断点恢复并保留下一首。[Android 14](/home/duanjb666/.cache/arris-handover-u06yd9st/continuous-handover-green-api34.log) [Android 16](/home/duanjb666/.cache/arris-handover-u06yd9st/continuous-handover-green-api36.log) [Android 默认网络文档](https://developer.android.com/develop/connectivity/network-ops/reading-network-state)

## 12 月 3 日全量回归与下一轮断点

Android 14 和 16 无声模拟器各通过后台队列 153 项、缓存清理 3 项和前台播放归属 2 项。Android 16 的实时通知另通过 1 项，系统未开放晋升通知的 1 项跳过。[Android 14 后台队列](/home/duanjb666/.cache/arris-paused-restart-TwIbjP/final-background-api34.log) [Android 16 后台队列](/home/duanjb666/.cache/arris-paused-restart-TwIbjP/final-background-api36.log)

离线 JVM 共 3797 项，零失败，跳过 6 项。Debug Lint 零错误，Release Kotlin 编译、Release Lint 和 R8 通过。[JVM、Debug Lint 和 Release 编译](/home/duanjb666/.cache/arris-paused-restart-TwIbjP/final-jvm-lint-release-compile.log) [Release Lint 和 R8](/home/duanjb666/.cache/arris-paused-restart-TwIbjP/final-release-lint-r8.log)

下一轮核对默认网在 Wi-Fi 与蜂窝之间连续切换时，车机在途取链和已播放队列的断点归属。实体车机和真实移动弱网待验证。

## 12 月 3 日车机新选曲取链时淘汰手机的迟到结果

无声 Android 14 复现先从手机选曲，再从车机选曲，车机仍在等待链接时，手机迟到的结果会替换在播项。车机选曲现在在开始取链时就接管待提交的播放意图。Android 14 和 16 各通过 5 项定向验证，覆盖迟到手机结果、随后车机起播，以及车机取链期间的账号变化和保留下一首。

在播放时间线为空、车机取链未完成时先按播放，Android 14 和 16 均在链接就绪后开始播放新选曲。这个用例与播放前已安装曲目的场景分别保留为回归验证。

## 12 月 3 日车机缓存恢复到期时取消在线取链

无声 Android 14 复现缓存缺口重建服务后已开始在线取链，原恢复期限过去，旧请求仍挂起。原期限现在覆盖车机重建的取链过程和切网后的等待。Android 14 和 16 各通过 6 项定向验证，确认到期会取消请求，期限内补齐缓存与手动重新续播均可接回原队列。

## 12 月 3 日新选曲开始加载后保持续播归属

无声 Android 14 复现在手机发起新选曲后，旧车机队列换到下一首时会重新登记为系统续播。旧队列现在可以继续播放，新选择开始后由新选择或之后的手动播放取得续播资格。Android 14 和 16 各通过 6 项定向验证，覆盖旧队列自然推进、显式播放接回该队列和新歌曲取得续播资格。

## 12 月 3 日暂停超过缓存恢复期限后可手动续播

无声 Android 14 复现暂停时间超过原自动恢复期限后，手机和车机的播放键无法重新等待原曲。显式播放现在沿用原断点和队列，重新开始一次有期限的缓存等待。Android 14 和 16 各通过 7 项定向验证，覆盖过期记录仍保持暂停、任一播放键接续后来补齐的缓存，以及原下一首和普通离线续播。

## 12 月 3 日车机重建取链时失去默认网络可改用本地缓存

无声 Android 14 复现播放服务重建后在线取链，默认网络断开时旧请求继续挂起。服务现在取消在途取链，按当前网络重新核对缓存。Android 14 和 16 各通过 6 项定向验证，覆盖断网后补齐缓存从 8 秒处起播、保留原下一首，以及在线恢复、账号变化和新选曲撤销旧等待。

## 12 月 3 日服务重建后可继续跳过禁播试听

无声 Android 14 复现车机在跳过禁播试听、等待原下一首时重建服务，系统续播与暂停后手动播放均会失去待接续的队列。服务现在保存跳过位置和原队列。Android 14 和 16 各通过 7 项定向验证，确认系统重建后从原下一首的开头播放，用户暂停后则由播放键接续，并可回到仍可播放的上一首。

## 12 月 3 日暂停后冷启动可用缓存和车机队列接续

在无声 Android 16 上，车机队列遇到音频缓存缺口，暂停后保存 8000 毫秒和两首队列。补齐缓存、退出服务并结束应用进程后，系统保持暂停，直到显式按车机播放。新进程从 8000 毫秒读到完整标准档，并能切到原下一首。[冷启动记录](/home/duanjb666/.cache/arris-paused-restart-TwIbjP/manual-process-resume-api36.json)

## 12 月 3 日运行中的车机缓存缺口暂停后可跨服务退出接续

无声 Android 14 复现车机队列在音频缓存缺口暂停后，服务退出，再按播放丢失断点和原下一首。服务现在保留这次显式暂停对应的续播资格。Android 14 和 16 各通过 5 项定向验证，覆盖服务退出后补齐缓存、暂停期间保持静止、显式播放时沿用原断点与原下一首，以及已有的手机和车机续播入口。

## 12 月 3 日等待中的车机列表暂停后可跨服务退出接续

无声 Android 14 复现离线重建等待期间主动暂停，服务退出后再按播放会从零打开单曲。现在暂停把原曲、断点和队列保留给下一次显式播放，新选曲会撤销保存的续播资格。Android 14 和 16 均验证缓存到齐时保持暂停，随后从手机或车机按播放，恢复原来的约 8 秒位置和下一首。每台通过 6 项定向验证，包含新选曲撤销旧等待。

## 12 月 2 日暂停打断缓存检查后可以手动重试

无声 Android 14 在缓存查找等待索引时发出暂停，完整文件仍在盘上，再点播放却不重新核对。现在只有完成且没有可用文件的检查才记录本次缓存状态。Android 14 和 16 均验证暂停撤销自动恢复，车机再次点播放时重新检查并恢复原曲和下一首。

## 12 月 2 日普通离线重建暂停后可用播放键恢复

无声 Android 14 复现普通离线重建期间暂停，缓存随后写好，车机播放键丢失原队列，手机按钮仍可能发送暂停。服务在显式暂停后保留待恢复队列，应用同步暂停状态。Android 14 和 16 均验证缓存到齐仍保持安静，随后用任一播放键从保存位置续播并保留原下一首。

## 12 月 2 日普通离线重建会响应后来写入的首份缓存

无声 Android 14 复现服务按普通播放记录重建，选中曲目当前无缓存，即使稍后写入完整文件仍等待联网。普通重建现在与缺口等待共用恢复输入的观察，收到缓存变更时复核选中曲目。Android 14 和 16 均验证手机与车机保持断网，从 8 秒新缓存处恢复并能切到原下一首。旧的在线恢复、暂停撤销和超时用例继续通过。

## 12 月 2 日离线等待期间关闭试听后从完整整曲开头播放

无声 Android 14 复现试听在 8 秒处遇到缓存缺口，已有完整整曲时关闭试听仍持续等待。关闭试听后，缓存查找允许使用完整整曲版本，重建服务也监听试听设置。Android 14 和 16 均验证运行中的手机服务和重建后的车机服务从标准档整曲的开头播放，保留原下一首。首选档的整曲只有前缀时仍选用完整文件。

## 12 月 2 日缓存重新获得播放资格后唤醒续播

无声 Android 14 复现完整音频落盘时仍有不可播标记，随后清除标记却没有唤醒等待。缓存更新通知现在也覆盖恢复播放资格的情况。Android 14 和 16 均验证标记有效时保持等待，明确恢复资格后离线续播，并可继续原下一首。覆盖运行中的手机服务和重建后的车机服务。

## 12 月 2 日 Android 16 实际重启进程后可离线使用新补齐的缓存

在无声 Android 16 上，手机在 WAV 首尾均有缓存、中间缺段的 8000 毫秒处读错。结束应用进程后，系统自行将播放服务从 PID 9374 重启为 9502。新进程保留 8000 毫秒断点和原等待期限。通过 Media3 数据源提交完整标准档后，仍在断网状态从 8000 毫秒开始播放，并可切到队列中的原下一首。[系统与播放器日志](/home/duanjb666/.cache/arris-gapped-recovery-H0j2WR/gapped-process-activity-api36.log) [结果记录](/home/duanjb666/.cache/arris-gapped-recovery-H0j2WR/gapped-process-fill-api36.json)

## 12 月 2 日关闭试听时可使用整曲缓存尾段

无声 Android 16 复现从 17 秒离线起播时，连续缓存的试听抢占了可读的整曲尾段。指定非零起点时先查符合试听设置的候选，保留只有试听时所需的提示信息。Android 14 和 16 均验证手机与车机从起播入口和服务重建入口打开整曲尾段，原有无试听尾段和同版本完整缓存用例也通过。

## 12 月 2 日在线取链失败后可使用完整缓存续播

无声 Android 14 复现服务续播时音源无链接，或只返回已关闭的试听，忽略已缓存的完整音频。播放服务现在共用点播的取链与缓存回退策略，按文件版本选择完整缓存。Android 14 和 16 均验证手机在线返回试听、车机返回试听或无链接时，继续同一曲和原队列。没有合规缓存时继续按原试听设置处理。

## 12 月 2 日重建后暂停等待仍可手动恢复车机队列

无声 Android 14 复现服务在缓存缺口后重建，暂停等待再点播放时，原车机列表没有恢复。服务现在保留受播放意图与等待期限约束的续播记录。Android 14 和 16 均验证暂停后联网保持安静，手机或车机随后点播放，从约 8 秒恢复原曲并能前往原下一首。新的手机点播、自动等待过期以及普通离线列表的暂停继续通过定向回归。

## 12 月 2 日使用 Android 回调传递的默认网络状态

无声 Android 16 的回归中，Wi-Fi 断开后有一次在途取链未取消。另一次探针记录显示，应用收到掉线回调时同步查询仍返回同一 Wi-Fi 在线。现在观察器通过系统传来的网络能力、访问阻断状态和掉线事件更新默认路由，并按网络身份忽略已切出的路由事件。Android 14 和 16 均验证掉线取消在途取链，联网后恢复原断点。[探针日志](/home/duanjb666/.cache/arris-gapped-recovery-H0j2WR/route-probe-events-2-api36.log) [Android 回调文档](https://developer.android.com/reference/android/net/ConnectivityManager.NetworkCallback)

## 12 月 2 日等待期间补齐音频后离线续播

无声 Android 14 复现读到缓存缺口后，新文件已完整落盘仍等待网络。Media3 提交片段或更新文件长度后，等待中的服务复核可用缓存。Android 14 和 16 均验证手机和车机在原服务及重建后保持离线，从约 8 秒处打开同版本完整标准档，并保留原来的下一首。没有完整缓存时仍按原期限等待。

## 12 月 2 日断流恢复与 Media3 共用音频缓存键

无声 Android 14 用 B 站格式的媒体地址复现已有缓存开头时，断流恢复无法定位 Media3 保存的片段。现在两处共用缓存键规则。Android 14 和 16 均验证读到缺口时进入离线等待，联网后带原 B 站曲目载荷从 8 秒续播。验证范围为运行中发生读错后的续播。

## 12 月 2 日非零起点可使用缺段后的缓存尾段

无声 Android 14 复现 WAV 只缓存前 8 秒及 16 秒以后的数据时，手机和车机均无法直接离线从 17 秒起播，重建服务也无法恢复。指定非零位置时，在连续前缀和同版本完整缓存之后检查带文件开头的其他缓存，由 Media3 实际读取目标位置。Android 14 和 16 均验证四条入口从缓存尾段起播。原有从头播放及完整缓存的检查仍适用。

## 12 月 2 日音频中间缺段也保留离线恢复意图

无声 Android 14 复现音频首尾有缓存时，手机和车机在中间缺段的 8 秒处报错，续播没有进入离线等待。读取错误现在检查是否已落盘部分字节。Android 14 和 16 均从原断点联网继续并播放原下一首。定向回归同时核对完整文件、只缓存开头，以及写入尚未提交的范围。

## 12 月 2 日回归结果和下一轮断点

Android 14 和 16 无声模拟器均通过后台队列 112 项、缓存 3 项和前台播放归属 2 项。试听缓存夹具清理初始状态后，在两台各连续通过两次。Android 16 的实时通知另通过 1 项，另 1 项因系统未开放晋升通知跳过。JVM 共 3797 项，零失败，跳过 6 项。Debug Lint 零错误，Release Kotlin、Release Lint 和 R8 通过。

下一轮核对音频首尾已缓存而中间缺失时的断流恢复。实体车机与真实移动弱网仍待验证。

## 12 月 2 日重建时可使用等待期间新增的完整缓存

无声 Android 14 复现缓存缺口等待后已经有同版本完整缓存，服务重建仍等待联网。现在重建前核对同版本完整缓存，命中便从原断点恢复。Android 14 和 16 均验证手机和车机能在完全离线时使用新缓存，并继续原来的下一首；过期等待记录按原期限停止恢复。

## 12 月 2 日离线指定起播位置也优先同版本完整缓存

无声 Android 14 复现手机和车机直接指定从 8 秒开始时，仍打开只存了前 2 秒的首选档。没有保存的文件版本时，离线取链按首选候选的文件版本查找完整缓存。Android 14 和 16 均验证从完整标准档的 8 秒起播，另核对已有断点和不同试听区间。

## 12 月 2 日手机运行中重试按实际文件版本决定起点

无声 Android 14 复现手机缓冲恢复时，整曲和试听互换仍沿用旧的 8 秒起点。手机的重试请求现在随实际媒体项保留文件版本，读错后也能读取服务捕获的位置和文件版本。Android 14 和 16 均验证整曲和试听互换从零开始，同一试听区间继续原位置。

## 12 月 2 日暂停缓存缺口等待后仍可继续车机队列

无声 Android 14 复现等待时主动暂停后，车机播放键丢掉原队列，手机上的播放按钮也可能再次发出暂停。现在暂停撤销自动取链并保留待恢复队列，手机同步实际播放状态。Media3 对空时间线的准备结束也能接回已保存的失败项。Android 14 和 16 均验证暂停期间联网保持安静，随后用任一播放键按原断点恢复并能前往原下一首。

## 12 月 2 日再次断网时取消缓存缺口的旧取链

无声 Android 14 复现网络恢复后发起的取链，在默认路由再次断开时继续悬挂。现在默认路由丢失和账号变化均可取消在途取链，重新联网则按当前账号和原断点接续。Android 14 和 16 均覆盖取消旧请求、再次联网和继续下一首。

## 12 月 2 日 Android 16 在缓存缺口等待时实际重建进程

无声 Android 16 上，手机在 8 秒处读到缓存缺口后进入离线等待。结束应用进程，系统自行重建播放服务，PID 从 6579 变为 6759。新进程离线期间保持原来的 8000 毫秒、等待期限、两首顺序和队列下标，联网后媒体会话仍从 8000 毫秒起播。[系统重启日志](/home/duanjb666/.cache/arris-partial-resume-KPhfi3/actual-cache-miss-logcat.txt)

## 12 月 2 日 HTTP 临时故障保留已有音频缓存条目

无声 Android 14 用回环媒体服务器返回 503，复现 Media3 的通用 HTTP 错误码导致已缓存曲目被排除。播放链现在保留异常中的具体 HTTP 状态，5xx、请求超时、限流和范围错误保留缓存候选资格。Android 14 和 16 的 503 实测以及 JVM 的 403、404 和 416 分类均通过。

## 12 月 2 日缓存缺口等待期间可重建播放服务

无声 Android 14 复现手机和车机在缓存缺口进入等待后，保存的续播资格随空时间线消失。现在保存当时的位置、队列和原恢复窗口的到期时刻。Android 14 和 16 的服务重建测试均确认离线时保留同一断点及到期时刻，联网后从原处继续并播到下一首。暂停和新选曲撤销等待的定向回归通过。

## 12 月 2 日读到离线缓存缺口后等待默认网络

无声 Android 14 复现只缓存开头时，手机两秒后又打开同一份缓存，车机则在断网期间继续向音源取链。确认缺口后，两条路径都由播放服务等待默认网络，再使用原断点取链。Android 14 和 16 均覆盖持续断网超过现有观察期、联网后六秒内发起取链，以及随后播放下一首。

## 12 月 2 日车机音频源错误由播放服务恢复

无声 Android 14 复现车机恢复队列后遇到缓存缺口，手机侧又在两秒后重开同一份残缺缓存。现在由持有车机队列的播放服务恢复音频源。Android 14 和 16 均验证网络恢复后从原断点继续，并能正常前往下一首。

## 12 月 2 日离线恢复断点时优先使用同版本完整缓存

无声 Android 14 复现手机和车机在 8 秒处续播却选中只缓存前 2 秒的首选档位，随后音频数据源因断网读取失败。恢复已保存的断点时，优先使用同一文件版本的完整缓存。无声 Android 14 和 16 均改用完整标准档续播。两台模拟器同时核对只有原区间的前缀时保留原选项，有完整同区间时选中它，关闭试听时仍可使用整曲。

## 12 月 2 日进程重启采用手机队列本次位置

无声 Android 16 上，手机无缝切到第二首后，旧单曲进度仍为 13000 毫秒，服务保存的本次进度为 14 毫秒，队列索引为第二首。结束实际应用进程后，Android 将播放服务从 PID 12655 重启到 12762，媒体会话在第二首从 14 毫秒恢复播放。[系统重启日志](/home/duanjb666/.cache/arris-ordered-restart-bu8AAT/actual-phone-position-logcat.txt)

Android 14 和 16 均通过后台队列 93 项、离线音频缓存 3 项、前台播放归属 2 项，Android 16 另通过实时通知 2 项。JVM 共 3796 项，跳过 6 项，零失败。Debug Lint、Release Kotlin 编译、Release Lint 和 R8 压缩均通过。下一轮核对已缓存音频开头且续播点落在未缓存范围时的数据源与续播行为。实体车机与真实移动弱网仍待实测。

## 12 月 2 日在线返回试听时也能使用已缓存整曲

在线取链取得的是用户已禁用的试听时，手机和车机再查已有缓存。存在可播整曲便用该文件，只有试听时仍由原逻辑判定。无声 Android 14 分别复现手机和车机跳过整曲缓存，修复后在线、离线两种路径均播放标准档的整曲。

## 12 月 2 日手机点播与预载传递实际试听文件属性

手机起播和无缝预载把已确认的文件属性交给 Media3，续播记录随实际媒体项保存。无声 Android 14 用没有离线键的试听链接复现两条路径中实际媒体项缺少试听区间。修复后均保留试听判定和原区间，关闭试听时的已预载项撤销用例通过。

## 12 月 2 日关闭试听时优先使用其他档位的离线整曲

手机和车机的离线查找先寻找可播放的其他缓存文件。只有试听可用时仍交付其属性供原有跳过逻辑判定。无声 Android 14 和 16 验证首选无损档仅缓存试听时，关闭试听后可从标准档缓存播放整曲。JVM 核对开启试听时的原档位优先级，以及只有试听可用时的返回结果。

## 12 月 2 日删除离线曲目时撤销在途缓存写入

删除音频时同时撤销该曲已经取得的写入范围。临时片段完成并仍有效时才写入缓存索引。无声 Android 14 用正式缓存数据源复现删除后，旧读取在关闭时又提交 131072 字节。修复后旧写入不会恢复已删内容，后一次主动播放仍能重新缓存。隔离测试还覆盖清空时尚未开始写入的范围，以及重开缓存时不收录未提交片段。正常离线播放和显式缓存用例通过。

## 12 月 2 日手机续播核对试听与整曲的文件版本

服务保存本次位置时同时记录文件版本。手机重建取链后核对该版本，换成整曲或不同试听片段就从头播放，同一试听区间保留原位置。无声 Android 14 复现完整版与试听互换仍停在旧的 8 秒，修复后两种方向均从头开始，同一片段仍能续播。

## 12 月 2 日手机队列也恢复本次实际播放位置

手机和车机共用服务续播的位置记录。手机重建时按音源与曲目身份恢复，系统继续可以读取只含旧单曲断点的存档。无声 Android 16 复现手机无缝切到下一首后重建会跳回旧的 13 秒，修复后续播本次实际起点。手动暂停、离线重建和车机试听片段的回归同时通过。

## 12 月 2 日进程重启采用车机本次位置

无声 Android 16 的两首离线夹具自动切到第二首，旧的单曲记录已落盘为 13000 毫秒，本次车机位置单独保存为 12 毫秒。结束实际应用进程后，Android 自行将播放服务从 PID 5988 重启到 6088，并从 12 毫秒起播第二首。临时调试探针在验证后移除。[系统重启日志](/home/duanjb666/.cache/arris-ordered-restart-bu8AAT/actual-position-logcat.txt)

## 12 月 2 日手机播放键继续已暂停的车机列表

车机跳过试听后暂时没有已装入的媒体时，手机播放键也先把请求交给持有待播队列的服务。无声 Android 16 复现车机暂停后从手机点播放无法接续，修复后从原下一首起播，并能回到此前的曲目。车机播放、取消以及新的手机点播仍通过原有定向用例。

## 12 月 2 日车机新切入曲目保存本次播放位置

车机当前曲目、列表和起播位置一起保存，后续位置沿用原有的合并写入。旧版存档仍从单曲断点读取，换成不同文件版本时沿用从头起播的规则。无声 Android 14 复现刚从头开始的曲目在重建后跳到上一次留下的 13 秒。修复后 Android 14 和 Android 16 均验证自然切入和指定 6 秒起点的重建。试听原片段恢复与完整版回退也通过定向回归。

## 12 月 2 日车机正常播放时也先接上已就绪的下一首

补齐当前车机列表时先装入最靠前的可播项，后续查询沿用原截止时间和并发上限。无声 Android 14 和 Android 16 确认可在更后一首仍未返回时自然切到下一首，未完成曲目仍按原顺序保存在续播记录，最终可用媒体控制器前往。挂起、缓存、换号和手动删项回归通过。

## 12 月 2 日车机跳过试听时暂停后还能继续原列表

等待下一首时，暂停取消在途取链并在当前服务中保留待播列表。用户按播放后，按当前账号重新查询原后续曲目。停止或新选曲会撤销此前的等待。无声 Android 16 复现暂停后再按播放无法接续，修复后 Android 14 和 Android 16 均从下一首起播，并可返回此前的可播曲目。

## 12 月 2 日新点播意图即时撤销在线车机续播

服务重建取链期间也监听播放代次与一起听跟随状态。无声 Android 14 将旧曲取链挂起，复现手机已经发起新点播却要等旧请求超时。修复后旧请求立即取消，旧服务续播资格随即撤销。离线等待、换号以及车机暂停用例同时通过。

## 12 月 2 日车机曲终重建先起播已就绪的下一首

曲终后重建播放服务时，优先取得紧接的一首，同时在原有并发上限和截止时间内查询其他候选。下一首就绪即从头起播，正在查询的后续内容继续按序补入。无声 Android 14 复现后一首未返回时下一首也不起播，修复后先播下一首。紧接的一首耗尽取链时限的用例仍能接上后方已取得链接的曲目。

## 12 月 2 日 Android 16 曲终等待时真正重启进程

隔离无声模拟器播放四首离线夹具中的第二首，并让下一首取链挂起。第二首结束后，续播记录标记从下一首继续。断开默认网络并结束测试进程后，Android 自行拉起已启动的播放服务。PID 从 10867 变为 10970，第三首从 0 毫秒起播，落盘的四首顺序不变，下标为 2。调试探针只在临时工作树中运行。旧版存档缺少曲终标记时，实测 Gson 仍读取原下标并将标记视为关闭。[系统重启日志](/home/duanjb666/.cache/arris-progressive-Of4a91/actual-ended-logcat.txt)

## 12 月 2 日播放断流恢复期间换号

服务的断流重试监听当前音源的登录代次。换号会取消仍在等待的旧链请求，在现有恢复窗口里按新账号重取。无声 Android 14 通过实际媒体读取错误复现旧请求一直占用恢复任务，修复后从原来的 4 秒断点起播。旧账号的其他链接仍须通过原有队列校验。

## 12 月 2 日车机手动删项保留原列表的待补曲目

补齐期间，时间线只删去部分已装入项时，按保留项的位置更新下一批的插入点。策略删项和媒体控制器手动删项共用这条路径。无声 Android 14 复现车机删去新追加项时原列表的未完成曲目也消失，修复后验证落盘顺序和实际下一首。试听和登录变更删项回归同时通过。

## 12 月 2 日车机主动点播等待时跟随新登录

按媒体 ID 选择曲目也监听音源登录代次。换号后取消未返回的旧请求，在剩余时限内用当前账号重新取得所选曲目的链接。无声 Android 16 复现旧请求仍挂起，修复后取得新链接并从指定的 6 秒位置起播。后台重建和待播换号定向用例同时通过。

## 12 月 2 日断流后跳过试听时等待尚未补齐的下一首

当前车机文件出错，重取后只有已禁用的试听时，继续查询原列表中尚未完成的后续曲目。仍有效的前序项可以返回播放。无声 Android 14 用实际媒体读取错误复现恢复后整个列表停住，修复后下一首从头播放。车机在等待期间暂停会取消接续。

## 12 月 2 日跳过车机试听时并行查找后续曲目

车机主动点播被禁用的试听和服务重建时确认试听受限，均使用有界并发查询候选后续曲目。无声 Android 14 分别复现第一首候选取链挂起时后面的整曲没有发起请求。修复后两条路径都能播放已有结果的整曲，从 0 开始。未确认受限的重建用例仍停在原选择。

## 12 月 2 日试听和账号筛选保留车机待补曲目

服务撤销已经装入的试听或旧账号链接时，同时更新补齐任务中的时间线和待播插入位置。无声 Android 16 复现关闭试听后丢失同时在取链的其他曲目。修复后 Android 14 与 Android 16 均确认已撤销的试听不会起播，其他曲目保持原有顺序，旧账号链接撤销用例通过。

## 12 月 2 日车机待播项取链超时后的缓存回退

批量取链超时后，对尚未完成的待播项检查本地文件，再把可播放的结果按原顺序入队。无声 Android 14 复现下一首有完整缓存却被越过。修复后先播缓存中的下一首，再播更后方已经取得的网络项。缺少缓存的挂起项仍会让出位置。

## 12 月 2 日车机曲终等待时从下一首恢复

当前曲目已播完且仍在等下一首取链时，保存从后续曲目继续的意图。旧记录缺少该字段时沿用原曲续播。无声 Android 14 与 Android 16 验证等待期间重建服务，下一首从头开始并恢复四首的顺序。Android 14 又确认主动暂停会撤销落盘的自动接续意图。

## 12 月 2 日新点播意图撤销离线等候中的旧续播

等待默认网络时也监听全局播放代次。手机新的选曲意图一经登记便撤销旧续播资格。无声 Android 14 与 Android 16 验证新曲尚未取得、网络随后恢复时，旧曲没有重取链接或自动起播。

## 12 月 2 日车机取链超时后检查本地文件

单项网络查询用完原有时限时，对同一个媒体 ID 再查本地文件，沿用账号归属和试听设置。无声 Android 14 与 Android 16 均验证音源挂起到底时能从本地完整文件的 6 秒位置播放。

## 12 月 2 日车机在线取链未返回可播地址时使用缓存

车机点播与后台重建共用远程取链失败后的缓存回退。无声 Android 14 在默认 Wi-Fi 路由可用时让音源返回空链接，验证媒体控制器改播本地完整文件，仍从指定的 6 秒位置开始。

## 12 月 2 日应用替换车机链接沿用同一文件断点规则

应用提交同曲的新链接时，服务也核对更新前后的文件属性。无声 Android 14 验证换到同一试听保留 8 秒，换到完整版从头播放并撤销旧断点，三首列表与当前游标仍保留。

## 12 月 2 日车机主动点播复用已有离线文件

默认路由断开时，按媒体 ID 点播先查询本地音频索引和缓存，沿用重建时的文件证据。无声 Android 14 验证媒体控制器从缓存中的 6 秒位置起播全曲，音源没有收到取链请求。两条网络链接的对照用例显式准备自己的网络与缓存条件。

## 12 月 2 日车机补齐期间继续接受队尾追加

原列表尚有曲目在取链时，队尾追加仍然提交。未就绪的原曲保留在追加项之前，实际在播位置保持不变，换当前链接时沿用同一插入位置。无声 Android 14 核对落盘顺序，并实际切到原后续曲目，再切到追加曲目。

## 12 月 2 日补齐车机队列时用新账号取链

补齐阶段监听本批涉及的音源登录代次。账号变化会取消旧请求，并在原截止时间内重取待播链接。无声 Android 14 验证挂起的旧查询被取消，两首后续曲目使用新链接，当前曲目和原播放位置保留。

## 12 月 2 日车机取链与播放器职责拆分

媒体项解析、离线文件证据、账号核对和取链时限移到 `ControllerMediaResolver`。播放服务负责队列的选择、补齐和实际安装。离线 JVM、Lint、Release Kotlin 编译通过，无声 Android 14 定向验证取链、试听、离线证据和前台播放归属。

## 12 月 2 日 Android 14 真正重启播放进程

在隔离的静音模拟器中播放四首离线夹具的第二首，写入 8 秒位置后结束应用进程。Android 自行重启已启动的服务，播放进程从 15649 变为 15785。媒体会话报告第二首从 8000 毫秒起播，落盘列表仍为四首，当前下标为 1。临时探针只用于隔离调试构建，验证后已清理。实体车机和真实弱网仍需实测。[系统重启日志](/home/duanjb666/.cache/arris-progressive-Of4a91/sticky-confirmed-logcat.txt)

## 12 月 2 日车机换掉错误链接后恢复待补齐曲目

当前文件报错时，随车机列表保存尚未补入的曲目引用，并取消旧请求。取得同一首的新链接后重新补齐。无声 Android 14 用不存在的本地媒体复现真实 Media3 错误，再经应用换链确认原列表顺序和当前曲目恢复。

## 12 月 2 日补齐列表时保留慢请求后方的可播项

补齐前序和后续曲目使用仓库已有的限并发取链，仍沿用同一截止时间并按原顺序提交。无声 Android 14 复现某首后续请求始终挂起时，更后面一首一直没有发起取链。修复后该曲目在时限内取得链接，曲终继续播放。

## 12 月 2 日手机队列离线等待期间保留续播资格

手机队列和车机共用服务等待默认网络的恢复资格。有离线文件时沿原路径起播，缺文件时等待连接并保留断点。无声 Android 14 复现手机队列等待时再次重建导致资格丢失，修复后联网时仍从原曲 8 秒和原队列游标继续播放。

## 12 月 2 日车机主动点播也先起播所选曲目

按媒体 ID 点播列表中的曲目时，选中项取得链接即可从指定位置起播。父列表的其余曲目复用服务续播的补齐流程，等待期间保留队列引用。无声 Android 14 分别挂起前序和后续链接，均能先播放选中项，后续链接到达后验证原列表顺序和下一首操作。

## 12 月 2 日车机在已暂停的队尾追加

Media3 在队尾追加时会短暂同时报告已结束和正在加载。会话只在准备或缓冲时对外报告加载。无声 Android 14 用媒体控制器复现了原来的异常，修复后追加仍保持暂停，手动选择下一首可以正常播放。

## 12 月 2 日新播放意图取消旧车机请求

车机点播和追加同时监听车机选曲与全局播放代次。新请求使原目标失效时，旧取链立即取消。无声 Android 14 用真实媒体控制器验证手机接管能终止挂起的车机点播与追加，旧地址没有写入离线索引。

## 12 月 2 日车机先从原曲起播再取后续链接

重建时当前曲目的链接就绪后立即续播，剩余时限继续取得后续项，再补前序项。原曲已经播完且用户仍要播放时，迟到的下一首从头接续。无声 Android 14 验证在曲终等待时移除任务仍能接续，以及通过媒体控制暂停后只更新列表，保持暂停。

## 12 月 2 日车机先续播再补齐前序曲目

当前曲目和后续项就绪后直接续播。较早的曲目在原取链时限内继续取得，补入列表时保留正在播放的曲目和进度。等待中的前序曲目暂存为续播引用。无声 Android 14 验证前序挂起、补入时保持新断点，以及手机再次点播会取消旧列表的前序请求。

## 12 月 2 日车机续播换号时取消旧请求

续播监听当前曲目音源的登录代次。换号会取消仍在等待的旧请求，用本轮剩余时限重新取链。同账号续期沿用当前播放代次。无声 Android 14 确认旧请求始终不返回时也能用新账号从 8 秒断点恢复，离线和试听回归通过。

## 12 月 2 日车机批量追加保留已经取到的链接

车机批量追加沿用点播和重建的取链时限。在时限内得到的追加项仍按提交顺序入队。无声 Android 14 验证两首待追加曲目中一首的请求挂起时，另一首仍能追加并播放。

## 12 月 2 日试听与完整版切换时的续播位置

播放服务重建和断流恢复按实际文件确认断点归属。相同的试听片段继续沿用断点，换到完整版或不同试听片段时从开头起播，并撤销旧文件的位置。无声 Android 14 验证恢复同一片段、从试听换到完整版，以及从完整版换到试听。

## 12 月 2 日暂停预备的曲目等待实际起播再上报

播放开始上报前核对 Media3 正在播放的曲目。车机预备后停在暂停态时不触发上报，恢复实际播放时触发一次，无缝接续再记录下一首。无声 Android 14 通过本地跨源拦截计数验证时机与去重，测试全程没有真实上报请求。

## 12 月 2 日车机主动点播的取链顺序

车机选中列表中间的曲目时，与服务重建共用取链顺序和批次时限。先取选中曲目和后续项，再取前序曲目。无声 Android 14 验证前序请求挂起时仍从指定位置开始播放，并可切换到已经取到链接的下一首。

## 12 月 2 日车机重建取链途中换号

车机服务重建时，如果当前曲目的音源换号，在原有取链时限内用新账号重新取链，再从原断点恢复。无声 Android 14 用悬挂的旧账号请求复现整段续播结束，修复后验证起播地址和其余曲目均来自新一轮取链。

## 12 月 1 日车机单曲点播后的追加队列

车机单独点一首歌时沿用原先的接续方式。第一次成功追加会撤下手机预载，并让车机列表接管后续导航。无声 Android 14 用媒体控制器验证追加曲目不受手机撤销预载影响，并实际播放下一首和上一首。

## 12 月 1 日车机离线等待期间的再次重建

服务等待默认网络期间保留原断点的重建资格。再次重建后，网络恢复时仍从原曲断点起播。外部媒体控制器暂停会取消等待和重建资格。无声 Android 14 验证连续两次服务重建和等待期间通过媒体控制器暂停。

## 12 月 1 日手机预载响应试听设置

关闭试听会撤销尚未开始的手机预载片段，当前曲目继续播放。重新允许试听时，手机先确认预载仍在播放器里，再决定是否复用。无声 Android 14 覆盖离线试听预载的撤销、重新开启后恢复预载，以及关闭试听后接续下一首完整曲目。

## 12 月 1 日车机重建时跳过禁播试听

原曲在服务重建时被证实只剩禁播的试听片段，列表从后续可播曲目的开头接续，保留仍可播的前序项。普通取链失败仍保留原曲的恢复条件。无声 Android 14 重建用例从原曲 8 秒断点进入，验证下一首从头起播，同时覆盖普通取链失败。

## 12 月 1 日车机待播项随账号和试听设置调整

手机换队列后，已失去播放权的车机追加请求不再交付。试听关闭时剔除车机待播的试听项，音源登录代次变化时撤销该音源已入队的旧链接。当前正在播放的曲目保留。无声 Android 14 验证了晚到的追加请求和混合音源列表的后续导航。

## 12 月 1 日车机重建取链超时

重建先解析当前曲目，再取后续曲目和靠近的历史项。批次到期时保留已取得的有效链接，按原列表顺序装入。无声 Android 14 复现列表前序项一直等待时旧版整批放弃，修复后从当前断点恢复，后两首仍可播放。正常恢复、离线恢复和批量取链换号回归也通过。

## 12 月 1 日车机队列的离线重建

服务重建的取链与手机共用离线文件判据。断网时有缓存便恢复，缺少当前曲目的缓存则保留重建请求，等默认网络恢复。任务移除不结束等待，暂停、停止和新选曲会撤销等待。无声 Android 14 用四首离线文件验证零远程取链，再用无缓存场景验证移除任务后等 Wi-Fi 恢复，从原位置播放重取的链接。

## 12 月 1 日车机列表随服务重建

车机多项列表把曲目资料、当前下标和当前文件属性随服务续播状态保存。播放地址在重建后重新取得。无声 Android 14 用实际媒体控制器在三首列表后追加一首，再重建播放器服务，恢复四首的顺序及原位置。暂停后服务重建保持停止，普通手机队列的重建用例也通过。

车机会话仍可显示实时歌词。媒体项另外保留原始曲名和歌手，返回上一首时从原有资料还原。无声 Android 14 复现歌词成为曲名，修复后返回时正确显示标题，歌词开关回读用例同时通过。

## 12 月 1 日车机断流后跳过试听

关闭试听时，断流重取若只得到试听片段，车机沿自己的队列接上下一首可播项，从 0 开始，保留仍可播的前序项。车机队尾与一起听跟随场景不跳入应用队列。Android 14 无声定向通过车机接续和普通应用的允许、跳过两种试听配置。

## 12 月 1 日车机列表的进程内断流恢复

播放错误清理 Media3 时间线前保存车机列表和当前下标。服务或应用取得当前曲目的新链接后，按断点装回同一位置。恢复时剔除账号代次已变更的链接和已被设置禁止的试听片段。应用撤销自己的预载时保留车机列表。

无声 Android 14 复现了撤销预载和断流重取两条路径各自把三首列表缩成一首。修复后从原断点恢复并可前后切歌。应用同曲换链保留列表，换号后的恢复只装入新账号的链接。

## 12 月 1 日车机列表导航与离线证据

车机提交多项列表时，上一首和下一首按该列表导航，保留已播项供返回。播到队尾后，应用队列不会接管。回到应用主动点播时恢复应用队列导航。无声 Android 14 复现旧版跳到应用队列，修复后验证上一首、下一首、自然结束与应用重新点播。

同一曲目取到两条共用离线键的车机链接时，实际起播把该文件的已知属性随 URL 登记。无声 Android 14 复现旧版把整曲属性改成未知，修复后使用起播文件自身的证据。

本轮最终验证包括 Android 14 无声后台队列 29 项和前台取链归属 2 项。另用真实媒体控制器确认关闭试听时，只提交试听项会保留正在播放的列表。JVM 3,794 项，零失败，6 项跳过。Lint 零错误、89 个警告，Release Kotlin 编译通过。

下一轮从车机多项列表的后台恢复接续。源码中清理失败媒体时保存当前曲目和断点，重新起播会装入单项。还需要验证前后项在断流与服务重建时的保留范围。

## 12 月 1 日应用和车机先后点播

车机批量取链提交前核对点播意图。仍有效的车机选曲接管播放时撤销应用的旧取链和预载。无声 Android 14 通过真实媒体控制器验证两个方向。车机接管后旧的应用请求退出。应用接管后迟到的车机链接没有替换在播项，也没有写入离线索引。

## 12 月 1 日前台取链的账号归属

前台选曲收到迟到取链结果时，先核对播放意图、房间和音源账号。账号已经改变且选曲仍有效时，使用当前账号重取同一首。预载和前台取链写离线索引前使用同一套请求归属校验。无声 Android 14 在线使用本地音频和模拟取链，复现换号后旧链接仍生效，修复后当前账号接管且旧链接未写入索引。

## 12 月 1 日 QQ 静默续期与后台取链

QQ 的票据版本继续约束续期写入和音质证据。播放、下载和预载使用登录代次，同账号成功续期时继续交付已取得的链接。显式登录、替换和登出推进播放代次。续期响应的账号必须匹配当前登录。无声 Android 14 模拟同账号更新，旧版丢弃取链结果，修复后从同一曲目的断点恢复。包含网易云换号和 B 站登出在内的三项定向回归通过，上一批后台队列 27 项通过。

## 12 月 1 日车机 QQ 曲目载荷

车机从本地歌单补齐的 QQ `songmid` 与 `media_mid` 随实际媒体项交给播放服务、应用和续播存储。同曲补齐载荷后重新取得歌词，保留播放进度。无声 Android 14 复现旧版取链参数齐全但播放器与续播记录丢失参数，修复后通过。离线下载回归在同一份模拟器数据上连续通过两次。JVM 3,794 项，零失败，6 项跳过。Lint 89 个警告、零错误，Release Kotlin 编译通过。

## 12 月 1 日车机跳过试听

Media3 批量装入和追加曲目使用当前试听设置。关闭试听时移除试听项，选中的整曲保留断点。若选中项被移除，从其后的首个可播项开头接续。没有后续可播项时保留当前播放列表。无声 Android 14 使用实际媒体控制器验证整曲断点、跳过试听和追加曲目，并复验批量换号与试听标记，共三项通过。

## 12 月 1 日 B 站预载的账号归属

B 站凭据和请求镜像更新后发布登录代次。预载缓存和待播槽按对应音源的账号代次校验，变更时撤下旧预载并从当前账号重新尝试。无声 Android 14 复现旧版退出 B 站后仍保留待播项，修复后 B 站与网易云各通过一项后台登出回归，当前歌曲持续播放。

## 12 月 1 日车机试听与媒体项过渡

车机取链结果把已知的试听或整曲属性附在媒体项上。实际切换后再更新应用试听标记和播放上报门控。无声 Android 14 复现了旧版在后续媒体项取链时提前标记当前歌曲的问题，修复后验证同一首歌的整曲、试听、整曲切换。

## 12 月 1 日车机批量取链的账号交接

车机开始解析列表时记录各音源的账号代次。所有解析完成后再校验代次并装入链接、写离线索引。无声 Android 14 在第二首取链期间换号，旧版仍交付第一首的旧链接，修复后两条旧结果均作废。使用新账号重新解析同一列表，两项正常装入。

后续核对车机试听提示与实际媒体项过渡的时序。

## 12 月 1 日移除最近任务期间的后台恢复

系统移除最近任务时，已启动的播放服务会保留仍处在恢复窗口内且能确认曲目身份的播放。无声 Android 14 实际移除任务，旧版销毁服务，修复后同一个服务从断点恢复。后台队列 22 项通过。JVM 3,794 项，零失败，6 项跳过。Lint 零错误，Release Kotlin 编译通过。

下一轮核对车机批量装入媒体项时的账号代次交接。

## 12 月 1 日能力补查与切网边界

音质能力补查继续使用 1.2 秒等待预算。JVM 拦截器验证起播先返回，补查在独立协程中完成，下一次取链复用结果。换网后的迟到失败在写地址族偏好和冷却前核对默认路由代次，旧请求直接结束。回归覆盖第一次失败和重试失败在切网后返回。

## 12 月 1 日后台恢复的试听与离线索引

后台恢复按常规起播的试听设置处理取链证据。完整曲换成试听片段时从片段开头播放，同一试听片段可以沿用断点。允许试听时，界面显示试听，文件归属随链接写入离线索引。选择跳过时，现有队列闸门决定接续下一首或停下。

无声 Android 14 用本地片段复现旧代码的两种行为并验证修复。允许试听时从 9 秒正片断点切到 0 秒试听，索引记录了片段长度。关闭试听时直接接续第二首。后台队列套件 21 项通过。本批 JVM 3,792 项，零失败，6 项跳过，Lint 零错误，Release Kotlin 编译通过。

## 12 月 1 日换号期间的取链归属

网易云同曲同档的请求按登录代次合并，档位阶梯与能力探测使用发起账号的会话。同账号续期仍可使用更新的凭据。JVM 拦截器阻塞旧请求后换号，新账号独立取链，旧请求的结果无法交付。

服务恢复与车机单项取链也在提交前核对音源账号代次。无声 Android 14 复现旧链接在换号后起播，修复后从当前账号重新取链，旧链接没有进入离线索引。下一步继续查服务恢复的试听标记与缓存键。

## 12 月 1 日后台续播与应用侧重试交接

从 `0020bda` 接续。旧代码在服务从 4 秒断点恢复后，应用仍保留网络等待并继续安排取链，播放进度停在恢复前。现在服务接收新链接时，应用根据曲目、代次与房间校验接管结果，登记新代次和断点，撤销本轮的排队和在途取链。旧代次发出的失败暂停指令由服务拒绝。

无声 Android 14 模拟器复现了旧版进度停滞。新增回归确认续播后应用进度前进，迟到的失败暂停指令作废，曲终正常接上第二首。复用之前的模拟器数据时，旧整曲下载用例因缓存已存在而中断，清理隔离测试数据后全套 18 项通过。JVM 3,791 项，零失败，6 项跳过。Debug Lint 0 错误、89 警告，Release Kotlin 编译通过。

下一轮核对服务侧取链的账号代次、试听标记与离线索引。

## 12 月 1 日后台播放恢复

从 `db2997b` 接续 4.1.14 的后台恢复。服务在播放错误清空 Media3 媒体项前保存曲目身份、取链载荷和断点。发起请求和接收结果使用同一个曲目判定，接收时再次核对播放代次、房间和播放意图。通过应用或系统媒体控件暂停会取消正在进行的恢复。

`PlaybackRecovery` 统一维护 15 秒静音判定、退避和 30 分钟窗口。同曲装入新链接会沿用本轮窗口，网络恢复可跳过退避，实际开始播放或用户重新操作时结束本轮。

隔离 Android 14 使用本地音频和模拟取链。旧代码在 QQ 曲目取链返回后因列表为空丢弃结果，改后从 2,000 ms 断点续播。后台队列套件 17 项通过，覆盖媒体控件暂停取消取链。JVM 3,791 项，零失败，6 项跳过。Debug Lint 0 错误、89 警告，Release Kotlin 编译通过。真机弱网环境待复测。

## 11 月 14 日实时通知设置回读

`c9dac7a` 续接本地 4.1.4 测试包源码 `be59ae3`。系统开关关闭时，仍在进行的任务保留最新通知内容。从系统设置返回时重新核对开关，补发仍在进行且用户未划掉的任务。读回只匹配实时通知通道与本功能的通知 ID。设置页保留三态，未提升时区分系统通知、实时通知开关、通道、无活跃任务和系统未提升。歌曲通知继续显示歌曲名、歌手、可用音质和专辑；专辑空值可回退到媒体项的专辑字段。缓存、识曲、一起听等待和安装包下载沿用各自的任务收尾。

Android 16.1 隔离模拟器，系统页确有 Arris 的 Live updates 开关。关闭时通知未发出且回读对应开关状态。重新打开后真实通知带 `FLAG_PROMOTED_ONGOING`，应用读回「已提升」。另一项用例通过权限闸门夹具验证，返回时即使等待任务没再发进度，也会用最新内容补发，已结束任务不会出现；完成撤回后读回空闲。两组开关状态共 3 项通过。离线 JVM 3,609 项通过、13 项跳过，Debug Lint 0 错误、93 警告，Release Kotlin 编译通过。现有签名 4.1.4 包仍对应 `be59ae3`。 [构建](/home/duanjb666/.cache/arris-live-update.BBGyJR/gradle.log) · [系统设置](/home/duanjb666/.cache/arris-live-update.BBGyJR/promotion-settings.xml) · [关闭开关](/home/duanjb666/.cache/arris-live-update.BBGyJR/when-system-toggle-off.log) · [打开开关](/home/duanjb666/.cache/arris-live-update.BBGyJR/when-system-toggle-on.log)

11 月 15 日收尾时复核了 4.1.4-gpl 签名 APK 与 mapping 的 SHA-256，APK v2 签名校验通过。签名包的构建点为 `be59ae3`，系统设置返回后补发通知的修复已提交到 `c9dac7a`。通知目前以专辑提供歌曲来源信息。 [签名测试包记录](/home/duanjb666/deepseek/arris/dist/v4.1.4-gpl-test/VERIFICATION.md)

离线失败键仍有四个文件的在途改动，分别在 `OfflineUrlStore.kt`、`OfflineCacheDownload.kt`、`PlaybackService.kt` 和 `PlayerViewModel.kt`。上面的回归使用含这组改动的工作树构建。下轮先补同档完整／试听键与 CDN 换签名后的独立回归，确认链接变化时仍共享缓存字节的情况，随后查验写入新字节后解除失败标记的条件。已在工作树外备份这组改动，并核验补丁可应用到 `64329df`。收尾时周额度约 6%。 [离线缓存补丁](/home/duanjb666/.cache/arris-closeout.GxJH1Y/offline-cache-work-in-progress.patch)

## 11 月 14 日后台续播、切网预载与实时通知

从 `a464430` 接续，源码到 `e284586`。本轮在 `refactor/arris-source` 本地提交四组改动，涉及 `app/src` 下 27 个文件。累计从 `b042755` 起，现有生产 Kotlin／Java 文件中 181 / 468 个存在 Git 差异，占 **38.7%**。

| 提交 | 改动和证据 |
| --- | --- |
| `9b48903` | 默认线路变化时先更新连接池、DNS 与传输冷却，再放行下一曲预取。旧版在拦截夹具的冷却窗口内直接丢掉下一曲；两次连续线路变化后新版只向最终线路成功发出一次请求。 |
| `fbd748e` | 沿用 Media3 播放期间的 CPU／网络唤醒锁。媒体前台服务在主动播放或换曲期间采用 `START_STICKY`；系统用空 Intent 重建时，从原曲与队列断点恢复。手动暂停与停止会清除恢复资格。本地 Android 14 重建服务用例从第二首的 8 秒位置恢复、重新装入后续项，并验证暂停后不恢复。该用例直接调用重建回调。 |
| `1e74a08` | 「播放与音质」增加实时通知三态及系统入口。ProgressStyle 使用请求提升 extra、低重要度静音通道。播放卡显示歌名、歌手、可知的音质与专辑，常速长曲使用系统计时。识曲、一起听等待、更新下载和整曲缓存按任务发布与撤回。整曲缓存复用 Media3，QQ／网易仅使用实际取得的非试听音频。 |
| `e284586` | 立即取消整曲缓存时也执行任务收尾，释放槽位后可以开启下一次缓存。 |

Android 16.1 隔离模拟器确认公开 action 打开 Arris 对应的系统通知页，页面含 Live updates 开关。夹具发布的真实通知携带 `FLAG_PROMOTED_ONGOING`，应用读回「已提升」。Android 16.0 镜像的专用 action 无接收方，应用通知路线可打开。Android 14 的隔离回归包括本地 HTTP 整曲缓存，再关掉源端口验证播放从缓存读取。真机 ROM 的胶囊样式、后台冻结策略和被系统终止后的实际调度仍需真机数据。

最终源码全量 JVM 3,609 项通过、13 项跳过，Debug Lint 0 错误、93 警告，Release Kotlin 编译通过。Android 14 的 17 项和 Android 16.1 的 1 项均通过，使用的是取消调度收尾前的 `1e74a08`。本轮额度五小时约 5% 时停止扩展，周窗口约 10%。

[构建日志](/home/duanjb666/.cache/arris-route-recovery.3UzwMj/gradle-final-cancel.log) · [切网旧版](/home/duanjb666/.cache/arris-route-recovery.3UzwMj/reconnect-baseline.xml) · [切网回归](/home/duanjb666/.cache/arris-route-recovery.3UzwMj/reconnect-final.xml) · [Android 14 回归](/home/duanjb666/.cache/arris-route-recovery.3UzwMj/instrumentation-final.log) · [Android 16.1 系统设置](/home/duanjb666/.cache/arris-route-recovery.3UzwMj/promotion-settings-api361.xml) · [通知标记回读](/home/duanjb666/.cache/arris-route-recovery.3UzwMj/live-api361-results.log)

下一轮优先核对厂商把服务冻结但进程仍在时的 READY 时钟与音频焦点，接着处理离线失败键的跨线程读写及重新缓存后失效问题。正式 4.1.3-gpl 仍指向 `83c1faa`。续跑每 305 分钟。

## 11 月 13 日晚离线起播、歌词、波形和切网续查

从 4.1.3-gpl 正式提交 `83c1faa` 接续，验证到 `1d0b180`。本轮 10 个本地源码及回归提交，涉及 `app/src` 下 24 个文件，其中生产源码 14 个、JVM 测试 9 个、Android 测试 1 个。

| 提交 | 查验结果 |
| --- | --- |
| `a169374` | 离线起播按请求档位和完整曲、试听、旧记录的既有优先级探测缓存，首个可播项即返回，省掉候选列表和排序。同曲六种缓存变体的 JVM 对照中，请求档命中的线程分配量从约 864 B 降到 56 B，靠后的回退从约 845 B 降到 152 B。两侧各预热 2 万次后测 10 万次。 |
| `1e2d64f`、`c59629c` | AMLL 和网易云共用读请求协调逻辑，各自隔离。网易云预取与实际起播重叠时共用一次取词和一次缓存写入。取消预取后，仍在等结果的起播可继续。同账号续期可以完成请求，排队的旧账号请求在 Retrofit 拦截器处被拒。保留四次尝试及旧缓存补音译的规则。 |
| `1e8a352` | 实际 `PlaybackService` 离线复现关闭媒体会话歌词后歌名未恢复。现在设置变化立即刷新系统媒体项。关闭时，通知歌词仍更新，当前 `MediaItem` 引用保持稳定。 |
| `2bcfd58` | 媒体歌词时钟在同一行复用发布帧及通知比较键。999 次同句采样复用同一对象，回跳与翻译主行切换仍更新。 |
| `86c56c8` | 波形到达时钟用批次柱序号差计算平均间隔，移除历史批大小的重复求和。256 柱的时间标记从 `LongArray` 改为 `BooleanArray`，数组元素占用从 2048 B 变为 256 B，不含对象头。回归覆盖跨环、无时间戳和不等长批次。 |
| `109fb99` | 用本地 HTTP 拦截器复现旧线路的两次失败在切网后才返回，重新触发 3 秒全局冷却并挡住新线路首个取链。冷却只由同线路代次的失败设置，新线路可立即发起请求。 |
| `9d9240c` | 离线列表在索引未改变时直接复用排序快照。排序顺序、同毫秒时的写入顺序、首次缓存时间和 LRU 规则保持一致。回归覆盖同曲重复写、重排、删除和对账。 |
| `53ff6d6` | 隔离 JVM 在账号已替换、代次通知尚未发出的窗口复现旧响应写入歌词缓存。现在在会话锁内核对并接收条目，整表编码只持有歌词缓存锁。同账号续期保留请求。 |
| `1d0b180` | 离线 URL 和曲目索引由各自存储对象持锁访问，移除内层重复锁。保留写入失败后重试、跨清单删除的锁顺序与存储键。 |

离线全量 JVM 3,608 项通过、13 项跳过，零失败，覆盖 352 个测试类。Debug Lint 0 错误、90 警告。Debug 应用与测试 APK 构建成功，Release Kotlin 编译通过。`53ff6d6` 在隔离 Android 14 模拟器通过 15 项，覆盖媒体会话、后台队列、离线缓存、首页和搜索历史。分配量来自 HotSpot 线程计数，切网回归来自本地拦截。真机网络切换、后台衔接耗时和波形帧率待实测。正式 4.1.3-gpl 仍对应 `83c1faa`。

以重构开始前 `b042755` 为基线，当前 466 个生产 Kotlin／Java 文件中，174 个含累计 Git 差异，占 **37.3%**。新增文件计入，已删除文件与测试文件排除。

[全量构建](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/gradle-final.log) · [模拟器回归](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/instrumentation-final.log) · [会话开关基线](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/session-metadata-baseline.log) · [切网基线](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/route-cooldown-baseline.xml) · [换号基线](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/netease-login-race-baseline.xml) · [换号回归](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/netease-login-race-final.xml)

[离线取链分配探针](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/OfflineRecallAllocationProbe.kt) · [基线分配量](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/offline-rank-baseline.xml) · [改后分配量](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/offline-rank-final.xml) · [离线排序基线](/home/duanjb666/.cache/arris-offline-lyric.m3Vest/library-snapshot-baseline.xml)

下轮从 `PlayerViewModel` 的默认网络变化收集器接续。当前离线预载补发在连接池刷新和冷却重置之前触发，先用本地可控请求核对短窗口及连续两次路线变化。随后查离线失败键在主线程写入、IO 读取的并发边界，以及新缓存是否能替代被判失败的旧文件。`NcrustApplication` 持有队列 ViewModel，移除任务后的连续换曲已在隔离模拟器通过。后台队列下一步核对服务重建后恢复游标及待播项的行为。

## 11 月 13 日收藏、离线缓存、歌词与队列续查

从 `0512ef1` 接续，源码查验到 `8b9b5ae`。本轮 12 个本地提交，涉及 `app/src` 下 32 个文件，其中生产侧 21 个、JVM 测试 9 个、Android 测试 2 个。另同步更新预取入口的仓库说明。

| 提交 | 查验范围与结果 |
| --- | --- |
| `1cb2c57` | 单曲和专辑收藏在本地变更前锁定登录归属。同一条目的云端写入串行，尚未发出的操作合并，任务完成即释放槽位。批量去重后保留顺序。本地拦截生产入口复现旧版换号后发出一次错归属写入、同一曲目写两次。 |
| `6358fe1` | Media3 保留区间可能提前创建缓存键。离线列表保留写入中的曲目元数据，首个片段提交后才显示。隔离模拟器通过真实缓存入口复现并核对。 |
| `9660802` | AMLL 预取和当前曲加载共用同曲下载。重叠预取和起播从两次镜像请求减到一次，仍有等待者时继续，最后一个离开后取消。 |
| `8658d3c`、`8b9b5ae` | 歌词发布省去仅写旧诊断字段的全表编码，历史字段仍可读取。网易云、QQ 与 B 站按当前曲目音源分派。网易云网络请求被取消时立即退出，既有重试与旧缓存回退继续生效。 |
| `9b6f331` | 队列快照相同就只提交游标键。5,000 首队列移动游标三次，整列键写入从 4 次降到 1 次。SharedPreferences 仍负责将更新后的文件写盘。 |
| `a76ad53` | 整张歌单起播时直接使用原队列清除断点。空断点表由读取 5,000 个队列条目降到 0 个，夹具中最后一个断点在第三首时读取 3 个。其他歌曲的断点保留。 |
| `f3aa740` | 将队列、游标和随机轮次合到一个去抖提交，恢复时取同一份快照。已有键与 JSON 可继续读取。离线 JVM 复现旧版分成两次提交，覆盖换模式、坏轮次和过期写入。Android 14 核对随机轮末自动接续。 |
| `abc2356` | 单曲详情页成功路径由两条详情请求收敛到一条，歌词独立发起并随页面取消。删除旧详情 DTO、ViewModel、基线规则与未渲染的译文状态。请求数按生产调用链核对。 |
| `37cdb62`、`8f78d8b` | 清理队列身份中无生产调用的辅助函数、重复说明及预取的未消费结果。保留批次并发上限、失败隔离及父子取消传播，已有去重测试直接断言队列身份。 |
| `b7e9545` | 进入空搜索只读一轮历史，删除一条直接使用该次读取结果，清空只更新对应分区。JVM 验证只读变更分区，并保留跨源同号记录。隔离模拟器验证清空单曲后专辑记录仍显示。 |

离线全量 JVM 3,598 项通过、13 项跳过、零失败，覆盖 351 个测试类。Debug Lint 0 错误、90 警告。Debug 应用与测试 APK 构建成功，Release Kotlin 编译通过。隔离 Android 14 模拟器 14 项通过，涵盖后台队列、随机轮末、离线缓存提交、首页迟到快照和搜索历史。使用虚构账号、本地音频和回环连接。本轮源码只提交到本地分支，未生成新的签名包。

以重构启动前 `b042755` 为基线，在当前仍存在的 464 个生产 Kotlin／Java 文件中，172 个含累计 Git 差异，占 37.1%。新增文件计入，已删除文件和测试文件排除。这一比例衡量文件改动覆盖。

[全量构建](/home/duanjb666/.cache/arris-library-refactor.T2G5J9/gradle-final.log) · [模拟器回归](/home/duanjb666/.cache/arris-library-refactor.T2G5J9/instrumentation-final.log) · [收藏基线](/home/duanjb666/.cache/arris-library-refactor.T2G5J9/favorites-baseline.xml) · [AMLL 基线](/home/duanjb666/.cache/arris-library-refactor.T2G5J9/ttml-baseline.xml) · [队列提交基线](/home/duanjb666/.cache/arris-library-refactor.T2G5J9/shuffle-atomic-baseline.xml)

下轮从 `OfflineUrlStore.recallRecord` 及 `PlaybackService` 的后台起播日志接续。离线回退目前只传一个请求档位，先量同曲多档位、多版本的候选组装与缓存探测次数，保留档位优先、同档完整曲优先和坏文件排除。再核对预取与实际播放并发读网易云 LRC 的次数，保留旧条目音译补齐、失败重试及登录代次约束。真机弱网、切网和后台切歌仍由待测包或后续测试覆盖。本轮性能证据是请求数、队列读取和提交次数。

## 11 月 13 日启动、缓存、网络和统计续查

从 `bbc21de` 接续，源码验收到 `885e22a`。本轮 11 个本地源码提交，涉及 `app/src` 下 40 个文件（生产源码 30 个，测试 10 个）。范围按实际修改和验证记录。

| 提交 | 查验范围与变化 |
| --- | --- |
| `2811757` | `AppWarmup`、`HomeFeed`、`HomeScreen` 和 `SearchScreen` 共用栏目请求。隔离测试让日推等待者在 750 毫秒超时后重进，日推实际发出一次请求，新歌独立就绪。换号后旧结果被拒，失败可以重新请求。 |
| `5120f62`、`ea53bd5` | 首页、搜索和三个详情页的封面按规范化 URL 去重。所有列表共用四个并发名额。前页取消时，仍可见页面能接手同一 URL，回归验证重叠的两个等待者只发出一次接手请求。 |
| `2a0d227` | `OfflineLibrary` 用索引修订号校验 `OfflineAudioCache` 的键快照。回归覆盖在扫描后新增曲目，旧扫描不能删掉它。 |
| `e22c2de`、`3f6cdcd` | 启动页本地恢复等待上限为 3 秒。首页 700 毫秒等待结束后可以先显示空态，离线快照恢复后自动填充。Android 14 上旧接线等不到新歌，修后在同一页面显示。真实 `MainActivity` 冷启动进入库页，切回首页后也读到了预置的虚构磁盘快照。 |
| `4061afe` | `ConnectionWarmup` 从实际在播的网易云媒体地址确定预热目标，复用 `MediaHttp` 的池和 TLS 配置。一次回环连接服务了预热和音频请求，短响应只排空，不解码正文。整次预热限时 5 秒并可取消。 |
| `a9f7c6e` | `HomeSnapshot` 更新栏目时只读归属键，避免每次复制整份 prefs 映射。回归验证保存阶段整表读取为零，损坏的归属字段不会变成游客快照。保留已有键。 |
| `5725e8e` | `StatsStore` 与 `StatsCommitGate` 让统计采样、取快照与清空内存无需等待前一次磁盘提交。阻塞写入的 JVM 夹具在旧代码上领号超时，改后可取得顺序并正确写入最新数据。 |
| `c36e569` | 删除无业务入口的旧歌词请求序号类和只写不读的协调器状态。网易云、QQ 和 B 站仍用曲目身份与请求代次校验，界面沿用歌词就绪与确无内容的状态。 |
| `885e22a` | 离线起播检查在同一缓存状态下用最多两次 Media3 区间查询，省去复制片段树。Android 14 真缓存覆盖中段、空洞、补齐空洞与同曲多档位。 |

离线全量 JVM 3,593 项通过、13 项跳过，零失败。测试总数减少主要来自移除已无调用方的歌词状态及旧缓存片段扫描用例，保留对应请求归属和缓存起播的回归。Debug Lint 0 错误、90 警告，Release Kotlin 编译通过。隔离 Android 14 模拟器 12 项通过。回环连接验证为 HTTP/1.1，真实 CDN、真机切网、启动耗时变化和帧率未实测。4.1.2 正式包仍对应 `50460a5`。

[完整构建日志](/home/duanjb666/.cache/arris-startup-refactor.sY0CZq/gradle-checkpoint.log) · [模拟器回归](/home/duanjb666/.cache/arris-startup-refactor.sY0CZq/instrumentation-checkpoint.log) · [离线首页基线](/home/duanjb666/.cache/arris-startup-refactor.sY0CZq/home-late-baseline.log) · [冷启动烟测](/home/duanjb666/.cache/arris-startup-refactor.sY0CZq/cold-start.log) · [统计阻塞基线](/home/duanjb666/.cache/arris-startup-refactor.sY0CZq/stats-gate-baseline.xml) · [音频回环验证](/home/duanjb666/.cache/arris-startup-refactor.sY0CZq/connection-warmup.log)

下轮从 `LibraryManager` 的单曲、专辑收藏写入接续。初查两套按 ID 串行逻辑存在进程内长期留存的 Mutex 表。先用拦截请求核对同曲连点、换号及批量收藏，确认安全回收或合并的边界。随后检查播放索引早于首个缓存片段提交的时序，以及 `LyricsCache` 同曲主轨、TTML 和来源标记分别写入时的序列化成本。本轮没有对这些待查路径下结论。

## 11 月 13 日播放边界与渲染热路径续查

从 `d5585f7` 接续，验证到 `75deeed`。本轮在 `refactor/arris-source` 本地完成九组源码提交，涉及 16 个源码和测试文件。

| 提交 | 查验范围与变化 |
| --- | --- |
| `509f460` | 顺序播放自然结束或手动跳到队尾时停止，应用、通知和持久化状态一起选回第一首。清除 Media3 的尾曲后，下一次按播放才从第一首起播。隔离模拟器复现了旧版队列与在播身份不一致。 |
| `535bc14` | 码率采样复用选中音轨及已知文件长度。未知长度继续查询，曲目切换后重新读取。500 毫秒采样的 JVM 探针在 120 次取值中只读一次缓存文件长度。 |
| `a8d5932` | 待播按音源登录代次和请求档位校验，账号变化撤销旧待播项。生效音质随默认路由切换时重排，恢复网络时重试此前缺缓存的待播项。隔离模拟器用本地虚构登录态复现并验证网易云登出路径。 |
| `6723ca8` | 一起听成员的下一首随房间及播放界面归属，实际起播后才并入本地队列。隔离模拟器连接回环 LAN 房间，覆盖移除界面时停止自动接本地队列、房主断开时撤销房间下一首并恢复本地待播。 |
| `1bdd6ad` | 单曲无预载重播后重新累计本轮收听时长。进度心跳和曲终共用上报条件，保留试听和累计时长门槛。去掉未读取的辅助任务引用。 |
| `40c61a8` | 缓存管理按 key 读取已缓存字节，避免复制每个档位的片段树。模拟器真实缓存测试覆盖有洞片段和同歌多档位。旧缓存键及索引格式沿用原实现。 |
| `c333918` | 跟唱的行状态与倒计时提示在时间轴构造时准备，帧循环复用对象。JVM 验证 120 帧内复用同一提示，并覆盖回拖与切句时刻。 |
| `17ffd87` | 波形窗口在写入时更新有信号列数，重绘判定从最多读四组各 28 列缩减为最多读四个计数。覆盖暂停、缺样、倍速保留和清空。 |
| `75deeed` | 播放器在同进程直接把播放代次、房间、起播状态交给前台服务，去掉无发送方的等待 URL action 及 Intent 分配。 |

离线全量 JVM 3,607 项通过、13 项跳过。Debug Lint 0 错误、90 警告，Release Kotlin 编译通过。隔离 Android 14 模拟器使用本地音频、虚构账号和回环房间，11 项 `BackgroundQueueTest` 通过。账号验证覆盖网易云登出，QQ 登录代次和 Wi‑Fi／蜂窝的切换走源码及 JVM 核查，真实网络切换和房间快照的端到端传输未复测。波形和跟唱优化验证到绘制前的状态和分配，未做设备帧率测量。4.1.2 正式版依旧对应发布提交 `50460a5`，本轮产出的是后续本地源码。

[离线构建](/home/duanjb666/.cache/arris-queue-edge.SILqz1/gradle-selection.log) · [模拟器验证](/home/duanjb666/.cache/arris-queue-edge.SILqz1/instrumentation-selection.log) · [媒体服务日志](/home/duanjb666/.cache/arris-queue-edge.SILqz1/playback-selection.log)

下轮从 `AppWarmup`、`HomeScreen` 和 `ListPrefetch` 接续。先对照首页首屏等待、登录代次与请求去重，再检查列表封面预取的调度和失败后的重进。随后查 `OfflineLibrary.reconcileAndList` 的缓存键快照与同时发生的播放写入或删除。网络与房间的模拟器边界优先补可复用的本地测试。

## 11 月 13 日后台队列接续

本轮从 `934e3a8` 开始。预载、队列生命周期及媒体服务交接分别提交到本地 `refactor/arris-source`。

| 提交 | 已查验的范围与改动 |
| --- | --- |
| `e942f1e` | 统一 `MainActivity.kt` 的预载参数，保留单曲自预载、乱序轮次和队尾续播的原入口 |
| `8ec5d07` | `NcrustApplication.kt` 持有进程内的播放器。队列、媒体按键、随机轮次和预载由 `PlaybackQueueController.kt` 管理，页面重建后沿用当前队列。取链、重试、试听判定和歌词读取继续用 `PlayerViewModel.kt` 的既有入口。检查了播放器卡片、歌词分享、统计和一起听的接线 |
| `19177fc` | `PlaybackService.kt` 在移除最近任务时保留仍属当前代次的取链与已排队的曲终处理，过期操作仍按播放代次、媒体项和房间归属过滤 |
| `a92df6d` | `PlaybackService.kt` 的码率、断点、媒体面板、桌面组件和卡播观察共用 500 毫秒进度采样。每轮少读两次位置和三次时长，事件触发的刷新仍单独采样 |

Android 14 隔离模拟器断网运行三项 `BackgroundQueueTest`。实际移除 Activity 任务后，有无缝预载与无预载两条路径都从第一首自动播到第三首，重开页面时标题对应真实在播项。第三项在真实服务里模拟取链结果尚未返回，再送入本地缓存地址，验证移除任务期间前台服务能接受当前代次的结果。曲终排队与任务移除恰好同帧的路径做了源码校验。 [模拟器验证](/home/duanjb666/.cache/arris-queue-emulator.phDW5T/instrumentation-final.log) · [媒体服务日志](/home/duanjb666/.cache/arris-queue-emulator.phDW5T/playback-final.log)

离线 JVM 3,603 项通过、13 项跳过。Debug Lint 0 错误、90 警告，Release Kotlin 编译通过。后台验证使用 Debug 测试包，4.1.2 正式包保持原发布产物。 [构建日志](/home/duanjb666/.cache/arris-progress-snapshot.Fjlzpv/gradle.log)

下轮优先覆盖随机轮末、顺序队尾、单曲循环和一起听断开时的后台行为，并验证当前待播链接在账号或网络切换后的归属。随后检查无码率格式的缓存元数据读取。

## 11 月 12 日 20:10 UTC 续查

本轮从 `a4aadf1` 接续，源码验收到 `b540200`。四组改动已分别提交到本地 `refactor/arris-source`。

| 提交 | 已查验的范围与改动 |
| --- | --- |
| `559d54f` | `PlaybackStateManager.kt` 的续播位置读、撤销、写入、批量清理及写盘调度。越界撤销与读取共用位置锁，避免旧读删掉并发保存的新断点。写盘调度与修改按同一顺序执行 |
| `ee140b5` | `MainActivity.kt` 的异步队列恢复与 QQ 身份补全、`PlaybackQueueLogic.kt` 的曲目回查。读盘后按当前播放身份对齐保存游标和随机轮次。`PlaybackQueueLogicTest.kt` 覆盖保留同一曲目的重复项位置 |
| `1706c09` | `MainActivity.kt` 的曲目变化与 Media3 过渡回调共用随机轮次更新，重新洗牌后直接使用生成函数固定在首位的当前项 |
| `b540200` | `PlaybackService.kt` 的过渡回调、码率采样和当前曲目读取复用实际媒体项身份。按 500 ms 心跳计算，连续播放同一项时每分钟减少约 120 次重复身份解析，另省去断点采样中的重复解析 |

离线全量 JVM 3,603 通过、13 跳过。Debug Lint 0 错误、90 警告，与前次相同。Release Kotlin 编译通过。本轮对 Activity 重建和后台队列的验证来自源码调用链及 JVM 索引逻辑。 [离线构建日志](/home/duanjb666/.cache/arris-media-identity.VwWHI8/gradle.log)

下轮从 `PlaybackService.onTaskRemoved`、`PlayerViewModel.onCleared` 和 `MainActivity` 的预载入口接续。移除最近任务后，服务可续播已加入 Media3 的下一项。ViewModel 清理回调后，待播项播完仍缺少继续选曲的入口。先核对任务移除前后预载槽位与队列所有权，再归并队列变更、主动选曲、曲终和进度窗口重复的预载参数传递。保留账号、预载代次、播放模式与当前曲目的校验。

## 当前交付与构建

| 项目 | 版本或提交 | 查验结果 |
| --- | --- | --- |
| 本轮起点 | `068d042`，`refactor/arris-source` | 已有歌词行起点复用 |
| 首轮签名测试包 | 4.1.1-gpl，versionCode 226，`2b47a1f` | JVM 3,595 通过、13 跳过。Lint 0 错误、90 警告 |
| 最新签名测试包 | 4.1.2-gpl，versionCode 227，`e837ea8` | JVM 3,600 通过、13 跳过。Lint 0 错误、90 警告 |
| 签名包之后的源码 | `0221a0e` | JVM 3,602 通过、13 跳过。Lint 0 错误、90 警告。Release Kotlin 已编译 |

主线最低 Android 10（API 29），targetSdk 36。两个 APK 的包名都是 `com.takahashirinta.ncrust`，签名证书与本地 4.1.0 正式包一致。4.1.2 的 APK SHA-256 为 `4fee33d82fd50daa0c17f2dc25096c0bd5f081b0bc54da836a45868749497f15`。

- [4.1.2 签名 APK](/home/duanjb666/deepseek/arris/dist/v4.1.2-gpl-test/Arris-v4.1.2-gpl-release.apk)
- [校验文件](/home/duanjb666/deepseek/arris/dist/v4.1.2-gpl-test/SHA256SUMS) · [R8 mapping](/home/duanjb666/deepseek/arris/dist/v4.1.2-gpl-test/mapping.txt) · [构建记录](/home/duanjb666/deepseek/arris/dist/v4.1.2-gpl-test/VERIFICATION.md)
- [4.1.1 首轮测试包](/home/duanjb666/deepseek/arris/dist/v4.1.1-gpl-test/Arris-v4.1.1-gpl-release.apk)

## 发布状态

- 2026-11-12 已把 4.1.2 转正：tag `v4.1.2-gpl` 打在 `50460a5`，该提交的 `app/` 与 `e837ea8` 逐字节一致，只多 CHANGELOG、README、官网与校验归档。GitHub 与 Gitee 的资产同名 `Arris-v4.1.2-gpl.apk`，10,704,508 字节，SHA-256 `4fee33d82fd50daa0c17f2dc25096c0bd5f081b0bc54da836a45868749497f15`，与测试包一致。
- 官网主推已切到 4.1.2，`latest.apk` 指向它；国内 `/get/*` 302 到 Gitee 的同一资产。
- 为了让 tag 指向「源码 = APK」的提交，`57a9479`、`0221a0e`、`ebbc717` 已变基到发布提交之后，新哈希为 `cc4a647`、`5f3c7e8`、`65a94cb`。这两处播放修复未进本包，等真机复测后随下一版发布。

## 完成范围

原始三项均已进入 4.1.1 和 4.1.2。实机反馈追加的两项，即下一首音频预热和后台封面加载，已进入 4.1.2。源码查验从 `068d042` 起共有 16 个实现、测试及构建提交，涉及 65 个文件。统计以本轮实际提交为准。

| 范围 | 完成内容 | 进入签名包 |
| --- | --- | --- |
| 均衡器 | 系统文件选择器导入、导出 Arris JSON。校验格式版本、十段频率和增益范围，同名不同曲线保留两份。横屏、竖屏和跟唱的按钮共用可滚动预设菜单，选曲线即应用并启用，详细调节入口保留 | 4.1.1 起 |
| 音质 | 将曲库缺档、权限受限和未知分开。网易读取曲库上限及当前登录的可播档位，QQ 使用同一批文件的结果。未知档位显示原名称，实际码率继续取文件参数 | 4.1.1 起 |
| 后台播放 | 前后台交接时核对媒体前台服务。播放或主动缓冲期间移除任务仍保留媒体项，唤醒沿用 Media3。位置及缓冲停止推进时按原曲断点尝试恢复，用户暂停和音频焦点抑制期间不触发自动恢复 | 4.1.1 起 |
| 下一首 | 提前取链，保留一个真正的 Media3 待播项。无缝开启时主动预缓冲开头 12 秒，音频走现有缓存，当前曲加载优先。临近切换时复核链接寿命，旧队列及旧账号预取结果不接管 | 4.1.2 |
| 封面 | 下一首封面与音频取链并行。自然切歌采用同一个已完成或在途的封面任务。位图下采样和通知栏 JPEG 编码放到 IO，切换后只发布当前曲的图 | 4.1.2 |
| 无缝接续重试 | 真实换曲后按曲目重置重试额度，采用该待播项的请求档位和权益；音质上限记录以音源及曲目身份为键 | 4.1.2 后源码 |
| 后台断点 | 由实际播放服务保存当前曲目和位置，正常进度按 5 秒更新，显式暂停、拖动记录最终位置，曲终清除已播完曲目的断点 | 4.1.2 后源码 |

## 已查验的源码路径

- **播放和后台** · 检查 `MainActivity` 的队列交接、`PlayerViewModel` 的播放代次和重试、`PlaybackService` 的前台服务、缓冲、曲终和媒体通知。重点覆盖退后台仍在播的同曲、旧任务取消、预载已完成和仍在途、停止及暂停状态。后台停掉不可见的波形与律动分析，实际音频链继续运行。
- **预取和缓存** · 检查 `PreloadCachePolicy` 的有效期和同档复用、服务端单待播槽位、`OfflineAudioCache` 与 `OfflineLibrary` 的列表对账。离线列表一次加载只复制一次缓存键集合，缓存读取失败保留索引。
- **网络切换和取链** · 检查 `AppForegroundTracker`、`DefaultNetworkObserver`、`RetrofitClient`、`MediaHttp` 和两个音源的取链失败出口。返回前台按实际离开时长处理，IO 清理共享池、网易 HTTP/2 与 HTTP/1.1 池及媒体池，待处理恢复以当时的播放代次为准。QQ 和网易的业务分类随各自请求返回。
- **均衡器和音质 UI** · 检查 `EqualizerScreen`、预设编解码及偏好、播放器入口、`PlayerQualityChip` 和两个音源的证据路径。覆盖文件往返、非法频段、同名保留、权限不足与无文件、确证不足时的展示。

以上是本轮逐调用链查验范围。覆盖数字来自本轮 Git 差异和验证套件，未据此估算整个项目的覆盖率。

## 真机复测与下一轮断点

1. 在 4.1.2 开启无缝播放，放入至少三首未缓存的歌，切到其他应用或锁屏。分别观察曲终自动接续和通知栏手动下一首的声音、标题、封面。用同一队列再测一次缓存命中，记录切换时间和是否出现缓冲。
2. 比较稳定 Wi-Fi、Wi-Fi 与蜂窝切换以及两首不同编码或码率的衔接。手动暂停、其他应用取得音频焦点、移除最近任务分别验证，避免把几种系统状态混在一轮结果里。
3. 跟唱、竖屏和横屏各打开一次均衡器菜单。导出一条自定义曲线再导回，核对频段、同名保存与切换。用同一首明确具有较高档位的歌对照有权限和无权限的账号，再测曲库确实缺档的歌。
4. 最新源码与 APK 的断点在 `e837ea8`。接续先查 `PlaybackService.onTaskRemoved` 与 `PlayerViewModel.onCleared` 之后的连续队列归属。目前移除任务时服务可保留实际在播项和已入队的下一项，后续选曲仍依赖应用队列的回调。另一处是 `PlaybackStateManager.getSongPosition` 在时长不匹配时撤销旧位置的读写窗口。

本轮真机由用户复测。自动验证使用离线 JVM、Lint、签名构建和 APK 元数据检查。Media3 的预缓冲由当前播放的加载状态调度，12 秒是目标值。 [Android Media3 队列预加载](https://developer.android.com/blog/posts/elevating-media-playback-introducing-preloading-with-media3-part-1)

## 接续构建

工作树为 `/home/duanjb666/deepseek/arris/repos/Arris-refactor`，分支为 `refactor/arris-source`。本地 JDK 21 与邻接的 Kanesumi 组合构建已经可用。签名配置从工作树的忽略文件加载，交接产物中没有签名配置内容。

```bash
cd /home/duanjb666/deepseek/arris/repos/Arris-refactor
git status --short --branch
JAVA_HOME=/usr/lib/jvm/java-21-openjdk ./gradlew --offline :app:testDebugUnitTest :app:lintDebug :app:compileReleaseKotlin
```

新包定号先运行 `/home/duanjb666/deepseek/tools/next-version.sh`。确定新版本后执行 `:app:assembleRelease`，用 Android SDK 的 `apksigner verify` 和 `aapt2 dump badging` 核对签名、包名、版本与 API 下限，另存产物和校验值。

[最新源码查验日志](/home/duanjb666/.cache/arris-handoff-source.qkz1po/gradle.log)
