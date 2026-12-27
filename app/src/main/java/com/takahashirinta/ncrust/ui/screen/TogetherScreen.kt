/*
 * Ncrust —— ncm 第三方客户端
 * 本文件属于本 Fork（Arris）的修改部分，Copyright (c) 2026 yaxiaiyuting，GPLv3。
 */

package com.takahashirinta.ncrust.ui.screen

import androidx.activity.compose.BackHandler
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.heightIn
import com.takahashirinta.ncrust.ui.theme.AppShapes
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.liveRegion
import com.takahashirinta.ncrust.ui.components.MetroIconButtonSurface
import com.takahashirinta.ncrust.ui.components.RecordSleeve
import com.takahashirinta.ncrust.ui.components.SoundBars
import com.takahashirinta.ncrust.ui.components.arrisAccentInk
import com.takahashirinta.ncrust.ui.components.fittedTabSize
import com.takahashirinta.ncrust.ui.components.widestBoldLabel
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.i18n.browse
import com.takahashirinta.ncrust.ui.i18n.rooms
import com.takahashirinta.ncrust.ui.components.ArrisButton
import com.takahashirinta.ncrust.ui.components.ArrisSegmentedTabs
import com.takahashirinta.ncrust.ui.components.arrisSurface
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.takahashirinta.ncrust.listen.RoomDirectory
import com.takahashirinta.ncrust.listen.RoomSummary
import com.takahashirinta.ncrust.listen.TogetherPrefs
import com.takahashirinta.ncrust.listen.TogetherSession
import com.takahashirinta.ncrust.listen.TogetherSessionStatus
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.MetroText
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * 一起听。未连接时优先展示邀请和输入框，进房后展示房间码、成员和会话反馈。
 *
 * 房主的播放状态每秒广播一次；成员收到后按 [com.takahashirinta.ncrust.listen.FollowPolicy]
 * 跟随。
 */
@Composable
fun TogetherScreen(onBack: () -> Unit) {
    val strings = LocalStrings.current
    val text = strings.rooms
    val scope = rememberCoroutineScope()
    val ctx = androidx.compose.ui.platform.LocalContext.current

    var code by remember { mutableStateOf("") }
    // 中继地址可改：workers.dev 在国内不可达，必须允许换成自定义域名/自建中继
    var base by remember { mutableStateOf(TogetherPrefs.base(ctx)) }
    var editingBase by remember { mutableStateOf(false) }
    var baseDraft by remember { mutableStateOf(base) }
    // 固定 IP 只对「域名被污染」有意义（典型就是 *.workers.dev）。
    // 换成自有域名后 DNS 是干净的，再钉旧 IP 只会连到被阻断的地址 ——
    // 实测表现就是 WebSocket 直接失败、界面报 -1。
    var ips by remember {
        mutableStateOf(
            TogetherPrefs.ips(ctx).takeIf { TogetherPrefs.base(ctx).contains("workers.dev") }.orEmpty(),
        )
    }
    var ipsDraft by remember { mutableStateOf(ips.joinToString(",")) }
    var rooms by remember { mutableStateOf<List<RoomSummary>>(emptyList()) }
    var scanning by remember { mutableStateOf(false) }
    var mode by remember { mutableStateOf(TransportMode.Relay) }

    val status by TogetherSession.status.collectAsState()
    val room by TogetherSession.roomId.collectAsState()
    val invitation by TogetherSession.invitation.collectAsState()
    val host by TogetherSession.isHost.collectAsState()
    val members by TogetherSession.members.collectAsState()
    val diag by TogetherSession.diag.collectAsState()
    val nextUp by TogetherSession.nextUp.collectAsState()

    fun copy(invite: String) {
        val clip = ctx.getSystemService(android.content.Context.CLIPBOARD_SERVICE)
            as android.content.ClipboardManager
        clip.setPrimaryClip(android.content.ClipData.newPlainText("Arris ${strings.browse.together}", invite))
        TogetherSessionStatus.note(text.copied)
    }

    fun scan() {
        if (scanning) return
        scanning = true
        scope.launch {
            // 必须切 IO：rememberCoroutineScope() 默认主线程，直接发 HTTP 会抛
            // NetworkOnMainThreadException，UI 上只显示"扫描失败：null"。
            val list = runCatching { withContext(Dispatchers.IO) { RoomDirectory.scan(base, ips) } }
            withContext(Dispatchers.Main) {
                scanning = false
                list.onSuccess { rooms = it }
                    .onFailure { e ->
                        val why = when (e) {
                            is java.net.SocketException,
                            is java.net.SocketTimeoutException,
                            is java.net.UnknownHostException -> "${text.unreachable} (${e.javaClass.simpleName})"
                            else -> "${text.failed} (${e.message ?: e.javaClass.simpleName})"
                        }
                        TogetherSessionStatus.note("$why  ${text.alternative}")
                    }
            }
        }
    }

    val state = TogetherUi(code, base, editingBase, baseDraft, ipsDraft, rooms, scanning, mode,
        status, room, invitation, host, members, diag, nextUp)
    val actions = TogetherActions(
        back = onBack,
        code = { code = it.filterNot(Char::isWhitespace).take(160) },
        mode = { mode = it },
        copyInvite = {
            invitation?.takeIf { it == TogetherSession.invitation.value }?.let(::copy)
        },
        leave = { TogetherSession.leave() },
        scan = { scan() },
        create = {
            when (mode) {
                TransportMode.Relay -> {
                    code = TogetherSession.create(base, ips)
                }
                TransportMode.Lan -> TogetherSession.createLan()?.let {
                    code = it
                    copy(it)
                }
                TransportMode.P2p -> scope.launch {
                    val c = withContext(Dispatchers.IO) { TogetherSession.createP2p() }
                    if (c != null) {
                        code = c
                        copy(c)
                    }
                }.let { }
            }
        },
        join = {
            when (mode) {
                TransportMode.Relay -> if (code.isNotBlank()) TogetherSession.join(base, code, ips)
                    else TogetherSessionStatus.note(text.code)
                TransportMode.Lan -> if (code.contains(':')) TogetherSession.joinLan(code)
                    else TogetherSessionStatus.note(text.address)
                TransportMode.P2p -> if (code.contains('#')) {
                    scope.launch { withContext(Dispatchers.IO) { TogetherSession.joinP2p(code) } }
                } else TogetherSessionStatus.note("${text.token} · 192.0.2.1:5678#123456")
            }
        },
        joinRoom = { r -> code = r.roomId; TogetherSession.join(base, r.roomId, ips) },
        toggleEdit = { editingBase = !editingBase; baseDraft = base; ipsDraft = ips.joinToString(",") },
        base = { baseDraft = it }, ips = { ipsDraft = it },
        save = {
            base = TogetherPrefs.normalize(baseDraft)
            TogetherPrefs.setBase(ctx, base); TogetherPrefs.setIps(ctx, ipsDraft)
            ips = TogetherPrefs.ips(ctx); editingBase = false
            TogetherSessionStatus.note(text.updated)
        },
        reset = {
            base = TogetherPrefs.DEFAULT_BASE
            TogetherPrefs.setBase(ctx, base); TogetherPrefs.setIps(ctx, "")
            ips = emptyList(); editingBase = false
            TogetherSessionStatus.note(text.restored)
        },
    )
    BackHandler(onBack = onBack)
    TogetherContent(state, actions)
}

/** Rendering snapshots carry values only; all remembered state and IO stay in TogetherScreen. */
private data class TogetherUi(val code: String, val base: String, val editingBase: Boolean,
    val baseDraft: String, val ipsDraft: String, val rooms: List<RoomSummary>, val scanning: Boolean,
    val mode: TransportMode, val status: String, val room: String, val invitation: String?, val host: Boolean,
    val members: Int, val diag: List<String>, val nextUp: String?)

private class TogetherActions(val back: () -> Unit, val code: (String) -> Unit,
    val mode: (TransportMode) -> Unit, val copyInvite: () -> Unit, val leave: () -> Unit,
    val scan: () -> Unit, val create: () -> Unit, val join: () -> Unit,
    val joinRoom: (RoomSummary) -> Unit, val toggleEdit: () -> Unit,
    val base: (String) -> Unit, val ips: (String) -> Unit, val save: () -> Unit, val reset: () -> Unit)

@Composable
private fun TogetherContent(state: TogetherUi, actions: TogetherActions) {
    val c = LocalMetroColors.current
    val strings = LocalStrings.current
    val text = strings.rooms
    Box(Modifier.fillMaxSize().background(c.background), contentAlignment = Alignment.TopCenter) {
        Column(
            Modifier.widthIn(max = 680.dp).fillMaxSize().statusBarsPadding().navigationBarsPadding()
                .imePadding().verticalScroll(rememberScrollState()).padding(horizontal = 18.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                MetroIconButtonSurface(Icons.AutoMirrored.Filled.ArrowBack, strings.back, actions.back)
                val size = if (LocalDensity.current.fontScale > 1.25f) 21.sp else 26.sp
                MetroText(strings.browse.together, color = c.onBackground, modifier = Modifier.semantics { heading() },
                    style = TextStyle(fontSize = size, lineHeight = size * 1.24f, fontWeight = FontWeight.Bold))
            }
            if (state.room.isBlank()) {
                InvitationBanner(text.invite)
                if (state.status != TogetherSession.IDLE_STATUS) SessionFeedback(state.status)
            } else {
                RoomStatusCard(state, actions)
            }
            BoxWithConstraints(Modifier.fillMaxWidth()) {
                val labels = listOf(text.relay, text.lan, "P2P")
                ArrisSegmentedTabs(
                    items = labels,
                    selected = state.mode.ordinal,
                    onSelect = { actions.mode(TransportMode.entries[it]) },
                    labelSize = fittedTabSize(labels, maxWidth / labels.size - 10.dp, 14.sp),
                )
            }
            if (state.room.isBlank()) RoomInviteField(state, actions.code)
            TransportControls(state, actions)
            AvailableRooms(state.rooms, actions.joinRoom)
            SectionLabel(text.settings)
            RelaySettingsPanel(state, actions)
            Hint(text.privacy)
            if (state.diag.isNotEmpty()) {
                SectionLabel(text.diag)
                state.diag.forEach { Hint(it) }
            }
            Spacer(Modifier.height(24.dp))
        }
    }
}

@Composable
private fun InvitationBanner(message: String) {
    val c = LocalMetroColors.current
    BoxWithConstraints(Modifier.fillMaxWidth().arrisSurface(emphasized = true).padding(16.dp)) {
        val compact = maxWidth < 290.dp || LocalDensity.current.fontScale > 1.25f
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Column(Modifier.weight(1f)) {
                if (!compact) {
                    SoundBars(Modifier.size(62.dp, 20.dp), arrisAccentInk())
                    Spacer(Modifier.height(9.dp))
                }
                MetroText(message, color = c.onBackground, style = TextStyle(
                    fontSize = if (compact) 14.sp else 16.sp, lineHeight = 23.sp, fontWeight = FontWeight.Medium,
                ))
            }
            RecordSleeve(Modifier.width(if (compact) 68.dp else 112.dp))
        }
    }
}

@Composable
private fun SessionFeedback(message: String) {
    MetroText(message, color = LocalMetroColors.current.onSurfaceVariant,
        modifier = Modifier.semantics { liveRegion = LiveRegionMode.Polite },
        style = TextStyle(fontSize = 14.sp, lineHeight = 21.sp))
}

@Composable
private fun RoomStatusCard(s: TogetherUi, a: TogetherActions) {
    val c = LocalMetroColors.current
    val text = LocalStrings.current.rooms
    Column(Modifier.fillMaxWidth().arrisSurface(emphasized = true).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            SoundBars(Modifier.size(42.dp, 18.dp), arrisAccentInk())
            val online = "${text.online} · ${s.members}"
            MetroText(if (s.host) "${text.host} · $online" else online, color = arrisAccentInk(),
                style = TextStyle(fontSize = 13.sp, fontWeight = FontWeight.Medium))
        }
        MetroText(if (s.host) (s.invitation ?: s.room) else s.room, color = c.onBackground,
            style = TextStyle(fontSize = 20.sp, lineHeight = 28.sp, fontWeight = FontWeight.SemiBold))
        SessionFeedback(s.status)
        s.nextUp?.takeIf { it.isNotBlank() }?.let {
            MetroText("${text.next} · $it", color = arrisAccentInk(), style = TextStyle(fontSize = 13.sp))
        }
        if (s.invitation != null) ActionRow(text.copy to a.copyInvite, text.leave to a.leave)
        else TextAction(text.leave, onClick = a.leave)
    }
}

private enum class TransportMode { Relay, Lan, P2p }

@Composable
private fun RoomInviteField(s: TogetherUi, change: (String) -> Unit) {
    val c = LocalMetroColors.current
    val text = LocalStrings.current.rooms
    val format = when (s.mode) {
        TransportMode.Relay -> text.code
        TransportMode.Lan -> text.address
        TransportMode.P2p -> text.token
    }
    BasicTextField(s.code, onValueChange = change, singleLine = true,
        textStyle = TextStyle(fontSize = 17.sp, color = c.onBackground, fontFamily = FontFamily.Monospace),
        cursorBrush = SolidColor(c.primary),
        modifier = Modifier.fillMaxWidth().semantics { contentDescription = text.field },
        decorationBox = { inner ->
            Box(Modifier.fillMaxWidth().arrisSurface()
                .heightIn(min = 56.dp).padding(16.dp), contentAlignment = Alignment.CenterStart) {
                if (s.code.isEmpty()) MetroText(format, color = c.onSurfaceVariant,
                    style = TextStyle(fontSize = 15.sp, lineHeight = 21.sp))
                inner()
            }
        })
}

@Composable
private fun TransportControls(s: TogetherUi, a: TogetherActions) {
    val text = LocalStrings.current.rooms
    ActionRow(text.create to a.create, text.join to a.join, primaryFirst = s.code.isBlank())
    Hint(when (s.mode) {
        TransportMode.Relay -> text.relayHint
        TransportMode.Lan -> text.lanHint
        TransportMode.P2p -> text.p2pHint
    })
    if (s.mode == TransportMode.Relay) TextAction(if (s.scanning) text.scanning else text.scan, onClick = a.scan)
}

@Composable
private fun AvailableRooms(rooms: List<RoomSummary>, join: (RoomSummary) -> Unit) {
    if (rooms.isEmpty()) return
    val c = LocalMetroColors.current
    val text = LocalStrings.current.rooms
    SectionLabel(text.rooms)
    rooms.forEach { room ->
        Column(Modifier.fillMaxWidth().arrisSurface()
            .clickable(role = Role.Button) { join(room) }.padding(16.dp)) {
            MetroText(room.roomId, color = c.onBackground, style = TextStyle(fontSize = 18.sp, fontWeight = FontWeight.SemiBold))
            MetroText("${text.host} ${room.host.ifBlank { "?" }} · ${text.online} ${room.members}",
                color = c.onSurfaceVariant, style = TextStyle(fontSize = 13.sp, lineHeight = 21.sp))
        }
    }
}

@Composable
private fun RelaySettingsPanel(s: TogetherUi, a: TogetherActions) {
    val c = LocalMetroColors.current
    val text = LocalStrings.current.rooms
    Column(Modifier.fillMaxWidth().arrisSurface().padding(16.dp)) {
        Column(Modifier.fillMaxWidth().heightIn(min = 48.dp)
            .clickable(role = Role.Button, onClick = a.toggleEdit), verticalArrangement = Arrangement.Center) {
            MetroText(if (s.editingBase) text.collapse else text.edit, color = arrisAccentInk(),
                style = TextStyle(fontSize = 14.sp, lineHeight = 22.sp, fontWeight = FontWeight.Medium))
            if (!s.editingBase) Hint(s.base)
        }
        if (s.editingBase) {
            @Composable
            fun Field(value: String, label: String, onValue: (String) -> Unit) {
                BasicTextField(value, onValueChange = onValue, singleLine = true,
                    textStyle = TextStyle(fontSize = 14.sp, color = c.onBackground),
                    cursorBrush = SolidColor(c.primary),
                    modifier = Modifier.fillMaxWidth().heightIn(min = 48.dp)
                        .background(c.background.copy(alpha = .55f), AppShapes.small).padding(12.dp)
                        .semantics { contentDescription = label })
            }
            Field(s.baseDraft, text.base, a.base)
            Spacer(Modifier.height(8.dp))
            Hint(text.ipHint)
            Field(s.ipsDraft, text.fixed, a.ips)
            Spacer(Modifier.height(12.dp))
            ActionRow(text.save to a.save, text.reset to a.reset)
        }
    }
}

@Composable
private fun SectionLabel(text: String) {
    MetroText(text, color = LocalMetroColors.current.onBackground, modifier = Modifier.semantics { heading() },
        style = TextStyle(fontSize = 16.sp, fontWeight = FontWeight.SemiBold))
}

@Composable
private fun Hint(text: String) {
    MetroText(text, color = LocalMetroColors.current.onSurfaceVariant,
        style = TextStyle(fontSize = 13.sp, lineHeight = 21.sp))
}

@Composable
private fun TextAction(label: String, onClick: () -> Unit) {
    Box(Modifier.clickable(role = Role.Button, onClick = onClick).heightIn(min = 48.dp)
        .padding(horizontal = 4.dp, vertical = 8.dp), contentAlignment = Alignment.CenterStart) {
        MetroText(label, color = arrisAccentInk(), style = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.Medium))
    }
}

@Composable
private fun ActionRow(
    left: Pair<String, () -> Unit>,
    right: Pair<String, () -> Unit>,
    primaryFirst: Boolean = true,
) {
    BoxWithConstraints(Modifier.fillMaxWidth()) {
        val gap = 10.dp
        // Include the horizontal padding on both sides of each ArrisButton.
        val button = widestBoldLabel(listOf(left.first, right.first), 14.sp) + 38.dp
        if (button * 2 + gap <= maxWidth) {
            Row(horizontalArrangement = Arrangement.spacedBy(gap)) {
                ArrisButton(left.first, Modifier.weight(1f), primary = primaryFirst, onClick = left.second)
                ArrisButton(right.first, Modifier.weight(1f), primary = !primaryFirst, onClick = right.second)
            }
        } else {
            Column(verticalArrangement = Arrangement.spacedBy(gap)) {
                ArrisButton(left.first, Modifier.fillMaxWidth(), primary = primaryFirst, onClick = left.second)
                ArrisButton(right.first, Modifier.fillMaxWidth(), primary = !primaryFirst, onClick = right.second)
            }
        }
    }
}
