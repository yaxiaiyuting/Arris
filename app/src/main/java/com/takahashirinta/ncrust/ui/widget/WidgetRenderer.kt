/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * Render inside the launcher with standard RemoteViews controls.
 */
package com.takahashirinta.ncrust.ui.widget

import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.graphics.Typeface
import android.os.Build
import android.text.SpannableString
import android.text.Spanned
import android.text.TextPaint
import android.text.style.ForegroundColorSpan
import android.util.TypedValue.COMPLEX_UNIT_DIP
import android.view.View
import android.widget.RemoteViews
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.ui.i18n.WidgetStrings
import kotlin.math.roundToInt

/** Reuse the same explicit, immutable broadcast controls as the playback notification. */
internal object WidgetIntents {

    /** 整卡点击：request code 与通知栏那条刻意区分开（Intent 形状不同，避免互相覆盖）。 */
    private const val REQ_OPEN_APP = 0x4E43

    fun openApp(context: Context): PendingIntent {
        val intent = Intent(context, MainActivity::class.java).apply {
            // 与桌面图标同形状：已经在栈里就把它带到前台，而不是再开一个 MainActivity。
            action = Intent.ACTION_MAIN
            addCategory(Intent.CATEGORY_LAUNCHER)
            flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }
        return PendingIntent.getActivity(
            context,
            REQ_OPEN_APP,
            intent,
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
    }

    fun service(context: Context, action: String): PendingIntent {
        val intent = Intent(context, com.takahashirinta.ncrust.player.PlaybackActionReceiver::class.java).apply {
            putExtra("action", action)
        }
        return PendingIntent.getBroadcast(
            context,
            action.hashCode(),
            intent,
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
    }
}

internal object WidgetRenderer {
    fun layoutResFor(frame: WidgetFrame): Int = when {
        frame.square -> R.layout.widget_player_square
        frame.size == WidgetSize.SMALL -> R.layout.widget_player_small
        frame.size == WidgetSize.MEDIUM -> R.layout.widget_player_medium
        frame.spacious -> R.layout.widget_player_spacious
        else -> R.layout.widget_player_large
    }

    fun build(
        context: Context,
        frame: WidgetFrame,
        snapshot: WidgetSnapshot,
        strings: WidgetStrings,
    ): RemoteViews {
        val empty = !snapshot.hasContent
        val layout = if (empty) R.layout.widget_player_empty else layoutResFor(frame)
        val rv = RemoteViews(context.packageName, layout)
        val large = !empty && frame.size == WidgetSize.LARGE
        val caps = WidgetLayoutSpec.capabilitiesFor(frame.size)
        val metrics = context.resources.displayMetrics
        val scale = textScale(context, frame)
        val thin = frame.height < 54 || frame.width < 144
        val narrowStrip = !empty && frame.lyricsReplaceCover && frame.width < 120
        val fixedCover = Build.VERSION.SDK_INT < 31
        val inset = when {
            large && frame.spacious -> 16
            large -> if (frame.width < 296) 10 else 14
            narrowStrip && fixedCover -> 2
            thin -> 5
            else -> 10
        }
        val vertical = when {
            !empty && frame.square -> ((frame.height - 90) / 5).coerceIn(5, 9)
            !large -> 0
            frame.spacious -> ((frame.height - if (frame.secondLine) 171 else 141) / 2).coerceIn(6, 20)
            else -> ((frame.height - 107) / 3).coerceIn(3, 12)
        }
        fun dp(value: Int) = (value * metrics.density).roundToInt()
        rv.setViewPadding(R.id.widget_content, dp(inset), dp(vertical),
            dp((inset - 3).coerceAtLeast(2)), dp(vertical))
        if (fixedCover && !empty && frame.size == WidgetSize.SMALL && !frame.square) {
            // Android 10/11 cannot resize the 34dp cover. Restore both gaps on widening.
            rv.setViewPadding(R.id.widget_strip_text, dp(if (narrowStrip) 2 else 6), 0,
                dp(if (narrowStrip) 0 else 3), 0)
        }
        if (Build.VERSION.SDK_INT >= 31) {
            val night = context.resources.configuration.uiMode and android.content.res.Configuration.UI_MODE_NIGHT_MASK
            val dark = large || night == android.content.res.Configuration.UI_MODE_NIGHT_YES
            rv.setImageViewBitmap(R.id.widget_accent, WidgetBackground.image(frame, snapshot.accent, dark))
            // A launcher can reinflate night XML around a cached daytime bitmap while
            // playback is paused. Keep its ink paired with that bitmap until the next full render.
            if (!large) {
                val ink = context.getColor(R.color.widget_ink)
                val muted = context.getColor(R.color.widget_muted)
                if (empty) {
                    rv.setTextColor(R.id.widget_empty_text, ink)
                    rv.setTextColor(R.id.widget_empty_hint, muted)
                    rv.setInt(R.id.widget_empty_wave, "setColorFilter", ink)
                } else {
                    rv.setTextColor(R.id.widget_title, ink)
                    if (caps.showArtist) rv.setTextColor(R.id.widget_artist, muted)
                    if (caps.showTransport) {
                        rv.setInt(R.id.widget_prev, "setColorFilter", ink)
                        rv.setInt(R.id.widget_next, "setColorFilter", ink)
                    }
                }
            }
        }
        rv.setOnClickPendingIntent(R.id.widget_root, WidgetIntents.openApp(context))
        rv.setContentDescription(R.id.widget_root, strings.widgetOpenApp)

        if (Build.VERSION.SDK_INT >= 31) {
            fun resize(id: Int, width: Int, height: Int = width) {
                rv.setViewLayoutWidth(id, width.toFloat(), COMPLEX_UNIT_DIP)
                rv.setViewLayoutHeight(id, height.toFloat(), COMPLEX_UNIT_DIP)
            }
            if (empty || (!large && !frame.square)) {
                // Keep two full-width glyphs (34dp) beside the 36dp key, 7dp insets and 9dp gaps.
                val cover = when {
                    narrowStrip -> (frame.width - 86).coerceIn(24, 32)
                    thin -> 32
                    else -> (frame.height - 16).coerceIn(36, if (empty) 64 else 48)
                }
                resize(R.id.widget_cover, cover)
            } else {
                val cover = when {
                    frame.square -> minOf(frame.width - 38, frame.height - 2 * vertical - 61).coerceIn(35, 102)
                    frame.spacious -> 60
                    else -> (frame.height - 2 * vertical - 44).coerceIn(48, 64)
                }
                resize(R.id.widget_cover_box, cover + 12, cover)
            }
            // A launcher can reapply the same layout after a resize. Explicitly undo
            // the larger tap targets when the strip shrinks to one narrow row.
            if (!empty && (frame.spacious || frame.size == WidgetSize.MEDIUM)) {
                val roomy = frame.width >= 300 && frame.height >= 54
                resize(R.id.widget_play, if (roomy) 44 else if (large) 40 else 36)
                val side = if (roomy) 46 else 40
                val height = if (roomy || large) 48 else 40
                resize(R.id.widget_prev, side, height)
                resize(R.id.widget_next, side, height)
            }
        }
        if (empty) {
            rv.setTextViewText(R.id.widget_empty_text, strings.widgetEmpty)
            rv.setTextViewText(R.id.widget_empty_hint, strings.widgetOpenApp)
            rv.setTextViewTextSize(R.id.widget_empty_hint, COMPLEX_UNIT_DIP, 11 * scale)
            rv.visible(R.id.widget_empty_hint, frame.width >= 170 && frame.height >= 52)
            rv.visible(R.id.widget_empty_wave, frame.width >= 290)
            rv.setTextViewTextSize(R.id.widget_empty_text, COMPLEX_UNIT_DIP, (if (thin) 12 else 15) * scale)
            return rv
        }

        val title = WidgetTextFormat.titleOrFallback(snapshot.title, strings.widgetUnknownTitle)
        rv.setTextViewText(R.id.widget_title, title)
        val titleSize = when {
            frame.spacious -> 18
            large && frame.height < 118 -> 14
            large -> 15
            frame.size == WidgetSize.MEDIUM -> 14
            else -> 13
        }
        rv.setTextViewTextSize(R.id.widget_title, COMPLEX_UNIT_DIP, titleSize * scale)
        if (caps.showArtist) {
            rv.setTextViewText(R.id.widget_artist, WidgetTextFormat.artistOrFallback(snapshot.artist, strings.widgetUnknownArtist))
            val artistSize = if (large && frame.height >= 118) 12 else 11
            rv.setTextViewTextSize(R.id.widget_artist, COMPLEX_UNIT_DIP, artistSize * scale)
        }
        // A launcher can reuse the strip that hid its cover before it was widened.
        if (frame.size == WidgetSize.SMALL && !frame.square && !frame.lyricsReplaceCover) {
            rv.visible(R.id.widget_cover, true)
        }
        if (snapshot.artwork == null) rv.setImageViewResource(R.id.widget_cover, R.drawable.widget_sleeve)
        else rv.setImageViewBitmap(R.id.widget_cover, snapshot.artwork)

        val pause = snapshot.showPause
        rv.setImageViewResource(R.id.widget_play, if (pause) R.drawable.widget_ic_pause else R.drawable.widget_ic_play)
        rv.setContentDescription(R.id.widget_play, if (pause) strings.widgetPause else strings.widgetPlay)
        rv.setOnClickPendingIntent(R.id.widget_play, WidgetIntents.service(context, if (pause) "pause" else "resume"))
        if (caps.showTransport) {
            rv.setContentDescription(R.id.widget_prev, strings.widgetPrevious)
            rv.setOnClickPendingIntent(R.id.widget_prev, WidgetIntents.service(context, "previous"))
            rv.setContentDescription(R.id.widget_next, strings.widgetNext)
            rv.setOnClickPendingIntent(R.id.widget_next, WidgetIntents.service(context, "next"))
        }
        if (large) {
            val known = snapshot.durationMs > 0L
            rv.visible(R.id.widget_progress_row, known)
            rv.visible(R.id.widget_wave, !known)
            if (known) {
                rv.setTextViewText(R.id.widget_duration, WidgetTextFormat.formatTime(snapshot.durationMs))
                val timerSize = 11 * scale.coerceAtMost(if (frame.width < 300) 1.05f else 1.25f)
                rv.setTextViewTextSize(R.id.widget_elapsed, COMPLEX_UNIT_DIP, timerSize)
                rv.setTextViewTextSize(R.id.widget_duration, COMPLEX_UNIT_DIP, timerSize)
            }
            if (frame.secondLine) rv.setTextViewTextSize(R.id.widget_next_line, COMPLEX_UNIT_DIP, 13 * scale)
        }
        val size = lyricSize(frame) * scale
        for (id in intArrayOf(R.id.widget_lyric, R.id.widget_light_a, R.id.widget_light_b)) {
            rv.setTextViewTextSize(id, COMPLEX_UNIT_DIP, size)
            rv.setTextColor(id, context.getColor(if (large) R.color.widget_cream else R.color.widget_ink))
        }
        rv.bindChanges(context, frame, snapshot, lyrics = true, progress = true, slot = 0)
        return rv
    }

    /** Launcher merges this into its last full view. Never include an image or a pending intent here. */
    fun changes(
        context: Context, frame: WidgetFrame, snapshot: WidgetSnapshot,
        lyrics: Boolean, progress: Boolean, slot: Int = 0,
    ): RemoteViews = RemoteViews(context.packageName, layoutResFor(frame)).apply {
        bindChanges(context, frame, snapshot, lyrics, progress, slot)
    }

    private fun RemoteViews.bindChanges(
        context: Context, frame: WidgetFrame, snapshot: WidgetSnapshot,
        lyrics: Boolean, progress: Boolean, slot: Int,
    ) {
        if (progress && frame.size == WidgetSize.LARGE) {
            WidgetProgressSpec.values(snapshot.positionMs, snapshot.durationMs)?.let {
                setProgressBar(R.id.widget_progress, it.max, it.progress, false)
                setTextViewText(R.id.widget_elapsed, WidgetTextFormat.formatTime(snapshot.positionMs))
            }
        }
        if (!lyrics) return
        val cue = snapshot.cue
        val fade = cue?.soft == true && snapshot.isPlaying && android.animation.ValueAnimator.areAnimatorsEnabled()
        val label = cue?.let {
            WidgetLyricText.style(context, it, frame, lyricSize(frame) * textScale(context, frame), fade)
        }
        setTextViewText(R.id.widget_lyric, label?.base ?: "")
        visible(R.id.widget_lyric_line, cue != null)
        visible(R.id.widget_lyric, cue != null)
        visible(R.id.widget_glow, fade)
        if (fade) {
            // Only the illuminated word changes opacity. The line below stays readable even
            // if an OEM disables view animations, pauses the launcher, or skips a frame.
            setTextViewText(if (slot == 0) R.id.widget_light_a else R.id.widget_light_b, label?.light ?: "")
            setInt(R.id.widget_glow, "setDisplayedChild", slot)
        }
        if (frame.size == WidgetSize.MEDIUM) visible(R.id.widget_artist, cue == null)
        if (frame.lyricsReplaceCover) {
            visible(R.id.widget_cover, cue == null)
        }
        if (frame.size == WidgetSize.LARGE) {
            if (frame.spacious) {
                visible(R.id.widget_interlude, cue == null && snapshot.durationMs > 0L)
                val next = cue?.next?.takeIf { frame.secondLine }
                setTextViewText(R.id.widget_next_line, next?.lyricExcerpt().orEmpty())
                visible(R.id.widget_next_line, next != null)
            }
        }
    }

    private fun RemoteViews.visible(id: Int, show: Boolean) =
        setViewVisibility(id, if (show) View.VISIBLE else View.GONE)

    private fun lyricSize(frame: WidgetFrame): Int = when {
        frame.spacious -> 18
        frame.square -> if (frame.height >= 130) 13 else 11
        frame.size != WidgetSize.LARGE -> if (frame.height >= 60) 12 else 11
        frame.height < 118 -> 14
        else -> 15
    }

    // Fixed-height rows must still fit on a one-cell host with large accessibility fonts.
    private fun textScale(context: Context, frame: WidgetFrame): Float {
        val limit = when {
            frame.spacious && frame.height >= 224 -> 1.4f
            frame.spacious -> 1.2f
            frame.size == WidgetSize.LARGE -> ((frame.height - 2) / 114f).coerceIn(1f, 1.25f)
            frame.square && frame.height < 130 -> 1.1f
            frame.height >= 54 -> 1.25f
            else -> 1.08f
        }
        return context.resources.configuration.fontScale.coerceIn(.85f, limit)
    }
}

private fun String.lyricExcerpt(start: Int = 0): String {
    var limit = minOf(length, start + 180)
    if (limit < length && this[limit].isLowSurrogate()) limit--
    return substring(start, limit)
}

/** Supported framework spans survive the RemoteViews parcel, unlike a custom text renderer. */
internal object WidgetLyricText {
    data class Label(val base: CharSequence, val light: CharSequence? = null)

    fun style(context: Context, cue: WidgetCue, frame: WidgetFrame, textDp: Float, fade: Boolean): Label {
        if (!cue.timed) return Label(cue.text.lyricExcerpt())
        val large = frame.size == WidgetSize.LARGE
        val available = when {
            frame.spacious -> frame.width - 36
            large -> frame.width - 114
            frame.square -> frame.width - 20
            frame.size == WidgetSize.SMALL -> frame.width - when {
                frame.lyricsReplaceCover -> 52
                frame.height < 54 -> 86
                else -> 111
            }
            else -> frame.width - if (frame.width >= 300 && frame.height >= 54) 214 else 198
        }
        val width = available.coerceAtLeast(32).toFloat()
        val paint = TextPaint().apply {
            textSize = textDp
            typeface = Typeface.DEFAULT_BOLD
        }
        val text = cue.text
        val end = cue.activeEnd.coerceIn(0, text.length)
        // Page by phrase on a narrow launcher. A sliding one-character window would move
        // every glyph under the outgoing light on each beat.
        var start = 0
        if (end > 0 && paint.measureText(text, 0, end) > width - textDp) {
            val capacity = (width - textDp * 1.2f).coerceAtLeast(textDp)
            while (start < end) {
                val count = paint.breakText(text, start, end, true, capacity, null)
                if (start + count >= end) break
                var boundary = start + count
                if (boundary > start && text[boundary].isLowSurrogate()) boundary--
                if (boundary <= start) boundary = start + Character.charCount(text.codePointAt(start))
                start = minOf(boundary, cue.sungEnd.coerceIn(0, end))
                if (start == cue.sungEnd || count == 0) break
            }
        }
        if (start in 1 until text.length && text[start].isLowSurrogate()) start--
        val sub = text.lyricExcerpt(start)
        val base = SpannableString(sub)
        val light = if (fade) SpannableString(sub) else null
        fun span(from: Int, to: Int, color: Int, lit: Int = android.graphics.Color.TRANSPARENT) {
            val left = (from - start).coerceIn(0, base.length)
            val right = (to - start).coerceIn(0, base.length)
            if (right <= left) return
            base.setSpan(ForegroundColorSpan(context.getColor(color)), left, right, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
            light?.setSpan(ForegroundColorSpan(lit), left, right, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
        val active = if (large) R.color.widget_sun else R.color.widget_word
        val pending = if (large) R.color.widget_pending else R.color.widget_pending_ink
        span(start, cue.sungEnd, if (large) R.color.widget_mint else R.color.widget_ink)
        span(cue.sungEnd, end, if (fade) pending else active, context.getColor(active))
        span(end, text.length, if (large) R.color.widget_mist else R.color.widget_muted)
        return Label(base, light)
    }
}
