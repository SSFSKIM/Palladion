// N5 X2. All words and sums wrap modulo 2^32. The header is computed
// once per frame. The other terms are independently summable, including
// when placement presents segments of an entry out of contour order.
#pragma once
#include "palladion/render/coverage2d/record.h"

#include <bit>
#include <initializer_list>

namespace palladion::render::coverage2d {
namespace key_detail {
constexpr uint32_t lane(uint32_t l, uint32_t x) {
  return (0x9e3779b9u * (l + 1)) ^ (x * 0x85ebca6bu);
}
constexpr uint32_t step(uint32_t h, uint32_t x) {
  h ^= std::rotl(x * 0xcc9e2d51u, 15) * 0x1b873593u;
  return std::rotl(h, 13) * 5 + 0xe6546b64u;
}
constexpr uint32_t finish(uint32_t h) {
  h = (h ^ (h >> 16)) * 0x85ebca6bu;
  h = (h ^ (h >> 13)) * 0xc2b2ae35u;
  return h ^ (h >> 16);
}
// One domain per kind of term. The rank is a word of its own: XORed into the
// lane it would cancel against the next word alike in all four lanes.
constexpr uint32_t kEntry = 0xfffffffcu, kSegment = 0xfffffffdu, kFrame = 0xfffffffeu, kTilePosition = 0xffffffffu;
inline void term(Key& k, uint32_t domain, std::initializer_list<uint32_t> words) {
  for (uint32_t l = 0; l < 4; ++l) {
    uint32_t h = lane(l, domain);
    for (auto x : words) h = step(h, x);
    k[l] += finish(h);
  }
}
}  // namespace key_detail

inline Key frame_seed(uint32_t width, uint32_t height, float tolerance,
                      std::span<const int32_t, 64> sx, std::span<const int32_t, 64> sy,
                      std::span<const int, 4> point_bits) {
  Key k{};
  for (uint32_t l = 0; l < 4; ++l) {
    auto h = key_detail::lane(l, key_detail::kFrame);
    for (auto x : {kVersion, uint32_t(kGridBits), width, height, std::bit_cast<uint32_t>(tolerance)})
      h = key_detail::step(h, x);
    for (auto x : sx) h = key_detail::step(h, uint32_t(x));
    for (auto y : sy) h = key_detail::step(h, uint32_t(y));
    for (auto p : point_bits) h = key_detail::step(h, uint32_t(p));
    k[l] = key_detail::finish(h);
  }
  return k;
}
inline Key tile_seed(Key header, uint32_t tx, uint32_t ty) {
  key_detail::term(header, key_detail::kTilePosition, {tx, ty});
  return header;
}
inline void key_entry(Key& k, uint32_t rank, bool even_odd, int32_t corner, bool edged, bool opaque_solid) {
  key_detail::term(k, key_detail::kEntry, {rank, uint32_t(even_odd), uint32_t(corner),
                                          uint32_t(edged) | (uint32_t(opaque_solid) << 1)});
}
inline void key_segment(Key& k, uint32_t rank, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
  key_detail::term(k, key_detail::kSegment, {rank, uint32_t(x0), uint32_t(y0), uint32_t(x1), uint32_t(y1)});
}
}  // namespace palladion::render::coverage2d
