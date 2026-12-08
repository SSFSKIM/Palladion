// What an item of a container is (src/layout.cpp's header): a typeset item set at its own
// scale with its baseline, an item measured under its constant base linear part, a turned or
// stretched text as a sized box, a Group as one item. Each expected box is derived from CSS's
// rules in the test, from the typeset sizes the build reports; lengths compare to 1e-5, the
// library's single precision at these sizes.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "layout_fixtures.h"
#include "palladion/eval/scene.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace jobs = palladion::daemon::jobs;
namespace jt = palladion::daemon::jobs::test;
namespace S = palladion::schema;

namespace {

constexpr double kTol = 1e-5;

// A w by h rectangle with its lower-left corner on its local origin.
std::vector<std::uint8_t> rectangle(double w, double h) {
  using V = S::PathVerb;
  return et::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {0, 0, w, 0, w, h, 0, h});
}

// A quarter turn about +Z as a Rotation quaternion (x, y, z, w).
S::ValueUnion quarter_turn() { return et::constant({0, 0, std::sqrt(0.5), std::sqrt(0.5)}); }

// A node's drawn bounds about the origin its box gives it: [x0, y0, x1, y1].
std::array<double, 4> about_origin(const ev::Bounds& drawn, const S::LayoutBox& box) {
  const double x = box.origin()->x(), y = box.origin()->y();
  return {drawn.min[0] - x, drawn.min[1] - y, drawn.max[0] - x, drawn.max[1] - y};
}

void expect_near(const std::array<double, 4>& got, const std::array<double, 4>& want) {
  for (int k = 0; k < 4; ++k) EXPECT_NEAR(got[k], want[k], kTol) << "bound " << k;
}

// A row aligned on baselines holds a text, an equation and a 2 by 2 square. CSS: each item's
// baseline lies b below its top (a typeset item's height above its baseline; the square has
// none and is aligned by its bottom edge, b = 2), the line's baseline lies A = max(b) below the
// row's top, and the row is as tall as the lowest bottom, A + max(depth, 0). The row is centred
// on its origin, so the shared baseline is at y = height / 2 - A.
TEST(LayoutItems, BaselineRowOfATextAnEquationAndAPath) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.25}), S::FlexAlign::Baseline);
  const std::uint32_t tx = jt::text(p, row, "Hxy");
  const std::uint32_t eq = jt::equation(p, row, "\\frac{a}{b}");
  const std::uint32_t sq = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  const std::uint64_t calls = jobs::typeset_calls();
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), calls + 2) << "one call to set the texts, one for the layout";
  const S::TypesetResult &t = *l->typeset(tx), &e = *l->typeset(eq);
  const double a = std::max({t.height(), e.height(), 2.0});
  const double height = a + std::max({t.depth(), e.depth(), 0.0});
  const double base = height / 2 - a;
  const S::LayoutBox &bt = *l->of(tx)[0], &be = *l->of(eq)[0], &bs = *l->of(sq)[0];
  EXPECT_NEAR(bt.origin()->y(), base, kTol);
  EXPECT_NEAR(be.origin()->y(), base, kTol);
  EXPECT_NEAR(bs.min()->y(), base, kTol) << "the square sits on the baseline by its bottom edge";
  EXPECT_NEAR(bt.baseline(), bt.origin()->y(), 1e-12);
  EXPECT_NEAR(be.baseline(), be.origin()->y(), 1e-12);
  EXPECT_EQ(bs.baseline(), bs.min()->y()) << "a box with no baseline reports its bottom edge";
  EXPECT_NEAR(bt.max()->y() - bt.min()->y(), t.height() + t.depth(), kTol);
  // Along the row: text, gap, equation, gap, square, centred.
  const double width = t.width() + e.width() + 2 + 2 * 0.25;
  EXPECT_NEAR(bt.min()->x(), -width / 2, kTol);
  EXPECT_NEAR(be.min()->x(), -width / 2 + t.width() + 0.25, kTol);
  EXPECT_NEAR(bs.max()->x(), width / 2, kTol);
}

// A text scaled 2 beside the same text unscaled, on baselines: it is set at its own scale, so
// its box is twice the typeset box and its baseline twice as far below its top. A = 2 height,
// the row is 2 (height + depth) tall, and both baselines sit at y = depth - height. The texts
// are not set again: each TypesetResult is the one the same text gets outside any container.
TEST(LayoutItems, UniformlyScaledTextIsSetAtItsScale) {
  auto scene = [](bool contained) {
    et::Package p;
    const std::uint32_t parent = contained ? jt::flex(p, 0, et::constant({0}), S::FlexAlign::Baseline) : 0;
    jt::text(p, parent, "Ag");
    const std::uint32_t big = jt::text(p, parent, "Ag");
    p.base(big, S::PropertyId::Scale, et::constant({2, 2, 1}));
    p.t().root = p.seq({p.frames(1)});
    return p;
  };
  et::Package p = scene(true), alone = scene(false);
  const std::uint32_t small = 2, big = 3;
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  auto la = jt::build(alone, d);
  ASSERT_TRUE(la) << et::messages(d);
  const S::TypesetResult& t = *l->typeset(small);
  for (const std::uint32_t i : {small, big}) {
    const S::TypesetResult &in = *l->typeset(i), &out = *la->typeset(i - 1);
    EXPECT_EQ(in.width(), out.width());
    EXPECT_EQ(in.height(), out.height());
    EXPECT_EQ(in.depth(), out.depth());
    const auto bytes = [](const jt::Laid& x, const S::TypesetResult& r) {
      const auto s = x.c->resource(r.outlines()->index());
      return std::vector<std::uint8_t>(s.begin(), s.end());
    };
    EXPECT_EQ(bytes(*l, in), bytes(*la, out)) << "node " << i << "'s outlines";
  }
  const S::LayoutBox &bs = *l->of(small)[0], &bb = *l->of(big)[0];
  EXPECT_NEAR(bb.max()->x() - bb.min()->x(), 2 * t.width(), kTol);
  EXPECT_NEAR(bb.max()->y() - bb.min()->y(), 2 * (t.height() + t.depth()), kTol);
  EXPECT_NEAR(bs.origin()->y(), t.depth() - t.height(), kTol);
  EXPECT_NEAR(bb.origin()->y(), t.depth() - t.height(), kTol);
  EXPECT_NEAR(bb.max()->y(), t.height() + t.depth(), kTol);
  EXPECT_NEAR(bb.baseline(), bb.origin()->y(), 1e-12);
  // Drawn, the scaled text is the plain one scaled 2 about the origin written for it. (A text's
  // ink is not its typeset box: glyphs reach past the box, as they do past a CSS line box.)
  auto ev = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(ev) << et::messages(d);
  const auto s = ev->evaluate(0);
  const auto ink = about_origin(s.nodes[small].bounds, bs);
  expect_near(about_origin(s.nodes[big].bounds, bb), {2 * ink[0], 2 * ink[1], 2 * ink[2], 2 * ink[3]});
}

// A square scaled 2 takes a 4 by 4 box with its origin at the centre. A 3 by 1 rectangle whose
// origin is its lower-left corner, turned a quarter (Angle pi/2), covers x in [-1, 0] and
// y in [0, 3]: a 1 by 3 box with the origin 1 from its left and at its bottom. In a centred
// row (gap 0, align center) the boxes are [-2.5, 1.5] x [-2, 2] and [1.5, 2.5] x [-1.5, 1.5].
TEST(LayoutItems, PathIsMeasuredUnderItsConstantScaleAndTurn) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t sq = p.path(row, et::unit_square());
  p.base(sq, S::PropertyId::Scale, et::constant({2, 2, 1}));
  const std::uint32_t r = p.path(row, rectangle(3, 1));
  p.base(r, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::LayoutBox &bs = *l->of(sq)[0], &br = *l->of(r)[0];
  EXPECT_NEAR(bs.min()->x(), -2.5, kTol);
  EXPECT_NEAR(bs.max()->x(), 1.5, kTol);
  EXPECT_NEAR(bs.min()->y(), -2, kTol);
  EXPECT_NEAR(bs.origin()->x(), -0.5, kTol);
  EXPECT_NEAR(bs.origin()->y(), 0, kTol);
  EXPECT_NEAR(br.min()->x(), 1.5, kTol);
  EXPECT_NEAR(br.max()->x(), 2.5, kTol);
  EXPECT_NEAR(br.min()->y(), -1.5, kTol);
  EXPECT_NEAR(br.max()->y(), 1.5, kTol);
  EXPECT_NEAR(br.origin()->x(), 2.5, kTol);
  EXPECT_NEAR(br.origin()->y(), -1.5, kTol);
  EXPECT_EQ(br.baseline(), br.min()->y());
  // Drawn, each path is exactly its box: the evaluator composes the origin, then the node's
  // own turn and scale about its local origin.
  auto ev = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(ev) << et::messages(d);
  const auto s = ev->evaluate(0);
  for (const auto& [node, box] : {std::pair{sq, &bs}, std::pair{r, &br}}) {
    EXPECT_NEAR(s.nodes[node].bounds.min[0], box->min()->x(), kTol);
    EXPECT_NEAR(s.nodes[node].bounds.min[1], box->min()->y(), kTol);
    EXPECT_NEAR(s.nodes[node].bounds.max[0], box->max()->x(), kTol);
    EXPECT_NEAR(s.nodes[node].bounds.max[1], box->max()->y(), kTol);
  }
}

// On baselines: a plain text, the same text turned a quarter (Rotation about +Z), mirrored
// (Scale -1, 1, 1) and scaled below the interface's range (1e-6, uniform), and a mirrored
// equation that has a depth. All but the first are sized boxes with no baseline, aligned by
// their bottom edges. Turned, the typeset box [0, w] x [-d, h] covers x in [-h, d], y in [0, w]:
// (h + d) by w, the origin h from the left and at the bottom. Mirrored it covers x in [-w, 0],
// y in [-d, h]: the origin w from the left and h below the top, so its bottom edge, not its
// baseline, is on the line, and the equation's baseline sits its depth above the line.
// A = max(w, h + d, h, h_eq + d_eq); the row is A + d tall (the plain text's depth hangs below
// the line), and the line is at (A + d) / 2 - A.
TEST(LayoutItems, TurnedOrMirroredTextIsASizedBoxWithoutBaseline) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Baseline);
  const std::uint32_t plain = jt::text(p, row, "Ag");
  const std::uint32_t turned = jt::text(p, row, "Ag");
  p.base(turned, S::PropertyId::Rotation, quarter_turn());
  const std::uint32_t mirrored = jt::text(p, row, "Ag");
  p.base(mirrored, S::PropertyId::Scale, et::constant({-1, 1, 1}));
  const std::uint32_t tiny = jt::text(p, row, "Ag");
  p.base(tiny, S::PropertyId::Scale, et::constant({1e-6, 1e-6, 1}));
  const std::uint32_t eq = jt::equation(p, row, "y_1");
  p.base(eq, S::PropertyId::Scale, et::constant({-1, 1, 1}));
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::TypesetResult& t = *l->typeset(plain);
  const double w = t.width(), h = t.height(), dp = t.depth();
  const S::TypesetResult& te = *l->typeset(eq);
  ASSERT_GT(te.depth(), 0);
  const double a = std::max({w, h + dp, h, te.height() + te.depth()});
  const double line = (a + dp) / 2 - a;
  const S::LayoutBox &bp = *l->of(plain)[0], &bt = *l->of(turned)[0], &bm = *l->of(mirrored)[0],
                     &bn = *l->of(tiny)[0], &be = *l->of(eq)[0];
  EXPECT_NEAR(be.min()->y(), line, kTol);
  EXPECT_NEAR(be.origin()->y(), line + te.depth(), kTol);
  EXPECT_NEAR(bp.origin()->y(), line, kTol);
  EXPECT_NEAR(bt.min()->y(), line, kTol);
  EXPECT_NEAR(bm.min()->y(), line, kTol);
  EXPECT_NEAR(bn.min()->y(), line, kTol);
  EXPECT_NEAR(bt.max()->x() - bt.min()->x(), h + dp, kTol);
  EXPECT_NEAR(bt.max()->y() - bt.min()->y(), w, kTol);
  EXPECT_NEAR(bt.origin()->x(), bt.min()->x() + h, kTol);
  EXPECT_NEAR(bt.origin()->y(), bt.min()->y(), kTol);
  EXPECT_NEAR(bm.max()->x() - bm.min()->x(), w, kTol);
  EXPECT_NEAR(bm.origin()->x(), bm.min()->x() + w, kTol);
  EXPECT_NEAR(bm.origin()->y(), bm.max()->y() - h, kTol);
  EXPECT_NEAR(bn.max()->x() - bn.min()->x(), 1e-6 * w, kTol);
  for (const S::LayoutBox* b : {&bt, &bm, &bn, &be}) EXPECT_EQ(b->baseline(), b->min()->y()) << "node " << b->node();
  // Drawn about the origins written: the plain text's ink [x0, x1] x [y0, y1] turned is
  // [-y1, -y0] x [x0, x1], and mirrored [-x1, -x0] x [y0, y1].
  auto ev = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(ev) << et::messages(d);
  const auto s = ev->evaluate(0);
  const auto ink = about_origin(s.nodes[plain].bounds, bp);
  expect_near(about_origin(s.nodes[turned].bounds, bt), {-ink[3], ink[0], -ink[1], ink[2]});
  expect_near(about_origin(s.nodes[mirrored].bounds, bm), {-ink[2], ink[1], -ink[0], ink[3]});
}

// A scale that is an expression of time acts on top of the layout and takes no room: the
// square keeps its 2 by 2 box and one pose. A scale that is an expression with no time in it is
// Constant by the validator's binding times, and measured: 2 * 1.5 = 3, a 6 by 6 box.
TEST(LayoutItems, OnlyAConstantBaseIsMeasured) {
  et::Package p;
  const ev::E grow = 1.0 + p.b.time();
  const ev::E three = 2.0 * p.b.constant(1.5);
  const ev::E one = p.b.constant(1.0);
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t timed = p.path(row, et::unit_square());
  p.base(timed, S::PropertyId::Scale, et::expr({grow.id, grow.id, one.id}));
  const std::uint32_t fixed = p.path(row, et::unit_square());
  p.base(fixed, S::PropertyId::Scale, et::expr({three.id, three.id, one.id}));
  p.t().root = p.seq({p.frames(10)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  ASSERT_EQ(l->of(timed).size(), 1u);
  const S::LayoutBox &bt = *l->of(timed)[0], &bf = *l->of(fixed)[0];
  EXPECT_NEAR(bt.max()->x() - bt.min()->x(), 2, kTol);
  EXPECT_NEAR(bt.max()->y() - bt.min()->y(), 2, kTol);
  EXPECT_NEAR(bf.max()->x() - bf.min()->x(), 6, kTol);
  EXPECT_NEAR(bf.max()->y() - bf.min()->y(), 6, kTol);
  EXPECT_NEAR(bt.min()->x(), -4, kTol);
  EXPECT_NEAR(bf.origin()->x(), 1, kTol);
}

// A Group of a 2 by 2 square and its label, shifted 1.5 below the group's origin, is one item:
// the box over the square [-1, 1]^2 and the label's typeset box [0, w] x [-1.5 - d, -1.5 + h].
// Scaled 2, the same group takes twice that box. The group's own shift (0.5, 0) is not
// measured: it offsets the drawn group from its slot.
TEST(LayoutItems, GroupIsOneItemOverItsSubtree) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  auto labelled = [&](double scale) {
    const std::uint32_t g = p.group(row);
    p.base(g, S::PropertyId::Translation, et::constant({0.5, 0, 0}));
    p.base(g, S::PropertyId::Scale, et::constant({scale, scale, 1}));
    const std::uint32_t sq = p.path(g, et::unit_square());
    const std::uint32_t label = jt::text(p, g, "label");
    p.base(label, S::PropertyId::Translation, et::constant({0, -1.5, 0}));
    return std::tuple{g, sq, label};
  };
  const auto [g1, sq1, label1] = labelled(1);
  const auto [g2, sq2, label2] = labelled(2);
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_TRUE(l->of(sq1).empty() && l->of(label1).empty()) << "what is inside a group item has no box";
  const S::TypesetResult& t = *l->typeset(label1);
  const double x0 = -1, x1 = std::max(1.0, t.width()), y0 = std::min(-1.0, -1.5 - t.depth()),
               y1 = std::max(1.0, -1.5 + t.height());
  const S::LayoutBox &b1 = *l->of(g1)[0], &b2 = *l->of(g2)[0];
  EXPECT_NEAR(b1.max()->x() - b1.min()->x(), x1 - x0, kTol);
  EXPECT_NEAR(b1.max()->y() - b1.min()->y(), y1 - y0, kTol);
  EXPECT_NEAR(b1.origin()->x(), b1.min()->x() - x0, kTol);
  EXPECT_NEAR(b1.origin()->y(), b1.max()->y() - y1, kTol);
  EXPECT_NEAR(b2.max()->x() - b2.min()->x(), 2 * (x1 - x0), kTol);
  EXPECT_NEAR(b2.max()->y() - b2.min()->y(), 2 * (y1 - y0), kTol);
  EXPECT_NEAR(b2.origin()->x(), b2.min()->x() - 2 * x0, kTol);
  EXPECT_NEAR(b2.min()->x() - b1.max()->x(), 0.5, kTol);
  EXPECT_EQ(b2.baseline(), b2.min()->y());
  // Drawn: the scaled group's square spans [-2, 2] about the group's origin, which the
  // evaluator puts at the box's origin plus the group's own shift.
  auto ev = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(ev) << et::messages(d);
  const auto s = ev->evaluate(0);
  EXPECT_NEAR(s.nodes[sq2].bounds.min[0], b2.origin()->x() + 0.5 - 2, kTol);
  EXPECT_NEAR(s.nodes[sq2].bounds.max[1], b2.origin()->y() + 2, kTol);
  EXPECT_NEAR(s.nodes[sq1].bounds.min[0], b1.min()->x() + 0.5, kTol) << "the square is the group's left edge";
}

}  // namespace
