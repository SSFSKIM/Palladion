// CPU only: W-3d from the snapshot bridge, and analytical descriptions built at N1's boundary.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <vector>

#include "plane_proxy.h"
#include "../src/card.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/stop_colours.h"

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
      EXPECT_EQ(p.meshes[i], s.draw(i).mesh);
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

// A point that a kernel finds from a pixel and a depth (surfaces.slang) is one that the raster draws at that pixel.
TEST(View3dPrepare, APixelsLineOfSightRunsThroughWhatIsDrawnThere) {
  for (const auto& [perspective, scale, margin] : {std::tuple{false, 1.f, 0u}, {true, 1.f, 0u}, {false, 2.5f, 16u}, {true, 2.5f, 48u}}) {
    SCOPED_TRACE(::testing::Message() << (perspective ? "perspective" : "orthographic") << ", the camera's scale " << scale << ", margin " << margin);
    auto view = ortho();
    auto& c = view.steps[0];
    // Turned by 30 degrees about its axis and 40 about its own x, and away from the origin.
    c.view_from_world = {.866025404f, .383022222f, .321393805f, 0, -.5f, .663413948f, .556670399f, 0, 0, -.642787610f, .766044443f, 0, .3f, -.2f, -5, 1};
    for (float& e : c.view_from_world) e /= scale;
    c.view_from_world[15] = 1;
    if (perspective) c.projection = schema::Projection::Perspective, c.vertical_fov = .7f;
    scene::DescriptionBuilder b;
    b.view(view);
    b.draw3(scene::Draw3{.model = {identity}, .material = {{0.5f, 0.25f, 1, 1}}});
    b.overlay_step({});
    const auto p = prepare_view(*b.finish(), preset(), {});
    const auto range = raster_depth(view.steps[0]);
    const SurfaceCamera s = surface_camera(view.steps[0], 200, 100, margin);
    EXPECT_EQ(s.width, 200 + 2 * margin);
    EXPECT_EQ(s.height, 100 + 2 * margin);
    for (const auto& [x, y, depth] : {std::array{0.f, 0.f, 2.f}, {200.f, 100.f, 7.f}, {31.5f, 77.25f, 3.f}}) {
      std::array<float, 4> at{0, 0, 0, 1}, clip{};
      for (int a = 0; a < 3; ++a) at[a] = s.origin[a] + s.ahead[a] * depth + (s.across[a] * x + s.down[a] * y) * (perspective ? depth : 1);
      for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k) clip[r] += p.records[0].mvp[4 * k + r] * at[k];
      EXPECT_NEAR((clip[0] / clip[3] + 1) * 100, x - margin, 1e-3);
      EXPECT_NEAR((1 - clip[1] / clip[3]) * 50, y - margin, 1e-3);
      // `depth` is in the scene's units, whatever the camera's own are.
      EXPECT_NEAR(clip[3], perspective ? depth / scale : 1, 1e-5);
      EXPECT_NEAR(clip[2] / clip[3], perspective ? (9 / (depth / scale) - 1) / 8 : (9 - depth / scale) / 8, 1e-5);
      EXPECT_NEAR(clip[2] / clip[3], range[0] + (perspective ? range[1] / depth : range[1] * depth), 1e-5);
    }
    EXPECT_NEAR(s.pixel, perspective ? 2 * std::tan(.35) / 100 : .03 * scale, 1e-6);
  }
}

// The shader reads a surface's colour from its position before the model (tier1_geometry.slang, vsMesh): the same sum
// here, for a model that flattens the surface within the shutter.
TEST(View3dPrepare, AColourByValueStaysOnTheSurfaceWhateverItsModel) {
  scene::DescriptionBuilder b;
  b.view(ortho());
  const auto stops = scene::make_stop_list({{0, {1, 0, 0, 1}}, {0.5f, {0, 1, 0, 1}}, {0.5f, {0, 0, 1, 1}}, {1, {1, 1, 1, 1}}},
                                           schema::Interpolation::Linear, false);
  scene::Draw3 d;
  d.domain = RadiometricDomain::SceneReferred;
  d.model = {identity, scene::Mat4{0, 2, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 3, -4, 5, 1}};
  d.material.base_color = {0, 0, 0, 1};
  d.color_by = scene::ValueColor{schema::SurfaceValue::Z, -2, 6, stops};
  b.draw3(d);
  d.color_by->value = schema::SurfaceValue::X;
  d.color_by->low = d.color_by->high = 1;  // no width
  b.draw3(d);
  b.draw3(scene::Draw3{.model = {identity}, .material = {{0.5f, 0.25f, 1, 1}}});
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, 2).has_errors());
  const auto p = prepare_view(*desc, preset(), {});
  ASSERT_EQ(p.record_count, 3u + 64u);  // one list, held once
  for (uint32_t k = 0; k < 2; ++k) {
    const auto* r = p.records.data() + k * p.record_count;
    for (const std::array<float, 3> at : {std::array<float, 3>{0, 0, 0}, {1, 2, 3}, {-1, 5, 6}, {4, 0, -2}})
      EXPECT_NEAR(r[0].base[0] * at[0] + r[0].base[1] * at[1] + r[0].base[2] * at[2] + r[0].params[1], (at[2] + 2) / 8, 1e-6);
    EXPECT_EQ(r[0].meta[3], 3u);
    EXPECT_EQ(r[1].meta[3], 3u);
    EXPECT_EQ(r[1].params[1], 0.5f);
    EXPECT_EQ(r[2].meta[3], 0u);
    EXPECT_EQ(r[2].base[1], 0.25f);
    const auto entry = [&](uint32_t e) { return std::span(r[3 + e / 4].mvp + 4 * (e % 4), 3); };
    EXPECT_EQ(entry(0)[0], 1);
    EXPECT_NEAR(entry(51)[1], 0.4f, 1e-6);  // two fifths of the way to green, in linear light
    EXPECT_GT(entry(127)[1], 0.99f);
    EXPECT_GT(entry(128)[2], 0.99f);  // the hard stop, one entry wide
    EXPECT_NEAR(entry(255)[0], 1, 1e-6);
  }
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
  d.model[1].turn[0] = -2;
  d.model[1].turn[4] = 1;  // shear: the normal matrix must be the inverse *transpose*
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

// A lamp that is lit at the ends of the shutter and dim, or out, between them.
TEST(View3dPrepare, ALampsStepsAreItsOwnAndTheirMeanFollowsWhereItOnlyDims) {
  const scene::LampValue on{{0, 0, 2}, {}, {1, 0.5f, 0}, 12}, dim{{0, 0, 2}, {}, {0, 1, 0}, 6}, turned{{0, 3, 4}, {}, {1, 1, 1}, 12};
  auto settings = preset();
  settings.shutter_steps = 4;
  const auto prepared = [&](const scene::LampValue& between, bool moves) {
    scene::DescriptionBuilder b;
    auto view = ortho();
    view.exposure_ev100 = 1;
    b.view(view);
    b.lamp({.value = {{on, between}, {0, 1, 1, 0}}});
    b.sky({{{{6, 6, 6}, {6, 6, 6}, {6, 6, 6}}, {}}, {0, 0, 0, 1}});
    auto aside = identity;
    aside[12] = 1;
    scene::Draw3 d;
    d.domain = RadiometricDomain::SceneReferred;
    d.model = {identity};
    if (moves) d.model = {identity, aside, identity, aside};
    b.draw3(d);
    b.overlay_step({});
    const auto desc = b.finish();
    EXPECT_FALSE(scene::validate_description(*desc, 4).has_errors());
    return prepare_view(*desc, settings, {});
  };
  constexpr double kExposure = 1 / 2.4;
  for (const auto& between : {dim, scene::LampValue{}, turned}) {
    const bool lit = between.strength != 0, turns = between.direction[1] != 0;
    const auto p = prepared(between, false);
    ASSERT_EQ(p.steps3d, 4u);
    for (uint32_t k = 0; k < 4; ++k) {
      const bool inner = k == 1 || k == 2;
      const auto& u = p.steps[k];
      const auto& v = inner ? between : on;
      for (int c = 0; c < 3; ++c) {
        EXPECT_FLOAT_EQ(u.lightE[0][c], float(double(v.color[c]) * v.strength * kExposure)) << k;
        EXPECT_FLOAT_EQ(u.env[c], float(k < 3 ? 6 * kExposure : 0)) << k;
      }
      EXPECT_FLOAT_EQ(u.lightDir[0][1], inner && turns ? 0.6f : 0) << k;
      EXPECT_FLOAT_EQ(u.lightDir[0][2], !inner ? 1 : turns ? 0.8f : lit ? 1 : 0) << k;
    }
    ASSERT_EQ(p.steps.size(), turns ? 4u : 5u);
    ASSERT_EQ(p.records.size(), p.steps.size() * p.record_count);
    if (turns) continue;
    const auto& mean = p.steps[4];
    for (int c = 0; c < 3; ++c) {
      EXPECT_FLOAT_EQ(mean.lightE[0][c], (p.steps[0].lightE[0][c] + p.steps[1].lightE[0][c]) / 2);
      EXPECT_FLOAT_EQ(mean.env[c], float(4.5 * kExposure));
    }
    EXPECT_EQ(mean.lightDir[0][2], 1);
    EXPECT_EQ(mean.camPos[2], p.steps[0].camPos[2]);
    EXPECT_EQ(mean.band[1], 1u);
    EXPECT_EQ(std::memcmp(p.records.data() + 4 * p.record_count, p.records.data(), p.record_count * sizeof(DrawRecord)), 0);
  }
  EXPECT_EQ(prepared(dim, true).steps.size(), 4u);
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

// The analytic filter sees the whole pixel, not four point samples of the
// outline. The proxy must launch it at every lane of this positive pixel.
// Check the prepared vertex inputs, not a second implementation of padding.
TEST(View3dPrepare, CardSupportIsIndependentOfPathCoordinates) {
  auto s = preset();
  s.output_width = s.output_height = 64;
  using namespace plane_trial;
  const auto desc = squares(s.output_width, s.output_height);
  ASSERT_FALSE(scene::validate_description(*desc, s.shutter_steps).has_errors());
  auto p = detail::prepare_tier1(*desc, s, {});
  ASSERT_EQ(p.glyphs.size(), std::size(bases));
  const auto boxes = plane_boxes(p, 64, 64);
  ASSERT_TRUE(boxes);
  const auto production = prepare_view(*desc, s, {}).glyphs;
  const auto& clip = p.records.at(0).mvp;
  ASSERT_EQ(clip[0], 1.f/32);
  ASSERT_EQ(clip[5], 1.f/32);
  ASSERT_EQ(clip[15], 1.f);
  ASSERT_GT(clip[14], 0.f);
  ASSERT_LT(clip[14], 1.f);
  constexpr scene::Vec2 samples[] = {{.375f,.125f}, {.875f,.375f}, {.125f,.625f}, {.625f,.875f}};
  constexpr uint32_t legacy[] = {0, 9, 6, 15, 6};
  for (size_t k = 0; k < p.glyphs.size(); ++k) {
    SCOPED_TRACE(k);
    const auto& source = p.glyphs[k];
    const auto& path = desc->scene3->cards.front().content->draws[k].geometry.path->points;
    ASSERT_EQ(path.size(), 4u);
    const auto& [a, b, c, d] = source.xf;
    for (size_t i = 0; i < path.size(); ++i) {
      const auto [x, y] = path[i];
      ASSERT_EQ(a*x + c*y + source.xfe[0], centre(int(k)) + radius * corners[i][0]);
      ASSERT_EQ(b*x + d*y + source.xfe[1], -.5f + radius * corners[i][1]);
    }
    auto support = [&](const CardGlyph& g) {
      const auto& [aa, bb, cc, dd] = g.xf;
      uint32_t mask = 0;
      for (uint32_t j = 0; j < 4; ++j) {
        const double x = samples[j][0] + centre(int(k)) - .5 - g.xfe[0];
        const double y = -samples[j][1] - g.xfe[1];
        const double u = (dd*x - cc*y) / (aa*dd - bb*cc);
        const double v = (aa*y - bb*x) / (aa*dd - bb*cc);
        if (g.box[0] < u && u < g.box[2] && g.box[1] < v && v < g.box[3]) mask |= 1u << j;
      }
      return mask;
    };
    EXPECT_EQ(support(source), legacy[k]);  // Tier 1's padding, the control.
    EXPECT_EQ(support(production[k]), 15u);
    // Keep even the highly sheared outline tight in card space.
    EXPECT_FLOAT_EQ(production[k].box[2] - production[k].box[0], 2 + 2*radius);
    EXPECT_FLOAT_EQ(production[k].box[3] - production[k].box[1], 2 + 2*radius);
    const auto& g = boxes->at(k);
    EXPECT_EQ(support(g), 15u);
    EXPECT_EQ(g.box[2] - g.box[0], 2 + 2*radius);  // Even after shear by 32.
    EXPECT_EQ(g.box[3] - g.box[1], 2 + 2*radius);
  }
  p.records[0].meta[0] &= ~kFlagDisplay;
  EXPECT_FALSE(plane_boxes(p, 64, 64));
  p.records[0].meta[0] |= kFlagDisplay;
  p.records[0].mvp[3] = .25f;
  EXPECT_FALSE(plane_boxes(p, 64, 64));
}

TEST(View3dPrepare, CardSupportCoversEveryStepAndKeepsClippedOrLitGlyphs) {
  auto s = preset();
  s.output_width = s.output_height = 64;
  auto view = ortho();
  view.frame_size = {64, 64};
  view.steps.front().ortho_height = 64;
  auto perspective = view.steps.front();
  perspective.projection = schema::Projection::Perspective;
  perspective.ortho_height = 0;
  perspective.vertical_fov = float(2 * std::atan(2.5));
  view.steps.push_back(perspective);
  auto clipped = identity;
  clipped[14] = 4;  // on near
  auto tilted = identity;
  tilted[2] = .125f;
  scene::DescriptionBuilder b;
  b.view(view);
  auto mark = plane_trial::squares(64, 64)->scene3->cards.front().content->draws.front();
  mark.transform[4] = 0;
  b.card({identity}, RadiometricDomain::DisplayReferred, {mark}, 1);
  b.card({tilted}, RadiometricDomain::DisplayReferred, {mark}, 2);
  b.card({clipped}, RadiometricDomain::DisplayReferred, {mark}, 3);
  b.card({identity}, RadiometricDomain::SceneReferred, {mark}, 4);
  b.card({identity, clipped}, RadiometricDomain::DisplayReferred, {mark}, 5);  // at one step only
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, s.shutter_steps).has_errors());
  const auto before = detail::prepare_tier1(*desc, s, {}), p = prepare_view(*desc, s, {});
  ASSERT_EQ(p.glyphs.size(), 5u);
  ASSERT_EQ(p.steps3d, 2u);
  // A pixel is one unit at the first step and 25/64 at the second.
  EXPECT_NEAR(p.glyphs[0].box[2], plane_trial::radius + 1, 1e-6);
  EXPECT_LT(p.glyphs[1].box[0], -plane_trial::radius - .875);
  EXPECT_GT(p.glyphs[1].box[2], plane_trial::radius + .875);
  for (size_t i : {2u, 3u, 4u})
    EXPECT_EQ(std::memcmp(&p.glyphs[i], &before.glyphs[i], sizeof(CardGlyph)), 0) << i;
}

// Marks at least a few pixels wide have room in their ordinary padding,
// turned or tilted, and keep it to the byte beside one that does not.
TEST(View3dPrepare, MarksWithRoomKeepTheirQuads) {
  auto s = preset();
  s.output_width = s.output_height = 256;
  auto view = ortho();
  view.frame_size = {256, 256};
  auto& cam = view.steps.front();
  cam.projection = schema::Projection::Perspective;
  cam.ortho_height = 0;
  cam.vertical_fov = float(2 * std::atan(.5));  // 5/256 a pixel at the card
  auto tilted = identity;
  tilted[2] = .5f;
  auto mark = plane_trial::squares(256, 256)->scene3->cards.front().content->draws.front();
  std::vector<scene::Draw2> ink;
  for (float turn : {0.f, .5f, .7853982f, 1.2f}) {
    const float c = .08f * std::cos(turn), n = .08f * std::sin(turn);  // about 8 pixels
    mark.transform = {c, n, -n, c, .4f * float(ink.size()) - .6f, .1f};
    ink.push_back(mark);
  }
  auto mixed = ink;
  mark.transform = {.002f, 0, 0, .002f, 0, -.3f};
  mixed.push_back(mark);
  scene::DescriptionBuilder b;
  b.view(view);
  b.card({identity}, RadiometricDomain::DisplayReferred, ink, 1);
  b.card({tilted}, RadiometricDomain::DisplayReferred, ink, 2);
  b.card({tilted}, RadiometricDomain::DisplayReferred, mixed, 3);
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, s.shutter_steps).has_errors());
  const auto before = detail::prepare_tier1(*desc, s, {}), p = prepare_view(*desc, s, {});
  ASSERT_EQ(p.glyphs.size(), 13u);
  for (size_t i = 0; i < 12; ++i)
    EXPECT_EQ(std::memcmp(&p.glyphs[i], &before.glyphs[i], sizeof(CardGlyph)), 0) << i;
  EXPECT_NE(std::memcmp(&p.glyphs[12], &before.glyphs[12], sizeof(CardGlyph)), 0);
}

// From the projection alone: a sample lies within 3/8 of its pixel's
// centre and ink within 1/2, along both axes. Every point that far from
// the outline on screen must be inside the quad, at every step.
TEST(View3dPrepare, CardQuadsHoldEveryLaneNearInk) {
  auto s = preset();
  s.output_width = s.output_height = 256;
  std::mt19937 random(7);
  auto in = [&](double lo, double hi) { return lo + (hi - lo) * (double(random()) / 0xffffffffu); };
  size_t changed = 0, kept = 0;
  for (int trial = 0; trial < 300; ++trial) {
    SCOPED_TRACE(trial);
    auto view = ortho();
    view.frame_size = {256, 256};
    auto& cam = view.steps.front();
    cam.projection = schema::Projection::Perspective;
    cam.ortho_height = 0;
    cam.vertical_fov = float(2 * std::atan(.5));
    std::vector<scene::Mat4> planes;
    const double yaw = in(-1, 1), roll = in(-3, 3);
    for (int k = 0; k < 2; ++k) {
      const double y = yaw + .1 * k, cy = std::cos(y), sy = std::sin(y), cr = std::cos(roll), sr = std::sin(roll);
      auto m = identity;
      m[0] = float(cy*cr), m[1] = float(sr), m[2] = float(-sy*cr);
      m[4] = float(-cy*sr), m[5] = float(cr), m[6] = float(sy*sr);
      m[8] = float(sy), m[9] = 0, m[10] = float(cy);
      m[12] = float(.1 * k);
      planes.push_back(m);
    }
    auto mark = plane_trial::squares(256, 256)->scene3->cards.front().content->draws.front();
    std::vector<scene::Draw2> ink;
    // Half the cards hold marks alike, where one bound can settle all.
    const bool alike = trial % 2;
    const double common = in(std::log(.02), std::log(.2));
    for (int i = 0; i < 6; ++i) {
      const double size = std::exp(alike ? common : in(std::log(1e-3), std::log(.2)));
      const double thin = alike ? 1 : in(.05, 1), t = in(-3, 3), shear = alike ? 0 : in(-2, 2);
      const double c = std::cos(t) * size, n = std::sin(t) * size;
      mark.transform = {float(c), float(n), float((shear*c - n) * thin), float((shear*n + c) * thin),
                        float(in(-1, 1)), float(in(-1, 1))};
      ink.push_back(mark);
    }
    scene::DescriptionBuilder b;
    b.view(view);
    b.card(planes, RadiometricDomain::DisplayReferred, ink, 1);
    b.overlay_step({});
    const auto desc = b.finish();
    ASSERT_FALSE(scene::validate_description(*desc, s.shutter_steps).has_errors());
    const auto before = detail::prepare_tier1(*desc, s, {}), p = prepare_view(*desc, s, {});
    ASSERT_EQ(p.glyphs.size(), 6u);
    for (size_t i = 0; i < 6; ++i) {
      ++(std::memcmp(&p.glyphs[i], &before.glyphs[i], sizeof(CardGlyph)) ? changed : kept);
      const auto& g = p.glyphs[i];
      const auto& from = ink[i].transform;
      const auto& path = ink[i].geometry.path->points;
      for (uint32_t k = 0; k < 2; ++k) {
        const auto& m = p.records.at(size_t(k) * p.record_count).mvp;
        // plane (x, y, 1) to centred pixels, homogeneous
        const double f[3][3] = {{128.*m[0], 128.*m[4], 128.*m[12]}, {-128.*m[1], -128.*m[5], -128.*m[13]}, {m[3], m[7], m[15]}};
        const double det = f[0][0]*(f[1][1]*f[2][2]-f[1][2]*f[2][1]) - f[0][1]*(f[1][0]*f[2][2]-f[1][2]*f[2][0]) +
                           f[0][2]*(f[1][0]*f[2][1]-f[1][1]*f[2][0]);
        for (size_t e = 0; e < 4 * 8; ++e) {
          const auto a = path[e / 8], z = path[(e / 8 + 1) % 4];
          const double w = double(e % 8) / 8, px = a[0] + w*(z[0]-a[0]), py = a[1] + w*(z[1]-a[1]);
          const double u[3] = {from[0]*px + from[2]*py + from[4], from[1]*px + from[3]*py + from[5], 1};
          double q[3]{};
          for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) q[r] += f[r][c] * u[c];
          ASSERT_GT(q[2], 0);
          for (double dx : {-.875, .875}) for (double dy : {-.875, .875}) {
            const double t[3] = {q[0]/q[2] + dx, q[1]/q[2] + dy, 1};
            double v[3];  // Cramer's rule back to the plane
            for (int c = 0; c < 3; ++c) {
              double h[3][3];
              for (int r = 0; r < 3; ++r) for (int j = 0; j < 3; ++j) h[r][j] = j == c ? t[r] : f[r][j];
              v[c] = (h[0][0]*(h[1][1]*h[2][2]-h[1][2]*h[2][1]) - h[0][1]*(h[1][0]*h[2][2]-h[1][2]*h[2][0]) +
                      h[0][2]*(h[1][0]*h[2][1]-h[1][1]*h[2][0])) / det;
            }
            const double x = v[0]/v[2] - g.xfe[0], y = v[1]/v[2] - g.xfe[1];
            const double gd = double(g.xf[0])*g.xf[3] - double(g.xf[1])*g.xf[2];
            const double gx = (g.xf[3]*x - g.xf[2]*y) / gd, gy = (g.xf[0]*y - g.xf[1]*x) / gd;
            ASSERT_TRUE(g.box[0] <= gx && gx <= g.box[2] && g.box[1] <= gy && gy <= g.box[3])
                << "glyph " << i << " step " << k << " at " << gx << "," << gy;
          }
        }
      }
    }
  }
  EXPECT_GT(changed, 200u);
  EXPECT_GT(kept, 200u);
}

TEST(View3dPrepare, RetainsTightRotatedSupportAndRejectsUnsafeRasterCancellation) {
  auto s = preset();
  s.output_width = s.output_height = 64;
  auto view = ortho();
  view.frame_size = {64, 64};
  view.steps.front().ortho_height = 64;
  view.steps.front().view_from_world[12] = 1.5f;
  scene::DescriptionBuilder b;
  b.view(view);
  auto line = square();
  line.geometry = scene::GeometryRef::generated(
      scene::make_path32({0, 1, 1, 1, 4}, {{-1024, 0}, {1024, 0}, {1024, 1}, {-1024, 1}}));
  // A 45-degree rotation. Stock launches ~2051 x 4; the plane AABB
  // covers the entire viewport even though those extra pixels are empty.
  const float u = std::sqrt(.5f);
  line.transform = {u, u, -u, u, 0, 0};
  b.card({identity}, RadiometricDomain::DisplayReferred, {line}, 1);

  // The inverse map puts the right edge at +.5. The float MVP loses
  // the view's +1.5, making a one-pixel pad insufficient at this origin.
  constexpr float big = 0x1p25f;
  auto plane = identity;
  plane[12] = -big - 8;
  auto mark = plane_trial::squares(64, 64)->scene3->cards.front().content->draws.front();
  mark.transform = {7, 0, 0, 1, big, -.5f};
  b.card({plane}, RadiometricDomain::DisplayReferred, {mark}, 2);

  // The converse: a large origin in path coordinates rather than the
  // plane. The stock transform can lose its short side before the
  // translation cancels. Don't select it on ideal margins alone.
  constexpr float offset = 0x1p24f + 4096;
  auto shifted = square();
  shifted.geometry = scene::GeometryRef::generated(scene::make_path32(
      {0, 1, 1, 1, 4}, {{offset-1022, .25f}, {offset+1022, .25f}, {offset+1022, 1}, {offset-1022, 1}}));
  shifted.transform = {1, 1, -1, 1, -offset, -offset};
  b.card({identity}, RadiometricDomain::DisplayReferred, {shifted}, 3);
  // The same line sheared: its padding is half a unit short in y. The
  // plane's box would again cover the viewport.
  line.transform = {1, 1, 0, 1, 0, 0};
  b.card({identity}, RadiometricDomain::DisplayReferred, {line}, 4);
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, s.shutter_steps).has_errors());
  const auto before = detail::prepare_tier1(*desc, s, {});
  const auto upload = prepare_view(*desc, s, {}).glyphs;
  ASSERT_EQ(upload.size(), 4u);
  for (size_t i : {0u, 1u})
    EXPECT_EQ(std::memcmp(&upload[i], &before.glyphs[i], sizeof(CardGlyph)), 0) << i;
  EXPECT_EQ(upload[2].xfe[0], 0.f);
  EXPECT_EQ(upload[2].box[0], -1024.f);
  EXPECT_EQ(upload[2].box[3], 1024.f);
  EXPECT_EQ(upload[3].xf[1], 1.f);
  EXPECT_FLOAT_EQ(before.glyphs[3].box[1], -1.5f);
  EXPECT_FLOAT_EQ(upload[3].box[1], -2.f);
  EXPECT_FLOAT_EQ(upload[3].box[3], 3.f);
  EXPECT_LT(upload[3].box[2] - upload[3].box[0], 2051.f);
}

// A card read as a picture has no glyphs to cover. One beside it drawn from its paths is covered as by itself, at the
// depth that the order among cards gives it.
TEST(View3dPrepare, CardSupportLeavesPicturedCardsAndHeedsTheOthersDepth) {
  auto s = preset();
  s.output_width = s.output_height = 64;
  auto view = ortho();
  view.frame_size = {64, 64};
  view.steps.front().ortho_height = 64;
  auto mark = plane_trial::squares(64, 64)->scene3->cards.front().content->draws.front();
  scene::DescriptionBuilder b;
  b.view(view);
  for (uint32_t card = 0; card < 3; ++card) b.card({identity}, RadiometricDomain::DisplayReferred, {mark}, 1 + card);
  b.overlay_step({});
  const auto desc = b.finish();
  const auto before = detail::prepare_tier1(*desc, s, {}), all = prepare_view(*desc, s, {});
  ASSERT_EQ(all.glyphs.size(), 3u);
  // The last one is brought nearer than the camera sees.
  const auto p = prepare_view(*desc, s, {}, [](uint32_t card) { return CardRead{card == 0, card == 2 ? 16. : 1.}; });
  ASSERT_EQ(p.cards.size(), 2u);
  ASSERT_EQ(p.glyphs.size(), 2u);
  EXPECT_EQ(p.cards[0].draw, 1u);
  EXPECT_NE(std::memcmp(all.glyphs[1].box, before.glyphs[1].box, sizeof(CardGlyph::box)), 0);
  EXPECT_EQ(std::memcmp(p.glyphs[0].box, all.glyphs[1].box, sizeof(CardGlyph::box)), 0);
  EXPECT_EQ(std::memcmp(p.glyphs[1].box, before.glyphs[2].box, sizeof(CardGlyph::box)), 0);
}

// A card that grows out of nothing in the shutter: the steps at which it is tiny ask for a padding that would be the
// whole frame at the others. They don't get it, nor do they keep the others from theirs.
TEST(View3dPrepare, CardSupportStaysSmallWhereACardGrowsFromNothing) {
  auto s = preset();
  s.output_width = 1920, s.output_height = 1080, s.shutter_steps = 8;
  auto view = ortho();
  view.frame_size = {1920, 1080};
  auto& cam = view.steps.front();
  cam.projection = schema::Projection::Perspective;
  cam.ortho_height = 0;
  cam.vertical_fov = float(2 * std::atan(.5));  // 5 away: 216 px to a unit
  auto letter = plane_trial::squares(1920, 1080)->scene3->cards.front().content->draws.front(), mark = letter;
  letter.transform = {.1f, 0, 0, .1f, -.5f, 0};   // 13 px at the last step
  mark.transform = {.002f, 0, 0, .002f, .5f, 0};  // a quarter of one
  for (const float from : {0.f, 1e-4f, 1e-3f}) {
    SCOPED_TRACE(from);
    std::vector<scene::Mat4> planes;
    for (uint32_t k = 0; k < s.shutter_steps; ++k) {
      auto m = identity;
      m[0] = m[5] = m[10] = from + (.3f - from) * float(k) / float(s.shutter_steps - 1);
      planes.push_back(m);
    }
    scene::DescriptionBuilder b;
    b.view(view);
    b.card(planes, RadiometricDomain::DisplayReferred, {letter, mark}, 1);
    b.overlay_step({});
    const auto desc = b.finish();
    ASSERT_FALSE(scene::validate_description(*desc, s.shutter_steps).has_errors());
    const auto before = detail::prepare_tier1(*desc, s, {}), p = prepare_view(*desc, s, {});
    ASSERT_EQ(p.glyphs.size(), 2u);
    const auto wide = [](const CardGlyph& g) { return .3 * 216 * g.xf[0] * (g.box[2] - g.box[0]); };  // px at the last step
    EXPECT_EQ(std::memcmp(&p.glyphs[0], &before.glyphs[0], sizeof(CardGlyph)), 0);
    EXPECT_LE(wide(p.glyphs[1]), .3 + 2 * 4.1);
    EXPECT_LT(wide(before.glyphs[1]), 1);
    EXPECT_GE(wide(p.glyphs[1]), .25 + 2 * .875);
  }
}

// The surfaces with a grid, whatever is drawn between them, one after another in the product of their group.
TEST(View3dPrepare, SurfacesKeepTheirDrawIndicesAndStepCounts) {
  scene::Draw3 d;
  d.kind = scene::Draw3::Kind::Kernel;
  d.model = {identity};
  auto grid = [&](uint32_t u, uint32_t v, std::vector<float> leaves, bool translucent) {
    d.kernel.u_samples = u;
    d.kernel.v_samples = v;
    d.kernel.leaf_count = 1;
    d.kernel.params = std::move(leaves);
    d.translucent = translucent;
    d.material.base_color = {1, 1, 1, translucent ? .5f : 1.f};
    return d;
  };
  scene::DescriptionBuilder b;
  b.view(ortho());
  b.draw3(grid(0, 4, {1}, false));  // empty: no triangles, no element
  b.draw3(grid(3, 4, {1}, true));
  scene::Draw3 mesh;
  mesh.model = {identity};
  mesh.mesh.bytes[0] = 7;
  b.draw3(mesh);
  b.draw3(grid(2, 5, {1, 2}, false));
  b.overlay_step({});
  const auto desc = b.finish();
  const auto p = prepare_view(*desc, preset(), {});
  EXPECT_EQ(p.steps3d, 2u);
  EXPECT_EQ(p.opaque, (std::vector<uint32_t>{2, 3}));
  EXPECT_EQ(p.translucent, (std::vector<uint32_t>{1}));
  ASSERT_EQ(p.meshes.size(), 4u);
  EXPECT_EQ(p.meshes[2], mesh.mesh);
  ASSERT_EQ(p.surfaces.size(), 2u);
  EXPECT_EQ(p.surface(0), nullptr);
  EXPECT_EQ(p.surface(2), nullptr);
  ASSERT_EQ(p.surface(1), &p.surfaces[0]);
  ASSERT_EQ(p.surface(3), &p.surfaces[1]);
  EXPECT_EQ(p.surfaces[0].layout, exprnodes::streams_layout(3, 4, 1));
  EXPECT_EQ(p.surfaces[0].indices(), 6u * 2 * 3);
  EXPECT_EQ(p.surfaces[1].layout, exprnodes::streams_layout(2, 5, 2));
  EXPECT_EQ(p.surfaces[1].indices(), 6u * 1 * 4);
  EXPECT_EQ(p.surface_groups, 1u);
  EXPECT_EQ(p.surfaces[0].vertices(0), 0u);
  EXPECT_EQ(p.surfaces[1].vertices(1), p.surfaces[0].layout.bytes() + p.surfaces[1].layout.draw_offset(1));
  EXPECT_EQ(p.surfaces[1].triangles(1), p.surfaces[0].layout.bytes() + p.surfaces[1].layout.index_offset(1));
}

// The images follow every other record, a head and an entry for each, and a draw without one has a record as before.
TEST(View3dPrepare, ImagesOnSurfacesAreEntriesPastTheRecords) {
  using enum schema::SurfaceMapKind;
  scene::Draw3 d;
  d.model = {identity};
  d.mesh.bytes[0] = 7;
  const auto with = [&](std::vector<schema::SurfaceMapKind> kinds) {
    scene::Draw3 o = d;
    for (const auto kind : kinds) {
      scene::SurfaceMap m;
      m.kind = kind, m.image.bytes[0] = std::uint8_t(kind) + 1;
      m.to_image = {1, 2, 3, 4, 5, 6};
      m.strength = .5f, m.uv_set = kind == Occlusion, m.alpha = kind == Color;
      o.maps.push_back(m);
    }
    return o;
  };
  const auto of = [&](std::vector<scene::Draw3> draws) {
    scene::DescriptionBuilder b;
    b.view(ortho());
    for (auto& o : draws) b.draw3(o);
    return prepare_view(*b.finish(), preset(), {});
  };
  const auto none = of({d, d, d}), p = of({with({Color, Normal, Occlusion}), d, with({MetalRoughness})});
  EXPECT_TRUE(none.images.empty());
  EXPECT_EQ(none.record_count, 3u);
  ASSERT_EQ(p.images.size(), 2u);
  EXPECT_EQ(p.record_count, 5u);  // six entries
  EXPECT_EQ(p.images[0].draw, 0u);
  EXPECT_EQ(p.images[0].first, 3 * kImagesARecord);
  EXPECT_EQ(p.images[1].draw, 2u);
  EXPECT_EQ(p.images[1].first, 3 * kImagesARecord + 4);
  EXPECT_EQ(std::memcmp(&p.records[1], &none.records[1], sizeof(DrawRecord)), 0);
  EXPECT_EQ(p.records[0].meta[0] >> 2, (1u << 0 | 1u << 2 | 1u << 3) | p.images[0].first << 6);
  EXPECT_EQ(p.records[2].meta[0] >> 2, 1u << 1 | p.images[1].first << 6);
  abi::SurfaceImage e[4];
  std::memcpy(e, reinterpret_cast<const std::byte*>(p.records.data()) + p.images[0].first * sizeof e[0], sizeof e);
  EXPECT_EQ(std::vector(e[1].u, e[1].u + 3), (std::vector<float>{1, 3, 5}));
  EXPECT_EQ(std::vector(e[1].v, e[1].v + 3), (std::vector<float>{2, 4, 6}));
  EXPECT_EQ(e[1].bits, 2u);
  EXPECT_EQ(e[2].bits, 0u);
  EXPECT_EQ(e[3].bits, 1u);
  EXPECT_EQ(e[3].strength, .5f);
}

TEST(View3dPrepare, RefusesLeavesOfAnotherShutterAndMissingCardResources) {
  scene::DescriptionBuilder b;
  b.view(ortho());
  scene::Draw3 kernel;
  kernel.kind = scene::Draw3::Kind::Kernel;
  kernel.kernel.u_samples = kernel.kernel.v_samples = 2;
  kernel.kernel.leaf_count = 2;
  kernel.kernel.params = {1, 2, 3};
  kernel.model = {identity};
  b.draw3(kernel);
  b.overlay_step({});
  EXPECT_THROW(prepare_view(*b.finish(), preset(), {}), std::invalid_argument);

  b.view(ortho());
  auto draw = square();
  draw.geometry = scene::GeometryRef::resource({});
  b.card({identity}, RadiometricDomain::DisplayReferred, {draw});
  b.overlay_step({});
  const auto card = b.finish();
  ASSERT_FALSE(scene::validate_description(*card, 2).has_errors());
  EXPECT_THROW(prepare_view(*card, preset(), {}), std::invalid_argument);
}

// C2's gradients and blend modes on a card are refused, never drawn as a solid colour.
TEST(View3dPrepare, RefusesAGradientAndABlendModeOnACard) {
  auto graded = square(), blended = square();
  graded.paint = scene::PaintKind::Linear;
  graded.color = {0, 0, 0, 1};
  auto g = std::make_shared<scene::Gradient>();
  g->stops = scene::make_stop_list({{0, {1, 0, 0, 1}}, {1, {0, 0, 1, 1}}}, schema::Interpolation::Encoded, false);
  g->to = {1, 0};
  graded.gradient = g;
  blended.blend = schema::BlendMode::Plus;
  for (const auto& [draw, says] : {std::pair{graded, "a gradient on a card"}, {blended, "a blend mode on a card"}}) {
    scene::DescriptionBuilder b;
    b.view(ortho());
    b.card({identity}, RadiometricDomain::DisplayReferred, {draw});
    b.overlay_step({});
    try {
      prepare_view(*b.finish(), preset(), {});
      ADD_FAILURE() << "accepted; expected " << says;
    } catch (const std::invalid_argument& e) {
      EXPECT_NE(std::string(e.what()).find(says), std::string::npos) << e.what();
    }
  }
}

}  // namespace
}  // namespace palladion::render::view3d
