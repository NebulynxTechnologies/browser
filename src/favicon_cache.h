#pragma once

#include <windows.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lynxion {

inline constexpr UINT WM_APP_FAVICON_READY = WM_APP + 101;

class FaviconCache {
public:
    void setStorageDir(const std::wstring& dir);
    void setNotifyHwnd(HWND hwnd) { m_notifyHwnd = hwnd; }

    // Extracts host from http/https URL
    static std::string hostFromUrl(const std::string& utf8Url);

    // Returns raw image bytes if already cached in memory or on disk; otherwise returns empty and schedules async fetch if iconUrl given.
    bool getOrFetch(const std::string& host, const std::string& iconUrl, std::vector<uint8_t>& outBytes);

private:
    std::wstring cachePathForHost(const std::string& host) const;

    HWND m_notifyHwnd = nullptr;
    std::wstring m_dir;
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::vector<uint8_t>> m_memCache;
    std::unordered_set<std::string> m_inFlight;
    std::unordered_set<std::string> m_failedHosts;
};

} // namespace lynxion
