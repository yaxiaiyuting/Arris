/*
 * Arris · 本地歌单与音乐库共用的封面。
 * Copyright (c) 2026 yaxiaiyuting，按仓库 GPLv3 许可分发。
 */
package com.takahashirinta.ncrust.ui.components

import androidx.compose.foundation.background
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.dp
import coil.compose.AsyncImage
import com.takahashirinta.ncrust.network.CoverUrls
import com.takahashirinta.ncrust.ui.theme.AppShapes
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors

/** The adjacent title already names the playlist. A missing or failed cover keeps its own sleeve. */
@Composable
internal fun PlaylistArt(
    title: String,
    url: String?,
    modifier: Modifier = Modifier,
    shape: Shape = AppShapes.large,
) {
    val colors = LocalMetroColors.current
    val night = colors.background.luminance() < .32f
    val record = remember(title, night, colors.primary) {
        val label = when (title.hashCode().and(3)) {
            0 -> Color(0xffffb887)
            1 -> Color(0xffc4b0ef)
            2 -> Color(0xff9fcfe6)
            else -> Color(0xff8edabe)
        }
        val paper = if (night) Color(0xff172c2b) else Color(0xfff4f0df)
        val sky = lerp(paper, label, if (night) .42f else .62f)
        val shade = lerp(paper, colors.primary, .12f)
        object : Painter() {
            override val intrinsicSize = Size.Unspecified
            override fun DrawScope.onDraw() {
                drawRect(Brush.linearGradient(listOf(sky, shade)))
                val edge = size.minDimension
                drawCircle(label.copy(alpha = .19f), .62f * edge, Offset(.05f * edge, .97f * edge))
                drawCircle(paper.copy(alpha = .25f), .59f * edge, Offset(.96f * edge, .02f * edge))
                drawVinyl(center, edge * .36f, label)
            }
        }
    }
    AsyncImage(
        model = url?.takeIf { it.isNotBlank() }?.let { CoverUrls.small(it) },
        contentDescription = null,
        modifier = modifier.appCoverFrame(shape, .7.dp)
            .background(lerp(colors.surface, colors.primary, .11f)),
        contentScale = ContentScale.Crop,
        placeholder = record,
        fallback = record,
        error = record,
    )
}
