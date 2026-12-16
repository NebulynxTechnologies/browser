(function() {
  if (window.__lynxionAndroidShields) return;
  window.__lynxionAndroidShields = true;
  const NATIVE_APP = "lynxionBridge";

  // Bridge internal lynxion:// pages rendered via data:/blob: HTML back to Kotlin
  window.addEventListener("message", async (ev) => {
    try {
      const data = ev.data;
      if (!data || !data.__lynxionReqId || !data.payload) return;
      const resp = await browser.runtime.sendNativeMessage(NATIVE_APP, data.payload);
      window.postMessage({ __lynxionRespId: data.__lynxionReqId, result: resp }, "*");
    } catch (err) {
      if (ev && ev.data && ev.data.__lynxionReqId) {
        window.postMessage({ __lynxionRespId: ev.data.__lynxionReqId, error: String(err) }, "*");
      }
    }
  });

  function isHostPaused(host, pausedList) {
    if (!host || !pausedList) return false;
    const h = host.toLowerCase();
    return pausedList.some(d => h === d || h.endsWith("." + d));
  }

  function extractCustomCosmeticCss(rawFilters, host) {
    const selectors = [];
    for (const lineRaw of String(rawFilters || "").split(/\r?\n/)) {
      const line = lineRaw.trim();
      if (!line || line.startsWith("!")) continue;
      const idx = line.indexOf("##");
      if (idx < 0) continue;
      const domPart = line.slice(0, idx).trim().toLowerCase();
      const sel = line.slice(idx + 2).trim();
      if (!sel) continue;
      if (!domPart || domPart.split(",").some(d => host === d.trim() || host.endsWith("." + d.trim()))) {
        selectors.push(sel);
      }
    }
    return selectors.length ? (selectors.join(",") + " { display: none !important; height: 0 !important; }") : "";
  }

  browser.runtime.sendNativeMessage(NATIVE_APP, { type: "getShieldsConfig" }).then((cfg) => {
    if (!cfg || typeof cfg !== "object") return;
    if (document.documentElement && document.documentElement.dataset &&
        document.documentElement.dataset.lynxionInternal === "1") {
      return;
    }

    const curHost = (location.hostname || "").toLowerCase();
    const paused = isHostPaused(curHost, cfg.pausedHosts || []);
    const shieldsActive = cfg.adblockEnabled && cfg.adblockLevel !== "off" && !paused;

    // 1. Cosmetic Filtering + Custom ##rules
    if (shieldsActive && cfg.cosmeticFiltering) {
      const style = document.createElement("style");
      style.id = "__lynxion_cosmetic";
      let css = `
        .adsbygoogle, ins.adsbygoogle, [id^="google_ads_"], [id^="div-gpt-ad"],
        .ad-banner, .ad-container, .ad-wrapper, .ad-slot, .taboola-widget, .OUTBRAIN,
        iframe[src*="doubleclick.net"], iframe[src*="googlesyndication.com"],
        [data-ad-slot], [data-ad-unit], [data-testid="ad-unit"] {
          display: none !important;
          height: 0 !important;
          overflow: hidden !important;
        }
      `;
      css += extractCustomCosmeticCss(cfg.customFilters, curHost);
      style.textContent = css;
      (document.head || document.documentElement).appendChild(style);
    }

    // 2. Appearance & Accessibility CSS (Zoom, Min Font, Reduce Motion, High Contrast, Hide Images)
    let pageCss = "";
    if (cfg.reduceMotion) {
      pageCss += "*, *::before, *::after { animation-duration: 0.001ms !important; transition-duration: 0.001ms !important; scroll-behavior: auto !important; }\n";
    }
    if (cfg.highContrastWeb) {
      pageCss += "html { filter: contrast(1.18) saturate(1.08); }\n";
    }
    if (cfg.loadsImages === false) {
      pageCss += "img, picture, video[poster] { opacity: 0 !important; }\n";
    }
    if (cfg.minimumFontSize && cfg.minimumFontSize > 0) {
      pageCss += `body, p, li, span, td, div { font-size: max(1em, ${cfg.minimumFontSize}px); }\n`;
    }
    if (cfg.defaultPageZoom && Math.abs(cfg.defaultPageZoom - 1.0) > 0.03) {
      pageCss += `html { zoom: ${cfg.defaultPageZoom}; }\n`;
    }
    if (pageCss) {
      const st = document.createElement("style");
      st.id = "__lynxion_a11y";
      st.textContent = pageCss;
      (document.head || document.documentElement).appendChild(st);
    }

    // 3. Referrer Trimming
    if (cfg.referrerTrimming) {
      try {
        const meta = document.createElement("meta");
        meta.name = "referrer";
        meta.content = "strict-origin-when-cross-origin";
        (document.head || document.documentElement).appendChild(meta);
      } catch (_) {}
    }

    // 4. Page-context Privacy & Anti-Adblock Hardening
    const injectPieces = [];
    if (shieldsActive && cfg.antiAdblockDefusal) {
      injectPieces.push(`
        window.canRunAds = true;
        window.isAdBlockActive = false;
        window.adBlockDetected = false;
        if (!window.adsbygoogle) window.adsbygoogle = { loaded: true, push: function(){} };
      `);
    }
    if (cfg.doNotTrack || cfg.resistFingerprinting) {
      injectPieces.push(`
        Object.defineProperty(Navigator.prototype, 'doNotTrack', { get: () => '1', configurable: true });
        Object.defineProperty(Navigator.prototype, 'globalPrivacyControl', { get: () => true, configurable: true });
      `);
    }
    if (cfg.resistFingerprinting) {
      injectPieces.push(`
        Object.defineProperty(Navigator.prototype, 'hardwareConcurrency', { get: () => 4, configurable: true });
      `);
    }
    if (cfg.spoofTimezoneUtc) {
      injectPieces.push(`
        Date.prototype.getTimezoneOffset = function() { return 0; };
        const _origRO = Intl.DateTimeFormat.prototype.resolvedOptions;
        Intl.DateTimeFormat.prototype.resolvedOptions = function() {
          const r = _origRO.apply(this, arguments);
          r.timeZone = 'UTC';
          return r;
        };
      `);
    }
    if (cfg.blockBatteryAndSensors) {
      injectPieces.push(`
        if (navigator.getBattery) navigator.getBattery = () => Promise.reject(new DOMException('Blocked by Lynxion', 'NotAllowedError'));
        if (navigator.getGamepads) navigator.getGamepads = () => [];
      `);
    }
    if (cfg.blockWebRtcLeak) {
      injectPieces.push(`
        if (window.RTCPeerConnection) {
          const _OrigRTC = window.RTCPeerConnection;
          window.RTCPeerConnection = function(conf, cons) {
            conf = Object.assign({}, conf || {}, { iceTransportPolicy: 'relay', iceServers: [] });
            return new _OrigRTC(conf, cons);
          };
          window.RTCPeerConnection.prototype = _OrigRTC.prototype;
        }
      `);
    }
    if (cfg.blockPing) {
      injectPieces.push(`
        if (navigator.sendBeacon) navigator.sendBeacon = () => false;
      `);
    }
    if (injectPieces.length > 0) {
      try {
        const s = document.createElement("script");
        s.textContent = "(function(){ try { " + injectPieces.join("\n") + " } catch(_){} })();";
        (document.head || document.documentElement).appendChild(s);
        s.remove();
      } catch (_) {}
    }
  }).catch(() => {});

  // Password form capture for Keystore encrypted vault
  document.addEventListener("submit", (e) => {
    try {
      const form = e.target;
      if (!form || !form.querySelector) return;
      const pw = form.querySelector('input[type="password"]');
      if (pw && pw.value) {
        const userEl = form.querySelector('input[type="email"], input[name*="user"], input[name*="login"], input[type="text"]');
        browser.runtime.sendNativeMessage(NATIVE_APP, {
          type: "capturePassword",
          origin: location.origin,
          username: (userEl && userEl.value) ? userEl.value : "account",
          password: pw.value
        }).catch(() => {});
      }
    } catch (_) {}
  }, true);

  // Media Player Bridge for active page <video> and <audio> elements
  window.__lynxionMediaAction = function(action, val) {
    const els = Array.from(document.querySelectorAll("video, audio"));
    if (!els.length) return false;
    const primary = els.find(el => !el.paused && !el.ended) || els.find(el => (el.currentTime || 0) > 0) || els[0];
    if (action === "toggle") {
      if (primary.paused) primary.play().catch(() => {});
      else primary.pause();
    } else if (action === "seekBack") {
      primary.currentTime = Math.max(0, (primary.currentTime || 0) - 10);
    } else if (action === "seekFwd") {
      primary.currentTime = (primary.currentTime || 0) + 10;
    } else if (action === "mute") {
      primary.muted = !primary.muted;
    } else if (action === "volume" && typeof val === "number") {
      primary.volume = Math.max(0, Math.min(1, val));
    }
    try { window.__lynxionPushMediaSnapshot(); } catch (_) {}
    return true;
  };

  window.__lynxionPushMediaSnapshot = function() {
    const els = Array.from(document.querySelectorAll("video, audio"));
    const primary = els.find(el => !el.paused && !el.ended) || els.find(el => (el.currentTime || 0) > 0) || els[0] || null;
    if (!primary) return;
    const msMeta = (navigator.mediaSession && navigator.mediaSession.metadata) ? navigator.mediaSession.metadata : null;
    const msTitle = (msMeta && msMeta.title) ? (msMeta.artist ? (msMeta.title + " — " + msMeta.artist) : msMeta.title) : "";
    const options = [];
    const seen = new Set();
    els.forEach((el, idx) => {
      const isVid = el.tagName === "VIDEO";
      const h = el.videoHeight || 0;
      const q = isVid ? (h > 0 ? (h + "p") : "Video") : "Audio";
      const cur = el.currentSrc || el.src || "";
      if (cur && (cur.startsWith("http://") || cur.startsWith("https://")) && !seen.has(cur)) {
        seen.add(cur);
        options.push({ label: (isVid ? "Playing Video #" : "Audio #") + (idx + 1) + " (" + q + ")", url: cur, quality: q, kind: isVid ? "video" : "audio" });
      }
      el.querySelectorAll("source").forEach(s => {
        if (s.src && (s.src.startsWith("http://") || s.src.startsWith("https://")) && !seen.has(s.src)) {
          seen.add(s.src);
          const sq = s.getAttribute("label") || s.getAttribute("res") || q;
          options.push({ label: (isVid ? "Stream " : "Audio ") + String(sq), url: s.src, quality: String(sq), kind: isVid ? "video" : "audio" });
        }
      });
    });
    browser.runtime.sendNativeMessage(NATIVE_APP, {
      type: "mediaSnapshot",
      pageUrl: location.href,
      hasMedia: true,
      playing: !primary.paused && !primary.ended,
      muted: !!primary.muted,
      volume: typeof primary.volume === "number" ? primary.volume : 1,
      currentTime: primary.currentTime || 0,
      duration: Number.isFinite(primary.duration) ? primary.duration : 0,
      title: msTitle || document.title || location.hostname || "Web Media",
      sourceUrl: primary.currentSrc || primary.src || location.href,
      options: options
    }).catch(() => {});
  };

  document.addEventListener("play", () => { try { window.__lynxionPushMediaSnapshot(); } catch (_) {} }, true);
  document.addEventListener("pause", () => { try { window.__lynxionPushMediaSnapshot(); } catch (_) {} }, true);
  document.addEventListener("loadedmetadata", () => { try { window.__lynxionPushMediaSnapshot(); } catch (_) {} }, true);
  setInterval(() => {
    if (document.querySelector("video, audio")) {
      try { window.__lynxionPushMediaSnapshot(); } catch (_) {}
    }
  }, 2500);

  // Extract downloadable media sources from active page for Media Downloader
  window.__lynxionExtractMedia = function() {
    window.__lynxionPushMediaSnapshot();
    const found = new Set();
    document.querySelectorAll("video, audio, source").forEach(el => {
      const u = el.currentSrc || el.src;
      if (u && (u.startsWith("http://") || u.startsWith("https://"))) found.add(u);
    });
    return Array.from(found);
  };

  // Reader View toggle helper callable from native Kotlin
  window.__lynxionToggleReaderView = function() {
    const existing = document.getElementById("__lynxion_reader_overlay");
    if (existing) {
      existing.remove();
      document.documentElement.style.overflow = "";
      return false;
    }
    const article = document.querySelector("article") || document.querySelector("main") || document.body;
    const paras = Array.from(article.querySelectorAll("h1,h2,h3,p,blockquote,li"))
      .filter(el => (el.innerText || "").trim().length > 25)
      .slice(0, 140);
    const title = document.title || location.hostname;
    const ov = document.createElement("div");
    ov.id = "__lynxion_reader_overlay";
    ov.style.cssText = "position:fixed;inset:0;z-index:2147483647;overflow:auto;background:#141416;color:#f4f4f6;padding:24px 18px 80px;font-family:Outfit,system-ui,sans-serif;line-height:1.72;";
    const wrap = document.createElement("div");
    wrap.style.cssText = "max-width:680px;margin:0 auto;";
    const close = document.createElement("button");
    close.textContent = "Close Reader";
    close.style.cssText = "background:#27272b;color:#f4f4f6;border:1px solid #3f3f46;border-radius:999px;padding:8px 16px;font-size:13px;margin-bottom:18px;";
    close.onclick = () => { ov.remove(); document.documentElement.style.overflow = ""; };
    const h = document.createElement("h1");
    h.textContent = title;
    h.style.cssText = "font-size:24px;line-height:1.25;margin-bottom:14px;";
    wrap.appendChild(close);
    wrap.appendChild(h);
    for (const p of paras) {
      const node = document.createElement(p.tagName.toLowerCase());
      node.textContent = p.innerText.trim();
      node.style.cssText = "margin-bottom:12px;color:#e4e4e7;";
      wrap.appendChild(node);
    }
    ov.appendChild(wrap);
    document.body.appendChild(ov);
    document.documentElement.style.overflow = "hidden";
    return true;
  };
})();
