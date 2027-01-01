package com.takahashirinta.ncrust.player

/**
 * One gate for every producer of notification 1. A renderer can repeatedly go
 * READY → BUFFERING → READY with no change to the button, track or text.
 * Position and instantaneous isPlaying belong to MediaSession, never this key.
 */
internal class PlaybackNotificationGate {
    data class Card(
        val songId: Long?,
        val source: String?,
        val pause: Boolean,
        val ongoing: Boolean,
        val sessionAttached: Boolean,
        val lines: MediaDisplayLines.Lines,
        val artwork: Int?,
        val color: Int,
    )

    sealed interface Decision {
        data object Post : Decision
        data object Skip : Decision
        data class Defer(val delayMs: Long) : Decision
    }

    private var posted: Card? = null
    private var postedAt = 0L

    fun decide(next: Card, now: Long, restore: Boolean): Decision {
        val previous = posted ?: return Decision.Post
        if (restore) return Decision.Post
        if (next == previous) return Decision.Skip
        if (next.songId != previous.songId || next.source != previous.source ||
            next.pause != previous.pause || next.ongoing != previous.ongoing ||
            next.sessionAttached != previous.sessionAttached
        ) return Decision.Post

        // Allow artwork to arrive soon after the first text-only foreground card.
        // A rapid succession of palette, artwork and lyric changes gets one trailing post.
        val interval = if (next.artwork != previous.artwork || next.color != previous.color) {
            1_000L
        } else NotifyPace.DEFAULT_CONTENT_INTERVAL_MS
        val elapsed = now - postedAt
        return if (elapsed in 0 until interval) Decision.Defer(interval - elapsed) else Decision.Post
    }

    fun didPost(card: Card, now: Long) {
        posted = card
        postedAt = now
    }
}
