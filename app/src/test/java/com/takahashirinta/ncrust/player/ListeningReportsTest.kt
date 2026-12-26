package com.takahashirinta.ncrust.player

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ListeningReportsTest {
    private var now = 0L
    private var generation: Long? = 17L
    private val starts = mutableListOf<Long>()
    private val plays = mutableListOf<Triple<Long, Long, Long>>()
    private val reports = ListeningReports({ now }, { starts.add(it); generation }) { id, ms, owner ->
        plays.add(Triple(id, ms, owner))
    }

    private fun start(id: Long = 1L, eligible: Boolean = true) {
        reports.begin(id)
        reports.setPlaying(true)
        reports.started(id, 100_000L, eligible)
    }

    @Test fun noEarlyPayoutAndBufferingAndPauseAreExcluded() {
        start()
        now = 80_000L
        reports.duration(1, 100_000L)
        assertTrue(plays.isEmpty())
        repeat(80) {
            reports.setPlaying(false)
            now += 800L
            reports.setPlaying(true)
            reports.started(1L, 100_000L, true)
            now += 250L
        }
        reports.finish()
        reports.finish()
        assertEquals(listOf(1L), starts)
        assertEquals(listOf(Triple(1L, 100_000L, 17L)), plays)
    }

    @Test fun gaplessSwitchAndExplicitReplayUseIndependentClocks() {
        start()
        now += 79_999L
        start(2L)
        now += 85_250L
        reports.restartOnNextBegin(2L)
        start(2L)
        now += 90_000L
        reports.finish()
        assertEquals(listOf(1L, 2L, 2L), starts)
        assertEquals(listOf(Triple(2L, 85_250L, 17L), Triple(2L, 90_000L, 17L)), plays)
    }

    @Test fun aTrialASignedOutStartAndAnAccountSwitchCantContributeToANewAccount() {
        start(eligible = false)
        now += 99_000L
        reports.started(1L, 100_000L, true)
        now += 5_000L
        generation = null
        start(2L)
        now += 85_000L
        generation = 18L
        reports.started(2L, 100_000L, true)
        start(3L)
        now += 90_000L
        generation = 19L
        reports.finish()
        assertEquals(listOf(Triple(3L, 90_000L, 18L)), plays)
    }

    @Test fun requireBothHttpAndBusinessAcknowledgement() {
        val ok = """{"code":200}"""
        assertTrue(PlayReporter.acknowledged(200, ok))
        assertTrue(PlayReporter.acknowledged(200, """{"code":"200"}"""))
        assertFalse(PlayReporter.acknowledged(500, ok))
        listOf("", "null", "{}", "[]", "bad", """{"code":401}""", """{"code":null}""").forEach {
            assertFalse(PlayReporter.acknowledged(200, it))
        }
    }
}
