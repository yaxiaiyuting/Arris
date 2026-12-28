/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v2.3.0 · A/B：库页「歌单」tab —— 本地歌单 / ncm / qm **三个按源分区的区块**。
 * v2.6.0 · P1/P2：三个区块**统一**的布局切换（卡片式 / 列表式）+ 每区块**手动**折叠。
 */

package com.takahashirinta.ncrust.ui.screen

import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.ui.semantics.Role
import com.takahashirinta.ncrust.ui.components.arrisAccentInk
import com.takahashirinta.ncrust.ui.components.arrisSurface
import com.takahashirinta.ncrust.ui.components.singleShotClick
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyGridItemSpanScope
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ViewList
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.takahashirinta.ncrust.local.LocalPlaylistRepository
import com.takahashirinta.ncrust.local.LocalPlaylist
import com.takahashirinta.ncrust.network.PlaylistApi
import com.takahashirinta.ncrust.playlist.PlaylistDegradation
import com.takahashirinta.ncrust.playlist.PlaylistHardFailure
import com.takahashirinta.ncrust.playlist.PlaylistLoadCoordinator
import com.takahashirinta.ncrust.playlist.PlaylistResult
import com.takahashirinta.ncrust.qq.QqPlaylistRepository
import com.takahashirinta.ncrust.source.Playlist
import com.takahashirinta.ncrust.ui.BottomOverlayInsetDp
import com.takahashirinta.ncrust.ui.components.PlaylistArt
import com.takahashirinta.ncrust.ui.components.appPressScale
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.theme.AppShapes
import io.github.takahashirinta.kanesumi.anim.sokuou.MetroDefault
import io.github.takahashirinta.kanesumi.anim.sokuou.rememberMetroFlingBehavior
import io.github.takahashirinta.kanesumi.controls.MetroDialog
import io.github.takahashirinta.kanesumi.controls.MetroProgressIndicator
import io.github.takahashirinta.kanesumi.controls.MetroTextField
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroColors
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText
import io.github.takahashirinta.kanesumi.core.theme.MetroTypography

/**
 * 库页「歌单」tab（v2.3.0 · A/B）。
 *
 * ## 信息架构（任务书 3.1 / 3.2）
 *
 * **按音源分区，三块，各自独立、不合并**：
 *
 * | 区块 | 内容 | 来源 |
 * |---|---|---|
 * | 本地歌单 | 可编辑、可混装音源、只加不减 + tombstone | 本地 prefs |
 * | ncm | 新建入口 + 云端歌单网格 | `PlaylistApi.getUserPlaylists` |
 * | qm | **歌单列表直接平铺** | `QqPlaylistRepository.loadList` |
 *
 * ## 「QQ 歌单一步可达」是怎么做到的（与 v2.2.0 的差别）
 *
 * v2.2.0 的库页里 QQ 歌单是一个**入口行**（`QqPlaylistEntryRow`，v2.3.0 已删），点进去才是列表 ——
 * 「看 QQ 歌单」要两步。本版把**列表本身**放进这一页：`PlaylistCell` 直接渲染，
 * 点击才进入（只读的）详情。入口行因此退役（本文件不再引用它）。
 *
 * ## 为什么整页是**一个** `LazyVerticalGrid`
 *
 * 三个区块的高度都不知道（本地歌单数量本地可变、两个远程源各自可能为空/加载中/报错），
 * 而「`LazyColumn` 里嵌 `LazyVerticalGrid`」在 Compose 里是非法的（同向嵌套滚动 +
 * 无限高度约束）。所以用**一个**网格：区块标题与整行条目都用 `GridItemSpan(maxLineSpan)`
 * 占满整行 —— 三种不同宽度的内容共存在同一个滚动容器里，滚动 / fling / `contentPadding`
 * 都只有一份。
 *
 * ## v2.6.0 · P1：布局切换（卡片式 / 列表式）—— **容器一个都不换，只换 `columns`**
 *
 * [PlaylistCell] shares the card and row layouts across sources.
 *
 * 为什么不写成 `if (list) LazyColumn else LazyVerticalGrid`（探针
 * `docs/verification/v2.6.0/probe-layout-switch.md` §8 的结论）：本页**没有**向
 * 滚容器传 `state`，两个容器各自 `rememberLazyGridState` ⇒ 换容器直接丢滚动位置；
 * 更糟的是把它包在调用点上会连 `remember { PlaylistLoadCoordinator() }` 与
 * `qqHasLoadedOnce` 一起重置，**真的会重发一次 QQ 歌单请求** ——
 * 那正好违反「切换后不刷新数据」（任务书 5.1）。
 *
 * 三个区块**统一**用同一个模式（任务书 5.1「两个源统一使用同一布局」）。
 * 探针 §(e) 查明这一页其实是**三个**源（本地那一段也是网格），
 * 所以「统一」按三段做 —— 只统一两段会留下一个半切换的页面。
 *
 * ## v2.6.0 · P2：三个区块各自**手动**折叠
 *
 * 折叠状态**从 prefs 读**（[LibrarySectionFoldSetting]），不是 `remember` ——
 * 本页被 `LibraryScreen` 的 `AnimatedContent(targetState = selectedCategory)` 包裹，
 * 切走再切回会卸载整棵子树，只放 `remember` 里的状态会静默展开
 * （用户看到的是「我收起来的又自己打开了」）。
 *
 * 折叠**只由点击触发**：这个文件里没有任何一处会在读取数据后改写折叠状态
 * （[LibrarySectionFold] 也没有提供那种 API）。「不自动折叠」因此是结构性的，
 * 而不是一句要靠人遵守的注释。
 *
 * 折叠 QQ 区块**不会**停掉它的 `LaunchedEffect` 加载（探针 §Q7）：本仓库的闸门是
 * **tab 级**的（`LibraryScreen` 只在 `selectedCategory == 1` 时组合本页），
 * 按折叠态去 gate 可见容器里的加载没有先例，而展开后要等一次网络往返
 * 会违反「先渲染、绝不空白 + 加载」的既有模式。
 */
@Composable
fun LibraryPlaylistsTab(
    localPlaylists: List<LocalPlaylist>,
    neteasePlaylists: List<PlaylistApi.PlaylistInfo>,
    isLoadingNetease: Boolean,
    neteaseError: String?,
    onRetryNetease: () -> Unit,
    onCreateNetease: () -> Unit,
    onNeteaseClick: (PlaylistApi.PlaylistInfo) -> Unit,
    onPlayNetease: (Long) -> Unit,
    onLocalClick: (LocalPlaylist) -> Unit,
    onCreateLocal: () -> Unit,
    onQqClick: (Playlist) -> Unit,
    // v2.6.0 · P1：布局模式。由 LibraryScreen 从 prefs 读出并回写，
    // 本 composable 只负责渲染 + 上报切换意图（单一职责，也让 prefs 那侧可单测）。
    layout: PlaylistLayout = PlaylistLayout.CARD,
    onLayoutChange: (PlaylistLayout) -> Unit = {},
    // v2.6.0 · P2：三个区块的折叠状态。同上，状态的归属在 LibraryScreen。
    fold: LibrarySectionFold = LibrarySectionFold.ALL_EXPANDED,
    onToggleSection: (LibrarySection) -> Unit = {},
    onLoginNetease: (() -> Unit)? = null,
) {
    val strings = LocalStrings.current
    val colors = LocalMetroColors.current
    val typography = LocalMetroTypography.current
    val context = LocalContext.current
    // 本地歌单的「第一首歌封面」缓存：按 playlistKey.tag 记，进页面只读一次。
    val localCovers = remember { androidx.compose.runtime.mutableStateMapOf<String, String?>() }

    // ---- QQ 歌单：本页自己加载（与 v2.2.0 删除的 QQ 歌单列表页同一套闸门与仓库，不另写一条数据路径）----
    val coordinator = remember { PlaylistLoadCoordinator() }
    var qqPlaylists by remember { mutableStateOf<List<Playlist>>(emptyList()) }
    var qqLoading by remember { mutableStateOf(false) }
    var qqFailure by remember { mutableStateOf<PlaylistHardFailure?>(null) }
    var qqDegradation by remember { mutableStateOf<PlaylistDegradation?>(null) }
    var qqHasLoadedOnce by remember { mutableStateOf(false) }
    var qqReloadTick by remember { mutableIntStateOf(0) }
    val ownerId = remember { QqPlaylistRepository.currentOwnerId(context) }

    LaunchedEffect(ownerId, qqReloadTick) {
        if (qqLoading) return@LaunchedEffect
        qqLoading = true
        coordinator.onOwnerChanged(ownerId)
        val load = coordinator.beginList(ownerId)
        val result = QqPlaylistRepository.loadList(forceRefresh = qqReloadTick > 0)
        // 账号在请求飞行期间变过 ⇒ 整包丢弃（v2.2.0 的世代闸门，原样复用）。
        if (coordinator.isCurrent(load)) {
            when (result) {
                is PlaylistResult.Data -> {
                    coordinator.accept(load, result.outcome.data.size)
                    qqPlaylists = result.outcome.data
                    qqDegradation = result.outcome.degradation
                    qqFailure = null
                }
                is PlaylistResult.Failed -> {
                    coordinator.fail(load, result.reason.toReason())
                    qqFailure = result.reason
                    qqDegradation = null
                }
            }
            qqHasLoadedOnce = true
        }
        qqLoading = false
    }

    val qqOrdered = remember(qqPlaylists) {
        qqPlaylists.filter { it.isFavorite } +
            qqPlaylists.filter { it.isOwned && !it.isFavorite } +
            qqPlaylists.filter { !it.isOwned }
    }
    val qqNeedLogin = qqFailure == PlaylistHardFailure.NeedLogin

    val listMode = layout == PlaylistLayout.LIST
    // 列表式下**每个条目都必须是整行**。格子条目因此把 span 显式改成整行；
    // 整行条目沿用 `maxLineSpan`（列表式下它恰好等于 1，两种模式都自洽）。
    val collapsedLocal = fold.isCollapsed(LibrarySection.LOCAL)
    val collapsedNetease = fold.isCollapsed(LibrarySection.NETEASE)
    val collapsedQq = fold.isCollapsed(LibrarySection.QQMUSIC)

    LazyVerticalGrid(
        columns = if (listMode) GridCells.Fixed(1) else GridCells.Adaptive(minSize = 136.dp),
        modifier = Modifier.fillMaxSize(),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalArrangement = Arrangement.spacedBy(if (listMode) 0.dp else 6.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = BottomOverlayInsetDp),
        flingBehavior = rememberMetroFlingBehavior(),
    ) {
        // ==================================================== 顶部：布局切换
        // v2.6.0 · P1。放在**所有区块之前**、且**不受任何折叠影响** ——
        // 若把它放进某个区块里，收起那个区块会把切换按钮一起收掉，
        // 用户就再也没法切回卡片式（一个把出口藏在门后的死锁）。
        item(key = "hdr-layout", span = { GridItemSpan(maxLineSpan) }) {
            PlaylistLayoutSwitch(layout = layout, onLayoutChange = onLayoutChange)
        }

        // ============================================================ 本地歌单
        item(key = "hdr-local", span = { GridItemSpan(maxLineSpan) }) {
            SectionHeader(
                text = strings.localPlaylistSectionTitle,
                collapsed = collapsedLocal,
                count = localPlaylists.size,
                onToggle = { onToggleSection(LibrarySection.LOCAL) },
            ) {
                if (!collapsedLocal && localPlaylists.isNotEmpty()) {
                    AddPlaylistButton(strings.localPlaylistNew, onCreateLocal)
                }
            }
        }
        if (!collapsedLocal) {
            if (localPlaylists.isEmpty()) {
                item(key = "local-create", span = { GridItemSpan(maxLineSpan) }) {
                    val animated = Modifier.fillMaxWidth().animateItem(
                        fadeInSpec = tween(150, easing = MetroDefault),
                        placementSpec = tween(220, easing = MetroDefault),
                        fadeOutSpec = tween(120, easing = MetroDefault),
                    )
                    Row(animated.arrisSurface(emphasized = true)
                        .clickable(role = Role.Button, onClick = onCreateLocal).padding(16.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                        Box(Modifier.size(48.dp).background(colors.primary, AppShapes.full),
                            contentAlignment = Alignment.Center) {
                            MetroIcon(Icons.Default.Add, null, tint = colors.onPrimary, sizeDp = 26.dp)
                        }
                        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                            MetroText(strings.localPlaylistNew, color = colors.onBackground,
                                style = typography.bodyLarge.copy(fontWeight = FontWeight.Bold))
                            MetroText(strings.localPlaylistEmpty, color = colors.onSurfaceVariant,
                                style = typography.bodySmall)
                        }
                    }
                }
            }
            items(localPlaylists, key = { "local-" + it.key.tag }, span = { gridSpan(listMode || localPlaylists.size == 1) }) { pl ->
                // 本地歌单没有远端封面：取第一首可见歌的专辑图（每张歌单只读一次，按 tag 缓存）。
                val cover by produceState(localCovers[pl.key.tag], pl.key.tag) {
                    if (localCovers.containsKey(pl.key.tag)) return@produceState
                    val first = LocalPlaylistRepository.read(context, pl.key).second
                        .firstOrNull { it.isVisible }?.song?.album?.picUrl
                    localCovers[pl.key.tag] = first
                    value = first
                }
                PlaylistCell(
                    title = pl.name,
                    subtitle = if (pl.hasRemoteSource) strings.localPlaylistSync else strings.localPlaylistLocalBadge,
                    single = localPlaylists.size == 1,
                    listMode = listMode,
                    cover = cover,
                    modifier = Modifier.fillMaxWidth().animateItem(
                        fadeInSpec = tween(150, easing = MetroDefault),
                        placementSpec = tween(220, easing = MetroDefault),
                        fadeOutSpec = tween(120, easing = MetroDefault),
                    ),
                    onClick = { onLocalClick(pl) },
                )
            }
        }

        // ============================================================== ncm
        item(key = "hdr-netease", span = { GridItemSpan(maxLineSpan) }) {
            SectionHeader(
                text = strings.sourceNetease,
                collapsed = collapsedNetease,
                count = neteasePlaylists.size,
                onToggle = { onToggleSection(LibrarySection.NETEASE) },
            ) {
                if (!collapsedNetease && neteasePlaylists.isNotEmpty()) {
                    AddPlaylistButton(strings.playlistNew, onCreateNetease)
                }
            }
        }
        if (!collapsedNetease) {
            when {
                isLoadingNetease && neteasePlaylists.isEmpty() -> {
                    item(key = "ne-loading", span = { GridItemSpan(maxLineSpan) }) {
                        Box(Modifier.fillMaxWidth().height(72.dp), contentAlignment = Alignment.Center) {
                            MetroProgressIndicator(color = colors.primary)
                        }
                    }
                }
                neteaseError != null && neteasePlaylists.isEmpty() -> {
                    item(key = "ne-error", span = { GridItemSpan(maxLineSpan) }) {
                        Row(Modifier.fillMaxWidth().arrisSurface()
                            .padding(start = 16.dp, end = 6.dp, top = 6.dp, bottom = 6.dp),
                            verticalAlignment = Alignment.CenterVertically) {
                            MetroText(neteaseError, modifier = Modifier.weight(1f),
                                color = colors.onSurfaceVariant, style = typography.bodyMedium)
                            Box(Modifier.clip(AppShapes.full).clickable(role = Role.Button,
                                onClick = onLoginNetease ?: onRetryNetease)
                                .heightIn(min = 48.dp).padding(horizontal = 10.dp),
                                contentAlignment = Alignment.Center) {
                                MetroText(if (onLoginNetease == null) strings.retry else strings.loginHint,
                                    color = arrisAccentInk(), style = typography.bodyMedium.copy(fontWeight = FontWeight.Bold))
                            }
                        }
                    }
                }
                neteasePlaylists.isEmpty() -> {
                    item(key = "ne-empty", span = { GridItemSpan(maxLineSpan) }) {
                        SectionHint(strings.noPlaylists, colors, typography)
                    }
                }
                else -> {
                    items(neteasePlaylists, key = { "ne-" + it.id }, span = { gridSpan(listMode || neteasePlaylists.size == 1) }) { pl ->
                        PlaylistCell(
                            title = pl.name,
                            subtitle = strings.trackCount(pl.trackCount),
                            cover = pl.coverImgUrl,
                            single = neteasePlaylists.size == 1,
                            listMode = listMode,
                            modifier = Modifier.fillMaxWidth().animateItem(
                                fadeInSpec = tween(150, easing = MetroDefault),
                                placementSpec = tween(220, easing = MetroDefault),
                                fadeOutSpec = tween(120, easing = MetroDefault),
                            ),
                            onClick = { onNeteaseClick(pl) },
                            onPlay = { onPlayNetease(pl.id) },
                        )
                    }
                }
            }
        }

        // ============================================================ qm
        item(key = "hdr-qq", span = { GridItemSpan(maxLineSpan) }) {
            SectionHeader(strings.sourceQqMusic, collapsedQq, qqOrdered.size,
                onToggle = { onToggleSection(LibrarySection.QQMUSIC) }) {
                Box(
                    modifier = Modifier
                        .size(48.dp).clip(AppShapes.full)
                        .clickable(enabled = !qqLoading, role = Role.Button) { qqReloadTick++ },
                    contentAlignment = Alignment.Center,
                ) {
                    MetroIcon(
                        imageVector = Icons.Default.Refresh,
                        contentDescription = strings.playlistRefresh,
                        tint = colors.primary,
                        sizeDp = 18.dp,
                    )
                }
            }
        }
        if (!collapsedQq) {
            qqDegradation?.let { deg ->
                item(key = "qq-degraded", span = { GridItemSpan(maxLineSpan) }) {
                    SectionHint(
                        text = when (deg) {
                            PlaylistDegradation.OFFLINE -> strings.playlistOffline
                            PlaylistDegradation.NEED_LOGIN -> strings.playlistLoginExpired
                            PlaylistDegradation.TRUNCATED -> strings.playlistTruncated
                        },
                        colors = colors,
                        typography = typography,
                    )
                }
            }
            when {
                !qqHasLoadedOnce && qqLoading -> {
                    item(key = "qq-loading", span = { GridItemSpan(maxLineSpan) }) {
                        Box(Modifier.fillMaxWidth().height(72.dp), contentAlignment = Alignment.Center) {
                            MetroProgressIndicator(color = colors.primary)
                        }
                    }
                }
                // 空状态必须**分两种**（任务书 3.1）：「未登录」与「暂无歌单」是两件事 ——
                // 后者是已登录但这个账号确实没有歌单，前者是还没登录，出口完全不同。
                qqNeedLogin -> {
                    item(key = "qq-need-login", span = { GridItemSpan(maxLineSpan) }) {
                        SectionHint(strings.playlistLoginRequired, colors, typography)
                    }
                }
                qqOrdered.isEmpty() -> {
                    item(key = "qq-empty", span = { GridItemSpan(maxLineSpan) }) {
                        SectionHint(
                            if (qqFailure != null) strings.playlistLoadFailed else strings.playlistEmpty,
                            colors,
                            typography,
                        )
                    }
                }
                else -> {
                    items(qqOrdered, key = { "qq-" + it.key.tag }, span = { gridSpan(listMode || qqOrdered.size == 1) }) { pl ->
                        PlaylistCell(
                            title = pl.name,
                            subtitle = when {
                                !listMode -> strings.trackCount(pl.trackCount)
                                pl.isFavorite -> strings.playlistTrackCount(pl.trackCount) + " · " + strings.playlistFavorite
                                else -> strings.playlistTrackCount(pl.trackCount)
                            },
                            cover = pl.coverUrl,
                            single = qqOrdered.size == 1,
                            listMode = listMode,
                            modifier = Modifier.fillMaxWidth().animateItem(
                                fadeInSpec = tween(150, easing = MetroDefault),
                                placementSpec = tween(220, easing = MetroDefault),
                                fadeOutSpec = tween(120, easing = MetroDefault),
                            ),
                            onClick = { onQqClick(pl) },
                        )
                    }
                }
            }
        }
    }
}

/**
 * 格子条目在列表式下必须占满整行。
 *
 * 列表式用的是 `GridCells.Fixed(1)`，所以 `maxLineSpan == 1` ——
 * 这个函数的两种模式其实给出同一个结果（1）。**保留这个函数而不是直接写死
 * `GridItemSpan(1)`**，是为了让「列数与 span 必须一致」这条耦合留在**一处**：
 * 将来若把列表式的列数改成 2，只有这里需要跟着改，而写死的 `GridItemSpan(1)`
 * 会静默做出一个挤在左半边的「列表」。
 */
private fun LazyGridItemSpanScope.gridSpan(listMode: Boolean): GridItemSpan =
    GridItemSpan(if (listMode) maxLineSpan else 1)

private fun PlaylistHardFailure.toReason(): PlaylistLoadCoordinator.Reason = when (this) {
    PlaylistHardFailure.NeedLogin -> PlaylistLoadCoordinator.Reason.NEED_LOGIN
    PlaylistHardFailure.Network -> PlaylistLoadCoordinator.Reason.NETWORK
    PlaylistHardFailure.NotFound -> PlaylistLoadCoordinator.Reason.NOT_FOUND
    is PlaylistHardFailure.Other -> PlaylistLoadCoordinator.Reason.NETWORK
}

/** Only the heading toggles the section. The neighbouring action remains independent. */
@Composable
private fun SectionHeader(
    text: String,
    collapsed: Boolean,
    count: Int,
    onToggle: () -> Unit,
    endAction: @Composable () -> Unit,
) {
    val colors = LocalMetroColors.current
    val type = LocalMetroTypography.current
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Row(Modifier.weight(1f).clickable(role = Role.Button, onClick = onToggle)
            .heightIn(min = 52.dp).padding(vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically) {
            MetroText(text, modifier = Modifier.weight(1f), color = colors.onBackground,
                style = type.titleMedium.copy(fontWeight = FontWeight.Bold))
            SectionFoldAction(collapsed, count, type)
        }
        endAction()
    }
}

@Composable
private fun AddPlaylistButton(label: String, onClick: () -> Unit) {
    val colors = LocalMetroColors.current
    Box(Modifier.size(48.dp).clip(AppShapes.full).clickable(role = Role.Button, onClick = onClick),
        contentAlignment = Alignment.Center) {
        Box(Modifier.size(34.dp).background(colors.primary.copy(alpha = .12f), AppShapes.full),
            contentAlignment = Alignment.Center) {
            MetroIcon(Icons.Default.Add, label, tint = arrisAccentInk(), sizeDp = 23.dp)
        }
    }
}

@Composable
private fun SectionHint(text: String, colors: MetroColors, typography: MetroTypography) {
    Box(modifier = Modifier.fillMaxWidth().padding(top = 2.dp, bottom = 8.dp)) {
        MetroText(text, color = colors.onSurfaceVariant, style = typography.bodySmall)
    }
}

/**
 * 折叠状态的**可见指示**（v2.6.0 · P2）。
 *
 * **不用 `Icons.ExpandMore` 之类的箭头**：本仓库的图标语义表里没有「展开/收起」
 * （探针 §6 的检索结果：`expandVertically`/`shrinkVertically` 全仓 0 命中），
 * 引入一个新箭头只会多一个要维护的约定，而文字本来就最清楚。
 *
 * 收起时显示**数量**（「展开全部 N 个」）而不是只写「已收起」：
 * 用户要能判断「值不值得展开」，而不带数字的「已收起」回答不了这个问题。
 */
@Composable
private fun SectionFoldAction(
    collapsed: Boolean,
    count: Int,
    typography: MetroTypography,
) {
    val strings = LocalStrings.current
    Spacer(Modifier.width(8.dp))
    MetroText(
        if (collapsed) strings.playlists.sectionExpandAll(count) else strings.playlists.sectionCollapse,
        color = arrisAccentInk(),
        style = typography.bodySmall,
    )
}

/**
 * v2.6.0 · P1：布局切换按钮（列表式 / 卡片式）。
 *
 * 两个**互斥**的小按钮，当前模式高亮。用互斥按钮而不是一个 toggle：
 * toggle 的图标只能表达「点它会变成什么」，而用户在点之前想要的是
 * 「现在是什么」—— 两个按钮同时回答了这两个问题。
 *
 * 文案**不复用**其他功能的词（AGENTS.md v2.1.3 规则 10「跨功能的文案不要复用」）：
 * `playlists.layoutCard` / `playlists.layoutList` 是这一处独有的两条。
 */
@Composable
private fun PlaylistLayoutSwitch(
    layout: PlaylistLayout,
    onLayoutChange: (PlaylistLayout) -> Unit,
) {
    val strings = LocalStrings.current
    val colors = LocalMetroColors.current
    val typography = LocalMetroTypography.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .selectableGroup(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.End,
    ) {
        // 顺序 = 「列表式 → 卡片式」，与 `PlaylistLayout` 的声明顺序无关，
        // 是 UI 上的从左到右。两个按钮的图标形状本身说明了它们是什么。
        LayoutSwitchChip(
            icon = Icons.AutoMirrored.Filled.ViewList,
            label = strings.playlists.layoutList,
            selected = layout == PlaylistLayout.LIST,
            colors = colors,
            typography = typography,
            onClick = { onLayoutChange(PlaylistLayout.LIST) },
        )
        Spacer(Modifier.width(6.dp))
        LayoutSwitchChip(
            icon = Icons.Default.GridView,
            label = strings.playlists.layoutCard,
            selected = layout == PlaylistLayout.CARD,
            colors = colors,
            typography = typography,
            onClick = { onLayoutChange(PlaylistLayout.CARD) },
        )
    }
}

@Composable
private fun LayoutSwitchChip(
    icon: ImageVector,
    label: String,
    selected: Boolean,
    colors: MetroColors,
    typography: MetroTypography,
    onClick: () -> Unit,
) {
    val tint = if (selected) arrisAccentInk() else colors.onSurfaceVariant
    Row(
        modifier = Modifier.clip(AppShapes.full)
            .singleShotClick(role = Role.RadioButton, selected = selected, onClick = onClick)
            .heightIn(min = 48.dp)
            .padding(vertical = 6.dp)
            .then(if (selected) Modifier.background(colors.surfaceVariant, AppShapes.full) else Modifier)
            .padding(horizontal = 12.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        MetroIcon(
            imageVector = icon,
            contentDescription = null,
            tint = tint,
            sizeDp = 18.dp,
        )
        Spacer(Modifier.width(4.dp))
        MetroText(label, color = tint, style = typography.bodySmall)
    }
}

/** One item across local, ncm and qm. Only providers with an existing play callback
 * get a transport button. The outer target always opens the playlist. */
@Composable
private fun PlaylistCell(
    title: String,
    subtitle: String,
    cover: String?,
    single: Boolean,
    listMode: Boolean,
    modifier: Modifier,
    onClick: () -> Unit,
    onPlay: (() -> Unit)? = null,
) {
    val colors = LocalMetroColors.current
    val type = LocalMetroTypography.current
    val featured = single && !listMode
    val open = modifier.appPressScale()
        .then(if (featured) Modifier.arrisSurface(emphasized = true) else Modifier)
        .clickable(role = Role.Button, onClick = onClick)
    val labels: @Composable ColumnScope.() -> Unit = {
        MetroText(title, color = colors.onBackground,
            style = (if (listMode || featured) type.bodyLarge else type.bodyMedium).copy(fontWeight = FontWeight.SemiBold),
            maxLines = 2, overflow = TextOverflow.Ellipsis)
        MetroText(subtitle, color = colors.onSurfaceVariant, style = type.bodySmall)
    }
    if (listMode || featured) {
        Row(open.padding(if (featured) PaddingValues(12.dp) else PaddingValues(vertical = 8.dp)),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            PlaylistArt(title, cover, Modifier.size(if (featured) 80.dp else 56.dp), AppShapes.small)
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp), content = labels)
            if (onPlay != null) PlaylistPlayButton(title, onPlay)
        }
    } else {
        Column(open.padding(bottom = 6.dp)) {
            Box(Modifier.fillMaxWidth().aspectRatio(1f)) {
                PlaylistArt(title, cover, Modifier.matchParentSize())
                if (onPlay != null) PlaylistPlayButton(title, onPlay,
                    Modifier.align(Alignment.BottomEnd).padding(4.dp))
            }
            Spacer(Modifier.height(8.dp))
            labels()
        }
    }
}

@Composable
private fun PlaylistPlayButton(title: String, onPlay: () -> Unit, modifier: Modifier = Modifier) {
    val colors = LocalMetroColors.current
    Box(modifier.size(48.dp).clip(AppShapes.full).clickable(role = Role.Button, onClick = onPlay),
        contentAlignment = Alignment.Center) {
        Box(Modifier.size(38.dp).background(colors.primary, AppShapes.full),
            contentAlignment = Alignment.Center) {
            MetroIcon(Icons.Default.PlayArrow, "${LocalStrings.current.playAllButton} · $title",
                tint = colors.onPrimary, sizeDp = 23.dp)
        }
    }
}

/** 「新建本地歌单」对话框。复用 Kanesumi 的 `MetroDialog` + `MetroTextField`。 */
@Composable
fun LocalPlaylistCreateDialog(
    onDismiss: () -> Unit,
    onCreate: (String) -> Unit,
) {
    val strings = LocalStrings.current
    val colors = LocalMetroColors.current
    val typography = LocalMetroTypography.current
    var name by remember { mutableStateOf("") }
    MetroDialog(onDismissRequest = onDismiss) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 14.dp)) {
            MetroText(
                strings.localPlaylistNew,
                color = colors.onBackground,
                style = typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
            )
            Spacer(Modifier.height(10.dp))
            MetroTextField(
                value = name,
                onValueChange = { name = it },
                placeholder = strings.localPlaylistNameHint,
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
            )
            Spacer(Modifier.height(12.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                Box(Modifier.clickable(onClick = onDismiss).padding(10.dp)) {
                    MetroText(strings.cancel, color = colors.onSurfaceVariant)
                }
                Spacer(Modifier.width(8.dp))
                Box(
                    Modifier
                        .clickable(enabled = name.isNotBlank()) { onCreate(name.trim()) }
                        .padding(10.dp),
                ) {
                    MetroText(
                        strings.localPlaylistCreate,
                        color = if (name.isNotBlank()) colors.primary else colors.onSurfaceVariant,
                    )
                }
            }
        }
    }
}
