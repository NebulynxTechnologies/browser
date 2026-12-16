#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lynxion {

struct CustomMenuItem {
    int id = 0;
    std::wstring label;
    std::wstring shortcut;
    bool isSeparator = false;
    bool enabled = true;
    bool checked = false;
    bool hasAccentDot = false;
    uint32_t accentRgb = 0x3b82f6;
    std::vector<CustomMenuItem> submenu;
};

// Floating WinUI 3 / GTK4 / SwiftUI styled Direct2D popup menu
class CustomPopupMenu {
public:
    CustomPopupMenu(
        HINSTANCE hInstance,
        ID2D1Factory* d2dFactory,
        IDWriteFactory* dwriteFactory);
    ~CustomPopupMenu();

    CustomPopupMenu(const CustomPopupMenu&) = delete;
    CustomPopupMenu& operator=(const CustomPopupMenu&) = delete;

    void show(
        HWND ownerHwnd,
        POINT screenPt,
        bool alignRight,
        bool lightUi,
        UINT dpi,
        std::vector<CustomMenuItem> items,
        std::function<void(int)> onSelected,
        bool contextSlide = false);

    void hide();
    void setAccentRgb(uint32_t accentRgb) { m_accentRgb = accentRgb; }
    HWND hwnd() const { return m_hwnd; }
    bool isVisible() const { return m_hwnd && IsWindowVisible(m_hwnd); }

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void ensureTextFormats();
    void onPaint();
    int hitTestIndex(float dipX, float dipY) const;
    void invokeIndex(int idx);
    void openSubmenuForIndex(int idx);
    void closeSubmenu();

    HINSTANCE m_hInstance = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_ownerHwnd = nullptr;
    ID2D1Factory* m_d2dFactory = nullptr;
    IDWriteFactory* m_dwriteFactory = nullptr;
    ID2D1HwndRenderTarget* m_rt = nullptr;
    IDWriteTextFormat* m_labelFmt = nullptr;
    IDWriteTextFormat* m_shortcutFmt = nullptr;

    std::vector<CustomMenuItem> m_items;
    std::vector<D2D1_RECT_F> m_itemRects;
    std::function<void(int)> m_onSelected;

    bool m_lightUi = false;
    bool m_alignRight = false;
    uint32_t m_accentRgb = 0x0A84FF;
    UINT m_dpi = 96;
    int m_widthPx = 240;
    int m_heightPx = 200;
    int m_hoverIdx = -1;
    bool m_trackingLeave = false;
    bool m_mouseInside = false;
    D2D1_POINT_2F m_mouseDip{-999.0f, -999.0f};
    int m_targetX = 0;
    int m_targetY = 0;
    int m_slideDeltaX = 0;
    int m_slideDeltaY = -6;
    bool m_anyLeadingGlyph = false;
    ULONGLONG m_animStartMs = 0;
    bool m_animating = false;

    std::unique_ptr<CustomPopupMenu> m_childMenu;
    CustomPopupMenu* m_parentMenu = nullptr;
    int m_openSubIdx = -1;
};

} // namespace lynxion
