#include "browser_state.h"

#include <shlobj.h>
#include <wincrypt.h>
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace lynxion {

std::string wideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string readFileUtf8(const std::wstring& path) {
    std::ifstream in(fs::path(path), std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool writeFileUtf8(const std::wstring& path, const std::string& content) {
    std::error_code ec;
    fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return out.good();
}

static std::string base64EncodeBytes(const BYTE* data, size_t len) {
    if (!data || len == 0) return {};
    static constexpr char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < len) v |= static_cast<uint32_t>(data[i + 2]);
        out.push_back(kB64[(v >> 18) & 0x3F]);
        out.push_back(kB64[(v >> 12) & 0x3F]);
        out.push_back((i + 1 < len) ? kB64[(v >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < len) ? kB64[v & 0x3F] : '=');
    }
    return out;
}

static std::vector<BYTE> base64DecodeBytes(const std::string& b64) {
    int T[256];
    std::fill(std::begin(T), std::end(T), -1);
    for (int i = 0; i < 64; ++i) {
        T[static_cast<unsigned char>("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[i])] = i;
    }
    std::vector<BYTE> out;
    int val = 0, valb = -8;
    for (unsigned char c : b64) {
        if (T[c] == -1) continue;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<BYTE>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

static std::string encryptVaultUtf8(const std::string& plain) {
    if (plain.empty()) return {};
    DATA_BLOB inBlob{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()))};
    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob, L"LynxionVault", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return {};
    }
    std::string b64 = base64EncodeBytes(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return b64;
}

static std::string decryptVaultUtf8(const std::string& b64) {
    auto bytes = base64DecodeBytes(b64);
    if (bytes.empty()) return {};
    DATA_BLOB inBlob{static_cast<DWORD>(bytes.size()), bytes.data()};
    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return {};
    }
    std::string plain(reinterpret_cast<const char*>(outBlob.pbData), outBlob.cbData);
    LocalFree(outBlob.pbData);
    return plain;
}

std::string isoTimestampNow() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char buf[32];
    std::snprintf(
        buf, sizeof(buf), "%04u-%02u-%02uT%02u:%02u:%02uZ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

bool isWindowsLightThemeEnabled() {
    DWORD val = 0;
    DWORD cb = sizeof(val);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme",
            RRF_RT_REG_DWORD,
            nullptr,
            &val,
            &cb) == ERROR_SUCCESS) {
        return val != 0;
    }
    return false;
}

uint32_t accentColorRgb(const std::string& accentName, bool lightUi) {
    if (accentName == "purple")   return lightUi ? 0x9333EA : 0xBF5AF2;
    if (accentName == "pink")     return lightUi ? 0xDB2777 : 0xFF375F;
    if (accentName == "red")      return lightUi ? 0xDC2626 : 0xFF453A;
    if (accentName == "orange")   return lightUi ? 0xEA580C : 0xFF9F0A;
    if (accentName == "yellow")   return lightUi ? 0xCA8A04 : 0xFFD60A;
    if (accentName == "green")    return lightUi ? 0x16A34A : 0x30D158;
    if (accentName == "graphite") return lightUi ? 0x6E6E73 : 0x98989D;
    return lightUi ? 0x007AFF : 0x0A84FF; // blue default
}

static std::string toLowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string sanitizeProfileId(const std::string& name) {
    std::string id;
    for (unsigned char c : name) {
        if (std::isalnum(c)) id.push_back(static_cast<char>(std::tolower(c)));
        else if ((c == ' ' || c == '-' || c == '_') && !id.empty() && id.back() != '-') id.push_back('-');
    }
    while (!id.empty() && id.back() == '-') id.pop_back();
    if (id.empty()) id = "profile";
    return id;
}

BrowserState::BrowserState() = default;

void BrowserState::setIncognito(bool inc) {
    m_incognito = inc;
    if (m_incognito) {
        m_history.clear();
        m_downloads.clear();
        m_settings.saveCookiesAndData = false;
        m_settings.clearOnExit = true;
    }
}

void BrowserState::initialize(const std::wstring& customRootDir) {
    if (!customRootDir.empty()) {
        m_rootDir = customRootDir;
    } else {
        PWSTR localAppData = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
            m_rootDir = std::wstring(localAppData) + L"\\Nebulynx\\Lynxion";
            CoTaskMemFree(localAppData);
        } else {
            m_rootDir = L".\\LynxionData";
        }
    }

    std::error_code ec;
    fs::create_directories(fs::path(m_rootDir), ec);

    loadGlobal();
    ensureDirectoriesForProfile(m_activeProfileId);
    loadProfileData();
}

void BrowserState::ensureDirectoriesForProfile(const std::string& profileId) {
    std::error_code ec;
    fs::path pDir = fs::path(m_rootDir) / "profiles" / utf8ToWide(profileId);
    fs::create_directories(pDir / "webkit" / "cache", ec);
    fs::create_directories(pDir / "webkit" / "localstorage", ec);
    fs::create_directories(pDir / "webkit" / "indexeddb", ec);
    fs::create_directories(pDir / "webkit" / "storage", ec);
    fs::create_directories(pDir / "webkit" / "cachestorage", ec);
    fs::create_directories(pDir / "webkit" / "resourcestats", ec);
    fs::create_directories(pDir / "webkit" / "sw", ec);
    fs::create_directories(pDir / "ext_storage", ec);
    fs::create_directories(pDir / "favicons", ec);
}

std::wstring BrowserState::activeProfileDir() const {
    return (fs::path(m_rootDir) / "profiles" / utf8ToWide(m_activeProfileId)).wstring();
}

std::wstring BrowserState::webkitDataDir() const {
    return (fs::path(activeProfileDir()) / "webkit").wstring();
}

std::wstring BrowserState::extensionsDir() const {
    return (fs::path(activeProfileDir()) / "ext_storage").wstring();
}

std::wstring BrowserState::faviconsDir() const {
    return (fs::path(activeProfileDir()) / "favicons").wstring();
}

std::wstring BrowserState::downloadsDefaultDir() const {
    PWSTR downloads = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &downloads)) && downloads) {
        dir = std::wstring(downloads) + L"\\Lynxion";
        CoTaskMemFree(downloads);
    } else {
        dir = (fs::path(activeProfileDir()) / "Downloads").wstring();
    }
    std::error_code ec;
    fs::create_directories(fs::path(dir), ec);
    return dir;
}

const ProfileInfo& BrowserState::activeProfile() const {
    for (const auto& p : m_profiles) {
        if (p.id == m_activeProfileId) return p;
    }
    static const ProfileInfo kFallback{"default", "Personal", "P", "#3b82f6", ""};
    return m_profiles.empty() ? kFallback : m_profiles.front();
}

void BrowserState::loadGlobal() {
    m_profiles.clear();
    m_activeProfileId = "default";

    std::wstring globalPath = (fs::path(m_rootDir) / "global.json").wstring();
    std::string raw = readFileUtf8(globalPath);
    json::Value doc;
    if (!raw.empty() && json::parse(raw, doc) && doc.isObject()) {
        if (const auto* active = doc.get("activeProfileId"); active && active->isString()) {
            m_activeProfileId = active->asString("default");
        }
        if (const auto* list = doc.get("profiles"); list && list->isArray()) {
            for (const auto& item : list->asArray()) {
                if (!item.isObject()) continue;
                ProfileInfo p;
                if (const auto* v = item.get("id")) p.id = v->asString();
                if (const auto* v = item.get("name")) p.name = v->asString();
                if (const auto* v = item.get("avatarText")) p.avatarText = v->asString("P");
                if (const auto* v = item.get("accentHex")) p.accentHex = v->asString("#3b82f6");
                if (const auto* v = item.get("createdAt")) p.createdAt = v->asString();
                if (!p.id.empty() && !p.name.empty()) m_profiles.push_back(std::move(p));
            }
        }
    }

    if (m_profiles.empty()) {
        m_profiles.push_back(ProfileInfo{"default", "Personal", "P", "#3b82f6", isoTimestampNow()});
        m_activeProfileId = "default";
        saveGlobal();
    } else {
        bool found = false;
        for (const auto& p : m_profiles) {
            if (p.id == m_activeProfileId) { found = true; break; }
        }
        if (!found) {
            m_activeProfileId = m_profiles.front().id;
            saveGlobal();
        }
    }
}

void BrowserState::saveGlobal() {
    json::Value doc(json::Object{});
    doc["activeProfileId"] = m_activeProfileId;
    json::Array arr;
    for (const auto& p : m_profiles) {
        json::Value o(json::Object{});
        o["id"] = p.id;
        o["name"] = p.name;
        o["avatarText"] = p.avatarText;
        o["accentHex"] = p.accentHex;
        o["createdAt"] = p.createdAt;
        arr.push_back(std::move(o));
    }
    doc["profiles"] = std::move(arr);
    writeFileUtf8((fs::path(m_rootDir) / "global.json").wstring(), json::dump(doc));
}

bool BrowserState::createProfile(
    const std::string& name, const std::string& avatarText, const std::string& accentHex, ProfileInfo& out) {
    if (name.empty()) return false;
    std::string baseId = sanitizeProfileId(name);
    std::string uniqueId = baseId;
    int suffix = 2;
    auto exists = [&](const std::string& cid) {
        for (const auto& p : m_profiles) if (p.id == cid) return true;
        return false;
    };
    while (exists(uniqueId)) uniqueId = baseId + "-" + std::to_string(suffix++);

    out.id = uniqueId;
    out.name = name;
    out.avatarText = avatarText.empty() ? std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])))) : avatarText;
    out.accentHex = accentHex.empty() ? "#8b5cf6" : accentHex;
    out.createdAt = isoTimestampNow();

    m_profiles.push_back(out);
    ensureDirectoriesForProfile(out.id);
    saveGlobal();
    return true;
}

bool BrowserState::switchProfile(const std::string& profileId) {
    for (const auto& p : m_profiles) {
        if (p.id == profileId) {
            m_activeProfileId = profileId;
            ensureDirectoriesForProfile(m_activeProfileId);
            saveGlobal();
            loadProfileData();
            return true;
        }
    }
    return false;
}

bool BrowserState::renameProfile(const std::string& profileId, const std::string& newName) {
    if (newName.empty()) return false;
    for (auto& p : m_profiles) {
        if (p.id == profileId) { p.name = newName; saveGlobal(); return true; }
    }
    return false;
}

bool BrowserState::deleteProfile(const std::string& profileId) {
    if (m_profiles.size() <= 1 || profileId == m_activeProfileId) return false;
    auto it = std::remove_if(m_profiles.begin(), m_profiles.end(), [&](const ProfileInfo& p) { return p.id == profileId; });
    if (it == m_profiles.end()) return false;
    m_profiles.erase(it, m_profiles.end());
    saveGlobal();
    std::error_code ec;
    fs::remove_all(fs::path(m_rootDir) / "profiles" / utf8ToWide(profileId), ec);
    return true;
}

void BrowserState::loadProfileData() {
    m_settings = BrowserSettings{};
    m_bookmarks.clear();
    m_history.clear();
    m_downloads.clear();

    fs::path pDir(activeProfileDir());

    {
        std::string raw = readFileUtf8((pDir / "settings.json").wstring());
        json::Value doc;
        if (!raw.empty() && json::parse(raw, doc) && doc.isObject()) {
            auto b = [&](const char* k, bool def) {
                const auto* v = doc.get(k);
                return (v && v->isBool()) ? v->asBool(def) : def;
            };
            auto i = [&](const char* k, int def) {
                const auto* v = doc.get(k);
                return (v && v->isNumber()) ? static_cast<int>(v->asInt(def)) : def;
            };
            auto d = [&](const char* k, double def) {
                const auto* v = doc.get(k);
                return (v && v->isNumber()) ? v->asNumber(def) : def;
            };
            auto s = [&](const char* k, const std::string& def) {
                const auto* v = doc.get(k);
                return (v && v->isString()) ? v->asString(def) : def;
            };
            m_settings.lightUi = b("lightUi", false);
            if (const auto* tm = doc.get("themeMode"); tm && tm->isString()) {
                m_settings.themeMode = tm->asString("system");
            } else {
                m_settings.themeMode = m_settings.lightUi ? "light" : "dark";
            }
            if (m_settings.themeMode != "dark" && m_settings.themeMode != "light" && m_settings.themeMode != "system") {
                m_settings.themeMode = "system";
            }
            m_settings.accentColor = s("accentColor", "blue");
            refreshEffectiveTheme();
            m_settings.compactBar = b("compactBar", false);
            m_settings.verticalTabs = b("verticalTabs", false);
            m_settings.verticalTabsWidth = std::clamp(i("verticalTabsWidth", 224), 170, 320);
            m_settings.showTabFavicons = b("showTabFavicons", true);
            m_settings.showBookmarksBar = b("showBookmarksBar", false);
            m_settings.showHomeButton = b("showHomeButton", false);
            m_settings.pinDownloadsButton = b("pinDownloadsButton", false);
            m_settings.searchEngine = s("searchEngine", "duckduckgo");
            m_settings.restoreSessionOnStartup = b("restoreSessionOnStartup", false);

            m_settings.defaultFontFamily = s("defaultFontFamily", "system");
            if (m_settings.defaultFontFamily == "Outfit") m_settings.defaultFontFamily = "system";
            m_settings.minimumFontSize = std::clamp(i("minimumFontSize", 0), 0, 24);
            m_settings.defaultPageZoom = std::clamp(d("defaultPageZoom", 1.0), 0.5, 2.0);
            m_settings.loadsImages = b("loadsImages", true);
            m_settings.developerExtras = b("developerExtras", true);
            m_settings.smoothScrolling = b("smoothScrolling", true);

            m_settings.saveCookiesAndData = b("saveCookiesAndData", true);
            m_settings.clearOnExit = b("clearOnExit", false);
            m_settings.cookiePolicy = s("cookiePolicy", "third_party_blocked");
            m_settings.httpsOnlyMode = b("httpsOnlyMode", false);
            m_settings.stripTrackingParams = b("stripTrackingParams", true);
            m_settings.resistFingerprinting = b("resistFingerprinting", true);
            m_settings.blockWebRTCLeak = b("blockWebRTCLeak", true);
            m_settings.doNotTrack = b("doNotTrack", true);
            m_settings.javascriptEnabled = b("javascriptEnabled", true);
            m_settings.spoofTimezoneUtc = b("spoofTimezoneUtc", false);
            m_settings.blockBatteryAndSensors = b("blockBatteryAndSensors", true);
            m_settings.referrerTrimming = b("referrerTrimming", true);
            m_settings.blockPingAndBeacon = b("blockPingAndBeacon", true);

            m_settings.dnsPrefetch = b("dnsPrefetch", false);
            m_settings.backgroundTabThrottling = b("backgroundTabThrottling", true);
            m_settings.preferredLanguage = s("preferredLanguage", "en-US");
            m_settings.spellCheckEnabled = b("spellCheckEnabled", true);
            m_settings.askWhereToSave = b("askWhereToSave", false);
            m_settings.reduceMotion = b("reduceMotion", false);
            m_settings.highContrastWeb = b("highContrastWeb", false);

            m_settings.adblockEnabled = b("adblockEnabled", true);
            m_settings.adblockLevel = s("adblockLevel", "standard");
            m_settings.cosmeticFiltering = b("cosmeticFiltering", true);
            m_settings.antiAdblockDefusal = b("antiAdblockDefusal", true);
            m_settings.trackerAndCnameBlocking = b("trackerAndCnameBlocking", true);
            m_settings.popupAndRedirectBlocking = b("popupAndRedirectBlocking", true);
            m_settings.customFilters = s("customFilters", "");
            m_settings.shieldsPausedHosts = s("shieldsPausedHosts", "");

            m_settings.extensionsEnabled = b("extensionsEnabled", false);
            m_settings.chromeWebStoreSupport = b("chromeWebStoreSupport", false);
            m_settings.firefoxAddonsEnabled = b("firefoxAddonsEnabled", false);
            m_settings.extraCommandPalette = b("extraCommandPalette", false);
            m_settings.extraSplitView = b("extraSplitView", false);
            m_settings.extraReaderView = b("extraReaderView", false);
            m_settings.win11Transparency = s("win11Transparency", "none");
            m_settings.linuxTransparency = b("linuxTransparency", false);
            m_settings.drmSupport = b("drmSupport", false);
            m_settings.multiEngineSwitching = b("multiEngineSwitching", false);
            m_settings.browserEngine = s("browserEngine", "webkit");
            m_settings.siteEngineRules = s("siteEngineRules", "");
            m_settings.oneLineUi = b("oneLineUi", false);
            m_settings.mediaDownloader = b("mediaDownloader", false);
            m_settings.mediaPlayerEnabled = b("mediaPlayerEnabled", false);
            m_settings.accentTint = b("accentTint", false);
            m_settings.liquidGlass = b("liquidGlass", false);
            m_settings.tabGroupsEnabled = b("tabGroupsEnabled", true);
            m_settings.searchSuggestions = b("searchSuggestions", true);
            m_settings.materialYou = b("materialYou", false);
            m_settings.webExtensionsPerf = b("webExtensionsPerf", true);
            m_settings.autoUpdateEnabled = b("autoUpdateEnabled", true);
            m_settings.savePasswords = b("savePasswords", true);
            m_settings.saveAddresses = b("saveAddresses", true);
            m_settings.showNtpShortcuts = b("showNtpShortcuts", true);
            m_settings.showNtpMediaPlayer = b("showNtpMediaPlayer", true);
        } else {
            refreshEffectiveTheme();
            saveSettings();
        }
    }
    loadVaults();

    {
        std::string raw = readFileUtf8((pDir / "bookmarks.json").wstring());
        json::Value doc;
        if (!raw.empty() && json::parse(raw, doc) && doc.isArray()) {
            for (const auto& item : doc.asArray()) {
                if (!item.isObject()) continue;
                BookmarkItem bm;
                if (const auto* v = item.get("title")) bm.title = v->asString();
                if (const auto* v = item.get("url")) bm.url = v->asString();
                if (const auto* v = item.get("addedAt")) bm.addedAt = v->asString();
                if (!bm.url.empty()) m_bookmarks.push_back(std::move(bm));
            }
        } else {
            m_bookmarks = {
                {"WebKit", "https://webkit.org/", isoTimestampNow()},
                {"Wikipedia", "https://en.wikipedia.org/", isoTimestampNow()},
                {"Hacker News", "https://news.ycombinator.com/", isoTimestampNow()},
                {"Google", "https://www.google.com/", isoTimestampNow()},
                {"GitHub", "https://github.com/", isoTimestampNow()},
            };
            saveBookmarks();
        }
    }

    {
        std::string raw = readFileUtf8((pDir / "history.json").wstring());
        json::Value doc;
        if (!raw.empty() && json::parse(raw, doc) && doc.isArray()) {
            for (const auto& item : doc.asArray()) {
                if (!item.isObject()) continue;
                HistoryEntry h;
                if (const auto* v = item.get("title")) h.title = v->asString();
                if (const auto* v = item.get("url")) h.url = v->asString();
                if (const auto* v = item.get("visitedAt")) h.visitedAt = v->asString();
                if (const auto* v = item.get("visitCount")) h.visitCount = static_cast<int>(v->asInt(1));
                if (!h.url.empty()) m_history.push_back(std::move(h));
            }
        }
    }

    {
        std::string raw = readFileUtf8((pDir / "downloads.json").wstring());
        json::Value doc;
        if (!raw.empty() && json::parse(raw, doc) && doc.isArray()) {
            for (const auto& item : doc.asArray()) {
                if (!item.isObject()) continue;
                DownloadRecord d;
                if (const auto* v = item.get("id")) d.id = static_cast<uint64_t>(v->asInt(0));
                if (const auto* v = item.get("filename")) d.filename = v->asString();
                if (const auto* v = item.get("url")) d.url = v->asString();
                if (const auto* v = item.get("savePath")) d.savePath = v->asString();
                if (const auto* v = item.get("bytesReceived")) d.bytesReceived = static_cast<uint64_t>(v->asInt(0));
                if (const auto* v = item.get("totalBytes")) d.totalBytes = static_cast<uint64_t>(v->asInt(0));
                if (const auto* v = item.get("status")) d.status = v->asString("completed");
                if (const auto* v = item.get("startedAt")) d.startedAt = v->asString();
                if (d.status == "in_progress") d.status = "interrupted";
                if (d.id >= m_nextDownloadId) m_nextDownloadId = d.id + 1;
                if (!d.filename.empty()) m_downloads.push_back(std::move(d));
            }
        }
    }
}

void BrowserState::saveSettings() {
    json::Value doc(json::Object{});
    doc["themeMode"] = m_settings.themeMode;
    doc["accentColor"] = m_settings.accentColor;
    doc["lightUi"] = m_settings.lightUi;
    doc["compactBar"] = m_settings.compactBar;
    doc["verticalTabs"] = m_settings.verticalTabs;
    doc["verticalTabsWidth"] = m_settings.verticalTabsWidth;
    doc["showTabFavicons"] = m_settings.showTabFavicons;
    doc["showBookmarksBar"] = m_settings.showBookmarksBar;
    doc["showHomeButton"] = m_settings.showHomeButton;
    doc["pinDownloadsButton"] = m_settings.pinDownloadsButton;
    doc["searchEngine"] = m_settings.searchEngine;
    doc["restoreSessionOnStartup"] = m_settings.restoreSessionOnStartup;

    doc["defaultFontFamily"] = m_settings.defaultFontFamily;
    doc["minimumFontSize"] = m_settings.minimumFontSize;
    doc["defaultPageZoom"] = m_settings.defaultPageZoom;
    doc["loadsImages"] = m_settings.loadsImages;
    doc["developerExtras"] = m_settings.developerExtras;
    doc["smoothScrolling"] = m_settings.smoothScrolling;

    doc["saveCookiesAndData"] = m_settings.saveCookiesAndData;
    doc["clearOnExit"] = m_settings.clearOnExit;
    doc["cookiePolicy"] = m_settings.cookiePolicy;
    doc["httpsOnlyMode"] = m_settings.httpsOnlyMode;
    doc["stripTrackingParams"] = m_settings.stripTrackingParams;
    doc["resistFingerprinting"] = m_settings.resistFingerprinting;
    doc["blockWebRTCLeak"] = m_settings.blockWebRTCLeak;
    doc["doNotTrack"] = m_settings.doNotTrack;
    doc["javascriptEnabled"] = m_settings.javascriptEnabled;
    doc["spoofTimezoneUtc"] = m_settings.spoofTimezoneUtc;
    doc["blockBatteryAndSensors"] = m_settings.blockBatteryAndSensors;
    doc["referrerTrimming"] = m_settings.referrerTrimming;
    doc["blockPingAndBeacon"] = m_settings.blockPingAndBeacon;

    doc["dnsPrefetch"] = m_settings.dnsPrefetch;
    doc["backgroundTabThrottling"] = m_settings.backgroundTabThrottling;
    doc["preferredLanguage"] = m_settings.preferredLanguage;
    doc["spellCheckEnabled"] = m_settings.spellCheckEnabled;
    doc["askWhereToSave"] = m_settings.askWhereToSave;
    doc["reduceMotion"] = m_settings.reduceMotion;
    doc["highContrastWeb"] = m_settings.highContrastWeb;

    doc["adblockEnabled"] = m_settings.adblockEnabled;
    doc["adblockLevel"] = m_settings.adblockLevel;
    doc["cosmeticFiltering"] = m_settings.cosmeticFiltering;
    doc["antiAdblockDefusal"] = m_settings.antiAdblockDefusal;
    doc["trackerAndCnameBlocking"] = m_settings.trackerAndCnameBlocking;
    doc["popupAndRedirectBlocking"] = m_settings.popupAndRedirectBlocking;
    doc["customFilters"] = m_settings.customFilters;
    doc["shieldsPausedHosts"] = m_settings.shieldsPausedHosts;

    doc["extensionsEnabled"] = m_settings.extensionsEnabled;
    doc["chromeWebStoreSupport"] = m_settings.chromeWebStoreSupport;
    doc["firefoxAddonsEnabled"] = m_settings.firefoxAddonsEnabled;
    doc["extraCommandPalette"] = m_settings.extraCommandPalette;
    doc["extraSplitView"] = m_settings.extraSplitView;
    doc["extraReaderView"] = m_settings.extraReaderView;
    doc["win11Transparency"] = m_settings.win11Transparency;
    doc["linuxTransparency"] = m_settings.linuxTransparency;
    doc["drmSupport"] = m_settings.drmSupport;
    doc["multiEngineSwitching"] = m_settings.multiEngineSwitching;
    doc["browserEngine"] = m_settings.browserEngine;
    doc["siteEngineRules"] = m_settings.siteEngineRules;
    doc["oneLineUi"] = m_settings.oneLineUi;
    doc["mediaDownloader"] = m_settings.mediaDownloader;
    doc["mediaPlayerEnabled"] = m_settings.mediaPlayerEnabled;
    doc["accentTint"] = m_settings.accentTint;
    doc["liquidGlass"] = m_settings.liquidGlass;
    doc["tabGroupsEnabled"] = m_settings.tabGroupsEnabled;
    doc["searchSuggestions"] = m_settings.searchSuggestions;
    doc["materialYou"] = m_settings.materialYou;
    doc["webExtensionsPerf"] = m_settings.webExtensionsPerf;
    doc["autoUpdateEnabled"] = m_settings.autoUpdateEnabled;
    doc["savePasswords"] = m_settings.savePasswords;
    doc["saveAddresses"] = m_settings.saveAddresses;
    doc["showNtpShortcuts"] = m_settings.showNtpShortcuts;
    doc["showNtpMediaPlayer"] = m_settings.showNtpMediaPlayer;

    if (m_incognito) return;
    writeFileUtf8((fs::path(activeProfileDir()) / "settings.json").wstring(), json::dump(doc));
}

void BrowserState::loadVaults() {
    m_passwords.clear();
    m_addresses.clear();
    if (m_incognito) return;
    fs::path pDir(activeProfileDir());
    {
        std::string enc = readFileUtf8((pDir / "passwords.vault").wstring());
        std::string raw = decryptVaultUtf8(enc);
        json::Value doc;
        if (!raw.empty() && json::parse(raw, doc) && doc.isArray()) {
            for (const auto& it : doc.asArray()) {
                if (!it.isObject()) continue;
                SavedPassword sp;
                if (const auto* v = it.get("id")) sp.id = v->asString();
                if (const auto* v = it.get("origin")) sp.origin = v->asString();
                if (const auto* v = it.get("username")) sp.username = v->asString();
                if (const auto* v = it.get("password")) sp.password = v->asString();
                if (const auto* v = it.get("createdAt")) sp.createdAt = v->asString();
                if (!sp.origin.empty() && !sp.username.empty()) m_passwords.push_back(std::move(sp));
            }
        }
    }
    {
        std::string enc = readFileUtf8((pDir / "addresses.vault").wstring());
        std::string raw = decryptVaultUtf8(enc);
        json::Value doc;
        if (!raw.empty() && json::parse(raw, doc) && doc.isArray()) {
            for (const auto& it : doc.asArray()) {
                if (!it.isObject()) continue;
                SavedAddress sa;
                if (const auto* v = it.get("id")) sa.id = v->asString();
                if (const auto* v = it.get("name")) sa.name = v->asString();
                if (const auto* v = it.get("street")) sa.street = v->asString();
                if (const auto* v = it.get("cityStateZip")) sa.cityStateZip = v->asString();
                if (const auto* v = it.get("phone")) sa.phone = v->asString();
                if (const auto* v = it.get("email")) sa.email = v->asString();
                if (const auto* v = it.get("createdAt")) sa.createdAt = v->asString();
                if (!sa.street.empty() || !sa.name.empty()) m_addresses.push_back(std::move(sa));
            }
        }
    }
}

void BrowserState::saveVaults() {
    if (m_incognito) return;
    fs::path pDir(activeProfileDir());
    {
        json::Array arr;
        for (const auto& sp : m_passwords) {
            json::Value o(json::Object{});
            o["id"] = sp.id;
            o["origin"] = sp.origin;
            o["username"] = sp.username;
            o["password"] = sp.password;
            o["createdAt"] = sp.createdAt;
            arr.push_back(std::move(o));
        }
        writeFileUtf8((pDir / "passwords.vault").wstring(), encryptVaultUtf8(json::dump(json::Value(std::move(arr)), 0)));
    }
    {
        json::Array arr;
        for (const auto& sa : m_addresses) {
            json::Value o(json::Object{});
            o["id"] = sa.id;
            o["name"] = sa.name;
            o["street"] = sa.street;
            o["cityStateZip"] = sa.cityStateZip;
            o["phone"] = sa.phone;
            o["email"] = sa.email;
            o["createdAt"] = sa.createdAt;
            arr.push_back(std::move(o));
        }
        writeFileUtf8((pDir / "addresses.vault").wstring(), encryptVaultUtf8(json::dump(json::Value(std::move(arr)), 0)));
    }
}

void BrowserState::savePassword(const std::string& origin, const std::string& username, const std::string& password) {
    if (origin.empty() || username.empty() || password.empty() || m_incognito || !m_settings.savePasswords) return;
    for (auto& sp : m_passwords) {
        if (sp.origin == origin && sp.username == username) {
            sp.password = password;
            saveVaults();
            return;
        }
    }
    m_passwords.insert(m_passwords.begin(), SavedPassword{
        "pw_" + std::to_string(GetTickCount64()), origin, username, password, isoTimestampNow()
    });
    saveVaults();
}

void BrowserState::deletePassword(const std::string& id) {
    m_passwords.erase(std::remove_if(m_passwords.begin(), m_passwords.end(),
        [&](const SavedPassword& p) { return p.id == id; }), m_passwords.end());
    saveVaults();
}

void BrowserState::saveAddress(const std::string& name, const std::string& street, const std::string& cityStateZip, const std::string& phone, const std::string& email) {
    if ((name.empty() && street.empty()) || m_incognito || !m_settings.saveAddresses) return;
    m_addresses.insert(m_addresses.begin(), SavedAddress{
        "ad_" + std::to_string(GetTickCount64()), name, street, cityStateZip, phone, email, isoTimestampNow()
    });
    saveVaults();
}

void BrowserState::deleteAddress(const std::string& id) {
    m_addresses.erase(std::remove_if(m_addresses.begin(), m_addresses.end(),
        [&](const SavedAddress& a) { return a.id == id; }), m_addresses.end());
    saveVaults();
}

void BrowserState::resetSettingsToDefaults() {
    m_settings = BrowserSettings{};
    refreshEffectiveTheme();
    saveSettings();
}

bool BrowserState::refreshEffectiveTheme() {
    bool prev = m_settings.lightUi;
    if (m_settings.themeMode == "light") m_settings.lightUi = true;
    else if (m_settings.themeMode == "dark") m_settings.lightUi = false;
    else m_settings.lightUi = isWindowsLightThemeEnabled();
    return prev != m_settings.lightUi;
}

bool BrowserState::isHostShieldsPaused(const std::string& host) const {
    if (host.empty() || m_settings.shieldsPausedHosts.empty()) return false;
    std::string lowHost = toLowerCopy(host);
    std::istringstream iss(m_settings.shieldsPausedHosts);
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream cs(line);
        std::string tok;
        while (std::getline(cs, tok, ',')) {
            while (!tok.empty() && std::isspace(static_cast<unsigned char>(tok.front()))) tok.erase(tok.begin());
            while (!tok.empty() && std::isspace(static_cast<unsigned char>(tok.back()))) tok.pop_back();
            if (!tok.empty() && toLowerCopy(tok) == lowHost) return true;
        }
    }
    return false;
}

void BrowserState::setHostShieldsPaused(const std::string& host, bool paused) {
    if (host.empty()) return;
    std::string lowHost = toLowerCopy(host);
    std::vector<std::string> hosts;
    std::istringstream iss(m_settings.shieldsPausedHosts);
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream cs(line);
        std::string tok;
        while (std::getline(cs, tok, ',')) {
            while (!tok.empty() && std::isspace(static_cast<unsigned char>(tok.front()))) tok.erase(tok.begin());
            while (!tok.empty() && std::isspace(static_cast<unsigned char>(tok.back()))) tok.pop_back();
            if (!tok.empty() && toLowerCopy(tok) != lowHost) hosts.push_back(tok);
        }
    }
    if (paused) hosts.push_back(lowHost);
    std::string joined;
    for (size_t i = 0; i < hosts.size(); ++i) {
        if (i > 0) joined.push_back('\n');
        joined += hosts[i];
    }
    m_settings.shieldsPausedHosts = joined;
    saveSettings();
}

std::string BrowserState::effectiveEngineForHost(const std::string& host) const {
    std::string fallback = m_settings.browserEngine;
    if (fallback != "webkit" && fallback != "chromium" && fallback != "gecko") fallback = "webkit";
    if (!m_settings.multiEngineSwitching) return "webkit";
    if (host.empty() || m_settings.siteEngineRules.empty()) return fallback;

    std::string lowHost = toLowerCopy(host);
    if (lowHost.rfind("www.", 0) == 0) lowHost = lowHost.substr(4);

    std::istringstream iss(m_settings.siteEngineRules);
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream cs(line);
        std::string item;
        while (std::getline(cs, item, ',')) {
            size_t eq = item.find('=');
            if (eq == std::string::npos) continue;
            std::string h = toLowerCopy(item.substr(0, eq));
            std::string eng = toLowerCopy(item.substr(eq + 1));
            auto trim = [](std::string& str) {
                while (!str.empty() && std::isspace(static_cast<unsigned char>(str.front()))) str.erase(str.begin());
                while (!str.empty() && std::isspace(static_cast<unsigned char>(str.back()))) str.pop_back();
            };
            trim(h);
            trim(eng);
            if (h.rfind("www.", 0) == 0) h = h.substr(4);
            if (h.empty() || (eng != "webkit" && eng != "chromium" && eng != "gecko")) continue;
            if (lowHost == h || (lowHost.size() > h.size() &&
                lowHost.compare(lowHost.size() - h.size(), h.size(), h) == 0 &&
                lowHost[lowHost.size() - h.size() - 1] == '.')) {
                return eng;
            }
        }
    }
    return fallback;
}

void BrowserState::setSiteEngineRule(const std::string& host, const std::string& engine) {
    std::string h = toLowerCopy(host);
    if (h.rfind("www.", 0) == 0) h = h.substr(4);
    if (h.empty()) return;
    std::string eng = toLowerCopy(engine);
    if (eng != "webkit" && eng != "chromium" && eng != "gecko" && eng != "default") return;

    std::vector<std::string> rules;
    std::istringstream iss(m_settings.siteEngineRules);
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream cs(line);
        std::string item;
        while (std::getline(cs, item, ',')) {
            while (!item.empty() && std::isspace(static_cast<unsigned char>(item.front()))) item.erase(item.begin());
            while (!item.empty() && std::isspace(static_cast<unsigned char>(item.back()))) item.pop_back();
            if (item.empty()) continue;
            size_t eq = item.find('=');
            if (eq == std::string::npos) continue;
            std::string eh = toLowerCopy(item.substr(0, eq));
            if (eh.rfind("www.", 0) == 0) eh = eh.substr(4);
            if (eh != h) rules.push_back(item);
        }
    }
    if (eng != "default") {
        rules.push_back(h + "=" + eng);
    }
    std::string joined;
    for (size_t i = 0; i < rules.size(); ++i) {
        if (i > 0) joined.push_back('\n');
        joined += rules[i];
    }
    m_settings.siteEngineRules = joined;
    saveSettings();
}

std::vector<std::string> BrowserState::loadSavedSessionUrls() const {
    std::vector<std::string> urls;
    std::string raw = readFileUtf8((fs::path(activeProfileDir()) / "session.json").wstring());
    json::Value doc;
    if (!raw.empty() && json::parse(raw, doc) && doc.isArray()) {
        for (const auto& item : doc.asArray()) {
            if (item.isString() && !item.asString().empty()) urls.push_back(item.asString());
        }
    }
    return urls;
}

void BrowserState::saveSessionUrls(const std::vector<std::string>& urls) const {
    json::Array arr;
    for (const auto& u : urls) arr.emplace_back(u);
    writeFileUtf8((fs::path(activeProfileDir()) / "session.json").wstring(), json::dump(json::Value(std::move(arr))));
}

void BrowserState::saveBookmarks() {
    json::Array arr;
    for (const auto& bm : m_bookmarks) {
        json::Value o(json::Object{});
        o["title"] = bm.title;
        o["url"] = bm.url;
        o["addedAt"] = bm.addedAt;
        arr.push_back(std::move(o));
    }
    writeFileUtf8((fs::path(activeProfileDir()) / "bookmarks.json").wstring(), json::dump(json::Value(std::move(arr))));
}

bool BrowserState::isBookmarked(const std::string& url) const {
    for (const auto& bm : m_bookmarks) if (bm.url == url) return true;
    return false;
}

bool BrowserState::toggleBookmark(const std::string& title, const std::string& url) {
    if (isBookmarked(url)) { removeBookmark(url); return false; }
    addBookmark(title, url);
    return true;
}

bool BrowserState::addBookmark(const std::string& title, const std::string& url) {
    if (url.empty() || url == "about:blank") return false;
    if (isBookmarked(url)) return true;
    m_bookmarks.push_back(BookmarkItem{title.empty() ? url : title, url, isoTimestampNow()});
    saveBookmarks();
    return true;
}

bool BrowserState::removeBookmark(const std::string& url) {
    auto it = std::remove_if(m_bookmarks.begin(), m_bookmarks.end(), [&](const BookmarkItem& b) { return b.url == url; });
    if (it == m_bookmarks.end()) return false;
    m_bookmarks.erase(it, m_bookmarks.end());
    saveBookmarks();
    return true;
}

void BrowserState::saveHistory() {
    if (m_incognito) return;
    json::Array arr;
    for (const auto& h : m_history) {
        json::Value o(json::Object{});
        o["title"] = h.title;
        o["url"] = h.url;
        o["visitedAt"] = h.visitedAt;
        o["visitCount"] = h.visitCount;
        arr.push_back(std::move(o));
    }
    writeFileUtf8((fs::path(activeProfileDir()) / "history.json").wstring(), json::dump(json::Value(std::move(arr))));
}

void BrowserState::recordVisit(const std::string& title, const std::string& url) {
    if (url.empty() || url == "about:blank" || url.rfind("data:", 0) == 0 || url.rfind("lynxion://", 0) == 0) return;
    for (auto it = m_history.begin(); it != m_history.end(); ++it) {
        if (it->url == url) {
            HistoryEntry updated = *it;
            if (!title.empty()) updated.title = title;
            updated.visitedAt = isoTimestampNow();
            updated.visitCount += 1;
            m_history.erase(it);
            m_history.insert(m_history.begin(), std::move(updated));
            saveHistory();
            return;
        }
    }
    m_history.insert(m_history.begin(), HistoryEntry{title.empty() ? url : title, url, isoTimestampNow(), 1});
    if (m_history.size() > 500) m_history.resize(500);
    saveHistory();
}

void BrowserState::clearHistory() {
    m_history.clear();
    saveHistory();
}

void BrowserState::saveDownloads() {
    if (m_incognito) return;
    std::vector<DownloadRecord> snap;
    {
        std::lock_guard<std::mutex> lk(m_dlMutex);
        snap = m_downloads;
    }
    json::Array arr;
    for (const auto& d : snap) {
        json::Value o(json::Object{});
        o["id"] = d.id;
        o["filename"] = d.filename;
        o["url"] = d.url;
        o["savePath"] = d.savePath;
        o["bytesReceived"] = d.bytesReceived;
        o["totalBytes"] = d.totalBytes;
        o["status"] = d.status;
        o["startedAt"] = d.startedAt;
        arr.push_back(std::move(o));
    }
    writeFileUtf8((fs::path(activeProfileDir()) / "downloads.json").wstring(), json::dump(json::Value(std::move(arr))));
}

std::vector<DownloadRecord> BrowserState::downloads() const {
    std::lock_guard<std::mutex> lk(m_dlMutex);
    return m_downloads;
}

uint64_t BrowserState::beginDownload(
    const std::string& filename, const std::string& url, const std::string& savePath) {
    uint64_t id = 0;
    {
        std::lock_guard<std::mutex> lk(m_dlMutex);
        id = m_nextDownloadId++;
        m_downloads.insert(
            m_downloads.begin(),
            DownloadRecord{id, filename, url, savePath, 0, 0, "in_progress", isoTimestampNow()});
        if (m_downloads.size() > 150) m_downloads.resize(150);
    }
    saveDownloads();
    return id;
}

void BrowserState::updateDownloadProgress(uint64_t id, uint64_t bytesReceived, uint64_t totalBytes) {
    std::lock_guard<std::mutex> lk(m_dlMutex);
    for (auto& d : m_downloads) {
        if (d.id == id) { d.bytesReceived = bytesReceived; d.totalBytes = totalBytes; break; }
    }
}

void BrowserState::finishDownload(uint64_t id, bool success) {
    {
        std::lock_guard<std::mutex> lk(m_dlMutex);
        bool found = false;
        for (auto& d : m_downloads) {
            if (d.id == id) { d.status = success ? "completed" : "failed"; found = true; break; }
        }
        if (!found) return;
    }
    saveDownloads();
}

void BrowserState::clearDownloads() {
    {
        std::lock_guard<std::mutex> lk(m_dlMutex);
        m_downloads.clear();
    }
    saveDownloads();
}

void BrowserState::clearWebkitProfileStorageDirs() {
    std::error_code ec;
    fs::remove_all(fs::path(webkitDataDir()), ec);
    ensureDirectoriesForProfile(m_activeProfileId);
}

json::Value BrowserState::toStateSnapshotJson() const {
    json::Value root(json::Object{});
    root["version"] = kLynxionVersion;

    json::Value s(json::Object{});
    s["themeMode"] = m_settings.themeMode;
    s["accentColor"] = m_settings.accentColor;
    s["lightUi"] = m_settings.lightUi;
    s["compactBar"] = m_settings.compactBar;
    s["verticalTabs"] = m_settings.verticalTabs;
    s["verticalTabsWidth"] = m_settings.verticalTabsWidth;
    s["showTabFavicons"] = m_settings.showTabFavicons;
    s["showBookmarksBar"] = m_settings.showBookmarksBar;
    s["showHomeButton"] = m_settings.showHomeButton;
    s["pinDownloadsButton"] = m_settings.pinDownloadsButton;
    s["searchEngine"] = m_settings.searchEngine;
    s["restoreSessionOnStartup"] = m_settings.restoreSessionOnStartup;

    s["defaultFontFamily"] = m_settings.defaultFontFamily;
    s["minimumFontSize"] = m_settings.minimumFontSize;
    s["defaultPageZoom"] = m_settings.defaultPageZoom;
    s["loadsImages"] = m_settings.loadsImages;
    s["developerExtras"] = m_settings.developerExtras;
    s["smoothScrolling"] = m_settings.smoothScrolling;

    s["saveCookiesAndData"] = m_settings.saveCookiesAndData;
    s["clearOnExit"] = m_settings.clearOnExit;
    s["cookiePolicy"] = m_settings.cookiePolicy;
    s["httpsOnlyMode"] = m_settings.httpsOnlyMode;
    s["stripTrackingParams"] = m_settings.stripTrackingParams;
    s["resistFingerprinting"] = m_settings.resistFingerprinting;
    s["blockWebRTCLeak"] = m_settings.blockWebRTCLeak;
    s["doNotTrack"] = m_settings.doNotTrack;
    s["javascriptEnabled"] = m_settings.javascriptEnabled;
    s["spoofTimezoneUtc"] = m_settings.spoofTimezoneUtc;
    s["blockBatteryAndSensors"] = m_settings.blockBatteryAndSensors;
    s["referrerTrimming"] = m_settings.referrerTrimming;
    s["blockPingAndBeacon"] = m_settings.blockPingAndBeacon;

    s["dnsPrefetch"] = m_settings.dnsPrefetch;
    s["backgroundTabThrottling"] = m_settings.backgroundTabThrottling;
    s["preferredLanguage"] = m_settings.preferredLanguage;
    s["spellCheckEnabled"] = m_settings.spellCheckEnabled;
    s["askWhereToSave"] = m_settings.askWhereToSave;
    s["reduceMotion"] = m_settings.reduceMotion;
    s["highContrastWeb"] = m_settings.highContrastWeb;

    s["adblockEnabled"] = m_settings.adblockEnabled;
    s["adblockLevel"] = m_settings.adblockLevel;
    s["cosmeticFiltering"] = m_settings.cosmeticFiltering;
    s["antiAdblockDefusal"] = m_settings.antiAdblockDefusal;
    s["trackerAndCnameBlocking"] = m_settings.trackerAndCnameBlocking;
    s["popupAndRedirectBlocking"] = m_settings.popupAndRedirectBlocking;
    s["customFilters"] = m_settings.customFilters;
    s["shieldsPausedHosts"] = m_settings.shieldsPausedHosts;

    s["extensionsEnabled"] = m_settings.extensionsEnabled;
    s["chromeWebStoreSupport"] = m_settings.chromeWebStoreSupport;
    s["firefoxAddonsEnabled"] = m_settings.firefoxAddonsEnabled;
    s["extraCommandPalette"] = m_settings.extraCommandPalette;
    s["extraSplitView"] = m_settings.extraSplitView;
    s["extraReaderView"] = m_settings.extraReaderView;
    s["win11Transparency"] = m_settings.win11Transparency;
    s["linuxTransparency"] = m_settings.linuxTransparency;
    s["drmSupport"] = m_settings.drmSupport;
    s["multiEngineSwitching"] = m_settings.multiEngineSwitching;
    s["browserEngine"] = m_settings.browserEngine;
    s["siteEngineRules"] = m_settings.siteEngineRules;
    s["oneLineUi"] = m_settings.oneLineUi;
    s["mediaDownloader"] = m_settings.mediaDownloader;
    s["mediaPlayerEnabled"] = m_settings.mediaPlayerEnabled;
    s["accentTint"] = m_settings.accentTint;
    s["liquidGlass"] = m_settings.liquidGlass;
    s["tabGroupsEnabled"] = m_settings.tabGroupsEnabled;
    s["searchSuggestions"] = m_settings.searchSuggestions;
    s["materialYou"] = m_settings.materialYou;
    s["webExtensionsPerf"] = m_settings.webExtensionsPerf;
    s["autoUpdateEnabled"] = m_settings.autoUpdateEnabled;
    s["savePasswords"] = m_settings.savePasswords;
    s["saveAddresses"] = m_settings.saveAddresses;
    s["showNtpShortcuts"] = m_settings.showNtpShortcuts;
    s["showNtpMediaPlayer"] = m_settings.showNtpMediaPlayer;
    root["settings"] = std::move(s);
    root["incognito"] = m_incognito;

    root["activeProfileId"] = m_activeProfileId;
    root["totalBlockedAds"] = m_totalBlockedAds;
    root["totalBlockedTrackers"] = m_totalBlockedTrackers;
    root["profileDir"] = wideToUtf8(activeProfileDir());

    json::Array profArr;
    for (const auto& p : m_profiles) {
        json::Value po(json::Object{});
        po["id"] = p.id;
        po["name"] = p.name;
        po["avatarText"] = p.avatarText;
        po["accentHex"] = p.accentHex;
        po["createdAt"] = p.createdAt;
        profArr.push_back(std::move(po));
    }
    root["profiles"] = std::move(profArr);

    json::Array bmArr;
    for (const auto& bm : m_bookmarks) {
        json::Value bo(json::Object{});
        bo["title"] = bm.title;
        bo["url"] = bm.url;
        bo["addedAt"] = bm.addedAt;
        bmArr.push_back(std::move(bo));
    }
    root["bookmarks"] = std::move(bmArr);

    json::Array hArr;
    for (const auto& h : m_history) {
        json::Value ho(json::Object{});
        ho["title"] = h.title;
        ho["url"] = h.url;
        ho["visitedAt"] = h.visitedAt;
        ho["visitCount"] = h.visitCount;
        hArr.push_back(std::move(ho));
    }
    root["history"] = std::move(hArr);

    json::Array dArr;
    {
        std::lock_guard<std::mutex> lk(m_dlMutex);
        for (const auto& d : m_downloads) {
            json::Value dl(json::Object{});
            dl["id"] = d.id;
            dl["filename"] = d.filename;
            dl["url"] = d.url;
            dl["savePath"] = d.savePath;
            dl["bytesReceived"] = d.bytesReceived;
            dl["totalBytes"] = d.totalBytes;
            dl["status"] = d.status;
            dl["startedAt"] = d.startedAt;
            dArr.push_back(std::move(dl));
        }
    }
    root["downloads"] = std::move(dArr);

    json::Array pwArr;
    for (const auto& sp : m_passwords) {
        json::Value o(json::Object{});
        o["id"] = sp.id;
        o["origin"] = sp.origin;
        o["username"] = sp.username;
        o["createdAt"] = sp.createdAt;
        pwArr.push_back(std::move(o));
    }
    root["savedPasswords"] = std::move(pwArr);

    json::Array adArr;
    for (const auto& sa : m_addresses) {
        json::Value o(json::Object{});
        o["id"] = sa.id;
        o["name"] = sa.name;
        o["street"] = sa.street;
        o["cityStateZip"] = sa.cityStateZip;
        o["phone"] = sa.phone;
        o["email"] = sa.email;
        o["createdAt"] = sa.createdAt;
        adArr.push_back(std::move(o));
    }
    root["savedAddresses"] = std::move(adArr);

    return root;
}

} // namespace lynxion
