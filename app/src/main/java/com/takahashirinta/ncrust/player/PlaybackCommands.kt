/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.content.Context
import android.content.Intent
import com.google.gson.Gson
import com.takahashirinta.ncrust.cache.OfflineContent
import java.util.UUID

/** Process-local, unguessable capability. It is never persisted or logged. */
internal class PlaybackCommandCapability {
    val value: String = UUID.randomUUID().toString() + UUID.randomUUID().toString()
    fun accepts(candidate: String?): Boolean = candidate != null && candidate == value
}

internal object PlaybackCommands {
    private const val KEY = "com.takahashirinta.ncrust.INTERNAL_PLAYBACK_CAPABILITY"
    private const val KEY_FILE_CONTENT = "playbackFileContent"
    private val capability = PlaybackCommandCapability()
    private val gson = Gson()
    fun intent(context: Context): Intent = Intent(context, PlaybackService::class.java).apply { putExtra(KEY,capability.value) }
    fun authorized(intent: Intent?): Boolean = capability.accepts(intent?.getStringExtra(KEY))

    fun putFileContent(intent: Intent, content: OfflineContent) {
        if (content.known) intent.putExtra(KEY_FILE_CONTENT, gson.toJson(content))
    }

    fun fileContent(intent: Intent): OfflineContent? = runCatching {
        val value = intent.getStringExtra(KEY_FILE_CONTENT) ?: return@runCatching null
        gson.fromJson(value, OfflineContent::class.java)?.takeIf { it.known }
    }.getOrNull()
}
