#include "palladion/reference/image.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace palladion::reference {
namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
void put_be32(uint32_t v, uint8_t* o) {
  o[0] = uint8_t(v >> 24);
  o[1] = uint8_t(v >> 16);
  o[2] = uint8_t(v >> 8);
  o[3] = uint8_t(v);
}
int paeth(int a, int b, int c) {
  int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}
template <class T>
Image<T> read_raw(const std::string& path, int w, int h, int c) {
  if (w <= 0 || h <= 0 || c <= 0) throw std::runtime_error(path + ": size and channels must be positive");
  std::vector<uint8_t> b = read_file(path);
  size_t want = size_t(w) * size_t(h) * size_t(c) * sizeof(T);
  if (b.size() != want)
    throw std::runtime_error(path + ": " + std::to_string(b.size()) + " bytes, expected " + std::to_string(want) + " for " +
                             std::to_string(w) + "x" + std::to_string(h) + "x" + std::to_string(c));
  Image<T> img{w, h, c, std::vector<T>(size_t(w) * size_t(h) * size_t(c))};
  std::memcpy(img.v.data(), b.data(), want);
  return img;
}

}  // namespace

uint8_t to_code(float v) { return uint8_t(std::floor(std::clamp(double(v), 0.0, 1.0) * 255.0 + 0.5)); }

ImageU8 to_codes(const ImageF32& img) {
  ImageU8 o{img.width, img.height, img.channels, std::vector<uint8_t>(img.v.size())};
  for (size_t i = 0; i < img.v.size(); ++i) {
    if (!std::isfinite(img.v[i])) {
      size_t p = i / size_t(img.channels);
      throw std::runtime_error("non-finite sample at pixel (" + std::to_string(p % size_t(img.width)) + ", " +
                               std::to_string(p / size_t(img.width)) + ")");
    }
    o.v[i] = to_code(img.v[i]);
  }
  return o;
}

std::vector<uint8_t> read_file(const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) throw std::runtime_error("cannot open " + path);
  std::vector<uint8_t> buf;
  uint8_t tmp[1 << 16];
  size_t k;
  while ((k = std::fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + k);
  bool failed = std::ferror(f) != 0;
  std::fclose(f);
  if (failed) throw std::runtime_error("cannot read " + path);
  return buf;
}

void write_raw(const std::string& path, const void* data, size_t bytes) {
  std::string tmp = path + ".tmp";
  FILE* f = std::fopen(tmp.c_str(), "wb");
  if (!f) throw std::runtime_error("cannot write " + path);
  bool ok = std::fwrite(data, 1, bytes, f) == bytes;
  ok = std::fclose(f) == 0 && ok;
  if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) throw std::runtime_error("cannot write " + path);
}

ImageU8 read_raw_u8(const std::string& p, int w, int h, int c) { return read_raw<uint8_t>(p, w, h, c); }
ImageF32 read_raw_f32(const std::string& p, int w, int h, int c) { return read_raw<float>(p, w, h, c); }
ImageU32 read_raw_u32(const std::string& p, int w, int h, int c) { return read_raw<uint32_t>(p, w, h, c); }

ImageU8 read_png(const std::string& path) {
  std::vector<uint8_t> b = read_file(path);
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (b.size() < 8 || std::memcmp(b.data(), sig, 8) != 0) throw std::runtime_error(path + ": not a PNG");
  size_t off = 8;
  int w = 0, h = 0, channels = 0;
  std::vector<uint8_t> z;
  bool ihdr = false;
  while (off + 12 <= b.size()) {
    uint32_t n = be32(&b[off]);
    if (n > b.size() - off - 12) throw std::runtime_error(path + ": truncated chunk");
    const char* type = reinterpret_cast<const char*>(&b[off + 4]);
    const uint8_t* d = &b[off + 8];
    if (std::memcmp(type, "IHDR", 4) == 0) {
      if (n != 13) throw std::runtime_error(path + ": bad IHDR");
      w = int(be32(d));
      h = int(be32(d + 4));
      int depth = d[8], ct = d[9], interlace = d[12];
      if (depth != 8 || interlace != 0) throw std::runtime_error(path + ": only 8-bit, non-interlaced PNG is read");
      channels = ct == 0 ? 1 : ct == 4 ? 2 : ct == 2 ? 3 : ct == 6 ? 4 : 0;
      if (!channels) throw std::runtime_error(path + ": palette PNG is not read");
      if (w <= 0 || h <= 0) throw std::runtime_error(path + ": bad size");
      ihdr = true;
    } else if (std::memcmp(type, "IDAT", 4) == 0) {
      z.insert(z.end(), d, d + n);
    } else if (std::memcmp(type, "tRNS", 4) == 0) {
      throw std::runtime_error(path + ": colour-key transparency (tRNS) is not read");
    } else if (std::memcmp(type, "IEND", 4) == 0) {
      break;
    }
    off += 12 + n;
  }
  if (!ihdr) throw std::runtime_error(path + ": no IHDR");
  size_t stride = size_t(w) * size_t(channels);
  std::vector<uint8_t> raw(size_t(h) * (stride + 1));
  uLongf rl = uLongf(raw.size());
  if (uncompress(raw.data(), &rl, z.data(), uLong(z.size())) != Z_OK || rl != raw.size())
    throw std::runtime_error(path + ": bad image data");
  ImageU8 img{w, h, channels, std::vector<uint8_t>(stride * size_t(h))};
  int bpp = channels;
  for (int y = 0; y < h; ++y) {
    int filter = raw[size_t(y) * (stride + 1)];
    const uint8_t* src = &raw[size_t(y) * (stride + 1) + 1];
    uint8_t* dst = &img.v[size_t(y) * stride];
    const uint8_t* up = y ? &img.v[size_t(y - 1) * stride] : nullptr;
    for (size_t x = 0; x < stride; ++x) {
      int a = x >= size_t(bpp) ? dst[x - size_t(bpp)] : 0, bb = up ? up[x] : 0;
      int c = (up && x >= size_t(bpp)) ? up[x - size_t(bpp)] : 0;
      int p = 0;
      switch (filter) {
        case 0: p = 0; break;
        case 1: p = a; break;
        case 2: p = bb; break;
        case 3: p = (a + bb) / 2; break;
        case 4: p = paeth(a, bb, c); break;
        default: throw std::runtime_error(path + ": bad filter");
      }
      dst[x] = uint8_t(src[x] + p);
    }
  }
  return img;
}

void write_png(const std::string& path, const ImageU8& img) {
  if (img.channels < 1 || img.channels > 4) throw std::runtime_error("write_png: 1-4 channels");
  static const int ct[5] = {0, 0, 4, 2, 6};
  size_t stride = size_t(img.width) * size_t(img.channels);
  std::vector<uint8_t> raw(size_t(img.height) * (stride + 1), 0);
  for (int y = 0; y < img.height; ++y) std::memcpy(&raw[size_t(y) * (stride + 1) + 1], &img.v[size_t(y) * stride], stride);
  uLongf zl = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(zl);
  if (compress2(z.data(), &zl, raw.data(), uLong(raw.size()), 6) != Z_OK) throw std::runtime_error("zlib");
  z.resize(zl);
  std::vector<uint8_t> out = {137, 80, 78, 71, 13, 10, 26, 10};
  auto chunk = [&](const char* t, const uint8_t* d, size_t n) {
    uint8_t hdr[8];
    put_be32(uint32_t(n), hdr);
    std::memcpy(hdr + 4, t, 4);
    out.insert(out.end(), hdr, hdr + 8);
    if (n) out.insert(out.end(), d, d + n);
    uLong c = crc32(0, hdr + 4, 4);
    if (n) c = crc32(c, d, uInt(n));
    uint8_t cb[4];
    put_be32(uint32_t(c), cb);
    out.insert(out.end(), cb, cb + 4);
  };
  uint8_t ihdr[13];
  put_be32(uint32_t(img.width), ihdr);
  put_be32(uint32_t(img.height), ihdr + 4);
  ihdr[8] = 8;
  ihdr[9] = uint8_t(ct[img.channels]);
  ihdr[10] = ihdr[11] = ihdr[12] = 0;
  chunk("IHDR", ihdr, 13);
  chunk("IDAT", z.data(), z.size());
  chunk("IEND", nullptr, 0);
  write_raw(path, out.data(), out.size());
}

}  // namespace palladion::reference
