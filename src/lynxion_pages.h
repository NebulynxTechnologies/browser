#pragma once

#include "adblock.h"
#include "browser_state.h"
#include "extensions.h"

#include <string>

namespace lynxion {

bool isLynxionUrl(const std::wstring& url);
bool isLynxionUrlUtf8(const std::string& url);
bool isNewTabLynxionUrl(const std::wstring& url);
std::string normalizeLynxionUrl(const std::string& url);

std::string searchEngineUrlForQuery(const std::string& engine, const std::string& encodedQuery);
std::string resolveOmniboxInput(const std::wstring& input, const BrowserSettings& settings);

// Renders HTML for any lynxion:// page using live BrowserState, AdblockEngine, and ExtensionManager
std::string buildLynxionPageHtml(
    const std::string& lynxionUrl,
    const BrowserState& state,
    const AdblockEngine& adblock,
    const ExtensionManager& extensions);

// Renders uBlock Origin + Brave Shields + Opera toolbar popup HTML
std::string buildShieldsPopupHtml(
    const BrowserState& state,
    const AdblockEngine& adblock,
    const std::string& currentHost,
    uint64_t tabBlockedCount);

// Renders toolbar Downloads Shelf popup HTML
std::string buildDownloadsPopupHtml(const BrowserState& state);

// Renders toolbar Media Player popup HTML
std::string buildMediaPlayerPopupHtml(
    const BrowserState& state,
    const std::string& trackTitle = {},
    const std::string& trackSrc = {},
    bool isPlaying = false,
    double currentTime = 0.0,
    double duration = 0.0,
    bool muted = false,
    double volume = 0.8);

// Renders toolbar Media Downloader selectable quality/stream popup HTML
std::string buildMediaDownloaderPopupHtml(
    const BrowserState& state,
    const std::string& pageTitle,
    const std::string& pageUrl,
    const std::string& optionsJsonArray);

// Renders Tab Crash & Offline / Error pages
std::string buildTabCrashHtml(const std::string& failingUrl, const std::string& errorCode, const std::string& details);
std::string buildOfflineErrorHtml(const std::string& failingUrl, bool isOffline, const std::string& errorCode, const std::string& desc);

} // namespace lynxion
