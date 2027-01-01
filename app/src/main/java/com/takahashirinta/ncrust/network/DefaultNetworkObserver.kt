/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.os.Build
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.flow.distinctUntilChanged

internal data class PlaybackNetworkRoute(val id: Long?, val online: Boolean, val capabilities: Int = 0) {
    val usesWifi: Boolean get() = capabilities and (1 shl NetworkCapabilities.TRANSPORT_WIFI) != 0

    fun isSameDefaultRoute(other: PlaybackNetworkRoute): Boolean =
        id == other.id && online == other.online && usesWifi == other.usesWifi
}

/** Observe the default route only. An old Wi-Fi onLost must not erase the new mobile route. */
internal class DefaultNetworkObserver(context: Context) {
    @Volatile var observing = false
        private set
    private val cm = context.getSystemService(ConnectivityManager::class.java)

    fun snapshot(): PlaybackNetworkRoute = try {
        val network = cm?.activeNetwork
        val caps = network?.let { cm?.getNetworkCapabilities(it) }
        route(network, caps)
    } catch (_: Exception) { PlaybackNetworkRoute(null, true) }

    private fun route(network: Network?, caps: NetworkCapabilities?): PlaybackNetworkRoute {
        // Validation is a change signal, never a hard online gate (some ROM probes fail).
        val signature = listOf(NetworkCapabilities.TRANSPORT_WIFI, NetworkCapabilities.TRANSPORT_CELLULAR,
            NetworkCapabilities.TRANSPORT_ETHERNET, NetworkCapabilities.TRANSPORT_VPN)
            .fold(0) { mask, transport -> if (caps?.hasTransport(transport) == true) mask or (1 shl transport) else mask } or
            (if (caps?.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED) == true) 1 shl 16 else 0)
        return PlaybackNetworkRoute(network?.networkHandle,
            caps?.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET) == true, signature)
    }

    @OptIn(kotlinx.coroutines.ExperimentalCoroutinesApi::class)
    fun changes() = callbackFlow {
        val state = DefaultRouteState(waitForBlocked = Build.VERSION.SDK_INT >= 29)
        fun publish(route: PlaybackNetworkRoute?) {
            if (route != null) trySend(route)
        }
        val callback = object : ConnectivityManager.NetworkCallback() {
            override fun onAvailable(network: Network) {
                synchronized(state) { state.available(network.networkHandle) }
                // Before O an initial capabilities callback is not guaranteed.
                if (Build.VERSION.SDK_INT < 26) {
                    val caps = runCatching { cm?.getNetworkCapabilities(network) }.getOrNull()
                    synchronized(state) { publish(state.capabilities(route(network, caps))) }
                }
            }

            override fun onCapabilitiesChanged(network: Network, caps: NetworkCapabilities) {
                synchronized(state) { publish(state.capabilities(route(network, caps))) }
            }

            override fun onBlockedStatusChanged(network: Network, blocked: Boolean) {
                synchronized(state) { publish(state.blocked(network.networkHandle, blocked)) }
            }

            override fun onLost(network: Network) {
                synchronized(state) { publish(state.lost(network.networkHandle)) }
            }
        }
        val registered = try { cm?.registerDefaultNetworkCallback(callback); cm != null }
            catch (_: Exception) { false }
        observing = registered
        val initial = snapshot()
        synchronized(state) { publish(state.initial(initial)) }
        awaitClose {
            observing = false
            if (registered) runCatching { cm?.unregisterNetworkCallback(callback) }
        }
    }.distinctUntilChanged()
}
