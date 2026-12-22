// A minimal MPEG-2 transport stream writer for nvceil's joins: one H.264 or HEVC video stream, a PAT and PMT at the
// start of every chunk, one PES per access unit carrying its PTS and DTS. Raw Annex B carries no timestamps, and
// FFmpeg's raw H.264/HEVC demuxers give every packet pts = dts, so a stream with B-frames remuxed from raw Annex B into
// MP4 comes out with its frames in decode order. The transport stream carries NVENC's own presentation times, so
// chunk files written one after another (continuity counters and timestamps run on across chunks) join by byte
// concatenation and remux into MP4 by stream copy with correct display order.
#pragma once

#include <cstdint>
#include <cstdio>
#include <vector>

namespace ts {

inline uint32_t crc32(const uint8_t* p, size_t n) {  // MPEG-2: poly 0x04C11DB7, init ~0, not reflected
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= uint32_t(p[i]) << 24;
        for (int k = 0; k < 8; ++k) c = (c & 0x80000000u) ? (c << 1) ^ 0x04C11DB7u : c << 1;
    }
    return c;
}

class Writer {
public:
    static constexpr uint16_t kPmtPid = 0x1000, kVideoPid = 0x100;
    explicit Writer(bool hevc) : streamType_(hevc ? 0x24 : 0x1B) {}

    // Writes the tables (call at the start of every chunk file).
    void tables(FILE* f) {
        uint8_t pat[] = {0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, uint8_t(0xE0 | (kPmtPid >> 8)), uint8_t(kPmtPid & 0xFF), 0, 0, 0, 0};
        section(f, 0x0000, pat, sizeof pat, ccPat_);
        uint8_t pmt[] = {0x02, 0xB0, 0x12, 0x00, 0x01, 0xC1, 0x00, 0x00, uint8_t(0xE0 | (kVideoPid >> 8)), uint8_t(kVideoPid & 0xFF), 0xF0, 0x00,
                         streamType_, uint8_t(0xE0 | (kVideoPid >> 8)), uint8_t(kVideoPid & 0xFF), 0xF0, 0x00, 0, 0, 0, 0};
        section(f, kPmtPid, pmt, sizeof pmt, ccPmt_);
    }

    // One access unit; pts and dts in 90 kHz units (dts <= pts).
    void frame(FILE* f, const uint8_t* data, size_t size, uint64_t pts, uint64_t dts) {
        std::vector<uint8_t> pes = {0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0xC0, 10};
        stamp(pes, 0x3, pts);
        stamp(pes, 0x1, dts);
        pes.insert(pes.end(), data, data + size);
        size_t pos = 0;
        bool first = true;
        while (pos < pes.size()) {
            uint8_t pkt[188];
            pkt[0] = 0x47;
            pkt[1] = uint8_t((first ? 0x40 : 0x00) | (kVideoPid >> 8));
            pkt[2] = uint8_t(kVideoPid & 0xFF);
            const size_t remaining = pes.size() - pos;
            const size_t afBase = first ? 8 : 0;  // length byte + flags + 6-byte PCR on the first packet of a PES
            size_t payload = std::min(remaining, size_t(184) - afBase);
            size_t af = afBase;
            if (payload == remaining && 184 - afBase > payload) af = 184 - payload;  // last packet: stuff the AF
            pkt[3] = uint8_t((af ? 0x30 : 0x10) | (ccVideo_++ & 0x0F));
            size_t o = 4;
            if (af) {
                pkt[o++] = uint8_t(af - 1);
                if (af > 1) {
                    pkt[o++] = first ? 0x10 : 0x00;
                    size_t used = 2;
                    if (first) {
                        const uint64_t base = dts > 900 ? dts - 900 : 0;  // PCR 10 ms ahead of the decode time
                        pkt[o++] = uint8_t(base >> 25), pkt[o++] = uint8_t(base >> 17), pkt[o++] = uint8_t(base >> 9);
                        pkt[o++] = uint8_t(base >> 1), pkt[o++] = uint8_t(((base & 1) << 7) | 0x7E), pkt[o++] = 0x00;
                        used += 6;
                    }
                    for (; used < af; ++used) pkt[o++] = 0xFF;
                }
            }
            std::copy(pes.begin() + pos, pes.begin() + pos + payload, pkt + o);
            pos += payload;
            fwrite(pkt, 1, 188, f);
            first = false;
        }
    }

private:
    static void stamp(std::vector<uint8_t>& v, uint8_t prefix, uint64_t t) {
        t &= (1ull << 33) - 1;
        v.push_back(uint8_t((prefix << 4) | ((t >> 29) & 0x0E) | 1));
        v.push_back(uint8_t(t >> 22));
        v.push_back(uint8_t(((t >> 14) & 0xFE) | 1));
        v.push_back(uint8_t(t >> 7));
        v.push_back(uint8_t(((t << 1) & 0xFE) | 1));
    }
    static void section(FILE* f, uint16_t pid, uint8_t* sec, size_t n, uint8_t& cc) {
        const uint32_t c = crc32(sec, n - 4);
        sec[n - 4] = uint8_t(c >> 24), sec[n - 3] = uint8_t(c >> 16), sec[n - 2] = uint8_t(c >> 8), sec[n - 1] = uint8_t(c);
        uint8_t pkt[188];
        std::fill(pkt, pkt + 188, 0xFF);
        pkt[0] = 0x47, pkt[1] = uint8_t(0x40 | (pid >> 8)), pkt[2] = uint8_t(pid & 0xFF), pkt[3] = uint8_t(0x10 | (cc++ & 0x0F));
        pkt[4] = 0x00;  // pointer field
        std::copy(sec, sec + n, pkt + 5);
        fwrite(pkt, 1, 188, f);
    }
    uint8_t streamType_;
    uint8_t ccPat_ = 0, ccPmt_ = 0, ccVideo_ = 0;
};

}  // namespace ts
