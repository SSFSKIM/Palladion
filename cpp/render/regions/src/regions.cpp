#include "palladion/render/regions/regions.h"

#include <algorithm>
#include <array>
#include <bit>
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

namespace {

// A box's corners in pixels at one pose. No float vertex the shader computes for a point of the box
// is farther than `pad` from their hull: that is project()'s error, sample, snap and viewport
// allowance. w is positive over the box, so the silhouette's edges are all projected box edges.
struct Silhouette {
  std::array<double, 8> x, y;
  double pad;
};

bool silhouette(const Box& b, const scene::Mat4& clip, double width, double height, Silhouette& s) {
  using F = std::numeric_limits<float>;
  bool refused = false;
  for (float c : clip) {  // not finite, or subnormal
    const auto bits = std::bit_cast<std::uint32_t>(c) & 0x7fffffffu;
    refused |= bits >= 0x7f800000u || (bits != 0 && bits < 0x00800000u);
  }
  if (refused) return false;
  std::array<double, 8> c[4];
  double error[4];
  for (int q = 0; q < 4; ++q) {  // z too: a depth the shader overflows is refused, not placed
    const double t = clip[12 + q];
    double lo[3], hi[3], scale = std::abs(t), flush = 0;
    for (int j = 0; j < 3; ++j) {
      const double m = clip[4 * j + q];
      lo[j] = m * b.lo[j];
      hi[j] = m * b.hi[j];
      scale += std::max(std::abs(lo[j]), std::abs(hi[j]));
      flush += std::abs(m) * F::min();
    }
    if (!(scale < F::max() / 2)) return false;
    error[q] = 8 * (scale * F::epsilon() + F::min()) + flush;
    for (int i = 0; i < 8; ++i) c[q][i] = t + (i & 1 ? hi : lo)[0] + (i & 2 ? hi : lo)[1] + (i & 4 ? hi : lo)[2];
  }
  const double w = *std::ranges::min_element(c[3]) - error[3];
  if (!(w > F::min())) return false;
  double ndc = 0;
  for (int i = 0; i < 8; ++i) {
    s.x[i] = c[0][i] / c[3][i];
    s.y[i] = c[1][i] / c[3][i];
    ndc = std::max({ndc, std::abs(s.x[i]), std::abs(s.y[i])});
  }
  // (x + e) / (w + f) lies within (e + |x / w| f) / (w - f) of x / w.
  const double n = std::max(width, height);
  s.pad = 2 + 8 * F::epsilon() * n + .5 * n * (std::max(error[0], error[1]) + ndc * error[3]) / w;
  for (int i = 0; i < 8; ++i) {
    s.x[i] = (.5 + .5 * s.x[i]) * width;
    s.y[i] = (.5 - .5 * s.y[i]) * height;
  }
  return true;
}

// Clamped to [0, n], rounded down or up. No libm call: this is the inner loop of every frame.
U down(double v, double n) { return U(std::min(std::max(v, 0.), n)); }
U up(double v, double n) {
  const double c = std::min(std::max(v, 0.), n);
  const U u = U(c);
  return u + (double(u) < c);
}

void append_spans(const Silhouette& s, double pad, U width, U height, U rows, Region& out) {
  const auto [left, right] = std::ranges::minmax(s.x);
  const auto [above, below] = std::ranges::minmax(s.y);
  const Rect r{down(left - pad, width), down(above - pad, height), up(right + pad, width), up(below + pad, height)};
  if (r.empty()) return;
  const U first = r.y0 / rows, count = (r.y1 - 1) / rows + 1 - first;
  auto bottom = [&](U band) { return U(std::min<std::uint64_t>(height, (std::uint64_t(band) + 1) * rows)); };
  // Two bands or columns: nothing to follow. Beyond 1e9 pixels interpolating along an edge in
  // double is no longer far below a pixel. (Neither comparison holds for a NaN.)
  if (count <= 2 || r.x1 - r.x0 <= 2 * rows || !(right - left < 1e9 && below - above < 1e9)) {
    out.push_back({r.x0, first * rows, r.x1, bottom(first + count - 1)});
    return;
  }
  const std::size_t base = out.size();
  out.resize(base + count, Rect{UINT32_MAX, 0, 0, 0});
  Rect* const bands = out.data() + base;
  for (int i = 0; i < 8; ++i) for (int j : {1, 2, 4}) {
    if (i & j) continue;
    double ax = s.x[i], ay = s.y[i], bx = s.x[i | j], by = s.y[i | j];
    if (ay > by) std::swap(ax, bx), std::swap(ay, by);
    if (by + pad < r.y0 || ay - pad > r.y1) continue;
    const double slope = by > ay ? (bx - ax) / (by - ay) : 0;
    const U from = down((ay - pad) / rows - first, count - 1), to = down((by + pad) / rows - first, count - 1);
    for (U band = from; band <= to; ++band) {
      // The edge within the band grown by pad; its ends are the edge's own where it stops inside.
      const double y0 = double(first + band) * rows - pad, y1 = double(first + band + 1) * rows + pad;
      const double p = ay < y0 ? ax + slope * (y0 - ay) : ax, q = by > y1 ? ax + slope * (y1 - ay) : bx;
      bands[band].x0 = std::min(bands[band].x0, down(std::min(p, q) - pad, width));
      bands[band].x1 = std::max(bands[band].x1, up(std::max(p, q) + pad, width));
    }
  }
  std::size_t end = base;
  for (U band = 0; band < count; ++band) {
    const Rect e{bands[band].x0, (first + band) * rows, bands[band].x1, bottom(first + band)};
    if (e.empty()) continue;
    if (end > base && out[end - 1].y1 == e.y0 && out[end - 1].x0 == e.x0 && out[end - 1].x1 == e.x1) out[end - 1].y1 = e.y1;
    else out[end++] = e;
  }
  out.resize(end);
}

}  // namespace

bool project_spans(const Box& box, std::span<const scene::Mat4> clips, U width, U height, U rows, Region& out) {
  if (!rows) throw std::invalid_argument("invalid row band");
  for (int j = 0; j < 3; ++j)
    if (!std::isfinite(box.lo[j]) || !std::isfinite(box.hi[j]) || box.lo[j] > box.hi[j]) return false;
  const std::size_t base = out.size();
  // If no corner is farther than d from its place in one pose, that pose's hull grown by d holds
  // the other pose's hull. Group poses while that costs less than a band; a fast draw keeps the
  // gaps between its poses.
  Silhouette group, next;
  double pad = -1;
  for (const auto& clip : clips) {
    if (!silhouette(box, clip, width, height, next)) {
      out.resize(base);
      return false;
    }
    if (pad >= 0) {
      double d = 0;
      for (int i = 0; i < 8; ++i) d = std::max({d, std::abs(next.x[i] - group.x[i]), std::abs(next.y[i] - group.y[i])});
      if (d <= rows) {
        pad = std::max(pad, next.pad + d);
        continue;
      }
      append_spans(group, pad, width, height, rows, out);
    }
    group = next;
    pad = next.pad;
  }
  if (pad >= 0) append_spans(group, pad, width, height, rows, out);
  return true;
}

bool visit_backdrop(const scene::FrameDescription& f, const schema::PresetSettingsT& settings, const Footprint& bounds,
                    const std::function<bool(std::span<const Rect>)>& take) {
  auto held = [](const auto& poses) { return poses.size() == 1; };
  auto posed = [&](const auto& poses) { return held(poses) || poses.size() == settings.shutter_steps; };
  if (!f.view || !posed(f.view->steps)) return false;
  if (!f.scene3) return true;
  const auto& s = *f.scene3;
  if (!s.sky.steps.empty() || !s.fill.steps.empty() || !s.sent.light.steps.empty() || std::ranges::any_of(s.lamps, [](const auto& l) { return !l.value.steps.empty(); }))
    return false;  // light that changes changes what it falls on, wherever that is
  if (!s.densities.empty()) return false;  // what the air shows anywhere follows from every thing's depth there
  if (!s.lines.empty()) return false;      // where they are is known on the GPU alone
  const bool camera = !held(f.view->steps);
  if (s.picture && (!s.picture->value.steps.empty() || (camera && s.picture->seen))) return false;  // it lies behind everything
  const auto& cards = f.scene3->cards;
  // What a surface shows may be another at each step though it stands still: its shader's numbers change, or a cut goes through it.
  const auto paints = [](const scene::Draw3& d) { return (d.shader && d.shader->moments() > 1) || (d.cut_shader && d.cut_shader->moments() > 1); };
  const auto cut = [&](const scene::Draw3& d) { return std::ranges::any_of(d.cut_by, [&](std::uint32_t c) { return s.cutters.at(c).place.size() > 1; }); };
  const auto same = [&](const scene::Draw3& d) { return !camera && held(d.model) && !paints(d); };
  // Refusals first: they cost nothing, projection does.
  bool moves = false;
  for (const auto& placed : s.runs) {
    if (!camera && placed.run->steps == 1 && !placed.run->cut) continue;  // all of it holds still
    for (const auto& d : placed.run->draws) {
      if (scene::shape_changes(d) || cut(d)) return false;
      if (d.copied && (!same(d) || scene::rows_move(d))) return false;  // where they stand is known on the GPU alone
      if (same(d)) continue;
      if (d.kind != scene::Draw3::Kind::Mesh || !posed(d.model)) return false;
      moves = true;
    }
  }
  for (const auto& c : cards) {
    if (!posed(c.plane)) return false;
    moves |= camera || !held(c.plane);
  }
  if (moves && !bounds) return false;
  if (!moves) return true;
  Region spans;
  const auto sweep = [&](std::size_t i) {
    spans.clear();
    return bounds(i, spans) && take(spans);
  };
  for (const auto& placed : s.runs) {
    if (!camera && placed.run->steps == 1) continue;
    for (std::size_t k = 0; k < placed.run->draws.size(); ++k)
      if (!same(placed.run->draws[k]) && !sweep(placed.first + k)) return false;
  }
  for (std::size_t c = 0; c < cards.size(); ++c)
    if ((camera || !held(cards[c].plane)) && !sweep(s.draw_count + c)) return false;
  return true;
}

Changes changes(const scene::FrameDescription& f, const schema::PresetSettingsT& settings, const Footprint& bounds,
                std::optional<std::span<const Rect>> overlay) {
  const Region full{{0, 0, settings.output_width, settings.output_height}};
  Changes out;
  if (!visit_backdrop(f, settings, bounds, [&](std::span<const Rect> spans) {
        out.backdrop.insert(out.backdrop.end(), spans.begin(), spans.end());
        return true;
      }))
    return {full, full};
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
