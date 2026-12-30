/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v2.8.0「设置界面二级菜单重构」阶段 2：把设置行组件从 `ui/screen/UserScreen.kt` 抽出来。
 *
 * ## 为什么必须抽（而不是复制一份）
 *
 * 一级页（卡片列表）与 7 个二级页都要用同一套行组件。如果二级页各写一份，
 * 「开关行的 touch 语义」「下拉的弹出锚点」就有多份实现，迟早漂移 ——
 * 而这两处各自都有实测踩坑记录（见 [SettingSwitchRow] / [MetroDropdownRow] 的 KDoc）。
 *
 * ## 抽取纪律：**逐字不动**
 *
 * 本文件的四个函数体是从 `UserScreen.kt` **原样搬过来**的（`private` → `internal`），
 * 参数、默认值、`toggleable(Role.Switch)` 语义、`MetroSelectorFlyout` 的锚点写法
 * 一个字节都没改 —— 所以阶段 2 的产物行为与阶段 1 完全一致。
 * 唯一新增的是 [SettingSwitchRow] / [MetroDropdownRow] 的可选 `enabled` 参数（默认 `true`），
 * 供阶段 4/5 的「置灰 + 原因」使用（既有调用点不传 ⇒ 行为不变）。
 *
 * 隐藏一律走「不挂载」而不是 `alpha=0`（AGENTS.md「Compose 触摸陷阱」第 1 条）：
 * 所以这里的 `enabled=false` 是**可见但不可交互**（置灰），要整行消失的调用点必须用 `if`。
 */

package com.takahashirinta.ncrust.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.selection.toggleable
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.ChevronRight
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.takahashirinta.kanesumi.controls.MetroSelectorFlyout
import com.takahashirinta.ncrust.ui.theme.AppShapes
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText

/** 卡片内相邻设置行的细分隔线（与一级页 SettingsRow 一致）。 */
@Composable
internal fun SettingsRowDivider(insetStart: Dp = 16.dp, insetEnd: Dp = 16.dp) {
    Box(
        Modifier
            .fillMaxWidth()
            .padding(start = insetStart, end = insetEnd)
            .height(0.7.dp)
            .background(LocalMetroColors.current.onBackground.copy(alpha = 0.07f))
    )
}

/** 分区标题用较小的强调字重，给设置条目留下视觉重心。 */
@Composable
internal fun SectionTitle(text: String) {
    MetroText(
        text,
        color = LocalMetroColors.current.onSurfaceVariant,
        style = TextStyle(fontSize = 12.sp, lineHeight = 18.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 0.4.sp),
        modifier = Modifier.padding(start = 20.dp, end = 20.dp, top = 16.dp, bottom = 8.dp)
    )
}

/**
 * 开关设置行：左侧标题 + 可选描述，右侧 Switch 垂直居中。
 *
 * 整行由 [toggleable] 处理点按与读屏，滑块仅绘制状态。点击滑块也只写入一次。
 * 禁用项保留位置、状态和说明，读屏可识别其禁用状态。
 */
@Composable
internal fun SettingSwitchRow(
    title: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    description: String? = null,
    enabled: Boolean = true,
    showDivider: Boolean = false,
) {
    val colors = LocalMetroColors.current
    Column(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = 56.dp)
                .toggleable(
                    value = checked,
                    enabled = enabled,
                    role = Role.Switch,
                    onValueChange = onCheckedChange
                )
                .padding(horizontal = 16.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(modifier = Modifier.weight(1f)) {
                MetroText(
                    title,
                    color = if (enabled) colors.onBackground else colors.onSurfaceVariant,
                    style = TextStyle(fontSize = 15.sp, lineHeight = 22.sp, fontWeight = FontWeight.Medium),
                )
                if (description != null) {
                    MetroText(
                        description,
                        color = colors.onSurfaceVariant,
                        style = LocalMetroTypography.current.caption.copy(lineHeight = 18.sp),
                        modifier = Modifier.padding(top = 3.dp),
                    )
                }
            }
            Spacer(Modifier.width(16.dp))
            val accent = arrisAccentInk()
            val active = checked && enabled
            val track = if (active) colors.primary else colors.onSurfaceVariant.copy(.12f)
            val thumb = when {
                !enabled -> colors.onSurfaceVariant.copy(.45f)
                checked -> colors.onPrimary
                else -> colors.onSurfaceVariant
            }
            Box(Modifier.size(46.dp, 26.dp).background(track, AppShapes.full)
                .border(1.dp, if (active) accent.copy(.4f) else colors.onSurfaceVariant.copy(.52f), AppShapes.full)
                .padding(horizontal = 4.dp),
                contentAlignment = if (checked) Alignment.CenterEnd else Alignment.CenterStart) {
                Box(Modifier.size(18.dp).background(thumb, AppShapes.full))
            }
        }
        if (showDivider) SettingsRowDivider()
    }
}

/**
 * 单行下拉：左侧 label + 可选说明，右侧带柔和底色的圆角胶囊「选中值 + ▼」，点击整行弹出垂直菜单。
 *
 * 多语言鲁棒：
 *  - label 用 weight(1f)，任何语言都能换行，不会挤到右侧值。
 *  - 选中值用 maxLines=1 + Ellipsis + widthIn(max=152dp)，极端长文会截断但不会撑破布局。
 *  - 下拉展开的菜单里每项独占一行，完整显示，用户始终能看到完整名字。
 */
@Composable
internal fun MetroDropdownRow(
    label: String,
    selectedIndex: Int,
    options: List<String>,
    hint: String? = null,
    enabled: Boolean = true,
    showDivider: Boolean = false,
    onSelect: (Int) -> Unit
) {
    var expanded by remember { mutableStateOf(false) }
    val colors = LocalMetroColors.current
    // Box 只包住下拉行本身：MetroSelectorFlyout 需要锚在这一行上。
    Column(modifier = Modifier.fillMaxWidth()) {
        Box {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = 56.dp)
                    .clickable(enabled = enabled) { expanded = true }
                    .padding(horizontal = 16.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    MetroText(
                        label,
                        color = if (enabled) colors.onBackground else colors.onSurfaceVariant,
                        style = TextStyle(fontSize = 15.sp, lineHeight = 22.sp, fontWeight = FontWeight.Medium),
                    )
                    if (hint != null) {
                        MetroText(
                            hint,
                            color = colors.onSurfaceVariant,
                            style = TextStyle(fontSize = 12.sp, lineHeight = 18.sp),
                            modifier = Modifier.padding(top = 3.dp),
                        )
                    }
                }
                Spacer(Modifier.width(12.dp))
                Row(
                    modifier = Modifier
                        .clip(AppShapes.small)
                        .background(colors.onBackground.copy(alpha = if (enabled) 0.06f else 0.03f))
                        .border(0.7.dp, colors.onBackground.copy(alpha = if (enabled) 0.08f else 0.04f), AppShapes.small)
                        .padding(start = 10.dp, end = 6.dp, top = 6.dp, bottom = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    MetroText(
                        options.getOrElse(selectedIndex) { "" },
                        color = if (enabled) colors.onBackground.copy(alpha = 0.88f)
                        else colors.onSurfaceVariant,
                        style = TextStyle(fontSize = 13.sp, lineHeight = 18.sp, fontWeight = FontWeight.Medium),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.widthIn(max = 152.dp)
                    )
                    MetroIcon(
                        Icons.Default.ArrowDropDown,
                        contentDescription = null,
                        tint = colors.onSurfaceVariant,
                        sizeDp = 18.dp,
                    )
                }
            }
            // UWP ComboBox 移植:选中项落回锚点原位,菜单从锚点双向展开。
            MetroSelectorFlyout(
                expanded = expanded,
                onDismissRequest = { expanded = false },
                options = options,
                selectedIndex = selectedIndex,
                onSelect = onSelect,
            )
        }
        if (showDivider) SettingsRowDivider()
    }
}

/** 缓存占用的分项行（v2.0.0 · T3）：左侧名称、右侧数字，缩进对齐、弱化显示。 */
@Composable
internal fun CacheUsageLine(label: String, value: String) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        MetroText(
            label,
            color = LocalMetroColors.current.onSurfaceVariant,
            style = TextStyle(fontSize = 12.sp, lineHeight = 18.sp),
            modifier = Modifier.weight(1f)
        )
        MetroText(
            value,
            color = LocalMetroColors.current.onBackground.copy(alpha = 0.82f),
            style = TextStyle(fontSize = 12.sp, lineHeight = 18.sp, fontWeight = FontWeight.Medium)
        )
    }
}

/**
 * 「左侧标题 + 右侧箭头」的可点行（关于 / 离线缓存管理 / 后台运行 三处共用）。
 */
@Composable
internal fun SettingActionRow(
    label: String,
    onClick: () -> Unit,
    accent: Boolean = false,
    trailing: String? = null,
    subtitle: String? = null,
    showDivider: Boolean = false,
) {
    val colors = LocalMetroColors.current
    val accentInk = arrisAccentInk()
    Column(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clickable(onClick = onClick)
                .heightIn(min = 56.dp)
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(Modifier.weight(1f)) {
                MetroText(
                    label,
                    color = if (accent) accentInk else colors.onBackground,
                    style = TextStyle(fontSize = 15.sp, lineHeight = 22.sp, fontWeight = FontWeight.Medium),
                )
                if (subtitle != null) {
                    MetroText(
                        subtitle,
                        color = colors.onSurfaceVariant,
                        style = LocalMetroTypography.current.bodySmall,
                        modifier = Modifier.padding(top = 3.dp, end = 12.dp),
                    )
                }
            }
            if (trailing != null) {
                MetroText(
                    trailing,
                    color = accentInk,
                    style = TextStyle(fontSize = 13.sp, lineHeight = 18.sp, fontWeight = FontWeight.Medium)
                )
            } else {
                MetroIcon(
                    Icons.Default.ChevronRight,
                    contentDescription = null,
                    tint = colors.onSurfaceVariant.copy(alpha = 0.72f),
                    sizeDp = 18.dp,
                )
            }
        }
        if (showDivider) SettingsRowDivider()
    }
}
