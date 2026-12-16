const NATIVE_APP = "lynxionBridge";

let config = {
  adblockEnabled: true,
  adblockLevel: "standard",
  trackerBlocking: true,
  stripParams: true,
  blockPing: true,
  pausedHosts: [],
  customFilters: ""
};

const AD_DOMAINS = [
  "doubleclick.net", "googlesyndication.com", "googleadservices.com", "adservice.google.com",
  "adnxs.com", "rubiconproject.com", "pubmatic.com", "openx.net", "criteo.com", "taboola.com",
  "outbrain.com", "amazon-adsystem.com", "casalemedia.com", "moatads.com", "ads.yahoo.com",
  "advertising.com", "adform.net", "revcontent.com", "mgid.com", "popads.net", "propellerads.com"
];

const TRACKER_DOMAINS = [
  "google-analytics.com", "googletagmanager.com", "connect.facebook.net", "pixel.facebook.com",
  "analytics.tiktok.com", "mc.yandex.ru", "hotjar.com", "mixpanel.com", "segment.io", "amplitude.com",
  "sentry.io", "scorecardresearch.com", "quantserve.com", "bugsnag.com", "fullstory.com"
];

const STRIP_QUERY_KEYS = [
  "fbclid", "gclid", "gclsrc", "dclid", "wbraid", "gbraid", "yclid",
  "msclkid", "mc_cid", "mc_eid", "igshid", "_hsenc", "_hsmi", "mkt_tok"
];

let customBlockDomains = [];
let customAllowDomains = [];

function rebuildCustomFilterLists() {
  customBlockDomains = [];
  customAllowDomains = [];
  const raw = String(config.customFilters || "");
  for (const lineRaw of raw.split(/\r?\n/)) {
    const line = lineRaw.trim().toLowerCase();
    if (!line || line.startsWith("!") || line.includes("##")) continue;
    if (line.startsWith("@@||")) {
      const dom = line.slice(4).split(/[\^\/\$]/)[0];
      if (dom) customAllowDomains.push(dom);
    } else if (line.startsWith("||")) {
      const dom = line.slice(2).split(/[\^\/\$]/)[0];
      if (dom) customBlockDomains.push(dom);
    }
  }
}

function hostMatches(host, list) {
  for (let i = 0; i < list.length; i++) {
    const d = list[i];
    if (host === d || host.endsWith("." + d)) return true;
  }
  return false;
}

function isPaused(originUrl) {
  if (!originUrl) return false;
  try {
    const h = new URL(originUrl).hostname.toLowerCase();
    return hostMatches(h, config.pausedHosts || []);
  } catch (_) {
    return false;
  }
}

async function syncConfig() {
  try {
    const res = await browser.runtime.sendNativeMessage(NATIVE_APP, { type: "getShieldsConfig" });
    if (res && typeof res === "object") {
      config = Object.assign(config, res);
      rebuildCustomFilterLists();
    }
  } catch (_) {}
}

syncConfig();
setInterval(syncConfig, 3500);

browser.webRequest.onBeforeRequest.addListener(
  function(details) {
    try {
      const u = new URL(details.url);
      if (u.protocol !== "http:" && u.protocol !== "https:") return {};

      const initiator = details.originUrl || details.documentUrl || details.url;
      if (!config.adblockEnabled || config.adblockLevel === "off" || isPaused(initiator)) return {};

      const host = u.hostname.toLowerCase();
      if (hostMatches(host, customAllowDomains)) return {};

      if (hostMatches(host, customBlockDomains) || hostMatches(host, AD_DOMAINS)) {
        browser.runtime.sendNativeMessage(NATIVE_APP, { type: "adblockHit", url: details.url }).catch(() => {});
        return { cancel: true };
      }
      if (config.trackerBlocking && hostMatches(host, TRACKER_DOMAINS)) {
        browser.runtime.sendNativeMessage(NATIVE_APP, { type: "adblockHit", url: details.url }).catch(() => {});
        return { cancel: true };
      }
      if (config.blockPing && details.type === "beacon") {
        browser.runtime.sendNativeMessage(NATIVE_APP, { type: "adblockHit", url: details.url }).catch(() => {});
        return { cancel: true };
      }
      if (config.adblockLevel === "aggressive" && /^(ads?|tracker|metrics|telemetry|pixel)\./i.test(host)) {
        browser.runtime.sendNativeMessage(NATIVE_APP, { type: "adblockHit", url: details.url }).catch(() => {});
        return { cancel: true };
      }

      if (config.stripParams && details.type === "main_frame") {
        let changed = false;
        for (const k of Array.from(u.searchParams.keys())) {
          if (k.startsWith("utm_") || STRIP_QUERY_KEYS.includes(k.toLowerCase())) {
            u.searchParams.delete(k);
            changed = true;
          }
        }
        if (changed) {
          return { redirectUrl: u.toString() };
        }
      }
    } catch (_) {}
    return {};
  },
  { urls: ["<all_urls>"] },
  ["blocking"]
);
