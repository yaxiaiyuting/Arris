/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.widget

import android.graphics.Bitmap
import android.graphics.Canvas
import android.util.LruCache
import com.takahashirinta.ncrust.ui.components.CoverLight
import kotlin.math.roundToInt

/** At most four small backgrounds. Full renders only, never included in word or timer actions. */
internal object WidgetBackground {
    private data class Key(val accent: Int, val height: Int, val dark: Boolean, val square: Boolean)
    private val cache = LruCache<Key, Bitmap>(4)

    fun image(frame: WidgetFrame, accent: Int, dark: Boolean): Bitmap {
        val width = if (frame.square) 192 else 320
        val height = (width * frame.height.toFloat() / frame.width.coerceAtLeast(1)).roundToInt().coerceIn(48, 192)
        val key = Key(accent, height, dark, frame.square)
        return cache[key] ?: Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).also {
            CoverLight(width.toFloat(), height.toFloat(), accent, dark).draw(Canvas(it))
            cache.put(key, it)
        }
    }

    fun clear() = cache.evictAll()
}
