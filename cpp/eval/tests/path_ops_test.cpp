// C3 V2's trim and dash on built packages (composite AD8): the evaluator draws a path's
// visible range and its dashes from the path's fields and animatable properties.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "palladion/curve/trim.h"
#include "palladion/eval/path_ops.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

const EvaluatedPath& geometry(const EvaluatedScene& s, std::uint32_t node) {
  const auto& g = s.nodes[node].geometry;
  EXPECT_EQ(g.kind, NodeGeometry::Kind::Path);
  return *g.path;
}

std::array<double, 2> last_point(const EvaluatedPath& p) { return {p.points[p.points.size() - 2], p.points.back()}; }

std::uint32_t dashed_path(Package& s, std::vector<std::uint8_t> data, S::DashT dash,
                          S::TrimMode mode = S::TrimMode::Proportion) {
  const auto i = s.path(0, std::move(data));
  S::Path2DT& p = *s.pkg->composition->nodes[i]->kind.AsPath2D();
  p.dash = std::make_unique<S::DashT>(std::move(dash));
  p.trim_mode = mode;
  return i;
}

TEST(PathOps, AnUntrimmedPathStaysAResource) {
  Package s;
  const auto i = s.path(0, unit_square());
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->evaluate(0).nodes[i].geometry.kind, NodeGeometry::Kind::PathResource);
}

TEST(PathOps, ATweenedTrimRevealsByProportionOfCurves) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv});
  const auto i = s.path(0, unit_square());  // four curves: three lines and the closing line
  s.tween(i, P::TrimEnd, iv, constant({0}), constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  // Frame 5 of 10: half the curves, ending on Manim's zero-length curve at (1, 1).
  const EvaluatedScene half = e->evaluate(5 * s.frame);
  const EvaluatedPath& h = geometry(half, i);
  EXPECT_EQ(h.verbs, (std::vector<std::uint8_t>{0, 1, 1, 1}));
  EXPECT_EQ(last_point(h), (std::array<double, 2>{1, 1}));
  // The bounds are those of what is drawn.
  EXPECT_NEAR(half.nodes[i].bounds.min[1], -1, 1e-12);
  EXPECT_NEAR(half.nodes[i].bounds.max[1], 1, 1e-12);
  EXPECT_NEAR(half.nodes[i].bounds.min[0], -1, 1e-12);
  // Frame 2: 0.2 of four curves is curve 0 at 0.8.
  const EvaluatedPath& early = geometry(e->evaluate(2 * s.frame), i);
  EXPECT_NEAR(last_point(early)[0], 0.6, 1e-12);
  EXPECT_NEAR(last_point(early)[1], -1, 1e-12);
  // After the clip the whole square: the resource itself, closed, drawn by its hash.
  for (std::int64_t f : {12, 14})
    EXPECT_EQ(e->evaluate(f * s.frame).nodes[i].geometry.kind, NodeGeometry::Kind::PathResource) << f;
}

TEST(PathOps, ArcLengthTrimOfASetRange) {
  Package s;
  const auto i = dashed_path(s, path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 3, 0, 3, 4}), S::DashT{},
                             S::TrimMode::ArcLength);
  s.pkg->composition->nodes[i]->kind.AsPath2D()->dash.reset();
  s.base(i, P::TrimStart, constant({0.2}));
  s.base(i, P::TrimEnd, constant({0.8}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedPath& p = geometry(e->evaluate(0), i);
  EXPECT_NEAR(p.points[0], 1.4, 1e-14);
  EXPECT_NEAR(last_point(p)[1], 2.6, 1e-14);
}

TEST(PathOps, ManimDashesWithAnAnimatedOffsetAndATrim) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv});
  S::DashT dash;
  dash.count = 4;
  dash.ratio = 0.5;
  const auto i = dashed_path(s, unit_square(), std::move(dash));
  s.tween(i, P::DashOffset, iv, constant({0}), constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedPath& p0 = geometry(e->evaluate(0), i);
  EXPECT_EQ(std::count(p0.verbs.begin(), p0.verbs.end(), std::uint8_t(V::MoveTo)), 4);
  // Offset 0.5 of a period (frame 5): each dash shifted by an eighth of the perimeter.
  const EvaluatedPath& p5 = geometry(e->evaluate(5 * s.frame), i);
  EXPECT_NEAR(p5.points[0], 0, 1e-12);
  EXPECT_NEAR(p5.points[1], -1, 1e-12);
}

TEST(PathOps, ATrimCutsThePatternLaidOnTheWholePath) {
  // Four dashes on the square's perimeter of 8, from (-1, -1): [0, 1], [2, 3], [4, 5], [6, 7].
  // A trim of [0.5, 2.5] cuts the first and second where they stand; a pattern restarted at the
  // trim's start would instead begin a dash at (-0.5, -1) and end it at (0.5, -1).
  Package s;
  S::DashT dash;
  dash.count = 4;
  dash.ratio = 0.5;
  const auto i = dashed_path(s, unit_square(), std::move(dash));
  s.base(i, P::TrimStart, constant({0.0625}));
  s.base(i, P::TrimEnd, constant({0.3125}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedPath& p = geometry(e->evaluate(0), i);
  ASSERT_EQ(p.verbs, (std::vector<std::uint8_t>{0, 1, 0, 1}));
  const std::vector<double> want{-0.5, -1, 0, -1, 1, -1, 1, -0.5};
  ASSERT_EQ(p.points.size(), want.size());
  for (std::size_t k = 0; k < want.size(); ++k) EXPECT_NEAR(p.points[k], want[k], 1e-12) << k;
}

TEST(PathOps, AnArcLengthTrimCutsManimDashesLaidByArcLengthOnTheWholePath) {
  // An L of arc length 7, (0, 0) to (3, 0) to (3, 4), its curves of unequal length, under three
  // of Manim's dashes at ratio 0.5 placed by arc length (equal_lengths): dash 1/6 and void 1/4 of
  // the path, so dashes over [0, 1/6], [5/12, 7/12] and [5/6, 1], the second across the corner.
  // A trim in arc length ending a hair past the second dash's end, in its void, shows the first two
  // dashes whole, bit for bit as the untrimmed path draws them, and nothing of the third; the same
  // trim by proportion of curves (7/12 of two curves: (3, 2/3)) cuts the second dash. V5's dashed
  // Create relies on this.
  const auto l = path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 3, 0, 3, 4});
  auto drawn = [&](S::TrimMode mode, double end) {
    Package s;
    S::DashT dash;
    dash.count = 3;
    dash.ratio = 0.5;
    const auto i = dashed_path(s, l, std::move(dash), mode);
    if (end < 1) s.base(i, P::TrimEnd, constant({end}));
    auto b = build(s);
    EXPECT_TRUE(b);
    auto e = b ? evaluator(*b) : std::nullopt;
    EXPECT_TRUE(e);
    if (!e) return EvaluatedPath{};
    const EvaluatedScene scene = e->evaluate(0);
    return geometry(scene, i);
  };
  const EvaluatedPath whole = drawn(S::TrimMode::ArcLength, 1);
  ASSERT_EQ(std::count(whole.verbs.begin(), whole.verbs.end(), std::uint8_t(V::MoveTo)), 3);
  const double past = 7.0 / 12 + 1e-9;
  const EvaluatedPath cut = drawn(S::TrimMode::ArcLength, past);
  // The points before verb `k`, and where each subpath starts.
  auto points_before = [](const EvaluatedPath& p, std::size_t k) {
    std::size_t n = 0;
    for (std::size_t j = 0; j < k; ++j)
      n += p.verbs[j] == std::uint8_t(V::Close)     ? 0
           : p.verbs[j] == std::uint8_t(V::CubicTo) ? 6
           : p.verbs[j] == std::uint8_t(V::QuadTo)  ? 4
                                                    : 2;
    return n;
  };
  auto starts = [](const EvaluatedPath& p) {
    std::vector<std::size_t> out;
    for (std::size_t j = 0; j < p.verbs.size(); ++j)
      if (p.verbs[j] == std::uint8_t(V::MoveTo)) out.push_back(j);
    return out;
  };
  // The first two of the untrimmed path's subpaths, unchanged.
  const std::size_t third = starts(whole).at(2);
  EXPECT_EQ(cut.verbs, std::vector<std::uint8_t>(whole.verbs.begin(), whole.verbs.begin() + std::ptrdiff_t(third)));
  EXPECT_EQ(cut.points, std::vector<double>(whole.points.begin(),
                                            whole.points.begin() + std::ptrdiff_t(points_before(whole, third))));
  // Where the second dash lies: from 35/12 along x, round the corner, up to 13/12.
  ASSERT_EQ(starts(cut).size(), 2u);
  const std::size_t at = points_before(cut, starts(cut)[1]);
  EXPECT_NEAR(cut.points[at], 35.0 / 12, 1e-12);
  EXPECT_NEAR(cut.points[at + 1], 0, 1e-12);
  EXPECT_NEAR(last_point(cut)[0], 3, 1e-12);
  EXPECT_NEAR(last_point(cut)[1], 13.0 / 12, 1e-12);
  // By proportion of curves the same end falls inside the second dash, at (3, 2/3).
  const EvaluatedPath by_curves = drawn(S::TrimMode::Proportion, past);
  EXPECT_NEAR(last_point(by_curves)[0], 3, 1e-12);
  EXPECT_NEAR(last_point(by_curves)[1], 2.0 / 3, 1e-6);
}

TEST(PathOps, AnOffsetOnAnUndashedPathLeavesItAResource) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv});
  const auto i = s.path(0, unit_square());
  s.tween(i, P::DashOffset, iv, constant({0}), constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->evaluate(5 * s.frame).nodes[i].geometry.kind, NodeGeometry::Kind::PathResource);
}

TEST(PathOps, NoDashesIsACompleteEmptyPath) {
  PathOpsPrep ops;
  ops.any = ops.dash = true;
  ops.manim_dash.count = 0;
  auto source = std::make_shared<EvaluatedPath>();
  source->verbs = {0, 1};
  source->points = {0, 0, 1, 0};
  source->complete = false;  // a curve that ran out of samples: none of it is needed
  EvaluatedNode node;
  const auto p = apply_path_ops(ops, source, node);
  EXPECT_TRUE(p->verbs.empty());
  EXPECT_TRUE(p->complete);
}

// A trimmed path reaches the frame snapshot with its curves: drawn through Tier 0 it is
// pixel-equal to its trimmed geometry stored as a static resource. (The snapshot's inline
// paths keep their verbs: V1's M2.)
std::vector<std::uint8_t> render_frame(const Built& b, const SceneEvaluator& e, int w, int h) {
  const auto bytes = snapshot_of(e, 0);
  std::map<std::string, std::span<const std::uint8_t>> by_hash;
  for (std::size_t i = 0; i < b.container->resources.size(); ++i)
    by_hash[b.container->resources[i].hash.hex()] = b.container->resource(i);
  render::tier0::OverlayLists lists;
  render::tier0::overlay_lists(
      root(bytes), w, h,
      [&](const S::Hash256& hh) {
        ir::Hash x;
        std::copy(hh.bytes()->begin(), hh.bytes()->end(), x.bytes.begin());
        return by_hash.at(x.hex());
      },
      render::tier0::kFlattenTolerance, lists);
  render::tier0::ThreadPool pool(2);
  render::tier0::StripBuilder builder(pool);
  render::tier0::StripBuffer sb;
  builder.build(lists.steps.at(0), {render::tier0::Mode::Analytic, 64, nullptr}, sb);
  render::tier0::Overlay o;
  render::tier0::resolve(sb, pool, o);
  std::vector<std::uint8_t> out;
  for (float v : o.rgba) out.push_back(std::uint8_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)));
  return out;
}

TEST(PathOps, ATrimmedCurveReachesTheSnapshotWithItsCurves) {
  constexpr double k = 0.5522847498307936;  // a circle of radius 2 as four cubics
  const std::vector<V> verbs{V::MoveTo, V::CubicTo, V::CubicTo, V::CubicTo, V::CubicTo, V::Close};
  const std::vector<double> pts{2, 0,  2, 2 * k,  2 * k, 2,  0, 2,  -2 * k, 2,  -2, 2 * k,  -2, 0,
                                -2, -2 * k,  -2 * k, -2,  0, -2,  2 * k, -2,  2, -2 * k,  2, 0};
  curve::PathD whole{{}, pts};
  for (auto v : verbs) whole.verbs.push_back(std::uint8_t(v));
  curve::PathD half = curve::trim(whole, 0, 0.5, curve::TrimMode::Proportion);
  std::vector<V> hv;
  for (auto v : half.verbs) hv.push_back(V(v));
  // Manim's half of four curves: two whole quarters and the third's zero-length start.
  ASSERT_EQ(hv, (std::vector<V>{V::MoveTo, V::CubicTo, V::CubicTo, V::CubicTo}));
  auto styled = [](Package& s, std::uint32_t n) {
    s.base(n, P::FillColor, constant({0.9, 0.8, 0.2}));
    s.base(n, P::FillOpacity, constant({1}));
    s.base(n, P::StrokeWidth, constant({0}));
  };
  Package trimmed, stored;
  const auto a = trimmed.path(0, path_data(verbs, pts));
  trimmed.base(a, P::TrimEnd, constant({0.5}));
  styled(trimmed, a);
  styled(stored, stored.path(0, path_data(hv, half.points)));
  auto ba = build(trimmed), bb = build(stored);
  ASSERT_TRUE(ba && bb);
  auto ea = evaluator(*ba), eb = evaluator(*bb);
  ASSERT_TRUE(ea && eb);
  const auto pa = render_frame(*ba, *ea, 320, 180), pb = render_frame(*bb, *eb, 320, 180);
  std::size_t inked = 0, differ = 0;
  for (std::size_t i = 3; i < pa.size(); i += 4) {
    inked += pb[i] > 0;
    differ += pa[i] != pb[i];
  }
  EXPECT_GT(inked, 1000u);
  EXPECT_EQ(differ, 0u) << "pixels whose coverage differs, of " << inked << " inked";
}

TEST(PathOps, AWhollyRevealedClosedPathIsTheResourceItself) {
  // An explicit full range draws the resource by its hash: the snapshot without the trim.
  auto styled = [](Package& s, std::uint32_t n) {
    s.base(n, P::FillColor, constant({0.9, 0.8, 0.2}));
    s.base(n, P::FillOpacity, constant({1}));
    s.base(n, P::StrokeWidth, constant({0}));
  };
  Package revealed, stored;
  const auto a = revealed.path(0, unit_square());
  revealed.base(a, P::TrimEnd, constant({1}));
  styled(revealed, a);
  styled(stored, stored.path(0, unit_square()));
  auto ba = build(revealed), bb = build(stored);
  ASSERT_TRUE(ba && bb);
  auto ea = evaluator(*ba), eb = evaluator(*bb);
  ASSERT_TRUE(ea && eb);
  EXPECT_EQ(ea->evaluate(0).nodes[a].geometry.kind, NodeGeometry::Kind::PathResource);
  EXPECT_EQ(snapshot_of(*ea, 0), snapshot_of(*eb, 0));
  const auto pa = render_frame(*ba, *ea, 320, 180), pb = render_frame(*bb, *eb, 320, 180);
  std::size_t inked = 0, differ = 0;
  for (std::size_t i = 3; i < pa.size(); i += 4) {
    inked += pb[i] > 0;
    differ += pa[i] != pb[i];
  }
  EXPECT_GT(inked, 1000u);
  EXPECT_EQ(differ, 0u) << "pixels whose coverage differs, of " << inked << " inked";
}

TEST(PathOps, OnlyTheDashsOwnRepresentationAndDeclaredModesAreRead) {
  {  // a general pattern ignores Manim's ratio, finite or not
    Package s;
    S::DashT dash;
    dash.pattern = {0.5, 0.25};
    dash.ratio = std::nan("");
    dashed_path(s, unit_square(), std::move(dash));
    ir::Diagnostics d;
    EXPECT_TRUE(ir::build_package(s.wire(), d)) << messages(d);
  }
  {  // a Manim count above the dash limit
    Package s;
    S::DashT dash;
    dash.count = (1u << 20) + 1;
    dashed_path(s, unit_square(), std::move(dash));
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_NE(messages(d).find("2^20"), std::string::npos) << messages(d);
  }
  {  // a trim mode the schema does not declare: refused by the load-time enum walk
    Package s;
    const auto i = s.path(0, unit_square());
    s.pkg->composition->nodes[i]->kind.AsPath2D()->trim_mode = S::TrimMode(7);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_NE(messages(d).find("trim_mode: 7, not a member of TrimMode"), std::string::npos) << messages(d);
  }
  {  // a path drawn from no first point
    Package s;
    S::DashT dash;
    dashed_path(s, path_data({V::LineTo, V::LineTo}, {1, 0, 1, 1}), std::move(dash));
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_NE(messages(d).find("MoveTo"), std::string::npos) << messages(d);
  }
}

TEST(PathOps, AnEmptyRangeDrawsNothingWhateverTheSource) {
  for (bool dashed : {false, true}) {
    Package s;
    const auto i = dashed ? dashed_path(s, path_data({V::MoveTo}, {0, 0}), S::DashT{}) : s.path(0, path_data({V::MoveTo}, {0, 0}));
    s.base(i, P::TrimStart, constant({0.75}));
    s.base(i, P::TrimEnd, constant({0.25}));
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const EvaluatedPath& p = geometry(e->evaluate(0), i);
    EXPECT_TRUE(p.verbs.empty()) << (dashed ? "dashed" : "trimmed");
    EXPECT_TRUE(p.complete);
  }
}

TEST(PathOps, ABadPatternIsRefusedAtBuild) {
  Package s;
  S::DashT dash;
  dash.pattern = {1, -1};
  dashed_path(s, unit_square(), std::move(dash));
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("PACKAGE_INVALID"), std::string::npos) << messages(d);
}

}  // namespace
}  // namespace palladion::eval::test
