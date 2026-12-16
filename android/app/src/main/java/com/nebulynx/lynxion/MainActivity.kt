package com.nebulynx.lynxion

import android.app.DownloadManager
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import android.os.Bundle
import android.os.Environment
import android.view.KeyEvent
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputMethodManager
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.animateDpAsState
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
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.app.ActivityOptionsCompat
import androidx.core.view.WindowCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.window.layout.WindowInfoTracker
import androidx.window.layout.WindowLayoutInfo
import com.kyant.backdrop.backdrops.rememberLayerBackdrop
import com.nebulynx.lynxion.model.*
import com.nebulynx.lynxion.pages.LynxionPages
import com.nebulynx.lynxion.storage.LynxionStorage
import com.nebulynx.lynxion.ui.*
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject
import org.mozilla.geckoview.*
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors
import kotlin.math.abs
import kotlin.math.roundToInt

class MainActivity : AppCompatActivity() {

    companion object {
        private var sharedRuntime: GeckoRuntime? = null
        private var builtInExtension: WebExtension? = null
    }

    private lateinit var storage: LynxionStorage
    private lateinit var runtime: GeckoRuntime
    private lateinit var geckoView: GeckoView

    private val tabs = mutableStateListOf<TabRecord>()
    private val tabGroups = mutableStateListOf<TabGroupRecord>()
    private var nextGroupSeq: Int = 1
    private var activeTabId by mutableLongStateOf(0L)
    private var nextTabSeq: Long = 1L
    private var tabGridOpen by mutableStateOf(false)
    private var isDockCompact by mutableStateOf(false)
    private var findBarVisible by mutableStateOf(false)
    private var activeSheet by mutableStateOf(ActiveBrowserSheet.NONE)
    private var uiRevision by mutableIntStateOf(0)
    private var omniboxFocused by mutableStateOf(false)
    private var omniboxFocusTrigger by mutableIntStateOf(0)
    private var latestLayoutInfo by mutableStateOf<WindowLayoutInfo?>(null)
    private var activeMediaInfo by mutableStateOf(ActiveMediaInfo())
    private val detectedMediaOptions = mutableStateListOf<MediaStreamOption>()

    private var lastScrollY = 0
    private var lastDockToggleMs = 0L
    private val ioExecutor = Executors.newSingleThreadExecutor()

    private val messageDelegate = object : WebExtension.MessageDelegate {
        override fun onMessage(
            nativeApp: String,
            message: Any,
            sender: WebExtension.MessageSender
        ): GeckoResult<Any>? {
            val json = message as? JSONObject ?: return GeckoResult.fromValue(JSONObject())
            return when (json.optString("type")) {
                "getShieldsConfig" -> GeckoResult.fromValue(buildShieldsConfigJson())
                "adblockHit" -> {
                    runOnUiThread {
                        storage.incrementBlockedAds(1L)
                        activeTab()?.let { t ->
                            t.blockedCount++
                            if (t.id == activeTabId) uiRevision++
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
                            uiRevision++
                        }
                    }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "clearHistory" -> {
                    runOnUiThread { storage.clearHistory(); uiRevision++ }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "removeBookmark" -> {
                    val u = json.optString("url")
                    runOnUiThread { storage.removeBookmark(u); uiRevision++ }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "clearDownloads" -> {
                    runOnUiThread { storage.clearDownloads(); uiRevision++ }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "mediaPlayerCmd" -> {
                    val action = json.optString("action")
                    runOnUiThread {
                        if (action == "openPopup") {
                            activeTab()?.session?.load(GeckoSession.Loader().uri("javascript:void(window.__lynxionPushMediaSnapshot&&window.__lynxionPushMediaSnapshot())"))
                            activeSheet = ActiveBrowserSheet.MEDIA_PLAYER
                        } else {
                            dispatchMediaActionToActiveTab(action)
                        }
                    }
                    GeckoResult.fromValue(JSONObject().put("ok", true))
                }
                "mediaSnapshot" -> {
                    val optsArr = json.optJSONArray("options")
                    val parsedOpts = mutableListOf<MediaStreamOption>()
                    if (optsArr != null) {
                        for (i in 0 until optsArr.length()) {
                            val o = optsArr.optJSONObject(i) ?: continue
                            val u = o.optString("url")
                            if (u.startsWith("http")) {
                                parsedOpts.add(
                                    MediaStreamOption(
                                        label = o.optString("label", "Media Stream"),
                                        url = u,
                                        quality = o.optString("quality", "Stream"),
                                        kind = o.optString("kind", "video")
                                    )
                                )
                            }
                        }
                    }
                    val snap = ActiveMediaInfo(
                        hasMedia = json.optBoolean("hasMedia", false),
                        playing = json.optBoolean("playing", false),
                        muted = json.optBoolean("muted", false),
                        volume = json.optDouble("volume", 0.85),
                        currentTime = json.optDouble("currentTime", 0.0),
                        duration = json.optDouble("duration", 0.0),
                        title = json.optString("title"),
                        sourceUrl = json.optString("sourceUrl")
                    )
                    runOnUiThread {
                        activeMediaInfo = snap
                        detectedMediaOptions.clear()
                        detectedMediaOptions.addAll(parsedOpts)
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

        storage = LynxionStorage(applicationContext)
        geckoView = GeckoView(this)
        initGeckoRuntime()

        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                WindowInfoTracker.getOrCreate(this@MainActivity)
                    .windowLayoutInfo(this@MainActivity)
                    .collect { info -> latestLayoutInfo = info }
            }
        }

        val initialUrl = extractIntentUrl(intent)
        if (initialUrl != null) {
            createNewTab(storage.resolveOmniboxInput(initialUrl), isPrivate = false, select = true)
        } else if (storage.settings.restoreSessionOnStartup) {
            val saved = storage.loadSavedSessionUrls()
            if (saved.isNotEmpty()) {
                saved.forEachIndexed { idx, u -> createNewTab(u, isPrivate = false, select = idx == saved.lastIndex) }
            } else {
                createNewTab("lynxion://newtab", isPrivate = false, select = true)
            }
        } else {
            createNewTab("lynxion://newtab", isPrivate = false, select = true)
        }

        setContent {
            MainBrowserScreen()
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
        uiRevision++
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

    override fun onKeyDown(keyCode: Int, event: KeyEvent?): Boolean {
        val ev = event ?: return super.onKeyDown(keyCode, event)
        if (ev.isCtrlPressed) {
            when (keyCode) {
                KeyEvent.KEYCODE_T -> { createNewTab("lynxion://newtab", isPrivate = false, select = true); return true }
                KeyEvent.KEYCODE_N -> if (ev.isShiftPressed) { createNewTab("lynxion://newtab", isPrivate = true, select = true); return true }
                KeyEvent.KEYCODE_W -> { closeTab(activeTabId); return true }
                KeyEvent.KEYCODE_L -> { focusOmnibox(); return true }
                KeyEvent.KEYCODE_K -> { activeSheet = ActiveBrowserSheet.COMMAND_PALETTE; return true }
                KeyEvent.KEYCODE_F -> { findBarVisible = true; return true }
                KeyEvent.KEYCODE_R -> { reloadActiveTab(); return true }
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
            reloadActiveTab()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    private fun extractIntentUrl(i: Intent?): String? =
        if (i?.action == Intent.ACTION_VIEW) i.dataString else null

    private fun isLightTheme(): Boolean = when (storage.settings.themeMode.lowercase()) {
        "light" -> true
        "dark" -> false
        else -> (resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK) != Configuration.UI_MODE_NIGHT_YES
    }

    private fun currentPalette(): ThemePalette = LynxionTheme.palette(isLightTheme(), storage.settings, this)

    private fun createGroupAndAssign(tabId: Long?) {
        val groupColors = listOf("#3B82F6", "#8B5CF6", "#EC4899", "#10B981", "#F97316", "#06B6D4")
        val seq = nextGroupSeq++
        val grp = TabGroupRecord(
            id = "grp_$seq",
            name = "Group $seq",
            colorHex = groupColors[(seq - 1) % groupColors.size],
            collapsed = false
        )
        tabGroups.add(grp)
        if (tabId != null) {
            tabs.firstOrNull { it.id == tabId }?.groupId = grp.id
        }
        uiRevision++
    }

    private fun toggleGroupCollapse(groupId: String) {
        val g = tabGroups.firstOrNull { it.id == groupId } ?: return
        g.collapsed = !g.collapsed
        uiRevision++
    }

    private fun cycleTabGroup(tabId: Long) {
        val t = tabs.firstOrNull { it.id == tabId } ?: return
        if (tabGroups.isEmpty()) {
            createGroupAndAssign(tabId)
            return
        }
        val curIdx = tabGroups.indexOfFirst { it.id == t.groupId }
        t.groupId = when {
            curIdx < 0 -> tabGroups.first().id
            curIdx + 1 < tabGroups.size -> tabGroups[curIdx + 1].id
            else -> null
        }
        uiRevision++
    }

    private fun activeTab(): TabRecord? = tabs.firstOrNull { it.id == activeTabId }

    private fun reloadActiveTab() {
        val tab = activeTab() ?: return
        if (tab.url.startsWith("lynxion://")) loadIntoTab(tab, tab.url)
        else tab.session.reload()
    }

    private fun focusOmnibox() {
        tabGridOpen = false
        isDockCompact = false
        omniboxFocusTrigger++
    }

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
        uiRevision++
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
                if (tab.id == activeTabId) uiRevision++
            }

            override fun onCanGoBack(session: GeckoSession, canGoBack: Boolean) {
                tab.canGoBack = canGoBack
                if (tab.id == activeTabId) uiRevision++
            }

            override fun onCanGoForward(session: GeckoSession, canGoForward: Boolean) {
                tab.canGoForward = canGoForward
                if (tab.id == activeTabId) uiRevision++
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
                        runOnUiThread { uiRevision++ }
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
                isDockCompact = false
                if (!url.startsWith("data:")) {
                    tab.blockedCount = 0
                    tab.url = url
                }
                if (tab.id == activeTabId) uiRevision++
            }

            override fun onProgressChange(session: GeckoSession, progress: Int) {
                tab.progress = progress
                if (tab.id == activeTabId) uiRevision++
            }

            override fun onPageStop(session: GeckoSession, success: Boolean) {
                tab.isLoading = false
                tab.progress = 100
                if (success && !tab.url.startsWith("lynxion://") && !tab.url.startsWith("data:")) {
                    storage.recordVisit(tab.title, tab.url, tab.isPrivate)
                }
                storage.saveSessionUrls(tabs.filter { !it.isPrivate }.map { it.url })
                if (tab.id == activeTabId) uiRevision++
            }
        }

        tab.session.contentDelegate = object : GeckoSession.ContentDelegate {
            override fun onTitleChange(session: GeckoSession, title: String?) {
                if (!title.isNullOrBlank()) {
                    tab.title = title
                    if (tab.id == activeTabId) uiRevision++
                }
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

        tab.session.scrollDelegate = object : GeckoSession.ScrollDelegate {
            override fun onScrollChanged(session: GeckoSession, scrollX: Int, scrollY: Int) {
                if (tab.id != activeTabId || !storage.settings.compactDockOnScroll || omniboxFocused || tabGridOpen) return
                val now = System.currentTimeMillis()
                if (now - lastDockToggleMs < 320L) {
                    lastScrollY = scrollY
                    return
                }
                val dy = scrollY - lastScrollY
                if (scrollY > 48 && dy > 16) {
                    isDockCompact = true
                    lastDockToggleMs = now
                } else if (scrollY <= 24 || dy < -18) {
                    isDockCompact = false
                    lastDockToggleMs = now
                }
                lastScrollY = scrollY
            }
        }
    }

    private fun loadIntoTab(tab: TabRecord, targetUrl: String) {
        val low = targetUrl.lowercase()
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
            tab.session.load(GeckoSession.Loader().data(html.toByteArray(Charsets.UTF_8), "text/html"))
        } else {
            tab.session.load(GeckoSession.Loader().uri(targetUrl))
        }
        uiRevision++
    }

    private fun switchToTab(id: Long) {
        val tab = tabs.firstOrNull { it.id == id } ?: return
        activeTabId = id
        geckoView.setSession(tab.session)
        isDockCompact = false
        activeMediaInfo = ActiveMediaInfo()
        detectedMediaOptions.clear()
        tab.session.load(GeckoSession.Loader().uri("javascript:void(window.__lynxionPushMediaSnapshot&&window.__lynxionPushMediaSnapshot())"))
        uiRevision++
    }

    private fun switchAdjacentTab(delta: Int) {
        if (tabs.size <= 1) return
        val idx = tabs.indexOfFirst { it.id == activeTabId }.coerceAtLeast(0)
        val next = (idx + delta).coerceIn(0, tabs.lastIndex)
        if (next != idx) switchToTab(tabs[next].id)
    }

    private fun closeTab(id: Long) {
        val idx = tabs.indexOfFirst { it.id == id }
        if (idx < 0) return
        val removed = tabs.removeAt(idx)
        removed.session.close()
        if (tabs.isEmpty()) {
            createNewTab("lynxion://newtab", isPrivate = false, select = true)
            tabGridOpen = false
            return
        }
        if (activeTabId == id) {
            val nextIdx = (idx - 1).coerceAtLeast(0).coerceAtMost(tabs.lastIndex)
            switchToTab(tabs[nextIdx].id)
        }
        storage.saveSessionUrls(tabs.filter { !it.isPrivate }.map { it.url })
        uiRevision++
    }

    private fun openTabGrid() {
        isDockCompact = false
        val active = activeTab()
        if (active != null) {
            geckoView.capturePixels().accept({ bmp ->
                if (bmp != null) {
                    active.thumbnail = bmp
                    runOnUiThread { uiRevision++ }
                }
            }, {})
        }
        tabGridOpen = true
    }

    private fun handleCommand(cmd: String) {
        val tab = activeTab()
        when {
            cmd == "back" -> tab?.session?.goBack()
            cmd == "forward" -> tab?.session?.goForward()
            cmd == "reload" -> reloadActiveTab()
            cmd == "bookmark" && tab != null -> {
                val added = storage.toggleBookmark(tab.title, tab.url)
                uiRevision++
                Toast.makeText(this, if (added) "Bookmarked" else "Bookmark removed", Toast.LENGTH_SHORT).show()
            }
            cmd == "newTab" -> createNewTab("lynxion://newtab", isPrivate = false, select = true)
            cmd == "newPrivateTab" -> createNewTab("lynxion://newtab", isPrivate = true, select = true)
            cmd == "commandPalette" -> activeSheet = ActiveBrowserSheet.COMMAND_PALETTE
            cmd == "mediaPlayer" -> {
                tab?.session?.load(GeckoSession.Loader().uri("javascript:void(window.__lynxionPushMediaSnapshot&&window.__lynxionPushMediaSnapshot())"))
                activeSheet = ActiveBrowserSheet.MEDIA_PLAYER
            }
            cmd == "mediaDownloader" -> {
                tab?.session?.load(GeckoSession.Loader().uri("javascript:void(window.__lynxionPushMediaSnapshot&&window.__lynxionPushMediaSnapshot())"))
                activeSheet = ActiveBrowserSheet.MEDIA_DOWNLOADER
            }
            cmd == "readerView" -> tab?.session?.load(GeckoSession.Loader().uri("javascript:void(window.__lynxionToggleReaderView&&window.__lynxionToggleReaderView())"))
            cmd == "findInPage" -> findBarVisible = true
            cmd == "toggleDesktop" && tab != null -> {
                tab.desktopMode = !tab.desktopMode
                tab.session.settings.userAgentMode = if (tab.desktopMode) GeckoSessionSettings.USER_AGENT_MODE_DESKTOP else GeckoSessionSettings.USER_AGENT_MODE_MOBILE
                tab.session.reload()
                uiRevision++
            }
            cmd == "share" && tab != null -> {
                val si = Intent(Intent.ACTION_SEND).apply {
                    type = "text/plain"
                    putExtra(Intent.EXTRA_SUBJECT, tab.title)
                    putExtra(Intent.EXTRA_TEXT, tab.url)
                }
                startActivity(Intent.createChooser(si, "Share Page"))
            }
            cmd == "bookmarks" -> openNativeBookmarks()
            cmd == "downloads" -> openNativeDownloads()
            cmd == "settings" -> openNativeSettings("root")
            cmd == "shieldsSettings" -> openNativeSettings("shields")
            cmd.startsWith("url:") && tab != null -> loadIntoTab(tab, cmd.removePrefix("url:"))
        }
    }

    private fun openNativeSettings(route: String) {
        val intent = Intent(this, SettingsActivity::class.java).putExtra(SettingsActivity.EXTRA_ROUTE, route)
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, R.anim.page_enter_up, R.anim.page_bg_pause)
        startActivity(intent, opts.toBundle())
    }

    private fun openNativeDownloads() {
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, R.anim.page_enter_up, R.anim.page_bg_pause)
        startActivity(Intent(this, DownloadsActivity::class.java), opts.toBundle())
    }

    private fun openNativeBookmarks() {
        val tab = activeTab()
        val intent = Intent(this, BookmarksActivity::class.java).apply {
            if (tab != null) {
                putExtra(BookmarksActivity.EXTRA_CURRENT_TITLE, tab.title)
                putExtra(BookmarksActivity.EXTRA_CURRENT_URL, tab.url)
            }
        }
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, R.anim.page_enter_up, R.anim.page_bg_pause)
        startActivity(intent, opts.toBundle())
    }

    private fun startAndroidDownload(url: String) {
        try {
            val dm = getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager
            val fn = Uri.parse(url).lastPathSegment?.takeIf { it.isNotBlank() } ?: "download.bin"
            val req = DownloadManager.Request(Uri.parse(url))
                .setTitle(fn)
                .setDescription("Downloading with Lynxion")
                .setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED)
                .setDestinationInExternalPublicDir(Environment.DIRECTORY_DOWNLOADS, fn)
            dm.enqueue(req)
            storage.recordDownload(fn, url, fn, "started")
            uiRevision++
            Toast.makeText(this, "Downloading $fn", Toast.LENGTH_SHORT).show()
        } catch (_: Exception) {
            Toast.makeText(this, "Could not start download", Toast.LENGTH_SHORT).show()
        }
    }

    private fun dispatchMediaActionToActiveTab(action: String) {
        val safeAction = action.replace("'", "")
        activeTab()?.session?.load(
            GeckoSession.Loader().uri("javascript:void(window.__lynxionMediaAction&&window.__lynxionMediaAction('$safeAction'))")
        )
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
                out.put("ok", true); out.put("msg", "No releases published yet at NebulynxTechnologies/browser.")
            } else if (code in 200..299) {
                val doc = JSONObject(conn.inputStream.bufferedReader().use { it.readText() })
                val tag = doc.optString("tag_name")
                out.put("ok", true); out.put("latestVersion", tag)
                out.put("msg", if (tag.isNotBlank()) "Latest GitHub release: $tag" else "Up to date (v${LynxionTheme.VERSION}).")
            } else {
                out.put("ok", false); out.put("msg", "GitHub Releases returned HTTP $code")
            }
            conn.disconnect()
        } catch (_: Exception) {
            out.put("ok", false); out.put("msg", "Could not reach GitHub Releases.")
        }
        return out
    }

    // ------------------ Pure Compose + Kyant0/AndroidLiquidGlass + Chrome Gestures UI ------------------

    @Composable
    private fun MainBrowserScreen() {
        val _rev = uiRevision
        val config = LocalConfiguration.current
        val dev = remember(config, latestLayoutInfo) { DeviceLayout.measure(this, latestLayoutInfo) }
        val pal = currentPalette()
        val glass = storage.settings.liquidGlass
        val tab = activeTab()
        val backdrop = rememberLayerBackdrop()

        val focusManager = LocalFocusManager.current
        val keyboard = LocalSoftwareKeyboardController.current
        val omniboxFocusReq = remember { FocusRequester() }
        val findFocusReq = remember { FocusRequester() }

        var findQuery by remember { mutableStateOf("") }
        var omniboxField by remember(activeTabId, _rev) {
            val label = storage.formatOmniboxLabel(tab?.url ?: "")
            mutableStateOf(TextFieldValue(if (omniboxFocused) (if (tab?.url == "lynxion://newtab") "" else tab?.url ?: "") else label))
        }

        LaunchedEffect(omniboxFocused) {
            if (omniboxFocused) {
                val raw = if (tab?.url == "lynxion://newtab") "" else tab?.url ?: ""
                omniboxField = TextFieldValue(raw, TextRange(0, raw.length))
            }
        }
        LaunchedEffect(omniboxFocusTrigger) {
            if (omniboxFocusTrigger > 0) {
                omniboxFocusReq.requestFocus()
            }
        }
        LaunchedEffect(findBarVisible) {
            if (findBarVisible) findFocusReq.requestFocus()
        }
        LaunchedEffect(pal.light, _rev) {
            WindowCompat.getInsetsController(window, window.decorView).apply {
                isAppearanceLightStatusBars = pal.light
                isAppearanceLightNavigationBars = pal.light
            }
        }

        // Back button precedence matching Chrome
        BackHandler {
            when {
                activeSheet != ActiveBrowserSheet.NONE -> activeSheet = ActiveBrowserSheet.NONE
                omniboxFocused -> focusManager.clearFocus()
                findBarVisible -> {
                    findBarVisible = false
                    findQuery = ""
                    tab?.session?.finder?.clear()
                }
                tabGridOpen -> tabGridOpen = false
                tab?.canGoBack == true -> tab.session.goBack()
                else -> finish()
            }
        }

        // Chrome Gesture States (Pull-to-Refresh + Edge Back/Forward + Omnibox Swipe)
        var pullRefreshOffset by remember { mutableFloatStateOf(0f) }
        var leftEdgeSwipe by remember { mutableFloatStateOf(0f) }
        var rightEdgeSwipe by remember { mutableFloatStateOf(0f) }
        var omniboxDragX by remember { mutableFloatStateOf(0f) }
        var omniboxDragY by remember { mutableFloatStateOf(0f) }

        val useDesktopChrome = dev.isDesktopEnvironment && storage.settings.desktopUiInDesktopEnv
        val dockMaxWidthDp = (dev.dockMaxWidthPx(resources.displayMetrics.density) / resources.displayMetrics.density)
        var liveSearchTerms by remember { mutableStateOf<List<HistoryRecord>>(emptyList()) }
        LaunchedEffect(omniboxFocused, omniboxField.text, storage.settings.searchSuggestionsEnabled, tab?.isPrivate) {
            val q = omniboxField.text.trim()
            if (!omniboxFocused || !storage.settings.searchSuggestionsEnabled || tab?.isPrivate == true || q.length < 2) {
                liveSearchTerms = emptyList()
            } else {
                kotlinx.coroutines.delay(140)
                kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
                    val fetched = storage.fetchLiveSearchSuggestions(q)
                    liveSearchTerms = fetched
                }
            }
        }
        val suggestions = remember(omniboxFocused, omniboxField.text, liveSearchTerms, _rev) {
            if (omniboxFocused) storage.omniboxSuggestions(omniboxField.text, liveSearchTerms) else emptyList()
        }

        LynxionAmbientBackdropCanvas(
            backdrop = backdrop,
            palette = pal,
            liquidGlass = glass,
            accentTint = storage.settings.accentTint
        ) {
            Column(modifier = Modifier.fillMaxSize()) {
                // 1. Dedicated Top Status Bar Scrim (plus Desktop Top Chrome strictly in Desktop environments)
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(
                            if (glass) (if (pal.light) Color(0xDAEBF0FA) else Color(0xDA101218))
                            else Color(pal.bgPrimary)
                        )
                        .statusBarsPadding()
                ) {
                    if (useDesktopChrome) {
                        val deskHost = if (tab != null && tab.url.startsWith("http")) Uri.parse(tab.url).host ?: "" else ""
                        val deskSitePaused = deskHost.isNotEmpty() && storage.isHostShieldsPaused(deskHost)
                        val deskShieldTint = when {
                            tab?.isPrivate == true -> Color(0xFFA855F7)
                            !storage.settings.adblockEnabled || storage.settings.adblockLevel == "off" || deskSitePaused -> Color(0xFF71717A)
                            tab?.url?.startsWith("http://") == true -> Color(0xFFF59E0B)
                            else -> Color(0xFF22C55E)
                        }
                        // Desktop Row 1: Navigation + Centered Glass Contrast Omnibox + Tools
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 10.dp, vertical = 6.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            LynxionLiquidPillButton(
                                onClick = { tab?.session?.goBack() },
                                backdrop = backdrop,
                                liquidGlass = glass,
                                palette = pal,
                                contrastDock = true,
                                contentPadding = PaddingValues(0.dp),
                                modifier = Modifier.size(34.dp).alpha(if (tab?.canGoBack == true) 1f else 0.4f)
                            ) { Text("←", color = Color(pal.textPrimary), fontSize = 15.sp) }
                            Spacer(Modifier.width(4.dp))
                            LynxionLiquidPillButton(
                                onClick = { tab?.session?.goForward() },
                                backdrop = backdrop,
                                liquidGlass = glass,
                                palette = pal,
                                contrastDock = true,
                                contentPadding = PaddingValues(0.dp),
                                modifier = Modifier.size(34.dp).alpha(if (tab?.canGoForward == true) 1f else 0.4f)
                            ) { Text("→", color = Color(pal.textPrimary), fontSize = 15.sp) }
                            Spacer(Modifier.width(4.dp))
                            LynxionLiquidPillButton(
                                onClick = { reloadActiveTab() },
                                backdrop = backdrop,
                                liquidGlass = glass,
                                palette = pal,
                                contrastDock = true,
                                contentPadding = PaddingValues(0.dp),
                                modifier = Modifier.size(34.dp)
                            ) { Text("↻", color = Color(pal.textPrimary), fontSize = 15.sp) }
                            if (storage.settings.showHomeButton) {
                                Spacer(Modifier.width(4.dp))
                                LynxionLiquidPillButton(
                                    onClick = { tab?.let { loadIntoTab(it, "lynxion://newtab") } },
                                    backdrop = backdrop,
                                    liquidGlass = glass,
                                    palette = pal,
                                    contrastDock = true,
                                    contentPadding = PaddingValues(0.dp),
                                    modifier = Modifier.size(34.dp)
                                ) {
                                    Icon(painter = painterResource(R.drawable.ic_home), contentDescription = "Home", tint = Color(pal.textPrimary), modifier = Modifier.size(16.dp))
                                }
                            }
                            Spacer(Modifier.width(12.dp))
                            Row(
                                modifier = Modifier
                                    .weight(1f)
                                    .height(36.dp)
                                    .lynxionContrastDockPill(backdrop, glass, pal, cornerRadius = 999.dp)
                                    .padding(horizontal = 12.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Image(
                                    painter = painterResource(R.drawable.ic_shield_check),
                                    contentDescription = "Shields",
                                    colorFilter = ColorFilter.tint(deskShieldTint),
                                    modifier = Modifier.size(18.dp).clickable { activeSheet = ActiveBrowserSheet.SHIELDS }
                                )
                                Spacer(Modifier.width(8.dp))
                                Box(modifier = Modifier.weight(1f), contentAlignment = if (omniboxFocused) Alignment.CenterStart else Alignment.Center) {
                                    if (omniboxField.text.isEmpty()) {
                                        Text(
                                            text = "Search ${storage.settings.searchEngine} or link",
                                            color = Color(pal.textMuted),
                                            fontFamily = LynxionFont,
                                            fontSize = 13.5.sp,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                    }
                                    BasicTextField(
                                        value = omniboxField,
                                        onValueChange = { omniboxField = it },
                                        singleLine = true,
                                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Go),
                                        keyboardActions = KeyboardActions(onGo = {
                                            val input = omniboxField.text
                                            focusManager.clearFocus()
                                            keyboard?.hide()
                                            tab?.let { loadIntoTab(it, storage.resolveOmniboxInput(input)) }
                                        }),
                                        textStyle = TextStyle(
                                            color = Color(pal.textPrimary),
                                            fontFamily = LynxionFont,
                                            fontSize = 13.5.sp,
                                            textAlign = if (omniboxFocused) TextAlign.Start else TextAlign.Center
                                        ),
                                        cursorBrush = SolidColor(Color(pal.accentColor)),
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .focusRequester(omniboxFocusReq)
                                            .onFocusChanged { fs ->
                                                omniboxFocused = fs.isFocused
                                                if (fs.isFocused) {
                                                    val raw = if (tab?.url == "lynxion://newtab") "" else tab?.url ?: ""
                                                    omniboxField = TextFieldValue(raw, TextRange(0, raw.length))
                                                } else {
                                                    omniboxField = TextFieldValue(storage.formatOmniboxLabel(tab?.url ?: ""))
                                                }
                                            }
                                    )
                                }
                            }
                            Spacer(Modifier.width(12.dp))
                            if (storage.settings.mediaPlayerEnabled) {
                                LynxionLiquidPillButton(
                                    onClick = { handleCommand("mediaPlayer") },
                                    backdrop = backdrop, liquidGlass = glass, palette = pal, contrastDock = true,
                                    contentPadding = PaddingValues(0.dp), modifier = Modifier.size(34.dp)
                                ) { Text("♫", color = Color(pal.textPrimary), fontSize = 14.sp) }
                                Spacer(Modifier.width(4.dp))
                            }
                            if (storage.settings.mediaDownloader) {
                                LynxionLiquidPillButton(
                                    onClick = { handleCommand("mediaDownloader") },
                                    backdrop = backdrop, liquidGlass = glass, palette = pal, contrastDock = true,
                                    contentPadding = PaddingValues(0.dp), modifier = Modifier.size(34.dp)
                                ) { Text("⬇", color = Color(pal.textPrimary), fontSize = 14.sp) }
                                Spacer(Modifier.width(4.dp))
                            }
                            LynxionLiquidPillButton(
                                onClick = { activeSheet = ActiveBrowserSheet.MENU },
                                backdrop = backdrop, liquidGlass = glass, palette = pal, contrastDock = true,
                                contentPadding = PaddingValues(0.dp), modifier = Modifier.size(34.dp)
                            ) {
                                Icon(painter = painterResource(R.drawable.ic_menu_two_line), contentDescription = "Menu", tint = Color(pal.textPrimary), modifier = Modifier.size(18.dp))
                            }
                        }

                        // Desktop Row 2: Horizontal Tab Strip + Tab Groups
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .horizontalScroll(rememberScrollState())
                                .padding(start = 10.dp, end = 10.dp, bottom = 6.dp),
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            var lastRenderedGrpId: String? = null
                            tabs.forEach { tItem ->
                                val grp = if (storage.settings.tabGroupsEnabled) tabGroups.firstOrNull { it.id == tItem.groupId } else null
                                if (grp != null && grp.id != lastRenderedGrpId) {
                                    lastRenderedGrpId = grp.id
                                    val gCol = try { Color(android.graphics.Color.parseColor(grp.colorHex)) } catch (_: Exception) { Color(pal.accentColor) }
                                    Row(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(8.dp))
                                            .background(gCol.copy(alpha = 0.24f))
                                            .border(1.dp, gCol.copy(alpha = 0.78f), RoundedCornerShape(8.dp))
                                            .clickable { toggleGroupCollapse(grp.id) }
                                            .padding(horizontal = 8.dp, vertical = 4.dp),
                                        verticalAlignment = Alignment.CenterVertically
                                    ) {
                                        Text(grp.name, color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                                    }
                                }
                                if (grp == null) lastRenderedGrpId = null
                                if (grp != null && grp.collapsed && tItem.id != activeTabId) return@forEach

                                val isAct = tItem.id == activeTabId
                                val gCol = grp?.let { try { Color(android.graphics.Color.parseColor(it.colorHex)) } catch (_: Exception) { Color(pal.accentColor) } }
                                Row(
                                    modifier = Modifier
                                        .widthIn(min = 110.dp, max = 185.dp)
                                        .height(30.dp)
                                        .clip(RoundedCornerShape(9.dp))
                                        .background(
                                            if (isAct) Color(pal.surfaceElevated)
                                            else Color(pal.surface).copy(alpha = 0.42f)
                                        )
                                        .border(
                                            width = if (isAct || gCol != null) 1.dp else 0.6.dp,
                                            color = gCol?.copy(alpha = 0.85f) ?: if (isAct) Color(pal.accentColor).copy(alpha = 0.7f) else Color(pal.border).copy(alpha = 0.5f),
                                            shape = RoundedCornerShape(9.dp)
                                        )
                                        .clickable { switchToTab(tItem.id) }
                                        .padding(horizontal = 9.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Text(
                                        text = tItem.title.ifBlank { if (tItem.isPrivate) "Private" else "New Tab" },
                                        color = if (isAct) Color(pal.textPrimary) else Color(pal.textMuted),
                                        fontFamily = LynxionFont,
                                        fontSize = 12.sp,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis,
                                        modifier = Modifier.weight(1f)
                                    )
                                    Spacer(Modifier.width(6.dp))
                                    Text("×", color = Color(pal.textMuted), fontSize = 14.sp, modifier = Modifier.clickable { closeTab(tItem.id) })
                                }
                            }
                            LynxionLiquidPillButton(
                                onClick = { createNewTab("lynxion://newtab", isPrivate = false, select = true) },
                                backdrop = backdrop, liquidGlass = glass, palette = pal, contrastDock = true,
                                contentPadding = PaddingValues(0.dp), modifier = Modifier.size(30.dp)
                            ) { Text("+", color = Color(pal.textPrimary), fontSize = 16.sp, fontWeight = FontWeight.Bold) }
                        }

                        AnimatedVisibility(visible = omniboxFocused && suggestions.isNotEmpty(), enter = fadeIn(LynxionSprings.Fluid), exit = fadeOut(LynxionSprings.Snappy)) {
                            LazyColumn(
                                modifier = Modifier
                                    .padding(horizontal = 16.dp, vertical = 4.dp)
                                    .widthIn(max = 640.dp)
                                    .fillMaxWidth()
                                    .heightIn(max = 220.dp)
                                    .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 18.dp, elevated = true)
                                    .padding(6.dp)
                            ) {
                                items(suggestions) { rec ->
                                    Column(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .clickable {
                                                focusManager.clearFocus()
                                                keyboard?.hide()
                                                tab?.let { loadIntoTab(it, rec.url) }
                                            }
                                            .padding(horizontal = 12.dp, vertical = 8.dp)
                                    ) {
                                        Text(rec.title, color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                        Text(rec.url, color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                    }
                                }
                            }
                        }
                    }
                }

                // 2. Bounded Web Content + Progress + Chrome Edge/Pull Gestures
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                ) {
                    AndroidView(
                        factory = { geckoView },
                        modifier = Modifier.fillMaxSize()
                    )

                    if (tab != null && tab.isLoading && tab.progress in 1..99) {
                        LinearProgressIndicator(
                            progress = { tab.progress / 100f },
                            color = Color(pal.accentColor),
                            trackColor = Color.Transparent,
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(2.5.dp)
                                .align(Alignment.TopCenter)
                        )
                    }

                    // Chrome Pull-to-Refresh Gesture Zone (top strip when at scroll top)
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(26.dp)
                            .align(Alignment.TopCenter)
                            .pointerInput(tab?.id) {
                                detectVerticalDragGestures(
                                    onDragEnd = {
                                        if (pullRefreshOffset > 90f) reloadActiveTab()
                                        pullRefreshOffset = 0f
                                    },
                                    onDragCancel = { pullRefreshOffset = 0f },
                                    onVerticalDrag = { _, dy ->
                                        if (lastScrollY <= 8) {
                                            pullRefreshOffset = (pullRefreshOffset + dy).coerceIn(0f, 160f)
                                        }
                                    }
                                )
                            }
                    )

                    if (pullRefreshOffset > 12f) {
                        Box(
                            modifier = Modifier
                                .align(Alignment.TopCenter)
                                .padding(top = (pullRefreshOffset * 0.35f).dp)
                                .size(40.dp)
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 20.dp, elevated = true),
                            contentAlignment = Alignment.Center
                        ) {
                            Text(
                                "↻",
                                color = if (pullRefreshOffset > 90f) Color(pal.accentColor) else Color(pal.textPrimary),
                                fontSize = 18.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }

                    // Chrome Left-Edge Back Swipe Gesture
                    Box(
                        modifier = Modifier
                            .width(20.dp)
                            .fillMaxHeight()
                            .align(Alignment.CenterStart)
                            .pointerInput(tab?.id, tab?.canGoBack) {
                                detectHorizontalDragGestures(
                                    onDragEnd = {
                                        if (leftEdgeSwipe > 85f && tab?.canGoBack == true) tab.session.goBack()
                                        leftEdgeSwipe = 0f
                                    },
                                    onDragCancel = { leftEdgeSwipe = 0f },
                                    onHorizontalDrag = { _, dx ->
                                        if (tab?.canGoBack == true) leftEdgeSwipe = (leftEdgeSwipe + dx).coerceIn(0f, 150f)
                                    }
                                )
                            }
                    )
                    if (leftEdgeSwipe > 10f) {
                        Box(
                            modifier = Modifier
                                .align(Alignment.CenterStart)
                                .padding(start = (leftEdgeSwipe * 0.25f).dp)
                                .size(42.dp)
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 21.dp, elevated = true),
                            contentAlignment = Alignment.Center
                        ) {
                            Text("‹", color = if (leftEdgeSwipe > 85f) Color(pal.accentColor) else Color(pal.textPrimary), fontSize = 24.sp, fontWeight = FontWeight.Bold)
                        }
                    }

                    // Chrome Right-Edge Forward Swipe Gesture
                    Box(
                        modifier = Modifier
                            .width(20.dp)
                            .fillMaxHeight()
                            .align(Alignment.CenterEnd)
                            .pointerInput(tab?.id, tab?.canGoForward) {
                                detectHorizontalDragGestures(
                                    onDragEnd = {
                                        if (rightEdgeSwipe > 85f && tab?.canGoForward == true) tab.session.goForward()
                                        rightEdgeSwipe = 0f
                                    },
                                    onDragCancel = { rightEdgeSwipe = 0f },
                                    onHorizontalDrag = { _, dx ->
                                        if (tab?.canGoForward == true) rightEdgeSwipe = (rightEdgeSwipe - dx).coerceIn(0f, 150f)
                                    }
                                )
                            }
                    )
                    if (rightEdgeSwipe > 10f) {
                        Box(
                            modifier = Modifier
                                .align(Alignment.CenterEnd)
                                .padding(end = (rightEdgeSwipe * 0.25f).dp)
                                .size(42.dp)
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 21.dp, elevated = true),
                            contentAlignment = Alignment.Center
                        ) {
                            Text("›", color = if (rightEdgeSwipe > 85f) Color(pal.accentColor) else Color(pal.textPrimary), fontSize = 24.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                }

                // 3. Dedicated Bottom Bar Host (transparent background + invisible boundary separating non-scrolled web content;
                //    hidden only in Desktop Chrome environments where top bar owns controls)
                if (!useDesktopChrome) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(Color.Transparent)
                        .navigationBarsPadding()
                        .imePadding(),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(0.8.dp)
                            .background(Color.Transparent)
                    )

                    // Omnibox Suggestions Sheet
                    AnimatedVisibility(
                        visible = omniboxFocused && suggestions.isNotEmpty(),
                        enter = fadeIn(LynxionSprings.Fluid) + slideInVertically { it / 3 },
                        exit = fadeOut(LynxionSprings.Snappy)
                    ) {
                        LazyColumn(
                            modifier = Modifier
                                .padding(horizontal = 14.dp, vertical = 6.dp)
                                .widthIn(max = 620.dp)
                                .fillMaxWidth()
                                .heightIn(max = 220.dp)
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 20.dp, elevated = true)
                                .padding(6.dp)
                        ) {
                            items(suggestions) { rec ->
                                Column(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clickable {
                                            focusManager.clearFocus()
                                            keyboard?.hide()
                                            tab?.let { loadIntoTab(it, rec.url) }
                                        }
                                        .padding(horizontal = 12.dp, vertical = 8.dp)
                                ) {
                                    Text(rec.title, color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                    Text(rec.url, color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                }
                            }
                        }
                    }

                    // Find in Page Bar
                    AnimatedVisibility(visible = findBarVisible, enter = fadeIn(LynxionSprings.Fluid) + slideInVertically { it / 2 }, exit = fadeOut(LynxionSprings.Snappy)) {
                        Row(
                            modifier = Modifier
                                .padding(horizontal = 14.dp, vertical = 6.dp)
                                .widthIn(max = 620.dp)
                                .fillMaxWidth()
                                .height(44.dp)
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 22.dp, elevated = true)
                                .padding(horizontal = 14.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Box(modifier = Modifier.weight(1f)) {
                                if (findQuery.isEmpty()) Text("Find in page...", color = Color(pal.textMuted), fontFamily = LynxionFont, fontSize = 13.5.sp)
                                BasicTextField(
                                    value = findQuery,
                                    onValueChange = {
                                        findQuery = it
                                        if (it.isNotEmpty()) tab?.session?.finder?.find(it, 0) else tab?.session?.finder?.clear()
                                    },
                                    singleLine = true,
                                    textStyle = TextStyle(color = Color(pal.textPrimary), fontFamily = LynxionFont, fontSize = 13.5.sp),
                                    cursorBrush = SolidColor(Color(pal.accentColor)),
                                    modifier = Modifier.fillMaxWidth().focusRequester(findFocusReq)
                                )
                            }
                            Text("↑", color = Color(pal.textPrimary), fontSize = 17.sp, modifier = Modifier.clickable { if (findQuery.isNotEmpty()) tab?.session?.finder?.find(findQuery, GeckoSession.FINDER_FIND_BACKWARDS) }.padding(horizontal = 8.dp))
                            Text("↓", color = Color(pal.textPrimary), fontSize = 17.sp, modifier = Modifier.clickable { if (findQuery.isNotEmpty()) tab?.session?.finder?.find(findQuery, 0) }.padding(horizontal = 8.dp))
                            Text("×", color = Color(pal.textMuted), fontSize = 19.sp, modifier = Modifier.clickable {
                                findBarVisible = false; findQuery = ""; tab?.session?.finder?.clear(); keyboard?.hide()
                            }.padding(start = 6.dp))
                        }
                    }

                    // Floating Bottom Dock: NO surrounding outer border/box; subtle contrast glass pills on Omnibar, Tabs & Menu
                    val dockPadV by animateDpAsState(if (dev.isPhoneLandscape || isDockCompact) 5.dp else 8.dp, animationSpec = LynxionSprings.MorphDp, label = "dockPadV")
                    val pillH by animateDpAsState(if (isDockCompact) 38.dp else 44.dp, animationSpec = LynxionSprings.MorphDp, label = "pillH")
                    val dockMod = if (dev.isTabletOrUnfolded) Modifier.widthIn(max = dockMaxWidthDp.dp).fillMaxWidth() else Modifier.fillMaxWidth()

                    Row(
                        modifier = dockMod
                            .padding(horizontal = 12.dp, vertical = dockPadV)
                            .padding(4.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        val host = if (tab != null && tab.url.startsWith("http")) Uri.parse(tab.url).host ?: "" else ""
                        val sitePaused = host.isNotEmpty() && storage.isHostShieldsPaused(host)
                        val shieldTint = when {
                            tab?.isPrivate == true -> Color(0xFFA855F7)
                            !storage.settings.adblockEnabled || storage.settings.adblockLevel == "off" || sitePaused -> Color(0xFF71717A)
                            tab?.url?.startsWith("http://") == true -> Color(0xFFF59E0B)
                            else -> Color(0xFF22C55E)
                        }

                        // Inner Pill URL Bar with subtle black/white contrast + Liquid Glass Blur
                        Row(
                            modifier = Modifier
                                .weight(1f)
                                .height(pillH)
                                .offset { IntOffset((omniboxDragX * 0.25f).roundToInt(), 0) }
                                .pointerInput(tab?.id, tabs.size, omniboxFocused) {
                                    if (!omniboxFocused) {
                                        detectHorizontalDragGestures(
                                            onDragEnd = {
                                                if (omniboxDragX > 80f) switchAdjacentTab(-1)
                                                else if (omniboxDragX < -80f) switchAdjacentTab(+1)
                                                omniboxDragX = 0f
                                            },
                                            onDragCancel = { omniboxDragX = 0f },
                                            onHorizontalDrag = { _, dx -> omniboxDragX = (omniboxDragX + dx).coerceIn(-220f, 220f) }
                                        )
                                    }
                                }
                                .pointerInput(tab?.id, omniboxFocused) {
                                    if (!omniboxFocused) {
                                        detectVerticalDragGestures(
                                            onDragEnd = {
                                                if (omniboxDragY < -75f) openTabGrid()
                                                omniboxDragY = 0f
                                            },
                                            onDragCancel = { omniboxDragY = 0f },
                                            onVerticalDrag = { _, dy -> omniboxDragY += dy }
                                        )
                                    }
                                }
                                .lynxionContrastDockPill(backdrop, glass, pal, cornerRadius = 999.dp)
                                .padding(horizontal = 12.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            if (!isDockCompact) {
                                Image(
                                    painter = painterResource(R.drawable.ic_shield_check),
                                    contentDescription = "Shields",
                                    colorFilter = ColorFilter.tint(shieldTint),
                                    modifier = Modifier
                                        .size(22.dp)
                                        .clickable { activeSheet = ActiveBrowserSheet.SHIELDS }
                                )
                                Spacer(Modifier.width(6.dp))
                                if (storage.settings.showHomeButton) {
                                    Icon(
                                        painter = painterResource(R.drawable.ic_home),
                                        contentDescription = "Home",
                                        tint = Color(pal.textPrimary),
                                        modifier = Modifier
                                            .size(20.dp)
                                            .clickable { tab?.let { loadIntoTab(it, "lynxion://newtab") } }
                                    )
                                    Spacer(Modifier.width(6.dp))
                                }
                            }

                            Box(modifier = Modifier.weight(1f), contentAlignment = if (omniboxFocused) Alignment.CenterStart else Alignment.Center) {
                                if (omniboxField.text.isEmpty()) {
                                    Text(
                                        text = "Search ${storage.settings.searchEngine} or link",
                                        color = Color(pal.textMuted),
                                        fontFamily = LynxionFont,
                                        fontSize = 14.sp,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                                BasicTextField(
                                    value = omniboxField,
                                    onValueChange = { omniboxField = it },
                                    singleLine = true,
                                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Go),
                                    keyboardActions = KeyboardActions(onGo = {
                                        val input = omniboxField.text
                                        focusManager.clearFocus()
                                        keyboard?.hide()
                                        tab?.let { loadIntoTab(it, storage.resolveOmniboxInput(input)) }
                                    }),
                                    textStyle = TextStyle(
                                        color = Color(pal.textPrimary),
                                        fontFamily = LynxionFont,
                                        fontSize = 14.5.sp,
                                        textAlign = if (omniboxFocused) TextAlign.Start else TextAlign.Center
                                    ),
                                    cursorBrush = SolidColor(Color(pal.accentColor)),
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .focusRequester(omniboxFocusReq)
                                        .onFocusChanged { fs ->
                                            omniboxFocused = fs.isFocused
                                            if (fs.isFocused) {
                                                isDockCompact = false
                                                val raw = if (tab?.url == "lynxion://newtab") "" else tab?.url ?: ""
                                                omniboxField = TextFieldValue(raw, TextRange(0, raw.length))
                                            } else {
                                                omniboxField = TextFieldValue(storage.formatOmniboxLabel(tab?.url ?: ""))
                                            }
                                        }
                                )
                            }
                        }

                        if (!isDockCompact) {
                            Spacer(Modifier.width(6.dp))
                            LynxionLiquidPillButton(
                                onClick = { openTabGrid() },
                                backdrop = backdrop,
                                liquidGlass = glass,
                                palette = pal,
                                contrastDock = true,
                                contentPadding = PaddingValues(0.dp),
                                modifier = Modifier.size(pillH)
                            ) {
                                Icon(
                                    painter = painterResource(R.drawable.ic_tab_grid_4),
                                    contentDescription = "Tabs",
                                    tint = Color(pal.textPrimary),
                                    modifier = Modifier.size(20.dp)
                                )
                            }
                        }

                        Spacer(Modifier.width(6.dp))
                        LynxionLiquidPillButton(
                            onClick = { isDockCompact = false; activeSheet = ActiveBrowserSheet.MENU },
                            backdrop = backdrop,
                            liquidGlass = glass,
                            palette = pal,
                            contrastDock = true,
                            contentPadding = PaddingValues(0.dp),
                            modifier = Modifier.size(pillH)
                        ) {
                            Icon(
                                painter = painterResource(R.drawable.ic_menu_two_line),
                                contentDescription = "Menu",
                                tint = Color(pal.textPrimary),
                                modifier = Modifier.size(21.dp)
                            )
                        }
                    }
                }
                }
            }

            // 4. Full-screen Responsive Tab Grid Overlay with Chrome Swipe-to-Close Cards & Tab Groups
            val density = resources.displayMetrics.density
            TabGridOverlayCompose(
                visible = tabGridOpen,
                tabs = tabs.toList(),
                tabGroups = tabGroups.toList(),
                tabGroupsEnabled = storage.settings.tabGroupsEnabled,
                activeTabId = activeTabId,
                columns = dev.tabColumns(storage.settings.tabGridColumns),
                cardHeightDp = (dev.tabCardHeightPx(density) / density).roundToInt(),
                backdrop = backdrop,
                liquidGlass = glass,
                palette = pal,
                onSelectTab = { switchToTab(it.id); tabGridOpen = false },
                onCloseTab = { closeTab(it.id) },
                onNewTab = { priv -> tabGridOpen = false; createNewTab("lynxion://newtab", isPrivate = priv, select = true) },
                onCreateGroup = { tid -> createGroupAndAssign(tid) },
                onToggleGroupCollapse = { gid -> toggleGroupCollapse(gid) },
                onCycleTabGroup = { tid -> cycleTabGroup(tid) },
                onDismiss = { tabGridOpen = false }
            )

            // 5. All Kyant0 Liquid Glass Sheets / Popups (Shields, Menu, Command Palette, Media)
            BrowserSheetsOverlay(
                activeSheet = activeSheet,
                backdrop = backdrop,
                liquidGlass = glass,
                palette = pal,
                tab = tab,
                storage = storage,
                rev = _rev,
                tabs = tabs.toList(),
                activeMedia = activeMediaInfo,
                detectedMediaOptions = detectedMediaOptions.toList(),
                onDismiss = { activeSheet = ActiveBrowserSheet.NONE },
                onMutateSettings = { applyRuntimePreferences(); uiRevision++ },
                onCommand = { cmd -> handleCommand(cmd) },
                onSelectTab = { id -> switchToTab(id) },
                onNavigate = { u -> tab?.let { loadIntoTab(it, u) } },
                onDownloadUrl = { u -> startAndroidDownload(u) },
                onMediaAction = { act -> dispatchMediaActionToActiveTab(act) }
            )
        }
    }
}
