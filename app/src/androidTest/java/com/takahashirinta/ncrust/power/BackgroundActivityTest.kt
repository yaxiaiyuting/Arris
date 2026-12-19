/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.power

import android.app.ActivityManager
import android.os.Build
import android.provider.Settings
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assume.assumeTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class BackgroundActivityTest {
    @Test
    fun backgroundRestrictionRoutesToTheAppBatterySettings() {
        // The dedicated AVD runner sets RUN_ANY_IN_BACKGROUND and restores it externally.
        val expected = InstrumentationRegistry.getArguments().getString("restrictedAvd")?.toBooleanStrictOrNull()
        assumeTrue(expected != null && Build.HARDWARE in setOf("goldfish", "ranchu"))
        val app = InstrumentationRegistry.getInstrumentation().targetContext
        val restricted = requireNotNull(app.getSystemService(ActivityManager::class.java)).isBackgroundRestricted
        assertEquals("Fixture restriction", expected, restricted)
        val intent = BackgroundActivity.requestIntent(app)
        assertEquals("package:" + app.packageName, intent.dataString)
        if (restricted) {
            assertFalse(BackgroundActivity.isUnrestricted(app))
            assertEquals(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, intent.action)
        } else {
            assertEquals(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, intent.action)
        }
    }
}
