/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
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
        val offline = PlaybackNetworkRoute(null, false)
        val stateLock = Any()
        var hasCallbackRoute = false
        val callback = object : ConnectivityManager.NetworkCallback() {
            private var current: Network? = null
            private var candidate: PlaybackNetworkRoute? = null
            private var blocked: Boolean? = null

            // Android supplies capabilities and block status after onAvailable on supported versions.
            override fun onAvailable(network: Network) {
                synchronized(stateLock) {
                    current = network
                    candidate = null
                    blocked = null
                }
            }

            override fun onCapabilitiesChanged(network: Network, caps: NetworkCapabilities) {
                synchronized(stateLock) {
                    if (network != current) return
                    candidate = route(network, caps)
                    publishCandidate()
                }
            }

            override fun onBlockedStatusChanged(network: Network, blocked: Boolean) {
                synchronized(stateLock) {
                    if (network != current) return
                    this.blocked = blocked
                    publishCandidate()
                }
            }

            override fun onLost(network: Network) {
                synchronized(stateLock) {
                    if (network != current) return
                    current = null
                    candidate = null
                    blocked = null
                    hasCallbackRoute = true
                    trySend(offline)
                }
            }

            private fun publishCandidate() {
                val route = candidate ?: return
                val isBlocked = blocked ?: return
                hasCallbackRoute = true
                // Preserve the identity of a default network when the app's access is blocked.
                trySend(if (isBlocked) route.copy(online = false) else route)
            }
        }
        val registered = try { cm?.registerDefaultNetworkCallback(callback); cm != null }
            catch (_: Exception) { false }
        val initial = snapshot()
        synchronized(stateLock) { if (!hasCallbackRoute) trySend(initial) }
        awaitClose { if (registered) runCatching { cm?.unregisterNetworkCallback(callback) } }
    }.distinctUntilChanged()
}
