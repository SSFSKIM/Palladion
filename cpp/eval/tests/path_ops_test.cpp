// C3 V2's trim and dash on built packages (composite AD8): the evaluator draws a path's
// visible range and its dashes from the path's fields and animatable properties.
#include <gtest/gtest.h>

#include "palladion/ir/snapshot.h"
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
  // After the clip the whole square, closed, and the held result is the one path.
  const auto a = e->evaluate(12 * s.frame).nodes[i].geometry.path;
  const auto c = e->evaluate(14 * s.frame).nodes[i].geometry.path;
  EXPECT_EQ(a, c);
  EXPECT_EQ(a->verbs, (std::vector<std::uint8_t>{0, 1, 1, 1, 4}));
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
