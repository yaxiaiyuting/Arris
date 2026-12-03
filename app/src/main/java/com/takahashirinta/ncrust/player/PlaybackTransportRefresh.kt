/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import com.takahashirinta.ncrust.network.AppHttp
import com.takahashirinta.ncrust.network.DefaultNetworkObserver
import com.takahashirinta.ncrust.network.PlaybackNetworkRoute
import com.takahashirinta.ncrust.network.RetrofitClient
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/** The service and phone share transport state, even when the service runs alone. */
internal object PlaybackTransportRefresh {
    private val lock = Any()

    @Volatile
    private var preparedRoute: PlaybackNetworkRoute? = null

    fun rememberInitialRoute(route: PlaybackNetworkRoute) {
        if (preparedRoute != null) return
        synchronized(lock) {
            if (preparedRoute == null) preparedRoute = route
        }
    }

    suspend fun refresh(routes: DefaultNetworkObserver) {
        if (routes.snapshot() == preparedRoute) return
        withContext(Dispatchers.IO) {
            synchronized(lock) {
                // A second observer may have prepared a newer default route while this one waited.
                val current = routes.snapshot()
                val previous = preparedRoute
                if (current == previous) return@synchronized
                if (current.online && previous != null) {
                    SongUrlFetcher.onNetworkRouteChanged()
                    AppHttp.evictIdleConnections()
                    RetrofitClient.evictIdleConnections()
                    MediaHttp.evictIdleConnections()
                }
                preparedRoute = current
            }
        }
    }
}
