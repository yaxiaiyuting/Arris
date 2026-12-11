# Arris 4.1.15-gpl 验收：熄屏 + 耳机间歇掉播

2026-12-11。Android 10 及以上，versionCode `249`，versionName `4.1.15-gpl`。

- APK 10,966,380 字节，SHA-256 `841ccf2f05dc77c9602a9e06201f08a614d99bc5fcbab5242018c526185e352a`。
- 签名：v2 通过，证书 `e62eca39…bbec82`（与 4.1.0–4.1.14 同一把）。
- `aapt2 dump badging`：`versionCode='249' versionName='4.1.15-gpl' minSdkVersion:'29'`。

## 现场

真机反馈：**熄屏（锁屏）+ 戴耳机**播放一首歌，前几秒正常，**十几秒后开始间歇性掉播**
（声音断一下 / 停住，有时自己恢复）。亮屏时不明显。

## 根因

四层叠加，缺一层都不会是「十几秒 + 间歇」这个形状。

### 1. 一次 10 s 读超时直接判死整首歌（第一声「掉」）

| 环节 | 事实 | 出处 |
|---|---|---|
| 读超时 | `READ_TIMEOUT_S = 10`、`CONNECT_TIMEOUT_S = 6` | `player/MediaHttp.kt` |
| media3 默认重试 | 3 次，间隔 0/1/2 s（`DefaultLoadErrorHandlingPolicy`，`javap` 核对本地 `media3-exoplayer-1.9.0.aar`） | 依赖字节码 |
| 失败出口 | `onPlayerError` → `handleFailedMedia()` → `player.stop()` + `player.clearMediaItems()` | `player/PlaybackService.kt`（`handleFailedMedia`） |
| 缓冲参数 | 30 s 起播阈值 / 60 s 上限 | `buildLoadControl()` |

10 s 读超时 + 4 次尝试 ≈ **10–16 s**，正好是「十几秒」。缓冲还剩几十秒却被整体清空，
所以不是「缓冲耗尽」，是**主动中断**。熄屏后 Wi-Fi 省电 / 复用连接被 NAT 静默丢弃，
正是这条链的触发条件。

### 2. 12 s / 15 s 两个定时器把一次断流放大成「间歇」

- `PlaybackStallDetector.DEFAULT_STALL_MS = 12_000`（2 s 采样）→ `reprepareStalledItem()`：
  `stop → seekTo → prepare`，**每次都是一次可听见的断音**。
- `PlaybackRecovery.DEAD_AFTER_MS = 15_000` → `launchPlaybackRecovery()` → `setMediaItem()`
  换掉在播项，比 `stop/prepare` 更重。

两者都以「位置是否前进」为输入；断流 → 位置冻结 → 判据开火 → 再断一次 ⇒ 用户听到的是**周期性**断音。

### 3. 退避被「出声」整体清零，复活退化成 15 s 节拍器

`PlaybackService.onIsPlayingChanged` 里：

```kotlin
if (isPlaying) {
    resetPlaybackRecovery()   // attempts + 30 分钟窗口一起清
}
```

`PlaybackRecovery` 自己的 KDoc 就警告过这种写法（「清零会让退避形同虚设，变成每 15 秒试一次的重试风暴」）。
于是「播几秒 → 断十几秒 → 再播几秒」的链路里 `attempt` 永远是 1，退避阶梯 15/30/60/120/180 s
从未生效。熄屏时没有用户触摸去重置取链额度，第三次断流就走到 `pause_failed` 真停住。

### 4. 熄屏 + offload 会主动放掉 partial wake lock

`AudioOffloadGate` 只在「有 PCM 消费方」时关闭 offload。默认可视化开着 → offload 关；
但用户一旦关掉「音频可视化 / 界面动效」，offload 会在运行中被打开。media3 1.9.0 的
`ExoPlayerImpl.updateWakeAndWifiLock()` 里：

```
state READY/BUFFERING → setStayAwake(playWhenReady && !isSleepingForOffload())
```

也就是 **offload 睡眠期间不持锁**。厂商 ROM 让 offload 回调迟到时，硬件缓冲排空、位置冻结
—— 正好落进第 2 条的 12 s 判据。这条解释了「为什么有的机器/有的设置能复现、有的不能」。

## 修复

| # | 改动 | 文件 |
|---|---|---|
| 1 | 新增 `PlaybackLoadPolicy`：瞬时传输错误按 1/2/4/8/16/30 s 重试，最多 6 次（合计 61 s，覆盖满 buffer）；403/404/416 等确定性失败立即交回上层走重新取链 | `player/PlaybackLoadPolicy.kt`（新） |
| 2 | 卡顿判据在「loader 正在重试 + BUFFERING」的 90 s 窗口内让路，不再 `stop/prepare` 打断重试链 | `PlaybackService.handlePlaybackStall` |
| 3 | 出声不再清退避：`onPlayingStarted` 只记健康起点；连续健康播放 ≥60 s 后由 `onPlayingStopped` 才复位阶梯与 30 分钟窗口 | `PlaybackRecovery`、`PlaybackService.onPlaybackConfirmed` |
| 4 | 熄屏强制关闭 audio offload，让 ExoPlayer 持续持有 partial wake lock（`PcmDemand.screenInteractive`） | `AudioOffloadGate`、`PlaybackService.observeScreenState` |
| 5 | 可观测性：`AnalyticsListener.onLoadError` 打印错误类型、第几次、下一次退避或放弃 | `PlaybackService` |

阈值与判据全部抽在纯逻辑层，由 JVM 单测钉住：

- `PlaybackLoadPolicyTest`：6 档退避、放弃边界、退避总和 ≥60 s、DNS 超时算瞬时、503/429/408 重试而 403/404/416 放弃、loader 重试时卡顿判据让路。
- `AudioOffloadGateTest`：熄屏（即使两个 PCM 开关都关）必须禁止 offload；缺省 `screenInteractive=true` 对老调用点零行为变化。
- `PlaybackRecoveryTest`：「播几秒就断」不允许清零阶梯；连续 60 s 健康播放才当新事件；未记录健康起点时不清退避。

## 验证

| 项 | 结果 |
|---|---|
| 全量 JVM | **3812 例 / 0 失败 / 6 跳过**（374 suites） |
| `lintDebug` | 通过（0 error） |
| `compileReleaseKotlin` | 通过 |
| `assembleRelease` | 通过（签名与 4.1.0–4.1.14 同一把证书） |
| 真机「熄屏 + 耳机」对照 | **未做**（本轮没有可用设备；见下） |

> 本轮改动无法用「模拟器 + 无声夹具」证明真机症状消失：它依赖 WiFi 省电、ROM 的
> offload 回调时序与耳机路由。上表把能证明的都证明了，剩下的一条如实留在这里。

## 未验证 / 下一步

1. **真机复现与修复后对照**：同一台机器、同一副耳机、同一首歌，熄屏 10 分钟，比较
   `PlaybackService: load error #n ...`、`Playback stalled at`、`Playback dead ...` 三条日志的出现次数。
   修复后的预期：`load error` 可以出现（说明确实在读超时），但**不再跟 `Playback error` / `Playback dead`**。
2. **蓝牙 A2DP** 单独跑一轮：A2DP 在熄屏后进 sniff 模式，链路抖动比有线更大。
3. **关闭「音频可视化」的用户**：确认日志出现 `screen interactive=false -> audio offload forced off (keep wake lock)`，
   且熄屏期间不再有 12 s 卡顿判定。
4. Doze 深睡（熄屏 >10 分钟）下的网络策略未覆盖；本轮只处理了「十几秒」这个尺度。
