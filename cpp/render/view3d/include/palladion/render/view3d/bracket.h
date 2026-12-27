// Which of a description's values over the shutter a moment lies between.
#pragma once
#include <cstddef>

namespace palladion::render::view3d {

/// The bracket of a list of values over the shutter in which a moment lies, sixteenths of it, and that moment as
/// scene::Between counts it: the first at 4, the second at 12.
struct Bracket {
  std::size_t a = 0, b = 0;
  double at = 4;
};
/// `n`: how many values there are; `middle`: Scene3::middle, of three the second lies in the middle and the others at a fourth.
inline Bracket bracket(std::size_t n, bool middle, double sixteenths) {
  if (n < 2) return {};
  const auto time = [&](std::size_t k) { return n == 3 && middle ? 4. + 4. * double(k) : (2. * double(k) + 1) * 8 / double(n); };
  std::size_t k = 0;
  while (k + 2 < n && time(k + 1) <= sixteenths) ++k;
  return {k, k + 1, 4 + 8 * (sixteenths - time(k)) / (time(k + 1) - time(k))};
}

}  // namespace palladion::render::view3d
