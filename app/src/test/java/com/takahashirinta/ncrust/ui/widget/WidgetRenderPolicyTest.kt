package com.takahashirinta.ncrust.ui.widget

import org.junit.Assert.*
import org.junit.Test

class WidgetRenderPolicyTest {
    private val sample = WidgetSnapshot(true, 1, "夜航", "林间", true, 10_000L, 90_000L, null,
        WidgetSnapshot.DEFAULT_ACCENT, trackTag = "ncm:1", cue = WidgetCue("海岸有风", sungEnd = 0, activeEnd = 1, timed = true))

    @Test fun onlyTheShownContentCanTriggerAnUpdate() {
        val advanced = sample.copy(positionMs = 11_000)
        for (size in WidgetSize.values()) {
            val first = sample.pushKey(size)
            val progress = advanced.pushKey(size)
            val word = sample.copy(cue = WidgetCue("海岸有风", null, 1, 2, true)).pushKey(size)
            assertEquals(size == WidgetSize.LARGE, WidgetPushGate.shouldPush(first, progress))
            assertTrue("Every width displays words", WidgetPushGate.shouldPush(first, word))
            assertFalse(WidgetPushGate.requiresFull(first, progress))
            assertFalse(WidgetPushGate.requiresFull(first, word))
        }
    }

    @Test fun repeatedBufferingDoesNotResendTheSameWidget() {
        for (size in WidgetSize.values()) {
            val key = sample.pushKey(size)
            val buffering = sample.copy(isPlaying = false, showPause = true)
            assertFalse(WidgetPushGate.shouldPush(key, buffering.pushKey(size)))
            assertTrue(WidgetPushGate.requiresFull(key, buffering.copy(showPause = false).pushKey(size)))
        }
    }

    @Test fun changedIntentMetadataOrCoverAlwaysRestoresTheFullView() {
        val key = sample.pushKey(WidgetSize.LARGE)
        assertTrue(WidgetPushGate.requiresFull(null, key))
        listOf(
            key.copy(trackTag = "qm:1"), key.copy(artist = "林海"), key.copy(artworkVersion = 8),
            key.copy(showPause = false), key.copy(title = "晚风"), key.copy(accent = 1),
            key.copy(language = "de-DE"), key.copy(nightMode = 32), key.copy(durationMs = 0),
        ).forEach { assertTrue(WidgetPushGate.requiresFull(key, it)) }
    }

    @Test fun pausingStopsDuplicateUpdatesButLateLyricsAreStillVisible() {
        val key = sample.copy(isPlaying = false, showPause = false, cue = null).pushKey(WidgetSize.LARGE)
        assertFalse(WidgetPushGate.shouldPush(key, key))
        assertTrue(WidgetPushGate.shouldPush(key, key.copy(cue = sample.cue)))
        assertFalse(WidgetPushGate.requiresFull(key, key.copy(cue = sample.cue)))
        assertTrue(WidgetPushGate.requiresFull(key, key.copy(showPause = true)))
    }

    @Test fun useTheWidthAndHeightOfTheSameOrientation() {
        val portrait = WidgetFrame.fromOptions(270, 62, 440, 178, landscape = false)
        val landscape = WidgetFrame.fromOptions(270, 62, 440, 178, landscape = true)
        assertTrue(portrait.spacious)
        assertFalse(portrait.secondLine)
        assertEquals(WidgetSize.MEDIUM, landscape.size)
        assertEquals(440, landscape.width)
        assertTrue(WidgetFrame(320, 190).secondLine)
        assertTrue(WidgetFrame(110, 110).square)
        assertFalse(WidgetFrame(110, 109).square)
        assertFalse(WidgetFrame(0, 0).spacious)
        assertEquals(WidgetSize.LARGE, WidgetFrame.fromOptions(250, 110, 0, 0, false).size)
    }
}
