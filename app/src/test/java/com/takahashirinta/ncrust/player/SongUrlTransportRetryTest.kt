package com.takahashirinta.ncrust.player

import com.takahashirinta.ncrust.network.RetrofitClient
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.source.*
import java.io.IOException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.*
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
        block: suspend (AtomicInteger, AtomicLong) -> Unit,
    ) = runBlocking {
        val delegate = field(RetrofitClient, "plainClient\$delegate").get(RetrofitClient) as Lazy<*>
        val original = delegate.value
        val value = delegate.javaClass.getDeclaredField("_value").apply { isAccessible = true }
        val cooldown = field(SongUrlFetcher, "transportCooldownUntil").get(SongUrlFetcher) as AtomicLong
        val count = AtomicInteger()
        val client = OkHttpClient.Builder().addInterceptor { chain ->
            observeCall(chain.call())
            Response.Builder().request(chain.request()).protocol(Protocol.HTTP_1_1).code(httpCode).message("fixture")
                .body(answer(count.incrementAndGet()).toResponseBody()).build()
        }.build()
        SongUrlFetcher.onNetworkRouteChanged(); value.set(delegate, client)
        SourceRouter.register(NeteaseSourceProvider)
        try { block(count, cooldown) }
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
            assertEquals(0L, cooldown.get())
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
            assertTrue(cooldown.get() > System.nanoTime() / 1_000_000)
            assertEquals(2, count.get())
            assertEquals(ResolveFailureKind.NETWORK, SongUrlFetcher.fetchOutcome(song.id, "standard").failure?.kind)
            assertEquals(2, count.get())
        }

    @Test fun `successful transport retry returns a playable result without cooldown`() =
        intercept({ attempt -> if (attempt == 1) throw IOException("fixture reset") else
            """{"data":[{"id":987654321,"code":200,"url":"https://fixture.invalid/audio.mp3","level":"standard","br":128000,"type":"mp3"}]}"""
        }) { count, cooldown ->
            assertNotNull(SongUrlFetcher.fetch(song.id, "standard"))
            assertEquals(2, count.get())
            assertEquals(0L, cooldown.get())
        }

    @Test fun `business rejection after transport retry keeps its own classification`() =
        intercept({ attempt -> if (attempt == 1) throw IOException("fixture reset") else
            """{"data":[{"id":987654321,"code":404,"url":null,"level":"standard"}]}"""
        }) { count, cooldown ->
            val result = SourceRouter.resolveUrlOutcome(song, "standard")
            assertEquals(ResolveFailureKind.UNKNOWN, result.failure?.kind)
            assertEquals("track_404", result.failure?.rawMessage)
            assertEquals(0L, cooldown.get())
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
                assertEquals(0L, cooldown.get())
                release.countDown()
            }
        } finally { release.countDown() }
    }

    @Test fun aLateFailureCannotStartCooldownOnANewRoute() {
        intercept({ n ->
            if (n == 2) SongUrlFetcher.onNetworkRouteChanged()
            throw IOException("old network")
        }) { count, cooldown ->
            assertEquals(ResolveFailureKind.NETWORK, SongUrlFetcher.fetchOutcome(song.id, "standard").failure?.kind)
            assertEquals(2, count.get())
            assertEquals(0L, cooldown.get())
        }
    }
}
