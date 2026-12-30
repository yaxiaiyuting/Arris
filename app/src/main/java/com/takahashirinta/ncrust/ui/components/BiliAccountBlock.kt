/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v3.2.0 · P1：设置页的 B 站账号块（铁律 23：复用既有账号块形状，不新建登录体系）。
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
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Composable
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.theme.AppShapes
import com.takahashirinta.ncrust.bili.BiliAuthApi
import com.takahashirinta.ncrust.bili.BiliNavResult
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.takahashirinta.ncrust.bili.BiliAuthStore
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroText

/**
 * 设置页「账号与登录」里的 B 站账号块（v3.2.0 · P1）。
 *
 * 与 `QqAccountBlock` **逐块同形**（标题 → 一行「音源名 + 状态」→ 右侧登录/登出 →
 * 未登录时的说明）—— 铁律 23 要求「复用现有扫码登录框架」，这条同样适用于设置页的形状：
 * 用户在同一个页面里看到两块长得一样的账号区，才不需要重新学一次。
 *
 * ## 三条与 QQ 块不同的地方（都是有理由的）
 *
 * 1. **没有「手机号登录 / 网页登录」第二个入口**：B 站侧本轮只做扫码
 *    （探针 `probe-bili-login.md` 只实测了二维码那一条路）。
 * 2. **会员信息只用于展示**：nav 的会员字段与到期时间持久化，缺失日期如实显示未知。
 * 3. **未登录时的说明是「音质上限」而不是「扫码可用性」**：B 站扫码不依赖腾讯网关，
 *    没有 QQ 那类「服务不可用就换网页登录」的问题；用户真正需要知道的是
 *    「登录能换来什么」——而这件事本轮**只验证了一半**，所以文案如实写「未验证」。
 *
 * @param onLogin 打开扫码浮层（浮层本体在 [BiliQrLoginDialog]）。
 */
@Composable
internal fun BiliAccountBlock(
    accountTitle: String,
    brand: String,
    notLoggedInText: String,
    loginActionText: String,
    logoutText: String,
    /** 未登录时的音质说明（如实写「是否解锁无损未验证」）。 */
    qualityNote: String,
    onLogin: () -> Unit,
) {
    val context = LocalContext.current
    // 读的是进程内镜像（`BiliAuthStore.init` 在冷启动时播过种），组合期零 IO。
    var loggedIn by remember { mutableStateOf(BiliAuthStore.isLoggedIn(context)) }
    var uname by remember { mutableStateOf(BiliAuthStore.uname(context)) }
    var profile by remember { mutableStateOf(BiliAuthStore.profile(context)) }
    val strings = LocalStrings.current
    LaunchedEffect(loggedIn) {
        if (loggedIn && BiliAuthStore.needsProfileRefresh(context)) {
            val cookie = BiliAuthStore.cookieHeader(context) ?: return@LaunchedEffect
            val result = BiliAuthApi.navWithCookie(cookie)
            if (result is BiliNavResult.LoggedIn && cookie == BiliAuthStore.cookieHeader(context)) {
                profile = result.nav.profile()
                BiliAuthStore.saveProfile(context, profile)
                uname = profile.uname
            }
        }
    }


    SectionTitle(accountTitle)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable { if (!loggedIn) onLogin() }
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(modifier = Modifier.weight(1f)) {
            MetroText(text = brand, style = LocalMetroTypography.current.bodyLarge)
            Spacer(Modifier.height(4.dp))
            val status = when {
                !loggedIn -> notLoggedInText
                // 昵称拿不到时也要显示「已登录」——不能因为一个可选的展示字段
                // 就把登录态说成未登录（那会让用户以为登录失败）。
                else -> uname ?: ""
            }
            if (status.isNotEmpty()) {
                MetroText(
                    text = status,
                    style = LocalMetroTypography.current.bodySmall,
                    color = LocalMetroColors.current.onSurfaceVariant,
                )
            }
            if (loggedIn && (profile.isVip() || profile.vipExpireAtMs > 0L)) {
                MetroText(
                    text = membershipStatusText(strings, strings.account.biliVipName, profile.vipExpireAtMs),
                    style = LocalMetroTypography.current.bodySmall,
                    color = LocalMetroColors.current.onSurfaceVariant,
                )
            }
        }
        val colors = LocalMetroColors.current
        if (loggedIn) {
            Box(
                modifier = Modifier
                    .clip(AppShapes.full)
                    .background(colors.onBackground.copy(alpha = 0.06f), AppShapes.full)
                    .border(0.7.dp, colors.onBackground.copy(alpha = 0.12f), AppShapes.full)
                    .clickable {
                        BiliAuthStore.clear(context)
                        loggedIn = false
                        uname = null
                    }
                    .heightIn(min = 40.dp)
                    .padding(horizontal = 14.dp, vertical = 8.dp),
                contentAlignment = Alignment.Center,
            ) {
                MetroText(
                    text = logoutText,
                    style = TextStyle(fontSize = 13.sp, fontWeight = FontWeight.SemiBold),
                    color = colors.onBackground,
                )
            }
        } else {
            Box(
                modifier = Modifier
                    .clip(AppShapes.full)
                    .background(colors.primary, AppShapes.full)
                    .clickable(onClick = onLogin)
                    .heightIn(min = 40.dp)
                    .padding(horizontal = 16.dp, vertical = 8.dp),
                contentAlignment = Alignment.Center,
            ) {
                MetroText(
                    text = loginActionText,
                    style = TextStyle(fontSize = 13.sp, fontWeight = FontWeight.SemiBold),
                    color = colors.onPrimary,
                )
            }
        }
    }
    if (!loggedIn) {
        MetroText(
            text = qualityNote,
            style = LocalMetroTypography.current.bodySmall,
            color = LocalMetroColors.current.onSurfaceVariant,
            modifier = Modifier
                .fillMaxWidth()
                .padding(start = 16.dp, end = 16.dp, bottom = 14.dp),
        )
    }
}
