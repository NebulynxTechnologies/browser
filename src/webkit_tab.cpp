#include "webkit_tab.h"
#include "favicon_cache.h"
#include "gecko_tab.h"
#include "lynxion_pages.h"

#include <WebKit/WKAuthenticationChallenge.h>
#include <WebKit/WKAuthenticationDecisionListener.h>
#include <WebKit/WKContextConfigurationRef.h>
#include <WebKit/WKContextDownloadClient.h>
#include <WebKit/WKContextMenuItem.h>
#include <WebKit/WKContextMenuItemTypes.h>
#include <WebKit/WKCookieManager.h>
#include <WebKit/WKCredential.h>
#include <WebKit/WKDownloadRef.h>
#include <WebKit/WKErrorRef.h>
#include <WebKit/WKFrame.h>
#include <WebKit/WKFrameInfoRef.h>
#include <WebKit/WKHTTPCookieStoreRef.h>
#include <WebKit/WKInspector.h>
#include <WebKit/WKNavigationActionRef.h>
#include <WebKit/WKNavigationResponseRef.h>
#include <WebKit/WKPageContextMenuClient.h>
#include <WebKit/WKPageFullScreenClient.h>
#include <WebKit/WKPageNavigationClient.h>
#include <WebKit/WKPagePrivate.h>
#include <WebKit/WKPageStateClient.h>
#include <WebKit/WKPageUIClient.h>
#include <WebKit/WKPreferencesRefPrivate.h>
#include <WebKit/WKProtectionSpace.h>
#include <WebKit/WKProtectionSpaceCurl.h>
#include <WebKit/WKScriptMessageRef.h>
#include <WebKit/WKSecurityOriginRef.h>
#include <WebKit/WKURLRequest.h>
#include <WebKit/WKURLResponse.h>
#include <WebKit/WKUserContentControllerRef.h>
#include <WebKit/WKUserScriptRef.h>
#include <WebKit/WKWebsiteDataStoreConfigurationRef.h>
#include <WebKit/WKWebsiteDataStoreRef.h>

#include <wincrypt.h>
#include <wininet.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace lynxion {

std::wstring wkStringToWide(WKStringRef str) {
    if (!str) return {};
    size_t maxLen = WKStringGetMaximumUTF8CStringSize(str);
    if (maxLen == 0) return {};
    std::string buf(maxLen, '\0');
    size_t actual = WKStringGetUTF8CString(str, buf.data(), buf.size());
    if (actual > 0 && buf[actual - 1] == '\0') {
        buf.resize(actual - 1);
    } else {
        buf.resize(actual);
    }
    return utf8ToWide(buf);
}

std::wstring wkUrlToWide(WKURLRef url) {
    if (!url) return {};
    WKStringRef str = WKURLCopyString(url);
    std::wstring result = wkStringToWide(str);
    if (str) WKRelease(str);
    return result;
}

static json::Value wkTypeToJson(WKTypeRef obj) {
    if (!obj) return json::Value(nullptr);
    WKTypeID tid = WKGetTypeID(obj);
    if (tid == WKStringGetTypeID()) {
        return json::Value(wideToUtf8(wkStringToWide(static_cast<WKStringRef>(obj))));
    }
    if (tid == WKBooleanGetTypeID()) {
        return json::Value(WKBooleanGetValue(static_cast<WKBooleanRef>(obj)));
    }
    if (tid == WKDoubleGetTypeID()) {
        return json::Value(WKDoubleGetValue(static_cast<WKDoubleRef>(obj)));
    }
    if (tid == WKUInt64GetTypeID()) {
        return json::Value(WKUInt64GetValue(static_cast<WKUInt64Ref>(obj)));
    }
    if (tid == WKArrayGetTypeID()) {
        auto arrRef = static_cast<WKArrayRef>(obj);
        size_t n = WKArrayGetSize(arrRef);
        json::Array arr;
        arr.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            arr.push_back(wkTypeToJson(WKArrayGetItemAtIndex(arrRef, i)));
        }
        return json::Value(std::move(arr));
    }
    if (tid == WKDictionaryGetTypeID()) {
        auto dictRef = static_cast<WKDictionaryRef>(obj);
        json::Object out;
        WKArrayRef keys = WKDictionaryCopyKeys(dictRef);
        if (keys) {
            size_t n = WKArrayGetSize(keys);
            for (size_t i = 0; i < n; ++i) {
                WKTypeRef kItem = WKArrayGetItemAtIndex(keys, i);
                if (kItem && WKGetTypeID(kItem) == WKStringGetTypeID()) {
                    auto kWk = static_cast<WKStringRef>(kItem);
                    std::string kStr = wideToUtf8(wkStringToWide(kWk));
                    out[std::move(kStr)] = wkTypeToJson(WKDictionaryGetItemForKey(dictRef, kWk));
                }
            }
            WKRelease(keys);
        }
        return json::Value(std::move(out));
    }
    return json::Value(nullptr);
}

static WKStringRef makeWkStr(const std::wstring& w) {
    return WKStringCreateWithUTF8CString(wideToUtf8(w).c_str());
}

WebKitEngine::WebKitEngine(
    BrowserState* state, AdblockEngine* adblock, ExtensionManager* extensions, TabEventSink* sink)
    : m_state(state), m_adblock(adblock), m_extensions(extensions), m_sink(sink) {

    const auto& s = m_state->settings();

    if (s.saveCookiesAndData && !m_state->isIncognito()) {
        WKWebsiteDataStoreConfigurationRef storeConf = WKWebsiteDataStoreConfigurationCreate();
        fs::path wkDir(m_state->webkitDataDir());

        auto setDir = [&](auto setter, const wchar_t* sub) {
            WKStringRef str = makeWkStr((wkDir / sub).wstring());
            setter(storeConf, str);
            WKRelease(str);
        };
        setDir(WKWebsiteDataStoreConfigurationSetNetworkCacheDirectory, L"cache");
        setDir(WKWebsiteDataStoreConfigurationSetLocalStorageDirectory, L"localstorage");
        setDir(WKWebsiteDataStoreConfigurationSetIndexedDBDatabaseDirectory, L"indexeddb");
        setDir(WKWebsiteDataStoreConfigurationSetGeneralStorageDirectory, L"storage");
        setDir(WKWebsiteDataStoreConfigurationSetCacheStorageDirectory, L"cachestorage");
        setDir(WKWebsiteDataStoreConfigurationSetResourceLoadStatisticsDirectory, L"resourcestats");
        setDir(WKWebsiteDataStoreConfigurationSetServiceWorkerRegistrationDirectory, L"sw");
        setDir(WKWebsiteDataStoreConfigurationSetCookieStorageFile, L"cookies.txt");

        m_dataStore = WKWebsiteDataStoreCreateWithConfiguration(storeConf);
        WKRelease(storeConf);
    } else {
        m_dataStore = WKWebsiteDataStoreCreateNonPersistentDataStore();
    }

    WKWebsiteDataStoreSetResourceLoadStatisticsEnabled(m_dataStore, true);

    WKContextConfigurationRef ctxConf = WKContextConfigurationCreate();
    // Single shared WebProcess model prevents WinCairo multi-tab crashes/hangs at 4+ tabs
    WKContextConfigurationSetProcessSwapsOnNavigation(ctxConf, false);
    WKContextConfigurationSetUsesWebProcessCache(ctxConf, false);
    WKContextConfigurationSetPrewarmsProcessesAutomatically(ctxConf, false);
    m_context = WKContextCreateWithConfiguration(ctxConf);
    WKRelease(ctxConf);
    WKContextSetCacheModel(m_context, kWKCacheModelPrimaryWebBrowser);

    WKContextDownloadClientV1 dlClient{};
    dlClient.base.version = 1;
    dlClient.base.clientInfo = this;
    dlClient.didStart = onDownloadDidStart;
    dlClient.didReceiveData = onDownloadDidReceiveData;
    dlClient.decideDestinationWithSuggestedFilename = onDecideDownloadDest;
    dlClient.didFinish = onDownloadDidFinish;
    dlClient.didFail = onDownloadDidFail;
    WKContextSetDownloadClient(m_context, &dlClient.base);

    m_preferences = WKPreferencesCreate();
    WKPreferencesSetDeveloperExtrasEnabled(m_preferences, true);
    WKPreferencesSetLoadsImagesAutomatically(m_preferences, true);
    WKPreferencesSetLocalStorageEnabled(m_preferences, s.saveCookiesAndData);
    WKPreferencesSetDatabasesEnabled(m_preferences, s.saveCookiesAndData);

    m_userContentController = WKUserContentControllerCreate();
    WKStringRef handlerName = WKStringCreateWithUTF8CString("lynxion");
    WKUserContentControllerAddScriptMessageHandler(m_userContentController, handlerName, onScriptMessage, this);
    WKRelease(handlerName);

    m_mediaBridge = std::make_unique<MediaBridge>();
    m_mediaBridge->start();

    applySettingsAndRebuildScripts();
}

WebKitEngine::~WebKitEngine() {
    m_sink = nullptr;
    m_activeDownloads.clear();
    if (m_mediaBridge) {
        m_mediaBridge->stop();
        m_mediaBridge.reset();
    }
    if (m_context) {
        WKContextSetDownloadClient(m_context, nullptr);
    }
    if (m_userContentController) {
        WKUserContentControllerRemoveAllUserMessageHandlers(m_userContentController);
        WKRelease(m_userContentController);
    }
    if (m_preferences) WKRelease(m_preferences);
    if (m_context) WKRelease(m_context);
    if (m_dataStore) WKRelease(m_dataStore);
}

WKPageConfigurationRef WebKitEngine::createPageConfiguration() const {
    WKPageConfigurationRef conf = WKPageConfigurationCreate();
    WKPageConfigurationSetWebsiteDataStore(conf, m_dataStore);
    WKPageConfigurationSetContext(conf, m_context);
    WKPageConfigurationSetPreferences(conf, m_preferences);
    if (m_userContentController) {
        WKPageConfigurationSetUserContentController(conf, m_userContentController);
    }
    return conf;
}

void WebKitEngine::applySettingsAndRebuildScripts() {
    if (!m_state || !m_adblock) return;
    const auto& s = m_state->settings();

    m_adblock->rebuild(s);

    if (m_preferences) {
        bool incognito = m_state->isIncognito();
        WKPreferencesSetJavaScriptEnabled(m_preferences, s.javascriptEnabled);
        WKPreferencesSetLocalStorageEnabled(m_preferences, !incognito && s.saveCookiesAndData);
        WKPreferencesSetDatabasesEnabled(m_preferences, !incognito && s.saveCookiesAndData);
        WKPreferencesSetCookieEnabled(m_preferences, s.cookiePolicy != "block_all");
        WKPreferencesSetLoadsImagesAutomatically(m_preferences, s.loadsImages);
        WKPreferencesSetDeveloperExtrasEnabled(m_preferences, s.developerExtras);
        WKPreferencesSetAsynchronousSpellCheckingEnabled(m_preferences, s.spellCheckEnabled);
        WKPreferencesSetMediaDevicesEnabled(m_preferences, !s.blockBatteryAndSensors);

        // Video playback (non-DRM MSE/inline/PiP/Fullscreen always ready) + gated DRM experiment
        WKPreferencesSetMediaSourceEnabled(m_preferences, true);
        WKPreferencesSetMediaCapabilitiesEnabled(m_preferences, true);
        WKPreferencesSetMediaPlaybackAllowsInline(m_preferences, true);
        WKPreferencesSetAllowsPictureInPictureMediaPlayback(m_preferences, true);
        WKPreferencesSetFullScreenEnabled(m_preferences, true);
        WKPreferencesSetMediaPreloadingEnabled(m_preferences, true);
        WKPreferencesSetRequestVideoFrameCallbackEnabled(m_preferences, true);
        WKPreferencesSetAllowMediaContentTypesRequiringHardwareSupportAsFallback(m_preferences, true);
        WKPreferencesSetLegacyEncryptedMediaAPIEnabled(m_preferences, s.drmSupport);

        // Smooth scrolling, multi-tab process suppression & Web Extensions (WebGL/JS/Flash)
        WKPreferencesSetThreadedScrollingEnabled(m_preferences, s.smoothScrolling);
        WKPreferencesSetPageVisibilityBasedProcessSuppressionEnabled(m_preferences, s.backgroundTabThrottling);
        WKPreferencesSetWebGLEnabled(m_preferences, s.webExtensionsPerf);
        WKPreferencesSetJavaScriptRuntimeFlags(m_preferences, kWKJavaScriptRuntimeFlagsAllEnabled);
        WKPreferencesSetCSSTransformStyleSeparatedEnabled(m_preferences, true);
        WKPreferencesSetAcceleratedCompositingEnabled(m_preferences, false);

        WKPreferencesSetMinimumFontSize(m_preferences, static_cast<uint32_t>(std::max(0, s.minimumFontSize)));
        WKPreferencesSetDefaultFontSize(m_preferences, 16);
        WKPreferencesSetDefaultFixedFontSize(m_preferences, 13);
        WKPreferencesSetShouldAllowUserInstalledFonts(m_preferences, true);

        const std::string& chosen = s.defaultFontFamily;
        bool useSystemWebFonts = chosen.empty() || chosen == "system" || chosen == "Outfit";
        std::string stdFont = useSystemWebFonts ? "Times New Roman" : chosen;
        std::string sansFont = useSystemWebFonts ? "Arial" : (chosen == "Georgia" ? "Arial" : chosen);
        std::string serifFont = (!useSystemWebFonts && chosen == "Georgia") ? "Georgia" : "Times New Roman";

        auto setFont = [&](auto setter, const std::string& val) {
            WKStringRef f = WKStringCreateWithUTF8CString(val.c_str());
            setter(m_preferences, f);
            WKRelease(f);
        };
        setFont(WKPreferencesSetStandardFontFamily, stdFont);
        setFont(WKPreferencesSetSerifFontFamily, serifFont);
        setFont(WKPreferencesSetSansSerifFontFamily, sansFont);
        setFont(WKPreferencesSetFixedFontFamily, "Consolas");
    }

    if (m_dataStore) {
        if (WKHTTPCookieStoreRef cookieStore = WKWebsiteDataStoreGetHTTPCookieStore(m_dataStore)) {
            WKHTTPCookieAcceptPolicy pol = kWKHTTPCookieAcceptPolicyOnlyFromMainDocumentDomain;
            if (s.cookiePolicy == "allow_all") pol = kWKHTTPCookieAcceptPolicyAlways;
            else if (s.cookiePolicy == "block_all") pol = kWKHTTPCookieAcceptPolicyNever;
            WKHTTPCookieStoreSetHTTPCookieAcceptPolicy(cookieStore, pol, nullptr, nullptr);
        }
    }

    rebuildUserScripts();
}

void WebKitEngine::clearCookiesAndSiteData(bool clearStorageDirs) {
    if (m_dataStore) {
        if (WKHTTPCookieStoreRef cookieStore = WKWebsiteDataStoreGetHTTPCookieStore(m_dataStore)) {
            WKHTTPCookieStoreDeleteAllCookies(cookieStore, nullptr, nullptr);
        }
    }
    if (clearStorageDirs && m_state) {
        m_state->clearWebkitProfileStorageDirs();
    }
}

void WebKitEngine::rebuildUserScripts() {
    if (!m_userContentController || !m_state || !m_adblock || !m_extensions) return;
    WKUserContentControllerRemoveAllUserScripts(m_userContentController);

    auto addScript = [&](const std::string& srcStr, _WKUserScriptInjectionTime when, bool mainOnly) {
        if (srcStr.empty()) return;
        WKStringRef src = WKStringCreateWithUTF8CString(srcStr.c_str());
        WKUserScriptRef script = WKUserScriptCreateWithSource(src, when, mainOnly);
        WKUserContentControllerAddUserScript(m_userContentController, script);
        WKRelease(script);
        WKRelease(src);
    };

    // 1. Brave/Opera/uBlock Shields + LibreWolf anti-fingerprinting (at document start, all frames)
    addScript(m_adblock->buildDocumentStartScript(m_state->settings()), kWKInjectAtDocumentStart, false);

    // 2. Experimental Chrome extensions document_start
    addScript(m_extensions->buildContentScriptBundle(*m_state, true), kWKInjectAtDocumentStart, false);

    // 3. Firefox Reader View + Favicon extractor (document end, main frame)
    addScript(pageUtilitiesScriptSource(), kWKInjectAtDocumentEnd, true);

    // 4. Experimental Chrome extensions document_end / document_idle
    addScript(m_extensions->buildContentScriptBundle(*m_state, false), kWKInjectAtDocumentEnd, false);

    // 5. Experimental Chrome Web Store "Add to Lynxion" integration
    addScript(m_extensions->buildChromeWebStoreScript(*m_state), kWKInjectAtDocumentEnd, true);

    // 6. Native WebKit Video Playback bridge (YouTube H.264+AAC remux + HTML5 MP4 recovery, all frames)
    if (uint16_t mPort = mediaPort()) {
        addScript(buildVideoPlaybackScript(mPort), kWKInjectAtDocumentEnd, false);
    }

    // 7. Gecko Compatibility Layer when Web Engine / Gecko mode is active
    if (m_state->settings().multiEngineSwitching) {
        addScript(GeckoRuntime::geckoCompatScriptSource(), kWKInjectAtDocumentStart, false);
    }
}

void WebKitEngine::onScriptMessage(WKScriptMessageRef message, WKCompletionListenerRef reply, const void* context) {
    auto* self = const_cast<WebKitEngine*>(static_cast<const WebKitEngine*>(context));
    if (!self || !message) {
        if (reply) WKCompletionListenerComplete(reply, nullptr);
        return;
    }

    json::Value payload = wkTypeToJson(WKScriptMessageGetBody(message));
    WKFrameInfoRef frameInfo = WKScriptMessageGetFrameInfo(message);
    WKPageRef srcPage = frameInfo ? WKFrameInfoGetPage(frameInfo) : nullptr;

    if (self->m_sink) {
        self->m_sink->onBridgeMessage(srcPage, payload, reply);
    } else if (reply) {
        WKCompletionListenerComplete(reply, nullptr);
    }
}

void WebKitEngine::onDownloadDidStart(WKContextRef, WKDownloadRef, const void*) {}

WKStringRef WebKitEngine::onDecideDownloadDest(
    WKContextRef, WKDownloadRef download, WKStringRef filename, bool* allowOverwrite, const void* clientInfo) {
    auto* self = const_cast<WebKitEngine*>(static_cast<const WebKitEngine*>(clientInfo));
    std::wstring fname = wkStringToWide(filename);
    if (fname.empty()) fname = L"download.bin";

    std::wstring dir = self->m_state ? self->m_state->downloadsDefaultDir() : L".";
    fs::path dest = fs::path(dir) / fname;
    int counter = 1;
    std::wstring stem = dest.stem().wstring();
    std::wstring ext = dest.extension().wstring();
    while (fs::exists(dest)) {
        dest = fs::path(dir) / (stem + L" (" + std::to_wstring(counter++) + L")" + ext);
    }
    if (allowOverwrite) *allowOverwrite = true;

    std::string urlStr;
    if (WKURLRequestRef req = WKDownloadCopyRequest(download)) {
        if (WKURLRef u = WKURLRequestCopyURL(req)) {
            urlStr = wideToUtf8(wkUrlToWide(u));
            WKRelease(u);
        }
        WKRelease(req);
    }
    if (self->m_state) {
        uint64_t id = self->m_state->beginDownload(wideToUtf8(dest.filename().wstring()), urlStr, wideToUtf8(dest.wstring()));
        self->m_activeDownloads[download] = id;
    }
    if (self->m_sink) self->m_sink->onDownloadUpdated();
    return makeWkStr(dest.wstring());
}

void WebKitEngine::onDownloadDidReceiveData(
    WKContextRef, WKDownloadRef download, uint64_t length, const void* clientInfo) {
    auto* self = const_cast<WebKitEngine*>(static_cast<const WebKitEngine*>(clientInfo));
    auto it = self->m_activeDownloads.find(download);
    if (it != self->m_activeDownloads.end() && self->m_state) {
        uint64_t cur = 0;
        for (const auto& d : self->m_state->downloads()) {
            if (d.id == it->second) {
                cur = d.bytesReceived + length;
                break;
            }
        }
        self->m_state->updateDownloadProgress(it->second, cur, 0);
        ULONGLONG now = GetTickCount64();
        if (self->m_sink && (now - self->m_lastDlNotifyTick >= 220)) {
            self->m_lastDlNotifyTick = now;
            self->m_sink->onDownloadUpdated();
        }
    }
}

void WebKitEngine::onDownloadDidFinish(WKContextRef, WKDownloadRef download, const void* clientInfo) {
    auto* self = const_cast<WebKitEngine*>(static_cast<const WebKitEngine*>(clientInfo));
    auto it = self->m_activeDownloads.find(download);
    if (it != self->m_activeDownloads.end() && self->m_state) {
        self->m_state->finishDownload(it->second, true);
        self->m_activeDownloads.erase(it);
        if (self->m_sink) self->m_sink->onDownloadUpdated();
    }
}

void WebKitEngine::onDownloadDidFail(WKContextRef, WKDownloadRef download, WKErrorRef, const void* clientInfo) {
    auto* self = const_cast<WebKitEngine*>(static_cast<const WebKitEngine*>(clientInfo));
    auto it = self->m_activeDownloads.find(download);
    if (it != self->m_activeDownloads.end() && self->m_state) {
        self->m_state->finishDownload(it->second, false);
        self->m_activeDownloads.erase(it);
        if (self->m_sink) self->m_sink->onDownloadUpdated();
    }
}

WebKitTab::WebKitTab(
    uint64_t id,
    HWND parentHwnd,
    WebKitEngine* engine,
    WKPageConfigurationRef config,
    RECT initialBounds,
    double scaleFactor,
    TabEventSink* sink,
    bool forceWebKit)
    : m_id(id)
    , m_parentHwnd(parentHwnd)
    , m_engine(engine)
    , m_sink(sink)
    , m_config(config)
    , m_lastBounds(initialBounds) {

    if (m_config) WKRetain(m_config);

    m_view = WKViewCreate(initialBounds, config, parentHwnd);
    WKViewSetIsInWindow(m_view, true);

    std::string initialEngine = "webkit";
    if (!forceWebKit && engine && engine->state() && engine->state()->settings().multiEngineSwitching) {
        initialEngine = engine->state()->settings().browserEngine;
        if (initialEngine != "webkit" && initialEngine != "chromium" && initialEngine != "gecko") {
            initialEngine = "webkit";
        }
    }
    m_activeEngine = initialEngine;

    if (initialEngine == "chromium" && ChromiumView::isAvailable()) {
        auto alive = m_alive;
        ChromiumCallbacks cb;
        cb.onStateChanged = [this, alive]() {
            if (alive->load() && m_sink) m_sink->onTabStateChanged(m_id);
        };
        cb.onBridgeMessage = [this, alive](const std::string& jsonStr) {
            if (!alive->load() || !m_sink) return;
            json::Value payload;
            if (json::parse(jsonStr, payload) && payload.isObject()) {
                m_sink->onBridgeMessage(nullptr, payload, nullptr);
            }
        };
        cb.onNavigationFailed = [this, alive](bool isOffline, const std::string& failUrl, int errCode) {
            if (!alive->load()) return;
            loadRawHtml(
                buildOfflineErrorHtml(failUrl, isOffline, "WV2_" + std::to_string(errCode), "Chromium navigation failed"),
                utf8ToWide(failUrl), L"Connection Error");
        };
        m_chromium = std::make_unique<ChromiumView>(
            parentHwnd, initialBounds, engine->state()->activeProfileDir(),
            engine->state()->isIncognito(), std::move(cb));
        if (HWND wkHwnd = WKViewGetWindow(m_view)) ShowWindow(wkHwnd, SW_HIDE);
    }

    WKPageRef p = page();
    {
        std::string uaStr = (m_activeEngine == "gecko")
            ? GeckoRuntime::userAgentString()
            : "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
              "(KHTML, like Gecko) Version/18.2 Safari/605.1.15";
        WKStringRef ua = WKStringCreateWithUTF8CString(uaStr.c_str());
        WKPageSetCustomUserAgent(p, ua);
        WKRelease(ua);
    }
    setScaleFactor(scaleFactor);
    bool lightUi = (m_engine && m_engine->state()) ? m_engine->state()->settings().lightUi : false;
    WKPageSetUseDarkAppearanceForTesting(p, !lightUi);
    if (m_engine && m_engine->state() && std::abs(m_engine->state()->settings().defaultPageZoom - 1.0) > 0.01) {
        WKPageSetPageZoomFactor(p, m_engine->state()->settings().defaultPageZoom);
    }

    WKPageNavigationClientV3 navClient{};
    navClient.base.version = 3;
    navClient.base.clientInfo = this;
    navClient.decidePolicyForNavigationAction = decidePolicyForNavigationAction;
    navClient.decidePolicyForNavigationResponse = decidePolicyForNavigationResponse;
    navClient.didStartProvisionalNavigation = didStartProvisionalNavigation;
    navClient.didFinishNavigation = didFinishNavigation;
    navClient.didFailNavigation = didFailNavigation;
    navClient.didFailProvisionalNavigation = didFailProvisionalNavigation;
    navClient.didFailProvisionalLoadInSubframe = didFailProvisionalLoadInSubframe;
    navClient.didReceiveAuthenticationChallenge = didReceiveAuthenticationChallenge;
    navClient.webProcessDidCrash = webProcessDidCrash;
    navClient.webProcessDidTerminate = webProcessDidTerminate;
    WKPageSetPageNavigationClient(p, &navClient.base);

    WKPageUIClientV13 uiClient{};
    uiClient.base.version = 13;
    uiClient.base.clientInfo = this;
    uiClient.createNewPage = createNewPage;
    uiClient.close = closePage;
    uiClient.didNotHandleKeyEvent = didNotHandleKeyEvent;
    uiClient.getWindowFrame = getWindowFrame;
    uiClient.runJavaScriptAlert = runJavaScriptAlert;
    uiClient.runJavaScriptConfirm = runJavaScriptConfirm;
    uiClient.runJavaScriptPrompt = runJavaScriptPrompt;
    WKPageSetPageUIClient(p, &uiClient.base);

    WKPageStateClientV0 stateClient{};
    stateClient.base.version = 0;
    stateClient.base.clientInfo = this;
    stateClient.didChangeTitle = didChangeTitle;
    stateClient.didChangeActiveURL = didChangeActiveURL;
    stateClient.didChangeIsLoading = didChangeIsLoading;
    stateClient.didChangeEstimatedProgress = didChangeEstimatedProgress;
    stateClient.didChangeCanGoBack = didChangeCanGoBack;
    stateClient.didChangeCanGoForward = didChangeCanGoForward;
    stateClient.didChangeWebProcessIsResponsive = didChangeWebProcessIsResponsive;
    WKPageSetPageStateClient(p, &stateClient.base);

    WKPageContextMenuClientV4 ctxClient{};
    ctxClient.base.version = 4;
    ctxClient.base.clientInfo = this;
    ctxClient.showContextMenu = showContextMenu;
    ctxClient.hideContextMenu = hideContextMenu;
    WKPageSetPageContextMenuClient(p, &ctxClient.base);
}

WebKitTab::~WebKitTab() {
    m_alive->store(false);
    if (m_sink && !m_responsive) {
        m_sink->onTabResponsivenessChanged(m_id, true);
    }
    m_sink = nullptr;
    m_chromium.reset();
    if (m_view) {
        WKViewSetIsInWindow(m_view, false);
        WKPageRef p = WKViewGetPage(m_view);
        if (p) {
            WKPageSetPageContextMenuClient(p, nullptr);
            WKPageSetPageStateClient(p, nullptr);
            WKPageSetPageNavigationClient(p, nullptr);
            WKPageSetPageUIClient(p, nullptr);
            WKPageClose(p);
        }
        WKRelease(m_view);
        m_view = nullptr;
    }
    if (m_config) {
        WKRelease(m_config);
        m_config = nullptr;
    }
}

HWND WebKitTab::hwnd() const {
    if (m_chromium) return m_chromium->hwnd();
    return m_view ? WKViewGetWindow(m_view) : nullptr;
}

WKPageRef WebKitTab::page() const {
    return m_view ? WKViewGetPage(m_view) : nullptr;
}

void WebKitTab::applyEngineForUrl(const std::string& utf8Url) {
    if (!m_engine || !m_engine->state()) return;
    const auto& s = m_engine->state()->settings();
    if (!s.multiEngineSwitching) {
        if (m_chromium) {
            m_chromium.reset();
        }
        if (m_activeEngine != "webkit") {
            m_activeEngine = "webkit";
            if (WKPageRef p = page()) {
                WKStringRef ua = WKStringCreateWithUTF8CString(
                    "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
                    "(KHTML, like Gecko) Version/18.2 Safari/605.1.15");
                WKPageSetCustomUserAgent(p, ua);
                WKRelease(ua);
            }
        }
        return;
    }

    std::string host = FaviconCache::hostFromUrl(utf8Url);
    std::string desired = m_engine->state()->effectiveEngineForHost(host);
    if (desired == "chromium" && !ChromiumView::isAvailable()) desired = "webkit";
    if (desired == m_activeEngine && ((desired == "chromium") == (m_chromium != nullptr))) return;

    m_activeEngine = desired;
    if (desired == "chromium") {
        if (!m_chromium) {
            auto alive = m_alive;
            ChromiumCallbacks cb;
            cb.onStateChanged = [this, alive]() {
                if (alive->load() && m_sink) m_sink->onTabStateChanged(m_id);
            };
            cb.onBridgeMessage = [this, alive](const std::string& jsonStr) {
                if (!alive->load() || !m_sink) return;
                json::Value payload;
                if (json::parse(jsonStr, payload) && payload.isObject()) {
                    m_sink->onBridgeMessage(nullptr, payload, nullptr);
                }
            };
            cb.onNavigationFailed = [this, alive](bool isOffline, const std::string& failUrl, int errCode) {
                if (!alive->load()) return;
                loadRawHtml(
                    buildOfflineErrorHtml(failUrl, isOffline, "WV2_" + std::to_string(errCode), "Chromium navigation failed"),
                    utf8ToWide(failUrl), L"Connection Error");
            };
            m_chromium = std::make_unique<ChromiumView>(
                m_parentHwnd, m_lastBounds, m_engine->state()->activeProfileDir(),
                m_engine->state()->isIncognito(), std::move(cb));
        }
        if (m_view) {
            if (HWND wkHwnd = WKViewGetWindow(m_view)) ShowWindow(wkHwnd, SW_HIDE);
        }
        if (m_isShown) m_chromium->show(m_lastBounds);
        else m_chromium->hide();
    } else {
        if (m_chromium) {
            m_chromium.reset();
        }
        if (WKPageRef p = page()) {
            std::string uaStr = (desired == "gecko")
                ? GeckoRuntime::userAgentString()
                : "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
                  "(KHTML, like Gecko) Version/18.2 Safari/605.1.15";
            WKStringRef ua = WKStringCreateWithUTF8CString(uaStr.c_str());
            WKPageSetCustomUserAgent(p, ua);
            WKRelease(ua);
        }
        if (m_view && m_isShown) {
            if (HWND wkHwnd = WKViewGetWindow(m_view)) {
                int w = std::max<int>(1, m_lastBounds.right - m_lastBounds.left);
                int h = std::max<int>(1, m_lastBounds.bottom - m_lastBounds.top);
                SetWindowPos(wkHwnd, HWND_TOP, m_lastBounds.left, m_lastBounds.top, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
            }
        }
    }
}

void WebKitTab::loadUrl(const std::string& utf8Url) {
    if (isLynxionUrlUtf8(utf8Url)) {
        std::string norm = normalizeLynxionUrl(utf8Url);
        m_internalUrl = utf8ToWide(norm);
        m_isStartPage = (norm == "lynxion://newtab");
        m_url = m_internalUrl;
        m_isLoading = false;
        m_progress = 1.0;

        std::string html;
        if (m_engine && m_engine->state() && m_engine->adblock() && m_engine->extensions()) {
            html = buildLynxionPageHtml(
                norm, *m_engine->state(), *m_engine->adblock(), *m_engine->extensions());
        } else {
            html = "<!DOCTYPE html><html><body><h3>Lynxion</h3></body></html>";
        }

        if (m_chromium) {
            std::wstring crTitle = m_isStartPage ? L"New Tab" : utf8ToWide(norm);
            m_chromium->loadHtml(html, utf8ToWide(norm), crTitle);
            return;
        }
        WKStringRef wkHtml = WKStringCreateWithUTF8CString(html.c_str());
        WKURLRef wkBase = WKURLCreateWithUTF8CString("about:blank");
        WKPageLoadHTMLString(page(), wkHtml, wkBase);
        WKRelease(wkHtml);
        WKRelease(wkBase);
        if (m_sink) m_sink->onTabStateChanged(m_id);
        return;
    }

    m_internalUrl.clear();
    m_isStartPage = false;

    std::string target = utf8Url;
    if (m_engine && m_engine->adblock() && m_engine->state()) {
        target = m_engine->adblock()->sanitizeNavigationUrl(target, m_engine->state()->settings());
    }
    applyEngineForUrl(target);

    if (m_chromium) {
        m_chromium->loadUrl(utf8ToWide(target));
        return;
    }
    WKURLRef wkUrl = WKURLCreateWithUTF8CString(target.c_str());
    WKPageLoadURL(page(), wkUrl);
    WKRelease(wkUrl);
}

void WebKitTab::loadNewTabPage() {
    loadUrl("lynxion://newtab");
}

void WebKitTab::loadRawHtml(const std::string& html, const std::wstring& virtualUrl, const std::wstring& title) {
    m_internalUrl = virtualUrl;
    m_url = virtualUrl;
    m_title = title;
    m_isStartPage = false;
    m_isLoading = false;
    if (m_chromium) {
        m_chromium->loadHtml(html, virtualUrl, title);
        return;
    }
    WKStringRef wkHtml = WKStringCreateWithUTF8CString(html.c_str());
    WKURLRef wkBase = WKURLCreateWithUTF8CString("about:blank");
    WKPageLoadHTMLString(page(), wkHtml, wkBase);
    WKRelease(wkHtml);
    WKRelease(wkBase);
    if (m_sink) m_sink->onTabStateChanged(m_id);
}

void WebKitTab::reload() {
    if (!m_internalUrl.empty()) {
        loadUrl(wideToUtf8(m_internalUrl));
    } else if (m_chromium) {
        m_chromium->reload();
    } else {
        WKPageReload(page());
    }
}

void WebKitTab::stopLoading() {
    if (m_chromium) m_chromium->stopLoading();
    else WKPageStopLoading(page());
}

void WebKitTab::goBack() {
    if (m_chromium) { m_internalUrl.clear(); m_chromium->goBack(); return; }
    if (WKPageCanGoBack(page())) {
        m_internalUrl.clear();
        WKPageGoBack(page());
    }
}

void WebKitTab::goForward() {
    if (m_chromium) { m_internalUrl.clear(); m_chromium->goForward(); return; }
    if (WKPageCanGoForward(page())) {
        m_internalUrl.clear();
        WKPageGoForward(page());
    }
}

void WebKitTab::setZoom(double factor) {
    factor = std::clamp(factor, 0.3, 3.0);
    if (m_chromium) { m_chromium->setZoom(factor); return; }
    WKPageSetPageZoomFactor(page(), factor);
}

double WebKitTab::zoom() const {
    if (m_chromium) return m_chromium->zoom();
    return WKPageGetPageZoomFactor(page());
}

void WebKitTab::openInspector() {
    if (m_chromium) { m_chromium->openInspector(); return; }
    if (WKInspectorRef inspector = WKPageGetInspector(page())) {
        WKInspectorShow(inspector);
    }
}

static void noopEvalCallback(WKTypeRef, WKErrorRef, void*) {}

void WebKitTab::applyBrowserTheme(bool lightUi) {
    if (WKPageRef p = page()) {
        WKPageSetUseDarkAppearanceForTesting(p, !lightUi);
    }
}

void WebKitTab::toggleReaderView() {
    WKPageRef p = page();
    if (!p || !m_internalUrl.empty()) return;
    WKStringRef script = WKStringCreateWithUTF8CString(
        "if (window.__lynxionToggleReaderView) window.__lynxionToggleReaderView();");
    WKPageEvaluateJavaScriptInMainFrame(p, script, nullptr, noopEvalCallback);
    WKRelease(script);
}

struct FaviconExtractCtx {
    uint64_t tabId;
    std::string pageUrl;
    TabEventSink* sink;
    std::shared_ptr<std::atomic<bool>> alive;
};

static void onExtractFaviconComplete(WKTypeRef result, WKErrorRef, void* ctx) {
    auto* fc = static_cast<FaviconExtractCtx*>(ctx);
    std::string iconUrl;
    if (result && WKGetTypeID(result) == WKStringGetTypeID()) {
        iconUrl = wideToUtf8(wkStringToWide(static_cast<WKStringRef>(result)));
    }
    if (fc) {
        if (fc->alive && fc->alive->load() && !iconUrl.empty() && fc->sink) {
            fc->sink->onTabFaviconDiscovered(fc->tabId, fc->pageUrl, iconUrl);
        }
        delete fc;
    }
}

struct StringCallbackCtx {
    std::shared_ptr<std::atomic<bool>> alive;
    std::function<void(std::string)> cb;
};

static void onStringEvalComplete(WKTypeRef result, WKErrorRef, void* ctx) {
    auto* sc = static_cast<StringCallbackCtx*>(ctx);
    if (!sc) return;
    std::string out;
    if (result && WKGetTypeID(result) == WKStringGetTypeID()) {
        out = wideToUtf8(wkStringToWide(static_cast<WKStringRef>(result)));
    }
    if (sc->alive && sc->alive->load() && sc->cb) {
        sc->cb(std::move(out));
    }
    delete sc;
}

static void onSourceFetchComplete(WKStringRef src, WKErrorRef, void* ctx) {
    auto* sc = static_cast<StringCallbackCtx*>(ctx);
    if (!sc) return;
    std::string out = src ? wideToUtf8(wkStringToWide(src)) : std::string{};
    if (sc->alive && sc->alive->load() && sc->cb) {
        sc->cb(std::move(out));
    }
    delete sc;
}

void WebKitTab::evalJs(const std::string& js, std::function<void(std::string)> cb) {
    if (m_chromium) {
        m_chromium->evalJs(js);
        if (cb) cb({});
        return;
    }
    WKPageRef p = page();
    if (!p || js.empty()) {
        if (cb) cb({});
        return;
    }
    WKStringRef script = WKStringCreateWithUTF8CString(js.c_str());
    if (cb) {
        auto* ctx = new StringCallbackCtx{m_alive, std::move(cb)};
        WKPageEvaluateJavaScriptInMainFrame(p, script, ctx, onStringEvalComplete);
    } else {
        WKPageEvaluateJavaScriptInMainFrame(p, script, nullptr, noopEvalCallback);
    }
    WKRelease(script);
}

void WebKitTab::fetchMainFrameSource(std::function<void(std::string)> cb) {
    if (!cb) return;
    WKPageRef p = page();
    if (!p) { cb({}); return; }
    WKFrameRef mainFrame = WKPageGetMainFrame(p);
    if (!mainFrame) { cb({}); return; }
    auto* ctx = new StringCallbackCtx{m_alive, std::move(cb)};
    WKPageGetSourceForFrame(p, mainFrame, ctx, onSourceFetchComplete);
}

void WebKitTab::extractFaviconUrl() {
    WKPageRef p = page();
    if (!p || !m_internalUrl.empty() || !m_sink) return;
    std::string pageUrl = wideToUtf8(m_url);
    if (pageUrl.empty()) return;
    auto* ctx = new FaviconExtractCtx{m_id, pageUrl, m_sink, m_alive};
    WKStringRef script = WKStringCreateWithUTF8CString(
        "(window.__lynxionExtractFaviconUrl ? window.__lynxionExtractFaviconUrl() : '')");
    WKPageEvaluateJavaScriptInMainFrame(p, script, ctx, onExtractFaviconComplete);
    WKRelease(script);
}

void WebKitTab::selectContextMenuItem(WKContextMenuItemRef item) {
    if (WKPageRef p = page(); p && item) {
        WKPageSelectContextMenuItem(p, item, nullptr);
    }
}

void WebKitTab::findText(const std::wstring& query, bool forward, bool caseSensitive) {
    WKPageRef p = page();
    if (!p) return;
    if (query.empty()) {
        WKPageHideFindUI(p);
        return;
    }
    WKFindOptions opts = kWKFindOptionsWrapAround | kWKFindOptionsShowOverlay | kWKFindOptionsShowHighlight;
    if (!forward) opts |= kWKFindOptionsBackwards;
    if (!caseSensitive) opts |= kWKFindOptionsCaseInsensitive;
    WKStringRef s = makeWkStr(query);
    WKPageFindString(p, s, opts, 200);
    WKRelease(s);
}

void WebKitTab::hideFind() {
    if (WKPageRef p = page()) {
        WKPageHideFindUI(p);
    }
}

void WebKitTab::show(const RECT& bounds) {
    bool boundsChanged = !m_isShown ||
        bounds.left != m_lastBounds.left || bounds.top != m_lastBounds.top ||
        bounds.right != m_lastBounds.right || bounds.bottom != m_lastBounds.bottom;
    m_lastBounds = bounds;
    m_isShown = true;
    if (m_chromium) {
        if (m_view) {
            if (HWND wkHwnd = WKViewGetWindow(m_view)) ShowWindow(wkHwnd, SW_HIDE);
        }
        m_chromium->show(bounds);
        return;
    }
    if (HWND h = hwnd()) {
        if (boundsChanged || !IsWindowVisible(h)) {
            int w = std::max<int>(1, bounds.right - bounds.left);
            int hgt = std::max<int>(1, bounds.bottom - bounds.top);
            SetWindowPos(h, HWND_TOP, bounds.left, bounds.top, w, hgt, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        }
    }
}

void WebKitTab::hide() {
    if (!m_isShown) return;
    m_isShown = false;
    if (m_chromium) {
        m_chromium->hide();
        return;
    }
    if (HWND h = hwnd()) {
        if (IsWindowVisible(h)) ShowWindow(h, SW_HIDE);
    }
}

void WebKitTab::setBounds(const RECT& bounds) {
    m_lastBounds = bounds;
    if (m_chromium) { m_chromium->setBounds(bounds); return; }
    if (HWND h = hwnd()) {
        int w = std::max<int>(1, bounds.right - bounds.left);
        int hgt = std::max<int>(1, bounds.bottom - bounds.top);
        SetWindowPos(h, nullptr, bounds.left, bounds.top, w, hgt, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void WebKitTab::setScaleFactor(double scale) {
    if (WKPageRef p = page()) {
        // Use exact fractional DPI scale (e.g. 1.25 / 1.5) to prevent raster upscale blurriness
        WKPageSetCustomBackingScaleFactor(p, std::clamp(scale, 1.0, 4.0));
    }
}

void WebKitTab::focusContent() {
    if (m_chromium) { m_chromium->focusContent(); return; }
    if (HWND h = hwnd()) {
        SetFocus(h);
    }
}

void WebKitTab::syncStateFromPage() {
    WKPageRef p = page();
    if (!p) return;

    WKURLRef activeUrl = WKPageCopyActiveURL(p);
    std::wstring nextUrl = wkUrlToWide(activeUrl);
    if (activeUrl) WKRelease(activeUrl);

    if (nextUrl == L"about:blank" && !m_internalUrl.empty()) {
        m_url = m_internalUrl;
    } else {
        if (!nextUrl.empty() && nextUrl != L"about:blank") {
            m_internalUrl.clear();
            m_isStartPage = false;
        }
        m_url = std::move(nextUrl);
    }

    WKStringRef titleRef = WKPageCopyTitle(p);
    std::wstring nextTitle = wkStringToWide(titleRef);
    if (titleRef) WKRelease(titleRef);
    if (!nextTitle.empty()) {
        m_title = std::move(nextTitle);
    } else if (m_isStartPage) {
        m_title = L"New Tab";
    } else if (!url().empty()) {
        m_title = url();
    }

    m_canGoBack = WKPageCanGoBack(p);
    m_canGoForward = WKPageCanGoForward(p);
    m_progress = WKPageGetEstimatedProgress(p);

    if (m_sink) {
        m_sink->onTabStateChanged(m_id);
    }
}

static WebKitTab& toTab(const void* clientInfo) {
    return *const_cast<WebKitTab*>(static_cast<const WebKitTab*>(clientInfo));
}

void WebKitTab::didChangeTitle(const void* clientInfo) {
    toTab(clientInfo).syncStateFromPage();
}

void WebKitTab::didChangeActiveURL(const void* clientInfo) {
    toTab(clientInfo).syncStateFromPage();
}

void WebKitTab::didChangeIsLoading(const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    double prog = WKPageGetEstimatedProgress(tab.page());
    tab.m_isLoading = prog < 1.0 && prog > 0.0;
    tab.syncStateFromPage();
}

void WebKitTab::didChangeEstimatedProgress(const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    tab.m_progress = WKPageGetEstimatedProgress(tab.page());
    if (tab.m_progress >= 1.0) {
        tab.m_isLoading = false;
    }
    if (tab.m_sink) {
        tab.m_sink->onTabStateChanged(tab.m_id);
    }
}

void WebKitTab::didChangeCanGoBack(const void* clientInfo) {
    toTab(clientInfo).syncStateFromPage();
}

void WebKitTab::didChangeCanGoForward(const void* clientInfo) {
    toTab(clientInfo).syncStateFromPage();
}

void WebKitTab::didChangeWebProcessIsResponsive(const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    tab.m_responsive = !tab.m_responsive;
    if (tab.m_sink) tab.m_sink->onTabResponsivenessChanged(tab.m_id, tab.m_responsive);
}

void WebKitTab::decidePolicyForNavigationAction(
    WKPageRef, WKNavigationActionRef action,
    WKFramePolicyListenerRef listener, WKTypeRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    if (action) {
        WKURLRequestRef req = WKNavigationActionCopyRequest(action);
        if (req) {
            WKURLRef u = WKURLRequestCopyURL(req);
            std::string urlUtf8 = wideToUtf8(wkUrlToWide(u));
            if (u) WKRelease(u);
            WKRelease(req);

            if (isLynxionUrlUtf8(urlUtf8)) {
                WKFramePolicyListenerIgnore(listener);
                tab.loadUrl(urlUtf8);
                return;
            }

            if (urlUtf8.rfind("magnet:", 0) == 0 ||
                (urlUtf8.size() >= 8 && urlUtf8.find(".torrent") != std::string::npos)) {
                WKFramePolicyListenerIgnore(listener);
                if (tab.m_sink) tab.m_sink->onMagnetOrTorrentRequested(urlUtf8);
                return;
            }

            if (tab.m_engine && tab.m_engine->adblock() &&
                tab.m_engine->adblock()->shouldBlockUrl(urlUtf8, wideToUtf8(tab.url()))) {
                tab.addBlockedHit();
                if (tab.m_engine->state()) tab.m_engine->state()->incrementBlockedAds(1);
                WKFramePolicyListenerIgnore(listener);
                if (tab.m_sink) tab.m_sink->onTabStateChanged(tab.m_id);
                return;
            }
        }
    }
    WKFramePolicyListenerUse(listener);
}

void WebKitTab::decidePolicyForNavigationResponse(
    WKPageRef, WKNavigationResponseRef response,
    WKFramePolicyListenerRef listener, WKTypeRef, const void*) {
    WKFrameInfoRef frameInfo = WKNavigationResponseCopyFrameInfo(response);
    bool isMainFrame = frameInfo ? WKFrameInfoGetIsMainFrame(frameInfo) : true;
    if (frameInfo) WKRelease(frameInfo);

    int32_t httpStatus = 0;
    if (WKURLResponseRef urlResp = WKNavigationResponseCopyResponse(response)) {
        httpStatus = WKURLResponseHTTPStatusCode(urlResp);
        WKRelease(urlResp);
    }
    if (httpStatus == 204 || (!isMainFrame && httpStatus == 401)) {
        WKFramePolicyListenerIgnore(listener);
        return;
    }

    if (WKNavigationResponseCanShowMIMEType(response)) {
        WKFramePolicyListenerUse(listener);
    } else if (isMainFrame) {
        WKFramePolicyListenerDownload(listener);
    } else {
        WKFramePolicyListenerIgnore(listener);
    }
}

void WebKitTab::didStartProvisionalNavigation(
    WKPageRef, WKNavigationRef, WKTypeRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    tab.m_blockedCount = 0;
    tab.m_isLoading = true;
    tab.m_progress = 0.1;
    tab.syncStateFromPage();
}

void WebKitTab::didFinishNavigation(
    WKPageRef, WKNavigationRef, WKTypeRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    tab.m_isLoading = false;
    tab.m_progress = 1.0;
    if (tab.m_engine && tab.m_engine->state()) {
        tab.applyBrowserTheme(tab.m_engine->state()->settings().lightUi);
    }
    tab.syncStateFromPage();

    if (tab.m_internalUrl.empty() && !tab.m_url.empty() && tab.m_url != L"about:blank" &&
        tab.m_engine && tab.m_engine->state()) {
        std::string u = wideToUtf8(tab.m_url);
        if (u != tab.m_lastRecordedUrl) {
            tab.m_lastRecordedUrl = u;
            tab.m_engine->state()->recordVisit(wideToUtf8(tab.m_title), u);
        }
        tab.extractFaviconUrl();
    }
}

void WebKitTab::didFailNavigation(
    WKPageRef, WKNavigationRef, WKErrorRef, WKTypeRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    tab.m_isLoading = false;
    tab.syncStateFromPage();
}

void WebKitTab::didFailProvisionalNavigation(
    WKPageRef, WKNavigationRef, WKErrorRef error, WKTypeRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    tab.m_isLoading = false;
    tab.syncStateFromPage();
    if (!error) return;
    int code = WKErrorGetErrorCode(error);
    if (code == -999 || code == kWKErrorCodeCancelled ||
        code == kWKErrorCodeCannotShowMIMEType ||
        code == kWKErrorCodeFrameLoadInterruptedByPolicyChange ||
        code == 204 || code == 401) {
        return;
    }
    WKStringRef descRef = WKErrorCopyLocalizedDescription(error);
    WKURLRef failUrlRef = WKErrorCopyFailingURL(error);
    std::wstring desc = wkStringToWide(descRef);
    std::wstring failUrl = wkUrlToWide(failUrlRef);
    if (descRef) WKRelease(descRef);
    if (failUrlRef) WKRelease(failUrlRef);
    if (desc == L"No Content") return;

    DWORD netFlags = 0;
    bool hasInternet = (InternetGetConnectedState(&netFlags, 0) != FALSE);
    std::string descUtf8 = wideToUtf8(desc);
    std::string descLow = descUtf8;
    for (char& c : descLow) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    bool offline = !hasInternet ||
        descLow.find("resolve host") != std::string::npos ||
        descLow.find("could not resolve") != std::string::npos ||
        descLow.find("network") != std::string::npos ||
        descLow.find("internet") != std::string::npos ||
        descLow.find("couldn't connect to server") != std::string::npos;

    std::string html = buildOfflineErrorHtml(
        wideToUtf8(failUrl), offline, "ERR_" + std::to_string(code), descUtf8);
    WKStringRef wkHtml = WKStringCreateWithUTF8CString(html.c_str());
    WKURLRef wkUrl = WKURLCreateWithUTF8CString(wideToUtf8(failUrl).c_str());
    WKPageLoadHTMLString(tab.page(), wkHtml, wkUrl);
    WKRelease(wkHtml);
    WKRelease(wkUrl);
}

void WebKitTab::didFailProvisionalLoadInSubframe(
    WKPageRef, WKNavigationRef, WKFrameInfoRef, WKErrorRef, WKTypeRef, const void*) {
    // Subframe load failures (e.g. passive third-party auth iframes) must not replace main tab or raise modal dialogs
}

static bool verifyChainWithWindowsTrustStore(WKProtectionSpaceRef protectionSpace) {
    WKStringRef hostRef = WKProtectionSpaceCopyHost(protectionSpace);
    std::wstring host = wkStringToWide(hostRef);
    if (hostRef) WKRelease(hostRef);

    WKArrayRef chain = WKProtectionSpaceCopyCertificateChain(protectionSpace);
    if (!chain) return false;
    size_t count = WKArrayGetSize(chain);
    if (count == 0) {
        WKRelease(chain);
        return false;
    }

    HCERTSTORE memStore = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr);
    if (!memStore) {
        WKRelease(chain);
        return false;
    }

    PCCERT_CONTEXT leafCert = nullptr;
    for (size_t i = 0; i < count; ++i) {
        WKTypeRef item = WKArrayGetItemAtIndex(chain, i);
        if (!item || WKGetTypeID(item) != WKDataGetTypeID()) continue;
        auto data = static_cast<WKDataRef>(item);
        const auto* bytes = reinterpret_cast<const char*>(WKDataGetBytes(data));
        DWORD len = static_cast<DWORD>(WKDataGetSize(data));
        if (!bytes || len == 0) continue;

        DWORD derLen = 0;
        if (!CryptStringToBinaryA(bytes, len, CRYPT_STRING_BASE64HEADER, nullptr, &derLen, nullptr, nullptr)) {
            continue;
        }
        std::vector<BYTE> der(derLen);
        if (!CryptStringToBinaryA(bytes, len, CRYPT_STRING_BASE64HEADER, der.data(), &derLen, nullptr, nullptr)) {
            continue;
        }

        PCCERT_CONTEXT cert = nullptr;
        if (CertAddEncodedCertificateToStore(memStore, X509_ASN_ENCODING, der.data(), derLen, CERT_STORE_ADD_ALWAYS, &cert)) {
            if (!leafCert) leafCert = cert;
            else CertFreeCertificateContext(cert);
        }
    }
    WKRelease(chain);

    bool trusted = false;
    if (leafCert) {
        CERT_CHAIN_PARA chainPara{};
        chainPara.cbSize = sizeof(chainPara);
        PCCERT_CHAIN_CONTEXT chainCtx = nullptr;
        if (CertGetCertificateChain(
                nullptr, leafCert, nullptr, memStore, &chainPara,
                CERT_CHAIN_CACHE_END_CERT, nullptr, &chainCtx)) {
            SSL_EXTRA_CERT_CHAIN_POLICY_PARA sslPolicy{};
            sslPolicy.cbSize = sizeof(sslPolicy);
            sslPolicy.dwAuthType = AUTHTYPE_SERVER;
            sslPolicy.pwszServerName = host.empty() ? nullptr : const_cast<LPWSTR>(host.c_str());

            CERT_CHAIN_POLICY_PARA policyPara{};
            policyPara.cbSize = sizeof(policyPara);
            policyPara.pvExtraPolicyPara = &sslPolicy;

            CERT_CHAIN_POLICY_STATUS status{};
            status.cbSize = sizeof(status);
            if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chainCtx, &policyPara, &status)) {
                trusted = (status.dwError == 0);
            }
            CertFreeCertificateChain(chainCtx);
        }
        CertFreeCertificateContext(leafCert);
    }
    CertCloseStore(memStore, 0);
    return trusted;
}

void WebKitTab::didReceiveAuthenticationChallenge(
    WKPageRef, WKAuthenticationChallengeRef challenge, const void*) {
    auto protectionSpace = WKAuthenticationChallengeGetProtectionSpace(challenge);
    auto listener = WKAuthenticationChallengeGetDecisionListener(challenge);
    auto scheme = WKProtectionSpaceGetAuthenticationScheme(protectionSpace);

    if (scheme == kWKProtectionSpaceAuthenticationSchemeServerTrustEvaluationRequested) {
        if (verifyChainWithWindowsTrustStore(protectionSpace)) {
            WKStringRef user = WKStringCreateWithUTF8CString("accept server trust");
            WKStringRef pass = WKStringCreateWithUTF8CString("");
            WKCredentialRef cred = WKCredentialCreate(user, pass, kWKCredentialPersistenceForSession);
            WKAuthenticationDecisionListenerUseCredential(listener, cred);
            WKRelease(cred);
            WKRelease(pass);
            WKRelease(user);
            return;
        }
    }
    WKAuthenticationDecisionListenerUseCredential(listener, nullptr);
}

void WebKitTab::webProcessDidCrash(WKPageRef, const void* clientInfo) {
    webProcessDidTerminate(nullptr, kWKProcessTerminationReasonCrash, clientInfo);
}

void WebKitTab::webProcessDidTerminate(WKPageRef, WKProcessTerminationReason reason, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    tab.m_isLoading = false;
    tab.m_responsive = true;
    std::string codeStr = "STATUS_WEBPROCESS_CRASH";
    std::string detailStr = "The WebKit content process terminated unexpectedly.";
    if (reason == kWKProcessTerminationReasonExceededMemoryLimit) {
        codeStr = "STATUS_OUT_OF_MEMORY";
        detailStr = "Tab process exceeded system memory limits and was terminated.";
    } else if (reason == kWKProcessTerminationReasonExceededCPULimit) {
        codeStr = "STATUS_CPU_LIMIT";
        detailStr = "Tab process exceeded responsiveness limits.";
    } else if (reason == kWKProcessTerminationReasonRequestedByClient) {
        codeStr = "STATUS_TERMINATED_BY_USER";
        detailStr = "Tab process was stopped cleanly.";
    }
    std::string failUrl = wideToUtf8(tab.url());
    tab.loadRawHtml(buildTabCrashHtml(failUrl, codeStr, detailStr), tab.url(), L"Tab Crashed");
}

WKPageRef WebKitTab::createNewPage(
    WKPageRef, WKPageConfigurationRef config,
    WKNavigationActionRef action, WKWindowFeaturesRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    if (tab.m_engine && tab.m_engine->state() && tab.m_engine->adblock() &&
        tab.m_engine->state()->settings().popupAndRedirectBlocking && action) {
        WKURLRequestRef req = WKNavigationActionCopyRequest(action);
        if (req) {
            WKURLRef u = WKURLRequestCopyURL(req);
            std::string urlUtf8 = wideToUtf8(wkUrlToWide(u));
            if (u) WKRelease(u);
            WKRelease(req);
            if (tab.m_engine->adblock()->shouldBlockUrl(urlUtf8, wideToUtf8(tab.url()))) {
                tab.addBlockedHit();
                tab.m_engine->state()->incrementBlockedAds(1);
                if (tab.m_sink) tab.m_sink->onTabStateChanged(tab.m_id);
                return nullptr;
            }
        }
    }
    if (tab.m_sink) return tab.m_sink->onTabCreateNew(config);
    return nullptr;
}

void WebKitTab::closePage(WKPageRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    if (tab.m_sink) tab.m_sink->onTabCloseRequested(tab.m_id);
}

void WebKitTab::didNotHandleKeyEvent(WKPageRef, WKNativeEventPtr event, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    if (event && tab.m_sink) tab.m_sink->onTabUnhandledKey(*event);
}

WKRect WebKitTab::getWindowFrame(WKPageRef, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    RECT r{};
    if (HWND h = tab.hwnd()) GetWindowRect(h, &r);
    return WKRectMake(r.left, r.top, r.right - r.left, r.bottom - r.top);
}

void WebKitTab::runJavaScriptAlert(
    WKPageRef, WKStringRef text, WKFrameRef, WKSecurityOriginRef origin,
    WKPageRunJavaScriptAlertResultListenerRef listener, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    WKStringRef hostStr = origin ? WKSecurityOriginCopyToString(origin) : nullptr;
    std::wstring title = L"Alert - " + wkStringToWide(hostStr);
    if (hostStr) WKRelease(hostStr);
    MessageBoxW(tab.m_parentHwnd, wkStringToWide(text).c_str(), title.c_str(), MB_OK);
    WKPageRunJavaScriptAlertResultListenerCall(listener);
}

void WebKitTab::runJavaScriptConfirm(
    WKPageRef, WKStringRef text, WKFrameRef, WKSecurityOriginRef origin,
    WKPageRunJavaScriptConfirmResultListenerRef listener, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    WKStringRef hostStr = origin ? WKSecurityOriginCopyToString(origin) : nullptr;
    std::wstring title = L"Confirm - " + wkStringToWide(hostStr);
    if (hostStr) WKRelease(hostStr);
    bool ok = MessageBoxW(tab.m_parentHwnd, wkStringToWide(text).c_str(), title.c_str(), MB_OKCANCEL) == IDOK;
    WKPageRunJavaScriptConfirmResultListenerCall(listener, ok);
}

void WebKitTab::runJavaScriptPrompt(
    WKPageRef, WKStringRef text, WKStringRef defaultVal, WKFrameRef, WKSecurityOriginRef origin,
    WKPageRunJavaScriptPromptResultListenerRef listener, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    WKStringRef hostStr = origin ? WKSecurityOriginCopyToString(origin) : nullptr;
    std::wstring title = L"Prompt - " + wkStringToWide(hostStr);
    if (hostStr) WKRelease(hostStr);
    std::wstring msg = wkStringToWide(text) + L"\n\nDefault: " + wkStringToWide(defaultVal);
    MessageBoxW(tab.m_parentHwnd, msg.c_str(), title.c_str(), MB_OK);
    WKPageRunJavaScriptPromptResultListenerCall(listener, defaultVal);
}

void WebKitTab::showContextMenu(
    WKPageRef page, WKPoint menuLocation, WKArrayRef menuItems, const void* clientInfo) {
    auto& tab = toTab(clientInfo);
    if (!tab.m_sink || !menuItems) return;

    std::vector<WebContextMenuItem> items;
    size_t n = WKArrayGetSize(menuItems);
    items.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        WKTypeRef raw = WKArrayGetItemAtIndex(menuItems, i);
        if (!raw || WKGetTypeID(raw) != WKContextMenuItemGetTypeID()) continue;
        auto mi = static_cast<WKContextMenuItemRef>(raw);
        auto type = WKContextMenuItemGetType(mi);
        if (type == kWKContextMenuItemTypeSeparator) {
            items.push_back({L"", true, false, false, nullptr});
        } else {
            WKStringRef titleRef = WKContextMenuItemCopyTitle(mi);
            std::wstring title = wkStringToWide(titleRef);
            if (titleRef) WKRelease(titleRef);
            if (title.empty()) continue;
            WKRetain(mi);
            items.push_back({
                std::move(title),
                false,
                WKContextMenuItemGetEnabled(mi),
                WKContextMenuItemGetChecked(mi),
                mi
            });
        }
    }

    POINT screenPt{};
    GetCursorPos(&screenPt);
    if (HWND vh = tab.hwnd()) {
        RECT vr{};
        if (GetWindowRect(vh, &vr) && (menuLocation.x > 0 || menuLocation.y > 0)) {
            screenPt.x = vr.left + static_cast<LONG>(menuLocation.x);
            screenPt.y = vr.top + static_cast<LONG>(menuLocation.y);
        }
    }
    tab.m_sink->onTabShowContextMenu(page, screenPt, std::move(items));
}

void WebKitTab::hideContextMenu(WKPageRef, const void*) {}

} // namespace lynxion
