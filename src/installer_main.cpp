#include <d2d1.h>
#include <dwrite.h>
#include <compressapi.h>
#include <objbase.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wincodec.h>
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

#pragma pack(push, 1)
struct LynxSfxFooter {
    uint64_t payloadOffset;
    uint64_t compressedSize;
    uint64_t uncompressedSize;
    char magic[8]; // "LYNXSFX1"
};
#pragma pack(pop)

constexpr uint32_t kLpkMagic = 0x314B504C; // "LPK1"

std::wstring utf8ToWideLocal(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

constexpr wchar_t kInstallerClass[] = L"LynxionInstallerWindow";
constexpr UINT WM_APP_PROGRESS = WM_APP + 10;
constexpr UINT WM_APP_DONE = WM_APP + 11;
constexpr UINT_PTR kAnimTimerId = 1;

constexpr float kWinDipW = 760.0f;
constexpr float kWinDipH = 205.0f;
constexpr float kShadowPad = 8.0f;

std::vector<uint8_t> loadRcData(int resId) {
    HRSRC hr = FindResourceW(nullptr, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hr) return {};
    DWORD sz = SizeofResource(nullptr, hr);
    HGLOBAL hg = LoadResource(nullptr, hr);
    if (!hg || sz == 0) return {};
    const void* ptr = LockResource(hg);
    if (!ptr) return {};
    const auto* bytes = static_cast<const uint8_t*>(ptr);
    return std::vector<uint8_t>(bytes, bytes + sz);
}

class InstallerApp {
public:
    explicit InstallerApp(HINSTANCE hInst) : m_hInst(hInst) {}
    ~InstallerApp() { cleanup(); }

    int run(int nCmdShow);

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void parseArgs();
    void initResources();
    void cleanup();
    void renderLayered();
    void startInstall();
    void workerThread();
    bool createShortcut(const fs::path& linkPath, const fs::path& targetExe, const std::wstring& desc);
    void registerUninstallEntry(const fs::path& installDir);

    float dpiScale() const { return static_cast<float>(m_dpi) / 96.0f; }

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
    bool m_outfitLoaded = false;

    HDC m_memDc = nullptr;
    HBITMAP m_dib = nullptr;
    HBITMAP m_oldBmp = nullptr;
    int m_pxW = 0;
    int m_pxH = 0;

    D2D1_RECT_F m_cardRect{};
    D2D1_RECT_F m_installBtnRect{};
    D2D1_RECT_F m_cancelBtnRect{};
    bool m_hoverInstall = false;
    bool m_hoverCancel = false;
    bool m_pressedInstall = false;
    bool m_pressedCancel = false;

    bool m_installing = false;
    bool m_finished = false;
    float m_displayProgress = 0.0f;
    std::atomic<int> m_targetPct{0};
    std::wstring m_statusText = L"Installing...";
    std::thread m_worker;

    fs::path m_sourceDir;
    fs::path m_targetDir;
    bool m_noLaunch = false;
    bool m_noShortcuts = false;
    bool m_previewInstalling = false;
};

void InstallerApp::parseArgs() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    m_sourceDir = fs::path(exePath).parent_path();

    PWSTR progFiles = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &progFiles)) && progFiles) {
        m_targetDir = fs::path(progFiles) / L"Nebulynx" / L"Browser";
        CoTaskMemFree(progFiles);
    } else {
        m_targetDir = fs::path(L"C:\\Program Files\\Nebulynx\\Browser");
    }

    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i) {
            if (!argv[i]) continue;
            std::wstring a = argv[i];
            if (a.rfind(L"--target-dir=", 0) == 0) {
                m_targetDir = fs::path(a.substr(13));
            } else if (a == L"--no-launch") {
                m_noLaunch = true;
            } else if (a == L"--no-shortcuts") {
                m_noShortcuts = true;
            } else if (a == L"--preview-installing") {
                m_previewInstalling = true;
                m_installing = true;
                m_displayProgress = 0.68f;
            }
        }
        LocalFree(argv);
    }
}

void InstallerApp::initResources() {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2d);
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_dwrite));
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wic));

    std::vector<uint8_t> fontBytes = loadRcData(202);
    if (!fontBytes.empty()) {
        DWORD count = 0;
        m_fontMem = AddFontMemResourceEx(fontBytes.data(), static_cast<DWORD>(fontBytes.size()), nullptr, &count);
        if (m_fontMem && count > 0) m_outfitLoaded = true;
    }

    if (m_dwrite) {
        const wchar_t* fam = m_outfitLoaded ? L"Outfit" : L"Segoe UI";
        m_dwrite->CreateTextFormat(
            fam, nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 16.0f, L"", &m_btnFmt);
        if (m_btnFmt) {
            m_btnFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_btnFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        m_dwrite->CreateTextFormat(
            fam, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 16.5f, L"", &m_statusFmt);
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
        std::vector<uint8_t> logoBytes = loadRcData(201);
        IWICStream* stream = nullptr;
        IWICBitmapDecoder* dec = nullptr;
        if (!logoBytes.empty() && SUCCEEDED(m_wic->CreateStream(&stream)) && stream) {
            if (SUCCEEDED(stream->InitializeFromMemory(logoBytes.data(), static_cast<DWORD>(logoBytes.size())))) {
                m_wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &dec);
            }
            stream->Release();
        } else {
            fs::path fallbackLogo = m_sourceDir / L"assets" / L"logo_dark.png";
            if (fs::exists(fallbackLogo)) {
                m_wic->CreateDecoderFromFilename(
                    fallbackLogo.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
            }
        }
        if (dec) {
            IWICBitmapFrameDecode* frame = nullptr;
            IWICFormatConverter* conv = nullptr;
            if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
                if (SUCCEEDED(m_wic->CreateFormatConverter(&conv)) && conv) {
                    if (SUCCEEDED(conv->Initialize(
                            frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                            nullptr, 0.0, WICBitmapPaletteTypeMedianCut))) {
                        m_rt->CreateBitmapFromWicBitmap(conv, nullptr, &m_logoBmp);
                    }
                    conv->Release();
                }
                frame->Release();
            }
            dec->Release();
        }
    }
}

void InstallerApp::cleanup() {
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

void InstallerApp::renderLayered() {
    if (!m_hwnd || !m_rt) return;

    float scale = dpiScale();
    int pxW = static_cast<int>(std::lround(kWinDipW * scale));
    int pxH = static_cast<int>(std::lround(kWinDipH * scale));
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
        if (m_memDc && m_dib) {
            m_oldBmp = static_cast<HBITMAP>(SelectObject(m_memDc, m_dib));
            m_pxW = pxW;
            m_pxH = pxH;
        }
    }
    if (!m_memDc || !m_dib) return;

    m_rt->SetDpi(static_cast<float>(m_dpi), static_cast<float>(m_dpi));
    RECT bindRc{0, 0, m_pxW, m_pxH};
    if (FAILED(m_rt->BindDC(m_memDc, &bindRc))) return;

    m_cardRect = D2D1::RectF(kShadowPad, kShadowPad, kWinDipW - kShadowPad, kWinDipH - kShadowPad);
    float cardW = m_cardRect.right - m_cardRect.left;
    float cardH = m_cardRect.bottom - m_cardRect.top;
    float cardRadius = 42.0f;

    m_installBtnRect = D2D1::RectF(
        m_cardRect.right - 146.0f, m_cardRect.bottom - 66.0f,
        m_cardRect.right - 36.0f, m_cardRect.bottom - 28.0f);
    m_cancelBtnRect = D2D1::RectF(
        m_installBtnRect.left - 116.0f, m_installBtnRect.top,
        m_installBtnRect.left - 10.0f, m_installBtnRect.bottom);

    m_rt->BeginDraw();
    m_rt->Clear(D2D1::ColorF(0, 0.0f));

    ID2D1SolidColorBrush* solid = nullptr;
    m_rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.25f), &solid);
    if (solid) {
        for (int i = 3; i >= 1; --i) {
            float exp = static_cast<float>(i) * 2.2f;
            solid->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.14f / static_cast<float>(i)));
            D2D1_RECT_F sr = D2D1::RectF(
                m_cardRect.left - exp * 0.4f, m_cardRect.top + exp * 0.4f,
                m_cardRect.right + exp * 0.4f, m_cardRect.bottom + exp);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(sr, cardRadius + exp * 0.4f, cardRadius + exp * 0.4f), solid);
        }

        // Dark vertical gradient pill card
        D2D1_GRADIENT_STOP cardStops[2] = {
            {0.0f, D2D1::ColorF(36 / 255.0f, 36 / 255.0f, 38 / 255.0f, 1.0f)},
            {1.0f, D2D1::ColorF(10 / 255.0f, 10 / 255.0f, 12 / 255.0f, 1.0f)},
        };
        ID2D1GradientStopCollection* gsc = nullptr;
        ID2D1LinearGradientBrush* cardGrad = nullptr;
        if (SUCCEEDED(m_rt->CreateGradientStopCollection(cardStops, 2, &gsc)) && gsc) {
            m_rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(
                    D2D1::Point2F(0.0f, m_cardRect.top), D2D1::Point2F(0.0f, m_cardRect.bottom)),
                gsc, &cardGrad);
            gsc->Release();
        }
        D2D1_ROUNDED_RECT cardRR = D2D1::RoundedRect(m_cardRect, cardRadius, cardRadius);
        if (cardGrad) {
            m_rt->FillRoundedRectangle(cardRR, cardGrad);
            cardGrad->Release();
        } else {
            solid->SetColor(D2D1::ColorF(20 / 255.0f, 20 / 255.0f, 22 / 255.0f, 1.0f));
            m_rt->FillRoundedRectangle(cardRR, solid);
        }

        solid->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f));
        m_rt->DrawRoundedRectangle(cardRR, solid, 1.0f);

        // Lynxion white wordmark logo
        if (m_logoBmp) {
            D2D1_SIZE_F sz = m_logoBmp->GetSize();
            float aspect = (sz.height > 0.0f) ? (sz.width / sz.height) : 3.55f;
            float logoH = m_installing ? 84.0f : 94.0f;
            float logoW = logoH * aspect;
            float lx = m_cardRect.left + 32.0f;
            float ly = m_installing ? (m_cardRect.top + 22.0f) : (m_cardRect.top + (cardH - logoH) * 0.5f);
            m_rt->DrawBitmap(m_logoBmp, D2D1::RectF(lx, ly, lx + logoW, ly + logoH));
        }

        if (!m_installing) {
            // Subtle glass pill "Cancel" button to the left of Install
            D2D1_ROUNDED_RECT cancelRR = D2D1::RoundedRect(m_cancelBtnRect, 19.0f, 19.0f);
            float cancelFillA = m_pressedCancel ? 0.05f : (m_hoverCancel ? 0.16f : 0.09f);
            solid->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, cancelFillA));
            m_rt->FillRoundedRectangle(cancelRR, solid);
            solid->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, m_hoverCancel ? 0.34f : 0.20f));
            m_rt->DrawRoundedRectangle(cancelRR, solid, 1.0f);
            if (m_btnFmt) {
                solid->SetColor(D2D1::ColorF(238 / 255.0f, 238 / 255.0f, 242 / 255.0f, 1.0f));
                m_rt->DrawTextW(L"Cancel", 6, m_btnFmt, m_cancelBtnRect, solid);
            }

            // Silver metallic "Install" pill button matching uploaded design
            float topC = m_hoverInstall ? 1.0f : (250 / 255.0f);
            float botC = m_hoverInstall ? (212 / 255.0f) : (192 / 255.0f);
            if (m_pressedInstall) { topC = 216 / 255.0f; botC = 176 / 255.0f; }
            D2D1_GRADIENT_STOP btnStops[2] = {
                {0.0f, D2D1::ColorF(topC, topC, topC + 0.0f, 1.0f)},
                {1.0f, D2D1::ColorF(botC, botC, botC, 1.0f)},
            };
            ID2D1GradientStopCollection* bgsc = nullptr;
            ID2D1LinearGradientBrush* btnGrad = nullptr;
            if (SUCCEEDED(m_rt->CreateGradientStopCollection(btnStops, 2, &bgsc)) && bgsc) {
                m_rt->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(
                        D2D1::Point2F(0.0f, m_installBtnRect.top), D2D1::Point2F(0.0f, m_installBtnRect.bottom)),
                    bgsc, &btnGrad);
                bgsc->Release();
            }
            D2D1_ROUNDED_RECT btnRR = D2D1::RoundedRect(m_installBtnRect, 19.0f, 19.0f);
            if (btnGrad) {
                m_rt->FillRoundedRectangle(btnRR, btnGrad);
                btnGrad->Release();
            } else {
                solid->SetColor(D2D1::ColorF(0.88f, 0.88f, 0.90f, 1.0f));
                m_rt->FillRoundedRectangle(btnRR, solid);
            }
            if (m_btnFmt) {
                solid->SetColor(D2D1::ColorF(18 / 255.0f, 18 / 255.0f, 20 / 255.0f, 1.0f));
                m_rt->DrawTextW(L"Install", 7, m_btnFmt, m_installBtnRect, solid);
            }
        } else {
            // Installing... right-aligned label + sleek full-width progress bar
            if (m_statusFmt) {
                solid->SetColor(D2D1::ColorF(242 / 255.0f, 242 / 255.0f, 245 / 255.0f, 1.0f));
                D2D1_RECT_F txtRc = D2D1::RectF(
                    m_cardRect.left + 44.0f, m_cardRect.bottom - 58.0f,
                    m_cardRect.right - 44.0f, m_cardRect.bottom - 32.0f);
                m_rt->DrawTextW(
                    m_statusText.c_str(), static_cast<UINT32>(m_statusText.size()), m_statusFmt, txtRc, solid);
            }
            D2D1_RECT_F track = D2D1::RectF(
                m_cardRect.left + 44.0f, m_cardRect.bottom - 26.0f,
                m_cardRect.right - 44.0f, m_cardRect.bottom - 19.5f);
            solid->SetColor(D2D1::ColorF(64 / 255.0f, 64 / 255.0f, 70 / 255.0f, 1.0f));
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(track, 3.25f, 3.25f), solid);

            float fillW = std::max(8.0f, (track.right - track.left) * std::clamp(m_displayProgress, 0.0f, 1.0f));
            D2D1_RECT_F fill = D2D1::RectF(track.left, track.top, std::min(track.right, track.left + fillW), track.bottom);
            solid->SetColor(D2D1::ColorF(228 / 255.0f, 228 / 255.0f, 233 / 255.0f, 1.0f));
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(fill, 3.25f, 3.25f), solid);
        }

        solid->Release();
    }
    m_rt->EndDraw();

    POINT ptSrc{0, 0};
    SIZE sizeWnd{m_pxW, m_pxH};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC screenDc = GetDC(nullptr);
    UpdateLayeredWindow(m_hwnd, screenDc, nullptr, &sizeWnd, m_memDc, &ptSrc, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, screenDc);
}

bool InstallerApp::createShortcut(const fs::path& linkPath, const fs::path& targetExe, const std::wstring& desc) {
    IShellLinkW* psl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&psl))) || !psl) {
        return false;
    }
    psl->SetPath(targetExe.c_str());
    psl->SetWorkingDirectory(targetExe.parent_path().c_str());
    psl->SetDescription(desc.c_str());
    psl->SetIconLocation(targetExe.c_str(), 0);

    bool ok = false;
    IPersistFile* ppf = nullptr;
    if (SUCCEEDED(psl->QueryInterface(IID_PPV_ARGS(&ppf))) && ppf) {
        std::error_code ec;
        fs::create_directories(linkPath.parent_path(), ec);
        ok = SUCCEEDED(ppf->Save(linkPath.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

void InstallerApp::registerUninstallEntry(const fs::path& installDir) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_LOCAL_MACHINE,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Lynxion",
            0, nullptr, 0, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        auto setStr = [&](const wchar_t* name, const std::wstring& val) {
            RegSetValueExW(
                hKey, name, 0, REG_SZ,
                reinterpret_cast<const BYTE*>(val.c_str()),
                static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
        };
        std::wstring exeStr = (installDir / L"lynxion.exe").wstring();
        setStr(L"DisplayName", L"Lynxion");
        setStr(L"DisplayVersion", L"0.2.0");
        setStr(L"Publisher", L"Nebulynx Technologies");
        setStr(L"InstallLocation", installDir.wstring());
        setStr(L"DisplayIcon", exeStr);
        RegCloseKey(hKey);
    }
}

void InstallerApp::startInstall() {
    if (m_installing) return;
    m_installing = true;
    m_targetPct = 10;
    m_displayProgress = 0.08f;
    m_statusText = L"Installing...";
    SetTimer(m_hwnd, kAnimTimerId, 16, nullptr);
    renderLayered();
    m_worker = std::thread([this]() { workerThread(); });
}

void stopRunningTargetProcesses(const fs::path& installDir) {
    std::wstring prefix = installDir.lexically_normal().wstring();
    for (wchar_t& c : prefix) c = static_cast<wchar_t>(towlower(c));
    if (!prefix.empty() && prefix.back() != L'\\' && prefix.back() != L'/') prefix.push_back(L'\\');

    DWORD selfPid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == selfPid) continue;
            std::wstring exeName = pe.szExeFile;
            for (wchar_t& c : exeName) c = static_cast<wchar_t>(towlower(c));
            if (exeName != L"lynxion.exe" && exeName != L"lynxion-updater.exe" &&
                exeName != L"webkitwebprocess.exe" && exeName != L"webkitnetworkprocess.exe" &&
                exeName != L"webkitgpuprocess.exe") {
                continue;
            }
            HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
            if (!hp) continue;
            wchar_t fullPath[MAX_PATH]{};
            DWORD cch = MAX_PATH;
            if (QueryFullProcessImageNameW(hp, 0, fullPath, &cch)) {
                std::wstring norm = fs::path(fullPath).lexically_normal().wstring();
                for (wchar_t& c : norm) c = static_cast<wchar_t>(towlower(c));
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

void InstallerApp::workerThread() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    stopRunningTargetProcesses(m_targetDir);
    std::error_code ec;
    fs::create_directories(m_targetDir, ec);

    // Prefer self-contained embedded LZMS payload ("LYNXSFX1" PE overlay inside this .exe)
    bool installedFromEmbedded = false;
    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    std::ifstream ifs(selfPath, std::ios::binary | std::ios::ate);
    if (ifs) {
        uint64_t totalFileSize = static_cast<uint64_t>(ifs.tellg());
        if (totalFileSize > sizeof(LynxSfxFooter)) {
            LynxSfxFooter footer{};
            ifs.seekg(static_cast<std::streamoff>(totalFileSize - sizeof(LynxSfxFooter)), std::ios::beg);
            ifs.read(reinterpret_cast<char*>(&footer), sizeof(footer));
            if (ifs && std::memcmp(footer.magic, "LYNXSFX1", 8) == 0 &&
                footer.payloadOffset + footer.compressedSize + sizeof(LynxSfxFooter) == totalFileSize &&
                footer.compressedSize > 0 && footer.uncompressedSize > 8) {
                std::vector<uint8_t> compBuf(static_cast<size_t>(footer.compressedSize));
                ifs.seekg(static_cast<std::streamoff>(footer.payloadOffset), std::ios::beg);
                ifs.read(reinterpret_cast<char*>(compBuf.data()), static_cast<std::streamsize>(compBuf.size()));

                m_targetPct = 22;
                PostMessageW(m_hwnd, WM_APP_PROGRESS, 22, 0);

                DECOMPRESSOR_HANDLE decomp = nullptr;
                if (ifs && CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &decomp)) {
                    std::vector<uint8_t> raw(static_cast<size_t>(footer.uncompressedSize));
                    SIZE_T actualOut = 0;
                    if (Decompress(decomp, compBuf.data(), compBuf.size(), raw.data(), raw.size(), &actualOut) && actualOut >= 8) {
                        compBuf.clear();
                        compBuf.shrink_to_fit();

                        m_targetPct = 36;
                        PostMessageW(m_hwnd, WM_APP_PROGRESS, 36, 0);

                        size_t pos = 0;
                        auto readPod = [&](void* dst, size_t sz) -> bool {
                            if (pos + sz > actualOut) return false;
                            std::memcpy(dst, raw.data() + pos, sz);
                            pos += sz;
                            return true;
                        };
                        uint32_t magic = 0, fileCount = 0;
                        if (readPod(&magic, sizeof(magic)) && magic == kLpkMagic && readPod(&fileCount, sizeof(fileCount)) && fileCount > 0) {
                            int lastReportedPct = 36;
                            for (uint32_t i = 0; i < fileCount; ++i) {
                                uint32_t pathLen = 0;
                                if (!readPod(&pathLen, sizeof(pathLen)) || pos + pathLen > actualOut) break;
                                std::string utf8Rel(reinterpret_cast<const char*>(raw.data() + pos), pathLen);
                                pos += pathLen;
                                uint64_t fsize = 0;
                                if (!readPod(&fsize, sizeof(fsize)) || pos + fsize > actualOut) break;

                                fs::path dst = m_targetDir / fs::path(utf8ToWideLocal(utf8Rel));
                                fs::create_directories(dst.parent_path(), ec);
                                std::ofstream ofs(dst, std::ios::binary | std::ios::trunc);
                                if (ofs && fsize > 0) {
                                    ofs.write(reinterpret_cast<const char*>(raw.data() + pos), static_cast<std::streamsize>(fsize));
                                }
                                pos += static_cast<size_t>(fsize);

                                int pct = 36 + static_cast<int>(((i + 1) * 56ULL) / fileCount);
                                if (pct != lastReportedPct) {
                                    lastReportedPct = pct;
                                    m_targetPct = pct;
                                    PostMessageW(m_hwnd, WM_APP_PROGRESS, static_cast<WPARAM>(pct), 0);
                                }
                            }
                            installedFromEmbedded = true;
                        }
                    }
                    CloseDecompressor(decomp);
                }
            }
        }
        ifs.close();
    }

    if (!installedFromEmbedded) {
        std::vector<fs::path> relFiles;
        fs::path root = m_sourceDir;
        if (!fs::exists(root / L"lynxion.exe", ec) && fs::exists(fs::current_path() / L"build" / L"Release" / L"lynxion.exe", ec)) {
            root = fs::current_path() / L"build" / L"Release";
        }

        auto collectDir = [&](const fs::path& dirRel) {
            fs::path full = root / dirRel;
            if (!fs::exists(full, ec)) return;
            for (const auto& entry : fs::recursive_directory_iterator(full, ec)) {
                if (entry.is_regular_file(ec)) {
                    relFiles.push_back(fs::relative(entry.path(), root, ec));
                }
            }
        };

        if (fs::exists(root, ec)) {
            for (const auto& entry : fs::directory_iterator(root, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::wstring fn = entry.path().filename().wstring();
                std::wstring ext = entry.path().extension().wstring();
                for (wchar_t& c : ext) c = static_cast<wchar_t>(towlower(c));
                if (fn == L"lynxion_installer.exe" || fn == L"lynxion_sfx_packer.exe") continue;
                if (ext == L".exe" || ext == L".dll" || ext == L".pak" || ext == L".dat" || ext == L".icu" || ext == L".bin") {
                    relFiles.push_back(entry.path().filename());
                }
            }
        }
        collectDir(L"assets");
        collectDir(L"WebKit.resources");

        size_t total = std::max<size_t>(1, relFiles.size());
        for (size_t i = 0; i < relFiles.size(); ++i) {
            fs::path src = root / relFiles[i];
            fs::path dst = m_targetDir / relFiles[i];
            fs::create_directories(dst.parent_path(), ec);
            fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);

            int pct = 10 + static_cast<int>(((i + 1) * 82) / total);
            m_targetPct = pct;
            PostMessageW(m_hwnd, WM_APP_PROGRESS, static_cast<WPARAM>(pct), 0);
        }
    }

    if (!m_noShortcuts) {
        fs::path installedExe = m_targetDir / L"lynxion.exe";
        PWSTR startMenu = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_CommonPrograms, 0, nullptr, &startMenu)) && startMenu) {
            createShortcut(fs::path(startMenu) / L"Lynxion.lnk", installedExe, L"Lynxion Web Browser");
            CoTaskMemFree(startMenu);
        }
        PWSTR desktop = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_PublicDesktop, 0, nullptr, &desktop)) && desktop) {
            createShortcut(fs::path(desktop) / L"Lynxion.lnk", installedExe, L"Lynxion Web Browser");
            CoTaskMemFree(desktop);
        }
        registerUninstallEntry(m_targetDir);
    }

    m_targetPct = 100;
    PostMessageW(m_hwnd, WM_APP_PROGRESS, 100, 0);
    Sleep(380);
    PostMessageW(m_hwnd, WM_APP_DONE, 0, 0);
    CoUninitialize();
}

LRESULT CALLBACK InstallerApp::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    InstallerApp* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<InstallerApp*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<InstallerApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT InstallerApp::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_MOUSEMOVE: {
        float x = GET_X_LPARAM(lParam) / dpiScale();
        float y = GET_Y_LPARAM(lParam) / dpiScale();
        bool hi = !m_installing && (x >= m_installBtnRect.left && x <= m_installBtnRect.right && y >= m_installBtnRect.top && y <= m_installBtnRect.bottom);
        bool hc = !m_installing && (x >= m_cancelBtnRect.left && x <= m_cancelBtnRect.right && y >= m_cancelBtnRect.top && y <= m_cancelBtnRect.bottom);
        if (hi != m_hoverInstall || hc != m_hoverCancel) {
            m_hoverInstall = hi;
            m_hoverCancel = hc;
            renderLayered();
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float x = GET_X_LPARAM(lParam) / dpiScale();
        float y = GET_Y_LPARAM(lParam) / dpiScale();
        if (!m_installing) {
            if (x >= m_installBtnRect.left && x <= m_installBtnRect.right && y >= m_installBtnRect.top && y <= m_installBtnRect.bottom) {
                m_pressedInstall = true;
                SetCapture(m_hwnd);
                renderLayered();
                return 0;
            }
            if (x >= m_cancelBtnRect.left && x <= m_cancelBtnRect.right && y >= m_cancelBtnRect.top && y <= m_cancelBtnRect.bottom) {
                m_pressedCancel = true;
                SetCapture(m_hwnd);
                renderLayered();
                return 0;
            }
        }
        ReleaseCapture();
        SendMessageW(m_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (m_pressedInstall) {
            ReleaseCapture();
            m_pressedInstall = false;
            float x = GET_X_LPARAM(lParam) / dpiScale();
            float y = GET_Y_LPARAM(lParam) / dpiScale();
            if (x >= m_installBtnRect.left && x <= m_installBtnRect.right && y >= m_installBtnRect.top && y <= m_installBtnRect.bottom) {
                startInstall();
            } else {
                renderLayered();
            }
        } else if (m_pressedCancel) {
            ReleaseCapture();
            m_pressedCancel = false;
            float x = GET_X_LPARAM(lParam) / dpiScale();
            float y = GET_Y_LPARAM(lParam) / dpiScale();
            if (x >= m_cancelBtnRect.left && x <= m_cancelBtnRect.right && y >= m_cancelBtnRect.top && y <= m_cancelBtnRect.bottom) {
                PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            } else {
                renderLayered();
            }
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE && !m_installing) {
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        if (wParam == VK_RETURN && !m_installing) {
            startInstall();
            return 0;
        }
        break;
    case WM_DPICHANGED: {
        m_dpi = HIWORD(wParam);
        const RECT* r = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(m_hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        renderLayered();
        return 0;
    }
    case WM_TIMER:
        if (wParam == kAnimTimerId && m_installing) {
            float target = static_cast<float>(m_targetPct.load()) / 100.0f;
            if (m_displayProgress < target) {
                m_displayProgress = std::min(target, m_displayProgress + 0.045f);
                renderLayered();
            }
        }
        return 0;
    case WM_APP_PROGRESS:
        if (wParam >= 100) m_statusText = L"Installed";
        renderLayered();
        return 0;
    case WM_APP_DONE:
        KillTimer(m_hwnd, kAnimTimerId);
        m_finished = true;
        if (!m_noLaunch) {
            fs::path installedExe = m_targetDir / L"lynxion.exe";
            if (fs::exists(installedExe)) {
                ShellExecuteW(nullptr, L"open", installedExe.c_str(), nullptr, m_targetDir.c_str(), SW_SHOWNORMAL);
            }
        }
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

int InstallerApp::run(int nCmdShow) {
    parseArgs();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = m_hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(m_hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(m_hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.lpszClassName = kInstallerClass;
    RegisterClassExW(&wc);

    HDC screen = GetDC(nullptr);
    m_dpi = static_cast<UINT>(GetDeviceCaps(screen, LOGPIXELSX));
    ReleaseDC(nullptr, screen);

    initResources();

    float scale = dpiScale();
    int wPx = static_cast<int>(std::lround(kWinDipW * scale));
    int hPx = static_cast<int>(std::lround(kWinDipH * scale));
    int scrW = GetSystemMetrics(SM_CXSCREEN);
    int scrH = GetSystemMetrics(SM_CYSCREEN);
    int x = (scrW - wPx) / 2;
    int y = (scrH - hPx) / 2;

    m_hwnd = CreateWindowExW(
        WS_EX_LAYERED,
        kInstallerClass,
        L"Install Lynxion",
        WS_POPUP,
        x, y, wPx, hPx,
        nullptr, nullptr, m_hInst, this);
    if (!m_hwnd) return 1;

    renderLayered();
    ShowWindow(m_hwnd, nCmdShow);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

} // namespace

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    OleInitialize(nullptr);
    InstallerApp app(hInstance);
    int rc = app.run(nCmdShow);
    OleUninitialize();
    return rc;
}
