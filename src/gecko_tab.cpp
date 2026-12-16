#include "gecko_tab.h"
#include "browser_state.h"

#include <shellapi.h>
#include <shlobj.h>
#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace lynxion {

namespace {

std::wstring queryRegistryExePath(HKEY root, const wchar_t* subkey) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return {};
    wchar_t buf[MAX_PATH]{};
    DWORD len = sizeof(buf);
    DWORD type = 0;
    std::wstring res;
    if (RegQueryValueExW(hKey, L"PathToExe", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &len) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        res = buf;
    }
    RegCloseKey(hKey);
    return res;
}

} // namespace

std::wstring GeckoRuntime::executablePath() {
    wchar_t exeDir[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exeDir, MAX_PATH);
    fs::path appDir = fs::path(exeDir).parent_path();

    const std::vector<fs::path> candidates = {
        appDir / L"gecko" / L"firefox.exe",
        appDir / L"gecko" / L"librewolf.exe",
        L"C:\\Program Files\\Mozilla Firefox\\firefox.exe",
        L"C:\\Program Files (x86)\\Mozilla Firefox\\firefox.exe",
        L"C:\\Program Files\\LibreWolf\\librewolf.exe",
        L"C:\\Program Files\\Firefox Developer Edition\\firefox.exe",
    };
    for (const auto& p : candidates) {
        std::error_code ec;
        if (fs::exists(p, ec)) return p.wstring();
    }

    const wchar_t* regKeys[] = {
        L"SOFTWARE\\Mozilla\\Mozilla Firefox",
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\firefox.exe",
    };
    for (const wchar_t* rk : regKeys) {
        std::wstring p = queryRegistryExePath(HKEY_LOCAL_MACHINE, rk);
        if (!p.empty() && fs::exists(p)) return p;
    }
    return {};
}

bool GeckoRuntime::isInstalled() {
    return !executablePath().empty();
}

std::string GeckoRuntime::runtimeSummary() {
    std::wstring p = executablePath();
    if (!p.empty()) {
        fs::path fp(p);
        return "Gecko Runtime detected (" + wideToUtf8(fp.filename().wstring()) + ")";
    }
    return "Built-in Gecko Compatibility Engine (Firefox 138 UA + DOM/WebExt shim)";
}

std::string GeckoRuntime::userAgentString() {
    return "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:138.0) Gecko/20100101 Firefox/138.0";
}

const char* GeckoRuntime::geckoCompatScriptSource() {
    return R"JS(
(function() {
  if (window.__lynxionGeckoCompatInit) return;
  window.__lynxionGeckoCompatInit = true;
  try {
    Object.defineProperty(navigator, 'oscpu', { get: () => 'Windows NT 10.0; Win64; x64', configurable: true });
    Object.defineProperty(navigator, 'product', { get: () => 'Gecko', configurable: true });
    Object.defineProperty(navigator, 'productSub', { get: () => '20100101', configurable: true });
    Object.defineProperty(navigator, 'vendor', { get: () => '', configurable: true });
    Object.defineProperty(navigator, 'buildID', { get: () => '20250517143237', configurable: true });
    if (!('mozInnerScreenX' in window)) {
      Object.defineProperty(window, 'mozInnerScreenX', { get: () => window.screenX || 0, configurable: true });
      Object.defineProperty(window, 'mozInnerScreenY', { get: () => window.screenY || 0, configurable: true });
    }
    if (!window.browser && window.chrome) {
      window.browser = window.chrome;
    }
  } catch (_) {}
})();
)JS";
}

bool GeckoRuntime::launchUrlInRuntime(const std::wstring& profileDir, const std::string& url) {
    std::wstring exe = executablePath();
    if (exe.empty() || url.empty()) return false;
    std::error_code ec;
    fs::path geckoProf = fs::path(profileDir) / L"gecko_runtime";
    fs::create_directories(geckoProf, ec);
    std::wstring params = L"--no-remote -profile \"" + geckoProf.wstring() + L"\" \"" + utf8ToWide(url) + L"\"";
    HINSTANCE res = ShellExecuteW(nullptr, L"open", exe.c_str(), params.c_str(), nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

} // namespace lynxion
