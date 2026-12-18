/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.auth

import android.content.Context
import android.content.ContextWrapper
import android.content.SharedPreferences
import com.takahashirinta.ncrust.account.SessionMonitor
import com.takahashirinta.ncrust.account.SessionState
import com.takahashirinta.ncrust.testsupport.MemoryPrefs
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test

class NeteaseSessionPersistenceTest {
    private val context = object : ContextWrapper(null) {
        private val stores = mutableMapOf<String, MemoryPrefs>()
        override fun getApplicationContext(): Context = this
        override fun getSharedPreferences(name: String, mode: Int): SharedPreferences =
            stores.getOrPut(name) { MemoryPrefs() }
    }
    private val app = CookieManager.javaClass.getDeclaredField("app").apply { isAccessible = true }
    private val fixture = "MUSIC_U=fixture; __csrf=one; NMTID=device; keep=yes"

    @Before fun init() {
        app.set(CookieManager, null)
        CookieManager.saveCookie(context, fixture)
    }

    @After fun reset() {
        CookieManager.clearCookie(context)
        SessionMonitor.onLoggedOut(context)
        app.set(CookieManager, null)
    }

    @Test fun rejectionRetainsCredentialUntilExplicitLogout() {
        val login = CookieManager.snapshot()
        SessionMonitor.markExpired(context, login)
        assertEquals(SessionState.Expired, SessionMonitor.state.value)
        assertSame(login, CookieManager.snapshot())
        app.set(CookieManager, null)
        assertEquals(fixture, CookieManager.getCookie(context))
        CookieManager.clearCookie(context)
        SessionMonitor.onLoggedOut(context)
        SessionMonitor.markExpired(context, login)
        assertEquals(SessionState.LoggedOut, SessionMonitor.state.value)
        assertNull(CookieManager.getCookie(context))
    }

    @Test fun oldRejectionCannotExpireAnIdenticalNewLogin() {
        val login = CookieManager.snapshot()
        CookieManager.clearCookie(context)
        SessionMonitor.onLoggedOut(context)
        CookieManager.saveCookie(context, fixture)
        SessionMonitor.markExpired(context, login)
        assertNotEquals(SessionState.Expired, SessionMonitor.state.value)
        assertTrue(CookieManager.hasCookie(context))
    }
}
