package com.takahashirinta.ncrust.update

import java.io.IOException
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.util.concurrent.ConcurrentHashMap
import java.nio.file.Files
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import org.junit.After
import org.junit.Assert.*
import org.junit.Test

class UpdateMirrorsTest {
    private val asset = UpdateInfo(
        AppVersion(3, 7, 38), "Arris-v3.7.38-gpl.apk", "https://example.invalid/file.apk",
        5L * 1024 * 1024, "v3.7.38-gpl", null, null, null,
    )
    private val executor = Executors.newCachedThreadPool()
    private val handlers = ConcurrentHashMap<String, (Socket, Int, Int) -> Unit>()
    private val server = ServerSocket(0, 8, InetAddress.getByName("127.0.0.1")).also { listener ->
        executor.execute {
            while (!listener.isClosed) {
                val socket = try { listener.accept() } catch (_: IOException) { break }
                executor.execute {
                    socket.use {
                        it.soTimeout = 3_000
                        val input = it.getInputStream().bufferedReader(Charsets.US_ASCII)
                        val path = input.readLine()?.substringAfter(" /")?.substringBefore(' ') ?: return@use
                        val headers = generateSequence { input.readLine() }.takeWhile(String::isNotEmpty)
                        val range = headers.toList().find { line -> line.startsWith("Range: bytes=") }
                            ?.substringAfter("bytes=")
                        val start = range?.substringBefore('-')?.toInt() ?: 0
                        val end = range?.substringAfter('-')?.toInt() ?: 0
                        try {
                            handlers[path]?.invoke(it, start, end)
                        } catch (_: IOException) {
                            // The downloader closes intentionally rejected probes without reading the body.
                        } catch (_: InterruptedException) {
                            Thread.currentThread().interrupt()
                        }
                    }
                }
            }
        }
    }
    private val directory = Files.createTempDirectory("mirror-test").toFile()

    @After fun tearDown() {
        server.close()
        executor.shutdownNow()
        directory.deleteRecursively()
    }

    @Test fun deriveOnlyMatchingLtsReleasesAndResumeOnlyKnownMirrors() {
        val mirrors = UpdateMirrors.forAsset(asset)
        assertEquals(3, mirrors.sources.size)
        assertEquals("https://gitee.com/yaxiaiyuting/arris/releases/download/v3.7.38-gpl/Arris-v3.7.38-gpl.apk", mirrors.gitee)
        assertEquals(mirrors.gitee, mirrors.fallback(emptyList(), "https://invalid.example/").first())
        assertEquals(asset.assetUrl, mirrors.fallback(emptyList(), asset.assetUrl).first())
        assertEquals(3, UpdateMirrors.forAsset(asset.copy(releaseTag = "lts-3.7")).sources.size)
        listOf(
            asset.copy(releaseTag = "../v3.7.38-gpl"), asset.copy(releaseTag = "v4.2.2-gpl"),
            asset.copy(assetName = "../bad.apk"), asset.copy(assetName = "Arris-v3.7.38-gpl-debug.apk"),
            asset.copy(version = AppVersion(4, 2, 2)), asset.copy(assetName = "Arris-v3.7.37-gpl.apk"),
        ).forEach { assertEquals(listOf(asset.assetUrl), UpdateMirrors.forAsset(it).sources) }
    }

    @Test fun aHigherSignedMainlineOrUnparseableApkCannotReplaceTheLtsAsset() {
        val here = ApkIdentity("app", 200, listOf("same"), AppVersion(3, 7, 37))
        val next = here.copy(versionCode = 231, version = asset.version)
        assertEquals(ApkCheck.OK, ApkVerification.check(next, here, asset.version))
        for (wrong in listOf(AppVersion(4, 2, 2), null)) {
            assertEquals(ApkCheck.PACKAGE_MISMATCH, ApkVerification.check(next.copy(version = wrong), here, asset.version))
        }
    }

    @Test fun slowOrIncompatibleMirrorsAreNeverMixed() {
        val mirrors = UpdateMirrors.forAsset(asset)
        val fast = SegmentedDownload.Probe(asset.assetUrl, asset.assetSize, "\"a\"", 300_000)
        assertTrue(mirrors.segments(listOf(fast.copy(rateBps = 100_000))).isEmpty())
        assertEquals(listOf(fast), mirrors.segments(listOf(fast, fast.copy(etag = "\"b\""), fast.copy(total = 1))))
    }

    private fun url(path: String) = "http://127.0.0.1:${server.localPort}/$path"

    private fun serve(path: String, respond: (Socket, Int, Int) -> Unit): String {
        handlers[path] = respond
        return url(path)
    }

    private fun Socket.reply(status: String, body: ByteArray, extra: String = "") {
        val header = "HTTP/1.1 $status\r\nContent-Length: ${body.size}\r\n${extra}Connection: close\r\n\r\n"
        getOutputStream().write(header.toByteArray(Charsets.US_ASCII))
        getOutputStream().write(body)
        getOutputStream().flush()
    }

    private fun Socket.partial(start: Int, end: Int, bytes: ByteArray, etag: String = "\"ok\"") {
        reply("206 Partial Content", bytes, "Content-Range: bytes $start-$end/${asset.assetSize}\r\nETag: $etag\r\n")
    }

    @Test fun rejectBadRangeWeakTagAndOversizeProbe() {
        val bytes = ByteArray(SegmentedDownload.PROBE_BYTES)
        val candidates = listOf(
            serve("wrong") { call, s, e -> call.partial(s + 1, e, bytes) },
            serve("weak") { call, s, e -> call.partial(s, e, bytes, "W/\"v1\"") },
            serve("long") { call, s, e -> call.partial(s, e, bytes + 1.toByte()) },
            serve("whole") { call, _, _ -> call.reply("200 OK", ByteArray(0)) },
        )
        assertTrue(SegmentedDownload.probeAll(candidates, asset.assetSize, SegmentedDownload.Batch()).isEmpty())
    }

    @Test fun cancellationDuringProbeStopsTheBatchBeforeFallback() {
        val started = CountDownLatch(1)
        val release = CountDownLatch(1)
        val slow = serve("slow") { _, _, _ -> started.countDown(); release.await(5, TimeUnit.SECONDS) }
        val batch = SegmentedDownload.Batch()
        try {
            val result = executor.submit<Throwable?> {
                runCatching { SegmentedDownload.probeAll(listOf(slow), asset.assetSize, batch) }.exceptionOrNull()
            }
            assertTrue(started.await(2, TimeUnit.SECONDS))
            batch.cancel()
            assertTrue(result.get(2, TimeUnit.SECONDS) is DownloadCancelledException)
        } finally {
            release.countDown()
        }
    }

    @Test fun fastMirrorsCancelTheSlowProbeAndRetryAPartialSegmentWithMonotoneProgress() {
        val data = ByteArray(asset.assetSize.toInt()) { (it % 251).toByte() }
        val retries = AtomicInteger()
        val release = CountDownLatch(1)
        val slow = serve("slow") { _, _, _ -> release.await(6, TimeUnit.SECONDS) }
        val good = serve("good") { call, s, e -> call.partial(s, e, data.copyOfRange(s, e + 1)) }
        val broken = serve("flaky") { call, s, e ->
            if (e - s + 1 == SegmentedDownload.PROBE_BYTES) {
                call.partial(s, e, data.copyOfRange(s, e + 1))
            } else {
                retries.incrementAndGet()
                call.partial(s, e, ByteArray(1024) { 1 })
            }
        }
        val batch = SegmentedDownload.Batch()
        val probes = try {
            val result = executor.submit<List<SegmentedDownload.Probe>> {
                SegmentedDownload.probeAll(listOf(slow, good, broken), asset.assetSize, batch)
            }
            result.get(2, TimeUnit.SECONDS)
        } finally {
            release.countDown()
        }
        assertEquals(2, probes.size)
        assertFalse(batch.cancelled)
        val dest = directory.resolve("payload")
        val progress = mutableListOf<Long>()
        SegmentedDownload.download(probes, dest, batch) { done, _ -> progress.add(done) }
        assertTrue(retries.get() > 0)
        assertEquals(asset.assetSize, progress.last())
        assertTrue(progress.zipWithNext().all { (a, b) -> b > a })
        assertArrayEquals(data, dest.readBytes())
    }

    @Test fun rejectSingleStreamWithSizeDifferentFromTheFeed() {
        serve("short") { call, _, _ -> call.reply("200 OK", byteArrayOf(1, 2, 3)) }
        assertThrows(IOException::class.java) {
            UpdateDownloader(directory).download(url("short"), "bad.apk", expectedSize = 4) { _, _ -> }
        }
        assertFalse(directory.resolve("bad.apk").exists())
    }
}
