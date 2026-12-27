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
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.unit.dp
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors

/** Printed sound bars. No microphone or playback state is read to draw them. */
@Composable
internal fun SoundBars(modifier: Modifier, ink: Color) {
    Box(modifier.drawWithCache {
        val levels = intArrayOf(2, 3, 5, 3, 6, 9, 7, 4, 5, 2, 4, 8, 10, 6, 3, 5, 4, 2, 3, 6, 4, 2)
        val step = size.width / levels.size
        onDrawBehind {
            levels.forEachIndexed { i, level ->
                val x = (i + .5f) * step
                val half = size.height * level * .045f
                drawLine(ink, Offset(x, center.y - half), Offset(x, center.y + half),
                    step * .52f, cap = StrokeCap.Round)
            }
        }
    })
}

/** Static ribbon printed on a shortcut. No recorder or visualizer is attached. */
@Composable
internal fun SoundWaves(modifier: Modifier, ink: Color) {
    Box(modifier.drawWithCache {
        val w = size.width
        val h = size.height
        val waves = List(8) { line ->
            val t = line / 7f
            Path().apply {
                moveTo(0f, h * .5f)
                cubicTo(w * .2f, h * (.5f + t * .08f), w * .25f, h * (.05f + t), w * .42f, h * .5f)
                cubicTo(w * .56f, h * (1.33f - t * 1.2f), w * .62f, h * (-.35f + t * 1.1f), w * .77f, h * .5f)
                cubicTo(w * .84f, h * (.86f - t * .61f), w * .92f, h * .5f, w, h * .5f)
            }
        }
        val stroke = Stroke(.85.dp.toPx(), cap = StrokeCap.Round)
        onDrawBehind {
            waves.forEachIndexed { i, wave ->
                drawPath(wave, ink.copy(alpha = .95f - i * .095f), style = stroke)
            }
        }
    })
}

@Composable
internal fun PairedRecords(modifier: Modifier) {
    Box(modifier.drawWithCache {
        val radius = minOf(size.height * .45f, size.width * .30f)
        val center = Offset(size.width / 2f, size.height / 2f)
        val back = center + Offset(radius * .68f, -radius * .1f)
        val front = center + Offset(-radius * .68f, radius * .1f)
        onDrawBehind {
            drawVinyl(back, radius, Color(0xffcbb4ff))
            drawCircle(Color(0xffcbb4ff).copy(.6f), radius, back, style = Stroke(.7.dp.toPx()))
            drawVinyl(front, radius, Color(0xffffb584))
            drawCircle(Color(0xffffb584).copy(.7f), radius, front, style = Stroke(.7.dp.toPx()))
        }
    })
}

/** Original print for an empty collection. All paths are static, independent of playback ticks. */
@Composable
internal fun RecordSleeve(modifier: Modifier = Modifier) {
    val colors = LocalMetroColors.current
    val accent = colors.primary
    val night = colors.background.luminance() < .32f
    Box(modifier.aspectRatio(180f / 132f).drawWithCache {
        val dark = if (night) lerp(Color(0xff0d2530), accent, .045f) else lerp(Color(0xff183e32), accent, .12f)
        val paper = if (night) Color(0xffa3ebd9) else Color(0xfff6e9c4)
        val sky = if (night) Brush.verticalGradient(
            listOf(Color(0xff25345b), Color(0xff63689d), Color(0xfff4ae94)), 0f, 51f,
        ) else Brush.verticalGradient(listOf(Color(0xfff9d698), paper), 8f, 73f)
        val stars = listOf(Offset(12f, 18f), Offset(21f, 8f), Offset(30f, 23f), Offset(41f, 14f),
            Offset(51f, 29f), Offset(59f, 6f), Offset(81f, 10f), Offset(94f, 24f))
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
                drawVinyl(Offset(120f, 65f), 51f, if (night) paper else Color(0xffed9864))
                if (night) drawCircle(paper.copy(.33f), 51f, Offset(120f, 65f), style = Stroke(.9f))
                rotate(-7f, Offset(65f, 66f)) {
                    translate(13f, 14f) {
                        drawRect(Color.Black.copy(.10f), Offset(2f, 3f), Size(104f, 104f))
                        drawRect(sky, size = Size(104f, 104f))
                        if (night) {
                            val moon = Color(0xffffdeb6)
                            val at = Offset(69f, 26f)
                            drawCircle(moon.copy(.12f), 18f, at)
                            drawCircle(moon.copy(.22f), 14f, at)
                            drawCircle(moon, 11f, at)
                            stars.forEachIndexed { i, star ->
                                drawCircle(moon, if (i % 3 == 0) 1f else .55f, star)
                            }
                        } else drawCircle(Color(0xffec804f), 14.5f, Offset(69f, 29f))
                        drawPath(far, if (night) Color(0xff47658a) else Color(0xff9ab695))
                        drawPath(near, if (night) Color(0xff267070) else Color(0xff568570))
                        drawPath(shore, dark)
                        drawPath(water, paper)
                        trees.forEach { (x, h) ->
                            translate(x, 78f) { scale(h, h, Offset.Zero) { drawPath(tree, dark) } }
                        }
                        drawLine(paper.copy(.55f), Offset(4f, 0f), Offset(4f, 104f), .7f)
                        drawLine(dark.copy(.16f), Offset(5f, 0f), Offset(5f, 104f), .7f)
                        if (!night) repeat(3) { i ->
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
