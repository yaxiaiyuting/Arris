/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.content.ComponentName
import android.os.SystemClock
import androidx.media3.common.MediaItem
import androidx.media3.session.MediaController
import androidx.media3.session.SessionToken
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import com.google.common.util.concurrent.ListenableFuture
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.NcrustApplication
import com.takahashirinta.ncrust.account.PlaybackItem
import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.cache.OfflineAudioCache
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
import kotlinx.coroutines.awaitCancellation
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
@android.annotation.SuppressLint("UnsafeOptInUsageError")
class ForegroundPlaybackOwnershipTest {
    private val app = InstrumentationRegistry.getInstrumentation()
        .targetContext.applicationContext as NcrustApplication
    private val asset = "asset:///playback-regression-silence.wav"

    @Test
    fun pendingSelectionResolvesAgainWhenItsLoginChanges() {
        assumeTrue("Run with an active default network", NetworkAvailability.isOnline(app))
        val songId = 961_035L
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
                awaitPlayback(scenario, "The current login's link starts playing") {
                    player.isPlaying && player.currentMediaItem?.localConfiguration?.uri?.toString() == newUrl
                }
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

    @Test
    fun theLatestSelectionWinsAcrossTheAppAndMediaController() {
        assumeTrue("Run with an active default network", NetworkAvailability.isOnline(app))
        val initial = 961_036L
        val oldApp = 961_037L
        val car = 961_038L
        val oldCar = 961_039L
        val phone = 961_040L
        val added = 961_041L
        val staleAppend = 961_062L
        val nextPhone = 961_063L
        assertTrue(OfflineAudioCache.removeSong(app, staleAppend))
        fun link(id: Long) = OfflineKeys.withKey(asset, id, "standard")
        fun browse(id: Long) = MediaItem.Builder().setMediaId("song:$id").build()
        val started = LinkedBlockingQueue<Long>()
        val oldAppFinished = LinkedBlockingQueue<Unit>()
        val carCancelled = LinkedBlockingQueue<Long>()
        val releaseOldApp = CompletableDeferred<Unit>()
        val original = requireNotNull(SourceRouter.provider(MusicSource.NETEASE))
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            lateinit var controllerFuture: ListenableFuture<MediaController>
            scenario.onActivity {
                val session = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                controllerFuture = MediaController.Builder(app, session).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                scenario.onActivity {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                            if (song.id == oldApp) {
                                started.add(oldApp)
                                try {
                                    releaseOldApp.await()
                                } finally {
                                    oldAppFinished.add(Unit)
                                }
                            }
                            return resolved(link(song.id), "standard")
                        }

                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            if (song.id == oldCar || song.id == staleAppend) {
                                started.add(song.id)
                                try {
                                    awaitCancellation()
                                } finally {
                                    carCancelled.add(song.id)
                                }
                            }
                            return resolved(link(song.id), "standard").result
                        }
                    })
                    app.playback.playSong(initial, title = "初始曲目")
                }
                awaitPlayback(scenario, "The initial app selection is playing") { playingTrackKey()?.id == initial && player.isPlaying }
                scenario.onActivity { app.playback.playSong(oldApp, title = "较早的应用请求") }
                assertEquals(oldApp, started.poll(5, TimeUnit.SECONDS))
                scenario.onActivity {
                    controller.setMediaItem(browse(car))
                    controller.prepare()
                }
                awaitPlayback(scenario, "A newer car selection replaces the pending app request") {
                    playingTrackKey()?.id == car && app.playback.currentTrackKey?.id == car
                }
                assertEquals(Unit, oldAppFinished.poll(5, TimeUnit.SECONDS))
                releaseOldApp.complete(Unit)
                assertNull(OfflineUrlStore.contentForUrl(app, link(oldApp)))

                scenario.onActivity { controller.setMediaItem(browse(oldCar)) }
                assertEquals(oldCar, started.poll(5, TimeUnit.SECONDS))
                scenario.onActivity { app.playback.playSong(phone, title = "较新的应用请求") }
                awaitPlayback(scenario, "The newer app selection starts while the car request is pending") {
                    playingTrackKey()?.id == phone && player.isPlaying
                }
                val cancelledSelection: Long? = carCancelled.poll(5, TimeUnit.SECONDS)
                assertEquals("The newer app selection cancels the earlier car lookup", oldCar, cancelledSelection)
                scenario.onActivity { controller.addMediaItem(browse(added)) }
                awaitPlayback(scenario, "The late car selection cannot replace the newer app selection") {
                    playingTrackKey()?.id == phone && player.mediaItemCount == 2 &&
                        player.getMediaItemAt(1).mediaId == "song:$added"
                }
                assertNull(OfflineUrlStore.contentForUrl(app, link(oldCar)))

                scenario.onActivity { controller.addMediaItem(browse(staleAppend)) }
                assertEquals(staleAppend, started.poll(5, TimeUnit.SECONDS))
                scenario.onActivity { app.playback.playSong(nextPhone, title = "追加期间的新点播") }
                awaitPlayback(scenario, "The app starts a different queue during the append") {
                    playingTrackKey()?.id == nextPhone && player.isPlaying
                }
                val cancelledAppend: Long? = carCancelled.poll(5, TimeUnit.SECONDS)
                assertEquals("Replacing the queue cancels its pending append", staleAppend, cancelledAppend)
                scenario.onActivity { controller.addMediaItem(browse(added)) }
                awaitPlayback(scenario, "An append from the old queue cannot attach to the new one") {
                    playingTrackKey()?.id == nextPhone && player.mediaItemCount == 2 &&
                        player.getMediaItemAt(1).mediaId == "song:$added"
                }
                assertNull(OfflineUrlStore.contentForUrl(app, link(staleAppend)))
            } finally {
                releaseOldApp.cancel()
                scenario.onActivity {
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    private fun awaitPlayback(
        scenario: ActivityScenario<MainActivity>,
        description: String,
        matches: PlaybackService.() -> Boolean,
    ) {
        val until = SystemClock.elapsedRealtime() + 8_000L
        while (SystemClock.elapsedRealtime() < until) {
            var matched = false
            scenario.onActivity { matched = PlaybackService.instance?.let(matches) == true }
            if (matched) return
            SystemClock.sleep(50)
        }
        throw AssertionError(description)
    }

    private fun resolved(url: String, level: String): ResolveOutcome = ResolveOutcome.ok(
        SongUrlResult(url, level, playbackItem = PlaybackItem(url = url, code = 200, level = level)),
    )
}
