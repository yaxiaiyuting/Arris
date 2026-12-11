/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.cache

import android.net.Uri
import androidx.media3.common.C
import androidx.media3.datasource.DataSpec
import androidx.media3.datasource.cache.NoOpCacheEvictor
import androidx.media3.datasource.cache.SimpleCache
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File
import java.nio.file.Files

@RunWith(AndroidJUnit4::class)
@android.annotation.SuppressLint("UnsafeOptInUsageError")
class OfflineAudioCacheDeletionTest {
    @Test
    fun removingAnOfflineTrackDiscardsItsOpenWriteButAllowsAReplacement() {
        val app = InstrumentationRegistry.getInstrumentation().targetContext
        val cache = OfflineAudioCache.get(app)
        val songId = (1L shl 58) + (System.nanoTime() and ((1L shl 44) - 1))
        assertFalse(cache.keys.any { OfflineKeys.songIdOf(it) == songId })
        val url = OfflineKeys.withKey("asset:///playback-regression-silence.wav", songId, "standard")
        val key = requireNotNull(OfflineKeys.keyOf(url))
        val spec = DataSpec.Builder().setUri(Uri.parse(url)).setFlags(DataSpec.FLAG_ALLOW_CACHE_FRAGMENTATION).build()
        val factory = OfflineAudioCache.dataSourceFactory(app)
        val buffer = ByteArray(65_536)
        fun bytesCached() = cache.getCachedBytes(key, 0, C.LENGTH_UNSET.toLong())

        try {
            val previous = factory.createDataSource()
            try {
                previous.open(spec)
                assertTrue(previous.read(buffer, 0, buffer.size) > 0)
                assertEquals("The open fragment has not been committed", 0L, bytesCached())
                assertTrue(OfflineAudioCache.removeSong(app, songId))
                assertTrue("The reader can finish using the current source", previous.read(buffer, 0, buffer.size) > 0)
            } finally {
                previous.close()
            }
            assertEquals("Closing a pre-existing writer must not restore deleted bytes", 0L, bytesCached())

            val replacement = factory.createDataSource()
            try {
                replacement.open(spec)
                assertTrue(replacement.read(buffer, 0, buffer.size) > 0)
            } finally {
                replacement.close()
            }
            assertTrue("A later playback can build a new cache", bytesCached() > 0L)
        } finally {
            assertTrue(OfflineAudioCache.removeSong(app, songId))
        }
    }

    @Test
    fun clearingTheCacheRevokesARangeReservedBeforeItsWriterOpens() = withCacheDirectory { directory ->
        val raw = openCache(directory)
        try {
            val cache = OfflineCacheWriteGuard(raw)
            val lease = cache.startReadWrite("reserved-before-delete", 0, 64)
            try {
                cache.removeMatching { true }
                val late = cache.startFile(lease.key, 0, 64)
                late.writeBytes(ByteArray(64))
                cache.commitFile(late, 64)
                assertEquals(0L, raw.cacheSpace)
                assertFalse(late.exists())
            } finally {
                cache.releaseHoleSpan(lease)
            }
        } finally {
            raw.release()
        }
    }

    @Test
    fun reopeningTheCacheRetainsOnlyTheCommittedPartOfTheFile() = withCacheDirectory { directory ->
        val raw = openCache(directory)
        val key = "interrupted-fragment"
        try {
            val cache = OfflineCacheWriteGuard(raw)
            val first = cache.startReadWrite(key, 0, 64)
            try {
                val committed = cache.startFile(key, 0, 64)
                committed.writeBytes(ByteArray(64))
                cache.commitFile(committed, 64)
            } finally {
                cache.releaseHoleSpan(first)
            }
            cache.startReadWrite(key, 64, 64)
            cache.startFile(key, 64, 64).writeBytes(ByteArray(64))
        } finally {
            raw.release()
        }
        val reopened = openCache(directory)
        try {
            assertEquals(64L, reopened.getCachedBytes(key, 0, C.LENGTH_UNSET.toLong()))
            assertFalse(reopened.isCached(key, 64, 64))
        } finally {
            reopened.release()
        }
    }

    @Suppress("DEPRECATION")
    private fun openCache(directory: File) = SimpleCache(directory, NoOpCacheEvictor())

    private fun withCacheDirectory(test: (File) -> Unit) {
        val app = InstrumentationRegistry.getInstrumentation().targetContext
        val directory = Files.createTempDirectory(app.cacheDir.toPath(), "audio-cache-deletion-").toFile()
        try {
            test(directory)
        } finally {
            directory.deleteRecursively()
        }
    }
}
