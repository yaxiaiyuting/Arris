package com.takahashirinta.ncrust.player

/**
 * The regular stall detector sees a little progress and restarts on every state edge.
 * Measure repeated BUFFERING entries across those edges. Never carry the window across
 * a seek, track change, pause or loss of audio focus.
 */
internal class RebufferLoopDetector {
    private var entries = 0
    private var firstAt = 0L
    private var firstPosition = 0L

    fun reset() { entries = 0 }

    fun buffering(now: Long, position: Long) {
        if (entries == 0) {
            firstAt = now
            firstPosition = position
        }
        entries++
    }

    /** Sample on the service's ordinary two-second stall check, never from a player callback. */
    fun stalled(now: Long, position: Long, speed: Float, hasBufferedAudio: Boolean): Boolean {
        if (entries == 0) return false
        val elapsed = now - firstAt
        if (elapsed < 6_000L) return false
        val count = entries
        reset()
        // Conservative threshold: at least four rebufferings per second and less than
        // a quarter of the expected progress despite already having audio to play.
        return hasBufferedAudio && count * 1_000L >= elapsed * 4 &&
            position >= firstPosition && position - firstPosition < elapsed * speed * .25f
    }
}
