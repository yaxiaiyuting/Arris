/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v3.3.0 · 桌面播放卡片（App Widget）：**一次渲染所需的全部数据**，以及它的进程内缓存。
 */

package com.takahashirinta.ncrust.ui.widget

import android.graphics.Bitmap

/** The cache owns a bounded thumbnail. It never pins the original service bitmap or lyric list. */
data class WidgetSnapshot(
    val hasContent: Boolean,
    val songId: Long,
    val title: String,
    val artist: String,
    val isPlaying: Boolean,
    val positionMs: Long,
    val durationMs: Long,
    val artwork: Bitmap?,
    val accent: Int,
    val showPause: Boolean = isPlaying,
    val trackTag: String? = null,
    val cue: WidgetCue? = null,
    // Used only in the app process to recognize the same cover after an idle release.
    val artworkTag: String? = null,
) {
    fun pushKey(size: WidgetSize, language: String = "", nightMode: Int = 0): WidgetPushKey {
        val progress = size == WidgetSize.LARGE && durationMs > 0L
        return WidgetPushKey(
            hasContent = hasContent, songId = songId, trackTag = trackTag,
            // Don't resend a cover on every READY/BUFFERING edge while the control stays Pause.
            isPlaying = showPause, showPause = showPause, size = size,
            title = title, artist = if (size == WidgetSize.SMALL) "" else artist,
            positionSec = if (progress) (positionMs / 1000L).toInt() else 0,
            durationMs = if (progress) durationMs else 0L,
            hasArtwork = artwork != null, artworkVersion = artwork?.generationId ?: 0, accent = accent,
            cue = if (size == WidgetSize.LARGE || cue?.next == null) cue else cue.copy(next = null),
            language = language, nightMode = nightMode,
        )
    }

    companion object {
        val DEFAULT_ACCENT: Int = 0xFF4A8767.toInt()

        fun empty() = WidgetSnapshot(false, -1L, "", "", false, 0L, 0L, null, DEFAULT_ACCENT)
    }
}

/** Provider callbacks and playback pushes are both on the main thread. */
internal object WidgetStateStore {
    var last: WidgetSnapshot? = null
    private val frames = HashMap<Int, WidgetFrame>()
    private val keys = HashMap<Int, WidgetPushKey>()
    private val lastFullSec = HashMap<Int, Long>()
    private val lightSlots = HashMap<Int, Int>()

    fun lightSlot(widgetId: Int) = lightSlots[widgetId] ?: 0

    fun frameFor(widgetId: Int): WidgetFrame? = frames[widgetId]
    fun keyFor(widgetId: Int): WidgetPushKey? = keys[widgetId]
    fun fullAt(widgetId: Int): Long? = lastFullSec[widgetId]

    fun resize(widgetId: Int, frame: WidgetFrame) {
        forget(widgetId)
        frames[widgetId] = frame
    }

    fun record(widgetId: Int, key: WidgetPushKey, full: Boolean, nowSec: Long, lightSlot: Int = 0) {
        lightSlots[widgetId] = lightSlot
        keys[widgetId] = key
        if (full) lastFullSec[widgetId] = nowSec
    }

    fun forget(widgetId: Int) {
        keys.remove(widgetId)
        frames.remove(widgetId)
        lastFullSec.remove(widgetId)
        lightSlots.remove(widgetId)
    }

    fun forgetAll() {
        frames.clear()
        keys.clear()
        lastFullSec.clear()
        lightSlots.clear()
        WidgetBackground.clear()
        last = null
        WidgetArtwork.clear()
    }
}

/**
 * 「桌面上有没有我们的卡片」的缓存（见 [WidgetPresencePolicy]）。
 *
 * `ids` 是 `AppWidgetManager.getAppWidgetIds` 的结果，只在
 * ① 距上次查询超过 [WidgetPresencePolicy.REFRESH_INTERVAL_SEC] 秒、
 * ② `onUpdate` / `onDeleted` / `onEnabled` / `onDisabled` 这些**系统明确告知桌面发生变化**的回调里
 * 刷新。这样 2Hz 的 ticker 在「桌面上没有卡片」时连一次 Binder 都不发。
 */
object WidgetPresence {

    @Volatile
    private var ids: IntArray = IntArray(0)

    @Volatile
    private var lastRefreshSec: Long = -1L

    /** @return 是否到了该重新查询的时刻。 */
    fun shouldRefresh(nowSec: Long): Boolean =
        WidgetPresencePolicy.shouldRefresh(nowSec, lastRefreshSec)

    fun cached(): IntArray = ids

    fun refresh(newIds: IntArray, nowSec: Long) {
        ids = newIds.copyOf()
        lastRefreshSec = nowSec
    }

    /** 系统回调明确说「桌面变了」时调用：把缓存作废，下一次推送立刻重新查询。 */
    fun invalidate() {
        lastRefreshSec = -1L
    }
}
