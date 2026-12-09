// The plan of a layout's states from its declared poses (src/layout_state.h), called on a package
// whose timing is solved, without the rest of the stage: the states in the order of time, which of
// them is real, each pose's counterfactual and the containers it touches, and a departure's roots.
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "layout_fixtures.h"
#include "layout_poses.h"
#include "layout_state.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace jt = palladion::daemon::jobs::test;
namespace layout = palladion::daemon::jobs::layout;
namespace lp = palladion::daemon::jobs::layout_poses;
namespace S = palladion::schema;

namespace {

// A pose of `node` at the end of `interval`, setting `fields` of `on` from `state`.
template <class State>
void pose(et::Package& p, std::uint32_t node, std::uint32_t interval, std::uint32_t on, State state,
          std::vector<flatbuffers::voffset_t> fields) {
  auto x = std::make_unique<S::LayoutPoseT>();
  x->container = node;
  x->interval = interval;
  x->rate = lp::kLinear;
  auto s = std::make_unique<S::LayoutSetT>();
  s->node = on;
  s->state.Set(std::move(state));
  for (const flatbuffers::voffset_t vt : fields) s->fields.push_back(lp::field(vt));
  std::sort(s->fields.begin(), s->fields.end());
  x->sets.push_back(std::move(s));
  p.pkg->composition->layout_poses.push_back(std::move(x));
}

// The validator's refusals of the two members it does not read yet (Composition.layout_poses,
// Baked.layout_travel), which a package with declared poses meets until the evaluator reads them.
bool pose_refusal(const ir::Diagnostic& x) {
  return x.code->code == "SCHEMA_MEMBER_UNIMPLEMENTED" &&
         (x.message.find("Composition.layout_poses is not laid out yet") != std::string::npos ||
          x.message.find("Baked.layout_travel is not laid out yet") != std::string::npos);
}

// The package validated (those two refusals aside, and nothing else) with its timing solved, or
// none.
struct Solved {
  std::vector<std::uint8_t> wire;
  std::optional<ir::PackageBuild> build;
};
std::unique_ptr<Solved> solved(et::Package& p) {
  auto x = std::make_unique<Solved>();
  x->wire = p.wire();
  ir::Diagnostics d;
  x->build = ir::PackageBuild::from_wire(x->wire, d);
  EXPECT_TRUE(x->build) << et::messages(d);
  if (!x->build) return nullptr;
  ir::Diagnostics v;
  ir::validate_stage(*x->build, v);
  bool valid = true;
  for (const ir::Diagnostic& y : v.items()) {
    if (pose_refusal(y)) continue;
    ADD_FAILURE() << y.code->code << ": " << y.message;
    valid = false;
  }
  if (!valid) return nullptr;
  const bool timed = ir::solve_stage(*x->build, d);
  EXPECT_TRUE(timed) << et::messages(d);
  if (!timed) return nullptr;
  return x;
}

// A row's gap grows over [10, 30), its justify steps to End at 30, and at 50 its second square
// leaves the flow. The states: before any pose; the span's counterfactual at 30 (justify End, the
// gap as it was); the state real from 30; the state real from 50.
TEST(LayoutState, TheStatesAreInTheOrderOfTime) {
  et::Package p(10);
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  p.path(row, et::unit_square());
  const std::uint32_t b = p.path(row, et::unit_square());
  const std::uint32_t lead = p.frames(10), span = p.frames(20), step = p.fixed(0), rest = p.frames(20),
                      leave = p.fixed(0), tail = p.frames(10);
  p.t().root = p.seq({lead, span, step, rest, leave, tail});
  S::FlexContainerT gap;
  gap.gap = et::constant({1});
  pose(p, row, span, row, std::move(gap), {S::FlexContainer::VT_GAP});
  S::FlexContainerT end;
  end.justify = S::FlexJustify::End;
  pose(p, row, step, row, std::move(end), {S::FlexContainer::VT_JUSTIFY});
  S::LayoutItemT out;
  out.in_flow = false;
  pose(p, row, leave, b, std::move(out), {S::LayoutItem::VT_IN_FLOW});
  auto x = solved(p);
  ASSERT_TRUE(x);
  const S::ScenePackage& pkg = x->build->view();

  ir::Diagnostics d;
  const std::optional<layout::Index> index = layout::make_index(pkg);
  ASSERT_TRUE(index);
  const layout::Poses poses = layout::read_poses(pkg);
  EXPECT_EQ(poses.ends, (std::vector<std::int64_t>{30, 50}));
  ASSERT_TRUE(layout::refuse_ties(pkg, poses, d)) << et::messages(d);
  layout::Said said;
  layout::States plan;
  ASSERT_TRUE(layout::plan_states(pkg, *index, poses, said, d, plan)) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);

  ASSERT_EQ(plan.states.size(), 4u);
  EXPECT_EQ(plan.real, (std::vector<std::size_t>{0, 2, 3}));
  EXPECT_EQ(plan.counterfactual, (std::vector<int>{1, -1, -1}));
  const std::size_t ci = std::size_t(index->container_of[row]);
  const auto gap_of = [&](const layout::Layout& L) { return L.containers[ci].a.constant; };
  EXPECT_EQ(gap_of(plan.states[1]), 0.5) << "the counterfactual leaves its own pose out";
  EXPECT_EQ(plan.states[1].containers[ci].justify, S::FlexJustify::End) << "and applies the others of its end";
  EXPECT_EQ(gap_of(plan.states[2]), 1);
  EXPECT_EQ(plan.states[2].flow[ci].size(), 2u);
  EXPECT_EQ(plan.states[3].flow[ci].size(), 1u);
  EXPECT_EQ(plan.states[3].flow_pose[std::size_t(index->item_of[b])], 2);
  EXPECT_EQ(plan.real_at(poses, 29), 0u);
  EXPECT_EQ(plan.real_at(poses, 30), 2u);
  EXPECT_EQ(plan.real_at(poses, 50), 3u);
  EXPECT_TRUE(plan.shown(plan.states[0]));
  EXPECT_FALSE(plan.shown(plan.states[1]));
  EXPECT_EQ(plan.touched[2], std::vector<std::uint32_t>{row}) << "an item it sets is no container";
}

// A nested column under its own scale of 0.5, 5 wide, leaves its row's flow at 30: from then on
// it is a root of its own that keeps the scale it had there, and its own width is unread.
TEST(LayoutState, ADepartedContainerIsARootThatKeepsItsScale) {
  et::Package p(10);
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  const std::uint32_t col = jt::flex(p, row, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
  p.pkg->composition->nodes[col]->kind.AsFlexContainer()->width = et::constant({5});
  p.path(col, et::unit_square());
  const std::uint32_t lead = p.frames(30), leave = p.fixed(0), tail = p.frames(10);
  p.t().root = p.seq({lead, leave, tail});
  S::LayoutItemT out;
  out.in_flow = false;
  pose(p, row, leave, col, std::move(out), {S::LayoutItem::VT_IN_FLOW});
  auto x = solved(p);
  ASSERT_TRUE(x);
  const S::ScenePackage& pkg = x->build->view();

  ir::Diagnostics d;
  const std::optional<layout::Index> index = layout::make_index(pkg);
  ASSERT_TRUE(index);
  const layout::Poses poses = layout::read_poses(pkg);
  layout::Said said;
  layout::States plan;
  ASSERT_TRUE(layout::plan_states(pkg, *index, poses, said, d, plan)) << et::messages(d);
  std::vector<double> scale(index->count(), 1);
  scale[col] = 0.5;
  ASSERT_TRUE(layout::place_roots(pkg, *index, poses, scale, said, d, plan)) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);

  ASSERT_EQ(plan.states.size(), 2u);
  const std::size_t c = std::size_t(index->container_of[col]);
  const layout::Layout &before = plan.states[0], &after = plan.states[1];
  EXPECT_TRUE(before.nested[c]);
  EXPECT_EQ(before.product[c], 0.5);
  EXPECT_TRUE(before.containers[c].width.present);
  EXPECT_EQ(before.roots, std::vector<std::uint32_t>{row});
  EXPECT_EQ(layout::root_in(*index, before, col), row);
  EXPECT_TRUE(after.departed[c]);
  EXPECT_EQ(after.product[c], 0.5);
  EXPECT_FALSE(after.containers[c].width.present);
  EXPECT_EQ(after.roots, (std::vector<std::uint32_t>{row, col}));
  EXPECT_EQ(layout::root_in(*index, after, col), col);
}

}  // namespace
