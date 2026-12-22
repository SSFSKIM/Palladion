// N5 X2. Every message has a kind and a fixed sequence of u32 fields;
// booleans are full words, signed fields convert modulo 2^32. The tile
// names its post-cut entry count; each entry names its segment count.
// G places segments out of order. Hash each typed item fully (including
// its entry rank) before summing independently mod 2^32 in each lane.
// This retains multiplicity, unlike XOR. The identity is geometry, not
// colour, entity or frame-local index.
#pragma once
#include "palladion/render/coverage2d/record.h"

#include <bit>

namespace palladion::render::coverage2d {
namespace key_detail {

// MurmurHash3_x86_128. Adapted from
// https://github.com/aappleby/smhasher/blob/master/src/MurmurHash3.cpp
// MurmurHash3 was written by Austin Appleby, and is placed in the public
// domain. The author hereby disclaims copyright to this source code.
constexpr uint32_t finish(uint32_t h) {
  h = (h ^ (h >> 16)) * 0x85ebca6bu;
  h = (h ^ (h >> 13)) * 0xc2b2ae35u;
  return h ^ (h >> 16);
}

constexpr void combine(Key& h) {
  h[0] += h[1] + h[2] + h[3];
  h[1] += h[0];
  h[2] += h[0];
  h[3] += h[0];
}

// First bytes of the supplied words, low byte first. The X2 messages
// use only whole blocks; SMHasher's verification exercises tails too.
constexpr Key murmur128(std::span<const uint32_t> words, uint32_t bytes, uint32_t seed) {
  constexpr uint32_t c[] = {0x239b961bu, 0xab0e9789u, 0x38b34ae5u, 0xa1e38b93u};
  auto mix = [&](uint32_t i, uint32_t x) { return std::rotl(x * c[i], 15 + int(i)) * c[(i + 1) % 4]; };
  Key h{seed, seed, seed, seed};
  for (uint32_t j = 0; j < bytes / 16; ++j) {
    auto b = words.subspan(4 * j, 4);
    h[0] = (std::rotl(h[0] ^ mix(0, b[0]), 19) + h[1]) * 5 + 0x561ccd1bu;
    h[1] = (std::rotl(h[1] ^ mix(1, b[1]), 17) + h[2]) * 5 + 0x0bcaa747u;
    h[2] = (std::rotl(h[2] ^ mix(2, b[2]), 15) + h[3]) * 5 + 0x96cd1c35u;
    h[3] = (std::rotl(h[3] ^ mix(3, b[3]), 13) + h[0]) * 5 + 0x32ac3b17u;
  }
  for (uint32_t i = 0; 4 * i < bytes % 16; ++i) {
    const uint32_t left = bytes % 16 - 4 * i;
    const uint32_t x = words[4 * (bytes / 16) + i];
    h[i] ^= mix(i, left >= 4 ? x : x & ((1u << (8 * left)) - 1));
  }
  for (auto& lane : h) lane ^= bytes;
  combine(h);
  for (auto& lane : h) lane = finish(lane);
  combine(h);
  return h;
}

enum Kind : uint32_t { Frame = 1, Tile, Entry, Segment, Step, Clip, Sampled };

template <size_t N>
constexpr void add(Key& sum, const uint32_t (&item)[N]) {
  static_assert(N % 4 == 0);
  const Key h = murmur128(item, 4 * N, 0);
  for (int i = 0; i < 4; ++i) sum[i] += h[i];
}
}  // namespace key_detail

inline Key frame_seed(uint32_t width, uint32_t height, float tolerance,
                      std::span<const int32_t, 64> sx, std::span<const int32_t, 64> sy,
                      std::span<const int, 4> point_bits) {
  uint32_t words[8 + 64 + 64 + 4] = {key_detail::Frame, kVersion, kGridBits, width, height,
                                     std::bit_cast<uint32_t>(tolerance), 64, 4};
  for (int i = 0; i < 64; ++i) {
    words[8 + i] = uint32_t(sx[i]);
    words[72 + i] = uint32_t(sy[i]);
  }
  for (int i = 0; i < 4; ++i) words[136 + i] = uint32_t(point_bits[i]);
  Key k{};
  key_detail::add(k, words);
  return k;
}

inline Key tile_seed(Key header, uint32_t tx, uint32_t ty, uint32_t entries) {
  key_detail::add(header, {key_detail::Tile, tx, ty, entries});
  return header;
}

inline void key_entry(Key& k, uint32_t rank, bool even_odd, int32_t corner, bool edged, bool opaque_solid,
                      uint32_t segments) {
  key_detail::add(k, {key_detail::Entry, rank, kVersion, segments, uint32_t(even_odd), uint32_t(corner),
                      uint32_t(edged), uint32_t(opaque_solid)});
}

inline void key_segment(Key& k, uint32_t rank, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
  key_detail::add(k, {key_detail::Segment, rank, kVersion, kGridBits, uint32_t(x0), uint32_t(y0),
                      uint32_t(x1), uint32_t(y1)});
}

// Groups (groups.h). A tile without them has none of these terms.
inline void key_sampled(Key& k) { key_detail::add(k, {key_detail::Sampled, kVersion, 0, 0}); }
// An entry that is a border (record.h's kinds; 3 is a draw), has a clip (its
// rank among those with an edge in the tile that are in use, plus one) or took
// over a group.
inline void key_step(Key& k, uint32_t rank, uint32_t kind, uint32_t clip, bool handed) {
  key_detail::add(k, {key_detail::Step, rank, kVersion, kind, clip, uint32_t(handed), 0, 0});
}
// A clip; its segments are key_segment's, with kClipRank added.
constexpr uint32_t kClipRank = 1u << 31;
inline void key_clip(Key& k, uint32_t rank, uint32_t parent, bool even_odd, int32_t corner, uint32_t segments) {
  key_detail::add(k, {key_detail::Clip, rank, kVersion, segments, uint32_t(even_odd), uint32_t(corner), parent, 0});
}
}  // namespace palladion::render::coverage2d
