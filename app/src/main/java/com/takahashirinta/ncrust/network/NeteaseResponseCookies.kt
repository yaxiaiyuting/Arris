/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

import okhttp3.Cookie
import okhttp3.HttpUrl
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
