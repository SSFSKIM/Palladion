// vtceil: the I420 source and its one-time CPU conversion into the encoder's native input formats.
// A source frame is 8-bit 4:2:0 video range (ffmpeg's yuv420p); chroma is repeated (nearest) where the target
// subsamples less, and 8-bit codes are scaled to 10/16-bit by a shift (v << 2 for 10-bit, v << 8 for 16-bit
// containers), so a decoder's output converted back to yuv420p compares directly with the source.
#pragma once
#include <CoreVideo/CoreVideo.h>

#include <cstdint>
#include <cstring>
#include <string>

namespace vtceil {

struct I420View {
    uint32_t w = 0, h = 0;
    const uint8_t* y = nullptr;
    const uint8_t* u = nullptr;
    const uint8_t* v = nullptr;
    uint8_t Y(uint32_t x, uint32_t yy) const { return y[size_t(yy) * w + x]; }
    uint8_t U(uint32_t x, uint32_t yy) const { return u[size_t(yy / 2) * (w / 2) + x / 2]; }  // full-res coordinates
    uint8_t V(uint32_t x, uint32_t yy) const { return v[size_t(yy / 2) * (w / 2) + x / 2]; }
};

inline std::string fourccStr(OSType t) {
    char s[5] = {char(t >> 24), char(t >> 16), char(t >> 8), char(t), 0};
    for (int i = 0; i < 4; ++i)
        if (s[i] < 32 || s[i] > 126) return std::to_string(t);
    return s;
}
inline OSType fourccOf(const std::string& s) {
    if (s.size() != 4) return 0;
    return (OSType(uint8_t(s[0])) << 24) | (OSType(uint8_t(s[1])) << 16) | (OSType(uint8_t(s[2])) << 8) | OSType(uint8_t(s[3]));
}

// The formats this harness can fill from an I420 frame.
inline bool canConvert(OSType f) {
    switch (f) {
        case '420v': case 'x420': case '422v': case 'x422': case '444v': case 'x444':
        case '2vuy': case 'v210': case 'y408': case 'v408': case 'y416':
            return true;
        default:
            return false;
    }
}
inline bool isTenBitOrMore(OSType f) { return f == 'x420' || f == 'x422' || f == 'x444' || f == 'v210' || f == 'y416'; }

// Fills a locked pixel buffer of format `f` from `s`. Returns false for a format it cannot fill.
inline bool fillPixelBuffer(CVPixelBufferRef pb, const I420View& s) {
    const OSType f = CVPixelBufferGetPixelFormatType(pb);
    const uint32_t W = s.w, H = s.h;
    if (f == '420v' || f == 'x420' || f == '422v' || f == 'x422' || f == '444v' || f == 'x444') {
        const bool wide = f == 'x420' || f == 'x422' || f == 'x444';
        const uint32_t cw = (f == '444v' || f == 'x444') ? W : W / 2;  // chroma plane width in CbCr pairs
        const uint32_t ch = (f == '420v' || f == 'x420') ? H / 2 : H;
        uint8_t* yb = static_cast<uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 0));
        uint8_t* cb = static_cast<uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 1));
        const size_t yr = CVPixelBufferGetBytesPerRowOfPlane(pb, 0), cr = CVPixelBufferGetBytesPerRowOfPlane(pb, 1);
        for (uint32_t j = 0; j < H; ++j) {
            const uint8_t* src = s.y + size_t(j) * W;
            if (wide) {
                uint16_t* d = reinterpret_cast<uint16_t*>(yb + j * yr);
                for (uint32_t i = 0; i < W; ++i) d[i] = uint16_t(src[i]) << 8;
            } else {
                memcpy(yb + j * yr, src, W);
            }
        }
        const uint32_t xs = W / cw, ys = H / ch;  // full-res pixels per chroma sample
        for (uint32_t j = 0; j < ch; ++j)
            for (uint32_t i = 0; i < cw; ++i) {
                const uint8_t u = s.U(i * xs, j * ys), v = s.V(i * xs, j * ys);
                if (wide) {
                    uint16_t* d = reinterpret_cast<uint16_t*>(cb + j * cr);
                    d[2 * i] = uint16_t(u) << 8;
                    d[2 * i + 1] = uint16_t(v) << 8;
                } else {
                    cb[j * cr + 2 * i] = u;
                    cb[j * cr + 2 * i + 1] = v;
                }
            }
        return true;
    }
    uint8_t* base = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(pb));
    const size_t rb = CVPixelBufferGetBytesPerRow(pb);
    switch (f) {
        case '2vuy':  // Cb Y0 Cr Y1
            for (uint32_t j = 0; j < H; ++j) {
                uint8_t* d = base + j * rb;
                for (uint32_t i = 0; i < W; i += 2) {
                    d[2 * i + 0] = s.U(i, j);
                    d[2 * i + 1] = s.Y(i, j);
                    d[2 * i + 2] = s.V(i, j);
                    d[2 * i + 3] = s.Y(i + 1, j);
                }
            }
            return true;
        case 'v210': {  // 6 pixels in four little-endian 32-bit words of three 10-bit samples
            if (W % 6) return false;
            for (uint32_t j = 0; j < H; ++j) {
                uint32_t* d = reinterpret_cast<uint32_t*>(base + j * rb);
                for (uint32_t i = 0; i < W; i += 6, d += 4) {
                    auto Y = [&](uint32_t k) { return uint32_t(s.Y(i + k, j)) << 2; };
                    auto U = [&](uint32_t k) { return uint32_t(s.U(i + k, j)) << 2; };
                    auto V = [&](uint32_t k) { return uint32_t(s.V(i + k, j)) << 2; };
                    d[0] = U(0) | (Y(0) << 10) | (V(0) << 20);
                    d[1] = Y(1) | (U(2) << 10) | (Y(2) << 20);
                    d[2] = V(2) | (Y(3) << 10) | (U(4) << 20);
                    d[3] = Y(4) | (V(4) << 10) | (Y(5) << 20);
                }
            }
            return true;
        }
        case 'y408':  // A Y' Cb Cr, 8-bit
        case 'v408':  // Cb Y' Cr A, 8-bit
            for (uint32_t j = 0; j < H; ++j) {
                uint8_t* d = base + j * rb;
                for (uint32_t i = 0; i < W; ++i, d += 4) {
                    if (f == 'y408') { d[0] = 255; d[1] = s.Y(i, j); d[2] = s.U(i, j); d[3] = s.V(i, j); }
                    else { d[0] = s.U(i, j); d[1] = s.Y(i, j); d[2] = s.V(i, j); d[3] = 255; }
                }
            }
            return true;
        case 'y416':  // A Y' Cb Cr, 16-bit little-endian
            for (uint32_t j = 0; j < H; ++j) {
                uint16_t* d = reinterpret_cast<uint16_t*>(base + j * rb);
                for (uint32_t i = 0; i < W; ++i, d += 4) {
                    d[0] = 65535;
                    d[1] = uint16_t(s.Y(i, j)) << 8;
                    d[2] = uint16_t(s.U(i, j)) << 8;
                    d[3] = uint16_t(s.V(i, j)) << 8;
                }
            }
            return true;
        default:
            return false;
    }
}

}  // namespace vtceil
