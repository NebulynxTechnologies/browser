package com.nebulynx.lynxion

import android.app.DownloadManager
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.os.Bundle
import android.os.Environment
import android.text.Editable
import android.text.TextWatcher
import android.transition.TransitionManager
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputMethodManager
import android.widget.*
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AppCompatActivity
import androidx.constraintlayout.widget.ConstraintLayout
import androidx.core.app.ActivityOptionsCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import androidx.window.layout.WindowInfoTracker
import androidx.window.layout.WindowLayoutInfo
import com.nebulynx.lynxion.model.*
import com.nebulynx.lynxion.pages.LynxionPages
import com.nebulynx.lynxion.storage.LynxionStorage
import com.nebulynx.lynxion.ui.DeviceLayout
import com.nebulynx.lynxion.ui.LiquidGlass
import com.nebulynx.lynxion.ui.PopupsAndSheets
import com.nebulynx.lynxion.ui.SuggestionsAdapter
import com.nebulynx.lynxion.ui.TabGridAdapter
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject
import org.mozilla.geckoview.*
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors

class MainActivity : AppCompatActivity() {

    companion object {
        private var sharedRuntime: GeckoRuntime? = null
        private var builtInExtension: WebExtension? = null
    }

    private lateinit var storage: LynxionStorage
    private lateinit var runtime: GeckoRuntime

    private lateinit var rootContainer: ViewGroup
    private lateinit var statusBarScrim: View
    private lateinit var pageProgress: ProgressBar
    private lateinit var geckoView: GeckoView
    private lateinit var tabGridOverlay: LinearLayout
    private lateinit var tabGridHeader: LinearLayout
    private lateinit var tabGridLogo: ImageView
    private lateinit var tabGridTitle: TextView
    private lateinit var btnNewPrivateTab: TextView
    private lateinit var btnNewTabGrid: TextView
    private lateinit var btnCloseGrid: TextView
    private lateinit var tabGridRecycler: RecyclerView

    private lateinit var suggestionsList: RecyclerView
    private lateinit var findInPageBar: LinearLayout
    private lateinit var findInput: EditText
    private lateinit var findPrevBtn: TextView
    private lateinit var findNextBtn: TextView
    private lateinit var findCloseBtn: TextView

    private lateinit var bottomBarHost: LinearLayout
    private lateinit var bottomBarDivider: View
    private lateinit var floatingBottomDock: LinearLayout
    private lateinit var omniboxPill: LinearLayout
    private lateinit var btnShields: ImageView
    private lateinit var btnHome: ImageView
    private lateinit var omniboxEdit: EditText
    private lateinit var btnTabGridWrap: FrameLayout
    private lateinit var btnTabGridIcon: ImageView
    private lateinit var btnMenuWrap: FrameLayout
    private lateinit var btnMenuIcon: ImageView

    private val tabs = mutableListOf<TabRecord>()
    private var activeTabId: Long = 0L
    private var nextTabSeq: Long = 1L
    private var tabGridOpen = false
    private var isDockCompact = false
    private var lastScrollY = 0
    private var lastDockToggleMs = 0L

    private lateinit var tabGridAdapter: TabGridAdapter
    private lateinit var suggestionsAdapter: SuggestionsAdapter
    private val ioExecutor = Executors.newSingleThreadExecutor()
    private var latestLayoutInfo: WindowLayoutInfo? = null

    private val messageDelegate = object : WebExtension.MessageDelegate {
        override fun onMessage(
            nativeApp: String,
            message: Any,
            sender: WebExtension.MessageSender
        ): GeckoResult<Any>? {
            val json = message as? JSONObject ?: return GeckoResult.fromValue(JSONObject())
            val type = json.optString("type")
            return when (type) {
                "getShieldsConfig" -> GeckoResult.fromValue(buildShieldsConfigJson())
                "adblockHit" -> {
                    runOnUiThread {
                        storage.incrementBlockedAds(1L)
                        activeTab()?.let { t ->
                            t.blockedCount++
                            if (t.id == activeTabId) updateToolbarState()
                        }
                    }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "capturePassword" -> {
                    val orig = json.optString("origin")
                    val user = json.optString("username")
                    val pw = json.optString("password")
                    runOnUiThread { storage.savePassword(orig, user, pw) }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "navigate" -> {
                    val u = json.optString("url")
                    runOnUiThread { activeTab()?.let { loadIntoTab(it, storage.resolveOmniboxInput(u)) } }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "updateSettings" -> {
                    val patch = json.optJSONObject("patch")
                    runOnUiThread {
                        if (patch != null) {
                            storage.applySettingsPatch(patch)
                            applyRuntimePreferences()
                            applyTheme()
                            updateToolbarState()
                        }
                    }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "clearHistory" -> {
                    runOnUiThread { storage.clearHistory() }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "removeBookmark" -> {
                    val u = json.optString("url")
                    runOnUiThread { storage.removeBookmark(u) }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "clearDownloads" -> {
                    runOnUiThread { storage.clearDownloads() }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "mediaPlayerCmd" -> {
                    val action = json.optString("action")
                    runOnUiThread {
                        if (action == "openPopup") {
                            openMediaPlayerForActiveTab()
                        } else {
                            dispatchMediaActionToActiveTab(action)
                        }
                    }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "checkForUpdates" -> {
                    val res = GeckoResult<Any>()
                    ioExecutor.execute { res.complete(checkGitHubReleaseJson()) }
                    res
                }
                else -> GeckoResult.fromValue(JSONObject())
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        setContentView(R.layout.activity_main)

        storage = LynxionStorage(applicationContext)
        bindViews()
        setupEdgeToEdgeInsets()
        initGeckoRuntime()
        setupLists()
        setupListeners()
        applyTheme()
        applyResponsiveLayout()

        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                WindowInfoTracker.getOrCreate(this@MainActivity)
                    .windowLayoutInfo(this@MainActivity)
                    .collect { info ->
                        latestLayoutInfo = info
                        applyResponsiveLayout()
                    }
            }
        }

        val initialUrl = extractIntentUrl(intent)
        if (initialUrl != null) {
            createNewTab(storage.resolveOmniboxInput(initialUrl), isPrivate = false, select = true)
        } else if (storage.settings.restoreSessionOnStartup) {
            val saved = storage.loadSavedSessionUrls()
            if (saved.isNotEmpty()) {
                saved.forEachIndexed { idx, u ->
                    createNewTab(u, isPrivate = false, select = idx == saved.lastIndex)
                }
            } else {
                createNewTab("lynxion://newtab", isPrivate = false, select = true)
            }
        } else {
            createNewTab("lynxion://newtab", isPrivate = false, select = true)
        }
    }

    override fun onResume() {
        super.onResume()
        storage = LynxionStorage(applicationContext)
        val clearMask = storage.consumeClearDataMask()
        if (clearMask != 0L) {
            runtime.storageController.clearData(clearMask)
        }
        applyRuntimePreferences()
        applyTheme()
        applyResponsiveLayout()
        updateToolbarState()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        applyTheme()
        applyResponsiveLayout()
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent?): Boolean {
        val ev = event ?: return super.onKeyDown(keyCode, event)
        if (ev.isCtrlPressed) {
            when (keyCode) {
                KeyEvent.KEYCODE_T -> { createNewTab("lynxion://newtab", isPrivate = false, select = true); return true }
                KeyEvent.KEYCODE_N -> if (ev.isShiftPressed) { createNewTab("lynxion://newtab", isPrivate = true, select = true); return true }
                KeyEvent.KEYCODE_W -> { closeTab(activeTabId); return true }
                KeyEvent.KEYCODE_L -> { focusOmnibox(); return true }
                KeyEvent.KEYCODE_K -> { openCommandPalette(); return true }
                KeyEvent.KEYCODE_F -> { findInPageBar.visibility = View.VISIBLE; findInput.requestFocus(); return true }
                KeyEvent.KEYCODE_R -> { activeTab()?.let { if (it.url.startsWith("lynxion://")) loadIntoTab(it, it.url) else it.session.reload() }; return true }
                KeyEvent.KEYCODE_J -> { openNativeDownloads(); return true }
                KeyEvent.KEYCODE_O -> if (ev.isShiftPressed) { openNativeBookmarks(); return true }
                KeyEvent.KEYCODE_H -> { activeTab()?.let { loadIntoTab(it, "lynxion://history") }; return true }
                KeyEvent.KEYCODE_COMMA -> { openNativeSettings("root"); return true }
            }
        }
        if (ev.isAltPressed) {
            when (keyCode) {
                KeyEvent.KEYCODE_D -> { focusOmnibox(); return true }
                KeyEvent.KEYCODE_DPAD_LEFT -> { activeTab()?.session?.goBack(); return true }
                KeyEvent.KEYCODE_DPAD_RIGHT -> { activeTab()?.session?.goForward(); return true }
            }
        }
        if (keyCode == KeyEvent.KEYCODE_F5) {
            activeTab()?.let { if (it.url.startsWith("lynxion://")) loadIntoTab(it, it.url) else it.session.reload() }
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    private fun focusOmnibox() {
        setTabGridVisible(false)
        setDockCompact(false)
        omniboxEdit.requestFocus()
        val imm = getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager
        imm.showSoftInput(omniboxEdit, InputMethodManager.SHOW_IMPLICIT)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        val u = extractIntentUrl(intent) ?: return
        createNewTab(storage.resolveOmniboxInput(u), isPrivate = false, select = true)
    }

    override fun onDestroy() {
        if (storage.settings.clearOnExit) {
            storage.clearHistory()
            runtime.storageController.clearData(StorageController.ClearFlags.ALL_CACHES)
        }
        super.onDestroy()
    }

    private fun extractIntentUrl(i: Intent?): String? {
        if (i?.action == Intent.ACTION_VIEW) {
            return i.dataString
        }
        return null
    }

    private fun bindViews() {
        rootContainer = findViewById(R.id.rootContainer)
        statusBarScrim = findViewById(R.id.statusBarScrim)
        pageProgress = findViewById(R.id.pageProgress)
        geckoView = findViewById(R.id.geckoView)
        tabGridOverlay = findViewById(R.id.tabGridOverlay)
        tabGridHeader = findViewById(R.id.tabGridHeader)
        tabGridLogo = findViewById(R.id.tabGridLogo)
        tabGridTitle = findViewById(R.id.tabGridTitle)
        btnNewPrivateTab = findViewById(R.id.btnNewPrivateTab)
        btnNewTabGrid = findViewById(R.id.btnNewTabGrid)
        btnCloseGrid = findViewById(R.id.btnCloseGrid)
        tabGridRecycler = findViewById(R.id.tabGridRecycler)

        suggestionsList = findViewById(R.id.suggestionsList)
        findInPageBar = findViewById(R.id.findInPageBar)
        findInput = findViewById(R.id.findInput)
        findPrevBtn = findViewById(R.id.findPrevBtn)
        findNextBtn = findViewById(R.id.findNextBtn)
        findCloseBtn = findViewById(R.id.findCloseBtn)

        bottomBarHost = findViewById(R.id.bottomBarHost)
        bottomBarDivider = findViewById(R.id.bottomBarDivider)
        floatingBottomDock = findViewById(R.id.floatingBottomDock)
        omniboxPill = findViewById(R.id.omniboxPill)
        btnShields = findViewById(R.id.btnShields)
        btnHome = findViewById(R.id.btnHome)
        omniboxEdit = findViewById(R.id.omniboxEdit)
        btnTabGridWrap = findViewById(R.id.btnTabGridWrap)
        btnTabGridIcon = findViewById(R.id.btnTabGridIcon)
        btnMenuWrap = findViewById(R.id.btnMenuWrap)
        btnMenuIcon = findViewById(R.id.btnMenuIcon)
    }

    private fun setupEdgeToEdgeInsets() {
        val density = resources.displayMetrics.density
        ViewCompat.setOnApplyWindowInsetsListener(rootContainer) { _, insets ->
            val sys = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            val ime = insets.getInsets(WindowInsetsCompat.Type.ime())
            val topH = sys.top
            val bottomPad = maxOf(sys.bottom, ime.bottom)

            statusBarScrim.layoutParams = statusBarScrim.layoutParams.apply {
                height = topH
            }

            bottomBarHost.setPadding(sys.left, 0, sys.right, bottomPad)
            bottomBarHost.gravity = Gravity.CENTER_HORIZONTAL

            tabGridHeader.setPadding(
                (16 * density).toInt() + sys.left,
                (10 * density).toInt(),
                (14 * density).toInt() + sys.right,
                (6 * density).toInt()
            )
            tabGridHeader.layoutParams = tabGridHeader.layoutParams.apply {
                height = ViewGroup.LayoutParams.WRAP_CONTENT
            }

            insets
        }
    }

    private fun applyResponsiveLayout() {
        val d = resources.displayMetrics.density
        val dev = DeviceLayout.measure(this, latestLayoutInfo)
        val maxW = dev.dockMaxWidthPx(d)
        val dockTargetW = if (maxW == Int.MAX_VALUE) ViewGroup.LayoutParams.MATCH_PARENT else minOf(maxW, dev.widthPx - (24 * d).toInt())

        floatingBottomDock.layoutParams = (floatingBottomDock.layoutParams as LinearLayout.LayoutParams).apply {
            width = dockTargetW
            gravity = Gravity.CENTER_HORIZONTAL
            val vMargin = ((if (dev.isPhoneLandscape) 4f else 8f) * d).toInt()
            topMargin = vMargin
            bottomMargin = vMargin
        }

        val barMaxW = (620f * d).toInt()
        (suggestionsList.layoutParams as? ConstraintLayout.LayoutParams)?.let { lp ->
            lp.matchConstraintMaxWidth = barMaxW
            suggestionsList.layoutParams = lp
        }
        (findInPageBar.layoutParams as? ConstraintLayout.LayoutParams)?.let { lp ->
            lp.matchConstraintMaxWidth = barMaxW
            findInPageBar.layoutParams = lp
        }

        val cols = dev.tabColumns(storage.settings.tabGridColumns)
        (tabGridRecycler.layoutManager as? GridLayoutManager)?.spanCount = cols
        if (::tabGridAdapter.isInitialized) {
            tabGridAdapter.updateState(activeTabId, currentPalette(), storage.settings.liquidGlass, dev.tabCardHeightPx(d))
        }
    }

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

    private fun currentPalette(): ThemePalette = LynxionTheme.palette(isLightTheme(), storage.settings)

    private fun initGeckoRuntime() {
        if (sharedRuntime == null) {
            val s = storage.settings
            val cb = ContentBlocking.Settings.Builder()
                .antiTracking(
                    if (s.adblockEnabled && s.trackerAndCnameBlocking) ContentBlocking.AntiTracking.STRICT
                    else ContentBlocking.AntiTracking.DEFAULT
                )
                .cookieBehavior(
                    when (s.cookiePolicy) {
                        "allow_all" -> ContentBlocking.CookieBehavior.ACCEPT_ALL
                        "block_all" -> ContentBlocking.CookieBehavior.ACCEPT_NONE
                        else -> ContentBlocking.CookieBehavior.ACCEPT_NON_TRACKERS
                    }
                )
                .enhancedTrackingProtectionLevel(
                    if (s.adblockLevel == "aggressive") ContentBlocking.EtpLevel.STRICT
                    else ContentBlocking.EtpLevel.DEFAULT
                )
                .build()

            val rtSettings = GeckoRuntimeSettings.Builder()
                .contentBlocking(cb)
                .preferredColorScheme(
                    when (s.themeMode.lowercase()) {
                        "light" -> GeckoRuntimeSettings.COLOR_SCHEME_LIGHT
                        "dark" -> GeckoRuntimeSettings.COLOR_SCHEME_DARK
                        else -> GeckoRuntimeSettings.COLOR_SCHEME_SYSTEM
                    }
                )
                .javaScriptEnabled(s.javascriptEnabled)
                .consoleOutput(false)
                .build()

            sharedRuntime = GeckoRuntime.create(applicationContext, rtSettings)
        }
        runtime = sharedRuntime!!

        if (builtInExtension == null) {
            runtime.webExtensionController.ensureBuiltIn(
                "resource://android/assets/lynxion_shields/",
                "lynxion-shields@nebulynx.com"
            ).accept({ ext ->
                if (ext != null) {
                    builtInExtension = ext
                    ext.setMessageDelegate(messageDelegate, "lynxionBridge")
                    runOnUiThread {
                        for (t in tabs) {
                            t.session.webExtensionController.setMessageDelegate(ext, messageDelegate, "lynxionBridge")
                        }
                    }
                }
            }, { err -> err?.printStackTrace() })
        } else {
            builtInExtension?.setMessageDelegate(messageDelegate, "lynxionBridge")
        }
    }

    private fun applyRuntimePreferences() {
        val s = storage.settings
        runtime.settings.javaScriptEnabled = s.javascriptEnabled
        runtime.settings.remoteDebuggingEnabled = s.remoteDebugging
        runtime.settings.locales = arrayOf(s.preferredLanguage)
        runtime.settings.preferredColorScheme = when (s.themeMode.lowercase()) {
            "light" -> GeckoRuntimeSettings.COLOR_SCHEME_LIGHT
            "dark" -> GeckoRuntimeSettings.COLOR_SCHEME_DARK
            else -> GeckoRuntimeSettings.COLOR_SCHEME_SYSTEM
        }
        runtime.settings.contentBlocking.setEnhancedTrackingProtectionLevel(
            if (s.adblockLevel == "aggressive") ContentBlocking.EtpLevel.STRICT
            else ContentBlocking.EtpLevel.DEFAULT
        )
    }

    private fun setupLists() {
        val pal = currentPalette()
        tabGridAdapter = TabGridAdapter(
            tabs = tabs,
            activeTabId = activeTabId,
            palette = pal,
            onSelect = { tab ->
                switchToTab(tab.id)
                setTabGridVisible(false)
            },
            onClose = { tab -> closeTab(tab.id) }
        )
        tabGridRecycler.layoutManager = GridLayoutManager(this, storage.settings.tabGridColumns)
        tabGridRecycler.adapter = tabGridAdapter

        suggestionsAdapter = SuggestionsAdapter(mutableListOf(), pal) { rec ->
            omniboxEdit.clearFocus()
            hideKeyboard()
            suggestionsList.visibility = View.GONE
            activeTab()?.let { loadIntoTab(it, rec.url) }
        }
        suggestionsList.layoutManager = LinearLayoutManager(this)
        suggestionsList.adapter = suggestionsAdapter
    }

    private fun setupListeners() {
        omniboxEdit.setOnFocusChangeListener { _, hasFocus ->
            val tab = activeTab() ?: return@setOnFocusChangeListener
            if (hasFocus) {
                setDockCompact(false)
                omniboxEdit.gravity = Gravity.CENTER_VERTICAL or Gravity.START
                val raw = if (tab.url == "lynxion://newtab") "" else tab.url
                omniboxEdit.setText(raw)
                omniboxEdit.selectAll()
                refreshSuggestions(raw)
            } else {
                omniboxEdit.gravity = Gravity.CENTER
                suggestionsList.visibility = View.GONE
                omniboxEdit.setText(storage.formatOmniboxLabel(tab.url))
            }
        }

        omniboxEdit.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                if (omniboxEdit.hasFocus()) refreshSuggestions(s?.toString() ?: "")
            }
            override fun afterTextChanged(s: Editable?) {}
        })

        omniboxEdit.setOnEditorActionListener { _, actionId, _ ->
            if (actionId == EditorInfo.IME_ACTION_GO || actionId == EditorInfo.IME_ACTION_DONE || actionId == EditorInfo.IME_ACTION_SEARCH) {
                val input = omniboxEdit.text.toString()
                omniboxEdit.clearFocus()
                hideKeyboard()
                suggestionsList.visibility = View.GONE
                activeTab()?.let { loadIntoTab(it, storage.resolveOmniboxInput(input)) }
                true
            } else false
        }

        btnShields.setOnClickListener {
            val tab = activeTab() ?: return@setOnClickListener
            val host = if (tab.url.startsWith("http")) Uri.parse(tab.url).host ?: tab.url else "lynxion"
            PopupsAndSheets.showShieldsPopup(
                context = this,
                palette = currentPalette(),
                host = host,
                tabBlocked = tab.blockedCount,
                storage = storage,
                onChanged = {
                    applyRuntimePreferences()
                    updateToolbarState()
                },
                onReloadActive = {
                    if (tab.url.startsWith("lynxion://")) loadIntoTab(tab, tab.url)
                    else tab.session.reload()
                },
                onOpenFullShields = { openNativeSettings("shields") }
            )
        }

        btnHome.setOnClickListener {
            activeTab()?.let { loadIntoTab(it, "lynxion://newtab") }
        }

        btnTabGridWrap.setOnClickListener { setTabGridVisible(!tabGridOpen) }

        btnNewTabGrid.setOnClickListener {
            setTabGridVisible(false)
            createNewTab("lynxion://newtab", isPrivate = false, select = true)
        }
        btnNewPrivateTab.setOnClickListener {
            setTabGridVisible(false)
            createNewTab("lynxion://newtab", isPrivate = true, select = true)
        }
        btnCloseGrid.setOnClickListener { setTabGridVisible(false) }

        btnMenuWrap.setOnClickListener {
            val tab = activeTab() ?: return@setOnClickListener
            if (isDockCompact) setDockCompact(false)
            PopupsAndSheets.showHamburgerMenu(
                context = this,
                palette = currentPalette(),
                tab = tab,
                storage = storage,
                isBookmarked = storage.isBookmarked(tab.url)
            ) { cmd ->
                when {
                    cmd == "back" -> tab.session.goBack()
                    cmd == "forward" -> tab.session.goForward()
                    cmd == "reload" -> {
                        if (tab.url.startsWith("lynxion://")) loadIntoTab(tab, tab.url)
                        else tab.session.reload()
                    }
                    cmd == "bookmark" -> {
                        val added = storage.toggleBookmark(tab.title, tab.url)
                        Toast.makeText(this, if (added) "Bookmarked" else "Bookmark removed", Toast.LENGTH_SHORT).show()
                    }
                    cmd == "newTab" -> createNewTab("lynxion://newtab", isPrivate = false, select = true)
                    cmd == "newPrivateTab" -> createNewTab("lynxion://newtab", isPrivate = true, select = true)
                    cmd == "commandPalette" -> openCommandPalette()
                    cmd == "mediaPlayer" -> openMediaPlayerForActiveTab()
                    cmd == "mediaDownloader" -> PopupsAndSheets.showMediaDownloaderSheet(
                        this, currentPalette(), tab.url, storage.settings.liquidGlass
                    ) { dlUrl -> startAndroidDownload(dlUrl) }
                    cmd == "share" -> {
                        val si = Intent(Intent.ACTION_SEND).apply {
                            type = "text/plain"
                            putExtra(Intent.EXTRA_SUBJECT, tab.title)
                            putExtra(Intent.EXTRA_TEXT, tab.url)
                        }
                        startActivity(Intent.createChooser(si, "Share Page"))
                    }
                    cmd == "readerView" -> tab.session.load(
                        GeckoSession.Loader().uri("javascript:void(window.__lynxionToggleReaderView&&window.__lynxionToggleReaderView())")
                    )
                    cmd == "findInPage" -> {
                        findInPageBar.visibility = View.VISIBLE
                        findInput.requestFocus()
                    }
                    cmd == "toggleDesktop" -> {
                        tab.desktopMode = !tab.desktopMode
                        tab.session.settings.userAgentMode = if (tab.desktopMode) GeckoSessionSettings.USER_AGENT_MODE_DESKTOP else GeckoSessionSettings.USER_AGENT_MODE_MOBILE
                        tab.session.reload()
                    }
                    cmd == "bookmarks" -> openNativeBookmarks()
                    cmd == "downloads" -> openNativeDownloads()
                    cmd == "settings" -> openNativeSettings("root")
                    cmd.startsWith("url:") -> loadIntoTab(tab, cmd.removePrefix("url:"))
                }
            }
        }

        findInput.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                val q = s?.toString() ?: ""
                if (q.isNotEmpty()) activeTab()?.session?.finder?.find(q, 0)
                else activeTab()?.session?.finder?.clear()
            }
            override fun afterTextChanged(s: Editable?) {}
        })
        findNextBtn.setOnClickListener {
            val q = findInput.text.toString()
            if (q.isNotEmpty()) activeTab()?.session?.finder?.find(q, 0)
        }
        findPrevBtn.setOnClickListener {
            val q = findInput.text.toString()
            if (q.isNotEmpty()) activeTab()?.session?.finder?.find(q, GeckoSession.FINDER_FIND_BACKWARDS)
        }
        findCloseBtn.setOnClickListener {
            findInPageBar.visibility = View.GONE
            activeTab()?.session?.finder?.clear()
            hideKeyboard()
        }

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                when {
                    suggestionsList.visibility == View.VISIBLE -> {
                        suggestionsList.visibility = View.GONE
                        omniboxEdit.clearFocus()
                    }
                    findInPageBar.visibility == View.VISIBLE -> {
                        findInPageBar.visibility = View.GONE
                        activeTab()?.session?.finder?.clear()
                    }
                    tabGridOpen -> setTabGridVisible(false)
                    activeTab()?.canGoBack == true -> activeTab()?.session?.goBack()
                    else -> {
                        isEnabled = false
                        onBackPressedDispatcher.onBackPressed()
                    }
                }
            }
        })
    }

    private fun openNativeSettings(route: String) {
        val intent = Intent(this, SettingsActivity::class.java)
        intent.putExtra(SettingsActivity.EXTRA_ROUTE, route)
        val opts = ActivityOptionsCompat.makeCustomAnimation(
            this,
            R.anim.page_enter_up,
            R.anim.page_bg_pause
        )
        startActivity(intent, opts.toBundle())
    }

    private fun openNativeDownloads() {
        val intent = Intent(this, DownloadsActivity::class.java)
        val opts = ActivityOptionsCompat.makeCustomAnimation(
            this,
            R.anim.page_enter_up,
            R.anim.page_bg_pause
        )
        startActivity(intent, opts.toBundle())
    }

    private fun openNativeBookmarks() {
        val tab = activeTab()
        val intent = Intent(this, BookmarksActivity::class.java).apply {
            if (tab != null) {
                putExtra(BookmarksActivity.EXTRA_CURRENT_TITLE, tab.title)
                putExtra(BookmarksActivity.EXTRA_CURRENT_URL, tab.url)
            }
        }
        val opts = ActivityOptionsCompat.makeCustomAnimation(
            this,
            R.anim.page_enter_up,
            R.anim.page_bg_pause
        )
        startActivity(intent, opts.toBundle())
    }

    private fun refreshSuggestions(query: String) {
        val list = storage.omniboxSuggestions(query)
        if (list.isEmpty()) {
            suggestionsList.visibility = View.GONE
        } else {
            suggestionsAdapter.update(list, currentPalette())
            suggestionsList.visibility = View.VISIBLE
        }
    }

    private fun activeTab(): TabRecord? = tabs.firstOrNull { it.id == activeTabId }

    private fun createNewTab(initialUrl: String, isPrivate: Boolean, select: Boolean): TabRecord {
        val sessSettings = GeckoSessionSettings.Builder()
            .usePrivateMode(isPrivate)
            .userAgentMode(
                if (storage.settings.desktopModeDefault) GeckoSessionSettings.USER_AGENT_MODE_DESKTOP
                else GeckoSessionSettings.USER_AGENT_MODE_MOBILE
            )
            .build()
        val session = GeckoSession(sessSettings)
        val tab = TabRecord(
            id = nextTabSeq++,
            session = session,
            isPrivate = isPrivate,
            desktopMode = storage.settings.desktopModeDefault
        )
        wireSessionDelegates(tab)
        session.open(runtime)
        builtInExtension?.let { ext ->
            session.webExtensionController.setMessageDelegate(ext, messageDelegate, "lynxionBridge")
        }
        tabs.add(tab)
        if (select) switchToTab(tab.id)
        loadIntoTab(tab, initialUrl)
        updateToolbarState()
        return tab
    }

    private fun wireSessionDelegates(tab: TabRecord) {
        tab.session.navigationDelegate = object : GeckoSession.NavigationDelegate {
            override fun onLocationChange(
                session: GeckoSession,
                url: String?,
                perms: MutableList<GeckoSession.PermissionDelegate.ContentPermission>,
                hasUserGesture: Boolean
            ) {
                val u = url ?: return
                if (!u.startsWith("data:")) tab.url = u
                if (tab.id == activeTabId && !omniboxEdit.hasFocus()) updateToolbarState()
            }

            override fun onCanGoBack(session: GeckoSession, canGoBack: Boolean) {
                tab.canGoBack = canGoBack
            }

            override fun onCanGoForward(session: GeckoSession, canGoForward: Boolean) {
                tab.canGoForward = canGoForward
            }

            override fun onLoadRequest(session: GeckoSession, request: GeckoSession.NavigationDelegate.LoadRequest): GeckoResult<AllowOrDeny>? {
                val u = request.uri
                if (u.startsWith("lynxion://", ignoreCase = true)) {
                    runOnUiThread { loadIntoTab(tab, u) }
                    return GeckoResult.deny()
                }
                if (storage.settings.httpsOnlyMode && u.startsWith("http://")) {
                    val upgraded = "https://" + u.substring(7)
                    runOnUiThread { loadIntoTab(tab, upgraded) }
                    return GeckoResult.deny()
                }
                return GeckoResult.allow()
            }

            override fun onLoadError(session: GeckoSession, uri: String?, error: WebRequestError): GeckoResult<String>? {
                val html = LynxionPages.buildErrorHtml(
                    this@MainActivity, isCrash = false, url = uri ?: tab.url,
                    detail = "ERR_${error.code}", light = isLightTheme()
                )
                return GeckoResult.fromValue("data:text/html;charset=utf-8," + Uri.encode(html))
            }

            override fun onNewSession(session: GeckoSession, uri: String): GeckoResult<GeckoSession>? {
                if (storage.settings.popupAndRedirectBlocking && storage.settings.adblockEnabled) {
                    val low = uri.lowercase()
                    if (low.contains("doubleclick") || low.contains("popads") || low.contains("propellerads")) {
                        tab.blockedCount++
                        storage.incrementBlockedAds(1L)
                        runOnUiThread { updateToolbarState() }
                        return GeckoResult.fromValue(null)
                    }
                }
                val created = createNewTab(uri, isPrivate = tab.isPrivate, select = true)
                return GeckoResult.fromValue(created.session)
            }
        }

        tab.session.progressDelegate = object : GeckoSession.ProgressDelegate {
            override fun onPageStart(session: GeckoSession, url: String) {
                tab.isLoading = true
                lastScrollY = 0
                setDockCompact(false)
                if (!url.startsWith("data:")) {
                    tab.blockedCount = 0
                    tab.url = url
                }
                if (tab.id == activeTabId) updateToolbarState()
            }

            override fun onProgressChange(session: GeckoSession, progress: Int) {
                tab.progress = progress
                if (tab.id == activeTabId) updateToolbarState()
            }

            override fun onPageStop(session: GeckoSession, success: Boolean) {
                tab.isLoading = false
                tab.progress = 100
                if (success && !tab.url.startsWith("lynxion://") && !tab.url.startsWith("data:")) {
                    storage.recordVisit(tab.title, tab.url, tab.isPrivate)
                }
                storage.saveSessionUrls(tabs.filter { !it.isPrivate }.map { it.url })
                if (tab.id == activeTabId) updateToolbarState()
            }
        }

        tab.session.contentDelegate = object : GeckoSession.ContentDelegate {
            override fun onTitleChange(session: GeckoSession, title: String?) {
                if (!title.isNullOrBlank()) tab.title = title
            }

            override fun onCrash(session: GeckoSession) {
                val html = LynxionPages.buildErrorHtml(this@MainActivity, true, tab.url, "GECKO_CONTENT_CRASH", isLightTheme())
                tab.session.load(GeckoSession.Loader().data(html.toByteArray(Charsets.UTF_8), "text/html"))
            }

            override fun onKill(session: GeckoSession) {
                val html = LynxionPages.buildErrorHtml(this@MainActivity, true, tab.url, "GECKO_PROCESS_KILLED", isLightTheme())
                tab.session.load(GeckoSession.Loader().data(html.toByteArray(Charsets.UTF_8), "text/html"))
            }

            override fun onExternalResponse(session: GeckoSession, response: WebResponse) {
                try { response.body?.close() } catch (_: Exception) {}
                startAndroidDownload(response.uri)
            }
        }

        tab.session.permissionDelegate = object : GeckoSession.PermissionDelegate {
            override fun onContentPermissionRequest(
                session: GeckoSession,
                perm: GeckoSession.PermissionDelegate.ContentPermission
            ): GeckoResult<Int>? {
                val grant = when (perm.permission) {
                    GeckoSession.PermissionDelegate.PERMISSION_MEDIA_KEY_SYSTEM_ACCESS -> storage.settings.drmSupport
                    GeckoSession.PermissionDelegate.PERMISSION_AUTOPLAY_INAUDIBLE -> true
                    GeckoSession.PermissionDelegate.PERMISSION_AUTOPLAY_AUDIBLE -> storage.settings.mediaPlayerEnabled
                    GeckoSession.PermissionDelegate.PERMISSION_PERSISTENT_STORAGE -> storage.settings.saveCookiesAndData
                    else -> false
                }
                return GeckoResult.fromValue(
                    if (grant) GeckoSession.PermissionDelegate.ContentPermission.VALUE_ALLOW
                    else GeckoSession.PermissionDelegate.ContentPermission.VALUE_DENY
                )
            }
        }

        // Scroll-collapse floating glass dock between Image 1 (expanded) and Image 2 (compact)
        tab.session.scrollDelegate = object : GeckoSession.ScrollDelegate {
            override fun onScrollChanged(session: GeckoSession, scrollX: Int, scrollY: Int) {
                if (tab.id != activeTabId || !storage.settings.compactDockOnScroll || omniboxEdit.hasFocus() || tabGridOpen) return
                val now = System.currentTimeMillis()
                if (now - lastDockToggleMs < 320L) {
                    lastScrollY = scrollY
                    return
                }
                val dy = scrollY - lastScrollY
                if (scrollY > 48 && dy > 16) {
                    setDockCompact(true)
                } else if (scrollY <= 24 || dy < -18) {
                    setDockCompact(false)
                }
                lastScrollY = scrollY
            }
        }
    }

    private fun setDockCompact(compact: Boolean) {
        if (isDockCompact == compact) return
        isDockCompact = compact
        lastDockToggleMs = System.currentTimeMillis()
        val d = resources.displayMetrics.density
        TransitionManager.beginDelayedTransition(bottomBarHost)
        btnShields.visibility = if (compact) View.GONE else View.VISIBLE
        btnHome.visibility = if (!compact && storage.settings.showHomeButton) View.VISIBLE else View.GONE
        btnTabGridWrap.visibility = if (compact) View.GONE else View.VISIBLE
        val pillLp = omniboxPill.layoutParams
        pillLp.height = ((if (compact) 38f else 44f) * d).toInt()
        omniboxPill.layoutParams = pillLp
        val menuLp = btnMenuWrap.layoutParams
        val mSz = ((if (compact) 38f else 44f) * d).toInt()
        menuLp.width = mSz
        menuLp.height = mSz
        btnMenuWrap.layoutParams = menuLp
        applyDockGlassStyle(currentPalette())
    }

    private fun loadIntoTab(tab: TabRecord, targetUrl: String) {
        val low = targetUrl.lowercase()
        // Route mobile settings & sub-settings to native iOS SettingsActivity instead of HTML page
        when {
            low.startsWith("lynxion://settings") -> { openNativeSettings("root"); return }
            low.startsWith("lynxion://experiments") -> { openNativeSettings("experiments"); return }
            low.startsWith("lynxion://shields") -> { openNativeSettings("shields"); return }
            low.startsWith("lynxion://profiles") -> { openNativeSettings("profiles"); return }
            low.startsWith("lynxion://passwords") -> { openNativeSettings("passwords"); return }
            low.startsWith("lynxion://addresses") -> { openNativeSettings("addresses"); return }
            low.startsWith("lynxion://bookmarks") -> { openNativeBookmarks(); return }
            low.startsWith("lynxion://downloads") -> { openNativeDownloads(); return }
            low.startsWith("lynxion://about") -> { openNativeSettings("about"); return }
        }

        tab.url = targetUrl
        if (low.startsWith("lynxion://")) {
            tab.title = storage.formatOmniboxLabel(targetUrl).ifBlank { "New Tab" }
            val html = LynxionPages.buildPageHtml(this, targetUrl, storage, isLightTheme())
            if (tab.id == activeTabId) {
                geckoView.animate().cancel()
                geckoView.alpha = 0f
                geckoView.animate().alpha(1f).setDuration(220L).start()
            }
            tab.session.load(GeckoSession.Loader().data(html.toByteArray(Charsets.UTF_8), "text/html"))
        } else {
            tab.session.load(GeckoSession.Loader().uri(targetUrl))
        }
        updateToolbarState()
    }

    private fun switchToTab(id: Long) {
        val tab = tabs.firstOrNull { it.id == id } ?: return
        activeTabId = id
        geckoView.animate().cancel()
        geckoView.alpha = 0.72f
        geckoView.setSession(tab.session)
        geckoView.animate().alpha(1f).setDuration(180L).start()
        setDockCompact(false)
        updateToolbarState()
    }

    private fun closeTab(id: Long) {
        val idx = tabs.indexOfFirst { it.id == id }
        if (idx < 0) return
        val removed = tabs.removeAt(idx)
        removed.session.close()
        if (tabs.isEmpty()) {
            createNewTab("lynxion://newtab", isPrivate = false, select = true)
            setTabGridVisible(false)
            return
        }
        if (activeTabId == id) {
            val nextIdx = (idx - 1).coerceAtLeast(0).coerceAtMost(tabs.lastIndex)
            switchToTab(tabs[nextIdx].id)
        }
        tabGridAdapter.updateState(activeTabId, currentPalette())
        storage.saveSessionUrls(tabs.filter { !it.isPrivate }.map { it.url })
        updateToolbarState()
    }

    private fun setTabGridVisible(visible: Boolean) {
        tabGridOpen = visible
        val dev = DeviceLayout.measure(this, latestLayoutInfo)
        val cols = dev.tabColumns(storage.settings.tabGridColumns)
        val d = resources.displayMetrics.density
        if (visible) {
            setDockCompact(false)
            val active = activeTab()
            if (active != null) {
                geckoView.capturePixels().accept({ bmp ->
                    if (bmp != null) {
                        active.thumbnail = bmp
                        runOnUiThread {
                            tabGridAdapter.updateState(activeTabId, currentPalette(), storage.settings.liquidGlass, dev.tabCardHeightPx(d))
                        }
                    }
                }, {})
            }
            (tabGridRecycler.layoutManager as? GridLayoutManager)?.spanCount = cols
            tabGridAdapter.updateState(activeTabId, currentPalette(), storage.settings.liquidGlass, dev.tabCardHeightPx(d))
            LiquidGlass.applyBackdropBlur(geckoView, storage.settings.liquidGlass, 18f)
            tabGridOverlay.alpha = 0f
            tabGridOverlay.visibility = View.VISIBLE
            tabGridOverlay.animate().alpha(1f).setDuration(170).start()
        } else {
            LiquidGlass.applyBackdropBlur(geckoView, false)
            tabGridOverlay.animate().alpha(0f).setDuration(140).withEndAction {
                tabGridOverlay.visibility = View.GONE
            }.start()
        }
    }

    private fun updateToolbarState() {
        val tab = activeTab() ?: return

        if (!omniboxEdit.hasFocus()) {
            omniboxEdit.setText(storage.formatOmniboxLabel(tab.url))
        }

        btnHome.visibility = if (!isDockCompact && storage.settings.showHomeButton) View.VISIBLE else View.GONE

        val host = if (tab.url.startsWith("http")) Uri.parse(tab.url).host ?: "" else ""
        val sitePaused = host.isNotEmpty() && storage.isHostShieldsPaused(host)
        val shieldCol = when {
            tab.isPrivate -> Color.parseColor("#A855F7")
            !storage.settings.adblockEnabled || storage.settings.adblockLevel == "off" || sitePaused -> Color.parseColor("#71717A")
            tab.url.startsWith("http://") -> Color.parseColor("#F59E0B")
            else -> Color.parseColor("#22C55E")
        }
        btnShields.setColorFilter(shieldCol)

        if (tab.isLoading && tab.progress in 1..99) {
            pageProgress.visibility = View.VISIBLE
            pageProgress.progress = tab.progress
        } else {
            pageProgress.visibility = View.GONE
        }
    }

    private fun applyDockGlassStyle(pal: ThemePalette) {
        val d = resources.displayMetrics.density
        val glass = storage.settings.liquidGlass

        floatingBottomDock.background = if (isDockCompact) {
            GradientDrawable().apply { setColor(Color.TRANSPARENT) }
        } else {
            LiquidGlass.cardDrawable(pal, glass, 999f, d, elevated = false)
        }

        omniboxPill.background = LiquidGlass.pillDrawable(pal, glass, d, compact = isDockCompact, oval = false)
        btnTabGridWrap.background = LiquidGlass.pillDrawable(pal, glass, d, compact = isDockCompact, oval = true)
        btnMenuWrap.background = LiquidGlass.pillDrawable(pal, glass, d, compact = isDockCompact, oval = true)
    }

    private fun applyTheme() {
        val pal = currentPalette()
        val glass = storage.settings.liquidGlass
        val d = resources.displayMetrics.density
        val dev = DeviceLayout.measure(this, latestLayoutInfo)

        WindowCompat.getInsetsController(window, rootContainer).apply {
            isAppearanceLightStatusBars = pal.light
            isAppearanceLightNavigationBars = pal.light
        }
        rootContainer.setBackgroundColor(pal.bgPrimary)
        statusBarScrim.setBackgroundColor(
            if (glass) {
                if (pal.light) Color.argb(215, 240, 243, 250) else Color.argb(215, 16, 17, 22)
            } else pal.bgPrimary
        )
        bottomBarHost.setBackgroundColor(
            if (glass) {
                if (pal.light) Color.argb(215, 240, 243, 250) else Color.argb(215, 16, 17, 22)
            } else pal.bgPrimary
        )
        bottomBarDivider.setBackgroundColor(
            if (glass) (if (pal.light) Color.argb(40, 0, 0, 0) else Color.argb(46, 255, 255, 255))
            else pal.border
        )
        tabGridOverlay.background = if (glass) {
            GradientDrawable().apply {
                setColor(if (pal.light) Color.argb(205, 240, 244, 252) else Color.argb(196, 14, 15, 20))
            }
        } else {
            GradientDrawable().apply { setColor(pal.bgPrimary) }
        }
        tabGridTitle.setTextColor(pal.textPrimary)
        tabGridLogo.setImageResource(if (pal.light) R.drawable.symbolic_light else R.drawable.symbolic_dark)

        btnNewPrivateTab.setTextColor(pal.textPrimary)
        btnNewPrivateTab.background = LiquidGlass.pillDrawable(pal, glass, d, compact = false, oval = false)
        btnNewTabGrid.background = LiquidGlass.accentPillDrawable(pal, glass, d)
        btnCloseGrid.setTextColor(pal.textMuted)

        applyDockGlassStyle(pal)
        omniboxEdit.setTextColor(pal.textPrimary)
        omniboxEdit.setHintTextColor(pal.textMuted)
        omniboxEdit.hint = "Search ${storage.settings.searchEngine} or link"

        val iconTint = if (pal.light) Color.parseColor("#16161A") else Color.WHITE
        btnHome.setColorFilter(iconTint)
        btnTabGridIcon.setColorFilter(iconTint)
        btnMenuIcon.setColorFilter(iconTint)

        suggestionsList.background = LiquidGlass.cardDrawable(pal, glass, 20f, d, elevated = true)
        findInPageBar.background = LiquidGlass.pillDrawable(pal, glass, d, compact = false, oval = false)
        findInput.setTextColor(pal.textPrimary)
        findInput.setHintTextColor(pal.textMuted)
        findPrevBtn.setTextColor(pal.textPrimary)
        findNextBtn.setTextColor(pal.textPrimary)
        findCloseBtn.setTextColor(pal.textMuted)

        if (::tabGridAdapter.isInitialized) {
            tabGridAdapter.updateState(activeTabId, pal, glass, dev.tabCardHeightPx(d))
        }
    }

    private fun startAndroidDownload(url: String) {
        try {
            val dm = getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager
            val filename = Uri.parse(url).lastPathSegment?.takeIf { it.isNotBlank() } ?: "download.bin"
            val req = DownloadManager.Request(Uri.parse(url))
                .setTitle(filename)
                .setDescription("Downloading with Lynxion")
                .setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED)
                .setDestinationInExternalPublicDir(Environment.DIRECTORY_DOWNLOADS, filename)
            dm.enqueue(req)
            storage.recordDownload(filename, url, filename, "started")
            Toast.makeText(this, "Downloading $filename", Toast.LENGTH_SHORT).show()
        } catch (_: Exception) {
            Toast.makeText(this, "Could not start download", Toast.LENGTH_SHORT).show()
        }
    }

    private fun checkGitHubReleaseJson(): JSONObject {
        val out = JSONObject()
        try {
            val conn = (URL(LynxionTheme.GITHUB_RELEASES_API).openConnection() as HttpURLConnection).apply {
                connectTimeout = 5000
                readTimeout = 8000
                setRequestProperty("Accept", "application/vnd.github+json")
                setRequestProperty("User-Agent", "Lynxion-Android/${LynxionTheme.VERSION}")
            }
            val code = conn.responseCode
            if (code == 404) {
                out.put("ok", true)
                out.put("msg", "No releases published yet at NebulynxTechnologies/browser.")
            } else if (code in 200..299) {
                val doc = JSONObject(conn.inputStream.bufferedReader().use { it.readText() })
                val tag = doc.optString("tag_name")
                out.put("ok", true)
                out.put("latestVersion", tag)
                out.put("msg", if (tag.isNotBlank()) "Latest GitHub release: $tag" else "Up to date (v${LynxionTheme.VERSION}).")
            } else {
                out.put("ok", false)
                out.put("msg", "GitHub Releases returned HTTP $code")
            }
            conn.disconnect()
        } catch (_: Exception) {
            out.put("ok", false)
            out.put("msg", "Could not reach GitHub Releases.")
        }
        return out
    }

    private fun buildShieldsConfigJson(): JSONObject {
        val s = storage.settings
        val pausedArr = JSONArray()
        for (line in s.shieldsPausedHosts.lines()) {
            val h = line.trim().lowercase()
            if (h.isNotEmpty()) pausedArr.put(h)
        }
        return JSONObject().apply {
            put("adblockEnabled", s.adblockEnabled)
            put("adblockLevel", s.adblockLevel)
            put("cosmeticFiltering", s.cosmeticFiltering)
            put("antiAdblockDefusal", s.antiAdblockDefusal)
            put("trackerBlocking", s.trackerAndCnameBlocking)
            put("stripParams", s.stripTrackingParams)
            put("blockPing", s.blockPingAndBeacon)
            put("referrerTrimming", s.referrerTrimming)
            put("resistFingerprinting", s.resistFingerprinting)
            put("blockWebRtcLeak", s.blockWebRtcLeak)
            put("spoofTimezoneUtc", s.spoofTimezoneUtc)
            put("blockBatteryAndSensors", s.blockBatteryAndSensors)
            put("doNotTrack", s.doNotTrack)
            put("loadsImages", s.loadsImages)
            put("defaultPageZoom", s.defaultPageZoom)
            put("minimumFontSize", s.minimumFontSize)
            put("reduceMotion", s.reduceMotion)
            put("highContrastWeb", s.highContrastWeb)
            put("pausedHosts", pausedArr)
            put("customFilters", s.customFilters)
        }
    }

    private fun openCommandPalette() {
        PopupsAndSheets.showCommandPalette(
            context = this,
            palette = currentPalette(),
            tabs = tabs,
            storage = storage,
            onSelectTab = { id -> switchToTab(id) },
            onNavigate = { u -> activeTab()?.let { loadIntoTab(it, u) } },
            onCommand = { cmd ->
                when (cmd) {
                    "newTab" -> createNewTab("lynxion://newtab", isPrivate = false, select = true)
                    "newPrivateTab" -> createNewTab("lynxion://newtab", isPrivate = true, select = true)
                    "toggleDesktop" -> activeTab()?.let { t ->
                        t.desktopMode = !t.desktopMode
                        t.session.settings.userAgentMode = if (t.desktopMode) GeckoSessionSettings.USER_AGENT_MODE_DESKTOP else GeckoSessionSettings.USER_AGENT_MODE_MOBILE
                        t.session.reload()
                    }
                    "readerView" -> activeTab()?.session?.load(
                        GeckoSession.Loader().uri("javascript:void(window.__lynxionToggleReaderView&&window.__lynxionToggleReaderView())")
                    )
                    "mediaPlayer" -> openMediaPlayerForActiveTab()
                    "bookmarks" -> openNativeBookmarks()
                    "downloads" -> openNativeDownloads()
                    "settings" -> openNativeSettings("root")
                }
            }
        )
    }

    private fun openMediaPlayerForActiveTab() {
        val tab = activeTab()
        PopupsAndSheets.showMediaPlayerPopup(
            context = this,
            palette = currentPalette(),
            pageTitle = tab?.title ?: "Lynxion Media Player",
            liquidGlass = storage.settings.liquidGlass,
            onPageMediaCmd = { action -> dispatchMediaActionToActiveTab(action) }
        )
    }

    private fun dispatchMediaActionToActiveTab(action: String) {
        val safeAction = action.replace("'", "")
        activeTab()?.session?.load(
            GeckoSession.Loader().uri("javascript:void(window.__lynxionMediaAction&&window.__lynxionMediaAction('$safeAction'))")
        )
    }

    private fun hideKeyboard() {
        val imm = getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager
        imm.hideSoftInputFromWindow(omniboxEdit.windowToken, 0)
    }
}
