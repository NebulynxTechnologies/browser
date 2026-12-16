#include "favicon_cache.h"
#include "browser_state.h"

#include <winhttp.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;

namespace lynxion {

namespace {

std::string sanitizeHostKey(const std::string& host) {
    std::string out;
    for (unsigned char c : host) {
        if (std::isalnum(c) || c == '.' || c == '-' || c == '_') out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool downloadUrlBytesWinHttp(const std::wstring& url, std::vector<uint8_t>& outBytes) {
    if (url.empty()) return false;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return false;
    if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) return false;

    HINTERNET hSession = WinHttpOpen(
        L"Lynxion/0.2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 2500, 2500, 2500, 3500);
    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(
        hConnect, L"GET", pathBuf[0] ? pathBuf : L"/favicon.ico", nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    bool ok = false;
    if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD status = 0;
        DWORD sz = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status >= 200 && status < 300) {
            std::vector<uint8_t> buf;
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                if (buf.size() + avail > 512 * 1024) break; // cap favicon size at 512KB
                size_t oldSz = buf.size();
                buf.resize(oldSz + avail);
                DWORD read = 0;
                if (!WinHttpReadData(hReq, buf.data() + oldSz, avail, &read)) break;
                buf.resize(oldSz + read);
            }
            if (!buf.empty()) {
                outBytes = std::move(buf);
                ok = true;
            }
        }
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

} // namespace

void FaviconCache::setStorageDir(const std::wstring& dir) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_dir = dir;
    m_memCache.clear();
    m_failedHosts.clear();
    if (!m_dir.empty()) {
        std::error_code ec;
        fs::create_directories(fs::path(m_dir), ec);
    }
}

std::string FaviconCache::hostFromUrl(const std::string& utf8Url) {
    size_t scheme = utf8Url.find("://");
    if (scheme == std::string::npos) return {};
    std::string proto = utf8Url.substr(0, scheme);
    for (char& c : proto) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (proto != "http" && proto != "https") return {};
    size_t start = scheme + 3;
    size_t end = utf8Url.find_first_of(":/?#", start);
    if (end == std::string::npos) end = utf8Url.size();
    return sanitizeHostKey(utf8Url.substr(start, end - start));
}

std::wstring FaviconCache::cachePathForHost(const std::string& host) const {
    return (fs::path(m_dir) / (sanitizeHostKey(host) + ".ico")).wstring();
}

bool FaviconCache::getOrFetch(
    const std::string& host, const std::string& iconUrl, std::vector<uint8_t>& outBytes) {
    std::string key = sanitizeHostKey(host);
    if (key.empty()) return false;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (auto it = m_memCache.find(key); it != m_memCache.end()) {
            outBytes = it->second;
            return true;
        }
        if (!m_dir.empty()) {
            std::wstring p = cachePathForHost(key);
            std::ifstream in(fs::path(p), std::ios::binary);
            if (in) {
                std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (!data.empty()) {
                    m_memCache[key] = data;
                    outBytes = std::move(data);
                    return true;
                }
            }
        }
        if (iconUrl.empty() || m_inFlight.count(key) || m_failedHosts.count(key)) {
            return false;
        }
        m_inFlight.insert(key);
    }

    HWND notify = m_notifyHwnd;
    std::wstring diskPath = m_dir.empty() ? L"" : cachePathForHost(key);
    std::wstring wIconUrl = utf8ToWide(iconUrl);

    std::thread([this, key, wIconUrl, diskPath, notify]() {
        auto isRaster = [](const std::vector<uint8_t>& bytes) {
            if (bytes.size() < 8) return false;
            size_t i = 0;
            while (i < bytes.size() && (bytes[i] == ' ' || bytes[i] == '\t' || bytes[i] == '\r' || bytes[i] == '\n')) ++i;
            if (i < bytes.size() && bytes[i] == '<') return false; // SVG or HTML error page
            return true;
        };
        std::vector<uint8_t> data;
        bool ok = downloadUrlBytesWinHttp(wIconUrl, data) && isRaster(data);
        if (!ok) {
            data.clear();
            std::wstring fallback = L"https://" + utf8ToWide(key) + L"/favicon.ico";
            if (fallback != wIconUrl) ok = downloadUrlBytesWinHttp(fallback, data) && isRaster(data);
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_inFlight.erase(key);
            if (ok && !data.empty()) {
                m_memCache[key] = data;
                if (!diskPath.empty()) {
                    std::ofstream out(fs::path(diskPath), std::ios::binary | std::ios::trunc);
                    if (out) out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
                }
            } else {
                m_failedHosts.insert(key);
            }
        }
        if (ok && notify && IsWindow(notify)) {
            PostMessageW(notify, WM_APP_FAVICON_READY, 0, 0);
        }
    }).detach();

    return false;
}

} // namespace lynxion
