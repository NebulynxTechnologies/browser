#pragma once

#include "json_lite.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace lynxion {

inline constexpr const char* kLynxionVersion = "0.2.0";

std::string wideToUtf8(const std::wstring& wide);
std::wstring utf8ToWide(const std::string& utf8);
std::string readFileUtf8(const std::wstring& path);
bool writeFileUtf8(const std::wstring& path, const std::string& content);
std::string isoTimestampNow();
bool isWindowsLightThemeEnabled();
uint32_t accentColorRgb(const std::string& accentName, bool lightUi);

struct BrowserSettings {
    // Appearance & Tabs (Web page dark/light follows browser dark/light mode; never forced dark CSS)
    std::string themeMode = "system"; // dark | light | system
    std::string accentColor = "blue"; // blue | purple | pink | red | orange | yellow | green | graphite
    bool lightUi = false;
    bool compactBar = false;
    bool verticalTabs = false;
    int verticalTabsWidth = 224;
    bool showTabFavicons = true;
    bool showBookmarksBar = false;
    bool showHomeButton = false;
    bool pinDownloadsButton = false;
    std::string searchEngine = "duckduckgo"; // duckduckgo | startpage | brave | google | bing
    bool restoreSessionOnStartup = false;

    // Typography & Page Rendering
    std::string defaultFontFamily = "system"; // system | Segoe UI | Arial | Georgia
    int minimumFontSize = 0;
    double defaultPageZoom = 1.0;
    bool loadsImages = true;
    bool developerExtras = true;
    bool smoothScrolling = true;

    // Privacy & Data (Saves data & cookies by default + LibreWolf / Firefox toggles)
    bool saveCookiesAndData = true;
    bool clearOnExit = false;
    std::string cookiePolicy = "third_party_blocked"; // allow_all | third_party_blocked | block_all
    bool httpsOnlyMode = false;
    bool stripTrackingParams = true;
    bool resistFingerprinting = true;
    bool blockWebRTCLeak = true;
    bool doNotTrack = true;
    bool javascriptEnabled = true;
    bool spoofTimezoneUtc = false;
    bool blockBatteryAndSensors = true;
    bool referrerTrimming = true;
    bool blockPingAndBeacon = true;

    // Performance, Languages & Accessibility
    bool dnsPrefetch = false;
    bool backgroundTabThrottling = true;
    std::string preferredLanguage = "en-US";
    bool spellCheckEnabled = true;
    bool askWhereToSave = false;
    bool reduceMotion = false;
    bool highContrastWeb = false;

    // Shields & Adblock (Brave / Opera / uBlock Origin)
    bool adblockEnabled = true;
    std::string adblockLevel = "standard"; // off | standard | aggressive
    bool cosmeticFiltering = true;
    bool antiAdblockDefusal = true;
    bool trackerAndCnameBlocking = true;
    bool popupAndRedirectBlocking = true;
    std::string customFilters;
    std::string shieldsPausedHosts; // comma/newline separated hosts with shields paused

    // Experimental Chrome & Firefox Extensions
    bool extensionsEnabled = false;
    bool chromeWebStoreSupport = false;
    bool firefoxAddonsEnabled = false;

    // Extra Features, New Experiments & Platform Transparency (Disabled by default)
    bool extraCommandPalette = false;
    bool extraSplitView = false;
    bool extraReaderView = false;
    std::string win11Transparency = "none"; // none | mica | tabbed
    bool linuxTransparency = false;       // Linux GTK compositor transparency (Unavailable on Windows)

    bool drmSupport = false;
    bool multiEngineSwitching = false;
    std::string browserEngine = "webkit"; // webkit | chromium | gecko
    std::string siteEngineRules;          // host=engine (newline/comma separated, e.g. youtube.com=gecko)
    bool oneLineUi = false;
    bool mediaDownloader = false;
    bool mediaPlayerEnabled = false;
    bool accentTint = false;
    bool liquidGlass = false;
    bool tabGroupsEnabled = true;
    bool searchSuggestions = true;
    bool materialYou = false;             // Android-exclusive placeholder shown Unavailable on Desktop
    bool webExtensionsPerf = true;

    // Auto-updates & Encrypted Vault Autofill & New Tab Customization
    bool autoUpdateEnabled = true;
    bool savePasswords = true;
    bool saveAddresses = true;
    bool showNtpShortcuts = true;
    bool showNtpMediaPlayer = true;
};

struct SavedPassword {
    std::string id;
    std::string origin;
    std::string username;
    std::string password;
    std::string createdAt;
};

struct SavedAddress {
    std::string id;
    std::string name;
    std::string street;
    std::string cityStateZip;
    std::string phone;
    std::string email;
    std::string createdAt;
};

struct ProfileInfo {
    std::string id;
    std::string name;
    std::string avatarText;
    std::string accentHex;
    std::string createdAt;
};

struct BookmarkItem {
    std::string title;
    std::string url;
    std::string addedAt;
};

struct HistoryEntry {
    std::string title;
    std::string url;
    std::string visitedAt;
    int visitCount = 1;
};

struct DownloadRecord {
    uint64_t id = 0;
    std::string filename;
    std::string url;
    std::string savePath;
    uint64_t bytesReceived = 0;
    uint64_t totalBytes = 0;
    std::string status = "in_progress";
    std::string startedAt;
};

class BrowserState {
public:
    BrowserState();

    void initialize(const std::wstring& customRootDir = {});

    // Private Encrypted Incognito Mode
    bool isIncognito() const { return m_incognito; }
    void setIncognito(bool inc);

    // Global Profiles
    const std::vector<ProfileInfo>& profiles() const { return m_profiles; }
    const ProfileInfo& activeProfile() const;
    std::string activeProfileId() const { return m_activeProfileId; }
    bool createProfile(const std::string& name, const std::string& avatarText, const std::string& accentHex, ProfileInfo& out);
    bool switchProfile(const std::string& profileId);
    bool renameProfile(const std::string& profileId, const std::string& newName);
    bool deleteProfile(const std::string& profileId);

    // Paths for active profile
    std::wstring rootDir() const { return m_rootDir; }
    std::wstring activeProfileDir() const;
    std::wstring webkitDataDir() const;
    std::wstring extensionsDir() const;
    std::wstring faviconsDir() const;
    std::wstring downloadsDefaultDir() const;

    // Settings
    BrowserSettings& settings() { return m_settings; }
    const BrowserSettings& settings() const { return m_settings; }
    void saveSettings();
    void resetSettingsToDefaults();
    bool refreshEffectiveTheme();

    // Per-site Shields & Web Engine helpers
    bool isHostShieldsPaused(const std::string& host) const;
    void setHostShieldsPaused(const std::string& host, bool paused);
    std::string effectiveEngineForHost(const std::string& host) const;
    void setSiteEngineRule(const std::string& host, const std::string& engine);

    // Session tabs
    std::vector<std::string> loadSavedSessionUrls() const;
    void saveSessionUrls(const std::vector<std::string>& urls) const;

    // Bookmarks
    const std::vector<BookmarkItem>& bookmarks() const { return m_bookmarks; }
    bool isBookmarked(const std::string& url) const;
    bool toggleBookmark(const std::string& title, const std::string& url);
    bool addBookmark(const std::string& title, const std::string& url);
    bool removeBookmark(const std::string& url);

    // History
    const std::vector<HistoryEntry>& history() const { return m_history; }
    void recordVisit(const std::string& title, const std::string& url);
    void clearHistory();

    // Downloads
    std::vector<DownloadRecord> downloads() const;
    uint64_t beginDownload(const std::string& filename, const std::string& url, const std::string& savePath);
    void updateDownloadProgress(uint64_t id, uint64_t bytesReceived, uint64_t totalBytes);
    void finishDownload(uint64_t id, bool success);
    void clearDownloads();

    // Browsing Data cleanup & stats
    void clearWebkitProfileStorageDirs();
    uint64_t totalBlockedAds() const { return m_totalBlockedAds; }
    uint64_t totalBlockedTrackers() const { return m_totalBlockedTrackers; }
    void incrementBlockedAds(uint64_t delta = 1, bool isTracker = false) {
        m_totalBlockedAds += delta;
        if (isTracker) m_totalBlockedTrackers += delta;
    }

    // Serialization for internal lynxion:// IPC
    json::Value toStateSnapshotJson() const;

    // Encrypted Vault (DPAPI CryptProtectData)
    const std::vector<SavedPassword>& savedPasswords() const { return m_passwords; }
    void savePassword(const std::string& origin, const std::string& username, const std::string& password);
    void deletePassword(const std::string& id);

    const std::vector<SavedAddress>& savedAddresses() const { return m_addresses; }
    void saveAddress(const std::string& name, const std::string& street, const std::string& cityStateZip, const std::string& phone, const std::string& email);
    void deleteAddress(const std::string& id);

private:
    void ensureDirectoriesForProfile(const std::string& profileId);
    void loadGlobal();
    void saveGlobal();
    void loadProfileData();
    void saveBookmarks();
    void saveHistory();
    void saveDownloads();
    void loadVaults();
    void saveVaults();

    std::wstring m_rootDir;
    bool m_incognito = false;
    std::vector<ProfileInfo> m_profiles;
    std::string m_activeProfileId = "default";

    BrowserSettings m_settings;
    std::vector<BookmarkItem> m_bookmarks;
    std::vector<HistoryEntry> m_history;
    std::vector<DownloadRecord> m_downloads;
    mutable std::mutex m_dlMutex;
    std::vector<SavedPassword> m_passwords;
    std::vector<SavedAddress> m_addresses;
    uint64_t m_nextDownloadId = 1;
    uint64_t m_totalBlockedAds = 0;
    uint64_t m_totalBlockedTrackers = 0;
};

} // namespace lynxion
