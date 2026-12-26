package com.takahashirinta.ncrust.ui.i18n

import org.junit.Assert.assertTrue
import org.junit.Test

class FirstRunStringsTest {
    @Test fun namedSettingsDestinationsMatchTheVisibleTab() {
        for (code in listOf("zh-CN", "zh-TW", "en-US")) {
            val label = browseStringsForCode(code).profileTab
            assertTrue(code, firstRunStringsForCode(code).summary.contains(label))
        }
    }
}
