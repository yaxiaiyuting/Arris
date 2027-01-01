/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v4.2.0：把 [OemDeepLink] 描述翻成 Intent 并**按顺序尝试**（Android 侧）。
 */

package com.takahashirinta.ncrust.power

import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings

internal object OemBackgroundActions {
    fun currentProfile(): OemProfile =
        OemBackgroundGuide.profileOf(Build.MANUFACTURER, Build.BRAND, Build.DISPLAY)

    // 部分系统隐藏或不导出厂商管理页。只在用户点击时尝试，最后退回本应用详情。
    fun openSettings(context: Context, links: List<OemDeepLink>): Boolean =
        links.any { launch(context, intentOf(context, it)) } ||
            launch(context, BackgroundActivity.appDetailsIntent(context))

    fun openBatteryOptimizationSettings(context: Context): Boolean {
        val request = BackgroundActivity.requestIntent(context)
        if (launch(context, request)) return true
        return request.action != Settings.ACTION_APPLICATION_DETAILS_SETTINGS &&
            launch(context, BackgroundActivity.appDetailsIntent(context))
    }

    private fun intentOf(context: Context, link: OemDeepLink): Intent = Intent().apply {
        if (link.className.isNotEmpty()) {
            component = ComponentName(link.packageName, link.className)
        } else {
            setPackage(link.packageName)
        }
        link.action?.let { action = it }
        link.extraPackageName?.let { putExtra(it, context.packageName) }
        if (link.dataPackage) data = Uri.parse("package:${context.packageName}")
    }

    private fun launch(context: Context, intent: Intent): Boolean = try {
        if (context !is Activity) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        context.startActivity(intent)
        true
    } catch (_: ActivityNotFoundException) {
        false
    } catch (_: SecurityException) {
        false
    }
}
