/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * A single resizable home-screen widget. State and callbacks belong to the main thread.
 */

package com.takahashirinta.ncrust.ui.widget

import android.appwidget.AppWidgetManager
import android.appwidget.AppWidgetProvider
import android.content.ComponentName
import android.content.Context
import android.content.res.Configuration
import android.graphics.Bitmap
import android.os.Bundle
import android.os.SystemClock
import android.util.Log
import com.takahashirinta.ncrust.player.PlaybackService
import com.takahashirinta.ncrust.player.PlaybackStateManager
import com.takahashirinta.ncrust.source.TrackKey
import com.takahashirinta.ncrust.ui.i18n.getSavedLanguageCode
import com.takahashirinta.ncrust.ui.i18n.stringsForCode

class NcrustWidgetProvider : AppWidgetProvider() {
    override fun onUpdate(context: Context, appWidgetManager: AppWidgetManager, appWidgetIds: IntArray) {
        // This broadcast may name only the newly placed widget. Keep all other instances alive.
        WidgetPresence.invalidate()
        appWidgetIds.forEach { id ->
            WidgetStateStore.resize(id, readFrame(context, appWidgetManager, id))
        }
        redraw(context, appWidgetManager, appWidgetIds)
    }

    override fun onAppWidgetOptionsChanged(
        context: Context, appWidgetManager: AppWidgetManager, appWidgetId: Int, newOptions: Bundle?,
    ) {
        WidgetPresence.invalidate()
        WidgetStateStore.resize(appWidgetId, readFrame(context, appWidgetManager, appWidgetId, newOptions))
        redraw(context, appWidgetManager, intArrayOf(appWidgetId))
    }

    private fun redraw(context: Context, manager: AppWidgetManager, ids: IntArray) {
        val app = context.applicationContext
        // Paused playback has no ticker. Ask for the real position, cover and lyric immediately.
        PlaybackService.instance?.refreshPlaybackWidget()
        ids.forEach { id ->
            if (WidgetStateStore.keyFor(id) == null) {
                val frame = WidgetStateStore.frameFor(id) ?: readFrame(app, manager, id)
                render(app, manager, id, fromPersistedState(app), frame, nowSec())
            }
        }
    }

    override fun onDeleted(context: Context, appWidgetIds: IntArray) {
        appWidgetIds.forEach(WidgetStateStore::forget)
        WidgetPresence.invalidate()
    }

    override fun onEnabled(context: Context) {
        WidgetPresence.invalidate()
        // The first instance can also come directly from the launcher's widget picker.
        consumeWidgetAddHint(context)
    }

    override fun onDisabled(context: Context) {
        WidgetPresence.refresh(IntArray(0), nowSec())
        WidgetStateStore.forgetAll()
        PlaybackService.instance?.refreshPlaybackWidget()
    }

    companion object {
        const val TAG = "NcrustWidget"
        private fun nowSec() = SystemClock.elapsedRealtime() / 1000L

        /** Returns the next media-time boundary only if there is a lyric-capable host. */
        internal fun push(
            context: Context,
            songId: Long,
            title: String,
            artist: String,
            isPlaying: Boolean,
            showPause: Boolean,
            positionMs: Long,
            durationMs: Long,
            artwork: Bitmap?,
            accent: Int,
            trackTag: String? = null,
            artworkTag: String? = null,
            interactive: Boolean = true,
            lyric: () -> WidgetMoment? = { null },
        ): Long? {
            val now = nowSec()
            if (!WidgetPresence.shouldRefresh(now) && WidgetPresence.cached().isEmpty()) return null
            val app = context.applicationContext
            val manager = AppWidgetManager.getInstance(app) ?: return null
            val ids = widgetIds(app, manager, now)
            if (ids.isEmpty()) return null
            var maxCover = 0
            val landscape = app.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
            ids.forEach { id ->
                var frame = WidgetStateStore.frameFor(id)
                if (frame == null || frame.landscape != landscape) {
                    frame = readFrame(app, manager, id)
                    WidgetStateStore.resize(id, frame)
                }
                maxCover = maxOf(maxCover, frame.coverDp)
            }

            val metrics = app.resources.displayMetrics
            val previous = WidgetStateStore.last
            val sameTrack = previous?.songId == songId && previous.trackTag == trackTag
            // Preserve the last small cover if the service deliberately released its bitmap on idle.
            // The service drops the full-size bitmap on a long pause. Keep the widget's
            // small copy until the matching cover reloads, including the first resumed tick.
            val retained = previous?.takeIf {
                artwork == null && sameTrack && it.artwork != null && it.artworkTag == artworkTag &&
                    (!artworkTag.isNullOrBlank() || !isPlaying)
            }
            val preview = retained?.artwork ?: WidgetArtwork.preview(
                artwork, WidgetArtworkPolicy.targetPx(maxCover, metrics.density), metrics.densityDpi,
            )
            val visible = interactive || !showPause
            val moment = if (visible) lyric() else null
            val snapshot = WidgetSnapshot(
                hasContent = songId > 0L || (title.isNotBlank() && artist.isNotBlank()),
                songId = songId, trackTag = trackTag, title = title, artist = artist,
                isPlaying = isPlaying, showPause = showPause,
                positionMs = if (!visible && sameTrack && previous?.showPause == true) previous.positionMs
                    else positionMs.coerceAtLeast(0L),
                durationMs = durationMs.coerceAtLeast(0L), artwork = preview, artworkTag = artworkTag,
                accent = retained?.accent ?: accent,
                cue = if (!visible && sameTrack) previous?.cue else moment?.cue,
            )
            WidgetStateStore.last = snapshot
            ids.forEach { id ->
                val frame = WidgetStateStore.frameFor(id) ?: return@forEach
                render(app, manager, id, snapshot, frame, now)
            }
            return moment?.nextAtMs
        }

        fun pushFromPersistedState(context: Context) {
            val app = context.applicationContext
            val manager = AppWidgetManager.getInstance(app) ?: return
            val now = nowSec()
            val ids = widgetIds(app, manager, now)
            if (ids.isEmpty()) return
            val snapshot = fromPersistedState(app)
            WidgetStateStore.last = snapshot
            ids.forEach { id ->
                val frame = readFrame(app, manager, id)
                WidgetStateStore.resize(id, frame)
                render(app, manager, id, snapshot, frame, now)
            }
        }

        private fun widgetIds(context: Context, manager: AppWidgetManager, now: Long): IntArray {
            if (WidgetPresence.shouldRefresh(now)) {
                val ids = manager.getAppWidgetIds(ComponentName(context, NcrustWidgetProvider::class.java))
                WidgetPresence.refresh(ids, now)
            }
            return WidgetPresence.cached()
        }

        private fun readFrame(
            context: Context, manager: AppWidgetManager, id: Int, options: Bundle? = null,
        ): WidgetFrame {
            val o = options ?: runCatching { manager.getAppWidgetOptions(id) }.getOrNull() ?: Bundle.EMPTY
            val landscape = context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
            return WidgetFrame.fromOptions(
                o.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH),
                o.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_HEIGHT),
                o.getInt(AppWidgetManager.OPTION_APPWIDGET_MAX_WIDTH),
                o.getInt(AppWidgetManager.OPTION_APPWIDGET_MAX_HEIGHT),
                landscape,
            )
        }

        private fun fromPersistedState(context: Context): WidgetSnapshot {
            val saved = PlaybackStateManager.getState(context) ?: return WidgetSnapshot.empty()
            if (saved.songName.isBlank() && saved.songId <= 0L) return WidgetSnapshot.empty()
            val track = TrackKey.of(PlaybackStateManager.getSourceKey(context), saved.songId)
            val last = WidgetStateStore.last?.takeIf { it.trackTag == track.tag && it.songId == saved.songId }
            return WidgetSnapshot(
                hasContent = true, songId = saved.songId, trackTag = track.tag,
                title = saved.songName, artist = saved.songArtist, isPlaying = false,
                positionMs = last?.positionMs ?: 0L, durationMs = last?.durationMs ?: 0L,
                artwork = last?.artwork, artworkTag = last?.artworkTag,
                accent = last?.accent ?: WidgetSnapshot.DEFAULT_ACCENT,
            )
        }

        private fun render(
            context: Context, manager: AppWidgetManager, id: Int, snapshot: WidgetSnapshot,
            frame: WidgetFrame, now: Long,
        ) {
            runCatching {
                val language = getSavedLanguageCode(context)
                val night = context.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK
                val key = snapshot.pushKey(frame.size, language, night)
                val previous = WidgetStateStore.keyFor(id)
                if (!WidgetPushGate.shouldPush(previous, key)) return
                val strings = stringsForCode(language).widget
                val since = now - (WidgetStateStore.fullAt(id) ?: now)
                val progressChanged = previous?.positionSec != key.positionSec
                val full = !snapshot.hasContent || WidgetPushGate.requiresFull(previous, key) ||
                    (progressChanged && snapshot.artwork != null && WidgetArtworkPolicy.shouldShip(
                        sameSong = previous?.trackTag == key.trackTag,
                        sameTarget = previous?.size == key.size,
                        secSinceLastShip = since.coerceIn(0L, Int.MAX_VALUE.toLong()).toInt(),
                    ))
                val change = previous?.cue != key.cue
                val slot = when {
                    full || key.cue?.soft != true || !snapshot.isPlaying -> 0
                    change -> 1 - WidgetStateStore.lightSlot(id)
                    else -> WidgetStateStore.lightSlot(id)
                }
                if (full) {
                    manager.updateAppWidget(id, WidgetRenderer.build(context, frame, snapshot, strings))
                } else {
                    manager.partiallyUpdateAppWidget(id, WidgetRenderer.changes(
                        context, frame, snapshot, lyrics = change,
                        progress = progressChanged, slot = slot,
                    ))
                }
                // Commit only after Binder succeeds. A failed first update must retry with a cover.
                WidgetStateStore.record(id, key, full, now, slot)
            }.onFailure {
                WidgetStateStore.forget(id)
                Log.w(TAG, "Unable to update widget $id", it)
            }
        }
    }
}
