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

// Each ASCII letter in these texts occupies one byte and has one item.
std::uint32_t letter(et::Package& p, std::uint32_t text, std::uint32_t byte) {
  S::GlyphT g;
  g.source_start = byte;
  g.source_end = byte + 1;
  S::NodeKindUnion k;
  k.Set(std::move(g));
  const auto n = p.add(std::move(k), text, "Glyph");
  p.pkg->composition->nodes[n]->key = "letter" + std::to_string(n);
  return n;
}

// An H's control box is its ink box. Move it off the typeset origin and scale
// its parent: the evaluator must put the ink exactly into the slot in both cases.
TEST(LayoutItems, PlacedGlyphIsMeasuredDirectlyAndInAGroup) {
  for (const bool grouped : {false, true}) {
    SCOPED_TRACE(grouped);
    et::Package p;
    const auto row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Baseline);
    const auto parent = grouped ? p.group(row) : row;
    const auto text = jt::text(p, parent, "H");
    p.base(text, S::PropertyId::Scale, et::constant({2, 2, 1}));
    const auto glyph = letter(p, text, 0);
    p.base(glyph, S::PropertyId::Translation, et::constant({-3, -1, 0}));
    const auto neighbour = jt::equation(p, row, "x");
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    auto l = jt::build(p, d);
    ASSERT_TRUE(l) << et::messages(d);
    auto evaluator = ev::SceneEvaluator::create(*l->c, d);
    ASSERT_TRUE(evaluator) << et::messages(d);
    const auto frame = evaluator->evaluate(0);
    const auto& ink = frame.nodes[glyph].bounds;
    const auto& slot = *l->of(grouped ? parent : text)[0];
    expect_near({slot.min()->x(), slot.min()->y(), slot.max()->x(), slot.max()->y()},
                {ink.min[0], ink.min[1], ink.max[0], ink.max[1]});
    if (!grouped) {
      EXPECT_NEAR(slot.baseline(), slot.origin()->y() - 2, kTol);
      EXPECT_NEAR(slot.baseline(), l->of(neighbour)[0]->baseline(), kTol);
    }
  }
}

// Visibility, like opacity, does not collapse layout. An empty choice
// has no geometry; the other glyph takes only its chosen item's room.
TEST(LayoutItems, APlacedGlyphTakesItsChosenInkEvenWhenInvisible) {
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0}));
  const auto text = jt::text(p, row, "HHH");
  const auto glyph = letter(p, text, 0);
  p.pkg->composition->nodes[glyph]->kind.AsGlyph()->alternates.emplace_back(1, 2, 0, 0xffffffff);
  p.base(glyph, S::PropertyId::Choice, et::constant({1}));
  p.base(glyph, S::PropertyId::Visible, et::constant({0}));
  p.base(glyph, S::PropertyId::Scale, et::constant({2, 2, 1}));  // about the second H's pen
  p.base(glyph, S::PropertyId::Translation, et::constant({-2, 0, 0}));
  const auto empty = letter(p, text, 2);
  p.base(empty, S::PropertyId::Choice, et::constant({-1}));
  p.base(empty, S::PropertyId::Translation, et::constant({3, 0, 0}));
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  auto evaluator = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(evaluator) << et::messages(d);
  const auto frame = evaluator->evaluate(0);
  const auto& ink = frame.nodes[glyph].bounds;
  const auto& slot = *l->of(text)[0];
  EXPECT_NEAR(slot.min()->x(), ink.min[0], kTol);
  EXPECT_NEAR(slot.max()->x(), ink.max[0], kTol);
}

// A time expression is not a static placement. Even declared glyphs keep the
// original typeset box when nothing moves them at their constant base.
TEST(LayoutItems, OnlyAConstantGlyphPlacementChangesTheBox) {
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0}));
  const auto text = jt::text(p, row, "H");
  const auto glyph = letter(p, text, 0);
  const auto zero = p.b.constant(0.0);
  p.base(glyph, S::PropertyId::Translation, et::expr({(5.0 + p.b.time()).id, zero.id, zero.id}));
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const auto& box = *l->of(text)[0];
  EXPECT_EQ(box.origin()->x(), box.min()->x());
  EXPECT_EQ(box.origin()->y(), box.baseline());
  EXPECT_NEAR(box.max()->x() - box.min()->x(), l->typeset(text)->width(), kTol);
}

// A glyph placed by a tracker nothing animates is measured where it is drawn. A tracker that
// moves takes no part in the layout. Neither is refused: the script built before its glyphs
// were measured.
TEST(LayoutItems, AGlyphPlacedByAStillTrackerIsMeasuredWhereItIsDrawn) {
  for (const bool tweened : {false, true})
    for (const bool grouped : {false, true}) {
      SCOPED_TRACE(std::string(tweened ? "tweened" : "still") + (grouped ? " in a group" : " as an item"));
      et::Package p;
      S::NodeKindUnion k;
      k.Set(S::TrackerT{});
      const auto tracker = p.add(std::move(k), 0, "Tracker");
      p.base(tracker, S::PropertyId::Value, et::constant({5, 0}));
      const auto iv = p.frames(10);
      p.t().root = p.seq({p.frames(1), iv});
      if (tweened) p.tween(tracker, S::PropertyId::Value, iv, et::from_current(), et::constant({7, 0}));
      auto r = std::make_unique<S::ReadT>();
      r->node = tracker;
      r->channel = S::ReadChannel::Property;
      r->property = S::PropertyId::Value;
      p.pkg->composition->reads.push_back(std::move(r));
      const auto row = jt::flex(p, 0, et::constant({0}));
      const auto item = grouped ? p.group(row) : row;
      const auto text = jt::text(p, item, "H");
      const auto glyph = letter(p, text, 0);
      const auto zero = p.b.constant(0.0);
      p.base(glyph, S::PropertyId::Translation, et::expr({p.b.read(0).id, zero.id, zero.id}));
      ir::Diagnostics d;
      auto l = jt::build(p, d);
      ASSERT_TRUE(l) << et::messages(d);
      auto evaluator = ev::SceneEvaluator::create(*l->c, d);
      ASSERT_TRUE(evaluator) << et::messages(d);
      const auto frame = evaluator->evaluate(0);
      const auto& ink = frame.nodes[glyph].bounds;
      const auto& slot = *l->of(grouped ? item : text)[0];
      if (tweened) {
        EXPECT_NEAR(slot.max()->x() - slot.min()->x(), l->typeset(text)->width(), kTol);
      } else {
        EXPECT_NEAR(slot.min()->x(), ink.min[0], kTol);
        EXPECT_NEAR(slot.max()->x(), ink.max[0], kTol);
      }
    }
}

// What hangs on a glyph beneath a group is drawn at the chosen item's origin, not at the text's.
TEST(LayoutItems, APathBeneathAGroupedGlyphIsMeasuredAtTheGlyph) {
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0}));
  const auto group = p.group(row);
  const auto text = jt::text(p, group, "HHH");
  const std::array letters{letter(p, text, 0), letter(p, text, 1), letter(p, text, 2)};
  const auto glyph = letters[2];
  p.base(glyph, S::PropertyId::Translation, et::constant({4, 0, 0}));
  const auto square = p.path(glyph, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  auto evaluator = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(evaluator) << et::messages(d);
  const auto frame = evaluator->evaluate(0);
  auto drawn = frame.nodes[square].bounds;
  for (const auto g : letters)
    for (int i = 0; i < 2; ++i) {
      drawn.min[i] = std::min(drawn.min[i], frame.nodes[g].bounds.min[i]);
      drawn.max[i] = std::max(drawn.max[i], frame.nodes[g].bounds.max[i]);
    }
  const auto& slot = *l->of(group)[0];
  expect_near({slot.min()->x(), slot.min()->y(), slot.max()->x(), slot.max()->y()},
              {drawn.min[0], drawn.min[1], drawn.max[0], drawn.max[1]});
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

// A path of several drawings takes the room of the one it shows at rest, and none where that is none (what a change of
// shape draws beside a letter while it plays): the group's box is its square's, or the square's with the far one.
TEST(LayoutItems, APathOfSeveralDrawingsTakesTheRoomOfTheOneItShowsAtRest) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.0}));
  const auto of = [&](double choice) {
    const std::uint32_t g = p.group(row);
    p.path(g, et::unit_square());
    std::vector<S::PathSourceUnion> one(1);
    S::PathResourceT r;
    r.data = std::make_unique<S::ResourceRef>(p.ref(et::unit_square()));
    one[0].Set(std::move(r));
    const std::uint32_t other = p.path_switch(g, std::move(one));
    p.base(other, S::PropertyId::Translation, et::constant({3, 0, 0}));
    p.base(other, S::PropertyId::Choice, et::constant({choice}));
    return g;
  };
  const std::uint32_t off = of(0), on = of(1);
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::LayoutBox &a = *l->of(off)[0], &b = *l->of(on)[0];
  EXPECT_NEAR(a.max()->x() - a.min()->x(), 2, kTol);
  EXPECT_NEAR(b.max()->x() - b.min()->x(), 5, kTol);
}

// A nested container's own constant uniform scale changes the room it takes: an inner row
// scaled 2, holding one 2 by 2 square, takes a 4 by 4 slot in a gapless row beside a square:
// 6 wide in all, so its box is [-3, 1] x [-2, 2] with the origin at its centre (-1, 0), and the
// square beside it [1, 3]. Inside it the square's box is in the inner row's own coordinates,
// [-1, 1]^2, and the evaluator, which applies the row's scale, draws it on the row's box.
// The blur of an item, beside it in the row: it has no box and takes no place.
TEST(LayoutItems, AWholePictureIsNoItem) {
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0.5}));
  const auto ink = p.path(row, rectangle(1, 1));
  p.pkg->composition->nodes[ink]->part = S::Part::Source;
  p.whole_picture(row, p.soft_picture(ink, {0.1, 0.1}));
  const auto next = p.path(row, rectangle(1, 1));
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  const auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_NEAR(l->of(next)[0]->min()->x() - l->of(ink)[0]->max()->x(), 0.5, kTol);
}

TEST(LayoutItems, NestedContainerTakesTheRoomOfItsScale) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t inner = jt::flex(p, row, et::constant({0}));
  p.base(inner, S::PropertyId::Scale, et::constant({2, 2, 2}));
  const std::uint32_t a = p.path(inner, et::unit_square());
  const std::uint32_t b = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::LayoutBox &bi = *l->of(inner)[0], &ba = *l->of(a)[0], &bb = *l->of(b)[0];
  EXPECT_NEAR(bi.min()->x(), -3, kTol);
  EXPECT_NEAR(bi.max()->x(), 1, kTol);
  EXPECT_NEAR(bi.min()->y(), -2, kTol);
  EXPECT_NEAR(bi.max()->y(), 2, kTol);
  EXPECT_NEAR(bi.origin()->x(), -1, kTol);
  EXPECT_NEAR(bi.origin()->y(), 0, kTol);
  EXPECT_NEAR(bb.min()->x(), 1, kTol);
  EXPECT_NEAR(bb.max()->x(), 3, kTol);
  EXPECT_NEAR(ba.min()->x(), -1, kTol);
  EXPECT_NEAR(ba.max()->x(), 1, kTol);
  EXPECT_NEAR(ba.origin()->x(), 0, kTol);
  auto ev = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(ev) << et::messages(d);
  const auto s = ev->evaluate(0);
  EXPECT_NEAR(s.nodes[a].bounds.min[0], -3, kTol);
  EXPECT_NEAR(s.nodes[a].bounds.max[0], 1, kTol);
  EXPECT_NEAR(s.nodes[a].bounds.min[1], -2, kTol);
  EXPECT_NEAR(s.nodes[a].bounds.max[1], 2, kTol);
  EXPECT_NEAR(s.nodes[b].bounds.min[0], 1, kTol);
}

// Scales multiply down the tree. Inner row B, scaled 3, holds a 2 by 2 square: 6 by 6 in A.
// A, scaled 2, holds B, a gap of 0.5 and a square: 8.5 by 6 in its own coordinates, 17 by 12 in
// the outer row, beside a square: 19 wide. So A's box is [-9.5, 7.5] x [-6, 6] (origin (-1, 0));
// in A's coordinates B's box is [-4.25, 1.75] x [-3, 3] (origin (-1.25, 0)) and A's square
// [2.25, 4.25]; in B's, its square is [-1, 1]^2. Drawn, B's square is -1 + 2 (-1.25 + 3 [-1, 1])
// = [-9.5, 2.5] by [-6, 6]: on A's box at the left, top and bottom.
TEST(LayoutItems, ScaledRowInsideAScaledRow) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t a = jt::flex(p, row, et::constant({0.5}));
  p.base(a, S::PropertyId::Scale, et::constant({2, 2, 2}));
  const std::uint32_t b = jt::flex(p, a, et::constant({0}));
  p.base(b, S::PropertyId::Scale, et::constant({3, 3, 3}));
  const std::uint32_t bs = p.path(b, et::unit_square());
  const std::uint32_t as = p.path(a, et::unit_square());
  const std::uint32_t rs = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const auto box = [&](std::uint32_t n, std::array<double, 6> want) {  // min, max, origin
    const S::LayoutBox& x = *l->of(n)[0];
    const double got[6] = {x.min()->x(), x.min()->y(), x.max()->x(), x.max()->y(), x.origin()->x(), x.origin()->y()};
    for (int k = 0; k < 6; ++k) EXPECT_NEAR(got[k], want[std::size_t(k)], kTol) << "node " << n << ", value " << k;
  };
  box(a, {-9.5, -6, 7.5, 6, -1, 0});
  box(rs, {7.5, -1, 9.5, 1, 8.5, 0});
  box(b, {-4.25, -3, 1.75, 3, -1.25, 0});
  box(as, {2.25, -1, 4.25, 1, 3.25, 0});
  box(bs, {-1, -1, 1, 1, 0, 0});
  auto ev = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(ev) << et::messages(d);
  const auto s = ev->evaluate(0);
  EXPECT_NEAR(s.nodes[bs].bounds.min[0], -9.5, kTol);
  EXPECT_NEAR(s.nodes[bs].bounds.max[0], 2.5, kTol);
  EXPECT_NEAR(s.nodes[bs].bounds.min[1], -6, kTol);
  EXPECT_NEAR(s.nodes[bs].bounds.max[1], 6, kTol);
}

// A nested container turned, stretched or mirrored is refused, naming it (a named limit).
TEST(LayoutItems, NestedContainerUnderATurnStretchOrMirrorIsRefused) {
  const std::pair<S::PropertyId, std::vector<double>> cases[] = {
      {S::PropertyId::Angle, {std::numbers::pi / 2}},
      {S::PropertyId::Scale, {2, 1, 1}},
      {S::PropertyId::Scale, {-1, 1, 1}},
  };
  for (const auto& [property, value] : cases) {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    const std::uint32_t inner = jt::flex(p, row, et::constant({0}));
    p.base(inner, property, et::constant(value));
    p.path(inner, et::unit_square());
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    EXPECT_FALSE(jt::build(p, d));
    const std::string m = et::messages(d);
    EXPECT_NE(m.find("LAYOUT_UNSUPPORTED: Flex (node " + std::to_string(inner) + "): a container nested in another"),
              std::string::npos)
        << m;
  }
}

// A shadow of an item (a whole SoftPicture in the item's group) takes no room, so where its turn and size are read from the
// scene, as they are of a shadow that falls the same way whatever its object does, nothing is refused.
TEST(LayoutItems, AShadowTakesNoRoomAndMayFollowTheScene) {
  et::Package p;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t tracker = p.add(std::move(k), 0, "Tracker");
  p.t().root = p.seq({p.frames(5)});
  p.base(tracker, S::PropertyId::Value, et::constant({2, 0}));
  auto r = std::make_unique<S::ReadT>();
  r->node = tracker;
  r->channel = S::ReadChannel::Property;
  r->property = S::PropertyId::Value;
  p.pkg->composition->reads.push_back(std::move(r));
  const ev::E v = p.b.read(0);
  const std::uint32_t item = p.group(jt::flex(p, 0, et::constant({0})));
  const std::uint32_t sq = p.path(item, et::unit_square());
  const std::uint32_t shadow = p.whole_picture(item, p.soft_picture(sq, {.1, .1}, true, false, item));
  p.base(shadow, S::PropertyId::Scale, et::expr({v.id, v.id, p.b.constant(1.0).id}));
  p.base(shadow, S::PropertyId::Angle, et::expr({v.id}));
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_NEAR(l->of(item)[0]->max()->x() - l->of(item)[0]->min()->x(), 2, kTol);
}

// A base value read from the scene is measured by its binding time through the read (the
// validator's facts carried through reads): a scale that reads a tweened tracker, or one that
// follows time, varies, takes no room (a 2 by 2 box) and builds; one that reads a
// tracker nothing animates is Constant, but the build cannot evaluate a read before layout, so
// it is refused, naming the node and the property, rather than measured at 1 and drawn at
// another size. The same holds for a path inside a group item.
TEST(LayoutItems, SceneReadIsMeasuredByItsBindingTime) {
  enum class Tracker { Still, Tweened, Timed };
  for (const Tracker how : {Tracker::Still, Tracker::Tweened, Tracker::Timed})
    for (const bool grouped : {false, true}) {
      SCOPED_TRACE(std::to_string(int(how)) + (grouped ? " in a group" : " as an item"));
      et::Package p;
      S::NodeKindUnion k;
      k.Set(S::TrackerT{});
      const std::uint32_t tracker = p.add(std::move(k), 0, "Tracker");
      const std::uint32_t iv = p.frames(10);
      p.t().root = p.seq({p.frames(5), iv});
      if (how == Tracker::Timed) {
        p.base(tracker, S::PropertyId::Value, et::expr({p.b.time().id, p.b.constant(0.0).id}));
      } else {
        p.base(tracker, S::PropertyId::Value, et::constant({2, 0}));
        if (how == Tracker::Tweened) p.tween(tracker, S::PropertyId::Value, iv, et::from_current(), et::constant({3, 0}));
      }
      auto r = std::make_unique<S::ReadT>();
      r->node = tracker;
      r->channel = S::ReadChannel::Property;
      r->property = S::PropertyId::Value;
      p.pkg->composition->reads.push_back(std::move(r));
      const ev::E v = p.b.read(0);
      const ev::E one = p.b.constant(1.0);
      const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
      const std::uint32_t item = grouped ? p.group(row) : row;
      const std::uint32_t sq = p.path(item, et::unit_square());
      p.base(sq, S::PropertyId::Scale, et::expr({v.id, v.id, one.id}));
      ir::Diagnostics d;
      auto l = jt::build(p, d);
      if (how == Tracker::Still) {
        EXPECT_FALSE(l);
        const std::string m = et::messages(d);
        EXPECT_NE(m.find("LAYOUT_UNSUPPORTED: Path (node " + std::to_string(sq) +
                         "): its base Scale is constant but read from the scene"),
                  std::string::npos)
            << m;
        continue;
      }
      ASSERT_TRUE(l) << et::messages(d);
      const S::LayoutBox& b = *l->of(grouped ? item : sq)[0];
      EXPECT_NEAR(b.max()->x() - b.min()->x(), 2, kTol);
      EXPECT_NEAR(b.max()->y() - b.min()->y(), 2, kTol);
    }
}

// A nested container must be a positive uniform scale in all three axes: turned 60 degrees
// about X with scale (1, 2, 1), its plane alone looks like scale 1, but its subtree's depth
// would be drawn into the row. Refused.
TEST(LayoutItems, NestedContainerTiltedOutOfThePlaneIsRefused) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t inner = jt::flex(p, row, et::constant({0}));
  p.base(inner, S::PropertyId::Rotation, et::constant({std::sin(std::numbers::pi / 6), 0, 0, std::cos(std::numbers::pi / 6)}));
  p.base(inner, S::PropertyId::Scale, et::constant({1, 2, 1}));
  p.path(inner, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  EXPECT_FALSE(jt::build(p, d));
  const std::string m = et::messages(d);
  EXPECT_NE(m.find("LAYOUT_UNSUPPORTED: Flex (node " + std::to_string(inner) + "): a container nested in another"),
            std::string::npos)
      << m;
}

// A scale component that is not a number is no uniform scale: std::max and a `> tol` test both
// let a NaN through, so the tests are written to fail on one. A nested container whose constant
// scale evaluates to (1, sqrt(-1), 1) is refused, and a text under such a scale has no baseline.
TEST(LayoutItems, AScaleThatIsNotANumberIsNoUniformScale) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t inner = jt::flex(p, row, et::constant({0}));
  const ev::E one = p.b.constant(1.0);
  const ev::E nan = ev::sqrt(p.b.constant(-1.0));
  p.base(inner, S::PropertyId::Scale, et::expr({one.id, nan.id, one.id}));
  p.path(inner, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  EXPECT_FALSE(jt::build(p, d));
  const std::string m = et::messages(d);
  EXPECT_NE(m.find("Flex (node " + std::to_string(inner) + ")"), std::string::npos) << m;
}

// The product of nested scales from the root container down stays within 2^-16 to 2^16, the
// typesetting interface's range for a scale. Refused, naming the first container whose product
// leaves the range and the product: two scales of 1e-200 (whose product is 0; the outer one
// already leaves it), 1e-10 alone, and 2^-10 inside 2^-10, each in range but 2^-20 together.
// A product just inside each end lays out: 2^16 makes a 2-unit square's row 2^17 wide, and 2^-8
// inside 2^-8 makes it 2^-15 wide, the square keeping its [-1, 1] box in its own row.
TEST(LayoutItems, ProductOfNestedScalesIsBounded) {
  struct Case {
    std::vector<double> scales;  // from the outermost nested container in
    int refused;                 // index of the container refused, or -1 where it lays out
  };
  for (const Case& c : {Case{{1e-200, 1e-200}, 0}, Case{{1e-10}, 0}, Case{{1.0 / 1024, 1.0 / 1024}, 1},
                        Case{{65536}, -1}, Case{{1.0 / 256, 1.0 / 256}, -1}}) {
    SCOPED_TRACE(c.scales.size() == 2 ? std::to_string(c.scales[0]) + " twice" : std::to_string(c.scales[0]));
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    std::vector<std::uint32_t> nested;
    std::uint32_t parent = row;
    for (const double s : c.scales) {
      parent = jt::flex(p, parent, et::constant({0}));
      p.base(parent, S::PropertyId::Scale, et::constant({s, s, s}));
      nested.push_back(parent);
    }
    const std::uint32_t sq = p.path(parent, et::unit_square());
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    auto l = jt::build(p, d);
    if (c.refused >= 0) {
      EXPECT_FALSE(l);
      const std::string m = et::messages(d);
      EXPECT_NE(m.find("LAYOUT_UNSUPPORTED: Flex (node " + std::to_string(nested[std::size_t(c.refused)]) +
                       "): the scales of this container and of the nested containers above it multiply to "),
                std::string::npos)
          << m;
      EXPECT_NE(m.find("2^-16 to 2^16"), std::string::npos) << m;
      continue;
    }
    ASSERT_TRUE(l) << et::messages(d);
    double product = 1;
    for (const double s : c.scales) product *= s;
    const S::LayoutBox& outer = *l->of(nested.front())[0];
    EXPECT_NEAR((outer.max()->x() - outer.min()->x()) / (2 * product), 1, 1e-6);
    const S::LayoutBox& b = *l->of(sq)[0];
    EXPECT_NEAR(b.min()->x(), -1, 1e-5);
    EXPECT_NEAR(b.max()->x(), 1, 1e-5);
    EXPECT_NEAR(b.max()->y(), 1, 1e-5);
  }
}

// A group walks its whole subtree: a path beneath a text and one beneath a tracker widen its
// box (each shifted 5 to the right), and a container beneath a text is refused.
TEST(LayoutItems, GroupWalksEverySubtree) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t g = p.group(row);
  const std::uint32_t label = jt::text(p, g, "x");
  const std::uint32_t under_text = p.path(label, et::unit_square());
  p.base(under_text, S::PropertyId::Translation, et::constant({5, 0, 0}));
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t tracker = p.add(std::move(k), g, "Tracker");
  const std::uint32_t under_tracker = p.path(tracker, et::unit_square());
  p.base(under_tracker, S::PropertyId::Translation, et::constant({0, -5, 0}));
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::TypesetResult& t = *l->typeset(label);
  const S::LayoutBox& bg = *l->of(g)[0];
  // x from -1 (the square under the tracker, [-1, 1] x [-6, -4]) to 6 (the one under the text,
  // [4, 6] x [-1, 1]); y from -6 to the higher of the text's height and that square's top, 1.
  EXPECT_NEAR(bg.max()->x() - bg.min()->x(), 7, kTol);
  EXPECT_NEAR(bg.max()->y() - bg.min()->y(), std::max(1.0, t.height()) + 6, kTol);
  EXPECT_NEAR(bg.origin()->x(), bg.min()->x() + 1, kTol);

  et::Package q;
  const std::uint32_t qrow = jt::flex(q, 0, et::constant({0}));
  const std::uint32_t qg = q.group(qrow);
  const std::uint32_t qt = jt::text(q, qg, "x");
  const std::uint32_t inner = jt::flex(q, qt, et::constant({0}));
  q.path(inner, et::unit_square());
  q.t().root = q.seq({q.frames(1)});
  ir::Diagnostics dq;
  EXPECT_FALSE(jt::build(q, dq));
  EXPECT_NE(et::messages(dq).find("node " + std::to_string(inner) + " beneath it is of kind FlexContainer"),
            std::string::npos)
      << et::messages(dq);
}

// Classifying the linear part tolerates rounding: a full turn either way, or a turn and its
// inverse, leaves an equation upright and aligned on its baseline beside an unturned one; a
// genuine small turn (1e-6) makes it a sized box aligned by its bottom edge.
TEST(LayoutItems, AFullTurnKeepsTheBaseline) {
  constexpr double kTau = 2 * std::numbers::pi;
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Baseline);
  const std::uint32_t ref = jt::equation(p, row, "y_1");
  const std::uint32_t turn = jt::equation(p, row, "y_1");
  p.base(turn, S::PropertyId::Angle, et::constant({kTau}));
  const std::uint32_t back = jt::equation(p, row, "y_1");
  p.base(back, S::PropertyId::Angle, et::constant({-kTau}));
  const std::uint32_t undone = jt::equation(p, row, "y_1");
  p.base(undone, S::PropertyId::Rotation, et::constant({0, 0, std::sin(0.35), std::cos(0.35)}));
  p.base(undone, S::PropertyId::Angle, et::constant({-0.7}));
  const std::uint32_t small = jt::equation(p, row, "y_1");
  p.base(small, S::PropertyId::Angle, et::constant({1e-6}));
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::TypesetResult& t = *l->typeset(ref);
  ASSERT_GT(t.depth(), 0);
  const double line = l->of(ref)[0]->origin()->y();
  for (const std::uint32_t n : {turn, back, undone}) {
    const S::LayoutBox& b = *l->of(n)[0];
    EXPECT_NEAR(b.origin()->y(), line, kTol) << "node " << n;
    EXPECT_EQ(b.baseline(), b.origin()->y()) << "node " << n;
  }
  const S::LayoutBox& bs = *l->of(small)[0];
  EXPECT_EQ(bs.baseline(), bs.min()->y());
  EXPECT_NEAR(bs.min()->y(), line, 1e-4) << "aligned by its bottom edge";
}

}  // namespace
