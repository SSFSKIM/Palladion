#include "palladion/pywire/normals.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace palladion::pywire {

NormalsFound unit_normals(std::span<double> normals, std::span<const double> positions, std::span<const std::uint32_t> triangles) {
  const std::size_t vertices = normals.size() / 3;
  if (normals.size() % 3 != 0 || positions.size() != normals.size() || triangles.size() % 3 != 0)
    throw std::invalid_argument("unit_normals takes rows of three, a normal for each position");
  for (double* n = normals.data(); n != normals.data() + normals.size(); n += 3) {
    // Scaled first, so that no square overflows or vanishes.
    const double top = std::max({std::abs(n[0]), std::abs(n[1]), std::abs(n[2])});
    if (!(top > 0)) {
      n[0] = n[1] = n[2] = 0;
      continue;
    }
    for (int k = 0; k < 3; ++k) n[k] /= top;
    const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (int k = 0; k < 3; ++k) n[k] /= length;
  }
  NormalsFound found;
  for (std::size_t t = 0; t < triangles.size(); t += 3) {
    const std::uint32_t* const v = triangles.data() + t;
    if (std::max({v[0], v[1], v[2]}) >= vertices) throw std::invalid_argument("unit_normals was given a triangle of a vertex past the last");
    const double *a = &positions[3 * std::size_t(v[0])], *b = &positions[3 * std::size_t(v[1])], *c = &positions[3 * std::size_t(v[2])];
    const double p[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, q[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const double face[3] = {p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]};
    if (!(face[0] != 0 || face[1] != 0 || face[2] != 0)) continue;  // without area it lights nothing
    double agree = 0;
    for (int k = 0; k < 3; ++k) {
      const double *l = &normals[3 * std::size_t(v[0])], *m = &normals[3 * std::size_t(v[1])], *n = &normals[3 * std::size_t(v[2])];
      agree += face[k] * (l[k] + m[k] + n[k]);
      const double* const own = &normals[3 * std::size_t(v[k])];
      if (own[0] == 0 && own[1] == 0 && own[2] == 0) found.zero = std::min(found.zero, std::size_t(v[k]));  // kNone is the largest
    }
    found.agree += agree;
    found.whole += std::abs(agree);
  }
  return found;
}

}  // namespace palladion::pywire
