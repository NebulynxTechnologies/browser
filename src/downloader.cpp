#include "downloader.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace lynxion {

namespace {

fs::path uniqueDestPath(const fs::path& dir, const std::wstring& filename) {
    fs::path p = dir / (filename.empty() ? L"download.bin" : filename);
    std::wstring stem = p.stem().wstring();
    std::wstring ext = p.extension().wstring();
    int n = 1;
    while (fs::exists(p)) {
        p = dir / (stem + L" (" + std::to_wstring(n++) + L")" + ext);
    }
    return p;
}

std::wstring filenameFromUrl(const std::string& url) {
    size_t q = url.find_first_of("?#");
    std::string clean = (q == std::string::npos) ? url : url.substr(0, q);
    size_t slash = clean.find_last_of('/');
    std::string tail = (slash == std::string::npos) ? "" : clean.substr(slash + 1);
    if (tail.empty() || tail.find('.') == std::string::npos) return L"download.bin";
    return utf8ToWide(tail);
}

bool probeHttpRange(const std::wstring& wurl, uint64_t& outSize, bool& outSupportsRanges) {
    outSize = 0;
    outSupportsRanges = false;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) return false;

    HINTERNET ses = WinHttpOpen(L"Lynxion/0.2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, 4000, 4000, 5000, 8000);
    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    if (!con) { WinHttpCloseHandle(ses); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(con, L"HEAD", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (req && WinHttpSendRequest(req, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr)) {
        wchar_t clBuf[64]{};
        DWORD clLen = sizeof(clBuf);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, clBuf, &clLen, WINHTTP_NO_HEADER_INDEX)) {
            outSize = _wcstoui64(clBuf, nullptr, 10);
        }
        wchar_t arBuf[64]{};
        DWORD arLen = sizeof(arBuf);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_ACCEPT_RANGES, WINHTTP_HEADER_NAME_BY_INDEX, arBuf, &arLen, WINHTTP_NO_HEADER_INDEX)) {
            std::wstring ar(arBuf);
            outSupportsRanges = (ar.find(L"bytes") != std::wstring::npos);
        }
    }
    if (req) WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return outSize > 0;
}

bool downloadHttpChunk(
    const std::wstring& wurl,
    uint64_t startByte,
    uint64_t endByte,
    bool useRange,
    const std::wstring& partPath,
    std::atomic<uint64_t>& progressAcc) {

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) return false;

    HINTERNET ses = WinHttpOpen(L"Lynxion/0.2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, 6000, 6000, 10000, 15000);
    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    if (!con) { WinHttpCloseHandle(ses); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req) { WinHttpCloseHandle(con); WinHttpCloseHandle(ses); return false; }

    if (useRange) {
        wchar_t hdr[128]{};
        swprintf_s(hdr, L"Range: bytes=%llu-%llu\r\n", startByte, endByte);
        WinHttpAddRequestHeaders(req, hdr, static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
    }

    bool ok = false;
    if (WinHttpSendRequest(req, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr)) {
        DWORD statusCode = 0, stSz = sizeof(statusCode);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &stSz, WINHTTP_NO_HEADER_INDEX);
        if (statusCode >= 200 && statusCode < 300) {
            std::ofstream out(fs::path(partPath), std::ios::binary | std::ios::trunc);
            if (out) {
                BYTE buf[32768];
                DWORD avail = 0;
                ok = true;
                while (WinHttpQueryDataAvailable(req, &avail) && avail > 0) {
                    DWORD toRead = std::min<DWORD>(avail, sizeof(buf));
                    DWORD read = 0;
                    if (WinHttpReadData(req, buf, toRead, &read) && read > 0) {
                        out.write(reinterpret_cast<const char*>(buf), static_cast<std::streamsize>(read));
                        progressAcc.fetch_add(read);
                    } else {
                        break;
                    }
                }
                out.flush();
            }
        }
    }

    WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

} // namespace

std::wstring ParallelDownloader::findToolOnSystem(const wchar_t* exeName) {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    fs::path beside = fs::path(exePath).parent_path() / exeName;
    if (fs::exists(beside)) return beside.wstring();

    wchar_t found[MAX_PATH]{};
    if (SearchPathW(nullptr, exeName, nullptr, MAX_PATH, found, nullptr) > 0) {
        return std::wstring(found);
    }
    return {};
}

void ParallelDownloader::startDownload(
    BrowserState* state,
    const std::string& url,
    const std::wstring& destPathOverride,
    std::function<void()> onUpdated) {

    if (!state || url.empty()) return;
    fs::path dir = state->downloadsDefaultDir();
    std::error_code ec;
    fs::create_directories(dir, ec);

    fs::path dest = destPathOverride.empty()
        ? uniqueDestPath(dir, filenameFromUrl(url))
        : fs::path(destPathOverride);

    uint64_t dlId = state->beginDownload(wideToUtf8(dest.filename().wstring()), url, wideToUtf8(dest.wstring()));
    if (onUpdated) onUpdated();

    std::wstring ariaPath = findToolOnSystem(L"aria2c.exe");
    std::thread([state, url, dest, dlId, ariaPath, onUpdated]() {
        // Use aria2c if available on PATH or beside lynxion.exe for multi-connection downloads
        if (!ariaPath.empty() && dest.parent_path().wstring().size() < 220) {
            std::wstring cmd = L"\"" + ariaPath + L"\" --split=8 --max-connection-per-server=8 --dir=\"" +
                dest.parent_path().wstring() + L"\" --out=\"" + dest.filename().wstring() +
                L"\" --allow-overwrite=true \"" + utf8ToWide(url) + L"\"";
            STARTUPINFOW si{sizeof(si)};
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION pi{};
            std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
            cmdBuf.push_back(L'\0');
            if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, INFINITE);
                DWORD exitCode = 1;
                GetExitCodeProcess(pi.hProcess, &exitCode);
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
                if (exitCode == 0 && fs::exists(dest)) {
                    uint64_t sz = fs::file_size(dest);
                    state->updateDownloadProgress(dlId, sz, sz);
                    state->finishDownload(dlId, true);
                    if (onUpdated) onUpdated();
                    return;
                }
            }
        }

        // Native 4-thread WinHTTP multi-range parallel chunk downloader
        std::wstring wurl = utf8ToWide(url);
        uint64_t totalSize = 0;
        bool supportsRanges = false;
        probeHttpRange(wurl, totalSize, supportsRanges);

        bool success = false;
        std::atomic<uint64_t> received{0};
        if (supportsRanges && totalSize >= 262144) {
            const int kChunks = 4;
            uint64_t chunkSz = totalSize / kChunks;
            std::vector<std::wstring> partFiles(kChunks);
            std::vector<std::thread> workers;
            std::atomic<int> failures{0};
            for (int i = 0; i < kChunks; ++i) {
                uint64_t start = static_cast<uint64_t>(i) * chunkSz;
                uint64_t end = (i == kChunks - 1) ? (totalSize - 1) : ((static_cast<uint64_t>(i + 1) * chunkSz) - 1);
                partFiles[i] = dest.wstring() + L".part" + std::to_wstring(i);
                workers.emplace_back([&, i, start, end]() {
                    if (!downloadHttpChunk(wurl, start, end, true, partFiles[i], received)) {
                        failures.fetch_add(1);
                    }
                });
            }
            std::atomic<bool> merging{false};
            std::thread prog([&]() {
                while (!merging.load()) {
                    state->updateDownloadProgress(dlId, received.load(), totalSize);
                    if (onUpdated) onUpdated();
                    Sleep(220);
                }
            });
            for (auto& t : workers) t.join();
            merging.store(true);
            prog.join();

            if (failures.load() == 0) {
                std::ofstream finalOut(dest, std::ios::binary | std::ios::trunc);
                if (finalOut) {
                    success = true;
                    for (int i = 0; i < kChunks; ++i) {
                        std::ifstream in(fs::path(partFiles[i]), std::ios::binary);
                        if (!in) { success = false; break; }
                        finalOut << in.rdbuf();
                    }
                }
            }
            for (const auto& pf : partFiles) {
                std::error_code remEc;
                fs::remove(fs::path(pf), remEc);
            }
        } else {
            success = downloadHttpChunk(wurl, 0, 0, false, dest.wstring(), received);
        }

        if (success && fs::exists(dest)) {
            uint64_t sz = fs::file_size(dest);
            state->updateDownloadProgress(dlId, sz, totalSize > 0 ? totalSize : sz);
        }
        state->finishDownload(dlId, success);
        if (onUpdated) onUpdated();
    }).detach();
}

void ParallelDownloader::startTorrentOrMagnet(
    BrowserState* state,
    const std::string& magnetOrTorrentPath,
    std::function<void()> onUpdated,
    std::function<void(const std::wstring& msg)> onStatusNotice) {

    if (!state || magnetOrTorrentPath.empty()) return;
    std::wstring ariaPath = findToolOnSystem(L"aria2c.exe");
    if (ariaPath.empty()) {
        if (onStatusNotice) {
            onStatusNotice(L"Torrent/magnet downloads require aria2c.exe on PATH or beside lynxion.exe.");
        }
        return;
    }

    fs::path dir = state->downloadsDefaultDir();
    std::error_code ec;
    fs::create_directories(dir, ec);
    uint64_t dlId = state->beginDownload("Torrent / Magnet Download", magnetOrTorrentPath, wideToUtf8(dir.wstring()));
    if (onUpdated) onUpdated();

    std::thread([state, ariaPath, dir, magnetOrTorrentPath, dlId, onUpdated]() {
        std::wstring cmd = L"\"" + ariaPath + L"\" --seed-time=0 --dir=\"" + dir.wstring() + L"\" \"" + utf8ToWide(magnetOrTorrentPath) + L"\"";
        STARTUPINFOW si{sizeof(si)};
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
        cmdBuf.push_back(L'\0');
        bool ok = false;
        if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            ok = (code == 0);
        }
        state->finishDownload(dlId, ok);
        if (onUpdated) onUpdated();
    }).detach();
}

void ParallelDownloader::startMediaDownload(
    BrowserState* state,
    const std::string& pageUrl,
    const std::string& fallbackDirectMediaUrl,
    std::function<void()> onUpdated,
    std::function<void(const std::wstring& msg)> onStatusNotice,
    const std::string& formatSpec) {

    if (!state) return;
    if (!fallbackDirectMediaUrl.empty() && formatSpec == "direct") {
        startDownload(state, fallbackDirectMediaUrl, {}, std::move(onUpdated));
        return;
    }
    if (pageUrl.empty()) {
        if (!fallbackDirectMediaUrl.empty()) {
            startDownload(state, fallbackDirectMediaUrl, {}, std::move(onUpdated));
        }
        return;
    }
    std::wstring ytDlp = findToolOnSystem(L"yt-dlp.exe");
    if (ytDlp.empty()) {
        if (!fallbackDirectMediaUrl.empty()) {
            startDownload(state, fallbackDirectMediaUrl, {}, std::move(onUpdated));
        } else if (onStatusNotice) {
            onStatusNotice(L"Place yt-dlp.exe on PATH or beside lynxion.exe to download streaming videos.");
        }
        return;
    }

    fs::path dir = state->downloadsDefaultDir();
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string label = "Video Download (yt-dlp" + (formatSpec.empty() ? "" : (" " + formatSpec)) + ")";
    uint64_t dlId = state->beginDownload(label, pageUrl, wideToUtf8(dir.wstring()));
    if (onUpdated) onUpdated();

    std::wstring fmtArgs;
    if (formatSpec == "ytdlp-audio" || formatSpec == "audio") {
        fmtArgs = L"-x --audio-format m4a ";
    } else if (formatSpec == "ytdlp-1080" || formatSpec == "1080p") {
        fmtArgs = L"-f \"bestvideo[height<=1080][ext=mp4]+bestaudio[ext=m4a]/best[height<=1080]/best\" ";
    } else if (formatSpec == "ytdlp-720" || formatSpec == "720p") {
        fmtArgs = L"-f \"bestvideo[height<=720][ext=mp4]+bestaudio[ext=m4a]/best[height<=720]/best\" ";
    } else if (formatSpec == "ytdlp-480" || formatSpec == "480p") {
        fmtArgs = L"-f \"bestvideo[height<=480][ext=mp4]+bestaudio[ext=m4a]/best[height<=480]/best\" ";
    }

    std::thread([state, ytDlp, dir, pageUrl, dlId, fmtArgs, onUpdated]() {
        std::wstring cmd = L"\"" + ytDlp + L"\" " + fmtArgs + L"-P \"" + dir.wstring() + L"\" -o \"%(title)s.%(ext)s\" \"" + utf8ToWide(pageUrl) + L"\"";
        STARTUPINFOW si{sizeof(si)};
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
        cmdBuf.push_back(L'\0');
        bool ok = false;
        if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            ok = (code == 0);
        }
        state->finishDownload(dlId, ok);
        if (onUpdated) onUpdated();
    }).detach();
}

} // namespace lynxion
