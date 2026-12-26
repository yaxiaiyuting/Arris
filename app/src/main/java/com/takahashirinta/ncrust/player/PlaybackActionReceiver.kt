/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.util.Log
import com.takahashirinta.ncrust.ui.widget.NcrustWidgetProvider

/** Private PendingIntent target: a retained widget can safely recreate a process-local command. */
class PlaybackActionReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent?) {
        val action = intent?.getStringExtra("action") ?: return
        val service = PlaybackService.instance
        if (action == "pause") {
            // Revoke even a cold start still in Android's queue, before a model exists.
            if (service != null) service.pauseByUser()
            else {
                val revision = playRequestGeneration.current
                PlaybackService.onPlaybackInterrupted?.invoke()
                if (playRequestGeneration.isCurrent(revision)) playRequestGeneration.next()
                NcrustWidgetProvider.pushFromPersistedState(context)
            }
            return
        }
        if (action != "resume" && action != "previous" && action != "next") return
        if (service == null && !PlaybackStateManager.hasState(context)) {
            NcrustWidgetProvider.pushFromPersistedState(context)
            return
        }
        val command = PlaybackCommands.intent(context).putExtra("action", action)
        try {
            if (service?.hasPlayableItem() == true) {
                context.startService(command)
            } else {
                context.startForegroundService(command.putExtra(WIDGET_REVISION, playRequestGeneration.current))
            }
        } catch (e: RuntimeException) {
            // A restricted app must not escape a rejected background start via an Activity.
            Log.w(NcrustWidgetProvider.TAG, "Widget command rejected", e)
        }
    }

    internal companion object {
        const val WIDGET_REVISION = "widgetRevision"
    }
}
