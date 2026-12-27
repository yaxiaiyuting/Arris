/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.os.SystemClock
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.DefaultLoadControl
import androidx.media3.exoplayer.LoadControl
import androidx.media3.exoplayer.upstream.DefaultAllocator

/** Physical memory changes read-ahead capacity only. Keep the previously effective start thresholds. */
internal enum class PlaybackBufferProfile(val minMs: Int, val maxMs: Int) {
    LOW(15_000, 30_000),
    STANDARD(30_000, 60_000);

    companion object {
        const val LOW_RAM_TOTAL_BYTES = 3_500L * 1024 * 1024
        const val START_MS = 2_000
        const val RESUME_MS = 12_000

        fun forMemory(bytes: Long) = if (bytes in 1..LOW_RAM_TOTAL_BYTES) LOW else STANDARD
    }
}

/** Keep the same local and streaming settings as Builder.setBufferDurationsMs. */
@OptIn(UnstableApi::class)
internal class PlaybackLoadControl(profile: PlaybackBufferProfile) :
    DefaultLoadControl(
        DefaultAllocator(true, C.DEFAULT_BUFFER_SEGMENT_SIZE),
        profile.minMs, profile.minMs, profile.maxMs, profile.maxMs,
        PlaybackBufferProfile.START_MS, PlaybackBufferProfile.START_MS,
        PlaybackBufferProfile.RESUME_MS, PlaybackBufferProfile.RESUME_MS,
        DEFAULT_TARGET_BUFFER_BYTES,
        DEFAULT_PRIORITIZE_TIME_OVER_SIZE_THRESHOLDS, DEFAULT_PRIORITIZE_TIME_OVER_SIZE_THRESHOLDS,
        DEFAULT_BACK_BUFFER_DURATION_MS, DEFAULT_RETAIN_BACK_BUFFER_FROM_KEYFRAME, emptyMap(),
    ) {
    private val refill = EarlyRefill()

    override fun shouldStartPlayback(parameters: LoadControl.Parameters): Boolean {
        val ready = super.shouldStartPlayback(parameters)
        if (!parameters.rebuffering) return ready
        val fast = refill.canResume(
            parameters.mediaPeriodId.windowSequenceNumber, parameters.lastRebufferRealtimeMs,
            parameters.playbackPositionUs, parameters.bufferedDurationUs, SystemClock.elapsedRealtime(),
            parameters.playWhenReady && parameters.playbackSpeed == 1f,
        )
        return ready || fast
    }
}

/** Playback thread only. Measure newly buffered audio after data starts arriving again. */
internal class EarlyRefill {
    private var window = -1L
    private var firstGapMs = -1L
    private var sampleMs = -1L
    private var sampleUs = 0L
    private var previousUs = 0L

    fun canResume(
        sequence: Long, gapMs: Long, positionUs: Long, bufferedUs: Long, nowMs: Long, playingAtNormalSpeed: Boolean,
    ): Boolean {
        if (sequence != window) {
            window = sequence
            firstGapMs = gapMs
            sampleMs = -1L
            previousUs = 0L
        }
        // A second interruption is evidence that this stream needs the full weak-network reserve.
        if (gapMs < 0 || gapMs != firstGapMs || sequence < 0) return false
        if (!playingAtNormalSpeed || positionUs !in 1L..10_000_000L || bufferedUs < previousUs) {
            firstGapMs = -1L
            return false
        }
        if (bufferedUs == previousUs) return false
        previousUs = bufferedUs
        if (sampleMs < 0) {
            sampleUs = bufferedUs
            sampleMs = nowMs
            return false
        }
        // Require four seconds in hand and at least 2x growth over 750ms or longer.
        val elapsedMs = nowMs - sampleMs
        return bufferedUs >= 4_000_000L && elapsedMs >= 750L && bufferedUs - sampleUs >= 2_000L * elapsedMs
    }
}
