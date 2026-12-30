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
 *   - B3-1：缓冲策略按物理内存分档，≤3500 MiB 机型峰值缓冲减半。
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
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.SharedPreferences
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.graphics.drawable.BitmapDrawable
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.os.SystemClock
import android.util.Log
import android.view.KeyEvent
import androidx.annotation.OptIn
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.snapshotFlow
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import androidx.core.content.IntentCompat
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
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.LoadControl
import androidx.media3.exoplayer.analytics.AnalyticsListener
import androidx.media3.exoplayer.source.LoadEventInfo
import androidx.media3.exoplayer.source.MediaLoadData
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory
import com.takahashirinta.ncrust.BuildConfig
import com.takahashirinta.ncrust.NcrustApplication
import com.takahashirinta.ncrust.account.TrialPlaybackSetting
import com.takahashirinta.ncrust.auth.NeteaseTokenRefresher
import com.takahashirinta.ncrust.qq.QqMusicSourceProvider
import java.io.IOException
import java.lang.ref.WeakReference
import java.util.IdentityHashMap
import com.takahashirinta.ncrust.bili.BiliAuthStore
import com.takahashirinta.ncrust.bili.BiliPrefs
import com.takahashirinta.ncrust.network.BoundedParallel
import com.takahashirinta.ncrust.cache.CachedSeek
import com.takahashirinta.ncrust.cache.OfflineAudioCache
import com.takahashirinta.ncrust.cache.OfflineContent
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.cache.OfflineLibrary
import com.takahashirinta.ncrust.cache.OfflineUrlStore
import com.takahashirinta.ncrust.cache.offlineContent
import com.takahashirinta.ncrust.listen.TogetherSession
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
import com.google.common.util.concurrent.MoreExecutors
import com.google.common.util.concurrent.SettableFuture
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.library.LibraryManager
import com.takahashirinta.ncrust.network.CoverUrls
import com.takahashirinta.ncrust.network.DefaultNetworkObserver
import com.takahashirinta.ncrust.network.NetworkAvailability
import com.takahashirinta.ncrust.network.PlaybackNetworkRoute
import com.takahashirinta.ncrust.network.PlaylistApi
import com.takahashirinta.ncrust.network.RetrofitClient
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.network.model.AlbumItem
import com.takahashirinta.ncrust.network.model.ArtistItem
import com.takahashirinta.ncrust.source.MusicSource
import com.takahashirinta.ncrust.source.SourceIds
import com.takahashirinta.ncrust.source.SourceRouter
import com.takahashirinta.ncrust.source.TrackKey
import com.takahashirinta.ncrust.source.isResolvable
import com.takahashirinta.ncrust.source.musicSource
import com.takahashirinta.ncrust.source.playbackAccountRevision
import com.takahashirinta.ncrust.source.playbackAccountRevisions
import com.takahashirinta.ncrust.source.songRefOf
import com.takahashirinta.ncrust.ui.i18n.getSavedLanguageCode
import com.takahashirinta.ncrust.ui.i18n.stringsForCode
import com.takahashirinta.ncrust.ui.player.VisualizerSetting
import com.takahashirinta.ncrust.ui.player.WaveformStore
import com.takahashirinta.ncrust.ui.player.motion.MotionPrefs
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.updateAndGet
import com.takahashirinta.ncrust.ui.theme.CoverThemeColors
import com.takahashirinta.ncrust.ui.theme.CoverThemeExtractor
import com.takahashirinta.ncrust.ui.widget.NcrustWidgetProvider
import com.takahashirinta.ncrust.lyric.LyricsWordAnimationMode
import com.takahashirinta.ncrust.ui.settings.WidgetSettings
import com.takahashirinta.ncrust.ui.widget.WidgetLyrics
import com.takahashirinta.ncrust.ui.widget.WidgetPresence
import com.takahashirinta.ncrust.ui.widget.WidgetSnapshot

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
    private val settings by lazy { getSharedPreferences("ncrust_settings", MODE_PRIVATE) }
    private val trialPlaybackAllowed by lazy { MutableStateFlow(TrialPlaybackSetting.read(settings)) }
    private val controllerMediaResolver by lazy {
        ControllerMediaResolver(applicationContext, ::currentQualityLevel) { TrialPlaybackSetting.read(settings) }
    }
    private var widgetMode = WidgetSettings.FOLLOW
    private var widgetNextLine = true

    private fun readWidgetSettings() {
        widgetMode = WidgetSettings.modeOrDefault(settings.getString(WidgetSettings.MODE, null))
        widgetNextLine = settings.getBoolean(WidgetSettings.NEXT_LINE, true)
    }

    private var sessionMetadataFollowsLyrics = true
    private val sessionSettingsListener = SharedPreferences.OnSharedPreferenceChangeListener { prefs, key ->
        if (key == WidgetSettings.MODE || key == WidgetSettings.NEXT_LINE || key == null) {
            readWidgetSettings()
            refreshPlaybackWidget()
        }
        if (key == SESSION_LYRIC_PREF || key == null) {
            sessionMetadataFollowsLyrics = prefs.getBoolean(SESSION_LYRIC_PREF, true)
            updatePlaybackState()
        }
        if (key == TrialPlaybackSetting.KEY || key == null) {
            val allowed = TrialPlaybackSetting.read(prefs)
            trialPlaybackAllowed.value = allowed
            if (!allowed) {
                if (controllerOwnsQueue) {
                    removeControllerItems { it.localConfiguration?.offlineContent(this)?.kind == OfflineContent.TRIAL }
                } else if (removeQueuedItems {
                    val config = it.localConfiguration
                    config?.tag === PreviewPreload || config?.offlineContent(this)?.kind == OfflineContent.TRIAL
                }) {
                    clearPendingNext()
                }
            }
        }
    }
    private val visualizationVolume by lazy { PlaybackVisualVolume(this) }
    private var visualizationVolumeJob: Job? = null
    private var progressJob: Job? = null
    /**
     * v4.1.8：卡顿观察循环。**与 UI 生命周期、与 `playbackState` 都无关** ——
     * Service 起来就有，Service 销毁才停（见 [startStallWatch]）。
     *
     * 旧实现叫 `bufferProgressJob`，只在 `playbackState == STATE_BUFFERING` 时启动，
     * 于是「READY 但时钟不动」这一类现场根本没人观察（2026-11-22 真机故障）。
     */
    private var stallJob: Job? = null
    private val stallDetector = PlaybackStallDetector()
    private val rebufferLoop = RebufferLoopDetector()
    /** 诊断日志的节流（15 s 一条，别刷屏）与「本窗口内重建了几次通知」计数。 */
    private var lastStallTickAtMs = 0L
    private var notifyPostsSinceTick = 0
    private val playbackRecovery = PlaybackRecovery()
    private data class ControllerPlaylist(
        val track: TrackKey,
        val items: List<MediaItem>,
        val index: Int,
        val pendingFill: ControllerQueueFill?,
    )
    private data class ControllerTrialSkip(val playlist: ControllerPlaylist, val revision: Int)
    private data class RecoveryCacheCheck(val cacheRevision: Long, val allowTrial: Boolean)
    private enum class SourceRecovery { RETRY, WAIT_FOR_NETWORK }
    private data class FailedPlayback(
        val track: TrackKey,
        val positionMs: Long,
        val content: OfflineContent?,
        val controllerPlaylist: ControllerPlaylist?,
        val sourceRecovery: SourceRecovery?,
    ) {
        var lastCacheCheck: RecoveryCacheCheck? = null
    }
    private data class PausedControllerSourceFailure(val playback: FailedPlayback, val revision: Int)
    private var failedPlayback: FailedPlayback? = null
    private var pausedControllerSourceFailure: PausedControllerSourceFailure? = null
    internal val waitingForUncachedAudio: Boolean get() = failedPlayback?.sourceRecovery == SourceRecovery.WAIT_FOR_NETWORK
    private var playbackRecoveryJob: Job? = null
    private val transientFocusLoss = MutableStateFlow(false)

    private val checkpoint = PlaybackCheckpoint()
    private val queuePreload = ExoPlayer.PreloadConfiguration(12_000_000L)
    private var lastLocalStallRepair: TrackKey? = null
    private var lastLocalStallRepairRevision = -1
    /** R2：运行中 PCM 需求监听；随 Service 销毁取消，不做轮询。 */
    private var pcmDemandJob: Job? = null
    /**
     * v4.1.15：屏幕是否亮着。熄屏时强制关闭 audio offload。
     *
     * 之所以需要它：media3 在 offload 睡眠期间会主动放掉 partial wake lock
     * （`playWhenReady && !isSleepingForOffload()`），厂商 ROM 一旦让 offload 回调迟到，
     * 硬件缓冲排空、位置冻结 —— 正是「熄屏十几秒后断一下」的入口。熄屏改走软件解码后
     * ExoPlayer 持续持锁，代价只是熄屏时几个百分点的 CPU。
     */
    private val screenInteractive = mutableStateOf(true)
    private val screenPower by lazy(LazyThreadSafetyMode.NONE) { getSystemService(PowerManager::class.java) }
    private var screenStateReceiver: BroadcastReceiver? = null
    private val loadRetry = PlaybackLoadRetry()
    // The load policy runs on ExoPlayer's playback thread. Never query the player from it.
    @Volatile private var waitingForAudio = false
    private var lastDeferredStallLogAtMs = 0L
    private var isServiceStarted = false
    private var restartArmed = false
    private var playbackTransitionJob: Job? = null
    private data class ServiceRestart(
        val saved: PlaybackStateManager.SavedState,
        val track: TrackKey,
        val revision: Int,
        val startId: Int,
        val skipForward: Boolean? = null,
    )
    private var pendingServiceRestart: ServiceRestart? = null
    private var controllerTrialSkip: ControllerTrialSkip? = null
    private var canRestoreCurrentItem = true
    private var awaitingAppSelection = false
    private val canPersistServiceResume: Boolean get() =
        canRestoreCurrentItem && !awaitingAppSelection && activeOfflineBrowseSelection() == null
    private var controllerAdvanceSaved = false
    private data class PendingSelection(val revision: Int, val roomGeneration: Long?)
    private data class PendingCompletion(val revision: Int, val item: MediaItem)
    private var pendingSelection: PendingSelection? = null
    private val browseSelectionRevision = MutableStateFlow(0L)
    private class OfflineBrowseSelection(
        val selection: Long, val playback: Int, val controller: M3MediaSession.ControllerInfo, var playWhenReady: Boolean,
    ) {
        var prepare = false
        val appends = mutableListOf<SelectionAppend>()
    }
    private var pendingOfflineBrowseSelection: OfflineBrowseSelection? = null
    private var rejectedBrowseController: M3MediaSession.ControllerInfo? = null
    private data class ControllerQueueSegment(val items: List<MediaItem>, val references: List<SongItem>? = null)
    private data class ControllerQueueLookup(val batch: BrowseBatch, val online: Boolean)
    private enum class ControllerCacheWait { NONE, ANY_READY, READY_PREFIX }
    private data class ControllerAppendEdit(
        val requested: List<MediaItem>, val ready: List<IndexedValue<MediaItem>>,
        val remaining: List<IndexedValue<MediaItem>>, val deadline: Long, val resolvedOffline: Boolean,
    )
    private data class SelectionAppend(val index: Int?, val edit: ControllerAppendEdit)
    private class ControllerQueueFill(
        val earlier: ControllerQueueSegment,
        var upcoming: ControllerQueueSegment?,
        var installed: List<MediaItem>,
        val deadline: Long,
        var upcomingInsertionIndex: Int,
        val upcomingLookup: Deferred<ControllerQueueLookup>?,
        var waitsAfterOutage: Boolean,
    ) {
        var job: Job? = null
        val successorsDone = CompletableDeferred<Unit>()
    }
    private var pendingControllerFill: ControllerQueueFill? = null
    private class ControllerAppendRequest(val selection: Long, val playback: Int) {
        var lookup: Job? = null
    }
    private class PendingControllerAppend(
        val item: MediaItem, val ready: MediaItem?, val timeline: List<MediaItem>, val index: Int,
        val request: ControllerAppendRequest,
    ) {
        var previous = timeline.getOrNull(index - 1)
    }
    private val pendingControllerAppends = mutableListOf<PendingControllerAppend>()
    private enum class PlaylistOwner { APP, CONTROLLER_SELECTION, CONTROLLER_QUEUE }
    private var playlistOwner = PlaylistOwner.APP
    internal val controllerOwnsQueue: Boolean get() = playlistOwner == PlaylistOwner.CONTROLLER_QUEUE
    internal val ownsControllerPlayback: Boolean get() = playlistOwner != PlaylistOwner.APP
    internal val isPlayingControllerSelection: Boolean get() = ownsControllerPlayback && player.isPlaying
    internal val waitingForControllerSelection: Boolean get() = activeOfflineBrowseSelection() != null
    private var pendingCompletion: PendingCompletion? = null
    private var currentArtworkUrl: String? = null
    /** v2.1.0 · C：当前媒体项的音源身份（车机/通知路径按它路由取链）。 */
    private var mediaSourceKey: String? = null
    private var mediaSourceId: String? = null
    private var mediaMediaId: String? = null
    private var parsedMediaId: String? = null
    private var parsedMediaTrack: TrackKey? = null
    private data class MediaArtwork(val url: String, val bitmap: Bitmap, val jpeg: ByteArray?)
    private data class ArtworkTask(val url: String, val result: Deferred<MediaArtwork?>)

    private var currentArtwork: MediaArtwork? = null
    private val currentArtworkBitmap: Bitmap? get() = currentArtwork?.bitmap
    private var artworkLoadUrl: String? = null
    private var artworkLoadJob: Job? = null
    private var currentDominantColor: Int = 0xFF1DB954.toInt()
    // 封面加载代数: 每次 loadArtwork 自增, 完成时若代数已过期(期间又切了歌)
    // 则丢弃结果 —— 否则慢加载的上一首封面会覆盖新歌封面, 任务栏/锁屏
    // 显示上一首的图(切歌封面错位)。
    private var artworkGeneration = 0

    // 暂停空闲后释放当前和下一首封面。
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
        private const val SESSION_LYRIC_PREF = "session_metadata_lyrics"
        internal var callbackOwner: Any? = null
        // 车机浏览树节点 id。
        const val ROOT_ID = "ncrust_root"
        const val DAILY_ID = "ncrust_daily"
        const val FM_ID = "ncrust_fm"
        const val LIKED_ID = "ncrust_liked"

        var onProgressUpdate: ((Long, Long) -> Unit)? = null

        /** PlayerViewModel 将当前原文、译文和媒体歌词选项一同发布。 */
        @Volatile var mediaLyricFrame = MediaLyricFrame()
            set(value) {
                if (field == value) return
                field = value
                instance?.onMediaLyricLineChanged(value.notificationKey)
            }
        var onPlaybackEnded: (() -> Unit)? = null
        var onPlaybackPrevious: (() -> Unit)? = null
        var onPlaybackNext: (() -> Unit)? = null
        var onPlaybackInterrupted: (() -> Unit)? = null
        var onPlaybackResumeRequested: (() -> Boolean)? = null
        internal var onBrowsePlaybackIntentClaimed: (() -> Unit)? = null
        internal var onPlaybackRecoveryResolved: ((PlaybackRecoveryResult) -> Unit)? = null
        var onIsPlayingChanged: ((Boolean) -> Unit)? = null
        internal var onPauseAvailable: ((Boolean) -> Unit)? = null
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
        internal var onPlaybackError: ((Long, PlaybackFailure, String?) -> Unit)? = null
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
        internal var onPlaybackStalled: ((TrackKey, Long) -> Unit)? = null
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
         * v4.1.8：卡顿观察循环的采样间隔。
         *
         * 判据阈值是 [PlaybackStallDetector.DEFAULT_STALL_MS]（12 s），2 s 的采样粒度
         * 最多让判定晚 2 s；再密就对熄屏功耗不友好了。
         */
        private const val STALL_TICK_MS = 2_000L

        /**
         * v4.1.8：诊断日志的间隔。**默认开启**（release 包也打），因为它的唯一用途就是
         * 「下一次再卡死时能从 logcat 判断是时钟不前进还是数据源卡住」——
         * 只在 debug 包里打等于没有。15 s 一条，一小时 240 行，不会刷屏。
         *
         * **怎么读这条日志**（现场归因顺序）：
         * 1. `stalledFor` 持续增长且 `STALLED` 出现 ⇒ 判据命中，后面必然跟一条
         *    `Playback stalled` / `Stall self-repair`；
         * 2. `position` 在涨、`stalledFor=0` ⇒ 播放正常（此时若用户仍说没声音，
         *    问题在输出设备/音量，不在这条链路）；
         * 3. 两次 tick 之间出现远超 15 s 的**空洞**：先看空洞结束后的第一条日志 ——
         *    `state=READY isPlaying=true` 且位置比空洞前更靠后 ⇒ 空洞期间只是没有播放意图
         *    （暂停 / 音频焦点被抑制，这两段时间本就不打 tick）；位置**和空洞前完全一样**
         *    ⇒ 主线程或整个进程那段时间被冻结过，判据根本没机会跑（真机 PLC110 上实测
         *    播放期间 UID 是 FGS 状态、`isFrozen=false`，ColorOS 的 `osense.compress`
         *    只做内存页压缩，所以这一支在正常前台播放时不应出现）。
         */
        private const val STALL_DIAG_INTERVAL_MS = 15_000L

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
         * 只在 debug 包更新并打印诊断数据。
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
    private var nextArtworkTask: ArtworkTask? = null

    /**
     * B3-3 / 上游 f5593a8：音频 offload（硬件直通解码，低功耗路径）能力探测。
     *
     * **不是无条件启用**。media3 1.5.0 的 offload 开关是
     * `TrackSelectionParameters.AudioOffloadPreferences`（不是 1.6+ 那套
     * `DefaultRenderersFactory.setEnableAudioOffload`），本版用它 + 强制 gapless 支持。
     *
     * 真正的运行中门控在 [applyOffloadPolicy] + [observePcmDemand]：本 fork 的
     * [VisualizerRenderersFactory] 在 AudioSink 里挂了 `WaveformAudioSink` 取 PCM 给
     * 波形/动效，而 offload 会绕过应用侧处理链 —— 只要波形总开关或音频特征需求开着，
     * 就显式关闭 offload；用户运行中切换开关时监听会立刻重配当前流，不需要重启 Service。
     *
     * 这里只做设备能力探测并打日志，便于真机上区分「设备不支持」与「被门控关掉」。
     */
    private fun logAudioOffloadCapability() {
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
            screenInteractive = screenInteractive.value,
        )

    /** 启动时按当前需求设置一次；之后由 [observePcmDemand] 接管运行中变化。 */
    private fun applyOffloadPolicyForCurrentDemand() {
        applyOffloadPolicy(currentPcmDemand())
    }

    /**
     * v4.1.15：跟踪屏幕亮灭，把「熄屏时禁用 offload」喂给 [currentPcmDemand]。
     *
     * 用一次性的系统广播而不是轮询：`ACTION_SCREEN_ON/OFF` 是显式广播，注册成本为零。
     * 初值从 `PowerManager.isInteractive` 读，覆盖「服务在熄屏后被系统拉起」的路径
     * （此时收不到 SCREEN_OFF）。
     */
    private fun observeScreenState() {
        screenInteractive.value = screenPower?.isInteractive ?: true
        screenStateReceiver?.let { runCatching { unregisterReceiver(it) } }
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(context: Context?, intent: Intent?) {
                val interactive = when (intent?.action) {
                    Intent.ACTION_SCREEN_ON -> true
                    Intent.ACTION_SCREEN_OFF -> false
                    else -> screenPower?.isInteractive ?: true
                }
                if (screenInteractive.value == interactive) return
                screenInteractive.value = interactive
                if (interactive) refreshPlaybackWidget() else cancelWidgetWake()
                Log.i(
                    "PlaybackService",
                    "screen interactive=$interactive -> audio offload " +
                        if (interactive) "eligible again" else "forced off (keep wake lock)",
                )
            }
        }
        val filter = IntentFilter().apply {
            addAction(Intent.ACTION_SCREEN_ON)
            addAction(Intent.ACTION_SCREEN_OFF)
        }
        runCatching {
            ContextCompat.registerReceiver(this, receiver, filter, ContextCompat.RECEIVER_NOT_EXPORTED)
            screenStateReceiver = receiver
        }.onFailure { Log.w("PlaybackService", "screen state receiver unavailable", it) }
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
                    WaveformStore.displayGain = withContext(Dispatchers.IO) { visualizationVolume.sample(playerGain) }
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

    /**
     * 按设备**物理内存**分档的缓冲策略（B3-1）。
     *
     * 背景：默认 LoadControl 在重缓冲后仅攒 5s 就续播，网络略慢于码率时会「播一点断一点」，
     * 所以此前把目标缓冲拉到了 30–60s。但峰值缓冲正是播放器常驻内存的主要来源：
     * 无损 FLAC 按 ~1000 kbps 估算约 125 KB/s，60s 峰值 ≈ 7.5 MB，30s ≈ 3.7 MB。
     *
     * 用 totalMem 覆盖 3 GB 机型。低内存档预读上限减半，两个档位都维持此前实际生效的
     * 2 秒起播和 12 秒常规续播门槛。曲首快速回填仍由 EarlyRefill 单独判断。
     */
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
        sessionMetadataFollowsLyrics = settings.getBoolean(SESSION_LYRIC_PREF, true)
        Log.d("PlaybackService", "onCreate")
        logAudioOffloadCapability()

        // 扩展渲染器模式 ON：优先用平台解码器（API 27+ 的 FLAC 走系统解码，省电），
        // 只有当平台没有任何解码器支持该格式时才回退到扩展里的 FFmpeg 软件解码器。
        // 这正是 API 24–26 播放无损 FLAC 所需要的路径。
        // Observe decoded PCM synchronously only while a visualizer is visible.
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
                // v4.1.15：瞬时读超时按 1/2/4/8/16/30 s 重试（最多 6 次，覆盖满 buffer 窗口），
                // 避免一次 10 s 读超时就把整首（连同 30~60 s 缓冲和队列）判死。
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
        setGaplessPreloadEnabled(
            getSharedPreferences("ncrust_settings", MODE_PRIVATE).getBoolean("gapless_playback", false),
        )

        // 音频 offload：把 MP3/AAC 解码交给硬件 DSP，熄屏长听时 CPU 可以真正睡下去。
        // 要求设备支持 offload 下的无缝衔接，不支持就自动退回软件解码——无缝播放不能
        // 为省电让路。
        //
        // Compressed offload has no PCM to observe. Re-select the renderer when
        // waveform or motion consumers start or stop requesting samples.
        observeScreenState()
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
                ::interruptPlayback, ::resumeFromController, usesControllerQueue = { controllerOwnsQueue },
                prepareDeferredSelection = ::prepareOfflineBrowseSelection,
                cancelDeferredSelection = ::cancelOfflineBrowseSelection),
            libraryCallback()).build()

        player.addListener(object : Player.Listener {
            override fun onTimelineChanged(timeline: androidx.media3.common.Timeline, reason: Int) {
                if (reason == Player.TIMELINE_CHANGE_REASON_PLAYLIST_CHANGED) reconcileControllerQueueFill()
            }

            /**
             * 4.0.0：音频 session 变化（首次出声、切歌换音轨、切换输出设备）时挂均衡器。
             * 关着的时候这里什么都不做 —— [EqualizerController.attach] 只在 enabled 时创建 effect。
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
                if (waitingForAudio && player.playWhenReady) {
                    rebufferLoop.buffering(SystemClock.elapsedRealtime(), player.currentPosition)
                }
                if (state == Player.STATE_READY) publishStreamBitrate()
                if (state == Player.STATE_ENDED) {
                    playingTrackKey()?.id?.let { PlaybackStateManager.clearSongPosition(this@PlaybackService, it) }
                    // 观测点：走到末尾时播放器里还剩几项、当前是哪一首。count==1 说明
                    // 「没有下一首预载项」，与「回调没到 UI 层」是两种不同的故障，日志可区分。
                    Log.d(
                        "PlaybackService",
                        "STATE_ENDED count=${player.mediaItemCount} " +
                            "index=${player.currentMediaItemIndex} songId=$mediaSongId",
                    )
                    dispatchCompletion()
                }
                onBufferingChanged?.invoke(state == Player.STATE_BUFFERING)
                updatePlaybackState()
            }
            override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
                // v4.1.14：把**为什么会播/停**一次说全。
                //
                // 现场（2026-11-27）：用户报「打开拼多多就卡播放」，而 logcat 里只有
                // `playWhenReady=false reason=1`（USER_REQUEST = 由代码调 pause），
                // 光看这一行分不清是「媒体键」「焦点被抢」「我们自己按停」还是「UI 点的」。
                // 加上 suppression（焦点/路由抑制）与播放器状态后，下一次现场至少能直接判类：
                //   · suppression=AUDIO_FOCUS_LOSS* ⇒ 被别的应用抢了焦点（正确行为，但要决定要不要自动恢复）
                //   · suppression=NONE + reason=USER_REQUEST ⇒ 我们自己或外部媒体键调的 pause
                Log.d(
                    "PlaybackService",
                    "playWhenReady=$playWhenReady reason=${when (reason) {
                        Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST -> "USER_REQUEST"
                        Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_FOCUS_LOSS -> "AUDIO_FOCUS_LOSS"
                        Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_BECOMING_NOISY -> "BECOMING_NOISY"
                        Player.PLAY_WHEN_READY_CHANGE_REASON_REMOTE -> "REMOTE"
                        Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM -> "END_OF_MEDIA_ITEM"
                        else -> reason.toString()
                    }} suppression=${suppressionName(player.playbackSuppressionReason)} " +
                        "state=${playbackStateName(player.playbackState)} foreground=$isServiceStarted",
                )
                if (playWhenReady) {
                    cancelArtworkIdleRelease()
                } else {
                    if (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_FOCUS_LOSS ||
                        reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_BECOMING_NOISY
                    ) {
                        // A pending link or quality switch must not take focus back. Transient
                        // suppression leaves playWhenReady true and can still resume normally.
                        interruptPlayback(rememberForResume = true)
                    }
                    savePlaybackCheckpoint(player.currentPosition, player.duration, explicit = true)
                    scheduleArtworkIdleRelease()
                }
            }
            override fun onEvents(player: Player, events: Player.Events) {
                if (events.containsAny(
                        Player.EVENT_PLAYBACK_STATE_CHANGED,
                        Player.EVENT_PLAY_WHEN_READY_CHANGED,
                        Player.EVENT_PLAYBACK_SUPPRESSION_REASON_CHANGED,
                        Player.EVENT_MEDIA_ITEM_TRANSITION,
                        Player.EVENT_POSITION_DISCONTINUITY,
                    )
                ) {
                    if (events.containsAny(
                            Player.EVENT_PLAY_WHEN_READY_CHANGED,
                            Player.EVENT_PLAYBACK_SUPPRESSION_REASON_CHANGED,
                            Player.EVENT_MEDIA_ITEM_TRANSITION,
                            Player.EVENT_POSITION_DISCONTINUITY,
                        ) || !hasActivePlaybackIntent()
                    ) rebufferLoop.reset()
                    persistServiceResumeIntent()
                    restartStallObservation()
                    publishPauseAvailability()
                }
                // v4.1.14：抑制原因（焦点 / 路由 / scrub）变化单独记一条 ——
                // 焦点被抢时 playWhenReady 可能压根不翻（例如瞬时丢失后自动恢复），
                // 只有这一行能证明「那几秒是被系统按住的」。
                if (events.contains(Player.EVENT_PLAYBACK_SUPPRESSION_REASON_CHANGED)) {
                    transientFocusLoss.value = player.playbackSuppressionReason ==
                        Player.PLAYBACK_SUPPRESSION_REASON_TRANSIENT_AUDIO_FOCUS_LOSS
                    Log.i(
                        "PlaybackService",
                        "suppression changed -> ${suppressionName(player.playbackSuppressionReason)} " +
                            "playWhenReady=${player.playWhenReady} state=${playbackStateName(player.playbackState)}",
                    )
                }
            }
            override fun onIsPlayingChanged(isPlaying: Boolean) {
                observeVisualizationVolume(isPlaying && currentPcmDemand().requiresPcm)
                // v4.1.5：真的出声了 ⇒ 这条 URL 是能播的，解除离线兜底里的「不可播」标记。
                //
                // 为什么只有这里算「成功起播」：取链成功什么都没证明（URL 可以是死的）；
                // `prepare()` 进 STATE_READY 只证明容器解得开；**只有 isPlaying 翻真**才同时
                // 证明「URL 还能取到字节 + 解码链认这个文件 + AudioSink 渲染得出来」。
                // 不在这里解除的话，一次 403、一次换号前的会员判定、甚至一次误判，都会把
                // 这个档位从离线回放里摘掉，直到进程结束或清单被清空。
                if (isPlaying) {
                    // v4.1.15：出声只证明「这一小段是好的」。旧实现这里 `resetPlaybackRecovery()`
                    // 会把退避阶梯和 30 分钟窗口一起清掉 ⇒ 「播几秒、断十几秒」的链路里退避永远
                    // 停在第一档，复活退化成每 15 秒一次的换链节拍器（断音更密）。
                    // 现在只记健康起点；连续 60 s 正常播放后由 onPlayingStopped 统一复位。
                    onPlaybackConfirmed()
                    player.currentMediaItem?.localConfiguration?.uri?.toString()
                        ?.let { OfflineUrlStore.setPlaybackUsable(it, true) }
                } else {
                    if (playbackRecovery.onPlayingStopped(SystemClock.elapsedRealtime())) {
                        Log.i("PlaybackService", "playback stayed healthy -> reset resurrect backoff")
                    }
                }
                // B：暂停即预约释放封面位图，恢复播放则取消释放并补回封面。
                if (isPlaying) onPlaybackActive()
                else if (!hasActivePlaybackIntent()) scheduleArtworkIdleRelease()
                onIsPlayingChanged?.invoke(isPlaying)
                PlaybackStateManager.updatePlayingState(this@PlaybackService, isPlaying)
                updatePlaybackState()
                if (isPlaying) reconcilePlaybackForeground()
                updateNotify()
                // A controller can resume a bound or previously non-sticky service without
                // delivering another start command. Re-arm Android's restart policy once.
                if (isPlaying && !restartArmed && isServiceStarted && canPersistServiceResume) {
                    runCatching { startService(PlaybackCommands.intent(this@PlaybackService)) }
                        .onFailure { Log.w("PlaybackService", "Unable to arm playback restart", it) }
                }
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
                if (reason != Player.DISCONTINUITY_REASON_SEEK && reason != Player.DISCONTINUITY_REASON_SEEK_ADJUSTMENT) return
                savePlaybackCheckpoint(newPosition.positionMs, player.duration, explicit = true)
                if (!player.isPlaying) {
                    publishProgressNow()
                    updatePlaybackState()
                }
                pushWidgetUpdate()
            }

            override fun onPlaybackParametersChanged(playbackParameters: androidx.media3.common.PlaybackParameters) {
                refreshPlaybackWidget()
            }

            override fun onPlayerError(error: PlaybackException) {
                // 之前完全没有错误处理:解码/取流失败后播放器静默停在 IDLE,
                // UI 还显示"在播",实际既没声音也不跳歌。现在上报给 ViewModel
                // 降档重试,最低档仍失败则由 ViewModel 跳歌。
                val failure = failureOf(error)
                val failedUri = player.currentMediaItem?.localConfiguration?.uri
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
                handleFailedMedia(failure, failedUri) { sourceRecovery(failure, failedUri) }
            }
            override fun onMediaItemTransition(
                mediaItem: androidx.media3.common.MediaItem?,
                reason: Int
            ) {
                loadRetry.reset(playing = player.isPlaying)
                bitrateFileLength.reset()
                // 现在**所有**过渡都上报（AUTO / 手动 setMediaItem / 系统媒体控件 / 车机
                // seek）。只处理 AUTO 会让 UI 的 currentSongId 停在上一首，应用队列索引
                // 再也无法按音频事实回查（上游 #32）。auto 标志随回调交给 UI，用来区分
                // 「应用队列有没有推进」。
                //
                // mediaItem == null 只出现在 stop()/clearMediaItems()（播放错误清理、
                // 停止服务）：这不是一次「起播」，不能上报给 UI —— 否则会拿上一首的
                // identity 回查并预载下一首，等于在错误清理之后凭空恢复播放意图。
                if (mediaItem == null) return
                pendingSelection = null
                val auto = reason == Player.MEDIA_ITEM_TRANSITION_REASON_AUTO
                // v2.1.5：起播项的音源**从 item 自己身上读**。item 是 ExoPlayer 真正播的
                // 那一份，而 pendingNext* 是旁路（last-write-wins）—— 身份必须跟着 item 走，
                // 这正是跨源自动接续时会话/歌词留在上一首的接缝。
                val itemIdentity = trackForMediaId(mediaItem.mediaId)
                val itemSource = itemIdentity?.source
                val itemSongId = itemIdentity?.id
                if (itemSongId != mediaSongId || itemSource?.key != mediaSourceKey) {
                    resetTogetherPlaybackSpeed()
                    resetPlaybackRecovery()
                }
                failedPlayback = null
                checkpoint.reset(player.currentPosition.coerceAtLeast(0L))
                if (auto && itemSongId != null && itemSongId > 0L) {
                    mediaSongId?.let { PlaybackStateManager.clearSongPosition(this@PlaybackService, it) }
                }
                val itemUrl = mediaItem.localConfiguration?.uri?.toString()
                val browseDetails = mediaItem.browseDetails
                val itemMetadata = browseDetails?.catalogMetadata ?: mediaItem.mediaMetadata
                val itemTitle = itemMetadata.title?.toString()?.takeIf { it.isNotBlank() }
                val itemArtist = itemMetadata.artist?.toString()?.takeIf { it.isNotBlank() }
                val itemArtwork = itemMetadata.artworkUri?.toString()?.takeIf { it.isNotBlank() }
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
                    itemUrl?.let { OfflineUrlStore.rememberFromUrl(this@PlaybackService, it, browseDetails?.content) }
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
                    if (!controllerOwnsQueue && finishedItems > 0) player.removeMediaItems(0, finishedItems)
                    // 同一首「已经配置过」的曲目（手动 playUrl 的 normal path）不能把
                    // QQ 的 songmid / media_mid 抹成 null —— 那是取链/取词的路由载荷。
                    val sameAsConfigured = itemSongId != null && itemSongId > 0L &&
                        itemSongId == mediaSongId && itemSource?.key == mediaSourceKey
                    val resolvedTrack = browseDetails?.track
                        ?.takeIf { it == itemIdentity && (it.sourceId != null || it.mediaId != null) }
                    val payloadSourceId = if (resolvedTrack != null) resolvedTrack.sourceId
                        else mediaSourceId.takeIf { sameAsConfigured }
                    val payloadMediaId = if (resolvedTrack != null) resolvedTrack.mediaId
                        else mediaMediaId.takeIf { sameAsConfigured }
                    val payloadChanged = payloadSourceId != mediaSourceId || payloadMediaId != mediaMediaId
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
                        else {
                            currentArtworkUrl = itemArtwork
                            loadArtwork(itemArtwork)
                        }
                    }
                    if ((controllerOwnsQueue || !sameAsConfigured || payloadChanged) &&
                        itemSource != null && itemSongId != null && itemSongId > 0L
                    ) {
                        canRestoreCurrentItem = TogetherSession.memberPlayback.value.generation == null
                        persistPlaybackState(player.playWhenReady)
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
                val artwork = slotArtwork?.takeIf { it.isNotBlank() } ?: itemArtwork
                val preparedArtwork = artwork?.let(::takePreparedArtwork)
                clearPendingNext()
                playlistOwner = PlaylistOwner.APP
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
                if (artwork == null) {
                    clearCurrentArtwork()
                } else {
                    currentArtworkUrl = artwork
                    loadArtwork(artwork, preparedArtwork)
                }
                // 播完的项统一清掉：列表收敛回「当前 + 至多一首待播」。
                val finishedItems = player.currentMediaItemIndex
                if (finishedItems > 0) player.removeMediaItems(0, finishedItems)
                canRestoreCurrentItem = TogetherSession.memberPlayback.value.generation == null
                persistPlaybackState(player.playWhenReady)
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

            /**
             * v4.1.15：把「loader 正在重试」这件事记下来。
             *
             * [PlaybackLoadPolicy] 会在 10 s 读超时之后按 1/2/4/8/16/30 s 继续等，这期间
             * 播放器是 BUFFERING、位置不动 —— 12 s 卡顿判据**会**判出卡顿并 `stop + prepare`，
             * 把整条重试链打断。所以判据要先问一句「这是不是正在等网络」。
             */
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

            override fun onAudioSinkError(
                eventTime: AnalyticsListener.EventTime,
                audioSinkError: Exception
            ) {
                // Media3 can recover from a timestamp discontinuity or recreate an AudioTrack.
                // Only onPlayerError confirms a fatal failure. A frozen clock has its own watchdog.
                Log.w("PlaybackService", "AudioSink diagnostic: ${audioSinkError.javaClass.simpleName} " +
                    "state=${playbackStateName(player.playbackState)} position=${eventTime.currentPlaybackPositionMs}")
            }
        })
        createNotificationChannel()
        cancelStaleMedia3Notification()
        readWidgetSettings()
        settings.registerOnSharedPreferenceChangeListener(sessionSettingsListener)
        startProgressUpdates()
        // v4.1.8：卡顿观察循环随 Service 常驻（**不**随 buffering 状态/UI 生命周期开关）。
        startStallWatch()
        // 网络恢复后下一次采样可绕过退避，仍受本轮恢复窗口约束。
        scope.launch {
            val routes = DefaultNetworkObserver(this@PlaybackService)
            var previousRoute = routes.snapshot()
            PlaybackTransportRefresh.rememberInitialRoute(previousRoute)
            routes.changes().collect { route ->
                if (!previousRoute.isSameDefaultRoute(route)) loadRetry.routeChanged(SystemClock.elapsedRealtime())
                previousRoute = route
                PlaybackTransportRefresh.refresh(routes)
                if (route.online) {
                    val previous = playbackRecovery.resetBackoff()
                    if (previous > 0) {
                        Log.i(
                            "PlaybackService",
                            "network available -> reset resurrect backoff (was attempt=$previous)",
                        )
                    }
                }
            }
        }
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

    private fun Intent.playbackRoom(): Long? =
        getLongExtra("roomGeneration", -1L).takeIf { hasExtra("roomGeneration") }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // MediaButtonReceiver uses startForegroundService. Media3 dispatches the key
        // asynchronously, so waiting for a URL, a controller or READY can crash the process.
        if (intent?.action == Intent.ACTION_MEDIA_BUTTON && intent.startsPlayback()) {
            ensurePlaybackForeground()
            if (!hasPlayableItem() && !hasPendingPlayback() && playbackTransitionJob?.isActive != true &&
                activeOfflineBrowseSelection() == null && failedPlayback == null &&
                PlaybackStateManager.getState(this) == null
            ) {
                // Satisfy the foreground contract even for a stale headset button, then
                // release only this start. A later selection may already be queued.
                if (stopSelfResult(startId)) {
                    stopForeground(STOP_FOREGROUND_REMOVE)
                    isServiceStarted = false
                }
                restartArmed = false
                return START_NOT_STICKY
            }
        }
        val platformResult = super.onStartCommand(intent, flags, startId)
        val result = handleStartCommand(intent, startId, platformResult)
        restartArmed = result == START_STICKY
        return result
    }

    private fun handleStartCommand(intent: Intent?, startId: Int, platformResult: Int): Int {
        if (intent == null) return resumeSystemRestart(startId)
        // Public media-session commands remain handled by Media3; custom start extras are private.
        if (!PlaybackCommands.authorized(intent)) {
            return if (intent.action == Intent.ACTION_MEDIA_BUTTON) platformResult else playbackStartMode()
        }
        Log.d("PlaybackService", "onStartCommand action=${intent.getStringExtra("action")}")

        if (intent.hasExtra(PlaybackActionReceiver.WIDGET_REVISION)) {
            val revision = intent.getIntExtra(PlaybackActionReceiver.WIDGET_REVISION, -1)
            val action = intent.getStringExtra("action")
            // A launcher tap can be the first entry into this process. Fulfil the foreground
            // start even if a newer selection or Pause overtook it before delivery.
            val saved = PlaybackStateManager.getState(this)
            if (!isServiceStarted && !hasPlayableItem() && saved != null) {
                mediaTitle = saved.songName
                mediaArtist = saved.songArtist
            }
            ensurePlaybackForeground()
            if (!isServiceStarted || !playRequestGeneration.isCurrent(revision)) {
                if (!hasPlayableItem() && playbackStartMode() == START_NOT_STICKY) stopSelfResult(startId)
                return playbackStartMode()
            }
            if (!hasPlayableItem() && !hasPendingAppSelection() && activeOfflineBrowseSelection() == null &&
                (action == "next" || action == "previous")
            ) {
                if (saved != null && ownsServiceRestart(revision)) {
                    cancelPlaybackTransition()
                    if (beginSavedServiceRestart(saved, startId, skipForward = action == "next")) return START_STICKY
                }
                if (playbackStartMode() == START_NOT_STICKY) stopSelfResult(startId)
                return playbackStartMode()
            }
        }

        when (intent.getStringExtra("action")) {
            "wait_for_url" -> {
                // Only claim an empty service. A newer selection, a controller or a
                // resolved URL may already have taken ownership before delivery.
                if (!isServiceStarted && !hasPlayableItem() && playbackStartMode() == START_NOT_STICKY) {
                    waitForPlaybackSelection(intent.getIntExtra("playRevision", -1), intent.playbackRoom())
                    if (hasPendingAppSelection()) {
                        deferServiceResumeForAppSelection()
                        mediaTitle = intent.getStringExtra("title").orEmpty()
                        mediaArtist = intent.getStringExtra("artist").orEmpty()
                        ensurePlaybackForeground()
                    } else {
                        stopSelfResult(startId)
                    }
                }
                return playbackStartMode()
            }
            "preload_next" -> {
                enqueuePreload(intent)
                return playbackStartMode()
            }
            "pause_failed" -> {
                if (!playRequestGeneration.isCurrent(intent.getIntExtra("playRevision", -1)) || isPlayingControllerSelection) {
                    return playbackStartMode()
                }
                // A failed URL lookup has no playable item. Keep its selection during
                // backoff so the notification can cancel the retry even without the UI.
                if (intent.getBooleanExtra("waitingForNetwork", false) && hasPendingAppSelection()) {
                    player.pause()
                    return START_STICKY
                }
                if (activePhoneServiceRestart() != null) cancelPlaybackTransition()
                // A late quality failure may start the service before Android delivers its restart callback.
                if (hasSavedControllerRestart()) return playbackStartMode()
                pendingSelection = null
                if (recoveryTrack() != null) playbackRecovery.pauseForFailure(SystemClock.elapsedRealtime())
                player.pause()
                if (remainingSourceRecoveryMs() > 0L) {
                    persistServiceResumeIntent()
                    return START_STICKY
                }
                PlaybackStateManager.saveServiceResumeIntent(this, false)
                publishPauseAvailability()
                return START_NOT_STICKY
            }
            "pause" -> pauseByUser()
            "resume" -> { resumePlayback(startId) }
            "stop" -> {
                interruptPlayback()
                cancelControllerFill()
                PlaybackStateManager.clearState(this)
                isServiceStarted = false
                stopForeground(STOP_FOREGROUND_REMOVE)
                // v1.6.0 · D3：撤掉实时更新通知，别在状态栏留一条不动的进度条。
                LiveUpdateNotifier.cancel(this, LiveUpdateKind.PLAYBACK)
                mediaTitle = "Arris"
                mediaArtist = ""
                mediaSongId = null
                clearPendingNext()
                clearCurrentArtwork()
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

        val url = intent.getStringExtra("url")
        if (url != null) {
            if (!applyResolvedPlayback(intent, url) && !isServiceStarted) {
                // A queued startForegroundService can arrive after its selection was revoked.
                updateNotify()
                if (isServiceStarted) stopSelfResult(startId)
            }
        } else if (!isServiceStarted && mediaTitle != "Arris") {
            updateNotify()
        }
        return playbackStartMode()
    }

    private fun Intent.startsPlayback(): Boolean {
        val key = IntentCompat.getParcelableExtra(this, Intent.EXTRA_KEY_EVENT, KeyEvent::class.java) ?: return false
        if (key.action != KeyEvent.ACTION_DOWN || key.repeatCount != 0) return false
        return when (key.keyCode) {
            KeyEvent.KEYCODE_MEDIA_PLAY, KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE, KeyEvent.KEYCODE_HEADSETHOOK -> true
            else -> false
        }
    }

    private fun playbackStartMode(): Int =
        if (hasActivePlaybackIntent() || hasPendingPlayback() || playbackTransitionJob?.isActive == true ||
            remainingSourceRecoveryMs() > 0L
        ) {
            START_STICKY
        } else {
            START_NOT_STICKY
        }

    private fun resumeSystemRestart(startId: Int): Int {
        if (playbackStartMode() == START_STICKY) return START_STICKY
        val saved = PlaybackStateManager.serviceResumeState(this)
        if (saved != null && beginSavedServiceRestart(saved, startId)) return START_STICKY
        stopSelfResult(startId)
        return START_NOT_STICKY
    }

    private fun hasSavedControllerRestart(): Boolean {
        if (playlistOwner != PlaylistOwner.APP || hasPlayableItem() || pendingSelection != null) return false
        val saved = PlaybackStateManager.serviceResumeState(this) ?: return false
        val track = TrackKey.of(PlaybackStateManager.getSourceKey(this), saved.songId)
        return PlaybackStateManager.controllerQueueForResume(this, track) != null
    }

    private fun beginSavedServiceRestart(
        saved: PlaybackStateManager.SavedState, startId: Int, skipForward: Boolean? = null,
    ): Boolean {
        val revision = playRequestGeneration.current
        if (!ownsServiceRestart(revision)) return false
        // A routine restart gets one lookup. A network recovery can keep its original deadline.
        if (saved.resumeNetworkDeadlineMs == null) PlaybackStateManager.saveServiceResumeIntent(this, false)
        mediaTitle = saved.songName
        mediaArtist = saved.songArtist
        // A media key may have foregrounded the service already. Avoid publishing
        // another Play action just before launchServiceRestart publishes Pause.
        ensurePlaybackForeground()
        if (!isServiceStarted) {
            PlaybackStateManager.saveServiceResumeIntent(this, false)
            return false
        }
        PlaybackStateManager.saveManualServiceResumeIntent(this, false)
        RetrofitClient.init(this)
        NeteaseTokenRefresher.init(this)
        QqMusicSourceProvider.registerForPlayback(this)
        val savedTrack = TrackKey.of(PlaybackStateManager.getSourceKey(this), saved.songId)
        launchServiceRestart(ServiceRestart(saved, savedTrack, revision, startId, skipForward))
        return true
    }

    private fun launchServiceRestart(restart: ServiceRestart) {
        val (saved, _, revision, startId) = restart
        val deadline = saved.resumeNetworkDeadlineMs
        if (deadline != null) PlaybackStateManager.saveServiceNetworkRecoveryIntent(this, deadline)
        pendingServiceRestart = restart
        playbackTransitionJob = scope.launch {
            try {
                val resumed = if (deadline == null) restoreSavedServicePlayback(restart) else {
                    withTimeoutOrNull(deadline - System.currentTimeMillis()) { restoreSavedServicePlayback(restart) } == true
                }
                if (!resumed && playRequestGeneration.isCurrent(revision) &&
                    !hasActivePlaybackIntent() && !hasPendingPlayback()
                ) {
                    PlaybackStateManager.saveServiceResumeIntent(this@PlaybackService, false)
                    stopSelfResult(startId)
                }
            } finally {
                if (pendingServiceRestart === restart) {
                    pendingServiceRestart = null
                    // Destroying the service also cancels this job, after releasing the player.
                    if (isServiceStarted) publishPauseAvailability()
                }
            }
        }
        // Waiting for connectivity or a cached file has no ExoPlayer event.
        publishPauseAvailability()
        // A foreground start and its first update can still be queued when the UI
        // leaves. Recheck once after the burst, only for the same outstanding wait.
        scope.launch {
            delay(1_000L)
            if (isServiceStarted && pendingServiceRestart === restart &&
                waitingForServiceRestart() && ownsServiceRestart(restart.revision)
            ) {
                ensurePlaybackForeground(verifyNotification = true)
            }
        }
    }

    private suspend fun restoreSavedServicePlayback(restart: ServiceRestart): Boolean {
        val (saved, savedTrack, revision) = restart
        val controller = withContext(Dispatchers.IO) {
            PlaybackStateManager.controllerQueueForResume(this@PlaybackService, savedTrack)
        }
        // Do not wait for the old song's URL or briefly play it on a cold skip.
        restart.skipForward?.let { forward ->
            if (!ownsServiceRestart(revision)) return false
            if (controller != null) {
                val target = controller.index + if (forward) 1 else -1
                if (target !in controller.tracks.indices) return false
                return resumeControllerPlaylist(
                    controller.copy(index = target, content = null, advanceAfterCurrent = false), revision, 0L,
                )
            }
            val queue = (application as NcrustApplication).playback.queue
            queue.awaitRestored()
            if (!ownsServiceRestart(revision) || queue.songs.getOrNull(queue.index)?.let(QueueKeys::keyOf) != savedTrack) {
                return false
            }
            queue.skip(forward)
            return true
        }
        if (!ownsServiceRestart(revision) || !awaitSavedRecoverySource(saved, revision)) return false
        return if (controller != null) resumeControllerPlaylist(controller, revision, saved.resumePositionMs)
        else awaitAppRestartSource(saved, revision) &&
            (application as NcrustApplication).playback.resumeAfterServiceRestart(savedTrack, revision, saved)
    }

    private suspend fun resumeControllerPlaylist(
        queue: PlaybackStateManager.ControllerResumeQueue, revision: Int, savedPosition: Long?,
    ): Boolean {
        fun ownsRestart() = ownsServiceRestart(revision)
        val routes = DefaultNetworkObserver(this)
        val startIndex = queue.index + if (queue.advanceAfterCurrent) 1 else 0
        if (startIndex !in queue.tracks.indices) return false
        val forward = queue.tracks.subList(startIndex, queue.tracks.size)
        val earlier = savedControllerSegment(queue.tracks.subList(0, startIndex))
        val upcoming = savedControllerSegment(forward.subList(1, forward.size))
        val selected = forward.first()

        suspend fun attempt(deadline: Long): Boolean {
            if (queue.advanceAfterCurrent) return resumeEndedControllerQueue(selected, earlier, upcoming, deadline, revision)
            val startPosition = savedPosition ?: PlaybackStateManager.getSongPosition(this, selected.id)
            val seek = if (startPosition > 0L) CachedSeek(queue.content?.variant.orEmpty()) else null
            val selection = resolveStandalonePlayback(revision) {
                resolveControllerRestartSelection(selected, upcoming, deadline, seek, ::ownsRestart)
            }
            if (!ownsRestart() || selection == null || selection.items.isEmpty()) return false
            val position = if (selection.startsAtBeginning) 0L else {
                val updated = selection.items[0].localConfiguration?.offlineContent(this)
                positionForReplacementFile(selected.id, queue.content, updated) { startPosition }
            }
            val remaining = upcoming.takeUnless { selection.startsAtBeginning }
            startControllerRestart(selection.items, position, buildControllerFill(earlier, remaining, selection.items, deadline))
            return true
        }

        var onlineDeadline: Long? = null
        while (ownsRestart()) {
            val cache = restartCacheCheck()
            val route = routes.snapshot()
            val now = SystemClock.elapsedRealtime()
            if (!route.online) onlineDeadline = null
            val deadline = onlineDeadline ?: now + BROWSE_LOOKUP_BUDGET_MS
            if (deadline <= now) return false
            if (route.online) onlineDeadline = deadline
            val resumed = if (route.online) {
                resolveBeforeRouteChange(routes, route) { attempt(deadline) }
            } else attempt(deadline)
            if (resumed == true) return true
            if (!ownsRestart()) return false
            // Recheck the cache with the current route before waiting for another change.
            if (resumed == null || route.online && !route.isSameDefaultRoute(routes.snapshot())) continue
            if (route.online) return false
            awaitRestartSourceChange(routes, revision, cache)
        }
        return false
    }

    private suspend fun resumeEndedControllerQueue(
        successor: SongItem, earlier: ControllerQueueSegment, upcoming: ControllerQueueSegment, deadline: Long,
        revision: Int,
    ): Boolean {
        fun ownsRestart() = ownsServiceRestart(revision)
        var fill: ControllerQueueFill? = null
        fun ownsLookup() = fill?.let(::ownsControllerFill) ?: ownsRestart()
        val remaining = scope.lookupControllerTail(upcoming, ::ownsLookup, deadline)
        try {
            val first = resolveStandalonePlayback(revision) {
                lookupControllerQueue(savedControllerSegment(listOf(successor)), ::ownsRestart, deadline, parallel = true)
                    .items.map { it.value }
            } ?: return false
            if (!ownsRestart()) return false
            if (first.isNotEmpty()) {
                fill = buildControllerFill(earlier, upcoming, first, deadline, upcomingLookup = remaining)
                startControllerRestart(first, 0L, fill)
                return true
            }
            val later = resolveStandalonePlayback(revision) {
                lookupUpcomingControllerItems(upcoming, ::ownsRestart, deadline, remaining)
            } ?: return false
            if (!ownsRestart() || later.isEmpty()) return false
            startControllerRestart(later, 0L, buildControllerFill(earlier, null, later, deadline))
            return true
        } finally {
            if (fill == null) remaining?.cancel()
        }
    }

    private fun startControllerRestart(items: List<MediaItem>, position: Long, fill: ControllerQueueFill?) {
        acceptBrowseSelection(PlaylistOwner.CONTROLLER_QUEUE)
        pendingControllerFill = fill
        player.setMediaItems(items, 0, position)
        player.playWhenReady = true
        player.prepare()
    }

    private fun ownsServiceRestart(revision: Int): Boolean =
        playRequestGeneration.isCurrent(revision) && TogetherSession.memberPlayback.value.generation == null

    private suspend fun <T> resolveStandalonePlayback(revision: Int, lookup: suspend () -> T): T? =
        resolveUntilInvalidated({
            combine(TogetherSession.memberPlayback, playRequestGeneration.changes) { member, playback ->
                member.generation != null || playback != revision
            }.first { it }
        }, lookup)

    private suspend fun <T : Any> resolveBeforeRouteChange(
        routes: DefaultNetworkObserver, route: PlaybackNetworkRoute, lookup: suspend () -> T,
    ): T? = resolveUntilInvalidated({
        routes.changes().first { next ->
            if (next.online) !route.isSameDefaultRoute(next)
            else route.online && next.id == null
        }
    }) {
        PlaybackTransportRefresh.refresh(routes)
        lookup()
    }

    private suspend fun <T : Any> lookupOnDefaultRoute(
        deadline: Long, ownsRequest: () -> Boolean,
        waitsForSource: ((T) -> Boolean)? = null, keepWaitingResult: Boolean = false,
        lookup: suspend (PlaybackNetworkRoute) -> T,
    ): T? {
        val routes = DefaultNetworkObserver(this)
        var lastOfflineResult: T? = null
        while (ownsRequest() && SystemClock.elapsedRealtime() < deadline) {
            val route = routes.snapshot()
            val cache = if (waitsForSource != null && !route.online) restartCacheCheck() else null
            val resolved = resolveBeforeRouteChange(routes, route) { lookup(route) }
            if (resolved == null || !route.isSameDefaultRoute(routes.snapshot())) continue
            if (cache == null || waitsForSource?.invoke(resolved) != true) return resolved
            if (keepWaitingResult) lastOfflineResult = resolved
            val available = withTimeoutOrNull(deadline - SystemClock.elapsedRealtime()) {
                combine(routes.changes(), OfflineAudioCache.playbackChanges, trialPlaybackAllowed) { next, revision, allowTrial ->
                    next.online || revision != cache.cacheRevision || allowTrial != cache.allowTrial
                }.first { it }
            }
            if (available != true) break
        }
        return lastOfflineResult?.takeIf { ownsRequest() }
    }

    private suspend fun awaitAppRestartSource(saved: PlaybackStateManager.SavedState, revision: Int): Boolean {
        val routes = DefaultNetworkObserver(this)
        while (ownsServiceRestart(revision) && !routes.snapshot().online) {
            val cache = restartCacheCheck()
            val level = currentQualityLevel()
            val playableOffline = withContext(Dispatchers.IO) {
                val position = saved.resumePositionMs ?: PlaybackStateManager.getSongPosition(applicationContext, saved.songId)
                OfflineUrlStore.recallPlaybackResult(
                    applicationContext, saved.songId, level,
                    preferNonPreview = !cache.allowTrial,
                    seek = if (position > 0L) CachedSeek(saved.resumeFileVariant) else null,
                ) != null
            }
            if (!ownsServiceRestart(revision)) return false
            if (playableOffline && cache.allowTrial == trialPlaybackAllowed.value) break
            if (!routes.snapshot().online) awaitRestartSourceChange(routes, revision, cache)
        }
        return ownsServiceRestart(revision)
    }

    private data class RestartSourceUpdate(val endWait: Boolean, val cache: RecoveryCacheCheck)

    private fun restartCacheCheck() = RecoveryCacheCheck(OfflineAudioCache.playbackChanges.value, trialPlaybackAllowed.value)

    private fun restartSourceUpdates(routes: DefaultNetworkObserver, revision: Int) = combine(
        routes.changes(), OfflineAudioCache.playbackChanges, trialPlaybackAllowed,
        TogetherSession.memberPlayback, playRequestGeneration.changes,
    ) { route, cacheRevision, allowTrial, member, playback ->
        RestartSourceUpdate(
            route.online || member.generation != null || playback != revision,
            RecoveryCacheCheck(cacheRevision, allowTrial),
        )
    }

    private suspend fun awaitRestartSourceChange(
        routes: DefaultNetworkObserver, revision: Int, previousCache: RecoveryCacheCheck,
    ) {
        PlaybackStateManager.saveServiceResumeIntent(this, true)
        val update = restartSourceUpdates(routes, revision).first { it.endWait || it.cache != previousCache }
        if (update.endWait && playRequestGeneration.isCurrent(revision) &&
            pendingServiceRestart?.saved?.resumeNetworkDeadlineMs == null
        ) {
            PlaybackStateManager.saveServiceResumeIntent(this, false)
        }
    }

    private suspend fun awaitSavedRecoverySource(saved: PlaybackStateManager.SavedState, revision: Int): Boolean {
        if (saved.resumeNetworkDeadlineMs == null) return true
        val routes = DefaultNetworkObserver(this)
        if (ownsServiceRestart(revision) && !routes.snapshot().online) {
            restartSourceUpdates(routes, revision).first { update ->
                update.endWait || completeRecoveryCache(
                    saved.songId, currentQualityLevel(), saved.resumeFileVariant,
                    update.cache.allowTrial,
                ) != null && trialPlaybackAllowed.value == update.cache.allowTrial
            }
        }
        return ownsServiceRestart(revision)
    }

    private suspend fun completeRecoveryCache(
        songId: Long, level: String, variant: String?, allowTrial: Boolean,
    ): SongUrlResult? = withContext(Dispatchers.IO) {
        OfflineUrlStore.recallPlaybackResult(
            applicationContext, songId, level, preferNonPreview = !allowTrial,
            seek = CachedSeek(variant, completeOnly = true),
        )
    }

    private data class ControllerRestartSelection(val items: List<MediaItem>, val startsAtBeginning: Boolean)

    private suspend fun resolveControllerRestartSelection(
        current: SongItem,
        upcoming: ControllerQueueSegment,
        deadline: Long,
        seek: CachedSeek?,
        ownsRestart: () -> Boolean,
    ): ControllerRestartSelection? = resolveWithCurrentAccounts(setOf(current.musicSource), deadline, ownsRestart) { budget ->
        val first = controllerMediaResolver.resolve(
            listOf(songItem(current)), ownsRestart, references = listOf(current),
            lookupBudgetMs = budget, seek = seek,
        )
        val skipped = 0 in first.blockedPreviews
        val items = if (skipped) lookupControllerQueue(upcoming, ownsRestart, deadline, parallel = true).items else first.items
        ControllerRestartSelection(items.map { it.value }, skipped)
    }

    private fun savedControllerSegment(tracks: List<SongItem>) = ControllerQueueSegment(tracks.map(::songItem), tracks)

    private suspend fun lookupControllerQueue(
        segment: ControllerQueueSegment, ownsRequest: () -> Boolean, deadline: Long, preferredIndex: Int = C.INDEX_UNSET,
        parallel: Boolean = false,
        parallelism: Int = BoundedParallel.DEFAULT_MAX_CONCURRENCY,
        seek: CachedSeek? = null,
    ): BrowseBatch {
        val budget = deadline - SystemClock.elapsedRealtime()
        if (segment.items.isEmpty() || budget <= 0L) return BrowseBatch(emptyList(), emptySet())
        if (parallel) {
            return controllerMediaResolver.resolveSupplement(segment.items, ownsRequest, segment.references,
                preferredIndex, deadline, parallelism, seek)
        }
        return controllerMediaResolver.resolve(segment.items, ownsRequest, references = segment.references,
            preferredIndex = preferredIndex, lookupBudgetMs = budget, seek = seek)
    }

    private suspend fun lookupUpcomingControllerItems(
        segment: ControllerQueueSegment, ownsRequest: () -> Boolean, deadline: Long, pending: Deferred<ControllerQueueLookup>?,
    ): List<MediaItem> {
        val opened = pending?.await()?.reusableControllerLookup(deadline)
        return (opened ?: lookupDeferredControllerItems(segment, ownsRequest, deadline, wait = ControllerCacheWait.ANY_READY))
            .batch.items.map { it.value }
    }

    private fun ControllerQueueLookup.reusableControllerLookup(deadline: Long): ControllerQueueLookup? {
        val previews = TrialPlaybackSetting.read(settings)
        val ready = batch.items.filter { it.value.localConfiguration?.canReuseBrowseLink(this@PlaybackService, previews) == true }
        return when {
            ready.size == batch.items.size && (!previews || batch.blockedPreviews.isEmpty()) -> this
            deadline <= SystemClock.elapsedRealtime() -> copy(batch = batch.copy(items = ready))
            else -> null
        }
    }

    private suspend fun lookupDeferredControllerItems(
        segment: ControllerQueueSegment, ownsRequest: () -> Boolean, deadline: Long,
        preferredIndex: Int = C.INDEX_UNSET, parallelism: Int = BoundedParallel.DEFAULT_MAX_CONCURRENCY,
        wait: ControllerCacheWait = ControllerCacheWait.NONE,
        onOfflineWait: (() -> Unit)? = null,
    ): ControllerQueueLookup {
        val empty = ControllerQueueLookup(BrowseBatch(emptyList(), emptySet()), online = true)
        if (segment.items.isEmpty()) return empty
        val waitsForSource: ((ControllerQueueLookup) -> Boolean)? = if (wait != ControllerCacheWait.NONE &&
            segment.items.any(::isUnconfiguredControllerTrack)
        ) {
            { result ->
                val waiting = if (wait == ControllerCacheWait.ANY_READY) {
                    result.batch.items.isEmpty() && result.batch.blockedPreviews.isEmpty()
                } else {
                    val missing = unresolvedControllerItems(segment.items, result.batch).firstOrNull()?.index
                    missing != null && result.batch.items.none { it.index < missing }
                }
                if (waiting) onOfflineWait?.invoke()
                waiting
            }
        } else null
        return lookupOnDefaultRoute(deadline, ownsRequest, waitsForSource, keepWaitingResult = wait == ControllerCacheWait.READY_PREFIX) { route ->
            ControllerQueueLookup(lookupControllerQueue(segment, ownsRequest, deadline, preferredIndex, parallel = true,
                parallelism = parallelism), route.online)
        } ?: empty
    }

    private fun CoroutineScope.lookupControllerTail(
        segment: ControllerQueueSegment, ownsRequest: () -> Boolean, deadline: Long,
        onOfflineWait: (() -> Unit)? = null,
    ): Deferred<ControllerQueueLookup>? = segment.takeIf { it.items.isNotEmpty() }?.let {
        async {
            lookupDeferredControllerItems(it, ownsRequest, deadline,
                parallelism = BoundedParallel.DEFAULT_MAX_CONCURRENCY - 1, wait = ControllerCacheWait.ANY_READY,
                onOfflineWait = onOfflineWait)
        }
    }

    private fun ControllerQueueFill.matches(items: List<MediaItem>): Boolean =
        items.size == installed.size && hasInstalledPrefix(items)

    private fun ControllerQueueFill.hasInstalledPrefix(items: List<MediaItem>, count: Int = installed.size): Boolean =
        items.size >= count && (0 until count).all { sameControllerLink(installed[it], items[it]) }

    private fun sameControllerLink(expected: MediaItem, actual: MediaItem): Boolean {
        val details = expected.browseDetails
        return if (details != null) actual.browseDetails === details else actual.mediaId == expected.mediaId &&
            actual.localConfiguration?.uri == expected.localConfiguration?.uri
    }

    private fun ControllerQueueFill.adoptDeletions(items: List<MediaItem>): Boolean {
        if (items.isEmpty() || items.size >= installed.size) return false
        var originalIndex = 0
        var insertion = 0
        for (item in items) {
            while (originalIndex < installed.size && !sameControllerLink(installed[originalIndex], item)) originalIndex++
            if (originalIndex == installed.size) return false
            if (originalIndex < upcomingInsertionIndex) insertion++
            originalIndex++
        }
        installed = items
        upcomingInsertionIndex = insertion
        return true
    }

    private fun ControllerQueueFill.adoptAdditionsAndMoves(items: List<MediaItem>): Boolean {
        if (items.size < installed.size) return false
        val slots = controllerAppendSlots(items)
        if (slots.size != items.size) return false
        val retained = HashSet<Int>(installed.size)
        var insertion = 0
        // Keep the gap after the surviving items that originally preceded it.
        for ((index, item) in installed.withIndex()) {
            val slot = slots[controllerAppendAnchor(item)] ?: return false
            if (!retained.add(slot)) return false
            if (index < upcomingInsertionIndex) insertion = maxOf(insertion, slot + 1)
        }
        installed = items
        upcomingInsertionIndex = insertion
        return true
    }

    private fun buildControllerFill(
        earlier: ControllerQueueSegment, upcoming: ControllerQueueSegment?, installed: List<MediaItem>, deadline: Long,
        upcomingInsertionIndex: Int = installed.size,
        upcomingLookup: Deferred<ControllerQueueLookup>? = null,
        waitsAfterOutage: Boolean = false,
    ): ControllerQueueFill? {
        if (installed.isEmpty() || (upcomingLookup == null && deadline <= SystemClock.elapsedRealtime())) return null
        val remaining = upcoming?.takeIf { it.items.isNotEmpty() }
        if (earlier.items.isEmpty() && remaining == null) return null
        return ControllerQueueFill(earlier, remaining, installed, deadline, upcomingInsertionIndex, upcomingLookup,
            remaining != null && (waitsAfterOutage || !NetworkAvailability.isOnline(this)))
    }

    private fun reconcileControllerQueueFill() {
        val fill = pendingControllerFill ?: return
        if (!controllerOwnsQueue) return
        val timeline = List(player.mediaItemCount, player::getMediaItemAt)
        if (fill.job == null) {
            if (fill.matches(timeline)) restoreControllerQueue(fill)
            return
        }
        if (fill.hasInstalledPrefix(timeline)) {
            if (timeline.size > fill.installed.size) fill.installed = timeline
        } else if (fill.upcoming != null && fill.upcomingInsertionIndex > 0 &&
            fill.hasInstalledPrefix(timeline, fill.upcomingInsertionIndex)
        ) {
            // The visible suffix follows the slot reserved for the original successors.
            fill.installed = timeline
        } else if (!fill.adoptDeletions(timeline) && !fill.adoptAdditionsAndMoves(timeline)) {
            cancelControllerFill()
        }
    }

    private fun restoreControllerQueue(fill: ControllerQueueFill) {
        fill.job = scope.launch {
            try {
                val restored = restoreControllerSuccessors(fill)
                fill.successorsDone.complete(Unit)
                if (!restored) return@launch
                val earlier = lookupDeferredControllerItems(fill.earlier, { ownsControllerFill(fill) }, fill.deadline,
                    fill.earlier.items.lastIndex).batch.items
                if (!controllerFillStillInstalled(fill)) return@launch
                pendingControllerFill = null
                insertControllerItems(0, earlier.map { it.value })
                persistPlaybackState(hasActivePlaybackIntent())
            } finally {
                if (pendingControllerFill === fill) pendingControllerFill = null
                fill.successorsDone.complete(Unit)
            }
        }
    }

    private fun ownsControllerFill(fill: ControllerQueueFill): Boolean =
        pendingControllerFill === fill && controllerOwnsQueue

    private fun controllerFillStillInstalled(fill: ControllerQueueFill): Boolean =
        ownsControllerFill(fill) && fill.matches(List(player.mediaItemCount, player::getMediaItemAt))

    private suspend fun restoreControllerSuccessors(fill: ControllerQueueFill): Boolean {
        val upcoming = fill.upcoming ?: return true
        fun ownsFill() = ownsControllerFill(fill)
        if (fill.upcomingLookup != null || upcoming.items.size < 2) {
            return restoreControllerTail(fill, upcoming, fill.upcomingLookup)
        }
        // A held link later in the list must not delay the immediate successor.
        return coroutineScope {
            val head = ControllerQueueSegment(listOf(upcoming.items.first()), upcoming.references?.take(1))
            val rest = ControllerQueueSegment(upcoming.items.drop(1), upcoming.references?.drop(1))
            val retainOrder = { fill.waitsAfterOutage = true }
            val first = async(start = CoroutineStart.UNDISPATCHED) {
                lookupDeferredControllerItems(head, ::ownsFill, fill.deadline, wait = ControllerCacheWait.ANY_READY,
                    onOfflineWait = retainOrder)
                    .batch.items.map { it.value }
            }
            val remaining = lookupControllerTail(rest, ::ownsFill, fill.deadline, onOfflineWait = retainOrder)
            if (!attachControllerSuccessors(fill, first.await(), rest)) {
                remaining?.cancel()
                return@coroutineScope false
            }
            restoreControllerTail(fill, rest, remaining)
        }
    }

    private suspend fun restoreControllerTail(
        fill: ControllerQueueFill, tail: ControllerQueueSegment, pending: Deferred<ControllerQueueLookup>?,
    ): Boolean {
        var remaining = tail
        var prepared = pending?.await()?.reusableControllerLookup(fill.deadline)
        fun ownsFill() = ownsControllerFill(fill)
        while (ownsFill()) {
            val lookup = prepared ?: lookupDeferredControllerItems(
                remaining, ::ownsFill, fill.deadline, wait = ControllerCacheWait.READY_PREFIX,
                onOfflineWait = { fill.waitsAfterOutage = true },
            )
            prepared = null
            val batch = lookup.batch
            val firstMissing = if (lookup.online || SystemClock.elapsedRealtime() >= fill.deadline) null
                else unresolvedControllerItems(remaining.items, batch).firstOrNull()?.index
            if (firstMissing == null) return attachControllerSuccessors(fill, batch.items.map { it.value }, null)
            if (firstMissing == 0) continue
            val ready = batch.items.takeWhile { it.index < firstMissing }.map { it.value }
            remaining = ControllerQueueSegment(remaining.items.drop(firstMissing), remaining.references?.drop(firstMissing))
            if (!attachControllerSuccessors(fill, ready, remaining)) return false
        }
        return false
    }

    private fun attachControllerSuccessors(
        fill: ControllerQueueFill, ready: List<MediaItem>, remaining: ControllerQueueSegment?,
    ): Boolean {
        if (!controllerFillStillInstalled(fill)) return false
        fill.upcoming = remaining
        if (ready.isNotEmpty()) {
            val insertion = fill.upcomingInsertionIndex
            fill.installed = fill.installed.toMutableList().apply { addAll(insertion, ready) }
            fill.upcomingInsertionIndex += ready.size
            insertControllerItems(insertion, ready)
        }
        persistPlaybackState(hasActivePlaybackIntent())
        return true
    }

    private fun insertControllerItems(index: Int, items: List<MediaItem>, firstPendingAppendAfterInsertion: Int = 0) {
        if (items.isEmpty()) return
        if (firstPendingAppendAfterInsertion < pendingControllerAppends.size) {
            val slots = controllerAppendSlots()
            for (pending in pendingControllerAppends.subList(firstPendingAppendAfterInsertion, pendingControllerAppends.size)) {
                if (controllerAppendIndex(pending, slots) == index) pending.previous = items.last()
            }
        }
        if (player.playbackState != Player.STATE_ENDED) {
            player.addMediaItems(index, items)
            return
        }
        // Adding items directly can report loading and ENDED together to Media3's session wrapper.
        val current = player.currentMediaItemIndex
        val advance = index > current && player.playWhenReady
        val cursor = when {
            advance -> current + 1
            index <= current -> current + items.size
            else -> current
        }
        val timeline = MutableList(player.mediaItemCount, player::getMediaItemAt)
        timeline.addAll(index, items)
        player.setMediaItems(timeline, cursor, if (advance) 0L else player.currentPosition)
        player.prepare()
    }

    private fun cancelControllerFill() {
        val fill = pendingControllerFill ?: return
        pendingControllerFill = null
        fill.job?.cancel()
        fill.upcomingLookup?.cancel()
        fill.successorsDone.complete(Unit)
    }

    private fun cancelPlaybackTransition(keepServiceResumeIntent: Boolean = false) {
        controllerTrialSkip = null
        pausedControllerSourceFailure = null
        pendingServiceRestart = null
        PlaybackStateManager.saveManualServiceResumeIntent(this, false)
        val pending = playbackTransitionJob
        playbackTransitionJob = null
        if (pending?.isActive == true) {
            pending.cancel()
            if (!keepServiceResumeIntent) PlaybackStateManager.saveServiceResumeIntent(this, false)
        }
    }

    private fun persistServiceResumeIntent() {
        // The saved queue owns the checkpoint while skipping an unavailable preview.
        if (controllerTrialSkip != null && !hasPlayableItem()) return
        val restart = pendingServiceRestart
        if (restart?.saved?.resumeNetworkDeadlineMs != null &&
            ownsServiceRestart(restart.revision) && !hasPlayableItem()
        ) return
        val remaining = remainingSourceRecoveryMs()
        if (remaining > 0L) {
            persistPlaybackState(playing = false, resumeNetworkDeadlineMs = System.currentTimeMillis() + remaining)
            return
        }
        val track = playingTrackKey()
        val active = canPersistServiceResume && track != null && track.id == mediaSongId && hasActivePlaybackIntent()
        if (controllerAdvanceSaved || canPersistServiceResume && waitingForControllerSuccessor()) persistPlaybackState(active)
        else PlaybackStateManager.saveServiceResumeIntent(this, active)
    }

    internal fun deferServiceResumeForAppSelection() {
        awaitingAppSelection = true
    }

    internal fun waitForPlaybackSelection(
        revision: Int, room: Long? = null, startPlaying: Boolean = true, serviceRecoveryDeadlineMs: Long? = null,
    ) {
        if (!playRequestGeneration.isCurrent(revision) ||
            room != null && !TogetherSession.isCurrentFollow(room)
        ) return
        val restart = pendingServiceRestart?.takeIf {
            startPlaying && serviceRecoveryDeadlineMs != null &&
                it.saved.resumeNetworkDeadlineMs == serviceRecoveryDeadlineMs
        }
        cancelPlaybackTransition(keepServiceResumeIntent = restart != null)
        cancelControllerFill()
        playlistOwner = PlaylistOwner.APP
        resetPlaybackRecovery()
        clearPendingNext()
        pendingSelection = if (startPlaying) PendingSelection(revision, room) else null
        if (restart != null && serviceRecoveryDeadlineMs != null) {
            val handoff = restart.copy(revision = revision)
            pendingServiceRestart = handoff
            playbackTransitionJob = scope.launch {
                delay((serviceRecoveryDeadlineMs - System.currentTimeMillis()).coerceAtLeast(0L))
                expirePhoneServiceRestart(handoff)
            }
        }
        player.stop()
        player.clearMediaItems()
        publishPauseAvailability()
    }

    private fun activePhoneServiceRestart(): ServiceRestart? =
        pendingServiceRestart?.takeIf {
            it.saved.resumeNetworkDeadlineMs != null && pendingSelection?.revision == it.revision &&
                ownsServiceRestart(it.revision)
        }

    private fun expirePhoneServiceRestart(restart: ServiceRestart) {
        if (activePhoneServiceRestart() !== restart) return
        pendingSelection = null
        cancelPlaybackTransition()
        PlaybackStateManager.saveServiceResumeIntent(this, false)
        onPlaybackInterrupted?.invoke()
        stopSelfResult(restart.startId)
    }

    internal fun stagePausedSelection(track: TrackKey, title: String, artist: String, artwork: String) {
        cancelPlaybackTransition()
        cancelControllerFill()
        playlistOwner = PlaylistOwner.APP
        resetPlaybackRecovery()
        PlaybackStateManager.saveServiceResumeIntent(this, false)
        pendingSelection = null
        player.pause()
        player.stop()
        player.clearMediaItems()
        if (artwork.isNotBlank() && currentArtworkUrl != artwork) clearCurrentArtwork()
        updateTrackMetadata(track, title, artist, artwork)
        LiveUpdateNotifier.cancel(this, LiveUpdateKind.PLAYBACK)
        if (isServiceStarted) updateNotify() else pushWidgetUpdate()
    }

    /** Media3 prepares the following item when the current stream is not loading. */
    internal fun setGaplessPreloadEnabled(enabled: Boolean) {
        val config = if (enabled) queuePreload else ExoPlayer.PreloadConfiguration.DEFAULT
        if (player.preloadConfiguration != config) player.preloadConfiguration = config
    }

    private object PreviewPreload

    internal fun hasPreload(track: TrackKey, url: String): Boolean = PreloadSlot.transitionMatches(
        pendingNextSource, pendingNextSongId, pendingNextUrl, track.source, track.id, url,
    )

    internal fun enqueuePreload(intent: Intent) {
        if (controllerOwnsQueue || activeOfflineBrowseSelection() != null) return
        if (!TogetherSession.memberPlayback.value.allowsPreload(intent.playbackRoom())) return
        val owner = com.takahashirinta.ncrust.source.TrackKey.fromMediaId(intent.getStringExtra("preloadOwner"))
        if (!admitPreload(preloadGeneration.accepts(intent.getLongExtra("preloadRevision", -1L)), owner, playingTrackKey())) return
        val nextUrl = intent.getStringExtra("url") ?: return
        val content = PlaybackCommands.fileContent(intent) ?: OfflineUrlStore.contentForUrl(this, nextUrl)?.takeIf { it.known }
        val preview = content?.let { it.kind == OfflineContent.TRIAL } ?: intent.getBooleanExtra("preloadPreview", false)
        if (preview && !TrialPlaybackSetting.read(settings)) return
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
                return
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
        pendingNextArtwork?.takeIf { it.isNotBlank() }?.let(::prepareNextArtwork)
            ?: discardPreparedArtwork()
        player.addMediaItem(buildPreloadMediaItem(nextUrl, nextSongId, preview, content))
        Log.d(
            "PlaybackService",
            "Queued next: $pendingNextTitle songId=$nextSongId count=" + player.mediaItemCount
        )
    }

    /** The running foreground service can accept the next track on the player thread. */
    internal fun submitResolvedPlayback(intent: Intent): Boolean {
        if (!isServiceStarted) return false
        val url = intent.getStringExtra("url") ?: return false
        applyResolvedPlayback(intent, url)
        return true
    }

    private fun applyResolvedPlayback(intent: Intent, url: String): Boolean {
        val room = intent.playbackRoom()
        if ((room != null && !TogetherSession.isCurrentFollow(room)) || (intent.hasExtra("playRevision") &&
                !playRequestGeneration.isCurrent(intent.getIntExtra("playRevision", -1)))
        ) return false
        val restart = activePhoneServiceRestart()
        val deadline = restart?.saved?.resumeNetworkDeadlineMs
        if (restart != null && deadline != null && deadline <= System.currentTimeMillis()) {
            expirePhoneServiceRestart(restart)
            return false
        }
        val songId = intent.getLongExtra("songId", -1L)
        val identity = playbackRequestIdentity(
            null, true, songId,
            intent.getStringExtra("sourceKey"),
            intent.getStringExtra("sourceId"),
            intent.getStringExtra("mediaId"),
        ) ?: return false
        cancelPlaybackTransition()
        val continuesSelection = room == null && recoveryTrack() == identity
        val controllerPlaylist = if (continuesSelection) controllerPlaylist() else null
        if (!continuesSelection) {
            cancelControllerFill()
            playlistOwner = PlaylistOwner.APP
        }
        pendingSelection = null
        // 已取得新的链接，取消服务侧正在进行的取链。同曲自动重试沿用原窗口和退避。
        playbackRecoveryJob?.cancel()
        updateTrackMetadata(identity, intent.getStringExtra("title"), intent.getStringExtra("artist"),
            intent.getStringExtra("artwork"))

        canRestoreCurrentItem = room == null
        awaitingAppSelection = false
        val startPlaying = intent.getBooleanExtra("startPlaying", true)
        val requestedPosition = intent.getLongExtra("startPositionMs", 0L)
        val content = PlaybackCommands.fileContent(intent) ?: OfflineUrlStore.contentForUrl(this, url)
        val position = if (controllerPlaylist != null) {
            val previous = controllerPlaylist.items[controllerPlaylist.index].localConfiguration?.offlineContent(this)
            positionForReplacementFile(songId, previous, content) { requestedPosition }
        } else requestedPosition
        if (!startPlaying) resetPlaybackRecovery()
        persistPlaybackState(startPlaying, position.coerceAtLeast(0L), content?.variant.orEmpty())
        if (startPlaying) ensurePlaybackForeground()
        playUrl(url, position, startPlaying, controllerPlaylist, content)
        persistServiceResumeIntent()
        if (!isServiceStarted) updateNotify()
        return true
    }

    private fun updateTrackMetadata(track: TrackKey, title: String?, artist: String?, artwork: String?) {
        if (track.id != mediaSongId || track.source.key != mediaSourceKey) resetPlaybackRecovery()
        title?.let { mediaTitle = it }
        artist?.let { mediaArtist = it }
        mediaSongId = track.id
        mediaSourceKey = track.source.key
        mediaSourceId = track.sourceId
        mediaMediaId = track.mediaId
        if (artwork.isNullOrBlank()) clearCurrentArtwork()
        else {
            currentArtworkUrl = artwork
            loadArtwork(artwork, takePreparedArtwork(artwork))
        }
    }

    private fun persistPlaybackState(
        playing: Boolean, startPosition: Long? = null, startFileVariant: String? = null, resumeNetworkDeadlineMs: Long? = null,
        controllerQueue: PlaybackStateManager.ControllerResumeQueue? = controllerQueueForResume(),
    ) {
        val songId = mediaSongId?.takeIf { it > 0L } ?: return
        val track = TrackKey.of(mediaSourceKey, songId)
        val current = player.currentMediaItem != null && playingTrackKey() == track
        val failed = failedPlayback?.takeIf { it.track == track }
        val position = startPosition ?: if (current) {
            player.currentPosition.coerceAtLeast(0L)
        } else failed?.positionMs
        val variant = if (current) currentOfflineContent()?.variant else failed?.content?.variant
        controllerAdvanceSaved = controllerQueue?.advanceAfterCurrent == true
        PlaybackStateManager.saveState(
            this, songId, mediaTitle, mediaArtist, currentArtworkUrl.orEmpty(), playing,
            sourceKey = mediaSourceKey,
            sourceId = mediaSourceId,
            mediaId = mediaMediaId,
            resumeService = canPersistServiceResume && (playing || controllerAdvanceSaved || resumeNetworkDeadlineMs != null),
            controllerQueue = controllerQueue,
            resumePositionMs = position,
            resumeFileVariant = if (position != null) startFileVariant ?: variant.orEmpty() else null,
            resumeNetworkDeadlineMs = resumeNetworkDeadlineMs,
        )
    }

    private fun controllerQueueForResume(
        playlist: ControllerPlaylist? = controllerPlaylist(),
        advanceAfterCurrent: Boolean = waitingForControllerSuccessor(),
    ): PlaybackStateManager.ControllerResumeQueue? {
        if (playlist == null) return null
        val referenced = playlist.items.mapIndexedNotNull { index, item ->
            controllerSong(item)?.let { IndexedValue(index, it) }
        }
        val index = referenced.indexOfFirst { it.index == playlist.index }
        if (index < 0) return null
        val fill = playlist.pendingFill
        val history = fill?.earlier?.savedTracks().orEmpty()
        val upcoming = fill?.upcoming?.savedTracks().orEmpty()
        val upcomingIndex = fill?.upcomingInsertionIndex ?: playlist.items.size
        val appends = savedControllerAppends(playlist.items)
        val additions = (upcoming.map { IndexedValue(upcomingIndex, it) } + appends).sortedBy { it.index }
        val songs = ArrayList<SongItem>(history.size + referenced.size + additions.size)
        songs.addAll(history)
        var nextAddition = 0
        for (item in referenced) {
            while (nextAddition < additions.size && additions[nextAddition].index <= item.index) {
                songs.add(additions[nextAddition++].value)
            }
            songs.add(item.value)
        }
        while (nextAddition < additions.size) songs.add(additions[nextAddition++].value)
        val current = history.size + index + additions.count { it.index <= playlist.index }
        return PlaybackStateManager.ControllerResumeQueue(
            songs, current,
            playlist.items[playlist.index].localConfiguration?.offlineContent(this),
            advanceAfterCurrent = advanceAfterCurrent && (fill != null || appends.any { it.index > playlist.index }),
        )
    }

    private fun ControllerQueueSegment.savedTracks(): List<SongItem> = references ?: items.mapNotNull(::controllerSong)

    private fun controllerSong(item: MediaItem): SongItem? {
        val details = item.browseDetails
        val track = details?.track ?: TrackKey.fromMediaId(item.mediaId) ?: return null
        val metadata = details?.catalogMetadata ?: item.mediaMetadata
        return songRefOf(track.source, track.id, track.sourceId, track.mediaId).copy(
            name = metadata.title?.toString().orEmpty(),
            artists = metadata.artist?.toString()?.let { listOf(ArtistItem(name = it)) },
            album = AlbumItem(id = null, name = metadata.albumTitle?.toString(), picUrl = metadata.artworkUri?.toString()),
            duration = metadata.durationMs,
        )
    }

    override fun onGetSession(controllerInfo: androidx.media3.session.MediaSession.ControllerInfo): MediaLibrarySession? {
        return mediaSession
    }

    /**
     * 车机浏览树：根 → 每日推荐 / 私人 FM / 我的收藏；文件夹 → 歌曲列表。
     * 车机点播时把 song:<id> 解析成可播放 URL。
     */
    private fun libraryCallback() = object : MediaLibrarySession.Callback {
        override fun onMediaButtonEvent(
            session: M3MediaSession,
            controllerInfo: M3MediaSession.ControllerInfo,
            intent: Intent,
        ): Boolean {
            // Media3 treats an empty timeline as Play, even while a link is pending.
            // Leave the normal player, explicit Play/Pause and navigation to Media3.
            if (hasPlayableItem() || !offersPause()) return false
            val key = IntentCompat.getParcelableExtra(intent, Intent.EXTRA_KEY_EVENT, KeyEvent::class.java)
                ?: return false
            if (key.keyCode != KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE && key.keyCode != KeyEvent.KEYCODE_HEADSETHOOK) {
                return false
            }
            if (key.action == KeyEvent.ACTION_DOWN && key.repeatCount == 0) pauseByUser()
            return true
        }

        override fun onPlaybackResumption(
            mediaSession: M3MediaSession,
            controller: M3MediaSession.ControllerInfo,
            isForPlayback: Boolean,
        ): ListenableFuture<M3MediaSession.MediaItemsWithStartPosition> {
            if (isForPlayback) {
                // QueueSessionPlayer consumes this marker without placing it on the timeline.
                // Its Play handler restores the owned queue, account and checkpoint exactly once.
                return Futures.immediateFuture(M3MediaSession.MediaItemsWithStartPosition(
                    QueueSessionPlayer.deferredSelection, C.INDEX_UNSET, C.TIME_UNSET,
                ))
            }
            // System UI also queries recent media without asking to start playback.
            val saved = PlaybackStateManager.getState(this@PlaybackService)?.takeIf { it.songId > 0 }
                ?: return Futures.immediateFailedFuture(IllegalStateException("No recent media"))
            val track = TrackKey.of(PlaybackStateManager.getSourceKey(this@PlaybackService), saved.songId)
            val item = MediaItem.Builder()
                .setMediaId(SourceIds.mediaId(track.source, track.id) ?: "song:${track.id}")
                .setMediaMetadata(MediaMetadata.Builder().setTitle(saved.songName).setArtist(saved.songArtist)
                    .setIsPlayable(true).setIsBrowsable(false).build())
                .build()
            return Futures.immediateFuture(M3MediaSession.MediaItemsWithStartPosition(listOf(item), 0, C.TIME_UNSET))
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
                val children = runCatching {
                    withContext(Dispatchers.IO) { ImmutableList.copyOf(loadChildren(parentId, page, pageSize)) }
                }.getOrElse { ImmutableList.of() }
                future.set(LibraryResult.ofItemList(children, params))
            }
            return future
        }

        override fun onAddMediaItems(
            mediaSession: M3MediaSession,
            controller: M3MediaSession.ControllerInfo,
            mediaItems: MutableList<MediaItem>
        ): ListenableFuture<MutableList<MediaItem>> {
            val deadline = SystemClock.elapsedRealtime() + BROWSE_LOOKUP_BUDGET_MS
            val selection = browseSelectionRevision.value
            val playback = playRequestGeneration.current
            val segment = ControllerQueueSegment(mediaItems)
            return resolveBrowseRequest(selection, playback, lookup = { owns ->
                lookupControllerAppend(segment, owns, deadline)
                    ?: ControllerQueueLookup(BrowseBatch(emptyList(), emptySet()), online = true)
            }) { resolved ->
                val ready = resolved.batch.items.map { it.value }
                val pendingSelection = activeOfflineBrowseSelection()?.takeIf { it.controller == controller }
                if (pendingSelection == null && ready.isNotEmpty()) extendControllerOwnership()
                val remaining = if (resolved.online) emptyList() else unresolvedControllerItems(mediaItems, resolved.batch)
                val originalSuccessorsPending = pendingControllerFill?.let { fill ->
                    fill.upcoming != null && (!resolved.online || fill.waitsAfterOutage)
                } == true
                if (remaining.isNotEmpty() || ready.isNotEmpty() && (originalSuccessorsPending || pendingSelection != null)) {
                    val edit = ControllerAppendEdit(mediaItems, resolved.batch.items, remaining, deadline, resolvedOffline = !resolved.online)
                    val addition = QueueSessionPlayer.DeferredAddition(ready, ::extendControllerOwnership) { index ->
                        if (pendingSelection != null && activeOfflineBrowseSelection() === pendingSelection) {
                            pendingSelection.appends += SelectionAppend(index.takeIf { it < player.mediaItemCount }, edit)
                        } else waitForControllerAppend(index, edit, selection, playback)
                    }
                    return@resolveBrowseRequest mutableListOf(addition.asMediaItem())
                }
                if (mediaItems.isNotEmpty() && ready.isEmpty()) return@resolveBrowseRequest null
                ready.toMutableList()
            }
        }

        override fun onSetMediaItems(
            mediaSession: M3MediaSession,
            controller: M3MediaSession.ControllerInfo,
            mediaItems: MutableList<MediaItem>,
            startIndex: Int,
            startPositionMs: Long,
        ): ListenableFuture<M3MediaSession.MediaItemsWithStartPosition> {
            val recoveringDetachedItem = !hasPlayableItem() && (
                failedPlayback != null || pendingServiceRestart != null ||
                    pausedControllerSourceFailure != null || controllerTrialSkip != null
                )
            val supersedesPlaybackIntent = mediaItems.isNotEmpty() && (awaitingAppSelection || recoveringDetachedItem)
            cancelPlaybackTransition()
            cancelControllerFill()
            val selection = browseSelectionRevision.updateAndGet { it + 1 }
            if (supersedesPlaybackIntent) {
                pendingSelection = null
                resetPlaybackRecovery()
                PlaybackStateManager.revokeServiceResumeIntents(this@PlaybackService)
                claimBrowsePlaybackIntent()
            }
            val deadline = SystemClock.elapsedRealtime() + BROWSE_LOOKUP_BUDGET_MS
            val playback = playRequestGeneration.current
            val owner = when (mediaItems.size) {
                0 -> PlaylistOwner.APP
                1 -> PlaylistOwner.CONTROLLER_SELECTION
                else -> PlaylistOwner.CONTROLLER_QUEUE
            }
            suspend fun lookup(owns: () -> Boolean, wait: Boolean): ControllerBrowseSelection {
                val waitsForSource = if (wait) ControllerBrowseSelection::waitsForSource else null
                return lookupOnDefaultRoute(deadline, owns, waitsForSource) { route ->
                    resolveBrowseSelection(mediaItems, startIndex, startPositionMs, deadline, owns, route.online)
                } ?: ControllerBrowseSelection(emptyList(), startIndex, startPositionMs)
            }
            return resolveBrowseRequest(selection, playback, selectionController = controller, lookup = { lookup(it, wait = false) }) { resolved ->
                if (resolved.waitsForSource) {
                    waitForOfflineBrowseSelection(selection, owner, controller, claimIntent = !supersedesPlaybackIntent) {
                        lookup(it, wait = true)
                    }
                    return@resolveBrowseRequest M3MediaSession.MediaItemsWithStartPosition(
                        QueueSessionPlayer.deferredSelection, C.INDEX_UNSET, C.TIME_UNSET,
                    )
                }
                if (mediaItems.isNotEmpty() && resolved.items.isEmpty()) return@resolveBrowseRequest null
                acceptBrowseSelection(owner, claimIntent = !supersedesPlaybackIntent)
                pendingControllerFill = resolved.fill
                M3MediaSession.MediaItemsWithStartPosition(resolved.items, resolved.index, resolved.positionMs)
            }
        }

        override fun onPlayerInteractionFinished(
            session: M3MediaSession,
            controller: M3MediaSession.ControllerInfo,
            playerCommands: Player.Commands,
        ) {
            if (!playerCommands.contains(Player.COMMAND_CHANGE_MEDIA_ITEMS)) return
            discardDetachedControllerAppends()
            if (controllerOwnsQueue && player.currentMediaItem != null) {
                reconcileControllerQueueFill()
                persistPlaybackState(player.playWhenReady)
            }
        }
    }

    private suspend fun lookupControllerAppend(
        segment: ControllerQueueSegment, ownsRequest: () -> Boolean, deadline: Long, waitForProgress: Boolean = false,
    ): ControllerQueueLookup? {
        val waitsForSource: ((ControllerQueueLookup) -> Boolean)? = if (waitForProgress) {
            { it.batch.items.isEmpty() && it.batch.blockedPreviews.isEmpty() }
        } else null
        return lookupOnDefaultRoute(deadline, ownsRequest, waitsForSource) { route ->
            ControllerQueueLookup(lookupControllerQueue(segment, ownsRequest, deadline, parallel = waitForProgress), route.online)
        }
    }

    private fun isUnconfiguredControllerTrack(item: MediaItem): Boolean =
        item.localConfiguration == null && SourceIds.parseMediaId(item.mediaId) != null

    private fun unresolvedControllerItems(mediaItems: List<MediaItem>, batch: BrowseBatch): List<IndexedValue<MediaItem>> {
        if (mediaItems.size == batch.items.size) return emptyList()
        val resolved = batch.items.mapTo(batch.blockedPreviews.toMutableSet()) { it.index }
        return mediaItems.mapIndexedNotNull { index, item ->
            IndexedValue(index, item).takeIf { index !in resolved && isUnconfiguredControllerTrack(item) }
        }
    }

    private fun extendControllerOwnership() {
        if (playlistOwner == PlaylistOwner.CONTROLLER_SELECTION && player.currentMediaItem != null) {
            discardPreload()
            playlistOwner = PlaylistOwner.CONTROLLER_QUEUE
        }
    }

    private fun controllerAppendAnchor(item: MediaItem): Any {
        val details = item.browseDetails ?: return item
        return details.appendAnchor ?: details
    }

    private fun controllerTimeline(): List<MediaItem> = List(player.mediaItemCount, player::getMediaItemAt)

    private fun controllerAppendSlots(items: List<MediaItem> = controllerTimeline()): Map<Any, Int> =
        IdentityHashMap<Any, Int>(items.size).apply {
            items.forEachIndexed { index, item -> putIfAbsent(controllerAppendAnchor(item), index) }
        }

    private fun controllerAppendIndex(append: PendingControllerAppend, slots: Map<Any, Int>): Int? {
        fun indexOf(item: MediaItem): Int? = slots[controllerAppendAnchor(item)]
        append.previous?.let(::indexOf)?.let { return it + 1 }
        val original = append.timeline
        if (original.isEmpty()) return 0
        if (slots.isEmpty()) return null
        // If an adjacent item was removed, stay beside the nearest surviving original item.
        for (distance in 0 until maxOf(append.index, original.size - append.index)) {
            original.getOrNull(append.index - distance - 1)?.let(::indexOf)?.let { return it + 1 }
            original.getOrNull(append.index + distance)?.let(::indexOf)?.let { return it }
        }
        return null
    }

    private fun discardDetachedControllerAppends() {
        if (pendingControllerAppends.isEmpty()) return
        val slots = controllerAppendSlots()
        val detached = pendingControllerAppends.filter { controllerAppendIndex(it, slots) == null }
        pendingControllerAppends.removeAll(detached.toSet())
        for (request in detached.map { it.request }.toSet()) {
            if (pendingControllerAppends.none { it.request === request }) request.lookup?.cancel()
        }
    }

    private fun savedControllerAppends(timeline: List<MediaItem>): List<IndexedValue<SongItem>> {
        val ready = pendingControllerAppends.filter { it.ready != null && ownsBrowseRequest(it.request.selection, it.request.playback) }
        if (ready.isEmpty()) return emptyList()
        val slots = controllerAppendSlots(timeline)
        return ready.mapNotNull { append ->
            val index = controllerAppendIndex(append, slots) ?: return@mapNotNull null
            controllerSong(append.item)?.let { IndexedValue(index, it) }
        }
    }

    private fun waitForControllerAppend(
        index: Int, edit: ControllerAppendEdit, selection: Long, playback: Int,
    ) {
        if (!ownsBrowseRequest(selection, playback)) return
        val (requested, ready, remaining, deadline) = edit
        extendControllerOwnership()
        val insertion = index.coerceAtMost(player.mediaItemCount)
        // An appended track must wait behind an earlier offline successor at the same gap.
        val previousFill = controllerFillBefore(insertion)
        val immediate = if (previousFill == null) ready else emptyList()
        val deferred = if (previousFill == null) remaining else (remaining + ready).sortedBy { it.index }
        installControllerAppends(insertion, immediate.map { it.value }, pendingControllerAppends.size)
        if (deferred.isEmpty()) return
        val timeline = controllerTimeline()
        val request = ControllerAppendRequest(selection, playback)
        val readyByIndex = if (previousFill == null) emptyMap() else ready.associateBy { it.index }
        var readyBefore = 0
        val appends = deferred.map { pending ->
            while (readyBefore < immediate.size && immediate[readyBefore].index < pending.index) readyBefore++
            PendingControllerAppend(requested[pending.index], readyByIndex[pending.index]?.value,
                timeline, insertion + readyBefore, request)
        }
        pendingControllerAppends += appends
        if (readyByIndex.isNotEmpty()) persistPlaybackState(hasActivePlaybackIntent())
        // Release the controller's command queue while the service waits for these links.
        request.lookup = scope.launch {
            fun owns() = ownsBrowseRequest(selection, playback)
            try {
                resolveForBrowseRequest(selection, playback) {
                    if (previousFill != null) {
                        awaitEarlierControllerFill(previousFill, appends.first(), deadline)
                        val previews = TrialPlaybackSetting.read(settings)
                        val needsCache = edit.resolvedOffline || !NetworkAvailability.isOnline(this@PlaybackService)
                        val available = appends.mapIndexedNotNull { index, append ->
                            val link = append.ready ?: return@mapIndexedNotNull null
                            if (link.canInstallDeferredAppend(append.item, previews, needsCache)) {
                                IndexedValue(index, link)
                            } else null
                        }
                        attachResolvedControllerAppends(appends, available, ::owns)
                    }
                    var waiting = appends
                    while (waiting.isNotEmpty() && owns()) {
                        waiting = waiting.filter(pendingControllerAppends::contains)
                        if (waiting.isEmpty()) break
                        val segment = ControllerQueueSegment(waiting.map { it.item })
                        val resolved = lookupControllerAppend(segment, ::owns, deadline, waitForProgress = true) ?: break
                        if (!owns()) break
                        val batch = resolved.batch
                        pendingControllerAppends.removeAll(batch.blockedPreviews.map { waiting[it] }.toSet())
                        attachResolvedControllerAppends(waiting, batch.items, ::owns)
                        if (resolved.online) break
                        val handled = batch.items.mapTo(batch.blockedPreviews.toMutableSet()) { it.index }
                        waiting = waiting.filterIndexed { index, _ -> index !in handled }
                    }
                }
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (failure: Exception) {
                Log.w("PlaybackService", "Unable to apply the deferred controller append", failure)
            } finally {
                val removed = pendingControllerAppends.removeAll(appends.toSet())
                if (removed && readyByIndex.isNotEmpty() && instance === this@PlaybackService && owns()) {
                    persistPlaybackState(hasActivePlaybackIntent())
                }
            }
        }
    }

    private fun controllerFillBefore(index: Int): Job? =
        pendingControllerFill?.takeIf { it.upcoming != null && index >= it.upcomingInsertionIndex }?.successorsDone

    private suspend fun awaitEarlierControllerFill(firstFill: Job, append: PendingControllerAppend, deadline: Long) {
        withTimeoutOrNull(deadline - SystemClock.elapsedRealtime()) {
            var fill = firstFill
            while (true) {
                fill.join()
                // Replacing the current link can rebuild the earlier queue fill at the same position.
                val index = controllerAppendIndex(append, controllerAppendSlots()) ?: break
                val nextFill = controllerFillBefore(index) ?: break
                if (nextFill === fill) break
                fill = nextFill
            }
        }
    }

    private fun attachResolvedControllerAppends(
        appends: List<PendingControllerAppend>, ready: List<IndexedValue<MediaItem>>, ownsRequest: () -> Boolean,
    ) {
        var nextResult = 0
        while (nextResult < ready.size && ownsRequest()) {
            val result = ready[nextResult++]
            val append = appends[result.index]
            val slots = controllerAppendSlots()
            val position = controllerAppendIndex(append, slots)
            val order = pendingControllerAppends.indexOf(append)
            if (position == null || order < 0) {
                pendingControllerAppends.remove(append)
                continue
            }
            val items = mutableListOf(result.value)
            while (nextResult < ready.size) {
                val next = ready[nextResult]
                val later = appends[next.index]
                if (pendingControllerAppends.getOrNull(order + items.size) !== later ||
                    controllerAppendIndex(later, slots) != position
                ) break
                items += next.value
                nextResult++
            }
            pendingControllerAppends.subList(order, order + items.size).clear()
            installControllerAppends(position, items, order)
        }
    }

    private fun installControllerAppends(index: Int, items: List<MediaItem>, firstPendingAppendAfterInsertion: Int) {
        if (items.isEmpty()) return
        pendingControllerFill?.takeIf(::controllerFillStillInstalled)?.let { fill ->
            fill.installed = fill.installed.toMutableList().apply { addAll(index, items) }
            if (index < fill.upcomingInsertionIndex) fill.upcomingInsertionIndex += items.size
        }
        insertControllerItems(index, items, firstPendingAppendAfterInsertion)
        persistPlaybackState(hasActivePlaybackIntent())
    }

    private fun activeOfflineBrowseSelection(): OfflineBrowseSelection? = pendingOfflineBrowseSelection?.takeIf {
        ownsBrowseRequest(it.selection, it.playback)
    }

    private fun prepareOfflineBrowseSelection(): Boolean {
        val pending = activeOfflineBrowseSelection() ?: return false
        pending.prepare = true
        return true
    }

    private fun cancelOfflineBrowseSelection() {
        if (activeOfflineBrowseSelection() == null) return
        pendingOfflineBrowseSelection = null
        browseSelectionRevision.updateAndGet { it + 1 }
    }

    private fun waitForOfflineBrowseSelection(
        selection: Long, owner: PlaylistOwner, controller: M3MediaSession.ControllerInfo, claimIntent: Boolean,
        lookup: suspend (() -> Boolean) -> ControllerBrowseSelection,
    ) {
        if (claimIntent) claimBrowsePlaybackIntent()
        val playback = playRequestGeneration.current
        val pending = OfflineBrowseSelection(selection, playback, controller, player.playWhenReady)
        pendingOfflineBrowseSelection = pending
        awaitingAppSelection = false
        resetPlaybackRecovery()
        PlaybackStateManager.revokeServiceResumeIntents(this)
        if (playlistOwner == PlaylistOwner.APP) discardPreload()
        fun owns() = pendingOfflineBrowseSelection === pending && ownsBrowseRequest(selection, playback)
        // Wait outside the Media3 command queue so the selecting controller can pause or replace this request.
        scope.launch {
            try {
                val resolved = resolveForBrowseRequest(selection, playback) { lookup(::owns) } ?: return@launch
                if (!owns() || resolved.items.isEmpty()) return@launch
                pendingOfflineBrowseSelection = null
                acceptBrowseSelection(owner, claimIntent = false)
                pendingControllerFill = resolved.fill
                if (resolved.index == C.INDEX_UNSET) player.setMediaItems(resolved.items, true)
                else player.setMediaItems(resolved.items, resolved.index, resolved.positionMs)
                player.playWhenReady = pending.playWhenReady
                if (pending.prepare || pending.playWhenReady) player.prepare()
                for (append in pending.appends) {
                    val index = (append.index ?: player.mediaItemCount).coerceAtMost(player.mediaItemCount)
                    waitForControllerAppend(index, append.edit.recheckPreparedAppends(), selection, playback)
                }
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (failure: Exception) {
                Log.w("PlaybackService", "Unable to apply the deferred controller selection", failure)
            } finally {
                if (pendingOfflineBrowseSelection === pending) pendingOfflineBrowseSelection = null
            }
        }
    }

    private fun ControllerAppendEdit.recheckPreparedAppends(): ControllerAppendEdit {
        val previews = TrialPlaybackSetting.read(settings)
        val needsCache = resolvedOffline || !NetworkAvailability.isOnline(this@PlaybackService)
        val playable = ready.filter { it.value.canInstallDeferredAppend(requested[it.index], previews, needsCache) }
        if (playable.size == ready.size) return this
        val lost = ready.filterNot(playable::contains).map { IndexedValue(it.index, requested[it.index]) }
        return copy(ready = playable, remaining = (remaining + lost).sortedBy { it.index })
    }

    private fun MediaItem.canInstallDeferredAppend(original: MediaItem, previews: Boolean, needsCache: Boolean): Boolean {
        val link = localConfiguration ?: return false
        if (!link.canReuseBrowseLink(this@PlaybackService, previews)) return false
        if (!needsCache || original.localConfiguration != null) return true
        val uri = link.uri
        if (uri.scheme != "http" && uri.scheme != "https") return true
        return OfflineAudioCache.coversStart(this@PlaybackService, OfflineAudioCache.cacheKeyFor(uri.toString(), uri.host))
    }

    private fun acceptBrowseSelection(owner: PlaylistOwner, claimIntent: Boolean = true) {
        cancelControllerFill()
        playlistOwner = owner
        resetPlaybackRecovery()
        pendingSelection = null
        clearPendingNext()
        if (claimIntent) claimBrowsePlaybackIntent()
        awaitingAppSelection = false
    }

    private fun claimBrowsePlaybackIntent() {
        val revision = playRequestGeneration.current
        onBrowsePlaybackIntentClaimed?.invoke()
        if (playRequestGeneration.isCurrent(revision)) playRequestGeneration.next()
    }

    private data class ControllerBrowseSelection(
        val items: List<MediaItem>, val index: Int, val positionMs: Long, val fill: ControllerQueueFill? = null,
        val waitsForSource: Boolean = false,
    )

    private suspend fun resolveBrowseSelection(
        mediaItems: List<MediaItem>, startIndex: Int, startPositionMs: Long, deadline: Long, ownsRequest: () -> Boolean,
        online: Boolean,
    ): ControllerBrowseSelection {
        val requested = startIndex.coerceAtLeast(0)
        if (requested !in mediaItems.indices) return ControllerBrowseSelection(emptyList(), startIndex, startPositionMs)
        val requestedItem = mediaItems[requested]
        if (requestedItem.localConfiguration != null) {
            val budget = deadline - SystemClock.elapsedRealtime()
            val resolved = controllerMediaResolver.resolve(mediaItems, ownsRequest, preferredIndex = requested,
                lookupBudgetMs = budget).items
            val index = resolved.indexOfFirst { it.index >= requested }
            if (index < 0) return ControllerBrowseSelection(emptyList(), startIndex, startPositionMs)
            val position = if (startIndex == C.INDEX_UNSET || resolved[index].index == startIndex) startPositionMs else C.TIME_UNSET
            return ControllerBrowseSelection(resolved.map { it.value }, if (startIndex == C.INDEX_UNSET) startIndex else index, position)
        }

        val lookup = lookupControllerQueue(
            ControllerQueueSegment(listOf(requestedItem)), ownsRequest, deadline, parallel = true,
            seek = if (startPositionMs > 0L) CachedSeek() else null,
        )
        val selected = lookup.items
        if (!online && selected.isEmpty() && lookup.blockedPreviews.isEmpty() &&
            SourceIds.parseMediaId(requestedItem.mediaId) != null
        ) {
            return ControllerBrowseSelection(emptyList(), startIndex, startPositionMs, waitsForSource = true)
        }
        val following = ControllerQueueSegment(mediaItems.subList(requested + 1, mediaItems.size))
        val ready = selected.ifEmpty { lookupControllerQueue(following, ownsRequest, deadline, parallel = true).items }
            .map { it.value }
        val position = if (startIndex == C.INDEX_UNSET || selected.isNotEmpty()) startPositionMs else C.TIME_UNSET
        val earlier = ControllerQueueSegment(mediaItems.subList(0, requested))
        val fill = buildControllerFill(earlier, following.takeIf { selected.isNotEmpty() }, ready, deadline,
            waitsAfterOutage = !online)
        return ControllerBrowseSelection(ready, if (startIndex == C.INDEX_UNSET) startIndex else 0, position, fill)
    }

    private fun ownsBrowseRequest(selection: Long, playback: Int): Boolean =
        selection == browseSelectionRevision.value && playRequestGeneration.isCurrent(playback)

    private suspend fun <T> resolveForBrowseRequest(selection: Long, playback: Int, lookup: suspend () -> T): T? =
        resolveUntilInvalidated({
            browseSelectionRevision.combine(playRequestGeneration.changes) { nextSelection, nextPlayback ->
                nextSelection != selection || nextPlayback != playback
            }.first { it }
        }, lookup)

    private fun <Resolved : Any, T : Any> resolveBrowseRequest(
        selection: Long,
        playback: Int,
        selectionController: M3MediaSession.ControllerInfo? = null,
        lookup: suspend (() -> Boolean) -> Resolved,
        reply: (Resolved) -> T?,
    ): ListenableFuture<T> {
        val future = SettableFuture.create<T>()
        fun isCurrent() = !future.isCancelled && ownsBrowseRequest(selection, playback)
        val request = scope.launch {
            val resolved = resolveForBrowseRequest(selection, playback) { lookup(::isCurrent) }
            val result = if (resolved != null && isCurrent()) reply(resolved) else null
            if (result != null) {
                future.set(result)
            } else {
                // Media3 drains commands from the same controller while the failed reply is delivered.
                val previous = rejectedBrowseController
                rejectedBrowseController = selectionController ?: previous
                try {
                    future.setException(UnsupportedOperationException("No playable media at the requested index"))
                } finally {
                    rejectedBrowseController = previous
                }
            }
        }
        future.addListener({ if (future.isCancelled) request.cancel() }, MoreExecutors.directExecutor())
        request.invokeOnCompletion { failure -> if (failure != null) future.setException(failure) }
        return future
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
        .setMediaId(SourceIds.mediaId(song.musicSource, song.id) ?: "song:${song.id}")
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
        if (parentId == ROOT_ID) {
            val s = stringsForCode(getSavedLanguageCode(this))
            return listOf(
                folderItem(DAILY_ID, s.dailySongsTitle),
                folderItem(FM_ID, s.fmRadioTitleGeneric),
                folderItem(LIKED_ID, s.tabLibrary),
            ).mediaBrowsePage(page, pageSize)
        }
        val songs = when (parentId) {
            DAILY_ID -> PlaylistApi.getDailyRecommendSongs()
            FM_ID -> PlaylistApi.getPersonalFm()
            LIKED_ID -> LibraryManager.getSavedSongs(this)
            else -> emptyList()
        }
        return songs.mediaBrowsePage(page, pageSize).map(::songItem)
    }

    internal suspend fun resolveBrowseMediaItems(
        mediaItems: List<MediaItem>,
        ownsRequest: () -> Boolean = { true },
    ): List<IndexedValue<MediaItem>> = controllerMediaResolver.resolve(mediaItems, ownsRequest).items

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

    fun playingTrackKey(): TrackKey? = trackForMediaId(player.currentMediaItem?.mediaId)

    /** 播放器线程复用最近解析的身份，切歌时以 MediaItem 的 mediaId 为准。 */
    private fun trackForMediaId(mediaId: String?): TrackKey? {
        if (parsedMediaId != mediaId) {
            parsedMediaTrack = TrackKey.fromMediaId(mediaId)
            parsedMediaId = mediaId
        }
        return parsedMediaTrack
    }

    private var lastTogetherSeekElapsedMs: Long = -100_000L
    private var togetherSpeedAdjusted: Boolean = false

    internal fun resetTogetherPlaybackSpeed() {
        if (!togetherSpeedAdjusted) return
        togetherSpeedAdjusted = false
        if (player.playbackParameters.speed != 1f || player.playbackParameters.pitch != 1f) {
            player.playbackParameters = androidx.media3.common.PlaybackParameters(1f, 1f)
        }
    }

    /** Called on the player thread; a remote snapshot must not control a different or idle item. */
    internal fun applyTogetherTransport(
        track: com.takahashirinta.ncrust.source.TrackKey,
        positionMs: Long,
        playing: Boolean,
        align: Boolean = false,
        hostJumped: Boolean = false,
    ): Boolean {
        if (playingTrackKey() != track || player.playbackState == Player.STATE_IDLE) return false
        if (align && playing && player.playbackState == Player.STATE_BUFFERING) {
            if (!player.playWhenReady) player.playWhenReady = true
            return false
        }
        val target = positionMs.coerceIn(0L, player.duration.takeIf { it > 0 } ?: Long.MAX_VALUE)
        val signedDrift = target - player.currentPosition
        val absDrift = kotlin.math.abs(signedDrift)
        val nowElapsed = SystemClock.elapsedRealtime()

        if (player.playbackState == Player.STATE_ENDED && playing) {
            resetTogetherPlaybackSpeed()
            lastTogetherSeekElapsedMs = nowElapsed
            player.seekTo(target)
        } else if (absDrift > 4_500L) {
            if (hostJumped || ((nowElapsed - lastTogetherSeekElapsedMs) >= 5_000L && player.playbackState != Player.STATE_BUFFERING)) {
                resetTogetherPlaybackSpeed()
                lastTogetherSeekElapsedMs = nowElapsed
                player.seekTo(target)
            }
        } else if (playing && player.playbackState == Player.STATE_READY) {
            if (absDrift <= 300L) {
                resetTogetherPlaybackSpeed()
            } else {
                val desiredSpeed = (1f + (signedDrift / 2_500f).coerceIn(-1f, 1f) * 0.04f).coerceIn(0.96f, 1.04f)
                if (kotlin.math.abs(desiredSpeed - player.playbackParameters.speed) >= 0.005f) {
                    player.playbackParameters = androidx.media3.common.PlaybackParameters(desiredSpeed, 1f)
                    togetherSpeedAdjusted = true
                }
            }
        }
        if (!playing) {
            resetTogetherPlaybackSpeed()
            resetPlaybackRecovery()
        }
        if (player.playWhenReady != playing) player.playWhenReady = playing
        return true
    }

    fun currentOfflineContent(): OfflineContent? = player.currentMediaItem?.localConfiguration?.offlineContent(this)

    /** An empty timeline can only recover an item that was explicitly detached by an error. */
    private fun recoveryTrack(): TrackKey? {
        if (player.currentMediaItem == null) return failedPlayback?.track
        val track = playingTrackKey() ?: return null
        if (track.id != mediaSongId || track.source.key != mediaSourceKey) return null
        // MediaItem IDs carry identity. QQ/B站 also need the matching routing payload.
        return track.copy(sourceId = mediaSourceId, mediaId = mediaMediaId)
    }

    private fun recoveryPositionMs(): Long =
        if (player.currentMediaItem != null) player.currentPosition.coerceAtLeast(0L)
        else failedPlayback?.positionMs ?: 0L

    internal fun failedFileCheckpoint(track: TrackKey): Pair<Long, String>? =
        failedPlayback?.takeIf { it.track == track }?.let { it.positionMs to it.content?.variant.orEmpty() }

    private fun positionForReplacementFile(
        songId: Long,
        previous: OfflineContent?,
        updated: OfflineContent?,
        position: () -> Long,
    ): Long {
        if (matchesPlaybackFileVariant(previous?.variant.orEmpty(), updated?.variant.orEmpty())) return position()
        PlaybackStateManager.clearSongPosition(this, songId)
        return 0L
    }

    private fun controllerPlaylist(): ControllerPlaylist? {
        if (!controllerOwnsQueue) return null
        if (player.currentMediaItem == null) return failedPlayback?.controllerPlaylist
        val track = recoveryTrack() ?: return null
        val items = List(player.mediaItemCount, player::getMediaItemAt)
        return ControllerPlaylist(track, items, player.currentMediaItemIndex, pendingControllerFill?.takeIf { it.matches(items) })
    }

    private fun Uri.isHttpSource(): Boolean = scheme == "http" || scheme == "https"

    private fun sourceRecovery(failure: PlaybackFailure, uri: Uri?): SourceRecovery? {
        if (uri == null || !uri.isHttpSource()) return null
        val retryable = failure.httpResponseCode?.let { it in 500..599 || it == 408 || it == 429 }
            ?: (failure.errorCode == PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED ||
                failure.errorCode == PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT)
        if (!retryable && !failure.looksLikeSource) return null
        if (NetworkAvailability.isOnline(this)) return if (retryable) SourceRecovery.RETRY else null
        if (retryable) return SourceRecovery.WAIT_FOR_NETWORK
        val key = OfflineAudioCache.cacheKeyFor(uri.toString(), uri.host)
        return if (OfflineAudioCache.hasIncompleteFile(this, key)) SourceRecovery.WAIT_FOR_NETWORK else null
    }

    private fun handleFailedMedia(
        failure: PlaybackFailure, failedUri: Uri?, sourceFailure: () -> SourceRecovery? = { null },
    ) {
        val ownsPlayback = activeOfflineBrowseSelection() == null
        runCatching {
            if (!ownsPlayback) {
                resetPlaybackRecovery()
            } else if (player.currentMediaItem != null) {
                val wantsRecovery = player.playWhenReady &&
                    player.playbackSuppressionReason == Player.PLAYBACK_SUPPRESSION_REASON_NONE
                failedPlayback = recoveryTrack()?.let {
                    FailedPlayback(it, recoveryPositionMs(), currentOfflineContent(), controllerPlaylist(),
                        if (wantsRecovery) sourceFailure() else null)
                }
                if (failedPlayback != null && wantsRecovery) playbackRecovery.pauseForFailure(SystemClock.elapsedRealtime())
            }
            cancelControllerFill()
            player.stop()
            player.clearMediaItems()
            if (failedPlayback?.sourceRecovery != null) persistServiceResumeIntent()
        }.onFailure { Log.w("PlaybackService", "stop after error failed", it) }
        if (ownsPlayback) onPlaybackError?.invoke(mediaSongId ?: -1L, failure, failedUri?.toString())
    }

    /**
     * v4.1.15：确认「真的出声了」时的收尾 —— 清掉失败快照与在飞复活，但**不动**退避阶梯。
     * 阶梯的清零条件见 [PlaybackRecovery.onPlayingStopped]（连续 60 s 健康播放）。
     */
    private fun onPlaybackConfirmed() {
        loadRetry.playing()
        playbackRecovery.onPlayingStarted(SystemClock.elapsedRealtime())
        failedPlayback = null
        pausedControllerSourceFailure = null
        playbackRecoveryJob?.cancel()
        playbackRecoveryJob = null
    }

    private fun resetPlaybackRecovery() {
        playbackRecovery.reset()
        failedPlayback = null
        pausedControllerSourceFailure = null
        playbackRecoveryJob?.cancel()
        playbackRecoveryJob = null
    }

    private fun interruptPlayback(rememberForResume: Boolean = false) {
        val rememberUnprepared = rememberForResume && !hasPlayableItem()
        val restart = pendingServiceRestart?.takeIf { rememberUnprepared && ownsServiceRestart(it.revision) }
        val rememberRestart = rememberUnprepared && ownsServiceRestart(playRequestGeneration.current) &&
            (restart != null || PlaybackStateManager.serviceResumeState(this, manual = true) != null)
        val rememberQueue = rememberUnprepared && controllerOwnsQueue
        val skip = controllerTrialSkip?.takeIf { rememberQueue && ownsServiceRestart(it.revision) }
        val failedSource = if (rememberQueue && ownsServiceRestart(playRequestGeneration.current)) {
            failedPlayback?.takeIf { it.sourceRecovery != null && it.controllerPlaylist != null }
                ?: pausedControllerSourceFailure?.takeIf { ownsServiceRestart(it.revision) }?.playback
        } else null
        cancelPlaybackTransition()
        resetPlaybackRecovery()
        PlaybackStateManager.saveServiceResumeIntent(this, false)
        val interruptedRevision = playRequestGeneration.current
        onPlaybackInterrupted?.invoke()
        if (playRequestGeneration.isCurrent(interruptedRevision)) playRequestGeneration.next()
        // Pause revokes automatic playback while retaining the queue for an explicit play.
        val revision = playRequestGeneration.current
        controllerTrialSkip = skip?.copy(revision = revision)
        pausedControllerSourceFailure = failedSource?.let { PausedControllerSourceFailure(it, revision) }
        pendingServiceRestart = restart?.copy(revision = revision)
        if (rememberRestart || failedSource != null || skip != null) {
            PlaybackStateManager.saveManualServiceResumeIntent(this, true)
        }
        if (rememberUnprepared) publishPauseAvailability()
    }

    private fun canRefreshStream(nowMs: Long): Boolean = loadRetry.canRefreshStream(
        nowMs, player.playbackState == Player.STATE_BUFFERING, player.totalBufferedDuration,
    )

    /** Recovery covers IDLE and failure pauses, with the same intent gate at request and apply. */
    private fun canRecoverPlayback(nowMs: Long): Boolean {
        if (activeOfflineBrowseSelection() != null) return false
        if (loadRetry.shouldWait(nowMs, player.playbackState == Player.STATE_BUFFERING) && !canRefreshStream(nowMs)) return false
        if (player.isPlaying || player.playbackSuppressionReason != Player.PLAYBACK_SUPPRESSION_REASON_NONE) return false
        // Media3 can prepare an empty timeline while handling a controller Play command.
        val hasSource = if (player.currentMediaItem == null) failedPlayback != null else player.playbackState != Player.STATE_ENDED
        return hasSource && playbackRecovery.wantsRecovery(nowMs, player.playWhenReady)
    }

    private fun remainingSourceRecoveryMs(): Long {
        if (!canPersistServiceResume || failedPlayback?.sourceRecovery == null) return 0L
        val now = SystemClock.elapsedRealtime()
        return if (canRecoverPlayback(now)) playbackRecovery.remainingWindowMs(now) else 0L
    }

    private suspend fun resolveRecoveryUrl(song: SongItem, level: String, previousVariant: String): SongUrlResult? =
        resolveOfflineFirst(
            online = true,
            source = song.musicSource,
            offline = {
                val allowTrial = TrialPlaybackSetting.read(settings)
                completeRecoveryCache(song.id, level, previousVariant, allowTrial)
            },
            network = {
                val result = try {
                    SourceRouter.resolveUrl(song, level)
                } catch (e: CancellationException) {
                    throw e
                } catch (_: Exception) {
                    null
                }
                result?.takeIf { it.url.isNotBlank() }?.let(ResolveOutcome::ok)
                    ?: ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, song.musicSource)
            },
            preferredFile = { TrialPlaybackSetting.read(settings) || it.offlineContent().kind != OfflineContent.TRIAL },
        ).result

    private fun launchPlaybackRecovery(nowMs: Long, cachedFailure: FailedPlayback? = null) {
        if (playbackRecoveryJob?.isActive == true) return
        val allowTrial = cachedFailure != null && TrialPlaybackSetting.read(settings)
        val cacheRevision = if (cachedFailure != null) OfflineAudioCache.playbackChanges.value else 0L
        if (cachedFailure != null) {
            val lastCheck = cachedFailure.lastCacheCheck
            if (lastCheck?.cacheRevision == cacheRevision && lastCheck.allowTrial == allowTrial) return
        }
        val track = recoveryTrack() ?: return
        val song = songRefOf(track.source, track.id, track.sourceId, track.mediaId).copy(name = mediaTitle)
        if (!song.isResolvable) return
        val revision = playRequestGeneration.current
        val room = TogetherSession.memberPlayback.value.generation
        val account = track.source.playbackAccountRevision()
        val routes = if (cachedFailure == null) DefaultNetworkObserver(this) else null
        val requestRoute = routes?.snapshot()?.takeIf { it.online }
        val bufferingHttp = player.playbackState == Player.STATE_BUFFERING &&
            player.currentMediaItem?.localConfiguration?.uri?.isHttpSource() == true
        val needsRoute = bufferingHttp || failedPlayback?.sourceRecovery != null
        if (cachedFailure == null && requestRoute == null && needsRoute) return
        val previousContent = if (player.currentMediaItem != null) currentOfflineContent() else failedPlayback?.content
        val attempt = if (cachedFailure == null) playbackRecovery.beginAttempt(nowMs) else null
        if (attempt != null) Log.w(
            "PlaybackService",
            "Playback dead track=${track.tag} position=${recoveryPositionMs()} deadFor=${attempt.silentForMs}ms " +
                "— refetch attempt=${attempt.number}",
        )
        playbackRecoveryJob = scope.launch {
            val level = currentQualityLevel()
            val result = if (cachedFailure != null) completeRecoveryCache(
                track.id, level, previousContent?.variant.orEmpty(), allowTrial,
            ) else resolveUntilInvalidated({
                val accounts = track.source.playbackAccountRevisions()
                if (routes != null && requestRoute != null) {
                    combine(accounts, routes.changes()) { current, route ->
                        current != account || !requestRoute.isSameDefaultRoute(route)
                    }.first { it }
                } else accounts.first { it != account }
            }) {
                if (routes != null && requestRoute != null) PlaybackTransportRefresh.refresh(routes)
                resolveRecoveryUrl(song, level, previousContent?.variant.orEmpty())
            }
            // A brief interruption can outlast the refetch. Keep this one result in the
            // cancellable job instead of losing it to the next 30s backoff. Never request
            // focus here, and leave the original loader alone if it has made progress.
            if (attempt != null && bufferingHttp && !result?.url.isNullOrBlank() &&
                player.playWhenReady && transientFocusLoss.value
            ) {
                val released = withTimeoutOrNull(15_000L) { transientFocusLoss.first { !it } }
                if (released == null) {
                    if (isActive && player.playWhenReady && canRefreshStream(SystemClock.elapsedRealtime()) &&
                        playRequestGeneration.isCurrent(revision) && recoveryTrack() == track
                    ) playbackRecovery.onFocusWaitExpired()
                    return@launch
                }
                if (!player.playWhenReady || !canRefreshStream(SystemClock.elapsedRealtime())) return@launch
            }
            if (!isActive) return@launch
            if (routes != null && requestRoute != null && !requestRoute.isSameDefaultRoute(routes.snapshot())) return@launch
            if (!playRequestGeneration.isCurrent(revision) ||
                TogetherSession.memberPlayback.value.generation != room ||
                !canRecoverPlayback(SystemClock.elapsedRealtime()) || recoveryTrack() != track
            ) {
                Log.i("PlaybackService", "Resurrect abandoned track=${track.tag}")
                return@launch
            }
            if (track.source.playbackAccountRevision() != account) {
                cachedFailure?.lastCacheCheck = null
                playbackRecovery.resetBackoff()
                Log.i("PlaybackService", "Resurrect abandoned after account change track=${track.tag}")
                return@launch
            }
            if (result == null || result.url.isBlank()) {
                cachedFailure?.lastCacheCheck = RecoveryCacheCheck(cacheRevision, allowTrial)
                if (attempt != null) Log.w("PlaybackService", "Resurrect refetch empty track=${track.tag} level=$level，等下一档退避")
                return@launch
            }
            playbackRecoveryJob = null
            val content = result.offlineContent()
            val controllerPlaylist = controllerPlaylist()
            if (content.kind == OfflineContent.TRIAL && !TrialPlaybackSetting.read(settings)) {
                if (cachedFailure != null) return@launch
                resetPlaybackRecovery()
                player.pause()
                onPlaybackRecoveryResolved?.invoke(PlaybackRecoveryResult(track, revision, level, result, null))
                if (room == null && controllerPlaylist != null) skipControllerTrial(controllerPlaylist)
                return@launch
            }
            val positionMs = positionForReplacementFile(track.id, previousContent, content, ::recoveryPositionMs)
            val playable = if (cachedFailure != null) result else OfflineUrlStore.rememberResult(this@PlaybackService, result)
            Log.i(
                "PlaybackService",
                "Resurrect ok track=${track.tag} level=${result.actualLevel} from=$positionMs attempt=${attempt?.number ?: "cache"}",
            )
            onPlaybackRecoveryResolved?.invoke(PlaybackRecoveryResult(track, revision, level, playable, positionMs))
            playUrl(playable.url, positionMs, controllerPlaylist = controllerPlaylist, content = content)
        }
    }

    private fun playUrl(
        url: String,
        startPositionMs: Long = 0L,
        startPlaying: Boolean = true,
        controllerPlaylist: ControllerPlaylist? = null,
        content: OfflineContent? = null,
    ) {
        // 只记 songId/标题：取链 URL 带签名参数与 authSecret，不能进 logcat（release 也会打）。
        Log.d(
            "PlaybackService",
            "Playing: songId=$mediaSongId title=$mediaTitle startPositionMs=$startPositionMs",
        )
        // v1.6.0 · D1：记下这首歌「最后一次成功播放的 URL」。断网时客户端必须先有一个 URL
        // 才会去问 CacheDataSource，而网易的 URL 20 分钟就过期 —— 这份清单就是离线回放的入口。
        runCatching { OfflineUrlStore.rememberFromUrl(this, url, content) }
        playbackRecovery.mediaPrepared()
        failedPlayback = null
        // Clear any stale preload metadata; setMediaItem replaces the entire playlist.
        clearPendingNext()
        val position = startPositionMs.coerceAtLeast(0L)
        if (controllerPlaylist == null) {
            player.setMediaItem(buildCurrentMediaItem(url, content), position)
        } else {
            restoreControllerPlaylist(controllerPlaylist, url, position, content)
        }
        player.playWhenReady = startPlaying
        player.prepare()
        // 同步手动路径的收听曲目。上报在 ViewModel 核对实际播放状态后触发。
        mediaSongId?.takeIf { it > 0L }?.let { onTrackStarted?.invoke(it) }
    }

    private fun restoreControllerPlaylist(playlist: ControllerPlaylist, url: String, positionMs: Long, content: OfflineContent?) {
        val track = playlist.track.copy(sourceId = mediaSourceId, mediaId = mediaMediaId)
        val selected = playlist.items[playlist.index]
        val details = BrowseMediaDetails(
            track, content?.takeIf { it.known }, track.source.playbackAccountRevision(),
            selected.browseDetails?.catalogMetadata ?: selected.mediaMetadata,
            appendAnchor = controllerAppendAnchor(selected),
        )
        val replacement = selected.buildUpon()
            .setUri(url)
            .setTag(details)
            .build()
        val restored = reusableControllerItems(playlist, replacement)
        val index = restored.indexOfFirst { it.index == playlist.index }
        installReusedControllerItems(playlist, restored, index, positionMs)
    }

    private fun installReusedControllerItems(
        playlist: ControllerPlaylist, restored: List<IndexedValue<MediaItem>>, index: Int, positionMs: Long,
    ) {
        val items = restored.map { it.value }
        cancelControllerFill()
        pendingControllerFill = playlist.pendingFill?.let { fill ->
            buildControllerFill(fill.earlier, fill.upcoming, items, fill.deadline,
                upcomingInsertionIndex = restored.count { it.index < fill.upcomingInsertionIndex },
                waitsAfterOutage = fill.waitsAfterOutage)
        }
        player.setMediaItems(items, index, positionMs)
    }

    private fun reusableControllerItems(playlist: ControllerPlaylist, replacement: MediaItem?): List<IndexedValue<MediaItem>> {
        val playPreviews = TrialPlaybackSetting.read(settings)
        return playlist.items.mapIndexedNotNull { index, item ->
            val playable = if (index == playlist.index) replacement else item.takeIf {
                it.localConfiguration?.let { config -> config.canReuseBrowseLink(this, playPreviews) } == true
            }
            playable?.let { IndexedValue(index, it) }
        }
    }

    internal fun skipControllerTrial(track: TrackKey, beforeSkip: () -> Unit): Boolean {
        if (TogetherSession.memberPlayback.value.generation != null) return false
        val playlist = controllerPlaylist()?.takeIf { it.track == track } ?: return false
        beforeSkip()
        skipControllerTrial(playlist)
        return true
    }

    private fun skipControllerTrial(playlist: ControllerPlaylist) {
        resetPlaybackRecovery()
        val items = reusableControllerItems(playlist, replacement = null)
        val next = items.indexOfFirst { it.index > playlist.index }
        val fill = playlist.pendingFill
        val upcoming = fill?.upcoming
        if (fill != null && upcoming != null && playlist.index < fill.upcomingInsertionIndex &&
            (next < 0 || items[next].index >= fill.upcomingInsertionIndex)
        ) {
            skipToPendingControllerItems(playlist, fill, upcoming)
            return
        }
        if (next < 0) {
            cancelControllerFill()
            player.pause()
            player.clearMediaItems()
            return
        }
        installReusedControllerItems(playlist, items, next, 0L)
        player.playWhenReady = true
        player.prepare()
    }

    private fun skipToPendingControllerItems(
        playlist: ControllerPlaylist, fill: ControllerQueueFill, upcoming: ControllerQueueSegment,
    ) {
        cancelControllerFill()
        cancelPlaybackTransition()
        player.pause()
        player.clearMediaItems()
        val revision = playRequestGeneration.current
        val skip = ControllerTrialSkip(playlist, revision)
        controllerTrialSkip = skip
        persistPlaybackState(playing = false, controllerQueue = controllerQueueForResume(playlist, advanceAfterCurrent = true))
        fun ownsSkip() = controllerTrialSkip === skip && ownsServiceRestart(revision) && controllerOwnsQueue && !hasPlayableItem()
        val deadline = SystemClock.elapsedRealtime() + BROWSE_LOOKUP_BUDGET_MS
        playbackTransitionJob = scope.launch {
            try {
                val resolved = resolveStandalonePlayback(revision) {
                    lookupControllerQueue(upcoming, ::ownsSkip, deadline, parallel = true)
                }
                if (resolved == null || !ownsSkip()) return@launch
                val ready = reusableControllerItems(playlist, replacement = null)
                val installed = ready.mapTo(ArrayList(ready.size + resolved.items.size)) { it.value }
                val insertion = ready.count { it.index < fill.upcomingInsertionIndex }
                installed.addAll(insertion, resolved.items.map { it.value })
                val next = ready.count { it.index < playlist.index }
                if (next >= installed.size) return@launch
                pendingControllerFill = buildControllerFill(fill.earlier, null, installed, deadline)
                player.setMediaItems(installed, next, 0L)
                player.playWhenReady = true
                player.prepare()
            } finally {
                if (controllerTrialSkip === skip) {
                    controllerTrialSkip = null
                    if (isActive && !hasPlayableItem()) persistServiceResumeIntent()
                }
            }
        }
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
    private fun buildCurrentMediaItem(url: String, content: OfflineContent?): androidx.media3.common.MediaItem {
        val builder = androidx.media3.common.MediaItem.Builder().setUri(url)
        content?.takeIf { it.known }?.let(builder::setTag)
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
        discardPreparedArtwork()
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
    private fun buildPreloadMediaItem(url: String, songId: Long, preview: Boolean, content: OfflineContent?): MediaItem {
        val builder = MediaItem.Builder()
            .setUri(url)
            // v2.1.5：mediaId 带音源（`song:123` / `song:qqmusic:456`）。
            // 这样 onMediaItemTransition 能**只凭 item 自己**回答「起播的是哪首歌」，
            // 不必信任 last-write-wins 的旁路变量 —— 跨源接续的串台就断在这里。
            .setMediaId(PreloadSlot.mediaIdFor(pendingNextSource, songId, url))
        builder.setTag(content ?: PreviewPreload.takeIf { preview })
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
        if (!controllerOwnsQueue) removePendingItems()
        clearPendingNext()
    }

    internal fun discardControllerLinksForOldAccount(source: MusicSource, revision: Long) {
        if (source.playbackAccountRevision() != revision) return
        removeControllerItems { item ->
            item.browseDetails?.let { it.track.source == source && it.account != revision } == true
        }
    }

    private fun removeControllerItems(remove: (MediaItem) -> Boolean) {
        if (controllerOwnsQueue && removeQueuedItems(remove)) persistPlaybackState(player.playWhenReady)
    }

    /** Keep the current item and remove contiguous groups from the end so indices stay valid. */
    private fun removeQueuedItems(remove: (MediaItem) -> Boolean): Boolean {
        if (player.currentMediaItem == null) return false
        val current = player.currentMediaItemIndex
        var end = -1
        var removed = false
        for (index in player.mediaItemCount - 1 downTo 0) {
            if (index != current && remove(player.getMediaItemAt(index))) {
                if (end < 0) end = index + 1
            } else if (end >= 0) {
                player.removeMediaItems(index + 1, end)
                end = -1
                removed = true
            }
        }
        if (end >= 0) {
            player.removeMediaItems(0, end)
            removed = true
        }
        return removed
    }

    private fun removePendingItems() {
        val from = player.currentMediaItemIndex + 1
        val count = player.mediaItemCount
        if (count > from) player.removeMediaItems(from, count)
    }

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
        if (artworkReleaseRunnable != null) return
        val runnable = Runnable {
            artworkReleaseRunnable = null
            discardPreparedArtwork()
            artworkLoadJob?.cancel()
            currentArtwork = null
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
        currentArtworkUrl?.let { loadArtwork(it) }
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

    /** Keep one image request for the predicted next item, independent of the audio URL fetch. */
    internal fun prepareNextArtwork(url: String) {
        if (nextArtworkTask?.url == url) return
        discardPreparedArtwork()
        if (currentArtwork?.url != url) nextArtworkTask = ArtworkTask(url, scope.async { decodeArtwork(url) })
    }

    private fun takePreparedArtwork(url: String): ArtworkTask? =
        nextArtworkTask?.takeIf { it.url == url }?.also { nextArtworkTask = null }

    private fun discardPreparedArtwork() {
        nextArtworkTask?.result?.cancel()
        nextArtworkTask = null
    }

    private fun clearCurrentArtwork() {
        artworkLoadJob?.cancel()
        artworkGeneration++
        currentArtworkUrl = null
        currentArtwork = null
        paletteUrl = null
        paletteTheme = null
        paletteRgb = null
        currentDominantColor = 0xFF1DB954.toInt()
        onCoverAccent?.invoke(null)
        onCoverTheme?.invoke(null)
    }

    private fun loadArtwork(url: String, prepared: ArtworkTask? = null) {
        if (currentArtwork?.url == url || (artworkLoadUrl == url && artworkLoadJob?.isActive == true)) {
            if (artworkLoadUrl != url) artworkLoadJob?.cancel()
            prepared?.result?.cancel()
            return
        }
        artworkLoadJob?.cancel()
        val generation = ++artworkGeneration
        artworkLoadUrl = url
        artworkLoadJob = scope.launch {
            try {
                var artwork = prepared?.result?.await() ?: decodeArtwork(url)
                if (artwork == null && hasActivePlaybackIntent()) {
                    delay(1_000L)
                    artwork = decodeArtwork(url)
                }
                if (artwork == null || generation != artworkGeneration || currentArtworkUrl != url) return@launch
                currentArtwork = artwork
                applyCoverAccent(artwork.bitmap, url, generation)
                updatePlaybackState()
                updateNotify()
            } finally {
                prepared?.result?.cancel()
            }
        }
    }

    private suspend fun decodeArtwork(url: String): MediaArtwork? = withContext(Dispatchers.IO) {
        try {
            val request = ImageRequest.Builder(this@PlaybackService)
                .data(CoverUrls.large(url))
                .size(ARTWORK_MAX_PX, ARTWORK_MAX_PX)
                .allowHardware(false)
                .build()
            val result = Coil.imageLoader(this@PlaybackService).execute(request) as? SuccessResult
                ?: return@withContext null
            val source = (result.drawable as? BitmapDrawable)?.bitmap ?: return@withContext null
            val bitmap = downscaleArtwork(source)
            val jpeg = runCatching {
                java.io.ByteArrayOutputStream().use { out ->
                    if (bitmap.compress(Bitmap.CompressFormat.JPEG, 85, out)) out.toByteArray() else null
                }
            }.getOrNull()
            MediaArtwork(url, bitmap, jpeg)
        } catch (cancelled: CancellationException) {
            throw cancelled
        } catch (e: Exception) {
            Log.w("PlaybackService", "Artwork load failed", e)
            null
        }
    }

    // Compare the metadata actually published to the current media item.
    private var lastMetadataItem: WeakReference<MediaItem>? = null
    private var lastMetadataLines: MediaDisplayLines.Lines? = null
    private var lastMetadataDuration: Long = -1L
    private var lastMetadataArtwork: WeakReference<MediaArtwork>? = null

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
    internal var probeNotifyBuilds = 0
        private set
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

    /**
     * v4.1.8：通知**内容类**更新的节流（跨歌词行 / Live Update 进度）。
     *
     * 真机取证：熄屏后台播放时 ColorOS 侧 `OplusNotificationFixHelper` 每 ~2.5 s 重建
     * 一次我们的通知（每次都要重解析应用图标）。见 [NotifyPace] 的 KDoc。
     */
    private val notifyPace = NotifyPace()
    private val liveUpdatePace = NotifyPace()

    // v2.1.6 · 会话合并：`setPlaybackState` 的去重状态（lastPlaybackStateInt /
    // lastPlaybackStateSentAt / STATE_MIN_INTERVAL_MS）随 legacy 会话一起删掉了 ——
    // 现在 playback state 由 media3 的 MediaSession 自己从 player 转发，
    // 不需要应用限流，也不会再把暂停态的 speed 写成 1.0。

    // v2.0.0 · T3：离线曲目索引的写入去重（每首歌只在首次起播 / 时长首次可知时落一次盘）。
    private var offlineRecordedSongId = -1L
    private var offlineRecordedKey: String? = null
    private var offlineRecordedDurationMs = -1L
    private var offlineCacheUri: Uri? = null
    private var offlineCacheKey: String? = null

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
        val uri = player.currentMediaItem?.localConfiguration?.uri ?: return
        if (offlineCacheUri !== uri) {
            offlineCacheKey = OfflineKeys.keyOf(uri.toString())
            offlineCacheUri = uri
        }
        val key = offlineCacheKey ?: return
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

    private val mediaDisplay = MediaDisplayLines.Cache()

    private fun currentMediaDisplay(): MediaDisplayLines.Lines =
        mediaDisplay.get(mediaTitle, mediaArtist, mediaLyricFrame)

    private fun updatePlaybackState(durationMs: Long = player.duration) {
        val dur = durationMs.coerceAtLeast(0L)
        runCatching { maybeRecordOfflineLibrary(dur) }

        val current = player.currentMediaItem ?: return
        if (current.localConfiguration == null) return
        val frame = if (sessionMetadataFollowsLyrics) mediaLyricFrame else metadataWithoutLyrics
        val lines = sessionDisplay.get(mediaTitle, mediaArtist, frame)
        val artwork = currentArtwork?.takeIf { it.url == currentArtworkUrl }
        val sameArtwork = if (artwork == null) lastMetadataArtwork == null
            else artwork === lastMetadataArtwork?.get()
        if (current === lastMetadataItem?.get() && lines == lastMetadataLines &&
            dur == lastMetadataDuration && sameArtwork
        ) return

        // Record the replacement before dispatch so a nested Media3 callback sees the same snapshot.
        val updated = current.withSessionMetadata(lines, dur, artwork)
        lastMetadataItem = WeakReference(updated)
        lastMetadataLines = lines
        lastMetadataDuration = dur
        lastMetadataArtwork = artwork?.let { WeakReference(it) }
        player.replaceMediaItem(player.currentMediaItemIndex, updated)
        if (BuildConfig.DEBUG) {
            lastPublishedPanelKeys = "TITLE,ARTIST,DURATION,DISPLAY_SUBTITLE" +
                (if (artwork != null) ",ARTWORK_DATA,ARTWORK_URI" else "")
            lastPublishedPanelTitle = lines.title
            lastPublishedPanelArtist = lines.subtitle
            lastPublishedPanelDisplaySubtitle = ""
            logMediaPanelSnapshot()
        }
    }

    private val sessionDisplay = MediaDisplayLines.Cache()
    private val metadataWithoutLyrics = MediaLyricFrame()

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
     * @param lines 会话要发布的两行
     */
    private fun MediaItem.withSessionMetadata(lines: MediaDisplayLines.Lines, dur: Long, artwork: MediaArtwork?): MediaItem {
        val meta = MediaMetadata.Builder()
            .setTitle(lines.title)
            .setArtist(lines.subtitle)
            .setDescription(lines.trackInfo)
            .setDurationMs(dur)
        // 保留浏览项的专辑、类型和可播放标记。
        mediaMetadata.albumTitle?.let { meta.setAlbumTitle(it) }
        mediaMetadata.mediaType?.let { meta.setMediaType(it) }
        mediaMetadata.isBrowsable?.let { meta.setIsBrowsable(it) }
        mediaMetadata.isPlayable?.let { meta.setIsPlayable(it) }
        mediaMetadata.artworkUri?.let { meta.setArtworkUri(it) }
        // v1.5.0 的实测结论：系统任务栏 / 锁屏的媒体卡**优先读会话里的 ART 位图**，
        // 拿不到才退化成自己去拉 artworkUri（很多 ROM 干脆不拉，封面就是空的）。
        // 所以位图必须随 metadata 一起过去。合并后用 media3 的 artworkData 承载：
        // 一次压缩、按位图实例缓存，歌词推进时不会重复编码。
        artwork?.jpeg?.let { bytes ->
            meta.setArtworkData(bytes, MediaMetadata.PICTURE_TYPE_FRONT_COVER)
        }
        return buildUpon().setMediaMetadata(meta.build()).build()
    }

    /** Player 的当前选中轨道只代表正在播放的项，预载项不得写当前歌曲的码率。 */
    fun publishStreamBitrate() {
        if (!::player.isInitialized) return
        publishStreamBitrate(player.duration)
    }

    private val bitrateFileLength = StreamBitrate.FileLength(OfflineAudioCache::contentLengthForUri)
    private var bitrateTracks: androidx.media3.common.Tracks? = null
    private var averageFormatBitrate = -1

    private fun publishStreamBitrate(durationMs: Long) {
        val publish = onBitrateChanged ?: return
        val item = player.currentMediaItem ?: return
        val track = trackForMediaId(item.mediaId) ?: return
        val tracks = player.currentTracks
        if (tracks !== bitrateTracks) {
            bitrateTracks = tracks
            val audio = tracks.groups.firstOrNull { it.type == C.TRACK_TYPE_AUDIO && it.isSelected }
            val selectedIndex = audio?.let { group -> (0 until group.length).firstOrNull(group::isTrackSelected) }
            averageFormatBitrate = if (audio != null && selectedIndex != null) {
                audio.getTrackFormat(selectedIndex).averageBitrate
            } else -1
        }
        val bitrate = StreamBitrate.resolve(averageFormatBitrate, durationMs) {
            item.localConfiguration?.uri?.let(bitrateFileLength::read) ?: 0L
        }
        if (bitrate > 0L) publish(track.source, track.id, bitrate)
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

    /** Restart a completed item when single-track repeat has no attached preload. */
    internal fun replayEndedItem(): TrackKey? {
        if (player.playbackState != Player.STATE_ENDED || !player.playWhenReady) return null
        val track = playingTrackKey() ?: return null
        player.seekTo(0)
        player.prepare()
        return track
    }

    internal fun resumePendingServicePlayback(startId: Int = 0): Boolean {
        val restart = pendingServiceRestart
        if (restart != null && !hasPlayableItem() && ownsServiceRestart(restart.revision)) {
            if (playbackTransitionJob?.isActive != true) {
                PlaybackStateManager.saveManualServiceResumeIntent(this, false)
                launchServiceRestart(restart.copy(saved = restart.saved.forExplicitResume()))
            }
            return true
        }
        pendingServiceRestart = null
        if (controllerOwnsQueue && remainingSourceRecoveryMs() > 0L) return true
        val paused = pausedControllerSourceFailure
        pausedControllerSourceFailure = null
        if (paused != null && controllerOwnsQueue && !hasPlayableItem() && ownsServiceRestart(paused.revision)) {
            failedPlayback = paused.playback
            playbackRecovery.pauseForFailure(SystemClock.elapsedRealtime())
            persistServiceResumeIntent()
            runCatching { startService(PlaybackCommands.intent(this)) }
            return true
        }
        if (!controllerOwnsQueue && !hasPlayableItem() && !hasPendingPlayback()) {
            val saved = savedForExplicitPlay()
            if (saved != null && beginSavedServiceRestart(saved.forExplicitResume(), startId)) {
                if (startId == 0) runCatching { startService(PlaybackCommands.intent(this)) }
                return true
            }
        }
        val skip = controllerTrialSkip ?: return false
        if (!ownsServiceRestart(skip.revision) || !controllerOwnsQueue || hasPlayableItem()) {
            controllerTrialSkip = null
            return false
        }
        if (playbackTransitionJob?.isActive != true) {
            controllerTrialSkip = null
            skipControllerTrial(skip.playlist)
        }
        return true
    }

    /** Only a real Play command can reopen a paused track after process death. */
    private fun savedForExplicitPlay(): PlaybackStateManager.SavedState? {
        PlaybackStateManager.serviceResumeState(this, manual = true)?.let { return it }
        if (failedPlayback != null || awaitingAppSelection) return null
        PlaybackStateManager.serviceResumeState(this)?.let { return it }
        // If the phone already owns a selection, let its resume callback decide.
        return if (onPlaybackResumeRequested == null) PlaybackStateManager.getState(this) else null
    }

    private fun PlaybackStateManager.SavedState.forExplicitResume(): PlaybackStateManager.SavedState =
        if (resumeNetworkDeadlineMs == null) this
        else copy(resumeNetworkDeadlineMs = System.currentTimeMillis() + PlaybackRecovery.RETRY_WINDOW_MS)

    private fun resumeFromController(): Boolean {
        val rejected = rejectedBrowseController
        if (rejected == null || mediaSession?.controllerForCurrentRequest != rejected) resumePlayback()
        return true
    }

    private fun resumePlayback(startId: Int = 0) {
        activeOfflineBrowseSelection()?.let {
            it.playWhenReady = true
            return
        }
        if (playbackTransitionJob?.isActive == true || resumePendingServicePlayback(startId)) return
        resetPlaybackRecovery()
        if (onPlaybackResumeRequested?.invoke() == true) return
        // **空播放列表绝不能 play()**（v3.8.1 修）。
        // media3 在 `STATE_IDLE` + 没有 mediaItem 时收到 `play()`，会在自己的主线程
        // Handler 里构造非法的 PlaybackInfo 并抛
        //   IllegalArgumentException: isLoading only allowed when not in STATE_IDLE or STATE_ENDED
        // 这个异常不经过我们的调用栈，直接把进程带走 —— 一起听切换队列时反复踩到，
        // 表现为「主机/客机随机闪退」。
        if (player.currentMediaItem == null) {
            Log.w("PlaybackService", "resume: no media item, ignoring play()")
            return
        }
        val adoptsCurrentItem = awaitingAppSelection
        awaitingAppSelection = false
        ensurePlaybackForeground()
        if (PlaybackQueueLogic.needsRestartBeforePlay(
                player.playbackState, player.currentMediaItem != null,
            )
        ) {
            Log.d("PlaybackService", "resume: player state=${player.playbackState}, restarting from 0")
            player.seekTo(0)
            player.prepare()
        }
        runCatching { player.play() }
            .onFailure { Log.w("PlaybackService", "play() rejected: ${it.message}") }
        if (adoptsCurrentItem) persistServiceResumeIntent()
    }

    private fun hasActivePlaybackIntent(): Boolean = hasActivePlaybackIntent(
        player.playWhenReady, player.playbackState, player.currentMediaItem != null,
    )

    private fun waitingForServiceRestart(): Boolean =
        pendingServiceRestart != null && playbackTransitionJob?.isActive == true

    // Only transport controls use this. Listening statistics, lyrics and visualizers still
    // follow actual playback. A pause must also be possible before the first audio byte.
    internal fun offersPause(): Boolean =
        hasActivePlaybackIntent() || hasPendingPlayback() || remainingSourceRecoveryMs() > 0L ||
            waitingForServiceRestart()

    private var postedPause: Boolean? = null
    private var postedToggle: PendingIntent? = null

    private fun publishPauseAvailability() {
        val available = offersPause()
        onPauseAvailable?.invoke(available)
        // Pausing in BUFFERING or while resolving a URL does not change isPlaying.
        if (isServiceStarted && postedPause != available) updateNotify()
    }

    internal fun pauseByUser() {
        interruptPlayback(rememberForResume = true)
        player.pause()
        publishPauseAvailability()
    }

    internal fun onUiBackgrounding() {
        if (!hasActivePlaybackIntent() && !hasPendingPlayback() && !waitingForServiceRestart()) return
        ensurePlaybackForeground(verifyNotification = true)
        savePlaybackCheckpoint(player.currentPosition, player.duration, explicit = true)
        Log.d(
            "PlaybackService",
            "UI leaving playback state=${player.playbackState} foreground=$isServiceStarted " +
                "suppression=${player.playbackSuppressionReason} " +
                "backgroundRestricted=${getSystemService(ActivityManager::class.java)?.isBackgroundRestricted}",
        )
    }

    internal fun isActivelyBuffering(): Boolean =
        player.playbackState == Player.STATE_BUFFERING && hasActivePlaybackIntent() &&
            player.playbackSuppressionReason == Player.PLAYBACK_SUPPRESSION_REASON_NONE

    internal fun isRetryingBufferedLoad(): Boolean =
        loadRetry.shouldWait(SystemClock.elapsedRealtime(), player.playbackState == Player.STATE_BUFFERING)

    /** A route change or confirmed stall can wake the same guarded recovery as the service watchdog. */
    internal fun recoverBufferingTrack(track: TrackKey) {
        if (!isActivelyBuffering() || isRetryingBufferedLoad() || recoveryTrack() != track) return
        val now = SystemClock.elapsedRealtime()
        if (playbackRecovery.isAttemptDue(now, canRecoverPlayback(now), skipInitialDelay = true)) {
            launchPlaybackRecovery(now)
        }
    }

    /** One same-item restart when buffered audio or a READY clock has stopped reaching the sink. */
    internal fun reprepareStalledItem(track: TrackKey, positionMs: Long): Boolean {
        val revision = playRequestGeneration.current
        if (!hasActivePlaybackIntent() ||
            player.playbackSuppressionReason != Player.PLAYBACK_SUPPRESSION_REASON_NONE ||
            playingTrackKey() != track ||
            (lastLocalStallRepair == track && lastLocalStallRepairRevision == revision)
        ) return false
        if (!player.isPlaying && player.totalBufferedDuration < 2_000L) return false

        lastLocalStallRepair = track
        lastLocalStallRepairRevision = revision
        Log.i("PlaybackService", "Repreparing stalled media item at ${positionMs}ms")
        player.stop()
        player.seekTo(positionMs.coerceAtLeast(0L))
        player.prepare()
        return true
    }

    /**
     * v4.1.8：**卡顿观察循环的唯一入口**，随 Service 生命周期存在，条件只有一个 —— 服务活着。
     *
     * ## 为什么不能再用「buffering 才起循环」
     *
     * 旧实现（v4.0.x–v4.1.7）是 `if (!isActivelyBuffering()) return`。真机现场
     * （2026-11-22 19:45，PLC110 / Android 17，熄屏后台）是 `playbackState=STATE_READY`、
     * `isPlaying=true`、时钟停在 18396 ms 不动 —— 状态不是 BUFFERING ⇒ 循环从未启动 ⇒
     * logcat 里既没有 `Playback stalled` 也没有任何恢复动作，而 UI 那一侧
     * （`PlayerViewModel.onPlaybackStalled`）也就永远收不到回调。
     *
     * 所以循环改为**常驻**，把「该不该判卡顿」交给 [PlaybackStallDetector] 回答：
     * 它看播放意图、看时钟是否前进、看用户动作代数，**不看** `playbackState`。
     *
     * ## 频率
     *
     * 2 s 一次：判据阈值是 12 s，2 s 的采样粒度对判定的影响 ≤ 2 s；比 1 Hz 少一半唤醒，
     * 熄屏长听时这点差别是实打实的。诊断日志另外按 15 s 节流（见 [observeStall]）。
     */
    private fun startStallWatch() {
        stallJob?.cancel()
        stallJob = scope.launch {
            while (isActive) {
                observeStall()
                delay(STALL_TICK_MS)
            }
        }
    }

    /** Player events restart stall observation without spending a new retry window. */
    private fun restartStallObservation() {
        stallDetector.reset()
        playbackRecovery.resetObservation()
    }

    /** A stall can try a same-item repair before the later URL recovery kicks in. */
    private fun observeStall() {
        val nowMs = SystemClock.elapsedRealtime()
        val state = player.playbackState
        val suppression = player.playbackSuppressionReason
        val intent = hasActivePlaybackIntent() &&
            suppression == Player.PLAYBACK_SUPPRESSION_REASON_NONE
        val positionMs = player.currentPosition
        val bufferedMs = player.bufferedPosition
        val reading = stallDetector.observe(
            PlaybackStallDetector.Sample(
                nowMs = nowMs,
                positionMs = positionMs,
                bufferedMs = bufferedMs,
                buffering = state == Player.STATE_BUFFERING,
                playbackIntent = intent,
                actionGeneration = playRequestGeneration.current.toLong(),
            ),
        )
        if (!intent) rebufferLoop.reset()
        val looping = rebufferLoop.stalled(
            nowMs, positionMs, player.playbackParameters.speed,
            hasBufferedAudio = player.totalBufferedDuration >= 2_000L,
        )
        if (activeOfflineBrowseSelection() == null) {
            if (reading.stalled) {
                handlePlaybackStall(positionMs, bufferedMs, state)
            } else if (looping && !isRetryingBufferedLoad()) {
                // Only the bounded, same-source repair. Never re-resolve a URL on a state edge.
                playingTrackKey()?.let { track ->
                    if (reprepareStalledItem(track, positionMs)) {
                        Log.w("PlaybackService", "Repaired repeated buffering at position=$positionMs buffered=$bufferedMs")
                    }
                }
            }
        }
        val failedSource = failedPlayback?.takeIf { it.sourceRecovery != null }
        // Slow but advancing buffers are healthy. Neither the 12s repair nor the 15s URL
        // recovery may preempt the active load or mistake progress for a dead connection.
        val canRecover = !reading.advanced && canRecoverPlayback(nowMs)
        if (failedSource != null && !NetworkAvailability.isOnline(this)) {
            if (canRecover) launchPlaybackRecovery(nowMs, failedSource)
        } else if (playbackRecovery.isAttemptDue(
                nowMs, canRecover, skipInitialDelay = waitingForUncachedAudio || canRecover && canRefreshStream(nowMs),
            )
        ) {
            launchPlaybackRecovery(nowMs)
        }
        if (!intent) {
            // 暂停 / 空闲：不刷诊断（熄屏暂停时也不该每 15 s 唤醒一次），
            // 清零时刻是为了恢复播放后立刻能打一条「起点」样本。
            lastStallTickAtMs = 0L
            notifyPostsSinceTick = 0
            return
        }
        if (lastStallTickAtMs == 0L || nowMs - lastStallTickAtMs >= STALL_DIAG_INTERVAL_MS) {
            lastStallTickAtMs = nowMs
            Log.i(
                "PlaybackService",
                "tick state=${playbackStateName(state)} isPlaying=${player.isPlaying} " +
                    "position=$positionMs buffered=$bufferedMs " +
                    "suppression=${suppressionName(suppression)} " +
                    "stalledFor=${reading.stalledForMs} notify=$notifyPostsSinceTick" +
                    if (reading.stalledForMs >= PlaybackStallDetector.DEFAULT_STALL_MS) " STALLED" else "",
            )
            notifyPostsSinceTick = 0
        }
    }

    /**
     * 判出卡顿之后：**服务侧先自愈，UI 回调只作补充**（v4.1.8）。
     *
     * 现场之所以「切回前台就恢复」，正是因为唯一那条恢复路径挂在
     * `PlayerViewModel.onPlaybackStalled` 上（`PlayerViewModel.kt:858`，`onCleared` 置 null）：
     * UI 不在时回调为 null，服务自己什么也不做。现在的顺序是：
     *
     * 1. 同曲目就地恢复 [reprepareStalledItem]（`stop → seekTo(位置) → prepare`）——
     *    不重新取链、不换档，只重建音频输出链，代价最小；
     * 2. 就地恢复被跳过（本曲这个 revision 已经试过一次）时，才把回调交给 ViewModel
     *    走更重的「重新取链 + 从卡住位置续播」；
     * 3. 两条都不可用时至少留下日志 —— 下一次现场可归因。
     */
    private fun handlePlaybackStall(positionMs: Long, bufferedMs: Long, state: Int) {
        val track = playingTrackKey() ?: return
        // v4.1.15：loader 还在按 [PlaybackLoadPolicy] 重试时不要拆播放器 ——
        // `stop + prepare` 会做废整条重试链，把「等 30 s 网络回来自动续上」变成「重新取链」。
        val now = SystemClock.elapsedRealtime()
        if (loadRetry.shouldWait(now, state == Player.STATE_BUFFERING)) {
            // The detector reports only once per stall. Arm it again for a lost loader callback.
            stallDetector.reset()
            if (now - lastDeferredStallLogAtMs >= STALL_DIAG_INTERVAL_MS) {
                lastDeferredStallLogAtMs = now
                Log.i("PlaybackService", "stall deferred: loader retrying position=$positionMs buffered=$bufferedMs")
            }
            return
        }
        Log.w(
            "PlaybackService",
            "Playback stalled at ${positionMs}ms, buffering=${state == Player.STATE_BUFFERING}, buffered=$bufferedMs",
        )
        val startedAtMs = SystemClock.elapsedRealtime()
        val repaired = reprepareStalledItem(track, positionMs)
        if (repaired) {
            Log.i(
                "PlaybackService",
                "Stall self-repair started track=${track.source.key}:${track.id} position=$positionMs " +
                    "cost=${SystemClock.elapsedRealtime() - startedAtMs}ms",
            )
            return
        }
        val delegate = onPlaybackStalled
        Log.i(
            "PlaybackService",
            "Stall self-repair skipped track=${track.source.key}:${track.id} position=$positionMs " +
                "delegate=${if (delegate != null) "viewmodel" else "none"}",
        )
        delegate?.invoke(track, positionMs)
    }

    private fun playbackStateName(state: Int): String = when (state) {
        Player.STATE_IDLE -> "IDLE"
        Player.STATE_BUFFERING -> "BUFFERING"
        Player.STATE_READY -> "READY"
        Player.STATE_ENDED -> "ENDED"
        else -> "UNKNOWN($state)"
    }

    private fun suppressionName(reason: Int): String = when (reason) {
        Player.PLAYBACK_SUPPRESSION_REASON_NONE -> "NONE"
        Player.PLAYBACK_SUPPRESSION_REASON_TRANSIENT_AUDIO_FOCUS_LOSS -> "TRANSIENT_FOCUS_LOSS"
        Player.PLAYBACK_SUPPRESSION_REASON_UNSUITABLE_AUDIO_ROUTE -> "UNSUITABLE_ROUTE"
        Player.PLAYBACK_SUPPRESSION_REASON_UNSUITABLE_AUDIO_OUTPUT -> "UNSUITABLE_OUTPUT"
        Player.PLAYBACK_SUPPRESSION_REASON_SCRUBBING -> "SCRUBBING"
        else -> "OTHER($reason)"
    }

    private fun savePlaybackCheckpoint(positionMs: Long, durationMs: Long, explicit: Boolean = false) {
        if (player.playbackState == Player.STATE_IDLE || player.playbackState == Player.STATE_ENDED) return
        if (!checkpoint.record(positionMs, explicit)) return
        val track = playingTrackKey() ?: return
        PlaybackStateManager.saveSongPosition(this, track.id, positionMs, durationMs, serviceTrack = track)
    }

    private fun startProgressUpdates() {
        progressJob?.cancel()
        // 未在播放时不起循环：由 onIsPlayingChanged(true) 再启动。暂停态的位置更新
        // 走 onPositionDiscontinuity / seek 后的 publishProgressNow，不靠空转 ticker。
        if (!player.isPlaying) return
        progressJob = scope.launch {
            while (isActive && player.isPlaying) {
                val positionMs = player.currentPosition
                val durationMs = player.duration
                publishStreamBitrate(durationMs)
                savePlaybackCheckpoint(positionMs, durationMs)
                onProgressUpdate?.invoke(positionMs, durationMs)
                updatePlaybackState(durationMs)
                // v4.1.8：Live Update 的进度卡也走节流。它每 1% 变一次内容 ⇒ 按 4 分钟的歌
                // 算是每 2–3 秒一次 `notify()`；真机 OEM（ColorOS）每次重建都要重解析
                // 应用图标，实测被刷到 ~2.5 s 一条（见 [NotifyPace] 的 KDoc）。
                if (android.os.Build.VERSION.SDK_INT >= 36 &&
                    liveUpdatePace.decide(SystemClock.elapsedRealtime(), NotifyReason.CONTENT) ==
                    NotifyPace.Decision.Post
                ) {
                    updateLivePlayback(positionMs, durationMs)
                }
                // 桌面计时只更新变化的整数秒。行、字边界有单独的短期回调。
                pushWidgetUpdate(positionMs, durationMs)
                // 500 ms tick：歌词滚动/进度条精度感知不到差异，但把 UI 层 4Hz
                // 广播降到 2Hz，PlayerViewModel 的三个 StateFlow / SlimProgressBar
                // 每秒重绘次数直接减半，低端机主线程 snapshot 广播压力显著下降。
                delay(500)
            }
        }
    }

    private fun createNotificationChannel() {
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
     * [mediaLyricFrame]；`updatePlaybackState()`（2Hz）也一直在更新会话 metadata。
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
        val decision = LyricNotifyGate.decide(
            line = line,
            lastPostedLine = lastPostedLyricLine,
            nowMs = SystemClock.elapsedRealtime(),
            lastPostAtMs = lastLyricNotifyAt,
            serviceStarted = isServiceStarted,
        )
        when (decision) {
            LyricNotifyGate.Decision.Post -> {
                if (BuildConfig.DEBUG) probeGatePost++
                // v4.1.8：跨行重发是**内容类**更新，再套一层 5 s 的节流。
                // 真机实测（PLC110 / ColorOS）一行歌词约 2.5 s，直接重发会让系统通知
                // 每 2.5 s 重建一次（`OplusNotificationFixHelper` 每次都要重解析图标）。
                // 被限流的这一行**不丢**：按剩余时间补发，补发时取的是最新一行。
                when (val pace = notifyPace.decide(SystemClock.elapsedRealtime(), NotifyReason.CONTENT)) {
                    NotifyPace.Decision.Post -> {
                        lyricNotifyHandler.removeCallbacks(lyricNotifyRetry)
                        // Paused playback has no ticker: refresh session metadata with the same frame now.
                        runCatching { updatePlaybackState() }
                        updateNotify()
                        if (BuildConfig.DEBUG) {
                            Log.d(TAG_LYRIC_NOTIFY, "re-post on lyric line change: $line")
                        }
                    }

                    is NotifyPace.Decision.Defer -> {
                        if (BuildConfig.DEBUG) probeGateDefer++
                        lyricNotifyHandler.removeCallbacks(lyricNotifyRetry)
                        lyricNotifyHandler.postDelayed(lyricNotifyRetry, pace.retryInMs)
                    }
                }
            }

            is LyricNotifyGate.Decision.Defer -> {
                if (BuildConfig.DEBUG) probeGateDefer++
                lyricNotifyHandler.removeCallbacks(lyricNotifyRetry)
                lyricNotifyHandler.postDelayed(lyricNotifyRetry, decision.retryInMs)
            }

            LyricNotifyGate.Decision.SkipNotStarted -> if (BuildConfig.DEBUG) probeGateNotStarted++
            LyricNotifyGate.Decision.SkipSameLine -> if (BuildConfig.DEBUG) probeGateSame++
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
                " line=" + mediaLyricFrame.original +
                " lastAt=" + lastLyricNotifyAt +
                " gate[post=" + probeGatePost + " defer=" + probeGateDefer +
                " same=" + probeGateSame + " notStarted=" + probeGateNotStarted + "] " +
                "notifyBuilds=" + probeNotifyBuilds
        )
    }

    // The service may still exist after Android drops its media foreground type.
    // Check at handoffs, not on every lyric notification or progress tick.
    private fun reconcilePlaybackForeground() {
        if (isServiceStarted && foregroundServiceType and ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK == 0) {
            Log.i("PlaybackService", "Media foreground service was demoted")
            isServiceStarted = false
        }
    }

    private fun ensurePlaybackForeground(verifyNotification: Boolean = false) {
        reconcilePlaybackForeground()
        // Android 13 may retain MEDIA_PLAYBACK after stopForeground(REMOVE).
        // Inspect only at handoff or once during a slow restart, never on lyric or audio ticks.
        if (verifyNotification && isServiceStarted) {
            val active = runCatching {
                getSystemService(NotificationManager::class.java)?.activeNotifications
            }.getOrNull()
            if (active != null) {
                val primary = active.firstOrNull { it.id == 1 }?.notification
                if (primary == null || primary.flags and Notification.FLAG_FOREGROUND_SERVICE == 0) {
                    Log.i("PlaybackService", "Restoring missing foreground media notification")
                    isServiceStarted = false
                } else if (offersPause() &&
                    (postedPause != true || primary.actions?.getOrNull(1)?.actionIntent != postedToggle)
                ) {
                    // Android can keep an older action when it rate-limits notify().
                    updateNotify(restore = true)
                }
            }
        }
        if (!isServiceStarted) updateNotify()
    }

    private val notificationGate = PlaybackNotificationGate()
    private val retryCard = Runnable {
        if (instance === this && isServiceStarted) postPlaybackCard(restore = false)
    }

    private fun updateNotify(restore: Boolean = false) {
        postPlaybackCard(restore)
        // The launcher has its own clock and must also work without notifications.
        pushWidgetUpdate()
    }

    private fun postPlaybackCard(restore: Boolean) {
        try {
            val card = PlaybackNotificationGate.Card(
                mediaSongId, mediaSourceKey, offersPause(), hasActivePlaybackIntent(),
                mediaSession != null, currentMediaDisplay(), currentArtworkBitmap?.generationId,
                currentDominantColor,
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
            if (BuildConfig.DEBUG) probeNotifyBuilds++
            val n = buildNotification(card)
            if (!isServiceStarted) {
                startForeground(1, n)
                isServiceStarted = true
            } else {
                val manager = getSystemService(NotificationManager::class.java) ?: return
                manager.notify(1, n)
            }
            notifyPostsSinceTick++
            lastLyricNotifyAt = SystemClock.elapsedRealtime()
            notificationGate.didPost(card, lastLyricNotifyAt)
            lastPostedLyricLine = mediaLyricFrame.notificationKey
            postedPause = card.pause
            postedToggle = n.actions?.getOrNull(1)?.actionIntent
            if (android.os.Build.VERSION.SDK_INT >= 36) {
                liveUpdatePace.reset()
                liveUpdatePace.decide(lastLyricNotifyAt, NotifyReason.CONTENT)
                updateLivePlayback(player.currentPosition, player.duration)
            }
        } catch (e: Exception) {
            Log.e("PlaybackService", "Failed to update notification", e)
        }
    }

    private fun updateLivePlayback(positionMs: Long, durationMs: Long) {
        val track = playingTrackKey()
        if (track == null || !hasActivePlaybackIntent()) {
            LiveUpdateNotifier.cancel(this, LiveUpdateKind.PLAYBACK)
            return
        }
        val playback = (callbackOwner as? com.takahashirinta.ncrust.ui.viewmodel.PlayerViewModel)
            ?.takeIf { it.currentTrackKey == track }
        val strings = com.takahashirinta.ncrust.ui.i18n.stringsForCode(
            com.takahashirinta.ncrust.ui.i18n.currentLanguageCode(),
        )
        val level = playback?.currentPlaybackQualityLevel() ?: player.currentMediaItem?.localConfiguration
            ?.uri?.toString()?.let(OfflineKeys::keyOf)?.let(OfflineKeys::levelOf)
        val quality = strings.qualityOptions.getOrNull(QualityLadder.LEVELS.indexOf(level))
        val album = playback?.queue?.currentSong?.takeIf { QueueKeys.keyOf(it) == track }
            ?.album?.name?.takeIf(String::isNotBlank)
            ?: player.mediaMetadata.albumTitle?.toString()?.takeIf(String::isNotBlank)
        val elapsed = positionMs.coerceAtLeast(0L)
        LiveUpdateNotifier.post(
            this, LiveUpdateKind.PLAYBACK, track, mediaTitle,
            listOfNotNull(mediaArtist.takeIf(String::isNotBlank), quality).joinToString(" · "),
            percent = progressPercent(elapsed, durationMs),
            subText = album,
            elapsedMs = elapsed.takeIf { player.isPlaying && durationMs >= 120_000L && player.playbackParameters.speed == 1f },
        )
    }

    // Only bridge real lyric boundaries between existing 500 ms samples. Never wake the
    // service, drive its notification, or extrapolate through a stall for a home-screen widget.
    private var widgetLyrics: WidgetLyrics? = null
    private var widgetWakePending = false
    private var lastWidgetWakeMs = 0L
    private val widgetWake = Runnable {
        widgetWakePending = false
        lastWidgetWakeMs = SystemClock.uptimeMillis()
        if (screenInteractive.value) refreshPlaybackWidget()
    }

    private fun cancelWidgetWake() {
        if (widgetWakePending) lyricNotifyHandler.removeCallbacks(widgetWake)
        widgetWakePending = false
    }

    internal fun refreshPlaybackWidget() {
        if (instance !== this || !::player.isInitialized) return
        if (mediaSongId == null && pendingServiceRestart == null) return
        pushWidgetUpdate()
    }

    private fun pushWidgetUpdate(positionMs: Long = player.currentPosition, durationMs: Long = player.duration) {
        // 包一层 runCatching：桌面卡片是**次要消费者**，它出任何问题都不许影响播放。
        // 这不是洁癖 —— 本方法跑在 2Hz 的 tick 上，读的是 `player`（lateinit）与封面位图
        // 两条可能出状况的路径；通知那条通路本来就有同样的保护（updateNotify 里的
        // try/catch），卡片这条不该比它脆。
        runCatching {
            cancelWidgetWake()
            if (WidgetPresence.cached().isEmpty() && !WidgetPresence.shouldRefresh(SystemClock.elapsedRealtime() / 1000L)) {
                widgetLyrics = null
                return
            }
            val sampledAt = SystemClock.uptimeMillis()
            // SCREEN_OFF can trail the power transition by seconds. Suppress the
            // intervening word callbacks too, without changing audio offload policy.
            val widgetInteractive = screenInteractive.value && screenPower?.isInteractive != false
            // The saved selection has an identity even before a media item exists. Missing
            // artist metadata must not turn its cancellable wait into an empty launcher card.
            val track = mediaSongId?.let { TrackKey.of(mediaSourceKey, it) } ?: pendingServiceRestart?.track
            val playing = player.isPlaying
            val current = currentArtwork?.takeIf { it.url == currentArtworkUrl }
            var readLyrics = false
            val nextAt = NcrustWidgetProvider.push(
                context = this,
                songId = track?.id ?: -1L,
                title = mediaTitle,
                artist = mediaArtist,
                isPlaying = playing,
                showPause = offersPause(),
                positionMs = positionMs.coerceAtLeast(0L),
                durationMs = durationMs.coerceAtLeast(0L),
                artwork = current?.bitmap,
                accent = if (current != null && paletteUrl == current.url) currentDominantColor
                    else WidgetSnapshot.DEFAULT_ACCENT,
                trackTag = track?.tag,
                artworkTag = currentArtworkUrl,
                interactive = widgetInteractive,
            ) {
                val model = callbackOwner as? com.takahashirinta.ncrust.ui.viewmodel.PlayerViewModel
                if (widgetMode == WidgetSettings.OFF || track == null || model == null || track != model.currentTrackKey ||
                    track != playingTrackKey() || model.lyricsSongId.value != track.id
                ) return@push null
                val lines = model.lyrics.value
                if (lines.isEmpty()) return@push null
                val mode = model.lyricsWordAnimation.value
                val words = widgetMode == WidgetSettings.WORD ||
                    (widgetMode == WidgetSettings.FOLLOW && mode != LyricsWordAnimationMode.OFF)
                val soft = words && mode == LyricsWordAnimationMode.GRADIENT_SWEEP
                val timeline = widgetLyrics?.takeIf { it.lines === lines && it.wordsEnabled == words && it.soft == soft }
                    ?: WidgetLyrics(lines, words, soft).also { widgetLyrics = it }
                readLyrics = true
                timeline.at(positionMs, includeNext = widgetNextLine)
            }
            if (!readLyrics) widgetLyrics = null
            if (playing && widgetInteractive && nextAt != null) {
                WidgetLyrics.wakeDelay(nextAt, positionMs, player.playbackParameters.speed, sampledAt - lastWidgetWakeMs)?.let { delay ->
                    widgetWakePending = lyricNotifyHandler.postAtTime(widgetWake, sampledAt + delay)
                }
            }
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
     * ## 修法：通知由 [updateNotify] 单点管理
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
        if (startInForegroundRequired && !isServiceStarted) updateNotify()
    }

    override fun onBind(intent: Intent?): IBinder? {
        return super.onBind(intent)
    }

    override fun onDestroy() {
        settings.unregisterOnSharedPreferenceChangeListener(sessionSettingsListener)
        observeVisualizationVolume(false)
        com.takahashirinta.ncrust.audio.EqualizerController.release()
        Log.d("PlaybackService", "onDestroy")
        LiveUpdateNotifier.cancel(this, LiveUpdateKind.PLAYBACK)
        if (activePhoneServiceRestart() != null) onPlaybackInterrupted?.invoke()
        instance = null
        // The process and listening clock can outlive the service. release() may not
        // dispatch the final player events. Keep the saved resume intent intact.
        onIsPlayingChanged?.invoke(false)
        onBufferingChanged?.invoke(false)
        onPauseAvailable?.invoke(false)
        isServiceStarted = false
        progressJob?.cancel()
        stallJob?.cancel()
        // v2.0.2：丢掉挂着的歌词重试，别让一个已销毁的服务再收到回调
        lyricNotifyHandler.removeCallbacks(lyricNotifyRetry)
        lyricNotifyHandler.removeCallbacks(retryCard)
        cancelWidgetWake()
        widgetLyrics = null
        cancelArtworkIdleRelease()
        // Do NOT null the companion callbacks here — the ViewModel registers them once and
        // they must survive a service stop/restart cycle (e.g. stopSelf then play again).
        // ViewModel.onCleared() is responsible for clearing them when the ViewModel dies.
        currentArtwork = null
        resetTogetherPlaybackSpeed()
        mediaSession?.release()
        player.release()
        // R2：显式停掉 PCM 需求监听，避免已销毁的服务继续持有 snapshot observer。
        pcmDemandJob?.cancel()
        pcmDemandJob = null
        screenStateReceiver?.let { runCatching { unregisterReceiver(it) } }
        screenStateReceiver = null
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

    private fun dispatchCompletion() {
        val item = player.currentMediaItem ?: return
        val completion = PendingCompletion(playRequestGeneration.current, item)
        pendingCompletion = completion
        // Queue changes happen after Media3 leaves the listener.
        scope.launch {
            if (pendingCompletion !== completion) return@launch
            pendingCompletion = null
            if (isServiceStarted && ownsCompletion(completion)) onPlaybackEnded?.invoke()
        }
    }

    private fun ownsCompletion(completion: PendingCompletion): Boolean {
        val current = player.currentMediaItem ?: return false
        return activeOfflineBrowseSelection() == null && player.playWhenReady && player.playbackState == Player.STATE_ENDED &&
            playRequestGeneration.isCurrent(completion.revision) &&
            current.mediaId == completion.item.mediaId &&
            current.localConfiguration?.uri == completion.item.localConfiguration?.uri
    }

    private fun waitingForControllerSuccessor(): Boolean {
        if (!controllerOwnsQueue || !player.playWhenReady || player.playbackState != Player.STATE_ENDED) return false
        val current = player.currentMediaItemIndex
        val fill = pendingControllerFill
        if (fill?.upcoming != null && current < fill.upcomingInsertionIndex) return true
        return pendingControllerAppends.isNotEmpty() && savedControllerAppends(controllerTimeline()).any { it.index > current }
    }

    internal fun hasPendingAppSelection(): Boolean {
        val selection = pendingSelection ?: return false
        return playRequestGeneration.isCurrent(selection.revision) &&
            (selection.roomGeneration == null || TogetherSession.isCurrentFollow(selection.roomGeneration))
    }

    private fun hasPendingPlayback(): Boolean {
        if (waitingForControllerSuccessor() || activeOfflineBrowseSelection()?.playWhenReady == true) return true
        if (controllerOwnsQueue && player.playWhenReady && player.playbackState == Player.STATE_ENDED &&
            pendingControllerAppends.isNotEmpty()
        ) {
            val slots = controllerAppendSlots()
            if (pendingControllerAppends.any { (controllerAppendIndex(it, slots) ?: -1) > player.currentMediaItemIndex }) return true
        }
        if (hasPendingAppSelection()) return true
        return onPlaybackEnded != null && pendingCompletion?.let(::ownsCompletion) == true
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        if (hasActivePlaybackIntent() || hasPendingAppSelection() || waitingForServiceRestart()) {
            ensurePlaybackForeground(verifyNotification = true)
            if (isServiceStarted) {
                Log.i("PlaybackService", "Activity task removed, retaining active media playback")
                return
            }
        }
        if (isServiceStarted && (hasPendingPlayback() || playbackTransitionJob?.isActive == true)) {
            Log.i("PlaybackService", "Activity task removed during a playback transition")
            return
        }
        if (isServiceStarted && canRecoverPlayback(SystemClock.elapsedRealtime()) && recoveryTrack() != null) {
            Log.i("PlaybackService", "Activity task removed during a playback recovery")
            return
        }
        Log.d("PlaybackService", "onTaskRemoved")
        PlaybackStateManager.saveServiceResumeIntent(this, false)
        isServiceStarted = false
        // 卡顿循环随 Service 销毁一起停（onDestroy 里还会 cancel 一次 scope）；
        // 保留播放（上面的早退分支）时**不能**停它 —— 后台熄屏正是它唯一的战场。
        stopForeground(STOP_FOREGROUND_REMOVE)
        LiveUpdateNotifier.cancel(this, LiveUpdateKind.PLAYBACK)
        mediaTitle = "Arris"
        mediaArtist = ""
        mediaSongId = null
        pendingSelection = null
        pendingCompletion = null
        resetPlaybackRecovery()
        clearPendingNext()
        clearCurrentArtwork()
        stopSelf()
        super.onTaskRemoved(rootIntent)
    }
}
