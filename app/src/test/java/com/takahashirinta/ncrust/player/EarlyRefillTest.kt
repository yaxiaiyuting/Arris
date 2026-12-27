/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class EarlyRefillTest {
    private val refill = EarlyRefill()

    private fun sample(
        ms: Long, audioMs: Long, window: Long = 1, gap: Long = 0, position: Long = 4_000, playing: Boolean = true,
    ) = refill.canResume(window, gap, position * 1_000, audioMs * 1_000, ms, playing)

    @Test fun measuresFreshAudioFromFirstBytesAndRequiresFourSecondsInHand() {
        assertFalse(sample(0, 0))
        assertFalse(sample(3_000, 300))
        assertFalse(sample(3_500, 2_000))
        assertFalse(sample(4_000, 3_999))
        assertTrue(sample(4_400, 4_000))
    }

    @Test fun aSingleBurstOrSlowGrowthCannotShortenTheWeakNetworkReserve() {
        assertFalse(sample(0, 200))
        assertFalse(sample(400, 4_200))
        assertFalse(sample(1_000, 4_200))
        assertFalse(sample(4_000, 6_000))
        assertFalse(sample(8_000, 11_000))
    }

    @Test fun evenAQuickSecondRefillWaitsForTheNormalThresholdUntilTheTrackChanges() {
        assertFalse(sample(0, 1_000))
        assertTrue(sample(1_500, 4_000))
        assertFalse(sample(3_000, 500, gap = 3_000))
        assertFalse(sample(4_500, 6_000, gap = 3_000))
        assertFalse(sample(8_000, 500, window = 2, gap = 8_000))
        assertTrue(sample(9_500, 5_000, window = 2, gap = 8_000))
    }

    @Test fun pauseSpeedChangeOrBufferLossInvalidatesTheSample() {
        assertFalse(sample(0, 500))
        assertFalse(sample(900, 4_000, playing = false))
        assertFalse(sample(1_000, 5_000))
        assertFalse(sample(2_000, 2_000, window = 2))
        assertFalse(sample(2_500, 1_000, window = 2))
        assertFalse(sample(3_200, 6_000, window = 2))
    }

    @Test fun theFirstUnderrunCanRefillQuicklyEvenMinutesIntoTheTrack() {
        for ((index, position) in listOf(10_001L, 120_000L).withIndex()) {
            val window = index.toLong()
            assertFalse(sample(0, 500, window, position = position))
            assertTrue(sample(1_200, 4_000, window, position = position))
            assertFalse(sample(2_500, 8_000, window, gap = 2_000L, position = position))
        }
    }

    @Test fun ignoresStartupAndUnidentifiedInterruptions() {
        for ((index, position) in listOf(0L, -1L).withIndex()) {
            assertFalse(sample(0, 500, window = index.toLong(), position = position))
            assertFalse(sample(1_000, 5_000, window = index.toLong(), position = position))
        }
        assertFalse(sample(0, 500, gap = -1L))
        assertFalse(sample(1_000, 5_000, gap = -1L))
    }
}
