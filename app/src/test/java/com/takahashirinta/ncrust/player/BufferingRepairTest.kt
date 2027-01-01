/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.yield
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class BufferingRepairTest {
    private val link = SongUrlResult("https://example.invalid/test", "standard")

    @Test fun refilledOrReplacedItemRejectsLateUrl() = runBlocking {
        val gate = BufferingRepair()
        val response = CompletableDeferred<SongUrlResult>()
        var buffering = true
        gate.start(this, { response.await() }, { buffering }) { error("late replacement") }
        yield()
        buffering = false
        response.complete(link)
        yield()
        assertFalse(gate.active)
    }

    @Test fun simultaneousRouteAndWatchdogOnlyResolveOnce() = runBlocking {
        val gate = BufferingRepair()
        var calls = 0
        var applied = 0
        repeat(2) {
            gate.start(this, { calls++; link }, { true }) { applied++ }
        }
        yield()
        assertEquals(1, calls)
        assertEquals(1, applied)
    }

    @Test fun briefFocusInterruptionHoldsOneResult() = runBlocking {
        val gate = BufferingRepair()
        val response = CompletableDeferred<SongUrlResult>()
        var applied = 0
        gate.start(this, { response.await() }, { true }) { applied++ }
        yield()
        gate.setTransientFocusLoss(true)
        response.complete(link)
        yield()
        assertTrue(gate.active)
        assertEquals(0, applied)
        gate.setTransientFocusLoss(false)
        withTimeout(1_000L) { while (gate.active) yield() }
        assertEquals(1, applied)
        assertFalse(gate.expiredDuringFocusLoss)
    }

    @Test fun prolongedFocusLossDiscardsUrlAndAllowsFreshLookup() = runBlocking {
        val gate = BufferingRepair(focusGraceMs = 20L)
        gate.start(this, { gate.setTransientFocusLoss(true); link }, { true }) { error("expired result") }
        withTimeout(1_000L) { while (gate.active) delay(5) }
        assertTrue(gate.expiredDuringFocusLoss)
        gate.start(this, { error("no focus") }, { true }) { error("no focus") }
        gate.setTransientFocusLoss(false)
        var applied = false
        gate.start(this, { link }, { true }) { applied = true }
        yield()
        assertTrue(applied)
        assertFalse(gate.expiredDuringFocusLoss)
    }

    @Test fun pauseWhileWaitingForFocusRevokesTheResult() = runBlocking {
        val gate = BufferingRepair()
        gate.start(this, { gate.setTransientFocusLoss(true); link }, { true }) { error("paused") }
        yield()
        gate.cancel()
        gate.setTransientFocusLoss(false)
        yield()
        assertFalse(gate.active)
        assertFalse(gate.expiredDuringFocusLoss)
    }

    @Test fun failedSpeculativeLookupNeverReplacesOriginal() = runBlocking {
        val gate = BufferingRepair()
        gate.start(this, { null }, { true }) { error("unavailable") }
        yield()
        assertFalse(gate.active)
    }
}
