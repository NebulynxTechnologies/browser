#pragma once

#include "adblock.h"
#include "browser_state.h"
#include "chromium_tab.h"
#include "extensions.h"
#include "media_bridge.h"

#include <WebKit/WebKit2_C.h>
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace lynxion {

class WebKitTab;

struct WebContextMenuItem {
    std::wstring title;
    bool isSeparator = false;
    bool enabled = true;
    bool checked = false;
    WKContextMenuItemRef wkItem = nullptr;
};

class TabEventSink {
public:
    virtual ~TabEventSink() = default;
    virtual void onTabStateChanged(uint64_t tabId) = 0;
    virtual WKPageRef onTabCreateNew(WKPageConfigurationRef config) = 0;
    virtual void onTabCloseRequested(uint64_t tabId) = 0;
    virtual void onTabUnhandledKey(const MSG& msg) = 0;
    virtual void onBridgeMessage(WKPageRef sourcePage, const json::Value& payload, WKCompletionListenerRef reply) = 0;
    virtual void onDownloadUpdated() = 0;
    virtual void onTabFaviconDiscovered(uint64_t tabId, const std::string& pageUrl, const std::string& iconUrl) = 0;
    virtual void onTabShowContextMenu(WKPageRef page, POINT clientPt, std::vector<WebContextMenuItem> items) = 0;
    virtual void onTabResponsivenessChanged(uint64_t tabId, bool responsive) = 0;
    virtual void onMagnetOrTorrentRequested(const std::string& url) = 0;
};

class WebKitEngine {
public:
    WebKitEngine(BrowserState* state, AdblockEngine* adblock, ExtensionManager* extensions, TabEventSink* sink);
    ~WebKitEngine();

    WebKitEngine(const WebKitEngine&) = delete;
    WebKitEngine& operator=(const WebKitEngine&) = delete;

    WKPageConfigurationRef createPageConfiguration() const;

    void applySettingsAndRebuildScripts();
    void clearCookiesAndSiteData(bool clearStorageDirs);
    void setSink(TabEventSink* sink) { m_sink = sink; }

    BrowserState* state() const { return m_state; }
    AdblockEngine* adblock() const { return m_adblock; }
    ExtensionManager* extensions() const { return m_extensions; }
    uint16_t mediaPort() const { return m_mediaBridge ? m_mediaBridge->port() : 0; }

private:
    void rebuildUserScripts();
    static void onScriptMessage(WKScriptMessageRef message, WKCompletionListenerRef reply, const void* context);

    static WKStringRef onDecideDownloadDest(
        WKContextRef, WKDownloadRef download, WKStringRef filename, bool* allowOverwrite, const void* clientInfo);
    static void onDownloadDidStart(WKContextRef, WKDownloadRef download, const void* clientInfo);
    static void onDownloadDidReceiveData(WKContextRef, WKDownloadRef download, uint64_t length, const void* clientInfo);
    static void onDownloadDidFinish(WKContextRef, WKDownloadRef download, const void* clientInfo);
    static void onDownloadDidFail(WKContextRef, WKDownloadRef download, WKErrorRef, const void* clientInfo);

    BrowserState* m_state = nullptr;
    AdblockEngine* m_adblock = nullptr;
    ExtensionManager* m_extensions = nullptr;
    TabEventSink* m_sink = nullptr;
    std::unique_ptr<MediaBridge> m_mediaBridge;

    WKWebsiteDataStoreRef m_dataStore = nullptr;
    WKContextRef m_context = nullptr;
    WKPreferencesRef m_preferences = nullptr;
    WKUserContentControllerRef m_userContentController = nullptr;

    std::unordered_map<WKDownloadRef, uint64_t> m_activeDownloads;
    ULONGLONG m_lastDlNotifyTick = 0;
};

class WebKitTab {
public:
    WebKitTab(
        uint64_t id,
        HWND parentHwnd,
        WebKitEngine* engine,
        WKPageConfigurationRef config,
        RECT initialBounds,
        double scaleFactor,
        TabEventSink* sink,
        bool forceWebKit = false);
    ~WebKitTab();

    WebKitTab(const WebKitTab&) = delete;
    WebKitTab& operator=(const WebKitTab&) = delete;

    uint64_t id() const { return m_id; }
    HWND hwnd() const;
    WKPageRef page() const;

    void loadUrl(const std::string& utf8Url);
    void loadNewTabPage();
    void loadRawHtml(const std::string& html, const std::wstring& virtualUrl, const std::wstring& title);
    void reload();
    void stopLoading();
    void goBack();
    void goForward();
    void setZoom(double factor);
    double zoom() const;
    void openInspector();

    // Web page dark mode follows browser theme (lightUi = false -> prefers-color-scheme: dark)
    void applyBrowserTheme(bool lightUi);
    void toggleReaderView();
    void extractFaviconUrl();
    void findText(const std::wstring& query, bool forward, bool caseSensitive);
    void hideFind();
    void selectContextMenuItem(WKContextMenuItemRef item);
    void evalJs(const std::string& js, std::function<void(std::string)> cb = {});
    void fetchMainFrameSource(std::function<void(std::string)> cb);
    bool isUsingChromium() const { return m_chromium != nullptr; }
    bool isUsingGecko() const { return m_activeEngine == "gecko"; }
    const std::string& activeEngine() const { return m_activeEngine; }
    void applyEngineForUrl(const std::string& utf8Url);
    bool isResponsive() const { return m_responsive; }

    void show(const RECT& bounds);
    void hide();
    void setBounds(const RECT& bounds);
    void setScaleFactor(double scale);
    void focusContent();

    const std::wstring& title() const { return m_chromium ? m_chromium->title() : m_title; }
    const std::wstring& url() const { return m_internalUrl.empty() ? (m_chromium ? m_chromium->url() : m_url) : m_internalUrl; }
    bool isLoading() const { return m_chromium ? m_chromium->isLoading() : m_isLoading; }
    double estimatedProgress() const { return m_chromium ? (m_chromium->isLoading() ? 0.55 : 1.0) : m_progress; }
    bool canGoBack() const { return m_chromium ? m_chromium->canGoBack() : m_canGoBack; }
    bool canGoForward() const { return m_chromium ? m_chromium->canGoForward() : m_canGoForward; }
    bool isStartPage() const { return m_isStartPage; }
    bool isInternalPage() const { return !m_internalUrl.empty(); }

    bool isPinned() const { return m_pinned; }
    void setPinned(bool p) { m_pinned = p; }
    const std::string& groupId() const { return m_groupId; }
    void setGroupId(const std::string& gid) { m_groupId = gid; }
    uint64_t blockedCount() const { return m_blockedCount; }
    void addBlockedHit() { m_blockedCount++; }

private:
    void syncStateFromPage();

    static void didChangeTitle(const void* clientInfo);
    static void didChangeActiveURL(const void* clientInfo);
    static void didChangeIsLoading(const void* clientInfo);
    static void didChangeEstimatedProgress(const void* clientInfo);
    static void didChangeCanGoBack(const void* clientInfo);
    static void didChangeCanGoForward(const void* clientInfo);
    static void didChangeWebProcessIsResponsive(const void* clientInfo);

    static void decidePolicyForNavigationAction(
        WKPageRef page, WKNavigationActionRef action,
        WKFramePolicyListenerRef listener, WKTypeRef userData, const void* clientInfo);
    static void decidePolicyForNavigationResponse(
        WKPageRef page, WKNavigationResponseRef response,
        WKFramePolicyListenerRef listener, WKTypeRef userData, const void* clientInfo);
    static void didStartProvisionalNavigation(
        WKPageRef page, WKNavigationRef nav, WKTypeRef userData, const void* clientInfo);
    static void didFinishNavigation(
        WKPageRef page, WKNavigationRef nav, WKTypeRef userData, const void* clientInfo);
    static void didFailNavigation(
        WKPageRef page, WKNavigationRef nav, WKErrorRef error, WKTypeRef userData, const void* clientInfo);
    static void didFailProvisionalNavigation(
        WKPageRef page, WKNavigationRef nav, WKErrorRef error, WKTypeRef userData, const void* clientInfo);
    static void didFailProvisionalLoadInSubframe(
        WKPageRef page, WKNavigationRef nav, WKFrameInfoRef subframe, WKErrorRef error, WKTypeRef userData, const void* clientInfo);
    static void didReceiveAuthenticationChallenge(
        WKPageRef page, WKAuthenticationChallengeRef challenge, const void* clientInfo);
    static void webProcessDidCrash(WKPageRef page, const void* clientInfo);
    static void webProcessDidTerminate(WKPageRef page, WKProcessTerminationReason reason, const void* clientInfo);

    static WKPageRef createNewPage(
        WKPageRef page, WKPageConfigurationRef config,
        WKNavigationActionRef action, WKWindowFeaturesRef features, const void* clientInfo);
    static void closePage(WKPageRef page, const void* clientInfo);
    static void didNotHandleKeyEvent(WKPageRef page, WKNativeEventPtr event, const void* clientInfo);
    static WKRect getWindowFrame(WKPageRef page, const void* clientInfo);
    static void runJavaScriptAlert(
        WKPageRef page, WKStringRef text, WKFrameRef frame, WKSecurityOriginRef origin,
        WKPageRunJavaScriptAlertResultListenerRef listener, const void* clientInfo);
    static void runJavaScriptConfirm(
        WKPageRef page, WKStringRef text, WKFrameRef frame, WKSecurityOriginRef origin,
        WKPageRunJavaScriptConfirmResultListenerRef listener, const void* clientInfo);
    static void runJavaScriptPrompt(
        WKPageRef page, WKStringRef text, WKStringRef defaultVal, WKFrameRef frame, WKSecurityOriginRef origin,
        WKPageRunJavaScriptPromptResultListenerRef listener, const void* clientInfo);
    static void showContextMenu(
        WKPageRef page, WKPoint menuLocation, WKArrayRef menuItems, const void* clientInfo);
    static void hideContextMenu(WKPageRef page, const void* clientInfo);

    uint64_t m_id = 0;
    HWND m_parentHwnd = nullptr;
    WebKitEngine* m_engine = nullptr;
    TabEventSink* m_sink = nullptr;
    WKViewRef m_view = nullptr;
    WKPageConfigurationRef m_config = nullptr;
    std::unique_ptr<ChromiumView> m_chromium;
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);

    std::string m_activeEngine = "webkit"; // webkit | chromium | gecko
    std::string m_groupId;
    bool m_isShown = false;
    RECT m_lastBounds{};
    std::wstring m_title = L"New Tab";
    std::wstring m_url;
    std::wstring m_internalUrl;
    std::string m_lastRecordedUrl;
    bool m_isLoading = false;
    bool m_responsive = true;
    double m_progress = 0.0;
    bool m_canGoBack = false;
    bool m_canGoForward = false;
    bool m_isStartPage = true;
    bool m_pinned = false;
    uint64_t m_blockedCount = 0;
};

std::wstring wkStringToWide(WKStringRef str);
std::wstring wkUrlToWide(WKURLRef url);

} // namespace lynxion
