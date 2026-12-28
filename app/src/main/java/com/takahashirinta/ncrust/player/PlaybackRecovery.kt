/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 */
package com.takahashirinta.ncrust.player

import com.takahashirinta.ncrust.source.TrackKey

internal data class PlaybackRecoveryResult(
    val track: TrackKey,
    val revision: Int,
    val requestedLevel: String,
    val result: SongUrlResult,
    /** null when the user setting skips this preview. */
    val positionMs: Long?,
)

/** Service-side retry timing. All calls are on the player thread with a monotonic clock. */
internal class PlaybackRecovery {
    data class Attempt(val number: Int, val silentForMs: Long)

    private var failurePaused = false
    private var silentSinceMs = UNSET
    private var windowStartedAtMs = UNSET
    private var attempts = 0
    private var lastAttemptAtMs = UNSET
    private var expiredWhileSuppressed = false
    private var playingSinceMs = UNSET

    fun pauseForFailure(nowMs: Long) {
        failurePaused = true
        if (windowStartedAtMs == UNSET) windowStartedAtMs = nowMs
    }

    /** A new URL clears the failure pause. The window stays open until playback resumes. */
    fun mediaPrepared() {
        failurePaused = false
    }

    /**
     * v4.1.15：真正出声了。**只记健康起点，不清退避阶梯**。
     *
     * 旧实现是在服务里 `if (isPlaying) resetPlaybackRecovery()` —— 把 `attempts` 和 30 分钟
     * 窗口一起清掉。于是一条「播几秒 → 断十几秒 → 再播几秒」的链路会让退避永远停在第一档
     * （15 s），复活变成每 15 秒一次的换链节拍器，断音反而更密。
     *
     * 出声只能证明「这一小段是好的」，不能证明这条链接已经稳定。真正的复位条件是
     * [onPlayingStopped] 里连续健康播放满 [HEALTHY_PLAY_MS]。
     */
    fun onPlayingStarted(nowMs: Long) {
        expiredWhileSuppressed = false
        if (playingSinceMs == UNSET) playingSinceMs = nowMs
        failurePaused = false
    }

    /**
     * 停止出声（暂停 / 卡住 / 出错）。连续健康播放满 [HEALTHY_PLAY_MS] 才把这次故障
     * 当成**另一次事件**：清退避、重开 30 分钟窗口；否则保留阶梯继续累进。
     */
    fun onPlayingStopped(nowMs: Long): Boolean {
        val since = playingSinceMs
        playingSinceMs = UNSET
        if (since == UNSET || nowMs - since < HEALTHY_PLAY_MS) return false
        resetBackoff()
        windowStartedAtMs = UNSET
        resetObservation()
        return true
    }

    fun wantsRecovery(nowMs: Long, playWhenReady: Boolean): Boolean =
        (playWhenReady || failurePaused) && remainingWindowMs(nowMs) >= 0L

    fun remainingWindowMs(nowMs: Long): Long =
        if (windowStartedAtMs == UNSET) RETRY_WINDOW_MS else RETRY_WINDOW_MS - (nowMs - windowStartedAtMs)

    fun isAttemptDue(nowMs: Long, eligible: Boolean, skipInitialDelay: Boolean = false): Boolean {
        if (!eligible) {
            resetObservation()
            return false
        }
        if (silentSinceMs == UNSET) silentSinceMs = nowMs
        if (!skipInitialDelay && nowMs - silentSinceMs < DEAD_AFTER_MS) return false
        if (skipInitialDelay && expiredWhileSuppressed) return true
        return lastAttemptAtMs == UNSET ||
            nowMs - lastAttemptAtMs >= BACKOFF_MS[attempts.coerceAtMost(BACKOFF_MS.lastIndex)]
    }

    fun beginAttempt(nowMs: Long): Attempt {
        expiredWhileSuppressed = false
        if (windowStartedAtMs == UNSET) windowStartedAtMs = silentSinceMs
        lastAttemptAtMs = nowMs
        attempts++
        return Attempt(attempts, nowMs - silentSinceMs)
    }

    /** A usable response expired during a long interruption. Allow one replacement
     * once the stream is eligible again, keeping the retry count and original deadline. */
    fun onFocusWaitExpired() {
        expiredWhileSuppressed = true
    }

    /** Media state events can restart observation during a single retry window. */
    fun resetObservation() {
        silentSinceMs = UNSET
    }

    /** A usable new route can retry immediately within the current window. */
    fun resetBackoff(): Int {
        expiredWhileSuppressed = false
        val previous = attempts
        attempts = 0
        lastAttemptAtMs = UNSET
        return previous
    }

    fun reset() {
        failurePaused = false
        windowStartedAtMs = UNSET
        resetObservation()
        resetBackoff()
    }

    companion object {
        private const val UNSET = -1L
        // Let the 12s same-item stall repair run before requesting a new URL.
        private const val DEAD_AFTER_MS = 15_000L

        /**
         * 连续健康播放多久才允许把退避阶梯清零。
         *
         * 60 s 的依据：它比一次取链 + 一次卡顿自愈的整个周期（12 s + 15 s + 退避首档 15 s）
         * 都长，所以「播几秒就断」的链路永远不会把它清零；而真正听完一首歌之后，
         * 下一次故障确实应该是新事件，不该继承上一首的阶梯。
         */
        private const val HEALTHY_PLAY_MS = 60_000L
        const val RETRY_WINDOW_MS = 30 * 60_000L
        private val BACKOFF_MS = longArrayOf(DEAD_AFTER_MS, 30_000L, 60_000L, 120_000L, 180_000L)
    }
}
