/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.widget

import android.app.Activity
import com.takahashirinta.ncrust.ui.settings.PREFS_SETTINGS
import com.takahashirinta.ncrust.ui.settings.WidgetSettings
import android.app.AlertDialog
import android.appwidget.AppWidgetManager
import android.content.ComponentName
import android.content.Context
import android.content.res.Configuration
import com.takahashirinta.ncrust.ui.i18n.getSavedLanguageCode
import com.takahashirinta.ncrust.ui.i18n.stringsForCode

/** A separate task so starting a static shortcut never clears the user's player or back stack. */
class WidgetPinActivity : Activity() {
    private var requested = false

    override fun onPostResume() {
        super.onPostResume()
        if (requested) return
        requested = true
        requestLyricsWidget(this) { finish() }
    }
}

internal fun consumeWidgetAddHint(context: Context) {
    context.getSharedPreferences(PREFS_SETTINGS, 0).edit().putBoolean(WidgetSettings.HINT_USED, true).apply()
}

/** An older build could already have a launcher binding without an in-app add action. */
internal fun hasPlacedWidget(context: Context): Boolean = try {
    AppWidgetManager.getInstance(context)
        .getAppWidgetIds(ComponentName(context, NcrustWidgetProvider::class.java)).isNotEmpty()
} catch (_: RuntimeException) {
    // A temporarily unavailable launcher must not permanently consume a new user's hint.
    false
}

/** The launcher owns confirmation and placement. Some OEM launchers only offer a manual picker. */
internal fun requestLyricsWidget(context: Context, onDone: () -> Unit = {}) {
    consumeWidgetAddHint(context)
    val accepted = runCatching {
        val manager = AppWidgetManager.getInstance(context)
        manager.isRequestPinAppWidgetSupported && manager.requestPinAppWidget(
            ComponentName(context, NcrustWidgetProvider::class.java), null, null,
        )
    }.getOrDefault(false)
    if (accepted) {
        onDone()
        return
    }
    val copy = stringsForCode(getSavedLanguageCode(context)).widget
    val night = context.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK
    val theme = if (night == Configuration.UI_MODE_NIGHT_YES) android.R.style.Theme_Material_Dialog_Alert
        else android.R.style.Theme_Material_Light_Dialog_Alert
    AlertDialog.Builder(context, theme)
        .setTitle(copy.widgetAdd)
        .setMessage(copy.widgetManual)
        .setPositiveButton(android.R.string.ok, null)
        .setOnDismissListener { onDone() }
        .show()
}
