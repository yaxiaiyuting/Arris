/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 */

package com.takahashirinta.ncrust.player

import androidx.media3.common.C
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.net.SocketTimeoutException
import java.net.UnknownHostException

/**
 * v4.1.15 回归：一次读超时不允许把整首歌判死。
 *
 * 现场是「熄屏 + 耳机，播几秒正常，十几秒后间歇性掉播」。缓冲参数是 30 s 起播 / 60 s 上限，
 * 十几秒绝不可能是缓冲自然耗尽；能在这个尺度上让声音立刻消失的，是 media3 默认策略
 * （3 次重试、0/1/2 s）在 10 s 读超时之后直接 `onPlayerError`，服务再 `stop + clearMediaItems`。
 *
 * 这里把「瞬时错误要等、确定性错误要立刻放弃」钉死在纯逻辑层：阈值改动会直接让用例变红。
 */
class PlaybackLoadPolicyTest {
    @Test
    fun onlyTheCurrentRetryCanBlockRepairs() {
        val retry = PlaybackLoadRetry()
        assertFalse(retry.shouldWait(0L, buffering = true))
        retry.retrying(1L, 1L, 0L, canRefresh = true)
        assertFalse(retry.shouldWait(2L, buffering = false))
        retry.finished(2L)
        assertTrue(retry.shouldWait(2L, buffering = true))
        assertFalse(retry.shouldWait(1L + PlaybackLoadPolicyRules.LOAD_RETRY_GRACE_MS, buffering = true))
        retry.retrying(1L, 100_000L, 0L, canRefresh = true)
        retry.finished(1L)
        assertFalse(retry.shouldWait(100_001L, buffering = true))
    }

    @Test
    fun refreshOnlyAnInterruptedStreamWithRepeatedFailuresAndNoProgress() {
        val retry = PlaybackLoadRetry()
        fun fails(task: Long = 1, bytes: Long = 100, allowed: Boolean = true) =
            retry.retrying(task, 1_000L, bytes, allowed)
        fun eligible() = retry.canRefreshStream(2_000L, buffering = true, bufferedMs = 0L)
        repeat(5) { fails() }
        assertFalse(eligible())
        retry.playing()
        repeat(2) { fails() }
        assertFalse(eligible())
        fails(bytes = 200)
        assertFalse(eligible())
        repeat(2) { fails(bytes = 200) }
        assertTrue(eligible())
        assertFalse(retry.canRefreshStream(2_000L, buffering = false, bufferedMs = 0L))
        assertFalse(retry.canRefreshStream(2_000L, buffering = true, bufferedMs = 2_000L))
        assertFalse(retry.canRefreshStream(100_000L, buffering = true, bufferedMs = 0L))
        fails(task = 2, bytes = 200)
        assertFalse(eligible())
        repeat(2) { fails(task = 2, bytes = 200) }
        retry.finished(1)
        assertTrue(eligible())
        fails(task = 2, bytes = 200, allowed = false)
        assertFalse(eligible())
        repeat(3) { fails() }
        retry.playing()
        assertFalse(eligible())
        retry.reset()
        repeat(3) { fails() }
        assertFalse(eligible())
    }

    @Test
    fun networkHandoverOnlyAppliesToLoadsThatStartedOnThePreviousRoute() {
        val retry = PlaybackLoadRetry()
        assertFalse(retry.needsHandover(10L))
        retry.routeChanged(11L)
        retry.retrying(1L, 15L, 0L, canRefresh = true)
        assertTrue(retry.needsHandover(10L))
        assertFalse(retry.needsHandover(11L))
        retry.reset()
        assertFalse(retry.shouldWait(16L, buffering = true))
        assertFalse(retry.needsHandover(12L))
    }

    @Test
    fun localFileAndParsingFailuresDoNotGetTheNetworkRetryLadder() {
        assertFalse(PlaybackLoadPolicyRules.isTransient(java.io.FileNotFoundException()))
        assertFalse(PlaybackLoadPolicyRules.isTransient(java.io.IOException("invalid format")))
        assertTrue(PlaybackLoadPolicyRules.isTransient(java.net.SocketException("reset")))
    }


    @Test
    fun `瞬时读超时按一到三十秒递增重试六次`() {
        val timeout = SocketTimeoutException("Read timed out")
        val expected = longArrayOf(1_000L, 2_000L, 4_000L, 8_000L, 16_000L, 30_000L)
        for ((index, delay) in expected.withIndex()) {
            assertEquals(delay, PlaybackLoadPolicyRules.delayFor(timeout, index + 1))
        }
    }

    @Test
    fun `第六次之后放弃并交回上层`() {
        val timeout = SocketTimeoutException("Read timed out")
        assertEquals(C.TIME_UNSET, PlaybackLoadPolicyRules.delayFor(timeout, 7))
        assertEquals(C.TIME_UNSET, PlaybackLoadPolicyRules.delayFor(timeout, 99))
    }

    @Test
    fun `六次退避合计覆盖满 buffer 窗口`() {
        // 30 s 起播 / 60 s 上限；重试窗口必须能跨过一整个 buffer，否则「缓冲还在放、
        // 网络已经恢复」这一段仍然会被判死。
        val total = PlaybackLoadPolicyRules.RETRY_DELAYS_MS.sum()
        assertTrue("total=$total", total >= 60_000L)
    }

    @Test
    fun `DNS 暂时失败也属于瞬时错误`() {
        val unknownHost = UnknownHostException("interface3.music.163.com")
        assertTrue(PlaybackLoadPolicyRules.isTransient(unknownHost))
        assertEquals(1_000L, PlaybackLoadPolicyRules.delayFor(unknownHost, 1))
    }

    @Test
    fun `五零三与四二九重试 四零三立刻放弃`() {
        assertTrue(PlaybackLoadPolicyRules.isTransientStatus(503))
        assertTrue(PlaybackLoadPolicyRules.isTransientStatus(429))
        assertTrue(PlaybackLoadPolicyRules.isTransientStatus(408))
        assertFalse(PlaybackLoadPolicyRules.isTransientStatus(403))
        assertFalse(PlaybackLoadPolicyRules.isTransientStatus(404))
        assertFalse(PlaybackLoadPolicyRules.isTransientStatus(416))
    }


    @Test
    fun `loader 正在重试时不拆播放器`() {
        // 卡顿自愈是 stop + seekTo + prepare，会把 loader 的重试链整条作废。
        // 只在「确实在 BUFFERING 且刚刚报过 load error」时让路。
        assertTrue(PlaybackLoadPolicyRules.shouldDeferStallRepair(inLoadRetry = true, buffering = true))
        assertFalse(PlaybackLoadPolicyRules.shouldDeferStallRepair(inLoadRetry = true, buffering = false))
        assertFalse(PlaybackLoadPolicyRules.shouldDeferStallRepair(inLoadRetry = false, buffering = true))
        // 90 s 必须覆盖整条退避阶梯（60 s）还留出恢复余量。
        assertTrue(PlaybackLoadPolicyRules.LOAD_RETRY_GRACE_MS >= PlaybackLoadPolicyRules.RETRY_DELAYS_MS.sum())
    }
}
