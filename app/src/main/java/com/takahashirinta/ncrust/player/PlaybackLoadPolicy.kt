/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 */

package com.takahashirinta.ncrust.player

import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.HttpDataSource
import androidx.media3.exoplayer.upstream.DefaultLoadErrorHandlingPolicy
import androidx.media3.exoplayer.upstream.LoadErrorHandlingPolicy
import java.io.IOException
import java.net.SocketException
import java.net.SocketTimeoutException
import java.net.UnknownHostException

/**
 * v4.1.15：**一次读超时不允许直接掐掉一首歌**。
 *
 * ## 修的是哪一条现场
 *
 * 熄屏 + 耳机的真机反馈是「播几秒正常，十几秒后间歇性掉播」。仓库里能在这个时间尺度上
 * 让声音**立刻消失**的，只有一条链：
 *
 * ```
 * CacheDataSource 未命中 → OkHttp 复用连接被 Wi-Fi 省电/NAT 静默丢弃
 *   → MediaHttp.READ_TIMEOUT_S = 10 s 抛 SocketTimeoutException
 *   → media3 默认策略只重试 3 次、间隔 0/1/2 s（DefaultLoadErrorHandlingPolicy）
 *   → 4 次尝试共约 10~16 s 全败 ⇒ onPlayerError
 *   → PlaybackService.handleFailedMedia(): player.stop() + clearMediaItems()
 * ```
 *
 * 于是「还剩 30~60 s 缓冲」的一首歌被整体丢掉：缓冲、队列、音频焦点一起没。之后
 * 12 s 卡顿判据 / 15 s 判死复活各自再重开一次播放器 —— 用户听到的就是「十几秒后间歇性
 * 掉播」。缓冲参数是 30 s 起播 / 60 s 上限（`buildLoadControl()`），**十几秒绝不可能是
 * 缓冲自然耗尽**，只能是主动中断。
 *
 * ## 策略
 *
 * 只对**瞬时传输错误**（超时、连接重置、DNS 暂时失败、5xx/408/429）延长重试：
 * 按 1/2/4/8/16/30 s 递增，最多 6 次，总覆盖 ≈ 61 s —— 刚好覆盖满 buffer 窗口。
 * 这段时间里缓冲继续出声，网络恢复后 loader 自己接上，**不需要重建播放器**。
 *
 * 对**确定性失败**（403 链接过期、404、416）立刻交回上层：这类错误重试一万次也一样，
 * 必须尽快走「重新取链」的复活路径，拖着只会让用户多等一分钟。
 *
 * 判据与阈值都在 [PlaybackLoadPolicyRules]（纯逻辑），由 JVM 单测钉住。
 */
@OptIn(UnstableApi::class)
internal object PlaybackLoadPolicyRules {

    /** 瞬时错误的退避阶梯；第 n 次重试取第 n-1 项，超出即放弃。 */
    val RETRY_DELAYS_MS: LongArray = longArrayOf(1_000L, 2_000L, 4_000L, 8_000L, 16_000L, 30_000L)

    /**
     * 最近一次 loader 错误发生后，12 s 卡顿判据要在这个窗口内让路。
     *
     * 60 s 覆盖整条重试阶梯（1+2+4+8+16+30），再加 30 s 余量给「刚恢复、buffer 还没长起来」
     * 的那一段。窗口外仍然由原来的卡顿自愈接管 —— 判据没有被关掉，只是不再和 loader 抢。
     */
    const val LOAD_RETRY_GRACE_MS: Long = 90_000L

    /** 判据让路条件：loader 还在重试，且播放器确实处于 BUFFERING。 */
    fun shouldDeferStallRepair(inLoadRetry: Boolean, buffering: Boolean): Boolean =
        inLoadRetry && buffering

    /** 5xx / 408 / 429 之外的 HTTP 状态码属于确定性失败，不重试。 */
    fun isTransientStatus(code: Int): Boolean =
        code >= 500 || code == 408 || code == 429 || code == 425 || code == 409

    /**
     * 这个异常值不值得再等一次。
     *
     * 注意 `InvalidResponseCodeException` 是 `HttpDataSourceException` 的子类，必须先判，
     * 否则 403 会被当成「连接类瞬时错误」重试 6 次、白拖一分钟。
     */
    fun isTransient(exception: IOException): Boolean = when (exception) {
        is HttpDataSource.InvalidResponseCodeException -> isTransientStatus(exception.responseCode)

        is HttpDataSource.InvalidContentTypeException -> false
        is HttpDataSource.HttpDataSourceException -> true

        is SocketTimeoutException,
        is SocketException,
        is UnknownHostException,
        -> true

        else -> false
    }

    /**
     * 第 [errorCount] 次失败之后要等多久；返回 [C.TIME_UNSET] 表示放弃并上报 `onPlayerError`。
     *
     * @param errorCount media3 传入的 1 基计数（第一次失败 = 1）。
     */
    fun delayFor(exception: IOException, errorCount: Int): Long {
        if (!isTransient(exception)) return C.TIME_UNSET
        if (errorCount <= 0) return RETRY_DELAYS_MS.first()
        if (errorCount > RETRY_DELAYS_MS.size) return C.TIME_UNSET
        return RETRY_DELAYS_MS[errorCount - 1]
    }
}

/** Main-thread ownership of a retry. Late events for a preload or an old load cannot release it. */
internal class PlaybackLoadRetry {
    private var task: Long? = null
    private var lastErrorMs: Long? = null
    private var played = false
    private var failedReads = 0
    private var lastBytes = 0L
    @Volatile private var routeChangedAtMs = Long.MIN_VALUE

    fun routeChanged(nowMs: Long) {
        routeChangedAtMs = nowMs
    }

    // A load can start while Media3 still has a placeholder period. Compare its actual
    // start time with the route change, even when onLoadStarted could not identify it.
    fun needsHandover(startedAtMs: Long): Boolean = startedAtMs < routeChangedAtMs

    fun playing() {
        played = true
        failedReads = 0
    }

    fun retrying(taskId: Long, nowMs: Long, bytesLoaded: Long, canRefresh: Boolean) {
        failedReads = when {
            !played || !canRefresh -> 0
            task != taskId || bytesLoaded != lastBytes -> 1
            else -> failedReads + 1
        }
        lastBytes = bytesLoaded
        task = taskId
        lastErrorMs = nowMs
    }

    fun finished(taskId: Long) {
        if (task == taskId) reset(playing = played)
    }

    fun reset(playing: Boolean = false) {
        played = playing
        failedReads = 0
        task = null
        lastErrorMs = null
    }

    // Keep Media3's original load alive. Only try another URL after the current stream
    // has played, drained and failed twice more without delivering additional bytes.
    fun canRefreshStream(nowMs: Long, buffering: Boolean, bufferedMs: Long): Boolean =
        failedReads >= 3 && bufferedMs < PlaybackBufferProfile.START_MS && shouldWait(nowMs, buffering)

    fun shouldWait(nowMs: Long, buffering: Boolean): Boolean =
        PlaybackLoadPolicyRules.shouldDeferStallRepair(
            lastErrorMs?.let { nowMs - it in 0 until PlaybackLoadPolicyRules.LOAD_RETRY_GRACE_MS } == true,
            buffering,
        )
}

/**
 * 把 [PlaybackLoadPolicyRules] 接到 media3 的 loader 上。
 *
 * 非瞬时错误完全交回 [DefaultLoadErrorHandlingPolicy]：包括它自己的「轨道黑名单」判定，
 * 这样 403 的曲目仍会像以前一样被快速标记为不可播，而不是被本策略拖住。
 */
@OptIn(UnstableApi::class)
internal class PlaybackLoadPolicy(
    private val delegate: LoadErrorHandlingPolicy = DefaultLoadErrorHandlingPolicy(),
    private val needsNetworkRecovery: (Long) -> Boolean = { false },
) : LoadErrorHandlingPolicy {

    override fun getFallbackSelectionFor(
        fallbackOptions: LoadErrorHandlingPolicy.FallbackOptions,
        loadErrorInfo: LoadErrorHandlingPolicy.LoadErrorInfo,
    ): LoadErrorHandlingPolicy.FallbackSelection? =
        delegate.getFallbackSelectionFor(fallbackOptions, loadErrorInfo)

    override fun getRetryDelayMsFor(
        loadErrorInfo: LoadErrorHandlingPolicy.LoadErrorInfo,
    ): Long {
        val exception = loadErrorInfo.exception
        if (!PlaybackLoadPolicyRules.isTransient(exception)) {
            return delegate.getRetryDelayMsFor(loadErrorInfo)
        }
        // Preserve buffered audio. After the buffer runs out and a retry on a lost or
        // replaced route has failed, let the service recover on the current network.
        val event = loadErrorInfo.loadEventInfo
        if (loadErrorInfo.errorCount >= 2 && needsNetworkRecovery(event.elapsedRealtimeMs - event.loadDurationMs)) {
            return C.TIME_UNSET
        }
        return PlaybackLoadPolicyRules.delayFor(exception, loadErrorInfo.errorCount)
    }

    override fun getMinimumLoadableRetryCount(dataType: Int): Int =
        maxOf(delegate.getMinimumLoadableRetryCount(dataType), PlaybackLoadPolicyRules.RETRY_DELAYS_MS.size)

    override fun onLoadTaskConcluded(loadTaskId: Long) = delegate.onLoadTaskConcluded(loadTaskId)
}
