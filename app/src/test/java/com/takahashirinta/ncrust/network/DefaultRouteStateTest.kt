package com.takahashirinta.ncrust.network

import org.junit.Assert.*
import org.junit.Test

class DefaultRouteStateTest {
    private val wifi = PlaybackNetworkRoute(1, true, 2)
    private val mobile = PlaybackNetworkRoute(2, true, 1)

    @Test fun legacyDevicesNeverWaitForTheAndroid10Callback() {
        val state = DefaultRouteState(false)
        state.available(1)
        assertEquals(wifi, state.capabilities(wifi))
        assertNull(state.initial(mobile))
        state.available(2)
        assertEquals(mobile, state.capabilities(mobile))
        assertNull(state.lost(1))
        assertNull(state.capabilities(wifi))
        assertEquals(PlaybackNetworkRoute(null, false), state.lost(2))
        assertNull(state.capabilities(mobile))
    }

    @Test fun blockedStatusAndCapabilitiesCanArriveInEitherOrder() {
        val state = DefaultRouteState(true)
        state.available(1)
        assertNull(state.capabilities(wifi))
        assertEquals(wifi.copy(online = false), state.blocked(1, true))
        assertEquals(wifi, state.blocked(1, false))
        state.available(2)
        assertNull(state.blocked(2, false))
        assertNull(state.blocked(1, true))
        assertEquals(mobile, state.capabilities(mobile))
        assertEquals(mobile.copy(online = false), state.capabilities(mobile.copy(online = false)))
        assertNull(state.lost(1))
    }

    @Test fun lossBeforeFirstCapabilitiesWinsOverTheRegistrationSnapshot() {
        val state = DefaultRouteState(true)
        state.available(1)
        assertEquals(PlaybackNetworkRoute(null, false), state.lost(1))
        assertNull(state.initial(wifi))
        assertNull(state.blocked(1, false))
    }
}
