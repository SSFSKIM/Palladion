#include "palladion/scene/cutting.h"

#include <algorithm>
#include <cmath>

namespace palladion::scene {
namespace {
using V = std::array<double, 3>;
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
}  // namespace

CutterPlace cutter_place(const Pose& p) {
  CutterPlace o;
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t r = 0; r < 3; ++r) o[3 * c + r] = p.turn[4 * c + r];
  std::copy_n(p.at.begin(), 3, o.begin() + 9);
  return o;
}

namespace {
bool exact(const Cutter& cutter, const Draw3& draw) { return !cutter.exact.empty() && !draw.exact.empty(); }
V column(const CutterPlace& p, std::size_t c) { return {p[3 * c], p[3 * c + 1], p[3 * c + 2]}; }
std::optional<CutterPlace> into(const CutterPlace& of, const CutterPlace& body) {
  const V x = column(of, 0), y = column(of, 1), z = column(of, 2), at = column(of, 3), from = column(body, 3);
  const V rows[3] = {cross(y, z), cross(z, x), cross(x, y)};
  const double volume = dot(rows[0], x), size = std::sqrt(dot(x, x) * dot(y, y) * dot(z, z));
  if (!(std::abs(volume) > 1e-9 * size) || !std::isfinite(volume)) return std::nullopt;  // flattened: it takes nothing
  CutterPlace o;
  const auto through = [&](const V& v, double* to) {
    for (std::size_t r = 0; r < 3; ++r) to[r] = dot(rows[r], v) / volume;
  };
  for (std::size_t c = 0; c < 3; ++c) through(column(body, c), &o[3 * c]);
  through({from[0] - at[0], from[1] - at[1], from[2] - at[2]}, &o[9]);
  return std::ranges::all_of(o, [](double v) { return std::isfinite(v); }) ? std::optional(o) : std::nullopt;
}
}  // namespace

std::optional<CutterPlace> into_cutter(const Cutter& cutter, const Draw3& draw, std::size_t step) {
  if (cutter.place.empty() || draw.model.empty()) return std::nullopt;
  if (exact(cutter, draw)) return into(step_of(cutter.exact, step), step_of(draw.exact, step));
  return into(cutter_place(step_of(cutter.place, step)), cutter_place(step_of(draw.model, step)));
}

bool slides(const Cutter& cutter, const Draw3& draw, std::size_t steps) {
  const auto first = into_cutter(cutter, draw, 0);
  // More than such matrices are off by: of binary32, or worked out through a tree in binary64.
  const double loose = exact(cutter, draw) ? 1e-9 : 1e-5;
  for (std::size_t k = 1; k < steps; ++k) {
    const auto now = into_cutter(cutter, draw, k);
    if (now.has_value() != first.has_value()) return true;
    if (!now) continue;
    double size = 0, off = 0, away = 0, gone = 0;
    for (std::size_t n = 0; n < 9; ++n) size = std::max(size, std::abs((*first)[n])), off = std::max(off, std::abs((*first)[n] - (*now)[n]));
    for (std::size_t n = 9; n < 12; ++n) away = std::max(away, std::abs((*first)[n])), gone = std::max(gone, std::abs((*first)[n] - (*now)[n]));
    if (off > loose * size || gone > loose * std::max(size, away)) return true;
  }
  return false;
}

static bool cut_moves(const Scene3& s, const Draw3& w) {
  if (!w.cut_by.empty() && w.kind == Draw3::Kind::Kernel && w.kernel.params.size() > w.kernel.leaf_count) return true;
  return std::ranges::any_of(w.cut_by, [&](std::uint32_t c) {
    const Cutter& cutter = s.cutters.at(c);
    return slides(cutter, w, std::max(cutter.place.size(), w.model.size()));
  });
}

bool cutters_slide(const FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->runs, [&](const Scene3::Placed& p) {
    return p.run->cut && std::ranges::any_of(p.run->draws, [&](const Draw3& w) { return cut_moves(*d.scene3, w); });
  });
}

std::vector<std::uint32_t> cut_in_motion(const FrameDescription& d) {
  std::vector<std::uint32_t> out;
  if (!d.scene3) return out;
  for (const Scene3::Placed& p : d.scene3->runs) {
    if (!p.run->cut) continue;
    for (const Draw3& w : p.run->draws)
      if (cut_moves(*d.scene3, w)) out.push_back(w.entity);
  }
  return out;
}

}  // namespace palladion::scene
