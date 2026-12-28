package com.takahashirinta.ncrust.ui

import com.takahashirinta.ncrust.ui.components.windowLight
import androidx.activity.ComponentActivity
import androidx.compose.animation.core.Animatable
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.LibraryMusic
import androidx.compose.material.icons.filled.BarChart
import androidx.compose.material.icons.filled.Person
import androidx.compose.ui.graphics.graphicsLayer
import com.takahashirinta.ncrust.ui.player.TrayLayout
import androidx.compose.material.icons.filled.Search
import com.takahashirinta.ncrust.ui.i18n.browse
import com.takahashirinta.ncrust.ui.i18n.rooms
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.i18n.en
import com.takahashirinta.ncrust.ui.i18n.languagePresets
import com.takahashirinta.ncrust.ui.i18n.RecognitionText
import com.takahashirinta.ncrust.recognize.RecogMatch
import com.takahashirinta.ncrust.ui.screen.RecognitionMatchRow
import com.takahashirinta.ncrust.stats.StatsSnapshot
import com.takahashirinta.ncrust.stats.StatsMath
import com.takahashirinta.ncrust.ui.screen.StatsContent
import java.util.TimeZone
import com.takahashirinta.ncrust.ui.i18n.zhCN
import com.takahashirinta.ncrust.ui.screen.LibraryScreen
import com.takahashirinta.ncrust.ui.screen.LibraryPlaylistsTab
import com.takahashirinta.ncrust.ui.screen.LibrarySectionFold
import com.takahashirinta.ncrust.ui.screen.LocalPlaylistDetailScreen
import com.takahashirinta.ncrust.ui.screen.PlaylistLayout
import com.takahashirinta.ncrust.local.LocalPlaylist
import com.takahashirinta.ncrust.local.LocalPlaylistRepository
import com.takahashirinta.ncrust.ui.settings.PREFS_SETTINGS
import com.takahashirinta.ncrust.ui.settings.SettingsGroup
import com.takahashirinta.ncrust.ui.settings.WidgetSettings
import android.appwidget.AppWidgetHost
import android.appwidget.AppWidgetManager
import android.content.ComponentName
import com.takahashirinta.ncrust.ui.widget.NcrustWidgetProvider
import com.takahashirinta.ncrust.network.PlaylistApi
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.filled.People
import androidx.compose.runtime.*
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import androidx.test.platform.app.InstrumentationRegistry
import com.takahashirinta.ncrust.NcrustApplication
import com.takahashirinta.ncrust.R
import com.takahashirinta.ncrust.cache.ContentCache
import com.takahashirinta.ncrust.cache.OfflineAudioCache
import com.takahashirinta.ncrust.cache.OfflineLibrary
import com.takahashirinta.ncrust.cache.OfflineKeys
import com.takahashirinta.ncrust.ui.screen.OfflineLibraryTab
import com.takahashirinta.ncrust.ui.screen.OfflineCacheManagerDialog
import com.takahashirinta.ncrust.library.SearchHistoryManager
import com.takahashirinta.ncrust.lyric.LrcLine
import com.takahashirinta.ncrust.lyric.LrcWord
import com.takahashirinta.ncrust.network.NetworkAvailability
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.network.model.AlbumItem
import com.takahashirinta.ncrust.network.model.ArtistItem
import com.takahashirinta.ncrust.ui.components.*
import com.takahashirinta.ncrust.ui.player.PlayerCard
import com.takahashirinta.ncrust.ui.player.PlayerCardCallbacks
import com.takahashirinta.ncrust.ui.player.PlayerLayout
import com.takahashirinta.ncrust.ui.player.SlimProgressBar
import com.takahashirinta.ncrust.ui.player.motion.MotionPrefs
import com.takahashirinta.ncrust.ui.screen.HomeScreen
import com.takahashirinta.ncrust.ui.screen.RecognizeScreen
import com.takahashirinta.ncrust.ui.screen.SearchScreen
import com.takahashirinta.ncrust.ui.screen.TogetherScreen
import com.takahashirinta.ncrust.listen.TogetherSession
import java.net.InetAddress
import java.net.ServerSocket
import com.takahashirinta.ncrust.ui.screen.UserScreen
import com.takahashirinta.ncrust.ui.screen.WidgetLyricModePicker
import com.takahashirinta.ncrust.ui.theme.*
import com.takahashirinta.ncrust.ui.theme.color.CoverPalette
import io.github.takahashirinta.kanesumi.core.theme.MetroTheme
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeFalse
import org.junit.Rule
import org.junit.Test
import java.io.File

/** Offline component review on a fresh emulator. No account, recognition submission, or room creation. */
class ArrisVisualReviewTest {
    @get:Rule val compose = createAndroidComposeRule<ComponentActivity>()
    private val song get() = SongItem(id = -383L, name = "喜欢的音乐，留在身边", artists = listOf(ArtistItem(name = "Arris · 本地视觉样例")),
        album = AlbumItem(name = "界面验证", picUrl = "android.resource://com.takahashirinta.ncrust/${R.drawable.tux_listener}"), duration = 208000L)

    private fun show(
        dark: Boolean = false, scale: Float = 1f, themeIndex: Int = 0,
        palette: CoverPalette? = null, content: @Composable () -> Unit,
    ) {
        compose.activityRule.scenario.onActivity {
            WindowCompat.setDecorFitsSystemWindows(it.window, false)
            WindowCompat.getInsetsController(it.window, it.window.decorView).apply {
                isAppearanceLightStatusBars = !dark; isAppearanceLightNavigationBars = !dark
            }
        }
        compose.setContent {
            val density = LocalDensity.current
            val configuration = LocalConfiguration.current
            CompositionLocalProvider(LocalDensity provides Density(density.density, scale),
                LocalHeightClass provides heightClassFor(configuration.screenHeightDp.toFloat())) {
                NcrustTheme(primaryColor = themeColorPresets[themeIndex].color, isDark = dark, coverPalette = palette) {
                    MetroTheme(LocalNcrustColors.current.toMetroColors(dark), ArrisMetroTypography) {
                        Box(Modifier.fillMaxSize().background(LocalNcrustColors.current.background)) { content() }
                    }
                }
            }
        }
        compose.waitForIdle()
    }
    private fun showTab(dark: Boolean = false, scale: Float = 1f, content: @Composable () -> Unit) {
        show(dark, scale) {
            Box(Modifier.fillMaxSize().windowLight().systemBarsPadding()) { content() }
        }
    }

    private fun screenshot(name: String, node: SemanticsNodeInteraction = compose.onRoot()) {
        compose.waitForIdle()
        val target = InstrumentationRegistry.getInstrumentation().targetContext
        val out = File(target.getExternalFilesDir(null), "ui-review/$name.png")
        out.parentFile?.mkdirs()
        val bitmap = node.captureToImage().asAndroidBitmap()
        try { out.outputStream().use { bitmap.compress(android.graphics.Bitmap.CompressFormat.PNG, 100, it) } }
        finally { bitmap.recycle() }
    }
    @Test fun recognitionIdleAndLoginHint() {
        show { RecognizeScreen(onBack = {}) }
        compose.onNodeWithText("开始识别").performScrollTo().assertIsDisplayed().performClick()
        compose.onNodeWithText("请先登录网易云音乐，再开始识别。").assertExists()
        screenshot("recognition-light")
    }
    @Test fun recognitionDarkLargeFont() {
        show(dark = true, scale = 1.5f) { RecognizeScreen(onBack = {}) }
        compose.onNodeWithText("听歌识曲").assertIsDisplayed()
        compose.onNodeWithText("开始识别").assertIsDisplayed()
        screenshot("recognition-dark-large-font")
    }

    @Test fun translatedRecognitionKeepsSourceAndActionVisibleWithoutScrolling() {
        var locale by mutableStateOf(en)
        show(dark = true, scale = 1.6f, themeIndex = 2) {
            CompositionLocalProvider(LocalStrings provides locale) {
                Box(Modifier.widthIn(max = 320.dp).heightIn(max = 660.dp)) { RecognizeScreen(onBack = {}) }
            }
        }
        for (preset in languagePresets) {
            compose.runOnIdle { locale = preset.strings }
            assertFullLabel(locale.browse.recognize)
            assertFullLabel(RecognitionText.MIC.text(locale))
            assertFullLabel(RecognitionText.DEVICE.text(locale))
            assertFullLabel(RecognitionText.START.text(locale))
        }
        compose.runOnIdle { locale = en }
        compose.onNodeWithText("Microphone").assertIsSelected()
        compose.onNodeWithText("Device audio").performClick().assertIsSelected()
        compose.onNodeWithText(RecognitionText.KEEP_PLAYING.text(en)).assertIsDisplayed()
        assertFullLabel(RecognitionText.BUDGET.text(en), singleLine = true)
        screenshot("recognition-device-english-large")
        compose.onNodeWithText("Start listening").assertIsDisplayed().performClick()
        compose.onNodeWithText(RecognitionText.LOGIN.text(en)).assertIsDisplayed()
        compose.runOnIdle { locale = zhCN }
        compose.onNodeWithText("系统声音").assertIsSelected()
        compose.onNodeWithText("请先登录网易云音乐，再开始识别。").assertIsDisplayed()
        compose.onNodeWithText(RecognitionText.DEVICE_INFO.text(zhCN)).performScrollTo().assertIsDisplayed()
    }

    @Test fun recognitionResultNamesAndSeparatesPlayAndLongPressSearch() {
        val match = RecogMatch("清晨的回声", "本地样例", "松林")
        var plays = 0
        var searches = 0
        showTab {
            RecognitionMatchRow(match, { plays++ }, { searches++ })
        }
        val card = compose.onNodeWithText(match.title).assertHasClickAction()
        val semantics = card.fetchSemanticsNode().config
        assertTrue(semantics[SemanticsActions.OnClick].label == "播放")
        assertTrue(semantics[SemanticsActions.OnLongClick].label == zhCN.tabSearch)
        card.performTouchInput { longClick() }
        compose.runOnIdle { assertTrue(plays == 0 && searches == 1) }
        card.performTouchInput { click() }
        compose.runOnIdle { assertTrue(plays == 1 && searches == 1) }
    }
    @Test fun togetherTransportAndAddress() {
        show { TogetherScreen {} }
        compose.onNodeWithText("局域网", useUnmergedTree = true).performClick()
        compose.onNodeWithContentDescription("房间邀请或地址").performTextInput("192.168.1.8:4567")
        compose.onNodeWithText("192.168.1.8:4567").assertExists()
        androidx.test.espresso.Espresso.closeSoftKeyboard()
        screenshot("together-lan-input")
        compose.onNodeWithText("P2P", useUnmergedTree = true).performClick()
        compose.onNodeWithContentDescription("房间邀请或地址").performTextClearance()
        compose.onNodeWithContentDescription("房间邀请或地址").performTextInput("203.0.113.7:4567#123456")
        compose.onNodeWithText("203.0.113.7:4567#123456").assertExists()
    }
    @Test fun reopeningLanRoomCopiesItsAddressAndDropsItOnLeave() {
        org.junit.Assume.assumeTrue(InstrumentationRegistry.getArguments().getString("clipboardAvd") == "true")
        val clipboard = compose.activity.getSystemService(android.content.ClipboardManager::class.java)
        ServerSocket(0, 1, InetAddress.getByName("127.0.0.1")).use { server ->
            val address = "127.0.0.1:${server.localPort}"
            server.soTimeout = 3_000
            try {
                assertTrue(TogetherSession.joinLan(address))
                server.accept().use {
                    show { TogetherScreen {} }
                    compose.onNodeWithText("复制邀请").performClick()
                    compose.runOnIdle {
                        assertTrue(clipboard.primaryClip?.getItemAt(0)?.text?.toString() == address)
                    }
                    compose.onNodeWithText("退出房间").performClick()
                    compose.runOnIdle { assertTrue(TogetherSession.invitation.value == null) }
                    compose.onNodeWithText("复制邀请").assertDoesNotExist()
                    compose.onNodeWithContentDescription("房间邀请或地址").assertIsDisplayed()
                }
            } finally {
                TogetherSession.leave()
                compose.runOnIdle {
                    if (clipboard.primaryClip?.getItemAt(0)?.text?.toString() == address) clipboard.clearPrimaryClip()
                }
            }
        }
    }

    @Test fun togetherDark() {
        show(dark = true) { TogetherScreen {} }
        compose.onNodeWithText("一起听").assertIsDisplayed()
        compose.onNodeWithText("未连接").assertDoesNotExist()
        compose.onNodeWithText("创建房间").assertIsDisplayed().assertHasClickAction()
        compose.onNodeWithText("加入房间").assertIsDisplayed().assertHasClickAction()
        screenshot("together-dark")
    }

    @Test fun togetherLocalizedActionsAndRelayEditingOnNarrowScreens() {
        var locale by mutableStateOf(en)
        var backedOut = false
        show(dark = false, scale = 1.6f, themeIndex = 2) {
            CompositionLocalProvider(LocalStrings provides locale) {
                Box(Modifier.widthIn(max = 320.dp).heightIn(max = 660.dp)) {
                    TogetherScreen { backedOut = true }
                }
            }
        }
        for (preset in languagePresets) {
            compose.runOnIdle { locale = preset.strings }
            val text = locale.rooms
            compose.onNodeWithText(locale.browse.together).performScrollTo()
            assertFullLabel(locale.browse.together)
            assertFullLabel(text.invite)
            for (label in listOf(text.relay, text.lan, "P2P", text.create, text.join)) {
                compose.onNodeWithText(label).performScrollTo()
                assertFullLabel(label, singleLine = true)
            }
            compose.onNodeWithContentDescription(text.field).assert(hasSetTextAction())
        }
        compose.runOnIdle { locale = en }
        compose.onNodeWithText(en.browse.together).performScrollTo()
        compose.onNodeWithText("Relay").assertIsSelected()
        screenshot("together-english-large")
        compose.onNodeWithText("LAN").performClick().assertIsSelected()
        compose.onNodeWithText(en.rooms.address).assertIsDisplayed()
        compose.onNodeWithText("P2P").performClick().assertIsSelected()
        compose.onNodeWithText(en.rooms.token).assertIsDisplayed()
        compose.onNodeWithText(en.rooms.edit).performScrollTo().performClick()
        for (label in listOf(en.rooms.base, en.rooms.fixed)) {
            compose.onNodeWithContentDescription(label).performScrollTo().assert(hasSetTextAction())
        }
        for (label in listOf(en.rooms.save, en.rooms.reset)) {
            compose.onNodeWithText(label).performScrollTo()
            assertFullLabel(label, singleLine = true)
        }
        compose.onNodeWithText(en.rooms.collapse).performScrollTo().performClick()
        compose.onNodeWithContentDescription(en.rooms.base).assertDoesNotExist()
        androidx.test.espresso.Espresso.pressBack()
        compose.runOnIdle { assertTrue(backedOut) }
    }

    @Test fun togetherKeepsAUsefulErrorAboveTheInput() {
        try {
            TogetherSession.noteExternal("连接已中断")
            show { TogetherScreen {} }
            compose.onNodeWithText("连接已中断").assertIsDisplayed()
            compose.onNodeWithText("连接已中断").assert(
                SemanticsMatcher.expectValue(androidx.compose.ui.semantics.SemanticsProperties.LiveRegion,
                    androidx.compose.ui.semantics.LiveRegionMode.Polite),
            )
        } finally {
            TogetherSession.leave()
        }
    }
    @Test fun settingsLight() {
        var opened: SettingsGroup? = null
        showTab { UserScreen(onOpenSettingsGroup = { opened = it }) }
        compose.onNodeWithText(zhCN.browse.profileTab).assertIsDisplayed()
        screenshot("settings-light")
        compose.onNodeWithText(settingsGroupTitle(zhCN, SettingsGroup.ACCOUNT)).performClick()
        compose.runOnIdle { assertTrue(opened == SettingsGroup.ACCOUNT) }
    }

    @Test fun consumingTheWidgetHintElsewhereUpdatesAnOpenProfile() {
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        val prefs = context.getSharedPreferences(PREFS_SETTINGS, android.content.Context.MODE_PRIVATE)
        val previous = prefs.all[WidgetSettings.HINT_USED] as? Boolean
        try {
            prefs.edit().remove(WidgetSettings.HINT_USED).apply()
            var opened: SettingsGroup? = null
            showTab { UserScreen(onOpenSettingsGroup = { opened = it }) }
            val hint = compose.onNodeWithText(zhCN.widget.widgetAdd)
            compose.waitUntil(5_000) { compose.onAllNodesWithText(zhCN.widget.widgetAdd).fetchSemanticsNodes().isNotEmpty() }
            hint.assertIsDisplayed().assertHasClickAction()
            // The shortcut and settings page write this while the profile remains composed.
            compose.runOnIdle { prefs.edit().putBoolean(WidgetSettings.HINT_USED, true).apply() }
            hint.assertDoesNotExist()
            compose.onNodeWithText(zhCN.widget.widgetTitle).performScrollTo().assertIsDisplayed().performClick()
            compose.runOnIdle { assertTrue(opened == SettingsGroup.WIDGET) }
        } finally {
            val edit = prefs.edit()
            if (previous == null) edit.remove(WidgetSettings.HINT_USED)
            else edit.putBoolean(WidgetSettings.HINT_USED, previous)
            edit.apply()
        }
    }

    @Test fun widgetPlacedByLauncherBeforeUpgradeKeepsOnlyTheSettingsEntry() {
        org.junit.Assume.assumeTrue(InstrumentationRegistry.getArguments().getString("widgetHost") == "true")
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        val manager = AppWidgetManager.getInstance(context)
        val provider = ComponentName(context, NcrustWidgetProvider::class.java)
        org.junit.Assume.assumeTrue(manager.getAppWidgetIds(provider).isEmpty())
        val prefs = context.getSharedPreferences(PREFS_SETTINGS, 0)
        val previous = prefs.all[WidgetSettings.HINT_USED] as? Boolean
        val host = AppWidgetHost(context, 0x41524D)
        try {
            prefs.edit().remove(WidgetSettings.HINT_USED).apply()
            val id = host.allocateAppWidgetId()
            assertTrue(manager.bindAppWidgetIdIfAllowed(id, provider))
            compose.waitUntil(5_000) { prefs.getBoolean(WidgetSettings.HINT_USED, false) }
            // Emulate an upgrade from a build with a provider but no in-app pin action.
            prefs.edit().remove(WidgetSettings.HINT_USED).apply()
            var opened: SettingsGroup? = null
            showTab { UserScreen(onOpenSettingsGroup = { opened = it }) }
            compose.waitUntil(5_000) { prefs.getBoolean(WidgetSettings.HINT_USED, false) }
            compose.onNodeWithText(zhCN.widget.widgetAdd).assertDoesNotExist()
            compose.onNodeWithText(zhCN.widget.widgetTitle).performScrollTo().performClick()
            compose.runOnIdle { assertTrue(opened == SettingsGroup.WIDGET) }
            assertTrue(manager.getAppWidgetIds(provider).contentEquals(intArrayOf(id)))
        } finally {
            host.deleteHost()
            val edit = prefs.edit()
            if (previous == null) edit.remove(WidgetSettings.HINT_USED)
            else edit.putBoolean(WidgetSettings.HINT_USED, previous)
            edit.apply()
        }
    }

    private fun assertFullLabel(label: String, singleLine: Boolean = false) {
        compose.onNodeWithText(label, useUnmergedTree = true).assertIsDisplayed()
            .performSemanticsAction(SemanticsActions.GetTextLayoutResult) { getLayout ->
                val layouts = mutableListOf<TextLayoutResult>()
                assertTrue(getLayout(layouts))
                val layout = layouts.single()
                if (singleLine) assertTrue("Wrapped label: $label", layout.lineCount == 1)
                // BasicText semantics can report the parent's width for the paragraph
                // even when the label wraps its content. Check the actual lines instead.
                assertTrue("Clipped label: $label", !layout.multiParagraph.didExceedMaxLines &&
                    layout.multiParagraph.height <= layout.size.height + 1 &&
                    (0 until layout.lineCount).all { line ->
                        !layout.isLineEllipsized(line) &&
                            layout.getLineRight(line) - layout.getLineLeft(line) <= layout.size.width + 1
                    })
            }
    }

    @Test fun translatedSettingsTitlesFitANarrowProfileWithLargeText() {
        showTab(dark = true, scale = 1.6f) {
            CompositionLocalProvider(LocalStrings provides en) {
                Box(Modifier.widthIn(max = 320.dp)) { UserScreen() }
            }
        }
        for (group in listOf(SettingsGroup.APPEARANCE, SettingsGroup.PLAYBACK, SettingsGroup.WIDGET)) {
            val label = settingsGroupTitle(en, group)
            compose.onNodeWithText(label).performScrollTo().assertHasClickAction()
            assertFullLabel(label)
        }
        screenshot("profile-english-large")
    }

    @Test fun widgetModesStayReadableAndRetainTheSelectionAcrossLanguages() {
        var locale by mutableStateOf(en)
        var mode by mutableStateOf(WidgetSettings.FOLLOW)
        showTab(dark = true, scale = 1.6f) {
            CompositionLocalProvider(LocalStrings provides locale) {
                Box(Modifier.widthIn(max = 320.dp)) { WidgetLyricModePicker(mode) { mode = it } }
            }
        }
        for ((i, label) in en.widget.widgetModes.withIndex()) {
            compose.onNodeWithText(label).performClick().assertIsSelected()
            compose.runOnIdle { assertTrue(mode == WidgetSettings.modes[i]) }
            val hint = compose.onNodeWithText(en.widget.widgetModeHint)
            if (mode == WidgetSettings.FOLLOW || mode == WidgetSettings.WORD) hint.assertExists()
            else hint.assertDoesNotExist()
        }
        for (preset in languagePresets) {
            compose.runOnIdle { locale = preset.strings }
            for (label in locale.widget.widgetModes) assertFullLabel(label)
            compose.onNodeWithText(locale.widget.widgetModes.last()).assertIsSelected()
        }
    }

    @Test fun switchThumbAndLabelEachToggleOnlyOnceAndExposeTheState() {
        var enabled by mutableStateOf(true)
        var checked by mutableStateOf(false)
        val writes = mutableListOf<Boolean>()
        val label = zhCN.widget.widgetNextLine
        showTab(dark = true) {
            SettingSwitchRow(title = label, checked = checked, enabled = enabled, onCheckedChange = {
                checked = it
                writes += it
            })
        }
        val row = compose.onNodeWithText(label)
        row.assertIsOff().performTouchInput { click(centerRight - androidx.compose.ui.geometry.Offset(38.dp.toPx(), 0f)) }
        row.assertIsOn().performClick().assertIsOff()
        compose.runOnIdle { enabled = false }
        row.assertIsNotEnabled().performTouchInput { click(centerRight - androidx.compose.ui.geometry.Offset(38.dp.toPx(), 0f)) }
        compose.runOnIdle { assertTrue(writes == listOf(true, false)) }
    }

    @Test fun clearingOneSearchHistorySectionKeepsTheOtherSectionVisible() {
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        val prefs = context.getSharedPreferences("search_history", android.content.Context.MODE_PRIVATE)
        val album = "隔离测试专辑"
        val track = "隔离测试歌曲"
        val now = System.currentTimeMillis()
        prefs.edit().clear()
            .putString("songs", """[{"id":11,"title":"$track","timestamp":$now}]""")
            .putString("albums", """[{"id":22,"title":"$album","timestamp":$now}]""")
            .apply()
        try {
            showTab { SearchScreen(onSongClick = {}, onAlbumClick = {}, onArtistClick = {}) }
            compose.onNodeWithText(track).assertIsDisplayed()
            compose.onNodeWithText(album).assertIsDisplayed()
            val clearLabel = com.takahashirinta.ncrust.ui.i18n.zhCN.searchHistoryClear
            compose.onAllNodesWithText(clearLabel)[0].performClick()
            compose.onNodeWithText(track).assertDoesNotExist()
            compose.onNodeWithText(album).assertIsDisplayed()
            assertTrue(SearchHistoryManager.getSongs(context).isEmpty())
            assertTrue(SearchHistoryManager.getAlbums(context).single().title == album)
        } finally {
            prefs.edit().clear().apply()
        }
    }
    private fun withTestPlaylist(block: (LocalPlaylist, List<SongItem>) -> Unit) {
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        assumeFalse(NetworkAvailability.isOnline(context))
        val playlist = checkNotNull(LocalPlaylistRepository.createLocalOnly(context, "末班车开过雨后的山谷"))
        try {
            val songs = listOf("窗边的月亮", "High Tide at the Observatory", "灯影", "纸飞机", "已移除的曲目")
                .mapIndexed { i, name ->
                    val track = song.copy(id = 976_810L + i, name = name,
                        artists = listOf(ArtistItem(name = if (i % 2 == 1) "Quiet Pines" else "林间乐团")),
                        album = if (i % 2 == 1) AlbumItem(name = "月台", picUrl = "") else song.album)
                    checkNotNull(LocalPlaylistRepository.addTrack(context, playlist.key, track))
                    track
                }
            val last = LocalPlaylistRepository.read(context, playlist.key).second.last()
            checkNotNull(LocalPlaylistRepository.removeTrack(context, playlist.key, last.trackKey))
            block(playlist, songs.dropLast(1))
        } finally {
            check(LocalPlaylistRepository.deletePlaylist(context, playlist.key))
        }
    }

    @Test fun localPlaylistInDarkMode() = reviewLocalPlaylist(dark = true)
    @Test fun localPlaylistInLightMode() = reviewLocalPlaylist(dark = false)
    @Test fun narrowLocalPlaylistWithLongEnglishActions() = reviewLocalPlaylist(dark = true, narrow = true)
    @Test fun localPlaylistSelectsOnlyVisibleSongs() = reviewLocalPlaylist(dark = true, selectAll = true)

    @Test fun selectingFurtherDownKeepsBothTheActionsAndTheReadingPosition() = withTestPlaylist { playlist, _ ->
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        repeat(21) { index ->
            val item = song.copy(id = 976_900L + index, name = "月台 $index")
            checkNotNull(LocalPlaylistRepository.addTrack(context, playlist.key, item))
        }
        val palette = CoverPalette.fromSeed(0xff693d96.toInt(), isDark = true)
        show(dark = true, palette = palette) {
            CompositionLocalProvider(LocalStrings provides zhCN) {
                Box(Modifier.fillMaxSize().systemBarsPadding()) {
                    LocalPlaylistDetailScreen(playlist.key, onBack = { error("Back must exit selection first") },
                        onSongClick = { error("Long press must not play a song") })
                }
            }
        }
        compose.onNode(hasScrollToIndexAction()).performScrollToIndex(13)
        val target = compose.onNodeWithText("月台 9")
        target.assertIsDisplayed().performTouchInput { longClick() }
        target.assertIsSelected()
        compose.onNodeWithText(zhCN.playlists.selectionCount(1)).assertIsDisplayed()
        compose.onNodeWithContentDescription(zhCN.playlists.exitSelection).performTouchInput { click() }
        target.assertIsDisplayed()
        compose.onNodeWithText(zhCN.playAllButton).assertIsNotDisplayed()
    }

    private fun reviewLocalPlaylist(dark: Boolean, narrow: Boolean = false, selectAll: Boolean = false) =
        withTestPlaylist { playlist, songs ->
            val strings = if (narrow) en else zhCN
            val suffix = "$dark-$narrow"
            val plays = mutableListOf<List<Long>>()
            val menus = mutableListOf<Long>()
            showTab(dark, if (narrow) 1.55f else 1f) {
                CompositionLocalProvider(LocalStrings provides strings) {
                    Box(if (narrow) Modifier.width(320.dp) else Modifier.fillMaxSize()) {
                        LocalPlaylistDetailScreen(playlist.key, onBack = {},
                            onSongClick = { plays.add(listOf(it.id)) },
                            onReplaceAndPlay = { queue -> plays.add(queue.map { it.id }) },
                            onShowSongMenu = { track, _ -> menus.add(track.id) })
                    }
                }
            }
            val first = compose.onNodeWithText(songs.first().name)
            first.assertIsDisplayed()
            if (!selectAll) screenshot("local-$suffix")
            compose.onNodeWithText(strings.playAllButton).performTouchInput { click() }
            compose.onNodeWithContentDescription("${strings.playlists.moreActions} · ${songs.first().name}")
                .assertWidthIsAtLeast(48.dp).performTouchInput { click() }
            first.performTouchInput { click() }
            compose.runOnIdle {
                assertEquals(listOf(songs.map { it.id }, listOf(songs.first().id)), plays)
                assertEquals(listOf(songs.first().id), menus)
            }
            first.performTouchInput { longClick() }
            if (!selectAll) screenshot("local-select-$suffix")
            if (selectAll) {
                compose.onNodeWithText(strings.playlists.selectAll).performTouchInput { click() }
                screenshot("local-all")
                compose.onNodeWithText(strings.playlists.selectionCount(songs.size)).assertIsDisplayed()
            } else {
                assertFullLabel(strings.playlists.selectionCount(1))
                assertFullLabel(strings.localPlaylistRemoveTrack)
                first.assertIsSelected()
                compose.onNodeWithText(songs[1].name).assertIsNotSelected().performTouchInput { click() }
                compose.onNodeWithText(strings.playlists.selectionCount(2)).assertIsDisplayed()
            }
            compose.runOnIdle { assertEquals(2, plays.size) }
            androidx.test.espresso.Espresso.pressBack()
            compose.onNodeWithText(strings.playAllButton).assertIsDisplayed()
            compose.onNodeWithContentDescription(strings.localPlaylistSync).assertDoesNotExist()
            if (narrow) {
                val manage = compose.onNodeWithContentDescription("${strings.playlists.moreActions} · ${playlist.name}")
                for (option in listOf(strings.localPlaylistClear, strings.localPlaylistDelete)) {
                    manage.performTouchInput { click() }
                    assertFullLabel(option)
                    compose.onNodeWithText(option).performTouchInput { click() }
                    compose.onNodeWithText(strings.cancel).performScrollTo().performTouchInput { click() }
                    first.assertIsDisplayed()
                }
                val context = InstrumentationRegistry.getInstrumentation().targetContext
                val rows = LocalPlaylistRepository.read(context, playlist.key).second
                assertEquals(songs.map { it.id }, rows.filter { it.isVisible }.map { it.song?.id })
            }
        }

    @Test fun libraryPlaylistCardsAndRows() = reviewPlaylistShelf(false)
    @Test fun largeEnglishPlaylistCardsAndRows() = reviewPlaylistShelf(true)
    @Test fun lightPlaylistCardsAndRowsWithAnotherAccent() = reviewPlaylistShelf(false, dark = false)

    private fun reviewPlaylistShelf(narrow: Boolean, dark: Boolean = true) = withTestPlaylist { playlist, _ ->
        val strings = if (narrow) en else zhCN
        val cloud = listOf("清晨的渡口", "Friday at the Observatory", "岩岸").mapIndexed { i, title ->
            PlaylistApi.PlaylistInfo(976_830L + i, title, if (i == 1) song.album?.picUrl.orEmpty() else "",
                16 + 5 * i, 0L, 0, 0)
        }
        val actions = mutableListOf<String>()
        show(dark = dark, scale = if (narrow) 1.55f else 1f, themeIndex = if (dark) 0 else 2) {
            var layout by remember { mutableStateOf(PlaylistLayout.CARD) }
            var fold by remember { mutableStateOf(LibrarySectionFold.ALL_EXPANDED) }
            CompositionLocalProvider(LocalStrings provides strings) {
                Box(Modifier.systemBarsPadding().then(if (narrow) Modifier.width(320.dp) else Modifier.fillMaxSize())) {
                    LibraryPlaylistsTab(listOf(playlist), cloud, false, null, {}, { actions.add("create-cloud") },
                        onNeteaseClick = { actions.add("open-${it.id}") },
                        onPlayNetease = { actions.add("play-$it") },
                        onLocalClick = { actions.add("local") }, onCreateLocal = { actions.add("create-local") },
                        onQqClick = {}, layout = layout, onLayoutChange = { layout = it },
                        fold = fold, onToggleSection = { fold = fold.toggled(it) })
                }
            }
        }
        compose.onNodeWithText(playlist.name).assertIsDisplayed()
        val variant = if (dark) narrow.toString() else "light"
        screenshot("shelf-card-$variant")
        val first = cloud.first()
        val gridPlay = compose.onNodeWithContentDescription("${strings.playAllButton} · ${first.name}")
        compose.onNode(hasScrollToIndexAction()).performScrollToNode(
            hasContentDescription("${strings.playAllButton} · ${first.name}"))
        gridPlay.assertWidthIsAtLeast(48.dp).performTouchInput { click() }
        compose.onNode(hasScrollToIndexAction()).performScrollToIndex(0)
        compose.onNodeWithText(playlist.name).performTouchInput { click() }
        compose.onNodeWithContentDescription(strings.localPlaylistNew).performTouchInput { click() }
        compose.onNodeWithText(strings.localPlaylistSectionTitle).performTouchInput { click() }
        compose.onNodeWithText(playlist.name).assertDoesNotExist()
        compose.onNodeWithText(strings.localPlaylistSectionTitle).performTouchInput { click() }
        compose.onNodeWithText(playlist.name).assertIsDisplayed()
        compose.onNodeWithText(strings.playlists.layoutList).performTouchInput { click() }
        compose.onNodeWithText(strings.playlists.layoutList).assertIsSelected()
        screenshot("shelf-row-$variant")
        compose.onNodeWithContentDescription(strings.playlistNew).performTouchInput { click() }
        compose.onNode(hasScrollToIndexAction()).performScrollToNode(hasText(first.name))
        compose.onNodeWithText(first.name).performTouchInput { click() }
        val play = compose.onNodeWithContentDescription("${strings.playAllButton} · ${first.name}")
        play.performTouchInput { click() }
        compose.runOnIdle {
            assertEquals(listOf("play-${first.id}", "local", "create-local", "create-cloud", "open-${first.id}",
                "play-${first.id}"), actions)
        }
        play.assertWidthIsAtLeast(48.dp).assertHeightIsAtLeast(48.dp)
    }

    @Test fun libraryComponents() {
        show {
            Column(Modifier.fillMaxWidth().statusBarsPadding().padding(top = 20.dp)) {
                ArrisMasthead(
                    title = com.takahashirinta.ncrust.ui.i18n.zhCN.tabHome,
                    modifier = Modifier.padding(horizontal = 16.dp),
                )
                Row(Modifier.padding(16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    ArrisShortcut("听歌识曲", "留住偶然的旋律", Icons.Default.Mic, Modifier.weight(1f)) {}
                    ArrisShortcut("一起听", "分享同一个时刻", Icons.Default.People, Modifier.weight(1f), together = true) {}
                }
                SongCard(song = song, onClick = {})
            }
        }
        compose.onNodeWithText("听歌识曲").assertIsDisplayed()
        screenshot("shared-components-light")
    }

    @Test fun lateOfflineHomeSnapshotAppearsWithoutReentering() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        val strings = com.takahashirinta.ncrust.ui.i18n.zhCN
        val ready = MutableStateFlow(false)
        ContentCache.clearAll()
        try {
            showTab { HomeScreen(onSongClick = {}, localContentReady = ready) }
            compose.waitUntil(5_000L) {
                compose.onAllNodesWithText(strings.networkOfflineTitle).fetchSemanticsNodes().isNotEmpty()
            }
            compose.runOnIdle {
                ContentCache.homeNewSongs = listOf(song.copy(id = 707L, name = "离线新歌样例", album = null))
                ready.value = true
            }
            compose.waitUntil(3_000L) {
                compose.onAllNodesWithText("离线新歌样例").fetchSemanticsNodes().isNotEmpty()
            }
            compose.onNodeWithText("离线新歌样例").assertIsDisplayed()
        } finally {
            ContentCache.clearAll()
        }
    }

    @Test fun narrowEnglishLibraryKeepsActionsAndCategoriesWhole() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        var actions = 0
        showTab(dark = true, scale = 1.6f) {
            CompositionLocalProvider(LocalStrings provides en) {
                Box(Modifier.widthIn(max = 320.dp)) {
                    LibraryScreen(onSongClick = {}, onAlbumClick = {}, onPlayAlbum = {},
                        onOpenRecognize = { actions += 1 }, onOpenTogether = { actions += 10 })
                }
            }
        }
        for (label in listOf(en.browse.recognize, en.browse.together)) {
            assertFullLabel(label, singleLine = true)
            compose.onNodeWithText(label).performClick()
        }
        compose.runOnIdle { assertTrue(actions == 11) }
        for (category in listOf(en.categoryTracks, en.categoryPlaylists, en.categoryAlbums, en.categoryOffline)) {
            assertFullLabel(category, singleLine = true)
        }
        compose.onNodeWithText(en.categoryOffline).performClick().assertIsSelected()
    }

    @Test fun libraryActionsAndTabsStayReachable() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        val copy = zhCN.browse
        var actions = 0
        showTab(dark = true, scale = 1.3f) {
            LibraryScreen(
                onSongClick = {}, onAlbumClick = {}, onPlayAlbum = {},
                onOpenRecognize = { actions += 1 }, onOpenTogether = { actions += 10 },
                onOpenSearch = { actions += 100 },
            )
        }
        compose.onNodeWithText(copy.recognize).performClick()
        compose.onNodeWithText(copy.together).performClick()
        compose.onNodeWithText(zhCN.categoryTracks).assertIsSelected()
        compose.onNodeWithText(zhCN.categoryAlbums).performClick()
        compose.waitForIdle()
        compose.onNodeWithText(zhCN.categoryAlbums).assertIsSelected()
        compose.onNodeWithText(copy.findMusic).performScrollTo().performClick()
        compose.runOnIdle { assertTrue(actions == 111) }
        screenshot("library-albums-dark-large-font")
    }

    @Test fun recommendationSleeveSeparatesOpenAndPlay() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        val daily = listOf(song.copy(id = 771L, name = "青松与晨雾", album = null),
            song.copy(id = 772L, name = "日落海岸"))
        var opened: List<SongItem>? = null
        var playing: List<SongItem>? = null
        ContentCache.clearAll()
        try {
            ContentCache.homeDailySongs = daily
            ContentCache.toplistItems = listOf(
                PlaylistApi.PlaylistCard(91, "本周新声", "", trackCount = 18),
                PlaylistApi.PlaylistCard(92, "独立音乐", "", trackCount = 32),
            )
            showTab {
                HomeScreen(onSongClick = {}, onOpenDaily = { opened = it },
                    onPlayDailyAll = { playing = it }, onPlayFm = {}, localContentReady = remember { MutableStateFlow(true) })
            }
            compose.waitUntil(5_000L) {
                compose.onAllNodesWithText(zhCN.dailySongsTitle).fetchSemanticsNodes().isNotEmpty()
            }
            screenshot("home-daily")
            compose.onNodeWithText(zhCN.playAllButton).performClick()
            compose.runOnIdle { assertTrue(playing == daily && opened == null) }
            compose.onNodeWithText(zhCN.dailySongsTitle).performClick()
            compose.runOnIdle { assertTrue(opened == daily) }
        } finally {
            ContentCache.clearAll()
        }
    }

    @Test fun narrowSearchKeepsBothActionsAndTheHintReadable() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        var recognize = false
        var offline = false
        showTab(dark = true, scale = 1.6f) {
            CompositionLocalProvider(LocalStrings provides en) {
                Box(Modifier.widthIn(max = 320.dp)) {
                    SearchScreen(onSongClick = {}, onAlbumClick = {}, onArtistClick = {},
                        onOpenRecognize = { recognize = true }, onOpenOffline = { offline = true })
                }
            }
        }
        assertFullLabel(en.browse.findMusic, singleLine = true)
        assertFullLabel(en.browse.recognize, singleLine = true)
        assertFullLabel(en.offlineCacheTitle, singleLine = true)
        assertFullLabel(en.browse.offlineHint)
        screenshot("search-english-large")
        compose.onNodeWithText(en.browse.recognize).assertHasClickAction().performClick()
        compose.runOnIdle { assertTrue(recognize && !offline) }
        compose.onNodeWithText(en.offlineCacheTitle).performClick()
        compose.runOnIdle { assertTrue(offline) }
    }

    @Test fun searchFallbackAndClearAreIndependent() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        var requested = false
        var offlineRequested = false
        showTab {
            SearchScreen(onSongClick = {}, onAlbumClick = {}, onArtistClick = {},
                onOpenRecognize = { requested = true }, onOpenOffline = { offlineRequested = true })
        }
        compose.onNodeWithText(zhCN.offlineCacheTitle).performClick()
        compose.runOnIdle { assertTrue(offlineRequested && !requested) }
        compose.onNodeWithText(zhCN.browse.recognize).performClick()
        compose.runOnIdle { assertTrue(requested) }
        compose.onNode(hasSetTextAction()).performTextInput("晨光")
        compose.onNodeWithContentDescription(zhCN.clearSearchButton).performClick()
        compose.onNodeWithText(zhCN.searchPlaceholder).assertIsDisplayed()
    }

    @Test fun offlineRequestIsConsumedOnlyOnTheActiveTab() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        var active by mutableStateOf(false)
        var pending by mutableStateOf(true)
        var calls = 0
        showTab {
            LibraryScreen(onSongClick = {}, onAlbumClick = {}, onPlayAlbum = {},
                active = active, openOffline = pending,
                onOfflineOpened = { calls++; pending = false })
        }
        compose.onNodeWithText(zhCN.categoryTracks).assertIsSelected()
        compose.runOnIdle {
            assertTrue(calls == 0)
            active = true
        }
        compose.onNodeWithText(zhCN.categoryOffline).assertIsSelected()
        compose.onNodeWithText(zhCN.categoryTracks).performClick()
        compose.runOnIdle { active = false }
        compose.runOnIdle { active = true }
        compose.onNodeWithText(zhCN.categoryTracks).assertIsSelected()
        compose.runOnIdle { assertTrue(calls == 1) }
    }

    @Test fun playlistCreationAndLoginStaySeparate() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        var login = 0
        showTab {
            LibraryScreen(onSongClick = {}, onAlbumClick = {}, onPlayAlbum = {}, onRelogin = { login++ })
        }
        compose.onNodeWithText(zhCN.categoryPlaylists).performClick()
        compose.onNodeWithText(zhCN.loginHint).performScrollTo().performClick()
        compose.runOnIdle { assertTrue(login == 1) }
        compose.onNodeWithText(zhCN.localPlaylistNew).performScrollTo().performClick()
        compose.onNode(hasSetTextAction()).assertExists()
        compose.runOnIdle { assertTrue(login == 1) }
    }

    @Test fun switchingTheCompositionLocaleAlsoChangesLibraryActions() {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        var locale by mutableStateOf(zhCN)
        showTab {
            CompositionLocalProvider(LocalStrings provides locale) {
                LibraryScreen(onSongClick = {}, onAlbumClick = {}, onPlayAlbum = {}, onOpenSearch = {})
            }
        }
        compose.onNodeWithText(zhCN.browse.findMusic).assertIsDisplayed()
        compose.runOnIdle { locale = en }
        compose.onNodeWithText(zhCN.browse.findMusic).assertDoesNotExist()
        compose.onNodeWithText(en.browse.recognize).assertIsDisplayed()
        compose.onNodeWithText(en.browse.together).assertIsDisplayed()
        compose.onNodeWithText(en.browse.findMusic).assertIsDisplayed()
        screenshot("library-english")
    }

    @Test fun darkStatsKeepTheEmptyStateAndMethodReadableWithAnAlternateAccent() {
        show(dark = true, scale = 1.6f, themeIndex = 2) {
            CompositionLocalProvider(LocalStrings provides en) {
                Box(Modifier.widthIn(max = 320.dp).windowLight().systemBarsPadding()) {
                    StatsContent(StatsSnapshot.EMPTY, true) {}
                }
            }
        }
        compose.onNodeWithText(en.stats.empty).assertIsDisplayed()
        compose.onNodeWithText(en.stats.clearLabel).assertDoesNotExist()
        screenshot("stats-dark-english-large")
        for (line in listOf(en.stats.methodListen, en.stats.methodNoGenre)) {
            compose.onNode(hasScrollToIndexAction()).performScrollToNode(hasText(line))
            compose.onNodeWithText(line).assertIsDisplayed()
            assertFullLabel(line, singleLine = false)
        }
    }

    @Test fun statsRevealRealTotalsAndDescribeTheChart() {
        val dayKeys = StatsMath.recentDaySeries(emptyMap(), System.currentTimeMillis(), 14,
            TimeZone.getDefault()).map { it.dayKey }
        val ms = listOf(15, 25, 37, 0, 9, 45, 35, 38, 28, 0, 26, 17, 41, 33).map { it * 60_000L }
        val data = StatsSnapshot(totalMs = ms.sum(), totalPlays = 91, firstDayKey = dayKeys.first(),
            byDay = dayKeys.zip(ms).filter { it.second > 0L }.toMap())
        var snapshot by mutableStateOf(StatsSnapshot.EMPTY)
        var loaded by mutableStateOf(false)
        var clear = false
        showTab { StatsContent(snapshot, loaded) { clear = true } }
        compose.onNodeWithText(zhCN.stats.empty).assertDoesNotExist()
        compose.runOnIdle { loaded = true }
        compose.onNodeWithText(zhCN.stats.empty).assertIsDisplayed()
        compose.onNodeWithText(zhCN.stats.clearLabel).assertDoesNotExist()
        compose.runOnIdle { snapshot = data }
        compose.onNodeWithText("91").assertIsDisplayed()
        compose.onNodeWithText(zhCN.stats.activeDaysLabel).assertIsDisplayed()
        compose.onNodeWithContentDescription(dayKeys.last(), substring = true).assertExists()
        screenshot("stats-sample")
        compose.onNode(hasScrollToIndexAction()).performScrollToNode(hasText(zhCN.stats.clearLabel))
        compose.onNodeWithText(zhCN.stats.clearLabel).performClick()
        compose.runOnIdle { assertTrue(clear) }
    }

    @Test fun fiveEnglishTabsStayLegibleAtLargeFontScale() {
        val items = listOf(
            Icons.Default.Home to en.browse.discoverTab,
            Icons.Default.LibraryMusic to en.browse.library,
            Icons.Default.Search to en.tabSearch,
            Icons.Default.Person to en.browse.profileTab,
            Icons.Default.BarChart to en.browse.statsTab,
        )
        show(dark = true, scale = 1.6f) {
            val pager = rememberPagerState { items.size }
            Box(Modifier.statusBarsPadding().width(320.dp).height(56.dp)) {
                ArrisBottomNav(items, pager) { pager.requestScrollToPage(it) }
            }
        }
        items.forEachIndexed { index, (_, label) ->
            val tab = compose.onNodeWithText(label)
            if (index > 0) tab.performClick()
            tab.assertIsSelected()
            assertFullLabel(label, singleLine = true)
        }
    }

    @Test fun tabSelectionFollowsThePager() {
        show {
            val pager = rememberPagerState { 2 }
            Box(Modifier.fillMaxWidth().statusBarsPadding().height(56.dp)) {
                ArrisBottomNav(listOf(Icons.Default.Home to zhCN.tabHome, Icons.Default.Search to zhCN.tabSearch),
                    pager) { pager.requestScrollToPage(it) }
            }
        }
        compose.onNodeWithText(zhCN.tabHome).assertIsSelected()
        compose.onNodeWithText(zhCN.tabSearch).performClick()
        compose.onNodeWithText(zhCN.tabSearch).assertIsSelected()
        compose.onNodeWithText(zhCN.tabHome).assertIsNotSelected()
    }

    @Test fun collapsedPlayerHasSeparateTransportTargets() {
        val commands = mutableListOf<String>()
        val viewModel = (compose.activity.application as NcrustApplication).playback
        val original = viewModel.showPause.value
        viewModel.showPause.value = false
        try {
            checkTrayControls(viewModel, commands)
        } finally {
            viewModel.showPause.value = original
        }
    }

    private fun checkTrayControls(
        viewModel: com.takahashirinta.ncrust.ui.viewmodel.PlayerViewModel,
        commands: MutableList<String>,
    ) {
        MotionPrefs.setUiMotionEnabled(compose.activity, false)
        show {
            val density = LocalDensity.current
            val labels = zhCN.browse
            val pager = rememberPagerState(initialPage = 1) { 5 }
            BoxWithConstraints(Modifier.fillMaxSize()) {
                val barHeight = 56.dp
                val screenHeight = with(density) { maxHeight.toPx() }
                Box(Modifier.fillMaxSize().systemBarsPadding()) {
                    LibraryScreen(onSongClick = {}, onAlbumClick = {}, onPlayAlbum = {}, onOpenSearch = {})
                }
                val status = WindowInsets.statusBars.getTop(density)
                val nav = WindowInsets.navigationBars.getBottom(density)
                val shift = screenHeight - status - nav - with(density) {
                    (barHeight + TrayLayout.HEIGHT_DP.dp).toPx()
                }
                Box(Modifier.fillMaxSize().graphicsLayer { translationY = shift }) {
                    PlayerCard(song, viewModel, isPlaying = false, screenHeightPx = screenHeight,
                        progress = remember { Animatable(0f) }, totalDragDistancePx = screenHeight,
                        playbackQueue = listOf(song), currentQueueIndex = 0, playMode = 0,
                        callbacks = PlayerCardCallbacks(
                            // Playback intent drives the tray even while audio is buffering.
                            onPlayPause = { commands += "toggle"; viewModel.showPause.value = !viewModel.showPause.value },
                            onPlayPrevious = { commands += "previous" }, onPlayNext = { commands += "next" },
                            onDismiss = {},
                        ))
                }
                Box(Modifier.align(Alignment.BottomCenter).fillMaxWidth()
                    .arrisNavigationSurface().navigationBarsPadding().height(barHeight)) {
                    ArrisBottomNav(listOf(Icons.Default.Home to labels.discoverTab,
                        Icons.Default.LibraryMusic to labels.library, Icons.Default.Search to zhCN.tabSearch,
                        Icons.Default.Person to labels.profileTab, Icons.Default.BarChart to labels.statsTab),
                        pager) { pager.requestScrollToPage(it) }
                }
            }
        }
        compose.onNodeWithContentDescription(zhCN.prevButton).performClick()
        compose.onNodeWithContentDescription(zhCN.playButton).assertIsDisplayed().performClick()
        compose.onNodeWithContentDescription(zhCN.pauseButton).assertIsDisplayed()
        screenshot("library-tray")
        compose.onNodeWithContentDescription(zhCN.pauseButton).performClick()
        compose.onNodeWithContentDescription(zhCN.nextButton).performClick()
        compose.runOnIdle { assertTrue(commands == listOf("previous", "toggle", "toggle", "next")) }
    }

    private fun player(dark: Boolean, scale: Float, palette: CoverPalette? = null) {
        MotionPrefs.setUiMotionEnabled(compose.activity, false)
        show(dark, scale, palette = palette) {
            val density = LocalDensity.current
            BoxWithConstraints {
                PlayerCard(song = song, playerViewModel = (compose.activity.application as NcrustApplication).playback,
                    isPlaying = false, screenHeightPx = with(density) { maxHeight.toPx() },
                    progress = remember { Animatable(1f) }, totalDragDistancePx = with(density) { maxHeight.toPx() },
                    playbackQueue = listOf(song), currentQueueIndex = 0, playMode = 0,
                    callbacks = PlayerCardCallbacks(onPlayPause = {}, onDismiss = {}))
            }
        }
        val cover = compose.onNodeWithTag("player.cover", useUnmergedTree = true).fetchSemanticsNode().boundsInRoot
        val title = compose.onNodeWithTag("player.cover.title", useUnmergedTree = true)
            .assertIsDisplayed().fetchSemanticsNode().boundsInRoot
        assertTrue("Cover ${cover.bottom} crosses title ${title.top}", cover.bottom <= title.top)
        screenshot("player-${if (dark) "dark" else "light"}-scale-$scale")
    }
    @Test fun offlineListDark() = reviewCachedTracks(dark = true)
    @Test fun offlineListLight() = reviewCachedTracks(dark = false)
    @Test fun offlineListNarrow() = reviewCachedTracks(dark = true, narrow = true)
    @Test fun cacheManagerLastTrackStaysReachable() = reviewCachedTracks(dark = true, manager = true, narrow = true)
    @Test fun offlineDeleteConfirmationCannotFollowPlayback() = reviewCachedTracks(dark = true, changeSong = true)
    @Test fun cacheManagerAlsoDismissesDeletionOnTrackChange() =
        reviewCachedTracks(dark = true, changeSong = true, manager = true)

    @androidx.annotation.OptIn(androidx.media3.common.util.UnstableApi::class)
    private fun reviewCachedTracks(
        dark: Boolean, narrow: Boolean = false, changeSong: Boolean = false, manager: Boolean = false,
    ) {
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        val audio = context.assets.open("playback-regression-silence.wav").use { it.readBytes() }
        val cache = OfflineAudioCache.get(context)
        val titles = listOf("雨后山谷", "Friday at the Observatory", "松间小路", "末班车开过湖畔的旧站台", "纸灯笼", "First Light")
        val ids = titles.indices.map { 968_210L + it }
        check(cache.keys.none { OfflineKeys.songIdOf(it) in ids })
        val strings = if (narrow) en else zhCN
        val currentId = MutableStateFlow<Long?>(ids[1])
        val recordedAt = System.currentTimeMillis()
        var played: Long? = null
        try {
            ids.forEachIndexed { i, id ->
                val level = if (i % 2 == 0) "higher" else "lossless"
                val key = OfflineKeys.key(id, level)
                val length = audio.size / (i + 1)
                val hole = checkNotNull(cache.startReadWrite(key, 0, length.toLong()))
                try {
                    val file = cache.startFile(key, 0, length.toLong())
                    file.outputStream().use { it.write(audio, 0, length) }
                    cache.commitFile(file, length.toLong())
                } finally {
                    cache.releaseHoleSpan(hole)
                }
                OfflineLibrary.record(context, id, titles[i], if (i % 2 == 0) "林间乐团" else "Hana & Finn",
                    if (i % 3 == 0) song.album?.picUrl else null, 24_000L, key, level, recordedAt - i)
            }
            showTab(dark, if (narrow) 1.55f else 1f) {
                CompositionLocalProvider(LocalStrings provides strings) {
                    Box(if (narrow) Modifier.width(320.dp) else Modifier.fillMaxSize()) {
                        if (manager) OfflineCacheManagerDialog({}, currentId) { played = it?.id }
                        else OfflineLibraryTab(currentSongId = currentId) { played = it?.id }
                    }
                }
            }
            if (manager) {
                compose.waitUntil(6_000L) {
                    compose.onAllNodesWithText(strings.offlineCacheListTitle(titles.size)).fetchSemanticsNodes().isNotEmpty()
                }
                if (!changeSong) screenshot("manager-$narrow", compose.onNode(isDialog()))
                compose.onNode(hasScrollToIndexAction()).performScrollToNode(hasText(titles[0]))
            } else {
                compose.waitUntil(6_000L) { compose.onAllNodesWithText(titles[0]).fetchSemanticsNodes().isNotEmpty() }
            }
            if (changeSong) {
                val delete = compose.onNodeWithContentDescription("${strings.offlineCacheDeleteTrack} · ${titles[0]}")
                delete.assertHasClickAction().performTouchInput { click() }
                compose.onNodeWithText(strings.offlineCacheDeleteConfirm(titles[0])).assertIsDisplayed()
                compose.runOnIdle { currentId.value = ids[0] }
                compose.onNodeWithText(strings.offlineCacheDeleteConfirm(titles[0])).assertDoesNotExist()
                compose.runOnIdle { currentId.value = ids[1] }
                compose.onNodeWithText(strings.offlineCacheDeleteConfirm(titles[0])).assertDoesNotExist()
                assertTrue(cache.isCached(OfflineKeys.key(ids[0], "higher"), 0, 64))
                assertEquals(null, played)
                // A separate, explicit confirmation for an unselected item must still work.
                delete.performClick()
                compose.onNode(hasText(strings.offlineCacheDeleteTitle) and hasClickAction()).performClick()
                compose.waitUntil(6_000L) { compose.onAllNodesWithText(titles[0]).fetchSemanticsNodes().isEmpty() }
                assertTrue(!cache.isCached(OfflineKeys.key(ids[0], "higher"), 0, 64))
                assertTrue(cache.isCached(OfflineKeys.key(ids[1], "lossless"), 0, 64))
                assertEquals(null, played)
            } else if (manager) {
                compose.onNode(hasScrollToIndexAction()).performScrollToNode(hasText(titles.last()))
                compose.onNodeWithContentDescription(strings.close).assertIsDisplayed()
                compose.onNodeWithText(titles.last()).assertIsDisplayed().performTouchInput { click() }
                compose.runOnIdle { assertEquals(ids.last(), played) }
            } else {
                screenshot("cached-$dark-$narrow")
                assertFullLabel(titles[1])
                assertFullLabel(strings.offlineCachePlayingLocked)
                compose.onNodeWithText(titles[1]).assertIsSelected()
                compose.onNodeWithContentDescription("${strings.offlineCacheDeleteTrack} · ${titles[1]}").assertDoesNotExist()
                compose.onNodeWithText(titles[2]).performScrollTo().performTouchInput { click() }
                compose.runOnIdle { assertEquals(ids[2], played) }
            }
        } finally {
            ids.forEach { OfflineAudioCache.removeSong(context, it) }
        }
    }

    @Test fun queueInDarkMode() = reviewQueue(dark = true, narrow = false)
    @Test fun queueWithLargeEnglishText() = reviewQueue(dark = true, narrow = true)
    @Test fun queueInLightMode() = reviewQueue(dark = false, narrow = false)

    private fun reviewQueue(dark: Boolean, narrow: Boolean) {
        val tracks = listOf("雨后山谷", "沿着海岸的最后一班列车", "松间小路", "Friday at the Observatory", "海风来信", "冬日的短笺", "暮色里的灯塔", "回声").mapIndexed { i, title ->
            song.copy(id = 967_100L + i, name = title, artists = listOf(ArtistItem(name = if (i % 2 == 0) "林间乐团" else "Finn & Hana")),
                album = if (i % 3 == 0) null else song.album)
        }
        var played = -1
        var removed = -1
        val moved = java.util.concurrent.atomic.AtomicReference<Pair<Int, Int>>()
        showTab(dark, if (narrow) 1.5f else 1f) {
            CompositionLocalProvider(LocalStrings provides if (narrow) en else zhCN) {
                Box(if (narrow) Modifier.width(320.dp) else Modifier.fillMaxSize()) {
                    com.takahashirinta.ncrust.ui.player.QueueView(
                        queue = tracks, currentIndex = 1, isActive = true,
                        onPlayIndex = { played = it }, onRemoveIndex = { removed = it },
                        onMove = { from, to ->
                            com.takahashirinta.ncrust.ui.player.QueueMoveCommit.takeSnapshot()
                            moved.set(Pair(from, to))
                        },
                    )
                }
            }
        }
        compose.waitForIdle()
        screenshot("queue-$dark-$narrow")
        compose.onNodeWithText(tracks[1].name).assertIsSelected()
        val strings = if (narrow) en else zhCN
        fun removeCenter(index: Int) = compose
            .onNodeWithContentDescription("${strings.queue.removeFromQueue} · ${tracks[index].name}")
            .assertIsDisplayed()
            .fetchSemanticsNode().boundsInRoot.center
        // Keep both handles clear of the 72 dp auto-scroll edges. On short screens
        // the second handle can be clipped even while part of its title is visible.
        val list = compose.onNode(hasScrollToIndexAction())
        val viewport = list.fetchSemanticsNode().boundsInRoot
        val shift = removeCenter(2).y - viewport.top - viewport.height * 0.35f
        if (shift > 0f) {
            list.performSemanticsAction(SemanticsActions.ScrollBy) { scroll -> scroll(0f, shift) }
            compose.waitForIdle()
        }
        val start = removeCenter(2)
        val end = removeCenter(3)
        compose.onRoot().performTouchInput {
            val handleOffset = androidx.compose.ui.geometry.Offset(44.dp.toPx(), 0f)
            swipe(start - handleOffset, end - handleOffset, durationMillis = 450)
        }
        compose.waitUntil(2_000L) { moved.get() != null }
        compose.runOnIdle {
            assertEquals(2 to 3, moved.get())
            assertEquals(-1, played)
            assertEquals(-1, removed)
        }
        compose.onNodeWithContentDescription("${strings.queue.removeFromQueue} · ${tracks[3].name}")
            .assertHasClickAction().performClick()
        compose.runOnIdle {
            assertEquals(3, removed)
            assertEquals(-1, played)
            removed = -1
        }
        compose.onNodeWithText(tracks[2].name).assertIsDisplayed().performClick()
        compose.runOnIdle {
            assertEquals(2, played)
            assertEquals(-1, removed)
        }
    }

    @Test fun playerCoverAndTitleLight() = player(false, 1f)
    @Test fun playerCoverAndTitleLargeFont() = player(true, 1.5f)

    @Test fun interruptedDragDoesNotSeekAndNextDragCommitsOnce() {
        val positions = mutableListOf<Float>()
        showTab(dark = true) {
            SlimProgressBar(
                remember { MutableStateFlow(0.2f) }, remember { MutableStateFlow(100_000L) },
                remember { MutableStateFlow(false) }, { positions.add(it) }, Modifier.testTag("track"), 0.dp,
            )
        }
        val track = compose.onNodeWithTag("track")
        track.performTouchInput {
            down(percentOffset(0.2f, 0.5f))
            moveTo(percentOffset(0.65f, 0.5f))
            cancel()
        }
        compose.runOnIdle { assertTrue("Cancelled seek: $positions", positions.isEmpty()) }
        track.performTouchInput { swipe(percentOffset(0.2f, 0.5f), percentOffset(0.8f, 0.5f)) }
        compose.runOnIdle { assertEquals(0.8f, positions.single(), 0.02f) }
    }

    @Test fun playbackProgressCanBeAdjustedByAccessibilityOnlyWithKnownDuration() {
        val duration = MutableStateFlow(100_000L)
        val positions = mutableListOf<Float>()
        showTab {
            SlimProgressBar(
                remember { MutableStateFlow(0.2f) }, duration, remember { MutableStateFlow(false) },
                { positions.add(it) }, Modifier.testTag("track"), 0.dp,
            )
        }
        val track = compose.onNodeWithTag("track")
        track.assertRangeInfoEquals(androidx.compose.ui.semantics.ProgressBarRangeInfo(0.2f, 0f..1f))
        track.performSemanticsAction(SemanticsActions.SetProgress) { set ->
            assertFalse(set(Float.NaN))
            assertTrue(set(0.75f))
        }
        compose.runOnIdle {
            assertEquals(listOf(0.75f), positions)
            duration.value = 0L
        }
        track.assert(SemanticsMatcher.keyNotDefined(SemanticsActions.SetProgress))
        track.performTouchInput { click() }
        compose.runOnIdle { assertEquals(listOf(0.75f), positions) }
    }

    @Test fun expandedLyricsAndQueueDark() = reviewPlaybackPanels(dark = true, large = false)
    @Test fun expandedLyricsAndQueueLight() = reviewPlaybackPanels(dark = false, large = false)
    @Test fun expandedLyricsAndQueueWithCover() = reviewPlaybackPanels(dark = true, large = true)
    @Test fun expandedLyricsAndQueueLightCover() = reviewPlaybackPanels(dark = false, large = true)

    /** Real PlayerCard, with a local cover, paused time and no media requests or library writes. */
    private fun reviewPlaybackPanels(dark: Boolean, large: Boolean) {
        assumeFalse(NetworkAvailability.isOnline(compose.activity))
        val vm = (compose.activity.application as NcrustApplication).playback
        val strings = if (large) en else zhCN
        val palette = if (large) {
            val pixels = IntArray(32 * 32) { if (it % 32 < 24) 0xff813d93.toInt() else 0xff33294b.toInt() }
            checkNotNull(CoverThemeExtractor.extractBoth(pixels, 32, 32)).forMode(dark)
        } else null
        val tracks = listOf("松间小路", "午夜的站台", "Friday at the Observatory", "海风来信").mapIndexed { i, name ->
            song.copy(id = -970_101L - i, name = name)
        }
        val lyrics = listOf("车窗外的树影", "从白墙边掠过", "只剩远处的灯", "陪着夜班车", "转过那道弯").mapIndexed { i, line ->
            val t = 1_000L + i * 5_000L
            LrcLine(t, line, line.mapIndexed { n, c -> LrcWord(t + 560L * n, 560L, c.toString(), n, n + 1) },
                endMs = t + line.length * 560L)
        }
        val captions = listOf("Shadows outside the window", "Slip past a white wall", "Only a distant light",
            "Keeps the night bus company", "Around the bend")
        val events = mutableListOf<String>()
        val actions = PlayerCardCallbacks(
            onPlayPause = { events.add("play"); vm.showPause.value = !vm.showPause.value },
            onPlayPrevious = { events.add("prev") }, onPlayNext = { events.add("next") },
            onPlayFromQueue = { events.add("queue-$it") }, onDismiss = { events.add("dismiss") },
            onClearQueue = { events.add("clear") },
        )
        val restore = mutableListOf<() -> Unit>()
        fun <T> fixture(flow: MutableStateFlow<T>, value: T) {
            val old = flow.value
            restore.add { flow.value = old }
            flow.value = value
        }
        val originalScale = vm.lyricsFontScale.value
        try {
            compose.runOnUiThread {
                vm.lyricsFontScale.value = 1f
                fixture(vm.showPause, false)
                fixture(vm.currentPosition, 12_720L)
                fixture(vm.duration, 208_000L)
                fixture(vm.progress, 12_720f / 208_000)
                fixture(vm.lyrics, lyrics)
                fixture(vm.translatedLyrics, lyrics.mapIndexed { i, l -> LrcLine(l.timeMs, captions[i]) })
                fixture(vm.showLyricsTranslation, true)
                fixture(vm.lyricsLoading, false)
                fixture(vm.lyricsSongId, tracks[1].id)
            }
            show(dark, if (large) 1.5f else 1f, palette = palette) {
                CompositionLocalProvider(LocalStrings provides strings) {
                    val density = LocalDensity.current
                    BoxWithConstraints {
                        val height = with(density) { maxHeight.toPx() }
                        PlayerCard(song = tracks[1], playerViewModel = vm, isPlaying = false,
                            screenHeightPx = height, totalDragDistancePx = height,
                            progress = remember { Animatable(1f) }, playbackQueue = tracks,
                            currentQueueIndex = 1, playMode = 0, callbacks = actions)
                    }
                }
            }
            val suffix = "$dark-$large"
            screenshot("split-$suffix")
            fun button(label: String) = compose.onNodeWithContentDescription(label).assertIsDisplayed().assertHasClickAction()
            fun tap(label: String) = button(label).performTouchInput { click() }
            if (compose.activity.resources.configuration.screenWidthDp >= PlayerLayout.WIDE_BREAKPOINT_DP) {
                val art = compose.onNodeWithTag("player.cover", useUnmergedTree = true)
                    .assertIsDisplayed().fetchSemanticsNode().boundsInRoot
                val equalizer = button(strings.settings.equalizerEntryLabel).fetchSemanticsNode().boundsInRoot
                val title = compose.onNodeWithTag("player.cover.title", useUnmergedTree = true)
                    .assertIsDisplayed().fetchSemanticsNode().boundsInRoot
                assertTrue("Cover crosses equalizer or title", !art.overlaps(equalizer) && art.bottom <= title.top)
            }
            fun checkDismissArea(label: String) {
                val dismiss = button(strings.collapsePlayer).fetchSemanticsNode().boundsInRoot
                val adjacent = button(label).fetchSemanticsNode().boundsInRoot
                assertTrue("$label overlaps collapse ($adjacent vs $dismiss)", !adjacent.overlaps(dismiss))
            }
            checkDismissArea(strings.lyricsFontLarger)
            tap(strings.lyricsFontLarger)
            compose.runOnIdle { assertTrue(vm.lyricsFontScale.value > 1f) }
            tap(strings.lyricsFontSmaller)
            compose.runOnIdle { assertEquals(1f, vm.lyricsFontScale.value, 0.001f) }
            fun verifyTransport() {
                val wide = compose.activity.resources.configuration.screenWidthDp >= PlayerLayout.WIDE_BREAKPOINT_DP
                val side = if (wide) 48.dp else 44.dp
                button(strings.prevButton).assertWidthIsAtLeast(side)
                button(strings.playButton).assertWidthIsAtLeast(48.dp)
                button(strings.nextButton).assertWidthIsAtLeast(side)
            }
            verifyTransport()
            button(strings.lyricsButton).assertIsSelected()
            button(strings.addToLibraryButton)
            tap(strings.nextButton)
            tap(strings.prevButton)
            tap(strings.playButton)
            tap(strings.pauseButton)
            compose.runOnIdle { assertEquals(listOf("next", "prev", "play", "play"), events) }
            tap(strings.queueButton)
            screenshot("split-queue-$suffix")
            compose.onNodeWithText(strings.queueTitle).assertIsDisplayed()
            button(strings.queueButton).assertIsSelected()
            checkDismissArea(strings.clearQueue)
            tap(strings.clearQueue)
            compose.runOnIdle { assertEquals("clear", events.last()) }
            verifyTransport()
            tap(strings.lyricsButton)
            compose.onNode(hasText(lyrics[2].text) and isSelected() and hasClickAction()).assertIsDisplayed()
            tap(strings.collapsePlayer)
            compose.runOnIdle { assertEquals(listOf("next", "prev", "play", "play", "clear", "dismiss"), events) }
            // The fixture records dismissal without navigating away. Open the menu
            // through the real overlay but never select a preset or write settings.
            if (compose.activity.resources.configuration.screenWidthDp >= PlayerLayout.WIDE_BREAKPOINT_DP) {
                tap(strings.settings.equalizerEntryLabel)
                compose.onNodeWithText(strings.settings.equalizerEntryLabel).assertIsDisplayed()
            }
        } finally {
            compose.runOnUiThread {
                vm.setLyricsFontScale(originalScale)
                restore.asReversed().forEach { it() }
            }
        }
    }

    @Test fun darkPlayerUsesTheColorExtractedFromALocalSampleForPlay() {
        val sample = IntArray(32 * 32) { if (it % 32 < 24) 0xff813d93.toInt() else 0xff33294b.toInt() }
        val palette = checkNotNull(CoverThemeExtractor.extractBoth(sample, 32, 32)).dark
        player(dark = true, scale = 1f, palette = palette)
        val disc = compose.onNodeWithContentDescription(zhCN.playButton)
            .assertIsDisplayed().assertHasClickAction().captureToImage().asAndroidBitmap()
        try {
            val pixels = IntArray(disc.width * disc.height)
            disc.getPixels(pixels, 0, disc.width, 0, 0, disc.width, disc.height)
            assertTrue("Missing cover accent on play button", pixels.count { it == palette.primary } > pixels.size / 5)
        } finally {
            disc.recycle()
        }
    }
}
