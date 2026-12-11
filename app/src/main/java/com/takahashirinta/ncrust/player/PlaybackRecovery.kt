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

    fun pauseForFailure(nowMs: Long) {
        failurePaused = true
        if (windowStartedAtMs == UNSET) windowStartedAtMs = nowMs
    }

    /** A new URL clears the failure pause. The window stays open until playback resumes. */
    fun mediaPrepared() {
        failurePaused = false
    }

    fun wantsRecovery(nowMs: Long, playWhenReady: Boolean): Boolean =
        (playWhenReady || failurePaused) && remainingWindowMs(nowMs) >= 0L

    fun remainingWindowMs(nowMs: Long): Long =
        if (windowStartedAtMs == UNSET) RETRY_WINDOW_MS else RETRY_WINDOW_MS - (nowMs - windowStartedAtMs)

    fun isAttemptDue(nowMs: Long, eligible: Boolean, confirmedReadFailure: Boolean = false): Boolean {
        if (!eligible) {
            resetObservation()
            return false
        }
        if (silentSinceMs == UNSET) silentSinceMs = nowMs
        if (!confirmedReadFailure && nowMs - silentSinceMs < DEAD_AFTER_MS) return false
        return lastAttemptAtMs == UNSET ||
            nowMs - lastAttemptAtMs >= BACKOFF_MS[attempts.coerceAtMost(BACKOFF_MS.lastIndex)]
    }

    fun beginAttempt(nowMs: Long): Attempt {
        if (windowStartedAtMs == UNSET) windowStartedAtMs = silentSinceMs
        lastAttemptAtMs = nowMs
        attempts++
        return Attempt(attempts, nowMs - silentSinceMs)
    }

    /** Media state events can restart observation during a single retry window. */
    fun resetObservation() {
        silentSinceMs = UNSET
    }

    /** A usable new route can retry immediately within the current window. */
    fun resetBackoff(): Int {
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
        const val RETRY_WINDOW_MS = 30 * 60_000L
        private val BACKOFF_MS = longArrayOf(DEAD_AFTER_MS, 30_000L, 60_000L, 120_000L, 180_000L)
    }
}
