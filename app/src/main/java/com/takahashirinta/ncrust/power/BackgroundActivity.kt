package com.takahashirinta.ncrust.power

import android.annotation.SuppressLint
import android.app.ActivityManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.PowerManager
import android.provider.Settings

/**
 * 后台活动授权（电池优化白名单）。
 *
 * Arris 依赖前台播放服务在熄屏后继续跑，但 ColorOS / MIUI 等 ROM 会主动清理
 * 后台应用，表现为"后台被杀、重进又走一遍 splash"。把本应用加入系统电池优化
 * 白名单（设置里的"允许后台活动 / 不受电池优化限制"）能显著改善存活率。
 *
 * 注意：`ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS` 需要 Manifest 里的
 * `REQUEST_IGNORE_BATTERY_OPTIMIZATIONS` 权限；部分 ROM 会忽略直达弹窗，退化成
 * 打开电池设置页，这属于预期内的降级。
 */
object BackgroundActivity {

    internal enum class Access { RESTRICTED, OPTIMIZED, UNRESTRICTED }

    /** 系统明确限制后台活动时，单独申请电池优化豁免无法准确反映播放服务的状态。 */
    internal fun access(context: Context): Access {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P &&
            context.getSystemService(ActivityManager::class.java)?.isBackgroundRestricted == true
        ) {
            return Access.RESTRICTED
        }
        val pm = context.getSystemService(PowerManager::class.java) ?: return Access.UNRESTRICTED
        return if (pm.isIgnoringBatteryOptimizations(context.packageName)) Access.UNRESTRICTED else Access.OPTIMIZED
    }

    fun isUnrestricted(context: Context): Boolean = access(context) == Access.UNRESTRICTED

    /** 明确的后台限制需在应用详情里调整，普通电池优化仍走原授权弹窗。 */
    @SuppressLint("BatteryLife")
    fun requestIntent(context: Context): Intent =
        if (access(context) == Access.RESTRICTED) appDetailsIntent(context)
        else Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS)
            .setData(Uri.parse("package:${context.packageName}"))

    /** 部分 ROM 不认直达弹窗时，退回到应用详情页。 */
    fun appDetailsIntent(context: Context): Intent =
        Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS)
            .setData(Uri.parse("package:${context.packageName}"))

    /**
     * v3.3.0：系统**电池优化列表页**。
     *
     * 为什么需要第三个入口：应用**已经在白名单里**时，
     * [requestIntent] 那个直达弹窗启动后会**立刻 finish**（系统认为无需再问），
     * 于是屏幕上什么都不会发生。实测证据（emulator API 33 / v3.2.4-gpl）：
     * 已在白名单时点设置页那一行 → `START …IGNORE_BATTERY…` 有，
     * 但 **没有** `Displayed …`，`ResumedActivity` 仍是 MainActivity，截图零变化。
     *
     * 而列表页**一定有界面**，所以它是「已授权」状态下的正确去处 ——
     * 用户在那里能看到本应用确实在「不优化」名单里（这本身就是他要的确认）。
     */
    fun settingsListIntent(): Intent =
        Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)
}
