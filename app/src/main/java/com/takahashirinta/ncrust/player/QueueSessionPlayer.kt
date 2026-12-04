/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.net.Uri
import androidx.media3.common.ForwardingPlayer
import androidx.media3.common.ForwardingSimpleBasePlayer
import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import com.google.common.util.concurrent.Futures
import com.google.common.util.concurrent.ListenableFuture

/** Authorisation callbacks do not consume Player commands. Route navigation at execution time. */
@android.annotation.SuppressLint("UnsafeOptInUsageError")
internal class QueueSessionPlayer(
    private val player: Player,
    private val nextAction: () -> Unit,
    private val previousAction: () -> Unit,
    private val interruptAction: (paused: Boolean) -> Unit = {},
    private val resumeAction: () -> Boolean = { false },
    private val usesControllerQueue: () -> Boolean = { false },
    private val prepareDeferredSelection: () -> Boolean = { false },
    private val cancelDeferredSelection: () -> Unit = {},
) : ForwardingSimpleBasePlayer(object : ForwardingPlayer(player) {
    // ExoPlayer can transiently report loading while an ended timeline is being extended.
    // The session's immutable State accepts loading only in BUFFERING or READY.
    override fun isLoading(): Boolean = when (playbackState) {
        Player.STATE_IDLE, Player.STATE_ENDED -> false
        else -> super.isLoading()
    }
}) {
    companion object {
        private val deferredItem = MediaItem.Builder().build()
        val deferredSelection = listOf(deferredItem)
    }

    class DeferredAddition(
        val readyForReplacement: List<MediaItem>, val prepareReplacement: () -> Unit, val addAt: (Int) -> Unit,
    ) {
        fun asMediaItem(): MediaItem = MediaItem.Builder().setUri(Uri.EMPTY).setTag(this).build()
    }

    private val List<MediaItem>.deferredAddition: DeferredAddition?
        get() = singleOrNull()?.localConfiguration?.tag as? DeferredAddition

    override fun handleAddMediaItems(index: Int, mediaItems: List<MediaItem>): ListenableFuture<*> {
        val addition = mediaItems.deferredAddition ?: return super.handleAddMediaItems(index, mediaItems)
        addition.addAt(index)
        return Futures.immediateVoidFuture()
    }

    override fun handleReplaceMediaItems(fromIndex: Int, toIndex: Int, mediaItems: List<MediaItem>): ListenableFuture<*> {
        // Media3 also resolves replacements through onAddMediaItems.
        if (mediaItems.isEmpty()) cancelSelectionIfClearingQueue(fromIndex, toIndex)
        val addition = mediaItems.deferredAddition ?: return super.handleReplaceMediaItems(fromIndex, toIndex, mediaItems)
        if (addition.readyForReplacement.isEmpty()) return Futures.immediateVoidFuture()
        addition.prepareReplacement()
        return super.handleReplaceMediaItems(fromIndex, toIndex, addition.readyForReplacement)
    }

    override fun handleRemoveMediaItems(fromIndex: Int, toIndex: Int): ListenableFuture<*> {
        cancelSelectionIfClearingQueue(fromIndex, toIndex)
        return super.handleRemoveMediaItems(fromIndex, toIndex)
    }

    private fun cancelSelectionIfClearingQueue(fromIndex: Int, toIndex: Int) {
        if (fromIndex == 0 && toIndex >= player.mediaItemCount) cancelDeferredSelection()
    }

    override fun handleSetMediaItems(
        mediaItems: List<MediaItem>, startIndex: Int, startPositionMs: Long,
    ): ListenableFuture<*> {
        // Acknowledge the selection without replacing the timeline while its source is unavailable.
        if (mediaItems.singleOrNull() === deferredItem) return Futures.immediateVoidFuture()
        return super.handleSetMediaItems(mediaItems, startIndex, startPositionMs)
    }

    override fun handlePrepare(): ListenableFuture<*> {
        if (prepareDeferredSelection()) return Futures.immediateVoidFuture()
        return super.handlePrepare()
    }

    override fun handleSetPlayWhenReady(playWhenReady: Boolean): ListenableFuture<*> {
        if (playWhenReady && resumeAction()) return Futures.immediateVoidFuture()
        if (!playWhenReady) interruptAction(true)
        return super.handleSetPlayWhenReady(playWhenReady)
    }

    override fun handleStop(): ListenableFuture<*> {
        interruptAction(false)
        return super.handleStop()
    }

    override fun getState(): State {
        val state = super.getState()
        if (usesControllerQueue()) return state
        return state.buildUpon().setAvailableCommands(state.availableCommands.buildUpon()
            .add(Player.COMMAND_SEEK_TO_NEXT).add(Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM)
            .add(Player.COMMAND_SEEK_TO_PREVIOUS).add(Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM)
            .build()).build()
    }
    override fun handleSeek(mediaItemIndex: Int, positionMs: Long, seekCommand: Int): ListenableFuture<*> {
        // Legacy prepare-from-ID seeks to the default position when the old item has ended.
        if (seekCommand == Player.COMMAND_SEEK_TO_DEFAULT_POSITION && prepareDeferredSelection()) {
            return Futures.immediateVoidFuture()
        }
        if (usesControllerQueue()) return super.handleSeek(mediaItemIndex, positionMs, seekCommand)
        return when (MediaSessionMerge.route(seekCommand)) {
            MediaSessionMerge.Route.APP_NEXT -> { nextAction(); Futures.immediateVoidFuture() }
            MediaSessionMerge.Route.APP_PREVIOUS -> { previousAction(); Futures.immediateVoidFuture() }
            MediaSessionMerge.Route.MEDIA3_DEFAULT -> super.handleSeek(mediaItemIndex, positionMs, seekCommand)
        }
    }
}
