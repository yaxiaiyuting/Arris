/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.content.ComponentName
import android.net.NetworkCapabilities
import android.os.ParcelFileDescriptor
import android.os.SystemClock
import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import androidx.media3.session.MediaController
import androidx.media3.session.SessionToken
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import com.takahashirinta.ncrust.network.AddressFamily
import com.takahashirinta.ncrust.network.AddressHealth
import com.takahashirinta.ncrust.network.DefaultNetworkObserver
import com.takahashirinta.ncrust.network.PlaybackNetworkRoute
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.network.StreamResetMemo
import com.takahashirinta.ncrust.source.MusicSource
import com.takahashirinta.ncrust.source.MusicSourceProvider
import com.takahashirinta.ncrust.source.SourceRouter
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.withTimeoutOrNull
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
@android.annotation.SuppressLint("UnsafeOptInUsageError")
class ControllerTransportHandoverTest {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val app = instrumentation.targetContext.applicationContext

    @Test
    fun aServiceWithoutAnActivityClearsTransportHistoryOnBothDefaultRouteChanges() {
        runBlocking {
            val routes = DefaultNetworkObserver(app)
            setRadio("wifi", false)
            setRadio("data", true)
            try {
                val cellular = withTimeoutOrNull(15_000L) { routes.changes().first { it.isCellular() } }
                assumeTrue("The fixture supplies a cellular default network", cellular != null)
                assertNull(PlaybackService.callbackOwner)
                val future = withContext(Dispatchers.Main) {
                    val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                    MediaController.Builder(app, token).buildAsync()
                }
                try {
                    future.get(8, TimeUnit.SECONDS)
                    assertTrue(PlaybackService.instance != null)
                    rememberTransportEvidence()
                    setRadio("wifi", true)
                    withTimeout(15_000L) { routes.changes().first { it.online && it.usesWifi } }
                    awaitClearedTransportEvidence()
                    assertNull(PlaybackService.callbackOwner)

                    rememberTransportEvidence()
                    setRadio("wifi", false)
                    withTimeout(15_000L) { routes.changes().first { it.isCellular() } }
                    awaitClearedTransportEvidence()
                    assertNull(PlaybackService.callbackOwner)
                } finally {
                    withContext(Dispatchers.Main) { MediaController.releaseFuture(future) }
                }
            } finally {
                setRadio("wifi", false)
                setRadio("data", false)
                AddressHealth.clear()
                StreamResetMemo.clear()
            }
        }
    }

    @Test
    fun aHeadlessControllerPauseCancelsAnotherControllersPendingSelection() =
        verifyHeadlessSelectionInterruption(stop = false)

    @Test
    fun aHeadlessControllerStopCancelsAnotherControllersPendingSelection() =
        verifyHeadlessSelectionInterruption(stop = true)

    private fun verifyHeadlessSelectionInterruption(stop: Boolean) = runBlocking {
        val routes = DefaultNetworkObserver(app)
        val currentSong = 962_240L
        val pendingSong = 962_241L
        val requested = CompletableDeferred<Unit>()
        val cancelled = CompletableDeferred<Unit>()
        val original = requireNotNull(SourceRouter.provider(MusicSource.NETEASE))
        setRadio("data", false)
        setRadio("wifi", true)
        try {
            val wifi = withTimeoutOrNull(15_000L) { routes.changes().first { it.online && it.usesWifi } }
            assumeTrue("The fixture supplies a Wi-Fi default network", wifi != null)
            val (selectorFuture, controlsFuture) = withContext(Dispatchers.Main) {
                val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                SourceRouter.register(object : MusicSourceProvider by original {
                    override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                        if (song.id == pendingSong) {
                            requested.complete(Unit)
                            try {
                                awaitCancellation()
                            } finally {
                                cancelled.complete(Unit)
                            }
                        }
                        return SongUrlResult("asset:///playback-regression-silence.wav?headless-selection", level)
                    }
                })
                MediaController.Builder(app, token).buildAsync() to MediaController.Builder(app, token).buildAsync()
            }
            try {
                val selector = selectorFuture.get(8, TimeUnit.SECONDS)
                val controls = controlsFuture.get(8, TimeUnit.SECONDS)
                val service = withContext(Dispatchers.Main) {
                    assertNull(PlaybackService.callbackOwner)
                    val playingService = requireNotNull(PlaybackService.instance)
                    selector.setMediaItem(MediaItem.Builder().setMediaId("song:$currentSong").build())
                    selector.prepare()
                    selector.play()
                    playingService
                }
                withTimeout(8_000L) {
                    while (!withContext(Dispatchers.Main) {
                            service.player.isPlaying && service.playingTrackKey()?.id == currentSong
                        }) delay(30L)
                }
                withContext(Dispatchers.Main) {
                    selector.setMediaItem(MediaItem.Builder().setMediaId("song:$pendingSong").build())
                }
                withTimeout(6_000L) { requested.await() }
                val pendingRevision = playRequestGeneration.current
                withContext(Dispatchers.Main) {
                    if (stop) controls.stop() else controls.pause()
                }
                val interrupted = withTimeoutOrNull(4_000L) {
                    cancelled.await()
                    true
                }
                assertTrue("The explicit command cancels the headless lookup", interrupted == true)
                withContext(Dispatchers.Main) {
                    assertNull(PlaybackService.callbackOwner)
                    assertFalse(playRequestGeneration.isCurrent(pendingRevision))
                    assertEquals(currentSong, service.playingTrackKey()?.id)
                    if (stop) assertEquals(Player.STATE_IDLE, service.player.playbackState)
                    else assertFalse(service.player.playWhenReady)
                    assertNull(PlaybackStateManager.serviceResumeState(app))
                }
            } finally {
                withContext(Dispatchers.Main) {
                    MediaController.releaseFuture(selectorFuture)
                    MediaController.releaseFuture(controlsFuture)
                    PlaybackService.instance?.stopSelf()
                }
            }
        } finally {
            withContext(Dispatchers.Main) { SourceRouter.register(original) }
            setRadio("wifi", false)
            setRadio("data", false)
        }
    }

    private fun rememberTransportEvidence() {
        val now = SystemClock.elapsedRealtime()
        AddressHealth.onConnectSuccess(HOST, AddressFamily.V6, now)
        StreamResetMemo.record(HOST, now)
        assertEquals(AddressFamily.V6, AddressHealth.preferredWithinWindow(HOST, now))
        assertTrue(StreamResetMemo.prefersHttp1(HOST, now))
    }

    private suspend fun awaitClearedTransportEvidence() {
        val cleared = withTimeoutOrNull(4_000L) {
            while (true) {
                val now = SystemClock.elapsedRealtime()
                if (!StreamResetMemo.prefersHttp1(HOST, now) && AddressHealth.preferredWithinWindow(HOST, now) == null) {
                    break
                }
                delay(30L)
            }
            true
        }
        assertTrue("The service clears address and HTTP version history for the previous route", cleared == true)
    }

    private fun setRadio(radio: String, enabled: Boolean) {
        val action = if (enabled) "enable" else "disable"
        ParcelFileDescriptor.AutoCloseInputStream(instrumentation.uiAutomation.executeShellCommand("svc $radio $action"))
            .use { it.readBytes() }
    }

    private fun PlaybackNetworkRoute.isCellular(): Boolean =
        online && capabilities and (1 shl NetworkCapabilities.TRANSPORT_CELLULAR) != 0

    private companion object {
        const val HOST = "controller-route-fixture.invalid"
    }
}
