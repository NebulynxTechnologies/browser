#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace lynxion {

std::string base64Encode(const uint8_t* data, size_t len);
std::string base64EncodeBytes(const std::string& bytes);

class AssetStore {
public:
    void initialize();
    ~AssetStore();

    const std::string& iconDarkDataUri() const { return m_iconDarkDataUri; }
    const std::string& iconLightDataUri() const { return m_iconLightDataUri; }
    const std::string& symbolicDarkDataUri() const { return m_symbolicDarkDataUri; }
    const std::string& symbolicLightDataUri() const { return m_symbolicLightDataUri; }
    const std::string& logoDarkDataUri() const { return m_logoDarkDataUri; }
    const std::string& logoLightDataUri() const { return m_logoLightDataUri; }
    const std::string& systemIconDataUri() const { return m_systemIconDataUri; }
    const std::string& outfitFontCss() const { return m_outfitFontCss; }

    IDWriteFontCollection* outfitFontCollection(IDWriteFactory* dwriteFactory);
    const wchar_t* uiFontFamilyName() const { return m_outfitLoaded ? L"Outfit" : L"Segoe UI"; }

    // Decodes any PNG/ICO/JPEG/GIF/BMP memory buffer into a Direct2D bitmap
    ID2D1Bitmap* decodeBitmapFromMemory(
        ID2D1RenderTarget* rt, const uint8_t* data, size_t len);
    ID2D1Bitmap* decodeBitmapFromFile(
        ID2D1RenderTarget* rt, const std::wstring& filePath);

    const std::wstring& iconDarkPath() const { return m_iconDarkPath; }
    const std::wstring& iconLightPath() const { return m_iconLightPath; }
    const std::wstring& symbolicDarkPath() const { return m_symbolicDarkPath; }
    const std::wstring& symbolicLightPath() const { return m_symbolicLightPath; }
    const std::wstring& appIconPath() const { return m_appIconPath; }

private:
    IWICImagingFactory* ensureWic();

    std::wstring m_assetsDir;
    std::wstring m_outfitPath;
    std::wstring m_iconDarkPath;
    std::wstring m_iconLightPath;
    std::wstring m_symbolicDarkPath;
    std::wstring m_symbolicLightPath;
    std::wstring m_appIconPath;

    std::string m_iconDarkDataUri;
    std::string m_iconLightDataUri;
    std::string m_symbolicDarkDataUri;
    std::string m_symbolicLightDataUri;
    std::string m_logoDarkDataUri;
    std::string m_logoLightDataUri;
    std::string m_systemIconDataUri;
    std::string m_outfitFontCss;

    bool m_outfitLoaded = false;
    bool m_fontCollectionAttempted = false;
    IDWriteFontCollection* m_outfitCollection = nullptr;
    IWICImagingFactory* m_wicFactory = nullptr;
};

AssetStore& assets();

} // namespace lynxion
