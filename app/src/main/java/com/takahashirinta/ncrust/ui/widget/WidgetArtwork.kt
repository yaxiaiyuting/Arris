/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * 桌面卡片与通知栏共用解码结果。按最大可见尺寸生成一张至多 192×192 的方形缩略图，
 * 全量更新发送，逐字与计时的局部更新只传文字和进度。原图仍由播放服务管理。
 */

package com.takahashirinta.ncrust.ui.widget

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.util.Log
import java.lang.ref.WeakReference

internal object WidgetArtwork {
    private var source = WeakReference<Bitmap>(null)
    private var generation = 0
    private var thumb: Bitmap? = null

    fun clear() {
        source.clear()
        thumb = null
    }

    /** At most one thumbnail per source generation, shared by all active instances. */
    fun preview(bitmap: Bitmap?, targetPx: Int, densityDpi: Int): Bitmap? {
        if (bitmap == null || bitmap.isRecycled) {
            clear()
            return null
        }
        val last = thumb
        if (source.get() === bitmap && generation == bitmap.generationId &&
            last != null && last.width == targetPx && last.density == densityDpi
        ) return last
        val scaled = squareScaled(bitmap, targetPx, densityDpi) ?: return null
        source = WeakReference(bitmap)
        generation = bitmap.generationId
        thumb = scaled
        return scaled
    }

    /** Draw directly into a small, owned bitmap, without a full-resolution square intermediate. */
    fun squareScaled(source: Bitmap?, targetPx: Int, densityDpi: Int): Bitmap? {
        if (source == null || source.isRecycled || targetPx <= 0) return null
        return runCatching {
            val side = minOf(source.width, source.height)
            val x = (source.width - side) / 2
            val y = (source.height - side) / 2
            Bitmap.createBitmap(targetPx, targetPx, Bitmap.Config.ARGB_8888).apply {
                density = densityDpi
                Canvas(this).drawBitmap(source, Rect(x, y, x + side, y + side),
                    Rect(0, 0, targetPx, targetPx), Paint(Paint.FILTER_BITMAP_FLAG))
            }
        }.onFailure { Log.w(NcrustWidgetProvider.TAG, "Unable to size cover", it) }.getOrNull()
    }
}
