// The points at which a pixel is asked: Sobol's sequence, each batch scrambled by itself (Owen's scrambling, as Laine
// and Karras compute it), so that every point is uniform by itself and the batches are independent.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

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
  /// The `j`-th of the `of` points that take this one's place among `of` times as many.
  Point part(std::uint32_t j, std::uint32_t of) const { return {seed_, index_ * of + j}; }
  /// The k-th pair of the point; or the `j`-th of `of` such pairs, which together fill the square as `of` times as many
  /// points do.
  Pair pair(std::uint32_t k, std::uint32_t j = 0, std::uint32_t of = 1) const {
    const std::uint32_t index = index_ * of + j;
    // Past the sequence's dimensions they are used again, with the batch's points in another order.
    const std::uint32_t round = k / (kDimensions / 2), d = k % (kDimensions / 2) * 2;
    const std::uint64_t s = mix(seed_ + round);
    const std::uint32_t i = round ? scrambled(index, std::uint32_t(s >> 32)) : index;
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

/// Where in the unit square a pixel's light was found, and points that go there oftener: a density learnt from points
/// that are thrown away, never less than a share of the even one, by which what a point brings is divided.
class Bend {
 public:
  static constexpr int kSide = 16;
  /// What a point at `p` brought is taken in; `made` of such bends, once all is in, gives the density.
  void take(Pair p, double brought) { cell_[row(p.a)][row(p.b)] += float(brought * brought); }
  void add(const Bend& b) {
    for (int i = 0; i < kSide; ++i)
      for (int j = 0; j < kSide; ++j) cell_[i][j] += b.cell_[i][j];
  }
  void make() {
    constexpr double kEven = 0.35;
    double all = 0;
    for (auto& r : cell_)
      for (float& c : r) all += c = std::sqrt(c);
    for (int i = 0; i < kSide; ++i) {
      double line = 0;
      for (float& c : cell_[i]) line += c = float(kEven / (kSide * kSide) + (all > 0 ? (1 - kEven) * c / all : (1 - kEven) / (kSide * kSide)));
      rows_[i] = float(line);
    }
  }
  /// `p` moved to where light is; `density` is that of the place it is moved to.
  Pair operator()(Pair p, double& density) const {
    const auto [i, a] = pick(rows_.data(), p.a);
    const auto [j, b] = pick(cell_[i].data(), p.b);
    density = double(cell_[i][j]) * kSide * kSide;
    return {(i + a) / kSide, (j + b) / kSide};
  }

 private:
  static std::size_t row(double x) { return std::size_t(std::min(kSide - 1, int(x * kSide))); }
  static std::pair<std::size_t, double> pick(const float* share, double x) {
    double all = 0;
    for (int k = 0; k < kSide; ++k) all += double(share[k]);
    x *= all;
    std::size_t k = 0;
    while (k + 1 < std::size_t(kSide) && x >= double(share[k])) x -= double(share[k++]);
    return {k, std::clamp(x / double(share[k]), 1e-12, 1 - 1e-12)};
  }
  std::array<std::array<float, kSide>, kSide> cell_{};
  std::array<float, kSide> rows_{};
};

}  // namespace palladion::reference::scene
