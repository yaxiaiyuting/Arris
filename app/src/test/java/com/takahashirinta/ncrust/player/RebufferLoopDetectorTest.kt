package com.takahashirinta.ncrust.player

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RebufferLoopDetectorTest {
    private val detector = RebufferLoopDetector()
    private fun oscillate(count: Int = 60) {
        repeat(count) { detector.buffering(it * 100L, it * 10L) }
    }

    @Test fun slowClockWithBufferedAudioTriggersOncePerWindow() {
        oscillate()
        assertFalse(detector.stalled(5_999, 600, 1f, true))
        assertTrue(detector.stalled(6_000, 600, 1f, true))
        assertFalse(detector.stalled(8_000, 800, 1f, true))
    }

    @Test fun normalProgressAndRealNetworkWaitsAreNotStalls() {
        oscillate()
        assertFalse(detector.stalled(6_000, 600, 1f, false))
        oscillate()
        assertFalse(detector.stalled(6_000, 1_500, .5f, true))
        oscillate(3)
        assertFalse(detector.stalled(6_000, 100, 1f, true))
    }

    @Test fun seekOrChangeOfIntentCancelsTheWindow() {
        oscillate()
        detector.reset()
        assertFalse(detector.stalled(6_000, 1L, 1f, true))
    }
}
