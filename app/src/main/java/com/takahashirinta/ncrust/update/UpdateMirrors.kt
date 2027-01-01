/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.update

/**
 * Keep the feed URL intact. Derive alternative URLs only from a validated release
 * tag and file name, never from a redirect, query string or stored resume URL.
 */
internal data class UpdateMirrors(val sources: List<String>, val gitee: String?) {
    companion object {
        fun forAsset(info: UpdateInfo): UpdateMirrors {
            val primary = UpdateMirrors(listOf(info.assetUrl), null)
            val tag = info.releaseTag ?: return primary
            val asset = ForkRelease.parseAsset(info.assetName) ?: return primary
            if (info.assetName != info.assetName.trim() || tag != tag.trim() ||
                asset.version != info.version || asset.variant != ForkRelease.VARIANT_RELEASE ||
                info.version.major != 3 || info.version.minor != 7 ||
                (tag != "lts-3.7" && ForkRelease.parseTag(tag) != info.version)
            ) return primary

            val path = "releases/download/$tag/${info.assetName}"
            val gitee = "https://gitee.com/yaxiaiyuting/arris/$path"
            val github = "https://github.com/${ForkRelease.REPO}/$path"
            return UpdateMirrors(listOf(info.assetUrl, gitee, github).distinct(), gitee)
        }
    }

    /** Never interleave bytes from different representations, even at equal length. */
    fun segments(ranked: List<SegmentedDownload.Probe>): List<SegmentedDownload.Probe> {
        val best = ranked.firstOrNull() ?: return emptyList()
        if (gitee != null && best.rateBps < 150 * 1024L) return emptyList()
        return ranked.filter { it.total == best.total && it.etag == best.etag }.take(2)
    }

    fun fallback(ranked: List<SegmentedDownload.Probe>, resumeUrl: String?): List<String> =
        buildSet {
            // Do not discard a resumable prefix just because Gitee is normally first.
            if (resumeUrl != null && resumeUrl in sources) add(resumeUrl)
            if (gitee != null) add(gitee)
            ranked.forEach { add(it.url) }
            addAll(sources)
        }.toList()
}
