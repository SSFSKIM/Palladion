#include "shapes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace palladion::sim::gas {

Shapes shapes_of(std::span<const GasShape> shapes, const std::string& of) {
  Shapes out;
  for (const GasShape& s : shapes) {
    Shape r{};
    r.kind = std::uint32_t(s.kind), r.open = s.open, r.size = s.size;
    Distances d;
    std::array<V3, 2> box{};
    switch (s.kind) {
      case GasShape::Kind::Ball: box[1] = {s.size[0], s.size[0], s.size[0]}; break;
      case GasShape::Kind::Disc: box[1] = {s.size[0], s.size[0], s.size[1]}; break;
      case GasShape::Kind::Box: box[1] = s.size; break;
      case GasShape::Kind::Mesh: {
        d = distances_of(s.points, s.faces, s.open, s.cell);
        r.cell = d.cell, r.low = d.low, std::ranges::copy(d.across, r.across);
        r.coarse = std::uint32_t(out.flat.size()), out.flat.insert(out.flat.end(), d.coarse.begin(), d.coarse.end());
        r.table = std::uint32_t(out.flat.size());
        for (const std::uint32_t k : d.table) out.flat.push_back(std::bit_cast<float>(k));
        r.fine = std::uint32_t(out.flat.size()), out.flat.insert(out.flat.end(), d.fine.begin(), d.fine.end());
        box = {V3{s.points[0]}, V3{s.points[0]}};
        for (const auto& p : s.points)
          for (std::size_t a = 0; a < 3; ++a) box[0][a] = std::min(box[0][a], p[a]), box[1][a] = std::max(box[1][a], p[a]);
        break;
      }
    }
    if (s.kind != GasShape::Kind::Mesh)
      for (std::size_t a = 0; a < 3; ++a) {
        if (!(box[1][a] > 0)) throw std::runtime_error("a thing " + of + " has no size");
        box[0][a] = -box[1][a];
      }
    out.shapes.push_back(r), out.grids.push_back(std::move(d)), out.boxes.push_back(box);
  }
  return out;
}

D3 rows(const std::array<double, 12>& r, const D3& x) {
  D3 out;
  for (std::size_t a = 0; a < 3; ++a) out[a] = r[4 * a] * x[0] + r[4 * a + 1] * x[1] + r[4 * a + 2] * x[2] + r[4 * a + 3];
  return out;
}
Where where(const GasPose& p, double t, double step) {
  Where w;
  const double u = 1 - t, a0 = (1 + 2 * t) * u * u, b0 = t * u * u * step, a1 = t * t * (3 - 2 * t), b1 = -t * t * u * step;
  const double c = 6 * t * u / step, d0 = u * (1 - 3 * t), d1 = t * (3 * t - 2);
  std::array<double, 12> change;
  for (std::size_t i = 0; i < 12; ++i) {
    w.to[i] = a0 * p.at0[i] + b0 * p.rate0[i] + a1 * p.at1[i] + b1 * p.rate1[i];
    change[i] = c * (double(p.at1[i]) - p.at0[i]) + d0 * p.rate0[i] + d1 * p.rate1[i];
  }
  const auto m = [&](std::size_t i, std::size_t j) { return w.to[4 * i + j]; };
  const auto minor = [&](std::size_t i, std::size_t j) {
    const std::size_t a = (i + 1) % 3, b = (i + 2) % 3, e = (j + 1) % 3, f = (j + 2) % 3;
    return m(a, e) * m(b, f) - m(a, f) * m(b, e);
  };
  const double det = m(0, 0) * minor(0, 0) + m(0, 1) * minor(0, 1) + m(0, 2) * minor(0, 2);
  w.scale = std::cbrt(std::abs(det));
  if (!(w.scale > 1e-9)) {
    w.scale = 0;
    return w;
  }
  for (std::size_t i = 0; i < 3; ++i) {
    double shift = 0;
    for (std::size_t j = 0; j < 3; ++j) w.own[4 * i + j] = minor(j, i) / det, shift += w.own[4 * i + j] * m(j, 3);
    w.own[4 * i + 3] = -shift;
  }
  for (std::size_t i = 0; i < 3; ++i)
    for (std::size_t j = 0; j < 4; ++j) {
      double s = j == 3 ? change[4 * i + 3] : 0;
      for (std::size_t k = 0; k < 3; ++k) s += change[4 * i + k] * w.own[4 * k + j];
      w.rate[4 * i + j] = s;
    }
  return w;
}
double far_from(const Shapes& f, std::uint32_t k, const Where& w, const D3& x, bool exact) {
  const D3 y = rows(w.own, x);
  const Shape& s = f.shapes[k];
  const auto length = [](double a, double b, double c) { return std::sqrt(a * a + b * b + c * c); };
  if (s.kind == 0) return (length(y[0], y[1], y[2]) - s.size[0]) * w.scale;
  if (s.kind != 3) {
    const D3 q = s.kind == 1 ? D3{std::hypot(y[0], y[1]) - s.size[0], std::abs(y[2]) - s.size[1], -1e9} : D3{std::abs(y[0]) - s.size[0], std::abs(y[1]) - s.size[1], std::abs(y[2]) - s.size[2]};
    return (length(std::max(q[0], 0.), std::max(q[1], 0.), std::max(q[2], 0.)) + std::min(std::max({q[0], q[1], q[2]}), 0.)) * w.scale;
  }
  // Between the corners of the pieces: two corners along each axis, none further off than the piece is long.
  const Distances& d = f.grids[k];
  D3 out{}, h{};
  std::array<std::uint32_t, 3> b{};
  for (std::size_t a = 0; a < 3; ++a) {
    const double q = (y[a] - d.low[a]) / (8 * d.cell);
    h[a] = std::clamp(q, 0., double(d.across[a])), out[a] = (q - h[a]) * 8 * d.cell;
    b[a] = std::min(std::uint32_t(h[a]), d.across[a] - 1), h[a] -= b[a];
  }
  const std::uint32_t fine = exact ? d.table[b[0] + std::size_t(d.across[0]) * (b[1] + std::size_t(d.across[1]) * b[2])] : ~0u;
  std::array<std::size_t, 3> c{b[0], b[1], b[2]}, wide{d.across[0] + 1u, d.across[1] + 1u, d.across[2] + 1u};
  const float* from = d.coarse.data();
  if (fine != ~0u) {
    from = d.fine.data() + std::size_t(729) * fine, wide = {9, 9, 9};
    for (std::size_t a = 0; a < 3; ++a) c[a] = std::min<std::size_t>(std::size_t(h[a] * 8), 7), h[a] = h[a] * 8 - double(c[a]);
  }
  double v = 0;
  for (std::uint32_t i = 0; i < 8; ++i) {
    const std::uint32_t o[3] = {i & 1, i >> 1 & 1, i >> 2 & 1};
    double share = 1;
    for (std::size_t a = 0; a < 3; ++a) share *= o[a] ? h[a] : 1 - h[a];
    v += share * from[(c[0] + o[0]) + wide[0] * ((c[1] + o[1]) + wide[1] * (c[2] + o[2]))];
  }
  return (v + length(out[0], out[1], out[2])) * w.scale;
}

}  // namespace palladion::sim::gas
