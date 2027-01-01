/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.app.Notification
import android.app.NotificationManager
import android.os.SystemClock
import androidx.annotation.OptIn
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.ViewModelProvider
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.cache.ContentMetadataMutations
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.cache.OfflineAudioCache
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.cache.OfflineUrlStore
import com.takahashirinta.ncrust.network.NetworkAvailability
import com.takahashirinta.ncrust.ui.viewmodel.PlayerViewModel
import java.net.InetAddress
import java.net.ServerSocket
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.FutureTask
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeFalse
import org.junit.Test
import org.junit.runner.RunWith

/** Run on an offline, disposable test profile. No account, media download or external storage. */
@RunWith(AndroidJUnit4::class)
@OptIn(UnstableApi::class)
class LtsPlaybackEntryTest {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val context = instrumentation.targetContext
    private val id = 98_700_000_001L
    private val level = "standard"
    private val url = OfflineKeys.withKey("https://example.invalid/silence.wav", id, level)

    private fun <T> main(block: () -> T): T {
        val task = FutureTask { block() }
        instrumentation.runOnMainSync(task)
        return task.get()
    }

    private fun await(label: String, condition: () -> Boolean) {
        val until = SystemClock.elapsedRealtime() + 15_000
        while (SystemClock.elapsedRealtime() < until) {
            if (main(condition)) return
            SystemClock.sleep(80)
        }
        throw AssertionError("Timed out waiting for $label")
    }

    private fun notification(): Notification? = context.getSystemService(NotificationManager::class.java)
        .activeNotifications.firstOrNull { it.id == 1 }?.notification

    private fun press(label: String) {
        await("$label action") { notification()?.actions?.getOrNull(1)?.title?.toString() == label }
        checkNotNull(notification()).actions[1].actionIntent.send()
    }

    // PCM silence, mono 16 bit at 8 kHz. The cache is populated exactly as for a fully read stream.
    private fun silence(): ByteArray {
        val size = 40 * 8_000 * 2
        return ByteBuffer.allocate(44 + size).order(ByteOrder.LITTLE_ENDIAN)
            .put("RIFF".toByteArray()).putInt(36 + size).put("WAVEfmt ".toByteArray())
            .putInt(16).putShort(1).putShort(1).putInt(8_000).putInt(16_000)
            .putShort(2).putShort(16).put("data".toByteArray()).putInt(size).array()
    }

    private fun seedCache() {
        val wav = silence()
        val cache = OfflineAudioCache.get(context)
        val key = OfflineKeys.key(id, level)
        val hole = cache.startReadWrite(key, 0L, wav.size.toLong())
        check(hole.isHoleSpan)
        try {
            val file = cache.startFile(key, 0L, wav.size.toLong())
            file.writeBytes(wav)
            cache.commitFile(file, file.length())
            val metadata = ContentMetadataMutations()
            ContentMetadataMutations.setContentLength(metadata, wav.size.toLong())
            cache.applyContentMetadataMutations(key, metadata)
        } finally {
            cache.releaseHoleSpan(hole)
        }
        OfflineUrlStore.rememberFromUrl(context, url)
    }

    @Test
    fun launchCachePlayNotificationPauseResumeAndCancelAnotherSelection() {
        assumeFalse("Requires offline test emulator", NetworkAvailability.isOnline(context))
        assumeFalse("Requires an empty test profile", PlaybackStateManager.hasState(context))
        seedCache()
        try {
            ActivityScenario.launch(MainActivity::class.java).use { scenario ->
                lateinit var vm: PlayerViewModel
                scenario.onActivity { vm = ViewModelProvider(it)[PlayerViewModel::class.java] }
                main { vm.playSong(id, "Silent fixture", quality = level) }
                await("offline audio advancing") {
                    val service = PlaybackService.instance
                    service?.playingTrackKey()?.id == id && service.player.isPlaying &&
                        service.player.currentPosition > 300 && vm.isPlaying.value && vm.showPause.value
                }
                val inForeground = main { checkNotNull(PlaybackService.instance).player.currentPosition }
                scenario.moveToState(Lifecycle.State.CREATED)
                main { checkNotNull(PlaybackService.instance).onTaskRemoved(null) }
                await("background playback advancing") {
                    (PlaybackService.instance?.player?.currentPosition ?: 0) > inForeground + 350
                }
                await("foreground notification") {
                    (notification()?.flags ?: 0) and Notification.FLAG_FOREGROUND_SERVICE != 0
                }
                press("暂停")
                await("notification pause") { !vm.isPlaying.value && !vm.showPause.value }
                val pausedAt = main { checkNotNull(PlaybackService.instance).player.currentPosition }
                main { vm.onQualityPreferenceChanged() }
                SystemClock.sleep(300)
                assertEquals(pausedAt, main { checkNotNull(PlaybackService.instance).player.currentPosition })
                press("播放")
                await("notification resume") {
                    vm.isPlaying.value && (PlaybackService.instance?.player?.currentPosition ?: 0) > pausedAt
                }
                scenario.moveToState(Lifecycle.State.RESUMED)
                val pending = main {
                    vm.playSong(id + 1, "Offline miss")
                    playRequestGeneration.current
                }
                await("offline selection remains cancellable") {
                    vm.showPause.value && !vm.isPlaying.value && !vm.isBuffering.value &&
                        PlaybackService.instance?.hasPlayableItem() == false
                }
                press("暂停")
                await("pending request revoked") {
                    !vm.showPause.value && !playRequestGeneration.isCurrent(pending)
                }
                // Simulate an already queued, authorized result arriving after Pause.
                context.startService(PlaybackCommands.intent(context).apply {
                    putExtra("playRevision", pending)
                    putExtra("songId", id + 1)
                    putExtra("url", url)
                })
                SystemClock.sleep(500)
                assertFalse(main { checkNotNull(PlaybackService.instance).hasPlayableItem() })
                assertFalse(vm.isPlaying.value)
                main { vm.togglePlayPause() }
                await("fresh retry") { vm.showPause.value && !vm.isBuffering.value }
                main { vm.togglePlayPause() }
                assertFalse(vm.showPause.value)
                assertTrue(main { PlaybackService.instance?.offersPause() == false })
            }
        } finally {
            cleanUp()
        }
    }

    @Test
    fun pausedDuringHttpRetryDoesNotStartOnLateBody() {
        assumeFalse("Requires offline test emulator", NetworkAvailability.isOnline(context))
        assumeFalse("Requires an empty test profile", PlaybackStateManager.hasState(context))
        val bytes = silence()
        val secondRequest = CountDownLatch(1)
        val releaseBody = CountDownLatch(1)
        val worker = Executors.newSingleThreadExecutor()
        val server = ServerSocket(0, 2, InetAddress.getByName("127.0.0.1")).apply { soTimeout = 15_000 }
        val response = worker.submit<Long> {
            var firstMs = 0L
            var retryMs = 0L
            repeat(2) { attempt ->
                server.accept().use { socket ->
                    socket.soTimeout = 5_000
                    val reader = socket.getInputStream().bufferedReader()
                    while (!reader.readLine().isNullOrEmpty()) { /* consume headers */ }
                    val out = socket.getOutputStream()
                    if (attempt == 0) {
                        firstMs = SystemClock.elapsedRealtime()
                        out.write("HTTP/1.1 503 Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".toByteArray())
                    } else {
                        retryMs = SystemClock.elapsedRealtime() - firstMs
                        secondRequest.countDown()
                        check(releaseBody.await(15, TimeUnit.SECONDS))
                        out.write(("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n" +
                            "Content-Length: ${bytes.size}\r\nConnection: close\r\n\r\n").toByteArray())
                        out.write(bytes)
                    }
                }
            }
            retryMs
        }
        try {
            ActivityScenario.launch(MainActivity::class.java).use {
                val local = OfflineKeys.withKey("http://127.0.0.1:${server.localPort}/stream.wav", id, level)
                context.startService(PlaybackCommands.intent(context).apply {
                    putExtra("songId", id)
                    putExtra("url", local)
                    putExtra("title", "Local retry")
                    putExtra("playRevision", playRequestGeneration.current)
                })
                assertTrue("transient failure must retry", secondRequest.await(12, TimeUnit.SECONDS))
                assertTrue(main { PlaybackService.instance?.isActivelyBuffering() == true })
                press("暂停")
                await("buffering paused") { PlaybackService.instance?.offersPause() == false }
                releaseBody.countDown()
                assertTrue("retry must be delayed", response.get(12, TimeUnit.SECONDS) >= 800)
                await("silent body prepared") {
                    PlaybackService.instance?.player?.playbackState == androidx.media3.common.Player.STATE_READY
                }
                assertFalse(main { checkNotNull(PlaybackService.instance).player.playWhenReady })
                press("播放")
                await("resumed by user") { PlaybackService.instance?.player?.isPlaying == true }
                press("暂停")
                await("end of test pause") { PlaybackService.instance?.offersPause() == false }
            }
        } finally {
            releaseBody.countDown()
            server.close()
            worker.shutdownNow()
            cleanUp()
        }
    }

    private fun cleanUp() {
        context.stopService(PlaybackCommands.intent(context))
        OfflineAudioCache.removeSong(context, id)
        PlaybackStateManager.clearSongPositions(context, listOf(id, id + 1))
        PlaybackStateManager.clearState(context)
        // The runner can kill the process before apply() has persisted the cleanup.
        check(context.getSharedPreferences("ncrust_playback_state", 0).edit().commit())
    }
}
