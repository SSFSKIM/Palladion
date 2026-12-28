#include <algorithm>
#include <cmath>
#include <limits>

#include "palladion/ir/light.h"
#include "palladion/render/view3d/sent_places.h"

namespace palladion::render::view3d {
namespace {

/// Of the step's light, or the mean of all of them.
ir::SentValue light_of(const ir::SentAround& s, std::uint32_t light) {
  const std::size_t steps = s.light.steps.size();
  if (!steps || light < steps) return s.light.at(light);
  std::vector<double> many(s.light.values.size());
  for (const std::uint16_t v : s.light.steps) many[v] += 1. / double(steps);
  ir::SentValue out{std::vector<ir::SentValue::Place>(s.places.size())};
  for (std::size_t k = 0; k < s.places.size(); ++k)
    for (std::size_t c = 0; c < 3; ++c)
      for (std::size_t x = 0; x < ir::SentValue::kNumbers; ++x) {
        double sum = 0;
        for (std::size_t v = 0; v < many.size(); ++v) sum += many[v] * s.light.values[v].at[k][c][x];
        out.at[k][c][x] = float(sum);
      }
  return out;
}

}  // namespace

SentPlaces SentPlaces::of(const scene::Scene3& scene, std::uint32_t light) {
  SentPlaces out;
  const ir::SentAround& s = scene.sent;
  const std::size_t n = s.places.size();
  if (!n) return out;
  out.at.resize(n), out.light.resize(n);
  const double step = ir::sent_step(s.reaches);  // they are whole numbers of it already, but where the origin is none
  for (std::size_t x = 0; x < 3; ++x) {
    std::vector<double> at(n), sorted, off(n);
    for (std::size_t i = 0; i < n; ++i) at[i] = std::nearbyint((scene.origin[x] + double(s.places[i][x])) / step) * step;
    const auto half = std::ptrdiff_t(n / 2);
    sorted = at;
    std::ranges::nth_element(sorted, sorted.begin() + half);
    const double middle = sorted[n / 2];
    for (std::size_t i = 0; i < n; ++i) out.at[i][x] = float(at[i] - middle), off[i] = std::fabs(at[i] - middle);
    std::ranges::nth_element(off, off.begin() + half);
    const float finer = float(1 / std::max({off[n / 2], double(s.reaches[0]) * 1e-3, 1e-6}));
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (std::size_t i = 0; i < n; ++i)
      for (const double side : {-1., 1.}) {
        const double y = std::asinh((double(out.at[i][x]) + side * ir::kSentFar * s.reaches[i]) * finer);
        lo = std::min(lo, y), hi = std::max(hi, y);
      }
    out.middle[x] = float(middle - scene.origin[x]);
    out.finer[x] = finer, out.first[x] = float(lo), out.knots[x] = float((kSentKnots - 1) / std::max(hi - lo, 1e-6));
  }
  const ir::SentValue value = light_of(s, light);
  for (std::size_t i = 0; i < n; ++i)
    for (const auto& colour : value.at[i])
      for (const float v : colour) out.most = std::max(out.most, std::fabs(v));
  const float over = out.most > 0 ? 1 / out.most : 0;
  for (std::size_t i = 0; i < n; ++i) {
    out.at[i][3] = 1 / (ir::kSentFar * ir::kSentFar * s.reaches[i] * s.reaches[i]);
    for (std::size_t c = 0; c < 3; ++c) {
      for (std::size_t x = 0; x < 4; ++x) out.light[i][4 * c + x] = value.at[i][c][x] * over;
      out.light[i][12 + c] = value.at[i][c][4] * over;
    }
  }
  std::vector<float> all;
  for (const auto* v : {&out.finer, &out.first, &out.knots}) all.insert(all.end(), v->begin(), v->end());
  for (const auto& a : out.at) all.insert(all.end(), a.begin(), a.end());
  for (const auto& l : out.light) all.insert(all.end(), l.begin(), l.end());
  const auto bytes = std::as_bytes(std::span(all));
  out.hash = ir::blake3({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
  return out;
}

}  // namespace palladion::render::view3d
