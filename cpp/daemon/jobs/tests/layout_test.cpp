// The build's layout stage: containers solved by the library at key poses into baked.layout,
// in the conventions src/layout.cpp states, and placed by the evaluator from it.
#include <gtest/gtest.h>

#include <cmath>
#include <memory>

#include "layout_fixtures.h"
#include "palladion/daemon/lint/lint.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/scene.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace jt = palladion::daemon::jobs::test;
namespace S = palladion::schema;

namespace {

using jt::build;
using jt::flex;

// Two 2x2 squares in a centred row with a gap of 0.5: the row is 4.5 wide, centred on the
// container's origin, so the squares' boxes are [-2.25, -0.25] and [0.25, 2.25], and a
// square's origin is its centre (its path data is centred on its own origin).
TEST(LayoutStage, RowOfBoxesCentredOnTheContainer) {
  et::Package p;
  const std::uint32_t row = flex(p, 0, et::constant({0.5}));
  const std::uint32_t a = p.path(row, et::unit_square()), b = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(3)});
  ir::Diagnostics d;
  const std::uint64_t calls = jobs::typeset_calls();
  auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), calls + 1);
  ASSERT_EQ(l->of(a).size(), 1u);
  const S::LayoutBox& ba = *l->of(a)[0];
  const S::LayoutBox& bb = *l->of(b)[0];
  EXPECT_EQ(ba.frame(), 0);
  EXPECT_NEAR(ba.min()->x(), -2.25, 1e-5);
  EXPECT_NEAR(ba.max()->x(), -0.25, 1e-5);
  EXPECT_NEAR(ba.min()->y(), -1, 1e-5);
  EXPECT_NEAR(ba.max()->y(), 1, 1e-5);
  EXPECT_NEAR(ba.origin()->x(), -1.25, 1e-5);
  EXPECT_NEAR(ba.origin()->y(), 0, 1e-5);
  EXPECT_NEAR(bb.origin()->x(), 1.25, 1e-5);
  EXPECT_TRUE(l->of(row).empty()) << "a root container is placed by its own transform";

  // The evaluator places each square at its origin, the container's transform composed.
  auto e = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(e) << et::messages(d);
  const auto s = e->evaluate(0);
  EXPECT_NEAR(s.nodes[a].bounds.min[0], -2.25, 1e-5);
  EXPECT_NEAR(s.nodes[b].bounds.max[0], 2.25, 1e-5);

  // The layout dump shows each box with the origin written for it.
  const std::int64_t frames[] = {0};
  const std::string dump = palladion::daemon::lint::layout_dump(*l->c, *e, frames);
  EXPECT_NE(dump.find("{\"node\": " + std::to_string(a) +
                      ", \"frame\": 0, \"min\": [-2.25, -1], \"size\": [2, 2], \"origin\": [-1.25, 0]"),
            std::string::npos)
      << dump;
}

// A skew at rest is part of what an item measures, as its size and its turn are; one that moves acts on top of the
// layout and takes no room.
TEST(LayoutStage, AnItemsSkewIsInItsBox) {
  for (const bool moves : {false, true}) {
    et::Package p;
    const std::uint32_t row = flex(p, 0, et::constant({0.5}));
    const std::uint32_t a = p.path(row, et::unit_square());
    const std::uint32_t iv = p.frames(3);
    p.t().root = iv;
    if (moves)
      p.base(a, S::PropertyId::Skew, et::expr({p.b.time().id, p.b.constant(0).id, p.b.constant(0).id}));
    else
      p.base(a, S::PropertyId::Skew, et::constant({0.5, 0, 0}));
    ir::Diagnostics d;
    auto l = build(p, d);
    ASSERT_TRUE(l) << et::messages(d);
    const double half = moves ? 1 : 1.5;  // x + 0.5 y over the square
    EXPECT_NEAR(l->of(a)[0]->min()->x(), -half, 1e-5);
    EXPECT_NEAR(l->of(a)[0]->max()->x(), half, 1e-5);
    EXPECT_NEAR(l->of(a)[0]->max()->y(), 1, 1e-5);
  }
}

// An equation's origin is the left end of its baseline: its box's top less its height.
TEST(LayoutStage, TypesetItemsSitOnTheirBaseline) {
  et::Package p;
  const std::uint32_t col = flex(p, 0, et::constant({0.25}), S::FlexAlign::Start, S::FlexDirection::Column);
  S::EquationT eq;
  eq.source = "x^2 + y_1";
  eq.style = std::make_unique<S::TextStyleT>();
  eq.style->font_size = 0.5;
  eq.style->weight = 400;
  S::NodeKindUnion k;
  k.Set(std::move(eq));
  const std::uint32_t q = p.add(std::move(k), col, "MathTex");
  const std::uint32_t sq = p.path(col, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::TypesetResult* t = l->baked().typeset()->Get(0);
  const S::LayoutBox& bq = *l->of(q)[0];
  const S::LayoutBox& bs = *l->of(sq)[0];
  EXPECT_NEAR(bq.max()->y() - bq.min()->y(), t->height() + t->depth(), 1e-5);
  EXPECT_NEAR(bq.origin()->y(), bq.max()->y() - t->height(), 1e-5);
  EXPECT_NEAR(bq.origin()->x(), bq.min()->x(), 1e-6);
  EXPECT_NEAR(bq.baseline(), bq.origin()->y(), 1e-9);
  // The column: the equation above, the gap, then the square, left-aligned (align start).
  EXPECT_NEAR(bq.min()->y() - bs.max()->y(), 0.25, 1e-5);
  EXPECT_NEAR(bq.min()->x(), bs.min()->x(), 1e-5);
}

// A gap that steps with time: one pose at frame 0 and one at each frame the value changes,
// all solved in one call; an item's box is written only where it moved.
TEST(LayoutStage, TimeVaryingGapGivesAPosePerChange) {
  et::Package p(10);
  // gap = 0.1 * floor(2 t): 0 on [0, 0.5), 0.1 on [0.5, 1), 0.2 from 1 s.
  auto& b = p.b;
  const ev::E gap = 0.1 * ev::floor(2.0 * b.time());
  const std::uint32_t row = flex(p, 0, et::expr({gap.id}));
  const std::uint32_t a = p.path(row, et::unit_square()), c = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(14)});
  ir::Diagnostics d;
  const std::uint64_t calls = jobs::typeset_calls();
  auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), calls + 1);
  const auto poses = l->of(a);
  ASSERT_EQ(poses.size(), 3u);
  EXPECT_EQ(poses[0]->frame(), 0);
  EXPECT_EQ(poses[1]->frame(), 5);
  EXPECT_EQ(poses[2]->frame(), 10);
  EXPECT_NEAR(l->of(c)[2]->origin()->x() - poses[2]->origin()->x(), 2.2, 1e-5);
  // The evaluator steps at the pose: frame 9 still has the 0.1 gap.
  auto e = ev::SceneEvaluator::create(*l->c, d);
  ASSERT_TRUE(e) << et::messages(d);
  const double at9 = e->evaluate(e->grid().frame_start(9)).nodes[c].bounds.min[0];
  const double at10 = e->evaluate(e->grid().frame_start(10)).nodes[c].bounds.min[0];
  EXPECT_NEAR(at10 - at9, 0.05, 1e-5) << "the second square moves by half the gap's step";
}

// A gap read from a sampled function of time (K1.h): the stage evaluates it with the
// package's table bound, so it lays out rather than refusing an unbound node.
TEST(LayoutStage, GapFromASampledFunction) {
  et::Package p(10);
  auto bytes = et::sampled_function(0, 1, 1, {0.2, 0.2});
  const auto table = ev::sampled_table(bytes);
  ASSERT_TRUE(table);
  const std::uint32_t r = p.resource(std::move(bytes));
  const ev::E gap = p.b.sampled(std::make_shared<const ev::SampledTable>(*table), r, p.b.time());
  const std::uint32_t row = flex(p, 0, et::expr({gap.id}));
  const std::uint32_t a = p.path(row, et::unit_square()), c = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(14)});
  ir::Diagnostics d;
  auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  ASSERT_EQ(l->of(a).size(), 1u);
  EXPECT_NEAR(l->of(c)[0]->origin()->x() - l->of(a)[0]->origin()->x(), 2.2, 1e-5);
}

TEST(LayoutStage, ContainerWithoutSweptInputsMakesOnePose) {
  et::Package p;
  const std::uint32_t row = flex(p, 0, et::constant({0}));
  const std::uint32_t inner = flex(p, row, et::constant({0.1}), S::FlexAlign::Center, S::FlexDirection::Column);
  const std::uint32_t a = p.path(inner, et::unit_square());
  p.path(inner, et::unit_square());
  const std::uint32_t c = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(30)});
  ir::Diagnostics d;
  auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  ASSERT_EQ(l->of(inner).size(), 1u);
  // The inner column (2 wide, 4.1 tall) and the square sit side by side: 4 wide in all.
  EXPECT_NEAR(l->of(inner)[0]->origin()->x(), -1, 1e-5);
  EXPECT_NEAR(l->of(c)[0]->origin()->x(), 1, 1e-5);
  // In the column's own coordinates, centred: the first square's centre is 1.05 above.
  EXPECT_NEAR(l->of(a)[0]->origin()->y(), 1.05, 1e-5);
}

// Two root rows, one with a gap that steps twice and one that holds still: the moving row is
// solved at its three key poses and the still one once, four trees in all (not six), and the
// still row's items keep their one box.
TEST(LayoutStage, ARootWhoseInputsHoldStillIsSolvedOnce) {
  et::Package p(10);
  auto& b = p.b;
  const ev::E gap = 0.1 * ev::floor(2.0 * b.time());
  const std::uint32_t moving = flex(p, 0, et::expr({gap.id}));
  const std::uint32_t a = p.path(moving, et::unit_square());
  p.path(moving, et::unit_square());
  const std::uint32_t still = flex(p, 0, et::constant({0.5}));
  const std::uint32_t c = p.path(still, et::unit_square()), e = p.path(still, et::unit_square());
  p.t().root = p.seq({p.frames(14)});
  ir::Diagnostics d;
  const std::uint64_t trees = jobs::layout_trees();
  auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::layout_trees(), trees + 4);
  EXPECT_EQ(l->of(a).size(), 3u);
  ASSERT_EQ(l->of(c).size(), 1u);
  ASSERT_EQ(l->of(e).size(), 1u);
  EXPECT_EQ(l->of(c)[0]->frame(), 0);
  EXPECT_NEAR(l->of(e)[0]->origin()->x() - l->of(c)[0]->origin()->x(), 2.5, 1e-5);
}

// What is not an item is refused naming the node: a camera in a row, and a Group whose subtree
// holds a container (whose size is the layout's to solve, so it cannot be inside a group's box).
TEST(LayoutStage, RefusesWhatIsNotAnItem) {
  et::Package p;
  const std::uint32_t row = flex(p, 0, et::constant({0}), S::FlexAlign::Baseline);
  p.path(row, et::unit_square());
  const std::uint32_t cam = p.camera(row);
  const std::uint32_t g = p.group(row);
  p.pkg->composition->nodes[g]->provenance = et::at_line(77);
  const std::uint32_t inner = flex(p, g, et::constant({0}));
  p.path(inner, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  EXPECT_FALSE(build(p, d));
  ASSERT_TRUE(d.contains("LAYOUT_UNSUPPORTED")) << et::messages(d);
  bool camera = false, group = false;
  for (const ir::Diagnostic& x : d.items()) {
    camera |= x.message.find("Camera (node " + std::to_string(cam) + ")") == 0;
    group |= x.message.find("Group") == 0 && x.line == 77 &&
             x.message.find("node " + std::to_string(inner) + " beneath it is of kind FlexContainer") != std::string::npos;
  }
  EXPECT_TRUE(camera && group) << et::messages(d);
}

// A read of another node cannot reach a container's gap: the validator refuses it at the baked
// sink, before layout runs.
TEST(LayoutStage, AGapThatReadsAnotherNodeIsRefusedBeforeLayout) {
  et::Package p;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  auto r = std::make_unique<S::ReadT>();
  r->node = p.add(std::move(k), 0, "Tracker");
  r->channel = S::ReadChannel::Property;
  r->property = S::PropertyId::Value;
  p.pkg->composition->reads.push_back(std::move(r));
  const std::uint32_t row = flex(p, 0, et::expr({p.b.read(0).id}));
  p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  const std::uint64_t calls = jobs::typeset_calls();
  EXPECT_FALSE(build(p, d));
  EXPECT_EQ(jobs::typeset_calls(), calls);
  ASSERT_FALSE(d.items().empty());
  EXPECT_NE(et::messages(d).find("SCHEMA_MEMBER_UNIMPLEMENTED"), std::string::npos) << et::messages(d);
}

TEST(LayoutStage, WrapWithoutAWidthIsAWarning) {
  et::Package p;
  const std::uint32_t row = flex(p, 0, et::constant({0}));
  p.pkg->composition->nodes[row]->kind.AsFlexContainer()->wrap = true;
  p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  ASSERT_TRUE(build(p, d)) << et::messages(d);
  ASSERT_TRUE(d.contains("FLEX_WRAP_NO_WIDTH")) << et::messages(d);
  EXPECT_FALSE(d.has_errors());
}

}  // namespace
