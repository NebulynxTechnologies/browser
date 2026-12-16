package com.nebulynx.lynxion

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.res.ColorStateList
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Bundle
import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.View
import android.widget.*
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.res.ResourcesCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import com.google.android.material.materialswitch.MaterialSwitch
import com.nebulynx.lynxion.model.LynxionTheme
import com.nebulynx.lynxion.model.ThemePalette
import com.nebulynx.lynxion.storage.LynxionStorage
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors

class SettingsActivity : AppCompatActivity() {

    companion object {
        const val EXTRA_ROUTE = "route"
    }

    private lateinit var storage: LynxionStorage
    private lateinit var settingsRoot: LinearLayout
    private lateinit var settingsTopBar: LinearLayout
    private lateinit var btnSettingsBack: TextView
    private lateinit var tvNavTitle: TextView
    private lateinit var btnSettingsDone: TextView
    private lateinit var settingsScroll: ScrollView
    private lateinit var tvLargeTitle: TextView
    private lateinit var etSettingsSearch: EditText
    private lateinit var settingsListHost: LinearLayout

    private var currentRoute: String = "root"
    private var searchQuery: String = ""
    private val routeStack = ArrayDeque<String>()
    private val ioExecutor = Executors.newSingleThreadExecutor()

    private var outfitTypeface: Typeface? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        setContentView(R.layout.activity_settings)

        storage = LynxionStorage(applicationContext)
        outfitTypeface = ResourcesCompat.getFont(this, R.font.outfit)

        settingsRoot = findViewById(R.id.settingsRoot)
        settingsTopBar = findViewById(R.id.settingsTopBar)
        btnSettingsBack = findViewById(R.id.btnSettingsBack)
        tvNavTitle = findViewById(R.id.tvNavTitle)
        btnSettingsDone = findViewById(R.id.btnSettingsDone)
        settingsScroll = findViewById(R.id.settingsScroll)
        tvLargeTitle = findViewById(R.id.tvLargeTitle)
        etSettingsSearch = findViewById(R.id.etSettingsSearch)
        settingsListHost = findViewById(R.id.settingsListHost)

        ViewCompat.setOnApplyWindowInsetsListener(settingsRoot) { _, insets ->
            val sys = insets.getInsets(WindowInsetsCompat.Type.systemBars())
            settingsTopBar.setPadding(
                (12 * density()).toInt(),
                sys.top + (6 * density()).toInt(),
                (14 * density()).toInt(),
                (4 * density()).toInt()
            )
            settingsScroll.setPadding(0, 0, 0, sys.bottom)
            insets
        }

        val initialRoute = intent.getStringExtra(EXTRA_ROUTE)?.lowercase()?.ifBlank { "root" } ?: "root"
        if (initialRoute != "root") {
            routeStack.addLast("root")
        }
        currentRoute = initialRoute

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

    private fun iosPalette(): Triple<Int, Int, Int> {
        val light = isLightTheme()
        val canvas = if (light) Color.parseColor("#F2F2F7") else Color.parseColor("#000000")
        val cardBg = if (light) Color.parseColor("#FFFFFF") else Color.parseColor("#1C1C1E")
        val sep = if (light) Color.parseColor("#E5E5EA") else Color.parseColor("#38383A")
        return Triple(canvas, cardBg, sep)
    }

    private fun palette(): ThemePalette = LynxionTheme.palette(isLightTheme(), storage.settings)

    private fun pushRoute(route: String) {
        routeStack.addLast(currentRoute)
        currentRoute = route
        searchQuery = ""
        etSettingsSearch.setText("")
        settingsScroll.scrollTo(0, 0)
        render()
    }

    private fun navigateBack() {
        if (routeStack.isNotEmpty()) {
            currentRoute = routeStack.removeLast()
            settingsScroll.scrollTo(0, 0)
            render()
        } else {
            finish()
        }
    }

    private fun render() {
        val pal = palette()
        val (canvasBg, cardBg, sepCol) = iosPalette()
        val d = density()

        window.statusBarColor = canvasBg
        window.navigationBarColor = canvasBg
        WindowCompat.getInsetsController(window, settingsRoot).isAppearanceLightStatusBars = pal.light

        settingsRoot.setBackgroundColor(canvasBg)
        btnSettingsBack.setTextColor(pal.accentColor)
        btnSettingsDone.setTextColor(pal.accentColor)
        tvNavTitle.setTextColor(pal.textPrimary)
        tvLargeTitle.setTextColor(pal.textPrimary)

        val fieldBg = if (pal.light) Color.parseColor("#E3E3E8") else Color.parseColor("#1C1C1E")
        etSettingsSearch.background = GradientDrawable().apply {
            cornerRadius = 12f * d
            setColor(fieldBg)
        }
        etSettingsSearch.setTextColor(pal.textPrimary)
        etSettingsSearch.setHintTextColor(pal.textMuted)

        val isRoot = currentRoute == "root"
        btnSettingsBack.visibility = if (isRoot) View.GONE else View.VISIBLE
        tvLargeTitle.visibility = if (isRoot) View.VISIBLE else View.GONE
        etSettingsSearch.visibility = if (isRoot) View.VISIBLE else View.GONE
        tvNavTitle.text = if (isRoot) "" else routeTitle(currentRoute)

        settingsListHost.removeAllViews()

        if (isRoot && searchQuery.isNotEmpty()) {
            renderSearchResults(pal, cardBg, sepCol)
            return
        }

        when (currentRoute) {
            "root" -> renderRoot(pal, cardBg, sepCol)
            "appearance" -> renderAppearance(pal, cardBg, sepCol)
            "search" -> renderSearchEngine(pal, cardBg, sepCol)
            "privacy" -> renderPrivacy(pal, cardBg, sepCol)
            "shields" -> renderShields(pal, cardBg, sepCol)
            "profiles" -> renderProfiles(pal, cardBg, sepCol)
            "passwords" -> renderPasswords(pal, cardBg, sepCol)
            "addresses" -> renderAddresses(pal, cardBg, sepCol)
            "experiments" -> renderExperiments(pal, cardBg, sepCol)
            "about" -> renderAbout(pal, cardBg, sepCol)
        }
    }

    private fun routeTitle(r: String): String = when (r) {
        "appearance" -> "Appearance"
        "search" -> "Search Engine"
        "privacy" -> "Privacy & Security"
        "shields" -> "Shields & Adblock"
        "profiles" -> "Profiles"
        "passwords" -> "Passwords"
        "addresses" -> "Addresses"
        "experiments" -> "Experiments"
        "about" -> "About Lynxion"
        else -> "Settings"
    }

    private fun renderRoot(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        val d = density()
        val prof = storage.activeProfile()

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
        settingsListHost.addView(heroCard)

        // 2. General & Appearance group
        addSectionLabel("GENERAL", pal)
        val genCard = makeCard(cardBg, sepCol)
        addNavRow(genCard, "Appearance & Behavior", null, themeLabel(storage.settings.themeMode), pal, sepCol, isLast = false) {
            pushRoute("appearance")
        }
        addNavRow(genCard, "Search Engine", null, storage.settings.searchEngine, pal, sepCol, isLast = false) {
            pushRoute("search")
        }
        addToggleRow(genCard, "Auto-Minimize Bottom Bar", "Collapse to sleek URL bar while scrolling", storage.settings.compactDockOnScroll, pal, sepCol, isLast = true) {
            storage.settings.compactDockOnScroll = it
            storage.saveSettings()
        }
        settingsListHost.addView(genCard)

        // 3. Privacy, Shields & Vaults group
        addSectionLabel("PRIVACY & VAULTS", pal)
        val privCard = makeCard(cardBg, sepCol)
        addNavRow(privCard, "Privacy & Security", null, if (storage.settings.saveCookiesAndData) "Balanced" else "Strict", pal, sepCol, isLast = false) {
            pushRoute("privacy")
        }
        addNavRow(privCard, "Shields & Adblock", null, if (storage.settings.adblockEnabled) "${storage.blockedAdsTotal} Blocked" else "Paused", pal, sepCol, isLast = false) {
            pushRoute("shields")
        }
        addNavRow(privCard, "Passwords", null, "${storage.passwords.size}", pal, sepCol, isLast = false) {
            pushRoute("passwords")
        }
        addNavRow(privCard, "Addresses", null, "${storage.addresses.size}", pal, sepCol, isLast = true) {
            pushRoute("addresses")
        }
        settingsListHost.addView(privCard)

        // 4. Advanced & About group
        addSectionLabel("SYSTEM", pal)
        val sysCard = makeCard(cardBg, sepCol)
        addNavRow(sysCard, "Experiments", null, "${storage.settings.tabGridColumns}-Col Grid", pal, sepCol, isLast = false) {
            pushRoute("experiments")
        }
        addNavRow(sysCard, "About Nebulynx Lynxion", null, "v${LynxionTheme.VERSION}", pal, sepCol, isLast = true) {
            pushRoute("about")
        }
        settingsListHost.addView(sysCard)
    }

    private fun renderSearchResults(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("RESULTS", pal)
        val card = makeCard(cardBg, sepCol)
        val entries = listOf(
            Triple("Appearance & Behavior", "Theme, Accent Color, Home Button", "appearance"),
            Triple("Search Engine", storage.settings.searchEngine, "search"),
            Triple("Privacy & Security", "Cookies, HTTPS-Only, Fingerprinting", "privacy"),
            Triple("Shields & Adblock", "uBlock / Brave / Opera Blocker", "shields"),
            Triple("Profiles", storage.activeProfile().name, "profiles"),
            Triple("Passwords", "${storage.passwords.size} stored", "passwords"),
            Triple("Addresses", "${storage.addresses.size} stored", "addresses"),
            Triple("Experiments", "Tab Grid, Reader View, DRM, Media", "experiments"),
            Triple("About Nebulynx Lynxion", "Version ${LynxionTheme.VERSION} · ${LynxionTheme.STAGE_LABEL}", "about")
        ).filter { it.first.lowercase().contains(searchQuery) || it.second.lowercase().contains(searchQuery) }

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
                addNavRow(card, e.first, e.second, "", pal, sepCol, isLast = idx == entries.lastIndex) {
                    pushRoute(e.third)
                }
            }
        }
        settingsListHost.addView(card)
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
        settingsListHost.addView(themeCard)

        addSectionLabel("ACCENT COLOR", pal)
        val accCard = makeCard(cardBg, sepCol)
        val accents = listOf("blue" to "Blue", "violet" to "Violet", "emerald" to "Emerald", "amber" to "Amber", "rose" to "Rose")
        accents.forEachIndexed { i, (k, label) ->
            addChoiceRow(accCard, label, storage.settings.accentColor == k, pal, sepCol, i == accents.lastIndex) {
                storage.settings.accentColor = k
                storage.saveSettings()
                render()
            }
        }
        settingsListHost.addView(accCard)

        addSectionLabel("NAVIGATION & TINT", pal)
        val navCard = makeCard(cardBg, sepCol)
        addToggleRow(navCard, "Accent Tint", "Tint browser & settings surfaces with accent color", storage.settings.accentTint, pal, sepCol, isLast = false) {
            storage.settings.accentTint = it
            storage.saveSettings()
            render()
        }
        addToggleRow(navCard, "Auto-Minimize Bottom Dock", "Collapse URL bar on page scroll", storage.settings.compactDockOnScroll, pal, sepCol, isLast = false) {
            storage.settings.compactDockOnScroll = it
            storage.saveSettings()
        }
        addToggleRow(navCard, "Show New Tab Shortcuts", "Quick tiles on lynxion://newtab", storage.settings.showNtpShortcuts, pal, sepCol, isLast = true) {
            storage.settings.showNtpShortcuts = it
            storage.saveSettings()
        }
        settingsListHost.addView(navCard)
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
        settingsListHost.addView(card)
    }

    private fun renderPrivacy(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("DATA & COOKIES", pal)
        val c1 = makeCard(cardBg, sepCol)
        addToggleRow(c1, "Save Cookies & Site Data", "Keep sessions logged in by default", storage.settings.saveCookiesAndData, pal, sepCol, false) {
            storage.settings.saveCookiesAndData = it
            storage.saveSettings()
        }
        addToggleRow(c1, "Clear History & Caches on Exit", "Scrub history when closing Lynxion", storage.settings.clearOnExit, pal, sepCol, true) {
            storage.settings.clearOnExit = it
            storage.saveSettings()
        }
        settingsListHost.addView(c1)

        addSectionLabel("LIBREWOLF ANTI-TRACKING", pal)
        val c2 = makeCard(cardBg, sepCol)
        addToggleRow(c2, "HTTPS-Only Mode", "Upgrade HTTP requests to HTTPS", storage.settings.httpsOnlyMode, pal, sepCol, false) {
            storage.settings.httpsOnlyMode = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Strip Tracking Parameters", "Remove fbclid, gclid, utm_* params", storage.settings.stripTrackingParams, pal, sepCol, false) {
            storage.settings.stripTrackingParams = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Resist Fingerprinting", "Mask hardwareConcurrency, DNT & GPC", storage.settings.resistFingerprinting, pal, sepCol, false) {
            storage.settings.resistFingerprinting = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Block Ping & Beacons", "Drop navigator.sendBeacon tracking", storage.settings.blockPingAndBeacon, pal, sepCol, false) {
            storage.settings.blockPingAndBeacon = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Save Passwords (Keystore AES-GCM)", "Encrypt logins locally", storage.settings.savePasswords, pal, sepCol, false) {
            storage.settings.savePasswords = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Save Addresses (Keystore AES-GCM)", "Encrypt contact addresses locally", storage.settings.saveAddresses, pal, sepCol, true) {
            storage.settings.saveAddresses = it
            storage.saveSettings()
        }
        settingsListHost.addView(c2)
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
        addToggleRow(c1, "Tracker & CNAME Blocking", "Block analytics & telemetry endpoints", storage.settings.trackerAndCnameBlocking, pal, sepCol, true) {
            storage.settings.trackerAndCnameBlocking = it
            storage.saveSettings()
        }
        settingsListHost.addView(c1)

        addSectionLabel("BLOCKING LEVEL", pal)
        val c2 = makeCard(cardBg, sepCol)
        addChoiceRow(c2, "Standard", storage.settings.adblockLevel == "standard", pal, sepCol, false) {
            storage.settings.adblockLevel = "standard"
            storage.saveSettings()
            render()
        }
        addChoiceRow(c2, "Aggressive", storage.settings.adblockLevel == "aggressive", pal, sepCol, true) {
            storage.settings.adblockLevel = "aggressive"
            storage.saveSettings()
            render()
        }
        settingsListHost.addView(c2)
    }

    private fun renderProfiles(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("PROFILES", pal)
        val c1 = makeCard(cardBg, sepCol)
        storage.profiles.forEachIndexed { idx, prof ->
            addChoiceRow(c1, prof.name, prof.id == storage.activeProfileId, pal, sepCol, idx == storage.profiles.lastIndex) {
                storage.switchProfile(prof.id)
                render()
            }
        }
        settingsListHost.addView(c1)

        addSectionLabel("NEW PROFILE", pal)
        val c2 = makeCard(cardBg, sepCol)
        addNavRow(c2, "Create Profile", null, "+", pal, sepCol, true) {
            val input = EditText(this).apply { hint = "Profile name" }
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
        settingsListHost.addView(c2)
    }

    private fun renderPasswords(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("SAVED LOGINS (KEYSTORE AES-GCM)", pal)
        val c1 = makeCard(cardBg, sepCol)
        if (storage.passwords.isEmpty()) {
            addInfoRow(c1, "No saved passwords", "Logins submitted in Gecko will be stored encrypted here.", pal, sepCol, true)
        } else {
            storage.passwords.forEachIndexed { idx, p ->
                addNavRow(c1, p.origin, p.username, "Tap", pal, sepCol, idx == storage.passwords.lastIndex) {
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
        settingsListHost.addView(c1)
    }

    private fun renderAddresses(pal: ThemePalette, cardBg: Int, sepCol: Int) {
        addSectionLabel("SAVED ADDRESSES (KEYSTORE AES-GCM)", pal)
        val c1 = makeCard(cardBg, sepCol)
        if (storage.addresses.isEmpty()) {
            addInfoRow(c1, "No saved addresses", "Tap Add Address below to save one encrypted.", pal, sepCol, false)
        } else {
            storage.addresses.forEachIndexed { idx, a ->
                addNavRow(c1, a.fullName, "${a.street}, ${a.cityStateZip}", "Delete", pal, sepCol, false) {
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
            box.addView(n); box.addView(st); box.addView(csz)
            AlertDialog.Builder(this)
                .setTitle("New Encrypted Address")
                .setView(box)
                .setPositiveButton("Save") { _, _ ->
                    storage.saveAddress(n.text.toString(), st.text.toString(), csz.text.toString(), "", "")
                    render()
                }
                .setNegativeButton("Cancel", null)
                .show()
        }
        settingsListHost.addView(c1)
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
        settingsListHost.addView(c1)

        addSectionLabel("FEATURE FLAGS", pal)
        val c2 = makeCard(cardBg, sepCol)
        addToggleRow(c2, "Reader View Mode", "Enable distraction-free Reader View from Menu", storage.settings.readerViewExperiment, pal, sepCol, false) {
            storage.settings.readerViewExperiment = it
            storage.saveSettings()
        }
        addToggleRow(c2, "DRM Support (EME / Widevine)", "Enable protected DRM playback in GeckoView", storage.settings.drmSupport, pal, sepCol, false) {
            storage.settings.drmSupport = it
            storage.saveSettings()
        }
        addToggleRow(c2, "Desktop Mode Default", "Load desktop sites by default on new tabs", storage.settings.desktopModeDefault, pal, sepCol, true) {
            storage.settings.desktopModeDefault = it
            storage.saveSettings()
        }
        settingsListHost.addView(c2)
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
        settingsListHost.addView(hero)

        addSectionLabel("UPDATES", pal)
        val updCard = makeCard(cardBg, sepCol)
        val statusHolder = arrayOf<TextView?>(null)
        addNavRow(updCard, "Check for GitHub Releases", "github.com/NebulynxTechnologies/browser", "Check", pal, sepCol, true) {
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
        settingsListHost.addView(updCard)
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
        settingsListHost.addView(tv)
    }

    private fun makeCard(cardBg: Int, sepCol: Int): LinearLayout {
        val d = density()
        return LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = GradientDrawable().apply {
                cornerRadius = 16f * d
                setColor(cardBg)
                setStroke((0.5f * d).toInt(), sepCol)
            }
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            )
        }
    }

    private fun addDivider(card: LinearLayout, sepCol: Int) {
        val d = density()
        card.addView(View(this).apply {
            setBackgroundColor(sepCol)
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (0.7f * d).toInt().coerceAtLeast(1)).apply {
                marginStart = (16 * d).toInt()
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
        if (!isLast) addDivider(card, sepCol)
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
