/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.widget

import android.appwidget.AppWidgetHost
import android.appwidget.AppWidgetHostView
import android.appwidget.AppWidgetManager
import android.content.ComponentName
import android.graphics.Bitmap
import android.graphics.drawable.BitmapDrawable
import android.os.Bundle
import android.os.SystemClock
import android.view.View
import android.widget.ImageView
import android.widget.TextView
import androidx.test.platform.app.InstrumentationRegistry
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.ui.i18n.getSavedLanguageCode
import com.takahashirinta.ncrust.ui.i18n.stringsForCode
import org.junit.Assert.*
import org.junit.Assume.assumeTrue
import org.junit.Test

/** Opt in on an isolated emulator using appwidget grantbind. Never drive pre-existing widgets. */
class WidgetHostTest {
    private val runner = InstrumentationRegistry.getInstrumentation()
    private val app = runner.targetContext
    private val manager = AppWidgetManager.getInstance(app)
    private val provider = ComponentName(app, NcrustWidgetProvider::class.java)

    private fun options(width: Int, height: Int) = Bundle().apply {
        putInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH, width)
        putInt(AppWidgetManager.OPTION_APPWIDGET_MAX_WIDTH, width)
        putInt(AppWidgetManager.OPTION_APPWIDGET_MIN_HEIGHT, height)
        putInt(AppWidgetManager.OPTION_APPWIDGET_MAX_HEIGHT, height)
    }

    private fun await(message: String, condition: () -> Boolean) {
        val deadline = SystemClock.elapsedRealtime() + 7_000L
        do {
            var ready = false
            runner.runOnMainSync { ready = condition() }
            if (ready) return
            SystemClock.sleep(60)
        } while (SystemClock.elapsedRealtime() < deadline)
        fail(message)
    }

    @Test fun launcherRestoresPartialLyricsAndCoverThenResizesAndSwitchesSources() {
        assumeTrue(InstrumentationRegistry.getArguments().getString("widgetHost") == "true")
        assumeTrue(manager.getAppWidgetIds(provider).isEmpty())
        val host = AppWidgetHost(app, 0x415252)
        val id = host.allocateAppWidgetId()
        val strings = stringsForCode(getSavedLanguageCode(app)).widget
        lateinit var view: AppWidgetHostView
        val cover = Bitmap.createBitmap(320, 200, Bitmap.Config.ARGB_8888).apply { eraseColor(0xFF8F5A46.toInt()) }
        fun coverColor(): Int? {
            val drawable = view.findViewById<ImageView>(R.id.widget_cover)?.drawable
            return (drawable as? BitmapDrawable)?.bitmap?.getPixel(0, 0)
        }
        fun text(id: Int) = view.findViewById<TextView>(id)?.text?.toString()
        fun push(
            second: Int, tag: String = "a:7", playing: Boolean = true, interactive: Boolean = true,
            image: Bitmap? = cover, artworkTag: String? = "cover",
        ) {
            runner.runOnMainSync {
                val same = tag == "a:7"
                val next = NcrustWidgetProvider.push(
                    app, 7, if (same) "歌甲" else "歌乙", "演唱者", playing, showPause = true,
                    second * 1000L, 185_000L, if (same) image else null, WidgetSnapshot.DEFAULT_ACCENT,
                    trackTag = tag, artworkTag = artworkTag, interactive = interactive,
                ) {
                    assertTrue("Screen-off playback must skip lyric work", interactive)
                    if (same) WidgetMoment(WidgetCue("第${second}行", "下一行", 1, 2, true), 2222L) else null
                }
                if (!interactive) assertNull(next) else if (same) assertEquals(2222L, next)
            }
        }
        try {
            assertTrue("This test needs appwidget grantbind", manager.bindAppWidgetIdIfAllowed(id, provider, options(340, 210)))
            runner.runOnMainSync {
                host.startListening()
                view = host.createView(app, id, manager.getAppWidgetInfo(id))
            }
            await("Widget added") { WidgetStateStore.keyFor(id) != null }
            push(1)
            await("Initial cover and lyrics") {
                text(R.id.widget_lyric) == "第1行" && coverColor() == cover.getPixel(0, 0)
            }
            push(2)
            await("Second tick") { text(R.id.widget_lyric) == "第2行" && text(R.id.widget_elapsed) == "0:02" }
            // Recreate from the system process's cached RemoteViews, not from the service.
            runner.runOnMainSync {
                host.stopListening()
                host.startListening()
                view = host.createView(app, id, manager.getAppWidgetInfo(id))
            }
            await("System cache must retain cover, text and actions together") {
                text(R.id.widget_lyric) == "第2行" && coverColor() == cover.getPixel(0, 0) &&
                    view.findViewById<View>(R.id.widget_play)?.hasOnClickListeners() == true
            }
            push(5, interactive = false)
            runner.runOnMainSync { assertEquals(2, WidgetStateStore.keyFor(id)?.positionSec) }
            push(6, playing = false)
            await("Late paused lyrics and buffering action") {
                text(R.id.widget_lyric) == "第6行" &&
                    view.findViewById<View>(R.id.widget_play)?.contentDescription == strings.widgetPause
            }
            push(6, playing = false, image = null)
            push(7, image = null)
            await("Do not flash the fallback while the same artwork reloads") {
                text(R.id.widget_lyric) == "第7行" && coverColor() == cover.getPixel(0, 0)
            }
            push(7, image = null, artworkTag = "replacement")
            await("The new cover has not loaded yet") { coverColor() == null }
            cover.eraseColor(0xFF334477.toInt())
            push(7, artworkTag = "replacement")
            await("New cover within the same second") { coverColor() == cover.getPixel(0, 0) }
            push(7, tag = "b:7", playing = false)
            await("A different source with the same numeric ID drops stale lyrics and art") {
                text(R.id.widget_title) == "歌乙" && coverColor() == null &&
                    view.findViewById<View>(R.id.widget_lyric)?.visibility == View.GONE
            }
            manager.updateAppWidgetOptions(id, options(160, 150))
            await("Options broadcast") { WidgetStateStore.frameFor(id)?.square == true }
            push(8)
            await("Square after resize") {
                text(R.id.widget_title) == "歌甲" && text(R.id.widget_lyric) == "第8行" &&
                    view.findViewById<View>(R.id.widget_cover_box) != null && coverColor() != null
            }
            manager.updateAppWidgetOptions(id, options(132, 46))
            await("Two-cell strip") { WidgetStateStore.frameFor(id)?.width == 132 }
            push(9)
            await("Narrow strip displays lyrics") { text(R.id.widget_lyric) == "第9行" }
            push(10)
            await("Narrow strip accepts the next partial word") { text(R.id.widget_lyric) == "第10行" }
        } finally {
            runner.runOnMainSync {
                host.stopListening()
                host.deleteAppWidgetId(id)
                host.deleteHost()
            }
        }
    }
}
