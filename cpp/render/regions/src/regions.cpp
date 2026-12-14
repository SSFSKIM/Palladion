#include "palladion/render/regions/regions.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace palladion::render::regions {

std::optional<Rect> project(std::span<const Box> boxes, const scene::Mat4& clip, U width, U height) {
  using F = std::numeric_limits<float>;
  if (boxes.empty()) return std::nullopt;
  for (float c : clip)
    if (!std::isfinite(c) || std::fpclassify(c) == FP_SUBNORMAL) return std::nullopt;

  // Bound the vertex shader's four-term dot products, including possible contraction.
  // Eight epsilons dominate three adds and four products; include flush-to-zero of inputs
  // and intermediate values. Extremely large coordinates fall back rather than risk overflow.
  const double inf = std::numeric_limits<double>::infinity();
  double left = inf, right = -inf, bottom = inf, top = -inf;
  for (const Box& b : boxes) {
    for (int j = 0; j < 3; ++j) {
      if (!std::isfinite(b.lo[j]) || !std::isfinite(b.hi[j]) || b.lo[j] > b.hi[j]) return std::nullopt;
    }
    double lo[4], hi[4];
    for (int r = 0; r < 4; ++r) {
      lo[r] = hi[r] = clip[12 + r];
      double scale = std::abs(lo[r]);
      for (int j = 0; j < 3; ++j) {
        const double m = clip[4 * j + r];
        const double a = m * (std::fpclassify(b.lo[j]) == FP_SUBNORMAL ? std::min(0.f, b.lo[j]) : b.lo[j]);
        const double z = m * (std::fpclassify(b.hi[j]) == FP_SUBNORMAL ? std::max(0.f, b.hi[j]) : b.hi[j]);
        lo[r] += std::min(a, z);
        hi[r] += std::max(a, z);
        scale += std::max(std::abs(a), std::abs(z));
      }
      if (!(scale < F::max() / 2)) return std::nullopt;
      const double error = 8 * (scale * F::epsilon() + F::min());
      lo[r] -= error;
      hi[r] += error;
    }
    if (!(lo[3] > F::min())) return std::nullopt;
    for (double w : {lo[3], hi[3]}) {
      left = std::min(left, lo[0] / w);
      right = std::max(right, hi[0] / w);
      bottom = std::min(bottom, lo[1] / w);
      top = std::max(top, hi[1] / w);
    }
  }
  if (left > 1 || right < -1 || bottom > 1 || top < -1) return Rect{};
  // The enclosing rectangle (not the union of the bins) covers triangles spanning boxes.
  // Pad for sample positions, raster snap and viewport math at the tested native extents.
  auto edge = [](double ndc, U n, bool end) {
    const double v = (.5 + .5 * ndc) * n;
    const double pad = 2 + 8 * F::epsilon() * n;
    return U(std::clamp(end ? std::ceil(v + pad) : std::floor(v - pad), 0., double(n)));
  };
  return Rect{edge(left, width, false), edge(-top, height, false),
              edge(right, width, true), edge(-bottom, height, true)};
}

Changes changes(const scene::FrameDescription& f, const schema::PresetSettingsT& settings, const Footprint& bounds,
                std::optional<std::span<const Rect>> overlay) {
  const Region full{{0, 0, settings.output_width, settings.output_height}};
  auto fallback = [&] { return Changes{full, full}; };
  Changes out;
  if (!f.view || f.view->steps.size() != 1) return fallback();
  if (f.scene3) {
    for (const auto& c : f.scene3->cards) if (c.plane.size() != 1) return fallback();
    for (std::size_t i = 0; i < f.scene3->draws.size(); ++i) {
      const auto& d = f.scene3->draws[i];
      if (d.kind == scene::Draw3::Kind::Kernel && d.kernel.params.size() > d.kernel.leaf_count) return fallback();
      if (d.model.size() == 1) continue;
      if (d.kind != scene::Draw3::Kind::Mesh || !bounds || d.model.size() != settings.shutter_steps) return fallback();
      for (U k = 0; k < settings.shutter_steps; ++k) {
        auto r = bounds(i, k);
        if (!r) return fallback();
        if (!r->empty()) out.backdrop.push_back(*r);
      }
    }
  }
  out.composite = out.backdrop;
  if (f.overlay.size() > 1) {
    if (!overlay) out.composite = full;
    else out.composite.insert(out.composite.end(), overlay->begin(), overlay->end());
  }
  return out;
}

Region lower(std::span<const Rect> source, U width, U height, U y0, U y1, U ax, U ay, U reach) {
  if (!ax || !ay || y0 > y1 || y1 > height) throw std::invalid_argument("invalid grid or band");
  auto low = [reach](U i, U a) { return (i > reach ? i - reach : 0u) / a * a; };
  auto high = [reach](U i, U a, U n) {
    return U(std::min<std::uint64_t>(n, (std::uint64_t(i) + reach + a - 1) / a * a));
  };
  Region spans;
  std::vector<U> rows;
  for (auto r : source) {
    if (r.empty() || r.x0 >= width || r.y0 >= height) continue;
    Rect s{low(r.x0, ax), std::max(y0, low(r.y0, ay)), high(r.x1, ax, width), std::min(y1, high(r.y1, ay, height))};
    if (s.empty()) continue;
    spans.push_back(s);
    rows.push_back(s.y0);
    rows.push_back(s.y1);
  }
  std::sort(rows.begin(), rows.end());
  rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
  std::sort(spans.begin(), spans.end(), [](Rect a, Rect b) { return a.x0 < b.x0; });
  Region out;
  for (std::size_t j = 1; j < rows.size(); ++j) {
    const U a = rows[j - 1], b = rows[j];
    for (Rect r : spans) {
      if (r.y0 >= b || r.y1 <= a) continue;
      if (!out.empty() && out.back().y0 == a && r.x0 <= out.back().x1)
        out.back().x1 = std::max(r.x1, out.back().x1);
      else out.push_back({r.x0, a, r.x1, b});
    }
  }
  return out;
}

}  // namespace palladion::render::regions
