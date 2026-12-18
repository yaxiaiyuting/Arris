package com.takahashirinta.ncrust.player

import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.auth.NeteaseSessionChangedException
import com.takahashirinta.ncrust.auth.NeteaseSessionGuard
import com.takahashirinta.ncrust.network.AddressPreference
import com.takahashirinta.ncrust.network.PlaybackNetworkRoute
import com.takahashirinta.ncrust.network.RetrofitClient
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.source.*
import java.io.IOException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.atomic.AtomicInteger
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import okhttp3.*
import okhttp3.ResponseBody.Companion.toResponseBody
import org.junit.Assert.*
import org.junit.Test

class SongUrlTransportRetryTest {
    private fun field(owner: Any, name: String) = owner.javaClass.getDeclaredField(name).apply { isAccessible = true }
    private val song = SongItem(987654321, "fixture", null, null, 200000)
    private fun intercept(
        answer: (Int) -> String,
        observeCall: (Call) -> Unit = {},
        httpCode: Int = 200,
        block: suspend (AtomicInteger, () -> Long) -> Unit,
    ) = runBlocking {
        val delegate = field(RetrofitClient, "plainClient\$delegate").get(RetrofitClient) as Lazy<*>
        val original = delegate.value
        val value = delegate.javaClass.getDeclaredField("_value").apply { isAccessible = true }
        val cooldown = field(SongUrlFetcher, "transportCooldownUntil")
        val count = AtomicInteger()
        val client = OkHttpClient.Builder().addInterceptor { chain ->
            observeCall(chain.call())
            Response.Builder().request(chain.request()).protocol(Protocol.HTTP_1_1).code(httpCode).message("fixture")
                .body(answer(count.incrementAndGet()).toResponseBody()).build()
        }.build()
        SongUrlFetcher.onNetworkRouteChanged(); value.set(delegate, client)
        SourceRouter.register(NeteaseSourceProvider)
        try { block(count) { cooldown.getLong(SongUrlFetcher) } }
        finally {
            value.set(delegate, original); SongUrlFetcher.onNetworkRouteChanged()
            client.dispatcher.executorService.shutdown()
        }
    }
    @Test fun missingEndpointStopsAfterOneRequestWithoutCooldown() =
        intercept({ """{"code":"404","message":"接口未找到"}""" }) { count, cooldown ->
            val failure = SourceRouter.resolveUrlOutcome(song.copy(fee = 1), "exhigh").failure
            assertEquals(ResolveFailureKind.UNKNOWN, failure?.kind)
            assertEquals(404, failure?.rawCode)
            assertEquals("endpoint_404", failure?.rawMessage)
            assertEquals(1, count.get())
            assertEquals(0L, cooldown())
        }

    @Test fun nonJsonHttp404IsAnEndpointFailure() =
        intercept({ "<html>not found</html>" }, httpCode = 404) { count, _ ->
            val failure = SongUrlFetcher.fetchOutcome(song.id, "exhigh").failure
            assertEquals("endpoint_404", failure?.rawMessage)
            assertEquals(1, count.get())
        }

    @Test fun track404StillTriesTheLowerQuality() {
        val links = AtomicInteger()
        intercept(
            answer = { n -> when (n) {
                1 -> """{"code":200,"data":[{"id":987654321,"code":404}]}"""
                2 -> """{"code":200,"data":[{"id":987654321,"code":200,"url":"https://fixture.invalid/song.mp3","br":192000,"level":"higher","type":"mp3"}]}"""
                else -> """{"privileges":[]}"""
            } },
            // A downgrade can also request the song's quality limits.
            observeCall = { if (it.request().url.encodedPath.endsWith("/player/url/v1")) links.incrementAndGet() },
        ) { _, _ ->
            assertTrue(SongUrlFetcher.fetchOutcome(song.id, "exhigh").isOk)
            assertEquals(2, links.get())
        }
    }

    @Test fun `second IOException remains NETWORK and subsequent attempt is cooled down`() =
        intercept({ throw IOException("fixture offline") }) { count, cooldown ->
            val result = SourceRouter.resolveUrlOutcome(song, "standard")
            assertEquals(ResolveFailureKind.NETWORK, result.failure?.kind)
            assertTrue(cooldown() > System.nanoTime() / 1_000_000)
            assertEquals(2, count.get())
            assertEquals(
                ResolveFailureKind.NETWORK,
                SongUrlFetcher.fetchOutcome(song.id, "standard").failure?.kind,
            )
            assertEquals(2, count.get())
        }

    @Test fun `successful transport retry returns a playable result without cooldown`() =
        intercept({ attempt -> if (attempt == 1) throw IOException("fixture reset") else
            """{"data":[{"id":987654321,"code":200,"url":"https://fixture.invalid/audio.mp3","level":"standard","br":128000,"type":"mp3"}]}"""
        }) { count, cooldown ->
            assertNotNull(SongUrlFetcher.fetch(song.id, "standard"))
            assertEquals(2, count.get())
            assertEquals(0L, cooldown())
        }

    @Test fun `same track after account change starts a separate request`() = runBlocking {
        val firstEntered = CompletableDeferred<Unit>()
        val releaseFirst = CountDownLatch(1)
        val guard = field(CookieManager, "guard").get(CookieManager) as NeteaseSessionGuard
        val originalCookie = guard.snapshot().cookie
        try {
            guard.replace("MUSIC_U=fixture-first; __csrf=fixture")
            intercept({ attempt ->
                if (attempt == 1) {
                    firstEntered.complete(Unit)
                    releaseFirst.await()
                }
                """{"data":[{"id":987654321,"code":200,"url":"https://fixture.invalid/$attempt.mp3","level":"standard","br":128000,"type":"mp3"}]}"""
            }) { count, _ ->
                val first = async { runCatching { SongUrlFetcher.fetchOutcome(song.id, "standard") } }
                try {
                    withTimeout(2_000L) { firstEntered.await() }
                    guard.replace("MUSIC_U=fixture-second; __csrf=fixture")
                    val second = withTimeout(2_000L) { SongUrlFetcher.fetchOutcome(song.id, "standard") }
                    assertEquals("https://fixture.invalid/2.mp3", second.result?.playbackItem?.url)
                    assertEquals(2, count.get())
                    releaseFirst.countDown()
                    assertTrue(first.await().exceptionOrNull() is NeteaseSessionChangedException)
                } finally {
                    releaseFirst.countDown()
                }
            }
        } finally {
            guard.replace(originalCookie)
        }
    }

    @Test fun `capability lookup can finish after playback stops waiting`() = runBlocking {
        val songId = song.id + 1L
        val capabilityCall = CompletableDeferred<Call>()
        val releaseCapability = CountDownLatch(1)
        val audio = """{"data":[{"id":$songId,"code":200,"url":"https://fixture.invalid/audio.mp3","level":"standard","br":128000,"type":"mp3"}]}"""
        val capability = """{"privileges":[{"id":$songId,"maxBrLevel":"hires","plLevel":"higher"}]}"""
        try {
            intercept(
                answer = { attempt ->
                    if (attempt == 2) {
                        releaseCapability.await()
                        capability
                    } else audio
                },
                observeCall = { call ->
                    if (call.request().url.encodedPath.endsWith("/song/detail")) capabilityCall.complete(call)
                },
            ) { count, _ ->
                try {
                    val first = withTimeout(4_000L) { requireNotNull(SongUrlFetcher.fetch(songId, "lossless")) }
                    assertNull(first.songMaxLevel)
                    val call = withTimeout(2_000L) { capabilityCall.await() }
                    assertFalse("Only the playback wait should time out", call.isCanceled())
                    releaseCapability.countDown()
                    val second = withTimeout(4_000L) { requireNotNull(SongUrlFetcher.fetch(songId, "lossless")) }
                    assertEquals("hires", second.songMaxLevel)
                    assertEquals(3, count.get())
                } finally {
                    releaseCapability.countDown()
                }
            }
        } finally {
            releaseCapability.countDown()
        }
    }

    @Test fun `business rejection after transport retry keeps its own classification`() =
        intercept({ attempt -> if (attempt == 1) throw IOException("fixture reset") else
            """{"data":[{"id":987654321,"code":404,"url":null,"level":"standard"}]}"""
        }) { count, cooldown ->
            val result = SourceRouter.resolveUrlOutcome(song, "standard")
            assertEquals(ResolveFailureKind.UNKNOWN, result.failure?.kind)
            assertEquals("track_404", result.failure?.rawMessage)
            assertEquals(0L, cooldown())
            assertEquals(2, count.get())
        }

    @Test fun `canceling active HTTP does not retry or enter cooldown`() = runBlocking {
        val entered = CompletableDeferred<Unit>()
        val release = CountDownLatch(1)
        try {
            intercept({ entered.complete(Unit); release.await(); throw IOException("fixture canceled") }) { count, cooldown ->
                val job = launch { SongUrlFetcher.fetch(song.id, "standard") }
                withTimeout(2000) { entered.await() }
                job.cancel()
                withTimeout(2000) { job.join() }
                assertTrue(job.isCancelled)
                assertEquals(1, count.get())
                assertEquals(0L, cooldown())
                release.countDown()
            }
        } finally { release.countDown() }
    }

    @Test fun lateFailureFromThePreviousRouteDoesNotCoolDownTheNewRoute() = runBlocking {
        val oldRetryStarted = CompletableDeferred<Unit>()
        val release = CountDownLatch(1)
        val body = """{"data":[{"id":987654321,"code":200,"url":"https://fixture.invalid/audio.mp3","level":"standard","br":128000,"type":"mp3"}]}"""
        try {
            intercept({ attempt ->
                when (attempt) {
                    1 -> throw IOException("fixture old route")
                    2 -> {
                        oldRetryStarted.complete(Unit)
                        release.await()
                        throw IOException("fixture old route retry")
                    }
                    else -> body
                }
            }) { count, _ ->
                val old = async { SongUrlFetcher.fetchOutcome(song.id, "standard") }
                try {
                    withTimeout(5_000L) { oldRetryStarted.await() }
                    SongUrlFetcher.onNetworkRouteChanged()
                    release.countDown()
                    assertEquals(ResolveFailureKind.NETWORK, old.await().failure?.kind)
                    assertFalse(AddressPreference.isIpv6Preferred())
                    assertFalse(AddressPreference.inBothFailedCooldown())
                    assertNotNull(SongUrlFetcher.fetch(song.id, "standard"))
                    assertEquals(3, count.get())
                } finally {
                    release.countDown()
                }
            }
        } finally {
            release.countDown()
        }
    }

    @Test fun firstFailureFromThePreviousRouteStartsNoRetry() = runBlocking {
        val oldRequestStarted = CompletableDeferred<Unit>()
        val release = CountDownLatch(1)
        val audio = """{"data":[{"id":987654321,"code":200,"url":"https://fixture.invalid/audio.mp3","level":"standard","br":128000,"type":"mp3"}]}"""
        intercept({ attempt ->
            if (attempt == 1) {
                oldRequestStarted.complete(Unit)
                release.await()
                throw IOException("fixture previous route")
            }
            audio
        }) { count, _ ->
            val old = async { SongUrlFetcher.fetchOutcome(song.id, "standard") }
            try {
                withTimeout(5_000L) { oldRequestStarted.await() }
                SongUrlFetcher.onNetworkRouteChanged()
                release.countDown()
                assertEquals(ResolveFailureKind.NETWORK, old.await().failure?.kind)
                assertEquals(1, count.get())
                assertFalse(AddressPreference.isIpv6Preferred())
                assertNotNull(SongUrlFetcher.fetch(song.id, "standard"))
                assertEquals(2, count.get())
            } finally {
                release.countDown()
            }
        }
    }

    @Test fun reconnectResetsTransportBeforeTheSuccessorTriesToResolve() = runBlocking {
        val offline = PlaybackNetworkRoute(null, false)
        val first = PlaybackNetworkRoute(1L, true)
        val second = PlaybackNetworkRoute(2L, true)
        val body = """{"data":[{"id":987654321,"code":200,"url":"https://fixture.invalid/audio.mp3","level":"standard","br":128000,"type":"mp3"}]}"""
        val refreshing = CompletableDeferred<Unit>()
        val found = CompletableDeferred<SongUrlResult?>()
        intercept({ if (it <= 2) throw IOException("fixture old route") else body }) { count, cooldown ->
            assertEquals(ResolveFailureKind.NETWORK, SongUrlFetcher.fetchOutcome(song.id, "standard").failure?.kind)
            assertTrue(cooldown() > System.nanoTime() / 1_000_000)
            val gate = PlaybackRecoveryGate(offline)
            val routes = MutableStateFlow(offline)
            coroutineScope {
                var preload: Job? = null
                fun requestSuccessor() {
                    preload?.cancel()
                    preload = launch {
                        gate.awaitRouteRefresh()
                        found.complete(SongUrlFetcher.fetch(song.id, "standard"))
                    }
                }
                val watch = launch(start = CoroutineStart.UNDISPATCHED) {
                    routes.collectLatest { route ->
                        gate.updateRoute(route, onChange = { changed ->
                            if (changed) requestSuccessor()
                        }, refresh = {
                            if (route == first) {
                                refreshing.complete(Unit)
                                awaitCancellation()
                            }
                            SongUrlFetcher.onNetworkRouteChanged()
                        }, onReady = {})
                    }
                }
                try {
                    routes.value = first
                    withTimeout(3_000L) { refreshing.await() }
                    assertFalse("No successor should see the old cooldown", found.isCompleted)
                    routes.value = second
                    assertNotNull(withTimeout(2_000L) { found.await() })
                    assertEquals(3, count.get())
                } finally {
                    watch.cancelAndJoin()
                    preload?.cancelAndJoin()
                }
            }
        }
    }
}
