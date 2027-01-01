/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import org.junit.Assert.assertEquals
import org.junit.Test

class PlaybackBufferProfileTest {
    @Test fun physicalMemoryChangesOnlyReadAhead() {
        val mib = 1024L * 1024
        val low = PlaybackBufferProfile.forMemory(3072 * mib)
        val standard = PlaybackBufferProfile.forMemory(4096 * mib)
        assertEquals(15_000 to 30_000, low.minMs to low.maxMs)
        assertEquals(30_000 to 60_000, standard.minMs to standard.maxMs)
        assertEquals(low, PlaybackBufferProfile.forMemory(3500 * mib))
        assertEquals(standard, PlaybackBufferProfile.forMemory(3500 * mib + 1))
        assertEquals(standard, PlaybackBufferProfile.forMemory(0))
        assertEquals(2_000, PlaybackBufferProfile.START_MS)
        assertEquals(12_000, PlaybackBufferProfile.RESUME_MS)
    }
}
