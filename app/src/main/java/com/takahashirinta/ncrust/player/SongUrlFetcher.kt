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

import com.takahashirinta.ncrust.source.MusicSource
import android.media.MediaCodecList
import android.util.Log
import com.takahashirinta.ncrust.BuildConfig
import com.takahashirinta.ncrust.account.FreeTrialInfo
import com.takahashirinta.ncrust.account.FreeTrialPrivilege
import com.takahashirinta.ncrust.account.PlaybackItem
import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.auth.NeteaseSessionChangedException
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.network.ClientIdentity
import com.takahashirinta.ncrust.network.NetworkRouteHistory
import com.takahashirinta.ncrust.network.RetrofitClient
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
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
    val qualityAccess: QualityAccessEvidence? = null,
)

object SongUrlFetcher {
    private const val TAG = "SongUrlFetcher"
    private const val SONG_URL_PATH = "/eapi/song/enhance/player/url/v1"
    internal const val ENDPOINT_404 = "endpoint_404"
    private const val SONG_DETAIL_PATH = "/eapi/v3/song/detail"

    private val FLAC_TIERS = setOf("lossless", "hires", "jyeffect", "jymaster")
    private val fallbackByLevel = mapOf(
        "dolby" to listOf("dolby", "hires", "lossless", "exhigh", "higher", "standard"),
        "jymaster" to listOf("jymaster", "hires", "lossless", "exhigh", "higher", "standard"),
        "jyeffect" to listOf("jyeffect", "lossless", "exhigh", "higher", "standard"),
        "hires" to listOf("hires", "lossless", "exhigh", "higher", "standard"),
        "lossless" to listOf("lossless", "exhigh", "higher", "standard"),
        "exhigh" to listOf("exhigh", "higher", "standard"),
        "higher" to listOf("higher", "standard"),
        "standard" to listOf("standard"),
    )

    /** 设置和取链共用一次平台 FLAC 解码能力探测。 */
    val deviceSupportsFlac: Boolean = runCatching {
        MediaCodecList(MediaCodecList.REGULAR_CODECS).codecInfos.any { info ->
            !info.isEncoder && info.supportedTypes.any { it.equals("audio/flac", ignoreCase = true) }
        }
    }.getOrDefault(false)

    init {
        Log.i(TAG, "FLAC capability: platformDecoder=$deviceSupportsFlac")
    }

    /** [level] 是否属于必须依赖 FLAC 解码器的档位。 */
    fun isFlacTier(level: String): Boolean = level in FLAC_TIERS

    private data class LevelDenial(
        val session: Long,
        val firstSong: Long,
        val expiresAtMs: Long,
        val confirmed: Boolean = false,
    )

    /**
     * v4.1.10 · C2：能力探测（`/eapi/v3/song/detail`）的**等待**预算。
     *
     * 与 v4.1.9 的 `withTimeoutOrNull(1_200L)` **数值相同** —— 调用方的延迟没有变化，
     * 变的只是「超时之后要不要把已经发出的请求砍掉」：现在不砍（见 [awaitQualityCapability]）。
     */
    private const val CAPABILITY_BUDGET_MS = 1_200L

    private val deniedLevels = java.util.concurrent.ConcurrentHashMap<String, LevelDenial>()
    private const val DENIED_TTL_MS = 10 * 60_000L
    private fun sessionGeneration(): Long = CookieManager.snapshot().loginGeneration

    private fun sessionForLogin(generation: Long) = CookieManager.snapshot().also {
        if (it.loginGeneration != generation) throw NeteaseSessionChangedException("Netease login changed during playback resolution")
    }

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
    private val transportLock = Any()
    private var routeGeneration = 0L
    private var transportCooldownUntil = 0L
    private const val TRANSPORT_COOLDOWN_MS = 3_000L

    /** Reset transport backoff and DNS after a route or proxy change. */
    fun onNetworkRouteChanged() {
        synchronized(transportLock) {
            routeGeneration++
            transportCooldownUntil = 0L
            // Address-family preference and cooldown belong to the same default route.
            com.takahashirinta.ncrust.network.AddressPreference.clearFailoverState()
        }
        NetworkRouteHistory.reset()
        // v4.1.10 · C1：在飞登记同样属于上一张网 —— 新网的调用者不得 join 旧路由的结论。
        inFlightFetches.clear()
        com.takahashirinta.ncrust.network.DnsCache.clear()
    }

    /** The previous route cannot choose an address family or start a retry on the new one. */
    private fun recordTransportFailure(generation: Long, streamReset: Boolean, retried: Boolean): Boolean? =
        synchronized(transportLock) {
            if (generation != routeGeneration) return@synchronized null
            val preference = com.takahashirinta.ncrust.network.AddressPreference
            val preferIpv6 = if (streamReset) preference.isIpv6Preferred() else preference.onTransportFailure()
            if (retried) {
                preference.noteBothFamiliesFailed()
                transportCooldownUntil = preference.nowMs() + TRANSPORT_COOLDOWN_MS
            }
            preferIpv6
        }

    suspend fun fetch(songId: Long, level: String = "lossless"): SongUrlResult? =
        fetchOutcome(songId, level).result

    /** 预载和播放只共享同一登录代次、曲目和档位的请求。 */
    private data class FetchKey(val songId: Long, val level: String, val generation: Long)
    private data class CapabilityKey(val songId: Long, val generation: Long)

    private val inFlightFetches = InFlightCoalescer<FetchKey, ResolveOutcome>()

    /**
     * v4.1.10 · C2：能力探测**故意**跑在自己的 scope 上（不是发起方的 job）——
     * 请求一旦发出就不因为「等太久了」被砍掉，见 [awaitQualityCapability]。
     */
    private val capabilityScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val inFlightCapability = InFlightCoalescer<CapabilityKey, QualityCapability?>()

    /**
     * 同一次登录下，`(songId, level)` 的取链只发一次，其余调用等待同一份结果。
     *
     * 改动前：预载与正式播放各发一通 `/eapi/song/enhance/player/url/v1`（真机实测该接口
     * 对并发有阈值，超了用 `REFUSED_STREAM` 拒流）。改动后：第二路只 `await`。
     */
    internal suspend fun fetchOutcome(songId: Long, level: String): ResolveOutcome {
        val session = sessionGeneration()
        var leader = false
        val outcome = inFlightFetches.run(FetchKey(songId, level, session), onLeader = { leader = true }) {
            fetchOutcomeOnce(songId, level, session)
        }
        sessionForLogin(session)
        if (!leader) Log.i(TAG, "fetch joined in-flight songId=$songId level=$level — 未重复发送")
        return outcome
    }

    /** Transport failures stay with the call that observed them, including concurrent same-track reads. */
    private suspend fun fetchOutcomeOnce(songId: Long, level: String, session: Long): ResolveOutcome = withContext(Dispatchers.IO) {
        val startedAt = android.os.SystemClock.elapsedRealtime()
        // fetch timing：回来第一次取链如果卡，日志里能直接看到是哪一段耗的（毫秒）。
        Log.i(TAG, "fetch start songId=$songId level=$level sinceForeground=${com.takahashirinta.ncrust.network.AppForegroundTracker.sinceForegroundMs()}ms")
        try {
            fetchInner(songId, level, session)
        } finally {
            Log.i(TAG, "fetch end songId=$songId elapsed=${android.os.SystemClock.elapsedRealtime() - startedAt}ms")
        }
    }

    private suspend fun fetchInner(songId: Long, level: String, session: Long): ResolveOutcome {
        sessionForLogin(session)
        com.takahashirinta.ncrust.auth.NeteaseTokenRefresher.scheduleIfNeeded()
        val requestRoute = synchronized(transportLock) {
            routeGeneration.takeUnless { System.nanoTime() / 1_000_000L < transportCooldownUntil }
        }
        if (requestRoute == null) {
            // 刚被服务端拒过流：直接按网络失败处理，别再去敲同一扇门。
            Log.w(TAG, "transport cooldown active songId=$songId — failing fast")
            return ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
        }
        val fallbackLevels = fallbackByLevel[level] ?: listOf(level, "lossless", "exhigh", "higher", "standard")
        // 门控之后真正会发出去的第一档（判定 capped 用它，不用用户偏好档位）。
        val requestedLevel = fallbackLevels.firstOrNull { it !in FLAC_TIERS || deviceSupportsFlac }
            ?: level

        // 一次"档位尝试"：成功返回结果，档位不可用返回 null，连接层失败抛 IOException。
        // 拆成函数是为了让"传输失败"和"档位不可用"走两条不同的路 —— 以前它们被同一个
        // catch 吞掉，于是连接一断就会把整条阶梯跑完，把 1 次故障放大成 6 次请求。
        val observed = mutableMapOf<String, QualityStatus>()
        var track404 = false
        suspend fun attempt(tryLevel: String): ResolveOutcome? {
            val payload = buildPayload(songId, tryLevel)
            // A1：服务端按 **Cookie 里的客户端身份** 判定音质上限。只带 MUSIC_U/__csrf 时，
            // 请求 hires 会被静默封顶成 lossless（code 仍是 200）；追加 os/appver 后同一请求
            // 才真正返回 hires。实测见仓库外 tools/probe-quality.py。
            val response = com.takahashirinta.ncrust.auth.NeteaseSessionRequests.read {
                val current = sessionForLogin(session)
                RetrofitClient.eapiPostCancellable(
                    SONG_URL_PATH, payload, useInterface = true,
                    extraCookie = ClientIdentity.extraCookieFor(current.cookie),
                    pinnedSession = current,
                )
            }
            val body = response.use { if (it.code == 404) "" else it.body?.string().orEmpty() }
            // 不再打印响应体：里面带签名的 URL 不该进 logcat（移植 981e9b3）。
            Log.d(TAG, "eapi response level=$tryLevel len=${body.length}")
            val json = body.takeIf { it.isNotBlank() }?.let { JSONObject(it) }
            val obj = json?.optJSONArray("data")?.optJSONObject(0)
            // An HTTP or envelope 404 without a track is independent of quality.
            // Don't exhaust the ladder or count it against this account's entitlement.
            if (obj == null && (response.code == 404 || json?.optInt("code") == 404)) {
                Log.w(TAG, "url/v1 endpoint_404 http=${response.code} level=$tryLevel")
                return ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, MusicSource.NETEASE, 404, ENDPOINT_404)
            }
            if (obj == null) return null
            val item = parseItem(obj)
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
                if (item.code == 404) {
                    track404 = true
                    Log.i(TAG, "url/v1 track_404 level=$tryLevel")
                }
                if (item.code == 403) {
                    observed[tryLevel] = QualityStatus.NO_ENTITLEMENT
                    noteLevelRejected(tryLevel, songId, session)
                }
                return null
            }
            logAttempt(tryLevel, actualLevel, br, type, code, accepted = true)
            // A3：只有"实际文件可能低于请求档位"时才多问一次该曲的档位上限 ——
            // 用来把「账号无权限」和「该曲根本没这个档位」分开。平时不加这次往返。
            // v4.1.10 · C2：**超时只结束「等」，不取消已发出的连接**。
            // 旧实现是 `withTimeoutOrNull(1200) { fetchQualityCapability(...) }` —— 超时会把
            // 在飞的 `/eapi/v3/song/detail` 一起砍掉，服务端看到的就是 `RST_STREAM(CANCEL)`；
            // 而这份能力数据随后还会被用（它进 `qualityCapabilityCache`）。所以：调用方的等待
            // 预算仍是 1.2s（延迟不变），请求本身跑在自己的 scope 上，晚到的结果直接进缓存。
            val capability = if (QualityAssessment.needsSongCapability(level, br, type)) {
                awaitQualityCapability(songId, session, CAPABILITY_BUDGET_MS)
            } else null
            val qualityAccess = if (capability?.playableLevel != null || observed.isNotEmpty()) {
                QualityAccessEvidence(session, capability?.playableLevel, observed.toMap())
            } else null
            // v1.6.0 · D1：给播放 URL 挂上离线缓存的 key（query 参数是装饰，
            // CDN 只认路径里的签名，实测删改 query 仍 206）。挂上之后 CacheDataSource
            // 才能把「同一首歌 + 同一档位」的所有轮换 URL 认成同一份缓存。
            return ResolveOutcome.ok(SongUrlResult(
                OfflineKeys.withContentKey(url, songId, actualLevel, com.takahashirinta.ncrust.cache.OfflineContent.from(item)),
                actualLevel, br, type, capability?.songMaxLevel,
                playbackItem = item,
                requestedLevel = requestedLevel,
                qualityAccess = qualityAccess,
            ))
        }

        var retriedTransport = false
        val firstDenied = fallbackLevels.indexOfFirst { levelDenied(it, session) }
        val effectiveLevels = if (firstDenied < 0) fallbackLevels else {
            val allowed = ArrayList<String>(fallbackLevels.size - 1)
            for (index in 0 until firstDenied) allowed.add(fallbackLevels[index])
            for (index in firstDenied + 1 until fallbackLevels.size) {
                val tier = fallbackLevels[index]
                if (!levelDenied(tier, session)) allowed.add(tier)
            }
            allowed.ifEmpty { fallbackLevels }
        }
        if (effectiveLevels.size != fallbackLevels.size) {
            Log.i(TAG, "level ladder skip denied: ${fallbackLevels} -> $effectiveLevels (songId=$songId)")
        }
        for (tryLevel in effectiveLevels) {
            // 设备解不了 FLAC 时,flac 档位取来也是无声,直接跳到 mp3 档。
            if (tryLevel in FLAC_TIERS && !deviceSupportsFlac) continue
            // 用户已经切到别的歌：上一首的降级阶梯必须立刻停下，否则每次点"下一首"
            // 都会把这一整条阶梯跑完（实测 6 次点击 = 36 个并发请求，直接把服务端打成拒流）。
            currentCoroutineContext().ensureActive()
            while (true) {
                try {
                    val attemptStarted = android.os.SystemClock.elapsedRealtime()
                    val hit = attempt(tryLevel)
                    val attemptMs = android.os.SystemClock.elapsedRealtime() - attemptStarted
                    if (hit != null) {
                        if (!hit.isOk) return hit
                        Log.i(TAG, "level=$tryLevel ok in ${attemptMs}ms songId=$songId")
                        noteLevelAccepted(tryLevel, session)
                        return hit
                    }
                    Log.i(TAG, "level=$tryLevel rejected in ${attemptMs}ms songId=$songId — next tier")
                    break // A business rejection may still permit a lower tier.
                } catch (e: kotlinx.coroutines.CancellationException) {
                    throw e
                } catch (e: NeteaseSessionChangedException) {
                    throw e // A different account must not be retried as a broken connection.
                } catch (e: java.io.IOException) {
                    sessionForLogin(session)
                    // v4.1.9：连接层失败先做两件事 —— ① 留证据（host / 解析地址 / 地址族 /
                    // 异常 message，HttpTimingListener 另外给出 dns/conn/tls 分段）；
                    // ② 换地址族重试。实测同一域名的 A 记录 TCP 8/8 超时、AAAA 的 443
                    // 建连成功，而 IPv4-only 的解析策略把客户端钉死在死地址上。
                    //
                    // v4.1.10 · C3：**流级复位不算地址族的错**。`stream was reset: REFUSED_STREAM`
                    // / `CANCEL` 是这个流被对端拒了，网络与地址族都是好的；把它当建连失败去
                    // 切地址族，只会给自己加 3 分钟的错偏置。这类失败仍然走同一套「换连接重试
                    // 一次」（下面照样 evict + 清 DNS 缓存），只是不动地址族、不判 NETWORK。
                    val streamReset = com.takahashirinta.ncrust.network.StreamResetMemo.isStreamReset(e)
                    val preferIpv6 = recordTransportFailure(requestRoute, streamReset, retriedTransport)
                        ?: return ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
                    if (retriedTransport) {
                        Log.w(TAG, "transport retry exhausted songId=$songId level=$tryLevel", e)
                        com.takahashirinta.ncrust.network.NetworkDiagnostics.logFailure(
                            SONG_URL_PATH, RetrofitClient.eapiHost, e,
                            "level=$tryLevel preferIpv6=$preferIpv6 retry=exhausted",
                        )
                        return ResolveOutcome.failed(ResolveFailureKind.NETWORK, MusicSource.NETEASE)
                    }
                    retriedTransport = true
                    Log.w(
                        TAG,
                        "transport failure level=$tryLevel, retrying once " +
                            "(streamReset=$streamReset fam=${if (preferIpv6) "ipv6-preferred" else "ipv4-only"})",
                        e,
                    )
                    com.takahashirinta.ncrust.network.NetworkDiagnostics.logFailure(
                        SONG_URL_PATH, RetrofitClient.eapiHost, e,
                        "level=$tryLevel preferIpv6=$preferIpv6 streamReset=$streamReset",
                    )
                    // 连接池 + DNS 缓存一起清：代理开关会让同一域名的解析结果在
                    // fake-ip 与真实 IP 之间切换，只清连接池仍会连到旧地址。
                    RetrofitClient.evictIdleConnections()
                    com.takahashirinta.ncrust.network.DnsCache.clear()
                    currentCoroutineContext().ensureActive()
                } catch (e: Exception) {
                    Log.w(TAG, "fetch failed for level=$tryLevel", e)
                    break
                }
            }
        }

        Log.e(TAG, "no playable url for songId=$songId at any level")
        if (track404) return ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, MusicSource.NETEASE, 404, "track_404")
        return ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, MusicSource.NETEASE)
    }

    private data class QualityCapability(
        val session: Long,
        val songMaxLevel: String?,
        val playableLevel: String?,
    )

    private val qualityCapabilityCache = java.util.concurrent.ConcurrentHashMap<Long, QualityCapability>()

    /**
     * v4.1.10 · C2：在 [budgetMs] 内等一份能力数据；**超时不取消已经发出的请求**。
     *
     * 选「不取消」而不是「把超时放宽到调用预算」的理由：
     * ① 放宽超时等于让取链多等最多 8 秒，用户看到的「点了没反应」会变长 —— 与 v4.1.9
     *    修掉的问题相反；② 这份数据是有价值的（进 `qualityCapabilityCache`，下次免往返），
     * 砍掉它反而更浪费；③ 并发同 key 走 [inFlightCapability] 合并，两首歌不会各发一份。
     * 代价：进程在请求返回前被杀时那通请求白跑（上限 8 秒，且只在需要判降级的曲目上发）。
     */
    private suspend fun awaitQualityCapability(songId: Long, session: Long, budgetMs: Long): QualityCapability? {
        qualityCapabilityCache[songId]?.takeIf { it.session == session }?.let { return it }
        val pending = capabilityScope.async {
            inFlightCapability.run(CapabilityKey(songId, session)) { fetchQualityCapability(songId, session) }
        }
        return withTimeoutOrNull(budgetMs) { pending.await() }
    }

    /**
     * maxBrLevel describes the catalog; plLevel describes playback for this login.
     *
     * v4.1.10 · A：真机抓到过 `path=/eapi/v3/song/detail … reused=true … stream was reset: CANCEL`
     * —— 复用连接上的流级复位。这条请求是「可选增强数据」，但一次复位就丢掉它太亏，
     * 所以按 [ReusedConnectionRetry] 的决策**换一条新连接重试一次**（先 evict，再发）。
     */
    private suspend fun fetchQualityCapability(songId: Long, session: Long): QualityCapability? {
        qualityCapabilityCache[songId]?.takeIf { it.session == session }?.let { return it }
        return try {
            fetchQualityCapabilityOnce(songId, session)
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        } catch (e: java.io.IOException) {
            // 复位 ⇒ 换连接重试一次（evict 掉那条已经出过问题的复用连接）。
            if (!ReusedConnectionRetry.shouldRetryOnFreshConnection(e, reused = null, alreadyRetried = false)) {
                Log.w(TAG, "song capability fetch failed for songId=$songId", e)
                return null
            }
            Log.i(TAG, "song capability stream reset for songId=$songId — retrying on a fresh connection")
            RetrofitClient.evictIdleConnections()
            try {
                fetchQualityCapabilityOnce(songId, session)
            } catch (e2: kotlinx.coroutines.CancellationException) {
                throw e2
            } catch (e2: Exception) {
                Log.w(TAG, "song capability fetch failed for songId=$songId", e2)
                null
            }
        } catch (e: Exception) {
            Log.w(TAG, "song capability fetch failed for songId=$songId", e)
            null
        }
    }

    private suspend fun fetchQualityCapabilityOnce(songId: Long, session: Long): QualityCapability? {
        return try {
            val payload = mapOf("c" to JSONArray().put(JSONObject().put("id", songId)).toString())
            val current = sessionForLogin(session)
            val response = RetrofitClient.eapiPostCancellable(
                SONG_DETAIL_PATH,
                payload,
                extraCookie = ClientIdentity.extraCookieFor(current.cookie),
                pinnedSession = current,
            )
            val detail = response.body?.string()?.let { JSONObject(it).optJSONArray("privileges") }
                ?.optJSONObject(0) ?: return null
            if (detail.optLong("id", songId) != songId || sessionGeneration() != session) return null
            val cap = QualityCapability(
                session,
                detail.optString("maxBrLevel", "").takeIf { it.isNotBlank() },
                detail.optString("plLevel", "").takeIf { it.isNotBlank() },
            )
            if (cap.songMaxLevel != null || cap.playableLevel != null) {
                if (qualityCapabilityCache.size > 256) qualityCapabilityCache.clear()
                qualityCapabilityCache[songId] = cap
            }
            cap
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        }
    }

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
