package com.nebulynx.lynxion.ui

import android.media.MediaPlayer
import android.net.Uri
import android.widget.Toast
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.kyant.backdrop.Backdrop
import com.nebulynx.lynxion.R
import com.nebulynx.lynxion.model.ActiveMediaInfo
import com.nebulynx.lynxion.model.MediaStreamOption
import com.nebulynx.lynxion.model.TabGroupRecord
import com.nebulynx.lynxion.model.TabRecord
import com.nebulynx.lynxion.model.ThemePalette
import com.nebulynx.lynxion.storage.LynxionStorage
import kotlin.math.abs
import kotlin.math.roundToInt

enum class ActiveBrowserSheet {
    NONE,
    SHIELDS,
    MENU,
    COMMAND_PALETTE,
    MEDIA_PLAYER,
    MEDIA_DOWNLOADER
}

@Composable
fun TabGridOverlayCompose(
    visible: Boolean,
    tabs: List<TabRecord>,
    tabGroups: List<TabGroupRecord>,
    tabGroupsEnabled: Boolean,
    activeTabId: Long,
    columns: Int,
    cardHeightDp: Int,
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    onSelectTab: (TabRecord) -> Unit,
    onCloseTab: (TabRecord) -> Unit,
    onNewTab: (Boolean) -> Unit,
    onCreateGroup: (Long?) -> Unit,
    onToggleGroupCollapse: (String) -> Unit,
    onCycleTabGroup: (Long) -> Unit,
    onDismiss: () -> Unit
) {
    AnimatedVisibility(
        visible = visible,
        enter = fadeIn(animationSpec = LynxionSprings.Fluid) +
            scaleIn(initialScale = 0.90f, animationSpec = spring(dampingRatio = 0.78f, stiffness = 360f)),
        exit = fadeOut(animationSpec = LynxionSprings.Snappy) +
            scaleOut(targetScale = 0.92f, animationSpec = spring(dampingRatio = 0.85f, stiffness = 460f))
    ) {
        val textPrimary = Color(palette.textPrimary)
        val textMuted = Color(palette.textMuted)
        val accent = Color(palette.accentColor)
        val overlayBg = if (liquidGlass) {
            if (palette.light) Color(0xCCEDF1FA) else Color(0xCC0D0E14)
        } else {
            Color(palette.bgPrimary)
        }

        Column(
            modifier = Modifier
                .fillMaxSize()
                .background(overlayBg)
                .statusBarsPadding()
                .displayCutoutPadding()
                .navigationBarsPadding()
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Image(
                    painter = painterResource(if (palette.light) R.drawable.symbolic_light else R.drawable.symbolic_dark),
                    contentDescription = "Lynxion",
                    modifier = Modifier.size(22.dp)
                )
                Spacer(Modifier.width(10.dp))
                Text(
                    text = "Tabs (${tabs.size})",
                    color = textPrimary,
                    fontFamily = LynxionFont,
                    fontSize = 19.sp,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier.weight(1f)
                )
                LynxionLiquidPillButton(
                    onClick = { onNewTab(true) },
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = palette
                ) {
                    Text("Private", color = textPrimary, fontFamily = LynxionFont, fontSize = 13.sp)
                }
                Spacer(Modifier.width(8.dp))
                LynxionLiquidPillButton(
                    onClick = { onNewTab(false) },
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = palette,
                    accentFilled = true
                ) {
                    Text("+ New Tab", color = Color.White, fontFamily = LynxionFont, fontSize = 13.sp, fontWeight = FontWeight.Bold)
                }
                Spacer(Modifier.width(6.dp))
                LynxionLiquidPillButton(
                    onClick = onDismiss,
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = palette
                ) {
                    Text("Done", color = accent, fontFamily = LynxionFont, fontSize = 13.sp, fontWeight = FontWeight.Bold)
                }
            }

            if (tabGroupsEnabled) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .horizontalScroll(rememberScrollState())
                        .padding(horizontal = 14.dp, vertical = 4.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    LynxionLiquidPillButton(
                        onClick = { onCreateGroup(activeTabId) },
                        backdrop = backdrop,
                        liquidGlass = liquidGlass,
                        palette = palette,
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Text("+ New Group", color = accent, fontFamily = LynxionFont, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                    }
                    tabGroups.forEach { grp ->
                        val gCol = try { Color(android.graphics.Color.parseColor(grp.colorHex)) } catch (_: Exception) { accent }
                        val cnt = tabs.count { it.groupId == grp.id }
                        Row(
                            modifier = Modifier
                                .clip(CircleShape)
                                .background(gCol.copy(alpha = if (grp.collapsed) 0.14f else 0.24f))
                                .border(1.dp, gCol.copy(alpha = 0.7f), CircleShape)
                                .clickable { onToggleGroupCollapse(grp.id) }
                                .padding(horizontal = 10.dp, vertical = 5.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Box(Modifier.size(8.dp).clip(CircleShape).background(gCol))
                            Spacer(Modifier.width(6.dp))
                            Text(
                                text = "${grp.name} ($cnt)${if (grp.collapsed) " · Collapsed" else ""}",
                                color = textPrimary,
                                fontFamily = LynxionFont,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                        }
                    }
                }
            }

            val visibleTabs = remember(tabs.size, tabGroups, tabGroupsEnabled) {
                if (!tabGroupsEnabled) tabs
                else tabs.filter { t ->
                    val grp = tabGroups.firstOrNull { it.id == t.groupId }
                    grp == null || !grp.collapsed || t.id == activeTabId
                }
            }

            LazyVerticalGrid(
                columns = GridCells.Fixed(columns.coerceAtLeast(2)),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 6.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
                modifier = Modifier.weight(1f)
            ) {
                items(visibleTabs, key = { it.id }) { tab ->
                    val grp = tabGroups.firstOrNull { it.id == tab.groupId }
                    TabGridCardItem(
                        tab = tab,
                        group = grp,
                        tabGroupsEnabled = tabGroupsEnabled,
                        isActive = tab.id == activeTabId,
                        heightDp = cardHeightDp,
                        backdrop = backdrop,
                        liquidGlass = liquidGlass,
                        palette = palette,
                        onSelect = { onSelectTab(tab) },
                        onClose = { onCloseTab(tab) },
                        onCycleGroup = { onCycleTabGroup(tab.id) }
                    )
                }
            }
        }
    }
}

@Composable
private fun TabGridCardItem(
    tab: TabRecord,
    group: TabGroupRecord?,
    tabGroupsEnabled: Boolean,
    isActive: Boolean,
    heightDp: Int,
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    onSelect: () -> Unit,
    onClose: () -> Unit,
    onCycleGroup: () -> Unit
) {
    // Chrome swipe-to-close gesture on Tab Cards
    var dragOffsetX by remember(tab.id) { mutableFloatStateOf(0f) }
    val animX by animateFloatAsState(
        targetValue = dragOffsetX,
        animationSpec = spring(dampingRatio = 0.75f, stiffness = 450f),
        label = "tabSwipeX"
    )
    val accent = Color(palette.accentColor)
    val tintOverride = if (tab.isPrivate) {
        if (liquidGlass) Color(0xCC1E152E) else Color(0xFF1B1528)
    } else Color.Unspecified
    val grpColor = group?.let {
        try { Color(android.graphics.Color.parseColor(it.colorHex)) } catch (_: Exception) { accent }
    }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .height(heightDp.dp)
            .offset { IntOffset(animX.roundToInt(), 0) }
            .alpha((1f - (abs(animX) / 420f)).coerceIn(0.25f, 1f))
            .pointerInput(tab.id) {
                detectHorizontalDragGestures(
                    onDragEnd = {
                        if (abs(dragOffsetX) > 150f) onClose()
                        else dragOffsetX = 0f
                    },
                    onDragCancel = { dragOffsetX = 0f },
                    onHorizontalDrag = { _, delta -> dragOffsetX += delta }
                )
            }
            .lynxionGlassSurface(backdrop, liquidGlass, palette, cornerRadius = 18.dp, tintOverride = tintOverride)
            .then(
                if (isActive) {
                    Modifier.border(2.2.dp, accent, RoundedCornerShape(18.dp))
                } else if (grpColor != null) {
                    Modifier.border(1.4.dp, grpColor.copy(alpha = 0.78f), RoundedCornerShape(18.dp))
                } else Modifier
            )
            .clickable(onClick = onSelect)
            .padding(8.dp)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .height(30.dp)
                .padding(horizontal = 4.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Image(
                painter = painterResource(if (palette.light && !tab.isPrivate) R.drawable.symbolic_light else R.drawable.symbolic_dark),
                contentDescription = null,
                modifier = Modifier.size(15.dp)
            )
            if (tab.isPrivate) {
                Spacer(Modifier.width(5.dp))
                Text("PRIVATE", color = Color(0xFFA855F7), fontFamily = LynxionFont, fontSize = 9.sp, fontWeight = FontWeight.Bold)
            }
            Spacer(Modifier.width(6.dp))
            Text(
                text = tab.title.ifBlank { if (tab.isPrivate) "Private Tab" else "New Tab" },
                color = if (tab.isPrivate) Color.White else Color(palette.textPrimary),
                fontFamily = LynxionFont,
                fontSize = 12.5.sp,
                fontWeight = FontWeight.Bold,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f)
            )
            Box(
                modifier = Modifier
                    .size(26.dp)
                    .clip(CircleShape)
                    .clickable(onClick = onClose),
                contentAlignment = Alignment.Center
            ) {
                Text("×", color = Color(palette.textMuted), fontSize = 16.sp)
            }
        }

        Spacer(Modifier.height(6.dp))

        Box(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .background(Color(palette.surfaceElevated))
        ) {
            val bmp = tab.thumbnail
            if (bmp != null) {
                Image(
                    bitmap = bmp.asImageBitmap(),
                    contentDescription = null,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize()
                )
            } else {
                Image(
                    painter = painterResource(if (palette.light) R.drawable.symbolic_light else R.drawable.symbolic_dark),
                    contentDescription = null,
                    modifier = Modifier
                        .size(34.dp)
                        .align(Alignment.Center)
                )
            }
            val hostLabel = if (tab.url.startsWith("http")) (Uri.parse(tab.url).host ?: tab.url).removePrefix("www.") else tab.url
            Box(
                modifier = Modifier
                    .align(Alignment.BottomStart)
                    .padding(6.dp)
                    .clip(CircleShape)
                    .background(Color(0xBF141418))
                    .padding(horizontal = 8.dp, vertical = 2.dp)
            ) {
                Text(
                    text = hostLabel,
                    color = Color(0xFFE4E4E7),
                    fontFamily = LynxionFont,
                    fontSize = 10.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            if (tabGroupsEnabled && (group != null || isActive)) {
                val gCol = group?.let {
                    try { Color(android.graphics.Color.parseColor(it.colorHex)) } catch (_: Exception) { Color(palette.accentColor) }
                }
                Box(
                    modifier = Modifier
                        .align(Alignment.BottomEnd)
                        .padding(6.dp)
                        .clip(CircleShape)
                        .background(gCol?.copy(alpha = 0.85f) ?: Color(0x99282830))
                        .clickable(onClick = onCycleGroup)
                        .padding(horizontal = 8.dp, vertical = 2.dp)
                ) {
                    Text(
                        text = group?.name ?: "+ Group",
                        color = Color.White,
                        fontFamily = LynxionFont,
                        fontSize = 9.5.sp,
                        fontWeight = FontWeight.Bold
                    )
                }
            }
        }
    }
}

@Composable
fun BrowserSheetsOverlay(
    activeSheet: ActiveBrowserSheet,
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    tab: TabRecord?,
    storage: LynxionStorage,
    rev: Int,
    tabs: List<TabRecord>,
    activeMedia: ActiveMediaInfo,
    detectedMediaOptions: List<MediaStreamOption>,
    onDismiss: () -> Unit,
    onMutateSettings: () -> Unit,
    onCommand: (String) -> Unit,
    onSelectTab: (Long) -> Unit,
    onNavigate: (String) -> Unit,
    onDownloadUrl: (String) -> Unit,
    onMediaAction: (String) -> Unit
) {
    val showScrim = activeSheet != ActiveBrowserSheet.NONE
    AnimatedVisibility(visible = showScrim, enter = fadeIn(LynxionSprings.Fluid), exit = fadeOut(LynxionSprings.Snappy)) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(Color.Black.copy(alpha = 0.34f))
                .clickable(onClick = onDismiss)
        )
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .statusBarsPadding()
            .navigationBarsPadding()
            .imePadding()
            .padding(bottom = 82.dp, start = 14.dp, end = 14.dp)
    ) {
        // 1. Shields Popup (Brave / uBO + Kyant0 LiquidToggle)
        AnimatedVisibility(
            visible = activeSheet == ActiveBrowserSheet.SHIELDS && tab != null,
            enter = fadeIn(LynxionSprings.Fluid) + slideInVertically { it / 4 } + scaleIn(initialScale = 0.90f, animationSpec = spring(dampingRatio = 0.74f, stiffness = 360f)),
            exit = fadeOut(LynxionSprings.Snappy) + slideOutVertically { it / 4 } + scaleOut(targetScale = 0.92f),
            modifier = Modifier.align(Alignment.BottomCenter)
        ) {
            if (tab != null) {
                ShieldsSheetContent(backdrop, liquidGlass, palette, tab, storage, rev, onDismiss, onMutateSettings, onCommand)
            }
        }

        // 2. Hamburger Menu
        AnimatedVisibility(
            visible = activeSheet == ActiveBrowserSheet.MENU && tab != null,
            enter = fadeIn(LynxionSprings.Fluid) + slideInVertically { it / 4 } + scaleIn(initialScale = 0.90f, animationSpec = spring(dampingRatio = 0.74f, stiffness = 360f)),
            exit = fadeOut(LynxionSprings.Snappy) + slideOutVertically { it / 4 } + scaleOut(targetScale = 0.92f),
            modifier = Modifier.align(Alignment.BottomEnd)
        ) {
            if (tab != null) {
                HamburgerMenuContent(backdrop, liquidGlass, palette, tab, storage, onDismiss, onCommand)
            }
        }

        // 3. Arc Command Palette
        AnimatedVisibility(
            visible = activeSheet == ActiveBrowserSheet.COMMAND_PALETTE,
            enter = fadeIn(LynxionSprings.Fluid) + scaleIn(initialScale = 0.90f, animationSpec = spring(dampingRatio = 0.76f, stiffness = 380f)),
            exit = fadeOut(LynxionSprings.Snappy) + scaleOut(targetScale = 0.92f),
            modifier = Modifier.align(Alignment.Center)
        ) {
            CommandPaletteContent(backdrop, liquidGlass, palette, tabs, storage, onDismiss, onSelectTab, onNavigate, onCommand)
        }

        // 4. Media Player Popup
        AnimatedVisibility(
            visible = activeSheet == ActiveBrowserSheet.MEDIA_PLAYER,
            enter = fadeIn(LynxionSprings.Fluid) + slideInVertically { it / 4 } + scaleIn(initialScale = 0.92f, animationSpec = spring(dampingRatio = 0.75f, stiffness = 360f)),
            exit = fadeOut(LynxionSprings.Snappy) + slideOutVertically { it / 4 },
            modifier = Modifier.align(Alignment.BottomCenter)
        ) {
            MediaPlayerSheetContent(backdrop, liquidGlass, palette, tab?.title ?: "Lynxion Media Player", activeMedia, onMediaAction)
        }

        // 5. Media Downloader Sheet
        AnimatedVisibility(
            visible = activeSheet == ActiveBrowserSheet.MEDIA_DOWNLOADER,
            enter = fadeIn(LynxionSprings.Fluid) + slideInVertically { it / 4 } + scaleIn(initialScale = 0.92f, animationSpec = spring(dampingRatio = 0.75f, stiffness = 360f)),
            exit = fadeOut(LynxionSprings.Snappy) + slideOutVertically { it / 4 },
            modifier = Modifier.align(Alignment.BottomCenter)
        ) {
            MediaDownloaderSheetContent(backdrop, liquidGlass, palette, tab?.url ?: "", detectedMediaOptions, onDismiss, onDownloadUrl)
        }
    }
}

@Composable
private fun ShieldsSheetContent(
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    tab: TabRecord,
    storage: LynxionStorage,
    rev: Int,
    onDismiss: () -> Unit,
    onMutateSettings: () -> Unit,
    onCommand: (String) -> Unit
) {
    val _r = rev
    val rawHost = if (tab.url.startsWith("http")) Uri.parse(tab.url).host ?: tab.url else "lynxion"
    val cleanHost = rawHost.trim().lowercase()
    val isSiteHost = cleanHost.isNotEmpty() && cleanHost != "lynxion"
    val sitePaused = isSiteHost && storage.isHostShieldsPaused(cleanHost)
    val shieldsUp = storage.settings.adblockEnabled && storage.settings.adblockLevel != "off" && !sitePaused

    Column(
        modifier = Modifier
            .widthIn(max = 440.dp)
            .fillMaxWidth()
            .lynxionGlassSurface(backdrop, liquidGlass, palette, cornerRadius = 24.dp, elevated = true)
            .clickable(enabled = false) {}
            .padding(18.dp)
    ) {
        Text(
            text = if (shieldsUp) "Shields are UP · $rawHost" else "Shields PAUSED · $rawHost",
            color = if (shieldsUp) Color(0xFF22C55E) else Color(palette.textMuted),
            fontFamily = LynxionFont,
            fontSize = 15.5.sp,
            fontWeight = FontWeight.Bold
        )
        Text(
            text = "Blocked on tab: ${tab.blockedCount} · Total blocked: ${storage.blockedAdsTotal}",
            color = Color(palette.textMuted),
            fontFamily = LynxionFont,
            fontSize = 12.5.sp,
            modifier = Modifier.padding(top = 4.dp, bottom = 10.dp)
        )

        if (isSiteHost) {
            LynxionSettingsToggleRow("Enable Shields on $cleanHost", null, !sitePaused, {
                storage.setHostShieldsPaused(cleanHost, !it); onMutateSettings()
            }, backdrop, liquidGlass, palette, true)
        }
        LynxionSettingsToggleRow("Global Adblock & Trackers", null, storage.settings.adblockEnabled, {
            storage.settings.adblockEnabled = it; storage.saveSettings(); onMutateSettings()
        }, backdrop, liquidGlass, palette, true)
        LynxionSettingsToggleRow("Aggressive Blocking (uBO Strict)", null, storage.settings.adblockLevel == "aggressive", {
            storage.settings.adblockLevel = if (it) "aggressive" else "standard"; storage.saveSettings(); onMutateSettings()
        }, backdrop, liquidGlass, palette, true)
        LynxionSettingsToggleRow("Resist Fingerprinting (LibreWolf)", null, storage.settings.resistFingerprinting, {
            storage.settings.resistFingerprinting = it; storage.saveSettings(); onMutateSettings()
        }, backdrop, liquidGlass, palette, false)

        Spacer(Modifier.height(10.dp))
        Row(modifier = Modifier.fillMaxWidth()) {
            LynxionLiquidPillButton(
                onClick = { onDismiss(); onCommand("reload") },
                backdrop = backdrop,
                liquidGlass = liquidGlass,
                palette = palette
            ) {
                Text("Reload", color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp)
            }
            Spacer(Modifier.width(8.dp))
            LynxionLiquidPillButton(
                onClick = { onDismiss(); onCommand("shieldsSettings") },
                backdrop = backdrop,
                liquidGlass = liquidGlass,
                palette = palette,
                accentFilled = true,
                modifier = Modifier.weight(1f)
            ) {
                Text("Shields Settings →", color = Color.White, fontFamily = LynxionFont, fontSize = 13.5.sp, fontWeight = FontWeight.Bold)
            }
        }
    }
}

@Composable
private fun HamburgerMenuContent(
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    tab: TabRecord,
    storage: LynxionStorage,
    onDismiss: () -> Unit,
    onCommand: (String) -> Unit
) {
    val isBookmarked = storage.isBookmarked(tab.url)
    val textPrimary = Color(palette.textPrimary)
    val accent = Color(palette.accentColor)

    Column(
        modifier = Modifier
            .width(304.dp)
            .lynxionGlassSurface(backdrop, liquidGlass, palette, cornerRadius = 24.dp, elevated = true)
            .clickable(enabled = false) {}
            .padding(14.dp)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(bottom = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            listOf(
                Triple("←", tab.canGoBack, "back"),
                Triple("→", tab.canGoForward, "forward"),
                Triple("↻", true, "reload"),
                Triple(if (isBookmarked) "★" else "☆", true, "bookmark"),
                Triple("+", true, "newTab")
            ).forEach { (sym, enabled, cmd) ->
                LynxionLiquidPillButton(
                    onClick = { if (enabled) { onDismiss(); onCommand(cmd) } },
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = palette,
                    modifier = Modifier
                        .weight(1f)
                        .alpha(if (enabled) 1f else 0.35f)
                ) {
                    Text(sym, color = textPrimary, fontSize = 16.sp)
                }
            }
        }

        Column(
            modifier = Modifier
                .heightIn(max = 360.dp)
                .verticalScroll(rememberScrollState())
        ) {
            @Composable
            fun menuRow(label: String, badge: String? = null, cmd: String) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(12.dp))
                        .clickable { onDismiss(); onCommand(cmd) }
                        .padding(horizontal = 10.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(label, color = textPrimary, fontFamily = LynxionFont, fontSize = 14.5.sp, modifier = Modifier.weight(1f))
                    if (badge != null) {
                        Text(badge, color = accent, fontFamily = LynxionFont, fontSize = 11.5.sp, fontWeight = FontWeight.SemiBold)
                    }
                }
            }

            menuRow("New Private Tab", "Incognito", "newPrivateTab")
            if (storage.settings.extraCommandPalette) menuRow("Command Palette", "Ctrl+K", "commandPalette")
            if (storage.settings.readerViewExperiment) menuRow("Reader View", null, "readerView")
            if (storage.settings.mediaPlayerEnabled) menuRow("Media Player", null, "mediaPlayer")
            if (storage.settings.mediaDownloader) menuRow("Media Downloader", null, "mediaDownloader")
            menuRow("Find in Page", null, "findInPage")
            menuRow("Desktop Site", if (tab.desktopMode) "ON" else "OFF", "toggleDesktop")
            menuRow("Share Page", null, "share")
            menuRow("Bookmarks", "${storage.bookmarks.size}", "bookmarks")
            menuRow("History", "${storage.history.size}", "url:lynxion://history")
            menuRow("Downloads", "${storage.downloads.size}", "downloads")
            menuRow("Settings", null, "settings")
        }
    }
}

@Composable
private fun CommandPaletteContent(
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    tabs: List<TabRecord>,
    storage: LynxionStorage,
    onDismiss: () -> Unit,
    onSelectTab: (Long) -> Unit,
    onNavigate: (String) -> Unit,
    onCommand: (String) -> Unit
) {
    var query by remember { mutableStateOf("") }
    data class CmdEntry(val title: String, val sub: String, val badge: String, val run: () -> Unit)

    val entries = remember(tabs.size, storage.bookmarks.size, storage.history.size) {
        buildList {
            tabs.forEach { t -> add(CmdEntry("Switch Tab: ${t.title}", t.url, if (t.isPrivate) "Private" else "Tab") { onSelectTab(t.id) }) }
            add(CmdEntry("Action: New Tab", "Open lynxion://newtab", "Action") { onCommand("newTab") })
            add(CmdEntry("Action: New Private Tab", "Open incognito session", "Action") { onCommand("newPrivateTab") })
            add(CmdEntry("Action: Toggle Desktop Site", "Switch desktop/mobile layout", "Action") { onCommand("toggleDesktop") })
            add(CmdEntry("Action: Reader View", "Clean article overlay", "Action") { onCommand("readerView") })
            add(CmdEntry("Action: Media Player", "Control audio/video or stream", "Action") { onCommand("mediaPlayer") })
            add(CmdEntry("Settings", "Open native Settings", "App") { onCommand("settings") })
            add(CmdEntry("Bookmarks", "Open native Bookmarks UI", "${storage.bookmarks.size}") { onCommand("bookmarks") })
            add(CmdEntry("Downloads", "Open native Downloads UI", "${storage.downloads.size}") { onCommand("downloads") })
            add(CmdEntry("Shields & Adblock", "lynxion://shields", "Internal") { onNavigate("lynxion://shields") })
            add(CmdEntry("History", "lynxion://history", "Internal") { onNavigate("lynxion://history") })
            storage.bookmarks.take(15).forEach { b -> add(CmdEntry("★ ${b.title}", b.url, "Bookmark") { onNavigate(b.url) }) }
            storage.history.take(15).forEach { h -> add(CmdEntry(h.title, h.url, "History") { onNavigate(h.url) }) }
        }
    }
    val ql = query.trim().lowercase()
    val filtered = entries.filter { ql.isEmpty() || it.title.lowercase().contains(ql) || it.sub.lowercase().contains(ql) }.take(24)

    Column(
        modifier = Modifier
            .widthIn(max = 540.dp)
            .fillMaxWidth()
            .lynxionGlassSurface(backdrop, liquidGlass, palette, cornerRadius = 24.dp, elevated = true)
            .clickable(enabled = false) {}
            .padding(16.dp)
    ) {
        LynxionSearchField(
            query = query,
            onQueryChange = { query = it },
            hint = "Command Palette: tabs, commands, URL...",
            backdrop = backdrop,
            liquidGlass = liquidGlass,
            palette = palette
        )
        Spacer(Modifier.height(10.dp))
        LazyColumn(modifier = Modifier.heightIn(max = 310.dp)) {
            if (filtered.isEmpty() && ql.isNotEmpty()) {
                item {
                    Text(
                        text = "Go / Search \"$query\"",
                        color = Color(palette.accentColor),
                        fontFamily = LynxionFont,
                        fontSize = 14.5.sp,
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { onDismiss(); onNavigate(storage.resolveOmniboxInput(query)) }
                            .padding(12.dp)
                    )
                }
            } else {
                items(filtered) { item ->
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(12.dp))
                            .clickable { onDismiss(); item.run() }
                            .padding(horizontal = 10.dp, vertical = 9.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(item.title, color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 14.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(item.sub, color = Color(palette.textMuted), fontFamily = LynxionFont, fontSize = 11.5.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                        Spacer(Modifier.width(8.dp))
                        Text(item.badge, color = Color(palette.accentColor), fontFamily = LynxionFont, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
                    }
                }
            }
        }
    }
}

@Composable
private fun MediaPlayerSheetContent(
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    pageTitle: String,
    activeMedia: ActiveMediaInfo,
    onMediaAction: (String) -> Unit
) {
    val ctx = LocalContext.current
    var streamUrl by remember { mutableStateOf("") }
    var customTitle by remember { mutableStateOf("") }
    var customSub by remember { mutableStateOf("") }
    var player by remember { mutableStateOf<MediaPlayer?>(null) }

    val resolvedTitle = customTitle.ifBlank {
        activeMedia.title.ifBlank { pageTitle.ifBlank { "Lynxion Media Player" } }
    }
    val resolvedSub = customSub.ifBlank {
        if (activeMedia.hasMedia) {
            val status = if (activeMedia.playing) "Playing in tab" else "Paused in tab"
            val fmt = { sec: Double ->
                val s = sec.toInt().coerceAtLeast(0)
                "${s / 60}:${String.format("%02d", s % 60)}"
            }
            if (activeMedia.duration > 0.5) "$status · ${fmt(activeMedia.currentTime)} / ${fmt(activeMedia.duration)}"
            else "$status · ${activeMedia.sourceUrl.ifBlank { "Web Media" }}"
        } else {
            "Play video/audio in any tab or enter a stream URL below"
        }
    }

    DisposableEffect(Unit) {
        onDispose {
            try { player?.release() } catch (_: Exception) {}
        }
    }

    Column(
        modifier = Modifier
            .widthIn(max = 440.dp)
            .fillMaxWidth()
            .lynxionGlassSurface(backdrop, liquidGlass, palette, cornerRadius = 24.dp, elevated = true)
            .clickable(enabled = false) {}
            .padding(18.dp)
    ) {
        Text(resolvedTitle, color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 16.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text(resolvedSub, color = Color(palette.textMuted), fontFamily = LynxionFont, fontSize = 12.sp, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 4.dp, bottom = 10.dp))
        if (activeMedia.hasMedia && activeMedia.duration > 0.5) {
            LinearProgressIndicator(
                progress = { (activeMedia.currentTime / activeMedia.duration).toFloat().coerceIn(0f, 1f) },
                color = Color(palette.accentColor),
                trackColor = Color(palette.border),
                modifier = Modifier.fillMaxWidth().height(3.dp).clip(CircleShape)
            )
            Spacer(Modifier.height(10.dp))
        }

        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally)) {
            LynxionLiquidPillButton({ onMediaAction("seekBack") }, backdrop, liquidGlass, palette) {
                Text("-10s", color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp)
            }
            LynxionLiquidPillButton({
                val sp = player
                if (sp != null) { if (sp.isPlaying) sp.pause() else sp.start() } else onMediaAction("toggle")
            }, backdrop, liquidGlass, palette, accentFilled = true) {
                val lbl = if (player?.isPlaying == true || (player == null && activeMedia.playing)) "Pause" else "Play"
                Text(lbl, color = Color.White, fontFamily = LynxionFont, fontSize = 13.5.sp, fontWeight = FontWeight.Bold)
            }
            LynxionLiquidPillButton({ onMediaAction("seekFwd") }, backdrop, liquidGlass, palette) {
                Text("+10s", color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp)
            }
            LynxionLiquidPillButton({ onMediaAction("mute") }, backdrop, liquidGlass, palette) {
                Text(if (activeMedia.muted) "Unmute" else "Mute", color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp)
            }
        }

        Spacer(Modifier.height(14.dp))
        LynxionSearchField(streamUrl, { streamUrl = it }, "Optional stream URL (https://.../audio.mp3)", backdrop, liquidGlass, palette)
        Spacer(Modifier.height(10.dp))
        LynxionLiquidPillButton(
            onClick = {
                val u = streamUrl.trim()
                if (u.isEmpty()) return@LynxionLiquidPillButton
                try {
                    player?.release()
                    player = MediaPlayer().apply {
                        setDataSource(u)
                        setOnPreparedListener { start() }
                        prepareAsync()
                    }
                    customTitle = u.substringAfterLast('/').ifBlank { "Live Stream" }
                    customSub = u
                } catch (_: Exception) {
                    Toast.makeText(ctx, "Unable to play stream URL", Toast.LENGTH_SHORT).show()
                }
            },
            backdrop = backdrop,
            liquidGlass = liquidGlass,
            palette = palette,
            accentFilled = true,
            modifier = Modifier.fillMaxWidth()
        ) {
            Text("Play Stream URL", color = Color.White, fontFamily = LynxionFont, fontSize = 13.5.sp, fontWeight = FontWeight.Bold)
        }
    }
}

@Composable
private fun MediaDownloaderSheetContent(
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    currentPageUrl: String,
    detectedOptions: List<MediaStreamOption>,
    onDismiss: () -> Unit,
    onDownloadUrl: (String) -> Unit
) {
    val ctx = LocalContext.current
    var urlInput by remember(currentPageUrl, detectedOptions) {
        val firstDetected = detectedOptions.firstOrNull()?.url ?: ""
        mutableStateOf(firstDetected.ifBlank { if (currentPageUrl.startsWith("http")) currentPageUrl else "" })
    }

    Column(
        modifier = Modifier
            .widthIn(max = 460.dp)
            .fillMaxWidth()
            .lynxionGlassSurface(backdrop, liquidGlass, palette, cornerRadius = 24.dp, elevated = true)
            .clickable(enabled = false) {}
            .padding(18.dp)
    ) {
        Text("Lynxion Media Downloader", color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 16.sp, fontWeight = FontWeight.Bold)
        Text(
            if (detectedOptions.isNotEmpty()) "${detectedOptions.size} playable media stream(s) detected on tab — pick an option below:"
            else "No direct video/audio streams detected yet; paste a direct URL below",
            color = Color(palette.textMuted),
            fontFamily = LynxionFont,
            fontSize = 12.sp,
            modifier = Modifier.padding(top = 4.dp, bottom = 10.dp)
        )

        if (detectedOptions.isNotEmpty()) {
            LazyColumn(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(max = 180.dp)
                    .padding(bottom = 10.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                items(detectedOptions) { opt ->
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(12.dp))
                            .background(Color(palette.surfaceElevated).copy(alpha = 0.72f))
                            .border(0.7.dp, Color(palette.border), RoundedCornerShape(12.dp))
                            .clickable {
                                onDismiss()
                                onDownloadUrl(opt.url)
                            }
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(opt.label, color = Color(palette.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(opt.url, color = Color(palette.textMuted), fontFamily = LynxionFont, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                        Spacer(Modifier.width(8.dp))
                        Text(opt.quality, color = Color(palette.accentColor), fontFamily = LynxionFont, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                    }
                }
            }
        }

        LynxionSearchField(urlInput, { urlInput = it }, "https://...", backdrop, liquidGlass, palette)
        Spacer(Modifier.height(10.dp))
        LynxionLiquidPillButton(
            onClick = {
                val u = urlInput.trim()
                if (u.startsWith("http")) {
                    onDismiss()
                    onDownloadUrl(u)
                } else {
                    Toast.makeText(ctx, "Enter an http/https media URL", Toast.LENGTH_SHORT).show()
                }
            },
            backdrop = backdrop,
            liquidGlass = liquidGlass,
            palette = palette,
            accentFilled = true,
            modifier = Modifier.fillMaxWidth()
        ) {
            Text("Download Media", color = Color.White, fontFamily = LynxionFont, fontSize = 14.sp, fontWeight = FontWeight.Bold)
        }
    }
}
