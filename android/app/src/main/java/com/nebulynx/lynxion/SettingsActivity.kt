package com.nebulynx.lynxion

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.spring
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.app.ActivityOptionsCompat
import androidx.core.view.WindowCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.window.layout.WindowInfoTracker
import androidx.window.layout.WindowLayoutInfo
import com.kyant.backdrop.Backdrop
import com.kyant.backdrop.backdrops.rememberLayerBackdrop
import com.nebulynx.lynxion.model.LynxionTheme
import com.nebulynx.lynxion.model.ThemePalette
import com.nebulynx.lynxion.storage.LynxionStorage
import com.nebulynx.lynxion.ui.*
import com.nebulynx.lynxion.updater.AppUpdater
import com.nebulynx.lynxion.updater.ReleaseUpdateInfo
import java.io.File
import kotlinx.coroutines.launch
import org.json.JSONObject
import org.mozilla.geckoview.StorageController
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors

class SettingsActivity : AppCompatActivity() {

    companion object {
        const val EXTRA_ROUTE = "route"
    }

    private lateinit var storage: LynxionStorage
    private val ioExecutor = Executors.newSingleThreadExecutor()
    private var layoutInfoState by mutableStateOf<WindowLayoutInfo?>(null)

    private data class SettingsSearchEntry(
        val title: String,
        val subtitle: String,
        val route: String,
        val iconRes: Int,
        val badge: String = ""
    )

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            overrideActivityTransition(
                OVERRIDE_TRANSITION_CLOSE,
                R.anim.page_bg_resume,
                R.anim.page_exit_down
            )
        }
        storage = LynxionStorage(applicationContext)

        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                WindowInfoTracker.getOrCreate(this@SettingsActivity)
                    .windowLayoutInfo(this@SettingsActivity)
                    .collect { info ->
                        layoutInfoState = info
                    }
            }
        }

        val initialRoute = intent.getStringExtra(EXTRA_ROUTE)?.lowercase()?.ifBlank { "root" } ?: "root"

        setContent {
            SettingsApp(initialRoute)
        }
    }

    override fun finish() {
        super.finish()
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            @Suppress("DEPRECATION")
            overridePendingTransition(R.anim.page_bg_resume, R.anim.page_exit_down)
        }
    }

    private fun isLightTheme(): Boolean = when (storage.settings.themeMode.lowercase()) {
        "light" -> true
        "dark" -> false
        else -> (resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK) != Configuration.UI_MODE_NIGHT_YES
    }

    private fun openUrlInBrowser(url: String) {
        val i = Intent(this, MainActivity::class.java).apply {
            action = Intent.ACTION_VIEW
            data = Uri.parse(url)
        }
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, R.anim.page_bg_resume, R.anim.page_exit_down)
        startActivity(i, opts.toBundle())
        finish()
    }

    private fun openLibraryActivity(cls: Class<*>) {
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, R.anim.page_enter_up, R.anim.page_bg_pause)
        startActivity(Intent(this, cls), opts.toBundle())
    }

    private fun routeTitle(r: String): String = when (r) {
        "appearance" -> "Appearance & Behavior"
        "search" -> "Search Engine"
        "performance" -> "Performance"
        "startup" -> "On Startup"
        "privacy" -> "Privacy & Security"
        "shields" -> "Shields & Adblock"
        "profiles" -> "Profiles"
        "passwords" -> "Passwords"
        "addresses" -> "Addresses"
        "history" -> "History"
        "languages" -> "Languages"
        "accessibility" -> "Accessibility"
        "extensions" -> "Firefox Add-ons (WIP)"
        "experiments" -> "Experiments"
        "system" -> "System"
        "reset" -> "Reset Settings"
        "updating" -> "App Update"
        "about" -> "About Lynxion"
        else -> "Settings"
    }

    private fun themeLabel(m: String): String = when (m.lowercase()) {
        "dark" -> "Dark"
        "light" -> "Light"
        else -> "System"
    }

    @Composable
    private fun SettingsApp(initialRoute: String) {
        var rev by remember { mutableIntStateOf(0) }
        var currentRoute by remember { mutableStateOf(initialRoute) }
        var detailRoute by remember { mutableStateOf(if (initialRoute != "root") initialRoute else "appearance") }
        var navDir by remember { mutableIntStateOf(1) }
        val routeStack = remember { mutableStateListOf<String>().apply { if (initialRoute != "root") add("root") } }
        var searchQuery by remember { mutableStateOf("") }
        var updateStatusText by remember { mutableStateOf("Check") }

        val config = LocalConfiguration.current
        val dev = remember(config, layoutInfoState) { DeviceLayout.measure(this, layoutInfoState) }

        val triggerTick = rev
        val pal = LynxionTheme.palette(isLightTheme(), storage.settings, this)
        val glass = storage.settings.liquidGlass
        val accent = Color(pal.accentColor)
        val textPrimary = Color(pal.textPrimary)
        val backdrop = rememberLayerBackdrop()

        LaunchedEffect(pal.light, triggerTick) {
            WindowCompat.getInsetsController(window, window.decorView).apply {
                isAppearanceLightStatusBars = pal.light
                isAppearanceLightNavigationBars = pal.light
            }
        }

        fun navigateTo(route: String) {
            if (route == "bookmarks") {
                openLibraryActivity(BookmarksActivity::class.java)
                return
            }
            if (route == "downloads") {
                openLibraryActivity(DownloadsActivity::class.java)
                return
            }
            if (dev.isExpandedSplit) {
                navDir = 1
                detailRoute = route
            } else {
                routeStack.add(currentRoute)
                navDir = 1
                currentRoute = route
                detailRoute = route
                searchQuery = ""
            }
        }

        fun navigateBack() {
            if (!dev.isExpandedSplit && routeStack.isNotEmpty()) {
                navDir = -1
                currentRoute = routeStack.removeAt(routeStack.lastIndex)
            } else {
                finish()
            }
        }

        BackHandler { navigateBack() }

        LynxionAmbientBackdropCanvas(
            backdrop = backdrop,
            palette = pal,
            liquidGlass = glass,
            accentTint = storage.settings.accentTint
        ) {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .statusBarsPadding()
                    .displayCutoutPadding()
                    .navigationBarsPadding()
                    .imePadding()
            ) {
                // Top Bar strictly below Status Bar
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    if (!dev.isExpandedSplit && currentRoute != "root") {
                        LynxionLiquidPillButton(
                            onClick = { navigateBack() },
                            backdrop = backdrop,
                            liquidGlass = glass,
                            palette = pal
                        ) {
                            Text("‹ Settings", color = accent, fontFamily = LynxionFont, fontSize = 15.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                    Text(
                        text = if (dev.isExpandedSplit) "Settings · ${routeTitle(detailRoute)}"
                        else if (currentRoute == "root") ""
                        else routeTitle(currentRoute),
                        color = textPrimary,
                        fontFamily = LynxionFont,
                        fontSize = 17.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier
                            .weight(1f)
                            .padding(horizontal = 10.dp)
                    )
                    LynxionLiquidPillButton(
                        onClick = { finish() },
                        backdrop = backdrop,
                        liquidGlass = glass,
                        palette = pal
                    ) {
                        Text("Done", color = accent, fontFamily = LynxionFont, fontSize = 15.sp, fontWeight = FontWeight.Bold)
                    }
                }

                if (dev.isExpandedSplit) {
                    // Foldable Unfolded / Tablet / Android Laptop Two-Pane Master-Detail Split View
                    val hingeWidthDp = dev.hingeVerticalSplitPx?.let { (it / resources.displayMetrics.density).dp }
                    val leftPaneWidth = hingeWidthDp?.coerceAtLeast(270.dp) ?: 316.dp

                    Row(
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxWidth()
                            .padding(horizontal = 16.dp)
                    ) {
                        Column(
                            modifier = Modifier
                                .width(leftPaneWidth)
                                .fillMaxHeight()
                                .verticalScroll(rememberScrollState())
                                .padding(bottom = 28.dp)
                        ) {
                            LynxionSearchField(
                                query = searchQuery,
                                onQueryChange = { searchQuery = it },
                                hint = "Search Settings",
                                backdrop = backdrop,
                                liquidGlass = glass,
                                palette = pal,
                                modifier = Modifier.padding(bottom = 10.dp)
                            )
                            val q = searchQuery.trim().lowercase()
                            if (q.isNotEmpty()) {
                                SearchResultsList(q, backdrop, glass, pal, detailRoute, onPick = { navigateTo(it) })
                            } else {
                                RootSidebarContent(
                                    backdrop = backdrop,
                                    liquidGlass = glass,
                                    pal = pal,
                                    selectedRoute = detailRoute,
                                    isSplit = true,
                                    onSelect = { navigateTo(it) },
                                    onMutate = { rev++ }
                                )
                            }
                        }

                        Spacer(Modifier.width(16.dp))

                        Box(
                            modifier = Modifier
                                .weight(1f)
                                .fillMaxHeight(),
                            contentAlignment = Alignment.TopCenter
                        ) {
                            AnimatedContent(
                                targetState = detailRoute,
                                transitionSpec = {
                                    (fadeIn(LynxionSprings.Fluid) + slideInHorizontally { it / 14 } + scaleIn(initialScale = 0.96f)) togetherWith
                                        (fadeOut(LynxionSprings.Snappy) + slideOutHorizontally { -it / 22 } + scaleOut(targetScale = 0.98f))
                                },
                                label = "splitDetail"
                            ) { r ->
                                Column(
                                    modifier = Modifier
                                        .widthIn(max = 680.dp)
                                        .fillMaxWidth()
                                        .verticalScroll(rememberScrollState())
                                        .padding(bottom = 32.dp)
                                ) {
                                    DetailRouteContent(r, backdrop, glass, pal, updateStatusText, onUpdateStatus = { updateStatusText = it }, onNavigate = { navigateTo(it) }, onMutate = { rev++ })
                                }
                            }
                        }
                    }
                } else {
                    // Phone Single-Column Drill-Down with iOS 27 Fluid Spring Depth Transitions
                    AnimatedContent(
                        targetState = currentRoute,
                        transitionSpec = {
                            if (navDir >= 0) {
                                (slideInHorizontally(spring(dampingRatio = 0.80f, stiffness = 360f)) { it / 3 } + fadeIn(LynxionSprings.Fluid) + scaleIn(initialScale = 0.96f)) togetherWith
                                    (slideOutHorizontally(spring(dampingRatio = 0.85f, stiffness = 420f)) { -it / 5 } + fadeOut(LynxionSprings.Snappy) + scaleOut(targetScale = 0.97f))
                            } else {
                                (slideInHorizontally(spring(dampingRatio = 0.80f, stiffness = 360f)) { -it / 3 } + fadeIn(LynxionSprings.Fluid) + scaleIn(initialScale = 0.97f)) togetherWith
                                    (slideOutHorizontally(spring(dampingRatio = 0.85f, stiffness = 420f)) { it / 3 } + fadeOut(LynxionSprings.Snappy) + scaleOut(targetScale = 0.96f))
                            }
                        },
                        modifier = Modifier.weight(1f).fillMaxWidth(),
                        label = "phoneSettingsNav"
                    ) { route ->
                        Box(
                            modifier = Modifier.fillMaxSize(),
                            contentAlignment = Alignment.TopCenter
                        ) {
                            Column(
                                modifier = Modifier
                                    .then(if (dev.isTabletOrUnfolded) Modifier.widthIn(max = 680.dp) else Modifier.fillMaxWidth())
                                    .verticalScroll(rememberScrollState())
                                    .padding(horizontal = 16.dp)
                                    .padding(bottom = 36.dp)
                            ) {
                                if (route == "root") {
                                    Text(
                                        text = "Settings",
                                        color = textPrimary,
                                        fontFamily = LynxionFont,
                                        fontSize = 32.sp,
                                        fontWeight = FontWeight.Bold,
                                        modifier = Modifier.padding(top = 2.dp, bottom = 12.dp)
                                    )
                                    LynxionSearchField(
                                        query = searchQuery,
                                        onQueryChange = { searchQuery = it },
                                        hint = "Search Settings",
                                        backdrop = backdrop,
                                        liquidGlass = glass,
                                        palette = pal,
                                        modifier = Modifier.padding(bottom = 8.dp)
                                    )
                                    val q = searchQuery.trim().lowercase()
                                    if (q.isNotEmpty()) {
                                        SearchResultsList(q, backdrop, glass, pal, null, onPick = { navigateTo(it) })
                                    } else {
                                        RootSidebarContent(
                                            backdrop = backdrop,
                                            liquidGlass = glass,
                                            pal = pal,
                                            selectedRoute = null,
                                            isSplit = false,
                                            onSelect = { navigateTo(it) },
                                            onMutate = { rev++ }
                                        )
                                    }
                                } else {
                                    DetailRouteContent(route, backdrop, glass, pal, updateStatusText, onUpdateStatus = { updateStatusText = it }, onNavigate = { navigateTo(it) }, onMutate = { rev++ })
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    @Composable
    private fun RootSidebarContent(
        backdrop: Backdrop,
        liquidGlass: Boolean,
        pal: ThemePalette,
        selectedRoute: String?,
        isSplit: Boolean,
        onSelect: (String) -> Unit,
        onMutate: () -> Unit
    ) {
        val prof = storage.activeProfile()
        val s = storage.settings
        val avatarColor = try { Color(android.graphics.Color.parseColor(prof.avatarColor)) } catch (_: Exception) { Color(pal.accentColor) }

        // Profile Hero Card
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = 6.dp)
                .lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)
                .clickable { onSelect("profiles") }
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(48.dp)
                    .clip(CircleShape)
                    .background(avatarColor),
                contentAlignment = Alignment.Center
            ) {
                Text(prof.avatarInitial, color = Color.White, fontFamily = LynxionFont, fontSize = 20.sp, fontWeight = FontWeight.Bold)
            }
            Spacer(Modifier.width(14.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(prof.name, color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 18.sp, fontWeight = FontWeight.Bold)
                Text("Lynxion v${LynxionTheme.VERSION} · ${LynxionTheme.STAGE_LABEL}", color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 12.5.sp)
            }
            Text("›", color = Color(pal.textMuted), fontSize = 20.sp)
        }

        LynxionSectionLabel("APPEARANCE & BEHAVIOR", pal)
        Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
            LynxionSettingsNavRow("Appearance & Behavior", null, themeLabel(s.themeMode), R.drawable.ic_set_appearance, pal, isSplit && selectedRoute == "appearance", true, { onSelect("appearance") })
            LynxionSettingsNavRow("Search Engine", null, s.searchEngine, R.drawable.ic_set_search, pal, isSplit && selectedRoute == "search", true, { onSelect("search") })
            LynxionSettingsNavRow("Performance", null, if (s.liquidGlass) "Liquid Glass" else "Balanced", R.drawable.ic_set_performance, pal, isSplit && selectedRoute == "performance", true, { onSelect("performance") })
            LynxionSettingsNavRow("On Startup", null, if (s.restoreSessionOnStartup) "Restore Tabs" else "New Tab", R.drawable.ic_set_startup, pal, isSplit && selectedRoute == "startup", true, { onSelect("startup") })
            LynxionSettingsToggleRow("Auto-Minimize Bottom Bar", "Collapse to sleek URL bar while scrolling", s.compactDockOnScroll, {
                storage.settings.compactDockOnScroll = it
                storage.saveSettings()
                onMutate()
            }, backdrop, liquidGlass, pal, showDivider = false)
        }

        LynxionSectionLabel("PRIVACY & VAULTS", pal)
        Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
            LynxionSettingsNavRow("Privacy & Security", null, if (s.saveCookiesAndData) "Balanced" else "Strict", R.drawable.ic_set_privacy, pal, isSplit && selectedRoute == "privacy", true, { onSelect("privacy") })
            LynxionSettingsNavRow("Shields & Adblock", null, if (s.adblockEnabled) "${storage.blockedAdsTotal} Blocked" else "Paused", R.drawable.ic_set_shields, pal, isSplit && selectedRoute == "shields", true, { onSelect("shields") })
            LynxionSettingsNavRow("Passwords", null, "${storage.passwords.size}", R.drawable.ic_set_passwords, pal, isSplit && selectedRoute == "passwords", true, { onSelect("passwords") })
            LynxionSettingsNavRow("Addresses", null, "${storage.addresses.size}", R.drawable.ic_set_addresses, pal, isSplit && selectedRoute == "addresses", false, { onSelect("addresses") })
        }

        LynxionSectionLabel("CONTENT & DATA", pal)
        Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
            LynxionSettingsNavRow("Bookmarks", null, "${storage.bookmarks.size}", R.drawable.ic_set_bookmarks, pal, false, true, { onSelect("bookmarks") })
            LynxionSettingsNavRow("History", null, "${storage.history.size}", R.drawable.ic_set_history, pal, isSplit && selectedRoute == "history", true, { onSelect("history") })
            LynxionSettingsNavRow("Downloads", null, "${storage.downloads.size}", R.drawable.ic_set_downloads, pal, false, true, { onSelect("downloads") })
            LynxionSettingsNavRow("Languages", null, s.preferredLanguage, R.drawable.ic_set_languages, pal, isSplit && selectedRoute == "languages", true, { onSelect("languages") })
            LynxionSettingsNavRow("Accessibility", null, "${(s.defaultPageZoom * 100).toInt()}%", R.drawable.ic_set_accessibility, pal, isSplit && selectedRoute == "accessibility", true, { onSelect("accessibility") })
            LynxionSettingsNavRow("Extensions & Add-ons", null, "WIP", R.drawable.ic_set_extensions, pal, isSplit && selectedRoute == "extensions", false, { onSelect("extensions") })
        }

        LynxionSectionLabel("SYSTEM", pal)
        Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
            LynxionSettingsNavRow("Experiments", null, "${s.tabGridColumns}-Col Grid", R.drawable.ic_set_experiments, pal, isSplit && selectedRoute == "experiments", true, { onSelect("experiments") })
            LynxionSettingsNavRow("System", null, "Gecko", R.drawable.ic_set_system, pal, isSplit && selectedRoute == "system", true, { onSelect("system") })
            LynxionSettingsNavRow("Reset Settings", null, "", R.drawable.ic_set_reset, pal, isSplit && selectedRoute == "reset", true, { onSelect("reset") })
            LynxionSettingsNavRow("About Nebulynx Lynxion", null, "v${LynxionTheme.VERSION}", R.drawable.ic_set_about, pal, isSplit && selectedRoute == "about", false, { onSelect("about") })
        }
    }

    @Composable
    private fun SearchResultsList(
        query: String,
        backdrop: Backdrop,
        liquidGlass: Boolean,
        pal: ThemePalette,
        selectedRoute: String?,
        onPick: (String) -> Unit
    ) {
        val all = mutableListOf(
            SettingsSearchEntry("Appearance & Behavior", "Theme, Accent Color, Home Button, Zoom", "appearance", R.drawable.ic_set_appearance),
            SettingsSearchEntry("Search Engine", storage.settings.searchEngine, "search", R.drawable.ic_set_search),
            SettingsSearchEntry("Performance", "Liquid Glass UI, Background Tabs, DNS Prefetch", "performance", R.drawable.ic_set_performance),
            SettingsSearchEntry("On Startup", "Restore previous session tabs or New Tab", "startup", R.drawable.ic_set_startup),
            SettingsSearchEntry("Privacy & Security", "Cookies, HTTPS-Only, WebRTC, Fingerprinting, Clear Data", "privacy", R.drawable.ic_set_privacy),
            SettingsSearchEntry("Shields & Adblock", "uBlock / Brave / Opera Blocker, Filters, Paused Sites", "shields", R.drawable.ic_set_shields),
            SettingsSearchEntry("Profiles", storage.activeProfile().name, "profiles", R.drawable.ic_set_profiles),
            SettingsSearchEntry("Passwords", "${storage.passwords.size} stored (Keystore AES-GCM)", "passwords", R.drawable.ic_set_passwords),
            SettingsSearchEntry("Addresses", "${storage.addresses.size} stored (Keystore AES-GCM)", "addresses", R.drawable.ic_set_addresses),
            SettingsSearchEntry("Bookmarks", "${storage.bookmarks.size} saved sites", "bookmarks", R.drawable.ic_set_bookmarks),
            SettingsSearchEntry("History", "${storage.history.size} visited pages", "history", R.drawable.ic_set_history),
            SettingsSearchEntry("Downloads", "${storage.downloads.size} downloads", "downloads", R.drawable.ic_set_downloads),
            SettingsSearchEntry("Languages", storage.settings.preferredLanguage, "languages", R.drawable.ic_set_languages),
            SettingsSearchEntry("Accessibility", "Reduce Motion, High Contrast, Font Size, Page Zoom", "accessibility", R.drawable.ic_set_accessibility),
            SettingsSearchEntry("Experiments", "Tab Grid, Command Palette, Reader View, Media, DRM", "experiments", R.drawable.ic_set_experiments),
            SettingsSearchEntry("System", "Remote Debugging, Feature Shortcuts", "system", R.drawable.ic_set_system),
            SettingsSearchEntry("Reset Settings", "Restore all preferences to defaults", "reset", R.drawable.ic_set_reset),
            SettingsSearchEntry("About Nebulynx Lynxion", "Version ${LynxionTheme.VERSION} · ${LynxionTheme.STAGE_LABEL}", "about", R.drawable.ic_set_about)
        )
        all.add(SettingsSearchEntry("Extensions & Firefox Add-ons", "Work in Progress support for Firefox Add-ons", "extensions", R.drawable.ic_set_extensions))
        val filtered = all.filter { it.title.lowercase().contains(query) || it.subtitle.lowercase().contains(query) }

        LynxionSectionLabel("RESULTS", pal)
        Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
            if (filtered.isEmpty()) {
                Text("No matching settings", color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 14.5.sp, modifier = Modifier.padding(16.dp))
            } else {
                filtered.forEachIndexed { idx, e ->
                    LynxionSettingsNavRow(
                        title = e.title,
                        subtitle = e.subtitle,
                        valueLabel = e.badge,
                        iconRes = e.iconRes,
                        palette = pal,
                        isSelectedSplit = selectedRoute == e.route,
                        showDivider = idx != filtered.lastIndex,
                        onClick = { onPick(e.route) }
                    )
                }
            }
        }
    }

    @Composable
    private fun DetailRouteContent(
        route: String,
        backdrop: Backdrop,
        liquidGlass: Boolean,
        pal: ThemePalette,
        updateStatusText: String,
        onUpdateStatus: (String) -> Unit,
        onNavigate: (String) -> Unit,
        onMutate: () -> Unit
    ) {
        val s = storage.settings
        fun saveToggle(block: () -> Unit) {
            block()
            storage.saveSettings()
            onMutate()
        }

        when (route) {
            "appearance" -> {
                LynxionSectionLabel("THEME", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    listOf("system" to "System", "dark" to "Dark", "light" to "Light").forEachIndexed { i, (k, lbl) ->
                        LynxionSettingsChoiceRow(lbl, s.themeMode == k, pal, showDivider = i < 2) { saveToggle { s.themeMode = k } }
                    }
                }
                LynxionSectionLabel("ACCENT COLOR", pal)
                val accents = listOf("blue" to "Blue", "purple" to "Purple", "pink" to "Pink", "red" to "Red", "orange" to "Orange", "yellow" to "Yellow", "green" to "Green", "graphite" to "Graphite")
                val curAcc = when (s.accentColor.lowercase()) {
                    "violet" -> "purple"; "emerald" -> "green"; "amber" -> "orange"; "rose" -> "pink"
                    else -> s.accentColor.lowercase()
                }
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    accents.forEachIndexed { i, (k, lbl) ->
                        val (dot, _) = LynxionTheme.resolveAccent(k)
                        LynxionSettingsChoiceRow(lbl, curAcc == k, pal, Color(dot), showDivider = i != accents.lastIndex) {
                            saveToggle { s.accentColor = k }
                        }
                    }
                }
                LynxionSectionLabel("TOOLBAR & TABS", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Accent Tint Chrome", "Tint browser & settings backdrop with accent color", s.accentTint, { saveToggle { s.accentTint = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Show Home Button in Bottom Bar", "Display a Home icon inside the bottom URL pill", s.showHomeButton, { saveToggle { s.showHomeButton = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Auto-Minimize Bottom Dock", "Collapse URL bar smoothly when scrolling pages", s.compactDockOnScroll, { saveToggle { s.compactDockOnScroll = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Show New Tab Shortcuts", "Display quick shortcut tiles on lynxion://newtab", s.showNtpShortcuts, { saveToggle { s.showNtpShortcuts = it } }, backdrop, liquidGlass, pal, false)
                }
                LynxionSectionLabel("PAGE RENDERING & ZOOM", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Load Images Automatically", "Load photos and media on web pages", s.loadsImages, { saveToggle { s.loadsImages = it } }, backdrop, liquidGlass, pal, true)
                    val zooms = listOf(0.9 to "90%", 1.0 to "100% (Default)", 1.1 to "110%", 1.25 to "125%", 1.5 to "150%")
                    zooms.forEachIndexed { i, (z, lbl) ->
                        LynxionSettingsChoiceRow("Page Zoom: $lbl", kotlin.math.abs(s.defaultPageZoom - z) < 0.04, pal, showDivider = i != zooms.lastIndex) {
                            saveToggle { s.defaultPageZoom = z }
                        }
                    }
                }
            }

            "search" -> {
                LynxionSectionLabel("DEFAULT SEARCH ENGINE", pal)
                val engines = listOf("DuckDuckGo", "Brave", "Startpage", "Google", "Bing", "Kagi")
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    engines.forEachIndexed { i, e ->
                        LynxionSettingsChoiceRow(e, s.searchEngine == e, pal, showDivider = i != engines.lastIndex) { saveToggle { s.searchEngine = e } }
                    }
                }
                LynxionSectionLabel("OMNIBOX SUGGESTIONS", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Live Search Suggestions", "Fetch search autocomplete suggestions as you type in the Omnibox", s.searchSuggestionsEnabled, { saveToggle { s.searchSuggestionsEnabled = it } }, backdrop, liquidGlass, pal, false)
                }
            }

            "performance" -> {
                LynxionSectionLabel("VISUAL EFFECTS (KYANT0 ANDROIDLIQUIDGLASS)", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow(
                        "Liquid Glass UI",
                        "Hardware-accelerated Kyant0 refractive blur, chromatic lens & Liquid toggles across the whole UI",
                        s.liquidGlass,
                        { saveToggle { s.liquidGlass = it } },
                        backdrop, liquidGlass, pal, showDivider = false
                    )
                }
                LynxionSectionLabel("MEMORY & SPEED", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Throttle Inactive Background Tabs", "Reduce background CPU/timer activity on non-visible tabs", s.backgroundTabThrottling, { saveToggle { s.backgroundTabThrottling = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Preload Pages & Speculative DNS", "Pre-resolve links in background (lower privacy)", s.dnsPrefetch, { saveToggle { s.dnsPrefetch = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Smooth Scrolling", "Enable smooth inertial scrolling in GeckoView", s.smoothScrolling, { saveToggle { s.smoothScrolling = it } }, backdrop, liquidGlass, pal, false)
                }
            }

            "startup" -> {
                LynxionSectionLabel("STARTUP BEHAVIOR", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsChoiceRow("Open the New Tab page", !s.restoreSessionOnStartup, pal, showDivider = true) { saveToggle { s.restoreSessionOnStartup = false } }
                    LynxionSettingsChoiceRow("Continue where you left off", s.restoreSessionOnStartup, pal, showDivider = false) { saveToggle { s.restoreSessionOnStartup = true } }
                }
            }

            "privacy" -> {
                LynxionSectionLabel("DATA & COOKIES", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Save Cookies & Site Data", "Keep sessions logged in by default", s.saveCookiesAndData, { saveToggle { s.saveCookiesAndData = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Clear History & Caches on Exit", "Scrub history & caches when closing Lynxion", s.clearOnExit, { saveToggle { s.clearOnExit = it } }, backdrop, liquidGlass, pal, false)
                }
                LynxionSectionLabel("COOKIE POLICY", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    val pols = listOf("block_third_party" to "Block Third-Party Cookies", "allow_all" to "Allow All Cookies", "block_all" to "Block All Cookies")
                    pols.forEachIndexed { i, (k, l) -> LynxionSettingsChoiceRow(l, s.cookiePolicy == k, pal, showDivider = i != pols.lastIndex) { saveToggle { s.cookiePolicy = k } } }
                }
                LynxionSectionLabel("NETWORK & TRACKING PROTECTION", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("HTTPS-Only Mode", "Upgrade HTTP requests to HTTPS automatically", s.httpsOnlyMode, { saveToggle { s.httpsOnlyMode = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Strip Tracking Parameters", "Remove fbclid, gclid, utm_* parameters", s.stripTrackingParams, { saveToggle { s.stripTrackingParams = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Strict Referrer Trimming", "Limit cross-origin Referer leakage", s.referrerTrimming, { saveToggle { s.referrerTrimming = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Block Ping & Beacons", "Drop navigator.sendBeacon & <a ping> telemetry", s.blockPingAndBeacon, { saveToggle { s.blockPingAndBeacon = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Send Global Privacy Control & DNT", "Advertise GPC = true and DNT = 1", s.doNotTrack, { saveToggle { s.doNotTrack = it } }, backdrop, liquidGlass, pal, false)
                }
                LynxionSectionLabel("FINGERPRINTING & VAULT", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Resist Fingerprinting", "Mask hardwareConcurrency, DNT & GPC", s.resistFingerprinting, { saveToggle { s.resistFingerprinting = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Prevent WebRTC IP Leaks", "Force relay-only ICE transport policy", s.blockWebRtcLeak, { saveToggle { s.blockWebRtcLeak = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Spoof Timezone to UTC", "Report UTC timezone & Intl timeZone = UTC", s.spoofTimezoneUtc, { saveToggle { s.spoofTimezoneUtc = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Block Battery & Motion Sensors", "Disable Battery & Gamepad APIs", s.blockBatteryAndSensors, { saveToggle { s.blockBatteryAndSensors = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Enable JavaScript", "Allow websites to run scripts", s.javascriptEnabled, { saveToggle { s.javascriptEnabled = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Save Passwords (Keystore AES-GCM)", "Encrypt logins locally", s.savePasswords, { saveToggle { s.savePasswords = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Save Addresses (Keystore AES-GCM)", "Encrypt contact addresses locally", s.saveAddresses, { saveToggle { s.saveAddresses = it } }, backdrop, liquidGlass, pal, false)
                }
                LynxionSectionLabel("CLEAR BROWSING DATA", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsNavRow("Clear Browsing History", null, "${storage.history.size}", R.drawable.ic_set_history, pal, false, true, {
                        storage.clearHistory(); onMutate(); Toast.makeText(this@SettingsActivity, "History cleared", Toast.LENGTH_SHORT).show()
                    })
                    LynxionSettingsNavRow("Clear Cookies & Site Logins", null, "Clear", R.drawable.ic_set_privacy, pal, false, true, {
                        storage.requestClearData(StorageController.ClearFlags.COOKIES or StorageController.ClearFlags.SITE_SETTINGS)
                        Toast.makeText(this@SettingsActivity, "Cookies queued for scrub", Toast.LENGTH_SHORT).show()
                    })
                    LynxionSettingsNavRow("Clear All Site Data & Caches", null, "Purge", R.drawable.ic_set_reset, pal, false, false, {
                        AlertDialog.Builder(this@SettingsActivity)
                            .setTitle("Clear All Site Data?")
                            .setMessage("Clears cookies, caches, site storage, and history for the active profile.")
                            .setPositiveButton("Clear All") { _, _ ->
                                storage.clearHistory()
                                storage.requestClearData(StorageController.ClearFlags.ALL)
                                onMutate()
                            }
                            .setNegativeButton("Cancel", null)
                            .show()
                    })
                }
            }

            "shields" -> {
                LynxionSectionLabel("ADBLOCKER", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Shields Enabled", "${storage.blockedAdsTotal} ads & trackers blocked", s.adblockEnabled, { saveToggle { s.adblockEnabled = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Cosmetic Element Hiding", "Collapse ad banners & placeholders", s.cosmeticFiltering, { saveToggle { s.cosmeticFiltering = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Anti-Adblock Bait Defusal", "Defuse adblock detector scripts", s.antiAdblockDefusal, { saveToggle { s.antiAdblockDefusal = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Tracker & CNAME Blocking", "Block analytics & telemetry endpoints", s.trackerAndCnameBlocking, { saveToggle { s.trackerAndCnameBlocking = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Block Ad Popups & Redirects", "Prevent unrequested popup tabs from ad domains", s.popupAndRedirectBlocking, { saveToggle { s.popupAndRedirectBlocking = it } }, backdrop, liquidGlass, pal, false)
                }
                LynxionSectionLabel("BLOCKING LEVEL", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsChoiceRow("Standard (Brave + EasyList)", s.adblockLevel == "standard", pal, showDivider = true) { saveToggle { s.adblockLevel = "standard" } }
                    LynxionSettingsChoiceRow("Aggressive (uBlock Strict)", s.adblockLevel == "aggressive", pal, showDivider = true) { saveToggle { s.adblockLevel = "aggressive" } }
                    LynxionSettingsChoiceRow("Disabled", s.adblockLevel == "off", pal, showDivider = false) { saveToggle { s.adblockLevel = "off" } }
                }
                LynxionSectionLabel("ALLOWLIST & CUSTOM FILTERS", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsNavRow("Paused Sites Allowlist", "Hostnames with Shields paused", "${s.shieldsPausedHosts.lines().count { it.isNotBlank() }}", R.drawable.ic_set_shields, pal, false, true, {
                        val et = EditText(this@SettingsActivity).apply { setText(s.shieldsPausedHosts); hint = "example.com"; minLines = 3 }
                        AlertDialog.Builder(this@SettingsActivity).setTitle("Paused Sites").setView(et)
                            .setPositiveButton("Save") { _, _ -> saveToggle { s.shieldsPausedHosts = et.text.toString() } }
                            .setNegativeButton("Cancel", null).show()
                    })
                    LynxionSettingsNavRow("Custom uBlock / ABP Filters", "Supports ||domain.com^, @@||allow^, ##.selector", "${s.customFilters.lines().count { it.isNotBlank() }}", R.drawable.ic_set_shields, pal, false, false, {
                        val et = EditText(this@SettingsActivity).apply { setText(s.customFilters); hint = "||ads.example.com^\n##.promo"; minLines = 5 }
                        AlertDialog.Builder(this@SettingsActivity).setTitle("Custom Filter Rules").setView(et)
                            .setPositiveButton("Apply") { _, _ -> saveToggle { s.customFilters = et.text.toString() } }
                            .setNegativeButton("Cancel", null).show()
                    })
                }
            }

            "profiles" -> {
                LynxionSectionLabel("PROFILES", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    storage.profiles.forEachIndexed { i, prof ->
                        val col = try { Color(android.graphics.Color.parseColor(prof.avatarColor)) } catch (_: Exception) { Color(pal.accentColor) }
                        LynxionSettingsChoiceRow(prof.name, prof.id == storage.activeProfileId, pal, col, showDivider = i != storage.profiles.lastIndex) {
                            storage.switchProfile(prof.id); onMutate()
                        }
                    }
                }
                LynxionSectionLabel("MANAGE PROFILES", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsNavRow("Create Profile", null, "+", R.drawable.ic_set_profiles, pal, false, storage.profiles.size > 1, {
                        val input = EditText(this@SettingsActivity).apply { hint = "Profile name (e.g. Work)" }
                        AlertDialog.Builder(this@SettingsActivity).setTitle("New Profile").setView(input)
                            .setPositiveButton("Create") { _, _ ->
                                val name = input.text.toString().trim()
                                if (name.isNotEmpty()) { storage.createProfile(name, "#8B5CF6"); onMutate() }
                            }.setNegativeButton("Cancel", null).show()
                    })
                    if (storage.profiles.size > 1) {
                        LynxionSettingsNavRow("Delete Inactive Profile", "Remove a secondary profile", "", R.drawable.ic_set_reset, pal, false, false, {
                            val others = storage.profiles.filter { it.id != storage.activeProfileId }
                            AlertDialog.Builder(this@SettingsActivity).setTitle("Delete Profile")
                                .setItems(others.map { it.name }.toTypedArray()) { _, w -> storage.deleteProfile(others[w].id); onMutate() }
                                .show()
                        })
                    }
                }
            }

            "passwords" -> {
                LynxionSectionLabel("SAVED LOGINS (KEYSTORE AES-GCM)", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    storage.passwords.forEach { p ->
                        LynxionSettingsNavRow(p.origin, p.username, "View", R.drawable.ic_set_passwords, pal, false, true, {
                            AlertDialog.Builder(this@SettingsActivity).setTitle(p.origin)
                                .setMessage("Username: ${p.username}\nPassword: ${p.password}")
                                .setPositiveButton("Copy Password") { _, _ ->
                                    (getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("Password", p.password))
                                    Toast.makeText(this@SettingsActivity, "Copied", Toast.LENGTH_SHORT).show()
                                }
                                .setNegativeButton("Delete") { _, _ -> storage.deletePassword(p.id); onMutate() }
                                .setNeutralButton("Close", null).show()
                        })
                    }
                    LynxionSettingsNavRow("Add Password Manually", if (storage.passwords.isEmpty()) "No saved logins yet" else null, "+", R.drawable.ic_set_passwords, pal, false, false, {
                        val box = LinearLayout(this@SettingsActivity).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 8) }
                        val orig = EditText(this@SettingsActivity).apply { hint = "Site (e.g. github.com)" }
                        val user = EditText(this@SettingsActivity).apply { hint = "Username" }
                        val pass = EditText(this@SettingsActivity).apply { hint = "Password" }
                        box.addView(orig); box.addView(user); box.addView(pass)
                        AlertDialog.Builder(this@SettingsActivity).setTitle("New Encrypted Password").setView(box)
                            .setPositiveButton("Save") { _, _ -> storage.savePassword(orig.text.toString().trim(), user.text.toString().trim(), pass.text.toString()); onMutate() }
                            .setNegativeButton("Cancel", null).show()
                    })
                }
            }

            "addresses" -> {
                LynxionSectionLabel("SAVED ADDRESSES (KEYSTORE AES-GCM)", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    storage.addresses.forEach { a ->
                        LynxionSettingsNavRow(a.fullName, "${a.street}, ${a.cityStateZip}", "Delete", R.drawable.ic_set_addresses, pal, false, true, {
                            storage.deleteAddress(a.id); onMutate()
                        })
                    }
                    LynxionSettingsNavRow("Add Address", if (storage.addresses.isEmpty()) "No saved addresses yet" else null, "+", R.drawable.ic_set_addresses, pal, false, false, {
                        val box = LinearLayout(this@SettingsActivity).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 8) }
                        val n = EditText(this@SettingsActivity).apply { hint = "Full Name" }
                        val st = EditText(this@SettingsActivity).apply { hint = "Street Address" }
                        val csz = EditText(this@SettingsActivity).apply { hint = "City, State ZIP" }
                        val em = EditText(this@SettingsActivity).apply { hint = "Email / Phone" }
                        box.addView(n); box.addView(st); box.addView(csz); box.addView(em)
                        AlertDialog.Builder(this@SettingsActivity).setTitle("New Encrypted Address").setView(box)
                            .setPositiveButton("Save") { _, _ -> storage.saveAddress(n.text.toString(), st.text.toString(), csz.text.toString(), "", em.text.toString()); onMutate() }
                            .setNegativeButton("Cancel", null).show()
                    })
                }
            }

            "history" -> {
                LynxionSectionLabel("HISTORY (${storage.history.size})", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    if (storage.history.isEmpty()) {
                        Text("No history recorded yet.", color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 14.sp, modifier = Modifier.padding(16.dp))
                    } else {
                        LynxionSettingsNavRow("Clear Browsing History", "Erase all ${storage.history.size} recorded entries", "Clear", R.drawable.ic_set_reset, pal, false, true, {
                            storage.clearHistory(); onMutate()
                        })
                        val rec = storage.history.take(40)
                        rec.forEachIndexed { i, h ->
                            LynxionSettingsNavRow(h.title, h.url, "Open", R.drawable.ic_set_history, pal, false, i != rec.lastIndex, { openUrlInBrowser(h.url) })
                        }
                    }
                }
            }

            "languages" -> {
                LynxionSectionLabel("PREFERRED LANGUAGE", pal)
                val langs = listOf("en-US" to "English (US)", "en-GB" to "English (UK)", "es-ES" to "Español", "fr-FR" to "Français", "de-DE" to "Deutsch", "ja-JP" to "日本語")
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    langs.forEachIndexed { i, (c, l) -> LynxionSettingsChoiceRow(l, s.preferredLanguage == c, pal, showDivider = i != langs.lastIndex) { saveToggle { s.preferredLanguage = c } } }
                }
            }

            "accessibility" -> {
                LynxionSectionLabel("VISUAL & MOTION", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Reduce Motion & Web Animations", "Minimize CSS transitions & motion on websites", s.reduceMotion, { saveToggle { s.reduceMotion = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("High-Contrast Web Boost", "Boost page visual contrast & readability", s.highContrastWeb, { saveToggle { s.highContrastWeb = it } }, backdrop, liquidGlass, pal, false)
                }
                LynxionSectionLabel("MINIMUM FONT SIZE", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    val sizes = listOf(0 to "None", 9 to "9 px", 11 to "11 px", 13 to "13 px", 15 to "15 px")
                    sizes.forEachIndexed { i, (sz, l) -> LynxionSettingsChoiceRow(l, s.minimumFontSize == sz, pal, showDivider = i != sizes.lastIndex) { saveToggle { s.minimumFontSize = sz } } }
                }
            }

            "extensions" -> {
                LynxionSectionLabel("FIREFOX ADD-ONS (GECKO)", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp).padding(18.dp)) {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(Color(pal.accentColor).copy(alpha = 0.16f))
                            .padding(horizontal = 10.dp, vertical = 4.dp)
                    ) {
                        Text("WORK IN PROGRESS", color = Color(pal.accentColor), fontFamily = LynxionFont, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                    }
                    Spacer(Modifier.height(10.dp))
                    Text("Work in Progress support for Firefox Addons", color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 17.sp, fontWeight = FontWeight.Bold)
                    Spacer(Modifier.height(6.dp))
                    Text(
                        "Chrome extensions (.crx / Chrome Web Store) are disabled on Android. Native GeckoView Firefox Add-ons (.xpi) and addons.mozilla.org integration are actively under construction for upcoming Lynxion releases.",
                        color = Color(pal.textMuted),
                        fontFamily = LynxionFont,
                        fontSize = 13.sp
                    )
                    Spacer(Modifier.height(12.dp))
                    Text(
                        "Active built-in protection: Lynxion Shields WebExtension (uBlock / Brave / Opera blocking, cosmetic CSS filtering, and LibreWolf RFP).",
                        color = Color(pal.textMuted),
                        fontFamily = LynxionFont,
                        fontSize = 12.sp
                    )
                }
            }

            "experiments" -> {
                val android12Plus = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S
                LynxionSectionLabel("TAB GRID & WORKSPACE", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsChoiceRow("2-Column Tab Grid", s.tabGridColumns == 2, pal, showDivider = true) { saveToggle { s.tabGridColumns = 2 } }
                    LynxionSettingsChoiceRow("3-Column Compact Tab Grid", s.tabGridColumns == 3, pal, showDivider = false) { saveToggle { s.tabGridColumns = 3 } }
                }
                LynxionSectionLabel("AVAILABLE ON ANDROID", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow(
                        if (android12Plus) "Material You Dynamic Colors (Available)" else "Material You Colors (Unavailable < Android 12)",
                        if (android12Plus) "Android-exclusive: derive UI accent, surfaces, and glass tints from your system wallpaper" else "Requires Android 12+ System Monet API",
                        if (android12Plus) s.materialYouColors else false,
                        { if (android12Plus) saveToggle { s.materialYouColors = it } },
                        backdrop, liquidGlass, pal, true
                    )
                    LynxionSettingsToggleRow("Tab Groups (Available)", "Create color-coded, collapsible groups in the Tab Grid & Desktop strip", s.tabGroupsEnabled, { saveToggle { s.tabGroupsEnabled = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Live Search Suggestions (Available)", "Instant search engine autocomplete inside the Omnibox", s.searchSuggestionsEnabled, { saveToggle { s.searchSuggestionsEnabled = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Desktop Environment UI (Available)", "Show Desktop tab bar & header strictly on DeX, ChromeOS, Android x86 & VR headsets", s.desktopUiInDesktopEnv, { saveToggle { s.desktopUiInDesktopEnv = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Extra Features (Arc Command Palette)", "Quick command switcher accessible from menu & Ctrl+K", s.extraCommandPalette, { saveToggle { s.extraCommandPalette = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Extra Features (Reader View)", "Distraction-free article reader from Menu", s.readerViewExperiment, { saveToggle { s.readerViewExperiment = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Media Player (Popup + New Tab Card)", "Detect playing tab audio/video & New Tab controls", s.mediaPlayerEnabled, { saveToggle { s.mediaPlayerEnabled = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Media Downloader", "Detect streams on active tabs with selectable download options", s.mediaDownloader, { saveToggle { s.mediaDownloader = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("DRM Support (EME / Widevine)", "Enable protected DRM playback in GeckoView", s.drmSupport, { saveToggle { s.drmSupport = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Desktop Mode Default", "Load desktop sites by default on new tabs", s.desktopModeDefault, { saveToggle { s.desktopModeDefault = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsToggleRow("Firefox Add-ons Support (WIP)", "Work-in-progress native Gecko add-ons section", s.firefoxAddonsWip, { saveToggle { s.firefoxAddonsWip = it } }, backdrop, liquidGlass, pal, false)
                }
                LynxionSectionLabel("UNAVAILABLE ON ANDROID (DESKTOP PLATFORMS)", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsNavRow("Windows 11 Transparency (Mica / Tabbed)", "Requires Windows Desktop DWM", "Unavailable", R.drawable.ic_set_experiments, pal, false, true, {})
                    LynxionSettingsNavRow("Linux GTK Compositor Transparency", "Requires Linux Desktop X11/Wayland", "Unavailable", R.drawable.ic_set_experiments, pal, false, true, {})
                    LynxionSettingsNavRow("Chrome Extensions (.crx / CWS)", "Blocked on Android — use Firefox Add-ons (WIP)", "Unavailable", R.drawable.ic_set_extensions, pal, false, false, {})
                }
            }

            "system" -> {
                LynxionSectionLabel("DEVELOPER TOOLS & ENGINE", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsToggleRow("Remote USB Gecko Debugging", "Allow Firefox DevTools debugging over ADB", s.remoteDebugging, { saveToggle { s.remoteDebugging = it } }, backdrop, liquidGlass, pal, true)
                    LynxionSettingsNavRow("Browser Experiments & Flags", "Configure Tab Grid, Reader, Media & DRM", "", R.drawable.ic_set_experiments, pal, false, true, { onNavigate("experiments") })
                    LynxionSettingsNavRow("Open lynxion://newtab", "Start page with Customize Lynxion panel", "Open", R.drawable.ic_set_system, pal, false, false, { openUrlInBrowser("lynxion://newtab") })
                }
            }

            "reset" -> {
                LynxionSectionLabel("RESET SETTINGS", pal)
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                    LynxionSettingsNavRow("Restore Settings to Original Defaults", "Resets theme, privacy toggles, adblock & flags while keeping bookmarks and profiles.", "Reset", R.drawable.ic_set_reset, pal, false, false, {
                        AlertDialog.Builder(this@SettingsActivity)
                            .setTitle("Reset All Settings?")
                            .setMessage("Restores default theme, privacy hardening, search engine, and experimental flags.")
                            .setPositiveButton("Reset") { _, _ ->
                                storage.resetSettingsToDefaults()
                                Toast.makeText(this@SettingsActivity, "Settings restored", Toast.LENGTH_SHORT).show()
                                onMutate()
                            }.setNegativeButton("Cancel", null).show()
                    })
                }
            }

            "about" -> {
                Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp).padding(18.dp)) {
                    Image(
                        painter = painterResource(if (pal.light) R.drawable.logo_light else R.drawable.logo_dark),
                        contentDescription = "Lynxion",
                        contentScale = ContentScale.Fit,
                        modifier = Modifier.height(40.dp)
                    )
                    Spacer(Modifier.height(10.dp))
                    Text("Nebulynx Lynxion Version ${LynxionTheme.VERSION} · ${LynxionTheme.STAGE_LABEL}", color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 15.sp, fontWeight = FontWeight.Bold)
                    Spacer(Modifier.height(4.dp))
                    Text("Mozilla GeckoView Engine · Kyant0 Liquid Glass UI & Native iOS Settings\n${LynxionTheme.COPYRIGHT}", color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 12.5.sp)
                }
                if (AppUpdater.isInAppUpdaterEnabled()) {
                    LynxionSectionLabel("UPDATES (FOSS)", pal)
                    Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp)) {
                        LynxionSettingsNavRow("Software Updater (GitHub Releases)", "Check or download browser-foss-release.apk", updateStatusText, R.drawable.ic_set_about, pal, false, true, {
                            onNavigate("updating")
                        })
                        LynxionSettingsToggleRow("Auto-check GitHub Releases", "Periodically check releases on NebulynxTechnologies/browser", s.autoUpdateEnabled, { saveToggle { s.autoUpdateEnabled = it } }, backdrop, liquidGlass, pal, false)
                    }
                }
            }

            "updating" -> {
                if (AppUpdater.isInAppUpdaterEnabled()) {
                    UpdatingScreenContent(
                        backdrop = backdrop,
                        liquidGlass = liquidGlass,
                        pal = pal,
                        onStatusSummary = { onUpdateStatus(it) }
                    )
                }
            }
        }
    }

    @Composable
    private fun UpdatingScreenContent(
        backdrop: Backdrop,
        liquidGlass: Boolean,
        pal: ThemePalette,
        onStatusSummary: (String) -> Unit
    ) {
        var releaseInfo by remember { mutableStateOf<ReleaseUpdateInfo?>(null) }
        var checking by remember { mutableStateOf(true) }
        var downloading by remember { mutableStateOf(false) }
        var dlProgress by remember { mutableFloatStateOf(0f) }
        var dlLabel by remember { mutableStateOf("Checking GitHub Releases...") }
        var downloadedApk by remember { mutableStateOf<File?>(null) }
        var installFeedback by remember { mutableStateOf("") }
        val shizukuReady = remember(checking, downloadedApk) { AppUpdater.isShizukuAvailable() }

        fun runCheck() {
            checking = true
            dlLabel = "Querying NebulynxTechnologies/browser/releases..."
            ioExecutor.execute {
                val info = AppUpdater.checkLatestRelease()
                runOnUiThread {
                    releaseInfo = info
                    checking = false
                    dlLabel = info.message
                    onStatusSummary(if (info.updateAvailable) info.latestTag else "Up to date")
                }
            }
        }

        LaunchedEffect(Unit) { runCheck() }

        LynxionSectionLabel("LYNXION SOFTWARE UPDATE", pal)
        Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp).padding(18.dp)) {
            Text(
                text = releaseInfo?.let { "Current: v${it.currentVersion} · Latest: ${it.latestTag.ifBlank { "—" }}" }
                    ?: "Current: v${LynxionTheme.VERSION}",
                color = Color(pal.textPrimary),
                fontFamily = LynxionFont,
                fontSize = 15.5.sp,
                fontWeight = FontWeight.Bold
            )
            Spacer(Modifier.height(6.dp))
            Text(dlLabel, color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 13.sp)

            if (downloading || checking) {
                Spacer(Modifier.height(12.dp))
                LinearProgressIndicator(
                    progress = { if (checking) 0.35f else dlProgress },
                    color = Color(pal.accentColor),
                    trackColor = Color(pal.border),
                    modifier = Modifier.fillMaxWidth().height(5.dp).clip(CircleShape)
                )
            }

            if (!releaseInfo?.releaseNotes.isNullOrBlank()) {
                Spacer(Modifier.height(10.dp))
                Text(
                    text = releaseInfo!!.releaseNotes.take(400),
                    color = Color(pal.textMuted),
                    fontFamily = LynxionFont,
                    fontSize = 12.sp
                )
            }

            Spacer(Modifier.height(14.dp))
            val dlUrl = releaseInfo?.downloadUrl
            if (dlUrl != null && downloadedApk == null && !downloading) {
                LynxionLiquidPillButton(
                    onClick = {
                        downloading = true
                        dlProgress = 0f
                        dlLabel = "Downloading ${releaseInfo?.assetName ?: "browser-foss-release.apk"}..."
                        ioExecutor.execute {
                            val file = AppUpdater.downloadReleaseApk(
                                this@SettingsActivity,
                                dlUrl,
                                releaseInfo?.assetName ?: "browser-foss-release.apk"
                            ) { pct, lbl ->
                                runOnUiThread {
                                    dlProgress = pct
                                    dlLabel = lbl
                                }
                            }
                            runOnUiThread {
                                downloading = false
                                downloadedApk = file
                                if (file == null) dlLabel = "Download failed — check network and retry."
                            }
                        }
                    },
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = pal,
                    accentFilled = true,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text(
                        if (releaseInfo?.updateAvailable == true) "Download ${releaseInfo?.assetName}" else "Re-download ${releaseInfo?.assetName}",
                        color = Color.White,
                        fontFamily = LynxionFont,
                        fontSize = 14.sp,
                        fontWeight = FontWeight.Bold
                    )
                }
            } else if (!checking && !downloading && downloadedApk == null) {
                LynxionLiquidPillButton(
                    onClick = { runCheck() },
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = pal,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text("Check Again", color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 14.sp, fontWeight = FontWeight.SemiBold)
                }
            }
        }

        val readyFile = downloadedApk
        if (readyFile != null) {
            LynxionSectionLabel("CHOOSE INSTALL METHOD", pal)
            Column(Modifier.fillMaxWidth().lynxionGlassSurface(backdrop, liquidGlass, pal, cornerRadius = 18.dp).padding(16.dp)) {
                Text("Select how to install ${readyFile.name}:", color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 14.sp, fontWeight = FontWeight.SemiBold)
                Spacer(Modifier.height(10.dp))
                LynxionLiquidPillButton(
                    onClick = {
                        val notice = AppUpdater.installStandard(this@SettingsActivity, readyFile)
                        if (notice != null) {
                            installFeedback = notice
                            Toast.makeText(this@SettingsActivity, notice, Toast.LENGTH_LONG).show()
                        }
                    },
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = pal,
                    accentFilled = true,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text("1. Standard Android Package Installer", color = Color.White, fontFamily = LynxionFont, fontSize = 13.5.sp, fontWeight = FontWeight.Bold)
                }
                Spacer(Modifier.height(8.dp))
                LynxionLiquidPillButton(
                    onClick = {
                        installFeedback = "Installing via Shizuku..."
                        ioExecutor.execute {
                            val (_, msg) = AppUpdater.installViaShizuku(readyFile)
                            runOnUiThread {
                                installFeedback = msg
                                Toast.makeText(this@SettingsActivity, msg, Toast.LENGTH_LONG).show()
                            }
                        }
                    },
                    backdrop = backdrop,
                    liquidGlass = liquidGlass,
                    palette = pal,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text(
                        if (shizukuReady) "2. Install with Shizuku (Silent pm install)" else "2. Install with Shizuku (Service Not Running)",
                        color = Color(pal.textPrimary),
                        fontFamily = LynxionFont,
                        fontSize = 13.5.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
                if (installFeedback.isNotBlank()) {
                    Spacer(Modifier.height(10.dp))
                    Text(installFeedback, color = Color(pal.accentColor), fontFamily = LynxionFont, fontSize = 12.5.sp)
                }
            }
        }
    }

    private fun queryGitHubUpdateStatus(): String {
        return try {
            val conn = (URL(LynxionTheme.GITHUB_RELEASES_API).openConnection() as HttpURLConnection).apply {
                connectTimeout = 5000
                readTimeout = 8000
                setRequestProperty("Accept", "application/vnd.github+json")
                setRequestProperty("User-Agent", "Lynxion-Android/${LynxionTheme.VERSION}")
            }
            val code = conn.responseCode
            val msg = when {
                code == 404 -> "Up to date (no releases published yet)"
                code in 200..299 -> {
                    val doc = JSONObject(conn.inputStream.bufferedReader().use { it.readText() })
                    val tag = doc.optString("tag_name")
                    if (tag.isNotBlank()) "Latest: $tag" else "Up to date"
                }
                else -> "HTTP $code"
            }
            conn.disconnect()
            msg
        } catch (_: Exception) {
            "Offline"
        }
    }
}
