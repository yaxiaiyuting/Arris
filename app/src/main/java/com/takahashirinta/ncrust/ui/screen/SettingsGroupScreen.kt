/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * v2.8.0「设置界面二级菜单重构」阶段 4：二级页内容（6 个分组共用一套骨架 + 逐项渲染）。
 */

package com.takahashirinta.ncrust.ui.screen

import com.takahashirinta.ncrust.bili.BiliPrefs
import com.takahashirinta.ncrust.bili.BiliQualityCap
import com.takahashirinta.ncrust.bili.BiliSubtitleLang
import com.takahashirinta.ncrust.bili.BiliSourceProvider
import android.util.Log
import android.widget.Toast
import com.takahashirinta.ncrust.ui.settings.WidgetSettings
import com.takahashirinta.ncrust.ui.widget.requestLyricsWidget
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Lyrics
import androidx.compose.material.icons.filled.Sync
import androidx.compose.material.icons.filled.VisibilityOff
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.takahashirinta.ncrust.KeepScreenOnSetting
import com.takahashirinta.ncrust.RotationSetting
import com.takahashirinta.ncrust.cache.ContentCache
import com.takahashirinta.ncrust.cache.OfflineAudioCache
import com.takahashirinta.ncrust.network.SongItem
import com.takahashirinta.ncrust.lyric.LyricsDisplayPrefs
import com.takahashirinta.ncrust.lyric.LyricsWordAnimationMode
import com.takahashirinta.ncrust.power.BackgroundActivity
import com.takahashirinta.ncrust.reco.ArtistReco
import com.takahashirinta.ncrust.player.SongUrlFetcher
import com.takahashirinta.ncrust.ui.components.CacheUsageLine
import com.takahashirinta.ncrust.ui.components.DetailScaffold
import com.takahashirinta.ncrust.ui.components.MetroDropdownRow
import com.takahashirinta.ncrust.ui.components.SectionTitle
import com.takahashirinta.ncrust.ui.components.SettingActionRow
import com.takahashirinta.ncrust.ui.components.SettingSwitchRow
import com.takahashirinta.ncrust.ui.components.SettingsRowDivider
import com.takahashirinta.ncrust.ui.components.settingsGroupSubtitle
import com.takahashirinta.ncrust.ui.components.settingsGroupTitle
import com.takahashirinta.ncrust.ui.components.ArrisSegmentedTabs
import com.takahashirinta.ncrust.ui.components.arrisSurface
import com.takahashirinta.ncrust.ui.components.arrisAccentInk
import com.takahashirinta.ncrust.ui.theme.AppShapes
import com.takahashirinta.ncrust.ui.i18n.LanguagePreset
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.i18n.browse
import com.takahashirinta.ncrust.ui.i18n.UpdateStrings
import com.takahashirinta.ncrust.ui.i18n.Strings
import com.takahashirinta.ncrust.ui.i18n.formatCacheBytes
import com.takahashirinta.ncrust.ui.i18n.getSavedLanguageCode
import com.takahashirinta.ncrust.ui.i18n.languagePresets
import com.takahashirinta.ncrust.ui.player.VisualizerSetting
import com.takahashirinta.ncrust.ui.player.WaveformStore
import com.takahashirinta.ncrust.ui.player.waveform.VisualizerPrefs
import com.takahashirinta.ncrust.ui.settings.PREFS_SETTINGS
import com.takahashirinta.ncrust.ui.settings.SettingsEntry
import com.takahashirinta.ncrust.ui.settings.SettingsGroup
import com.takahashirinta.ncrust.ui.settings.SettingsRegistry
import com.takahashirinta.ncrust.ui.settings.SettingsRenderPlan
import com.takahashirinta.ncrust.ui.settings.SettingsRowKind
import com.takahashirinta.ncrust.ui.settings.SettingsVisibility
import com.takahashirinta.ncrust.ui.player.motion.MotionPrefs
import com.takahashirinta.ncrust.ui.theme.AccentSource
import com.takahashirinta.ncrust.ui.theme.AccentSourceSelector
import com.takahashirinta.ncrust.ui.theme.BackgroundImageManager
import com.takahashirinta.ncrust.ui.theme.LocalNcrustColors
import com.takahashirinta.ncrust.ui.theme.ThemeColorSelector
import com.takahashirinta.ncrust.ui.theme.ThemeMode
import com.takahashirinta.ncrust.ui.theme.systemAccentSupported
import com.takahashirinta.ncrust.ui.theme.themeColorPresets
import com.takahashirinta.ncrust.ui.viewmodel.PlayerViewModel
import com.takahashirinta.ncrust.update.UpdateService
import io.github.takahashirinta.kanesumi.controls.MetroSelectorFlyout
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroTypography
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * 设置二级页（一级分组卡片点进来的详情页）。
 *
 * ## 为什么是导航页而不是「设置页内部状态 + BackHandler」（结构探针 §4.2 方案①）
 *
 *  - 返回栈正确性交给导航库：系统返回、手势返回、进程重建后恢复都对；
 *  - 转场复用 `pageTransitionEnabled`（`NavGraph.kt` 的四个 lambda 是
 *    `AppMotion.pageTransitionSpec()` 的**唯一调用点**，再开一处就破坏了这个唯一性）；
 *  - 骨架直接用 [DetailScaffold]：返回箭头 / opaque 背景 / `BottomOverlayInsetDp` 都是现成的。
 *
 * ## 行从哪来
 *
 * 每张页面的行列表 = [SettingsRenderPlan.rowsOf]（= registry 声明顺序 ∩ 门控可见 ∩ 排除
 * 「由库页承载」的 4 项）。**页面与单测用的是同一个函数**，所以「某个既有设置项在旧的
 * 平铺页被删掉、但二级页忘了接」不可能悄悄发生（`SettingsRenderPlanTest` 双向等值断言）。
 *
 * ## 读写语义：一个字节都没改
 *
 * 每一项的读写仍然走**既有入口**（`KeepScreenOnSetting.write` / `RotationSetting.write` /
 * `VisualizerSetting.write` / `PageTransitionSetting.writeEnabled`（状态提升在 MainScreen）/
 * `ArtistReco.setEnabled` / `LyricsDisplayPrefs.*` 与 `PlayerViewModel.setXxx` /
 * `MotionPrefs.*` / `OfflineAudioCache.setMaxMb`），`wifi_quality` / `mobile_quality` /
 * `gapless_playback` / `lyrics_translation` / `lyrics_in_media_session` **继续用原来的裸
 * `prefs.edit()`**（迁移时**没有**顺手给它们补包装 —— 那等于新增第三套语义）。
 * `lyrics_word_animation` 的回显走 `LyricsDisplayPrefs.readWordAnimation`（读路径带一次性迁移），
 * **不是** registry 里的默认值。
 *
 * ⚠️ 本页在 `NavHost` 里组合，所以**不能**在这里调 `viewModel()`：`LocalViewModelStoreOwner`
 * 在 NavHost 目的地里是 NavBackStackEntry，`viewModel()` 会造出**第二个** `PlayerViewModel`
 * （Activity 作用域那个才是播放器在用的），歌词/音质开关就会写到一个没人听的实例上。
 * 所以 PlayerViewModel 由 `MainScreen` 显式传进来。
 */
@Composable
fun SettingsGroupScreen(
    group: SettingsGroup,
    onBack: () -> Unit,
    playerViewModel: PlayerViewModel,
    themeIndex: Int,
    onThemeChange: (Int) -> Unit,
    themeMode: ThemeMode,
    onThemeModeChange: (ThemeMode) -> Unit,
    accentSource: AccentSource,
    onAccentSourceChange: (AccentSource) -> Unit,
    onRefreshSystemAccent: () -> Unit,
    onLanguageChange: (String) -> Unit,
    pageTransitionEnabled: Boolean,
    onPageTransitionChange: (Boolean) -> Unit,
    cookieRefreshTrigger: Int,
    onShowWebLogin: () -> Unit,
    onShowQqLogin: () -> Unit,
    onShowQqPhoneLogin: () -> Unit,
    /** v3.4.9：「QQ 音乐 App 扫码」浮层（可续期）。与 [onShowQqLogin] 是两条路。 */
    onShowQqScanLogin: () -> Unit,
    /** v3.2.0 · P1：B 站扫码登录浮层（透传给 [SettingsAccountSection]）。 */
    onShowBiliLogin: () -> Unit,
    onOpenAbout: () -> Unit,
    /**
     * v3.3.0 · 用户建议：**离线列表的行可直接点播**。
     *
     * 为什么由外面传进来而不是在这里直接调播放：队列、`currentQueueIndex`、
     * `PlaybackStateManager` 的写入都归 `MainScreen` 所有（见 AGENTS.md「队列管理」），
     * 在这一层自己起播会造出第二条队列修改路径 —— 那正是「当前曲与队列不同步」
     * 那类缺陷的温床。
     *
     * 默认值 `{}` 让既有调用点零改动即可编译（本页在 UI 上是可复用的，
     * 「不给播放能力」应当是一个合法配置，而不是编译错误）。
     */
    onPlaySong: (SongItem) -> Unit = {},
    /** 4.0.1：设置页「检查更新」发现新版本时，交给调用方打开更新页。 */
    onOpenUpdate: () -> Unit = {},
) {
    // 账号组自带一整套覆盖层（账号弹窗 / 二维码登录 / 手机扫码授权），单独一页更清楚。
    if (group == SettingsGroup.ACCOUNT) {
        SettingsAccountPage(
            playerViewModel = playerViewModel,
            cookieRefreshTrigger = cookieRefreshTrigger,
            onShowWebLogin = onShowWebLogin,
            onShowQqLogin = onShowQqLogin,
            onShowQqPhoneLogin = onShowQqPhoneLogin,
            onShowQqScanLogin = onShowQqScanLogin,
            onShowBiliLogin = onShowBiliLogin,
            onBack = onBack,
        )
        return
    }

    SettingsPreferenceGroupPage(
        group = group,
        onBack = onBack,
        playerViewModel = playerViewModel,
        themeIndex = themeIndex,
        onThemeChange = onThemeChange,
        themeMode = themeMode,
        onThemeModeChange = onThemeModeChange,
        accentSource = accentSource,
        onAccentSourceChange = onAccentSourceChange,
        onRefreshSystemAccent = onRefreshSystemAccent,
        onLanguageChange = onLanguageChange,
        pageTransitionEnabled = pageTransitionEnabled,
        onPageTransitionChange = onPageTransitionChange,
        onOpenAbout = onOpenAbout,
        // v3.3.0：离线缓存列表的「点行即播」需要把意图交回 MainScreen（它拥有队列）。
        onPlaySong = onPlaySong,
        onOpenUpdate = onOpenUpdate,

    )
}

/**
 * 除「账号与登录」之外的二级页共用的骨架与状态。
 *
 * 进程内状态与迁移前的 `UserScreen` **逐项对应**（读的入口也一模一样）：
 * 这样「同一项在二级页显示的值」与「迁移前显示的值」是同一个来源，不存在第二套口径。
 */
@Composable
private fun SettingsPreferenceGroupPage(
    group: SettingsGroup,
    onBack: () -> Unit,
    playerViewModel: PlayerViewModel,
    themeIndex: Int,
    onThemeChange: (Int) -> Unit,
    themeMode: ThemeMode,
    onThemeModeChange: (ThemeMode) -> Unit,
    accentSource: AccentSource,
    onAccentSourceChange: (AccentSource) -> Unit,
    onRefreshSystemAccent: () -> Unit,
    onLanguageChange: (String) -> Unit,
    pageTransitionEnabled: Boolean,
    onPageTransitionChange: (Boolean) -> Unit,
    onOpenAbout: () -> Unit,
    /** v3.3.0：离线缓存列表「点行即播」的出口（见 [SettingsGroupScreen] 的同名参数）。 */
    onPlaySong: (SongItem) -> Unit,
    /** 4.0.1：检查更新发现新版本时打开更新页。 */
    onOpenUpdate: () -> Unit = {},
) {
    // 4.0.1：检查更新（与关于页同一套逻辑：检查中禁用、发现新版本交给调用方开更新页）
    val updateState by com.takahashirinta.ncrust.update.UpdateService.state.collectAsState()
    val manualUpdateCheck = com.takahashirinta.ncrust.ui.components.rememberManualUpdateCheck(
        onFound = onOpenUpdate
    )
    // 4.0.0：均衡器是独立页面，从设置里一行进去（返回键由它自己处理）。
    var showEqualizer by remember { mutableStateOf(false) }
    if (showEqualizer) {
        com.takahashirinta.ncrust.audio.EqualizerScreen(onBack = { showEqualizer = false })
    }

    val context = LocalContext.current
    val strings = LocalStrings.current
    val updateStrings = strings.update
    val coroutineScope = rememberCoroutineScope()
    val prefs = remember { context.getSharedPreferences(PREFS_SETTINGS, 0) }

    // ── 播放与音质 ────────────────────────────────────────────────────────────────
    var wifiQuality by remember { mutableIntStateOf(prefs.getInt("wifi_quality", 3)) }
    var mobileQuality by remember { mutableIntStateOf(prefs.getInt("mobile_quality", 1)) }
    // v3.4.13 / d42cdf5：无缝播放默认关闭（显式写过 true 的用户保持 true）。
    var gaplessEnabled by remember { mutableStateOf(prefs.getBoolean("gapless_playback", false)) }
    // 移植 981e9b3：非会员遇到 VIP 歌曲（播放 45 秒试听 / 直接跳过）。
    var vipTrialPlayback by remember { mutableStateOf(prefs.getBoolean("vip_trial_playback", true)) }
    // v2.0.0 · T2：播放时禁止熄屏（默认开）。走 KeepScreenOnSetting（唯一读写入口）。
    var keepScreenOnEnabled by remember { mutableStateOf(KeepScreenOnSetting.read(context)) }
    // v1.8.0 · T3：大屏模式音频可视化（默认开；关掉后可视化整块不挂载，零开销）。
    var audioVisualizerEnabled by remember { mutableStateOf(VisualizerSetting.read(context)) }

    // ── 通用 ─────────────────────────────────────────────────────────────────────
    // v1.8.0 · T4：应用内「自动旋转」。走 RotationSetting（唯一读写入口）——
    // 播放器里的旋转图标与这里共享同一份状态，"改一处另一处立刻同步"。
    var autoRotateEnabled by remember { mutableStateOf(RotationSetting.read(context)) }
    // v3.4.13：应用内更新的自动检查开关。UpdateService.init 已在 Activity.onCreate 读过盘，
    // 这里回显的是它初始化后的进程内状态；写入只走 UpdateService.setAutoCheckEnabled。
    var updateAutoCheck by remember { mutableStateOf(UpdateService.state.value.autoCheckEnabled) }
    // v1.4.0 · 音乐人推荐卡片开关。默认关；目标艺人与锚点配置存在 prefs 且默认空。
    var artistRecoEnabled by remember { mutableStateOf(ArtistReco.isEnabled(context)) }
    var selectedLanguageCode by remember { mutableStateOf(getSavedLanguageCode(context)) }

    // ── 歌词 ─────────────────────────────────────────────────────────────────────
    var lyricsTranslation by remember { mutableStateOf(prefs.getBoolean("lyrics_translation", true)) }
    // v1.5.0 · B / v1.5.1 · A 逐字动画模式。读的时候顺带完成 v1.5.0 布尔开关
    // lyrics_word_by_word 的一次性迁移（**不能**用 registry 的默认值回显）。
    var lyricsWordAnimation by remember { mutableIntStateOf(LyricsDisplayPrefs.readWordAnimation(prefs)) }
    var lyricsSweepQuality by remember { mutableIntStateOf(LyricsDisplayPrefs.readSweepQuality(prefs)) }
    var lyricsFontScale by remember { mutableStateOf(LyricsDisplayPrefs.readFontScale(prefs)) }
    var lyricsInMediaSession by remember {
        mutableStateOf(prefs.getBoolean("lyrics_in_media_session", false))
    }
    /** v3.1.0 · B：B 站音源开关的进程内镜像（初值 = `BiliPrefs.read(context)`）。 */
    var widgetMode by remember {
        mutableStateOf(WidgetSettings.modeOrDefault(prefs.getString(WidgetSettings.MODE, null)))
    }
    var widgetNextLine by remember { mutableStateOf(prefs.getBoolean(WidgetSettings.NEXT_LINE, true)) }
    var mediaBilingual by remember { mutableStateOf(com.takahashirinta.ncrust.player.MediaLyricOptions.read(prefs).bilingual) }
    var mediaTranslationFirst by remember { mutableStateOf(com.takahashirinta.ncrust.player.MediaLyricOptions.read(prefs).translationFirst) }
    var biliEnabled by remember { mutableStateOf(BiliPrefs.read(context)) }
    // v3.4.8 · 问题 3：B 站音质上限 / 优先无损 FLAC。回显走**各自的 read\***（不是 registry 默认值）——
    // 盘上可能是一个非法值，而 `read*` 会按既有纪律回落默认；用 registry 默认值回显会让
    // 「盘上脏值」在界面上显示成「自动」，而实际取链用的是另一个值。
    var biliQualityCap by remember { mutableStateOf(BiliPrefs.readQualityCap(context)) }
    var biliPreferFlac by remember { mutableStateOf(BiliPrefs.readPreferFlac(context)) }
    // v3.4.8 · 问题 2：B 站字幕语言。
    var biliSubtitleLang by remember { mutableStateOf(BiliPrefs.readSubtitleLang(context)) }
    var lyricsTtmlEnabled by remember { mutableStateOf(LyricsDisplayPrefs.readTtmlEnabled(prefs)) }
    var lyricsTtmlFirst by remember { mutableStateOf(LyricsDisplayPrefs.readTtmlFirst(prefs)) }
    var lyricsRomanization by remember { mutableStateOf(LyricsDisplayPrefs.readRomanization(prefs)) }
    var dynamicFontEnabled by remember { mutableStateOf(LyricsDisplayPrefs.readDynamicFont(prefs)) }

    // ── 统一「动效强度」（v2.9.0 新增 4 键）──────────────────────────────────────
    // 档位回显 = 显式选择优先，否则用**设备静态判据解析出来的默认档**
    // （低端机 = 简洁档）。解析只读，绝不写回盘；「用户没选过」这个信息必须保留
    // （MotionPrefs.hasExplicitTier）。写入只发生在用户真的选了档位那一刻。
    //
    // v2.8.0 的 5 个炫技细分开关**不再是设置项**：它们已合并进档位，registry 里标了
    // `internal`（不渲染），所以这里不再需要它们的状态变量。
    var motionTier by remember {
        mutableIntStateOf(MotionPrefs.readTier(prefs, MotionPrefs.deviceDefaultTier(context)))
    }
    var uiMotionEnabled by remember { mutableStateOf(MotionPrefs.readUiMotionEnabled(prefs)) }
    var visualizerSpeedStep by remember { mutableIntStateOf(VisualizerPrefs.readSpeedStep(prefs)) }
    // v3.0.0：五个「每个动效独立开关」（铁律 26）。初值走 MotionPrefs 的解析（缺 key = 开）。
    val motionSwitches = MotionPrefs.readSwitches(prefs)
    var motionShockwave by remember { mutableStateOf(motionSwitches.shockwave) }
    var motionHalo by remember { mutableStateOf(motionSwitches.halo) }
    var motionParticles by remember { mutableStateOf(motionSwitches.particles) }
    var motionWaveBands by remember { mutableStateOf(motionSwitches.waveBands) }
    var motionBreathing by remember { mutableStateOf(motionSwitches.breathing) }
    var motionFluidBackdrop by remember { mutableStateOf(motionSwitches.fluidBackdrop) }
    // v3.2.0：界面律动那一层的闸（总闸 + 三个律动类细粒度开关）。初值同样走 MotionPrefs。
    var motionRhythm by remember { mutableStateOf(motionSwitches.rhythm) }
    var motionCoverFloat by remember { mutableStateOf(motionSwitches.coverFloat) }
    var motionLyricPulse by remember { mutableStateOf(motionSwitches.lyricPulse) }
    var motionBarPulse by remember { mutableStateOf(motionSwitches.barPulse) }

    // ── 存储与缓存 ────────────────────────────────────────────────────────────────
    var offlineCacheMb by remember { mutableIntStateOf(OfflineAudioCache.maxMb(context)) }

    /**
     * v3.3.0：让「后台运行」那一行能在从系统设置返回后**重读白名单状态**。
     *
     * 没有它的话，用户点了「允许」回到应用，行上还写着「未允许」——
     * 那与本条反馈要修的「反馈缺失」是同一个病，只是换了个方向。
     */
    var backgroundBatteryRefresh by remember { mutableIntStateOf(0) }
    // v2.0.0 · T3：缓存占用三项分账（音频 / 图片 / 其他 cacheDir）。旧口径把图片缓存算了两遍
    // （Coil 的磁盘缓存目录就是 cacheDir/image_cache，而 folderSize(cacheDir) 已递归含它）。
    var cacheUsage by remember { mutableStateOf(CacheUsage.ZERO) }
    var showClearCacheConfirm by remember { mutableStateOf(false) }
    // v2.0.0 · T3：离线缓存管理（全屏 Dialog，见 OfflineCacheOverlay.kt 的 KDoc
    // 说明为什么它不是导航页）。
    var showOfflineCacheManager by remember { mutableStateOf(false) }
    // v4.2.0：后台播放保护引导页（同样是全屏 Dialog，理由见 BackgroundGuideOverlay.kt 的 KDoc）。
    var showBackgroundGuide by remember { mutableStateOf(false) }

    // 缓存占用要递归遍历 cacheDir，放 IO 线程算；只在存储页需要，其他页面不付这份开销。
    if (group == SettingsGroup.STORAGE) {
        LaunchedEffect(Unit) {
            cacheUsage = withContext(Dispatchers.IO) { measureCacheUsage(context) }
        }
        // 上限的唯一真相始终是 OfflineAudioCache.maxMb；管理弹窗里也能改它，
        // 所以弹窗关闭后重读一次，避免本页那一行显示旧值（同一 key 两个入口时的显示同步）。
        LaunchedEffect(showOfflineCacheManager) {
            if (!showOfflineCacheManager) offlineCacheMb = OfflineAudioCache.maxMb(context)
        }
    }

    // 自定义背景图（v1.2.0 · B3）。选图走 SAF 只读打开，取到后立刻降采样拷进私有目录 ——
    // 因为不再需要回读原文件，所以**不**申请 persistable URI 权限。
    // 选择器注册挂在页面级（不是 LazyColumn item 里）：item 被回收会反注册 launcher，
    // 而系统选图页打开期间正是不能丢注册的时候。
    val bgRevision by BackgroundImageManager.revision.collectAsState()
    val hasCustomBg = remember(bgRevision) { BackgroundImageManager.isActive(context) }
    val imagePicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            coroutineScope.launch {
                if (!BackgroundImageManager.importFromUri(context, uri)) {
                    Toast.makeText(context, strings.bgImportFailed, Toast.LENGTH_SHORT).show()
                }
            }
        }
    }

    /**
     * 门控查询函数（`SettingsVisibility` 的唯一输入）。
     *
     * 只把**页面内会变的那几个键**接到进程内状态上，其余走 prefs 快照 ——
     * 这样用户在本页改档位/开关时，被门控的行会**同帧**改变置灰状态。
     */
    val read: (String) -> Any? = { key ->
        when (key) {
            WidgetSettings.MODE -> widgetMode
            "motion_tier" -> motionTier
            "ui_motion_enabled" -> uiMotionEnabled
            "motion_shockwave" -> motionShockwave
            "motion_halo" -> motionHalo
            "motion_particles" -> motionParticles
            "motion_wave_bands" -> motionWaveBands
            "motion_breathing" -> motionBreathing
            MotionPrefs.KEY_FLUID_BACKDROP -> motionFluidBackdrop
            // v3.2.0：界面律动那一层（总闸 + 三个细粒度开关）——门控要用到它们
            "motion_rhythm_enabled" -> motionRhythm
            "motion_cover_float" -> motionCoverFloat
            "motion_lyric_pulse" -> motionLyricPulse
            "motion_bar_pulse" -> motionBarPulse
            // v3.1.0 · B：B 站音源开关。读的是 `BiliPrefs` 的进程内镜像（初值来自盘）。
            "bilibili_enabled" -> BiliSourceProvider.isEnabled
            // v3.4.8：三项 B 站专属设置的门控只依赖上面那个总开关，这里不必再接自己的值。
            "lyrics_ttml_enabled" -> lyricsTtmlEnabled
            "lyrics_word_animation" -> lyricsWordAnimation
            "vip_trial_playback" -> vipTrialPlayback
            else -> prefs.all[key]
        }
    }
    val rows = SettingsRenderPlan.rowsOf(group.id, read)

    /** 开关行的当前值（读进程内状态镜像；初值全部来自上面的既有 `read*`）。 */
    fun switchValueOf(id: String): Boolean = when (id) {
        "gapless_playback" -> gaplessEnabled
        "keep_screen_on" -> keepScreenOnEnabled
        "audio_visualizer" -> audioVisualizerEnabled
        "auto_rotate" -> autoRotateEnabled
        // v3.4.13：应用内更新自动检查
        "update_auto_check" -> updateAutoCheck
        "artist_reco_enabled" -> artistRecoEnabled
        "page_transition_enabled" -> pageTransitionEnabled
        WidgetSettings.NEXT_LINE -> widgetNextLine
        "media_bilingual_lyrics" -> mediaBilingual
        "lyrics_translation" -> lyricsTranslation
        "lyrics_in_media_session" -> lyricsInMediaSession
        "lyrics_ttml_enabled" -> lyricsTtmlEnabled
        "lyrics_ttml_first" -> lyricsTtmlFirst
        // v3.1.0 · B：B 站音源开关
        "bilibili_enabled" -> biliEnabled
        // v3.4.8 · 问题 3
        "bilibili_prefer_flac" -> biliPreferFlac
        "lyrics_romanization" -> lyricsRomanization
        "lyrics_dynamic_font" -> dynamicFontEnabled
        "ui_motion_enabled" -> uiMotionEnabled
        // v3.0.0：五个独立动效开关
        "motion_shockwave" -> motionShockwave
        "motion_halo" -> motionHalo
        "motion_particles" -> motionParticles
        "motion_wave_bands" -> motionWaveBands
        "motion_breathing" -> motionBreathing
        MotionPrefs.KEY_FLUID_BACKDROP -> motionFluidBackdrop
        // v3.2.0：界面律动那一层
        "motion_rhythm_enabled" -> motionRhythm
        "motion_cover_float" -> motionCoverFloat
        "motion_lyric_pulse" -> motionLyricPulse
        "motion_bar_pulse" -> motionBarPulse
        else -> false
    }

    /**
     * 开关行的写入：**每个 key 一行，逐条对应既有单一入口**（file:line 见注释）。
     * 没有 else 分支的兜底写入 —— 不认识的 id 什么都不做（而不是往盘上写一个没定义过的键）。
     */
    fun writeSwitch(id: String, value: Boolean) {
        when (id) {
            // UserScreen.kt:473 裸 prefs + PlayerViewModel.refreshGaplessSetting()
            "gapless_playback" -> {
                gaplessEnabled = value
                prefs.edit().putBoolean("gapless_playback", value).apply()
                // 即时生效: VM 缓存的 gaplessEnabled 不刷新的话,
                // 本首歌的预载状态与开关不一致, 要等下一首歌才对上
                playerViewModel.refreshGaplessSetting()
            }
            // KeepScreenOnSetting.write（唯一读写入口）
            "keep_screen_on" -> {
                keepScreenOnEnabled = value
                KeepScreenOnSetting.write(context, value)
            }
            // VisualizerSetting.write（唯一读写入口）
            "audio_visualizer" -> {
                audioVisualizerEnabled = value
                VisualizerSetting.write(context, value)
            }
            // RotationSetting.write（唯一读写入口）
            "auto_rotate" -> {
                autoRotateEnabled = value
                RotationSetting.write(context, value)
            }
            // v3.4.13：UpdateService.setAutoCheckEnabled（唯一读写入口，刷新进程内 state）
            "update_auto_check" -> {
                updateAutoCheck = value
                UpdateService.setAutoCheckEnabled(context, value)
            }
            // ArtistReco.setEnabled（唯一读写入口）
            "artist_reco_enabled" -> {
                artistRecoEnabled = value
                ArtistReco.setEnabled(context, value)
            }
            // 状态提升在 MainScreen：它自己写 PageTransitionSetting.writeEnabled
            "page_transition_enabled" -> onPageTransitionChange(value)
            // UserScreen.kt:538 裸 prefs + PlayerViewModel.setLyricsTranslation()
            WidgetSettings.NEXT_LINE -> {
                widgetNextLine = value
                prefs.edit().putBoolean(WidgetSettings.NEXT_LINE, value).apply()
            }
            "media_bilingual_lyrics" -> {
                mediaBilingual = value
                playerViewModel.setMediaBilingualLyrics(value)
            }
            "lyrics_translation" -> {
                lyricsTranslation = value
                prefs.edit().putBoolean("lyrics_translation", value).apply()
                playerViewModel.setLyricsTranslation(value)
            }
            // PlayerViewModel.setLyricsInMediaSession()（它是唯一写入口）
            "lyrics_in_media_session" -> {
                lyricsInMediaSession = value
                playerViewModel.setLyricsInMediaSession(value)
            }
            // BiliPrefs.setEnabled（唯一读写入口，它会刷新进程内镜像）
            "bilibili_enabled" -> {
                biliEnabled = value
                BiliPrefs.setEnabled(context, value)
            }
            // v3.4.8 · 问题 3：先落盘、再改内存（`BiliPrefs.set*` 内部就是这个顺序）。
            "bilibili_prefer_flac" -> {
                biliPreferFlac = value
                BiliPrefs.setPreferFlac(context, value)
            }
            "lyrics_ttml_enabled" -> {
                lyricsTtmlEnabled = value
                playerViewModel.setLyricsTtmlEnabled(value)
            }
            "lyrics_ttml_first" -> {
                lyricsTtmlFirst = value
                playerViewModel.setLyricsTtmlFirst(value)
            }
            "lyrics_romanization" -> {
                lyricsRomanization = value
                playerViewModel.setLyricsRomanization(value)
            }
            "lyrics_dynamic_font" -> {
                dynamicFontEnabled = value
                playerViewModel.setDynamicLyricFont(value)
            }
            // v2.9.0：「界面动效」总开关（MotionPrefs 是唯一读写入口，它会刷新进程内镜像）。
            "ui_motion_enabled" -> {
                uiMotionEnabled = value
                MotionPrefs.setUiMotionEnabled(context, value)
            }
            // v3.0.0：五个独立开关。写入口只有 `MotionPrefs.setSwitch`（它负责刷新进程内镜像，
            // 渲染层读的是那个镜像 —— 设置页与播放页不会出现两份状态）。
            "motion_shockwave" -> {
                motionShockwave = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_SHOCKWAVE, value)
            }
            "motion_halo" -> {
                motionHalo = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_HALO, value)
            }
            "motion_particles" -> {
                motionParticles = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_PARTICLES, value)
            }
            "motion_wave_bands" -> {
                motionWaveBands = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_WAVE_BANDS, value)
            }
            "motion_breathing" -> {
                motionBreathing = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_BREATHING, value)
            }
            MotionPrefs.KEY_FLUID_BACKDROP -> {
                motionFluidBackdrop = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_FLUID_BACKDROP, value)
            }
            // v3.2.0：界面律动那一层。写入口同样只有 `MotionPrefs.setSwitch`。
            "motion_rhythm_enabled" -> {
                motionRhythm = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_RHYTHM, value)
            }
            "motion_cover_float" -> {
                motionCoverFloat = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_COVER_FLOAT, value)
            }
            "motion_lyric_pulse" -> {
                motionLyricPulse = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_LYRIC_PULSE, value)
            }
            "motion_bar_pulse" -> {
                motionBarPulse = value
                MotionPrefs.setSwitch(context, MotionPrefs.KEY_BAR_PULSE, value)
            }
        }
    }

    val offlineCacheOptions = remember {
        SettingsRegistry.OFFLINE_CACHE_MB_CHOICES.map { "$it MB" }
    }
    val sections = remember(rows) { partitionSettingsSections(rows) }

    val renderEntry: @Composable (SettingsEntry, Boolean) -> Unit = { entry, showDivider ->
                val availability = SettingsVisibility.availabilityOf(entry, read)
                when (SettingsRenderPlan.rowKindOf(entry)) {
                    SettingsRowKind.ACCOUNT_PROFILE, SettingsRowKind.ACCOUNT_QQ,
                    SettingsRowKind.ACCOUNT_BILI,
                    SettingsRowKind.INTERNAL, SettingsRowKind.HOSTED_ELSEWHERE -> Unit

                    SettingsRowKind.WIDGET_ADD -> {
                        WidgetAddCard(strings.widget.widgetResize) { requestLyricsWidget(context) }
                    }
                    SettingsRowKind.WIDGET_MODE -> {
                        WidgetLyricModePicker(widgetMode) { mode ->
                            widgetMode = mode
                            prefs.edit().putString(WidgetSettings.MODE, mode).apply()
                        }
                    }
                    SettingsRowKind.CELEBRATION -> {
                        com.takahashirinta.ncrust.celebration.CelebrationSettingsRow(entry.id)
                        if (showDivider) SettingsRowDivider()
                    }
                    SettingsRowKind.SWITCH -> {
                        SettingSwitchRow(
                            title = rowTitle(strings, entry, updateStrings),
                            description = rowSubtitle(strings, entry, updateStrings).let { base ->
                                if (entry.id == "gapless_playback") {
                                    listOfNotNull(base, strings.gaplessBetaNote).joinToString("\n")
                                } else base
                            },
                            checked = switchValueOf(entry.id),
                            enabled = availability.enabled,
                            showDivider = showDivider,
                            onCheckedChange = { writeSwitch(entry.id, it) },
                        )
                    }

                    SettingsRowKind.QUALITY_DROPDOWN -> {
                        val flacUnsupported = !SongUrlFetcher.deviceSupportsFlac
                        val selected = if (entry.id == "wifi_quality") wifiQuality else mobileQuality
                        MetroDropdownRow(
                            label = rowTitle(strings, entry, updateStrings),
                            selectedIndex = selected,
                            options = strings.qualityOptions,
                            hint = if (flacUnsupported && isFlacTierIndex(selected)) {
                                strings.qualityFlacUnsupportedHint
                            } else null,
                            showDivider = showDivider,
                            onSelect = {
                                if (entry.id == "wifi_quality") {
                                    wifiQuality = it
                                    prefs.edit().putInt("wifi_quality", it).apply()
                                } else {
                                    mobileQuality = it
                                    prefs.edit().putInt("mobile_quality", it).apply()
                                }
                                playerViewModel.onQualityPreferenceChanged()
                            }
                        )
                    }

                    SettingsRowKind.TIER_DROPDOWN -> {
                        MetroDropdownRow(
                            label = strings.waveform.motionIntensityLabel,
                            selectedIndex = motionTier,
                            options = listOf(
                                strings.waveform.visualizerTierSimple,
                                strings.waveform.visualizerTierRefined,
                                strings.waveform.visualizerTierShowcase,
                            ),
                            hint = strings.waveform.motionIntensityDescription,
                            showDivider = showDivider,
                            onSelect = {
                                motionTier = it
                                MotionPrefs.setTier(context, it)
                            }
                        )
                    }

                    SettingsRowKind.LANGUAGE_DROPDOWN -> {
                        Column(Modifier.fillMaxWidth()) {
                            Box(modifier = Modifier.padding(horizontal = 16.dp, vertical = 10.dp)) {
                                MetroLanguageDropdown(
                                    selectedCode = selectedLanguageCode,
                                    presets = languagePresets,
                                    onSelect = { code ->
                                        if (code != selectedLanguageCode) {
                                            selectedLanguageCode = code
                                            onLanguageChange(code)
                                        }
                                    }
                                )
                            }
                            if (showDivider) SettingsRowDivider()
                        }
                    }

                    SettingsRowKind.DROPDOWN -> {
                        when (entry.id) {
                            "media_lyric_primary" -> MetroDropdownRow(
                                label = strings.mediaLyrics.primary,
                                selectedIndex = if (mediaTranslationFirst) 1 else 0,
                                options = listOf(strings.mediaLyrics.original, strings.mediaLyrics.translation),
                                hint = strings.mediaLyrics.primaryHint,
                                showDivider = showDivider,
                                onSelect = {
                                    mediaTranslationFirst = it == 1
                                    playerViewModel.setMediaLyricTranslationFirst(mediaTranslationFirst)
                                },
                            )
                            "visualizer_speed_step" -> MetroDropdownRow(
                                label = strings.waveform.visualizerSpeedLabel,
                                selectedIndex = visualizerSpeedStep,
                                options = VisualizerPrefs.SPEED_LABELS,
                                hint = strings.waveform.visualizerSpeedDescription,
                                showDivider = showDivider,
                                onSelect = { index ->
                                    visualizerSpeedStep = index
                                    VisualizerPrefs.writeSpeedStep(prefs, index)
                                    WaveformStore.setSpeed(VisualizerPrefs.speedFactorForStep(index))
                                }
                            )
                            "lyrics_word_animation" -> MetroDropdownRow(
                                label = strings.lyricsWordAnimationLabel,
                                selectedIndex = lyricsWordAnimation,
                                options = strings.lyricsWordAnimationOptions,
                                showDivider = showDivider,
                                onSelect = {
                                    lyricsWordAnimation = it
                                    playerViewModel.setLyricsWordAnimation(it)
                                }
                            )
                            "lyrics_sweep_quality" -> MetroDropdownRow(
                                label = strings.lyricsSweepQualityLabel,
                                selectedIndex = lyricsSweepQuality,
                                options = strings.lyricsSweepQualityOptions,
                                enabled = availability.enabled,
                                showDivider = showDivider,
                                hint = if (!availability.enabled) {
                                    strings.lyricsWordAnimationLabel + " = " +
                                        strings.lyricsWordAnimationOptions.getOrElse(
                                            LyricsWordAnimationMode.GRADIENT_SWEEP
                                        ) { "" }
                                } else null,
                                onSelect = {
                                    lyricsSweepQuality = it
                                    playerViewModel.setLyricsSweepQuality(it)
                                }
                            )
                            "lyrics_font_scale" -> MetroDropdownRow(
                                label = strings.lyricsFontScaleLabel,
                                selectedIndex = LyricsDisplayPrefs.fontScaleStepIndex(lyricsFontScale),
                                options = LyricsDisplayPrefs.FONT_SCALE_LABELS,
                                showDivider = showDivider,
                                onSelect = { index ->
                                    val scale = LyricsDisplayPrefs.FONT_SCALE_STEPS.getOrNull(index)
                                    if (scale != null) {
                                        lyricsFontScale = scale
                                        playerViewModel.setLyricsFontScale(scale)
                                    }
                                }
                            )
                            "bilibili_quality_cap" -> MetroDropdownRow(
                                label = strings.bili.biliQualityCapLabel,
                                selectedIndex = BiliQualityCap.values()
                                    .indexOf(biliQualityCap).coerceAtLeast(0),
                                options = listOf(
                                    strings.bili.biliQualityCapAuto,
                                    strings.bili.biliQualityCapHires,
                                    strings.bili.biliQualityCapExhigh,
                                    strings.bili.biliQualityCapHigher,
                                ),
                                enabled = availability.enabled,
                                showDivider = showDivider,
                                hint = strings.bili.biliQualityCapDescription,
                                onSelect = { index ->
                                    BiliQualityCap.values().getOrNull(index)?.let { cap ->
                                        biliQualityCap = cap
                                        BiliPrefs.setQualityCap(context, cap)
                                    }
                                }
                            )
                            "bilibili_subtitle_lang" -> MetroDropdownRow(
                                label = strings.bili.biliSubtitleLangLabel,
                                selectedIndex = BiliSubtitleLang.values()
                                    .indexOf(biliSubtitleLang).coerceAtLeast(0),
                                options = listOf(
                                    strings.bili.biliSubtitleLangAuto,
                                    strings.bili.biliSubtitleLangZhHans,
                                    strings.bili.biliSubtitleLangZhHant,
                                    strings.bili.biliSubtitleLangEn,
                                    strings.bili.biliSubtitleLangJa,
                                    strings.bili.biliSubtitleLangKo,
                                    strings.bili.biliSubtitleLangOff,
                                ),
                                enabled = availability.enabled,
                                showDivider = showDivider,
                                hint = strings.bili.biliSubtitleLangDescription,
                                onSelect = { index ->
                                    BiliSubtitleLang.values().getOrNull(index)?.let { lang ->
                                        biliSubtitleLang = lang
                                        BiliPrefs.setSubtitleLang(context, lang)
                                    }
                                }
                            )
                            "vip_trial_playback" -> MetroDropdownRow(
                                label = strings.trialSettingTitle,
                                selectedIndex = if (vipTrialPlayback) 0 else 1,
                                options = listOf(
                                    strings.trialSettingPlay,
                                    strings.trialSettingSkip,
                                ),
                                showDivider = showDivider,
                                onSelect = { index ->
                                    vipTrialPlayback = index == 0
                                    prefs.edit().putBoolean("vip_trial_playback", vipTrialPlayback).apply()
                                }
                            )
                            "offline_cache_mb" -> MetroDropdownRow(
                                label = strings.offlineCacheLimitLabel,
                                selectedIndex = SettingsRegistry.OFFLINE_CACHE_MB_CHOICES
                                    .indexOf(offlineCacheMb).coerceAtLeast(0),
                                options = offlineCacheOptions,
                                hint = strings.browse.cacheLimitHint,
                                showDivider = showDivider,
                                onSelect = { index ->
                                    SettingsRegistry.OFFLINE_CACHE_MB_CHOICES.getOrNull(index)?.let { mb ->
                                        offlineCacheMb = mb
                                        OfflineAudioCache.setMaxMb(context, mb)
                                    }
                                }
                            )
                        }
                    }

                    SettingsRowKind.THEME_MODE_SEGMENT -> {
                        Column(Modifier.fillMaxWidth().padding(bottom = 14.dp)) {
                            SectionTitle(rowTitle(strings, entry, updateStrings))
                            ThemeModeSelector(
                                selected = themeMode,
                                labels = Triple(
                                    strings.themeModeSystem,
                                    strings.themeModeDark,
                                    strings.themeModeLight
                                ),
                                onSelect = onThemeModeChange
                            )
                        }
                        if (showDivider) SettingsRowDivider()
                    }

                    SettingsRowKind.THEME_COLOR_SWATCHES -> {
                        Column(Modifier.fillMaxWidth().padding(bottom = 14.dp)) {
                            SectionTitle(rowTitle(strings, entry, updateStrings))
                            Box(modifier = Modifier.padding(horizontal = 16.dp)) {
                                ThemeColorSelector(
                                    selectedIndex = themeIndex,
                                    presets = themeColorPresets,
                                    onSelect = onThemeChange
                                )
                            }
                        }
                        if (showDivider) SettingsRowDivider()
                    }

                    SettingsRowKind.ACCENT_SOURCE_SEGMENT -> {
                        Column(Modifier.fillMaxWidth().padding(bottom = 14.dp)) {
                            SectionTitle(rowTitle(strings, entry, updateStrings))
                            AccentSourceSelector(
                                selected = accentSource,
                                systemEnabled = systemAccentSupported,
                                labels = Triple(
                                    strings.accentSourcePreset,
                                    strings.accentSourceCover,
                                    strings.accentSourceSystem
                                ),
                                systemHint = strings.accentSourceSystemHint,
                                onSelect = onAccentSourceChange
                            )
                            if (accentSource == AccentSource.SYSTEM && systemAccentSupported) {
                                Spacer(Modifier.height(10.dp))
                                Box(
                                    modifier = Modifier
                                        .padding(horizontal = 16.dp)
                                        .clip(AppShapes.full)
                                        .arrisSurface(shape = AppShapes.full)
                                        .clickable { onRefreshSystemAccent() }
                                        .padding(horizontal = 14.dp, vertical = 8.dp)
                                ) {
                                    MetroText(
                                        strings.accentSystemRefresh,
                                        color = arrisAccentInk(),
                                        style = TextStyle(fontSize = 12.sp, fontWeight = FontWeight.Medium)
                                    )
                                }
                            }
                        }
                        if (showDivider) SettingsRowDivider()
                    }

                    SettingsRowKind.BACKGROUND_PICKER -> {
                        Column(Modifier.fillMaxWidth()) {
                            SectionTitle(strings.bgSectionTitle)
                            SettingActionRow(
                                label = if (hasCustomBg) strings.bgChange else strings.bgPick,
                                showDivider = hasCustomBg || showDivider,
                                onClick = { imagePicker.launch(arrayOf("image/*")) }
                            )
                            if (hasCustomBg) {
                                SettingActionRow(
                                    label = strings.bgRemove,
                                    accent = true,
                                    showDivider = showDivider,
                                    onClick = { BackgroundImageManager.clear(context) }
                                )
                            }
                        }
                    }

                    SettingsRowKind.CHECK_UPDATE -> {
                        SettingActionRow(
                            label = rowTitle(strings, entry, updateStrings),
                            trailing = if (updateState.checking) updateStrings.checking else "",
                            showDivider = showDivider,
                            onClick = { if (!updateState.checking) manualUpdateCheck() },
                        )
                    }

                    SettingsRowKind.EQUALIZER_OPEN -> {
                        SettingActionRow(
                            label = strings.settings.equalizerEntryLabel,
                            trailing = strings.settings.equalizerEntryHint,
                            showDivider = showDivider,
                            onClick = { showEqualizer = true },
                        )
                    }

                    SettingsRowKind.LIVE_UPDATES -> {
                        Column(Modifier.fillMaxWidth()) {
                            LiveUpdateSettingsRow()
                            if (showDivider) SettingsRowDivider()
                        }
                    }

                    SettingsRowKind.ACTION_JUMP -> {
                        val lifecycleOwner = LocalLifecycleOwner.current
                        DisposableEffect(lifecycleOwner) {
                            val observer = LifecycleEventObserver { _, event ->
                                if (event == Lifecycle.Event.ON_RESUME) backgroundBatteryRefresh++
                            }
                            lifecycleOwner.lifecycle.addObserver(observer)
                            onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
                        }
                        val allowed = remember(backgroundBatteryRefresh) {
                            BackgroundActivity.isUnrestricted(context)
                        }
                        SettingActionRow(
                            label = rowTitle(strings, entry, updateStrings),
                            trailing = if (allowed) strings.batteryStatusAllowed else strings.batteryStatusDenied,
                            showDivider = showDivider,
                            onClick = {
                                val launched = runCatching {
                                    context.startActivity(
                                        if (allowed) BackgroundActivity.settingsListIntent()
                                        else BackgroundActivity.requestIntent(context)
                                    )
                                    true
                                }.getOrElse {
                                    runCatching {
                                        context.startActivity(BackgroundActivity.appDetailsIntent(context))
                                        true
                                    }.getOrElse { false }
                                }
                                if (launched) {
                                    if (allowed) {
                                        Toast.makeText(
                                            context,
                                            strings.batteryAlreadyAllowed,
                                            Toast.LENGTH_SHORT,
                                        ).show()
                                    }
                                    backgroundBatteryRefresh++
                                } else {
                                    Toast.makeText(
                                        context,
                                        strings.batteryJumpFailed,
                                        Toast.LENGTH_SHORT,
                                    ).show()
                                    Log.w(
                                        "SettingsGroup",
                                        "battery row: 直达弹窗与降级路径都失败 entry=${entry.id}",
                                    )
                                }
                            }
                        )
                    }

                    SettingsRowKind.CLEAR_CACHE -> {
                        val colors = LocalMetroColors.current
                        val accentInk = arrisAccentInk()
                        val limitBytes = (offlineCacheMb.toLong().coerceAtLeast(1L)) * 1024L * 1024L
                        val usageFraction = (cacheUsage.audioBytes.toFloat() / limitBytes.toFloat()).coerceIn(0f, 1f)
                        Column(Modifier.fillMaxWidth().padding(bottom = 10.dp)) {
                            SectionTitle(strings.storageSectionTitle)
                            SettingActionRow(
                                label = strings.cacheSizeLabel(cacheUsage.totalBytes),
                                accent = true,
                                trailing = strings.clearCache,
                                onClick = { showClearCacheConfirm = true }
                            )
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(horizontal = 16.dp)
                                    .padding(bottom = 10.dp)
                                    .height(6.dp)
                                    .clip(AppShapes.full)
                                    .background(colors.onBackground.copy(alpha = 0.08f))
                            ) {
                                Box(
                                    modifier = Modifier
                                        .fillMaxHeight()
                                        .fillMaxWidth(usageFraction)
                                        .clip(AppShapes.full)
                                        .background(accentInk)
                                )
                            }
                            CacheUsageLine(strings.cacheUsageAudio, formatCacheBytes(cacheUsage.audioBytes))
                            CacheUsageLine(strings.cacheUsageImage, formatCacheBytes(cacheUsage.imageBytes))
                            CacheUsageLine(strings.cacheUsageOther, formatCacheBytes(cacheUsage.otherCacheBytes))
                        }
                        if (showDivider) SettingsRowDivider()
                    }

                    SettingsRowKind.OFFLINE_MANAGER -> {
                        SettingActionRow(
                            label = strings.offlineCacheManageLabel,
                            showDivider = showDivider,
                            onClick = { showOfflineCacheManager = true }
                        )
                    }

                    SettingsRowKind.BACKGROUND_GUIDE -> {
                        SettingActionRow(
                            label = rowTitle(strings, entry, updateStrings),
                            subtitle = rowSubtitle(strings, entry, updateStrings),
                            showDivider = showDivider,
                            onClick = { showBackgroundGuide = true },
                        )
                    }

                    SettingsRowKind.ABOUT_OPEN -> {
                        SettingActionRow(
                            label = rowTitle(strings, entry, updateStrings),
                            showDivider = showDivider,
                            onClick = onOpenAbout
                        )
                    }
                }
            }

    Box(modifier = Modifier.fillMaxSize()) {
        DetailScaffold(
            title = settingsGroupTitle(strings, group),
            onBack = onBack,
            navigationOverArtwork = false,
            header = { SettingsGroupHeader(group) },
            contentModifier = Modifier.wrapContentWidth().widthIn(max = 720.dp),
        ) {
            sections.forEachIndexed { secIdx, section ->
                if (section.standalone) {
                    section.entries.forEach { entry ->
                        item(key = entry.id) {
                            renderEntry(entry, false)
                        }
                    }
                } else {
                    item(key = "section.${group.id}.$secIdx.${section.entries.first().id}") {
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 16.dp)
                                .padding(bottom = 12.dp)
                                .arrisSurface(shape = AppShapes.large)
                        ) {
                            section.entries.forEachIndexed { idx, entry ->
                                renderEntry(entry, idx != section.entries.lastIndex)
                            }
                        }
                    }
                }
            }

            if (group == SettingsGroup.PLAYBACK) {
                // 「亮度表示时间新旧，不是频谱」——探针发现本版没有频域数据源，
                // 不写清楚用户一定会把按时序着色读成频谱（文案来自 i18n 的 WaveformStrings）。
                item(key = "hint.waveform_not_spectrum") {
                    MetroText(
                        strings.waveform.visualizerNotSpectrumHint,
                        color = LocalMetroColors.current.onSurfaceVariant,
                        style = LocalMetroTypography.current.caption,
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 8.dp)
                    )
                }
            }
        }

        if (showClearCacheConfirm) ClearCacheConfirmDialog(
            onConfirm = {
                showClearCacheConfirm = false
                coroutineScope.launch {
                    val (usage, cleared) = withContext(Dispatchers.IO) {
                        var ok = runCatching { ContentCache.clearAll() }.isSuccess
                        ok = runCatching { coil.Coil.imageLoader(context).memoryCache?.clear() }.isSuccess && ok
                        ok = runCatching { coil.Coil.imageLoader(context).diskCache?.clear() }.isSuccess && ok
                        ok = runCatching {
                            context.cacheDir?.listFiles()?.filter { it.name != CacheUsage.IMAGE_CACHE_DIR }
                                ?.map { it.deleteRecursively() }?.all { it } ?: true
                        }.getOrDefault(false) && ok
                        com.takahashirinta.ncrust.cache.OfflineCacheDownload.cancel()?.join()
                        ok = runCatching { OfflineAudioCache.clear(context) }.getOrDefault(false) && ok
                        measureCacheUsage(context) to ok
                    }
                    cacheUsage = usage
                    Toast.makeText(context, if (cleared) strings.cacheCleared else strings.offlineCacheOperationFailed, Toast.LENGTH_SHORT).show()
                }
            },
            onDismiss = { showClearCacheConfirm = false }
        )

        if (showOfflineCacheManager) {
            OfflineCacheManagerDialog(
                onDismiss = { showOfflineCacheManager = false },
                currentSongId = playerViewModel.currentSongId,
                // v3.3.0 · 用户建议：离线列表的行可直接点播。
                // 播放归 MainScreen 所有（队列 / currentQueueIndex / 持久化），
                // 所以这里只把「用户点了哪一首」交出去 —— 与从任意列表点歌**同一条链路**
                // （离线兜底 `recallOfflineCache` 会按 id 找回缓存里的 URL，不需要新路径）。
                onPlayTrack = { song -> song?.let { onPlaySong(it) } },
            )
        }

        // v4.2.0：后台播放保护引导页。与上面那个覆盖层同一层（Dialog），
        // 不做成导航页 —— 它只有「看完就关」一种退出方式，开一条路由要多动三处。
        if (showBackgroundGuide) {
            BackgroundGuideOverlay(onDismiss = { showBackgroundGuide = false })
        }
    }
}

/** Keep every mode visible, including when the next-line switch is hidden. */
@Composable
internal fun WidgetLyricModePicker(current: String, onSelect: (String) -> Unit) {
    val copy = LocalStrings.current.widget
    val colors = LocalMetroColors.current
    val accent = arrisAccentInk()
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp)) {
        MetroText(copy.widgetMode, color = colors.onBackground,
            style = TextStyle(fontSize = 17.sp, lineHeight = 24.sp, fontWeight = FontWeight.SemiBold),
            modifier = Modifier.padding(top = 6.dp, bottom = 10.dp).semantics { heading() })
        Column(Modifier.fillMaxWidth().arrisSurface().selectableGroup()) {
            WidgetSettings.modes.forEachIndexed { index, mode ->
                val selected = mode == current
                val icon = when (mode) {
                    WidgetSettings.FOLLOW -> Icons.Default.Sync
                    WidgetSettings.WORD -> Icons.Default.GraphicEq
                    WidgetSettings.LINE -> Icons.Default.Lyrics
                    else -> Icons.Default.VisibilityOff
                }
                Row(Modifier.fillMaxWidth().heightIn(min = 52.dp)
                    .background(if (selected) colors.primary.copy(.10f) else Color.Transparent)
                    .selectable(selected, role = Role.RadioButton) { if (!selected) onSelect(mode) }
                    .padding(horizontal = 16.dp, vertical = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    MetroIcon(icon, null, tint = if (selected) accent else colors.onSurfaceVariant, sizeDp = 20.dp)
                    MetroText(copy.widgetModes[index], modifier = Modifier.weight(1f),
                        color = if (selected) accent else colors.onBackground,
                        style = TextStyle(fontSize = 15.sp, lineHeight = 22.sp,
                            fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium))
                    if (selected) MetroIcon(Icons.Default.Check, null, tint = accent, sizeDp = 20.dp)
                    else Spacer(Modifier.width(20.dp))
                }
            }
        }
        if (current == WidgetSettings.FOLLOW || current == WidgetSettings.WORD) {
            MetroText(copy.widgetModeHint, color = colors.onSurfaceVariant,
                style = LocalMetroTypography.current.caption.copy(lineHeight = 19.sp),
                modifier = Modifier.padding(top = 10.dp))
        }
    }
}

/** 纯函数：将某个二级分组的设置项按卡片区块分组，保持 registry 声明顺序不变。 */
internal data class SettingsCardSection(
    val standalone: Boolean,
    val entries: List<SettingsEntry>,
)

internal fun partitionSettingsSections(rows: List<SettingsEntry>): List<SettingsCardSection> {
    val result = mutableListOf<SettingsCardSection>()
    val current = mutableListOf<SettingsEntry>()
    fun flush() {
        if (current.isNotEmpty()) {
            result.add(SettingsCardSection(standalone = false, entries = current.toList()))
            current.clear()
        }
    }
    for (entry in rows) {
        val kind = SettingsRenderPlan.rowKindOf(entry)
        when (kind) {
            SettingsRowKind.ACCOUNT_PROFILE,
            SettingsRowKind.ACCOUNT_QQ,
            SettingsRowKind.ACCOUNT_BILI,
            SettingsRowKind.INTERNAL,
            SettingsRowKind.HOSTED_ELSEWHERE -> continue

            SettingsRowKind.WIDGET_ADD,
            SettingsRowKind.WIDGET_MODE -> {
                flush()
                result.add(SettingsCardSection(standalone = true, entries = listOf(entry)))
            }

            SettingsRowKind.BACKGROUND_PICKER,
            SettingsRowKind.CLEAR_CACHE -> {
                flush()
                current.add(entry)
            }

            else -> current.add(entry)
        }
    }
    flush()
    return result
}

/** 顶部 74dp 留给圆形返回按钮和渐隐，外层已处理系统栏。 */
@Composable
internal fun SettingsGroupHeader(group: SettingsGroup) {
    val strings = LocalStrings.current
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .statusBarsPadding()
            .padding(start = 16.dp, end = 16.dp, top = 74.dp, bottom = 18.dp)
    ) {
        MetroText(
            settingsGroupTitle(strings, group),
            color = LocalMetroColors.current.onBackground,
            modifier = Modifier.semantics { heading() },
            style = LocalMetroTypography.current.pageHeading.copy(fontSize = 28.sp, lineHeight = 36.sp,
                fontWeight = FontWeight.SemiBold, letterSpacing = (-0.6).sp),
            maxLines = 2,
            overflow = TextOverflow.Ellipsis,
        )
        Spacer(Modifier.height(8.dp))
        MetroText(
            settingsGroupSubtitle(strings, group),
            color = LocalMetroColors.current.onSurfaceVariant,
            style = LocalMetroTypography.current.bodySmall.copy(lineHeight = 21.sp),
            maxLines = 3,
            overflow = TextOverflow.Ellipsis,
        )
    }
}

// ─────────────────────────────────────────────────────────────────────────
// 行文案：`when (entry.id)` 的每个分支都读 **registry 里那条 entry 的 titleKey/subtitleKey
// 所指的同一个属性**（注释里逐条写出属性名）。本任务禁止改 ui/i18n，所以这里不能新增词条；
// 「路径真实存在」由 SettingsRegistryTest.everyTitleKeyResolvesToARealStringsAccessorPath
// 用 i18n 快照单独钉住。
// ─────────────────────────────────────────────────────────────────────────

/** 行标题（= `entry.titleKey` 指的那个属性）。 */
private fun rowTitle(strings: Strings, entry: SettingsEntry, updateStrings: UpdateStrings): String = when (entry.id) {
    "wifi_quality" -> strings.wifiQualityLabel                 // titleKey = wifiQualityLabel
    "mobile_quality" -> strings.mobileQualityLabel             // titleKey = mobileQualityLabel
    "gapless_playback" -> strings.gaplessSectionTitle          // titleKey = gaplessSectionTitle
    "keep_screen_on" -> strings.keepScreenOnLabel              // titleKey = keepScreenOnLabel
    "audio_visualizer" -> strings.audioVisualizerLabel         // titleKey = audioVisualizerLabel
    "auto_rotate" -> strings.autoRotateLabel                   // titleKey = autoRotateLabel
    // v3.4.13：文案暂住在 UpdateStrings（主 agent 并入 Strings.update 后改成 strings.update.autoCheckTitle）
    "update_auto_check" -> updateStrings.autoCheckTitle
    // 4.0.1：检查更新的显式入口。**必须在这里有分支** —— rowTitle 的兜底是 entry.id，
    // 漏了就会在屏幕上印出 "action.check_update" 这种原始 id（真机截图确认过）。
    "action.check_update" -> updateStrings.checkNow
    "artist_reco_enabled" -> strings.artistRecoTitle           // titleKey = artistRecoTitle
    "bilibili_enabled" -> strings.bilibiliEnabledLabel         // titleKey = bilibiliEnabledLabel
    // v3.4.8：文案住在新的 `Strings.bili` 组（registry 的 titleKey 是 `bili.xxx` 裸路径）。
    // `bilibili_prefer_flac` 是**开关行**，开关行只能用 rowTitle（没有 MetroDropdownRow
    // 那种显式 label 参数）—— 所以这三条都必须在这里登记，否则标题会渲染成裸 id。
    "bilibili_quality_cap" -> strings.bili.biliQualityCapLabel
    "bilibili_prefer_flac" -> strings.bili.biliPreferFlacLabel
    "bilibili_subtitle_lang" -> strings.bili.biliSubtitleLangLabel
    "page_transition_enabled" -> strings.motion.pageTransitionLabel
    WidgetSettings.NEXT_LINE -> strings.widget.widgetNextLine
    "media_bilingual_lyrics" -> strings.mediaLyrics.bilingual
    "media_lyric_primary" -> strings.mediaLyrics.primary
    "lyrics_translation" -> strings.lyricsTranslationLabel
    "lyrics_word_animation" -> strings.lyricsWordAnimationLabel
    "lyrics_sweep_quality" -> strings.lyricsSweepQualityLabel
    "lyrics_font_scale" -> strings.lyricsFontScaleLabel
    "lyrics_in_media_session" -> strings.lyricsInMediaSessionLabel
    "lyrics_ttml_enabled" -> strings.lyricsTtmlEnabledLabel
    "lyrics_ttml_first" -> strings.lyricsTtmlFirstLabel
    "lyrics_romanization" -> strings.lyricsRomanizationLabel
    "lyrics_dynamic_font" -> strings.dynamicFontLabel
    "motion_tier" -> strings.waveform.motionIntensityLabel           // titleKey = waveform.motionIntensityLabel
    "ui_motion_enabled" -> strings.waveform.uiMotionLabel            // titleKey = waveform.uiMotionLabel
    // v3.0.0：五个独立动效开关（文案同样住在 Strings.waveform）
    "motion_shockwave" -> strings.waveform.motionShockwaveLabel
    "motion_halo" -> strings.waveform.motionHaloLabel
    "motion_particles" -> strings.waveform.motionParticlesLabel
    "motion_wave_bands" -> strings.waveform.motionWaveBandsLabel
    "motion_breathing" -> strings.waveform.motionBreathingLabel
    MotionPrefs.KEY_FLUID_BACKDROP -> strings.waveform.motionFluidBackdropLabel
    // v3.2.0：界面律动那一层（律动总闸 + 三个细粒度开关），文案住在 Strings.waveform。
    "motion_rhythm_enabled" -> strings.waveform.motionRhythmLabel
    "motion_cover_float" -> strings.waveform.motionCoverFloatLabel
    "motion_lyric_pulse" -> strings.waveform.motionLyricPulseLabel
    "motion_bar_pulse" -> strings.waveform.motionBarPulseLabel
    "theme_mode" -> strings.themeModeSectionTitle
    "theme_color_index" -> strings.themeSectionTitle
    "accent_source" -> strings.accentSourceSectionTitle
    "language_code" -> strings.languageSectionTitle
    "custom_bg_enabled" -> strings.bgSectionTitle
    "offline_cache_mb" -> strings.offlineCacheLimitLabel
    "action.background_activity" -> strings.batteryTitle
    // v4.2.0：文案住在 `Strings.settings.backgroundGuide` 组（registry 的 titleKey 是组路径）。
    "action.background_guide" -> strings.settings.backgroundGuide.pageTitle
    "action.about_open" -> strings.aboutButton
    // 6 个波形项的文案住在 `Strings.waveform`（i18n 侧 v2.8.0 新增的组），
    // registry 里 titleKey 为 null 是**刻意**的（见 SettingsRenderPlanTest 的断言）。
    "visualizer_tier" -> strings.waveform.visualizerTierLabel
    "visualizer_showcase" -> strings.waveform.visualizerShowcaseLabel
    "visualizer_shockwave" -> strings.waveform.visualizerShockwaveLabel
    "visualizer_particles" -> strings.waveform.visualizerParticlesLabel
    "visualizer_perspective" -> strings.waveform.visualizerPerspectiveLabel
    "visualizer_drag" -> strings.waveform.visualizerDragLabel
    else -> entry.id
}

/** 行描述（= `entry.subtitleKey` 指的那个属性；没有副标题的项返回 null）。 */
private fun rowSubtitle(strings: Strings, entry: SettingsEntry, updateStrings: UpdateStrings): String? = when (entry.id) {
    "gapless_playback" -> strings.gaplessDescription
    "keep_screen_on" -> strings.keepScreenOnHint
    "audio_visualizer" -> strings.audioVisualizerDescription
    "auto_rotate" -> strings.autoRotateDescription
    // v3.4.13：文案暂住在 UpdateStrings
    "update_auto_check" -> updateStrings.autoCheckDescription
    "action.check_update" -> null
    // v4.2.0：厂商保活引导页那一行的说明（同一组文案）。
    "action.background_guide" -> strings.settings.backgroundGuide.entryHint
    "page_transition_enabled" -> strings.motion.pageTransitionDescription
    "lyrics_in_media_session" -> strings.lyricsInMediaSessionHint
    "lyrics_romanization" -> strings.lyricsRomanizationHint
    "lyrics_dynamic_font" -> strings.dynamicFontHint
    "ui_motion_enabled" -> strings.waveform.uiMotionDescription
    "motion_shockwave" -> strings.waveform.motionShockwaveDescription
    "motion_halo" -> strings.waveform.motionHaloDescription
    "motion_particles" -> strings.waveform.motionParticlesDescription
    "motion_wave_bands" -> strings.waveform.motionWaveBandsDescription
    "motion_breathing" -> strings.waveform.motionBreathingDescription
    MotionPrefs.KEY_FLUID_BACKDROP -> strings.waveform.motionFluidBackdropDescription
    "motion_rhythm_enabled" -> strings.waveform.motionRhythmDescription
    "motion_cover_float" -> strings.waveform.motionCoverFloatDescription
    "motion_lyric_pulse" -> strings.waveform.motionLyricPulseDescription
    "motion_bar_pulse" -> strings.waveform.motionBarPulseDescription
    "bilibili_enabled" -> strings.bilibiliEnabledDescription
    // v3.4.8：三条 B 站专属设置各自的说明（开关行必须给副标题 —— 只说标题的
    // 「允许无损与 Hi-Res」无法回答「要花多少流量」「需要什么账号」）。
    "bilibili_quality_cap" -> strings.bili.biliQualityCapDescription
    "bilibili_prefer_flac" -> strings.bili.biliPreferFlacDescription
    "bilibili_subtitle_lang" -> strings.bili.biliSubtitleLangDescription
    WidgetSettings.NEXT_LINE -> strings.widget.widgetNextHint
    "media_bilingual_lyrics" -> strings.mediaLyrics.bilingualHint
    "media_lyric_primary" -> strings.mediaLyrics.primaryHint
    "lyrics_translation" -> strings.lyricsTranslationHint
    else -> null
}

/** 档位索引是否落在"依赖 FLAC 解码器"的档位（与 SongUrlFetcher 的判定同源）。 */
private fun isFlacTierIndex(index: Int): Boolean {
    val level = PlayerViewModel.QUALITY_LEVELS.getOrNull(index) ?: return false
    return SongUrlFetcher.isFlacTier(level)
}

/**
 * 主题模式三选一：跟随系统 / 深色 / 浅色。
 *
 * 用共用的 [ArrisSegmentedTabs]（圆角分段 + 选中淡入淡出），不再手搓三个方框：
 * 同一个"短选项集"概念在应用里只该有一种形态 —— 库页的分类切换也是这个控件。
 */
@Composable
private fun ThemeModeSelector(
    selected: ThemeMode,
    labels: Triple<String, String, String>,
    onSelect: (ThemeMode) -> Unit
) {
    val options = listOf(
        ThemeMode.SYSTEM to labels.first,
        ThemeMode.DARK to labels.second,
        ThemeMode.LIGHT to labels.third
    )
    val index = options.indexOfFirst { it.first == selected }.coerceAtLeast(0)
    ArrisSegmentedTabs(
        items = options.map { it.second },
        selected = index,
        onSelect = { onSelect(options[it].first) },
        modifier = Modifier.padding(horizontal = 16.dp),
    )
}

/** 清除缓存确认弹窗。 */
@Composable
private fun ClearCacheConfirmDialog(
    onConfirm: () -> Unit,
    onDismiss: () -> Unit
) {
    val strings = LocalStrings.current
    Dialog(onDismissRequest = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .arrisSurface(shape = AppShapes.extraLarge, emphasized = true)
                .padding(24.dp)
        ) {
            MetroText(
                strings.clearCache,
                color = LocalMetroColors.current.onBackground,
                style = LocalMetroTypography.current.titleLarge.copy(fontWeight = FontWeight.Bold),
            )
            Spacer(Modifier.height(12.dp))
            MetroText(
                strings.clearCacheConfirm,
                color = LocalMetroColors.current.onSurfaceVariant,
                style = LocalMetroTypography.current.bodyMedium,
            )
            Spacer(Modifier.height(24.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.End
            ) {
                DialogButton(text = strings.cancel, accent = false, onClick = onDismiss)
                Spacer(Modifier.width(12.dp))
                DialogButton(text = strings.clearCache, accent = true, onClick = onConfirm)
            }
        }
    }
}

/**
 * 语言下拉。闭合态显示当前选中语言名 + 箭头；点击弹出所有语言。
 *
 * 多语言鲁棒：闭合态 Text 设 maxLines=1 + Ellipsis + weight(1f)。极长名如
 * "Советский русский"/"Middle English" 最多截断，绝不换行撑破箭头位置。
 */
@Composable
internal fun MetroLanguageDropdown(
    selectedCode: String,
    presets: List<LanguagePreset>,
    onSelect: (String) -> Unit
) {
    val selected = presets.find { it.code == selectedCode } ?: presets.first()
    var expanded by remember { mutableStateOf(false) }

    Box(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .arrisSurface(shape = AppShapes.medium)
                .clickable { expanded = true }
                .heightIn(min = 52.dp)
                .padding(horizontal = 16.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            MetroText(
                selected.displayName,
                color = LocalMetroColors.current.onBackground,
                style = TextStyle(fontSize = 14.sp),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f)
            )
            Spacer(Modifier.width(8.dp))
            MetroIcon(
                Icons.Default.ArrowDropDown,
                contentDescription = null,
                tint = LocalMetroColors.current.onSurfaceVariant,
                sizeDp = 20.dp,
            )
        }

        // UWP ComboBox 移植:选中项落回锚点原位,内部滚动到选中语言。
        val selectedIndex = presets.indexOfFirst { it.code == selectedCode }.coerceAtLeast(0)
        MetroSelectorFlyout(
            expanded = expanded,
            onDismissRequest = { expanded = false },
            options = presets.map { it.displayName },
            selectedIndex = selectedIndex,
            onSelect = { index ->
                onSelect(presets[index].code)
                expanded = false
            },
        )
    }
}
