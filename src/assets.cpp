#include "assets.h"

#include <dwrite_3.h>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace lynxion {

std::string base64Encode(const uint8_t* data, size_t len) {
    static constexpr char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < len) v |= static_cast<uint32_t>(data[i + 2]);
        out.push_back(kTbl[(v >> 18) & 0x3F]);
        out.push_back(kTbl[(v >> 12) & 0x3F]);
        out.push_back((i + 1 < len) ? kTbl[(v >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < len) ? kTbl[v & 0x3F] : '=');
    }
    return out;
}

std::string base64EncodeBytes(const std::string& bytes) {
    return base64Encode(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

static std::string readBinaryFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

AssetStore& assets() {
    static AssetStore instance;
    return instance;
}

AssetStore::~AssetStore() {
    if (m_outfitCollection) {
        m_outfitCollection->Release();
        m_outfitCollection = nullptr;
    }
    if (m_wicFactory) {
        m_wicFactory->Release();
        m_wicFactory = nullptr;
    }
    if (m_outfitLoaded && !m_outfitPath.empty()) {
        RemoveFontResourceExW(m_outfitPath.c_str(), FR_PRIVATE, nullptr);
    }
}

void AssetStore::initialize() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    fs::path exeDir = fs::path(exePath).parent_path();
    fs::path assetsDir = exeDir / "assets";
    if (!fs::exists(assetsDir)) {
        assetsDir = fs::current_path() / "assets";
    }
    m_assetsDir = assetsDir.wstring();

    auto makeDataUri = [&](const char* rel, const char* mime) -> std::string {
        std::string raw = readBinaryFile(assetsDir / rel);
        if (raw.empty()) return {};
        return std::string("data:") + mime + ";base64," + base64EncodeBytes(raw);
    };

    m_iconDarkPath = (assetsDir / "icon_dark.png").wstring();
    m_iconLightPath = (assetsDir / "icon_light.png").wstring();
    m_symbolicDarkPath = (assetsDir / "symbolic_dark.png").wstring();
    m_symbolicLightPath = (assetsDir / "symbolic_light.png").wstring();
    m_appIconPath = (assetsDir / "icon.png").wstring();

    m_iconDarkDataUri = makeDataUri("icon_dark.png", "image/png");
    m_iconLightDataUri = makeDataUri("icon_light.png", "image/png");
    m_symbolicDarkDataUri = makeDataUri("symbolic_dark.png", "image/png");
    m_symbolicLightDataUri = makeDataUri("symbolic_light.png", "image/png");
    m_logoDarkDataUri = makeDataUri("logo_dark.png", "image/png");
    m_logoLightDataUri = makeDataUri("logo_light.png", "image/png");
    m_systemIconDataUri = makeDataUri("icon.png", "image/png");

    fs::path fontPath = assetsDir / "fonts" / "Outfit.ttf";
    m_outfitPath = fontPath.wstring();
    if (fs::exists(fontPath)) {
        if (AddFontResourceExW(m_outfitPath.c_str(), FR_PRIVATE, nullptr) > 0) {
            m_outfitLoaded = true;
        }
        std::string rawFont = readBinaryFile(fontPath);
        if (!rawFont.empty()) {
            m_outfitFontCss =
                "@font-face { font-family: 'Outfit'; font-style: normal; font-weight: 100 900; "
                "font-display: swap; src: url('data:font/ttf;base64," +
                base64EncodeBytes(rawFont) + "') format('truetype'); }\n";
        }
    }
}

IDWriteFontCollection* AssetStore::outfitFontCollection(IDWriteFactory* dwriteFactory) {
    if (m_fontCollectionAttempted || !dwriteFactory || m_outfitPath.empty()) {
        return m_outfitCollection;
    }
    m_fontCollectionAttempted = true;

    IDWriteFactory3* f3 = nullptr;
    if (SUCCEEDED(dwriteFactory->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&f3))) && f3) {
        IDWriteFontSetBuilder* builder = nullptr;
        IDWriteFontSetBuilder1* builder1 = nullptr;
        if (SUCCEEDED(f3->CreateFontSetBuilder(&builder)) && builder) {
            if (SUCCEEDED(builder->QueryInterface(__uuidof(IDWriteFontSetBuilder1), reinterpret_cast<void**>(&builder1))) && builder1) {
                IDWriteFontFile* fontFile = nullptr;
                if (SUCCEEDED(f3->CreateFontFileReference(m_outfitPath.c_str(), nullptr, &fontFile)) && fontFile) {
                    if (SUCCEEDED(builder1->AddFontFile(fontFile))) {
                        IDWriteFontSet* fontSet = nullptr;
                        if (SUCCEEDED(builder1->CreateFontSet(&fontSet)) && fontSet) {
                            IDWriteFontCollection1* col1 = nullptr;
                            if (SUCCEEDED(f3->CreateFontCollectionFromFontSet(fontSet, &col1)) && col1) {
                                col1->QueryInterface(__uuidof(IDWriteFontCollection), reinterpret_cast<void**>(&m_outfitCollection));
                                col1->Release();
                                m_outfitLoaded = true;
                            }
                            fontSet->Release();
                        }
                    }
                    fontFile->Release();
                }
                builder1->Release();
            }
            builder->Release();
        }
        f3->Release();
    }
    return m_outfitCollection;
}

IWICImagingFactory* AssetStore::ensureWic() {
    if (!m_wicFactory) {
        CoCreateInstance(
            CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&m_wicFactory));
    }
    return m_wicFactory;
}

static ID2D1Bitmap* decodeWicToD2D(IWICImagingFactory* wic, IWICBitmapDecoder* decoder, ID2D1RenderTarget* rt) {
    if (!wic || !decoder || !rt) return nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    ID2D1Bitmap* bmp = nullptr;

    if (SUCCEEDED(decoder->GetFrame(0, &frame)) && frame) {
        if (SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv) {
            if (SUCCEEDED(conv->Initialize(
                    frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                    nullptr, 0.0, WICBitmapPaletteTypeMedianCut))) {
                rt->CreateBitmapFromWicBitmap(conv, nullptr, &bmp);
            }
            conv->Release();
        }
        frame->Release();
    }
    return bmp;
}

ID2D1Bitmap* AssetStore::decodeBitmapFromMemory(ID2D1RenderTarget* rt, const uint8_t* data, size_t len) {
    if (!rt || !data || len == 0) return nullptr;
    IWICImagingFactory* wic = ensureWic();
    if (!wic) return nullptr;

    IWICStream* stream = nullptr;
    if (FAILED(wic->CreateStream(&stream)) || !stream) return nullptr;

    ID2D1Bitmap* bmp = nullptr;
    if (SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(len)))) {
        IWICBitmapDecoder* decoder = nullptr;
        if (SUCCEEDED(wic->CreateDecoderFromStream(
                stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) && decoder) {
            bmp = decodeWicToD2D(wic, decoder, rt);
            decoder->Release();
        }
    }
    stream->Release();
    return bmp;
}

ID2D1Bitmap* AssetStore::decodeBitmapFromFile(ID2D1RenderTarget* rt, const std::wstring& filePath) {
    if (!rt || filePath.empty()) return nullptr;
    IWICImagingFactory* wic = ensureWic();
    if (!wic) return nullptr;

    IWICBitmapDecoder* decoder = nullptr;
    ID2D1Bitmap* bmp = nullptr;
    if (SUCCEEDED(wic->CreateDecoderFromFilename(
            filePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) && decoder) {
        bmp = decodeWicToD2D(wic, decoder, rt);
        decoder->Release();
    }
    return bmp;
}

} // namespace lynxion
