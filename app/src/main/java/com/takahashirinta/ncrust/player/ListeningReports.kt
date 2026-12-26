package com.takahashirinta.ncrust.player

/** One listening interval per real play, including gapless transitions and same-track repeats. */
internal class ListeningReports(
    now: () -> Long,
    private val reportStart: (Long) -> Long?,
    private val reportPlay: (songId: Long, playedMs: Long, generation: Long) -> Unit,
) {
    private val clock = ListeningClock(now)
    private data class Episode(
        val id: Long,
        val generation: Long?,
        val baselineMs: Long,
        var durationMs: Long,
    )
    private var episode: Episode? = null
    private var finished = false

    fun restartOnNextBegin(id: Long) = clock.restartOnNextBegin(id)

    fun begin(id: Long, restart: Boolean = false) {
        val previous = episode
        val played = previous?.let { clock.playedMs(it.id) } ?: 0L
        if (!clock.begin(id, restart || finished)) return
        episode = null
        finished = false
        if (previous != null) settle(previous, played)
    }

    fun setPlaying(playing: Boolean) = clock.setPlaying(playing)

    /** Called only with the actual currently playing media item, never a queued request. */
    fun started(id: Long, durationMs: Long, eligible: Boolean) {
        if (clock.songId != id || finished) begin(id)
        if (!eligible || id <= 0L) {
            episode = null
            return
        }
        // A signed-out start also owns its interval. Logging in later can't claim that time.
        if (episode == null) episode = Episode(id, reportStart(id), clock.playedMs(id), durationMs)
        duration(id, durationMs)
    }

    fun duration(id: Long?, durationMs: Long) {
        if (durationMs > 0L && episode?.id == id) episode?.durationMs = durationMs
    }

    fun finish() {
        finished = true
        val last = episode ?: return
        episode = null
        settle(last, clock.playedMs(last.id))
    }

    private fun settle(last: Episode, totalMs: Long) {
        val generation = last.generation ?: return
        val listenedMs = totalMs - last.baselineMs
        if (PlayReporter.reachedCompletion(listenedMs, last.durationMs)) {
            reportPlay(last.id, listenedMs, generation)
        }
    }
}
