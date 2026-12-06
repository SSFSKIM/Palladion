#pragma once
#include <zlib.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
namespace s1 {
inline bool write_f32(const std::string& path, const std::vector<float>& v) {
  FILE* f = fopen(path.c_str(), "wb"); if (!f) return false;
  fwrite(v.data(), 4, v.size(), f); fclose(f); return true;
}
inline void png_chunk(FILE* f, const char* type, const std::vector<uint8_t>& d) {
  uint8_t len[4] = {uint8_t(d.size() >> 24), uint8_t(d.size() >> 16), uint8_t(d.size() >> 8), uint8_t(d.size())};
  fwrite(len, 1, 4, f); fwrite(type, 1, 4, f); if (!d.empty()) fwrite(d.data(), 1, d.size(), f);
  uLong c = crc32(0, (const Bytef*)type, 4); if (!d.empty()) c = crc32(c, d.data(), uInt(d.size()));
  uint8_t cb[4] = {uint8_t(c >> 24), uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)}; fwrite(cb, 1, 4, f);
}
// rgba: premultiplied float over an opaque background (so effectively straight); written as RGBA8.
inline bool write_png(const std::string& path, const std::vector<float>& rgba, int w, int h) {
  std::vector<uint8_t> raw(size_t(h) * (1 + 4 * w));
  for (int y = 0; y < h; y++) {
    raw[size_t(y) * (1 + 4 * w)] = 0;
    for (int x = 0; x < 4 * w; x++) raw[size_t(y) * (1 + 4 * w) + 1 + x] = uint8_t(std::lround(std::min(1.f, std::max(0.f, rgba[size_t(y) * 4 * w + x])) * 255.f));
  }
  uLongf n = compressBound(uLong(raw.size())); std::vector<uint8_t> z(n);
  compress2(z.data(), &n, raw.data(), uLong(raw.size()), 6); z.resize(n);
  FILE* f = fopen(path.c_str(), "wb"); if (!f) return false;
  const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10}; fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ih = {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 6, 0, 0, 0};
  png_chunk(f, "IHDR", ih); png_chunk(f, "IDAT", z); png_chunk(f, "IEND", {}); fclose(f); return true;
}
}
