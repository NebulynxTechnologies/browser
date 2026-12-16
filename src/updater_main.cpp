#include "json_lite.h"

#include <d2d1.h>
#include <dwrite.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <wincodec.h>
#include <winhttp.h>
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

inline constexpr const char* kCurrentVersion = "0.1.0";
inline constexpr wchar_t kGitHubLatestApi[] = L"https://api.github.com/repos/NebulynxTechnologies/browser/releases/latest";
inline constexpr wchar_t kUpdaterClass[] = L"LynxionUpdaterWindow";
inline constexpr UINT WM_APP_UPD_STATE = WM_APP + 20;
inline constexpr UINT WM_APP_UPD_DONE = WM_APP + 21;
inline constexpr UINT_PTR kAnimTimer = 1;

inline constexpr float kWinDipW = 680.0f;
inline constexpr float kWinDipH = 205.0f;
inline constexpr float kShadowPad = 8.0f;

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring toLowerW(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

bool isProcessElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION elev{};
    DWORD sz = sizeof(elev);
    bool ok = GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &sz) && elev.TokenIsElevated != 0;
    CloseHandle(tok);
    return ok;
}

fs::path resolveInstallDir(const std::wstring& overrideDir) {
    if (!overrideDir.empty()) return fs::path(overrideDir);

    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    fs::path selfDir = fs::path(selfPath).parent_path();
    std::error_code ec;
    if (fs::exists(selfDir / L"lynxion.exe", ec)) {
        return selfDir;
    }

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_LOCAL_MACHINE,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Lynxion",
            0, KEY_READ | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH]{};
        DWORD bytes = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, L"InstallLocation", nullptr, &type, reinterpret_cast<BYTE*>(buf), &bytes) == ERROR_SUCCESS &&
            type == REG_SZ && buf[0] != L'\0') {
            RegCloseKey(hKey);
            return fs::path(buf);
        }
        RegCloseKey(hKey);
    }

    PWSTR progFiles = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &progFiles)) && progFiles) {
        fs::path pf = fs::path(progFiles) / L"Nebulynx" / L"Browser";
        CoTaskMemFree(progFiles);
        return pf;
    }
    return fs::path(L"C:\\Program Files\\Nebulynx\\Browser");
}

bool relaunchElevatedForUpdate(const fs::path& installDir, const fs::path& localZipPath) {
    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);

    std::wstring params = L"--apply --install-dir=\"" + installDir.wstring() + L"\"";
    if (!localZipPath.empty()) {
        params += L" --apply-zip=\"" + localZipPath.wstring() + L"\"";
    }

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOASYNC;
    sei.lpVerb = L"runas";
    sei.lpFile = selfPath;
    sei.lpParameters = params.c_str();
    sei.lpDirectory = installDir.c_str();
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) != FALSE;
}

void stopRunningBrowserInDir(const fs::path& installDir) {
    std::wstring prefix = toLowerW(installDir.lexically_normal().wstring());
    if (!prefix.empty() && prefix.back() != L'\\' && prefix.back() != L'/') {
        prefix.push_back(L'\\');
    }

    DWORD selfPid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == selfPid) continue;
            std::wstring exeName = toLowerW(pe.szExeFile);
            if (exeName != L"lynxion.exe" &&
                exeName != L"webkitwebprocess.exe" &&
                exeName != L"webkitnetworkprocess.exe" &&
                exeName != L"webkitgpuprocess.exe") {
                continue;
            }
            HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
            if (!hp) continue;
            wchar_t fullPath[MAX_PATH]{};
            DWORD cch = MAX_PATH;
            if (QueryFullProcessImageNameW(hp, 0, fullPath, &cch)) {
                std::wstring norm = toLowerW(fs::path(fullPath).lexically_normal().wstring());
                if (norm.rfind(prefix, 0) == 0) {
                    TerminateProcess(hp, 0);
                    WaitForSingleObject(hp, 2500);
                }
            }
            CloseHandle(hp);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

bool runHiddenProcess(const std::wstring& cmdLine) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
}

bool extractZipArchive(const fs::path& zipPath, const fs::path& destDir) {
    std::error_code ec;
    fs::create_directories(destDir, ec);

    // Windows 10/11 built-in bsdtar supports .zip natively & rapidly
    std::wstring tarCmd = L"tar.exe -xf \"" + zipPath.wstring() + L"\" -C \"" + destDir.wstring() + L"\"";
    if (runHiddenProcess(tarCmd)) {
        return true;
    }

    // Fallback to PowerShell Expand-Archive
    std::wstring psCmd =
        L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "
        L"\"Expand-Archive -LiteralPath '" + zipPath.wstring() + L"' -DestinationPath '" + destDir.wstring() + L"' -Force\"";
    return runHiddenProcess(psCmd);
}

void updateInstalledVersionRegistry(const std::string& latestVersion) {
    if (latestVersion.empty()) return;
    std::string clean = latestVersion;
    if (!clean.empty() && (clean[0] == 'v' || clean[0] == 'V')) clean.erase(clean.begin());
    std::wstring wver = utf8ToWide(clean);

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_LOCAL_MACHINE,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Lynxion",
            0, KEY_SET_VALUE | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS) {
        RegSetValueExW(
            hKey, L"DisplayVersion", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(wver.c_str()),
            static_cast<DWORD>((wver.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
    }
}

std::array<int, 3> parseSemver(const std::string& raw) {
    std::array<int, 3> v{0, 0, 0};
    size_t i = 0;
    while (i < raw.size() && (raw[i] == 'v' || raw[i] == 'V')) ++i;
    for (int part = 0; part < 3 && i < raw.size(); ++part) {
        int val = 0;
        while (i < raw.size() && raw[i] >= '0' && raw[i] <= '9') {
            val = val * 10 + (raw[i] - '0');
            ++i;
        }
        v[static_cast<size_t>(part)] = val;
        if (i < raw.size() && raw[i] == '.') ++i;
        else break;
    }
    return v;
}

bool isNewerVersion(const std::string& candidate, const std::string& current) {
    auto a = parseSemver(candidate);
    auto b = parseSemver(current);
    for (size_t i = 0; i < 3; ++i) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return false;
}

bool winHttpGetBytes(
    const std::wstring& url,
    std::vector<uint8_t>& outBytes,
    DWORD& outStatus,
    std::function<void(uint64_t, uint64_t)> onProgress = nullptr) {
    outBytes.clear();
    outStatus = 0;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return false;

    HINTERNET hSes = WinHttpOpen(
        L"Lynxion-Updater/0.1.0",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSes) return false;
    WinHttpSetTimeouts(hSes, 5000, 6000, 6000, 30000);

    HINTERNET hCon = WinHttpConnect(hSes, host, uc.nPort, 0);
    if (!hCon) { WinHttpCloseHandle(hSes); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hCon, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) { WinHttpCloseHandle(hCon); WinHttpCloseHandle(hSes); return false; }

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    const wchar_t* hdrs = L"Accept: application/vnd.github+json\r\n";
    bool ok = false;
    if (WinHttpSendRequest(hReq, hdrs, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD sz = sizeof(outStatus);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &sz, WINHTTP_NO_HEADER_INDEX);

        wchar_t clBuf[64]{};
        DWORD clSz = sizeof(clBuf);
        uint64_t totalLen = 0;
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, clBuf, &clSz, WINHTTP_NO_HEADER_INDEX)) {
            totalLen = _wcstoui64(clBuf, nullptr, 10);
        }

        if (outStatus >= 200 && outStatus < 300) {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                if (outBytes.size() + avail > 350 * 1024 * 1024) break;
                size_t oldSz = outBytes.size();
                outBytes.resize(oldSz + avail);
                DWORD read = 0;
                if (!WinHttpReadData(hReq, outBytes.data() + oldSz, avail, &read) || read == 0) {
                    outBytes.resize(oldSz);
                    break;
                }
                outBytes.resize(oldSz + read);
                if (onProgress) onProgress(outBytes.size(), totalLen);
            }
            ok = !outBytes.empty();
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hCon);
    WinHttpCloseHandle(hSes);
    return ok;
}

struct ReleaseInfo {
    bool checkedOk = false;
    bool updateAvailable = false;
    std::string latestVersion;
    std::string assetName;
    std::string assetUrl;
    bool isZip = false;
    std::string htmlUrl = "https://github.com/NebulynxTechnologies/browser/releases";
    std::string errorMsg;
};

ReleaseInfo fetchLatestGitHubRelease() {
    ReleaseInfo info;
    std::vector<uint8_t> body;
    DWORD status = 0;
    if (!winHttpGetBytes(kGitHubLatestApi, body, status)) {
        info.errorMsg = (status == 404)
            ? "No releases published yet on GitHub."
            : (status > 0 ? ("GitHub HTTP " + std::to_string(status)) : "Network error reaching GitHub.");
        return info;
    }
    lynxion::json::Value doc;
    std::string raw(reinterpret_cast<const char*>(body.data()), body.size());
    if (!lynxion::json::parse(raw, doc) || !doc.isObject()) {
        info.errorMsg = "Invalid JSON from GitHub Releases API.";
        return info;
    }
    info.checkedOk = true;
    if (const auto* t = doc.get("tag_name")) info.latestVersion = t->asString();
    if (const auto* u = doc.get("html_url")) info.htmlUrl = u->asString(info.htmlUrl);

    // Prefer update-x.y.z.zip, then any .zip, then fallback installer .exe
    std::string bestNamedZipUrl, bestNamedZipName;
    std::string anyZipUrl, anyZipName;
    std::string exeUrl, exeName;

    if (const auto* assets = doc.get("assets"); assets && assets->isArray()) {
        for (const auto& a : assets->asArray()) {
            if (!a.isObject()) continue;
            std::string name = a.get("name") ? a.get("name")->asString() : "";
            std::string dl = a.get("browser_download_url") ? a.get("browser_download_url")->asString() : "";
            if (dl.empty()) continue;
            std::string low = name;
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            if (low.ends_with(".zip")) {
                if (low.rfind("update-", 0) == 0 && bestNamedZipUrl.empty()) {
                    bestNamedZipUrl = dl;
                    bestNamedZipName = name;
                } else if (anyZipUrl.empty()) {
                    anyZipUrl = dl;
                    anyZipName = name;
                }
            } else if ((low.find("lynxion_installer") != std::string::npos || low.ends_with(".exe")) && exeUrl.empty()) {
                exeUrl = dl;
                exeName = name;
            }
        }
    }

    if (!bestNamedZipUrl.empty()) {
        info.assetUrl = bestNamedZipUrl;
        info.assetName = bestNamedZipName;
        info.isZip = true;
    } else if (!anyZipUrl.empty()) {
        info.assetUrl = anyZipUrl;
        info.assetName = anyZipName;
        info.isZip = true;
    } else if (!exeUrl.empty()) {
        info.assetUrl = exeUrl;
        info.assetName = exeName;
        info.isZip = false;
    }

    if (!info.latestVersion.empty() && isNewerVersion(info.latestVersion, kCurrentVersion)) {
        info.updateAvailable = true;
    }
    return info;
}

std::vector<uint8_t> loadRcData(int resId) {
    HRSRC hr = FindResourceW(nullptr, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hr) return {};
    DWORD sz = SizeofResource(nullptr, hr);
    HGLOBAL hg = LoadResource(nullptr, hr);
    if (!hg || sz == 0) return {};
    const void* ptr = LockResource(hg);
    if (!ptr) return {};
    const auto* b = static_cast<const uint8_t*>(ptr);
    return std::vector<uint8_t>(b, b + sz);
}

class UpdaterWindow {
public:
    explicit UpdaterWindow(HINSTANCE hInst) : m_hInst(hInst) {}
    ~UpdaterWindow() { cleanup(); }
    int run(int nCmdShow, bool autoDownload, bool applyMode, bool noLaunch, fs::path installDir, fs::path localZipPath);

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void initResources();
    void cleanup();
    void render();
    void startWorker();
    void startDownloadAndApply();
    bool applyZipToInstallDir(const fs::path& zipPath, const std::string& verTag);

    HINSTANCE m_hInst = nullptr;
    HWND m_hwnd = nullptr;
    UINT m_dpi = 96;
    ID2D1Factory* m_d2d = nullptr;
    IDWriteFactory* m_dwrite = nullptr;
    ID2D1DCRenderTarget* m_rt = nullptr;
    ID2D1Bitmap* m_logoBmp = nullptr;
    IDWriteTextFormat* m_btnFmt = nullptr;
    IDWriteTextFormat* m_statusFmt = nullptr;
    IWICImagingFactory* m_wic = nullptr;
    HANDLE m_fontMem = nullptr;
    HDC m_memDc = nullptr;
    HBITMAP m_dib = nullptr;
    HBITMAP m_oldBmp = nullptr;
    int m_pxW = 0, m_pxH = 0;

    D2D1_RECT_F m_primaryBtnRect{};
    D2D1_RECT_F m_closeBtnRect{};
    bool m_hoverPrimary = false;
    bool m_hoverClose = false;

    std::atomic<int> m_pct{12};
    float m_dispPct = 0.12f;
    bool m_busy = true;
    bool m_canAction = false;
    bool m_autoDownload = false;
    bool m_applyMode = false;
    bool m_noLaunch = false;
    fs::path m_installDir;
    fs::path m_localZipPath;
    std::wstring m_statusText = L"Checking for Lynxion updates...";
    std::wstring m_actionLabel = L"Update";
    ReleaseInfo m_release;
    std::thread m_worker;
};

void UpdaterWindow::initResources() {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2d);
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_dwrite));
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wic));

    auto fontBytes = loadRcData(202);
    DWORD cnt = 0;
    if (!fontBytes.empty()) {
        m_fontMem = AddFontMemResourceEx(fontBytes.data(), static_cast<DWORD>(fontBytes.size()), nullptr, &cnt);
    }
    const wchar_t* fam = (m_fontMem && cnt > 0) ? L"Outfit" : L"Segoe UI";
    if (m_dwrite) {
        m_dwrite->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 14.5f, L"", &m_btnFmt);
        if (m_btnFmt) {
            m_btnFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_btnFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        m_dwrite->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 15.0f, L"", &m_statusFmt);
        if (m_statusFmt) {
            m_statusFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            m_statusFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }
    if (m_d2d) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        props.dpiX = static_cast<float>(m_dpi);
        props.dpiY = static_cast<float>(m_dpi);
        m_d2d->CreateDCRenderTarget(&props, &m_rt);
    }
    if (m_rt && m_wic) {
        auto logoBytes = loadRcData(201);
        IWICStream* st = nullptr;
        IWICBitmapDecoder* dec = nullptr;
        if (!logoBytes.empty() && SUCCEEDED(m_wic->CreateStream(&st)) && st) {
            if (SUCCEEDED(st->InitializeFromMemory(logoBytes.data(), static_cast<DWORD>(logoBytes.size())))) {
                m_wic->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnDemand, &dec);
            }
            st->Release();
        }
        if (dec) {
            IWICBitmapFrameDecode* fr = nullptr;
            IWICFormatConverter* cv = nullptr;
            if (SUCCEEDED(dec->GetFrame(0, &fr)) && fr) {
                if (SUCCEEDED(m_wic->CreateFormatConverter(&cv)) && cv) {
                    if (SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeMedianCut))) {
                        m_rt->CreateBitmapFromWicBitmap(cv, nullptr, &m_logoBmp);
                    }
                    cv->Release();
                }
                fr->Release();
            }
            dec->Release();
        }
    }
}

void UpdaterWindow::cleanup() {
    if (m_worker.joinable()) m_worker.join();
    if (m_logoBmp) { m_logoBmp->Release(); m_logoBmp = nullptr; }
    if (m_btnFmt) { m_btnFmt->Release(); m_btnFmt = nullptr; }
    if (m_statusFmt) { m_statusFmt->Release(); m_statusFmt = nullptr; }
    if (m_rt) { m_rt->Release(); m_rt = nullptr; }
    if (m_wic) { m_wic->Release(); m_wic = nullptr; }
    if (m_dwrite) { m_dwrite->Release(); m_dwrite = nullptr; }
    if (m_d2d) { m_d2d->Release(); m_d2d = nullptr; }
    if (m_fontMem) { RemoveFontMemResourceEx(m_fontMem); m_fontMem = nullptr; }
    if (m_memDc && m_oldBmp) { SelectObject(m_memDc, m_oldBmp); m_oldBmp = nullptr; }
    if (m_dib) { DeleteObject(m_dib); m_dib = nullptr; }
    if (m_memDc) { DeleteDC(m_memDc); m_memDc = nullptr; }
}

void UpdaterWindow::render() {
    if (!m_hwnd || !m_rt) return;
    float s = static_cast<float>(m_dpi) / 96.0f;
    int pxW = static_cast<int>(std::lround(kWinDipW * s));
    int pxH = static_cast<int>(std::lround(kWinDipH * s));
    if (pxW != m_pxW || pxH != m_pxH || !m_dib) {
        if (m_memDc && m_oldBmp) { SelectObject(m_memDc, m_oldBmp); m_oldBmp = nullptr; }
        if (m_dib) { DeleteObject(m_dib); m_dib = nullptr; }
        if (!m_memDc) m_memDc = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = pxW;
        bmi.bmiHeader.biHeight = -pxH;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        m_dib = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (m_memDc && m_dib) { m_oldBmp = static_cast<HBITMAP>(SelectObject(m_memDc, m_dib)); m_pxW = pxW; m_pxH = pxH; }
    }
    if (!m_memDc || !m_dib) return;

    m_rt->SetDpi(static_cast<float>(m_dpi), static_cast<float>(m_dpi));
    RECT bindRc{0, 0, m_pxW, m_pxH};
    if (FAILED(m_rt->BindDC(m_memDc, &bindRc))) return;

    D2D1_RECT_F card = D2D1::RectF(kShadowPad, kShadowPad, kWinDipW - kShadowPad, kWinDipH - kShadowPad);
    m_primaryBtnRect = D2D1::RectF(card.right - 154.0f, card.bottom - 62.0f, card.right - 34.0f, card.bottom - 26.0f);
    m_closeBtnRect = D2D1::RectF(m_primaryBtnRect.left - 110.0f, m_primaryBtnRect.top, m_primaryBtnRect.left - 10.0f, m_primaryBtnRect.bottom);

    m_rt->BeginDraw();
    m_rt->Clear(D2D1::ColorF(0, 0.0f));
    ID2D1SolidColorBrush* br = nullptr;
    m_rt->CreateSolidColorBrush(D2D1::ColorF(22 / 255.0f, 22 / 255.0f, 25 / 255.0f, 1.0f), &br);
    if (br) {
        D2D1_ROUNDED_RECT cardRR = D2D1::RoundedRect(card, 38.0f, 38.0f);
        m_rt->FillRoundedRectangle(cardRR, br);
        br->SetColor(D2D1::ColorF(1, 1, 1, 0.10f));
        m_rt->DrawRoundedRectangle(cardRR, br, 1.0f);

        if (m_logoBmp) {
            D2D1_SIZE_F sz = m_logoBmp->GetSize();
            float asp = (sz.height > 0.0f) ? (sz.width / sz.height) : 3.55f;
            float lh = 76.0f;
            m_rt->DrawBitmap(m_logoBmp, D2D1::RectF(card.left + 32.0f, card.top + 22.0f, card.left + 32.0f + lh * asp, card.top + 22.0f + lh));
        }

        if (m_statusFmt) {
            br->SetColor(D2D1::ColorF(0.95f, 0.95f, 0.97f, 1.0f));
            m_rt->DrawTextW(m_statusText.c_str(), static_cast<UINT32>(m_statusText.size()), m_statusFmt,
                D2D1::RectF(card.left + 310.0f, card.top + 24.0f, card.right - 34.0f, card.top + 86.0f), br);
        }

        if (m_busy) {
            D2D1_RECT_F tr = D2D1::RectF(card.left + 36.0f, card.bottom - 30.0f, card.right - 36.0f, card.bottom - 23.0f);
            br->SetColor(D2D1::ColorF(0.25f, 0.25f, 0.28f, 1.0f));
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(tr, 3.5f, 3.5f), br);
            float fw = std::max(10.0f, (tr.right - tr.left) * std::clamp(m_dispPct, 0.0f, 1.0f));
            br->SetColor(D2D1::ColorF(0.90f, 0.90f, 0.94f, 1.0f));
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left, tr.top, std::min(tr.right, tr.left + fw), tr.bottom), 3.5f, 3.5f), br);
        } else {
            br->SetColor(D2D1::ColorF(1, 1, 1, m_hoverClose ? 0.16f : 0.09f));
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(m_closeBtnRect, 18.0f, 18.0f), br);
            if (m_btnFmt) {
                br->SetColor(D2D1::ColorF(0.94f, 0.94f, 0.96f, 1.0f));
                m_rt->DrawTextW(L"Close", 5, m_btnFmt, m_closeBtnRect, br);
            }
            if (m_canAction) {
                br->SetColor(m_hoverPrimary ? D2D1::ColorF(1, 1, 1, 1.0f) : D2D1::ColorF(0.90f, 0.90f, 0.93f, 1.0f));
                m_rt->FillRoundedRectangle(D2D1::RoundedRect(m_primaryBtnRect, 18.0f, 18.0f), br);
                if (m_btnFmt) {
                    br->SetColor(D2D1::ColorF(0.08f, 0.08f, 0.10f, 1.0f));
                    m_rt->DrawTextW(m_actionLabel.c_str(), static_cast<UINT32>(m_actionLabel.size()), m_btnFmt, m_primaryBtnRect, br);
                }
            }
        }
        br->Release();
    }
    m_rt->EndDraw();

    POINT ptSrc{0, 0};
    SIZE szWnd{m_pxW, m_pxH};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC sdc = GetDC(nullptr);
    UpdateLayeredWindow(m_hwnd, sdc, nullptr, &szWnd, m_memDc, &ptSrc, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, sdc);
}

bool UpdaterWindow::applyZipToInstallDir(const fs::path& zipPath, const std::string& verTag) {
    std::error_code ec;
    if (!fs::exists(zipPath, ec)) return false;

    m_pct = 68;
    m_statusText = L"Extracting update package...";
    PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);

    fs::path stageDir = fs::temp_directory_path(ec) / L"LynxionUpdate" / (L"stage_" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(stageDir, ec);
    fs::create_directories(stageDir, ec);

    if (!extractZipArchive(zipPath, stageDir)) {
        fs::remove_all(stageDir, ec);
        return false;
    }

    // Unwrap single nested folder if update-x.y.z.zip contains a top-level wrapper directory
    fs::path payloadRoot = stageDir;
    if (!fs::exists(stageDir / L"lynxion.exe", ec)) {
        int dirCount = 0;
        int fileCount = 0;
        fs::path onlySubdir;
        for (const auto& entry : fs::directory_iterator(stageDir, ec)) {
            if (entry.is_directory(ec)) {
                onlySubdir = entry.path();
                dirCount++;
            } else {
                fileCount++;
            }
        }
        if (dirCount == 1 && fileCount == 0 && !onlySubdir.empty()) {
            payloadRoot = onlySubdir;
        }
    }

    m_pct = 78;
    m_statusText = L"Installing to target folder...";
    PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);

    stopRunningBrowserInDir(m_installDir);
    fs::create_directories(m_installDir, ec);

    wchar_t selfPathBuf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPathBuf, MAX_PATH);
    std::wstring selfLower = toLowerW(fs::path(selfPathBuf).lexically_normal().wstring());

    std::vector<fs::path> files;
    for (const auto& entry : fs::recursive_directory_iterator(payloadRoot, ec)) {
        if (entry.is_regular_file(ec)) {
            files.push_back(fs::relative(entry.path(), payloadRoot, ec));
        }
    }
    if (files.empty()) {
        fs::remove_all(stageDir, ec);
        return false;
    }

    bool anyCopyFailed = false;
    size_t total = files.size();
    for (size_t i = 0; i < total; ++i) {
        fs::path src = payloadRoot / files[i];
        fs::path dst = (m_installDir / files[i]).lexically_normal();
        fs::create_directories(dst.parent_path(), ec);

        // If updating the running lynxion-updater.exe itself, move current image aside first
        if (toLowerW(dst.wstring()) == selfLower) {
            fs::path oldSelf = fs::path(dst.wstring() + L".old");
            MoveFileExW(dst.c_str(), oldSelf.c_str(), MOVEFILE_REPLACE_EXISTING);
            MoveFileExW(oldSelf.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        }

        if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
            anyCopyFailed = true;
        }

        int p = 78 + static_cast<int>(((i + 1) * 18ULL) / total);
        if (p > m_pct.load()) {
            m_pct = std::min(96, p);
        }
    }

    fs::remove_all(stageDir, ec);
    updateInstalledVersionRegistry(verTag);
    return !anyCopyFailed;
}

void UpdaterWindow::startWorker() {
    m_busy = true;
    m_pct = 15;
    SetTimer(m_hwnd, kAnimTimer, 16, nullptr);
    m_worker = std::thread([this]() {
        // Direct elevated update execution (--apply or --apply-zip)
        if (m_applyMode) {
            if (!m_localZipPath.empty()) {
                if (!isProcessElevated()) {
                    if (relaunchElevatedForUpdate(m_installDir, m_localZipPath)) {
                        PostMessageW(m_hwnd, WM_APP_UPD_DONE, 0, 0);
                        return;
                    }
                    m_busy = false;
                    m_canAction = true;
                    m_actionLabel = L"Retry Update";
                    m_statusText = L"Administrator permission is required to update.";
                    PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
                    return;
                }
                if (applyZipToInstallDir(m_localZipPath, "")) {
                    m_pct = 100;
                    m_statusText = L"Updated Lynxion!";
                    PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
                    Sleep(350);
                    if (!m_noLaunch) {
                        fs::path appExe = m_installDir / L"lynxion.exe";
                        if (fs::exists(appExe)) {
                            ShellExecuteW(nullptr, L"open", appExe.c_str(), nullptr, m_installDir.c_str(), SW_SHOWNORMAL);
                        }
                    }
                    PostMessageW(m_hwnd, WM_APP_UPD_DONE, 0, 0);
                } else {
                    m_busy = false;
                    m_canAction = true;
                    m_actionLabel = L"Retry Update";
                    m_statusText = L"Failed to extract update zip to install folder.";
                    PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
                }
                return;
            }
        }

        m_release = fetchLatestGitHubRelease();
        if (!m_release.checkedOk) {
            m_busy = false;
            m_canAction = true;
            m_actionLabel = L"Open GitHub";
            m_statusText = utf8ToWide(m_release.errorMsg.empty() ? "Could not check GitHub Releases." : m_release.errorMsg);
            PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
            return;
        }
        if (!m_release.updateAvailable) {
            m_busy = false;
            m_canAction = false;
            m_statusText = L"Lynxion v0.1.0 is up to date.";
            PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
            return;
        }
        if ((m_autoDownload || m_applyMode) && !m_release.assetUrl.empty()) {
            startDownloadAndApply();
        } else {
            m_busy = false;
            m_canAction = true;
            m_actionLabel = m_release.assetUrl.empty() ? L"Open GitHub" : L"Install Update";
            m_statusText = L"Update available: " + utf8ToWide(m_release.latestVersion);
            PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
        }
    });
}

void UpdaterWindow::startDownloadAndApply() {
    // Obtain elevated permissions when getting an update so extraction to Program Files succeeds
    if (!isProcessElevated()) {
        m_busy = true;
        m_pct = 24;
        m_statusText = L"Requesting administrator permission...";
        PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
        if (relaunchElevatedForUpdate(m_installDir, m_localZipPath)) {
            PostMessageW(m_hwnd, WM_APP_UPD_DONE, 0, 0);
            return;
        }
        m_busy = false;
        m_canAction = true;
        m_actionLabel = L"Install Update";
        m_statusText = L"Administrator permission required to install update.";
        PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
        return;
    }

    m_busy = true;
    m_pct = 28;
    m_statusText = L"Downloading " + utf8ToWide(m_release.latestVersion) + L"...";
    PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);

    std::vector<uint8_t> pkgBytes;
    DWORD st = 0;
    bool ok = winHttpGetBytes(utf8ToWide(m_release.assetUrl), pkgBytes, st, [this](uint64_t rcv, uint64_t tot) {
        if (tot > 0) {
            int p = 28 + static_cast<int>((rcv * 38ULL) / tot);
            m_pct = std::clamp(p, 28, 66);
        }
    });
    if (!ok || pkgBytes.empty()) {
        m_busy = false;
        m_canAction = true;
        m_actionLabel = L"Open GitHub";
        m_statusText = L"Failed to download update package.";
        PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
        return;
    }

    std::error_code ec;
    fs::path updWorkDir = fs::temp_directory_path(ec) / L"LynxionUpdate";
    fs::create_directories(updWorkDir, ec);

    if (m_release.isZip) {
        std::string verClean = m_release.latestVersion;
        if (!verClean.empty() && (verClean[0] == 'v' || verClean[0] == 'V')) verClean.erase(verClean.begin());
        std::wstring zipName = !m_release.assetName.empty()
            ? utf8ToWide(m_release.assetName)
            : (L"update-" + (verClean.empty() ? L"latest" : utf8ToWide(verClean)) + L".zip");
        fs::path tempZip = updWorkDir / zipName;
        {
            std::ofstream ofs(tempZip, std::ios::binary | std::ios::trunc);
            ofs.write(reinterpret_cast<const char*>(pkgBytes.data()), static_cast<std::streamsize>(pkgBytes.size()));
        }
        pkgBytes.clear();
        pkgBytes.shrink_to_fit();

        bool extracted = applyZipToInstallDir(tempZip, m_release.latestVersion);
        fs::remove(tempZip, ec);
        if (!extracted) {
            m_busy = false;
            m_canAction = true;
            m_actionLabel = L"Retry Update";
            m_statusText = L"Failed extracting update zip to install folder.";
            PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
            return;
        }

        m_pct = 100;
        m_statusText = L"Updated to " + utf8ToWide(m_release.latestVersion);
        PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
        Sleep(350);
        if (!m_noLaunch) {
            fs::path appExe = m_installDir / L"lynxion.exe";
            if (fs::exists(appExe, ec)) {
                ShellExecuteW(nullptr, L"open", appExe.c_str(), nullptr, m_installDir.c_str(), SW_SHOWNORMAL);
            }
        }
        PostMessageW(m_hwnd, WM_APP_UPD_DONE, 0, 0);
        return;
    }

    // Fallback for .exe release asset
    fs::path tempInst = updWorkDir / L"lynxion_update_installer.exe";
    {
        std::ofstream ofs(tempInst, std::ios::binary | std::ios::trunc);
        ofs.write(reinterpret_cast<const char*>(pkgBytes.data()), static_cast<std::streamsize>(pkgBytes.size()));
    }
    m_pct = 100;
    m_statusText = L"Launching installer...";
    PostMessageW(m_hwnd, WM_APP_UPD_STATE, 0, 0);
    Sleep(250);
    std::wstring instArgs = L"--target-dir=\"" + m_installDir.wstring() + L"\"";
    ShellExecuteW(nullptr, L"runas", tempInst.c_str(), instArgs.c_str(), nullptr, SW_SHOWNORMAL);
    PostMessageW(m_hwnd, WM_APP_UPD_DONE, 0, 0);
}

LRESULT CALLBACK UpdaterWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    UpdaterWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<UpdaterWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<UpdaterWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT UpdaterWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    float s = static_cast<float>(m_dpi) / 96.0f;
    switch (msg) {
    case WM_MOUSEMOVE: {
        float x = GET_X_LPARAM(lParam) / s;
        float y = GET_Y_LPARAM(lParam) / s;
        auto inR = [](const D2D1_RECT_F& r, float px, float py) {
            return px >= r.left && px <= r.right && py >= r.top && py <= r.bottom;
        };
        bool hp = !m_busy && m_canAction && inR(m_primaryBtnRect, x, y);
        bool hc = !m_busy && inR(m_closeBtnRect, x, y);
        if (hp != m_hoverPrimary || hc != m_hoverClose) {
            m_hoverPrimary = hp; m_hoverClose = hc;
            render();
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float x = GET_X_LPARAM(lParam) / s;
        float y = GET_Y_LPARAM(lParam) / s;
        auto inR = [](const D2D1_RECT_F& r, float px, float py) {
            return px >= r.left && px <= r.right && py >= r.top && py <= r.bottom;
        };
        if (!m_busy && inR(m_closeBtnRect, x, y)) {
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        if (!m_busy && m_canAction && inR(m_primaryBtnRect, x, y)) {
            if ((!m_localZipPath.empty()) || (!m_release.assetUrl.empty() && m_release.updateAvailable)) {
                if (m_worker.joinable()) m_worker.join();
                m_worker = std::thread([this]() { startDownloadAndApply(); });
            } else {
                ShellExecuteW(nullptr, L"open", utf8ToWide(m_release.htmlUrl).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            return 0;
        }
        SendMessageW(m_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kAnimTimer && m_busy) {
            float target = static_cast<float>(m_pct.load()) / 100.0f;
            if (m_dispPct < target) {
                m_dispPct = std::min(target, m_dispPct + 0.04f);
                render();
            }
        }
        return 0;
    case WM_APP_UPD_STATE:
        render();
        return 0;
    case WM_APP_UPD_DONE:
    case WM_CLOSE:
        DestroyWindow(m_hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(m_hwnd, kAnimTimer);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

int UpdaterWindow::run(int nCmdShow, bool autoDownload, bool applyMode, bool noLaunch, fs::path installDir, fs::path localZipPath) {
    m_autoDownload = autoDownload;
    m_applyMode = applyMode;
    m_noLaunch = noLaunch;
    m_installDir = std::move(installDir);
    m_localZipPath = std::move(localZipPath);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = m_hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(m_hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    wc.lpszClassName = kUpdaterClass;
    RegisterClassExW(&wc);

    HDC scr = GetDC(nullptr);
    m_dpi = static_cast<UINT>(GetDeviceCaps(scr, LOGPIXELSX));
    ReleaseDC(nullptr, scr);
    initResources();

    float s = static_cast<float>(m_dpi) / 96.0f;
    int wPx = static_cast<int>(std::lround(kWinDipW * s));
    int hPx = static_cast<int>(std::lround(kWinDipH * s));
    m_hwnd = CreateWindowExW(
        WS_EX_LAYERED, kUpdaterClass, L"Lynxion Updater", WS_POPUP,
        (GetSystemMetrics(SM_CXSCREEN) - wPx) / 2, (GetSystemMetrics(SM_CYSCREEN) - hPx) / 2,
        wPx, hPx, nullptr, nullptr, m_hInst, this);
    if (!m_hwnd) return 1;
    render();
    ShowWindow(m_hwnd, nCmdShow);
    startWorker();

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

} // namespace

int WINAPI wWinMain(_In_ HINSTANCE hInst, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    bool cliCheckOnly = false;
    bool autoInstall = false;
    bool applyMode = false;
    bool noLaunch = false;
    std::wstring overrideInstallDir;
    std::wstring localZipPath;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            if (a == L"--check") {
                cliCheckOnly = true;
            } else if (a == L"--install" || a == L"--auto") {
                autoInstall = true;
            } else if (a == L"--apply") {
                applyMode = true;
                autoInstall = true;
            } else if (a == L"--no-launch") {
                noLaunch = true;
            } else if (a.rfind(L"--install-dir=", 0) == 0) {
                overrideInstallDir = a.substr(14);
            } else if (a.rfind(L"--apply-zip=", 0) == 0) {
                localZipPath = a.substr(12);
                applyMode = true;
                autoInstall = true;
            }
        }
        LocalFree(argv);
    }

    fs::path installDir = resolveInstallDir(overrideInstallDir);

    int rc = 0;
    if (cliCheckOnly) {
        ReleaseInfo rel = fetchLatestGitHubRelease();
        if (!rel.checkedOk) rc = 2;
        else rc = rel.updateAvailable ? 10 : 0;
    } else if (applyMode && !localZipPath.empty() && !isProcessElevated()) {
        // Elevate immediately before modifying install folder
        if (!relaunchElevatedForUpdate(installDir, fs::path(localZipPath))) {
            rc = 1;
        }
    } else {
        UpdaterWindow win(hInst);
        rc = win.run(nCmdShow, autoInstall, applyMode, noLaunch, installDir, fs::path(localZipPath));
    }
    CoUninitialize();
    return rc;
}
