#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace lynxion {

struct ChromiumCallbacks {
    std::function<void()> onStateChanged;
    std::function<void(const std::string& jsonPayload)> onBridgeMessage;
    std::function<void(bool offlineOrNetError, const std::string& url, int errorCode)> onNavigationFailed;
    std::function<void(const std::string& url)> onLynxionUrlRequested;
};

// Lightweight Edge WebView2 (Chromium) container for "Multi-engine Switching"
class ChromiumView {
public:
    ChromiumView(
        HWND parentHwnd,
        const RECT& bounds,
        const std::wstring& userDataDir,
        bool incognito,
        ChromiumCallbacks callbacks);
    ~ChromiumView();

    ChromiumView(const ChromiumView&) = delete;
    ChromiumView& operator=(const ChromiumView&) = delete;

    static bool isAvailable();

    HWND hwnd() const { return m_hostHwnd; }
    bool isReady() const { return m_ready; }

    void loadUrl(const std::wstring& url);
    void loadHtml(const std::string& html, const std::wstring& virtualUrl, const std::wstring& title);
    void reload();
    void stopLoading();
    void goBack();
    void goForward();
    void setZoom(double factor);
    double zoom() const { return m_zoom; }
    void openInspector();
    void evalJs(const std::string& script);

    void show(const RECT& bounds);
    void hide();
    void setBounds(const RECT& bounds);
    void focusContent();

    const std::wstring& title() const { return m_title; }
    const std::wstring& url() const { return m_url; }
    bool isLoading() const { return m_loading; }
    bool canGoBack() const { return m_canGoBack; }
    bool canGoForward() const { return m_canGoForward; }

    struct Impl;

private:
    static LRESULT CALLBACK hostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void syncFromWebView();

    HWND m_parentHwnd = nullptr;
    HWND m_hostHwnd = nullptr;
    std::wstring m_userDataDir;
    bool m_incognito = false;
    ChromiumCallbacks m_cb;

    bool m_ready = false;
    bool m_destroyed = false;
    bool m_loading = false;
    bool m_canGoBack = false;
    bool m_canGoForward = false;
    double m_zoom = 1.0;
    std::wstring m_title = L"New Tab";
    std::wstring m_url;
    std::wstring m_virtualUrl;
    std::wstring m_pendingUrl;
    std::string m_pendingHtml;
    std::wstring m_pendingTitle;

    std::unique_ptr<Impl> m_impl;
};

} // namespace lynxion
