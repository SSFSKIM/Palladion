#include "worn.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "palladion/ir/shape_block.h"

namespace palladion::sim::cloth {
namespace {

using D3 = std::array<double, 3>;
constexpr float kInf = std::numeric_limits<float>::infinity();

D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

/// Which way the cloth faces at each of its points, by the areas about it.
std::vector<D3> normals(const std::vector<D3>& at, const std::vector<std::array<std::uint32_t, 3>>& faces) {
  std::vector<D3> out(at.size(), D3{});
  for (const auto& f : faces) {
    D3 a, b;
    for (std::size_t k = 0; k < 3; ++k) a[k] = at[f[1]][k] - at[f[0]][k], b[k] = at[f[2]][k] - at[f[0]][k];
    const D3 n = cross(a, b);
    for (const std::uint32_t v : f)
      for (std::size_t k = 0; k < 3; ++k) out[v][k] += n[k];
  }
  for (D3& n : out) {
    const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l > 0)
      for (double& x : n) x /= l;
  }
  return out;
}

float step_of(double wide, double most) {
  const float s = std::nextafter(float(wide / most), kInf);
  return s < 1e-37f ? 0 : s;
}

}  // namespace

Block worn_by(const ClothWorn& worn, const std::vector<std::array<std::uint32_t, 3>>& faces, const Block& sample) {
  ir::ShapeHead of;
  std::memcpy(&of, sample.bytes.data(), sizeof of);
  std::vector<D3> at(of.points), way(of.points), soon(of.points);
  constexpr double kSoon = 1e-4;  // seconds, by which it is seen how fast the cloth turns
  for (std::uint32_t v = 0; v < of.points; ++v) {
    const ir::ShapePoint p = ir::shape_point(of, sample.bytes.data(), v);
    for (std::size_t k = 0; k < 3; ++k) at[v][k] = p.place[k], way[v][k] = p.speed[k], soon[v][k] = at[v][k] + kSoon * way[v][k];
  }
  const std::vector<D3> n = normals(at, faces), then = normals(soon, faces);

  const std::uint32_t points = std::uint32_t(worn.among.size()), groups = (points + ir::kShapeGroup - 1) / ir::kShapeGroup;
  ir::ShapeHead h{};
  std::memcpy(h.magic, ir::kShapeMagic, sizeof h.magic);
  h.points = points, h.places = ir::PlaceForm::Groups, h.speeds = ir::SpeedForm::Groups;
  const auto next = [](std::uint64_t x) { return (x + 255) / 256 * 256; };
  h.groups_at = 256, h.places_at = next(h.groups_at + 32ull * groups), h.speeds_at = next(h.places_at + 6ull * points), h.bytes = h.speeds_at + 4ull * points;
  Block out;
  out.bytes.assign(h.bytes, 0);
  std::array<float, 3> low{kInf, kInf, kInf}, high{-kInf, -kInf, -kInf}, fast{};
  for (std::uint32_t g = 0; g < groups; ++g) {
    const std::uint32_t first = ir::kShapeGroup * g, count = std::min(points - first, ir::kShapeGroup);
    std::array<std::array<float, 3>, ir::kShapeGroup> p{}, s{};
    std::array<float, 3> lo{kInf, kInf, kInf}, hi{-kInf, -kInf, -kInf}, slow = lo, quick = hi;
    for (std::uint32_t i = 0; i < count; ++i) {
      const auto& a = worn.among[first + i];
      const auto& q = worn.shares[first + i];
      const double w[3] = {1. - double(q[0]) - double(q[1]), q[0], q[1]}, up = q[2];
      for (std::size_t k = 0; k < 3; ++k) {
        double x = 0, v = 0;
        for (std::size_t j = 0; j < 3; ++j) x += w[j] * (at[a[j]][k] + up * n[a[j]][k]), v += w[j] * (way[a[j]][k] + up * (then[a[j]][k] - n[a[j]][k]) / kSoon);
        p[i][k] = float(x), s[i][k] = float(v);
        lo[k] = std::min(lo[k], p[i][k]), hi[k] = std::max(hi[k], p[i][k]), slow[k] = std::min(slow[k], s[i][k]), quick[k] = std::max(quick[k], s[i][k]);
      }
    }
    ir::ShapeGroup group{};
    double wide = 0, off = 0;
    for (int k = 0; k < 3; ++k) {
      group.low[k] = lo[k], group.middle[k] = (slow[k] + quick[k]) / 2;
      wide = std::max(wide, double(hi[k]) - lo[k]), off = std::max({off, double(quick[k]) - group.middle[k], double(group.middle[k]) - slow[k]});
    }
    group.step = step_of(wide, 65535), group.speed_step = step_of(off, 1022);
    std::memcpy(out.bytes.data() + h.groups_at + sizeof group * g, &group, sizeof group);
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint16_t place[3];
      double r[3];
      for (int k = 0; k < 3; ++k) {
        place[k] = std::uint16_t(group.step > 0 ? std::min(std::rint((double(p[i][k]) - lo[k]) / group.step), 65535.) : 0.);
        r[k] = group.speed_step > 0 ? std::clamp((double(s[i][k]) - group.middle[k]) / group.speed_step, -1022., 1022.) : 0;
      }
      const std::uint32_t speed = std::uint32_t(int(std::rint(r[0])) + 1024) | std::uint32_t(int(std::rint(r[1])) + 1024) << 11 | std::uint32_t(int(std::rint(r[2] / 2)) + 512) << 22;
      std::memcpy(out.bytes.data() + h.places_at + 6ull * (first + i), place, 6), std::memcpy(out.bytes.data() + h.speeds_at + 4ull * (first + i), &speed, 4);
      const ir::ShapePoint is = ir::shape_point(h, out.bytes.data(), first + i);
      for (std::size_t k = 0; k < 3; ++k) low[k] = std::min(low[k], is.place[k]), high[k] = std::max(high[k], is.place[k]), fast[k] = std::max(fast[k], std::abs(is.speed[k]));
    }
  }
  for (int k = 0; k < 3; ++k) h.low[k] = low[std::size_t(k)], h.high[k] = high[std::size_t(k)];
  std::memcpy(out.bytes.data(), &h, sizeof h);
  out.low = low, out.high = high, out.fastest = fast;
  return out;
}

}  // namespace palladion::sim::cloth
