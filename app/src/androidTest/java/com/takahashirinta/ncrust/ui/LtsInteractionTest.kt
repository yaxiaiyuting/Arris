/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui

import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.test.SemanticsMatcher
import androidx.compose.ui.test.assert
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performSemanticsAction
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.unit.dp
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.takahashirinta.ncrust.MainActivity
import com.takahashirinta.ncrust.cache.OfflineTrack
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.i18n.zhCN
import com.takahashirinta.ncrust.ui.player.SlimProgressBar
import com.takahashirinta.ncrust.ui.screen.OfflineTrackList
import com.takahashirinta.ncrust.ui.theme.ArrisMetroTypography
import com.takahashirinta.ncrust.ui.theme.DefaultNcrustColors
import com.takahashirinta.ncrust.ui.theme.toMetroColors
import io.github.takahashirinta.kanesumi.core.theme.MetroTheme
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class LtsInteractionTest {
    @get:Rule val ui = createAndroidComposeRule<MainActivity>()

    private fun render(content: @Composable () -> Unit) {
        ui.runOnUiThread {
            ui.activity.setContent {
                CompositionLocalProvider(LocalStrings provides zhCN) {
                    MetroTheme(colors = DefaultNcrustColors.toMetroColors(true), typography = ArrisMetroTypography) {
                        content()
                    }
                }
            }
        }
        ui.waitForIdle()
    }

    @Test
    fun cancelledSwipeDoesNotSeekAndAccessibilityChecksDuration() {
        val duration = MutableStateFlow(60_000L)
        val progress = MutableStateFlow(0.2f)
        val buffering = MutableStateFlow(false)
        val seeks = mutableListOf<Float>()
        render { SlimProgressBar(progress, duration, buffering, { seeks.add(it) }) }
        val bar = ui.onNodeWithContentDescription(zhCN.playerUi.playbackPosition)
        bar.assertIsDisplayed().performTouchInput {
            down(center)
            moveTo(centerRight)
            cancel()
        }
        ui.runOnIdle { assertTrue(seeks.isEmpty()) }
        bar.performSemanticsAction(SemanticsActions.SetProgress) { seek ->
            assertFalse(seek(Float.NaN))
            assertTrue(seek(0.7f))
            assertTrue(seek(1.2f))
        }
        ui.runOnIdle {
            assertEquals(listOf(0.7f, 1f), seeks)
            duration.value = 0L
        }
        bar.assert(SemanticsMatcher.keyNotDefined(SemanticsActions.SetProgress))
        bar.performTouchInput {
            down(center)
            up()
        }
        ui.runOnIdle { assertEquals(2, seeks.size) }
    }

    @Test
    fun currentTrackCancelsPendingRemovalAndDoesNotReopenIt() {
        val row = OfflineTrack(songId = 98_710_001, name = "cache fixture")
        val selected = MutableStateFlow<Long?>(null)
        var removals = 0
        render {
            OfflineTrackList(
                listOf(row), emptyMap(), selected, Modifier, PaddingValues(0.dp),
                onPlay = {}, onRemoved = { removals++ },
            )
        }
        val confirm = zhCN.offlineCacheDeleteConfirm(checkNotNull(row.name))
        ui.onNodeWithContentDescription(zhCN.offlineCacheDeleteTrack).performClick()
        ui.onNodeWithText(confirm).assertIsDisplayed()
        ui.runOnIdle { selected.value = row.songId }
        ui.onNodeWithText(zhCN.offlineCachePlayingLocked).assertIsDisplayed()
        ui.onNodeWithText(confirm).assertDoesNotExist()
        ui.runOnIdle { selected.value = null }
        ui.onNodeWithContentDescription(zhCN.offlineCacheDeleteTrack).assertIsDisplayed()
        ui.onNodeWithText(confirm).assertDoesNotExist()
        ui.runOnIdle { assertEquals(0, removals) }
    }
}
