/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 */

package com.takahashirinta.ncrust.player

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PlaybackRecoveryTest {
    private val recovery = PlaybackRecovery()

    @Test
    fun `持续静音满十五秒才重新取链`() {
        assertFalse(isDue(0L))
        assertFalse(isDue(14_999L))
        assertTrue(isDue(15_000L))
        assertEquals(PlaybackRecovery.Attempt(1, 15_000L), recovery.beginAttempt(15_000L))
    }

    @Test
    fun `后续尝试按三十秒到三分钟退避`() {
        var now = 15_000L
        isDue(0L)
        assertTrue(isDue(now))
        recovery.beginAttempt(now)

        for ((index, delay) in listOf(30_000L, 60_000L, 120_000L, 180_000L, 180_000L).withIndex()) {
            assertFalse(isDue(now + delay - 1L))
            now += delay
            assertTrue(isDue(now))
            assertEquals(index + 2, recovery.beginAttempt(now).number)
        }
    }

    @Test
    fun `暂时失去恢复条件后重新累计静音时长`() {
        assertFalse(isDue(0L))
        assertFalse(recovery.isAttemptDue(14_000L, eligible = false))
        assertFalse(isDue(20_000L))
        assertFalse(isDue(34_999L))
        assertTrue(isDue(35_000L))
    }

    @Test
    fun `暂停后只有失败标记能维持恢复播放的意图`() {
        assertFalse(isDue(0L, playWhenReady = false))
        recovery.pauseForFailure(1_000L)
        assertFalse(isDue(1_000L, playWhenReady = false))
        assertTrue(isDue(16_000L, playWhenReady = false))
        recovery.reset()
        assertFalse(isDue(17_000L, playWhenReady = false))
    }

    @Test
    fun `同曲重新装入媒体项后保留退避和总窗口`() {
        recovery.pauseForFailure(0L)
        isDue(0L, playWhenReady = false)
        assertTrue(isDue(15_000L, playWhenReady = false))
        recovery.beginAttempt(15_000L)
        recovery.mediaPrepared()
        recovery.resetObservation()

        assertFalse(recovery.wantsRecovery(16_000L, playWhenReady = false))
        assertFalse(isDue(16_000L))
        assertFalse(isDue(44_999L))
        assertTrue(isDue(45_000L))
        assertTrue(recovery.wantsRecovery(1_800_000L, playWhenReady = true))
        assertFalse(isDue(1_800_001L))
    }

    @Test
    fun `还未收到失败暂停的卡播也有三十分钟上限`() {
        isDue(1_000L)
        assertTrue(isDue(16_000L))
        recovery.beginAttempt(16_000L)
        assertTrue(isDue(1_801_000L))
        assertFalse(isDue(1_801_001L))
    }

    @Test
    fun `网络恢复跳过当前退避并保留原来的截止时间`() {
        isDue(0L)
        assertTrue(isDue(15_000L))
        recovery.beginAttempt(15_000L)
        assertFalse(isDue(18_000L))
        assertEquals(1, recovery.resetBackoff())
        assertTrue(isDue(18_000L))
        assertEquals(1, recovery.beginAttempt(18_000L).number)
        assertEquals(1, recovery.resetBackoff())
        assertFalse(isDue(1_800_001L))
    }

    @Test
    fun `同一轮再次失败沿用原窗口而新播放重新计时`() {
        recovery.pauseForFailure(0L)
        recovery.mediaPrepared()
        recovery.pauseForFailure(1_799_000L)
        assertFalse(recovery.wantsRecovery(1_800_001L, playWhenReady = false))

        recovery.reset()
        assertFalse(isDue(1_800_001L))
        assertTrue(isDue(1_815_001L))
        assertEquals(1, recovery.beginAttempt(1_815_001L).number)
    }

    private fun isDue(nowMs: Long, playWhenReady: Boolean = true): Boolean =
        recovery.isAttemptDue(nowMs, recovery.wantsRecovery(nowMs, playWhenReady))
}
