#include "browser_window.h"
#include "assets.h"
#include "gecko_tab.h"
#include "lynxion_pages.h"

#include <WebKit/WKPageFullScreenClient.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <winhttp.h>
#include <windowsx.h>
#include <shellapi.h>
#include <array>
#include <thread>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <thread>

namespace lynxion {

namespace {

constexpr wchar_t kWindowClassName[] = L"LynxionBrowserMainWindow";
constexpr wchar_t kFindWindowClass[] = L"LynxionFindPopup";
constexpr wchar_t kCmdWindowClass[] = L"LynxionCmdPalettePopup";
constexpr wchar_t kShieldsWindowClass[] = L"LynxionShieldsPopup";
constexpr wchar_t kDownloadsWindowClass[] = L"LynxionDownloadsPopup";
constexpr wchar_t kMediaWindowClass[] = L"LynxionMediaPopup";
constexpr wchar_t kOmniPopupClass[] = L"LynxionOmniSuggestPopup";
constexpr wchar_t kHangWindowClass[] = L"LynxionHangPopup";
constexpr UINT WM_APP_DOWNLOAD_PING = WM_APP + 201;
constexpr UINT WM_APP_CWS_INSTALL_DONE = WM_APP + 202;
constexpr UINT WM_APP_UPDATE_RESULT = WM_APP + 203;
constexpr UINT WM_APP_SEARCH_SUGGEST = WM_APP + 204;
constexpr float kResizeBorderDip = 6.0f;

struct SearchSuggestResult {
    uint64_t seq = 0;
    std::wstring query;
    std::vector<std::wstring> terms;
};

struct CwsInstallResult {
    std::string storeId;
    std::wstring extractDir;
    std::string error;
    std::string sourceType = "chrome";
    bool ok = false;
};

void applyOsWindowGlass(HWND hwnd, bool liquidGlass, const std::string& win11Transp, bool lightUi) {
    if (!hwnd) return;
    constexpr DWORD kImmersiveDarkMode = 20;
    BOOL useDark = lightUi ? FALSE : TRUE;
    DwmSetWindowAttribute(hwnd, kImmersiveDarkMode, &useDark, sizeof(useDark));

    constexpr DWORD kSystemBackdropType = 38;
    int backdrop = 1; // DWMSBT_NONE
    if (liquidGlass) backdrop = 3; // DWMSBT_TRANSIENTWINDOW (Acrylic Liquid Glass blur)
    else if (win11Transp == "mica") backdrop = 2; // DWMSBT_MAINWINDOW
    else if (win11Transp == "tabbed") backdrop = 4; // DWMSBT_TABBEDWINDOW
    DwmSetWindowAttribute(hwnd, kSystemBackdropType, &backdrop, sizeof(backdrop));

    struct AccentPolicy { int AccentState; int AccentFlags; DWORD GradientColor; int AnimationId; };
    struct WinCompAttrData { DWORD Attribute; PVOID Data; SIZE_T SizeOfData; };
    using SetWinCompFn = BOOL(WINAPI*)(HWND, WinCompAttrData*);
    static auto pSetWinComp = reinterpret_cast<SetWinCompFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    if (pSetWinComp) {
        AccentPolicy pol{};
        if (liquidGlass) {
            pol.AccentState = 4; // ACCENT_ENABLE_ACRYLICBLURBEHIND
            pol.GradientColor = lightUi ? 0x66F5F6FA : 0x7A18191D;
        } else {
            pol.AccentState = 0;
        }
        WinCompAttrData data{ 19, &pol, sizeof(pol) };
        pSetWinComp(hwnd, &data);
    }
}

struct UpdateCheckResult {
    bool checkedOk = false;
    bool updateAvailable = false;
    bool autoLaunch = false;
    std::string latestVersion;
    std::string msg;
};

constexpr UINT_PTR kEditSubclassId = 1;
constexpr UINT_PTR kTabAnimTimerId = 101;
constexpr UINT_PTR kCmdAnimTimerId = 102;
constexpr double kTabAnimDurationMs = 175.0;
constexpr double kTabOpenCloseAnimMs = 190.0;
constexpr int kEditControlId = 1001;
constexpr int kFindEditId = 1002;
constexpr int kFindPrevBtnId = 1003;
constexpr int kFindNextBtnId = 1004;
constexpr int kFindCloseBtnId = 1005;
constexpr int kCmdEditId = 1006;
constexpr int kCmdListId = 1007;

enum MenuCommandIds : int {
    kCmdNewTab = 2001,
    kCmdNewIncognitoWindow,
    kCmdCloseTab,
    kCmdReopenClosed,
    kCmdDuplicateTab,
    kCmdPinTab,
    kCmdToggleVerticalTabs,
    kCmdToggleSplit,
    kCmdCloseOtherTabs,
    kCmdReload,
    kCmdToggleLightUi,
    kCmdToggleAdblock,
    kCmdToggleBookmarksBar,
    kCmdFindInPage,
    kCmdCommandPalette,
    kCmdReaderView,
    kCmdSettings,
    kCmdShieldsPage,
    kCmdProfilesPage,
    kCmdExtensionsPage,
    kCmdBookmarksPage,
    kCmdHistoryPage,
    kCmdDownloadsPage,
    kCmdExperimentsPage,
    kCmdAboutPage,
    kCmdInspector,
    kCmdZoomIn,
    kCmdZoomOut,
    kCmdZoomReset,
    kCmdCopyCleanUrl,
    kCmdPickInstallExtension,
    kCmdSaveAs,
    kCmdPrint,
    kCmdViewSource,
    kCmdInspectElement,
    kCmdSaveImageAs,
    kCmdNewTabGroup,
    kCmdRemoveFromGroup,
    kCmdEngineWebKit,
    kCmdEngineChromium,
    kCmdEngineGecko,
    kCmdDynamicBase = 3000,
    kCmdGroupBase = 4000,
    kCmdWebContextBase = 5000,
};

struct UiPalette {
    D2D1_COLOR_F headerBg;
    D2D1_COLOR_F railBg;
    D2D1_COLOR_F hairline;
    D2D1_COLOR_F pillBg;
    D2D1_COLOR_F pillBorder;
    D2D1_COLOR_F pillFocusBorder;
    D2D1_COLOR_F tabActiveBg;
    D2D1_COLOR_F tabActiveBorder;
    D2D1_COLOR_F tabInactiveBg;
    D2D1_COLOR_F tabHoverBg;
    D2D1_COLOR_F textPrimary;
    D2D1_COLOR_F textMuted;
    D2D1_COLOR_F iconNormal;
    D2D1_COLOR_F iconHover;
    D2D1_COLOR_F iconDisabled;
    D2D1_COLOR_F iconHoverPill;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F shieldActive;
    D2D1_COLOR_F starGold;
    COLORREF editTextRef;
    COLORREF editBgRef;
};

inline D2D1_COLOR_F rgb(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

D2D1_COLOR_F parseHexColor(const std::string& hex, D2D1_COLOR_F fallback) {
    if (hex.size() == 7 && hex[0] == '#') {
        unsigned int val = 0;
        if (sscanf_s(hex.c_str() + 1, "%x", &val) == 1) {
            return rgb(
                static_cast<uint8_t>((val >> 16) & 0xFF),
                static_cast<uint8_t>((val >> 8) & 0xFF),
                static_cast<uint8_t>(val & 0xFF));
        }
    }
    return fallback;
}

uint32_t parseHexUint(const std::string& hex, uint32_t fallback = 0x3b82f6) {
    if (hex.size() == 7 && hex[0] == '#') {
        unsigned int val = 0;
        if (sscanf_s(hex.c_str() + 1, "%x", &val) == 1) return val;
    }
    return fallback;
}

UiPalette getPalette(bool light, const std::string& accentName, bool accentTint = false, bool incognito = false) {
    uint32_t accentHex = incognito ? 0x8b5cf6 : accentColorRgb(accentName, light);
    D2D1_COLOR_F acc = rgb(
        static_cast<uint8_t>((accentHex >> 16) & 0xFF),
        static_cast<uint8_t>((accentHex >> 8) & 0xFF),
        static_cast<uint8_t>(accentHex & 0xFF));
    auto mixTint = [&](D2D1_COLOR_F base, float ratio) -> D2D1_COLOR_F {
        if (!accentTint && !incognito) return base;
        float r = incognito ? std::max(ratio, 0.14f) : ratio;
        return D2D1::ColorF(
            base.r * (1.0f - r) + acc.r * r,
            base.g * (1.0f - r) + acc.g * r,
            base.b * (1.0f - r) + acc.b * r,
            base.a);
    };
    if (light) {
        return UiPalette{
            mixTint(rgb(242, 243, 246), 0.12f),
            mixTint(rgb(236, 238, 242), 0.10f),
            rgb(214, 217, 224),
            rgb(227, 229, 235),
            rgb(202, 206, 214),
            acc,
            rgb(255, 255, 255),
            rgb(206, 210, 220),
            rgb(196, 200, 212, 0.25f),
            rgb(208, 212, 224, 0.45f),
            rgb(24, 24, 27),
            rgb(118, 122, 132),
            rgb(76, 80, 90),
            rgb(18, 18, 22),
            rgb(172, 176, 186),
            rgb(220, 223, 231),
            acc,
            rgb(22, 163, 74),
            rgb(234, 179, 8),
            RGB(24, 24, 27),
            RGB(227, 229, 235),
        };
    }
    return UiPalette{
        mixTint(rgb(34, 34, 36), 0.14f),
        mixTint(rgb(28, 28, 31), 0.12f),
        rgb(52, 52, 56),
        rgb(62, 62, 66),
        rgb(78, 78, 84),
        acc,
        rgb(62, 62, 66),
        rgb(82, 82, 90),
        rgb(76, 78, 86, 0.25f),
        rgb(82, 84, 94, 0.45f),
        rgb(242, 242, 245),
        rgb(156, 160, 168),
        rgb(176, 176, 184),
        rgb(245, 245, 248),
        rgb(96, 96, 104),
        rgb(62, 62, 66),
        acc,
        rgb(74, 222, 128),
        rgb(250, 204, 21),
        RGB(242, 242, 245),
        RGB(62, 62, 66),
    };
}

bool rectContains(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

template <typename T>
void safeRelease(T*& ptr) {
    if (ptr) { ptr->Release(); ptr = nullptr; }
}

void drawArrowGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, float dir) {
    D2D1_POINT_2F tail = D2D1::Point2F(c.x - dir * 5.0f, c.y);
    D2D1_POINT_2F tip = D2D1::Point2F(c.x + dir * 5.0f, c.y);
    rt->DrawLine(tail, tip, brush, 1.55f);
    rt->DrawLine(tip, D2D1::Point2F(tip.x - dir * 4.0f, c.y - 4.0f), brush, 1.55f);
    rt->DrawLine(tip, D2D1::Point2F(tip.x - dir * 4.0f, c.y + 4.0f), brush, 1.55f);
}

void drawCrossGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, float r, float stroke = 1.4f) {
    rt->DrawLine(D2D1::Point2F(c.x - r, c.y - r), D2D1::Point2F(c.x + r, c.y + r), brush, stroke);
    rt->DrawLine(D2D1::Point2F(c.x - r, c.y + r), D2D1::Point2F(c.x + r, c.y - r), brush, stroke);
}

void drawPlusGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, float r) {
    rt->DrawLine(D2D1::Point2F(c.x - r, c.y), D2D1::Point2F(c.x + r, c.y), brush, 1.5f);
    rt->DrawLine(D2D1::Point2F(c.x, c.y - r), D2D1::Point2F(c.x, c.y + r), brush, 1.5f);
}

void drawMinimizeGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    rt->DrawLine(D2D1::Point2F(c.x - 5.0f, c.y + 1.0f), D2D1::Point2F(c.x + 5.0f, c.y + 1.0f), brush, 1.3f);
}

void drawMaximizeGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, bool maximized) {
    if (maximized) {
        D2D1_RECT_F front = D2D1::RectF(c.x - 5.0f, c.y - 2.5f, c.x + 2.5f, c.y + 5.0f);
        rt->DrawRectangle(front, brush, 1.25f);
        rt->DrawLine(D2D1::Point2F(c.x - 2.5f, c.y - 5.0f), D2D1::Point2F(c.x + 5.0f, c.y - 5.0f), brush, 1.25f);
        rt->DrawLine(D2D1::Point2F(c.x + 5.0f, c.y - 5.0f), D2D1::Point2F(c.x + 5.0f, c.y + 2.5f), brush, 1.25f);
    } else {
        D2D1_RECT_F r = D2D1::RectF(c.x - 4.5f, c.y - 4.5f, c.x + 4.5f, c.y + 4.5f);
        rt->DrawRectangle(r, brush, 1.25f);
    }
}

void drawHomeGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    D2D1_POINT_2F top = D2D1::Point2F(c.x, c.y - 5.0f);
    rt->DrawLine(D2D1::Point2F(c.x - 5.5f, c.y - 0.5f), top, brush, 1.35f);
    rt->DrawLine(top, D2D1::Point2F(c.x + 5.5f, c.y - 0.5f), brush, 1.35f);
    rt->DrawLine(D2D1::Point2F(c.x - 3.8f, c.y + 0.5f), D2D1::Point2F(c.x - 3.8f, c.y + 5.0f), brush, 1.35f);
    rt->DrawLine(D2D1::Point2F(c.x + 3.8f, c.y + 0.5f), D2D1::Point2F(c.x + 3.8f, c.y + 5.0f), brush, 1.35f);
    rt->DrawLine(D2D1::Point2F(c.x - 3.8f, c.y + 5.0f), D2D1::Point2F(c.x + 3.8f, c.y + 5.0f), brush, 1.35f);
}

void drawReloadGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    constexpr float r = 4.6f;
    constexpr int steps = 14;
    constexpr float startA = -0.35f;
    constexpr float endA = 5.15f;
    D2D1_POINT_2F prev = D2D1::Point2F(c.x + r * std::cos(startA), c.y + r * std::sin(startA));
    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / steps;
        float a = startA + t * (endA - startA);
        D2D1_POINT_2F next = D2D1::Point2F(c.x + r * std::cos(a), c.y + r * std::sin(a));
        rt->DrawLine(prev, next, brush, 1.35f);
        prev = next;
    }
    D2D1_POINT_2F head = D2D1::Point2F(c.x + r * std::cos(startA), c.y + r * std::sin(startA));
    rt->DrawLine(head, D2D1::Point2F(head.x - 3.0f, head.y - 1.5f), brush, 1.35f);
    rt->DrawLine(head, D2D1::Point2F(head.x + 0.5f, head.y - 3.3f), brush, 1.35f);
}

void drawShieldGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, bool enabled) {
    D2D1_POINT_2F top = D2D1::Point2F(c.x, c.y - 5.5f);
    D2D1_POINT_2F topL = D2D1::Point2F(c.x - 4.5f, c.y - 4.0f);
    D2D1_POINT_2F topR = D2D1::Point2F(c.x + 4.5f, c.y - 4.0f);
    D2D1_POINT_2F midL = D2D1::Point2F(c.x - 4.2f, c.y + 1.0f);
    D2D1_POINT_2F midR = D2D1::Point2F(c.x + 4.2f, c.y + 1.0f);
    D2D1_POINT_2F bot = D2D1::Point2F(c.x, c.y + 5.6f);
    rt->DrawLine(top, topL, brush, 1.35f);
    rt->DrawLine(top, topR, brush, 1.35f);
    rt->DrawLine(topL, midL, brush, 1.35f);
    rt->DrawLine(topR, midR, brush, 1.35f);
    rt->DrawLine(midL, bot, brush, 1.35f);
    rt->DrawLine(midR, bot, brush, 1.35f);
    if (enabled) {
        rt->DrawLine(D2D1::Point2F(c.x - 2.0f, c.y + 0.2f), D2D1::Point2F(c.x - 0.4f, c.y + 1.8f), brush, 1.35f);
        rt->DrawLine(D2D1::Point2F(c.x - 0.4f, c.y + 1.8f), D2D1::Point2F(c.x + 2.4f, c.y - 1.5f), brush, 1.35f);
    } else {
        rt->DrawLine(D2D1::Point2F(c.x - 4.5f, c.y + 4.5f), D2D1::Point2F(c.x + 4.5f, c.y - 4.5f), brush, 1.35f);
    }
}

void drawSidebarGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    D2D1_RECT_F r = D2D1::RectF(c.x - 5.5f, c.y - 4.5f, c.x + 5.5f, c.y + 4.5f);
    rt->DrawRectangle(r, brush, 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x - 1.8f, c.y - 4.5f), D2D1::Point2F(c.x - 1.8f, c.y + 4.5f), brush, 1.3f);
}

void drawSplitGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    D2D1_RECT_F r = D2D1::RectF(c.x - 5.5f, c.y - 4.5f, c.x + 5.5f, c.y + 4.5f);
    rt->DrawRectangle(r, brush, 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x, c.y - 4.5f), D2D1::Point2F(c.x, c.y + 4.5f), brush, 1.3f);
}

void drawPuzzleGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    D2D1_RECT_F r = D2D1::RectF(c.x - 4.5f, c.y - 3.5f, c.x + 4.5f, c.y + 4.5f);
    rt->DrawRectangle(r, brush, 1.3f);
    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y - 4.5f), 1.8f, 1.8f), brush, 1.25f);
    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(c.x + 5.0f, c.y + 0.5f), 1.6f, 1.6f), brush, 1.25f);
}

void drawReaderGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    rt->DrawLine(D2D1::Point2F(c.x - 4.5f, c.y - 3.5f), D2D1::Point2F(c.x + 4.5f, c.y - 3.5f), brush, 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x - 4.5f, c.y), D2D1::Point2F(c.x + 4.5f, c.y), brush, 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x - 4.5f, c.y + 3.5f), D2D1::Point2F(c.x + 2.0f, c.y + 3.5f), brush, 1.3f);
}

void drawStarGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, bool filled) {
    D2D1_POINT_2F pts[5];
    for (int i = 0; i < 5; ++i) {
        float a = -1.570796f + static_cast<float>(i) * 2.513274f;
        pts[i] = D2D1::Point2F(c.x + 5.0f * std::cos(a), c.y + 5.0f * std::sin(a));
    }
    for (int i = 0; i < 5; ++i) {
        rt->DrawLine(pts[i], pts[(i + 1) % 5], brush, filled ? 1.5f : 1.2f);
    }
    if (filled) rt->FillEllipse(D2D1::Ellipse(c, 2.1f, 2.1f), brush);
}

void drawLockGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, bool secure) {
    D2D1_RECT_F body = D2D1::RectF(c.x - 3.5f, c.y - 0.5f, c.x + 3.5f, c.y + 4.5f);
    rt->DrawRectangle(body, brush, 1.2f);
    if (secure) {
        rt->DrawLine(D2D1::Point2F(c.x - 2.2f, c.y - 0.5f), D2D1::Point2F(c.x - 2.2f, c.y - 3.2f), brush, 1.2f);
        rt->DrawLine(D2D1::Point2F(c.x + 2.2f, c.y - 0.5f), D2D1::Point2F(c.x + 2.2f, c.y - 3.2f), brush, 1.2f);
        rt->DrawLine(D2D1::Point2F(c.x - 2.2f, c.y - 3.2f), D2D1::Point2F(c.x + 2.2f, c.y - 3.2f), brush, 1.2f);
    }
}

void drawThemeGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c, bool isLightUi) {
    if (isLightUi) {
        rt->DrawEllipse(D2D1::Ellipse(c, 4.4f, 4.4f), brush, 1.35f);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x - 1.2f, c.y), 2.0f, 3.2f), brush);
    } else {
        rt->DrawEllipse(D2D1::Ellipse(c, 2.7f, 2.7f), brush, 1.35f);
        for (int i = 0; i < 8; ++i) {
            float a = static_cast<float>(i) * 0.785398f;
            rt->DrawLine(
                D2D1::Point2F(c.x + 4.3f * std::cos(a), c.y + 4.3f * std::sin(a)),
                D2D1::Point2F(c.x + 5.6f * std::cos(a), c.y + 5.6f * std::sin(a)),
                brush, 1.25f);
        }
    }
}

void drawDownloadGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    rt->DrawLine(D2D1::Point2F(c.x, c.y - 5.2f), D2D1::Point2F(c.x, c.y + 2.2f), brush, 1.4f);
    rt->DrawLine(D2D1::Point2F(c.x - 3.3f, c.y - 0.8f), D2D1::Point2F(c.x, c.y + 2.4f), brush, 1.4f);
    rt->DrawLine(D2D1::Point2F(c.x + 3.3f, c.y - 0.8f), D2D1::Point2F(c.x, c.y + 2.4f), brush, 1.4f);
    rt->DrawLine(D2D1::Point2F(c.x - 5.0f, c.y + 5.0f), D2D1::Point2F(c.x + 5.0f, c.y + 5.0f), brush, 1.4f);
}

void drawDotsGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    for (float dx : {-4.0f, 0.0f, 4.0f}) {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x + dx, c.y), 1.25f, 1.25f), brush);
    }
}

void drawVideoGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(c.x - 6.0f, c.y - 3.8f, c.x + 2.0f, c.y + 3.8f), 1.5f, 1.5f), brush, 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x + 2.2f, c.y - 1.5f), D2D1::Point2F(c.x + 6.0f, c.y - 3.5f), brush, 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x + 6.0f, c.y - 3.5f), D2D1::Point2F(c.x + 6.0f, c.y + 3.5f), brush, 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x + 6.0f, c.y + 3.5f), D2D1::Point2F(c.x + 2.2f, c.y + 1.5f), brush, 1.3f);
}

void drawMusicGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, D2D1_POINT_2F c) {
    rt->DrawLine(D2D1::Point2F(c.x - 1.2f, c.y + 3.2f), D2D1::Point2F(c.x - 1.2f, c.y - 4.5f), brush, 1.4f);
    rt->DrawLine(D2D1::Point2F(c.x - 1.2f, c.y - 4.5f), D2D1::Point2F(c.x + 4.5f, c.y - 5.5f), brush, 1.4f);
    rt->DrawLine(D2D1::Point2F(c.x + 4.5f, c.y - 5.5f), D2D1::Point2F(c.x + 4.5f, c.y + 2.0f), brush, 1.4f);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x - 2.8f, c.y + 3.5f), 2.1f, 1.6f), brush);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x + 2.9f, c.y + 2.3f), 2.1f, 1.6f), brush);
}

std::wstring searchEngineDisplayNameW(const std::string& engine) {
    if (engine == "google") return L"Google";
    if (engine == "brave") return L"Brave Search";
    if (engine == "startpage") return L"Startpage";
    if (engine == "bing") return L"Bing";
    return L"DuckDuckGo";
}

std::wstring omniboxPlaceholderW(const BrowserSettings& s) {
    return L"Search " + searchEngineDisplayNameW(s.searchEngine) + L" or insert a link";
}

std::wstring formatInternalLynxionTitleW(const std::string& urlUtf8) {
    std::string norm = normalizeLynxionUrl(urlUtf8);
    std::string low;
    low.reserve(norm.size());
    for (unsigned char c : norm) low.push_back(static_cast<char>(std::tolower(c)));

    if (low.rfind("lynxion://", 0) != 0) return utf8ToWide(urlUtf8);
    std::string rest = low.substr(10);
    size_t stop = rest.find_first_of("/?#");
    std::string host = (stop == std::string::npos) ? rest : rest.substr(0, stop);

    if (host == "experiments" || host == "flags") return L"Experiments";
    if (host == "settings") return L"Settings";
    if (host == "shields" || host == "adblock") return L"Shields";
    if (host == "profiles") return L"Profiles";
    if (host == "extensions") return L"Extensions";
    if (host == "extension" || host == "extension-options") return L"Extension";
    if (host == "bookmarks") return L"Bookmarks";
    if (host == "history") return L"History";
    if (host == "downloads") return L"Downloads";
    if (host == "about" || host == "version") return L"About Lynxion";
    if (host == "crash") return L"Tab Crashed";
    if (host == "offline") return L"Offline";
    if (host == "privacy") return L"Privacy";
    if (host == "appearance") return L"Appearance";
    if (host.empty() || host == "newtab" || host == "start" || host == "home") return L"New Tab";

    host[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(host[0])));
    return utf8ToWide(host);
}

std::wstring formatCleanHostW(const std::wstring& url) {
    size_t schemePos = url.find(L"://");
    if (schemePos == std::wstring::npos) return url;
    size_t start = schemePos + 3;
    if (start >= url.size()) return url;
    size_t end = url.find_first_of(L"/?#", start);
    std::wstring authority = (end == std::wstring::npos) ? url.substr(start) : url.substr(start, end - start);
    size_t atPos = authority.rfind(L'@');
    if (atPos != std::wstring::npos) authority = authority.substr(atPos + 1);
    size_t colonPos = authority.find(L':');
    if (colonPos != std::wstring::npos) authority = authority.substr(0, colonPos);
    if (authority.size() > 4 &&
        (authority[0] == L'w' || authority[0] == L'W') &&
        (authority[1] == L'w' || authority[1] == L'W') &&
        (authority[2] == L'w' || authority[2] == L'W') &&
        authority[3] == L'.') {
        authority = authority.substr(4);
    }
    for (wchar_t& ch : authority) ch = static_cast<wchar_t>(std::towlower(ch));
    return authority.empty() ? url : authority;
}

} // namespace

BrowserWindow::BrowserWindow(HINSTANCE hInstance)
    : m_hInstance(hInstance) {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2dFactory);
    DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED,
        __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&m_dwriteFactory));
    if (m_dwriteFactory) {
        IDWriteFontCollection* fontCol = assets().outfitFontCollection(m_dwriteFactory);
        const wchar_t* family = fontCol ? L"Outfit" : assets().uiFontFamilyName();

        m_dwriteFactory->CreateTextFormat(
            family, fontCol, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 12.2f, L"", &m_tabTextFormat);
        if (m_tabTextFormat) {
            m_tabTextFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_tabTextFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            IDWriteInlineObject* ellipsis = nullptr;
            if (SUCCEEDED(m_dwriteFactory->CreateEllipsisTrimmingSign(m_tabTextFormat, &ellipsis))) {
                m_tabTextFormat->SetTrimming(&trimming, ellipsis);
                ellipsis->Release();
            }
        }
        m_dwriteFactory->CreateTextFormat(
            family, fontCol, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 10.5f, L"", &m_smallTextFormat);
        if (m_smallTextFormat) {
            m_smallTextFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_smallTextFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_smallTextFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
        m_dwriteFactory->CreateTextFormat(
            family, fontCol, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 10.8f, L"", &m_omniSubFormat);
        if (m_omniSubFormat) {
            m_omniSubFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_omniSubFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_omniSubFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            IDWriteInlineObject* ellipsis = nullptr;
            if (SUCCEEDED(m_dwriteFactory->CreateEllipsisTrimmingSign(m_omniSubFormat, &ellipsis))) {
                m_omniSubFormat->SetTrimming(&trimming, ellipsis);
                ellipsis->Release();
            }
        }
        m_dwriteFactory->CreateTextFormat(
            family, fontCol, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 12.5f, L"", &m_omniboxTextFormat);
        if (m_omniboxTextFormat) {
            m_omniboxTextFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_omniboxTextFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_omniboxTextFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            IDWriteInlineObject* ellipsis = nullptr;
            if (SUCCEEDED(m_dwriteFactory->CreateEllipsisTrimmingSign(m_omniboxTextFormat, &ellipsis))) {
                m_omniboxTextFormat->SetTrimming(&trimming, ellipsis);
                ellipsis->Release();
            }
        }
    }
    m_popupMenu = std::make_unique<CustomPopupMenu>(m_hInstance, m_d2dFactory, m_dwriteFactory);
    m_editDarkBrush = CreateSolidBrush(RGB(62, 62, 66));
    m_editLightBrush = CreateSolidBrush(RGB(227, 229, 235));
}

BrowserWindow::~BrowserWindow() {
    for (auto& it : m_pendingWebMenuItems) {
        if (it.wkItem) WKRelease(it.wkItem);
    }
    m_pendingWebMenuItems.clear();
    m_downloadsTab.reset();
    if (m_downloadsHwnd) { DestroyWindow(m_downloadsHwnd); m_downloadsHwnd = nullptr; }
    m_shieldsTab.reset();
    if (m_shieldsHwnd) { DestroyWindow(m_shieldsHwnd); m_shieldsHwnd = nullptr; }
    m_popupMenu.reset();
    m_tabs.clear();
    m_engine.reset();
    discardDeviceResources();
    safeRelease(m_omniboxTextFormat);
    safeRelease(m_omniSubFormat);
    safeRelease(m_smallTextFormat);
    safeRelease(m_tabTextFormat);
    safeRelease(m_dwriteFactory);
    safeRelease(m_d2dFactory);
    if (m_editFont) { DeleteObject(m_editFont); m_editFont = nullptr; }
    if (m_editDarkBrush) { DeleteObject(m_editDarkBrush); m_editDarkBrush = nullptr; }
    if (m_editLightBrush) { DeleteObject(m_editLightBrush); m_editLightBrush = nullptr; }
}

bool BrowserWindow::create(
    int nCmdShow, const std::string& initialUrl, int uiThemeOverride, const std::wstring& customDataDir, bool incognito) {
    m_initialUrl = initialUrl;
    m_uiThemeOverride = uiThemeOverride;
    m_customDataDir = customDataDir;
    m_incognito = incognito;

    m_appIconBig = static_cast<HICON>(LoadImageW(m_hInstance, MAKEINTRESOURCEW(101), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    m_appIconSmall = static_cast<HICON>(LoadImageW(m_hInstance, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = m_hInstance;
    wc.hIcon = m_appIconBig;
    wc.hIconSm = m_appIconSmall;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    WNDCLASSEXW fwc{};
    fwc.cbSize = sizeof(fwc);
    fwc.lpfnWndProc = findWndProc;
    fwc.hInstance = m_hInstance;
    fwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    fwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    fwc.lpszClassName = kFindWindowClass;
    RegisterClassExW(&fwc);

    WNDCLASSEXW cwc{};
    cwc.cbSize = sizeof(cwc);
    cwc.lpfnWndProc = cmdWndProc;
    cwc.hInstance = m_hInstance;
    cwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    cwc.lpszClassName = kCmdWindowClass;
    RegisterClassExW(&cwc);

    WNDCLASSEXW swc{};
    swc.cbSize = sizeof(swc);
    swc.style = CS_DROPSHADOW;
    swc.lpfnWndProc = shieldsWndProc;
    swc.hInstance = m_hInstance;
    swc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    swc.lpszClassName = kShieldsWindowClass;
    RegisterClassExW(&swc);

    WNDCLASSEXW dwc{};
    dwc.cbSize = sizeof(dwc);
    dwc.style = CS_DROPSHADOW;
    dwc.lpfnWndProc = shieldsWndProc;
    dwc.hInstance = m_hInstance;
    dwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    dwc.lpszClassName = kDownloadsWindowClass;
    RegisterClassExW(&dwc);

    WNDCLASSEXW mwc{};
    mwc.cbSize = sizeof(mwc);
    mwc.style = CS_DROPSHADOW;
    mwc.lpfnWndProc = shieldsWndProc;
    mwc.hInstance = m_hInstance;
    mwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mwc.lpszClassName = kMediaWindowClass;
    RegisterClassExW(&mwc);

    WNDCLASSEXW owc{};
    owc.cbSize = sizeof(owc);
    owc.style = CS_DROPSHADOW;
    owc.lpfnWndProc = omniPopupWndProc;
    owc.hInstance = m_hInstance;
    owc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    owc.lpszClassName = kOmniPopupClass;
    RegisterClassExW(&owc);

    WNDCLASSEXW hwc{};
    hwc.cbSize = sizeof(hwc);
    hwc.style = CS_DROPSHADOW;
    hwc.lpfnWndProc = hangWndProc;
    hwc.hInstance = m_hInstance;
    hwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    hwc.lpszClassName = kHangWindowClass;
    RegisterClassExW(&hwc);

    m_hwnd = CreateWindowExW(
        0,
        kWindowClassName,
        L"Lynxion",
        WS_OVERLAPPED | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 820,
        nullptr, nullptr, m_hInstance, this);
    if (!m_hwnd) return false;

    WTA_OPTIONS wta{
        WTNCA_NODRAWCAPTION | WTNCA_NODRAWICON | WTNCA_NOSYSMENU,
        WTNCA_NODRAWCAPTION | WTNCA_NODRAWICON | WTNCA_NOSYSMENU
    };
    SetWindowThemeAttribute(m_hwnd, WTA_NONCLIENT, &wta, sizeof(wta));

    if (m_appIconBig) SendMessageW(m_hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(m_appIconBig));
    if (m_appIconSmall) SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(m_appIconSmall));

    constexpr DWORD kCornerPrefAttr = 33;
    constexpr DWORD kRoundCorner = 2;
    DwmSetWindowAttribute(m_hwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
    MARGINS shadow{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(m_hwnd, &shadow);
    applyUiThemeResources();

    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(m_hwnd, nCmdShow);
    UpdateWindow(m_hwnd);
    return true;
}

float BrowserWindow::headerHeightDip() const {
    bool vert = m_state.settings().verticalTabs;
    bool oneLine = !vert && m_state.settings().oneLineUi;
    bool compact = m_state.settings().compactBar;
    float base = (vert || oneLine) ? (compact ? 38.0f : 44.0f) : (compact ? 64.0f : 76.0f);
    if (m_state.settings().showBookmarksBar) base += 28.0f;
    return base;
}

int BrowserWindow::headerHeightPx() const {
    return static_cast<int>(std::lround(headerHeightDip() * dpiScale()));
}

int BrowserWindow::verticalRailWidthPx() const {
    if (!m_state.settings().verticalTabs) return 0;
    return static_cast<int>(std::lround(static_cast<float>(m_state.settings().verticalTabsWidth) * dpiScale()));
}

RECT BrowserWindow::webContentRectPx() const {
    int left = verticalRailWidthPx();
    int top = headerHeightPx();
    int right = std::max(left + 1, m_clientWidth);
    return RECT{left, top, right, std::max(top + 1, m_clientHeight)};
}

RECT BrowserWindow::primaryTabRectPx() const {
    RECT full = webContentRectPx();
    if (m_splitTabId != 0 && findTabById(m_splitTabId) && activeTab() && m_splitTabId != activeTab()->id()) {
        int mid = (full.left + full.right) / 2 - 1;
        return RECT{full.left, full.top, std::max<LONG>(full.left + 1, mid), full.bottom};
    }
    return full;
}

RECT BrowserWindow::splitTabRectPx() const {
    RECT full = webContentRectPx();
    int mid = (full.left + full.right) / 2 + 1;
    return RECT{std::min<LONG>(mid, full.right - 1), full.top, full.right, full.bottom};
}

void BrowserWindow::layoutAllWebViews() {
    auto* act = activeTab();
    WebKitTab* split = (m_splitTabId != 0) ? findTabById(m_splitTabId) : nullptr;
    if (split == act) split = nullptr;

    for (auto& t : m_tabs) {
        if (t.get() == act) t->show(primaryTabRectPx());
        else if (t.get() == split) t->show(splitTabRectPx());
        else t->hide();
    }
    positionFindBar();
}

void BrowserWindow::applyUiThemeResources() {
    if (!m_hwnd) return;
    bool lightUi = m_state.settings().lightUi;
    const std::string& transp = m_state.settings().win11Transparency;
    bool glass = m_state.settings().liquidGlass;
    applyOsWindowGlass(m_hwnd, glass, transp, lightUi);

    bool useExtend = glass || (transp == "mica" || transp == "tabbed");
    MARGINS margins = useExtend ? MARGINS{-1, -1, -1, -1} : MARGINS{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(m_hwnd, &margins);

    for (auto& t : m_tabs) t->applyBrowserTheme(lightUi);
    if (m_shieldsTab) m_shieldsTab->applyBrowserTheme(lightUi);
    if (m_downloadsTab) m_downloadsTab->applyBrowserTheme(lightUi);
    if (m_mediaTab) m_mediaTab->applyBrowserTheme(lightUi);
    if (m_popupMenu) m_popupMenu->setAccentRgb(accentColorRgb(m_state.settings().accentColor, lightUi));
    if (m_searchEdit) InvalidateRect(m_searchEdit, nullptr, TRUE);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::applyPopupGlass(HWND popupHwnd) {
    if (!popupHwnd) return;
    applyOsWindowGlass(popupHwnd, m_state.settings().liquidGlass, m_state.settings().win11Transparency, m_state.settings().lightUi);
}

BrowserWindow::TabGroupInfo* BrowserWindow::findGroupById(const std::string& id) {
    if (id.empty()) return nullptr;
    for (auto& g : m_tabGroups) if (g.id == id) return &g;
    return nullptr;
}

void BrowserWindow::createTabGroupForTab(uint64_t tabId) {
    auto* t = findTabById(tabId);
    if (!t) return;
    static const uint32_t kGroupColors[] = { 0x3b82f6, 0xa855f7, 0xec4899, 0x10b981, 0xf97316, 0x06b6d4 };
    size_t idx = m_tabGroups.size();
    std::string gid = "grp_" + std::to_string(GetTickCount64()) + "_" + std::to_string(idx + 1);
    std::wstring title = L"Group " + std::to_wstring(idx + 1);
    m_tabGroups.push_back({gid, title, kGroupColors[idx % 6], false});
    t->setGroupId(gid);
    updateLayout();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::toggleUiTheme() {
    auto& s = m_state.settings();
    s.themeMode = s.lightUi ? "dark" : "light";
    m_state.refreshEffectiveTheme();
    m_state.saveSettings();
    applyUiThemeResources();
    refreshLynxionTabs();
    refreshShieldsPopover();
}

void BrowserWindow::toggleVerticalTabs() {
    m_state.settings().verticalTabs = !m_state.settings().verticalTabs;
    m_state.saveSettings();
    updateLayout();
    layoutAllWebViews();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::toggleSplitView() {
    if (!m_state.settings().extraSplitView) return;
    auto* act = activeTab();
    if (!act) return;
    if (m_splitTabId != 0) {
        m_splitTabId = 0;
        layoutAllWebViews();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (m_tabs.size() < 2) {
        uint64_t leftId = act->id();
        openNewTab();
        m_splitTabId = leftId;
    } else {
        size_t otherIdx = (m_activeIndex + 1) % m_tabs.size();
        m_splitTabId = m_tabs[otherIdx]->id();
    }
    layoutAllWebViews();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::toggleBookmarkForActiveTab() {
    auto* tab = activeTab();
    if (!tab) return;
    std::string u = wideToUtf8(tab->url());
    if (u.empty() || isNewTabLynxionUrl(tab->url())) return;
    m_state.toggleBookmark(wideToUtf8(tab->title()), u);
    updateLayout();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::refreshLynxionTabs() {
    for (auto& t : m_tabs) {
        if (t->isInternalPage()) t->reload();
    }
}

void BrowserWindow::showShieldsPopover() {
    if (m_shieldsHwnd && IsWindowVisible(m_shieldsHwnd)) {
        hideShieldsPopover();
        return;
    }
    if (!m_engine) return;

    float s = dpiScale();
    int w = static_cast<int>(std::lround(336.0f * s));
    int h = static_cast<int>(std::lround(442.0f * s));

    POINT anchor{};
    for (const auto& t : m_hitTargets) {
        if (t.zone == HitZone::Adblock) {
            anchor.x = static_cast<LONG>(std::lround(t.rect.right * s));
            anchor.y = static_cast<LONG>(std::lround((t.rect.bottom + 6.0f) * s));
            break;
        }
    }
    ClientToScreen(m_hwnd, &anchor);
    int x = anchor.x - w;
    int y = anchor.y;

    HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        x = std::clamp<int>(x, mi.rcWork.left + 8, std::max<int>(mi.rcWork.left + 8, mi.rcWork.right - w - 8));
        y = std::clamp<int>(y, mi.rcWork.top + 8, std::max<int>(mi.rcWork.top + 8, mi.rcWork.bottom - h - 8));
    }

    if (!m_shieldsHwnd) {
        m_shieldsHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            kShieldsWindowClass,
            L"Lynxion Shields",
            WS_POPUP | WS_CLIPCHILDREN,
            x, y, w, h,
            m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_shieldsHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

        WKPageConfigurationRef conf = m_engine->createPageConfiguration();
        m_shieldsTab = std::make_unique<WebKitTab>(
            999998, m_shieldsHwnd, m_engine.get(), conf, RECT{0, 0, w, h}, s, this);
        WKRelease(conf);
    }

    constexpr DWORD kCornerPrefAttr = 33;
    constexpr DWORD kRoundCorner = 2;
    DwmSetWindowAttribute(m_shieldsHwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
    constexpr DWORD kImmersiveDarkMode = 20;
    BOOL useDark = m_state.settings().lightUi ? FALSE : TRUE;
    DwmSetWindowAttribute(m_shieldsHwnd, kImmersiveDarkMode, &useDark, sizeof(useDark));

    SetWindowPos(m_shieldsHwnd, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);
    if (m_shieldsTab) {
        m_shieldsTab->setBounds(RECT{0, 0, w, h});
        m_shieldsTab->setScaleFactor(s);
        refreshShieldsPopover();
        m_shieldsTab->show(RECT{0, 0, w, h});
        m_shieldsTab->applyBrowserTheme(m_state.settings().lightUi);
    }
    SetForegroundWindow(m_shieldsHwnd);
}

void BrowserWindow::hideShieldsPopover() {
    if (m_shieldsHwnd && IsWindowVisible(m_shieldsHwnd)) {
        ShowWindow(m_shieldsHwnd, SW_HIDE);
    }
}

void BrowserWindow::refreshShieldsPopover() {
    if (!m_shieldsTab) return;
    auto* tab = activeTab();
    std::string host = tab ? FaviconCache::hostFromUrl(wideToUtf8(tab->url())) : "";
    uint64_t hits = tab ? tab->blockedCount() : 0;
    m_shieldsTab->applyBrowserTheme(m_state.settings().lightUi);
    m_shieldsTab->loadRawHtml(
        buildShieldsPopupHtml(m_state, m_adblock, host, hits),
        L"lynxion://shields-popover", L"Shields");
}

void BrowserWindow::showDownloadsPopover() {
    if (m_downloadsHwnd && IsWindowVisible(m_downloadsHwnd)) {
        hideDownloadsPopover();
        return;
    }
    if (!m_engine) return;
    hideShieldsPopover();

    float s = dpiScale();
    int w = static_cast<int>(std::lround(344.0f * s));
    int h = static_cast<int>(std::lround(380.0f * s));

    POINT anchor{};
    bool foundAnchor = false;
    for (const auto& t : m_hitTargets) {
        if (t.zone == HitZone::DownloadsBtn || t.zone == HitZone::ProfileChip || t.zone == HitZone::Menu) {
            anchor.x = static_cast<LONG>(std::lround(t.rect.right * s));
            anchor.y = static_cast<LONG>(std::lround((t.rect.bottom + 6.0f) * s));
            foundAnchor = true;
            if (t.zone == HitZone::DownloadsBtn) break;
        }
    }
    if (!foundAnchor) {
        anchor.x = static_cast<LONG>(std::lround((m_clientWidth / s - 90.0f) * s));
        anchor.y = static_cast<LONG>(std::lround(44.0f * s));
    }
    ClientToScreen(m_hwnd, &anchor);
    int x = anchor.x - w;
    int y = anchor.y;

    HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        x = std::clamp<int>(x, mi.rcWork.left + 8, std::max<int>(mi.rcWork.left + 8, mi.rcWork.right - w - 8));
        y = std::clamp<int>(y, mi.rcWork.top + 8, std::max<int>(mi.rcWork.top + 8, mi.rcWork.bottom - h - 8));
    }

    if (!m_downloadsHwnd) {
        m_downloadsHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            kDownloadsWindowClass,
            L"Lynxion Downloads",
            WS_POPUP | WS_CLIPCHILDREN,
            x, y, w, h,
            m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_downloadsHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

        WKPageConfigurationRef conf = m_engine->createPageConfiguration();
        m_downloadsTab = std::make_unique<WebKitTab>(
            999997, m_downloadsHwnd, m_engine.get(), conf, RECT{0, 0, w, h}, s, this);
        WKRelease(conf);
    }

    constexpr DWORD kCornerPrefAttr = 33;
    constexpr DWORD kRoundCorner = 2;
    DwmSetWindowAttribute(m_downloadsHwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
    constexpr DWORD kImmersiveDarkMode = 20;
    BOOL useDark = m_state.settings().lightUi ? FALSE : TRUE;
    DwmSetWindowAttribute(m_downloadsHwnd, kImmersiveDarkMode, &useDark, sizeof(useDark));

    SetWindowPos(m_downloadsHwnd, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);
    if (m_downloadsTab) {
        m_downloadsTab->setBounds(RECT{0, 0, w, h});
        m_downloadsTab->setScaleFactor(s);
        refreshDownloadsPopover();
        m_downloadsTab->show(RECT{0, 0, w, h});
        m_downloadsTab->applyBrowserTheme(m_state.settings().lightUi);
    }
    SetForegroundWindow(m_downloadsHwnd);
}

void BrowserWindow::hideDownloadsPopover() {
    if (m_downloadsHwnd && IsWindowVisible(m_downloadsHwnd)) {
        ShowWindow(m_downloadsHwnd, SW_HIDE);
    }
}

void BrowserWindow::refreshDownloadsPopover() {
    if (!m_downloadsTab) return;
    m_downloadsTab->applyBrowserTheme(m_state.settings().lightUi);
    m_downloadsTab->loadRawHtml(
        buildDownloadsPopupHtml(m_state),
        L"lynxion://downloads-popover", L"Downloads");
}

void BrowserWindow::reloadEngineForProfileChange() {
    std::vector<ClosedTabRecord> keepTabs;
    for (const auto& t : m_tabs) {
        std::string u = wideToUtf8(t->url());
        if (u.empty()) u = "lynxion://newtab";
        keepTabs.push_back({u, t->isPinned()});
    }
    size_t keepActive = m_activeIndex;

    m_splitTabId = 0;
    hideShieldsPopover();
    m_downloadsTab.reset();
    if (m_downloadsHwnd) { DestroyWindow(m_downloadsHwnd); m_downloadsHwnd = nullptr; }
    m_shieldsTab.reset();
    if (m_shieldsHwnd) { DestroyWindow(m_shieldsHwnd); m_shieldsHwnd = nullptr; }
    m_tabs.clear();
    m_engine.reset();

    m_favicons.setStorageDir(m_state.faviconsDir());
    discardDeviceResources();
    m_extensions.loadForProfile(m_state);
    m_adblock.rebuild(m_state.settings());
    m_engine = std::make_unique<WebKitEngine>(&m_state, &m_adblock, &m_extensions, this);

    applyUiThemeResources();
    updateLayout();

    if (keepTabs.empty()) {
        openNewTab();
    } else {
        for (const auto& rec : keepTabs) openNewTab(rec.url, rec.pinned);
        if (keepActive < m_tabs.size()) activateTab(keepActive);
    }
    layoutAllWebViews();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

LRESULT CALLBACK BrowserWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    BrowserWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<BrowserWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK BrowserWindow::editSubclassProc(
    HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<BrowserWindow*>(dwRefData);
    switch (msg) {
    case WM_KEYDOWN:
        if (self && self->m_omniPopupHwnd && IsWindowVisible(self->m_omniPopupHwnd) && !self->m_omniSuggestions.empty()) {
            if (wParam == VK_DOWN) {
                self->m_omniHoverIdx = (self->m_omniHoverIdx + 1) % static_cast<int>(self->m_omniSuggestions.size());
                InvalidateRect(self->m_omniPopupHwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_UP) {
                int n = static_cast<int>(self->m_omniSuggestions.size());
                self->m_omniHoverIdx = (self->m_omniHoverIdx - 1 + n) % n;
                InvalidateRect(self->m_omniPopupHwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (wParam == VK_RETURN) {
            if (self) {
                if (self->m_omniPopupHwnd && IsWindowVisible(self->m_omniPopupHwnd) &&
                    self->m_omniHoverIdx >= 0 && static_cast<size_t>(self->m_omniHoverIdx) < self->m_omniSuggestions.size()) {
                    self->acceptOmniboxSuggestion(self->m_omniHoverIdx);
                } else {
                    self->navigateFromOmnibox();
                }
            }
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            if (self) {
                self->hideOmniboxSuggestions();
                ShowWindow(hwnd, SW_HIDE);
                self->syncAddressBarFromActiveTab();
                if (auto* tab = self->activeTab()) tab->focusContent();
                InvalidateRect(self->m_hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            SendMessageW(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
        break;
    case WM_CHAR:
        if (wParam == '\r' || wParam == '\n' || wParam == 0x1B || wParam == 0x01) return 0;
        break;
    case WM_SETFOCUS:
        SendMessageW(hwnd, EM_SETSEL, 0, -1);
        if (self) {
            self->populateOmniboxSuggestions(L"");
            self->showOmniboxSuggestions();
            InvalidateRect(self->m_hwnd, nullptr, FALSE);
        }
        break;
    case WM_KILLFOCUS:
        if (self) {
            HWND focusNext = reinterpret_cast<HWND>(wParam);
            if (focusNext == self->m_omniPopupHwnd) break;
            self->hideOmniboxSuggestions();
            ShowWindow(hwnd, SW_HIDE);
            self->syncAddressBarFromActiveTab();
            InvalidateRect(self->m_hwnd, nullptr, FALSE);
        } else {
            ShowWindow(hwnd, SW_HIDE);
        }
        break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK BrowserWindow::findWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (self) {
            if (id == kFindEditId && code == EN_CHANGE) self->runFind(true);
            else if (id == kFindNextBtnId) self->runFind(true);
            else if (id == kFindPrevBtnId) self->runFind(false);
            else if (id == kFindCloseBtnId) self->hideFindBar();
        }
        return 0;
    }
    case WM_CLOSE:
        if (self) self->hideFindBar();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK BrowserWindow::cmdWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (self && id == kCmdEditId && code == EN_CHANGE) {
            int len = GetWindowTextLengthW(self->m_cmdEdit);
            std::wstring q(static_cast<size_t>(len) + 1, L'\0');
            GetWindowTextW(self->m_cmdEdit, q.data(), len + 1);
            q.resize(static_cast<size_t>(len));
            self->populateCommandPalette(q);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_CTLCOLOREDIT:
        if (self) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            bool light = self->m_state.settings().lightUi;
            SetTextColor(hdc, light ? RGB(24, 24, 27) : RGB(244, 244, 247));
            SetBkColor(hdc, light ? RGB(238, 240, 246) : RGB(52, 52, 58));
            return reinterpret_cast<LRESULT>(light ? self->m_editLightBrush : self->m_editDarkBrush);
        }
        break;
    case WM_TIMER:
        if (wParam == kCmdAnimTimerId && self && self->m_cmdAnimActive) {
            double t = std::clamp(static_cast<double>(GetTickCount64() - self->m_cmdAnimStartMs) / 140.0, 0.0, 1.0);
            double eased = 1.0 - std::pow(1.0 - t, 3.0);
            BYTE a = static_cast<BYTE>(std::clamp<int>(static_cast<int>(std::lround(40.0 + 215.0 * eased)), 40, 255));
            SetLayeredWindowAttributes(hwnd, 0, a, LWA_ALPHA);
            if (t >= 1.0) {
                KillTimer(hwnd, kCmdAnimTimerId);
                self->m_cmdAnimActive = false;
            }
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        if (self) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            float sc = self->dpiScale();
            float dipX = GET_X_LPARAM(lParam) / sc;
            float dipY = GET_Y_LPARAM(lParam) / sc;
            self->m_cmdMouseInside = true;
            self->m_cmdMouseDip = D2D1::Point2F(dipX, dipY);
            float listTop = 52.0f;
            float itemH = 34.0f;
            if (dipY >= listTop) {
                int idx = static_cast<int>((dipY - listTop) / itemH);
                if (idx >= 0 && static_cast<size_t>(idx) < std::min<size_t>(self->m_cmdItems.size(), 9)) {
                    self->m_cmdHoverIdx = idx;
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (self) {
            self->m_cmdMouseInside = false;
            self->m_cmdMouseDip = D2D1::Point2F(-999, -999);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (self) {
            float sc = self->dpiScale();
            float dipY = GET_Y_LPARAM(lParam) / sc;
            float listTop = 52.0f;
            if (dipY >= listTop) {
                int idx = static_cast<int>((dipY - listTop) / 34.0f);
                if (idx >= 0 && static_cast<size_t>(idx) < self->m_cmdItems.size()) {
                    self->m_cmdHoverIdx = idx;
                    self->executeSelectedCommand();
                }
            }
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (self) { self->paintCommandPalette(); return 0; }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && self) self->hideCommandPalette();
        return 0;
    case WM_CLOSE:
        if (self) self->hideCommandPalette();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK BrowserWindow::omniPopupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_MOUSEMOVE:
        if (self) {
            float sc = self->dpiScale();
            float dipY = GET_Y_LPARAM(lParam) / sc;
            self->m_omniMouseInside = true;
            self->m_omniMouseDip = D2D1::Point2F(GET_X_LPARAM(lParam) / sc, dipY);
            int idx = static_cast<int>((dipY - 6.0f) / 38.0f);
            if (idx >= 0 && static_cast<size_t>(idx) < self->m_omniSuggestions.size()) {
                self->m_omniHoverIdx = idx;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONUP:
        if (self) {
            float sc = self->dpiScale();
            int idx = static_cast<int>((GET_Y_LPARAM(lParam) / sc - 6.0f) / 38.0f);
            if (idx >= 0 && static_cast<size_t>(idx) < self->m_omniSuggestions.size()) {
                self->acceptOmniboxSuggestion(idx);
            }
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (self) { self->paintOmniboxSuggestions(); return 0; }
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK BrowserWindow::hangWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_LBUTTONUP:
        if (self) {
            float sc = self->dpiScale();
            float dipX = GET_X_LPARAM(lParam) / sc;
            float dipY = GET_Y_LPARAM(lParam) / sc;
            if (rectContains(self->m_hangReloadBtn, dipX, dipY)) {
                auto ids = self->m_hangingTabIds;
                self->hideHangingSitePopup();
                for (uint64_t tid : ids) {
                    if (auto* t = self->findTabById(tid)) t->reload();
                }
            } else if (rectContains(self->m_hangWaitBtn, dipX, dipY)) {
                self->hideHangingSitePopup();
            }
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (self) { self->paintHangingSitePopup(); return 0; }
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK BrowserWindow::shieldsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && self && !(self->m_popupMenu && self->m_popupMenu->isVisible())) {
            if (hwnd == self->m_downloadsHwnd) self->hideDownloadsPopover();
            else if (hwnd == self->m_mediaHwnd) self->hideMediaPlayerPopover();
            else self->hideShieldsPopover();
        }
        return 0;
    case WM_CLOSE:
        if (self) {
            if (hwnd == self->m_downloadsHwnd) self->hideDownloadsPopover();
            else if (hwnd == self->m_mediaHwnd) self->hideMediaPlayerPopover();
            else self->hideShieldsPopover();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT BrowserWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        onCreate();
        return 0;

    case WM_APP_FAVICON_READY:
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return 0;

    case WM_APP_DOWNLOAD_PING:
        onDownloadUpdated();
        return 0;

    case WM_APP_CWS_INSTALL_DONE: {
        std::unique_ptr<CwsInstallResult> res(reinterpret_cast<CwsInstallResult*>(lParam));
        if (res) {
            std::string name, err = res->error;
            bool ok = res->ok && m_extensions.registerWebStoreFolder(m_state, res->storeId, res->extractDir, err, name, res->sourceType);
            if (ok) {
                m_state.settings().extensionsEnabled = true;
                m_state.saveSettings();
                if (m_engine) m_engine->applySettingsAndRebuildScripts();
                updateLayout();
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            if (auto* t = activeTab()) {
                std::string msg = ok ? ("Added " + name + " to Lynxion") : err;
                t->evalJs("if(window.__lynxionCwsFinished) window.__lynxionCwsFinished(" +
                    json::dump(json::Value(res->storeId), 0) + "," + (ok ? "true" : "false") + "," +
                    json::dump(json::Value(msg), 0) + ");");
            }
        }
        return 0;
    }

    case WM_APP_SEARCH_SUGGEST: {
        std::unique_ptr<SearchSuggestResult> sr(reinterpret_cast<SearchSuggestResult*>(lParam));
        if (sr && sr->seq == m_omniQuerySeq && !sr->terms.empty() &&
            m_searchEdit && GetFocus() == m_searchEdit) {
            for (const auto& term : sr->terms) {
                std::string u = searchEngineUrlForQuery(m_state.settings().searchEngine, wideToUtf8(term));
                std::wstring wu = utf8ToWide(u);
                bool dup = false;
                for (const auto& ex : m_omniSuggestions) {
                    if (ex.title == term || ex.url == wu) { dup = true; break; }
                }
                if (!dup && m_omniSuggestions.size() < 7) {
                    m_omniSuggestions.push_back({term, wu, L"Suggest"});
                }
            }
            showOmniboxSuggestions();
        }
        return 0;
    }

    case WM_APP_UPDATE_RESULT: {
        std::unique_ptr<UpdateCheckResult> res(reinterpret_cast<UpdateCheckResult*>(lParam));
        if (res) {
            if (res->updateAvailable && res->autoLaunch) {
                launchUpdaterExe(true);
            }
            for (const auto& t : m_tabs) {
                std::string u = wideToUtf8(t->url());
                if (u.rfind("lynxion://about", 0) == 0 || u.rfind("lynxion://settings", 0) == 0) {
                    json::Value o(json::Object{});
                    o["checkedOk"] = res->checkedOk;
                    o["updateAvailable"] = res->updateAvailable;
                    o["latestVersion"] = res->latestVersion;
                    o["msg"] = res->msg;
                    t->evalJs("if(window.__lynxionUpdateStatus) window.__lynxionUpdateStatus(" + json::dump(o, 0) + ");");
                }
            }
        }
        return 0;
    }

    case WM_COMMAND:
        if (HIWORD(wParam) == EN_CHANGE && reinterpret_cast<HWND>(lParam) == m_searchEdit && !m_suppressEditChange) {
            int len = GetWindowTextLengthW(m_searchEdit);
            std::wstring q(static_cast<size_t>(len) + 1, L'\0');
            GetWindowTextW(m_searchEdit, q.data(), len + 1);
            q.resize(static_cast<size_t>(len));
            populateOmniboxSuggestions(q);
            showOmniboxSuggestions();
        }
        break;

    case WM_NCCALCSIZE:
        if (wParam == TRUE) {
            if (IsZoomed(m_hwnd)) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                HMONITOR mon = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{sizeof(mi)};
                if (GetMonitorInfoW(mon, &mi)) params->rgrc[0] = mi.rcWork;
            }
            return 0;
        }
        break;

    case WM_NCHITTEST: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        RECT wr{};
        GetWindowRect(m_hwnd, &wr);
        if (!IsZoomed(m_hwnd)) {
            int b = static_cast<int>(std::lround(kResizeBorderDip * dpiScale()));
            bool left = pt.x >= wr.left && pt.x < wr.left + b;
            bool right = pt.x <= wr.right && pt.x > wr.right - b;
            bool top = pt.y >= wr.top && pt.y < wr.top + b;
            bool bottom = pt.y <= wr.bottom && pt.y > wr.bottom - b;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
        }
        POINT clientPt = pt;
        ScreenToClient(m_hwnd, &clientPt);
        float dipX = clientPt.x / dpiScale();
        float dipY = clientPt.y / dpiScale();
        if (dipY < headerHeightDip()) {
            if (rectContains(m_searchPillRect, dipX, dipY)) return HTCLIENT;
            if (hitTestClientDip(dipX, dipY).zone != HitZone::None) return HTCLIENT;
            return HTCAPTION;
        }
        return HTCLIENT;
    }

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        float s = dpiScale();
        mmi->ptMinTrackSize.x = static_cast<LONG>(780 * s);
        mmi->ptMinTrackSize.y = static_cast<LONG>(460 * s);
        return 0;
    }

    case WM_SIZE:
        onSize(LOWORD(lParam), HIWORD(lParam));
        return 0;

    case WM_MOVE:
        positionFindBar();
        return 0;

    case WM_DPICHANGED:
        onDpiChanged(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
        return 0;

    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        bool lightUi = m_state.settings().lightUi;
        UiPalette pal = getPalette(lightUi, m_state.settings().accentColor, m_state.settings().accentTint, m_incognito);
        SetTextColor(hdc, pal.editTextRef);
        SetBkColor(hdc, pal.editBgRef);
        return reinterpret_cast<LRESULT>(lightUi ? m_editLightBrush : m_editDarkBrush);
    }

    case WM_SETTINGCHANGE: {
        if (m_state.settings().themeMode == "system") {
            if (m_state.refreshEffectiveTheme()) {
                applyUiThemeResources();
                refreshLynxionTabs();
                refreshShieldsPopover();
            }
        }
        return 0;
    }

    case WM_TIMER:
        if (wParam == kTabAnimTimerId) {
            ULONGLONG now = GetTickCount64();
            if (m_tabAnimActive && static_cast<double>(now - m_tabAnimStartMs) >= kTabAnimDurationMs) {
                m_tabAnimActive = false;
            }
            if (m_animOpenTabId != 0 && static_cast<double>(now - m_animOpenStartMs) >= kTabOpenCloseAnimMs) {
                m_animOpenTabId = 0;
            }
            m_closingTabs.erase(
                std::remove_if(m_closingTabs.begin(), m_closingTabs.end(), [&](const ClosingTabAnim& c) {
                    return static_cast<double>(now - c.startMs) >= kTabOpenCloseAnimMs;
                }),
                m_closingTabs.end());
            if (!m_tabAnimActive && m_animOpenTabId == 0 && m_closingTabs.empty()) {
                KillTimer(m_hwnd, kTabAnimTimerId);
            }
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return 0;
        }
        break;

    case WM_MOUSEMOVE: {
        if (!m_trackingMouseLeave) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, m_hwnd, 0};
            TrackMouseEvent(&tme);
            m_trackingMouseLeave = true;
        }
        float dipX = GET_X_LPARAM(lParam) / dpiScale();
        float dipY = GET_Y_LPARAM(lParam) / dpiScale();
        m_mousePosDip = D2D1::Point2F(dipX, dipY);
        HitTarget next = hitTestClientDip(dipX, dipY);
        bool trackingReveal = (next.zone == HitZone::TabSelect || next.zone == HitZone::TabClose || next.zone == HitZone::BookmarkChip);
        if (next.zone != m_hoveredTarget.zone || next.tabId != m_hoveredTarget.tabId ||
            next.extraIndex != m_hoveredTarget.extraIndex || trackingReveal) {
            m_hoveredTarget = next;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        m_trackingMouseLeave = false;
        m_mousePosDip = D2D1::Point2F(-999.0f, -999.0f);
        if (m_hoveredTarget.zone != HitZone::None) {
            m_hoveredTarget = {};
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_LBUTTONDOWN: {
        float dipX = GET_X_LPARAM(lParam) / dpiScale();
        float dipY = GET_Y_LPARAM(lParam) / dpiScale();
        HitTarget hit = hitTestClientDip(dipX, dipY);
        if (hit.zone == HitZone::None && rectContains(m_searchPillRect, dipX, dipY)) {
            focusOmnibox();
            return 0;
        }
        m_pressedTarget = hit;
        if (m_pressedTarget.zone != HitZone::None) SetCapture(m_hwnd);
        return 0;
    }

    case WM_LBUTTONUP: {
        if (GetCapture() == m_hwnd) ReleaseCapture();
        float dipX = GET_X_LPARAM(lParam) / dpiScale();
        float dipY = GET_Y_LPARAM(lParam) / dpiScale();
        HitTarget released = hitTestClientDip(dipX, dipY);
        HitTarget pressed = m_pressedTarget;
        m_pressedTarget = {};

        if (pressed.zone != HitZone::None &&
            pressed.zone == released.zone &&
            pressed.tabId == released.tabId &&
            pressed.extraIndex == released.extraIndex) {
            switch (released.zone) {
            case HitZone::Back: if (auto* t = activeTab()) t->goBack(); break;
            case HitZone::Forward: if (auto* t = activeTab()) t->goForward(); break;
            case HitZone::VerticalTabsToggle: toggleVerticalTabs(); break;
            case HitZone::SplitView:
                if (m_state.settings().extraSplitView) toggleSplitView();
                break;
            case HitZone::SecurityBadge: showSecurityPopupMenu(); break;
            case HitZone::ReaderView:
                if (m_state.settings().extraReaderView) {
                    if (auto* t = activeTab()) t->toggleReaderView();
                }
                break;
            case HitZone::BookmarkStar: toggleBookmarkForActiveTab(); break;
            case HitZone::Reload:
                if (auto* t = activeTab()) {
                    if (t->isLoading()) t->stopLoading();
                    else t->reload();
                }
                break;
            case HitZone::Home:
                if (m_state.settings().showHomeButton) {
                    if (auto* t = activeTab()) t->loadNewTabPage();
                }
                break;
            case HitZone::MediaDownloadBtn: triggerMediaDownloader(); break;
            case HitZone::MediaPlayerBtn: showMediaPlayerPopover(); break;
            case HitZone::Adblock: showShieldsPopover(); break;
            case HitZone::ExtensionsBtn: showExtensionsPopupMenu(); break;
            case HitZone::DownloadsBtn: showDownloadsPopover(); break;
            case HitZone::ProfileChip: showProfilePopupMenu(); break;
            case HitZone::Menu: showOverflowMenu(); break;
            case HitZone::Minimize: ShowWindow(m_hwnd, SW_MINIMIZE); break;
            case HitZone::Maximize: ShowWindow(m_hwnd, IsZoomed(m_hwnd) ? SW_RESTORE : SW_MAXIMIZE); break;
            case HitZone::Close: PostMessageW(m_hwnd, WM_CLOSE, 0, 0); break;
            case HitZone::NewTab: openNewTab(); break;
            case HitZone::CmdPaletteBtn:
                if (m_state.settings().extraCommandPalette) toggleCommandPalette();
                break;
            case HitZone::TabSelect: activateTabById(released.tabId); break;
            case HitZone::TabClose: closeTabById(released.tabId); break;
            case HitZone::TabGroupPill:
                if (released.extraIndex < m_tabGroups.size()) {
                    m_tabGroups[released.extraIndex].collapsed = !m_tabGroups[released.extraIndex].collapsed;
                    updateLayout();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                }
                break;
            case HitZone::BookmarkChip:
                if (released.extraIndex < m_state.bookmarks().size()) {
                    if (auto* t = activeTab()) t->loadUrl(m_state.bookmarks()[released.extraIndex].url);
                }
                break;
            case HitZone::None: break;
            }
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        float dipX = GET_X_LPARAM(lParam) / dpiScale();
        float dipY = GET_Y_LPARAM(lParam) / dpiScale();
        HitTarget hit = hitTestClientDip(dipX, dipY);
        if (hit.zone == HitZone::TabSelect || hit.zone == HitZone::TabClose) {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClientToScreen(m_hwnd, &pt);
            showTabContextMenu(hit.tabId, pt);
            return 0;
        }
        if (hit.zone == HitZone::Adblock) {
            if (auto* t = activeTab()) t->loadUrl("lynxion://shields");
            return 0;
        }
        break;
    }

    case WM_MBUTTONUP: {
        float dipX = GET_X_LPARAM(lParam) / dpiScale();
        float dipY = GET_Y_LPARAM(lParam) / dpiScale();
        HitTarget hit = hitTestClientDip(dipX, dipY);
        if (hit.zone == HitZone::TabSelect || hit.zone == HitZone::TabClose) {
            closeTabById(hit.tabId);
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        onPaint();
        return 0;

    case WM_DESTROY: {
        KillTimer(m_hwnd, kTabAnimTimerId);
        hideFindBar();
        hideCommandPalette();
        hideShieldsPopover();
        if (m_popupMenu) m_popupMenu->hide();

        if (m_state.settings().restoreSessionOnStartup) {
            std::vector<std::string> urls;
            for (const auto& t : m_tabs) {
                std::string u = wideToUtf8(t->url());
                if (!u.empty()) urls.push_back(std::move(u));
            }
            m_state.saveSessionUrls(urls);
        }
        if (m_state.settings().clearOnExit && m_engine) {
            m_engine->clearCookiesAndSiteData(true);
        }
        m_downloadsTab.reset();
        if (m_downloadsHwnd) { DestroyWindow(m_downloadsHwnd); m_downloadsHwnd = nullptr; }
        m_mediaTab.reset();
        if (m_mediaHwnd) { DestroyWindow(m_mediaHwnd); m_mediaHwnd = nullptr; }
        if (m_omniPopupHwnd) { DestroyWindow(m_omniPopupHwnd); m_omniPopupHwnd = nullptr; }
        if (m_hangHwnd) { DestroyWindow(m_hangHwnd); m_hangHwnd = nullptr; }
        m_shieldsTab.reset();
        if (m_shieldsHwnd) { DestroyWindow(m_shieldsHwnd); m_shieldsHwnd = nullptr; }
        m_tabs.clear();
        m_engine.reset();
        PostQuitMessage(0);
        return 0;
    }
    }

    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

void BrowserWindow::onCreate() {
    m_dpi = GetDpiForWindow(m_hwnd);
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    m_clientWidth = std::max<int>(1, rc.right - rc.left);
    m_clientHeight = std::max<int>(1, rc.bottom - rc.top);

    m_state.setIncognito(m_incognito);
    m_state.initialize(m_customDataDir);
    m_lastDownloadCount = m_state.downloads().size();
    if (m_uiThemeOverride == 0) m_state.settings().themeMode = "dark";
    else if (m_uiThemeOverride == 1) m_state.settings().themeMode = "light";
    m_state.refreshEffectiveTheme();

    m_favicons.setNotifyHwnd(m_hwnd);
    m_favicons.setStorageDir(m_state.faviconsDir());
    m_extensions.loadForProfile(m_state);
    m_adblock.rebuild(m_state.settings());

    m_searchEdit = CreateWindowExW(
        0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | ES_LEFT,
        0, 0, 100, 20, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditControlId)),
        m_hInstance, nullptr);
    if (m_searchEdit) {
        std::wstring cue = omniboxPlaceholderW(m_state.settings());
        SendMessageW(m_searchEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
        SetWindowSubclass(m_searchEdit, editSubclassProc, kEditSubclassId, reinterpret_cast<DWORD_PTR>(this));
        updateSearchEditFont();
    }

    m_engine = std::make_unique<WebKitEngine>(&m_state, &m_adblock, &m_extensions, this);
    applyUiThemeResources();
    updateLayout();

    if (m_initialUrl.empty() && m_state.settings().restoreSessionOnStartup) {
        auto prev = m_state.loadSavedSessionUrls();
        if (!prev.empty()) {
            for (const auto& u : prev) openNewTab(u);
        } else {
            openNewTab();
        }
    } else {
        openNewTab(m_initialUrl);
    }

    if (!m_incognito && m_state.settings().autoUpdateEnabled) {
        checkForUpdatesAsync(true);
    }
}

void BrowserWindow::updateSearchEditFont() {
    if (!m_searchEdit) return;
    if (m_editFont) { DeleteObject(m_editFont); m_editFont = nullptr; }
    int pxHeight = -static_cast<int>(std::lround(13.0f * dpiScale()));
    m_editFont = CreateFontW(
        pxHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, assets().uiFontFamilyName());
    SendMessageW(m_searchEdit, WM_SETFONT, reinterpret_cast<WPARAM>(m_editFont), TRUE);
}

void BrowserWindow::onSize(int width, int height) {
    if (width <= 0 || height <= 0) return;
    m_clientWidth = width;
    m_clientHeight = height;
    updateLayout();
    layoutAllWebViews();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::onDpiChanged(UINT newDpi, const RECT* suggested) {
    m_dpi = newDpi;
    if (m_renderTarget) m_renderTarget->SetDpi(static_cast<float>(m_dpi), static_cast<float>(m_dpi));
    updateSearchEditFont();
    if (suggested) {
        SetWindowPos(
            m_hwnd, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }
    for (auto& tab : m_tabs) tab->setScaleFactor(dpiScale());
    updateLayout();
    layoutAllWebViews();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::updateLayout() {
    m_hitTargets.clear();
    float wDip = m_clientWidth / dpiScale();
    float hDip = m_clientHeight / dpiScale();
    bool compact = m_state.settings().compactBar;
    bool vert = m_state.settings().verticalTabs;
    bool oneLine = !vert && m_state.settings().oneLineUi;
    float row1H = oneLine ? (compact ? 38.0f : 44.0f) : (compact ? 36.0f : 42.0f);
    float row2H = oneLine ? 0.0f : (compact ? 28.0f : 34.0f);
    float row1CenterY = row1H * 0.5f;

    // Left: Back, Forward, Reload, optional Home, optional Split View
    float arrowW = 26.0f;
    float arrowH = 24.0f;
    D2D1_RECT_F backRect = D2D1::RectF(10.0f, row1CenterY - arrowH * 0.5f, 10.0f + arrowW, row1CenterY + arrowH * 0.5f);
    D2D1_RECT_F forwardRect = D2D1::RectF(backRect.right + 3.0f, backRect.top, backRect.right + 3.0f + arrowW, backRect.bottom);
    D2D1_RECT_F reloadRect = D2D1::RectF(forwardRect.right + 3.0f, backRect.top, forwardRect.right + 3.0f + arrowW, backRect.bottom);
    m_hitTargets.push_back({HitZone::Back, backRect, 0, 0});
    m_hitTargets.push_back({HitZone::Forward, forwardRect, 0, 0});
    m_hitTargets.push_back({HitZone::Reload, reloadRect, 0, 0});

    float lastLeftEdge = reloadRect.right;
    if (m_state.settings().showHomeButton) {
        float hx = lastLeftEdge + 3.0f;
        D2D1_RECT_F homeRect = D2D1::RectF(hx, backRect.top, hx + arrowW, backRect.bottom);
        m_hitTargets.push_back({HitZone::Home, homeRect, 0, 0});
        lastLeftEdge = homeRect.right;
    }
    if (m_state.settings().extraSplitView) {
        float sx = lastLeftEdge + 4.0f;
        D2D1_RECT_F splitRect = D2D1::RectF(sx, backRect.top, sx + arrowW, backRect.bottom);
        m_hitTargets.push_back({HitZone::SplitView, splitRect, 0, 0});
        lastLeftEdge = splitRect.right;
    }

    // Right: Window buttons | Menu, Profile, Downloads, Extensions, Media Player, Media Downloader, Adblock
    float winW = 30.0f;
    float winH = 24.0f;
    float toolW = 25.0f;
    float toolH = 24.0f;
    float cursorX = wDip - 8.0f;

    D2D1_RECT_F closeRect = D2D1::RectF(cursorX - winW, row1CenterY - winH * 0.5f, cursorX, row1CenterY + winH * 0.5f);
    cursorX = closeRect.left - 2.0f;
    D2D1_RECT_F maxRect = D2D1::RectF(cursorX - winW, closeRect.top, cursorX, closeRect.bottom);
    cursorX = maxRect.left - 2.0f;
    D2D1_RECT_F minRect = D2D1::RectF(cursorX - winW, closeRect.top, cursorX, closeRect.bottom);
    cursorX = minRect.left - 14.0f;

    D2D1_RECT_F menuRect = D2D1::RectF(cursorX - toolW, row1CenterY - toolH * 0.5f, cursorX, row1CenterY + toolH * 0.5f);
    cursorX = menuRect.left - 4.0f;
    D2D1_RECT_F profRect = D2D1::RectF(cursorX - 24.0f, menuRect.top, cursorX, menuRect.bottom);
    cursorX = profRect.left - 4.0f;
    D2D1_RECT_F dlRect{};
    bool showDlBtn = m_state.settings().pinDownloadsButton || m_hasSessionDownload;
    if (showDlBtn) {
        dlRect = D2D1::RectF(cursorX - toolW, menuRect.top, cursorX, menuRect.bottom);
        cursorX = dlRect.left - 3.0f;
    }
    D2D1_RECT_F extRect{};
    bool showExtBtn = m_state.settings().extensionsEnabled;
    if (showExtBtn) {
        extRect = D2D1::RectF(cursorX - toolW, menuRect.top, cursorX, menuRect.bottom);
        cursorX = extRect.left - 3.0f;
    }
    D2D1_RECT_F mpRect{};
    bool showMpBtn = m_state.settings().mediaPlayerEnabled;
    if (showMpBtn) {
        mpRect = D2D1::RectF(cursorX - toolW, menuRect.top, cursorX, menuRect.bottom);
        cursorX = mpRect.left - 3.0f;
    }
    D2D1_RECT_F mdRect{};
    bool showMdBtn = m_state.settings().mediaDownloader;
    if (showMdBtn) {
        mdRect = D2D1::RectF(cursorX - toolW, menuRect.top, cursorX, menuRect.bottom);
        cursorX = mdRect.left - 3.0f;
    }
    D2D1_RECT_F adblockRect = D2D1::RectF(cursorX - toolW, menuRect.top, cursorX, menuRect.bottom);
    cursorX = adblockRect.left - 10.0f;

    m_hitTargets.push_back({HitZone::Close, closeRect, 0, 0});
    m_hitTargets.push_back({HitZone::Maximize, maxRect, 0, 0});
    m_hitTargets.push_back({HitZone::Minimize, minRect, 0, 0});
    m_hitTargets.push_back({HitZone::Menu, menuRect, 0, 0});
    m_hitTargets.push_back({HitZone::ProfileChip, profRect, 0, 0});
    if (showDlBtn) m_hitTargets.push_back({HitZone::DownloadsBtn, dlRect, 0, 0});
    if (showExtBtn) m_hitTargets.push_back({HitZone::ExtensionsBtn, extRect, 0, 0});
    if (showMpBtn) m_hitTargets.push_back({HitZone::MediaPlayerBtn, mpRect, 0, 0});
    if (showMdBtn) m_hitTargets.push_back({HitZone::MediaDownloadBtn, mdRect, 0, 0});
    m_hitTargets.push_back({HitZone::Adblock, adblockRect, 0, 0});

    // Centered Search Pill (or right-middle in One-line UI after tab strip)
    float barLeft = 0.0f;
    float barW = 240.0f;
    float barH = compact ? 24.0f : 26.0f;
    if (oneLine) {
        float pillDesired = std::clamp(wDip * 0.25f, 190.0f, 340.0f);
        float tabsZoneRight = std::max(lastLeftEdge + 120.0f, cursorX - pillDesired - 10.0f);
        barW = std::min(pillDesired, std::max(140.0f, cursorX - tabsZoneRight - 8.0f));
        barLeft = cursorX - barW;
    } else {
        float leftLimit = lastLeftEdge + 12.0f;
        float rightLimit = std::max(leftLimit + 160.0f, cursorX);
        float available = rightLimit - leftLimit;
        float desired = std::clamp(wDip * 0.42f, 240.0f, 560.0f);
        barW = std::min(desired, available);
        barLeft = std::clamp(wDip * 0.5f - barW * 0.5f, leftLimit, std::max(leftLimit, rightLimit - barW));
    }
    m_searchPillRect = D2D1::RectF(barLeft, row1CenterY - barH * 0.5f, barLeft + barW, row1CenterY + barH * 0.5f);

    D2D1_RECT_F secRect = D2D1::RectF(m_searchPillRect.left + 4.0f, m_searchPillRect.top + 2.0f,
        m_searchPillRect.left + 26.0f, m_searchPillRect.bottom - 2.0f);
    D2D1_RECT_F starRect = D2D1::RectF(m_searchPillRect.right - 26.0f, m_searchPillRect.top + 2.0f,
        m_searchPillRect.right - 4.0f, m_searchPillRect.bottom - 2.0f);
    m_hitTargets.push_back({HitZone::SecurityBadge, secRect, 0, 0});
    float textRightEdge = starRect.left;
    if (m_state.settings().extraReaderView) {
        D2D1_RECT_F readerRect = D2D1::RectF(starRect.left - 22.0f, m_searchPillRect.top + 2.0f,
            starRect.left - 1.0f, m_searchPillRect.bottom - 2.0f);
        m_hitTargets.push_back({HitZone::ReaderView, readerRect, 0, 0});
        textRightEdge = readerRect.left;
    }
    m_hitTargets.push_back({HitZone::BookmarkStar, starRect, 0, 0});

    m_searchTextRect = D2D1::RectF(
        secRect.right + 4.0f, m_searchPillRect.top + 1.0f,
        textRightEdge - 4.0f, m_searchPillRect.bottom - 1.0f);

    if (m_searchEdit) {
        float s = dpiScale();
        int editX = static_cast<int>(std::lround((secRect.right + 4.0f) * s));
        int editW = std::max(20, static_cast<int>(std::lround((textRightEdge - secRect.right - 8.0f) * s)));
        int editH = static_cast<int>(std::lround(18.0f * s));
        int editY = static_cast<int>(std::lround(row1CenterY * s)) - editH / 2;
        SetWindowPos(m_searchEdit, nullptr, editX, editY, editW, editH, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    bool showCmdBtn = m_state.settings().extraCommandPalette;
    if (!vert) {
        // Horizontal Tab Strip (Row 2, or inline inside Row 1 when One-line UI is enabled)
        float tabRowCenterY = oneLine ? row1CenterY : (row1H + (row2H - 3.0f) * 0.5f);
        float tabH = compact ? 22.0f : 24.0f;
        float tabX = oneLine ? (lastLeftEdge + 10.0f) : 10.0f;
        float stripMaxX = oneLine ? (m_searchPillRect.left - 34.0f) : (wDip - (showCmdBtn ? 86.0f : 42.0f));

        // Combined Split-Tabs ordering & slot sizing
        auto* act = activeTab();
        auto* spl = (m_splitTabId != 0 && act && m_splitTabId != act->id()) ? findTabById(m_splitTabId) : nullptr;

        size_t pinnedCount = 0;
        for (const auto& t : m_tabs) if (t->isPinned()) ++pinnedCount;
        size_t normalCount = m_tabs.size() - pinnedCount;

        float pinnedW = oneLine ? 34.0f : 46.0f;
        float usedPinned = static_cast<float>(pinnedCount) * (pinnedW + 4.0f);
        float availNormal = std::max(40.0f, stripMaxX - tabX - usedPinned);
        float normalW = normalCount > 0
            ? std::clamp((availNormal - (static_cast<float>(normalCount) - 1.0f) * 5.0f) / static_cast<float>(normalCount), 56.0f, oneLine ? 132.0f : 174.0f)
            : 120.0f;

        ULONGLONG nowMs = GetTickCount64();
        auto buildTabSlot = [&](const WebKitTab* tab, bool wantPinned, bool noRightGap = false) {
            if (!tab || tab->isPinned() != wantPinned) return;
            float w = wantPinned ? pinnedW : normalW;
            if (tab->id() == m_animOpenTabId) {
                double p = std::clamp(static_cast<double>(nowMs - m_animOpenStartMs) / kTabOpenCloseAnimMs, 0.0, 1.0);
                double eased = 1.0 - std::pow(1.0 - p, 3.0);
                w *= static_cast<float>(0.32 + 0.68 * eased);
            }
            D2D1_RECT_F tr = D2D1::RectF(tabX, tabRowCenterY - tabH * 0.5f, tabX + w, tabRowCenterY + tabH * 0.5f);
            if (!wantPinned) {
                D2D1_RECT_F cr = D2D1::RectF(tr.right - 19.0f, tabRowCenterY - 8.0f, tr.right - 3.0f, tabRowCenterY + 8.0f);
                m_hitTargets.push_back({HitZone::TabClose, cr, tab->id(), 0});
            }
            m_hitTargets.push_back({HitZone::TabSelect, tr, tab->id(), 0});
            tabX += w + (noRightGap ? 0.0f : 5.0f);
        };

        for (const auto& t : m_tabs) buildTabSlot(t.get(), true);
        std::string lastRenderedGroup;
        for (const auto& t : m_tabs) {
            if (t->isPinned()) continue;
            if (spl && t.get() == spl) continue; // placed right beside active tab in combined split capsule!
            const std::string& gid = t->groupId();
            TabGroupInfo* grp = (!gid.empty() && m_state.settings().tabGroupsEnabled) ? findGroupById(gid) : nullptr;
            if (grp && gid != lastRenderedGroup) {
                lastRenderedGroup = gid;
                size_t gIdx = static_cast<size_t>(grp - m_tabGroups.data());
                float gw = std::clamp(static_cast<float>(grp->title.size()) * 6.8f + 16.0f, 36.0f, 76.0f);
                D2D1_RECT_F gr = D2D1::RectF(tabX, tabRowCenterY - tabH * 0.44f, tabX + gw, tabRowCenterY + tabH * 0.44f);
                m_hitTargets.push_back({HitZone::TabGroupPill, gr, 0, gIdx});
                tabX += gw + 4.0f;
            }
            if (!grp) lastRenderedGroup.clear();
            if (grp && grp->collapsed && !(act && act->id() == t->id())) {
                continue;
            }
            bool attachedSplit = (spl && act && t.get() == act);
            buildTabSlot(t.get(), false, attachedSplit);
            if (attachedSplit) buildTabSlot(spl, false, false);
        }

        m_hitTargets.push_back({HitZone::NewTab, D2D1::RectF(tabX, tabRowCenterY - 11.0f, tabX + 24.0f, tabRowCenterY + 11.0f), 0, 0});
        if (!oneLine && showCmdBtn) {
            m_hitTargets.push_back({HitZone::CmdPaletteBtn, D2D1::RectF(wDip - 56.0f, tabRowCenterY - 10.5f, wDip - 10.0f, tabRowCenterY + 10.5f), 0, 0});
        }
    } else {
        // Vertical Tabs Left Sidebar Rail
        float railW = static_cast<float>(m_state.settings().verticalTabsWidth);
        float railTop = headerHeightDip();
        float curY = railTop + 10.0f;

        if (showCmdBtn) {
            D2D1_RECT_F cmdBtn = D2D1::RectF(railW - 56.0f, curY, railW - 10.0f, curY + 24.0f);
            D2D1_RECT_F newBtn = D2D1::RectF(10.0f, curY, cmdBtn.left - 6.0f, curY + 24.0f);
            m_hitTargets.push_back({HitZone::NewTab, newBtn, 0, 0});
            m_hitTargets.push_back({HitZone::CmdPaletteBtn, cmdBtn, 0, 0});
        } else {
            D2D1_RECT_F newBtn = D2D1::RectF(10.0f, curY, railW - 10.0f, curY + 24.0f);
            m_hitTargets.push_back({HitZone::NewTab, newBtn, 0, 0});
        }
        curY += 34.0f;

        // Pinned row inside vertical rail
        float px = 10.0f;
        bool hadPinned = false;
        for (const auto& tab : m_tabs) {
            if (!tab->isPinned()) continue;
            hadPinned = true;
            if (px + 38.0f > railW - 8.0f) {
                px = 10.0f;
                curY += 36.0f;
            }
            m_hitTargets.push_back({HitZone::TabSelect, D2D1::RectF(px, curY, px + 36.0f, curY + 32.0f), tab->id(), 0});
            px += 42.0f;
        }
        if (hadPinned) curY += 40.0f;

        // Normal vertical tabs
        for (const auto& tab : m_tabs) {
            if (tab->isPinned()) continue;
            if (curY + 34.0f > hDip - 8.0f) break;
            D2D1_RECT_F tr = D2D1::RectF(10.0f, curY, railW - 10.0f, curY + 31.0f);
            D2D1_RECT_F cr = D2D1::RectF(tr.right - 22.0f, curY + 6.5f, tr.right - 4.0f, curY + 24.5f);
            m_hitTargets.push_back({HitZone::TabClose, cr, tab->id(), 0});
            m_hitTargets.push_back({HitZone::TabSelect, tr, tab->id(), 0});
            curY += 35.0f;
        }
    }

    // Optional Chrome Bookmarks Bar
    if (m_state.settings().showBookmarksBar) {
        float bmTop = (vert || oneLine) ? row1H : (row1H + row2H);
        float bmCenterY = bmTop + 13.0f;
        float bmX = 12.0f;
        const auto& bms = m_state.bookmarks();
        for (size_t i = 0; i < bms.size() && bmX + 90.0f < wDip - 12.0f; ++i) {
            float chipW = std::clamp(static_cast<float>(bms[i].title.size()) * 6.8f + 20.0f, 56.0f, 142.0f);
            D2D1_RECT_F br = D2D1::RectF(bmX, bmCenterY - 10.0f, bmX + chipW, bmCenterY + 10.0f);
            m_hitTargets.push_back({HitZone::BookmarkChip, br, 0, i});
            bmX += chipW + 6.0f;
        }
    }
}

BrowserWindow::HitTarget BrowserWindow::hitTestClientDip(float dipX, float dipY) const {
    for (const auto& t : m_hitTargets) {
        if (rectContains(t.rect, dipX, dipY)) return t;
    }
    return {};
}

void BrowserWindow::ensureDeviceResources() {
    if (!m_renderTarget && m_d2dFactory && m_hwnd) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        props.dpiX = static_cast<float>(m_dpi);
        props.dpiY = static_cast<float>(m_dpi);
        m_d2dFactory->CreateDCRenderTarget(&props, &m_renderTarget);
        if (m_renderTarget) {
            if (!m_iconDarkBmp) m_iconDarkBmp = assets().decodeBitmapFromFile(m_renderTarget, assets().symbolicDarkPath());
            if (!m_iconLightBmp) m_iconLightBmp = assets().decodeBitmapFromFile(m_renderTarget, assets().symbolicLightPath());
        }
    }
    int w = std::max(1, m_clientWidth);
    int h = std::max(1, m_clientHeight);
    if (!m_backDib || m_backWidth != w || m_backHeight != h) {
        if (m_backDc && m_backOldBmp) { SelectObject(m_backDc, m_backOldBmp); m_backOldBmp = nullptr; }
        if (m_backDib) { DeleteObject(m_backDib); m_backDib = nullptr; }
        if (!m_backDc) m_backDc = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        m_backDib = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (m_backDc && m_backDib) {
            m_backOldBmp = static_cast<HBITMAP>(SelectObject(m_backDc, m_backDib));
            m_backWidth = w;
            m_backHeight = h;
        }
    }
}

void BrowserWindow::discardDeviceResources() {
    for (auto& [k, bmp] : m_faviconBitmaps) {
        if (bmp) bmp->Release();
    }
    m_faviconBitmaps.clear();
    safeRelease(m_iconDarkBmp);
    safeRelease(m_iconLightBmp);
    safeRelease(m_renderTarget);
    if (m_backDc && m_backOldBmp) { SelectObject(m_backDc, m_backOldBmp); m_backOldBmp = nullptr; }
    if (m_backDib) { DeleteObject(m_backDib); m_backDib = nullptr; }
    if (m_backDc) { DeleteDC(m_backDc); m_backDc = nullptr; }
    m_backWidth = 0;
    m_backHeight = 0;
}

ID2D1Bitmap* BrowserWindow::faviconBitmapForTab(const WebKitTab* tab) {
    if (!tab || !m_renderTarget || !m_state.settings().showTabFavicons) return nullptr;
    if (tab->isInternalPage()) {
        return m_state.settings().lightUi ? m_iconLightBmp : m_iconDarkBmp;
    }
    std::string host = FaviconCache::hostFromUrl(wideToUtf8(tab->url()));
    if (host.empty()) return nullptr;
    if (auto it = m_faviconBitmaps.find(host); it != m_faviconBitmaps.end()) {
        return it->second;
    }
    std::vector<uint8_t> bytes;
    if (m_favicons.getOrFetch(host, "", bytes) && !bytes.empty()) {
        if (ID2D1Bitmap* bmp = assets().decodeBitmapFromMemory(m_renderTarget, bytes.data(), bytes.size())) {
            m_faviconBitmaps[host] = bmp;
            return bmp;
        }
    }
    return nullptr;
}

void BrowserWindow::onPaint() {
    PAINTSTRUCT ps{};
    BeginPaint(m_hwnd, &ps);
    ensureDeviceResources();
    if (!m_renderTarget || !m_backDc || !m_backDib) {
        EndPaint(m_hwnd, &ps);
        return;
    }

    RECT bindRc{0, 0, m_backWidth, m_backHeight};
    if (FAILED(m_renderTarget->BindDC(m_backDc, &bindRc))) {
        EndPaint(m_hwnd, &ps);
        return;
    }

    bool lightUi = m_state.settings().lightUi;
    bool vert = m_state.settings().verticalTabs;
    const std::string& transp = m_state.settings().win11Transparency;
    bool glass = m_state.settings().liquidGlass;
    bool hasBackdrop = glass || (transp == "mica" || transp == "tabbed");
    UiPalette pal = getPalette(lightUi, m_state.settings().accentColor, m_state.settings().accentTint, m_incognito);
    if (m_animOpenTabId != 0) updateLayout();
    float wDip = m_clientWidth / dpiScale();
    float hDip = m_clientHeight / dpiScale();
    float hHeaderDip = headerHeightDip();

    m_renderTarget->BeginDraw();
    m_renderTarget->Clear(D2D1::ColorF(0, 0.0f));

    D2D1_COLOR_F headerFill = glass
        ? D2D1::ColorF(pal.headerBg.r, pal.headerBg.g, pal.headerBg.b, lightUi ? 0.42f : 0.42f)
        : (hasBackdrop ? D2D1::ColorF(pal.headerBg.r, pal.headerBg.g, pal.headerBg.b, lightUi ? 0.36f : 0.34f) : pal.headerBg);
    D2D1_COLOR_F railFill = glass
        ? D2D1::ColorF(pal.railBg.r, pal.railBg.g, pal.railBg.b, lightUi ? 0.36f : 0.34f)
        : (hasBackdrop ? D2D1::ColorF(pal.railBg.r, pal.railBg.g, pal.railBg.b, lightUi ? 0.28f : 0.26f) : pal.railBg);

    ID2D1SolidColorBrush* brush = nullptr;
    m_renderTarget->CreateSolidColorBrush(headerFill, &brush);
    if (brush) {
        m_renderTarget->FillRectangle(D2D1::RectF(0.0f, 0.0f, wDip, hHeaderDip), brush);

        if (vert) {
            float railW = static_cast<float>(m_state.settings().verticalTabsWidth);
            brush->SetColor(railFill);
            m_renderTarget->FillRectangle(D2D1::RectF(0.0f, hHeaderDip, railW, hDip), brush);
            brush->SetColor(pal.hairline);
            m_renderTarget->DrawLine(D2D1::Point2F(railW - 0.5f, hHeaderDip), D2D1::Point2F(railW - 0.5f, hDip), brush, 1.0f);
        }

        brush->SetColor(lightUi ? rgb(255, 255, 255) : rgb(32, 33, 36));
        m_renderTarget->FillRectangle(
            D2D1::RectF(vert ? static_cast<float>(m_state.settings().verticalTabsWidth) : 0.0f, hHeaderDip, wDip, hDip), brush);

        auto* tab = activeTab();
        bool canBack = tab && tab->canGoBack();
        bool canFwd = tab && tab->canGoForward();
        bool loading = tab && tab->isLoading();
        bool maximized = IsZoomed(m_hwnd) != FALSE;
        bool adblockOn = m_state.settings().adblockEnabled && m_state.settings().adblockLevel != "off";
        std::string activeHost = tab ? FaviconCache::hostFromUrl(wideToUtf8(tab->url())) : "";
        bool sitePaused = !activeHost.empty() && m_state.isHostShieldsPaused(activeHost);
        bool shieldsUp = adblockOn && !sitePaused;
        bool splitOn = (m_splitTabId != 0 && findTabById(m_splitTabId) && findTabById(m_splitTabId) != tab);
        std::string activeUrlUtf8 = tab ? wideToUtf8(tab->url()) : "";
        bool isHttps = activeUrlUtf8.rfind("https://", 0) == 0 || activeUrlUtf8.rfind("lynxion://", 0) == 0;
        bool bookmarked = !activeUrlUtf8.empty() && m_state.isBookmarked(activeUrlUtf8);

        bool searchFocused = (GetFocus() == m_searchEdit && IsWindowVisible(m_searchEdit));
        brush->SetColor(pal.pillBg);
        D2D1_ROUNDED_RECT searchRounded = D2D1::RoundedRect(m_searchPillRect, 13.0f, 13.0f);
        m_renderTarget->FillRoundedRectangle(searchRounded, brush);
        brush->SetColor(searchFocused ? pal.pillFocusBorder : pal.pillBorder);
        m_renderTarget->DrawRoundedRectangle(searchRounded, brush, 1.0f);

        if (!searchFocused && m_omniboxTextFormat &&
            (m_searchTextRect.right - m_searchTextRect.left) > 12.0f) {
            std::wstring display;
            bool isPlaceholder = false;
            if (!tab || tab->isStartPage()) {
                display = omniboxPlaceholderW(m_state.settings());
                isPlaceholder = true;
            } else if (tab->isInternalPage()) {
                display = formatInternalLynxionTitleW(activeUrlUtf8);
            } else {
                display = formatCleanHostW(tab->url());
            }
            brush->SetColor(isPlaceholder ? pal.textMuted : pal.textPrimary);
            m_renderTarget->DrawTextW(
                display.c_str(), static_cast<UINT32>(display.size()),
                m_omniboxTextFormat, m_searchTextRect, brush);
        }

        if (loading && tab) {
            float prog = static_cast<float>(std::clamp(tab->estimatedProgress(), 0.08, 1.0));
            float innerW = std::max(0.0f, (m_searchPillRect.right - m_searchPillRect.left) - 24.0f);
            brush->SetColor(pal.accent);
            m_renderTarget->FillRectangle(D2D1::RectF(
                m_searchPillRect.left + 12.0f, m_searchPillRect.bottom - 2.0f,
                m_searchPillRect.left + 12.0f + innerW * prog, m_searchPillRect.bottom - 0.5f), brush);
        }

        for (const auto& t : m_hitTargets) {
            if (t.zone == HitZone::Minimize) {
                float divX = t.rect.left - 7.0f;
                float cy = (t.rect.top + t.rect.bottom) * 0.5f;
                brush->SetColor(pal.hairline);
                m_renderTarget->DrawLine(D2D1::Point2F(divX, cy - 7.0f), D2D1::Point2F(divX, cy + 7.0f), brush, 1.0f);
                break;
            }
        }

        // Pass 1: draw tab slot backgrounds (25% opaque inactive tabs + Reveal glow) & animated active tab pill
        if (splitOn && !vert) {
            D2D1_RECT_F leftSplit{};
            D2D1_RECT_F rightSplit{};
            for (const auto& t : m_hitTargets) {
                if (t.zone == HitZone::TabSelect && tab && t.tabId == tab->id()) leftSplit = t.rect;
                if (t.zone == HitZone::TabSelect && t.tabId == m_splitTabId) rightSplit = t.rect;
            }
            if (leftSplit.right > leftSplit.left && rightSplit.right > rightSplit.left &&
                std::fabs(rightSplit.left - leftSplit.right) < 2.0f) {
                D2D1_RECT_F combined = D2D1::RectF(leftSplit.left - 1.5f, leftSplit.top - 1.5f, rightSplit.right + 1.5f, leftSplit.bottom + 1.5f);
                brush->SetColor(D2D1::ColorF(pal.accent.r, pal.accent.g, pal.accent.b, 0.14f));
                m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(combined, 8.5f, 8.5f), brush);
                brush->SetColor(pal.accent);
                m_renderTarget->DrawRoundedRectangle(D2D1::RoundedRect(combined, 8.5f, 8.5f), brush, 1.4f);
            }
        }
        bool animSliding = (m_tabAnimActive && tab && tab->id() == m_tabAnimTargetId);
        for (const auto& t : m_hitTargets) {
            if (t.zone != HitZone::TabSelect) continue;
            bool isActive = (tab && tab->id() == t.tabId);
            bool hovered = (m_hoveredTarget.zone == HitZone::TabSelect && m_hoveredTarget.tabId == t.tabId);
            bool closeHover = (m_hoveredTarget.zone == HitZone::TabClose && m_hoveredTarget.tabId == t.tabId);
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(t.rect, 7.0f, 7.0f);

            if (isActive && !animSliding) brush->SetColor(pal.tabActiveBg);
            else if (hovered || closeHover) brush->SetColor(pal.tabHoverBg);
            else brush->SetColor(pal.tabInactiveBg);
            m_renderTarget->FillRoundedRectangle(rr, brush);

            if (!isActive && (hovered || closeHover) && m_mousePosDip.x > -500.0f && m_d2dFactory) {
                ID2D1RoundedRectangleGeometry* tabGeom = nullptr;
                if (SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(rr, &tabGeom)) && tabGeom) {
                    D2D1_GRADIENT_STOP fillStops[3]{
                        {0.0f, D2D1::ColorF(pal.accent.r, pal.accent.g, pal.accent.b, lightUi ? 0.14f : 0.20f)},
                        {0.55f, D2D1::ColorF(1.0f, 1.0f, 1.0f, lightUi ? 0.08f : 0.07f)},
                        {1.0f, D2D1::ColorF(0, 0, 0, 0.0f)},
                    };
                    ID2D1GradientStopCollection* fc = nullptr;
                    if (SUCCEEDED(m_renderTarget->CreateGradientStopCollection(fillStops, 3, &fc)) && fc) {
                        ID2D1RadialGradientBrush* rb = nullptr;
                        if (SUCCEEDED(m_renderTarget->CreateRadialGradientBrush(
                                D2D1::RadialGradientBrushProperties(m_mousePosDip, D2D1::Point2F(0, 0), 115.0f, 44.0f),
                                fc, &rb)) && rb) {
                            m_renderTarget->FillGeometry(tabGeom, rb);
                            rb->Release();
                        }
                        fc->Release();
                    }

                    D2D1_GRADIENT_STOP edgeStops[2]{
                        {0.0f, D2D1::ColorF(pal.accent.r, pal.accent.g, pal.accent.b, lightUi ? 0.36f : 0.48f)},
                        {1.0f, D2D1::ColorF(lightUi ? 0.0f : 1.0f, lightUi ? 0.0f : 1.0f, lightUi ? 0.0f : 1.0f, 0.10f)},
                    };
                    ID2D1GradientStopCollection* ec = nullptr;
                    if (SUCCEEDED(m_renderTarget->CreateGradientStopCollection(edgeStops, 2, &ec)) && ec) {
                        ID2D1RadialGradientBrush* erb = nullptr;
                        if (SUCCEEDED(m_renderTarget->CreateRadialGradientBrush(
                                D2D1::RadialGradientBrushProperties(m_mousePosDip, D2D1::Point2F(0, 0), 110.0f, 40.0f),
                                ec, &erb)) && erb) {
                            m_renderTarget->DrawGeometry(tabGeom, erb, 1.0f);
                            erb->Release();
                        }
                        ec->Release();
                    }
                    tabGeom->Release();
                }
            }

            if ((isActive && !animSliding) || (m_splitTabId != 0 && m_splitTabId == t.tabId)) {
                brush->SetColor((m_splitTabId != 0 && m_splitTabId == t.tabId) ? pal.accent : pal.tabActiveBorder);
                m_renderTarget->DrawRoundedRectangle(rr, brush, 1.0f);
            } else if (glass) {
                brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, lightUi ? 0.30f : 0.14f));
                m_renderTarget->DrawRoundedRectangle(rr, brush, 0.85f);
            }
            if (const WebKitTab* gTab = findTabById(t.tabId)) {
                if (TabGroupInfo* grp = findGroupById(gTab->groupId())) {
                    D2D1_COLOR_F gc = rgb(
                        static_cast<uint8_t>((grp->colorRgb >> 16) & 0xFF),
                        static_cast<uint8_t>((grp->colorRgb >> 8) & 0xFF),
                        static_cast<uint8_t>(grp->colorRgb & 0xFF), 0.92f);
                    brush->SetColor(gc);
                    m_renderTarget->FillRoundedRectangle(
                        D2D1::RoundedRect(D2D1::RectF(t.rect.left + 6.0f, t.rect.bottom - 2.2f, t.rect.right - 6.0f, t.rect.bottom - 0.3f), 1.0f, 1.0f),
                        brush);
                }
            }
        }

        for (const auto& t : m_hitTargets) {
            if (t.zone != HitZone::TabGroupPill || t.extraIndex >= m_tabGroups.size()) continue;
            const auto& grp = m_tabGroups[t.extraIndex];
            D2D1_COLOR_F gc = rgb(
                static_cast<uint8_t>((grp.colorRgb >> 16) & 0xFF),
                static_cast<uint8_t>((grp.colorRgb >> 8) & 0xFF),
                static_cast<uint8_t>(grp.colorRgb & 0xFF), 0.24f);
            brush->SetColor(gc);
            D2D1_ROUNDED_RECT grr = D2D1::RoundedRect(t.rect, 6.0f, 6.0f);
            m_renderTarget->FillRoundedRectangle(grr, brush);
            brush->SetColor(D2D1::ColorF(gc.r, gc.g, gc.b, 0.90f));
            m_renderTarget->DrawRoundedRectangle(grr, brush, 1.0f);
            if (m_smallTextFormat) {
                brush->SetColor(pal.textPrimary);
                m_renderTarget->DrawTextW(grp.title.c_str(), static_cast<UINT32>(grp.title.size()), m_smallTextFormat, t.rect, brush);
            }
        }

        // Render fading/sliding ghosts for recently closed tabs
        ULONGLONG nowCloseMs = GetTickCount64();
        for (const auto& ct : m_closingTabs) {
            double cp = std::clamp(static_cast<double>(nowCloseMs - ct.startMs) / kTabOpenCloseAnimMs, 0.0, 1.0);
            float alpha = static_cast<float>(1.0 - cp);
            float wCur = (ct.rect.right - ct.rect.left) * std::max(0.15f, alpha);
            D2D1_RECT_F crGhost = D2D1::RectF(ct.rect.left, ct.rect.top + cp * 3.0f, ct.rect.left + wCur, ct.rect.bottom + cp * 3.0f);
            brush->SetColor(D2D1::ColorF(pal.tabHoverBg.r, pal.tabHoverBg.g, pal.tabHoverBg.b, alpha * 0.65f));
            m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(crGhost, 7.0f, 7.0f), brush);
        }

        // Animated active tab background gliding between tabs during switch
        if (animSliding) {
            double elapsed = static_cast<double>(GetTickCount64() - m_tabAnimStartMs);
            double tNorm = std::clamp(elapsed / kTabAnimDurationMs, 0.0, 1.0);
            float e = static_cast<float>(1.0 - std::pow(1.0 - tNorm, 3.0));
            D2D1_RECT_F slideRc = D2D1::RectF(
                m_tabAnimStartRect.left + (m_tabAnimEndRect.left - m_tabAnimStartRect.left) * e,
                m_tabAnimStartRect.top + (m_tabAnimEndRect.top - m_tabAnimStartRect.top) * e,
                m_tabAnimStartRect.right + (m_tabAnimEndRect.right - m_tabAnimStartRect.right) * e,
                m_tabAnimStartRect.bottom + (m_tabAnimEndRect.bottom - m_tabAnimStartRect.bottom) * e);
            D2D1_ROUNDED_RECT slideRR = D2D1::RoundedRect(slideRc, 7.0f, 7.0f);
            brush->SetColor(pal.tabActiveBg);
            m_renderTarget->FillRoundedRectangle(slideRR, brush);
            brush->SetColor(pal.tabActiveBorder);
            m_renderTarget->DrawRoundedRectangle(slideRR, brush, 1.0f);
        }

        for (const auto& t : m_hitTargets) {
            if (t.zone == HitZone::TabClose) continue;
            bool hovered = (m_hoveredTarget.zone == t.zone && m_hoveredTarget.tabId == t.tabId && m_hoveredTarget.extraIndex == t.extraIndex);
            D2D1_POINT_2F center = D2D1::Point2F((t.rect.left + t.rect.right) * 0.5f, (t.rect.top + t.rect.bottom) * 0.5f);

            if (t.zone == HitZone::TabSelect) {
                const WebKitTab* thisTab = findTabById(t.tabId);
                bool isActive = (tab && tab->id() == t.tabId);
                bool closeHover = (m_hoveredTarget.zone == HitZone::TabClose && m_hoveredTarget.tabId == t.tabId);
                float openAlpha = 1.0f;
                if (t.tabId == m_animOpenTabId) {
                    openAlpha = static_cast<float>(std::clamp(
                        static_cast<double>(GetTickCount64() - m_animOpenStartMs) / kTabOpenCloseAnimMs, 0.15, 1.0));
                }

                if (thisTab) {
                    ID2D1Bitmap* favBmp = faviconBitmapForTab(thisTab);
                    if (thisTab->isPinned()) {
                        if (favBmp) {
                            float sz = 15.0f;
                            m_renderTarget->DrawBitmap(favBmp, D2D1::RectF(center.x - sz * 0.5f, center.y - sz * 0.5f, center.x + sz * 0.5f, center.y + sz * 0.5f));
                        } else if (m_smallTextFormat) {
                            std::wstring ch = thisTab->title().empty() ? L"L" : thisTab->title().substr(0, 2);
                            brush->SetColor(isActive ? pal.textPrimary : pal.textMuted);
                            m_renderTarget->DrawTextW(ch.c_str(), static_cast<UINT32>(ch.size()), m_smallTextFormat, t.rect, brush);
                        }
                        brush->SetColor(pal.accent);
                        m_renderTarget->FillRectangle(D2D1::RectF(t.rect.left + 10.0f, t.rect.bottom - 2.0f, t.rect.right - 10.0f, t.rect.bottom), brush);
                    } else if (m_tabTextFormat) {
                        float textLeft = t.rect.left + 8.0f;
                        if (thisTab->isLoading()) {
                            brush->SetColor(pal.accent);
                            m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(textLeft + 6.0f, center.y), 5.0f, 5.0f), brush, 1.4f);
                            textLeft += 18.0f;
                        } else if (favBmp) {
                            float sz = 14.0f;
                            m_renderTarget->DrawBitmap(
                                favBmp, D2D1::RectF(textLeft, center.y - sz * 0.5f, textLeft + sz, center.y + sz * 0.5f));
                            textLeft += sz + 6.0f;
                        }
                        D2D1_RECT_F textRect = D2D1::RectF(textLeft, t.rect.top, t.rect.right - 22.0f, t.rect.bottom);
                        D2D1_COLOR_F tCol = isActive ? pal.textPrimary : pal.textMuted;
                        tCol.a *= openAlpha;
                        brush->SetColor(tCol);
                        const std::wstring& title = thisTab->title();
                        m_renderTarget->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), m_tabTextFormat, textRect, brush);

                        D2D1_RECT_F cr = D2D1::RectF(t.rect.right - 20.0f, center.y - 8.0f, t.rect.right - 4.0f, center.y + 8.0f);
                        if (closeHover) {
                            brush->SetColor(pal.iconHoverPill);
                            m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(cr, 4.0f, 4.0f), brush);
                        }
                        brush->SetColor(closeHover ? pal.textPrimary : pal.textMuted);
                        drawCrossGlyph(m_renderTarget, brush, D2D1::Point2F((cr.left + cr.right) * 0.5f, center.y), 3.1f, 1.25f);
                    }
                }
                continue;
            }

            if (t.zone == HitZone::BookmarkChip) {
                brush->SetColor(hovered ? pal.tabHoverBg : pal.tabInactiveBg);
                m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(t.rect, 5.0f, 5.0f), brush);
                if (t.extraIndex < m_state.bookmarks().size() && m_tabTextFormat) {
                    std::wstring label = utf8ToWide(m_state.bookmarks()[t.extraIndex].title);
                    brush->SetColor(pal.textMuted);
                    m_renderTarget->DrawTextW(
                        label.c_str(), static_cast<UINT32>(label.size()), m_tabTextFormat,
                        D2D1::RectF(t.rect.left + 7.0f, t.rect.top, t.rect.right - 7.0f, t.rect.bottom), brush);
                }
                continue;
            }

            if (t.zone == HitZone::CmdPaletteBtn) {
                brush->SetColor(hovered ? pal.tabHoverBg : pal.pillBg);
                m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(t.rect, 6.0f, 6.0f), brush);
                brush->SetColor(pal.textMuted);
                if (m_smallTextFormat) {
                    m_renderTarget->DrawTextW(L"Ctrl+K", 6, m_smallTextFormat, t.rect, brush);
                }
                continue;
            }

            if (vert && t.zone == HitZone::NewTab) {
                brush->SetColor(hovered ? pal.tabHoverBg : pal.pillBg);
                m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(t.rect, 6.0f, 6.0f), brush);
                brush->SetColor(pal.textPrimary);
                if (m_tabTextFormat) {
                    m_renderTarget->DrawTextW(L"+ New Tab", 9, m_tabTextFormat,
                        D2D1::RectF(t.rect.left + 10.0f, t.rect.top, t.rect.right - 6.0f, t.rect.bottom), brush);
                }
                continue;
            }

            if (t.zone == HitZone::ProfileChip) {
                const auto& prof = m_state.activeProfile();
                D2D1_COLOR_F profColor = m_incognito ? rgb(139, 92, 246) : parseHexColor(prof.accentHex, pal.accent);
                if (hovered) {
                    brush->SetColor(pal.iconHoverPill);
                    m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(t.rect, 6.0f, 6.0f), brush);
                }
                brush->SetColor(profColor);
                m_renderTarget->FillEllipse(D2D1::Ellipse(center, 9.0f, 9.0f), brush);
                std::wstring initial = m_incognito ? L"I" : utf8ToWide(prof.avatarText.empty() ? "P" : prof.avatarText.substr(0, 1));
                brush->SetColor(rgb(255, 255, 255));
                if (m_smallTextFormat) {
                    m_renderTarget->DrawTextW(initial.c_str(), static_cast<UINT32>(initial.size()), m_smallTextFormat, t.rect, brush);
                }
                continue;
            }

            bool enabled = true;
            if (t.zone == HitZone::Back) enabled = canBack;
            if (t.zone == HitZone::Forward) enabled = canFwd;

            if (enabled && hovered) {
                brush->SetColor(t.zone == HitZone::Close ? rgb(196, 43, 28) : pal.iconHoverPill);
                m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(t.rect, 6.0f, 6.0f), brush);
            }

            if (!enabled) brush->SetColor(pal.iconDisabled);
            else if (t.zone == HitZone::Close && hovered) brush->SetColor(rgb(255, 255, 255));
            else if (t.zone == HitZone::Adblock && shieldsUp) brush->SetColor(pal.shieldActive);
            else if (t.zone == HitZone::VerticalTabsToggle && vert) brush->SetColor(pal.accent);
            else if (t.zone == HitZone::SplitView && splitOn) brush->SetColor(pal.accent);
            else if (t.zone == HitZone::BookmarkStar && bookmarked) brush->SetColor(pal.starGold);
            else if (t.zone == HitZone::SecurityBadge) brush->SetColor(isHttps ? pal.shieldActive : pal.textMuted);
            else if (hovered) brush->SetColor(pal.iconHover);
            else brush->SetColor(pal.iconNormal);

            switch (t.zone) {
            case HitZone::Back: drawArrowGlyph(m_renderTarget, brush, center, -1.0f); break;
            case HitZone::Forward: drawArrowGlyph(m_renderTarget, brush, center, 1.0f); break;
            case HitZone::VerticalTabsToggle: drawSidebarGlyph(m_renderTarget, brush, center); break;
            case HitZone::SplitView: drawSplitGlyph(m_renderTarget, brush, center); break;
            case HitZone::SecurityBadge: drawLockGlyph(m_renderTarget, brush, center, isHttps); break;
            case HitZone::ReaderView: drawReaderGlyph(m_renderTarget, brush, center); break;
            case HitZone::BookmarkStar: drawStarGlyph(m_renderTarget, brush, center, bookmarked); break;
            case HitZone::Reload:
                if (loading) drawCrossGlyph(m_renderTarget, brush, center, 4.0f);
                else drawReloadGlyph(m_renderTarget, brush, center);
                break;
            case HitZone::Home: drawHomeGlyph(m_renderTarget, brush, center); break;
            case HitZone::Adblock: {
                drawShieldGlyph(m_renderTarget, brush, center, shieldsUp);
                uint64_t hits = tab ? tab->blockedCount() : 0;
                if (shieldsUp && hits > 0 && m_smallTextFormat) {
                    D2D1_RECT_F badge = D2D1::RectF(t.rect.right - 11.0f, t.rect.top - 1.0f, t.rect.right + 2.0f, t.rect.top + 11.0f);
                    brush->SetColor(pal.shieldActive);
                    m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(badge, 4.0f, 4.0f), brush);
                    brush->SetColor(rgb(12, 16, 12));
                    std::wstring cnt = hits > 99 ? L"99" : std::to_wstring(hits);
                    m_renderTarget->DrawTextW(cnt.c_str(), static_cast<UINT32>(cnt.size()), m_smallTextFormat, badge, brush);
                }
                break;
            }
            case HitZone::ExtensionsBtn: drawPuzzleGlyph(m_renderTarget, brush, center); break;
            case HitZone::MediaDownloadBtn: drawVideoGlyph(m_renderTarget, brush, center); break;
            case HitZone::MediaPlayerBtn: drawMusicGlyph(m_renderTarget, brush, center); break;
            case HitZone::DownloadsBtn: {
                drawDownloadGlyph(m_renderTarget, brush, center);
                bool anyInProgress = false;
                for (const auto& d : m_state.downloads()) {
                    if (d.status == "in_progress") { anyInProgress = true; break; }
                }
                if (anyInProgress) {
                    brush->SetColor(pal.accent);
                    m_renderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(t.rect.right - 5.0f, t.rect.top + 5.0f), 3.0f, 3.0f), brush);
                }
                break;
            }
            case HitZone::Menu: drawDotsGlyph(m_renderTarget, brush, center); break;
            case HitZone::Minimize: drawMinimizeGlyph(m_renderTarget, brush, center); break;
            case HitZone::Maximize: drawMaximizeGlyph(m_renderTarget, brush, center, maximized); break;
            case HitZone::Close: drawCrossGlyph(m_renderTarget, brush, center, 4.3f); break;
            case HitZone::NewTab: drawPlusGlyph(m_renderTarget, brush, center, 4.5f); break;
            default: break;
            }
        }

        if (splitOn) {
            RECT full = webContentRectPx();
            float divX = ((full.left + full.right) * 0.5f) / dpiScale();
            brush->SetColor(pal.hairline);
            m_renderTarget->DrawLine(D2D1::Point2F(divX, hHeaderDip), D2D1::Point2F(divX, hDip), brush, 2.0f);
        }

        brush->SetColor(pal.hairline);
        m_renderTarget->DrawLine(D2D1::Point2F(0.0f, hHeaderDip - 0.5f), D2D1::Point2F(wDip, hHeaderDip - 0.5f), brush, 1.0f);
        brush->Release();
    }

    if (m_renderTarget->EndDraw() == D2DERR_RECREATE_TARGET) {
        discardDeviceResources();
    } else {
        BitBlt(ps.hdc, 0, 0, m_backWidth, m_backHeight, m_backDc, 0, 0, SRCCOPY);
    }
    EndPaint(m_hwnd, &ps);
}

void BrowserWindow::openNewTab(const std::string& utf8Url, bool pinned) {
    if (!m_engine) return;
    WKPageConfigurationRef conf = m_engine->createPageConfiguration();
    auto tab = std::make_unique<WebKitTab>(
        m_nextTabId++, m_hwnd, m_engine.get(), conf, primaryTabRectPx(), dpiScale(), this);
    WKRelease(conf);
    tab->setPinned(pinned);

    m_tabs.push_back(std::move(tab));
    m_activeIndex = m_tabs.size() - 1;
    m_animOpenTabId = m_tabs.back()->id();
    m_animOpenStartMs = GetTickCount64();
    SetTimer(m_hwnd, kTabAnimTimerId, 15, nullptr);

    if (utf8Url.empty()) m_tabs.back()->loadNewTabPage();
    else m_tabs.back()->loadUrl(utf8Url);

    updateLayout();
    layoutAllWebViews();
    syncAddressBarFromActiveTab();
    updateWindowTitle();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::activateTab(size_t index) {
    if (index >= m_tabs.size() || index == m_activeIndex) return;
    uint64_t prevId = activeTab() ? activeTab()->id() : 0;
    D2D1_RECT_F prevRect{};
    bool hasPrevRect = false;
    for (const auto& ht : m_hitTargets) {
        if (ht.zone == HitZone::TabSelect && ht.tabId == prevId) {
            prevRect = ht.rect;
            hasPrevRect = true;
            break;
        }
    }

    m_activeIndex = index;
    if (auto* curr = activeTab()) {
        if (curr->id() == m_splitTabId) m_splitTabId = 0;
        curr->focusContent();
    }
    updateLayout();
    if (hasPrevRect && activeTab()) {
        uint64_t newId = activeTab()->id();
        for (const auto& ht : m_hitTargets) {
            if (ht.zone == HitZone::TabSelect && ht.tabId == newId) {
                m_tabAnimStartRect = prevRect;
                m_tabAnimEndRect = ht.rect;
                m_tabAnimTargetId = newId;
                m_tabAnimStartMs = GetTickCount64();
                m_tabAnimActive = true;
                SetTimer(m_hwnd, kTabAnimTimerId, 15, nullptr);
                break;
            }
        }
    }
    layoutAllWebViews();
    syncAddressBarFromActiveTab();
    updateWindowTitle();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::activateTabById(uint64_t id) {
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i]->id() == id) { activateTab(i); return; }
    }
}

void BrowserWindow::closeTabById(uint64_t id) {
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i]->id() == id) {
            std::string u = wideToUtf8(m_tabs[i]->url());
            if (!u.empty()) {
                m_closedTabs.push_back({u, m_tabs[i]->isPinned()});
                if (m_closedTabs.size() > 25) m_closedTabs.erase(m_closedTabs.begin());
            }
            if (m_splitTabId == id) m_splitTabId = 0;
            for (const auto& ht : m_hitTargets) {
                if (ht.zone == HitZone::TabSelect && ht.tabId == id) {
                    m_closingTabs.push_back({m_tabs[i]->title(), ht.rect, GetTickCount64()});
                    SetTimer(m_hwnd, kTabAnimTimerId, 15, nullptr);
                    break;
                }
            }
            bool wasActive = (i == m_activeIndex);
            m_tabs.erase(m_tabs.begin() + static_cast<ptrdiff_t>(i));
            if (m_tabs.empty()) {
                PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
                return;
            }
            if (i < m_activeIndex) m_activeIndex--;
            else if (wasActive) m_activeIndex = std::min(m_activeIndex, m_tabs.size() - 1);
            updateLayout();
            layoutAllWebViews();
            syncAddressBarFromActiveTab();
            updateWindowTitle();
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
    }
}

void BrowserWindow::reopenLastClosedTab() {
    if (m_closedTabs.empty()) return;
    ClosedTabRecord rec = m_closedTabs.back();
    m_closedTabs.pop_back();
    openNewTab(rec.url, rec.pinned);
}

void BrowserWindow::cycleTab(bool forward) {
    if (m_tabs.size() <= 1) return;
    size_t next = forward
        ? (m_activeIndex + 1) % m_tabs.size()
        : (m_activeIndex + m_tabs.size() - 1) % m_tabs.size();
    activateTab(next);
}

WebKitTab* BrowserWindow::activeTab() const {
    return (m_activeIndex < m_tabs.size()) ? m_tabs[m_activeIndex].get() : nullptr;
}

WebKitTab* BrowserWindow::findTabById(uint64_t id) const {
    for (const auto& t : m_tabs) if (t->id() == id) return t.get();
    return nullptr;
}

void BrowserWindow::syncAddressBarFromActiveTab() {
    if (!m_searchEdit) return;
    std::wstring cue = omniboxPlaceholderW(m_state.settings());
    SendMessageW(m_searchEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
    if (GetFocus() == m_searchEdit) return;
    auto* tab = activeTab();
    std::wstring text = (tab && !tab->isStartPage()) ? tab->url() : L"";
    m_suppressEditChange = true;
    SetWindowTextW(m_searchEdit, text.c_str());
    m_suppressEditChange = false;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::updateWindowTitle() {
    auto* tab = activeTab();
    std::wstring title = (tab && !tab->title().empty())
        ? (tab->title() + L" - Lynxion")
        : L"Lynxion";
    SetWindowTextW(m_hwnd, title.c_str());
}

void BrowserWindow::navigateFromOmnibox() {
    if (!m_searchEdit) return;
    int len = GetWindowTextLengthW(m_searchEdit);
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(m_searchEdit, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));

    ShowWindow(m_searchEdit, SW_HIDE);
    std::string target = resolveOmniboxInput(buf, m_state.settings());
    if (auto* tab = activeTab()) {
        tab->loadUrl(target);
        tab->focusContent();
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::focusOmnibox() {
    if (!m_searchEdit) return;
    auto* tab = activeTab();
    std::wstring fullUrl = (tab && !tab->isStartPage()) ? tab->url() : L"";
    std::wstring cue = omniboxPlaceholderW(m_state.settings());
    SendMessageW(m_searchEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
    m_suppressEditChange = true;
    SetWindowTextW(m_searchEdit, fullUrl.c_str());
    m_suppressEditChange = false;
    ShowWindow(m_searchEdit, SW_SHOW);
    SetFocus(m_searchEdit);
    SendMessageW(m_searchEdit, EM_SETSEL, 0, -1);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::showOverflowMenu() {
    if (!m_popupMenu) return;
    const auto& s = m_state.settings();
    std::vector<CustomMenuItem> items;
    if (s.extraCommandPalette) {
        items.push_back({kCmdCommandPalette, L"Command Palette...", L"Ctrl+K", false, true, false});
    }
    items.push_back({kCmdNewTab, L"New Tab", L"Ctrl+T", false, true, false});
    items.push_back({kCmdNewIncognitoWindow, L"New Incognito Window", L"Ctrl+Shift+N", false, true, false});
    items.push_back({kCmdReopenClosed, L"Reopen Closed Tab", L"Ctrl+Shift+T", false, !m_closedTabs.empty(), false});
    items.push_back({kCmdCloseTab, L"Close Tab", L"Ctrl+W", false, true, false});
    items.push_back({0, L"", L"", true, false, false});
    if (s.extraSplitView) {
        items.push_back({kCmdToggleSplit, L"Split View", L"Ctrl+Shift+S", false, true, m_splitTabId != 0});
    }
    items.push_back({kCmdToggleBookmarksBar, L"Bookmarks Bar", L"", false, true, s.showBookmarksBar});
    items.push_back({0, L"", L"", true, false, false});
    items.push_back({kCmdFindInPage, L"Find in Page...", L"Ctrl+F", false, true, false});
    if (s.extraReaderView) {
        items.push_back({kCmdReaderView, L"Reader View", L"Alt+R", false, true, false});
    }
    items.push_back({0, L"", L"", true, false, false});
    items.push_back({kCmdSettings, L"Settings", L"Ctrl+,", false, true, false});
    items.push_back({kCmdShieldsPage, L"Shields & Adblock", L"", false, true, false});
    items.push_back({kCmdProfilesPage, L"Profiles", L"", false, true, false});
    if (s.extensionsEnabled) {
        items.push_back({kCmdExtensionsPage, L"Extensions", L"", false, true, false});
    }
    items.push_back({kCmdBookmarksPage, L"Bookmarks", L"", false, true, false});
    items.push_back({kCmdHistoryPage, L"History", L"Ctrl+H", false, true, false});
    items.push_back({kCmdDownloadsPage, L"Downloads", L"Ctrl+J", false, true, false});
    items.push_back({0, L"", L"", true, false, false});
    CustomMenuItem moreTools;
    moreTools.id = 0;
    moreTools.label = L"More Tools";
    moreTools.submenu = {
        {kCmdSaveAs, L"Save as...", L"Ctrl+S", false, true, false},
        {kCmdPrint, L"Print...", L"Ctrl+P", false, true, false},
        {kCmdViewSource, L"View page source", L"Ctrl+U", false, true, false},
        {0, L"", L"", true, false, false},
        {kCmdZoomIn, L"Zoom In", L"Ctrl++", false, true, false},
        {kCmdZoomOut, L"Zoom Out", L"Ctrl+-", false, true, false},
        {kCmdZoomReset, L"Reset Zoom", L"Ctrl+0", false, true, false},
        {0, L"", L"", true, false, false},
        {kCmdInspector, L"Web Inspector", L"F12", false, true, false},
    };
    items.push_back(std::move(moreTools));

    POINT pt{};
    for (const auto& t : m_hitTargets) {
        if (t.zone == HitZone::Menu) {
            pt.x = static_cast<LONG>(std::lround(t.rect.right * dpiScale()));
            pt.y = static_cast<LONG>(std::lround((t.rect.bottom + 5.0f) * dpiScale()));
            break;
        }
    }
    ClientToScreen(m_hwnd, &pt);

    m_popupMenu->show(m_hwnd, pt, true, s.lightUi, m_dpi, std::move(items), [this](int cmd) {
        auto* tab = activeTab();
        switch (cmd) {
        case kCmdCommandPalette: toggleCommandPalette(); break;
        case kCmdNewTab: openNewTab(); break;
        case kCmdNewIncognitoWindow: openNewIncognitoWindow(); break;
        case kCmdReopenClosed: reopenLastClosedTab(); break;
        case kCmdCloseTab: if (tab) closeTabById(tab->id()); break;
        case kCmdToggleVerticalTabs: toggleVerticalTabs(); break;
        case kCmdToggleSplit: toggleSplitView(); break;
        case kCmdFindInPage: toggleFindBar(); break;
        case kCmdReaderView: if (tab) tab->toggleReaderView(); break;
        case kCmdToggleLightUi: toggleUiTheme(); break;
        case kCmdToggleBookmarksBar:
            m_state.settings().showBookmarksBar = !m_state.settings().showBookmarksBar;
            m_state.saveSettings();
            updateLayout();
            layoutAllWebViews();
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case kCmdSettings: openNewTab("lynxion://settings"); break;
        case kCmdExperimentsPage: openNewTab("lynxion://experiments"); break;
        case kCmdShieldsPage: openNewTab("lynxion://shields"); break;
        case kCmdProfilesPage: openNewTab("lynxion://profiles"); break;
        case kCmdExtensionsPage: openNewTab("lynxion://extensions"); break;
        case kCmdBookmarksPage: openNewTab("lynxion://bookmarks"); break;
        case kCmdHistoryPage: openNewTab("lynxion://history"); break;
        case kCmdDownloadsPage: openNewTab("lynxion://downloads"); break;
        case kCmdAboutPage: openNewTab("lynxion://about"); break;
        case kCmdSaveAs: saveActivePageAs(); break;
        case kCmdPrint: printActivePage(); break;
        case kCmdViewSource: viewActivePageSource(); break;
        case kCmdZoomIn: if (tab) tab->setZoom(tab->zoom() + 0.1); break;
        case kCmdZoomOut: if (tab) tab->setZoom(tab->zoom() - 0.1); break;
        case kCmdZoomReset: if (tab) tab->setZoom(1.0); break;
        case kCmdInspector: if (tab) tab->openInspector(); break;
        default: break;
        }
    });
}

void BrowserWindow::showTabContextMenu(uint64_t tabId, POINT screenPt) {
    if (!m_popupMenu) return;
    WebKitTab* target = findTabById(tabId);
    if (!target) return;

    std::vector<CustomMenuItem> items = {
        {kCmdPinTab, target->isPinned() ? L"Unpin Tab" : L"Pin Tab", L"", false, true, target->isPinned()},
    };
    if (m_state.settings().extraSplitView) {
        items.push_back({kCmdToggleSplit, L"Split View with This Tab", L"Ctrl+Shift+S", false, true, false});
    }
    items.push_back({kCmdDuplicateTab, L"Duplicate Tab", L"", false, true, false});
    items.push_back({kCmdReload, L"Reload Tab", L"Ctrl+R", false, true, false});
        if (m_state.settings().tabGroupsEnabled) {
        items.push_back({0, L"", L"", true, false, false});
        items.push_back({kCmdNewTabGroup, L"Add Tab to New Group", L"", false, true, false});
        for (size_t gi = 0; gi < m_tabGroups.size(); ++gi) {
            CustomMenuItem git;
            git.id = kCmdGroupBase + static_cast<int>(gi);
            git.label = L"Add to Group: " + m_tabGroups[gi].title;
            git.checked = (target->groupId() == m_tabGroups[gi].id);
            git.hasAccentDot = true;
            git.accentRgb = m_tabGroups[gi].colorRgb;
            items.push_back(std::move(git));
        }
        if (!target->groupId().empty()) {
            items.push_back({kCmdRemoveFromGroup, L"Remove from Group", L"", false, true, false});
        }
    }
    if (m_state.settings().multiEngineSwitching) {
        std::string host = FaviconCache::hostFromUrl(wideToUtf8(target->url()));
        if (!host.empty()) {
            std::string curEng = m_state.effectiveEngineForHost(host);
            items.push_back({0, L"", L"", true, false, false});
            items.push_back({kCmdEngineWebKit, L"Site Engine: WebKit", L"", false, true, curEng == "webkit"});
            items.push_back({kCmdEngineChromium, L"Site Engine: Chromium", L"", false, ChromiumView::isAvailable(), curEng == "chromium"});
            items.push_back({kCmdEngineGecko, L"Site Engine: Gecko", L"", false, true, curEng == "gecko"});
        }
    }
    items.push_back({0, L"", L"", true, false, false});
    items.push_back({kCmdCloseOtherTabs, L"Close Other Tabs", L"", false, m_tabs.size() > 1, false});
    items.push_back({kCmdCloseTab, L"Close Tab", L"Ctrl+W", false, true, false});

    m_popupMenu->show(m_hwnd, screenPt, false, m_state.settings().lightUi, m_dpi, std::move(items), [this, tabId](int cmd) {
        WebKitTab* t = findTabById(tabId);
        switch (cmd) {
        case kCmdPinTab:
            if (t) { t->setPinned(!t->isPinned()); updateLayout(); InvalidateRect(m_hwnd, nullptr, FALSE); }
            break;
        case kCmdNewTabGroup:
            createTabGroupForTab(tabId);
            break;
        case kCmdRemoveFromGroup:
            if (t) { t->setGroupId(""); updateLayout(); InvalidateRect(m_hwnd, nullptr, FALSE); }
            break;
        case kCmdEngineWebKit:
        case kCmdEngineChromium:
        case kCmdEngineGecko:
            if (t) {
                std::string host = FaviconCache::hostFromUrl(wideToUtf8(t->url()));
                std::string eng = (cmd == kCmdEngineGecko) ? "gecko" : (cmd == kCmdEngineChromium ? "chromium" : "webkit");
                if (!host.empty()) {
                    m_state.setSiteEngineRule(host, eng);
                    t->loadUrl(wideToUtf8(t->url()));
                }
            }
            break;
        case kCmdToggleSplit:
            if (t && activeTab() && activeTab()->id() != t->id()) {
                m_splitTabId = (m_splitTabId == t->id()) ? 0 : t->id();
                layoutAllWebViews();
                InvalidateRect(m_hwnd, nullptr, FALSE);
            } else {
                toggleSplitView();
            }
            break;
        case kCmdToggleVerticalTabs:
            toggleVerticalTabs();
            break;
        case kCmdDuplicateTab:
            if (t) openNewTab(wideToUtf8(t->url()), false);
            break;
        case kCmdReload:
            if (t) t->reload();
            break;
        case kCmdCloseOtherTabs: {
            std::vector<uint64_t> toClose;
            for (const auto& cand : m_tabs) {
                if (cand->id() != tabId && !cand->isPinned()) toClose.push_back(cand->id());
            }
            for (uint64_t cid : toClose) closeTabById(cid);
            break;
        }
        case kCmdCloseTab:
            closeTabById(tabId);
            break;
        default:
            if (cmd >= kCmdGroupBase && t) {
                size_t gi = static_cast<size_t>(cmd - kCmdGroupBase);
                if (gi < m_tabGroups.size()) {
                    t->setGroupId(m_tabGroups[gi].id);
                    updateLayout();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                }
            }
            break;
        }
    });
}

void BrowserWindow::showProfilePopupMenu() {
    if (!m_popupMenu) return;
    const auto& profs = m_state.profiles();
    std::vector<CustomMenuItem> items;
    for (size_t i = 0; i < profs.size(); ++i) {
        bool active = (profs[i].id == m_state.activeProfileId());
        CustomMenuItem it;
        it.id = kCmdDynamicBase + static_cast<int>(i);
        it.label = utf8ToWide(profs[i].name);
        it.checked = active;
        it.hasAccentDot = !active;
        it.accentRgb = parseHexUint(profs[i].accentHex);
        items.push_back(std::move(it));
    }
    items.push_back({0, L"", L"", true, false, false});
    items.push_back({kCmdProfilesPage, L"Manage Profiles...", L"", false, true, false});

    POINT pt{};
    for (const auto& t : m_hitTargets) {
        if (t.zone == HitZone::ProfileChip) {
            pt.x = static_cast<LONG>(std::lround(t.rect.right * dpiScale()));
            pt.y = static_cast<LONG>(std::lround((t.rect.bottom + 5.0f) * dpiScale()));
            break;
        }
    }
    ClientToScreen(m_hwnd, &pt);
    m_popupMenu->show(m_hwnd, pt, true, m_state.settings().lightUi, m_dpi, std::move(items), [this](int cmd) {
        if (cmd == kCmdProfilesPage) {
            openNewTab("lynxion://profiles");
        } else {
            size_t idx = static_cast<size_t>(cmd - kCmdDynamicBase);
            const auto& profs = m_state.profiles();
            if (idx < profs.size() && profs[idx].id != m_state.activeProfileId()) {
                if (m_state.switchProfile(profs[idx].id)) reloadEngineForProfileChange();
            }
        }
    });
}

void BrowserWindow::showExtensionsPopupMenu() {
    if (!m_popupMenu) return;
    const auto& exts = m_extensions.extensions();
    std::vector<CustomMenuItem> items;
    if (exts.empty()) {
        items.push_back({0, L"No extensions loaded", L"", false, false, false});
    } else {
        for (size_t i = 0; i < exts.size(); ++i) {
            std::wstring label = utf8ToWide(exts[i].name + (exts[i].popupRelPath.empty() ? "" : " (Popup)"));
            items.push_back({kCmdDynamicBase + static_cast<int>(i), label, L"", false, true, exts[i].enabled});
        }
    }
    items.push_back({0, L"", L"", true, false, false});
    items.push_back({kCmdPickInstallExtension, L"Load Unpacked Extension...", L"", false, true, false});
    items.push_back({kCmdExtensionsPage, L"Manage Extensions", L"", false, true, false});

    POINT pt{};
    for (const auto& t : m_hitTargets) {
        if (t.zone == HitZone::ExtensionsBtn) {
            pt.x = static_cast<LONG>(std::lround(t.rect.right * dpiScale()));
            pt.y = static_cast<LONG>(std::lround((t.rect.bottom + 5.0f) * dpiScale()));
            break;
        }
    }
    ClientToScreen(m_hwnd, &pt);
    m_popupMenu->show(m_hwnd, pt, true, m_state.settings().lightUi, m_dpi, std::move(items), [this](int cmd) {
        if (cmd == kCmdExtensionsPage) {
            openNewTab("lynxion://extensions");
        } else if (cmd == kCmdPickInstallExtension) {
            std::wstring folder = pickExtensionFolderDialog(m_hwnd);
            if (!folder.empty()) {
                std::string err, outId;
                if (m_extensions.installUnpacked(m_state, folder, err, outId)) {
                    if (m_engine) m_engine->applySettingsAndRebuildScripts();
                    openNewTab("lynxion://extensions");
                } else {
                    MessageBoxW(m_hwnd, utf8ToWide(err).c_str(), L"Extension Load Error", MB_OK | MB_ICONWARNING);
                }
            }
        } else if (cmd >= kCmdDynamicBase) {
            size_t idx = static_cast<size_t>(cmd - kCmdDynamicBase);
            const auto& exts = m_extensions.extensions();
            if (idx < exts.size()) {
                if (!exts[idx].popupRelPath.empty()) openNewTab("lynxion://extension/" + exts[idx].id);
                else openNewTab("lynxion://extensions");
            }
        }
    });
}

void BrowserWindow::showSecurityPopupMenu() {
    if (!m_popupMenu) return;
    auto* tab = activeTab();
    if (!tab) return;
    std::string u = wideToUtf8(tab->url());
    bool isHttps = u.rfind("https://", 0) == 0;
    bool isInternal = isLynxionUrlUtf8(u);

    std::wstring status = isInternal
        ? L"Lynxion Internal Protocol"
        : (isHttps ? L"Connection is HTTPS Secure" : L"Connection is Not Encrypted");

    std::vector<CustomMenuItem> items = {
        {0, status, L"", false, false, isHttps || isInternal},
        {0, L"", L"", true, false, false},
        {kCmdCopyCleanUrl, L"Copy Clean URL (Strip Trackers)", L"", false, !u.empty(), false},
        {kCmdShieldsPage, L"Shields & Privacy Settings", L"", false, true, false},
    };

    POINT pt{};
    pt.x = static_cast<LONG>(std::lround(m_searchPillRect.left * dpiScale()));
    pt.y = static_cast<LONG>(std::lround((m_searchPillRect.bottom + 5.0f) * dpiScale()));
    ClientToScreen(m_hwnd, &pt);

    m_popupMenu->show(m_hwnd, pt, false, m_state.settings().lightUi, m_dpi, std::move(items), [this, u](int cmd) {
        if (cmd == kCmdCopyCleanUrl && !u.empty()) {
            std::string clean = m_adblock.sanitizeNavigationUrl(u, m_state.settings());
            std::wstring wclean = utf8ToWide(clean);
            if (OpenClipboard(m_hwnd)) {
                EmptyClipboard();
                size_t bytes = (wclean.size() + 1) * sizeof(wchar_t);
                if (HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
                    if (void* p = GlobalLock(hMem)) { memcpy(p, wclean.c_str(), bytes); GlobalUnlock(hMem); }
                    SetClipboardData(CF_UNICODETEXT, hMem);
                }
                CloseClipboard();
            }
        } else if (cmd == kCmdShieldsPage) {
            openNewTab("lynxion://shields");
        }
    });
}

void BrowserWindow::onTabShowContextMenu(WKPageRef page, POINT screenPt, std::vector<WebContextMenuItem> items) {
    if (!m_popupMenu) return;

    for (auto& old : m_pendingWebMenuItems) {
        if (old.wkItem) WKRelease(old.wkItem);
    }
    m_pendingWebMenuItems = std::move(items);

    std::vector<CustomMenuItem> menuItems;
    // Match the 3rd reference image: clean items without separators + right-aligned shortcuts
    menuItems.push_back({kCmdReload, L"Reload", L"Ctrl+R", false, true, false});
    menuItems.push_back({kCmdSaveAs, L"Save as...", L"Ctrl+S", false, true, false});
    menuItems.push_back({kCmdPrint, L"Print...", L"Ctrl+P", false, true, false});
    menuItems.push_back({kCmdViewSource, L"View page source", L"Ctrl+U", false, true, false});
    menuItems.push_back({kCmdSaveImageAs, L"Save image as...", L"", false, true, false});

    // Preserve unique contextual web items (Copy, Paste, Open link, etc.) without separators
    for (size_t i = 0; i < m_pendingWebMenuItems.size(); ++i) {
        const auto& src = m_pendingWebMenuItems[i];
        if (src.isSeparator || src.title.empty()) continue;
        std::wstring low = src.title;
        for (auto& c : low) c = static_cast<wchar_t>(std::towlower(c));
        if (low.find(L"reload") != std::wstring::npos || low.find(L"inspect") != std::wstring::npos ||
            low.find(L"save as") != std::wstring::npos || low.find(L"print") != std::wstring::npos ||
            low.find(L"view source") != std::wstring::npos) {
            continue;
        }
        menuItems.push_back({kCmdWebContextBase + static_cast<int>(i), src.title, L"", false, src.enabled, src.checked});
    }
    menuItems.push_back({kCmdInspectElement, L"Inspect", L"", false, true, false});

    m_popupMenu->show(m_hwnd, screenPt, false, m_state.settings().lightUi, m_dpi, std::move(menuItems), [this, page](int cmd) {
        auto* tab = activeTab();
        for (auto& t : m_tabs) if (t->page() == page) { tab = t.get(); break; }
        switch (cmd) {
        case kCmdReload: if (tab) tab->reload(); break;
        case kCmdSaveAs: saveActivePageAs(); break;
        case kCmdPrint: printActivePage(); break;
        case kCmdViewSource: viewActivePageSource(); break;
        case kCmdSaveImageAs: saveImageFromActiveTab(); break;
        case kCmdInspectElement: if (tab) tab->openInspector(); break;
        default: {
            size_t idx = static_cast<size_t>(cmd - kCmdWebContextBase);
            if (idx < m_pendingWebMenuItems.size() && m_pendingWebMenuItems[idx].wkItem && tab) {
                tab->selectContextMenuItem(m_pendingWebMenuItems[idx].wkItem);
            }
            break;
        }
        }
    }, true);
}

void BrowserWindow::toggleFindBar() {
    if (m_findHwnd && IsWindowVisible(m_findHwnd)) {
        hideFindBar();
        return;
    }
    if (!m_findHwnd) {
        float s = dpiScale();
        int w = static_cast<int>(std::lround(310 * s));
        int h = static_cast<int>(std::lround(38 * s));
        m_findHwnd = CreateWindowExW(
            WS_EX_TOOLWINDOW, kFindWindowClass, L"Find",
            WS_POPUP | WS_BORDER, 0, 0, w, h, m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_findHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

        int pad = static_cast<int>(std::lround(6 * s));
        int btnW = static_cast<int>(std::lround(26 * s));
        int editW = w - pad * 5 - btnW * 3;
        int ctrlH = h - pad * 2;
        m_findEdit = CreateWindowExW(
            0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            pad, pad, editW, ctrlH, m_findHwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kFindEditId)), m_hInstance, nullptr);
        SendMessageW(m_findEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Find in page..."));
        if (m_editFont) SendMessageW(m_findEdit, WM_SETFONT, reinterpret_cast<WPARAM>(m_editFont), TRUE);
        CreateWindowExW(0, L"BUTTON", L"<", WS_CHILD | WS_VISIBLE, pad * 2 + editW, pad, btnW, ctrlH,
            m_findHwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kFindPrevBtnId)), m_hInstance, nullptr);
        CreateWindowExW(0, L"BUTTON", L">", WS_CHILD | WS_VISIBLE, pad * 3 + editW + btnW, pad, btnW, ctrlH,
            m_findHwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kFindNextBtnId)), m_hInstance, nullptr);
        CreateWindowExW(0, L"BUTTON", L"x", WS_CHILD | WS_VISIBLE, pad * 4 + editW + btnW * 2, pad, btnW, ctrlH,
            m_findHwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kFindCloseBtnId)), m_hInstance, nullptr);
    }
    positionFindBar();
    ShowWindow(m_findHwnd, SW_SHOW);
    SetFocus(m_findEdit);
    SendMessageW(m_findEdit, EM_SETSEL, 0, -1);
}

void BrowserWindow::hideFindBar() {
    if (m_findHwnd) ShowWindow(m_findHwnd, SW_HIDE);
    if (auto* t = activeTab()) { t->hideFind(); t->focusContent(); }
}

void BrowserWindow::positionFindBar() {
    if (!m_findHwnd || !IsWindowVisible(m_findHwnd)) return;
    POINT topRight{webContentRectPx().right - 16, headerHeightPx() + 10};
    ClientToScreen(m_hwnd, &topRight);
    RECT fr{};
    GetWindowRect(m_findHwnd, &fr);
    int fw = fr.right - fr.left;
    int fh = fr.bottom - fr.top;
    SetWindowPos(m_findHwnd, HWND_TOP, topRight.x - fw, topRight.y, fw, fh, SWP_NOACTIVATE);
}

void BrowserWindow::runFind(bool forward) {
    if (!m_findEdit) return;
    int len = GetWindowTextLengthW(m_findEdit);
    std::wstring q(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(m_findEdit, q.data(), len + 1);
    q.resize(static_cast<size_t>(len));
    if (auto* t = activeTab()) t->findText(q, forward, false);
}

void BrowserWindow::toggleCommandPalette() {
    if (m_cmdHwnd && IsWindowVisible(m_cmdHwnd)) {
        hideCommandPalette();
        return;
    }
    float s = dpiScale();
    int w = static_cast<int>(std::lround(540 * s));
    int h = static_cast<int>(std::lround(370 * s));
    if (!m_cmdHwnd) {
        m_cmdHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, kCmdWindowClass, L"Command Palette",
            WS_POPUP, 0, 0, w, h, m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_cmdHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

        constexpr DWORD kCornerPrefAttr = 33;
        constexpr DWORD kRoundCorner = 2;
        DwmSetWindowAttribute(m_cmdHwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));

        int pad = static_cast<int>(std::lround(14 * s));
        int editH = static_cast<int>(std::lround(26 * s));
        m_cmdEdit = CreateWindowExW(
            0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            pad, pad, w - pad * 2, editH, m_cmdHwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCmdEditId)), m_hInstance, nullptr);
        SendMessageW(m_cmdEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Type a command, tab, or lynxion:// route..."));
        if (m_editFont) SendMessageW(m_cmdEdit, WM_SETFONT, reinterpret_cast<WPARAM>(m_editFont), TRUE);
    }

    constexpr DWORD kImmersiveDarkMode = 20;
    BOOL useDark = m_state.settings().lightUi ? FALSE : TRUE;
    DwmSetWindowAttribute(m_cmdHwnd, kImmersiveDarkMode, &useDark, sizeof(useDark));

    POINT center{(m_clientWidth / 2), headerHeightPx() + 36};
    ClientToScreen(m_hwnd, &center);
    m_cmdAnimStartMs = GetTickCount64();
    m_cmdAnimActive = true;
    SetLayeredWindowAttributes(m_cmdHwnd, 0, 40, LWA_ALPHA);
    SetWindowPos(m_cmdHwnd, HWND_TOPMOST, center.x - w / 2, center.y, w, h, SWP_SHOWWINDOW);
    SetTimer(m_cmdHwnd, kCmdAnimTimerId, 15, nullptr);
    SetWindowTextW(m_cmdEdit, L"");
    populateCommandPalette(L"");
    SetFocus(m_cmdEdit);
    InvalidateRect(m_cmdHwnd, nullptr, FALSE);
}

void BrowserWindow::hideCommandPalette() {
    if (m_cmdHwnd) {
        KillTimer(m_cmdHwnd, kCmdAnimTimerId);
        m_cmdAnimActive = false;
        ShowWindow(m_cmdHwnd, SW_HIDE);
    }
    if (auto* t = activeTab()) t->focusContent();
}

void BrowserWindow::populateCommandPalette(const std::wstring& filter) {
    m_cmdItems.clear();
    m_cmdHoverIdx = 0;

    std::string qLow = wideToUtf8(filter);
    for (char& c : qLow) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    auto addItem = [&](const std::wstring& label, const std::wstring& shortcut, const std::string& action) {
        std::string low = wideToUtf8(label);
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!qLow.empty() && low.find(qLow) == std::string::npos) return;
        m_cmdItems.push_back({label, shortcut, action});
    };

    addItem(L"New Tab", L"Ctrl+T", "newtab");
    addItem(L"New Incognito Window", L"Ctrl+Shift+N", "incognito");
    if (m_state.settings().extraSplitView) addItem(L"Toggle Split View", L"Ctrl+Shift+S", "split");
    addItem(L"Toggle Dark / Light Appearance", L"", "theme");
    addItem(L"Open Shields & Adblock", L"", "shields");
    if (m_state.settings().extraReaderView) addItem(L"Toggle Reader View", L"Alt+R", "reader");
    addItem(L"Settings", L"Ctrl+,", "url:lynxion://settings");
    addItem(L"Experiments", L"", "url:lynxion://experiments");
    addItem(L"Profiles", L"", "url:lynxion://profiles");
    if (m_state.settings().extensionsEnabled) addItem(L"Extensions", L"", "url:lynxion://extensions");
    addItem(L"Bookmarks", L"", "url:lynxion://bookmarks");
    addItem(L"History", L"Ctrl+H", "url:lynxion://history");
    addItem(L"Downloads", L"Ctrl+J", "url:lynxion://downloads");
    addItem(L"About Nebulynx Lynxion v0.2.0", L"", "url:lynxion://about");

    for (const auto& t : m_tabs) {
        addItem(L"Tab: " + t->title(), L"Switch", "tab:" + std::to_string(t->id()));
    }
    if (!filter.empty()) {
        addItem(L"Go / Search: " + filter, L"Enter", "nav:" + wideToUtf8(filter));
    }
    if (m_cmdHwnd) InvalidateRect(m_cmdHwnd, nullptr, FALSE);
}

void BrowserWindow::paintCommandPalette() {
    if (!m_cmdHwnd || !m_d2dFactory) return;
    PAINTSTRUCT ps{};
    BeginPaint(m_cmdHwnd, &ps);
    RECT cr{};
    GetClientRect(m_cmdHwnd, &cr);
    int pxW = std::max<int>(1, cr.right - cr.left);
    int pxH = std::max<int>(1, cr.bottom - cr.top);
    float s = dpiScale();
    float wDip = pxW / s;
    float hDip = pxH / s;

    ID2D1HwndRenderTarget* rt = nullptr;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = static_cast<float>(m_dpi);
    props.dpiY = static_cast<float>(m_dpi);
    m_d2dFactory->CreateHwndRenderTarget(
        props, D2D1::HwndRenderTargetProperties(m_cmdHwnd, D2D1::SizeU(static_cast<UINT32>(pxW), static_cast<UINT32>(pxH))), &rt);
    if (rt) {
        bool light = m_state.settings().lightUi;
        UiPalette pal = getPalette(light, m_state.settings().accentColor, m_state.settings().accentTint, m_incognito);
        D2D1_COLOR_F bg = light ? rgb(249, 249, 251) : rgb(40, 40, 44);
        D2D1_COLOR_F inputBg = light ? rgb(238, 240, 246) : rgb(52, 52, 58);
        D2D1_COLOR_F border = light ? rgb(212, 214, 222) : rgb(66, 66, 72);
        D2D1_COLOR_F hoverBg = light ? rgb(230, 234, 244) : rgb(58, 60, 68);

        rt->BeginDraw();
        ID2D1SolidColorBrush* br = nullptr;
        rt->CreateSolidColorBrush(bg, &br);
        if (br) {
            rt->FillRectangle(D2D1::RectF(0, 0, wDip, hDip), br);
            br->SetColor(inputBg);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(10.0f, 10.0f, wDip - 10.0f, 44.0f), 8.0f, 8.0f), br);
            br->SetColor(pal.accent);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(10.0f, 10.0f, wDip - 10.0f, 44.0f), 8.0f, 8.0f), br, 1.0f);

            size_t maxShow = std::min<size_t>(m_cmdItems.size(), 9);
            float y = 52.0f;
            for (size_t i = 0; i < maxShow; ++i) {
                D2D1_RECT_F r = D2D1::RectF(8.0f, y, wDip - 8.0f, y + 32.0f);
                if (static_cast<int>(i) == m_cmdHoverIdx) {
                    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 7.0f, 7.0f);
                    br->SetColor(hoverBg);
                    rt->FillRoundedRectangle(rr, br);
                    if (m_cmdMouseInside) {
                        ID2D1RoundedRectangleGeometry* geom = nullptr;
                        if (SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(rr, &geom)) && geom) {
                            D2D1_GRADIENT_STOP stops[2]{
                                {0.0f, D2D1::ColorF(pal.accent.r, pal.accent.g, pal.accent.b, light ? 0.16f : 0.22f)},
                                {1.0f, D2D1::ColorF(0, 0, 0, 0.0f)},
                            };
                            ID2D1GradientStopCollection* gsc = nullptr;
                            if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &gsc)) && gsc) {
                                ID2D1RadialGradientBrush* rb = nullptr;
                                if (SUCCEEDED(rt->CreateRadialGradientBrush(
                                        D2D1::RadialGradientBrushProperties(m_cmdMouseDip, D2D1::Point2F(0, 0), 160.0f, 48.0f),
                                        gsc, &rb)) && rb) {
                                    rt->FillGeometry(geom, rb);
                                    rb->Release();
                                }
                                gsc->Release();
                            }
                            geom->Release();
                        }
                    }
                }
                if (m_tabTextFormat) {
                    br->SetColor(pal.textPrimary);
                    rt->DrawTextW(m_cmdItems[i].label.c_str(), static_cast<UINT32>(m_cmdItems[i].label.size()),
                        m_tabTextFormat, D2D1::RectF(r.left + 12.0f, r.top, r.right - 98.0f, r.bottom), br);
                }
                if (!m_cmdItems[i].shortcut.empty() && m_smallTextFormat) {
                    br->SetColor(pal.textMuted);
                    rt->DrawTextW(m_cmdItems[i].shortcut.c_str(), static_cast<UINT32>(m_cmdItems[i].shortcut.size()),
                        m_smallTextFormat, D2D1::RectF(r.right - 92.0f, r.top, r.right - 10.0f, r.bottom), br);
                }
                y += 34.0f;
            }
            br->SetColor(border);
            rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, wDip - 0.5f, hDip - 0.5f), br, 1.0f);
            br->Release();
        }
        rt->EndDraw();
        rt->Release();
    }
    EndPaint(m_cmdHwnd, &ps);
}

void BrowserWindow::executeSelectedCommand() {
    if (m_cmdHoverIdx < 0 || static_cast<size_t>(m_cmdHoverIdx) >= m_cmdItems.size()) return;
    std::string act = m_cmdItems[static_cast<size_t>(m_cmdHoverIdx)].action;
    hideCommandPalette();

    if (act == "newtab") openNewTab();
    else if (act == "incognito") openNewIncognitoWindow();
    else if (act == "split") toggleSplitView();
    else if (act == "theme") toggleUiTheme();
    else if (act == "shields") showShieldsPopover();
    else if (act == "reader") { if (auto* t = activeTab()) t->toggleReaderView(); }
    else if (act.rfind("url:", 0) == 0) openNewTab(act.substr(4));
    else if (act.rfind("tab:", 0) == 0) activateTabById(std::stoull(act.substr(4)));
    else if (act.rfind("nav:", 0) == 0) openNewTab(resolveOmniboxInput(utf8ToWide(act.substr(4)), m_state.settings()));
}

bool BrowserWindow::handleGlobalKey(const MSG& msg) {
    if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) return false;
    WPARAM vk = msg.wParam;

    if (m_cmdHwnd && IsWindowVisible(m_cmdHwnd)) {
        if (vk == VK_ESCAPE) { hideCommandPalette(); return true; }
        if (vk == VK_RETURN) { executeSelectedCommand(); return true; }
        if (vk == VK_DOWN || vk == VK_UP) {
            int cnt = static_cast<int>(std::min<size_t>(m_cmdItems.size(), 9));
            if (cnt > 0) {
                m_cmdHoverIdx = (vk == VK_DOWN)
                    ? (m_cmdHoverIdx + 1) % cnt
                    : (m_cmdHoverIdx - 1 + cnt) % cnt;
                InvalidateRect(m_cmdHwnd, nullptr, FALSE);
            }
            return true;
        }
    }
    if (m_findHwnd && IsWindowVisible(m_findHwnd)) {
        if (vk == VK_ESCAPE) { hideFindBar(); return true; }
        if (vk == VK_RETURN && GetFocus() == m_findEdit) {
            runFind((GetKeyState(VK_SHIFT) & 0x8000) == 0);
            return true;
        }
    }
    if (m_shieldsHwnd && IsWindowVisible(m_shieldsHwnd) && vk == VK_ESCAPE) {
        hideShieldsPopover();
        return true;
    }

    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

    if ((ctrl && vk == 'L') || (alt && vk == 'D')) { focusOmnibox(); return true; }
    if (ctrl && vk == 'K' && m_state.settings().extraCommandPalette) { toggleCommandPalette(); return true; }
    if (ctrl && vk == 'F') { toggleFindBar(); return true; }
    if (ctrl && vk == 'D') { toggleBookmarkForActiveTab(); return true; }
    if (ctrl && vk == 'H') { openNewTab("lynxion://history"); return true; }
    if (ctrl && vk == 'J') { openNewTab("lynxion://downloads"); return true; }
    if (ctrl && vk == VK_OEM_COMMA) { openNewTab("lynxion://settings"); return true; }
    if (alt && vk == 'R' && m_state.settings().extraReaderView) { if (auto* t = activeTab()) t->toggleReaderView(); return true; }
    if (ctrl && shift && vk == 'S' && m_state.settings().extraSplitView) { toggleSplitView(); return true; }
    if (ctrl && shift && vk == 'N') { openNewIncognitoWindow(); return true; }
    if (ctrl && shift && vk == 'T') { reopenLastClosedTab(); return true; }
    if (ctrl && vk == 'S') { saveActivePageAs(); return true; }
    if (ctrl && vk == 'P') { printActivePage(); return true; }
    if (ctrl && vk == 'U') { viewActivePageSource(); return true; }
    if (ctrl && vk == 'T') { openNewTab(); return true; }
    if (ctrl && vk == 'W') { if (auto* t = activeTab()) closeTabById(t->id()); return true; }
    if (ctrl && vk == VK_TAB) { cycleTab(!shift); return true; }
    if ((ctrl && vk == 'R') || vk == VK_F5) { if (auto* t = activeTab()) t->reload(); return true; }
    if (alt && vk == VK_LEFT) { if (auto* t = activeTab()) t->goBack(); return true; }
    if (alt && vk == VK_RIGHT) { if (auto* t = activeTab()) t->goForward(); return true; }
    if (vk == VK_F12 || (ctrl && shift && vk == 'I')) { if (auto* t = activeTab()) t->openInspector(); return true; }
    if (ctrl && (vk == VK_OEM_PLUS || vk == VK_ADD)) { if (auto* t = activeTab()) t->setZoom(t->zoom() + 0.1); return true; }
    if (ctrl && (vk == VK_OEM_MINUS || vk == VK_SUBTRACT)) { if (auto* t = activeTab()) t->setZoom(t->zoom() - 0.1); return true; }
    if (ctrl && (vk == '0' || vk == VK_NUMPAD0)) { if (auto* t = activeTab()) t->setZoom(1.0); return true; }
    return false;
}

void BrowserWindow::onTabStateChanged(uint64_t tabId) {
    if (auto* tab = activeTab(); tab && tab->id() == tabId) {
        syncAddressBarFromActiveTab();
        updateWindowTitle();
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::onTabFaviconDiscovered(uint64_t, const std::string& pageUrl, const std::string& iconUrl) {
    std::string host = FaviconCache::hostFromUrl(pageUrl);
    if (host.empty()) return;
    std::vector<uint8_t> dummy;
    if (m_favicons.getOrFetch(host, iconUrl, dummy)) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

WKPageRef BrowserWindow::onTabCreateNew(WKPageConfigurationRef config) {
    auto tab = std::make_unique<WebKitTab>(
        m_nextTabId++, m_hwnd, m_engine.get(), config, primaryTabRectPx(), dpiScale(), this);
    WKPageRef newPage = tab->page();
    WKRetain(newPage);
    m_tabs.push_back(std::move(tab));
    m_activeIndex = m_tabs.size() - 1;
    updateLayout();
    layoutAllWebViews();
    syncAddressBarFromActiveTab();
    updateWindowTitle();
    InvalidateRect(m_hwnd, nullptr, FALSE);
    return newPage;
}

void BrowserWindow::onTabCloseRequested(uint64_t tabId) {
    closeTabById(tabId);
}

void BrowserWindow::onTabUnhandledKey(const MSG& msg) {
    handleGlobalKey(msg);
}

void BrowserWindow::onDownloadUpdated() {
    m_hasSessionDownload = true;
    size_t curCount = m_state.downloads().size();
    bool newStarted = (curCount > m_lastDownloadCount);
    m_lastDownloadCount = curCount;
    updateLayout();
    InvalidateRect(m_hwnd, nullptr, FALSE);
    if (newStarted && !(m_downloadsHwnd && IsWindowVisible(m_downloadsHwnd))) {
        showDownloadsPopover();
    } else if (m_downloadsHwnd && IsWindowVisible(m_downloadsHwnd)) {
        refreshDownloadsPopover();
    }
}

void BrowserWindow::onTabResponsivenessChanged(uint64_t tabId, bool responsive) {
    if (!responsive) {
        if (std::find(m_hangingTabIds.begin(), m_hangingTabIds.end(), tabId) == m_hangingTabIds.end()) {
            m_hangingTabIds.push_back(tabId);
        }
        showHangingSitePopup();
    } else {
        m_hangingTabIds.erase(std::remove(m_hangingTabIds.begin(), m_hangingTabIds.end(), tabId), m_hangingTabIds.end());
        if (m_hangingTabIds.empty()) hideHangingSitePopup();
        else if (m_hangHwnd && IsWindowVisible(m_hangHwnd)) InvalidateRect(m_hangHwnd, nullptr, FALSE);
    }
}

void BrowserWindow::onMagnetOrTorrentRequested(const std::string& url) {
    HWND mainHwnd = m_hwnd;
    ParallelDownloader::startTorrentOrMagnet(
        &m_state,
        url,
        [mainHwnd]() { if (IsWindow(mainHwnd)) PostMessageW(mainHwnd, WM_APP_DOWNLOAD_PING, 0, 0); },
        [](const std::wstring&) {});
}

void BrowserWindow::showHangingSitePopup() {
    if (m_hangingTabIds.empty()) return;
    float s = dpiScale();
    int w = static_cast<int>(std::lround(340.0f * s));
    int h = static_cast<int>(std::lround(124.0f * s));
    POINT anchor{m_clientWidth - static_cast<int>(std::lround(18.0f * s)) - w, headerHeightPx() + static_cast<int>(std::lround(10.0f * s))};
    ClientToScreen(m_hwnd, &anchor);
    if (!m_hangHwnd) {
        m_hangHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kHangWindowClass, L"Unresponsive Site",
            WS_POPUP, anchor.x, anchor.y, w, h, m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_hangHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        constexpr DWORD kCornerPrefAttr = 33;
        constexpr DWORD kRoundCorner = 2;
        DwmSetWindowAttribute(m_hangHwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
    }
    SetWindowPos(m_hangHwnd, HWND_TOPMOST, anchor.x, anchor.y, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    InvalidateRect(m_hangHwnd, nullptr, FALSE);
}

void BrowserWindow::hideHangingSitePopup() {
    if (m_hangHwnd && IsWindowVisible(m_hangHwnd)) ShowWindow(m_hangHwnd, SW_HIDE);
}

void BrowserWindow::paintHangingSitePopup() {
    if (!m_hangHwnd || !m_d2dFactory) return;
    PAINTSTRUCT ps{};
    BeginPaint(m_hangHwnd, &ps);
    RECT cr{};
    GetClientRect(m_hangHwnd, &cr);
    int pxW = std::max<int>(1, cr.right - cr.left);
    int pxH = std::max<int>(1, cr.bottom - cr.top);
    float s = dpiScale();
    float wDip = pxW / s;
    float hDip = pxH / s;

    ID2D1HwndRenderTarget* rt = nullptr;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = static_cast<float>(m_dpi);
    props.dpiY = static_cast<float>(m_dpi);
    m_d2dFactory->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(m_hangHwnd, D2D1::SizeU(pxW, pxH)), &rt);
    if (rt) {
        bool light = m_state.settings().lightUi;
        UiPalette pal = getPalette(light, m_state.settings().accentColor, m_state.settings().accentTint, m_incognito);
        rt->BeginDraw();
        ID2D1SolidColorBrush* br = nullptr;
        rt->CreateSolidColorBrush(light ? rgb(249, 249, 252) : rgb(40, 40, 44), &br);
        if (br) {
            rt->FillRectangle(D2D1::RectF(0, 0, wDip, hDip), br);
            br->SetColor(rgb(245, 158, 11));
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(22.0f, 24.0f), 6.0f, 6.0f), br);
            if (m_tabTextFormat) {
                br->SetColor(pal.textPrimary);
                rt->DrawTextW(L"Page(s) Unresponsive", 20, m_tabTextFormat, D2D1::RectF(36.0f, 12.0f, wDip - 14.0f, 34.0f), br);
            }
            std::wstring siteNames;
            for (size_t i = 0; i < m_hangingTabIds.size(); ++i) {
                if (auto* t = findTabById(m_hangingTabIds[i])) {
                    if (!siteNames.empty()) siteNames += L", ";
                    siteNames += t->title().empty() ? formatCleanHostW(t->url()) : t->title();
                }
            }
            if (siteNames.empty()) siteNames = L"Active web page is hanging";
            if (m_smallTextFormat) {
                br->SetColor(pal.textMuted);
                rt->DrawTextW(siteNames.c_str(), static_cast<UINT32>(siteNames.size()), m_smallTextFormat,
                    D2D1::RectF(16.0f, 38.0f, wDip - 16.0f, 70.0f), br);
            }
            m_hangWaitBtn = D2D1::RectF(wDip - 178.0f, hDip - 40.0f, wDip - 98.0f, hDip - 12.0f);
            m_hangReloadBtn = D2D1::RectF(wDip - 90.0f, hDip - 40.0f, wDip - 14.0f, hDip - 12.0f);
            br->SetColor(pal.pillBg);
            rt->FillRoundedRectangle(D2D1::RoundedRect(m_hangWaitBtn, 14.0f, 14.0f), br);
            br->SetColor(pal.accent);
            rt->FillRoundedRectangle(D2D1::RoundedRect(m_hangReloadBtn, 14.0f, 14.0f), br);
            if (m_smallTextFormat) {
                br->SetColor(pal.textPrimary);
                rt->DrawTextW(L"Wait", 4, m_smallTextFormat, m_hangWaitBtn, br);
                br->SetColor(rgb(255, 255, 255));
                rt->DrawTextW(L"Reload", 6, m_smallTextFormat, m_hangReloadBtn, br);
            }
            br->SetColor(pal.pillBorder);
            rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, wDip - 0.5f, hDip - 0.5f), br, 1.0f);
            br->Release();
        }
        rt->EndDraw();
        rt->Release();
    }
    EndPaint(m_hangHwnd, &ps);
}

void BrowserWindow::populateOmniboxSuggestions(const std::wstring& query) {
    m_omniSuggestions.clear();
    m_omniHoverIdx = 0;

    std::string qUtf8 = wideToUtf8(query);
    std::string qLow = qUtf8;
    for (char& c : qLow) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    auto addSug = [&](const std::wstring& title, const std::wstring& url, const std::wstring& kind) {
        for (const auto& ex : m_omniSuggestions) if (ex.url == url) return;
        if (m_omniSuggestions.size() < 7) m_omniSuggestions.push_back({title, url, kind});
    };

    if (!qUtf8.empty()) {
        std::wstring cleanUrl = utf8ToWide(resolveOmniboxInput(query, m_state.settings()));
        bool looksUrl = (qUtf8.find("://") != std::string::npos || qUtf8.find('.') != std::string::npos);
        addSug(looksUrl ? query : (L"Search " + searchEngineDisplayNameW(m_state.settings().searchEngine) + L": " + query),
               cleanUrl, looksUrl ? L"Navigate" : L"Search");
    }

    // Matching bookmarks
    for (const auto& bm : m_state.bookmarks()) {
        std::string hay = bm.title + " " + bm.url;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (qLow.empty() || hay.find(qLow) != std::string::npos) {
            addSug(utf8ToWide(bm.title), utf8ToWide(bm.url), L"Bookmark");
        }
    }

    // Matching history
    for (const auto& h : m_state.history()) {
        std::string hay = h.title + " " + h.url;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (qLow.empty() || hay.find(qLow) != std::string::npos) {
            addSug(utf8ToWide(h.title.empty() ? h.url : h.title), utf8ToWide(h.url), L"History");
        }
    }

    // Matching internal lynxion:// routes
    static const std::pair<const char*, const char*> kRoutes[] = {
        {"Settings", "lynxion://settings"},
        {"Experiments", "lynxion://experiments"},
        {"Shields & Adblock", "lynxion://shields"},
        {"History", "lynxion://history"},
        {"Bookmarks", "lynxion://bookmarks"},
        {"Downloads", "lynxion://downloads"},
        {"Profiles", "lynxion://profiles"},
    };
    for (const auto& [lbl, rurl] : kRoutes) {
        std::string hay = std::string(lbl) + " " + rurl;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!qLow.empty() && hay.find(qLow) != std::string::npos) {
            addSug(utf8ToWide(lbl), utf8ToWide(rurl), L"Lynxion");
        }
    }

    // Async Live Search Engine Suggestions (when typed query doesn't look like a URL)
    uint64_t seq = ++m_omniQuerySeq;
    m_lastOmniQuery = query;
    bool looksUrl = (qUtf8.find("://") != std::string::npos || qUtf8.find('.') != std::string::npos);
    if (m_state.settings().searchSuggestions && !m_incognito && qUtf8.size() >= 2 && !looksUrl) {
        HWND mainHwnd = m_hwnd;
        std::wstring wQueryCopy = query;
        std::thread([mainHwnd, seq, qUtf8, wQueryCopy]() {
            auto* res = new SearchSuggestResult();
            res->seq = seq;
            res->query = wQueryCopy;

            std::string enc;
            for (unsigned char c : qUtf8) {
                if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') enc.push_back(static_cast<char>(c));
                else if (c == ' ') enc.push_back('+');
                else {
                    char b[4];
                    snprintf(b, sizeof(b), "%%%02X", c);
                    enc += b;
                }
            }
            std::wstring path = L"/ac/?q=" + utf8ToWide(enc) + L"&type=list";
            HINTERNET hSes = WinHttpOpen(L"Lynxion/0.2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
            if (hSes) {
                WinHttpSetTimeouts(hSes, 1500, 1500, 2000, 2500);
                if (HINTERNET hCon = WinHttpConnect(hSes, L"duckduckgo.com", INTERNET_DEFAULT_HTTPS_PORT, 0)) {
                    if (HINTERNET hReq = WinHttpOpenRequest(hCon, L"GET", path.c_str(), nullptr, nullptr, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)) {
                        std::string body;
                        if (WinHttpSendRequest(hReq, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(hReq, nullptr)) {
                            DWORD avail = 0;
                            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0 && body.size() < 65536) {
                                std::string chunk(avail, '\0');
                                DWORD read = 0;
                                if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) break;
                                body.append(chunk.data(), read);
                            }
                        }
                        json::Value arr;
                        if (!body.empty() && json::parse(body, arr) && arr.isArray() && arr.asArray().size() >= 2 &&
                            arr.asArray()[1].isArray()) {
                            for (const auto& sItem : arr.asArray()[1].asArray()) {
                                if (sItem.isString() && !sItem.asString().empty()) {
                                    res->terms.push_back(utf8ToWide(sItem.asString()));
                                    if (res->terms.size() >= 4) break;
                                }
                            }
                        }
                        WinHttpCloseHandle(hReq);
                    }
                    WinHttpCloseHandle(hCon);
                }
                WinHttpCloseHandle(hSes);
            }
            if (!IsWindow(mainHwnd) || !PostMessageW(mainHwnd, WM_APP_SEARCH_SUGGEST, 0, reinterpret_cast<LPARAM>(res))) {
                delete res;
            }
        }).detach();
    }
}

void BrowserWindow::showOmniboxSuggestions() {
    if (m_omniSuggestions.empty()) { hideOmniboxSuggestions(); return; }
    float s = dpiScale();
    int w = std::max<int>(280, static_cast<int>(std::lround((m_searchPillRect.right - m_searchPillRect.left) * s)));
    int h = static_cast<int>(std::lround((12.0f + m_omniSuggestions.size() * 38.0f) * s));
    POINT pt{static_cast<LONG>(std::lround(m_searchPillRect.left * s)), static_cast<LONG>(std::lround((m_searchPillRect.bottom + 4.0f) * s))};
    ClientToScreen(m_hwnd, &pt);

    if (!m_omniPopupHwnd) {
        m_omniPopupHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kOmniPopupClass, L"",
            WS_POPUP, pt.x, pt.y, w, h, m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_omniPopupHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        constexpr DWORD kCornerPrefAttr = 33;
        constexpr DWORD kRoundCorner = 2;
        DwmSetWindowAttribute(m_omniPopupHwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
    }
    SetWindowPos(m_omniPopupHwnd, HWND_TOPMOST, pt.x, pt.y, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    InvalidateRect(m_omniPopupHwnd, nullptr, FALSE);
}

void BrowserWindow::hideOmniboxSuggestions() {
    if (m_omniPopupHwnd && IsWindowVisible(m_omniPopupHwnd)) ShowWindow(m_omniPopupHwnd, SW_HIDE);
}

void BrowserWindow::acceptOmniboxSuggestion(int idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= m_omniSuggestions.size()) return;
    std::string target = wideToUtf8(m_omniSuggestions[static_cast<size_t>(idx)].url);
    hideOmniboxSuggestions();
    if (m_searchEdit) ShowWindow(m_searchEdit, SW_HIDE);
    if (auto* tab = activeTab()) {
        tab->loadUrl(target);
        tab->focusContent();
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void BrowserWindow::paintOmniboxSuggestions() {
    if (!m_omniPopupHwnd || !m_d2dFactory) return;
    PAINTSTRUCT ps{};
    BeginPaint(m_omniPopupHwnd, &ps);
    RECT cr{};
    GetClientRect(m_omniPopupHwnd, &cr);
    int pxW = std::max<int>(1, cr.right - cr.left);
    int pxH = std::max<int>(1, cr.bottom - cr.top);
    float s = dpiScale();
    float wDip = pxW / s;
    float hDip = pxH / s;

    ID2D1HwndRenderTarget* rt = nullptr;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = static_cast<float>(m_dpi);
    props.dpiY = static_cast<float>(m_dpi);
    m_d2dFactory->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(m_omniPopupHwnd, D2D1::SizeU(pxW, pxH)), &rt);
    if (rt) {
        bool light = m_state.settings().lightUi;
        UiPalette pal = getPalette(light, m_state.settings().accentColor, m_state.settings().accentTint, m_incognito);
        D2D1_COLOR_F bg = light ? rgb(249, 249, 251) : rgb(40, 40, 44);
        D2D1_COLOR_F hoverBg = light ? rgb(230, 234, 244) : rgb(58, 60, 68);
        rt->BeginDraw();
        ID2D1SolidColorBrush* br = nullptr;
        rt->CreateSolidColorBrush(bg, &br);
        if (br) {
            rt->FillRectangle(D2D1::RectF(0, 0, wDip, hDip), br);
            float y = 6.0f;
            for (size_t i = 0; i < m_omniSuggestions.size(); ++i) {
                D2D1_RECT_F r = D2D1::RectF(6.0f, y, wDip - 6.0f, y + 36.0f);
                if (static_cast<int>(i) == m_omniHoverIdx) {
                    br->SetColor(hoverBg);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(r, 7.0f, 7.0f), br);
                }
                if (m_tabTextFormat) {
                    br->SetColor(pal.textPrimary);
                    rt->DrawTextW(m_omniSuggestions[i].title.c_str(), static_cast<UINT32>(m_omniSuggestions[i].title.size()),
                        m_tabTextFormat, D2D1::RectF(r.left + 10.0f, r.top + 2.0f, r.right - 74.0f, r.top + 20.0f), br);
                }
                if (m_omniSubFormat) {
                    br->SetColor(pal.textMuted);
                    rt->DrawTextW(m_omniSuggestions[i].url.c_str(), static_cast<UINT32>(m_omniSuggestions[i].url.size()),
                        m_omniSubFormat, D2D1::RectF(r.left + 10.0f, r.top + 19.0f, r.right - 74.0f, r.bottom - 2.0f), br);
                }
                if (m_smallTextFormat) {
                    br->SetColor(pal.accent);
                    rt->DrawTextW(m_omniSuggestions[i].kind.c_str(), static_cast<UINT32>(m_omniSuggestions[i].kind.size()),
                        m_smallTextFormat, D2D1::RectF(r.right - 70.0f, r.top, r.right - 10.0f, r.bottom), br);
                }
                y += 38.0f;
            }
            br->SetColor(pal.pillBorder);
            rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, wDip - 0.5f, hDip - 0.5f), br, 1.0f);
            br->Release();
        }
        rt->EndDraw();
        rt->Release();
    }
    EndPaint(m_omniPopupHwnd, &ps);
}

void BrowserWindow::showMediaPlayerPopover() {
    if (m_mediaHwnd && IsWindowVisible(m_mediaHwnd)) {
        hideMediaPlayerPopover();
        return;
    }
    if (!m_engine) return;
    hideShieldsPopover();
    hideDownloadsPopover();

    float s = dpiScale();
    int w = static_cast<int>(std::lround(340.0f * s));
    int h = static_cast<int>(std::lround(284.0f * s));

    POINT anchor{};
    bool found = false;
    for (const auto& t : m_hitTargets) {
        if (t.zone == HitZone::MediaPlayerBtn || t.zone == HitZone::Adblock) {
            anchor.x = static_cast<LONG>(std::lround(t.rect.right * s));
            anchor.y = static_cast<LONG>(std::lround((t.rect.bottom + 6.0f) * s));
            found = true;
            if (t.zone == HitZone::MediaPlayerBtn) break;
        }
    }
    if (!found) {
        anchor.x = static_cast<LONG>(std::lround((m_clientWidth / s - 120.0f) * s));
        anchor.y = static_cast<LONG>(std::lround(44.0f * s));
    }
    ClientToScreen(m_hwnd, &anchor);
    int x = anchor.x - w;
    int y = anchor.y;

    if (!m_mediaHwnd) {
        m_mediaHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kMediaWindowClass, L"Lynxion Media Player",
            WS_POPUP | WS_CLIPCHILDREN, x, y, w, h, m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_mediaHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        constexpr DWORD kCornerPrefAttr = 33;
        constexpr DWORD kRoundCorner = 2;
        DwmSetWindowAttribute(m_mediaHwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
        WKPageConfigurationRef conf = m_engine->createPageConfiguration();
        m_mediaTab = std::make_unique<WebKitTab>(
            999996, m_mediaHwnd, m_engine.get(), conf, RECT{0, 0, w, h}, s, this, true);
        WKRelease(conf);
    }
    applyPopupGlass(m_mediaHwnd);

    SetWindowPos(m_mediaHwnd, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);
    auto showWithState = [this, w, h](const std::string& title, const std::string& src, bool playing, double ct, double dur, bool muted, double vol) {
        if (!m_mediaTab) return;
        m_mediaTab->setBounds(RECT{0, 0, w, h});
        m_mediaTab->setScaleFactor(dpiScale());
        m_mediaTab->loadRawHtml(
            buildMediaPlayerPopupHtml(m_state, title, src, playing, ct, dur, muted, vol),
            L"lynxion://media-popup", L"Media Player");
        m_mediaTab->show(RECT{0, 0, w, h});
        m_mediaTab->applyBrowserTheme(m_state.settings().lightUi);
    };

    WebKitTab* targetTab = activeTab();
    m_mediaTargetTabId = targetTab ? targetTab->id() : 0;
    std::string initTitle = targetTab ? wideToUtf8(targetTab->title()) : "";
    std::string initUrl = targetTab ? wideToUtf8(targetTab->url()) : "";
    showWithState(initTitle, initUrl, false, 0.0, 0.0, false, 0.8);

    // Inspect active tab first, and also scan other tabs to detect whichever tab has playing media
    for (const auto& t : m_tabs) {
        uint64_t tid = t->id();
        t->evalJs("window.__lynxionMediaQuery ? window.__lynxionMediaQuery('status') : ''",
            [this, tid, showWithState](const std::string& rawJson) {
                json::Value info;
                if (!rawJson.empty() && json::parse(rawJson, info) && info.isObject() &&
                    info.get("hasMedia") && info.get("hasMedia")->asBool(false)) {
                    bool playing = info.get("playing") && info.get("playing")->asBool(false);
                    if (playing || m_mediaTargetTabId == 0 || m_mediaTargetTabId == tid) {
                        m_mediaTargetTabId = tid;
                        std::string tt = info.get("title") ? info.get("title")->asString() : "";
                        std::string vs = info.get("videoSrc") ? info.get("videoSrc")->asString() : "";
                        if (vs.empty() && info.get("host")) vs = info.get("host")->asString();
                        double ct = info.get("currentTime") ? info.get("currentTime")->asNumber(0.0) : 0.0;
                        double dur = info.get("duration") ? info.get("duration")->asNumber(0.0) : 0.0;
                        bool mut = info.get("muted") ? info.get("muted")->asBool(false) : false;
                        double vol = info.get("volume") ? info.get("volume")->asNumber(0.8) : 0.8;
                        if (m_mediaHwnd && IsWindowVisible(m_mediaHwnd)) {
                            showWithState(tt, vs, playing, ct, dur, mut, vol);
                        }
                    }
                }
            });
    }
    SetForegroundWindow(m_mediaHwnd);
}

void BrowserWindow::hideMediaPlayerPopover() {
    if (m_mediaHwnd && IsWindowVisible(m_mediaHwnd)) ShowWindow(m_mediaHwnd, SW_HIDE);
}

void BrowserWindow::controlActiveMedia(const std::string& action, double volumeVal) {
    WebKitTab* tab = findTabById(m_mediaTargetTabId);
    if (!tab) tab = activeTab();
    if (!tab) return;
    std::string js;
    if (action == "toggle") {
        js = "if(window.__lynxionMediaQuery) window.__lynxionMediaQuery('toggle'); else { const m=document.querySelector('video,audio'); if(m) (m.paused?m.play():m.pause()); }";
    } else if (action == "seekBack") {
        js = "if(window.__lynxionMediaQuery) window.__lynxionMediaQuery('back'); else document.querySelectorAll('video,audio').forEach(m=>{try{m.currentTime=Math.max(0,m.currentTime-10);}catch(e){}});";
    } else if (action == "seekFwd") {
        js = "if(window.__lynxionMediaQuery) window.__lynxionMediaQuery('fwd'); else document.querySelectorAll('video,audio').forEach(m=>{try{m.currentTime+=10;}catch(e){}});";
    } else if (action == "mute") {
        js = "if(window.__lynxionMediaQuery) window.__lynxionMediaQuery('mute'); else document.querySelectorAll('video,audio').forEach(m=>{try{m.muted=!m.muted;}catch(e){}});";
    } else if (action == "volume") {
        js = "if(window.__lynxionMediaQuery) window.__lynxionMediaQuery('volume'," + std::to_string(std::clamp(volumeVal, 0.0, 1.0)) + "); else document.querySelectorAll('video,audio').forEach(m=>{try{m.volume=" + std::to_string(std::clamp(volumeVal, 0.0, 1.0)) + ";}catch(e){}});";
    } else if (action == "openPopup") {
        showMediaPlayerPopover();
        return;
    }
    if (!js.empty()) tab->evalJs(js);
}

void BrowserWindow::triggerMediaDownloader() {
    auto* tab = activeTab();
    if (!tab || !m_engine) return;
    hideShieldsPopover();
    hideDownloadsPopover();

    std::string pageUrl = wideToUtf8(tab->url());
    std::string pageTitle = wideToUtf8(tab->title());
    float s = dpiScale();
    int w = static_cast<int>(std::lround(350.0f * s));
    int h = static_cast<int>(std::lround(300.0f * s));

    POINT anchor{};
    bool found = false;
    for (const auto& t : m_hitTargets) {
        if (t.zone == HitZone::MediaDownloadBtn || t.zone == HitZone::Adblock) {
            anchor.x = static_cast<LONG>(std::lround(t.rect.right * s));
            anchor.y = static_cast<LONG>(std::lround((t.rect.bottom + 6.0f) * s));
            found = true;
            if (t.zone == HitZone::MediaDownloadBtn) break;
        }
    }
    if (!found) {
        anchor.x = static_cast<LONG>(std::lround((m_clientWidth / s - 140.0f) * s));
        anchor.y = static_cast<LONG>(std::lround(44.0f * s));
    }
    ClientToScreen(m_hwnd, &anchor);
    int x = anchor.x - w;
    int y = anchor.y;

    if (!m_mediaHwnd) {
        m_mediaHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kMediaWindowClass, L"Lynxion Media Downloader",
            WS_POPUP | WS_CLIPCHILDREN, x, y, w, h, m_hwnd, nullptr, m_hInstance, nullptr);
        SetWindowLongPtrW(m_mediaHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        constexpr DWORD kCornerPrefAttr = 33;
        constexpr DWORD kRoundCorner = 2;
        DwmSetWindowAttribute(m_mediaHwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
        WKPageConfigurationRef conf = m_engine->createPageConfiguration();
        m_mediaTab = std::make_unique<WebKitTab>(
            999996, m_mediaHwnd, m_engine.get(), conf, RECT{0, 0, w, h}, s, this, true);
        WKRelease(conf);
    }
    applyPopupGlass(m_mediaHwnd);
    SetWindowPos(m_mediaHwnd, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);

    tab->evalJs("window.__lynxionExtractMediaList ? window.__lynxionExtractMediaList() : ''",
        [this, pageTitle, pageUrl, w, h](const std::string& raw) {
            if (!m_mediaTab) return;
            std::string optsJson = "[]";
            std::string titleUse = pageTitle;
            json::Value parsed;
            if (!raw.empty() && json::parse(raw, parsed) && parsed.isObject()) {
                if (const auto* pt = parsed.get("pageTitle"); pt && pt->isString() && !pt->asString().empty()) {
                    titleUse = pt->asString();
                }
                if (const auto* opts = parsed.get("options"); opts && opts->isArray()) {
                    optsJson = json::dump(*opts, 0);
                }
            }
            m_mediaTab->setBounds(RECT{0, 0, w, h});
            m_mediaTab->setScaleFactor(dpiScale());
            m_mediaTab->loadRawHtml(
                buildMediaDownloaderPopupHtml(m_state, titleUse, pageUrl, optsJson),
                L"lynxion://media-downloader", L"Media Downloader");
            m_mediaTab->show(RECT{0, 0, w, h});
            m_mediaTab->applyBrowserTheme(m_state.settings().lightUi);
        });
    SetForegroundWindow(m_mediaHwnd);
}

void BrowserWindow::openNewIncognitoWindow() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    ShellExecuteW(m_hwnd, L"open", exePath, L"--incognito", nullptr, SW_SHOWNORMAL);
}

void BrowserWindow::saveActivePageAs() {
    auto* tab = activeTab();
    if (!tab) return;
    wchar_t fileBuf[MAX_PATH] = L"page.html";
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = L"HTML Page (*.html)\0*.html\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrDefExt = L"html";
    if (!GetSaveFileNameW(&ofn)) return;
    std::wstring destPath = fileBuf;
    tab->fetchMainFrameSource([destPath](const std::string& htmlSrc) {
        writeFileUtf8(destPath, htmlSrc);
    });
}

void BrowserWindow::saveImageFromActiveTab() {
    auto* tab = activeTab();
    if (!tab) return;
    tab->evalJs("window.__lynxionLastImgUrl || ''", [this](const std::string& imgUrl) {
        if (imgUrl.empty()) return;
        wchar_t fileBuf[MAX_PATH] = L"image.png";
        size_t sl = imgUrl.find_last_of('/');
        if (sl != std::string::npos && sl + 1 < imgUrl.size()) {
            std::wstring tail = utf8ToWide(imgUrl.substr(sl + 1));
            size_t q = tail.find_first_of(L"?#");
            if (q != std::string::npos) tail = tail.substr(0, q);
            if (!tail.empty() && tail.size() < 120) wcsncpy_s(fileBuf, tail.c_str(), _TRUNCATE);
        }
        OPENFILENAMEW ofn{sizeof(ofn)};
        ofn.hwndOwner = m_hwnd;
        ofn.lpstrFilter = L"Images\0*.png;*.jpg;*.jpeg;*.webp;*.gif\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = fileBuf;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&ofn)) return;
        HWND mainHwnd = m_hwnd;
        ParallelDownloader::startDownload(&m_state, imgUrl, fileBuf, [mainHwnd]() {
            if (IsWindow(mainHwnd)) PostMessageW(mainHwnd, WM_APP_DOWNLOAD_PING, 0, 0);
        });
    });
}

void BrowserWindow::viewActivePageSource() {
    auto* tab = activeTab();
    if (!tab) return;
    tab->fetchMainFrameSource([this](const std::string& src) {
        std::string escaped;
        escaped.reserve(src.size() + 128);
        for (char c : src) {
            if (c == '&') escaped += "&amp;";
            else if (c == '<') escaped += "&lt;";
            else if (c == '>') escaped += "&gt;";
            else escaped.push_back(c);
        }
        openNewTab();
        if (auto* nt = activeTab()) {
            nt->loadRawHtml(
                "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Page Source</title>"
                "<style>body{margin:0;padding:16px;background:#18181b;color:#e4e4e7;font-family:Consolas,monospace;font-size:13px;line-height:1.5;white-space:pre-wrap;word-break:break-word;user-select:text;}</style>"
                "</head><body>" + escaped + "</body></html>",
                L"lynxion://source", L"Page Source");
        }
    });
}

void BrowserWindow::printActivePage() {
    if (auto* tab = activeTab()) tab->evalJs("window.print();");
}

void BrowserWindow::launchUpdaterExe(bool autoInstall) {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring updPath = (std::filesystem::path(exePath).parent_path() / L"lynxion-updater.exe").wstring();
    ShellExecuteW(m_hwnd, L"open", updPath.c_str(), autoInstall ? L"--install" : L"", nullptr, SW_SHOWNORMAL);
}

void BrowserWindow::checkForUpdatesAsync(bool autoLaunchUpdater) {
    HWND hwnd = m_hwnd;
    std::thread([hwnd, autoLaunchUpdater]() {
        auto* out = new UpdateCheckResult();
        out->autoLaunch = autoLaunchUpdater;

        HINTERNET hSes = WinHttpOpen(L"Lynxion/0.2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (hSes) {
            WinHttpSetTimeouts(hSes, 4000, 5000, 5000, 10000);
            HINTERNET hCon = WinHttpConnect(hSes, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (hCon) {
                HINTERNET hReq = WinHttpOpenRequest(hCon, L"GET", L"/repos/NebulynxTechnologies/browser/releases/latest",
                    nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                if (hReq) {
                    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
                    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));
                    const wchar_t* hdrs = L"Accept: application/vnd.github+json\r\n";
                    if (WinHttpSendRequest(hReq, hdrs, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                        WinHttpReceiveResponse(hReq, nullptr)) {
                        DWORD status = 0, sz = sizeof(status);
                        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
                        if (status >= 200 && status < 300) {
                            std::string body;
                            DWORD avail = 0;
                            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                                std::string chunk(avail, '\0');
                                DWORD read = 0;
                                if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) break;
                                body.append(chunk.data(), read);
                            }
                            json::Value doc;
                            if (json::parse(body, doc) && doc.isObject()) {
                                out->checkedOk = true;
                                if (const auto* t = doc.get("tag_name")) out->latestVersion = t->asString();
                                auto parseV = [](const std::string& r) {
                                    std::array<int, 3> v{0, 0, 0};
                                    size_t i = 0;
                                    while (i < r.size() && (r[i] == 'v' || r[i] == 'V')) ++i;
                                    for (int p = 0; p < 3 && i < r.size(); ++p) {
                                        int n = 0;
                                        while (i < r.size() && r[i] >= '0' && r[i] <= '9') { n = n * 10 + (r[i] - '0'); ++i; }
                                        v[static_cast<size_t>(p)] = n;
                                        if (i < r.size() && r[i] == '.') ++i; else break;
                                    }
                                    return v;
                                };
                                auto lat = parseV(out->latestVersion);
                                auto cur = parseV(kLynxionVersion);
                                out->updateAvailable = (lat > cur);
                                out->msg = out->updateAvailable
                                    ? ("Update available on GitHub: " + out->latestVersion)
                                    : ("Lynxion v" + std::string(kLynxionVersion) + " is up to date.");
                            }
                        } else if (status == 404) {
                            out->checkedOk = true;
                            out->msg = "No releases published yet at NebulynxTechnologies/browser.";
                        } else {
                            out->msg = "GitHub Releases returned HTTP " + std::to_string(status);
                        }
                    }
                    WinHttpCloseHandle(hReq);
                }
                WinHttpCloseHandle(hCon);
            }
            WinHttpCloseHandle(hSes);
        }
        if (out->msg.empty()) out->msg = "Could not reach GitHub Releases API.";

        if (!IsWindow(hwnd) || !PostMessageW(hwnd, WM_APP_UPDATE_RESULT, 0, reinterpret_cast<LPARAM>(out))) {
            delete out;
        }
    }).detach();
}

void BrowserWindow::onBridgeMessage(
    WKPageRef sourcePage, const json::Value& payload, WKCompletionListenerRef reply) {

    auto finishReply = [&](const std::string& respStr) {
        if (!reply) return;
        WKStringRef s = WKStringCreateWithUTF8CString(respStr.c_str());
        WKCompletionListenerComplete(reply, s);
        WKRelease(s);
    };

    if (!payload.isObject()) { finishReply(""); return; }
    std::string type = payload.get("type") ? payload.get("type")->asString() : "";

    if (type == "adblockHit") {
        m_state.incrementBlockedAds(1);
        for (auto& t : m_tabs) {
            if (t->page() == sourcePage) { t->addBlockedHit(); break; }
        }
        InvalidateRect(m_hwnd, nullptr, FALSE);
        finishReply("ok");
        return;
    }

    if (type == "toggleSiteShields") {
        std::string host = payload.get("host") ? payload.get("host")->asString() : "";
        bool paused = payload.get("paused") ? payload.get("paused")->asBool(false) : false;
        m_state.setHostShieldsPaused(host, paused);
        if (m_engine) m_engine->applySettingsAndRebuildScripts();
        if (auto* tab = activeTab(); tab && !tab->isStartPage()) tab->reload();
        refreshShieldsPopover();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        finishReply("ok");
        return;
    }

    if (type == "shieldsReloadActive") {
        if (auto* tab = activeTab()) tab->reload();
        hideShieldsPopover();
        finishReply("ok");
        return;
    }

    if (type == "shieldsOpenSettings") {
        hideShieldsPopover();
        openNewTab("lynxion://shields");
        finishReply("ok");
        return;
    }

    if (type == "openSelectMenu" || type == "openTransparencyMenu") {
        if (!m_popupMenu) {
            finishReply("ok");
            return;
        }
        std::string menuId = payload.get("menuId") ? payload.get("menuId")->asString() : "btnWin11Transparency";
        std::string key = payload.get("key") ? payload.get("key")->asString() : (type == "openTransparencyMenu" ? "win11Transparency" : "");
        std::string valueType = payload.get("valueType") ? payload.get("valueType")->asString("string") : "string";
        std::string cur = payload.get("current") ? payload.get("current")->asString() : m_state.settings().win11Transparency;
        bool isShields = payload.get("isShields") ? payload.get("isShields")->asBool(false) : false;

        double rightCss = payload.get("right") ? payload.get("right")->asNumber(400.0) : 400.0;
        double bottomCss = payload.get("bottom") ? payload.get("bottom")->asNumber(200.0) : 200.0;
        double s = dpiScale();
        POINT pt{};
        if (isShields && m_shieldsHwnd) {
            pt.x = static_cast<LONG>(std::lround(rightCss * s));
            pt.y = static_cast<LONG>(std::lround((bottomCss + 4.0) * s));
            ClientToScreen(m_shieldsHwnd, &pt);
        } else {
            RECT viewRc = primaryTabRectPx();
            pt.x = viewRc.left + static_cast<LONG>(std::lround(rightCss * s));
            pt.y = viewRc.top + static_cast<LONG>(std::lround((bottomCss + 4.0) * s));
            ClientToScreen(m_hwnd, &pt);
        }

        struct SelectOpt { std::string value; std::string label; };
        std::vector<SelectOpt> opts;
        if (const auto* arr = payload.get("options"); arr && arr->isArray()) {
            for (const auto& item : arr->asArray()) {
                if (!item.isObject()) continue;
                std::string val = item.get("value") ? item.get("value")->asString() : "";
                std::string lbl = item.get("label") ? item.get("label")->asString() : val;
                opts.push_back({val, lbl});
            }
        }
        if (opts.empty()) {
            opts = {
                {"none", "Disabled (Default)"},
                {"mica", "Windows 11 Mica"},
                {"tabbed", "Windows 11 Tabbed (Mica Alt)"},
            };
        }

        std::vector<CustomMenuItem> items;
        for (size_t i = 0; i < opts.size(); ++i) {
            items.push_back({
                kCmdDynamicBase + static_cast<int>(i),
                utf8ToWide(opts[i].label),
                L"",
                false,
                true,
                opts[i].value == cur
            });
        }
        finishReply("ok");

        m_popupMenu->show(
            m_hwnd, pt, true, m_state.settings().lightUi, m_dpi, std::move(items),
            [this, menuId, key, valueType, opts, isShields, sourcePage](int cmd) {
                int idx = cmd - kCmdDynamicBase;
                if (idx < 0 || static_cast<size_t>(idx) >= opts.size()) return;
                const std::string& val = opts[static_cast<size_t>(idx)].value;
                const std::string& lbl = opts[static_cast<size_t>(idx)].label;

                if (!key.empty()) {
                    auto& st = m_state.settings();
                    bool prevLight = st.lightUi;
                    std::string prevThemeMode = st.themeMode;
                    std::string prevAccent = st.accentColor;
                    std::string prevTransp = st.win11Transparency;
                    if (key == "searchEngine") st.searchEngine = val;
                    else if (key == "themeMode") {
                        st.themeMode = val;
                        m_state.refreshEffectiveTheme();
                    } else if (key == "lightUi") {
                        if (val == "system") st.themeMode = "system";
                        else st.themeMode = (val == "light" || val == "true") ? "light" : "dark";
                        m_state.refreshEffectiveTheme();
                    } else if (key == "accentColor") {
                        st.accentColor = val;
                    } else if (key == "restoreSessionOnStartup") st.restoreSessionOnStartup = (val == "restore" || val == "true");
                    else if (key == "preferredLanguage") st.preferredLanguage = val;
                    else if (key == "defaultFontFamily") st.defaultFontFamily = val;
                    else if (key == "minimumFontSize") st.minimumFontSize = std::clamp(std::stoi(val), 0, 24);
                    else if (key == "defaultPageZoom") st.defaultPageZoom = std::clamp(std::stod(val), 0.5, 2.0);
                    else if (key == "cookiePolicy") st.cookiePolicy = val;
                    else if (key == "adblockLevel") {
                        st.adblockLevel = val;
                        st.adblockEnabled = (val != "off");
                    } else if (key == "verticalTabsWidth") {
                        st.verticalTabsWidth = std::clamp(std::stoi(val), 170, 320);
                    } else if (key == "win11Transparency") {
                        st.win11Transparency = val;
                    } else if (key == "browserEngine") {
                        st.browserEngine = val;
                    }
                    m_state.saveSettings();
                    if (m_engine) m_engine->applySettingsAndRebuildScripts();
                    if (prevLight != st.lightUi || prevThemeMode != st.themeMode || prevAccent != st.accentColor || prevTransp != st.win11Transparency) {
                        applyUiThemeResources();
                    }
                    syncAddressBarFromActiveTab();
                    updateLayout();
                    layoutAllWebViews();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                }

                WKPageRef targetPage = nullptr;
                if (isShields && m_shieldsTab && m_shieldsTab->page() == sourcePage) {
                    refreshShieldsPopover();
                    targetPage = m_shieldsTab->page();
                } else {
                    for (const auto& t : m_tabs) {
                        if (t->page() == sourcePage) {
                            targetPage = sourcePage;
                            break;
                        }
                    }
                    if (!targetPage && activeTab()) targetPage = activeTab()->page();
                }

                if (targetPage) {
                    auto snap = m_state.toStateSnapshotJson();
                    snap["extensions"] = m_extensions.toJson();
                    snap["adblockRuleCount"] = static_cast<int64_t>(m_adblock.ruleCount());
                    std::string js =
                        "if (window.__lynxionApplySelect) window.__lynxionApplySelect(" +
                        json::dump(json::Value(menuId), 0) + "," +
                        json::dump(json::Value(val), 0) + "," +
                        json::dump(json::Value(lbl), 0) + "," +
                        json::dump(snap, 0) + ");";
                    WKStringRef script = WKStringCreateWithUTF8CString(js.c_str());
                    WKPageEvaluateJavaScriptInMainFrame(targetPage, script, nullptr, nullptr);
                    WKRelease(script);
                }
            });
        return;
    }

    if (type == "updateSettings") {
        const auto* patch = payload.get("patch");
        if (patch && patch->isObject()) {
            auto& s = m_state.settings();
            bool prevSave = s.saveCookiesAndData;
            bool prevLight = s.lightUi;
            std::string prevThemeMode = s.themeMode;
            std::string prevAccent = s.accentColor;
            std::string prevTransp = s.win11Transparency;

            for (const auto& [k, v] : patch->asObject()) {
                if (k == "themeMode") {
                    s.themeMode = v.asString(s.themeMode);
                    m_state.refreshEffectiveTheme();
                } else if (k == "accentColor") {
                    s.accentColor = v.asString(s.accentColor);
                } else if (k == "lightUi") {
                    s.lightUi = v.asBool(s.lightUi);
                    s.themeMode = s.lightUi ? "light" : "dark";
                }
                else if (k == "compactBar") s.compactBar = v.asBool(s.compactBar);
                else if (k == "verticalTabs") s.verticalTabs = v.asBool(s.verticalTabs);
                else if (k == "verticalTabsWidth") s.verticalTabsWidth = std::clamp<int>(static_cast<int>(v.asInt(224)), 170, 320);
                else if (k == "showTabFavicons") s.showTabFavicons = v.asBool(s.showTabFavicons);
                else if (k == "showBookmarksBar") s.showBookmarksBar = v.asBool(s.showBookmarksBar);
                else if (k == "showHomeButton") s.showHomeButton = v.asBool(s.showHomeButton);
                else if (k == "pinDownloadsButton") s.pinDownloadsButton = v.asBool(s.pinDownloadsButton);
                else if (k == "searchEngine") s.searchEngine = v.asString(s.searchEngine);
                else if (k == "restoreSessionOnStartup") s.restoreSessionOnStartup = v.asBool(s.restoreSessionOnStartup);
                else if (k == "defaultFontFamily") s.defaultFontFamily = v.asString(s.defaultFontFamily);
                else if (k == "minimumFontSize") s.minimumFontSize = std::clamp<int>(static_cast<int>(v.asInt(0)), 0, 24);
                else if (k == "defaultPageZoom") s.defaultPageZoom = std::clamp(v.asNumber(1.0), 0.5, 2.0);
                else if (k == "loadsImages") s.loadsImages = v.asBool(s.loadsImages);
                else if (k == "developerExtras") s.developerExtras = v.asBool(s.developerExtras);
                else if (k == "smoothScrolling") s.smoothScrolling = v.asBool(s.smoothScrolling);
                else if (k == "saveCookiesAndData") s.saveCookiesAndData = v.asBool(s.saveCookiesAndData);
                else if (k == "clearOnExit") s.clearOnExit = v.asBool(s.clearOnExit);
                else if (k == "cookiePolicy") s.cookiePolicy = v.asString(s.cookiePolicy);
                else if (k == "httpsOnlyMode") s.httpsOnlyMode = v.asBool(s.httpsOnlyMode);
                else if (k == "stripTrackingParams") s.stripTrackingParams = v.asBool(s.stripTrackingParams);
                else if (k == "resistFingerprinting") s.resistFingerprinting = v.asBool(s.resistFingerprinting);
                else if (k == "blockWebRTCLeak") s.blockWebRTCLeak = v.asBool(s.blockWebRTCLeak);
                else if (k == "doNotTrack") s.doNotTrack = v.asBool(s.doNotTrack);
                else if (k == "javascriptEnabled") s.javascriptEnabled = v.asBool(s.javascriptEnabled);
                else if (k == "spoofTimezoneUtc") s.spoofTimezoneUtc = v.asBool(s.spoofTimezoneUtc);
                else if (k == "blockBatteryAndSensors") s.blockBatteryAndSensors = v.asBool(s.blockBatteryAndSensors);
                else if (k == "referrerTrimming") s.referrerTrimming = v.asBool(s.referrerTrimming);
                else if (k == "blockPingAndBeacon") s.blockPingAndBeacon = v.asBool(s.blockPingAndBeacon);
                else if (k == "dnsPrefetch") s.dnsPrefetch = v.asBool(s.dnsPrefetch);
                else if (k == "backgroundTabThrottling") s.backgroundTabThrottling = v.asBool(s.backgroundTabThrottling);
                else if (k == "preferredLanguage") s.preferredLanguage = v.asString(s.preferredLanguage);
                else if (k == "spellCheckEnabled") s.spellCheckEnabled = v.asBool(s.spellCheckEnabled);
                else if (k == "askWhereToSave") s.askWhereToSave = v.asBool(s.askWhereToSave);
                else if (k == "reduceMotion") s.reduceMotion = v.asBool(s.reduceMotion);
                else if (k == "highContrastWeb") s.highContrastWeb = v.asBool(s.highContrastWeb);
                else if (k == "adblockEnabled") s.adblockEnabled = v.asBool(s.adblockEnabled);
                else if (k == "adblockLevel") s.adblockLevel = v.asString(s.adblockLevel);
                else if (k == "cosmeticFiltering") s.cosmeticFiltering = v.asBool(s.cosmeticFiltering);
                else if (k == "antiAdblockDefusal") s.antiAdblockDefusal = v.asBool(s.antiAdblockDefusal);
                else if (k == "trackerAndCnameBlocking") s.trackerAndCnameBlocking = v.asBool(s.trackerAndCnameBlocking);
                else if (k == "popupAndRedirectBlocking") s.popupAndRedirectBlocking = v.asBool(s.popupAndRedirectBlocking);
                else if (k == "customFilters") s.customFilters = v.asString(s.customFilters);
                else if (k == "shieldsPausedHosts") s.shieldsPausedHosts = v.asString(s.shieldsPausedHosts);
                else if (k == "extensionsEnabled") s.extensionsEnabled = v.asBool(s.extensionsEnabled);
                else if (k == "chromeWebStoreSupport") s.chromeWebStoreSupport = v.asBool(s.chromeWebStoreSupport);
                else if (k == "firefoxAddonsEnabled") s.firefoxAddonsEnabled = v.asBool(s.firefoxAddonsEnabled);
                else if (k == "extraCommandPalette") s.extraCommandPalette = v.asBool(s.extraCommandPalette);
                else if (k == "extraSplitView") s.extraSplitView = v.asBool(s.extraSplitView);
                else if (k == "extraReaderView") s.extraReaderView = v.asBool(s.extraReaderView);
                else if (k == "win11Transparency") s.win11Transparency = v.asString(s.win11Transparency);
                else if (k == "drmSupport") s.drmSupport = v.asBool(s.drmSupport);
                else if (k == "multiEngineSwitching") s.multiEngineSwitching = v.asBool(s.multiEngineSwitching);
                else if (k == "browserEngine") s.browserEngine = v.asString(s.browserEngine);
                else if (k == "siteEngineRules") s.siteEngineRules = v.asString(s.siteEngineRules);
                else if (k == "oneLineUi") s.oneLineUi = v.asBool(s.oneLineUi);
                else if (k == "mediaDownloader") s.mediaDownloader = v.asBool(s.mediaDownloader);
                else if (k == "mediaPlayerEnabled") s.mediaPlayerEnabled = v.asBool(s.mediaPlayerEnabled);
                else if (k == "accentTint") s.accentTint = v.asBool(s.accentTint);
                else if (k == "liquidGlass") s.liquidGlass = v.asBool(s.liquidGlass);
                else if (k == "tabGroupsEnabled") s.tabGroupsEnabled = v.asBool(s.tabGroupsEnabled);
                else if (k == "searchSuggestions") s.searchSuggestions = v.asBool(s.searchSuggestions);
                else if (k == "webExtensionsPerf") s.webExtensionsPerf = v.asBool(s.webExtensionsPerf);
                else if (k == "autoUpdateEnabled") s.autoUpdateEnabled = v.asBool(s.autoUpdateEnabled);
                else if (k == "savePasswords") s.savePasswords = v.asBool(s.savePasswords);
                else if (k == "saveAddresses") s.saveAddresses = v.asBool(s.saveAddresses);
                else if (k == "showNtpShortcuts") s.showNtpShortcuts = v.asBool(s.showNtpShortcuts);
                else if (k == "showNtpMediaPlayer") s.showNtpMediaPlayer = v.asBool(s.showNtpMediaPlayer);
            }
            if (!s.extraSplitView) m_splitTabId = 0;
            m_state.saveSettings();
            if (prevSave != s.saveCookiesAndData) {
                reloadEngineForProfileChange();
            } else {
                if (m_engine) m_engine->applySettingsAndRebuildScripts();
                if (prevLight != s.lightUi || prevThemeMode != s.themeMode || prevAccent != s.accentColor || prevTransp != s.win11Transparency) {
                    applyUiThemeResources();
                }
                syncAddressBarFromActiveTab();
                updateLayout();
                layoutAllWebViews();
                InvalidateRect(m_hwnd, nullptr, FALSE);
                if (sourcePage && m_shieldsTab && sourcePage == m_shieldsTab->page()) {
                    refreshShieldsPopover();
                }
            }
        }
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        snap["adblockRuleCount"] = static_cast<int64_t>(m_adblock.ruleCount());
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "clearData") {
        std::string scope = payload.get("scope") ? payload.get("scope")->asString() : "";
        if (scope == "history") m_state.clearHistory();
        else if (scope == "downloads") m_state.clearDownloads();
        else if (scope == "cookies") { if (m_engine) m_engine->clearCookiesAndSiteData(false); }
        else if (scope == "all") {
            m_state.clearHistory();
            m_state.clearDownloads();
            if (m_engine) m_engine->clearCookiesAndSiteData(true);
        }
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        snap["adblockRuleCount"] = static_cast<int64_t>(m_adblock.ruleCount());
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "createProfile") {
        std::string name = payload.get("name") ? payload.get("name")->asString() : "";
        std::string avatar = payload.get("avatarText") ? payload.get("avatarText")->asString() : "";
        std::string accent = payload.get("accentHex") ? payload.get("accentHex")->asString("#3b82f6") : "#3b82f6";
        ProfileInfo created;
        m_state.createProfile(name, avatar, accent, created);
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "switchProfile") {
        std::string pid = payload.get("profileId") ? payload.get("profileId")->asString() : "";
        if (m_state.switchProfile(pid)) {
            finishReply("ok");
            reloadEngineForProfileChange();
            return;
        }
        finishReply("error");
        return;
    }

    if (type == "deleteProfile") {
        std::string pid = payload.get("profileId") ? payload.get("profileId")->asString() : "";
        m_state.deleteProfile(pid);
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "pickAndInstallExtension") {
        std::wstring folder = pickExtensionFolderDialog(m_hwnd);
        if (!folder.empty()) {
            std::string err, outId;
            if (m_extensions.installUnpacked(m_state, folder, err, outId) && m_engine) {
                m_engine->applySettingsAndRebuildScripts();
            }
        }
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "pickAndInstallXpi") {
        std::wstring xpiPath = pickXpiFileDialog(m_hwnd);
        if (!xpiPath.empty()) {
            std::string err, outId;
            if (m_extensions.installXpiPackage(m_state, xpiPath, err, outId) && m_engine) {
                m_engine->applySettingsAndRebuildScripts();
            } else if (!err.empty()) {
                MessageBoxW(m_hwnd, utf8ToWide(err).c_str(), L"Firefox Add-on (.xpi)", MB_OK | MB_ICONWARNING);
            }
        }
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "installFirefoxAddon") {
        std::string xpiUrl = payload.get("xpiUrl") ? payload.get("xpiUrl")->asString() : "";
        std::string slug = payload.get("slug") ? payload.get("slug")->asString() : "addon";
        std::wstring profileDir = m_state.activeProfileDir();
        HWND hwnd = m_hwnd;
        std::thread([hwnd, profileDir, xpiUrl, slug]() {
            auto* res = new CwsInstallResult();
            res->storeId = slug;
            res->sourceType = "firefox";
            res->ok = ExtensionManager::downloadAndExtractFirefoxXpi(profileDir, xpiUrl, slug, res->extractDir, res->error);
            if (!IsWindow(hwnd) || !PostMessageW(hwnd, WM_APP_CWS_INSTALL_DONE, 0, reinterpret_cast<LPARAM>(res))) {
                delete res;
            }
        }).detach();
        finishReply("{\"pending\":true}");
        return;
    }

    if (type == "installExtensionPath") {
        std::string fpath = payload.get("folderPath") ? payload.get("folderPath")->asString() : "";
        std::string err, outId;
        if (!m_extensions.installUnpacked(m_state, utf8ToWide(fpath), err, outId)) {
            finishReply("{\"error\":\"" + err + "\"}");
            return;
        }
        if (m_engine) m_engine->applySettingsAndRebuildScripts();
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "installFromChromeWebStore") {
        std::string storeId = payload.get("extId") ? payload.get("extId")->asString() : "";
        std::wstring profileDir = m_state.activeProfileDir();
        HWND hwnd = m_hwnd;
        std::thread([hwnd, profileDir, storeId]() {
            auto* res = new CwsInstallResult();
            res->storeId = storeId;
            res->ok = ExtensionManager::downloadAndExtractWebStoreCrx(profileDir, storeId, res->extractDir, res->error);
            if (!IsWindow(hwnd) || !PostMessageW(hwnd, WM_APP_CWS_INSTALL_DONE, 0, reinterpret_cast<LPARAM>(res))) {
                delete res;
            }
        }).detach();
        finishReply("{\"pending\":true}");
        return;
    }

    if (type == "toggleExtension") {
        std::string extId = payload.get("extId") ? payload.get("extId")->asString() : "";
        bool en = payload.get("enabled") ? payload.get("enabled")->asBool(true) : true;
        if (m_extensions.setEnabled(m_state, extId, en) && m_engine) m_engine->applySettingsAndRebuildScripts();
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "removeExtension") {
        std::string extId = payload.get("extId") ? payload.get("extId")->asString() : "";
        if (m_extensions.removeExtension(m_state, extId) && m_engine) m_engine->applySettingsAndRebuildScripts();
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "reloadExtension") {
        std::string extId = payload.get("extId") ? payload.get("extId")->asString() : "";
        if (m_extensions.reloadExtension(m_state, extId) && m_engine) m_engine->applySettingsAndRebuildScripts();
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "openExtensionPopup") {
        std::string extId = payload.get("extId") ? payload.get("extId")->asString() : "";
        if (!extId.empty()) openNewTab("lynxion://extension/" + extId);
        finishReply("ok");
        return;
    }

    if (type == "removeBookmark") {
        std::string u = payload.get("url") ? payload.get("url")->asString() : "";
        m_state.removeBookmark(u);
        updateLayout();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "extStorageSet") {
        std::string extId = payload.get("extId") ? payload.get("extId")->asString() : "";
        if (const auto* items = payload.get("items"); items && items->isObject() && !extId.empty()) {
            m_extensions.setStorage(m_state, extId, items->asObject());
        }
        finishReply("ok");
        return;
    }

    if (type == "extStorageRemove") {
        std::string extId = payload.get("extId") ? payload.get("extId")->asString() : "";
        std::vector<std::string> keys;
        if (const auto* kArr = payload.get("keys"); kArr && kArr->isArray()) {
            for (const auto& k : kArr->asArray()) if (k.isString()) keys.push_back(k.asString());
        }
        if (!extId.empty()) m_extensions.removeStorageKeys(m_state, extId, keys);
        finishReply("ok");
        return;
    }

    if (type == "extStorageClear") {
        std::string extId = payload.get("extId") ? payload.get("extId")->asString() : "";
        if (!extId.empty()) m_extensions.clearStorage(m_state, extId);
        finishReply("ok");
        return;
    }

    if (type == "extTabsQuery") {
        json::Array arr;
        auto* act = activeTab();
        for (const auto& t : m_tabs) {
            json::Value o(json::Object{});
            o["id"] = t->id();
            o["active"] = (act && act->id() == t->id());
            o["pinned"] = t->isPinned();
            o["title"] = wideToUtf8(t->title());
            o["url"] = wideToUtf8(t->url());
            arr.push_back(std::move(o));
        }
        finishReply(json::dump(json::Value(std::move(arr)), 0));
        return;
    }

    if (type == "extTabsCreate") {
        std::string u = payload.get("url") ? payload.get("url")->asString() : "";
        openNewTab(u);
        finishReply("ok");
        return;
    }

    if (type == "extTabsReload") {
        if (auto* t = activeTab()) t->reload();
        finishReply("ok");
        return;
    }

    if (type == "toggleReaderView") {
        if (auto* t = activeTab()) t->toggleReaderView();
        finishReply("ok");
        return;
    }

    if (type == "setDefaultBrowser") {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring cmdLine = L"\"" + std::wstring(exePath) + L"\" \"%1\"";
        auto regSet = [](const wchar_t* subKey, const wchar_t* name, const std::wstring& val) {
            HKEY hk = nullptr;
            if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
                RegSetValueExW(hk, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()),
                               static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
                RegCloseKey(hk);
            }
        };
        regSet(L"Software\\Classes\\NebulynxLynxionURL", nullptr, L"Lynxion Document");
        regSet(L"Software\\Classes\\NebulynxLynxionURL\\shell\\open\\command", nullptr, cmdLine);
        regSet(L"Software\\Nebulynx\\Lynxion\\Capabilities", L"ApplicationName", L"Lynxion");
        regSet(L"Software\\Nebulynx\\Lynxion\\Capabilities", L"ApplicationDescription", L"Privacy-focused WebKit browser");
        regSet(L"Software\\Nebulynx\\Lynxion\\Capabilities\\URLAssociations", L"http", L"NebulynxLynxionURL");
        regSet(L"Software\\Nebulynx\\Lynxion\\Capabilities\\URLAssociations", L"https", L"NebulynxLynxionURL");
        regSet(L"Software\\RegisteredApplications", L"NebulynxLynxion", L"Software\\Nebulynx\\Lynxion\\Capabilities");
        ShellExecuteW(m_hwnd, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
        finishReply("ok");
        return;
    }

    if (type == "resetAllSettings") {
        bool prevSave = m_state.settings().saveCookiesAndData;
        bool prevLight = m_state.settings().lightUi;
        std::string prevTransp = m_state.settings().win11Transparency;
        m_state.resetSettingsToDefaults();
        m_splitTabId = 0;
        if (prevSave != m_state.settings().saveCookiesAndData) {
            reloadEngineForProfileChange();
        } else {
            if (m_engine) m_engine->applySettingsAndRebuildScripts();
            if (prevLight != m_state.settings().lightUi || prevTransp != m_state.settings().win11Transparency) {
                applyUiThemeResources();
            }
            syncAddressBarFromActiveTab();
            updateLayout();
            layoutAllWebViews();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        snap["adblockRuleCount"] = static_cast<int64_t>(m_adblock.ruleCount());
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "openDownloadsFolder") {
        std::wstring dir = m_state.downloadsDefaultDir();
        ShellExecuteW(m_hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        finishReply("ok");
        return;
    }

    if (type == "downloadsOpenFullPage") {
        hideDownloadsPopover();
        openNewTab("lynxion://downloads");
        finishReply("ok");
        return;
    }

    if (type == "downloadsOpenFile") {
        std::string p = payload.get("path") ? payload.get("path")->asString() : "";
        if (!p.empty()) {
            ShellExecuteW(m_hwnd, L"open", utf8ToWide(p).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        finishReply("ok");
        return;
    }

    if (type == "getSnapshot") {
        auto snap = m_state.toStateSnapshotJson();
        snap["extensions"] = m_extensions.toJson();
        snap["adblockRuleCount"] = static_cast<int64_t>(m_adblock.ruleCount());
        finishReply(json::dump(snap, 0));
        return;
    }

    if (type == "savePassword" || type == "capturePassword") {
        std::string origin = payload.get("origin") ? payload.get("origin")->asString() : "";
        std::string user = payload.get("username") ? payload.get("username")->asString() : "";
        std::string pass = payload.get("password") ? payload.get("password")->asString() : "";
        m_state.savePassword(origin, user, pass);
        finishReply(json::dump(m_state.toStateSnapshotJson(), 0));
        return;
    }

    if (type == "deletePassword") {
        m_state.deletePassword(payload.get("id") ? payload.get("id")->asString() : "");
        finishReply(json::dump(m_state.toStateSnapshotJson(), 0));
        return;
    }

    if (type == "saveAddress") {
        std::string name = payload.get("name") ? payload.get("name")->asString() : "";
        std::string street = payload.get("street") ? payload.get("street")->asString() : "";
        std::string city = payload.get("cityStateZip") ? payload.get("cityStateZip")->asString() : "";
        std::string phone = payload.get("phone") ? payload.get("phone")->asString() : "";
        std::string email = payload.get("email") ? payload.get("email")->asString() : "";
        m_state.saveAddress(name, street, city, phone, email);
        finishReply(json::dump(m_state.toStateSnapshotJson(), 0));
        return;
    }

    if (type == "deleteAddress") {
        m_state.deleteAddress(payload.get("id") ? payload.get("id")->asString() : "");
        finishReply(json::dump(m_state.toStateSnapshotJson(), 0));
        return;
    }

    if (type == "startParallelDownload") {
        std::string dlUrl = payload.get("url") ? payload.get("url")->asString() : "";
        HWND mainHwnd = m_hwnd;
        if (dlUrl.rfind("magnet:", 0) == 0 || dlUrl.find(".torrent") != std::string::npos) {
            ParallelDownloader::startTorrentOrMagnet(&m_state, dlUrl,
                [mainHwnd]() { if (IsWindow(mainHwnd)) PostMessageW(mainHwnd, WM_APP_DOWNLOAD_PING, 0, 0); },
                [](const std::wstring&) {});
        } else {
            ParallelDownloader::startDownload(&m_state, dlUrl, L"",
                [mainHwnd]() { if (IsWindow(mainHwnd)) PostMessageW(mainHwnd, WM_APP_DOWNLOAD_PING, 0, 0); });
        }
        finishReply("ok");
        return;
    }

    if (type == "mediaPlayerCmd") {
        std::string action = payload.get("action") ? payload.get("action")->asString() : "toggle";
        double val = payload.get("value") ? payload.get("value")->asNumber(0.8) : 0.8;
        controlActiveMedia(action, val);
        finishReply("ok");
        return;
    }

    if (type == "runMediaDownload") {
        triggerMediaDownloader();
        finishReply("ok");
        return;
    }

    if (type == "downloadSelectedMedia") {
        std::string selUrl = payload.get("url") ? payload.get("url")->asString() : "";
        std::string pUrl = payload.get("pageUrl") ? payload.get("pageUrl")->asString() : "";
        std::string kind = payload.get("kind") ? payload.get("kind")->asString() : "direct";
        hideMediaPlayerPopover();
        HWND mainHwnd = m_hwnd;
        std::string fmt = (kind.rfind("ytdlp", 0) == 0) ? kind : "direct";
        ParallelDownloader::startMediaDownload(
            &m_state,
            pUrl.empty() ? selUrl : pUrl,
            selUrl,
            [mainHwnd]() { if (IsWindow(mainHwnd)) PostMessageW(mainHwnd, WM_APP_DOWNLOAD_PING, 0, 0); },
            [](const std::wstring&) {},
            fmt);
        finishReply("ok");
        return;
    }

    if (type == "reloadCrashedTab") {
        if (auto* t = activeTab()) {
            std::wstring cur = t->url();
            if (!cur.empty() && !isLynxionUrl(cur)) t->loadUrl(wideToUtf8(cur));
            else t->reload();
        }
        finishReply("ok");
        return;
    }

    if (type == "checkForUpdates") {
        checkForUpdatesAsync(false);
        finishReply("ok");
        return;
    }

    if (type == "launchUpdater") {
        launchUpdaterExe(true);
        finishReply("ok");
        return;
    }

    if (type == "openWebContextMenu") {
        double cx = payload.get("x") ? payload.get("x")->asNumber(200.0) : 200.0;
        double cy = payload.get("y") ? payload.get("y")->asNumber(200.0) : 200.0;
        std::string imgUrl = payload.get("imgUrl") ? payload.get("imgUrl")->asString() : "";
        std::string linkUrl = payload.get("linkUrl") ? payload.get("linkUrl")->asString() : "";
        std::string selection = payload.get("selection") ? payload.get("selection")->asString() : "";

        RECT viewRc = primaryTabRectPx();
        POINT pt{
            viewRc.left + static_cast<LONG>(std::lround(cx * dpiScale())),
            viewRc.top + static_cast<LONG>(std::lround(cy * dpiScale()))
        };
        ClientToScreen(m_hwnd, &pt);

        std::vector<CustomMenuItem> menuItems;
        menuItems.push_back({kCmdReload, L"Reload", L"Ctrl+R", false, true, false});
        menuItems.push_back({kCmdSaveAs, L"Save as...", L"Ctrl+S", false, true, false});
        menuItems.push_back({kCmdPrint, L"Print...", L"Ctrl+P", false, true, false});
        menuItems.push_back({kCmdViewSource, L"View page source", L"Ctrl+U", false, true, false});
        if (!imgUrl.empty()) {
            menuItems.push_back({kCmdSaveImageAs, L"Save image as...", L"", false, true, false});
        }
        if (!linkUrl.empty()) {
            menuItems.push_back({kCmdDynamicBase + 1, L"Open link in new tab", L"", false, true, false});
        }
        if (!selection.empty()) {
            menuItems.push_back({kCmdDynamicBase + 2, L"Copy", L"Ctrl+C", false, true, false});
        }
        menuItems.push_back({kCmdInspectElement, L"Inspect", L"", false, true, false});

        finishReply("ok");
        if (m_popupMenu) {
            m_popupMenu->show(m_hwnd, pt, false, m_state.settings().lightUi, m_dpi, std::move(menuItems),
                [this, linkUrl, selection](int cmd) {
                    auto* tab = activeTab();
                    switch (cmd) {
                    case kCmdReload: if (tab) tab->reload(); break;
                    case kCmdSaveAs: saveActivePageAs(); break;
                    case kCmdPrint: printActivePage(); break;
                    case kCmdViewSource: viewActivePageSource(); break;
                    case kCmdSaveImageAs: saveImageFromActiveTab(); break;
                    case kCmdDynamicBase + 1: if (!linkUrl.empty()) openNewTab(linkUrl); break;
                    case kCmdDynamicBase + 2:
                        if (!selection.empty() && OpenClipboard(m_hwnd)) {
                            EmptyClipboard();
                            std::wstring ws = utf8ToWide(selection);
                            size_t bytes = (ws.size() + 1) * sizeof(wchar_t);
                            if (HGLOBAL hm = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
                                if (void* p = GlobalLock(hm)) { memcpy(p, ws.c_str(), bytes); GlobalUnlock(hm); }
                                SetClipboardData(CF_UNICODETEXT, hm);
                            }
                            CloseClipboard();
                        }
                        break;
                    case kCmdInspectElement: if (tab) tab->openInspector(); break;
                    default: break;
                    }
                }, true);
        }
        return;
    }

    finishReply("");
}

} // namespace lynxion
