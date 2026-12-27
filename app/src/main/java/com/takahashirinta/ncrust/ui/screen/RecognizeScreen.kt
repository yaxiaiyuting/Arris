/* Arris · Copyright (c) 2026 yaxiaiyuting, GPLv3. */
package com.takahashirinta.ncrust.ui.screen

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.media.projection.MediaProjectionConfig
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.content.pm.PackageManager
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.ActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.style.LineBreak
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.em
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.withResumed
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.takahashirinta.ncrust.auth.CookieManager
import com.takahashirinta.ncrust.player.LiveUpdateKind
import com.takahashirinta.ncrust.player.LiveUpdateNotifier
import com.takahashirinta.ncrust.recognize.*
import com.takahashirinta.ncrust.ui.components.ArrisButton
import com.takahashirinta.ncrust.ui.components.MetroIconButtonSurface
import com.takahashirinta.ncrust.ui.components.RecordSleeve
import com.takahashirinta.ncrust.ui.components.SoundBars
import com.takahashirinta.ncrust.ui.components.arrisAccentInk
import com.takahashirinta.ncrust.ui.components.drawVinyl
import com.takahashirinta.ncrust.ui.components.fittedTabSize
import com.takahashirinta.ncrust.ui.components.ArrisSegmentedTabs
import com.takahashirinta.ncrust.ui.components.arrisSurface
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.i18n.RecognitionText
import com.takahashirinta.ncrust.ui.i18n.browse
import com.takahashirinta.ncrust.ui.theme.AppShapes
import io.github.takahashirinta.kanesumi.core.theme.*
import kotlinx.coroutines.*

private enum class RecognitionSource(
    val label: RecognitionText, val prompt: RecognitionText, val disclosure: RecognitionText,
) {
    MICROPHONE(RecognitionText.MIC, RecognitionText.NEARBY, RecognitionText.MIC_INFO),
    PLAYBACK(RecognitionText.DEVICE, RecognitionText.KEEP_PLAYING, RecognitionText.DEVICE_INFO),
}

private enum class RecognitionPhase { IDLE, AUTHORIZATION, RECORDING, MATCHING }

/**
 * Only a user-started attempt can capture or submit, and it ends when the screen leaves.
 *
 * 结果卡片上的「点按播放 / 长按去搜索」交给调用方落地：[RecogMatch] 只有元数据（没有播放地址），
 * 只有调用方知道该拿 providerTrackId 去换详情、还是干脆退到搜索页。两个回调都给空实现，
 * 这样只关心「返回」的既有调用点不用跟着改，签名扩展是向后兼容的。
 */
@Composable
fun RecognizeScreen(
    onBack: () -> Unit,
    onPlayMatch: (RecogMatch) -> Unit = {},
    onSearchMatch: (RecogMatch) -> Unit = {},
) {
    val context = LocalContext.current
    val strings = LocalStrings.current
    val scope = rememberCoroutineScope()
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    var source by remember { mutableStateOf(RecognitionSource.MICROPHONE) }
    var phase by remember { mutableStateOf(RecognitionPhase.IDLE) }
    var job by remember { mutableStateOf<Job?>(null) }
    var generation by remember { mutableIntStateOf(0) }
    var countdown by remember { mutableIntStateOf(0) }
    var status by remember { mutableStateOf(RecognitionSource.MICROPHONE.prompt) }
    var result by remember { mutableStateOf<RecogOutcome?>(null) }
    var audioPermissionResult by remember { mutableStateOf<CompletableDeferred<Boolean>?>(null) }
    var projectionResult by remember { mutableStateOf<CompletableDeferred<ActivityResult>?>(null) }

    val permission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        audioPermissionResult?.complete(granted)
        audioPermissionResult = null
    }
    val projection = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { grant ->
        projectionResult?.complete(grant)
        projectionResult = null
    }

    suspend fun requestAudioPermission(): Boolean {
        if (ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) {
            return true
        }
        val reply = CompletableDeferred<Boolean>()
        audioPermissionResult = reply
        try {
            permission.launch(Manifest.permission.RECORD_AUDIO)
        } catch (e: RuntimeException) {
            audioPermissionResult = null
            throw e
        }
        return reply.await()
    }

    suspend fun requestPlaybackConsent(): Intent? {
        val manager = checkNotNull(context.getSystemService(MediaProjectionManager::class.java))
        val intent = if (Build.VERSION.SDK_INT >= 34) {
            manager.createScreenCaptureIntent(MediaProjectionConfig.createConfigForDefaultDisplay())
        } else {
            manager.createScreenCaptureIntent()
        }
        val reply = CompletableDeferred<ActivityResult>()
        projectionResult = reply
        try {
            projection.launch(intent)
        } catch (e: RuntimeException) {
            projectionResult = null
            throw e
        }
        val grant = reply.await()
        return grant.data.takeIf { grant.resultCode == Activity.RESULT_OK }
    }

    fun cancel() {
        generation++
        job?.cancel()
        job = null
        phase = RecognitionPhase.IDLE
        countdown = 0
        status = RecognitionText.STOPPED
    }

    fun start() {
        if (phase != RecognitionPhase.IDLE || audioPermissionResult != null || projectionResult != null ||
            !lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)
        ) return
        val startingSession = CookieManager.snapshot()
        if (!startingSession.hasCredential) {
            status = RecognitionText.LOGIN
            return
        }
        val captureSource = source
        val attempt = ++generation
        val liveOwner = Any()
        phase = RecognitionPhase.AUTHORIZATION
        result = null
        status = RecognitionText.PERMISSION
        job = scope.launch {
            try {
                if (!requestAudioPermission()) {
                    status = RecognitionText.NEED_AUDIO
                    return@launch
                }
                lifecycle.withResumed { }
                val consent = if (captureSource == RecognitionSource.PLAYBACK) {
                    status = RecognitionText.ALLOW_DEVICE
                    requestPlaybackConsent() ?: run {
                        status = RecognitionText.NO_CONSENT
                        return@launch
                    }
                } else null
                lifecycle.withResumed { }
                ensureActive()
                val snapshot = CookieManager.snapshot()
                val cookie = snapshot.cookie.orEmpty()
                // A refresh during the system dialog can replace the token without changing accounts.
                if (snapshot.loginGeneration != startingSession.loginGeneration || cookie.isBlank()) {
                    status = RecognitionText.ACCOUNT_CHANGED
                    return@launch
                }

                phase = RecognitionPhase.RECORDING
                status = if (captureSource == RecognitionSource.PLAYBACK) RecognitionText.DEVICE_RUNNING
                    else RecognitionText.MIC_RUNNING
                val ticker = launch {
                    for (left in 10 downTo 1) {
                        if (generation == attempt) {
                            countdown = left
                            LiveUpdateNotifier.post(context, LiveUpdateKind.RECOGNITION, liveOwner,
                                strings.browse.recognize, RecognitionText.LISTENING.text(strings), percent = (10 - left) * 10)
                        }
                        delay(1_000)
                    }
                    if (generation == attempt) countdown = 0
                }
                val clip = try {
                    if (consent == null) {
                        val bytes = runInterruptible(Dispatchers.IO) { AacRecorder.record(context) }
                        bytes?.let { RecogInput.Encoded(it, "audio/mp4", AacRecorder.DEFAULT_DURATION_MS.toLong()) }
                    } else {
                        when (val captured = PlaybackRecognitionService.capture(context, consent)) {
                            is PlaybackCaptureResult.Recorded -> captured.clip
                            is PlaybackCaptureResult.Failed -> {
                                status = when (captured.reason) {
                                    RecogFailure.SILENT_INPUT -> RecognitionText.SILENT
                                    RecogFailure.PERMISSION_DENIED -> RecognitionText.INTERRUPTED
                                    RecogFailure.TIMEOUT -> RecognitionText.TIMEOUT
                                    else -> RecognitionText.DEVICE_FAILED
                                }
                                return@launch
                            }
                        }
                    }
                } finally {
                    ticker.cancel()
                    if (generation == attempt) countdown = 0
                }
                ensureActive()
                if (clip == null) {
                    status = RecognitionText.MIC_FAILED
                    return@launch
                }
                if (!CookieManager.isCurrent(snapshot)) {
                    status = RecognitionText.ACCOUNT_CHANGED
                    return@launch
                }
                phase = RecognitionPhase.MATCHING
                status = RecognitionText.MATCHING
                LiveUpdateNotifier.post(context, LiveUpdateKind.RECOGNITION, liveOwner, strings.browse.recognize, status.text(strings))
                val outcome = withContext(Dispatchers.IO) {
                    NeteaseRecognizeProvider(cookieProvider = { cookie }).recognize(clip)
                }
                ensureActive()
                if (!CookieManager.isCurrent(snapshot)) {
                    status = RecognitionText.ACCOUNT_CHANGED
                    return@launch
                }
                result = outcome
                status = when (outcome) {
                    is RecogOutcome.Matched -> RecognitionText.FOUND
                    is RecogOutcome.Failed -> when (outcome.failure) {
                        RecogFailure.NO_MATCH -> RecognitionText.NO_MATCH
                        RecogFailure.NO_NETWORK -> RecognitionText.OFFLINE
                        RecogFailure.PERMISSION_DENIED, RecogFailure.QUOTA_EXCEEDED -> RecognitionText.CHECK_ACCOUNT
                        else -> RecognitionText.FAILED
                    }
                }
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                if (generation == attempt) status = RecognitionText.FAILED
            } finally {
                LiveUpdateNotifier.cancel(context, LiveUpdateKind.RECOGNITION, liveOwner)
                if (generation == attempt) {
                    phase = RecognitionPhase.IDLE
                    countdown = 0
                    job = null
                }
            }
        }
    }

    DisposableEffect(lifecycle) {
        val observer = LifecycleEventObserver { _, event ->
            // The permission activity can hide this Activity. Only actual capture or submission is interrupted.
            if (event == Lifecycle.Event.ON_STOP && (phase == RecognitionPhase.RECORDING || phase == RecognitionPhase.MATCHING)) {
                cancel()
            }
        }
        lifecycle.addObserver(observer)
        onDispose {
            lifecycle.removeObserver(observer)
            job?.cancel()
        }
    }
    BackHandler { cancel(); onBack() }
    RecognitionContent(
        source = source,
        phase = phase,
        countdown = countdown,
        status = status.text(strings),
        result = result,
        onBack = { cancel(); onBack() },
        onSelectSource = {
            source = it
            status = it.prompt
            result = null
        },
        onAction = { if (phase == RecognitionPhase.IDLE) start() else cancel() },
        onPlayMatch = onPlayMatch,
        onSearchMatch = onSearchMatch,
    )
}

@Composable
private fun RecognitionContent(
    source: RecognitionSource,
    phase: RecognitionPhase,
    countdown: Int,
    status: String,
    result: RecogOutcome?,
    onBack: () -> Unit,
    onSelectSource: (RecognitionSource) -> Unit,
    onAction: () -> Unit,
    onPlayMatch: (RecogMatch) -> Unit,
    onSearchMatch: (RecogMatch) -> Unit,
) {
    val c = LocalMetroColors.current
    val strings = LocalStrings.current
    val busy = phase != RecognitionPhase.IDLE
    Box(Modifier.fillMaxSize().background(c.background), contentAlignment = Alignment.TopCenter) {
        Column(Modifier.widthIn(max = 560.dp).fillMaxHeight().statusBarsPadding()
            .verticalScroll(rememberScrollState()).navigationBarsPadding().padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                MetroIconButtonSurface(Icons.AutoMirrored.Filled.ArrowBack, strings.back, onBack)
                MetroText(strings.browse.recognize, color = c.onBackground, modifier = Modifier.semantics { heading() },
                    style = LocalMetroTypography.current.pageHeading.copy(fontSize = 26.sp, lineHeight = 1.2.em))
            }
            BoxWithConstraints(Modifier.fillMaxWidth()) {
                val labels = RecognitionSource.entries.map { it.label.text(strings) }
                ArrisSegmentedTabs(
                    items = labels,
                    selected = source.ordinal,
                    enabled = if (busy) listOf(false, false) else null,
                    labelSize = fittedTabSize(labels, maxWidth / labels.size - 12.dp, 14.sp),
                    onSelect = { onSelectSource(RecognitionSource.entries[it]) },
                )
            }
            RecognitionCard(source, phase, countdown, status, result is RecogOutcome.Matched, result != null, onAction)
            val match = (result as? RecogOutcome.Matched)?.match
            if (match != null) {
                RecognitionMatchRow(match, onPlayMatch, onSearchMatch)
                MetroText(RecognitionText.GESTURES.text(strings),
                    color = c.onSurfaceVariant, style = LocalMetroTypography.current.caption)
            }
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                MetroText(RecognitionText.BUDGET.text(strings), color = arrisAccentInk(), style = LocalMetroTypography.current.caption)
                MetroText(source.disclosure.text(strings),
                    color = c.onSurfaceVariant, style = TextStyle(fontSize = 12.sp, lineHeight = 20.sp))
            }
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
internal fun RecognitionMatchRow(
    match: RecogMatch,
    onPlayMatch: (RecogMatch) -> Unit,
    onSearchMatch: (RecogMatch) -> Unit,
) {
    val c = LocalMetroColors.current
    val strings = LocalStrings.current
    Row(Modifier.fillMaxWidth().arrisSurface()
        .combinedClickable(
            role = Role.Button,
            onClickLabel = RecognitionText.PLAY.text(strings),
            onLongClickLabel = strings.tabSearch,
            onClick = { onPlayMatch(match) },
            onLongClick = { onSearchMatch(match) },
        )
        .padding(16.dp), verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        RecordSleeve(Modifier.width(56.dp))
        Column(Modifier.weight(1f)) {
            MetroText(match.title, color = c.onBackground, style = LocalMetroTypography.current.titleMedium)
            if (match.artist.isNotBlank()) MetroText(match.artist, color = c.onSurfaceVariant)
            if (match.album.isNotBlank()) MetroText(match.album, color = c.onSurfaceVariant, style = LocalMetroTypography.current.caption)
        }
        MetroIcon(Icons.Default.PlayArrow, null, tint = arrisAccentInk(), sizeDp = 24.dp)
    }
}

@Composable
private fun RecognitionCard(
    source: RecognitionSource,
    phase: RecognitionPhase,
    countdown: Int,
    status: String,
    matched: Boolean,
    hasResult: Boolean,
    onAction: () -> Unit,
) {
    val c = LocalMetroColors.current
    val strings = LocalStrings.current
    val compact = LocalDensity.current.fontScale >= 1.3f || LocalConfiguration.current.screenHeightDp < 680
    val action = when {
        phase != RecognitionPhase.IDLE -> RecognitionText.STOP
        hasResult -> RecognitionText.AGAIN
        else -> RecognitionText.START
    }
    Column(Modifier.fillMaxWidth().arrisSurface(shape = AppShapes.extraLarge).padding(if (compact) 16.dp else 24.dp),
        verticalArrangement = Arrangement.spacedBy(if (compact) 12.dp else 20.dp),
        horizontalAlignment = Alignment.CenterHorizontally) {
        RecognitionGraphic(source, countdown, matched, processing = phase == RecognitionPhase.MATCHING, compact = compact)
        if (countdown > 0) {
            MetroText("${RecognitionText.LISTENING.text(strings)} · ${countdown}s",
                color = c.onBackground, style = TextStyle(fontSize = 18.sp, lineHeight = 24.sp,
                    fontWeight = FontWeight.SemiBold, textAlign = TextAlign.Center))
        }
        MetroText(status, color = c.onBackground, style = TextStyle(fontSize = 15.sp, lineHeight = 22.sp,
            textAlign = TextAlign.Center, lineBreak = LineBreak.Heading),
            modifier = Modifier.fillMaxWidth().semantics { liveRegion = LiveRegionMode.Polite })
        ArrisButton(action.text(strings), Modifier.fillMaxWidth(), onClick = onAction)
    }
}

@Composable
private fun RecognitionGraphic(
    source: RecognitionSource, countdown: Int, matched: Boolean, processing: Boolean, compact: Boolean,
) {
    val c = LocalMetroColors.current
    val diameter = if (compact) 108.dp else 156.dp
    val ink = arrisAccentInk().copy(alpha = .6f)
    Row(Modifier.widthIn(max = 404.dp).fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        SoundBars(Modifier.weight(1f).height(diameter * .26f), ink)
        Box(Modifier.size(diameter), contentAlignment = Alignment.Center) {
            Canvas(Modifier.fillMaxSize()) {
                val radius = size.minDimension / 2f - 6.dp.toPx()
                drawVinyl(center, radius - 6.dp.toPx(), c.primary)
                // Ten marks represent the recording time. Only a real countdown advances the arc.
                repeat(10) { index ->
                    val angle = Math.toRadians(index * 36.0 - 90.0)
                    val vector = Offset(kotlin.math.cos(angle).toFloat(), kotlin.math.sin(angle).toFloat())
                    drawLine(ink, center + vector * (radius - 1.dp.toPx()), center + vector * (radius + 2.dp.toPx()),
                        strokeWidth = 1.dp.toPx(), cap = StrokeCap.Round)
                }
                if (countdown > 0 || matched || processing) drawArc(c.primary, -90f,
                    if (matched || processing) 360f else (10 - countdown).coerceIn(0, 10) * 36f, false,
                    topLeft = center - Offset(radius, radius), size = Size(radius * 2f, radius * 2f),
                    style = Stroke(2.dp.toPx(), cap = StrokeCap.Round))
            }
            val icon = when {
                matched -> Icons.Default.Check
                source == RecognitionSource.PLAYBACK -> Icons.Default.GraphicEq
                else -> Icons.Default.Mic
            }
            Box(Modifier.size(diameter * .32f).background(c.primary, AppShapes.full), contentAlignment = Alignment.Center) {
                MetroIcon(icon, contentDescription = null, tint = c.onPrimary, sizeDp = diameter * .2f)
            }
        }
        SoundBars(Modifier.weight(1f).height(diameter * .26f), ink)
    }
}
