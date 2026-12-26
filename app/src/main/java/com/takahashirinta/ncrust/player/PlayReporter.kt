//! 播放行为上报（听歌打卡）。
//!
//! 通道：`POST https://clientlog.music.163.com/eapi/feedback/weblog`，**eapi 加密 + os=osx 身份**。
//! 旧通道（明文表单打 clientlogusf）整套删掉了：2026 年社区对照实验
//! （NeteaseCloudMusicApiEnhanced/api-enhanced#167，维护者已据此在 4.35.2 修复）实测
//! weapi / eapi(interface) / clientlogusf 三条都回 `code 200` 却**被服务端静默丢弃、不入账**，
//! 只有这一组合真正进「最近播放 / 听歌排行 / 每日推荐」。
//!
//! 每首歌发两条（缺一不可，字段依据参考实现 module/scrobble.js，协议见 spec/api/endpoints.md）：
//!   startplay → 进「最近播放」；play → 涨「听歌排行」。业务字段只有一个 `logs`（JSON 文本）。
//!
//! ## 跨音源闸门（Arris 保留）
//!
//! 这是播放上报的**唯一出口**：QQ / B 站的合成 id 绝不能发到 ncm 的日志域。
//! 判据与计数都在 [ReportGate] / [ReportGateStats]，本文件只负责「放行之后怎么发」。
//!
//! ⚠️ 验证边界：本文件与单测锁的是**请求形态**（URL / 身份 / 字段与顺序）；「服务端是否真的入账」
//! 只能由账号主人在官方 App 里核对 —— 匿名或无效 cookie 的探针拿到的 200 恰恰是旧通道那种「假成功」。

package com.takahashirinta.ncrust.player

import android.util.Log
import com.google.gson.GsonBuilder
import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.auth.NeteaseSessionSnapshot
import com.takahashirinta.ncrust.network.RetrofitClient
import com.google.gson.JsonParser
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.RejectedExecutionException
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit

object PlayReporter {
    private const val TAG = "PlayReporter"

    // Serialize start and completion even across a gapless transition. Never wait on the
    // player thread, retain a backlog on disk, or replay a potentially accepted request.
    private val sender = ThreadPoolExecutor(0, 1, 15L, TimeUnit.SECONDS,
        ArrayBlockingQueue(32), java.util.concurrent.ThreadFactory { task ->
            Thread(task, "arris-play-report").apply { isDaemon = true }
        })

    /** 业务路径按 `/api/…` 形态书写（请求走 `/eapi/…`，签名用这个）。 */
    const val WEBLOG_PATH = "/api/feedback/weblog"

    /** 判定"听完"的实际收听时长比例。 */
    private const val COMPLETION_THRESHOLD = 0.8f

    // Gson 默认会把 HTML 字符转义（`id=` 会变成 `id\u003d`）。参考实现用 JSON.stringify，
    // 不做这种转义 —— 要的是与它逐字符同形的请求体，所以关掉。
    // 用 Gson 而不是 org.json 的另一个原因：org.json 在本地 JVM 单测里是空桩，
    // 换成它就没法在不上设备的情况下断言字段与顺序。
    private val gson = GsonBuilder().disableHtmlEscaping().create()

    /**
     * 「开始播放」那一条的 `logs` 文本（进「最近播放」）。
     *
     * @param sourceId 歌曲来源的歌单 / 专辑 id，**不知道就给空串**（`content` 即 `id=`），不要编。
     */
    fun startplayLogs(songId: Long, sourceId: String = ""): String =
        encode(
            "startplay",
            linkedMapOf(
                "id" to songId,
                "type" to "song",
                "mainsite" to "1",
                "mainsiteWeb" to "1",
                "content" to "id=$sourceId",
            )
        )

    /**
     * 「听完」那一条的 `logs` 文本（涨「听歌排行」）。
     *
     * @param playedMs 实际播放毫秒数；参考实现与服务端要的 `time` 是**秒**，这里换算
     *   （旧通道发的是毫秒，是这次随通道一起纠正的点）。
     * @param isWifi 是否 Wi-Fi：`wifi` 记 0（0 = Wi-Fi，1 = 计费网络）。
     */
    fun playLogs(
        songId: Long,
        playedMs: Long,
        sourceId: String = "",
        isWifi: Boolean = false,
    ): String =
        encode(
            "play",
            linkedMapOf(
                "download" to 0,
                "end" to "playend",
                "id" to songId,
                "sourceId" to sourceId,
                "time" to playedMs / 1000,
                "type" to "song",
                "wifi" to if (isWifi) 0 else 1,
                "source" to "list",
                "mainsite" to "1",
                "mainsiteWeb" to "1",
                "content" to "id=$sourceId",
            )
        )

    /** Return the login generation only if an authenticated start was queued. */
    internal fun reportStart(songId: Long): Long? = send(songId, startplayLogs(songId))

    internal fun reportPlay(songId: Long, playedMs: Long, generation: Long, isWifi: Boolean) {
        if (playedMs < 1_000L) return
        send(songId, playLogs(songId, playedMs, isWifi = isWifi), generation)
    }

    /** 是否已达到"听完"阈值。 */
    fun reachedCompletion(playedMs: Long, durationMs: Long): Boolean {
        return durationMs > 0 && playedMs.toFloat() / durationMs.toFloat() >= COMPLETION_THRESHOLD
    }

    /**
     * 日志数组的 JSON 文本。`action` 在前、`json` 在后，`json` 内部按传入顺序写 ——
     * 顺序与参考实现一致，单测直接逐字符比对。
     */
    private fun encode(action: String, fields: Map<String, Any>): String =
        gson.toJson(listOf(linkedMapOf("action" to action, "json" to fields)))

    // Bind both messages to the login generation that owned the playback start.
    // A same-account credential renewal is fine. Never send an old event to a new user.
    private fun send(songId: Long, logs: String, expectedGeneration: Long? = null): Long? {
        if (ReportGate.blockReason(ReportGate.Target.NETEASE_WEBLOG, songId) != null) {
            ReportGateStats.counter.onBlocked(ReportGate.Target.NETEASE_WEBLOG, songId)
            return null
        }
        val session = CookieManager.snapshot()
        val generation = session.loginGeneration
        if (!session.hasCredential || (expectedGeneration != null && generation != expectedGeneration)) return null
        return try {
            sender.execute {
                val live = CookieManager.snapshot()
                if (live.loginGeneration == generation) dispatchReport(live, logs)
            }
            generation
        } catch (_: RejectedExecutionException) {
            Log.w(TAG, "Report queue full, skipping event")
            null
        }
    }

    /** A server acknowledgement is not proof of an increment in account statistics. */
    internal fun acknowledged(httpCode: Int, response: String): Boolean =
        httpCode in 200..299 && runCatching {
            val code = JsonParser.parseString(response).asJsonObject.get("code").asJsonPrimitive
            (code.isNumber || code.isString) && code.asString == "200"
        }.getOrDefault(false)

    /** Also checked by the HTTP client just before submission. */
    internal fun dispatchReport(pinned: NeteaseSessionSnapshot, logs: String): Boolean {
        // 排队期间换号/登出：这条记录属于上一个账号，一个字节都不该发。
        // 判据用登录代次而不是 cookie 字节 —— 同账号续期只换票，仍然算同一个账号。
        val live = CookieManager.snapshot()
        if (!live.hasCredential || live.loginGeneration != pinned.loginGeneration) {
            Log.i(TAG, "scrobble dropped: session changed before send bytes=${logs.length}")
            return false
        }
        return try {
            ReportGateStats.counter.onReported()
            RetrofitClient.eapiPostOsx(
                WEBLOG_PATH,
                linkedMapOf<String, Any>("logs" to logs),
                // 凭据用这里的快照，不让传输层再读一次当前账号；续期后取到的是同一账号的新票。
                pinnedCookie = live.cookie ?: pinned.cookie,
                pinnedGeneration = pinned.loginGeneration,
            ).use { response ->
                val ok = acknowledged(response.code, response.peekBody(16_384).string())
                if (!ok) Log.w(TAG, "Playback report unconfirmed (HTTP ${response.code})")
                ok
            }
        } catch (e: Exception) {
            Log.w(TAG, "Playback report failed (${e.javaClass.simpleName})")
            false
        }
    }
}
