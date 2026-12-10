// C3 V7's regions that follow a value (python/palladion/plot/regions.py), drawn through the
// Tier-0 CPU mirror: such a region is a closed ExprPath the engine does not clip, and it
// must draw, inside the frame, the pixels of the same polygon built constant and clipped to
// the plot's box at build (graphing.clip_to_box, Sutherland-Hodgman). Both are built here
// from the same doubles: an area under k f(x) on default Axes, the edge at n + 1 fixed
// fractions of a fixed interval, k a run-time input read at 1.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

constexpr int kW = 1920, kH = 1080;
constexpr double kFrameW = 8.0 * 16 / 9, kFrameH = 8.0;
constexpr double kUnitX = 12.0 / 14, kUnitY = 0.75;  // default Axes: x on [-7, 7] over 12, y on [-4, 4] over 6
constexpr double kBoxX = 128 * kFrameW, kBoxY = 128 * kFrameH;  // the plot clip's box (graphing._BOX_FRAMES)
constexpr double kStroke = 0.04;                                  // Manim's width 4

enum class Paint { Both, Fill, Stroke };

struct Area {
  std::vector<double> x;  // the vertices' x, the axis below a, the edge, the axis below b
  std::function<E(Builder&, E k, double x)> f;
  std::function<double(double x)> f1;  // f at k = 1
  std::vector<bool> on_axis;
};

/// The area under k f on [a, b] as get_area builds a moving one: n + 1 edge vertices at
/// a + (i/n)(b - a), closed along the axis.
Area area(double a, double b, int n, std::function<E(Builder&, E, double)> f, std::function<double(double)> f1) {
  Area r{{a}, std::move(f), std::move(f1), {true}};
  for (int i = 0; i <= n; ++i) {
    r.x.push_back(i == n ? b : a + (double(i) / n) * (b - a));
    r.on_axis.push_back(false);
  }
  r.x.push_back(b);
  r.on_axis.push_back(true);
  return r;
}

void style(Package& s, std::uint32_t node, Paint paint) {
  s.base(node, P::FillOpacity, constant({paint == Paint::Stroke ? 0.0 : 0.3}));
  s.base(node, P::StrokeOpacity, constant({0.3}));
  s.base(node, P::StrokeWidth, constant({paint == Paint::Fill ? 0.0 : kStroke}));
}

std::vector<float> alpha(Package& s) {
  auto b = build(s);
  if (!b) return {};
  ir::Diagnostics d;
  const double k = 1.0;
  auto e = SceneEvaluator::create(*b->container, d, std::span<const double>(&k, s.pkg->runtime_inputs.size()));
  EXPECT_TRUE(e) << messages(d);
  if (!e) return {};
  const auto bytes = snapshot_of(*e, 0);
  std::map<std::string, std::span<const std::uint8_t>> by_hash;
  for (std::size_t i = 0; i < b->container->resources.size(); ++i)
    by_hash[b->container->resources[i].hash.hex()] = b->container->resource(i);
  render::tier0::OverlayLists lists;
  render::tier0::overlay_lists(
      root(bytes), kW, kH,
      [&](const S::Hash256& h) {
        ir::Hash x;
        std::copy(h.bytes()->begin(), h.bytes()->end(), x.bytes.begin());
        return by_hash.at(x.hex());
      },
      render::tier0::kFlattenTolerance, lists);
  render::tier0::ThreadPool pool(8);
  render::tier0::StripBuilder builder(pool);
  render::tier0::StripBuffer sb;
  builder.build(lists.steps.at(0), {render::tier0::Mode::Hybrid64, 64, nullptr}, sb);
  render::tier0::Overlay o;
  render::tier0::resolve(sb, pool, o);
  std::vector<float> out(std::size_t(kW) * kH);
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = o.rgba[4 * i + 3];
  return out;
}

/// The moving form: one closed ExprPath, each edge vertex's y an expression of k.
std::vector<float> moving(const Area& r, Paint paint) {
  Package s;
  const E k = s.slider("k");
  std::vector<E> xy;
  std::vector<V> verbs;
  for (std::size_t i = 0; i < r.x.size(); ++i) {
    xy.push_back(s.b.constant(r.x[i] * kUnitX));
    xy.push_back(r.on_axis[i] ? s.b.constant(0.0) : r.f(s.b, k, r.x[i]) * kUnitY);
    verbs.push_back(i ? V::LineTo : V::MoveTo);
  }
  verbs.push_back(V::Close);
  style(s, s.expr_path(0, path_verbs(verbs), xy), paint);
  return alpha(s);
}

/// The constant form: the same vertices at k = 1, those that are not finite left out (the
/// engine's rule), the polygon clipped to the box at build as graphing.clip_to_box does.
std::vector<float> clipped(const Area& r, Paint paint) {
  std::vector<std::array<double, 2>> pts;
  for (std::size_t i = 0; i < r.x.size(); ++i) {
    const std::array<double, 2> p{r.x[i] * kUnitX, r.on_axis[i] ? 0.0 : r.f1(r.x[i]) * kUnitY};
    if (std::isfinite(p[0]) && std::isfinite(p[1])) pts.push_back(p);
  }
  for (const auto& [axis, sign, edge] : {std::tuple{0, -1, -kBoxX}, std::tuple{0, 1, kBoxX},
                                         std::tuple{1, -1, -kBoxY}, std::tuple{1, 1, kBoxY}}) {
    const auto inside = [&](const std::array<double, 2>& q) { return sign < 0 ? q[axis] >= edge : q[axis] <= edge; };
    std::vector<std::array<double, 2>> out;
    for (std::size_t j = 0; j < pts.size(); ++j) {
      const auto& cur = pts[j];
      const auto& prev = pts[(j + pts.size() - 1) % pts.size()];
      if (inside(cur) != inside(prev)) {
        const double t = (edge - prev[axis]) / (cur[axis] - prev[axis]);
        std::array<double, 2> cut{prev[0] + t * (cur[0] - prev[0]), prev[1] + t * (cur[1] - prev[1])};
        cut[axis] = edge;
        out.push_back(cut);
      }
      if (inside(cur)) out.push_back(cur);
    }
    pts = std::move(out);
  }
  std::vector<V> verbs;
  std::vector<double> flat;
  for (std::size_t j = 0; j < pts.size(); ++j) {
    verbs.push_back(j ? V::LineTo : V::MoveTo);
    flat.insert(flat.end(), {pts[j][0], pts[j][1]});
  }
  verbs.push_back(V::Close);
  Package s;
  style(s, s.path(0, path_data(verbs, flat)), paint);
  return alpha(s);
}

/// Pixels whose alpha differs by a code or more, as (column, count) per column.
std::map<int, int> differing(const std::vector<float>& a, const std::vector<float>& b) {
  std::map<int, int> cols;
  for (int y = 0; y < kH; ++y)
    for (int x = 0; x < kW; ++x) {
      const std::size_t i = std::size_t(y) * kW + x;
      if (std::abs(double(a[i]) - double(b[i])) >= 0.5 / 255) ++cols[x];
    }
  return cols;
}

double column(double scene_x) { return (scene_x / kFrameW + 0.5) * kW; }

TEST(PlotRegionRender, AFarRegionDrawsItsClippedForm) {
  // k e^x on [0, 40]: 400 steps of 0.1, finite vertices out to about 1e17 units.
  const Area r = area(0, 40, 400, [](Builder& b, E k, double x) { return k * exp(b.constant(x)); },
                      [](double x) { return std::exp(x); });
  const auto m = moving(r, Paint::Both), c = clipped(r, Paint::Both);
  ASSERT_EQ(m.size(), c.size());
  double drawn = 0;
  for (float v : m) drawn += v;
  EXPECT_GT(drawn, 1000);  // it draws
  EXPECT_TRUE(differing(m, c).empty());
}

TEST(PlotRegionRender, APolesFillIsItsClippedFormAndItsOutlineOpensOnlyAtThePole) {
  // k/x on [-1, 1]: 20 steps of 0.1, vertex 10 on the pole (x = 0, y infinite).
  const Area r = area(-1, 1, 20, [](Builder& b, E k, double x) { return k / b.constant(x); },
                      [](double x) { return 1.0 / x; });
  const auto mf = moving(r, Paint::Fill), cf = clipped(r, Paint::Fill);
  ASSERT_EQ(mf.size(), cf.size());
  double drawn = 0;
  for (float v : mf) drawn += v;
  EXPECT_GT(drawn, 1000);
  EXPECT_TRUE(differing(mf, cf).empty());  // the fill closes across the pole's neighbours, as the clipped polygon
  // The outline: the constant polygon strokes the chord across the pole; the moving one is
  // drawn open there. The difference lies within the chord's columns, widened by the stroke.
  const auto ms = moving(r, Paint::Stroke), cs = clipped(r, Paint::Stroke);
  const double reach = kStroke / 2 / kFrameW * kW + 1;
  const double lo = column(-0.1 * kUnitX) - reach, hi = column(0.1 * kUnitX) + reach;
  const auto cols = differing(ms, cs);
  EXPECT_FALSE(cols.empty());
  for (const auto& [x, n] : cols) EXPECT_TRUE(x >= lo && x <= hi) << "column " << x << " (" << n << " px)";
}

}  // namespace
}  // namespace palladion::eval::test
