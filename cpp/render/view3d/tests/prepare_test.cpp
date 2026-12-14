// CPU only: W-3d from the snapshot bridge, and analytical descriptions built at N1's boundary.
#include <gtest/gtest.h>

#include <bit>
#include <cstdint>
#include <set>
#include <span>
#include <stdexcept>
#include <vector>

#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::view3d {
namespace {

using schema::RadiometricDomain;
using std::uint32_t;

TEST(View3dPrepare, W3dKeepsBothCoplanarDrawsAndReusesTheLabelOutlines) {
  const perf::w3d::Workload w;
  const auto preset = w.preset(1280, 720);
  schema::PresetSettingsT settings;
  flatbuffers::GetRoot<schema::Preset>(preset.data())->settings()->UnPackTo(&settings);
  ShapeCache shapes;
  std::set<ir::Hash> reads;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    EXPECT_TRUE(reads.insert(h).second) << "a repeated outline should already be resident";
    return w.resources().at(h);
  };
  for (uint32_t frame : {0u, 1u}) {
    ir::Diagnostics diagnostics;
    const auto desc = scene::describe_snapshot(w.snapshot(frame), diagnostics);
    ASSERT_TRUE(desc);
    ASSERT_FALSE(scene::validate_description(*desc, settings.shutter_steps).has_errors());
    const auto p = prepare_view(*desc, settings, resources, shapes);
    const auto& s = *desc->scene3;
    ASSERT_EQ(p.meshes.size(), 13u);
    EXPECT_EQ(p.opaque, (std::vector<uint32_t>{0, 1, 2, 3, 4}));
    EXPECT_EQ(p.translucent, (std::vector<uint32_t>{5, 6, 7, 8, 9, 10, 11, 12}));
    EXPECT_EQ(p.meshes[11], p.meshes[12]);
    ASSERT_EQ(p.entities.size(), p.meshes.size() + w.summary().glyphs);
    ASSERT_EQ(p.draw_count, 22u);
    ASSERT_EQ(p.double_sided.size(), p.draw_count);
    for (uint32_t i = 0; i < p.meshes.size(); ++i) {
      EXPECT_EQ(p.meshes[i], s.draws[i].mesh);
      EXPECT_FALSE(reads.contains(p.meshes[i]));
      EXPECT_EQ(p.entities[i], i + 1);
      EXPECT_EQ(bool(p.double_sided[i]), i >= 5);
    }
    ASSERT_EQ(p.steps3d, settings.shutter_steps);
    ASSERT_EQ(p.steps.size(), p.steps3d);
    EXPECT_EQ(p.steps.front().camPos[3], 1.0f);
    EXPECT_NE(p.steps.front().camPos[0], p.steps.back().camPos[0]);
    ASSERT_EQ(p.cards.size(), 9u);
    ASSERT_FALSE(p.glyphs.empty());
    ASSERT_EQ(p.record_count, 31u + p.glyphs.size());
    ASSERT_EQ(p.records.size(), p.steps3d * p.record_count);
    for (const auto& g : p.glyphs) {
      ASSERT_GE(g.meta[0], 13u);
      ASSERT_LT(g.meta[0], p.draw_count);
      const auto& r = p.records[g.meta[0]];
      ASSERT_LT(r.meta[2] + g.meta[1], p.entities.size());
      EXPECT_EQ(p.entities[r.meta[2] + g.meta[1]], g.meta[0] + 1);
      ASSERT_LT(g.loc[0], p.curves.size() / 8);
      ASSERT_LT(g.loc[1], p.words.size());
      ASSERT_LT(g.loc[3], p.record_count);
    }
    EXPECT_FALSE(reads.empty());
  }
}

constexpr scene::Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

schema::PresetSettingsT preset() {
  schema::PresetSettingsT p;
  p.output_width = 200;
  p.output_height = 100;
  p.samples_3d = 4;
  p.shutter_steps = 2;
  return p;
}

scene::View ortho() {
  scene::View v;
  v.frame_size = {6, 3};
  v.background = {0.5f, 0, 1};
  scene::CameraStep c;
  c.view_from_world = identity;
  c.view_from_world[14] = -5;
  c.projection = schema::Projection::Orthographic;
  c.near = 1;
  c.far = 9;
  c.ortho_height = 3;
  v.steps = {c};
  return v;
}

TEST(View3dPrepare, WindingIncludesTheViewAndTheMovingModel) {
  scene::DescriptionBuilder b;
  auto view = ortho();
  view.steps[0].view_from_world[0] = -1;
  view.exposure_ev100 = 1;
  b.view(view);
  b.environment({6, 0, 0});
  b.light({{0, 3, 4}, {1, 0.5f, 0}, 12});
  scene::Draw3 d;
  d.domain = RadiometricDomain::SceneReferred;
  d.model = {identity, identity};
  d.model[1][0] = -2;
  d.model[1][4] = 1;  // shear: the normal matrix must be the inverse *transpose*
  d.material = {{1, 0, 0, 1}, 0.25f, 0.75f, {0, 0, 3}};
  b.draw3(d);
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, 2).has_errors());
  const auto p = prepare_view(*desc, preset(), {});
  ASSERT_EQ(p.steps.size(), 2u);
  ASSERT_EQ(p.records.size(), 2u);
  EXPECT_TRUE(p.mirrored(0, 0));
  EXPECT_FALSE(p.mirrored(1, 0));
  const auto& u = p.steps.back();
  EXPECT_EQ(u.camPos[2], 5);
  EXPECT_EQ(u.camPos[3], 0);
  EXPECT_EQ(u.camBack[2], 1);
  EXPECT_EQ(u.background[0], 0.2139892578125f);  // decode 0.5 sRGB, then round to half
  EXPECT_EQ(u.env[0], 2.5f);
  EXPECT_EQ(u.band[1], 1u);
  EXPECT_EQ(u.lightDir[0][1], 0.6f);
  EXPECT_EQ(u.lightDir[0][2], 0.8f);
  EXPECT_EQ(u.lightE[0][1], 2.5f);
  const auto& r = p.records.back();
  EXPECT_EQ(r.normal[0], -0.5f);
  EXPECT_EQ(r.normal[1], 0.5f);
  EXPECT_EQ(r.normal[4], 0);
  EXPECT_EQ(r.mvp[0], 2.0f / 3);
  EXPECT_EQ(r.mvp[14], 0.5f);
  EXPECT_EQ(r.emission[2], 1.25f);
  EXPECT_EQ(r.emission[3], 0.75f);
  EXPECT_EQ(r.params[0], 0.25f);
}

scene::Draw2 square() {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{0, 0}, {1, 0}, {1, 1}, {0, 1}}));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {0.5f, 1, 0, 0.75f};
  d.opacity = 0.5f;
  d.fill_rule = schema::FillRule::EvenOdd;
  return d;
}

// The packed affine function at a pixel offset from its anchor, evaluated in double.
double row(const float* q, int dx, int dy) {
  double v = double(q[8]) + q[9];
  for (int i = 0; i < 4; ++i) v += double(q[i]) * dx + double(q[4 + i]) * dy;
  return v;
}

TEST(View3dPrepare, EmptyOutlinesKeepTheirSlotsAndMapsRetainSubpixelPrecision) {
  scene::DescriptionBuilder b;
  b.view(ortho());
  auto empty = square();
  empty.geometry = scene::GeometryRef::generated(scene::make_path32({0}, {{0, 0}}));
  empty.entity = 17;
  auto second = square();
  second.transform[4] = 1;
  second.entity = 19;
  auto tilt = identity;
  tilt[2] = 1;  // z = x
  b.card({identity}, RadiometricDomain::DisplayReferred, {empty}, 10);
  b.card({tilt}, RadiometricDomain::DisplayReferred, {empty, square(), second}, 42);
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, 2).has_errors());
  const auto p = prepare_view(*desc, preset(), {});
  EXPECT_EQ(p.steps3d, 1u);
  EXPECT_EQ(p.entities, (std::vector<uint32_t>{17, 17, 42, 19}));
  ASSERT_EQ(p.cards.size(), 1u);
  EXPECT_EQ(p.cards[0].draw, 1u);
  ASSERT_EQ(p.glyphs.size(), 2u);
  EXPECT_EQ(p.curves.size(), 4u * 8);
  EXPECT_EQ(p.glyphs[0].loc[0], p.glyphs[1].loc[0]);
  EXPECT_EQ(p.glyphs[0].loc[1], p.glyphs[1].loc[1]);
  ASSERT_EQ(p.records.size(), 6u);
  const auto& card = p.records[1];
  EXPECT_EQ(card.meta[2], 1u);
  ASSERT_EQ(card.meta[3], 3u);
  const auto& depth = p.records[card.meta[3]];
  EXPECT_EQ(std::bit_cast<uint32_t>(depth.mvp[10]), (50u << 16) | 100u);
  EXPECT_NEAR(row(depth.mvp, 32, -17), 0.5 + 0.975 / 8, 1e-8);
  for (uint32_t i = 0; i < 2; ++i) {
    const auto& g = p.glyphs[i];
    EXPECT_EQ(g.meta[0], 1u);
    EXPECT_EQ(g.meta[1], i + 1);
    EXPECT_EQ(g.meta[2], 1u);
    EXPECT_EQ(g.color[3], 0.375f);
    EXPECT_FLOAT_EQ(g.box[0], -0.045f);
    ASSERT_EQ(g.loc[3], 4u + i);
    const auto& map = p.records[g.loc[3]];
    // Pixel (132,33) is (.975,.495) on the plane. A map from the rounded float MVP misses by 3e-8.
    const double w = row(map.normal, 32, -17);
    ASSERT_GT(w, 0);
    EXPECT_NEAR(row(map.mvp, 32, -17) / w, 0.975 - i, 1e-11);
    EXPECT_NEAR(row(map.model, 32, -17) / w, 0.495, 1e-11);
  }
}

TEST(View3dPrepare, RefusesUnsupportedGeometryAndMissingCardResources) {
  scene::DescriptionBuilder b;
  b.view(ortho());
  scene::Draw3 kernel;
  kernel.kind = scene::Draw3::Kind::Kernel;
  kernel.kernel.u_samples = kernel.kernel.v_samples = 2;
  kernel.model = {identity};
  b.draw3(kernel);
  b.overlay_step({});
  const auto surface = b.finish();
  ASSERT_FALSE(scene::validate_description(*surface, 2).has_errors());
  EXPECT_THROW(prepare_view(*surface, preset(), {}), std::invalid_argument);

  b.view(ortho());
  auto draw = square();
  draw.geometry = scene::GeometryRef::resource({});
  b.card({identity}, RadiometricDomain::DisplayReferred, {draw});
  b.overlay_step({});
  const auto card = b.finish();
  ASSERT_FALSE(scene::validate_description(*card, 2).has_errors());
  EXPECT_THROW(prepare_view(*card, preset(), {}), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::view3d
