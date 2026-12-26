#include "png.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <functional>
#include <queue>
#include <stdexcept>
#include <string_view>
#include <tuple>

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

/// The CRC of what `before` is the CRC of, followed by `d`.
std::uint32_t crc32(std::span<const std::uint8_t> d, std::uint32_t before = 0) {
  std::uint32_t c = ~before;
  std::size_t i = 0;
  for (; i + 8 <= d.size(); i += 8) {
    const std::uint64_t w = word(&d[i]) ^ c;
    c = 0;
    for (std::size_t k = 0; k < 8; ++k) c ^= kCrc[7 - k][(w >> (8 * k)) & 0xFF];
  }
  for (; i < d.size(); ++i) c = kCrc[0][(c ^ d[i]) & 0xFF] ^ (c >> 8);
  return ~c;
}

// The CRC of two runs of bytes, from the CRC of each and the length of the second. A CRC is a polynomial over GF(2),
// its highest power in the lowest bit: n bytes that follow multiply it by x^8n, modulo the CRC's own polynomial.
constexpr std::uint32_t times(std::uint32_t a, std::uint32_t b) {
  std::uint32_t p = 0;
  for (std::uint32_t bit = 1u << 31; bit; bit >>= 1) {
    if (a & bit) p ^= b;
    b = (b & 1) ? 0xEDB88320u ^ (b >> 1) : b >> 1;
  }
  return p;
}
std::uint32_t crc32_joined(std::uint32_t first, std::uint32_t second, std::uint64_t second_bytes) {
  std::uint32_t power = 1u << 23;  // x^8
  for (; second_bytes; second_bytes >>= 1, power = times(power, power))
    if (second_bytes & 1) first = times(first, power);
  return first ^ second;
}

// The two sums of Adler-32 over the bytes before compression. A run of zeros is one step. The checksum's own start is
// a = 1; the sums of a part of the bytes start at 0 and are added to those of what comes before it.
struct Adler {
  std::uint64_t a = 0, b = 0;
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
  void add(const Adler& part, std::uint64_t bytes) {
    b = (b + bytes % 65521 * a + part.b) % 65521;
    a = (a + part.a) % 65521;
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
// The shortest match each length symbol from 257 stands for, and its extra bits.
constexpr std::array<std::uint32_t, 29> kLength = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<std::uint32_t, 29> kExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
// A match of 3 to 258 bytes: its length symbol and extra bits together (the distance follows).
struct Match {
  std::uint32_t bits;
  std::uint32_t length;
};
constexpr std::array<Match, 259> kMatch = [] {
  std::array<Match, 259> t{};
  for (std::uint32_t n = 3; n <= 258; ++n) {
    std::size_t s = 28;
    while (kLength[s] > n) --s;
    const Code c = kSymbol[257 + s];
    t[n] = {std::uint32_t(c.bits) | (n - kLength[s]) << c.length, c.length + kExtra[s]};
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
  /// Zeros up to a whole byte.
  void pad() {
    if (count_) put(0, 8 - count_);
  }
  /// Pads the last byte and gives the vector its length.
  void finish() {
    pad();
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

// A band of rows: a whole number of bytes of the deflate stream, and the checksums of its part.
struct Band {
  std::vector<std::uint8_t> bytes;
  std::uint32_t crc = 0;
  Adler adler;
};

/// Bit 7 of every byte that is 0 in `x`.
std::uint64_t zero_bytes(std::uint64_t x) {
  constexpr std::uint64_t k = 0x7F7F7F7F7F7F7F7Full;
  return ~(((x & k) + k) | x | k);
}

// The pixels to code: `channels` of each are kept, 3 of the 4 there when every alpha is 255.
struct Picture {
  const std::uint8_t* pixels;
  std::size_t width, from;  // the pixels a row holds, the channels they come with
  std::uint32_t channels;
  std::size_t stride() const { return width * from; }
};

bool opaque(const std::uint8_t* rgba, std::size_t pixels) {
  std::uint32_t all = 0xFFFFFFFFu;
  for (std::size_t i = 0; i < pixels; ++i) {
    std::uint32_t p;
    std::memcpy(&p, rgba + 4 * i, 4);
    all &= p;
  }
  return all >> 24 == 255;
}

// Row y less the row above it, after the filter's byte in `row`: taken as the pixels come, then closed up to the channels kept.
void differences(std::vector<std::uint8_t>& row, const Picture& p, std::uint32_t y) {
  const std::size_t from = p.stride();
  const std::uint8_t* cur = p.pixels + y * from;
  if (y) for (std::size_t i = 0; i < from; ++i) row[1 + i] = std::uint8_t(cur[i] - cur[std::ptrdiff_t(i) - std::ptrdiff_t(from)]);
  else std::copy_n(cur, from, row.begin() + 1);
  if (p.channels != p.from)
    for (std::size_t x = 1; x < p.width; ++x) {
      std::uint32_t pixel;
      std::memcpy(&pixel, &row[1 + 4 * x], 4);
      std::memcpy(&row[1 + 3 * x], &pixel, 4);
    }
}

// Every row is the difference from the row above (filter Up), in one deflate block of fixed codes, whose only matches
// repeat the pixel before. What the engine draws is mostly areas of one colour, so most rows are all zeros and most of
// the rest are runs; a noisy picture costs at most 9 bits a byte. The file is for looking at soon, not for keeping.
// No row's code looks at another's, so a band costs the picture only the end of its block.
void encode_band(Band& band, const Picture& p, std::uint32_t first, std::uint32_t end, bool last) {
  const std::uint32_t channels = p.channels;
  const std::size_t from = p.stride(), stride = p.width * channels;
  Bits bits(band.bytes);
  bits.reserve(64);
  bits.put(last ? 0b011 : 0b010, 3);  // whether it is the last block; fixed codes
  Adler adler;
  const std::uint64_t distance = reversed(channels - 1, 5);
  std::vector<std::uint8_t> row(1 + from);  // its differences are taken as the pixels come, then closed up to `stride`
  row[0] = 2;
  const Code up = kSymbol[2];
  for (std::uint32_t y = first; y < end; ++y) {
    const std::uint8_t* cur = p.pixels + y * from;
    bits.reserve((stride + 1) * 9 + 64);
    if (y && std::memcmp(cur, cur - from, from) == 0) {
      bits.put(up.bits, up.length);
      for (std::uint32_t c = 0; c < channels; ++c) bits.put(kSymbol[0].bits, kSymbol[0].length);
      const std::size_t rest = stride - channels;
      if (rest >= 3) match(bits, rest, distance);  // a whole number of pixels, so 0 or at least 3
      adler.a = (adler.a + 2) % 65521;
      adler.b += adler.a;
      adler.zeros(stride);
      continue;
    }
    differences(row, p, y);
    adler.add(std::span(row).first(1 + stride));
    const std::uint8_t* d = row.data();
    const std::size_t n = 1 + stride;
    std::size_t i = 0;
    const auto literals = [&](std::size_t count) {  // at most 6: 54 bits
      std::uint64_t v = 0;
      unsigned length = 0;
      for (std::size_t k = 0; k < count; ++k) {
        const Code c = kSymbol[d[i + k]];
        v |= std::uint64_t(c.bits) << length;
        length += c.length;
      }
      bits.put(v, length);
      i += count;
    };
    literals(1);
    literals(channels);
    while (i < n) {
      // The next place where three bytes repeat the pixel before; what comes ahead of it goes out as it is.
      std::size_t ahead = std::min<std::size_t>(6, n - i);
      if (i + 8 <= n) {
        const std::uint64_t same = zero_bytes(word(d + i) ^ word(d + i - channels));
        if (const std::uint64_t three = same & same >> 8 & same >> 16) ahead = std::size_t(std::countr_zero(three)) / 8;
      } else if (repeats(d, i, n, channels) >= 3) {
        ahead = 0;
      } else {
        ahead = 1;
      }
      if (ahead) {
        literals(ahead);
        continue;
      }
      const std::size_t run = repeats(d, i, n, channels);
      match(bits, run, distance);
      i += run;
    }
  }
  bits.reserve(64);
  bits.put(kSymbol[256].bits, kSymbol[256].length);
  if (!last) {  // an empty stored block, which ends on a whole byte: the next band starts there
    bits.put(0, 3);
    bits.pad();
    bits.put(0xFFFF0000u, 32);
  }
  bits.finish();
  band.adler = adler;
  band.crc = crc32(band.bytes);
}

// Code lengths of at most 15 bits for symbols that come `counts` times, 0 for one that doesn't; two of them at least do.
std::array<std::uint8_t, 286> fitted(std::array<std::uint64_t, 286> counts) {
  for (;;) {
    std::array<std::uint8_t, 286> lengths{};
    struct Tree {
      std::uint64_t count;
      std::uint32_t at;  // a symbol, or 286 + a joint
      bool operator>(const Tree& o) const { return std::tie(count, at) > std::tie(o.count, o.at); }
    };
    std::priority_queue<Tree, std::vector<Tree>, std::greater<>> trees;
    for (std::uint32_t s = 0; s < 286; ++s)
      if (counts[s]) trees.push({counts[s], s});
    std::vector<std::array<std::uint32_t, 2>> joints;
    while (trees.size() > 1) {
      const Tree a = trees.top();
      trees.pop();
      const Tree b = trees.top();
      trees.pop();
      joints.push_back({a.at, b.at});
      trees.push({a.count + b.count, 285 + std::uint32_t(joints.size())});
    }
    std::vector<std::uint32_t> depth(joints.size());
    std::uint32_t deepest = 0;
    for (std::size_t j = joints.size(); j-- > 0;)  // a joint stands before those it is part of
      for (const std::uint32_t at : joints[j]) {
        if (at >= 286) depth[at - 286] = depth[j] + 1;
        else lengths[at] = std::uint8_t(std::min(depth[j] + 1, 255u)), deepest = std::max(deepest, depth[j] + 1);
      }
    if (deepest <= 15) return lengths;
    for (std::uint64_t& n : counts) n = n ? n / 2 + 1 : 0;  // flatter
  }
}

// The band with codes of its own instead of the fixed ones (RFC 1951, 3.2.7), its bytes otherwise as encode_band's.
void encode_band_fitted(Band& band, const Picture& p, std::uint32_t first, std::uint32_t end, bool last) {
  const std::uint32_t channels = p.channels;
  const std::size_t n = 1 + p.width * channels;
  std::vector<std::uint16_t> tokens;  // a byte, or 256 + the length of a match
  tokens.reserve((end - first) * n);
  std::array<std::uint64_t, 286> counts{};
  counts[256] = 1;
  const auto symbol = [](std::size_t m) {  // of a match of m bytes, and its extra bits' number
    std::uint32_t s = 0;
    while (s < 28 && kLength[s + 1] <= m) ++s;
    return s;
  };
  band.adler = {};
  std::vector<std::uint8_t> row(1 + p.stride());
  row[0] = 2;
  for (std::uint32_t y = first; y < end; ++y) {
    differences(row, p, y);
    band.adler.add(std::span(row).first(n));
    for (std::size_t i = 0; i < n;) {
      std::size_t run = i <= channels ? 0 : repeats(row.data(), i, n, channels);
      if (run < 3) {
        tokens.push_back(row[i]), ++counts[row[i]], ++i;
        continue;
      }
      i += run;
      while (run) {
        std::size_t m = std::min<std::size_t>(run, 258);
        if (run > m && run - m < 3) m = run - 3;
        tokens.push_back(std::uint16_t(256 + m)), ++counts[257 + symbol(m)];
        run -= m;
      }
    }
  }
  const std::array<std::uint8_t, 286> lengths = fitted(counts);
  std::array<Code, 286> codes{};
  for (std::uint32_t length = 1, next = 0; length <= 15; ++length, next <<= 1)
    for (std::uint32_t s = 0; s < 286; ++s)
      if (lengths[s] == length) codes[s] = {reversed(next++, int(length)), std::uint8_t(length)};
  std::array<Match, 259> matches{};
  for (std::size_t m = 3; m <= 258; ++m) {
    const std::uint32_t s = symbol(m);
    const Code c = codes[257 + s];
    matches[m] = {std::uint32_t(c.bits) | std::uint32_t(m - kLength[s]) << c.length, std::uint32_t(c.length + kExtra[s])};
  }

  band.bytes.clear();
  Bits bits(band.bytes);
  bits.reserve(2048);
  bits.put(last ? 0b101 : 0b100, 3);  // whether it is the last block; codes of its own
  bits.put(286 - 257, 5);
  bits.put(channels - 1, 5);  // the distances up to the only one there is
  bits.put(19 - 4, 4);
  for (const int s : {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15}) bits.put(s < 16 ? 4 : 0, 3);  // a length is its 4 bits
  for (const std::uint8_t l : lengths) bits.put(reversed(l, 4), 4);
  for (std::uint32_t d = 0; d < channels; ++d) bits.put(reversed(d + 1 == channels, 4), 4);
  for (const std::uint16_t t : tokens) {
    bits.reserve(64);
    if (t < 256) bits.put(codes[t].bits, codes[t].length);
    else bits.put(matches[t - 256u].bits, matches[t - 256u].length + 1);  // and the distance's one bit, 0
  }
  bits.reserve(128);
  bits.put(codes[256].bits, codes[256].length);
  if (!last) {
    bits.put(0, 3);
    bits.pad();
    bits.put(0xFFFF0000u, 32);
  }
  bits.finish();
  band.crc = crc32(band.bytes);
}

// The bands of a picture are fixed by its size, so its bytes are too, whatever threads code it. At 256 KiB of rows a
// band's own 6 bytes or so are nothing, and a 1080p picture has some thirty to share out; a picture below 512 KiB is
// one band, coded in less time than the other threads take to wake.
constexpr std::size_t kBandBytes = std::size_t(1) << 18;

void chunk(std::vector<std::uint8_t>& out, std::string_view type, std::span<const std::uint8_t> data) {
  be32(out, std::uint32_t(data.size()));
  const std::size_t at = out.size();
  out.insert(out.end(), type.begin(), type.end());
  out.insert(out.end(), data.begin(), data.end());
  be32(out, crc32(std::span(out).subspan(at)));
}

}  // namespace

std::vector<std::uint8_t> encode_png(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint32_t height,
                                     std::uint32_t channels, render::tier0::ThreadPool* pool) {
  if ((channels != 3 && channels != 4) || width == 0 || height == 0 || pixels.size() != std::size_t(width) * height * channels)
    throw std::invalid_argument("encode_png: pixels do not match the size");
  const auto each = [&](std::size_t n, auto&& f) {
    if (pool) pool->parallel_for(int(n), [&](int k, int) { f(std::size_t(k)); });
    else for (std::size_t k = 0; k < n; ++k) f(k);
  };
  std::vector<Band> bands(std::clamp<std::size_t>(pixels.size() / kBandBytes, 1, height));
  const auto row = [&](std::size_t b) { return std::uint32_t(height * b / bands.size()); };  // where band b starts
  Picture picture{pixels.data(), width, channels, channels};
  if (channels == 4) {
    std::atomic<bool> all = true;
    each(bands.size(), [&](std::size_t b) {
      if (all && !opaque(pixels.data() + row(b) * picture.stride(), (row(b + 1) - row(b)) * std::size_t(width))) all = false;
    });
    if (all) picture.channels = 3;
  }
  std::uint64_t size = 0;
  const auto code = [&](const auto& encode) {
    each(bands.size(), [&](std::size_t b) { encode(bands[b], picture, row(b), row(b + 1), b + 1 == bands.size()); });
    size = 2 + 4;  // zlib's header and checksum
    for (const Band& b : bands) size += b.bytes.size();
  };
  code(encode_band);
  if (size + 64 > kSeenBytes) code(encode_band_fitted);
  // A chunk holds 2^31 - 1 bytes. Past about 477 million pixels of noise the picture does not fit its one IDAT.
  if (size > 0x7FFFFFFFu) throw std::length_error("encode_png: the picture is too large for a PNG chunk");
  std::vector<std::uint8_t> out;
  out.reserve(std::size_t(size) + 64);
  out.insert(out.end(), {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'});
  std::vector<std::uint8_t> head;
  be32(head, width);
  be32(head, height);
  head.insert(head.end(), {8, std::uint8_t(picture.channels == 4 ? 6 : 2), 0, 0, 0});
  chunk(out, "IHDR", head);
  be32(out, std::uint32_t(size));
  const std::size_t at = out.size();
  out.insert(out.end(), {'I', 'D', 'A', 'T', 0x78, 0x01});
  std::uint32_t crc = crc32(std::span(out).subspan(at));
  Adler adler{.a = 1};
  for (std::size_t b = 0; b < bands.size(); ++b) {
    const Band& band = bands[b];
    out.insert(out.end(), band.bytes.begin(), band.bytes.end());
    crc = crc32_joined(crc, band.crc, band.bytes.size());
    adler.add(band.adler, (row(b + 1) - row(b)) * (std::uint64_t(width) * picture.channels + 1));
  }
  const std::size_t sum = out.size();
  be32(out, adler.value());
  be32(out, crc32(std::span(out).subspan(sum), crc));
  chunk(out, "IEND", {});
  return out;
}

}  // namespace palladion::daemon::jobs
