// The points at which a pixel is asked: Sobol's sequence, each batch scrambled by itself (Owen's scrambling, as Laine
// and Karras compute it), so that every point is uniform by itself and the batches are independent.
#pragma once
#include <array>
#include <cstdint>

namespace palladion::reference::scene {

inline std::uint64_t mix(std::uint64_t x) {  // splitmix64's finalizer
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}

inline constexpr int kDimensions = 16;
/// Direction numbers of the first dimensions: Joe and Kuo, "new-joe-kuo-6.21201".
const std::array<std::array<std::uint32_t, 32>, kDimensions>& sobol_directions();

inline std::uint32_t reversed(std::uint32_t v) {
  v = (v >> 1 & 0x55555555u) | (v & 0x55555555u) << 1;
  v = (v >> 2 & 0x33333333u) | (v & 0x33333333u) << 2;
  v = (v >> 4 & 0x0F0F0F0Fu) | (v & 0x0F0F0F0Fu) << 4;
  return __builtin_bswap32(v);
}
/// Owen's scrambling of the bits of `v`, the highest first.
inline std::uint32_t scrambled(std::uint32_t v, std::uint32_t seed) {
  v = reversed(v);
  v ^= v * 0x3D20ADEAu;
  v += seed;
  v *= (seed >> 16) | 1u;
  v ^= v * 0x05526C56u;
  v ^= v * 0x53A22864u;
  return reversed(v);
}

struct Pair {
  double a, b;  // in (0, 1)
};

/// One point of one batch of a pixel: pairs of numbers, by what they are for.
class Point {
 public:
  Point(std::uint64_t seed, std::uint32_t index) : seed_(seed), index_(index) {}
  Pair pair(std::uint32_t k) const {
    // Past the sequence's dimensions they are used again, with the batch's points in another order.
    const std::uint32_t round = k / (kDimensions / 2), d = k % (kDimensions / 2) * 2;
    const std::uint64_t s = mix(seed_ + round);
    const std::uint32_t i = round ? scrambled(index_, std::uint32_t(s >> 32)) : index_;
    return {value(i, d, mix(s ^ d)), value(i, d + 1, mix(s ^ (d + 1)))};
  }

 private:
  static double value(std::uint32_t i, std::uint32_t d, std::uint64_t seed) {
    const auto& v = sobol_directions()[d];
    std::uint32_t x = 0;
    for (; i; i &= i - 1) x ^= v[std::uint32_t(__builtin_ctz(i))];
    // The scrambling gives the first 32 bits, a hash of them the rest: no value is met twice for want of digits.
    x = scrambled(x, std::uint32_t(seed)) ^ std::uint32_t(seed >> 32);
    return (double(x) + (double(mix(seed ^ x) >> 32) + 0.5) * 0x1p-32) * 0x1p-32;
  }
  std::uint64_t seed_;
  std::uint32_t index_;
};

}  // namespace palladion::reference::scene
