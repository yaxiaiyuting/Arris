/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.widget

import com.takahashirinta.ncrust.lyric.LrcLine
import com.takahashirinta.ncrust.lyric.LrcWord
import com.takahashirinta.ncrust.lyric.LyricClock
import com.takahashirinta.ncrust.ui.player.currentLineIndex
import kotlin.math.ceil

/** UTF-16 offsets in the original line. The current word is [sungEnd, activeEnd). */
data class WidgetCue(
    val text: String,
    val next: String? = null,
    val sungEnd: Int = 0,
    val activeEnd: Int = 0,
    val timed: Boolean = false,
    val soft: Boolean = timed,
)

internal data class WidgetMoment(val cue: WidgetCue?, val nextAtMs: Long?)

/** Immutable index shared by all widgets. Never synthesizes word timing for an LRC-only line. */
internal class WidgetLyrics(
    val lines: List<LrcLine>,
    val wordsEnabled: Boolean,
    val soft: Boolean = true,
) {
    private val starts = LyricClock.lineStarts(lines, wordsEnabled)

    fun at(positionMs: Long, includeNext: Boolean = true): WidgetMoment {
        val index = currentLineIndex(positionMs, starts)
        val nextAt = starts.getOrNull(index + 1)
        if (index < 0) return WidgetMoment(null, nextAt)
        val line = lines[index]
        if (line.text.isBlank()) return WidgetMoment(null, nextAt)
        val nextText = if (includeNext) lines.getOrNull(index + 1)?.text?.takeIf(String::isNotBlank) else null

        var sung = 0
        var active = 0
        var lastEnd = line.endMs?.takeIf { it > line.timeMs }
        var next = nextAt
        var timed = false
        if (wordsEnabled) {
            for (word in line.words) {
                if (!word.validFor(line.text)) continue
                val end = word.startMs + word.durationMs
                lastEnd = maxOf(lastEnd ?: end, end)
                timed = true
                if (word.startMs > positionMs) {
                    next = minOf(next ?: word.startMs, word.startMs)
                } else if (positionMs < end) {
                    // Overlapping syllables follow the most recently reached text.
                    if (word.charEndExclusive > active) {
                        sung = word.charStart
                        active = word.charEndExclusive
                    }
                    next = minOf(next ?: end, end)
                } else if (word.charEndExclusive >= active) {
                    sung = word.charEndExclusive
                    active = sung
                }
            }
        }
        // Do not freeze the last word through a known instrumental break or outro.
        if (lastEnd != null && (nextAt == null || nextAt - lastEnd >= 5_000L)) {
            if (positionMs >= lastEnd) return WidgetMoment(null, nextAt)
            next = minOf(next ?: lastEnd, lastEnd)
        }
        return WidgetMoment(WidgetCue(line.text, nextText, sung, active, timed, timed && soft), next)
    }

    private fun LrcWord.validFor(text: String): Boolean =
        durationMs > 0L && startMs >= 0L && startMs <= Long.MAX_VALUE - durationMs &&
            charStart >= 0 && charEndExclusive in (charStart + 1)..text.length &&
            charStart < text.length && !text[charStart].isLowSurrogate() &&
            (charEndExclusive == text.length || !text[charEndExclusive].isLowSurrogate())

    companion object {
        // The regular progress callback samples every 500ms. Only fill gaps before its next sample.
        const val MIN_INTERVAL_MS = 140L

        fun wakeDelay(
            nextAt: Long?, position: Long, speed: Float, sinceLastWakeMs: Long = MIN_INTERVAL_MS,
        ): Long? {
            if (nextAt == null || nextAt <= position || speed <= 0f || !speed.isFinite()) return null
            val wallMs = ceil((nextAt - position) / speed.toDouble()).toLong()
            // A regular progress tick just before a word must not postpone the word by 140 ms.
            val remaining = MIN_INTERVAL_MS - sinceLastWakeMs.coerceIn(0L, MIN_INTERVAL_MS)
            return wallMs.coerceAtLeast(remaining).takeIf { it < 500L }
        }
    }
}
