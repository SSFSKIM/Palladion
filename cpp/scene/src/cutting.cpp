#include "palladion/scene/cutting.h"

#include <algorithm>
#include <cmath>

namespace palladion::scene {
namespace {
using V = std::array<double, 3>;
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V column(const Pose& p, std::size_t c) { return {double(p.turn[4 * c]), double(p.turn[4 * c + 1]), double(p.turn[4 * c + 2])}; }
}  // namespace

CutterPlace cutter_place(const Pose& p) {
  CutterPlace o;
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t r = 0; r < 3; ++r) o[3 * c + r] = p.turn[4 * c + r];
  std::copy_n(p.at.begin(), 3, o.begin() + 9);
  return o;
}

std::optional<CutterPlace> into_cutter(const Cutter& cutter, const Draw3& draw, std::size_t step) {
  if (cutter.place.empty() || draw.model.empty()) return std::nullopt;
  const Pose &of = step_of(cutter.place, step), &body = step_of(draw.model, step);
  const V x = column(of, 0), y = column(of, 1), z = column(of, 2);
  const V rows[3] = {cross(y, z), cross(z, x), cross(x, y)};
  const double volume = dot(rows[0], x), size = std::sqrt(dot(x, x) * dot(y, y) * dot(z, z));
  if (!(std::abs(volume) > 1e-9 * size) || !std::isfinite(volume)) return std::nullopt;  // flattened: it takes nothing
  CutterPlace o;
  const auto through = [&](const V& v, double* to) {
    for (std::size_t r = 0; r < 3; ++r) to[r] = dot(rows[r], v) / volume;
  };
  for (std::size_t c = 0; c < 3; ++c) through(column(body, c), &o[3 * c]);
  through({body.at[0] - of.at[0], body.at[1] - of.at[1], body.at[2] - of.at[2]}, &o[9]);
  return std::ranges::all_of(o, [](double v) { return std::isfinite(v); }) ? std::optional(o) : std::nullopt;
}

bool cutters_slide(const FrameDescription& d) {
  if (!d.scene3) return false;
  const auto same = [](const CutterPlace& a, const CutterPlace& b) {
    double size = 0, off = 0, away = 0;
    for (std::size_t k = 0; k < 9; ++k) size = std::max(size, std::abs(a[k])), off = std::max(off, std::abs(a[k] - b[k]));
    double gone = 0;
    for (std::size_t k = 9; k < 12; ++k) away = std::max(away, std::abs(a[k])), gone = std::max(gone, std::abs(a[k] - b[k]));
    return off <= 1e-5 * size && gone <= 1e-5 * std::max(size, away);  // more than binary32 matrices are off by
  };
  for (const Scene3::Placed& p : d.scene3->runs) {
    if (!p.run->cut) continue;
    for (const Draw3& w : p.run->draws) {
      if (!w.cut_by.empty() && w.kind == Draw3::Kind::Kernel && w.kernel.params.size() > w.kernel.leaf_count) return true;
      for (const std::uint32_t c : w.cut_by) {
        const Cutter& cutter = d.scene3->cutters.at(c);
        const std::size_t steps = std::max(cutter.place.size(), w.model.size());
        const auto first = into_cutter(cutter, w, 0);
        for (std::size_t k = 1; k < steps; ++k) {
          const auto now = into_cutter(cutter, w, k);
          if (now.has_value() != first.has_value() || (now && !same(*first, *now))) return true;
        }
      }
    }
  }
  return false;
}

}  // namespace palladion::scene
