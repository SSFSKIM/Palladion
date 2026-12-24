// Which frames engine.shutter draws, on the trace device, and what it is given: each draw's motion and the margin.
#include "shutter_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {

std::multiset<std::string> ran(const Shutter& s, U steps, bool two_views = true, bool ids = false) {
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const Meshes meshes;
  TestStore store(*d);
  const auto reg = registry(false);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *d, nullptr, &why);
  EXPECT_TRUE(pl) << why;
  Frame f;
  const auto desc = shutter_frame(meshes, s, 320, 180);
  instantiate_frame(*d, reg, pl, desc, meshes, store,
                    {.width = 320, .height = 180, .steps = steps, .ids = ids, .two_views = two_views && shutter_draws(*desc, 320, 180)}, f);
  return ::testing::Test::HasFailure() ? std::multiset<std::string>{} : f.ran();
}

TEST(Shutter, TakesTheFramesItDrawsAndLeavesTheOthersTheirSteps) {
  const std::string lookup = "shutter.lookup.opaque", glass = "shutter.lookup";
  EXPECT_TRUE(ran({}, 8).contains(lookup));
  EXPECT_FALSE(ran({}, 8, false).contains(lookup)) << "no caller asked for it";
  EXPECT_TRUE(ran({.steps = 4}, 4).contains(lookup));
  EXPECT_FALSE(ran({.steps = 6}, 6).contains(lookup)) << "it takes four or a multiple";
  EXPECT_TRUE(ran({.overlay = true}, 8).contains(lookup));
  EXPECT_TRUE(ran({.moving_overlay = true}, 8).contains(lookup));
  for (const Shutter& s : {Shutter{.glass = true}, {.cards = true}, {.shapes = true}}) {
    EXPECT_TRUE(ran(s, 8).contains(glass));
    EXPECT_FALSE(ran(s, 8).contains(lookup)) << "a transparent surface or a card has another member";
  }
  EXPECT_EQ(ran({.haze = true}, 8).count("abuf_px_cs.opaque.air"), 8u) << "what lies in the air is asked at every step";
  EXPECT_FALSE(ran({.way = 0}, 8).contains(lookup)) << "nothing moves";
  EXPECT_FALSE(ran({}, 8, true, true).contains(lookup)) << "ids are of a step";
  EXPECT_EQ(ran({.way = 0, .dims = true}, 8), ran({.way = 0}, 8)) << "the light's mean is one view";
  EXPECT_NE(ran({.way = 0, .dims = true}, 8, false), ran({.way = 0}, 8));
}

TEST(Shutter, AFlatObjectsMotionIsThatOfItsPlane) {
  const Meshes meshes;
  // A cube pressed flat along a direction that is not an axis of its own, moving by one unit in x.
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {8, 8};
  v.steps = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10, 1}, schema::Projection::Orthographic, 0, 10, .1f, 100.f}};
  b.view(v);
  scene::Draw3 d;
  d.mesh = meshes.cube;
  const float c = std::sqrt(.5f);
  // The projection of space onto the plane x + y = 0, z free, then shifted.
  for (float x : {0.f, .5f, 1.f}) d.model.push_back(scene::Mat4{.5f, -.5f, 0, 0, -.5f, .5f, 0, 0, 0, 0, 1, 0, x, 0, 0, 1});
  d.material = {{c, c, c, 1}, 0, .5f, {}};
  b.draw3(d);
  const auto motion = prepare_motion(*b.finish(), 100, 100, 1, 0, 2);
  ASSERT_EQ(motion.size(), 1u);
  // 100 px show 10 units. The plane as step 1 shows it: x - .5 = -y, at any z.
  for (const auto& [x, y, z] : {std::array{.7f, -.2f, .3f}, {.1f, .4f, -.6f}, {.5f, 0.f, 0.f}}) {
    const float px[4] = {50 + 10 * x, 50 - 10 * y, (100.f - (10 - z)) / 99.9f, 1};
    for (int e = 0; e < 2; ++e) {
      const auto dot = [&](int row) {
        float sum = 0;
        for (int k = 0; k < 4; ++k) sum += motion[0].end[e][row][k] * px[k];
        return sum;
      };
      EXPECT_NEAR(dot(0), e ? 5 : -5, 1e-3);
      EXPECT_NEAR(dot(1), 0, 1e-3);
      EXPECT_NEAR(dot(2), 0, 1e-5);
    }
  }
}

TEST(Shutter, TheMarginHoldsWhatComesIn) {
  const Meshes meshes;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  TestStore store(*d);
  const auto margin = [&](float way) {
    schema::PresetSettingsT s;
    s.output_width = 1920, s.output_height = 1080, s.shutter_steps = 8, s.samples_3d = 4;
    const auto desc = shutter_frame(meshes, {.way = way}, 1920, 1080);
    const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
    return ShutterData(std::make_shared<const FrameData>(desc, s, resources, store)).margin;
  };
  // The fastest thing moves 1.8 units in a shutter, at 9 units' distance: 1080 / (2 * 9 * tan(.45)) px a unit, and its
  // near side a little more. A view needs 5/16 of that: it is that far from its half's farther end.
  const float px = 1.8f * 1080 / (2 * 9 * std::tan(.45f)) * 5 / 16;
  EXPECT_GE(margin(1), px);
  EXPECT_LE(margin(1), 1.5f * px + 16);
  EXPECT_EQ(margin(.01f), 16u);
  EXPECT_EQ(margin(12), 128u) << "never more than the widest";
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
