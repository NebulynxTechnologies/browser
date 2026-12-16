#include "media_bridge.h"
#include "json_lite.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <sstream>

namespace lynxion {

namespace {

inline uint16_t readU16BE(const uint8_t* p) {
    return (static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]);
}

inline uint32_t readU32BE(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

inline int32_t readI32BE(const uint8_t* p) {
    return static_cast<int32_t>(readU32BE(p));
}

inline uint64_t readU64BE(const uint8_t* p) {
    return (static_cast<uint64_t>(readU32BE(p)) << 32) | static_cast<uint64_t>(readU32BE(p + 4));
}

inline void appendU8(std::vector<uint8_t>& out, uint8_t v) {
    out.push_back(v);
}

inline void appendU16BE(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

inline void appendU32BE(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

inline void appendI32BE(std::vector<uint8_t>& out, int32_t v) {
    appendU32BE(out, static_cast<uint32_t>(v));
}

inline void appendU64BE(std::vector<uint8_t>& out, uint64_t v) {
    appendU32BE(out, static_cast<uint32_t>(v >> 32));
    appendU32BE(out, static_cast<uint32_t>(v & 0xFFFFFFFFu));
}

inline void appendFourCC(std::vector<uint8_t>& out, const char* cc) {
    out.push_back(static_cast<uint8_t>(cc[0]));
    out.push_back(static_cast<uint8_t>(cc[1]));
    out.push_back(static_cast<uint8_t>(cc[2]));
    out.push_back(static_cast<uint8_t>(cc[3]));
}

inline void patchU32BE(std::vector<uint8_t>& out, size_t offset, uint32_t v) {
    if (offset + 4 > out.size()) return;
    out[offset + 0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    out[offset + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    out[offset + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    out[offset + 3] = static_cast<uint8_t>(v & 0xFF);
}

inline size_t beginBox(std::vector<uint8_t>& out, const char* type) {
    size_t pos = out.size();
    appendU32BE(out, 0);
    appendFourCC(out, type);
    return pos;
}

inline size_t beginFullBox(std::vector<uint8_t>& out, const char* type, uint8_t version, uint32_t flags) {
    size_t pos = beginBox(out, type);
    appendU8(out, version);
    appendU8(out, static_cast<uint8_t>((flags >> 16) & 0xFF));
    appendU8(out, static_cast<uint8_t>((flags >> 8) & 0xFF));
    appendU8(out, static_cast<uint8_t>(flags & 0xFF));
    return pos;
}

inline void endBox(std::vector<uint8_t>& out, size_t startPos) {
    patchU32BE(out, startPos, static_cast<uint32_t>(out.size() - startPos));
}

struct Mp4BoxView {
    char type[5]{};
    size_t start = 0;
    size_t payload = 0;
    size_t end = 0;
};

template <typename Fn>
void walkBoxes(const uint8_t* data, size_t start, size_t end, Fn&& cb) {
    size_t pos = start;
    while (pos + 8 <= end) {
        uint64_t sz = readU32BE(data + pos);
        char type[5]{
            static_cast<char>(data[pos + 4]),
            static_cast<char>(data[pos + 5]),
            static_cast<char>(data[pos + 6]),
            static_cast<char>(data[pos + 7]),
            '\0'
        };
        size_t hdr = 8;
        if (sz == 1) {
            if (pos + 16 > end) break;
            sz = readU64BE(data + pos + 8);
            hdr = 16;
        } else if (sz == 0) {
            sz = end - pos;
        }
        if (sz < hdr || pos + sz > end) break;
        Mp4BoxView v;
        std::memcpy(v.type, type, 5);
        v.start = pos;
        v.payload = pos + hdr;
        v.end = pos + static_cast<size_t>(sz);
        if (!cb(v)) break;
        pos = v.end;
    }
}

struct Fmp4Sample {
    size_t dataOffset = 0;
    uint32_t size = 0;
    uint32_t duration = 0;
    int32_t compOffset = 0;
    bool isSync = true;
};

struct Fmp4Track {
    bool isVideo = false;
    uint32_t trackId = 1;
    uint32_t timescale = 1000;
    uint32_t widthFixed = 0;
    uint32_t heightFixed = 0;
    uint32_t defaultDuration = 0;
    uint32_t defaultSize = 0;
    uint32_t defaultFlags = 0;
    std::vector<uint8_t> stsdBox;
    std::vector<Fmp4Sample> samples;
    uint64_t totalDuration = 0;
    bool hasNonZeroCompOffset = false;
};

bool parseFmp4SingleTrack(const std::vector<uint8_t>& raw, bool expectVideo, Fmp4Track& outTrack) {
    if (raw.size() < 24) return false;
    outTrack = Fmp4Track{};
    outTrack.isVideo = expectVideo;

    const uint8_t* d = raw.data();
    size_t n = raw.size();
    bool foundStsd = false;

    size_t pendingMoofStart = 0;
    bool hasPendingMoof = false;
    struct PendingTrunMeta {
        size_t firstSampleOffset = 0;
        bool hasDataOffset = false;
        int32_t dataOffset = 0;
        std::vector<Fmp4Sample> samples;
    };
    std::vector<PendingTrunMeta> pendingTruns;

    walkBoxes(d, 0, n, [&](const Mp4BoxView& top) {
        if (std::strcmp(top.type, "moov") == 0) {
            uint32_t trexDur = 0, trexSz = 0, trexFlg = 0;
            uint32_t trexId = 0;
            walkBoxes(d, top.payload, top.end, [&](const Mp4BoxView& sub) {
                if (std::strcmp(sub.type, "mvex") == 0) {
                    walkBoxes(d, sub.payload, sub.end, [&](const Mp4BoxView& mb) {
                        if (std::strcmp(mb.type, "trex") == 0 && mb.payload + 24 <= mb.end) {
                            trexId = readU32BE(d + mb.payload + 4);
                            trexDur = readU32BE(d + mb.payload + 12);
                            trexSz = readU32BE(d + mb.payload + 16);
                            trexFlg = readU32BE(d + mb.payload + 20);
                        }
                        return true;
                    });
                } else if (std::strcmp(sub.type, "trak") == 0 && !foundStsd) {
                    uint32_t tid = 1, ts = 1000, wFix = 0, hFix = 0;
                    bool isVide = false, isSoun = false;
                    std::vector<uint8_t> stsd;
                    walkBoxes(d, sub.payload, sub.end, [&](const Mp4BoxView& tb) {
                        if (std::strcmp(tb.type, "tkhd") == 0 && tb.payload + 8 <= tb.end) {
                            uint8_t ver = d[tb.payload];
                            size_t wOff = (ver == 1) ? (tb.payload + 88) : (tb.payload + 76);
                            size_t idOff = (ver == 1) ? (tb.payload + 20) : (tb.payload + 12);
                            if (idOff + 4 <= tb.end) tid = readU32BE(d + idOff);
                            if (wOff + 8 <= tb.end) {
                                wFix = readU32BE(d + wOff);
                                hFix = readU32BE(d + wOff + 4);
                            }
                        } else if (std::strcmp(tb.type, "mdia") == 0) {
                            walkBoxes(d, tb.payload, tb.end, [&](const Mp4BoxView& mb) {
                                if (std::strcmp(mb.type, "mdhd") == 0 && mb.payload + 4 <= mb.end) {
                                    uint8_t ver = d[mb.payload];
                                    size_t tsOff = (ver == 1) ? (mb.payload + 20) : (mb.payload + 12);
                                    if (tsOff + 4 <= mb.end) ts = std::max<uint32_t>(1, readU32BE(d + tsOff));
                                } else if (std::strcmp(mb.type, "hdlr") == 0 && mb.payload + 12 <= mb.end) {
                                    if (std::memcmp(d + mb.payload + 8, "vide", 4) == 0) isVide = true;
                                    if (std::memcmp(d + mb.payload + 8, "soun", 4) == 0) isSoun = true;
                                } else if (std::strcmp(mb.type, "minf") == 0) {
                                    walkBoxes(d, mb.payload, mb.end, [&](const Mp4BoxView& mib) {
                                        if (std::strcmp(mib.type, "stbl") == 0) {
                                            walkBoxes(d, mib.payload, mib.end, [&](const Mp4BoxView& sb) {
                                                if (std::strcmp(sb.type, "stsd") == 0) {
                                                    stsd.assign(d + sb.start, d + sb.end);
                                                    return false;
                                                }
                                                return true;
                                            });
                                        }
                                        return true;
                                    });
                                }
                                return true;
                            });
                        }
                        return true;
                    });
                    if (!stsd.empty() && ((expectVideo && isVide) || (!expectVideo && isSoun) || (!isVide && !isSoun))) {
                        outTrack.trackId = tid;
                        outTrack.timescale = ts;
                        outTrack.widthFixed = wFix;
                        outTrack.heightFixed = hFix;
                        outTrack.stsdBox = std::move(stsd);
                        if (trexId == 0 || trexId == tid) {
                            outTrack.defaultDuration = trexDur;
                            outTrack.defaultSize = trexSz;
                            outTrack.defaultFlags = trexFlg;
                        }
                        foundStsd = true;
                    }
                }
                return true;
            });
            if (foundStsd && outTrack.defaultDuration == 0 && trexDur > 0) {
                outTrack.defaultDuration = trexDur;
                outTrack.defaultSize = trexSz;
                outTrack.defaultFlags = trexFlg;
            }
        } else if (std::strcmp(top.type, "moof") == 0) {
            pendingMoofStart = top.start;
            hasPendingMoof = true;
            pendingTruns.clear();

            walkBoxes(d, top.payload, top.end, [&](const Mp4BoxView& sub) {
                if (std::strcmp(sub.type, "traf") != 0) return true;
                uint32_t tfDur = outTrack.defaultDuration;
                uint32_t tfSz = outTrack.defaultSize;
                uint32_t tfFlg = outTrack.defaultFlags;
                uint32_t tfTrackId = outTrack.trackId;
                walkBoxes(d, sub.payload, sub.end, [&](const Mp4BoxView& tb) {
                    if (std::strcmp(tb.type, "tfhd") == 0 && tb.payload + 8 <= tb.end) {
                        uint32_t flags = readU32BE(d + tb.payload) & 0x00FFFFFFu;
                        tfTrackId = readU32BE(d + tb.payload + 4);
                        size_t cur = tb.payload + 8;
                        if (flags & 0x000001u) cur += 8; // base-data-offset
                        if (flags & 0x000002u) cur += 4; // sample-description-index
                        if ((flags & 0x000008u) && cur + 4 <= tb.end) { tfDur = readU32BE(d + cur); cur += 4; }
                        if ((flags & 0x000010u) && cur + 4 <= tb.end) { tfSz = readU32BE(d + cur); cur += 4; }
                        if ((flags & 0x000020u) && cur + 4 <= tb.end) { tfFlg = readU32BE(d + cur); cur += 4; }
                    } else if (std::strcmp(tb.type, "trun") == 0 && tfTrackId == outTrack.trackId && tb.payload + 8 <= tb.end) {
                        uint8_t ver = d[tb.payload];
                        uint32_t flags = readU32BE(d + tb.payload) & 0x00FFFFFFu;
                        uint32_t count = readU32BE(d + tb.payload + 4);
                        size_t cur = tb.payload + 8;
                        PendingTrunMeta meta;
                        if ((flags & 0x000001u) && cur + 4 <= tb.end) {
                            meta.hasDataOffset = true;
                            meta.dataOffset = readI32BE(d + cur);
                            cur += 4;
                        }
                        uint32_t firstFlags = tfFlg;
                        bool hasFirstFlags = false;
                        if ((flags & 0x000004u) && cur + 4 <= tb.end) {
                            firstFlags = readU32BE(d + cur);
                            hasFirstFlags = true;
                            cur += 4;
                        }
                        meta.samples.reserve(std::min<uint32_t>(count, 200000u));
                        for (uint32_t i = 0; i < count; ++i) {
                            uint32_t sDur = tfDur;
                            uint32_t sSz = tfSz;
                            uint32_t sFlg = (i == 0 && hasFirstFlags) ? firstFlags : tfFlg;
                            int32_t sCts = 0;
                            if (flags & 0x000100u) {
                                if (cur + 4 > tb.end) break;
                                sDur = readU32BE(d + cur);
                                cur += 4;
                            }
                            if (flags & 0x000200u) {
                                if (cur + 4 > tb.end) break;
                                sSz = readU32BE(d + cur);
                                cur += 4;
                            }
                            if (flags & 0x000400u) {
                                if (cur + 4 > tb.end) break;
                                sFlg = readU32BE(d + cur);
                                cur += 4;
                            }
                            if (flags & 0x000800u) {
                                if (cur + 4 > tb.end) break;
                                sCts = (ver == 0) ? static_cast<int32_t>(readU32BE(d + cur)) : readI32BE(d + cur);
                                cur += 4;
                            }
                            Fmp4Sample smp;
                            smp.size = sSz;
                            smp.duration = sDur;
                            smp.compOffset = sCts;
                            smp.isSync = expectVideo ? ((sFlg & 0x00010000u) == 0 && ((sFlg & 0x02000000u) == 0 || (sFlg & 0x03000000u) == 0x02000000u)) : true;
                            meta.samples.push_back(smp);
                        }
                        pendingTruns.push_back(std::move(meta));
                    }
                    return true;
                });
                return true;
            });
        } else if (std::strcmp(top.type, "mdat") == 0 && hasPendingMoof) {
            size_t fallbackCursor = top.payload;
            for (auto& tr : pendingTruns) {
                size_t cursor = fallbackCursor;
                if (tr.hasDataOffset && tr.dataOffset > 0) {
                    size_t candidate = pendingMoofStart + static_cast<size_t>(tr.dataOffset);
                    if (candidate >= top.payload && candidate <= top.end) {
                        cursor = candidate;
                    }
                }
                for (auto& smp : tr.samples) {
                    if (cursor + smp.size <= top.end) {
                        smp.dataOffset = cursor;
                        outTrack.totalDuration += smp.duration;
                        if (smp.compOffset != 0) outTrack.hasNonZeroCompOffset = true;
                        outTrack.samples.push_back(smp);
                        cursor += smp.size;
                    }
                }
                fallbackCursor = cursor;
            }
            hasPendingMoof = false;
            pendingTruns.clear();
        }
        return true;
    });

    if (foundStsd && outTrack.widthFixed == 0 && expectVideo && !outTrack.stsdBox.empty()) {
        // Fallback width/height from avc1/VisualSampleEntry if tkhd had 0
        if (outTrack.stsdBox.size() > 48) {
            uint16_t w = readU16BE(outTrack.stsdBox.data() + 40);
            uint16_t h = readU16BE(outTrack.stsdBox.data() + 42);
            if (w > 0 && h > 0) {
                outTrack.widthFixed = static_cast<uint32_t>(w) << 16;
                outTrack.heightFixed = static_cast<uint32_t>(h) << 16;
            }
        }
    }

    return foundStsd && !outTrack.samples.empty();
}

struct ChunkRun {
    bool isVideo = true;
    uint32_t firstSample = 0;
    uint32_t sampleCount = 0;
    uint64_t mdatRelOffset = 0;
};

void writeTrackBox(
    std::vector<uint8_t>& out,
    const Fmp4Track& tr,
    uint32_t trackId,
    uint32_t mvhdDurationMs,
    const std::vector<ChunkRun>& chunks,
    std::vector<size_t>& outStcoPositions,
    std::vector<uint64_t>& outChunkRelOffsets) {

    size_t trakPos = beginBox(out, "trak");

    // tkhd (v0)
    {
        size_t p = beginFullBox(out, "tkhd", 0, 0x000003u); // track_enabled | track_in_movie
        appendU32BE(out, 0);
        appendU32BE(out, 0);
        appendU32BE(out, trackId);
        appendU32BE(out, 0);
        appendU32BE(out, mvhdDurationMs);
        appendU32BE(out, 0);
        appendU32BE(out, 0);
        appendU16BE(out, 0); // layer
        appendU16BE(out, tr.isVideo ? 0 : 1); // alternate_group
        appendU16BE(out, tr.isVideo ? 0 : 0x0100u); // volume (8.8)
        appendU16BE(out, 0);
        // Unity matrix
        const uint32_t mat[9] = {0x00010000u, 0, 0, 0, 0x00010000u, 0, 0, 0, 0x40000000u};
        for (uint32_t m : mat) appendU32BE(out, m);
        appendU32BE(out, tr.isVideo ? tr.widthFixed : 0);
        appendU32BE(out, tr.isVideo ? tr.heightFixed : 0);
        endBox(out, p);
    }

    size_t mdiaPos = beginBox(out, "mdia");

    // mdhd (v0)
    {
        size_t p = beginFullBox(out, "mdhd", 0, 0);
        appendU32BE(out, 0);
        appendU32BE(out, 0);
        appendU32BE(out, tr.timescale);
        uint32_t dur32 = static_cast<uint32_t>(std::min<uint64_t>(tr.totalDuration, 0xFFFFFFFFULL));
        appendU32BE(out, dur32);
        appendU16BE(out, 0x55C4u); // "und"
        appendU16BE(out, 0);
        endBox(out, p);
    }

    // hdlr
    {
        size_t p = beginFullBox(out, "hdlr", 0, 0);
        appendU32BE(out, 0);
        appendFourCC(out, tr.isVideo ? "vide" : "soun");
        appendU32BE(out, 0);
        appendU32BE(out, 0);
        appendU32BE(out, 0);
        const char* name = tr.isVideo ? "VideoHandler" : "SoundHandler";
        out.insert(out.end(), name, name + std::strlen(name) + 1);
        endBox(out, p);
    }

    size_t minfPos = beginBox(out, "minf");

    if (tr.isVideo) {
        size_t p = beginFullBox(out, "vmhd", 0, 1);
        appendU16BE(out, 0);
        appendU16BE(out, 0);
        appendU16BE(out, 0);
        appendU16BE(out, 0);
        endBox(out, p);
    } else {
        size_t p = beginFullBox(out, "smhd", 0, 0);
        appendU16BE(out, 0);
        appendU16BE(out, 0);
        endBox(out, p);
    }

    // dinf -> dref -> url
    {
        size_t dp = beginBox(out, "dinf");
        size_t rp = beginFullBox(out, "dref", 0, 0);
        appendU32BE(out, 1);
        size_t up = beginFullBox(out, "url ", 0, 1);
        endBox(out, up);
        endBox(out, rp);
        endBox(out, dp);
    }

    size_t stblPos = beginBox(out, "stbl");

    // 1. stsd copied verbatim
    out.insert(out.end(), tr.stsdBox.begin(), tr.stsdBox.end());

    // 2. stts (run-length encoded sample durations)
    {
        std::vector<std::pair<uint32_t, uint32_t>> runs;
        for (const auto& s : tr.samples) {
            if (!runs.empty() && runs.back().second == s.duration) {
                runs.back().first++;
            } else {
                runs.emplace_back(1u, s.duration);
            }
        }
        size_t p = beginFullBox(out, "stts", 0, 0);
        appendU32BE(out, static_cast<uint32_t>(runs.size()));
        for (const auto& r : runs) {
            appendU32BE(out, r.first);
            appendU32BE(out, r.second);
        }
        endBox(out, p);
    }

    // 3. ctts if composition offsets exist
    if (tr.hasNonZeroCompOffset) {
        bool needSigned = false;
        for (const auto& s : tr.samples) {
            if (s.compOffset < 0) { needSigned = true; break; }
        }
        std::vector<std::pair<uint32_t, int32_t>> runs;
        for (const auto& s : tr.samples) {
            if (!runs.empty() && runs.back().second == s.compOffset) {
                runs.back().first++;
            } else {
                runs.emplace_back(1u, s.compOffset);
            }
        }
        size_t p = beginFullBox(out, "ctts", needSigned ? 1 : 0, 0);
        appendU32BE(out, static_cast<uint32_t>(runs.size()));
        for (const auto& r : runs) {
            appendU32BE(out, r.first);
            appendI32BE(out, r.second);
        }
        endBox(out, p);
    }

    // 4. stss (video sync samples)
    if (tr.isVideo) {
        std::vector<uint32_t> syncs;
        for (size_t i = 0; i < tr.samples.size(); ++i) {
            if (tr.samples[i].isSync) syncs.push_back(static_cast<uint32_t>(i + 1));
        }
        if (!syncs.empty() && syncs.size() < tr.samples.size()) {
            size_t p = beginFullBox(out, "stss", 0, 0);
            appendU32BE(out, static_cast<uint32_t>(syncs.size()));
            for (uint32_t idx : syncs) appendU32BE(out, idx);
            endBox(out, p);
        }
    }

    // 5. stsc (run-length encoded chunk sample counts)
    {
        struct StscEntry { uint32_t firstChunk; uint32_t count; };
        std::vector<StscEntry> entries;
        for (size_t ci = 0; ci < chunks.size(); ++ci) {
            uint32_t cnt = chunks[ci].sampleCount;
            if (entries.empty() || entries.back().count != cnt) {
                entries.push_back({static_cast<uint32_t>(ci + 1), cnt});
            }
        }
        size_t p = beginFullBox(out, "stsc", 0, 0);
        appendU32BE(out, static_cast<uint32_t>(entries.size()));
        for (const auto& e : entries) {
            appendU32BE(out, e.firstChunk);
            appendU32BE(out, e.count);
            appendU32BE(out, 1);
        }
        endBox(out, p);
    }

    // 6. stsz
    {
        size_t p = beginFullBox(out, "stsz", 0, 0);
        appendU32BE(out, 0); // variable sample sizes
        appendU32BE(out, static_cast<uint32_t>(tr.samples.size()));
        for (const auto& s : tr.samples) appendU32BE(out, s.size);
        endBox(out, p);
    }

    // 7. stco placeholders (patched once moov end is known)
    {
        size_t p = beginFullBox(out, "stco", 0, 0);
        appendU32BE(out, static_cast<uint32_t>(chunks.size()));
        for (const auto& ch : chunks) {
            outStcoPositions.push_back(out.size());
            outChunkRelOffsets.push_back(ch.mdatRelOffset);
            appendU32BE(out, 0);
        }
        endBox(out, p);
    }

    endBox(out, stblPos);
    endBox(out, minfPos);
    endBox(out, mdiaPos);
    endBox(out, trakPos);
}

// WinHTTP helper for Innertube JSON + progressive media fetching
bool winHttpRequest(
    const std::wstring& url,
    const std::string& method,
    const std::string& postBody,
    const std::wstring& userAgent,
    const std::wstring& extraHeaders,
    DWORD& outStatus,
    std::string& outContentRange,
    uint64_t& outContentLength,
    std::vector<uint8_t>& outBody) {

    outStatus = 0;
    outContentRange.clear();
    outContentLength = 0;
    outBody.clear();

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[512]{};
    wchar_t path[4096]{};
    uc.lpszHostName = host; uc.dwHostNameLength = 512;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) return false;

    HINTERNET ses = WinHttpOpen(
        userAgent.empty() ? L"Lynxion/0.1.0" : userAgent.c_str(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, 6000, 8000, 10000, 20000);
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(ses, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    if (!con) { WinHttpCloseHandle(ses); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    std::wstring wMethod(method.begin(), method.end());
    HINTERNET req = WinHttpOpenRequest(con, wMethod.c_str(), path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req) { WinHttpCloseHandle(con); WinHttpCloseHandle(ses); return false; }

    if (!extraHeaders.empty()) {
        WinHttpAddRequestHeaders(req, extraHeaders.c_str(), static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
    }

    BOOL sent = WinHttpSendRequest(
        req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        postBody.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(postBody.data()),
        static_cast<DWORD>(postBody.size()),
        static_cast<DWORD>(postBody.size()), 0);
    bool ok = false;
    if (sent && WinHttpReceiveResponse(req, nullptr)) {
        DWORD stSz = sizeof(outStatus);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &stSz, WINHTTP_NO_HEADER_INDEX);

        wchar_t clBuf[64]{};
        DWORD clLen = sizeof(clBuf);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, clBuf, &clLen, WINHTTP_NO_HEADER_INDEX)) {
            outContentLength = _wcstoui64(clBuf, nullptr, 10);
        }

        wchar_t crBuf[128]{};
        DWORD crLen = sizeof(crBuf);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, crBuf, &crLen, WINHTTP_NO_HEADER_INDEX)) {
            int needed = WideCharToMultiByte(CP_UTF8, 0, crBuf, -1, nullptr, 0, nullptr, nullptr);
            if (needed > 1) {
                outContentRange.resize(static_cast<size_t>(needed - 1));
                WideCharToMultiByte(CP_UTF8, 0, crBuf, -1, outContentRange.data(), needed, nullptr, nullptr);
            }
        }

        if (method != "HEAD") {
            BYTE buf[65536];
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(req, &avail) && avail > 0) {
                DWORD toRead = std::min<DWORD>(avail, sizeof(buf));
                DWORD got = 0;
                if (WinHttpReadData(req, buf, toRead, &got) && got > 0) {
                    outBody.insert(outBody.end(), buf, buf + got);
                } else {
                    break;
                }
            }
        }
        ok = (outStatus >= 200 && outStatus < 400);
    }

    WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

bool downloadUrlRangeOrFull(const std::string& url, const std::wstring& userAgent, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    if (url.empty()) return false;
    int needed = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
    if (needed <= 1) return false;
    std::wstring wurl(static_cast<size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, wurl.data(), needed);

    // Probe total size first with bytes=0-63 so we can download in fast parallel chunks for larger files
    DWORD st = 0;
    std::string cr;
    uint64_t cl = 0;
    std::vector<uint8_t> probe;
    if (!winHttpRequest(wurl, "GET", "", userAgent, L"Range: bytes=0-65535\r\n", st, cr, cl, probe)) {
        return false;
    }

    uint64_t totalSize = 0;
    if (st == 206 && !cr.empty()) {
        size_t slash = cr.find('/');
        if (slash != std::string::npos) {
            totalSize = std::strtoull(cr.c_str() + slash + 1, nullptr, 10);
        }
    }
    if (totalSize == 0) {
        if (st == 200 && !probe.empty()) {
            outBytes = std::move(probe);
            return true;
        }
        return winHttpRequest(wurl, "GET", "", userAgent, L"", st, cr, cl, outBytes) && st == 200;
    }

    if (totalSize <= probe.size()) {
        outBytes = std::move(probe);
        return true;
    }

    // Safety cap at 128 MB per track for interactive playback
    if (totalSize > 128ULL * 1024ULL * 1024ULL) {
        return false;
    }

    outBytes.resize(static_cast<size_t>(totalSize));
    std::memcpy(outBytes.data(), probe.data(), probe.size());
    uint64_t remainingStart = probe.size();
    uint64_t remBytes = totalSize - remainingStart;
    int numWorkers = (remBytes > 1024ULL * 1024ULL) ? 4 : 1;
    uint64_t slice = (remBytes + numWorkers - 1) / numWorkers;

    std::atomic<bool> allOk{true};
    std::vector<std::thread> threads;
    for (int i = 0; i < numWorkers; ++i) {
        uint64_t s = remainingStart + static_cast<uint64_t>(i) * slice;
        if (s >= totalSize) break;
        uint64_t e = std::min<uint64_t>(totalSize - 1, s + slice - 1);
        threads.emplace_back([&, s, e]() {
            wchar_t hdr[96]{};
            swprintf_s(hdr, L"Range: bytes=%llu-%llu\r\n", s, e);
            DWORD cst = 0;
            std::string ccr;
            uint64_t ccl = 0;
            std::vector<uint8_t> part;
            if (!winHttpRequest(wurl, "GET", "", userAgent, hdr, cst, ccr, ccl, part) ||
                (cst != 206 && cst != 200) ||
                s + part.size() > outBytes.size()) {
                allOk.store(false);
                return;
            }
            if (!part.empty()) {
                std::memcpy(outBytes.data() + s, part.data(), part.size());
            }
        });
    }
    for (auto& th : threads) th.join();
    return allOk.load();
}

std::string urlDecode(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size() &&
            std::isxdigit(static_cast<unsigned char>(in[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(in[i + 2]))) {
            unsigned int val = 0;
            std::istringstream iss(in.substr(i + 1, 2));
            iss >> std::hex >> val;
            out.push_back(static_cast<char>(val));
            i += 2;
        } else if (in[i] == '+') {
            out.push_back(' ');
        } else {
            out.push_back(in[i]);
        }
    }
    return out;
}

std::string extractQueryParam(const std::string& query, const std::string& key) {
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos) amp = query.size();
        size_t eq = query.find('=', pos);
        if (eq != std::string::npos && eq < amp) {
            if (query.substr(pos, eq - pos) == key) {
                return urlDecode(query.substr(eq + 1, amp - eq - 1));
            }
        }
        pos = amp + 1;
    }
    return {};
}

bool isValidVideoId(const std::string& id) {
    if (id.empty() || id.size() > 32) return false;
    for (char c : id) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
    }
    return true;
}

bool sendAllSocket(SOCKET s, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int chunk = static_cast<int>(std::min<size_t>(len - sent, 65536));
        int n = send(s, data + sent, chunk, 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

} // namespace

bool MediaBridge::muxFmp4ToProgressiveMp4(
    const std::vector<uint8_t>& videoFmp4,
    const std::vector<uint8_t>& audioFmp4,
    std::vector<uint8_t>& outMp4) {

    outMp4.clear();
    Fmp4Track vTrack, aTrack;
    bool hasV = !videoFmp4.empty() && parseFmp4SingleTrack(videoFmp4, true, vTrack);
    bool hasA = !audioFmp4.empty() && parseFmp4SingleTrack(audioFmp4, false, aTrack);
    if (!hasV && !hasA) return false;

    uint64_t vMs = hasV ? (vTrack.totalDuration * 1000ULL) / std::max<uint32_t>(1, vTrack.timescale) : 0;
    uint64_t aMs = hasA ? (aTrack.totalDuration * 1000ULL) / std::max<uint32_t>(1, aTrack.timescale) : 0;
    uint32_t maxMs = static_cast<uint32_t>(std::min<uint64_t>(std::max(vMs, aMs), 0xFFFFFFFFULL));

    // Build interleaved chunk plan (~24 samples per chunk) & compute mdat size
    std::vector<ChunkRun> vChunks, aChunks;
    std::vector<const Fmp4Sample*> mdatOrder;
    uint64_t mdatPayloadBytes = 0;
    size_t vi = 0, ai = 0;
    constexpr size_t kChunkSamples = 24;

    while ((hasV && vi < vTrack.samples.size()) || (hasA && ai < aTrack.samples.size())) {
        if (hasV && vi < vTrack.samples.size()) {
            size_t cnt = std::min(kChunkSamples, vTrack.samples.size() - vi);
            ChunkRun cr;
            cr.isVideo = true;
            cr.firstSample = static_cast<uint32_t>(vi);
            cr.sampleCount = static_cast<uint32_t>(cnt);
            cr.mdatRelOffset = mdatPayloadBytes;
            for (size_t k = 0; k < cnt; ++k) {
                const auto& smp = vTrack.samples[vi + k];
                mdatOrder.push_back(&smp);
                mdatPayloadBytes += smp.size;
            }
            vChunks.push_back(cr);
            vi += cnt;
        }
        if (hasA && ai < aTrack.samples.size()) {
            size_t cnt = std::min(kChunkSamples * 2, aTrack.samples.size() - ai);
            ChunkRun cr;
            cr.isVideo = false;
            cr.firstSample = static_cast<uint32_t>(ai);
            cr.sampleCount = static_cast<uint32_t>(cnt);
            cr.mdatRelOffset = mdatPayloadBytes;
            for (size_t k = 0; k < cnt; ++k) {
                const auto& smp = aTrack.samples[ai + k];
                mdatOrder.push_back(&smp);
                mdatPayloadBytes += smp.size;
            }
            aChunks.push_back(cr);
            ai += cnt;
        }
    }

    // Reserve exact total buffer to avoid reallocations
    outMp4.reserve(static_cast<size_t>(mdatPayloadBytes) + 131072);

    // 1. ftyp
    {
        size_t p = beginBox(outMp4, "ftyp");
        appendFourCC(outMp4, "isom");
        appendU32BE(outMp4, 512);
        appendFourCC(outMp4, "isom");
        appendFourCC(outMp4, "iso2");
        appendFourCC(outMp4, "avc1");
        appendFourCC(outMp4, "mp41");
        endBox(outMp4, p);
    }

    // 2. moov
    size_t moovPos = beginBox(outMp4, "moov");
    {
        size_t p = beginFullBox(outMp4, "mvhd", 0, 0);
        appendU32BE(outMp4, 0);
        appendU32BE(outMp4, 0);
        appendU32BE(outMp4, 1000);
        appendU32BE(outMp4, maxMs);
        appendU32BE(outMp4, 0x00010000u);
        appendU16BE(outMp4, 0x0100u);
        appendU16BE(outMp4, 0);
        appendU32BE(outMp4, 0);
        appendU32BE(outMp4, 0);
        const uint32_t mat[9] = {0x00010000u, 0, 0, 0, 0x00010000u, 0, 0, 0, 0x40000000u};
        for (uint32_t m : mat) appendU32BE(outMp4, m);
        for (int i = 0; i < 6; ++i) appendU32BE(outMp4, 0);
        appendU32BE(outMp4, (hasV && hasA) ? 3u : 2u);
        endBox(outMp4, p);
    }

    std::vector<size_t> stcoPatchOffsets;
    std::vector<uint64_t> stcoRelOffsets;
    uint32_t nextTrackId = 1;
    if (hasV) {
        writeTrackBox(outMp4, vTrack, nextTrackId++, maxMs, vChunks, stcoPatchOffsets, stcoRelOffsets);
    }
    if (hasA) {
        writeTrackBox(outMp4, aTrack, nextTrackId++, maxMs, aChunks, stcoPatchOffsets, stcoRelOffsets);
    }
    endBox(outMp4, moovPos);

    // 3. mdat header + patch stco chunk offsets cleanly
    size_t mdatBoxStart = outMp4.size();
    uint64_t mdatDataStart = static_cast<uint64_t>(mdatBoxStart) + 8ULL;
    appendU32BE(outMp4, static_cast<uint32_t>(8ULL + mdatPayloadBytes));
    appendFourCC(outMp4, "mdat");

    for (size_t i = 0; i < stcoPatchOffsets.size(); ++i) {
        patchU32BE(outMp4, stcoPatchOffsets[i], static_cast<uint32_t>(mdatDataStart + stcoRelOffsets[i]));
    }

    // Write exact interleaved chunks into mdat matching mdatRelOffset:
    outMp4.resize(static_cast<size_t>(mdatDataStart));
    size_t vci = 0, aci = 0;
    while (vci < vChunks.size() || aci < aChunks.size()) {
        if (vci < vChunks.size()) {
            const auto& cr = vChunks[vci++];
            for (uint32_t k = 0; k < cr.sampleCount; ++k) {
                const auto& smp = vTrack.samples[cr.firstSample + k];
                if (smp.size > 0 && smp.dataOffset + smp.size <= videoFmp4.size()) {
                    outMp4.insert(outMp4.end(), videoFmp4.data() + smp.dataOffset, videoFmp4.data() + smp.dataOffset + smp.size);
                }
            }
        }
        if (aci < aChunks.size()) {
            const auto& cr = aChunks[aci++];
            for (uint32_t k = 0; k < cr.sampleCount; ++k) {
                const auto& smp = aTrack.samples[cr.firstSample + k];
                if (smp.size > 0 && smp.dataOffset + smp.size <= audioFmp4.size()) {
                    outMp4.insert(outMp4.end(), audioFmp4.data() + smp.dataOffset, audioFmp4.data() + smp.dataOffset + smp.size);
                }
            }
        }
    }

    return outMp4.size() > mdatDataStart;
}

MediaBridge::MediaBridge() = default;

MediaBridge::~MediaBridge() {
    stop();
}

bool MediaBridge::start() {
    if (m_running.load()) return true;

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;

    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(0);
    if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(s, 32) != 0) {
        closesocket(s);
        return false;
    }

    sockaddr_in bound{};
    int blen = sizeof(bound);
    if (getsockname(s, reinterpret_cast<sockaddr*>(&bound), &blen) != 0) {
        closesocket(s);
        return false;
    }

    m_listenSock = static_cast<uintptr_t>(s);
    m_port.store(ntohs(bound.sin_port));
    m_running.store(true);
    m_acceptThread = std::thread(&MediaBridge::acceptLoop, this);
    return true;
}

void MediaBridge::stop() {
    bool wasRunning = m_running.exchange(false);
    if (m_listenSock != static_cast<uintptr_t>(~0ULL)) {
        closesocket(static_cast<SOCKET>(m_listenSock));
        m_listenSock = static_cast<uintptr_t>(~0ULL);
    }
    if (m_acceptThread.joinable()) {
        m_acceptThread.join();
    }
    m_port.store(0);
    if (wasRunning) {
        WSACleanup();
    }
}

void MediaBridge::acceptLoop() {
    SOCKET ls = static_cast<SOCKET>(m_listenSock);
    while (m_running.load()) {
        sockaddr_in peer{};
        int plen = sizeof(peer);
        SOCKET client = accept(ls, reinterpret_cast<sockaddr*>(&peer), &plen);
        if (client == INVALID_SOCKET) {
            if (!m_running.load()) break;
            continue;
        }
        std::thread(&MediaBridge::handleClient, this, static_cast<uintptr_t>(client)).detach();
    }
}

std::shared_ptr<MediaBridge::CachedVideo> MediaBridge::getOrBuildYouTubeVideo(const std::string& videoId, int targetHeight) {
    if (targetHeight <= 0) targetHeight = 480;
    std::string key = videoId + ":" + std::to_string(targetHeight);

    std::shared_ptr<CachedVideo> entry;
    bool needBuild = false;
    {
        std::lock_guard<std::mutex> lk(m_cacheMu);
        auto it = m_cache.find(key);
        if (it != m_cache.end()) {
            entry = it->second;
            m_lruKeys.remove(key);
            m_lruKeys.push_back(key);
        } else {
            entry = std::make_shared<CachedVideo>();
            m_cache[key] = entry;
            m_lruKeys.push_back(key);
            while (m_lruKeys.size() > 5) {
                std::string oldKey = m_lruKeys.front();
                m_lruKeys.pop_front();
                m_cache.erase(oldKey);
            }
            needBuild = true;
        }
    }

    if (needBuild) {
        std::string errMsg;
        std::string title;
        std::vector<int> quals;
        std::vector<uint8_t> finalMp4;

        // Fetch YouTube player JSON via ANDROID Innertube (returns unencrypted H.264 + AAC streams)
        const std::wstring ua = L"com.google.android.youtube/20.10.38 (Linux; U; Android 14) gzip";
        std::string payload =
            "{\"context\":{\"client\":{\"clientName\":\"ANDROID\",\"clientVersion\":\"20.10.38\","
            "\"androidSdkVersion\":34,\"osName\":\"Android\",\"osVersion\":\"14\"}},\"videoId\":\"" +
            videoId + "\"}";

        DWORD st = 0;
        std::string cr;
        uint64_t cl = 0;
        std::vector<uint8_t> jsonRaw;
        bool fetchedJson = winHttpRequest(
            L"https://www.youtube.com/youtubei/v1/player?prettyPrint=false",
            "POST", payload, ua, L"Content-Type: application/json\r\n", st, cr, cl, jsonRaw);

        json::Value doc;
        if (!fetchedJson || jsonRaw.empty() || !json::parse(std::string(jsonRaw.begin(), jsonRaw.end()), doc) || !doc.isObject()) {
            errMsg = "Failed to query YouTube Innertube player metadata.";
        } else {
            if (const auto* vd = doc.get("videoDetails")) {
                if (const auto* t = vd->get("title")) title = t->asString();
            }

            std::string progUrl;
            struct AdaptiveCandidate { int height = 0; int bitrate = 0; std::string url; };
            std::vector<AdaptiveCandidate> vCands;
            std::vector<AdaptiveCandidate> aCands;

            if (const auto* sd = doc.get("streamingData")) {
                if (const auto* fmts = sd->get("formats"); fmts && fmts->isArray()) {
                    for (const auto& f : fmts->asArray()) {
                        const auto* u = f.get("url");
                        const auto* mt = f.get("mimeType");
                        if (u && mt && mt->asString().find("video/mp4") != std::string::npos &&
                            mt->asString().find("avc1") != std::string::npos) {
                            progUrl = u->asString();
                            break;
                        }
                    }
                }
                if (const auto* af = sd->get("adaptiveFormats"); af && af->isArray()) {
                    for (const auto& f : af->asArray()) {
                        const auto* u = f.get("url");
                        const auto* mt = f.get("mimeType");
                        if (!u || !mt) continue;
                        std::string m = mt->asString();
                        int br = f.get("bitrate") ? static_cast<int>(f.get("bitrate")->asInt(0)) : 0;
                        if (m.find("video/mp4") != std::string::npos && m.find("avc1") != std::string::npos) {
                            int h = f.get("height") ? static_cast<int>(f.get("height")->asInt(0)) : 0;
                            if (h > 0) {
                                quals.push_back(h);
                                vCands.push_back({h, br, u->asString()});
                            }
                        } else if (m.find("audio/mp4") != std::string::npos && m.find("mp4a") != std::string::npos) {
                            aCands.push_back({0, br, u->asString()});
                        }
                    }
                }
            }

            std::sort(quals.begin(), quals.end());
            quals.erase(std::unique(quals.begin(), quals.end()), quals.end());

            // Prefer progressive H.264 if available and downloadable, otherwise pick best adaptive avc1 <= targetHeight
            std::string chosenVideoUrl;
            std::string chosenAudioUrl;
            if (!vCands.empty() && !aCands.empty()) {
                std::sort(vCands.begin(), vCands.end(), [](const AdaptiveCandidate& x, const AdaptiveCandidate& y) {
                    if (x.height != y.height) return x.height < y.height;
                    return x.bitrate < y.bitrate;
                });
                chosenVideoUrl = vCands.front().url;
                for (const auto& c : vCands) {
                    if (c.height <= targetHeight) chosenVideoUrl = c.url;
                }
                std::sort(aCands.begin(), aCands.end(), [](const AdaptiveCandidate& x, const AdaptiveCandidate& y) {
                    return x.bitrate > y.bitrate;
                });
                chosenAudioUrl = aCands.front().url;
            }

            if (!chosenVideoUrl.empty() && !chosenAudioUrl.empty()) {
                std::vector<uint8_t> vBytes, aBytes;
                bool okV = false, okA = false;
                std::thread tV([&]() {
                    okV = downloadUrlRangeOrFull(chosenVideoUrl, ua, vBytes);
                    if (!okV) {
                        for (const auto& c : vCands) {
                            if (c.url != chosenVideoUrl && downloadUrlRangeOrFull(c.url, ua, vBytes)) {
                                okV = true;
                                break;
                            }
                        }
                    }
                });
                std::thread tA([&]() { okA = downloadUrlRangeOrFull(chosenAudioUrl, ua, aBytes); });
                tV.join();
                tA.join();
                if (okV && okA) {
                    if (!muxFmp4ToProgressiveMp4(vBytes, aBytes, finalMp4)) {
                        errMsg = "Failed to remux fMP4 streams to MP4.";
                    }
                } else if (!progUrl.empty()) {
                    downloadUrlRangeOrFull(progUrl, ua, finalMp4);
                } else {
                    errMsg = "Failed downloading adaptive video/audio streams.";
                }
            } else if (!progUrl.empty()) {
                if (!downloadUrlRangeOrFull(progUrl, ua, finalMp4)) {
                    errMsg = "Failed downloading progressive MP4 stream.";
                }
            } else {
                errMsg = "No H.264/AAC MP4 streams available for this video.";
            }
        }

        {
            std::lock_guard<std::mutex> elk(entry->mu);
            entry->title = std::move(title);
            entry->qualities = std::move(quals);
            entry->mp4Bytes = std::move(finalMp4);
            entry->ok = !entry->mp4Bytes.empty();
            entry->errorMsg = std::move(errMsg);
            entry->done = true;
        }
        entry->cv.notify_all();
    } else {
        std::unique_lock<std::mutex> elk(entry->mu);
        entry->cv.wait(elk, [&]() { return entry->done || !m_running.load(); });
    }

    return entry;
}

void MediaBridge::handleClient(uintptr_t clientSockPtr) {
    SOCKET client = static_cast<SOCKET>(clientSockPtr);
    DWORD rcvTimeout = 10000;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcvTimeout), sizeof(rcvTimeout));

    std::string reqRaw;
    reqRaw.reserve(2048);
    char buf[4096];
    while (reqRaw.find("\r\n\r\n") == std::string::npos && reqRaw.size() < 16384) {
        int n = recv(client, buf, sizeof(buf), 0);
        if (n <= 0) break;
        reqRaw.append(buf, static_cast<size_t>(n));
    }

    auto sendSimple = [&](int code, const char* statusText, const char* ctype, const std::string& body) {
        std::ostringstream oss;
        oss << "HTTP/1.1 " << code << " " << statusText << "\r\n"
            << "Content-Type: " << ctype << "\r\n"
            << "Content-Length: " << body.size() << "\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Connection: close\r\n\r\n"
            << body;
        std::string resp = oss.str();
        sendAllSocket(client, resp.data(), resp.size());
        closesocket(client);
    };

    size_t lineEnd = reqRaw.find("\r\n");
    if (lineEnd == std::string::npos) {
        closesocket(client);
        return;
    }

    std::istringstream rl(reqRaw.substr(0, lineEnd));
    std::string method, target;
    rl >> method >> target;

    if (method == "OPTIONS") {
        std::string hdr =
            "HTTP/1.1 204 No Content\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Access-Control-Allow-Methods: GET, HEAD, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Range\r\n"
            "Connection: close\r\n\r\n";
        sendAllSocket(client, hdr.data(), hdr.size());
        closesocket(client);
        return;
    }

    if (method != "GET" && method != "HEAD") {
        sendSimple(405, "Method Not Allowed", "text/plain", "Method Not Allowed");
        return;
    }

    std::string path = target;
    std::string query;
    if (size_t q = target.find('?'); q != std::string::npos) {
        path = target.substr(0, q);
        query = target.substr(q + 1);
    }

    if (path == "/yt/play" || path == "/yt/meta") {
        std::string vid = extractQueryParam(query, "v");
        std::string qStr = extractQueryParam(query, "q");
        int targetQ = qStr.empty() ? 480 : std::clamp(std::atoi(qStr.c_str()), 144, 1080);
        if (!isValidVideoId(vid)) {
            sendSimple(400, "Bad Request", "application/json", "{\"ok\":false,\"error\":\"invalid videoId\"}");
            return;
        }

        auto entry = getOrBuildYouTubeVideo(vid, targetQ);
        if (!entry || !entry->ok) {
            std::string err = entry ? entry->errorMsg : "Unavailable";
            sendSimple(502, "Bad Gateway", "application/json", "{\"ok\":false,\"error\":\"" + err + "\"}");
            return;
        }

        if (path == "/yt/meta") {
            json::Object obj;
            obj["ok"] = true;
            obj["videoId"] = vid;
            obj["title"] = entry->title;
            json::Array qArr;
            for (int qv : entry->qualities) qArr.push_back(static_cast<int64_t>(qv));
            obj["qualities"] = json::Value(std::move(qArr));
            sendSimple(200, "OK", "application/json", json::dump(json::Value(std::move(obj))));
            return;
        }

        // Parse optional Range header ("Range: bytes=start-end")
        const auto& bytes = entry->mp4Bytes;
        uint64_t totalLen = bytes.size();
        uint64_t rangeStart = 0;
        uint64_t rangeEnd = (totalLen > 0) ? (totalLen - 1) : 0;
        bool isPartial = false;

        std::string lowerReq = reqRaw;
        for (char& c : lowerReq) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        size_t rPos = lowerReq.find("\r\nrange:");
        if (rPos != std::string::npos) {
            size_t rEnd = lowerReq.find("\r\n", rPos + 2);
            std::string rLine = lowerReq.substr(rPos + 8, rEnd - (rPos + 8));
            size_t bPos = rLine.find("bytes=");
            if (bPos != std::string::npos) {
                std::string spec = rLine.substr(bPos + 6);
                size_t dash = spec.find('-');
                if (dash != std::string::npos) {
                    std::string sPart = spec.substr(0, dash);
                    std::string ePart = spec.substr(dash + 1);
                    if (!sPart.empty()) {
                        rangeStart = std::strtoull(sPart.c_str(), nullptr, 10);
                        if (!ePart.empty()) {
                            rangeEnd = std::min<uint64_t>(totalLen - 1, std::strtoull(ePart.c_str(), nullptr, 10));
                        }
                        if (rangeStart < totalLen && rangeStart <= rangeEnd) {
                            isPartial = true;
                        }
                    }
                }
            }
        }

        if (rangeStart >= totalLen && totalLen > 0) {
            std::ostringstream oss;
            oss << "HTTP/1.1 416 Range Not Satisfiable\r\n"
                << "Content-Range: bytes */" << totalLen << "\r\n"
                << "Connection: close\r\n\r\n";
            std::string h = oss.str();
            sendAllSocket(client, h.data(), h.size());
            closesocket(client);
            return;
        }

        uint64_t sendLen = isPartial ? (rangeEnd - rangeStart + 1) : totalLen;
        std::ostringstream oss;
        if (isPartial) {
            oss << "HTTP/1.1 206 Partial Content\r\n"
                << "Content-Range: bytes " << rangeStart << "-" << rangeEnd << "/" << totalLen << "\r\n";
        } else {
            oss << "HTTP/1.1 200 OK\r\n";
        }
        oss << "Content-Type: video/mp4\r\n"
            << "Accept-Ranges: bytes\r\n"
            << "Content-Length: " << sendLen << "\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Cache-Control: no-store\r\n"
            << "Connection: close\r\n\r\n";

        std::string hdr = oss.str();
        if (sendAllSocket(client, hdr.data(), hdr.size()) && method == "GET" && sendLen > 0) {
            sendAllSocket(client, reinterpret_cast<const char*>(bytes.data() + rangeStart), static_cast<size_t>(sendLen));
        }
        closesocket(client);
        return;
    }

    if (path == "/proxy") {
        std::string targetUrl = extractQueryParam(query, "u");
        if (targetUrl.rfind("http://", 0) != 0 && targetUrl.rfind("https://", 0) != 0) {
            sendSimple(400, "Bad Request", "text/plain", "Invalid URL");
            return;
        }
        int needed = MultiByteToWideChar(CP_UTF8, 0, targetUrl.c_str(), -1, nullptr, 0);
        std::wstring wurl(static_cast<size_t>(std::max(0, needed - 1)), L'\0');
        if (needed > 1) MultiByteToWideChar(CP_UTF8, 0, targetUrl.c_str(), -1, wurl.data(), needed);

        std::wstring rangeHdr;
        std::string lowerReq = reqRaw;
        for (char& c : lowerReq) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        size_t rPos = lowerReq.find("\r\nrange:");
        if (rPos != std::string::npos) {
            size_t rEnd = lowerReq.find("\r\n", rPos + 2);
            std::string rawR = reqRaw.substr(rPos + 8, rEnd - (rPos + 8));
            while (!rawR.empty() && rawR.front() == ' ') rawR.erase(rawR.begin());
            int rn = MultiByteToWideChar(CP_UTF8, 0, rawR.c_str(), -1, nullptr, 0);
            if (rn > 1) {
                std::wstring wr(static_cast<size_t>(rn - 1), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, rawR.c_str(), -1, wr.data(), rn);
                rangeHdr = L"Range: " + wr + L"\r\n";
            }
        }

        DWORD st = 0;
        std::string cr;
        uint64_t cl = 0;
        std::vector<uint8_t> body;
        if (!winHttpRequest(
                wurl, method, "",
                L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/134.0.0.0 Safari/537.36",
                rangeHdr, st, cr, cl, body)) {
            sendSimple(502, "Bad Gateway", "text/plain", "Upstream proxy failed");
            return;
        }
        std::ostringstream oss;
        oss << "HTTP/1.1 " << st << (st == 206 ? " Partial Content" : " OK") << "\r\n"
            << "Content-Type: video/mp4\r\n"
            << "Accept-Ranges: bytes\r\n";
        if (!cr.empty()) oss << "Content-Range: " << cr << "\r\n";
        oss << "Content-Length: " << (method == "HEAD" ? cl : body.size()) << "\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Connection: close\r\n\r\n";
        std::string hdr = oss.str();
        if (sendAllSocket(client, hdr.data(), hdr.size()) && method == "GET" && !body.empty()) {
            sendAllSocket(client, reinterpret_cast<const char*>(body.data()), body.size());
        }
        closesocket(client);
        return;
    }

    sendSimple(404, "Not Found", "text/plain", "Not Found");
}

} // namespace lynxion
