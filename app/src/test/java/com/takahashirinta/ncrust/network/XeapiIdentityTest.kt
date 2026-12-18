/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

import okhttp3.Request
import org.junit.Assert.*
import org.junit.Test

class XeapiIdentityTest {
    @Test fun publicKeyVersionHeadersAndCookieShareTheSameIdentity() {
        for (version in listOf("7.0", "12", "16")) {
            val identity = XeapiIdentity(version)
            val cookie = mutableMapOf("appver" to "old", "os" to "pc", "osver" to "old")
            val builder = Request.Builder().url("https://interface3.music.163.com/")
            identity.applyTo(builder, cookie)
            val request = builder.build()
            assertEquals(XeapiIdentity.APP_VERSION, cookie["appver"])
            assertEquals("android", cookie["os"])
            assertEquals(version, cookie["osver"])
            for ((name, value) in cookie) assertEquals(value, request.header("x-$name"))
            val ua = requireNotNull(request.header("User-Agent"))
            assertTrue(ua.startsWith("NeteaseMusic/${XeapiIdentity.APP_VERSION}."))
            assertTrue(ua.contains("Android $version)"))
        }
    }

    @Test fun vendorReleaseCannotInjectAnotherField() {
        val identity = XeapiIdentity("14; os=other\r\n")
        assertTrue(identity.osVersion.matches(Regex("[A-Za-z0-9._-]+")))
    }

    @Test fun rejectedLikeMustStillFallBack() {
        assertFalse(PlaylistApi.isLikeWriteAccepted(524))
        assertTrue(PlaylistApi.isLikeWriteAccepted(200))
        assertTrue(PlaylistApi.isLikeWriteAccepted(502))
    }
}
