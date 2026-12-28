/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 */

package com.takahashirinta.ncrust.ui.screen

import com.takahashirinta.ncrust.cache.OfflineCacheDownload
import com.takahashirinta.ncrust.ui.components.SettingActionRow

import android.widget.Toast
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Delete
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import coil.compose.AsyncImage
import com.takahashirinta.ncrust.ui.BottomOverlayInsetDp
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.ui.components.EmptyCollection
import com.takahashirinta.ncrust.ui.components.SoundBars
import com.takahashirinta.ncrust.ui.components.drawVinyl
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.cache.OfflineAudioCache
import com.takahashirinta.ncrust.cache.OfflineTrack
import com.takahashirinta.ncrust.ui.components.appCoverFrame
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.i18n.browse
import com.takahashirinta.ncrust.ui.i18n.Strings
import com.takahashirinta.ncrust.ui.i18n.formatCacheBytes
import com.takahashirinta.ncrust.ui.theme.AppShapes
import com.takahashirinta.ncrust.ui.theme.LocalNcrustColors
import com.takahashirinta.ncrust.ui.viewmodel.PlayerViewModel
import io.github.takahashirinta.kanesumi.controls.MetroProgressIndicator
import io.github.takahashirinta.kanesumi.controls.MetroSelectorFlyout
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * 设置里的音频缓存管理覆盖层。打开时核对曲目索引并测量已有片段，列表不保证每首曲目完整。
 * 容量上限在下次启动时生效，当前播放器继续使用正在打开的缓存。
 */
@Composable
internal fun OfflineCacheManagerDialog(
    onDismiss: () -> Unit,
    currentSongId: StateFlow<Long?>,
    /**
     * v3.3.0 · 用户建议：**点一行就播这首**。
     *
     * 参数可为 null（[OfflineTrack.toSongItem] 在 id 非法时返回 null）——
     * 那种条目本来就不该在列表里，如实往下传由调用方忽略，而不是在这一层崩。
     *
     * 为什么不做成「在这里直接起播」：播放要动队列、`currentQueueIndex`、
     * `PlaybackStateManager` 与播放器卡片，那些都归 `MainScreen` 所有
     * （见 AGENTS.md「队列管理」）。这一层只负责**表达意图**。
     */
    onPlayTrack: (SongItem?) -> Unit = {},
) {
    val context = LocalContext.current
    val strings = LocalStrings.current
    val metro = LocalMetroColors.current

    var reload by remember { mutableStateOf(0) }
    var loaded by remember { mutableStateOf(false) }
    var tracks by remember { mutableStateOf<List<OfflineTrack>>(emptyList()) }
    var bytesOf by remember { mutableStateOf<Map<Long, Long>>(emptyMap()) }
    var usedBytes by remember { mutableStateOf(0L) }
    var limitMb by remember { mutableStateOf(OfflineAudioCache.maxMb(context)) }
    var limitExpanded by remember { mutableStateOf(false) }
    val activeDownload by OfflineCacheDownload.progress.collectAsState()
    val downloadingSong = activeDownload?.song?.id

    // 读取与对账都要走 SimpleCache / 文件系统，放 IO 线程；组合期不阻塞。
    LaunchedEffect(reload, downloadingSong) {
        val (snapshot, total) = withContext(Dispatchers.IO) {
            OfflineAudioCache.librarySnapshot(context) to OfflineAudioCache.sizeBytes(context)
        }
        tracks = snapshot.tracks
        bytesOf = snapshot.bytesBySong
        usedBytes = total
        loaded = true
    }

    val limitOptions = remember { OFFLINE_CACHE_LIMIT_MB.map { "$it MB" } }
    val selectedLimitIndex = OFFLINE_CACHE_LIMIT_MB.indexOf(limitMb).coerceAtLeast(0)
    val limitBytes = limitMb.toLong() * 1024L * 1024L
    // 上限调小后本次进程内仍是旧上限（淘汰器固化），剩余量按 0 兜底而不是显示负数。
    val remaining = (limitBytes - usedBytes).coerceAtLeast(0L)

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false),
    ) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .background(LocalNcrustColors.current.background)
                .statusBarsPadding()
                .navigationBarsPadding(),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            // 顶栏：Kanesumi 约定「顶栏是滚动列表的第一项」，这里是全屏 overlay，
            // 所以标题行固定在外层（与设置页的 SectionTitle 视觉一致）。
            Row(
                modifier = Modifier
                    .widthIn(max = 760.dp)
                    .fillMaxWidth()
                    .padding(start = 16.dp, end = 8.dp, top = 16.dp, bottom = 4.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                MetroText(
                    strings.offlineCacheTitle,
                    color = metro.onBackground,
                    style = LocalMetroTypography.current.pageHeading,
                    modifier = Modifier.weight(1f).semantics { heading() }
                )
                // 触摸契约（触摸陷阱第 7 条）：视觉 24dp，命中盒 48×48dp，且必须能被
                // 无障碍服务看见 —— 关闭按钮是这个全屏页唯一的出口。
                Box(
                    modifier = Modifier
                        .size(48.dp)
                        .clickable(onClick = onDismiss)
                        .semantics { contentDescription = strings.close },
                    contentAlignment = Alignment.Center
                ) {
                    MetroIcon(
                        Icons.Default.Close,
                        contentDescription = null,
                        tint = metro.onBackground,
                        sizeDp = 22.dp,
                    )
                }
            }

            // 用量：总量 / 上限 / 剩余。数字统一走 formatCacheBytes（与设置页同一个格式化）。
            OfflineTrackList(
                tracks, bytesOf, currentSongId,
                modifier = Modifier.widthIn(max = 760.dp).fillMaxWidth().weight(1f),
                contentPadding = PaddingValues(bottom = 16.dp),
                onPlay = {
                    onPlayTrack(it)
                    onDismiss()
                },
                onRemoved = { reload++ },
            ) {
                MetroText(
                    strings.offlineCacheUsage(
                        formatCacheBytes(usedBytes),
                        formatCacheBytes(limitBytes),
                        formatCacheBytes(remaining),
                    ),
                    color = metro.onSurfaceVariant,
                    style = TextStyle(fontSize = 13.sp),
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp)
                )

                // 上限选择器：合法区间 64..8192 MB（OfflineAudioCache.MIN_MB..MAX_MB）。
                Box(
                    Modifier.padding(horizontal = 16.dp, vertical = 4.dp)
                        .fillMaxWidth().height(5.dp).clip(AppShapes.full)
                        .background(metro.primary.copy(alpha = .13f))
                ) {
                    Box(
                        Modifier.fillMaxWidth((usedBytes.toFloat() / limitBytes).coerceIn(0f, 1f))
                            .height(5.dp).background(metro.primary)
                    )
                }
                Box {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable(role = Role.Button) { limitExpanded = true }
                            .padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        MetroText(
                            strings.offlineCacheLimitLabel,
                            color = metro.onBackground,
                            style = TextStyle(fontSize = 15.sp),
                            modifier = Modifier.weight(1f)
                        )
                        MetroText(
                            "$limitMb MB",
                            color = metro.primary,
                            style = TextStyle(fontSize = 15.sp)
                        )
                        MetroIcon(
                            Icons.Default.ArrowDropDown,
                            contentDescription = null,
                            tint = metro.onSurfaceVariant,
                            sizeDp = 20.dp,
                        )
                    }
                    MetroSelectorFlyout(
                        expanded = limitExpanded,
                        onDismissRequest = { limitExpanded = false },
                        options = limitOptions,
                        selectedIndex = selectedLimitIndex,
                        onSelect = { index ->
                            val mb = OFFLINE_CACHE_LIMIT_MB.getOrNull(index) ?: return@MetroSelectorFlyout
                            limitMb = mb
                            OfflineAudioCache.setMaxMb(context, mb)
                            limitExpanded = false
                        },
                    )
                }
                MetroText(
                    strings.browse.cacheLimitHint,
                    color = metro.onSurfaceVariant,
                    style = TextStyle(fontSize = 12.sp),
                    modifier = Modifier.padding(start = 16.dp, end = 16.dp, bottom = 8.dp)
                )

                activeDownload?.let { download ->
                    MetroText(
                        download.song.name,
                        color = metro.onBackground,
                        style = LocalMetroTypography.current.bodyLarge,
                        modifier = Modifier.padding(horizontal = 16.dp),
                    )
                    SettingActionRow(
                        label = strings.cancelCachingLabel,
                        trailing = download.percent?.let { "$it%" } ?: strings.preparingCacheLabel,
                        onClick = { OfflineCacheDownload.cancel() },
                    )
                }
                MetroText(
                    strings.offlineCacheListTitle(tracks.size),
                    color = metro.onBackground,
                    style = LocalMetroTypography.current.titleLarge.copy(fontWeight = FontWeight.Bold),
                    modifier = Modifier.padding(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 4.dp).semantics { heading() }
                )

                if (loaded && tracks.isEmpty()) {
                    MetroText(
                        strings.offlineCacheEmpty,
                        color = metro.onSurfaceVariant,
                        style = TextStyle(fontSize = 13.sp),
                        modifier = Modifier.padding(horizontal = 16.dp, vertical = 8.dp)
                    )
                }
            }
        }
    }
}

/** Playing and deleting are separate actions. Long status text never competes with the title. */
@Composable
private fun OfflineTrackRow(
    track: OfflineTrack,
    bytes: Long?,
    playing: Boolean,
    onDelete: () -> Unit,
    onPlay: () -> Unit,
) {
    val strings = LocalStrings.current
    val metro = LocalMetroColors.current
    val audioLabel = qualityLabel(strings, track.level)
    val sizeLabel = if (bytes != null && bytes > 0L) formatCacheBytes(bytes) else strings.offlineCachePartial

    val title = track.name?.takeIf { it.isNotBlank() } ?: strings.offlineCachePartial
    val summary = listOfNotNull(
        track.artist?.takeIf { it.isNotBlank() },
        audioLabel,
        sizeLabel,
    ).joinToString(" · ")
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 8.dp, vertical = 2.dp)
            .clip(AppShapes.small)
            .background(if (playing) metro.primary.copy(alpha = .11f) else Color.Transparent)
            .semantics { selected = playing }
            .clickable(role = Role.Button, onClickLabel = strings.playButton, onClick = onPlay)
            .padding(start = 8.dp, end = if (playing) 12.dp else 0.dp, top = 9.dp, bottom = 9.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        CachedAlbumArt(track)
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
            MetroText(
                title,
                color = if (playing) metro.primary else metro.onBackground,
                style = TextStyle(fontSize = 16.sp, lineHeight = 21.sp,
                    fontWeight = if (playing) FontWeight.SemiBold else FontWeight.Medium),
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
            MetroText(
                summary,
                color = metro.onSurfaceVariant,
                style = TextStyle(fontSize = 13.sp, lineHeight = 18.sp),
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
            if (playing) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    SoundBars(Modifier.size(24.dp, 16.dp), metro.primary)
                    Spacer(Modifier.width(6.dp))
                    MetroText(
                        strings.offlineCachePlayingLocked,
                        color = metro.primary,
                        style = TextStyle(fontSize = 12.sp, lineHeight = 16.sp, fontWeight = FontWeight.Medium),
                    )
                }
            }
        }
        if (!playing) {
            Box(
                modifier = Modifier.size(48.dp)
                    .clickable(role = Role.Button, onClick = onDelete)
                    .semantics { contentDescription = "${strings.offlineCacheDeleteTrack} · $title" },
                contentAlignment = Alignment.Center,
            ) {
                MetroIcon(Icons.Default.Delete, contentDescription = null, tint = metro.onSurfaceVariant, sizeDp = 20.dp)
            }
        }
    }
}

@Composable
private fun CachedAlbumArt(track: OfflineTrack) {
    val accent = LocalMetroColors.current.primary
    val url = track.albumPicUrl?.takeIf { it.isNotBlank() }
    val frame = Modifier.size(52.dp).appCoverFrame(shape = AppShapes.small)
    if (url != null) {
        AsyncImage(
            model = url,
            contentDescription = null,
            contentScale = ContentScale.Crop,
            error = painterResource(R.drawable.widget_vinyl),
            modifier = frame.background(accent.copy(alpha = .10f)),
        )
    } else {
        val label = when (track.songId % 3L) {
            0L -> Color(0xfff4b782)
            1L -> Color(0xffb4a5ef)
            else -> accent
        }
        Canvas(frame.background(label.copy(alpha = .15f))) {
            drawVinyl(center, size.minDimension * .43f, label)
        }
    }
}

/** 二次确认。与设置页的「清除缓存」确认框同一套视觉（直角 + surfaceContainerHigh + 右对齐按钮）。 */
@Composable
private fun DeleteOfflineTrackDialog(
    name: String,
    onConfirm: () -> Unit,
    onDismiss: () -> Unit,
) {
    val strings = LocalStrings.current
    Dialog(onDismissRequest = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .background(LocalNcrustColors.current.surfaceContainerHigh)
                .verticalScroll(rememberScrollState())
                .padding(24.dp)
        ) {
            MetroText(
                strings.offlineCacheDeleteTitle,
                color = LocalMetroColors.current.onBackground,
                style = LocalMetroTypography.current.titleLarge.copy(fontWeight = FontWeight.Bold),
            )
            Spacer(Modifier.height(12.dp))
            MetroText(
                strings.offlineCacheDeleteConfirm(name),
                color = LocalMetroColors.current.onSurfaceVariant,
                style = LocalMetroTypography.current.bodyMedium,
            )
            Spacer(Modifier.height(24.dp))
            FlowRow(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End),
            ) {
                OverlayDialogButton(text = strings.cancel, accent = false, onClick = onDismiss)
                OverlayDialogButton(text = strings.offlineCacheDeleteTitle, accent = true, onClick = onConfirm)
            }
        }
    }
}

/** 直角文本按钮，命中区 48dp 高（触摸陷阱第 7 条）。 */
@Composable
private fun OverlayDialogButton(text: String, accent: Boolean, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .heightIn(min = 48.dp)
            .clickable(role = Role.Button, onClick = onClick)
            .padding(horizontal = 16.dp),
        contentAlignment = Alignment.Center
    ) {
        MetroText(
            text,
            color = if (accent) LocalMetroColors.current.primary else LocalMetroColors.current.onSurfaceVariant,
            style = TextStyle(fontSize = 14.sp),
        )
    }
}

/** 档位 API 名 → 当前语言的显示名（复用 i18n 的 qualityOptions，未知档位原样显示）。 */
private fun qualityLabel(strings: Strings, level: String?): String? {
    if (level.isNullOrBlank()) return null
    val index = PlayerViewModel.QUALITY_LEVELS.indexOf(level)
    return strings.qualityOptions.getOrNull(index) ?: level
}

/** 上限候选（MB）。合法区间 64..8192，与 [OfflineAudioCache.maxBytes] 的夹取范围一致。 */
private val OFFLINE_CACHE_LIMIT_MB = com.takahashirinta.ncrust.ui.settings.SettingsRegistry.OFFLINE_CACHE_MB_CHOICES

/** 库页的离线列表，与设置页共用对账、片段大小和点播转换。 */
@Composable
internal fun OfflineLibraryTab(
    currentSongId: StateFlow<Long?>,
    onPlayTrack: (SongItem?) -> Unit,
) {
    val context = LocalContext.current
    val strings = LocalStrings.current
    var reload by remember { mutableStateOf(0) }
    var loaded by remember { mutableStateOf(false) }
    var tracks by remember { mutableStateOf<List<OfflineTrack>>(emptyList()) }
    var bytesOf by remember { mutableStateOf<Map<Long, Long>>(emptyMap()) }

    // 读盘 + 对账都要动 SimpleCache 与文件系统 ⇒ 放 IO；组合期不阻塞。
    LaunchedEffect(reload) {
        val snapshot = withContext(Dispatchers.IO) { OfflineAudioCache.librarySnapshot(context) }
        tracks = snapshot.tracks
        bytesOf = snapshot.bytesBySong
        loaded = true
    }

    Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.TopCenter) {
        if (!loaded) {
            // 读盘完成前不渲染空态：否则会闪一帧「还没有离线歌曲」的假结论
            // （与统计页「读盘完成前不渲染」同一条纪律）。
            Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                MetroProgressIndicator()
            }
        } else if (tracks.isEmpty()) {
            EmptyCollection(title = strings.offlineCacheTitle, detail = strings.offlineCacheEmpty)
        } else {
            OfflineTrackList(
                tracks, bytesOf, currentSongId,
                modifier = Modifier.widthIn(max = 760.dp).fillMaxSize(),
                contentPadding = PaddingValues(bottom = BottomOverlayInsetDp),
                onPlay = onPlayTrack,
                onRemoved = { reload++ },
            )
        }
    }
}

@Composable
private fun OfflineTrackList(
    tracks: List<OfflineTrack>,
    bytesOf: Map<Long, Long>,
    currentSongId: StateFlow<Long?>,
    modifier: Modifier,
    contentPadding: PaddingValues,
    onPlay: (SongItem?) -> Unit,
    onRemoved: () -> Unit,
    header: (@Composable () -> Unit)? = null,
) {
    val context = LocalContext.current
    val strings = LocalStrings.current
    val playingId by currentSongId.collectAsState()
    val scope = rememberCoroutineScope()
    var deleteTarget by remember { mutableStateOf<OfflineTrack?>(null) }

    LazyColumn(modifier = modifier, contentPadding = contentPadding) {
        // The close action stays visible. Usage, limits and songs share the remaining
        // scrollable area, including on short screens with larger fonts.
        if (header != null) item(key = "storage") { Column(Modifier.fillMaxWidth()) { header() } }
        items(tracks, key = { it.songId }) { track ->
            OfflineTrackRow(
                track = track,
                bytes = bytesOf[track.songId],
                playing = playingId == track.songId,
                onDelete = { deleteTarget = track },
                onPlay = { onPlay(track.toSongItem()) },
            )
        }
        item {
            MetroText(
                strings.offlineCacheFragmentNotice,
                color = LocalMetroColors.current.onSurfaceVariant,
                style = TextStyle(fontSize = 12.sp),
                modifier = Modifier.padding(start = 16.dp, end = 16.dp, top = 4.dp),
            )
        }
    }

    val target = deleteTarget ?: return
    val id = target.songId
    if (playingId == id) {
        // Dismiss permanently, even if the queue advances again.
        LaunchedEffect(id) { deleteTarget = null }
        return
    }
    DeleteOfflineTrackDialog(
        name = target.name?.takeIf { it.isNotBlank() } ?: strings.offlineCachePartial,
        onDismiss = { deleteTarget = null },
        onConfirm = {
            deleteTarget = null
            scope.launch(Dispatchers.Main.immediate) {
                val message = withContext(Dispatchers.IO) {
                    // The player can advance before recomposition or while a download is stopping.
                    if (currentSongId.value == id) return@withContext strings.offlineCachePlayingLocked
                    OfflineCacheDownload.cancel(id)?.join()
                    if (currentSongId.value == id) return@withContext strings.offlineCachePlayingLocked
                    val removed = runCatching { OfflineAudioCache.removeSong(context, id) }.getOrDefault(false)
                    if (removed) strings.offlineCacheDeleted
                    else strings.offlineCacheOperationFailed
                }
                Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
                onRemoved()
            }
        },
    )
}
