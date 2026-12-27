/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.widget

import android.content.Context
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.Shader
import android.graphics.drawable.BitmapDrawable
import android.os.Handler
import android.os.Looper
import android.os.Parcel
import android.text.Spanned
import android.text.style.ForegroundColorSpan
import android.view.ContextThemeWrapper
import android.view.PixelCopy
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.RemoteViews
import android.widget.TextView
import androidx.activity.ComponentActivity
import androidx.test.core.app.ActivityScenario
import androidx.test.platform.app.InstrumentationRegistry
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.lyric.LrcLine
import com.takahashirinta.ncrust.lyric.LrcWord
import com.takahashirinta.ncrust.ui.i18n.zhCN
import org.junit.Assert.*
import org.junit.Test
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlin.math.roundToInt

/** Inflate the real launcher payload after serialization, including the framework spans. */
class WidgetReviewTest {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val app = instrumentation.targetContext
    private val strings = zhCN.widget
    private val words = "晚风沿着河岸慢慢走"
    private val timeline = WidgetLyrics(listOf(
        LrcLine(83_000L, words, words.mapIndexed { index, c ->
            LrcWord(83_000L + index * 280L, 280, c.toString(), index, index + 1)
        }),
        LrcLine(85_600L, "山的那一边亮起了灯"),
    ), true)
    private val song = WidgetSnapshot(
        true, 19L, "松林来信", "南野", true, 84_200L, 238_000L,
        null, 0xFF7AA266.toInt(), cue = timeline.at(84_200L).cue,
    )

    private fun RemoteViews.transported(): RemoteViews {
        val parcel = Parcel.obtain()
        return try {
            writeToParcel(parcel, 0)
            parcel.setDataPosition(0)
            RemoteViews.CREATOR.createFromParcel(parcel)
        } finally {
            parcel.recycle()
        }
    }

    private fun render(context: Context, frame: WidgetFrame, state: WidgetSnapshot): View {
        val view = WidgetRenderer.build(context, frame, state, strings).transported()
            .apply(context, FrameLayout(context))
        fun exact(dp: Int) = View.MeasureSpec.makeMeasureSpec(
            (context.resources.displayMetrics.density * dp).roundToInt(), View.MeasureSpec.EXACTLY,
        )
        view.measure(exact(frame.width), exact(frame.height))
        view.layout(0, 0, view.measuredWidth, view.measuredHeight)
        return view
    }

    @Test fun controlsAndTextFitAtSizeBoundaries() = instrumentation.runOnMainSync {
        for (scale in listOf(1f, 1.6f)) {
            val config = Configuration(app.resources.configuration).apply { fontScale = scale }
            val context = ContextThemeWrapper(app.createConfigurationContext(config), android.R.style.Theme_Material)
            for ((width, height) in listOf(
                110 to 40, 176 to 60, 110 to 110, 160 to 170, 250 to 40, 307 to 64,
                250 to 110, 340 to 130, 250 to 156, 340 to 190, 360 to 210,
            )) {
                val frame = WidgetFrame(width, height)
                val root = render(context, frame, song.copy(isPlaying = false, showPause = true))
                fun check(id: Int) {
                    val view = root.findViewById<View>(id)
                    val detail = "${app.resources.getResourceEntryName(id)} at ${width}x$height font $scale"
                    assertTrue(detail, view.visibility == View.VISIBLE && view.width > 0 && view.height > 0)
                    if (view is TextView) {
                        assertTrue("$detail clipped ${view.height} < ${view.layout.height}", view.height >= view.layout.height)
                    }
                    val parent = view.parent as View
                    assertTrue("$detail outside parent", view.left >= -1 && view.right <= parent.width + 1 &&
                        view.top >= -1 && view.bottom <= parent.height + 1)
                }
                check(R.id.widget_title)
                if (width >= 152 || frame.square) check(R.id.widget_cover)
                check(R.id.widget_lyric)
                check(R.id.widget_play)
                assertTrue(root.hasOnClickListeners())
                assertEquals(strings.widgetPause, root.findViewById<View>(R.id.widget_play).contentDescription)
                if (frame.size != WidgetSize.SMALL) {
                    check(R.id.widget_prev)
                    check(R.id.widget_next)
                    if (frame.size == WidgetSize.LARGE) check(R.id.widget_artist)
                }
                if (frame.size == WidgetSize.LARGE) {
                    check(R.id.widget_elapsed)
                    if (frame.secondLine) check(R.id.widget_next_line)
                }
                val empty = render(context, frame, WidgetSnapshot.empty())
                assertEquals(strings.widgetEmpty, empty.findViewById<TextView>(R.id.widget_empty_text).text.toString())
            }
        }
    }

    @Test fun narrowStripWithoutLyricsKeepsAShortTitleBesideTheCover() = instrumentation.runOnMainSync {
        val state = song.copy(title = "潮汐", artwork = seaCover(), cue = null)
        for (scale in listOf(1f, 1.6f)) {
            val config = Configuration(app.resources.configuration).apply { fontScale = scale }
            val context = ContextThemeWrapper(app.createConfigurationContext(config), android.R.style.Theme_Material)
            for (width in listOf(110, 118, 143, 144, 151, 152)) {
                for (height in listOf(40, 60, 66)) {
                    val root = render(context, WidgetFrame(width, height), state)
                    val label = root.findViewById<TextView>(R.id.widget_title)
                    val detail = "${width}x$height font $scale, title ${label.width}px"
                    assertEquals(detail, 0, label.layout.getEllipsisCount(0))
                    assertTrue(detail, root.findViewById<ImageView>(R.id.widget_cover).width > 0)
                    assertTrue(detail, root.findViewById<View>(R.id.widget_play).hasOnClickListeners())
                }
            }
        }
    }

    @Test fun longLinesDoNotSplitSupplementaryCharacters() = instrumentation.runOnMainSync {
        val prefix = "星".repeat(179)
        val line = prefix + "🌲"
        val state = song.copy(cue = WidgetCue(line, next = line))
        val root = render(app, WidgetFrame(356, 208), state)
        for (id in listOf(R.id.widget_lyric, R.id.widget_next_line)) {
            assertEquals(prefix, root.findViewById<TextView>(id).text.toString())
        }
    }

    @Test fun shrinkingStripResetsTapTargetsOnReusedViews() = instrumentation.runOnMainSync {
        val view = render(app, WidgetFrame(340, 68), song)
        val small = WidgetFrame(250, 40)
        WidgetRenderer.build(app, small, song, strings).transported().reapply(app, view)
        val fresh = render(app, small, song)
        for (id in listOf(R.id.widget_play, R.id.widget_prev, R.id.widget_next, R.id.widget_cover)) {
            val expected = fresh.findViewById<View>(id).layoutParams
            val actual = view.findViewById<View>(id).layoutParams
            assertEquals(expected.width, actual.width)
            assertEquals(expected.height, actual.height)
        }
    }

    @Test fun wideningTheSameLyricStripRestoresItsCover() = instrumentation.runOnMainSync {
        val narrow = WidgetFrame(151, 60)
        val wide = WidgetFrame(152, 60)
        val state = song.copy(artwork = seaCover())
        val root = render(app, narrow, state)
        val cover = root.findViewById<ImageView>(R.id.widget_cover)
        assertEquals(View.GONE, cover.visibility)
        WidgetRenderer.build(app, wide, state, strings).transported().reapply(app, root)
        assertEquals(View.VISIBLE, cover.visibility)
        assertTrue(cover.drawable is BitmapDrawable)
        assertTrue(root.findViewById<View>(R.id.widget_play).hasOnClickListeners())
        WidgetRenderer.build(app, narrow, state, strings).transported().reapply(app, root)
        assertEquals(View.GONE, cover.visibility)
        WidgetRenderer.changes(app, narrow, state.copy(cue = null), lyrics = true, progress = false)
            .transported().reapply(app, root)
        assertEquals(View.VISIBLE, cover.visibility)
    }

    @Test fun partialUpdateMovesWordAndKeepsCoverAndControls() = instrumentation.runOnMainSync {
        val frame = WidgetFrame(340, 205)
        val cover = seaCover()
        val start = song.copy(artwork = cover)
        val root = render(app, frame, start)
        val image = root.findViewById<ImageView>(R.id.widget_cover)
        val first = image.drawable as BitmapDrawable
        val label = root.findViewById<TextView>(R.id.widget_lyric)
        fun position(): Int {
            val text = label.text as Spanned
            val active = text.getSpans(0, text.length, ForegroundColorSpan::class.java)
                .single { it.foregroundColor in setOf(app.getColor(R.color.widget_sun), app.getColor(R.color.widget_pending)) }
            return text.getSpanStart(active)
        }
        assertEquals(4, position())
        for (pos in listOf(84_700L, 83_060L)) {
            val state = start.copy(cue = timeline.at(pos).cue, positionMs = pos)
            WidgetRenderer.changes(app, frame, state, lyrics = true, progress = true, slot = if (pos > 84_000) 1 else 0)
                .transported().reapply(app, root)
            assertEquals(state.cue!!.sungEnd, position())
            assertSame(first, image.drawable)
            assertTrue(root.findViewById<View>(R.id.widget_play).hasOnClickListeners())
        }
        val quiet = render(app, frame, song.copy(cue = null, durationMs = 0L))
        assertEquals(View.VISIBLE, quiet.findViewById<View>(R.id.widget_wave).visibility)
        assertEquals(View.GONE, quiet.findViewById<View>(R.id.widget_lyric).visibility)
        val long = "🌲".repeat(32) + "随风"
        val cue = WidgetCue(long, sungEnd = long.length - 2, activeEnd = long.length - 1, timed = true)
        val narrow = render(app, WidgetFrame(250, 40), song.copy(cue = cue))
        val text = narrow.findViewById<TextView>(R.id.widget_lyric)
        assertTrue(text.text.endsWith("随风") && !text.text.first().isLowSurrogate())
        assertTrue(text.layout.getEllipsisCount(0) == 0 || text.layout.getEllipsisStart(0) > text.text.indexOf('随'))
    }

    /** An original fixture, independent of accounts, downloads and the user's music. */
    private fun seaCover() = Bitmap.createBitmap(180, 180, Bitmap.Config.ARGB_8888).apply {
        val c = Canvas(this)
        val p = Paint(Paint.ANTI_ALIAS_FLAG)
        p.shader = LinearGradient(0f, 0f, 0f, 180f, 0xFF384882.toInt(), 0xFFFFAB81.toInt(), Shader.TileMode.CLAMP)
        c.drawPaint(p)
        p.shader = null
        p.color = 0xFFFFEABC.toInt()
        c.drawCircle(72f, 87f, 36f, p)
        for (i in 0..2) {
            p.color = intArrayOf(0xFF576195.toInt(), 0xFF284674.toInt(), 0xFF142946.toInt())[i]
            c.drawPath(Path().apply {
                val y = 85f + i * 23f
                moveTo(0f, y)
                cubicTo(57f, y - 38f, 77f, y + 65f, 180f, y - 15f)
                lineTo(180f, 180f)
                lineTo(0f, 180f)
                close()
            }, p)
        }
    }

    @Test fun twoCellsUseLauncherInterpolationAndRespectTheMotionPreference() = instrumentation.runOnMainSync {
        val frame = WidgetFrame(166, 156)
        val root = render(app, frame, song)
        val glow = root.findViewById<android.widget.ViewFlipper>(R.id.widget_glow)
        val next = song.copy(cue = timeline.at(84_700L).cue)
        WidgetRenderer.changes(app, frame, next, lyrics = true, progress = false, slot = 1)
            .transported().reapply(app, root)
        if (android.animation.ValueAnimator.areAnimatorsEnabled()) {
            assertEquals(1, glow.displayedChild)
            assertNotNull(glow.currentView.animation)
            assertTrue(glow.inAnimation.duration in 120L..225L)
            val overlay = (glow.currentView as TextView).text as Spanned
            val band = overlay.getSpans(0, overlay.length, ForegroundColorSpan::class.java)
                .single { it.foregroundColor == app.getColor(R.color.widget_word) }
            assertEquals(6, overlay.getSpanStart(band))
        }
        val hard = song.copy(cue = song.cue!!.copy(soft = false))
        WidgetRenderer.changes(app, frame, hard, lyrics = true, progress = false)
            .transported().reapply(app, root)
        assertEquals(View.GONE, glow.visibility)
        assertFalse(glow.isFlipping)
    }

    @Test fun cachedDaytimeBackgroundKeepsItsInkWhenTheLauncherReinflatesAtNight() {
        instrumentation.runOnMainSync {
            fun themed(mode: Int): Context {
                val config = Configuration(app.resources.configuration)
                config.uiMode = (config.uiMode and Configuration.UI_MODE_NIGHT_MASK.inv()) or mode
                return app.createConfigurationContext(config)
            }
            val day = themed(Configuration.UI_MODE_NIGHT_NO)
            val night = themed(Configuration.UI_MODE_NIGHT_YES)
            val views = WidgetRenderer.build(day, WidgetFrame(320, 190), WidgetSnapshot.empty(), strings)
            val root = views.transported().apply(night, android.widget.FrameLayout(night))
            val label = root.findViewById<TextView>(R.id.widget_empty_text)
            assertEquals(day.getColor(R.color.widget_ink), label.currentTextColor)
        }
    }

    @Test fun launcherShortcutResolvesToTheWidgetRequest() {
        val shortcut = app.getSystemService(android.content.pm.ShortcutManager::class.java)!!
            .manifestShortcuts.single { it.id == "arris_add_lyrics" }
        assertTrue(shortcut.isEnabled)
        assertEquals(app.packageName, shortcut.intent?.component?.packageName)
        assertEquals(WidgetPinActivity::class.java.name, shortcut.intent?.component?.className)
    }

    @Test fun captureNativeWidgetGallery() {
        val night = app.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
        val sea = song.copy(title = "潮汐", artist = "岛屿电台", artwork = seaCover(),
            accent = 0xFF8E8CC4.toInt(), positionMs = 22_111, durationMs = 169_000,
            cue = WidgetCue("听海把月光推向岸边", sungEnd = 2, activeEnd = 3, timed = true))
        val result = CountDownLatch(1)
        var status = PixelCopy.ERROR_UNKNOWN
        lateinit var bitmap: Bitmap
        ActivityScenario.launch(ComponentActivity::class.java).use { scenario ->
            scenario.onActivity { activity ->
                fun px(dp: Int) = (app.resources.displayMetrics.density * dp).roundToInt()
                val board = FrameLayout(activity)
                board.setBackgroundColor(if (night) 0xFF080F18.toInt() else 0xFFCED9D9.toInt())
                fun add(x: Int, y: Int, w: Int, h: Int, state: WidgetSnapshot) {
                    val view = render(activity, WidgetFrame(w, h), state)
                    board.addView(view, FrameLayout.LayoutParams(px(w), px(h)).apply {
                        leftMargin = px(x)
                        topMargin = px(y)
                    })
                }
                add(16, 16, 356, 208, song)
                add(16, 238, 356, 126, sea)
                add(16, 378, 356, 66, song)
                add(16, 458, 156, 152, sea.copy(isPlaying = false, showPause = false))
                add(186, 458, 186, 68, song)
                add(186, 540, 186, 70, WidgetSnapshot.empty())
                add(16, 624, 110, 60, song.copy(cue = null))
                add(139, 624, 110, 60, sea.copy(cue = null))
                add(262, 624, 110, 60, song)
                activity.setContentView(board, FrameLayout.LayoutParams(px(388), px(700)))
                board.postOnAnimation {
                    board.postOnAnimation {
                        val offset = IntArray(2)
                        board.getLocationInWindow(offset)
                        val bounds = Rect(0, 0, board.width, board.height).apply { offset(offset[0], offset[1]) }
                        bitmap = Bitmap.createBitmap(bounds.width(), bounds.height(), Bitmap.Config.ARGB_8888)
                        PixelCopy.request(activity.window, bounds, bitmap, {
                            status = it
                            result.countDown()
                        }, Handler(Looper.getMainLooper()))
                    }
                }
            }
            assertTrue(result.await(12, TimeUnit.SECONDS))
            assertEquals(PixelCopy.SUCCESS, status)
            val dir = File(app.getExternalFilesDir(null), "widget-review").apply { mkdirs() }
            val name = if (night) "gallery-night" else "gallery"
            File(dir, "$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
        }
    }
}
