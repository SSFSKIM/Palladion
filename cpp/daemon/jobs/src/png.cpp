#include "png.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace palladion::daemon::jobs {

namespace {

static_assert(std::endian::native == std::endian::little);

std::uint64_t word(const std::uint8_t* p) {
  std::uint64_t v;
  std::memcpy(&v, p, sizeof v);
  return v;
}

void be32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(std::uint8_t(v >> s));
}

// CRC-32 eight bytes at a time (slicing-by-8).
using CrcTables = std::array<std::array<std::uint32_t, 256>, 8>;
constexpr CrcTables kCrc = [] {
  CrcTables t{};
  for (std::uint32_t n = 0; n < 256; ++n) {
    std::uint32_t c = n;
    for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    t[0][n] = c;
  }
  for (std::size_t s = 1; s < 8; ++s)
    for (std::uint32_t n = 0; n < 256; ++n) t[s][n] = t[0][t[s - 1][n] & 0xFF] ^ (t[s - 1][n] >> 8);
  return t;
}();

std::uint32_t crc32(std::span<const std::uint8_t> d) {
  std::uint32_t c = 0xFFFFFFFFu;
  std::size_t i = 0;
  for (; i + 8 <= d.size(); i += 8) {
    const std::uint64_t w = word(&d[i]) ^ c;
    c = 0;
    for (std::size_t k = 0; k < 8; ++k) c ^= kCrc[7 - k][(w >> (8 * k)) & 0xFF];
  }
  for (; i < d.size(); ++i) c = kCrc[0][(c ^ d[i]) & 0xFF] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

// Adler-32 of the bytes before compression. A run of zeros is one step.
struct Adler {
  std::uint64_t a = 1, b = 0;
  void zeros(std::uint64_t n) { b = (b + n * a) % 65521; }
  void add(std::span<const std::uint8_t> d) {
    constexpr std::size_t kBlock = 1024;  // sums below stay far inside 32 bits
    for (std::size_t i = 0; i < d.size(); i += kBlock) {
      const std::size_t n = std::min(kBlock, d.size() - i);
      std::uint32_t sum = 0, weighted = 0;
      for (std::size_t k = 0; k < n; ++k) {
        sum += d[i + k];
        weighted += std::uint32_t(n - k) * d[i + k];
      }
      b = (b + n * a + weighted) % 65521;
      a = (a + sum) % 65521;
    }
  }
  std::uint32_t value() const { return std::uint32_t(b << 16 | a); }
};

// Deflate's fixed codes (RFC 1951, 3.2.6), bit-reversed for a writer that fills from the low bit.
struct Code {
  std::uint16_t bits;
  std::uint8_t length;
};
constexpr std::uint16_t reversed(std::uint32_t v, int n) {
  std::uint32_t r = 0;
  for (int i = 0; i < n; ++i) r |= ((v >> i) & 1u) << (n - 1 - i);
  return std::uint16_t(r);
}
constexpr std::array<Code, 288> kSymbol = [] {
  std::array<Code, 288> t{};
  for (std::uint32_t s = 0; s < 288; ++s)
    t[s] = s < 144   ? Code{reversed(0x30 + s, 8), 8}
           : s < 256 ? Code{reversed(0x190 + s - 144, 9), 9}
           : s < 280 ? Code{reversed(s - 256, 7), 7}
                     : Code{reversed(0xC0 + s - 280, 8), 8};
  return t;
}();
// A match of 3 to 258 bytes: its length symbol and extra bits together (the distance follows).
struct Match {
  std::uint32_t bits;
  std::uint32_t length;
};
constexpr std::array<Match, 259> kMatch = [] {
  std::array<Match, 259> t{};
  constexpr std::array<int, 29> base = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  constexpr std::array<int, 29> extra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  for (int n = 3; n <= 258; ++n) {
    std::size_t s = 28;
    while (base[s] > n) --s;
    const Code c = kSymbol[257 + s];
    t[std::size_t(n)] = {std::uint32_t(c.bits) | std::uint32_t(n - base[s]) << c.length, std::uint32_t(c.length + extra[s])};
  }
  return t;
}();

class Bits {
 public:
  explicit Bits(std::vector<std::uint8_t>& out) : out_(out) {}
  /// Room for `bits` more bits, so that put() need not look.
  void reserve(std::size_t bits) {
    if (out_.size() < at_ + bits / 8 + 16) out_.resize(std::max(out_.size() * 2, at_ + bits / 8 + 16));
  }
  void put(std::uint64_t v, unsigned n) {
    held_ |= v << count_;
    count_ += n;
    std::memcpy(out_.data() + at_, &held_, sizeof held_);
    at_ += count_ / 8;
    held_ >>= count_ & ~7u;
    count_ &= 7;
  }
  void start(std::size_t at) { at_ = at; }
  /// Pads the last byte and gives the vector its length.
  void finish() {
    if (count_) put(0, 8 - count_);
    out_.resize(at_);
  }

 private:
  std::vector<std::uint8_t>& out_;
  std::size_t at_ = 0;
  std::uint64_t held_ = 0;
  unsigned count_ = 0;  // below 8 between calls, so a put of up to 56 bits fits
};

/// How far d[i..] repeats the bytes `distance` before it.
std::size_t repeats(const std::uint8_t* d, std::size_t i, std::size_t n, std::size_t distance) {
  std::size_t k = i;
  for (; k + 8 <= n; k += 8)
    if (const std::uint64_t x = word(d + k) ^ word(d + k - distance)) return k - i + std::size_t(std::countr_zero(x)) / 8;
  while (k < n && d[k] == d[k - distance]) ++k;
  return k - i;
}

void match(Bits& bits, std::size_t n, std::uint64_t distance_code) {
  while (n) {
    std::size_t m = std::min<std::size_t>(n, 258);
    if (n > m && n - m < 3) m = n - 3;  // no remainder shorter than a match can be
    bits.put(kMatch[m].bits | distance_code << kMatch[m].length, kMatch[m].length + 5);
    n -= m;
  }
}

void chunk_end(std::vector<std::uint8_t>& out, std::size_t type_at) {
  // A chunk holds 2^31 - 1 bytes. Past about 477 million pixels of noise the picture does not fit its one IDAT.
  if (out.size() - type_at - 4 > 0x7FFFFFFFu) throw std::length_error("encode_png: the picture is too large for a PNG chunk");
  const std::uint32_t n = std::uint32_t(out.size() - type_at - 4);
  for (std::size_t i = 0; i < 4; ++i) out[type_at - 4 + i] = std::uint8_t(n >> (24 - 8 * i));
  be32(out, crc32(std::span(out).subspan(type_at)));
}
std::size_t chunk_begin(std::vector<std::uint8_t>& out, std::string_view type) {
  be32(out, 0);
  const std::size_t at = out.size();
  out.insert(out.end(), type.begin(), type.end());
  return at;
}

}  // namespace

std::vector<std::uint8_t> encode_png(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint32_t height,
                                     std::uint32_t channels) {
  if ((channels != 3 && channels != 4) || width == 0 || height == 0 || pixels.size() != std::size_t(width) * height * channels)
    throw std::invalid_argument("encode_png: pixels do not match the size");
  const std::size_t stride = std::size_t(width) * channels;
  std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::size_t at = chunk_begin(out, "IHDR");
  be32(out, width);
  be32(out, height);
  out.insert(out.end(), {8, std::uint8_t(channels == 4 ? 6 : 2), 0, 0, 0});
  chunk_end(out, at);

  // Every row is the difference from the row above (filter Up), in one deflate block of fixed codes, whose only matches
  // repeat the pixel before. What the engine draws is mostly areas of one colour, so most rows are all zeros and most of
  // the rest are runs; a noisy picture costs at most 9 bits a byte. The file is for looking at soon, not for keeping.
  at = chunk_begin(out, "IDAT");
  out.insert(out.end(), {0x78, 0x01});
  const std::size_t body = out.size();
  Bits bits(out);
  bits.start(body);
  bits.reserve(64);
  bits.put(0b011, 3);  // the last block, fixed codes
  Adler adler;
  const std::uint64_t distance = reversed(channels - 1, 5);
  std::vector<std::uint8_t> row(1 + stride);
  row[0] = 2;
  const Code up = kSymbol[2];
  for (std::uint32_t y = 0; y < height; ++y) {
    const std::uint8_t* cur = pixels.data() + y * stride;
    bits.reserve((stride + 1) * 9 + 64);
    if (y && std::memcmp(cur, cur - stride, stride) == 0) {
      bits.put(up.bits, up.length);
      for (std::uint32_t c = 0; c < channels; ++c) bits.put(kSymbol[0].bits, kSymbol[0].length);
      const std::size_t rest = stride - channels;
      if (rest >= 3) match(bits, rest, distance);  // a whole number of pixels, so 0 or at least 3
      adler.a = (adler.a + 2) % 65521;
      adler.b += adler.a;
      adler.zeros(stride);
      continue;
    }
    if (y) for (std::size_t i = 0; i < stride; ++i) row[1 + i] = std::uint8_t(cur[i] - cur[std::ptrdiff_t(i) - std::ptrdiff_t(stride)]);
    else std::copy_n(cur, stride, row.begin() + 1);
    adler.add(row);
    const std::uint8_t* d = row.data();
    const std::size_t n = row.size();
    std::size_t i = 0;
    while (i < n) {
      if (i > channels) {
        const std::size_t run = repeats(d, i, n, channels);
        if (run >= 3) {
          match(bits, run, distance);
          i += run;
          continue;
        }
      }
      const Code c = kSymbol[d[i++]];
      bits.put(c.bits, c.length);
    }
  }
  bits.reserve(64);
  bits.put(kSymbol[256].bits, kSymbol[256].length);
  bits.finish();
  be32(out, adler.value());
  chunk_end(out, at);
  at = chunk_begin(out, "IEND");
  chunk_end(out, at);
  return out;
}

}  // namespace palladion::daemon::jobs
