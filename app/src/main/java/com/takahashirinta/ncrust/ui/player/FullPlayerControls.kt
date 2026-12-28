/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * 修改说明（Bug1「音质切换」/ A3「降级语义」）：
 *   - 新增 qualityStatusFlow：音质标签按**实际文件参数**（br/type）追加角标 ——
 *     「已降级」/「无权限」/「该曲无此档位」，不再把"其实在播 Hi-Res"误报成降级。
 */

package com.takahashirinta.ncrust.ui.player

import androidx.compose.ui.draw.clip
import com.takahashirinta.ncrust.ui.theme.AppShapes

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.*
import android.widget.Toast
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.takahashirinta.ncrust.formatDuration
import com.takahashirinta.ncrust.player.QualityAssessment
import com.takahashirinta.ncrust.player.QualityStatus
import com.takahashirinta.ncrust.player.SongUrlFetcher
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.viewmodel.PlayerViewModel
import io.github.takahashirinta.kanesumi.controls.MetroSelectorFlyout
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import androidx.lifecycle.compose.collectAsStateWithLifecycle

@Composable
private fun BoxScope.TransportDisc(
    interaction: MutableInteractionSource,
    isPlaying: Boolean,
    iconSize: Dp,
) {
    val colors = LocalMetroColors.current
    val strings = LocalStrings.current
    val dark = colors.background.luminance() < .5f
    val ink = if (dark) colors.onPrimary else colors.background
    val fill = if (dark) colors.primary else lerp(colors.onBackground, colors.primary, 0.18f)
    val pressed by interaction.collectIsPressedAsState()
    val scale = remember { Animatable(1f) }
    LaunchedEffect(pressed) {
        if (pressed || scale.value != 1f) {
            scale.animateTo(
                if (pressed) 0.97f else 1f,
                tween(if (pressed) 100 else 210, easing = FastOutSlowInEasing),
            )
        }
    }
    Box(
        modifier = Modifier.matchParentSize()
            .padding((iconSize * 0.12f).coerceIn(2.dp, 5.dp))
            .graphicsLayer {
                scaleX = scale.value
                scaleY = scale.value
            }
            .clip(AppShapes.full)
            .drawBehind {
                val pressure = ((1f - scale.value) / 0.03f).coerceIn(0f, 1f)
                drawRect(lerp(fill, ink, pressure * 0.08f))
            },
        contentAlignment = Alignment.Center,
    ) {
        MetroIcon(
            imageVector = if (isPlaying) PlayerGlyphs.Pause else PlayerGlyphs.Play,
            contentDescription = if (isPlaying) strings.pauseButton else strings.playButton,
            tint = ink,
            sizeDp = iconSize,
        )
    }
}

@Composable
internal fun CompactTransportControls(
    isPlaying: Boolean,
    previousEnabled: Boolean,
    transport: PlayerCardCallbacks,
    modifier: Modifier = Modifier,
) {
    TransportButtons(
        isPlaying, previousEnabled, transport.onPlayPrevious, transport.onPlayPause, transport.onPlayNext,
        modifier = modifier, gap = 14.dp, playSize = 48.dp, playIcon = 24.dp,
    )
}

@Composable
private fun CompactSkipButton(icon: ImageVector, label: String, enabled: Boolean, onClick: () -> Unit) {
    val colors = LocalMetroColors.current
    Box(
        Modifier.size(PlayerLayout.CONTROLS_SIDE_BUTTON_DP.dp).clip(AppShapes.full)
            .clickable(enabled = enabled, role = Role.Button, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        MetroIcon(
            icon, contentDescription = label, sizeDp = 23.dp,
            tint = if (enabled) colors.onBackground else colors.onSurfaceVariant.copy(alpha = 0.5f),
        )
    }
}

@Composable
private fun TransportButtons(
    playing: Boolean,
    previousEnabled: Boolean,
    previous: () -> Unit,
    playPause: () -> Unit,
    next: () -> Unit,
    modifier: Modifier = Modifier,
    gap: Dp = 0.dp,
    playSize: Dp = PlayerLayout.CONTROLS_PLAY_DP.dp,
    playIcon: Dp = 29.dp,
) {
    val strings = LocalStrings.current
    val haptic = LocalHapticFeedback.current
    val interaction = remember { MutableInteractionSource() }
    fun tick() = haptic.performHapticFeedback(HapticFeedbackType.LongPress)
    Row(
        modifier,
        horizontalArrangement = Arrangement.spacedBy(gap, Alignment.CenterHorizontally),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        CompactSkipButton(PlayerGlyphs.Previous, strings.prevButton, previousEnabled) {
            tick()
            previous()
        }
        Box(
            Modifier.size(playSize)
                .clickable(interactionSource = interaction, indication = null, role = Role.Button) {
                    tick()
                    playPause()
                },
            contentAlignment = Alignment.Center,
        ) {
            TransportDisc(interaction, playing, playIcon)
        }
        CompactSkipButton(PlayerGlyphs.Next, strings.nextButton, enabled = true) {
            tick()
            next()
        }
    }
}

@Composable
private fun BoxScope.PanelSelection(active: Boolean) {
    if (active) {
        Box(
            Modifier
                .align(Alignment.BottomCenter)
                .padding(bottom = 4.dp)
                .size(4.dp)
                .background(LocalMetroColors.current.primary, AppShapes.full),
        )
    }
}

@Composable
fun FullPlayerControls(
    isPlaying: Boolean,
    showLyrics: Boolean,
    showQueue: Boolean,
    progressFlow: StateFlow<Float>,
    positionFlow: StateFlow<Long>,
    durationFlow: StateFlow<Long>,
    qualityIndexFlow: StateFlow<Int>,
    qualityStatusFlow: StateFlow<QualityStatus>,
    /**
     * 实际在播文件的码率（bit/s，0 = 拿不到）。
     *
     * 与 [qualityIndexFlow] / [qualityStatusFlow] 一样只传 StateFlow 引用、由**叶子**各自
     * collect，不在这一层读值 —— 否则每次换歌都会让整条控制栏重组，破坏零重组纪律。
     */
    qualityBitrateFlow: StateFlow<Long>,
    qualityOptions: List<String>,
    // 当前歌是否为试听片段（45 秒）。徽标位置改显示「试听」，不显示会误导的档位名。
    trialFlow: StateFlow<Boolean>,
    onPlayPause: () -> Unit,
    onPlayPrevious: () -> Unit = {},
    onPlayNext: () -> Unit = {},
    onToggleLyrics: () -> Unit,
    onToggleQueue: () -> Unit,
    onAddToLibrary: (() -> Unit)? = {},
    // 当前歌是否已在收藏库: true 显示对号, 按下走"移出库"分支
    isInLibrary: Boolean = false,
    isBufferingFlow: StateFlow<Boolean>,
    onSeek: (Float) -> Unit = {},
    lyricsUnavailable: Boolean = false,
    previousEnabled: Boolean = true,
    // 宽屏左栏用紧凑尺寸：缩小按钮/间距，把纵向空间让给封面区。
    compact: Boolean = false,
    // 矮屏（HeightClass.Tiny）：时间与进度压成一行，面板切换交给顶栏。
    tiny: Boolean = false,
    // 宽屏横向布局：进度行 + 操作行扁平铺开，替代手机的竖向大按钮堆叠。
    landscape: Boolean = false,
    sharedLyricProgress: Boolean = false,
    // P1：大屏模式把音质控件搬到左栏（就地选择器）后，控制条右端不再重复画一个
    // 「点一下跳设置页」的音质角标 —— 同一屏里两个音质入口会互相打架。
    showQuality: Boolean = true,
    // P1：大屏幕模式（横屏桌面播放器布局）。true 时按钮图标换成"退出大屏"。
    bigScreen: Boolean = false,
    /**
     * P1：大屏幕模式入口/出口（同一个按钮、同一个槽位）。
     *
     * 为什么放在这条操作行里而不是屏幕右上角：
     *  - 这一行在展开态子树里（折叠态整棵不挂载，符合 B-1 的命中区契约），
     *    并且整块控制条共用 progress>0.7 的淡入，入口天然"只在展开且有歌时出现"；
     *  - 右上角在横屏大屏下是歌词面板的 A-/A+ 字号按钮，放那里会互相抢命中区。
     */
    onToggleBigScreen: () -> Unit = {},
    /**
     * v2.5.5 · E：**平板**上要不要在横向控件条里补一个大屏幕模式入口（⤢）。
     *
     * 默认 `false` ⇒ 手机横屏与既有调用点一行都不用改；判据在
     * [PlayerLayout.bigScreenEntrySlot]（纯函数 + A/B 矩阵，有单测）。
     *
     * 为什么挂在**左组末尾**（歌词 / 队列之后）而不是 `trailing` 槽位：
     * `trailing` 在 `showQuality = true` 时被音质选择器占着，而横向控件条上
     * `showQuality` 恒为真（大屏模式才把它搬走）；挂在 `trailing` 会与音质入口抢同一个位置。
     */
    showBigScreenEntry: Boolean = false,
    /**
     * v1.8.0 · T4：应用内「自动旋转」开关的当前值。
     *
     * 图标语义只有两种状态（跟随传感器 / 锁定方向），所以这里传布尔而不是三态 ——
     * 事实源是 RotationSetting，播放器图标与设置页开关读写同一份值。
     */
    autoRotate: Boolean = false,
    /** v1.8.0 · T4：切换「自动旋转」。 */
    onToggleAutoRotate: () -> Unit = {},
    /**
     * v1.8.0 · T2：音质选择器打开那一刻**现读**的偏好档位下标。
     *
     * 必须现读、不能读 preferredQualityIndex 这个 StateFlow：冷启动后那个流还是默认值，
     * 已实测过"高亮错档"（见 PlayerCard 里 qualityPicker 的注释）。
     */
    preferredQualityIndexProvider: () -> Int = { 0 },
    qualityPickerStatuses: () -> List<QualityStatus> = { emptyList() },
    /** v1.8.0 · T2：选中档位（→ PlayerViewModel.setQualityPreference）。 */
    onQualitySelect: (Int) -> Unit = {},
    /**
     * 横向控制条右端的替代槽位（仅 [showQuality] = false 时使用）。
     *
     * 大屏模式用它放「退出大屏」：**不能**放进左端那组按钮 —— 横向控制条是
     * 「左组贴左 + 传输组居中 + 右组贴右」的三段式，左组加到 4 个按钮后（4×40dp）
     * 在窄的右栏里会顶到居中的传输组，实测 PCL110 横屏下与「上一首」重叠。
     * 右端正好是音质角标让出来的空位。
     */
    trailing: (@Composable () -> Unit)? = null
) {
    val strings = LocalStrings.current
    // v1.8.0 · T2：音质选择器弹层的高度上限。横屏可用高只有 ~360dp，8 档 × 44dp = 352dp
    // 会顶出屏幕（PCL110 实测第 8 档被裁）；竖屏按 60% 屏高留白，不把播放器上下文全遮住。
    // 与 PlayerCard 大屏那份同一口径（那里另有更精确的窗口高取值）。
    val qualityPickerMaxHeightDp =
        minOf(400.dp, LocalConfiguration.current.screenHeightDp.dp * 0.6f)
    // 触觉反馈:播放/暂停/切歌/开关面板给一个轻振,补足无 ripple 时代的确认感
    val haptic = LocalHapticFeedback.current
    fun tick() = haptic.performHapticFeedback(HapticFeedbackType.LongPress)

    val hPad = if (compact) 12.dp else 16.dp
    val bottomPad = if (compact) 4.dp else 10.dp
    val outerInset = if (tiny || LocalConfiguration.current.screenWidthDp < 320) 0.dp else 12.dp
    val gapTight = if (compact) 4.dp else 8.dp
    val gapLoose = if (compact) 8.dp else 16.dp
    val ctrlRowPad = if (compact) 2.dp else 16.dp
    val sideBtn = if (compact) 44.dp else 60.dp
    val sideIcon = if (compact) 24.dp else 29.dp
    val playBtn = if (compact) 58.dp else 84.dp
    val playIcon = if (compact) 28.dp else 36.dp
    val sideGap = if (compact) 16.dp else 28.dp
    val toggleBtn = if (compact) 44.dp else 56.dp
    val toggleIcon = if (compact) 23.dp else 26.dp

    if (landscape) {
        Column(Modifier.fillMaxWidth().padding(top = 2.dp, bottom = 8.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                PositionText(positionFlow, Modifier)
                Spacer(Modifier.width(8.dp))
                SlimProgressBar(
                    progressFlow = progressFlow,
                    durationFlow = durationFlow,
                    isBufferingFlow = isBufferingFlow,
                    onSeek = onSeek,
                    modifier = Modifier.weight(1f),
                    horizontalPadding = 0.dp,
                )
                Spacer(Modifier.width(8.dp))
                DurationText(durationFlow, Modifier)
            }
            Spacer(Modifier.height(6.dp))
            BoxWithConstraints(Modifier.fillMaxWidth()) {
                val side = PlayerLayout.CONTROLS_SIDE_BUTTON_DP.dp
                val count = PlayerLayout.sideButtonCount(showBigScreenEntry, onAddToLibrary != null)
                val free = PlayerLayout.remainingControlsWidthDp(maxWidth.value, count)
                val showChip = showQuality && PlayerLayout.qualityChipFits(maxWidth.value, count)
                val rowModifier = Modifier.fillMaxWidth()
                    .padding(horizontal = (PlayerLayout.CONTROLS_HORIZONTAL_PADDING_DP / 2).dp)
                val toggles: @Composable () -> Unit = {
                    PlayerPanelToggles(
                        showLyrics, showQueue, isInLibrary, lyricsUnavailable,
                        onToggleLyrics, onToggleQueue, onAddToLibrary, side, 24.dp,
                    ) {
                        if (showBigScreenEntry) {
                            Box(
                                Modifier.size(side).clickable(role = Role.Button) {
                                    tick()
                                    onToggleBigScreen()
                                },
                                contentAlignment = Alignment.Center,
                            ) {
                                MetroIcon(
                                    PlayerGlyphs.Expand, contentDescription = strings.bigScreenEnter,
                                    tint = LocalMetroColors.current.onBackground, sizeDp = 24.dp,
                                )
                            }
                        }
                    }
                }
                val transport: @Composable () -> Unit = {
                    TransportButtons(isPlaying, previousEnabled, onPlayPrevious, onPlayPause, onPlayNext)
                }
                if (free < (if (trailing != null) side.value else 0f)) {
                    Column(rowModifier, horizontalAlignment = Alignment.CenterHorizontally) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            toggles()
                            trailing?.invoke()
                        }
                        transport()
                    }
                } else {
                    Row(rowModifier, verticalAlignment = Alignment.CenterVertically) {
                        toggles()
                        Box(Modifier.weight(1f), contentAlignment = Alignment.Center) { transport() }
                        if (showChip) {
                            PlayerQualityChip(
                                qualityIndexFlow = qualityIndexFlow,
                                qualityStatusFlow = qualityStatusFlow,
                                qualityBitrateFlow = qualityBitrateFlow,
                                options = qualityOptions,
                                trialFlow = trialFlow,
                                preferredIndexProvider = preferredQualityIndexProvider,
                                pickerStatuses = qualityPickerStatuses,
                                onSelect = onQualitySelect,
                                maxHeightDp = qualityPickerMaxHeightDp,
                                horizontalAlignment = Alignment.End,
                                // Leave room for each button's dp-to-pixel rounding.
                                modifier = Modifier.widthIn(max = (free - 2f).dp),
                            )
                        } else trailing?.invoke()
                    }
                }
            }
        }
        return
    }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(start = outerInset, end = outerInset, bottom = bottomPad)
            .padding(top = if (tiny) 3.dp else 8.dp, bottom = if (tiny) 3.dp else 6.dp)
    ) {
        if (sharedLyricProgress) {
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                PlayerQualityChip(
                    qualityIndexFlow = qualityIndexFlow,
                    qualityStatusFlow = qualityStatusFlow,
                    qualityBitrateFlow = qualityBitrateFlow,
                    options = qualityOptions,
                    trialFlow = trialFlow,
                    preferredIndexProvider = preferredQualityIndexProvider,
                    pickerStatuses = qualityPickerStatuses,
                    onSelect = onQualitySelect,
                    maxHeightDp = qualityPickerMaxHeightDp,
                    horizontalAlignment = Alignment.CenterHorizontally,
                    minHitHeightDp = if (tiny) 32.dp else 36.dp,
                )
            }
        } else if (tiny) {
            // Tiny：位置 · 进度 · 时长 · 音质压成一行，把纵向空间全让给封面与传输键。
            Row(
                modifier = Modifier.fillMaxWidth().padding(horizontal = hPad),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                PositionText(positionFlow = positionFlow, modifier = Modifier.widthIn(max = 48.dp))
                Spacer(Modifier.width(8.dp))
                SlimProgressBar(
                    progressFlow = progressFlow,
                    durationFlow = durationFlow,
                    isBufferingFlow = isBufferingFlow,
                    onSeek = onSeek,
                    modifier = Modifier.weight(1f),
                    horizontalPadding = 0.dp,
                )
                Spacer(Modifier.width(8.dp))
                DurationText(durationFlow = durationFlow, modifier = Modifier.widthIn(max = 48.dp))
                Spacer(Modifier.width(8.dp))
                // 最长多语言音质名也只占 72dp；省略号截断，不侵占进度条的权重空间。
                PlayerQualityChip(
                    qualityIndexFlow = qualityIndexFlow,
                    qualityStatusFlow = qualityStatusFlow,
                    qualityBitrateFlow = qualityBitrateFlow,
                    options = qualityOptions,
                    preferredIndexProvider = preferredQualityIndexProvider,
                    pickerStatuses = qualityPickerStatuses,
                    onSelect = onQualitySelect,
                    modifier = Modifier.widthIn(max = 72.dp),
                    maxHeightDp = qualityPickerMaxHeightDp,
                    horizontalAlignment = Alignment.End,
                    minHitHeightDp = 32.dp,
                    // K09：小高度竖屏的音质控件此前没传试听状态，标签按普通音质显示，
                    // 用户看不出"现在只有 45 秒试听"。这里补上（与展开态同一条数据源）。
                    trialFlow = trialFlow,
                )
            }
        } else {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = hPad)
        ) {
            // 位置文本抽出为叶子 Composable：仅它随 250ms 位置更新重组，
            // 不牵连按钮/进度条区域
            PositionText(
                positionFlow = positionFlow,
                modifier = Modifier.align(Alignment.CenterStart)
            )
            // v1.8.0 · T2：竖屏也做成**就地选择器**（此前这个 chip 点了是"跳设置页"，
            // 用户得离开播放器才能换档）。菜单形态与横屏大屏共用同一个组件，
            // 档位表、降级角标语义、"档位真变了才重取播放链"的行为天然一致。
            PlayerQualityChip(
                qualityIndexFlow = qualityIndexFlow,
                qualityStatusFlow = qualityStatusFlow,
                qualityBitrateFlow = qualityBitrateFlow,
                options = qualityOptions,
                trialFlow = trialFlow,
                preferredIndexProvider = preferredQualityIndexProvider,
                pickerStatuses = qualityPickerStatuses,
                onSelect = onQualitySelect,
                modifier = Modifier.align(Alignment.Center),
                maxHeightDp = qualityPickerMaxHeightDp,
                horizontalAlignment = Alignment.CenterHorizontally,
            )
            DurationText(
                durationFlow = durationFlow,
                modifier = Modifier.align(Alignment.CenterEnd)
            )
        }
        Spacer(Modifier.height(gapTight))
        SlimProgressBar(
            progressFlow = progressFlow,
            durationFlow = durationFlow,
            isBufferingFlow = isBufferingFlow,
            onSeek = onSeek,
            horizontalPadding = hPad,
        )
        }
        Spacer(Modifier.height(gapLoose))
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(vertical = ctrlRowPad),
            horizontalArrangement = Arrangement.Center,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(sideBtn)
                    .clickable(enabled = previousEnabled) {
                        tick()
                        onPlayPrevious()
                    },
                contentAlignment = Alignment.Center
            ) {
                MetroIcon(
                    imageVector = PlayerGlyphs.Previous,
                    contentDescription = strings.prevButton,
                    tint = if (previousEnabled) LocalMetroColors.current.onBackground else LocalMetroColors.current.onSurfaceVariant.copy(alpha = 0.5f),
                    sizeDp = sideIcon
                )
            }
            Spacer(Modifier.width(sideGap))
            val playInteraction = remember { MutableInteractionSource() }
            Box(
                modifier = Modifier
                    .size(playBtn)
                    .clickable(interactionSource = playInteraction, indication = null) {
                        tick()
                        onPlayPause()
                    },
                contentAlignment = Alignment.Center
            ) {
                TransportDisc(playInteraction, isPlaying, playIcon)
            }
            Spacer(Modifier.width(sideGap))
            Box(
                modifier = Modifier
                    .size(sideBtn)
                    .clickable {
                        tick()
                        onPlayNext()
                    },
                contentAlignment = Alignment.Center
            ) {
                MetroIcon(
                    imageVector = PlayerGlyphs.Next,
                    contentDescription = strings.nextButton,
                    tint = LocalMetroColors.current.onBackground,
                    sizeDp = sideIcon
                )
            }
        }
        if (!tiny) {
            Spacer(Modifier.height(4.dp))
            PlayerPanelToggles(
                showLyrics = showLyrics,
                showQueue = showQueue,
                isInLibrary = isInLibrary,
                lyricsUnavailable = lyricsUnavailable,
                onToggleLyrics = onToggleLyrics,
                onToggleQueue = onToggleQueue,
                onAddToLibrary = onAddToLibrary,
                toggleBtn = toggleBtn,
                toggleIcon = toggleIcon,
                modifier = Modifier.fillMaxWidth(),
                extraContent = {
                    // P1：大屏幕模式入口。同一槽位在横屏大屏下变成"退出大屏"。
                    Box(
                        modifier = Modifier
                            .size(toggleBtn)
                            .clickable {
                                tick()
                                onToggleBigScreen()
                            },
                        contentAlignment = Alignment.Center
                    ) {
                        MetroIcon(
                            imageVector = if (bigScreen) PlayerGlyphs.Shrink else PlayerGlyphs.Expand,
                            contentDescription = if (bigScreen) strings.bigScreenExit else strings.bigScreenEnter,
                            tint = if (bigScreen) LocalMetroColors.current.primary else LocalMetroColors.current.onBackground,
                            sizeDp = toggleIcon
                        )
                    }
                    // v1.8.0 · T4：自动旋转开关（竖屏入口）。
                    RotationToggleButton(
                        autoRotate = autoRotate,
                        onToggle = {
                            tick()
                            onToggleAutoRotate()
                        },
                        size = toggleBtn,
                        iconSize = toggleIcon,
                        contentDescription = if (autoRotate) strings.autoRotateOn else strings.autoRotateOff,
                    )
                },
            )
        }
    }
}

/**
 * 歌词 / 队列 / 收藏三个面板切换，底部切换行与 Tiny 顶栏**共用同一实现**。
 *
 * 拆出来的理由：Tiny 把这一行移进顶栏后，如果复制一份，图标尺寸/命中区/歌词不可用
 * 置灰语义就会两处分叉 —— 那正是「小屏不裁按钮」最容易退化成「小屏少功能」的地方。
 */
@Composable
fun PlayerPanelToggles(
    showLyrics: Boolean,
    showQueue: Boolean,
    isInLibrary: Boolean,
    lyricsUnavailable: Boolean,
    onToggleLyrics: () -> Unit,
    onToggleQueue: () -> Unit,
    onAddToLibrary: (() -> Unit)?,
    toggleBtn: Dp,
    toggleIcon: Dp,
    modifier: Modifier = Modifier,
    /** 常规底栏额外挂载的入口（大屏 / 自动旋转）；Tiny 顶栏不传，避免挤掉标题。 */
    extraContent: (@Composable androidx.compose.foundation.layout.RowScope.() -> Unit)? = null,
) {
    val strings = LocalStrings.current
    val haptic = LocalHapticFeedback.current
    fun tick() = haptic.performHapticFeedback(HapticFeedbackType.LongPress)
    Row(modifier, horizontalArrangement = Arrangement.SpaceEvenly) {
        Box(
            modifier = Modifier
                .size(toggleBtn)
                .semantics { selected = showLyrics && !lyricsUnavailable }
                .clickable(enabled = !lyricsUnavailable, role = Role.Button) {
                    tick()
                    onToggleLyrics()
                },
            contentAlignment = Alignment.Center
        ) {
            PanelSelection(showLyrics && !lyricsUnavailable)
            MetroIcon(
                imageVector = PlayerGlyphs.Lyrics,
                contentDescription = strings.lyricsButton,
                tint = if (lyricsUnavailable) LocalMetroColors.current.onSurfaceVariant.copy(alpha = 0.5f)
                else if (showLyrics) LocalMetroColors.current.primary else LocalMetroColors.current.onBackground,
                sizeDp = toggleIcon
            )
        }
        Box(
            modifier = Modifier
                .size(toggleBtn)
                .semantics { selected = showQueue }
                .clickable(role = Role.Button) {
                    tick()
                    onToggleQueue()
                },
            contentAlignment = Alignment.Center
        ) {
            PanelSelection(showQueue)
            MetroIcon(
                imageVector = PlayerGlyphs.Queue,
                contentDescription = strings.queueButton,
                tint = if (showQueue) LocalMetroColors.current.primary else LocalMetroColors.current.onBackground,
                sizeDp = toggleIcon
            )
        }
        if (onAddToLibrary != null) {
            PlayerLibraryButton(isInLibrary, onAddToLibrary, toggleBtn, toggleIcon)
        }
        extraContent?.invoke(this)
    }
}

@Composable
internal fun PlayerLibraryButton(
    saved: Boolean,
    onClick: () -> Unit,
    buttonSize: Dp = 48.dp,
    iconSize: Dp = 24.dp,
) {
    val haptic = LocalHapticFeedback.current
    Box(
        Modifier.size(buttonSize).semantics { selected = saved }.clickable(role = Role.Button) {
            haptic.performHapticFeedback(HapticFeedbackType.LongPress)
            onClick()
        },
        contentAlignment = Alignment.Center,
    ) {
        PanelSelection(saved)
        MetroIcon(
            imageVector = if (saved) PlayerGlyphs.Saved else PlayerGlyphs.Add,
            contentDescription = LocalStrings.current.addToLibraryButton,
            tint = if (saved) LocalMetroColors.current.primary else LocalMetroColors.current.onBackground,
            sizeDp = iconSize,
        )
    }
}

/**
 * v1.8.0 · T4：「自动旋转」图标开关（竖屏控制栏 / 大屏左栏共用）。
 *
 * 抽成独立 composable 的原因：两处的尺寸不同、位置不同，但图标与配色语义必须一致
 * —— 同一功能出现两种样子，用户会以为是两个开关。
 *
 * 触摸契约（AGENTS.md 第 7 条）：视觉是 [iconSize] 的图标，命中盒是 [size]，
 * 调用方传的竖屏值 56dp / 26dp —— **命中区只增不减**。外层显式加 semantics：
 * MetroIcon 只画图，不给语义的话 TalkBack 摸不到这个开关。
 */
@Composable
fun RotationToggleButton(
    autoRotate: Boolean,
    onToggle: () -> Unit,
    size: Dp,
    iconSize: Dp,
    contentDescription: String,
) {
    Box(
        modifier = Modifier
            .size(size)
            .clickable { onToggle() }
            .semantics { this.contentDescription = contentDescription },
        contentAlignment = Alignment.Center
    ) {
        MetroIcon(
            imageVector = if (autoRotate) PlayerGlyphs.Rotate else PlayerGlyphs.RotationLocked,
            contentDescription = null, // 语义在外层 Box 上，避免 TalkBack 读两遍
            tint = if (autoRotate) LocalMetroColors.current.primary else LocalMetroColors.current.onBackground,
            sizeDp = iconSize
        )
    }
}

/**
 * v1.8.0 · T2：音质 chip + 二级选择器（竖屏控制栏 / 宽屏控制条 / 横屏大屏左栏三处共用）。
 *
 * 为什么抽出来：三处要展示的是同一件事 —— 「当前实际档位 + 降级角标」，点开是
 * 「按**偏好**档位高亮的 8 档选择器」。分开实现必然出现「某处角标语义不同 / 某处高亮错档」
 * 这类漂移（v1.0.4 修过一次，见 PlayerQualityLabel 的注释）。
 *
 * 两个容易写错的点：
 *  1. [preferredIndexProvider] 必须在**打开那一刻**现读。冷启动后偏好 StateFlow 还是默认值，
 *     直接拿它当 selectedIndex 会高亮错档（PCL110 实测踩过）。
 *  2. FLAC 设备门控提示放在这里而不是调用点：三处都要，放调用点必然漏一处
 *     （API < 27 没有系统 FLAC 解码器时选无损会被取链阶段静默跳过）。
 *
 * 触摸契约：外层是 >= [minHitHeightDp] 的**命中盒**（视觉 chip 仍是 ~22dp 的小色块，
 * 与 v1.7.0 逐像素一致），并以 semantics 暴露给 TalkBack；菜单走 Kanesumi 的 Popup
 * 选择器，是独立窗口，不受播放器卡片「展开态吞事件」的影响。
 */
@Composable
fun PlayerQualityChip(
    qualityIndexFlow: StateFlow<Int>,
    qualityStatusFlow: StateFlow<QualityStatus>,
    /** 实际在播文件的码率（bit/s，0 = 拿不到）；语义见 [PlayerQualityLabel]。 */
    qualityBitrateFlow: StateFlow<Long>,
    options: List<String>,
    preferredIndexProvider: () -> Int,
    onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier,
    maxHeightDp: Dp = 400.dp,
    horizontalAlignment: Alignment.Horizontal = Alignment.End,
    minHitHeightDp: Dp = 48.dp,
    // 可空以保持玩家大屏左栏等既有调用点零改动；传了就显示「试听」。
    trialFlow: StateFlow<Boolean>? = null,
    pickerStatuses: () -> List<QualityStatus> = { emptyList() },
) {
    val strings = LocalStrings.current
    val context = LocalContext.current
    var expanded by remember { mutableStateOf(false) }
    var preferredIndex by remember { mutableIntStateOf(0) }
    var statusByTier by remember { mutableStateOf(emptyList<QualityStatus>()) }

    Box(
        modifier = modifier.heightIn(min = minHitHeightDp),
        contentAlignment = Alignment.Center,
    ) {
        Box(
            modifier = Modifier
                .clip(AppShapes.full)
                .border(1.dp, LocalMetroColors.current.onSurfaceVariant.copy(alpha = 0.28f), AppShapes.full)
                .clickable(
                    indication = null,
                    interactionSource = remember { MutableInteractionSource() }
                ) {
                    // 每次打开都现读一次：网络在 Wi-Fi/移动之间切换过、或刚冷启动时，
                    // 偏好 StateFlow 里的值可能已过期。
                    preferredIndex = preferredIndexProvider()
                    statusByTier = pickerStatuses()
                    expanded = true
                }
                .padding(horizontal = 8.dp, vertical = 3.dp)
                .semantics { contentDescription = strings.qualitySectionTitle },
        ) {
            PlayerQualityLabel(
                qualityIndexFlow = qualityIndexFlow,
                qualityStatusFlow = qualityStatusFlow,
                qualityBitrateFlow = qualityBitrateFlow,
                options = options,
                trialFlow = trialFlow,
            )
        }
        val menuOptions = if (expanded && statusByTier.isNotEmpty()) {
            options.mapIndexed { index, title ->
                when (statusByTier.getOrNull(index)) {
                    QualityStatus.NO_ENTITLEMENT -> "$title · ${strings.qualityNoEntitlementBadge}"
                    QualityStatus.SONG_LACKS_TIER -> "$title · ${strings.qualitySongLacksTierBadge}"
                    else -> title
                }
            }
        } else options
        MetroSelectorFlyout(
            expanded = expanded,
            onDismissRequest = { expanded = false },
            options = menuOptions,
            itemHeightDp = if (menuOptions == options) 44.dp else 56.dp,
            selectedIndex = preferredIndex,
            onSelect = { index ->
                onSelect(index)
                if (shouldHintFlacUnsupported(index)) {
                    Toast.makeText(context, strings.qualityFlacUnsupportedHint, Toast.LENGTH_SHORT)
                        .show()
                }
                expanded = false
            },
            horizontalAlignment = horizontalAlignment,
            maxHeightDp = maxHeightDp,
        )
    }
}

/** API < 27 无系统 FLAC 解码器时，选到无损以上要提示"选了也不会有"（与设置页同一条文案）。 */
private fun shouldHintFlacUnsupported(index: Int): Boolean {
    val level = PlayerViewModel.QUALITY_LEVELS.getOrNull(index) ?: return false
    return !SongUrlFetcher.deviceSupportsFlac && SongUrlFetcher.isFlacTier(level)
}

@Composable
private fun PositionText(positionFlow: StateFlow<Long>, modifier: Modifier) {
    val position by positionFlow.collectAsStateWithLifecycle()
    MetroText(
        formatDuration(position),
        color = LocalMetroColors.current.onSurfaceVariant,
        style = TextStyle(fontSize = 12.sp),
        modifier = modifier
    )
}

@Composable
private fun DurationText(durationFlow: StateFlow<Long>, modifier: Modifier) {
    val duration by durationFlow.collectAsStateWithLifecycle()
    MetroText(
        formatDuration(duration),
        color = LocalMetroColors.current.onSurfaceVariant,
        style = TextStyle(fontSize = 12.sp),
        modifier = modifier
    )
}

/**
 * 音质档位 + 状态角标 + 实际码率。唯一实现，两处复用：
 *  - 控制条（窄屏底部居中 / 宽屏横向右端）：点一下跳设置页；
 *  - P1 大屏模式左栏：包一层可点盒子 + MetroSelectorFlyout，就地切换档位。
 * 拆成公开 Composable 而不是复制一份，是为了让「实际档位 vs 偏好档位」的角标语义
 * （已降级 / 无权限 / 该曲无此档位）只有一处真相。
 */
@Composable
fun PlayerQualityLabel(
    qualityIndexFlow: StateFlow<Int>,
    qualityStatusFlow: StateFlow<QualityStatus>,
    qualityBitrateFlow: StateFlow<Long>,
    options: List<String>,
    trialFlow: StateFlow<Boolean>? = null,
) {
    val qualityIndex by qualityIndexFlow.collectAsStateWithLifecycle()
    // 试听片段没有"实际档位"可言：显示档位名会让用户以为音质设置生效了。
    val trialStateFlow = remember(trialFlow) { trialFlow ?: MutableStateFlow(false) }
    val isTrial by trialStateFlow.collectAsStateWithLifecycle()
    val status by qualityStatusFlow.collectAsStateWithLifecycle()
    // 码率是**叶子自己** collect 的第三个流（不是从上层传值下来的）：
    // 换歌时只有这一小块文字重组，控制栏的按钮 / 进度条一行都不动。
    val bitrate by qualityBitrateFlow.collectAsStateWithLifecycle()
    val label = if (isTrial) LocalStrings.current.trialBadge
    else options.getOrElse(qualityIndex) { options.getOrElse(3) { "" } }
    // A3：状态按实际文件参数（br/type）判定，不再按 level 序号 —— 明确区分
    // 「无权限」「该曲无此档位」「真实降级」，避免把"其实在播 Hi-Res"或
    // "沉浸声换格式"误报成「已降级」。
    val badge = when (status) {
        QualityStatus.NORMAL -> null
        QualityStatus.DOWNGRADED -> LocalStrings.current.qualityDowngradedBadge
        QualityStatus.NO_ENTITLEMENT -> LocalStrings.current.qualityNoEntitlementBadge
        QualityStatus.SONG_LACKS_TIER -> LocalStrings.current.qualitySongLacksTierBadge
    }
    // 拿不到码率时为 null ⇒ 不挂任何节点（不是显示 0/空白）。判据只有一份，
    // 在 QualityAssessment.bitrateLabel 里 —— 这里不重复判 br > 0。
    val bitrateLabel = QualityAssessment.bitrateLabel(bitrate)
    Row(verticalAlignment = Alignment.CenterVertically) {
        MetroText(
            label,
            color = LocalMetroColors.current.primary,
            style = TextStyle(fontSize = 11.sp, fontWeight = FontWeight.SemiBold),
            maxLines = 1,
            softWrap = false,
            overflow = TextOverflow.Ellipsis
        )
        // 状态非 NORMAL 时才加后缀，否则用户改了设置却听不出变化，会以为"切换音质失败"。
        if (badge != null) {
            Spacer(Modifier.width(4.dp))
            MetroText(
                badge,
                color = LocalMetroColors.current.onSurfaceVariant,
                style = TextStyle(fontSize = 10.sp),
                maxLines = 1,
                softWrap = false,
                overflow = TextOverflow.Ellipsis
            )
        }
        // 码率排在**最后**，让位顺序是「档位名 > 诚实角标 > 码率」：
        // 顺序 Row 的子节点依次摆放，宽度不够时最后声明的那个先被挤成省略号。
        // 角标（已降级/无权限/该曲无此档位）是 v2.1.4 特意加的诚实信号，不能被一个
        // 可选的数字挤掉；而码率本身在拿不到时就整段不挂载，少显示是它的正常状态之一。
        if (bitrateLabel != null) {
            Spacer(Modifier.width(4.dp))
            MetroText(
                bitrateLabel,
                color = LocalMetroColors.current.onSurfaceVariant,
                style = TextStyle(fontSize = 10.sp),
                maxLines = 1,
                softWrap = false,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}


/**
 * 迷你条上的音质徽标位：只在试听片段时显示「试听」。
 *
 * 单独做成叶子 Composable 让 [trialFlow] 的订阅只重组这一个 Text——
 * 迷你条挂在 PlayerCard 的常驻子树上，在那里 collect 会让整条随切歌重组。
 */
@Composable
fun TrialBadge(trialFlow: StateFlow<Boolean>, modifier: Modifier = Modifier) {
    val isTrial by trialFlow.collectAsState()
    if (!isTrial) return
    MetroText(
        LocalStrings.current.trialBadge,
        color = LocalMetroColors.current.primary,
        style = TextStyle(fontSize = 11.sp, fontWeight = FontWeight.SemiBold),
        maxLines = 1,
        softWrap = false,
        modifier = modifier
    )
}
