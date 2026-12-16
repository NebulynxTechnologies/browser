package com.nebulynx.lynxion

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.res.ColorStateList
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.View
import android.view.animation.DecelerateInterpolator
import android.widget.*
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityOptionsCompat
import androidx.core.content.res.ResourcesCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.window.layout.WindowInfoTracker
import androidx.window.layout.WindowLayoutInfo
import com.google.android.material.materialswitch.MaterialSwitch
import com.nebulynx.lynxion.model.LynxionTheme
import com.nebulynx.lynxion.model.ThemePalette
import com.nebulynx.lynxion.storage.LynxionStorage
import com.nebulynx.lynxion.ui.DeviceLayout
import com.nebulynx.lynxion.ui.LiquidGlass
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
    private lateinit var settingsRoot: LinearLayout
    private lateinit var settingsStatusBarScrim: View
    private lateinit var settingsTopBar: LinearLayout
    private lateinit var btnSettingsBack: TextView
    private lateinit var tvNavTitle: TextView
    private lateinit var btnSettingsDone: TextView
    private lateinit var settingsScroll: ScrollView
    private lateinit var settingsContent: LinearLayout
    private lateinit var tvLargeTitle: TextView
    private lateinit var etSettingsSearch: EditText
    private lateinit var settingsListHost: LinearLayout
    private lateinit var targetHost: LinearLayout

    private var currentRoute: String = "root"
    private var detailRoute: String = "appearance"
    private var searchQuery: String = ""
    private var pendingTransitionDir: Int = 0
    private val routeStack = ArrayDeque<String>()
    private val ioExecutor = Executors.newSingleThreadExecutor()
    private var latestLayoutInfo: WindowLayoutInfo? = null

    private var outfitTypeface: Typeface? = null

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
        setContentView(R.layout.activity_settings)

        storage = LynxionStorage(applicationContext)
        outfitTypeface = ResourcesCompat.getFont(this, R.font.outfit)

        settingsRoot = findViewById(R.id.settingsRoot)
        settingsStatusBarScrim = findViewById(R.id.settingsStatusBarScrim)
        settingsTopBar = findViewById(R.id.settingsTopBar)
        btnSettingsBack = findViewById(R.id.btnSettingsBack)
        tvNavTitle = findViewById(R.id.tvNavTitle)
        btnSettingsDone = findViewById(R.id.btnSettingsDone)
        settingsScroll = findViewById(R.id.settingsScroll)
        settingsContent = findViewById(R.id.settingsContent)
        tvLargeTitle = findViewById(R.id.tvLargeTitle)
        etSettingsSearch = findViewById(R.id.etSettingsSearch)
        settingsListHost = findViewById(R.id.settingsListHost)
        targetHost = settingsListHost

        // Dedicated top scrim keeps Settings top bar, cutouts, and scrolled content clear of the status bar
        ViewCompat.setOnApplyWindowInsetsListener(settingsRoot) { _, insets ->
            val sys = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            val d = density()
            settingsStatusBarScrim.layoutParams = settingsStatusBarScrim.layoutParams.apply {
                height = sys.top
            }
            settingsTopBar.setPadding(
                (12 * d).toInt() + sys.left,
                (6 * d).toInt(),
                (14 * d).toInt() + sys.right,
                (6 * d).toInt()
            )
            settingsScroll.setPadding(sys.left, 0, sys.right, sys.bottom)
            insets
        }
        ViewCompat.requestApplyInsets(settingsRoot)

        val initialRoute = intent.getStringExtra(EXTRA_ROUTE)?.lowercase()?.ifBlank { "root" } ?: "root"
        if (initialRoute != "root") {
            routeStack.addLast("root")
            detailRoute = initialRoute
        }
        currentRoute = initialRoute

        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                WindowInfoTracker.getOrCreate(this@SettingsActivity)
                    .windowLayoutInfo(this@SettingsActivity)
                    .collect { info ->
                        latestLayoutInfo = info
                        render()
                    }
            }
        }

        btnSettingsBack.setOnClickListener { navigateBack() }
        btnSettingsDone.setOnClickListener { finish() }

        etSettingsSearch.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                searchQuery = s?.toString()?.trim()?.lowercase() ?: ""
                render()
            }
            override fun afterTextChanged(s: Editable?) {}
        })

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                if (routeStack.isNotEmpty()) {
                    navigateBack()
                } else {
                    finish()
                }
            }
        })

        render()
    }

    private fun density(): Float = resources.displayMetrics.density

    private fun isLightTheme(): Boolean {
        return when (storage.settings.themeMode.lowercase()) {
            "light" -> true
            "dark" -> false
            else -> {
                val mask = resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK
                mask != Configuration.UI_MODE_NIGHT_YES
            }
        }
    }

    private fun iosPalette(pal: ThemePalette): Triple<Int, Int, Int> {
        val light = pal.light
        val baseCanvas = if (light) Color.parseColor("#F2F2F7") else Color.parseColor("#000000")
        val canvas = if (storage.settings.accentTint) pal.bgPrimary else baseCanvas
        val cardBg = if (light) Color.parseColor("#FFFFFF") else Color.parseColor("#1C1C1E")
        val sep = if (light) Color.parseColor("#E5E5EA") else Color.parseColor("#38383A")
        return Triple(canvas, cardBg, sep)
    }

    private fun palette(): ThemePalette = LynxionTheme.palette(isLightTheme(), storage.settings)

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        render()
    }

    private fun openLibraryActivity(cls: Class<*>) {
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, R.anim.page_enter_up, R.anim.page_bg_pause)
        startActivity(Intent(this, cls), opts.toBundle())
    }

    private fun pushRoute(route: String) {
        if (route == "bookmarks") {
            openLibraryActivity(BookmarksActivity::class.java)
            return
        }
        if (route == "downloads") {
            openLibraryActivity(DownloadsActivity::class.java)
            return
        }
        val dev = DeviceLayout.measure(this, latestLayoutInfo)
        if (dev.isExpandedSplit) {
            detailRoute = route
            pendingTransitionDir = 1
            render()
            return
        }
        routeStack.addLast(currentRoute)
        currentRoute = route
        detailRoute = route
        pendingTransitionDir = 1
        searchQuery = ""
        etSettingsSearch.setText("")
        settingsScroll.scrollTo(0, 0)
        render()
    }

    private fun navigateBack() {
        if (routeStack.isNotEmpty()) {
            currentRoute = routeStack.removeLast()
            pendingTransitionDir = -1
            settingsScroll.scrollTo(0, 0)
            render()
        } else {
            finish()
        }
    }

    override fun finish() {
        super.finish()
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            @Suppress("DEPRECATION")
            overridePendingTransition(R.anim.page_bg_resume, R.anim.page_exit_down)
        }
    }

    private fun openUrlInBrowser(url: String) {
        val i = Intent(this, MainActivity::class.java).apply {
            action = Intent.ACTION_VIEW
            data = Uri.parse(url)
        }
        val opts = ActivityOptionsCompat.makeCustomAnimation(
            this,
            R.anim.page_bg_resume,
            R.anim.page_exit_down
        )
        startActivity(i, opts.toBundle())
        finish()
    }

    @Suppress("DEPRECATION")
    private fun render() {
        val pal = palette()
        val (canvasBg, cardBg, sepCol) = iosPalette(pal)
        val glass = storage.settings.liquidGlass
        val d = density()
        val dev = DeviceLayout.measure(this, latestLayoutInfo)

        val sysTopColor = if (pal.light) Color.parseColor("#EEF2FA") else Color.parseColor("#0B0C10")
        window.statusBarColor = if (glass) sysTopColor else canvasBg
        window.navigationBarColor = if (glass) sysTopColor else canvasBg
        WindowCompat.getInsetsController(window, settingsRoot).apply {
            isAppearanceLightStatusBars = pal.light
            isAppearanceLightNavigationBars = pal.light
        }

        settingsRoot.background = LiquidGlass.canvasBackgroundDrawable(pal, glass, canvasBg)
        settingsStatusBarScrim.setBackgroundColor(Color.TRANSPARENT)
        settingsTopBar.setBackgroundColor(Color.TRANSPARENT)
        btnSettingsBack.setTextColor(pal.accentColor)
        btnSettingsDone.setTextColor(pal.accentColor)
        tvNavTitle.setTextColor(pal.textPrimary)
        tvLargeTitle.setTextColor(pal.textPrimary)

        etSettingsSearch.background = LiquidGlass.cardDrawable(pal, glass, 12f, d, elevated = true)
        etSettingsSearch.setTextColor(pal.textPrimary)
        etSettingsSearch.setHintTextColor(pal.textMuted)

        settingsListHost.removeAllViews()

        if (dev.isExpandedSplit) {
            btnSettingsBack.visibility = View.GONE
            tvLargeTitle.visibility = View.GONE
            etSettingsSearch.visibility = View.VISIBLE
            tvNavTitle.text = "Settings · ${routeTitle(detailRoute)}"
            val hPad = (20 * d).toInt()
            settingsContent.setPadding(hPad, 0, hPad, (24 * d).toInt())

            val splitRow = LinearLayout(this).apply {
                orientation = LinearLayout.HORIZONTAL
                layoutParams = LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT
                )
            }
            val leftW = dev.hingeVerticalSplitPx?.let { (it - hPad).coerceAtLeast((260 * d).toInt()) } ?: (310 * d).toInt()
            val leftCol = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                layoutParams = LinearLayout.LayoutParams(leftW, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
                    marginEnd = (16 * d).toInt()
                }
            }
            val rightCol = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
            }

            targetHost = leftCol
            if (searchQuery.isNotEmpty()) renderSearchResults(pal, cardBg, sepCol)
            else renderRoot(pal, cardBg, sepCol)

            targetHost = rightCol
            renderRouteSection(detailRoute, pal, cardBg, sepCol)
            targetHost = settingsListHost

            splitRow.addView(leftCol)
            splitRow.addView(rightCol)
            settingsListHost.addView(splitRow)

            if (pendingTransitionDir != 0) {
                pendingTransitionDir = 0
                rightCol.alpha = 0f
                rightCol.translationX = 28f * d
                rightCol.animate().alpha(1f).translationX(0f).setDuration(200L).setInterpolator(DecelerateInterpolator(2.0f)).start()
            }
            return
        }

        val sidePad = if (dev.isTabletOrUnfolded) maxOf((16 * d).toInt(), (dev.widthPx - (680 * d).toInt()) / 2) else (16 * d).toInt()
        settingsContent.setPadding(sidePad, 0, sidePad, (36 * d).toInt())

        val isRoot = currentRoute == "root"
        btnSettingsBack.visibility = if (isRoot) View.GONE else View.VISIBLE
        tvLargeTitle.visibility = if (isRoot) View.VISIBLE else View.GONE
        etSettingsSearch.visibility = if (isRoot) View.VISIBLE else View.GONE
        tvNavTitle.text = if (isRoot) "" else routeTitle(currentRoute)

        targetHost = settingsListHost
        if (isRoot && searchQuery.isNotEmpty()) {
            renderSearchResults(pal, cardBg, sepCol)
            return
        }

        renderRouteSection(currentRoute, pal, cardBg, sepCol)

        val dir = pendingTransitionDir
        pendingTransitionDir = 0
        if (dir != 0) {
            val offsetPx = 42f * d * dir
            settingsListHost.animate().cancel()
            settingsListHost.alpha = 0f
            settingsListHost.translationX = offsetPx
            settingsListHost.animate()
                .alpha(1f)
                .translationX(0f)
                .setDuration(230L)
                .setInterpolator(DecelerateInterpolator(2.0f))
                .start()
            tvNavTitle.animate().cancel()
            tvNavTitle.alpha = 0f
            tvNavTitle.animate().alpha(1f).setDuration(180L).start()
        }
    }

    private fun renderRouteSection(route: String, pal: ThemePalette, cardBg: Int, sepCol: Int) {
        when (route) {
            "root" -> renderRoot(pal, cardBg, sepCol)
            "appearance" -> renderAppearance(pal, cardBg, sepCol)
            "search" -> renderSearchEngine(pal, cardBg, sepCol)
            "performance" -> renderPerformance(pal, cardBg, sepCol)
            "startup" -> renderStartup(pal, cardBg, sepCol)
            "privacy" -> renderPrivacy(pal, cardBg, sepCol)
            "shields" -> renderShields(pal, cardBg, sepCol)
            "profiles" -> renderProfiles(pal, cardBg, sepCol)
            "passwords" -> renderPasswords(pal, cardBg, sepCol)
            "addresses" -> renderAddresses(pal, cardBg, sepCol)
            "history" -> renderHistory(pal, cardBg, sepCol)
            "languages" -> renderLanguages(pal, cardBg, sepCol)
            "accessibility" -> renderAccessibility(pal, cardBg, sepCol)
            "extensions" -> renderExtensions(pal, cardBg, sepCol)
            "experiments" -> renderExperiments(pal, cardBg, sepCol)
            "system" -> renderSystem(pal, cardBg, sepCol)
            "reset" -> renderReset(pal, cardBg, sepCol)
            "about" -> renderAbout(pal, cardBg, sepCol)
            else -> renderAppearance(pal, cardBg, sepCol)
        }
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
        "bookmarks" -> "Bookmarks"
        "history" -> "History"
        "downloads" -> "Downloads"
        "languages" -> "Languages"
        "accessibility" -> "Accessibility"
        "extensions" -> "Extensions"
        "experiments" -> "Experiments"
        "system" -> "System"
        "reset" -> "Reset Settings"
        "about" -> "About Lynxion"
        else -> "Settings"
    }

    private fun renderRoot(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        val d = density()
        val prof = storage.activeProfile()
        val s = storage.settings

        // 1. iOS Top Profile Hero Card
        val heroCard = makeCard(cardBg, sepCol)
        val heroRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding((16 * d).toInt(), (14 * d).toInt(), (14 * d).toInt(), (14 * d).toInt())
            setOnClickListener { pushRoute("profiles") }
        }
        val avatar = TextView(this).apply {
            text = prof.avatarInitial
            textSize = 20f
            typeface = outfitTypeface
            setTypeface(typeface, Typeface.BOLD)
            setTextColor(Color.WHITE)
            gravity = Gravity.CENTER
            background = GradientDrawable().apply {
                shape = GradientDrawable.OVAL
                setColor(try { Color.parseColor(prof.avatarColor) } catch (_: Exception) { pal.accentColor })
            }
            layoutParams = LinearLayout.LayoutParams((48 * d).toInt(), (48 * d).toInt())
        }
        val metaCol = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f).apply {
                marginStart = (14 * d).toInt()
            }
        }
        metaCol.addView(TextView(this).apply {
            text = prof.name
            textSize = 18f
            typeface = outfitTypeface
            setTypeface(typeface, Typeface.BOLD)
            setTextColor(pal.textPrimary)
        })
        metaCol.addView(TextView(this).apply {
            text = "Lynxion v${LynxionTheme.VERSION} · ${LynxionTheme.STAGE_LABEL} Profile"
            textSize = 13f
            typeface = outfitTypeface
            setTextColor(pal.textMuted)
        })
        heroRow.addView(avatar)
        heroRow.addView(metaCol)
        heroRow.addView(chevronView(pal))
        heroCard.addView(heroRow)
        targetHost.addView(heroCard)

        // 2. General & Behavior (desktop sidebar parity with icons, no icon background)
        addSectionLabel("APPEARANCE & BEHAVIOR", pal)
        val genCard = makeCard(cardBg, sepCol)
        addNavRow(genCard, "Appearance & Behavior", null, themeLabel(s.themeMode), pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_appearance) {
            pushRoute("appearance")
        }
        addNavRow(genCard, "Search Engine", null, s.searchEngine, pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_search) {
            pushRoute("search")
        }
        addNavRow(genCard, "Performance", null, if (s.backgroundTabThrottling) "Balanced" else "Max", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_performance) {
            pushRoute("performance")
        }
        addNavRow(genCard, "On Startup", null, if (s.restoreSessionOnStartup) "Restore Tabs" else "New Tab", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_startup) {
            pushRoute("startup")
        }
        addToggleRow(genCard, "Auto-Minimize Bottom Bar", "Collapse to sleek URL bar while scrolling", s.compactDockOnScroll, pal, sepCol, isLast = true) {
            storage.settings.compactDockOnScroll = it
            storage.saveSettings()
        }
        targetHost.addView(genCard)

        // 3. Privacy, Shields & Vaults
        addSectionLabel("PRIVACY & VAULTS", pal)
        val privCard = makeCard(cardBg, sepCol)
        addNavRow(privCard, "Privacy & Security", null, if (s.saveCookiesAndData) "Balanced" else "Strict", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_privacy) {
            pushRoute("privacy")
        }
        addNavRow(privCard, "Shields & Adblock", null, if (s.adblockEnabled) "${storage.blockedAdsTotal} Blocked" else "Paused", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_shields) {
            pushRoute("shields")
        }
        addNavRow(privCard, "Passwords", null, "${storage.passwords.size}", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_passwords) {
            pushRoute("passwords")
        }
        addNavRow(privCard, "Addresses", null, "${storage.addresses.size}", pal, sepCol, isLast = true, iconRes = R.drawable.ic_set_addresses) {
            pushRoute("addresses")
        }
        targetHost.addView(privCard)

        // 4. Content, Data & Accessibility
        addSectionLabel("CONTENT & DATA", pal)
        val dataCard = makeCard(cardBg, sepCol)
        addNavRow(dataCard, "Bookmarks", null, "${storage.bookmarks.size}", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_bookmarks) {
            pushRoute("bookmarks")
        }
        addNavRow(dataCard, "History", null, "${storage.history.size}", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_history) {
            pushRoute("history")
        }
        addNavRow(dataCard, "Downloads", null, "${storage.downloads.size}", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_downloads) {
            pushRoute("downloads")
        }
        addNavRow(dataCard, "Languages", null, s.preferredLanguage, pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_languages) {
            pushRoute("languages")
        }
        addNavRow(dataCard, "Accessibility", null, "${(s.defaultPageZoom * 100).toInt()}%", pal, sepCol, isLast = !s.extensionsEnabled, iconRes = R.drawable.ic_set_accessibility) {
            pushRoute("accessibility")
        }
        if (s.extensionsEnabled) {
            addNavRow(dataCard, "Extensions", null, "Active", pal, sepCol, isLast = true, iconRes = R.drawable.ic_set_extensions) {
                pushRoute("extensions")
            }
        }
        targetHost.addView(dataCard)

        // 5. System, Reset & About
        addSectionLabel("SYSTEM", pal)
        val sysCard = makeCard(cardBg, sepCol)
        addNavRow(sysCard, "Experiments", null, "${s.tabGridColumns}-Col Grid", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_experiments) {
            pushRoute("experiments")
        }
        addNavRow(sysCard, "System", null, "Gecko", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_system) {
            pushRoute("system")
        }
        addNavRow(sysCard, "Reset Settings", null, "", pal, sepCol, isLast = false, iconRes = R.drawable.ic_set_reset) {
            pushRoute("reset")
        }
        addNavRow(sysCard, "About Nebulynx Lynxion", null, "v${LynxionTheme.VERSION}", pal, sepCol, isLast = true, iconRes = R.drawable.ic_set_about) {
            pushRoute("about")
        }
        targetHost.addView(sysCard)
    }

    private fun renderSearchResults(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("RESULTS", pal)
        val card = makeCard(cardBg, sepCol)
        val all = mutableListOf(
            SettingsSearchEntry("Appearance & Behavior", "Theme, Accent Color, Home Button, Zoom", "appearance", R.drawable.ic_set_appearance),
            SettingsSearchEntry("Search Engine", storage.settings.searchEngine, "search", R.drawable.ic_set_search),
            SettingsSearchEntry("Performance", "Background Tab Throttling, DNS Prefetch, Smooth Scroll", "performance", R.drawable.ic_set_performance),
            SettingsSearchEntry("On Startup", "Restore previous session tabs or open New Tab", "startup", R.drawable.ic_set_startup),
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
        if (storage.settings.extensionsEnabled) {
            all.add(SettingsSearchEntry("Extensions", "Built-in Lynxion Shields Engine", "extensions", R.drawable.ic_set_extensions))
        }
        val entries = all.filter {
            it.title.lowercase().contains(searchQuery) || it.subtitle.lowercase().contains(searchQuery)
        }

        if (entries.isEmpty()) {
            val empty = TextView(this).apply {
                text = "No matching settings"
                textSize = 14.5f
                typeface = outfitTypeface
                setTextColor(pal.textMuted)
                setPadding((16 * density()).toInt(), (16 * density()).toInt(), (16 * density()).toInt(), (16 * density()).toInt())
            }
            card.addView(empty)
        } else {
            entries.forEachIndexed { idx, e ->
                addNavRow(card, e.title, e.subtitle, e.badge, pal, sepCol, isLast = idx == entries.lastIndex, iconRes = e.iconRes) {
                    pushRoute(e.route)
                }
            }
        }
        targetHost.addView(card)
    }

    private fun renderAppearance(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("THEME", pal)
        val themeCard = makeCard(cardBg, sepCol)
        val modes = listOf("system" to "System", "dark" to "Dark", "light" to "Light")
        modes.forEachIndexed { i, (k, label) ->
            addChoiceRow(themeCard, label, storage.settings.themeMode == k, pal, sepCol, i == modes.lastIndex) {
                storage.settings.themeMode = k
                storage.saveSettings()
                render()
            }
        }
        targetHost.addView(themeCard)

        addSectionLabel("ACCENT COLOR", pal)
        val accCard = makeCard(cardBg, sepCol)
        val accents = listOf(
            "blue" to "Blue",
            "purple" to "Purple",
            "pink" to "Pink",
            "red" to "Red",
            "orange" to "Orange",
            "yellow" to "Yellow",
            "green" to "Green",
            "graphite" to "Graphite"
        )
        accents.forEachIndexed { i, (k, label) ->
            val currentAcc = when (storage.settings.accentColor.lowercase()) {
                "violet" -> "purple"
                "emerald" -> "green"
                "amber" -> "orange"
                "rose" -> "pink"
                else -> storage.settings.accentColor.lowercase()
            }
            val (dotColor, _) = LynxionTheme.resolveAccent(k)
            addChoiceRow(accCard, label, currentAcc == k, pal, sepCol, i == accents.lastIndex, swatchColor = dotColor) {
                storage.settings.accentColor = k
                storage.saveSettings()
                render()
            }
        }
        targetHost.addView(accCard)

        addSectionLabel("TOOLBAR & TABS", pal)
        val navCard = makeCard(cardBg, sepCol)
        addToggleRow(navCard, "Accent Tint Chrome", "Tint browser & settings surfaces with accent color", storage.settings.accentTint, pal, sepCol, isLast = false) {
            storage.settings.accentTint = it
            storage.saveSettings()
            render()
        }
        addToggleRow(navCard, "Show Home Button in Bottom Bar", "Display a Home icon inside the bottom URL pill", storage.settings.showHomeButton, pal, sepCol, isLast = false) {
            storage.settings.showHomeButton = it
            storage.saveSettings()
        }
        addToggleRow(navCard, "Auto-Minimize Bottom Dock", "Collapse URL bar smoothly when scrolling web pages", storage.settings.compactDockOnScroll, pal, sepCol, isLast = false) {
            storage.settings.compactDockOnScroll = it
            storage.saveSettings()
        }
        addToggleRow(navCard, "Show New Tab Shortcuts", "Display quick shortcut tiles on lynxion://newtab", storage.settings.showNtpShortcuts, pal, sepCol, isLast = true) {
            storage.settings.showNtpShortcuts = it
            storage.saveSettings()
        }
        targetHost.addView(navCard)

        addSectionLabel("PAGE RENDERING & TYPOGRAPHY", pal)
        val pageCard = makeCard(cardBg, sepCol)
        addToggleRow(pageCard, "Load Images Automatically", "Load photos and media automatically on web pages", storage.settings.loadsImages, pal, sepCol, isLast = false) {
            storage.settings.loadsImages = it
            storage.saveSettings()
        }
        addToggleRow(pageCard, "Smooth Scrolling", "Enable smooth inertial scrolling in GeckoView", storage.settings.smoothScrolling, pal, sepCol, isLast = true) {
            storage.settings.smoothScrolling = it
            storage.saveSettings()
        }
        targetHost.addView(pageCard)

        addSectionLabel("DEFAULT PAGE ZOOM", pal)
        val zoomCard = makeCard(cardBg, sepCol)
        val zooms = listOf(0.9 to "90%", 1.0 to "100% (Default)", 1.1 to "110%", 1.25 to "125%", 1.5 to "150%")
        zooms.forEachIndexed { i, (z, label) ->
            val selected = kotlin.math.abs(storage.settings.defaultPageZoom - z) < 0.04
            addChoiceRow(zoomCard, label, selected, pal, sepCol, i == zooms.lastIndex) {
                storage.settings.defaultPageZoom = z
                storage.saveSettings()
                render()
            }
        }
        targetHost.addView(zoomCard)
    }

    private fun renderSearchEngine(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("DEFAULT SEARCH ENGINE", pal)
        val card = makeCard(cardBg, sepCol)
        val engines = listOf("DuckDuckGo", "Brave", "Startpage", "Google", "Bing", "Kagi")
        engines.forEachIndexed { i, eng ->
            addChoiceRow(card, eng, storage.settings.searchEngine == eng, pal, sepCol, i == engines.lastIndex) {
                storage.settings.searchEngine = eng
                storage.saveSettings()
                render()
            }
        }
        targetHost.addView(card)
    }

    private fun renderPerformance(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("VISUAL EFFECTS", pal)
        val gfxCard = makeCard(cardBg, sepCol)
        addToggleRow(
            gfxCard,
            "Liquid Glass UI",
            "Translucent frosted Liquid Glass across the whole browser, popups & Settings",
            storage.settings.liquidGlass,
            pal, sepCol, true
        ) {
            storage.settings.liquidGlass = it
            storage.saveSettings()
            render()
        }
        targetHost.addView(gfxCard)

        addSectionLabel("MEMORY & SPEED", pal)
        val card = makeCard(cardBg, sepCol)
        addToggleRow(card, "Throttle Inactive Background Tabs", "Reduce background CPU/timer activity on non-visible tabs", storage.settings.backgroundTabThrottling, pal, sepCol, false) {
            storage.settings.backgroundTabThrottling = it
            storage.saveSettings()
        }
        addToggleRow(card, "Preload Pages & Speculative DNS", "Pre-resolve links in background (lower privacy)", storage.settings.dnsPrefetch, pal, sepCol, false) {
            storage.settings.dnsPrefetch = it
            storage.saveSettings()
        }
        addToggleRow(card, "Smooth Scrolling", "Enable smooth animated scroll physics across tabs", storage.settings.smoothScrolling, pal, sepCol, true) {
            storage.settings.smoothScrolling = it
            storage.saveSettings()
        }
        targetHost.addView(card)
    }

    private fun renderStartup(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("STARTUP BEHAVIOR", pal)
        val card = makeCard(cardBg, sepCol)
        addChoiceRow(card, "Open the New Tab page", !storage.settings.restoreSessionOnStartup, pal, sepCol, false) {
            storage.settings.restoreSessionOnStartup = false
            storage.saveSettings()
            render()
        }
        addChoiceRow(card, "Continue where you left off", storage.settings.restoreSessionOnStartup, pal, sepCol, true) {
            storage.settings.restoreSessionOnStartup = true
            storage.saveSettings()
            render()
        }
        targetHost.addView(card)
    }

    private fun renderPrivacy(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("DATA & COOKIES", pal)
        val c1 = makeCard(cardBg, sepCol)
        addToggleRow(c1, "Save Cookies & Site Data", "Keep sessions logged in by default", storage.settings.saveCookiesAndData, pal, sepCol, false) {
            storage.settings.saveCookiesAndData = it
            storage.saveSettings()
        }
        addToggleRow(c1, "Clear History & Caches on Exit", "Scrub history & caches when closing Lynxion", storage.settings.clearOnExit, pal, sepCol, true) {
            storage.settings.clearOnExit = it
            storage.saveSettings()
        }
        targetHost.addView(c1)

        addSectionLabel("COOKIE POLICY", pal)
        val cPol = makeCard(cardBg, sepCol)
        val policies = listOf(
            "block_third_party" to "Block Third-Party Cookies",
            "allow_all" to "Allow All Cookies",
            "block_all" to "Block All Cookies"
        )
        policies.forEachIndexed { i, (k, label) ->
            addChoiceRow(cPol, label, storage.settings.cookiePolicy == k, pal, sepCol, i == policies.lastIndex) {
                storage.settings.cookiePolicy = k
                storage.saveSettings()
                render()
            }
        }
        targetHost.addView(cPol)

        addSectionLabel("NETWORK & TRACKING PROTECTION", pal)
        val c2 = makeCard(cardBg, sepCol)
        addToggleRow(c2, "HTTPS-Only Mode", "Upgrade HTTP requests to HTTPS automatically", storage.settings.httpsOnlyMode, pal, sepCol, false) {
            storage.settings.httpsOnlyMode = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Strip Tracking Parameters", "Remove fbclid, gclid, utm_* parameters", storage.settings.stripTrackingParams, pal, sepCol, false) {
            storage.settings.stripTrackingParams = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Strict Referrer Trimming", "Limit cross-origin Referer header leakage", storage.settings.referrerTrimming, pal, sepCol, false) {
            storage.settings.referrerTrimming = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Block Ping & Beacons", "Drop navigator.sendBeacon & <a ping> telemetry", storage.settings.blockPingAndBeacon, pal, sepCol, false) {
            storage.settings.blockPingAndBeacon = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Send Global Privacy Control & DNT", "Advertise GPC = true and DNT = 1", storage.settings.doNotTrack, pal, sepCol, true) {
            storage.settings.doNotTrack = it
            storage.saveSettings()
        }
        targetHost.addView(c2)

        addSectionLabel("FINGERPRINTING & SENSOR HARDENING", pal)
        val c3 = makeCard(cardBg, sepCol)
        addToggleRow(c3, "Resist Fingerprinting", "Mask hardwareConcurrency, DNT & GPC", storage.settings.resistFingerprinting, pal, sepCol, false) {
            storage.settings.resistFingerprinting = it
            storage.saveSettings()
        }
        addToggleRow(c3, "Prevent WebRTC IP Leaks", "Harden RTCPeerConnection against local IP exposure", storage.settings.blockWebRtcLeak, pal, sepCol, false) {
            storage.settings.blockWebRtcLeak = it
            storage.saveSettings()
        }
        addToggleRow(c3, "Spoof Timezone to UTC", "Report UTC timezone offset and Intl timeZone = UTC", storage.settings.spoofTimezoneUtc, pal, sepCol, false) {
            storage.settings.spoofTimezoneUtc = it
            storage.saveSettings()
        }
        addToggleRow(c3, "Block Battery & Motion Sensors", "Disable Battery Status, Gamepads & orientation probes", storage.settings.blockBatteryAndSensors, pal, sepCol, false) {
            storage.settings.blockBatteryAndSensors = it
            storage.saveSettings()
        }
        addToggleRow(c3, "Enable JavaScript", "Allow websites to run scripts (disable for strict mode)", storage.settings.javascriptEnabled, pal, sepCol, true) {
            storage.settings.javascriptEnabled = it
            storage.saveSettings()
        }
        targetHost.addView(c3)

        addSectionLabel("ENCRYPTED VAULT TOGGLES", pal)
        val c4 = makeCard(cardBg, sepCol)
        addToggleRow(c4, "Save Passwords (Keystore AES-GCM)", "Encrypt logins locally", storage.settings.savePasswords, pal, sepCol, false) {
            storage.settings.savePasswords = it
            storage.saveSettings()
        }
        addToggleRow(c4, "Save Addresses (Keystore AES-GCM)", "Encrypt contact addresses locally", storage.settings.saveAddresses, pal, sepCol, true) {
            storage.settings.saveAddresses = it
            storage.saveSettings()
        }
        targetHost.addView(c4)

        addSectionLabel("CLEAR BROWSING DATA", pal)
        val c5 = makeCard(cardBg, sepCol)
        addNavRow(c5, "Clear Browsing History", null, "${storage.history.size}", pal, sepCol, false, R.drawable.ic_set_history) {
            storage.clearHistory()
            Toast.makeText(this, "History cleared", Toast.LENGTH_SHORT).show()
            render()
        }
        addNavRow(c5, "Clear Cookies & Site Logins", null, "Clear", pal, sepCol, false, R.drawable.ic_set_privacy) {
            storage.requestClearData(StorageController.ClearFlags.COOKIES or StorageController.ClearFlags.SITE_SETTINGS)
            Toast.makeText(this, "Cookies queued for scrub", Toast.LENGTH_SHORT).show()
        }
        addNavRow(c5, "Clear All Profile Site Data & Caches", null, "Purge", pal, sepCol, true, R.drawable.ic_set_reset) {
            AlertDialog.Builder(this)
                .setTitle("Clear All Site Data?")
                .setMessage("Clears cookies, caches, site storage, and history for the active profile.")
                .setPositiveButton("Clear All") { _, _ ->
                    storage.clearHistory()
                    storage.requestClearData(StorageController.ClearFlags.ALL)
                    Toast.makeText(this, "All site data cleared", Toast.LENGTH_SHORT).show()
                    render()
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        targetHost.addView(c5)
    }

    private fun renderShields(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("ADBLOCKER", pal)
        val c1 = makeCard(cardBg, sepCol)
        addToggleRow(c1, "Shields Enabled", "${storage.blockedAdsTotal} ads & trackers blocked", storage.settings.adblockEnabled, pal, sepCol, false) {
            storage.settings.adblockEnabled = it
            storage.saveSettings()
        }
        addToggleRow(c1, "Cosmetic Element Hiding", "Collapse ad banners & placeholders", storage.settings.cosmeticFiltering, pal, sepCol, false) {
            storage.settings.cosmeticFiltering = it
            storage.saveSettings()
        }
        addToggleRow(c1, "Anti-Adblock Bait Defusal", "Defuse adblock detection scripts", storage.settings.antiAdblockDefusal, pal, sepCol, false) {
            storage.settings.antiAdblockDefusal = it
            storage.saveSettings()
        }
        addToggleRow(c1, "Tracker & CNAME Blocking", "Block analytics & telemetry endpoints", storage.settings.trackerAndCnameBlocking, pal, sepCol, false) {
            storage.settings.trackerAndCnameBlocking = it
            storage.saveSettings()
        }
        addToggleRow(c1, "Block Ad Popups & Redirects", "Prevent unrequested popup tabs from ad domains", storage.settings.popupAndRedirectBlocking, pal, sepCol, true) {
            storage.settings.popupAndRedirectBlocking = it
            storage.saveSettings()
        }
        targetHost.addView(c1)

        addSectionLabel("BLOCKING LEVEL", pal)
        val c2 = makeCard(cardBg, sepCol)
        addChoiceRow(c2, "Standard (Brave + EasyList)", storage.settings.adblockLevel == "standard", pal, sepCol, false) {
            storage.settings.adblockLevel = "standard"
            storage.saveSettings()
            render()
        }
        addChoiceRow(c2, "Aggressive (uBlock Strict)", storage.settings.adblockLevel == "aggressive", pal, sepCol, false) {
            storage.settings.adblockLevel = "aggressive"
            storage.saveSettings()
            render()
        }
        addChoiceRow(c2, "Disabled", storage.settings.adblockLevel == "off", pal, sepCol, true) {
            storage.settings.adblockLevel = "off"
            storage.saveSettings()
            render()
        }
        targetHost.addView(c2)

        addSectionLabel("ALLOWLIST & CUSTOM FILTERS", pal)
        val c3 = makeCard(cardBg, sepCol)
        addNavRow(c3, "Paused Sites Allowlist", "Hostnames with Shields paused", "${storage.settings.shieldsPausedHosts.lines().count { it.isNotBlank() }}", pal, sepCol, false) {
            val et = EditText(this).apply {
                setText(storage.settings.shieldsPausedHosts)
                hint = "One hostname per line (e.g. example.com)"
                minLines = 3
            }
            AlertDialog.Builder(this)
                .setTitle("Paused Sites")
                .setView(et)
                .setPositiveButton("Save") { _, _ ->
                    storage.settings.shieldsPausedHosts = et.text.toString()
                    storage.saveSettings()
                    render()
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        addNavRow(c3, "Custom uBlock / ABP Filters", "Supports ||domain.com^, @@||allow^, ##.selector", "${storage.settings.customFilters.lines().count { it.isNotBlank() }}", pal, sepCol, true) {
            val et = EditText(this).apply {
                setText(storage.settings.customFilters)
                hint = "||ads.example.com^\n##.promo-banner"
                minLines = 5
            }
            AlertDialog.Builder(this)
                .setTitle("Custom Filter Rules")
                .setView(et)
                .setPositiveButton("Apply") { _, _ ->
                    storage.settings.customFilters = et.text.toString()
                    storage.saveSettings()
                    render()
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        targetHost.addView(c3)
    }

    private fun renderProfiles(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("PROFILES", pal)
        val c1 = makeCard(cardBg, sepCol)
        storage.profiles.forEachIndexed { idx, prof ->
            addChoiceRow(c1, prof.name, prof.id == storage.activeProfileId, pal, sepCol, idx == storage.profiles.lastIndex, swatchColor = try { Color.parseColor(prof.avatarColor) } catch (_: Exception) { pal.accentColor }) {
                storage.switchProfile(prof.id)
                render()
            }
        }
        targetHost.addView(c1)

        addSectionLabel("MANAGE PROFILES", pal)
        val c2 = makeCard(cardBg, sepCol)
        addNavRow(c2, "Create Profile", null, "+", pal, sepCol, storage.profiles.size <= 1, R.drawable.ic_set_profiles) {
            val input = EditText(this).apply { hint = "Profile name (e.g. Work)" }
            AlertDialog.Builder(this)
                .setTitle("New Profile")
                .setView(input)
                .setPositiveButton("Create") { _, _ ->
                    val name = input.text.toString().trim()
                    if (name.isNotEmpty()) {
                        storage.createProfile(name, "#8B5CF6")
                        render()
                    }
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        if (storage.profiles.size > 1) {
            addNavRow(c2, "Delete Inactive Profile", "Remove a secondary profile", "", pal, sepCol, true, R.drawable.ic_set_reset) {
                val others = storage.profiles.filter { it.id != storage.activeProfileId }
                val names = others.map { it.name }.toTypedArray()
                AlertDialog.Builder(this)
                    .setTitle("Delete Profile")
                    .setItems(names) { _, which ->
                        storage.deleteProfile(others[which].id)
                        render()
                    }
                    .show()
            }
        }
        targetHost.addView(c2)
    }

    private fun renderPasswords(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("SAVED LOGINS (KEYSTORE AES-GCM)", pal)
        val c1 = makeCard(cardBg, sepCol)
        if (storage.passwords.isEmpty()) {
            addInfoRow(c1, "No saved passwords", "Logins submitted in Gecko or added below are encrypted locally.", pal, sepCol, false)
        } else {
            storage.passwords.forEach { p ->
                addNavRow(c1, p.origin, p.username, "View", pal, sepCol, false, R.drawable.ic_set_passwords) {
                    AlertDialog.Builder(this)
                        .setTitle(p.origin)
                        .setMessage("Username: ${p.username}\nPassword: ${p.password}")
                        .setPositiveButton("Copy Password") { _, _ ->
                            val cm = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                            cm.setPrimaryClip(ClipData.newPlainText("Password", p.password))
                            Toast.makeText(this, "Copied", Toast.LENGTH_SHORT).show()
                        }
                        .setNegativeButton("Delete") { _, _ ->
                            storage.deletePassword(p.id)
                            render()
                        }
                        .setNeutralButton("Close", null)
                        .show()
                }
            }
        }
        addNavRow(c1, "Add Password Manually", null, "+", pal, sepCol, true) {
            val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 8) }
            val orig = EditText(this).apply { hint = "Site (e.g. github.com)" }
            val user = EditText(this).apply { hint = "Username or email" }
            val pass = EditText(this).apply { hint = "Password" }
            box.addView(orig); box.addView(user); box.addView(pass)
            AlertDialog.Builder(this)
                .setTitle("New Encrypted Password")
                .setView(box)
                .setPositiveButton("Save") { _, _ ->
                    storage.savePassword(orig.text.toString().trim(), user.text.toString().trim(), pass.text.toString())
                    render()
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        targetHost.addView(c1)
    }

    private fun renderAddresses(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("SAVED ADDRESSES (KEYSTORE AES-GCM)", pal)
        val c1 = makeCard(cardBg, sepCol)
        if (storage.addresses.isEmpty()) {
            addInfoRow(c1, "No saved addresses", "Tap Add Address below to save one encrypted.", pal, sepCol, false)
        } else {
            storage.addresses.forEach { a ->
                addNavRow(c1, a.fullName, "${a.street}, ${a.cityStateZip}", "Delete", pal, sepCol, false, R.drawable.ic_set_addresses) {
                    storage.deleteAddress(a.id)
                    render()
                }
            }
        }
        addNavRow(c1, "Add Address", null, "+", pal, sepCol, true) {
            val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 8) }
            val n = EditText(this).apply { hint = "Full Name" }
            val st = EditText(this).apply { hint = "Street Address" }
            val csz = EditText(this).apply { hint = "City, State ZIP" }
            val em = EditText(this).apply { hint = "Email / Phone" }
            box.addView(n); box.addView(st); box.addView(csz); box.addView(em)
            AlertDialog.Builder(this)
                .setTitle("New Encrypted Address")
                .setView(box)
                .setPositiveButton("Save") { _, _ ->
                    storage.saveAddress(n.text.toString(), st.text.toString(), csz.text.toString(), "", em.text.toString())
                    render()
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        targetHost.addView(c1)
    }

    private fun renderBookmarks(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("SAVED BOOKMARKS (${storage.bookmarks.size})", pal)
        val card = makeCard(cardBg, sepCol)
        if (storage.bookmarks.isEmpty()) {
            addInfoRow(card, "No bookmarks yet", "Open the menu on any page and tap ☆ to bookmark it.", pal, sepCol, true)
        } else {
            storage.bookmarks.forEachIndexed { i, b ->
                addNavRow(card, b.title, b.url, "Open", pal, sepCol, i == storage.bookmarks.lastIndex, R.drawable.ic_set_bookmarks) {
                    AlertDialog.Builder(this)
                        .setTitle(b.title)
                        .setMessage(b.url)
                        .setPositiveButton("Open Tab") { _, _ -> openUrlInBrowser(b.url) }
                        .setNegativeButton("Remove") { _, _ ->
                            storage.removeBookmark(b.url)
                            render()
                        }
                        .setNeutralButton("Close", null)
                        .show()
                }
            }
        }
        targetHost.addView(card)
    }

    private fun renderHistory(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("HISTORY (${storage.history.size})", pal)
        val card = makeCard(cardBg, sepCol)
        if (storage.history.isEmpty()) {
            addInfoRow(card, "No history recorded yet", "Visited pages in normal tabs will appear here.", pal, sepCol, true)
        } else {
            addNavRow(card, "Clear Browsing History", "Erase all ${storage.history.size} recorded entries", "Clear", pal, sepCol, false, R.drawable.ic_set_reset) {
                storage.clearHistory()
                render()
            }
            val recent = storage.history.take(40)
            recent.forEachIndexed { i, h ->
                addNavRow(card, h.title, h.url, "Open", pal, sepCol, i == recent.lastIndex, R.drawable.ic_set_history) {
                    openUrlInBrowser(h.url)
                }
            }
        }
        targetHost.addView(card)
    }

    private fun renderDownloads(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("DOWNLOAD PREFERENCES", pal)
        val pCard = makeCard(cardBg, sepCol)
        addToggleRow(pCard, "Ask Where to Save Files", "Confirm filename before enqueueing downloads", storage.settings.askWhereToSave, pal, sepCol, false) {
            storage.settings.askWhereToSave = it
            storage.saveSettings()
        }
        addNavRow(pCard, "Clear Download History List", null, "Clear", pal, sepCol, true, R.drawable.ic_set_reset) {
            storage.clearDownloads()
            render()
        }
        targetHost.addView(pCard)

        addSectionLabel("RECENT DOWNLOADS (${storage.downloads.size})", pal)
        val dCard = makeCard(cardBg, sepCol)
        if (storage.downloads.isEmpty()) {
            addInfoRow(dCard, "No downloads yet", "Downloaded files appear here automatically.", pal, sepCol, true)
        } else {
            val recent = storage.downloads.take(30)
            recent.forEachIndexed { i, dl ->
                addInfoRow(dCard, "${dl.filename} · ${dl.status}", dl.url, pal, sepCol, i == recent.lastIndex)
            }
        }
        targetHost.addView(dCard)
    }

    private fun renderLanguages(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("PREFERRED LANGUAGE", pal)
        val card = makeCard(cardBg, sepCol)
        val langs = listOf(
            "en-US" to "English (United States)",
            "en-GB" to "English (United Kingdom)",
            "es-ES" to "Español",
            "fr-FR" to "Français",
            "de-DE" to "Deutsch",
            "ja-JP" to "日本語"
        )
        langs.forEachIndexed { i, (code, label) ->
            addChoiceRow(card, label, storage.settings.preferredLanguage == code, pal, sepCol, i == langs.lastIndex) {
                storage.settings.preferredLanguage = code
                storage.saveSettings()
                render()
            }
        }
        targetHost.addView(card)
    }

    private fun renderAccessibility(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("VISUAL & MOTION", pal)
        val c1 = makeCard(cardBg, sepCol)
        addToggleRow(c1, "Reduce Motion & Web Animations", "Minimize CSS transitions & motion on websites", storage.settings.reduceMotion, pal, sepCol, false) {
            storage.settings.reduceMotion = it
            storage.saveSettings()
        }
        addToggleRow(c1, "High-Contrast Web Boost", "Boost page visual contrast & readability", storage.settings.highContrastWeb, pal, sepCol, true) {
            storage.settings.highContrastWeb = it
            storage.saveSettings()
        }
        targetHost.addView(c1)

        addSectionLabel("MINIMUM FONT SIZE", pal)
        val c2 = makeCard(cardBg, sepCol)
        val sizes = listOf(0 to "None", 9 to "9 px", 11 to "11 px", 13 to "13 px", 15 to "15 px")
        sizes.forEachIndexed { i, (sz, label) ->
            addChoiceRow(c2, label, storage.settings.minimumFontSize == sz, pal, sepCol, i == sizes.lastIndex) {
                storage.settings.minimumFontSize = sz
                storage.saveSettings()
                render()
            }
        }
        targetHost.addView(c2)
    }

    private fun renderExtensions(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("BUILT-IN GECKO WEBEXTENSIONS", pal)
        val c1 = makeCard(cardBg, sepCol)
        addInfoRow(
            c1,
            "Lynxion Shields Engine (Active)",
            "Manifest V2 webRequest blocker, cosmetic CSS hiding, LibreWolf RFP, Reader View & Media Bridge.",
            pal, sepCol, true
        )
        targetHost.addView(c1)
    }

    private fun renderExperiments(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("TAB GRID & LAYOUT", pal)
        val c1 = makeCard(cardBg, sepCol)
        addChoiceRow(c1, "2-Column Tab Grid", storage.settings.tabGridColumns == 2, pal, sepCol, false) {
            storage.settings.tabGridColumns = 2
            storage.saveSettings()
            render()
        }
        addChoiceRow(c1, "3-Column Compact Tab Grid", storage.settings.tabGridColumns == 3, pal, sepCol, true) {
            storage.settings.tabGridColumns = 3
            storage.saveSettings()
            render()
        }
        targetHost.addView(c1)

        addSectionLabel("FEATURE FLAGS (DESKTOP PARITY)", pal)
        val c2 = makeCard(cardBg, sepCol)
        addToggleRow(c2, "Extra Features (Arc Command Palette)", "Quick command switcher accessible from menu & omnibox", storage.settings.extraCommandPalette, pal, sepCol, false) {
            storage.settings.extraCommandPalette = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Extra Features (Reader View)", "Enable distraction-free Reader View from Menu", storage.settings.readerViewExperiment, pal, sepCol, false) {
            storage.settings.readerViewExperiment = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Media Player (Popup + New Tab Card)", "Floating media controller & New Tab audio controls", storage.settings.mediaPlayerEnabled, pal, sepCol, false) {
            storage.settings.mediaPlayerEnabled = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Media Downloader", "Extract and download page audio/video streams", storage.settings.mediaDownloader, pal, sepCol, false) {
            storage.settings.mediaDownloader = it
            storage.saveSettings()
        }
        addToggleRow(c2, "DRM Support (EME / Widevine)", "Enable protected DRM playback in GeckoView", storage.settings.drmSupport, pal, sepCol, false) {
            storage.settings.drmSupport = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Desktop Mode Default", "Load desktop sites by default on new tabs", storage.settings.desktopModeDefault, pal, sepCol, false) {
            storage.settings.desktopModeDefault = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Experimental WebExtensions Section", "Expose Extensions section in Settings", storage.settings.extensionsEnabled, pal, sepCol, true) {
            storage.settings.extensionsEnabled = it
            storage.saveSettings()
        }
        targetHost.addView(c2)
    }

    private fun renderSystem(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("DEVELOPER TOOLS & ENGINE", pal)
        val c1 = makeCard(cardBg, sepCol)
        addToggleRow(c1, "Remote USB Gecko Debugging", "Allow Firefox DevTools remote debugging over ADB", storage.settings.remoteDebugging, pal, sepCol, false) {
            storage.settings.remoteDebugging = it
            storage.saveSettings()
        }
        addNavRow(c1, "Browser Experiments & Flags", "Configure Tab Grid, Reader, Media & DRM", "", pal, sepCol, true, R.drawable.ic_set_experiments) {
            pushRoute("experiments")
        }
        targetHost.addView(c1)

        addSectionLabel("INTERNAL PAGES (lynxion://)", pal)
        val c2 = makeCard(cardBg, sepCol)
        addNavRow(c2, "Open lynxion://newtab", "Start page with Customize Lynxion panel", "Open", pal, sepCol, true) {
            openUrlInBrowser("lynxion://newtab")
        }
        targetHost.addView(c2)
    }

    private fun renderReset(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("RESET SETTINGS", pal)
        val card = makeCard(cardBg, sepCol)
        addNavRow(
            card,
            "Restore Settings to Original Defaults",
            "Resets theme, search engine, privacy toggles, adblock & flags while keeping bookmarks and profiles.",
            "Reset",
            pal, sepCol, true, R.drawable.ic_set_reset
        ) {
            AlertDialog.Builder(this)
                .setTitle("Reset All Settings?")
                .setMessage("Restores default theme, privacy hardening, search engine, and experimental flags.")
                .setPositiveButton("Reset") { _, _ ->
                    storage.resetSettingsToDefaults()
                    Toast.makeText(this, "Settings restored to defaults", Toast.LENGTH_SHORT).show()
                    render()
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        targetHost.addView(card)
    }

    private fun renderAbout(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        val d = density()
        val hero = makeCard(cardBg, sepCol)
        val box = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding((18 * d).toInt(), (18 * d).toInt(), (18 * d).toInt(), (18 * d).toInt())
        }
        val logo = ImageView(this).apply {
            setImageResource(if (pal.light) R.drawable.logo_light else R.drawable.logo_dark)
            scaleType = ImageView.ScaleType.FIT_START
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, (40 * d).toInt())
        }
        box.addView(logo)
        box.addView(TextView(this).apply {
            text = "Nebulynx Lynxion Version ${LynxionTheme.VERSION} · ${LynxionTheme.STAGE_LABEL}"
            textSize = 15f
            typeface = outfitTypeface
            setTypeface(typeface, Typeface.BOLD)
            setTextColor(pal.textPrimary)
            setPadding(0, (10 * d).toInt(), 0, (4 * d).toInt())
        })
        box.addView(TextView(this).apply {
            text = "Mozilla GeckoView Engine · Floating Glass UI & Native iOS Settings\n${LynxionTheme.COPYRIGHT}"
            textSize = 12.5f
            typeface = outfitTypeface
            setTextColor(pal.textMuted)
        })
        hero.addView(box)
        targetHost.addView(hero)

        addSectionLabel("UPDATES", pal)
        val updCard = makeCard(cardBg, sepCol)
        val statusHolder = arrayOf<TextView?>(null)
        addNavRow(updCard, "Check for GitHub Releases", "github.com/NebulynxTechnologies/browser", "Check", pal, sepCol, false, R.drawable.ic_set_about) {
            statusHolder[0]?.text = "Checking..."
            ioExecutor.execute {
                val msg = queryGitHubUpdateStatus()
                runOnUiThread {
                    statusHolder[0]?.text = msg
                    Toast.makeText(this, msg, Toast.LENGTH_LONG).show()
                }
            }
        }
        statusHolder[0] = updCard.findViewWithTag("valTag")
        addToggleRow(updCard, "Auto-check GitHub Releases", "Periodically check releases on NebulynxTechnologies/browser", storage.settings.autoUpdateEnabled, pal, sepCol, true) {
            storage.settings.autoUpdateEnabled = it
            storage.saveSettings()
        }
        targetHost.addView(updCard)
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

    // ---------- iOS Grouped Inset Building Blocks ----------

    private fun themeLabel(m: String): String = when (m.lowercase()) {
        "dark" -> "Dark"
        "light" -> "Light"
        else -> "System"
    }

    private fun addSectionLabel(text: String, pal: ThemePalette) {
        val d = density()
        val tv = TextView(this).apply {
            this.text = text
            textSize = 12f
            typeface = outfitTypeface
            setTypeface(typeface, Typeface.BOLD)
            setTextColor(pal.textMuted)
            letterSpacing = 0.06f
            setPadding((14 * d).toInt(), (16 * d).toInt(), 0, (6 * d).toInt())
        }
        targetHost.addView(tv)
    }

    private fun makeCard(cardBg: Int, sepCol: Int): LinearLayout {
        val d = density()
        return LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = LiquidGlass.cardDrawable(palette(), storage.settings.liquidGlass, 16f, d, elevated = false)
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            )
        }
    }

    private fun addDivider(card: LinearLayout, sepCol: Int, startMarginDp: Float = 16f) {
        val d = density()
        card.addView(View(this).apply {
            setBackgroundColor(sepCol)
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (0.7f * d).toInt().coerceAtLeast(1)).apply {
                marginStart = (startMarginDp * d).toInt()
            }
        })
    }

    private fun chevronView(pal: ThemePalette): TextView = TextView(this).apply {
        text = "›"
        textSize = 20f
        setTextColor(pal.textMuted)
        setPadding((6 * density()).toInt(), 0, 0, 0)
    }

    private fun addNavRow(
        card: LinearLayout,
        title: String,
        subtitle: String?,
        valueLabel: String,
        pal: ThemePalette,
        sepCol: Int,
        isLast: Boolean,
        iconRes: Int? = null,
        onClick: () -> Unit
    ) {
        val d = density()
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding((16 * d).toInt(), (13 * d).toInt(), (14 * d).toInt(), (13 * d).toInt())
            isClickable = true
            isFocusable = true
            setOnClickListener { onClick() }
        }
        if (iconRes != null) {
            // Crisp borderless icon next to the settings title (zero background)
            val icon = ImageView(this).apply {
                setImageResource(iconRes)
                setColorFilter(pal.textPrimary)
                alpha = 0.85f
                background = null
                layoutParams = LinearLayout.LayoutParams((20 * d).toInt(), (20 * d).toInt()).apply {
                    marginEnd = (13 * d).toInt()
                }
            }
            row.addView(icon)
        }
        val textCol = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
        }
        textCol.addView(TextView(this).apply {
            text = title
            textSize = 15.5f
            typeface = outfitTypeface
            setTextColor(pal.textPrimary)
        })
        if (!subtitle.isNullOrBlank()) {
            textCol.addView(TextView(this).apply {
                text = subtitle
                textSize = 12.5f
                typeface = outfitTypeface
                setTextColor(pal.textMuted)
            })
        }
        row.addView(textCol)
        if (valueLabel.isNotBlank()) {
            row.addView(TextView(this).apply {
                tag = "valTag"
                text = valueLabel
                textSize = 14.5f
                typeface = outfitTypeface
                setTextColor(pal.textMuted)
            })
        }
        row.addView(chevronView(pal))
        card.addView(row)
        if (!isLast) addDivider(card, sepCol, if (iconRes != null) 49f else 16f)
    }

    private fun addToggleRow(
        card: LinearLayout,
        title: String,
        subtitle: String?,
        checked: Boolean,
        pal: ThemePalette,
        sepCol: Int,
        isLast: Boolean,
        onToggle: (Boolean) -> Unit
    ) {
        val d = density()
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding((16 * d).toInt(), (11 * d).toInt(), (14 * d).toInt(), (11 * d).toInt())
        }
        val textCol = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f).apply {
                marginEnd = (10 * d).toInt()
            }
        }
        textCol.addView(TextView(this).apply {
            text = title
            textSize = 15.5f
            typeface = outfitTypeface
            setTextColor(pal.textPrimary)
        })
        if (!subtitle.isNullOrBlank()) {
            textCol.addView(TextView(this).apply {
                text = subtitle
                textSize = 12f
                typeface = outfitTypeface
                setTextColor(pal.textMuted)
            })
        }
        val sw = MaterialSwitch(this).apply {
            isChecked = checked
            val states = arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf())
            val trackCols = intArrayOf(Color.parseColor("#34C759"), if (pal.light) Color.parseColor("#D1D1D6") else Color.parseColor("#39393D"))
            trackTintList = ColorStateList(states, trackCols)
            thumbTintList = ColorStateList.valueOf(Color.WHITE)
            setOnCheckedChangeListener { _, b -> onToggle(b) }
        }
        row.addView(textCol)
        row.addView(sw)
        card.addView(row)
        if (!isLast) addDivider(card, sepCol)
    }

    private fun addChoiceRow(
        card: LinearLayout,
        title: String,
        selected: Boolean,
        pal: ThemePalette,
        sepCol: Int,
        isLast: Boolean,
        swatchColor: Int? = null,
        onClick: () -> Unit
    ) {
        val d = density()
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding((16 * d).toInt(), (13.5f * d).toInt(), (16 * d).toInt(), (13.5f * d).toInt())
            isClickable = true
            isFocusable = true
            setOnClickListener { onClick() }
        }
        if (swatchColor != null) {
            row.addView(View(this).apply {
                background = GradientDrawable().apply {
                    shape = GradientDrawable.OVAL
                    setColor(swatchColor)
                }
                layoutParams = LinearLayout.LayoutParams((16 * d).toInt(), (16 * d).toInt()).apply {
                    marginEnd = (12 * d).toInt()
                }
            })
        }
        row.addView(TextView(this).apply {
            text = title
            textSize = 15.5f
            typeface = outfitTypeface
            setTextColor(pal.textPrimary)
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
        })
        if (selected) {
            row.addView(TextView(this).apply {
                text = "✓"
                textSize = 17f
                setTypeface(typeface, Typeface.BOLD)
                setTextColor(pal.accentColor)
            })
        }
        card.addView(row)
        if (!isLast) addDivider(card, sepCol)
    }

    private fun addInfoRow(
        card: LinearLayout,
        title: String,
        subtitle: String,
        pal: ThemePalette,
        sepCol: Int,
        isLast: Boolean
    ) {
        val d = density()
        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding((16 * d).toInt(), (13 * d).toInt(), (16 * d).toInt(), (13 * d).toInt())
        }
        col.addView(TextView(this).apply {
            text = title
            textSize = 15f
            typeface = outfitTypeface
            setTextColor(pal.textPrimary)
        })
        col.addView(TextView(this).apply {
            text = subtitle
            textSize = 12.5f
            typeface = outfitTypeface
            setTextColor(pal.textMuted)
        })
        card.addView(col)
        if (!isLast) addDivider(card, sepCol)
    }
}
