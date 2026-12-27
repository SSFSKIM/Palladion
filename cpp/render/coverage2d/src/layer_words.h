// What packing a kept layer's tile and reading it share, as the kernels do it.
#pragma once
#include <bit>
#include <cstdint>

namespace palladion::render::coverage2d {
inline float over(float v) {  // 1 / v
  float y = std::bit_cast<float>(0x7EF311C7u - std::bit_cast<uint32_t>(v));
  for (int i = 0; i < 3; ++i) y = y * (2.f - v * y);
  return y;
}
// The value `at` fifteenths of the way from one to the other, a byte a channel (layer_cell.slang).
inline uint32_t layer_between(uint32_t from, uint32_t to, uint32_t at) {
  const uint32_t w = (at * 273 + 32) >> 6;
  const auto two = [&](uint32_t shift) { return ((64 - w) * (from >> shift & 0x00ff00ffu) + w * (to >> shift & 0x00ff00ffu) + 0x00200020u) >> 6 & 0x00ff00ffu; };
  return two(0) | two(8) << 8;
}
}  // namespace palladion::render::coverage2d
