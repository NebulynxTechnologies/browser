# Nebulynx Lynxion

A fast, minimalist Windows desktop web browser built with **C++20**, **WebKit2**, and **Direct2D/DirectWrite**, preserving a sleek borderless blueprint layout while integrating essential productivity and privacy features inspired by Arc, Dia, Chrome, Helium, Firefox, and LibreWolf.

## Features
- **Minimalist Blueprint + Multi-Browser UI**:
  - **Arc**: Split View (`Ctrl+Shift+S`), Command Palette (`Ctrl+K`), Pinned Tabs (right-click tab menu).
  - **Dia**: Toggleable **Page Sidekick** companion drawer (`Ctrl+E`) for page summaries, link extraction, privacy audits, and contextual Q&A.
  - **Chrome**: Bookmarks (`Ctrl+D`, optional Bookmarks Bar), History (`Ctrl+H`), Downloads (`Ctrl+J`), Find in Page (`Ctrl+F`), Profile Switcher, and Extensions menu.
  - **Helium**: Clean protocol/security lock badge in the omnibox (`Copy Clean URL`), optional Compact Header mode, and low-clutter dark/light chrome.
  - **Firefox**: Built-in **Reader View** (`Alt+R`), Tracking Shield badge counter, Tab context actions, Reopen Closed Tab (`Ctrl+Shift+T`).
  - **LibreWolf**: Persistent cookies & site data enabled by default with toggleable Cookie Policy, Clear on Exit, HTTPS-Only mode, URL tracking parameter stripping, anti-fingerprinting (`hardwareConcurrency`, canvas, WebGL masking), and Global Privacy Control / DNT.
- **Browser-Synced Web Page Dark Mode**:
  - Web pages automatically receive CSS `prefers-color-scheme: dark` or `prefers-color-scheme: light` matching the browser's theme—without forced dark CSS inversion.
- **macOS-Inspired `lynxion://` System Settings & Built-in Protocol**:
  - `lynxion://newtab`, `lynxion://settings`, `lynxion://shields`, `lynxion://profiles`, `lynxion://extensions`, `lynxion://bookmarks`, `lynxion://history`, `lynxion://downloads`, `lynxion://about`.
- **Brave / Opera / uBlock Origin Adblock Engine**:
  - Network, popup, tracker, CNAME, cosmetic CSS, anti-adblock bait defusal, and custom uBlock/ABP filter rules (`||domain.com^`, `@@||allow.com^`, `##selector`).
- **Experimental Chrome Extension Support**:
  - Load unpacked Chrome MV2/MV3 extensions (`manifest.json`), supporting `content_scripts`, `chrome.storage`, `chrome.runtime`, `chrome.tabs`, `chrome.scripting`, `chrome.action`, and popup pages.

## Build (Windows x64)
```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" -B build -G "Visual Studio 17 2022" -A x64
& "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" --build build --config Release
.\build\Release\lynxion.exe
```
