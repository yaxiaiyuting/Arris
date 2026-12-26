package com.takahashirinta.ncrust.player

import com.takahashirinta.ncrust.player.PlaybackNotificationGate.Decision
import org.junit.Assert.assertEquals
import org.junit.Test

class PlaybackNotificationGateTest {
    private val gate = PlaybackNotificationGate()
    private val card = PlaybackNotificationGate.Card(
        7, "netease", true, true, true, MediaDisplayLines.Lines("Title", "Artist"), null, 0,
    )

    @Test fun repeatedBufferingDoesNotPostEvenAfterTheContentDeadline() {
        assertEquals(Decision.Post, gate.decide(card, 0, false))
        gate.didPost(card, 0)
        repeat(10_000) { assertEquals(Decision.Skip, gate.decide(card.copy(), it * 50L, false)) }
    }

    @Test fun controlsTrackAndForegroundRepairBypassContentDelay() {
        gate.didPost(card, 5)
        assertEquals(Decision.Post, gate.decide(card, 5, true))
        for (change in listOf(card.copy(pause = false), card.copy(ongoing = false),
            card.copy(songId = 8), card.copy(source = "qq"), card.copy(sessionAttached = false))
        ) {
            assertEquals(Decision.Post, gate.decide(change, 6, false))
        }
    }

    @Test fun catchUpUsesTheLastSuccessfulPostAndTheLatestVisibleText() {
        gate.didPost(card, 0)
        val cover = card.copy(artwork = 17)
        assertEquals(Decision.Defer(800), gate.decide(cover, 200, false))
        assertEquals(Decision.Post, gate.decide(cover, 1_000, false))
        // A failed notify must not suppress the retry.
        assertEquals(Decision.Post, gate.decide(cover, 1_001, false))
        gate.didPost(cover, 1_001)
        repeat(99) {
            val line = cover.copy(lines = card.lines.copy(title = "line $it"))
            assertEquals(Decision.Defer(5_000 - it * 50L), gate.decide(line, 1_001 + it * 50L, false))
        }
        val latest = cover.copy(lines = card.lines.copy(title = "last"))
        assertEquals(Decision.Post, gate.decide(latest, 6_001, false))
        gate.didPost(latest, 6_001)
        assertEquals(Decision.Skip, gate.decide(latest, 6_002, false))
    }
}
