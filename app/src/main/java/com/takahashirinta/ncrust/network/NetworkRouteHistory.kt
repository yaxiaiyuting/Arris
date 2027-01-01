/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

/** Transport observations belong to the default route on which a call started. */
internal object NetworkRouteHistory {
    private val lock = Any()

    @Volatile
    var generation = 0L
        private set

    fun reset(clearRouteState: () -> Unit = {}) = synchronized(lock) {
        clearRouteState()
        StreamResetMemo.clear()
        generation++
    }

    fun <T : Any> updateIfCurrent(startGeneration: Long, update: () -> T): T? = synchronized(lock) {
        if (startGeneration == generation) update() else null
    }
}
