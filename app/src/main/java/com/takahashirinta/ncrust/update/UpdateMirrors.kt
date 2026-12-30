/*
 * Arris —— 本 Fork 的修改部分，Copyright (c) 2026 yaxiaiyuting，GPLv3。
 */
package com.takahashirinta.ncrust.update

/**
 * 下载镜像（4.0.9）。
 *
 * ## 为什么要多源
 *
 * 官网直链走 Cloudflare，国内线路会**忽快忽慢**（同一个包 200KB/s 和 2MB/s 都可能）。
 * 这不是"某个源坏了"，而是单源单线路的固有波动。做法有两半：
 *  ① 分段下载时把不同段**分给不同镜像**（同时用满几条线路）；
 *  ② 某一段在某镜像上失败时，**换下一条镜像重试这一段**，而不是整批回落单流。
 *
 * ## 镜像从哪来
 *
 * - `site`：本站 `/get/` 直链（Cloudflare）
 * - `ghproxy`：GitHub Release 的公共反代（免费、无需备案，存活时间不定 ⇒ 只做备选）
 * - `gitee`：[GiteeMirror] 里配置的仓库附件地址（需实名建仓后填；国内直连最快）
 *
 * 所有镜像必须指向**同一个 asset**（同一版本、同一文件名），否则拼出来的包是坏的 ——
 * 分段校验会核对 `Content-Range` 的起止与总长，对不上立刻整批失败。
 */
internal object UpdateMirrors {

    /** GitHub Release 资产地址（未反代）。 */
    fun githubAsset(tag: String?, assetName: String?): String? {
        if (tag.isNullOrBlank() || assetName.isNullOrBlank()) return null
        return "https://github.com/yaxiaiyuting/Arris/releases/download/$tag/$assetName"
    }

    /** ghproxy 类公共反代：前缀 + 原始 GitHub 地址。非 CF 线路优先。 */
    private val GH_PROXIES = listOf(
        "https://github.chenc.dev/",
        "https://ghproxy.net/",
        "https://hub.glowp.xyz/",
        "https://ghproxy.monkeyray.net/",
        "https://gh-proxy.org/",
    )

    /**
     * Gitee 镜像（镜像 4.0.10 起启用）。
     *
     * 实测确认：Gitee 的 Release 附件直链是**可拼的** ——
     * `https://gitee.com/<owner>/<repo>/releases/download/<tag>/<file>`，
     * 与 GitHub 的形状一致（上传接口返回的 browser_download_url 就是这个）。
     * 所以只要 tag 与文件名对得上就能拼，不需要按 id 建表。
     *
     * 特殊文件名（或临时指到别的 tag）仍可用 [GITEE_ASSETS] 覆盖。
     */
    val GITEE_ASSETS: Map<String, String> = emptyMap()

    /** 仓库前缀；空串 = 未启用 Gitee 镜像。 */
    const val GITEE_BASE: String = "https://gitee.com/yaxiaiyuting/arris/releases/download"

    /**
     * 自建国内镜像（4.0.15）：家里那台 S6，公网只有 IPv6，nginx 直发 APK。
     *
     * 为什么要它：探针实测中国移动家宽到 `arris.de5.net` 被 CF 免费版路由到 **SEA（西雅图）**，
     * APK 只有 40~50 KB/s，而同一台机器直连国内 CDN 有 3.4 MB/s。这台镜像能把整条路绕开。
     *
     * 注意：**只对 IPv6 可达的用户有效**。没有 v6 的客户端连不上，探测会失败并自动跳过，
     * 所以把它放在 Gitee 之后、反代之前 —— 顺序即代价，失败一次约 2.5s 预算（探针侧有超时）。
     * 布局是扁平的：`https://mirror.arris.de5.net/<assetName>`（不带 tag）。
     */
    /**
     * 自建镜像**默认不进客户端的下载源列表**（`MIRROR_ENABLED = false`）。
     *
     * 原因：这台机器在家宽后面，运营商在杀 PCDN（持续上行 + 多连接 + 反复给不同 IP 发大文件）。
     * 一旦把它当所有用户的默认源，特征就和 PCDN 一模一样，轻则限速重则断网。
     * 服务端已经做了四道约束（单连接 512KB/s、单 IP 并发 2、只放行 Range 分片、
     * 日上行 1.5GB 预算到顶自动停），但**最有效的约束是不公开**。
     *
     * 想自己用时：把这里改成 true 重新打包，或在浏览器里直接用
     * `https://mirror.arris.de5.net/<资产名>`（只对 IPv6 可达）。
     */
    const val MIRROR_ENABLED: Boolean = false

    const val MIRROR_BASE: String = "https://mirror.arris.de5.net"

    fun mirrorAsset(assetName: String?): String? {
        if (!MIRROR_ENABLED) return null
        if (MIRROR_BASE.isBlank() || assetName.isNullOrBlank()) return null
        return "${MIRROR_BASE.trimEnd('/')}/$assetName"
    }

    fun giteeAsset(tag: String?, assetName: String?): String? {
        if (assetName.isNullOrBlank()) return null
        GITEE_ASSETS[assetName]?.let { return it }
        if (GITEE_BASE.isBlank()) return null
        val t = tag?.takeIf { it.isNotBlank() } ?: return null
        return "${GITEE_BASE.trimEnd('/')}/$t/$assetName"
    }

    /**
     * 组装下载源列表：本站 → Gitee（若配置）→ ghproxy 若干。
     *
     * 顺序有意义：本站是唯一"一定能拿到最新版"的源，排第一；
     * 反代排在最后，因为它们随时可能失效。
     */
    fun sources(
        siteUrl: String,
        tag: String?,
        assetName: String?,
    ): List<String> {
        val out = LinkedHashSet<String>()
        if (siteUrl.isNotBlank()) out += siteUrl
        giteeAsset(tag, assetName)?.let { out += it }
        mirrorAsset(assetName)?.let { out += it }
        githubAsset(tag, assetName)?.let { gh ->
            GH_PROXIES.forEach { prefix -> out += prefix + gh }
        }
        return out.toList()
    }
}
