/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * 修改说明（B2 FFmpeg 集成）：
 *   - 挂载 DefaultRenderersFactory，扩展渲染器模式设为 ON：有平台解码器时仍走平台，
 *     没有时（API < 27 的 FLAC）才回退到随包分发的 FFmpeg 软件解码器。
 *   - B3-1：缓冲策略按物理内存分档，≤3.5GB 机型峰值缓冲减半。
 *   - B3-2：禁用流内嵌 ID3 元数据（封面等）解析，显示用的元数据全部来自 API。
 *   - B3-3 / 上游 f5593a8 / R2：音频 offload 能力探测 + 运行中兼容门控（见
 *     logAudioOffloadCapability、applyOffloadPolicy 与 observePcmDemand：波形/动效的
 *     实际 PCM 需求一变就立刻切回软件解码，不需要重启 Service）。
 *   - B4：playUrl 支持 startPositionMs，配合「每首歌进度记忆」实现断点续播；
 *     用 setMediaItem(item, pos) 而非 prepare 后 seekTo，保证歌词首帧即对齐。
 *   - v1.5.2 串台修复：待播槽位（PreloadSlot）至多一首预载项；预载项自带
 *     mediaId 与 MediaMetadata；onMediaItemTransition 加槽位守卫，宁可不更新 UI
 *     也不显示与耳朵不符的歌。 */

package com.takahashirinta.ncrust.player

import android.app.ActivityManager
import android.app.Notification
import android.media.AudioFormat
import android.media.AudioManager
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Intent
import android.content.pm.ServiceInfo
import android.view.KeyEvent
import androidx.core.content.IntentCompat
import android.graphics.Bitmap
import android.graphics.drawable.BitmapDrawable
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import androidx.annotation.OptIn
import androidx.compose.runtime.snapshotFlow
import androidx.core.app.NotificationCompat
import android.net.Uri
import androidx.media3.common.AudioAttributes
import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.TrackSelectionParameters.AudioOffloadPreferences
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.HttpDataSource
import androidx.media3.exoplayer.source.LoadEventInfo
import androidx.media3.exoplayer.source.MediaLoadData
import com.takahashirinta.ncrust.network.NetworkAvailability
import java.io.IOException
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.LoadControl
import androidx.media3.exoplayer.analytics.AnalyticsListener
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory
import com.takahashirinta.ncrust.BuildConfig
import com.takahashirinta.ncrust.bili.BiliAuthStore
import com.takahashirinta.ncrust.bili.BiliPrefs
import com.takahashirinta.ncrust.cache.OfflineAudioCache
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.cache.OfflineLibrary
import com.takahashirinta.ncrust.cache.OfflineUrlStore
import androidx.media3.extractor.DefaultExtractorsFactory
import androidx.media3.extractor.flac.FlacExtractor
import androidx.media3.extractor.mp3.Mp3Extractor
import androidx.media3.session.LibraryResult
import androidx.media3.session.MediaLibraryService
import androidx.media3.session.MediaLibraryService.LibraryParams
import androidx.media3.session.MediaLibraryService.MediaLibrarySession
import androidx.media3.session.SessionResult
import androidx.media3.session.MediaSession as M3MediaSession
import androidx.palette.graphics.Palette
import coil.Coil
import coil.request.ImageRequest
import coil.request.SuccessResult
import com.google.common.collect.ImmutableList
import com.google.common.util.concurrent.Futures
import com.google.common.util.concurrent.ListenableFuture
import com.google.common.util.concurrent.SettableFuture
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.library.LibraryManager
import com.takahashirinta.ncrust.network.CoverUrls
import com.takahashirinta.ncrust.network.PlaylistApi
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.source.TrackKey
import com.takahashirinta.ncrust.source.MusicSource
import com.takahashirinta.ncrust.source.musicSource
import com.takahashirinta.ncrust.ui.i18n.getSavedLanguageCode
import com.takahashirinta.ncrust.ui.i18n.stringsForCode
import com.takahashirinta.ncrust.ui.player.VisualizerSetting
import com.takahashirinta.ncrust.ui.player.WaveformStore
import com.takahashirinta.ncrust.ui.player.motion.MotionPrefs
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.distinctUntilChanged
import com.takahashirinta.ncrust.ui.theme.CoverThemeColors
import com.takahashirinta.ncrust.ui.theme.CoverThemeExtractor
// v3.3.0 · 桌面播放卡片：只用到它的两个推送入口（push / pushFromPersistedState），
// 卡片侧不反向依赖本服务的任何字段（见 NcrustWidgetProvider 的 KDoc）。
import com.takahashirinta.ncrust.ui.widget.NcrustWidgetProvider

@OptIn(UnstableApi::class)
class PlaybackService : MediaLibraryService() {
    lateinit var player: ExoPlayer
    /**
     * v2.1.6 · 会话合并：**全应用只有这一条** `MediaSession`。
     *
     * v2.1.5 及以前这里还有第二条 `mediaSessionCompat`（`NcrustSession`）。
     * 两条会话同时是 active，ROM 的 media button session 就在两者之间反复跳：
     *
     * ```
     * I MediaSessionService: Media button session is changed to …/androidx.media3.session.id.
     * I MediaSessionService: Media button session is changed to …/NcrustSession
     * ```
     *
     * 对照：官方 ncm `com.netease.cloudmusic/MediaSession` **只有一条**、华为音乐
     * `com.android.mediacenter.mediasession` **也只有一条**。Ncrust 是唯一让系统在
     * 两个「当前播放器」之间摇摆的应用 —— 而「谁是当前播放器」正是控制中心媒体卡
     * 与蓝牙 AVRCP 要回答的第一个问题。所以本版把 legacy 会话整个删掉。
     *
     * 通知侧改用 media3 自带的 [androidx.media3.session.MediaSession.getSessionCompatToken]，
     * 它返回的就是这条 media3 会话的 `MediaSessionCompat.Token` —— 通知、锁屏、车机、
     * 控制中心从此引用**同一条**会话（media3 官方给「自己发通知」留的口子）。
     */
    private var mediaSession: MediaLibrarySession? = null
    private val scope = CoroutineScope(Dispatchers.Main + SupervisorJob())
    private var progressJob: Job? = null
    /** R2：运行中 PCM 需求监听；随 Service 销毁取消，不做轮询。 */
    private var pcmDemandJob: Job? = null
    /** 4.0.0：可视化音量跟随 —— 在前台按当前输出设备采样媒体音量与播放器增益。 */
    private val visualizationVolume by lazy { PlaybackVisualVolume(this) }
    private var visualizationVolumeJob: Job? = null
    private var isServiceStarted = false
    private var stopping = false
    private var pendingRevision: Int? = null
    private var currentArtworkUrl: String? = null
    /** v2.1.0 · C：当前媒体项的音源身份（车机/通知路径按它路由取链）。 */
    private var mediaSourceKey: String? = null
    private var mediaSourceId: String? = null
    private var mediaMediaId: String? = null
    private var currentArtworkBitmap: Bitmap? = null
    private var currentDominantColor: Int = 0xFF1DB954.toInt()
    // 封面加载代数: 每次 loadArtwork 自增, 完成时若代数已过期(期间又切了歌)
    // 则丢弃结果 —— 否则慢加载的上一首封面会覆盖新歌封面, 任务栏/锁屏
    // 显示上一首的图(切歌封面错位)。
    private var artworkGeneration = 0

    // v1.2.0 · B：暂停空闲后释放封面位图。3GB 机型上 currentArtworkBitmap +
    // pendingNextArtworkBitmap 两张全尺寸位图（各 1–4MB）叠加 B3 背景图后内存吃紧。
    // 系统已持有"已 post 出去的那条通知"里位图的独立副本，因此这里丢弃引用不会让
    // 已显示的通知变空；恢复播放时按 currentArtworkUrl 重新加载即可。
    private val artworkIdleHandler = Handler(Looper.getMainLooper())
    private var artworkReleaseRunnable: Runnable? = null
    private val ARTWORK_IDLE_RELEASE_MS = 45_000L

    /** 通知栏 / 锁屏封面只用到几百像素：统一降到这个边长，两张位图内存约为原来的 1/4。 */
    private val ARTWORK_MAX_PX = 512

    // B2-C：Palette 采样边长。取色只需判断"什么色"，112×112 足够，且与小图解码成本正相关。
    private val PALETTE_SAMPLE_PX = 112
    // 同一张封面不重复取色（URL 未变直接复用上次结果）。
    private var paletteUrl: String? = null

    /** v2.5.0 · A（色调）：与 [paletteUrl] 同生命周期缓存的 HCT 配色，避免重复量化。 */
    private var paletteTheme: CoverThemeColors? = null
    private var paletteRgb: Int? = null
    private var paletteDominant: Int = 0xFF1DB954.toInt()

    companion object {
        internal var callbackOwner: Any? = null
        // 车机浏览树节点 id。
        const val ROOT_ID = "ncrust_root"
        const val DAILY_ID = "ncrust_daily"
        const val FM_ID = "ncrust_fm"
        const val LIKED_ID = "ncrust_liked"

        var onProgressUpdate: ((Long, Long) -> Unit)? = null

        /**
         * v1.5.1 · D：当前**正在唱的那一行歌词**，由 PlayerViewModel 在「跨行」时写入
         * （null = 这首歌没歌词，或者用户没打开「媒体面板显示歌词」）。
         *
         * 为什么走 ARTIST：Android 13+ 的 SystemUI 媒体面板第二行**只读
         * METADATA_KEY_ARTIST**，`DISPLAY_SUBTITLE` 被完全忽略（AOSP 源码级结论，见 TASK.md
         * 的调研报告）；把歌词塞进 SUBTITLE 在现代系统上等于没写。所以开启后 ARTIST 变成
         * 「艺人 · 当前歌词行」，并**同时**写 SUBTITLE/DISPLAY_SUBTITLE 兜住老车机与蓝牙路径；
         * 关闭或没有歌词时这里保持 null，ARTIST 一字不变。
         */
        @Volatile var mediaLyricFrame = MediaLyricFrame()
            set(value) {
                if (field == value) return
                field = value
                instance?.onMediaLyricLineChanged(value.notificationKey)
            }
        /** Compatibility for callers publishing original-only lyrics. */
        var mediaLyricLine: String?
            get() = mediaLyricFrame.original
            set(value) { mediaLyricFrame = MediaLyricFrame(original = value) }
        var onPlaybackEnded: (() -> Unit)? = null
        var onPlaybackPrevious: (() -> Unit)? = null
        var onPlaybackNext: (() -> Unit)? = null
        var onPlaybackInterrupted: (() -> Unit)? = null
        var onPlaybackResumeRequested: (() -> Boolean)? = null
        var onPauseAvailable: ((Boolean) -> Unit)? = null
        var onIsPlayingChanged: ((Boolean) -> Unit)? = null
        // Fired on the main thread when ExoPlayer reports a playback error (decode/source
        // failure). Carries the song id ExoPlayer was on; the ViewModel downgrades quality
        // and retries, so a device that can't decode e.g. 24-bit FLAC still gets sound.
        //
        // v2.2.1 · P0：回调**多带一份失败描述**（errorCode + cause 类名/消息）。
        // 起因：实测那次致命失败的 errorCode 是 `ERROR_CODE_UNSPECIFIED`（最没用的一档），
        // 真正原因只在 cause 里（`UnsupportedOperationException: Default channel mixing
        // coefficients for 6->1 …`）。只看 errorCode 的话无法把它分类成「输出链故障」，
        // 于是会在一个已经坏掉的 AudioSink 上继续重试 8 次 —— 那正是用户看到的
        // 「循环切音质 + 反复抢音频焦点」。见 [PlaybackFailure]。
        // v3.7.38：第三个参数是**实际起播的那条 URL**（离线兜底的可播状态需要它）。
        // 只报到「档位」是不够的：同一个档位上的 URL 每 20 分钟就换一条，而失败的结论
        // 只对**这一条**成立 —— 见 `OfflineUrlStore.setPlaybackUsable` 的 KDoc。
        var onPlaybackError: ((Long, PlaybackFailure, String?, TrackKey?, Long) -> Unit)? = null
        /**
         * 一次曲目过渡（AUTO / 手动 setMediaItem / 系统媒体控件 / 车机 seek）完成。
         *
         * 参数 = 本次是否 ExoPlayer **自然衔接**（`MEDIA_ITEM_TRANSITION_REASON_AUTO`）。
         * 非 AUTO 时应用队列本身没有推进，UI 层只能按实际在播 identity 回查 —— 这个布尔
         * 就是「允许不允许拿模式推断兜底」的判据。
         */
        var onSongTransitioned: ((Boolean) -> Unit)? = null
        /**
         * 真正开始播放某一首歌（手动起播走 [playUrl]；无缝接续由 [onSongTransitioned] 那一侧
         * 在同一帧补发）。播放上报的 startplay 只认这个回调 —— 预载 / 取链阶段都还没起播。
         */
        var onTrackStarted: ((Long) -> Unit)? = null
        /**
         * 车机 / Android Auto 路径解析出**试听片段**时回调 `(songId, seconds)`。
         *
         * 媒体库路径不经过 `PlayerViewModel.playSong` 的权益判定，但 `SongUrlResult`
         * 里同样带 `playbackItem.freeTrialInfo`。把这一事实交给 ViewModel，才能让
         * startplay / 80% / 自然结束的「试听不算完整播放」门控在车机路径同样成立。
         */
        var onTrialResolved: ((Long, Int) -> Unit)? = null
        /**
         * v2.1.5：把**真正起播那一项的身份**交给 ViewModel。现在所有过渡都上报，
         * 不再只限 AUTO —— 系统媒体控件 / 车机切歌同样要让 UI 的 currentSongId 跟上音频。
         *
         * 为什么单独一个回调而不是塞进 [onSongTransitioned]：那个回调是「切歌了」，
         * 而身份必须带载荷（QQ 的 songmid / media_mid）与元数据（标题/艺人/封面）。
         * 两者语义不同，分开后各自的调用方都读得懂。
         *
         * 参数：`(source, songId, sourceId, mediaId, title, artist, artwork)`。
         * `songId <= 0` 表示这次 transition 没解析出可用身份（老形状 / 车机插入项），
         * 调用方应保持既有状态、不要拿它去取词。
         */
        var onTrackTransitioned: ((MusicSource, Long, String?, String?, String, String, String) -> Unit)? = null
        var onBufferingChanged: ((Boolean) -> Unit)? = null
        var onBitrateChanged: ((MusicSource, Long, Long) -> Unit)? = null
        // B2-C：封面 Palette 提取出的主题色（ARGB）。null = 当前歌无封面，UI 回落预设色。
        // 由 PlaybackService 静态回调推给 PlayerViewModel.coverAccentRgb。
        var onCoverAccent: ((Int?) -> Unit)? = null

        /**
         * v2.5.0 · A（色调）：封面取色的**多角色调色板**（深/浅两套），
         * 由静态回调推给 `PlayerViewModel.coverTheme`。
         *
         * 与 [onCoverAccent] 是**两条独立的通路**，刻意不合并：
         *  - [onCoverAccent] 走 `androidx.palette`，服务**通知栏着色**（`setColorized`），
         *    这是 v1.2.0 就有的行为，本版一个字节不动；
         *  - 这一条走新增的 HCT 通路（`ui/theme/color/`），服务**界面主题**。
         *
         * 「两条通路给出同一个颜色」**不是**本版的目标，也不应被当成验收项 ——
         * 它们是两套算法（`ColorCutQuantizer` vs `QuantizerCelebi`+`Score`）。
         * 合并它们会同时改掉通知栏的观感，而那是用户已经习惯的东西。
         */
        var onCoverTheme: ((CoverThemeColors?) -> Unit)? = null
        var mediaTitle: String = "Arris"
        var mediaArtist: String = ""
        var mediaSongId: Long? = null
        var instance: PlaybackService? = null

        /**
         * v2.0.2：跨行重 post 的限流/去重判定已收敛进 [LyricNotifyGate]（纯逻辑 + JVM 单测）。
         *
         * v1.8.0 · T5 里那个 `LYRIC_NOTIFY_MIN_INTERVAL_MS = 250L` 挪到
         * [LyricNotifyGate.MIN_INTERVAL_MS]，语义也从「超过就丢弃」改成「超过就延后重试」。
         */

        /** v1.8.0 · T5：探针 tag（debug 包用来看"到底 post 了几次"）。 */
        private const val TAG_LYRIC_NOTIFY = "NcrustLyricNotify"

        /**
         * v2.1.5 · P1 探针 tag：媒体面板（MediaSession metadata）到底发布了什么。
         *
         * ## 为什么需要它
         *
         * 「控制中心媒体面板不显示歌词」这个问题在 adb 上原本**无法归因**：
         * `dumpsys media_session` 只打 `metadata:size=N, description=<title>,<artist>,<album>`，
         * 看不到 key 的**身份**，也看不到「最后更新时间 / 闸门计数 / 通知重建次数」。
         * 于是「应用从没发布过这一行」与「发布了但 ROM 不消费」在证据上长得一模一样。
         *
         * 本探针把这三件事一起打出来，判据就变成可执行的：
         * - `keys=` 里有没有我们写的 key ⇒ **应用侧发布是否发生**；
         * - `line=` / `title=` 是不是正在唱的那一行 ⇒ **内容是否正确**；
         * - `gate[...]` 的 post/defer/same 计数 ⇒ **更新策略有没有把它挡住**；
         * - 若以上全部正确而面板仍不显示，则结论只能是**ROM 侧不消费**（能力边界），
         *   而不是应用 bug —— 这正是 v2.1.5 对 P1 的结论所需要的证据形式。
         *
         * 只在 debug 包打印；release 里这些计数器只是几个 Int 自增，不进任何热路径循环。
         */
        private const val TAG_MEDIA_PANEL = "NcrustMediaPanel"
    }

    // Metadata staged for the next gapless transition.
    private var pendingNextTitle: String? = null
    private var pendingNextArtist: String? = null
    private var pendingNextArtwork: String? = null
    private var pendingNextSongId: Long = -1L
    /**
     * 待播槽位里那一项的 URL；**槽位是否被占用只看它**（见 [PreloadSlot]）。
     * preload 幂等判定与 transition 守卫都以「槽位里到底是哪一项」为准，
     * 不再靠 pendingNextTitle 是否为 null 这种间接信号。
     */
    private var pendingNextUrl: String? = null
    /**
     * v2.1.5：待播槽位的**音源身份**。
     *
     * 预载项的 mediaId 现在自带音源（见 [PreloadSlot.mediaIdFor]），所以 transition 时
     * 优先从 item 反解；这两项是**兜底**：老形状的 mediaId（`song:123` 且实际是 QQ 曲目）
     * 反解不出音源，那时只能信 ViewModel 随 preload_next 一起送来的这份。
     */
    private var pendingNextSource: MusicSource = MusicSource.DEFAULT
    private var pendingNextSourceId: String? = null
    private var pendingNextMediaId: String? = null
    // 无缝预载的下一首封面位图: preload_next 时提前加载, 切换瞬间直接应用,
    // 任务栏不会出现"新歌标题 + 上一首封面"的过渡窗口
    private var pendingNextArtworkBitmap: Bitmap? = null
    private var artworkPreloadGeneration = 0

    private val loadRetry = PlaybackLoadRetry()
    @Volatile private var waitingForAudio = false

    /**
     * B3-3 / 上游 f5593a8：音频 offload（硬件直通解码，低功耗路径）能力探测。
     *
     * **不是无条件启用**。media3 1.5.0 的 offload 开关是
     * `TrackSelectionParameters.AudioOffloadPreferences`（不是 1.6+ 那套
     * `DefaultRenderersFactory.setEnableAudioOffload`），本版用它 + 强制 gapless 支持。
     *
     * 真正的运行中门控在 [applyOffloadPolicy] + [observePcmDemand]：本 fork 的
     * [VisualizerRenderersFactory] 在 AudioSink 里挂了 `TeeAudioProcessor` 取 PCM 给
     * 波形/动效，而 offload 会绕过应用侧处理链 —— 只要波形总开关或音频特征需求开着，
     * 就显式关闭 offload；用户运行中切换开关时监听会立刻重配当前流，不需要重启 Service。
     *
     * 这里只做设备能力探测并打日志，便于真机上区分「设备不支持」与「被门控关掉」。
     */
    private fun logAudioOffloadCapability() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            Log.i("PlaybackService", "AudioOffload: unsupported (API < 29)")
            return
        }
        val supported = runCatching {
            // 注意：isOffloadedPlaybackSupported 是 AudioManager 的**静态**方法。
            AudioManager.isOffloadedPlaybackSupported(
                AudioFormat.Builder()
                    .setEncoding(AudioFormat.ENCODING_MP3)
                    .setSampleRate(44_100)
                    .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                    .build(),
                // 必须用 android.media.AudioAttributes —— 本文件已 import 了 media3 的同名类。
                android.media.AudioAttributes.Builder()
                    .setUsage(android.media.AudioAttributes.USAGE_MEDIA)
                    .setContentType(android.media.AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build()
            )
        }.getOrDefault(false)
        Log.i(
            "PlaybackService",
            "AudioOffload: mp3 supported=$supported (decision: gated by PCM feature demand)",
        )
    }

    /**
     * R2：当前实际 PCM 需求的唯一读取点。
     *
     * 与 [WaveformStore] 的口径一一对应：
     *  - `VisualizerSetting.state.value` 是波形总开关的写源（同时写 `WaveformStore.enabled`）；
     *  - `MotionPrefs.effects.value.needsAudioFeatures` 是动效特征需求（同时写
     *    `WaveformStore.motionFeaturesEnabled`）。
     *
     * 用两个 **snapshot state** 而不是两个 @Volatile 镜像，才能在运行中被监听到；
     * 两者在设置写入的同一段代码里更新，语义不会漂移。
     */
    private fun currentPcmDemand(): AudioOffloadGate.PcmDemand =
        AudioOffloadGate.PcmDemand(
            waveformEnabled = VisualizerSetting.state.value,
            motionNeedsAudioFeatures = MotionPrefs.effects.value.needsAudioFeatures,
        )

    /** 启动时按当前需求设置一次；之后由 [observePcmDemand] 接管运行中变化。 */
    private fun applyOffloadPolicyForCurrentDemand() {
        applyOffloadPolicy(currentPcmDemand())
    }

    /**
     * R2：监听「波形总开关 / 动效音频特征需求」的**实际状态变化**。
     *
     * 用 `snapshotFlow` 而不是 Handler 轮询：只有 Compose snapshot state 真正变化时才
     * 触发一次；`distinctUntilChanged` 再把「同一需求」的去重掉。收集器在主线程，
     * 因此可以直接改 ExoPlayer 的 track selection。
     */
    private fun observePcmDemand() {
        pcmDemandJob?.cancel()
        pcmDemandJob = scope.launch(Dispatchers.Main.immediate) {
            snapshotFlow { currentPcmDemand() }
                .distinctUntilChanged()
                .collect { demand ->
                    applyOffloadPolicy(demand)
                    observeVisualizationVolume(player.isPlaying && demand.requiresPcm)
                }
        }
    }

    /**
     * 4.0.0：PCM 链路在跑的时候，按 180ms 的节奏把「当前媒体音量 × 播放器增益」写进
     * [WaveformStore.displayGain]（音频线程与 draw 阶段只读这一个 float，不触发重组）。
     *
     * 采样放在 `Dispatchers.IO`：`AudioManager` 的这几个查询会走 audio flinger 的 binder，
     * 留在主线程上就是每 180ms 一次的卡顿源。
     */
    private fun observeVisualizationVolume(enabled: Boolean) {
        if (!enabled) {
            visualizationVolumeJob?.cancel()
            visualizationVolumeJob = null
            return
        }
        if (visualizationVolumeJob?.isActive == true) return
        visualizationVolumeJob = scope.launch {
            snapshotFlow { WaveformStore.visualizationVisible }.collectLatest { visible ->
                if (!visible) return@collectLatest
                while (true) {
                    val playerGain = player.volume
                    WaveformStore.displayGain =
                        withContext(Dispatchers.IO) { visualizationVolume.sample(playerGain) }
                    delay(180)
                }
            }
        }
    }

    /**
     * 把当前需求落到播放器上。动作判定全部在 [AudioOffloadGate]（纯逻辑 + JVM 单测）。
     *
     * 设置 `trackSelectionParameters` 会改变 RendererConfiguration 的
     * `offloadModePreferred`，media3 因此重新选择/配置当前流：打开 PCM 需求时从
     * offload 切回软件解码 + AudioProcessor 链，关闭后再切回 offload。这是运行中
     * 生效的路径，不依赖重建 Service。
     */
    private fun applyOffloadPolicy(demand: AudioOffloadGate.PcmDemand) {
        val currentMode = player.trackSelectionParameters.audioOffloadPreferences.audioOffloadMode
        val action = AudioOffloadGate.action(
            requiredPcm = demand.requiresPcm,
            offloadEnabled = AudioOffloadGate.isOffloadEnabled(currentMode),
        )
        when (action) {
            AudioOffloadGate.Action.ENABLE -> {
                setAudioOffloadMode(AudioOffloadPreferences.AUDIO_OFFLOAD_MODE_ENABLED)
                Log.i(
                    "PlaybackService",
                    "AudioOffload: enabled at runtime (PCM demand off, gapless required)",
                )
            }

            AudioOffloadGate.Action.DISABLE -> {
                setAudioOffloadMode(AudioOffloadPreferences.AUDIO_OFFLOAD_MODE_DISABLED)
                Log.i(
                    "PlaybackService",
                    "AudioOffload: disabled at runtime because PCM demand is on " +
                        "(waveform=${demand.waveformEnabled}, " +
                        "motion=${demand.motionNeedsAudioFeatures})",
                )
            }

            AudioOffloadGate.Action.KEEP -> Unit
        }
    }

    private fun setAudioOffloadMode(mode: Int) {
        player.trackSelectionParameters = player.trackSelectionParameters.buildUpon()
            .setAudioOffloadPreferences(
                AudioOffloadPreferences.Builder()
                    .setAudioOffloadMode(mode)
                    .setIsGaplessSupportRequired(true)
                    .build()
            )
            .build()
    }

    // RAM changes the read-ahead ceiling. Both profiles keep LTS's effective 2 s / 12 s thresholds.
    private fun buildLoadControl(): LoadControl {
        val am = getSystemService(ACTIVITY_SERVICE) as ActivityManager
        val memInfo = ActivityManager.MemoryInfo().also { am.getMemoryInfo(it) }
        val profile = PlaybackBufferProfile.forMemory(memInfo.totalMem)
        Log.i(
            "PlaybackService",
            "LoadControl profile=" + (if (profile == PlaybackBufferProfile.LOW) "low" else "default") +
                " totalMem=" + memInfo.totalMem / (1024 * 1024) + "MiB"
        )
        return PlaybackLoadControl(profile)
    }

    override fun onCreate() {
        super.onCreate()
        instance = this
        Log.d("PlaybackService", "onCreate")
        logAudioOffloadCapability()

        // 扩展渲染器模式 ON：优先用平台解码器（API 27+ 的 FLAC 走系统解码，省电），
        // 只有当平台没有任何解码器支持该格式时才回退到扩展里的 FFmpeg 软件解码器。
        // 这正是 API 24–26 播放无损 FLAC 所需要的路径。
        // v1.8.0 · T3：用子类替换裸的 DefaultRenderersFactory —— 唯一的差别是
        // override 了 buildAudioSink，在音频处理链最前面插一个 TeeAudioProcessor，
        // 把解码后的 PCM 旁路给可视化（见 VisualizerRenderersFactory 的 KDoc：
        // 任务书假设的 AudioListener.onAudioSamples 在 media3 里不存在，
        // 而 Visualizer 那条路要 RECORD_AUDIO，不能用）。
        // 开关关掉时音频线程侧只剩一次 volatile 读，等于零开销。
        VisualizerSetting.read(this)
        // v3.4.8：**B 站的三个进程内镜像也必须在这里播种**。
        //
        // 与 `VisualizerSetting.read(this)` 同一类：它们是「拿不到 Context 的调用点
        // 读的进程内镜像」，而 `PlaybackService` 是**除 MainActivity 之外唯一的进程入口** ——
        // Android Auto / 车机绑定、媒体按钮、通知栏恢复都能在**没有 Activity** 的情况下
        // 把进程拉起来。那时 `MainActivity.onCreate` 从没跑过，三个镜像全在默认值上：
        //
        // | 镜像 | 未播种时的表现 |
        // |---|---|
        // | `BiliPrefs.isEnabled` | 恒 false ⇒ **B 站曲目直接返回 null、整首跳过**（用户听到的是「点了没反应」） |
        // | `BiliPrefs.qualityCap` | 恒 auto ⇒ 用户设的「仅 192K 省流」失效 |
        // | `BiliPrefs.preferFlac` | 恒 true ⇒ 省流用户拿到 2~3 Mbps 的 FLAC |
        // | `BiliAuthStore` | 恒匿名 ⇒ **大会员也拿不到 Hi-Res**（本次修复在车机上完全不生效） |
        //
        // 两者都是幂等的（只读盘 + 写 volatile），与 MainActivity 里的调用重复执行无害。
        BiliPrefs.init(this)
        BiliAuthStore.init(this)
        val renderersFactory = VisualizerRenderersFactory(this, visualizationVolume::observeTrack)
            .setExtensionRendererMode(DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON)

        // 流内嵌的 ID3 元数据（尤其封面图，单张可达数百 KB）在本 App 里毫无用处：
        // 标题 / 歌手 / 封面一律由 ncm API 提供，并显式写入 MediaMetadata 与通知栏
        // （见 songItem() 与通知栏的 MediaMetadataCompat.Builder）。关掉解析可省下
        // 这部分解析 CPU 与内存 —— 对 3GB 机型是实打实的收益，且不影响任何显示。
        val extractorsFactory = DefaultExtractorsFactory()
            .setMp3ExtractorFlags(Mp3Extractor.FLAG_DISABLE_ID3_METADATA)
            .setFlacExtractorFlags(FlacExtractor.FLAG_DISABLE_ID3_METADATA)
        // v1.6.0 · D1：ExoPlayer 走离线缓存数据源 —— 已播放过的音频片段直接从本地读，
        // 弱网/断网时不再重下（cache key 由 OfflineKeys 决定，见该文件 KDoc）。
        val mediaSourceFactory =
            DefaultMediaSourceFactory(OfflineAudioCache.dataSourceFactory(this), extractorsFactory)
                .setLoadErrorHandlingPolicy(PlaybackLoadPolicy { startedAtMs ->
                    waitingForAudio && (loadRetry.needsHandover(startedAtMs) || !NetworkAvailability.isOnline(this))
                })

        player = ExoPlayer.Builder(this, renderersFactory, mediaSourceFactory)
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(C.USAGE_MEDIA)
                    .setContentType(C.AUDIO_CONTENT_TYPE_MUSIC)
                    .build(),
                true
            )
            .setHandleAudioBecomingNoisy(true)
            // 后台/熄屏播放时持有 partial wake lock，避免 CPU 休眠导致音频欠载
            // （听感是"炒豆子"爆鸣，严重时 AudioTrack 直接死掉、进度还在跑但没声）。
            .setWakeMode(C.WAKE_MODE_NETWORK)
            .setLoadControl(buildLoadControl())
            // 动态调度：缓冲充足时播放线程按需唤醒，而不是固定每 10ms 跑一次 doSomeWork。
            // 实测（Xperia 10 VII，熄屏放 MP3）播放线程 + 解码线程约占一个核的 10%，是
            // 熄屏耗电的大头；本 fork 的 PCM 可视化 tee 不依赖这个循环频率。
            .experimentalSetDynamicSchedulingEnabled(true)
            .build()

        // 音频 offload：把 MP3/AAC 解码交给硬件 DSP，熄屏长听时 CPU 可以真正睡下去。
        // 要求设备支持 offload 下的无缝衔接，不支持就自动退回软件解码——无缝播放不能
        // 为省电让路。
        //
        // ⚠️ 不能无条件开：本 fork 的 [VisualizerRenderersFactory] 在 AudioSink 里挂了
        // `TeeAudioProcessor`，把解码后的 PCM 旁路给波形/动效。offload 模式下音频不经过
        // 应用侧 AudioProcessor 链，开了就等于让可视化/动效静默失效（不是省电优化，是
        // 功能丢失）。所以只要 PCM 消费方还开着，就显式**不开** offload；两个开关都关时
        // 才启用。
        //
        // R2 的关键修正：这不是一次性判断。用户运行中打开/关闭可视化或动效时，下面的
        // snapshotFlow 监听会立刻把 trackSelectionParameters 改到目标状态；media3 的
        // RendererConfiguration 随 offload 偏好变化 ⇒ 当前流会被重新选择/配置，PCM tee
        // 当场恢复，不需要重启 Service。监听不是轮询。
        applyOffloadPolicyForCurrentDemand()
        observePcmDemand()

        // v2.1.6 · 会话合并：**只建这一条会话**。
        //
        // 这里原来是「media3 MediaLibrarySession（车机浏览树）+ legacy MediaSessionCompat
        // （通知/锁屏）」两条并行。合并的理由、证据与代价见 [mediaSession] 的 KDoc。
        //
        // 合并后各方的职责边界（这是本版最需要写清楚的一件事）：
        //
        // | 角色 | 谁负责 |
        // |---|---|
        // | 播放/暂停/seek/上一首/下一首的命令入口 | media3 `MediaSession` 自己（平台 media button → 本会话） |
        // | 上一首/下一首的**语义** | 应用（队列归 MainScreen），走 [onPlaybackPrevious]/[onPlaybackNext] 回调 —— 见 `onPlayerCommandRequest` |
        // | 会话 metadata（标题/艺人/时长/封面） | 当前 `MediaItem` 的 `MediaMetadata`，由 [publishSessionMetadata] 写 |
        // | 通知正文两行 | [buildNotification] 自己设（**不**从会话读，所以歌词行为与 v2.1.5 逐字节一致） |
        // | 声明「本应用是媒体应用」 | 清单里的 `androidx.media3.session.MediaButtonReceiver` |
        mediaSession = MediaLibrarySession.Builder(this,
            QueueSessionPlayer(player, { onPlaybackNext?.invoke() }, { onPlaybackPrevious?.invoke() },
                { interruptPlayback() }, { resumePlayback(); true }),
            libraryCallback()).build()

        player.addListener(object : Player.Listener {
            /**
             * 4.0.0：音频 session 变化（首次出声、切歌换音轨、切换输出设备）时挂均衡器。
             *
             * 4.0.8：`attach` 不再收 Context —— 关闭时它只释放 effect、保留 session，
             * 播放中重新打开均衡器不需要等下一次 session 变化就能即时接上。
             */
            override fun onAudioSessionIdChanged(audioSessionId: Int) {
                com.takahashirinta.ncrust.audio.EqualizerController.attach(
                    audioSessionId,
                    com.takahashirinta.ncrust.audio.EqualizerPrefs.isEnabled(this@PlaybackService),
                    com.takahashirinta.ncrust.audio.EqualizerPrefs.gains(this@PlaybackService),
                )
            }

            override fun onTracksChanged(tracks: androidx.media3.common.Tracks) {
                publishStreamBitrate()
            }
            override fun onPlaybackStateChanged(state: Int) {
                waitingForAudio = state == Player.STATE_BUFFERING
                if (state == Player.STATE_IDLE || state == Player.STATE_ENDED) loadRetry.reset()
                if (state == Player.STATE_READY) publishStreamBitrate()
                if (state == Player.STATE_ENDED) {
                    // 观测点：走到末尾时播放器里还剩几项、当前是哪一首。count==1 说明
                    // 「没有下一首预载项」，与「回调没到 UI 层」是两种不同的故障，日志可区分。
                    Log.d(
                        "PlaybackService",
                        "STATE_ENDED count=${player.mediaItemCount} " +
                            "index=${player.currentMediaItemIndex} songId=$mediaSongId",
                    )
                    onPlaybackEnded?.invoke()
                }
                onBufferingChanged?.invoke(state == Player.STATE_BUFFERING)
                updatePlaybackState()
                publishPauseAvailability()
            }

            override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
                if (!playWhenReady && (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_FOCUS_LOSS ||
                        reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_BECOMING_NOISY)
                ) interruptPlayback()
                publishPauseAvailability()
            }
            override fun onPlaybackSuppressionReasonChanged(playbackSuppressionReason: Int) {
                if (waitingForAudio) onBufferingChanged?.invoke(true)
            }

            override fun onIsPlayingChanged(isPlaying: Boolean) {
                if (isPlaying) loadRetry.playing()
                // 4.0.0：只在「真的在出声且需要 PCM」时采样媒体音量，暂停后立刻停表。
                observeVisualizationVolume(isPlaying && currentPcmDemand().requiresPcm)
                // v3.7.38：真的出声了 ⇒ 这条 URL 是能播的，解除离线兜底里的「不可播」标记。
                //
                // 为什么只有这里算「成功起播」：取链成功什么都没证明（URL 可以是死的）；
                // `prepare()` 进 STATE_READY 只证明容器解得开；**只有 isPlaying 翻真**才同时
                // 证明「URL 还能取到字节 + 解码链认这个文件 + AudioSink 渲染得出来」。
                // 不在这里解除的话，一次 403、一次换号前的会员判定、甚至一次误判，都会把
                // 这个档位从离线回放里摘掉，直到进程结束或清单被清空。
                if (isPlaying) {
                    player.currentMediaItem?.localConfiguration?.uri?.toString()
                        ?.let { OfflineUrlStore.setPlaybackUsable(it, true) }
                }
                // B：暂停即预约释放封面位图，恢复播放则取消释放并补回封面。
                if (isPlaying) onPlaybackActive() else scheduleArtworkIdleRelease()
                onIsPlayingChanged?.invoke(isPlaying)
                PlaybackStateManager.updatePlayingState(this@PlaybackService, isPlaying)
                updatePlaybackState()
                updateNotify()
                // ticker 只在播放时存在：暂停后不再每 0.5s 唤醒一次（熄屏暂停时设备能真正
                // 进入深空闲）。停下前补发一次最终位置，免得进度条停在上一个 tick 的旧值。
                if (isPlaying) {
                    startProgressUpdates()
                } else {
                    progressJob?.cancel()
                    progressJob = null
                    publishProgressNow()
                }
            }
            override fun onPositionDiscontinuity(
                oldPosition: Player.PositionInfo,
                newPosition: Player.PositionInfo,
                reason: Int,
            ) {
                // 暂停时没有 ticker：拖动进度 / 系统媒体控件 seek 后要立刻把新位置推给
                // 界面与媒体会话，否则暂停态拖完进度条仍停在旧值。
                // 只看 SEEK 类原因：暂停态的曲目切换也可能走 discontinuity，但那种位置
                // 更新会由 transition 回调把 currentSongId 一起换掉，不能拿旧歌 id 去上报。
                if (!player.isPlaying &&
                    (reason == Player.DISCONTINUITY_REASON_SEEK ||
                        reason == Player.DISCONTINUITY_REASON_SEEK_ADJUSTMENT)
                ) {
                    publishProgressNow()
                    updatePlaybackState()
                    // v3.7.9 · R4：桌面卡片也要跟着跳。暂停态没有 ticker，这里是
                    // 「暂停中拖动进度条」唯一的推送时机；闸门只放行位置真的变了的那一次，
                    // 所以不会把暂停态的节流目标破掉。
                    pushWidgetUpdate()
                }
            }
            override fun onPlayerError(error: PlaybackException) {
                // 之前完全没有错误处理:解码/取流失败后播放器静默停在 IDLE,
                // UI 还显示"在播",实际既没声音也不跳歌。现在上报给 ViewModel
                // 降档重试,最低档仍失败则由 ViewModel 跳歌。
                val failure = failureOf(error)
                // stop/clear resets the position. Keep both the identity and position from the failed item.
                val failedTrack = playingTrackKey()
                val failedPosition = player.currentPosition.coerceAtLeast(0L)
                // 必须在 `stop()` / `clearMediaItems()` **之前**取：清空之后
                // `currentMediaItem` 就是 null 了（上游 4.x 在这里踩过一次坑）。
                val failedUrl = player.currentMediaItem?.localConfiguration?.uri?.toString()
                Log.e(
                    "PlaybackService",
                    "Playback error for songId=$mediaSongId code=${error.errorCodeName}" +
                        " cause=${failure.causeClass}: ${failure.causeMessage}",
                    error
                )
                // v2.2.1 · P0：**先把播放器拉回干净状态再上报**。
                //
                // 为什么顺序不能反：致命错误（实测是 AudioSink 的声道矩阵异常）会让
                // ExoPlayer 的音频输出链进入不可恢复状态 —— 之后同一个实例上**任何**档位
                // 都播不出来（logcat 里连 128k mp3 都报同一个错）。而 `stop()` 是 media3
                // 唯一会「reset AudioSink + abandonAudioFocus」的入口：
                //   * reset 让 sink 有机会回到可配置状态；
                //   * abandon 让**音频焦点立刻释放**，用户正在看的视频不会一直被我们攥着。
                // 旧实现什么都不做，于是重试必然失败、而且每次重试都重新抢一次焦点。
                runCatching {
                    player.stop()
                    player.clearMediaItems()
                }.onFailure { Log.w("PlaybackService", "stop after error failed", it) }
                onPlaybackError?.invoke(mediaSongId ?: -1L, failure, failedUrl, failedTrack, failedPosition)
            }
            override fun onMediaItemTransition(
                mediaItem: androidx.media3.common.MediaItem?,
                reason: Int
            ) {
                // 现在**所有**过渡都上报（AUTO / 手动 setMediaItem / 系统媒体控件 / 车机
                // seek）。只处理 AUTO 会让 UI 的 currentSongId 停在上一首，应用队列索引
                // 再也无法按音频事实回查（上游 #32）。auto 标志随回调交给 UI，用来区分
                // 「应用队列有没有推进」。
                //
                // mediaItem == null 只出现在 stop()/clearMediaItems()（播放错误清理、
                // 停止服务）：这不是一次「起播」，不能上报给 UI —— 否则会拿上一首的
                // identity 回查并预载下一首，等于在错误清理之后凭空恢复播放意图。
                loadRetry.reset(playing = player.isPlaying)
                if (mediaItem == null) return
                val auto = reason == Player.MEDIA_ITEM_TRANSITION_REASON_AUTO
                // v2.1.5：起播项的音源**从 item 自己身上读**。item 是 ExoPlayer 真正播的
                // 那一份，而 pendingNext* 是旁路（last-write-wins）—— 身份必须跟着 item 走，
                // 这正是跨源自动接续时会话/歌词留在上一首的接缝。
                val itemIdentity = PreloadSlot.identityFromMediaId(mediaItem?.mediaId)
                val itemSource = itemIdentity?.first
                val itemSongId = itemIdentity?.second
                val itemUrl = mediaItem?.localConfiguration?.uri?.toString()
                val itemMetadata = mediaItem?.mediaMetadata
                val itemTitle = itemMetadata?.title?.toString()?.takeIf { it.isNotBlank() }
                val itemArtist = itemMetadata?.artist?.toString()?.takeIf { it.isNotBlank() }
                val itemArtwork = itemMetadata?.artworkUri?.toString()?.takeIf { it.isNotBlank() }
                // v1.5.2 串台守卫：只有「ExoPlayer 真正起播的那一项」就是待播槽位里那一首，
                // 才允许把槽位元数据写进通知栏 / 歌词 / ViewModel。重复入队的年代，这里会把
                // 「下下首」的标题写到正在播的「上一首」上 —— 就是用户听到的串台。
                // v2.1.5：判定加上音源维度（ncm 123 与 QQ 123 是不同的歌）。
                val matchesSlot = PreloadSlot.transitionMatches(
                    pendingNextSource, pendingNextSongId, pendingNextUrl,
                    itemSource, itemSongId, itemUrl,
                )
                // ── v3.3.0 · P0：起播的歌**也要进离线 URL 清单** ──────────────────────
                //
                // 无缝接续走 `preload_next` → `addMediaItem` → 这条 transition，全程不经过
                // [playUrl]，旧实现只在 AUTO + 槽位匹配分支写清单；非 AUTO（系统/车机切歌）
                // 同样需要，因为这份清单的语义是「最后一次**成功播放**的 URL」。
                runCatching {
                    itemUrl?.let { OfflineUrlStore.rememberFromUrl(this@PlaybackService, it) }
                }

                if (!matchesSlot) {
                    // 非槽位项：不消费 pendingNext*（槽位项可能只是被排在了别的项之后，
                    // 例如车机往播放列表里插了内容，等它真的起播时元数据仍然正确）。
                    // 但这次起播的元数据必须以 item 为准刷新，否则 UI/会话会停在上一首。
                    if (auto) {
                        Log.w(
                            "PlaybackService",
                            "AUTO transition outside the preload slot (itemId=${mediaItem?.mediaId} " +
                                "itemSongId=$itemSongId, slot songId=$pendingNextSongId " +
                                "source=${pendingNextSource.key}) — report item itself, leave slot alone",
                        )
                    } else {
                        Log.d(
                            "PlaybackService",
                            "non-auto transition itemId=${mediaItem?.mediaId} reason=$reason " +
                                "itemSongId=$itemSongId",
                        )
                    }
                    val finishedItems = player.currentMediaItemIndex
                    if (finishedItems > 0) player.removeMediaItems(0, finishedItems)
                    // 同一首「已经配置过」的曲目（手动 playUrl 的 normal path）不能把
                    // QQ 的 songmid / media_mid 抹成 null —— 那是取链/取词的路由载荷。
                    val sameAsConfigured = itemSongId != null && itemSongId > 0L &&
                        itemSongId == mediaSongId && itemSource?.key == mediaSourceKey
                    val payloadSourceId = if (sameAsConfigured) mediaSourceId else null
                    val payloadMediaId = if (sameAsConfigured) mediaMediaId else null
                    if (itemSource != null && itemSongId != null && itemSongId > 0L) {
                        mediaSourceKey = itemSource.key
                        mediaSourceId = payloadSourceId
                        mediaMediaId = payloadMediaId
                        mediaSongId = itemSongId
                    }
                    itemTitle?.let { mediaTitle = it }
                    itemArtist?.let { mediaArtist = it }
                    // 手动 playUrl 已经按原始 URL 起过封面加载，这里不要用 item 上
                    // CoverUrls.large 后的 URI 再加载一遍（重复网络 + 改变缓存口径）。
                    if (!sameAsConfigured) {
                        if (itemArtwork.isNullOrBlank()) clearCurrentArtwork()
                        else if (itemArtwork != currentArtworkUrl || currentArtworkBitmap == null) {
                            currentArtworkUrl = itemArtwork
                            artworkPreloadGeneration++
                            loadArtwork(itemArtwork)
                        }
                    }
                    updatePlaybackState()
                    updateNotify()
                    if (itemSource != null && itemSongId != null && itemSongId > 0L) {
                        onTrackTransitioned?.invoke(
                            itemSource, itemSongId, payloadSourceId, payloadMediaId,
                            itemTitle ?: mediaTitle,
                            itemArtist ?: mediaArtist,
                            if (sameAsConfigured) currentArtworkUrl.orEmpty()
                            else itemArtwork ?: currentArtworkUrl.orEmpty(),
                        )
                    }
                    onSongTransitioned?.invoke(auto)
                    return
                }

                // 元数据优先取 item 自带的（与音频同源），槽位只作兜底。
                val slotTitle = pendingNextTitle
                val slotArtist = pendingNextArtist
                val slotArtwork = pendingNextArtwork
                val slotSongId = pendingNextSongId
                // v2.1.5：音源身份同样「item 优先、槽位兜底」，并把解析出的载荷一并接管。
                val nextSource = itemSource ?: pendingNextSource
                val nextSourceId = pendingNextSourceId
                val nextMediaId = pendingNextMediaId
                // 预载位图就绪则在切换瞬间直接应用(任务栏立即是新图), 未就绪回退异步加载。
                val preloaded = pendingNextArtworkBitmap
                clearPendingNext()
                pendingNextArtworkBitmap = null
                mediaSourceKey = nextSource.key
                mediaSourceId = nextSourceId
                mediaMediaId = nextMediaId
                (itemTitle ?: slotTitle)?.let { mediaTitle = it }
                mediaArtist = itemArtist ?: (slotArtist ?: "")
                mediaSongId = itemSongId ?: slotSongId.takeIf { it > 0 }
                Log.d(
                    "PlaybackService",
                    "transition(auto=$auto) -> songId=" + mediaSongId + " source=" + nextSource.key +
                        " title=" + mediaTitle + " count=" + player.mediaItemCount
                )
                // 槽位里那份是原始 URL，item 上的是 CoverUrls.large 后的 URI：优先用槽位，
                // 才能命中 pendingNextArtworkBitmap 的「切换瞬间直接换图」优化。
                val artwork = slotArtwork ?: itemArtwork
                if (!artwork.isNullOrEmpty()) {
                    currentArtworkUrl = artwork
                    // 使任何在途预载作废: 迟到的预载结果不能回填 pending,
                    // 否则会污染下一次切换
                    artworkPreloadGeneration++
                    if (preloaded != null && slotArtwork != null) {
                        val gen = ++artworkGeneration
                        currentArtworkBitmap = preloaded
                        applyCoverAccent(preloaded, artwork, gen)
                        scope.launch(Dispatchers.Main) {
                            updatePlaybackState()
                            updateNotify()
                        }
                    } else {
                        // 回退异步加载; 旧位图保留到新封面加载完(用户决策),
                        // 加载完成由 metadata 位图引用比较触发换图
                        loadArtwork(artwork)
                    }
                }
                // 播完的项统一清掉：列表收敛回「当前 + 至多一首待播」。
                val finishedItems = player.currentMediaItemIndex
                if (finishedItems > 0) player.removeMediaItems(0, finishedItems)
                updatePlaybackState()
                updateNotify()
                // v2.1.5：把**这次真正起播的曲目身份**交给 ViewModel。
                // 这是它唯一应该用来路由取词的依据 —— 原先它读的是自己那份
                // 「只有 playSong 才会更新」的音源字段，跨源自动接续时那是上一首的值。
                onTrackTransitioned?.invoke(
                    nextSource, mediaSongId ?: -1L, nextSourceId, nextMediaId,
                    mediaTitle, mediaArtist, currentArtworkUrl.orEmpty(),
                )
                onSongTransitioned?.invoke(auto)
            }
        })
        player.addAnalyticsListener(object : AnalyticsListener {
            private fun AnalyticsListener.EventTime.isCurrentLoad(): Boolean =
                windowIndex == currentWindowIndex && mediaPeriodId == currentMediaPeriodId

            override fun onLoadError(
                eventTime: AnalyticsListener.EventTime,
                loadEventInfo: LoadEventInfo,
                mediaLoadData: MediaLoadData,
                error: IOException,
                wasCanceled: Boolean,
            ) {
                val current = eventTime.isCurrentLoad()
                val task = loadEventInfo.loadTaskId
                val status = (error as? HttpDataSource.InvalidResponseCodeException)?.responseCode
                if (wasCanceled) loadRetry.finished(task)
                else if (current) {
                    // Rate limits and other client errors keep their original retry policy.
                    val canRefresh = when (status) {
                        null -> PlaybackLoadPolicyRules.isTransient(error)
                        else -> status in 500..599 || status == 408
                    }
                    loadRetry.retrying(task, SystemClock.elapsedRealtime(), loadEventInfo.bytesLoaded, canRefresh)
                }
                Log.w("PlaybackService", "load error task=$task current=$current retrying=${!wasCanceled} " +
                    "type=${error.javaClass.simpleName} http=$status")
            }

            override fun onLoadCompleted(
                eventTime: AnalyticsListener.EventTime, loadEventInfo: LoadEventInfo, mediaLoadData: MediaLoadData,
            ) {
                loadRetry.finished(loadEventInfo.loadTaskId)
            }

            override fun onLoadCanceled(
                eventTime: AnalyticsListener.EventTime, loadEventInfo: LoadEventInfo, mediaLoadData: MediaLoadData,
            ) {
                loadRetry.finished(loadEventInfo.loadTaskId)
            }

            override fun onAudioDecoderInitialized(
                eventTime: AnalyticsListener.EventTime, decoderName: String,
                initializedTimestampMs: Long, initializationDurationMs: Long,
            ) {
                // A loaded extension alone does not establish which renderer decoded the file.
                Log.i("PlaybackService", "Audio decoder initialized: $decoderName")
            }

            // Media3 can repair a transient sink error. Only onPlayerError is terminal.
            override fun onAudioSinkError(eventTime: AnalyticsListener.EventTime, audioSinkError: Exception) {
                Log.w("PlaybackService", "AudioSink diagnostic: ${audioSinkError.javaClass.simpleName}")
            }
        })
        createNotificationChannel()
        cancelStaleMedia3Notification()
        startProgressUpdates()
    }

    /**
     * v2.0.2：清掉旧版 media3 自动 post 的那条媒体通知（id = 1001 / channel = `default_channel_id`）。
     *
     * 通知**不随进程死亡自动回收**：从 v2.0.1 升到本版时，用户会看到「新版已经不发第二条了，
     * 但旧的那条还挂在通知栏里」，直到它被别的路径覆盖或用户手动划掉。这里在服务创建时
     * 显式撤一次，升级后立刻收敛成一条。
     *
     * 只撤**本应用自己**的通知（`NotificationManager.cancel(id)` 的作用域就是本包），
     * 而且是幂等的：本版之后 media3 不会再发这个 id，`cancel` 一个不存在的 id 是空操作。
     *
     * 顺带说明为什么**不**删 `default_channel_id` 渠道：那个渠道是 media3 建的、本版起不再
     * 使用，但删渠道会让任何仍在往该渠道 post 的路径静默丢通知（API 26+ 往已删除渠道发通知
     * 不显示）。留一个空的渠道只是设置页里多一行，不会造成功能问题。
     */
    private fun cancelStaleMedia3Notification() {
        runCatching {
            getSystemService(NotificationManager::class.java)
                ?.cancel(androidx.media3.session.DefaultMediaNotificationProvider.DEFAULT_NOTIFICATION_ID)
        }.onFailure { Log.w("PlaybackService", "cancel stale media3 notification failed", it) }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val platformResult = super.onStartCommand(intent, flags, startId)
        // Public media-session commands remain handled by Media3; custom start extras are private.
        if (!PlaybackCommands.authorized(intent)) return platformResult
        Log.d("PlaybackService", "onStartCommand action=${intent?.getStringExtra("action")}")

        when (intent?.getStringExtra("action")) {
            "preload_next" -> {
                val owner = com.takahashirinta.ncrust.source.TrackKey.fromMediaId(intent.getStringExtra("preloadOwner"))
                if (!admitPreload(preloadGeneration.accepts(intent.getLongExtra("preloadRevision", -1L)), owner, playingTrackKey())) return START_NOT_STICKY
                val nextUrl = intent.getStringExtra("url") ?: return START_NOT_STICKY
                val nextSongId = intent.getLongExtra("songId", -1L)
                // v1.5.2 串台修复：同一首下一曲会被预载两次（切歌瞬间 + 进入最后 60s 窗口），
                // 旧实现无条件 addMediaItem，播放列表累积成 [当前, 下一首, 下一首']；
                // 播完当前项先播「下一首」, 再播那个重复项时 pendingNext* 已指向下下首 ⇒
                // 耳朵里是上一首、通知栏/歌词显示下一首。槽位至多一首是不变量本身。
                when (PreloadSlot.decide(pendingNextSongId, pendingNextUrl, nextSongId, nextUrl)) {
                    PreloadSlot.Decision.IGNORE -> {
                        Log.d(
                            "PlaybackService",
                            "preload_next ignored, slot already holds songId=$nextSongId"
                        )
                        return START_NOT_STICKY
                    }
                    PreloadSlot.Decision.REPLACE -> {
                        Log.d(
                            "PlaybackService",
                            "preload_next replaces stale slot songId=$pendingNextSongId -> $nextSongId"
                        )
                        removePendingItems()
                    }
                    PreloadSlot.Decision.APPEND -> Unit
                }
                artworkPreloadGeneration++
                pendingNextArtworkBitmap = null
                pendingNextTitle = intent.getStringExtra("title")
                pendingNextArtist = intent.getStringExtra("artist")
                pendingNextArtwork = intent.getStringExtra("artwork")
                pendingNextSongId = nextSongId
                pendingNextUrl = nextUrl
                // v2.1.5：槽位必须连音源身份一起记。少了它，自动接续时这一项
                // 在 ViewModel 眼里仍然是「上一首的音源」，取词就会问错平台。
                pendingNextSource = MusicSource.fromKey(intent.getStringExtra("sourceKey"))
                pendingNextSourceId = intent.getStringExtra("sourceId")
                pendingNextMediaId = intent.getStringExtra("mediaId")
                // 提前加载下一首封面: 无缝切换瞬间任务栏直接是新图,
                // 不再出现"新歌标题 + 上一首封面"的过渡窗口
                if (!pendingNextArtwork.isNullOrEmpty()) {
                    preloadArtwork(pendingNextArtwork!!)
                }
                player.addMediaItem(buildPreloadMediaItem(nextUrl, nextSongId))
                Log.d(
                    "PlaybackService",
                    "Queued next: $pendingNextTitle songId=$nextSongId count=" + player.mediaItemCount
                )
                return START_NOT_STICKY
            }
            "wait_for_url" -> {
                waitForSelection(intent)
                if (!isServiceStarted && !hasPlayableItem()) stopSelfResult(startId)
                return START_NOT_STICKY
            }
            "pause" -> pauseByUser()
            "resume" -> { resumePlayback() }
            "stop" -> {
                stopping = true
                interruptPlayback()
                player.stop()
                player.clearMediaItems()
                isServiceStarted = false
                PlaybackStateManager.clearState(this)
                stopForeground(STOP_FOREGROUND_REMOVE)
                // v1.6.0 · D3：撤掉实时更新通知，别在状态栏留一条不动的进度条。
                LiveUpdateNotifier.cancel(this)
                mediaTitle = "Arris"
                mediaArtist = ""
                mediaSongId = null
                clearPendingNext()
                currentArtworkBitmap = null
                currentArtworkUrl = null
                stopSelf()
                return START_NOT_STICKY
            }
            "seek" -> {
                val pos = intent.getLongExtra("position", 0L)
                player.seekTo(pos)
                publishProgressNow()
                // v3.7.9 · R4：与 onPositionDiscontinuity 那条并列的显式 seek 入口
                //（UI 进度条 / 歌词点按）。两条都调不会重复推 —— 位置指纹相同。
                pushWidgetUpdate()
            }
            "previous" -> onPlaybackPrevious?.invoke()
            "next" -> onPlaybackNext?.invoke()
        }

        val url = intent?.getStringExtra("url")
        if (url != null && intent.hasExtra("playRevision") &&
            !playRequestGeneration.isCurrent(intent.getIntExtra("playRevision", -1))
        ) {
            if (!isServiceStarted && !hasPlayableItem()) stopSelfResult(startId)
            return START_NOT_STICKY
        }
        val title = intent?.getStringExtra("title")
        val artist = intent?.getStringExtra("artist")
        val artwork = intent?.getStringExtra("artwork")
        val songId = intent?.getLongExtra("songId", -1L) ?: -1L
        // v2.1.0 · C：音源身份。媒体通知与车机路径都要靠它把媒体项指回**正确的**音源 ——
        // 少了它，qm 的曲目在通知栏/车机上会被当成 ncm 的同号歌曲。
        val sourceKey = intent?.getStringExtra("sourceKey")
        val sourceId = intent?.getStringExtra("sourceId")
        val mediaId = intent?.getStringExtra("mediaId")
        // B4：起播位置。0 = 从 0 分 0 秒开始；> 0 = 从上次退出的时间点续播。
        val startPositionMs = intent?.getLongExtra("startPositionMs", 0L) ?: 0L

        val identity = if (url != null) playbackRequestIdentity(null, true, songId, sourceKey, sourceId, mediaId)
            ?: return START_NOT_STICKY else null
        if (title != null) mediaTitle = title
        if (artist != null) mediaArtist = artist
        if (identity != null) {
            stopping = false
            pendingRevision = intent?.getIntExtra("playRevision", -1)
            mediaSongId = identity.id
            mediaSourceKey = identity.source.key
            mediaSourceId = identity.sourceId
            mediaMediaId = identity.mediaId
        }

        if (url != null) {
            if (artwork.isNullOrBlank()) clearCurrentArtwork()
            else if (artwork != currentArtworkUrl || currentArtworkBitmap == null) {
                currentArtworkUrl = artwork
                loadArtwork(artwork)
            }
        }

        if (url != null) {
            // v2.2.1 · P0：**必须把音源身份一起落盘**。
            //
            // 旧代码只传前五个参数，而 `PlaybackStateManager.saveState` 对 sourceKey/sourceId/
            // mediaId 用的是 `putString(key, null)` —— SharedPreferences 的语义是**删除该键**，
            // 于是「每次开始播放」都会把上一处（PlayerViewModel 好好写进去的）QQ songmid /
            // media_mid 抹掉。冷启动后 `MainActivity` 再读 `getSourceId()` 拿到 null，
            // QQ 曲目就再也取不到链，只能吃离线缓存里那条**别的档位**的旧 URL ——
            // 用户看到的就是「选了母带，播出来是无损」以及随后的循环重试。
            // 与 `mediaSourceKey/mediaSourceId/mediaMediaId` 同源，直接用这三个字段。
            PlaybackStateManager.saveState(
                this, songId, mediaTitle, mediaArtist, currentArtworkUrl ?: "", true,
                sourceKey = mediaSourceKey,
                sourceId = mediaSourceId,
                mediaId = mediaMediaId,
            )
            ensurePlaybackForeground()
            playUrl(url, startPositionMs)
            pendingRevision = null
            publishPauseAvailability()
        } else if (!isServiceStarted && mediaTitle != "Arris") {
            updateNotify()
        }

        return START_NOT_STICKY
    }

    override fun onGetSession(controllerInfo: androidx.media3.session.MediaSession.ControllerInfo): MediaLibrarySession? {
        return mediaSession
    }

    /**
     * 车机浏览树：根 → 每日推荐 / 私人 FM / 我的收藏；文件夹 → 歌曲列表。
     * 车机点播时经 [onAddMediaItems] 把 song:<id> 解析成可播放 URL。
     */
    private fun libraryCallback() = object : MediaLibrarySession.Callback {
        override fun onMediaButtonEvent(
            session: M3MediaSession,
            controllerInfo: M3MediaSession.ControllerInfo,
            intent: Intent,
        ): Boolean {
            // Media3 treats an empty timeline as Play, even while a link is pending.
            // Leave normal playback and navigation to Media3.
            if (hasPlayableItem() || !waitingForUrl()) return false
            val key = IntentCompat.getParcelableExtra(intent, Intent.EXTRA_KEY_EVENT, KeyEvent::class.java)
                ?: return false
            if (key.keyCode != KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE && key.keyCode != KeyEvent.KEYCODE_HEADSETHOOK &&
                key.keyCode != KeyEvent.KEYCODE_MEDIA_PAUSE
            ) {
                return false
            }
            if (key.action == KeyEvent.ACTION_DOWN && key.repeatCount == 0) pauseByUser()
            return true
        }


        /**
         * v2.1.6 · 会话合并的**承重点**：上一首 / 下一首的语义必须由应用回答。
         *
         * ## 为什么不能交给 media3 的默认实现
         *
         * 上一首/下一首由 QueueSessionPlayer 在执行层转交应用队列。
         * 此处只做授权；RESULT_SUCCESS 不会吞掉 Media3 后续的默认动作。
         */
        override fun onPlayerCommandRequest(
            session: M3MediaSession,
            controller: M3MediaSession.ControllerInfo,
            playerCommand: Int
        ): Int {
            // Execution belongs to QueueSessionPlayer, including recovery of an unresolved URL.
            // RESULT_SUCCESS only authorises a command. QueueSessionPlayer consumes navigation,
            // preventing Media3 from also seeking the small internal preload playlist.
            return super.onPlayerCommandRequest(session, controller, playerCommand)
        }

        override fun onGetLibraryRoot(
            session: MediaLibrarySession,
            browser: M3MediaSession.ControllerInfo,
            params: LibraryParams?
        ): ListenableFuture<LibraryResult<MediaItem>> =
            Futures.immediateFuture(LibraryResult.ofItem(rootItem(), params))

        override fun onGetChildren(
            session: MediaLibrarySession,
            browser: M3MediaSession.ControllerInfo,
            parentId: String,
            page: Int,
            pageSize: Int,
            params: LibraryParams?
        ): ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> {
            val future = SettableFuture.create<LibraryResult<ImmutableList<MediaItem>>>()
            scope.launch {
                val children = runCatching { loadChildren(parentId, page, pageSize) }.getOrDefault(emptyList())
                future.set(LibraryResult.ofItemList(ImmutableList.copyOf(children), params))
            }
            return future
        }

        override fun onAddMediaItems(
            mediaSession: M3MediaSession,
            controller: M3MediaSession.ControllerInfo,
            mediaItems: MutableList<MediaItem>
        ): ListenableFuture<MutableList<MediaItem>> {
            val future = SettableFuture.create<MutableList<MediaItem>>()
            scope.launch {
                future.set(mediaItems.map { runCatching { resolveMediaItem(it) }.getOrDefault(it) }.toMutableList())
            }
            return future
        }
    }

    private fun rootItem(): MediaItem = folderItem(ROOT_ID, "Arris")

    private fun folderItem(id: String, title: String): MediaItem = MediaItem.Builder()
        .setMediaId(id)
        .setMediaMetadata(
            MediaMetadata.Builder()
                .setTitle(title)
                .setIsBrowsable(true)
                .setIsPlayable(false)
                .setMediaType(MediaMetadata.MEDIA_TYPE_FOLDER_MIXED)
                .build()
        )
        .build()

    private fun songItem(song: SongItem): MediaItem = MediaItem.Builder()
        // ncm 仍是 `song:123`（与 v2.0.2 逐字节相同，老媒体项继续能解析）；
        // qm 是 `song:qqmusic:456`。同号不同源在媒体层也必须分得开。
        .setMediaId(com.takahashirinta.ncrust.source.SourceIds.mediaId(song.musicSource, song.id) ?: "song:${song.id}")
        .setMediaMetadata(
            MediaMetadata.Builder()
                .setTitle(song.name)
                .setArtist(song.artists?.joinToString("/") { it.name })
                .setArtworkUri(song.album?.picUrl?.takeIf { it.isNotEmpty() }?.let { Uri.parse(CoverUrls.large(it)) })
                .setIsBrowsable(false)
                .setIsPlayable(true)
                .build()
        )
        .build()

    private suspend fun loadChildren(parentId: String, page: Int, pageSize: Int): List<MediaItem> {
        val s = stringsForCode(getSavedLanguageCode(this))
        return when (parentId) {
            ROOT_ID -> listOf(
                folderItem(DAILY_ID, s.dailySongsTitle),
                folderItem(FM_ID, s.fmRadioTitleGeneric),
                folderItem(LIKED_ID, s.tabLibrary)
            ).mediaBrowsePage(page, pageSize)
            DAILY_ID -> PlaylistApi.getDailyRecommendSongs().mediaBrowsePage(page, pageSize).map(::songItem)
            FM_ID -> PlaylistApi.getPersonalFm().mediaBrowsePage(page, pageSize).map(::songItem)
            LIKED_ID -> LibraryManager.getSavedSongs(this).mediaBrowsePage(page, pageSize).map(::songItem)
            else -> emptyList()
        }
    }

    /** 车机点播：把 song:<id> 解析成当前音质档的可播放 URL。 */
    private suspend fun resolveMediaItem(item: MediaItem): MediaItem {
        if (item.localConfiguration != null) return item
        // v2.1.0 · C：车机路径同样按音源路由。解析不出音源的 mediaId 直接放弃
        // （返回原 item 让上层跳歌），**不要**猜成 ncm —— 猜错就是放到别人的歌。
        val parsed = com.takahashirinta.ncrust.source.SourceIds.parseMediaId(item.mediaId) ?: return item
        val (source, songId) = parsed
        // S20：浏览项只带 id，QQ 的 songmid/media_mid 会丢。先按 TrackKey 回查本地记录补全载荷；
        // 补不到就保持原样（Router 会判 UNRESOLVABLE 让上层跳歌，绝不换源猜成 ncm）。
        val ref = com.takahashirinta.ncrust.source.recoverPayload(applicationContext, source, songId)
            ?: com.takahashirinta.ncrust.source.songRefOf(source, songId)
        val resolved = com.takahashirinta.ncrust.source.SourceRouter.resolveUrl(ref, currentQualityLevel())
            ?: return item
        val result = OfflineUrlStore.rememberResult(this, resolved)
        // 试听片段：通知 ViewModel 落「当前是试听」标记，避免车机路径把 45 秒片段
        // 当完整播放上报（startplay / 80% / 自然结束三道门共用 currentIsTrial）。
        result.playbackItem?.freeTrialInfo?.let { trial ->
            // F1：同一份响应模型在 `Entitlement.classifyPlayback` 里是按**秒**直接用的，
            // 这里旧代码又除以 1000，典型 start=0/end=45 会算成 0 秒。
            // 统一走同一个换算出口，别让两条路径各写一份单位。
            val seconds = com.takahashirinta.ncrust.account.trialSeconds(trial.start, trial.end)
            onTrialResolved?.invoke(songId, seconds)
        }
        return item.buildUpon().setUri(result.url).build()
    }

    private fun currentQualityLevel(): String {
        val prefs = getSharedPreferences("ncrust_settings", 0)
        // A2：档位表收敛到 QualityLadder —— 之前车机路径和手机路径各写一份，加档位时容易漂移。
        // F2：**网络类型也要和手机主路径一致**。旧实现固定读 wifi_quality，车机走移动网络点播时
        // 会用比用户移动数据配置更高的档位（多耗流量）。
        val onWifi = runCatching {
            val cm = getSystemService(android.content.Context.CONNECTIVITY_SERVICE)
                as android.net.ConnectivityManager
            cm.getNetworkCapabilities(cm.activeNetwork)
                ?.hasTransport(android.net.NetworkCapabilities.TRANSPORT_WIFI) == true
        }.getOrDefault(true)
        return if (onWifi) {
            QualityLadder.levelAt(prefs.getInt(QualityLadder.KEY_WIFI, 3), "lossless")
        } else {
            QualityLadder.levelAt(prefs.getInt(QualityLadder.KEY_MOBILE, 1), "lossless")
        }
    }

    /**
     * @param startPositionMs 起播位置（B4 续播）；0 表示从 0 分 0 秒开始。
     *
     * 用 setMediaItem(item, startPositionMs) 而不是「先 prepare 再 seekTo」：
     * 后者会先按位置 0 解码并回调一次进度，歌词面板可能闪一下第一行再跳走。
     * 直接带起播位置能让 position 从第一帧起就是正确值，歌词首帧即对齐。
     */
    /**
     * v2.2.1 · P0：把 ExoPlayer 的 `PlaybackException` 压成可判定的 [PlaybackFailure]。
     *
     * **必须一路走到 cause 链**：实测那次致命失败的 `errorCode` 是 `ERROR_CODE_UNSPECIFIED`，
     * 而真正原因（`UnsupportedOperationException: Default channel mixing coefficients for 6->1`）
     * 只在 cause 里。少了 cause，分类函数只能给 UNKNOWN，重试策略就退化成"继续瞎试"。
     */
    private fun failureOf(error: PlaybackException): PlaybackFailure {
        val causes = generateSequence<Throwable>(error) { it.cause }
        val root = causes.last()
        return PlaybackFailure(
            errorCode = error.errorCode,
            errorCodeName = error.errorCodeName,
            causeClass = root.javaClass.name,
            causeMessage = root.message,
            httpResponseCode = causes.filterIsInstance<HttpDataSource.InvalidResponseCodeException>().firstOrNull()?.responseCode,
        )
    }

    fun playingTrackKey(): com.takahashirinta.ncrust.source.TrackKey? =
        com.takahashirinta.ncrust.source.TrackKey.fromMediaId(player.currentMediaItem?.mediaId)

    fun currentOfflineContent(): com.takahashirinta.ncrust.cache.OfflineContent? =
        player.currentMediaItem?.localConfiguration?.uri?.toString()?.let { OfflineUrlStore.contentForUrl(this, it) }

    private fun playUrl(url: String, startPositionMs: Long = 0L) {
        // 只记 songId/标题：取链 URL 带签名参数与 authSecret，不能进 logcat（release 也会打）。
        Log.d(
            "PlaybackService",
            "Playing: songId=$mediaSongId title=$mediaTitle startPositionMs=$startPositionMs",
        )
        // v1.6.0 · D1：记下这首歌「最后一次成功播放的 URL」。断网时客户端必须先有一个 URL
        // 才会去问 CacheDataSource，而网易的 URL 20 分钟就过期 —— 这份清单就是离线回放的入口。
        runCatching { OfflineUrlStore.rememberFromUrl(this, url) }
        // Clear any stale preload metadata; setMediaItem replaces the entire playlist.
        clearPendingNext()
        // 手动切歌会顶掉无缝队列, 预载的下一首封面作废, 一并清掉
        pendingNextArtworkBitmap = null
        artworkPreloadGeneration++
        val mediaItem = buildCurrentMediaItem(url)
        player.setMediaItem(mediaItem, startPositionMs.coerceAtLeast(0L))
        player.prepare()
        player.playWhenReady = true
        // 手动起播（点歌 / 下一首 / 上一首 / 降档重试）的「开始播放」时点。
        // 重复上报由 PlayerViewModel 按 songId 去重，这里不做业务判断。
        mediaSongId?.takeIf { it > 0L }?.let { onTrackStarted?.invoke(it) }
    }

    /**
     * 当前播放项的构造（v2.1.5 · 媒体面板修复；v2.1.6 起是**唯一**那条会话的元数据来源）。
     *
     * ## 为什么原来的 `MediaItem.fromUri(url)` 是错的
     *
     * v2.1.5 时这个应用有**两条**向系统暴露的媒体身份，而它们的信息来源不同：
     *
     * | 身份 | 标题来源 | 谁在用 |
     * |---|---|---|
     * | legacy `MediaSessionCompat`（`NcrustSession`） | 应用自己的 [mediaTitle] / [mediaArtist] 字段 | 通知栏、锁屏 |
     * | media3 `MediaLibrarySession`（`androidx.media3.session.id.`） | **ExoPlayer 当前 MediaItem 的 metadata** | 车机、以及**部分 ROM 的控制中心** |
     *
     * 旧实现用 `MediaItem.fromUri(url)` 建项 —— **没有 metadata**。于是第二条身份对系统讲的是
     * 「有一首歌，但它没有名字」。真机实测（华为 WGR-W09 / HarmonyOS 4.2）：
     *
     * ```
     * NcrustSession                metadata: size=5, description=闪闪星光, 紫荆花盛开 · 李荣浩/梁咏琪
     * androidx.media3.session.id.  metadata: size=3, description=null,  null, null      ← 空
     * ```
     *
     * 而华为控制中心的媒体卡对**官方 ncm**（第三方应用）与自带华为音乐都正常显示，
     * 唯独 Ncrust 显示「未在播放」—— 说明这不是 ROM 能力边界，是应用讲了两套不一致的话。
     *
     * 顺带：预载项（[buildPreloadMediaItem]）一直是带 metadata 的，所以「无缝接续过来的那首歌」
     * 在 media3 会话里有名字、「手动点的这首歌」没有 —— 同一个应用内部都不自洽。
     * 现在两者共用同一套构造规则。
     *
     * ## v2.1.6 之后
     *
     * legacy 会话已删除（见 [mediaSession] 的 KDoc），所以这一份 metadata 就是
     * **系统能看到的全部**。它在建项时写入「歌名 / 艺人 / 封面 URI」，随后由
     * [publishSessionMetadata] 在歌词行推进时补上两行文案 —— 本函数只负责「起播那一刻
     * 就对系统讲真话」，因为那一刻歌词行往往还没到。
     *
     * @see buildPreloadMediaItem
     * @see publishSessionMetadata
     */
    private fun buildCurrentMediaItem(url: String): androidx.media3.common.MediaItem {
        val builder = androidx.media3.common.MediaItem.Builder().setUri(url)
        // mediaId 与预载项同形（`song:123` / `song:qqmusic:456`），车机与 ROM 才能把
        // 「当前项」和「待播项」认成同一套身份。取不到身份时不设，绝不编一个假的。
        mediaSongId?.takeIf { it > 0L }?.let { id ->
            com.takahashirinta.ncrust.source.SourceIds
                .mediaId(MusicSource.fromKey(mediaSourceKey), id)
                ?.let { builder.setMediaId(it) }
        }
        val meta = MediaMetadata.Builder()
        // mediaTitle 的哨兵值是 "Arris"（服务未起播时的默认值）—— 那不是歌名，不要写进去。
        mediaTitle.takeIf { it.isNotBlank() && it != "Arris" }?.let { meta.setTitle(it) }
        mediaArtist.takeIf { it.isNotBlank() }?.let { meta.setArtist(it) }
        currentArtworkUrl?.takeIf { it.isNotBlank() }?.let { art ->
            CoverUrls.large(art)?.let { meta.setArtworkUri(Uri.parse(it)) }
        }
        return builder.setMediaMetadata(meta.build()).build()
    }

    /**
     * 清空待播槽位的元数据。
     *
     * 凡是**替换播放列表**的路径（playUrl / stop / onTaskRemoved）都必须调用 ——
     * 残留的 pendingNext* 会在下一次 AUTO transition 时被当成新歌写进通知栏/歌词，
     * 那正是「UI 显示下一首、耳朵还是上一首」的串台。
     */
    private fun clearPendingNext() {
        pendingNextTitle = null
        pendingNextArtist = null
        pendingNextArtwork = null
        pendingNextSongId = -1L
        pendingNextUrl = null
        // v2.1.5：音源身份是槽位的一部分。漏清它比漏清标题更危险 ——
        // 残留的 pendingNextSource 会让下一次 transition 把**别的音源**的曲目
        // 认成槽位项，直接导致取词走错平台。
        pendingNextSource = MusicSource.DEFAULT
        pendingNextSourceId = null
        pendingNextMediaId = null
    }

    /**
     * 预载项的构造：元数据（标题/艺人/封面）与 mediaId 都写在 media item **自己身上**。
     *
     * 通知栏/歌词原先只靠 pendingNext* 这组旁路变量，而旁路是 last-write-wins：
     * 只要 ExoPlayer 起播的项不是槽位里那一首，写出来的元数据就是另一首歌。
     * 让元数据跟 item 走，UI 与音频就永远同源；mediaId=song:<id> 则让
     * onMediaItemTransition 能回答「这次起播的到底是哪一首」（见 PreloadSlot）。
     */
    private fun buildPreloadMediaItem(url: String, songId: Long): androidx.media3.common.MediaItem {
        val builder = androidx.media3.common.MediaItem.Builder()
            .setUri(url)
            // v2.1.5：mediaId 带音源（`song:123` / `song:qqmusic:456`）。
            // 这样 onMediaItemTransition 能**只凭 item 自己**回答「起播的是哪首歌」，
            // 不必信任 last-write-wins 的旁路变量 —— 跨源接续的串台就断在这里。
            .setMediaId(PreloadSlot.mediaIdFor(pendingNextSource, songId, url))
        val title = pendingNextTitle
        val artist = pendingNextArtist
        val artwork = pendingNextArtwork
        if (title != null || artist != null || !artwork.isNullOrEmpty()) {
            val meta = MediaMetadata.Builder()
            if (title != null) meta.setTitle(title)
            if (artist != null) meta.setArtist(artist)
            CoverUrls.large(artwork)?.let { meta.setArtworkUri(Uri.parse(it)) }
            builder.setMediaMetadata(meta.build())
        }
        return builder.build()
    }

    /**
     * 移除当前项之后的所有项，把播放列表收敛回「当前项 + 至多一首待播项」。
     *
     * ExoPlayer 的播放列表操作必须在应用主线程（本类所有调用点都在主线程）。
     * 之所以是「当前项之后」而不是固定的 index 1：历史版本留下过重复待播项，
     * 这里顺手把任何多余项一并清掉，恢复不变量。
     */
    fun discardPreload() {
        removePendingItems()
        clearPendingNext()
        pendingNextArtworkBitmap = null
        artworkPreloadGeneration++
    }

    private fun removePendingItems() {
        val from = player.currentMediaItemIndex + 1
        val count = player.mediaItemCount
        if (count > from) player.removeMediaItems(from, count)
    }

    /**
     * 提前加载下一首封面到 pendingNextArtworkBitmap(不入当前位图)。
     * 无缝 preload_next 时调用, 切换瞬间直接应用, 消除任务栏封面过渡窗口。
     * 用独立的 preload 代数做过期校验(不影响当前歌的 loadArtwork 代数)。
     */
    /** 把封面缩到通知栏够用的边长；原图不超过上限则原样返回（Palette 也吃这张）。 */
    private fun downscaleArtwork(source: Bitmap): Bitmap {
        val maxSide = maxOf(source.width, source.height)
        if (maxSide <= ARTWORK_MAX_PX) return source
        val ratio = ARTWORK_MAX_PX.toFloat() / maxSide
        val w = (source.width * ratio).toInt().coerceAtLeast(1)
        val h = (source.height * ratio).toInt().coerceAtLeast(1)
        return Bitmap.createScaledBitmap(source, w, h, true)
    }

    /**
     * 暂停 N 秒后释放两张封面位图：预载位图此刻毫无价值，当前封面可按 URL 重载。
     * 刻意**不**重发通知 —— 系统那份副本还在，已显示的通知不会变空。
     */
    private fun scheduleArtworkIdleRelease() {
        cancelArtworkIdleRelease()
        val runnable = Runnable {
            artworkReleaseRunnable = null
            pendingNextArtworkBitmap = null
            currentArtworkBitmap = null
            // 位图引用比较用的快照一并清掉，否则重载回来的新实例会被当成"同一张图"而不重发。
            lastMetadataBitmap = null
            Log.i("PlaybackService", "idle release: dropped artwork bitmaps")
        }
        artworkReleaseRunnable = runnable
        artworkIdleHandler.postDelayed(runnable, ARTWORK_IDLE_RELEASE_MS)
    }

    private fun cancelArtworkIdleRelease() {
        artworkReleaseRunnable?.let { artworkIdleHandler.removeCallbacks(it) }
        artworkReleaseRunnable = null
    }

    /** 播放恢复：取消释放，并按 URL 补回已被释放的封面。 */
    private fun onPlaybackActive() {
        cancelArtworkIdleRelease()
        if (currentArtworkBitmap == null) currentArtworkUrl?.let { loadArtwork(it) }
    }

    /**
     * B2-C：从封面提取主题色。采样降到 112×112，createScaledBitmap + Palette 都在
     * Dispatchers.Default 上跑（都是 CPU 活，不能占主线程）；同一张封面（URL 未变，
     * 例如空闲释放后恢复播放触发的重载）直接复用上次结果，不重复取色。
     */
    private fun applyCoverAccent(bitmap: Bitmap, url: String, gen: Int) {
        if (url == paletteUrl) {
            currentDominantColor = paletteDominant
            paletteRgb?.let { onCoverAccent?.invoke(it) }
            // 同一张封面（URL 未变，例如空闲释放后恢复播放触发的重载）直接复用，
            // 不重复量化 —— HCT 量化比 Palette 贵，这条早退是它唯一的省法。
            paletteTheme?.let { onCoverTheme?.invoke(it) }
            return
        }
        scope.launch(Dispatchers.Default) {
            // 缩到 112×112 的那张图**两套通路共用**：Palette 吃它，
            // 新增的 HCT 通路也从它取像素 —— 这样新通路不必再缩一次大图，
            // 也把 getPixels 的分配从「整张封面」降到 112×112×4 ≈ 50KB。
            val sampled = try {
                Bitmap.createScaledBitmap(bitmap, PALETTE_SAMPLE_PX, PALETTE_SAMPLE_PX, true)
            } catch (e: Exception) {
                Log.w("PlaybackService", "palette downscale failed", e)
                null
            }
            val palette = try {
                sampled?.let { Palette.from(it).generate() }
            } catch (e: Exception) {
                Log.w("PlaybackService", "palette extraction failed", e)
                null
            }
            // v2.5.0 · A（色调）：HCT 多角色调色板。**任何失败都静默为 null**
            // （CoverThemeExtractor 内部逐层 runCatching），界面回落到预设主题，
            // 用户察觉不到 —— 取色是增值功能，不是播放链路的一环。
            val theme = try {
                sampled?.let { bmp ->
                    val px = IntArray(bmp.width * bmp.height)
                    bmp.getPixels(px, 0, bmp.width, 0, 0, bmp.width, bmp.height)
                    CoverThemeExtractor.extractBoth(px, bmp.width, bmp.height)
                }
            } catch (e: Exception) {
                Log.w("PlaybackService", "cover theme extraction failed", e)
                null
            }
            // 取色期间又切了歌：结果作废，别把上一首的颜色推给新歌。
            withContext(Dispatchers.Main) {
            if (gen != artworkGeneration || currentArtworkUrl != url) return@withContext
            if (palette == null) {
                onCoverAccent?.invoke(null)
                // 两条通路的降级是独立的：Palette 失败不代表 HCT 也失败（反之亦然），
                // 所以各自推各自的结果，不互相牵连。
                paletteTheme = theme
                onCoverTheme?.invoke(theme)
                return@withContext
            }
            val dominant = palette.getDominantColor(0xFF1DB954.toInt())
            // 主题色优先取 vibrant（更鲜亮，随后会被 processAccentColor 压饱和度）；
            // 通知栏着色沿用 dominant，保持原观感。
            val accent = palette.vibrantSwatch?.rgb
                ?: palette.dominantSwatch?.rgb
                ?: palette.mutedSwatch?.rgb
            paletteUrl = url
            paletteDominant = dominant
            paletteRgb = accent
            paletteTheme = theme
            currentDominantColor = dominant
            onCoverAccent?.invoke(accent)
            onCoverTheme?.invoke(theme)
            updateNotify()
            }
        }
    }

    private fun preloadArtwork(url: String) {
        val gen = ++artworkPreloadGeneration
        scope.launch(Dispatchers.IO) {
            try {
                val result = Coil.imageLoader(this@PlaybackService).execute(
                    ImageRequest.Builder(this@PlaybackService)
                        .data(CoverUrls.large(url))
                        .size(1024, 1024)
                        .build()
                )
                if (result is SuccessResult) {
                    val bitmap = downscaleArtwork((result.drawable as BitmapDrawable).bitmap.copy(Bitmap.Config.ARGB_8888, false))
                    withContext(Dispatchers.Main) {
                        if (gen == artworkPreloadGeneration && pendingNextArtwork == url) pendingNextArtworkBitmap = bitmap
                    }
                }
            } catch (e: Exception) {
                Log.e("PlaybackService", "Preload artwork failed", e)
            }
        }
    }

    private fun clearCurrentArtwork() {
        artworkGeneration++
        currentArtworkUrl = null
        currentArtworkBitmap = null
        paletteUrl = null
        paletteTheme = null
        paletteRgb = null
        currentDominantColor = 0xFF1DB954.toInt()
        onCoverAccent?.invoke(null)
        onCoverTheme?.invoke(null)
    }

    private fun loadArtwork(url: String) {
        // 旧位图**保留**到新封面加载完成再整体换掉(用户决策: 等它加载完再
        // 更换过去)——切歌瞬间不清图, 任务栏不会出现空图/系统保留旧图的
        // 不确定窗口; 加载完成后由 metadata 去重的位图引用比较触发重发。
        val gen = ++artworkGeneration
        scope.launch(Dispatchers.IO) {
            try {
                val imageLoader = Coil.imageLoader(this@PlaybackService)
                val request = ImageRequest.Builder(this@PlaybackService)
                    .data(CoverUrls.large(url))
                    // 锁屏/任务栏的媒体卡片是大尺寸位图(通常 1000px+), 512px 源会被
                    // 放大糊掉; 走图床 1080 缩略 + 1024 目标一起
                    .size(1024, 1024)
                    .build()
                val result = imageLoader.execute(request)
                // 加载期间又切了歌: 丢弃过期结果, 防止慢网下上一首封面覆盖新歌
                if (gen != artworkGeneration) return@launch
                if (result is SuccessResult) {
                    val srcBitmap = (result.drawable as BitmapDrawable).bitmap
                    // B：先拷成 ARGB_8888（Palette 读不了硬件位图）再降到通知栏够用的尺寸。
                    val bitmap = downscaleArtwork(srcBitmap.copy(Bitmap.Config.ARGB_8888, false))
                    withContext(Dispatchers.Main) {
                        if (gen != artworkGeneration || currentArtworkUrl != url) return@withContext
                        currentArtworkBitmap = bitmap
                        applyCoverAccent(bitmap, url, gen)
                        updatePlaybackState()
                        updateNotify()
                    }
                }
            } catch (e: Exception) {
                Log.e("PlaybackService", "Load artwork failed", e)
            }
        }
    }

    // 上一次 setMetadata 时的 title/artist/duration 快照，用于跳过等值重发
    private var lastMetadataTitle: String? = null
    private var lastMetadataArtist: String? = null
    private var lastMetadataTrackInfo: String? = null
    private var lastMetadataDuration: Long = -1L
    private var lastMetadataArtwork: String? = null
    // 上一次 setMetadata 的 ART 位图引用。光比 URL 不够: 位图是异步换的,
    // URL 换新但位图还是旧的、或位图换新但 URL 已同步 —— 用引用比较,
    // 只要位图实例变了就重发, 保证任务栏封面最终切到新歌
    private var lastMetadataBitmap: Bitmap? = null

    // v2.1.6 · 会话合并：封面位图的 JPEG 编码缓存。
    // 歌词每推进一行就要重发一次会话 metadata，而 media3 的 artworkData 是 byte[]；
    // 不按位图实例缓存的话，每秒都要重压一张 512px 图（主线程，纯浪费）。
    private var cachedArtworkBytes: ByteArray? = null
    private var cachedArtworkBytesFor: Bitmap? = null

    /**
     * v1.8.0 · T5 / v2.0.2：上一次成功 post 通知的时刻（elapsedRealtime）。
     * 只作 [LyricNotifyGate] 的限流输入 —— 任何一次 post 都会刷新它（见 [updateNotify]）。
     */
    private var lastLyricNotifyAt = 0L

    // v2.1.5 · P1 探针计数（见 Companion.TAG_MEDIA_PANEL 的说明）。
    private var probeGatePost = 0
    private var probeGateDefer = 0
    private var probeGateSame = 0
    private var probeGateNotStarted = 0
    private var probeNotifyBuilds = 0
    // v2.1.5 · P1：**最后一次真正 setMetadata 出去的那一份**（键集与两行文字）。
    // 不读 MediaSessionCompat（androidx.media 1.7.0 的会话侧没有 metadata getter），
    // 而是记下应用发布的事实 —— 与 `dumpsys media_session` 里系统读到的那一份对照，
    // 「应用发布了什么 / 系统收到了什么」才是可归因的两条独立证据。
    private var lastPublishedPanelKeys = ""
    private var lastPublishedPanelTitle: String? = null
    private var lastPublishedPanelArtist: String? = null
    private var lastPublishedPanelDisplaySubtitle: String? = null

    /**
     * v2.0.2：**通知里当前那一行歌词**（不是「当前播放到的那一行」）。
     *
     * 去重的判据必须是「通知里已经是什么」，所以它只在 [updateNotify] 真的发出去之后才更新；
     * 初值是 [LyricNotifyGate.NEVER_POSTED] 而不是 `null` —— `null` 是有意义的行取值
     * （「当前没有歌词行」），混用会让第一首无歌词的歌永远不刷新。
     */
    private var lastPostedLyricLine: String? = LyricNotifyGate.NEVER_POSTED

    /** v2.0.2：被限流时用的延迟重试（保证密集段落的最后一行一定会到达，不丢内容）。 */
    private val lyricNotifyHandler = Handler(Looper.getMainLooper())
    private val lyricNotifyRetry = Runnable { onMediaLyricLineChanged(mediaLyricFrame.notificationKey) }

    // v2.1.6 · 会话合并：`setPlaybackState` 的去重状态（lastPlaybackStateInt /
    // lastPlaybackStateSentAt / STATE_MIN_INTERVAL_MS）随 legacy 会话一起删掉了 ——
    // 现在 playback state 由 media3 的 MediaSession 自己从 player 转发，
    // 不需要应用限流，也不会再把暂停态的 speed 写成 1.0。

    // v2.0.0 · T3：离线曲目索引的写入去重（每首歌只在首次起播 / 时长首次可知时落一次盘）。
    private var offlineRecordedSongId = -1L
    private var offlineRecordedKey: String? = null
    private var offlineRecordedDurationMs = -1L

    /**
     * v2.0.0 · T3：把「真的播起来了」的歌写进 [OfflineLibrary]（离线缓存管理页的清单来源）。
     *
     * 挂在 [updatePlaybackState] 而不是 `playUrl` 的原因是**覆盖面**：gapless 自动接续与
     * 车机点播都不经过 `playUrl`，而 2Hz 心跳只在 `player.isPlaying` 时跑 ——
     * 「心跳跑到了」本身就等于「这歌真的开始出声了」，比在 `playUrl` 里乐观写入更贴近
     * [OfflineLibrary] 的语义（列表 = 这台设备真的播过的歌）。
     *
     * 只认带 [OfflineKeys.QUERY_KEY] 的 URL：那是唯一会走 [OfflineAudioCache] 的路径，
     * 别的 URL 没有可命中的缓存条目，写进索引只会让 UI 说谎。
     */
    private fun maybeRecordOfflineLibrary(durationMs: Long) {
        // 只在真的在播时写：updatePlaybackState 还会被 BUFFERING / 封面加载等路径调用，
        // 那些时刻缓存里一个字节都还没有，写进去就是「列表说有、离线放不出来」。
        if (!player.isPlaying) return
        val songId = mediaSongId ?: return
        if (songId <= 0L) return
        val uri = player.currentMediaItem?.localConfiguration?.uri?.toString() ?: return
        val key = OfflineKeys.keyOf(uri) ?: return
        if (songId == offlineRecordedSongId && key == offlineRecordedKey &&
            (durationMs <= 0L || durationMs == offlineRecordedDurationMs)
        ) {
            return
        }
        offlineRecordedSongId = songId
        offlineRecordedKey = key
        offlineRecordedDurationMs = durationMs
        runCatching {
            OfflineLibrary.record(
                context = this,
                songId = songId,
                name = mediaTitle,
                artist = mediaArtist,
                albumPicUrl = currentArtworkUrl,
                durationMs = durationMs,
                cacheKey = key,
                level = OfflineKeys.levelOf(key),
            )
        }
    }

    private fun currentMediaDisplay(): MediaDisplayLines.Lines {
        val frame = mediaLyricFrame
        return MediaDisplayLines.of(mediaTitle, mediaArtist, frame.original, frame.translation, frame.options)
    }

    private fun updatePlaybackState() {
        val dur = if (player.duration > 0) player.duration else 0L
        // v2.0.0 · T3：起播后 500ms 内的第一次心跳就把这首歌写进离线曲目索引（幂等，见该函数）。
        runCatching { maybeRecordOfflineLibrary(dur) }

        // v2.1.6 · 会话合并：**playback state 不再由应用手工 setPlaybackState**。
        // 合并前这里每 ≥900ms 往 legacy MediaSessionCompat 灌一次
        // `PlaybackStateCompat.Builder().setState(state, position, 1f)`；现在只剩 media3
        // 一条会话，而 media3 的 MediaSession 会**自己**把 player 的状态（state/position/
        // bufferedPosition/可用命令）转发给平台，比手写的那份更准 ——
        // 旧实现把 speed 硬写成 `1f`，暂停时系统仍以为速度是 1.0（`dumpsys media_session`
        // 里 legacy 那条 `state=2, speed=1.0`、media3 那条 `state=2, speed=0.0` 就是这个 bug）。
        //
        // Metadata 仍然要应用自己写：会话的 metadata 来自当前 MediaItem 的 MediaMetadata，
        // 而歌词行不在 MediaItem 里。去重规则与 v2.1.5 逐字节一致 —— 只在
        // title/artist/duration/封面变化时才重发，绝不每 250ms 走一遍跨进程 IPC。
        // v1.5.1 · D：媒体面板歌词。有歌词行时第一行 = 当前歌词、第二行 = 「歌名 · 艺人」；
        // 没有就走「歌名 / 艺人」。排布规则抽在 MediaDisplayLines（JVM 单测覆盖）。
        val frame = mediaLyricFrame
        val display = MediaDisplayLines.of(mediaTitle, mediaArtist, frame.original, frame.translation, frame.options)
        if (display.title != lastMetadataTitle || display.subtitle != lastMetadataArtist ||
            display.trackInfo != lastMetadataTrackInfo ||
            dur != lastMetadataDuration || currentArtworkUrl != lastMetadataArtwork ||
            currentArtworkBitmap !== lastMetadataBitmap
        ) {
            // 通知正文那一份**永远**跟着歌词走（上面那个 display）。
            // 会话 metadata 那一份受回退开关控制，见 [sessionMetadataFollowsLyrics]。
            // 分支逻辑抽在 MediaSessionMerge.sessionLines（JVM 单测覆盖）。
            val sessionLines = MediaSessionMerge.sessionLines(
                songTitle = mediaTitle,
                songArtist = mediaArtist,
                lyricLine = frame.original,
                followLyrics = sessionMetadataFollowsLyrics,
                translatedLine = frame.translation,
                options = frame.options,
            )
            publishSessionMetadata(sessionLines, dur)
            // v2.1.5 · P1：记下**这一份发布了什么**，供探针与 dumpsys 对照。
            // v2.1.6：键名与 v2.1.5 保持一致（`dumpsys media_session` 打印的就是这一套），
            // 这样跨版本的两份 dumpsys 可以直接 diff。media3 的 MediaMetadata 没有
            // METADATA_KEY_* 常量，所以这里写字面量。
            lastPublishedPanelKeys = "TITLE,ARTIST,DURATION,DISPLAY_SUBTITLE" +
                (if (currentArtworkBitmap != null) ",ARTWORK_DATA,ARTWORK_URI" else "")
            lastPublishedPanelTitle = sessionLines.title
            lastPublishedPanelArtist = sessionLines.subtitle
            lastPublishedPanelDisplaySubtitle = ""
            logMediaPanelSnapshot()
            lastMetadataTitle = display.title
            lastMetadataArtist = display.subtitle
            lastMetadataTrackInfo = display.trackInfo
            lastMetadataDuration = dur
            lastMetadataArtwork = currentArtworkUrl
            lastMetadataBitmap = currentArtworkBitmap
        }
    }

    /**
     * v2.1.6 · 会话合并的回退开关。
     *
     * `true`（默认）= 会话 metadata 随歌词行刷新 —— 保持 v1.5.1 起
     * 「锁屏 / 系统媒体面板显示当前歌词行」的行为，与 v2.1.5 逐字节一致。
     * `false` = 会话 metadata 只写「歌名 / 艺人」，歌词只留在通知正文里。
     *
     * 为什么做成可切换：这一版把两条会话合成一条，会话 metadata 由
     * [publishSessionMetadata] 通过 `player.replaceMediaItem` 写入。**「替换当前项只换
     * metadata、不会让 ExoPlayer 重新缓冲」是 media3 的行为假设，必须在真机上 A/B 对照**
     * （任务书铁律：平台假设不能只在单一设备验证）。留这个开关就是为了在真机上一条命令
     * 就能切到另一侧复测，而不必重新打包：
     *
     * ```
     * # 关掉（回退到「会话只讲歌的身份」）
     * adb shell run-as com.takahashirinta.ncrust sh -c \
     *   'sed -i "s|<boolean name=\"session_metadata_lyrics\" value=\"true\"/>||" shared_prefs/ncrust_settings.xml'
     * # 或直接在设置里写入同名 boolean 后重启应用
     * ```
     *
     * 取值来源 `ncrust_settings`，**缺失即默认 true** —— 所以对既有用户是零行为变化，
     * 也没有「加字段 = 加迁移逻辑」的问题（这不是跨版本存活的缓存表，缺 key 就是默认值）。
     */
    private val sessionMetadataFollowsLyrics: Boolean
        get() = getSharedPreferences("ncrust_settings", 0)
            .getBoolean("session_metadata_lyrics", true)

    /**
     * 把两行文案与时长写进**当前 MediaItem 的 metadata** —— 这是 v2.1.6 合并后
     * 会话 metadata 的唯一来源。
     *
     * ## 为什么必须绕 MediaItem
     *
     * media3 没有「直接给会话 setMetadata」的公开 API：会话的 metadata 就是
     * `Player.getMediaMetadata()`，而它等于当前 `MediaItem.mediaMetadata`。
     * 所以要更新会话的标题，只能改当前那一项的 metadata。
     *
     * ## 为什么 `replaceMediaItem` 不会打断播放（**必须在真机上验证，已验**）
     *
     * ExoPlayer 的 `MediaSourceList` 在替换当前项时按
     * `MediaItem.localConfiguration` 比较：**localConfiguration 相同就复用原来的
     * MediaSource、只更新 mediaItem 引用**，不重建 MediaPeriod、不重新缓冲。
     * 本函数的入参是 `current.buildUpon().setMediaMetadata(...)` —— URI / mediaId /
     * MIME 一个都没动，只有 metadata 变，正落在这条复用路径上。
     *
     * 真机证据（WGR-W09 / HarmonyOS 4.2）：连续播放期间跨多个歌词行采样，
     * position 单调推进、`state=3` 无 BUFFERING 抖动 —— 见
     * `docs/verification/v2.1.6/after/` 与 `REGRESSION.md` 的「歌词刷新不打断播放」一节。
     *
     * @param lines 会话要发布的两行（受 [sessionMetadataFollowsLyrics] 控制）
     */
    private fun publishSessionMetadata(lines: MediaDisplayLines.Lines, dur: Long) {
        val index = player.currentMediaItemIndex
        if (index < 0 || index >= player.mediaItemCount) return
        val current = player.getMediaItemAt(index)
        // 浏览树里的文件夹项（车机 root/每日推荐…）没有 localConfiguration，不可播。
        // 往它身上写 metadata 没有意义，而且 replaceMediaItem 会把它变成当前项之外的东西。
        if (current.localConfiguration == null) return

        val meta = MediaMetadata.Builder()
            .setTitle(lines.title)
            .setArtist(lines.subtitle)
            .setDescription(lines.trackInfo)
            .setDurationMs(dur)
        // 保留 item 原有的 albumTitle / mediaType / isPlayable 等字段（buildUpon 已经带了，
        // 这里只覆盖我们要动的那几个，其余原样透传）。
        current.mediaMetadata.albumTitle?.let { meta.setAlbumTitle(it) }
        current.mediaMetadata.mediaType?.let { meta.setMediaType(it) }
        current.mediaMetadata.isBrowsable?.let { meta.setIsBrowsable(it) }
        current.mediaMetadata.isPlayable?.let { meta.setIsPlayable(it) }
        current.mediaMetadata.artworkUri?.let { meta.setArtworkUri(it) }
        // v1.5.0 的实测结论：系统任务栏 / 锁屏的媒体卡**优先读会话里的 ART 位图**，
        // 拿不到才退化成自己去拉 artworkUri（很多 ROM 干脆不拉，封面就是空的）。
        // 所以位图必须随 metadata 一起过去。合并后用 media3 的 artworkData 承载：
        // 一次压缩、按位图实例缓存，歌词推进时不会重复编码。
        currentArtworkBitmap?.let { bmp ->
            artworkBytesFor(bmp)?.let { bytes ->
                meta.setArtworkData(bytes, MediaMetadata.PICTURE_TYPE_FRONT_COVER)
            }
        }
        player.replaceMediaItem(index, current.buildUpon().setMediaMetadata(meta.build()).build())
    }

    /**
     * 把封面位图编码成 `artworkData` 用的字节。**按位图实例缓存** ——
     * 歌词行每次推进都会重发 metadata，不缓存就会每秒重压一张 512px 图。
     *
     * 用 JPEG 而不是 PNG：512px 的 PNG 动辄 300–500 KB，而会话 metadata 走 Binder
     * （单次事务 1 MB 上限，还要跟其余字段共用）；JPEG(q=85) 通常 40–80 KB，
     * 且封面不需要 alpha 通道。
     */
    private fun artworkBytesFor(bitmap: Bitmap): ByteArray? {
        if (cachedArtworkBytesFor === bitmap) return cachedArtworkBytes
        val bytes = runCatching {
            java.io.ByteArrayOutputStream().use { out ->
                bitmap.compress(Bitmap.CompressFormat.JPEG, 85, out)
                out.toByteArray()
            }
        }.getOrNull()
        cachedArtworkBytesFor = bitmap
        cachedArtworkBytes = bytes
        return bytes
    }

    /** Player 的当前选中轨道只代表正在播放的项，预载项不得写当前歌曲的码率。 */
    fun publishStreamBitrate() {
        if (!::player.isInitialized) return
        val item = player.currentMediaItem ?: return
        val identity = PreloadSlot.identityFromMediaId(item.mediaId) ?: return
        val selected = player.currentTracks.groups.firstOrNull {
            it.type == C.TRACK_TYPE_AUDIO && it.isSelected
        }
        val format = selected?.let { group ->
            (0 until group.length).firstOrNull { group.isTrackSelected(it) }?.let { group.getTrackFormat(it) }
        }
        val bitrate = StreamBitrate.resolve(
            format?.averageBitrate ?: -1,
            item.localConfiguration?.uri?.toString()?.let { OfflineAudioCache.contentLengthForUrl(it) } ?: 0L,
            player.duration,
        )
        if (bitrate > 0L) onBitrateChanged?.invoke(identity.first, identity.second, bitrate)
    }

    /**
     * 立刻广播一次当前进度。
     *
     * 进度 ticker 只在 `player.isPlaying` 时广播（见 [startProgressUpdates]），
     * 于是**暂停态 seek 后 UI 永远收不到新位置**：进度条停在旧位置，用户要按一次
     * 播放键才看到跳转。seek 属于"用户显式改变位置"的事件，与播放状态无关，
     * 必须在 seek 后立刻广播一次。
     */
    private fun publishProgressNow() {
        val dur = player.duration
        if (dur > 0) onProgressUpdate?.invoke(player.currentPosition, dur)
    }

    /**
     * 「播放 / 继续」。ExoPlayer 的 `play()` 只把 `playWhenReady` 置 true：media3 1.5.0 的
     * `setPlayWhenReadyInternal` 只在 READY/BUFFERING 时启动渲染器，STATE_ENDED 没有分支
     * ——所以队尾播完后再点播放键**什么都不会发生**（issue #29 的「点击播放键没有反应」），
     * 必须先 `seekTo(0)+prepare` 把播放器拉回可播状态。STATE_IDLE 同理（取流失败后停在
     * IDLE 时，prepare 才是真正的重试）。判定抽成纯函数
     * [PlaybackQueueLogic.needsRestartBeforePlay]，已有 JVM 单测。
     */
    internal fun hasPlayableItem(): Boolean = player.currentMediaItem != null

    internal fun resumePlayback() {
        if (waitingForUrl()) return
        if (onPlaybackResumeRequested?.invoke() == true) return
        if (!hasPlayableItem()) return
        if (PlaybackQueueLogic.needsRestartBeforePlay(
                player.playbackState, player.currentMediaItem != null,
            )
        ) {
            Log.d("PlaybackService", "resume: player state=${player.playbackState}, restarting from 0")
            player.seekTo(0)
            player.prepare()
        }
        player.play()
    }

    private fun startProgressUpdates() {
        progressJob?.cancel()
        // 未在播放时不起循环：由 onIsPlayingChanged(true) 再启动。暂停态的位置更新
        // 走 onPositionDiscontinuity / seek 后的 publishProgressNow，不靠空转 ticker。
        if (!player.isPlaying) return
        progressJob = scope.launch {
            while (isActive && player.isPlaying) {
                publishStreamBitrate()
                onProgressUpdate?.invoke(player.currentPosition, player.duration)
                updatePlaybackState()
                // v3.3.0 · 桌面播放卡片：这里是「整数秒变化」那一档的唯一来源。
                // 注意它跑在 **2Hz** 的 tick 里，而闸门只放行整数秒 ⇒ 桌面每秒最多被更新一次。
                // 后台预载的 60s 窗口与上报的 80% 阈值都依赖这条进度回调继续跑。
                pushWidgetUpdate()
                // 500 ms tick：歌词滚动/进度条精度感知不到差异，但把 UI 层 4Hz
                // 广播降到 2Hz，PlayerViewModel 的三个 StateFlow / SlimProgressBar
                // 每秒重绘次数直接减半，低端机主线程 snapshot 广播压力显著下降。
                updateLiveProgress()
                delay(500)
            }
        }
    }

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val channel = NotificationChannel(
                "ncrust_playback",
                "Arris 音乐播放",
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = "正在播放的音乐"
                setShowBadge(false)
                setSound(null, null)
                enableVibration(false)
            }
            getSystemService(NotificationManager::class.java)?.createNotificationChannel(channel)
        }
    }

    /**
     * v1.8.0 · T5 引入 / v2.0.2 重写：跨歌词行时重 post 媒体通知。
     *
     * ## 为什么「重 post」这件事本身是必需的
     *
     * 媒体通知的正文是**应用 post 的那一刻**烘进 extras 的；系统只在收到这条通知时读一次
     * 它引用的会话 metadata（AOSP `MediaDataManager.loadMediaDataInBg()` 就是在
     * `onNotificationPosted` 里 `create(token)` 再读一次），**之后不轮询**。media3 自己那条
     * 通知的刷新白名单也只有 playbackState / playWhenReady / metadata / timeline 四类事件，
     * **歌词行变化不在其中**。所以「不重发通知」== 「歌词永远停在最后一次 post 的那一行」，
     * 而「暂停/播放」恰好会走 `onIsPlayingChanged → updateNotify()` —— 这正是用户看到的
     * 「只有暂停再播放才刷新」。
     *
     * 歌词行本身一直是通的：`PlayerViewModel` 用 2Hz 位置流算出当前行，跨行时写
     * [mediaLyricLine]；`updatePlaybackState()`（2Hz）也一直在更新会话 metadata。
     * 断的只有「通知正文」这一环。
     *
     * ## v2.0.2 推翻了 v1.8.0 的版本闸门（真机实测，不是推理）
     *
     * v1.8.0 只在 `SDK_INT < P`（28）重 post，理由是「API 28+ 的 SystemUI 会自己从会话
     * metadata 重建媒体通知」。**那个前提不成立**：重建同样只发生在「通知被 post」那一刻。
     *
     * 实测（v2.0.1-gpl 原样，未改一行代码）：
     *  - 华为平板 WGR-W09 / HarmonyOS 4.2 / EMUI 14.2.0 / **Android 12（API 31）**：
     *    连续播放 47 秒，会话 metadata 推进了 **14 个不同的歌词行**，而通知正文
     *    `android.title` **47 秒一个字节没变**；
     *  - 荣耀 AGT-AN00 / MagicOS_9.0.0 / **Android 15（API 35）**：连续 38 秒同样冻结。
     * 两台设备 `SDK_INT` 都 ≥ 28 ⇒ 旧闸门让重 post 次数恒为 **0**。
     *
     * 所以现在**所有 API 版本都重 post**，不再按版本猜 ROM 会不会替应用重建。代价只是一次
     * 同 id 的 `notify()`（配合 `setOnlyAlertOnce(true)`，原地更新，不响不震不弹）；
     * 收益是「通知里那一行 == 正在唱的那一行」不再依赖任何 ROM 的实现细节。
     *
     * ## 限流与「不丢行」
     *
     * 判定全部收敛进 [LyricNotifyGate]（纯逻辑 + JVM 单测）：没进前台不发、与通知里当前
     * 那一行相同则不重发、距上次 post 不足 [LyricNotifyGate.MIN_INTERVAL_MS] 时
     * **延后重试而不是丢弃**。最后一条是本版新加的 —— 说唱段落里行变化可能快到 200ms 一次，
     * 旧实现直接丢弃，会让通知永远停在被丢掉的那一行上。
     */
    private fun onMediaLyricLineChanged(line: String?) {
        // Session metadata must also catch up when the user changes preferences while paused.
        if (isServiceStarted) runCatching { updatePlaybackState() }
        val decision = LyricNotifyGate.decide(
            line = line,
            lastPostedLine = lastPostedLyricLine,
            nowMs = SystemClock.elapsedRealtime(),
            lastPostAtMs = lastLyricNotifyAt,
            serviceStarted = isServiceStarted,
        )
        when (decision) {
            LyricNotifyGate.Decision.Post -> {
                probeGatePost++
                lyricNotifyHandler.removeCallbacks(lyricNotifyRetry)
                // Paused playback has no ticker: refresh session metadata with the same frame now.
                updateNotify()
                if (BuildConfig.DEBUG) {
                    Log.d(TAG_LYRIC_NOTIFY, "re-post on lyric line change: $line")
                }
            }

            is LyricNotifyGate.Decision.Defer -> {
                probeGateDefer++
                lyricNotifyHandler.removeCallbacks(lyricNotifyRetry)
                lyricNotifyHandler.postDelayed(lyricNotifyRetry, decision.retryInMs)
            }

            LyricNotifyGate.Decision.SkipNotStarted -> probeGateNotStarted++
            LyricNotifyGate.Decision.SkipSameLine -> probeGateSame++
        }
    }

    /**
     * v2.1.5 · P1 探针：把「媒体面板现在到底持有什么」整包打出来（仅 debug 包）。
     *
     * 只在**真的 setMetadata 之后**调用，所以它描述的是系统此刻读到的那一份，
     * 而不是应用打算写的那一份 —— 这个区别正是排查 ROM 兼容问题时最容易搞混的地方。
     */
    private fun logMediaPanelSnapshot() {
        if (!BuildConfig.DEBUG) return
        Log.d(
            TAG_MEDIA_PANEL,
            "keys=[" + lastPublishedPanelKeys + "] " +
                "title=" + lastPublishedPanelTitle +
                " artist=" + lastPublishedPanelArtist +
                " displaySubtitle='" + lastPublishedPanelDisplaySubtitle + "'" +
                " line=" + mediaLyricLine +
                " lastAt=" + lastLyricNotifyAt +
                " gate[post=" + probeGatePost + " defer=" + probeGateDefer +
                " same=" + probeGateSame + " notStarted=" + probeGateNotStarted + "] " +
                "notifyBuilds=" + probeNotifyBuilds
        )
    }

    private fun activeItem(): Boolean = hasActivePlaybackIntent(
        player.playWhenReady, player.playbackState, hasPlayableItem(),
    )

    private fun waitingForUrl(): Boolean = pendingRevision?.let(playRequestGeneration::isCurrent) == true

    internal fun offersPause(): Boolean = activeItem() || waitingForUrl()

    internal fun isActivelyBuffering(): Boolean = activeItem() &&
        player.playbackState == Player.STATE_BUFFERING &&
        player.playbackSuppressionReason == Player.PLAYBACK_SUPPRESSION_REASON_NONE

    internal fun networkRouteChanged() {
        loadRetry.routeChanged(SystemClock.elapsedRealtime())
    }

    internal fun shouldWaitForLoad(): Boolean {
        val now = SystemClock.elapsedRealtime()
        return loadRetry.shouldWait(now, waitingForAudio) &&
            !loadRetry.canRefreshStream(now, waitingForAudio, player.totalBufferedDuration)
    }

    private fun interruptPlayback() {
        pendingRevision = null
        onPlaybackInterrupted?.invoke() ?: playRequestGeneration.next()
        publishPauseAvailability()
    }

    internal fun pauseByUser() {
        interruptPlayback()
        player.pause()
        publishPauseAvailability()
    }

    internal fun keepCurrentStream(revision: Int) {
        if (pendingRevision != revision || !playRequestGeneration.isCurrent(revision)) return
        pendingRevision = null
        publishPauseAvailability()
    }

    /** Internal failure and user pause must not have the same cancellation semantics. */
    internal fun finishLookup(revision: Int, waitingForNetwork: Boolean) {
        if (!playRequestGeneration.isCurrent(revision)) return
        pendingRevision = revision.takeIf { waitingForNetwork }
        player.pause()
        publishPauseAvailability()
    }

    internal fun waitForSelection(intent: Intent) {
        val revision = intent.getIntExtra("playRevision", -1)
        if (!playRequestGeneration.isCurrent(revision)) return
        stopping = false
        pendingRevision = revision
        if (intent.getBooleanExtra("replaceItem", true) || !hasPlayableItem()) {
            clearPendingNext()
            player.stop()
            player.clearMediaItems()
            val id = intent.getLongExtra("songId", -1L)
            mediaSongId = id.takeIf { it > 0L }
            mediaSourceKey = intent.getStringExtra("sourceKey")
            mediaSourceId = intent.getStringExtra("sourceId")
            mediaMediaId = intent.getStringExtra("mediaId")
            mediaTitle = intent.getStringExtra("title").orEmpty()
            mediaArtist = intent.getStringExtra("artist").orEmpty()
            clearCurrentArtwork()
            mediaLyricFrame = MediaLyricFrame()
            updatePlaybackState()
        }
        ensurePlaybackForeground()
        updateNotify()
    }

    /** The Activity owns URL resolution. Do not keep a foreground service for an abandoned job. */
    internal fun releasePendingLookup() {
        pendingRevision = null
        if (!hasPlayableItem() && !stopping) {
            stopping = true
            stopForeground(STOP_FOREGROUND_REMOVE)
            isServiceStarted = false
            stopSelf()
        }
    }

    private var postedPause: Boolean? = null
    private var postedToggle: PendingIntent? = null

    private fun publishPauseAvailability() {
        val available = offersPause()
        onPauseAvailable?.invoke(available)
        if (isServiceStarted && postedPause != available) updateNotify()
    }

    internal fun onUiBackgrounding() {
        if (!offersPause()) return
        ensurePlaybackForeground(verifyNotification = true)
        val track = playingTrackKey() ?: return
        if (player.duration > 0L) {
            PlaybackStateManager.saveSongPosition(this, track.id, player.currentPosition, player.duration)
        }
    }

    private fun ensurePlaybackForeground(verifyNotification: Boolean = false) {
        if (stopping) return
        if (isServiceStarted && Build.VERSION.SDK_INT >= 29 &&
            foregroundServiceType and ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK == 0
        ) isServiceStarted = false
        if (verifyNotification && isServiceStarted) {
            val active = runCatching { getSystemService(NotificationManager::class.java)?.activeNotifications }.getOrNull()
            if (active != null) {
                val primary = active.firstOrNull { it.id == 1 }?.notification
                if (primary == null || primary.flags and Notification.FLAG_FOREGROUND_SERVICE == 0) {
                    isServiceStarted = false
                } else if (postedPause != offersPause() ||
                    primary.actions?.getOrNull(1)?.actionIntent != postedToggle
                ) {
                    updateNotify(restore = true)
                }
            }
        }
        if (!isServiceStarted) updateNotify()
    }

    private val notificationGate = PlaybackNotificationGate()
    private val liveUpdatePace = NotifyPace()
    private val retryCard = Runnable {
        if (instance === this && isServiceStarted) updateNotify()
    }

    private fun updateNotify(restore: Boolean = false) {
        if (stopping || instance !== this) return
        onPauseAvailable?.invoke(offersPause())
        pushWidgetUpdate()
        try {
            val card = PlaybackNotificationGate.Card(
                mediaSongId, mediaSourceKey, pause = offersPause(), ongoing = offersPause(),
                sessionAttached = mediaSession != null, lines = currentMediaDisplay(),
                artwork = currentArtworkBitmap?.generationId, color = currentDominantColor,
            )
            lyricNotifyHandler.removeCallbacks(retryCard)
            when (val decision = notificationGate.decide(
                card, SystemClock.elapsedRealtime(), restore || !isServiceStarted,
            )) {
                PlaybackNotificationGate.Decision.Skip -> return
                is PlaybackNotificationGate.Decision.Defer -> {
                    lyricNotifyHandler.postDelayed(retryCard, decision.delayMs)
                    return
                }
                PlaybackNotificationGate.Decision.Post -> Unit
            }
            probeNotifyBuilds++
            val n = buildNotification(card)
            if (!isServiceStarted) {
                startForeground(1, n)
                isServiceStarted = true
            } else {
                val manager = getSystemService(NotificationManager::class.java) ?: return
                manager.notify(1, n)
            }
            lastLyricNotifyAt = SystemClock.elapsedRealtime()
            notificationGate.didPost(card, lastLyricNotifyAt)
            lastPostedLyricLine = mediaLyricFrame.notificationKey
            postedPause = card.pause
            postedToggle = n.actions?.getOrNull(1)?.actionIntent
            if (Build.VERSION.SDK_INT >= 36) {
                liveUpdatePace.reset()
                updateLiveProgress()
            }
        } catch (e: Exception) {
            Log.e("PlaybackService", "Failed to update notification", e)
        }
    }

    private fun updateLiveProgress() {
        if (Build.VERSION.SDK_INT < 36 || !isServiceStarted || stopping) return
        if (!hasPlayableItem()) {
            LiveUpdateNotifier.cancel(this)
            return
        }
        if (liveUpdatePace.decide(SystemClock.elapsedRealtime(), NotifyReason.CONTENT) != NotifyPace.Decision.Post) return
        val display = currentMediaDisplay()
        LiveUpdateNotifier.update(
            this, display.title, display.subtitle, player.currentPosition.coerceAtLeast(0L),
            player.duration.coerceAtLeast(0L), player.isPlaying, display.trackInfo,
        )
    }

    /**
     * v3.3.0 · 桌面播放卡片（App Widget）：把当前播放状态推给桌面。
     *
     * ## 为什么调用点这么少
     *
     * 本方法被 `updateNotify()`（播放/暂停切换、切歌、跨歌词行）、`startProgressUpdates()`
     * 的 2Hz tick 调用，另有两条 seek 路径（`onPositionDiscontinuity` 的暂停态分支、
     * `"seek"` action）—— 也就是**调用频率远高于推送频率**。
     * 「该不该真的推」全部收敛在 `WidgetPushGate`（纯逻辑 + JVM 单测）里：
     * 只有播放/暂停切换、切歌、位置（整数秒）变化、尺寸变化、封面有无变化五种情况会漏到桌面上。
     * 位置判据对暂停态同样生效（v3.7.9 · R4）：暂停时位置自己不会走，所以「空闲零推送」
     * 依旧成立，而用户拖动进度条这种显式 seek 会推一次。调用方不需要自己算时机，也不必怕多调。
     *
     * 另一条硬约束：桌面上没有卡片时 `NcrustWidgetProvider.push` 会立刻返回，
     * 连一次 Binder 都不发（见 WidgetPresencePolicy）。
     *
     * ## 为什么在这里读字段（而不是让 widget 去服务上拿）
     *
     * `currentArtworkBitmap` / `currentDominantColor` 是**本类的私有状态**，而且封面位图
     * 会在暂停 N 秒后被 `scheduleArtworkIdleRelease` 主动释放 —— 那份生命周期只有本类知道。
     * 卡片侧只接收一份快照，不持有任何对本服务的引用。
     */
    private fun pushWidgetUpdate() {
        // 包一层 runCatching：桌面卡片是**次要消费者**，它出任何问题都不许影响播放。
        // 这不是洁癖 —— 本方法跑在 2Hz 的 tick 上，读的是 `player`（lateinit）与封面位图
        // 两条可能出状况的路径；通知那条通路本来就有同样的保护（updateNotify 里的
        // try/catch），卡片这条不该比它脆。
        runCatching {
            NcrustWidgetProvider.push(
                context = this,
                songId = mediaSongId ?: -1L,
                title = mediaTitle,
                artist = mediaArtist,
                isPlaying = player.isPlaying,
                showPause = offersPause(),
                positionMs = player.currentPosition.coerceAtLeast(0L),
                // player.duration 在时长未知时是 C.TIME_UNSET（Long.MIN_VALUE）⇒ 一律夹到 0，
                // 由 WidgetProgressSpec 判成「这一档不画进度条」。
                durationMs = player.duration.coerceAtLeast(0L),
                artwork = currentArtworkBitmap,
                accent = currentDominantColor,
            )
        }.onFailure { Log.w("PlaybackService", "widget push failed", it) }
    }

    private fun buildNotification(card: PlaybackNotificationGate.Card): Notification {
        val showPause = card.pause
        val display = card.lines
        val builder = NotificationCompat.Builder(this, "ncrust_playback")
            .setContentTitle(display.title)
            .setContentText(display.subtitle)
            .setSubText(display.trackInfo)
            .setSmallIcon(com.takahashirinta.ncrust.R.drawable.ic_tux_notification)
            .setOngoing(card.ongoing)
            // v1.8.0 · T5：逐行重 post 时不要再次提醒。媒体通知本身在 S6 上
            // defaults/sound/vibrate 全为空，但其它 ROM 未必 —— 显式声明，
            // 保证"刷新歌词"不会被用户感知成"又弹了一条通知"。
            .setOnlyAlertOnce(true)
            .setVisibility(NotificationCompat.VISIBILITY_PUBLIC)
            .setPriority(NotificationCompat.PRIORITY_DEFAULT)
            .setContentIntent(
                PendingIntent.getActivity(this, 0,
                    Intent(this, MainActivity::class.java),
                    PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
            )
            .addAction(android.R.drawable.ic_media_previous, "上一首", buildPI("previous"))
            .addAction(
                if (showPause) android.R.drawable.ic_media_pause else android.R.drawable.ic_media_play,
                if (showPause) "暂停" else "播放",
                buildPI(if (showPause) "pause" else "resume")
            )
            .addAction(android.R.drawable.ic_media_next, "下一首", buildPI("next"))
            .setStyle(
                androidx.media.app.NotificationCompat.MediaStyle()
                    // v2.1.6 · 会话合并：这里以前指向 legacy `MediaSessionCompat`
                    // （`NcrustSession`），于是通知栏引用一条会话、系统媒体面板引用另一条。
                    // 现在指向**唯一**那条 media3 会话的 compat token。
                    // media3 1.6 起 `sessionCompatToken` 被移除，官方给的口子换成
                    // `platformToken`（android.media.session.MediaSession.Token），
                    // 用 `MediaSessionCompat.Token.fromToken` 转成通知需要的类型。
                    .setMediaSession(
                        mediaSession?.platformToken?.let {
                            android.support.v4.media.session.MediaSessionCompat.Token.fromToken(it)
                        }
                    )
                    .setShowActionsInCompactView(0, 1, 2)
            )
            .setColor(card.color)
            .setColorized(true)

        if (currentArtworkBitmap != null) {
            builder.setLargeIcon(currentArtworkBitmap)
        }

        return builder.build()
    }

    private fun buildPI(action: String): PendingIntent {
        val i = PlaybackCommands.intent(this).apply { putExtra("action", action) }
        return PendingIntent.getService(this, action.hashCode(), i,
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
    }

    /**
     * v2.0.2：**不再让 media3 自己发第二条媒体通知。**
     *
     * ## 为什么会有两条（真机取证）
     *
     * `PlaybackService` 是 media3 的 `MediaLibraryService`，`onCreate` 里建了一个
     * `MediaLibrarySession`。而 media3 `MediaSessionService` 的默认实现会在播放进行时
     * **自己 post 一条媒体通知**：`onUpdateNotification(session, startInForegroundRequired)`
     * → `MediaNotificationManager.updateNotification(...)`，用的是
     * [androidx.media3.session.DefaultMediaNotificationProvider] 的
     * **id = 1001 / channel = `default_channel_id`（渠道名 "Now playing"）/ groupKey = `media3_group_key`**。
     * 本类同时又在 [updateNotify] 里发自己的 **id = 1 / channel = `ncrust_playback`**。
     * 两个 id 不同，谁也覆盖不了谁 ⇒ **同一个包在通知栏里挂两条媒体通知**。
     *
     * 实测（v2.0.1-gpl 原样）：
     *  - 华为平板 WGR-W09（HarmonyOS 4.2 / API 31）`dumpsys notification --noredact`
     *    两条都在；下拉通知栏是**两张一模一样的媒体卡片**（用户报的「双通知栏」）；
     *  - 荣耀 AGT-AN00（MagicOS_9.0.0 / API 35）同样两条，且系统播控卡片挑中的是
     *    media3 那条 —— 它的正文是 `title=null / text=null`（见下），于是**歌词条根本不出现**。
     *
     * ## 为什么 media3 那条注定没有歌词（顺带修掉的第二个坑）
     *
     * media3 的通知正文取自 media3 会话的 metadata，而 media3 会话的 metadata 来自
     * **当前 `MediaItem` 自带的 `MediaMetadata`**：
     *  - 手动起播走的 [playUrl] 建的是裸 `MediaItem.fromUri(url)` —— **一个字段都没有**，
     *    于是那条通知 `android.title=null / android.text=null`；
     *  - 无缝预载走的 `buildPreloadMediaItem` 有 title/artist，AUTO 接续后那条通知能显示
     *    歌名/艺人，但**永远不会有歌词** —— 歌词只写进 `MediaSessionCompat`
     *    （见 [updatePlaybackState]），从来没进过 media3 会话。
     *
     * 换句话说：媒体通知这一份产物，多出来的那条要么是空的、要么是无歌词的重复项，
     * 没有任何场景是用户想要的。
     *
     * ## 修法：覆盖成空实现，通知由 [updateNotify] 单点管理
     *
     * media3 的判定链是（`media3-session-1.5.0` 字节码核实）：
     * ```
     * onUpdateNotification(session, startInForegroundRequired)   // 本方法
     *   ├─ onUpdateNotification(session)          // 单参版，只把 defaultMethodCalled 置 true
     *   └─ if (defaultMethodCalled) getMediaNotificationManager().updateNotification(...)
     * ```
     * 只要**不调用 super**，`defaultMethodCalled` 保持 false ⇒ media3 完全不再 post id=1001。
     * 这正是 media3 官方给「我要自己发通知」留的口子。
     *
     * 代价与对策（都已落地，不是待办）：
     *  - media3 不再替我们 `startForeground` —— [updateNotify] 本来就在自己
     *    `startForeground(1, n)` / `notify(1, n)`；
     *  - media3 不再管「播放结束后撤通知」—— 本类有自己的 `"stop"` 分支
     *    （`stopForeground(STOP_FOREGROUND_REMOVE)` + `stopSelf`）与 [onTaskRemoved]；
     *  - 生命周期其余部分不受影响：`MediaSessionService.onTaskRemoved` / `onDestroy` /
     *    `pauseAllPlayersAndStopSelf` 的字节码里都不碰通知管理器（已逐个核实）。
     *
     * ⚠️ 升级到本版时，旧版 media3 留下的那条 id=1001 通知**不会自己消失**
     * （通知不随进程死亡回收），所以 [onCreate] 里显式 `cancel` 一次。
     */
    override fun onUpdateNotification(
        session: androidx.media3.session.MediaSession,
        startInForegroundRequired: Boolean,
    ) {
        // Keep one media notification, including when only a controller started playback.
        if (startInForegroundRequired && !isServiceStarted) ensurePlaybackForeground()
    }

    override fun onBind(intent: Intent?): IBinder? {
        return super.onBind(intent)
    }

    override fun onDestroy() {
        stopping = true
        pendingRevision = null
        observeVisualizationVolume(false)
        com.takahashirinta.ncrust.audio.EqualizerController.release()
        Log.d("PlaybackService", "onDestroy")
        LiveUpdateNotifier.cancel(this)
        instance = null
        onIsPlayingChanged?.invoke(false)
        onBufferingChanged?.invoke(false)
        onPauseAvailable?.invoke(false)
        PlaybackStateManager.updatePlayingState(this, false)
        isServiceStarted = false
        progressJob?.cancel()
        // v2.0.2：丢掉挂着的歌词重试，别让一个已销毁的服务再收到回调
        lyricNotifyHandler.removeCallbacks(lyricNotifyRetry)
        lyricNotifyHandler.removeCallbacks(retryCard)
        cancelArtworkIdleRelease()
        // Do NOT null the companion callbacks here — the ViewModel registers them once and
        // they must survive a service stop/restart cycle (e.g. stopSelf then play again).
        // ViewModel.onCleared() is responsible for clearing them when the ViewModel dies.
        currentArtworkBitmap = null
        mediaSession?.release()
        player.release()
        // R2：显式停掉 PCM 需求监听，避免已销毁的服务继续持有 snapshot observer。
        pcmDemandJob?.cancel()
        pcmDemandJob = null
        scope.cancel()
        // v3.3.0 · 桌面播放卡片：服务退出后桌面上的那张卡片必须跟着「停」下来。
        // 走**落盘状态**而不是 push()：此刻 player 已 release、位图已丢，
        // 服务侧已经没有可信的活数据了（详情见 pushFromPersistedState 的 KDoc）。
        // 放在 super.onDestroy() 之前 —— 它是纯粹的「把最后已知状态画一次」，
        // 与父类的清理没有先后依赖，早一点做能让卡片少挂一帧旧画面。
        runCatching { NcrustWidgetProvider.pushFromPersistedState(this) }
            .onFailure { Log.w("PlaybackService", "widget cleanup on destroy failed", it) }
        super.onDestroy()
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        if (offersPause()) {
            onUiBackgrounding()
            if (isServiceStarted) return
        }
        stopping = true
        pendingRevision = null
        isServiceStarted = false
        Log.d("PlaybackService", "onTaskRemoved")
        stopForeground(STOP_FOREGROUND_REMOVE)
        LiveUpdateNotifier.cancel(this)
        mediaTitle = "Arris"
        mediaArtist = ""
        mediaSongId = null
        clearPendingNext()
        currentArtworkBitmap = null
        currentArtworkUrl = null
        stopSelf()
        super.onTaskRemoved(rootIntent)
    }
}
