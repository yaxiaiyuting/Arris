/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.content.ComponentName
import androidx.media3.session.MediaBrowser
import androidx.media3.session.SessionToken
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import java.util.concurrent.FutureTask
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

/** A real Media3 controller browsing the local root, without an account or network. */
@RunWith(AndroidJUnit4::class)
class LtsBrowseEntryTest {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()

    private fun <T> main(block: () -> T): T {
        val task = FutureTask { block() }
        instrumentation.runOnMainSync(task)
        return task.get()
    }

    @Test
    fun rootHonorsPageAndSizeThroughMediaLibraryService() {
        val context = instrumentation.targetContext
        val token = SessionToken(context, ComponentName(context, PlaybackService::class.java))
        val browser = main { MediaBrowser.Builder(context, token).buildAsync() }.get(15, TimeUnit.SECONDS)
        try {
            val root = main { browser.getLibraryRoot(null) }.get(10, TimeUnit.SECONDS)
            val rootId = checkNotNull(root.value).mediaId
            fun children(page: Int, size: Int): List<String> {
                val result = main { browser.getChildren(rootId, page, size, null) }.get(10, TimeUnit.SECONDS)
                return checkNotNull(result.value).map { it.mediaId }
            }
            val all = children(0, 20)
            assertEquals(3, all.size)
            assertEquals(all.take(2), children(0, 2))
            assertEquals(all.drop(2), children(1, 2))
            assertTrue(children(2, 2).isEmpty())
        } finally {
            main { browser.release() }
        }
    }
}
