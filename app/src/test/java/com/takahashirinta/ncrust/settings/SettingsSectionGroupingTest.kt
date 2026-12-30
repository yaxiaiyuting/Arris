package com.takahashirinta.ncrust.settings

import com.takahashirinta.ncrust.ui.screen.partitionSettingsSections
import com.takahashirinta.ncrust.ui.settings.SettingsGroup
import com.takahashirinta.ncrust.ui.settings.SettingsRegistry
import com.takahashirinta.ncrust.ui.settings.SettingsRenderPlan
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Verifies card-section partitioning preserves exact registry order without drops or duplicates. */
class SettingsSectionGroupingTest {
    @Test
    fun `partitioning preserves every planned entry in exact order across all groups`() {
        for (group in SettingsRegistry.groups()) {
            val rows = SettingsRenderPlan.rowsOf(group.id) { null }
            val sections = partitionSettingsSections(rows)
            val flattened = sections.flatMap { it.entries }
            assertEquals(
                "Group ${group.id} order/membership changed",
                if (group == SettingsGroup.ACCOUNT) emptyList() else rows.map { it.id },
                flattened.map { it.id },
            )
            assertEquals(
                "Group ${group.id} has duplicate entries",
                flattened.size,
                flattened.map { it.id }.toSet().size,
            )
            assertTrue("Group ${group.id} has empty section", sections.all { it.entries.isNotEmpty() })
        }
    }
}
