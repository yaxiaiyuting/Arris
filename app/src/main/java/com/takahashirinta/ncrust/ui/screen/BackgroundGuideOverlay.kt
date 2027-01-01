/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v4.2.0：后台播放保护引导页（设置 → 通用 → 后台播放保护）。
 */

package com.takahashirinta.ncrust.ui.screen

import android.widget.Toast
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.takahashirinta.ncrust.power.BackgroundActivity
import com.takahashirinta.ncrust.power.OemBackgroundActions
import com.takahashirinta.ncrust.power.OemBackgroundGuide
import com.takahashirinta.ncrust.power.OemDeepLink
import com.takahashirinta.ncrust.power.OemProfile
import com.takahashirinta.ncrust.ui.components.SectionTitle
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.theme.AppShapes
import com.takahashirinta.ncrust.ui.theme.LocalNcrustColors
import io.github.takahashirinta.kanesumi.controls.MetroButton
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText

/** 在通用设置中按需打开，从系统设置返回时刷新后台权限。 */
@Composable
internal fun BackgroundGuideOverlay(onDismiss: () -> Unit) {
    val context = LocalContext.current
    val strings = LocalStrings.current
    val texts = strings.settings.backgroundGuide
    val metro = LocalMetroColors.current

    val profile = remember { OemBackgroundActions.currentProfile() }
    val guide = remember(profile, texts) { OemBackgroundGuide.guideOf(profile, texts) }
    var access by remember { mutableStateOf(BackgroundActivity.access(context)) }
    val unrestricted = access == BackgroundActivity.Access.UNRESTRICTED

    val lifecycleOwner = LocalLifecycleOwner.current
    DisposableEffect(lifecycleOwner) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) {
                access = BackgroundActivity.access(context)
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false),
    ) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .background(LocalNcrustColors.current.background)
                .statusBarsPadding()
                .navigationBarsPadding()
        ) {
            // 顶栏固定在外层（滚动区里只有一个滚动容器，标题不会跟着走）。
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 16.dp, end = 8.dp, top = 16.dp, bottom = 4.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                MetroText(
                    texts.pageTitle,
                    color = metro.onBackground,
                    style = LocalMetroTypography.current.pageHeading,
                    modifier = Modifier.weight(1f)
                )
                // 触摸契约（AGENTS.md 触摸陷阱第 7 条）：视觉 22dp，命中盒 48dp，
                // 并带 contentDescription —— 关闭键是这个全屏页唯一的出口。
                Box(
                    modifier = Modifier
                        .size(48.dp)
                        .clickable(onClick = onDismiss)
                        .semantics { contentDescription = strings.close },
                    contentAlignment = Alignment.Center
                ) {
                    MetroIcon(
                        Icons.Default.Close,
                        contentDescription = null,
                        tint = metro.onBackground,
                        sizeDp = 22.dp,
                    )
                }
            }

            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f)
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 16.dp)
            ) {
                SectionTitle(texts.statusSection)
                GuideCard {
                    MetroText(
                        when (access) {
                            BackgroundActivity.Access.RESTRICTED -> texts.statusRestricted
                            BackgroundActivity.Access.OPTIMIZED -> texts.statusOptimized
                            BackgroundActivity.Access.UNRESTRICTED -> strings.batteryStatusAllowed
                        },
                        color = if (unrestricted) metro.primary else metro.onSurfaceVariant,
                        style = TextStyle(fontSize = 15.sp, lineHeight = 22.sp),
                    )
                    if (!unrestricted) {
                        Spacer(Modifier.height(12.dp))
                        MetroButton(
                            text = if (access == BackgroundActivity.Access.RESTRICTED) texts.stepBattery else texts.requestOptimize,
                            modifier = Modifier.fillMaxWidth(),
                            onClick = {
                                val launched = OemBackgroundActions.openBatteryOptimizationSettings(context)
                                if (!launched) {
                                    Toast.makeText(context, strings.batteryJumpFailed, Toast.LENGTH_SHORT).show()
                                }
                            },
                        )
                    }
                }

                SectionTitle(texts.oemSection(profile.displayName))
                GuideCard {
                    guide.steps.forEachIndexed { index, step ->
                        Row(modifier = Modifier.fillMaxWidth()) {
                            MetroText(
                                "${index + 1}",
                                color = metro.primary,
                                style = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.SemiBold, lineHeight = 22.sp),
                                modifier = Modifier.width(20.dp),
                            )
                            MetroText(
                                step,
                                color = metro.onBackground,
                                style = TextStyle(fontSize = 14.sp, lineHeight = 22.sp),
                                modifier = Modifier.weight(1f),
                            )
                        }
                        if (index != guide.steps.lastIndex) Spacer(Modifier.height(8.dp))
                    }
                    Spacer(Modifier.height(14.dp))
                    // ColorOS 的两个目标分别是系统设置和应用详情，其他厂商的候选是同一按钮的备选入口。
                    if (profile == OemProfile.COLOR_OS) {
                        guide.links.forEachIndexed { index, link ->
                            if (index > 0) Spacer(Modifier.height(8.dp))
                            GuideButton(if (index == 0) texts.stepAutoStart else texts.stepBattery, listOf(link))
                        }
                    } else {
                        GuideButton(texts.openSettings, guide.links)
                    }
                }

                SectionTitle(texts.recentsSection)
                GuideCard {
                    if (profile != OemProfile.OTHER) {
                        MetroText(
                            texts.recentsIntro,
                            color = metro.onSurfaceVariant,
                            style = TextStyle(fontSize = 13.sp, lineHeight = 20.sp),
                        )
                        Spacer(Modifier.height(8.dp))
                    }
                    MetroText(
                        guide.recents,
                        color = metro.onBackground,
                        style = TextStyle(fontSize = 14.sp, lineHeight = 22.sp),
                    )
                }
                Spacer(Modifier.height(24.dp))
            }
        }
    }
}

@Composable
private fun GuideCard(content: @Composable () -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .background(LocalNcrustColors.current.surfaceContainerHigh, AppShapes.large)
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalArrangement = Arrangement.Top,
    ) {
        content()
    }
}

@Composable
private fun GuideButton(label: String, links: List<OemDeepLink>) {
    val context = LocalContext.current
    val strings = LocalStrings.current
    val metro = LocalMetroColors.current
    MetroButton(
        text = label,
        modifier = Modifier.fillMaxWidth(),
        containerColor = metro.surfaceVariant,
        contentColor = metro.onBackground,
        onClick = {
            if (!OemBackgroundActions.openSettings(context, links)) {
                Toast.makeText(context, strings.batteryJumpFailed, Toast.LENGTH_SHORT).show()
            }
        },
    )
}
