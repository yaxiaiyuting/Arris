/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 */

package com.takahashirinta.ncrust.ui.player

import androidx.compose.ui.graphics.compositeOver
import androidx.compose.ui.graphics.toArgb
import com.takahashirinta.ncrust.ui.theme.CoverThemeExtractor
import com.takahashirinta.ncrust.ui.theme.DefaultNcrustColors
import com.takahashirinta.ncrust.ui.theme.LightNcrustColors
import com.takahashirinta.ncrust.ui.theme.color.CoverPalette
import com.takahashirinta.ncrust.ui.theme.contrastRatio
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class LyricContrastTest {
    @Test fun restingTranslationsHaveReadableInkInBothModesAndCoverPalettes() {
        for (dark in listOf(true, false)) {
            val base = if (dark) DefaultNcrustColors else LightNcrustColors
            val covers = listOf(0xff813d93, 0xff274b36, 0xffefc540, 0xff000000, 0xffffffff).map {
                CoverThemeExtractor.toNcrustColors(CoverPalette.fromSeed(it.toInt(), dark), base)
            }
            for (colors in covers + base) {
                val alpha = lyricCaptionAlpha(colors.background)
                if (dark) assertEquals(0.60f, alpha, 0f)
                val text = colors.onBackground.copy(alpha = alpha).compositeOver(colors.background)
                val ratio = contrastRatio(text.toArgb(), colors.background.toArgb())
                assertTrue("$text over ${colors.background} has contrast $ratio", ratio >= 4.5)
            }
        }
    }
}
