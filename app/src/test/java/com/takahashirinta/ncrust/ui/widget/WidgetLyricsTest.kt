package com.takahashirinta.ncrust.ui.widget

import com.takahashirinta.ncrust.lyric.LrcLine
import com.takahashirinta.ncrust.lyric.LrcWord
import org.junit.Assert.*
import org.junit.Test

class WidgetLyricsTest {
    private val first = LrcLine(1_000, "松林 风", listOf(
        LrcWord(900, 225, "松", 0, 1),
        LrcWord(1_125, 275, "林", 1, 2),
        LrcWord(1_600, 300, "风", 3, 4),
    ))
    private val second = LrcLine(2_000, "沿途的光")
    private val track = WidgetLyrics(listOf(first, second), true)

    @Test fun followsActualSyllablesAndRewindsInTheSameSecond() {
        assertEquals(WidgetMoment(null, 900), track.at(899))
        assertEquals(WidgetCue(first.text, second.text, 0, 1, true), track.at(900).cue)
        assertEquals(1_125L, track.at(1_003).nextAtMs)
        assertEquals(WidgetCue(first.text, second.text, 1, 2, true), track.at(1_125).cue)
        assertEquals(WidgetCue(first.text, second.text, 2, 2, true), track.at(1_400).cue)
        assertEquals(1_600L, track.at(1_495).nextAtMs)
        assertEquals(WidgetCue(first.text, second.text, 3, 4, true), track.at(1_605).cue)
        assertEquals(WidgetCue(second.text), track.at(2_000).cue)
        assertEquals(1, track.at(1_180).cue!!.sungEnd)
    }

    @Test fun hidingNextLinePreservesWordTimingAndLineChanges() {
        val hidden = track.at(1_125, includeNext = false)
        assertEquals(WidgetMoment(WidgetCue(first.text, null, 1, 2, true), 1_400), hidden)
        assertEquals(WidgetCue(second.text), track.at(2_000, includeNext = false).cue)
        assertEquals(second.text, track.at(1_125).cue?.next)
    }

    @Test fun offModeHonorsLineTimestampsAndDoesNotWakeForWords() {
        val plain = WidgetLyrics(listOf(first, second), false)
        assertNull(plain.at(950).cue)
        assertEquals(WidgetMoment(WidgetCue(first.text, second.text), 2_000), plain.at(1_125))
        assertNull(plain.at(2_001).nextAtMs)
    }

    @Test fun malformedOrAbsentTimingFallsBackToTheOriginalLine() {
        val text = "🌲森林"
        val invalid = LrcLine(0, text, listOf(
            LrcWord(0, 20, "?", 0, 1), LrcWord(0, 0, "森", 2, 3),
            LrcWord(0, 100, "?", 2, 5), LrcWord(Long.MAX_VALUE, 10, "林", 3, 4),
        ))
        assertEquals(WidgetMoment(WidgetCue(text), null), WidgetLyrics(listOf(invalid), true).at(1))
        assertEquals(WidgetMoment(null, null), WidgetLyrics(emptyList(), true).at(0))
        assertEquals(WidgetMoment(null, 2_000), WidgetLyrics(listOf(LrcLine(0, " "), second), true).at(0))
    }

    @Test fun releaseHighlightAtTheOutroAndHideKnownLongGaps() {
        val interlude = WidgetLyrics(listOf(first, second.copy(timeMs = 10_000L)), true)
        assertEquals(1_900L, interlude.at(1_601).nextAtMs)
        assertEquals(WidgetMoment(null, 10_000L), interlude.at(1_900))
        assertNull(WidgetLyrics(listOf(first), true).at(1_900).cue)
        assertEquals(second.text, interlude.at(10_000).cue?.text)
    }

    @Test fun onlyBridgeBoundariesBeforeTheNextRegularSample() {
        assertNull(WidgetLyrics.wakeDelay(null, 0, 1f))
        assertNull(WidgetLyrics.wakeDelay(500, 0, 1f))
        assertNull(WidgetLyrics.wakeDelay(400, 0, .5f))
        assertNull(WidgetLyrics.wakeDelay(400, 0, 0f))
        assertNull(WidgetLyrics.wakeDelay(400, 400, 1f))
        assertEquals(200L, WidgetLyrics.wakeDelay(800, 400, 2f))
        assertEquals(1L, WidgetLyrics.wakeDelay(401, 400, 1f))
        assertEquals(WidgetLyrics.MIN_INTERVAL_MS, WidgetLyrics.wakeDelay(401, 400, 1f, sinceLastWakeMs = 0))
        assertEquals(40L, WidgetLyrics.wakeDelay(410, 400, 1f, sinceLastWakeMs = 100))
    }
}
