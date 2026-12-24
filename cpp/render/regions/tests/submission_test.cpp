#include <gtest/gtest.h>

#include "palladion/render/regions/submission.h"

namespace palladion::render::regions {
namespace {

TEST(Submission, OldFootprintRestoredAndDistantDrawSkippedOnlyAfterInitialization) {
  constexpr scene::Mat4 eye{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  scene::DescriptionBuilder b;
  scene::View v;
  v.steps.push_back({eye, schema::Projection::Orthographic, 0, 2, .1f, 10});
  b.view(v);
  for (float x : {-.8f, -.7f, .8f}) {
    scene::Draw3 draw;
    draw.model.push_back(eye);
    draw.model.back().at[0] = x;
    if (x == -.8f) {
      for (float k : {-.5f, -.6f}) {
        draw.model.push_back(eye);
        draw.model.back().at[0] = k;
      }
    }
    b.draw3(draw);
  }
  const auto d = b.finish();
  const MeshClusters mesh(std::array<float,9>{0,0,.5f, .05f,0,.5f, 0,.05f,.5f}, std::array<U,3>{0,1,2});
  schema::PresetSettingsT s;
  s.output_width = s.output_height = 512;
  s.shutter_steps = 3;
  auto clip = [&](std::size_t i, U k) {
    const auto& model = d->scene3->draw(U(i)).model;
    return seen_from(model.at(model.size() == 1 ? 0 : k), {});
  };
  auto lookup = [&](const ir::Hash&) { return &mesh; };
  MeshSchedule motion(*d, s, lookup, clip, true);
  const Rect full{0,0,512,512};
  EXPECT_EQ(motion.scissor(0), full);
  EXPECT_LE(motion.scissor(1).x0, 51u);
  EXPECT_GE(motion.scissor(2).x1, 140u);
  EXPECT_LT(motion.scissor(2).x1, 256u);
  ASSERT_FALSE(motion.draw(2,0).all);
  ASSERT_FALSE(motion.draw(2,1).all);
  EXPECT_FALSE(motion.draw(2,0).ranges.empty());
  EXPECT_TRUE(motion.draw(2,1).ranges.empty());
  EXPECT_FALSE(motion.draw(1,1).ranges.empty());  // still surface behind the mover
  EXPECT_EQ(&motion.draw(2,1), &motion.draw(2,2));  // prepare a static draw once for the sweep
  MeshSchedule published(*d, s, lookup, clip, false);
  EXPECT_EQ(published.scissor(1), full);
  EXPECT_FALSE(published.draw(2,1).ranges.empty());
  MeshSchedule missing(*d, s, {}, clip, true);
  EXPECT_EQ(missing.scissor(1), full);
  EXPECT_TRUE(missing.draw(0,1).all);
}

}  // namespace
}  // namespace palladion::render::regions
