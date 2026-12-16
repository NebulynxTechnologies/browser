#include "popup_menu.h"
#include "assets.h"

#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace lynxion {

namespace {

constexpr wchar_t kMenuWindowClass[] = L"LynxionWinUIGtkMenu";
constexpr UINT_PTR kPopupAnimTimerId = 1;
constexpr float kPopupAnimDurationMs = 140.0f;
constexpr float kPadX = 6.0f;
constexpr float kPadY = 6.0f;
constexpr float kItemH = 31.0f;
constexpr float kSepH = 9.0f;

inline D2D1_COLOR_F col(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

inline D2D1_COLOR_F colHex(uint32_t rgbVal) {
    return col(
        static_cast<uint8_t>((rgbVal >> 16) & 0xFF),
        static_cast<uint8_t>((rgbVal >> 8) & 0xFF),
        static_cast<uint8_t>(rgbVal & 0xFF));
}

} // namespace

CustomPopupMenu::CustomPopupMenu(
    HINSTANCE hInstance, ID2D1Factory* d2dFactory, IDWriteFactory* dwriteFactory)
    : m_hInstance(hInstance), m_d2dFactory(d2dFactory), m_dwriteFactory(dwriteFactory) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = m_hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMenuWindowClass;
    RegisterClassExW(&wc);
}

CustomPopupMenu::~CustomPopupMenu() {
    m_childMenu.reset();
    if (m_rt) { m_rt->Release(); m_rt = nullptr; }
    if (m_labelFmt) { m_labelFmt->Release(); m_labelFmt = nullptr; }
    if (m_shortcutFmt) { m_shortcutFmt->Release(); m_shortcutFmt = nullptr; }
    if (m_hwnd) {
        KillTimer(m_hwnd, kPopupAnimTimerId);
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void CustomPopupMenu::ensureTextFormats() {
    if (m_labelFmt || !m_dwriteFactory) return;
    IDWriteFontCollection* fontCol = assets().outfitFontCollection(m_dwriteFactory);
    const wchar_t* family = fontCol ? L"Outfit" : L"Segoe UI";

    m_dwriteFactory->CreateTextFormat(
        family, fontCol, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"", &m_labelFmt);
    if (m_labelFmt) {
        m_labelFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_labelFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        IDWriteInlineObject* ell = nullptr;
        if (SUCCEEDED(m_dwriteFactory->CreateEllipsisTrimmingSign(m_labelFmt, &ell))) {
            m_labelFmt->SetTrimming(&trim, ell);
            ell->Release();
        }
    }

    m_dwriteFactory->CreateTextFormat(
        family, fontCol, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"", &m_shortcutFmt);
    if (m_shortcutFmt) {
        m_shortcutFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_shortcutFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        m_shortcutFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
}

void CustomPopupMenu::show(
    HWND ownerHwnd, POINT screenPt, bool alignRight, bool lightUi, UINT dpi,
    std::vector<CustomMenuItem> items, std::function<void(int)> onSelected, bool contextSlide) {
    hide();
    if (items.empty()) return;

    m_ownerHwnd = ownerHwnd;
    m_lightUi = lightUi;
    m_alignRight = alignRight;
    m_dpi = std::max<UINT>(96, dpi);
    m_items = std::move(items);
    m_onSelected = std::move(onSelected);
    m_hoverIdx = -1;
    m_mouseInside = false;
    m_mouseDip = D2D1::Point2F(-999.0f, -999.0f);

    ensureTextFormats();

    float maxLabelChars = 18.0f;
    bool anyShortcut = false;
    m_anyLeadingGlyph = false;
    for (const auto& it : m_items) {
        if (!it.isSeparator) {
            if (it.checked || it.hasAccentDot) m_anyLeadingGlyph = true;
            float extra = !it.submenu.empty() ? 5.0f : (it.shortcut.empty() ? 0.0f : static_cast<float>(it.shortcut.size()) * 0.95f + 4.0f);
            float score = static_cast<float>(it.label.size()) + extra;
            maxLabelChars = std::max(maxLabelChars, score);
            if (!it.shortcut.empty() || !it.submenu.empty()) anyShortcut = true;
        }
    }
    float widthDip = std::clamp(maxLabelChars * 7.1f + (anyShortcut ? 54.0f : (m_anyLeadingGlyph ? 44.0f : 32.0f)), 196.0f, 320.0f);

    m_itemRects.clear();
    float curY = kPadY;
    for (const auto& it : m_items) {
        float h = it.isSeparator ? kSepH : kItemH;
        m_itemRects.push_back(D2D1::RectF(kPadX, curY, widthDip - kPadX, curY + h));
        curY += h;
    }
    float heightDip = curY + kPadY;

    float scale = static_cast<float>(m_dpi) / 96.0f;
    m_widthPx = static_cast<int>(std::lround(widthDip * scale));
    m_heightPx = static_cast<int>(std::lround(heightDip * scale));

    int x = alignRight ? (screenPt.x - m_widthPx) : screenPt.x;
    int y = screenPt.y;

    HMONITOR mon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        x = std::clamp<int>(x, mi.rcWork.left + 6, std::max<int>(mi.rcWork.left + 6, mi.rcWork.right - m_widthPx - 6));
        y = std::clamp<int>(y, mi.rcWork.top + 6, std::max<int>(mi.rcWork.top + 6, mi.rcWork.bottom - m_heightPx - 6));
    }

    if (!m_hwnd) {
        m_hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            kMenuWindowClass,
            L"",
            WS_POPUP,
            x, y, m_widthPx, m_heightPx,
            ownerHwnd, nullptr, m_hInstance, this);
    }
    if (!m_hwnd) return;

    constexpr DWORD kCornerPrefAttr = 33;
    constexpr DWORD kRoundCorner = 2;
    DwmSetWindowAttribute(m_hwnd, kCornerPrefAttr, &kRoundCorner, sizeof(kRoundCorner));
    constexpr DWORD kImmersiveDarkMode = 20;
    BOOL useDark = m_lightUi ? FALSE : TRUE;
    DwmSetWindowAttribute(m_hwnd, kImmersiveDarkMode, &useDark, sizeof(useDark));

    if (m_rt) {
        m_rt->Release();
        m_rt = nullptr;
    }
    m_targetX = x;
    m_targetY = y;
    m_slideDeltaX = contextSlide ? (alignRight ? 10 : -10) : 0;
    m_slideDeltaY = contextSlide ? -4 : -7;
    m_animStartMs = GetTickCount64();
    m_animating = true;
    SetLayeredWindowAttributes(m_hwnd, 0, 28, LWA_ALPHA);
    SetWindowPos(m_hwnd, HWND_TOPMOST, x + m_slideDeltaX, y + m_slideDeltaY, m_widthPx, m_heightPx, SWP_SHOWWINDOW);
    SetForegroundWindow(m_hwnd);
    SetFocus(m_hwnd);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    SetTimer(m_hwnd, kPopupAnimTimerId, 15, nullptr);
}

void CustomPopupMenu::hide() {
    closeSubmenu();
    if (m_hwnd) {
        KillTimer(m_hwnd, kPopupAnimTimerId);
    }
    m_animating = false;
    m_mouseInside = false;
    m_mouseDip = D2D1::Point2F(-999.0f, -999.0f);
    if (m_hwnd && IsWindowVisible(m_hwnd)) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
    m_hoverIdx = -1;
}

void CustomPopupMenu::closeSubmenu() {
    if (m_childMenu) {
        m_childMenu->hide();
    }
    m_openSubIdx = -1;
}

void CustomPopupMenu::openSubmenuForIndex(int idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= m_items.size()) return;
    const auto& sub = m_items[static_cast<size_t>(idx)].submenu;
    if (sub.empty()) return;
    if (!m_childMenu) {
        m_childMenu = std::make_unique<CustomPopupMenu>(m_hInstance, m_d2dFactory, m_dwriteFactory);
        m_childMenu->m_parentMenu = this;
    }
    m_childMenu->setAccentRgb(m_accentRgb);

    float scale = static_cast<float>(m_dpi) / 96.0f;
    RECT rc{};
    GetWindowRect(m_hwnd, &rc);
    int itemTopPx = rc.top + static_cast<int>(std::lround((m_itemRects[static_cast<size_t>(idx)].top - kPadY) * scale));

    // Open to the left when parent menu was right-aligned (or near right monitor edge)
    POINT testPt{rc.right, itemTopPx};
    HMONITOR mon = MonitorFromPoint(testPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    bool hasMon = GetMonitorInfoW(mon, &mi) != FALSE;
    bool alignRight = m_alignRight || (hasMon && (rc.right + 230 > mi.rcWork.right));
    if (alignRight && hasMon && (rc.left - 230 < mi.rcWork.left)) {
        alignRight = false;
    }
    int anchorX = alignRight ? (rc.left - 4) : (rc.right + 4);
    m_openSubIdx = idx;
    auto parentCb = m_onSelected;
    m_childMenu->show(
        m_ownerHwnd,
        POINT{anchorX, itemTopPx},
        alignRight,
        m_lightUi,
        m_dpi,
        sub,
        [this, parentCb](int cmd) {
            hide();
            if (parentCb) parentCb(cmd);
        });
}

int CustomPopupMenu::hitTestIndex(float dipX, float dipY) const {
    for (size_t i = 0; i < m_itemRects.size(); ++i) {
        if (m_items[i].isSeparator || !m_items[i].enabled) continue;
        const auto& r = m_itemRects[i];
        if (dipX >= r.left && dipX <= r.right && dipY >= r.top && dipY <= r.bottom) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void CustomPopupMenu::invokeIndex(int idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= m_items.size()) return;
    if (m_items[idx].isSeparator || !m_items[idx].enabled) return;
    if (!m_items[idx].submenu.empty()) {
        openSubmenuForIndex(idx);
        return;
    }
    int cmdId = m_items[idx].id;
    auto cb = m_onSelected;
    if (m_parentMenu) {
        if (cb) cb(cmdId);
    } else {
        hide();
        if (cb) cb(cmdId);
    }
}

LRESULT CALLBACK CustomPopupMenu::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CustomPopupMenu* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<CustomPopupMenu*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<CustomPopupMenu*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CustomPopupMenu::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    float scale = static_cast<float>(m_dpi) / 96.0f;
    switch (msg) {
    case WM_ACTIVATE: {
        if (LOWORD(wParam) == WA_INACTIVE) {
            HWND activated = reinterpret_cast<HWND>(lParam);
            if (m_childMenu && m_childMenu->hwnd() == activated) {
                return 0;
            }
            if (m_parentMenu && m_parentMenu->hwnd() == activated) {
                return 0;
            }
            if (m_parentMenu) {
                m_parentMenu->hide();
            } else {
                hide();
            }
        }
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (!m_trackingLeave) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, m_hwnd, 0};
            TrackMouseEvent(&tme);
            m_trackingLeave = true;
        }
        float dipX = GET_X_LPARAM(lParam) / scale;
        float dipY = GET_Y_LPARAM(lParam) / scale;
        m_mouseInside = true;
        m_mouseDip = D2D1::Point2F(dipX, dipY);
        int next = hitTestIndex(dipX, dipY);
        if (next != m_hoverIdx || next >= 0) {
            m_hoverIdx = next;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        if (next >= 0 && !m_items[static_cast<size_t>(next)].submenu.empty()) {
            if (m_openSubIdx != next) {
                openSubmenuForIndex(next);
            }
        } else if (next >= 0 && m_openSubIdx != -1) {
            closeSubmenu();
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        m_trackingLeave = false;
        m_mouseInside = false;
        m_mouseDip = D2D1::Point2F(-999.0f, -999.0f);
        if (m_openSubIdx >= 0) {
            m_hoverIdx = m_openSubIdx;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        } else if (m_hoverIdx != -1) {
            m_hoverIdx = -1;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_TIMER:
        if (wParam == kPopupAnimTimerId && m_animating) {
            double elapsed = static_cast<double>(GetTickCount64() - m_animStartMs);
            double t = std::clamp(elapsed / kPopupAnimDurationMs, 0.0, 1.0);
            double eased = 1.0 - std::pow(1.0 - t, 3.0);
            BYTE alpha = static_cast<BYTE>(std::clamp<int>(static_cast<int>(std::lround(28.0 + 227.0 * eased)), 28, 255));
            int curX = m_targetX + static_cast<int>(std::lround(static_cast<double>(m_slideDeltaX) * (1.0 - eased)));
            int curY = m_targetY + static_cast<int>(std::lround(static_cast<double>(m_slideDeltaY) * (1.0 - eased)));
            SetWindowPos(m_hwnd, HWND_TOPMOST, curX, curY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            SetLayeredWindowAttributes(m_hwnd, 0, alpha, LWA_ALPHA);
            if (t >= 1.0) {
                KillTimer(m_hwnd, kPopupAnimTimerId);
                m_animating = false;
            }
            return 0;
        }
        break;

    case WM_LBUTTONUP: {
        int idx = hitTestIndex(GET_X_LPARAM(lParam) / scale, GET_Y_LPARAM(lParam) / scale);
        if (idx >= 0) invokeIndex(idx);
        else hide();
        return 0;
    }

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            hide();
            return 0;
        }
        if (wParam == VK_RETURN && m_hoverIdx >= 0) {
            invokeIndex(m_hoverIdx);
            return 0;
        }
        if (wParam == VK_DOWN || wParam == VK_UP) {
            int n = static_cast<int>(m_items.size());
            if (n > 0) {
                int step = (wParam == VK_DOWN) ? 1 : -1;
                int cur = m_hoverIdx < 0 ? (step > 0 ? -1 : 0) : m_hoverIdx;
                for (int tries = 0; tries < n; ++tries) {
                    cur = (cur + step + n) % n;
                    if (!m_items[cur].isSeparator && m_items[cur].enabled) {
                        m_hoverIdx = cur;
                        InvalidateRect(m_hwnd, nullptr, FALSE);
                        break;
                    }
                }
            }
            return 0;
        }
        break;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        onPaint();
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

void CustomPopupMenu::onPaint() {
    PAINTSTRUCT ps{};
    BeginPaint(m_hwnd, &ps);

    if (!m_rt && m_d2dFactory) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
        props.dpiX = static_cast<float>(m_dpi);
        props.dpiY = static_cast<float>(m_dpi);
        D2D1_SIZE_U sz = D2D1::SizeU(static_cast<UINT32>(std::max(1, m_widthPx)), static_cast<UINT32>(std::max(1, m_heightPx)));
        m_d2dFactory->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(m_hwnd, sz), &m_rt);
    }
    if (!m_rt) {
        EndPaint(m_hwnd, &ps);
        return;
    }

    float scale = static_cast<float>(m_dpi) / 96.0f;
    float wDip = m_widthPx / scale;
    float hDip = m_heightPx / scale;

    D2D1_COLOR_F bg = m_lightUi ? col(249, 249, 251) : col(40, 40, 44);
    D2D1_COLOR_F border = m_lightUi ? col(212, 214, 222) : col(66, 66, 72);
    D2D1_COLOR_F hoverBg = m_lightUi ? col(230, 234, 244) : col(58, 60, 68);
    D2D1_COLOR_F sepCol = m_lightUi ? col(224, 226, 232) : col(58, 58, 64);
    D2D1_COLOR_F textCol = m_lightUi ? col(24, 24, 27) : col(244, 244, 247);
    D2D1_COLOR_F mutedCol = m_lightUi ? col(110, 114, 124) : col(152, 152, 162);
    D2D1_COLOR_F disabledCol = m_lightUi ? col(175, 178, 188) : col(98, 98, 108);
    D2D1_COLOR_F accentCol = colHex(m_accentRgb);

    m_rt->BeginDraw();
    ID2D1SolidColorBrush* br = nullptr;
    m_rt->CreateSolidColorBrush(bg, &br);
    if (br) {
        m_rt->FillRectangle(D2D1::RectF(0, 0, wDip, hDip), br);

        for (size_t i = 0; i < m_items.size(); ++i) {
            const auto& it = m_items[i];
            const auto& r = m_itemRects[i];
            if (it.isSeparator) {
                float y = (r.top + r.bottom) * 0.5f;
                br->SetColor(sepCol);
                m_rt->DrawLine(D2D1::Point2F(r.left + 8.0f, y), D2D1::Point2F(r.right - 8.0f, y), br, 1.0f);
                continue;
            }

            if (static_cast<int>(i) == m_hoverIdx && it.enabled) {
                D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 7.0f, 7.0f);
                br->SetColor(hoverBg);
                m_rt->FillRoundedRectangle(rr, br);

                if (m_mouseInside && m_d2dFactory) {
                    ID2D1RoundedRectangleGeometry* geom = nullptr;
                    if (SUCCEEDED(m_d2dFactory->CreateRoundedRectangleGeometry(rr, &geom)) && geom) {
                        D2D1_GRADIENT_STOP fillStops[3]{
                            {0.0f, D2D1::ColorF(accentCol.r, accentCol.g, accentCol.b, m_lightUi ? 0.14f : 0.18f)},
                            {0.55f, D2D1::ColorF(1.0f, 1.0f, 1.0f, m_lightUi ? 0.05f : 0.06f)},
                            {1.0f, D2D1::ColorF(0, 0, 0, 0.0f)},
                        };
                        ID2D1GradientStopCollection* fillCol = nullptr;
                        if (SUCCEEDED(m_rt->CreateGradientStopCollection(fillStops, 3, &fillCol)) && fillCol) {
                            ID2D1RadialGradientBrush* rad = nullptr;
                            if (SUCCEEDED(m_rt->CreateRadialGradientBrush(
                                    D2D1::RadialGradientBrushProperties(m_mouseDip, D2D1::Point2F(0, 0), 120.0f, 44.0f),
                                    fillCol, &rad)) && rad) {
                                m_rt->FillGeometry(geom, rad);
                                rad->Release();
                            }
                            fillCol->Release();
                        }

                        D2D1_GRADIENT_STOP edgeStops[2]{
                            {0.0f, D2D1::ColorF(accentCol.r, accentCol.g, accentCol.b, m_lightUi ? 0.35f : 0.45f)},
                            {1.0f, D2D1::ColorF(m_lightUi ? 0.0f : 1.0f, m_lightUi ? 0.0f : 1.0f, m_lightUi ? 0.0f : 1.0f, 0.08f)},
                        };
                        ID2D1GradientStopCollection* edgeCol = nullptr;
                        if (SUCCEEDED(m_rt->CreateGradientStopCollection(edgeStops, 2, &edgeCol)) && edgeCol) {
                            ID2D1RadialGradientBrush* edgeRad = nullptr;
                            if (SUCCEEDED(m_rt->CreateRadialGradientBrush(
                                    D2D1::RadialGradientBrushProperties(m_mouseDip, D2D1::Point2F(0, 0), 115.0f, 42.0f),
                                    edgeCol, &edgeRad)) && edgeRad) {
                                m_rt->DrawGeometry(geom, edgeRad, 1.0f);
                                edgeRad->Release();
                            }
                            edgeCol->Release();
                        }
                        geom->Release();
                    }
                }
            }

            float cy = (r.top + r.bottom) * 0.5f;
            float leftPad = m_anyLeadingGlyph ? (r.left + 28.0f) : (r.left + 13.0f);

            if (it.checked) {
                br->SetColor(accentCol);
                m_rt->DrawLine(D2D1::Point2F(r.left + 10.0f, cy), D2D1::Point2F(r.left + 13.5f, cy + 3.5f), br, 1.6f);
                m_rt->DrawLine(D2D1::Point2F(r.left + 13.5f, cy + 3.5f), D2D1::Point2F(r.left + 19.5f, cy - 3.5f), br, 1.6f);
            } else if (it.hasAccentDot) {
                br->SetColor(colHex(it.accentRgb));
                m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + 14.5f, cy), 4.5f, 4.5f), br);
            }

            float rightMargin = r.right - 10.0f;
            if (!it.submenu.empty()) {
                br->SetColor(mutedCol);
                float cx = r.right - 12.0f;
                m_rt->DrawLine(D2D1::Point2F(cx - 2.5f, cy - 3.5f), D2D1::Point2F(cx + 1.5f, cy), br, 1.35f);
                m_rt->DrawLine(D2D1::Point2F(cx + 1.5f, cy), D2D1::Point2F(cx - 2.5f, cy + 3.5f), br, 1.35f);
                rightMargin -= 18.0f;
            } else if (!it.shortcut.empty() && m_shortcutFmt) {
                br->SetColor(mutedCol);
                D2D1_RECT_F sRect = D2D1::RectF(leftPad, r.top, rightMargin, r.bottom);
                m_rt->DrawTextW(it.shortcut.c_str(), static_cast<UINT32>(it.shortcut.size()), m_shortcutFmt, sRect, br);
                rightMargin -= static_cast<float>(it.shortcut.size()) * 6.8f + 12.0f;
            }

            if (m_labelFmt) {
                br->SetColor(it.enabled ? textCol : disabledCol);
                D2D1_RECT_F lRect = D2D1::RectF(leftPad, r.top, std::max(leftPad + 20.0f, rightMargin), r.bottom);
                m_rt->DrawTextW(it.label.c_str(), static_cast<UINT32>(it.label.size()), m_labelFmt, lRect, br);
            }
        }

        br->SetColor(border);
        m_rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, wDip - 0.5f, hDip - 0.5f), br, 1.0f);
        br->Release();
    }

    if (m_rt->EndDraw() == D2DERR_RECREATE_TARGET) {
        m_rt->Release();
        m_rt = nullptr;
    }
    EndPaint(m_hwnd, &ps);
}

} // namespace lynxion
