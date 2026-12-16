#pragma once

#include "adblock.h"
#include "browser_state.h"
#include "downloader.h"
#include "extensions.h"
#include "favicon_cache.h"
#include "popup_menu.h"
#include "webkit_tab.h"

#include <d2d1.h>
#include <dwrite.h>
#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace lynxion {

class BrowserWindow : public TabEventSink {
public:
    explicit BrowserWindow(HINSTANCE hInstance);
    ~BrowserWindow() override;

    BrowserWindow(const BrowserWindow&) = delete;
    BrowserWindow& operator=(const BrowserWindow&) = delete;

    bool create(
        int nCmdShow,
        const std::string& initialUrl = {},
        int uiThemeOverride = -1,
        const std::wstring& customDataDir = {},
        bool incognito = false);
    HWND hwnd() const { return m_hwnd; }

    bool handleGlobalKey(const MSG& msg);

    // TabEventSink
    void onTabStateChanged(uint64_t tabId) override;
    WKPageRef onTabCreateNew(WKPageConfigurationRef config) override;
    void onTabCloseRequested(uint64_t tabId) override;
    void onTabUnhandledKey(const MSG& msg) override;
    void onBridgeMessage(WKPageRef sourcePage, const json::Value& payload, WKCompletionListenerRef reply) override;
    void onDownloadUpdated() override;
    void onTabFaviconDiscovered(uint64_t tabId, const std::string& pageUrl, const std::string& iconUrl) override;
    void onTabShowContextMenu(WKPageRef page, POINT screenPt, std::vector<WebContextMenuItem> items) override;
    void onTabResponsivenessChanged(uint64_t tabId, bool responsive) override;
    void onMagnetOrTorrentRequested(const std::string& url) override;

private:
    enum class HitZone {
        None,
        Back,
        Forward,
        VerticalTabsToggle,
        SplitView,
        SecurityBadge,
        ReaderView,
        BookmarkStar,
        Reload,
        Home,
        MediaDownloadBtn,
        MediaPlayerBtn,
        Adblock,
        ExtensionsBtn,
        DownloadsBtn,
        ProfileChip,
        Menu,
        Minimize,
        Maximize,
        Close,
        NewTab,
        CmdPaletteBtn,
        TabSelect,
        TabClose,
        TabGroupPill,
        BookmarkChip,
    };

    struct TabGroupInfo {
        std::string id;
        std::wstring title;
        uint32_t colorRgb = 0x3b82f6;
        bool collapsed = false;
    };

    struct HitTarget {
        HitZone zone = HitZone::None;
        D2D1_RECT_F rect{};
        uint64_t tabId = 0;
        size_t extraIndex = 0;
    };

    struct ClosedTabRecord {
        std::string url;
        bool pinned = false;
    };

    struct OmniSuggestion {
        std::wstring title;
        std::wstring url;
        std::wstring kind;
    };

    struct CmdItem {
        std::wstring label;
        std::wstring shortcut;
        std::string action;
    };

    struct ClosingTabAnim {
        std::wstring title;
        D2D1_RECT_F rect{};
        ULONGLONG startMs = 0;
    };

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK editSubclassProc(
        HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK findWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK cmdWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK shieldsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK omniPopupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK hangWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void onCreate();
    void onSize(int width, int height);
    void onDpiChanged(UINT newDpi, const RECT* suggested);
    void onPaint();
    void ensureDeviceResources();
    void discardDeviceResources();

    ID2D1Bitmap* faviconBitmapForTab(const WebKitTab* tab);

    void updateLayout();
    void layoutAllWebViews();
    void updateSearchEditFont();
    void syncAddressBarFromActiveTab();
    void updateWindowTitle();
    void applyUiThemeResources();

    void toggleUiTheme();
    void toggleVerticalTabs();
    void toggleSplitView();
    void toggleBookmarkForActiveTab();
    void reloadEngineForProfileChange();
    void refreshLynxionTabs();

    void showShieldsPopover();
    void hideShieldsPopover();
    void refreshShieldsPopover();

    void showDownloadsPopover();
    void hideDownloadsPopover();
    void refreshDownloadsPopover();

    void showMediaPlayerPopover();
    void hideMediaPlayerPopover();
    void controlActiveMedia(const std::string& action, double volumeVal = 0.8);
    void triggerMediaDownloader();

    TabGroupInfo* findGroupById(const std::string& id);
    void createTabGroupForTab(uint64_t tabId);
    void applyPopupGlass(HWND popupHwnd);

    void showOmniboxSuggestions();
    void hideOmniboxSuggestions();
    void populateOmniboxSuggestions(const std::wstring& query);
    void paintOmniboxSuggestions();
    void acceptOmniboxSuggestion(int idx);

    void showHangingSitePopup();
    void hideHangingSitePopup();
    void paintHangingSitePopup();

    void openNewIncognitoWindow();
    void saveActivePageAs();
    void saveImageFromActiveTab();
    void viewActivePageSource();
    void printActivePage();
    void checkForUpdatesAsync(bool autoLaunchUpdater);
    void launchUpdaterExe(bool autoInstall);

    void openNewTab(const std::string& utf8Url = {}, bool pinned = false);
    void activateTab(size_t index);
    void activateTabById(uint64_t id);
    void closeTabById(uint64_t id);
    void reopenLastClosedTab();
    void cycleTab(bool forward);
    WebKitTab* activeTab() const;
    WebKitTab* findTabById(uint64_t id) const;

    void navigateFromOmnibox();
    void focusOmnibox();
    void showOverflowMenu();
    void showTabContextMenu(uint64_t tabId, POINT screenPt);
    void showProfilePopupMenu();
    void showExtensionsPopupMenu();
    void showSecurityPopupMenu();

    void toggleFindBar();
    void hideFindBar();
    void positionFindBar();
    void runFind(bool forward);

    void toggleCommandPalette();
    void hideCommandPalette();
    void populateCommandPalette(const std::wstring& filter);
    void paintCommandPalette();
    void executeSelectedCommand();

    HitTarget hitTestClientDip(float dipX, float dipY) const;
    float dpiScale() const { return static_cast<float>(m_dpi) / 96.0f; }
    float headerHeightDip() const;
    int headerHeightPx() const;
    int verticalRailWidthPx() const;
    RECT webContentRectPx() const;
    RECT primaryTabRectPx() const;
    RECT splitTabRectPx() const;

    HINSTANCE m_hInstance = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_searchEdit = nullptr;
    HFONT m_editFont = nullptr;
    HBRUSH m_editDarkBrush = nullptr;
    HBRUSH m_editLightBrush = nullptr;
    HICON m_appIconBig = nullptr;
    HICON m_appIconSmall = nullptr;
    UINT m_dpi = 96;
    int m_clientWidth = 1280;
    int m_clientHeight = 820;

    ID2D1Factory* m_d2dFactory = nullptr;
    IDWriteFactory* m_dwriteFactory = nullptr;
    IDWriteTextFormat* m_tabTextFormat = nullptr;
    IDWriteTextFormat* m_smallTextFormat = nullptr;
    IDWriteTextFormat* m_omniSubFormat = nullptr;
    IDWriteTextFormat* m_omniboxTextFormat = nullptr;
    ID2D1DCRenderTarget* m_renderTarget = nullptr;
    HDC m_backDc = nullptr;
    HBITMAP m_backDib = nullptr;
    HBITMAP m_backOldBmp = nullptr;
    int m_backWidth = 0;
    int m_backHeight = 0;
    ID2D1Bitmap* m_iconDarkBmp = nullptr;
    ID2D1Bitmap* m_iconLightBmp = nullptr;
    std::unordered_map<std::string, ID2D1Bitmap*> m_faviconBitmaps;
    D2D1_RECT_F m_searchTextRect{};

    std::string m_initialUrl;
    int m_uiThemeOverride = -1;
    std::wstring m_customDataDir;
    bool m_incognito = false;

    BrowserState m_state;
    AdblockEngine m_adblock;
    ExtensionManager m_extensions;
    FaviconCache m_favicons;
    std::unique_ptr<WebKitEngine> m_engine;
    std::unique_ptr<CustomPopupMenu> m_popupMenu;

    std::vector<std::unique_ptr<WebKitTab>> m_tabs;
    size_t m_activeIndex = 0;
    uint64_t m_nextTabId = 1;
    uint64_t m_splitTabId = 0;
    std::vector<ClosedTabRecord> m_closedTabs;

    // Adblock Shields Popover (uBO + Brave + Opera style)
    HWND m_shieldsHwnd = nullptr;
    std::unique_ptr<WebKitTab> m_shieldsTab;

    // Downloads Shelf Popover
    HWND m_downloadsHwnd = nullptr;
    std::unique_ptr<WebKitTab> m_downloadsTab;
    bool m_hasSessionDownload = false;
    size_t m_lastDownloadCount = 0;

    // Media Player & Media Downloader Popover
    HWND m_mediaHwnd = nullptr;
    std::unique_ptr<WebKitTab> m_mediaTab;
    uint64_t m_mediaTargetTabId = 0;

    // Tab Groups & Async Omnibox Suggestions
    std::vector<TabGroupInfo> m_tabGroups;
    uint64_t m_omniQuerySeq = 0;
    std::wstring m_lastOmniQuery;

    // Hanging Site Popover
    HWND m_hangHwnd = nullptr;
    std::vector<uint64_t> m_hangingTabIds;
    D2D1_RECT_F m_hangReloadBtn{};
    D2D1_RECT_F m_hangWaitBtn{};

    // Omnibox Suggestions Dropdown
    HWND m_omniPopupHwnd = nullptr;
    std::vector<OmniSuggestion> m_omniSuggestions;
    int m_omniHoverIdx = 0;
    D2D1_POINT_2F m_omniMouseDip{-999.0f, -999.0f};
    bool m_omniMouseInside = false;

    // Floating owned popups (Find Bar & Arc Command Palette)
    HWND m_findHwnd = nullptr;
    HWND m_findEdit = nullptr;
    HWND m_cmdHwnd = nullptr;
    HWND m_cmdEdit = nullptr;
    std::vector<CmdItem> m_cmdItems;
    int m_cmdHoverIdx = 0;
    D2D1_POINT_2F m_cmdMouseDip{-999.0f, -999.0f};
    bool m_cmdMouseInside = false;
    ULONGLONG m_cmdAnimStartMs = 0;
    bool m_cmdAnimActive = false;

    // Tab open/close slide+fade animations
    uint64_t m_animOpenTabId = 0;
    ULONGLONG m_animOpenStartMs = 0;
    std::vector<ClosingTabAnim> m_closingTabs;

    // Retained WebKit context menu items during active page right-click
    std::vector<WebContextMenuItem> m_pendingWebMenuItems;

    std::vector<HitTarget> m_hitTargets;
    D2D1_RECT_F m_searchPillRect{};
    HitTarget m_hoveredTarget{};
    HitTarget m_pressedTarget{};
    D2D1_POINT_2F m_mousePosDip{-999.0f, -999.0f};
    bool m_trackingMouseLeave = false;
    bool m_suppressEditChange = false;

    bool m_tabAnimActive = false;
    uint64_t m_tabAnimTargetId = 0;
    D2D1_RECT_F m_tabAnimStartRect{};
    D2D1_RECT_F m_tabAnimEndRect{};
    ULONGLONG m_tabAnimStartMs = 0;
};

} // namespace lynxion
