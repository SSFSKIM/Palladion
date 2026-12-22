// A scene that owns a declared subset of the nodes over a shared, read-only base (scene_impl.h
// StepScene, for C12 N1's workers): run through the steps that can vary, it equals the full
// evaluation node for node, by bits (here, and on every package of static_path_test.cpp); a
// write to a node outside the subset aborts.
#include "subset_scene.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <vector>

#include "../src/scene_impl.h"
#include "scene_build.h"

namespace palladion::eval::test {

namespace {

std::string node_difference(const EvaluatedNode& x, const EvaluatedNode& y) {
  auto bits = [](const auto& a, const auto& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), sizeof(a[0]) * a.size()) == 0;
  };
  auto same = [](double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); };
  for (std::size_t k = 0; k < kPropertyCount; ++k)
    if (!bits(x.properties[k], y.properties[k])) return "property " + std::to_string(k);
  if (!bits(x.world, y.world) || !bits(x.local, y.local)) return "transform";
  if (x.visible != y.visible || !same(x.opacity, y.opacity) || !same(x.stroke_scale, y.stroke_scale)) return "paint";
  if (x.embedding != y.embedding || x.domain != y.domain) return "embedding";
  if (!bits(x.bounds.min, y.bounds.min) || !bits(x.bounds.max, y.bounds.max) ||
      !bits(x.local_bounds.min, y.local_bounds.min) || !bits(x.local_bounds.max, y.local_bounds.max))
    return "bounds";
  if (x.geometry.kind != y.geometry.kind || x.geometry.resource != y.geometry.resource ||
      !x.geometry.path != !y.geometry.path)
    return "geometry";
  if (x.geometry.path &&
      (x.geometry.path->verbs != y.geometry.path->verbs || !bits(x.geometry.path->points, y.geometry.path->points)))
    return "points";
  return {};
}

}  // namespace

std::string subset_difference(const SceneEvaluator& e, const EvaluatedScene& base, std::int64_t t) {
  const SceneEvaluator::Impl& impl = impl_of(e);
  // The subset: every node with a step that can vary, as N1 declares it; the index is shared.
  std::vector<std::int32_t> place(base.nodes.size(), -1);
  EvaluatedScene owned;
  owned.time = t;
  for (std::uint32_t s : impl.static_plan.maybe) {
    const std::uint32_t i = impl.order[s].node;
    if (place[i] >= 0) continue;
    place[i] = std::int32_t(owned.nodes.size());
    owned.nodes.push_back(base.nodes[i]);
  }
  owned.reads.assign(impl.read_entries.size(), 0.0);
  owned.has_read.assign(impl.read_entries.size(), 0);
  const StepScene scene(owned, base.nodes, place);
  for (std::uint32_t s : impl.static_plan.maybe) impl.run_step(scene, s, t, {});
  const EvaluatedScene full = impl.evaluate(t);
  for (std::uint32_t i = 0; i < full.nodes.size(); ++i)
    if (std::string d = node_difference(scene.node(i), full.nodes[i]); !d.empty())
      return "node " + std::to_string(i) + (place[i] >= 0 ? " (owned): " : " (base): ") + d;
  for (std::size_t r = 0; r < owned.reads.size(); ++r)
    if (owned.has_read[r] && (!full.has_read[r] || std::bit_cast<std::uint64_t>(owned.reads[r]) !=
                                                       std::bit_cast<std::uint64_t>(full.reads[r])))
      return "read " + std::to_string(r);
  return {};
}

void expect_subset_as_full(const std::string& name, const SceneEvaluator& e) {
  const SceneEvaluator::Impl& impl = impl_of(e);
  const std::int64_t last = std::max<std::int64_t>(e.duration() - 1, 0);
  for (const std::int64_t from : {std::int64_t(0), last}) {
    const EvaluatedScene base = impl.evaluate(e.step_times(from, {1})[0]);
    for (std::int64_t f = 0; f < e.duration() + 2; ++f)
      for (const std::int64_t t : e.step_times(f, {2}))
        EXPECT_EQ(subset_difference(e, base, t), "") << name << ": base at frame " << from << ", frame " << f;
  }
}

namespace {

using P = S::PropertyId;

// A parent that moves and a child with a path: two nodes, each with steps that can vary.
std::unique_ptr<Built> two_nodes(Package& s) {
  const auto mover = s.group();
  const std::uint32_t moves = s.frames(10), fades = s.frames(10);
  s.tween(mover, P::Translation, moves, constant({0, 0, 0}), constant({2, 1, 0}));
  const auto p = s.path(mover, unit_square());
  s.tween(p, P::Opacity, fades, constant({1}), constant({0.5}));
  s.t().root = s.par({moves, fades});
  return build(s);
}

TEST(SubsetScene, ASceneOwningNothingReadsItsBase) {
  Package s;
  auto built = two_nodes(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const EvaluatedScene base = impl.evaluate(e->step_times(3, {1})[0]);
  EvaluatedScene owned;
  const std::vector<std::int32_t> place(base.nodes.size(), -1);
  const StepScene scene(owned, base.nodes, place);
  for (std::uint32_t i = 0; i < base.nodes.size(); ++i) EXPECT_EQ(&scene.node(i), &base.nodes[i]);
  expect_subset_as_full("two-nodes", *e);
}

TEST(SubsetSceneDeathTest, AWriteOutsideTheSubsetAbortsInEveryBuild) {
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  Package s;
  auto built = two_nodes(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const std::int64_t t = e->step_times(3, {1})[0];
  const EvaluatedScene base = impl.evaluate(t);
  // Owns the first step's node only: every other step's node is outside.
  EvaluatedScene owned;
  owned.reads.assign(impl.read_entries.size(), 0.0);
  owned.has_read.assign(impl.read_entries.size(), 0);
  std::vector<std::int32_t> place(base.nodes.size(), -1);
  const std::uint32_t first = impl.order[0].node;
  place[first] = 0;
  owned.nodes.push_back(base.nodes[first]);
  const StepScene scene(owned, base.nodes, place);
  impl.run_step(scene, 0, t, {});  // its own node: no abort
  std::size_t other = 0;
  while (other < impl.order.size() && impl.order[other].node == first) ++other;
  ASSERT_LT(other, impl.order.size());
  const std::uint32_t node = impl.order[other].node;
  const std::string message = "a step wrote node " + std::to_string(node) + ", which its scene does not own";
  EXPECT_DEATH(impl.run_step(scene, other, t, {}), message);           // run_step's write
  EXPECT_DEATH(impl.run_geometry(scene, node, t, {}, true), message);  // run_geometry's
  EXPECT_DEATH((void)scene.write(node), message);
  const std::vector<std::int32_t> short_place(1, -1);
  EXPECT_DEATH((void)StepScene(owned, base.nodes, short_place), "its index 1");  // a base and an index that disagree
}

}  // namespace

}  // namespace palladion::eval::test
