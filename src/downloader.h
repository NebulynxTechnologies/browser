#pragma once

#include "browser_state.h"

#include <functional>
#include <string>

namespace lynxion {

// Parallel multi-range WinHTTP downloader + optional aria2c / yt-dlp / magnet handler
class ParallelDownloader {
public:
    static std::wstring findToolOnSystem(const wchar_t* exeName);

    // Downloads http/https URL using multi-range parallel chunks (or aria2c if available).
    static void startDownload(
        BrowserState* state,
        const std::string& url,
        const std::wstring& destPathOverride,
        std::function<void()> onUpdated);

    // Handles magnet: links or .torrent files via aria2c.exe (if installed)
    static void startTorrentOrMagnet(
        BrowserState* state,
        const std::string& magnetOrTorrentPath,
        std::function<void()> onUpdated,
        std::function<void(const std::wstring& msg)> onStatusNotice);

    // Downloads page video via yt-dlp.exe (if installed) with optional formatSpec or direct stream URL
    static void startMediaDownload(
        BrowserState* state,
        const std::string& pageUrl,
        const std::string& fallbackDirectMediaUrl,
        std::function<void()> onUpdated,
        std::function<void(const std::wstring& msg)> onStatusNotice,
        const std::string& formatSpec = {});
};

} // namespace lynxion
