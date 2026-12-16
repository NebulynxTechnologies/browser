package com.nebulynx.lynxion.pages

import android.content.Context
import android.util.Base64
import com.nebulynx.lynxion.model.*
import com.nebulynx.lynxion.storage.LynxionStorage
import org.json.JSONArray
import org.json.JSONObject

object LynxionPages {

    private fun assetBase64DataUri(context: Context, assetRel: String, mime: String): String = try {
        val bytes = context.assets.open("lynxion_assets/$assetRel").use { it.readBytes() }
        "data:$mime;base64," + Base64.encodeToString(bytes, Base64.NO_WRAP)
    } catch (_: Exception) {
        ""
    }

    private fun esc(s: String): String = s
        .replace("&", "&amp;")
        .replace("<", "&lt;")
        .replace(">", "&gt;")
        .replace("\"", "&quot;")

    fun buildPageHtml(context: Context, url: String, storage: LynxionStorage, light: Boolean): String {
        val s = storage.settings
        val pal = LynxionTheme.palette(light, s)
        val low = url.lowercase()
        val route = when {
            low.startsWith("lynxion://settings") -> "settings"
            low.startsWith("lynxion://experiments") -> "experiments"
            low.startsWith("lynxion://shields") -> "shields"
            low.startsWith("lynxion://profiles") -> "profiles"
            low.startsWith("lynxion://bookmarks") -> "bookmarks"
            low.startsWith("lynxion://history") -> "history"
            low.startsWith("lynxion://downloads") -> "downloads"
            low.startsWith("lynxion://passwords") -> "passwords"
            low.startsWith("lynxion://addresses") -> "addresses"
            low.startsWith("lynxion://extensions") -> "extensions"
            low.startsWith("lynxion://about") -> "about"
            else -> "newtab"
        }

        val logoData = assetBase64DataUri(context, if (light) "logo_light.png" else "logo_dark.png", "image/png")
        val symData = assetBase64DataUri(context, if (light) "symbolic_light.png" else "symbolic_dark.png", "image/png")
        val fontB64 = try {
            Base64.encodeToString(context.assets.open("lynxion_assets/fonts/Outfit.ttf").use { it.readBytes() }, Base64.NO_WRAP)
        } catch (_: Exception) { "" }

        val stateJson = buildStateJson(storage, light)
        val bgHex = String.format("#%06X", 0xFFFFFF and pal.bgPrimary)
        val surfHex = String.format("#%06X", 0xFFFFFF and pal.surface)
        val elevHex = String.format("#%06X", 0xFFFFFF and pal.surfaceElevated)
        val borderHex = String.format("#%06X", 0xFFFFFF and pal.border)
        val txtHex = String.format("#%06X", 0xFFFFFF and pal.textPrimary)
        val mutedHex = String.format("#%06X", 0xFFFFFF and pal.textMuted)

        return """
<!DOCTYPE html>
<html data-lynxion-internal="1">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no" />
<title>${esc(storage.formatOmniboxLabel(url).ifBlank { "New Tab" })}</title>
<style>
${if (fontB64.isNotEmpty()) "@font-face { font-family: 'Outfit'; src: url('data:font/ttf;base64,$fontB64') format('truetype'); font-weight: 100 900; }" else ""}
:root {
  --bg: $bgHex;
  --surface: $surfHex;
  --elev: $elevHex;
  --border: $borderHex;
  --text: $txtHex;
  --muted: $mutedHex;
  --accent: ${pal.accentHex};
}
* { box-sizing: border-box; margin: 0; padding: 0; font-family: 'Outfit', system-ui, sans-serif; -webkit-tap-highlight-color: transparent; }
body { background: var(--bg); color: var(--text); min-height: 100vh; padding: 18px 14px 48px; }
@keyframes lynxionPageEnter {
  from { opacity: 0; transform: translateY(14px) scale(0.985); }
  to { opacity: 1; transform: translateY(0) scale(1); }
}
.wrap { max-width: 720px; margin: 0 auto; animation: lynxionPageEnter 0.24s cubic-bezier(0.16, 1, 0.3, 1); }
.topbar { display: flex; align-items: center; gap: 10px; margin-bottom: 18px; }
.topbar img { width: 24px; height: 24px; }
.topbar h1 { font-size: 21px; font-weight: 700; flex: 1; }
.pill-btn { background: var(--surface); color: var(--text); border: 1px solid var(--border); border-radius: 999px; padding: 8px 14px; font-size: 13px; cursor: pointer; }
.pill-primary { background: var(--accent); color: #fff; border: none; border-radius: 999px; padding: 9px 16px; font-size: 13px; font-weight: 600; cursor: pointer; }
.card { background: var(--surface); border: 1px solid var(--border); border-radius: 18px; overflow: hidden; margin-bottom: 14px; }
.row { display: flex; align-items: center; justify-content: space-between; gap: 12px; padding: 14px 16px; border-bottom: 1px solid var(--border); }
.row:last-child { border-bottom: none; }
.row-title { font-size: 14.5px; font-weight: 600; }
.row-desc { font-size: 12.5px; color: var(--muted); margin-top: 2px; line-height: 1.35; }
.sec-label { font-size: 11px; letter-spacing: 0.08em; text-transform: uppercase; color: var(--muted); margin: 14px 6px 8px; font-weight: 700; }
.badge { display: inline-block; padding: 3px 9px; border-radius: 999px; font-size: 11px; font-weight: 600; background: var(--elev); color: var(--accent); }
.switch { position: relative; width: 46px; height: 26px; flex-shrink: 0; }
.switch input { opacity: 0; width: 0; height: 0; }
.slider { position: absolute; inset: 0; border-radius: 999px; background: var(--elev); border: 1px solid var(--border); transition: .2s; }
.slider:before { content: ""; position: absolute; height: 20px; width: 20px; left: 2px; top: 2px; border-radius: 50%; background: #fff; transition: .22s; box-shadow: 0 1px 3px rgba(0,0,0,0.35); }
.switch input:checked + .slider { background: var(--accent); border-color: var(--accent); }
.switch input:checked + .slider:before { transform: translateX(20px); }
.ntp-hero { display: flex; flex-direction: column; align-items: center; justify-content: center; padding-top: 42px; text-align: center; }
.ntp-logo { height: 56px; margin-bottom: 24px; object-fit: contain; }
.ntp-search { display: flex; width: 100%; max-width: 520px; background: var(--surface); border: 1px solid var(--border); border-radius: 999px; padding: 6px 8px 6px 16px; align-items: center; box-shadow: 0 8px 24px rgba(0,0,0,0.18); }
.ntp-search input { flex: 1; background: none; border: none; outline: none; color: var(--text); font-size: 15px; }
.ntp-go { width: 36px; height: 36px; border-radius: 999px; background: var(--accent); color: #fff; border: none; font-size: 16px; font-weight: 700; }
.shortcuts { display: grid; grid-template-columns: repeat(4, 1fr); gap: 10px; width: 100%; max-width: 520px; margin-top: 24px; }
.tile { background: var(--surface); border: 1px solid var(--border); border-radius: 14px; padding: 12px 6px; text-align: center; text-decoration: none; color: var(--text); font-size: 12px; }
.tile-ico { width: 32px; height: 32px; border-radius: 10px; background: var(--elev); margin: 0 auto 6px; display: flex; align-items: center; justify-content: center; font-weight: 700; color: var(--accent); }
.seg { display: flex; gap: 6px; flex-wrap: wrap; }
.seg button { background: var(--elev); color: var(--text); border: 1px solid var(--border); border-radius: 999px; padding: 6px 12px; font-size: 12px; }
.seg button.active { background: var(--accent); color: #fff; border-color: var(--accent); }
input.field, select.field, textarea.field { width: 100%; background: var(--elev); color: var(--text); border: 1px solid var(--border); border-radius: 12px; padding: 9px 12px; font-size: 13.5px; margin-top: 6px; }
.ntp-media { width:100%; max-width:520px; margin-top:18px; background:var(--surface); border:1px solid var(--border); border-radius:18px; padding:12px 14px; display:flex; align-items:center; justify-content:space-between; gap:10px; text-align:left; }
.m-btn { background:var(--elev); color:var(--text); border:1px solid var(--border); border-radius:999px; padding:7px 11px; font-size:12px; font-weight:600; cursor:pointer; }
.cust-sheet { display:none; width:100%; max-width:520px; margin-top:14px; background:var(--surface); border:1px solid var(--border); border-radius:20px; padding:16px; text-align:left; }
.cust-sheet.open { display:block; }
.cust-sw { width:26px; height:26px; border-radius:50%; border:2px solid transparent; cursor:pointer; }
.cust-sw.active { border-color:var(--text); transform:scale(1.1); }
</style>
</head>
<body>
<div class="wrap" id="app"></div>
<script>
const ROUTE = "$route";
const LOGO_URI = "$logoData";
const SYM_URI = "$symData";
let STATE = $stateJson;

let _reqSeq = 1;
const _pending = {};
window.addEventListener("message", (ev) => {
  const d = ev.data;
  if (!d || !d.__lynxionRespId) return;
  const cb = _pending[d.__lynxionRespId];
  if (cb) {
    delete _pending[d.__lynxionRespId];
    cb(d.result);
  }
});

function ipc(payload) {
  return new Promise((resolve) => {
    const id = _reqSeq++;
    _pending[id] = resolve;
    window.postMessage({ __lynxionReqId: id, payload }, "*");
    setTimeout(() => { if (_pending[id]) { delete _pending[id]; resolve(null); } }, 6000);
  });
}

function go(u) { ipc({ type: "navigate", url: u }); }
async function setSetting(k, v) { STATE.settings[k] = v; await ipc({ type: "updateSettings", patch: { [k]: v } }); }

function toggleHtml(key, title, desc) {
  const chk = STATE.settings[key] ? "checked" : "";
  return '<div class="row"><div><div class="row-title">' + title + '</div><div class="row-desc">' + desc + '</div></div>' +
    '<label class="switch"><input type="checkbox" data-setting="' + key + '" ' + chk + '><span class="slider"></span></label></div>';
}

function render() {
  const root = document.getElementById("app");
  if (ROUTE === "newtab") {
    const scHtml = STATE.settings.showNtpShortcuts ? `
      <div class="shortcuts">
        <a class="tile" href="https://duckduckgo.com"><div class="tile-ico">D</div>DuckDuckGo</a>
        <a class="tile" href="https://youtube.com"><div class="tile-ico">Y</div>YouTube</a>
        <a class="tile" href="https://github.com"><div class="tile-ico">G</div>GitHub</a>
        <a class="tile" href="lynxion://settings"><div class="tile-ico">S</div>Settings</a>
      </div>` : "";
    const mpHtml = (STATE.settings.mediaPlayerEnabled && STATE.settings.showNtpMediaPlayer) ? `
      <div class="ntp-media">
        <div style="min-width:0;flex:1;">
          <div style="font-size:13.5px;font-weight:700;">Lynxion Media Player</div>
          <div style="font-size:11.5px;color:var(--muted);">Control active web media or open player popup</div>
        </div>
        <div style="display:flex;gap:6px;">
          <button type="button" class="m-btn" onclick="ipc({type:'mediaPlayerCmd',action:'seekBack'})">&#9664;&#9664;</button>
          <button type="button" class="m-btn" onclick="ipc({type:'mediaPlayerCmd',action:'toggle'})">&#9654;</button>
          <button type="button" class="m-btn" onclick="ipc({type:'mediaPlayerCmd',action:'seekFwd'})">&#9654;&#9654;</button>
          <button type="button" class="m-btn" onclick="ipc({type:'mediaPlayerCmd',action:'openPopup'})">&#9835;</button>
        </div>
      </div>` : "";
    const accOpts = [
      { id:'blue', hex:'#3B82F6' }, { id:'purple', hex:'#8B5CF6' }, { id:'pink', hex:'#EC4899' },
      { id:'red', hex:'#EF4444' }, { id:'orange', hex:'#F59E0B' }, { id:'green', hex:'#10B981' }, { id:'graphite', hex:'#71717A' }
    ];
    root.innerHTML = `
      <div class="ntp-hero">
        <img class="ntp-logo" src="${'$'}{LOGO_URI}" alt="Lynxion" />
        <form class="ntp-search" id="ntpForm">
          <input id="ntpInput" placeholder="Search ${'$'}{STATE.settings.searchEngine} or insert a link" autocomplete="off" />
          <button class="ntp-go" type="submit">&#8594;</button>
        </form>
        ${'$'}{scHtml}
        ${'$'}{mpHtml}
        <div style="margin-top:24px;display:flex;gap:8px;justify-content:center;flex-wrap:wrap;">
          <span class="badge">Gecko Engine</span>
          <span class="badge">${'$'}{STATE.blockedTotal} Blocked</span>
          <button class="pill-btn" onclick="go('lynxion://shields')">Shields</button>
          <button class="pill-btn" onclick="document.getElementById('custSheet').classList.toggle('open')">&#9998; Customize Lynxion</button>
          <button class="pill-btn" onclick="go('lynxion://settings')">Settings</button>
        </div>
        <div class="cust-sheet" id="custSheet">
          <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:10px;">
            <strong style="font-size:15px;">Customize Lynxion</strong>
            <button type="button" class="m-btn" onclick="document.getElementById('custSheet').classList.remove('open')">&times;</button>
          </div>
          <div class="sec-label" style="margin-top:4px;">Theme</div>
          <div class="seg" style="margin-bottom:12px;">
            <button class="${'$'}{STATE.settings.themeMode==='system'?'active':''}" onclick="setSetting('themeMode','system').then(()=>go('lynxion://newtab'))">System</button>
            <button class="${'$'}{STATE.settings.themeMode==='dark'?'active':''}" onclick="setSetting('themeMode','dark').then(()=>go('lynxion://newtab'))">Dark</button>
            <button class="${'$'}{STATE.settings.themeMode==='light'?'active':''}" onclick="setSetting('themeMode','light').then(()=>go('lynxion://newtab'))">Light</button>
          </div>
          <div class="sec-label">Accent Color</div>
          <div style="display:flex;gap:10px;flex-wrap:wrap;margin-bottom:12px;">
            ${'$'}{accOpts.map(a => `<button type="button" class="cust-sw ${'$'}{STATE.settings.accentColor===a.id?'active':''}" style="background:${'$'}{a.hex};" onclick="setSetting('accentColor','${'$'}{a.id}').then(()=>go('lynxion://newtab'))"></button>`).join("")}
          </div>
          ${'$'}{toggleHtml("showNtpShortcuts", "Show Shortcuts", "Display quick tiles on New Tab")}
          ${'$'}{toggleHtml("accentTint", "Accent Tint Chrome", "Tint browser backdrop with accent color")}
          ${'$'}{STATE.settings.mediaPlayerEnabled ? toggleHtml("showNtpMediaPlayer", "New Tab Media Player", "Show synced media controls card on New Tab") : ""}
        </div>
      </div>`;
    document.getElementById("ntpForm").onsubmit = (e) => {
      e.preventDefault();
      const q = document.getElementById("ntpInput").value.trim();
      if (q) go(q);
    };
    root.querySelectorAll("input[data-setting]").forEach((cb) => {
      cb.onchange = () => setSetting(cb.dataset.setting, cb.checked).then(() => go('lynxion://newtab'));
    });
    return;
  }

  let body = `<div class="topbar"><img src="${'$'}{SYM_URI}" /><h1>Lynxion</h1><button class="pill-btn" onclick="go('lynxion://newtab')">New Tab</button></div>`;

  if (ROUTE === "settings") {
    body += `<div class="sec-label">Appearance &amp; Behavior</div><div class="card">
      <div class="row"><div><div class="row-title">Theme</div><div class="row-desc">Follows system theme or forces Light / Dark UI &amp; Gecko preferredColorScheme</div></div>
        <div class="seg">
          <button class="${'$'}{STATE.settings.themeMode==='system'?'active':''}" onclick="setSetting('themeMode','system').then(()=>go('lynxion://settings'))">System</button>
          <button class="${'$'}{STATE.settings.themeMode==='dark'?'active':''}" onclick="setSetting('themeMode','dark').then(()=>go('lynxion://settings'))">Dark</button>
          <button class="${'$'}{STATE.settings.themeMode==='light'?'active':''}" onclick="setSetting('themeMode','light').then(()=>go('lynxion://settings'))">Light</button>
        </div>
      </div>
      <div class="row"><div><div class="row-title">Accent Color</div></div>
        <div class="seg">
          ${'$'}{["blue","violet","emerald","amber","rose"].map(c => `<button class="${'$'}{STATE.settings.accentColor===c?'active':''}" onclick="setSetting('accentColor','${'$'}{c}').then(()=>go('lynxion://settings'))">${'$'}{c}</button>`).join("")}
        </div>
      </div>
      ${'$'}{toggleHtml("accentTint", "Accent Tint", "Subtly tints surfaces with your selected accent color")}
      ${'$'}{toggleHtml("showHomeButton", "Show Home Button", "Adds Home button beside navigation arrows in the bottom toolbar")}
      ${'$'}{toggleHtml("showNtpShortcuts", "Show New Tab Shortcuts", "Display quick shortcut tiles on lynxion://newtab")}
    </div>`;

    body += `<div class="sec-label">Search Engine</div><div class="card"><div class="row"><div><div class="row-title">Default Search Engine</div></div><div class="seg">
      ${'$'}{["DuckDuckGo","Brave","Startpage","Google","Bing","Kagi"].map(e => `<button class="${'$'}{STATE.settings.searchEngine===e?'active':''}" onclick="setSetting('searchEngine','${'$'}{e}').then(()=>go('lynxion://settings'))">${'$'}{e}</button>`).join("")}
    </div></div></div>`;

    body += `<div class="sec-label">Privacy &amp; Security (LibreWolf Defaults)</div><div class="card">
      ${'$'}{toggleHtml("saveCookiesAndData", "Save Cookies &amp; Site Data", "Keep logins &amp; cookies enabled by default")}
      ${'$'}{toggleHtml("clearOnExit", "Clear Cookies &amp; History on Exit", "Scrub browsing history when closing Lynxion")}
      ${'$'}{toggleHtml("httpsOnlyMode", "HTTPS-Only Mode", "Upgrade HTTP navigations to HTTPS automatically")}
      ${'$'}{toggleHtml("stripTrackingParams", "Strip Tracking Query Params", "Remove fbclid, gclid, utm_* parameters")}
      ${'$'}{toggleHtml("resistFingerprinting", "Resist Fingerprinting", "Mask hardwareConcurrency, DNT, and GPC")}
      ${'$'}{toggleHtml("doNotTrack", "Send Global Privacy Control &amp; DNT", "Transmit Do Not Track headers")}
      ${'$'}{toggleHtml("savePasswords", "Encrypted Password Vault", "Save logins protected by Android Keystore AES-GCM")}
      ${'$'}{toggleHtml("saveAddresses", "Encrypted Address Autofill", "Store contact addresses locally with Keystore encryption")}
    </div>`;

    body += `<div class="sec-label">Shortcuts &amp; Pages</div><div class="card">
      <div class="row" onclick="go('lynxion://shields')"><div><div class="row-title">Shields &amp; Adblock</div><div class="row-desc">uBlock/Brave/Opera blocker &amp; custom filters</div></div><span>&#8594;</span></div>
      <div class="row" onclick="go('lynxion://profiles')"><div><div class="row-title">Profiles</div><div class="row-desc">Active: ${'$'}{STATE.profile.name}</div></div><span>&#8594;</span></div>
      <div class="row" onclick="go('lynxion://passwords')"><div><div class="row-title">Passwords (${'$'}{STATE.passwords.length})</div><div class="row-desc">Keystore-encrypted credentials</div></div><span>&#8594;</span></div>
      <div class="row" onclick="go('lynxion://addresses')"><div><div class="row-title">Addresses (${'$'}{STATE.addresses.length})</div><div class="row-desc">Keystore-encrypted addresses</div></div><span>&#8594;</span></div>
      <div class="row" onclick="go('lynxion://experiments')"><div><div class="row-title">Experiments</div><div class="row-desc">Tab Grid density, Reader View, DRM &amp; flags</div></div><span>&#8594;</span></div>
      <div class="row" onclick="go('lynxion://about')"><div><div class="row-title">About Nebulynx Lynxion</div><div class="row-desc">Version ${LynxionTheme.VERSION} &middot; ${LynxionTheme.STAGE_LABEL}</div></div><span>&#8594;</span></div>
    </div>`;
  } else if (ROUTE === "experiments") {
    body += `<div class="sec-label">Experimental Features (GeckoView)</div><div class="card">
      <div class="row"><div><div class="row-title">Tab Grid Columns</div><div class="row-desc">Switch between 2-column cards or compact 3-column grid</div></div>
        <div class="seg">
          <button class="${'$'}{STATE.settings.tabGridColumns===2?'active':''}" onclick="setSetting('tabGridColumns',2).then(()=>go('lynxion://experiments'))">2 Columns</button>
          <button class="${'$'}{STATE.settings.tabGridColumns===3?'active':''}" onclick="setSetting('tabGridColumns',3).then(()=>go('lynxion://experiments'))">3 Columns</button>
        </div>
      </div>
      ${'$'}{toggleHtml("readerViewExperiment", "Reader View Mode", "Clean distraction-free article reader from bottom menu")}
      ${'$'}{toggleHtml("mediaDownloader", "Media Downloader", "Show video download action in the bottom bar")}
      ${'$'}{toggleHtml("drmSupport", "DRM Support (EME / Widevine)", "Enable protected DRM video playback in Gecko")}
      ${'$'}{toggleHtml("desktopModeDefault", "Desktop User-Agent Default", "Request desktop web layouts by default on new tabs")}
      ${'$'}{toggleHtml("extensionsEnabled", "Experimental WebExtensions UI", "Manage Gecko WebExtensions settings")}
    </div>`;
  } else if (ROUTE === "shields") {
    body += `<div class="sec-label">Shields &amp; uBlock / Brave / Opera Blocker</div><div class="card">
      ${'$'}{toggleHtml("adblockEnabled", "Enable Shields Adblock", "Total blocked: " + STATE.blockedTotal)}
      <div class="row"><div><div class="row-title">Blocking Level</div></div><div class="seg">
        <button class="${'$'}{STATE.settings.adblockLevel==='standard'?'active':''}" onclick="setSetting('adblockLevel','standard').then(()=>go('lynxion://shields'))">Standard</button>
        <button class="${'$'}{STATE.settings.adblockLevel==='aggressive'?'active':''}" onclick="setSetting('adblockLevel','aggressive').then(()=>go('lynxion://shields'))">Aggressive</button>
      </div></div>
      ${'$'}{toggleHtml("cosmeticFiltering", "Cosmetic Element Hiding", "Collapse ad containers and banners")}
      ${'$'}{toggleHtml("antiAdblockDefusal", "Anti-Adblock Scriptlet Defusal", "Defuse adblock detector baits")}
      ${'$'}{toggleHtml("trackerAndCnameBlocking", "Tracker &amp; Telemetry Blocking", "Block analytics, telemetry, and beacons")}
      <div class="row" style="display:block;">
        <div class="row-title">Custom Filter Rules</div>
        <textarea id="txtFilters" class="field" rows="4">${'$'}{STATE.settings.customFilters || ''}</textarea>
        <div style="margin-top:8px;"><button class="pill-primary" onclick="setSetting('customFilters', document.getElementById('txtFilters').value)">Save Filters</button></div>
      </div>
    </div>`;
  } else if (ROUTE === "profiles") {
    body += `<div class="sec-label">Profiles</div><div class="card">` +
      STATE.profiles.map(p => `<div class="row"><div><div class="row-title">${'$'}{p.name}</div><div class="row-desc">${'$'}{p.id === STATE.profile.id ? 'Active profile' : 'Tap Switch to activate'}</div></div><button class="pill-btn" onclick="ipc({type:'switchProfile',id:'${'$'}{p.id}'}).then(()=>go('lynxion://profiles'))">${'$'}{p.id===STATE.profile.id?'Active':'Switch'}</button></div>`).join("") +
      `<div class="row" style="display:block;"><div class="row-title">Create New Profile</div><input id="newProfName" class="field" placeholder="Profile name..." /><div style="margin-top:8px;"><button class="pill-primary" onclick="const n=document.getElementById('newProfName').value.trim(); if(n) ipc({type:'createProfile',name:n}).then(()=>go('lynxion://profiles'))">Create Profile</button></div></div></div>`;
  } else if (ROUTE === "bookmarks") {
    body += `<div class="sec-label">Bookmarks (${'$'}{STATE.bookmarks.length})</div><div class="card">` +
      (STATE.bookmarks.length ? STATE.bookmarks.map(b => `<div class="row"><div style="flex:1;min-width:0;" onclick="go('${'$'}{b.url.replace(/'/g,"\\'")}')"><div class="row-title">${'$'}{b.title}</div><div class="row-desc">${'$'}{b.url}</div></div><button class="pill-btn" onclick="ipc({type:'removeBookmark',url:'${'$'}{b.url.replace(/'/g,"\\'")}' }).then(()=>go('lynxion://bookmarks'))">Delete</button></div>`).join("") : `<div class="row"><div class="row-desc">No bookmarks yet. Tap ☆ inside the menu to bookmark a page.</div></div>`) +
      `</div>`;
  } else if (ROUTE === "history") {
    body += `<div class="sec-label">History (${'$'}{STATE.history.length})</div><div style="margin-bottom:10px;"><button class="pill-btn" onclick="ipc({type:'clearHistory'}).then(()=>go('lynxion://history'))">Clear History</button></div><div class="card">` +
      (STATE.history.length ? STATE.history.map(h => `<div class="row" onclick="go('${'$'}{h.url.replace(/'/g,"\\'")}')"><div><div class="row-title">${'$'}{h.title}</div><div class="row-desc">${'$'}{h.url}</div></div><span>&#8594;</span></div>`).join("") : `<div class="row"><div class="row-desc">No history recorded yet.</div></div>`) +
      `</div>`;
  } else if (ROUTE === "downloads") {
    body += `<div class="sec-label">Downloads (${'$'}{STATE.downloads.length})</div><div style="margin-bottom:10px;"><button class="pill-btn" onclick="ipc({type:'clearDownloads'}).then(()=>go('lynxion://downloads'))">Clear List</button></div><div class="card">` +
      (STATE.downloads.length ? STATE.downloads.map(d => `<div class="row"><div><div class="row-title">${'$'}{d.filename}</div><div class="row-desc">${'$'}{d.url}</div></div><span class="badge">${'$'}{d.status}</span></div>`).join("") : `<div class="row"><div class="row-desc">No downloads yet.</div></div>`) +
      `</div>`;
  } else if (ROUTE === "passwords") {
    body += `<div class="sec-label">Saved Passwords (Keystore AES-GCM)</div><div class="card">` +
      (STATE.passwords.length ? STATE.passwords.map(p => `<div class="row"><div><div class="row-title">${'$'}{p.origin}</div><div class="row-desc">${'$'}{p.username} &middot; ********</div></div><button class="pill-btn" onclick="ipc({type:'deletePassword',id:'${'$'}{p.id}'}).then(()=>go('lynxion://passwords'))">Delete</button></div>`).join("") : `<div class="row"><div class="row-desc">No encrypted passwords stored yet.</div></div>`) +
      `</div>`;
  } else if (ROUTE === "addresses") {
    body += `<div class="sec-label">Saved Addresses (Keystore AES-GCM)</div><div class="card">` +
      (STATE.addresses.length ? STATE.addresses.map(a => `<div class="row"><div><div class="row-title">${'$'}{a.fullName}</div><div class="row-desc">${'$'}{a.street}, ${'$'}{a.cityStateZip}</div></div><button class="pill-btn" onclick="ipc({type:'deleteAddress',id:'${'$'}{a.id}'}).then(()=>go('lynxion://addresses'))">Delete</button></div>`).join("") : `<div class="row"><div class="row-desc">No saved addresses yet.</div></div>`) +
      `<div class="row" style="display:block;"><div class="row-title">Add Address</div><input id="aName" class="field" placeholder="Full Name" /><input id="aStreet" class="field" placeholder="Street" /><input id="aCity" class="field" placeholder="City, State ZIP" /><div style="margin-top:8px;"><button class="pill-primary" onclick="ipc({type:'saveAddress',fullName:aName.value,street:aStreet.value,cityStateZip:aCity.value,phone:'',email:''}).then(()=>go('lynxion://addresses'))">Save Encrypted</button></div></div></div>`;
  } else if (ROUTE === "about") {
    body += `<div class="card" style="padding:20px;">
      <img src="${'$'}{LOGO_URI}" style="height:46px;margin-bottom:10px;" />
      <div class="row-title">Nebulynx Lynxion Version ${LynxionTheme.VERSION} &middot; ${LynxionTheme.STAGE_LABEL}</div>
      <div class="row-desc" style="margin-top:6px;">Android GeckoView Edition &middot; Bottom Omnibox &amp; Tab Grid</div>
      <div class="row-desc" style="margin-top:6px;">${LynxionTheme.COPYRIGHT}</div>
      <div style="margin-top:14px;display:flex;gap:10px;align-items:center;flex-wrap:wrap;">
        <button class="pill-primary" id="btnUpd" onclick="this.textContent='Checking...'; ipc({type:'checkForUpdates'}).then(r => { document.getElementById('updMsg').textContent = (r && r.msg) ? r.msg : 'Checked GitHub Releases'; document.getElementById('btnUpd').textContent='Check for Updates'; })">Check for Updates</button>
        <span id="updMsg" class="row-desc">queries github.com/NebulynxTechnologies/browser/releases</span>
      </div>
    </div>`;
  } else if (ROUTE === "extensions") {
    body += `<div class="sec-label">Built-in Gecko WebExtensions</div><div class="card">
      <div class="row"><div><div class="row-title">Lynxion Shields Engine</div><div class="row-desc">Manifest V2 webRequest blocker + LibreWolf RFP + Reader View</div></div><span class="badge">Active</span></div>
    </div>`;
  }

  root.innerHTML = body;
  root.querySelectorAll("input[data-setting]").forEach((cb) => {
    cb.onchange = () => setSetting(cb.dataset.setting, cb.checked);
  });
}

render();
</script>
</body>
</html>
""".trimIndent()
    }

    fun buildErrorHtml(context: Context, isCrash: Boolean, url: String, detail: String, light: Boolean): String {
        val sym = assetBase64DataUri(context, if (light) "symbolic_light.png" else "symbolic_dark.png", "image/png")
        val bg = if (light) "#F4F4F6" else "#18181B"
        val fg = if (light) "#16161A" else "#FFFFFF"
        val muted = if (light) "#6B6B76" else "#A1A1AA"
        val cardBg = if (light) "#FFFFFF" else "#232328"
        val btnBg = if (light) "#16161A" else "#FFFFFF"
        val btnFg = if (light) "#FFFFFF" else "#18181B"
        val heading = if (isCrash) "oops! it seems like your tab has crashed." else "not connected to the internet."
        val sub = if (isCrash) "Error Code: ${esc(detail)}" else "Please reconnect to the internet to browse the world wide web."
        val detailsBtn = if (isCrash) """<button class="btn-sec" onclick="document.getElementById('detBox').classList.toggle('open')">Details</button>""" else ""
        val detailsBox = if (isCrash) """<div id="detBox" class="det"><strong>Target URL:</strong> ${esc(url)}<br/><strong>Recovery:</strong> Isolated Gecko content process terminated; tap Reload to respawn cleanly.</div>""" else ""
        return """
<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<style>
body { background:$bg; color:$fg; font-family:system-ui,sans-serif; display:flex; align-items:center; justify-content:center; min-height:92vh; padding:28px; }
.box { max-width:460px; width:100%; }
img { width:56px; height:56px; margin-bottom:20px; }
h1 { font-size:26px; line-height:1.22; margin-bottom:10px; font-weight:600; }
p { color:$muted; font-size:13.5px; margin-bottom:22px; }
.actions { display:flex; gap:10px; flex-wrap:wrap; }
.btn-pri { background:$btnBg; color:$btnFg; border:none; border-radius:999px; padding:10px 24px; font-weight:700; font-size:14px; }
.btn-sec { background:transparent; color:$fg; border:1.5px solid $muted; border-radius:999px; padding:9px 22px; font-weight:600; font-size:14px; }
.det { display:none; margin-top:16px; padding:12px 14px; background:$cardBg; border-radius:12px; font-size:12.5px; color:$muted; line-height:1.5; }
.det.open { display:block; }
</style></head>
<body><div class="box">
  <img src="$sym" />
  <h1>$heading</h1>
  <p>$sub</p>
  <div class="actions">
    <button class="btn-pri" onclick="location.href='${esc(url.ifBlank { "lynxion://newtab" })}'">Reload</button>
    $detailsBtn
  </div>
  $detailsBox
</div></body></html>
""".trimIndent()
    }

    private fun buildStateJson(storage: LynxionStorage, light: Boolean): String {
        val s = storage.settings
        val prof = storage.activeProfile()
        val obj = JSONObject()
        obj.put("light", light)
        obj.put("blockedTotal", storage.blockedAdsTotal)
        obj.put("profile", JSONObject().apply {
            put("id", prof.id); put("name", prof.name); put("avatarColor", prof.avatarColor)
        })
        obj.put("profiles", JSONArray().apply {
            for (p in storage.profiles) {
                put(JSONObject().apply { put("id", p.id); put("name", p.name) })
            }
        })
        obj.put("settings", JSONObject().apply {
            put("themeMode", s.themeMode)
            put("accentColor", s.accentColor)
            put("accentTint", s.accentTint)
            put("showHomeButton", s.showHomeButton)
            put("searchEngine", s.searchEngine)
            put("showNtpShortcuts", s.showNtpShortcuts)
            put("showNtpMediaPlayer", s.showNtpMediaPlayer)
            put("saveCookiesAndData", s.saveCookiesAndData)
            put("clearOnExit", s.clearOnExit)
            put("httpsOnlyMode", s.httpsOnlyMode)
            put("stripTrackingParams", s.stripTrackingParams)
            put("resistFingerprinting", s.resistFingerprinting)
            put("doNotTrack", s.doNotTrack)
            put("savePasswords", s.savePasswords)
            put("saveAddresses", s.saveAddresses)
            put("adblockEnabled", s.adblockEnabled)
            put("adblockLevel", s.adblockLevel)
            put("cosmeticFiltering", s.cosmeticFiltering)
            put("antiAdblockDefusal", s.antiAdblockDefusal)
            put("trackerAndCnameBlocking", s.trackerAndCnameBlocking)
            put("customFilters", s.customFilters)
            put("tabGridColumns", s.tabGridColumns)
            put("readerViewExperiment", s.readerViewExperiment)
            put("mediaDownloader", s.mediaDownloader)
            put("mediaPlayerEnabled", s.mediaPlayerEnabled)
            put("drmSupport", s.drmSupport)
            put("desktopModeDefault", s.desktopModeDefault)
            put("extensionsEnabled", s.extensionsEnabled)
        })
        obj.put("bookmarks", JSONArray().apply {
            for (b in storage.bookmarks) put(JSONObject().apply { put("title", b.title); put("url", b.url) })
        })
        obj.put("history", JSONArray().apply {
            for (h in storage.history.take(80)) put(JSONObject().apply { put("title", h.title); put("url", h.url) })
        })
        obj.put("downloads", JSONArray().apply {
            for (d in storage.downloads) put(JSONObject().apply { put("filename", d.filename); put("url", d.url); put("status", d.status) })
        })
        obj.put("passwords", JSONArray().apply {
            for (p in storage.passwords) put(JSONObject().apply { put("id", p.id); put("origin", p.origin); put("username", p.username) })
        })
        obj.put("addresses", JSONArray().apply {
            for (a in storage.addresses) put(JSONObject().apply { put("id", a.id); put("fullName", a.fullName); put("street", a.street); put("cityStateZip", a.cityStateZip) })
        })
        return obj.toString()
    }
}
