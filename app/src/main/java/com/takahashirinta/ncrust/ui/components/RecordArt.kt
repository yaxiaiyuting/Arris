/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.components

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.lerp
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors

/** Original print for an empty collection. All paths are static, independent of playback ticks. */
@Composable
internal fun RecordSleeve(modifier: Modifier = Modifier) {
    val accent = LocalMetroColors.current.primary
    Box(modifier.aspectRatio(180f / 132f).drawWithCache {
        val dark = lerp(Color(0xff183e32), accent, .12f)
        val paper = Color(0xfff6e9c4)
        val sky = Brush.verticalGradient(listOf(Color(0xfff9d698), paper), 8f, 73f)
        val far = Path().apply {
            moveTo(0f, 50f)
            cubicTo(18f, 44f, 27f, 26f, 42f, 40f)
            cubicTo(62f, 60f, 80f, 28f, 104f, 34f)
            lineTo(104f, 104f); lineTo(0f, 104f); close()
        }
        val near = Path().apply {
            moveTo(0f, 57f)
            cubicTo(29f, 36f, 51f, 75f, 104f, 46f)
            lineTo(104f, 104f); lineTo(0f, 104f); close()
        }
        val shore = Path().apply {
            moveTo(0f, 65f)
            cubicTo(45f, 54f, 60f, 77f, 104f, 55f)
            lineTo(104f, 104f); lineTo(0f, 104f); close()
        }
        val water = Path().apply {
            moveTo(0f, 64f)
            cubicTo(48f, 59f, 91f, 72f, 48f, 76f)
            cubicTo(28f, 78f, 26f, 81f, 104f, 87f)
            lineTo(104f, 98f)
            cubicTo(8f, 85f, 8f, 78f, 41f, 74f)
            cubicTo(75f, 70f, 47f, 64f, 0f, 67f)
            close()
        }
        val tree = Path().apply {
            moveTo(0f, -1f); lineTo(.15f, -.51f); lineTo(.07f, -.54f)
            lineTo(.21f, -.22f); lineTo(.1f, -.26f); lineTo(.23f, 0f)
            lineTo(-.23f, 0f); lineTo(-.1f, -.26f); lineTo(-.21f, -.22f)
            lineTo(-.07f, -.54f); lineTo(-.15f, -.51f); close()
        }
        val trees = listOf(8f to 22f, 16f to 36f, 23f to 27f, 87f to 25f, 95f to 34f)
        val shadow = Brush.radialGradient(
            listOf(Color.Black.copy(alpha = .14f), Color.Transparent), Offset(86f, 122f), 82f,
        )
        val factor = size.width / 180f
        onDrawBehind {
            scale(factor, factor, Offset.Zero) {
                scale(1f, .085f, Offset(86f, 122f)) { drawCircle(shadow, 82f, Offset(86f, 122f)) }
                drawVinyl(Offset(120f, 65f), 51f, Color(0xffed9864))
                rotate(-7f, Offset(65f, 66f)) {
                    translate(13f, 14f) {
                        drawRect(Color.Black.copy(.10f), Offset(2f, 3f), Size(104f, 104f))
                        drawRect(sky, size = Size(104f, 104f))
                        drawCircle(Color(0xffec804f), 14.5f, Offset(69f, 29f))
                        drawPath(far, Color(0xff9ab695))
                        drawPath(near, Color(0xff568570))
                        drawPath(shore, dark)
                        drawPath(water, paper)
                        trees.forEach { (x, h) ->
                            translate(x, 78f) { scale(h, h, Offset.Zero) { drawPath(tree, dark) } }
                        }
                        drawLine(paper.copy(.55f), Offset(4f, 0f), Offset(4f, 104f), .7f)
                        drawLine(dark.copy(.16f), Offset(5f, 0f), Offset(5f, 104f), .7f)
                        repeat(3) { i ->
                            val x = 18f + i * 9f
                            val y = 19f - (i % 2) * 5f
                            drawLine(dark, Offset(x, y), Offset(x + 2.8f, y + 1.7f), .9f)
                            drawLine(dark, Offset(x + 2.8f, y + 1.7f), Offset(x + 5f, y), .9f)
                        }
                    }
                }
            }
        }
    })
}

internal fun DrawScope.drawVinyl(center: Offset, radius: Float, label: Color) {
    val ink = Color(0xff192622)
    val highlight = Color(0xff475650)
    drawCircle(Brush.sweepGradient(listOf(ink, highlight, ink, ink, highlight, ink, ink), center), radius, center)
    drawArrisGrooves(center, radius, Color.White)
    drawCircle(label, .35f * radius, center)
    drawCircle(ink.copy(.4f), .28f * radius, center, style = Stroke(radius * .012f))
    drawCircle(ink, .048f * radius, center)
}

/** The two entry points use a sound wave and a pair of overlapping records. */
internal fun Modifier.shortcutPrint(together: Boolean, accent: Color): Modifier = drawWithCache {
    val w = size.width
    val h = minOf(size.height, w * .8f)
    val waves = if (together) emptyList() else List(15) { i ->
        val t = i / 14f
        Path().apply {
            moveTo(w * .18f, h * (.26f + .07f * t))
            cubicTo(w * .52f, h * (.38f - t * .35f), w * .47f, h * (.54f + t * .17f), w * .69f, h * (.25f + t * .11f))
            cubicTo(w * .84f, h * (-.05f + t * .24f), w * .91f, h * (.03f + t * .5f), w * 1.10f, h * (.25f + t * .12f))
        }
    }
    val waveInk = Brush.horizontalGradient(
        listOf(Color.Transparent, Color(0xffb7e6b9), Color(0xffedda91)), w * .18f, w,
    )
    val stroke = Stroke(width = .86f * density, cap = StrokeCap.Round)
    onDrawBehind {
        if (together) {
            val r = h * .245f
            drawVinyl(Offset(w - r * 1.66f, r * .55f), r, Color(0xffebaf73))
            val center = Offset(w - r * .49f, r * 1.16f)
            drawCircle(accent, r, center)
            drawArrisGrooves(center, r, Color.White)
            drawCircle(Color(0xfff6e6b4), r * .36f, center)
            drawCircle(accent, r * .055f, center)
        } else {
            waves.forEach { drawPath(it, waveInk, alpha = .73f, style = stroke) }
        }
    }
}
