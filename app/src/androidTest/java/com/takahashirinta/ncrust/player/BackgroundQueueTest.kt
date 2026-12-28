/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.Manifest
import android.app.Service
import android.appwidget.AppWidgetHost
import android.appwidget.AppWidgetHostView
import android.appwidget.AppWidgetManager
import android.content.ComponentName
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.media.browse.MediaBrowser as PlatformMediaBrowser
import android.media.session.MediaController as PlatformMediaController
import android.net.NetworkCapabilities
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.os.SystemClock
import android.provider.Settings
import android.text.Spanned
import android.text.style.ForegroundColorSpan
import android.view.KeyEvent
import android.view.View
import android.widget.TextView
import androidx.lifecycle.Lifecycle
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.datasource.DataSpec
import androidx.media3.datasource.cache.CacheWriter
import androidx.media3.datasource.cache.ContentMetadataMutations
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.session.MediaButtonReceiver
import androidx.media3.session.MediaController
import androidx.media3.session.SessionToken
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.NcrustApplication
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.lyric.LrcLine
import com.takahashirinta.ncrust.lyric.LrcWord
import com.takahashirinta.ncrust.lyric.LyricsWordAnimationMode
import com.takahashirinta.ncrust.ui.widget.NcrustWidgetProvider
import com.takahashirinta.ncrust.ui.settings.WidgetSettings
import com.takahashirinta.ncrust.ui.widget.WidgetIntents
import com.takahashirinta.ncrust.ui.widget.WidgetStateStore
import com.takahashirinta.ncrust.QueueModes
import com.takahashirinta.ncrust.account.FreeTrialInfo
import com.takahashirinta.ncrust.account.PlaybackItem
import com.takahashirinta.ncrust.account.TrialPlaybackSetting
import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.bili.BiliAuthStore
import com.takahashirinta.ncrust.bili.BiliCredential
import com.takahashirinta.ncrust.cache.CachedSeek
import com.takahashirinta.ncrust.cache.OfflineAudioCache
import com.takahashirinta.ncrust.cache.OfflineCacheDownload
import com.takahashirinta.ncrust.cache.OfflineContent
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.cache.OfflineLibrary
import com.takahashirinta.ncrust.cache.OfflineUrlStore
import com.takahashirinta.ncrust.cache.offlineContent
import com.takahashirinta.ncrust.listen.TogetherSession
import com.takahashirinta.ncrust.local.LocalPlaylistRepository
import com.takahashirinta.ncrust.network.DefaultNetworkObserver
import com.takahashirinta.ncrust.network.NetworkAvailability
import com.takahashirinta.ncrust.network.PlaybackNetworkRoute
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.network.StreamResetMemo
import com.takahashirinta.ncrust.qq.QqAuthStore
import com.takahashirinta.ncrust.qq.QqRefreshCredential
import com.takahashirinta.ncrust.qq.QqRefreshStore
import com.takahashirinta.ncrust.source.MusicSource
import com.takahashirinta.ncrust.source.MusicSourceProvider
import com.takahashirinta.ncrust.source.SourceIds
import com.takahashirinta.ncrust.source.SourceRouter
import com.takahashirinta.ncrust.source.TrackKey
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.net.SocketException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.FutureTask
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.withTimeoutOrNull
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
@android.annotation.SuppressLint("UnsafeOptInUsageError")
class BackgroundQueueTest {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val app = instrumentation.targetContext.applicationContext as NcrustApplication

    @Test
    fun removalKeepsPreloadedAndLaterTracksInTheSameQueue() = runQueue(gapless = true)

    @Test
    fun removalStillAdvancesAtNaturalEndWithoutPreload() = runQueue(gapless = false)

    private fun switchToSettings(scenario: ActivityScenario<MainActivity>) {
        scenario.onActivity { it.startActivity(Intent(Settings.ACTION_SETTINGS)) }
        val deadline = SystemClock.elapsedRealtime() + 8_000L
        while (scenario.state != Lifecycle.State.CREATED && SystemClock.elapsedRealtime() < deadline) {
            SystemClock.sleep(50)
        }
        assertEquals("Settings must cover Arris", Lifecycle.State.CREATED, scenario.state)
    }

    private fun pressPlay() {
        MediaButtonReceiver().onReceive(app, Intent(Intent.ACTION_MEDIA_BUTTON).apply {
            putExtra(Intent.EXTRA_KEY_EVENT, KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_MEDIA_PLAY))
        })
    }

    @Test
    fun pauseInAppWhileFirstLinkIsPendingDoesNotStartIt() = verifyPendingPause {
        main { app.playback.togglePlayPause() }
    }

    @Test
    fun widgetPauseCanRevokeTheFirstLinkBeforeAnItemExists() = verifyPendingPause {
        main { PlaybackActionReceiver().onReceive(app, Intent().putExtra("action", "pause")) }
    }

    @Test
    fun mediaSessionPauseWhileFirstLinkIsPendingDoesNotStartIt() = verifyPendingPause {
        withController { controller -> main { controller.pause() } }
    }

    @Test
    fun notificationPauseRevokesFirstLinkWithoutAnAudioItem() = verifyPendingPause {
        val manager = requireNotNull(app.getSystemService(android.app.NotificationManager::class.java))
        fun toggle() = manager.activeNotifications.firstOrNull { it.id == 1 }?.notification?.actions?.getOrNull(1)
        await("The primary notification can cancel the lookup") { toggle()?.title == "暂停" }
        requireNotNull(toggle()).actionIntent.send()
        await("The cancelled lookup no longer offers pause") { toggle()?.title == "播放" }
    }

    @Test
    fun platformPauseWhileFirstLinkIsPendingDoesNotStartIt() = verifyPendingPause {
        dispatchPlatformKey(KeyEvent.KEYCODE_MEDIA_PAUSE)
    }

    @Test
    fun platformToggleCancelsThePendingLink() = verifyPendingPause {
        dispatchPlatformKey(KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE)
    }

    @Test
    fun headsetHookCancelsThePendingLink() = verifyPendingPause {
        dispatchPlatformKey(KeyEvent.KEYCODE_HEADSETHOOK)
    }

    private fun dispatchPlatformKey(key: Int) {
        val connected = CountDownLatch(1)
        val browser = onMain {
            PlatformMediaBrowser(app, ComponentName(app, PlaybackService::class.java),
                object : PlatformMediaBrowser.ConnectionCallback() {
                    override fun onConnected() = connected.countDown()
                }, null,
            ).apply { connect() }
        }
        try {
            assertTrue(connected.await(8, TimeUnit.SECONDS))
            main {
                val controller = PlatformMediaController(app, browser.sessionToken)
                for (action in listOf(KeyEvent.ACTION_DOWN, KeyEvent.ACTION_UP)) {
                    controller.dispatchMediaButtonEvent(KeyEvent(action, key))
                }
            }
        } finally {
            main { browser.disconnect() }
        }
    }

    private fun verifyPendingPause(pause: () -> Unit) {
        val first = prepareTracks(gapless = false).first()
        val id = 963_061L
        val requested = CompletableDeferred<Unit>()
        val release = CompletableDeferred<Unit>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val calls = AtomicInteger()
        assertTrue(OfflineAudioCache.removeSong(app, id))
        withOnlineFixtureQueue(listOf(first)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                // Allow the initial network callback to finish before selecting the uncached song.
                SystemClock.sleep(800)
                main {
                    service.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "pause"), 0, 0)
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                            if (song.id == id) {
                                calls.incrementAndGet()
                                requested.complete(Unit)
                                release.await()
                            }
                            return ResolveOutcome.ok(SongUrlResult("asset:///playback-regression-silence.wav", level))
                        }
                    })
                    app.playback.playSong(id, "取链暂停夹具")
                }
                await("The selected song has no media item yet") {
                    requested.isCompleted && app.playback.isBuffering.value && !service.hasPlayableItem()
                }
                assertTrue(onMain { app.playback.showPause.value })
                pause()
                SystemClock.sleep(450L)
                release.complete(Unit)
                SystemClock.sleep(800L)
                main {
                    assertFalse("A late URL must not start the cancelled song", service.hasPlayableItem())
                    assertFalse(app.playback.isBuffering.value)
                    assertFalse(app.playback.showPause.value)
                    assertEquals("Pause must not start a second lookup", 1, calls.get())
                    assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                    app.playback.togglePlayPause()
                }
                awaitPlaying(id)
            } finally {
                release.complete(Unit)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, id)
            }
        }
    }

    private enum class ColdLookup { SWITCH_APP, WIDGET_PAUSE, NOTIFICATION_PAUSE, REPLACE_AND_REMOVE }

    @Test
    fun firstSlowLookupKeepsForegroundWhenSwitchingApps() = verifyColdLookup(ColdLookup.SWITCH_APP)

    @Test
    fun widgetPauseBeforeFirstServiceItemCancelsSlowLookup() = verifyColdLookup(ColdLookup.WIDGET_PAUSE)

    @Test
    fun notificationPauseDuringColdLookupCancelsLatePlayback() = verifyColdLookup(ColdLookup.NOTIFICATION_PAUSE)

    @Test
    fun replacingFirstLookupBeforeServiceCreationKeepsNewSelectionOnTaskRemoval() =
        verifyColdLookup(ColdLookup.REPLACE_AND_REMOVE)

    @Test
    fun widgetPauseBeforeServiceCreationRevokesTheQueuedStart() {
        val song = prepareTracks(gapless = false).first()
        PlaybackStateManager.clearState(app)
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            try {
                await("The service must start cold") { PlaybackService.instance == null }
                scenario.onActivity {
                    app.playback.playSong(song.id, song.name)
                    // Deliver Pause on the main thread before Android can run onCreate.
                    assertEquals(null, PlaybackService.instance)
                    PlaybackActionReceiver().onReceive(app, Intent().putExtra("action", "pause"))
                }
                SystemClock.sleep(1_000L)
                main {
                    assertFalse("Pause must revoke the queued start", app.playback.showPause.value)
                    assertFalse(app.playback.isBuffering.value)
                    assertEquals(null, PlaybackService.instance)
                    app.playback.togglePlayPause()
                }
                awaitPlaying(song.id)
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    private fun verifyColdLookup(duringLookup: ColdLookup) {
        prepareTracks(gapless = false)
        PlaybackStateManager.clearState(app)
        val id = 963_065L
        assertTrue(OfflineAudioCache.removeSong(app, id))
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val requested = CompletableDeferred<Unit>()
        val release = CompletableDeferred<Unit>()
        val notifications = requireNotNull(app.getSystemService(android.app.NotificationManager::class.java))
        fun primary() = notifications.activeNotifications.singleOrNull {
            it.id == 1 && it.notification.flags and android.app.Notification.FLAG_FOREGROUND_SERVICE != 0
        }?.notification
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            try {
                setFixtureWifi(true)
                SystemClock.sleep(1_000L)
                await("No playback service before the first selection") { PlaybackService.instance == null }
                scenario.onActivity {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                            if (song.id == id) requested.complete(Unit)
                            release.await()
                            return ResolveOutcome.ok(SongUrlResult("asset:///playback-regression-silence.wav", level))
                        }
                    })
                    if (duringLookup == ColdLookup.REPLACE_AND_REMOVE) {
                        app.playback.playSong(963_066L, "已替换的选曲")
                    }
                    app.playback.playSong(id, "冷启动取链夹具")
                }
                await("First URL is pending") { requested.isCompleted && app.playback.isBuffering.value }
                if (duringLookup == ColdLookup.REPLACE_AND_REMOVE) removeTask(scenario) else switchToSettings(scenario)
                if (duringLookup == ColdLookup.WIDGET_PAUSE || duringLookup == ColdLookup.NOTIFICATION_PAUSE) {
                    if (duringLookup == ColdLookup.WIDGET_PAUSE) {
                        main { PlaybackActionReceiver().onReceive(app, Intent().putExtra("action", "pause")) }
                    } else {
                        await("The user can pause the cold lookup") { primary()?.actions?.getOrNull(1)?.title == "暂停" }
                        requireNotNull(primary()).actions[1].actionIntent.send()
                        await("Notification acknowledges pause") { primary()?.actions?.getOrNull(1)?.title == "播放" }
                    }
                    release.complete(Unit)
                    SystemClock.sleep(1_000L)
                    main {
                        assertFalse("Pause must cancel the first pending URL", app.playback.showPause.value)
                        assertFalse(app.playback.isBuffering.value)
                        assertFalse(PlaybackService.instance?.hasPlayableItem() == true)
                        app.playback.togglePlayPause()
                    }
                } else {
                    SystemClock.sleep(if (duringLookup == ColdLookup.SWITCH_APP) 10_000L else 1_000L)
                    val notification = primary()
                    assertEquals("The first lookup needs a foreground Pause action while covered",
                        "暂停", notification?.actions?.getOrNull(1)?.title)
                    assertEquals("冷启动取链夹具", notification?.extras?.getCharSequence(android.app.Notification.EXTRA_TITLE))
                    assertTrue(onMain { PlaybackService.instance?.hasPendingAppSelection() == true })
                    release.complete(Unit)
                }
                awaitPlaying(id)
            } finally {
                release.complete(Unit)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                setFixtureWifi(false)
                OfflineAudioCache.removeSong(app, id)
            }
        }
    }

    private enum class WhileWaiting { PAUSE, REMOVE_TASK, SAME_QUALITY, CHANGE_QUALITY }

    @Test
    fun networkBackoffKeepsThePauseActionUntilManualPause() = verifyPendingNetworkWait(WhileWaiting.PAUSE)

    @Test
    fun pendingNetworkSelectionSurvivesTaskRemovalAndRouteChange() = verifyPendingNetworkWait(WhileWaiting.REMOVE_TASK)

    @Test
    fun reselectingTheSameQualityKeepsTheScheduledNetworkRetry() = verifyPendingNetworkWait(WhileWaiting.SAME_QUALITY)

    @Test
    fun switchingQualityDuringBackoffKeepsThePendingSelection() = verifyPendingNetworkWait(WhileWaiting.CHANGE_QUALITY)

    private fun verifyPendingNetworkWait(duringWait: WhileWaiting) {
        val pause = duringWait == WhileWaiting.PAUSE
        val warmup = prepareTracks(gapless = false).first()
        val id = 963_062L
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val requests = AtomicInteger()
        val release = CompletableDeferred<Unit>()
        val manager = requireNotNull(app.getSystemService(android.app.NotificationManager::class.java))
        fun action() = manager.activeNotifications.firstOrNull {
            it.id == 1 && it.notification.flags and android.app.Notification.FLAG_FOREGROUND_SERVICE != 0
        }?.notification?.actions?.getOrNull(1)
        assertTrue(OfflineAudioCache.removeSong(app, id))
        withOnlineFixtureQueue(listOf(warmup)) { scenario ->
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val settings = app.getSharedPreferences(QualityLadder.PREFS, 0)
            val old = onMain { app.playback.currentQualityPreferenceIndex() }
            try {
                // Allow Wi-Fi validation callbacks to finish before measuring a timer-only retry.
                SystemClock.sleep(if (duringWait == WhileWaiting.SAME_QUALITY) 4_000L else 800L)
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                            if (song.id == id && requests.incrementAndGet() <= 2) {
                                return ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
                            }
                            release.await()
                            return ResolveOutcome.ok(SongUrlResult("asset:///playback-regression-silence.wav", level))
                        }
                    })
                    app.playback.playSong(id, "等待网络的选择")
                }
                await("First failed lookup is waiting for a retry") {
                    requests.get() == 1 && !app.playback.isBuffering.value && !service.hasPlayableItem()
                }
                SystemClock.sleep(300L) // Let Android deliver the internal pause command.
                when (duringWait) {
                    WhileWaiting.SAME_QUALITY -> main { app.playback.setQualityPreference(old) }
                    WhileWaiting.CHANGE_QUALITY -> main { app.playback.setQualityPreference(if (old == 0) 2 else 0) }
                    else -> Unit
                }
                if (!pause) removeTask(scenario)
                await("Second failed lookup keeps the selection", 6_000L) {
                    requests.get() == 2 && !app.playback.isBuffering.value
                }
                SystemClock.sleep(300L)
                assertTrue("UI still offers pause", onMain { app.playback.showPause.value })
                assertEquals("Waiting must keep the notification's pause action", "暂停", action()?.title)
                assertTrue(onMain { service === PlaybackService.instance && service.offersPause() })
                if (pause) {
                    requireNotNull(action()).actionIntent.send()
                    await("Pause revokes the scheduled retry") {
                        !app.playback.showPause.value && action()?.title == "播放"
                    }
                }
                setFixtureWifi(false)
                setFixtureWifi(true)
                if (pause) {
                    SystemClock.sleep(1_000L)
                    assertEquals("Reconnect must respect manual pause", 2, requests.get())
                    main { app.playback.togglePlayPause() }
                }
                await("Retry uses the restored network") { requests.get() >= 3 }
                assertEquals("暂停", action()?.title)
                release.complete(Unit)
                awaitPlaying(id)
                assertTrue(onMain { service === PlaybackService.instance })
            } finally {
                release.complete(Unit)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                settings.edit().putInt(QualityLadder.KEY_WIFI, old).apply()
                OfflineAudioCache.removeSong(app, id)
            }
        }
    }

    @Test
    fun playbackButtonStaysOnPauseAcrossRebuffering() {
        val song = prepareTracks(gapless = false).first()
        launchQueue(listOf(song)).use {
            try {
                awaitPlaying(song.id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val player = service.player
                SystemClock.sleep(1_200)
                val before = onMain { service.probeNotifyBuilds }
                assertTrue("Expected a real foreground notification", before > 0)
                android.util.Log.i("ArrisRebuffer", "begin builds=$before")
                repeat(40) { index ->
                    main {
                        player.seekTo((index % 5 + 1) * 3_000L)
                        assertEquals(Player.STATE_BUFFERING, player.playbackState)
                        assertTrue(player.playWhenReady)
                        assertTrue("A buffering player must offer pause", app.playback.showPause.value)
                        assertFalse("Buffering should not count as listening", app.playback.isPlaying.value)
                    }
                    awaitPlaying(song.id)
                }
                val after = onMain { service.probeNotifyBuilds }
                android.util.Log.i("ArrisRebuffer", "end builds=$after")
                assertEquals("Rebuffering must not rebuild an unchanged card", before, after)
                main {
                    player.seekTo(1_000L)
                    app.playback.togglePlayPause()
                }
                await("Pause while buffering cancels autoplay") { !player.playWhenReady }
                await("The pause action must still update immediately") { service.probeNotifyBuilds > after }
                SystemClock.sleep(500L)
                assertFalse(onMain { player.isPlaying })
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun widgetPauseBeforeColdResumeDeliveryKeepsTheCheckpointPaused() {
        val song = prepareTracks(gapless = false).first()
        launchQueue(listOf(song)).use { scenario ->
            try {
                awaitPlaying(song.id)
                main { requireNotNull(PlaybackService.instance).stopSelf() }
                await("The service is gone") { PlaybackService.instance == null }
                scenario.onActivity {
                    val receiver = PlaybackActionReceiver()
                    receiver.onReceive(app, Intent().putExtra("action", "resume"))
                    assertEquals(null, PlaybackService.instance)
                    receiver.onReceive(app, Intent().putExtra("action", "pause"))
                }
                SystemClock.sleep(1_000)
                await("Cancelled start was released") { PlaybackService.instance == null }
                assertEquals(song.id, PlaybackStateManager.getState(app)?.songId)
                assertFalse(onMain { app.playback.showPause.value })
                WidgetIntents.service(app, "resume").send()
                awaitPlaying(song.id)
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun widgetResumesAndSkipsAfterServiceDeathWithoutOpeningThePlayer() {
        val tracks = prepareTracks(gapless = false)
        launchQueue(tracks, startIndex = 1).use { scenario ->
            try {
                awaitPlaying(tracks[1].id)
                switchToSettings(scenario)
                for ((action, index) in listOf("resume" to 1, "next" to 2, "previous" to 1)) {
                    main {
                        val service = requireNotNull(PlaybackService.instance)
                        service.player.seekTo(8_000L)
                        service.stopSelf()
                    }
                    await("Stop before widget $action") { PlaybackService.instance == null }
                    WidgetIntents.service(app, action).send()
                    awaitPlaying(tracks[index].id)
                    assertEquals("Widget $action must leave Settings in front", Lifecycle.State.CREATED, scenario.state)
                    if (action == "resume") {
                        assertTrue(onMain { requireNotNull(PlaybackService.instance).player.currentPosition >= 8_000L })
                    }
                    await("Primary foreground notification for $action") {
                        app.getSystemService(android.app.NotificationManager::class.java).activeNotifications.any {
                            it.id == 1 && it.notification.flags and android.app.Notification.FLAG_FOREGROUND_SERVICE != 0
                        }
                    }
                }
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun mediaButtonAfterServiceDeathRestoresTheSavedTrackAndPosition() = verifyServiceStop(buffering = false)

    @Test
    fun serviceDeathDuringSeekClearsBufferingAndKeepsTheCheckpoint() = verifyServiceStop(buffering = true)

    private fun verifyServiceStop(buffering: Boolean) {
        val tracks = prepareTracks(gapless = false)
        launchQueue(tracks, startIndex = 1).use { scenario ->
            try {
                awaitPlaying(tracks[1].id)
                if (!buffering) {
                    main { requireNotNull(PlaybackService.instance).player.seekTo(8_000L) }
                    awaitPlaying(tracks[1].id)
                }
                main {
                    val original = requireNotNull(PlaybackService.instance)
                    assertTrue(app.playback.isPlaying.value)
                    if (buffering) {
                        original.player.seekTo(8_000L)
                        assertTrue(app.playback.isBuffering.value)
                    }
                    original.stopSelf()
                }
                await("The original service stopped") { PlaybackService.instance == null }
                assertFalse("Playback stopped even though the app process survived", onMain { app.playback.isPlaying.value })
                assertFalse(onMain { app.playback.isBuffering.value })
                assertFalse(onMain { app.playback.showPause.value })
                assertEquals(tracks[1].id, PlaybackStateManager.serviceResumeState(app)?.songId)
                scenario.onActivity { pressPlay() }
                await("Play after service death must foreground the resumed service") {
                    PlaybackService.instance?.foregroundServiceType == ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
                }
                awaitPlaying(tracks[1].id)
                assertTrue(onMain { requireNotNull(PlaybackService.instance).player.currentPosition >= 8_000L })
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun mediaButtonOfflineRestartOffersPauseUntilTheSourceIsReady() =
        verifyOfflineMediaKey(RestartNotification.NORMAL)

    @Test
    fun switchingAppsRestoresTheMissingNotificationDuringOfflineRestart() =
        verifyOfflineMediaKey(RestartNotification.REMOVED)

    @Test
    fun switchingAppsCorrectsAStalePlayActionDuringOfflineRestart() =
        verifyOfflineMediaKey(RestartNotification.STALE)

    private enum class RestartNotification { NORMAL, REMOVED, STALE }

    private fun verifyOfflineMediaKey(notification: RestartNotification) {
        val song = prepareTracks(gapless = false)[1]
        val manager = requireNotNull(app.getSystemService(android.app.NotificationManager::class.java))
        fun primary() = manager.activeNotifications.singleOrNull {
            it.id == 1 && it.notification.flags and android.app.Notification.FLAG_FOREGROUND_SERVICE != 0
        }?.notification
        fun action() = primary()?.actions?.getOrNull(1)
        launchQueue(listOf(song)).use { scenario ->
            try {
                awaitPlaying(song.id)
                main {
                    val original = requireNotNull(PlaybackService.instance)
                    original.player.seekTo(8_000L)
                    original.stopSelf()
                }
                await("The service is gone, but the checkpoint survived") {
                    PlaybackService.instance == null && PlaybackStateManager.serviceResumeState(app)?.songId == song.id
                }
                assertTrue(OfflineAudioCache.removeSong(app, song.id))
                scenario.onActivity { pressPlay() }
                await("The media key starts foreground playback before a source exists") {
                    PlaybackService.instance?.offersPause() == true && action() != null
                }
                val restarted = onMain { requireNotNull(PlaybackService.instance) }
                when (notification) {
                    RestartNotification.NORMAL -> Unit
                    RestartNotification.REMOVED -> {
                        main { restarted.stopForeground(Service.STOP_FOREGROUND_REMOVE) }
                        await("Android removed the primary foreground notification") { primary() == null }
                    }
                    RestartNotification.STALE -> {
                        // Reproduce a retained earlier Play action after Android drops an update.
                        SystemClock.sleep(1_000L)
                        val stale = requireNotNull(primary()).clone()
                        val resume = android.app.PendingIntent.getService(
                            app, "resume".hashCode(), PlaybackCommands.intent(app).putExtra("action", "resume"),
                            android.app.PendingIntent.FLAG_IMMUTABLE or android.app.PendingIntent.FLAG_UPDATE_CURRENT,
                        )
                        stale.actions[1] = android.app.Notification.Action.Builder(
                            android.graphics.drawable.Icon.createWithResource(app, android.R.drawable.ic_media_play),
                            "播放", resume,
                        ).build()
                        manager.notify(1, stale)
                        await("The previous Play action is visible") { action()?.title == "播放" }
                    }
                }
                switchToSettings(scenario)
                if (notification == RestartNotification.NORMAL) {
                    // Keep the source unavailable through the foreground start timeout.
                    SystemClock.sleep(11_000L)
                } else {
                    await("The offline restart has a foreground Pause action after leaving", 3_000L) {
                        action()?.title == "暂停"
                    }
                }
                assertTrue(onMain { PlaybackService.instance === restarted && restarted.offersPause() })
                assertEquals("The offline restart must remain cancellable", "暂停", action()?.title)
                assertTrue(onMain { app.playback.showPause.value })
                requireNotNull(action()).actionIntent.send()
                await("Notification pause cancels the wait") {
                    !restarted.offersPause() && !app.playback.showPause.value && action()?.title == "播放"
                }
                cacheSilence(song.id)
                SystemClock.sleep(900L)
                assertFalse(onMain { restarted.hasPlayableItem() })
                main { app.playback.togglePlayPause() }
                awaitPlaying(song.id)
                assertTrue(onMain { restarted.player.currentPosition in 8_000L..12_000L })
            } finally {
                main { app.playback.stopService() }
                cacheSilence(song.id)
            }
        }
    }

    @Test
    fun mediaButtonWithNoSavedTrackDoesNotLeaveAPendingForegroundStart() {
        PlaybackStateManager.clearState(app)
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            scenario.onActivity { pressPlay() }
            SystemClock.sleep(1_500L)
            await("No empty service left waiting for startForeground", 2_000L) {
                PlaybackService.instance == null
            }
        }
    }

    @Test
    fun switchingAppsAfterServiceDemotionRestoresMediaForegroundPriority() {
        val song = prepareTracks(gapless = false).first()
        launchQueue(listOf(song)).use { scenario ->
            try {
                awaitPlaying(song.id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val notifications = requireNotNull(app.getSystemService(android.app.NotificationManager::class.java))
                fun foregroundNotification() = notifications.activeNotifications.any {
                    it.id == 1 && it.notification.flags and android.app.Notification.FLAG_FOREGROUND_SERVICE != 0
                }
                await("Primary foreground notification before demotion") { foregroundNotification() }
                main { service.stopForeground(Service.STOP_FOREGROUND_REMOVE) }
                // Android 13 can keep reporting the previous media type after stopForeground.
                await("Primary notification removed by stopForeground") { !foregroundNotification() }
                switchToSettings(scenario)
                await("Re-enter foreground before leaving the activity", 3_000L) {
                    service.foregroundServiceType == ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK &&
                        service.player.isPlaying && foregroundNotification()
                }
                assertEquals(1, notifications.activeNotifications.count { it.id == 1 })
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun screenOffKeepsTheMediaNotificationAndQueueAfterTrim() {
        // Only the dedicated, unlocked AVD should receive sleep/trim shell commands.
        org.junit.Assume.assumeTrue(
            InstrumentationRegistry.getArguments().getString("screenOffAvd") == "true" &&
                Build.HARDWARE in setOf("ranchu", "goldfish"),
        )
        fun shell(command: String) =
            ParcelFileDescriptor.AutoCloseInputStream(instrumentation.uiAutomation.executeShellCommand(command))
                .bufferedReader().use { it.readText() }.trim()
        val power = requireNotNull(app.getSystemService(android.os.PowerManager::class.java))
        val notifications = requireNotNull(app.getSystemService(android.app.NotificationManager::class.java))
        val tracks = prepareTracks(gapless = true)
        launchQueue(tracks).use { scenario ->
            try {
                awaitPlaying(tracks.first().id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                switchToSettings(scenario)
                shell("input keyevent KEYCODE_SLEEP")
                await("Screen off") { !power.isInteractive }
                assertEquals("", shell("am send-trim-memory ${app.packageName} RUNNING_CRITICAL"))
                repeat(tracks.size * 3) { index ->
                    awaitPlaying(tracks[(index + 1) % tracks.size].id, timeoutMs = 35_000L)
                    assertFalse(power.isInteractive)
                    assertTrue(onMain {
                        PlaybackService.instance === service && app.playback.showPause.value &&
                            service.foregroundServiceType == ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
                    })
                    assertEquals(1, notifications.activeNotifications.count { it.id == 1 })
                }
            } finally {
                shell("input keyevent KEYCODE_WAKEUP")
                shell("wm dismiss-keyguard")
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun recoverableAudioSinkEventInBackgroundKeepsPlayingAndPreloadedItems() {
        val tracks = prepareTracks(gapless = true)
        launchQueue(tracks).use { scenario ->
            try {
                awaitPlaying(tracks.first().id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                await("The next item is preloaded") { service.player.mediaItemCount == 2 }
                switchToSettings(scenario)
                val position = onMain { service.player.currentPosition }
                await("Playback advances in the background") { service.player.currentPosition > position + 500 }
                val before = onMain {
                    val player = service.player
                    val items = List(player.mediaItemCount, player::getMediaItemAt)
                    // A renderer diagnostic can arrive without a fatal Player.Listener error.
                    player.analyticsCollector.onAudioSinkError(AudioSink.UnexpectedDiscontinuityException(400_000, 0))
                    items
                }
                assertEquals(before, onMain { List(service.player.mediaItemCount, service.player::getMediaItemAt) })
                await("The same item keeps advancing after the output diagnostic") {
                    service.player.isPlaying && service.playingTrackKey()?.id == tracks.first().id &&
                        service.player.currentPosition > position + 1_500
                }
                finishCurrentTrack()
                awaitPlaying(tracks[1].id)
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun permanentFocusLossCancelsTheDelayedQualitySwitch() {
        val song = prepareTracks(gapless = false).first()
        val manager = requireNotNull(app.getSystemService(AudioManager::class.java))
        val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setOnAudioFocusChangeListener { }.build()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val requested = CompletableDeferred<Unit>()
        val release = CompletableDeferred<Unit>()
        withOnlineFixtureQueue(listOf(song)) { scenario ->
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                SystemClock.sleep(1_200L)
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                            requested.complete(Unit)
                            release.await()
                            return ResolveOutcome.ok(SongUrlResult("asset:///playback-regression-silence.wav", level))
                        }
                    })
                    app.playback.playSong(song.id, song.name, quality = "standard", origin = PlayOrigin.QUALITY_SWITCH)
                }
                await("The old file continues while the new link is pending") {
                    requested.isCompleted && service.player.isPlaying
                }
                switchToSettings(scenario)
                assertEquals(AudioManager.AUDIOFOCUS_REQUEST_GRANTED, manager.requestAudioFocus(focus))
                await("Permanent loss stops playback") { !service.player.playWhenReady }
                release.complete(Unit)
                SystemClock.sleep(900L)
                assertFalse("New quality must not take audio focus back", onMain { service.player.playWhenReady })
                assertFalse(onMain { app.playback.showPause.value })
                assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                manager.abandonAudioFocusRequest(focus)
                main { app.playback.togglePlayPause() }
                awaitPlaying(song.id)
            } finally {
                manager.abandonAudioFocusRequest(focus)
                release.complete(Unit)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun changingQualityWhilePausedKeepsThePlayersPaused() {
        val song = prepareTracks(gapless = false).first()
        launchQueue(listOf(song)).use {
            val old = onMain { app.playback.currentQualityPreferenceIndex() }
            try {
                awaitPlaying(song.id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                main { app.playback.togglePlayPause() }
                await("User paused") { !service.player.playWhenReady }
                main { app.playback.setQualityPreference(if (old == 0) 2 else 0) }
                await("The new quality has settled") { !app.playback.isBuffering.value }
                SystemClock.sleep(400)
                assertFalse("Changing a setting must not resume playback", onMain { service.player.playWhenReady })
                assertFalse(onMain { app.playback.showPause.value })
                assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                main { app.playback.togglePlayPause() }
                awaitPlaying(song.id)
            } finally {
                main { app.playback.stopService() }
                app.getSharedPreferences("ncrust_settings", 0).edit().putInt("mobile_quality", old).apply()
            }
        }
    }

    @Test
    fun transientFocusInAnotherActivityResumesUnlessTheListenerPaused() {
        val song = prepareTracks(gapless = false).first()
        val manager = requireNotNull(app.getSystemService(AudioManager::class.java))
        val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
            .setOnAudioFocusChangeListener { }.build()
        launchQueue(listOf(song)).use { scenario ->
            try {
                awaitPlaying(song.id)
                switchToSettings(scenario)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                fun interrupt() {
                    assertEquals(AudioManager.AUDIOFOCUS_REQUEST_GRANTED, manager.requestAudioFocus(focus))
                    await("The player waits for audio focus") {
                        service.player.playWhenReady && !service.player.isPlaying &&
                            service.player.playbackSuppressionReason == Player.PLAYBACK_SUPPRESSION_REASON_TRANSIENT_AUDIO_FOCUS_LOSS
                    }
                }
                interrupt()
                val position = onMain { service.player.currentPosition }
                manager.abandonAudioFocusRequest(focus)
                awaitPlaying(song.id)
                await("Position continues after focus returns") { service.player.currentPosition > position + 500 }
                interrupt()
                withController { controller ->
                    main { controller.pause() }
                    await("Pause revokes the suppressed play request") { !service.player.playWhenReady }
                    manager.abandonAudioFocusRequest(focus)
                    SystemClock.sleep(750)
                    assertFalse(onMain { service.player.playWhenReady })
                }
            } finally {
                manager.abandonAudioFocusRequest(focus)
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun removingTaskWhileWaitingForRecoveryKeepsThePlaybackServiceAlive() {
        val song = prepareTracks(gapless = false).first()
        val requested = LinkedBlockingQueue<Long>()
        launchQueue(listOf(song)).use { scenario ->
            awaitPlaying(song.id)
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                main {
                    SourceRouter.register(object : MusicSourceProvider by originalSource {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            requested.add(song.id)
                            return SongUrlResult("asset:///playback-regression-silence.wav", level)
                        }
                    })
                    service.onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                    assertFalse(service.player.playWhenReady)
                }
                removeTask(scenario)
                val recoveredId: Long? = requested.poll(25, TimeUnit.SECONDS)
                assertEquals("The service should still request a recovery link", song.id, recoveredId)
                awaitPlaying(song.id)
                main { assertEquals(service, PlaybackService.instance) }
            } finally {
                main {
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun serviceRecoversTheQqTrackAfterAPlaybackErrorClearsItsMediaItem() {
        val previous = prepareTracks(gapless = false).first()
        val failedId = 961_016L
        val requested = LinkedBlockingQueue<SongItem>()
        val failed = LinkedBlockingQueue<Long>()
        val recoveredUrl = "asset:///playback-regression-silence.wav"
        launchQueue(listOf(previous)).use {
            awaitPlaying(previous.id)
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.QQMUSIC)) }
            val originalError = onMain { PlaybackService.onPlaybackError }
            try {
                val account = onMain {
                    QqAuthStore.replaceCookie(app, "uin=961016; qqmusic_key=fixture-old")
                    QqAuthStore.currentLoginGeneration()
                }
                val credential = QqAuthStore.currentAuthRevision()
                main {
                    val service = requireNotNull(PlaybackService.instance)
                    SourceRouter.register(object : MusicSourceProvider by originalSource {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            check(QqAuthStore.saveRenewedCookie(app, "uin=961016; qqmusic_key=fixture-new"))
                            QqRefreshStore.save(app, QqRefreshCredential(musicId = 961_016L, refreshKey = "fixture-renewed"))
                            requested.add(song)
                            return SongUrlResult(recoveredUrl, level)
                        }
                    })
                    PlaybackService.onPlaybackError = { songId, _, _ -> failed.add(songId) }
                    val missingFile = app.cacheDir.resolve("missing-recovery.wav").toURI().toString()
                    assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
                        .putExtra("url", missingFile)
                        .putExtra("songId", failedId)
                        .putExtra("sourceKey", MusicSource.QQMUSIC.key)
                        .putExtra("sourceId", "fixtureSongMid")
                        .putExtra("mediaId", "fixtureMediaMid")
                        .putExtra("title", "复活夹具")
                        .putExtra("startPositionMs", 2_000L)))
                }
                assertEquals(failedId, failed.poll(8, TimeUnit.SECONDS))
                main {
                    val service = requireNotNull(PlaybackService.instance)
                    assertFalse(service.hasPlayableItem())
                    service.onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                }
                val request = requireNotNull(requested.poll(22, TimeUnit.SECONDS)) {
                    "The service must request a new URL for the failed track"
                }
                assertEquals(failedId, request.id)
                assertEquals(MusicSource.QQMUSIC.key, request.source)
                assertEquals("fixtureSongMid", request.sourceId)
                assertEquals("fixtureMediaMid", request.mediaId)
                await("QQ fixture resumed from its checkpoint after renewing the same login") {
                    PlaybackService.instance?.let { service ->
                        service.playingTrackKey() == TrackKey(MusicSource.QQMUSIC, failedId) &&
                            service.player.isPlaying && service.player.currentPosition in 2_000L..5_000L
                    } == true
                }
                assertTrue(QqAuthStore.currentAuthRevision() > credential)
                assertEquals(account, QqAuthStore.currentLoginGeneration())
                assertFalse(QqAuthStore.saveRenewedCookie(app, "uin=961017; qqmusic_key=fixture-other"))
                assertEquals(961_016L, QqAuthStore.uin(app))
                QqAuthStore.replaceCookie(app, "uin=961017; qqmusic_key=fixture-other")
                assertTrue(QqAuthStore.currentLoginGeneration() > account)
            } finally {
                main {
                    PlaybackService.onPlaybackError = originalError
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                    QqAuthStore.clear(app)
                }
            }
        }
    }

    @Test
    fun mediaSessionPauseCancelsAnInFlightRecovery() {
        val song = prepareTracks(gapless = false).first()
        val started = LinkedBlockingQueue<Long>()
        val cancelled = LinkedBlockingQueue<Unit>()
        launchQueue(listOf(song)).use {
            awaitPlaying(song.id)
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val controllerFuture = onMain {
                val session = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, session).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                main {
                    SourceRouter.register(object : MusicSourceProvider by originalSource {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            started.add(song.id)
                            try {
                                awaitCancellation()
                            } finally {
                                cancelled.add(Unit)
                            }
                        }
                    })
                    requireNotNull(PlaybackService.instance).onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                }
                assertEquals(song.id, started.poll(22, TimeUnit.SECONDS))
                main { controller.pause() }
                assertEquals(Unit, cancelled.poll(5, TimeUnit.SECONDS))
                main { assertFalse(requireNotNull(PlaybackService.instance).player.playWhenReady) }
            } finally {
                main {
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun recoveryDiscardsTheLinkReturnedAfterTheSourceLoginChanges() {
        val song = prepareTracks(gapless = false).first()
        val attempts = LinkedBlockingQueue<Int>()
        val firstResult = CompletableDeferred<SongUrlResult>()
        val staleUrl = OfflineKeys.withKey("asset:///playback-regression-silence.wav", song.id, "standard")
        val currentUrl = "asset:///playback-regression-silence.wav"
        launchQueue(listOf(song)).use {
            awaitPlaying(song.id)
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                main {
                    SourceRouter.register(object : MusicSourceProvider by originalSource {
                        private var requestCount = 0

                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            val attempt = ++requestCount
                            attempts.add(attempt)
                            return if (attempt == 1) firstResult.await() else SongUrlResult(currentUrl, level)
                        }
                    })
                    requireNotNull(PlaybackService.instance).onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                }
                assertEquals(1, attempts.poll(25, TimeUnit.SECONDS))
                main {
                    CookieManager.advanceGeneration(app)
                    firstResult.complete(SongUrlResult(staleUrl, "standard"))
                }
                assertEquals("The new login must get its own recovery attempt", 2, attempts.poll(8, TimeUnit.SECONDS))
                await("Only the current login supplied the resumed media item") {
                    PlaybackService.instance?.let { service ->
                        service.player.isPlaying && service.playingTrackKey()?.id == song.id &&
                            service.player.currentMediaItem?.localConfiguration?.uri?.toString() == currentUrl
                    } == true
                }
                assertEquals(null, OfflineUrlStore.contentForUrl(app, staleUrl))
            } finally {
                main {
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun browseBatchDiscardsEarlierLinksWhenTheSourceLoginChanges() = runBlocking {
        val active = prepareTracks(gapless = false).first()
        val browseIds = listOf(961_026L, 961_027L)
        browseIds.forEach { assertTrue(OfflineAudioCache.removeSong(app, it)) }
        val items = browseIds.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val secondStarted = CompletableDeferred<Unit>()
        val releaseSecond = CompletableDeferred<Unit>()
        val firstUrl = OfflineKeys.withKey("asset:///playback-regression-silence.wav", browseIds[0], "standard")
        withOnlineFixtureQueue(listOf(active)) {
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                main {
                    SourceRouter.register(object : MusicSourceProvider by originalSource {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            if (song.id == browseIds[1]) {
                                secondStarted.complete(Unit)
                                releaseSecond.await()
                            }
                            val url = OfflineKeys.withKey("asset:///playback-regression-silence.wav", song.id, "standard")
                            return SongUrlResult(url, "standard")
                        }
                    })
                }
                val resolved = async(Dispatchers.Main) { service.resolveBrowseMediaItems(items) }
                try {
                    withTimeout(5_000L) { secondStarted.await() }
                    main { CookieManager.advanceGeneration(app) }
                    releaseSecond.complete(Unit)
                    val finished = withTimeout(5_000L) { resolved.await() }
                    assertTrue(finished.isEmpty())
                    assertEquals(null, OfflineUrlStore.contentForUrl(app, firstUrl))
                    val fresh = withContext(Dispatchers.Main) { service.resolveBrowseMediaItems(items) }
                    assertEquals(items.map { it.mediaId }, fresh.map { it.value.mediaId })
                    assertEquals(firstUrl, fresh.first().value.localConfiguration?.uri.toString())
                } finally {
                    releaseSecond.complete(Unit)
                }
            } finally {
                main {
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun browsePreviewChangesTrialStateOnlyWhenItsMediaItemTakesOver() = runBlocking {
        val song = prepareTracks(gapless = false).first()
        val previewUri = "asset:///playback-regression-silence.wav"
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        launchQueue(listOf(song)).use {
            awaitPlaying(song.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val full = onMain { requireNotNull(service.player.currentMediaItem) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                val preview = try {
                    setFixtureWifi(true)
                    withContext(Dispatchers.Main) {
                        settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult =
                                SongUrlResult(
                                    previewUri, "standard",
                                    playbackItem = PlaybackItem(
                                        url = previewUri, code = 200, level = "standard", fee = 1,
                                        freeTrialInfo = FreeTrialInfo(0, 15),
                                    ),
                                )
                        })
                        service.resolveBrowseMediaItems(listOf(MediaItem.Builder().setMediaId(full.mediaId).build())).single().value
                    }
                } finally {
                    setFixtureWifi(false)
                }
                main {
                    assertFalse("Resolving a preview must leave the full item classified as full", app.playback.currentIsTrial.value)
                    service.player.addMediaItem(preview)
                    assertFalse(app.playback.currentIsTrial.value)
                    service.player.seekToNextMediaItem()
                }
                await("The same track is marked as a preview when the preview item takes over") {
                    service.player.currentMediaItem?.localConfiguration?.uri?.toString() == previewUri &&
                        app.playback.currentIsTrial.value
                }
                main {
                    service.player.setMediaItem(full)
                    service.player.prepare()
                }
                await("The full item clears the preview state even when its track ID is unchanged") {
                    service.player.currentMediaItem?.localConfiguration?.uri == full.localConfiguration?.uri &&
                        !app.playback.currentIsTrial.value
                }
            } finally {
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
                }
            }
        }
    }

    @Test
    fun startingTheFirstOfTwoBrowseLinksKeepsItsOwnOfflineContent() = runBlocking {
        val active = prepareTracks(gapless = false).first()
        val songId = 961_042L
        assertTrue(OfflineAudioCache.removeSong(app, songId))
        val item = MediaItem.Builder().setMediaId("song:$songId").build()
        val urls = (1..2).map { version ->
            OfflineKeys.withKey("asset:///playback-regression-silence.wav?version=$version", songId, "standard")
        }
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                val resolved = withContext(Dispatchers.Main) {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        private var next = 0

                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            val url = urls[next++]
                            return SongUrlResult(
                                url, "standard",
                                playbackItem = PlaybackItem(url = url, code = 200, level = "standard", fee = next),
                            )
                        }
                    })
                    service.resolveBrowseMediaItems(listOf(item, item)).map { it.value }
                }
                assertEquals(2, OfflineUrlStore.contentForUrl(app, urls[1])?.fee)
                main {
                    service.player.setMediaItems(resolved)
                    service.player.prepare()
                }
                awaitPlaying(songId)
                val content = OfflineUrlStore.contentForUrl(app, urls[0])
                assertEquals("The playing file retains its full-content evidence", OfflineContent.FULL, content?.kind)
                assertEquals(1, content?.fee)
            } finally {
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun mediaSessionSkipsBrowsePreviewsAndKeepsTheRequestedFullTrackPosition() {
        val active = prepareTracks(gapless = false).first()
        val previewId = 961_030L
        val firstFullId = 961_031L
        val secondFullId = 961_032L
        val lastFullId = 961_033L
        val mediaItems = listOf(previewId, firstFullId, secondFullId, lastFullId)
            .map { MediaItem.Builder().setMediaId("song:$it").build() }
        val queue = listOf(mediaItems[0], mediaItems[1], mediaItems[0], mediaItems[2])
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = settings.getBoolean(TrialPlaybackSetting.KEY, TrialPlaybackSetting.DEFAULT)
        val uri = "asset:///playback-regression-silence.wav"
        withOnlineFixtureQueue(listOf(active)) {
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val controllerFuture = onMain {
                val session = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, session).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                val player = onMain { requireNotNull(PlaybackService.instance).player }
                main {
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult =
                            SongUrlResult(
                                uri, "standard",
                                playbackItem = PlaybackItem(
                                    url = uri, code = 200, level = "standard",
                                    freeTrialInfo = FreeTrialInfo(0, 15).takeIf { song.id == previewId },
                                ),
                            )
                    })
                    controller.setMediaItems(queue, 1, 9_000L)
                    controller.prepare()
                }
                await("The requested full track keeps its position and the preview is removed") {
                    player.currentMediaItem?.mediaId == "song:$firstFullId" &&
                        player.mediaItemCount == 2 && player.getMediaItemAt(1).mediaId == "song:$secondFullId" &&
                        player.currentPosition >= 9_000L
                }
                main {
                    controller.setMediaItems(queue, 2, 15_000L)
                    controller.prepare()
                }
                await("Selecting a preview starts the next full track at its own beginning") {
                    player.currentMediaItem?.mediaId == "song:$secondFullId" &&
                        player.mediaItemCount == 2 && player.currentMediaItemIndex == 1 &&
                        player.currentPosition < 5_000L
                }
                main { controller.addMediaItems(listOf(mediaItems.first(), mediaItems.last())) }
                await("Adding items appends only the full track") {
                    player.mediaItemCount == 3 && player.getMediaItemAt(2).mediaId == "song:$lastFullId"
                }
                main {
                    controller.setMediaItem(mediaItems.first())
                    controller.addMediaItem(mediaItems.last())
                }
                await("Rejecting a preview-only playlist leaves the active playlist in place") {
                    player.currentMediaItem?.mediaId == "song:$secondFullId" &&
                        player.mediaItemCount == 4 && player.getMediaItemAt(3).mediaId == "song:$lastFullId"
                }
            } finally {
                main {
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aControllerCanSelectPastADisabledPreviewAndAHangingTrack() {
        val active = prepareTracks(gapless = false).first()
        val tracks = (961_178L..961_180L).toList()
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val requested = LinkedBlockingQueue<Long>()
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                requested.add(song.id)
                                if (song.id == tracks[1]) awaitCancellation()
                                val clip = OfflineContent(OfflineContent.TRIAL, 0, 15).takeIf { song.id == tracks[0] }
                                return SongUrlResult("asset:///playback-regression-silence.wav", level, cachedContent = clip)
                            }
                        })
                        controller.setMediaItems(items, 0, 9_000L)
                        controller.prepare()
                    }
                    await("The later fallback is resolved within the budget", timeoutMs = 6_000L) { tracks.last() in requested }
                    awaitPlaying(tracks.last(), timeoutMs = 18_000L)
                    main {
                        assertEquals(1, service.player.mediaItemCount)
                        assertTrue(service.player.currentPosition < 3_000L)
                    }
                }
            } finally {
                main {
                    SourceRouter.register(original)
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun mediaSessionKeepsRecoveredQqPayloadForTheAppAndSavedState() {
        val active = prepareTracks(gapless = false).first()
        val songMid = "local-browse-song-mid"
        val fileMid = "local-browse-file-mid"
        val song = active.copy(
            id = SourceIds.qqId(961_034L, songMid), name = "QQ 车机测试",
            source = MusicSource.QQMUSIC.key, sourceId = songMid, mediaId = fileMid,
        )
        val uri = "asset:///playback-regression-silence.wav"
        val item = MediaItem.Builder().setMediaId(requireNotNull(SourceIds.mediaId(MusicSource.QQMUSIC, song.id))).build()
        val playlist = requireNotNull(LocalPlaylistRepository.createLocalOnly(app, "车机载荷夹具"))
        val requests = LinkedBlockingQueue<TrackKey>()
        try {
            requireNotNull(LocalPlaylistRepository.addTrack(app, playlist.key, song))
            withOnlineFixtureQueue(listOf(active)) {
                val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.QQMUSIC)) }
                val controllerFuture = onMain {
                    val session = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                    MediaController.Builder(app, session).buildAsync()
                }
                try {
                    val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                    main {
                        val player = requireNotNull(PlaybackService.instance).player
                        player.setMediaItem(item.buildUpon().setUri(uri).build())
                        player.prepare()
                    }
                    awaitPlaying(song.id)
                    main {
                        assertEquals(null, app.playback.currentTrackKey?.sourceId)
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                requests.add(TrackKey.ofSong(song))
                                return SongUrlResult(uri, "standard")
                            }
                        })
                        controller.setMediaItem(item)
                        controller.prepare()
                    }
                    val request = requireNotNull(requests.poll(5, TimeUnit.SECONDS))
                    assertEquals(songMid, request.sourceId)
                    assertEquals(fileMid, request.mediaId)
                    await("The route recovered by media browsing reaches the current song") {
                        app.playback.currentTrackKey?.sourceId == songMid &&
                            app.playback.currentTrackKey?.mediaId == fileMid
                    }
                    assertEquals(songMid, PlaybackStateManager.getSourceId(app))
                    assertEquals(fileMid, PlaybackStateManager.getMediaId(app))
                } finally {
                    main {
                        MediaController.releaseFuture(controllerFuture)
                        SourceRouter.register(original)
                        app.playback.stopService()
                    }
                }
            }
        } finally {
            assertTrue(LocalPlaylistRepository.deletePlaylist(app, playlist.key))
        }
    }

    @Test
    fun mediaControllerNavigatesItsOwnPlaylistWithoutFallingBackToTheAppQueue() {
        val local = prepareTracks(gapless = false)
        val remoteMiddle = 961_043L
        val items = listOf(local[0].id, remoteMiddle, local[1].id)
            .map { MediaItem.Builder().setMediaId("song:$it").build() }
        val uri = "asset:///playback-regression-silence.wav"
        val ended = LinkedBlockingQueue<Unit>()
        withOnlineFixtureQueue(local) {
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val originalEnded = onMain { PlaybackService.onPlaybackEnded }
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val controllerFuture = onMain {
                val session = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, session).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String) = SongUrlResult(uri, "standard")
                    })
                    PlaybackService.onPlaybackEnded = {
                        originalEnded?.invoke()
                        ended.add(Unit)
                    }
                    controller.setMediaItems(items)
                    controller.prepare()
                }
                await("The external playlist is installed") { service.player.mediaItemCount == 3 }
                main {
                    app.playback.invalidatePreload()
                    assertEquals("Revoking app preloads keeps the controller playlist", 3, service.player.mediaItemCount)
                    controller.seekToNextMediaItem()
                }
                awaitPlaying(remoteMiddle)
                main { controller.seekToPreviousMediaItem() }
                awaitPlaying(local[0].id)
                main { service.player.seekTo(2, service.player.duration - 1_500L) }
                assertEquals(Unit, ended.poll(8, TimeUnit.SECONDS))
                main {
                    assertEquals(Player.STATE_ENDED, service.player.playbackState)
                    assertEquals(local[1].id, app.playback.currentTrackKey?.id)
                    app.playback.queue.playAt(0)
                }
                awaitPlaying(local[0].id)
                main { controller.seekToNextMediaItem() }
                awaitPlaying(local[1].id)
            } finally {
                main {
                    PlaybackService.onPlaybackEnded = originalEnded
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun controllerPlaylistRevokesItemsAfterTheSourceLoginOrPreviewSettingChanges() {
        val active = prepareTracks(gapless = false).first()
        val preview = 961_064L
        val oldLink = 961_065L
        val auId = 961_066L
        val other = active.copy(id = SourceIds.biliId(auId), source = MusicSource.BILIBILI.key, sourceId = "au:$auId")
        val initial = listOf("song:${active.id}", "song:$preview", "song:$oldLink",
            requireNotNull(SourceIds.mediaId(MusicSource.BILIBILI, other.id)))
        val items = initial.map { MediaItem.Builder().setMediaId(it).build() }
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        val playlist = requireNotNull(LocalPlaylistRepository.createLocalOnly(app, "车机跨源夹具"))
        val uri = "asset:///playback-regression-silence.wav"
        try {
            settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
            requireNotNull(LocalPlaylistRepository.addTrack(app, playlist.key, other))
            withOnlineFixtureQueue(listOf(active)) {
                val originals = onMain {
                    listOf(MusicSource.NETEASE, MusicSource.BILIBILI).map { requireNotNull(SourceRouter.provider(it)) }
                }
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val controllerFuture = onMain {
                    val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                    MediaController.Builder(app, token).buildAsync()
                }
                try {
                    val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                    main {
                        for (source in originals) {
                            SourceRouter.register(object : MusicSourceProvider by source {
                                override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult = SongUrlResult(
                                    uri, level, playbackItem = PlaybackItem(
                                        url = uri, code = 200, freeTrialInfo = FreeTrialInfo(0, 15).takeIf { song.id == preview },
                                    ),
                                )
                            })
                        }
                        controller.setMediaItems(items)
                        controller.prepare()
                    }
                    await("All four controller items are installed") { service.player.mediaItemCount == initial.size }
                    main { settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply() }
                    await("Turning off previews withdraws the queued preview") {
                        service.player.mediaItemCount == 3 && service.player.getMediaItemAt(1).mediaId == "song:$oldLink"
                    }
                    main { CookieManager.advanceGeneration(app) }
                    await("Changing the account withdraws only the affected source's queued link") {
                        service.playingTrackKey()?.id == active.id && service.player.isPlaying &&
                            service.player.mediaItemCount == 2 && service.player.getMediaItemAt(1).mediaId == initial.last()
                    }
                    main { controller.seekToNextMediaItem() }
                    awaitPlaying(other.id)
                } finally {
                    main {
                        MediaController.releaseFuture(controllerFuture)
                        originals.forEach(SourceRouter::register)
                        app.playback.stopService()
                    }
                }
            }
        } finally {
            settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
            assertTrue(LocalPlaylistRepository.deletePlaylist(app, playlist.key))
        }
    }

    @Test
    fun addingToASingleControllerSelectionEstablishesItsOwnPlaylist() {
        val appTracks = prepareTracks(gapless = true)
        val first = appTracks.first().id
        val added = 961_082L
        val uri = "asset:///playback-regression-silence.wav"
        val carTitle = "车机单曲夹具"
        withOnlineFixtureQueue(appTracks) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val controllerFuture = onMain {
                val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, token).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String) = SongUrlResult(uri, level)
                    })
                    controller.setMediaItem(MediaItem.Builder().setMediaId("song:$first")
                        .setMediaMetadata(MediaMetadata.Builder().setTitle(carTitle).build()).build())
                    controller.prepare()
                }
                await("The controller plays its single selection") {
                    service.player.isPlaying && service.player.currentMediaItem?.browseDetails?.catalogMetadata?.title == carTitle
                }
                main { app.playback.queue.preloadCurrentSuccessor() }
                await("The app holds a preload while the controller has only selected one track") {
                    service.player.mediaItemCount == 2 && service.player.getMediaItemAt(1).mediaId == "song:${appTracks[1].id}"
                }
                main { controller.addMediaItem(MediaItem.Builder().setMediaId("song:$added").build()) }
                await("The controller append reaches the player") {
                    (0 until service.player.mediaItemCount).any { service.player.getMediaItemAt(it).mediaId == "song:$added" }
                }
                main {
                    app.playback.invalidatePreload()
                    assertEquals(listOf("song:$first", "song:$added"),
                        List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId })
                    controller.seekToNextMediaItem()
                }
                awaitPlaying(added)
                main { controller.seekToPreviousMediaItem() }
                awaitPlaying(first)
            } finally {
                main {
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aSlowEarlierLookupDoesNotBlockAnExplicitControllerSelection() {
        val appTrack = prepareTracks(gapless = false).first()
        val trackIds = listOf(961_090L, 961_091L, 961_092L)
        val items = trackIds.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val requests = LinkedBlockingQueue<Long>()
        withOnlineFixtureQueue(listOf(appTrack)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val controllerFuture = onMain {
                val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, token).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            requests.add(song.id)
                            if (song.id == trackIds.first()) awaitCancellation()
                            return SongUrlResult("asset:///playback-regression-silence.wav", level)
                        }
                    })
                    controller.setMediaItems(items, 1, 5_000L)
                    controller.prepare()
                }
                assertEquals(trackIds[1], requests.poll(5, TimeUnit.SECONDS))
                assertEquals(trackIds[2], requests.poll(5, TimeUnit.SECONDS))
                assertEquals(trackIds[0], requests.poll(5, TimeUnit.SECONDS))
                awaitPlaying(trackIds[1], timeoutMs = 8_000L)
                main {
                    assertEquals(2, service.player.mediaItemCount)
                    assertEquals(0, service.player.currentMediaItemIndex)
                    assertTrue(service.player.currentPosition >= 5_000L)
                    controller.seekToNextMediaItem()
                }
                awaitPlaying(trackIds[2])
            } finally {
                main {
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun anExplicitControllerSelectionStartsWhileTheNextLookupIsPending() =
        verifyControllerSuccessorLookup(switchDefaultRoute = false)

    @Test
    fun theDeferredControllerSuccessorFollowsTheNewDefaultRoute() =
        verifyControllerSuccessorLookup(switchDefaultRoute = true)

    private fun verifyControllerSuccessorLookup(switchDefaultRoute: Boolean) {
        val active = prepareTracks(gapless = false).first()
        val firstId = if (switchDefaultRoute) 962_225L else 961_134L
        val tracks = (firstId..firstId + 2L).toList()
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val releaseNext = CompletableDeferred<Unit>()
        val routes = DefaultNetworkObserver(app)
        val attempts = LinkedBlockingQueue<PlaybackNetworkRoute>()
        val firstLookup = CompletableDeferred<Unit>()
        val cancelled = CompletableDeferred<Unit>()
        launchQueue(listOf(active)).use {
            awaitPlaying(active.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                if (switchDefaultRoute) enableFixtureCellularDefault(routes) else setFixtureWifi(true)
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                if (song.id == tracks[2]) {
                                    if (switchDefaultRoute) {
                                        attempts.add(routes.snapshot())
                                        if (firstLookup.complete(Unit)) {
                                            try {
                                                awaitCancellation()
                                            } finally {
                                                cancelled.complete(Unit)
                                            }
                                        }
                                    }
                                    releaseNext.await()
                                }
                                return SongUrlResult("asset:///playback-regression-silence.wav", level)
                            }
                        })
                        controller.setMediaItems(items, 1, 5_000L)
                        controller.prepare()
                    }
                    awaitPlaying(tracks[1], timeoutMs = 8_000L)
                    main {
                        assertEquals(1, service.player.mediaItemCount)
                        assertTrue(service.player.currentPosition >= 5_000L)
                        assertEquals(tracks, PlaybackStateManager.controllerQueueForResume(app,
                            TrackKey.of(MusicSource.NETEASE.key, tracks[1]))?.tracks?.map { it.id })
                    }
                    if (switchDefaultRoute) {
                        assertTrue(attempts.poll(4, TimeUnit.SECONDS)?.isFixtureCellular() == true)
                        val before = onMain { service.player.currentPosition }
                        switchFixtureToWifiWhileOnline(routes)
                        await("The successor's lookup releases the old default route", timeoutMs = 4_000L) {
                            cancelled.isCompleted
                        }
                        assertTrue(attempts.poll(4, TimeUnit.SECONDS)?.usesWifi == true)
                        main {
                            assertEquals(tracks[1], service.playingTrackKey()?.id)
                            assertTrue(service.player.isPlaying && service.player.currentPosition >= before)
                        }
                    }
                    releaseNext.complete(Unit)
                    await("The remaining items join the selected controller list in order") {
                        List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } == tracks.map { "song:$it" }
                    }
                    main { controller.seekToNextMediaItem() }
                    awaitPlaying(tracks[2])
                }
            } finally {
                releaseNext.cancel()
                if (switchDefaultRoute) setFixtureRadio("data", enabled = false)
                setFixtureWifi(false)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aNewSourceLoginReopensThePendingControllerSelection() {
        val active = prepareTracks(gapless = false).first()
        val selected = 961_185L
        val requested = CompletableDeferred<Unit>()
        val cancelled = CompletableDeferred<Unit>()
        val silence = "asset:///playback-regression-silence.wav"
        assertTrue(OfflineAudioCache.removeSong(app, selected))
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        val previousAccount = CookieManager.snapshot().loginGeneration
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                val account = CookieManager.snapshot().loginGeneration
                                if (song.id == selected && account == previousAccount) {
                                    requested.complete(Unit)
                                    try {
                                        awaitCancellation()
                                    } finally {
                                        cancelled.complete(Unit)
                                    }
                                }
                                return SongUrlResult("$silence?login=$account", level)
                            }
                        })
                        controller.setMediaItem(MediaItem.Builder().setMediaId("song:$selected").build(), 6_000L)
                        controller.prepare()
                    }
                    await("The selected track first uses the old login") { requested.isCompleted }
                    val currentAccount = onMain {
                        CookieManager.advanceGeneration(app)
                        CookieManager.snapshot().loginGeneration
                    }
                    await("Changing the login cancels the old selection lookup", timeoutMs = 4_000L) { cancelled.isCompleted }
                    awaitPlaying(selected)
                    main {
                        assertEquals("$silence?login=$currentAccount", service.player.currentMediaItem?.localConfiguration?.uri?.toString())
                        assertTrue(service.player.currentPosition >= 6_000L)
                    }
                }
            } finally {
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun changingAccountsDuringControllerFillReopensItsPendingTracks() {
        val active = prepareTracks(gapless = false).first()
        val tracks = (961_151L..961_153L).toList()
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val successors = tracks.drop(1)
        var oldAccount = -1L
        val oldLookups = LinkedBlockingQueue<Long>()
        val cancelled = CompletableDeferred<Unit>()
        fun link(id: Long, revision: Long) = OfflineKeys.withKey(
            "asset:///playback-regression-silence.wav?revision=$revision", id, "standard",
        )
        tracks.forEach { assertTrue(OfflineAudioCache.removeSong(app, it)) }
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        oldAccount = CookieManager.snapshot().loginGeneration
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                val revision = CookieManager.snapshot().loginGeneration
                                if (revision == oldAccount && song.id in successors) {
                                    oldLookups.add(song.id)
                                    if (song.id == tracks[1]) {
                                        try {
                                            awaitCancellation()
                                        } finally {
                                            cancelled.complete(Unit)
                                        }
                                    }
                                }
                                return SongUrlResult(link(song.id, revision), "standard")
                            }
                        })
                        controller.setMediaItems(items, 0, 5_000L)
                        controller.prepare()
                    }
                    awaitPlaying(tracks[0])
                    assertEquals(successors.toSet(), List(2) { oldLookups.poll(5, TimeUnit.SECONDS) }.toSet())
                    val currentAccount = onMain {
                        CookieManager.advanceGeneration(app)
                        CookieManager.snapshot().loginGeneration
                    }
                    await("The stale pending lookup is cancelled", timeoutMs = 4_000L) { cancelled.isCompleted }
                    await("Both successors use the new login") {
                        service.playingTrackKey()?.id == tracks[0] && service.player.isPlaying && service.player.mediaItemCount == 3 &&
                            successors.map { link(it, currentAccount) } == (1..2).map {
                                service.player.getMediaItemAt(it).localConfiguration?.uri?.toString()
                            }
                    }
                    main {
                        assertEquals(link(tracks[0], oldAccount), service.player.currentMediaItem?.localConfiguration?.uri?.toString())
                        assertTrue(service.player.currentPosition >= 5_000L)
                        successors.forEach { assertEquals(null, OfflineUrlStore.contentForUrl(app, link(it, oldAccount))) }
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(tracks[1])
                }
            } finally {
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aControllerCanAdvanceToAReadyTrackWhileTheLaterLinkIsPending() {
        val active = prepareTracks(gapless = false).first()
        val tracks = (961_196L..961_198L).toList()
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val waiting = CompletableDeferred<Unit>()
        val release = CompletableDeferred<Unit>()
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                if (song.id == tracks.last()) {
                                    waiting.complete(Unit)
                                    release.await()
                                }
                                return SongUrlResult("asset:///playback-regression-silence.wav", level)
                            }
                        })
                        controller.setMediaItems(items)
                        controller.prepare()
                    }
                    awaitPlaying(tracks[0])
                    await("The later track is still being resolved") { waiting.isCompleted }
                    finishCurrentTrack()
                    awaitPlaying(tracks[1], timeoutMs = 5_000L)
                    await("The unresolved later track remains in the saved order") {
                        PlaybackStateManager.controllerQueueForResume(app, TrackKey.of(MusicSource.NETEASE.key, tracks[1]))
                            ?.let { it.index == 1 && it.tracks.map { song -> song.id } == tracks } == true
                    }
                    release.complete(Unit)
                    await("The late item arrives in its original position") {
                        controller.mediaItemCount == items.size && service.player.getMediaItemAt(2).mediaId == items.last().mediaId
                    }
                    main { controller.seekToNextMediaItem() }
                    awaitPlaying(tracks.last())
                }
            } finally {
                release.cancel()
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun anAppendDuringControllerFillKeepsTheOriginalPendingOrder() = verifyAppendDuringControllerFill(ControllerFillEdit.REPLACE_LINK)

    @Test
    fun removingAnAppendedControllerItemKeepsTheOriginalPendingTracks() = verifyAppendDuringControllerFill(ControllerFillEdit.REMOVE)

    @Test
    fun movingAnAppendedControllerItemKeepsTheOriginalPendingTracks() = verifyAppendDuringControllerFill(ControllerFillEdit.MOVE)

    @Test
    fun insertingBeforeTheCurrentControllerItemKeepsTheOriginalPendingTracks() =
        verifyAppendDuringControllerFill(ControllerFillEdit.INSERT)

    @Test
    fun replacingAnAppendedControllerItemKeepsTheOriginalPendingTracks() =
        verifyAppendDuringControllerFill(ControllerFillEdit.REPLACE_APPEND)

    private enum class ControllerFillEdit { REPLACE_LINK, REMOVE, MOVE, INSERT, REPLACE_APPEND }

    private fun verifyAppendDuringControllerFill(edit: ControllerFillEdit) {
        val active = prepareTracks(gapless = false).first()
        val tracks = (961_156L..961_159L).toList()
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val replacement = 962_379L
        val expected = when (edit) {
            ControllerFillEdit.REPLACE_LINK -> tracks
            ControllerFillEdit.REMOVE -> tracks.dropLast(1)
            ControllerFillEdit.MOVE, ControllerFillEdit.INSERT -> listOf(tracks[0], tracks[3], tracks[1], tracks[2])
            ControllerFillEdit.REPLACE_APPEND -> tracks.dropLast(1) + replacement
        }
        val waiting = CompletableDeferred<Unit>()
        val release = CompletableDeferred<Unit>()
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                if (song.id == tracks[2]) {
                                    waiting.complete(Unit)
                                    release.await()
                                }
                                return SongUrlResult("asset:///playback-regression-silence.wav", level)
                            }
                        })
                        controller.setMediaItems(items.take(3), 1, 5_000L)
                        controller.prepare()
                    }
                    awaitPlaying(tracks[1])
                    await("The original successor is still pending") { waiting.isCompleted }
                    val insert = edit == ControllerFillEdit.INSERT
                    main {
                        if (insert) controller.addMediaItem(0, items.last())
                        else controller.addMediaItem(items.last())
                    }
                    await("The appended item reaches the visible playlist") {
                        service.player.mediaItemCount == 2 &&
                            service.player.getMediaItemAt(if (insert) 0 else 1).mediaId == "song:${tracks.last()}"
                    }
                    fun savedOrder(ids: List<Long>): Boolean =
                        PlaybackStateManager.controllerQueueForResume(app, TrackKey.of(MusicSource.NETEASE.key, tracks[1]))
                            ?.let { it.index == ids.indexOf(tracks[1]) && it.tracks.map { song -> song.id } == ids } == true
                    if (!insert) {
                        await("The durable queue keeps the original pending entries before the append", 4_000L) { savedOrder(tracks) }
                    }
                    when (edit) {
                        ControllerFillEdit.REMOVE -> {
                            main { controller.removeMediaItem(1) }
                            await("The appended track is removed") { service.player.mediaItemCount == 1 }
                        }
                        ControllerFillEdit.MOVE -> {
                            main { controller.moveMediaItem(1, 0) }
                            await("The moved track is visible before the current track") {
                                service.player.getMediaItemAt(0).mediaId == "song:${tracks.last()}"
                            }
                        }
                        ControllerFillEdit.REPLACE_APPEND -> {
                            val item = MediaItem.Builder().setMediaId("song:$replacement").build()
                            main { controller.replaceMediaItems(1, 2, listOf(item)) }
                            await("The explicit replacement is visible after the current track") {
                                service.player.getMediaItemAt(1).mediaId == "song:$replacement"
                            }
                        }
                        ControllerFillEdit.REPLACE_LINK -> replaceCurrentControllerLink(service, tracks[1])
                        ControllerFillEdit.INSERT -> Unit
                    }
                    await("The edit retains the other saved tracks", 4_000L) { savedOrder(expected) }
                    release.complete(Unit)
                    await("The other tracks retain the original order") {
                        List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } == expected.map { "song:$it" }
                    }
                    main {
                        assertEquals(tracks[1], service.playingTrackKey()?.id)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(tracks[2])
                    if (edit == ControllerFillEdit.REPLACE_LINK || edit == ControllerFillEdit.REPLACE_APPEND) {
                        main { controller.seekToNextMediaItem() }
                        awaitPlaying(expected.last())
                    }
                }
            } finally {
                release.cancel()
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun disablingPreviewsDuringControllerFillKeepsTheOtherPendingTracks() {
        val active = prepareTracks(gapless = false).first()
        val tracks = (961_173L..961_177L).toList()
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val waiting = CompletableDeferred<Unit>()
        val release = CompletableDeferred<Unit>()
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previousPreviews = TrialPlaybackSetting.read(settings)
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                if (song.id == tracks[2]) {
                                    waiting.complete(Unit)
                                    release.await()
                                }
                                val clip = OfflineContent(OfflineContent.TRIAL, 60, 75).takeIf { song.id == tracks[3] }
                                return SongUrlResult("asset:///playback-regression-silence.wav", level, cachedContent = clip)
                            }
                        })
                        controller.setMediaItems(items.take(3), 1, 5_000L)
                        controller.prepare()
                    }
                    awaitPlaying(tracks[1])
                    await("A full successor is still being resolved") { waiting.isCompleted }
                    main { controller.addMediaItems(items.drop(3)) }
                    await("The preview and full append have reached the controller") { service.player.mediaItemCount == 3 }
                    main { settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply() }
                    val expected = tracks - tracks[3]
                    await("Removing the preview retains the unresolved tracks in the saved queue") {
                        service.player.mediaItemCount == 2 &&
                            PlaybackStateManager.controllerQueueForResume(app, TrackKey.of(MusicSource.NETEASE.key, tracks[1]))
                                ?.tracks?.map { it.id } == expected
                    }
                    release.complete(Unit)
                    await("All permitted tracks arrive in the original order") {
                        List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } ==
                            expected.map { "song:$it" }
                    }
                    main {
                        assertEquals(tracks[1], service.playingTrackKey()?.id)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(tracks[2])
                }
            } finally {
                release.cancel()
                main {
                    SourceRouter.register(original)
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, previousPreviews).apply()
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aControllerCanSelectAnOfflineTrackWithoutLookingUpItsProvider() = verifyControllerCachedSelection(online = false)

    @Test
    fun anUnavailableControllerReplacementKeepsTheExistingQueueItems() {
        val tracks = prepareTracks(gapless = false)
        val missing = 962_272L
        assertTrue(OfflineAudioCache.removeSong(app, missing))
        val items = tracks.map { MediaItem.Builder().setMediaId("song:${it.id}").build() }
        val replacement = MediaItem.Builder().setMediaId("song:$missing").build()
        launchQueue(listOf(tracks.first())).use {
            awaitPlaying(tracks.first().id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            fun playlistIds() = List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId }
            try {
                withController { controller ->
                    main {
                        controller.setMediaItems(items.take(2))
                        controller.prepare()
                        controller.play()
                    }
                    await("The original cached controller queue is installed") { playlistIds() == items.take(2).map { it.mediaId } }
                    main {
                        controller.replaceMediaItems(1, 2, listOf(replacement))
                        controller.addMediaItem(items.last())
                    }
                    await("The controller can still append a cached track") { playlistIds().lastOrNull() == items.last().mediaId }
                    main {
                        assertEquals(items.map { it.mediaId }, playlistIds())
                        controller.replaceMediaItems(1, 2, emptyList())
                    }
                    await("An explicit empty replacement still removes the requested track") {
                        playlistIds() == listOf(items.first().mediaId, items.last().mediaId)
                    }
                }
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun aLateQualityFailureKeepsThePlayingControllerQueueActive() {
        val (active, selected, successor) = prepareTracks(gapless = false)
        launchQueue(listOf(active)).use {
            awaitPlaying(active.id)
            try {
                withController { controller ->
                    main {
                        controller.setMediaItems(listOf(selected, successor).map {
                            MediaItem.Builder().setMediaId("song:${it.id}").build()
                        })
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(selected.id)
                    await("The controller queue is installed and eligible for restart") {
                        PlaybackService.instance?.player?.mediaItemCount == 2 &&
                            PlaybackStateManager.serviceResumeState(app)?.songId == selected.id
                    }
                    main {
                        val service = requireNotNull(PlaybackService.instance)
                        val failed = PlaybackCommands.intent(app)
                            .putExtra("action", "pause_failed")
                            .putExtra("playRevision", playRequestGeneration.current)
                        assertEquals(Service.START_STICKY, service.onStartCommand(failed, 0, 0))
                        assertTrue(service.player.isPlaying)
                        assertEquals(selected.id, PlaybackStateManager.serviceResumeState(app)?.songId)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(successor.id)
                }
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun anUncachedControllerSelectionWaitsForTheDefaultNetworkWithoutSkippingItsTrack() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.NETWORK)

    @Test
    fun anUncachedControllerSelectionStartsWhenItsAudioIsCachedWhileStillOffline() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.CACHE)

    @Test
    fun anAppendAfterAnOfflineSelectionFollowsTheNewSelection() =
        verifyAppendAfterOfflineSelection(SelectionAppendSource.ORIGINAL_CACHE)

    @Test
    fun anAppendAfterAnOfflineSelectionWaitsAgainWhenItsCacheIsRemoved() =
        verifyAppendAfterOfflineSelection(SelectionAppendSource.NEW_CACHE)

    @Test
    fun anAppendWithRemovedAudioGetsAFreshLinkWhenTheNetworkReturns() =
        verifyAppendAfterOfflineSelection(SelectionAppendSource.NETWORK)

    private enum class SelectionAppendSource { ORIGINAL_CACHE, NEW_CACHE, NETWORK }

    private fun verifyAppendAfterOfflineSelection(source: SelectionAppendSource) {
        val (current, appended) = prepareTracks(gapless = false)
        val selected = 962_374L + source.ordinal
        assertTrue(OfflineAudioCache.removeSong(app, selected))
        val requests = LinkedBlockingQueue<Long>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        launchQueue(listOf(current)).use {
            awaitPlaying(current.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                requests.add(song.id)
                                return if (source == SelectionAppendSource.NETWORK && NetworkAvailability.isOnline(app)) {
                                    SongUrlResult("asset:///playback-regression-silence.wav?refreshed-append=${song.id}", level)
                                } else null
                            }
                        })
                        controller.setMediaItem(MediaItem.Builder().setMediaId("song:$selected").build(), 2_000L)
                        controller.prepare()
                        controller.play()
                        controller.addMediaItem(MediaItem.Builder().setMediaId("song:${appended.id}").build())
                        controller.seekTo(0, 10_000L)
                    }
                    await("The old file keeps playing while the selection waits", 4_000L) {
                        service.playingTrackKey()?.id == current.id && service.player.currentPosition >= 10_000L
                    }
                    if (source != SelectionAppendSource.ORIGINAL_CACHE) assertTrue(OfflineAudioCache.removeSong(app, appended.id))
                    if (source == SelectionAppendSource.NETWORK) setFixtureWifi(true)
                    else cacheWholeFixtureThroughDataSource(selected, initiallyUsable = true)
                    awaitPlaying(selected)
                    if (source == SelectionAppendSource.NEW_CACHE) {
                        main { assertEquals("The removed file cannot enter the new timeline", 1, service.player.mediaItemCount) }
                        cacheWholeFixtureThroughDataSource(appended.id, initiallyUsable = true)
                    }
                    await("The append follows the newly selected track") {
                        service.player.mediaItemCount == 2 && service.player.getMediaItemAt(1).mediaId == "song:${appended.id}"
                    }
                    main { controller.seekToNextMediaItem() }
                    awaitPlaying(appended.id)
                    if (source == SelectionAppendSource.NETWORK) assertTrue("The append obtains a fresh link", appended.id in requests)
                    else assertTrue(requests.isEmpty())
                }
            } finally {
                if (source == SelectionAppendSource.NETWORK) setFixtureWifi(false)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, selected)
            }
        }
    }

    @Test
    fun aCachedControllerTrackKeepsItsUncachedSuccessorUntilTheNetworkReturns() =
        verifyOfflineControllerSuccessor(OfflineSuccessorFollowup.NETWORK)

    @Test
    fun anEndedControllerQueueAdvancesAfterItsUncachedSuccessorGetsTheNetwork() =
        verifyOfflineControllerSuccessor(OfflineSuccessorFollowup.ENDED_NETWORK)

    @Test
    fun anEndedControllerQueueAdvancesAfterItsUncachedSuccessorGetsAudioWhileOffline() =
        verifyOfflineControllerSuccessor(OfflineSuccessorFollowup.ENDED_CACHE)

    @Test
    fun aCachedAppendDoesNotStartBeforeTheOriginalOfflineSuccessor() =
        verifyAppendBehindWaitingSuccessor(WaitingSuccessorFollowup.CACHE)

    @Test
    fun aCachedAppendCanStartAfterTheOriginalSuccessorWaitExpires() =
        verifyAppendBehindWaitingSuccessor(WaitingSuccessorFollowup.DEADLINE)

    @Test
    fun aCachedAppendBehindAnOfflineSuccessorSurvivesServiceRecreation() =
        verifyAppendBehindWaitingSuccessor(WaitingSuccessorFollowup.RESTART)

    @Test
    fun anAppendBehindAnOfflineSuccessorWaitsAgainWhenItsCacheIsRemoved() =
        verifyAppendBehindWaitingSuccessor(WaitingSuccessorFollowup.EVICTION)

    @Test
    fun anAppendStillWaitsForTheOriginalSuccessorAfterTheNetworkReturns() =
        verifyAppendBehindWaitingSuccessor(WaitingSuccessorFollowup.NETWORK)

    @Test
    fun anAppendStaysBehindTheOriginalSuccessorWhenTheCurrentSourceChanges() =
        verifyAppendBehindWaitingSuccessor(WaitingSuccessorFollowup.REPLACE_LINK)

    @Test
    fun restoringEarlierTracksDoesNotHoldAnAppendAfterTheOriginalSuccessor() {
        val (warmup, current, appended) = prepareTracks(gapless = false)
        val history = 962_377L
        val successor = 962_378L
        assertTrue(OfflineAudioCache.removeSong(app, history))
        assertTrue(OfflineAudioCache.removeSong(app, successor))
        val queryingHistory = CompletableDeferred<Unit>()
        val releaseHistory = CompletableDeferred<Unit>()
        val finishedHistory = CompletableDeferred<Unit>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        launchQueue(listOf(warmup)).use {
            awaitPlaying(warmup.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            fun timeline() = List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                if (song.id == history) {
                                    queryingHistory.complete(Unit)
                                    try {
                                        releaseHistory.await()
                                    } finally {
                                        finishedHistory.complete(Unit)
                                    }
                                }
                                return SongUrlResult("asset:///playback-regression-silence.wav?history=${song.id}", level)
                            }
                        })
                        val items = listOf(history, current.id, successor).map {
                            MediaItem.Builder().setMediaId("song:$it").build()
                        }
                        controller.setMediaItems(items, 1, 0L)
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(current.id)
                    main {
                        controller.addMediaItem(MediaItem.Builder().setMediaId("song:${appended.id}").build())
                        controller.seekTo(0, 10_000L)
                    }
                    await("The cached append has been accepted behind the original successor", 4_000L) {
                        service.player.currentPosition >= 10_000L && service.player.mediaItemCount == 1
                    }
                    finishCurrentTrack()
                    await("The current track ends while offline") { service.player.playbackState == Player.STATE_ENDED }
                    setFixtureWifi(true)
                    awaitPlaying(successor)
                    await("The earlier track is still being resolved", 4_000L) { queryingHistory.isCompleted }
                    val ready = listOf(current.id, successor, appended.id).map { "song:$it" }
                    await("The ready append is visible while the earlier track is still resolving", 4_000L) { timeline() == ready }
                    assertFalse("The earlier lookup was still active when the append became visible", finishedHistory.isCompleted)
                    releaseHistory.complete(Unit)
                    await("The history is restored at the front of the queue") { timeline() == listOf("song:$history") + ready }
                }
            } finally {
                releaseHistory.cancel()
                setFixtureWifi(false)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, history)
                OfflineAudioCache.removeSong(app, successor)
            }
        }
    }

    private enum class WaitingSuccessorFollowup { CACHE, DEADLINE, RESTART, EVICTION, NETWORK, REPLACE_LINK }

    private fun verifyAppendBehindWaitingSuccessor(followup: WaitingSuccessorFollowup) {
        val (warmup, current, appended) = prepareTracks(gapless = false)
        val successor = 962_368L + followup.ordinal
        val expectedQueue = listOf(current.id, successor, appended.id)
        val reconnects = followup == WaitingSuccessorFollowup.NETWORK
        val successorArrives = followup != WaitingSuccessorFollowup.DEADLINE
        assertTrue(OfflineAudioCache.removeSong(app, successor))
        val requests = LinkedBlockingQueue<Long>()
        val requestedSuccessor = CompletableDeferred<Unit>()
        val releaseSuccessor = CompletableDeferred<Unit>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        launchQueue(listOf(warmup)).use { scenario ->
            awaitPlaying(warmup.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                requests.add(song.id)
                                if (!reconnects) return null
                                if (song.id == successor) {
                                    requestedSuccessor.complete(Unit)
                                    releaseSuccessor.await()
                                }
                                return SongUrlResult("asset:///playback-regression-silence.wav?reconnected=${song.id}", level)
                            }
                        })
                        val selected = listOf(current.id, successor).map { MediaItem.Builder().setMediaId("song:$it").build() }
                        controller.setMediaItems(selected)
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(current.id)
                    if (reconnects) {
                        setFixtureWifi(true)
                        await("The original successor starts its lookup after reconnecting", 4_000L) { requestedSuccessor.isCompleted }
                    }
                    main {
                        controller.addMediaItem(MediaItem.Builder().setMediaId("song:${appended.id}").build())
                        controller.seekTo(0, 10_000L)
                    }
                    await("A seek after the append reaches the current track promptly", 4_000L) { service.player.currentPosition >= 10_000L }
                    if (followup == WaitingSuccessorFollowup.RESTART) {
                        await("The held cached append is part of the saved queue", 4_000L) {
                            PlaybackStateManager.controllerQueueForResume(app, TrackKey.ofSong(current))
                                ?.tracks?.map { it.id } == expectedQueue
                        }
                        return@withController
                    }
                    if (followup == WaitingSuccessorFollowup.EVICTION) assertTrue(OfflineAudioCache.removeSong(app, appended.id))
                    if (followup == WaitingSuccessorFollowup.REPLACE_LINK) replaceCurrentControllerLink(service, current.id)
                    finishCurrentTrack()
                    await("The queue waits on its original successor after the current track ends", 5_000L) {
                        service.player.playbackState == Player.STATE_ENDED && service.playingTrackKey()?.id == current.id
                    }
                    if (reconnects) releaseSuccessor.complete(Unit)
                    else if (successorArrives) cacheWholeFixtureThroughDataSource(successor, initiallyUsable = true)
                    awaitPlaying(if (successorArrives) successor else appended.id, timeoutMs = 18_000L)
                    if (followup == WaitingSuccessorFollowup.EVICTION) {
                        assertEquals(null, requests.poll(700, TimeUnit.MILLISECONDS))
                        main { assertEquals("The removed file cannot follow the successor yet", 2, service.player.mediaItemCount) }
                        cacheWholeFixtureThroughDataSource(appended.id, initiallyUsable = true)
                    }
                    val expected = if (successorArrives) expectedQueue else listOf(current.id, appended.id)
                    await("The visible queue preserves the original order") {
                        List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } == expected.map { "song:$it" }
                    }
                    if (reconnects) assertTrue(successor in requests)
                    else assertTrue(requests.isEmpty())
                }
                if (followup == WaitingSuccessorFollowup.RESTART) {
                    removeTask(scenario)
                    main { service.stopSelf() }
                    await("The original controller service has stopped") { PlaybackService.instance == null }
                    val recreated = startServiceForSystemCallback(Service.START_STICKY)
                    awaitPlaying(current.id)
                    main { assertTrue(recreated.player.currentPosition >= 10_000L) }
                    cacheWholeFixtureThroughDataSource(successor, initiallyUsable = true)
                    await("The restarted service restores the original successor and append in order") {
                        List(recreated.player.mediaItemCount) { recreated.player.getMediaItemAt(it).mediaId } == expectedQueue.map { "song:$it" }
                    }
                    assertTrue(requests.isEmpty())
                }
            } finally {
                if (reconnects) setFixtureWifi(false)
                releaseSuccessor.cancel()
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, successor)
            }
        }
    }

    @Test
    fun aPartiallyCachedControllerTailKeepsItsUnresolvedTrackUntilAudioArrives() =
        verifyPartiallyCachedControllerTail(lateAudioArrives = true)

    @Test
    fun aPartiallyCachedControllerTailKeepsItsReadyTracksPastTheLookupDeadline() =
        verifyPartiallyCachedControllerTail(lateAudioArrives = false)

    private fun verifyPartiallyCachedControllerTail(lateAudioArrives: Boolean) {
        val (warmup, current, successor) = prepareTracks(gapless = false)
        val firstTail = if (lateAudioArrives) 962_360L else 962_363L
        val missing = firstTail + 1
        val last = firstTail + 2
        assertTrue(OfflineAudioCache.removeSong(app, missing))
        cacheWholeFixtureThroughDataSource(firstTail, initiallyUsable = true)
        cacheWholeFixtureThroughDataSource(last, initiallyUsable = true)
        val tracks = listOf(current.id, successor.id, firstTail, missing, last)
        val requests = LinkedBlockingQueue<Long>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        launchQueue(listOf(warmup)).use {
            awaitPlaying(warmup.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            fun installed() = List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                requests.add(song.id)
                                return null
                            }
                        })
                        controller.setMediaItems(tracks.map { MediaItem.Builder().setMediaId("song:$it").build() })
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(current.id)
                    await("The ready prefix is attached while the later source waits", 4_000L) {
                        installed().take(3) == tracks.take(3).map { "song:$it" }
                    }
                    main { controller.seekTo(2, 0L) }
                    awaitPlaying(firstTail)
                    if (lateAudioArrives) cacheWholeFixtureThroughDataSource(missing, initiallyUsable = true)
                    val expected = if (lateAudioArrives) tracks else tracks.filterNot { it == missing }
                    await("The original tail is completed in order", 18_000L) { installed() == expected.map { "song:$it" } }
                    main {
                        assertEquals(firstTail, service.playingTrackKey()?.id)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(if (lateAudioArrives) missing else last)
                    assertTrue(requests.isEmpty())
                }
            } finally {
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                listOf(firstTail, missing, last).forEach { OfflineAudioCache.removeSong(app, it) }
            }
        }
    }

    private enum class OfflineSuccessorFollowup { NETWORK, ENDED_NETWORK, ENDED_CACHE }

    @Test
    fun anOfflineControllerAppendJoinsTheQueueWhenTheNetworkReturns() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.NETWORK)

    @Test
    fun anOfflineControllerAppendJoinsTheQueueWhenItsAudioIsCached() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.CACHE)

    @Test
    fun theAppendingControllerCanPauseWhileTheSourceIsUnavailable() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.PAUSE)

    @Test
    fun anOfflineIndexedControllerInsertionKeepsItsRequestedPosition() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.INDEXED)

    @Test
    fun anOfflineControllerAppendAfterASingleTrackEndsContinuesPlayback() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.ENDED)

    @Test
    fun anOfflineControllerAppendSurvivesRemovalOfThePreviousTail() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.REMOVE_TAIL)

    @Test
    fun clearingTheControllerQueueCancelsAnOfflineAppendBeforeTheNetworkReturns() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.CLEAR_QUEUE)

    @Test
    fun anOfflineControllerAppendSurvivesAReplacementSourceForTheCurrentTrack() =
        verifyOfflineControllerAppend(OfflineAppendFollowup.REPLACE_LINK)

    private enum class OfflineAppendFollowup { NETWORK, CACHE, PAUSE, INDEXED, ENDED, REMOVE_TAIL, CLEAR_QUEUE, REPLACE_LINK }

    private fun verifyOfflineControllerAppend(followup: OfflineAppendFollowup) {
        val (warmup, current, successor) = prepareTracks(gapless = false)
        val appended = 962_320L + followup.ordinal
        assertTrue(OfflineAudioCache.removeSong(app, appended))
        val requests = LinkedBlockingQueue<Long>()
        val originalIds = when (followup) {
            OfflineAppendFollowup.ENDED, OfflineAppendFollowup.REPLACE_LINK -> listOf(current.id)
            else -> listOf(current.id, successor.id)
        }
        val ids = originalIds + appended
        val items = ids.map { MediaItem.Builder().setMediaId("song:$it").build() }
        launchQueue(listOf(warmup)).use {
            awaitPlaying(warmup.id)
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                requests.add(song.id)
                                return SongUrlResult("asset:///playback-regression-silence.wav?offline-append", level)
                            }
                        })
                        controller.setMediaItems(items.dropLast(1))
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(current.id)
                    await("The cached originals are ready") { service.player.mediaItemCount == originalIds.size }
                    main {
                        if (followup == OfflineAppendFollowup.INDEXED) controller.addMediaItem(1, items.last())
                        else controller.addMediaItem(items.last())
                    }
                    assertEquals("An offline append must not call the source", null, requests.poll(1, TimeUnit.SECONDS))
                    main { assertEquals(originalIds.size, service.player.mediaItemCount) }
                    if (followup == OfflineAppendFollowup.PAUSE) {
                        main { controller.pause() }
                        await("The same controller can pause promptly", 4_000L) { !service.player.playWhenReady }
                        setFixtureWifi(true)
                        assertEquals("Pause cancels the pending append", null, requests.poll(2, TimeUnit.SECONDS))
                        main { assertEquals(originalIds.size, service.player.mediaItemCount) }
                        return@withController
                    }
                    if (followup == OfflineAppendFollowup.CLEAR_QUEUE) {
                        main { controller.removeMediaItems(0, originalIds.size) }
                        await("The controller queue is cleared") { service.player.mediaItemCount == 0 }
                        setFixtureWifi(true)
                        assertEquals("The cleared queue cannot request its waiting append", null, requests.poll(3, TimeUnit.SECONDS))
                        main { assertEquals(0, service.player.mediaItemCount) }
                        return@withController
                    }
                    if (followup == OfflineAppendFollowup.REMOVE_TAIL) {
                        main { controller.removeMediaItem(1) }
                        await("The older tail is removed while the current track stays") {
                            service.player.mediaItemCount == 1 && service.playingTrackKey()?.id == current.id
                        }
                    }
                    if (followup == OfflineAppendFollowup.ENDED) {
                        finishCurrentTrack()
                        await("The current item ends while the append waits") { service.player.playbackState == Player.STATE_ENDED }
                        main { service.onTaskRemoved(null) }
                    }
                    if (followup == OfflineAppendFollowup.REPLACE_LINK) {
                        replaceCurrentControllerLink(service, current.id)
                    }
                    if (followup == OfflineAppendFollowup.NETWORK) {
                        setFixtureWifi(true)
                        assertTrue("The restored default route requests the appended track", requests.poll(5, TimeUnit.SECONDS) == appended)
                    } else cacheWholeFixtureThroughDataSource(appended, initiallyUsable = true)
                    val expected = when (followup) {
                        OfflineAppendFollowup.INDEXED -> listOf(current.id, appended, successor.id)
                        OfflineAppendFollowup.REMOVE_TAIL -> listOf(current.id, appended)
                        else -> ids
                    }
                    await("The edit keeps its requested position") {
                        List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } == expected.map { "song:$it" }
                    }
                    if (followup != OfflineAppendFollowup.ENDED) {
                        main {
                            assertEquals(current.id, service.playingTrackKey()?.id)
                            controller.seekTo(expected.indexOf(appended), 0L)
                        }
                    }
                    awaitPlaying(appended)
                    assertTrue(requests.isEmpty())
                }
            } finally {
                setFixtureWifi(false)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, appended)
            }
        }
    }

    @Test
    fun anOfflineIndexedBatchKeepsAnUncachedItemBeforeItsCachedNeighbor() =
        verifyOfflineAppendOrder(OfflineAppendOrder.INDEXED_WITH_CACHE)

    @Test
    fun anOfflineAppendBatchKeepsAnEarlierItemWhenALaterFileArrivesFirst() =
        verifyOfflineAppendOrder(OfflineAppendOrder.BATCH_LATER_READY)

    @Test
    fun consecutiveOfflineAppendsKeepOrderWhenTheEarlierFileArrivesFirst() =
        verifyOfflineAppendOrder(OfflineAppendOrder.SEPARATE_EARLIER_READY)

    @Test
    fun consecutiveOfflineAppendsKeepOrderWhenTheLaterFileArrivesFirst() =
        verifyOfflineAppendOrder(OfflineAppendOrder.SEPARATE_LATER_READY)

    @Test
    fun anOfflineReplacementDoesNotTurnItsMissingItemIntoAnAppend() =
        verifyOfflineAppendOrder(OfflineAppendOrder.REPLACE_WITH_CACHE)

    private fun replaceCurrentControllerLink(service: PlaybackService, songId: Long) {
        val replacement = "asset:///playback-regression-silence.wav?replace-waiting-append"
        main {
            assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
                .putExtra("songId", songId).putExtra("url", replacement)))
        }
        await("The retained controller track plays its new source") {
            service.player.currentMediaItem?.localConfiguration?.uri?.toString() == replacement &&
                service.playingTrackKey()?.id == songId && service.player.isPlaying
        }
    }

    private enum class OfflineAppendOrder {
        INDEXED_WITH_CACHE, BATCH_LATER_READY, SEPARATE_EARLIER_READY, SEPARATE_LATER_READY, REPLACE_WITH_CACHE,
    }

    private fun verifyOfflineAppendOrder(order: OfflineAppendOrder) {
        val (warmup, current, successor) = prepareTracks(gapless = false)
        val first = 962_340L + 2 * order.ordinal
        val second = first + 1
        assertTrue(OfflineAudioCache.removeSong(app, first))
        assertTrue(OfflineAudioCache.removeSong(app, second))
        val indexed = order == OfflineAppendOrder.INDEXED_WITH_CACHE
        val replacing = order == OfflineAppendOrder.REPLACE_WITH_CACHE
        val secondStartsCached = indexed || replacing
        if (secondStartsCached) cacheWholeFixtureThroughDataSource(second, initiallyUsable = true)
        val requests = LinkedBlockingQueue<Long>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val originals = listOf(current.id, successor.id)
        val edit = listOf(first, second).map { MediaItem.Builder().setMediaId("song:$it").build() }
        val barrier = MediaItem.Builder().setMediaId("song:${warmup.id}").build()
        launchQueue(listOf(warmup)).use {
            awaitPlaying(warmup.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            fun playlistMatches(ids: List<Long>): Boolean =
                List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } == ids.map { "song:$it" }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                requests.add(song.id)
                                return null
                            }
                        })
                        controller.setMediaItems(originals.map { MediaItem.Builder().setMediaId("song:$it").build() })
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(current.id)
                    await("The original queue is complete") { playlistMatches(originals) }
                    main {
                        when (order) {
                            OfflineAppendOrder.INDEXED_WITH_CACHE -> controller.addMediaItems(1, edit)
                            OfflineAppendOrder.REPLACE_WITH_CACHE -> controller.replaceMediaItems(1, 2, edit)
                            OfflineAppendOrder.BATCH_LATER_READY -> controller.addMediaItems(edit)
                            else -> edit.forEach(controller::addMediaItem)
                        }
                        if (!secondStartsCached) controller.addMediaItem(barrier)
                    }
                    if (replacing) {
                        await("The cached replacement is used immediately") { playlistMatches(listOf(current.id, second)) }
                        cacheWholeFixtureThroughDataSource(first, initiallyUsable = true)
                        main { controller.addMediaItem(barrier) }
                        await("The rest of the replacement stays out of the queue") {
                            playlistMatches(listOf(current.id, second, warmup.id))
                        }
                        return@withController
                    }
                    if (indexed) {
                        await("The already cached item is inserted immediately at the requested index", 4_000L) {
                            playlistMatches(listOf(current.id, second, successor.id))
                        }
                    } else {
                        await("The cached marker is appended while the earlier commands wait", 4_000L) {
                            playlistMatches(originals + warmup.id)
                        }
                        val firstAvailable = if (order == OfflineAppendOrder.SEPARATE_EARLIER_READY) first else second
                        cacheWholeFixtureThroughDataSource(firstAvailable, initiallyUsable = true)
                        await("The first available file appears before the marker", 4_000L) {
                            playlistMatches(originals + listOf(firstAvailable, warmup.id))
                        }
                    }
                    val lastAvailable = if (order == OfflineAppendOrder.SEPARATE_EARLIER_READY) second else first
                    cacheWholeFixtureThroughDataSource(lastAvailable, initiallyUsable = true)
                    val expected = if (indexed) listOf(current.id, first, second, successor.id)
                        else originals + listOf(first, second, warmup.id)
                    await("All requested appends keep their original order") { playlistMatches(expected) }
                    assertTrue(requests.isEmpty())
                }
            } finally {
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, first)
                OfflineAudioCache.removeSong(app, second)
            }
        }
    }

    private fun verifyOfflineControllerSuccessor(followup: OfflineSuccessorFollowup) {
        val (warmup, current) = prepareTracks(gapless = false)
        val successor = 962_266L + followup.ordinal
        assertTrue(OfflineAudioCache.removeSong(app, successor))
        val requests = LinkedBlockingQueue<Long>()
        launchQueue(listOf(warmup)).use {
            awaitPlaying(warmup.id)
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val service = onMain { requireNotNull(PlaybackService.instance) }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                requests.add(song.id)
                                return SongUrlResult("asset:///playback-regression-silence.wav?offline-successor", level)
                            }
                        })
                        controller.setMediaItems(listOf(current.id, successor).map {
                            MediaItem.Builder().setMediaId("song:$it").build()
                        })
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(current.id)
                    assertEquals("The successor must stay local during the outage", null, requests.poll(1, TimeUnit.SECONDS))
                    main { assertEquals(1, service.player.mediaItemCount) }
                    if (followup != OfflineSuccessorFollowup.NETWORK) {
                        finishCurrentTrack()
                        await("The first track ends while its successor is still unavailable") {
                            service.player.playbackState == Player.STATE_ENDED
                        }
                    }
                    if (followup == OfflineSuccessorFollowup.ENDED_CACHE) {
                        cacheWholeFixtureThroughDataSource(successor, initiallyUsable = true)
                    } else {
                        setFixtureWifi(true)
                        assertEquals(successor, requests.poll(5, TimeUnit.SECONDS))
                    }
                    await("The missing successor joins the original controller queue") { service.player.mediaItemCount == 2 }
                    if (followup == OfflineSuccessorFollowup.NETWORK) {
                        main {
                            assertEquals(current.id, service.playingTrackKey()?.id)
                            controller.seekToNextMediaItem()
                        }
                    }
                    awaitPlaying(successor)
                    main {
                        assertEquals(
                            listOf("song:${current.id}", "song:$successor"),
                            List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId },
                        )
                    }
                }
            } finally {
                setFixtureWifi(false)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, successor)
            }
        }
    }

    @Test
    fun pausingAnOfflineControllerSelectionCancelsItBeforeTheNetworkReturns() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.PAUSE)

    @Test
    fun pausingAnOfflineControllerSelectionAlsoCancelsAPlayQueuedInALaterInteraction() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.PAUSE_AFTER_PLAY)

    @Test
    fun aNewerControllerSelectionTakesOverTheOfflineWait() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.REPLACE)

    @Test
    fun theSelectingControllerCanPauseAnOfflineSelection() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.SAME_CONTROLLER_PAUSE)

    @Test
    fun theSelectingControllerCanReplaceAnOfflineSelection() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.SAME_CONTROLLER_REPLACE)

    @Test
    fun clearingTheTimelineCancelsAnOfflineSelectionBeforeTheNetworkReturns() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.CLEAR_QUEUE)

    @Test
    fun removingTheLastItemByReplacementCancelsAnOfflineSelection() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.EMPTY_REPLACEMENT)

    @Test
    fun legacyPlayFromMediaIdStartsTheWaitingSelectionWhenItReceivesAudio() {
        val active = prepareTracks(gapless = false).first()
        val selected = 962_297L
        assertTrue(OfflineAudioCache.removeSong(app, selected))
        launchQueue(listOf(active)).use {
            awaitPlaying(active.id)
            withController { controller -> main { controller.pause() } }
            await("The original track is paused") { PlaybackService.instance?.player?.playWhenReady == false }
            val connected = CountDownLatch(1)
            val browser = onMain {
                PlatformMediaBrowser(app, ComponentName(app, PlaybackService::class.java),
                    object : PlatformMediaBrowser.ConnectionCallback() {
                        override fun onConnected() = connected.countDown()
                    }, null,
                ).apply { connect() }
            }
            try {
                assertTrue("The platform browser connects to the playback service", connected.await(8, TimeUnit.SECONDS))
                main {
                    PlatformMediaController(app, browser.sessionToken).transportControls.playFromMediaId("song:$selected", null)
                }
                SystemClock.sleep(1_200L)
                main {
                    val service = requireNotNull(PlaybackService.instance)
                    assertEquals(active.id, service.playingTrackKey()?.id)
                    assertFalse(service.player.playWhenReady)
                }
                cacheWholeFixtureThroughDataSource(selected, initiallyUsable = true)
                awaitPlaying(selected)
            } finally {
                main {
                    browser.disconnect()
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, selected)
            }
        }
    }

    @Test
    fun aWaitingOfflineControllerSelectionRevokesTheOlderTracksAutomaticRestart() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.OLD_RESTART)

    @Test
    fun aWaitingOfflineControllerSelectionSurvivesTheEndOfTheOlderPhoneTrack() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.OLD_PHONE_END)

    @Test
    fun aWaitingOfflineControllerSelectionSurvivesTheEndOfTheOlderTrackWithPreload() =
        verifyUncachedOfflineControllerSelection(OfflineSelectionFollowup.OLD_PHONE_END_WITH_PRELOAD)

    private enum class OfflineSelectionFollowup {
        NETWORK, CACHE, PAUSE, REPLACE, OLD_RESTART, PAUSE_AFTER_PLAY, SAME_CONTROLLER_PAUSE, SAME_CONTROLLER_REPLACE,
        OLD_PHONE_END, OLD_PHONE_END_WITH_PRELOAD, CLEAR_QUEUE, EMPTY_REPLACEMENT,
    }

    private fun verifyUncachedOfflineControllerSelection(followup: OfflineSelectionFollowup) {
        val gapless = followup == OfflineSelectionFollowup.OLD_PHONE_END_WITH_PRELOAD
        val testOldTrackEnding = gapless || followup == OfflineSelectionFollowup.OLD_PHONE_END
        val (active, successor) = prepareTracks(gapless)
        val selected = 962_280L + followup.ordinal
        assertTrue(OfflineAudioCache.removeSong(app, selected))
        val requests = LinkedBlockingQueue<Pair<Long, Boolean>>()
        launchQueue(if (testOldTrackEnding) listOf(active, successor) else listOf(active)).use {
            awaitPlaying(active.id)
            if (gapless) {
                await("The phone playback queue has preloaded its own successor") {
                    PlaybackService.instance?.player?.mediaItemCount == 2
                }
            }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            if (followup == OfflineSelectionFollowup.OLD_RESTART) {
                await("The original track is eligible for an automatic restart") {
                    PlaybackStateManager.serviceResumeState(app)?.songId == active.id
                }
            }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                val online = NetworkAvailability.isOnline(app)
                                requests.add(song.id to online)
                                return if (online && song.id == selected) {
                                    SongUrlResult("asset:///playback-regression-silence.wav?offline-selection", level)
                                } else null
                            }
                        })
                        controller.setMediaItems(listOf(selected, successor.id).map {
                            MediaItem.Builder().setMediaId("song:$it").build()
                        }, 0, 7_000L)
                        controller.prepare()
                        if (followup != OfflineSelectionFollowup.PAUSE_AFTER_PLAY) controller.play()
                    }
                    assertEquals("An offline cache miss must never call the source", null, requests.poll(2, TimeUnit.SECONDS))
                    main { assertEquals(active.id, PlaybackService.instance?.playingTrackKey()?.id) }
                    when (followup) {
                        OfflineSelectionFollowup.OLD_PHONE_END, OfflineSelectionFollowup.OLD_PHONE_END_WITH_PRELOAD -> {
                            finishCurrentTrack()
                            await("The old track ends while the controller selection is still waiting", 4_000L) {
                                val service = PlaybackService.instance
                                service?.playingTrackKey()?.id == active.id && service.player.playbackState == Player.STATE_ENDED
                            }
                            assertEquals("The selected track still has no network", null, requests.poll(700, TimeUnit.MILLISECONDS))
                            main { assertEquals(active.id, PlaybackService.instance?.playingTrackKey()?.id) }
                            setFixtureWifi(true)
                        }
                        OfflineSelectionFollowup.OLD_RESTART -> {
                            assertEquals("Only the latest selection may restart", null, PlaybackStateManager.serviceResumeState(app))
                            return@withController
                        }
                        OfflineSelectionFollowup.PAUSE, OfflineSelectionFollowup.PAUSE_AFTER_PLAY,
                        OfflineSelectionFollowup.SAME_CONTROLLER_PAUSE -> {
                            if (followup == OfflineSelectionFollowup.PAUSE_AFTER_PLAY) {
                                main { controller.play() }
                                SystemClock.sleep(300L)
                            }
                            if (followup == OfflineSelectionFollowup.SAME_CONTROLLER_PAUSE) main { controller.pause() }
                            else withController { other -> main { other.pause() } }
                            await("The older track stays paused while the missing selection is cancelled", 4_000L) {
                                PlaybackService.instance?.player?.playWhenReady == false
                            }
                            setFixtureWifi(true)
                            assertEquals("The paused selection must never ask for a link", null, requests.poll(2, TimeUnit.SECONDS))
                            main { assertFalse(requireNotNull(PlaybackService.instance).player.playWhenReady) }
                            main { controller.play() }
                            awaitPlaying(active.id)
                            return@withController
                        }
                        OfflineSelectionFollowup.REPLACE, OfflineSelectionFollowup.SAME_CONTROLLER_REPLACE -> {
                            val replace: (MediaController) -> Unit = { nextController ->
                                main {
                                    nextController.setMediaItem(MediaItem.Builder().setMediaId("song:${successor.id}").build())
                                    nextController.prepare()
                                    nextController.play()
                                }
                                awaitPlaying(successor.id, 4_000L)
                            }
                            if (followup == OfflineSelectionFollowup.SAME_CONTROLLER_REPLACE) replace(controller)
                            else withController(replace)
                            setFixtureWifi(true)
                            assertEquals("The superseded selection must never ask for a link", null, requests.poll(2, TimeUnit.SECONDS))
                            main { assertEquals(successor.id, PlaybackService.instance?.playingTrackKey()?.id) }
                            return@withController
                        }
                        OfflineSelectionFollowup.CLEAR_QUEUE, OfflineSelectionFollowup.EMPTY_REPLACEMENT -> {
                            await("The new selection is waiting on the previous timeline") {
                                PlaybackService.instance?.waitingForControllerSelection == true
                            }
                            main {
                                if (followup == OfflineSelectionFollowup.CLEAR_QUEUE) controller.removeMediaItems(0, 1)
                                else controller.replaceMediaItems(0, 1, emptyList())
                            }
                            await("The controller has removed the previous timeline") {
                                PlaybackService.instance?.player?.mediaItemCount == 0
                            }
                            setFixtureWifi(true)
                            assertEquals("The cleared selection must never ask for a link", null, requests.poll(3, TimeUnit.SECONDS))
                            main { assertEquals(0, PlaybackService.instance?.player?.mediaItemCount) }
                            return@withController
                        }
                        OfflineSelectionFollowup.CACHE -> cacheWholeFixtureThroughDataSource(selected, initiallyUsable = true)
                        OfflineSelectionFollowup.NETWORK -> setFixtureWifi(true)
                    }
                    awaitPlaying(selected)
                    await("The controller preserves the original following track") {
                        val player = PlaybackService.instance?.player
                        player?.mediaItemCount == 2 && player.getMediaItemAt(1).mediaId == "song:${successor.id}"
                    }
                    main { assertTrue(requireNotNull(PlaybackService.instance).player.currentPosition >= 7_000L) }
                    if (followup == OfflineSelectionFollowup.CACHE) assertTrue(requests.isEmpty())
                    else assertEquals(selected to true, requests.poll(3, TimeUnit.SECONDS))
                }
            } finally {
                if (followup != OfflineSelectionFollowup.CACHE) setFixtureWifi(false)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
                OfflineAudioCache.removeSong(app, selected)
            }
        }
    }

    @Test
    fun aControllerSelectsTheCachedFullFileWhenThePreferredQualityIsAHiddenPreview() =
        verifyCachedFullInsteadOfPreview(controllerSelection = true, online = false)

    @Test
    fun thePhoneSelectsTheCachedFullFileWhenThePreferredQualityIsAHiddenPreview() =
        verifyCachedFullInsteadOfPreview(controllerSelection = false, online = false)

    @Test
    fun aControllerUsesTheCachedFullFileWhenOnlineReturnsADisabledPreview() =
        verifyCachedFullInsteadOfPreview(controllerSelection = true, online = true)

    @Test
    fun thePhoneUsesTheCachedFullFileWhenOnlineReturnsADisabledPreview() =
        verifyCachedFullInsteadOfPreview(controllerSelection = false, online = true)

    private fun verifyCachedFullInsteadOfPreview(controllerSelection: Boolean, online: Boolean) {
        val active = prepareTracks(gapless = false).first()
        val baseId = if (online) 962_038L else 962_034L
        val selected = active.copy(id = if (controllerSelection) baseId else baseId + 1)
        val preview = OfflineContent(OfflineContent.TRIAL, 60, 75)
        cacheSilence(selected.id, preview, level = "lossless")
        cacheSilence(selected.id, level = "standard")
        val settings = app.getSharedPreferences(QualityLadder.PREFS, 0)
        val previews = TrialPlaybackSetting.read(settings)
        val qualityKey = if (online) QualityLadder.KEY_WIFI else QualityLadder.KEY_MOBILE
        val quality = settings.getInt(qualityKey, -1).takeIf { settings.contains(qualityKey) }
        settings.edit().putBoolean(TrialPlaybackSetting.KEY, false)
            .putInt(qualityKey, QualityLadder.LEVELS.indexOf("lossless")).apply()
        val provider = if (online) onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) } else null
        val requested = CompletableDeferred<Unit>()
        try {
            launchQueue(listOf(if (controllerSelection || online) active else selected)).use {
                if (provider != null) {
                    awaitPlaying(active.id)
                    main {
                        SourceRouter.register(object : MusicSourceProvider by provider {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                if (song.id != selected.id) return null
                                requested.complete(Unit)
                                return SongUrlResult("asset:///playback-regression-silence.wav?kind=remote-clip",
                                    level, cachedContent = preview)
                            }

                            override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome =
                                resolveUrl(song, level)?.let(ResolveOutcome::ok)
                                    ?: ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, MusicSource.NETEASE)
                        })
                    }
                    setFixtureWifi(true)
                }
                if (controllerSelection) {
                    awaitPlaying(active.id)
                    withController { controller ->
                        main {
                            controller.setMediaItem(MediaItem.Builder().setMediaId("song:${selected.id}").build())
                            controller.prepare()
                        }
                        awaitPlaying(selected.id)
                    }
                } else {
                    if (online) main { app.playback.queue.replaceAndPlay(listOf(selected), enterFm = false, startIndex = 0) }
                    awaitPlaying(selected.id)
                }
                main {
                    assertEquals(online, requested.isCompleted)
                    val service = requireNotNull(PlaybackService.instance)
                    assertEquals(OfflineContent.FULL, service.currentOfflineContent()?.kind)
                    val file = service.player.currentMediaItem?.localConfiguration?.uri.toString()
                    assertEquals("standard", OfflineKeys.keyOf(file)?.let(OfflineKeys::levelOf))
                }
            }
        } finally {
            if (online) setFixtureWifi(false)
            main {
                val edit = settings.edit().putBoolean(TrialPlaybackSetting.KEY, previews)
                if (quality == null) edit.remove(qualityKey) else edit.putInt(qualityKey, quality)
                edit.apply()
                provider?.let(SourceRouter::register)
                app.playback.stopService()
            }
        }
    }

    @Test
    fun aControllerUsesItsCachedFileWhenAnOnlineLookupFails() = verifyControllerCachedSelection(online = true)

    @Test
    fun aControllerUsesItsCachedFileWhenAnOnlineLookupTimesOut() =
        verifyControllerCachedSelection(online = true, lookupHangs = true)

    private fun verifyControllerCachedSelection(online: Boolean, lookupHangs: Boolean = false) {
        val active = prepareTracks(gapless = false).first()
        val selected = when {
            lookupHangs -> 961_164L
            online -> 961_163L
            else -> 961_155L
        }
        cacheSilence(selected)
        val requested = LinkedBlockingQueue<Long>()
        launchQueue(listOf(active)).use {
            awaitPlaying(active.id)
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    if (online) setFixtureWifi(true)
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                requested.add(song.id)
                                if (lookupHangs) awaitCancellation()
                                return null
                            }
                        })
                        controller.setMediaItem(MediaItem.Builder().setMediaId("song:$selected").build(), 6_000L)
                        controller.prepare()
                    }
                    awaitPlaying(selected, timeoutMs = if (lookupHangs) 20_000L else 6_000L)
                    main {
                        val service = requireNotNull(PlaybackService.instance)
                        assertTrue(service.player.currentPosition >= 6_000L)
                        assertEquals(OfflineContent.FULL, service.currentOfflineContent()?.kind)
                    }
                    assertEquals(if (online) listOf(selected) else emptyList(), requested.toList())
                }
            } finally {
                if (online) setFixtureWifi(false)
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun anAppControllerRetryKeepsOffsetsOnlyWithinTheSameFileTimeline() {
        val active = prepareTracks(gapless = false).first()
        val tracks = (961_160L..961_162L).toList()
        val selected = tracks[1]
        assertTrue(OfflineAudioCache.removeSong(app, selected))
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val playPreviews = TrialPlaybackSetting.read(settings)
        val asset = "asset:///playback-regression-silence.wav"
        val clip = OfflineContent(OfflineContent.TRIAL, 60, 75)
        val full = OfflineContent(OfflineContent.FULL)
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String) = SongUrlResult(
                                asset, level, cachedContent = if (song.id == selected) clip else full,
                            )
                        })
                        controller.setMediaItems(tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }, 1, 8_000L)
                        controller.prepare()
                    }
                    awaitPlaying(selected)
                    await("The controller preview has its original timeline and siblings") {
                        service.currentOfflineContent()?.variant == clip.variant && service.player.mediaItemCount == 3
                    }
                    fun retry(version: String, content: OfflineContent): String = onMain {
                        val url = OfflineKeys.withContentKey("$asset?retry=$version", selected, "standard", content)
                        val link = OfflineUrlStore.rememberResult(app, SongUrlResult(url, "standard", cachedContent = content)).url
                        assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app).putExtra("songId", selected)
                            .putExtra("startPositionMs", 8_000L).putExtra("url", link)))
                        link
                    }
                    val sameClip = retry("same-clip", clip)
                    await("An application retry can retain the same preview offset") {
                        service.player.isPlaying && service.player.currentMediaItem?.localConfiguration?.uri?.toString() == sameClip
                    }
                    main {
                        assertTrue(service.player.currentPosition >= 8_000L)
                        service.player.seekTo(8_000L)
                    }
                    val fullTrack = retry("full", full)
                    await("The application-provided full file takes over") {
                        service.player.isPlaying && service.player.currentMediaItem?.localConfiguration?.uri?.toString() == fullTrack
                    }
                    main {
                        assertTrue("The preview offset is invalid for the full file", service.player.currentPosition < 3_000L)
                        assertEquals(0L, PlaybackStateManager.getSongPosition(app, selected))
                        assertEquals(3, service.player.mediaItemCount)
                        assertEquals(1, service.player.currentMediaItemIndex)
                    }
                }
            } finally {
                main {
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, playPreviews).apply()
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aPreparedControllerItemReportsStartOnlyWhenPlaybackActuallyBegins() {
        val active = prepareTracks(gapless = false).first()
        val tracks = listOf(961_095L, 961_096L).map { id ->
            active.copy(id = SourceIds.biliId(id), source = MusicSource.BILIBILI.key, sourceId = "au:$id")
        }
        val items = tracks.map { song ->
            MediaItem.Builder().setMediaId(requireNotNull(SourceIds.mediaId(MusicSource.BILIBILI, song.id))).build()
        }
        val playlist = requireNotNull(LocalPlaylistRepository.createLocalOnly(app, "车机起播上报夹具"))
        fun blockedReports() = ReportGateStats.counter.snapshot().blockedBiliToNetease ?: 0L
        try {
            tracks.forEach { requireNotNull(LocalPlaylistRepository.addTrack(app, playlist.key, it)) }
            withOnlineFixtureQueue(listOf(active)) {
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.BILIBILI)) }
                val future = onMain {
                    val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                    MediaController.Builder(app, token).buildAsync()
                }
                try {
                    val controller = future.get(8, TimeUnit.SECONDS)
                    val before = blockedReports()
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String) =
                                SongUrlResult("asset:///playback-regression-silence.wav", level)
                        })
                        controller.pause()
                    }
                    await("The old selection is paused") { !service.player.playWhenReady }
                    main {
                        controller.setMediaItems(items)
                        controller.prepare()
                    }
                    await("The first controller track is prepared while paused") {
                        service.player.playbackState == Player.STATE_READY && !service.player.isPlaying &&
                            service.playingTrackKey()?.id == tracks[0].id
                    }
                    assertEquals("Preparing a paused track must not attempt a start report", before, blockedReports())
                    main { controller.play() }
                    awaitPlaying(tracks[0].id)
                    assertEquals(before + 1, blockedReports())
                    main { controller.pause() }
                    await("The controller track is paused") { !service.player.isPlaying }
                    main { controller.play() }
                    awaitPlaying(tracks[0].id)
                    assertEquals("Continuing the same track must not report twice", before + 1, blockedReports())
                    finishCurrentTrack()
                    awaitPlaying(tracks[1].id)
                    assertEquals("Gapless playback also reports the new track", before + 2, blockedReports())
                } finally {
                    main {
                        MediaController.releaseFuture(future)
                        SourceRouter.register(original)
                        app.playback.stopService()
                    }
                }
            }
        } finally {
            assertTrue(LocalPlaylistRepository.deletePlaylist(app, playlist.key))
        }
    }

    @Test
    fun aSlowAppendLookupDoesNotDiscardReadyControllerItems() {
        val active = prepareTracks(gapless = false).first()
        val trackIds = (961_110L..961_113L).toList()
        val items = trackIds.map { MediaItem.Builder().setMediaId("song:$it").build() }
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val controllerFuture = onMain {
                val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, token).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            if (song.id == trackIds.last()) awaitCancellation()
                            return SongUrlResult("asset:///playback-regression-silence.wav", level)
                        }
                    })
                    controller.setMediaItems(items.take(2))
                    controller.prepare()
                }
                awaitPlaying(trackIds.first())
                main { controller.addMediaItems(items.drop(2)) }
                await("The playable append survives the slow sibling", timeoutMs = 20_000L) {
                    service.player.mediaItemCount == 3 && service.player.getMediaItemAt(2).mediaId == "song:${trackIds[2]}"
                }
                main { controller.seekTo(2, 0L) }
                awaitPlaying(trackIds[2])
            } finally {
                main {
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aMediaControllerCanAppendAfterThePausedQueueHasEnded() {
        val active = prepareTracks(gapless = false).first()
        val tracks = (961_130L..961_132L).toList()
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        withOnlineFixtureQueue(listOf(active)) {
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String) =
                                SongUrlResult("asset:///playback-regression-silence.wav", level)
                        })
                        controller.setMediaItems(items.take(2), 1, 0L)
                        controller.prepare()
                    }
                    awaitPlaying(tracks[1])
                    finishCurrentTrack()
                    await("The media controller playlist finishes") { service.player.playbackState == Player.STATE_ENDED }
                    main { controller.pause() }
                    await("The ended playlist is explicitly paused") { !service.player.playWhenReady }
                    main { controller.addMediaItem(items.last()) }
                    await("The paused controller accepts the append") {
                        service.player.mediaItemCount == 3 && service.player.getMediaItemAt(2).mediaId == "song:${tracks.last()}"
                    }
                    main {
                        assertFalse(service.player.isPlaying)
                        assertEquals(tracks[1], service.playingTrackKey()?.id)
                        controller.seekToNextMediaItem()
                        controller.play()
                    }
                    awaitPlaying(tracks.last())
                }
            } finally {
                main {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun returningToAnEarlierControllerItemRestoresItsCatalogMetadata() {
        val active = prepareTracks(gapless = false).first()
        val ids = listOf(961_048L, 961_049L)
        val items = ids.mapIndexed { index, id ->
            val metadata = MediaMetadata.Builder().setTitle("曲目 $index").setArtist("艺人 $index").build()
            MediaItem.Builder().setMediaId("song:$id").setMediaMetadata(metadata).build()
        }
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = settings.getBoolean("session_metadata_lyrics", true)
        settings.edit().putBoolean("session_metadata_lyrics", false).apply()
        withOnlineFixtureQueue(listOf(active)) {
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val controllerFuture = onMain {
                val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, token).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String) =
                            SongUrlResult("asset:///playback-regression-silence.wav", level)
                    })
                    controller.setMediaItems(items)
                    controller.prepare()
                }
                awaitPlaying(ids[0])
                await("Both controller entries are ready for the navigation check") { service.player.mediaItemCount == 2 }
                main {
                    PlaybackService.mediaLyricFrame = MediaLyricFrame(original = "夹具歌词")
                    settings.edit().putBoolean("session_metadata_lyrics", true).apply()
                    assertEquals("夹具歌词", service.player.currentMediaItem?.mediaMetadata?.title)
                    service.player.seekToNextMediaItem()
                }
                awaitPlaying(ids[1])
                main {
                    assertEquals("夹具歌词", service.player.getMediaItemAt(0).mediaMetadata.title)
                    settings.edit().putBoolean("session_metadata_lyrics", false).apply()
                    controller.seekToPreviousMediaItem()
                }
                awaitPlaying(ids[0])
                main {
                    assertEquals("Returning to an item restores its title", "曲目 0", PlaybackService.mediaTitle)
                    assertEquals("艺人 0", PlaybackService.mediaArtist)
                }
            } finally {
                main {
                    settings.edit().putBoolean("session_metadata_lyrics", previous).apply()
                    MediaController.releaseFuture(controllerFuture)
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun playbackErrorRecoveryKeepsTheMediaControllerPlaylistAndItsIndex() =
        withFailedControllerPlaylist { service, controller, tracks, requested ->
            val selected = tracks[1]
            main {
                service.onStartCommand(PlaybackCommands.intent(app)
                    .putExtra("action", "pause_failed")
                    .putExtra("playRevision", playRequestGeneration.current), 0, 0)
            }
            assertEquals(selected, requested.poll(23, TimeUnit.SECONDS))
            awaitPlaying(selected)
            main {
                assertEquals("Recovery preserves the controller's three items", 3, service.player.mediaItemCount)
                assertEquals(1, service.player.currentMediaItemIndex)
                assertTrue(service.player.currentPosition in 4_000L..7_000L)
                assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
                    .putExtra("songId", selected)
                    .putExtra("startPositionMs", 6_000L)
                    .putExtra("url", "asset:///playback-regression-silence.wav?retry=app")))
                assertEquals(3, service.player.mediaItemCount)
                assertEquals(1, service.player.currentMediaItemIndex)
                controller.seekToPreviousMediaItem()
            }
            awaitPlaying(tracks[0])
            main { controller.seekToNextMediaItem() }
            awaitPlaying(selected)
            main { controller.seekToNextMediaItem() }
            awaitPlaying(tracks[2])
        }

    @Test
    fun playbackErrorRecoveryCancelsTheOldAccountLookupAndUsesTheCurrentLogin() {
        val previousAccount = onMain { CookieManager.snapshot().loginGeneration }
        val cancelled = CompletableDeferred<Unit>()
        fun url(account: Long) = "asset:///playback-regression-silence.wav?recoveryLogin=$account"
        withFailedControllerPlaylist(resolveRecovery = { level ->
            val account = CookieManager.snapshot().loginGeneration
            if (account == previousAccount) {
                try {
                    awaitCancellation()
                } finally {
                    cancelled.complete(Unit)
                }
            }
            SongUrlResult(url(account), level)
        }) { service, _, tracks, requested ->
            val selected = tracks[1]
            main {
                service.onStartCommand(PlaybackCommands.intent(app)
                    .putExtra("action", "pause_failed").putExtra("playRevision", playRequestGeneration.current), 0, 0)
            }
            assertEquals(selected, requested.poll(23, TimeUnit.SECONDS))
            val currentAccount = onMain {
                CookieManager.advanceGeneration(app)
                CookieManager.snapshot().loginGeneration
            }
            await("The failed track's old login lookup is cancelled", timeoutMs = 4_000L) { cancelled.isCompleted }
            assertEquals(selected, requested.poll(6, TimeUnit.SECONDS))
            awaitPlaying(selected)
            main {
                assertEquals(url(currentAccount), service.player.currentMediaItem?.localConfiguration?.uri?.toString())
                assertTrue(service.player.currentPosition in 4_000L..7_000L)
            }
        }
    }

    @Test
    fun switchingToWifiReissuesOrdinaryControllerPlaybackRecovery() {
        val routes = DefaultNetworkObserver(app)
        val attempts = LinkedBlockingQueue<PlaybackNetworkRoute>()
        val firstLookup = CompletableDeferred<Unit>()
        val cancelled = CompletableDeferred<Unit>()
        try {
            withFailedControllerPlaylist(
                resolveRecovery = { level ->
                    attempts.add(routes.snapshot())
                    if (firstLookup.complete(Unit)) {
                        try {
                            awaitCancellation()
                        } finally {
                            cancelled.complete(Unit)
                        }
                    }
                    SongUrlResult("asset:///playback-regression-silence.wav?ordinary-handover", level)
                },
                firstTrack = 962_220L,
                initialCellular = routes,
            ) { service, controller, tracks, requested ->
                main {
                    service.onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                }
                assertEquals(tracks[1], requested.poll(23, TimeUnit.SECONDS))
                assertTrue(attempts.poll(4, TimeUnit.SECONDS)?.isFixtureCellular() == true)
                switchFixtureToWifiWhileOnline(routes)
                await("The earlier recovery request loses its default route", timeoutMs = 4_000L) {
                    cancelled.isCompleted
                }
                assertEquals(tracks[1], requested.poll(6, TimeUnit.SECONDS))
                assertTrue(attempts.poll(4, TimeUnit.SECONDS)?.usesWifi == true)
                awaitPlaying(tracks[1])
                main {
                    assertEquals(3, service.player.mediaItemCount)
                    assertEquals(1, service.player.currentMediaItemIndex)
                    assertTrue(service.player.currentPosition in 4_000L..7_999L)
                    controller.seekToNextMediaItem()
                }
                awaitPlaying(tracks[2])
            }
        } finally {
            setFixtureRadio("data", enabled = false)
            setFixtureWifi(false)
        }
    }

    @Test
    fun appRetryOfTheDetachedControllerPlaylistDoesNotReattachOldLoginLinks() =
        withFailedControllerPlaylist { service, _, tracks, _ ->
            val selected = tracks[1]
            main {
                CookieManager.advanceGeneration(app)
                assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
                    .putExtra("songId", selected)
                    .putExtra("startPositionMs", 4_000L)
                    .putExtra("url", "asset:///playback-regression-silence.wav?retry=new-login")))
            }
            awaitPlaying(selected)
            main {
                assertTrue(service.controllerOwnsQueue)
                assertEquals(1, service.player.mediaItemCount)
                assertEquals(0, service.player.currentMediaItemIndex)
            }
        }

    @Test
    fun recoverySkipsADisallowedPreviewToTheNextControllerItem() = verifyControllerPreviewRecovery()

    @Test
    fun controllerRecoveryUsesTheCompleteCacheWhenTheProviderReturnsADisabledPreview() =
        verifyCachedControllerRecovery { level ->
            SongUrlResult(
                "asset:///playback-regression-silence.wav?kind=disallowed-recovery-preview", level,
                cachedContent = OfflineContent(OfflineContent.TRIAL, 60, 75),
            )
        }

    @Test
    fun controllerRecoveryUsesTheCompleteCacheWhenTheProviderHasNoLink() =
        verifyCachedControllerRecovery { null }

    private fun verifyCachedControllerRecovery(resolveRecovery: suspend (String) -> SongUrlResult?) {
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
        try {
            withFailedControllerPlaylist(resolveRecovery = resolveRecovery) { service, controller, tracks, requested ->
                val selected = tracks[1]
                try {
                    cacheSilence(selected, level = "standard")
                    main {
                        service.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "pause_failed")
                            .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                    }
                    setFixtureWifi(true)
                    assertEquals(selected, requested.poll(23, TimeUnit.SECONDS))
                    awaitPlaying(selected)
                    main {
                        val uri = service.player.currentMediaItem?.localConfiguration?.uri?.toString().orEmpty()
                        assertEquals(OfflineKeys.key(selected, "standard"), OfflineKeys.keyOf(uri))
                        assertTrue(service.player.currentPosition in 4_000L..7_000L)
                        assertEquals(3, service.player.mediaItemCount)
                        assertEquals(1, service.player.currentMediaItemIndex)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(tracks[2])
                } finally {
                    OfflineAudioCache.removeSong(app, selected)
                    setFixtureWifi(false)
                }
            }
        } finally {
            settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
        }
    }

    @Test
    fun recoveryWaitsForTheNextControllerItemAfterADisallowedPreview() =
        verifyControllerPreviewRecovery(PreviewRecovery.WAITING)

    @Test
    fun controllerPauseCancelsWaitingForTheTrackAfterADisallowedPreview() =
        verifyControllerPreviewRecovery(PreviewRecovery.PAUSED)

    @Test
    fun controllerPlayResumesThePausedQueueAfterADisallowedPreview() =
        verifyControllerPreviewRecovery(PreviewRecovery.RESUMED)

    @Test
    fun phonePlayResumesThePausedControllerQueueAfterADisallowedPreview() =
        verifyControllerPreviewRecovery(PreviewRecovery.PHONE_RESUMED)

    @Test
    fun systemRestartContinuesTheControllerQueuePastADisallowedPreview() =
        verifyControllerPreviewSkipAcrossServiceRestart(paused = false)

    @Test
    fun controllerPlayRestoresThePausedPreviewSkipAfterTheServiceStops() =
        verifyControllerPreviewSkipAcrossServiceRestart(paused = true)

    private fun verifyControllerPreviewSkipAcrossServiceRestart(paused: Boolean) {
        val first = if (paused) 962_133L else 962_130L
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        val releaseSuccessor = CompletableDeferred<Unit>()
        val clip = "asset:///playback-regression-silence.wav?trial=controller-restart"
        val preview = SongUrlResult(
            clip, "standard", playbackItem = PlaybackItem(url = clip, code = 200, freeTrialInfo = FreeTrialInfo(0, 15)),
        )
        settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
        try {
            withFailedControllerPlaylist(
                releaseSuccessor, resolveRecovery = { preview }, firstTrack = first,
                afterControllerReleased = { original, tracks ->
                    setFixtureWifi(false)
                    val saved = requireNotNull(PlaybackStateManager.serviceResumeState(app, manual = paused))
                    assertEquals(tracks[1], saved.songId)
                    val queue = requireNotNull(PlaybackStateManager.controllerQueueForResume(app,
                        TrackKey.of(MusicSource.NETEASE.key, saved.songId)))
                    assertTrue(queue.advanceAfterCurrent)
                    main { original.stopSelf() }
                    await("The service waiting for the successor was released") { PlaybackService.instance == null }
                    assertEquals(saved, PlaybackStateManager.serviceResumeState(app, manual = paused))
                    cacheSilence(tracks.first())
                    cacheSilence(tracks.last())
                    PlaybackStateManager.saveSongPosition(app, tracks.last(), 13_000L)
                    if (!paused) startServiceForSystemCallback(Service.START_STICKY)
                    withController { controller ->
                        if (paused) {
                            val service = onMain { requireNotNull(PlaybackService.instance) }
                            main {
                                assertFalse(service.hasPlayableItem())
                                assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                                controller.play()
                            }
                        }
                        awaitPlaying(tracks.last())
                        await("The previous permitted track is restored") {
                            PlaybackService.instance?.player?.mediaItemCount == 2
                        }
                        main {
                            val service = requireNotNull(PlaybackService.instance)
                            assertEquals(1, service.player.currentMediaItemIndex)
                            assertTrue("The successor starts at zero", service.player.currentPosition < 4_000L)
                            controller.seekToPreviousMediaItem()
                        }
                        awaitPlaying(tracks.first())
                    }
                },
            ) { service, controller, tracks, requested ->
                main {
                    service.onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                }
                assertEquals(tracks[1], requested.poll(23, TimeUnit.SECONDS))
                await("The preview is withdrawn while the successor is pending") {
                    !service.hasPlayableItem() &&
                        service.onStartCommand(PlaybackCommands.intent(app), 0, 0) == Service.START_STICKY
                }
                if (paused) pauseControllerRestart(service)
            }
        } finally {
            releaseSuccessor.cancel()
            settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
            listOf(first, first + 2).forEach { assertTrue(OfflineAudioCache.removeSong(app, it)) }
            PlaybackStateManager.clearSongPosition(app, first + 2)
        }
    }

    private enum class PreviewRecovery { READY, WAITING, PAUSED, RESUMED, PHONE_RESUMED }

    private fun verifyControllerPreviewRecovery(mode: PreviewRecovery = PreviewRecovery.READY) {
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        val releaseSuccessor = if (mode != PreviewRecovery.READY) CompletableDeferred<Unit>() else null
        val clip = "asset:///playback-regression-silence.wav?trial=controller"
        val result = SongUrlResult(
            clip, "standard", playbackItem = PlaybackItem(url = clip, code = 200, freeTrialInfo = FreeTrialInfo(0, 15)),
        )
        settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
        try {
            withFailedControllerPlaylist(releaseSuccessor, resolveRecovery = { result }) { service, controller, tracks, requested ->
                main {
                    service.onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                }
                assertEquals(tracks[1], requested.poll(23, TimeUnit.SECONDS))
                if (releaseSuccessor != null) {
                    fun startMode() = service.onStartCommand(PlaybackCommands.intent(app), 0, 0)
                    await("The preview is withdrawn while the successor is pending", timeoutMs = 4_000L) {
                        !service.hasPlayableItem() && startMode() == Service.START_STICKY
                    }
                    if (mode in setOf(PreviewRecovery.PAUSED, PreviewRecovery.RESUMED, PreviewRecovery.PHONE_RESUMED)) {
                        main { controller.pause() }
                        await("Controller pause cancels the pending transition", timeoutMs = 4_000L) {
                            startMode() == Service.START_NOT_STICKY
                        }
                    }
                    releaseSuccessor.complete(Unit)
                    if (mode == PreviewRecovery.PAUSED) {
                        main { assertFalse(service.hasPlayableItem()) }
                        return@withFailedControllerPlaylist
                    }
                    if (mode == PreviewRecovery.RESUMED) {
                        main {
                            assertFalse(service.hasPlayableItem())
                            controller.play()
                        }
                    }
                    if (mode == PreviewRecovery.PHONE_RESUMED) {
                        main {
                            assertFalse(service.hasPlayableItem())
                            app.playback.togglePlayPause()
                        }
                    }
                    await("Both permitted tracks return to the timeline") { service.player.mediaItemCount == 2 }
                }
                awaitPlaying(tracks[2])
                main {
                    assertEquals(listOf("song:${tracks[0]}", "song:${tracks[2]}"),
                        List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId })
                    assertFalse(app.playback.currentIsTrial.value)
                    assertTrue(service.player.currentPosition < 4_000L)
                    controller.seekToPreviousMediaItem()
                }
                awaitPlaying(tracks[0])
            }
        } finally {
            releaseSuccessor?.cancel()
            settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
        }
    }

    @Test
    fun disablingPreviewsWithdrawsTheAppPreloadBeforeGaplessTransition() {
        val tracks = prepareTracks(gapless = true)
        val current = tracks[0]
        val successor = tracks[2]
        val preview = SongItem(id = 961_070L, name = "试听预载夹具", artists = null, album = null, duration = 24_000L)
        assertTrue(OfflineAudioCache.removeSong(app, preview.id))
        cacheSilence(preview.id, OfflineContent(OfflineContent.TRIAL, 0, 15))
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
        val scenario = launchQueue(listOf(current, preview, successor))
        try {
            awaitPlaying(current.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            fun previewIsQueued() = service.player.mediaItemCount == 2 &&
                service.player.getMediaItemAt(1).mediaId == "song:${preview.id}"
            await("The offline preview is prepared for gapless playback") { previewIsQueued() }

            main { settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply() }
            await("Turning off previews withdraws the app preload", timeoutMs = 4_000L) {
                service.player.mediaItemCount == 1 && service.playingTrackKey()?.id == current.id && service.player.isPlaying
            }
            main {
                settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
                app.playback.queue.preloadCurrentSuccessor()
            }
            await("Turning previews back on allows a new preload") { previewIsQueued() }

            main { settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply() }
            finishCurrentTrack()
            awaitPlaying(successor.id)
            main { assertEquals(2, app.playback.queue.index) }
        } finally {
            main {
                settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
                app.playback.stopService()
            }
            scenario.close()
        }
    }

    @Test
    fun aPhoneSelectionKeepsTheEvidenceOfAnUnkeyedPreviewFile() =
        verifyUnkeyedPhonePreview(gapless = false)

    @Test
    fun aGaplessPhoneTransitionKeepsTheEvidenceOfAnUnkeyedPreviewFile() =
        verifyUnkeyedPhonePreview(gapless = true)

    private fun verifyUnkeyedPhonePreview(gapless: Boolean) {
        val active = prepareTracks(gapless).first()
        val preview = active.copy(id = if (gapless) 962_036L else 962_037L)
        assertTrue(OfflineAudioCache.removeSong(app, preview.id))
        val content = OfflineContent(OfflineContent.TRIAL, 60, 75)
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
        launchQueue(if (gapless) listOf(active, preview) else listOf(active)).use {
            awaitPlaying(active.id)
            val provider = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                main {
                    SourceRouter.register(object : MusicSourceProvider by provider {
                        override suspend fun resolveUrlOutcome(song: SongItem, level: String) =
                            ResolveOutcome.ok(SongUrlResult("asset:///playback-regression-silence.wav?kind=phone-preview",
                                level, cachedContent = content))
                    })
                }
                setFixtureWifi(true)
                if (gapless) {
                    main { app.playback.queue.preloadCurrentSuccessor() }
                    await("The phone playback has its prepared successor") {
                        PlaybackService.instance?.player?.mediaItemCount == 2
                    }
                    finishCurrentTrack()
                } else main { app.playback.queue.replaceAndPlay(listOf(preview), enterFm = false, startIndex = 0) }
                awaitPlaying(preview.id)
                main {
                    assertEquals(content, PlaybackService.instance?.currentOfflineContent())
                    assertTrue(app.playback.currentIsTrial.value)
                    assertEquals(content.variant, PlaybackStateManager.serviceResumeState(app)?.resumeFileVariant)
                }
            } finally {
                setFixtureWifi(false)
                main {
                    SourceRouter.register(provider)
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
                    app.playback.stopService()
                }
            }
        }
    }

    private fun withFailedControllerPlaylist(
        pendingSuccessor: CompletableDeferred<Unit>? = null,
        resolveRecovery: suspend (String) -> SongUrlResult? = { level ->
            SongUrlResult("asset:///playback-regression-silence.wav", level)
        },
        firstTrack: Long = 961_045L,
        initialCellular: DefaultNetworkObserver? = null,
        afterControllerReleased: (PlaybackService, List<Long>) -> Unit = { _, _ -> },
        check: (PlaybackService, MediaController, List<Long>, LinkedBlockingQueue<Long>) -> Unit,
    ) {
        val active = prepareTracks(gapless = false).first()
        val tracks = listOf(firstTrack, firstTrack + 1, firstTrack + 2)
        val selected = tracks[1]
        val items = tracks.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val failed = LinkedBlockingQueue<Long>()
        val requested = LinkedBlockingQueue<Long>()
        val silence = "asset:///playback-regression-silence.wav"
        val missing = app.cacheDir.resolve("missing-controller-recovery.wav").toURI().toString()
        launchQueue(listOf(active)).use {
            awaitPlaying(active.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val originalError = onMain { PlaybackService.onPlaybackError }
            try {
                if (initialCellular != null) enableFixtureCellularDefault(initialCellular) else setFixtureWifi(true)
                withController { controller ->
                    main {
                        SourceRouter.register(object : MusicSourceProvider by originalSource {
                            private var selectedRequested = false

                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                if (song.id == tracks[2]) pendingSuccessor?.await()
                                if (song.id == selected) {
                                    if (!selectedRequested) {
                                        selectedRequested = true
                                        return SongUrlResult(missing, level)
                                    }
                                    requested.add(song.id)
                                    return resolveRecovery(level)
                                }
                                return SongUrlResult(silence, level)
                            }
                        })
                        PlaybackService.onPlaybackError = { songId, _, _ -> failed.add(songId) }
                        controller.setMediaItems(items, 1, 4_000L)
                        controller.prepare()
                    }
                    assertEquals(selected, failed.poll(8, TimeUnit.SECONDS))
                    main { assertFalse("The error detached the timeline", service.hasPlayableItem()) }
                    check(service, controller, tracks, requested)
                }
                afterControllerReleased(service, tracks)
            } finally {
                if (initialCellular != null) setFixtureRadio("data", enabled = false)
                setFixtureWifi(false)
                main {
                    PlaybackService.onPlaybackError = originalError
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun recoveryPlaysAPreviewFromItsOwnBeginningAndRecordsItsContent() {
        withRecoveredPreview(playPreview = true) { tracks, previewUrl ->
            await("The recovered preview starts at its own beginning with the preview label") {
                PlaybackService.instance?.let { service ->
                    service.player.isPlaying && service.playingTrackKey()?.id == tracks[0].id &&
                        service.player.currentMediaItem?.localConfiguration?.uri?.toString() == previewUrl &&
                        service.player.currentPosition < 5_000L && app.playback.currentIsTrial.value
                } == true
            }
            val content = requireNotNull(OfflineUrlStore.contentForUrl(app, previewUrl))
            assertEquals(OfflineContent.TRIAL, content.kind)
            assertEquals(15, content.trialEnd)
        }
    }

    @Test
    fun recoverySkipsAPreviewWhenTheUserHasDisabledPreviewPlayback() {
        withRecoveredPreview(playPreview = false) { tracks, previewUrl ->
            awaitPlaying(tracks[1].id)
            assertEquals(null, OfflineUrlStore.contentForUrl(app, previewUrl))
        }
    }

    @Test
    fun phoneRecoveryUsesTheCompleteCacheWhenTheProviderReturnsADisabledPreview() =
        withRecoveredPreview(playPreview = false, completeCache = true) { tracks, previewUrl ->
            val track = tracks[0]
            await("The phone reopens the same track from complete audio at its recovery position") {
                val service = PlaybackService.instance ?: return@await false
                val uri = service.player.currentMediaItem?.localConfiguration?.uri?.toString().orEmpty()
                service.player.isPlaying && service.playingTrackKey()?.id == track.id &&
                    OfflineKeys.keyOf(uri) == OfflineKeys.key(track.id, "standard") &&
                    service.player.currentPosition in 9_000L..12_000L
            }
            assertEquals(null, OfflineUrlStore.contentForUrl(app, previewUrl))
            main { app.playback.queue.skip(forward = true) }
            awaitPlaying(tracks[1].id)
        }

    private fun withRecoveredPreview(
        playPreview: Boolean,
        completeCache: Boolean = false,
        check: (List<SongItem>, String) -> Unit,
    ) {
        val tracks = prepareTracks(gapless = false).take(2)
        val resolved = LinkedBlockingQueue<Unit>()
        val prefs = app.getSharedPreferences("ncrust_settings", 0)
        val previous = prefs.getBoolean("vip_trial_playback", true)
        val clipLength = if (playPreview) 15 else 12
        val content = OfflineContent(OfflineContent.TRIAL, 0, clipLength)
        val clipUrl = "asset:///playback-regression-silence.wav"
        val previewUrl = OfflineKeys.withContentKey(clipUrl, tracks[0].id, "standard", content)
        launchQueue(tracks).use {
            awaitPlaying(tracks[0].id)
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                if (!playPreview) OfflineUrlStore.mutate(app) { it.removeSong(tracks[0].id) }
                if (completeCache) cacheSilence(tracks[0].id, level = "standard")
                main {
                    prefs.edit().putBoolean("vip_trial_playback", playPreview).apply()
                    SourceRouter.register(object : MusicSourceProvider by originalSource {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            resolved.add(Unit)
                            return SongUrlResult(
                                previewUrl, "standard",
                                playbackItem = PlaybackItem(
                                    url = clipUrl, code = 200, level = "standard", fee = 1,
                                    freeTrialInfo = FreeTrialInfo(0, clipLength),
                                ),
                            )
                        }
                    })
                    val service = requireNotNull(PlaybackService.instance)
                    service.player.seekTo(9_000L)
                    service.onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", playRequestGeneration.current), 0, 0)
                }
                if (completeCache) setFixtureWifi(true)
                assertEquals(Unit, resolved.poll(25, TimeUnit.SECONDS))
                check(tracks, previewUrl)
            } finally {
                main {
                    prefs.edit().putBoolean("vip_trial_playback", previous).apply()
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
                if (completeCache) {
                    OfflineAudioCache.removeSong(app, tracks[0].id)
                    setFixtureWifi(false)
                }
            }
        }
    }

    @Test
    fun recoveredTrackUpdatesAppProgressAndAdvancesTheQueue() {
        val tracks = prepareTracks(gapless = false).take(2)
        val first = tracks[0]
        PlaybackStateManager.clearSongPosition(app, first.id)
        val recoveryRevision = LinkedBlockingQueue<Int>()
        launchQueue(tracks).use {
            awaitPlaying(first.id)
            val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                main {
                    SourceRouter.register(object : MusicSourceProvider by originalSource {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            assertEquals(first.id, song.id)
                            recoveryRevision.add(playRequestGeneration.current)
                            return SongUrlResult("asset:///playback-regression-silence.wav", level)
                        }
                    })
                    val missingFile = app.cacheDir.resolve("missing-retry-handoff.wav").toURI().toString()
                    val service = requireNotNull(PlaybackService.instance)
                    assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
                        .putExtra("playRevision", playRequestGeneration.current)
                        .putExtra("songId", first.id)
                        .putExtra("title", first.name)
                        .putExtra("startPositionMs", 4_000L)
                        .putExtra("url", missingFile)))
                    // The app's retries find no local URL. The service resolver supplies the recovery URL.
                    assertTrue(OfflineAudioCache.removeSong(app, first.id))
                }
                val oldRevision = requireNotNull(recoveryRevision.poll(25, TimeUnit.SECONDS)) {
                    "The app was waiting for a network retry but the service never resolved the track"
                }
                awaitPlaying(first.id)
                await("App progress advances for the recovered track") { app.playback.currentPosition.value > 5_000L }
                main {
                    val service = requireNotNull(PlaybackService.instance)
                    service.onStartCommand(PlaybackCommands.intent(app)
                        .putExtra("action", "pause_failed")
                        .putExtra("playRevision", oldRevision), 0, 0)
                    assertTrue("A delayed failure must leave the recovered track playing", service.player.playWhenReady)
                }
                finishCurrentTrack()
                awaitPlaying(tracks[1].id)
            } finally {
                main {
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun explicitDownloadWritesACompleteTrackAndReusesItForOfflinePlayback() {
        val song = SongItem(961_015L, "本地下载夹具", null, null, 24_000L)
        assertTrue(OfflineAudioCache.removeSong(app, song.id))
        val payload = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val completed = LinkedBlockingQueue<Boolean>()
        ServerSocket(0, 1, InetAddress.getByName("127.0.0.1")).use { server ->
            server.soTimeout = 5_000
            val responseSent = FutureTask {
                server.accept().use { socket ->
                    socket.soTimeout = 5_000
                    val reader = socket.getInputStream().bufferedReader()
                    while (!reader.readLine().isNullOrEmpty()) Unit
                    val response = "HTTP/1.1 200 OK\r\nContent-Length: ${payload.size}\r\n" +
                        "Content-Type: audio/wav\r\nConnection: close\r\n\r\n"
                    socket.getOutputStream().apply { write(response.toByteArray()); write(payload); flush() }
                }
            }
            val serving = Thread(responseSent).apply { isDaemon = true; start() }
            val level = "higher"
            val url = OfflineKeys.withKey("http://127.0.0.1:${server.localPort}/song.wav", song.id, level)
            try {
                assertTrue(OfflineCacheDownload.start(app, song, resolve = {
                    SongUrlResult(url, level, cachedContent = OfflineContent(OfflineContent.FULL))
                }, resolvedIsCurrent = { true }, onFinished = { completed.add(it) }))
                assertEquals(true, completed.poll(12, TimeUnit.SECONDS))
                responseSent.get(5, TimeUnit.SECONDS)
                val snapshot = OfflineAudioCache.librarySnapshot(app)
                assertEquals(song.name, snapshot.tracks.single { it.songId == song.id }.name)
                assertEquals(payload.size.toLong(), snapshot.bytesBySong[song.id])
            } finally {
                if (serving.isAlive) server.close()
                serving.join(1_000)
            }
        }
        launchQueue(listOf(song)).use { scenario ->
            try {
                awaitPlaying(song.id)
            } finally {
                scenario.onActivity { app.playback.stopService() }
            }
        }
    }

    @Test
    fun systemRestartResumesActiveQueueButDoesNotResumePausedAudio() {
        val tracks = prepareTracks(gapless = true)
        val scenario = launchQueue(tracks, startIndex = 1)
        try {
            val selected = tracks[1]
            awaitPlaying(selected.id)
            val original = onMain { requireNotNull(PlaybackService.instance) }
            main {
                original.player.seekTo(8_000L)
                assertEquals(
                    Service.START_STICKY,
                    original.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "seek")
                        .putExtra("position", 8_000L), 0, 0),
                )
            }
            removeTask(scenario)
            main { original.stopSelf() }
            await("The first service instance was released") { PlaybackService.instance == null }
            val restarted = startServiceForSystemCallback(Service.START_STICKY)
            await("The restarted service resumes the same item and its checkpoint") {
                restarted.player.isPlaying && restarted.playingTrackKey()?.id == selected.id &&
                    restarted.player.currentPosition >= 8_000L && app.playback.queue.index == 1
            }
            await("The queue stages the successor behind the restored track") {
                restarted.player.mediaItemCount == 2
            }
            main { restarted.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "pause"), 0, 0) }
            await("User pause revoked the restart intent") {
                !restarted.player.playWhenReady && PlaybackStateManager.serviceResumeState(app) == null
            }
            main { restarted.stopSelf() }
            await("The second service instance was released") { PlaybackService.instance == null }
            val paused = startServiceForSystemCallback(Service.START_NOT_STICKY)
            main { assertFalse(paused.hasPlayableItem()) }
        } finally {
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity { app.playback.stopService() }
            }
        }
    }

    @Test
    fun appQueueRetainsItsRestartCheckpointAcrossAnOfflineServiceRecreation() = verifyAppOfflineRestart(newIntent = false)

    @Test
    fun aNewAppIntentRevokesTheOfflineRestartBeforeTheNewTrackIsKnown() = verifyAppOfflineRestart(newIntent = true)

    @Test
    fun aSecondPhoneServiceRecreationKeepsTheCheckpointDuringOnlineLookup() =
        verifyPendingPhoneRecovery(PhoneRecoveryFollowUp.RECREATE)

    @Test
    fun anExpiredPhoneRecoveryCancelsThePendingOnlineLookup() =
        verifyPendingPhoneRecovery(PhoneRecoveryFollowUp.EXPIRE)

    @Test
    fun aPhoneNetworkRetryKeepsTheOriginalServiceRecoveryDeadline() =
        verifyPendingPhoneRecovery(PhoneRecoveryFollowUp.RETRY)

    @Test
    fun aNewControllerSelectionCancelsThePhonesPendingServiceRecovery() =
        verifyPendingPhoneRecovery(PhoneRecoveryFollowUp.CONTROLLER_SELECTION)

    private enum class PhoneRecoveryFollowUp { RECREATE, EXPIRE, RETRY, CONTROLLER_SELECTION }

    private fun verifyPendingPhoneRecovery(followUp: PhoneRecoveryFollowUp) {
        val tracks = prepareTracks(gapless = false)
        val selected = tracks[1]
        val controllerChoice = selected.copy(id = 962_233L, name = "服务重建后的车机选曲夹具")
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val requests = LinkedBlockingQueue<Int>()
        val cancelled = CompletableDeferred<Unit>()
        val allowResult = CompletableDeferred<Unit>()
        val inFlight = AtomicInteger()
        val newSelectionStarted = CompletableDeferred<Unit>()
        val allowNewSelection = CompletableDeferred<Unit>()
        val recovered = "asset:///playback-regression-silence.wav?phone-recovery-restart"
        val scenario = launchQueue(tracks, startIndex = 1)
        try {
            awaitPlaying(selected.id)
            val first = onMain { requireNotNull(PlaybackService.instance) }
            main {
                first.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "seek")
                    .putExtra("position", 8_000L), 0, 0)
                SourceRouter.register(object : MusicSourceProvider by original {
                    private val attempts = AtomicInteger()

                    override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                        if (song.id == controllerChoice.id) {
                            newSelectionStarted.complete(Unit)
                            allowNewSelection.await()
                        }
                        return SongUrlResult(recovered, level)
                    }

                    override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                        if (song.id != selected.id) return ResolveOutcome.ok(SongUrlResult(recovered, level))
                        val attempt = attempts.incrementAndGet()
                        requests.add(attempt)
                        if (attempt == 1 && followUp == PhoneRecoveryFollowUp.RETRY) {
                            return ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
                        }
                        inFlight.incrementAndGet()
                        try {
                            allowResult.await()
                        } finally {
                            inFlight.decrementAndGet()
                            if (!allowResult.isCompleted) cancelled.complete(Unit)
                        }
                        return ResolveOutcome.ok(SongUrlResult(recovered, level))
                    }
                })
            }
            await("The phone queue writes the explicit seek") {
                val saved = PlaybackStateManager.serviceResumeState(app)
                saved?.songId == selected.id && (saved.resumePositionMs ?: 0L) >= 8_000L
            }
            removeTask(scenario)
            main { first.stopSelf() }
            await("The original phone service is released") { PlaybackService.instance == null }
            assertTrue(OfflineAudioCache.removeSong(app, selected.id))
            setFixtureWifi(true)
            val windowMs = if (followUp == PhoneRecoveryFollowUp.EXPIRE) 6_000L else 60_000L
            val deadline = System.currentTimeMillis() + windowMs
            PlaybackStateManager.saveServiceNetworkRecoveryIntent(app, deadline)
            val checkpoint = requireNotNull(PlaybackStateManager.serviceResumeState(app))
            val savedPosition = requireNotNull(checkpoint.resumePositionMs)
            assertTrue("The original queue saved its seek: $savedPosition", savedPosition in 8_000L..15_999L)

            var restarted = startServiceForSystemCallback(Service.START_STICKY)
            assertEquals(1, requests.poll(8, TimeUnit.SECONDS))
            if (followUp == PhoneRecoveryFollowUp.RETRY) assertEquals(2, requests.poll(8, TimeUnit.SECONDS))
            main {
                val pending = requireNotNull(PlaybackStateManager.serviceResumeState(app)) {
                    "The phone takeover needs to retain the network recovery checkpoint while resolving the link"
                }
                assertEquals(selected.id, pending.songId)
                assertEquals(checkpoint.resumePositionMs, pending.resumePositionMs)
                assertEquals(deadline, pending.resumeNetworkDeadlineMs)
            }
            when (followUp) {
                PhoneRecoveryFollowUp.RECREATE -> {
                    main { restarted.stopSelf() }
                    await("The phone lookup is cancelled when its service is released") {
                        PlaybackService.instance == null && cancelled.isCompleted && inFlight.get() == 0
                    }
                    requests.clear()
                    restarted = startServiceForSystemCallback(Service.START_STICKY)
                    assertTrue(requireNotNull(requests.poll(8, TimeUnit.SECONDS)) > 1)
                    allowResult.complete(Unit)
                }
                PhoneRecoveryFollowUp.EXPIRE -> {
                    await("The original deadline stops the phone lookup") {
                        System.currentTimeMillis() >= deadline && cancelled.isCompleted && inFlight.get() == 0 &&
                            PlaybackStateManager.serviceResumeState(app) == null && !app.playback.isBuffering.value
                    }
                    main {
                        assertFalse(restarted.hasPlayableItem())
                        assertFalse(app.playback.isPlaying.value)
                    }
                    return
                }
                PhoneRecoveryFollowUp.RETRY -> allowResult.complete(Unit)
                PhoneRecoveryFollowUp.CONTROLLER_SELECTION -> {
                    withController { controller ->
                        main {
                            controller.setMediaItems(listOf(controllerChoice, tracks.last()).map {
                                MediaItem.Builder().setMediaId("song:${it.id}").build()
                            })
                            controller.prepare()
                            controller.play()
                        }
                        await("The new controller selection is waiting for its link") { newSelectionStarted.isCompleted }
                        assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                        await("The phone recovery is cancelled before the controller link arrives") {
                            cancelled.isCompleted && inFlight.get() == 0
                        }
                        allowNewSelection.complete(Unit)
                        awaitPlaying(controllerChoice.id)
                    }
                    return
                }
            }
            awaitPlaying(selected.id)
            main {
                val position = restarted.player.currentPosition
                assertTrue("The phone resumes near $savedPosition ms: $position", position in savedPosition..savedPosition + 3_000L)
                assertEquals(1, app.playback.queue.index)
            }
        } finally {
            allowResult.complete(Unit)
            allowNewSelection.complete(Unit)
            setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity {
                    SourceRouter.register(original)
                    app.playback.stopService()
                    PlaybackStateManager.clearSongPosition(app, selected.id)
                }
            }
        }
    }

    @Test
    fun systemRestartKeepsThePhoneQueuesNewTrackAtItsActualStart() {
        val tracks = prepareTracks(gapless = true).take(2)
        val selected = tracks[1]
        val scenario = launchQueue(tracks)
        try {
            awaitPlaying(tracks.first().id)
            val original = onMain { requireNotNull(PlaybackService.instance) }
            await("The next track has already been prepared") { original.player.mediaItemCount == 2 }
            PlaybackStateManager.saveSongPosition(app, selected.id, 13_000L)
            removeTask(scenario)
            finishCurrentTrack()
            awaitPlaying(selected.id)
            main {
                assertEquals(1, app.playback.queue.index)
                assertTrue(original.player.currentPosition < 3_000L)
                original.stopSelf()
            }
            await("The original phone-queue service was released") { PlaybackService.instance == null }
            val restarted = startServiceForSystemCallback(Service.START_STICKY)
            awaitPlaying(selected.id)
            main {
                assertEquals(1, app.playback.queue.index)
                assertTrue("Phone queue resumed at ${restarted.player.currentPosition} ms",
                    restarted.player.currentPosition < 3_000L)
            }
        } finally {
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use { reopened ->
                reopened.onActivity {
                    app.playback.stopService()
                    PlaybackStateManager.clearSongPosition(app, selected.id)
                }
            }
        }
    }

    @Test
    fun systemRestartResetsThePhoneOffsetWhenAFullFileBecomesAPreview() =
        verifyPhoneRestartFileVariant(962_031L, OfflineContent(OfflineContent.FULL), OfflineContent(OfflineContent.TRIAL, 60, 75))

    @Test
    fun systemRestartResetsThePhoneOffsetWhenAPreviewBecomesAFullFile() =
        verifyPhoneRestartFileVariant(962_032L, OfflineContent(OfflineContent.TRIAL, 60, 75), OfflineContent(OfflineContent.FULL))

    @Test
    fun systemRestartKeepsThePhoneOffsetInTheSamePreview() {
        val preview = OfflineContent(OfflineContent.TRIAL, 60, 75)
        verifyPhoneRestartFileVariant(962_033L, preview, preview)
    }

    @Test
    fun phoneSourceRetryStartsAtZeroWhenAFullFileBecomesAPreview() =
        verifyPhoneSourceRetryFile(962_067L, OfflineContent(OfflineContent.FULL), OfflineContent(OfflineContent.TRIAL, 60, 75))

    @Test
    fun phoneSourceRetryStartsAtZeroWhenAPreviewBecomesAFullFile() =
        verifyPhoneSourceRetryFile(962_068L, OfflineContent(OfflineContent.TRIAL, 60, 75), OfflineContent(OfflineContent.FULL))

    @Test
    fun phoneSourceRetryKeepsTheOffsetInTheSamePreview() {
        val preview = OfflineContent(OfflineContent.TRIAL, 60, 75)
        verifyPhoneSourceRetryFile(962_069L, preview, preview)
    }

    private fun verifyPhoneSourceRetryFile(id: Long, initial: OfflineContent, replacement: OfflineContent) {
        val warmup = prepareTracks(gapless = false).first()
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val allowPreviews = TrialPlaybackSetting.read(settings)
        val attempts = AtomicInteger()
        val missing = app.cacheDir.resolve("missing-retry-$id.wav").toURI().toString()
        val valid = "asset:///playback-regression-silence.wav?phone-retry=$id"
        launchQueue(listOf(warmup)).use {
            awaitPlaying(warmup.id)
            val source = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            try {
                main {
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
                    SourceRouter.register(object : MusicSourceProvider by source {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            if (song.id != id) return source.resolveUrl(song, level)
                            val first = attempts.incrementAndGet() == 1
                            return SongUrlResult(
                                if (first) missing else valid, level, cachedContent = if (first) initial else replacement,
                            )
                        }

                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome =
                            if (song.id == id) ResolveOutcome.ok(checkNotNull(resolveUrl(song, level)))
                            else source.resolveUrlOutcome(song, level)
                    })
                }
                setFixtureWifi(true)
                main { app.playback.playSong(id, title = "手机断流夹具 $id", startPositionMs = 8_000L) }
                awaitPlaying(id)
                assertEquals(2, attempts.get())
                main {
                    val service = requireNotNull(PlaybackService.instance)
                    val position = service.player.currentPosition
                    assertEquals(replacement.variant, service.currentOfflineContent()?.variant)
                    if (initial.variant == replacement.variant) assertTrue(position in 8_000L..10_999L)
                    else assertTrue("A replacement variant must start at zero, observed ${position}ms", position < 3_000L)
                }
            } finally {
                main {
                    SourceRouter.register(source)
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, allowPreviews).apply()
                    app.playback.stopService()
                }
                setFixtureWifi(false)
            }
        }
    }

    private fun verifyPhoneRestartFileVariant(id: Long, initial: OfflineContent, updated: OfflineContent) {
        val track = prepareTracks(gapless = false).first().copy(id = id)
        cacheSilence(id, initial)
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previous = TrialPlaybackSetting.read(settings)
        settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
        val scenario = launchQueue(listOf(track))
        val provider = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        try {
            awaitPlaying(id)
            val first = onMain { requireNotNull(PlaybackService.instance) }
            main {
                assertEquals(initial.variant, first.currentOfflineContent()?.variant)
                first.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "seek").putExtra("position", 8_000L), 0, 0)
            }
            removeTask(scenario)
            main { first.stopSelf() }
            await("The original phone service was released before the file changed") { PlaybackService.instance == null }
            val url = OfflineKeys.withContentKey("asset:///playback-regression-silence.wav?file=phone-restart", id, "standard", updated)
            main {
                SourceRouter.register(object : MusicSourceProvider by provider {
                    override suspend fun resolveUrlOutcome(song: SongItem, level: String) =
                        ResolveOutcome.ok(SongUrlResult(url, "standard", cachedContent = updated))
                })
            }
            setFixtureWifi(true)
            val fresh = startServiceForSystemCallback(Service.START_STICKY)
            awaitPlaying(id)
            main {
                assertEquals(updated.variant, fresh.currentOfflineContent()?.variant)
                assertEquals(updated.kind == OfflineContent.TRIAL, app.playback.currentIsTrial.value)
                val position = fresh.player.currentPosition
                if (initial.variant == updated.variant) assertTrue(position in 8_000L..10_999L)
                else {
                    assertTrue("A changed file must start at the beginning, observed ${position}ms", position < 3_000L)
                    assertEquals(0L, PlaybackStateManager.getSongPosition(app, id))
                }
            }
        } finally {
            setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use { reopened ->
                reopened.onActivity {
                    SourceRouter.register(provider)
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, previous).apply()
                    app.playback.stopService()
                }
            }
        }
    }

    private fun verifyAppOfflineRestart(newIntent: Boolean) {
        val tracks = prepareTracks(gapless = false)
        val selected = tracks[1]
        val requested = LinkedBlockingQueue<Long>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val scenario = launchQueue(tracks, startIndex = 1)
        try {
            awaitPlaying(selected.id)
            val first = onMain { requireNotNull(PlaybackService.instance) }
            main {
                first.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "seek")
                    .putExtra("position", 8_000L), 0, 0)
                assertTrue(OfflineAudioCache.removeSong(app, selected.id))
                SourceRouter.register(object : MusicSourceProvider by original {
                    override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome {
                        requested.add(song.id)
                        return ResolveOutcome.ok(SongUrlResult("asset:///playback-regression-silence.wav?restart=phone", level))
                    }
                })
            }
            removeTask(scenario)
            main { first.stopSelf() }
            await("The original app queue service was released") { PlaybackService.instance == null }

            val waiting = startServiceForSystemCallback(Service.START_STICKY)
            await("The offline wait preserves the app queue restart checkpoint", timeoutMs = 4_000L) {
                PlaybackStateManager.serviceResumeState(app)?.songId == selected.id && !waiting.hasPlayableItem()
            }
            if (newIntent) {
                main { app.playback.beginUserPlayIntent() }
                await("The obsolete restart loses its saved qualification", timeoutMs = 4_000L) {
                    PlaybackStateManager.serviceResumeState(app) == null &&
                        waiting.onStartCommand(PlaybackCommands.intent(app), 0, 0) == Service.START_NOT_STICKY
                }
                setFixtureWifi(true)
                main {
                    assertFalse(waiting.hasPlayableItem())
                    assertTrue(requested.isEmpty())
                }
                return
            }
            main {
                assertTrue(requested.isEmpty())
                waiting.onTaskRemoved(null)
                waiting.stopSelf()
            }
            await("The offline waiting service was released") { PlaybackService.instance == null }

            val restarted = startServiceForSystemCallback(Service.START_STICKY)
            setFixtureWifi(true)
            assertEquals(selected.id, requested.poll(8, TimeUnit.SECONDS))
            awaitPlaying(selected.id)
            main {
                assertTrue(restarted.player.currentPosition >= 8_000L)
                assertEquals(1, app.playback.queue.index)
            }
        } finally {
            setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun systemRestartReopensTheActiveControllerPlaylistWithFreshLinks() = verifyControllerRestart(ControllerRestart.FRESH)

    @Test
    fun systemRestartReopensTheControllerPlaylistFromCacheWhileOffline() = verifyControllerRestart(ControllerRestart.CACHED)

    @Test
    fun systemRestartUsesCompleteCachedAudioAfterAPhoneSeek() = verifyRestartWithCachedPrefix(controllerSelection = false)

    @Test
    fun systemRestartUsesCompleteCachedAudioAfterAControllerSeek() = verifyRestartWithCachedPrefix(controllerSelection = true)

    @Test
    fun phoneStartsAnExplicitOfflineSeekUsingTheCompleteCachedFile() =
        verifyExplicitOfflineSeek(controllerSelection = false)

    @Test
    fun controllerStartsAnExplicitOfflineSeekUsingTheCompleteCachedFile() =
        verifyExplicitOfflineSeek(controllerSelection = true)

    @Test
    fun phoneCanSeekIntoTheCachedTailOfAGappedFile() =
        verifyExplicitOfflineSeek(controllerSelection = false, cachedTail = true)

    @Test
    fun controllerCanSeekIntoTheCachedTailOfAGappedFile() =
        verifyExplicitOfflineSeek(controllerSelection = true, cachedTail = true)

    @Test
    fun phoneRestartCanResumeInTheCachedTailOfAGappedFile() =
        verifyRestartWithCachedPrefix(controllerSelection = false, cachedTail = true)

    @Test
    fun controllerRestartCanResumeInTheCachedTailOfAGappedFile() =
        verifyRestartWithCachedPrefix(controllerSelection = true, cachedTail = true)

    @Test
    fun phoneCanSeekIntoTheCachedTailWhenThePreviewIsDisabled() =
        verifyExplicitOfflineSeek(controllerSelection = false, cachedTail = true, hiddenPreview = true)

    @Test
    fun controllerCanSeekIntoTheCachedTailWhenThePreviewIsDisabled() =
        verifyExplicitOfflineSeek(controllerSelection = true, cachedTail = true, hiddenPreview = true)

    @Test
    fun phoneRestartResumesTheCachedTailWhenThePreviewIsDisabled() =
        verifyRestartWithCachedPrefix(controllerSelection = false, cachedTail = true, hiddenPreview = true)

    @Test
    fun controllerRestartResumesTheCachedTailWhenThePreviewIsDisabled() =
        verifyRestartWithCachedPrefix(controllerSelection = true, cachedTail = true, hiddenPreview = true)

    @Test
    fun phoneRestartResumesWhenItsFirstCacheFileArrivesOffline() =
        verifyRestartWithCachedPrefix(controllerSelection = false, cacheArrival = RestartCacheArrival.WHILE_WAITING)

    @Test
    fun controllerRestartResumesWhenItsFirstCacheFileArrivesOffline() =
        verifyRestartWithCachedPrefix(controllerSelection = true, cacheArrival = RestartCacheArrival.WHILE_WAITING)

    @Test
    fun controllerPlayResumesAnOrdinaryPausedOfflineRestartFromItsNewCache() =
        verifyRestartWithCachedPrefix(controllerSelection = true, cacheArrival = RestartCacheArrival.WHILE_PAUSED)

    @Test
    fun phonePlayResumesAnOrdinaryPausedControllerRestartFromItsNewCache() =
        verifyRestartWithCachedPrefix(controllerSelection = true, cacheArrival = RestartCacheArrival.WHILE_PAUSED_PHONE_PLAY)

    @Test
    fun controllerPlayRestoresItsPausedOfflineQueueAfterTheWaitingServiceStops() =
        verifyRestartWithCachedPrefix(controllerSelection = true, cacheArrival = RestartCacheArrival.AFTER_PAUSED_SERVICE_STOPS)

    @Test
    fun phonePlayRestoresThePausedControllerQueueAfterTheWaitingServiceStops() =
        verifyRestartWithCachedPrefix(controllerSelection = true, cacheArrival = RestartCacheArrival.AFTER_PAUSED_SERVICE_STOPS_PHONE_PLAY)

    private fun verifyExplicitOfflineSeek(
        controllerSelection: Boolean, cachedTail: Boolean = false, hiddenPreview: Boolean = false,
    ) {
        val warmup = prepareTracks(gapless = false).first()
        val firstId = when {
            hiddenPreview -> 962_094L
            cachedTail -> 962_082L
            else -> 962_070L
        }
        val id = if (controllerSelection) firstId + 1L else firstId
        val position = if (cachedTail) 17_000L else 8_000L
        val level = if (cachedTail) "higher" else "standard"
        val track = warmup.copy(id = id, name = "指定起播位置夹具 $id")
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val oldLevel = settings.getInt(QualityLadder.KEY_MOBILE, 1)
        val oldTrial = TrialPlaybackSetting.read(settings)
        settings.edit().putInt(QualityLadder.KEY_MOBILE, 1).apply()
        if (hiddenPreview) settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
        cacheOfflineSeekFixture(id, cachedTail, hiddenPreview)
        launchQueue(listOf(warmup)).use {
            try {
                awaitPlaying(warmup.id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                if (controllerSelection) selectFixtureControllerQueue(service, listOf(track, warmup), position)
                else main { app.playback.playSong(id, title = track.name, startPositionMs = position) }
                await("The explicit seek uses the expected cache at its position") {
                    val uri = service.player.currentMediaItem?.localConfiguration?.uri?.toString().orEmpty()
                    service.playingTrackKey()?.id == id && service.player.isPlaying &&
                        OfflineKeys.keyOf(uri) == OfflineKeys.key(id, level) &&
                        service.player.currentPosition in position..(position + 2_999L)
                }
            } finally {
                main {
                    settings.edit().putInt(QualityLadder.KEY_MOBILE, oldLevel)
                        .putBoolean(TrialPlaybackSetting.KEY, oldTrial).apply()
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aCachedRangeFailureKeepsTheRestoredControllerQueueUntilNetworkReturns() =
        verifyCachedRangeWait(controllerSelection = true)

    @Test
    fun aCachedRangeFailureKeepsTheRestoredPhoneQueueUntilNetworkReturns() =
        verifyCachedRangeWait(controllerSelection = false)

    @Test
    fun aHoleBetweenCachedSpansKeepsThePhoneCheckpoint() = verifyGappedCacheRecovery(controllerSelection = false)

    @Test
    fun aHoleBetweenCachedSpansKeepsTheControllerQueue() = verifyGappedCacheRecovery(controllerSelection = true)

    @Test
    fun aBiliStreamCanWaitForItsPartiallyCachedAudio() {
        val warmup = prepareTracks(gapless = false).first()
        val au = 962_086L
        val track = warmup.copy(id = SourceIds.biliId(au), source = MusicSource.BILIBILI.key, sourceId = "au:$au")
        val host = "upos-sz-mirrorhw.bilivideo.com"
        val url = "https://$host/arris-fixtures/recovery-$au.wav?fixture=1"
        val key = OfflineAudioCache.cacheKeyFor(url, host)
        assertEquals("bili:recovery-$au.wav", key)
        assertEquals(null, OfflineKeys.keyOf(url))
        val cache = OfflineAudioCache.get(app)
        cache.removeResource(key)
        val audio = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        writeCacheSpan(key, 0L, audio.copyOf(32_044))
        cache.applyContentMetadataMutations(key, ContentMetadataMutations().also {
            ContentMetadataMutations.setContentLength(it, audio.size.toLong())
        })
        val failures = LinkedBlockingQueue<PlaybackFailure>()
        val requests = LinkedBlockingQueue<SongItem>()
        launchQueue(listOf(warmup)).use {
            awaitPlaying(warmup.id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val provider = onMain { requireNotNull(SourceRouter.provider(MusicSource.BILIBILI)) }
            val previous = onMain { requireNotNull(PlaybackService.onPlaybackError) }
            try {
                main {
                    PlaybackService.onPlaybackError = { id, failure, failedUrl ->
                        previous(id, failure, failedUrl)
                        if (id == track.id) failures.add(failure)
                    }
                    SourceRouter.register(object : MusicSourceProvider by provider {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            requests.add(song)
                            return if (NetworkAvailability.isOnline(app)) SongUrlResult(
                                "asset:///playback-regression-silence.wav?bili-miss=1", level,
                                cachedContent = OfflineContent(OfflineContent.FULL),
                            ) else null
                        }
                    })
                    val command = PlaybackCommands.intent(app).putExtra("url", url)
                        .putExtra("songId", track.id).putExtra("sourceKey", track.source)
                        .putExtra("sourceId", track.sourceId).putExtra("title", "B站缓存缺口夹具")
                        .putExtra("startPositionMs", 8_000L).putExtra("playRevision", app.playback.beginUserPlayIntent())
                    PlaybackCommands.putFileContent(command, OfflineContent(OfflineContent.FULL))
                    service.onStartCommand(command, 0, 0)
                }
                assertTrue(failures.poll(12, TimeUnit.SECONDS)?.looksLikeSource == true)
                main {
                    assertTrue("Recovery recognizes the same cache key as Media3", service.waitingForUncachedAudio)
                    assertEquals(track.id, PlaybackStateManager.serviceResumeState(app)?.songId)
                }
                assertTrue(requests.isEmpty())
                setFixtureWifi(true)
                val requested = requireNotNull(requests.poll(6, TimeUnit.SECONDS))
                assertEquals(track.id, requested.id)
                assertEquals(track.sourceId, requested.sourceId)
                awaitPlaying(track.id)
                main { assertTrue(service.player.currentPosition in 8_000L..10_999L) }
            } finally {
                main {
                    PlaybackService.onPlaybackError = previous
                    SourceRouter.register(provider)
                    app.playback.stopService()
                }
                setFixtureWifi(false)
                cache.removeResource(key)
            }
        }
    }

    private fun verifyGappedCacheRecovery(controllerSelection: Boolean) {
        val successor = prepareTracks(gapless = false).first()
        val track = successor.copy(id = if (controllerSelection) 962_081L else 962_080L, name = "音频缺段夹具")
        val initial = if (controllerSelection) listOf(successor) else listOf(track, successor)
        val url = OfflineKeys.withKey("https://offline.invalid/${track.id}.wav", track.id, "higher")
        val key = requireNotNull(OfflineKeys.keyOf(url))
        val content = OfflineContent(OfflineContent.FULL)
        val failures = LinkedBlockingQueue<PlaybackFailure>()
        val requests = LinkedBlockingQueue<Long>()
        assertTrue(OfflineAudioCache.removeSong(app, track.id))
        cacheSilence(track.id)
        assertFalse(OfflineAudioCache.hasIncompleteFile(app, key))
        launchQueue(initial).use {
            awaitPlaying(initial.first().id)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val provider = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val originalError = onMain { requireNotNull(PlaybackService.onPlaybackError) }
            val future = if (controllerSelection) onMain {
                val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, token).buildAsync()
            } else null
            try {
                if (!controllerSelection) main {
                    service.player.stop()
                    service.player.clearMediaItems()
                }
                cacheSilenceWithGap(track.id, prefixBytes = 32_044)
                assertFalse(OfflineAudioCache.isComplete(app, key))
                val controller = future?.get(8, TimeUnit.SECONDS)
                main {
                    PlaybackService.onPlaybackError = { id, failure, failedUrl ->
                        originalError(id, failure, failedUrl)
                        if (id == track.id) failures.add(failure)
                    }
                    SourceRouter.register(object : MusicSourceProvider by provider {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            requests.add(song.id)
                            return if (NetworkAvailability.isOnline(app)) {
                                SongUrlResult("asset:///playback-regression-silence.wav?gapped=${song.id}", level, cachedContent = content)
                            } else null
                        }

                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome =
                            resolveUrl(song, level)?.let(ResolveOutcome::ok)
                                ?: ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
                    })
                    if (controller != null) {
                        val current = MediaItem.Builder().setMediaId("song:${track.id}").setUri(url).build()
                        val next = MediaItem.Builder().setMediaId("song:${successor.id}").build()
                        controller.setMediaItems(listOf(current, next), 0, 8_000L)
                        controller.prepare()
                        controller.play()
                    } else {
                        val revision = app.playback.beginUserPlayIntent()
                        val command = PlaybackCommands.intent(app).putExtra("url", url)
                            .putExtra("songId", track.id).putExtra("title", track.name)
                            .putExtra("startPositionMs", 8_000L).putExtra("playRevision", revision)
                        PlaybackCommands.putFileContent(command, content)
                        service.onStartCommand(command, 0, 0)
                    }
                }
                assertTrue(failures.poll(12, TimeUnit.SECONDS)?.looksLikeSource == true)
                main {
                    assertTrue("The failed seek must wait for the missing range", service.waitingForUncachedAudio)
                    val saved = requireNotNull(PlaybackStateManager.serviceResumeState(app))
                    assertEquals(track.id, saved.songId)
                    assertEquals(8_000L, saved.resumePositionMs)
                    assertTrue(requireNotNull(saved.resumeNetworkDeadlineMs) > System.currentTimeMillis())
                }
                assertTrue(requests.isEmpty())
                setFixtureWifi(true)
                val requested: Long? = requests.poll(6, TimeUnit.SECONDS)
                assertEquals(track.id, requested)
                awaitPlaying(track.id)
                main {
                    assertEquals(controllerSelection, service.controllerOwnsQueue)
                    assertTrue(service.player.currentPosition in 8_000L..10_999L)
                    if (controllerSelection) requireNotNull(controller).seekToNextMediaItem()
                    else app.playback.queue.skip(forward = true)
                }
                awaitPlaying(successor.id)
            } finally {
                main {
                    future?.let(MediaController::releaseFuture)
                    PlaybackService.onPlaybackError = originalError
                    SourceRouter.register(provider)
                    app.playback.stopService()
                }
                setFixtureWifi(false)
                OfflineAudioCache.removeSong(app, track.id)
            }
        }
    }

    @Test
    fun offlineControllerCacheMissRetainsTheCheckpointThroughAnotherServiceRecreation() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.RECREATE)

    @Test
    fun offlinePhoneCacheMissRetainsTheCheckpointThroughAnotherServiceRecreation() =
        verifyCachedRangeWait(controllerSelection = false, CachedRangeFollowUp.RECREATE)

    @Test
    fun aPhoneCacheMissCanResumeOfflineIfACompleteFileArrivesBeforeServiceRecreation() =
        verifyCachedRangeWait(controllerSelection = false, CachedRangeFollowUp.COMPLETE_CACHE)

    @Test
    fun aControllerCacheMissCanResumeOfflineIfACompleteFileArrivesBeforeServiceRecreation() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.COMPLETE_CACHE)

    @Test
    fun aPhoneCacheMissResumesWhenTheMissingAudioIsCachedWhileStillOffline() =
        verifyCachedRangeWait(controllerSelection = false, CachedRangeFollowUp.FILL_LIVE_CACHE)

    @Test
    fun aControllerCacheMissResumesWhenTheMissingAudioIsCachedWhileStillOffline() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.FILL_LIVE_CACHE)

    @Test
    fun aRecreatedPhoneServiceResumesIfTheCacheFillsWhileItWaits() =
        verifyCachedRangeWait(controllerSelection = false, CachedRangeFollowUp.FILL_RECREATED_CACHE)

    @Test
    fun aRecreatedControllerServiceResumesIfTheCacheFillsWhileItWaits() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.FILL_RECREATED_CACHE)

    @Test
    fun aPhoneCacheMissResumesAfterTheCompleteCacheIsMarkedUsable() =
        verifyCachedRangeWait(controllerSelection = false, CachedRangeFollowUp.FILL_LIVE_CACHE, ReplacementCache.REVALIDATED)

    @Test
    fun aRecreatedControllerResumesAfterTheCompleteCacheIsMarkedUsable() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.FILL_RECREATED_CACHE, ReplacementCache.REVALIDATED)

    @Test
    fun aPhoneCacheMissStartsTheCompleteFileWhenPreviewsAreDisabledDuringTheWait() =
        verifyCachedRangeWait(controllerSelection = false, CachedRangeFollowUp.FILL_LIVE_CACHE, ReplacementCache.FULL_AFTER_PREVIEW)

    @Test
    fun aRecreatedControllerStartsTheCompleteFileWhenPreviewsAreDisabledDuringTheWait() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.FILL_RECREATED_CACHE, ReplacementCache.FULL_AFTER_PREVIEW)

    @Test
    fun controllerPlayRetriesTheCacheCheckInterruptedByPause() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.PAUSE_DURING_CACHE_CHECK)

    @Test
    fun anExpiredCacheMissCheckpointDoesNotRestartPlayback() {
        val track = prepareTracks(gapless = false).first()
        launchQueue(listOf(track)).use { scenario ->
            awaitPlaying(track.id)
            val original = onMain { requireNotNull(PlaybackService.instance) }
            removeTask(scenario)
            main { original.stopSelf() }
            await("The original service was released") { PlaybackService.instance == null }
            PlaybackStateManager.saveState(
                app, track.id, track.name, "", "", false, resumeService = true,
                resumePositionMs = 8_000L, resumeFileVariant = "",
                resumeNetworkDeadlineMs = System.currentTimeMillis() - 1_000L,
            )
            try {
                val service = startServiceForSystemCallback(Service.START_NOT_STICKY)
                main {
                    assertFalse(service.hasPlayableItem())
                    assertFalse(service.player.playWhenReady)
                }
            } finally {
                PlaybackStateManager.clearState(app)
            }
        }
    }

    @Test
    fun anOnlineControllerRestartHonorsTheOriginalCacheMissDeadline() {
        val warmup = prepareTracks(gapless = false).first()
        val selected = warmup.copy(id = 962_195L, name = "取链超时夹具")
        cacheSilence(selected.id)
        val source = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val started = CompletableDeferred<Unit>()
        val cancelled = CompletableDeferred<Unit>()
        val scenario = launchQueue(listOf(warmup))
        try {
            awaitPlaying(warmup.id)
            val original = onMain { requireNotNull(PlaybackService.instance) }
            selectFixtureControllerQueue(original, listOf(selected, warmup), 8_000L)
            val queue = requireNotNull(PlaybackStateManager.controllerQueueForResume(app, TrackKey.ofSong(selected)))
            removeTask(scenario)
            main { original.stopSelf() }
            await("The original controller service was released") { PlaybackService.instance == null }
            assertTrue(OfflineAudioCache.removeSong(app, selected.id))
            main {
                SourceRouter.register(object : MusicSourceProvider by source {
                    override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                        if (song.id != selected.id) return null
                        started.complete(Unit)
                        try {
                            awaitCancellation()
                        } finally {
                            cancelled.complete(Unit)
                        }
                    }
                })
            }
            setFixtureWifi(true)
            val deadline = System.currentTimeMillis() + 5_000L
            PlaybackStateManager.saveState(
                app, selected.id, selected.name, "", "", false, resumeService = true,
                controllerQueue = queue, resumePositionMs = 8_000L, resumeFileVariant = "",
                resumeNetworkDeadlineMs = deadline,
            )
            val restarted = startServiceForSystemCallback(Service.START_STICKY)
            await("The online request starts before the saved deadline") { started.isCompleted }
            assertTrue(System.currentTimeMillis() < deadline)
            await("Expiry cancels the hanging online lookup", timeoutMs = 8_000L) { cancelled.isCompleted }
            assertTrue(NetworkAvailability.isOnline(app))
            await("The expired attempt can no longer restart playback") {
                PlaybackService.instance == null ||
                    !restarted.hasPlayableItem() &&
                    restarted.onStartCommand(PlaybackCommands.intent(app), 0, 0) == Service.START_NOT_STICKY
            }
        } finally {
            setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity {
                    SourceRouter.register(source)
                    app.playback.stopService()
                }
            }
            OfflineAudioCache.removeSong(app, selected.id)
        }
    }

    @Test
    fun controllerPlayKeepsThePausedQueueAfterTheOldCacheMissWaitExpires() =
        verifyExpiredPausedCacheMiss(phonePlay = false)

    @Test
    fun phonePlayKeepsThePausedControllerQueueAfterTheOldCacheMissWaitExpires() =
        verifyExpiredPausedCacheMiss(phonePlay = true)

    private fun verifyExpiredPausedCacheMiss(phonePlay: Boolean) {
        val warmup = prepareTracks(gapless = false).first()
        val id = if (phonePlay) 962_193L else 962_191L
        val selected = warmup.copy(id = id, name = "超时后的续播夹具")
        val successor = warmup.copy(id = id + 1, name = "原下一首")
        cacheSilence(selected.id)
        cacheSilence(successor.id)
        launchQueue(listOf(warmup)).use {
            try {
                awaitPlaying(warmup.id)
                val original = onMain { requireNotNull(PlaybackService.instance) }
                selectFixtureControllerQueue(original, listOf(selected, successor), 8_000L)
                val queue = requireNotNull(PlaybackStateManager.controllerQueueForResume(app, TrackKey.ofSong(selected)))
                main {
                    original.player.pause()
                    original.stopSelf()
                }
                await("The paused original service was released") { PlaybackService.instance == null }
                assertTrue(OfflineAudioCache.removeSong(app, selected.id))
                // Represent a pause that outlasted the saved automatic recovery window.
                val expired = System.currentTimeMillis() - 1_000L
                PlaybackStateManager.saveState(
                    app, selected.id, selected.name, "", "", false,
                    controllerQueue = queue, resumePositionMs = 8_000L, resumeFileVariant = "",
                    resumeNetworkDeadlineMs = expired,
                )
                PlaybackStateManager.saveManualServiceResumeIntent(app, true)
                assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                if (phonePlay) {
                    main {
                        assertFalse(app.playback.isPlaying.value)
                        app.playback.togglePlayPause()
                    }
                }
                withController { controller ->
                    if (!phonePlay) main { controller.play() }
                    await("An explicit Play renews the expired cache-miss wait") {
                        val saved = PlaybackStateManager.serviceResumeState(app)
                        saved?.songId == selected.id && saved.resumePositionMs == 8_000L &&
                            (saved.resumeNetworkDeadlineMs ?: 0L) > System.currentTimeMillis()
                    }
                    cacheWholeFixtureThroughDataSource(selected.id, initiallyUsable = true)
                    awaitPlaying(selected.id)
                    await("The selected item and the original successor are restored") {
                        PlaybackService.instance?.player?.mediaItemCount == 2
                    }
                    main {
                        val restored = requireNotNull(PlaybackService.instance)
                        assertTrue(restored.controllerOwnsQueue)
                        assertTrue(restored.player.currentPosition in 8_000L..11_999L)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(successor.id)
                }
            } finally {
                main { app.playback.stopService() }
                OfflineAudioCache.removeSong(app, selected.id)
                OfflineAudioCache.removeSong(app, successor.id)
            }
        }
    }

    @Test
    fun losingTheDefaultRouteCancelsTheInFlightCachedRangeRecovery() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.LOSE_ROUTE)

    @Test
    fun switchingToWifiReissuesTheLiveCacheMissLookupAtTheOriginalCheckpoint() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.SWITCH_ROUTE)

    @Test
    fun controllerPlayResumesThePausedQueueAfterACachedRangeFailure() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.CONTROLLER_PLAY)

    @Test
    fun phonePlayResumesThePausedControllerQueueAfterACachedRangeFailure() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.PHONE_PLAY)

    @Test
    fun controllerPlayResumesThePausedCacheMissAfterRecreatingTheService() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.RECREATED_CONTROLLER_PLAY)

    @Test
    fun phonePlayResumesThePausedControllerCacheMissAfterRecreatingTheService() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.RECREATED_PHONE_PLAY)

    @Test
    fun controllerPlayRestoresAPausedLiveCacheMissAfterTheServiceStops() =
        verifyCachedRangeWait(controllerSelection = true, CachedRangeFollowUp.STOPPED_CONTROLLER_PLAY)

    private enum class CachedRangeFollowUp {
        WAIT, RECREATE, COMPLETE_CACHE, FILL_LIVE_CACHE, FILL_RECREATED_CACHE, PAUSE_DURING_CACHE_CHECK, LOSE_ROUTE,
        SWITCH_ROUTE, CONTROLLER_PLAY, PHONE_PLAY, RECREATED_CONTROLLER_PLAY, RECREATED_PHONE_PLAY, STOPPED_CONTROLLER_PLAY,
    }

    private enum class ReplacementCache { SAME_FILE, REVALIDATED, FULL_AFTER_PREVIEW }

    private fun verifyCachedRangeWait(
        controllerSelection: Boolean, followUp: CachedRangeFollowUp = CachedRangeFollowUp.WAIT,
        replacement: ReplacementCache = ReplacementCache.SAME_FILE,
    ) {
        val successor = prepareTracks(gapless = false).first()
        val firstId = when (followUp) {
            CachedRangeFollowUp.WAIT -> 962_053L
            CachedRangeFollowUp.RECREATE -> 962_055L
            CachedRangeFollowUp.COMPLETE_CACHE -> 962_072L
            CachedRangeFollowUp.FILL_LIVE_CACHE -> 962_087L
            CachedRangeFollowUp.FILL_RECREATED_CACHE -> 962_089L
            CachedRangeFollowUp.PAUSE_DURING_CACHE_CHECK -> 962_110L
            CachedRangeFollowUp.LOSE_ROUTE -> 962_058L
            CachedRangeFollowUp.SWITCH_ROUTE -> 962_213L
            CachedRangeFollowUp.CONTROLLER_PLAY -> 962_064L
            CachedRangeFollowUp.PHONE_PLAY -> 962_065L
            CachedRangeFollowUp.RECREATED_CONTROLLER_PLAY -> 962_091L
            CachedRangeFollowUp.RECREATED_PHONE_PLAY -> 962_092L
            CachedRangeFollowUp.STOPPED_CONTROLLER_PLAY -> 962_124L
        }
        val manualPlayAfterRestart = followUp == CachedRangeFollowUp.RECREATED_CONTROLLER_PLAY ||
            followUp == CachedRangeFollowUp.RECREATED_PHONE_PLAY
        val manualPlay = manualPlayAfterRestart || followUp == CachedRangeFollowUp.CONTROLLER_PLAY ||
            followUp == CachedRangeFollowUp.PHONE_PLAY
        val usesPhonePlay = followUp == CachedRangeFollowUp.PHONE_PLAY || followUp == CachedRangeFollowUp.RECREATED_PHONE_PLAY
        val cacheAddedForRestart = followUp == CachedRangeFollowUp.COMPLETE_CACHE
        val pausesDuringCacheCheck = followUp == CachedRangeFollowUp.PAUSE_DURING_CACHE_CHECK
        val stopsWhilePaused = followUp == CachedRangeFollowUp.STOPPED_CONTROLLER_PLAY
        val cacheAddedLive = followUp == CachedRangeFollowUp.FILL_LIVE_CACHE || pausesDuringCacheCheck
        val cacheAddedAfterRestart = followUp == CachedRangeFollowUp.FILL_RECREATED_CACHE
        val cacheAdded = cacheAddedForRestart || cacheAddedLive || cacheAddedAfterRestart || stopsWhilePaused
        val switchesToFull = replacement == ReplacementCache.FULL_AFTER_PREVIEW
        val switchesDefaultRoute = followUp == CachedRangeFollowUp.SWITCH_ROUTE
        val changesRouteDuringLookup = switchesDefaultRoute || followUp == CachedRangeFollowUp.LOSE_ROUTE
        val initialContent = if (switchesToFull) OfflineContent(OfflineContent.TRIAL, 60, 75)
            else OfflineContent(OfflineContent.FULL)
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val allowedPreviews = TrialPlaybackSetting.read(settings)
        val oldWifiQuality = settings.getInt(QualityLadder.KEY_WIFI, 3)
        val oldMobileQuality = settings.getInt(QualityLadder.KEY_MOBILE, 1)
        if (switchesToFull) settings.edit().putBoolean(TrialPlaybackSetting.KEY, true).apply()
        val track = successor.copy(id = if (controllerSelection) firstId else firstId + 1L, name = "部分缓存夹具")
        assertTrue(OfflineAudioCache.removeSong(app, track.id))
        cacheSilence(track.id, initialContent)
        val errors = LinkedBlockingQueue<PlaybackFailure>()
        val requests = LinkedBlockingQueue<Long>()
        val requestedLevels = LinkedBlockingQueue<String>()
        val firstRetry = CompletableDeferred<Unit>()
        val firstRetryCancelled = CompletableDeferred<Unit>()
        val url = "asset:///playback-regression-silence.wav?after=range-failure"
        val initial = if (controllerSelection) listOf(successor) else listOf(track, successor)
        launchQueue(initial).use { scenario ->
            awaitPlaying(initial.first().id)
            val source = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val originalError = onMain { requireNotNull(PlaybackService.onPlaybackError) }
            val original = onMain { requireNotNull(PlaybackService.instance) }
            try {
                if (controllerSelection) selectFixtureControllerQueue(original, listOf(track, successor), 8_000L)
                else {
                    main {
                        original.onStartCommand(
                            PlaybackCommands.intent(app).putExtra("action", "seek").putExtra("position", 8_000L), 0, 0,
                        )
                    }
                }
                removeTask(scenario)
                main { original.stopSelf() }
                await("The original controller service was released") { PlaybackService.instance == null }
                cacheSilence(track.id, initialContent, cachedBytes = 32_044)
                main {
                    if (switchesDefaultRoute) {
                        settings.edit().putInt(QualityLadder.KEY_WIFI, 3).putInt(QualityLadder.KEY_MOBILE, 0).apply()
                    }
                    PlaybackService.onPlaybackError = { id, failure, failedUrl ->
                        if (id == track.id) errors.add(failure)
                        originalError(id, failure, failedUrl)
                    }
                    SourceRouter.register(object : MusicSourceProvider by source {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            requests.add(song.id)
                            if (!NetworkAvailability.isOnline(app)) return null
                            if (changesRouteDuringLookup && song.id == track.id) {
                                requestedLevels.add(level)
                                if (firstRetry.complete(Unit)) {
                                    try {
                                        awaitCancellation()
                                    } finally {
                                        firstRetryCancelled.complete(Unit)
                                    }
                                }
                            }
                            return SongUrlResult(url, level, cachedContent = OfflineContent(OfflineContent.FULL))
                        }

                        override suspend fun resolveUrlOutcome(song: SongItem, level: String): ResolveOutcome =
                            resolveUrl(song, level)?.let(ResolveOutcome::ok)
                                ?: ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
                    })
                }
                var service = startServiceForSystemCallback(Service.START_STICKY)
                fun fillCache() {
                    if (switchesToFull) cacheSilence(track.id, cachedBytes = 32_044)
                    val url = cacheWholeFixtureThroughDataSource(
                        track.id, initiallyUsable = replacement != ReplacementCache.REVALIDATED,
                    )
                    if (replacement == ReplacementCache.SAME_FILE) return
                    SystemClock.sleep(3_500L)
                    main { assertFalse("The new file remains ineligible before the policy change", service.hasPlayableItem()) }
                    assertTrue(requests.isEmpty())
                    if (switchesToFull) settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
                    else OfflineUrlStore.setPlaybackUsable(url, true)
                }
                assertTrue(errors.poll(12, TimeUnit.SECONDS)?.looksLikeSource == true)
                SystemClock.sleep(3_000L)
                main {
                    assertEquals(controllerSelection, service.controllerOwnsQueue)
                    assertFalse("The retry must wait instead of reopening the incomplete cache", service.hasPlayableItem())
                }
                if (switchesToFull) assertEquals(
                    initialContent.variant, PlaybackStateManager.serviceResumeState(app)?.resumeFileVariant,
                )
                if (followUp == CachedRangeFollowUp.RECREATE || cacheAddedForRestart || cacheAddedAfterRestart || manualPlayAfterRestart) {
                    val before = onMain { PlaybackStateManager.serviceResumeState(app) }
                    assertEquals("The failed seek must remain restorable", track.id, before?.songId)
                    val position = requireNotNull(before?.resumePositionMs)
                    val deadline = requireNotNull(before?.resumeNetworkDeadlineMs)
                    assertTrue(position in 8_000L..12_000L)
                    assertTrue(deadline > System.currentTimeMillis())
                    main {
                        assertEquals(Service.START_STICKY, service.onStartCommand(PlaybackCommands.intent(app), 0, 0))
                        service.stopSelf()
                    }
                    await("The service waiting after a cache miss was released") { PlaybackService.instance == null }
                    if (cacheAddedForRestart) cacheSilence(track.id, level = "standard")
                    service = startServiceForSystemCallback(Service.START_STICKY)
                    if (!cacheAddedForRestart) {
                        await("A second service retains the same failed seek while offline", timeoutMs = 4_000L) {
                            val checkpoint = PlaybackStateManager.serviceResumeState(app)
                            !service.hasPlayableItem() && checkpoint?.resumePositionMs == position &&
                                checkpoint.resumeNetworkDeadlineMs == deadline
                        }
                        assertEquals("The next service must not open the same missing range", null, errors.poll(6, TimeUnit.SECONDS))
                    }
                    assertTrue(requests.isEmpty())
                    if (cacheAddedAfterRestart) fillCache()
                } else if (cacheAddedLive) {
                    if (pausesDuringCacheCheck) pauseTheCacheCheckAndPlay(service, track.id)
                    else fillCache()
                } else if (stopsWhilePaused) {
                    val before = requireNotNull(PlaybackStateManager.serviceResumeState(app))
                    withController { controller -> main { controller.pause() } }
                    await("Pause revokes the active cache-miss wait") {
                        !service.player.playWhenReady && PlaybackStateManager.serviceResumeState(app) == null
                    }
                    main { service.stopSelf() }
                    await("The service holding a paused cache miss was released") { PlaybackService.instance == null }
                    val parked = requireNotNull(PlaybackStateManager.serviceResumeState(app, manual = true))
                    assertEquals(before.resumePositionMs, parked.resumePositionMs)
                    assertEquals(before.resumeNetworkDeadlineMs, parked.resumeNetworkDeadlineMs)
                    fillCache()
                    SystemClock.sleep(800L)
                    assertEquals(null, PlaybackService.instance)
                    withController { controller ->
                        main { controller.play() }
                        awaitPlaying(track.id)
                    }
                    service = onMain { requireNotNull(PlaybackService.instance) }
                    val savedPosition = requireNotNull(before.resumePositionMs)
                    main { assertTrue(service.player.currentPosition in savedPosition..(savedPosition + 2_999L)) }
                } else if (!manualPlay) {
                    assertEquals("A confirmed offline miss must wait for a route", null, requests.poll(17, TimeUnit.SECONDS))
                }
                if (!cacheAdded) {
                    if (manualPlay) resumePausedCacheMiss(service, requests, usePhone = usesPhonePlay)
                    else if (switchesDefaultRoute) enableFixtureCellularDefault(DefaultNetworkObserver(app))
                    else setFixtureWifi(true)
                    val request: Long? = requests.poll(6, TimeUnit.SECONDS)
                    assertEquals("Playback requests the original track", track.id, request)
                }
                if (changesRouteDuringLookup) {
                    await("The first recovery lookup is suspended") { firstRetry.isCompleted }
                    if (switchesDefaultRoute) {
                        assertEquals("standard", requestedLevels.poll(5, TimeUnit.SECONDS))
                        switchFixtureToWifiWhileOnline(DefaultNetworkObserver(app))
                    } else setFixtureWifi(false)
                    await("The changed default route cancels the lookup", timeoutMs = 4_000L) {
                        firstRetryCancelled.isCompleted && (switchesDefaultRoute || !service.hasPlayableItem())
                    }
                    if (!switchesDefaultRoute) {
                        assertEquals(null, requests.poll(3, TimeUnit.SECONDS))
                        setFixtureWifi(true)
                    }
                    val renewed: Long? = requests.poll(6, TimeUnit.SECONDS)
                    assertEquals(track.id, renewed)
                    if (switchesDefaultRoute) assertEquals("lossless", requestedLevels.poll(5, TimeUnit.SECONDS))
                }
                await("The original item resumes at the position for the selected file") {
                    val queueRestored = if (controllerSelection) service.player.mediaItemCount == 2 else app.playback.queue.index == 0
                    val expectedPosition = if (switchesToFull) 0L..2_999L else 8_000L..12_999L
                    queueRestored && service.controllerOwnsQueue == controllerSelection && service.player.isPlaying &&
                        service.playingTrackKey()?.id == track.id && service.player.currentPosition in expectedPosition
                }
                main {
                    if (cacheAdded) {
                        val uri = service.player.currentMediaItem?.localConfiguration?.uri?.toString().orEmpty()
                        assertEquals("standard", OfflineKeys.keyOf(uri)?.let(OfflineKeys::levelOf))
                        assertFalse(NetworkAvailability.isOnline(app))
                        assertTrue(requests.isEmpty())
                    }
                    if (controllerSelection) service.player.seekToNextMediaItem()
                    else app.playback.queue.skip(forward = true)
                }
                awaitPlaying(successor.id)
            } finally {
                main {
                    PlaybackService.onPlaybackError = originalError
                    SourceRouter.register(source)
                }
                ActivityScenario.launch(MainActivity::class.java).use { reopened ->
                    reopened.onActivity { app.playback.stopService() }
                }
                if (switchesDefaultRoute) {
                    setFixtureRadio("data", enabled = false)
                    settings.edit().putInt(QualityLadder.KEY_WIFI, oldWifiQuality)
                        .putInt(QualityLadder.KEY_MOBILE, oldMobileQuality).apply()
                }
                setFixtureWifi(false)
                OfflineAudioCache.removeSong(app, track.id)
                if (switchesToFull) settings.edit().putBoolean(TrialPlaybackSetting.KEY, allowedPreviews).apply()
            }
        }
    }

    private fun cacheWholeFixtureThroughDataSource(id: Long, initiallyUsable: Boolean): String {
        val level = "standard"
        val url = OfflineKeys.withKey("asset:///playback-regression-silence.wav?fill=$id", id, level)
        OfflineUrlStore.rememberResult(app, SongUrlResult(url, level, cachedContent = OfflineContent(OfflineContent.FULL)))
        if (!initiallyUsable) OfflineUrlStore.setPlaybackUsable(url, false)
        val source = OfflineAudioCache.dataSourceFactory(app).createDataSourceForDownloading()
        CacheWriter(source, DataSpec.Builder().setUri(Uri.parse(url)).build(), null, null).cache()
        assertTrue(OfflineAudioCache.isComplete(app, OfflineKeys.key(id, level)))
        return url
    }

    private fun pauseTheCacheCheckAndPlay(service: PlaybackService, id: Long) = withController { controller ->
        val fileCommitted = CountDownLatch(1)
        val releaseIndex = CountDownLatch(1)
        val publishAndHoldIndex = FutureTask<Unit> {
            OfflineUrlStore.mutate(app) {
                cacheWholeFixtureThroughDataSource(id, initiallyUsable = true)
                fileCommitted.countDown()
                check(releaseIndex.await(15, TimeUnit.SECONDS))
            }
        }
        Thread(publishAndHoldIndex, "playback-cache-test").start()
        try {
            assertTrue("The new audio was committed", fileCommitted.await(5, TimeUnit.SECONDS))
            await("The playback cache lookup is waiting for the index", timeoutMs = 5_000L) {
                Thread.getAllStackTraces().values.any { frames ->
                    frames.any {
                        it.className == OfflineUrlStore::class.java.name && it.methodName.startsWith("recallPlaybackResult")
                    }
                }
            }
            main { controller.pause() }
            await("The pause revoked the pending automatic playback") {
                !service.player.playWhenReady && PlaybackStateManager.serviceResumeState(app) == null
            }
        } finally {
            releaseIndex.countDown()
        }
        publishAndHoldIndex.get(4, TimeUnit.SECONDS)
        main {
            assertFalse(service.hasPlayableItem())
            controller.play()
        }
    }

    private fun resumePausedCacheMiss(service: PlaybackService, requests: LinkedBlockingQueue<Long>, usePhone: Boolean) {
        val future = onMain {
            MediaController.Builder(app, SessionToken(app, ComponentName(app, PlaybackService::class.java))).buildAsync()
        }
        try {
            val controller = future.get(8, TimeUnit.SECONDS)
            main {
                assertTrue(controller.isCommandAvailable(Player.COMMAND_PLAY_PAUSE))
                controller.pause()
            }
            await("Pausing revokes automatic cache-miss playback") {
                !service.player.playWhenReady && PlaybackStateManager.serviceResumeState(app) == null
            }
            setFixtureWifi(true)
            assertEquals("Reconnecting while paused must not start recovery", null, requests.poll(4, TimeUnit.SECONDS))
            main {
                if (usePhone) {
                    assertFalse(app.playback.isPlaying.value)
                    app.playback.togglePlayPause()
                } else controller.play()
            }
        } finally {
            main { MediaController.releaseFuture(future) }
        }
    }

    @Test
    fun aCompleteCachedSeekFallbackKeepsTheSavedPreviewIntervalAndTheCurrentSetting() {
        val id = 962_052L
        val preview = OfflineContent(OfflineContent.TRIAL, 60, 75)
        fun reopen(preferNonPreview: Boolean = false, seek: CachedSeek = CachedSeek(preview.variant)) = requireNotNull(
            OfflineUrlStore.recallPlaybackResult(app, id, "higher", preferNonPreview, seek = seek),
        )
        assertTrue(OfflineAudioCache.removeSong(app, id))
        try {
            cacheSilence(id, preview, cachedBytes = 32_044)
            cacheSilence(id, OfflineContent(OfflineContent.TRIAL, 75, 90), level = "standard")
            cacheSilence(id, level = "standard")
            assertEquals("higher", reopen().actualLevel)
            assertEquals(preview.variant, reopen(seek = CachedSeek()).offlineContent().variant)
            cacheSilence(id, preview, level = "lossless")
            assertEquals("lossless", reopen().actualLevel)
            assertEquals(preview.variant, reopen().offlineContent().variant)
            assertEquals(OfflineContent.FULL, reopen(preferNonPreview = true).offlineContent().kind)
        } finally {
            OfflineAudioCache.removeSong(app, id)
        }
    }

    @Test
    fun aCutAudioConnectionAfterHandoverKeepsTheControllerCheckpointAcrossRestart() =
        verifyCutAudioCheckpoint(CutAudioFollowUp.RESTART)

    @Test
    fun pausingACutOnlineStreamKeepsItsCheckpointForExplicitControllerPlay() =
        verifyCutAudioCheckpoint(CutAudioFollowUp.PAUSE)

    @Test
    fun aSecondServiceRecreationKeepsTheCutStreamsCheckpointDuringOnlineLookup() =
        verifyCutAudioCheckpoint(CutAudioFollowUp.RESTART_DURING_LOOKUP)

    @Test
    fun aNewControllerSelectionDisplacesTheCutStreamsRecoveryWhileLookingUp() =
        verifyCutAudioCheckpoint(CutAudioFollowUp.NEW_SELECTION)

    @Test
    fun aCutOlderStreamCannotInterruptTheWaitingOfflineControllerSelection() =
        verifyCutAudioCheckpoint(CutAudioFollowUp.OFFLINE_NEW_SELECTION)

    @Test
    fun aSocketResetWithoutAnHttpResponseCanResumeTheOriginalStream() =
        verifyCutAudioCheckpoint(CutAudioFollowUp.SOCKET_RESET)

    @Test
    fun anHttpRejectionDoesNotAutomaticallyRestoreTheCutStream() =
        verifyCutAudioCheckpoint(CutAudioFollowUp.REJECTED)

    private enum class CutAudioFollowUp {
        RESTART, PAUSE, RESTART_DURING_LOOKUP, NEW_SELECTION, OFFLINE_NEW_SELECTION, SOCKET_RESET, REJECTED,
    }

    private fun verifyCutAudioCheckpoint(followUp: CutAudioFollowUp) {
        val successor = prepareTracks(gapless = false).first()
        val selected = successor.copy(id = 962_231L, name = "换网断流夹具")
        val newChoice = selected.copy(id = 962_234L, name = "断流后重新选曲夹具")
        val track = TrackKey.ofSong(selected)
        val audio = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val routes = DefaultNetworkObserver(app)
        val cut = CountDownLatch(1)
        val handover = CountDownLatch(1)
        val initialResponse = CountDownLatch(1)
        val errors = LinkedBlockingQueue<Pair<PlaybackFailure, Long?>>()
        val holdRestartLookup = CompletableDeferred<Unit>()
        val restartLookupStarted = CompletableDeferred<Unit>()
        val allowReplacement = CompletableDeferred<Unit>()
        val recoveryStarted = CompletableDeferred<Unit>()
        val recoveryCancelled = CompletableDeferred<Unit>()
        val newSelectionStarted = CompletableDeferred<Unit>()
        val allowNewSelection = CompletableDeferred<Unit>()
        val recovered = "asset:///playback-regression-silence.wav?after-cut-stream"
        val full = OfflineContent(OfflineContent.FULL)
        val pauseBeforeRestart = followUp == CutAudioFollowUp.PAUSE
        val waitingNewSelection = followUp == CutAudioFollowUp.OFFLINE_NEW_SELECTION
        assertTrue(OfflineAudioCache.removeSong(app, selected.id))
        if (waitingNewSelection) assertTrue(OfflineAudioCache.removeSong(app, newChoice.id))
        withFailingAudioServer(retryResponse = { socket ->
            when (followUp) {
                CutAudioFollowUp.SOCKET_RESET -> socket.setSoLinger(true, 0)
                CutAudioFollowUp.REJECTED -> sendAudioFailure(socket, "403 Forbidden")
                else -> sendAudioUnavailable(socket)
            }
        }, firstResponse = { socket ->
            val header = "HTTP/1.1 200 OK\r\nContent-Length: " + audio.size +
                "\r\nContent-Type: audio/wav\r\nConnection: close\r\n\r\n"
            socket.getOutputStream().apply {
                write(header.toByteArray())
                write(audio, 0, 128_044)
                flush()
                initialResponse.countDown()
                check(handover.await(15, TimeUnit.SECONDS))
                write(audio, 128_044, 64_000)
                flush()
            }
            check(cut.await(30, TimeUnit.SECONDS))
            socket.setSoLinger(true, 0)
        }) { port ->
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            val scenario = launchQueue(listOf(successor))
            try {
                awaitPlaying(successor.id)
                enableFixtureCellularDefault(routes)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val originalError = onMain { requireNotNull(PlaybackService.onPlaybackError) }
                try {
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            private var selectedOnce = false

                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                if (song.id == newChoice.id) {
                                    newSelectionStarted.complete(Unit)
                                    allowNewSelection.await()
                                    return SongUrlResult("asset:///playback-regression-silence.wav?new-selection", level)
                                }
                                if (song.id != selected.id) {
                                    return SongUrlResult("asset:///playback-regression-silence.wav?stream-next", level)
                                }
                                if (!selectedOnce) {
                                    selectedOnce = true
                                    val url = OfflineKeys.withKey("http://127.0.0.1:$port/cut.wav", song.id, level)
                                    return SongUrlResult(url, level, cachedContent = full)
                                }
                                if (!allowReplacement.isCompleted) {
                                    if (holdRestartLookup.isCompleted) restartLookupStarted.complete(Unit)
                                    recoveryStarted.complete(Unit)
                                    try {
                                        awaitCancellation()
                                    } finally {
                                        recoveryCancelled.complete(Unit)
                                    }
                                }
                                return SongUrlResult(recovered, level, cachedContent = full)
                            }
                        })
                        PlaybackService.onPlaybackError = { id, failure, url ->
                            if (id == selected.id) errors.add(failure to service.failedFileCheckpoint(track)?.first)
                            originalError(id, failure, url)
                        }
                    }
                    var interruptedPositionMs = 0L
                    withController { controller ->
                        fun selectNewChoice() = main {
                            controller.setMediaItems(listOf(newChoice, successor).map {
                                MediaItem.Builder().setMediaId("song:${it.id}").build()
                            })
                            controller.prepare()
                            controller.play()
                        }
                        val items = listOf(selected, successor).map { MediaItem.Builder().setMediaId("song:" + it.id).build() }
                        main {
                            controller.setMediaItems(items, 0, 0L)
                            controller.prepare()
                            controller.play()
                        }
                        assertTrue(initialResponse.await(8, TimeUnit.SECONDS))
                        await("The current item is playing real buffered HTTP audio") {
                            service.playingTrackKey() == track && service.player.isPlaying &&
                                service.player.currentPosition >= 5_000L && service.player.mediaItemCount == 2
                        }
                        if (waitingNewSelection) {
                            setFixtureRadio("data", enabled = false)
                            await("The emulator loses its only default route") { !routes.snapshot().online }
                            selectNewChoice()
                            await("The new selection revokes the older stream's restart") {
                                PlaybackStateManager.serviceResumeState(app) == null
                            }
                            handover.countDown()
                            cut.countDown()
                            await("The interrupted older stream leaves the timeline", 10_000L) { !service.hasPlayableItem() }
                            assertEquals("The older stream's failure must not be delegated", null, errors.poll())
                            main { assertFalse(service.waitingForUncachedAudio) }
                            setFixtureWifi(true)
                            allowNewSelection.complete(Unit)
                            awaitPlaying(newChoice.id)
                            assertFalse(recoveryStarted.isCompleted)
                            return@withController
                        }
                        switchFixtureToWifiWhileOnline(routes) { handover.countDown() }
                        main { assertEquals(track, service.playingTrackKey()) }
                        cut.countDown()
                        val (failure, position) = requireNotNull(errors.poll(25, TimeUnit.SECONDS)) {
                            "The cut HTTP stream must reach the playback error handler"
                        }
                        when (followUp) {
                            CutAudioFollowUp.SOCKET_RESET -> {
                                assertEquals(null, failure.httpResponseCode)
                                assertEquals(PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED, failure.errorCode)
                            }
                            CutAudioFollowUp.REJECTED -> assertEquals(403, failure.httpResponseCode)
                            else -> assertEquals(503, failure.httpResponseCode)
                        }
                        interruptedPositionMs = requireNotNull(position)
                        assertTrue(interruptedPositionMs in 5_000L..12_999L)
                        if (followUp == CutAudioFollowUp.REJECTED) {
                            main { assertEquals(null, PlaybackStateManager.serviceResumeState(app)) }
                            return@withController
                        }
                        main {
                            assertTrue(routes.snapshot().usesWifi)
                            assertFalse(service.hasPlayableItem())
                            val checkpoint = requireNotNull(PlaybackStateManager.serviceResumeState(app)) {
                                "The interrupted online stream must retain restart eligibility"
                            }
                            assertEquals(selected.id, checkpoint.songId)
                            assertEquals(interruptedPositionMs, checkpoint.resumePositionMs)
                            assertTrue(requireNotNull(checkpoint.resumeNetworkDeadlineMs) > System.currentTimeMillis())
                        }
                        if (pauseBeforeRestart) {
                            main { controller.pause() }
                            await("Pausing parks the interrupted stream for an explicit Play") {
                                PlaybackStateManager.serviceResumeState(app) == null &&
                                    PlaybackStateManager.serviceResumeState(app, manual = true)?.resumePositionMs ==
                                    interruptedPositionMs
                            }
                        }
                        if (followUp == CutAudioFollowUp.NEW_SELECTION) {
                            await("Recovery is requesting a replacement for the cut stream", timeoutMs = 21_000L) {
                                recoveryStarted.isCompleted
                            }
                            selectNewChoice()
                            await("The new controller selection is waiting for its link") { newSelectionStarted.isCompleted }
                            assertEquals("The old stream must lose restart eligibility", null,
                                PlaybackStateManager.serviceResumeState(app))
                            await("The old stream lookup is cancelled") { recoveryCancelled.isCompleted }
                            allowNewSelection.complete(Unit)
                            awaitPlaying(newChoice.id)
                        }
                    }
                    if (followUp == CutAudioFollowUp.NEW_SELECTION || waitingNewSelection) return@withFailingAudioServer
                    removeTask(scenario)
                    main { service.stopSelf() }
                    await("The service with the interrupted stream was released") { PlaybackService.instance == null }
                    if (followUp == CutAudioFollowUp.RESTART_DURING_LOOKUP) {
                        val before = requireNotNull(PlaybackStateManager.serviceResumeState(app))
                        holdRestartLookup.complete(Unit)
                        val waiting = startServiceForSystemCallback(Service.START_STICKY)
                        await("The recreated service is looking up a replacement online") { restartLookupStarted.isCompleted }
                        main {
                            val pending = requireNotNull(PlaybackStateManager.serviceResumeState(app)) {
                                "An in-flight replacement must retain its original restart checkpoint"
                            }
                            assertEquals(before, pending)
                            waiting.stopSelf()
                        }
                        await("The service with the in-flight replacement was released") { PlaybackService.instance == null }
                    }
                    allowReplacement.complete(Unit)
                    if (followUp == CutAudioFollowUp.REJECTED) {
                        startServiceForSystemCallback(Service.START_NOT_STICKY)
                        return@withFailingAudioServer
                    }
                    if (pauseBeforeRestart) startServiceForSystemCallback(Service.START_NOT_STICKY)
                    else startServiceForSystemCallback(Service.START_STICKY)
                    val checkpoint = requireNotNull(PlaybackStateManager.controllerQueueForResume(app, track))
                    assertEquals(listOf(selected.id, successor.id), checkpoint.tracks.map { it.id })
                    withController { controller ->
                        if (pauseBeforeRestart) {
                            main {
                                assertFalse(controller.isPlaying)
                                controller.play()
                            }
                        }
                        awaitPlaying(selected.id)
                        val restored = onMain { requireNotNull(PlaybackService.instance) }
                        await("The original successor returns") { restored.player.mediaItemCount == 2 }
                        main {
                            assertEquals(recovered, restored.player.currentMediaItem?.localConfiguration?.uri.toString())
                            val resumedMs = restored.player.currentPosition
                            assertTrue(
                                "The restored stream resumes near $interruptedPositionMs ms: $resumedMs",
                                resumedMs in interruptedPositionMs..interruptedPositionMs + 3_000L,
                            )
                            controller.seekToNextMediaItem()
                        }
                        awaitPlaying(successor.id)
                    }
                } finally {
                    main { PlaybackService.onPlaybackError = originalError }
                }
            } finally {
                handover.countDown()
                cut.countDown()
                allowNewSelection.complete(Unit)
                scenario.close()
                setFixtureRadio("data", enabled = false)
                setFixtureWifi(false)
                ActivityScenario.launch(MainActivity::class.java).use {
                    it.onActivity {
                        SourceRouter.register(original)
                        app.playback.stopService()
                    }
                }
                OfflineAudioCache.removeSong(app, selected.id)
            }
        }
    }

    private fun withFailingAudioServer(
        firstResponse: (Socket) -> Unit = ::sendAudioUnavailable,
        retryResponse: (Socket) -> Unit = ::sendAudioUnavailable,
        action: (Int) -> Unit,
    ) {
        ServerSocket(0, 4, InetAddress.getByName("127.0.0.1")).use { server ->
            val serving = FutureTask<Unit> {
                try {
                    var first = true
                    while (!server.isClosed) {
                        server.accept().use { socket ->
                            socket.soTimeout = 4_000
                            val reader = socket.getInputStream().bufferedReader()
                            while (!reader.readLine().isNullOrEmpty()) Unit
                            if (first) {
                                first = false
                                firstResponse(socket)
                            } else retryResponse(socket)
                        }
                    }
                } catch (e: SocketException) {
                    if (!server.isClosed) throw e
                }
            }
            Thread(serving, "failing-audio-server").apply { isDaemon = true; start() }
            try {
                action(server.localPort)
            } finally {
                server.close()
                serving.get(5, TimeUnit.SECONDS)
            }
        }
    }

    private fun sendAudioUnavailable(socket: Socket) = sendAudioFailure(socket, "503 Service Unavailable")

    @Test
    fun firstTrackResumesPromptlyAfterAnEarlyGapWithFastRefill() = verifyEarlyGap()

    @Test
    fun firstTrackKeepsTheWeakNetworkReserveOnSlowRefill() = verifyEarlyGap(slow = true)

    @Test
    fun widgetPauseDuringAnEarlyGapSurvivesFastRefill() = verifyEarlyGap(pause = true)

    private fun verifyEarlyGap(slow: Boolean = false, pause: Boolean = false) {
        prepareTracks(gapless = false)
        PlaybackStateManager.clearState(app)
        val id = 963_080L
        assertTrue(OfflineAudioCache.removeSong(app, id))
        val audio = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val release = CountDownLatch(1)
        val finished = CountDownLatch(1)
        val requests = AtomicInteger()
        fun respond(socket: Socket) {
            requests.incrementAndGet()
            val output = socket.getOutputStream()
            output.write("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nContent-Length: ${audio.size}\r\nConnection: close\r\n\r\n".toByteArray())
            // The pause case must start with less than 2.5s in hand, even on a large device.
            val bytesPerSecond = (audio.size - 44) / 24
            val chunk = bytesPerSecond * 3 / if (slow) 20 else 10
            var offset = 44 + if (pause) bytesPerSecond * 23 / 10 else 4 * bytesPerSecond
            output.write(audio, 0, offset)
            output.flush()
            if (!release.await(9, TimeUnit.SECONDS)) return
            while (offset < audio.size) {
                val count = minOf(chunk, audio.size - offset)
                output.write(audio, offset, count)
                output.flush()
                offset += count
                SystemClock.sleep(100L)
            }
            finished.countDown()
        }
        withFailingAudioServer(::respond, ::respond) { port ->
            ActivityScenario.launch(MainActivity::class.java).use { scenario ->
                try {
                    await("Cold first selection") { PlaybackService.instance == null }
                    scenario.onActivity {
                        val url = OfflineKeys.withKey("http://127.0.0.1:$port/start.wav", id, "higher")
                        app.startService(PlaybackCommands.intent(app)
                            .putExtra("url", url).putExtra("songId", id).putExtra("title", "首曲短暂断流"))
                    }
                    awaitPlaying(id)
                    val player = onMain { requireNotNull(PlaybackService.instance).player }
                    await("Progress before the gap") { player.isPlaying && player.currentPosition >= 1_000 }
                    await("Buffer underrun after playback starts") {
                        player.playbackState == Player.STATE_BUFFERING && !player.isPlaying
                    }
                    val stoppedAt = onMain {
                        assertTrue(player.playWhenReady && app.playback.showPause.value)
                        player.currentPosition
                    }
                    if (pause) {
                        main { PlaybackActionReceiver().onReceive(app, Intent().putExtra("action", "pause")) }
                        await("Widget pause during underrun") { !player.playWhenReady }
                    }
                    val start = SystemClock.elapsedRealtime()
                    release.countDown()
                    if (!pause) {
                        awaitPlaying(id)
                        val waited = SystemClock.elapsedRealtime() - start
                        val buffered = onMain { player.totalBufferedDuration }
                        android.util.Log.i("ArrisRefill", "slow=$slow positionMs=$stoppedAt waitMs=$waited bufferedMs=$buffered")
                        await("Progress after recovery") { player.currentPosition > stoppedAt + 500 }
                        if (slow) assertTrue("Expected 12s reserve, got ${buffered}ms", buffered in 11_000L..13_000L)
                        else assertTrue("Fast refill took ${waited}ms", waited < 3_500L)
                    }
                    assertTrue(finished.await(9, TimeUnit.SECONDS))
                    assertEquals(1, requests.get())
                    if (pause) {
                        await("Refilled while paused") { player.playbackState == Player.STATE_READY }
                        main {
                            assertFalse(player.playWhenReady || player.isPlaying || app.playback.showPause.value)
                            assertEquals(stoppedAt, player.currentPosition)
                        }
                    }
                } finally {
                    release.countDown()
                    main { app.playback.stopService() }
                    OfflineAudioCache.removeSong(app, id)
                }
            }
        }
    }

    @Test
    fun aFastRefillMidSongRestartsWithoutTogglingPlay() = verifyMidSongGap(MidSongGap.FAST)

    @Test
    fun returningDuringAMidSongGapDoesNotReplayTheCheckpoint() = verifyMidSongGap(MidSongGap.RETURN)

    @Test
    fun repeatedFailuresOnTheSameRouteAfterPlaybackRefreshTheLink() = verifyMidSongGap(MidSongGap.CUT)

    @Test
    fun aLateStallRecoveryCannotReplayTheCheckpoint() = verifyMidSongGap(MidSongGap.LATE)

    @Test
    fun pausingWhileRefreshingACutStreamCancelsTheReplacement() = verifyMidSongGap(MidSongGap.PAUSE)

    @Test
    fun changingSongsWhileRefreshingACutStreamKeepsTheNewSelection() = verifyMidSongGap(MidSongGap.CHANGE)

    @Test
    fun transientFocusDuringLinkRefreshWaitsForTheOwnerToReleaseIt() = verifyMidSongGap(MidSongGap.FOCUS)

    @Test
    fun pauseDuringSuppressedLinkRefreshSurvivesFocusReturn() = verifyMidSongGap(MidSongGap.FOCUS_PAUSE)

    @Test
    fun originalStreamRefillsDuringSuppressedLinkRefresh() = verifyMidSongGap(MidSongGap.FOCUS_REFILL)

    @Test
    fun longInterruptionOutlastsTheRefreshedLink() = verifyMidSongGap(MidSongGap.FOCUS_LONG)

    @Test
    fun pausingAfterTheFocusWaitExpiresPreventsARefetch() = verifyMidSongGap(MidSongGap.FOCUS_LONG_PAUSE)

    @Test
    fun networkReplacementDuringSuppressedLinkRefresh() = verifyMidSongGap(MidSongGap.FOCUS_ROUTE)

    private enum class MidSongGap(val interrupts: Boolean = false) {
        FAST, RETURN, CUT, LATE, PAUSE, CHANGE, FOCUS(true), FOCUS_PAUSE(true),
        FOCUS_REFILL(true), FOCUS_LONG(true), FOCUS_ROUTE(true), FOCUS_LONG_PAUSE(true)
    }

    private fun verifyMidSongGap(gap: MidSongGap) {
        val returnToApp = gap == MidSongGap.RETURN
        val interrupted = gap.interrupts
        val pauseDuringFocus = gap == MidSongGap.FOCUS_PAUSE || gap == MidSongGap.FOCUS_LONG_PAUSE
        val cut = interrupted || gap == MidSongGap.CUT || gap == MidSongGap.PAUSE || gap == MidSongGap.CHANGE
        val starter = prepareTracks(gapless = false).first()
        val id = 963_081L + gap.ordinal
        val original = requireNotNull(SourceRouter.provider(MusicSource.NETEASE))
        val audio = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val release = CountDownLatch(1)
        val replacement = CompletableDeferred<Unit>()
        val lookups = AtomicInteger()
        val retries = AtomicInteger()
        assertTrue(OfflineAudioCache.removeSong(app, id))
        fun respond(socket: Socket) {
            val output = socket.getOutputStream()
            output.write("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nContent-Length: ${audio.size}\r\nConnection: close\r\n\r\n".toByteArray())
            val second = (audio.size - 44) / 24
            // Stay below the socket timeout but drain after the 10s foreground cleanup interval.
            var offset = 44 + 8 * second
            output.write(audio, 0, offset)
            output.flush()
            SystemClock.sleep(6_000L)
            output.write(audio, offset, 4 * second)
            offset += 4 * second
            output.flush()
            if (!release.await(9, TimeUnit.SECONDS)) return
            if (cut) {
                socket.setSoLinger(true, 0)
                return
            }
            while (offset < audio.size) {
                val count = minOf(if (gap == MidSongGap.FAST) second * 3 / 10 else audio.size, audio.size - offset)
                output.write(audio, offset, count)
                output.flush()
                offset += count
                SystemClock.sleep(100L)
            }
        }
        withFailingAudioServer(::respond, { socket ->
            val retry = retries.incrementAndGet()
            if (gap == MidSongGap.FOCUS_REFILL && retry >= 3) {
                socket.getOutputStream().apply {
                    write("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nContent-Length: ${audio.size}\r\nConnection: close\r\n\r\n".toByteArray())
                    write(audio)
                    flush()
                }
            } else sendAudioUnavailable(socket)
        }) { port ->
            withOnlineFixtureQueue(listOf(starter)) { scenario ->
                val player = onMain { requireNotNull(PlaybackService.instance).player }
                try {
                    SystemClock.sleep(800L)
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrlOutcome(song: SongItem, level: String) =
                                ResolveOutcome.ok(resolveUrl(song, level))

                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                if (song.id == starter.id) return SongUrlResult("asset:///playback-regression-silence.wav", level)
                                if (lookups.incrementAndGet() == 1) {
                                    return SongUrlResult(OfflineKeys.withKey("http://127.0.0.1:$port/gap.wav", id, level), level)
                                }
                                replacement.await()
                                return SongUrlResult("asset:///playback-regression-silence.wav", level)
                            }
                        })
                        app.playback.playSong(id, "曲中短暂断流", startPositionMs = 0L)
                    }
                    awaitPlaying(id)
                    if (returnToApp) switchToSettings(scenario)
                    await("Underrun in the middle of playback", 16_000L) {
                        player.playbackState == Player.STATE_BUFFERING && player.currentPosition >= 11_000L
                    }
                    val stoppedAt = onMain {
                        assertTrue(player.playWhenReady && app.playback.showPause.value)
                        player.currentPosition
                    }
                    if (returnToApp) {
                        ParcelFileDescriptor.AutoCloseInputStream(
                            instrumentation.uiAutomation.executeShellCommand("input keyevent BACK")
                        ).use { it.readBytes() }
                        val deadline = SystemClock.elapsedRealtime() + 2_000L
                        while (scenario.state != Lifecycle.State.RESUMED && SystemClock.elapsedRealtime() < deadline) {
                            SystemClock.sleep(50L)
                        }
                        assertEquals(Lifecycle.State.RESUMED, scenario.state)
                        SystemClock.sleep(350L)
                    }
                    if (gap == MidSongGap.LATE) {
                        // Deliver the watchdog signal without exceeding the socket read timeout.
                        main {
                            val track = requireNotNull(PlaybackService.instance?.playingTrackKey())
                            requireNotNull(PlaybackService.onPlaybackStalled).invoke(track, stoppedAt)
                        }
                        await("Replacement lookup started", 2_000L) { lookups.get() == 2 }
                    }
                    val start = SystemClock.elapsedRealtime()
                    release.countDown()
                    if (cut) {
                        await("Fresh link after repeated errors on the same network", 14_000L) { lookups.get() >= 2 }
                        assertTrue("Allow retries of the original stream", retries.get() >= 2)
                        if (interrupted) {
                            val audioManager = requireNotNull(app.getSystemService(AudioManager::class.java))
                            val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
                                .setOnAudioFocusChangeListener { }.build()
                            try {
                                assertEquals(AudioManager.AUDIOFOCUS_REQUEST_GRANTED, audioManager.requestAudioFocus(focus))
                                await("Transient focus while the replacement is delayed") {
                                    player.playbackSuppressionReason ==
                                        Player.PLAYBACK_SUPPRESSION_REASON_TRANSIENT_AUDIO_FOCUS_LOSS
                                }
                                replacement.complete(Unit)
                                SystemClock.sleep(1_200L)
                                when (gap) {
                                    MidSongGap.FOCUS_REFILL -> await("Original stream refilled", 12_000L) {
                                        player.playbackState == Player.STATE_READY && player.bufferedPosition >= 23_900L
                                    }
                                    MidSongGap.FOCUS_LONG, MidSongGap.FOCUS_LONG_PAUSE -> {
                                        SystemClock.sleep(15_500L)
                                        assertEquals("No new request while suppressed", 2, lookups.get())
                                    }
                                    MidSongGap.FOCUS_ROUTE -> {
                                        val routes = DefaultNetworkObserver(app)
                                        val old = routes.snapshot()
                                        setFixtureWifi(false)
                                        setFixtureWifi(true)
                                        await("New virtual network") { !old.isSameDefaultRoute(routes.snapshot()) }
                                    }
                                    else -> Unit
                                }
                                if (pauseDuringFocus) {
                                    withController { controller ->
                                        main { controller.pause() }
                                        await("Explicit pause while suppressed") { !player.playWhenReady }
                                    }
                                }
                                main {
                                    assertFalse("Refreshing a link must not take focus back", player.isPlaying)
                                    assertEquals(stoppedAt, player.currentPosition)
                                }
                            } finally {
                                audioManager.abandonAudioFocusRequest(focus)
                            }
                            if (pauseDuringFocus) {
                                SystemClock.sleep(3_000L)
                                assertEquals("Pause cancels the refresh", 2, lookups.get())
                                main {
                                    assertFalse(player.playWhenReady || player.isPlaying || app.playback.showPause.value)
                                    assertEquals(stoppedAt, player.currentPosition)
                                }
                            } else {
                                val returnedAt = SystemClock.elapsedRealtime()
                                awaitPlaying(id, timeoutMs = if (gap == MidSongGap.FOCUS_LONG) 6_000L else 18_000L)
                                val delayMs = SystemClock.elapsedRealtime() - returnedAt
                                await("Continue at the interrupted position", 3_000L) {
                                    player.currentPosition > stoppedAt + 700L
                                }
                                val originalStream = onMain { player.currentMediaItem?.localConfiguration?.uri?.scheme == "http" }
                                android.util.Log.i("ArrisRefill", "gap=$gap lookups=$lookups retries=$retries returnMs=$delayMs original=$originalStream")
                                assertEquals(gap == MidSongGap.FOCUS_REFILL, originalStream)
                                val fresh = gap == MidSongGap.FOCUS_LONG || gap == MidSongGap.FOCUS_ROUTE
                                assertEquals("No redundant or stale resolution", if (fresh) 3 else 2, lookups.get())
                            }
                            return@withOnlineFixtureQueue
                        }
                        if (gap == MidSongGap.CHANGE) {
                            main { app.playback.playSong(starter.id, starter.name, startPositionMs = 0L) }
                            awaitPlaying(starter.id)
                            replacement.complete(Unit)
                            await("New selection makes progress") { player.currentPosition > 1_000L }
                            main {
                                assertEquals(starter.id, PlaybackService.instance?.playingTrackKey()?.id)
                                assertTrue(player.isPlaying && player.currentPosition < 5_000L)
                            }
                            return@withOnlineFixtureQueue
                        }
                        if (gap == MidSongGap.PAUSE) {
                            main { app.playback.togglePlayPause() }
                            await("Pause during recovery") { !player.playWhenReady && !app.playback.showPause.value }
                            replacement.complete(Unit)
                            SystemClock.sleep(1_500L)
                            main {
                                assertFalse(player.playWhenReady || player.isPlaying || app.playback.showPause.value)
                                assertEquals(stoppedAt, player.currentPosition)
                            }
                            return@withOnlineFixtureQueue
                        }
                        replacement.complete(Unit)
                    }
                    awaitPlaying(id)
                    val waited = SystemClock.elapsedRealtime() - start
                    val buffered = onMain { player.totalBufferedDuration }
                    assertTrue("Resume near the checkpoint", onMain { player.currentPosition } in stoppedAt - 300..stoppedAt + 1_500)
                    await("Progress after refill", 3_000L) { player.currentPosition > stoppedAt + 1_200 }
                    val before = onMain { player.currentPosition }
                    replacement.complete(Unit)
                    SystemClock.sleep(700L)
                    val after = onMain { player.currentPosition }
                    android.util.Log.i("ArrisRefill", "gap=$gap lookups=$lookups retries=$retries waitMs=$waited bufferedMs=$buffered before=$before after=$after")
                    if (cut) {
                        assertEquals("Only one fresh link", 2, lookups.get())
                    } else {
                        assertEquals("No parallel request during refill", 0, retries.get())
                        assertEquals("No extra lookup", if (gap == MidSongGap.LATE) 2 else 1, lookups.get())
                        assertTrue("Fast refill took ${waited}ms", waited < 3_500L)
                        // Let the original socket finish the 24s fixture before tearing down the player.
                        await("Refill finishes without another underrun", 3_000L) {
                            player.isPlaying && player.bufferedPosition >= 23_900L
                        }
                    }
                    assertTrue("No rollback to the stall position", after > before)
                    main {
                        assertTrue(player.isPlaying && app.playback.showPause.value)
                        assertFalse(app.playback.isBuffering.value)
                        assertTrue("Screen progress follows audio", app.playback.currentPosition.value > stoppedAt)
                    }
                } finally {
                    release.countDown()
                    replacement.complete(Unit)
                    main {
                        SourceRouter.register(original)
                        app.playback.stopService()
                    }
                    OfflineAudioCache.removeSong(app, id)
                }
            }
        }
    }

    @Test
    fun backgroundBufferingLetsTheOriginalLoadRetryWithoutReplacingTheSong() {
        val starter = prepareTracks(gapless = false).first()
        val id = 963_045L
        val attempts = AtomicInteger()
        val lookups = AtomicInteger()
        val audio = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val original = requireNotNull(SourceRouter.provider(MusicSource.NETEASE))
        assertTrue(OfflineAudioCache.removeSong(app, id))
        fun respond(socket: Socket) {
            if (attempts.incrementAndGet() <= 5) return sendAudioUnavailable(socket)
            socket.getOutputStream().apply {
                write("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nContent-Length: ${audio.size}\r\nConnection: close\r\n\r\n".toByteArray())
                write(audio)
                flush()
            }
        }
        withFailingAudioServer(::respond, ::respond) { port ->
            withOnlineFixtureQueue(listOf(starter)) { scenario ->
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val url = OfflineKeys.withKey("http://127.0.0.1:$port/retry.wav", id, "higher")
                try {
                    switchToSettings(scenario)
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                                lookups.incrementAndGet()
                                return SongUrlResult("asset:///playback-regression-silence.wav", level)
                            }
                        })
                        assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
                            .putExtra("url", url).putExtra("songId", id).putExtra("title", "后台缓冲夹具")))
                    }
                    awaitPlaying(id, timeoutMs = 45_000L)
                    assertEquals("The service must not race Media3's retry", 0, lookups.get())
                    assertEquals(6, attempts.get())
                    assertEquals(url, onMain { service.player.currentMediaItem?.localConfiguration?.uri.toString() })
                } finally {
                    main {
                        SourceRouter.register(original)
                        app.playback.stopService()
                    }
                }
            }
        }
    }

    private fun sendAudioFailure(socket: Socket, status: String) {
        val response = "HTTP/1.1 $status\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
        socket.getOutputStream().apply {
            write(response.toByteArray())
            flush()
        }
    }

    @Test
    fun aLostRouteBeforeTheFirstAudioByteWaitsForTheNetwork() =
        verifyFirstAudioByteAfterRouteLoss(reportsHttpError = true)

    @Test
    fun offlineHttpBufferingWaitsForTheNetworkBeforeMedia3ReportsAnError() =
        verifyFirstAudioByteAfterRouteLoss(reportsHttpError = false)

    private fun verifyFirstAudioByteAfterRouteLoss(reportsHttpError: Boolean) {
        val successor = prepareTracks(gapless = false).first()
        val selected = successor.copy(id = 962_232L, name = "首段音频断网夹具")
        val track = TrackKey.ofSong(selected)
        val routes = DefaultNetworkObserver(app)
        val requested = CountDownLatch(1)
        val respond = CountDownLatch(1)
        val failures = LinkedBlockingQueue<PlaybackFailure>()
        val recoveryRoutes = LinkedBlockingQueue<Boolean>()
        val full = OfflineContent(OfflineContent.FULL)
        assertTrue(OfflineAudioCache.removeSong(app, selected.id))
        withFailingAudioServer(firstResponse = { socket ->
            requested.countDown()
            check(respond.await(35, TimeUnit.SECONDS))
            sendAudioUnavailable(socket)
        }) { port ->
            val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
            launchQueue(listOf(successor)).use {
                awaitPlaying(successor.id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val originalError = onMain { requireNotNull(PlaybackService.onPlaybackError) }
                val initialKey = LinkedBlockingQueue<String>()
                try {
                    enableFixtureCellularDefault(routes)
                    main {
                        SourceRouter.register(object : MusicSourceProvider by original {
                            private val calls = AtomicInteger()

                            override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                                if (song.id != selected.id) {
                                    return SongUrlResult("asset:///playback-regression-silence.wav?first-byte-successor", level)
                                }
                                if (calls.getAndIncrement() == 0) {
                                    val url = OfflineKeys.withKey("http://127.0.0.1:$port/first-byte.wav", song.id, level)
                                    initialKey.add(requireNotNull(OfflineKeys.keyOf(url)))
                                    return SongUrlResult(url, level, cachedContent = full)
                                }
                                val online = routes.snapshot().online
                                recoveryRoutes.add(online)
                                if (!online) return null
                                return SongUrlResult("asset:///playback-regression-silence.wav?first-byte-recovered", level)
                            }
                        })
                        PlaybackService.onPlaybackError = { id, failure, url ->
                            originalError(id, failure, url)
                            if (id == selected.id) failures.add(failure)
                        }
                    }
                    withController { controller ->
                        main {
                            controller.setMediaItems(listOf(selected, successor).map {
                                MediaItem.Builder().setMediaId("song:${it.id}").build()
                            })
                            controller.prepare()
                            controller.play()
                        }
                        assertTrue(requested.await(8, TimeUnit.SECONDS))
                        await("The selected item waits for its first audio bytes") {
                            service.playingTrackKey() == track && service.isActivelyBuffering()
                        }
                        setFixtureRadio("data", enabled = false)
                        await("The emulator has no default route") { !routes.snapshot().online }
                        if (reportsHttpError) {
                            respond.countDown()
                            assertEquals(503, failures.poll(12, TimeUnit.SECONDS)?.httpResponseCode)
                            val key = requireNotNull(initialKey.poll())
                            assertTrue(OfflineAudioCache.get(app).getCachedSpans(key).isEmpty())
                            main {
                                assertTrue("A source failure without cached bytes must wait for the network",
                                    service.waitingForUncachedAudio)
                                assertEquals(selected.id, PlaybackStateManager.serviceResumeState(app)?.songId)
                            }
                        }
                        assertEquals("Offline playback must not reissue the remote lookup", null,
                            recoveryRoutes.poll(19, TimeUnit.SECONDS))
                        if (!reportsHttpError) {
                            main { assertTrue(service.isActivelyBuffering()) }
                            assertTrue("The player is still waiting for audio bytes", failures.isEmpty())
                        }
                        setFixtureWifi(true)
                        assertEquals(true, recoveryRoutes.poll(8, TimeUnit.SECONDS))
                        awaitPlaying(selected.id)
                        await("The original controller successor remains in the restored queue") {
                            service.player.mediaItemCount == 2
                        }
                    }
                } finally {
                    respond.countDown()
                    setFixtureRadio("data", enabled = false)
                    setFixtureWifi(false)
                    main {
                        PlaybackService.onPlaybackError = originalError
                        SourceRouter.register(original)
                        app.playback.stopService()
                    }
                    OfflineAudioCache.removeSong(app, selected.id)
                }
            }
        }
    }

    @Test
    fun temporaryHttpFailureKeepsExistingPlaybackCacheBytesUsable() {
        val track = prepareTracks(gapless = false).first().copy(id = 962_057L, name = "临时 HTTP 故障夹具")
        val failures = LinkedBlockingQueue<PlaybackFailure>()
        withFailingAudioServer { port ->
            val url = "http://127.0.0.1:$port/range.wav"
            cacheSilence(track.id, cachedBytes = 32_044, sourceUrl = url)
            PlaybackStateManager.saveSongPosition(app, track.id, 8_000L, 24_000L)
            val original = onMain {
                app.playback
                requireNotNull(PlaybackService.onPlaybackError)
            }
            main {
                PlaybackService.onPlaybackError = { songId, failure, failedUrl ->
                    original(songId, failure, failedUrl)
                    if (songId == track.id) failures.add(failure)
                }
            }
            try {
                launchQueue(listOf(track)).use {
                    val failure = requireNotNull(failures.poll(12, TimeUnit.SECONDS))
                    assertEquals("ERROR_CODE_IO_BAD_HTTP_STATUS", failure.errorCodeName)
                    assertEquals(503, failure.httpResponseCode)
                    assertTrue(failure.causeMessage.orEmpty().contains("503"))
                    assertEquals(
                        OfflineKeys.withKey(url, track.id, "higher"),
                        OfflineUrlStore.recallPlaybackResult(app, track.id, "higher")?.url,
                    )
                }
            } finally {
                main {
                    PlaybackService.onPlaybackError = original
                    app.playback.stopService()
                }
            }
        }
    }

    private enum class RestartCacheArrival {
        BEFORE_RESTART, WHILE_WAITING, WHILE_PAUSED, WHILE_PAUSED_PHONE_PLAY,
        AFTER_PAUSED_SERVICE_STOPS, AFTER_PAUSED_SERVICE_STOPS_PHONE_PLAY,
    }

    private fun verifyRestartWithCachedPrefix(
        controllerSelection: Boolean, cachedTail: Boolean = false, hiddenPreview: Boolean = false,
        cacheArrival: RestartCacheArrival = RestartCacheArrival.BEFORE_RESTART,
    ) {
        val firstId = when {
            cacheArrival == RestartCacheArrival.WHILE_WAITING -> 962_104L
            cacheArrival == RestartCacheArrival.WHILE_PAUSED -> 962_106L
            cacheArrival == RestartCacheArrival.WHILE_PAUSED_PHONE_PLAY -> 962_108L
            cacheArrival == RestartCacheArrival.AFTER_PAUSED_SERVICE_STOPS -> 962_120L
            cacheArrival == RestartCacheArrival.AFTER_PAUSED_SERVICE_STOPS_PHONE_PLAY -> 962_122L
            hiddenPreview -> 962_096L
            cachedTail -> 962_084L
            else -> 962_050L
        }
        val id = if (controllerSelection) firstId + 1L else firstId
        val position = if (cachedTail) 17_000L else 8_000L
        val level = if (cachedTail) "higher" else "standard"
        val warmup = prepareTracks(gapless = false).first()
        val track = warmup.copy(id = id)
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val oldLevel = settings.getInt(QualityLadder.KEY_MOBILE, 1)
        val oldTrial = TrialPlaybackSetting.read(settings)
        val awaitingCache = cacheArrival != RestartCacheArrival.BEFORE_RESTART
        settings.edit().putInt(QualityLadder.KEY_MOBILE, 1).apply()
        if (hiddenPreview) settings.edit().putBoolean(TrialPlaybackSetting.KEY, false).apply()
        cacheSilence(id)
        val initial = if (controllerSelection) warmup else track
        val initialQueue = if (awaitingCache && !controllerSelection) listOf(initial, warmup) else listOf(initial)
        val scenario = launchQueue(initialQueue)
        try {
            awaitPlaying(initial.id)
            val original = onMain { requireNotNull(PlaybackService.instance) }
            if (controllerSelection) selectFixtureControllerQueue(original, listOf(track, warmup), position)
            else {
                main {
                    original.onStartCommand(
                        PlaybackCommands.intent(app).putExtra("action", "seek").putExtra("position", position), 0, 0,
                    )
                }
            }
            removeTask(scenario)
            main { original.stopSelf() }
            await("The original service was released") { PlaybackService.instance == null }
            if (awaitingCache) assertTrue(OfflineAudioCache.removeSong(app, id))
            else cacheOfflineSeekFixture(id, cachedTail, hiddenPreview)

            var restored = startServiceForSystemCallback(Service.START_STICKY)
            if (awaitingCache) {
                await("The service waits offline with the ordinary saved checkpoint") {
                    val checkpoint = PlaybackStateManager.serviceResumeState(app)
                    !restored.hasPlayableItem() && checkpoint?.songId == id && checkpoint.resumeNetworkDeadlineMs == null
                }
                if (cacheArrival == RestartCacheArrival.WHILE_WAITING) {
                    cacheWholeFixtureThroughDataSource(id, initiallyUsable = true)
                } else {
                    withController { controller -> main { controller.pause() } }
                    await("Pause revokes the ordinary restart") {
                        !restored.player.playWhenReady && PlaybackStateManager.serviceResumeState(app) == null
                    }
                    val stopPausedService = cacheArrival == RestartCacheArrival.AFTER_PAUSED_SERVICE_STOPS ||
                        cacheArrival == RestartCacheArrival.AFTER_PAUSED_SERVICE_STOPS_PHONE_PLAY
                    if (stopPausedService) {
                        main { restored.stopSelf() }
                        await("The paused waiting service was released") { PlaybackService.instance == null }
                        assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                        assertEquals(id, PlaybackStateManager.serviceResumeState(app, manual = true)?.songId)
                    }
                    cacheWholeFixtureThroughDataSource(id, initiallyUsable = true)
                    SystemClock.sleep(3_000L)
                    val phonePlay = cacheArrival == RestartCacheArrival.WHILE_PAUSED_PHONE_PLAY ||
                        cacheArrival == RestartCacheArrival.AFTER_PAUSED_SERVICE_STOPS_PHONE_PLAY
                    main {
                        if (stopPausedService) assertEquals(null, PlaybackService.instance)
                        else assertFalse("A completed file must not start a paused queue", restored.hasPlayableItem())
                        if (phonePlay) {
                            assertFalse(app.playback.isPlaying.value)
                            app.playback.togglePlayPause()
                        }
                    }
                    if (!phonePlay) withController { controller ->
                        main { controller.play() }
                        awaitPlaying(id)
                    }
                    if (stopPausedService) {
                        awaitPlaying(id)
                        restored = onMain { requireNotNull(PlaybackService.instance) }
                        main { assertTrue(restored.player.currentPosition in position..(position + 2_999L)) }
                    }
                }
            }
            await("The offline service resumes at the saved position") {
                val uri = restored.player.currentMediaItem?.localConfiguration?.uri?.toString().orEmpty()
                restored.player.isPlaying && restored.playingTrackKey()?.id == id &&
                    OfflineKeys.keyOf(uri) == OfflineKeys.key(id, level) &&
                    restored.player.currentPosition in position..(position + 3_999L)
            }
            if (awaitingCache) {
                await("The original controller queue is ready") { !controllerSelection || restored.player.mediaItemCount == 2 }
                main {
                    assertFalse(NetworkAvailability.isOnline(app))
                    assertEquals(controllerSelection, restored.controllerOwnsQueue)
                    if (controllerSelection) restored.player.seekToNextMediaItem()
                    else app.playback.queue.skip(forward = true)
                }
                awaitPlaying(warmup.id)
            }
        } finally {
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use { reopened ->
                reopened.onActivity {
                    settings.edit().putInt(QualityLadder.KEY_MOBILE, oldLevel)
                        .putBoolean(TrialPlaybackSetting.KEY, oldTrial).apply()
                    app.playback.stopService()
                }
            }
            if (awaitingCache) OfflineAudioCache.removeSong(app, id)
        }
    }

    private fun cacheOfflineSeekFixture(id: Long, cachedTail: Boolean, hiddenPreview: Boolean) {
        assertTrue(OfflineAudioCache.removeSong(app, id))
        if (cachedTail) cacheSilenceWithGap(id, prefixBytes = 128_044)
        else {
            cacheSilence(id, cachedBytes = 32_044)
            cacheSilence(id, level = "standard")
        }
        if (hiddenPreview) cacheSilence(id, OfflineContent(OfflineContent.TRIAL, 60, 75))
    }

    private fun selectFixtureControllerQueue(service: PlaybackService, tracks: List<SongItem>, startPositionMs: Long) {
        val future = onMain {
            MediaController.Builder(app, SessionToken(app, ComponentName(app, PlaybackService::class.java))).buildAsync()
        }
        try {
            val controller = future.get(8, TimeUnit.SECONDS)
            main {
                val items = tracks.map { MediaItem.Builder().setMediaId("song:${it.id}").build() }
                controller.setMediaItems(items, 0, startPositionMs)
                controller.prepare()
                controller.play()
            }
            val selected = TrackKey.ofSong(tracks.first())
            await("The controller has saved the selected track and its queue") {
                service.player.isPlaying && service.playingTrackKey() == selected &&
                    service.player.currentPosition in startPositionMs..(startPositionMs + 2_999L) &&
                    PlaybackStateManager.controllerQueueForResume(app, selected) != null
            }
        } finally {
            main { MediaController.releaseFuture(future) }
        }
    }

    @Test
    fun systemRestartStartsANewlyAdvancedControllerTrackBeforeItsOldOffset() =
        verifyControllerStartCheckpoint(automatic = true)

    @Test
    fun systemRestartUsesTheControllersExplicitStartPositionBeforeTheFirstProgressTick() =
        verifyControllerStartCheckpoint(automatic = false)

    private fun verifyControllerStartCheckpoint(automatic: Boolean) {
        val active = prepareTracks(gapless = false).first()
        val first = if (automatic) 961_200L else 961_202L
        val selected = first + 1
        val ids = listOf(first, selected)
        ids.forEach(::cacheSilence)
        val items = ids.map { MediaItem.Builder().setMediaId("song:$it").build() }
        val startPosition = if (automatic) 0L else 6_000L
        val scenario = launchQueue(listOf(active))
        try {
            awaitPlaying(active.id)
            PlaybackStateManager.saveSongPosition(app, selected, 13_000L)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            withController { controller ->
                main {
                    controller.setMediaItems(items, if (automatic) 0 else 1, startPosition)
                    controller.prepare()
                }
                awaitPlaying(if (automatic) first else selected)
                await("The offline controller has installed both tracks") { service.player.mediaItemCount == items.size }
            }
            removeTask(scenario)
            if (automatic) {
                finishCurrentTrack()
                awaitPlaying(selected)
            }
            main {
                assertTrue(service.player.currentPosition in startPosition..startPosition + 2_999L)
                service.stopSelf()
            }
            await("The service with the newly prepared track was released") { PlaybackService.instance == null }
            val restarted = startServiceForSystemCallback(Service.START_STICKY)
            awaitPlaying(selected)
            main {
                assertTrue("Restart must use the active track's start position, observed ${restarted.player.currentPosition}",
                    restarted.player.currentPosition in startPosition..startPosition + 2_999L)
            }
        } finally {
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use { restart ->
                restart.onActivity { app.playback.stopService() }
            }
        }
    }

    @Test
    fun systemRestartKeepsTheReadyControllerItemsWhenAnotherLookupTimesOut() =
        verifyControllerRestart(ControllerRestart.SLOW_HISTORY)

    @Test
    fun systemRestartRestoresEarlierControllerItemsAfterPlaybackHasResumed() =
        verifyControllerRestart(ControllerRestart.DEFERRED_HISTORY)

    @Test
    fun aNewAppSelectionCancelsLateControllerHistory() =
        verifyControllerRestart(ControllerRestart.REPLACED_HISTORY)

    @Test
    fun systemRestartAdvancesWhenThePendingSuccessorArrivesAfterTheCurrentTrackEnds() =
        verifyControllerRestart(ControllerRestart.LATE_SUCCESSOR)

    @Test
    fun aLateQualityFailureBeforeSystemRestartKeepsTheControllerResumeCheckpoint() =
        verifyControllerRestart(ControllerRestart.STALE_QUALITY_FAILURE)

    @Test
    fun mediaControllerPausePreventsStartingTheLateSuccessor() =
        verifyControllerRestart(ControllerRestart.PAUSED_SUCCESSOR)

    @Test
    fun systemRestartContinuesToTheNextControllerTrackAfterThePreviousOneEnded() =
        verifyControllerRestart(ControllerRestart.ENDED_RESTART)

    @Test
    fun systemRestartStartsTheReadyNextControllerTrackBeforeALaterLinkArrives() =
        verifyControllerRestart(ControllerRestart.ENDED_RESTART_READY_HEAD)

    @Test
    fun systemRestartCanAdvancePastAHangingNextControllerLinkAfterThePreviousTrackEnded() =
        verifyControllerRestart(ControllerRestart.ENDED_RESTART_BLOCKED_HEAD)

    @Test
    fun aHangingSuccessorDoesNotHideAnAlreadyPlayableTrackBehindIt() =
        verifyControllerRestart(ControllerRestart.BLOCKED_SUCCESSOR)

    @Test
    fun aHangingSuccessorCanStillPlayItsCachedFileBeforeTheTrackBehindIt() =
        verifyControllerRestart(ControllerRestart.CACHED_SUCCESSOR)

    @Test
    fun retryingTheCurrentControllerFileKeepsItsPendingQueueItems() =
        verifyControllerRestart(ControllerRestart.REPLACED_FILE)

    @Test
    fun systemRestartSkipsAConfirmedDisabledPreviewWithinTheControllerPlaylist() =
        verifyControllerRestart(ControllerRestart.SKIP_PREVIEW)

    @Test
    fun systemRestartSkipsADisabledPreviewAndAHangingSuccessor() =
        verifyControllerRestart(ControllerRestart.SKIP_PREVIEW_BLOCKED)

    @Test
    fun systemRestartDoesNotSkipUnconfirmedUnavailabilityInTheControllerPlaylist() =
        verifyControllerRestart(ControllerRestart.MISSING_CURRENT)

    @Test
    fun consecutiveSystemRestartsStillReopenTheControllerPlaylistAfterAnOfflineWait() =
        verifyControllerRestart(ControllerRestart.RECREATED_OFFLINE)

    @Test
    fun mediaControllerPauseCancelsAnOfflinePlaylistRestart() =
        verifyControllerRestart(ControllerRestart.PAUSED_OFFLINE)

    @Test
    fun aNewAppPlayIntentCancelsAnOnlineControllerRestartLookup() {
        val previous = prepareTracks(gapless = false).first()
        val selected = 961_194L
        val media = listOf(selected, selected + 1).map { MediaItem.Builder().setMediaId("song:$it").build() }
        val started = CompletableDeferred<Unit>()
        val cancelled = CompletableDeferred<Unit>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val scenario = launchQueue(listOf(previous))
        var restoring = false
        assertTrue(OfflineAudioCache.removeSong(app, selected))
        try {
            awaitPlaying(previous.id)
            setFixtureWifi(true)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            withController { controller ->
                main {
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult {
                            if (restoring && song.id == selected) {
                                started.complete(Unit)
                                try {
                                    awaitCancellation()
                                } finally {
                                    cancelled.complete(Unit)
                                }
                            }
                            return SongUrlResult("asset:///playback-regression-silence.wav", level)
                        }
                    })
                    controller.setMediaItems(media)
                    controller.prepare()
                }
                awaitPlaying(selected)
                await("The controller has installed its full starting queue") { service.player.mediaItemCount == media.size }
            }
            removeTask(scenario)
            main {
                restoring = true
                service.stopSelf()
            }
            await("The original service was released") { PlaybackService.instance == null }
            setFixtureWifi(false)
            val fresh = startServiceForSystemCallback(Service.START_STICKY)
            setFixtureWifi(true)
            await("The recreated service is waiting for the original track's link") { started.isCompleted }
            main { app.playback.beginUserPlayIntent() }
            await("A new selection cancels the old lookup before its deadline", timeoutMs = 4_000L) { cancelled.isCompleted }
            await("The old lookup no longer qualifies for a sticky restart") {
                !fresh.hasPlayableItem() &&
                    fresh.onStartCommand(PlaybackCommands.intent(app), 0, 0) == Service.START_NOT_STICKY
            }
        } finally {
            setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity {
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aNewControllerSelectionRejectsAnOlderAppResultWhileItsOwnUrlIsPending() =
        verifyControllerSelectionTakesOverFromTheApp(playWhilePending = false)

    @Test
    fun playDuringAnEmptyControllerSelectionStartsThatItemOnceResolved() =
        verifyControllerSelectionTakesOverFromTheApp(playWhilePending = true)

    private fun verifyControllerSelectionTakesOverFromTheApp(playWhilePending: Boolean) {
        val warmup = prepareTracks(gapless = false).first()
        val old = warmup.copy(id = 962_197L, name = "手机旧选曲")
        val selected = warmup.copy(id = 962_198L, name = "车机新选曲")
        val controllerLookup = CompletableDeferred<Unit>()
        val releaseControllerLookup = CompletableDeferred<Unit>()
        val source = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        withOnlineFixtureQueue(listOf(warmup)) {
            try {
                val service = onMain { requireNotNull(PlaybackService.instance) }
                val earlierAppRevision = onMain {
                    SourceRouter.register(object : MusicSourceProvider by source {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            if (song.id == selected.id) {
                                controllerLookup.complete(Unit)
                                releaseControllerLookup.await()
                            }
                            return SongUrlResult("asset:///playback-regression-silence.wav", level)
                        }

                    })
                    val revision = app.playback.beginUserPlayIntent()
                    if (playWhilePending) service.waitForPlaybackSelection(revision)
                    revision
                }
                withController { controller ->
                    main {
                        controller.setMediaItem(MediaItem.Builder().setMediaId("song:" + selected.id).build())
                    }
                    await("The newer controller request is waiting for a URL") { controllerLookup.isCompleted }
                    if (playWhilePending) {
                        main {
                            controller.prepare()
                            controller.play()
                        }
                        SystemClock.sleep(500L)
                    }
                    main {
                        service.submitResolvedPlayback(PlaybackCommands.intent(app)
                            .putExtra("url", "asset:///playback-regression-silence.wav")
                            .putExtra("songId", old.id).putExtra("title", old.name)
                            .putExtra("sourceKey", MusicSource.NETEASE.key)
                            .putExtra("playRevision", earlierAppRevision))
                        val expected = warmup.id.takeUnless { playWhilePending }
                        assertEquals("The pending controller selection must keep its playback intent", expected,
                            service.playingTrackKey()?.id)
                    }
                    releaseControllerLookup.complete(Unit)
                    if (!playWhilePending) {
                        await("The controller's new item is installed") {
                            PlaybackService.instance?.playingTrackKey()?.id == selected.id
                        }
                        main {
                            controller.prepare()
                            controller.play()
                        }
                    }
                    awaitPlaying(selected.id)
                }
            } finally {
                releaseControllerLookup.cancel()
                main {
                    SourceRouter.register(source)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aPendingAppSelectionKeepsThePlayingControllerQueueFromRearmingServiceRestart() {
        val tracks = prepareTracks(gapless = false)
        val (current, successor, newSelection) = tracks
        launchQueue(listOf(current)).use {
            try {
                awaitPlaying(current.id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                selectFixtureControllerQueue(service, listOf(current, successor), 20_000L)
                await("The original queue and its restart checkpoint are ready") {
                    service.player.mediaItemCount == 2 && PlaybackStateManager.serviceResumeState(app)?.songId == current.id
                }
                val revision = onMain { app.playback.beginUserPlayIntent() }
                assertEquals(null, PlaybackStateManager.serviceResumeState(app))
                awaitPlaying(successor.id)
                main {
                    assertTrue(playRequestGeneration.isCurrent(revision))
                    assertEquals("The old queue must not rearm restart while the newer selection loads",
                        null, PlaybackStateManager.serviceResumeState(app))
                }
                withController { controller ->
                    main { controller.pause() }
                    await("The controller pauses the retained queue") { !service.player.playWhenReady }
                    main { controller.play() }
                    awaitPlaying(successor.id)
                }
                await("Explicit Play adopts the retained track") {
                    PlaybackStateManager.serviceResumeState(app)?.songId == successor.id
                }
                main {
                    app.playback.queue.replaceAndPlay(listOf(newSelection), enterFm = false, startIndex = 0)
                }
                awaitPlaying(newSelection.id)
                await("The new playback owns the saved restart") {
                    PlaybackStateManager.serviceResumeState(app)?.songId == newSelection.id
                }
            } finally {
                main { app.playback.stopService() }
            }
        }
    }

    @Test
    fun systemRestartUsesTheCacheAfterTheDefaultRouteDisappearsDuringControllerLookup() {
        val warmup = prepareTracks(gapless = false).first()
        val selected = warmup.copy(id = 962_171L, name = "切网续播夹具")
        val successor = warmup.copy(id = 962_172L, name = "原下一首")
        cacheSilence(selected.id)
        cacheSilence(successor.id)
        val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val started = CompletableDeferred<Unit>()
        val cancelled = CompletableDeferred<Unit>()
        val scenario = launchQueue(listOf(warmup))
        try {
            awaitPlaying(warmup.id)
            val original = onMain { requireNotNull(PlaybackService.instance) }
            selectFixtureControllerQueue(original, listOf(selected, successor), 8_000L)
            removeTask(scenario)
            main { original.stopSelf() }
            await("The original controller service is stopped") { PlaybackService.instance == null }
            assertTrue(OfflineAudioCache.removeSong(app, selected.id))
            main {
                SourceRouter.register(object : MusicSourceProvider by originalSource {
                    override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                        if (song.id != selected.id) return SongUrlResult("asset:///playback-regression-silence.wav", level)
                        started.complete(Unit)
                        try {
                            awaitCancellation()
                        } finally {
                            cancelled.complete(Unit)
                        }
                    }
                })
            }
            setFixtureWifi(true)
            val restarted = startServiceForSystemCallback(Service.START_STICKY)
            await("The selected track awaits its remote URL") { started.isCompleted && !restarted.hasPlayableItem() }
            setFixtureWifi(false)
            await("Losing the default route cancels the online lookup promptly", timeoutMs = 4_000L) {
                cancelled.isCompleted
            }
            await("The controller preserves the checkpoint while offline") {
                PlaybackStateManager.serviceResumeState(app)?.songId == selected.id
            }
            val cachedUrl = cacheWholeFixtureThroughDataSource(selected.id, initiallyUsable = true)
            assertEquals(cachedUrl, OfflineUrlStore.recallPlaybackResult(app, selected.id, "standard", seek = CachedSeek(""))?.url)
            awaitPlaying(selected.id)
            await("The original successor is still queued") { restarted.player.mediaItemCount == 2 }
            withController { controller ->
                main {
                    assertTrue(restarted.player.currentPosition in 8_000L..11_999L)
                    val uri = requireNotNull(restarted.player.currentMediaItem?.localConfiguration?.uri)
                    assertEquals(OfflineKeys.key(selected.id, "standard"), OfflineKeys.keyOf(uri.toString()))
                    controller.seekToNextMediaItem()
                }
                awaitPlaying(successor.id)
            }
        } finally {
            setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity {
                    SourceRouter.register(originalSource)
                    app.playback.stopService()
                }
            }
            OfflineAudioCache.removeSong(app, selected.id)
            OfflineAudioCache.removeSong(app, successor.id)
        }
    }

    @Test
    fun appendingAControllerItemFollowsTheNewDefaultRoute() {
        val tracks = prepareTracks(gapless = false).take(2)
        val added = 962_218L
        val routes = DefaultNetworkObserver(app)
        val requests = LinkedBlockingQueue<PlaybackNetworkRoute>()
        val first = CompletableDeferred<Unit>()
        val firstCancelled = CompletableDeferred<Unit>()
        val source = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        launchQueue(listOf(tracks.first())).use {
            try {
                awaitPlaying(tracks.first().id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                selectFixtureControllerQueue(service, tracks, 2_000L)
                await("The original controller queue is ready") { service.player.mediaItemCount == 2 }
                enableFixtureCellularDefault(routes)
                main {
                    SourceRouter.register(object : MusicSourceProvider by source {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            if (song.id == added) {
                                requests.add(routes.snapshot())
                                if (first.complete(Unit)) {
                                    try {
                                        awaitCancellation()
                                    } finally {
                                        firstCancelled.complete(Unit)
                                    }
                                }
                            }
                            return SongUrlResult("asset:///playback-regression-silence.wav?append-handover", level)
                        }
                    })
                }
                withController { controller ->
                    val before = onMain { service.player.currentPosition }
                    main { controller.addMediaItem(MediaItem.Builder().setMediaId("song:$added").build()) }
                    assertTrue(requests.poll(5, TimeUnit.SECONDS)?.isFixtureCellular() == true)
                    switchFixtureToWifiWhileOnline(routes)
                    await("The append drops the old route's lookup", timeoutMs = 4_000L) { firstCancelled.isCompleted }
                    assertTrue(requests.poll(4, TimeUnit.SECONDS)?.usesWifi == true)
                    await("The new item is appended once") { service.player.mediaItemCount == 3 }
                    main {
                        val ids = (tracks.map { it.id } + added).map { "song:$it" }
                        assertEquals(ids, List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId })
                        assertEquals(tracks.first().id, service.playingTrackKey()?.id)
                        assertTrue(service.player.isPlaying && service.player.currentPosition >= before)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(tracks.last().id)
                    main { controller.seekToNextMediaItem() }
                    awaitPlaying(added)
                }
            } finally {
                setFixtureRadio("data", enabled = false)
                setFixtureWifi(false)
                main {
                    SourceRouter.register(source)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun aControllerSelectionFollowsTheNewDefaultRouteWhileItsUrlIsPending() {
        val warmup = prepareTracks(gapless = false).first()
        val selected = 962_215L
        val next = 962_216L
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val oldWifi = settings.getInt(QualityLadder.KEY_WIFI, 3)
        val oldMobile = settings.getInt(QualityLadder.KEY_MOBILE, 1)
        val routes = DefaultNetworkObserver(app)
        val fixtureHost = "selection-route-fixture.invalid"
        val requests = LinkedBlockingQueue<String>()
        val wifiReusedOldTransportHistory = CompletableDeferred<Boolean>()
        val first = CompletableDeferred<Unit>()
        val firstCancelled = CompletableDeferred<Unit>()
        val releaseWifi = CompletableDeferred<Unit>()
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        launchQueue(listOf(warmup)).use {
            try {
                awaitPlaying(warmup.id)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                enableFixtureCellularDefault(routes)
                main {
                    settings.edit().putInt(QualityLadder.KEY_WIFI, 3).putInt(QualityLadder.KEY_MOBILE, 0).apply()
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            if (song.id == selected) {
                                requests.add(level)
                                if (first.complete(Unit)) {
                                    try {
                                        awaitCancellation()
                                    } finally {
                                        firstCancelled.complete(Unit)
                                    }
                                }
                                wifiReusedOldTransportHistory.complete(
                                    StreamResetMemo.prefersHttp1(fixtureHost, SystemClock.elapsedRealtime()),
                                )
                                releaseWifi.await()
                            }
                            return SongUrlResult("asset:///playback-regression-silence.wav?route-queue", level,
                                cachedContent = OfflineContent(OfflineContent.FULL))
                        }
                    })
                }
                withController { controller ->
                    val items = listOf(selected, next).map { MediaItem.Builder().setMediaId("song:$it").build() }
                    main { controller.setMediaItems(items, 0, 8_000L) }
                    assertEquals("standard", requests.poll(6, TimeUnit.SECONDS))
                    StreamResetMemo.record(fixtureHost, SystemClock.elapsedRealtime())
                    switchFixtureToWifiWhileOnline(routes)
                    await("The old route's controller selection lookup is cancelled", timeoutMs = 4_000L) {
                        firstCancelled.isCompleted
                    }
                    assertEquals("lossless", requests.poll(5, TimeUnit.SECONDS))
                    assertFalse(runBlocking { withTimeout(4_000L) { wifiReusedOldTransportHistory.await() } })
                    main {
                        assertEquals(warmup.id, service.playingTrackKey()?.id)
                        assertTrue(service.player.isPlaying)
                    }
                    releaseWifi.complete(Unit)
                    await("The selected controller item is attached after Wi-Fi answers") {
                        service.playingTrackKey()?.id == selected
                    }
                    main {
                        controller.prepare()
                        controller.play()
                    }
                    awaitPlaying(selected)
                    await("The original next item becomes available") { service.player.mediaItemCount == 2 }
                    main {
                        assertTrue(service.player.currentPosition in 8_000L..11_999L)
                        controller.seekToNextMediaItem()
                    }
                    awaitPlaying(next)
                }
            } finally {
                releaseWifi.cancel()
                StreamResetMemo.clear()
                setFixtureRadio("data", enabled = false)
                setFixtureWifi(false)
                main {
                    settings.edit().putInt(QualityLadder.KEY_WIFI, oldWifi)
                        .putInt(QualityLadder.KEY_MOBILE, oldMobile).apply()
                    SourceRouter.register(original)
                    app.playback.stopService()
                }
            }
        }
    }

    @Test
    fun systemRestartRetriesTheControllerLookupOnTheNewDefaultWifiRoute() {
        val warmup = prepareTracks(gapless = false).first()
        val selected = warmup.copy(id = 962_211L, name = "蜂窝交接续播夹具")
        val successor = warmup.copy(id = 962_212L, name = "原下一首")
        cacheSilence(selected.id)
        cacheSilence(successor.id)
        val originalSource = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val oldWifi = settings.getInt(QualityLadder.KEY_WIFI, 3)
        val oldMobile = settings.getInt(QualityLadder.KEY_MOBILE, 1)
        val routes = DefaultNetworkObserver(app)
        val requests = LinkedBlockingQueue<String>()
        val firstLookup = CompletableDeferred<Unit>()
        val firstCancelled = CompletableDeferred<Unit>()
        val scenario = launchQueue(listOf(warmup))
        try {
            awaitPlaying(warmup.id)
            val original = onMain { requireNotNull(PlaybackService.instance) }
            selectFixtureControllerQueue(original, listOf(selected, successor), 8_000L)
            removeTask(scenario)
            main { original.stopSelf() }
            await("The original controller service is stopped") { PlaybackService.instance == null }
            assertTrue(OfflineAudioCache.removeSong(app, selected.id))
            enableFixtureCellularDefault(routes)
            main {
                settings.edit().putInt(QualityLadder.KEY_WIFI, 3).putInt(QualityLadder.KEY_MOBILE, 0).apply()
                SourceRouter.register(object : MusicSourceProvider by originalSource {
                    override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                        if (song.id == selected.id) {
                            requests.add(level)
                            if (firstLookup.complete(Unit)) {
                                try {
                                    awaitCancellation()
                                } finally {
                                    firstCancelled.complete(Unit)
                                }
                            }
                        }
                        return SongUrlResult("asset:///playback-regression-silence.wav", level,
                            cachedContent = OfflineContent(OfflineContent.FULL))
                    }
                })
            }
            val restarted = startServiceForSystemCallback(Service.START_STICKY)
            assertEquals("standard", requests.poll(6, TimeUnit.SECONDS))
            switchFixtureToWifiWhileOnline(routes)
            await("The handover cancels the old cellular lookup", timeoutMs = 4_000L) { firstCancelled.isCompleted }
            assertEquals("lossless", requests.poll(5, TimeUnit.SECONDS))
            awaitPlaying(selected.id)
            await("The original successor remains queued") { restarted.player.mediaItemCount == 2 }
            withController { controller ->
                main {
                    assertTrue(restarted.player.currentPosition in 8_000L..11_999L)
                    controller.seekToNextMediaItem()
                }
                awaitPlaying(successor.id)
            }
        } finally {
            setFixtureRadio("data", enabled = false)
            setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity {
                    SourceRouter.register(originalSource)
                    settings.edit().putInt(QualityLadder.KEY_WIFI, oldWifi).putInt(QualityLadder.KEY_MOBILE, oldMobile).apply()
                    app.playback.stopService()
                }
            }
            OfflineAudioCache.removeSong(app, selected.id)
            OfflineAudioCache.removeSong(app, successor.id)
        }
    }

    private fun PlaybackNetworkRoute.isFixtureCellular(): Boolean =
        online && capabilities and (1 shl NetworkCapabilities.TRANSPORT_CELLULAR) != 0

    private fun enableFixtureCellularDefault(routes: DefaultNetworkObserver) {
        setFixtureRadio("data", enabled = true)
        val cellular = runBlocking {
            withTimeoutOrNull(12_000L) { routes.changes().first { it.isFixtureCellular() } }
        }
        org.junit.Assume.assumeTrue("The test device supplies a default cellular route", cellular != null)
    }

    private fun switchFixtureToWifiWhileOnline(routes: DefaultNetworkObserver, beforeSwitch: () -> Unit = {}) {
        val observed = LinkedBlockingQueue<PlaybackNetworkRoute>()
        val cellularReady = CompletableDeferred<PlaybackNetworkRoute>()
        val observation = CoroutineScope(Dispatchers.Default).launch {
            routes.changes().collect {
                observed.add(it)
                if (it.isFixtureCellular()) cellularReady.complete(it)
            }
        }
        try {
            val cellular = requireNotNull(runBlocking { withTimeoutOrNull(4_000L) { cellularReady.await() } }) {
                "The default cellular route must be established before the Wi-Fi handover: $observed"
            }
            beforeSwitch()
            setFixtureRadio("wifi", enabled = true)
            await("Android reports the replacement Wi-Fi default", timeoutMs = 9_000L) {
                observed.any { it.online && it.usesWifi && it.id != cellular.id }
            }
            val handover = observed.dropWhile { it != cellular }
            assertTrue("The handover reports continuous connectivity: $handover", handover.all { it.online })
        } finally {
            observation.cancel()
        }
    }

    @Test
    fun systemRestartReissuesTheControllerLookupAfterTheSelectedSourceChangesAccount() =
        verifyControllerRestart(ControllerRestart.CHANGED_ACCOUNT)

    @Test
    fun systemRestartDoesNotReuseAPreviewOffsetInTheFullControllerTrack() =
        verifyControllerRestart(ControllerRestart.FULL_FROM_PREVIEW)

    @Test
    fun systemRestartKeepsTheOffsetInTheSameControllerPreview() =
        verifyControllerRestart(ControllerRestart.SAME_PREVIEW)

    private enum class ControllerRestart(val firstId: Long) {
        FRESH(961_050L), CACHED(961_054L), SLOW_HISTORY(961_058L), SKIP_PREVIEW(961_062L), MISSING_CURRENT(961_066L),
        RECREATED_OFFLINE(961_074L), PAUSED_OFFLINE(961_078L), CHANGED_ACCOUNT(961_086L),
        FULL_FROM_PREVIEW(961_100L), SAME_PREVIEW(961_104L), DEFERRED_HISTORY(961_114L), REPLACED_HISTORY(961_118L),
        LATE_SUCCESSOR(961_122L), PAUSED_SUCCESSOR(961_126L), BLOCKED_SUCCESSOR(961_141L), REPLACED_FILE(961_145L),
        ENDED_RESTART(961_165L), CACHED_SUCCESSOR(961_169L), SKIP_PREVIEW_BLOCKED(961_181L),
        ENDED_RESTART_READY_HEAD(961_186L), ENDED_RESTART_BLOCKED_HEAD(961_190L), STALE_QUALITY_FAILURE(962_298L),
    }

    private fun verifyControllerRestart(mode: ControllerRestart) {
        val active = prepareTracks(gapless = false).first()
        val fromCache = mode == ControllerRestart.CACHED
        val cachedSuccessor = mode == ControllerRestart.CACHED_SUCCESSOR
        val skipAcrossBlocked = mode == ControllerRestart.SKIP_PREVIEW_BLOCKED
        val blockedSuccessor = cachedSuccessor || mode == ControllerRestart.BLOCKED_SUCCESSOR
        val startsInPreview = mode == ControllerRestart.FULL_FROM_PREVIEW || mode == ControllerRestart.SAME_PREVIEW
        val endsBeforeRestart = mode in setOf(ControllerRestart.ENDED_RESTART,
            ControllerRestart.ENDED_RESTART_READY_HEAD, ControllerRestart.ENDED_RESTART_BLOCKED_HEAD)
        val waitsForSuccessor = endsBeforeRestart || mode in setOf(ControllerRestart.LATE_SUCCESSOR,
            ControllerRestart.PAUSED_SUCCESSOR, ControllerRestart.REPLACED_FILE)
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        val previousPreviews = TrialPlaybackSetting.read(settings)
        val tracks = (mode.firstId..mode.firstId + 3).toList()
        val selected = tracks[1]
        val items = tracks.map { id ->
            val metadata = MediaMetadata.Builder().setTitle("恢复曲目 $id").setArtist("车机夹具").build()
            MediaItem.Builder().setMediaId("song:$id").setMediaMetadata(metadata).build()
        }
        if (fromCache) tracks.forEach(::cacheSilence) else assertTrue(OfflineAudioCache.removeSong(app, selected))
        if (cachedSuccessor) cacheSilence(tracks[2])
        val requestedAfterRestart = mutableListOf<Long>()
        val cancelledOldAccount = CompletableDeferred<Unit>()
        val releaseHistory = CompletableDeferred<Unit>()
        val cancelledHistory = CompletableDeferred<Unit>()
        val releaseSuccessor = CompletableDeferred<Unit>()
        val laterLookup = CompletableDeferred<Unit>()
        val releaseLater = CompletableDeferred<Unit>()
        var restarted = false
        var restartingAfterEnd = false
        val silent = "asset:///playback-regression-silence.wav"
        val scenario = launchQueue(listOf(active))
        val original = onMain { requireNotNull(SourceRouter.provider(MusicSource.NETEASE)) }
        try {
            awaitPlaying(active.id)
            if (!fromCache) setFixtureWifi(true)
            val service = onMain { requireNotNull(PlaybackService.instance) }
            val controllerFuture = onMain {
                val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
                MediaController.Builder(app, token).buildAsync()
            }
            try {
                val controller = controllerFuture.get(8, TimeUnit.SECONDS)
                main {
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, startsInPreview).apply()
                    SourceRouter.register(object : MusicSourceProvider by original {
                        override suspend fun resolveUrl(song: SongItem, level: String): SongUrlResult? {
                            val oldAccount = restarted && mode == ControllerRestart.CHANGED_ACCOUNT &&
                                song.id == selected && requestedAfterRestart.isEmpty()
                            if (restarted) {
                                requestedAfterRestart.add(song.id)
                                if (waitsForSuccessor && song.id == tracks[2]) releaseSuccessor.await()
                                if (mode == ControllerRestart.ENDED_RESTART_READY_HEAD && restartingAfterEnd && song.id == tracks.last()) {
                                    laterLookup.complete(Unit)
                                    releaseLater.await()
                                }
                                if ((blockedSuccessor || skipAcrossBlocked) && song.id == tracks[2]) awaitCancellation()
                                if (song.id == tracks.first()) {
                                    if (mode == ControllerRestart.SLOW_HISTORY) awaitCancellation()
                                    if (mode == ControllerRestart.DEFERRED_HISTORY || mode == ControllerRestart.REPLACED_HISTORY) {
                                        try {
                                            releaseHistory.await()
                                        } finally {
                                            if (!releaseHistory.isCompleted) cancelledHistory.complete(Unit)
                                        }
                                    }
                                }
                                if (mode == ControllerRestart.MISSING_CURRENT && song.id == selected) return null
                            }
                            if (oldAccount) {
                                try {
                                    awaitCancellation()
                                } finally {
                                    cancelledOldAccount.complete(Unit)
                                }
                            }
                            val url = if (restarted) "$silent?run=restart" else silent
                            val preview = song.id == selected && when {
                                !restarted -> startsInPreview
                                else -> mode == ControllerRestart.SKIP_PREVIEW || mode == ControllerRestart.SAME_PREVIEW ||
                                    skipAcrossBlocked
                            }
                            return SongUrlResult(url, level, playbackItem = PlaybackItem(
                                url = url, code = 200, freeTrialInfo = FreeTrialInfo(60, 75).takeIf { preview },
                            ))
                        }
                    })
                    controller.setMediaItems(items.take(3), 1, 8_000L)
                    controller.prepare()
                }
                awaitPlaying(selected)
                await("The starting controller selection has its first three entries") { service.player.mediaItemCount == 3 }
                main { controller.addMediaItem(items.last()) }
                await("The append reached the controller playlist") { service.player.mediaItemCount == tracks.size }
                main {
                    service.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "seek")
                        .putExtra("position", 8_000L), 0, 0)
                    restarted = true
                }
            } finally {
                main { MediaController.releaseFuture(controllerFuture) }
            }

            removeTask(scenario)
            main { service.stopSelf() }
            await("The original service was released") { PlaybackService.instance == null }
            if (!fromCache) setFixtureWifi(false)
            var fresh = startServiceForSystemCallback(
                Service.START_STICKY, sendLateFailure = mode == ControllerRestart.STALE_QUALITY_FAILURE,
            )
            if (!fromCache) {
                SystemClock.sleep(400L)
                main {
                    assertFalse(fresh.hasPlayableItem())
                    assertTrue(requestedAfterRestart.isEmpty())
                    fresh.onTaskRemoved(null)
                }
                if (mode == ControllerRestart.RECREATED_OFFLINE) {
                    main { fresh.stopSelf() }
                    await("The waiting service was released before a connection was restored") {
                        PlaybackService.instance == null
                    }
                    fresh = startServiceForSystemCallback(Service.START_STICKY)
                }
                if (mode == ControllerRestart.PAUSED_OFFLINE) pauseControllerRestart(fresh)
                setFixtureWifi(true)
            }
            if (mode == ControllerRestart.CHANGED_ACCOUNT) {
                await("The first lookup is waiting on the old account") { requestedAfterRestart == listOf(selected) }
                main { CookieManager.advanceGeneration(app) }
                await("Changing accounts cancels the old lookup before the batch times out", timeoutMs = 4_000L) {
                    cancelledOldAccount.isCompleted
                }
            }
            if (mode == ControllerRestart.PAUSED_OFFLINE) {
                main {
                    assertEquals(Service.START_NOT_STICKY, fresh.onStartCommand(null, 0, 0))
                    assertFalse(fresh.hasPlayableItem())
                    assertFalse(fresh.player.playWhenReady)
                    assertTrue(requestedAfterRestart.isEmpty())
                    fresh.stopSelf()
                }
                return
            }
            val expectedRequests = when (mode) {
                ControllerRestart.CACHED -> emptyList()
                ControllerRestart.CHANGED_ACCOUNT -> listOf(selected) + tracks.drop(1) + tracks.first()
                ControllerRestart.MISSING_CURRENT -> listOf(selected)
                else -> tracks.drop(1) + tracks.first()
            }
            if (mode == ControllerRestart.MISSING_CURRENT) {
                await("The unavailable selection and its siblings were resolved") { requestedAfterRestart == expectedRequests }
                main {
                    assertFalse(fresh.hasPlayableItem())
                    assertFalse(fresh.player.playWhenReady)
                    fresh.stopSelf()
                }
                return
            }
            if (skipAcrossBlocked) {
                await("The next candidate is requested during the preview fallback", timeoutMs = 6_000L) {
                    tracks.last() in requestedAfterRestart
                }
                awaitPlaying(tracks.last(), timeoutMs = 18_000L)
                main { assertTrue(fresh.player.currentPosition < 3_000L) }
                return
            }
            val skippedPreview = mode == ControllerRestart.SKIP_PREVIEW
            val resumedId = if (skippedPreview) tracks[2] else selected
            awaitPlaying(resumedId, timeoutMs = 8_000L)
            if (endsBeforeRestart) {
                val successor = releaseSuccessor.takeUnless { mode == ControllerRestart.ENDED_RESTART_BLOCKED_HEAD }
                verifyEndedControllerRestart(fresh, tracks, successor, { restartingAfterEnd = true }) {
                    if (mode == ControllerRestart.ENDED_RESTART_READY_HEAD) {
                        await("The later track remains in its own lookup") { laterLookup.isCompleted }
                        main {
                            assertEquals(tracks[2], PlaybackService.instance?.playingTrackKey()?.id)
                            assertFalse(releaseLater.isCompleted)
                        }
                        releaseLater.complete(Unit)
                    }
                }
                return
            }
            if (mode == ControllerRestart.REPLACED_FILE) {
                await("The playing controller item still has pending successors") { tracks[2] in requestedAfterRestart }
                verifyControllerFillAfterReplacement(fresh, tracks, releaseSuccessor) { requestedAfterRestart.count { it == tracks[2] } }
                return
            }
            if (blockedSuccessor) {
                await("The later item is fetched despite the hanging successor", timeoutMs = 4_000L) {
                    tracks.last() in requestedAfterRestart
                }
                finishCurrentTrack()
                if (cachedSuccessor) {
                    awaitPlaying(tracks[2], timeoutMs = 18_000L)
                    main { assertEquals(OfflineContent.FULL, fresh.currentOfflineContent()?.kind) }
                    finishCurrentTrack()
                    awaitPlaying(tracks.last())
                    return
                }
                awaitPlaying(tracks.last(), timeoutMs = 17_000L)
                main {
                    assertEquals(listOf("song:$selected", "song:${tracks.last()}"),
                        List(fresh.player.mediaItemCount) { fresh.player.getMediaItemAt(it).mediaId })
                }
                return
            }
            if (waitsForSuccessor) {
                verifyLateControllerSuccessor(fresh, tracks, releaseSuccessor, mode == ControllerRestart.PAUSED_SUCCESSOR)
                return
            }
            if (mode == ControllerRestart.REPLACED_HISTORY) {
                await("The restored queue is still fetching its earlier item") { tracks.first() in requestedAfterRestart }
                setFixtureWifi(false)
                ActivityScenario.launch(MainActivity::class.java).use { newSelection ->
                    newSelection.onActivity { app.playback.queue.replaceAndPlay(listOf(active), enterFm = false, startIndex = 0) }
                    awaitPlaying(active.id)
                    await("The app selection stopped the previous queue's request") { cancelledHistory.isCompleted }
                    main {
                        assertFalse(fresh.controllerOwnsQueue)
                        assertEquals(1, fresh.player.mediaItemCount)
                        assertEquals(null, PlaybackStateManager.controllerQueueForResume(app, TrackKey.ofSong(active)))
                    }
                }
                return
            }
            if (mode == ControllerRestart.DEFERRED_HISTORY) {
                await("The ready successors are installed before the earlier lookup finishes") {
                    fresh.player.mediaItemCount == 3 && tracks.first() in requestedAfterRestart
                }
                main {
                    assertEquals(tracks, PlaybackStateManager.controllerQueueForResume(app,
                        TrackKey.of(MusicSource.NETEASE.key, selected))?.tracks?.map { it.id })
                    fresh.player.seekTo(10_000L)
                    releaseHistory.complete(Unit)
                }
            }
            val restoredTracks = when (mode) {
                ControllerRestart.SLOW_HISTORY -> tracks.drop(1)
                ControllerRestart.SKIP_PREVIEW -> tracks - selected
                else -> tracks
            }
            await("The restored controller playlist has the ready items in queue order") {
                fresh.player.mediaItemCount == restoredTracks.size &&
                    List(fresh.player.mediaItemCount) { fresh.player.getMediaItemAt(it).mediaId } == restoredTracks.map { "song:$it" }
            }
            if (mode == ControllerRestart.SLOW_HISTORY) {
                await("The persisted playlist drops the missing earlier item after the lookup budget", timeoutMs = 17_000L) {
                    PlaybackStateManager.controllerQueueForResume(app, TrackKey.of(MusicSource.NETEASE.key, selected))
                        ?.tracks?.map { it.id } == restoredTracks
                }
            }
            main {
                assertEquals(restoredTracks.indexOf(resumedId), fresh.player.currentMediaItemIndex)
                if (skippedPreview || mode == ControllerRestart.FULL_FROM_PREVIEW) {
                    assertTrue("A different media timeline starts from the beginning", fresh.player.currentPosition < 3_000L)
                } else assertTrue(fresh.player.currentPosition >= 8_000L)
                if (mode == ControllerRestart.DEFERRED_HISTORY) assertTrue(fresh.player.currentPosition >= 10_000L)
                if (mode == ControllerRestart.FULL_FROM_PREVIEW) {
                    assertEquals(0L, PlaybackStateManager.getSongPosition(app, selected))
                }
                if (mode == ControllerRestart.CHANGED_ACCOUNT) {
                    assertEquals("$silent?run=restart", fresh.player.currentMediaItem?.localConfiguration?.uri?.toString())
                }
                assertEquals("Restart lookups should have the expected order or use the cache", expectedRequests, requestedAfterRestart)
                fresh.onStartCommand(PlaybackCommands.intent(app).putExtra("action", "pause"), 0, 0)
                fresh.stopSelf()
            }
            await("The paused service instance was released") { PlaybackService.instance == null }
            val paused = startServiceForSystemCallback(Service.START_NOT_STICKY)
            main { assertFalse(paused.hasPlayableItem()) }
        } finally {
            if (!fromCache) setFixtureWifi(false)
            scenario.close()
            ActivityScenario.launch(MainActivity::class.java).use {
                it.onActivity {
                    SourceRouter.register(original)
                    settings.edit().putBoolean(TrialPlaybackSetting.KEY, previousPreviews).apply()
                    app.playback.stopService()
                }
            }
        }
    }

    private fun verifyEndedControllerRestart(
        service: PlaybackService, tracks: List<Long>, releaseSuccessor: CompletableDeferred<Unit>?,
        beforeRestart: () -> Unit, onSuccessorPlaying: () -> Unit,
    ) {
        finishCurrentTrack()
        await("The active controller track ends before the next one arrives") {
            service.player.playbackState == Player.STATE_ENDED && service.playingTrackKey()?.id == tracks[1]
        }
        await("Waiting at the end preserves the queue's restart qualification", timeoutMs = 4_000L) {
            PlaybackStateManager.serviceResumeState(app)?.songId == tracks[1] &&
                PlaybackStateManager.controllerQueueForResume(app, TrackKey.of(MusicSource.NETEASE.key, tracks[1]))
                    ?.advanceAfterCurrent == true
        }
        main { service.stopSelf() }
        await("The service waiting for the pending track was released") { PlaybackService.instance == null }
        main { beforeRestart() }
        val fresh = startServiceForSystemCallback(Service.START_STICKY)
        if (releaseSuccessor == null) {
            awaitPlaying(tracks.last(), timeoutMs = 20_000L)
            main {
                assertFalse(List(fresh.player.mediaItemCount) { fresh.player.getMediaItemAt(it).mediaId }
                    .contains("song:${tracks[2]}"))
                assertTrue(fresh.player.currentPosition < 3_000L)
            }
            return
        }
        releaseSuccessor.complete(Unit)
        awaitPlaying(tracks[2], timeoutMs = 5_000L)
        onSuccessorPlaying()
        await("The recreated service restores the full queue around the next track") {
            List(fresh.player.mediaItemCount) { fresh.player.getMediaItemAt(it).mediaId } == tracks.map { "song:$it" }
        }
        main {
            assertEquals(2, fresh.player.currentMediaItemIndex)
            assertTrue("The next track starts at the beginning", fresh.player.currentPosition < 3_000L)
        }
    }

    private fun verifyControllerFillAfterReplacement(
        service: PlaybackService,
        tracks: List<Long>,
        releaseSuccessor: CompletableDeferred<Unit>,
        successorRequests: () -> Int,
    ) {
        val selected = tracks[1]
        val failed = LinkedBlockingQueue<Long>()
        val originalError = onMain { PlaybackService.onPlaybackError }
        fun submit(url: String) = assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
            .putExtra("songId", selected).putExtra("startPositionMs", 8_000L).putExtra("url", url)))
        try {
            main {
                PlaybackService.onPlaybackError = { id, _, _ -> failed.add(id) }
                submit(app.cacheDir.resolve("missing-controller-fill-fixture.wav").toURI().toString())
            }
            val failedId: Long? = failed.poll(8, TimeUnit.SECONDS)
            assertEquals(selected, failedId)
            main { submit("asset:///playback-regression-silence.wav?retry=controller-fill") }
            awaitPlaying(selected)
            await("The repaired controller queue reissues its pending successor", timeoutMs = 5_000L) {
                successorRequests() > 1
            }
            releaseSuccessor.complete(Unit)
            await("The repaired controller queue gets all its items back") {
                List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } == tracks.map { "song:$it" }
            }
            main { assertEquals(selected, service.playingTrackKey()?.id) }
        } finally {
            main { PlaybackService.onPlaybackError = originalError }
        }
    }

    private fun verifyLateControllerSuccessor(
        service: PlaybackService,
        tracks: List<Long>,
        releaseSuccessor: CompletableDeferred<Unit>,
        pause: Boolean,
    ) {
        main {
            assertEquals(1, service.player.mediaItemCount)
            assertEquals(tracks, PlaybackStateManager.controllerQueueForResume(app,
                TrackKey.of(MusicSource.NETEASE.key, tracks[1]))?.tracks?.map { it.id })
        }
        finishCurrentTrack()
        await("The current track ends while its successor is still pending") {
            service.player.playbackState == Player.STATE_ENDED && service.playingTrackKey()?.id == tracks[1]
        }
        if (!pause) main { service.onTaskRemoved(null) }
        if (pause) {
            withController { controller -> main { controller.pause() } }
            await("The controller withdraws playback intent and persisted advancement") {
                !service.player.playWhenReady && PlaybackStateManager.serviceResumeState(app) == null &&
                    PlaybackStateManager.controllerQueueForResume(app, TrackKey.of(MusicSource.NETEASE.key, tracks[1]))
                        ?.advanceAfterCurrent == false
            }
        }
        releaseSuccessor.complete(Unit)
        if (!pause) awaitPlaying(tracks[2], timeoutMs = 6_000L)
        await("All late items join their original positions") {
            List(service.player.mediaItemCount) { service.player.getMediaItemAt(it).mediaId } == tracks.map { "song:$it" }
        }
        main {
            if (pause) {
                assertFalse(service.player.isPlaying)
                assertEquals(tracks[1], service.playingTrackKey()?.id)
            } else assertEquals(tracks[2], service.playingTrackKey()?.id)
        }
    }

    private fun pauseControllerRestart(service: PlaybackService) {
        withController { controller ->
            main { controller.pause() }
            await("The media controller pause cancels the waiting restart") {
                service.onStartCommand(PlaybackCommands.intent(app), 0, 0) == Service.START_NOT_STICKY
            }
        }
    }

    private fun withController(check: (MediaController) -> Unit) {
        val future = onMain {
            val token = SessionToken(app, ComponentName(app, PlaybackService::class.java))
            MediaController.Builder(app, token).buildAsync()
        }
        try {
            check(future.get(8, TimeUnit.SECONDS))
        } finally {
            main { MediaController.releaseFuture(future) }
        }
    }

    private fun setFixtureWifi(enabled: Boolean) {
        setFixtureRadio("wifi", enabled)
        await("Wi-Fi state $enabled is visible to the app", timeoutMs = 25_000L) {
            NetworkAvailability.isOnline(app) == enabled
        }
    }

    private fun setFixtureRadio(radio: String, enabled: Boolean) {
        val action = if (enabled) "enable" else "disable"
        ParcelFileDescriptor.AutoCloseInputStream(instrumentation.uiAutomation.executeShellCommand("svc $radio $action"))
            .use { it.readBytes() }
    }

    private fun startServiceForSystemCallback(expectedMode: Int, sendLateFailure: Boolean = false): PlaybackService {
        app.startService(PlaybackCommands.intent(app))
        await("Android has created a fresh service") { PlaybackService.instance != null }
        return onMain {
            val service = requireNotNull(PlaybackService.instance)
            if (sendLateFailure) {
                service.onStartCommand(PlaybackCommands.intent(app)
                    .putExtra("action", "pause_failed")
                    .putExtra("playRevision", playRequestGeneration.current), 0, 0)
            }
            assertEquals(expectedMode, service.onStartCommand(null, 0, 0))
            service
        }
    }

    /** Real service, real PendingIntents and a separate system widget cache. Isolated emulators only. */
    @Test
    fun widgetTracksPauseSeekAndLateWordsWhenAnotherAppIsInFront() {
        org.junit.Assume.assumeTrue(InstrumentationRegistry.getArguments().getString("widgetHost") == "true")
        val manager = AppWidgetManager.getInstance(app)
        val provider = ComponentName(app, NcrustWidgetProvider::class.java)
        org.junit.Assume.assumeTrue(manager.getAppWidgetIds(provider).isEmpty())
        val tracks = prepareTracks(gapless = false)
        val prefs = app.getSharedPreferences("ncrust_settings", 0)
        val oldMode = prefs.getString(WidgetSettings.MODE, null)
        val oldNext = prefs.all[WidgetSettings.NEXT_LINE] as? Boolean
        prefs.edit().remove(WidgetSettings.MODE).remove(WidgetSettings.NEXT_LINE).apply()
        val host = AppWidgetHost(app, 0x415253)
        val id = host.allocateAppWidgetId()
        lateinit var widget: AppWidgetHostView
        fun click(button: Int) = main {
            assertTrue(widget.findViewById<View>(button).performClick())
        }
        fun activeWord(): Int? {
            val text = widget.findViewById<TextView>(R.id.widget_lyric)?.text as? Spanned ?: return null
            val span = text.getSpans(0, text.length, ForegroundColorSpan::class.java)
                .firstOrNull { it.foregroundColor in setOf(app.getColor(R.color.widget_sun), app.getColor(R.color.widget_pending)) } ?: return null
            return text.getSpanStart(span)
        }
        try {
            val options = Bundle().apply {
                putInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH, 340)
                putInt(AppWidgetManager.OPTION_APPWIDGET_MIN_HEIGHT, 210)
            }
            assertTrue(manager.bindAppWidgetIdIfAllowed(id, provider, options))
            main {
                host.startListening()
                widget = host.createView(app, id, manager.getAppWidgetInfo(id))
            }
            launchQueue(tracks).use { scenario ->
                awaitPlaying(tracks.first().id)
                // Real launchers attach AppWidgetHostView to a display before dispatching taps.
                scenario.onActivity {
                    val density = it.resources.displayMetrics.density
                    it.addContentView(widget, android.widget.FrameLayout.LayoutParams(
                        (340 * density).toInt(), (210 * density).toInt(),
                    ))
                }
                switchToSettings(scenario)
                await("The widget reflects the playing song") {
                    widget.findViewById<TextView>(R.id.widget_title)?.text?.toString() == tracks.first().name
                }
                click(R.id.widget_play)
                val service = onMain { requireNotNull(PlaybackService.instance) }
                await("Widget pause") { !service.player.playWhenReady }
                main { app.playback.seekTo(2_150L) }
                await("Paused seek applied") { service.player.currentPosition in 2_050L..2_250L }
                val text = "晚风沿着河岸慢慢走远山的松林在轻轻摇晃"
                main {
                    app.playback.lyricsWordAnimation.value = LyricsWordAnimationMode.GRADIENT_SWEEP
                    app.playback.lyrics.value = listOf(LrcLine(1_000L, text, text.mapIndexed { index, c ->
                        LrcWord(1_000L + index * 400L, 400L, c.toString(), index, index + 1)
                    }), LrcLine(18_000L, "下一句"))
                    app.playback.lyricsSongId.value = tracks.first().id
                }
                await("Late lyrics at paused position") { activeWord() == 2 }
                fun visible(view: Int) = widget.findViewById<View>(view).visibility == View.VISIBLE
                await("Next line shown by default") { visible(R.id.widget_next_line) }
                prefs.edit().putBoolean(WidgetSettings.NEXT_LINE, false).apply()
                await("Hide only the second line") { !visible(R.id.widget_next_line) && activeWord() == 2 }
                prefs.edit().putString(WidgetSettings.MODE, WidgetSettings.LINE).apply()
                await("Widget line mode while paused") { visible(R.id.widget_lyric) && activeWord() == null }
                prefs.edit().putString(WidgetSettings.MODE, WidgetSettings.OFF).apply()
                await("Widget lyrics hidden") { !visible(R.id.widget_lyric_line) }
                assertEquals(LyricsWordAnimationMode.GRADIENT_SWEEP, app.playback.lyricsWordAnimation.value)
                prefs.edit().putString(WidgetSettings.MODE, WidgetSettings.FOLLOW).apply()
                await("Follow the player again") { activeWord() == 2 && !visible(R.id.widget_next_line) }
                main { app.playback.seekTo(1_100L) }
                await("Paused rewind") { activeWord() == 0 }
                main { app.playback.lyricsWordAnimation.value = LyricsWordAnimationMode.OFF }
                await("Line only") {
                    activeWord() == null && widget.findViewById<TextView>(R.id.widget_lyric)?.text?.toString() == text
                }
                prefs.edit().putString(WidgetSettings.MODE, WidgetSettings.WORD).apply()
                await("Independent word highlighting") { activeWord() == 0 }
                assertEquals(LyricsWordAnimationMode.OFF, app.playback.lyricsWordAnimation.value)
                prefs.edit().putString(WidgetSettings.MODE, WidgetSettings.FOLLOW).apply()
                main { app.playback.lyricsWordAnimation.value = LyricsWordAnimationMode.GRADIENT_SWEEP }
                await("Words enabled again") { activeWord() == 0 }
                click(R.id.widget_play)
                await("Widget resume and word advance") {
                    service.player.isPlaying && (activeWord() ?: 0) >= 2
                }
                val notifications = requireNotNull(app.getSystemService(android.app.NotificationManager::class.java))
                fun primaryForeground() = notifications.activeNotifications.any {
                    it.id == 1 && it.notification.flags and android.app.Notification.FLAG_FOREGROUND_SERVICE != 0
                }
                await("Primary playback notification after background resume") { primaryForeground() }
                if (InstrumentationRegistry.getArguments().getString("screenOffAvd") == "true" &&
                    Build.HARDWARE in setOf("ranchu", "goldfish")
                ) {
                    val power = requireNotNull(app.getSystemService(android.os.PowerManager::class.java))
                    fun shell(command: String) = ParcelFileDescriptor.AutoCloseInputStream(
                        instrumentation.uiAutomation.executeShellCommand(command),
                    ).use { it.readBytes() }
                    try {
                        shell("input keyevent KEYCODE_SLEEP")
                        await("Display off") { !power.isInteractive }
                        SystemClock.sleep(600)
                        val before = onMain { requireNotNull(WidgetStateStore.keyFor(id)) }
                        val position = onMain { service.player.currentPosition }
                        SystemClock.sleep(1_250)
                        assertFalse(power.isInteractive)
                        assertEquals("Freeze only desktop rendering", before, onMain { WidgetStateStore.keyFor(id) })
                        assertTrue(onMain { service.player.isPlaying && service.player.currentPosition > position + 850 })
                        assertTrue(primaryForeground())
                    } finally {
                        shell("input keyevent KEYCODE_WAKEUP")
                        shell("wm dismiss-keyguard")
                    }
                    await("Widget catches up after the display wakes") {
                        val word = activeWord()
                        power.isInteractive && word != null && word >= 5
                    }
                }
                click(R.id.widget_next)
                awaitPlaying(tracks[1].id)
                await("Next clears old words") {
                    widget.findViewById<TextView>(R.id.widget_title)?.text?.toString() == tracks[1].name && activeWord() == null
                }
                click(R.id.widget_prev)
                awaitPlaying(tracks.first().id)

                // The offline fixture has no artist. Before a media item exists the
                // saved selection alone must keep the widget transport reachable.
                val idToRestore = tracks.first().id
                main { service.stopSelf() }
                await("Paused card after teardown") {
                    PlaybackService.instance == null && WidgetStateStore.keyFor(id)?.showPause == false
                }
                assertTrue(OfflineAudioCache.removeSong(app, idToRestore))
                try {
                    click(R.id.widget_play)
                    await("Widget can pause an offline restart with no artist") {
                        val key = WidgetStateStore.keyFor(id)
                        PlaybackService.instance?.offersPause() == true && key?.songId == idToRestore &&
                            key.hasContent && key.showPause && primaryForeground()
                    }
                    click(R.id.widget_play)
                    await("Widget cancels pending restart") {
                        PlaybackService.instance?.offersPause() == false && WidgetStateStore.keyFor(id)?.showPause == false
                    }
                } finally {
                    cacheSilence(idToRestore)
                }
                SystemClock.sleep(750L)
                assertFalse(onMain { PlaybackService.instance?.hasPlayableItem() == true })
            }
        } finally {
            prefs.edit().putString(WidgetSettings.MODE, oldMode).apply {
                if (oldNext == null) remove(WidgetSettings.NEXT_LINE) else putBoolean(WidgetSettings.NEXT_LINE, oldNext)
            }.apply()
            main {
                app.playback.stopService()
                host.stopListening()
                host.deleteAppWidgetId(id)
                host.deleteHost()
            }
        }
    }

    @Test
    fun changingSessionLyricSettingRepublishesTheCurrentLineWhilePlaying() {
        val tracks = prepareTracks(gapless = false)
        val prefs = app.getSharedPreferences("ncrust_settings", 0)
        prefs.edit().putBoolean("session_metadata_lyrics", false).apply()
        val scenario = launchQueue(tracks)
        try {
            awaitPlaying(tracks.first().id)
            main {
                PlaybackService.mediaLyricFrame = MediaLyricFrame(original = "Fixture lyric")
                assertEquals(tracks.first().name, PlaybackService.instance?.player?.mediaMetadata?.title)
                prefs.edit().putBoolean("session_metadata_lyrics", true).apply()
            }
            await("System session publishes the same current line after enabling lyrics") {
                PlaybackService.instance?.player?.mediaMetadata?.title == "Fixture lyric"
            }
            main { prefs.edit().putBoolean("session_metadata_lyrics", false).apply() }
            await("System session restores the song name when lyrics are turned off") {
                PlaybackService.instance?.player?.mediaMetadata?.title == tracks.first().name
            }
            val published = onMain { PlaybackService.instance?.player?.currentMediaItem }
            main { PlaybackService.mediaLyricFrame = MediaLyricFrame(original = "Next fixture lyric") }
            SystemClock.sleep(800L)
            main {
                val player = requireNotNull(PlaybackService.instance).player
                assertTrue("Notification lyric changes must not replace the session item", published === player.currentMediaItem)
                assertEquals(tracks.first().name, player.mediaMetadata.title)
                assertTrue(player.isPlaying)
            }
        } finally {
            main {
                PlaybackService.mediaLyricFrame = MediaLyricFrame()
                prefs.edit().remove("session_metadata_lyrics").apply()
                app.playback.stopService()
            }
            scenario.close()
        }
    }

    @Test
    fun linearQueueStagesFirstTrackWithoutPlayingItAtNaturalEnd() {
        val tracks = prepareTracks(gapless = true)
        val scenario = launchQueue(tracks, mode = QueueModes.LINE, startIndex = tracks.lastIndex)
        try {
            awaitPlaying(tracks.last().id)
            removeTask(scenario)
            finishCurrentTrack()
            await("Linear queue stops and selects its first track") {
                app.playback.queue.index == 0 && !app.playback.isPlaying.value
            }
            main {
                assertEquals(tracks.first().id, app.playback.currentSongId.value)
                assertEquals(tracks.first().id, PlaybackStateManager.getState(app)?.songId)
                assertEquals(tracks.first().id, PlaybackService.mediaSongId)
                assertFalse(requireNotNull(PlaybackService.instance).hasPlayableItem())
                app.startService(PlaybackCommands.intent(app).putExtra("action", "resume"))
            }
            awaitPlaying(tracks.first().id)
        } finally {
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    @Test
    fun manualNextAtLinearTailClearsTheStoppedTrackProgress() {
        val tracks = prepareTracks(gapless = false)
        val scenario = launchQueue(tracks, mode = QueueModes.LINE, startIndex = tracks.lastIndex)
        try {
            awaitPlaying(tracks.last().id)
            main {
                requireNotNull(PlaybackService.instance).player.seekTo(10_000L)
                app.playback.queue.skip(forward = true)
                assertEquals(tracks.first().id, app.playback.currentSongId.value)
                assertEquals(0L, app.playback.currentPosition.value)
                assertEquals(0L, app.playback.duration.value)
                assertFalse(app.playback.isPlaying.value)
            }
        } finally {
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    @Test
    fun shuffleKeepsItsPlannedSuccessorAtTheRoundBoundary() {
        val tracks = prepareTracks(gapless = true)
        val scenario = launchQueue(tracks, mode = QueueModes.SHUFFLE)
        try {
            awaitPlaying(tracks.first().id)
            val round = onMain { app.playback.queue.shuffleOrder.toList() }
            assertEquals(tracks.indices.toSet(), round.toSet())
            removeTask(scenario)
            for (next in round.drop(1)) {
                finishCurrentTrack()
                awaitPlaying(tracks[next].id)
            }
            val last = round.last()
            await("The next round is already in Media3") {
                app.playback.queue.shufflePosition == round.lastIndex &&
                    PlaybackService.instance?.player?.mediaItemCount == 2
            }
            finishCurrentTrack()
            await("The next round starts at the item after the previous round's last track") {
                val queue = app.playback.queue
                val service = PlaybackService.instance ?: return@await false
                queue.shufflePosition == 1 && queue.shuffleOrder.firstOrNull() == last &&
                    queue.index == queue.shuffleOrder[1] && queue.index != last &&
                    service.player.isPlaying && service.playingTrackKey()?.id == tracks[queue.index].id
            }
        } finally {
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    @Test
    fun singleTrackRepeatsAfterRemovalWithoutAnAttachedPreload() {
        val tracks = prepareTracks(gapless = false)
        val scenario = launchQueue(tracks, mode = QueueModes.SINGLE)
        try {
            awaitPlaying(tracks.first().id)
            removeTask(scenario)
            await("First playback has accumulated listening time") {
                listenedMs(tracks.first().id) >= 1_000L
            }
            finishCurrentTrack()
            await("Single track is playing again from the beginning") {
                val service = PlaybackService.instance ?: return@await false
                val player = service.player
                player.isPlaying && player.currentPosition in 100L..2_000L &&
                    service.playingTrackKey()?.id == tracks.first().id && app.playback.queue.index == 0
            }
            main { assertTrue("Repeat starts its own listening interval", listenedMs(tracks.first().id) < 1_000L) }
        } finally {
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    @Test
    fun logoutRevokesAnAlreadyAttachedSuccessorWithoutStoppingCurrentAudio() {
        val tracks = prepareTracks(gapless = true)
        CookieManager.saveCookie(app, "MUSIC_U=local-test; __csrf=local-test")
        try {
            assertLogoutRevokesSuccessor(tracks) { CookieManager.clearCookie(app) }
        } finally {
            CookieManager.clearCookie(app)
        }
    }

    @Test
    fun biliLogoutRevokesAnAlreadyAttachedSuccessorWithoutStoppingCurrentAudio() {
        val current = prepareTracks(gapless = true).first()
        val auId = 961_029L
        val successor = current.copy(
            id = SourceIds.biliId(auId), name = "B 站测试", source = MusicSource.BILIBILI.key, sourceId = "au:$auId",
        )
        cacheSilence(successor.id)
        BiliAuthStore.save(app, BiliCredential(sessdata = "local-test", dedeUserId = "1"))
        try {
            assertLogoutRevokesSuccessor(listOf(current, successor)) { BiliAuthStore.clear(app) }
        } finally {
            BiliAuthStore.clear(app)
        }
    }

    private fun assertLogoutRevokesSuccessor(tracks: List<SongItem>, logout: () -> Unit) {
        val scenario = launchQueue(tracks)
        try {
            await("The old account has a successor attached") {
                PlaybackService.instance?.let {
                    it.player.isPlaying && it.playingTrackKey()?.id == tracks.first().id &&
                        it.player.mediaItemCount == 2
                } == true
            }
            removeTask(scenario)
            // There is no second valid URL after logout, so a reload cannot mask the old slot.
            OfflineAudioCache.get(app).removeResource(OfflineKeys.key(tracks[1].id, "higher"))
            logout()
            await("Logout removes only the successor from Media3") {
                PlaybackService.instance?.let {
                    it.player.isPlaying && it.playingTrackKey()?.id == tracks.first().id &&
                        it.player.mediaItemCount == 1
                } == true
            }
        } finally {
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    @Test
    fun aMemberWithoutItsScreenDoesNotAdvanceThroughTheLocalQueue() {
        val tracks = prepareTracks(gapless = true)
        val scenario = launchQueue(tracks)
        try {
            await("First track has a local successor attached") {
                PlaybackService.instance?.let {
                    it.player.isPlaying && it.playingTrackKey()?.id == tracks.first().id &&
                        it.player.mediaItemCount == 2
                } == true
            }
            ServerSocket(0, 1, InetAddress.getByName("127.0.0.1")).use { room ->
                room.soTimeout = 3_000
                assertTrue(TogetherSession.joinLan("127.0.0.1:${room.localPort}"))
                room.accept().use {
                    removeTask(scenario)
                    finishCurrentTrack()
                    await("Member waits at the current track's end") {
                        PlaybackService.instance?.let { service ->
                            service.player.playbackState == Player.STATE_ENDED &&
                                service.playingTrackKey()?.id == tracks.first().id
                        } == true
                    }
                }
            }
        } finally {
            TogetherSession.leave()
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    @Test
    fun closingRoomDropsItsUnplayedSuccessorAndRestoresTheLocalQueue() {
        val tracks = prepareTracks(gapless = true)
        val scenario = launchQueue(tracks)
        try {
            awaitPlaying(tracks.first().id)
            ServerSocket(0, 1, InetAddress.getByName("127.0.0.1")).use { room ->
                room.soTimeout = 3_000
                assertTrue(TogetherSession.joinLan("127.0.0.1:${room.localPort}"))
                room.accept().use {
                    val generation = requireNotNull(TogetherSession.memberPlayback.value.generation)
                    val roomTrack = tracks.last().copy(id = 961_004L, name = "房间测试 961004")
                    cacheSilence(roomTrack.id)
                    main {
                        app.playback.queue.setRoomSuccessor(generation, TrackKey.ofSong(tracks.first()), roomTrack)
                    }
                    await("Member preloads the room's next track without saving it to the local queue") {
                        pendingTrackId() == roomTrack.id && app.playback.queue.songs.none { it.id == roomTrack.id }
                    }
                }
                await("The LAN host closed and the original local successor is attached") {
                    !TogetherSession.connected && pendingTrackId() == tracks[1].id
                }
                finishCurrentTrack()
                awaitPlaying(tracks[1].id)
            }
        } finally {
            TogetherSession.leave()
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    @Test
    fun cacheSnapshotCountsBothSidesOfAGapAndKeepsVariantsTogether() {
        val songId = 961_005L
        val firstKey = OfflineKeys.key(songId, "higher")
        val secondKey = OfflineKeys.key(songId, "standard~trial")
        val cache = OfflineAudioCache.get(app)
        try {
            cache.removeResource(firstKey)
            cache.removeResource(secondKey)
            writeCacheSpan(firstKey, 0L, ByteArray(128))
            writeCacheSpan(firstKey, 512L, ByteArray(64))
            writeCacheSpan(secondKey, 200L, ByteArray(32))
            OfflineLibrary.record(app, songId, "缓存计数", null, null, cacheKey = firstKey, level = "higher")
            assertEquals(224L, OfflineAudioCache.librarySnapshot(app).bytesBySong[songId])
            assertFalse(OfflineAudioCache.coversStart(app, firstKey))
            assertFalse(OfflineAudioCache.coversStart(app, secondKey))

            writeCacheSpan(firstKey, 128L, ByteArray(384))
            assertTrue(OfflineAudioCache.coversStart(app, firstKey))
            assertEquals(608L, OfflineAudioCache.librarySnapshot(app).bytesBySong[songId])
        } finally {
            OfflineAudioCache.removeSong(app, songId)
        }
    }

    @Test
    fun aPendingCacheWriteBecomesVisibleOnlyAfterItsFirstSpanCommits() {
        val songId = 961_006L
        val key = OfflineKeys.key(songId, "higher")
        val cache = OfflineAudioCache.get(app)
        cache.removeResource(key)
        val pending = cache.startReadWrite(key, 0L, 128L)
        try {
            OfflineLibrary.record(app, songId, "正在写入", null, null, cacheKey = key, level = "higher")
            assertTrue("The range is reserved by the writer", key in cache.keys)
            assertFalse(OfflineAudioCache.hasIncompleteFile(app, key))
            assertFalse(OfflineAudioCache.librarySnapshot(app).tracks.any { it.songId == songId })

            val file = cache.startFile(key, 0L, 128L)
            file.writeBytes(ByteArray(128))
            cache.commitFile(file, 128L)
            assertTrue(OfflineAudioCache.hasIncompleteFile(app, key))

            val snapshot = OfflineAudioCache.librarySnapshot(app)
            assertEquals("正在写入", snapshot.tracks.single { it.songId == songId }.name)
            assertEquals(128L, snapshot.bytesBySong[songId])
        } finally {
            cache.releaseHoleSpan(pending)
            OfflineAudioCache.removeSong(app, songId)
        }
    }

    private fun pendingTrackId(): Long? {
        val player = PlaybackService.instance?.player ?: return null
        val next = player.currentMediaItemIndex + 1
        if (next >= player.mediaItemCount) return null
        return TrackKey.fromMediaId(player.getMediaItemAt(next).mediaId)?.id
    }

    private fun listenedMs(songId: Long): Long {
        val clockField = app.playback.javaClass.getDeclaredField("listeningClock").apply { isAccessible = true }
        return (clockField.get(app.playback) as ListeningClock).playedMs(songId)
    }

    @Test
    fun removingTaskDuringCurrentSelectionKeepsForegroundService() {
        val tracks = prepareTracks(gapless = false)
        val scenario = launchQueue(tracks)
        try {
            awaitPlaying(tracks[0].id)
            main {
                val service = requireNotNull(PlaybackService.instance)
                val revision = app.playback.beginUserPlayIntent()
                service.waitForPlaybackSelection(revision)
                assertFalse(service.hasPlayableItem())
                service.onTaskRemoved(null)
                val next = tracks[1]
                assertTrue(service.submitResolvedPlayback(PlaybackCommands.intent(app)
                    .putExtra("playRevision", revision)
                    .putExtra("url", OfflineKeys.withKey("https://offline.invalid/${next.id}.wav", next.id, "higher"))
                    .putExtra("songId", next.id)
                    .putExtra("title", next.name)))
            }
            awaitPlaying(tracks[1].id)
        } finally {
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    private fun runQueue(gapless: Boolean) {
        val tracks = prepareTracks(gapless)
        val scenario = launchQueue(tracks)
        try {
            await("First track ready, expected preload state") {
                PlaybackService.instance?.let { service ->
                    service.player.isPlaying && service.playingTrackKey()?.id == tracks[0].id &&
                        service.player.mediaItemCount == if (gapless) 2 else 1
                } == true
            }
            removeTask(scenario)
            main { assertEquals(tracks[0].id, PlaybackService.instance?.playingTrackKey()?.id) }

            finishCurrentTrack()
            awaitPlaying(tracks[1].id)
            finishCurrentTrack()
            awaitPlaying(tracks[2].id)
            await("Queue cursor follows the third track") { app.playback.queue.index == 2 }

            ActivityScenario.launch(MainActivity::class.java).use { reopened ->
                reopened.onActivity {
                    assertEquals(tracks[2].id, app.playback.queue.currentSong?.id)
                    assertEquals(tracks[2].id, PlaybackService.instance?.playingTrackKey()?.id)
                }
            }
        } finally {
            main { app.playback.stopService() }
            scenario.close()
        }
    }

    private fun prepareTracks(gapless: Boolean): List<SongItem> {
        assertFalse("Run with mobile data and Wi-Fi disabled", NetworkAvailability.isOnline(app))
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            instrumentation.uiAutomation.grantRuntimePermission(app.packageName, Manifest.permission.POST_NOTIFICATIONS)
        }
        val settings = app.getSharedPreferences("ncrust_settings", 0)
        settings.edit().putBoolean("gapless_playback", gapless).apply()
        PlaybackStateManager.savePlayMode(app, QueueModes.CYCLE)
        return listOf(961_001L, 961_002L, 961_003L).map { id ->
            cacheSilence(id)
            SongItem(id = id, name = "离线测试 $id", artists = null, album = null, duration = 24_000L)
        }
    }

    private fun launchQueue(tracks: List<SongItem>, mode: Int = QueueModes.CYCLE, startIndex: Int = 0) =
        ActivityScenario.launch(MainActivity::class.java).also { scenario ->
            scenario.onActivity {
                val queue = app.playback.queue
                while (queue.mode != mode) queue.cycleMode()
                queue.replaceAndPlay(tracks, enterFm = false, startIndex = startIndex)
            }
        }

    private inline fun <T> withOnlineFixtureQueue(
        tracks: List<SongItem>, test: (ActivityScenario<MainActivity>) -> T,
    ): T = launchQueue(tracks).use { scenario ->
        awaitPlaying(tracks.first().id)
        try {
            setFixtureWifi(true)
            test(scenario)
        } finally {
            setFixtureWifi(false)
        }
    }

    private fun removeTask(scenario: ActivityScenario<MainActivity>) {
        scenario.onActivity { it.finishAndRemoveTask() }
        val until = SystemClock.elapsedRealtime() + 8_000L
        while (scenario.state != Lifecycle.State.DESTROYED &&
            SystemClock.elapsedRealtime() < until
        ) SystemClock.sleep(50)
        assertEquals(Lifecycle.State.DESTROYED, scenario.state)
    }

    private fun cacheSilence(
        songId: Long, content: OfflineContent = OfflineContent(OfflineContent.FULL), level: String = "higher", cachedBytes: Int? = null,
        sourceUrl: String = "https://offline.invalid/$songId.wav",
    ) {
        val silence = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val url = OfflineKeys.withContentKey(sourceUrl, songId, level, content)
        val key = requireNotNull(OfflineKeys.keyOf(url))
        val cache = OfflineAudioCache.get(app)
        cache.removeResource(key)
        OfflineUrlStore.rememberResult(app, SongUrlResult(url, level, 0L, "wav", null, cachedContent = content))
        writeCacheSpan(key, 0L, cachedBytes?.let(silence::copyOf) ?: silence)
        cache.applyContentMetadataMutations(key, ContentMetadataMutations().also {
            ContentMetadataMutations.setContentLength(it, silence.size.toLong())
        })
        assertTrue(OfflineAudioCache.coversStart(app, key))
    }

    private fun writeCacheSpan(key: String, position: Long, bytes: ByteArray) {
        val cache = OfflineAudioCache.get(app)
        val span = cache.startReadWrite(key, position, bytes.size.toLong())
        try {
            assertTrue(span.isHoleSpan)
            val file = cache.startFile(key, position, bytes.size.toLong())
            file.writeBytes(bytes)
            cache.commitFile(file, bytes.size.toLong())
        } finally {
            if (span.isHoleSpan) cache.releaseHoleSpan(span)
        }
    }

    private fun cacheSilenceWithGap(id: Long, prefixBytes: Int) {
        cacheSilence(id, cachedBytes = prefixBytes)
        val audio = app.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val tailStart = 256_044 // The silent WAV tail begins at 16 seconds.
        val key = OfflineKeys.key(id, "higher")
        writeCacheSpan(key, tailStart.toLong(), audio.copyOfRange(tailStart, audio.size))
        assertFalse(OfflineAudioCache.coversStart(app, key))
    }

    private fun finishCurrentTrack() = main {
        val player = requireNotNull(PlaybackService.instance).player
        assertTrue(player.duration > 2_000L)
        player.seekTo(player.duration - 1_500L)
    }

    private fun awaitPlaying(songId: Long, timeoutMs: Long = 12_000L) = await("Playing $songId", timeoutMs) {
        PlaybackService.instance?.let {
            it.playingTrackKey()?.id == songId && it.player.playbackState == Player.STATE_READY &&
                it.player.isPlaying
        } == true
    }

    private fun main(action: () -> Unit) {
        instrumentation.runOnMainSync { action() }
    }

    private fun <T> onMain(action: () -> T): T {
        val result = FutureTask(action)
        instrumentation.runOnMainSync(result)
        return result.get()
    }

    private fun await(description: String, timeoutMs: Long = 12_000L, condition: () -> Boolean) {
        val until = SystemClock.elapsedRealtime() + timeoutMs
        while (SystemClock.elapsedRealtime() < until) {
            var done = false
            main { done = condition() }
            if (done) return
            SystemClock.sleep(50)
        }
        throw AssertionError(description)
    }
}
