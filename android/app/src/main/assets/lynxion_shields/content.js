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

  // Apply cosmetic CSS & anti-adblock + LibreWolf RFP from native config
  browser.runtime.sendNativeMessage(NATIVE_APP, { type: "getShieldsConfig" }).then((cfg) => {
    if (!cfg || typeof cfg !== "object") return;
    if (document.documentElement && document.documentElement.dataset &&
        document.documentElement.dataset.lynxionInternal === "1") {
      return;
    }

    if (cfg.adblockEnabled && cfg.cosmeticFiltering) {
      const style = document.createElement("style");
      style.id = "__lynxion_cosmetic";
      style.textContent = `
        .adsbygoogle, ins.adsbygoogle, [id^="google_ads_"], [id^="div-gpt-ad"],
        .ad-banner, .ad-container, .ad-wrapper, .ad-slot, .taboola-widget, .OUTBRAIN,
        iframe[src*="doubleclick.net"], iframe[src*="googlesyndication.com"],
        [data-ad-slot], [data-ad-unit], [data-testid="ad-unit"] {
          display: none !important;
          height: 0 !important;
          overflow: hidden !important;
        }
      `;
      (document.head || document.documentElement).appendChild(style);
    }

    if (cfg.adblockEnabled && cfg.antiAdblockDefusal) {
      try {
        const s = document.createElement("script");
        s.textContent = `
          try {
            window.canRunAds = true;
            window.isAdBlockActive = false;
            window.adBlockDetected = false;
            if (!window.adsbygoogle) window.adsbygoogle = { loaded: true, push: function(){} };
          } catch (_) {}
        `;
        (document.head || document.documentElement).appendChild(s);
        s.remove();
      } catch (_) {}
    }

    if (cfg.resistFingerprinting) {
      try {
        const s = document.createElement("script");
        s.textContent = `
          try {
            Object.defineProperty(Navigator.prototype, 'hardwareConcurrency', { get: () => 4, configurable: true });
            Object.defineProperty(Navigator.prototype, 'doNotTrack', { get: () => '1', configurable: true });
            Object.defineProperty(Navigator.prototype, 'globalPrivacyControl', { get: () => true, configurable: true });
          } catch (_) {}
        `;
        (document.head || document.documentElement).appendChild(s);
        s.remove();
      } catch (_) {}
    }
  }).catch(() => {});

  // Password form capture for DPAPI/Keystore encrypted vault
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
