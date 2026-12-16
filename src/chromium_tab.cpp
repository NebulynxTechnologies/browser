#include "chromium_tab.h"
#include "browser_state.h"

#include <objidl.h>
#include <unknwn.h>
#include <algorithm>
#include <atomic>
#include <filesystem>

namespace fs = std::filesystem;

namespace lynxion {

namespace {

constexpr wchar_t kChromiumHostClass[] = L"LynxionChromiumViewHost";

// Minimal ABI-compatible WebView2 COM definitions matching Edge WebView2 Core
struct WvEventRegistrationToken {
    int64_t value = 0;
};

struct ICoreWebView2SettingsVtbl;
struct ICoreWebView2Vtbl;
struct ICoreWebView2ControllerVtbl;
struct ICoreWebView2EnvironmentVtbl;
struct ICoreWebView2NavigationCompletedEventArgsVtbl;
struct ICoreWebView2WebMessageReceivedEventArgsVtbl;

struct __declspec(uuid("e562e4f0-d7fa-43ac-8d71-c05150499f00")) __declspec(novtable)
IWV2Settings : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_IsScriptEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsScriptEnabled(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsWebMessageEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsWebMessageEnabled(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AreDefaultScriptDialogsEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AreDefaultScriptDialogsEnabled(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsStatusBarEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsStatusBarEnabled(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AreDevToolsEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AreDevToolsEnabled(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AreDefaultContextMenusEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AreDefaultContextMenusEnabled(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AreHostObjectsAllowed(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AreHostObjectsAllowed(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsZoomControlEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsZoomControlEnabled(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsBuiltInErrorPageEnabled(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsBuiltInErrorPageEnabled(BOOL) = 0;
};

struct __declspec(uuid("30d68b7d-20d9-4752-a9ca-ec8448fbb5c1")) __declspec(novtable)
IWV2NavCompletedArgs : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_IsSuccess(BOOL* isSuccess) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_WebErrorStatus(int* status) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_NavigationId(UINT64* id) = 0;
};

struct __declspec(uuid("0f99a40c-e962-4207-9e92-e3d542eff849")) __declspec(novtable)
IWV2WebMessageArgs : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_Source(LPWSTR* source) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_webMessageAsJson(LPWSTR* webMessageAsJson) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetWebMessageAsString(LPWSTR* webMessageAsString) = 0;
};

struct __declspec(uuid("76eceacb-0462-4d94-ac83-423a6793775e")) __declspec(novtable)
IWV2Core : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_Settings(IWV2Settings**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Source(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Navigate(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE NavigateToString(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_NavigationStarting(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_NavigationStarting(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ContentLoading(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ContentLoading(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_SourceChanged(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_SourceChanged(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_HistoryChanged(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_HistoryChanged(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_NavigationCompleted(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_NavigationCompleted(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameNavigationStarting(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameNavigationStarting(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameNavigationCompleted(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameNavigationCompleted(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ScriptDialogOpening(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ScriptDialogOpening(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_PermissionRequested(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_PermissionRequested(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ProcessFailed(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ProcessFailed(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE AddScriptToExecuteOnDocumentCreated(LPCWSTR, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveScriptToExecuteOnDocumentCreated(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE ExecuteScript(LPCWSTR, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE CapturePreview(int, IUnknown*, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Reload() = 0;
    virtual HRESULT STDMETHODCALLTYPE PostWebMessageAsJson(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE PostWebMessageAsString(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_WebMessageReceived(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_WebMessageReceived(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE CallDevToolsProtocolMethod(LPCWSTR, LPCWSTR, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_BrowserProcessId(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_CanGoBack(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_CanGoForward(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GoBack() = 0;
    virtual HRESULT STDMETHODCALLTYPE GoForward() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDevToolsProtocolEventReceiver(LPCWSTR, IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Stop() = 0;
    virtual HRESULT STDMETHODCALLTYPE add_NewWindowRequested(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_NewWindowRequested(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_DocumentTitleChanged(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_DocumentTitleChanged(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DocumentTitle(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE AddHostObjectToScript(LPCWSTR, VARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveHostObjectFromScript(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE OpenDevToolsWindow() = 0;
};

struct __declspec(uuid("4d00c0d1-9434-4eb6-8078-8697a560334f")) __declspec(novtable)
IWV2Controller : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Bounds(RECT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Bounds(RECT) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ZoomFactor(double*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_ZoomFactor(double) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ZoomFactorChanged(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ZoomFactorChanged(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBoundsAndZoomFactor(RECT, double) = 0;
    virtual HRESULT STDMETHODCALLTYPE MoveFocus(int) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_MoveFocusRequested(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_MoveFocusRequested(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_GotFocus(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_GotFocus(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_LostFocus(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_LostFocus(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_AcceleratorKeyPressed(IUnknown*, WvEventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_AcceleratorKeyPressed(WvEventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ParentWindow(HWND*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_ParentWindow(HWND) = 0;
    virtual HRESULT STDMETHODCALLTYPE NotifyParentWindowPositionChanged() = 0;
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
    virtual HRESULT STDMETHODCALLTYPE get_CoreWebView2(IWV2Core**) = 0;
};

struct __declspec(uuid("b96d755e-0319-4e92-a296-23436f46a1fc")) __declspec(novtable)
IWV2Environment : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND, IUnknown*) = 0;
};

template <typename Arg1, typename Fn>
class WvComCallback : public IUnknown {
public:
    explicit WvComCallback(Fn fn) : m_fn(std::move(fn)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = static_cast<IUnknown*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    virtual HRESULT STDMETHODCALLTYPE Invoke(Arg1 a1, IUnknown* a2) {
        m_fn(a1, a2);
        return S_OK;
    }
private:
    ~WvComCallback() = default;
    std::atomic<ULONG> m_ref{1};
    Fn m_fn;
};

template <typename Fn>
IUnknown* makeCreatedHandler(Fn fn) {
    return new WvComCallback<HRESULT, Fn>(std::move(fn));
}

template <typename Fn>
IUnknown* makeEventHandler(Fn fn) {
    return new WvComCallback<IUnknown*, Fn>(std::move(fn));
}

using CreateWv2EnvFn = HRESULT(STDAPICALLTYPE*)(PCWSTR browserExecutableFolder, PCWSTR userDataFolder, IUnknown* options, IUnknown* createdHandler);

HMODULE loadWebView2Loader() {
    static HMODULE mod = []() -> HMODULE {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        fs::path beside = fs::path(exePath).parent_path() / L"WebView2Loader.dll";
        if (fs::exists(beside)) {
            if (HMODULE h = LoadLibraryW(beside.c_str())) return h;
        }
        return LoadLibraryW(L"WebView2Loader.dll");
    }();
    return mod;
}

} // namespace

struct ChromiumView::Impl {
    IWV2Controller* controller = nullptr;
    IWV2Core* core = nullptr;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    ~Impl() {
        alive->store(false);
        if (core) { core->Release(); core = nullptr; }
        if (controller) { controller->Close(); controller->Release(); controller = nullptr; }
    }
};

bool ChromiumView::isAvailable() {
    HMODULE h = loadWebView2Loader();
    return h && GetProcAddress(h, "CreateCoreWebView2EnvironmentWithOptions") != nullptr;
}

LRESULT CALLBACK ChromiumView::hostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ChromiumView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_SIZE && self && self->m_impl && self->m_impl->controller) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        self->m_impl->controller->put_Bounds(rc);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

ChromiumView::ChromiumView(
    HWND parentHwnd,
    const RECT& bounds,
    const std::wstring& userDataDir,
    bool incognito,
    ChromiumCallbacks callbacks)
    : m_parentHwnd(parentHwnd)
    , m_userDataDir(userDataDir)
    , m_incognito(incognito)
    , m_cb(std::move(callbacks))
    , m_impl(std::make_unique<Impl>()) {

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = hostWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kChromiumHostClass;
    RegisterClassExW(&wc);

    int w = std::max<int>(1, bounds.right - bounds.left);
    int h = std::max<int>(1, bounds.bottom - bounds.top);
    m_hostHwnd = CreateWindowExW(
        0, kChromiumHostClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        bounds.left, bounds.top, w, h, parentHwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    SetWindowLongPtrW(m_hostHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    HMODULE loader = loadWebView2Loader();
    auto createEnv = loader ? reinterpret_cast<CreateWv2EnvFn>(GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions")) : nullptr;
    if (!createEnv) return;

    std::wstring dataPath = m_incognito
        ? (fs::temp_directory_path() / (L"lynxion_inc_" + std::to_wstring(GetCurrentProcessId()))).wstring()
        : (fs::path(m_userDataDir) / L"webview2").wstring();

    auto aliveFlag = m_impl->alive;
    auto* envHandler = makeCreatedHandler([this, aliveFlag](HRESULT hr, IUnknown* rawEnv) {
        if (!aliveFlag->load() || FAILED(hr) || !rawEnv) return;
        auto* env = reinterpret_cast<IWV2Environment*>(rawEnv);
        auto* ctrlHandler = makeCreatedHandler([this, aliveFlag](HRESULT hr2, IUnknown* rawCtrl) {
            if (!aliveFlag->load() || FAILED(hr2) || !rawCtrl) return;
            auto* ctrl = reinterpret_cast<IWV2Controller*>(rawCtrl);
            ctrl->AddRef();
            m_impl->controller = ctrl;
            IWV2Core* core = nullptr;
            if (SUCCEEDED(ctrl->get_CoreWebView2(&core)) && core) {
                m_impl->core = core;
                IWV2Settings* settings = nullptr;
                if (SUCCEEDED(core->get_Settings(&settings)) && settings) {
                    settings->put_AreDefaultContextMenusEnabled(TRUE);
                    settings->put_AreDevToolsEnabled(TRUE);
                    settings->put_IsWebMessageEnabled(TRUE);
                    settings->Release();
                }
                // Bridge lynxion IPC shim inside Chromium pages so internal lynxion:// UI works identically
                core->AddScriptToExecuteOnDocumentCreated(
                    L"if (!window.webkit) window.webkit = {}; if (!window.webkit.messageHandlers) window.webkit.messageHandlers = {}; "
                    L"window.webkit.messageHandlers.lynxion = { postMessage: (p) => { try { window.chrome.webview.postMessage(JSON.stringify(p)); } catch(_){} return Promise.resolve(''); } };",
                    nullptr);

                WvEventRegistrationToken tok{};
                core->add_DocumentTitleChanged(makeEventHandler([this, aliveFlag](IUnknown*, IUnknown*) {
                    if (aliveFlag->load()) syncFromWebView();
                }), &tok);
                core->add_SourceChanged(makeEventHandler([this, aliveFlag](IUnknown*, IUnknown*) {
                    if (aliveFlag->load()) syncFromWebView();
                }), &tok);
                core->add_NavigationCompleted(makeEventHandler([this, aliveFlag](IUnknown*, IUnknown* argsUnk) {
                    if (!aliveFlag->load()) return;
                    m_loading = false;
                    if (argsUnk) {
                        auto* args = reinterpret_cast<IWV2NavCompletedArgs*>(argsUnk);
                        BOOL ok = TRUE;
                        int errStatus = 0;
                        args->get_IsSuccess(&ok);
                        args->get_WebErrorStatus(&errStatus);
                        if (!ok && m_cb.onNavigationFailed) {
                            m_cb.onNavigationFailed(errStatus == 3 || errStatus == 4 || errStatus == 8, wideToUtf8(m_url), errStatus);
                        }
                    }
                    syncFromWebView();
                }), &tok);
                core->add_WebMessageReceived(makeEventHandler([this, aliveFlag](IUnknown*, IUnknown* msgUnk) {
                    if (!aliveFlag->load() || !msgUnk || !m_cb.onBridgeMessage) return;
                    auto* msg = reinterpret_cast<IWV2WebMessageArgs*>(msgUnk);
                    LPWSTR s = nullptr;
                    if (SUCCEEDED(msg->TryGetWebMessageAsString(&s)) && s) {
                        m_cb.onBridgeMessage(wideToUtf8(s));
                        CoTaskMemFree(s);
                    }
                }), &tok);
            }
            RECT rc{};
            GetClientRect(m_hostHwnd, &rc);
            ctrl->put_Bounds(rc);
            ctrl->put_IsVisible(IsWindowVisible(m_hostHwnd) != FALSE);
            m_ready = true;
            if (!m_pendingHtml.empty()) {
                std::string hCopy = std::move(m_pendingHtml);
                loadHtml(hCopy, m_virtualUrl, m_pendingTitle);
            } else if (!m_pendingUrl.empty()) {
                std::wstring uCopy = std::move(m_pendingUrl);
                loadUrl(uCopy);
            }
        });
        env->CreateCoreWebView2Controller(m_hostHwnd, ctrlHandler);
        ctrlHandler->Release();
    });

    createEnv(nullptr, dataPath.c_str(), nullptr, envHandler);
    envHandler->Release();
}

ChromiumView::~ChromiumView() {
    m_destroyed = true;
    m_impl.reset();
    if (m_hostHwnd) {
        DestroyWindow(m_hostHwnd);
        m_hostHwnd = nullptr;
    }
}

void ChromiumView::syncFromWebView() {
    if (!m_impl || !m_impl->core) return;
    LPWSTR wUrl = nullptr;
    if (SUCCEEDED(m_impl->core->get_Source(&wUrl)) && wUrl) {
        std::wstring sUrl = wUrl;
        CoTaskMemFree(wUrl);
        if (sUrl.rfind(L"data:", 0) != 0 && sUrl != L"about:blank") {
            m_virtualUrl.clear();
            m_url = std::move(sUrl);
        }
    }
    LPWSTR wTitle = nullptr;
    if (SUCCEEDED(m_impl->core->get_DocumentTitle(&wTitle)) && wTitle) {
        std::wstring sTitle = wTitle;
        CoTaskMemFree(wTitle);
        if (!sTitle.empty()) m_title = std::move(sTitle);
    }
    BOOL back = FALSE, fwd = FALSE;
    m_impl->core->get_CanGoBack(&back);
    m_impl->core->get_CanGoForward(&fwd);
    m_canGoBack = (back != FALSE);
    m_canGoForward = (fwd != FALSE);
    if (m_cb.onStateChanged) m_cb.onStateChanged();
}

void ChromiumView::loadUrl(const std::wstring& url) {
    m_url = url;
    m_virtualUrl.clear();
    m_loading = true;
    if (!m_ready || !m_impl || !m_impl->core) {
        m_pendingUrl = url;
        m_pendingHtml.clear();
        return;
    }
    m_impl->core->Navigate(url.c_str());
    if (m_cb.onStateChanged) m_cb.onStateChanged();
}

void ChromiumView::loadHtml(const std::string& html, const std::wstring& virtualUrl, const std::wstring& title) {
    m_virtualUrl = virtualUrl;
    m_url = virtualUrl;
    m_title = title;
    m_loading = false;
    if (!m_ready || !m_impl || !m_impl->core) {
        m_pendingHtml = html;
        m_pendingTitle = title;
        return;
    }
    m_impl->core->NavigateToString(utf8ToWide(html).c_str());
    if (m_cb.onStateChanged) m_cb.onStateChanged();
}

void ChromiumView::reload() {
    if (m_impl && m_impl->core) m_impl->core->Reload();
}

void ChromiumView::stopLoading() {
    if (m_impl && m_impl->core) m_impl->core->Stop();
    m_loading = false;
}

void ChromiumView::goBack() {
    if (m_impl && m_impl->core) m_impl->core->GoBack();
}

void ChromiumView::goForward() {
    if (m_impl && m_impl->core) m_impl->core->GoForward();
}

void ChromiumView::setZoom(double factor) {
    m_zoom = std::clamp(factor, 0.3, 3.0);
    if (m_impl && m_impl->controller) m_impl->controller->put_ZoomFactor(m_zoom);
}

void ChromiumView::openInspector() {
    if (m_impl && m_impl->core) m_impl->core->OpenDevToolsWindow();
}

void ChromiumView::evalJs(const std::string& script) {
    if (m_impl && m_impl->core && !script.empty()) {
        m_impl->core->ExecuteScript(utf8ToWide(script).c_str(), nullptr);
    }
}

void ChromiumView::show(const RECT& bounds) {
    if (m_hostHwnd) {
        int w = std::max<int>(1, bounds.right - bounds.left);
        int h = std::max<int>(1, bounds.bottom - bounds.top);
        SetWindowPos(m_hostHwnd, HWND_TOP, bounds.left, bounds.top, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    }
    if (m_impl && m_impl->controller) m_impl->controller->put_IsVisible(TRUE);
}

void ChromiumView::hide() {
    if (m_hostHwnd) ShowWindow(m_hostHwnd, SW_HIDE);
    if (m_impl && m_impl->controller) m_impl->controller->put_IsVisible(FALSE);
}

void ChromiumView::setBounds(const RECT& bounds) {
    if (m_hostHwnd) {
        int w = std::max<int>(1, bounds.right - bounds.left);
        int h = std::max<int>(1, bounds.bottom - bounds.top);
        SetWindowPos(m_hostHwnd, nullptr, bounds.left, bounds.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void ChromiumView::focusContent() {
    if (m_hostHwnd) SetFocus(m_hostHwnd);
    if (m_impl && m_impl->controller) m_impl->controller->MoveFocus(0);
}

} // namespace lynxion
