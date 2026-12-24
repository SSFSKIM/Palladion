// CPU only: the view's lamps and sky at each shutter step against Tier 1's, bit for bit, from one frame.
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>

#include "internal.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/bridge.h"

namespace palladion::render {
namespace {

TEST(View3dLights, EveryStepsLightIsTierOnes) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  v.exposure_ev100 = 3.25f;
  scene::CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -5, 1};
  c.vertical_fov = 0.7f;
  c.near = 0.1f;
  c.far = 100;
  v.steps = {c};
  b.view(v);
  b.lamp({.value = {{{{0.36f, 0.48f, 0.8f}, {}, {1, 0.9f, 0.7f}, 3000}, {}, {{0.36f, 0.48f, 0.8f}, {}, {1, 0.3f, 0.1f}, 700}}, {0, 1, 2, 0}}});
  b.lamp({.value = {{{{0, 0.6f, 0.8f}, {}, {0.2f, 0.4f, 1}, 41}, {{0, 1, 0}, {}, {0.2f, 0.4f, 1}, 41}}, {0, 0, 1, 1}}});
  b.light({{0, 0, 1}, {1, 1, 1}, 7});  // one that holds still
  b.sky({{{{1, 2, 3}, {1, 2, 3}, {1, 2, 3}}, {{4, 5, 6}, {1, 2, 3}, {.5f, .6f, .7f}}}, {0, 1, 1, 1}});
  b.fill({{{.25f, .5f, .75f}, {1, 1, 1}}, {0, 0, 1, 1}});
  scene::Draw3 d;
  d.domain = schema::RadiometricDomain::SceneReferred;  // else no light shows
  d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  b.draw3(d);
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, 4).has_errors());
  schema::PresetSettingsT settings;
  settings.output_width = 64, settings.output_height = 36;
  settings.samples_3d = 4, settings.shutter_steps = 4;
  const auto p = view3d::prepare_view(*desc, settings, {});
  ASSERT_EQ(p.steps3d, 4u);

  const auto bytes = scene::to_snapshot(*desc);
  const auto& frame = *flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
  const double exposure = 1.0 / (1.2 * std::exp2(double(frame.view()->exposure_ev100())));
  for (std::uint32_t k = 0; k < 4; ++k) {
    tier1::detail::StepUniforms u{};
    tier1::detail::light_uniforms(*frame.tier1(), k, exposure, u);
    const auto& w = p.steps[k];
    EXPECT_EQ(u.band[1], 3u);
    EXPECT_EQ(w.band[1], 3u);
    EXPECT_EQ(std::memcmp(u.env, w.env, sizeof u.env), 0) << k;
    EXPECT_EQ(std::memcmp(u.lightDir, w.lightDir, sizeof u.lightDir), 0) << k;
    EXPECT_EQ(std::memcmp(u.lightE, w.lightE, sizeof u.lightE), 0) << k;
    EXPECT_NE(u.lightE[2][0], 0) << k;
    // Straight up, straight down: the same as ever under a sky that is so, and two thirds of overhead to one of horizon.
    const double fill = k < 2 ? .25 : 1;
    EXPECT_NEAR(u.env[0] + u.lightDir[6][3], ((k ? (2 * 4 + 1) / 3. : 1) + fill) * exposure, 1e-6) << k;
    EXPECT_NEAR(u.env[0] - u.lightDir[6][3], ((k ? .5 : 1) + fill) * exposure, 1e-6) << k;
  }
}

}  // namespace
}  // namespace palladion::render
