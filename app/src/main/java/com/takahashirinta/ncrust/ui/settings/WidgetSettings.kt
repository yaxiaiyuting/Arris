/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.settings

/** Shared by all launcher sizes. Stable values are independent of the translated menu. */
internal object WidgetSettings {
    const val HINT_USED = "widget_add_hint_used"
    const val MODE = "widget_lyrics_mode"
    const val NEXT_LINE = "widget_next_line"

    const val FOLLOW = "follow"
    const val WORD = "word"
    const val LINE = "line"
    const val OFF = "off"
    val modes = listOf(FOLLOW, WORD, LINE, OFF)

    fun modeOrDefault(raw: String?): String = raw?.takeIf { it in modes } ?: FOLLOW
}
