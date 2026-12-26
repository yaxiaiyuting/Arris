/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * 修改说明（Bug1「音质切换」）：
 *   - A：新增 onQualityPreferenceChanged()，设置页改音质后若正在播放且生效档位确实变化，
 *        立即按新档位对当前歌重新取链播放（不再等到下一首才生效）。
 *   - B：新增 preferredQualityIndex（偏好档位）与 qualityDowngraded（降级标记），
 *        与 currentQualityIndex（服务端实际返回档位）区分，供播放器 UI 提示"已降级"。
 *   - 抽出 effectivePreferredLevel()，统一设置页/播放路径的档位读取。 */

package com.takahashirinta.ncrust.ui.viewmodel

import android.app.Application
import android.content.Context
import android.content.Intent
import android.content.SharedPreferences
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.util.Log
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.takahashirinta.ncrust.account.EntitlementReason
import com.takahashirinta.ncrust.account.PlaybackEntitlement
import com.takahashirinta.ncrust.account.PlaybackNotice
import com.takahashirinta.ncrust.account.PlaybackNoticeTracker
import com.takahashirinta.ncrust.account.SessionMonitor
import com.takahashirinta.ncrust.account.SessionState
import com.takahashirinta.ncrust.account.TrialPlaybackSetting
import com.takahashirinta.ncrust.account.classifyPlayback
import com.takahashirinta.ncrust.account.trialSeconds
import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.auth.NeteaseSessionChangedException
import com.takahashirinta.ncrust.listen.TogetherSession
import com.takahashirinta.ncrust.cache.OfflineCacheDownload
import com.takahashirinta.ncrust.cache.OfflineContent
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.cache.OfflineUrlStore
import com.takahashirinta.ncrust.cache.CachedSeek
import com.takahashirinta.ncrust.cache.offlineContent
import com.takahashirinta.ncrust.network.NetworkAvailability
import com.takahashirinta.ncrust.player.QualityAssessment
import com.takahashirinta.ncrust.player.QualityAccessEvidence
import com.takahashirinta.ncrust.player.QualityLadder
import com.takahashirinta.ncrust.player.QualityStatus
import com.takahashirinta.ncrust.lyric.AmllTtmlClient
import com.takahashirinta.ncrust.lyric.CachedLyrics
import com.takahashirinta.ncrust.lyric.LrcLine
import com.takahashirinta.ncrust.lyric.LrcParser
import com.takahashirinta.ncrust.lyric.YrcParser
import com.takahashirinta.ncrust.lyric.LyricCandidate
import com.takahashirinta.ncrust.lyric.LyricLoadCoordinator
import com.takahashirinta.ncrust.lyric.LyricSourceChain
import com.takahashirinta.ncrust.lyric.LyricSourceKind
import com.takahashirinta.ncrust.lyric.LyricSourcePrefs
import com.takahashirinta.ncrust.lyric.LyricTrack
import com.takahashirinta.ncrust.lyric.LyricTrackMerge
import com.takahashirinta.ncrust.lyric.LyricTracks
import com.takahashirinta.ncrust.lyric.cacheTag
import com.takahashirinta.ncrust.lyric.LyricsCache
import com.takahashirinta.ncrust.lyric.LyricsDisplayPrefs
import com.takahashirinta.ncrust.lyric.LyricsSweepQuality
import com.takahashirinta.ncrust.lyric.LyricsWordAnimationMode
import com.takahashirinta.ncrust.lyric.NeteaseLyricReads
import com.takahashirinta.ncrust.lyric.TtmlDoc
import com.takahashirinta.ncrust.lyric.TtmlParser
import com.takahashirinta.ncrust.bili.BiliAuthStore
import com.takahashirinta.ncrust.bili.BiliSourceProvider
import com.takahashirinta.ncrust.network.AppForegroundTracker
import com.takahashirinta.ncrust.network.BoundedParallel
import com.takahashirinta.ncrust.network.ConnectionWarmup
import com.takahashirinta.ncrust.network.RetrofitClient
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.network.SongPrivilege
import com.takahashirinta.ncrust.qq.QqApi
import com.takahashirinta.ncrust.qq.QqAuthStore
import com.takahashirinta.ncrust.qq.QqLyricAlignment
import com.takahashirinta.ncrust.source.MusicSource
import com.takahashirinta.ncrust.source.SourceIds
import com.takahashirinta.ncrust.source.SourceRouter
import com.takahashirinta.ncrust.source.TrackKey
import com.takahashirinta.ncrust.warmup.ListPrefetch
import com.takahashirinta.ncrust.source.isResolvable
import com.takahashirinta.ncrust.source.playbackAccountRevision
import com.takahashirinta.ncrust.source.songRefOf
import com.takahashirinta.ncrust.player.AutoSkipGuard
import com.takahashirinta.ncrust.player.FailureKind
import com.takahashirinta.ncrust.player.GuardAction
import com.takahashirinta.ncrust.player.MediaLyricFrame
import com.takahashirinta.ncrust.player.MediaLyricOptions
import com.takahashirinta.ncrust.player.MediaLyricTrack
import com.takahashirinta.ncrust.player.NetworkWaitBackoff
import com.takahashirinta.ncrust.player.PlayOrigin
import com.takahashirinta.ncrust.player.PlaybackFailure
import com.takahashirinta.ncrust.player.PlaybackService
import com.takahashirinta.ncrust.player.PlaybackTransportRefresh
import com.takahashirinta.ncrust.player.QualityCeilingMemory
import com.takahashirinta.ncrust.player.QualityRetryGuard
import com.takahashirinta.ncrust.player.SourceFallbackHintGate
import com.takahashirinta.ncrust.player.classifyFailure
import com.takahashirinta.ncrust.player.ResolveFailure
import com.takahashirinta.ncrust.player.ResolveFailureAction
import com.takahashirinta.ncrust.player.ResolveFailureKind
import com.takahashirinta.ncrust.player.ResolveOutcome
import com.takahashirinta.ncrust.player.UrlRetryGate
import com.takahashirinta.ncrust.player.maySkipOnUrlFailure
import com.takahashirinta.ncrust.player.resolveFailureAction
import com.takahashirinta.ncrust.player.resolveFailureTextFor
import com.takahashirinta.ncrust.player.PlaybackStateManager
import com.takahashirinta.ncrust.player.PlaybackCommands
import com.takahashirinta.ncrust.player.matchesPlaybackFileVariant
import com.takahashirinta.ncrust.player.PlaybackQueueController
import com.takahashirinta.ncrust.player.songParams
import com.takahashirinta.ncrust.stats.StatsRecorder
import com.takahashirinta.ncrust.player.PreloadCacheEntry
import com.takahashirinta.ncrust.player.PreloadCachePolicy
import com.takahashirinta.ncrust.player.PlayReporter
import com.takahashirinta.ncrust.player.SongUrlFetcher
import com.takahashirinta.ncrust.qq.QqProbeCounters
import com.takahashirinta.ncrust.player.SongUrlResult
import com.takahashirinta.ncrust.formatDuration
import com.takahashirinta.ncrust.ui.i18n.getSavedLanguageCode
import com.takahashirinta.ncrust.ui.i18n.stringsForCode
import android.widget.Toast
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.updateAndGet
import com.takahashirinta.ncrust.ui.theme.CoverThemeColors

class PlayerViewModel internal constructor(application: Application) : AndroidViewModel(application) {
    val isPlaying = MutableStateFlow(false)
    // Playback intent can remain active through a URL lookup or many short rebuffers.
    internal val showPause = MutableStateFlow(false)
    val currentPosition = MutableStateFlow(0L)
    val duration = MutableStateFlow(0L)
    val progress = MutableStateFlow(0f)
    val lyrics = MutableStateFlow<List<LrcLine>>(emptyList())
    // 当前 lyrics 内容所属的歌曲 id：-1 = 尚无(切歌后旧歌词只是渐隐过渡, 不算就绪)。
    // 让 UI 的 "lyricsReady" 判断基于"歌词属于当前歌", 而非"有没有歌词数组"——
    // 否则切歌后旧歌词残留会被误判为就绪, 把无歌词的新歌切回歌词视图显示旧歌词。
    val lyricsSongId = MutableStateFlow(-1L)
    // 外文歌词的译文(tlyric),Spotify 式渲染在原句下方。
    val translatedLyrics = MutableStateFlow<List<LrcLine>>(emptyList())
    /**
     * v1.9.2：音译轨（罗马音 / 粤拼），与 [translatedLyrics] 同构的行级轨道，来源可以是 TTML 的
     * `x-roman`，也可以是 ncm 的 `romalrc`，缺口按文本逐行回退（见 [LyricTrackMerge]）。
     *
     * **本版没有 UI 消费者**：v1.9.0/v1.9.1 从来没有渲染过音译（TtmlDoc.romans 无引用、
     * ncm romalrc 也没解析），要显示它必须给 LyricsView / NcrustLyricsPanel 加一个副文本槽，
     * 而「渲染层 diff 必须为空」是本版的硬约束。所以这里先把**数据层**做完整并单测覆盖，
     * 渲染接线留给解禁渲染层的版本（届时 LyricsView 只需多收一个参数）。
     */
    val romanizedLyrics = MutableStateFlow<List<LrcLine>>(emptyList())
    // 歌词是否仍在加载中(网络往返未返回)。UI 用它区分「真的没歌词」与「还没加载出来」:
    // 加载中或成功为空 → 全屏默认大封面、歌词按钮置灰;加载出非空 → 自动切回歌词视图。
    val lyricsLoading = MutableStateFlow(false)
    // 服务端明确答复"这首歌没有歌词"(code==200 且 lrc 为空)的歌曲 id。
    // 与「请求失败 / 尚未加载」严格区分：失败时保持 -1，歌词按钮仍可点（触发重试），
    // 避免一次网络抖动就把按钮永久置灰、必须切歌才能恢复。
    val lyricsNoContentSongId = MutableStateFlow(-1L)
    // 设置页开关:是否显示歌词翻译。默认开——外文歌直接看到双语,中文歌 tlyric 为空不受影响。
    val showLyricsTranslation = MutableStateFlow(true)

    /**
     * v1.9.3：是否显示音译轨（罗马音 / 粤拼）。**默认关**。
     *
     * 默认关是刻意的：音译数据（[romanizedLyrics]）是 v1.9.2 才进缓存的新资产，老用户升级后
     * 不该因为「服务端刚好有这份数据」就凭空多出一行小字。打开后渲染层按 timeMs 逐行配对，
     * 缺音译的行、空白行、与原文逐字相同的行都不显示（规则见 [com.takahashirinta.ncrust.lyric.LyricSubtitleText]）。
     *
     * 它只控制**显示**：与歌词源、缓存、请求全都无关，切换即时生效且不重取歌词。
     */
    val showLyricsRomanization = MutableStateFlow(false)

    /**
     * v2.0.0 · T4：动态字号（实验性，默认**关**）。只改每一句的 fontSize/lineHeight 倍率，
     * 与歌词源、缓存、请求全都无关；关掉时渲染路径与 v1.9.3 逐字节一致。
     */
    val showDynamicLyricFont = MutableStateFlow(false)
    // v1.5.1 · D：上一次推给媒体面板的歌词行（去重用，避免 2Hz 采样反复写同一个值）。
    val mediaLyricOptions = MutableStateFlow(MediaLyricOptions())

    // v1.5.1 · E：字号落盘防抖窗口 —— A-/A+ 连点时只写最后一次。
    private val FONT_SCALE_WRITE_DEBOUNCE_MS = 150L
    // 设置页开关:逐字歌词(v1.5.0 · B，v1.5.1 · A 起是三模式)。默认「渐变扫过」——
    // 只在歌曲真的带 yrc 逐字数据时才有区别，没有逐字数据的歌行为与关掉完全一致。
    // 取值见 LyricsWordAnimationMode（0 渐变扫过 / 1 逐字硬切 / 2 关闭逐字）。
    val lyricsWordAnimation = MutableStateFlow(LyricsWordAnimationMode.GRADIENT_SWEEP)

    // v1.5.2：逐字扫过的绘制质量（0 自动 / 1 高级软边 / 2 兼容硬边）。默认「自动」——
    // 按设备是否 low-RAM 决定；两种画法的**光标位置算法完全相同**，所以切到兼容档只是
    // 少了渐变带的柔化，不会退回 v1.5.1 那种按词跳变。取值见 LyricsSweepQuality。
    val lyricsSweepQuality = MutableStateFlow(LyricsSweepQuality.AUTO)

    /**
     * v1.5.1 · D：是否把当前歌词行送进系统媒体面板（通知栏 / 锁屏 / 车机）。
     *
     * **默认关**：Android 13+ 的媒体面板第二行只认 ARTIST，开启后 ARTIST 会变成
     * 「艺人 · 歌词行」，这是对既有语义的改写 —— 只有用户明确打开才做。
     */
    val lyricsInMediaSession = MutableStateFlow(false)

    /**
     * v1.9.0：AMLL TTML 歌词源总开关（默认开）。关掉 = 一个 TTML 请求都不发，
     * 既有 LRC / yrc 路径原样保留，等价于 v1.8.1 的行为。
     */
    val lyricsTtmlEnabled = MutableStateFlow(true)

    /**
     * v1.9.0：TTML 与 ncm 歌词都可用时是否优先用 TTML（默认开）。
     * 只在 [lyricsTtmlEnabled] 开着时有意义 —— 关掉 TTML 时它不影响任何结果。
     */
    val lyricsTtmlFirst = MutableStateFlow(true)

    /**
     * v1.5.1 · E：歌词字号倍率（0.7~1.5，默认 1.0）。设置页与歌词界面的 A- / A+ 共用它，
     * 变更立即生效（StateFlow → 面板重组），落盘做 150ms 防抖（连续点按只写一次磁盘）。
     */
    val lyricsFontScale = MutableStateFlow(LyricsDisplayPrefs.FONT_SCALE_DEFAULT)
    private var fontScaleWriteJob: kotlinx.coroutines.Job? = null

    val isBuffering = MutableStateFlow(false)
    // Checked on the player thread. Each track enters the preload window once.
    private var needsPreload = false

    val currentSongId = MutableStateFlow<Long?>(null)
    val currentSongName = MutableStateFlow<String?>(null)
    val currentSongArtist = MutableStateFlow<String?>(null)
    val currentSongArtwork = MutableStateFlow<String?>(null)

    /**
     * 当前歌曲的**音源身份**（v2.1.0 · C；v2.1.5 收成一个不可变值）。
     *
     * v2.1.4 及更早这里是三个并列的 `var`，而且**只有 `playSong()` 会写它们** ——
     * 无缝预载的自动接续（`preloadNextSong` → `onMediaItemTransition` → `onSongTransitioned`）
     * 只更新了 `currentSongId`，三个音源字段全部留在上一首的取值上。
     * 于是跨源自动接续之后，取词仍然按**上一首的音源**路由 ——
     * 用户看到「音频已经是 ncm，歌词还是 QQ 那首」。
     *
     * 现在只有一个写入点（本字段），三个旧名字退化成**只读派生值**：
     * 想改音源就必须改身份，结构上不可能再出现「id 换了、音源没换」的半更新状态。
     */
    private var currentTrack: TrackKey? = null
        set(value) {
            if (field != value) {
                lastVerdictResult = null
                lastQualityDenial = null
            }
            field = value
            currentSource.value = value?.source ?: MusicSource.NETEASE
        }

    private val currentSongSourceKey: String? get() = currentTrack?.source?.key
    private val currentSongSourceId: String? get() = currentTrack?.sourceId
    private val currentSongMediaId: String? get() = currentTrack?.mediaId

    /** 当前歌曲的音源（UI 用它画音源标识）。 */
    val currentSource = MutableStateFlow(MusicSource.NETEASE)

    internal val queue = PlaybackQueueController(application, this, viewModelScope)
    private var playJob: Job? = null
    private var preloadJob: Job? = null

    // 防止同一首歌重复上报播放行为。
    private var lastReportedSongId = -1L
    private val listeningClock = com.takahashirinta.ncrust.player.ListeningClock(android.os.SystemClock::elapsedRealtime)
    // 同理防止同一首歌重复上报「开始播放」（startplay）。
    private var lastStartReportedSongId = -1L

    /** B4：本次起播的续播位置（0 = 从 0 分 0 秒开始）。 */
    val resumedFromMs = MutableStateFlow(0L)

    /**
     * 开播请求的**代际闸门**（v3.3.2 · P0，见 [PlayRequestGate]）。
     *
     * 旧写法是一个裸计数器，判据本身没问题，问题在**丢弃是静默的**：取链/预载回来发现
     * 代际已前进就直接 `return`，既不报错也不重发，日志里一个字都没有。于是
     * 「点其他歌不切换」这类报告无法与「点击根本没到达播放链」区分开 —— 见 [PlayRequestGate]。
     */
    private val playGate = com.takahashirinta.ncrust.player.playRequestGeneration

    private data class RetryRequest(
        val track: TrackKey, val revision: Int, val title: String, val artist: String,
        val artwork: String, val positionMs: Long, val privilege: SongPrivilege?,
        val roomGeneration: Long? = null, val startPlaying: Boolean = true,
        val resumeFileVariant: String? = null,
        val serviceRecoveryDeadlineMs: Long? = null,
    )
    private var latestRetryRequest: RetryRequest? = null

    private fun RetryRequest.stillOwnsRoom(): Boolean = roomGeneration == null ||
        com.takahashirinta.ncrust.listen.TogetherSession.isCurrentFollow(roomGeneration)

    private val playbackRetries = com.takahashirinta.ncrust.player.PlaybackRetryScheduler<RetryRequest>(
        viewModelScope, { it.track == currentTrack && playGate.isCurrent(it.revision) && it.stillOwnsRoom() },
    )

    private fun schedulePlaybackRetry(songId: Long, level: String, delayMs: Long, qualityRetry: Boolean = false) {
        val owner = currentTrack?.takeIf { it.id == songId } ?: return
        val request = latestRetryRequest?.takeIf { it.track == owner && playGate.isCurrent(it.revision) }
            ?: if (currentSongId.value == songId) RetryRequest(owner, playGate.current, currentSongName.value.orEmpty(),
                currentSongArtist.value.orEmpty(), currentSongArtwork.value.orEmpty(), currentPosition.value, lastSongPrivilege)
            else return
        val checkpoint = PlaybackService.instance?.failedFileCheckpoint(owner)
        val retry = when {
            checkpoint != null -> request.copy(positionMs = checkpoint.first, resumeFileVariant = checkpoint.second)
            qualityRetry -> request.copy(positionMs = currentPosition.value)
            else -> request
        }
        if (checkpoint != null) latestRetryRequest = retry
        playbackRetries.schedule(retry, delayMs) { saved ->
            if (qualityRetry) qualityRetryGuard.onRetryStarted(System.currentTimeMillis())
            playSong(saved.track.id, saved.title, saved.artist, saved.artwork, level,
                saved.track.source.key, saved.track.sourceId, saved.track.mediaId,
                saved.positionMs, PlayOrigin.QUALITY_RETRY, saved.privilege,
                roomGeneration = saved.roomGeneration, startPlaying = saved.startPlaying, resumeFileVariant = saved.resumeFileVariant,
                serviceRecoveryDeadlineMs = saved.serviceRecoveryDeadlineMs)
        }
    }

    private val networkObserver = com.takahashirinta.ncrust.network.DefaultNetworkObserver(application)
    private val recovery = com.takahashirinta.ncrust.player.PlaybackRecoveryGate(
        networkObserver.snapshot().also(PlaybackTransportRefresh::rememberInitialRoute),
    )

    /**
     * v4.1.7 · P0：网络型失败的等待退避（见 [NetworkWaitBackoff] 的 KDoc 与真机日志）。
     *
     * 与 [urlRetryGate] 的分工是**按失败性质**分的，不是按调用点：
     *  - `urlRetryGate`：**结构性/一次性**失败（这条链取不到、档位没有权限）—— 定额 2 次、3 秒间隔，
     *    用完就停，因为再试也是同一个结果；
     *  - `networkWait`：**环境型**失败（DNS 解析不了、连接被掐、读流超时）—— 没有次数上限、
     *    按 2s→30s 退避一直等，只有等满 10 分钟才停。熄屏后 Wi-Fi 省电/Doze 掐网属于这一类。
     */
    private val networkWait = com.takahashirinta.ncrust.player.NetworkWaitBackoff()

    private suspend fun refreshPlaybackNetwork() = PlaybackTransportRefresh.refresh(networkObserver)

    /** No retry can survive a pause or a newer selection, including a default-route change. */
    private fun recoverCurrentRequest(networkRefreshed: Boolean, stalledPositionMs: Long? = null) {
        val service = PlaybackService.instance
        if (service?.waitingForControllerSelection == true || stalledPositionMs == null && service?.ownsControllerPlayback == true) return
        val saved = latestRetryRequest?.takeIf {
            recovery.needsRecovery(isBuffering.value || stalledPositionMs != null) &&
                it.track == currentTrack && playGate.isCurrent(it.revision) && it.stillOwnsRoom()
        } ?: return
        // A delayed network callback may run after a fresh load has already begun retrying.
        // Leave that load in charge until it succeeds or reports a real failure.
        if (stalledPositionMs == null && !recovery.resolving && !recovery.waiting &&
            (service?.isActivelyBuffering() != true || service.isRetryingBufferedLoad())
        ) return
        if (stalledPositionMs != null &&
            service?.reprepareStalledItem(saved.track, stalledPositionMs) == true
        ) return
        if (!NetworkAvailability.isOnline(getApplication())) return
        if (networkRefreshed) {
            urlRetryGate.onUserAction()
            // v4.1.7：新路由 = 新机会，不等退避（旧实现在这里也要等满 3 秒定额间隔）。
            networkWait.reset()
        }
        if (!urlRetryGate.requestRetry(android.os.SystemClock.elapsedRealtime())) {
            recovery.failed(true)
            isBuffering.value = false
            stopForQualityFailure(saved.track.id, "缓冲恢复次数已用尽")
            return
        }
        val position = stalledPositionMs ?: if (recovery.resolving || recovery.waiting) {
            saved.positionMs
        } else {
            currentPosition.value
        }
        preloadCache.remove(saved.track)
        if (!networkRefreshed) {
            SongUrlFetcher.onNetworkRouteChanged()
            RetrofitClient.evictConnections()
        }
        playSong(saved.track.id, saved.title, saved.artist, saved.artwork, lastRequestedLevel,
            saved.track.source.key, saved.track.sourceId, saved.track.mediaId,
            position, PlayOrigin.QUALITY_RETRY, saved.privilege,
            roomGeneration = saved.roomGeneration, startPlaying = saved.startPlaying, resumeFileVariant = saved.resumeFileVariant,
            serviceRecoveryDeadlineMs = saved.serviceRecoveryDeadlineMs)
    }

    private fun submitResolvedPlayback(intent: Intent, startPlaying: Boolean) {
        if (PlaybackService.instance?.submitResolvedPlayback(intent) != true) {
            getApplication<Application>().startForegroundService(intent)
        }
        val revision = intent.getIntExtra("playRevision", -1)
        if (!playGate.isCurrent(revision)) return
        val request = latestRetryRequest
        if (request?.revision == revision && request.serviceRecoveryDeadlineMs != null) {
            latestRetryRequest = request.copy(serviceRecoveryDeadlineMs = null)
        }
        showPause.value = startPlaying
    }

    private fun invalidatePlaybackIntent() {
        showPause.value = false
        recovery.cancel()
        networkWait.reset()
        isBuffering.value = false
        playbackRetries.cancel()
        playGate.next()
        playJob?.cancel()
    }

    /** Claim playback intent at the user action, before loading a remote list. */
    fun beginUserPlayIntent(): Int {
        revokeServiceResumeForNewSelection()
        invalidatePlaybackIntent()
        invalidatePreload()
        return playGate.current
    }

    private fun revokeServiceResumeForNewSelection() {
        PlaybackService.instance?.deferServiceResumeForAppSelection()
        PlaybackStateManager.revokeServiceResumeIntents(getApplication())
    }

    companion object {
        /**
         * 音质档位（低 → 高）。索引与 i18n qualityOptions 顺序、以及 eapi level 取值一一对应；
         * 索引越大音质越高，因此「实际索引 < 偏好索引」表示可能被降级（A3 起改用实际文件参数判定）。
         * A2 起档位表由 QualityLadder 提供，并新增 jymaster（超清母带）。
         */
        val QUALITY_LEVELS = QualityLadder.LEVELS

    }

    /** 服务端**实际**返回的档位索引（可能因设备解码能力 / 会员权限 / 版权低于偏好）。 */
    val currentQualityIndex = MutableStateFlow(3)

    /** 用户**偏好**档位索引（由设置页 wifi / mobile 偏好 + 当前网络决定）。 */
    val preferredQualityIndex = MutableStateFlow(3)

    /**
     * 音质状态（A3）。不再用「level 字符串的档位序号」判断降级 —— 实测存在标签写 lossless、
     * 实际文件是 Hi-Res 的情况，也存在请求杜比拿到 jyeffect（不同容器）的情况。
     * 判定统一走 QualityAssessment：按实际文件参数（br/type）+ 该曲档位上限给结论。
     */
    val qualityStatus = MutableStateFlow(QualityStatus.NORMAL)

    /**
     * 当前**实际在播文件**的码率（bit/s）；`0` = 拿不到（不是「零码率」）。
     *
     * 与 [qualityStatus] 走**同一条链路**：有值的那次写入在 [applyQualityVerdict] 里，
     * 就在档位判定的同一个函数内。理由是这两个值本来就是同一次取链结果的两个字段 ——
     * 档位由 `br`/`type` 推出来，码率就是那个 `br`。另起一条写路径必然漂移：
     * 换歌、预载接管、降级重试、离线兜底四处都得各写一遍，漏一处就是「显示上一首的码率」。
     *
     * 另外两处写入是**复位为 0**（不是给值）：`playSong` 开头「先复位、等取链结论」那一段，
     * 以及 [stopForQualityFailure]（整条链放弃、已无文件在播）。两处都与相邻的
     * `qualityStatus.value = …` 成对出现，读的时候一起看。
     *
     * 拿不到的情形（如实留 0，UI 侧由 `QualityAssessment.bitrateLabel` 决定不显示）：
     * 接口与实际音频轨道、缓存文件长度都无法提供信息时。
     */
    val currentBitrate = MutableStateFlow(0L)

    // ---------- 账号权益（试听 / 音质封顶 / 不可播） ----------
    // 当前歌是"45 秒试听片段"：迷你条与全屏播放器的音质徽标改显示「试听」，
    // 且**不上报完整播放**（否则试听也算收听，污染推荐）。
    val currentIsTrial = MutableStateFlow(false)
    private var currentContentKnown = false

    private val _notice = MutableStateFlow<PlaybackNotice?>(null)

    /** 一次性提示（Toast），由界面渲染成对应语言并调用 [clearNotice]。 */
    val notice: StateFlow<PlaybackNotice?> = _notice.asStateFlow()

    // 提示的去重/合并规则（每首试听一次、每进程封顶一次、连续跳过合并）。
    private val noticeTracker = PlaybackNoticeTracker()

    // 当前歌的歌曲详情 privilege：降档重试 / 换档重播会重新取链，判定要用同一份权益信息。
    private var lastSongPrivilege: SongPrivilege? = null
    private val privilegeBySongId = java.util.concurrent.ConcurrentHashMap<Long, SongPrivilege>()

    /**
     * B2-C：跟随封面时的原始主题色（ARGB）。由 PlaybackService 的 Palette 结果静态回调推送，
     * null = 无封面 / 提取失败 → UI 回落预设色。饱和度压制与亮度锚定在 UI 侧按当前明暗处理
     * （同一张封面在深色/浅色下锚定区间不同，不能只按 URL 缓存处理结果）。
     */
    val coverAccentRgb = MutableStateFlow<Int?>(null)

    /**
     * v2.5.0 · A（色调）：封面取色的**多角色调色板**（深/浅两套一起给），
     * null = 无封面 / 灰度封面 / 提取失败 → UI 回落预设主题。
     *
     * 与 [coverAccentRgb] 是两条独立通路（后者走 `androidx.palette`、服务通知栏着色）：
     * 这一条走新增的 HCT 通路、服务界面主题。两条都在后台线程算完才推过来，
     * **UI 侧不需要再做任何颜色计算**（这正是"切深浅色立即正确"的前提 ——
     * 两套变体已经算好，切模式只是换一次字段读取）。
     */
    val coverTheme = MutableStateFlow<CoverThemeColors?>(null)

    private val qualityApiLevels = QUALITY_LEVELS

    /** 本次播放**请求**的档位；与 lastPlayedLevel（实际拿到）区分，用于判断偏好是否真的变了。 */
    private var lastRequestedLevel = ""

    // 播放出错(如设备解码不了 24-bit FLAC / 高采样率)时自动降档重试的阶梯。
    // 每出错一次降一档,到 standard 仍失败才跳歌:保证「有声音,或跳歌」,绝不静默卡住。
    //
    // v2.2.1 · P0：**阶梯本身没变，变的是谁能走几步**。
    // 旧实现让失败处理沿这条 8 档阶梯一路走到底，而实测（PCL110 / QQ《One Last Kiss》）
    // 走到底是这样的：dolby(Q001=6 声道 FLAC) 把 AudioSink 打坏 → 之后**每一档**都失败
    // → 8 次 setMediaItem/play = 8 次抢音频焦点 → 跳歌 → 下一首继续。
    // 现在由 [qualityRetryGuard] 限成最多 3 次、单调降档、且两次之间至少隔 10s。
    private val qualityRetryLadder = listOf(
        "jymaster", "dolby", "jyeffect", "hires", "lossless", "exhigh", "higher", "standard",
    )

    /** v2.2.1 · P0：降档重试熔断（单调 + 去重 + 上限 + 节流）。纯逻辑，见 PlaybackGuard.kt。 */
    private val qualityRetryGuard = QualityRetryGuard()

    /**
     * v2.2.1 · P0：本曲实测能拿到的最高档位（降级状态持久化）。
     *
     * 用户报障的一半是「重进页面又触发升级」：自动接续 / 预载每次都拿全局偏好去请求，
     * 而权益是按曲的。这里把「这首歌实际只能到哪一档」记下来（24h TTL），
     * **只约束自动路径** —— 用户手动切档位一律照请求走，并清掉该曲上限。
     */
    private val qualityCeiling = QualityCeilingMemory()

    /** v2.2.1 · P0：自动跳歌熔断（连续 5 次即停）。纯逻辑，见 PlaybackGuard.kt。 */
    private val autoSkipGuard = AutoSkipGuard()

    /**
     * v2.3.0 · C：「此源无版权，可切另一源」提示的节流闸（20s 一条）。
     *
     * 提示挂在「取链彻底失败 ⇒ 即将自动跳歌」这条**本来就会连续触发**的路径上，
     * 所以它自己必须也有界 —— 否则一段整体下架的歌单会连着弹 5 条提示。
     * 判定是纯逻辑（[SourceFallbackHintGate]），由 JVM 单测钉住。
     */
    private val sourceFallbackHintGate = SourceFallbackHintGate()

    /**
     * v3.2.0 · P0：取链**网络失败**的原样重试闸（每首歌最多 2 次、间隔 ≥3s）。
     *
     * 铁律 5（失败处理必须有界）在这一版新增的那个分支上的落点：
     * 「网络失败 → 重试，不跳歌」如果没有闸，「断网 + 一首放不出来的歌」
     * 就会变成一个取链空转环（v2.2.1 那次 P0 级联的同形状）。
     */
    private val urlRetryGate = UrlRetryGate()

    /**
     * v3.2.0 · P0：**失败分类 → 用户可读文案**。播放路径上唯一的失败提示出口。
     *
     * ## v3.1.0 的 `showSourceFallbackHint` 错在哪（本版重写它的理由）
     *
     * 旧实现不看失败原因，**一律**说「此源无版权，可切另一源：<另一家>」。
     * 实测（2026-09-28，真机 + 真 VIP 账号）QQ 对 VIP 歌在匿名态回 `result=104003`
     * （= 需要登录/会员），与版权**毫无关系**；网络抖动同样会走到这一句。
     * 于是用户看到的是「这个应用的版权数据是错的」——而真因是「你该登录 / 该开会员 / 网络不好」。
     *
     * 现在文案由 [resolveFailureText] 按分类产出（纯函数、JVM 单测覆盖），
     * **只有服务端显式声明无版权那一档**才会出现「暂无版权」字样（铁律 20）。
     *
     * 「可切另一源」的后缀只对三类失败追加（见 `suggestsOtherSource`）——
     * 对「未登录 / 凭证过期」不给这条后缀，因为那两件事在当前音源登录一下就能解决。
     */
    private fun showResolveFailureHint(failure: ResolveFailure) {
        val app = runCatching { getApplication<Application>() }.getOrNull() ?: return
        // 节流闸对**所有**失败提示生效（提示挂在本来就会连续触发的路径上，铁律 8）。
        if (!sourceFallbackHintGate.shouldHint(System.currentTimeMillis())) return
        val strings = stringsForCode(getSavedLanguageCode(app))
        val text = resolveFailureTextFor(failure, strings)
        Log.w("PlayerViewModel", "resolve failure hint: ${failure.diag()} -> $text")
        runCatching { Toast.makeText(app, text, Toast.LENGTH_LONG).show() }
    }

    /** v2.2.1 · P0：本次开播请求的来源。决定失败时是「重试 / 停下」还是「跳歌」。 */
    private var lastPlayOrigin: PlayOrigin = PlayOrigin.USER

    /**
     * v2.2.1 · P0：本会话里已经播成功过的最高档位（这首歌）。
     * 手动切音质失败时回退到这里继续播，而不是跳歌 —— 见 [handlePlaybackError]。
     */
    private var lastGoodLevel = ""


    // 上一次交给 PlaybackService 的 URL 的实际档位(fetch 内部可能已降级)。
    private var lastPlayedLevel = ""
    // A3：最近一次取链的输入，供偏好变化后重算状态（不重新取链）。
    private var lastVerdictRequested = ""
    private var lastVerdictResult: SongUrlResult? = null
    private var lastQualityDenial: QualityAccessEvidence? = null
    // 已处理过的出错点 (songId@level),配合时间窗防止同一错误反复触发重试。
    private var lastErrorKey = ""
    private var lastErrorHandledAt = 0L

    private var gaplessEnabled = false
    // 进入当前歌最后 60 秒即触发下一首预载: 取链(网络往返)+ ExoPlayer 准备/buffer
    // 需要充足时间, 20s 碰到慢网络/冷缓存会来不及, 无缝退化成硬切。
    private val PRELOAD_THRESHOLD_MS = 60_000L

    /**
     * v2.1.5：`PlaybackService` 从**真正起播的那一项**反解出的身份，在
     * [PlaybackService.onTrackTransitioned] 里写入、在 `onSongTransitioned` 里消费。
     *
     * 用一次性的暂存字段而不是直接改状态，是因为服务先报身份、后报「切歌了」，
     * 而状态更新必须发生在**同一个**主线程回合里，否则中间那一瞬 UI 会看到
     * 「新歌 id + 旧歌音源」的半更新状态 —— 那正是要消灭的东西。
     */
    private var transitionedTrack: TrackKey? = null
    // 与 [transitionedTrack] 同一回合到达的**起播项元数据**。非 AUTO 过渡（系统/车机）
    // 没有本地预载槽位可借标题/封面，必须用播放器真正起播那一项自带的 metadata。
    private var transitionedTitle: String = ""
    private var transitionedArtist: String = ""
    private var transitionedArtwork: String = ""
    /**
     * 最后一次**请求开播**的曲目 id（-1 = 还没有过请求）。
     *
     * UI 用它丢掉"过期的过渡"：连点时播放器会把中间几次 setMediaItem 依次应用完，
     * 那些过渡不是用户最后要的那首，不该刷新底栏/封面（否则手停下后界面还在补播动画）。
     */
    @Volatile
    var latestPlaySongId = -1L
        private set

    // v3.1.0 · P0-B：条目与新鲜度判据搬到 `player/PreloadCachePolicy.kt`，
    // 原因是判据原本在这一处内联表达式里被抄了三遍，而 B 站需要**第二种 TTL 模型**
    // （服务端给的绝对过期时刻，不是一个时长）。字段与语义与 v3.0.0 逐字相同。
    private val preloadCache = linkedMapOf<TrackKey, PreloadCacheEntry>()
    private val CACHE_TTL_MS = PreloadCachePolicy.DEFAULT_TTL_MS
    private data class PreloadRequest(
        val track: TrackKey,
        val level: String,
        val account: Long,
        val room: Long?,
    )
    private data class PreparedPreload(
        val request: PreloadRequest,
        val title: String,
        val artist: String,
        val artwork: String,
        val privilege: SongPrivilege?,
        val result: SongUrlResult,
    )
    private var preloading: PreloadRequest? = null
    private var preparedPreload: PreparedPreload? = null
    /** A transport failure can be retried when the default route changes. */
    private var preloadNetworkMiss: PreloadRequest? = null

    // Main.immediate can call fetchLyrics during init. Initialize its state before those launches.
    // 同一音源、曲目和代次只保留一份在途歌词请求。已作废的请求不阻挡新请求。
    private var activeLoad: LyricLoadCoordinator.Load? = null
    private val lyricCoordinator = LyricLoadCoordinator()

    /**
     * v2.1.5 探针 tag（debug 包用来复盘「切歌 → 取词 → 渲染」这条链）。
     *
     * 存在的理由：跨源串台在日志里原本**看不出来** —— 旧代码只打 `songId=…`，
     * 而两首歌的 id 都「是当前歌」，出问题的维度（音源）根本没被记下来。
     * 现在每一环都带上 `音源:id`，`adb logcat -s NcrustTrack`（logcat tag 未改） 就能直接对照
     * 「起播的是谁 / 请求为谁发的 / 落到哪首上」。
     */
    private val TAG_TRACK = "NcrustTrack"

    /**
     * 播放器当前曲目身份（只读镜像，给诊断与渲染判据用）。
     *
     * 与 [currentTrack] 是同一个值；单独暴露是为了让「歌词是不是当前歌的」这个问题
     * 能在 ViewModel 之外被回答（探针页、日志）。
     */
    val currentTrackKey: TrackKey? get() = currentTrack

    /**
     * **实际在播**的曲目身份（S7）。
     *
     * [currentTrack] 是"正在请求的那首"——`playSong` 一进来就写它，此时 URL 还没回来，
     * 音频仍是上一首。统计必须按**在播**身份记账，否则慢网下"请求 B、实际还在放 A"
     * 的 500ms 会被记到 B 头上，还带着 A 的标题。
     *
     * 写入点只有一个：ExoPlayer 的媒体项过渡回调（`onSongTransitioned` 里身份落定的那一刻）。
     * 持有点与落定规则抽在 [PlayingIdentity]（纯状态，JVM 单测覆盖）——
     * 「是否换歌」只由返回值回答，与写入本身解耦（v3.7.9 · J07）。
     */
    private val playingIdentity = PlayingIdentity()
    val playingTrackKey: TrackKey? get() = playingIdentity.value

    /**
     * 一次**真实媒体过渡**的身份落定（v3.7.9 · J07）。
     *
     * @return 这次过渡是否换了一首歌（`next != currentTrack`）——只用于决定
     *   「要不要清上一首的续播记录 / 重取歌词」，**不**决定要不要写身份。
     *
     * 为什么必须解耦：手动切歌时 `playSong` 已经提前把 [currentTrack] 写成了 B，
     * 所以真正起播 B 的那一刻 `next == currentTrack`。旧实现把 `playingTrack = next`
     * 放在 `changed` 分支里，于是 `playingTrack` 停在上一首 A —— 之后
     * `StatsRecorder` 一直拿「非空的 A」记账，B 的收听时长全都记到 A 头上。
     * 慢网重复点同一首是同一个形状。只要音频真的过渡到了这一项，身份就必须落定。
     */
    internal fun settlePlayingIdentity(next: TrackKey): Boolean =
        playingIdentity.settle(next, currentTrack)

    init {
        viewModelScope.launch {
            AppForegroundTracker.events.collectLatest { idleMs ->
                if (idleMs < AppForegroundTracker.IDLE_CLEANUP_MS) return@collectLatest
                val revision = playGate.current
                refreshPlaybackNetwork()
                if (playGate.isCurrent(revision)) recoverCurrentRequest(networkRefreshed = true)
                if (!recovery.online) return@collectLatest
                val service = PlaybackService.instance ?: return@collectLatest
                if (service.playingTrackKey()?.source != MusicSource.NETEASE) return@collectLatest
                service.player.currentMediaItem?.localConfiguration?.uri?.toString()
                    ?.let { ConnectionWarmup.warmAudioOrigin(it) }
            }
        }
        viewModelScope.launch(Dispatchers.Main) {
            CookieManager.loginGenerations.collect { revision ->
                revalidateAccountPreload(MusicSource.NETEASE, revision)
                // v4.1.5 换号 / 登出：URL 上的「不可播」结论属于**上一个账号**的那批链接
                // （403 多半是会员/版权判定），换了身份就该重新判一次 —— 否则上一个账号
                // 的坏链会把这个档位的离线兜底一直关着，直到进程结束。
                // 首次发射是当前代次，那时集合本来就是空的，无副作用。
                OfflineUrlStore.clearPlaybackFailures()
            }
        }
        viewModelScope.launch(Dispatchers.Main) {
            QqAuthStore.loginGenerations.collect { revision ->
                revalidateAccountPreload(MusicSource.QQMUSIC, revision)
                // 同上：QQ 音源也是独立的账号身份，换号同样要作废旧 URL 的失败结论。
                OfflineUrlStore.clearPlaybackFailures()
            }
        }
        viewModelScope.launch(Dispatchers.Main) {
            BiliAuthStore.loginGenerations.collect { revision ->
                revalidateAccountPreload(MusicSource.BILIBILI, revision)
            }
        }
        viewModelScope.launch(Dispatchers.Main) {
            TogetherSession.memberPlayback.collect { follow ->
                pendingPreloadRequest()?.let {
                    if (!follow.allowsPreload(it.room)) invalidatePreload()
                }
                val request = latestRetryRequest
                if (request?.roomGeneration != null && request.roomGeneration != follow.generation) {
                    leaveRoomPlayback(request)
                }
                queue.onMemberPlaybackChanged(follow)
            }
        }
        viewModelScope.launch {
            networkObserver.changes().collectLatest { route ->
                val revision = playGate.current
                recovery.updateRoute(route, onChange = { refreshing ->
                    val request = pendingPreloadRequest()
                    val qualityChanged = request != null && request.level !=
                        requestedPreloadLevel(request.track, usesWifi = route.usesWifi)
                    if (qualityChanged || refreshing && (preloading != null || preloadNetworkMiss != null)) {
                        invalidatePreload()
                        queue.preloadCurrentSuccessor()
                    }
                }, refresh = ::refreshPlaybackNetwork, onReady = {
                    if (playGate.isCurrent(revision)) recoverCurrentRequest(networkRefreshed = true)
                })
            }
        }

        PlaybackService.callbackOwner = this
        refreshGaplessSetting()
        // 从设置读歌词开关(默认开);设置页切换时经 setLyricsTranslation /
        // setLyricsWordAnimation 实时生效。readWordAnimation 顺带完成 v1.5.0 布尔开关的迁移。
        lyricsWordAnimation.value = LyricsDisplayPrefs.readWordAnimation(
            getApplication<Application>()
                .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE)
        )
        showLyricsTranslation.value = getApplication<Application>()
            .getSharedPreferences("ncrust_settings", 0)
            .getBoolean("lyrics_translation", true)
        // v1.5.1 · E：歌词字号倍率（默认 1.0x —— 与 v1.5.0 的视觉完全一致）。
        lyricsFontScale.value = LyricsDisplayPrefs.readFontScale(
            getApplication<Application>()
                .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE)
        )
        // v1.5.2：逐字扫过质量（默认自动）。
        lyricsSweepQuality.value = LyricsDisplayPrefs.readSweepQuality(
            getApplication<Application>()
                .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE)
        )
        // v1.5.1 · D：媒体面板歌词开关（默认关，见字段注释）。
        lyricsInMediaSession.value = getApplication<Application>()
            .getSharedPreferences("ncrust_settings", 0)
            .getBoolean("lyrics_in_media_session", false)
        // v1.9.0：TTML 歌词源两个开关（默认都开）。read* 自身会把「键被写坏」回落成默认值。
        val lyricPrefs = getApplication<Application>()
            .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE)
        lyricsTtmlEnabled.value = LyricsDisplayPrefs.readTtmlEnabled(lyricPrefs)
        lyricsTtmlFirst.value = LyricsDisplayPrefs.readTtmlFirst(lyricPrefs)
        // v1.9.3：音译显示开关（默认关）。同样是「键被写坏就回落默认」的安全读。
        showLyricsRomanization.value = LyricsDisplayPrefs.readRomanization(lyricPrefs)
        // v2.0.0 · T4：动态字号（实验性，默认关）。
        showDynamicLyricFont.value = LyricsDisplayPrefs.readDynamicFont(lyricPrefs)

        // A paused player has no position ticker. Deliver late lyrics and mode changes
        // without enabling lock-screen lyrics or posting a media notification.
        viewModelScope.launch {
            combine(lyrics, lyricsSongId, lyricsWordAnimation) { _, _, _ -> Unit }.collect {
                if (com.takahashirinta.ncrust.ui.widget.WidgetPresence.cached().isNotEmpty()) {
                    PlaybackService.instance?.refreshPlaybackWidget()
                }
            }
        }
        mediaLyricOptions.value = MediaLyricOptions.read(lyricPrefs)
        viewModelScope.launch {
            lyricsInMediaSession.collectLatest { enabled ->
                if (!enabled) {
                    // 关闭时只同步显示选项，释放歌词轨并停止监听进度。
                    mediaLyricOptions.collect { PlaybackService.mediaLyricFrame = MediaLyricFrame(options = it) }
                    return@collectLatest
                }

                var cachedMain: List<LrcLine>? = null
                var cachedTranslation: List<LrcLine>? = null
                var track = MediaLyricTrack.from(emptyList(), emptyList())
                combine(lyrics, translatedLyrics, currentPosition, mediaLyricOptions) { lines, translated, pos, options ->
                    if (lines !== cachedMain || translated !== cachedTranslation) {
                        track = MediaLyricTrack.from(lines, translated)
                        cachedMain = lines
                        cachedTranslation = translated
                    }
                    track.at(pos, enabled = true, options = options)
                }.collect { PlaybackService.mediaLyricFrame = it }
            }
        }

        PlaybackService.onProgressUpdate = progressUpdate@{ pos, dur ->
            if (recovery.resolving || recovery.waiting) return@progressUpdate
            currentPosition.value = pos
            duration.value = dur
            progress.value = if (dur > 0) pos.toFloat() / dur.toFloat() else 0f

            // v2.2.1 · P0：「确实播出声了」是自动跳歌熔断的**唯一**清零条件。
            // 不能拿「起播成功」当清零条件 —— 起播即失败的那些歌会把计数冲掉，
            // 5 次上限就永远数不到（实测那轮级联就是这么绕过一切防线的）。
            if (currentSongId.value != null && pos >= AutoSkipGuard.PROGRESS_CONFIRM_MS) {
                autoSkipGuard.onProgressConfirmed()
                // v2.5.4 · C：QQ 兜底统计的「真的播出声了」判据。
                //
                // 为什么挂在这里而不是「起播成功」：与上面那条熔断清零条件同源 ——
                // 「起播成功」不等于「出声了」（v2.2.1 的级联故障就是起播即失败）。
                //
                // 开销：本分支**已经在每 tick 执行**，新增的只是一次 Long 比较与一次
                // @Volatile 比较；`onPlaybackTick` 内部先用「本曲已确认」短路，
                // 所以实际每曲只自增一次。不新增集合查找、不新增分配、不新增调度、
                // 不碰 IO、不碰网络 —— 统计是旁路，不是功能（铁律 4）。
                QqProbeCounters.onPlaybackTick(currentSongId.value ?: -1L, currentTrack?.sourceId)
            }

            reportCompletionIfListened(dur)

            if (gaplessEnabled && dur > 0 && pos > 1_000L && !needsPreload) {
                val remaining = dur - pos
                if (remaining in 1L..PRELOAD_THRESHOLD_MS) {
                    needsPreload = true
                    queue.preloadOrExtendQueue()
                }
            }
        }
        PlaybackService.onPlaybackEnded = ended@{
            if (recovery.resolving || recovery.waiting) return@ended
            reportCompletionIfListened(duration.value)
            queue.onPlaybackEnded()
        }
        PlaybackService.onPlaybackPrevious = { queue.skip(forward = false) }
        PlaybackService.onPlaybackNext = { queue.skip(forward = true) }
        PlaybackService.onPlaybackInterrupted = {
            queue.cancelPendingSelection()
            invalidatePlaybackIntent()
            isPlaying.value = false
        }
        PlaybackService.onPlaybackResumeRequested = { resumeUnpreparedSelection() }
        PlaybackService.onBrowsePlaybackIntentClaimed = {
            queue.cancelPendingSelection()
            beginUserPlayIntent()
            latestRetryRequest = null
        }
        PlaybackService.onPlaybackRecoveryResolved = recoveryResolved@{ (track, revision, level, result, positionMs) ->
            val request = latestRetryRequest?.takeIf {
                it.track == track && it.track == currentTrack && it.revision == revision &&
                    playGate.isCurrent(revision) && it.stillOwnsRoom()
            } ?: return@recoveryResolved
            val entitlement = classifyEntitlement(track.source, result, level, request.privilege)
            if (positionMs == null) {
                invalidatePlaybackIntent()
                isPlaying.value = false
                val reason = (entitlement as? PlaybackEntitlement.Trial)?.reason ?: EntitlementReason.UNKNOWN
                emitTrialSkip(track.id, request.title, reason)
                if (PlaybackService.instance?.controllerOwnsQueue != true &&
                    queue.canSkipUnplayable(request.roomGeneration) && autoSkipGuard.requestAutoSkip()
                ) {
                    queue.onUnplayable()
                }
                return@recoveryResolved
            }
            // Revoke queued failure commands and take over this track's retry state.
            val acceptedRevision = playGate.next()
            playbackRetries.cancel()
            playJob?.cancel()
            latestRetryRequest = request.copy(
                revision = acceptedRevision, positionMs = positionMs, startPlaying = true,
                resumeFileVariant = result.offlineContent().variant,
            )
            recovery.resolved(wanted = true)
            lastRequestedLevel = level
            applyQualityVerdict(level, result)
            if (entitlement != null) applyPlayableEntitlement(track.id, entitlement, result.actualLevel)
            else restoreTrialState(track.id, OfflineUrlStore.contentForUrl(getApplication(), result.url))
        }
        PlaybackService.onPauseAvailable = { available ->
            showPause.value = available || (recovery.wanted && (recovery.resolving || recovery.waiting))
        }
        PlaybackService.onIsPlayingChanged = { playing ->
            listeningClock.setPlaying(playing)
            isPlaying.value = playing
            // v4.1.7：真的出声了 ⇒ 「连续网络故障」这一轮结束（与 PlaybackGuard 里
            // 「播出声才清零」同一个判据），下一次抖动从 2s 重新退避。
            if (playing) networkWait.reset()
            // 从暂停或缓冲进入实际播放时检查上报。无缝接续也从媒体项切换回调检查。
            if (playing) reportStartplay(currentSongId.value ?: -1L)
        }
        PlaybackService.onTrackStarted = { sid ->
            beginListening(sid)
            reportStartplay(sid)
        }
        PlaybackService.onBufferingChanged = { buffering ->
            isBuffering.value = buffering || recovery.resolving
        }
        PlaybackService.onPlaybackStalled = { track, positionMs ->
            if (track == currentTrack) recoverCurrentRequest(networkRefreshed = false, stalledPositionMs = positionMs)
        }
        PlaybackService.onBitrateChanged = { source, id, bitrate ->
            if (currentTrack?.source == source && currentTrack?.id == id && bitrate > 0L) {
                currentBitrate.value = bitrate
            }
        }
        // B2-C：封面 Palette 提取出的主题色（null = 无封面 / 提取失败 → UI 回落预设色）。
        PlaybackService.onCoverAccent = { rgb -> coverAccentRgb.value = rgb }
        // v2.5.0 · A（色调）：同一张封面的 HCT 多角色调色板（深/浅两套）。
        PlaybackService.onCoverTheme = { theme -> coverTheme.value = theme }
        // ExoPlayer 主线程回调。播放失败 → 降档重试,而不是无声地停在 IDLE。
        // v2.2.1 · P0：回调现在带失败描述（errorCode + cause），重试策略由
        // [QualityRetryGuard] 决定 —— 单调、去重、有上限、带音频焦点节流。
        // 回调在主线程；仅把带归属的延迟任务交给统一重试调度器。
        PlaybackService.onPlaybackError = { sid, failure, url ->
            // v2.5.4 · C：兜底曲目的失败计数（同样只对兜底 id 生效，内部短路去重）。
            QqProbeCounters.onPlaybackFailure(sid, currentTrack?.sourceId)
            handlePlaybackError(sid, failure, url)
        }

        // Called on the main thread by ExoPlayer's onMediaItemTransition. 现在**所有**过渡
        // （AUTO / 手动 setMediaItem / 系统媒体控件 / 车机 seek）都上报：否则 UI 的
        // currentSongId 会停在上一首，应用队列索引再也无法按音频事实回查（上游 #32）。
        // v2.1.5：先接身份、再切状态。顺序不能反 —— 取词的路由依据就是这里的身份。
        PlaybackService.onTrackTransitioned = { source, songId, sourceId, mediaId, title, artist, artwork ->
            transitionedTrack = if (songId > 0L) TrackKey(source, songId, sourceId, mediaId) else null
            transitionedTitle = title
            transitionedArtist = artist
            transitionedArtwork = artwork
            Log.i(
                TAG_TRACK,
                "transition reported: track=" + (transitionedTrack?.toString() ?: "none") +
                    " (source=${source.key} id=$songId)",
            )
        }
        PlaybackService.onSongTransitioned = transition@{ auto ->
            if ((recovery.resolving || recovery.waiting) && transitionedTrack != currentTrack) {
                transitionedTrack = null
                return@transition
            }
            // 服务端上报的是**真正起播那一项**的身份/元数据；只有 AUTO 且没有身份时
            // 才退回本地预载槽位（老形状/无 id 项的兼容路径）。
            val prepared = preparedPreload
            val incomingTrack = transitionedTrack ?: if (auto) prepared?.request?.track else null
            val previousTrack = currentTrack
            val nextTrack = if (incomingTrack != null && incomingTrack == previousTrack &&
                incomingTrack.sourceId == null && incomingTrack.mediaId == null
            ) previousTrack else incomingTrack
            val nextTitle = transitionedTitle.takeIf { it.isNotBlank() }
                ?: if (auto) prepared?.title.orEmpty() else ""
            val nextArtist = transitionedArtist.takeIf { it.isNotBlank() }
                ?: if (auto) prepared?.artist.orEmpty() else ""
            val nextArtwork = transitionedArtwork.takeIf { it.isNotBlank() }
                ?: if (auto) prepared?.artwork.orEmpty() else currentSongArtwork.value.orEmpty()
            val usedPreload = prepared?.takeIf { it.request.track == nextTrack }
            val preloadRoom = usedPreload?.request?.room

            if (nextTrack != null && nextTrack.id > 0L) {
                // v3.7.9 · J07：身份落定与「是否换歌」**解耦**。
                // 旧实现把 `playingTrack = nextTrack` 写在 `if (changed)` 里，于是
                // 「manual 切歌先写 currentTrack → 真过渡时 nextTrack == currentTrack」
                // 这条常规路径（以及慢网重复点同一首）根本不会刷新实际在播身份，
                // 统计继续记在上一首头上。现在任何一次真实过渡都落定身份。
                val changed = settlePlayingIdentity(nextTrack)
                val payloadChanged = nextTrack.sourceId != previousTrack?.sourceId ||
                    nextTrack.mediaId != previousTrack?.mediaId
                if (changed || payloadChanged) currentTrack = nextTrack
                if (changed) {
                    playbackRetries.cancel()
                    urlRetryGate.onNewSong(nextTrack.tag)
                    lastGoodLevel = ""
                    if (auto) lastPlayOrigin = PlayOrigin.AUTO_NEXT
                    resetLyricsForNewSong()
                    currentSongId.value = nextTrack.id
                    currentSongName.value = nextTitle.ifBlank { currentSongName.value.orEmpty() }
                    currentSongArtist.value = nextArtist.ifBlank { currentSongArtist.value.orEmpty() }
                    currentSongArtwork.value = nextArtwork
                    currentBitrate.value = 0L
                    lastSongPrivilege = if (usedPreload != null) usedPreload.privilege else privilegeBySongId[nextTrack.id]
                    if (usedPreload != null) {
                        lastRequestedLevel = usedPreload.request.level
                        applyQualityVerdict(lastRequestedLevel, usedPreload.result)
                    }
                    Log.i(
                        TAG_TRACK,
                        "transition(auto=$auto) -> currentTrack=$nextTrack",
                    )
                } else {
                    // 同一首歌的重播或拖动保留进度。
                    if (nextTitle.isNotBlank()) currentSongName.value = nextTitle
                    if (nextArtist.isNotBlank()) currentSongArtist.value = nextArtist
                    if (nextArtwork.isNotBlank()) currentSongArtwork.value = nextArtwork
                }
                if (changed || payloadChanged) {
                    lyricCoordinator.onTrackChanged(nextTrack)
                    viewModelScope.launch { fetchLyrics(nextTrack) }
                }
                // A controller may swap the full and preview files without changing the track ID.
                val content = PlaybackService.instance?.currentOfflineContent()
                if (changed || content != null) restoreTrialState(nextTrack.id, content)
                if (auto || changed || payloadChanged) {
                    val livePlayer = PlaybackService.instance?.player
                    val start = livePlayer?.currentPosition?.coerceAtLeast(0L) ?: 0L
                    latestRetryRequest = RetryRequest(
                        nextTrack, playGate.current, currentSongName.value.orEmpty(), currentSongArtist.value.orEmpty(),
                        currentSongArtwork.value.orEmpty(), start, lastSongPrivilege,
                        roomGeneration = preloadRoom ?: latestRetryRequest?.takeIf { it.track == nextTrack }?.roomGeneration,
                        startPlaying = livePlayer?.playWhenReady == true,
                        resumeFileVariant = content?.variant,
                    )
                    recovery.begin(wanted = livePlayer?.playWhenReady == true)
                    recovery.resolved()
                }
                preparedPreload = null
                preloadNetworkMiss = null
                needsPreload = false
                // 无缝接续没有经过 playUrl，起播时点在这条 AUTO 回调里补。
                beginListening(nextTrack.id, restart = auto && !changed)
                reportStartplay(nextTrack.id)
            }
            transitionedTrack = null
            transitionedTitle = ""
            transitionedArtist = ""
            transitionedArtwork = ""
            queue.onMediaTransition(auto, nextTrack, preloadRoom)
        }

        val savedState = PlaybackStateManager.getState(getApplication())
        if (savedState != null) {
            resetLyricsForNewSong()
            // v2.1.5：续播状态里只存得下裸 id，而 QQ 的 id 带 bit62 标志位 ——
            // [TrackKey.of] 会据此把音源判成 qm，不会再拿一个 2^62 的 id
            // 去问 ncm 的歌词接口（那必然查不到，表现是「恢复 QQ 歌曲永远没歌词」）。
            //
            // v2.2.1 · P0：**光有 bit62 不够 —— 取链要的是 songmid，不是音源名。**
            // 旧实现在这里写死 `TrackKey.of(null, savedState.songId)`，即使
            // `PlaybackStateManager` 里存着 songmid / media_mid 也**从不读**，
            // 于是冷启动后任何一次重取链（点播放 / 切音质 / 降档重试）对 QQ 曲目都是
            // `SourceRouter: unresolvable song source=qqmusic (missing sourceId)`，
            // 只能吃离线缓存里**另一个档位**的旧 URL。
            // 现在优先用落盘的身份；落盘没有时才退回 bit62 推断（老数据自愈路径）。
            val savedSourceKey = PlaybackStateManager.getSourceKey(getApplication())
            val savedSourceId = PlaybackStateManager.getSourceId(getApplication())
            val savedMediaId = PlaybackStateManager.getMediaId(getApplication())
            currentTrack = TrackKey.of(savedSourceKey, savedState.songId, savedSourceId, savedMediaId)
            Log.i(
                TAG_TRACK,
                "restore -> track=$currentTrack mid=${savedSourceId ?: "none"} " +
                    "media=${savedMediaId ?: "none"} (sourceKey=${savedSourceKey ?: "inferred"})",
            )
            currentSongId.value = savedState.songId
            currentSongName.value = savedState.songName
            currentSongArtist.value = savedState.songArtist
            currentSongArtwork.value = savedState.songArtwork

            // Activity 冷重建但前台 Service 还活着的场景：不能盲写 isPlaying=false，
            // 否则 UI 显示暂停但音频还在响，用户要点多次按钮才能让状态与音频对齐。
            // 直接从 live service 拉真值，同时把 duration/position 一并同步——
            // 否则 500ms 心跳到来前 duration=0，togglePlayPause 会误走全量 playSong 分支导致重取 URL。
            val svc = PlaybackService.instance
            if (svc != null) {
                runCatching {
                    val p = svc.player
                    isPlaying.value = p.isPlaying
                    showPause.value = svc.offersPause()
                    isBuffering.value = p.playbackState == androidx.media3.common.Player.STATE_BUFFERING
                    svc.publishStreamBitrate()
                    val livePos = p.currentPosition
                    val liveDur = p.duration
                    if (liveDur > 0) {
                        currentPosition.value = livePos
                        duration.value = liveDur
                        progress.value = livePos.toFloat() / liveDur.toFloat()
                    }
                    if (p.playWhenReady) {
                        currentTrack?.let { track ->
                            latestRetryRequest = RetryRequest(track, playGate.current, savedState.songName,
                                savedState.songArtist, savedState.songArtwork, livePos, null,
                                resumeFileVariant = svc.currentOfflineContent()?.variant)
                        }
                        recovery.begin()
                        recovery.resolved()
                    }
                }
            } else {
                isPlaying.value = false
            }

            currentTrack?.takeIf { it.id > 0 }?.let { track ->
                queue.showSelection(track)
                viewModelScope.launch { fetchLyrics(track) }
            }
        }
        queue.restore()
        StatsRecorder.attach(application, this)
    }

    /**
     * v2.2.1 · P0：用**队列里那一份**曲目身份补齐当前曲目缺的 songmid / media_mid。
     *
     * 为什么需要：歌曲身份有两个来源 —— ① 落盘的单曲状态（只有 id + 音源，见
     * [PlaybackStateManager]）；② 队列里的 `SongItem`（**带** `mid` / `media_id`）。
     * 冷启动时 ① 是权威但信息少，而队列随后才恢复。旧代码在 ① 上就停住了，
     * 于是 QQ 曲目永远缺 songmid ⇒ 取不到链 ⇒ 只能吃离线缓存里别的档位的旧 URL。
     *
     * 本方法由 `MainScreen` 在恢复完队列后调用一次：只在**确实更全**时才覆盖，
     * 绝不把已有的 songmid 冲成 null。
     */
    fun adoptTrackIdentity(sourceKey: String?, songId: Long, sourceId: String?, mediaId: String?) {
        if (songId <= 0L || songId != currentSongId.value) return
        if (sourceId.isNullOrEmpty() && mediaId.isNullOrEmpty()) return
        val merged = TrackKey.of(
            sourceKey ?: currentTrack?.source?.key,
            songId,
            sourceId ?: currentTrack?.sourceId,
            mediaId ?: currentTrack?.mediaId,
        )
        // J06：`TrackKey` 的相等只看 (source, id)，载荷可能补全了却仍判"相同"。
        // 身份相等 + 载荷也相等才是真的没变化，否则这次回填会被静默丢掉。
        val before = currentTrack
        if (merged == before && merged.sourceId == before?.sourceId && merged.mediaId == before?.mediaId) return
        Log.i(TAG_TRACK, "identity backfilled from queue -> $merged")
        currentTrack = merged
        lyricCoordinator.onTrackChanged(merged)
        // 身份变全了，歌词也值得重取一次（QQ 取词同样需要 songmid）。
        viewModelScope.launch { fetchLyrics(merged) }
    }

    /**
     * 切歌时立即清空旧歌词并置加载态。
     *
     * 上一版为了 Crossfade 渐隐而保留旧歌词, 切歌后最多 3 秒还挂着上一首的歌词,
     * 用户观感是"还停在旧歌"或"无歌词状态前闪一下旧歌词"——prog 长专整张连播时
     * 非常明显。这里直接清空: 旧歌词不再显示, 新歌词由 fetchLyrics 就绪后
     * PlayerCard 自动切回歌词视图; 确无歌词则由大封面盖住。
     */
    private fun resetLyricsForNewSong() {
        PlaybackService.mediaLyricFrame = com.takahashirinta.ncrust.player.MediaLyricFrame(options = mediaLyricOptions.value)
        lyrics.value = emptyList()
        translatedLyrics.value = emptyList()
        romanizedLyrics.value = emptyList()
        lyricsLoading.value = true
        // 旧歌词是渐隐过渡素材, 不属于新歌; 在"当前歌歌词就绪"判定里立即失效
        lyricsSongId.value = -1L
        lyricsNoContentSongId.value = -1L
        // v1.5.2：位置也必须跟着一首歌一起翻篇。
        // 位置流是 2Hz 广播的，切歌那一两帧里 currentPosition 还是**上一首的末尾**；
        // 歌词面板（LyricsView）是拿 positionState.value 给外推做种子的，于是新歌词一到位就会
        // 用上一首的位置去二分找行 —— 落在新歌的最后一行，面板从第一行快速滚到最后一行、
        // 等真实位置（0）到了再滚回来。用户看到的就是「切歌时把歌词从头到尾过了一遍」。
        // 这里在**所有切歌路径共用的地方**归零，服务端随后会用 startPositionMs 广播真实值。
        currentPosition.value = 0L
        progress.value = 0f
    }

    fun refreshGaplessSetting() {
        val prefs = getApplication<Application>().getSharedPreferences("ncrust_settings", 0)
        val wasEnabled = gaplessEnabled
        gaplessEnabled = prefs.getBoolean("gapless_playback", false)
        val service = PlaybackService.instance
        service?.setGaplessPreloadEnabled(gaplessEnabled)
        if (wasEnabled && !gaplessEnabled) {
            needsPreload = false
            invalidatePreload()
        }
        if (!wasEnabled && gaplessEnabled && service?.player?.isPlaying == true) {
            needsPreload = true
            queue.preloadOrExtendQueue()
        }
    }

    /**
     * v1.5.0 · B / v1.5.1 · A：逐字动画模式。只影响行内渲染，不重取歌词
     * （词时间轴一直在 LrcLine 上），所以切换是即时的、不需要重新请求。
     */
    fun setLyricsWordAnimation(mode: Int) {
        val normalized = LyricsWordAnimationMode.normalize(mode)
        lyricsWordAnimation.value = normalized
        LyricsDisplayPrefs.writeWordAnimation(
            getApplication<Application>()
                .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE),
            normalized
        )
    }

    /**
     * v1.5.2：逐字扫过的绘制质量（自动 / 高级软边 / 兼容硬边）。
     *
     * 只影响**怎么画**，不重取歌词、不重建轨道，所以切换是即时的：
     * `softEdge` 只在 draw 阶段被读，改完下一帧就生效。
     */
    fun setLyricsSweepQuality(quality: Int) {
        val normalized = LyricsSweepQuality.normalize(quality)
        lyricsSweepQuality.value = normalized
        LyricsDisplayPrefs.writeSweepQuality(
            getApplication<Application>()
                .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE),
            normalized
        )
    }

    /** 设置页开关:歌词翻译开/关。写 SharedPreferences + 更新 StateFlow,播放器立即可见。 */

    /**
     * v1.5.1 · D：媒体面板歌词开关。关闭时立刻清掉已经写进 ARTIST 的歌词行，
     * 不等下一次跨行 —— 否则用户关了开关、通知栏还挂着上一句歌词。
     */
    fun setLyricsInMediaSession(enabled: Boolean) {
        lyricsInMediaSession.value = enabled
        getApplication<Application>()
            .getSharedPreferences("ncrust_settings", android.content.Context.MODE_PRIVATE)
            .edit().putBoolean("lyrics_in_media_session", enabled).apply()
        if (!enabled) {
            PlaybackService.mediaLyricFrame = com.takahashirinta.ncrust.player.MediaLyricFrame(options = mediaLyricOptions.value)
        }
    }

    /**
     * v1.5.1 · E：设置歌词字号倍率。立即生效；落盘防抖（3GB 设备上连续点 A-/A+
     * 不该每次都同步写一遍 SharedPreferences）。
     */
    fun setMediaBilingualLyrics(enabled: Boolean) {
        getApplication<Application>().getSharedPreferences("ncrust_settings", 0).edit()
            .putBoolean(MediaLyricOptions.KEY_BILINGUAL, enabled).apply()
        mediaLyricOptions.value = mediaLyricOptions.value.copy(bilingual = enabled)
    }

    fun setMediaLyricTranslationFirst(enabled: Boolean) {
        getApplication<Application>().getSharedPreferences("ncrust_settings", 0).edit()
            .putInt(MediaLyricOptions.KEY_PRIMARY, if (enabled) 1 else 0).apply()
        mediaLyricOptions.value = mediaLyricOptions.value.copy(translationFirst = enabled)
    }

    fun setLyricsFontScale(scale: Float) {
        val clamped = scale.coerceIn(LyricsDisplayPrefs.FONT_SCALE_MIN, LyricsDisplayPrefs.FONT_SCALE_MAX)
        lyricsFontScale.value = clamped
        fontScaleWriteJob?.cancel()
        fontScaleWriteJob = viewModelScope.launch {
            delay(FONT_SCALE_WRITE_DEBOUNCE_MS)
            LyricsDisplayPrefs.writeFontScale(
                getApplication<Application>()
                    .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE),
                clamped
            )
        }
    }

    /** v5.1 · E：歌词界面里的 A- / A+ —— 在档位表上走一格。 */
    fun stepLyricsFontScale(delta: Int) {
        setLyricsFontScale(LyricsDisplayPrefs.steppedFontScale(lyricsFontScale.value, delta))
    }

    fun setLyricsTranslation(enabled: Boolean) {
        showLyricsTranslation.value = enabled
        getApplication<Application>().getSharedPreferences("ncrust_settings", 0)
            .edit().putBoolean("lyrics_translation", enabled).apply()
    }

    /**
     * v1.9.3：设置页「显示音译」开关。只改显示，不重取歌词（音译轨一直在 StateFlow 上），
     * 所以切换是即时的；落盘同样即时（它不是连续点按的控件，不需要字号那种防抖）。
     */
    fun setLyricsRomanization(enabled: Boolean) {
        showLyricsRomanization.value = enabled
        LyricsDisplayPrefs.writeRomanization(
            getApplication<Application>()
                .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE),
            enabled
        )
    }

    /**
     * v2.0.0 · T4：设置页「动态字号（实验性）」开关。只改显示，不重取歌词 ——
     * 倍率是纯函数（[com.takahashirinta.ncrust.lyric.DynamicLyricFont]），切换即时生效。
     */
    fun setDynamicLyricFont(enabled: Boolean) {
        showDynamicLyricFont.value = enabled
        LyricsDisplayPrefs.writeDynamicFont(
            getApplication<Application>()
                .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, android.content.Context.MODE_PRIVATE),
            enabled
        )
    }

    /**
     * v1.9.0：AMLL TTML 歌词源开关。写盘 + **立即对当前歌重拉一次** ——
     * 「用哪一份歌词」是源选择的结果，本地缓存里存的是上一次选择的结果，
     * 不重拉的话用户会看到开关拨了却什么都没变。
     */
    fun setLyricsTtmlEnabled(enabled: Boolean) {
        lyricsTtmlEnabled.value = enabled
        LyricsDisplayPrefs.writeTtmlEnabled(prefs(), enabled)
        refetchLyricsForSourceChange()
    }

    /**
     * v1.9.0：「TTML 优先」开关。语义同样是源选择，因此与总开关一样需要重拉当前歌。
     * 总开关关着时这个值不影响任何结果（UI 侧此时也不挂载这一行）。
     */
    fun setLyricsTtmlFirst(first: Boolean) {
        lyricsTtmlFirst.value = first
        LyricsDisplayPrefs.writeTtmlFirst(prefs(), first)
        refetchLyricsForSourceChange()
    }

    private fun prefs(): SharedPreferences = getApplication<Application>()
        .getSharedPreferences(LyricsDisplayPrefs.PREFS_NAME, Context.MODE_PRIVATE)

    /**
     * 歌词源设置变化后重拉当前歌。复用 [retryLyrics]：它会清掉去重与「确无歌词」标记，
     * 这两件事都必须做 —— 否则同一首歌的第二次请求会被去重挡掉、脏标记还会让 UI 置灰。
     */
    private fun refetchLyricsForSourceChange() = retryLyrics()

    /**
     * 读取当前**生效的偏好档位**：设置页 wifi_quality / mobile_quality 按当前网络二选一。
     * 统一入口，避免设置页、播放路径、预载路径各写一份（Bug1 根因之一）。
     */
    private fun effectivePreferredLevel(prefs: SharedPreferences, usesWifi: Boolean = isOnWifi()): String =
        if (usesWifi) qualityApiLevels.getOrElse(prefs.getInt("wifi_quality", 3)) { "lossless" }
        else qualityApiLevels.getOrElse(prefs.getInt("mobile_quality", 1)) { "higher" }

    internal fun cacheSong(song: SongItem, onFinished: suspend (Boolean) -> Unit): Boolean {
        val app = getApplication<Application>()
        val track = TrackKey.ofSong(song)
        val account = track.source.playbackAccountRevision()
        val level = effectivePreferredLevel(prefs())
        return OfflineCacheDownload.start(app, song, resolve = {
            val result = SourceRouter.resolveUrlOutcome(song, level).result ?: return@start null
            val content = result.cachedContent
            val trial = result.playbackItem?.freeTrialInfo != null ||
                content?.kind == com.takahashirinta.ncrust.cache.OfflineContent.TRIAL
            result.takeUnless { trial }
        }, resolvedIsCurrent = { track.source.playbackAccountRevision() == account }, onFinished = onFinished)
    }

    /**
     * 设置项「非会员遇到 VIP 歌曲」：true = 播放试听片段（默认），false = 直接跳过。
     * 每次播放都现读：设置页改完立刻生效，不需要额外的状态同步。
     */
    private fun trialPlaybackEnabled(): Boolean = TrialPlaybackSetting.read(prefs())

    /** 判定输入里的 `sessionValid`：`Unknown`（尚未判定/网络失败）不算 Valid。 */
    private fun sessionValid(): Boolean = SessionMonitor.state.value is SessionState.Valid

    private enum class EntitlementAction { PLAY, SKIP_TRIAL, STOP }

    /**
     * 只有 ncm 有这套判定。QQ / B 站的失败由既有 `ResolveFailure` 分类负责，
     * **绝不能**把它们的失败错误归因成「网易会员」。
     */
    private fun classifyEntitlement(
        source: MusicSource,
        result: SongUrlResult,
        requestedLevel: String,
        privilege: SongPrivilege?,
    ): PlaybackEntitlement? {
        if (source != MusicSource.NETEASE) return null
        val item = result.playbackItem ?: result.cachedContent?.playbackItem(result.url, result.actualLevel) ?: return null
        return classifyPlayback(
            requestedLevel = result.requestedLevel ?: requestedLevel,
            sessionValid = sessionValid(),
            item = item,
            privilege = privilege,
        )
    }

    private fun actionFor(entitlement: PlaybackEntitlement): EntitlementAction = when (entitlement) {
        is PlaybackEntitlement.Unavailable -> EntitlementAction.STOP
        is PlaybackEntitlement.Trial ->
            if (trialPlaybackEnabled()) EntitlementAction.PLAY else EntitlementAction.SKIP_TRIAL
        is PlaybackEntitlement.Full -> EntitlementAction.PLAY
    }

    /** 记录一首歌的试听信息，供无缝接续时还原徽标/提示（不发提示）。 */
    private fun recordTrialInfo(songId: Long, entitlement: PlaybackEntitlement) {
        if (entitlement !is PlaybackEntitlement.Trial) return
        noticeTracker.recordTrial(songId, entitlement.seconds, entitlement.reason)
    }

    /**
     * 无缝衔接到 [songId] 时还原试听状态：徽标显示「试听」，并在该歌**首次真正开始播**时提示一次。
     * 提示刻意放在这里而不是预载阶段——预载可以比实际起播早一分钟。
     */
    private fun restoreTrialState(songId: Long, content: OfflineContent?) {
        // No record at all = an online stream, whose entitlement was classified when it was fetched.
        // A record with UNKNOWN content = a file cached before full/trial was persisted: playable,
        // but unproven, so it must not be reported as a full listen.
        currentContentKnown = content == null || content.known
        if (content?.kind == OfflineContent.TRIAL && !noticeTracker.isTrial(songId)) {
            noticeTracker.recordTrial(songId, trialSeconds(content.trialStart, content.trialEnd), EntitlementReason.UNKNOWN)
        } else if (content?.kind == OfflineContent.FULL) noticeTracker.clearTrial(songId)
        currentIsTrial.value = noticeTracker.isTrial(songId)
        noticeTracker.trialNoticeOnStart(songId)?.let { _notice.value = it }
    }

    /**
     * 把「可播放」的判定兑现到界面。调用前必须已经执行过 [applyQualityVerdict]
     * （capped 提示要读它算出的 [qualityStatus]，不能用另一套 level 字符串判定）。
     */
    private fun applyPlayableEntitlement(
        songId: Long,
        entitlement: PlaybackEntitlement,
        actualLevel: String,
    ) {
        currentContentKnown = true
        when (entitlement) {
            is PlaybackEntitlement.Trial -> {
                recordTrialInfo(songId, entitlement)
                noticeTracker.notePlayableStarted()
                currentIsTrial.value = true
                noticeTracker.trialNoticeOnStart(songId)?.let { _notice.value = it }
            }
            is PlaybackEntitlement.Full -> {
                currentIsTrial.value = false
                noticeTracker.clearTrial(songId)
                noticeTracker.notePlayableStarted()
                // 会员提示需要权限证据；单纯缺少源文件或普通降档时不提示开通。
                if (entitlement.capped && qualityStatus.value == QualityStatus.NO_ENTITLEMENT) {
                    noticeTracker.cappedNotice(
                        songId = songId,
                        level = entitlement.cappedTo ?: actualLevel,
                        reason = entitlement.cappedReason ?: EntitlementReason.VIP,
                    )?.let { _notice.value = it }
                }
            }
            is PlaybackEntitlement.Unavailable -> Unit
        }
    }

    /** 设置成「直接跳过试听」时：提示一次并走既有的有界自动跳歌闸。 */
    private fun emitTrialSkip(songId: Long, songName: String, reason: EntitlementReason) {
        currentIsTrial.value = false
        noticeTracker.clearTrial(songId)
        _notice.value = noticeTracker.skipNotice(songId, songName, reason)
    }

    private fun skipTrialForSelection(track: TrackKey, title: String, reason: EntitlementReason, roomGeneration: Long?) {
        emitTrialSkip(track.id, title, reason)
        if (roomGeneration == null &&
            PlaybackService.instance?.skipControllerTrial(track, ::invalidatePlaybackIntent) == true
        ) return
        if (queue.canSkipUnplayable(roomGeneration) && autoSkipGuard.requestAutoSkip()) {
            queue.onUnplayable()
        } else {
            stopForQualityFailure(track.id, "试听片段无法自动接续")
        }
    }

    /** 界面提示已展示：清掉当前提示，等待下一条。 */
    fun clearNotice() {
        _notice.value = null
    }

    private fun qualityAccountRevision(source: MusicSource): Long? = when (source) {
        MusicSource.NETEASE -> CookieManager.snapshot().loginGeneration
        MusicSource.QQMUSIC -> QqAuthStore.currentAuthRevision()
        else -> null
    }

    private fun catalogQuality(track: TrackKey?, result: SongUrlResult?): String? =
        result?.songMaxLevel ?: track?.let { privilegeBySongId[it.id]?.maxBrLevel }

    /** The flyout reads this snapshot when opened, using evidence for the current track and login. */
    fun qualityPickerStatuses(): List<QualityStatus> {
        val track = currentTrack?.takeIf { it.id == currentSongId.value } ?: return emptyList()
        val revision = qualityAccountRevision(track.source)
        val result = lastVerdictResult
        val access = lastQualityDenial?.takeIf { it.accountRevision == revision }
            ?: result?.qualityAccess?.takeIf { it.accountRevision == revision }
        val catalog = catalogQuality(track, result)
        val verified = result?.let {
            if (it.levelFromFile) it.actualLevel else QualityAssessment.measuredLevel(it.br, it.type)
        }
        return qualityApiLevels.map { QualityAssessment.choiceStatus(it, catalog, access, verified) }
    }

    /**
     * A3：记录一次取链结果并刷新音质状态。判定依据是**实际文件参数**（br/type）与该曲
     * 档位上限，而不是服务端返回的 level 字符串 —— 后者只是标签，可能写低（实测
     * granted=lossless 而 br=1,685,762，其实是 Hi-Res 文件）。
     */
    private fun applyQualityVerdict(requested: String, result: SongUrlResult) {
        lastPlayedLevel = result.actualLevel
        lastVerdictRequested = requested
        lastVerdictResult = result
        lastQualityDenial = null
        val access = currentTrack?.let { track ->
            result.qualityAccess?.takeIf { it.accountRevision == qualityAccountRevision(track.source) }
        }
        val verdict = QualityAssessment.assess(
            requested = requested,
            granted = result.actualLevel,
            br = result.br,
            type = result.type,
            songMaxLevel = catalogQuality(currentTrack, result),
            // v2.2.1 · P0：QQ 前缀 / 离线 key 反推出的档位是**证据**，允许它触发诚实的「已降级」。
            levelFromFile = result.levelFromFile,
            access = access,
        )
        // v2.2.1 · P0：记下这条链上确实取到过 URL 的档位，供「音质路径取不到链」时回退。
        if (result.levelFromFile) lastGoodLevel = result.actualLevel
        // v2.2.1 · P0：降级状态持久化 —— 只记「确实低于请求档位」的情况，
        // 不记等于请求的情况（否则一次成功就会把上限钉死在当前档位）。
        val reqIdx = qualityApiLevels.indexOf(requested)
        val gotIdx = qualityApiLevels.indexOf(result.actualLevel)
        if (reqIdx >= 0 && gotIdx >= 0 && gotIdx < reqIdx) {
            currentTrack?.let { qualityCeiling.remember(it.tag, result.actualLevel, System.currentTimeMillis()) }
        }
        currentQualityIndex.value = verdict.displayIndex
        qualityStatus.value = verdict.status
        // 码率与档位同源（就是上面那次 assess 用的 result.br），所以在这里一起写。
        // 0 = 这条链没给出码率（离线兜底 / B 站音频区 / 取链失败），UI 会据此不显示。
        currentBitrate.value = result.br
        // v2.1.4 · 诊断：把「这一次到底拿到了什么」打成一行。
        // 起因是用户报「选了超清母带却只出极高」—— 而档位标签显示的是**请求档位**，
        // 没有这一行就分不清「真的只拿到 320k」还是「拿到了高档位、只是界面没体现」。
        // Log.i（不是 Log.d）是有意的：release 包里也能读到，用户不必装 debug 包。
        Log.i(
            "PlayerViewModel",
            "quality verdict requested=$requested granted=${result.actualLevel}" +
                " br=${result.br} type=${result.type} songMax=${result.songMaxLevel}" +
                " -> displayIdx=${verdict.displayIndex} status=${verdict.status}",
        )
    }

    /** 偏好档位变化后重算状态（不重新取链，避免每次改设置都重播当前歌）。 */
    private fun refreshQualityVerdict() {
        val result = lastVerdictResult ?: return
        applyQualityVerdict(lastVerdictRequested, result)
    }

    /**
     * 设置页改动音质偏好后调用（Bug1-A）。
     *
     * 1. 先刷新 preferredQualityIndex / qualityStatus，让播放器标签立刻反映偏好变化；
     * 2. 若当前有歌在播、**且生效档位确实变化**，按新档位对当前歌重新取链播放。
     *    生效档位没变时直接返回——否则每次改设置都会把当前歌从头重播一次。
     */
    fun onQualityPreferenceChanged() {
        val prefs = getApplication<Application>().getSharedPreferences("ncrust_settings", 0)
        val newLevel = effectivePreferredLevel(prefs)
        preferredQualityIndex.value = qualityApiLevels.indexOf(newLevel).coerceAtLeast(0)
        refreshQualityVerdict()

        if (!showPause.value) return
        val sid = currentSongId.value ?: return
        if (sid <= 0L) return
        if (newLevel == lastRequestedLevel) return
        playSong(
            sid,
            title = currentSongName.value ?: "",
            artist = currentSongArtist.value ?: "",
            artworkUrl = currentSongArtwork.value ?: "",
            quality = newLevel,
            // v2.1.0 · C：换档重播必须带上**当前歌的音源** —— 不然 QQ 曲目会去 ncm 取链。
            sourceKey = currentSongSourceKey,
            sourceId = currentSongSourceId,
            mediaId = currentSongMediaId,
            privilege = lastSongPrivilege,
            // v2.2.1 · P0：用户手动切档 —— 清零重试额度（用户有权重新试探），
            // 且这条路径上的取链失败**不得**触发跳歌。
            origin = PlayOrigin.QUALITY_SWITCH,
        )
    }

    /**
     * P1：**大屏模式就地切换音质**（不再"跳设置页"）。
     *
     * 复用设置页那条现成通道，一处逻辑两处入口：
     *  1. 写**当前网络对应**的那一项偏好（Wi-Fi → `wifi_quality`，移动网络 → `mobile_quality`），
     *     与 UserScreen 的两个下拉完全一致 —— 否则在 Wi-Fi 下改的档位会污染移动网络的偏好；
     *  2. 复用 [onQualityPreferenceChanged]：只改偏好 + **档位真变了才**重新取链，
     *     不会因为点一次音质就把当前歌从头重播。
     *
     * 调用方（播放器里的音质选择器）因此不需要自己读/写 prefs，也不需要判断网络类型。
     */
    /**
     * P1：读**当前生效**的偏好档位（按当前网络在 `wifi_quality` / `mobile_quality` 里二选一），
     * 供大屏模式的就地选择器回显。
     *
     * 必须现读，不能直接用 [preferredQualityIndex]：那个 StateFlow 是"最近一次已知值"，
     * 只在播放歌曲 / 改过设置时刷新，冷启动后仍是默认档 3（无损）——
     * 实测 PCL110：偏好其实是「超清母带」，选择器却把「无损」高亮成当前项。
     * 顺带把读到的值写回 StateFlow，让别处读到的也是一致的。
     */
    fun currentQualityPreferenceIndex(): Int {
        val prefs = getApplication<Application>().getSharedPreferences("ncrust_settings", 0)
        val index = qualityApiLevels.indexOf(effectivePreferredLevel(prefs)).coerceAtLeast(0)
        preferredQualityIndex.value = index
        return index
    }

    /**
     * v2.1.4：当前正在播放的曲目，**只给 debug 取链诊断用**。
     *
     * 存在的理由：诊断必须拿到 `sourceId`（songmid）与 `mediaId`（media_mid），
     * 而这两个字段是 private 的 —— 它们只在开播与取链之间传递，没有任何 UI 订阅。
     * 与其让诊断再搜一次歌（那会引入「诊断的曲目与正在播的不是同一首」这个新变量），
     * 不如把 ref 原样交出去。release 包里没有调用方（入口整行不挂载）。
     */
    fun currentSongForDiagnostics(): SongItem? {
        val id = currentSongId.value ?: return null
        return songRefOf(
            MusicSource.fromKey(currentSongSourceKey),
            id,
            currentSongSourceId,
            currentSongMediaId,
        ).copy(
            name = currentSongName.value.orEmpty(),
        )
    }

    /**
     * v2.1.4：最近一次取链判定的输入与结果，**只给 debug 取链诊断用**。
     *
     * 分开报 requested / granted 是刻意的：这两行对不上，就说明「界面显示的档位」
     * 与「真正拿到的文件」不是一回事 —— 那正是用户报「选了母带却只能出极高」时
     * 最需要先排除的一种可能。
     */
    fun lastVerdictRequestedForDiagnostics(): String = lastVerdictRequested

    fun lastPlayedLevelForDiagnostics(): String = lastPlayedLevel

    internal fun currentPlaybackQualityLevel(): String? = lastVerdictResult?.let {
        QualityAssessment.measuredLevel(it.br, it.type) ?: it.actualLevel
    }

    fun lastVerdictResultForDiagnostics(): SongUrlResult? = lastVerdictResult

    fun setQualityPreference(index: Int) {
        if (index !in qualityApiLevels.indices) return
        // playSong cancels the old retry only if the effective level changes.
        // v2.2.1 · P0：用户手动选档位 = 重新试探 ⇒ 清掉本曲的降级上限与重试计数。
        qualityCeiling.clear(currentTrack?.toString() ?: "")
        qualityRetryGuard.resetAll()
        autoSkipGuard.onUserAction()
        // v3.2.0 · P0：用户手动改档位 = 他有权重新试一次 ⇒ 取链网络重试额度一并清零。
        urlRetryGate.onUserAction()
        val prefs = getApplication<Application>().getSharedPreferences("ncrust_settings", 0)
        prefs.edit()
            .putInt(if (isOnWifi()) "wifi_quality" else "mobile_quality", index)
            .apply()
        onQualityPreferenceChanged()
    }

    /** Actual track changes and explicit replays reset report deduplication together. */
    private fun beginListening(songId: Long, restart: Boolean = false) {
        if (listeningClock.begin(songId, restart)) {
            lastReportedSongId = -1L
            lastStartReportedSongId = -1L
        }
    }

    /**
     * 开始播一首就发 startplay（听歌打卡的第一步，让这首歌进「最近播放」）。
     *
     * 播放状态和媒体项切换都会触发检查。只有 Media3 正在播放这首曲目时才上报，
     * 包括已经处于播放态的无缝接续。准备好但仍暂停的曲目等实际起播再上报。
     *
     * 与其他上报同一条抑制规则：试听片段不发 —— 45 秒片段不该进「最近播放」。
     * 试听标记由账号侧接线（`currentIsTrial`），本函数只留出这一个判定位置，
     * 不另立一套判据。
     */
    private fun reportStartplay(songId: Long) {
        // 试听片段不是一次完整播放：与 80% / 自然结束同一条门控，绝不进「最近播放」。
        // 车机路径的试听标记随实际切换到的媒体项发布。
        if (currentIsTrial.value || !currentContentKnown) return
        if (songId <= 0 || songId == lastStartReportedSongId) return
        val service = PlaybackService.instance ?: return
        if (!service.player.isPlaying || service.playingTrackKey()?.id != songId) return
        lastStartReportedSongId = songId
        // startplay 的字段里没有 wifi（参考实现如此），所以这里不传网络状态。
        PlayReporter.reportStart(songId)
    }

    private fun reportCompletionIfListened(durationMs: Long) {
        val songId = currentSongId.value ?: return
        if (songId <= 0L || songId == lastReportedSongId || currentIsTrial.value || !currentContentKnown) return
        val listenedMs = listeningClock.playedMs(songId)
        if (!PlayReporter.reachedCompletion(listenedMs, durationMs)) return
        lastReportedSongId = songId
        PlayReporter.reportPlay(songId, listenedMs, isWifi = isOnWifi())
    }

    private fun isOnWifi(): Boolean {
        val cm = getApplication<Application>().getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
        return cm.getNetworkCapabilities(cm.activeNetwork)
            ?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true
    }

    fun playSong(
        songId: Long,
        title: String = "",
        artist: String = "",
        artworkUrl: String = "",
        quality: String = "",
        // v2.1.0 · C：音源三件套。默认值 = ncm，因此所有既有调用点**零改动**且行为不变。
        // 只有 qm 的曲目需要显式带上（它必须要 songmid 才能取链）。
        sourceKey: String? = null,
        sourceId: String? = null,
        mediaId: String? = null,
        // B4 续播：-1 = 自动（读这首歌的进度记录）；>= 0 = 显式指定起播位置。
        // 显式传值的唯一场景是「播放失败降档重试」—— 那时必须沿用**当前**进度，
        // 不能退回记录里的旧位置，否则听感上会倒退一截。
        startPositionMs: Long = -1L,
        // v2.2.1 · P0：本次开播的**来源**。默认 USER 让所有既有调用点零改动，
        // 而失败处理据此把「音质问题」与「播放问题」分开（见 [handlePlaybackError]）。
        origin: PlayOrigin = PlayOrigin.USER,
        // 移植 981e9b3：歌曲详情的 privilege（无版权判定靠 st）。默认 null 让既有调用点零改动。
        privilege: SongPrivilege? = null,
        roomGeneration: Long? = null,
        startPlaying: Boolean = true,
        resumeFileVariant: String? = null,
        serviceRecoveryDeadlineMs: Long? = null,
    ) {
        fun roomStillOwnsRequest() = roomGeneration == null ||
            com.takahashirinta.ncrust.listen.TogetherSession.isCurrentFollow(roomGeneration)
        fun withinServiceRecoveryWindow() =
            serviceRecoveryDeadlineMs == null || System.currentTimeMillis() < serviceRecoveryDeadlineMs
        if (!roomStillOwnsRequest() || !withinServiceRecoveryWindow()) return
        if (origin == PlayOrigin.USER || origin == PlayOrigin.AUTO_NEXT) {
            if (serviceRecoveryDeadlineMs == null) revokeServiceResumeForNewSelection()
            listeningClock.restartOnNextBegin(songId)
        }
        playbackRetries.cancel()
        // Before changing the revision, check if a retry or quality switch must
        // inherit the pending selection. Never clear a track that is still audible.
        val replacesSelection = origin != PlayOrigin.QUALITY_SWITCH && origin != PlayOrigin.QUALITY_RETRY
        val waitForSelection = replacesSelection || serviceRecoveryDeadlineMs != null ||
            PlaybackService.instance?.hasPendingAppSelection() == true
        val fetchVersion = playGate.next()
        playJob?.cancel()
        invalidatePreload()
        latestPlaySongId = songId
        lastPlayOrigin = origin
        // 切歌即复位试听标记；真正的判定在拿到 URL 之后。
        currentIsTrial.value = false
        currentContentKnown = false
        // 队列里的 SongItem 带 privilege，但降档重试 / 预载接管只带 id —— 用小表桥接。
        val effectivePrivilege = privilege ?: privilegeBySongId[songId]
        lastSongPrivilege = effectivePrivilege
        if (privilege != null) {
            if (privilegeBySongId.size > 128) privilegeBySongId.clear()
            privilegeBySongId[songId] = privilege
        }
        // 计数清零条件（写死在这里，别处不许发明）：
        //  · 用户手动点播 / 手动切歌 → 自动跳歌计数清零；
        //  · 用户手动改音质        → 重试额度与「试过的档位」清零（用户有权重新试探）。
        //  · v3.2.0 新增：**换歌**（不是重试同一首）→ 取链网络重试额度清零。
        //    注意判据是 `origin != QUALITY_RETRY` 而不是「是不是用户点的」：
        //    自动接续 / 预载接管同样是**另一首歌**，那首歌该有自己的额度。
        when (origin) {
            PlayOrigin.USER -> {
                autoSkipGuard.onUserAction()
                urlRetryGate.onUserAction()
                networkWait.reset()
            }

            PlayOrigin.QUALITY_SWITCH -> {
                qualityRetryGuard.resetAll()
                urlRetryGate.onUserAction()
                networkWait.reset()
            }

            else -> Unit
        }
        // v4.1.7：**换歌**（不是同曲重试）也结束上一轮的等待窗口 —— 新歌有自己的 10 分钟额度。
        if (origin != PlayOrigin.QUALITY_RETRY) networkWait.reset()
        val track = TrackKey.of(sourceKey, songId, sourceId, mediaId)
        if (origin != PlayOrigin.QUALITY_RETRY) urlRetryGate.onNewSong(track.tag)
        // 换歌（含用户手点）时忘掉上一首的「最后成功档位」。
        if (origin != PlayOrigin.QUALITY_RETRY) lastGoodLevel = ""
        // v2.1.0 · C：记住当前歌的音源身份 —— 取链、歌词、媒体通知都要用它路由。
        // v2.1.5：只此一处写 [currentTrack]，三个音源字段都是它的只读派生值。
        currentTrack = track
        recovery.begin(wanted = startPlaying)
        showPause.value = startPlaying
        // Tell the UI which song was requested before any IO. Never leave old audio playing
        // beneath a new request, or reuse the old duration/position when that request fails.
        if (waitForSelection) {
            PlaybackService.instance?.waitForPlaybackSelection(fetchVersion, roomGeneration, startPlaying, serviceRecoveryDeadlineMs)
        }
        if (replacesSelection) {
            playingIdentity.clear()
            currentPosition.value = 0L
            duration.value = 0L
            progress.value = 0f
            isPlaying.value = false
        }
        currentSongName.value = title
        currentSongArtist.value = artist
        currentSongArtwork.value = artworkUrl
        currentSongId.value = songId
        queue.showSelection(track)
        isBuffering.value = true
        lyricCoordinator.onTrackChanged(track)
        val ref = songRefOf(track.source, songId, sourceId, mediaId)
        Log.i(
            TAG_TRACK,
            "playSong -> currentTrack=$track"
        )
        // 取链和歌词并行，取链重试可以独立取消。
        startAuxiliaryLoad(track, artworkUrl)
        needsPreload = false
        refreshGaplessSetting()

        val app = getApplication<Application>()
        val prefs = app.getSharedPreferences("ncrust_settings", 0)
        val requestedQuality = if (quality.isNotEmpty()) quality else effectivePreferredLevel(prefs)
        // v2.2.1 · P0：**自动路径不得自己升回原档位**。
        // 只有用户在列表/队列里点播（USER）与手动切档（QUALITY_SWITCH）才照请求走；
        // 自动接续 / 降档重试 / 预载接管一律不超过本曲记住的上限。
        val selectedQuality = when (origin) {
            PlayOrigin.USER, PlayOrigin.QUALITY_SWITCH -> requestedQuality
            else -> qualityCeiling.effectiveRequest(
                preferred = requestedQuality,
                key = track.tag,
                ladderLowToHigh = qualityApiLevels,
                nowMs = System.currentTimeMillis(),
            )
        }
        if (selectedQuality != requestedQuality) {
            Log.i(
                "PlayerViewModel",
                "quality ceiling applied: preferred=$requestedQuality -> $selectedQuality (origin=$origin)",
            )
        }
        val qIdx = qualityApiLevels.indexOf(selectedQuality).coerceAtLeast(0)
        lastRequestedLevel = selectedQuality

        // B4：决定这首歌的起播位置。没有记录（或已播完被清除）就是 0 —— 即
        // 「每首歌自动从 0 分 0 秒播放对齐」；有记录则从上次退出点续播。
        val resumeMs = if (startPositionMs >= 0) startPositionMs
        else PlaybackStateManager.getSongPosition(app, songId)
        val cachedSeek = if (resumeMs > 0L) CachedSeek(resumeFileVariant) else null
        latestRetryRequest = RetryRequest(
            track, fetchVersion, title, artist, artworkUrl, resumeMs, effectivePrivilege, roomGeneration, startPlaying, resumeFileVariant,
            serviceRecoveryDeadlineMs,
        )
        currentPosition.value = resumeMs
        resumedFromMs.value = resumeMs
        fun announceResume(positionMs: Long) {
            if (positionMs <= 0L || roomGeneration != null) return
            val text = stringsForCode(getSavedLanguageCode(app)).resumeFromFormat(formatDuration(positionMs))
            Toast.makeText(app, text, Toast.LENGTH_SHORT).show()
        }
        if (resumeFileVariant == null) announceResume(resumeMs)
        fun startPositionForFile(variant: String): Long {
            val position = if (matchesPlaybackFileVariant(resumeFileVariant, variant)) resumeMs else {
                PlaybackStateManager.clearSongPosition(getApplication(), songId)
                currentPosition.value = 0L
                resumedFromMs.value = 0L
                0L
            }
            latestRetryRequest = latestRetryRequest?.copy(positionMs = position, resumeFileVariant = variant)
            if (resumeFileVariant != null) announceResume(position)
            return position
        }
        // 显式传入 quality 的调用来自「播放失败降档重试」，那不是用户偏好，不能覆盖偏好档位。
        if (quality.isEmpty()) preferredQualityIndex.value = qIdx
        currentQualityIndex.value = qIdx
        qualityStatus.value = QualityStatus.NORMAL
        // 与上面两行同一次「先复位、等取链结论」—— 不复位的话新歌开播前会短暂挂着
        // 上一首的码率（那正是「界面显示的歌与耳朵听到的不一致」的形状）。
        currentBitrate.value = 0L

        // Fast path: URL was preloaded and cached for THIS requested level — skip network round-trip.
        // 缓存条目带档位:播放失败降档重试时,绝不会把上一档(可能已证明播不出声)的 URL 原样喂回。
        val cachedEntry = freshPreload(track, selectedQuality)?.takeUnless {
            cachedSeek != null && !NetworkAvailability.isOnline(app)
        }
        if (cachedEntry != null) {
            val cachedResult = cachedEntry.asResult()
            val entitlement = classifyEntitlement(track.source, cachedResult, selectedQuality, effectivePrivilege)
            when (entitlement?.let(::actionFor)) {
                EntitlementAction.SKIP_TRIAL -> {
                    val reason = (entitlement as PlaybackEntitlement.Trial).reason
                    skipTrialForSelection(track, title, reason, roomGeneration)
                    return
                }
                EntitlementAction.STOP -> {
                    // 缓存里是一条可播放 URL，理论上不会走到这里；保守地停下来问用户。
                    onUrlUnavailable(songId, selectedQuality, origin, null)
                    return
                }
                else -> Unit
            }
            recovery.resolved()
            applyQualityVerdict(selectedQuality, cachedResult)
            entitlement?.let { applyPlayableEntitlement(songId, it, cachedResult.actualLevel) }
            // v3.1.0 · P0-A：`resetLyricsForNewSong()` 与取词都已在 startAuxiliaryLoad 里
            // 于本函数**开头**做过一次。这里再 reset 会把已经落地的歌词（本地缓存命中时
            // 可能只要几毫秒）清掉 —— 那正是「切歌瞬间歌词闪一下空白」的形状。
            currentSongId.value = songId
            currentSongName.value = title
            currentSongArtist.value = artist
            currentSongArtwork.value = artworkUrl
            val content = cachedResult.offlineContent()
            val position = startPositionForFile(content.variant)
            val intent = com.takahashirinta.ncrust.player.PlaybackCommands.intent(getApplication()).apply {
                putExtra("playRevision", playGate.current)
                roomGeneration?.let {
                    putExtra("roomGeneration", it)
                    putExtra("startPlaying", startPlaying)
                }
                putExtra("url", cachedEntry.url)
                putExtra("title", title)
                putExtra("artist", artist)
                putExtra("artwork", artworkUrl)
                putExtra("songId", songId)
                putExtra("startPositionMs", position)
                PlaybackCommands.putFileContent(this, content)
                // v2.1.0 · C：音源身份随 Intent 一起交给 PlaybackService（车机/通知要用）
                putExtra("sourceKey", ref.source)
                putExtra("sourceId", sourceId)
                putExtra("mediaId", mediaId)
            }
            submitResolvedPlayback(intent, startPlaying)
            return
        }

        // A first lookup can outlive the visible activity. Give the service the selection
        // while the user can still start it, without waiting for a playable URL.
        if (startPlaying && PlaybackService.instance == null) {
            val pending = PlaybackCommands.intent(app).apply {
                putExtra("action", "wait_for_url")
                putExtra("playRevision", fetchVersion)
                roomGeneration?.let { putExtra("roomGeneration", it) }
                putExtra("title", title)
                putExtra("artist", artist)
            }
            // A revoked request must be able to exit without posting a notification.
            try {
                app.startService(pending)
            } catch (e: IllegalStateException) {
                Log.w(TAG_TRACK, "Cannot start lookup service in background", e)
            }
        }
        val account = track.source.playbackAccountRevision()
        fun ownsSelection() = playGate.isCurrent(fetchVersion) && roomStillOwnsRequest() && withinServiceRecoveryWindow()
        fun restartWithCurrentAccount(): Boolean {
            if (track.source.playbackAccountRevision() == account) return false
            Log.i(TAG_TRACK, "fetch discarded after login changed: songId=$songId gen=$fetchVersion")
            playSong(
                songId, title, artist, artworkUrl, quality,
                sourceKey = ref.source, sourceId = sourceId, mediaId = mediaId,
                startPositionMs = resumeMs, origin = origin, privilege = effectivePrivilege,
                roomGeneration = roomGeneration, startPlaying = startPlaying, resumeFileVariant = resumeFileVariant,
                serviceRecoveryDeadlineMs = serviceRecoveryDeadlineMs,
            )
            return true
        }

        playJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                val outcome = fetchUrlOfflineFirst(ref, selectedQuality, cachedSeek) {
                    ownsSelection() && track.source.playbackAccountRevision() == account
                }
                withContext(Dispatchers.Main) {
                    if (!ownsSelection()) {
                        Log.i(
                            TAG_TRACK,
                            "fetch discarded after selection changed: songId=$songId gen=$fetchVersion current=${playGate.current}",
                        )
                        return@withContext
                    }
                    if (restartWithCurrentAccount()) return@withContext
                    val result = outcome.result
                    if (result == null) {
                        onUrlUnavailable(songId, selectedQuality, origin, outcome.failure)
                        return@withContext
                    }
                    val entitlement = classifyEntitlement(track.source, result, selectedQuality, effectivePrivilege)
                    if (entitlement != null && actionFor(entitlement) == EntitlementAction.SKIP_TRIAL) {
                        val reason = (entitlement as PlaybackEntitlement.Trial).reason
                        skipTrialForSelection(track, title, reason, roomGeneration)
                        return@withContext
                    }
                    recovery.resolved()
                    applyQualityVerdict(selectedQuality, result)
                    entitlement?.let { applyPlayableEntitlement(songId, it, result.actualLevel) }
                    currentSongId.value = songId
                    currentSongName.value = title
                    currentSongArtist.value = artist
                    currentSongArtwork.value = artworkUrl

                    val content = result.offlineContent()
                    val position = startPositionForFile(content.variant)
                    val intent = com.takahashirinta.ncrust.player.PlaybackCommands.intent(getApplication()).apply {
                        putExtra("playRevision", playGate.current)
                        roomGeneration?.let {
                            putExtra("roomGeneration", it)
                            putExtra("startPlaying", startPlaying)
                        }
                        putExtra("url", result.url)
                        putExtra("title", title)
                        putExtra("artist", artist)
                        putExtra("artwork", artworkUrl)
                        putExtra("songId", songId)
                        putExtra("startPositionMs", position)
                        PlaybackCommands.putFileContent(this, content)
                        putExtra("sourceKey", ref.source)
                        putExtra("sourceId", sourceId)
                        putExtra("mediaId", mediaId)
                    }
                    submitResolvedPlayback(intent, startPlaying)
                }
            } catch (e: kotlinx.coroutines.CancellationException) {
                // v2.1.5：协程取消**不是**错误，必须原样抛出。
                // 真机日志（S6 · 跨源切歌）实证：取链被 playJob?.cancel() 取消后
                // 这里打出了 `E PlayerViewModel: fetchUrl failed /
                // kotlinx.coroutines.JobCancellationException` —— 一条把正常控制流
                // 报成故障的噪声日志，会掩盖真正的取链失败。
                throw e
            } catch (e: Exception) {
                Log.e("PlayerViewModel", "fetchUrl failed", e)
                withContext(Dispatchers.Main) {
                    if (ownsSelection() && !restartWithCurrentAccount()) {
                        onUrlUnavailable(songId, selectedQuality, origin, ResolveFailure(ResolveFailureKind.NETWORK, track.source))
                    }
                }
            } finally {
                if (!roomStillOwnsRequest()) withContext(kotlinx.coroutines.NonCancellable + Dispatchers.Main) {
                    if (playGate.isCurrent(fetchVersion)) isBuffering.value = false
                }
            }
        }
    }

    /** 在线先取链，离线只查缓存。已保存的断点优先使用同版本的完整缓存。 */
    private suspend fun fetchUrlOfflineFirst(
        ref: SongItem,
        level: String,
        seek: CachedSeek? = null,
        ownsResult: () -> Boolean,
    ): ResolveOutcome {
        val app = getApplication<Application>()
        val songId = ref.id
        return com.takahashirinta.ncrust.player.resolveOfflineFirst(
            online = NetworkAvailability.isOnline(app),
            source = TrackKey.of(ref.source, ref.id).source,
            offline = {
                OfflineUrlStore.recallPlaybackResult(
                    app, songId, level, preferNonPreview = !trialPlaybackEnabled(), seek = seek,
                )
            },
            preferredFile = { trialPlaybackEnabled() || it.offlineContent().kind != OfflineContent.TRIAL },
            network = {
                val outcome = SourceRouter.resolveUrlOutcome(ref, level)
                currentCoroutineContext().ensureActive()
                val result = outcome.result
                if (result != null && ownsResult()) ResolveOutcome.ok(OfflineUrlStore.rememberResult(app, result))
                else outcome
            },
        )
    }

    /**
     * v2.2.1 · P0：取链彻底失败（所有档位都没有可播放 URL）时的分流。
     *
     * 这是「**音质切换失败 ≠ 播放失败**」这条铁律的落点，也是自动跳歌熔断的唯一入口。
     * 旧实现在这里无条件 `onUnplayableCallback()`（= 跳下一首），于是：
     *  · 用户切一下音质、恰好那一档取不到链 → 这首歌被跳过；
     *  · 整条队列都取不到链 → 5 首/秒 的无限跳歌（用户报的「不关应用就一直切」）。
     */
    private fun onUrlUnavailable(
        songId: Long,
        requested: String,
        origin: PlayOrigin,
        /**
         * v3.2.0 · P0：失败的分类。`null` 只可能来自旧调用点（离线兜底那条路），
         * 按 [ResolveFailureKind.UNKNOWN] 处理 —— 保守的那一侧（不跳歌）。
         */
        failure: ResolveFailure? = null,
    ) {
        val effective = failure ?: ResolveFailure(
            ResolveFailureKind.UNKNOWN,
            SourceIds.sourceOfId(songId),
        )
        when (effective.kind) {
            ResolveFailureKind.NEED_LOGIN, ResolveFailureKind.NEED_VIP, ResolveFailureKind.NEED_PURCHASE,
            ResolveFailureKind.REGION_LOCKED, ResolveFailureKind.COPYRIGHT_GONE, ResolveFailureKind.AUTH_EXPIRED -> {
                currentTrack?.takeIf { it.id == songId && it.source == effective.source }?.let { track ->
                    qualityAccountRevision(track.source)?.let { revision ->
                        lastQualityDenial = QualityAccessEvidence(
                            revision, observed = mapOf(requested to QualityStatus.NO_ENTITLEMENT),
                        )
                    }
                }
            }
            else -> Unit
        }
        val networkFailure = effective.kind == ResolveFailureKind.NETWORK
        recovery.failed(networkFailure)
        isBuffering.value = false
        if (networkFailure) {
            handleNetworkFailure(songId, requested, effective)
            return
        }
        Log.w(
            "PlayerViewModel",
            "no playable url songId=$songId requested=$requested origin=$origin " +
                "(${effective.diag()}) " +
                "(retryAttempts=${qualityRetryGuard.attemptsForCurrentSong()})",
        )
        // 判据抽在 PlaybackGuard.kt 里（纯函数 + 单测），这里只消费它 ——
        // 「哪些来源可以跳歌」这件事本身是被测过的，不是散在各处的 if。
        if (!maySkipOnUrlFailure(origin)) {
                // 音质路径：回退到本会话里最后一个确实取到过链的档位继续播；
                // 没有可回退的档位就停下等用户 —— **绝不跳歌**。
                val fallback = lastGoodLevel.takeIf { it.isNotEmpty() && it != requested }
                if (fallback != null) {
                    Log.w("PlayerViewModel", "quality path has no url at $requested, falling back to $fallback")
                    playSong(
                        songId,
                        title = currentSongName.value ?: "",
                        artist = currentSongArtist.value ?: "",
                        artworkUrl = currentSongArtwork.value ?: "",
                        quality = fallback,
                        startPositionMs = currentPosition.value,
                        sourceKey = currentSongSourceKey,
                        sourceId = currentSongSourceId,
                        mediaId = currentSongMediaId,
                        origin = PlayOrigin.QUALITY_RETRY,
                        privilege = lastSongPrivilege,
                        serviceRecoveryDeadlineMs = latestRetryRequest?.serviceRecoveryDeadlineMs,
                    )
                } else {
                    stopForQualityFailure(songId, "请求档位 $requested 取不到可播放链接")
                }
        } else {
            // ===== v3.2.0 · P0：失败路径**分离**（铁律 21）=====
            //
            // v3.1.0 在这里无条件「提示 + 跳歌」，于是「VIP 歌曲权限不足」「登录过期」
            // 「网络抖了一下」全部被当成「这首歌没有版权」并被跳过。现在按分类分流，
            // 判据是纯函数 `resolveFailureAction(kind)`（JVM 单测逐条覆盖）。
            when (resolveFailureAction(effective.kind)) {
                // ① 结构性取不到（缺 sourceId / 音源没注册 / 音源被关掉）：
                //    与版权无关，重试一万次也是同一个结果 ⇒ 这才是唯一允许跳歌的一类，
                //    并且仍然要过连续跳歌熔断。
                ResolveFailureAction.SKIP_ALLOWED -> {
                    Log.w(
                        "PlayerViewModel",
                        "unresolvable track songId=$songId (${effective.diag()}) -> skip",
                    )
                    if (queue.canSkipUnplayable(latestRetryRequest?.roomGeneration) && autoSkipGuard.requestAutoSkip()) {
                        Log.w(
                            "PlayerViewModel",
                            "auto skip #${autoSkipGuard.consecutiveSkips} for songId=$songId",
                        )
                        queue.onUnplayable()
                    } else {
                        showResolveFailureHint(effective)
                        stopForQualityFailure(
                            songId,
                            "无法继续自动接续",
                        )
                    }
                }

                // ② 网络失败：**等网络回来**，不跳歌。
                //    v4.1.7 起与上面的 NETWORK 早退分支走**同一套**处置（`handleNetworkFailure`）——
                //    同一个语义在两处各写一遍，必然有一天会漂移。当前只有 NETWORK 会映射到本分支，
                //    它已在上面被拦下，所以这里实际是「映射表将来放宽」时的安全带。
                ResolveFailureAction.RETRY -> handleNetworkFailure(songId, requested, effective)

                // ③ 权限 / 版权 / 读不懂：**停下 + 说清楚原因，绝不跳歌**。
                //    这是本版与 v3.1.0 最大的行为差异，也是用户报的那个 P0 的正面修复。
                ResolveFailureAction.STOP_AND_INFORM -> {
                    showResolveFailureHint(effective)
                    stopForQualityFailure(songId, effective.diag())
                }
            }
        }
    }

    /**
     * 播放出错（设备解码不了 24-bit FLAC / 6 声道 FLAC / 坏链接）时的降档重试。
     *
     * ## v2.2.1 · P0 重写（旧实现是那次级联故障的放大器，逐条对照）
     *
     * | 旧行为 | 后果 | 现在 |
     * |---|---|---|
     * | 下一档由 `lastPlayedLevel`（**实际**档位）算 | 实际档位不随请求变化时形成固定点，永不收敛 | 由 [QualityRetryGuard.decide] 取 `min(请求, 实际)` 再严格降一档，并记住**试过哪些**，绝不重复 |
     * | 无次数上限 | 一首歌能重取 8 次 = 抢 8 次音频焦点 | 单曲上限 3 次（[QualityRetryGuard.MAX_ATTEMPTS_PER_SONG]） |
     * | 不看失败原因 | 输出链已经坏了还在同一实例上重试，必然全败 | [classifyFailure] 分类；SINK 类先把该档标成不可用，并依赖 Service 已 `stop()`（reset sink + 释放焦点） |
     * | 无节流 | 每次重试立刻 `play()` ⇒ 视频被反复打断 | 两次自动重取之间至少 [QualityRetryGuard.MIN_RESTART_INTERVAL_MS] |
     * | 最低档失败 ⇒ `onUnplayable` ⇒ 跳歌 | **音质问题被当成播放问题**，整条队列无限跳 | 自动重试路径**永不跳歌**：熔断后进「暂停 + 错误态」等用户手动操作 |
     */
    private fun handlePlaybackError(songId: Long, failure: PlaybackFailure, url: String?) {
        if (songId <= 0 || songId != currentSongId.value || currentTrack?.id != songId) return
        if (playbackRetries.hasPending) return
        // v4.1.5：**这条 URL 播不出来**才把它从离线兜底里摘掉，判据见 [poisonsOfflineUrl]。
        //
        // 为什么必须带 URL 而不是档位：离线兜底会退化成同一首歌的任意档位，而同一个档位上
        // 的 URL 每 20 分钟就换一条。旧实现记的是「本会话失败的档位」（`failedUrlKeys` 里
        // 存 `song:42:exhigh`），粒度比 URL 粗：换个档位同样被禁，换条新 URL 也解不开。
        // 现在标记跟着「实际起播的那条 URL」走，重新解析出新 URL 即自动恢复
        // （`OfflineUrlIndex.put` 里「URL 变了就解除」那条），真的播出声了也会恢复
        // （`PlaybackService.onIsPlayingChanged`）。
        if (url != null && poisonsOfflineUrl(failure)) {
            OfflineUrlStore.setPlaybackUsable(url, false)
            // 只打 key（`song:42:lossless`），**不打 URL** —— 播放 URL 带签名与 authSecret。
            Log.w(
                "PlayerViewModel",
                "offline url dropped songId=$songId code=${failure.errorCodeName} key=${OfflineKeys.keyOf(url)}",
            )
        }
        if (failure.looksLikeSource) {
            val service = PlaybackService.instance
            if (service?.controllerOwnsQueue == true || service?.waitingForUncachedAudio == true) {
                isPlaying.value = false
                return
            }
            currentTrack?.let(preloadCache::remove)
            latestRetryRequest = latestRetryRequest?.copy(positionMs = currentPosition.value)
            onUrlUnavailable(songId, lastRequestedLevel, lastPlayOrigin,
                ResolveFailure(ResolveFailureKind.NETWORK, currentTrack!!.source))
            return
        }
        val kind = classifyFailure(failure)
        val now = System.currentTimeMillis()

        // 同一首歌的自动重试计数（换歌才清零）。
        qualityRetryGuard.onNewSong(currentTrack?.toString() ?: songId.toString())
        qualityRetryGuard.onFailure(now)

        // 同一 (歌 @ 档位) 在 1.5s 内的重复错误视为同一次故障 —— ExoPlayer 在拆链时
        // 可能连报几次致命错误，不能各算一次重试额度。
        val dedupeKey = "$songId@${lastRequestedLevel.ifEmpty { lastPlayedLevel }}"
        if (dedupeKey == lastErrorKey && now - lastErrorHandledAt < 1_500L) return
        lastErrorKey = dedupeKey
        lastErrorHandledAt = now

        // 输出链故障：本档已经被证明会打坏 AudioSink，本首歌内不要再碰它。
        // 实测触发者是 QQ 的「臻品音质」档（Q001 = 6 声道 FLAC）：media3 的
        // ChannelMixingMatrix 没有 6→1 的系数，抛异常后 sink 不可恢复。
        if (kind == FailureKind.SINK) {
            qualityRetryGuard.markUnusable(lastPlayedLevel.ifEmpty { lastRequestedLevel })
        }

        val decision = qualityRetryGuard.decide(
            requested = lastRequestedLevel.ifEmpty { lastPlayedLevel },
            actual = lastPlayedLevel,
            ladder = qualityRetryLadder,
            nowMs = now,
        )
        Log.w(
            "PlayerViewModel",
            "playback error songId=$songId level=$lastPlayedLevel kind=$kind " +
                "cause=${failure.causeClass}: ${failure.causeMessage} -> ${decision.action} " +
                "${decision.nextLevel ?: ""} (${decision.reason})",
        )

        when (decision.action) {
            GuardAction.RETRY -> {
                // 音频焦点节流：不足 10s 就先等，绝不立刻再 play() 一次。
                schedulePlaybackRetry(songId, decision.nextLevel ?: return, decision.delayMs, qualityRetry = true)
            }

            GuardAction.STOP_AND_WAIT, GuardAction.SKIP_ALLOWED -> {
                // 退无可退：**不跳歌**。回到本条链路上最后一个确实播出过声的档位接着播；
                // 连那个都没有，就停下来进错误态，等用户手动操作。
                val fallback = lastGoodLevel.takeIf { it.isNotEmpty() && it != lastPlayedLevel }
                if (fallback != null && lastPlayOrigin == PlayOrigin.QUALITY_RETRY) {
                    Log.w("PlayerViewModel", "quality retry exhausted, falling back to last good level=$fallback")
                    playSong(
                        songId,
                        title = currentSongName.value ?: "",
                        artist = currentSongArtist.value ?: "",
                        artworkUrl = currentSongArtwork.value ?: "",
                        quality = fallback,
                        startPositionMs = currentPosition.value,
                        sourceKey = currentSongSourceKey,
                        sourceId = currentSongSourceId,
                        mediaId = currentSongMediaId,
                        origin = PlayOrigin.QUALITY_RETRY,
                        privilege = lastSongPrivilege,
                    )
                } else {
                    stopForQualityFailure(songId, decision.reason)
                }
            }
        }
    }

    /**
     * v2.2.1 · P0：**有界失败的终点** —— 暂停 + 错误态，等用户手动操作。
     *
     * 这是「禁止无限循环」这条铁律的落点：无论失败多少次，最终一定走到这里，
     * 而不是继续重试、更不是跳到下一首。暂停同时让 media3 释放它持有的音频焦点，
     * 用户正在看的视频不再被打断。
     */
    private fun stopForQualityFailure(songId: Long, reason: String) {
        playbackRetries.cancel()
        if (PlaybackService.instance?.isPlayingControllerSelection == true) {
            recovery.resolved(wanted = true)
            networkWait.reset()
            isBuffering.value = false
            isPlaying.value = true
            return
        }
        Log.w(
            "PlayerViewModel",
            "quality pipeline gave up for songId=$songId: $reason — pausing for user action",
        )
        isBuffering.value = false
        recovery.failed(false)
        showPause.value = false
        isPlaying.value = false
        qualityStatus.value = QualityStatus.DOWNGRADED
        // 已经没有任何文件在播（这条链彻底放弃），码率随之作废 —— 挂着一个「刚失败那条链」
        // 的码率会让人以为还在放。
        currentBitrate.value = 0L
        // 静音停下（保留当前歌与队列，用户点一下就能重来）。
        val intent = com.takahashirinta.ncrust.player.PlaybackCommands.intent(getApplication()).apply {
            putExtra("action", "pause_failed")
            putExtra("playRevision", playGate.current)
        }
        runCatching { getApplication<Application>().startService(intent) }
    }

    /**
     * v4.1.7 · P0：**网络型失败的唯一处置**。
     *
     * 旧行为（真机日志见 [NetworkWaitBackoff] 的 KDoc）：3 秒后重试一次、再 3 秒后重试一次，
     * 两次都没链就 `stopForQualityFailure` ⇒ `pause_failed`，于是「熄屏/后台时网络抖一下」
     * 直接变成一次永久暂停，而恢复只能靠 `ConnectivityManager` 发一次 route 变化 ——
     * 「Wi-Fi 一直连着、出口短暂不通」这种最常见的形状永远不会触发那个回调。
     *
     * 现在的行为：按 2s→5s→10s→20s→30s 退避**一直**等到网络回来（10 分钟上限，见
     * [NetworkWaitBackoff.DEFAULT_WINDOW_MS]），期间只把播放器按停、不降级、不清播放意图；
     * 任何一次重试成功即自动续播，用户不需要回来点一下。
     *
     * 注意**不**推进 `playGate`：等待期间用户点别的歌会照常打断这条等待
     * （那条路径会 `invalidatePlaybackIntent` → `networkWait.reset()`），
     * 而 `PlaybackRetryScheduler` 自己也会按代际与身份作废旧的重试。
     */
    private fun handleNetworkFailure(songId: Long, requested: String, failure: ResolveFailure) {
        // 同一次故障可能从两条路各报一次（取链失败 / ExoPlayer 的 IO 错误）。
        // 已经有一次等待中的重试时**不叠加**：叠加会把退避阶梯白推进一格，还会重复按停。
        if (playbackRetries.hasPending) return
        val nowElapsed = android.os.SystemClock.elapsedRealtime()
        val waitMs = networkWait.nextDelay(nowElapsed)
        if (waitMs == null) {
            Log.w(
                "PlayerViewModel",
                "network wait exhausted after ${networkWait.waitedMs(nowElapsed)}ms songId=$songId " +
                    "(${failure.diag()})",
            )
            showResolveFailureHint(failure)
            stopForQualityFailure(
                songId,
                "取链网络失败，等待 " + (NetworkWaitBackoff.DEFAULT_WINDOW_MS / 60_000L) + " 分钟仍未恢复",
            )
            return
        }
        parkForNetworkWait(songId, waitMs, failure)
        schedulePlaybackRetry(songId, requested, waitMs)
    }

    /**
     * v4.1.7 · P0：网络型失败的「靠边等」—— 把播放器按停，但**不放弃**这次播放意图。
     *
     * 与 [stopForQualityFailure] 的三点差别，每一点都是故意的：
     *
     *  1. **不置 [QualityStatus.DOWNGRADED]**：网络断了不是音质问题。旧实现在这里打「已降级」角标，
     *     用户看到的是「音质被降了」，实际只是没网；
     *  2. **不清 [PlaybackRecoveryGate]**：`recovery.waiting` 继续为 true，重试成功后
     *     `recovery.resolved()` 会自动收敛，route 变化那条恢复路径也照旧可用；
     *  3. **只在这首歌确实没有声音时才按停**：当前项还在出声（例如失败的是「下一首」的预载取链）
     *     时按停会把一首好好的歌掐掉 —— 那是比中断更差的体验。
     */
    private fun parkForNetworkWait(songId: Long, waitMs: Long, failure: ResolveFailure) {
        val service = PlaybackService.instance
        val stillAudible = service?.player?.isPlaying == true
        // 还在出声时不改 isPlaying —— UI 与耳朵必须一致，这里只是「不放弃」。
        if (!stillAudible) isPlaying.value = false
        isBuffering.value = false
        qualityStatus.value = QualityStatus.NORMAL
        Log.w(
            "PlayerViewModel",
            "network wait: songId=$songId retry in ${waitMs}ms audible=$stillAudible " +
                "waited=${networkWait.waitedMs(android.os.SystemClock.elapsedRealtime())}ms " +
                "(${failure.diag()})",
        )
        if (stillAudible) return
        val intent = com.takahashirinta.ncrust.player.PlaybackCommands.intent(getApplication()).apply {
            putExtra("action", "pause_failed")
            putExtra("playRevision", playGate.current)
            putExtra("waitingForNetwork", true)
        }
        runCatching { getApplication<Application>().startService(intent) }
    }

    /** Reset the old lyrics before the parallel lyric and cover requests. */
    private fun startAuxiliaryLoad(track: TrackKey, artworkUrl: String) {
        resetLyricsForNewSong()
        val app = getApplication<Application>()
        viewModelScope.launch {
            BoundedParallel.runAll(
                listOf(
                    { fetchLyrics(track) },
                    { ListPrefetch.prefetchCover(app, artworkUrl) },
                ),
            )
        }
    }

    /** Main-thread queue edits revoke both pending requests and the Service slot immediately. */
    fun invalidatePreload() {
        com.takahashirinta.ncrust.player.preloadGeneration.invalidate()
        preloadJob?.cancel()
        preloadJob = null
        preloading = null
        preparedPreload = null
        preloadNetworkMiss = null
        PlaybackService.instance?.discardPreload()
    }

    private fun pendingPreloadRequest() = preloading ?: preparedPreload?.request ?: preloadNetworkMiss

    private fun leaveRoomPlayback(request: RetryRequest) {
        invalidatePlaybackIntent()
        latestRetryRequest = null
        val service = PlaybackService.instance ?: return
        if (service.playingTrackKey() != request.track) return
        val live = service.player
        latestRetryRequest = request.copy(
            revision = playGate.current, roomGeneration = null,
            positionMs = live.currentPosition, startPlaying = live.playWhenReady,
        )
        recovery.begin(wanted = live.playWhenReady)
        recovery.resolved()
        isBuffering.value = service.isActivelyBuffering()
    }

    private fun revalidateAccountPreload(source: MusicSource, revision: Long) {
        PlaybackService.instance?.discardControllerLinksForOldAccount(source, revision)
        val request = pendingPreloadRequest() ?: return
        if (request.track.source != source || request.account == revision) return
        invalidatePreload()
        queue.preloadCurrentSuccessor()
    }

    private fun requestedPreloadLevel(track: TrackKey, usesWifi: Boolean = isOnWifi()): String =
        qualityCeiling.effectiveRequest(
            preferred = effectivePreferredLevel(
                getApplication<Application>().getSharedPreferences("ncrust_settings", 0), usesWifi,
            ),
            key = track.tag,
            ladderLowToHigh = qualityApiLevels,
            nowMs = System.currentTimeMillis(),
        )

    private fun freshPreload(track: TrackKey, quality: String, throughMs: Long = 0L): PreloadCacheEntry? =
        preloadCache[track]?.takeIf {
            it.accountRevision == track.source.playbackAccountRevision() &&
                PreloadCachePolicy.isFresh(it, quality, System.currentTimeMillis() + throughMs, CACHE_TTL_MS)
        }

    fun preloadNextSong(
        songId: Long,
        title: String,
        artist: String,
        artworkUrl: String,
        allowCurrent: Boolean = false,
        // v2.1.0 · C：与 playSong 同一组参数，默认值保证既有调用点零改动。
        sourceKey: String? = null,
        sourceId: String? = null,
        mediaId: String? = null,
        // 移植 981e9b3：预载同样要判定试听（否则「直接跳过试听」会被无缝衔接绕过）。
        privilege: SongPrivilege? = null,
        roomGeneration: Long? = null,
    ) {
        if (!gaplessEnabled || songId <= 0L || PlaybackService.instance?.controllerOwnsQueue == true) return
        if (!TogetherSession.memberPlayback.value.allowsPreload(roomGeneration)) return
        val owner = currentTrack ?: return
        val nextTrack = TrackKey.of(sourceKey, songId, sourceId, mediaId)
        if (!allowCurrent && nextTrack == owner) return
        val quality = requestedPreloadLevel(nextTrack)
        val neteaseSession = if (nextTrack.source == MusicSource.NETEASE) CookieManager.snapshot() else null
        val account = neteaseSession?.loginGeneration ?: nextTrack.source.playbackAccountRevision()
        val request = PreloadRequest(nextTrack, quality, account, roomGeneration)
        if (preloading == request) return

        val untilTransition = (duration.value - currentPosition.value).coerceIn(0L, PRELOAD_THRESHOLD_MS)
        val cached = freshPreload(nextTrack, quality, throughMs = untilTransition)
        val attached = preparedPreload
        val service = PlaybackService.instance
        if (attached?.request == request && cached != null && service?.hasPreload(nextTrack, cached.url) == true) return
        if (attached != null) invalidatePreload()

        if (service?.playingTrackKey() == owner && artworkUrl.isNotBlank()) service.prepareNextArtwork(artworkUrl)

        val effectivePrivilege = privilege ?: privilegeBySongId[songId]
        if (privilege != null) {
            if (privilegeBySongId.size > 128) privilegeBySongId.clear()
            privilegeBySongId[songId] = privilege
        }

        val app = getApplication<Application>()
        val version = playGate.current
        val queueVersion = com.takahashirinta.ncrust.player.preloadGeneration
        val queueRevision = queueVersion.current()
        fun ownsPreload() = playGate.isCurrent(version) && queueVersion.accepts(queueRevision) &&
            account == nextTrack.source.playbackAccountRevision() &&
            TogetherSession.memberPlayback.value.allowsPreload(roomGeneration)
        preloadJob?.cancel()
        preloadNetworkMiss = null
        preloading = request
        preloadJob = viewModelScope.launch {
            try {
                recovery.awaitRouteRefresh()
                if (cached == null) launch(Dispatchers.IO) {
                    val aux = buildList<suspend () -> Unit> {
                        if (neteaseSession != null) {
                            if (lyricsTtmlEnabled.value) add { AmllTtmlClient.prefetch(app, songId) }
                            add { NeteaseLyricReads.read(app, songId, neteaseSession, refresh = true) }
                        }
                        add { ListPrefetch.prefetchCover(app, artworkUrl) }
                    }
                    BoundedParallel.runAll(aux)
                }
                val outcome = if (cached == null) withContext(Dispatchers.IO) {
                    fetchUrlOfflineFirst(songRefOf(nextTrack.source, songId, sourceId, mediaId), quality, ownsResult = ::ownsPreload)
                } else null
                if (!ownsPreload() || quality != requestedPreloadLevel(nextTrack)) return@launch
                val result = cached?.asResult() ?: outcome?.result
                if (result == null) {
                    if (outcome?.failure?.kind == ResolveFailureKind.NETWORK) preloadNetworkMiss = request
                    return@launch
                }
                val entitlement = classifyEntitlement(nextTrack.source, result, quality, effectivePrivilege)
                if (entitlement != null && actionFor(entitlement) != EntitlementAction.PLAY) return@launch
                if (cached == null) {
                    preloadCache.remove(nextTrack)
                    preloadCache[nextTrack] = PreloadCacheEntry(
                        result.url, result.actualLevel, quality, result.br, result.type, result.songMaxLevel,
                        expiresAtMs = result.expiresAtMs,
                        cachedContent = result.cachedContent,
                        levelFromFile = result.levelFromFile,
                        qualityAccess = result.qualityAccess,
                        playbackItem = result.playbackItem,
                        resolvedRequestedLevel = result.requestedLevel,
                        accountRevision = account,
                    )
                    if (preloadCache.size > 8) preloadCache.remove(preloadCache.keys.first())
                }
                val liveService = PlaybackService.instance ?: return@launch
                if (!com.takahashirinta.ncrust.player.admitPreload(
                        queueVersion.accepts(queueRevision), owner, liveService.playingTrackKey(),
                    )
                ) return@launch
                if (entitlement != null) recordTrialInfo(songId, entitlement)
                preparedPreload = PreparedPreload(request, title, artist, artworkUrl, effectivePrivilege, result)
                val command = com.takahashirinta.ncrust.player.PlaybackCommands.intent(app).apply {
                    putExtra("action", "preload_next")
                    putExtra("preloadRevision", queueRevision)
                    putExtra("preloadOwner", com.takahashirinta.ncrust.source.SourceIds.mediaId(owner.source, owner.id))
                    putExtra("preloadPreview", entitlement is PlaybackEntitlement.Trial)
                    PlaybackCommands.putFileContent(this, result.offlineContent())
                    putExtra("url", result.url)
                    putExtra("title", title)
                    putExtra("artist", artist)
                    putExtra("artwork", artworkUrl)
                    putExtra("songId", songId)
                    putExtra("sourceKey", nextTrack.source.key)
                    putExtra("sourceId", sourceId)
                    putExtra("mediaId", mediaId)
                    roomGeneration?.let { putExtra("roomGeneration", it) }
                }
                liveService.enqueuePreload(command)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                Log.w("PlayerViewModel", "Preload failed for songId=$songId", e)
            } finally {
                if (preloading === request) preloading = null
            }
        }
    }

    /** ncm 一侧解析好的三条轨（主轨 + 译文 + 音译），一次解析、两相共用。 */
    private data class NeteaseTracks(
        val lines: List<LrcLine> = emptyList(),
        val tlyric: List<LrcLine> = emptyList(),
        val romalrc: List<LrcLine> = emptyList(),
    )

    /** QQ takes its track identity from the request and reads QRC, translation and romanization together. */
    private suspend fun loadQqLyrics(track: TrackKey, load: LyricLoadCoordinator.Load) {
        val ref = songRefOf(track.source, track.id, track.sourceId, track.mediaId)
        if (!ref.isResolvable) {
            Log.w(TAG_TRACK, "qq lyric skipped: track=$track missing songmid")
            return
        }
        val pack = try {
            QqApi.fetchLyric(ref)
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
            null
        }
        if (pack == null) return
        if (!lyricCoordinator.isCurrent(load)) {
            // 旧响应后到 —— 整包丢弃（v2.1.5 的核心不变量）。
            Log.i(TAG_TRACK, "qq lyric DROPPED (stale): track=$track")
            return
        }
        if (pack.isEmpty) {
            // 服务端明确说「这首歌没有歌词」——记下来，UI 显示暂无歌词而不是一直转圈。
            lyricsNoContentSongId.value = track.id
            return
        }
        val lines = pack.qrcLines
        val (translations, romans) = if (lines.isEmpty() || (pack.transLines.isEmpty() && pack.romaLines.isEmpty())) {
            emptyList<LrcLine>() to emptyList<LrcLine>()
        } else withContext(Dispatchers.Default) {
            val alignment = QqLyricAlignment(lines)
            alignment.align(pack.transLines) to alignment.align(pack.romaLines)
        }
        if (!lyricCoordinator.isCurrent(load)) return
        lyrics.value = lines
        translatedLyrics.value = translations
        romanizedLyrics.value = romans
        lyricsSongId.value = track.id
        lyricsNoContentSongId.value = -1L
        Log.i(TAG_TRACK, "qq lyric APPLIED track=$track lines=" + lines.size)
    }

    /** Transient errors leave the retry action available. Only a confirmed empty result disables it. */
    private suspend fun loadBiliLyrics(track: TrackKey, load: LyricLoadCoordinator.Load) {
        val ref = songRefOf(track.source, track.id, track.sourceId, track.mediaId)
        val raw = try {
            BiliSourceProvider.fetchLyric(ref)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Log.w(TAG_TRACK, "bili lyric transport failed track=$track", e)
            return
        }
        if (!lyricCoordinator.isCurrent(load)) {
            Log.i(TAG_TRACK, "bili lyric DROPPED (stale): track=$track")
            return
        }
        val lines = if (raw.isNullOrBlank()) emptyList()
            else withContext(Dispatchers.Default) { LrcParser.parse(raw) }
        if (!lyricCoordinator.isCurrent(load)) return
        if (lines.isEmpty()) {
            lyricsNoContentSongId.value = track.id
            Log.i(TAG_TRACK, "bili lyric EMPTY track=$track")
            return
        }
        lyrics.value = lines
        translatedLyrics.value = emptyList()
        romanizedLyrics.value = emptyList()
        lyricsSongId.value = track.id
        lyricsNoContentSongId.value = -1L
        Log.i(TAG_TRACK, "bili lyric APPLIED track=$track lines=${lines.size}")
    }

    /** 日志用：「来源/行数」。 */
    private fun trackText(track: LyricTrack): String =
        (track.source?.cacheTag ?: "none") + "/" + track.lines.size

    /** 加载当前曲目的歌词，每个挂起步骤后由请求代次校验发布归属。 */
    private suspend fun fetchLyrics(track: TrackKey) {
        // 迟到的旧辅助任务不得重新领号，把协调器的当前曲目切回旧歌。
        val current = currentTrack ?: return
        if (track != current || track.sourceId != current.sourceId || track.mediaId != current.mediaId) return
        // 先确认同曲请求仍有效，再决定是否领取新代次。
        activeLoad?.let { if (it.track == track && lyricCoordinator.isCurrent(it)) return }
        val load = lyricCoordinator.begin(track)
        activeLoad = load
        lyricsLoading.value = true
        Log.i(TAG_TRACK, "lyric request begin: track=$track gen=${load.generation}")
        try {
            when (track.source) {
                MusicSource.QQMUSIC -> loadQqLyrics(track, load)
                MusicSource.BILIBILI -> loadBiliLyrics(track, load)
                MusicSource.NETEASE -> {
                    val netease = loadNeteaseLyrics(track, load)
                    if (netease != null && lyricCoordinator.isCurrent(load)) {
                        applyBestLyricSource(track, load, netease)
                    }
                }
            }
        } finally {
            // 迟到的旧请求不能结束当前曲目的加载。
            if (activeLoad == load && lyricCoordinator.isCurrent(load)) {
                lyricsLoading.value = false
                activeLoad = null
            }
        }
    }

    /** 先读缓存。旧条目缺音译字段时尝试补齐，失败后仍可显示原有歌词。 */
    private suspend fun loadNeteaseLyrics(
        track: TrackKey,
        load: LyricLoadCoordinator.Load,
    ): CachedLyrics? {
        val songId = track.id
        val app = getApplication<Application>()
        val session = CookieManager.snapshot()
        val cached = LyricsCache.get(app, songId)
        if (!lyricCoordinator.isCurrent(load)) return null
        if (cached != null && !LyricsCache.needsRomalrcRefetch(cached)) return cached

        // 传输和业务失败均可重试。只有 code 200 表示歌词可用或确无内容。
        repeat(4) { attempt ->
            try {
                val reply = NeteaseLyricReads.read(app, songId, session, refresh = false)
                if (!lyricCoordinator.isCurrent(load)) return null
                if (reply != null) return reply
            } catch (e: CancellationException) {
                throw e
            } catch (_: NeteaseSessionChangedException) {
                return cached
            } catch (e: Exception) {
                if (attempt == 3) Log.e("PlayerViewModel", "fetchLyrics failed for songId=$songId", e)
            }
            if (attempt < 3) {
                delay(700L + attempt * 400L)
                if (!lyricCoordinator.isCurrent(load)) return null
            }
        }
        return cached
    }

    /**
     * v1.9.0：按 [LyricSourceChain] 选源并落地。分两相，为的是**不让 TTML 拖住既有 LRC 的显示**：
     *
     *  1. 第一相只用 ncm 的候选（YRC / LRC）决策，选中立刻显示 —— 显示时机与 v1.8.1 完全一致；
     *  2. 第二相在「用户开了 TTML」时拉一次 TTML，连同第一相的候选重新 [LyricSourceChain.pick]
     *     一次，TTML 赢了才替换。TTML 是第三方镜像（最坏要跑 4 面镜子、每面 connect 5s），
     *     把它放在第一相之前，会把「本来就有歌词」变成「一直转圈」，那是对既有行为的倒退。
     *
     * 失败一律静默：拉不到 / 解析不出 / 没有逐字 span，都保留第一相的结果，不弹错、不新增 Toast。
     */
    private suspend fun applyBestLyricSource(
        track: TrackKey,
        load: LyricLoadCoordinator.Load,
        netease: CachedLyrics,
    ) {
        val songId = track.id
        val sourcePrefs = LyricSourcePrefs(
            ttmlEnabled = lyricsTtmlEnabled.value,
            ttmlFirst = lyricsTtmlFirst.value,
        )
        val order = LyricSourceChain.order(sourcePrefs)
        // 解析是 CPU 活(逐行正则), 放 Default 上跑, 别让主线程在切歌瞬间一边处理重组一边解 LRC。
        // v1.9.2：ncm 三条轨（主轨 + 译文 + 音译）在**同一次** withContext 里解析完，
        // 第一相与第二相共用同一份结果 —— 合并只发生在一次 fetch 内部，不会把两次请求的数据拼起来。
        val parsed = if (netease.lrc.isNotEmpty()) {
            withContext(Dispatchers.Default) {
                NeteaseTracks(
                    lines = parseLyrics(netease.lrc, netease.yrc.orEmpty()),
                    tlyric = if (netease.tlyric.isEmpty()) emptyList() else LrcParser.parse(netease.tlyric),
                    romalrc = if (netease.romalrc.isNullOrEmpty()) emptyList() else LrcParser.parse(netease.romalrc),
                )
            }
        } else {
            NeteaseTracks()
        }
        if (!lyricCoordinator.isCurrent(load)) return
        val neteaseHasWords = parsed.lines.any { it.words.isNotEmpty() }

        fun candidate(kind: LyricSourceKind, ttml: TtmlDoc?): LyricCandidate? = when (kind) {
            // YRC 与 LRC 都来自同一份 ncm 响应：行文本是同一份，差别只在有没有逐字时间轴。
            LyricSourceKind.YRC -> parsed.lines.takeIf { it.isNotEmpty() }
                ?.let { LyricCandidate(kind, it.size, neteaseHasWords) }
            LyricSourceKind.LRC -> parsed.lines.takeIf { it.isNotEmpty() }
                ?.let { LyricCandidate(kind, it.size, false) }
            LyricSourceKind.TTML -> ttml?.let {
                // hasWordLevel 必须由解析器判「有没有词」——只有整句的 TTML 投稿
                // 用它替换 LRC 只会白白丢掉 ncm 的行级数据。
                LyricCandidate(kind, it.lines.size, TtmlParser.hasWordLevel(it))
            }
        }

        // 第一相：ncm 的候选按 order 排好（TTML 先缺席）交给 pick，选中就落地显示。
        val neteasePick = LyricSourceChain.pick(
            order.filter { it != LyricSourceKind.TTML }.mapNotNull { candidate(it, null) }
        )
        if (neteasePick != null) {
            applyNeteaseLyrics(track, load, parsed.lines, parsed.tlyric, parsed.romalrc)
            // v1.9.1：把「最终用了哪个源」显式打出来。此前只能从网络请求侧反推，
            // 独立验证者因此把「优先级开关是否真的改变选中源」列为未验证项（U3）——
            // 两相结构下「有没有发 TTML 请求」推不出「最后显示的是谁」。
            Log.i(
                "PlayerViewModel",
                "歌词源 songId=$songId phase=1 picked=${neteasePick.kind} " +
                    "lines=${neteasePick.lineCount} words=${neteasePick.hasWordLevel}"
            )
            // 歌词已经落到 StateFlow：先把加载态收掉，UI 才能立刻显示它（lyricsReady 要求
            // !lyricsLoading）。第二相只是「再挑一次、择优升级」，不该让它继续转圈。
            if (lyricCoordinator.isCurrent(load) && currentSongId.value == songId) {
                lyricsLoading.value = false
            }
        }

        // 第二相：只有用户开了 TTML 才发请求；关掉就一个字节都不拉（隐私开关不能形同虚设）。
        var ttmlWon = false
        if (sourcePrefs.ttmlEnabled && currentSongId.value == songId) {
            val fresh = try {
                AmllTtmlClient.load(getApplication(), songId)
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                null
            }
            // v2.0.0 · T3：离线时用**过期** TTML 兜底。LyricsCache.getTtmlStale 在 v1.9.0 就
            // 写好了（KDoc 明说「给离线兜底用」）却一直没有调用者，后果是：离线时过期的 AMLL
            // TTML 直接消失，逐字退到 ncm 那份。这里补上，并且**只在明确离线时**兜底 ——
            // 在线时一个字节的行为都不变（在线拿不到就走 phase=1 的结果，与 v1.9.3 一致）。
            val raw = fresh ?: if (NetworkAvailability.isOnline(getApplication())) {
                null
            } else {
                runCatching { LyricsCache.getTtmlStale(getApplication(), songId) }.getOrNull()
            }
            if (!lyricCoordinator.isCurrent(load)) return
            val doc = if (raw.isNullOrBlank()) {
                null
            } else {
                withContext(Dispatchers.Default) { TtmlParser.parse(raw) }
            }
            if (!lyricCoordinator.isCurrent(load)) return
            if (doc != null) {
                val picked = LyricSourceChain.pick(order.mapNotNull { candidate(it, doc) })
                if (picked?.kind == LyricSourceKind.TTML) {
                    // v1.9.2：两条副文本轨在这里一次算完（纯函数，放 Default 上跑 —— 里面有一次
                    // O(n·m) 的 LCS）。withContext 是挂起点，回来必须复查闸门与当前歌。
                    val tracks = withContext(Dispatchers.Default) {
                        LyricTrackMerge.mergeTracks(doc, parsed.lines, parsed.tlyric, parsed.romalrc)
                    }
                    if (!lyricCoordinator.isCurrent(load) || currentSongId.value != songId) return
                    applyTtmlLyrics(songId, doc, tracks)
                    ttmlWon = true
                    Log.i(
                        "PlayerViewModel",
                        "歌词源 songId=$songId phase=2 picked=TTML " +
                            "lines=${doc.lines.size} words=${TtmlParser.hasWordLevel(doc)} " +
                            "轨道 translation=${trackText(tracks.translation)} " +
                            "roman=${trackText(tracks.roman)} (覆盖了 phase=1)"
                    )
                } else {
                    // 拉了 TTML 但没赢（没有逐字 span / 排序后被 YRC 压过）—— 显式记一行，
                    // 否则「用户开了 TTML 却仍是整行」在线上无法归因。
                    Log.i(
                        "PlayerViewModel",
                        "歌词源 songId=$songId phase=2 picked=${picked?.kind} " +
                            "(TTML 未胜出，保留 phase=1)"
                    )
                }
            }
        }

        // 两个源都没得用，才是「确无歌词」：与既有语义一致，置灰歌词按钮。
        if (!ttmlWon && neteasePick == null &&
            lyricCoordinator.isCurrent(load) && currentSongId.value == songId
        ) {
            lyricsNoContentSongId.value = songId
            translatedLyrics.value = emptyList()
            romanizedLyrics.value = emptyList()
        }
    }

    /**
     * 把 ncm 那份落地：行来自 lrc（有 yrc 时已挂上逐字），译文来自 tlyric，音译来自 romalrc。
     *
     * 三条轨的解析已经在 [applyBestLyricSource] 里（Default 线程上）做完，这里只写状态。
     * ncm 源的两条副文本轨**按时间戳与原行配对**是既有语义（tlyric/romalrc 与 lrc 是同一份资产、
     * 时间戳同刻），v1.5.0 起就是这么显示的，本版一行不改 —— 分轨合并只在 TTML 胜出时介入。
     */
    private fun applyNeteaseLyrics(
        track: TrackKey,
        load: LyricLoadCoordinator.Load,
        lines: List<LrcLine>,
        translations: List<LrcLine>,
        romans: List<LrcLine>,
    ) {
        val songId = track.id
        // 状态写入前必须重新确认「仍是当前号 + 仍是当前歌」。
        if (!lyricCoordinator.isCurrent(load) || currentSongId.value != songId) return
        if (lines.isNotEmpty()) {
            lyrics.value = lines
            // 有歌词：标记为"当前歌的歌词就绪"（供 UI 自动回切歌词视图）
            lyricsSongId.value = songId
            lyricsNoContentSongId.value = -1L
        }
        translatedLyrics.value = translations
        romanizedLyrics.value = romans
    }

    /** 发布 TTML 主轨和已经对齐到同一时间轴的副轨。 */
    private fun applyTtmlLyrics(songId: Long, doc: TtmlDoc, tracks: LyricTracks) {
        if (currentSongId.value != songId) return
        lyrics.value = doc.lines
        translatedLyrics.value = tracks.translation.lines
        romanizedLyrics.value = tracks.roman.lines
        lyricsSongId.value = songId
        lyricsNoContentSongId.value = -1L
    }

    /**
     * v1.5.0 · B：统一的歌词解析入口。有 yrc 就把逐词时间轴挂到 LRC 行上，没有就只解 LRC。
     * [YrcParser.attachWords] 不会增删行、也不改行文本与时间戳 —— 关掉逐字开关后渲染结果
     * 与 v1.4.1 逐字节一致。
     */
    private fun parseLyrics(lrcText: String, yrcText: String): List<LrcLine> {
        val lines = LrcParser.parse(lrcText)
        return if (yrcText.isEmpty()) lines else YrcParser.attachWords(lines, yrcText)
    }

    /**
     * 手动重试当前歌歌词。请求失败后用户点歌词按钮可再次触发加载；
     * 清掉去重与"确无歌词"标记，强制重新请求（失败结果本就不入缓存）。
     */
    fun retryLyrics() {
        // v2.1.5：重试的是**当前曲目的身份**，不是裸 id —— 否则 QQ 曲目会被
        // 当成 ncm 同号歌去重取（这正是跨源串台的反向版本）。
        val track = currentTrack ?: return
        if (track.id <= 0L) return
        lyricsNoContentSongId.value = -1L
        lyricsLoading.value = true
        activeLoad = null
        viewModelScope.launch { fetchLyrics(track) }
    }

    /** Select the track now and resolve its audio only when Play is pressed. */
    internal fun prepareSongWithoutPlay(song: SongItem) {
        queue.cancelPendingSelection()
        invalidatePlaybackIntent()
        invalidatePreload()
        needsPreload = false
        latestRetryRequest = null
        val track = TrackKey.ofSong(song)
        val (title, artist, artworkUrl) = songParams(song)
        PlaybackService.instance?.stagePausedSelection(track, title, artist, artworkUrl)
        playingIdentity.clear()
        currentTrack = track
        latestPlaySongId = track.id
        lastSongPrivilege = song.privilege
        lastVerdictResult = null
        currentIsTrial.value = false
        currentContentKnown = false
        currentQualityIndex.value = preferredQualityIndex.value
        qualityStatus.value = QualityStatus.NORMAL
        currentBitrate.value = 0L
        resumedFromMs.value = 0L
        resetLyricsForNewSong()
        lyricCoordinator.onTrackChanged(track)
        currentSongId.value = track.id
        currentSongName.value = title
        currentSongArtist.value = artist
        currentSongArtwork.value = artworkUrl
        queue.showSelection(track)
        duration.value = 0L
        isPlaying.value = false
        PlaybackStateManager.saveState(
            getApplication(), track.id, title, artist, artworkUrl, false,
            sourceKey = track.source.key, sourceId = track.sourceId, mediaId = track.mediaId,
        )
        viewModelScope.launch { fetchLyrics(track) }
    }

    private fun resumeUnpreparedSelection(): Boolean {
        val songId = currentSongId.value?.takeIf { it > 0 } ?: return false
        val svc = PlaybackService.instance
        val saved = latestRetryRequest?.takeIf { it.track == currentTrack }
        if (!recovery.shouldResolveBeforePlay(svc?.hasPlayableItem() == true, svc?.player?.playerError != null)) {
            // Pause revoked the old epoch. Explicit resume adopts the existing media item
            // into the new epoch, so a later buffering/handover can recover it too.
            currentTrack?.let { track ->
                latestRetryRequest = RetryRequest(track, playGate.current, currentSongName.value.orEmpty(),
                    currentSongArtist.value.orEmpty(), currentSongArtwork.value.orEmpty(),
                    currentPosition.value, lastSongPrivilege, resumeFileVariant = svc?.currentOfflineContent()?.variant)
            }
            recovery.begin()
            recovery.resolved()
            return false
        }
        playSong(songId, currentSongName.value.orEmpty(), currentSongArtist.value.orEmpty(),
            currentSongArtwork.value.orEmpty(), sourceKey = currentSongSourceKey,
            sourceId = currentSongSourceId, mediaId = currentSongMediaId,
            startPositionMs = saved?.positionMs ?: currentPosition.value, privilege = lastSongPrivilege,
            resumeFileVariant = saved?.resumeFileVariant)
        return true
    }

    internal suspend fun resumeAfterServiceRestart(savedTrack: TrackKey, revision: Int, saved: PlaybackStateManager.SavedState): Boolean {
        queue.awaitRestored()
        val track = currentTrack?.takeIf { it == savedTrack && playGate.isCurrent(revision) } ?: return false
        if (TogetherSession.memberPlayback.value.generation != null) return false
        playSong(track.id, currentSongName.value.orEmpty(), currentSongArtist.value.orEmpty(),
            currentSongArtwork.value.orEmpty(), sourceKey = track.source.key,
            sourceId = track.sourceId, mediaId = track.mediaId, startPositionMs = saved.resumePositionMs ?: -1L,
            privilege = lastSongPrivilege, resumeFileVariant = saved.resumeFileVariant,
            serviceRecoveryDeadlineMs = saved.resumeNetworkDeadlineMs)
        return true
    }

    fun togglePlayPause() {
        queue.cancelPendingSelection()
        val service = PlaybackService.instance
        if (showPause.value) {
            // Invalidate the lookup synchronously, before an already queued result can start.
            if (service != null) service.pauseByUser() else invalidatePlaybackIntent()
            return
        }
        if (service?.resumePendingServicePlayback() == true) return
        val app = getApplication<Application>()
        val saved = service == null && PlaybackStateManager.serviceResumeState(app, manual = true) != null
        if (!saved && resumeUnpreparedSelection()) return
        app.startService(PlaybackCommands.intent(app).putExtra("action", "resume"))
    }

    internal fun replayCurrent() {
        val track = PlaybackService.instance?.replayEndedItem() ?: return
        beginListening(track.id, restart = true)
        reportStartplay(track.id)
    }

    fun seekTo(position: Long) {
        // 乐观更新：startService 是异步的，等 PlaybackService 回调会有可感知延迟；
        // 暂停态下 ticker 又不广播，不在这里更新就会"拖了没反应"。
        // 服务端 seek 完成后会再广播一次权威值，覆盖这里的估算。
        val dur = duration.value
        currentPosition.value = position
        if (dur > 0) progress.value = (position.toFloat() / dur.toFloat()).coerceIn(0f, 1f)

        // v3.7.9 · H16：用户把进度条拖回起点区间 ⇒ **立刻**撤销这首的续播记录。
        // 不能只靠进度回调里那条「5s 才落盘一次」的写入：暂停态拖回 1 秒后直接切歌/
        // 退出时，回调可能还没来得及跑，旧记录（例如上次的 60 秒）就留到了下次续播。
        if (position < PlaybackStateManager.MIN_RESUMABLE_MS) {
            currentSongId.value?.takeIf { it > 0L }?.let {
                PlaybackStateManager.clearSongPosition(getApplication(), it)
            }
        }

        val intent = com.takahashirinta.ncrust.player.PlaybackCommands.intent(getApplication()).apply {
            putExtra("action", "seek")
            putExtra("position", position)
        }
        getApplication<Application>().startService(intent)
    }

    fun stopService() {
        invalidatePlaybackIntent()
        queue.clear()
        val app = getApplication<Application>()
        PlaybackStateManager.clearState(app)
        PlaybackStateManager.clearQueue(app)
        // v1.9.0：退出播放器时作废所有在途的歌词请求，别让它们的响应落回已经清空的播放器状态。
        lyricCoordinator.invalidate()

        val intent = com.takahashirinta.ncrust.player.PlaybackCommands.intent(app).apply {
            putExtra("action", "stop")
        }
        app.startService(intent)
        isPlaying.value = false
        resetLyricsForNewSong()
        // v3.7.9 · J07：停止后必须清掉「实际在播身份」。否则 StatsRecorder 的
        // `playingTrackKey ?: currentTrackKey` 会一直拿到这条旧身份，把后续（重新开播的
        // 那一刻之前 / 车机重新接管）的采样继续记到已经停止的那首歌上。
        playingIdentity.clear()
        currentSongId.value = null
        currentSongName.value = null
        currentSongArtist.value = null
        currentSongArtwork.value = null
        currentTrack = null
        latestRetryRequest = null
        currentPosition.value = 0L
        duration.value = 0L
        progress.value = 0f
    }

    override fun onCleared() {
        if (PlaybackService.callbackOwner === this) {
        invalidatePlaybackIntent()
        PlaybackService.onProgressUpdate = null
        PlaybackService.onPlaybackEnded = null
        PlaybackService.onPlaybackPrevious = null
        PlaybackService.onPlaybackNext = null
        PlaybackService.onPlaybackInterrupted = null
        PlaybackService.onBrowsePlaybackIntentClaimed = null
        PlaybackService.onPlaybackResumeRequested = null
        PlaybackService.onPauseAvailable = null
        PlaybackService.onPlaybackRecoveryResolved = null
        PlaybackService.onIsPlayingChanged = null
        PlaybackService.onSongTransitioned = null
        PlaybackService.onTrackStarted = null
        PlaybackService.onBufferingChanged = null
        PlaybackService.onPlaybackStalled = null
        PlaybackService.onBitrateChanged = null
        PlaybackService.onCoverAccent = null
        PlaybackService.onPlaybackError = null
        PlaybackService.onTrackTransitioned = null
        PlaybackService.onCoverTheme = null
        PlaybackService.callbackOwner = null
        } else {
            playbackRetries.cancel()
            playJob?.cancel()
        }
        super.onCleared()
    }
}

/**
 * v4.1.5：这次播放失败能不能断定「**这条 URL / 这份字节本身**播不出来」？
 *
 * 判据只回答这一个问题 —— 它决定要不要把这条 URL 从离线兜底里摘掉
 * （[com.takahashirinta.ncrust.cache.OfflineUrlStore.setPlaybackUsable]）。摘掉的代价是
 * 「这个档位在本进程内不再参与离线回放」，所以**判错的方向必须是保守的**：宁可让一条坏链
 * 多挨一次，也不要让一条好链被禁掉。
 *
 * | 失败 | 判据 | 结论 | 为什么 |
 * |---|---|---|---|
 * | 服务端拒绝这条 URL（403 过期 / 404 没了 / 不是音频） | `IO_BAD_HTTP_STATUS` `IO_FILE_NOT_FOUND` `IO_NO_PERMISSION` `IO_INVALID_HTTP_CONTENT_TYPE` | **摘** | 重新拿同一条 URL 只会再被拒一次；这正是「固定点」的来源 |
 * | 字节不是它能认的容器（截断/换成了 HTML） | `PARSING_*` | **摘** | 文件本身坏了，重播多少次都一样 |
 * | 网络抖动（连不上 / 超时 / IO 未分类） | `IO_NETWORK_CONNECTION_*` `TIMEOUT` `IO_UNSPECIFIED` | 不摘 | URL 是好的，坏的是那一刻的网络。地铁里听一次歌就把这个档位的离线兜底全禁掉，是绝对不能接受的误伤 |
 * | 设备解码不了（位深/采样率/声道） | `DECODING_*` `DECODER_*` | 不摘 | 文件是好的，是本机解码链的问题；该档位已由 [QualityRetryGuard.markUnusable] 单独记账，把 URL 也摘掉会连带藏掉一份**可以播**的离线字节 |
 * | 音频输出链故障 | `AUDIO_SINK_ERROR`（见 `PlaybackService.failureOf(Exception)`） | 不摘 | 同上：坏的是 sink，暂停/换档之后文件本身还能播 |
 * | 读位置越界 / 其它 | `IO_READ_POSITION_OUT_OF_RANGE` 等 | 不摘 | 也可能是「服务端提前掐了连接」，不构成对 URL 的判决 |
 *
 * 优先使用具体的 HTTP 状态。保留 5xx、请求超时、限流和范围错误对应的缓存记录。
 */
internal fun poisonsOfflineUrl(failure: PlaybackFailure): Boolean {
    val code = failure.errorCodeName.uppercase()
    if (code.startsWith("ERROR_CODE_PARSING")) return true
    val responseCode = failure.httpResponseCode
        ?: httpFailureStatus.find(failure.causeMessage.orEmpty())?.groupValues?.get(1)?.toIntOrNull()
    if (responseCode != null) return responseCode in 400..499 && responseCode !in recoverableHttpStatuses
    if (code in serverRejectedUrlCodes) return true
    val cause = ((failure.causeClass ?: "") + " " + (failure.causeMessage ?: "")).lowercase()
    return cause.contains("filenotfoundexception")
}

private val httpFailureStatus = Regex("""\bresponse code:\s*(\d{3})\b""", RegexOption.IGNORE_CASE)
private val recoverableHttpStatuses = setOf(408, 416, 429)

/** 服务端对这条 URL 说了「不」的四类 media3 错误码（详见 [poisonsOfflineUrl] 的表）。 */
private val serverRejectedUrlCodes = setOf(
    "ERROR_CODE_IO_BAD_HTTP_STATUS",
    "ERROR_CODE_IO_FILE_NOT_FOUND",
    "ERROR_CODE_IO_NO_PERMISSION",
    "ERROR_CODE_IO_INVALID_HTTP_CONTENT_TYPE",
)

/**
 * v3.3.2 · P0：**开播请求的代际闸门**（纯逻辑，JVM 可单测）。
 *
 * ## 它解决的是哪一类问题
 *
 * 「取链结果过期就作废」这条判据在本仓库里写了很久（v1.5.2 起），一直是一个裸 `Int`：
 *
 * ```kotlin
 * songPlayVersion++
 * val fetchVersion = songPlayVersion
 * ...
 * if (fetchVersion != songPlayVersion) return@launch     // ← 静默丢弃
 * ```
 *
 * 判据是对的，缺的是**可观测性与可测性**：
 *
 *  1. **丢弃是静默的** —— 用户报「播放一首歌的时候点击其他歌曲不会切换，无论怎么点击都会
 *     一直播放原来的歌」时，日志里「取链被作废」与「点击根本没进播放链」长得一模一样
 *     （两者都没有 `Playing:` 行）。现在 [isCurrent] 的调用点会打出被作废的 songId 与代际；
 *  2. **判据不可单测** —— 它是内联在两个协程里的比较，谁都没法在不启动 Android 的情况下
 *     验证「后一次请求作废前一次」。抽成对象之后 `QueueKeysPlayItemTest` 的代际闸门四例直接钉住语义。
 *
 * ## 语义（三条，缺一不可）
 *
 *  · [next] **只由「一次新的开播动作」调用**：用户点歌（`playSong`）与预载接管。
 *    预载的**普通**入队（`preload_next`）不算开播，绝不能推进代际 ——
 *    否则它会把同一首歌正在进行的取链作废掉，那正是「预载把点歌吃掉」的形状；
 *  · [isCurrent] 是**唯一**允许判断「这次结果还算不算数」的写法；
 *  · 代际单调递增、不回绕（`Int` 溢出在 2^31 次开播之后，现实里不可达）。
 */
class PlayRequestGate {

    private val generation = MutableStateFlow(0)
    internal val changes = generation.asStateFlow()

    /** 当前代际。用于预载路径记下「我开始取链时的代际」。 */
    val current: Int get() = generation.value

    /** 一次新的开播动作：推进代际并返回它。 */
    fun next(): Int = generation.updateAndGet { it + 1 }

    /** 这次取链/预载的结果是否仍然有效。`false` = 期间已有更新的开播动作，结果必须丢弃。 */
    fun isCurrent(gen: Int): Boolean = gen == current
}

/**
 * 「实际在播身份」的持有者（v3.7.9 · J07）。
 *
 * 为什么单独抽出来：这条身份**不是** `currentTrack`（"正在请求的那首"），它的写入时机
 * 只有「ExoPlayer 真的过渡到了这一项」。旧实现把写入藏在 `if (changed)` 分支里，
 * 于是「手动切歌时 currentTrack 已提前变成 B」这条常规路径根本不会刷新它 ——
 * `StatsRecorder` 会一直用非空的旧身份记账。
 *
 * 落定规则只有一条、且与「是否换歌」解耦：**只要过渡发生，就写**；
 * 返回值只回答「换没换歌」，供调用方决定要不要清上一首的续播记录、要不要重取歌词。
 * 抽成纯状态之后这条不变量可以被 JVM 单测直接钉住（`PlayingIdentityTest`）。
 */
internal class PlayingIdentity {

    /** 当前实际在播的曲目身份；null = 还没有过真实过渡（或服务已停止）。 */
    @Volatile
    var value: TrackKey? = null
        private set

    /**
     * 落定一次真实过渡。
     *
     * @param next 这次过渡真正起播的那一项。
     * @param current 请求身份（[PlayerViewModel.currentTrack]）——只用来算「换没换歌」。
     * @return `true` = 换了歌；`false` = 同一首（重播 / seek / 慢网重复点同一首）。
     *   两种情况下 [value] 都已经是 [next]。
     */
    fun settle(next: TrackKey, current: TrackKey?): Boolean {
        val changed = next != current
        value = next
        return changed
    }

    /** 服务停止：没有「实际在播」这回事了，别让旧身份继续遮蔽新项。 */
    fun clear() {
        value = null
    }
}
