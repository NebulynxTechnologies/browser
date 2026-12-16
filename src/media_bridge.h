#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace lynxion {

// Lightweight loopback HTTP server + lossless ISOBMFF (fMP4 -> progressive MP4) muxer
// enabling WebKit (WinCairo MediaFoundation) to play adaptive YouTube & segmented MP4 streams
// cleanly with full 206 Partial Content byte-range seeking and synced H.264 + AAC audio.
class MediaBridge {
public:
    MediaBridge();
    ~MediaBridge();

    MediaBridge(const MediaBridge&) = delete;
    MediaBridge& operator=(const MediaBridge&) = delete;

    bool start();
    void stop();

    uint16_t port() const { return m_port.load(); }
    bool isRunning() const { return m_running.load(); }

    // Pure helper exposed for unit/self testing if needed.
    static bool muxFmp4ToProgressiveMp4(
        const std::vector<uint8_t>& videoFmp4,
        const std::vector<uint8_t>& audioFmp4,
        std::vector<uint8_t>& outMp4);

private:
    struct CachedVideo {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        bool ok = false;
        std::string errorMsg;
        std::string title;
        std::vector<int> qualities;
        std::vector<uint8_t> mp4Bytes;
    };

    void acceptLoop();
    void handleClient(uintptr_t clientSock);
    std::shared_ptr<CachedVideo> getOrBuildYouTubeVideo(const std::string& videoId, int targetHeight);

    std::atomic<bool> m_running{false};
    std::atomic<uint16_t> m_port{0};
    uintptr_t m_listenSock{static_cast<uintptr_t>(~0ULL)};
    std::thread m_acceptThread;

    std::mutex m_cacheMu;
    std::list<std::string> m_lruKeys;
    std::unordered_map<std::string, std::shared_ptr<CachedVideo>> m_cache;
};

} // namespace lynxion
