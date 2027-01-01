/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * 修改说明：
 *   - Bug1：公开 deviceSupportsFlac / isFlacTier，供设置页对 FLAC 档位给出
 *     「本机不支持该档位，将自动降级」提示，不再静默降档。
 *   - B2：FLAC 门控由「仅平台解码器」改为「平台解码器 或 随包的 FFmpeg 扩展」，
 *     使 API 24–26（Android 7.0/7.1）也能真正播放无损。 */

package com.takahashirinta.ncrust.player

import android.media.MediaCodecList
import android.os.Build
import androidx.media3.decoder.ffmpeg.FfmpegLibrary
import android.util.Log
import com.takahashirinta.ncrust.BuildConfig
import com.takahashirinta.ncrust.account.FreeTrialInfo
import com.takahashirinta.ncrust.account.FreeTrialPrivilege
import com.takahashirinta.ncrust.account.PlaybackItem
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.network.ClientIdentity
import com.takahashirinta.ncrust.network.NetworkRouteHistory
import com.takahashirinta.ncrust.network.RetrofitClient
import com.takahashirinta.ncrust.source.MusicSource
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.currentCoroutineContext
import kotlin.coroutines.coroutineContext
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject

/**
 * [actualLevel] 是服务端返回的 **level 字符串**，[br] / [type] 才是实际文件参数。
 * A1 起两者一起带出来：实测存在 granted=lossless 但 br 仍是 Hi-Res 值（1,685,762）的情况 ——
 * 只看 level 字符串会把"其实在播 Hi-Res"误判成降级（A3 据此重写降级判定）。
 */
data class SongUrlResult(
    val url: String,
    val actualLevel: String,
    val br: Long = 0L,
    val type: String = "",
    /** 该曲能达到的最高档位（privilege.maxBrLevel）。仅在实际文件可能低于请求档位时按需拉取。 */
    val songMaxLevel: String? = null,
    /**
     * v2.2.1 · P0：[actualLevel] 是不是**由实际拿到的东西推出来的**，而不是服务端标签。
     *
     * 为什么必须区分：v1.3.0 的教训是「标签写低、文件其实是高解析」（granted=lossless，
     * 实测 br=1,685,762 = Hi-Res），所以**标签不可信**；但 QQ 那条路的 `actualLevel` 是
     * 从**真正取回的文件名前缀**反推的（`RS01…flac` → hires），它本身就是证据。
     * 两者混在一起时，`QualityAssessment` 只能一律「保持安静」，于是
     * 「请求超清母带、拿到 Hi-Res」在界面上既不是降级也没有任何提示 —— 用户无从判断。
     *
     * `true` 的来源：QQ 取链（前缀反推）、离线缓存 key（key 里就写着档位）。
     * `false`（默认）：ncm eapi 返回的 `level` 字符串 —— 它只是标签。
     *
     * 注意：本类型**不落盘**（纯内存 DTO），所以按「加字段 = 加迁移逻辑」的规矩这里
     * 不需要迁移；但新语义有单测（QualityAssessmentTest 的 trusted-level 用例）。
     */
    val levelFromFile: Boolean = false,
    /**
     * v2.2.1 · P0：本次请求 [SongUrlResult] 的档位，与实际档位不一致时记在这里。
     * 离线兜底会「退化成这首歌的任意档位」，这是那条路径唯一的诚实出口。
     */
    val fallbackFromLevel: String? = null,
    /**
     * v3.1.0 · B：这条 URL 的**绝对**过期时刻（`System.currentTimeMillis()` 口径）；
     * `null` = 「本音源不提供显式过期时间，用调用方的默认 TTL」。
     *
     * ## 为什么必须由 Provider 交出来，而不是让缓存层自己猜
     *
     * 铁律 26：B 站音频流 URL 有时效。实测（`docs/verification/v3.1.0/bili-research/EVIDENCE.md`）
     * 响应里的 `timeout` 是 **10800s（3h）**，而 URL 自带的 `deadline` 参数是
     * **now + 7200s（2h）** —— 两者不一致，且 URL 自己那个更保守。
     * 只有拿到 URL 的那一层（Provider）才知道该信哪个，所以过期时刻在这里算好、
     * 一路带到缓存条目上。给 `null` 的音源（ncm / QQ）行为**逐字不变**：
     * 缓存仍按既有的 5 分钟常量判新鲜。
     */
    val expiresAtMs: Long? = null,
    /**
     * 一次取链的**权益判定字段**（移植 981e9b3）。
     *
     * 只在 ncm 取链成功时非空；QQ / B 站 / 离线缓存兜底都为 null。上层据此区分
     * 「45 秒试听」「可完整播放」「账号封顶」，拿不到就**不判定**（保持既有行为）。
     */
    val playbackItem: PlaybackItem? = null,
    /**
     * FLAC 门控之后**实际会发出去的第一档**。与 [actualLevel]（服务端标签）不同：
     * 设备解不了 FLAC 时请求 lossless 会从 exhigh 起，判定 capped 必须用这一档，
     * 否则设备原因会被误算成账号权限不足。
     */
    val requestedLevel: String? = null,
    val cachedContent: com.takahashirinta.ncrust.cache.OfflineContent? = null,
)

@androidx.annotation.OptIn(androidx.media3.common.util.UnstableApi::class)
object SongUrlFetcher {
    private const val TAG = "SongUrlFetcher"
    internal const val ENDPOINT_404 = "endpoint_404"
    private const val SONG_URL_PATH = "/eapi/song/enhance/player/url/v1"
    private const val SONG_DETAIL_PATH = "/eapi/v3/song/detail"

    private val FLAC_TIERS = setOf("lossless", "hires", "jyeffect", "jymaster")

    /**
     * 每个 songId 的**最后一次**取链响应项。所有档位都失败时 `fetch` 仍按 Arris 既有契约
     * 返回 null（SourceRouter / ResolveFailure 都依赖这个契约），但上层需要原因，
     * 所以把最后一项留在这里供 [lastPlaybackItem] 读取。
     *
     * 只保留最近 128 首：这是诊断/判定辅助，不是播放状态，不参与持久化。
     */
    private val lastItems = java.util.concurrent.ConcurrentHashMap<Long, PlaybackItem>()

    /** 最近一次取链的响应项；没有（纯网络失败）返回 null。 */
    fun lastPlaybackItem(songId: Long): PlaybackItem? = lastItems[songId]

    /**
     * 平台自带的 FLAC **解码**器（API 27+ 才有）。
     *
     * 注意 API 24–26（Android 7.0/7.1）的系统里 audio/flac 只有
     * OMX.google.flac.encoder —— 只有编码器，没有解码器，因此这些系统上
     * 拿到 flac URL 也播不出声（表现为「有进度没声音」）。
     */
    private val platformFlacDecoder: Boolean by lazy {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O_MR1) {
            false
        } else {
            runCatching {
                MediaCodecList(MediaCodecList.REGULAR_CODECS).codecInfos.any { info ->
                    !info.isEncoder && info.supportedTypes.any { it.equals("audio/flac", ignoreCase = true) }
                }
            }.getOrDefault(false)
        }
    }

    /**
     * 随包分发的 FFmpeg 软件解码扩展（org.jellyfin.media3:media3-ffmpeg-decoder，GPL-3.0）。
     * isAvailable() 只在对应 ABI 的 libffmpegJNI.so 真正加载成功时返回 true。
     */
    private val ffmpegExtensionAvailable: Boolean by lazy {
        runCatching { FfmpegLibrary.isAvailable() }.getOrDefault(false)
    }

    /**
     * 本机能否真正解码 FLAC：**平台解码器或 FFmpeg 扩展，有其一即可**。
     * 因此 API 24–26 也能走无损档位，不再被静默跳过。
     */
    private val deviceCanDecodeFlac: Boolean by lazy {
        platformFlacDecoder || ffmpegExtensionAvailable
    }

    init {
        // 实测无损是否真的可解时，这一行是唯一权威依据（尤其 API 24–26 与各种 ROM）。
        Log.i(
            TAG,
            "FLAC capability: platformDecoder=$platformFlacDecoder " +
                "ffmpegExtension=$ffmpegExtensionAvailable " +
                "ffmpegVersion=" + runCatching { FfmpegLibrary.getVersion() }.getOrDefault("n/a") +
                " => canDecodeFlac=$deviceCanDecodeFlac"
        )
    }

    /**
     * 本机是否具备系统 FLAC 解码器（API < 27 没有）。
     * 设置页据此在用户选中 FLAC 档位时提示「本机不支持该档位，将自动降级」（Bug1-C）。
     */
    val deviceSupportsFlac: Boolean get() = deviceCanDecodeFlac

    /** [level] 是否属于必须依赖 FLAC 解码器的档位。 */
    fun isFlacTier(level: String): Boolean = level in FLAC_TIERS

    /**
     * 这首歌最近一次取链是否**死在传输层**（连接被拒流 / 超时 / 断网），而不是"档位不可用"。
     *
     * 两者都会让 [fetch] 返回 null，但上层必须分开处理：传输失败要按网络问题**有界重试**，
     * 绝不能当成「这首结构性不可播」去跳歌 —— 实测把两者混为一谈时，一次断流会让客户端
     * 在一分钟内自动跳掉两百多首。
     */
    private data class LevelDenial(
        val session: Long,
        val firstSong: Long,
        val expiresAtMs: Long,
        val confirmed: Boolean = false,
    )

    private val deniedLevels = java.util.concurrent.ConcurrentHashMap<String, LevelDenial>()
    private const val DENIED_TTL_MS = 10 * 60_000L
    private fun sessionGeneration(): Long =
        com.takahashirinta.ncrust.auth.CookieManager.snapshot().loginGeneration

    private fun levelDenied(level: String, session: Long): Boolean {
        val entry = deniedLevels[level] ?: return false
        return entry.session == session && entry.confirmed &&
            entry.expiresAtMs > android.os.SystemClock.elapsedRealtime()
    }

    private fun noteLevelRejected(level: String, song: Long, session: Long) {
        val now = android.os.SystemClock.elapsedRealtime()
        deniedLevels.compute(level) { _, entry ->
            when {
                sessionGeneration() != session -> entry
                entry == null || entry.session != session || entry.expiresAtMs <= now ->
                    LevelDenial(session, song, now + DENIED_TTL_MS)
                entry.confirmed || entry.firstSong == song -> entry
                else -> entry.copy(confirmed = true, expiresAtMs = now + DENIED_TTL_MS)
            }
        }
    }

    private fun noteLevelAccepted(level: String, session: Long) {
        deniedLevels.computeIfPresent(level) { _, entry -> entry.takeUnless { it.session == session } }
    }

    /**
     * 传输层失败后的**全局限速**：断流类故障通常持续几秒到几十秒，这段时间里继续按次重试
     * 只会把服务端的拒流窗口拖长。冷却期内直接返回"网络失败"，不再发请求。
     */
    private val transportCooldownUntil = java.util.concurrent.atomic.AtomicLong(0L)
    private const val TRANSPORT_COOLDOWN_MS = 3_000L
    private fun coolingDown(): Boolean =
        System.nanoTime() / 1_000_000L < transportCooldownUntil.get()
    /**
     * 网络形态变化（含代理开关）时调用。
     *
     * 除了解除传输冷却，还要**清 DNS 缓存**：代理的 fake-ip 与真实 IP 是两套解析结果，
     * 而 `InetAddress` 的进程内缓存不随网络切换失效 —— 这正是「关掉代理后未缓存的歌
     * 放不出来」的直接原因。
     */
    /** 最近一次成功取链的音频 host（供 ConnectionWarmup.warmHost 预热）。 */
    @Volatile
    var lastAudioHost: String? = null
        private set

    fun onNetworkRouteChanged() {
        NetworkRouteHistory.reset { transportCooldownUntil.set(0L) }
        com.takahashirinta.ncrust.network.DnsCache.clear()
    }

    private fun startCooldown() {
        transportCooldownUntil.set(System.nanoTime() / 1_000_000L + TRANSPORT_COOLDOWN_MS)
    }

    // Returns null when no level yields a playable URL (e.g. VIP-only song without a
    // subscription, or no valid session). Callers must skip the song instead of playing.
    suspend fun fetch(songId: Long, level: String = "lossless"): SongUrlResult? =
        fetchOutcome(songId, level).result

    /** Keep failure classification local to this exact lookup, even for simultaneous preloads. */
    internal suspend fun fetchOutcome(songId: Long, level: String): ResolveOutcome = withContext(Dispatchers.IO) {
        val startedAt = android.os.SystemClock.elapsedRealtime()
        Log.i(TAG, "fetch start songId=$songId level=$level sinceForeground=${com.takahashirinta.ncrust.network.AppForegroundTracker.sinceForegroundMs()}ms")
        try {
            return@withContext fetchInner(songId, level)
        } finally {
            Log.i(TAG, "fetch end songId=$songId elapsed=${android.os.SystemClock.elapsedRealtime() - startedAt}ms")
        }
    }

    private suspend fun fetchInner(songId: Long, level: String): ResolveOutcome {
        val route = NetworkRouteHistory.generation
        fun networkFailure() = ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
        com.takahashirinta.ncrust.auth.NeteaseTokenRefresher.scheduleIfNeeded()
        lastItems.remove(songId)
        if (coolingDown()) {
            // 刚被服务端拒过流：直接按网络失败处理，别再去敲同一扇门。
            Log.w(TAG, "transport cooldown active songId=$songId — failing fast")
            return networkFailure()
        }
        // Try the requested level first, then fall back down the quality ladder.
        val fallbackLevels = when (level) {
            "dolby"    -> listOf("dolby", "hires", "lossless", "exhigh", "higher", "standard")
            "jymaster" -> listOf("jymaster", "hires", "lossless", "exhigh", "higher", "standard")
            "jyeffect" -> listOf("jyeffect", "lossless", "exhigh", "higher", "standard")
            "hires"    -> listOf("hires", "lossless", "exhigh", "higher", "standard")
            "lossless" -> listOf("lossless", "exhigh", "higher", "standard")
            "exhigh"   -> listOf("exhigh", "higher", "standard")
            "higher"   -> listOf("higher", "standard")
            "standard" -> listOf("standard")
            else       -> listOf(level, "lossless", "exhigh", "higher", "standard")
        }
        // 门控之后真正会发出去的第一档（判定 capped 用它，不用用户偏好档位）。
        val requestedLevel = fallbackLevels.firstOrNull { it !in FLAC_TIERS || deviceCanDecodeFlac }
            ?: level

        // 一次"档位尝试"：成功返回结果，档位不可用返回 null，连接层失败抛 IOException。
        // 拆成函数是为了让"传输失败"和"档位不可用"走两条不同的路 —— 以前它们被同一个
        // catch 吞掉，于是连接一断就会把整条阶梯跑完，把 1 次故障放大成 6 次请求。
        val session = sessionGeneration()
        var track404 = false
        suspend fun attempt(tryLevel: String): ResolveOutcome? {
            val payload = buildPayload(songId, tryLevel)
            // A1：服务端按 **Cookie 里的客户端身份** 判定音质上限。只带 MUSIC_U/__csrf 时，
            // 请求 hires 会被静默封顶成 lossless（code 仍是 200）；追加 os/appver 后同一请求
            // 才真正返回 hires。实测见仓库外 tools/probe-quality.py。
            val response = com.takahashirinta.ncrust.auth.NeteaseSessionRequests.read {
                RetrofitClient.eapiPostCancellable(
                    SONG_URL_PATH, payload, useInterface = true,
                    extraCookie = ClientIdentity.extraCookieFor(RetrofitClient.getCookie()),
                )
            }
            val body = response.use { if (it.code == 404) "" else it.body?.string().orEmpty() }
            val json = body.takeIf { it.isNotBlank() }?.let { JSONObject(it) }
            val obj = json?.optJSONArray("data")?.optJSONObject(0)
            if (obj == null && (response.code == 404 || json?.optInt("code") == 404)) {
                // Missing endpoint is independent of quality and of this song's entitlement.
                return ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, MusicSource.NETEASE, 404, ENDPOINT_404)
            }
            if (obj == null) return null
            val item = parseItem(obj)
            // 最后一次响应项：全档位失败时上层靠它区分版权/会员/登录。
            if (lastItems.size > 128) lastItems.clear()
            lastItems[songId] = item
            val code = item.code ?: 200
            val url = item.url
            val actualLevel = item.level ?: tryLevel
            // type/br 用于诊断:type 是实际容器(mp3/flac/mp4),br 是码率,
            // 出现"有进度没声音"时靠这两项判断拿到的到底是不是预期的文件。
            val type = obj.optString("type", "")
            val br = obj.optLong("br", 0L)
            // code != 200 means the level is unavailable (404 = no resource / not entitled).
            // There is no point accepting such an entry, so advance down the ladder.
            if (code != 200 || url.isNullOrEmpty()) {
                logAttempt(tryLevel, actualLevel, br, type, code, accepted = false)
                // Ambiguous 404, missing links and malformed responses are per-track failures.
                if (item.code == 404) track404 = true
                if (item.code == 403) noteLevelRejected(tryLevel, songId, session)
                return null
            }
            logAttempt(tryLevel, actualLevel, br, type, code, accepted = true)
            // A3：只有"实际文件可能低于请求档位"时才多问一次该曲的档位上限 ——
            // 用来把「账号无权限」和「该曲根本没这个档位」分开。平时不加这次往返。
            val songMaxLevel =
                if (QualityAssessment.needsSongCapability(level, br, type))
                    kotlinx.coroutines.withTimeoutOrNull(1_200L) { fetchSongMaxLevel(songId) }
                else null
            // v1.6.0 · D1：给播放 URL 挂上离线缓存的 key（query 参数是装饰，
            // CDN 只认路径里的签名，实测删改 query 仍 206）。挂上之后 CacheDataSource
            // 才能把「同一首歌 + 同一档位」的所有轮换 URL 认成同一份缓存。
            return ResolveOutcome.ok(SongUrlResult(
                OfflineKeys.withContentKey(url, songId, actualLevel, com.takahashirinta.ncrust.cache.OfflineContent.from(item)),
                actualLevel, br, type, songMaxLevel,
                playbackItem = item,
                requestedLevel = requestedLevel,
            ))
        }

        var retriedTransport = false
        val effectiveLevels = fallbackLevels.filterNot { levelDenied(it, session) }.ifEmpty { fallbackLevels }
        if (effectiveLevels.size != fallbackLevels.size) {
            Log.i(TAG, "level ladder skip denied: ${fallbackLevels} -> $effectiveLevels (songId=$songId)")
        }
        for (tryLevel in effectiveLevels) {
            // 设备解不了 FLAC 时,flac 档位取来也是无声,直接跳到 mp3 档。
            if (tryLevel in FLAC_TIERS && !deviceCanDecodeFlac) continue
            // 用户已经切到别的歌：上一首的降级阶梯必须立刻停下，否则每次点"下一首"
            // 都会把这一整条阶梯跑完（实测 6 次点击 = 36 个并发请求，直接把服务端打成拒流）。
            coroutineContext.ensureActive()
            while (true) {
                try {
                    val attemptStarted = android.os.SystemClock.elapsedRealtime()
                    val hit = attempt(tryLevel)
                    val attemptMs = android.os.SystemClock.elapsedRealtime() - attemptStarted
                    if (hit != null) {
                        val result = hit.result ?: return hit
                        Log.i(TAG, "level=$tryLevel ok in ${attemptMs}ms songId=$songId")
                        runCatching { java.net.URI(result.url).host }.getOrNull()?.let { lastAudioHost = it }
                        noteLevelAccepted(tryLevel, session)
                        return hit
                    }
                    Log.i(TAG, "level=$tryLevel rejected in ${attemptMs}ms songId=$songId — next tier")
                    break // A business rejection may still permit a lower tier.
                } catch (e: kotlinx.coroutines.CancellationException) {
                    throw e
                } catch (e: com.takahashirinta.ncrust.auth.NeteaseSessionChangedException) {
                    throw e // A different account must not be retried as a broken connection.
                } catch (e: java.io.IOException) {
                    coroutineContext.ensureActive()
                    if (NetworkRouteHistory.generation != route) return networkFailure()
                    if (retriedTransport) {
                        Log.w(TAG, "transport retry exhausted songId=$songId level=$tryLevel", e)
                        NetworkRouteHistory.updateIfCurrent(route) { startCooldown() }
                        return networkFailure()
                    }
                    retriedTransport = true
                    Log.w(TAG, "transport failure level=$tryLevel, retrying once", e)
                    // 连接池 + DNS 缓存一起清：代理开关会让同一域名的解析结果在
                    // fake-ip 与真实 IP 之间切换，只清连接池仍会连到旧地址。
                    RetrofitClient.evictIdleConnections()
                    com.takahashirinta.ncrust.network.DnsCache.clear()
                    coroutineContext.ensureActive()
                } catch (e: Exception) {
                    Log.w(TAG, "fetch failed for level=$tryLevel", e)
                    break
                }
            }
        }

        Log.e(TAG, "no playable url for songId=$songId at any level")
        return if (track404) ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, MusicSource.NETEASE, 404, "track_404")
        else ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, MusicSource.NETEASE)
    }

    /**
     * 该曲能达到的最高档位（privilege.maxBrLevel）。带内存缓存（每曲一次），失败返回 null，
     * 绝不抛给调用方 —— 判定降级原因失败不该影响播放。
     */
    private suspend fun fetchSongMaxLevel(songId: Long): String? {
        songMaxLevelCache[songId]?.let { return it }
        return try {
            val payload = mapOf("c" to JSONArray().put(JSONObject().put("id", songId)).toString())
            val response = RetrofitClient.eapiPostCancellable(
                SONG_DETAIL_PATH,
                payload,
                extraCookie = ClientIdentity.extraCookieFor(RetrofitClient.getCookie())
            )
            val body = response.body?.string()
            val privileges = body?.let { JSONObject(it).optJSONArray("privileges") }
            val level = if (privileges != null && privileges.length() > 0) {
                privileges.getJSONObject(0).optString("maxBrLevel").takeIf { it.isNotEmpty() }
            } else null
            if (level != null) {
                if (songMaxLevelCache.size > 256) songMaxLevelCache.clear()
                songMaxLevelCache[songId] = level
            }
            Log.i(TAG, "song capability: songId=$songId maxBrLevel=${level ?: "unknown"}")
            level
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        } catch (e: Exception) {
            Log.w(TAG, "song capability fetch failed for songId=$songId", e)
            null
        }
    }

    private val songMaxLevelCache = java.util.concurrent.ConcurrentHashMap<Long, String>()

    /**
     * `data[0]` → 判定模型。只取判定用得上的字段。
     *
     * 字符串字段必须走 [optStringOrNull]：无版权响应里是 `"url": null`，而 `optString`
     * 对 JSON null 的处理在不同 org.json 实现下并不一致（有的回退默认值，有的返回字面量
     * "null"）。一旦读成 "null"，判定就把"没有 url"看成"有 url"，无版权的歌会被当可播。
     */
    private fun parseItem(obj: JSONObject): PlaybackItem {
        val trial = if (obj.isNull("freeTrialInfo")) null else obj.optJSONObject("freeTrialInfo")?.let {
            FreeTrialInfo(start = it.optInt("start", 0), end = it.optInt("end", 0))
        }
        val trialPrivilege = if (obj.isNull("freeTrialPrivilege")) null else
            obj.optJSONObject("freeTrialPrivilege")?.let {
                FreeTrialPrivilege(
                    resConsumable = it.optBoolean("resConsumable", false),
                    userConsumable = it.optBoolean("userConsumable", false),
                    cannotListenReason = if (it.isNull("cannotListenReason")) null
                        else it.optInt("cannotListenReason", 0),
                    freeLimitTagType = optStringOrNull(it, "freeLimitTagType")
                )
            }
        return PlaybackItem(
            url = optStringOrNull(obj, "url"),
            code = obj.optInt("code", 200),
            level = optStringOrNull(obj, "level"),
            // 缺 fee 与 fee=0 是两件事：缺字段时不要伪造一个"免费"结论。
            fee = if (obj.isNull("fee")) null else obj.optInt("fee", 0),
            freeTrialInfo = trial,
            freeTrialPrivilege = trialPrivilege
        )
    }

    /** JSON null / 缺字段 / 空串 / 字面量 "null" 一律返回 null。 */
    private fun optStringOrNull(obj: JSONObject, key: String): String? {
        if (obj.isNull(key)) return null
        return obj.optString(key, "").takeIf { it.isNotEmpty() && it != "null" }
    }

    /**
     * A1：把「请求档位 / 服务端给的 level 字符串 / 实际文件参数」分开打出来，供真机实测比对
     * 与 A3 的降级判定使用 —— 实测存在 granted=lossless 但 br 仍是 Hi-Res 值的情况。
     * debug 额外带 deviceId 前 4 位（确认身份是否真的生效），release 只留必要字段。
     */
    private fun logAttempt(
        requested: String,
        granted: String,
        br: Long,
        type: String,
        code: Int,
        accepted: Boolean,
    ) {
        val detail = "quality attempt: requested=$requested granted=$granted br=$br type=$type code=$code accepted=$accepted"
        if (BuildConfig.DEBUG) {
            Log.i(TAG, "$detail deviceId=${ClientIdentity.deviceId().take(4)}…")
        } else {
            Log.i(TAG, detail)
        }
    }

    private fun buildPayload(songId: Long, level: String): Map<String, String> {
        // 官方客户端 header 字段,声明 PC 端并携带随机 requestId,保证杜比等音质返回正常码率。
        // A1：body header 与 Cookie 里的身份同源。实测解锁只看 **Cookie**，body 这份对音质
        // 无用；但两处不一致会形成自相矛盾的客户端指纹（旧值 appver="" / deviceId="pyncm!"），
        // 因此一并填成同一组值。
        val config = JSONObject()
            .put("os", ClientIdentity.OS)
            .put("appver", ClientIdentity.APPVER)
            .put("osver", ClientIdentity.OSVER)
            .put("deviceId", ClientIdentity.deviceId())
            .put("requestId", (20_000_000..30_000_000).random().toString())

        val base = mutableMapOf(
            "ids" to JSONArray().put(songId).toString(),
            "level" to level,
            "header" to config.toString(),
        )
        // 杜比全景声必须以 mp4 容器输出(EAC3),其余音质用 FLAC。
        base["encodeType"] = if (level == "dolby") "mp4" else "flac"
        return base
    }
}
