/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.auth.NeteaseSessionSnapshot
import okhttp3.Cookie
import okhttp3.HttpUrl
import okhttp3.Interceptor
import okhttp3.Request
import okhttp3.Response

internal fun HttpUrl.isNeteaseMusic(): Boolean =
    isHttps && (host == "music.163.com" || host.endsWith(".music.163.com"))

/** Inspect the actual response origin. A redirect or an expired deletion cannot supply credentials. */
internal fun Response.neteaseCookiePairs(nowMs: Long = System.currentTimeMillis()): Map<String, String> {
    val url = request.url
    if (!url.isNeteaseMusic() || headers["Set-Cookie"] == null) return emptyMap()
    val values = linkedMapOf<String, String>()
    for (cookie in Cookie.parseAll(url, headers)) {
        if (cookie.domain != url.host && !url.host.endsWith("." + cookie.domain)) continue
        if (cookie.value.isNotBlank() && cookie.expiresAt > nowMs) values[cookie.name] = cookie.value
    }
    return values
}

/** Network interceptor so the host and cookie policy are checked again on every redirect. */
internal object NeteaseSessionInterceptor : Interceptor {
    private val devicePaths = setOf(
        "/eapi/login/qrcode/client/login",
        "/eapi/login/token/refresh",
        "/eapi/w/nuser/account/get",
    )

    private fun scopedRequest(request: Request): Request {
        if (!request.url.isNeteaseMusic()) {
            return request.newBuilder().removeHeader("Cookie").removeHeader("x-music-u")
                .removeHeader("X-antiCheatToken").build()
        }
        val cookie = request.header("Cookie") ?: return request
        if ("NMTID" !in cookie || request.url.encodedPath in devicePaths) return request
        val remaining = cookie.split(';').filterNot { it.substringBefore('=').trim() == "NMTID" }
            .joinToString(";") { it }.trim()
        return request.newBuilder().apply {
            if (remaining.isEmpty()) removeHeader("Cookie") else header("Cookie", remaining)
        }.build()
    }

    override fun intercept(chain: Interceptor.Chain): Response {
        val request = scopedRequest(chain.request())
        val response = chain.proceed(request)
        // Login, renewal and explicit cookie overrides have their own validation flow.
        val started = request.tag(NeteaseSessionSnapshot::class.java) ?: return response
        if (response.isSuccessful && request.url.isNeteaseMusic()) {
            CookieManager.mergeResponseCookies(started, response.neteaseCookiePairs())
        }
        return response
    }
}
