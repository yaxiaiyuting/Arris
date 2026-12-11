/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.cache

import androidx.annotation.OptIn
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.cache.Cache
import androidx.media3.datasource.cache.CacheSpan
import androidx.media3.datasource.cache.ContentMetadata
import androidx.media3.datasource.cache.ContentMetadataMutations
import androidx.media3.datasource.cache.SimpleCache
import java.io.File
import java.util.IdentityHashMap

/** Orders explicit deletion and file commits on the same monitor as Media3's range locks. */
@OptIn(UnstableApi::class)
internal class OfflineCacheWriteGuard(
    val storage: SimpleCache,
    private val onFileUpdated: () -> Unit = {},
) : Cache by storage {
    private class Reservation(val span: CacheSpan, var discarded: Boolean = false)
    private data class PendingFile(val reservation: Reservation, val target: File)
    private val reservations = IdentityHashMap<CacheSpan, Reservation>()
    private val pendingFiles = HashMap<File, PendingFile>()

    override fun startReadWrite(key: String, position: Long, length: Long): CacheSpan = synchronized(storage) {
        storage.startReadWrite(key, position, length).also(::trackReservation)
    }

    override fun startReadWriteNonBlocking(key: String, position: Long, length: Long): CacheSpan? = synchronized(storage) {
        storage.startReadWriteNonBlocking(key, position, length)?.also(::trackReservation)
    }

    private fun trackReservation(span: CacheSpan) {
        if (span.isHoleSpan) reservations[span] = Reservation(span)
    }

    override fun startFile(key: String, position: Long, length: Long): File = synchronized(storage) {
        val target = storage.startFile(key, position, length)
        val reservation = reservations.values.firstOrNull {
            val range = it.span
            range.key == key && position >= range.position && (range.isOpenEnded || position - range.position < range.length)
        } ?: return@synchronized target
        // Uncommitted files must not look like valid spans to a future SimpleCache scan.
        val pending = File(target.parentFile, "${target.name}.pending")
        pendingFiles[pending] = PendingFile(reservation, target)
        pending
    }

    override fun commitFile(file: File, length: Long) = synchronized(storage) {
        val pending = pendingFiles.remove(file)
        when {
            pending == null -> commitSpan(file, length)
            pending.reservation.discarded || length == 0L -> deletePending(file)
            file.exists() -> {
                if (!file.renameTo(pending.target)) {
                    deletePending(file)
                    throw Cache.CacheException("Could not publish an offline audio fragment")
                }
                commitSpan(pending.target, length)
            }
        }
    }

    private fun commitSpan(file: File, length: Long) {
        storage.commitFile(file, length)
        if (length > 0L && file.exists()) onFileUpdated()
    }

    override fun applyContentMetadataMutations(key: String, mutations: ContentMetadataMutations) = synchronized(storage) {
        val previousLength = ContentMetadata.getContentLength(storage.getContentMetadata(key))
        storage.applyContentMetadataMutations(key, mutations)
        val length = ContentMetadata.getContentLength(storage.getContentMetadata(key))
        if (length > 0L && length != previousLength) onFileUpdated()
    }

    override fun releaseHoleSpan(holeSpan: CacheSpan) = synchronized(storage) {
        val reservation = reservations.remove(holeSpan)
        if (reservation != null) {
            pendingFiles.entries.removeAll { (file, pending) ->
                if (pending.reservation !== reservation) false else {
                    file.delete()
                    true
                }
            }
        }
        storage.releaseHoleSpan(holeSpan)
    }

    fun removeMatching(matches: (String) -> Boolean) = synchronized(storage) {
        storage.keys.filter(matches).forEach(storage::removeResource)
        pendingFiles.forEach { (file, pending) ->
            if (matches(pending.reservation.span.key)) deletePending(file)
        }
        reservations.values.forEach { if (matches(it.span.key)) it.discarded = true }
    }

    private fun deletePending(file: File) {
        if (file.exists() && !file.delete() && file.exists()) {
            throw Cache.CacheException("Could not discard an offline audio fragment")
        }
    }
}
