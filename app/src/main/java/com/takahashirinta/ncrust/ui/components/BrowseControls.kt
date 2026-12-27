/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Clear
import androidx.compose.material.icons.outlined.Search
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.takahashirinta.ncrust.ui.BottomOverlayInsetDp
import com.takahashirinta.ncrust.ui.HeightClass
import com.takahashirinta.ncrust.ui.LocalHeightClass
import com.takahashirinta.ncrust.ui.i18n.LocalStrings
import com.takahashirinta.ncrust.ui.theme.AppShapes
import io.github.takahashirinta.kanesumi.controls.MetroProgressIndicator
import io.github.takahashirinta.kanesumi.core.theme.LocalMetroColors
import io.github.takahashirinta.kanesumi.core.theme.MetroIcon
import io.github.takahashirinta.kanesumi.core.theme.MetroText

/** Each caller still owns its query, search scope and submit behavior. */
@Composable
internal fun ArrisSearchField(
    value: String,
    hint: String,
    onValueChange: (String) -> Unit,
    modifier: Modifier = Modifier,
    loading: Boolean = false,
    onClear: () -> Unit = { onValueChange("") },
    onDone: (() -> Unit)? = null,
    shortHint: String = hint,
) {
    val colors = LocalMetroColors.current
    val focusManager = LocalFocusManager.current
    val ink = arrisAccentInk()
    var focused by remember { mutableStateOf(false) }
    BasicTextField(
        value = value,
        onValueChange = onValueChange,
        singleLine = true,
        keyboardActions = KeyboardActions(onSearch = { if (onDone != null) onDone() else focusManager.clearFocus() }),
        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
        textStyle = TextStyle(color = colors.onBackground, fontSize = 16.sp),
        cursorBrush = SolidColor(ink),
        modifier = modifier.fillMaxWidth().onFocusChanged { focused = it.isFocused }
            .background(colors.surface, AppShapes.large)
            .border(if (focused) 1.5.dp else 1.dp, if (focused) ink else colors.divider, AppShapes.large),
        decorationBox = { field ->
            Row(Modifier.fillMaxWidth().heightIn(min = 52.dp).padding(start = 16.dp, end = 4.dp),
                verticalAlignment = Alignment.CenterVertically) {
                MetroIcon(Icons.Outlined.Search, null, tint = if (focused) ink else colors.onSurfaceVariant, sizeDp = 21.dp)
                Spacer(Modifier.width(10.dp))
                Box(Modifier.weight(1f).padding(vertical = 12.dp)) {
                    if (value.isEmpty()) {
                        BoxWithConstraints(Modifier.fillMaxWidth()) {
                            val compact = shortHint != hint && widestBoldLabel(listOf(hint), 15.sp) > maxWidth
                            MetroText(if (compact) shortHint else hint, color = colors.onSurfaceVariant,
                                style = TextStyle(fontSize = 15.sp), maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                    }
                    field()
                }
                if (loading) MetroProgressIndicator(sizeDp = 20.dp, color = colors.primary)
                if (value.isNotEmpty()) {
                    Box(Modifier.size(48.dp).clip(AppShapes.full).clickable(role = Role.Button, onClick = onClear),
                        contentAlignment = Alignment.Center) {
                        MetroIcon(Icons.Default.Clear, LocalStrings.current.clearSearchButton,
                            tint = colors.onSurfaceVariant, sizeDp = 20.dp)
                    }
                }
            }
        },
    )
}

@Composable
internal fun EmptyCollection(
    title: String,
    actionLabel: String? = null,
    onSearch: (() -> Unit)? = null,
    modifier: Modifier = Modifier,
    detail: String? = null,
) {
    val colors = LocalMetroColors.current
    val height = LocalHeightClass.current
    val compact = height != HeightClass.Regular
    Column(
        modifier.fillMaxSize().verticalScroll(rememberScrollState())
            .padding(start = 24.dp, end = 24.dp, top = if (compact) 10.dp else 28.dp, bottom = BottomOverlayInsetDp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        if (height != HeightClass.Tiny) {
            RecordSleeve(Modifier.width(if (compact) 112.dp else 156.dp))
            Spacer(Modifier.height(if (compact) 10.dp else 18.dp))
        }
        MetroText(title, color = colors.onBackground, style = TextStyle(fontSize = 18.sp,
            lineHeight = 25.sp, textAlign = TextAlign.Center, fontWeight = FontWeight.SemiBold))
        if (detail != null) {
            Spacer(Modifier.height(8.dp))
            MetroText(detail, modifier = Modifier.widthIn(max = 300.dp), color = colors.onSurfaceVariant,
                style = TextStyle(fontSize = 14.sp, lineHeight = 21.sp, textAlign = TextAlign.Center))
        }
        if (onSearch != null && actionLabel != null) {
            Spacer(Modifier.height(if (compact) 10.dp else 16.dp))
            Row(Modifier.clip(AppShapes.full).background(colors.primary)
                .clickable(role = Role.Button, onClick = onSearch)
                .heightIn(min = 48.dp).padding(horizontal = 22.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                MetroIcon(Icons.Outlined.Search, null, tint = colors.onPrimary, sizeDp = 18.dp)
                MetroText(actionLabel, color = colors.onPrimary,
                    style = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.SemiBold))
            }
        }
    }
}
