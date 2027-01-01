/*
 * Ncrust —— ncm 第三方客户端
 * 本文件属于本 Fork（Arris）的修改部分，Copyright (c) 2026 yaxiaiyuting，GPLv3。
 */

package com.takahashirinta.ncrust.network

import java.util.concurrent.ConcurrentHashMap

/** Learn only peer stream resets. R8 can rename OkHttp's internal exception classes. */
internal object StreamResetMemo {

    /** 见过一次复位之后，对这个 host 优先走 HTTP/1.1 的时长。 */
    const val TTL_MS = 5 * 60_000L

    /** 表上限：本应用的活跃 host 不超过 6 个，16 已经足够且不会长。 */
    private const val MAX_HOSTS = 16

    private val seen = ConcurrentHashMap<String, Long>()

    /**
     * 这条异常是不是「流级复位」（`REFUSED_STREAM` / `CANCEL` / `INTERNAL_ERROR` …）。
     *
     * 只看 message：OkHttp 的 `StreamResetException` 在 release 里被 R8 改名
     * （实测日志里 `failed=C`），**类名不可依赖**；`stream was reset: <CODE>` 是稳定文案。
     * 同理 `REFUSED_STREAM` 也可能以裸文案出现（旧实现里就是这么判的）。
     */
    fun isStreamReset(e: Throwable?): Boolean {
        val message = e?.message ?: return false
        if (message.startsWith("stream was reset:", ignoreCase = true)) return true
        return message.contains("REFUSED_STREAM") || message.contains("stream was reset")
    }

    /** 记录一次复位；同一 host 只保留最近一次的时间戳。 */
    fun record(host: String, nowMs: Long) {
        if (host.isEmpty()) return
        if (seen.size >= MAX_HOSTS && !seen.containsKey(host)) seen.clear()
        seen[host] = nowMs
    }

    /** 这个 host 现在是否应该直接用 HTTP/1.1。 */
    fun prefersHttp1(host: String, nowMs: Long): Boolean {
        val at = seen[host] ?: return false
        if (nowMs - at !in 0..TTL_MS) {
            seen.remove(host, at)
            return false
        }
        return true
    }

    fun clear() {
        seen.clear()
    }

    /** 单测 / 日志用：当前有记忆的 host 数。 */
    internal fun size(): Int = seen.size
}
