/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.network

import android.os.Build
import okhttp3.Request

/** One version for the public key request, Android UA, headers and device cookie. */
internal class XeapiIdentity(release: String) {
    companion object {
        const val APP_VERSION = "9.5.61"
        const val OS = "android"
        val current by lazy { XeapiIdentity(Build.VERSION.RELEASE.orEmpty()) }
    }

    // Do not let a vendor-specific release string create another Cookie or header.
    val osVersion = release.filter { it in '0'..'9' || it in 'a'..'z' || it in 'A'..'Z' || it in "._-" }
        .ifEmpty { "unknown" }
    val userAgent = "NeteaseMusic/$APP_VERSION.260802021928(9005061);Dalvik/2.1.0 (Linux; U; Android $osVersion)"

    fun applyTo(builder: Request.Builder, cookies: MutableMap<String, String>) {
        cookies["os"] = OS
        cookies["osver"] = osVersion
        cookies["appver"] = APP_VERSION
        builder.header("User-Agent", userAgent)
            .header("x-os", OS)
            .header("x-osver", osVersion)
            .header("x-appver", APP_VERSION)
    }
}
