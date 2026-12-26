/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * 桌面更新只在可见内容改变时发出。歌词、时钟不应使封面重新传输。
 */

package com.takahashirinta.ncrust.ui.widget

/** Compare what will be shown, including late metadata and covers replaced in the same second. */
data class WidgetPushKey(
    val hasContent: Boolean,
    val songId: Long,
    val isPlaying: Boolean,
    val positionSec: Int,
    val size: WidgetSize,
    val hasArtwork: Boolean,
    val showPause: Boolean = isPlaying,
    val trackTag: String? = null,
    val title: String = "",
    val artist: String = "",
    val accent: Int = 0,
    val artworkVersion: Int = 0,
    val durationMs: Long = 0L,
    val cue: WidgetCue? = null,
    val language: String = "",
    val nightMode: Int = 0,
)

object WidgetPushGate {
    fun shouldPush(previous: WidgetPushKey?, next: WidgetPushKey): Boolean = previous != next

    /** A partial RemoteViews is only safe after a successful full render for this widget. */
    fun requiresFull(previous: WidgetPushKey?, next: WidgetPushKey): Boolean =
        previous == null || previous.copy(positionSec = next.positionSec, cue = next.cue) != next
}

/** Cap full-update cover traffic. A partial update never contains bitmaps. */
object WidgetArtworkPolicy {

    /** 部分宿主会清理位图。仅在大卡进度变化时定期补发，不单独设置闹钟。 */
    const val RESHIP_INTERVAL_SEC = 15

    /** 位图目标的像素下限：再小就是马赛克了（40dp 的封面在 mdpi 上只有 40px）。 */
    const val MIN_TARGET_PX = 48

    /** 一张 192px 的 ARGB_8888 封面占 144 KiB，所有尺寸共享同一份缩略图。 */
    const val MAX_TARGET_PX = 192

    /**
     * 封面目标像素 = 卡片上的 dp 尺寸 × 屏幕密度，再夹到 [MIN_TARGET_PX] ~ [MAX_TARGET_PX]。
     *
     * 纯函数（密度从参数进来）——「压到卡片像素尺寸」这件事的正确性不依赖真机。
     */
    fun targetPx(coverDp: Int, density: Float): Int {
        val raw = (coverDp.coerceAtLeast(0) * density.coerceAtLeast(0f))
        return when {
            raw.isNaN() -> MIN_TARGET_PX
            raw <= MIN_TARGET_PX.toFloat() -> MIN_TARGET_PX
            raw >= MAX_TARGET_PX.toFloat() -> MAX_TARGET_PX
            else -> raw.toInt()
        }
    }

    /** 曲目或目标变化立即补发。布局重建及新封面另由 [WidgetPushGate.requiresFull] 处理。 */
    fun shouldShip(
        sameSong: Boolean,
        sameTarget: Boolean,
        secSinceLastShip: Int,
    ): Boolean {
        if (!sameSong || !sameTarget) return true
        return secSinceLastShip >= RESHIP_INTERVAL_SEC
    }
}

/**
 * 「桌面上到底有没有我们的卡片」的**查询节流**。
 *
 * `AppWidgetManager.getAppWidgetIds` 是一次 Binder 往返。放在 2Hz 的 ticker 里就是
 * 「没人用桌面卡片的人也每秒被叫醒两次」。这里的判据是：
 * 距上次查询不足 [REFRESH_INTERVAL_SEC] 且上次查到 0 个卡片 ⇒ 直接跳过，
 * 连 Binder 都不发。**添加卡片必然走 `onUpdate`**（系统添加时就会调），
 * 那条路径会立刻把缓存刷成非空，所以这个 30 秒的窗口不会让新卡片漏推。
 */
object WidgetPresencePolicy {

    /** 缓存有效期。30 秒足够覆盖「用户刚删掉卡片」的窗口，也不会让查询变得频繁。 */
    const val REFRESH_INTERVAL_SEC = 30

    /** @param lastRefreshSec 上次查询的时刻（`elapsedRealtime` 秒）；负数 = 从未查询过。 */
    fun shouldRefresh(nowSec: Long, lastRefreshSec: Long): Boolean =
        lastRefreshSec < 0L || nowSec - lastRefreshSec >= REFRESH_INTERVAL_SEC
}
