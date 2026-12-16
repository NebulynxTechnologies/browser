#include "lynxion_pages.h"
#include "assets.h"
#include "gecko_tab.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <sstream>

namespace lynxion {

namespace {

std::string toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string percentEncodeQuery(const std::string& q) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(q.size() * 2);
    for (unsigned char c : q) {
        if (c == ' ') out.push_back('+');
        else if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out.push_back(static_cast<char>(c));
        else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0xF]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

std::string htmlEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::string sectionFromLynxionUrl(const std::string& normUrl) {
    std::string low = toLowerAscii(normUrl);
    if (low.rfind("lynxion://settings", 0) == 0) {
        size_t hash = low.find('#');
        if (hash != std::string::npos) return low.substr(hash + 1);
        size_t slash = low.find('/', 10);
        if (slash != std::string::npos && slash + 1 < low.size()) return low.substr(slash + 1);
        return "appearance";
    }
    if (low.rfind("lynxion://adblock", 0) == 0 || low.rfind("lynxion://shields", 0) == 0) return "shields";
    if (low.rfind("lynxion://privacy", 0) == 0) return "privacy";
    if (low.rfind("lynxion://performance", 0) == 0) return "performance";
    if (low.rfind("lynxion://search", 0) == 0) return "search";
    if (low.rfind("lynxion://profiles", 0) == 0) return "profiles";
    if (low.rfind("lynxion://extensions", 0) == 0) return "extensions";
    if (low.rfind("lynxion://bookmarks", 0) == 0) return "bookmarks";
    if (low.rfind("lynxion://history", 0) == 0) return "history";
    if (low.rfind("lynxion://downloads", 0) == 0) return "downloads";
    if (low.rfind("lynxion://languages", 0) == 0) return "languages";
    if (low.rfind("lynxion://accessibility", 0) == 0) return "accessibility";
    if (low.rfind("lynxion://system", 0) == 0) return "system";
    if (low.rfind("lynxion://reset", 0) == 0) return "reset";
    if (low.rfind("lynxion://about", 0) == 0 || low.rfind("lynxion://version", 0) == 0) return "about";
    if (low.rfind("lynxion://experiments", 0) == 0 || low.rfind("lynxion://flags", 0) == 0) return "experiments";
    if (low.rfind("lynxion://appearance", 0) == 0) return "appearance";
    return "appearance";
}

std::string symbolicFaviconHeadHtml() {
    const std::string& symDark = assets().symbolicDarkDataUri();
    const std::string& symLight = assets().symbolicLightDataUri();
    if (symDark.empty() && symLight.empty()) return {};
    std::string fallback = !symDark.empty() ? symDark : symLight;
    std::ostringstream out;
    out << "<link id=\"lynxion-fav\" rel=\"icon\" type=\"image/png\" href=\"" << fallback << "\">\n"
        << "<script>(function(){try{const l=document.getElementById('lynxion-fav');"
        << "const d=" << json::dump(json::Value(symDark), 0) << ";"
        << "const lt=" << json::dump(json::Value(symLight), 0) << ";"
        << "const mq=window.matchMedia('(prefers-color-scheme: dark)');"
        << "const u=()=>{if(l)l.href=mq.matches?(d||lt):(lt||d);};u();"
        << "if(mq.addEventListener)mq.addEventListener('change',u);}catch(_){}})();</script>\n";
    return out.str();
}

std::string buildExperimentsHtml(const BrowserState& state) {
    const auto& s = state.settings();
    json::Value snapshot = state.toStateSnapshotJson();
    std::string jsonBootstrap = json::dump(snapshot, 0);

    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
)HTML" << symbolicFaviconHeadHtml() << R"HTML(<title>Experiments - Lynxion</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  :root {
    --bg: #f5f5f7;
    --card: #ffffff;
    --input: #ececf0;
    --border: rgba(0, 0, 0, 0.08);
    --border-strong: rgba(0, 0, 0, 0.14);
    --text: #1d1d1f;
    --muted: #6e6e73;
    --accent: #007aff;
    --warn-bg: rgba(245, 158, 11, 0.12);
    --warn-border: rgba(245, 158, 11, 0.34);
    --warn-text: #92400e;
    --toggle-off: #d1d1d6;
    --toggle-on: #34c759;
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: #1e1e20;
      --card: #28282b;
      --input: #343438;
      --border: rgba(255, 255, 255, 0.08);
      --border-strong: rgba(255, 255, 255, 0.16);
      --text: #f5f5f7;
      --muted: #98989d;
      --accent: #0a84ff;
      --warn-bg: rgba(245, 158, 11, 0.12);
      --warn-border: rgba(245, 158, 11, 0.32);
      --warn-text: #fbbf24;
      --toggle-off: #48484a;
      --toggle-on: #30d158;
    }
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "Outfit", "Segoe UI", -apple-system, sans-serif;
    background: var(--bg); color: var(--text);
    min-height: 100vh; padding: 28px 24px 48px;
  }
  .wrap { max-width: 820px; margin: 0 auto; }
  .top {
    display: flex; align-items: center; justify-content: space-between;
    gap: 14px; margin-bottom: 18px; flex-wrap: wrap;
  }
  .brand { display: flex; align-items: center; gap: 12px; }
  .brand-mark {
    width: 34px; height: 34px;
    background: transparent; border: none;
    display: flex; align-items: center; justify-content: center; padding: 0;
  }
  .brand-mark img { width: 100%; height: 100%; object-fit: contain; }
  .logo-dark { display: none; }
  .logo-light { display: block; }
  @media (prefers-color-scheme: dark) {
    .logo-dark { display: block; }
    .logo-light { display: none; }
  }
  h1 { font-size: 22px; font-weight: 700; letter-spacing: -0.02em; }
  .sub { font-size: 13px; color: var(--muted); margin-top: 2px; }
  .actions { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; }
  .search {
    width: 240px; padding: 8px 12px; border-radius: 9px;
    border: 1px solid var(--border-strong); background: var(--card);
    color: var(--text); font-family: inherit; font-size: 13px; outline: none;
  }
  .search:focus { border-color: var(--accent); }
  .btn {
    border: 1px solid var(--border-strong); background: var(--card); color: var(--text);
    padding: 7px 15px; border-radius: 999px; font-size: 12.5px; font-weight: 500;
    cursor: pointer; font-family: inherit; transition: transform 0.14s, filter 0.14s;
  }
  .btn:hover { filter: brightness(1.08); }
  .btn:active { transform: scale(0.97); }
  .banner {
    background: var(--warn-bg); border: 1px solid var(--warn-border);
    color: var(--warn-text); border-radius: 11px; padding: 11px 14px;
    font-size: 12.5px; line-height: 1.45; margin-bottom: 18px;
    display: flex; align-items: center; justify-content: space-between; gap: 12px;
  }
  .status-pill {
    font-size: 11.5px; font-weight: 600; padding: 3px 9px; border-radius: 999px;
    background: var(--input); color: var(--muted); white-space: nowrap;
  }
  .status-pill.saved { background: rgba(52, 199, 89, 0.16); color: #34c759; }
  .card {
    background: var(--card); border: 1px solid var(--border);
    border-radius: 13px; overflow: hidden; margin-bottom: 14px;
  }
  .flag-row {
    display: flex; align-items: center; justify-content: space-between;
    gap: 18px; padding: 16px 18px; border-bottom: 1px solid var(--border);
  }
  .flag-row:last-child { border-bottom: none; }
  .flag-title { font-size: 14.5px; font-weight: 600; display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
  .flag-id {
    font-family: Consolas, monospace; font-size: 11.5px;
    padding: 2px 7px; border-radius: 6px; background: var(--input); color: var(--muted);
  }
  .plat-pill {
    font-size: 10.5px; font-weight: 600; padding: 2px 8px; border-radius: 999px;
    letter-spacing: 0.01em;
  }
  .plat-avail { background: rgba(52, 199, 89, 0.14); color: #34c759; }
  .plat-unavail { background: rgba(239, 68, 68, 0.14); color: #f87171; }
  .flag-row.is-unavailable { opacity: 0.62; }
  .flag-row.is-unavailable .switch { pointer-events: none; opacity: 0.45; }
  .flag-desc { font-size: 12.5px; color: var(--muted); margin-top: 4px; line-height: 1.45; }
  select, .dropdown-btn {
    background: var(--input); color: var(--text);
    border: 1px solid var(--border-strong); border-radius: 999px;
    padding: 6px 14px; font-size: 13px; font-family: inherit; outline: none;
  }
  .dropdown-btn {
    display: inline-flex; align-items: center; gap: 10px; cursor: pointer; font-weight: 500;
    transition: transform 0.14s, filter 0.14s;
  }
  .dropdown-btn:hover { filter: brightness(1.08); }
  .dropdown-btn:active { transform: scale(0.97); }
  .switch { position: relative; width: 46px; height: 26px; flex-shrink: 0; cursor: pointer; }
  .switch input { opacity: 0; width: 0; height: 0; }
  .slider {
    position: absolute; inset: 0; background: var(--toggle-off); border-radius: 999px;
    border: 1px solid rgba(255,255,255,0.14);
    box-shadow: inset 0 1px 2px rgba(0,0,0,0.22), inset 0 -1px 1px rgba(255,255,255,0.12);
    backdrop-filter: blur(10px);
    transition: background 0.28s cubic-bezier(0.22, 1, 0.36, 1), box-shadow 0.28s ease;
  }
  .slider:before {
    content: ""; position: absolute; width: 20px; height: 20px; left: 2px; top: 2px;
    background: linear-gradient(160deg, rgba(255,255,255,0.98) 0%, rgba(236,242,252,0.88) 100%);
    border-radius: 999px;
    box-shadow: 0 2px 6px rgba(0,0,0,0.32), inset 0 1px 1px rgba(255,255,255,0.95);
    transition: transform 0.34s cubic-bezier(0.34, 1.48, 0.64, 1), width 0.16s cubic-bezier(0.22, 1, 0.36, 1);
  }
  .switch:active .slider:before { width: 26px; }
  .switch:active input:checked + .slider:before { transform: translateX(14px); }
  .switch input:checked + .slider {
    background: linear-gradient(180deg, rgba(255,255,255,0.22), rgba(0,0,0,0.06)), var(--toggle-on);
    box-shadow: 0 0 12px rgba(52, 199, 89, 0.36), inset 0 1px 1px rgba(255,255,255,0.32);
  }
  .switch input:checked + .slider:before { transform: translateX(20px); }
</style>
</head>
<body>
  <div class="wrap">
    <div class="top">
      <div class="brand">
        <div class="brand-mark">
          )HTML" << (!assets().symbolicDarkDataUri().empty() ? "<img class=\"logo-dark\" src=\"" + assets().symbolicDarkDataUri() + "\" alt=\"Lynxion\">" : "")
                 << (!assets().symbolicLightDataUri().empty() ? "<img class=\"logo-light\" src=\"" + assets().symbolicLightDataUri() + "\" alt=\"Lynxion\">" : "") << R"HTML(
        </div>
        <div>
          <h1>Experiments</h1>
          <div class="sub">Lynxion v)HTML" << kLynxionVersion << R"HTML( &middot; Feature Flags</div>
        </div>
      </div>
      <div class="actions">
        <input class="search" id="flagSearch" type="text" placeholder="Search experiments...">
        <button class="btn" id="btnResetFlags">Reset all</button>
        <a class="btn" href="lynxion://settings#appearance" style="text-decoration:none;">Appearance Settings</a>
      </div>
    </div>

    <div class="banner">
      <span><strong>Experimental features ahead.</strong> Features on this page are in active development and apply immediately when toggled.</span>
      <span class="status-pill" id="saveBadge">Ready</span>
    </div>

    <div class="card" id="flagsCard">
      <div class="flag-row" data-search="vertical tabs sidebar rail experimental">
        <div>
          <div class="flag-title">Vertical Tabs <span class="flag-id">#vertical-tabs</span></div>
          <div class="flag-desc">Moves open and pinned tabs from the horizontal top strip into a collapsible left sidebar rail. Disabled by default.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbVerticalTabs" )HTML" << (s.verticalTabs ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="vertical tabs width sidebar size">
        <div>
          <div class="flag-title">Vertical Tab Sidebar Width <span class="flag-id">#vertical-tabs-width</span></div>
          <div class="flag-desc">Sets the width of the left tab rail when Vertical Tabs is enabled.</div>
        </div>
        <button type="button" class="dropdown-btn" id="btnVertWidth">
          <span id="lblVertWidth">)HTML" << (s.verticalTabsWidth <= 200 ? "Compact (196 px)" : (s.verticalTabsWidth > 244 ? "Wide (268 px)" : "Standard (224 px)")) << R"HTML(</span>
          <span style="opacity:0.7;font-size:11px;">&#9662;</span>
        </button>
      </div>
      <div class="flag-row" data-search="chrome extensions runtime manifest scripts popup experimental">
        <div>
          <div class="flag-title">Experimental Chrome Extensions <span class="flag-id">#experimental-extensions</span></div>
          <div class="flag-desc">Enables Chrome Manifest V2/V3 extension support (content scripts, chrome.storage, chrome.tabs, popups) and the toolbar Extensions button.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbExtensionsEnabled" )HTML" << (s.extensionsEnabled ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="chrome web store add to lynxion crx install extensions">
        <div>
          <div class="flag-title">Chrome Web Store &ldquo;Add to Lynxion&rdquo; <span class="flag-id">#chrome-web-store-add-to-lynxion</span></div>
          <div class="flag-desc">Adds &ldquo;Add to Lynxion&rdquo; installation support directly on Chrome Web Store pages to download and install CRX extensions natively.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbCwsSupport" )HTML" << (s.chromeWebStoreSupport ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="firefox addons xpi mozilla webextension experimental">
        <div>
          <div class="flag-title">Firefox Add-ons Support (.xpi) <span class="flag-id">#firefox-addons</span> <span class="plat-pill plat-avail">Available</span></div>
          <div class="flag-desc">Extends experimental extension support with Mozilla Add-ons (&ldquo;Add to Lynxion&rdquo; on addons.mozilla.org) and local .xpi package installs using the shared browser.* &amp; chrome.* runtime.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbFirefoxAddons" )HTML" << (s.firefoxAddonsEnabled ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="extra features arc command palette ctrl+k">
        <div>
          <div class="flag-title">Extra Features (Command Palette) <span class="flag-id">#extra-command-palette</span></div>
          <div class="flag-desc">Enables the Arc-style Ctrl+K Command Palette button and keyboard shortcut. Disabled by default.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbExtraCmd" )HTML" << (s.extraCommandPalette ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="extra features split view tabs side by side">
        <div>
          <div class="flag-title">Extra Features (Split View) <span class="flag-id">#extra-split-view</span></div>
          <div class="flag-desc">Enables Split View side-by-side panes, toolbar toggle, tab context menu item, and Ctrl+Shift+S shortcut. Disabled by default.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbExtraSplit" )HTML" << (s.extraSplitView ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="extra features firefox reader view article alt+r">
        <div>
          <div class="flag-title">Extra Features (Reader View) <span class="flag-id">#extra-reader-view</span></div>
          <div class="flag-desc">Enables distraction-free Firefox Reader View icon inside the Omnibox and Alt+R shortcut. Disabled by default.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbExtraReader" )HTML" << (s.extraReaderView ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="windows 11 transparency mica tabbed backdrop dwm">
        <div>
          <div class="flag-title">Windows 11 Transparency <span class="flag-id">#windows-11-transparency</span></div>
          <div class="flag-desc">Applies native Windows 11 DWM Mica or Tabbed (Mica Alt) backdrop transparency to the browser chrome.</div>
        </div>
        <button type="button" class="dropdown-btn" id="btnWin11Transparency">
          <span id="lblTransparency">)HTML" << (s.win11Transparency == "mica" ? "Mica" : (s.win11Transparency == "tabbed" ? "Tabbed (Mica Alt)" : "Disabled (Default)")) << R"HTML(</span>
          <span style="opacity:0.7;font-size:11px;">&#9662;</span>
        </button>
      </div>
      <div class="flag-row" data-search="drm encrypted media extensions widevine eme video playback">
        <div>
          <div class="flag-title">DRM Support <span class="flag-id">#drm-support</span></div>
          <div class="flag-desc">Enables Encrypted Media Extensions (EME) support for protected streaming content alongside standard HTML5 video playback.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbDrmSupport" )HTML" << (s.drmSupport ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="multi engine switching chromium webkit gecko firefox per site">
        <div>
          <div class="flag-title">Web Engine Switching &amp; Gecko Runtime <span class="flag-id">#multi-engine-switching</span> <span class="plat-pill plat-avail">Available</span></div>
          <div class="flag-desc">Enables global and per-site engine routing between WebKit, Chromium (WebView2), and Gecko (Firefox runtime/compatibility), e.g. Gecko for youtube.com, inside Settings &rarr; Appearance and Behavior.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbMultiEngine" )HTML" << (s.multiEngineSwitching ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="liquid glass ui blur acrylic translucent desktop">
        <div>
          <div class="flag-title">Liquid Glass UI &amp; Blur <span class="flag-id">#liquid-glass</span> <span class="plat-pill plat-avail">Available</span></div>
          <div class="flag-desc">Applies frosted translucent glass chrome, specular highlight borders, and OS-level acrylic backdrop blur across toolbars, tabs, menus, and internal pages.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbLiquidGlass" )HTML" << (s.liquidGlass ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="tab groups organize collapse color pills">
        <div>
          <div class="flag-title">Tab Groups <span class="flag-id">#tab-groups</span> <span class="plat-pill plat-avail">Available</span></div>
          <div class="flag-desc">Enables color-coded, collapsible Tab Groups via tab right-click menu on both horizontal and vertical tab strips.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbTabGroups" )HTML" << (s.tabGroupsEnabled ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="search suggestions omnibox autocomplete">
        <div>
          <div class="flag-title">Live Search Suggestions <span class="flag-id">#search-suggestions</span> <span class="plat-pill plat-avail">Available</span></div>
          <div class="flag-desc">Fetches live search engine autocomplete suggestions alongside Bookmarks and History when typing in the centered Omnibox.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbSearchSuggestions" )HTML" << (s.searchSuggestions ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row is-unavailable" data-search="linux transparency gtk rgba blur unavailable windows">
        <div>
          <div class="flag-title">Linux Compositor Transparency <span class="flag-id">#linux-transparency</span> <span class="plat-pill plat-unavail">Unavailable on Windows</span></div>
          <div class="flag-desc">Native GTK3 RGBA compositor transparency for Linux desktops (Wayland / X11). Use Windows 11 Transparency or Liquid Glass on Windows.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbLinuxTransparency" disabled>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row is-unavailable" data-search="material you dynamic colors android exclusive unavailable desktop">
        <div>
          <div class="flag-title">Material You Dynamic Colors <span class="flag-id">#material-you</span> <span class="plat-pill plat-unavail">Unavailable on Desktop (Android Exclusive)</span></div>
          <div class="flag-desc">Wallpaper-derived dynamic color palettes powered by Android 12+ System Monet tokens. Available in the Android version of Lynxion.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbMaterialYou" disabled>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="one line ui compact single toolbar tab bar">
        <div>
          <div class="flag-title">One-line UI <span class="flag-id">#one-line-ui</span></div>
          <div class="flag-desc">Compacts the titlebar controls, omnibox, and open tabs into a single streamlined top bar.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbOneLineUi" )HTML" << (s.oneLineUi ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="media downloader yt-dlp video button toolbar">
        <div>
          <div class="flag-title">Media Downloader <span class="flag-id">#media-downloader</span></div>
          <div class="flag-desc">Adds a video icon in the titlebar allowing one-click yt-dlp / stream media downloads from web pages.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbMediaDownloader" )HTML" << (s.mediaDownloader ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="media player music popup audio video new tab">
        <div>
          <div class="flag-title">Media Player <span class="flag-id">#media-player</span></div>
          <div class="flag-desc">Adds a music icon popup player in the titlebar and an interactive Media Player widget on the New Tab page.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbMediaPlayer" )HTML" << (s.mediaPlayerEnabled ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
      <div class="flag-row" data-search="accent tint color ui theme glow">
        <div>
          <div class="flag-title">Accent Tint <span class="flag-id">#accent-tint</span></div>
          <div class="flag-desc">Tints the browser chrome, New Tab page, and Settings surfaces with your chosen accent color.</div>
        </div>
        <label class="switch">
          <input type="checkbox" id="cbAccentTint" )HTML" << (s.accentTint ? "checked" : "") << R"HTML(>
          <span class="slider"></span>
        </label>
      </div>
    </div>
  </div>
<script>
const badge = document.getElementById('saveBadge');
function transparencyLabel(v) {
  if (v === 'mica') return 'Mica';
  if (v === 'tabbed') return 'Tabbed (Mica Alt)';
  return 'Disabled (Default)';
}
function vertWidthLabel(v) {
  const n = parseInt(v, 10);
  if (n <= 200) return 'Compact (196 px)';
  if (n > 244) return 'Wide (268 px)';
  return 'Standard (224 px)';
}
let curVertWidth = ')HTML" << (s.verticalTabsWidth <= 200 ? "196" : (s.verticalTabsWidth > 244 ? "268" : "224")) << R"HTML(';
let curTransparency = )HTML" << json::dump(json::Value(s.win11Transparency.empty() ? "none" : s.win11Transparency), 0) << R"HTML(;

window.__lynxionSetTransparency = function(v) {
  curTransparency = v;
  document.getElementById('lblTransparency').textContent = transparencyLabel(v);
  badge.textContent = 'Saved';
  badge.classList.add('saved');
};
window.__lynxionApplySelect = function(menuId, value, label) {
  if (menuId === 'btnVertWidth') {
    curVertWidth = value;
    document.getElementById('lblVertWidth').textContent = label || vertWidthLabel(value);
  } else if (menuId === 'btnWin11Transparency') {
    curTransparency = value;
    document.getElementById('lblTransparency').textContent = label || transparencyLabel(value);
  }
  badge.textContent = 'Saved';
  badge.classList.add('saved');
};
async function patchSettings(patch) {
  badge.textContent = 'Applying...';
  badge.classList.remove('saved');
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    await window.webkit.messageHandlers.lynxion.postMessage({ type: 'updateSettings', patch });
  }
  badge.textContent = 'Saved';
  badge.classList.add('saved');
}
document.getElementById('cbVerticalTabs').onchange = (e) => patchSettings({ verticalTabs: e.target.checked });
document.getElementById('cbExtensionsEnabled').onchange = (e) => patchSettings({ extensionsEnabled: e.target.checked });
document.getElementById('cbCwsSupport').onchange = (e) => patchSettings({ chromeWebStoreSupport: e.target.checked });
document.getElementById('cbFirefoxAddons').onchange = (e) => patchSettings({ firefoxAddonsEnabled: e.target.checked });
document.getElementById('cbExtraCmd').onchange = (e) => patchSettings({ extraCommandPalette: e.target.checked });
document.getElementById('cbExtraSplit').onchange = (e) => patchSettings({ extraSplitView: e.target.checked });
document.getElementById('cbExtraReader').onchange = (e) => patchSettings({ extraReaderView: e.target.checked });
document.getElementById('cbDrmSupport').onchange = (e) => patchSettings({ drmSupport: e.target.checked });
document.getElementById('cbMultiEngine').onchange = (e) => patchSettings({ multiEngineSwitching: e.target.checked });
document.getElementById('cbLiquidGlass').onchange = (e) => patchSettings({ liquidGlass: e.target.checked });
document.getElementById('cbTabGroups').onchange = (e) => patchSettings({ tabGroupsEnabled: e.target.checked });
document.getElementById('cbSearchSuggestions').onchange = (e) => patchSettings({ searchSuggestions: e.target.checked });
document.getElementById('cbOneLineUi').onchange = (e) => patchSettings({ oneLineUi: e.target.checked });
document.getElementById('cbMediaDownloader').onchange = (e) => patchSettings({ mediaDownloader: e.target.checked });
document.getElementById('cbMediaPlayer').onchange = (e) => patchSettings({ mediaPlayerEnabled: e.target.checked });
document.getElementById('cbAccentTint').onchange = (e) => patchSettings({ accentTint: e.target.checked });
document.getElementById('btnVertWidth').onclick = async () => {
  const btn = document.getElementById('btnVertWidth');
  const r = btn.getBoundingClientRect();
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    await window.webkit.messageHandlers.lynxion.postMessage({
      type: 'openSelectMenu',
      menuId: 'btnVertWidth',
      key: 'verticalTabsWidth',
      valueType: 'int',
      current: curVertWidth,
      options: [
        { value: '196', label: 'Compact (196 px)' },
        { value: '224', label: 'Standard (224 px)' },
        { value: '268', label: 'Wide (268 px)' }
      ],
      left: r.left, right: r.right, bottom: r.bottom
    });
  }
};
document.getElementById('btnWin11Transparency').onclick = async () => {
  const btn = document.getElementById('btnWin11Transparency');
  const r = btn.getBoundingClientRect();
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    await window.webkit.messageHandlers.lynxion.postMessage({
      type: 'openSelectMenu',
      menuId: 'btnWin11Transparency',
      key: 'win11Transparency',
      valueType: 'string',
      current: curTransparency,
      options: [
        { value: 'none', label: 'Disabled (Default)' },
        { value: 'mica', label: 'Windows 11 Mica' },
        { value: 'tabbed', label: 'Windows 11 Tabbed (Mica Alt)' }
      ],
      left: r.left, right: r.right, bottom: r.bottom
    });
  }
};
document.getElementById('btnResetFlags').onclick = async () => {
  document.getElementById('cbVerticalTabs').checked = false;
  curVertWidth = '224';
  document.getElementById('lblVertWidth').textContent = 'Standard (224 px)';
  document.getElementById('cbExtensionsEnabled').checked = false;
  document.getElementById('cbCwsSupport').checked = false;
  document.getElementById('cbFirefoxAddons').checked = false;
  document.getElementById('cbExtraCmd').checked = false;
  document.getElementById('cbExtraSplit').checked = false;
  document.getElementById('cbExtraReader').checked = false;
  document.getElementById('cbDrmSupport').checked = false;
  document.getElementById('cbMultiEngine').checked = false;
  document.getElementById('cbLiquidGlass').checked = false;
  document.getElementById('cbTabGroups').checked = true;
  document.getElementById('cbSearchSuggestions').checked = true;
  document.getElementById('cbOneLineUi').checked = false;
  document.getElementById('cbMediaDownloader').checked = false;
  document.getElementById('cbMediaPlayer').checked = false;
  document.getElementById('cbAccentTint').checked = false;
  curTransparency = 'none';
  document.getElementById('lblTransparency').textContent = transparencyLabel('none');
  await patchSettings({
    verticalTabs: false,
    verticalTabsWidth: 224,
    extensionsEnabled: false,
    chromeWebStoreSupport: false,
    firefoxAddonsEnabled: false,
    extraCommandPalette: false,
    extraSplitView: false,
    extraReaderView: false,
    drmSupport: false,
    multiEngineSwitching: false,
    browserEngine: 'webkit',
    liquidGlass: false,
    tabGroupsEnabled: true,
    searchSuggestions: true,
    oneLineUi: false,
    mediaDownloader: false,
    mediaPlayerEnabled: false,
    accentTint: false,
    win11Transparency: 'none'
  });
};
document.getElementById('flagSearch').oninput = (e) => {
  const q = (e.target.value || '').toLowerCase().trim();
  for (const row of document.querySelectorAll('.flag-row')) {
    const text = (row.textContent + ' ' + (row.dataset.search || '')).toLowerCase();
    row.style.display = !q || text.includes(q) ? 'flex' : 'none';
  }
};
</script>
</body>
</html>)HTML";
    return html.str();
}

} // namespace

bool isLynxionUrl(const std::wstring& url) {
    if (url.size() < 10) return false;
    const wchar_t* prefix = L"lynxion://";
    for (size_t i = 0; i < 10; ++i) {
        if (std::towlower(url[i]) != prefix[i]) return false;
    }
    return true;
}

bool isLynxionUrlUtf8(const std::string& url) {
    if (url.size() < 10) return false;
    const char* prefix = "lynxion://";
    for (size_t i = 0; i < 10; ++i) {
        if (std::tolower(static_cast<unsigned char>(url[i])) != prefix[i]) return false;
    }
    return true;
}

bool isNewTabLynxionUrl(const std::wstring& url) {
    if (url.empty() || url == L"about:blank") return true;
    std::string u = toLowerAscii(wideToUtf8(url));
    while (!u.empty() && u.back() == '/') u.pop_back();
    return u == "lynxion://newtab" || u == "lynxion://start" || u == "lynxion://home";
}

std::string normalizeLynxionUrl(const std::string& url) {
    std::string u = url;
    while (!u.empty() && std::isspace(static_cast<unsigned char>(u.front()))) u.erase(u.begin());
    while (!u.empty() && std::isspace(static_cast<unsigned char>(u.back()))) u.pop_back();
    std::string low = toLowerAscii(u);
    if (low == "lynxion://" || low == "lynxion://newtab/" || low == "lynxion://start" || low == "lynxion://home") {
        return "lynxion://newtab";
    }
    return u;
}

std::string searchEngineUrlForQuery(const std::string& engine, const std::string& encodedQuery) {
    if (engine == "google") return "https://www.google.com/search?q=" + encodedQuery;
    if (engine == "brave") return "https://search.brave.com/search?q=" + encodedQuery;
    if (engine == "startpage") return "https://www.startpage.com/do/search?q=" + encodedQuery;
    if (engine == "bing") return "https://www.bing.com/search?q=" + encodedQuery;
    return "https://duckduckgo.com/?q=" + encodedQuery;
}

std::string resolveOmniboxInput(const std::wstring& input, const BrowserSettings& settings) {
    std::string raw = wideToUtf8(input);
    auto isWs = [](unsigned char ch) { return std::isspace(ch) != 0; };
    while (!raw.empty() && isWs(static_cast<unsigned char>(raw.front()))) raw.erase(raw.begin());
    while (!raw.empty() && isWs(static_cast<unsigned char>(raw.back()))) raw.pop_back();

    if (raw.empty()) return "lynxion://newtab";

    auto hasScheme = [&](const char* prefix) {
        size_t n = std::char_traits<char>::length(prefix);
        if (raw.size() < n) return false;
        for (size_t i = 0; i < n; ++i) {
            if (std::tolower(static_cast<unsigned char>(raw[i])) != prefix[i]) return false;
        }
        return true;
    };

    if (hasScheme("lynxion://")) return normalizeLynxionUrl(raw);
    if (hasScheme("http://") || hasScheme("https://") || hasScheme("file://") ||
        hasScheme("about:") || hasScheme("data:")) {
        return raw;
    }

    bool hasWhitespace = std::any_of(raw.begin(), raw.end(), isWs);
    bool looksLikeHost = !hasWhitespace &&
        (raw.find('.') != std::string::npos || raw.rfind("localhost", 0) == 0 || raw.find(':') != std::string::npos);

    if (looksLikeHost) {
        bool local = (raw.rfind("localhost", 0) == 0 || raw.rfind("127.", 0) == 0);
        return std::string(local ? "http://" : "https://") + raw;
    }

    return searchEngineUrlForQuery(settings.searchEngine, percentEncodeQuery(raw));
}

// Chrome-inspired New Tab page with Outfit font, dark/light official Lynxion logo, and circular shortcuts
static std::string buildNewTabHtml(
    const BrowserState& state, const AdblockEngine& adblock, const ExtensionManager& extensions) {
    const auto& s = state.settings();
    const auto& prof = state.activeProfile();

    std::string searchAction = "https://duckduckgo.com/";
    std::string searchLabel = "DuckDuckGo";
    if (s.searchEngine == "google") { searchAction = "https://www.google.com/search"; searchLabel = "Google"; }
    else if (s.searchEngine == "brave") { searchAction = "https://search.brave.com/search"; searchLabel = "Brave Search"; }
    else if (s.searchEngine == "startpage") { searchAction = "https://www.startpage.com/do/search"; searchLabel = "Startpage"; }
    else if (s.searchEngine == "bing") { searchAction = "https://www.bing.com/search"; searchLabel = "Bing"; }

    static constexpr const char* kTileColors[] = {
        "#3b82f6", "#8b5cf6", "#ec4899", "#f97316", "#10b981", "#06b6d4", "#eab308", "#6366f1"
    };
    std::ostringstream tilesHtml;
    size_t maxTiles = std::min<size_t>(state.bookmarks().size(), 8);
    for (size_t i = 0; i < maxTiles; ++i) {
        const auto& bm = state.bookmarks()[i];
        std::string mono = bm.title.empty() ? "L" : bm.title.substr(0, 1);
        mono[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(mono[0])));
        tilesHtml << "<a class=\"tile\" href=\"" << htmlEscape(bm.url) << "\">"
                  << "<div class=\"tile-circle\"><span class=\"tile-dot\" style=\"background:"
                  << kTileColors[i % 8] << ";\">" << htmlEscape(mono) << "</span></div>"
                  << "<div class=\"tile-label\">" << htmlEscape(bm.title) << "</div></a>\n";
    }

    const std::string& logoDark = assets().logoDarkDataUri();
    const std::string& logoLight = assets().logoLightDataUri();
    char accentHexBuf[16]{};
    std::snprintf(accentHexBuf, sizeof(accentHexBuf), "#%06x", accentColorRgb(s.accentColor, s.lightUi));

    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
)HTML" << symbolicFaviconHeadHtml() << R"HTML(<title>New Tab</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  :root {
    --bg: #ffffff;
    --pill-bg: #ffffff;
    --pill-hover: #f8f9fa;
    --pill-border: #dfe1e5;
    --pill-shadow: 0 2px 8px rgba(32, 33, 36, 0.12);
    --tile-bg: #f1f3f4;
    --tile-hover: rgba(32, 33, 36, 0.08);
    --text: #202124;
    --muted: #5f6368;
    --chip-bg: #f1f3f4;
    --chip-border: rgba(0, 0, 0, 0.08);
    --accent: #1a73e8;
    --reveal-bg: rgba(0, 0, 0, 0.065);
    --reveal-edge: rgba(0, 0, 0, 0.13);
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: #202124;
      --pill-bg: #303134;
      --pill-hover: #3c3d41;
      --pill-border: #3c4043;
      --pill-shadow: 0 3px 12px rgba(0, 0, 0, 0.35);
      --tile-bg: #303134;
      --tile-hover: rgba(232, 234, 237, 0.1);
      --text: #e8eaed;
      --muted: #9aa0a6;
      --chip-bg: #292a2d;
      --chip-border: rgba(255, 255, 255, 0.09);
      --accent: #8ab4f8;
      --reveal-bg: rgba(255, 255, 255, 0.10);
      --reveal-edge: rgba(255, 255, 255, 0.18);
    }
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "Outfit", "Segoe UI", -apple-system, sans-serif;
    background: var(--bg);
    color: var(--text);
    min-height: 100vh;
    position: relative;
    display: flex;
    flex-direction: column;
    justify-content: space-between;
    padding: 16px 22px;
  }
  .topbar {
    display: flex;
    justify-content: flex-end;
    align-items: center;
    gap: 14px;
    font-size: 13px;
  }
  .toplink {
    color: var(--text);
    text-decoration: none;
    opacity: 0.86;
    font-weight: 500;
    padding: 4px 10px;
    border-radius: 999px;
    border: 1px solid transparent;
    transition: opacity 0.14s, border-color 0.14s;
    --mx: -999px; --my: -999px;
  }
  .toplink:hover {
    opacity: 1;
    background: radial-gradient(90px circle at var(--mx) var(--my), var(--reveal-bg), transparent 75%);
    border-color: var(--reveal-edge);
  }
  .avatar-btn {
    width: 32px; height: 32px; border-radius: 50%;
    display: inline-flex; align-items: center; justify-content: center;
    color: #fff; font-weight: 600; font-size: 13px; text-decoration: none;
  }
  .center-stage {
    width: 100%;
    max-width: 620px;
    margin: auto;
    display: flex;
    flex-direction: column;
    align-items: center;
    padding-bottom: 40px;
  }
  .logo-wrap {
    margin-bottom: 28px;
    display: flex;
    align-items: center;
    justify-content: center;
    min-height: 68px;
  }
  .brand-logo { height: 64px; width: auto; object-fit: contain; }
  .logo-dark { display: none; }
  .logo-light { display: block; }
  @media (prefers-color-scheme: dark) {
    .logo-dark { display: block; }
    .logo-light { display: none; }
  }
  .chrome-search {
    width: 100%;
    max-width: 564px;
    height: 46px;
    display: flex;
    align-items: center;
    gap: 12px;
    background: var(--pill-bg);
    border: 1px solid var(--pill-border);
    border-radius: 999px;
    padding: 0 18px;
    box-shadow: var(--pill-shadow);
    margin-bottom: 28px;
    transition: border-color 0.14s;
    --mx: -999px; --my: -999px;
  }
  .chrome-search:hover, .chrome-search:focus-within {
    background: radial-gradient(180px circle at var(--mx) var(--my), var(--reveal-bg), transparent 75%), var(--pill-hover);
    border-color: var(--reveal-edge);
  }
  .chrome-search input {
    flex: 1;
    border: none;
    background: transparent;
    color: var(--text);
    font-family: inherit;
    font-size: 15px;
    outline: none;
  }
  .chrome-search button {
    border: none;
    background: var(--accent);
    color: #fff;
    font-family: inherit;
    cursor: pointer;
    width: 32px;
    height: 32px;
    border-radius: 999px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    transition: transform 0.16s cubic-bezier(0.34, 1.56, 0.64, 1), filter 0.16s ease;
  }
  .chrome-search button:hover { filter: brightness(1.1); transform: translateX(1px); }
  .chrome-search button:active { transform: scale(0.9); }
  body.accent-tint {
    background: radial-gradient(920px circle at 50% 18%, )HTML" << (state.isIncognito() ? "rgba(139, 92, 246, 0.18)" : std::string("rgba(") + std::to_string((accentColorRgb(s.accentColor, s.lightUi) >> 16) & 0xFF) + "," + std::to_string((accentColorRgb(s.accentColor, s.lightUi) >> 8) & 0xFF) + "," + std::to_string(accentColorRgb(s.accentColor, s.lightUi) & 0xFF) + ",0.16)") << R"HTML(, transparent 65%), var(--bg);
  }
  .ntp-media {
    width: 100%; max-width: 500px; margin: 16px auto 0;
    background: var(--chip-bg); border: 1px solid var(--chip-border);
    border-radius: 14px; padding: 11px 14px;
    display: flex; align-items: center; justify-content: space-between; gap: 12px;
  }
  .ntp-media-meta { min-width: 0; flex: 1; }
  .ntp-media-title { font-size: 13px; font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .ntp-media-sub { font-size: 11px; color: var(--muted); }
  .ntp-media-btns { display: flex; align-items: center; gap: 6px; }
  .m-btn {
    border: 1px solid var(--chip-border); background: var(--pill-bg); color: var(--text);
    width: 30px; height: 30px; border-radius: 50%; cursor: pointer;
    display: inline-flex; align-items: center; justify-content: center; font-size: 12px;
    transition: transform 0.14s, border-color 0.14s;
  }
  .m-btn:hover { border-color: var(--reveal-edge); transform: scale(1.06); }
  .m-btn:active { transform: scale(0.92); }
  .cust-panel {
    position: fixed; top: 12px; right: 12px; bottom: 12px; width: 320px; z-index: 99;
    background: var(--pill-bg); border: 1px solid var(--pill-border); border-radius: 16px;
    box-shadow: 0 18px 48px rgba(0,0,0,0.42); backdrop-filter: blur(18px);
    padding: 18px; display: flex; flex-direction: column; gap: 14px; overflow-y: auto;
    transform: translateX(350px); opacity: 0; pointer-events: none;
    transition: transform 0.28s cubic-bezier(0.16, 1, 0.3, 1), opacity 0.2s ease;
  }
  .cust-panel.open { transform: translateX(0); opacity: 1; pointer-events: auto; }
  .cust-hdr { display: flex; align-items: center; justify-content: space-between; font-size: 15px; font-weight: 700; }
  .cust-sec { font-size: 11px; font-weight: 600; color: var(--muted); text-transform: uppercase; letter-spacing: 0.05em; }
  .cust-row { display: flex; align-items: center; justify-content: space-between; gap: 8px; padding: 6px 0; font-size: 13px; }
  .cust-pills { display: flex; gap: 6px; flex-wrap: wrap; }
  .cust-chip {
    border: 1px solid var(--chip-border); background: var(--chip-bg); color: var(--text);
    padding: 5px 11px; border-radius: 999px; font-size: 12px; font-weight: 500; cursor: pointer;
    font-family: inherit; transition: transform 0.12s, background 0.15s;
  }
  .cust-chip.active { background: var(--accent); color: #fff; border-color: transparent; }
  .cust-sw { width: 22px; height: 22px; border-radius: 50%; border: 2px solid transparent; cursor: pointer; }
  .cust-sw.active { box-shadow: 0 0 0 2px var(--pill-bg), 0 0 0 4px var(--accent); }
  .incog-badge {
    padding: 4px 10px; border-radius: 999px; font-size: 11.5px; font-weight: 600;
    background: rgba(139, 92, 246, 0.22); color: #c4b5fd; border: 1px solid rgba(167, 139, 250, 0.38);
  }
  .tiles {
    display: grid;
    grid-template-columns: repeat(4, 112px);
    gap: 8px 4px;
    justify-content: center;
    margin-bottom: 24px;
  }
  .tile {
    display: flex;
    flex-direction: column;
    align-items: center;
    padding: 12px 8px;
    border-radius: 12px;
    border: 1px solid transparent;
    text-decoration: none;
    color: var(--text);
    transition: border-color 0.14s, transform 0.14s;
    --mx: -999px; --my: -999px;
  }
  .tile:hover {
    background: radial-gradient(120px circle at var(--mx) var(--my), var(--reveal-bg), transparent 75%), var(--tile-hover);
    border-color: var(--reveal-edge);
  }
  .tile:active { transform: scale(0.97); }
  .tile-circle {
    width: 48px; height: 48px; border-radius: 50%;
    background: var(--tile-bg);
    display: flex; align-items: center; justify-content: center;
    margin-bottom: 10px;
  }
  .tile-dot {
    width: 26px; height: 26px; border-radius: 50%; color: #fff;
    font-size: 13px; font-weight: 600;
    display: flex; align-items: center; justify-content: center;
  }
  .tile-label {
    font-size: 12.5px;
    font-weight: 500;
    max-width: 96px;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    text-align: center;
  }
  .footerbar {
    display: flex;
    justify-content: space-between;
    align-items: center;
    font-size: 12px;
    color: var(--muted);
  }
  .pill-btn {
    display: inline-flex; align-items: center; gap: 6px;
    padding: 7px 15px; border-radius: 999px;
    background: var(--chip-bg); border: 1px solid var(--chip-border);
    color: var(--text); text-decoration: none; font-size: 12px; font-weight: 500;
    transition: border-color 0.14s, transform 0.14s;
    --mx: -999px; --my: -999px;
  }
  .pill-btn:hover {
    background: radial-gradient(120px circle at var(--mx) var(--my), var(--reveal-bg), transparent 75%), var(--chip-bg);
    border-color: var(--reveal-edge);
  }
  .pill-btn:active { transform: scale(0.97); }
</style>
</head>
<body class=")HTML" << ((s.accentTint || state.isIncognito()) ? "accent-tint" : "") << R"HTML(">
  <div class="topbar">
    )HTML" << (state.isIncognito() ? "<span class=\"incog-badge\">Encrypted Incognito</span>" : "") << R"HTML(
    <a class="toplink" href="lynxion://bookmarks">Bookmarks</a>
    <a class="toplink" href="lynxion://history">History</a>
    )HTML" << (s.extensionsEnabled ? "<a class=\"toplink\" href=\"lynxion://extensions\">Extensions</a>\n    " : "") << R"HTML(<a class="toplink" href="lynxion://settings">Settings</a>
    <a class="avatar-btn" href="lynxion://profiles" style="background:)HTML" << htmlEscape(prof.accentHex) << R"HTML(;" title=")HTML" << htmlEscape(prof.name) << R"HTML(">)HTML" << htmlEscape(prof.avatarText) << R"HTML(</a>
  </div>

  <div class="center-stage">
    <div class="logo-wrap">
      )HTML";
    if (!logoDark.empty()) {
        html << "<img class=\"brand-logo logo-dark\" src=\"" << logoDark << "\" alt=\"Lynxion\">\n";
    } else {
        html << "<h1 class=\"logo-dark\">lynxion</h1>\n";
    }
    if (!logoLight.empty()) {
        html << "<img class=\"brand-logo logo-light\" src=\"" << logoLight << "\" alt=\"Lynxion\">\n";
    } else {
        html << "<h1 class=\"logo-light\">lynxion</h1>\n";
    }
    html << R"HTML(
    </div>
    <form class="chrome-search" action=")HTML" << searchAction << R"HTML(" method="get">
      <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" style="opacity:0.55;flex-shrink:0;"><circle cx="11" cy="11" r="7"/><path d="M20 20l-3.5-3.5"/></svg>
      <input type="text" name="q" placeholder="Search )HTML" << searchLabel << R"HTML( or insert a link" autofocus>
      <button type="submit" aria-label="Search or navigate" title="Search or go">
        <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><line x1="5" y1="12" x2="19" y2="12"/><polyline points="12 5 19 12 12 19"/></svg>
      </button>
    </form>
    )HTML";
    if (s.showNtpShortcuts) {
        html << R"HTML(<div class="tiles">
      )HTML" << tilesHtml.str() << R"HTML(
      <a class="tile" href="lynxion://settings">
        <div class="tile-circle"><span style="font-size:20px;line-height:1;">&#9881;</span></div>
        <div class="tile-label">Settings</div>
      </a>
    </div>)HTML";
    }
    if (s.mediaPlayerEnabled && s.showNtpMediaPlayer) {
        html << R"HTML(
    <div class="ntp-media" id="ntpMediaCard">
      <div class="ntp-media-meta">
        <div class="ntp-media-title" id="ntpMediaTitle">Lynxion Media Player</div>
        <div class="ntp-media-sub" id="ntpMediaSub">Synced with active tabs &middot; click Play or open Popup</div>
      </div>
      <div class="ntp-media-btns">
        <button type="button" class="m-btn" id="ntpMpBack" title="-10s">&#9664;&#9664;</button>
        <button type="button" class="m-btn" id="ntpMpPlay" title="Play/Pause">&#9654;</button>
        <button type="button" class="m-btn" id="ntpMpFwd" title="+10s">&#9654;&#9654;</button>
        <button type="button" class="m-btn" id="ntpMpPop" title="Open Media Popup">&#9835;</button>
      </div>
    </div>)HTML";
    }
    html << R"HTML(
  </div>

  <div class="footerbar">
    <span style="display:inline-flex;align-items:center;gap:8px;">
      )HTML" << (!assets().symbolicDarkDataUri().empty() ? "<img class=\"logo-dark\" src=\"" + assets().symbolicDarkDataUri() + "\" style=\"width:15px;height:15px;opacity:0.85;\">" : "")
             << (!assets().symbolicLightDataUri().empty() ? "<img class=\"logo-light\" src=\"" + assets().symbolicLightDataUri() + "\" style=\"width:15px;height:15px;opacity:0.85;\">" : "") << R"HTML(
      Lynxion v)HTML" << kLynxionVersion << R"HTML( &middot; )HTML" << state.totalBlockedAds() << R"HTML( blocked (&thinsp;)HTML" << adblock.ruleCount() << R"HTML( rules))HTML" << (s.extensionsEnabled ? (" &middot; " + std::to_string(extensions.extensions().size()) + " ext") : "") << R"HTML(
    </span>
    <button type="button" class="pill-btn" id="btnCustomizeNtp">&#9998; Customize Lynxion</button>
  </div>

  <aside class="cust-panel" id="customizePanel" aria-label="Customize Lynxion">
    <div class="cust-hdr">
      <span>Customize Lynxion</span>
      <button type="button" class="m-btn" id="btnCloseCust">&times;</button>
    </div>
    <div class="cust-sec">Appearance Mode</div>
    <div class="cust-pills">
      <button type="button" class="cust-chip )HTML" << (s.themeMode == "dark" ? "active" : "") << R"HTML(" data-theme="dark">Dark</button>
      <button type="button" class="cust-chip )HTML" << (s.themeMode == "light" ? "active" : "") << R"HTML(" data-theme="light">Light</button>
      <button type="button" class="cust-chip )HTML" << (s.themeMode == "system" || s.themeMode.empty() ? "active" : "") << R"HTML(" data-theme="system">System</button>
    </div>
    <div class="cust-sec">Accent Color</div>
    <div class="cust-pills">
      <button type="button" class="cust-sw )HTML" << (s.accentColor == "blue" ? "active" : "") << R"HTML(" data-acc="blue" style="background:#0a84ff;" title="Blue"></button>
      <button type="button" class="cust-sw )HTML" << (s.accentColor == "purple" ? "active" : "") << R"HTML(" data-acc="purple" style="background:#bf5af2;" title="Purple"></button>
      <button type="button" class="cust-sw )HTML" << (s.accentColor == "pink" ? "active" : "") << R"HTML(" data-acc="pink" style="background:#ff375f;" title="Pink"></button>
      <button type="button" class="cust-sw )HTML" << (s.accentColor == "red" ? "active" : "") << R"HTML(" data-acc="red" style="background:#ff453a;" title="Red"></button>
      <button type="button" class="cust-sw )HTML" << (s.accentColor == "orange" ? "active" : "") << R"HTML(" data-acc="orange" style="background:#ff9f0a;" title="Orange"></button>
      <button type="button" class="cust-sw )HTML" << (s.accentColor == "green" ? "active" : "") << R"HTML(" data-acc="green" style="background:#30d158;" title="Green"></button>
    </div>
    <div class="cust-sec">New Tab &amp; Chrome Layout</div>
    <label class="cust-row"><span>Show Shortcuts</span><input type="checkbox" id="cbCustShortcuts" )HTML" << (s.showNtpShortcuts ? "checked" : "") << R"HTML(></label>
    <label class="cust-row"><span>Accent Tint Glow</span><input type="checkbox" id="cbCustTint" )HTML" << (s.accentTint ? "checked" : "") << R"HTML(></label>
    <label class="cust-row"><span>One-line UI</span><input type="checkbox" id="cbCustOneLine" )HTML" << (s.oneLineUi ? "checked" : "") << R"HTML(></label>
    <label class="cust-row"><span>Show Bookmarks Bar</span><input type="checkbox" id="cbCustBmBar" )HTML" << (s.showBookmarksBar ? "checked" : "") << R"HTML(></label>
    )HTML" << (s.mediaPlayerEnabled ? "<label class=\"cust-row\"><span>NTP Media Player Card</span><input type=\"checkbox\" id=\"cbCustMp\" " + std::string(s.showNtpMediaPlayer ? "checked" : "") + "></label>" : "") << R"HTML(
    <a class="cust-chip" href="lynxion://settings#appearance" style="text-align:center;text-decoration:none;">Open Full Appearance Settings</a>
  </aside>
<script>
async function ntpIpc(p) {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    return await window.webkit.messageHandlers.lynxion.postMessage(p);
  }
  return null;
}
document.addEventListener('pointermove', (e) => {
  const el = e.target && e.target.closest ? e.target.closest('.tile, .pill-btn, .chrome-search, .toplink') : null;
  if (el) {
    const r = el.getBoundingClientRect();
    el.style.setProperty('--mx', (e.clientX - r.left) + 'px');
    el.style.setProperty('--my', (e.clientY - r.top) + 'px');
  }
});
const panel = document.getElementById('customizePanel');
document.getElementById('btnCustomizeNtp').onclick = () => panel.classList.toggle('open');
document.getElementById('btnCloseCust').onclick = () => panel.classList.remove('open');
for (const b of document.querySelectorAll('[data-theme]')) {
  b.onclick = async () => { await ntpIpc({ type: 'updateSettings', patch: { themeMode: b.dataset.theme } }); location.reload(); };
}
for (const b of document.querySelectorAll('[data-acc]')) {
  b.onclick = async () => { await ntpIpc({ type: 'updateSettings', patch: { accentColor: b.dataset.acc } }); location.reload(); };
}
const bindCb = (id, key) => {
  const el = document.getElementById(id);
  if (el) el.onchange = async () => { await ntpIpc({ type: 'updateSettings', patch: { [key]: el.checked } }); if (key === 'showNtpShortcuts' || key === 'accentTint' || key === 'showNtpMediaPlayer') location.reload(); };
};
bindCb('cbCustShortcuts', 'showNtpShortcuts');
bindCb('cbCustTint', 'accentTint');
bindCb('cbCustOneLine', 'oneLineUi');
bindCb('cbCustBmBar', 'showBookmarksBar');
bindCb('cbCustMp', 'showNtpMediaPlayer');
const mpBind = (id, action) => {
  const el = document.getElementById(id);
  if (el) el.onclick = () => ntpIpc({ type: 'mediaPlayerCmd', action });
};
mpBind('ntpMpBack', 'seekBack');
mpBind('ntpMpPlay', 'toggle');
mpBind('ntpMpFwd', 'seekFwd');
mpBind('ntpMpPop', 'openPopup');
</script>
</body>
</html>)HTML";
    return html.str();
}

static std::string buildMacOsSettingsHtml(
    const std::string& activeSection,
    const BrowserState& state,
    const AdblockEngine& adblock,
    const ExtensionManager& extensions) {

    json::Value snapshot = state.toStateSnapshotJson();
    snapshot["extensions"] = extensions.toJson();
    snapshot["adblockRuleCount"] = static_cast<int64_t>(adblock.ruleCount());
    snapshot["initialSection"] = activeSection;

    std::string jsonBootstrap = json::dump(snapshot, 0);

    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
)HTML" << symbolicFaviconHeadHtml() << R"HTML(<title>Settings</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  :root {
    --bg-sidebar: rgba(242, 242, 246, 0.94);
    --bg-content: #f5f5f7;
    --bg-card: #ffffff;
    --bg-input: #ececf0;
    --border: rgba(0, 0, 0, 0.08);
    --border-strong: rgba(0, 0, 0, 0.14);
    --text: #1d1d1f;
    --muted: #6e6e73;
    --accent: #007aff;
    --toggle-off: #d1d1d6;
    --toggle-on: #34c759;
    --danger: #ff3b30;
    --sidebar-active: rgba(0, 122, 255, 0.13);
    --reveal-bg: rgba(0, 0, 0, 0.06);
    --reveal-edge: rgba(0, 0, 0, 0.11);
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg-sidebar: rgba(34, 34, 37, 0.96);
      --bg-content: #1e1e20;
      --bg-card: #28282b;
      --bg-input: #343438;
      --border: rgba(255, 255, 255, 0.08);
      --border-strong: rgba(255, 255, 255, 0.16);
      --text: #f5f5f7;
      --muted: #98989d;
      --accent: #8ab4f8;
      --toggle-off: #48484a;
      --toggle-on: #30d158;
      --danger: #ff453a;
      --sidebar-active: rgba(138, 180, 248, 0.16);
      --reveal-bg: rgba(255, 255, 255, 0.095);
      --reveal-edge: rgba(255, 255, 255, 0.18);
    }
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "Outfit", "Segoe UI", -apple-system, sans-serif;
    background: var(--bg-content); color: var(--text);
    height: 100vh; display: flex; overflow: hidden; user-select: none;
  }
  .sidebar {
    width: 256px; flex-shrink: 0; background: var(--bg-sidebar);
    border-right: 1px solid var(--border); display: flex; flex-direction: column;
    padding: 12px 10px 8px; overflow: hidden;
  }
  .sb-search {
    width: 100%; padding: 6.5px 11px; border-radius: 8px;
    border: 1px solid var(--border); background: var(--bg-input);
    color: var(--text); font-family: inherit; font-size: 13px; outline: none; margin-bottom: 9px;
  }
  .sb-search:focus { border-color: var(--accent); }
  .profile-card {
    display: flex; align-items: center; gap: 10px; padding: 7px 10px;
    border-radius: 10px; cursor: pointer; margin-bottom: 8px;
    border: 1px solid transparent; transition: border-color 0.12s;
    --mx: -999px; --my: -999px;
  }
  .profile-card:hover {
    background: radial-gradient(160px circle at var(--mx) var(--my), var(--reveal-bg), transparent 72%);
    border-color: var(--border);
  }
  .avatar {
    width: 34px; height: 34px; border-radius: 50%; color: #fff;
    display: flex; align-items: center; justify-content: center;
    font-size: 15px; font-weight: 700; flex-shrink: 0;
  }
  .profile-meta { min-width: 0; }
  .profile-name { font-size: 13.5px; font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .profile-sub { font-size: 11px; color: var(--muted); }
  .nav-scroll { flex: 1; overflow-y: auto; min-height: 0; padding-right: 2px; }
  .nav-scroll::-webkit-scrollbar { width: 5px; }
  .nav-scroll::-webkit-scrollbar-track { background: transparent; }
  .nav-scroll::-webkit-scrollbar-thumb { background: var(--border-strong); border-radius: 99px; }
  .nav-group { padding-bottom: 4px; }
  .nav-sep { height: 1px; background: var(--border); margin: 5px 8px; }
  .nav-bottom { flex-shrink: 0; border-top: 1px solid var(--border); padding-top: 6px; margin-top: 4px; }
  .nav-item {
    position: relative;
    display: flex; align-items: center; gap: 11px; padding: 6px 12px;
    border-radius: 999px; cursor: pointer; font-size: 13px; font-weight: 500;
    color: var(--text); margin-bottom: 2px;
    border: 1px solid transparent;
    transition: border-color 0.14s, color 0.14s, background 0.18s, transform 0.12s;
    --mx: -999px; --my: -999px;
  }
  .nav-item:hover {
    background: radial-gradient(150px circle at var(--mx) var(--my), var(--reveal-bg), transparent 72%);
    border-color: var(--reveal-edge);
  }
  .nav-item:active { transform: scale(0.98); }
  .nav-item.active {
    background: var(--accent);
    color: var(--on-accent, #ffffff);
    font-weight: 600;
    border-color: transparent;
    box-shadow: 0 2px 8px var(--accent-soft, rgba(10,132,255,0.28));
  }
  .nav-item.active:hover {
    background: radial-gradient(150px circle at var(--mx) var(--my), rgba(255,255,255,0.22), transparent 72%), var(--accent);
    border-color: rgba(255,255,255,0.28);
  }
  .squircle {
    width: 18px; height: 18px; background: transparent !important; color: inherit;
    display: inline-flex; align-items: center; justify-content: center;
    opacity: 0.9; flex-shrink: 0;
  }
  .dropdown-btn {
    display: inline-flex; align-items: center; gap: 10px;
    background: var(--bg-input); color: var(--text);
    border: 1px solid var(--border-strong); border-radius: 999px;
    padding: 6.5px 15px; font-size: 13px; font-weight: 500;
    font-family: inherit; cursor: pointer; outline: none;
    transition: transform 0.14s, border-color 0.14s;
    --mx: -999px; --my: -999px;
  }
  .dropdown-btn:hover {
    background: radial-gradient(120px circle at var(--mx) var(--my), var(--reveal-bg), transparent 72%), var(--bg-input);
    border-color: var(--reveal-edge);
  }
  .dropdown-btn:active { transform: scale(0.97); }
  .main { flex: 1; overflow-y: auto; padding: 28px 36px 56px; }
  @keyframes paneSlideIn {
    from { opacity: 0; transform: translateY(10px) scale(0.992); }
    to { opacity: 1; transform: translateY(0) scale(1); }
  }
  .pane-anim { animation: paneSlideIn 0.22s cubic-bezier(0.16, 1, 0.3, 1); }
  .pane-header {
    max-width: 740px; margin: 0 auto 20px; display: flex;
    justify-content: space-between; align-items: center;
  }
  .pane-title { font-size: 23px; font-weight: 700; letter-spacing: -0.015em; }
  .pane-sub { font-size: 12.5px; color: var(--muted); margin-top: 2px; }
  .group {
    max-width: 740px; margin: 0 auto 20px;
    background: var(--bg-card); border: 1px solid var(--border);
    border-radius: 12px; overflow: hidden;
  }
  .group-label {
    max-width: 740px; margin: 18px auto 7px; padding-left: 12px;
    font-size: 11.5px; font-weight: 600; color: var(--muted); text-transform: uppercase; letter-spacing: 0.05em;
  }
  .row {
    display: flex; align-items: center; justify-content: space-between;
    gap: 16px; padding: 13px 16px; border-bottom: 1px solid var(--border);
  }
  .row:last-child { border-bottom: none; }
  .row-text { flex: 1; min-width: 0; }
  .row-title { font-size: 13.5px; font-weight: 500; }
  .row-desc { font-size: 12px; color: var(--muted); margin-top: 2px; line-height: 1.4; user-select: text; }

  .switch { position: relative; width: 46px; height: 26px; flex-shrink: 0; cursor: pointer; }
  .switch input { opacity: 0; width: 0; height: 0; }
  .slider {
    position: absolute; inset: 0; background: var(--toggle-off); border-radius: 999px;
    border: 1px solid rgba(255,255,255,0.14);
    box-shadow: inset 0 1px 2px rgba(0,0,0,0.22), inset 0 -1px 1px rgba(255,255,255,0.12);
    backdrop-filter: blur(10px);
    transition: background 0.28s cubic-bezier(0.22, 1, 0.36, 1), box-shadow 0.28s ease;
  }
  .slider:before {
    content: ""; position: absolute; width: 20px; height: 20px; left: 2px; top: 2px;
    background: linear-gradient(160deg, rgba(255,255,255,0.98) 0%, rgba(236,242,252,0.88) 100%);
    border-radius: 999px;
    box-shadow: 0 2px 6px rgba(0,0,0,0.32), inset 0 1px 1px rgba(255,255,255,0.95);
    transition: transform 0.34s cubic-bezier(0.34, 1.48, 0.64, 1), width 0.16s cubic-bezier(0.22, 1, 0.36, 1);
  }
  .switch:active .slider:before { width: 26px; }
  .switch:active input:checked + .slider:before { transform: translateX(14px); }
  .switch input:checked + .slider {
    background: linear-gradient(180deg, rgba(255,255,255,0.22), rgba(0,0,0,0.06)), var(--toggle-on);
    box-shadow: 0 0 12px rgba(52, 199, 89, 0.36), inset 0 1px 1px rgba(255,255,255,0.32);
  }
  .switch input:checked + .slider:before { transform: translateX(20px); }

  select, input[type="text"], textarea {
    background: var(--bg-input); color: var(--text);
    border: 1px solid var(--border-strong); border-radius: 10px;
    padding: 6px 12px; font-size: 13px; font-family: inherit; outline: none;
  }
  select:focus, input[type="text"]:focus, textarea:focus { border-color: var(--accent); }
  textarea { width: 100%; min-height: 105px; font-family: Consolas, monospace; font-size: 12px; resize: vertical; user-select: text; }
  .btn {
    border: 1px solid var(--border-strong); background: var(--bg-input); color: var(--text);
    padding: 6.5px 15px; border-radius: 999px; font-size: 12.5px; font-weight: 500; cursor: pointer; font-family: inherit;
    transition: transform 0.14s, border-color 0.14s;
    --mx: -999px; --my: -999px;
  }
  .btn:hover {
    background: radial-gradient(120px circle at var(--mx) var(--my), var(--reveal-bg), transparent 72%), var(--bg-input);
    border-color: var(--reveal-edge);
  }
  .btn:active { transform: scale(0.97); }
  .btn-primary { background: var(--accent); color: var(--on-accent, #fff); border-color: transparent; }
  .btn-primary:hover {
    background: radial-gradient(120px circle at var(--mx) var(--my), rgba(255,255,255,0.22), transparent 72%), var(--accent);
    border-color: rgba(255,255,255,0.28);
  }
  .btn-danger { background: rgba(255,59,48,0.12); color: var(--danger); border-color: rgba(255,59,48,0.3); }
  .accent-swatches { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
  .accent-swatch {
    width: 24px; height: 24px; border-radius: 50%; border: 2px solid transparent;
    cursor: pointer; position: relative; transition: transform 0.16s cubic-bezier(0.34, 1.56, 0.64, 1), box-shadow 0.16s;
  }
  .accent-swatch:hover { transform: scale(1.12); }
  .accent-swatch.active { box-shadow: 0 0 0 2px var(--bg-card), 0 0 0 4px var(--swatch-hex); transform: scale(1.06); }
  .accent-swatch.active:after {
    content: ""; position: absolute; width: 7px; height: 7px; border-radius: 50%;
    background: #fff; top: 50%; left: 50%; transform: translate(-50%, -50%);
    box-shadow: 0 1px 2px rgba(0,0,0,0.35);
  }
  .badge {
    display: inline-block; padding: 2px 8px; border-radius: 999px;
    font-size: 11px; font-weight: 600; background: var(--sidebar-active); color: var(--accent);
  }
  .toolbar-row { display: flex; gap: 8px; flex-wrap: wrap; padding: 12px 16px; border-bottom: 1px solid var(--border); }
  .empty-state { padding: 28px 16px; text-align: center; color: var(--muted); font-size: 13px; }
  .about-hero {
    display: flex; align-items: center; gap: 18px; padding: 22px 20px; border-bottom: 1px solid var(--border);
  }
  .logo-dark { display: none; }
  .logo-light { display: block; }
  @media (prefers-color-scheme: dark) {
    .logo-dark { display: block; }
    .logo-light { display: none; }
  }
  .toast {
    position: fixed; bottom: 18px; right: 24px; background: #1c1c1e; color: #fff;
    padding: 9px 15px; border-radius: 10px; font-size: 12.5px; opacity: 0;
    pointer-events: none; transition: opacity 0.2s; box-shadow: 0 6px 20px rgba(0,0,0,0.3);
  }
  .toast.show { opacity: 1; }
</style>
</head>
<body>
  <aside class="sidebar">
    <input class="sb-search" id="navSearch" type="text" placeholder="Search settings...">
    <div class="profile-card" id="sidebarProfileCard"></div>
    <div class="nav-scroll">
      <div class="nav-group" id="navList"></div>
    </div>
    <div class="nav-bottom" id="navBottom"></div>
  </aside>
  <main class="main" id="mainPane"></main>
  <div class="toast" id="toast"></div>

<script>
let STATE = )HTML" << jsonBootstrap << R"HTML(;
const SYSTEM_ICON_URI = )HTML" << json::dump(json::Value(assets().systemIconDataUri()), 0) << R"HTML(;
const SYMBOLIC_DARK_URI = )HTML" << json::dump(json::Value(assets().symbolicDarkDataUri()), 0) << R"HTML(;
const SYMBOLIC_LIGHT_URI = )HTML" << json::dump(json::Value(assets().symbolicLightDataUri()), 0) << R"HTML(;
const LOGO_DARK_URI = )HTML" << json::dump(json::Value(assets().logoDarkDataUri()), 0) << R"HTML(;
const LOGO_LIGHT_URI = )HTML" << json::dump(json::Value(assets().logoLightDataUri()), 0) << R"HTML(;

const NAV_ITEMS = [
  { id: 'appearance',     label: 'Appearance and behavior', icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9"/><path d="M12 3v18a9 9 0 0 0 0-18z" fill="currentColor" opacity="0.28"/></svg>' },
  { id: 'privacy',        label: 'Privacy and security',    icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/></svg>' },
  { id: 'shields',        label: 'Shields & Adblock',       icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><polygon points="13 2 3 14 12 14 11 22 21 10 12 10 13 2"/></svg>' },
  { id: 'performance',    label: 'Performance',             icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M12 13l4-4"/><path d="M3.34 17a10 10 0 1 1 17.32 0"/></svg>' },
  { id: 'search',         label: 'Search engine',           icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="11" cy="11" r="7"/><line x1="21" y1="21" x2="16.65" y2="16.65"/></svg>' },
  { id: 'defaultbrowser', label: 'Default browser',         icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="4" width="18" height="16" rx="2.5"/><line x1="3" y1="9" x2="21" y2="9"/></svg>' },
  { id: 'startup',        label: 'On startup',              icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M18.36 6.64a9 9 0 1 1-12.73 0"/><line x1="12" y1="2" x2="12" y2="12"/></svg>' },
  { sep: true },
  { id: 'profiles',       label: 'Profiles',                icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M20 21v-2a4 4 0 0 0-4-4H8a4 4 0 0 0-4 4v2"/><circle cx="12" cy="7" r="4"/></svg>' },
  { id: 'extensions',     label: 'Extensions',              icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="3" width="8" height="8" rx="1.5"/><rect x="13" y="3" width="8" height="8" rx="1.5"/><rect x="3" y="13" width="8" height="8" rx="1.5"/><rect x="13" y="13" width="8" height="8" rx="1.5"/></svg>' },
  { id: 'bookmarks',      label: 'Bookmarks',               icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><polygon points="12 2 15.09 8.26 22 9.27 17 14.14 18.18 21.02 12 17.77 5.82 21.02 7 14.14 2 9.27 8.91 8.26 12 2"/></svg>' },
  { id: 'history',        label: 'History',                 icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9"/><polyline points="12 7 12 12 15.5 14"/></svg>' },
  { id: 'languages',      label: 'Languages',               icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M5 8l6 6"/><path d="M4 14l6-6 2-3"/><path d="M2 5h12"/><path d="M7 2h1"/><path d="M22 22l-5-10-5 10"/><path d="M14 18h6"/></svg>' },
  { id: 'downloads',      label: 'Downloads',               icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4"/><polyline points="7 10 12 15 17 10"/><line x1="12" y1="15" x2="12" y2="3"/></svg>' },
  { id: 'accessibility',  label: 'Accessibility',           icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="4.5" r="1.5"/><path d="M5 8h14"/><path d="M12 8v5"/><path d="M12 13l-3 8"/><path d="M12 13l3 8"/></svg>' },
  { id: 'system',         label: 'System',                  icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M14.7 6.3a1 1 0 0 0 0 1.4l1.6 1.6a1 1 0 0 0 1.4 0l3.77-3.77a6 6 0 0 1-7.94 7.94l-6.91 6.91a2.12 2.12 0 0 1-3-3l6.91-6.91a6 6 0 0 1 7.94-7.94l-3.76 3.76z"/></svg>' },
  { id: 'reset',          label: 'Reset settings',          icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><polyline points="1 4 1 10 7 10"/><path d="M3.51 15a9 9 0 1 0 2.13-9.36L1 10"/></svg>' },
];
const ABOUT_ITEM = { id: 'about', label: 'About Lynxion', icon: '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9"/><line x1="12" y1="16" x2="12" y2="12"/><line x1="12" y1="8" x2="12.01" y2="8"/></svg>' };
let newProfAccentVal = '#3b82f6';
const SELECT_META = {
  selSearchEngine: {
    key: 'searchEngine', valueType: 'string',
    options: [
      { value: 'duckduckgo', label: 'DuckDuckGo' },
      { value: 'brave', label: 'Brave Search' },
      { value: 'startpage', label: 'Startpage' },
      { value: 'google', label: 'Google' },
      { value: 'bing', label: 'Bing' }
    ]
  },
  selLightUi: {
    key: 'themeMode', valueType: 'string',
    options: [
      { value: 'dark', label: 'Dark' },
      { value: 'light', label: 'Light' },
      { value: 'system', label: 'System' }
    ]
  },
  selFontFamily: {
    key: 'defaultFontFamily', valueType: 'string',
    options: [
      { value: 'system', label: 'System Web Default (Recommended)' },
      { value: 'Segoe UI', label: 'Segoe UI' },
      { value: 'Arial', label: 'Arial' },
      { value: 'Georgia', label: 'Georgia' }
    ]
  },
  selBrowserEngine: {
    key: 'browserEngine', valueType: 'string',
    options: [
      { value: 'webkit', label: 'WebKit (Default Privacy Engine)' },
      { value: 'chromium', label: 'Chromium (Edge WebView2)' },
      { value: 'gecko', label: 'Gecko (Firefox Compatibility / Runtime)' }
    ]
  },
  selMinFont: {
    key: 'minimumFontSize', valueType: 'int',
    options: [
      { value: '0', label: 'None' },
      { value: '9', label: '9 px' },
      { value: '11', label: '11 px' },
      { value: '13', label: '13 px' },
      { value: '15', label: '15 px' }
    ]
  },
  selDefaultZoom: {
    key: 'defaultPageZoom', valueType: 'float',
    options: [
      { value: '0.9', label: '90%' },
      { value: '1', label: '100%' },
      { value: '1.1', label: '110%' },
      { value: '1.25', label: '125%' },
      { value: '1.5', label: '150%' }
    ]
  },
  selCookiePolicy: {
    key: 'cookiePolicy', valueType: 'string',
    options: [
      { value: 'third_party_blocked', label: 'Block Third-Party Cookies' },
      { value: 'allow_all', label: 'Allow All Cookies' },
      { value: 'block_all', label: 'Block All Cookies' }
    ]
  },
  selAdblockLevel: {
    key: 'adblockLevel', valueType: 'string',
    options: [
      { value: 'standard', label: 'Standard (Brave + EasyList)' },
      { value: 'aggressive', label: 'Aggressive (uBlock Strict)' },
      { value: 'off', label: 'Disabled' }
    ]
  },
  newProfColor: {
    key: '', valueType: 'string',
    options: [
      { value: '#3b82f6', label: 'Blue' },
      { value: '#8b5cf6', label: 'Purple' },
      { value: '#10b981', label: 'Emerald' },
      { value: '#f97316', label: 'Orange' },
      { value: '#ec4899', label: 'Pink' }
    ]
  },
  selStartupMode: {
    key: 'restoreSessionOnStartup', valueType: 'string',
    options: [
      { value: 'newtab', label: 'Open the New Tab page' },
      { value: 'restore', label: 'Continue where you left off' }
    ]
  },
  selLanguage: {
    key: 'preferredLanguage', valueType: 'string',
    options: [
      { value: 'en-US', label: 'English (United States)' },
      { value: 'en-GB', label: 'English (United Kingdom)' },
      { value: 'es-ES', label: 'Espa\u00f1ol' },
      { value: 'fr-FR', label: 'Fran\u00e7ais' },
      { value: 'de-DE', label: 'Deutsch' },
      { value: 'ja-JP', label: '\u65e5\u672c\u8a9e' }
    ]
  }
};
function dropdownBtnHtml(id, currentVal) {
  const meta = SELECT_META[id];
  const cur = String(currentVal);
  const found = (meta && meta.options.find(o => o.value === cur)) || (meta && meta.options[0]) || { value: cur, label: cur };
  return `<button type="button" class="dropdown-btn" id="${id}" data-menu-id="${id}" data-current="${esc(cur)}"><span>${esc(found.label)}</span><span style="opacity:0.7;font-size:11px;">&#9662;</span></button>`;
}
window.__lynxionApplySelect = function(menuId, value, label, snapObj) {
  if (snapObj && snapObj.settings) STATE = snapObj;
  if (menuId === 'newProfColor') {
    newProfAccentVal = value;
    const btn = document.getElementById('newProfColor');
    if (btn) {
      btn.dataset.current = value;
      btn.querySelector('span').textContent = label;
    }
    return;
  }
  renderAll();
  showToast('Saved');
};

let currentSection = (STATE.initialSection && STATE.initialSection !== 'general') ? STATE.initialSection : 'appearance';
let lastRenderedSection = '';
let navFilter = '';

const ACCENT_OPTIONS = [
  { id: 'blue',     label: 'Blue',     dark: '#0a84ff', light: '#007aff', onAccent: '#ffffff' },
  { id: 'purple',   label: 'Purple',   dark: '#bf5af2', light: '#9333ea', onAccent: '#ffffff' },
  { id: 'pink',     label: 'Pink',     dark: '#ff375f', light: '#db2777', onAccent: '#ffffff' },
  { id: 'red',      label: 'Red',      dark: '#ff453a', light: '#dc2626', onAccent: '#ffffff' },
  { id: 'orange',   label: 'Orange',   dark: '#ff9f0a', light: '#ea580c', onAccent: '#ffffff' },
  { id: 'yellow',   label: 'Yellow',   dark: '#ffd60a', light: '#ca8a04', onAccent: '#18181b' },
  { id: 'green',    label: 'Green',    dark: '#30d158', light: '#16a34a', onAccent: '#ffffff' },
  { id: 'graphite', label: 'Graphite', dark: '#98989d', light: '#6e6e73', onAccent: '#ffffff' }
];

function applyAccentVars() {
  const s = STATE.settings || {};
  const isLight = !!s.lightUi;
  const opt = ACCENT_OPTIONS.find(a => a.id === (s.accentColor || 'blue')) || ACCENT_OPTIONS[0];
  const hex = isLight ? opt.light : opt.dark;
  const r = parseInt(hex.slice(1, 3), 16), g = parseInt(hex.slice(3, 5), 16), b = parseInt(hex.slice(5, 7), 16);
  const root = document.documentElement.style;
  root.setProperty('--accent', hex);
  root.setProperty('--accent-soft', `rgba(${r},${g},${b},0.20)`);
  root.setProperty('--sidebar-active', `rgba(${r},${g},${b},0.16)`);
  root.setProperty('--toggle-on', hex);
  root.setProperty('--on-accent', (isLight && opt.id === 'yellow') ? '#ffffff' : opt.onAccent);
  if (s.accentTint) {
    document.body.style.background = `radial-gradient(880px circle at 78% 14%, rgba(${r},${g},${b},${isLight ? 0.14 : 0.17}), transparent 66%), var(--bg-content)`;
    const sb = document.querySelector('.sidebar');
    if (sb) sb.style.background = `linear-gradient(180deg, rgba(${r},${g},${b},${isLight ? 0.10 : 0.13}), transparent 48%), var(--bg-sidebar)`;
  } else {
    document.body.style.background = '';
    const sb = document.querySelector('.sidebar');
    if (sb) sb.style.background = '';
  }
}

function showToast(msg) {
  const t = document.getElementById('toast');
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(window.__toastTimer);
  window.__toastTimer = setTimeout(() => t.classList.remove('show'), 2200);
}

async function sendIpc(payload) {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    const resp = await window.webkit.messageHandlers.lynxion.postMessage(payload);
    if (typeof resp === 'string' && resp.startsWith('{')) {
      try {
        const parsed = JSON.parse(resp);
        if (parsed.settings) STATE = parsed;
      } catch (_) {}
    }
    return resp;
  }
  return null;
}

async function updateSetting(key, val) {
  STATE.settings[key] = val;
  await sendIpc({ type: 'updateSettings', patch: { [key]: val } });
  renderAll();
  showToast('Saved');
}

function esc(s) {
  return String(s || '').replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;');
}

function renderSidebar() {
  const prof = (STATE.profiles || []).find(p => p.id === STATE.activeProfileId) || (STATE.profiles && STATE.profiles[0]) || { name: 'Personal', avatarText: 'P', accentHex: '#3b82f6' };
  const pCard = document.getElementById('sidebarProfileCard');
  pCard.innerHTML = `
    <div class="avatar" style="background:${esc(prof.accentHex)}">${esc(prof.avatarText)}</div>
    <div class="profile-meta">
      <div class="profile-name">${esc(prof.name)}</div>
      <div class="profile-sub">Lynxion v${esc(STATE.version || '0.0.97')} ${STATE.incognito ? 'Incognito' : 'Profile'}</div>
    </div>
  `;
  pCard.onclick = () => { currentSection = 'profiles'; renderAll(); };

  const list = document.getElementById('navList');
  const q = navFilter.toLowerCase();
  const extEnabled = !!(STATE.settings && STATE.settings.extensionsEnabled);
  const filtered = NAV_ITEMS.filter(item => {
    if (item.sep) return !q;
    if (item.id === 'extensions' && !extEnabled) return false;
    return !q || item.label.toLowerCase().includes(q);
  });
  list.innerHTML = filtered.map(item => item.sep
    ? `<div class="nav-sep"></div>`
    : `<div class="nav-item ${currentSection === item.id ? 'active' : ''}" data-sec="${item.id}">
        <span class="squircle">${item.icon}</span>
        <span>${item.label}</span>
      </div>`
  ).join('');

  const bottom = document.getElementById('navBottom');
  const showAbout = !q || ABOUT_ITEM.label.toLowerCase().includes(q);
  bottom.style.display = showAbout ? 'block' : 'none';
  bottom.innerHTML = showAbout ? `
    <div class="nav-item ${currentSection === ABOUT_ITEM.id ? 'active' : ''}" data-sec="${ABOUT_ITEM.id}">
      <span class="squircle">${ABOUT_ITEM.icon}</span>
      <span>${ABOUT_ITEM.label}</span>
    </div>` : '';

  for (const el of document.querySelectorAll('.nav-item[data-sec]')) {
    el.onclick = () => {
      currentSection = el.dataset.sec;
      renderAll();
    };
  }
}

function toggleRow(key, title, desc) {
  const checked = !!STATE.settings[key];
  return `
    <div class="row">
      <div class="row-text">
        <div class="row-title">${title}</div>
        <div class="row-desc">${desc}</div>
      </div>
      <label class="switch">
        <input type="checkbox" data-setting="${key}" ${checked ? 'checked' : ''}>
        <span class="slider"></span>
      </label>
    </div>
  `;
}
)HTML";
    html << R"HTML(
function renderMain() {
  const main = document.getElementById('mainPane');
  const s = STATE.settings;
  let html = '';

  if (currentSection === 'general' || currentSection === 'appearance') {
    html = `
      <div class="pane-header"><div><div class="pane-title">Appearance and behavior</div><div class="pane-sub">Theme, toolbar buttons, typography, and rendering scale</div></div></div>
      <div class="group-label">Theme</div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Browser Appearance</div>
            <div class="row-desc">Web pages follow the selected appearance or your Windows system theme</div>
          </div>
          ${dropdownBtnHtml('selLightUi', s.themeMode || (s.lightUi ? 'light' : 'dark'))}
        </div>
        <div class="row">
          <div class="row-text">
            <div class="row-title">Accent Color</div>
            <div class="row-desc">macOS-inspired tint for active sidebar pills, toggles, buttons, and tabs</div>
          </div>
          <div class="accent-swatches">
            ${ACCENT_OPTIONS.map(a => {
              const hex = s.lightUi ? a.light : a.dark;
              const isAct = (s.accentColor || 'blue') === a.id;
              return `<button type="button" class="accent-swatch ${isAct ? 'active' : ''}" data-accent="${a.id}" title="${a.label}" style="background:${hex};--swatch-hex:${hex};"></button>`;
            }).join('')}
          </div>
        </div>
        ${s.multiEngineSwitching ? `
        <div class="row">
          <div class="row-text">
            <div class="row-title">Default Web Engine</div>
            <div class="row-desc">Switch web views between WebKit, Chromium (WebView2), and Gecko (Firefox engine)</div>
          </div>
          ${dropdownBtnHtml('selBrowserEngine', s.browserEngine || 'webkit')}
        </div>
        <div class="toolbar-row" style="flex-direction:column;align-items:stretch;gap:8px;">
          <div style="display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;">
            <span style="font-size:13px;font-weight:500;">Per-Site Engine Rules (e.g. youtube.com=gecko)</span>
            <div style="display:flex;gap:6px;">
              <button class="btn" id="btnPresetYtGecko">Gecko for YouTube</button>
              <button class="btn btn-primary" id="btnSaveSiteEngines">Save Rules</button>
            </div>
          </div>
          <textarea id="txtSiteEngineRules" placeholder="youtube.com=gecko&#10;discord.com=chromium" style="min-height:66px;">${esc(s.siteEngineRules || '')}</textarea>
        </div>` : ''}
      </div>
      <div class="group-label">Toolbar &amp; Tabs</div>
      <div class="group">
        ${toggleRow('showHomeButton', 'Show Home Button in Toolbar', 'Displays the Home button next to Back, Forward, and Reload on the top-left (hidden and disabled by default)')}
        ${toggleRow('pinDownloadsButton', 'Pin Downloads Icon in Titlebar', 'Keep the Downloads shelf icon always visible beside your profile chip (hidden by default until a download starts)')}
        ${toggleRow('oneLineUi', 'One-line UI', 'Compacts titlebar controls, omnibox, and open tabs into one unified header row')}
        ${toggleRow('accentTint', 'Accent Tint Chrome', 'Tints the browser chrome, New Tab page, and Settings backdrop with your selected accent color')}
        ${toggleRow('showTabFavicons', 'Show Website Favicons on Tabs', 'Display crisp site icons beside tab titles')}
        ${toggleRow('compactBar', 'Helium Compact Header Mode', 'Reduces toolbar padding for a sleeker, distraction-free frame')}
        ${toggleRow('showBookmarksBar', 'Show Chrome Bookmarks Bar', 'Pin quick bookmark chips below the header bar')}
        <div class="row">
          <div class="row-text">
            <div class="row-title">Vertical Tabs (Experiment)</div>
            <div class="row-desc">Vertical Tabs is now available as a flag under <a href="lynxion://experiments" style="color:var(--accent);text-decoration:none;font-weight:500;">lynxion://experiments</a></div>
          </div>
          <a class="btn" href="lynxion://experiments" style="text-decoration:none;">Open Experiments</a>
        </div>
      </div>
      <div class="group-label">Typography &amp; Page Rendering</div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Web Page Default Font</div>
            <div class="row-desc">Standard font preference for web content (System Default preserves websites&rsquo; own fonts)</div>
          </div>
          ${dropdownBtnHtml('selFontFamily', (!s.defaultFontFamily||s.defaultFontFamily==='Outfit') ? 'system' : s.defaultFontFamily)}
        </div>
        <div class="row">
          <div class="row-text">
            <div class="row-title">Minimum Font Size</div>
            <div class="row-desc">Prevents unreadable tiny body text across web pages</div>
          </div>
          ${dropdownBtnHtml('selMinFont', s.minimumFontSize || 0)}
        </div>
        <div class="row">
          <div class="row-text">
            <div class="row-title">Default Page Zoom</div>
            <div class="row-desc">Initial zoom factor applied to new tabs</div>
          </div>
          ${dropdownBtnHtml('selDefaultZoom', Math.abs((s.defaultPageZoom||1)-0.9)<0.05?'0.9':(Math.abs((s.defaultPageZoom||1)-1.1)<0.05?'1.1':(Math.abs((s.defaultPageZoom||1)-1.25)<0.05?'1.25':(Math.abs((s.defaultPageZoom||1)-1.5)<0.05?'1.5':'1'))))}
        </div>
        ${toggleRow('loadsImages', 'Load Images Automatically', 'Automatically load photos and media on web pages')}
        ${toggleRow('smoothScrolling', 'Smooth Scrolling', 'Enable fluid wheel/trackpad scrolling in WebKit')}
      </div>
    `;
  } else if (currentSection === 'privacy') {
    html = `
      <div class="pane-header"><div><div class="pane-title">Privacy and security</div><div class="pane-sub">Persistent site data &amp; cookies enabled by default with LibreWolf/Firefox hardening</div></div></div>
      <div class="group-label">Cookies &amp; Site Data</div>
      <div class="group">
        ${toggleRow('saveCookiesAndData', 'Save Cookies &amp; Site Data', 'Stores cookies, logins, LocalStorage, and IndexedDB per profile across restarts (enabled by default)')}
        <div class="row">
          <div class="row-text">
            <div class="row-title">Cookie Policy</div>
            <div class="row-desc">Control cross-site tracking cookies while keeping logins working</div>
          </div>
          ${dropdownBtnHtml('selCookiePolicy', s.cookiePolicy || 'third_party_blocked')}
        </div>
        ${toggleRow('clearOnExit', 'Clear Cookies &amp; Cache on Exit', 'LibreWolf mode: purge session storage automatically when closing the browser')}
      </div>
      <div class="group-label">Network &amp; Tracking Protection</div>
      <div class="group">
        ${toggleRow('httpsOnlyMode', 'HTTPS-Only Mode', 'Automatically upgrades http:// navigations to https:// (except localhost)')}
        ${toggleRow('stripTrackingParams', 'Strip Tracking Parameters (Clean URLs)', 'Removes utm_*, fbclid, gclid, igshid, and mc_* tokens from links &amp; navigations')}
        ${toggleRow('referrerTrimming', 'Strict Referrer Trimming', 'Limits cross-origin Referer leakage via injected document-start referrer policy')}
        ${toggleRow('blockPingAndBeacon', 'Block Hyperlink Auditing &amp; Beacons', 'Disables &lt;a ping&gt; tracking attributes and navigator.sendBeacon telemetry')}
        ${toggleRow('doNotTrack', 'Send Global Privacy Control &amp; Do Not Track', 'Exposes navigator.globalPrivacyControl = true and DNT = 1')}
      </div>
      <div class="group-label">Fingerprinting &amp; Sensor Hardening</div>
      <div class="group">
        ${toggleRow('resistFingerprinting', 'Resist Fingerprinting', 'Normalizes hardwareConcurrency, canvas readout, and WebGL renderer strings')}
        ${toggleRow('blockWebRTCLeak', 'Prevent WebRTC IP Leaks', 'Forces RTCPeerConnection relay transport policy to protect local/LAN IP')}
        ${toggleRow('spoofTimezoneUtc', 'Spoof Timezone to UTC', 'Reports UTC timezone offset and Intl resolvedOptions().timeZone = UTC to scripts')}
        ${toggleRow('blockBatteryAndSensors', 'Block Battery, Gamepad &amp; Motion Sensors', 'Disables Battery Status API, Web Gamepads, media device probes, and orientation sensors')}
        ${toggleRow('javascriptEnabled', 'Enable JavaScript', 'Allow pages to execute scripts (disable for strict read-only hardening)')}
      </div>
      <div class="group-label">Encrypted Vault (Passwords &amp; Addresses)</div>
      <div class="group">
        ${toggleRow('savePasswords', 'Save Passwords (DPAPI Encrypted)', 'Encrypts saved credentials locally with Windows DPAPI CryptProtectData (disabled automatically in Incognito)')}
        <div class="toolbar-row">
          <input type="text" id="pwOrigin" placeholder="Site (e.g. github.com)" style="flex:1;min-width:120px;">
          <input type="text" id="pwUser" placeholder="Username" style="flex:1;min-width:100px;">
          <input type="text" id="pwPass" placeholder="Password" style="flex:1;min-width:100px;">
          <button class="btn btn-primary" id="btnAddPw">Save Password</button>
        </div>
        ${(STATE.savedPasswords || []).map(p => `
          <div class="row">
            <div class="row-text"><div class="row-title">${esc(p.origin)} &middot; ${esc(p.username)}</div><div class="row-desc">&bull;&bull;&bull;&bull;&bull;&bull;&bull;&bull; (DPAPI protected &middot; ${esc(p.createdAt)})</div></div>
            <button class="btn btn-danger" data-del-pw="${esc(p.id)}">Remove</button>
          </div>
        `).join('')}
        ${toggleRow('saveAddresses', 'Save Addresses (DPAPI Encrypted)', 'Encrypts saved shipping and contact addresses locally in addresses.vault')}
        <div class="toolbar-row">
          <input type="text" id="adName" placeholder="Full Name" style="flex:1;min-width:110px;">
          <input type="text" id="adStreet" placeholder="Street Address" style="flex:1;min-width:140px;">
          <input type="text" id="adEmail" placeholder="Email / Phone" style="flex:1;min-width:110px;">
          <button class="btn" id="btnAddAddr">Save Address</button>
        </div>
        ${(STATE.savedAddresses || []).map(a => `
          <div class="row">
            <div class="row-text"><div class="row-title">${esc(a.name)}</div><div class="row-desc">${esc(a.street)} ${esc(a.email)} (DPAPI protected)</div></div>
            <button class="btn btn-danger" data-del-addr="${esc(a.id)}">Remove</button>
          </div>
        `).join('')}
      </div>
      <div class="group-label">Clear Browsing Data</div>
      <div class="group">
        <div class="toolbar-row">
          <button class="btn" id="btnClearHistory">Clear History</button>
          <button class="btn" id="btnClearCookies">Clear Cookies</button>
          <button class="btn btn-danger" id="btnClearAllData">Clear All Profile Site Data</button>
        </div>
      </div>
    `;
  } else if (currentSection === 'performance') {
)HTML";
    html << R"HTML(
    html = `
      <div class="pane-header"><div><div class="pane-title">Performance</div><div class="pane-sub">Memory efficiency, background tab scheduling, and speculative loading</div></div></div>
      <div class="group-label">Memory &amp; Speed</div>
      <div class="group">
        ${toggleRow('backgroundTabThrottling', 'Throttle Inactive Background Tabs', 'Lowers background timer priority on hidden tabs to keep foreground pages fast')}
        ${toggleRow('liquidGlass', 'Liquid Glass UI &amp; Acrylic Blur', 'Applies translucent frosted glass chrome, blurred popups, and OS acrylic backdrop effects')}
        ${toggleRow('dnsPrefetch', 'Preload Pages &amp; Speculative DNS (Low Privacy)', 'Allows pre-resolving hovered links; disabled by default for stricter privacy')}
        ${toggleRow('smoothScrolling', 'Smooth Scrolling', 'Enable fluid wheel and trackpad inertia in WebKit')}
      </div>
    `;
  } else if (currentSection === 'search') {
    html = `
      <div class="pane-header"><div><div class="pane-title">Search engine</div><div class="pane-sub">Omnibox default provider for address bar searches and lynxion://newtab</div></div></div>
      <div class="group-label">Address Bar Search</div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Default Search Engine</div>
            <div class="row-desc">Used whenever you search from the centered pill or the New Tab page</div>
          </div>
          ${dropdownBtnHtml('selSearchEngine', s.searchEngine || 'duckduckgo')}
        </div>
        ${toggleRow('searchSuggestions', 'Live Search Suggestions', 'Show instant autocomplete suggestions from your search engine in the centered Omnibox')}
      </div>
    `;
  } else if (currentSection === 'defaultbrowser') {
    html = `
      <div class="pane-header"><div><div class="pane-title">Default browser</div><div class="pane-sub">Make Lynxion your default web browser on Windows</div></div></div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Set Lynxion as Default</div>
            <div class="row-desc">Registers HTTP/HTTPS URL associations and opens Windows Default Apps</div>
          </div>
          <button class="btn btn-primary" id="btnMakeDefaultBrowser">Make default</button>
        </div>
      </div>
    `;
  } else if (currentSection === 'startup') {
    html = `
      <div class="pane-header"><div><div class="pane-title">On startup</div><div class="pane-sub">Choose what Lynxion displays when launched</div></div></div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Startup Behavior</div>
            <div class="row-desc">Open a fresh New Tab or restore open tabs from your previous session</div>
          </div>
          ${dropdownBtnHtml('selStartupMode', s.restoreSessionOnStartup ? 'restore' : 'newtab')}
        </div>
        ${toggleRow('restoreSessionOnStartup', 'Continue Where You Left Off', 'Automatically reopens your previous tabs on launch')}
      </div>
    `;
  } else if (currentSection === 'shields') {
    html = `
      <div class="pane-header">
        <div><div class="pane-title">Shields &amp; Adblock</div><div class="pane-sub">Brave Shields + Opera Adblocker + uBlock Origin multi-layer protection</div></div>
        <span class="badge">${STATE.totalBlockedAds || 0} blocked &middot; ${STATE.adblockRuleCount || 0} rules</span>
      </div>
      <div class="group-label">Shield Engine</div>
      <div class="group">
        ${toggleRow('adblockEnabled', 'Enable Lynxion Shields', 'Blocks ads, trackers, popups, and cryptominers at both network and DOM levels')}
        <div class="row">
          <div class="row-text">
            <div class="row-title">Blocking Aggressiveness</div>
            <div class="row-desc">Standard balances compatibility; Aggressive blocks subdomains and consent overlays</div>
          </div>
          ${dropdownBtnHtml('selAdblockLevel', s.adblockLevel || 'standard')}
        </div>
        ${toggleRow('cosmeticFiltering', 'Cosmetic Element Hiding', 'Collapses ad containers, Taboola/Outbrain feeds, and sponsored cards')}
        ${toggleRow('antiAdblockDefusal', 'Anti-Adblock Scriptlet Defusal', 'Neutralizes bait checks like adsbygoogle/canRunAds probes')}
        ${toggleRow('trackerAndCnameBlocking', 'Tracker &amp; Telemetry Blocking (EasyPrivacy)', 'Blocks analytics, beacons, and CNAME-cloaked trackers')}
        ${toggleRow('popupAndRedirectBlocking', 'Block Ad Popups &amp; Redirects', 'Prevents ad networks from opening new tabs or popunders')}
      </div>
      <div class="group-label">Per-Site Shields Allowlist (Paused Sites)</div>
      <div class="group">
        <div class="row" style="flex-direction:column;align-items:stretch;">
          <div class="row-desc" style="margin-bottom:8px;">One hostname per line (e.g. <code>example.com</code>) where Shields are paused.</div>
          <textarea id="txtPausedHosts" style="min-height:72px;" placeholder="No sites paused...">${esc(s.shieldsPausedHosts)}</textarea>
          <div style="margin-top:10px;display:flex;justify-content:flex-end;">
            <button class="btn btn-primary" id="btnSavePaused">Save Paused Sites</button>
          </div>
        </div>
      </div>
      <div class="group-label">Custom uBlock Origin / ABP Filter Rules</div>
      <div class="group">
        <div class="row" style="flex-direction:column;align-items:stretch;">
          <div class="row-desc" style="margin-bottom:8px;">Supports <code>||domain.com^</code>, <code>@@||allow.com^</code>, <code>##.ad-banner</code>, and <code>example.com##.promo</code></div>
          <textarea id="txtCustomFilters" placeholder="! Add custom uBlock Origin filter rules here...">${esc(s.customFilters)}</textarea>
          <div style="margin-top:10px;display:flex;justify-content:flex-end;">
            <button class="btn btn-primary" id="btnSaveFilters">Apply Custom Filters</button>
          </div>
        </div>
      </div>
    `;
  } else if (currentSection === 'profiles') {
    const profs = STATE.profiles || [];
    html = `
      <div class="pane-header"><div><div class="pane-title">Profiles</div><div class="pane-sub">Isolated cookies, storage, bookmarks, history, extensions, and settings per profile</div></div></div>
      <div class="group-label">Available Profiles</div>
      <div class="group">
        ${profs.map(p => `
          <div class="row">
            <div class="avatar" style="width:32px;height:32px;font-size:14px;background:${esc(p.accentHex)}">${esc(p.avatarText)}</div>
            <div class="row-text">
              <div class="row-title">${esc(p.name)} ${p.id === STATE.activeProfileId ? '<span class="badge" style="margin-left:6px;">Active</span>' : ''}</div>
              <div class="row-desc">ID: ${esc(p.id)}</div>
            </div>
            <div style="display:flex;gap:6px;">
              ${p.id !== STATE.activeProfileId ? `<button class="btn btn-primary" data-switch-prof="${esc(p.id)}">Switch</button>` : ''}
              ${p.id !== STATE.activeProfileId && profs.length > 1 ? `<button class="btn btn-danger" data-del-prof="${esc(p.id)}">Delete</button>` : ''}
            </div>
          </div>
        `).join('')}
      </div>
      <div class="group-label">Create New Profile</div>
      <div class="group">
        <div class="toolbar-row">
          <input type="text" id="newProfName" placeholder="Profile name (e.g. Work, Research)" style="flex:1;min-width:180px;">
          <input type="text" id="newProfAvatar" placeholder="Initial (W)" maxlength="2" style="width:82px;text-align:center;">
          ${dropdownBtnHtml('newProfColor', newProfAccentVal)}
          <button class="btn btn-primary" id="btnCreateProfile">Create Profile</button>
        </div>
      </div>
    `;
  } else if (currentSection === 'extensions') {
)HTML";
    html << R"HTML(
    const exts = STATE.extensions || [];
    html = !s.extensionsEnabled ? `
      <div class="pane-header">
        <div><div class="pane-title">Extensions (Experiment Disabled)</div><div class="pane-sub">Enable Experimental Chrome Extensions under lynxion://experiments to load and manage extensions</div></div>
        <a class="btn btn-primary" href="lynxion://experiments" style="text-decoration:none;">Open Experiments</a>
      </div>
      <div class="group">
        <div class="empty-state">Extension support is hidden while disabled. Enable <strong>Experimental Chrome Extensions</strong> at <a href="lynxion://experiments" style="color:var(--accent);text-decoration:none;">lynxion://experiments</a>.</div>
      </div>
    ` : `
      <div class="pane-header">
        <div><div class="pane-title">Extensions &amp; Add-ons (Experimental)</div><div class="pane-sub">Chrome MV2/MV3 &amp; Firefox Add-ons (.xpi) shared compatibility runtime</div></div>
        <div style="display:flex;gap:8px;">
          <button class="btn" id="btnPickXpi">Install .xpi Add-on...</button>
          <button class="btn btn-primary" id="btnPickExt">Load Unpacked...</button>
        </div>
      </div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Extension Stores &amp; Firefox Add-ons</div>
            <div class="row-desc">Extensions (${s.extensionsEnabled ? 'On' : 'Off'}) &middot; Chrome Web Store (${s.chromeWebStoreSupport ? 'On' : 'Off'}) &middot; Firefox Add-ons (${s.firefoxAddonsEnabled ? 'On' : 'Off'}) in <a href="lynxion://experiments" style="color:var(--accent);text-decoration:none;font-weight:500;">lynxion://experiments</a>.</div>
          </div>
          <a class="btn" href="lynxion://experiments" style="text-decoration:none;">Open Experiments</a>
        </div>
        <div class="toolbar-row">
          <input type="text" id="txtExtFolder" placeholder="Or paste unpacked extension folder path (containing manifest.json)..." style="flex:1;">
          <button class="btn" id="btnInstallExtPath">Load Path</button>
        </div>
      </div>
      <div class="group-label">Installed Extensions (${exts.length})</div>
      <div class="group">
        ${exts.length === 0 ? '<div class="empty-state">No unpacked Chrome extensions loaded yet. Click "Load Unpacked..." to choose an extension directory containing manifest.json.</div>' : exts.map(e => `
          <div class="row">
            <div class="row-text">
              <div class="row-title">${esc(e.name)} <span class="badge">${e.sourceType === 'firefox' ? 'Firefox Add-on' : 'Chrome'} &middot; v${esc(e.version)} &middot; MV${e.manifestVersion}</span></div>
              <div class="row-desc">${esc(e.description || e.folderPath)} &middot; ${e.contentScriptCount} content script(s)</div>
            </div>
            <div style="display:flex;gap:6px;align-items:center;">
              ${e.hasPopup ? `<button class="btn" data-open-ext-pop="${esc(e.id)}">Popup</button>` : ''}
              <button class="btn" data-reload-ext="${esc(e.id)}">Reload</button>
              <button class="btn btn-danger" data-rm-ext="${esc(e.id)}">Remove</button>
              <label class="switch">
                <input type="checkbox" data-toggle-ext="${esc(e.id)}" ${e.enabled ? 'checked' : ''}>
                <span class="slider"></span>
              </label>
            </div>
          </div>
        `).join('')}
      </div>
    `;
  } else if (currentSection === 'bookmarks') {
    const bms = STATE.bookmarks || [];
    html = `
      <div class="pane-header"><div><div class="pane-title">Bookmarks</div><div class="pane-sub">Saved sites for the active profile</div></div></div>
      <div class="group">
        ${bms.length === 0 ? '<div class="empty-state">No bookmarks yet. Click the star icon in the omnibox or press Ctrl+D to bookmark a page.</div>' : bms.map(b => `
          <div class="row">
            <div class="row-text">
              <div class="row-title"><a href="${esc(b.url)}" style="color:var(--text);text-decoration:none;">${esc(b.title)}</a></div>
              <div class="row-desc">${esc(b.url)}</div>
            </div>
            <button class="btn btn-danger" data-del-bm="${esc(b.url)}">Delete</button>
          </div>
        `).join('')}
      </div>
    `;
  } else if (currentSection === 'history') {
    const hist = STATE.history || [];
    html = `
      <div class="pane-header">
        <div><div class="pane-title">History</div><div class="pane-sub">Visited pages in this profile</div></div>
        <button class="btn btn-danger" id="btnClearHistory2">Clear All</button>
      </div>
      <div class="group">
        ${hist.length === 0 ? '<div class="empty-state">No browsing history recorded yet.</div>' : hist.map(h => `
          <div class="row">
            <div class="row-text">
              <div class="row-title"><a href="${esc(h.url)}" style="color:var(--text);text-decoration:none;">${esc(h.title || h.url)}</a></div>
              <div class="row-desc">${esc(h.url)} &middot; ${h.visitCount} visit(s) &middot; ${h.visitedAt}</div>
            </div>
          </div>
        `).join('')}
      </div>
    `;
  } else if (currentSection === 'languages') {
    html = `
      <div class="pane-header"><div><div class="pane-title">Languages</div><div class="pane-sub">Preferred page language and WebKit spell checking</div></div></div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Preferred Language</div>
            <div class="row-desc">Language preference exposed for web content localization</div>
          </div>
          ${dropdownBtnHtml('selLanguage', s.preferredLanguage || 'en-US')}
        </div>
        ${toggleRow('spellCheckEnabled', 'Check Spelling as You Type', 'Enables asynchronous spell checking in text fields')}
      </div>
    `;
  } else if (currentSection === 'downloads') {
    const dls = STATE.downloads || [];
    html = `
      <div class="pane-header">
        <div><div class="pane-title">Downloads</div><div class="pane-sub">Location settings and files saved via WebKit download manager</div></div>
        <div style="display:flex;gap:8px;">
          <button class="btn" id="btnOpenDownloadsDir">Open Folder</button>
          <button class="btn" id="btnClearDownloads">Clear List</button>
        </div>
      </div>
      <div class="group-label">Download Preferences</div>
      <div class="group">
        ${toggleRow('pinDownloadsButton', 'Pin Downloads Icon in Titlebar', 'Keep the Downloads icon always visible on the top-right toolbar')}
        ${toggleRow('askWhereToSave', 'Ask Where to Save Each File Before Downloading', 'Prompts for destination path instead of saving directly to the profile downloads directory')}
        <div class="toolbar-row">
          <input type="text" id="txtParallelUrl" placeholder="Paste HTTP/HTTPS, magnet:?, or .torrent URL..." style="flex:1;min-width:220px;">
          <button class="btn btn-primary" id="btnStartParallelDl">Parallel / aria2c Download</button>
        </div>
      </div>
      <div class="group-label">Recent Downloads</div>
      <div class="group">
        ${dls.length === 0 ? '<div class="empty-state">No downloads yet in this profile.</div>' : dls.map(d => `
          <div class="row">
            <div class="row-text">
              <div class="row-title">${esc(d.filename)} <span class="badge">${esc(d.status)}</span></div>
              <div class="row-desc">${esc(d.savePath)} &middot; ${Math.round((d.bytesReceived || 0) / 1024)} KB</div>
            </div>
          </div>
        `).join('')}
      </div>
    `;
  } else if (currentSection === 'accessibility') {
)HTML";
    html << R"HTML(
    html = `
      <div class="pane-header"><div><div class="pane-title">Accessibility</div><div class="pane-sub">Motion, contrast, text sizing, and page zoom controls</div></div></div>
      <div class="group-label">Visual &amp; Motion</div>
      <div class="group">
        ${toggleRow('reduceMotion', 'Reduce Motion &amp; Web Animations', 'Minimizes heavy CSS transitions and animations across websites')}
        ${toggleRow('highContrastWeb', 'High-Contrast Web Boost', 'Increases visual contrast across web page surfaces')}
        <div class="row">
          <div class="row-text">
            <div class="row-title">Minimum Font Size</div>
            <div class="row-desc">Ensures web body text remains readable</div>
          </div>
          ${dropdownBtnHtml('selMinFont', s.minimumFontSize || 0)}
        </div>
        <div class="row">
          <div class="row-text">
            <div class="row-title">Default Page Zoom</div>
            <div class="row-desc">Initial zoom factor applied across tabs</div>
          </div>
          ${dropdownBtnHtml('selDefaultZoom', Math.abs((s.defaultPageZoom||1)-0.9)<0.05?'0.9':(Math.abs((s.defaultPageZoom||1)-1.1)<0.05?'1.1':(Math.abs((s.defaultPageZoom||1)-1.25)<0.05?'1.25':(Math.abs((s.defaultPageZoom||1)-1.5)<0.05?'1.5':'1'))))}
        </div>
      </div>
    `;
  } else if (currentSection === 'system') {
    html = `
      <div class="pane-header"><div><div class="pane-title">System</div><div class="pane-sub">Developer tools, keyboard shortcuts, and experimental browser flags</div></div></div>
      <div class="group-label">Engine &amp; Developer Tools</div>
      <div class="group">
        ${toggleRow('webExtensionsPerf', 'Web Extensions (WebGL &amp; Ruffle Flash)', 'Enabled by default: enables WebGL, full JavaScript runtime flags, and built-in Ruffle (.swf) compatibility')}
        ${toggleRow('developerExtras', 'Enable Web Inspector / DevTools', 'Allows F12 / Ctrl+Shift+I Web Inspector and Inspect Element')}
        <div class="row">
          <div class="row-text">
            <div class="row-title">Browser Experiments &amp; Windows 11 Transparency</div>
            <div class="row-desc">Configure Vertical Tabs, Mica / Tabbed backdrop, Chrome Web Store &amp; extra tools</div>
          </div>
          <a class="btn" href="lynxion://experiments" style="text-decoration:none;">Open Experiments</a>
        </div>
      </div>
      <div class="group-label">Active Shortcuts</div>
      <div class="group">
        ${s.extraCommandPalette ? '<div class="row"><div class="row-text"><div class="row-title">Arc Command Palette</div><div class="row-desc">Quickly switch tabs, open lynxion:// pages, split panes, or toggle shields</div></div><span class="badge">Ctrl + K</span></div>' : ''}
        ${s.extraSplitView ? '<div class="row"><div class="row-text"><div class="row-title">Split View</div><div class="row-desc">View two tabs side-by-side in the workspace</div></div><span class="badge">Ctrl + Shift + S</span></div>' : ''}
        ${s.extraReaderView ? '<div class="row"><div class="row-text"><div class="row-title">Firefox Reader View</div><div class="row-desc">Clean distraction-free article reader</div></div><span class="badge">Alt + R</span></div>' : ''}
        <div class="row"><div class="row-text"><div class="row-title">Find in Page</div><div class="row-desc">Search text across the active page</div></div><span class="badge">Ctrl + F</span></div>
      </div>
    `;
  } else if (currentSection === 'reset') {
    html = `
      <div class="pane-header"><div><div class="pane-title">Reset settings</div><div class="pane-sub">Restore browser preferences and privacy defaults without deleting bookmarks or profiles</div></div></div>
      <div class="group">
        <div class="row">
          <div class="row-text">
            <div class="row-title">Restore Settings to Their Original Defaults</div>
            <div class="row-desc">Resets theme, search engine, privacy toggles, adblock shields, and experimental flags to default values</div>
          </div>
          <button class="btn btn-danger" id="btnResetAllSettings">Reset settings</button>
        </div>
      </div>
    `;
  } else if (currentSection === 'about') {
    const upd = window.__lynxionLastUpd || { state: 'idle', msg: 'Click Check for Updates to query GitHub Releases (NebulynxTechnologies/browser).' };
    html = `
      <div class="pane-header"><div><div class="pane-title">About Nebulynx Lynxion</div><div class="pane-sub">Version ${esc(STATE.version || '0.2.0')} &middot; WebKit2 + Chromium + Gecko + Direct2D + C++20</div></div></div>
      <div class="group">
        <div class="about-hero">
          <div>
            ${LOGO_DARK_URI ? `<img class="logo-dark" src="${LOGO_DARK_URI}" style="height:36px;width:auto;margin-bottom:8px;">` : ''}
            ${LOGO_LIGHT_URI ? `<img class="logo-light" src="${LOGO_LIGHT_URI}" style="height:36px;width:auto;margin-bottom:8px;">` : ''}
            <div class="row-desc">Nebulynx Lynxion Version ${esc(STATE.version || '0.2.0')} &middot; Alpha</div>
            <div class="row-desc" style="margin-top:4px;">Copyright &copy; 2022 - 2027 Nebulynx Technologies. All rights reserved.</div>
          </div>
        </div>
        <div class="row">
          <div class="row-text">
            <div class="row-title">Software Updates <span class="badge" style="margin-left:6px;">${esc(upd.latestVersion ? ('Latest: ' + upd.latestVersion) : ('v' + (STATE.version || '0.2.0')))}</span></div>
            <div class="row-desc" id="updStatusText">${esc(upd.msg)}</div>
          </div>
          <div style="display:flex;gap:8px;">
            <button class="btn" id="btnCheckUpdates">Check for Updates</button>
            <button class="btn btn-primary" id="btnLaunchUpdater">${upd.updateAvailable ? 'Install Update' : 'Run Updater'}</button>
          </div>
        </div>
        ${toggleRow('autoUpdateEnabled', 'Auto-check GitHub Releases on Startup', 'Automatically checks https://github.com/NebulynxTechnologies/browser/releases via lynxion-updater.exe')}
        <div class="row"><div class="row-text"><div class="row-title">Custom Browser Protocol</div><div class="row-desc"><code>lynxion://newtab</code>, <code>lynxion://settings</code>, <code>lynxion://experiments</code>, <code>lynxion://shields</code>, <code>lynxion://profiles</code>${s.extensionsEnabled ? ', <code>lynxion://extensions</code>' : ''}, <code>lynxion://bookmarks</code>, <code>lynxion://history</code>, <code>lynxion://downloads</code></div></div></div>
        <div class="row"><div class="row-text"><div class="row-title">Active Profile Data Directory</div><div class="row-desc">${esc(STATE.profileDir)}</div></div></div>
      </div>
    `;
  }

  const shouldAnim = (lastRenderedSection !== currentSection);
  lastRenderedSection = currentSection;
  main.innerHTML = shouldAnim ? `<div class="pane-anim">${html}</div>` : html;
  bindMainHandlers();
}

function bindMainHandlers() {
  for (const cb of document.querySelectorAll('input[data-setting]')) {
    cb.onchange = () => updateSetting(cb.dataset.setting, cb.checked);
  }
  for (const btn of document.querySelectorAll('[data-menu-id]')) {
    btn.onclick = () => {
      const id = btn.dataset.menuId;
      const meta = SELECT_META[id];
      if (!meta) return;
      const r = btn.getBoundingClientRect();
      sendIpc({
        type: 'openSelectMenu',
        menuId: id,
        key: meta.key,
        valueType: meta.valueType,
        current: btn.dataset.current || '',
        options: meta.options,
        left: r.left, right: r.right, bottom: r.bottom
      });
    };
  }

  const btnSaveFilters = document.getElementById('btnSaveFilters');
  if (btnSaveFilters) {
    btnSaveFilters.onclick = () => updateSetting('customFilters', document.getElementById('txtCustomFilters').value);
  }
  const btnSavePaused = document.getElementById('btnSavePaused');
  if (btnSavePaused) {
    btnSavePaused.onclick = () => updateSetting('shieldsPausedHosts', document.getElementById('txtPausedHosts').value);
  }

  const bindClear = (id, scope) => {
    const el = document.getElementById(id);
    if (el) el.onclick = async () => {
      await sendIpc({ type: 'clearData', scope });
      renderAll();
      showToast('Cleared ' + scope);
    };
  };
  bindClear('btnClearHistory', 'history');
  bindClear('btnClearHistory2', 'history');
  bindClear('btnClearCookies', 'cookies');
  bindClear('btnClearAllData', 'all');
  bindClear('btnClearDownloads', 'downloads');

  for (const b of document.querySelectorAll('[data-switch-prof]')) {
    b.onclick = async () => { await sendIpc({ type: 'switchProfile', profileId: b.dataset.switchProf }); renderAll(); };
  }
  for (const b of document.querySelectorAll('[data-del-prof]')) {
    b.onclick = async () => { await sendIpc({ type: 'deleteProfile', profileId: b.dataset.delProf }); renderAll(); };
  }
  const btnCreateProf = document.getElementById('btnCreateProfile');
  if (btnCreateProf) {
    btnCreateProf.onclick = async () => {
      const name = document.getElementById('newProfName').value.trim();
      if (!name) return;
      const avatarText = document.getElementById('newProfAvatar').value.trim();
      const accentHex = newProfAccentVal || '#3b82f6';
      await sendIpc({ type: 'createProfile', name, avatarText, accentHex });
      renderAll();
      showToast('Created profile: ' + name);
    };
  }
  const btnPickExt = document.getElementById('btnPickExt');
  if (btnPickExt) btnPickExt.onclick = async () => { await sendIpc({ type: 'pickAndInstallExtension' }); renderAll(); };
  const btnPickXpi = document.getElementById('btnPickXpi');
  if (btnPickXpi) btnPickXpi.onclick = async () => { await sendIpc({ type: 'pickAndInstallXpi' }); renderAll(); };
  const btnSaveSiteEngines = document.getElementById('btnSaveSiteEngines');
  if (btnSaveSiteEngines) {
    btnSaveSiteEngines.onclick = async () => {
      const val = document.getElementById('txtSiteEngineRules').value || '';
      await updateSetting('siteEngineRules', val);
    };
  }
  const btnPresetYtGecko = document.getElementById('btnPresetYtGecko');
  if (btnPresetYtGecko) {
    btnPresetYtGecko.onclick = async () => {
      const box = document.getElementById('txtSiteEngineRules');
      const cur = (box ? box.value : '').trim();
      const next = cur ? (cur.includes('youtube.com=') ? cur : (cur + '\nyoutube.com=gecko')) : 'youtube.com=gecko';
      if (box) box.value = next;
      await updateSetting('siteEngineRules', next);
    };
  }
  const btnInstPath = document.getElementById('btnInstallExtPath');
  if (btnInstPath) {
    btnInstPath.onclick = async () => {
      const path = document.getElementById('txtExtFolder').value.trim();
      if (!path) return;
      await sendIpc({ type: 'installExtensionPath', folderPath: path });
      renderAll();
    };
  }
  for (const cb of document.querySelectorAll('[data-toggle-ext]')) {
    cb.onchange = async () => { await sendIpc({ type: 'toggleExtension', extId: cb.dataset.toggleExt, enabled: cb.checked }); renderAll(); };
  }
  for (const b of document.querySelectorAll('[data-rm-ext]')) {
    b.onclick = async () => { await sendIpc({ type: 'removeExtension', extId: b.dataset.rmExt }); renderAll(); };
  }
  for (const b of document.querySelectorAll('[data-reload-ext]')) {
    b.onclick = async () => { await sendIpc({ type: 'reloadExtension', extId: b.dataset.reloadExt }); renderAll(); };
  }
  for (const b of document.querySelectorAll('[data-open-ext-pop]')) {
    b.onclick = async () => { await sendIpc({ type: 'openExtensionPopup', extId: b.dataset.openExtPop }); };
  }
  for (const b of document.querySelectorAll('[data-del-bm]')) {
    b.onclick = async () => { await sendIpc({ type: 'removeBookmark', url: b.dataset.delBm }); renderAll(); };
  }
  const btnDef = document.getElementById('btnMakeDefaultBrowser');
  if (btnDef) {
    btnDef.onclick = async () => {
      await sendIpc({ type: 'setDefaultBrowser' });
      showToast('Opened Windows Default Apps');
    };
  }
  const btnResetAll = document.getElementById('btnResetAllSettings');
  if (btnResetAll) {
    btnResetAll.onclick = async () => {
      await sendIpc({ type: 'resetAllSettings' });
      renderAll();
      showToast('Settings restored to defaults');
    };
  }
  for (const sw of document.querySelectorAll('.accent-swatch[data-accent]')) {
    sw.onclick = () => updateSetting('accentColor', sw.dataset.accent);
  }
  const btnOpenDl = document.getElementById('btnOpenDownloadsDir');
  if (btnOpenDl) {
    btnOpenDl.onclick = async () => { await sendIpc({ type: 'openDownloadsFolder' }); };
  }
  const btnAddPw = document.getElementById('btnAddPw');
  if (btnAddPw) {
    btnAddPw.onclick = async () => {
      const origin = document.getElementById('pwOrigin').value.trim();
      const username = document.getElementById('pwUser').value.trim();
      const password = document.getElementById('pwPass').value;
      if (!origin || !username || !password) return;
      await sendIpc({ type: 'savePassword', origin, username, password });
      renderAll();
      showToast('Encrypted password saved');
    };
  }
  for (const b of document.querySelectorAll('[data-del-pw]')) {
    b.onclick = async () => { await sendIpc({ type: 'deletePassword', id: b.dataset.delPw }); renderAll(); };
  }
  const btnAddAddr = document.getElementById('btnAddAddr');
  if (btnAddAddr) {
    btnAddAddr.onclick = async () => {
      const name = document.getElementById('adName').value.trim();
      const street = document.getElementById('adStreet').value.trim();
      const email = document.getElementById('adEmail').value.trim();
      if (!name && !street) return;
      await sendIpc({ type: 'saveAddress', name, street, cityStateZip: '', phone: '', email });
      renderAll();
      showToast('Encrypted address saved');
    };
  }
  for (const b of document.querySelectorAll('[data-del-addr]')) {
    b.onclick = async () => { await sendIpc({ type: 'deleteAddress', id: b.dataset.delAddr }); renderAll(); };
  }
  const btnParDl = document.getElementById('btnStartParallelDl');
  if (btnParDl) {
    btnParDl.onclick = async () => {
      const url = document.getElementById('txtParallelUrl').value.trim();
      if (!url) return;
      await sendIpc({ type: 'startParallelDownload', url });
      showToast('Started parallel download');
      setTimeout(() => renderAll(), 400);
    };
  }
  const btnChkUpd = document.getElementById('btnCheckUpdates');
  if (btnChkUpd) {
    btnChkUpd.onclick = async () => {
      const lbl = document.getElementById('updStatusText');
      if (lbl) lbl.textContent = 'Checking https://github.com/NebulynxTechnologies/browser/releases...';
      await sendIpc({ type: 'checkForUpdates' });
    };
  }
  const btnLaunchUpd = document.getElementById('btnLaunchUpdater');
  if (btnLaunchUpd) {
    btnLaunchUpd.onclick = async () => {
      await sendIpc({ type: 'launchUpdater' });
      showToast('Launched lynxion-updater.exe');
    };
  }
}

window.__lynxionUpdateStatus = function(upd) {
  window.__lynxionLastUpd = upd;
  if (currentSection === 'about') renderMain();
};

document.addEventListener('pointermove', (e) => {
  const el = e.target && e.target.closest ? e.target.closest('.nav-item, .profile-card, .btn, .dropdown-btn') : null;
  if (el) {
    const r = el.getBoundingClientRect();
    el.style.setProperty('--mx', (e.clientX - r.left) + 'px');
    el.style.setProperty('--my', (e.clientY - r.top) + 'px');
  }
});

function renderAll() {
  applyAccentVars();
  renderSidebar();
  renderMain();
}

document.getElementById('navSearch').oninput = (e) => {
  navFilter = e.target.value || '';
  renderSidebar();
};
renderAll();
</script>
</body>
</html>)HTML";
    return html.str();
}

std::string buildLynxionPageHtml(
    const std::string& lynxionUrl,
    const BrowserState& state,
    const AdblockEngine& adblock,
    const ExtensionManager& extensions) {

    std::string norm = normalizeLynxionUrl(lynxionUrl);
    std::string low = toLowerAscii(norm);

    if (low.rfind("lynxion://extension/", 0) == 0) {
        std::string rest = norm.substr(20);
        size_t slash = rest.find('/');
        std::string extId = (slash == std::string::npos) ? rest : rest.substr(0, slash);
        return extensions.buildExtensionPageHtml(state, extId, false);
    }
    if (low.rfind("lynxion://extension-options/", 0) == 0) {
        std::string extId = norm.substr(28);
        return extensions.buildExtensionPageHtml(state, extId, true);
    }
    if (low == "lynxion://newtab") {
        return buildNewTabHtml(state, adblock, extensions);
    }
    if (low == "lynxion://experiments" || low == "lynxion://experiments/" || low == "lynxion://flags" || low == "lynxion://flags/") {
        return buildExperimentsHtml(state);
    }
    if (low == "lynxion://crash" || low == "lynxion://crash/") {
        return buildTabCrashHtml("", "STATUS_ACCESS_VIOLATION", "Simulated tab crash preview.");
    }
    if (low == "lynxion://offline" || low == "lynxion://offline/") {
        return buildOfflineErrorHtml("", true, "ERR_INTERNET_DISCONNECTED", "Please reconnect to the internet to browse the world wide web.");
    }

    std::string section = sectionFromLynxionUrl(norm);
    return buildMacOsSettingsHtml(section, state, adblock, extensions);
}

// Brave Shields + uBlock Origin + Opera Adblock Popup UI
std::string buildShieldsPopupHtml(
    const BrowserState& state,
    const AdblockEngine& adblock,
    const std::string& currentHost,
    uint64_t tabBlockedCount) {
    const auto& s = state.settings();
    bool sitePaused = !currentHost.empty() && state.isHostShieldsPaused(currentHost);
    bool shieldsActive = s.adblockEnabled && s.adblockLevel != "off" && !sitePaused;
    std::string displayHost = currentHost.empty() ? "Lynxion Global Shields" : currentHost;

    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
<title>Lynxion Shields</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  :root {
    --bg: #f8f9fb; --card: #ffffff; --border: rgba(0,0,0,0.09);
    --text: #1c1c1e; --muted: #6e6e73; --accent: #f97316; --green: #22c55e; --off: #d1d5db;
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: #1e1f23; --card: #282a30; --border: rgba(255,255,255,0.1);
      --text: #f4f4f6; --muted: #a1a1aa; --accent: #fb923c; --green: #4ade80; --off: #484950;
    }
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "Outfit", "Segoe UI", sans-serif;
    background: var(--bg); color: var(--text);
    padding: 14px; font-size: 13px; user-select: none;
  }
  .hdr {
    display: flex; align-items: center; justify-content: space-between; margin-bottom: 12px;
  }
  .hdr-left { display: flex; align-items: center; gap: 8px; }
  .logo-dark { display: none; } .logo-light { display: block; }
  @media (prefers-color-scheme: dark) { .logo-dark { display: block; } .logo-light { display: none; } }
  .host { font-weight: 700; font-size: 14px; max-width: 195px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .ver { font-size: 11px; color: var(--muted); }
  .hero {
    background: var(--card); border: 1px solid var(--border); border-radius: 12px;
    padding: 14px; display: flex; align-items: center; justify-content: space-between; margin-bottom: 10px;
  }
  .power-btn {
    width: 48px; height: 48px; border-radius: 50%; border: none; cursor: pointer;
    font-size: 20px; font-weight: 700; color: #fff;
    background: )HTML" << (shieldsActive ? "linear-gradient(135deg,#22c55e,#16a34a)" : "#6b7280") << R"HTML(;
    box-shadow: 0 4px 14px rgba(0,0,0,0.22);
  }
  .status-title { font-size: 15px; font-weight: 700; color: )HTML" << (shieldsActive ? "var(--green)" : "var(--muted)") << R"HTML(; }
  .status-sub { font-size: 11.5px; color: var(--muted); margin-top: 2px; }
  .stats { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; margin-bottom: 10px; }
  .stat-box {
    background: var(--card); border: 1px solid var(--border); border-radius: 10px; padding: 9px 12px;
  }
  .stat-num { font-size: 18px; font-weight: 700; }
  .stat-lbl { font-size: 11px; color: var(--muted); }
  .list {
    background: var(--card); border: 1px solid var(--border); border-radius: 12px; overflow: hidden; margin-bottom: 10px;
  }
  .item {
    display: flex; align-items: center; justify-content: space-between;
    padding: 9px 12px; border-bottom: 1px solid var(--border); font-size: 12.5px;
  }
  .item:last-child { border-bottom: none; }
  .sw { position: relative; width: 36px; height: 20px; cursor: pointer; }
  .sw input { opacity: 0; width: 0; height: 0; }
  .sl { position: absolute; inset: 0; background: var(--off); border-radius: 999px; transition: background .2s ease; }
  .sl:before {
    content: ""; position: absolute; width: 16px; height: 16px; left: 2px; top: 2px;
    background: #fff; border-radius: 50%; transition: transform .22s cubic-bezier(0.34, 1.56, 0.64, 1);
  }
  .sw input:checked + .sl { background: var(--green); }
  .sw input:checked + .sl:before { transform: translateX(16px); }
  .dropdown-btn {
    display: inline-flex; align-items: center; gap: 8px;
    background: var(--bg); color: var(--text); border: 1px solid var(--border);
    border-radius: 999px; padding: 4px 12px; font-family: inherit; font-size: 12px; cursor: pointer;
  }
  .foot { display: flex; gap: 8px; }
  .btn {
    flex: 1; border: 1px solid var(--border); background: var(--card); color: var(--text);
    padding: 7px 12px; border-radius: 999px; font-family: inherit; font-size: 12px; font-weight: 600; cursor: pointer;
  }
  .btn-accent { background: var(--accent); color: #fff; border-color: transparent; }
</style>
</head>
<body>
  <div class="hdr">
    <div class="hdr-left">
      )HTML" << (!assets().symbolicDarkDataUri().empty() ? "<img class=\"logo-dark\" src=\"" + assets().symbolicDarkDataUri() + "\" style=\"width:20px;height:20px;object-fit:contain;\">" : "")
             << (!assets().symbolicLightDataUri().empty() ? "<img class=\"logo-light\" src=\"" + assets().symbolicLightDataUri() + "\" style=\"width:20px;height:20px;object-fit:contain;\">" : "") << R"HTML(
      <div>
        <div class="host">)HTML" << htmlEscape(displayHost) << R"HTML(</div>
        <div class="ver">uBO + Brave + Opera Engine &middot; )HTML" << adblock.ruleCount() << R"HTML( rules</div>
      </div>
    </div>
    <span class="ver">v)HTML" << kLynxionVersion << R"HTML(</span>
  </div>

  <div class="hero">
    <div>
      <div class="status-title">)HTML" << (shieldsActive ? "Shields are UP" : (sitePaused ? "Paused on Site" : "Shields are DOWN")) << R"HTML(</div>
      <div class="status-sub">)HTML" << (currentHost.empty() ? "Click power to toggle global protection" : "Click power to toggle for this site") << R"HTML(</div>
    </div>
    <button class="power-btn" id="btnPower" title="Toggle Shields">&#9211;</button>
  </div>

  <div class="stats">
    <div class="stat-box"><div class="stat-num">)HTML" << tabBlockedCount << R"HTML(</div><div class="stat-lbl">Blocked on This Tab</div></div>
    <div class="stat-box"><div class="stat-num">)HTML" << state.totalBlockedAds() << R"HTML(</div><div class="stat-lbl">Session Total Blocked</div></div>
  </div>

  <div class="list">
    <div class="item">
      <span>Blocking Level</span>
      <button type="button" class="dropdown-btn" id="btnLvl" data-current=")HTML" << htmlEscape(s.adblockLevel) << R"HTML(">
        <span id="lblLvl">)HTML" << (s.adblockLevel == "aggressive" ? "Aggressive" : (s.adblockLevel == "off" ? "Off" : "Standard")) << R"HTML(</span>
        <span style="opacity:0.7;font-size:10px;">&#9662;</span>
      </button>
    </div>
    <div class="item">
      <span>Cosmetic Ad Hiding</span>
      <label class="sw"><input type="checkbox" id="cbCosmetic" )HTML" << (s.cosmeticFiltering ? "checked" : "") << R"HTML(><span class="sl"></span></label>
    </div>
    <div class="item">
      <span>Tracker &amp; Fingerprint Shield</span>
      <label class="sw"><input type="checkbox" id="cbRfp" )HTML" << (s.resistFingerprinting ? "checked" : "") << R"HTML(><span class="sl"></span></label>
    </div>
    <div class="item">
      <span>HTTPS-Only Upgrade</span>
      <label class="sw"><input type="checkbox" id="cbHttps" )HTML" << (s.httpsOnlyMode ? "checked" : "") << R"HTML(><span class="sl"></span></label>
    </div>
  </div>

  <div class="foot">
    <button class="btn" id="btnReload">Reload Tab</button>
    <button class="btn btn-accent" id="btnOpenSettings">Filter Lists &amp; Settings</button>
  </div>

<script>
const CURRENT_HOST = )HTML" << json::dump(json::Value(currentHost), 0) << R"HTML(;
const SITE_PAUSED = )HTML" << (sitePaused ? "true" : "false") << R"HTML(;
const GLOBAL_ON = )HTML" << (s.adblockEnabled ? "true" : "false") << R"HTML(;

async function ipc(payload) {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    return await window.webkit.messageHandlers.lynxion.postMessage(payload);
  }
  return null;
}

document.getElementById('btnPower').onclick = async () => {
  if (CURRENT_HOST) {
    await ipc({ type: 'toggleSiteShields', host: CURRENT_HOST, paused: !SITE_PAUSED });
  } else {
    await ipc({ type: 'updateSettings', patch: { adblockEnabled: !GLOBAL_ON } });
    await ipc({ type: 'shieldsReloadActive' });
  }
};
window.__lynxionApplySelect = function(menuId, value, label) {
  if (menuId === 'selLvl') {
    const lbl = document.getElementById('lblLvl');
    if (lbl) lbl.textContent = label;
    const btn = document.getElementById('btnLvl');
    if (btn) btn.dataset.current = value;
  }
};
document.getElementById('btnLvl').onclick = () => {
  const btn = document.getElementById('btnLvl');
  const r = btn.getBoundingClientRect();
  ipc({
    type: 'openSelectMenu',
    menuId: 'selLvl',
    key: 'adblockLevel',
    valueType: 'string',
    isShields: true,
    current: btn.dataset.current || 'standard',
    options: [
      { value: 'standard', label: 'Standard' },
      { value: 'aggressive', label: 'Aggressive' },
      { value: 'off', label: 'Off' }
    ],
    left: r.left, right: r.right, bottom: r.bottom
  });
};
document.getElementById('cbCosmetic').onchange = (e) => ipc({ type: 'updateSettings', patch: { cosmeticFiltering: e.target.checked } });
document.getElementById('cbRfp').onchange = (e) => ipc({ type: 'updateSettings', patch: { resistFingerprinting: e.target.checked } });
document.getElementById('cbHttps').onchange = (e) => ipc({ type: 'updateSettings', patch: { httpsOnlyMode: e.target.checked } });
document.getElementById('btnReload').onclick = () => ipc({ type: 'shieldsReloadActive' });
document.getElementById('btnOpenSettings').onclick = () => ipc({ type: 'shieldsOpenSettings' });
</script>
</body>
</html>)HTML";
    return html.str();
}

std::string buildDownloadsPopupHtml(const BrowserState& state) {
    const auto& s = state.settings();
    const auto& dls = state.downloads();
    char accentHexBuf[16]{};
    std::snprintf(accentHexBuf, sizeof(accentHexBuf), "#%06x", accentColorRgb(s.accentColor, s.lightUi));

    std::ostringstream listHtml;
    if (dls.empty()) {
        listHtml << "<div class=\"empty\">No recent downloads.<br>Downloaded files will appear here automatically.</div>";
    } else {
        size_t shown = std::min<size_t>(dls.size(), 8);
        for (size_t i = 0; i < shown; ++i) {
            const auto& d = dls[i];
            int pct = 100;
            if (d.status == "in_progress" && d.totalBytes > 0) {
                pct = static_cast<int>(std::clamp<uint64_t>((d.bytesReceived * 100) / d.totalBytes, 2, 100));
            } else if (d.status == "in_progress") {
                pct = 40;
            }
            uint64_t kb = std::max<uint64_t>(1, d.bytesReceived / 1024);
            std::string sub = (d.status == "in_progress")
                ? (std::to_string(kb) + " KB &middot; Downloading...")
                : (d.status == "completed" ? (std::to_string(kb) + " KB &middot; Completed") : (std::to_string(kb) + " KB &middot; " + htmlEscape(d.status)));
            listHtml << "<div class=\"dl-row\">"
                     << "<div class=\"dl-main\">"
                     << "<div class=\"dl-name\" title=\"" << htmlEscape(d.savePath) << "\">" << htmlEscape(d.filename) << "</div>"
                     << "<div class=\"dl-sub\">" << sub << "</div>";
            if (d.status == "in_progress") {
                listHtml << "<div class=\"prog\"><div class=\"prog-fill\" style=\"width:" << pct << "%;\"></div></div>";
            }
            listHtml << "</div>";
            if (!d.savePath.empty() && d.status == "completed") {
                listHtml << "<button class=\"mini-btn\" data-open-file=\"" << htmlEscape(d.savePath) << "\">Open</button>";
            }
            listHtml << "</div>\n";
        }
    }

    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
<title>Downloads</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  :root {
    --bg: #f8f9fb; --card: #ffffff; --border: rgba(0,0,0,0.09);
    --text: #1c1c1e; --muted: #6e6e73; --accent: )HTML" << accentHexBuf << R"HTML(; --off: #d1d5db;
    --hover: rgba(0,0,0,0.05);
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: #1e1f23; --card: #282a30; --border: rgba(255,255,255,0.1);
      --text: #f4f4f6; --muted: #a1a1aa; --accent: )HTML" << accentHexBuf << R"HTML(; --off: #484950;
      --hover: rgba(255,255,255,0.06);
    }
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "Outfit", "Segoe UI", sans-serif;
    background: var(--bg); color: var(--text);
    padding: 14px; font-size: 13px; user-select: none;
    height: 100vh; display: flex; flex-direction: column;
  }
  .hdr { display: flex; align-items: center; justify-content: space-between; margin-bottom: 10px; }
  .title { font-size: 15px; font-weight: 700; }
  .pin-wrap { display: inline-flex; align-items: center; gap: 7px; font-size: 11.5px; color: var(--muted); }
  .sw { position: relative; width: 34px; height: 19px; cursor: pointer; }
  .sw input { opacity: 0; width: 0; height: 0; }
  .sl { position: absolute; inset: 0; background: var(--off); border-radius: 999px; transition: background .2s ease; }
  .sl:before {
    content: ""; position: absolute; width: 15px; height: 15px; left: 2px; top: 2px;
    background: #fff; border-radius: 50%; transition: transform .22s cubic-bezier(0.34, 1.56, 0.64, 1);
  }
  .sw input:checked + .sl { background: var(--accent); }
  .sw input:checked + .sl:before { transform: translateX(15px); }
  .list {
    flex: 1; overflow-y: auto; background: var(--card); border: 1px solid var(--border);
    border-radius: 12px; margin-bottom: 10px;
  }
  .dl-row {
    display: flex; align-items: center; justify-content: space-between; gap: 10px;
    padding: 10px 12px; border-bottom: 1px solid var(--border);
  }
  .dl-row:last-child { border-bottom: none; }
  .dl-row:hover { background: var(--hover); }
  .dl-main { flex: 1; min-width: 0; }
  .dl-name { font-size: 12.5px; font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .dl-sub { font-size: 11px; color: var(--muted); margin-top: 2px; }
  .prog { height: 4px; border-radius: 99px; background: var(--off); margin-top: 6px; overflow: hidden; }
  .prog-fill { height: 100%; background: var(--accent); border-radius: 99px; transition: width 0.2s; }
  .mini-btn {
    border: 1px solid var(--border); background: var(--bg); color: var(--text);
    border-radius: 999px; padding: 4px 10px; font-size: 11px; font-weight: 600;
    cursor: pointer; font-family: inherit; flex-shrink: 0;
  }
  .mini-btn:hover { filter: brightness(1.08); }
  .empty {
    padding: 42px 16px; text-align: center; color: var(--muted); font-size: 12.5px; line-height: 1.55;
  }
  .foot { display: flex; gap: 8px; }
  .btn {
    flex: 1; border: 1px solid var(--border); background: var(--card); color: var(--text);
    padding: 7px 12px; border-radius: 999px; font-family: inherit; font-size: 12px; font-weight: 600; cursor: pointer;
  }
  .btn:hover { filter: brightness(1.07); }
  .btn-accent { background: var(--accent); color: #fff; border-color: transparent; }
</style>
</head>
<body>
  <div class="hdr">
    <div class="title">Downloads</div>
    <label class="pin-wrap" title="Keep Downloads icon pinned in titlebar">
      <span>Pin icon</span>
      <span class="sw"><input type="checkbox" id="cbPinDl" )HTML" << (s.pinDownloadsButton ? "checked" : "") << R"HTML(><span class="sl"></span></span>
    </label>
  </div>
  <div class="list">)HTML" << listHtml.str() << R"HTML(</div>
  <div class="foot">
    <button class="btn" id="btnOpenDir">Open Folder</button>
    <button class="btn btn-accent" id="btnAllDl">All Downloads</button>
  </div>
<script>
async function ipc(payload) {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    return await window.webkit.messageHandlers.lynxion.postMessage(payload);
  }
  return null;
}
document.getElementById('cbPinDl').onchange = (e) => {
  ipc({ type: 'updateSettings', patch: { pinDownloadsButton: e.target.checked } });
};
document.getElementById('btnOpenDir').onclick = () => ipc({ type: 'openDownloadsFolder' });
document.getElementById('btnAllDl').onclick = () => ipc({ type: 'downloadsOpenFullPage' });
for (const b of document.querySelectorAll('[data-open-file]')) {
  b.onclick = () => ipc({ type: 'downloadsOpenFile', path: b.dataset.openFile });
}
</script>
</body>
</html>)HTML";
    return html.str();
}

std::string buildMediaPlayerPopupHtml(
    const BrowserState& state,
    const std::string& trackTitle,
    const std::string& trackSrc,
    bool isPlaying,
    double currentTime,
    double duration,
    bool muted,
    double volume) {
    const bool isGlass = state.settings().liquidGlass;
    const std::string titleShow = trackTitle.empty() ? "No active web media" : trackTitle;
    const std::string srcShow = trackSrc.empty() ? "Play video/audio in any tab or load a stream URL below" : trackSrc;
    auto fmtTime = [](double sec) -> std::string {
        if (sec <= 0.0) return "0:00";
        int tot = static_cast<int>(sec);
        int m = tot / 60;
        int s = tot % 60;
        return std::to_string(m) + ":" + (s < 10 ? "0" : "") + std::to_string(s);
    };
    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
<title>Lynxion Media Player</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  :root {
    --bg: )HTML" << (isGlass ? "rgba(246,247,249,0.72)" : "#f6f7f9") << R"HTML(; --card: )HTML" << (isGlass ? "rgba(255,255,255,0.68)" : "#ffffff") << R"HTML(; --border: rgba(0,0,0,0.09);
    --text: #1c1c1e; --muted: #6e6e73; --accent: #0a84ff;
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: )HTML" << (isGlass ? "rgba(28,29,34,0.72)" : "#1e1f22") << R"HTML(; --card: )HTML" << (isGlass ? "rgba(40,41,46,0.72)" : "#28292e") << R"HTML(; --border: rgba(255,255,255,0.12);
      --text: #f4f4f6; --muted: #a1a1aa; --accent: #0a84ff;
    }
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "Outfit", "Segoe UI", sans-serif;
    background: var(--bg); color: var(--text);
    padding: 14px; user-select: none; backdrop-filter: blur(22px);
  }
  .card {
    background: var(--card); border: 1px solid var(--border);
    border-radius: 14px; padding: 14px; margin-bottom: 10px;
  }
  .title { font-size: 14.5px; font-weight: 700; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .sub { font-size: 11.5px; color: var(--muted); margin-top: 2px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .time-row { display: flex; justify-content: space-between; font-size: 10.5px; color: var(--muted); margin-top: 8px; }
  .controls { display: flex; align-items: center; justify-content: center; gap: 12px; margin: 12px 0 8px; }
  .cbtn {
    width: 36px; height: 36px; border-radius: 50%; border: 1px solid var(--border);
    background: var(--bg); color: var(--text); cursor: pointer; font-size: 12px; font-weight: 600;
    transition: transform 0.14s ease, filter 0.14s ease;
  }
  .cbtn:hover { filter: brightness(1.08); transform: scale(1.05); }
  .cbtn:active { transform: scale(0.92); }
  .cbtn.play { width: 46px; height: 46px; background: var(--accent); color: #fff; border-color: transparent; font-size: 15px; }
  .vol-row { display: flex; align-items: center; gap: 8px; font-size: 11.5px; color: var(--muted); margin-top: 6px; }
  input[type="range"] { flex: 1; accent-color: var(--accent); }
  .url-row { display: flex; gap: 6px; margin-top: 8px; }
  input[type="text"] {
    flex: 1; border: 1px solid var(--border); background: var(--bg); color: var(--text);
    border-radius: 999px; padding: 6px 12px; font-family: inherit; font-size: 12px; outline: none;
  }
  .pill {
    border: none; background: var(--accent); color: #fff; border-radius: 999px;
    padding: 6px 14px; font-family: inherit; font-size: 12px; font-weight: 600; cursor: pointer;
  }
  audio { width: 100%; margin-top: 8px; height: 32px; display: none; }
</style>
</head>
<body>
  <div class="card">
    <div class="title" id="mpTitle">)HTML" << htmlEscape(titleShow) << R"HTML(</div>
    <div class="sub" id="mpSub">)HTML" << htmlEscape(srcShow) << R"HTML(</div>
    <div class="time-row"><span>)HTML" << fmtTime(currentTime) << R"HTML(</span><span>)HTML" << (duration > 0.0 ? fmtTime(duration) : (isPlaying ? "LIVE / STREAM" : "--:--")) << R"HTML(</span></div>
    <div class="controls">
      <button type="button" class="cbtn" id="btnSeekBack" title="-10s">-10s</button>
      <button type="button" class="cbtn play" id="btnPlayPause">)HTML" << (isPlaying ? "&#10074;&#10074;" : "&#9654;") << R"HTML(</button>
      <button type="button" class="cbtn" id="btnSeekFwd" title="+10s">+10s</button>
      <button type="button" class="cbtn" id="btnMute" title="Mute">)HTML" << (muted ? "U" : "M") << R"HTML(</button>
    </div>
    <div class="vol-row">
      <span>Vol</span>
      <input type="range" id="rngVol" min="0" max="100" value=")HTML" << static_cast<int>(std::clamp(volume * 100.0, 0.0, 100.0)) << R"HTML(">
    </div>
    <audio id="localAudio" controls></audio>
  </div>
  <div class="card">
    <div style="font-size:12px;font-weight:600;margin-bottom:4px;">Play Stream or Audio URL</div>
    <div class="url-row">
      <input type="text" id="txtStreamUrl" placeholder="https://.../audio.mp3">
      <button type="button" class="pill" id="btnPlayStream">Play</button>
    </div>
  </div>
<script>
async function ipc(p) {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    return await window.webkit.messageHandlers.lynxion.postMessage(p);
  }
  return null;
}
document.getElementById('btnPlayPause').onclick = async () => {
  await ipc({ type: 'mediaPlayerCmd', action: 'toggle' });
  const btn = document.getElementById('btnPlayPause');
  btn.innerHTML = btn.innerHTML.includes('9654') || btn.textContent.trim() === '\u25b6' ? '&#10074;&#10074;' : '&#9654;';
};
document.getElementById('btnSeekBack').onclick = () => ipc({ type: 'mediaPlayerCmd', action: 'seekBack' });
document.getElementById('btnSeekFwd').onclick = () => ipc({ type: 'mediaPlayerCmd', action: 'seekFwd' });
document.getElementById('btnMute').onclick = () => ipc({ type: 'mediaPlayerCmd', action: 'mute' });
document.getElementById('rngVol').oninput = (e) => ipc({ type: 'mediaPlayerCmd', action: 'volume', value: Number(e.target.value) / 100.0 });
document.getElementById('btnPlayStream').onclick = () => {
  const u = document.getElementById('txtStreamUrl').value.trim();
  if (!u) return;
  const a = document.getElementById('localAudio');
  a.style.display = 'block';
  a.src = u;
  a.play().catch(() => {});
  document.getElementById('mpTitle').textContent = u.split('/').pop() || 'Local Stream';
  document.getElementById('mpSub').textContent = u;
};
</script>
</body>
</html>)HTML";
    return html.str();
}

std::string buildMediaDownloaderPopupHtml(
    const BrowserState& state,
    const std::string& pageTitle,
    const std::string& pageUrl,
    const std::string& optionsJsonArray) {
    const bool isGlass = state.settings().liquidGlass;
    const std::string safeTitle = pageTitle.empty() ? "Media Downloader" : pageTitle;
    const std::string safeOpts = optionsJsonArray.empty() ? "[]" : optionsJsonArray;
    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
<title>Lynxion Media Downloader</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  :root {
    --bg: )HTML" << (isGlass ? "rgba(246,247,249,0.74)" : "#f6f7f9") << R"HTML(; --card: )HTML" << (isGlass ? "rgba(255,255,255,0.72)" : "#ffffff") << R"HTML(; --border: rgba(0,0,0,0.09);
    --text: #1c1c1e; --muted: #6e6e73; --accent: #0a84ff;
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: )HTML" << (isGlass ? "rgba(28,29,34,0.74)" : "#1e1f22") << R"HTML(; --card: )HTML" << (isGlass ? "rgba(40,41,46,0.74)" : "#28292e") << R"HTML(; --border: rgba(255,255,255,0.12);
      --text: #f4f4f6; --muted: #a1a1aa; --accent: #0a84ff;
    }
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "Outfit", "Segoe UI", sans-serif;
    background: var(--bg); color: var(--text);
    padding: 14px; user-select: none; backdrop-filter: blur(22px);
  }
  .head { margin-bottom: 10px; }
  .title { font-size: 14.5px; font-weight: 700; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .sub { font-size: 11px; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .list { display: flex; flex-direction: column; gap: 6px; max-height: 200px; overflow-y: auto; }
  .opt {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    background: var(--card); border: 1px solid var(--border); border-radius: 10px;
    padding: 9px 11px; cursor: pointer; text-align: left; color: var(--text);
    font-family: inherit; transition: border-color 0.14s, transform 0.12s;
  }
  .opt:hover { border-color: var(--accent); transform: translateY(-1px); }
  .opt-lbl { font-size: 12.5px; font-weight: 600; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .opt-q { font-size: 10.5px; font-weight: 700; padding: 2px 8px; border-radius: 999px; background: rgba(10,132,255,0.16); color: var(--accent); flex-shrink: 0; }
  .empty { background: var(--card); border: 1px solid var(--border); border-radius: 10px; padding: 14px; font-size: 12px; color: var(--muted); }
</style>
</head>
<body>
  <div class="head">
    <div class="title">)HTML" << htmlEscape(safeTitle) << R"HTML(</div>
    <div class="sub">Select a detected stream or format to download</div>
  </div>
  <div class="list" id="optList"></div>
<script>
const OPTS = )HTML" << safeOpts << R"HTML(;
const PAGE_URL = )HTML" << json::dump(json::Value(pageUrl), 0) << R"HTML(;
const box = document.getElementById('optList');
if (!OPTS || OPTS.length === 0) {
  box.innerHTML = '<div class="empty">No playing video/audio streams detected on this page yet. Start playing a video or click below to try yt-dlp on the page URL.</div>'
    + '<button class="opt" style="margin-top:8px;" onclick="dl(PAGE_URL, \'ytdlp-1080\')"><span class="opt-lbl">Download Page Media via yt-dlp</span><span class="opt-q">Auto</span></button>';
} else {
  box.innerHTML = OPTS.map((o, idx) =>
    `<button type="button" class="opt" data-idx="${idx}">` +
      `<span class="opt-lbl">${String(o.label || 'Media Stream').replace(/</g,'&lt;')}</span>` +
      `<span class="opt-q">${String(o.quality || 'Media').replace(/</g,'&lt;')}</span>` +
    `</button>`
  ).join('');
  for (const b of box.querySelectorAll('.opt')) {
    b.onclick = () => {
      const o = OPTS[Number(b.dataset.idx)];
      if (o) dl(o.url || PAGE_URL, o.kind || 'direct');
    };
  }
}
function dl(url, kind) {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    window.webkit.messageHandlers.lynxion.postMessage({
      type: 'downloadSelectedMedia',
      url: url,
      pageUrl: PAGE_URL,
      kind: kind
    });
  }
}
</script>
</body>
</html>)HTML";
    return html.str();
}

std::string buildTabCrashHtml(
    const std::string& failedUrl,
    const std::string& errorCode,
    const std::string& details) {
    const std::string sym = !assets().symbolicDarkDataUri().empty()
        ? assets().symbolicDarkDataUri()
        : assets().symbolicLightDataUri();
    const std::string codeStr = errorCode.empty() ? "WEB_PROCESS_TERMINATED" : errorCode;
    const std::string detStr = details.empty()
        ? "Isolated WebKit renderer exited unexpectedly; click Reload to respawn a clean web process."
        : details;
    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="dark">
)HTML" << symbolicFaviconHeadHtml() << R"HTML(<title>Tab Crashed</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  * { box-sizing: border-box; margin: 0; padding: 0; }
  html, body {
    height: 100%;
    background: #18181b;
    color: #ffffff;
    font-family: "Outfit", "Segoe UI", -apple-system, sans-serif;
    user-select: none;
  }
  .wrap {
    min-height: 100vh;
    display: flex;
    align-items: center;
    padding: 48px 11vw;
  }
  .box { max-width: 560px; }
  .globe { width: 82px; height: 82px; margin-bottom: 26px; display: block; object-fit: contain; }
  h1 {
    font-size: 31px;
    font-weight: 500;
    letter-spacing: -0.02em;
    line-height: 1.22;
    margin-bottom: 14px;
  }
  .code {
    font-size: 13.5px;
    font-weight: 400;
    color: #a1a1aa;
    margin-bottom: 26px;
    user-select: text;
  }
  .actions { display: flex; align-items: center; gap: 12px; }
  .btn-reload {
    border: none;
    background: #ffffff;
    color: #18181b;
    padding: 9px 24px;
    border-radius: 999px;
    font-family: inherit;
    font-size: 15px;
    font-weight: 500;
    cursor: pointer;
    transition: transform 0.14s ease, filter 0.14s ease;
  }
  .btn-reload:hover { filter: brightness(0.92); }
  .btn-reload:active { transform: scale(0.96); }
  .btn-details {
    border: 1.5px solid rgba(255,255,255,0.72);
    background: transparent;
    color: #ffffff;
    padding: 8px 22px;
    border-radius: 999px;
    font-family: inherit;
    font-size: 15px;
    font-weight: 500;
    cursor: pointer;
    transition: background 0.14s ease, transform 0.14s ease;
  }
  .btn-details:hover { background: rgba(255,255,255,0.09); }
  .btn-details:active { transform: scale(0.96); }
  .details-box {
    display: none;
    margin-top: 18px;
    padding: 12px 14px;
    background: #232328;
    border: 1px solid rgba(255,255,255,0.1);
    border-radius: 10px;
    font-size: 12.5px;
    color: #d4d4d8;
    line-height: 1.5;
    user-select: text;
  }
  .details-box.open { display: block; }
</style>
</head>
<body>
  <div class="wrap">
    <div class="box">
      )HTML" << (!sym.empty() ? "<img class=\"globe\" src=\"" + sym + "\" alt=\"\">" : "") << R"HTML(
      <h1>oops! it seems like your tab has crashed.</h1>
      <div class="code">Error Code: )HTML" << htmlEscape(codeStr) << R"HTML(</div>
      <div class="actions">
        <button type="button" class="btn-reload" id="btnReload">Reload</button>
        <button type="button" class="btn-details" id="btnDetails">Details</button>
      </div>
      <div class="details-box" id="detailsBox">
        <div><strong>Target URL:</strong> )HTML" << htmlEscape(failedUrl.empty() ? "(Unknown URL)" : failedUrl) << R"HTML(</div>
        <div><strong>Recovery:</strong> )HTML" << htmlEscape(detStr) << R"HTML(</div>
      </div>
    </div>
  </div>
<script>
document.getElementById('btnReload').onclick = async () => {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    await window.webkit.messageHandlers.lynxion.postMessage({ type: 'reloadCrashedTab' });
  } else {
    location.reload();
  }
};
document.getElementById('btnDetails').onclick = () => {
  document.getElementById('detailsBox').classList.toggle('open');
};
</script>
</body>
</html>)HTML";
    return html.str();
}

std::string buildOfflineErrorHtml(
    const std::string& failedUrl,
    bool isOffline,
    const std::string& errorCode,
    const std::string& desc) {
    (void)isOffline;
    (void)errorCode;
    const std::string sym = !assets().symbolicDarkDataUri().empty()
        ? assets().symbolicDarkDataUri()
        : assets().symbolicLightDataUri();
    std::string subLine = desc.empty()
        ? "Please reconnect to the internet to browse the world wide web."
        : "Please reconnect to the internet to browse the world wide web.";
    std::ostringstream html;
    html << R"HTML(<!DOCTYPE html>
<html lang="en" data-lynxion-internal="1">
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="dark">
)HTML" << symbolicFaviconHeadHtml() << R"HTML(<title>Not Connected</title>
<style>
)HTML" << assets().outfitFontCss() << R"HTML(
  * { box-sizing: border-box; margin: 0; padding: 0; }
  html, body {
    height: 100%;
    background: #18181b;
    color: #ffffff;
    font-family: "Outfit", "Segoe UI", -apple-system, sans-serif;
    user-select: none;
  }
  .wrap {
    min-height: 100vh;
    display: flex;
    align-items: center;
    padding: 48px 11vw;
  }
  .box { max-width: 580px; }
  .globe { width: 82px; height: 82px; margin-bottom: 26px; display: block; object-fit: contain; }
  h1 {
    font-size: 31px;
    font-weight: 500;
    letter-spacing: -0.02em;
    line-height: 1.22;
    margin-bottom: 14px;
  }
  .sub {
    font-size: 13.5px;
    font-weight: 400;
    color: #a1a1aa;
    margin-bottom: 26px;
  }
  .btn-reload {
    border: none;
    background: #ffffff;
    color: #18181b;
    padding: 9px 24px;
    border-radius: 999px;
    font-family: inherit;
    font-size: 15px;
    font-weight: 500;
    cursor: pointer;
    transition: transform 0.14s ease, filter 0.14s ease;
  }
  .btn-reload:hover { filter: brightness(0.92); }
  .btn-reload:active { transform: scale(0.96); }
</style>
</head>
<body>
  <div class="wrap">
    <div class="box">
      )HTML" << (!sym.empty() ? "<img class=\"globe\" src=\"" + sym + "\" alt=\"\">" : "") << R"HTML(
      <h1>not connected to the internet.</h1>
      <div class="sub">Please reconnect to the internet to browse the world wide web.</div>
      <button type="button" class="btn-reload" id="btnReload" data-url=")HTML" << htmlEscape(failedUrl) << R"HTML(">Reload</button>
    </div>
  </div>
<script>
document.getElementById('btnReload').onclick = async () => {
  if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lynxion) {
    await window.webkit.messageHandlers.lynxion.postMessage({ type: 'reloadCrashedTab' });
  } else {
    location.reload();
  }
};
</script>
</body>
</html>)HTML";
    return html.str();
}

} // namespace lynxion
