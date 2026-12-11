// What the layout stage places, through each build (C1 FD3; C3 V8): a node that states avoid and
// a container a declared pose with sets lays out are placed by the layout stage. K1's build alone
// (ir::build_package) runs no layout stage, so it refuses such a package at its close
// (PackageBuild::laid_out unset), naming the node; the build job runs the stage and closes it; a
// package that declares neither is closed by both as before. Owner: C3's V1.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

using P = S::PropertyId;
constexpr std::uint32_t kLinear = 0xFFFFFFFFu;

std::uint32_t square(et::Package& p, std::uint32_t parent, double x, double y) {
  const std::uint32_t n = p.path(parent, et::unit_square());
  p.base(n, P::Scale, et::constant({0.2, 0.2, 1}));
  p.base(n, P::Translation, et::constant({x, y, 0}));
  return n;
}

void avoid(et::Package& p, std::uint32_t node, std::vector<S::Vec2> candidates, std::vector<std::uint32_t> obstacles) {
  auto a = std::make_unique<S::AvoidT>();
  a->candidates = std::move(candidates);
  a->obstacles = std::move(obstacles);
  a->clearance = 0.1;
  p.pkg->composition->nodes[node]->avoid = std::move(a);
}

S::LayoutPoseT& pose(et::Package& p, std::uint32_t node, std::uint32_t interval) {
  auto x = std::make_unique<S::LayoutPoseT>();
  x->node = node;
  x->interval = interval;
  x->rate = kLinear;
  x->provenance = et::at_line(40);
  p.pkg->composition->layout_poses.push_back(std::move(x));
  return *p.pkg->composition->layout_poses.back();
}

std::uint32_t row(et::Package& p) {
  S::FlexContainerT f;
  f.gap = et::constant({0.5});
  S::NodeKindUnion k;
  k.Set(std::move(f));
  return p.add(std::move(k), 0, "Flex");
}

// The layout rows a built package holds for `node`.
std::size_t rows_of(const ir::BuiltPackage& built, std::uint32_t node) {
  ir::Diagnostics d;
  auto c = ir::parse_container(built.file, ir::Verify::Full, d);
  EXPECT_TRUE(c) << et::messages(d);
  std::size_t n = 0;
  if (c && c->package()->baked() && c->package()->baked()->layout())
    for (const S::LayoutBox* b : *c->package()->baked()->layout()) n += b->node() == node;
  return n;
}

// The one refusal of `wire` through K1's build alone, which must name `node` (its id, file, line).
void refused_naming(const std::vector<std::uint8_t>& wire, std::uint32_t node, const std::string& why) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(wire, d)) << why;
  ASSERT_EQ(d.items().size(), 1u) << why << ": " << et::messages(d);
  const ir::Diagnostic& x = d.items()[0];
  EXPECT_EQ(std::string_view(x.code->code), "PACKAGE_INVALID") << why;
  EXPECT_EQ(x.message, "node " + std::to_string(node) + " is placed by the layout stage (" + why +
                           "): no stage of this build laid the scene out, and the layout stage (jobs::layout_stage) "
                           "places every such node");
  EXPECT_NE(x.node_id, 0u) << why;
  EXPECT_EQ(x.file, "scene.py") << why;
  EXPECT_GT(x.line, 0u) << why;
}

TEST(PlacementBuild, ANodeThatAvoidsIsPlacedOnlyByTheBuildJob) {
  for (const bool rechosen : {false, true}) {
    et::Package p;
    const std::uint32_t obstacle = square(p, 0, 0, 0);
    const std::uint32_t label = square(p, 0, 0, 0);
    const std::uint32_t still = p.frames(10), slide = p.frames(10);
    p.t().root = p.seq({still, slide});
    avoid(p, label, {S::Vec2(0, 0), S::Vec2(2, 0)}, {obstacle});
    if (rechosen) pose(p, label, slide);
    const auto wire = p.wire();
    refused_naming(wire, label, "it states avoid");
    ir::Diagnostics d;
    const auto built = jobs::build_package(wire, d);
    ASSERT_TRUE(built) << et::messages(d);
    EXPECT_GE(rows_of(*built, label), 1u);
  }
}

TEST(PlacementBuild, TheItemsOfAContainerAPoseReLaysOutArePlacedOnlyByTheBuildJob) {
  et::Package p;
  const std::uint32_t r = row(p);
  const std::uint32_t a = p.path(r, et::unit_square()), b = p.path(r, et::unit_square());
  const std::uint32_t out = p.path(r, et::unit_square());  // out of the flow: placed by its own transform
  p.pkg->composition->nodes[out]->layout_item = std::make_unique<S::LayoutItemT>();
  p.pkg->composition->nodes[out]->layout_item->in_flow = false;
  const std::uint32_t iv = p.frames(10);
  p.t().root = p.seq({p.frames(5), iv});
  auto s = std::make_unique<S::LayoutSetT>();
  s->node = r;
  S::FlexContainerT gap;
  gap.gap = et::constant({1.5});
  s->state.Set(std::move(gap));
  s->fields = {std::uint16_t((S::FlexContainer::VT_GAP - 4) / 2)};  // gap's field id
  pose(p, r, iv).sets.push_back(std::move(s));
  const auto wire = p.wire();
  refused_naming(wire, r, "a declared pose with sets lays it out");
  ir::Diagnostics d;
  const auto built = jobs::build_package(wire, d);
  ASSERT_TRUE(built) << et::messages(d);
  EXPECT_GE(rows_of(*built, a), 1u);
  EXPECT_GE(rows_of(*built, b), 1u);
  EXPECT_EQ(rows_of(*built, out), 0u);
}

// No stage at all: the wire closed as it came is refused, naming the first such node and counting
// the rest.
TEST(PlacementBuild, AWireClosedWithNoStageIsRefused) {
  et::Package p;
  const std::uint32_t r = row(p);
  p.path(r, et::unit_square());
  const std::uint32_t obstacle = square(p, 0, 0, 0);
  const std::uint32_t label = square(p, 0, 0, 0);
  const std::uint32_t iv = p.frames(10);
  p.t().root = p.seq({p.frames(5), iv});
  avoid(p, label, {S::Vec2(0, 0)}, {obstacle});
  auto s = std::make_unique<S::LayoutSetT>();
  s->node = r;
  S::FlexContainerT gap;
  gap.gap = et::constant({1.5});
  s->state.Set(std::move(gap));
  s->fields = {std::uint16_t((S::FlexContainer::VT_GAP - 4) / 2)};
  pose(p, r, iv).sets.push_back(std::move(s));
  const auto wire = p.wire();
  ir::Diagnostics d;
  auto build = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(build) << et::messages(d);
  EXPECT_FALSE(build->laid_out);
  EXPECT_FALSE(build->finish(d));
  ASSERT_EQ(d.items().size(), 1u) << et::messages(d);
  EXPECT_EQ(d.items()[0].message.find("node " + std::to_string(r) +
                                      " is placed by the layout stage (a declared pose with sets lays it out), as "
                                      "are 1 more: "),
            0u)
      << d.items()[0].message;
  EXPECT_EQ(d.items()[0].node_id, build->view().composition()->nodes()->Get(r)->id());
}

TEST(PlacementBuild, APackageThatDeclaresNeitherIsClosedByBothBuilds) {
  et::Package p;
  square(p, p.group(), 1, 0);
  const std::uint32_t r = row(p);  // a container no pose re-lays out
  p.path(r, et::unit_square());
  p.t().root = p.frames(10);
  const auto wire = p.wire();
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(wire, d)) << et::messages(d);
  EXPECT_TRUE(jobs::build_package(wire, d)) << et::messages(d);
}

}  // namespace
