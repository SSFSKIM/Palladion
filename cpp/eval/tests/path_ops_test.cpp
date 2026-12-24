// C3 V2's trim and dash on built packages (composite AD8): the evaluator draws a path's
// visible range and its dashes from the path's fields and animatable properties.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "../../curve/tests/json_lite.h"
#include "../src/scene_impl.h"
#include "palladion/curve/shape_key.h"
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

// A stroke's width at each point goes with the points through whatever cuts and bends them (C2).
TEST(PathWidths, FollowTheirPoints) {
  const auto bent = path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 4, 0, 4, 4}, {0, 1, 0.5f});
  Package s;
  const auto iv = s.frames(4);
  s.t().root = s.seq({iv});
  const auto still = s.path(0, bent), cut = s.path(0, bent);
  for (const auto i : {still, cut}) s.base(i, P::StrokeWidth, constant({0.1})), s.base(i, P::StrokeOpacity, constant({1}));
  s.tween(cut, P::TrimEnd, iv, constant({0}), constant({1}));
  S::DashT dash;
  dash.pattern = {1, 1};
  const auto dashed = dashed_path(s, bent, dash);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->evaluate(s.frame).nodes[still].geometry.kind, NodeGeometry::Kind::PathResource);
  EXPECT_EQ(geometry(e->evaluate(s.frame), cut).widths, (std::vector<double>{0, 0.5}));
  EXPECT_EQ(geometry(e->evaluate(3 * s.frame), cut).widths, (std::vector<double>{0, 1, 0.75}));
  const EvaluatedPath& d = geometry(e->evaluate(0), dashed);
  ASSERT_EQ(d.widths.size() * 2, d.points.size());
  EXPECT_EQ((std::vector<double>(d.widths.begin(), d.widths.begin() + 4)), (std::vector<double>{0, 0.25, 0.5, 0.75}));
  // The snapshot holds them too, and one whose points float32 can't hold loses their widths with them.
  EvaluatedPath hole{{0, 1, 1, 1, 4}, {0, 0, 1, 0, std::numeric_limits<double>::infinity(), 0, 0, 1}};
  hole.widths = {0.25, 0.5, 0.75, 1};
  const S::InlinePathT g = narrowed_path(hole);
  ASSERT_EQ(g.points.size(), g.widths.size());
  for (std::size_t k = 0; k < g.points.size(); ++k) {
    const auto& q = g.points[k];
    EXPECT_EQ(g.widths[k], q.y() == 1 ? 1.f : q.x() == 1 ? 0.5f : 0.25f) << k;
  }
}

TEST(PathWidths, AWarpKeepsThem) {
  EvaluatedPath p{{0, 1, 2, 4}, {0, 0, 3, 0, 3, 3, 0, 3}};
  p.widths = {0, 3, 6, 0.5};
  const WarpMap same = [](double x, double y) { return std::array<double, 2>{x, y}; };
  const Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, flat{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
      line{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (const Mat4& m : {identity, flat, line}) {
    const EvaluatedPath got = apply_warp(p, m, same, false);
    ASSERT_EQ(got.widths.size() * 2, got.points.size());
    const std::vector<double> want{0, 1, 2, 3, 5, 25. / 6, 0.5};
    for (std::size_t k = 0; k < want.size(); ++k) EXPECT_NEAR(got.widths[k], want[k], 1e-12) << k;
  }
}

TEST(PathWidths, WhatTheyCannotBeIsRefused) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  for (const auto& [widths, says] : {std::pair{std::vector<float>{1, 1}, "not one for each of its points"},
                                     {std::vector<float>{1, 1, -1}, "no number of 0 or more"},
                                     {std::vector<float>{1, nan, 1}, "no number of 0 or more"}}) {
    Package s;
    s.t().root = s.frames(1);
    s.path(0, path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 4, 0, 4, 4}, widths));
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_NE(messages(d).find(says), std::string::npos) << messages(d);
  }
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

TEST(PathOps, ABadPatternIsRefusedAtBuild) {
  Package s;
  S::DashT dash;
  dash.pattern = {1, -1};
  dashed_path(s, unit_square(), std::move(dash));
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("PACKAGE_INVALID"), std::string::npos) << messages(d);
}


// ------------------------------------------------------------------ Dash.dash_length
//
// Manim's DashedLine (C3 AD8): with a dash length, the count of a Manim dash is taken at each
// instant from the chord of the path the dashes are laid on, max(2, ceil((L / length) * ratio)).

using C = S::ReadChannel;

S::DashT by_length(double length, double ratio = 0.5, std::uint32_t count = 15) {
  S::DashT d;
  d.dash_length = length;
  d.ratio = ratio;
  d.count = count;  // not read
  return d;
}
S::DashT by_count(std::uint32_t count, double ratio = 0.5) {
  S::DashT d;
  d.count = count;
  d.ratio = ratio;
  return d;
}

std::vector<std::uint8_t> line_data(const std::vector<double>& points) {
  return path_data({V::MoveTo, V::LineTo}, points);
}

/// What a static path draws under `dash`, a trim and a dash offset: its geometry at frame 0.
EvaluatedPath drawn(std::vector<std::uint8_t> data, S::DashT dash, double a = 0, double b = 1, double offset = 0) {
  Package s;
  const auto i = dashed_path(s, std::move(data), std::move(dash));
  s.base(i, P::TrimStart, constant({a}));
  s.base(i, P::TrimEnd, constant({b}));
  s.base(i, P::DashOffset, constant({offset}));
  auto b_ = build(s);
  if (!b_) return {};
  auto e = evaluator(*b_);
  if (!e) return {};
  return geometry(e->evaluate(0), i);
}

void expect_same(const EvaluatedPath& got, const EvaluatedPath& want) {
  EXPECT_EQ(got.verbs, want.verbs);
  EXPECT_EQ(got.points, want.points);
  EXPECT_EQ(got.complete, want.complete);
}

std::size_t dashes_of(const EvaluatedPath& p) {
  return std::size_t(std::count(p.verbs.begin(), p.verbs.end(), std::uint8_t(V::MoveTo)));
}

/// The count the rule gives a path from (x0, y0) to (x1, y1), computed here as the schema
/// states it.
std::uint32_t counted(double x0, double y0, double x1, double y1, double length, double ratio) {
  const double dx = x1 - x0, dy = y1 - y0;
  const double n = std::ceil((std::sqrt(dx * dx + dy * dy) / length) * ratio);
  return n >= 2 ? std::uint32_t(n) : 2;
}

/// A static path's evaluated node at frame 0 under a constant trim [a, b]: undashed where `dash`
/// is empty, else dashed by it.
EvaluatedNode cut(std::vector<std::uint8_t> data, std::optional<S::DashT> dash, double a, double b,
                  S::TrimMode mode = S::TrimMode::Proportion) {
  Package s;
  const auto i = dashed_path(s, std::move(data), dash ? *dash : S::DashT{}, mode);
  if (!dash) s.pkg->composition->nodes[i]->kind.AsPath2D()->dash.reset();
  s.base(i, P::TrimStart, constant({a}));
  s.base(i, P::TrimEnd, constant({b}));
  auto built = build(s);
  EXPECT_TRUE(built);
  if (!built) return {};
  auto e = evaluator(*built);
  EXPECT_TRUE(e);
  if (!e) return {};
  return e->evaluate(0).nodes[i];
}

std::vector<std::optional<S::DashT>> every_dash() {
  S::DashT pattern;
  pattern.pattern = {0.5, 0.25};
  return {std::nullopt, by_count(4), by_length(0.7), pattern};
}

// (C3 V1) Where, after the clamp, TrimEnd < TrimStart, the path is drawn and read as at TrimEnd =
// TrimStart: the equal range at its start, whatever the source, mode and dash.
TEST(PathOps, AReversedRangeIsTheEqualRangeAtItsStart) {
  const auto l = path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 3, 0, 3, 4});
  for (S::TrimMode mode : {S::TrimMode::Proportion, S::TrimMode::ArcLength})
    for (const auto& dash : every_dash())
      for (auto [a, b] : {std::pair{0.75, 0.25}, {0.4, 0.0}, {0.3, 0.2999}}) {
        SCOPED_TRACE(std::to_string(int(mode)) + " dash " + std::to_string(dash.has_value()) + " " +
                     std::to_string(a) + ", " + std::to_string(b));
        const EvaluatedNode got = cut(l, dash, a, b, mode), want = cut(l, dash, a, a, mode);
        ASSERT_TRUE(got.geometry.path && want.geometry.path);
        expect_same(*got.geometry.path, *want.geometry.path);
        EXPECT_EQ(got.bounds.min, want.bounds.min);
        EXPECT_EQ(got.bounds.max, want.bounds.max);
      }
}

TEST(PathOps, AnUndashedReversedRangeIsThePointAtItsStart) {
  // An L of curves (0, 0)-(3, 0) and (3, 0)-(3, 4): a start of 0.25 is (1.5, 0) by proportion of
  // curves and (1.75, 0) by arc length (7 long). Drawn as a degenerate curve there, as equal ends
  // are, and read there: a box reader reads the point, not an empty box at the origin.
  const auto l = path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 3, 0, 3, 4});
  for (auto [mode, x] : {std::pair{S::TrimMode::Proportion, 1.5}, {S::TrimMode::ArcLength, 1.75}}) {
    const EvaluatedNode n = cut(l, std::nullopt, 0.25, 0.1, mode);
    ASSERT_TRUE(n.geometry.path);
    const EvaluatedPath& p = *n.geometry.path;
    ASSERT_GE(p.points.size(), 2u);
    EXPECT_EQ(p.verbs.front(), std::uint8_t(V::MoveTo));
    for (std::size_t k = 0; k + 1 < p.points.size(); k += 2) {
      EXPECT_NEAR(p.points[k], x, 1e-12) << k;
      EXPECT_NEAR(p.points[k + 1], 0, 1e-12) << k;
    }
    EXPECT_TRUE(p.complete);
    EXPECT_NEAR(n.bounds.min[0], x, 1e-12);
    EXPECT_NEAR(n.bounds.max[0], x, 1e-12);
    EXPECT_NEAR(n.bounds.min[1], 0, 1e-12);
    EXPECT_NEAR(n.bounds.max[1], 0, 1e-12);
  }
}

TEST(PathOps, TheClampComesBeforeTheReversedTest) {
  // Both ends past 1, or both below 0, reversed as written: the equal range at the clamped start.
  const auto l = path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 3, 0, 3, 4});
  for (const auto& dash : every_dash())
    for (auto [a, b, c] : {std::tuple{1.2, 1.1, 1.0}, {-0.1, -0.2, 0.0}, {0.5, -0.3, 0.5}, {1.5, 0.25, 1.0}}) {
      SCOPED_TRACE("dash " + std::to_string(dash.has_value()) + " " + std::to_string(a) + ", " + std::to_string(b));
      const EvaluatedNode got = cut(l, dash, a, b), want = cut(l, dash, c, c);
      ASSERT_TRUE(got.geometry.path && want.geometry.path);
      expect_same(*got.geometry.path, *want.geometry.path);
      if (!dash) EXPECT_FALSE(got.geometry.path->points.empty());
    }
}

TEST(PathOps, ANanEndDrawsNothingWhateverTheSource) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (bool dashed : {false, true})
    for (auto [a, b] : {std::pair{nan, 0.5}, {0.25, nan}, {nan, nan}}) {
      Package s;
      const auto i = dashed ? dashed_path(s, path_data({V::MoveTo, V::LineTo}, {0, 0, 1, 0}), by_count(4))
                            : s.path(0, path_data({V::MoveTo, V::LineTo}, {0, 0, 1, 0}));
      s.base(i, P::TrimStart, constant({a}));
      s.base(i, P::TrimEnd, constant({b}));
      auto built = build(s);
      ASSERT_TRUE(built);
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      const EvaluatedPath& p = geometry(e->evaluate(0), i);
      EXPECT_TRUE(p.verbs.empty()) << (dashed ? "dashed" : "trimmed");
      EXPECT_TRUE(p.complete);
    }
}

TEST(PathOps, AReversedRangeOfASourceWithNoCurveIsTheSource) {
  // A lone MoveTo has no curve to cut: under a reversed range, as under any other, it is itself.
  for (bool dashed : {false, true}) {
    Package s;
    const auto i = dashed ? dashed_path(s, path_data({V::MoveTo}, {0, 0}), by_count(4)) : s.path(0, path_data({V::MoveTo}, {0, 0}));
    s.base(i, P::TrimStart, constant({0.75}));
    s.base(i, P::TrimEnd, constant({0.25}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedPath& p = geometry(e->evaluate(0), i);
    EXPECT_EQ(p.verbs, (std::vector<std::uint8_t>{std::uint8_t(V::MoveTo)})) << (dashed ? "dashed" : "trimmed");
    EXPECT_EQ(p.points, (std::vector<double>{0, 0}));
    EXPECT_TRUE(p.complete);
  }
}

// A line whose end follows a tracker: at every frame its dashes are those of the same line
// with the constant count that frame's chord implies, and the count takes several values.
// Only the source changes between frames (the trim and the offset are fixed), so this is
// also the cache: a result is served for the source it was made from, and no other.
TEST(DashLength, AMovingLineIsDashedByTheCountOfEachFrame) {
  struct Case {
    const char* what;
    double x0, y0;  // the fixed start
    double slope;   // the end is (x, slope * x)
    double length, ratio;
    std::size_t counts;   // distinct counts over the frames, at least
    std::uint32_t least;  // the smallest of them
  };
  for (const Case& c : {Case{"along x", 0, 0, 0, 0.5, 0.5, 6, 2}, Case{"a diagonal from elsewhere", 0.5, -1, 0.75, 0.3, 0.8, 8, 4}}) {
    SCOPED_TRACE(c.what);
    Package s;
    const auto iv = s.frames(24);
    s.t().root = s.seq({iv, s.frames(4)});
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto t = s.add(std::move(k), 0, "Tracker");
    s.tween(t, P::Value, iv, constant({0.25, 0}), constant({6.25, 0}));
    auto x = [&] {
      auto r = std::make_unique<S::ReadT>();
      r->node = t;
      r->channel = C::Property;
      r->property = P::Value;
      s.pkg->composition->reads.push_back(std::move(r));
      return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
    };
    auto line = [&] {
      const E end = x();
      return s.expr_path(0, path_verbs(std::vector<V>{V::MoveTo, V::LineTo}),
                         {s.b.constant(c.x0), s.b.constant(c.y0), end, s.b.constant(c.slope) * end});
    };
    const auto dashed = line(), twin = line();
    s.pkg->composition->nodes[dashed]->kind.AsPath2D()->dash = std::make_unique<S::DashT>(by_length(c.length, c.ratio));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);

    std::set<std::uint32_t> counts;
    std::map<std::int64_t, EvaluatedPath> seen;
    for (std::int64_t frame = 0; frame < 28; ++frame) {
      SCOPED_TRACE(frame);
      const EvaluatedScene scene = e->evaluate(frame * s.frame);
      const EvaluatedPath source = geometry(scene, twin);
      ASSERT_EQ(source.points.size(), 4u);
      const std::uint32_t n =
          counted(source.points[0], source.points[1], source.points[2], source.points[3], c.length, c.ratio);
      counts.insert(n);
      const EvaluatedPath& got = geometry(scene, dashed);
      expect_same(got, drawn(line_data(source.points), by_count(n, c.ratio)));
      EXPECT_GE(dashes_of(got), 2u);
      seen[frame] = got;
    }
    EXPECT_GE(counts.size(), c.counts);
    EXPECT_EQ(*counts.begin(), c.least);
    // A source that repeats is served the path it had: while the end holds, one path.
    EXPECT_EQ(e->evaluate(25 * s.frame).nodes[dashed].geometry.path, e->evaluate(26 * s.frame).nodes[dashed].geometry.path);
    // And an earlier frame again is that frame's count, not the last one drawn.
    for (const std::int64_t frame : {3, 11, 20}) expect_same(geometry(e->evaluate(frame * s.frame), dashed), seen[frame]);
    EXPECT_NE(seen[3].points, seen[20].points);
  }
}

// The chord of the whole path, whatever it is and whatever the trim shows of it; never fewer
// than two dashes; and `count` is not read.
TEST(DashLength, TheCountIsFromTheChordBeforeTheTrim) {
  // A cubic bowed far from the line of its ends, (0, 0) to (3, 0): three dashes, as the line.
  const std::vector<std::uint8_t> bowed = path_data({V::MoveTo, V::CubicTo}, {0, 0, 0, 4, 3, 4, 3, 0});
  expect_same(drawn(bowed, by_length(0.5)), drawn(bowed, by_count(3)));
  EXPECT_EQ(dashes_of(drawn(bowed, by_length(0.5))), 3u);
  // A reveal does not recount: half of it shown is half of the same three dashes.
  expect_same(drawn(bowed, by_length(0.5), 0, 0.5), drawn(bowed, by_count(3), 0, 0.5));
  expect_same(drawn(bowed, by_length(0.5), 0.3, 0.8, 0.4), drawn(bowed, by_count(3), 0.3, 0.8, 0.4));
  EXPECT_NE(drawn(bowed, by_length(0.5), 0, 0.5).points, drawn(bowed, by_count(2), 0, 0.5).points);
  // Ends that coincide and a path that closes have no chord: two.
  expect_same(drawn(unit_square(), by_length(0.05)), drawn(unit_square(), by_count(2)));
  const auto back = path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 3, 0, 0, 0});
  expect_same(drawn(back, by_length(0.05)), drawn(back, by_count(2)));
  // A ratio of zero or below: two.
  const auto line = line_data({0, 0, 9, 0});
  expect_same(drawn(line, by_length(0.5, 0.0)), drawn(line, by_count(2, 0.0)));
  expect_same(drawn(line, by_length(0.5, -0.5)), drawn(line, by_count(2, -0.5)));
  // In the schema's order: (1.5 / 0.3) * 0.8 is 4 exactly, where 1.5 * 0.8 / 0.3 is above it.
  const auto short_line = line_data({0, 0, 1.5, 0});
  expect_same(drawn(short_line, by_length(0.3, 0.8)), drawn(short_line, by_count(4, 0.8)));
  EXPECT_NE(drawn(short_line, by_count(4, 0.8)).points, drawn(short_line, by_count(5, 0.8)).points);
  // The count beside a dash length is not read: none, and one past the limit, change nothing.
  expect_same(drawn(line, by_length(0.5, 0.5, 0)), drawn(line, by_count(9)));
  expect_same(drawn(line, by_length(0.5, 0.5, (1u << 20) + 1)), drawn(line, by_count(9)));
  // Without a dash length the count is the dash's, none included.
  const EvaluatedPath none = drawn(line, by_count(0));
  EXPECT_TRUE(none.verbs.empty());
  EXPECT_TRUE(none.complete);
}

// The limit of 2^20 dashes: a count of exactly that many is drawn; one above it draws no dash,
// says nothing, and leaves the frame to be drawn.
TEST(DashLength, ACountAboveTheLimitDrawsNoDashAndTheFrameIsDrawn) {
  // (1 / 2^-21) * 0.5 is 2^20; with the end 2^-20 further it is 2^20 + 1.
  const EvaluatedPath most = drawn(line_data({0, 0, 1, 0}), by_length(0x1p-21));
  EXPECT_EQ(dashes_of(most), std::size_t(1) << 20);
  EXPECT_TRUE(most.complete);

  Package s;
  const auto i = dashed_path(s, line_data({0, 0, 1 + 0x1p-20, 0}), by_length(0x1p-21));
  const auto other = dashed_path(s, line_data({0, 1, 1, 1}), by_length(0.25));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  ir::Diagnostics d;
  const EvaluatedScene scene = e->evaluate_in(0, InstantState::StepsApplied, d);
  const EvaluatedPath& p = geometry(scene, i);
  EXPECT_TRUE(p.verbs.empty());
  EXPECT_TRUE(p.points.empty());
  EXPECT_TRUE(p.complete);
  EXPECT_EQ(dashes_of(geometry(scene, other)), 2u);
  const auto frame = e->snapshot(0, {1}, d);
  ASSERT_TRUE(frame) << messages(d);
  EXPECT_FALSE(frame->empty());
  EXPECT_TRUE(d.items().empty()) << messages(d);

  // A path with no curve has a chord too: moves closed where they stand, two apart, are past
  // the limit and draw nothing, where a dash length that counts few leaves them as they are.
  // One move alone has no chord, so it counts two and is left.
  const auto dots = path_data({V::MoveTo, V::Close, V::MoveTo, V::Close}, {0, 0, 2, 0});
  const EvaluatedPath no_dots = drawn(dots, by_length(0x1p-21));
  EXPECT_TRUE(no_dots.verbs.empty());
  EXPECT_TRUE(no_dots.points.empty());
  EXPECT_TRUE(no_dots.complete);
  expect_same(drawn(dots, by_length(0.5)), drawn(dots, by_count(2)));
  EXPECT_EQ(drawn(dots, by_length(0.5)).verbs, (std::vector<std::uint8_t>{0, 4, 0, 4}));
  EXPECT_EQ(drawn(path_data({V::MoveTo}, {3, 4}), by_length(0x1p-21)).verbs, (std::vector<std::uint8_t>{0}));

  // A source that is not the curve (its sampling ran out) stays so: its count is not the curve's.
  PathOpsPrep ops;
  ops.any = ops.dash = true;
  ops.dash_length = 0x1p-21;
  auto source = std::make_shared<EvaluatedPath>();
  source->verbs = {0, 1};
  source->points = {0, 0, 2, 0};
  EvaluatedNode node;
  node.properties[std::size_t(P::TrimEnd)][0] = 1;
  for (const bool complete : {true, false}) {
    source->complete = complete;
    const auto out = apply_path_ops(ops, std::make_shared<EvaluatedPath>(*source), node);
    EXPECT_TRUE(out->verbs.empty());
    EXPECT_EQ(out->complete, complete);
  }
}

TEST(DashLength, ABadDashLengthIsRefusedAtBuild) {
  struct Case {
    const char* what;
    double length;
    bool pattern;
    const char* says;  // null: it builds
  };
  const double inf = std::numeric_limits<double>::infinity();
  for (const Case& c : {Case{"negative", -0.5, false, "negative or not finite"},
                        Case{"not a number", std::nan(""), false, "negative or not finite"},
                        Case{"infinite", inf, false, "negative or not finite"},
                        Case{"minus infinity", -inf, false, "negative or not finite"},
                        Case{"beside a pattern", 0.5, true, "a pattern and a dash length"},
                        Case{"negative beside a pattern", -0.5, true, "negative or not finite"},
                        Case{"none beside a pattern", 0, true, nullptr},
                        Case{"the smallest", 0x1p-1074, false, nullptr},
                        Case{"the largest", std::numeric_limits<double>::max(), false, nullptr}}) {
    SCOPED_TRACE(c.what);
    Package s;
    S::DashT dash = by_length(c.length);
    if (c.pattern) dash.pattern = {0.5, 0.25};
    const auto i = dashed_path(s, unit_square(), std::move(dash));
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    if (c.says == nullptr) {
      EXPECT_TRUE(built) << messages(d);
      continue;
    }
    EXPECT_FALSE(built);
    ASSERT_EQ(d.items().size(), 1u) << messages(d);
    EXPECT_EQ(d.items()[0].code->code, "PACKAGE_INVALID");
    EXPECT_NE(d.items()[0].message.find("node " + std::to_string(i)), std::string::npos) << messages(d);
    EXPECT_NE(d.items()[0].message.find(c.says), std::string::npos) << messages(d);
  }
}

// ---- Manim's own dashes (tests/parity/goldens, written by the pinned Manim)

std::vector<double> f64le(const json_lite::Value& v) {
  const std::string& text = v["f64le"].s;
  std::vector<std::uint8_t> bytes;
  std::uint32_t acc = 0;
  int bits = 0;
  for (const char ch : text) {
    int six = -1;
    if (ch >= 'A' && ch <= 'Z') six = ch - 'A';
    else if (ch >= 'a' && ch <= 'z') six = ch - 'a' + 26;
    else if (ch >= '0' && ch <= '9') six = ch - '0' + 52;
    else if (ch == '+') six = 62;
    else if (ch == '/') six = 63;
    else break;  // the padding
    acc = (acc << 6) | std::uint32_t(six);
    if ((bits += 6) >= 8) bytes.push_back(std::uint8_t(acc >> (bits -= 8)));
  }
  std::vector<double> out(bytes.size() / 8);
  if (!out.empty()) std::memcpy(out.data(), bytes.data(), out.size() * 8);
  return out;
}

/// Curves of four points (x, y each), less those of no extent: where a dash ends on the
/// path's end, the platform's last bit decides whether Manim keeps an empty one after it.
std::vector<double> with_extent(const std::vector<double>& p) {
  std::vector<double> out;
  for (std::size_t o = 0; o + 8 <= p.size(); o += 8) {
    double extent = 0;
    for (int k = 1; k < 4; ++k) extent = std::max({extent, std::fabs(p[o + 2 * k] - p[o]), std::fabs(p[o + 2 * k + 1] - p[o + 1])});
    if (!(extent < 1e-9)) out.insert(out.end(), p.begin() + std::ptrdiff_t(o), p.begin() + std::ptrdiff_t(o + 8));
  }
  return out;
}

/// One golden DashedLine, built as a line with a dash length and compared with Manim's dashes.
/// `step` is its construction, ["new", "m", "DashedLine", start?, end?, {dash_length?,
/// dashed_ratio?}], a coordinate being {"sampled": "v"} where the case's value goes: the
/// value plus the time, at time 0, here. False when the construction has what a dash length does not hold (a
/// buff, an arc, a point off the plane).
bool dashed_line_equals_manims(const json_lite::Value& c, const json_lite::Value& step, std::optional<double> value,
                               double& worst) {
  using K = json_lite::Value::Kind;
  std::vector<const json_lite::Value*> ends;
  double length = 0.05, ratio = 0.5;  // Manim's DEFAULT_DASH_LENGTH and dashed_ratio
  for (std::size_t k = 3; k < step.a.size(); ++k) {
    const json_lite::Value& arg = step.a[k];
    if (arg.kind == K::Array) {
      if (arg.a.size() != 3 || arg.a[2].kind != K::Number || arg.a[2].n != 0) return false;
      ends.push_back(&arg);
    } else if (arg.kind == K::Object) {
      for (const auto& [key, v] : arg.o) {
        if (key == "dash_length") length = v.n;
        else if (key == "dashed_ratio") ratio = v.n;
        else return false;
      }
    } else {
      return false;
    }
  }
  if (!ends.empty() && ends.size() != 2) return false;

  Package s;
  auto coordinate = [&](std::size_t end, std::size_t axis) {
    if (ends.empty()) return s.b.constant(axis == 1 ? 0.0 : end == 0 ? -1.0 : 1.0);  // LEFT to RIGHT
    const json_lite::Value& v = ends[end]->a[axis];
    return v.kind == K::Number ? s.b.constant(v.n) : s.b.time() + value.value();
  };
  const auto i = s.expr_path(0, path_verbs(std::vector<V>{V::MoveTo, V::LineTo}),
                             {coordinate(0, 0), coordinate(0, 1), coordinate(1, 0), coordinate(1, 1)});
  s.pkg->composition->nodes[i]->kind.AsPath2D()->dash = std::make_unique<S::DashT>(by_length(length, ratio));
  auto built = build(s);
  if (!built) return true;  // failed already
  auto e = evaluator(*built);
  if (!e) return true;
  const EvaluatedPath& p = geometry(e->evaluate(0), i);

  // The evaluator's dashes, one subpath each, as Manim holds a dash: four points a curve.
  // Every coordinate is a number before any is filtered or compared: a difference from one
  // that is not would not show as a difference.
  const bool got_finite = std::all_of(p.points.begin(), p.points.end(), [](double v) { return std::isfinite(v); });
  EXPECT_TRUE(got_finite) << "an evaluated coordinate is not finite";
  std::vector<std::vector<double>> got;
  curve::PathD one;
  std::size_t at = 0;
  auto flush = [&] {
    if (!one.verbs.empty()) got.push_back(curve::manim_points(one));
    one = {};
  };
  for (const std::uint8_t verb : p.verbs) {
    if (V(verb) == V::MoveTo) flush();
    const std::size_t points = V(verb) == V::Close ? 0 : V(verb) == V::QuadTo ? 2 : V(verb) == V::CubicTo ? 3 : 1;
    // The verbs consume the coordinates exactly: none read past the end, none left over.
    if (at + 2 * points > p.points.size()) {
      ADD_FAILURE() << "the evaluated verbs call for more coordinates than the path holds";
      return true;
    }
    one.verbs.push_back(verb);
    one.points.insert(one.points.end(), p.points.begin() + std::ptrdiff_t(at), p.points.begin() + std::ptrdiff_t(at + 2 * points));
    at += 2 * points;
  }
  EXPECT_EQ(at, p.points.size()) << "the evaluated path holds coordinates its verbs do not call for";
  flush();
  // Manim's, one entry each: x, y, z a point, on the plane.
  std::vector<std::vector<double>> want;
  bool want_finite = true;
  for (const json_lite::Value& dash : c["shapes"]["m"]["list"][0]["dashes"]["list"].a) {
    const std::vector<double> xyz = f64le(dash);
    EXPECT_EQ(xyz.size() % 12, 0u);
    std::vector<double>& xy = want.emplace_back();
    for (std::size_t k = 0; k + 3 <= xyz.size(); k += 3) {
      want_finite = want_finite && std::isfinite(xyz[k]) && std::isfinite(xyz[k + 1]);
      xy.insert(xy.end(), {xyz[k], xyz[k + 1]});
      EXPECT_EQ(xyz[k + 2], 0);
    }
  }
  EXPECT_TRUE(want_finite) << "a coordinate of the golden is not finite";
  if (!got_finite || !want_finite) return true;

  // As many dashes as Manim made, one for one: a dash Manim holds with no points (one of no
  // length, at a ratio of 0 or past the path's end) is a dash here with no extent. Only
  // within a dash are curves of no extent left out, and only the coordinates are to rounding.
  EXPECT_EQ(got.size(), want.size()) << "dashes";
  if (got.size() != want.size()) return true;
  for (std::size_t k = 0; k < got.size(); ++k) {
    const std::vector<double> a = with_extent(got[k]), b = with_extent(want[k]);
    EXPECT_EQ(a.size(), b.size()) << "dash " << k << ": curves with an extent";
    if (a.size() != b.size()) continue;
    double diff = 0;
    for (std::size_t j = 0; j < a.size(); ++j) diff = std::max(diff, std::fabs(a[j] - b[j]));
    EXPECT_LE(diff, 1e-12) << "dash " << k;
    worst = std::max(worst, diff);
  }
  return true;
}

// V4's goldens of Manim's DashedLine, through a package built from the wire with a dash
// length: v4_expression.json sweeps a line's end and start across counts (lengths 2.0 and 3.0,
// and the diagonal (1.8, 2.4) of length 3.0, sit exactly on a count change) and the dash
// length itself; v4_dashed.json holds the constructor's own cases. A swept coordinate varies
// with time, so the count is the evaluator's, at the frame. Manim cuts each dash from a cubic and the
// engine from a line, so the points agree to rounding, and the count exactly.
TEST(DashLength, ADashedLineEqualsManimsDashedLine) {
  double worst = 0;
  {
    const auto g = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/v4_expression.json");
    ASSERT_EQ(g["manim"].s, "0.20.1");
    std::map<std::string, std::size_t> dashes;
    int cases = 0;
    for (const auto& c : g["cases"].a) {
      if (c["name"].s.rfind("DashedLine ", 0) != 0) continue;
      SCOPED_TRACE(c["name"].s);
      const bool sampled = c.has("sampled");
      const json_lite::Value& step = sampled ? c["sampled"]["template"][0] : c["steps"][0];
      ASSERT_EQ(step[2].s, "DashedLine");
      EXPECT_TRUE(dashed_line_equals_manims(c, step, sampled ? std::optional<double>(c["sampled"]["value"].n) : std::nullopt,
                                            worst));
      dashes[c["name"].s] = c["shapes"]["m"]["list"][0]["dashes"]["list"].a.size();
      ++cases;
    }
    EXPECT_EQ(cases, 19);
    // The three on a count change, by what Manim counted there.
    EXPECT_EQ(dashes.at("DashedLine end = 2"), 2u);
    EXPECT_EQ(dashes.at("DashedLine end = 3"), 3u);
    EXPECT_EQ(dashes.at("DashedLine diagonal end = 2.4"), 3u);
  }
  {
    const auto g = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/v4_dashed.json");
    int cases = 0;
    for (const auto& c : g["cases"].a) {
      const auto& steps = c["steps"].a;
      if (steps[0][2].s != "DashedLine") continue;
      // Only what the constructor made: a case that moves the line or adds a tip is V4's.
      if (std::any_of(steps.begin() + 1, steps.end(), [](const json_lite::Value& st) { return st[0].s != "get"; })) continue;
      SCOPED_TRACE(c["name"].s);
      cases += dashed_line_equals_manims(c, steps[0], std::nullopt, worst);
    }
    EXPECT_EQ(cases, 7);
  }
  std::printf("largest deviation from Manim's DashedLine through Dash.dash_length: %.3g units\n", worst);
}

// Closure for a pattern's dashes without a Close (spline.h ends_meet, dash.h closed_for_dashing):
// the SDK stops writing the Close it wrote for a closed shape (C1 K5.c), and the seam is decided
// on the path's own points as the evaluator holds them, float64 from the package.

/// The square [-1, 1]^2 as the SDK writes it: four cubics, the last anchor the first point.
std::vector<std::uint8_t> sdk_square(bool close) {
  std::vector<V> verbs{V::MoveTo, V::CubicTo, V::CubicTo, V::CubicTo, V::CubicTo};
  if (close) verbs.push_back(V::Close);
  const double third = 1.0 / 3.0;
  return path_data(verbs, {-1, -1,                                                      //
                           -1 + 2 * third, -1, -1 + 4 * third, -1, 1, -1,               //
                           1, -1 + 2 * third, 1, -1 + 4 * third, 1, 1,                  //
                           1 - 2 * third, 1, 1 - 4 * third, 1, -1, 1,                   //
                           -1, 1 - 2 * third, -1, 1 - 4 * third, -1, -1});
}

TEST(DashClosure, ASquareWithoutItsCloseDashesAsWithIt) {
  // Pattern (2.5, 1) on the perimeter of 8: [0, 2.5], [3.5, 6] and [7, 8], the last one dash with
  // the first through the start corner. With the Close or without, the same geometry.
  std::optional<EvaluatedPath> drawn[2];
  for (int close = 0; close < 2; ++close) {
    Package s;
    S::DashT dash;
    dash.pattern = {2.5, 1.0};
    const auto i = dashed_path(s, sdk_square(close == 1), std::move(dash));
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    drawn[close] = geometry(e->evaluate(0), i);
  }
  EXPECT_EQ(std::count(drawn[0]->verbs.begin(), drawn[0]->verbs.end(), std::uint8_t(V::MoveTo)), 2);
  EXPECT_EQ(drawn[0]->verbs, drawn[1]->verbs);
  EXPECT_EQ(drawn[0]->points, drawn[1]->points);
}

TEST(DashClosure, TheSdksUnitSquareIsOneJoinedDashAcrossItsSeam) {
  // V3's scene (test_handles.py, test_a_dash_across_the_seam_of_a_closed_path_is_one_joined_dash):
  // set_points_as_corners([ORIGIN, RIGHT, UR, UP, ORIGIN]), four cubics and no Close, perimeter 4.
  // Pattern (2.5, 1): [0, 2.5] and [3.5, 4] meet at the start, one dash drawn as one run,
  // [MoveTo, Cubic x 4], as the square with its Close gives. The control, pattern (1, 1), crosses
  // no seam and is the same either way.
  auto square = [](bool close) {
    std::vector<V> verbs{V::MoveTo, V::CubicTo, V::CubicTo, V::CubicTo, V::CubicTo};
    if (close) verbs.push_back(V::Close);
    const double t = 1.0 / 3.0, u = 2.0 / 3.0;
    return path_data(verbs, {0, 0, t, 0, u, 0, 1, 0, 1, t, 1, u, 1, 1, u, 1, t, 1, 0, 1, 0, u, 0, t, 0, 0});
  };
  auto drawn = [&](bool close, std::vector<double> pattern) {
    Package s;
    S::DashT dash;
    dash.pattern = std::move(pattern);
    const auto i = dashed_path(s, square(close), std::move(dash));
    auto b = build(s);
    EXPECT_TRUE(b);
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    return geometry(e->evaluate(0), i);
  };
  const EvaluatedPath open = drawn(false, {2.5, 1.0}), closed = drawn(true, {2.5, 1.0});
  using U = std::uint8_t;
  EXPECT_EQ(open.verbs, (std::vector<U>{U(V::MoveTo), U(V::CubicTo), U(V::CubicTo), U(V::CubicTo), U(V::CubicTo)}));
  EXPECT_EQ(open.verbs, closed.verbs);
  EXPECT_EQ(open.points, closed.points);
  const EvaluatedPath a = drawn(false, {1, 1}), c = drawn(true, {1, 1});
  EXPECT_EQ(a.verbs, c.verbs);
  EXPECT_EQ(a.points, c.points);
}

TEST(DashClosure, AnExpressionPathIsClosedWhereItsEndsMeetAtThatInstant) {
  // A known difference from the SDK before K5.c (main's record of what renders differently): the
  // SDK decided an expression path's closure once, by expression identity or a learned alias, so
  // a subpath whose first and last points are two different expressions was open at every frame.
  // The evaluator decides on the points at each instant: here the last point, (t - 1, -1) with t
  // in seconds, meets the first, (0, -1), at t = 1 s only, and there the pattern's seam joins.
  Package s;
  const auto iv = s.frames(120);
  s.t().root = s.seq({iv});
  const E zero = s.b.constant(0), two = s.b.constant(2), m = s.b.constant(-1), one = s.b.constant(1);
  const E x = s.b.time() - 1.0;
  // (0, -1) -> (2, -1) -> (2, 1) -> (0, 1) -> (t - 1, -1): a perimeter of 8 at t = 1.
  const auto i = s.expr_path(0, path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::LineTo}),
                             {zero, m, two, m, two, one, zero, one, x, m});
  S::Path2DT& p = *s.pkg->composition->nodes[i]->kind.AsPath2D();
  p.dash = std::make_unique<S::DashT>();
  p.dash->pattern = {2.5, 1.0};
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  auto moves = [&](std::int64_t t) {
    const EvaluatedPath& g = geometry(e->evaluate(t), i);
    return std::count(g.verbs.begin(), g.verbs.end(), std::uint8_t(V::MoveTo));
  };
  EXPECT_EQ(moves(60 * s.frame), 2);  // t = 1 s: [3.5, 6], and [7, 8] joined to [0, 2.5]
  EXPECT_EQ(moves(30 * s.frame), 3);  // t = 0.5 s: the ends 0.5 apart, the seam's two dashes apart
}

}  // namespace
}  // namespace palladion::eval::test
