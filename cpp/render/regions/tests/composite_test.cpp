#include <gtest/gtest.h>

#include <algorithm>
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::regions {
namespace {

TEST(Composite, UnknownViewOnlyRejectedForSceneReferredContent) {
  schema::PresetSettingsT p;
  p.output_width = p.output_height = p.shutter_steps = 1;
  p.samples_3d = 4;
  p.view_transform = "unknown";
  scene::FrameDescription d;
  EXPECT_EQ(CompositeFrame(d, p).view(), 0u);
  auto s = std::make_shared<scene::Scene3>();
  d.scene3 = s;
  auto& draw = s->draws.emplace_back();
  auto& card = s->cards.emplace_back();
  auto content = std::make_shared<scene::CardContent>();
  card.content = content;
  card.domain = schema::RadiometricDomain::SceneReferred;
  EXPECT_EQ(CompositeFrame(d, p).view(), 0u);
  content->draws.emplace_back();
  EXPECT_THROW(CompositeFrame(d, p), std::invalid_argument);
  card.domain = schema::RadiometricDomain::DisplayReferred;
  EXPECT_EQ(CompositeFrame(d, p).view(), 0u);
  draw.domain = schema::RadiometricDomain::SceneReferred;
  EXPECT_THROW(CompositeFrame(d, p), std::invalid_argument);
}

TEST(Composite, SingletonOnlyNeedsContiguousBuffersForPresentProducts) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_composite(r);
  const auto* impl = r.implementation("engine.composite", "motion.composite");
  ASSERT_NE(impl, nullptr);
  auto fits = [&](U width, U height, bool overlay, bool ids, bool view = false) {
    schema::PresetSettingsT p;
    p.output_width = width;
    p.output_height = height;
    p.shutter_steps = 1;
    p.samples_3d = 4;
    p.view_transform = "test:reinhard-w4";
    const CompositeFrame frame({}, p);
    Node node;
    node.inputs = {{view ? Input::of({0}) : Input::absent()}, {overlay ? Input::of({0}) : Input::absent()}};
    const Node* nodes[] = {&node};
    NodeShape shape;
    shape.inputs = {{InputShape{}}, {InputShape{}}};
    if (view) shape.inputs[0][0].from = InputShape::From::Node;
    if (overlay) shape.inputs[1][0].from = InputShape::From::Node;
    shape.ids = ids;
    const auto fragment = impl->exec.plan({&shape, 1}, {});
    const SizeContext context{nodes, fragment, width, height, 65536, 0, {}, &frame};
    return impl->exec.sizes(context).error.empty();
  };
  EXPECT_TRUE(fits(64, 64, true, false));
  EXPECT_FALSE(fits(64, 64, true, false, true));
  EXPECT_FALSE(fits(4097, 1, true, false));
  EXPECT_TRUE(fits(128, 128, false, true));
  EXPECT_FALSE(fits(16385, 1, false, true));
  EXPECT_TRUE(fits(16385, 1, false, false));
}

TEST(Composite, BroadcastFoldKeepsOnlyTheColourStreamAndEveryOverlay) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_composite(r);
  const auto& exec = r.implementation("engine.composite", "motion.composite")->exec;
  NodeShape shape;
  shape.ids = true;
  shape.inputs.resize(2);
  auto& views = shape.inputs[0];
  views.resize(1);
  views.front().from = InputShape::From::Node;
  shape.inputs[1].resize(8);
  for (auto& input : shape.inputs[1]) input.from = InputShape::From::Node;
  shape.inputs[1][2].from = InputShape::From::Absent;
  PlanContext pc;
  pc.shutter_steps = 8;
  auto plan = [&] { return exec.plan({&shape, 1}, pc); };
  EXPECT_EQ(plan().passes.size(), 8u);
  pc.tuning = {{"broadcast_fold", 1}};
  auto f = plan();
  ASSERT_EQ(f.passes.size(), 1u);
  schema::PresetSettingsT p;
  p.output_width = 3840;
  p.output_height = 2160;
  p.shutter_steps = 8;
  p.samples_3d = 4;
  p.view_transform = "test:reinhard-w4";
  const CompositeFrame frame({}, p);
  const auto size = exec.sizes({{}, f, 3840, 2160, 0, 0, {}, &frame});
  ASSERT_TRUE(size.error.empty()) << size.error;
  p.shutter_steps = 3;
  const CompositeFrame mismatch({}, p);
  EXPECT_FALSE(exec.sizes({{}, f, 3840, 2160, 0, 0, {}, &mismatch}).error.empty());
  ASSERT_EQ(f.slots.size(), 1u);
  EXPECT_EQ(f.slots.front().memory, gpu::Memory::Stream);
  EXPECT_LT(size.slots.at(0), 128u);
  Node node;
  node.params = {Value::f32s(scene::Vec3{})};
  node.inputs = {{Input::of({0})}, std::vector<Input>(8, Input::of({1}))};
  node.inputs[1][2] = Input::absent();
  // 'present' only describes a cross-frame input. A stray bit on an
  // absent entry must never tell the shader to read an unbound address.
  node.inputs[1][2].present = true;
  const Node* nodes[]{&node};
  U words[8]{};
  std::span<std::byte> stream[]{std::as_writable_bytes(std::span(words))};
  ASSERT_EQ(size.slots[0], sizeof words);
  exec.cpu({nodes, size, stream, &frame});
  EXPECT_EQ(words[7], 0xfbu);
  const auto& uses = f.passes[0].uses;
  for (int k = 0; k < 8; ++k)
    EXPECT_EQ(std::ranges::count(uses, SlotRef::input(1, k), &UseTemplate::slot), 1);
  for (U port : {0u, 1u})
    EXPECT_EQ(std::ranges::count(uses, SlotRef::input(port, 0, 0, Port::Ids), &UseTemplate::slot), 1);
  EXPECT_EQ(std::ranges::count(uses, SlotRef::output(Port::Ids), &UseTemplate::slot), 1);
  views.resize(8);
  for (auto& input : views) input.from = InputShape::From::Node;
  EXPECT_EQ(plan().passes.size(), 1u);  // one producer repeated over the exposure
  views[5].first_same = 5;
  EXPECT_EQ(plan().passes.size(), 8u);  // a single different view prevents broadcast
  views[5].first_same = 0;
  views[0].from = InputShape::From::OtherFrame;
  views[0].offset = -1;
  views[1].first_same = 1;
  EXPECT_EQ(plan().passes.size(), 8u);
  views[0].from = InputShape::From::Node;
  for (U k = 0; k < views.size(); ++k) views[k].first_same = k;
  EXPECT_EQ(plan().passes.size(), 8u);
  views[6].from = InputShape::From::Absent;
  EXPECT_EQ(plan().passes.size(), 8u);
  for (auto& input : views) input.from = InputShape::From::Absent;
  EXPECT_EQ(plan().passes.size(), 1u);  // moving overlay on a constant background
  shape.ids = false;
  shape.inputs[1].resize(1);
  views.resize(1);
  EXPECT_EQ(plan().passes.size(), 1u);  // both broadcast
  pc.shutter_steps = 9;
  EXPECT_EQ(plan().passes.size(), 9u);
  pc.shutter_steps = 0;
  const auto empty = plan();
  EXPECT_FALSE(exec.sizes({{}, empty, 3840, 2160, 0, 0, {}, &frame}).error.empty());
}

TEST(Composite, IncludeOldFootprintsOnceAndKeepHoles) {
  scene::FrameDescription d;
  auto v = std::make_shared<scene::View>();
  v->steps.resize(1);
  auto s = std::make_shared<scene::Scene3>();
  s->draws.resize(1);
  s->draws[0].model.resize(8);
  d.scene3 = s;
  d.view = v;
  schema::PresetSettingsT p;
  p.output_width = 65;
  p.output_height = 33;
  p.shutter_steps = 8;
  p.samples_3d = 4;
  p.view_transform = "AgX";
  auto bounds = [](std::size_t, U k) { return k ? Rect{64, 32, 65, 33} : Rect{1, 1, 8, 8}; };
  const CompositeFrame full(d, p, bounds);
  EXPECT_FALSE(full.local());
  EXPECT_EQ(full.run_bytes(), 65 * 33 * 64);
  const CompositeFrame sparse(d, p, bounds, true);
  ASSERT_TRUE(sparse.local());
  ASSERT_EQ(sparse.active(), 2u);
  EXPECT_EQ(sparse.run_bytes(), 2 * 8 * 8 * 32);
  auto words = sparse.tiles();
  ASSERT_EQ(words.size(), 47u);
  EXPECT_EQ(words[45], 0u);
  EXPECT_EQ(words[46], 44u);
  for (U i = 0; i < 45; ++i) EXPECT_EQ(words[i], i == 0 ? 1u : i == 44 ? 2u : 0u);
  // Every pixel may move while its overlay stays fixed: accumulate O/W and S
  // but no closed runs or previous overlay records.
  const CompositeFrame moving(d, p, {}, true);
  EXPECT_FALSE(moving.local());
  EXPECT_EQ(moving.run_bytes(), 65 * 33 * 32);
  d.overlay.resize(8);
  const CompositeFrame varying(d, p, bounds, true);
  EXPECT_FALSE(varying.local());
  EXPECT_EQ(varying.run_bytes(), full.run_bytes());
  d.overlay.clear();
  v->steps.resize(8);
  EXPECT_FALSE(CompositeFrame(d, p, bounds, true).local());
}

}  // namespace
}  // namespace palladion::render::regions
