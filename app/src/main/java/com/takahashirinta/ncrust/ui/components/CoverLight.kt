/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.components

import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.RadialGradient
import android.graphics.Shader
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.unit.dp
import androidx.core.graphics.ColorUtils
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors

/**
 * Static light on the edge of a record. Draw the same optics into the app's display list
 * and into a small widget background. No blur readbacks, frame clock or wallpaper access.
 */
internal class CoverLight(
    private val width: Float,
    private val height: Float,
    tint: Int,
    dark: Boolean,
    warm: Boolean = false,
) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.DITHER_FLAG)
    private val layers: List<Shader>
    init {
        val clamp = Shader.TileMode.CLAMP
        fun mix(a: Long, b: Int, t: Float) = ColorUtils.blendARGB(a.toInt(), b, t)
        fun alpha(color: Int, a: Int) = ColorUtils.setAlphaComponent(color, a)
        val accent = ColorUtils.setAlphaComponent(tint, 255)
        val glass = mix(if (warm) 0xFFFFBA85 else 0xFF68E4CC, accent, .29f)
        val rim = if (warm) 0xFFFFEBB9.toInt() else 0xFFC6FFF2.toInt()
        val sky = if (dark) mix(0xFF08141D, accent, .12f) else mix(0xFFFBFAF6, accent, .035f)
        val shadow = if (dark) mix(0xFF091520, accent, .04f) else mix(0xFFF2F5F3, accent, .09f)
        val x = width.coerceAtLeast(1f)
        val y = height.coerceAtLeast(1f)
        fun glow(cx: Float, cy: Float, rx: Float, ry: Float, color: Int, strength: Int): Shader =
            RadialGradient(x * cx, y * cy, x * rx, intArrayOf(alpha(color, strength),
                alpha(color, strength / 3), alpha(color, 0)), floatArrayOf(0f, .52f, 1f), clamp).apply {
                setLocalMatrix(Matrix().apply { setScale(1f, y * ry / (x * rx), x * cx, y * cy) })
            }
        val strength = if (dark) 1f else .62f
        fun light(c: Int, a: Int) = alpha(c, (a * strength).toInt())
        // A narrow caustic, then a broad penumbra. Keep the bright part out of the title.
        val arc = RadialGradient(x * 1.09f, y * 1.24f, x * .54f,
            intArrayOf(light(accent, 0), light(accent, 5), light(glass, 48),
                light(glass, 121), light(rim, 170), light(glass, 73), light(glass, 0)),
            floatArrayOf(0f, .48f, .664f, .707f, .716f, .728f, 1f), clamp).apply {
            setLocalMatrix(Matrix().apply { setScale(1f, y * 1.69f / (x * .54f), x * 1.09f, y * 1.24f) })
        }
        layers = listOf(
            LinearGradient(0f, 0f, x, y * .7f, sky, shadow, clamp),
            glow(.10f, -.22f, .68f, 1.35f, accent, if (dark) 102 else 42),
            glow(.99f, .31f, .57f, .98f, glass, if (dark) 155 else 100),
            arc,
            glow(.89f, .17f, .22f, .53f, if (warm) rim else 0xFFFFD298.toInt(), if (dark) 125 else 90),
            // Vignette behind lyrics and the controls. Avoid a uniform tinted slab.
            LinearGradient(0f, y * .1f, 0f, y, alpha(shadow, 0), alpha(shadow, if (dark) 216 else 135), clamp),
        )
    }

    fun draw(canvas: Canvas) {
        for (layer in layers) {
            paint.shader = layer
            canvas.drawRect(0f, 0f, width, height, paint)
        }
    }
}

@Composable
internal fun Modifier.coverLight(): Modifier {
    val colors = LocalMetroColors.current
    val accent = colors.primary
    if (colors.background.luminance() < .32f) return drawWithCache {
        // Keep the centre label outside the main text area, including on short cards.
        val tones = Brush.linearGradient(listOf(lerp(Color(0xff0d322d), accent, .10f),
            lerp(Color(0xff112333), accent, .055f)))
        val radius = minOf(size.width * .4f, size.height * 1.03f)
        val pivot = Offset(size.width - radius * .24f, size.height * .84f)
        val rim = lerp(Color(0xffa1ded6), accent, .35f)
        val groove = Stroke(.7.dp.toPx())
        onDrawBehind {
            drawRect(tones)
            drawCircle(Color.Black.copy(.1f), radius, pivot)
            repeat(10) { i ->
                drawCircle(rim.copy(if (i % 3 == 0) .18f else .065f),
                    radius * (.37f + .07f * i), pivot, style = groove)
            }
            drawCircle(rim.copy(.16f), radius * .3f, pivot)
            drawCircle(rim.copy(.26f), radius * .24f, pivot, style = groove)
            drawCircle(Color.Black.copy(.55f), radius * .036f, pivot)
        }
    }
    return drawWithCache {
        val light = CoverLight(size.width, size.height, accent.toArgb(), dark = true)
        onDrawBehind { drawIntoCanvas { light.draw(it.nativeCanvas) } }
    }
}

/** Diffuse, stationary light, continuous across the five pages. */
@Composable
internal fun Modifier.windowLight(): Modifier {
    val colors = LocalMetroColors.current
    val dark = colors.background.luminance() < .32f
    val tint = colors.primary.copy(alpha = if (dark) .075f else .115f)
    return drawWithCache {
        val r = minOf(size.width, size.height, 620.dp.toPx()).coerceAtLeast(1f)
        val skylight = Brush.radialGradient(listOf(tint, tint.copy(alpha = 0f)),
            center = Offset(size.width * .91f, -.04f * r), radius = r * .93f)
        val sun = Color(0xffffc27c)
        val gold = if (dark) null else Brush.radialGradient(listOf(sun.copy(alpha = .14f), sun.copy(alpha = 0f)),
            center = Offset(size.width * .60f, .03f * r), radius = r * .50f)
        onDrawBehind {
            drawRect(skylight)
            if (gold != null) drawRect(gold)
        }
    }
}
