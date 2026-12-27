/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v2.8.0「设置界面二级菜单重构」阶段 4：设置**一级页**。
 *
 * ## 本文件从「一个大 LazyColumn + 8 个 item 块」变成「页头 + 分组入口」
 *
 * 迁移前这里平铺着全部 39 行设置项（音质 / 播放 / 歌词 / 外观 / 后台运行 / 背景图 /
 * 存储 / 关于），最长的「播放」块里混着 15 项。现在每一项都搬进了它所属分组的二级页
 * （`ui/screen/SettingsGroupScreen.kt` 与 `ui/screen/SettingsAccountSection.kt`），
 * **同一个提交里**删掉了对应的旧 item 块 —— 不留双轨期（同一个 key 挂两处 = 改一处另一处
 * 不刷新，见结构探针 §5 风险 1）。
 *
 * 卡片顺序 = [SettingsRegistry.groups()]（registry 是渲染顺序的唯一真相），
 * 所以这里没有第二份分组清单。
 */

package com.takahashirinta.ncrust.ui.screen

import android.content.SharedPreferences
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowForward
import androidx.compose.material.icons.filled.Add
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.graphics.Color
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.ui.components.ArrisMasthead
import com.takahashirinta.ncrust.ui.components.coverLight
import com.takahashirinta.ncrust.ui.widget.requestLyricsWidget
import com.takahashirinta.ncrust.ui.widget.consumeWidgetAddHint
import com.takahashirinta.ncrust.ui.widget.hasPlacedWidget
import androidx.compose.ui.platform.LocalContext
import androidx.compose.foundation.layout.width
import com.takahashirinta.ncrust.ui.components.RecordSleeve
import com.takahashirinta.ncrust.ui.components.arrisAccentInk
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import com.takahashirinta.ncrust.ui.theme.AppShapes
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.runtime.Composable
import androidx.compose.runtime.produceState
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import com.takahashirinta.ncrust.ui.settings.PREFS_SETTINGS
import com.takahashirinta.ncrust.ui.settings.WidgetSettings
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.takahashirinta.ncrust.account.SessionMonitor
import com.takahashirinta.ncrust.account.SessionState
import com.takahashirinta.ncrust.ui.BottomOverlayInsetDp
import com.takahashirinta.ncrust.ui.components.SessionExpiredBanner
import com.takahashirinta.ncrust.ui.components.UpdateAvailableBanner
import com.takahashirinta.ncrust.ui.components.SettingsRow
import com.takahashirinta.ncrust.ui.components.arrisSurface
import com.takahashirinta.ncrust.ui.components.settingsGroupIcon
import com.takahashirinta.ncrust.ui.components.settingsGroupSubtitle
import com.takahashirinta.ncrust.ui.components.settingsGroupTitle
import com.takahashirinta.ncrust.ui.components.vipStatusText
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.i18n.browse
import com.takahashirinta.ncrust.ui.settings.SettingsGroup
import com.takahashirinta.ncrust.ui.settings.SettingsRenderPlan
import com.takahashirinta.ncrust.update.UpdateService
import io.github.takahashirinta.kanesumi.anim.sokuou.rememberMetroFlingBehavior
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroText

/**
 * 设置一级页：账户入口显示当前会员状态，其余设置沿用注册表顺序。
 *
 * [onOpenSettingsGroup] 由 `MainScreen` 接上 `navController.navigate(NavRoutes.settingsGroup(id))`
 * —— 一级页不认识导航库，也不认识二级页需要哪些状态（那些提升在 MainScreen / MainActivity）。
 *
 * 滚动容器继续用 [BottomOverlayInsetDp] 作 `contentPadding`：设置页是 tab 屏、在
 * `PlayerCardOverlay` 之下，有歌在播时底部那条「触摸死带」里的行点不动
 * （AGENTS.md「Compose 触摸陷阱」第 2 条）。
 */
@Composable
fun UserScreen(
    onOpenSettingsGroup: (SettingsGroup) -> Unit = {},
    // 会话失效横幅点击 → 走现有登录流程（窄屏网页登录 / 宽屏扫码）。
    onRelogin: () -> Unit = {},
    // v3.4.13：用户页顶部「发现新版本」横幅 → 更新页。
    onOpenUpdate: () -> Unit = {},
) {
    val strings = LocalStrings.current
    // 会话/VIP 状态：会员文案只在这里显示（接口失败显示为未知，绝不显示「未开通」）。
    // Arris 的 UserScreen 是设置一级页，账号详情在 SettingsAccountSection；这里先给
    // 一级页一个全局可见的状态行，账号二级页的展示由主 agent 按同一份 vipStatusText 接线。
    val sessionState by SessionMonitor.state.collectAsState()
    val vipText = vipStatusText(strings, sessionState)
    // 更新状态在本组件自己的作用域订阅，不牵动 MainScreen 的重组。
    val updateState by UpdateService.state.collectAsState()
    val context = LocalContext.current
    val showWidgetHint by produceState(false, context) {
        val prefs = context.getSharedPreferences(PREFS_SETTINGS, 0)
        if (prefs.getBoolean(WidgetSettings.HINT_USED, false)) return@produceState
        // Resolve old launcher bindings before showing anything. Never query from a playback tick.
        if (withContext(Dispatchers.IO) { hasPlacedWidget(context) }) {
            consumeWidgetAddHint(context)
            return@produceState
        }
        val listener = SharedPreferences.OnSharedPreferenceChangeListener { store, key ->
            if (key == WidgetSettings.HINT_USED) value = !store.getBoolean(key, false)
        }
        prefs.registerOnSharedPreferenceChangeListener(listener)
        // A shortcut or a launcher placement may have completed during the lookup.
        value = !prefs.getBoolean(WidgetSettings.HINT_USED, false)
        awaitDispose { prefs.unregisterOnSharedPreferenceChangeListener(listener) }
    }

    // 宽屏设置内容居中限宽（上限 720dp），避免设置行横跨平板。
    Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.TopCenter) {
        LazyColumn(
            modifier = Modifier.widthIn(max = 720.dp).fillMaxHeight(),
            contentPadding = PaddingValues(bottom = BottomOverlayInsetDp),
            flingBehavior = rememberMetroFlingBehavior()
        ) {
            item(key = "user.header") {
                ArrisMasthead(strings.browse.profileTab)
                Spacer(Modifier.height(10.dp))
            }

            // v3.4.13：发现新版本时，在页头下加一行「发现新版本 X · 查看」。
            // 不弹窗、不发通知 —— 用户自己打开设置页才看得到；「稍后」过的版本由
            // UpdateState.shouldNotify 过滤。
            if (updateState.shouldNotify) {
                item(key = "user.update.banner") {
                    UpdateAvailableBanner(
                        version = updateState.available?.version?.toString().orEmpty(),
                        onOpen = onOpenUpdate
                    )
                    Spacer(Modifier.height(8.dp))
                }
            }
            if (sessionState is SessionState.Expired) {
                item(key = "user.session_expired") {
                    SessionExpiredBanner(onRelogin = onRelogin)
                    Spacer(Modifier.height(8.dp))
                }
            }
            val groups = SettingsRenderPlan.cardGroups()
            if (SettingsGroup.ACCOUNT in groups) {
                item(key = "user.account") {
                    Row(
                        Modifier.fillMaxWidth().padding(horizontal = 16.dp)
                            .clip(AppShapes.large).coverLight()
                            .clickable(role = Role.Button) { onOpenSettingsGroup(SettingsGroup.ACCOUNT) }
                            .padding(horizontal = 18.dp, vertical = 20.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Image(painterResource(R.drawable.tux_listener), contentDescription = null,
                            modifier = Modifier.size(64.dp).background(Color(0xffe4efd1), AppShapes.full).padding(6.dp))
                        Column(Modifier.weight(1f).padding(horizontal = 14.dp)) {
                            MetroText(settingsGroupTitle(strings, SettingsGroup.ACCOUNT), color = Color.White,
                                style = TextStyle(fontSize = 19.sp, lineHeight = 25.sp, fontWeight = FontWeight.Bold))
                            Spacer(Modifier.height(5.dp))
                            MetroText(vipText ?: settingsGroupSubtitle(strings, SettingsGroup.ACCOUNT),
                                color = Color.White.copy(.82f), style = LocalMetroTypography.current.bodySmall)
                        }
                        MetroIcon(Icons.AutoMirrored.Filled.ArrowForward, null, tint = Color.White, sizeDp = 20.dp)
                    }
                    Spacer(Modifier.height(14.dp))
                }
            }
            if (showWidgetHint) {
                item(key = "user.add.widget") {
                    WidgetAddCard(strings.widget.widgetFeatures) { requestLyricsWidget(context) }
                }
            }
            item(key = "settings.groups") {
                val preferences = groups.filterNot { it == SettingsGroup.ACCOUNT }
                Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp).arrisSurface()) {
                    preferences.forEachIndexed { index, group ->
                        SettingsRow(
                            icon = settingsGroupIcon(group.iconName),
                            title = settingsGroupTitle(strings, group),
                            subtitle = settingsGroupSubtitle(strings, group),
                            onClick = { onOpenSettingsGroup(group) },
                            showDivider = index != preferences.lastIndex,
                        )
                    }
                }
                Spacer(Modifier.height(12.dp))
            }
        }
    }
}

@Composable
internal fun WidgetAddCard(hint: String, onAdd: () -> Unit) {
    val strings = LocalStrings.current
    val colors = LocalMetroColors.current
    val ink = arrisAccentInk()
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 16.dp).arrisSurface(emphasized = true)
            .clickable(role = Role.Button, onClick = onAdd)
            .padding(horizontal = 17.dp, vertical = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RecordSleeve(Modifier.width(56.dp))
        Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
            MetroText(strings.widget.widgetAdd, color = colors.onBackground,
                style = TextStyle(fontSize = 17.sp, lineHeight = 23.sp, fontWeight = FontWeight.SemiBold))
            Spacer(Modifier.height(4.dp))
            MetroText(hint, color = colors.onSurfaceVariant,
                style = LocalMetroTypography.current.bodySmall)
        }
        Box(Modifier.size(32.dp).background(ink.copy(.1f), AppShapes.full), contentAlignment = Alignment.Center) {
            MetroIcon(Icons.Default.Add, null, tint = ink, sizeDp = 20.dp)
        }
    }
    Spacer(Modifier.height(14.dp))
}
