/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.player

import android.content.Context
import android.os.SystemClock
import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import com.takahashirinta.ncrust.cache.CachedSeek
import com.takahashirinta.ncrust.cache.OfflineContent
import com.takahashirinta.ncrust.cache.OfflineUrlStore
import com.takahashirinta.ncrust.cache.offlineContent
import com.takahashirinta.ncrust.network.BoundedParallel
import com.takahashirinta.ncrust.network.NetworkAvailability
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.source.MusicSource
import com.takahashirinta.ncrust.source.SourceIds
import com.takahashirinta.ncrust.source.SourceRouter
import com.takahashirinta.ncrust.source.TrackKey
import com.takahashirinta.ncrust.source.isResolvable
import com.takahashirinta.ncrust.source.playbackAccountRevision
import com.takahashirinta.ncrust.source.playbackAccountRevisions
import com.takahashirinta.ncrust.source.recoverPayload
import com.takahashirinta.ncrust.source.songRefOf
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.merge
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

internal const val BROWSE_LOOKUP_BUDGET_MS = 15_000L

internal data class BrowseBatch(val items: List<IndexedValue<MediaItem>>, val blockedPreviews: Set<Int>)

internal data class BrowseMediaDetails(
    val track: TrackKey,
    val content: OfflineContent?,
    val account: Long,
    val catalogMetadata: MediaMetadata,
)

internal val MediaItem.browseDetails: BrowseMediaDetails?
    get() = localConfiguration?.tag as? BrowseMediaDetails

internal fun MediaItem.LocalConfiguration.offlineContent(context: Context): OfflineContent? =
    (tag as? BrowseMediaDetails)?.content ?: (tag as? OfflineContent) ?: OfflineUrlStore.contentForUrl(context, uri.toString())

internal fun MediaItem.LocalConfiguration.canReuseBrowseLink(context: Context, playPreviews: Boolean): Boolean {
    val details = tag as? BrowseMediaDetails
    if (details != null && details.account != details.track.source.playbackAccountRevision()) return false
    return playPreviews || offlineContent(context)?.kind != OfflineContent.TRIAL
}

internal suspend fun <T : Any> resolveWithCurrentAccounts(
    sources: Set<MusicSource>, deadline: Long, ownsRequest: () -> Boolean, lookup: suspend (Long) -> T,
): T? {
    while (ownsRequest()) {
        val budget = deadline - SystemClock.elapsedRealtime()
        if (budget <= 0L) break
        val accounts = sources.associateWith { it.playbackAccountRevision() }
        if (accounts.isEmpty()) return lookup(budget)
        val result = resolveUntilInvalidated({
            accounts.map { (source, account) -> source.playbackAccountRevisions().filter { it != account } }.merge().first()
        }) { lookup(budget) }
        if (result != null && accounts.all { (source, account) -> source.playbackAccountRevision() == account }) return result
    }
    return null
}

/** Resolves playlist items without owning the Media3 timeline or transport commands. */
@android.annotation.SuppressLint("UnsafeOptInUsageError")
internal class ControllerMediaResolver(
    private val context: Context,
    private val quality: () -> String,
    private val allowPreviews: () -> Boolean,
) {
    private data class BrowseResolution(val track: TrackKey, val link: SongUrlResult)

    suspend fun resolveSupplement(
        mediaItems: List<MediaItem>, ownsRequest: () -> Boolean, references: List<SongItem>?, preferredIndex: Int, deadline: Long,
        parallelism: Int = BoundedParallel.DEFAULT_MAX_CONCURRENCY,
        seek: CachedSeek? = null,
    ): BrowseBatch {
        val sources = mediaItems.mapNotNull { item ->
            item.browseDetails?.track?.source ?: SourceIds.parseMediaId(item.mediaId)?.first
        }.toSet()
        return resolveWithCurrentAccounts(sources, deadline, ownsRequest) { budget ->
            resolve(
                mediaItems, ownsRequest, references, preferredIndex, budget,
                parallel = true, parallelism = parallelism, seek = seek,
            )
        } ?: BrowseBatch(emptyList(), emptySet())
    }

    suspend fun resolve(
        mediaItems: List<MediaItem>,
        ownsRequest: () -> Boolean,
        references: List<SongItem>? = null,
        preferredIndex: Int = C.INDEX_UNSET,
        lookupBudgetMs: Long = BROWSE_LOOKUP_BUDGET_MS,
        parallel: Boolean = false,
        parallelism: Int = BoundedParallel.DEFAULT_MAX_CONCURRENCY,
        seek: CachedSeek? = null,
    ): BrowseBatch {
        val accounts = MusicSource.entries.associateWith { it.playbackAccountRevision() }
        val resolved = arrayOfNulls<BrowseResolution>(mediaItems.size)
        val completed = BooleanArray(mediaItems.size)
        val order: Iterable<Int> = if (preferredIndex in 1 until mediaItems.size) {
            (preferredIndex until mediaItems.size) + (preferredIndex - 1 downTo 0)
        } else mediaItems.indices
        suspend fun lookup(index: Int, cacheOnly: Boolean = false) {
            if (!ownsRequest()) return
            resolved[index] = try {
                val initialSeek = seek.takeIf { index == preferredIndex.coerceAtLeast(0) }
                resolveBrowseItem(mediaItems[index], accounts, references?.getOrNull(index), cacheOnly, initialSeek)
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                null
            }
            completed[index] = true
        }
        // Keep links resolved before the lookup budget expires, in the original playlist order.
        val timedOut = withTimeoutOrNull(lookupBudgetMs) {
            if (parallel && mediaItems.size > 1) {
                BoundedParallel.runAll(order.map { index -> suspend { lookup(index) } }, limit = parallelism)
            } else {
                for (index in order) lookup(index)
            }
        } == null
        currentCoroutineContext().ensureActive()
        // The network deadline can interrupt an item before it reaches its local fallback.
        if (timedOut) {
            for (index in order) {
                if (!completed[index]) lookup(index, cacheOnly = true)
            }
        }
        if (!ownsRequest()) return BrowseBatch(emptyList(), emptySet())
        val playPreviews = allowPreviews()
        val blockedPreviews = mutableSetOf<Int>()
        // A later item can suspend long enough for a login change. Publish as a batch.
        val playable = mediaItems.mapIndexedNotNull { index, item ->
            item.localConfiguration?.let { configured ->
                if (!configured.canReuseBrowseLink(context, playPreviews)) return@mapIndexedNotNull null
                return@mapIndexedNotNull IndexedValue(index, item)
            }
            val resolution = resolved[index] ?: return@mapIndexedNotNull null
            val source = resolution.track.source
            val account = accounts.getValue(source)
            if (source.playbackAccountRevision() != account) {
                return@mapIndexedNotNull null
            }
            val content = resolution.link.offlineContent()
            if (!playPreviews && content.kind == OfflineContent.TRIAL) {
                blockedPreviews.add(index)
                return@mapIndexedNotNull null
            }
            runCatching { applyBrowseResolution(item, resolution, content, account) }.getOrNull()?.let {
                IndexedValue(index, it)
            }
        }
        return BrowseBatch(playable, blockedPreviews)
    }

    /** 车机点播：把 song:<id> 解析成当前音质档的可播放 URL。 */
    private suspend fun resolveBrowseItem(
        item: MediaItem,
        accounts: Map<MusicSource, Long>,
        reference: SongItem?,
        cacheOnly: Boolean,
        seek: CachedSeek?,
    ): BrowseResolution? {
        if (item.localConfiguration != null) return null
        val (source, songId) = SourceIds.parseMediaId(item.mediaId) ?: return null
        val account = accounts.getValue(source)
        if (source.playbackAccountRevision() != account) return null
        val level = quality()
        val cached = if (cacheOnly) recallLocalPlayback(songId, level, seek) ?: return null else null
        // 浏览项只有身份，补全 QQ 取链需要的 songmid 和 media_mid。
        val ref = reference?.takeIf { TrackKey.ofSong(it) == TrackKey(source, songId) && it.isResolvable }
            ?: withContext(Dispatchers.IO) { recoverPayload(context, source, songId) }
            ?: songRefOf(source, songId)
        if (cached != null) return BrowseResolution(TrackKey.ofSong(ref), cached)
        val online = NetworkAvailability.isOnline(context)
        if (reference == null && !online) {
            recallLocalPlayback(songId, level, seek)?.let { return BrowseResolution(TrackKey.ofSong(ref), it) }
        }
        if (source.playbackAccountRevision() != account) return null
        val link = if (reference == null && !online) SourceRouter.resolveUrl(ref, level)
            else resolveWithCacheFallback(ref, source, level, online, seek)
        if (link == null) return null
        return BrowseResolution(TrackKey.ofSong(ref), link)
    }

    private suspend fun resolveWithCacheFallback(
        song: SongItem, source: MusicSource, level: String, online: Boolean, seek: CachedSeek?,
    ): SongUrlResult? = resolveOfflineFirst(
        online = online,
        source = source,
        offline = { recallLocalPlayback(song.id, level, seek) },
        preferredFile = { allowPreviews() || it.offlineContent().kind != OfflineContent.TRIAL },
        network = {
            SourceRouter.resolveUrl(song, level)?.let(ResolveOutcome::ok)
                ?: ResolveOutcome.failed(ResolveFailureKind.UNKNOWN, source)
        },
    ).result

    private suspend fun recallLocalPlayback(songId: Long, level: String, seek: CachedSeek?): SongUrlResult? =
        withContext(Dispatchers.IO) {
            OfflineUrlStore.recallPlaybackResult(
                context, songId, level, preferNonPreview = !allowPreviews(), seek = seek,
            )
        }

    private fun applyBrowseResolution(
        item: MediaItem,
        resolution: BrowseResolution,
        content: OfflineContent,
        account: Long,
    ): MediaItem {
        val result = OfflineUrlStore.rememberResult(context, resolution.link)
        // The source payload and file evidence follow the actual item, including unkeyed URLs.
        return item.buildUpon()
            .setUri(result.url)
            .setTag(BrowseMediaDetails(resolution.track, content.takeIf { it.known }, account, item.mediaMetadata))
            .build()
    }
}
