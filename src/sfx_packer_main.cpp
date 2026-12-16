#include <windows.h>
#include <compressapi.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

#pragma pack(push, 1)
struct LynxSfxFooter {
    uint64_t payloadOffset;
    uint64_t compressedSize;
    uint64_t uncompressedSize;
    char magic[8]; // "LYNXSFX1"
};
#pragma pack(pop)

constexpr uint32_t kLpkMagic = 0x314B504C; // "LPK1"

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

void appendPod(std::vector<uint8_t>& dst, const void* ptr, size_t sz) {
    const auto* p = static_cast<const uint8_t*>(ptr);
    dst.insert(dst.end(), p, p + sz);
}

bool readAllBytes(const fs::path& p, std::vector<uint8_t>& out, size_t maxBytes = SIZE_MAX) {
    std::ifstream ifs(p, std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    auto sz = static_cast<size_t>(ifs.tellg());
    if (sz > maxBytes) sz = maxBytes;
    ifs.seekg(0, std::ios::beg);
    out.resize(sz);
    return sz == 0 || static_cast<bool>(ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(sz)));
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        std::wcerr << L"Usage: lynxion_sfx_packer <releaseDir> <installerExe>\n";
        return 1;
    }

    fs::path root = fs::path(argv[1]);
    fs::path installerExe = fs::path(argv[2]);
    std::error_code ec;

    // 1. Collect all payload files beside lynxion.exe (excluding installers & packers)
    std::vector<fs::path> relFiles;
    auto collectDir = [&](const fs::path& dirRel) {
        fs::path full = root / dirRel;
        if (!fs::exists(full, ec)) return;
        for (const auto& entry : fs::recursive_directory_iterator(full, ec)) {
            if (entry.is_regular_file(ec)) {
                relFiles.push_back(fs::relative(entry.path(), root, ec));
            }
        }
    };

    if (fs::exists(root, ec)) {
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::wstring fn = entry.path().filename().wstring();
            std::wstring ext = entry.path().extension().wstring();
            for (wchar_t& c : ext) c = static_cast<wchar_t>(towlower(c));
            if (fn == L"lynxion_installer.exe" || fn == L"lynxion_sfx_packer.exe") continue;
            if (ext == L".exe" || ext == L".dll" || ext == L".pak" || ext == L".dat" || ext == L".icu" || ext == L".bin") {
                relFiles.push_back(entry.path().filename());
            }
        }
    }
    collectDir(L"assets");
    collectDir(L"WebKit.resources");

    if (relFiles.empty()) {
        std::wcerr << L"No payload files found in " << root.wstring() << L"\n";
        return 2;
    }
    std::sort(relFiles.begin(), relFiles.end());

    // 2. Serialize all payload files into a single contiguous stream
    std::vector<uint8_t> rawStream;
    uint32_t magic = kLpkMagic;
    uint32_t count = static_cast<uint32_t>(relFiles.size());
    appendPod(rawStream, &magic, sizeof(magic));
    appendPod(rawStream, &count, sizeof(count));

    for (const auto& rel : relFiles) {
        std::wstring generic = rel.generic_wstring();
        std::string utf8Rel = wideToUtf8(generic);
        std::vector<uint8_t> bytes;
        if (!readAllBytes(root / rel, bytes)) {
            std::wcerr << L"Failed reading: " << (root / rel).wstring() << L"\n";
            return 3;
        }
        uint32_t pathLen = static_cast<uint32_t>(utf8Rel.size());
        uint64_t fsize = static_cast<uint64_t>(bytes.size());
        appendPod(rawStream, &pathLen, sizeof(pathLen));
        appendPod(rawStream, utf8Rel.data(), pathLen);
        appendPod(rawStream, &fsize, sizeof(fsize));
        if (!bytes.empty()) {
            appendPod(rawStream, bytes.data(), bytes.size());
        }
    }

    // 3. Compress stream using Windows built-in solid LZMS compressor
    COMPRESSOR_HANDLE comp = nullptr;
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &comp)) {
        std::wcerr << L"CreateCompressor failed: " << GetLastError() << L"\n";
        return 4;
    }
    SIZE_T compBound = 0;
    Compress(comp, rawStream.data(), rawStream.size(), nullptr, 0, &compBound);
    std::vector<uint8_t> compBuf(compBound);
    SIZE_T compActual = 0;
    if (!Compress(comp, rawStream.data(), rawStream.size(), compBuf.data(), compBuf.size(), &compActual)) {
        std::wcerr << L"Compress failed: " << GetLastError() << L"\n";
        CloseCompressor(comp);
        return 5;
    }
    CloseCompressor(comp);
    compBuf.resize(compActual);

    // 4. Read clean installer stub (stripping any existing LYNXSFX1 overlay if already bundled)
    std::vector<uint8_t> exeBytes;
    if (!readAllBytes(installerExe, exeBytes) || exeBytes.size() < 64) {
        std::wcerr << L"Failed reading installer exe: " << installerExe.wstring() << L"\n";
        return 6;
    }
    if (exeBytes.size() >= sizeof(LynxSfxFooter)) {
        LynxSfxFooter existing{};
        std::memcpy(&existing, exeBytes.data() + exeBytes.size() - sizeof(LynxSfxFooter), sizeof(LynxSfxFooter));
        if (std::memcmp(existing.magic, "LYNXSFX1", 8) == 0 && existing.payloadOffset < exeBytes.size()) {
            exeBytes.resize(static_cast<size_t>(existing.payloadOffset));
        }
    }

    LynxSfxFooter footer{};
    footer.payloadOffset = static_cast<uint64_t>(exeBytes.size());
    footer.compressedSize = static_cast<uint64_t>(compBuf.size());
    footer.uncompressedSize = static_cast<uint64_t>(rawStream.size());
    std::memcpy(footer.magic, "LYNXSFX1", 8);

    fs::path tmpOut = installerExe;
    tmpOut += L".tmp";
    {
        std::ofstream ofs(tmpOut, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            std::wcerr << L"Failed writing temp installer: " << tmpOut.wstring() << L"\n";
            return 7;
        }
        ofs.write(reinterpret_cast<const char*>(exeBytes.data()), static_cast<std::streamsize>(exeBytes.size()));
        ofs.write(reinterpret_cast<const char*>(compBuf.data()), static_cast<std::streamsize>(compBuf.size()));
        ofs.write(reinterpret_cast<const char*>(&footer), sizeof(footer));
        if (!ofs) {
            std::wcerr << L"Write error packing installer\n";
            return 8;
        }
    }

    if (!MoveFileExW(tmpOut.c_str(), installerExe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::wcerr << L"MoveFileExW failed: " << GetLastError() << L"\n";
        return 9;
    }

    std::wcout << L"Bundled " << count << L" files (" << (rawStream.size() / (1024 * 1024))
               << L" MB -> " << (compBuf.size() / (1024 * 1024))
               << L" MB LZMS) into " << installerExe.filename().wstring() << L"\n";
    return 0;
}
