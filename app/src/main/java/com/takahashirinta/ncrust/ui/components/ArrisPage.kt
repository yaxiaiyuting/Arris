/* Arris app visual system. Copyright (c) 2026 yaxiaiyuting, GPLv3. */
package com.takahashirinta.ncrust.ui.components

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.animation.core.Animatable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.pager.PagerState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import com.takahashirinta.ncrust.ui.HeightClass
import com.takahashirinta.ncrust.ui.LocalHeightClass
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.em
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.sp
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.ui.theme.AppShapes
import com.takahashirinta.ncrust.ui.theme.AppMotion
import com.takahashirinta.ncrust.ui.theme.LocalNcrustColors
import com.takahashirinta.ncrust.ui.theme.contrastRatio
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import io.github.takahashirinta.kanesumi.core.theme.*

/** Accent used as small foreground ink must remain readable on every surface role. */
@Composable
internal fun arrisAccentInk(): Color {
    val c = LocalNcrustColors.current
    return if (listOf(c.background, c.surface, c.surfaceContainerHighest).all {
        contrastRatio(c.primary.toArgb(), it.toArgb()) >= 4.5
    }) c.primary else c.onBackground
}

/** A thin, translucent matte surface. No backdrop blur, shadow or continuous redraw. */
@Composable
internal fun Modifier.arrisSurface(
    shape: Shape = AppShapes.large,
    emphasized: Boolean = false,
): Modifier {
    val c = LocalMetroColors.current
    val base = lerp(c.surface, c.primary, if (emphasized) .045f else .008f)
    val edge = c.onBackground.copy(alpha = if (emphasized) .08f else .042f)
    return clip(shape)
        .background(Brush.verticalGradient(listOf(base.copy(alpha = .78f), base.copy(alpha = .63f))))
        .border(.7.dp, Brush.verticalGradient(listOf(edge, edge.copy(alpha = .025f))), shape)
}

/** Keep content behind the navigation legible as depth, without exposing readable ghost text. */
@Composable
internal fun Modifier.arrisNavigationSurface(): Modifier {
    val c = LocalMetroColors.current
    return drawWithCache {
        val wash = Brush.verticalGradient(listOf(c.surface.copy(alpha = .96f), c.surface))
        onDrawBehind {
            drawRect(wash)
            drawLine(c.onBackground.copy(alpha = .06f), Offset.Zero, Offset(size.width, 0f), .7.dp.toPx())
        }
    }
}

/** Selection is a bounded alpha transition, read only in the drawing layer. */
@Composable
private fun ArrisSelection(selected: Boolean, modifier: Modifier = Modifier) {
    val alpha = remember { Animatable(if (selected) 1f else 0f) }
    LaunchedEffect(selected) { alpha.animateTo(if (selected) 1f else 0f, AppMotion.effects) }
    ArrisSelectionMark(modifier.graphicsLayer { this.alpha = alpha.value })
}

@Composable
private fun ArrisSelectionMark(modifier: Modifier) {
    Box(modifier, contentAlignment = Alignment.BottomCenter) {
        Box(Modifier.padding(bottom = 2.dp).size(26.dp, 3.dp).background(arrisAccentInk(), AppShapes.full))
    }
}

@Composable
internal fun ArrisSegmentedTabs(
    items: List<String>,
    selected: Int,
    onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier,
    /** 个别项不可用（例如"跟随系统"在系统取色不可用时）。null = 全部可用。 */
    enabled: List<Boolean>? = null,
    labelSize: TextUnit = 14.sp,
) {
    val c = LocalMetroColors.current
    Row(modifier.fillMaxWidth().selectableGroup().height(IntrinsicSize.Min).drawWithCache {
        onDrawBehind {
            drawLine(c.divider, Offset(0f, size.height - .5f), Offset(size.width, size.height - .5f), 1f)
        }
    }) {
        items.forEachIndexed { index, label ->
            val active = selected == index
            val usable = enabled?.getOrNull(index) ?: true
            Box(Modifier.weight(1f).fillMaxHeight().heightIn(min = 48.dp).clip(AppShapes.small)
                .singleShotClick(enabled = usable, role = Role.Tab, selected = active) { onSelect(index) },
                contentAlignment = Alignment.Center) {
                ArrisSelection(active, Modifier.matchParentSize())
                MetroText(label,
                    color = when {
                        !usable -> c.onSurfaceVariant.copy(alpha = .45f)
                        active -> arrisAccentInk()
                        else -> c.onSurfaceVariant
                    },
                    style = TextStyle(fontSize = labelSize, lineHeight = 20.sp,
                        textAlign = androidx.compose.ui.text.style.TextAlign.Center,
                        fontWeight = if (active) FontWeight.Bold else FontWeight.Medium),
                    modifier = Modifier.padding(horizontal = 3.dp, vertical = 12.dp),
                    maxLines = 2, overflow = TextOverflow.Ellipsis)
            }
        }
    }
}

@Composable
internal fun ArrisChip(
    text: String, selected: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier,
) {
    val c = LocalMetroColors.current
    // The drawn capsule is inset; the whole 48dp height remains accessible to touch.
    Box(modifier.heightIn(min = 48.dp).widthIn(min = 48.dp).clip(AppShapes.full)
        .singleShotClick(role = Role.Tab, selected = selected, onClick = onClick), contentAlignment = Alignment.Center) {
        Box(Modifier.matchParentSize().padding(vertical = 6.dp).clip(AppShapes.full)
            .background(if (selected) c.onBackground.copy(alpha = .065f) else Color.Transparent)
            .border(.7.dp, c.onBackground.copy(alpha = if (selected) .20f else .08f), AppShapes.full))
        Row(Modifier.padding(horizontal = 12.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
            MetroIcon(Icons.Default.Check, null, tint = c.onBackground, sizeDp = 14.dp,
                modifier = Modifier.graphicsLayer { alpha = if (selected) 1f else 0f })
            Spacer(Modifier.width(5.dp))
            MetroText(text, color = if (selected) c.onBackground else c.onSurfaceVariant,
            style = TextStyle(fontSize = 12.sp, lineHeight = 18.sp, fontWeight = FontWeight.Medium),
            maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
    }
}

@Composable
internal fun ArrisPageHeader(title: String, subtitle: String, onBack: () -> Unit) {
    val c = LocalMetroColors.current
    Column {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            MetroIconButtonSurface(Icons.AutoMirrored.Filled.ArrowBack, LocalStrings.current.back, onBack)
        }
        Spacer(Modifier.height(24.dp))
        MetroText(title, color = c.onBackground, style = LocalMetroTypography.current.pageHeading)
        Spacer(Modifier.height(8.dp))
        MetroText(subtitle, color = c.onSurfaceVariant,
            style = TextStyle(fontSize = 14.sp, lineHeight = 22.sp))
        Spacer(Modifier.height(8.dp))
    }
}

@Composable
internal fun MetroIconButtonSurface(icon: ImageVector, label: String, action: () -> Unit) {
    val c = LocalMetroColors.current
    Box(Modifier.size(48.dp).appPressScale(pressedScale = AppMotion.ICON_PRESS_SCALE).arrisSurface(AppShapes.full)
        .clickable(role = Role.Button, onClickLabel = label, onClick = action),
        contentAlignment = Alignment.Center) {
        MetroIcon(icon, contentDescription = label, tint = c.onBackground, sizeDp = 22.dp)
    }
}

@Composable
internal fun ArrisButton(text: String, modifier: Modifier = Modifier, primary: Boolean = true,
                         enabled: Boolean = true, onClick: () -> Unit) {
    val c = LocalMetroColors.current
    Box(modifier.appPressScale(enabled = enabled, pressedScale = AppMotion.BROWSE_PRESS_SCALE).clip(AppShapes.full)
        .background(if (primary) c.primary.copy(alpha = if (enabled) 1f else 0.45f) else c.surface)
        .border(.7.dp, if (primary) Color.Transparent else c.onBackground.copy(alpha = .10f), AppShapes.full)
        .clickable(enabled = enabled, role = Role.Button, onClick = onClick)
        .heightIn(min = 50.dp).padding(horizontal = 18.dp, vertical = 14.dp), contentAlignment = Alignment.Center) {
        MetroText(text, color = if (primary) c.onPrimary else c.onBackground,
            style = TextStyle(fontSize = 14.sp, lineHeight = 20.sp, fontWeight = FontWeight.SemiBold))
    }
}

@Composable
internal fun widestBoldLabel(labels: List<String>, size: TextUnit): Dp {
    val density = LocalDensity.current
    val measurer = rememberTextMeasurer()
    return remember(labels, size, density, measurer) {
        val style = TextStyle(fontSize = size, fontWeight = FontWeight.Bold)
        val widest = labels.maxOfOrNull { measurer.measure(it, style, maxLines = 1).size.width } ?: 0
        with(density) { widest.toDp() }
    }
}

/** Fit the selected weight once so changing tabs never moves or resizes the labels. */
@Composable
internal fun fittedTabSize(labels: List<String>, width: Dp, size: TextUnit, ceiling: Dp = Dp.Infinity): TextUnit {
    val density = LocalDensity.current
    if (density.fontScale <= 1f) return size
    val widest = widestBoldLabel(labels, size).coerceAtLeast(1.dp)
    return with(density) {
        // Preserve large type where space permits. Never go below the unscaled size.
        val fraction = (width / widest).coerceIn(0f, 1f)
        (size.toDp() * fraction).coerceIn(size.value.dp, ceiling).toSp()
    }
}

@Composable
internal fun ArrisBottomNav(
    items: List<Pair<ImageVector, String>>,
    pagerState: PagerState,
    onSelect: (Int) -> Unit,
) {
    if (items.isEmpty()) return
    val c = LocalMetroColors.current
    val selected = pagerState.currentPage
    val direction = if (LocalLayoutDirection.current == LayoutDirection.Rtl) -1f else 1f
    BoxWithConstraints(Modifier.fillMaxSize().padding(horizontal = 8.dp, vertical = 4.dp)) {
        // The icon occupies 28 dp of a 48 dp tab. Leave a gutter between adjacent labels.
        val labels = remember(items) { items.map { it.second } }
        val labelSize = fittedTabSize(labels, maxWidth / items.size - 8.dp, 11.sp, 15.dp)
        val lineHeight = if (LocalDensity.current.fontScale <= 1f) 16.sp else 1.25.em
        Box(
            Modifier.align(Alignment.TopStart)
                .width(maxWidth / items.size)
                .fillMaxHeight()
                .graphicsLayer {
                    // At the midpoint currentPage increments and the offset changes sign.
                    // Their sum stays continuous during dragging, settling and a cancelled swipe.
                    val position = pagerState.currentPage + pagerState.currentPageOffsetFraction
                    translationX = size.width * position.coerceIn(0f, items.lastIndex.toFloat()) * direction
                }
                .padding(top = 1.dp),
            contentAlignment = Alignment.TopCenter,
        ) {
            val accent = arrisAccentInk()
            Box(Modifier.fillMaxSize().drawWithCache {
                val center = Offset(size.width / 2f, 0f)
                val halo = Brush.radialGradient(
                    listOf(c.primary.copy(alpha = .19f), c.primary.copy(alpha = 0f)),
                    center, (size.width * .5f).coerceAtLeast(1f),
                )
                onDrawBehind {
                    drawRect(halo)
                    drawLine(accent, center - Offset(10.dp.toPx(), 0f), center + Offset(10.dp.toPx(), 0f),
                        2.dp.toPx(), androidx.compose.ui.graphics.StrokeCap.Round)
                }
            })
        }
        Row(Modifier.fillMaxSize().selectableGroup()) {
            items.forEachIndexed { index, (icon, label) ->
                val active = selected == index
                Box(
                    Modifier.weight(1f).fillMaxHeight().clip(AppShapes.small)
                        .singleShotClick(role = Role.Tab, selected = active) { onSelect(index) },
                    contentAlignment = Alignment.Center,
                ) {
                    Column(
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.Center,
                    ) {
                        val ink = if (active) arrisAccentInk() else c.onSurfaceVariant
                        Box(Modifier.height(28.dp), contentAlignment = Alignment.Center) {
                            MetroIcon(icon, null, tint = ink, sizeDp = if (active) 23.dp else 21.dp)
                        }
                        MetroText(label, color = ink,
                            style = TextStyle(fontSize = labelSize, lineHeight = lineHeight,
                                fontWeight = if (active) FontWeight.Bold else FontWeight.Medium),
                            maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                }
            }
        }
    }
}

@Composable
internal fun ArrisShortcut(
    title: String,
    detail: String,
    icon: ImageVector,
    modifier: Modifier,
    together: Boolean = false,
    compact: Boolean = false,
    waveform: Boolean = false,
    action: () -> Unit,
) {
    val c = LocalMetroColors.current
    val pine = arrisPine()
    val dark = !together || c.background.luminance() < .32f
    val ink = if (dark) Color.White else Color(0xff142721)
    val base = if (dark) pine else c.surface
    val panel = modifier.appPressScale(pressedScale = AppMotion.BROWSE_PRESS_SCALE)
        .clip(AppShapes.large).coverLight(warm = together, dark = dark).clickable(role = Role.Button, onClick = action)
    if (compact) {
        Row(panel.heightIn(min = 56.dp).padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            MetroIcon(icon, null, tint = ink, sizeDp = 21.dp)
            MetroText(title, color = ink, style = TextStyle(fontSize = 15.sp, lineHeight = 20.sp,
                fontWeight = FontWeight.Bold), maxLines = 2, overflow = TextOverflow.Ellipsis)
        }
        return
    }
    Column(panel.padding(16.dp)) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            MetroIcon(icon, null, tint = ink, sizeDp = 24.dp)
            if (waveform) SoundBars(Modifier.size(104.dp, 24.dp), ink.copy(alpha = .8f))
        }
        Spacer(Modifier.height(18.dp))
        MetroText(title, color = ink, style = TextStyle(fontSize = 18.sp, lineHeight = 24.sp,
            fontWeight = FontWeight.Bold), maxLines = 2, overflow = TextOverflow.Ellipsis)
        Spacer(Modifier.height(3.dp))
        MetroText(detail, color = lerp(base, ink, .79f),
            style = TextStyle(fontSize = 12.sp, lineHeight = 17.sp),
            maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

/** Deep ink for the printed panels, including when the user's accent is nearly white. */
@Composable
internal fun arrisPine(): Color = lerp(Color(0xff113c31), LocalMetroColors.current.primary, .19f)

/** All five tab roots already sit inside MainTabPager's system bar insets. */
@Composable
internal fun ArrisMasthead(title: String, modifier: Modifier = Modifier) {
    val c = LocalMetroColors.current
    val ink = arrisAccentInk()
    val tiny = LocalHeightClass.current == HeightClass.Tiny
    val showWordmark = LocalDensity.current.fontScale < 1.4f
    Row(
        modifier.fillMaxWidth().padding(horizontal = 16.dp)
            .padding(top = if (tiny) 6.dp else 18.dp, bottom = if (tiny) 2.dp else 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        MetroText(title, color = c.onBackground,
            style = LocalMetroTypography.current.pageHeading.copy(
                fontSize = if (tiny) 24.sp else 33.sp, lineHeight = if (tiny) 31.sp else 43.sp,
                fontWeight = FontWeight.SemiBold, letterSpacing = (-1.05).sp,
            ),
            modifier = Modifier.weight(1f).semantics { heading() },
            maxLines = 2, overflow = TextOverflow.Ellipsis)
        Spacer(Modifier.width(12.dp))
        Row(Modifier.clearAndSetSemantics {}, verticalAlignment = Alignment.CenterVertically) {
            val lengths = remember { floatArrayOf(.28f, .68f, 1f, .54f, .34f) }
            Canvas(Modifier.size(21.dp, 20.dp)) {
                lengths.forEachIndexed { i, height ->
                    val x = size.width * (.09f + i * .205f)
                    val dy = height * size.height * .41f
                    drawLine(ink, Offset(x, center.y - dy), Offset(x, center.y + dy),
                        size.width * .126f, StrokeCap.Round)
                }
            }
            if (showWordmark) {
                Spacer(Modifier.width(6.dp))
                MetroText(stringResource(R.string.app_name), color = ink,
                    style = TextStyle(fontSize = 17.sp, fontWeight = FontWeight.Bold, letterSpacing = (-.45).sp))
            }
        }
    }
}
