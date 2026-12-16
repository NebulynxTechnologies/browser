#include "adblock.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lynxion {

namespace {

// Combined EasyList + Brave Shields + Opera Adblocker + uBlock Origin default core lists
constexpr const char* kBuiltinAdDomains[] = {
    // Major ad exchanges & networks
    "doubleclick.net", "googlesyndication.com", "googleadservices.com", "googletagservices.com",
    "adservice.google.com", "pagead2.googlesyndication.com", "tpc.googlesyndication.com",
    "adnxs.com", "adsafeprotected.com", "adform.net", "adroll.com", "advertising.com",
    "amazon-adsystem.com", "aax.amazon-adsystem.com", "c.amazon-adsystem.com",
    "criteo.com", "criteo.net", "taboola.com", "outbrain.com", "revcontent.com", "mgid.com",
    "pubmatic.com", "rubiconproject.com", "openx.net", "casalemedia.com", "indexww.com",
    "bidswitch.net", "moatads.com", "zedo.com", "serving-sys.com", "media.net",
    "sharethrough.com", "triplelift.com", "33across.com", "smartadserver.com", "teads.tv",
    "yieldmo.com", "sovrn.com", "lijit.com", "kargo.com", "gumgum.com", "spotxchange.com",
    "springserve.com", "contextweb.com", "adition.com", "adtech.de", "flashtalking.com",
    "turn.com", "rlcdn.com", "bluekai.com", "krxd.net", "exelator.com",
    // Social / native ad hosts
    "ads-twitter.com", "ads.linkedin.com", "ads.tiktok.com", "ads.reddit.com", "ads.yahoo.com",
    "ad.doubleclick.net", "static.ads-twitter.com", "an.facebook.com", "adcolony.com",
    "applovin.com", "unityads.unity3d.com", "chartboost.com", "vungle.com", "ironsrc.com",
    // Popups, aggressive ads, cryptominers
    "popads.net", "popcash.net", "propellerads.com", "adsterra.com", "exoclick.com",
    "juicyads.com", "trafficjunky.net", "hilltopads.net", "clickadu.com", "pushame.com",
    "coinhive.com", "coin-hive.com", "cryptoloot.pro", "jsecoin.com", "webminepool.com",
};

// EasyPrivacy + Brave + Opera + Peter Lowe tracker/telemetry/CNAME cloaking hosts
constexpr const char* kBuiltinTrackerDomains[] = {
    "google-analytics.com", "ssl.google-analytics.com", "www.google-analytics.com",
    "googletagmanager.com", "analytics.google.com", "app-measurement.com",
    "scorecardresearch.com", "quantserve.com", "omtrdc.net", "demdex.net",
    "hotjar.com", "fullstory.com", "clarity.ms", "mouseflow.com", "crazyegg.com",
    "luckyorange.com", "mixpanel.com", "amplitude.com", "segment.io", "segment.com",
    "heapanalytics.com", "kissmetrics.com", "optimizely.com", "chartbeat.com",
    "newrelic.com", "bam.nr-data.net", "branch.io", "app.link", "adjust.com",
    "appsflyer.com", "kochava.com", "singular.net", "bat.bing.com",
    "connect.facebook.net", "pixel.facebook.com", "analytics.tiktok.com",
    "events.redditmedia.com", "alb.reddit.com", "mc.yandex.ru", "yandex.ru/metrika",
    "adobedtm.com", "2o7.net", "everesttech.net", "mathtag.com", "crwdcntrl.net",
    "agkn.com", "tidaltv.com", "tapad.com", "pippio.com", "liadm.com", "id5-sync.com",
    "criteo.com", "dotomi.com", "rfihub.com", "tribalfusion.com", "imrworldwide.com",
    "effectivemeasure.net", "narrative.io", "permutive.com", "bounceexchange.com",
};

constexpr const char* kBuiltinUrlSubstrings[] = {
    "/pagead/", "/adserver/", "/adsense/", "/adservice/", "/fbevents.js",
    "/gpt.js", "/pubads_impl", "/prebid", "/ads/ga-audiences",
    "/tr/?id=", "/collect?v=", "doubleclick.net/gampad", "/beacon/ad",
    "/sponsor_ad", "/ad_banner", "/popunder",
};

constexpr const char* kTrackingQueryParams[] = {
    "utm_source", "utm_medium", "utm_campaign", "utm_term", "utm_content", "utm_id",
    "utm_source_platform", "utm_creative_format", "utm_marketing_tactic",
    "fbclid", "gclid", "gclsrc", "dclid", "wbraid", "gbraid", "yclid", "msclkid",
    "mc_cid", "mc_eid", "igshid", "_hsenc", "_hsmi", "mkt_tok", "vero_id",
    "oly_enc_id", "oly_anon_id", "ref_src", "ref_url", "spm", "__twitter_impression",
    "wickedid", "twclid", "ttclid", "s_kwcid", "rb_clickid", "irclickid",
};

std::string toLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string trimAscii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

std::string extractHost(const std::string& lowerUrl) {
    size_t schemeEnd = lowerUrl.find("://");
    size_t hostStart = (schemeEnd == std::string::npos) ? 0 : (schemeEnd + 3);
    size_t hostEnd = lowerUrl.find_first_of(":/?#", hostStart);
    if (hostEnd == std::string::npos) hostEnd = lowerUrl.size();
    return lowerUrl.substr(hostStart, hostEnd - hostStart);
}

bool hostInSet(const std::string& host, const std::unordered_set<std::string>& set) {
    if (host.empty() || set.empty()) return false;
    if (set.find(host) != set.end()) return true;
    size_t pos = 0;
    while ((pos = host.find('.', pos)) != std::string::npos) {
        ++pos;
        if (pos < host.size() && set.find(host.substr(pos)) != set.end()) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> loadExtraDomainsFromExeDir() {
    std::vector<std::string> domains;
    wchar_t exePath[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, exePath, MAX_PATH)) return domains;
    std::filesystem::path listPath = std::filesystem::path(exePath).parent_path() / "adblock_domains.txt";
    std::ifstream in(listPath);
    if (!in) return domains;

    std::string line;
    while (std::getline(in, line)) {
        std::string s = toLowerAscii(trimAscii(line));
        if (s.empty() || s[0] == '#' || s[0] == '!') continue;
        if (s.rfind("0.0.0.0 ", 0) == 0) s = trimAscii(s.substr(8));
        else if (s.rfind("127.0.0.1 ", 0) == 0) s = trimAscii(s.substr(10));
        if (s.rfind("||", 0) == 0) s = s.substr(2);
        if (!s.empty() && s.back() == '^') s.pop_back();
        if (!s.empty() && s.find('/') == std::string::npos) {
            domains.push_back(std::move(s));
        }
    }
    return domains;
}

void escapeJsString(std::ostringstream& out, const std::string& s) {
    out << '\'';
    for (char c : s) {
        if (c == '\'' || c == '\\') out << '\\' << c;
        else if (c == '\n') out << "\\n";
        else if (c == '\r') {}
        else out << c;
    }
    out << '\'';
}

} // namespace

void AdblockEngine::rebuild(const BrowserSettings& settings) {
    m_enabled = settings.adblockEnabled && settings.adblockLevel != "off";
    m_blockTrackers = settings.trackerAndCnameBlocking;
    m_aggressive = (settings.adblockLevel == "aggressive");

    m_adDomains.clear();
    m_trackerDomains.clear();
    m_exceptionDomains.clear();
    m_pausedFirstPartyHosts.clear();
    m_urlSubstrings.clear();
    m_extraFileDomains.clear();
    m_customCosmeticSelectors.clear();
    m_domainCosmeticSelectors.clear();

    if (!settings.shieldsPausedHosts.empty()) {
        std::istringstream pss(settings.shieldsPausedHosts);
        std::string pline;
        while (std::getline(pss, pline)) {
            std::istringstream pcs(pline);
            std::string tok;
            while (std::getline(pcs, tok, ',')) {
                std::string p = toLowerAscii(trimAscii(tok));
                if (!p.empty()) m_pausedFirstPartyHosts.insert(std::move(p));
            }
        }
    }

    for (const char* d : kBuiltinAdDomains) {
        m_adDomains.insert(d);
    }
    for (const char* d : kBuiltinTrackerDomains) {
        m_trackerDomains.insert(d);
    }
    for (const char* p : kBuiltinUrlSubstrings) {
        m_urlSubstrings.emplace_back(p);
    }

    m_extraFileDomains = loadExtraDomainsFromExeDir();
    for (const auto& d : m_extraFileDomains) {
        m_adDomains.insert(d);
    }

    // Parse uBlock Origin / EasyList / ABP custom filter lines
    std::istringstream iss(settings.customFilters);
    std::string line;
    while (std::getline(iss, line)) {
        std::string s = trimAscii(line);
        if (s.empty() || s[0] == '!' || s[0] == '#') {
            // Note: "##selector" starts with "##", only single "#" (or "# ") is comment unless it's "#@#"
            if (s.size() < 2 || (s[0] == '#' && s[1] != '#')) continue;
        }

        // Cosmetic rule: "##selector" or "domain.com##selector"
        size_t hashHash = s.find("##");
        if (hashHash != std::string::npos) {
            std::string domainsPart = toLowerAscii(trimAscii(s.substr(0, hashHash)));
            std::string selector = trimAscii(s.substr(hashHash + 2));
            if (!selector.empty()) {
                if (domainsPart.empty()) {
                    m_customCosmeticSelectors.push_back(selector);
                } else {
                    std::istringstream ds(domainsPart);
                    std::string dom;
                    while (std::getline(ds, dom, ',')) {
                        dom = trimAscii(dom);
                        if (!dom.empty()) m_domainCosmeticSelectors[dom].push_back(selector);
                    }
                }
            }
            continue;
        }

        std::string lower = toLowerAscii(s);
        // Exception rule: "@@||domain.com^"
        if (lower.rfind("@@||", 0) == 0) {
            std::string dom = lower.substr(4);
            size_t cut = dom.find_first_of("^/$");
            if (cut != std::string::npos) dom = dom.substr(0, cut);
            if (!dom.empty()) m_exceptionDomains.insert(dom);
            continue;
        }

        // Network domain block rule: "||domain.com^"
        if (lower.rfind("||", 0) == 0) {
            std::string rule = lower.substr(2);
            size_t cut = rule.find_first_of("^$");
            std::string clean = (cut != std::string::npos) ? rule.substr(0, cut) : rule;
            if (!clean.empty() && clean.find('/') == std::string::npos) {
                m_adDomains.insert(clean);
            } else if (!clean.empty()) {
                m_urlSubstrings.push_back(clean);
            }
            continue;
        }

        // Hosts syntax or plain domain
        if (lower.rfind("0.0.0.0 ", 0) == 0) lower = trimAscii(lower.substr(8));
        else if (lower.rfind("127.0.0.1 ", 0) == 0) lower = trimAscii(lower.substr(10));
        if (lower.find('/') == std::string::npos && lower.find('.') != std::string::npos) {
            m_adDomains.insert(lower);
        } else if (!lower.empty()) {
            m_urlSubstrings.push_back(lower);
        }
    }
}

size_t AdblockEngine::ruleCount() const {
    return m_adDomains.size() + m_trackerDomains.size() + m_urlSubstrings.size() + m_customCosmeticSelectors.size();
}

bool AdblockEngine::shouldBlockUrl(const std::string& utf8Url, const std::string& firstPartyUrl) const {
    if (!m_enabled || utf8Url.empty()) return false;
    std::string lower = toLowerAscii(utf8Url);
    if (lower.rfind("http://", 0) != 0 && lower.rfind("https://", 0) != 0 && lower.rfind("//", 0) != 0) {
        return false;
    }

    std::string host = extractHost(lower);
    if (host.empty()) return false;
    if (!firstPartyUrl.empty()) {
        std::string fpHost = extractHost(toLowerAscii(firstPartyUrl));
        if (!fpHost.empty() && hostInSet(fpHost, m_pausedFirstPartyHosts)) return false;
    }
    if (hostInSet(host, m_exceptionDomains)) return false;

    if (hostInSet(host, m_adDomains)) return true;
    if (m_blockTrackers && hostInSet(host, m_trackerDomains)) return true;

    for (const auto& pat : m_urlSubstrings) {
        if (lower.find(pat) != std::string::npos) return true;
    }

    // In aggressive mode, block third-party requests to suspicious "/ads" or "tracker." subdomains
    if (m_aggressive && !firstPartyUrl.empty()) {
        std::string fpHost = extractHost(toLowerAscii(firstPartyUrl));
        if (!fpHost.empty() && host != fpHost) {
            if (host.rfind("ads.", 0) == 0 || host.rfind("ad.", 0) == 0 ||
                host.rfind("tracker.", 0) == 0 || host.rfind("metrics.", 0) == 0 ||
                host.rfind("telemetry.", 0) == 0 || host.rfind("pixel.", 0) == 0) {
                return true;
            }
        }
    }
    return false;
}

std::string AdblockEngine::sanitizeNavigationUrl(const std::string& utf8Url, const BrowserSettings& settings) const {
    std::string out = utf8Url;
    if (out.empty()) return out;

    // 1. LibreWolf / Brave HTTPS-Only upgrade
    if (settings.httpsOnlyMode) {
        std::string lower = toLowerAscii(out);
        if (lower.rfind("http://", 0) == 0) {
            std::string host = extractHost(lower);
            bool isLocal = (host == "localhost" || host.rfind("127.", 0) == 0 || host == "[::1]" || host.ends_with(".local"));
            if (!isLocal && !host.empty()) {
                out = "https://" + out.substr(7);
            }
        }
    }

    // 2. Strip tracking query parameters (utm_*, fbclid, gclid, etc.)
    if (settings.stripTrackingParams) {
        size_t qPos = out.find('?');
        if (qPos != std::string::npos) {
            size_t fragPos = out.find('#', qPos);
            std::string base = out.substr(0, qPos);
            std::string query = (fragPos == std::string::npos)
                ? out.substr(qPos + 1)
                : out.substr(qPos + 1, fragPos - qPos - 1);
            std::string frag = (fragPos == std::string::npos) ? "" : out.substr(fragPos);

            std::vector<std::string> kept;
            std::istringstream qs(query);
            std::string pair;
            while (std::getline(qs, pair, '&')) {
                if (pair.empty()) continue;
                size_t eq = pair.find('=');
                std::string key = toLowerAscii(eq == std::string::npos ? pair : pair.substr(0, eq));
                bool isTracking = false;
                if (key.rfind("utm_", 0) == 0) {
                    isTracking = true;
                } else {
                    for (const char* tp : kTrackingQueryParams) {
                        if (key == tp) {
                            isTracking = true;
                            break;
                        }
                    }
                }
                if (!isTracking) kept.push_back(std::move(pair));
            }
            if (kept.empty()) {
                out = base + frag;
            } else {
                std::string newQ;
                for (size_t i = 0; i < kept.size(); ++i) {
                    if (i > 0) newQ.push_back('&');
                    newQ += kept[i];
                }
                out = base + "?" + newQ + frag;
            }
        }
    }

    return out;
}

std::string AdblockEngine::buildDocumentStartScript(const BrowserSettings& settings) const {
    std::ostringstream js;

    // Build JS domain arrays
    auto emitSetArray = [&](const std::unordered_set<std::string>& set) {
        js << '[';
        bool first = true;
        for (const auto& item : set) {
            if (!first) js << ',';
            first = false;
            escapeJsString(js, item);
        }
        js << ']';
    };

    js << R"JS(
(function() {
  if (window.__lynxionShieldsInit) return;
  window.__lynxionShieldsInit = true;
  if (location.protocol === 'lynxion:' || location.protocol === 'about:' || location.protocol === 'data:') {
    if (document.documentElement && document.documentElement.dataset && document.documentElement.dataset.lynxionInternal === '1') return;
  }

  const ADBLOCK_ENABLED = )JS" << (m_enabled ? "true" : "false") << R"JS(;
  const COSMETIC_ENABLED = )JS" << ((m_enabled && settings.cosmeticFiltering) ? "true" : "false") << R"JS(;
  const DEFEUSE_ANTI_ADBLOCK = )JS" << ((m_enabled && settings.antiAdblockDefusal) ? "true" : "false") << R"JS(;
  const TRACKERS_ENABLED = )JS" << ((m_enabled && settings.trackerAndCnameBlocking) ? "true" : "false") << R"JS(;
  const AGGRESSIVE = )JS" << ((m_enabled && m_aggressive) ? "true" : "false") << R"JS(;
  const RFP_ENABLED = )JS" << (settings.resistFingerprinting ? "true" : "false") << R"JS(;
  const DNT_ENABLED = )JS" << (settings.doNotTrack ? "true" : "false") << R"JS(;
  const STRIP_PARAMS = )JS" << (settings.stripTrackingParams ? "true" : "false") << R"JS(;
  const BLOCK_WEBRTC = )JS" << (settings.blockWebRTCLeak ? "true" : "false") << R"JS(;
  const SPOOF_TIMEZONE = )JS" << (settings.spoofTimezoneUtc ? "true" : "false") << R"JS(;
  const BLOCK_SENSORS = )JS" << (settings.blockBatteryAndSensors ? "true" : "false") << R"JS(;
  const REFERRER_TRIMMING = )JS" << (settings.referrerTrimming ? "true" : "false") << R"JS(;
  const BLOCK_PING_BEACON = )JS" << (settings.blockPingAndBeacon ? "true" : "false") << R"JS(;
  const REDUCE_MOTION = )JS" << (settings.reduceMotion ? "true" : "false") << R"JS(;
  const HIGH_CONTRAST = )JS" << (settings.highContrastWeb ? "true" : "false") << R"JS(;
  const SMOOTH_SCROLL = )JS" << (settings.smoothScrolling ? "true" : "false") << R"JS(;
  const LIGHT_UI = )JS" << (settings.lightUi ? "true" : "false") << R"JS(;
  const WEB_EXTENSIONS = )JS" << (settings.webExtensionsPerf ? "true" : "false") << R"JS(;

  // 0a. Honest WebKit WinCairo codec capability reporting so multi-source players pick H.264/AAC MP4 over unplayable WebM/HLS
  try {
    if (typeof HTMLMediaElement !== 'undefined' && HTMLMediaElement.prototype && HTMLMediaElement.prototype.canPlayType) {
      const origCanPlayType = HTMLMediaElement.prototype.canPlayType;
      HTMLMediaElement.prototype.canPlayType = function(type) {
        try {
          const t = String(type || '').toLowerCase();
          if (t.includes('webm') || t.includes('vp8') || t.includes('vp9') || t.includes('vp09') ||
              t.includes('av01') || t.includes('av1') || t.includes('opus') || t.includes('vorbis') ||
              t.includes('theora') || t.includes('mpegurl')) {
            return '';
          }
        } catch (_) {}
        return origCanPlayType.apply(this, arguments);
      };
    }
  } catch (_) {}
  const PAUSED_SITE_HOSTS = )JS";
    emitSetArray(m_pausedFirstPartyHosts);
    js << R"JS(;

  // 0. WebRTC IP Leak protection (LibreWolf)
  if (BLOCK_WEBRTC && typeof RTCPeerConnection !== 'undefined') {
    try {
      const origRTC = window.RTCPeerConnection;
      window.RTCPeerConnection = function(cfg) {
        if (cfg && Array.isArray(cfg.iceServers)) {
          cfg = Object.assign({}, cfg, { iceTransportPolicy: 'relay' });
        }
        return new origRTC(cfg);
      };
      window.RTCPeerConnection.prototype = origRTC.prototype;
    } catch (_) {}
  }

  // 1. LibreWolf / Brave privacy & anti-fingerprinting shields
  if (RFP_ENABLED || DNT_ENABLED) {
    try {
      Object.defineProperty(Navigator.prototype, 'globalPrivacyControl', { get: () => true, configurable: true });
      Object.defineProperty(Navigator.prototype, 'doNotTrack', { get: () => '1', configurable: true });
    } catch (_) {}
  }

  if (RFP_ENABLED || BLOCK_SENSORS) {
    try {
      if ('getBattery' in Navigator.prototype) {
        Navigator.prototype.getBattery = () => Promise.resolve({
          charging: true, chargingTime: 0, dischargingTime: Infinity, level: 1.0,
          addEventListener: function(){}, removeEventListener: function(){}
        });
      }
      if (BLOCK_SENSORS) {
        if ('getGamepads' in Navigator.prototype) {
          Navigator.prototype.getGamepads = () => [];
        }
        const origWinAdd = window.addEventListener;
        window.addEventListener = function(type, listener, opts) {
          if (type === 'deviceorientation' || type === 'devicemotion' || type === 'deviceorientationabsolute') return;
          return origWinAdd.apply(this, arguments);
        };
      }
    } catch (_) {}
  }

  if (SPOOF_TIMEZONE) {
    try {
      Date.prototype.getTimezoneOffset = () => 0;
      const origResolved = Intl.DateTimeFormat.prototype.resolvedOptions;
      Intl.DateTimeFormat.prototype.resolvedOptions = function() {
        const res = origResolved.apply(this, arguments);
        if (res && typeof res === 'object') res.timeZone = 'UTC';
        return res;
      };
    } catch (_) {}
  }

  if (REFERRER_TRIMMING) {
    try {
      const injectRefMeta = () => {
        if (!document.head) return;
        let m = document.querySelector('meta[name="referrer"]');
        if (!m) {
          m = document.createElement('meta');
          m.name = 'referrer';
          document.head.prepend(m);
        }
        m.content = RFP_ENABLED ? 'no-referrer' : 'strict-origin-when-cross-origin';
      };
      if (document.head) injectRefMeta();
      else document.addEventListener('DOMContentLoaded', injectRefMeta, { once: true });
    } catch (_) {}
  }

  if (BLOCK_PING_BEACON) {
    try {
      if (typeof Navigator !== 'undefined' && Navigator.prototype.sendBeacon) {
        Navigator.prototype.sendBeacon = () => true;
      }
    } catch (_) {}
  }
  // Hyperlink auditing (<a ping>) removal only if shields don't already wrap setAttribute
  if (BLOCK_PING_BEACON && !ADBLOCK_ENABLED) {
    try {
      const origSetAttr = Element.prototype.setAttribute;
      Element.prototype.setAttribute = function(name, value) {
        if (String(name).toLowerCase() === 'ping' && this.tagName === 'A') return;
        return origSetAttr.apply(this, arguments);
      };
    } catch (_) {}
  }
  if (BLOCK_PING_BEACON) {
    try {
      document.addEventListener('click', (e) => {
        const a = e.target && e.target.closest ? e.target.closest('a[ping]') : null;
        if (a) a.removeAttribute('ping');
      }, true);
    } catch (_) {}
  }

  if (REDUCE_MOTION || HIGH_CONTRAST || SMOOTH_SCROLL || !LIGHT_UI) {
    try {
      const injectA11yCss = () => {
        const parent = document.head || document.documentElement;
        if (!parent || document.getElementById('__lynxion_a11y')) return;
        const st = document.createElement('style');
        st.id = '__lynxion_a11y';
        let css = '';
        if (SMOOTH_SCROLL && !REDUCE_MOTION) {
          css += 'html { scroll-behavior: smooth; }\n';
        }
        if (!LIGHT_UI) {
          css += 'html { color-scheme: dark; }\n';
          css += 'html, body, ytd-app { scrollbar-color: #3f3f46 #121214; }\n';
          css += '::-webkit-scrollbar { width: 10px !important; height: 10px !important; background: #121214 !important; }\n';
          css += '::-webkit-scrollbar-track { background: #121214 !important; }\n';
          css += '::-webkit-scrollbar-thumb { background: #3f3f46 !important; border-radius: 6px !important; border: 2px solid #121214 !important; }\n';
          css += '::-webkit-scrollbar-thumb:hover { background: #52525b !important; }\n';
          css += '::-webkit-scrollbar-corner { background: #121214 !important; }\n';
        } else {
          css += '@media (prefers-color-scheme: dark) { ::-webkit-scrollbar { width: 10px; height: 10px; background: #18181b; } ::-webkit-scrollbar-thumb { background: #3f3f46; border-radius: 6px; border: 2px solid #18181b; } ::-webkit-scrollbar-thumb:hover { background: #52525b; } ::-webkit-scrollbar-corner { background: #18181b; } }\n';
        }
        if (REDUCE_MOTION) {
          css += '*, *::before, *::after { animation-duration: 0.001ms !important; animation-iteration-count: 1 !important; transition-duration: 0.001ms !important; scroll-behavior: auto !important; }\n';
        }
        if (HIGH_CONTRAST) {
          css += 'html { filter: contrast(1.18) !important; }\n';
        }
        st.textContent = css;
        parent.appendChild(st);
      };
      if (document.head || document.documentElement) injectA11yCss();
      else document.addEventListener('DOMContentLoaded', injectA11yCss, { once: true });
    } catch (_) {}
  }

  // Ruffle (Flash) embed/object support under Web Extensions experiment
  if (WEB_EXTENSIONS) {
    try {
      const initRuffle = () => {
        const hasFlash = document.querySelector('object[type*="shockwave-flash"], embed[src$=".swf"], embed[type*="shockwave-flash"]');
        if (hasFlash && !window.RufflePlayer && !document.getElementById('__lynxion_ruffle')) {
          const sc = document.createElement('script');
          sc.id = '__lynxion_ruffle';
          sc.src = 'https://unpkg.com/@ruffle-rs/ruffle';
          sc.async = true;
          (document.head || document.documentElement).appendChild(sc);
        }
      };
      document.addEventListener('DOMContentLoaded', initRuffle, { once: true });
    } catch (_) {}
  }

  if (RFP_ENABLED) {
    try {
      Object.defineProperty(Navigator.prototype, 'hardwareConcurrency', { get: () => 4, configurable: true });
      if ('deviceMemory' in Navigator.prototype) {
        Object.defineProperty(Navigator.prototype, 'deviceMemory', { get: () => 8, configurable: true });
      }
      // Subtle canvas fingerprinting resistance (deterministic least-significant-bit jitter)
      const origToDataURL = HTMLCanvasElement.prototype.toDataURL;
      HTMLCanvasElement.prototype.toDataURL = function() {
        try {
          if (this.width > 0 && this.height > 0 && this.width <= 512 && this.height <= 512) {
            const ctx = this.getContext('2d');
            if (ctx) {
              const img = ctx.getImageData(0, 0, 1, 1);
              img.data[0] = img.data[0] ^ 1;
              ctx.putImageData(img, 0, 0);
            }
          }
        } catch (_) {}
        return origToDataURL.apply(this, arguments);
      };
      // Mask WebGL debug renderer string
      if (typeof WebGLRenderingContext !== 'undefined') {
        const origGetParam = WebGLRenderingContext.prototype.getParameter;
        WebGLRenderingContext.prototype.getParameter = function(p) {
          if (p === 37445) return 'Nebulynx Graphics';
          if (p === 37446) return 'Lynxion Shielded GPU';
          return origGetParam.apply(this, arguments);
        };
      }
    } catch (_) {}
  }

  // Strip tracking params from location bar history cleanly
  if (STRIP_PARAMS && (location.protocol === 'http:' || location.protocol === 'https:')) {
    try {
      const u = new URL(location.href);
      const trackKeys = ['fbclid','gclid','gclsrc','dclid','wbraid','gbraid','yclid','msclkid','mc_cid','mc_eid','igshid','_hsenc','_hsmi','mkt_tok'];
      let changed = false;
      for (const k of Array.from(u.searchParams.keys())) {
        if (k.startsWith('utm_') || trackKeys.includes(k.toLowerCase())) {
          u.searchParams.delete(k);
          changed = true;
        }
      }
      if (changed && history.replaceState) {
        history.replaceState(history.state, '', u.toString());
      }
    } catch (_) {}
  }

  if (!ADBLOCK_ENABLED) return;
  try {
    const curPageHost = (location.hostname || '').toLowerCase();
    for (let i = 0; i < PAUSED_SITE_HOSTS.length; i++) {
      const ph = PAUSED_SITE_HOSTS[i];
      if (curPageHost === ph || curPageHost.endsWith('.' + ph)) return;
    }
  } catch (_) {}

  const AD_DOMAINS = )JS";
    emitSetArray(m_adDomains);
    js << ";\n  const TRACKER_DOMAINS = ";
    emitSetArray(m_trackerDomains);
    js << ";\n  const EXCEPTION_DOMAINS = ";
    emitSetArray(m_exceptionDomains);
    js << ";\n  const URL_PATTERNS = [";
    for (size_t i = 0; i < m_urlSubstrings.size(); ++i) {
        if (i > 0) js << ',';
        escapeJsString(js, m_urlSubstrings[i]);
    }
    js << "];\n  const EXTRA_COSMETIC = [";
    for (size_t i = 0; i < m_customCosmeticSelectors.size(); ++i) {
        if (i > 0) js << ',';
        escapeJsString(js, m_customCosmeticSelectors[i]);
    }
    js << "];\n  const DOMAIN_COSMETIC = {";
    bool firstDom = true;
    for (const auto& [dom, sels] : m_domainCosmeticSelectors) {
        if (!firstDom) js << ',';
        firstDom = false;
        escapeJsString(js, dom);
        js << ":[";
        for (size_t i = 0; i < sels.size(); ++i) {
            if (i > 0) js << ',';
            escapeJsString(js, sels[i]);
        }
        js << ']';
    }
    js << R"JS(};

  function reportBlocked(url, kind) {
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
        window.webkit.messageHandlers.lynxion.postMessage({ type: 'adblockHit', url: String(url || ''), kind: kind || 'net' });
      }
    } catch (_) {}
  }

  function hostMatchesList(host, list) {
    for (let i = 0; i < list.length; i++) {
      const d = list[i];
      if (host === d || host.endsWith('.' + d)) return true;
    }
    return false;
  }

  function isBlockedUrl(raw) {
    if (!raw || typeof raw !== 'string') return false;
    let urlStr = raw.trim();
    if (urlStr.startsWith('//')) urlStr = 'https:' + urlStr;
    try {
      const u = new URL(urlStr, location.href);
      if (u.protocol !== 'http:' && u.protocol !== 'https:') return false;
      const host = u.hostname.toLowerCase();
      if (hostMatchesList(host, EXCEPTION_DOMAINS)) return false;
      if (hostMatchesList(host, AD_DOMAINS)) return true;
      if (TRACKERS_ENABLED && hostMatchesList(host, TRACKER_DOMAINS)) return true;
      const lower = u.href.toLowerCase();
      for (let i = 0; i < URL_PATTERNS.length; i++) {
        if (lower.includes(URL_PATTERNS[i])) return true;
      }
      if (AGGRESSIVE && host !== location.hostname.toLowerCase()) {
        if (/^(ads?|tracker|metrics|telemetry|pixel)\./i.test(host)) return true;
      }
    } catch (_) {}
    return false;
  }

  // 2. Brave / uBlock / Opera cosmetic hiding CSS
  const CSS_ID = '__lynxion_adblock_css';
  const BUILTIN_COSMETIC = `
    .adsbygoogle, ins.adsbygoogle, [id^="google_ads_"], [id^="div-gpt-ad"],
    .ad-banner, .ad-container, .ad-wrapper, .ad-slot, .ad-box, .ad-unit,
    .sponsored-post, .sponsored-content, .sponsored-card, .promoted-post,
    .taboola-widget, #taboola-below-article-thumbnails, .OUTBRAIN, [data-widget-id*="taboola"],
    [data-ad-slot], [data-ad-unit], [data-testid="ad-unit"], [data-native-ad],
    iframe[src*="doubleclick.net"], iframe[src*="googlesyndication.com"],
    iframe[src*="adnxs.com"], iframe[src*="taboola.com"], iframe[src*="outbrain.com"],
    iframe[src*="amazon-adsystem.com"], iframe[src*="criteo.com"],
    a[href*="/aclk?"], a[href*="doubleclick.net/pcs/click"] {
      display: none !important;
      visibility: hidden !important;
      height: 0 !important;
      min-height: 0 !important;
      max-height: 0 !important;
      overflow: hidden !important;
      pointer-events: none !important;
    }
  `;

  function buildCosmeticCss() {
    let css = BUILTIN_COSMETIC;
    if (AGGRESSIVE) {
      css += `
        [aria-label="Advertisement"], [aria-label="Sponsored"], [class*="cookie-banner"],
        [id*="cookie-consent"], .ad-overlay, .interstitial-ad {
          display: none !important;
        }
      `;
    }
    const extra = EXTRA_COSMETIC.slice();
    const curHost = (location.hostname || '').toLowerCase();
    for (const dom in DOMAIN_COSMETIC) {
      if (curHost === dom || curHost.endsWith('.' + dom)) {
        for (const s of DOMAIN_COSMETIC[dom]) extra.push(s);
      }
    }
    if (extra.length > 0) {
      css += '\n' + extra.join(',\n') + ' { display: none !important; }\n';
    }
    return css;
  }

  function injectCosmeticCss() {
    if (!COSMETIC_ENABLED || !document.documentElement) return;
    if (document.documentElement.dataset && document.documentElement.dataset.lynxionInternal === '1') return;
    if (!document.getElementById(CSS_ID)) {
      const style = document.createElement('style');
      style.id = CSS_ID;
      style.textContent = buildCosmeticCss();
      (document.head || document.documentElement).appendChild(style);
    }
  }

  if (COSMETIC_ENABLED) {
    injectCosmeticCss();
    if (document.readyState === 'loading') {
      document.addEventListener('DOMContentLoaded', injectCosmeticCss, { once: true });
    }
  }

  // 3. uBlock / Brave Anti-Adblock Scriptlet Defusal
  if (DEFEUSE_ANTI_ADBLOCK) {
    try {
      window.canRunAds = true;
      window.isAdBlockActive = false;
      window.adBlockDetected = false;
      if (!window.adsbygoogle) {
        window.adsbygoogle = { loaded: true, push: function() {} };
      }
      window.__lynxionAdBaitDefused = true;
    } catch (_) {}
  }

  // 4. Network request interception (fetch / XHR / sendBeacon / DOM attributes)
  const origFetch = window.fetch;
  if (origFetch) {
    window.fetch = function(input) {
      const u = (typeof input === 'string') ? input : (input && input.url);
      if (isBlockedUrl(u)) {
        reportBlocked(u, 'fetch');
        return Promise.reject(new TypeError('Blocked by Lynxion Shields'));
      }
      return origFetch.apply(this, arguments);
    };
  }

  const origXhrOpen = XMLHttpRequest.prototype.open;
  XMLHttpRequest.prototype.open = function(method, url) {
    if (isBlockedUrl(url)) {
      this.__lynxionBlocked = true;
      reportBlocked(url, 'xhr');
      return;
    }
    this.__lynxionBlocked = false;
    return origXhrOpen.apply(this, arguments);
  };
  const origXhrSend = XMLHttpRequest.prototype.send;
  XMLHttpRequest.prototype.send = function() {
    if (this.__lynxionBlocked) {
      try { Object.defineProperty(this, 'status', { value: 0, configurable: true }); } catch (_) {}
      setTimeout(() => { this.dispatchEvent(new Event('error')); }, 0);
      return;
    }
    return origXhrSend.apply(this, arguments);
  };

  if (navigator.sendBeacon) {
    const origBeacon = navigator.sendBeacon.bind(navigator);
    navigator.sendBeacon = function(url, data) {
      if (isBlockedUrl(url)) {
        reportBlocked(url, 'beacon');
        return true;
      }
      return origBeacon(url, data);
    };
  }

  function guardSrc(proto) {
    if (!proto) return;
    const desc = Object.getOwnPropertyDescriptor(proto, 'src');
    if (desc && desc.set) {
      Object.defineProperty(proto, 'src', {
        get: desc.get,
        set: function(val) {
          if (val && isBlockedUrl(val)) {
            reportBlocked(val, 'dom');
            try { this.style.display = 'none'; } catch (_) {}
            return;
          }
          desc.set.call(this, val);
        },
        configurable: true, enumerable: true
      });
    }
  }
  guardSrc(HTMLScriptElement.prototype);
  guardSrc(HTMLIFrameElement.prototype);
  guardSrc(HTMLImageElement.prototype);

  const origSetAttrSrc = Element.prototype.setAttribute;
  Element.prototype.setAttribute = function(name, val) {
    if (typeof name === 'string') {
      const ln = name.toLowerCase();
      if (ln === 'ping' && BLOCK_PING_BEACON && this.tagName === 'A') return;
      if (ln === 'src' && val && (this.tagName === 'SCRIPT' || this.tagName === 'IFRAME' || this.tagName === 'IMG') && isBlockedUrl(val)) {
        reportBlocked(val, 'attr');
        return;
      }
    }
    return origSetAttrSrc.apply(this, arguments);
  };

  if (document.documentElement) {
    let cssEnsured = false;
    const obs = new MutationObserver((mutations) => {
      if (COSMETIC_ENABLED && !cssEnsured) {
        if (!document.getElementById(CSS_ID)) injectCosmeticCss();
        cssEnsured = true;
      }
      for (const m of mutations) {
        for (const node of m.addedNodes) {
          if (node.nodeType !== 1) continue;
          const tn = node.tagName;
          if (tn !== 'SCRIPT' && tn !== 'IFRAME' && tn !== 'IMG') continue;
          const src = node.getAttribute('src');
          if (src && isBlockedUrl(src)) {
            reportBlocked(src, 'mutation');
            node.remove();
          }
        }
      }
    });
    obs.observe(document.documentElement, { childList: true, subtree: true });
  }
  // Track right-clicked image / link + open unified Lynxion context menu on WebKit & Chromium
  document.addEventListener('contextmenu', function(e) {
    try {
      const img = e.target && e.target.closest ? e.target.closest('img') : null;
      const link = e.target && e.target.closest ? e.target.closest('a') : null;
      const imgUrl = (img && img.currentSrc) ? img.currentSrc : ((img && img.src) ? img.src : '');
      const linkUrl = (link && link.href) ? link.href : '';
      const sel = (window.getSelection && window.getSelection().toString()) ? window.getSelection().toString() : '';
      window.__lynxionLastImgUrl = imgUrl;
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
        e.preventDefault();
        window.webkit.messageHandlers.lynxion.postMessage({
          type: 'openWebContextMenu',
          x: e.clientX || 0,
          y: e.clientY || 0,
          imgUrl,
          linkUrl,
          selection: sel
        });
      }
    } catch (_) {}
  }, true);

  document.addEventListener('submit', function(e) {
    try {
      const form = e.target;
      if (!form || !form.querySelector) return;
      const pw = form.querySelector('input[type="password"]');
      if (pw && pw.value && window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
        const userEl = form.querySelector('input[type="email"], input[name*="user"], input[name*="login"], input[type="text"]');
        window.webkit.messageHandlers.lynxion.postMessage({
          type: 'capturePassword',
          origin: location.origin,
          username: (userEl && userEl.value) ? userEl.value : 'account',
          password: pw.value
        });
      }
    } catch (_) {}
  }, true);

  window.__lynxionMediaQuery = function(cmd, argVal) {
    const els = Array.from(document.querySelectorAll('video, audio'));
    const active = els.find(el => !el.paused && !el.ended) || els.find(el => (el.currentTime || 0) > 0) || els[0] || null;
    if (cmd === 'toggle' && active) {
      if (active.paused) active.play().catch(()=>{});
      else active.pause();
    } else if (cmd === 'mute' && active) {
      active.muted = !active.muted;
    } else if (cmd === 'back' && active) {
      active.currentTime = Math.max(0, (active.currentTime || 0) - 10);
    } else if (cmd === 'fwd' && active) {
      active.currentTime = Math.min(active.duration || 1e9, (active.currentTime || 0) + 10);
    } else if (cmd === 'volume' && active && typeof argVal === 'number') {
      active.volume = Math.max(0, Math.min(1, argVal));
    } else if (cmd === 'seekTo' && active && typeof argVal === 'number' && Number.isFinite(active.duration)) {
      active.currentTime = Math.max(0, Math.min(active.duration, argVal));
    }
    const msMeta = (navigator.mediaSession && navigator.mediaSession.metadata) ? navigator.mediaSession.metadata : null;
    const msTitle = (msMeta && msMeta.title) ? (msMeta.artist ? (msMeta.title + ' — ' + msMeta.artist) : msMeta.title) : '';
    const videoEl = els.find(el => el.tagName === 'VIDEO') || active;
    const videoSrc = (videoEl && (videoEl.currentSrc || videoEl.src)) ? (videoEl.currentSrc || videoEl.src) : '';
    return JSON.stringify({
      hasMedia: !!active,
      playing: active ? (!active.paused && !active.ended) : false,
      muted: active ? !!active.muted : false,
      volume: active ? (typeof active.volume === 'number' ? active.volume : 1) : 1,
      currentTime: active ? (active.currentTime || 0) : 0,
      duration: (active && Number.isFinite(active.duration)) ? active.duration : 0,
      title: msTitle || document.title || location.hostname || 'Web Media',
      host: location.hostname || '',
      videoSrc: videoSrc,
      mediaCount: els.length
    });
  };

  window.__lynxionExtractMediaList = function() {
    const items = [];
    const seen = new Set();
    function pushItem(label, url, quality, kind) {
      if (!url || typeof url !== 'string') return;
      if (url.startsWith('blob:') && items.some(x => x.kind === 'ytdlp')) return;
      const key = quality + '|' + url;
      if (seen.has(key)) return;
      seen.add(key);
      items.push({ label: label, url: url, quality: quality || 'Auto', kind: kind || 'direct' });
    }
    const pageUrl = location.href;
    const host = (location.hostname || '').toLowerCase();
    // 1. Collect active <video> and <audio> elements + nested <source> tags
    document.querySelectorAll('video, audio').forEach((el, idx) => {
      const isVid = el.tagName === 'VIDEO';
      const w = el.videoWidth || 0;
      const h = el.videoHeight || 0;
      const q = isVid ? (h > 0 ? (h + 'p') : 'Video') : 'Audio';
      const cur = el.currentSrc || el.src || '';
      if (cur && !cur.startsWith('blob:')) {
        pushItem((isVid ? 'Playing Video #' : 'Playing Audio #') + (idx + 1) + ' (' + q + ')', cur, q, isVid ? 'video' : 'audio');
      }
      el.querySelectorAll('source').forEach((s) => {
        if (s.src && !s.src.startsWith('blob:')) {
          const sq = s.getAttribute('label') || s.getAttribute('res') || s.type || q;
          pushItem((isVid ? 'Stream ' : 'Audio ') + sq, s.src, String(sq), isVid ? 'video' : 'audio');
        }
      });
    });
    // 2. Scan recent media resource URLs loaded by page
    try {
      performance.getEntriesByType('resource').forEach((e) => {
        const u = e.name || '';
        if (/\.(mp4|m4v|webm|m3u8|mp3|m4a|ogg|aac)(\?|#|$)/i.test(u) && !u.includes('init.mp4')) {
          const extMatch = u.match(/\.([a-z0-9]{3,4})(?:\?|#|$)/i);
          const ext = extMatch ? extMatch[1].toUpperCase() : 'MEDIA';
          pushItem('Detected ' + ext + ' stream', u, ext, 'resource');
        }
      });
    } catch (_) {}
    // 3. Always provide yt-dlp / multi-quality page extraction options for video sites or playing pages
    if (/youtube\.com|youtu\.be|twitch\.tv|vimeo\.com|tiktok\.com|reddit\.com|x\.com|twitter\.com/i.test(host) ||
        document.querySelector('video, audio')) {
      pushItem('Best Video + Audio (1080p MP4 via yt-dlp)', pageUrl, '1080p', 'ytdlp-1080');
      pushItem('Balanced HD (720p MP4 via yt-dlp)', pageUrl, '720p', 'ytdlp-720');
      pushItem('Data Saver (480p MP4 via yt-dlp)', pageUrl, '480p', 'ytdlp-480');
      pushItem('Audio Only (M4A/MP3 via yt-dlp)', pageUrl, 'Audio', 'ytdlp-audio');
    }
    return JSON.stringify({
      pageTitle: document.title || location.hostname || 'Page Media',
      pageUrl: pageUrl,
      options: items.slice(0, 12)
    });
  };
})();
)JS";

    return js.str();
}

const char* pageUtilitiesScriptSource() {
    return R"JS(
(function() {
  if (window.__lynxionPageUtilsInit) return;
  window.__lynxionPageUtilsInit = true;

  // Firefox-style Reader View toggle
  window.__lynxionToggleReaderView = function() {
    const existing = document.getElementById('__lynxion_reader_overlay');
    if (existing) {
      existing.remove();
      document.documentElement.style.overflow = '';
      return false;
    }
    const isDark = window.matchMedia && window.matchMedia('(prefers-color-scheme: dark)').matches;
    const candidate = document.querySelector('article, main, [role="main"], .post-content, .article-body') || document.body;
    const title = document.title || location.hostname || 'Reader View';
    const blocks = [];
    if (candidate) {
      const els = candidate.querySelectorAll('h1, h2, h3, p, blockquote, pre, ul, ol');
      for (const el of els) {
        if (el.closest('nav, header, footer, aside, [role="navigation"]')) continue;
        const txt = (el.innerText || '').trim();
        if (txt.length < 18 && !/^H[1-3]$/.test(el.tagName)) continue;
        blocks.push('<' + el.tagName.toLowerCase() + '>' + el.innerHTML + '</' + el.tagName.toLowerCase() + '>');
      }
    }
    if (blocks.length === 0 && candidate) {
      blocks.push('<p>' + (candidate.innerText || 'No readable article body found.').slice(0, 8000).replace(/</g, '&lt;') + '</p>');
    }

    const overlay = document.createElement('div');
    overlay.id = '__lynxion_reader_overlay';
    overlay.style.cssText = `
      position: fixed; inset: 0; z-index: 2147483646; overflow-y: auto;
      background: ${isDark ? '#18181b' : '#fbfaf7'};
      color: ${isDark ? '#e4e4e7' : '#1f2328'};
      font-family: Georgia, "Times New Roman", serif;
      padding: 48px 24px 96px;
    `;
    overlay.innerHTML = `
      <div style="max-width:700px;margin:0 auto;">
        <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:28px;font-family:'Segoe UI',sans-serif;font-size:12px;opacity:0.75;">
          <span>LYNXION READER VIEW &middot; ${location.hostname}</span>
          <button id="__lynxion_reader_close" style="border:1px solid currentColor;background:transparent;color:inherit;padding:4px 12px;border-radius:999px;cursor:pointer;">Exit Reader</button>
        </div>
        <h1 style="font-size:32px;line-height:1.25;margin-bottom:24px;font-weight:700;">${title.replace(/</g,'&lt;')}</h1>
        <div style="font-size:19px;line-height:1.75;">${blocks.join('')}</div>
      </div>
    `;
    document.body.appendChild(overlay);
    document.documentElement.style.overflow = 'hidden';
    document.getElementById('__lynxion_reader_close').onclick = function() {
      overlay.remove();
      document.documentElement.style.overflow = '';
    };
    return true;
  };

  // Favicon URL Extractor
  window.__lynxionExtractFaviconUrl = function() {
    try {
      if (location.protocol !== 'http:' && location.protocol !== 'https:') return '';
      const links = document.querySelectorAll('link[rel]');
      let best = '';
      for (const el of links) {
        const rel = (el.getAttribute('rel') || '').toLowerCase();
        if (rel === 'icon' || rel === 'shortcut icon' || rel === 'apple-touch-icon' || rel.includes('icon')) {
          const href = el.getAttribute('href');
          if (href) {
            best = new URL(href, location.href).href;
            if (rel === 'icon' || rel === 'shortcut icon') break;
          }
        }
      }
      if (!best) best = location.origin + '/favicon.ico';
      return best;
    } catch (_) {
      return '';
    }
  };
  // Track right-clicked image / link + open unified Lynxion context menu on WebKit & Chromium
  document.addEventListener('contextmenu', function(e) {
    try {
      const img = e.target && e.target.closest ? e.target.closest('img') : null;
      const link = e.target && e.target.closest ? e.target.closest('a') : null;
      const imgUrl = (img && img.currentSrc) ? img.currentSrc : ((img && img.src) ? img.src : '');
      const linkUrl = (link && link.href) ? link.href : '';
      const sel = (window.getSelection && window.getSelection().toString()) ? window.getSelection().toString() : '';
      window.__lynxionLastImgUrl = imgUrl;
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
        e.preventDefault();
        window.webkit.messageHandlers.lynxion.postMessage({
          type: 'openWebContextMenu',
          x: e.clientX || 0,
          y: e.clientY || 0,
          imgUrl,
          linkUrl,
          selection: sel
        });
      }
    } catch (_) {}
  }, true);

  document.addEventListener('submit', function(e) {
    try {
      const form = e.target;
      if (!form || !form.querySelector) return;
      const pw = form.querySelector('input[type="password"]');
      if (pw && pw.value && window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
        const userEl = form.querySelector('input[type="email"], input[name*="user"], input[name*="login"], input[type="text"]');
        window.webkit.messageHandlers.lynxion.postMessage({
          type: 'capturePassword',
          origin: location.origin,
          username: (userEl && userEl.value) ? userEl.value : 'account',
          password: pw.value
        });
      }
    } catch (_) {}
  }, true);

  window.__lynxionMediaQuery = function(cmd, argVal) {
    const els = Array.from(document.querySelectorAll('video, audio'));
    const active = els.find(el => !el.paused && !el.ended) || els.find(el => (el.currentTime || 0) > 0) || els[0] || null;
    if (cmd === 'toggle' && active) {
      if (active.paused) active.play().catch(()=>{});
      else active.pause();
    } else if (cmd === 'mute' && active) {
      active.muted = !active.muted;
    } else if (cmd === 'back' && active) {
      active.currentTime = Math.max(0, (active.currentTime || 0) - 10);
    } else if (cmd === 'fwd' && active) {
      active.currentTime = Math.min(active.duration || 1e9, (active.currentTime || 0) + 10);
    } else if (cmd === 'volume' && active && typeof argVal === 'number') {
      active.volume = Math.max(0, Math.min(1, argVal));
    } else if (cmd === 'seekTo' && active && typeof argVal === 'number' && Number.isFinite(active.duration)) {
      active.currentTime = Math.max(0, Math.min(active.duration, argVal));
    }
    const msMeta = (navigator.mediaSession && navigator.mediaSession.metadata) ? navigator.mediaSession.metadata : null;
    const msTitle = (msMeta && msMeta.title) ? (msMeta.artist ? (msMeta.title + ' — ' + msMeta.artist) : msMeta.title) : '';
    const videoEl = els.find(el => el.tagName === 'VIDEO') || active;
    const videoSrc = (videoEl && (videoEl.currentSrc || videoEl.src)) ? (videoEl.currentSrc || videoEl.src) : '';
    return JSON.stringify({
      hasMedia: !!active,
      playing: active ? (!active.paused && !active.ended) : false,
      muted: active ? !!active.muted : false,
      volume: active ? (typeof active.volume === 'number' ? active.volume : 1) : 1,
      currentTime: active ? (active.currentTime || 0) : 0,
      duration: (active && Number.isFinite(active.duration)) ? active.duration : 0,
      title: msTitle || document.title || location.hostname || 'Web Media',
      host: location.hostname || '',
      videoSrc: videoSrc,
      mediaCount: els.length
    });
  };

  window.__lynxionExtractMediaList = function() {
    const items = [];
    const seen = new Set();
    function pushItem(label, url, quality, kind) {
      if (!url || typeof url !== 'string') return;
      if (url.startsWith('blob:') && items.some(x => x.kind === 'ytdlp')) return;
      const key = quality + '|' + url;
      if (seen.has(key)) return;
      seen.add(key);
      items.push({ label: label, url: url, quality: quality || 'Auto', kind: kind || 'direct' });
    }
    const pageUrl = location.href;
    const host = (location.hostname || '').toLowerCase();
    // 1. Collect active <video> and <audio> elements + nested <source> tags
    document.querySelectorAll('video, audio').forEach((el, idx) => {
      const isVid = el.tagName === 'VIDEO';
      const w = el.videoWidth || 0;
      const h = el.videoHeight || 0;
      const q = isVid ? (h > 0 ? (h + 'p') : 'Video') : 'Audio';
      const cur = el.currentSrc || el.src || '';
      if (cur && !cur.startsWith('blob:')) {
        pushItem((isVid ? 'Playing Video #' : 'Playing Audio #') + (idx + 1) + ' (' + q + ')', cur, q, isVid ? 'video' : 'audio');
      }
      el.querySelectorAll('source').forEach((s) => {
        if (s.src && !s.src.startsWith('blob:')) {
          const sq = s.getAttribute('label') || s.getAttribute('res') || s.type || q;
          pushItem((isVid ? 'Stream ' : 'Audio ') + sq, s.src, String(sq), isVid ? 'video' : 'audio');
        }
      });
    });
    // 2. Scan recent media resource URLs loaded by page
    try {
      performance.getEntriesByType('resource').forEach((e) => {
        const u = e.name || '';
        if (/\.(mp4|m4v|webm|m3u8|mp3|m4a|ogg|aac)(\?|#|$)/i.test(u) && !u.includes('init.mp4')) {
          const extMatch = u.match(/\.([a-z0-9]{3,4})(?:\?|#|$)/i);
          const ext = extMatch ? extMatch[1].toUpperCase() : 'MEDIA';
          pushItem('Detected ' + ext + ' stream', u, ext, 'resource');
        }
      });
    } catch (_) {}
    // 3. Always provide yt-dlp / multi-quality page extraction options for video sites or playing pages
    if (/youtube\.com|youtu\.be|twitch\.tv|vimeo\.com|tiktok\.com|reddit\.com|x\.com|twitter\.com/i.test(host) ||
        document.querySelector('video, audio')) {
      pushItem('Best Video + Audio (1080p MP4 via yt-dlp)', pageUrl, '1080p', 'ytdlp-1080');
      pushItem('Balanced HD (720p MP4 via yt-dlp)', pageUrl, '720p', 'ytdlp-720');
      pushItem('Data Saver (480p MP4 via yt-dlp)', pageUrl, '480p', 'ytdlp-480');
      pushItem('Audio Only (M4A/MP3 via yt-dlp)', pageUrl, 'Audio', 'ytdlp-audio');
    }
    return JSON.stringify({
      pageTitle: document.title || location.hostname || 'Page Media',
      pageUrl: pageUrl,
      options: items.slice(0, 12)
    });
  };
})();
)JS";
}

std::string buildVideoPlaybackScript(uint16_t mediaPort) {
    if (mediaPort == 0) return {};
    std::ostringstream js;
    js << R"JS(
(function() {
  if (window.__lynxionVideoBridgeInit) return;
  window.__lynxionVideoBridgeInit = true;
  const MEDIA_BASE = 'http://127.0.0.1:)JS" << mediaPort << R"JS(';

  // Prune unplayable WebM/Ogg/HLS <source> elements when a playable MP4 <source> is present
  function pruneUnplayableSources(el) {
    try {
      if (!el || el.tagName !== 'VIDEO' || (el.dataset && el.dataset.lynxionPruned)) return;
      const sources = Array.from(el.querySelectorAll('source'));
      if (sources.length < 2) return;
      const hasMp4 = sources.some(s => {
        const t = (s.type || '').toLowerCase();
        const u = (s.src || '').toLowerCase();
        return t.includes('mp4') || /\.mp4(\?|#|$)/i.test(u);
      });
      if (!hasMp4) return;
      let removed = false;
      for (const s of sources) {
        const t = (s.type || '').toLowerCase();
        const u = (s.src || '').toLowerCase();
        if (t.includes('webm') || t.includes('ogg') || t.includes('theora') || t.includes('mpegurl') ||
            /\.(webm|ogv|ogg|m3u8)(\?|#|$)/i.test(u)) {
          s.remove();
          removed = true;
        }
      }
      if (removed) {
        el.dataset.lynxionPruned = '1';
        el.load();
      }
    } catch (_) {}
  }
  document.addEventListener('loadstart', function(e) {
    if (e && e.target && e.target.tagName === 'VIDEO') pruneUnplayableSources(e.target);
  }, true);
  document.querySelectorAll('video').forEach(pruneUnplayableSources);

  // Generic HTML5 <video> fallback recovery for non-YouTube sites
  document.addEventListener('error', function(e) {
    try {
      const el = e && e.target;
      if (!el || el.tagName !== 'VIDEO') return;
      if (el.dataset && el.dataset.lynxionRecovered) return;
      const curSrc = el.currentSrc || el.src || '';
      if (!curSrc || curSrc.startsWith(MEDIA_BASE)) return;

      // 1. Prefer sibling MP4 <source> if native failed on WebM/Ogg/HLS
      const sources = Array.from(el.querySelectorAll('source'));
      const mp4Source = sources.find(s => {
        const t = (s.type || '').toLowerCase();
        const u = (s.src || '').toLowerCase();
        return (t.includes('mp4') || /\.mp4(\?|$)/i.test(u)) && s.src !== curSrc;
      });
      if (mp4Source && mp4Source.src) {
        el.dataset.lynxionRecovered = '1';
        el.src = mp4Source.src;
        el.load();
        el.play().catch(() => {});
        return;
      }

      // 2. If direct MP4 URL failed inside MediaFoundation (CORS/Referer/UA/TLS), route via WinHTTP Range proxy
      if (/\.mp4(\?|#|$)/i.test(curSrc) && /^https?:\/\//i.test(curSrc)) {
        el.dataset.lynxionRecovered = '1';
        el.src = MEDIA_BASE + '/proxy?u=' + encodeURIComponent(curSrc);
        el.load();
        el.play().catch(() => {});
      }
    } catch (_) {}
  }, true);

  const host = (location.hostname || '').toLowerCase();
  const isYt = (host === 'www.youtube.com' || host === 'youtube.com' || host === 'm.youtube.com' || host === 'www.youtube-nocookie.com');
  if (!isYt) return;

  function getYouTubeVideoId() {
    try {
      const p = location.pathname || '';
      if (p.startsWith('/watch')) {
        return new URLSearchParams(location.search).get('v') || '';
      }
      if (p.startsWith('/shorts/')) {
        return p.slice(8).split('/')[0] || '';
      }
      if (p.startsWith('/embed/')) {
        return p.slice(7).split('/')[0] || '';
      }
    } catch (_) {}
    return '';
  }

  let currentVid = '';
  let currentQuality = 480;
  let attachTimer = null;

  function cleanupOverlay() {
    document.querySelectorAll('.lynxion-active').forEach(el => el.classList.remove('lynxion-active'));
    const old = document.getElementById('__lynxion_yt_host');
    if (old) {
      const v = old.querySelector('video');
      if (v) { try { v.pause(); v.removeAttribute('src'); v.load(); } catch (_) {} }
      old.remove();
    }
  }

  function findPlayerContainer() {
    return document.getElementById('movie_player') ||
           document.getElementById('shorts-player') ||
           document.querySelector('.html5-video-player');
  }

  function hasWorkingNativePlayer(container) {
    if (!container) return false;
    if (container.querySelector('.ytp-error, .ytp-error-content-wrap-reason')) return false;
    const v = container.querySelector('video:not(#__lynxion_yt_video)');
    return !!(v && v.readyState >= 2 && v.videoWidth > 0 && !v.error);
  }

  function mountPlayer(vid, quality) {
    const container = findPlayerContainer();
    if (!container) return;
    if (hasWorkingNativePlayer(container)) return;

    // Mute/stop dead placeholder YouTube <video> if present
    const deadVid = container.querySelector('video:not(#__lynxion_yt_video)');
    if (deadVid) {
      try { deadVid.pause(); deadVid.muted = true; } catch (_) {}
    }

    let hostDiv = document.getElementById('__lynxion_yt_host');
    if (!hostDiv) {
      hostDiv = document.createElement('div');
      hostDiv.id = '__lynxion_yt_host';
      hostDiv.style.cssText = 'position:absolute;inset:0;width:100%;height:100%;background:#000;z-index:120;display:flex;align-items:center;justify-content:center;overflow:hidden;';
      if (getComputedStyle(container).position === 'static') {
        container.style.position = 'relative';
      }
      if (!document.getElementById('__lynxion_yt_hide_dead')) {
        const st = document.createElement('style');
        st.id = '__lynxion_yt_hide_dead';
        st.textContent = '#movie_player.lynxion-active .ytp-chrome-bottom, #movie_player.lynxion-active .ytp-chrome-top, #movie_player.lynxion-active .ytp-gradient-bottom, #movie_player.lynxion-active .ytp-gradient-top, #movie_player.lynxion-active .ytp-error, #movie_player.lynxion-active .ytp-cued-thumbnail-overlay, #movie_player.lynxion-active .ytp-spinner { display: none !important; opacity: 0 !important; pointer-events: none !important; }';
        (document.head || document.documentElement).appendChild(st);
      }
      container.classList.add('lynxion-active');
      container.appendChild(hostDiv);
    }

    const streamUrl = MEDIA_BASE + '/yt/play?v=' + encodeURIComponent(vid) + '&q=' + quality;
    hostDiv.replaceChildren();

    const video = document.createElement('video');
    video.id = '__lynxion_yt_video';
    video.controls = true;
    video.autoplay = true;
    video.playsInline = true;
    video.preload = 'auto';
    video.style.cssText = 'width:100%;height:100%;max-width:100%;max-height:100%;object-fit:contain;background:#000;outline:none;';
    video.src = streamUrl;

    const statusBadge = document.createElement('div');
    statusBadge.style.cssText = 'position:absolute;top:12px;left:12px;padding:5px 11px;border-radius:999px;background:rgba(15,15,18,0.78);color:#e4e4e7;font:500 12px/1.2 Outfit,Segoe UI,sans-serif;pointer-events:none;border:1px solid rgba(255,255,255,0.12);backdrop-filter:blur(8px);';
    statusBadge.textContent = 'Loading H.264 stream...';

    const qualSelect = document.createElement('select');
    qualSelect.style.cssText = 'position:absolute;top:12px;right:12px;padding:4px 8px;border-radius:8px;background:rgba(15,15,18,0.82);color:#fff;font:500 12px Outfit,Segoe UI,sans-serif;border:1px solid rgba(255,255,255,0.18);cursor:pointer;z-index:2;';
    const defOpt = document.createElement('option');
    defOpt.value = String(quality);
    defOpt.textContent = quality + 'p MP4';
    qualSelect.appendChild(defOpt);
    qualSelect.onchange = function() {
      const nq = parseInt(qualSelect.value, 10) || 480;
      const t = video.currentTime || 0;
      currentQuality = nq;
      video.src = MEDIA_BASE + '/yt/play?v=' + encodeURIComponent(vid) + '&q=' + nq;
      video.addEventListener('loadedmetadata', function restoreT() {
        video.removeEventListener('loadedmetadata', restoreT);
        if (t > 0.5 && Number.isFinite(video.duration)) video.currentTime = Math.min(t, video.duration);
        video.play().catch(() => {});
      });
    };

    video.addEventListener('canplay', () => {
      statusBadge.style.display = 'none';
      video.play().catch(() => {});
    });
    video.addEventListener('playing', () => {
      statusBadge.style.display = 'none';
    });
    video.addEventListener('error', () => {
      statusBadge.style.display = 'block';
      statusBadge.textContent = 'Stream error — retrying lower quality...';
      if (quality > 360) {
        mountPlayer(vid, 360);
      } else {
        statusBadge.textContent = 'Unable to load video stream';
      }
    });

    hostDiv.appendChild(video);
    hostDiv.appendChild(statusBadge);
    hostDiv.appendChild(qualSelect);

    // Fetch available qualities asynchronously
    fetch(MEDIA_BASE + '/yt/meta?v=' + encodeURIComponent(vid))
      .then(r => r.ok ? r.json() : null)
      .then(meta => {
        if (!meta || !meta.ok || !Array.isArray(meta.qualities) || meta.qualities.length === 0) return;
        qualSelect.replaceChildren();
        let bestSel = meta.qualities[0];
        for (const qv of meta.qualities) {
          if (qv <= quality) bestSel = qv;
        }
        for (const qv of meta.qualities) {
          const op = document.createElement('option');
          op.value = String(qv);
          op.textContent = qv + 'p';
          if (qv === bestSel) op.selected = true;
          qualSelect.appendChild(op);
        }
      })
      .catch(() => {});
  }

  function scheduleCheck(immediate) {
    if (attachTimer) { clearTimeout(attachTimer); attachTimer = null; }
    const vid = getYouTubeVideoId();
    if (!vid) {
      currentVid = '';
      cleanupOverlay();
      return;
    }
    const container = findPlayerContainer();
    const hasErr = !!(container && container.querySelector('.ytp-error, .ytp-error-content-wrap-reason'));
    if (vid === currentVid && document.getElementById('__lynxion_yt_video')) return;

    attachTimer = setTimeout(() => {
      const latestVid = getYouTubeVideoId();
      if (!latestVid) return;
      const c = findPlayerContainer();
      if (!c) {
        scheduleCheck(false);
        return;
      }
      if (hasWorkingNativePlayer(c)) return;
      currentVid = latestVid;
      mountPlayer(latestVid, currentQuality);
    }, (immediate || hasErr) ? 80 : 650);
  }

  // Keyboard shortcuts for integrated player
  document.addEventListener('keydown', function(e) {
    const v = document.getElementById('__lynxion_yt_video');
    if (!v) return;
    const active = document.activeElement;
    if (active && (active.tagName === 'INPUT' || active.tagName === 'TEXTAREA' || active.isContentEditable)) return;
    if (e.key === ' ' || e.key.toLowerCase() === 'k') {
      e.preventDefault();
      if (v.paused) v.play().catch(() => {}); else v.pause();
    } else if (e.key.toLowerCase() === 'm') {
      v.muted = !v.muted;
    } else if (e.key.toLowerCase() === 'f') {
      if (document.fullscreenElement) document.exitFullscreen().catch(() => {});
      else (v.requestFullscreen ? v.requestFullscreen() : Promise.resolve()).catch(() => {});
    } else if (e.key === 'ArrowLeft' || e.key.toLowerCase() === 'j') {
      v.currentTime = Math.max(0, v.currentTime - (e.key.toLowerCase() === 'j' ? 10 : 5));
    } else if (e.key === 'ArrowRight' || e.key.toLowerCase() === 'l') {
      v.currentTime = Math.min(v.duration || 1e9, v.currentTime + (e.key.toLowerCase() === 'l' ? 10 : 5));
    }
  }, false);

  window.addEventListener('yt-navigate-finish', () => { currentVid = ''; cleanupOverlay(); scheduleCheck(false); });
  window.addEventListener('popstate', () => { currentVid = ''; cleanupOverlay(); scheduleCheck(false); });
  let lastHref = location.href;
  setInterval(() => {
    if (location.href !== lastHref) {
      lastHref = location.href;
      currentVid = '';
      cleanupOverlay();
      scheduleCheck(false);
    } else if (getYouTubeVideoId() && !document.getElementById('__lynxion_yt_video')) {
      const c = findPlayerContainer();
      if (c && c.querySelector('.ytp-error, .ytp-error-content-wrap-reason')) {
        scheduleCheck(true);
      }
    }
  }, 500);

  scheduleCheck(false);
})();
)JS";
    return js.str();
}

} // namespace lynxion
