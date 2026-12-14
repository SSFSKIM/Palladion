#include <gtest/gtest.h>

#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/overlay_form.h"

namespace palladion::render::regions {
namespace {

TEST(Composite, OverlayProducerCanRegisterFirstButCannotRedefineTheLayout) {
  graph::Registry r;
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  ensure_overlay_form(r);
  const auto* original = r.form(kOverlay);
  ASSERT_NE(original, nullptr);
  ASSERT_NO_THROW(register_composite(r));
  ASSERT_NO_THROW(ensure_overlay_form(r));
  EXPECT_EQ(r.form(kOverlay), original);

  graph::Registry other;
  auto incompatible = *original;
  incompatible.components.at(0).record_bytes = 8;
  ASSERT_TRUE(other.add_form(incompatible));
  EXPECT_THROW(ensure_overlay_form(other), std::logic_error);
  EXPECT_EQ(*other.form(kOverlay), incompatible);
}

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
