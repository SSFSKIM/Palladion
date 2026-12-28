// Maps of a plane's places, (x, y, 1) to (x, y, 1) times a third number.
#pragma once
#include <array>
#include <cstddef>

namespace palladion::render::world2d {

using Nine = std::array<double, 9>;  // by rows
inline Nine product(const Nine& a, const Nine& b) {
  Nine out{};
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c)
      for (std::size_t k = 0; k < 3; ++k) out[3 * r + c] += a[3 * r + k] * b[3 * k + c];
  return out;
}
/// The inverse times the determinant: a polynomial in what is given.
inline Nine adjoint(const Nine& m) {
  const auto minor = [&](std::size_t a, std::size_t b, std::size_t c, std::size_t d) { return m[a] * m[d] - m[b] * m[c]; };
  return {minor(4, 5, 7, 8), -minor(1, 2, 7, 8), minor(1, 2, 4, 5), -minor(3, 5, 6, 8), minor(0, 2, 6, 8), -minor(0, 2, 3, 5), minor(3, 4, 6, 7), -minor(0, 1, 6, 7), minor(0, 1, 3, 4)};
}
inline double determinant(const Nine& m) { return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]); }
inline std::array<double, 3> through(const Nine& m, double x, double y, double z = 1) {
  return {m[0] * x + m[1] * y + m[2] * z, m[3] * x + m[4] * y + m[5] * z, m[6] * x + m[7] * y + m[8] * z};
}

}  // namespace palladion::render::world2d
