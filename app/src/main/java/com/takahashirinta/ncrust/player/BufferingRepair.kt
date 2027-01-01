/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Job
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

/** A speculative replacement never owns playback. All state changes run on the main thread. */
internal class BufferingRepair(private val focusGraceMs: Long = 15_000L) {
    private val suppressed = MutableStateFlow(false)
    private var pending: Job? = null
    val active: Boolean get() = pending?.isActive == true
    var expiredDuringFocusLoss = false
        private set

    fun setTransientFocusLoss(lost: Boolean) {
        suppressed.value = lost
    }

    fun cancel() {
        pending?.cancel()
        pending = null
        expiredDuringFocusLoss = false
    }

    fun start(
        scope: CoroutineScope,
        lookup: suspend () -> SongUrlResult?,
        stillNeeded: () -> Boolean,
        replace: (SongUrlResult) -> Unit,
    ) {
        if (active || suppressed.value || !stillNeeded()) return
        expiredDuringFocusLoss = false
        val job = scope.launch(start = CoroutineStart.LAZY) {
            val result = lookup() ?: return@launch
            currentCoroutineContext().ensureActive()
            if (suppressed.value) {
                val released = withTimeoutOrNull(focusGraceMs) { suppressed.first { !it } }
                if (released == null) {
                    expiredDuringFocusLoss = true
                    return@launch
                }
            }
            if (!suppressed.value && stillNeeded()) replace(result)
        }
        pending = job
        job.start()
    }
}
