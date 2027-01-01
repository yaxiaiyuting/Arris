package com.takahashirinta.ncrust.ui.player

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.runtime.State
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.drag
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.takahashirinta.ncrust.formatDuration
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.StateFlow
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * 进度条，含三种状态：
 *  - 普通：强调色填充 + 手指离开时宽2dp
 *  - 拖动：手指按下即响应，进度跟随手指；轨道加厚至4dp，显示圆形滑块指示器
 *  - 缓冲：强调色短段在轨道上从左至右周期滑动，段长随时间脉动，直到 isBuffering=false
 *
 * 播放帧由 Canvas 读取。无障碍范围按整百分比更新，避免跟随每帧进度重组。
 */
@Composable
fun SlimProgressBar(
    progressFlow: StateFlow<Float>,
    durationFlow: StateFlow<Long>,
    isBufferingFlow: StateFlow<Boolean>,
    onSeek: (Float) -> Unit,
    modifier: Modifier = Modifier,
    horizontalPadding: Dp = 24.dp
) {
    // isBufferingFlow 由内部叶子 collect：SlimProgressBar 常驻在 FullPlayerControls，
    // isBuffering 每次抖动都会走到这里，避免让父层因布尔值变化而重组
    val isBuffering by isBufferingFlow.collectAsStateWithLifecycle()
    // collectAsState 创建 State 引用，只有 .value 被读的作用域才订阅
    val progressState = progressFlow.collectAsStateWithLifecycle()
    val durationState = durationFlow.collectAsStateWithLifecycle()
    val haptic = LocalHapticFeedback.current
    val textMeasurer = rememberTextMeasurer()
    var barWidth by remember { mutableFloatStateOf(1f) }
    var isDragging by remember { mutableStateOf(false) }
    var dragProgress by remember { mutableFloatStateOf(0f) }

    // seekTargetProgress >= 0 → 用户刚拖拽完，等待 ExoPlayer 缓冲确认
    var seekTargetProgress by remember(durationFlow) { mutableFloatStateOf(-1f) }
    val isSeeking = seekTargetProgress >= 0f && durationState.value > 0L
    val latestSeek by rememberUpdatedState(onSeek)
    val positionLabel = LocalStrings.current.playerUi.playbackPosition
    val spokenProgress by remember(progressState) {
        derivedStateOf {
            val value = progressState.value
            if (value.isFinite()) (value.coerceIn(0f, 1f) * 100).roundToInt() / 100f else 0f
        }
    }

    fun commitSeek(fraction: Float): Boolean {
        if (durationState.value <= 0L || !fraction.isFinite()) return false
        val target = fraction.coerceIn(0f, 1f)
        seekTargetProgress = target
        latestSeek(target)
        return true
    }

    // 位置流追平 seek 目标后清除悬挂态。
    // 旧实现靠 isBuffering 翻转来清：暂停态下 ExoPlayer 不会发任何 buffering 回调，
    // 只能等下面那条 5 秒超时，于是表现为"拖完进度条先跳回旧位置、按播放才跳过去"。
    // 现在只要位置流到达目标（PlayerViewModel.seekTo 里已做乐观更新）就立刻退出悬挂态。
    LaunchedEffect(progressState, durationFlow) {
        snapshotFlow { progressState.value }.collect { p ->
            if (seekTargetProgress >= 0f && abs(p - seekTargetProgress) < 0.005f) {
                seekTargetProgress = -1f
            }
        }
    }
    // 安全超时：若 ExoPlayer 未触发 BUFFERING（已缓存该位置），5秒后自动退出
    LaunchedEffect(seekTargetProgress) {
        if (isSeeking) {
            delay(5_000L)
            seekTargetProgress = -1f
        }
    }

    // 只有真正的缓冲才显示脉动动画。
    // 旧实现把"刚 seek 完"也算作缓冲（isSeeking），于是**点一下进度条就会看到一段
    // 从左滑到右的脉冲**，用户视角是"不必要的动画"。seek 的即时反馈由
    // seekTargetProgress 保住的填充位置给出，脉冲留给真实的 buffering。
    val showBuffering = isBuffering && !isDragging

    // 缓冲动画懒启动：只有当 showBuffering 为 true 时才创建 rememberInfiniteTransition。
    // 旧实现无论是否缓冲都常驻两条无限循环，Compose 每帧都会 invalidate 本 composable，
    // 让 Canvas 每帧重跑一次 draw block（即便分支不进入）。低端机上纯浪费。
    val bufferingPhases: BufferingPhases? = if (showBuffering) rememberBufferingPhases() else null

    val colors = LocalMetroColors.current
    val accent = colors.primary
    val trackColor = lerp(colors.divider, colors.onBackground, 0.24f)
    val thumbColor = colors.onBackground
    val bubbleTextColor = colors.onSurfaceVariant

    Box(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = horizontalPadding)
            .height(40.dp)                        // 触摸区域保持 40dp
            .onSizeChanged { barWidth = it.width.toFloat().coerceAtLeast(1f) }
            .semantics {
                contentDescription = positionLabel
                if (durationState.value > 0L) {
                    val position = if (seekTargetProgress >= 0f) seekTargetProgress else spokenProgress
                    progressBarRangeInfo = ProgressBarRangeInfo(position, 0f..1f)
                    setProgress { commitSeek(it) }
                } else {
                    progressBarRangeInfo = ProgressBarRangeInfo.Indeterminate
                }
            }
            .pointerInput(durationFlow) {
                awaitEachGesture {
                    // 手指落下即刻响应，无 touchSlop 延迟
                    val down = awaitFirstDown(requireUnconsumed = false)
                    if (durationState.value <= 0L) return@awaitEachGesture
                    down.consume()
                    isDragging = true
                    dragProgress = (down.position.x / barWidth).coerceIn(0f, 1f)

                    // 系统取消或手势被接管时只撤掉预览，不把最后的触点当作落点。
                    val released = try {
                        drag(down.id) { change ->
                            change.consume()
                            dragProgress = (change.position.x / barWidth).coerceIn(0f, 1f)
                        }
                    } finally {
                        isDragging = false
                    }
                    if (released && commitSeek(dragProgress)) {
                        haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                    }
                }
            },
        contentAlignment = Alignment.Center
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            // displayProgress 移入 draw scope：非拖动/seek 时读 progressState.value，只 invalidate draw
            val displayProgress = when {
                isDragging -> dragProgress
                isSeeking  -> seekTargetProgress
                else       -> progressState.value.takeIf(Float::isFinite)?.coerceIn(0f, 1f) ?: 0f
            }
            val trackH = if (isDragging) 4.dp.toPx() else 2.dp.toPx()
            val topY = (size.height - trackH) / 2f
            val radius = CornerRadius(trackH / 2f)

            drawRoundRect(
                color = trackColor,
                topLeft = Offset(0f, topY),
                size = Size(size.width, trackH),
                cornerRadius = radius,
            )

            if (showBuffering && bufferingPhases != null) {
                // 脉动段：halfLen 在 0.10~0.16 之间震荡，center 从 -0.20 线性移动到 1.20
                val halfLen = 0.10f + 0.06f * abs(sin(bufferingPhases.pulse.value * PI).toFloat())
                val center = bufferingPhases.slide.value * 1.40f - 0.20f
                val segStart = (center - halfLen).coerceAtLeast(0f)
                val segEnd   = (center + halfLen).coerceAtMost(1f)
                if (segEnd > segStart) {
                    drawRoundRect(
                        color = accent,
                        topLeft = Offset(segStart * size.width, topY),
                        size = Size((segEnd - segStart) * size.width, trackH),
                        cornerRadius = radius,
                    )
                }
            } else {
                // 普通播放进度填充
                if (displayProgress > 0f) {
                    drawRoundRect(
                        color = accent,
                        topLeft = Offset(0f, topY),
                        size = Size(displayProgress * size.width, trackH),
                        cornerRadius = radius,
                    )
                }
            }

            if (isDragging) {
                val thumbRadius = minOf(4.dp.toPx(), size.width / 2f)
                val thumbX = (displayProgress * size.width)
                    .coerceIn(thumbRadius, size.width - thumbRadius)
                val thumbY = size.height / 2f
                val center = Offset(thumbX, thumbY)
                drawCircle(accent.copy(alpha = 0.22f), thumbRadius + 3.dp.toPx(), center)
                drawCircle(thumbColor, thumbRadius, center)

                // 拖动时在滑块上方显示当前时间气泡(直觉反馈,Apple Music 同款)。
                // 纯 Canvas 绘制,拖动期间只 invalidate,不重组。
                val durMs = durationState.value
                if (durMs > 0) {
                    val layout = textMeasurer.measure(
                        AnnotatedString(formatDuration((dragProgress * durMs).toLong())),
                        style = TextStyle(fontSize = 11.sp, color = bubbleTextColor)
                    )
                    val textX = (thumbX - layout.size.width / 2f)
                        .coerceIn(0f, (size.width - layout.size.width).coerceAtLeast(0f))
                    val textY = thumbY - thumbRadius - layout.size.height - 5.dp.toPx()
                    if (textY > 0f) {
                        drawText(layout, topLeft = Offset(textX, textY))
                    }
                }
            }
        }
    }
}

private data class BufferingPhases(
    val slide: State<Float>,
    val pulse: State<Float>,
)

@Composable
private fun rememberBufferingPhases(): BufferingPhases {
    val transition = rememberInfiniteTransition(label = "bufAnim")
    val slide = transition.animateFloat(
        initialValue = 0f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(tween(1400, easing = LinearEasing)),
        label = "bufSlide"
    )
    val pulse = transition.animateFloat(
        initialValue = 0f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(tween(700, easing = LinearEasing)),
        label = "bufPulse"
    )
    return BufferingPhases(slide, pulse)
}
