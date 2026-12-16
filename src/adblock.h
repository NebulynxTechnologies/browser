#pragma once

#include "browser_state.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lynxion {

class AdblockEngine {
public:
    void rebuild(const BrowserSettings& settings);

    bool isEnabled() const { return m_enabled; }
    bool shouldBlockUrl(const std::string& utf8Url, const std::string& firstPartyUrl = {}) const;

    // Strips tracking query params (utm_*, fbclid, gclid, etc.) and applies HTTPS-Only upgrade if enabled
    std::string sanitizeNavigationUrl(const std::string& utf8Url, const BrowserSettings& settings) const;

    // Builds the document-start script for uBlock/Brave/Opera adblock + cosmetic hiding + scriptlets + LibreWolf RFP
    std::string buildDocumentStartScript(const BrowserSettings& settings) const;

    size_t ruleCount() const;

private:
    bool m_enabled = true;
    bool m_blockTrackers = true;
    bool m_aggressive = false;

    std::unordered_set<std::string> m_adDomains;
    std::unordered_set<std::string> m_trackerDomains;
    std::unordered_set<std::string> m_exceptionDomains;
    std::unordered_set<std::string> m_pausedFirstPartyHosts;
    std::vector<std::string> m_urlSubstrings;
    std::vector<std::string> m_extraFileDomains;
    std::vector<std::string> m_customCosmeticSelectors;
    std::unordered_map<std::string, std::vector<std::string>> m_domainCosmeticSelectors;
};

// Generates the live Reader View & Dia Page Extractor script injected on normal web pages
const char* pageUtilitiesScriptSource();

// Generates WebKit YouTube & HTML5 native video recovery script wired to loopback MediaBridge
std::string buildVideoPlaybackScript(uint16_t mediaPort);

} // namespace lynxion
