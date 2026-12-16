#include "extensions.h"

#include <shobjidl.h>
#include <winhttp.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace lynxion {

namespace {

std::string makeExtensionId(const std::wstring& folderPath) {
    // Deterministic 16-char lowercase hex/alpha ID derived from FNV-1a of path
    std::string utf8 = wideToUtf8(folderPath);
    uint64_t h1 = 14695981039346656037ULL;
    uint64_t h2 = 1099511628211ULL;
    for (unsigned char c : utf8) {
        h1 ^= c;
        h1 *= 1099511628211ULL;
        h2 = (h2 * 1315423911ULL) ^ c;
    }
    auto mapChar = [](uint64_t nibble) -> char {
        return static_cast<char>('a' + (nibble & 0x0F));
    };
    std::string id;
    id.reserve(32);
    for (int i = 0; i < 16; ++i) {
        id.push_back(mapChar((h1 >> (i * 4)) & 0xF));
    }
    for (int i = 0; i < 16; ++i) {
        id.push_back(mapChar((h2 >> (i * 4)) & 0xF));
    }
    return id;
}

void emitJsString(std::ostringstream& out, const std::string& s) {
    out << json::dump(json::Value(s), 0);
}

std::string buildChromeRuntimeShim(const ChromeExtension& ext, const json::Value& initialStorage) {
    std::ostringstream js;
    js << R"JS(
(function(extId, manifestObj, initStorage) {
  const storageCache = Object.assign({}, initStorage || {});
  const listeners = [];
  function bridge(payload) {
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
        return window.webkit.messageHandlers.lynxion.postMessage(payload);
      }
    } catch (_) {}
    return Promise.resolve(null);
  }
  function makeStorageArea() {
    return {
      get: function(keys, cb) {
        const result = {};
        if (keys === null || keys === undefined) {
          Object.assign(result, storageCache);
        } else if (typeof keys === 'string') {
          if (keys in storageCache) result[keys] = storageCache[keys];
        } else if (Array.isArray(keys)) {
          for (const k of keys) if (k in storageCache) result[k] = storageCache[k];
        } else if (typeof keys === 'object') {
          for (const k in keys) result[k] = (k in storageCache) ? storageCache[k] : keys[k];
        }
        if (cb) setTimeout(() => cb(result), 0);
        return Promise.resolve(result);
      },
      set: function(items, cb) {
        Object.assign(storageCache, items || {});
        bridge({ type: 'extStorageSet', extId: extId, items: items || {} });
        if (cb) setTimeout(cb, 0);
        return Promise.resolve();
      },
      remove: function(keys, cb) {
        const arr = Array.isArray(keys) ? keys : [keys];
        for (const k of arr) delete storageCache[k];
        bridge({ type: 'extStorageRemove', extId: extId, keys: arr });
        if (cb) setTimeout(cb, 0);
        return Promise.resolve();
      },
      clear: function(cb) {
        for (const k in storageCache) delete storageCache[k];
        bridge({ type: 'extStorageClear', extId: extId });
        if (cb) setTimeout(cb, 0);
        return Promise.resolve();
      }
    };
  }
  const api = {
    runtime: {
      id: extId,
      lastError: null,
      getManifest: () => manifestObj,
      getURL: (rel) => 'lynxion://extension/' + extId + '/' + String(rel || '').replace(/^\/+/, ''),
      getBrowserInfo: () => Promise.resolve({ name: 'Lynxion', vendor: 'Nebulynx', version: '0.2.0' }),
      onInstalled: { addListener: () => {}, removeListener: () => {} },
      sendMessage: function(msg, cb) {
        const res = bridge({ type: 'extRuntimeMessage', extId: extId, message: msg });
        if (cb) res.then(r => cb(r));
        return res;
      },
      onMessage: {
        addListener: (fn) => listeners.push(fn),
        removeListener: (fn) => { const idx = listeners.indexOf(fn); if (idx >= 0) listeners.splice(idx, 1); },
        hasListener: (fn) => listeners.includes(fn)
      }
    },
    storage: {
      local: makeStorageArea(),
      sync: makeStorageArea(),
      session: makeStorageArea(),
      managed: makeStorageArea(),
      onChanged: { addListener: () => {}, removeListener: () => {} }
    },
    permissions: {
      contains: (_p, cb) => { if (cb) setTimeout(() => cb(true), 0); return Promise.resolve(true); },
      request: (_p, cb) => { if (cb) setTimeout(() => cb(true), 0); return Promise.resolve(true); },
      getAll: (cb) => { const r = { permissions: manifestObj.permissions || [] }; if (cb) setTimeout(() => cb(r), 0); return Promise.resolve(r); }
    },
    tabs: {
      query: function(queryInfo, cb) {
        const p = bridge({ type: 'extTabsQuery', extId: extId, query: queryInfo || {} }).then(raw => {
          try { return typeof raw === 'string' ? JSON.parse(raw) : (raw || []); } catch (_) { return []; }
        });
        if (cb) p.then(cb);
        return p;
      },
      create: function(props, cb) {
        const p = bridge({ type: 'extTabsCreate', extId: extId, url: (props && props.url) || '' });
        if (cb) p.then(() => cb({}));
        return p;
      },
      reload: function(tabId, cb) {
        const p = bridge({ type: 'extTabsReload', extId: extId, tabId: tabId || 0 });
        if (cb) p.then(cb);
        return p;
      },
      sendMessage: function(tabId, msg, cb) {
        if (cb) setTimeout(() => cb(undefined), 0);
        return Promise.resolve();
      }
    },
    action: {
      setBadgeText: (details) => bridge({ type: 'extActionBadge', extId: extId, text: (details && details.text) || '' }),
      setTitle: () => {},
      setPopup: () => {}
    },
    browserAction: {
      setBadgeText: (details) => bridge({ type: 'extActionBadge', extId: extId, text: (details && details.text) || '' }),
      setTitle: () => {}
    },
    scripting: {
      insertCSS: (inj) => {
        if (inj && inj.css && document.documentElement) {
          const st = document.createElement('style');
          st.textContent = inj.css;
          (document.head || document.documentElement).appendChild(st);
        }
        return Promise.resolve();
      },
      executeScript: () => Promise.resolve([])
    },
    i18n: {
      getUILanguage: () => navigator.language || 'en-US',
      getMessage: (k) => k
    }
  };
  if (typeof globalThis !== 'undefined') {
    globalThis.chrome = api;
    globalThis.browser = api;
  } else {
    window.chrome = api;
    window.browser = api;
  }
})(
)JS";
    emitJsString(js, ext.id);
    js << ",";
    js << (ext.manifestJsonRaw.empty() ? "{}" : ext.manifestJsonRaw);
    js << ",";
    js << json::dump(initialStorage, 0);
    js << ");\n";
    return js.str();
}

} // namespace

void ExtensionManager::loadForProfile(const BrowserState& state) {
    m_extensions.clear();
    fs::path regPath = fs::path(state.activeProfileDir()) / "extensions.json";
    std::string raw = readFileUtf8(regPath.wstring());
    json::Value doc;
    if (raw.empty() || !json::parse(raw, doc) || !doc.isArray()) {
        return;
    }

    for (const auto& item : doc.asArray()) {
        if (!item.isObject()) continue;
        std::wstring folder = utf8ToWide(item.get("folderPath") ? item.get("folderPath")->asString() : "");
        bool enabled = item.get("enabled") ? item.get("enabled")->asBool(true) : true;
        if (folder.empty() || !fs::exists(fs::path(folder))) continue;

        ChromeExtension ext;
        std::string err;
        if (parseManifestFolder(folder, enabled, ext, err)) {
            if (const auto* savedId = item.get("id"); savedId && !savedId->asString().empty()) {
                ext.id = savedId->asString();
            }
            if (const auto* st = item.get("sourceType"); st && !st->asString().empty()) {
                ext.sourceType = st->asString();
            }
            m_extensions.push_back(std::move(ext));
        }
    }
}

void ExtensionManager::save(const BrowserState& state) const {
    json::Array arr;
    for (const auto& ext : m_extensions) {
        json::Value o(json::Object{});
        o["id"] = ext.id;
        o["folderPath"] = wideToUtf8(ext.folderPath);
        o["enabled"] = ext.enabled;
        o["name"] = ext.name;
        o["version"] = ext.version;
        o["sourceType"] = ext.sourceType;
        arr.push_back(std::move(o));
    }
    fs::path regPath = fs::path(state.activeProfileDir()) / "extensions.json";
    writeFileUtf8(regPath.wstring(), json::dump(json::Value(std::move(arr))));
}

const ChromeExtension* ExtensionManager::findById(const std::string& id) const {
    for (const auto& ext : m_extensions) {
        if (ext.id == id) return &ext;
    }
    return nullptr;
}

bool ExtensionManager::parseManifestFolder(
    const std::wstring& folderPath, bool enabled, ChromeExtension& outExt, std::string& outError) const {
    fs::path folder(folderPath);
    fs::path manifestPath = folder / "manifest.json";
    if (!fs::exists(manifestPath)) {
        outError = "manifest.json not found in selected folder.";
        return false;
    }
    std::string raw = readFileUtf8(manifestPath.wstring());
    json::Value doc;
    if (!json::parse(raw, doc) || !doc.isObject()) {
        outError = "Invalid manifest.json syntax.";
        return false;
    }

    outExt = ChromeExtension{};
    outExt.id = makeExtensionId(folderPath);
    outExt.folderPath = folderPath;
    outExt.enabled = enabled;
    outExt.manifestJsonRaw = raw;
    outExt.manifestVersion = static_cast<int>(doc.get("manifest_version") ? doc.get("manifest_version")->asInt(3) : 3);
    outExt.name = doc.get("name") ? doc.get("name")->asString("Unnamed Extension") : "Unnamed Extension";
    outExt.version = doc.get("version") ? doc.get("version")->asString("1.0") : "1.0";
    outExt.description = doc.get("description") ? doc.get("description")->asString("") : "";
    outExt.sourceType = "chrome";
    if (const auto* bss = doc.get("browser_specific_settings"); bss && bss->isObject() && bss->get("gecko")) {
        outExt.sourceType = "firefox";
    } else if (const auto* apps = doc.get("applications"); apps && apps->isObject() && apps->get("gecko")) {
        outExt.sourceType = "firefox";
    }

    if (const auto* act = doc.get("action"); act && act->isObject()) {
        if (const auto* pop = act->get("default_popup")) outExt.popupRelPath = pop->asString();
    } else if (const auto* ba = doc.get("browser_action"); ba && ba->isObject()) {
        if (const auto* pop = ba->get("default_popup")) outExt.popupRelPath = pop->asString();
    } else if (const auto* pa = doc.get("page_action"); pa && pa->isObject()) {
        if (const auto* pop = pa->get("default_popup")) outExt.popupRelPath = pop->asString();
    } else if (const auto* sa = doc.get("sidebar_action"); sa && sa->isObject()) {
        if (const auto* pop = sa->get("default_panel")) outExt.popupRelPath = pop->asString();
        outExt.sourceType = "firefox";
    }

    if (const auto* opt = doc.get("options_page"); opt && opt->isString()) {
        outExt.optionsRelPath = opt->asString();
    } else if (const auto* optUi = doc.get("options_ui"); optUi && optUi->isObject()) {
        if (const auto* page = optUi->get("page")) outExt.optionsRelPath = page->asString();
    }

    if (const auto* perms = doc.get("permissions"); perms && perms->isArray()) {
        for (const auto& p : perms->asArray()) {
            if (p.isString()) outExt.permissions.push_back(p.asString());
        }
    }
    if (const auto* hperms = doc.get("host_permissions"); hperms && hperms->isArray()) {
        for (const auto& p : hperms->asArray()) {
            if (p.isString()) outExt.permissions.push_back(p.asString());
        }
    }

    if (const auto* csArr = doc.get("content_scripts"); csArr && csArr->isArray()) {
        for (const auto& item : csArr->asArray()) {
            if (!item.isObject()) continue;
            ContentScriptSpec spec;
            if (const auto* m = item.get("matches"); m && m->isArray()) {
                for (const auto& s : m->asArray()) if (s.isString()) spec.matches.push_back(s.asString());
            }
            if (const auto* ex = item.get("exclude_matches"); ex && ex->isArray()) {
                for (const auto& s : ex->asArray()) if (s.isString()) spec.excludeMatches.push_back(s.asString());
            }
            if (const auto* jsF = item.get("js"); jsF && jsF->isArray()) {
                for (const auto& s : jsF->asArray()) if (s.isString()) spec.jsFiles.push_back(s.asString());
            }
            if (const auto* cssF = item.get("css"); cssF && cssF->isArray()) {
                for (const auto& s : cssF->asArray()) if (s.isString()) spec.cssFiles.push_back(s.asString());
            }
            if (const auto* ra = item.get("run_at"); ra && ra->isString()) {
                spec.runAt = ra->asString("document_idle");
            }
            if (!spec.matches.empty()) {
                outExt.contentScripts.push_back(std::move(spec));
            }
        }
    }

    return true;
}

bool ExtensionManager::installUnpacked(
    const BrowserState& state, const std::wstring& folderPath, std::string& outError, std::string& outId) {
    ChromeExtension ext;
    if (!parseManifestFolder(folderPath, true, ext, outError)) {
        return false;
    }

    outId = ext.id;
    for (auto& existing : m_extensions) {
        if (existing.id == ext.id || existing.folderPath == ext.folderPath) {
            existing = std::move(ext);
            save(state);
            return true;
        }
    }
    m_extensions.push_back(std::move(ext));
    save(state);
    return true;
}

static bool isValidChromeStoreId(const std::string& id) {
    if (id.size() != 32) return false;
    for (unsigned char c : id) {
        if (c < 'a' || c > 'p') return false;
    }
    return true;
}

static bool downloadCrxWinHttp(const std::wstring& url, std::string& outBytes) {
    outBytes.clear();
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return false;

    HINTERNET hSession = WinHttpOpen(
        L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/124.0.0.0",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 15000);

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(
        hConnect, L"GET", pathBuf, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    DWORD redirPol = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirPol, sizeof(redirPol));

    bool ok = false;
    if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD status = 0;
        DWORD sz = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status >= 200 && status < 300) {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                if (outBytes.size() + avail > 64 * 1024 * 1024) break;
                std::string chunk(avail, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) break;
                outBytes.append(chunk.data(), read);
            }
            ok = !outBytes.empty();
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool ExtensionManager::downloadAndExtractWebStoreCrx(
    const std::wstring& profileDir,
    const std::string& webStoreId,
    std::wstring& outExtractDir,
    std::string& outError) {

    if (!isValidChromeStoreId(webStoreId)) {
        outError = "Invalid Chrome Web Store extension ID.";
        return false;
    }

    std::wstring crxUrl = L"https://clients2.google.com/service/update2/crx?response=redirect"
        L"&os=win&arch=x64&os_arch=x64&nacl_arch=x86-64&prod=chromiumcrx&prodchannel=stable"
        L"&prodversion=131.0.0.0&acceptformat=crx2,crx3&x=id%3D" + utf8ToWide(webStoreId) +
        L"%26installsource%3Dondemand%26uc";

    std::string crxBytes;
    if (!downloadCrxWinHttp(crxUrl, crxBytes)) {
        outError = "Could not download CRX package from Chrome Web Store.";
        return false;
    }

    size_t zipOffset = crxBytes.find("PK\x03\x04");
    if (zipOffset == std::string::npos) {
        outError = "Downloaded CRX payload did not contain a valid ZIP archive.";
        return false;
    }

    fs::path cwsRoot = fs::path(profileDir) / "ext_cws";
    std::error_code ec;
    fs::create_directories(cwsRoot, ec);
    fs::path zipPath = cwsRoot / (webStoreId + ".zip");
    fs::path extractDir = cwsRoot / webStoreId;
    fs::remove_all(extractDir, ec);
    fs::create_directories(extractDir, ec);

    {
        std::ofstream out(zipPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            outError = "Failed to write temporary extension archive.";
            return false;
        }
        out.write(crxBytes.data() + zipOffset, static_cast<std::streamsize>(crxBytes.size() - zipOffset));
    }

    std::wstring cmd = L"tar.exe -xf \"" + zipPath.wstring() + L"\" -C \"" + extractDir.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');
    bool extracted = false;
    if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 15000);
        DWORD exitCode = 1;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        extracted = (exitCode == 0);
    }
    fs::remove(zipPath, ec);

    if (!extracted || !fs::exists(extractDir / "manifest.json", ec)) {
        outError = "Failed to extract extension manifest from Chrome Web Store archive.";
        return false;
    }
    outExtractDir = extractDir.wstring();
    return true;
}

bool ExtensionManager::registerWebStoreFolder(
    const BrowserState& state,
    const std::string& webStoreId,
    const std::wstring& extractDir,
    std::string& outError,
    std::string& outName,
    const std::string& sourceType) {
    ChromeExtension ext;
    if (!parseManifestFolder(extractDir, true, ext, outError)) {
        return false;
    }
    ext.id = webStoreId;
    if (!sourceType.empty()) ext.sourceType = sourceType;
    outName = ext.name;

    for (auto& existing : m_extensions) {
        if (existing.id == ext.id || existing.folderPath == ext.folderPath) {
            existing = std::move(ext);
            save(state);
            return true;
        }
    }
    m_extensions.push_back(std::move(ext));
    save(state);
    return true;
}

static bool extractZipViaTar(const std::wstring& archivePath, const std::wstring& extractDir) {
    std::wstring cmd = L"tar.exe -xf \"" + archivePath + L"\" -C \"" + extractDir + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');
    bool extracted = false;
    if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 15000);
        DWORD exitCode = 1;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        extracted = (exitCode == 0);
    }
    return extracted;
}

bool ExtensionManager::installXpiPackage(
    const BrowserState& state, const std::wstring& xpiPath, std::string& outError, std::string& outId) {
    std::error_code ec;
    if (xpiPath.empty() || !fs::exists(xpiPath, ec)) {
        outError = "Selected .xpi package file not found.";
        return false;
    }
    std::string extKey = makeExtensionId(xpiPath);
    fs::path xpiRoot = fs::path(state.activeProfileDir()) / "ext_firefox";
    fs::create_directories(xpiRoot, ec);
    fs::path extractDir = xpiRoot / extKey;
    fs::remove_all(extractDir, ec);
    fs::create_directories(extractDir, ec);

    if (!extractZipViaTar(xpiPath, extractDir.wstring()) || !fs::exists(extractDir / "manifest.json", ec)) {
        outError = "Failed to extract Firefox .xpi package or missing manifest.json.";
        return false;
    }
    std::string nameOut;
    outId = "fx_" + extKey.substr(0, 20);
    return registerWebStoreFolder(state, outId, extractDir.wstring(), outError, nameOut, "firefox");
}

bool ExtensionManager::downloadAndExtractFirefoxXpi(
    const std::wstring& profileDir,
    const std::string& xpiUrl,
    const std::string& slug,
    std::wstring& outExtractDir,
    std::string& outError) {
    if (xpiUrl.rfind("http", 0) != 0) {
        outError = "Invalid Firefox Add-on download URL.";
        return false;
    }
    std::string xpiBytes;
    if (!downloadCrxWinHttp(utf8ToWide(xpiUrl), xpiBytes)) {
        outError = "Could not download .xpi archive from Mozilla Add-ons.";
        return false;
    }
    size_t zipOffset = xpiBytes.find("PK\x03\x04");
    if (zipOffset == std::string::npos) {
        outError = "Downloaded Firefox Add-on is not a valid ZIP/.xpi archive.";
        return false;
    }
    std::string safeSlug = slug.empty() ? "addon" : slug;
    for (char& c : safeSlug) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
    }
    fs::path fxRoot = fs::path(profileDir) / "ext_firefox";
    std::error_code ec;
    fs::create_directories(fxRoot, ec);
    fs::path xpiPath = fxRoot / (safeSlug + ".xpi");
    fs::path extractDir = fxRoot / safeSlug;
    fs::remove_all(extractDir, ec);
    fs::create_directories(extractDir, ec);
    {
        std::ofstream out(xpiPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            outError = "Failed to write temporary .xpi file.";
            return false;
        }
        out.write(xpiBytes.data() + zipOffset, static_cast<std::streamsize>(xpiBytes.size() - zipOffset));
    }
    bool extracted = extractZipViaTar(xpiPath.wstring(), extractDir.wstring());
    fs::remove(xpiPath, ec);
    if (!extracted || !fs::exists(extractDir / "manifest.json", ec)) {
        outError = "Failed to extract manifest.json from Firefox Add-on.";
        return false;
    }
    outExtractDir = extractDir.wstring();
    return true;
}

bool ExtensionManager::installFromFirefoxAmo(
    const BrowserState& state,
    const std::string& xpiUrl,
    const std::string& slug,
    std::string& outError,
    std::string& outInstalledId,
    std::string& outName) {
    std::wstring extractDir;
    if (!downloadAndExtractFirefoxXpi(state.activeProfileDir(), xpiUrl, slug, extractDir, outError)) {
        return false;
    }
    outInstalledId = "fx_" + makeExtensionId(extractDir).substr(0, 20);
    return registerWebStoreFolder(state, outInstalledId, extractDir, outError, outName, "firefox");
}

bool ExtensionManager::installFromWebStore(
    const BrowserState& state,
    const std::string& webStoreId,
    std::string& outError,
    std::string& outInstalledId,
    std::string& outName) {

    std::wstring extractDir;
    if (!downloadAndExtractWebStoreCrx(state.activeProfileDir(), webStoreId, extractDir, outError)) {
        return false;
    }
    outInstalledId = webStoreId;
    return registerWebStoreFolder(state, webStoreId, extractDir, outError, outName);
}

bool ExtensionManager::setEnabled(const BrowserState& state, const std::string& id, bool enabled) {
    for (auto& ext : m_extensions) {
        if (ext.id == id) {
            ext.enabled = enabled;
            save(state);
            return true;
        }
    }
    return false;
}

bool ExtensionManager::removeExtension(const BrowserState& state, const std::string& id) {
    auto it = std::remove_if(m_extensions.begin(), m_extensions.end(), [&](const ChromeExtension& e) {
        return e.id == id;
    });
    if (it == m_extensions.end()) return false;
    m_extensions.erase(it, m_extensions.end());
    save(state);
    return true;
}

bool ExtensionManager::reloadExtension(const BrowserState& state, const std::string& id) {
    for (auto& ext : m_extensions) {
        if (ext.id == id) {
            ChromeExtension refreshed;
            std::string err;
            if (!parseManifestFolder(ext.folderPath, ext.enabled, refreshed, err)) {
                return false;
            }
            refreshed.id = ext.id;
            ext = std::move(refreshed);
            save(state);
            return true;
        }
    }
    return false;
}

json::Value ExtensionManager::getStorage(const BrowserState& state, const std::string& extId) const {
    fs::path p = fs::path(state.extensionsDir()) / (extId + ".json");
    std::string raw = readFileUtf8(p.wstring());
    json::Value v;
    if (!raw.empty() && json::parse(raw, v) && v.isObject()) {
        return v;
    }
    return json::Value(json::Object{});
}

void ExtensionManager::setStorage(const BrowserState& state, const std::string& extId, const json::Object& kv) {
    json::Value cur = getStorage(state, extId);
    auto& obj = cur.asObjectMut();
    for (const auto& [k, v] : kv) {
        obj[k] = v;
    }
    fs::path p = fs::path(state.extensionsDir()) / (extId + ".json");
    writeFileUtf8(p.wstring(), json::dump(cur));
}

void ExtensionManager::removeStorageKeys(
    const BrowserState& state, const std::string& extId, const std::vector<std::string>& keys) {
    json::Value cur = getStorage(state, extId);
    auto& obj = cur.asObjectMut();
    for (const auto& k : keys) {
        obj.erase(k);
    }
    fs::path p = fs::path(state.extensionsDir()) / (extId + ".json");
    writeFileUtf8(p.wstring(), json::dump(cur));
}

void ExtensionManager::clearStorage(const BrowserState& state, const std::string& extId) {
    fs::path p = fs::path(state.extensionsDir()) / (extId + ".json");
    writeFileUtf8(p.wstring(), "{}");
}

std::string ExtensionManager::buildContentScriptBundle(const BrowserState& state, bool atDocumentStart) const {
    if (!state.settings().extensionsEnabled || m_extensions.empty()) return {};

    std::ostringstream out;
    out << R"JS(
(function() {
  if (location.protocol === 'lynxion:' || location.protocol === 'about:') return;
  if (document.documentElement && document.documentElement.dataset && document.documentElement.dataset.lynxionInternal === '1') return;

  function chromeMatch(pattern, urlStr) {
    if (pattern === '<all_urls>') return /^https?:\/\//i.test(urlStr);
    try {
      const m = pattern.match(/^(\*|https?|file):\/\/(\*|(?:\*\.)?[^\/]+)\/(.*)$/i);
      if (!m) return false;
      const u = new URL(urlStr);
      const scheme = m[1].toLowerCase();
      if (scheme === '*' && u.protocol !== 'http:' && u.protocol !== 'https:') return false;
      if (scheme !== '*' && u.protocol.slice(0, -1).toLowerCase() !== scheme) return false;
      const hostPat = m[2].toLowerCase();
      const host = u.hostname.toLowerCase();
      if (hostPat !== '*') {
        if (hostPat.startsWith('*.')) {
          const base = hostPat.slice(2);
          if (host !== base && !host.endsWith('.' + base)) return false;
        } else if (host !== hostPat) {
          return false;
        }
      }
      const pathPat = '^/' + m[3].replace(/[.+?^${}()|[\]\\]/g, '\\$&').replace(/\*/g, '.*') + '$';
      return new RegExp(pathPat).test(u.pathname + u.search);
    } catch (_) {
      return false;
    }
  }
)JS";

    bool hasAny = false;
    for (const auto& ext : m_extensions) {
        if (!ext.enabled || ext.contentScripts.empty()) continue;

        json::Value store = getStorage(state, ext.id);
        for (const auto& cs : ext.contentScripts) {
            bool isStart = (cs.runAt == "document_start");
            if (isStart != atDocumentStart) continue;

            hasAny = true;
            out << "  (function() {\n";
            out << "    const matches = " << [&]() {
                json::Array arr;
                for (const auto& m : cs.matches) arr.emplace_back(m);
                return json::dump(json::Value(std::move(arr)), 0);
            }() << ";\n";
            out << "    const excludes = " << [&]() {
                json::Array arr;
                for (const auto& e : cs.excludeMatches) arr.emplace_back(e);
                return json::dump(json::Value(std::move(arr)), 0);
            }() << ";\n";
            out << "    const url = location.href;\n";
            out << "    if (!matches.some(p => chromeMatch(p, url))) return;\n";
            out << "    if (excludes.some(p => chromeMatch(p, url))) return;\n";

            out << buildChromeRuntimeShim(ext, store);

            for (const auto& cssRel : cs.cssFiles) {
                std::string css = readFileUtf8((fs::path(ext.folderPath) / utf8ToWide(cssRel)).wstring());
                if (!css.empty()) {
                    out << "    (function(cssText) {\n";
                    out << "      function inject() {\n";
                    out << "        const root = document.head || document.documentElement;\n";
                    out << "        if (!root) return false;\n";
                    out << "        const st = document.createElement('style');\n";
                    out << "        st.textContent = cssText;\n";
                    out << "        root.appendChild(st);\n";
                    out << "        return true;\n";
                    out << "      }\n";
                    out << "      if (!inject()) document.addEventListener('DOMContentLoaded', inject, { once: true });\n";
                    out << "    })(";
                    emitJsString(out, css);
                    out << ");\n";
                }
            }
            for (const auto& jsRel : cs.jsFiles) {
                std::string code = readFileUtf8((fs::path(ext.folderPath) / utf8ToWide(jsRel)).wstring());
                if (!code.empty()) {
                    out << "    try {\n" << code << "\n    } catch (e) { console.error('[Lynxion Extension " << ext.name << "]', e); }\n";
                }
            }
            out << "  })();\n";
        }
    }

    out << "})();\n";
    return hasAny ? out.str() : std::string{};
}

std::string ExtensionManager::buildChromeWebStoreScript(const BrowserState& state) const {
    const auto& s = state.settings();
    if (!s.extensionsEnabled || (!s.chromeWebStoreSupport && !s.firefoxAddonsEnabled)) return {};

    json::Array installedIds;
    for (const auto& ext : m_extensions) {
        installedIds.emplace_back(ext.id);
    }

    std::ostringstream out;
    out << R"JS(
(function(installedIds, enableCws, enableAmo) {
  const h = (location.hostname || '').toLowerCase();
  const isCws = enableCws && (h === 'chromewebstore.google.com' || (h === 'chrome.google.com' && location.pathname.indexOf('/webstore') === 0));
  const isAmo = enableAmo && (h === 'addons.mozilla.org');
  if (!isCws && !isAmo) return;

  const installedSet = new Set(installedIds || []);
  function currentStoreId() {
    if (isCws) {
      const m = (location.pathname || '').match(/\/([a-p]{32})(?:[\/?#]|$)/);
      return m ? m[1] : null;
    }
    const m = (location.pathname || '').match(/\/addon\/([^\/?#]+)/);
    return m ? m[1] : null;
  }
  let activeBtn = null;
  window.__lynxionCwsFinished = function(extId, ok, msg) {
    if (ok && extId) installedSet.add(extId);
    if (activeBtn) {
      activeBtn.disabled = false;
      activeBtn.textContent = ok ? 'Added to Lynxion' : (msg || 'Install failed');
    }
    patchStoreUi();
  };
  function findAmoXpiUrl() {
    const links = Array.from(document.querySelectorAll('a[href$=".xpi"], a[href*=".xpi?"], a[href*="/downloads/file/"]'));
    return links.length ? links[0].href : '';
  }
  function triggerInstall(extId, btn) {
    if (!extId) return;
    activeBtn = btn;
    if (btn) { btn.textContent = 'Installing to Lynxion...'; btn.disabled = true; }
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
        const msg = isAmo
          ? { type: 'installFirefoxAddon', slug: extId, xpiUrl: findAmoXpiUrl(), url: location.href }
          : { type: 'installFromChromeWebStore', extId: extId, url: location.href };
        window.webkit.messageHandlers.lynxion.postMessage(msg).then(function(raw) {
          let r = null;
          try { r = typeof raw === 'string' ? JSON.parse(raw) : raw; } catch (_) {}
          if (r && r.pending) return;
          const ok = !!(r && r.ok);
          window.__lynxionCwsFinished(extId, ok, (r && r.error) || 'Install failed');
        });
      }
    } catch (_) {}
  }
  let patchTimer = null;
  function patchStoreUi() {
    const extId = currentStoreId();
    if (!extId) {
      const stale = document.getElementById('lynxion-cws-fab');
      if (stale) stale.remove();
      return;
    }
    const buttons = document.querySelectorAll('button, [role="button"], a.InstallButton-button, a.Button');
    for (const b of buttons) {
      if (b.id === 'lynxion-cws-fab') continue;
      const txt = (b.textContent || '').trim();
      const matchCws = isCws && (/^Add to Chrome$/i.test(txt) || /^Available on Chrome$/i.test(txt));
      const matchAmo = isAmo && (/^Add to Firefox$/i.test(txt) || /^Download file$/i.test(txt));
      if (matchCws || matchAmo) {
        b.dataset.lynxionCws = '1';
        b.textContent = installedSet.has(extId) ? 'Added to Lynxion' : (isAmo ? 'Add to Lynxion (Firefox)' : 'Add to Lynxion');
        if (!b.dataset.lynxionBound) {
          b.dataset.lynxionBound = '1';
          b.addEventListener('click', function(ev) {
            ev.preventDefault();
            ev.stopImmediatePropagation();
            triggerInstall(currentStoreId(), b);
          }, true);
        }
      }
    }
    let fab = document.getElementById('lynxion-cws-fab');
    if (!fab && document.body && (!isAmo || findAmoXpiUrl())) {
      fab = document.createElement('button');
      fab.id = 'lynxion-cws-fab';
      fab.type = 'button';
      fab.style.cssText = 'position:fixed;bottom:20px;right:20px;z-index:2147483647;padding:10px 18px;border-radius:999px;border:none;background:' + (isAmo ? '#ff7139' : '#0a84ff') + ';color:#fff;font:600 13px/1.2 Outfit,Segoe UI,sans-serif;box-shadow:0 8px 24px rgba(0,0,0,0.35);cursor:pointer;';
      fab.onclick = function() { triggerInstall(currentStoreId(), fab); };
      document.body.appendChild(fab);
    }
    if (fab && !fab.disabled) {
      fab.textContent = installedSet.has(extId)
        ? 'Added to Lynxion'
        : (isAmo ? 'Add Firefox Add-on to Lynxion' : 'Add to Lynxion');
    }
  }
  const mo = new MutationObserver(function(muts) {
    for (const m of muts) {
      if (m.target && m.target.id === 'lynxion-cws-fab') return;
    }
    if (!patchTimer) {
      patchTimer = setTimeout(function() { patchTimer = null; patchStoreUi(); }, 280);
    }
  });
  if (document.documentElement) mo.observe(document.documentElement, { childList: true, subtree: true });
  setTimeout(patchStoreUi, 400);
})(
)JS" << json::dump(json::Value(std::move(installedIds)), 0)
    << "," << (s.chromeWebStoreSupport ? "true" : "false")
    << "," << (s.firefoxAddonsEnabled ? "true" : "false") << ");\n";
    return out.str();
}

std::string ExtensionManager::buildExtensionPageHtml(
    const BrowserState& state, const std::string& extId, bool optionsPage) const {
    const ChromeExtension* ext = findById(extId);
    if (!ext) {
        return "<!DOCTYPE html><html><body style='font-family:Segoe UI,sans-serif;padding:24px;'><h3>Extension not found</h3></body></html>";
    }

    std::string rel = optionsPage ? ext->optionsRelPath : ext->popupRelPath;
    if (rel.empty()) rel = ext->popupRelPath.empty() ? ext->optionsRelPath : ext->popupRelPath;
    fs::path htmlPath = fs::path(ext->folderPath) / utf8ToWide(rel);
    std::string html = readFileUtf8(htmlPath.wstring());
    if (html.empty()) {
        html = "<!DOCTYPE html><html><body style='font-family:Segoe UI,sans-serif;padding:20px;'><h3>" +
               ext->name + "</h3><p>Version " + ext->version + " (MV" + std::to_string(ext->manifestVersion) +
               ")</p><p>No popup HTML provided in manifest.</p></body></html>";
    }

    // Inject Chrome shim + inline local CSS/JS references if possible
    json::Value store = getStorage(state, ext->id);
    std::string shimTag = "<script>\n" + buildChromeRuntimeShim(*ext, store) + "\n</script>";

    // Replace <link rel="stylesheet" href="..."> & <script src="..."> relative local files inside extension folder
    fs::path baseDir = htmlPath.parent_path();
    auto inlineLocalScripts = [&](std::string& doc) {
        size_t pos = 0;
        while ((pos = doc.find("<script", pos)) != std::string::npos) {
            size_t gt = doc.find('>', pos);
            if (gt == std::string::npos) break;
            std::string tag = doc.substr(pos, gt - pos + 1);
            size_t srcPos = tag.find("src=");
            if (srcPos != std::string::npos && srcPos + 5 < tag.size()) {
                char q = tag[srcPos + 4];
                size_t qEnd = tag.find(q, srcPos + 5);
                if (qEnd != std::string::npos) {
                    std::string srcRel = tag.substr(srcPos + 5, qEnd - (srcPos + 5));
                    if (srcRel.rfind("http", 0) != 0) {
                        std::string jsContent = readFileUtf8((baseDir / utf8ToWide(srcRel)).wstring());
                        size_t closeScript = doc.find("</script>", gt);
                        if (!jsContent.empty() && closeScript != std::string::npos) {
                            std::string replacement = "<script>\n" + jsContent + "\n</script>";
                            doc.replace(pos, closeScript + 9 - pos, replacement);
                            pos += replacement.size();
                            continue;
                        }
                    }
                }
            }
            pos = gt + 1;
        }
    };
    inlineLocalScripts(html);

    size_t headPos = html.find("<head>");
    if (headPos != std::string::npos) {
        html.insert(headPos + 6, shimTag);
    } else {
        html = shimTag + html;
    }
    return html;
}

json::Value ExtensionManager::toJson() const {
    json::Array arr;
    for (const auto& ext : m_extensions) {
        json::Value o(json::Object{});
        o["id"] = ext.id;
        o["name"] = ext.name;
        o["version"] = ext.version;
        o["description"] = ext.description;
        o["sourceType"] = ext.sourceType;
        o["manifestVersion"] = ext.manifestVersion;
        o["folderPath"] = wideToUtf8(ext.folderPath);
        o["enabled"] = ext.enabled;
        o["hasPopup"] = !ext.popupRelPath.empty();
        o["hasOptions"] = !ext.optionsRelPath.empty();
        o["contentScriptCount"] = static_cast<int>(ext.contentScripts.size());
        json::Array perms;
        for (const auto& p : ext.permissions) perms.emplace_back(p);
        o["permissions"] = std::move(perms);
        arr.push_back(std::move(o));
    }
    return json::Value(std::move(arr));
}

std::wstring pickExtensionFolderDialog(HWND ownerHwnd) {
    std::wstring selected;
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg));
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
        }
        dlg->SetTitle(L"Select Unpacked Chrome Extension Folder (containing manifest.json)");
        if (SUCCEEDED(dlg->Show(ownerHwnd))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR pszPath = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                    selected = pszPath;
                    CoTaskMemFree(pszPath);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    return selected;
}

std::wstring pickXpiFileDialog(HWND ownerHwnd) {
    std::wstring selected;
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg));
    if (SUCCEEDED(hr) && dlg) {
        COMDLG_FILTERSPEC filters[] = {
            { L"Firefox Add-on / ZIP (*.xpi)", L"*.xpi" },
            { L"All Files (*.*)", L"*.*" },
        };
        dlg->SetFileTypes(2, filters);
        dlg->SetTitle(L"Select Firefox Add-on Package (.xpi)");
        if (SUCCEEDED(dlg->Show(ownerHwnd))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR pszPath = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                    selected = pszPath;
                    CoTaskMemFree(pszPath);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    return selected;
}

} // namespace lynxion
