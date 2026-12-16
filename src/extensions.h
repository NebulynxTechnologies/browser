#pragma once

#include "browser_state.h"

#include <windows.h>
#include <string>
#include <vector>

namespace lynxion {

struct ContentScriptSpec {
    std::vector<std::string> matches;
    std::vector<std::string> excludeMatches;
    std::vector<std::string> jsFiles;
    std::vector<std::string> cssFiles;
    std::string runAt = "document_idle"; // document_start | document_end | document_idle
};

struct ChromeExtension {
    std::string id;
    std::string name;
    std::string version;
    std::string description;
    std::string sourceType = "chrome"; // chrome | firefox
    int manifestVersion = 3;
    std::wstring folderPath;
    bool enabled = true;
    std::string popupRelPath;
    std::string optionsRelPath;
    std::vector<std::string> permissions;
    std::vector<ContentScriptSpec> contentScripts;
    std::string manifestJsonRaw;
};

class ExtensionManager {
public:
    void loadForProfile(const BrowserState& state);
    void save(const BrowserState& state) const;

    const std::vector<ChromeExtension>& extensions() const { return m_extensions; }
    const ChromeExtension* findById(const std::string& id) const;

    bool installUnpacked(const BrowserState& state, const std::wstring& folderPath, std::string& outError, std::string& outId);
    bool installXpiPackage(const BrowserState& state, const std::wstring& xpiPath, std::string& outError, std::string& outId);
    static bool downloadAndExtractWebStoreCrx(
        const std::wstring& profileDir,
        const std::string& webStoreId,
        std::wstring& outExtractDir,
        std::string& outError);
    static bool downloadAndExtractFirefoxXpi(
        const std::wstring& profileDir,
        const std::string& xpiUrl,
        const std::string& slug,
        std::wstring& outExtractDir,
        std::string& outError);
    bool registerWebStoreFolder(
        const BrowserState& state,
        const std::string& webStoreId,
        const std::wstring& extractDir,
        std::string& outError,
        std::string& outName,
        const std::string& sourceType = "chrome");
    bool installFromWebStore(
        const BrowserState& state,
        const std::string& webStoreId,
        std::string& outError,
        std::string& outInstalledId,
        std::string& outName);
    bool installFromFirefoxAmo(
        const BrowserState& state,
        const std::string& xpiUrl,
        const std::string& slug,
        std::string& outError,
        std::string& outInstalledId,
        std::string& outName);
    bool setEnabled(const BrowserState& state, const std::string& id, bool enabled);
    bool removeExtension(const BrowserState& state, const std::string& id);
    bool reloadExtension(const BrowserState& state, const std::string& id);

    // Storage for chrome.storage.local / sync backed by profile ext_storage/<id>.json
    json::Value getStorage(const BrowserState& state, const std::string& extId) const;
    void setStorage(const BrowserState& state, const std::string& extId, const json::Object& kv);
    void removeStorageKeys(const BrowserState& state, const std::string& extId, const std::vector<std::string>& keys);
    void clearStorage(const BrowserState& state, const std::string& extId);

    // Generates JS injections for WKUserContentController (atDocumentStart & atDocumentEnd)
    std::string buildContentScriptBundle(const BrowserState& state, bool atDocumentStart) const;

    // Injects "Add to Lynxion" support on Chrome Web Store when enabled in lynxion://experiments
    std::string buildChromeWebStoreScript(const BrowserState& state) const;

    // Builds self-contained HTML for extension popup/options page with chrome.* runtime shims
    std::string buildExtensionPageHtml(const BrowserState& state, const std::string& extId, bool optionsPage = false) const;

    json::Value toJson() const;

private:
    bool parseManifestFolder(const std::wstring& folderPath, bool enabled, ChromeExtension& outExt, std::string& outError) const;

    std::vector<ChromeExtension> m_extensions;
};

// Opens a native Windows folder chooser for unpacked Chrome/Firefox extensions or .xpi packages
std::wstring pickExtensionFolderDialog(HWND ownerHwnd);
std::wstring pickXpiFileDialog(HWND ownerHwnd);

} // namespace lynxion
