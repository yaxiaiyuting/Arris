/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.os.SystemClock
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.NcrustApplication
import com.takahashirinta.ncrust.account.PlaybackItem
import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.cache.OfflineUrlStore
import com.takahashirinta.ncrust.network.NetworkAvailability
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.source.MusicSource
import com.takahashirinta.ncrust.source.MusicSourceProvider
import com.takahashirinta.ncrust.source.SourceRouter
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import kotlinx.coroutines.CompletableDeferred
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assume.assumeTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
@android.annotation.SuppressLint("UnsafeOptInUsageError")
class ForegroundPlaybackOwnershipTest {
    private val app = InstrumentationRegistry.getInstrumentation()
        .targetContext.applicationContext as NcrustApplication

    @Test
    fun pendingSelectionResolvesAgainWhenItsLoginChanges() {
        assumeTrue("Run with an active default network", NetworkAvailability.isOnline(app))
        val songId = 961_035L
        val asset = "asset:///playback-regression-silence.wav"
        val oldUrl = OfflineKeys.withKey(asset, songId, "standard")
        val newUrl = OfflineKeys.withKey(asset, songId, "higher")
        val requests = LinkedBlockingQueue<Int>()
        val attempts = AtomicInteger()
        val oldResult = CompletableDeferred<ResolveOutcome>()
        val original = requireNotNull(SourceRouter.provider(MusicSource.NETEASE))

        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            try {
                scenario.onActivity {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                            if (song.id != songId) return original.resolveUrlOutcome(song, level)
                            val attempt = attempts.incrementAndGet()
                            requests.add(attempt)
                            return if (attempt == 1) oldResult.await() else resolved(newUrl, "higher")
                        }
                    })
                    app.playback.playSong(songId, title = "前台换号夹具")
                }
                assertEquals(1, requests.poll(8, TimeUnit.SECONDS))
                scenario.onActivity {
                    CookieManager.advanceGeneration(app)
                    oldResult.complete(resolved(oldUrl, "standard"))
                }
                assertEquals("The new account must resolve the still-selected track", 2, requests.poll(8, TimeUnit.SECONDS))
                var playingCurrentLink = false
                val until = SystemClock.elapsedRealtime() + 8_000L
                while (!playingCurrentLink && SystemClock.elapsedRealtime() < until) {
                    scenario.onActivity {
                        val player = PlaybackService.instance?.player
                        playingCurrentLink = player?.isPlaying == true &&
                            player.currentMediaItem?.localConfiguration?.uri?.toString() == newUrl
                    }
                    if (!playingCurrentLink) SystemClock.sleep(50)
                }
                assertEquals(true, playingCurrentLink)
                assertNull(OfflineUrlStore.contentForUrl(app, oldUrl))
            } finally {
                oldResult.cancel()
                scenario.onActivity {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    private fun resolved(url: String, level: String): ResolveOutcome = ResolveOutcome.ok(
        SongUrlResult(url, level, playbackItem = PlaybackItem(url = url, code = 200, level = level)),
    )
}
