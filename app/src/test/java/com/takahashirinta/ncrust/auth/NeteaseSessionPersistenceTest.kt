/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.auth

import android.content.Context
import android.content.ContextWrapper
import android.content.SharedPreferences
import com.takahashirinta.ncrust.account.SessionMonitor
import com.takahashirinta.ncrust.account.SessionState
import com.takahashirinta.ncrust.network.NeteaseSessionInterceptor
import com.takahashirinta.ncrust.testsupport.MemoryPrefs
import com.takahashirinta.ncrust.ui.screen.acceptsAccountProfile
import okhttp3.OkHttpClient
import okhttp3.Protocol
import okhttp3.Request
import okhttp3.Response
import okhttp3.ResponseBody.Companion.toResponseBody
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

    // Stop before the transport. These exercise the real interceptor without any network or account.
    private fun exchange(
        url: String,
        vararg returned: String,
        login: NeteaseSessionSnapshot? = CookieManager.snapshot(),
        http: Int = 200,
    ): Request {
        val client = OkHttpClient.Builder().addInterceptor(NeteaseSessionInterceptor).addInterceptor { chain ->
            Response.Builder().request(chain.request()).protocol(Protocol.HTTP_1_1)
                .code(http).message("fixture").body("{}".toResponseBody())
                .apply { returned.forEach { addHeader("Set-Cookie", it) } }.build()
        }.build()
        val request = Request.Builder().url(url)
            .tag(NeteaseSessionSnapshot::class.java, login)
            .header("Cookie", login?.cookie.orEmpty())
            .build()
        return client.newCall(request).execute().use { it.request }
    }

    @Test fun rotationIsPersistedWithoutSwitchingLoginsOrDelayingExplicitRefresh() {
        assertTrue(CookieManager.commitRefresh(context, CookieManager.snapshot(), fixture, 12345L))
        val before = CookieManager.snapshot()
        val search = exchange("https://music.163.com/api/search/get",
            "NMTID=rotated; Path=/", "MUSIC_U=next; Secure; HttpOnly", "__csrf=two", "keep=overwritten")
        val sent = NeteaseCookie.parse(search.header("Cookie"))
        assertFalse("NMTID" in sent)
        assertEquals("fixture", sent["MUSIC_U"])
        val next = CookieManager.snapshot()
        assertEquals(before.loginGeneration, next.loginGeneration)
        assertTrue(next.revision > before.revision)
        assertEquals(12345L, CookieManager.lastRefreshedAt(context))
        val expected = mapOf("MUSIC_U" to "next", "__csrf" to "two", "NMTID" to "rotated", "keep" to "yes")
        assertEquals(expected, NeteaseCookie.parse(next.cookie))
        val account = exchange("https://interface.music.163.com/eapi/w/nuser/account/get",
            "NMTID=rotated", "MUSIC_U=; Max-Age=0", "__csrf=wrong; Max-Age=0")
        assertEquals(expected, NeteaseCookie.parse(account.header("Cookie")))
        assertSame(next, CookieManager.snapshot())
        app.set(CookieManager, null)
        assertEquals(expected, NeteaseCookie.parse(CookieManager.getCookie(context)))
    }

    @Test fun rejectsUntrustedOriginsOverridesAndErrors() {
        val before = CookieManager.snapshot()
        for (origin in listOf("https://badmusic.163.com", "https://music.163.com.invalid", "http://music.163.com")) {
            assertNull(exchange(origin, "MUSIC_U=untrusted").header("Cookie"))
        }
        exchange("https://interfacepc.music.163.com/eapi/login/qrcode/client/login", "MUSIC_U=other", login = null)
        exchange("https://music.163.com/api/search/get", "MUSIC_U=error", http = 500)
        exchange("https://music.163.com/api/search/get", "MUSIC_U=other; Domain=invalid.com")
        assertSame(before, CookieManager.snapshot())
    }

    @Test fun lateResponsesCannotUndoRotationLogoutOrNewLogin() {
        val old = CookieManager.snapshot()
        val url = "https://interface3.music.163.com/eapi/song/enhance/player/url/v1"
        exchange(url, "MUSIC_U=fresh")
        exchange(url, "MUSIC_U=stale", login = old)
        assertEquals("fresh", NeteaseCookie.parse(CookieManager.snapshot().cookie)["MUSIC_U"])
        CookieManager.clearCookie(context)
        exchange(url, "MUSIC_U=late", "NMTID=late", login = old)
        assertNull(CookieManager.getCookie(context))
        CookieManager.saveCookie(context, fixture)
        exchange(url, "__csrf=stale", login = old)
        assertEquals(fixture, CookieManager.getCookie(context))
    }

    @Test fun deviceCookieDoesNotLogInAnAnonymousSession() {
        CookieManager.clearCookie(context)
        exchange("https://music.163.com/api/search/get", "NMTID=device", "MUSIC_U=unexpected", "__csrf=value")
        assertEquals("NMTID=device", CookieManager.getCookie(context))
        assertFalse(CookieManager.hasCookie(context))
        assertNull(exchange("https://music.163.com/api/search/get").header("Cookie"))
    }

    @Test fun aProfileResponseThatRotatesItsOwnTicketNeedsNoReload() {
        val url = "https://interface.music.163.com/eapi/w/nuser/account/get"
        repeat(3) { n ->
            val login = CookieManager.snapshot()
            exchange(url, "NMTID=device-$n", "MUSIC_U=ticket-$n", "__csrf=csrf-$n")
            assertFalse(CookieManager.isCurrent(login))
            assertTrue("A valid profile is still for this login", acceptsAccountProfile(login, 123L))
            assertFalse("A stale rejection cannot hide the new ticket", acceptsAccountProfile(login, 0L))
        }
    }

    @Test fun lateProfileCannotAppearAfterLogoutOrEvenAnIdenticalRelogin() {
        val login = CookieManager.snapshot()
        assertTrue(acceptsAccountProfile(login, 0L))
        CookieManager.clearCookie(context)
        assertFalse(acceptsAccountProfile(login, 123L))
        CookieManager.saveCookie(context, fixture)
        assertFalse(acceptsAccountProfile(login, 123L))
        assertFalse(acceptsAccountProfile(login, 0L))
    }
}
