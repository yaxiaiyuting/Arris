/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v2.3.0 · B：本地歌单详情 / 编辑页。
 */

package com.takahashirinta.ncrust.ui.screen

import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.ClearAll
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.takahashirinta.ncrust.local.LocalPlaylist
import com.takahashirinta.ncrust.local.LocalPlaylistRepository
import com.takahashirinta.ncrust.local.LocalSyncOutcome
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.source.PlaylistKey
import com.takahashirinta.ncrust.ui.components.ArrisButton
import com.takahashirinta.ncrust.ui.components.DetailScaffold
import com.takahashirinta.ncrust.ui.components.MetroIconButtonSurface
import com.takahashirinta.ncrust.ui.components.PlaylistArt
import com.takahashirinta.ncrust.ui.components.SongCard
import com.takahashirinta.ncrust.ui.components.SongCardStyle
import com.takahashirinta.ncrust.ui.components.SongMenuAction
import com.takahashirinta.ncrust.ui.components.arrisAccentInk
import com.takahashirinta.ncrust.ui.components.drawVinyl
import com.takahashirinta.ncrust.ui.components.widestBoldLabel
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.theme.AppShapes
import io.github.takahashirinta.kanesumi.controls.MetroDialog
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText
import kotlinx.coroutines.launch

/** 二次确认对话框。清空 / 删除本地歌单都要它 —— 两者都不可撤销。 */
@Composable
private fun ConfirmDialog(
    text: String,
    confirmLabel: String,
    onDismiss: () -> Unit,
    onConfirm: () -> Unit,
) {
    val colors = LocalMetroColors.current
    val typography = LocalMetroTypography.current
    val strings = LocalStrings.current
    MetroDialog(onDismissRequest = onDismiss) {
        Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(16.dp)) {
            MetroText(text, color = colors.onBackground, style = typography.bodyMedium)
            Spacer(Modifier.height(14.dp))
            ArrisButton(strings.cancel, Modifier.fillMaxWidth(), onClick = onDismiss)
            Spacer(Modifier.height(8.dp))
            ArrisButton(confirmLabel, Modifier.fillMaxWidth(), primary = false, onClick = onConfirm)
        }
    }
}

/**
 * 本地歌单详情 / 编辑页（v2.3.0 · B）。
 *
 * ## 这个页面是「只加不减」的用户可见面
 *
 * 三个动作的语义必须与数据模型一致（否则用户看到的与存下来的不是一回事）：
 *
 * | 动作 | 数据层 | 用户看到 |
 * |---|---|---|
 * | 「从歌单移除」 | `tombstoned = true`，**条目不删** | 这一首从列表里消失；**下一次同步不会回来** |
 * | 「清空歌单」 | 整个曲目表清空（**含 tombstone**） | 列表空；**已删除的歌会在同步后重新出现**（清空 = 连删除记录一起放弃） |
 * | 「删除歌单」 | 元数据 + 曲目表一起删 | 这个歌单整个没了 |
 *
 * 「清空」的二次确认文案里**明说**了「删除记录也会一并清除，同步后已删除的歌会重新出现」——
 * 这是本页最容易让用户困惑的一点，藏起来只会变成「怎么又回来了」的 bug 报告。
 *
 * ## 同步时机（任务书 4.5）
 *
 * 1. 进入页面时如果 TTL 超时 ⇒ 自动同步一次（[LocalPlaylistRepository.syncIfStale]）；
 * 2. 用户下拉 ⇒ 强制同步；
 * 3. 右上角刷新图标 ⇒ 强制同步（与 QQ 歌单页同一个入口形状）；
 * 4. **其它任何时候都不自动同步**。
 */
@Composable
fun LocalPlaylistDetailScreen(
    playlistKey: PlaylistKey,
    onBack: () -> Unit,
    onSongClick: (SongItem) -> Unit,
    onReplaceAndPlay: (List<SongItem>) -> Unit = {},
    onSongInsertNext: (SongItem) -> Unit = {},
    onSongAppendToQueue: (SongItem) -> Unit = {},
    onShowSongMenu: (SongItem, List<SongMenuAction>) -> Unit = { _, _ -> },
) {
    val strings = LocalStrings.current
    val colors = LocalMetroColors.current
    val typography = LocalMetroTypography.current
    val context = LocalContext.current
    val scope = rememberCoroutineScope()

    var meta by remember { mutableStateOf<LocalPlaylist?>(null) }
    var tracks by remember { mutableStateOf(emptyList<com.takahashirinta.ncrust.local.LocalPlaylistTrack>()) }
    var isSyncing by remember { mutableStateOf(false) }
    var showManage by remember(playlistKey) { mutableStateOf(false) }
    var showClearConfirm by remember(playlistKey) { mutableStateOf(false) }
    var showDeleteConfirm by remember(playlistKey) { mutableStateOf(false) }
    // The source and track ID together identify a selection, including after a sync.
    var selecting by remember(playlistKey) { mutableStateOf(false) }
    var selectedTags by remember(playlistKey) { mutableStateOf(emptySet<String>()) }
    val listState = rememberLazyListState()
    var enteredAtTop by remember(playlistKey) { mutableStateOf(false) }

    fun leaveSelection() {
        // Removing the header makes the first song the lazy list's anchor. Restore the
        // cover and Play All only if we were at the top and the user did not scroll away.
        if (enteredAtTop && listState.firstVisibleItemIndex <= 1 && listState.firstVisibleItemScrollOffset == 0) {
            listState.requestScrollToItem(0)
        }
        selecting = false
        selectedTags = emptySet()
    }

    fun reload() {
        val (m, t) = LocalPlaylistRepository.read(context, playlistKey)
        meta = m
        // A removed entry remains on disk to prevent it coming back during sync.
        // Only rows that the listener can actually see may be selected or removed.
        tracks = t.filter { it.isVisible && it.song != null }
        if (selectedTags.isNotEmpty()) {
            selectedTags = selectedTags.intersect(tracks.map { it.trackKey.tag }.toSet())
        }
    }

    /** 行尾「⋯」的单条菜单（内容与旧的长按菜单逐项一致，只是换了入口）。 */
    fun openRowMenu(song: SongItem, tag: String) {
        onShowSongMenu(
            song,
            listOf(
                SongMenuAction(Icons.Default.Refresh, strings.actionInsertNext) { onSongInsertNext(song) },
                SongMenuAction(Icons.Default.MoreVert, strings.actionAppendToQueue) { onSongAppendToQueue(song) },
                // 规则 6：移除 = 打 tombstone，不是删除记录。
                SongMenuAction(Icons.Default.Delete, strings.localPlaylistRemoveTrack) {
                    val key = tracks.firstOrNull { it.trackKey.tag == tag }?.trackKey ?: return@SongMenuAction
                    val ok = LocalPlaylistRepository.removeTrack(context, playlistKey, key) != null
                    reload()
                    Toast.makeText(
                        context,
                        if (ok) strings.localPlaylistRemoved else strings.localPlaylist.syncFailed,
                        Toast.LENGTH_SHORT,
                    ).show()
                },
            ),
        )
    }

    /** 批量从本地歌单移除选中行（逐条 tombstone，失败即停并保留选中集）。 */
    fun removeSelected() {
        if (selectedTags.isEmpty()) return
        var failed = false
        selectedTags.forEach { tag ->
            val key = tracks.firstOrNull { it.trackKey.tag == tag }?.trackKey ?: return@forEach
            if (LocalPlaylistRepository.removeTrack(context, playlistKey, key) == null) failed = true
        }
        reload()
        if (!failed) {
            Toast.makeText(context, strings.localPlaylistRemoved, Toast.LENGTH_SHORT).show()
            leaveSelection()
        } else {
            Toast.makeText(context, strings.localPlaylist.syncFailed, Toast.LENGTH_SHORT).show()
            selectedTags = selectedTags.filterTo(mutableSetOf()) { tag -> tracks.any { it.trackKey.tag == tag } }
        }
    }

    fun runSync(force: Boolean) {
        if (isSyncing) return
        val m = meta ?: return
        if (!m.hasRemoteSource) {
            // 纯本地歌单没有可同步的来源：这次下拉不产生加载，必须立刻收掉指示器
            // （否则 refreshing 永远为 true —— 指示器一直挂在顶部转）。
            Toast.makeText(context, strings.localPlaylistSyncNoSource, Toast.LENGTH_SHORT).show()
            return
        }
        isSyncing = true
        scope.launch {
            val outcome = LocalPlaylistRepository.sync(context, m, force = force)
            when (outcome) {
                is LocalSyncOutcome.Success -> {
                    Toast.makeText(
                        context,
                        strings.localPlaylistSynced(outcome.added, outcome.skipped),
                        Toast.LENGTH_SHORT,
                    ).show()
                }
                is LocalSyncOutcome.Partial -> {
                    // 数据不完整（缓存回退/截断）：显示拿到了多少，但不宣称"完整同步成功"。
                    Toast.makeText(
                        context,
                        strings.localPlaylistSynced(outcome.added, outcome.skipped),
                        Toast.LENGTH_SHORT,
                    ).show()
                }
                LocalSyncOutcome.NoRemoteSource ->
                    Toast.makeText(context, strings.localPlaylistSyncNoSource, Toast.LENGTH_SHORT).show()
                LocalSyncOutcome.Failed ->
                    Toast.makeText(context, strings.localPlaylistSyncFailed, Toast.LENGTH_SHORT).show()
            }
            reload()
            isSyncing = false
        }
    }

    LaunchedEffect(playlistKey) {
        reload()
        // 进入时按 TTL 同步一次；**不强制**，所以缓存新鲜时一个请求都不发。
        val m = meta
        if (m != null && m.hasRemoteSource) {
            scope.launch {
                val outcome = LocalPlaylistRepository.syncIfStale(context, m)
                if (outcome != null) reload()
            }
        }
    }

    if (showClearConfirm) {
        val name = meta?.name.orEmpty()
        ConfirmDialog(
            text = strings.localPlaylistClearConfirm(name),
            confirmLabel = strings.localPlaylistClear,
            onDismiss = { showClearConfirm = false },
            onConfirm = {
                // 持久化失败时不能提示「已清空」：保留对话框，用户可以重试。
                val ok = LocalPlaylistRepository.clear(context, playlistKey) != null
                reload()
                showClearConfirm = !ok
                Toast.makeText(
                    context,
                    if (ok) strings.localPlaylistCleared else strings.localPlaylist.syncFailed,
                    Toast.LENGTH_SHORT,
                ).show()
            },
        )
    }
    if (showDeleteConfirm) {
        val name = meta?.name.orEmpty()
        ConfirmDialog(
            text = strings.localPlaylistDeleteConfirm(name),
            confirmLabel = strings.localPlaylistDelete,
            onDismiss = { showDeleteConfirm = false },
            onConfirm = {
                // 删除也可能写盘失败（Store 会回滚内存）：失败时不能退页、不能报"已删除"，
                // 否则用户回到列表会看到它还在，或者以为丢了数据。
                if (LocalPlaylistRepository.deletePlaylist(context, playlistKey)) {
                    showDeleteConfirm = false
                    Toast.makeText(context, strings.localPlaylistDeleted, Toast.LENGTH_SHORT).show()
                    onBack()
                } else {
                    Toast.makeText(context, strings.localPlaylist.syncFailed, Toast.LENGTH_SHORT).show()
                }
            },
        )
    }

    if (showManage) {
        MetroDialog(onDismissRequest = { showManage = false }) {
            Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(16.dp)) {
                MetroText(meta?.name.orEmpty(), color = colors.onBackground,
                    style = typography.titleMedium, maxLines = 2, overflow = TextOverflow.Ellipsis)
                Spacer(Modifier.height(12.dp))
                LocalMenuAction(strings.localPlaylistClear, Icons.Default.ClearAll) {
                    showManage = false
                    showClearConfirm = true
                }
                LocalMenuAction(strings.localPlaylistDelete, Icons.Default.Delete) {
                    showManage = false
                    showDeleteConfirm = true
                }
                ArrisButton(strings.cancel, Modifier.fillMaxWidth(), primary = false) { showManage = false }
            }
        }
    }

    BackHandler(enabled = selecting) { leaveSelection() }
    val playable = remember(tracks) { tracks.mapNotNull { it.song } }
    val title = meta?.name ?: strings.localPlaylistSectionTitle
    Column(Modifier.fillMaxSize().background(colors.background)) {
        // Keep the exit and selection actions reachable even when entering from a later row.
        if (selecting) {
            LocalSelectionBar(
                count = selectedTags.size,
                allSelected = selectedTags.size == tracks.size && tracks.isNotEmpty(),
                onExit = ::leaveSelection,
                onToggleAll = {
                    selectedTags = if (selectedTags.size == tracks.size) emptySet()
                    else tracks.mapTo(mutableSetOf()) { it.trackKey.tag }
                },
                onRemove = { removeSelected() },
            )
        }
        DetailScaffold(
            title = "",
            onBack = if (selecting) null else onBack,
            hasCachedContent = true,
            listState = listState,
            navigationOverArtwork = false,
            onTopEndAction = if (meta?.hasRemoteSource == true && !selecting) {
                { runSync(force = true) }
            } else null,
            topEndIcon = Icons.Default.Refresh,
            topEndContentDescription = if (isSyncing) strings.localPlaylistSyncing else strings.localPlaylistSync,
            header = {
                if (!selecting) {
                    LocalPlaylistHeader(
                        title = title,
                        cover = playable.firstOrNull()?.album?.picUrl,
                        count = playable.size,
                        onPlay = { onReplaceAndPlay(playable) },
                        onManage = { showManage = true },
                    )
                }
            },
        ) {
            if (tracks.isEmpty()) {
                item(key = "empty") {
                    Box(Modifier.fillMaxWidth().padding(32.dp), contentAlignment = Alignment.Center) {
                        MetroText(strings.localPlaylistEmptyTracks, color = colors.onSurfaceVariant,
                            style = typography.bodyLarge)
                    }
                }
            }
            items(tracks.size, key = { i -> "t-" + tracks[i].trackKey.tag }) { i ->
                val row = tracks[i]
                val song = row.song ?: return@items
                val tag = row.trackKey.tag
                val checked = tag in selectedTags
                SongCard(
                    song = song,
                    style = SongCardStyle.COMPACT,
                    coverSize = 54.dp,
                    modifier = if (selecting) Modifier.semantics { selected = checked }
                        .background(if (checked) colors.primary.copy(alpha = .12f) else Color.Transparent)
                    else Modifier,
                    onClick = {
                        if (selecting) selectedTags = selectedTags.toggleTag(tag)
                        else onSongClick(song)
                    },
                    onShowMenu = {
                        if (selecting) selectedTags = selectedTags.toggleTag(tag)
                        else {
                            enteredAtTop = !listState.canScrollBackward
                            selectedTags = setOf(tag)
                            selecting = true
                        }
                    },
                    actions = {
                        if (selecting) LocalSelectionMark(checked)
                        else LocalMenuButton(song.name) { openRowMenu(song, tag) }
                    },
                )
            }
        }
    }
}

@Composable
private fun LocalPlaylistHeader(
    title: String,
    cover: String?,
    count: Int,
    onPlay: () -> Unit,
    onManage: () -> Unit,
) {
    val strings = LocalStrings.current
    val colors = LocalMetroColors.current
    val type = LocalMetroTypography.current
    val tint = lerp(colors.background, colors.primary, .105f)
    val short = LocalConfiguration.current.screenHeightDp < 410
    BoxWithConstraints(Modifier.fillMaxWidth()
        .background(Brush.verticalGradient(listOf(tint, colors.background)))
        .statusBarsPadding().padding(horizontal = 16.dp)
        .padding(top = if (short) 54.dp else 62.dp, bottom = 14.dp)) {
        val wide = maxWidth >= 520.dp
        val edge = if (short) 80.dp else (maxWidth * .29f).coerceIn(78.dp, 124.dp)
        val identity: @Composable (Modifier) -> Unit = { area ->
            Row(area, verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.width(edge * 1.16f).height(edge)) {
                    if (!cover.isNullOrBlank()) {
                        Canvas(Modifier.size(edge * .9f).align(Alignment.CenterEnd)) {
                            drawVinyl(center, size.minDimension / 2f, colors.primary)
                        }
                    }
                    PlaylistArt(title, cover, Modifier.size(edge))
                }
                Spacer(Modifier.width(14.dp))
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(5.dp)) {
                    if (!short) MetroText(strings.localPlaylistSectionTitle, color = arrisAccentInk(),
                        style = type.bodySmall.copy(fontWeight = FontWeight.SemiBold))
                    MetroText(title, color = colors.onBackground,
                        style = type.titleLarge.copy(fontWeight = FontWeight.Bold), maxLines = 3,
                        overflow = TextOverflow.Ellipsis)
                    MetroText(strings.playlistTrackCount(count), color = colors.onSurfaceVariant, style = type.bodyMedium)
                }
            }
        }
        val actions: @Composable (Modifier) -> Unit = { area ->
            Row(area, verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                if (count > 0) {
                    Row(Modifier.weight(1f).clip(AppShapes.full).background(colors.primary)
                        .clickable(role = Role.Button, onClick = onPlay)
                        .heightIn(min = 50.dp).padding(horizontal = 12.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
                        verticalAlignment = Alignment.CenterVertically) {
                        MetroIcon(Icons.Default.PlayArrow, null, tint = colors.onPrimary, sizeDp = 25.dp)
                        MetroText(strings.playAllButton, color = colors.onPrimary,
                            style = type.bodyLarge.copy(fontWeight = FontWeight.Bold))
                    }
                }
                MetroIconButtonSurface(Icons.Default.MoreVert, "${strings.playlists.moreActions} · $title", onManage)
            }
        }
        if (wide) {
            val controlsWidth = if (count == 0) 48.dp else (maxWidth * .4f).coerceAtMost(290.dp)
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(20.dp)) {
                identity(Modifier.weight(1f))
                actions(Modifier.width(controlsWidth))
            }
        } else {
            Column {
                identity(Modifier.fillMaxWidth())
                Spacer(Modifier.height(if (short) 10.dp else 18.dp))
                actions(Modifier.fillMaxWidth())
            }
        }
    }
}

@Composable
private fun LocalMenuAction(text: String, icon: ImageVector, onClick: () -> Unit) {
    val colors = LocalMetroColors.current
    Row(Modifier.fillMaxWidth().clickable(role = Role.Button, onClick = onClick)
        .heightIn(min = 52.dp).padding(vertical = 10.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
        MetroIcon(icon, null, tint = colors.onSurfaceVariant, sizeDp = 22.dp)
        MetroText(text, color = colors.onBackground, style = LocalMetroTypography.current.bodyLarge)
    }
}

/** 选中集切换：字符串 tag 版的 toggle（`PlaylistSelection` 只认 songId，本地行没有）。 */
private fun Set<String>.toggleTag(tag: String): Set<String> =
    if (tag in this) this - tag else this + tag

/** Selection stays above the scrolling rows. A long translated action can use a second line. */
@Composable
private fun LocalSelectionBar(
    count: Int,
    allSelected: Boolean,
    onExit: () -> Unit,
    onToggleAll: () -> Unit,
    onRemove: () -> Unit,
) {
    val colors = LocalMetroColors.current
    val type = LocalMetroTypography.current
    val strings = LocalStrings.current
    val summary = strings.playlists.selectionCount(count)
    val toggle = if (allSelected) strings.playlists.clearSelection else strings.playlists.selectAll
    val remove = strings.localPlaylistRemoveTrack
    BoxWithConstraints(Modifier.fillMaxWidth().background(colors.surface)
        .statusBarsPadding().padding(horizontal = 10.dp, vertical = 4.dp)) {
        val textSize = type.bodyMedium.fontSize
        val total = widestBoldLabel(listOf(summary), textSize) +
            widestBoldLabel(listOf(strings.playlists.clearSelection, strings.playlists.selectAll), textSize) +
            widestBoldLabel(listOf(remove), textSize)
        val stacked = total + 96.dp > maxWidth
        Column(horizontalAlignment = Alignment.End) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                MetroIconButtonSurface(Icons.Default.Close, strings.playlists.exitSelection, onExit)
                MetroText(summary, modifier = Modifier.weight(1f).padding(start = 4.dp),
                    color = colors.onBackground, style = type.bodyMedium.copy(fontWeight = FontWeight.SemiBold))
                LocalSelectionAction(toggle, colors.onBackground, onClick = onToggleAll)
                if (!stacked) LocalSelectionAction(remove, arrisAccentInk(), count > 0, onRemove)
            }
            if (stacked) LocalSelectionAction(remove, arrisAccentInk(), count > 0, onRemove)
        }
    }
}

@Composable
private fun LocalSelectionAction(text: String, color: Color, enabled: Boolean = true, onClick: () -> Unit) {
    Box(
        Modifier.clip(AppShapes.medium).clickable(enabled = enabled, role = Role.Button, onClick = onClick)
            .heightIn(min = 48.dp).padding(horizontal = 10.dp, vertical = 8.dp),
        contentAlignment = Alignment.Center,
    ) {
        MetroText(text, color = if (enabled) color else LocalMetroColors.current.onSurfaceVariant,
            style = LocalMetroTypography.current.bodyMedium)
    }
}

@Composable
private fun LocalSelectionMark(checked: Boolean) {
    val colors = LocalMetroColors.current
    Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
        Box(Modifier.size(24.dp).background(if (checked) colors.primary else colors.surfaceVariant, AppShapes.full),
            contentAlignment = Alignment.Center) {
            if (checked) MetroIcon(Icons.Default.Check, null, tint = colors.onPrimary, sizeDp = 18.dp)
        }
    }
}

@Composable
private fun LocalMenuButton(title: String, onClick: () -> Unit) {
    Box(Modifier.size(48.dp).clip(AppShapes.full).clickable(role = Role.Button, onClick = onClick),
        contentAlignment = Alignment.Center) {
        MetroIcon(Icons.Default.MoreVert, "${LocalStrings.current.playlists.moreActions} · $title",
            tint = LocalMetroColors.current.onSurfaceVariant, sizeDp = 22.dp)
    }
}
