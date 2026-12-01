/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.account

import android.content.SharedPreferences

internal object TrialPlaybackSetting {
    const val KEY = "vip_trial_playback"
    const val DEFAULT = true

    fun read(prefs: SharedPreferences): Boolean = prefs.getBoolean(KEY, DEFAULT)
}
