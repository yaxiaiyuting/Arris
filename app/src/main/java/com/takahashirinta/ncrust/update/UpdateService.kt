/*
 * Arris —— 本 Fork（https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 *
 * 移植自上游 Ncrust c14b1be / 3e462c4，按本 Fork 的仓库 / 版本线 / 资产名 / 签名通道改写。
 * 关键差异：GitHub 源固定为 yaxiaiyuting/Arris；currentVersion 从 `3.4.12-gpl`
 * 这种 versionName 解析；资产按 release/debug 通道选择；检查请求串行化。
 */

package com.takahashirinta.ncrust.update

import android.content.Context
import com.takahashirinta.ncrust.player.LiveUpdateKind
import com.takahashirinta.ncrust.player.LiveUpdateNotifier
import com.takahashirinta.ncrust.player.progressPercent
import android.content.Intent
import android.content.SharedPreferences
import android.net.Uri
import android.provider.Settings
import androidx.core.content.FileProvider
import com.takahashirinta.ncrust.BuildConfig
import com.takahashirinta.ncrust.network.awaitBufferedResponse
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.HttpUrl.Companion.toHttpUrlOrNull
import okhttp3.Request
import java.io.File
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong

/** 更新检查的状态（全局单例持有，因此离开页面 / 重组都不会丢）。 */
data class UpdateState(
    val available: UpdateInfo? = null,
    val dismissedVersion: AppVersion? = null,
    val checking: Boolean = false,
    val autoCheckEnabled: Boolean = true,
    val lastCheckAt: Long = 0L
) {
    /** 该不该在底部导航画圆点 / 用户页显示横幅。 */
    val shouldNotify: Boolean get() = UpdateNotifier.shouldNotify(available, dismissedVersion)
}

/**
 * 下载与校验的进度。
 *
 * 每个非 Idle 状态都带 [target]（稳定资产标识），页面据此**只认自己目标的进度与结果**：
 * 下载过 A 没安装、随后发现 B 进入 B 页时，A 的 [Ready] 绝不能被当成 B 的安装包。
 */
sealed interface DownloadState {
    data object Idle : DownloadState

    /** [total] 为 0 表示总长未知。 */
    data class Downloading(val downloaded: Long, val total: Long, val target: String) : DownloadState

    data class Verifying(val target: String) : DownloadState

    data class Ready(val file: File, val info: UpdateInfo) : DownloadState

    data class Failed(val reason: FailureReason, val target: String) : DownloadState
}

/**
 * 把全局下载状态收窄到某个页面目标：别的目标的进度 / 结果一律当 Idle，
 * 这样 B 页不会显示 A 的进度，更不会拿 A 的 [DownloadState.Ready] 去安装。
 */
internal fun DownloadState.forTarget(target: String): DownloadState = when (this) {
    is DownloadState.Ready ->
        if (info.targetKey == target && file.isFile) this else DownloadState.Idle
    is DownloadState.Downloading -> if (this.target == target) this else DownloadState.Idle
    is DownloadState.Verifying -> if (this.target == target) this else DownloadState.Idle
    is DownloadState.Failed -> if (this.target == target) this else DownloadState.Idle
    DownloadState.Idle -> DownloadState.Idle
}

/** 下载 / 校验失败的原因，界面按它选文案与退路。 */
enum class FailureReason {
    /** 网络失败或过慢——给「在浏览器中打开」的退路。 */
    NETWORK,

    /** 包名不对：下载到的不是本应用的包。 */
    PACKAGE_MISMATCH,

    /** versionCode 不高于当前。 */
    VERSION_NOT_HIGHER,

    /** 签名与已安装应用不同，系统会拒装。 */
    SIGNATURE_MISMATCH,

    /** 文件读不出 APK 信息（不是合法 APK / 被截断）。 */
    ARCHIVE_UNREADABLE
}

/** 一次检查的结果，只有手动检查才需要区分（自动检查一律静默）。 */
sealed interface CheckOutcome {
    data class Found(val info: UpdateInfo) : CheckOutcome

    data object UpToDate : CheckOutcome

    data object Failed : CheckOutcome
}

/**
 * 应用内更新的唯一状态源（单例，与 `RetrofitClient` / `LibraryManager` 同一套服务定位器风格）。
 *
 * 职责与边界：
 *  - 查 GitHub Releases（匿名、只读、不带任何 token / cookie）；
 *  - 冷启动后由调用方延迟触发 [autoCheck]：24 小时最多一次、失败静默、可在设置里关掉；
 *  - 手动 [checkNow] 不受 24 小时限制，失败由界面提示；
 *  - 下载与校验跑在**应用级协程作用域**里，离开更新页不中断（进度是 StateFlow）。
 *
 * 「稍后」的语义：记住被推迟的版本，圆点与横幅消失，直到出现更高的版本
 * （[UpdateNotifier]）。
 */
object UpdateService {

    const val USER_AGENT = "Arris-Android"

    /**
     * 参与分段轮转的源数量上限（4.0.15）。
     *
     * 分段数本身是 4：源少于 4 条时会有源被复用；源多于 4 条只是稀释带宽。
     * 取 2 是因为实测里"最快那条"往往就是 gh-proxy/镜像这类单一 CDN，多一条同时下载
     * 既能互补又能避免把鸡蛋放一个篮子；再多收益就小了，还多付探测时间的代价。
     */
    const val SEGMENT_SOURCES = 2

    // 首选**自有域名**的接口：`/api/releases` 由 Worker 代取 GitHub（服务端没有墙），
    // 并把托管在本站的 APK 资产地址改写过去 —— 手机只要能访问本站，检查和下载都能完成。
    // GitHub 原接口作为兜底：接口挂了 / 域名被污染时仍能退回直连。
    /**
     * 更新源，**按体积从小到大**排（v3.9.0）。
     *
     * 真机裸连实测：手机到 Cloudflare 的 RTT 450–560ms、丢包 50–66%。
     * 原来只有一个 500KB 的 `/api/releases`，12s 预算经常拿不完 —— 表现就是「裸连检查更新失败」。
     * 现在第一档是 1.5KB 的 `/api/latest`（只要「有没有新版本」这一个事实），
     * 大接口只在前者拿不到时兜底；再加一条 jsDelivr 镜像（国内 CDN，走 GitHub 仓库里的同一份快照）。
     */
    private fun releasesSources(current: AppVersion): List<String> {
        val sources = mutableListOf<String>()
        // `/api/latest` 只描述主线最新版；LTS 用户拿它会得到「主线比当前大」的错判，
        // 所以 LTS 线跳过它，直接看完整列表（里面有 lts-3.7 那条滚动条目）。
        val onLts = current.major * 100 + current.minor == UpdateChecker.LTS_LINE
        if (!onLts) sources += "https://arris.de5.net/api/latest"
        sources += "https://arris.de5.net/api/releases"
        sources += "https://cdn.jsdelivr.net/gh/yaxiaiyuting/Arris@master/relay/public/api-fallback/releases-array.json"
        sources += "https://arris.de5.net/api-fallback/releases-array.json"
        sources += "https://api.github.com/repos/yaxiaiyuting/Arris/releases?per_page=100"
        return sources
    }

    /** 翻页上限，防病态的分页链把 60 次 / 小时限额烧光。 */
    private const val MAX_RELEASES_PAGES = 10

    private const val PREFS_NAME = "ncrust_settings"
    private const val KEY_AUTO_CHECK = "update_auto_check"
    private const val KEY_LAST_CHECK_AT = "update_last_check_at"
    private const val KEY_DISMISSED_VERSION = "update_dismissed_version"

    // 上次发现的结果落盘用**显式键**（不用 Gson 反射整个 data class）：R8 会剪掉未 keep
    // 的类的字段注解，反射绑定在 release 包里会退化（见根 AGENTS.md「Gson 反射 vs R8」）。
    private const val KEY_FOUND_VERSION = "update_found_version"
    private const val KEY_FOUND_ASSET_NAME = "update_found_asset_name"
    private const val KEY_FOUND_ASSET_URL = "update_found_asset_url"
    private const val KEY_FOUND_ASSET_SIZE = "update_found_asset_size"
    private const val KEY_FOUND_ASSET_ID = "update_found_asset_id"
    private const val KEY_FOUND_TAG = "update_found_tag"
    private const val KEY_FOUND_PAGE_URL = "update_found_page_url"
    private const val KEY_FOUND_PUBLISHED_AT = "update_found_published_at"
    private const val KEY_FOUND_BODY = "update_found_body"

    /** 24 小时最多自动检查一次（未认证的 GitHub API 限额是 60 次 / 小时 / IP）。 */
    private const val CHECK_INTERVAL_MS = 24L * 60L * 60L * 1000L

    /** 单次 HTTP call 的总预算（含连接、重定向、读响应体）。 */
    private const val CHECK_CALL_TIMEOUT_MS = 12_000L

    /** 整次检查（含换源重试）的总预算；到点就按失败处理，界面不会一直转圈。 */
    private const val CHECK_TOTAL_TIMEOUT_MS = 22_000L

    private const val DOWNLOAD_DIR = "updates"

    // 应用级作用域：下载期间用户离开更新页（甚至旋转 / 回到首页）都不能中断。
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    // 独立 OkHttpClient：RetrofitClient 的 client 会往请求里塞网易云 cookie，
    // 把登录态发给 GitHub 是不可接受的。
    private val client = com.takahashirinta.ncrust.network.AppHttp.builder()
        // v3.9.1：这条客户端一直没跟上 ncm 的地址族修复。
        // 真机裸连实测（手机 Wi-Fi 同时有 IPv4/IPv6）：
        //   curl -4 → HTTP 200，conn 0.39s / tls 1.43s
        //   curl -6 → 15 秒超时（IPv6 到 Cloudflare 完全不通）
        // 系统解析把 IPv6 排在前面，于是检查请求全耗在死地址上 —— 这就是「裸连找不到更新包」。
        .retryOnConnectionFailure(true)
        .connectTimeout(8, TimeUnit.SECONDS)
        .readTimeout(15, TimeUnit.SECONDS)
        // 关键：整条 call 的总预算。只设 connect/read 时，域名被黑洞（SYN 不回）或
        // 服务端慢慢吐字节会让一次检查挂上几分钟，界面就一直停在「正在检查…」。
        .callTimeout(CHECK_CALL_TIMEOUT_MS, TimeUnit.MILLISECONDS)
        .build()

    private val _state = MutableStateFlow(UpdateState())
    val state: StateFlow<UpdateState> = _state.asStateFlow()

    private val _download = MutableStateFlow<DownloadState>(DownloadState.Idle)
    val download: StateFlow<DownloadState> = _download.asStateFlow()
    private var downloadNoticeContext: Context? = null

    private var downloadJob: Job? = null
    private var downloader: UpdateDownloader? = null

    /** 当前下载任务的目标；用于「同一目标重复点 = 忽略，换目标 = 取消旧的再开」。 */
    private var activeTarget: String? = null

    /**
     * 检查请求串行化。
     *
     * 冷启动自动检查（splash 后 10s）与用户手动点「检查更新」可能撞在一起；
     * 两个请求各自写 `lastCheckAt` / `available` 会让结果取决于返回顺序。上游没有这层，
     * 这里补上：同一个进程内一次只发一轮 GitHub 请求（不改变失败/成功的语义）。
     */
    private val checkMutex = Mutex()

    /**
     * 下载任务代次。每次 [startDownload] / [cancelDownload] 都自增，
     * 旧任务的进度回调与收尾写状态前先比对代次——取消后旧任务必须彻底哑火，
     * 否则它捕获 `DownloadCancelledException` 时会把紧接着新开的下载覆盖成 Idle。
     */
    private val downloadGeneration = AtomicLong(0L)
    private var segmentBatch: SegmentedDownload.Batch? = null

    /** 当前版本：唯一来源是 `build.gradle.kts` 的 `versionName`（经 BuildConfig 注入）。 */
    fun currentVersion(): AppVersion? = ForkRelease.parseVersionName(BuildConfig.VERSION_NAME)

    /** 当前构建应下载的资产通道：debug 包只认 `-debug.apk`，release 包只认 `-release.apk`。 */
    fun preferredVariant(): String = ForkRelease.variantFor(BuildConfig.DEBUG)

    /**
     * 从 SharedPreferences 恢复状态。每次冷启动在 `MainActivity.onCreate` 调一次：
     * 24 小时窗口内不会再联网，但「上次发现的新版本」必须立刻能显示，
     * 否则用户重启应用后圆点与横幅会凭空消失一天。
     *
     * 恢复时按 [UpdateRecovery] 过滤：用户升级后重启，落盘的版本可能已不再更高，
     * 必须丢弃并清掉 prefs，否则会显示「更新到当前版本」。
     */
    fun init(context: Context) {
        val prefs = prefs(context)
        val stored = loadFound(prefs)
        val available = UpdateRecovery.restore(stored, currentVersion())
        if (stored != null && available == null) {
            clearFound(context)
        }
        _state.value = UpdateState(
            available = available,
            dismissedVersion = AppVersion.parseOrNull(prefs.getString(KEY_DISMISSED_VERSION, null)),
            checking = false,
            autoCheckEnabled = prefs.getBoolean(KEY_AUTO_CHECK, true),
            lastCheckAt = prefs.getLong(KEY_LAST_CHECK_AT, 0L)
        )
    }

    fun setAutoCheckEnabled(context: Context, enabled: Boolean) {
        prefs(context).edit().putBoolean(KEY_AUTO_CHECK, enabled).apply()
        _state.update { it.copy(autoCheckEnabled = enabled) }
    }

    /** 冷启动后的自动检查：受开关与 24 小时窗口约束，失败静默。 */
    suspend fun autoCheck(context: Context) = checkMutex.withLock {
        val snapshot = _state.value
        if (!snapshot.autoCheckEnabled) return@withLock
        val now = System.currentTimeMillis()
        if (now - snapshot.lastCheckAt < CHECK_INTERVAL_MS) return@withLock
        _state.update { it.copy(checking = true) }
        // finally 收尾：调用方是界面作用域（冷启动那个 LaunchedEffect / 用户页），
        // 中途被取消时若不给 checking 收尾，界面会永远停在「正在检查…」且入口点不动。
        try {
            applyOutcome(context, fetch())
        } finally {
            _state.update { it.copy(checking = false) }
        }
    }

    /** 手动检查：不受 24 小时限制，结果交给调用方提示。 */
    suspend fun checkNow(context: Context): CheckOutcome = checkMutex.withLock {
        _state.update { it.copy(checking = true) }
        try {
            val outcome = fetch()
            applyOutcome(context, outcome)
            outcome
        } finally {
            _state.update { it.copy(checking = false) }
        }
    }

    /** 用户在更新页点「稍后」：该版本不再提示，直到出现更高的版本。 */
    fun dismiss(context: Context, version: AppVersion) {
        prefs(context).edit().putString(KEY_DISMISSED_VERSION, version.storageString()).apply()
        _state.update { it.copy(dismissedVersion = version) }
    }

    /**
     * 下载并校验。[info] 的资产先落到 `cacheDir/updates/`，校验通过才把
     * [DownloadState.Ready] 交给界面去调起安装器。
     *
     * 重复调用（页面重组 / 连点）时若已有下载在跑，直接忽略。
     */

    /**
     * 先试**分段多线程**（v3.8.15），不适合或失败就回落到原来的单流下载器。
     *
     * 分流原则写在 [SegmentedDownload] 里：服务端不支持 Range、已有可续传残包、
     * 或任何一段失败，都退回单流 —— 快是加分项，下载成功是底线。
     */
    private fun downloadWithFallback(
        downloader: UpdateDownloader,
        info: UpdateInfo,
        directory: File,
        target: String,
        generation: Long,
        batch: SegmentedDownload.Batch,
        onProgress: (Long, Long) -> Unit,
    ): File {
        fun requireCurrent() {
            if (downloadGeneration.get() != generation) throw DownloadCancelledException()
        }
        requireCurrent()
        val fileName = fileNameOf(info)
        val dest = File(directory, fileName)
        // 4.0.9：多镜像。本站 → Gitee（配置后）→ ghproxy 若干；段按轮转分配。
        val mirrors = UpdateMirrors.sources(info.assetUrl, info.releaseTag, info.assetName)
        // 只有支持 206 的源才能参与分段；Gitee 附件会忽略 Range（回 200 全量），只做单流回退。
        val segmentation = if (!dest.isFile && info.assetSize > 4L * 1024 * 1024) {
            SegmentedDownload.probeAll(mirrors, batch)
        } else emptyList()
        // 4.0.15：**按实测速率挑源**，而不是按固定优先级。
        // 实测（国内 CMCC 家宽）同一份包：本站经 CF 40~850KB/s 剧烈波动、gh-proxy 2.7MB/s、
        // Gitee 不支持 Range。固定顺序在"某些时段 CF 刚好快"时反而拖慢；这里每次下载按当场测得的
        // 首块速率排序，只让最快的 [SEGMENT_SOURCES] 条参与分段轮转，其余留给单流回退。
        val ranked = segmentation.sortedByDescending { it.second.rateBps }
        val picked = ranked.take(SEGMENT_SOURCES)
        if (ranked.size > 1) {
            android.util.Log.i(
                "UpdateService",
                "mirror ranking: " + ranked.joinToString { "${it.first.substringAfterLast('/').take(24)}=${it.second.rateBps / 1024}KB/s" },
            )
        }
        val probe = picked.firstOrNull()?.second ?: segmentation.firstOrNull()?.second
        val giteeUrl = UpdateMirrors.giteeAsset(info.releaseTag, info.assetName)
        val minSegmentRateBps = 150L * 1024L
        requireCurrent()
        if (probe != null && probe.total == info.assetSize && !dest.isFile &&
            (giteeUrl == null || probe.rateBps >= minSegmentRateBps)
        ) {
            val temp = File(directory, "$fileName.seg.$generation")
            try {
                SegmentedDownload.download(picked.map { it.first }, temp, probe, batch, onProgress)
                synchronized(this) {
                    requireCurrent()
                    if (temp.renameTo(dest)) return dest
                }
            } catch (e: Exception) {
                requireCurrent()
                if (e is DownloadCancelledException) throw e
                android.util.Log.w("UpdateService", "segmented failed, using single stream", e)
            } finally {
                temp.delete()
            }
        }
        requireCurrent()
        // 4.0.10：单流回退优先走 Gitee 国内 CDN，再按本次探测速率排序的源，最后才是其余兜底源。
        // 这样即便前面探测源整体慢/超时，也不会在回退阶段再次卡死在慢节点上。
        val fallbackOrder = LinkedHashSet<String>()
        if (!giteeUrl.isNullOrBlank()) fallbackOrder += giteeUrl
        ranked.forEach { fallbackOrder += it.first }
        mirrors.forEach { fallbackOrder += it }
        var lastError: Throwable? = null
        for (mirror in fallbackOrder) {
            requireCurrent()
            try {
                return downloader.download(mirror, fileName, target, info.assetSize, onProgress)
            } catch (e: DownloadCancelledException) {
                throw e
            } catch (e: Throwable) {
                requireCurrent()
                lastError = e
                android.util.Log.w("UpdateService", "single stream via ${mirror.take(40)} failed: ${e.javaClass.simpleName}")
            }
        }
        throw (lastError ?: java.io.IOException("所有镜像都不可用"))
    }

    @Synchronized
    fun startDownload(context: Context, info: UpdateInfo) {
        val target = info.targetKey
        // 同一目标的重复点击（重组 / 连点）直接忽略；换了目标则取消旧任务再开新的。
        // 上游在这里对所有活动任务一律 return，导致「先下 A 没装，进入 B 页点下载没反应」。
        if (downloadJob?.isActive == true) {
            if (activeTarget == target) return
            cancelDownload()
        }
        val appContext = context.applicationContext
        val directory = File(appContext.cacheDir, DOWNLOAD_DIR)
        val active = UpdateDownloader(directory).apply { reserve(fileNameOf(info)) }
        downloader = active
        activeTarget = target
        val generation = downloadGeneration.incrementAndGet()
        downloadNoticeContext = appContext
        val batch = SegmentedDownload.Batch()
        segmentBatch = batch
        publish(generation, DownloadState.Downloading(0L, info.assetSize, target))
        downloadJob = scope.launch {
            try {
                val file = downloadWithFallback(
                    downloader = active,
                    info = info,
                    directory = directory,
                    target = target,
                    generation = generation,
                    batch = batch,
                ) { downloaded, total ->
                    publish(
                        generation,
                        DownloadState.Downloading(
                            downloaded = downloaded,
                            total = if (total > 0) total else info.assetSize,
                            target = target
                        )
                    )
                }
                publish(generation, DownloadState.Verifying(target))
                publish(generation, verify(appContext, file, info))
            } catch (_: DownloadCancelledException) {
                // 取消不是失败：半截文件留着，下次续传。代次已被 cancel 推高，这里多半是哑火。
                publish(generation, DownloadState.Idle)
            } catch (_: Exception) {
                // 半截文件同样留着（断点续传），只是状态上如实报告失败。
                publish(generation, DownloadState.Failed(FailureReason.NETWORK, target))
            }
        }
    }

    @Synchronized
    fun cancelDownload() {
        // 推高代次：旧任务之后的所有写状态（含 catch / finally）都被 publish 挡掉，
        // 不会覆盖紧接着新开的下载。
        val canceled = downloadGeneration.getAndIncrement()
        downloadNoticeContext?.let { LiveUpdateNotifier.cancel(it, LiveUpdateKind.DOWNLOAD, canceled) }
        segmentBatch?.cancel()
        segmentBatch = null
        downloader?.cancel()
        downloadJob?.cancel()
        downloadJob = null
        downloader = null
        activeTarget = null
        _download.value = DownloadState.Idle
    }

    /** 只有代次仍是当前任务的回调才允许写状态。 */
    @Synchronized
    private fun publish(generation: Long, state: DownloadState) {
        if (downloadGeneration.get() != generation) return
        _download.value = state
        val context = downloadNoticeContext ?: return
        when (state) {
            is DownloadState.Downloading -> LiveUpdateNotifier.post(
                context, LiveUpdateKind.DOWNLOAD, generation, "Arris 更新",
                "正在下载安装包", progressPercent(state.downloaded, state.total),
            )
            is DownloadState.Verifying -> LiveUpdateNotifier.post(
                context, LiveUpdateKind.DOWNLOAD, generation, "Arris 更新", "正在校验安装包",
            )
            else -> LiveUpdateNotifier.cancel(context, LiveUpdateKind.DOWNLOAD, generation)
        }
    }

    /**
     * 当前 [DownloadState.Ready]（若有）是否正好指向 [info] 这份资产，且文件还在。
     *
     * 界面用它做显示与安装的双重门控：目标不一致或文件已不在就返回 null，
     * 绝不能拿别的版本的已下载包去安装。
     */
    fun readyFor(info: UpdateInfo): DownloadState.Ready? =
        (_download.value as? DownloadState.Ready)
            ?.takeIf { it.info.targetKey == info.targetKey && it.file.isFile }

    /** 检查系统是否允许本应用发起 APK 安装。 */
    fun canInstallPackages(context: Context): Boolean =
        runCatching { context.packageManager.canRequestPackageInstalls() }.getOrDefault(false)

    /** 「安装未知应用」授权页；返回后由界面重新尝试安装。 */
    fun unknownSourcesIntent(context: Context): Intent =
        Intent(
            Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
            Uri.parse("package:${context.packageName}")
        )

    /** 交给系统安装器。签名 / 版本校验已由 [verify] 通过，这里只负责调起。 */
    fun installApk(context: Context, file: File): Boolean {
        val uri = runCatching {
            FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", file)
        }.getOrNull() ?: return false
        val intent = Intent(Intent.ACTION_VIEW).apply {
            setDataAndType(uri, "application/vnd.android.package-archive")
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        }
        return runCatching { context.startActivity(intent) }.isSuccess
    }

    private fun verify(context: Context, file: File, info: UpdateInfo): DownloadState {
        val installed = ApkArchive.readInstalled(context)
        val archive = ApkArchive.readArchive(context, file)
        if (installed == null || archive == null) {
            return DownloadState.Failed(FailureReason.ARCHIVE_UNREADABLE, info.targetKey)
        }
        return when (ApkVerification.check(archive, installed)) {
            ApkCheck.OK -> DownloadState.Ready(file, info)
            ApkCheck.PACKAGE_MISMATCH -> DownloadState.Failed(FailureReason.PACKAGE_MISMATCH, info.targetKey)
            ApkCheck.VERSION_NOT_HIGHER -> DownloadState.Failed(FailureReason.VERSION_NOT_HIGHER, info.targetKey)
            ApkCheck.SIGNATURE_MISMATCH -> DownloadState.Failed(FailureReason.SIGNATURE_MISMATCH, info.targetKey)
        }
    }

    /** 逐页拉取某个源；任一步失败返回 null，交给调用方换下一个源。 */
    private suspend fun fetchAllPages(firstUrl: String): List<String>? {
        val startedAt = android.os.SystemClock.elapsedRealtime()
        val host = runCatching { java.net.URI(firstUrl).host }.getOrNull() ?: firstUrl
        val pages = mutableListOf<String>()
        var url: String? = firstUrl
        var page = 0
        while (url != null && page < MAX_RELEASES_PAGES) {
            currentCoroutineContext().ensureActive()
            page++
            val request = Request.Builder()
                .url(url)
                .header("User-Agent", USER_AGENT)
                .header("Accept", "application/vnd.github+json")
                .build()
            val (body, next) = client.newCall(request).awaitBufferedResponse { it.isSuccessful }.use { response ->
                if (!response.isSuccessful) return null
                val text = response.body?.string() ?: return null
                text to nextPageUrl(response.header("Link"))
            }
            pages += normalizePage(body)
            url = next
        }
        android.util.Log.i(
            "UpdateService",
            "update-source ok host=$host pages=${pages.size} bytes=${pages.sumOf { it.length }} " +
                "elapsed=${android.os.SystemClock.elapsedRealtime() - startedAt}ms",
        )
        return pages.takeIf { url == null }
    }

    /**
     * 把 `/api/latest` 那种**单对象**响应归一成数组，让 [evaluateReleases] 只认一种形状。
     * 非对象 / 没有 `version` 时原样返回（交给下游按解析失败处理）。
     */
    private fun normalizePage(text: String): String {
        val parsed = runCatching { com.google.gson.JsonParser.parseString(text) }.getOrNull() ?: return text
        if (!parsed.isJsonObject) return text
        val obj = parsed.asJsonObject
        val version = obj.get("version")
            ?.takeIf { it.isJsonPrimitive && it.asJsonPrimitive.isString }?.asString ?: return text
        val apk = obj.get("apk")?.takeIf { it.isJsonObject }?.asJsonObject ?: return text
        val name = apk.get("name")?.takeIf { it.isJsonPrimitive && it.asJsonPrimitive.isString }?.asString
        val url = apk.get("url")?.takeIf { it.isJsonPrimitive && it.asJsonPrimitive.isString }?.asString
        if (ForkRelease.parseTag(version) == null || name == null || ForkRelease.parseAsset(name) == null ||
            url.isNullOrBlank() || url.toHttpUrlOrNull() == null) return text
        val release = com.google.gson.JsonObject()
        release.addProperty("tag_name", version)
        obj.get("publishedAt")?.let { release.add("published_at", it) }
        obj.get("pageUrl")?.let { release.add("html_url", it) }
        obj.get("body")?.let { release.add("body", it) }
        val assets = com.google.gson.JsonArray()
        val asset = com.google.gson.JsonObject()
        apk.get("id")?.let { asset.add("id", it) }
        asset.addProperty("name", name)
        apk.get("size")?.let { asset.add("size", it) }
        asset.addProperty("browser_download_url", url)
        assets.add(asset)
        release.add("assets", assets)
        val array = com.google.gson.JsonArray()
        array.add(release)
        return array.toString()
    }

    private suspend fun fetch(): CheckOutcome = withContext(Dispatchers.IO) {
        val current = currentVersion() ?: return@withContext CheckOutcome.Failed
        withTimeoutOrNull(CHECK_TOTAL_TIMEOUT_MS) {
            for (source in releasesSources(current)) {
                currentCoroutineContext().ensureActive()
                val outcome = try {
                    fetchAllPages(source)?.let { evaluateReleases(it, current, preferredVariant()) }
                } catch (e: CancellationException) {
                    throw e
                } catch (_: Exception) {
                    null
                }
                if (outcome != null) return@withTimeoutOrNull outcome
            }
            CheckOutcome.Failed
        } ?: CheckOutcome.Failed
    }

    /** 把一次检查的结果落进状态与 prefs。`checking` 由调用方的 finally 负责收尾。 */
    private fun applyOutcome(context: Context, outcome: CheckOutcome) {
        // 失败也记时间：否则每次冷启动都重试一遍，白烧未认证的 60 次 / 小时限额
        // （Windows 的 UpdateService 同样在失败后写缓存时间）。
        val now = System.currentTimeMillis()
        when (outcome) {
            is CheckOutcome.Found -> {
                persistFound(context, outcome.info)
                _state.update { it.copy(available = outcome.info, lastCheckAt = now) }
            }
            CheckOutcome.UpToDate -> {
                // 已经是最新（例如刚升级完）→ 清掉上次的结果，圆点与横幅随之消失。
                clearFound(context)
                _state.update { it.copy(available = null, lastCheckAt = now) }
            }
            CheckOutcome.Failed -> {
                _state.update { it.copy(lastCheckAt = now) }
            }
        }
        prefs(context).edit().putLong(KEY_LAST_CHECK_AT, now).apply()
    }

    private fun prefs(context: Context) =
        context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    private fun fileNameOf(info: UpdateInfo): String {
        // 资产名来自网络：只取最后一段，别让它带路径分隔符写出缓存目录之外。
        val safe = info.assetName.substringAfterLast('/').substringAfterLast('\\')
        return if (safe.isNotBlank() && safe.endsWith(".apk", ignoreCase = true)) safe else "ncrust-update.apk"
    }

    private fun persistFound(context: Context, info: UpdateInfo) {
        prefs(context).edit()
            .putString(KEY_FOUND_VERSION, info.version.storageString())
            .putString(KEY_FOUND_ASSET_NAME, info.assetName)
            .putString(KEY_FOUND_ASSET_URL, info.assetUrl)
            .putLong(KEY_FOUND_ASSET_SIZE, info.assetSize)
            .putString(KEY_FOUND_ASSET_ID, info.assetId)
            .putString(KEY_FOUND_TAG, info.releaseTag)
            .putString(KEY_FOUND_PAGE_URL, info.releasePageUrl)
            .putString(KEY_FOUND_PUBLISHED_AT, info.publishedAt)
            .putString(KEY_FOUND_BODY, info.body)
            .apply()
    }

    private fun clearFound(context: Context) {
        prefs(context).edit()
            .remove(KEY_FOUND_VERSION)
            .remove(KEY_FOUND_ASSET_NAME)
            .remove(KEY_FOUND_ASSET_URL)
            .remove(KEY_FOUND_ASSET_SIZE)
            .remove(KEY_FOUND_ASSET_ID)
            .remove(KEY_FOUND_TAG)
            .remove(KEY_FOUND_PAGE_URL)
            .remove(KEY_FOUND_PUBLISHED_AT)
            .remove(KEY_FOUND_BODY)
            .apply()
    }

    private fun loadFound(prefs: SharedPreferences): UpdateInfo? {
        val version = AppVersion.parseOrNull(prefs.getString(KEY_FOUND_VERSION, null)) ?: return null
        val url = prefs.getString(KEY_FOUND_ASSET_URL, null) ?: return null
        return UpdateInfo(
            version = version,
            assetName = prefs.getString(KEY_FOUND_ASSET_NAME, null) ?: "ncrust-update.apk",
            assetUrl = url,
            assetSize = prefs.getLong(KEY_FOUND_ASSET_SIZE, 0L),
            releaseTag = prefs.getString(KEY_FOUND_TAG, null),
            releasePageUrl = prefs.getString(KEY_FOUND_PAGE_URL, null),
            publishedAt = prefs.getString(KEY_FOUND_PUBLISHED_AT, null),
            body = prefs.getString(KEY_FOUND_BODY, null),
            assetId = prefs.getString(KEY_FOUND_ASSET_ID, null)
        )
    }
}
