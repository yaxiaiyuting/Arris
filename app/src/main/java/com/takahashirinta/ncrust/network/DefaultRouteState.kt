/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

/**
 * Calls arrive under the observer's lock. Android 7 and 8 have no blocked-status
 * callback. Waiting for it on those devices would park playback indefinitely.
 */
internal class DefaultRouteState(private val waitForBlocked: Boolean) {
    private var current: Long? = null
    private var candidate: PlaybackNetworkRoute? = null
    private var blocked: Boolean? = null
    private var receivedCallback = false

    fun initial(route: PlaybackNetworkRoute): PlaybackNetworkRoute? {
        if (receivedCallback) return null
        current = route.id
        candidate = route
        return route
    }

    fun available(id: Long) {
        receivedCallback = true
        current = id
        candidate = null
        blocked = if (waitForBlocked) null else false
    }

    fun capabilities(route: PlaybackNetworkRoute): PlaybackNetworkRoute? {
        if (route.id != current || current == null) return null
        candidate = route
        return status()
    }

    fun blocked(id: Long, value: Boolean): PlaybackNetworkRoute? {
        if (id != current) return null
        blocked = value
        return status()
    }

    fun lost(id: Long): PlaybackNetworkRoute? {
        if (id != current) return null
        current = null
        candidate = null
        blocked = null
        return PlaybackNetworkRoute(null, false)
    }

    private fun status(): PlaybackNetworkRoute? {
        val route = candidate ?: return null
        return when (blocked) {
            null -> null
            true -> route.copy(online = false)
            false -> route
        }
    }
}
