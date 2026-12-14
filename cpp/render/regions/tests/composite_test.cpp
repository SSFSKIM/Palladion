#include <gtest/gtest.h>

#include "palladion/render/regions/composite.h"

namespace palladion::render::regions {
namespace {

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
  EXPECT_EQ(sparse.run_bytes(), 2 * 8 * 8 * 64);
  auto words = sparse.tiles();
  ASSERT_EQ(words.size(), 47u);
  EXPECT_EQ(words[45], 0u);
  EXPECT_EQ(words[46], 44u);
  for (U i = 0; i < 45; ++i) EXPECT_EQ(words[i], i == 0 ? 1u : i == 44 ? 2u : 0u);
  EXPECT_FALSE(CompositeFrame(d, p, {}, true).local());
  d.overlay.resize(8);
  EXPECT_FALSE(CompositeFrame(d, p, bounds, true).local());
  d.overlay.clear();
  v->steps.resize(8);
  EXPECT_FALSE(CompositeFrame(d, p, bounds, true).local());
}

}  // namespace
}  // namespace palladion::render::regions
