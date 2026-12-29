// CPU only: W-3d from the snapshot bridge, and analytical descriptions built at N1's boundary.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
#include <span>
#include <stdexcept>
#include <vector>

#include "placed.h"
#include "plane_proxy.h"
#include "palladion/ir/light_colour.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/stop_colours.h"

namespace palladion::render::view3d {
namespace {

using schema::RadiometricDomain;
using std::uint32_t;

std::vector<uint32_t> listed(std::span<const uint32_t> draws) { return {draws.begin(), draws.end()}; }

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
    ASSERT_EQ(p.list->meshes.size(), 13u);
    EXPECT_EQ(listed(p.list->opaque()), (std::vector<uint32_t>{0, 1, 2, 3, 4}));
    EXPECT_EQ(listed(p.list->translucent()), (std::vector<uint32_t>{5, 6, 7, 8, 9, 10, 11, 12}));
    EXPECT_EQ(p.list->meshes[11], p.list->meshes[12]);
    ASSERT_EQ(p.list->entities.size(), p.list->meshes.size());
    ASSERT_EQ(p.entities.size(), w.summary().glyphs);
    ASSERT_EQ(p.draw_count, 22u);
    for (uint32_t i = 0; i < p.list->meshes.size(); ++i) {
      EXPECT_EQ(p.list->meshes[i], s.draw(i).mesh);
      EXPECT_FALSE(reads.contains(p.list->meshes[i]));
      EXPECT_EQ(p.list->entities[i], i + 1);
      EXPECT_EQ(p.double_sided(i), i >= 5);
    }
    ASSERT_EQ(p.steps3d, settings.shutter_steps);
    ASSERT_EQ(p.steps.size(), p.steps3d);
    EXPECT_EQ(p.steps.front().camPos[3], 1.0f);
    EXPECT_NE(p.steps.front().camPos[0], p.steps.back().camPos[0]);
    ASSERT_EQ(p.cards.size(), 9u);
    ASSERT_FALSE(p.glyphs.empty());
    ASSERT_EQ(p.record_count, 1 + 18u + p.glyphs.size());
    ASSERT_EQ(p.records.size(), p.steps3d * p.record_count);
    for (const auto& g : p.glyphs) {
      ASSERT_GE(g.meta[0], 13u);
      ASSERT_LT(g.meta[0], p.draw_count);
      const std::uint32_t slot = p.card(0, g.meta[0]).meta[2] + g.meta[1] - 13;
      ASSERT_LT(slot, p.entities.size());
      EXPECT_EQ(p.entities[slot], g.meta[0] + 1);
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

// Cameras of both kinds, turned by 30 degrees about the axis and 40 about their own x, and away from the origin. One with a
// margin has a lens that moves its picture.
struct Looks {
  bool perspective;
  float scale;
  uint32_t margin;
};
constexpr Looks kLooks[] = {{false, 1, 0}, {true, 1, 0}, {false, 2.5f, 16}, {true, 2.5f, 48}};
scene::View looking(const Looks& by) {
  auto view = ortho();
  auto& c = view.steps[0];
  c.view_from_world = {.866025404f, .383022222f, .321393805f, 0, -.5f, .663413948f, .556670399f, 0, 0, -.642787610f, .766044443f, 0, .3f, -.2f, -5, 1};
  for (float& e : c.view_from_world) e /= by.scale;
  c.view_from_world[15] = 1;
  if (by.perspective) c.projection = schema::Projection::Perspective, c.vertical_fov = .7f;
  if (by.margin) c.shift = {.125f, -.25f};
  return view;
}

// A point that a kernel finds from a pixel and a depth (surfaces.slang) is one that the raster draws at that pixel.
TEST(View3dPrepare, APixelsLineOfSightRunsThroughWhatIsDrawnThere) {
  for (const auto& [perspective, scale, margin] : kLooks) {
    SCOPED_TRACE(::testing::Message() << (perspective ? "perspective" : "orthographic") << ", the camera's scale " << scale << ", margin " << margin);
    const auto view = looking({perspective, scale, margin});
    const auto& c = view.steps[0];
    scene::DescriptionBuilder b;
    b.view(view);
    b.draw3(scene::Draw3{.model = {identity}, .material = {{0.5f, 0.25f, 1, 1}}});
    b.overlay_step({});
    const auto p = prepare_view(*b.finish(), preset(), {});
    const auto range = raster_depth(view.steps[0]);
    const DrawRecord drawn = record_of(p, 0, 0);
    const SurfaceCamera s = surface_camera(view.steps[0], 200, 100, margin);
    EXPECT_EQ(s.width, 200 + 2 * margin);
    EXPECT_EQ(s.height, 100 + 2 * margin);
    for (const auto& [x, y, depth] : {std::array{0.f, 0.f, 2.f}, {200.f, 100.f, 7.f}, {31.5f, 77.25f, 3.f}}) {
      std::array<float, 4> at{0, 0, 0, 1}, clip{};
      for (int a = 0; a < 3; ++a) at[a] = s.origin[a] + s.ahead[a] * depth + (s.across[a] * x + s.down[a] * y) * (perspective ? depth : 1);
      for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k) clip[r] += drawn.mvp[4 * k + r] * at[k];
      EXPECT_NEAR((clip[0] / clip[3] + 1) * 100, x - margin, 1e-3);
      EXPECT_NEAR((1 - clip[1] / clip[3]) * 50, y - margin, 1e-3);
      // `depth` is in the scene's units, whatever the camera's own are.
      EXPECT_NEAR(clip[3], perspective ? depth / scale : 1, 1e-5);
      EXPECT_NEAR(clip[2] / clip[3], perspective ? (9 / (depth / scale) - 1) / 8 : (9 - depth / scale) / 8, 1e-5);
    }
    EXPECT_NEAR(s.pixel, perspective ? 2 * std::tan(.35) / 100 : .03 * scale, 1e-6);
    // The axis is seen an eighth of the picture's height to the right of its middle, and a quarter below it.
    if (margin && perspective)
      for (int r = 0; r < 2; ++r) {
        float across = 0;
        for (int a = 0; a < 3; ++a) across += c.view_from_world[4 * a + r] * (s.ahead[a] + s.across[a] * (112.5f + margin) + s.down[a] * (75.f + margin));
        EXPECT_NEAR(across, 0, 1e-5);
      }
  }
}

// A scale's colours are held once for all that it colours alike, beside the images, and a view without one has nothing of it.
TEST(View3dPrepare, AScaleIsHeldOnceAndByItsStops) {
  scene::DescriptionBuilder b;
  b.view(ortho());
  const auto stops = scene::make_stop_list({{0, {1, 0, 0, 1}}, {.5f, {0, 1, 0, 1}}, {1, {1, 1, 1, 1}}}, schema::Interpolation::Linear, false);
  scene::Draw3 d;
  d.model = {identity};
  d.color_by = scene::ValueColor{schema::SurfaceValue::Z, -2, 6, stops};
  d.color_by->scale = scene::ValueColor::Scale{false, false, {}, {-2, 2, 6}};
  b.draw3(d);
  d.color_by->value = schema::SurfaceValue::X;  // another number: the same colours
  b.draw3(d);
  d.color_by->scale->none = {1, 0, 1};
  b.draw3(d);
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, 2).has_errors());
  const auto p = prepare_view(*desc, preset(), {});
  ASSERT_EQ(p.images.size(), 3u);
  EXPECT_NE(p.images[0].scale, 0u);
  EXPECT_EQ(p.images[0].scale, p.images[1].scale);
  EXPECT_NE(p.images[0].scale, p.images[2].scale);
  EXPECT_EQ(p.record_count, 1 + 2 * 2 + 3u);  // six entries each, four to a record, and a record for what each draw has on it
  for (uint32_t i = 0; i < 3; ++i) EXPECT_FALSE(p.list->flags[i] & kFlagColoured) << i;
  const auto entry = [&](uint32_t e) { return std::span(p.records[p.images[0].scale + e / 4].mvp + 4 * (e % 4), 4); };
  EXPECT_EQ(entry(0)[0], 3);
  EXPECT_EQ(entry(4)[0], 2);
  EXPECT_EQ(entry(4)[2], 1);
}

// What lies in the air is seen where a surface at its place is, a moved lens and a margin or not: the line of sight of that
// pixel goes through its middle at its depth, and the pixel's tile asks for it.
TEST(View3dPrepare, TheAirIsSeenWhereASurfaceThereIs) {
  for (const Looks& by : kLooks)
    for (const auto& [x, y, depth] : {std::array{3.f, 5.f, 2.f}, {190.f, 95.f, 7.f}, {31.5f, 77.25f, 3.f}}) {
      SCOPED_TRACE(::testing::Message() << (by.perspective ? "perspective" : "orthographic") << ", margin " << by.margin << ", " << x << ", " << y);
      const auto view = looking(by);
      const SurfaceCamera s = surface_camera(view.steps[0], 200, 100, by.margin);
      const AirPicture picture{s.width, s.height, by.margin};
      scene::Density ball;
      ball.covers = true, ball.color = {1, 1, 1}, ball.amount = 1;
      scene::Pose pose;
      pose.turn = {.01f, 0, 0, 0, 0, .01f, 0, 0, 0, 0, .01f, 0, 0, 0, 0, 1};
      for (int a = 0; a < 3; ++a) pose.at[a] = s.origin[a] + s.ahead[a] * depth + (s.across[a] * x + s.down[a] * y) * (by.perspective ? depth : 1);
      ball.pose = {pose};
      scene::DescriptionBuilder b;
      b.view(view), b.density(ball), b.overlay_step({});
      const auto frame = b.finish();
      std::vector<std::byte> bytes(air_bytes(*frame, picture));
      put_air(*frame, picture, 0, 1, 0, 0, bytes);
      abi::AirHead head;
      abi::AirRow row;
      std::memcpy(&head, bytes.data(), sizeof head), std::memcpy(&row, bytes.data() + sizeof head + sizeof(abi::AirLayer), sizeof row);
      const float q[2] = {x * head.scale[0] + head.first[0], y * head.scale[1] + head.first[1]};
      for (int a = 0; a < 3; ++a) {  // air.slang's airRun, in the ball's own radii
        const float side = row.px[a] * q[0] + row.py[a] * q[1];
        EXPECT_NEAR(row.p[a] + side + (depth - row.at) * (row.d[a] + side * row.inv), 0, 2e-2);
      }
      const auto tiles = air_tiles(*frame, picture, 0, {}).some;
      EXPECT_NE(std::ranges::find(tiles, uint32_t(y) / 8 * ((s.width + 7) / 8) + uint32_t(x) / 8), tiles.end());
      EXPECT_LT(tiles.size(), 40u);
    }
}

// Whoever asks the air at some moment of a shutter gets what a frame of that moment alone has, from a frame described at two steps, at three or at eight;
// as many moments as it takes that nothing goes farther than it is soft; and a tile's list has all that any of them has there.
TEST(View3dPrepare, TheAirOfAShutterIsThatOfEachOfItsMoments) {
  constexpr double kTurn = .06, kSpin = .3;  // radians over the shutter
  const auto frame_at = [&](std::vector<double> times) {
    scene::View view = looking(kLooks[1]);
    const scene::CameraStep lens = view.steps[0];
    view.steps.clear();
    std::vector<scene::Pose> swings, goes;
    for (const double t : times) {
      const double a = kTurn * (t - .5), c = std::cos(a), s = std::sin(a);
      scene::CameraStep eye = lens;  // it looks along y, goes to the right and turns
      const double at[3] = {.4 * t, -6, 1};
      const double right[3] = {c, s, 0}, up[3] = {0, 0, 1}, back[3] = {s, -c, 0};
      eye.view_from_world = {};
      for (int k = 0; k < 3; ++k) {
        eye.view_from_world[std::size_t(4 * k)] = right[k], eye.view_from_world[std::size_t(4 * k + 1)] = up[k], eye.view_from_world[std::size_t(4 * k + 2)] = back[k];
        eye.view_from_world[12] -= right[k] * at[k], eye.view_from_world[13] -= up[k] * at[k], eye.view_from_world[14] -= back[k] * at[k];
      }
      eye.view_from_world[15] = 1;
      view.steps.push_back(eye);
      const double b = kSpin * t;
      scene::Pose swing;  // a cone from (0, 0, 2) down, which swings about y
      swing.turn = {float(std::cos(b)), 0, float(std::sin(b)), 0, 0, 1, 0, 0, float(3 * std::sin(b)), 0, float(-3 * std::cos(b)), 0, 0, 0, 0, 1};
      swing.at = {0, 0, 2};
      swings.push_back(swing);
      scene::Pose go;
      go.turn = {.2f, 0, 0, 0, 0, .2f, 0, 0, 0, 0, .2f, 0, 0, 0, 0, 1};
      go.at = {-1 + 1.5 * t, 0, 1};
      goes.push_back(go);
    }
    scene::DescriptionBuilder b;
    b.view(view);
    scene::Density haze{.kind = scene::Density::Kind::Haze, .covers = true, .color = {.1f, .1f, .1f}, .amount = .02f, .shape = {2, 0}};
    haze.pose = {scene::Pose(identity)};
    scene::Density cone{.kind = scene::Density::Kind::Cone, .color = {1, 1, 1}, .amount = 1, .shape = {.05f, 0}}, halo{.kind = scene::Density::Kind::Halo, .color = {1, .5f, 0}, .amount = 1, .shape = {.1f, 0}};
    cone.pose = swings, halo.pose = goes;
    b.density(haze), b.density(cone), b.density(halo), b.overlay_step({});
    return b.finish();
  };
  const AirPicture picture{200, 100, 0};
  constexpr std::size_t kLayers = 3;
  struct Read {
    abi::AirHead head;
    abi::AirLayer layer[kLayers];
    abi::AirRow row[kLayers];
  };
  for (const auto& times : {std::vector{.25, .75}, {.25, .5, .75}, {.0625, .1875, .3125, .4375, .5625, .6875, .8125, .9375}}) {
    SCOPED_TRACE(times.size());
    const auto frame = frame_at(times);
    const AirShutter air(*frame, picture);
    EXPECT_GE(air.moments(), 16u);  // the halo goes some 40 px and is one or two soft
    EXPECT_LE(air.moments(), 64u);
    std::vector<std::byte> bytes(air.bytes()), wider(air.bytes());
    air.put(1, 0, 0, bytes);
    air.put(1, 0, 0, wider, [](double, double) { return 20.; });
    abi::AirShutter all;
    std::memcpy(&all, bytes.data(), sizeof all);
    ASSERT_EQ(all.moments, air.moments());
    abi::AirNeed needs[kLayers];
    std::memcpy(needs, bytes.data() + std::size_t(4) * all.needs, sizeof needs);
    EXPECT_GT(needs[2].way, 20);
    EXPECT_LT(needs[2].soft, 3);
    std::vector<std::uint32_t> table(13 * 7), grown(13 * 7);
    for (std::uint32_t k = 0; k < all.moments; ++k) {
      const double t = (k + .5) / all.moments;
      const auto alone = frame_at({t});
      std::vector<std::byte> one(air_bytes(*alone, picture));
      put_air(*alone, picture, 0, 1, 0, 0, one);
      Read got, want;
      const std::size_t at = sizeof all + std::size_t(4) * all.stride * k;
      std::memcpy(&got, bytes.data() + at, sizeof got), std::memcpy(&want, one.data(), sizeof want);
      for (std::size_t i = 0; i < kLayers; ++i) {
        const auto same = [&](const float* a, const float* b, int n, double within) { for (int j = 0; j < n; ++j) EXPECT_NEAR(a[j], b[j], within * std::max(1.f, std::fabs(b[j]))) << "moment " << k << ", layer " << i << ", " << j; };
        same(got.layer[i].colour, want.layer[i].colour, 3, 1e-5);
        same(&got.layer[i].gain, &want.layer[i].gain, 4, 4e-3);
        same(got.row[i].p, want.row[i].p, 16, 4e-3);
      }
      std::vector<std::uint32_t> has(table.size());
      std::memcpy(has.data(), one.data() + 4 * want.head.table, 4 * has.size());
      std::memcpy(table.data(), bytes.data() + at + 4 * got.head.table, 4 * table.size());
      for (std::size_t b = 0; b < has.size(); ++b) EXPECT_EQ(has[b] & ~table[b], 0u) << "moment " << k << ", tile " << b;
    }
    std::memcpy(grown.data(), wider.data() + wider.size() - (bytes.size() - sizeof all - 4 * all.stride * all.moments - sizeof needs), 4 * grown.size());
    std::size_t few = 0, more = 0;
    for (std::size_t b = 0; b < table.size(); ++b) {
      few += std::popcount(table[b]), more += std::popcount(grown[b]);
      EXPECT_EQ(table[b] & ~grown[b], 0u);
    }
    EXPECT_LT(few, 3 * table.size());
    EXPECT_GT(more, few);
  }
}

// What comes into the picture fast is in every tile of its way, though it stands beside the picture at the end before.
TEST(View3dPrepare, LightThatFliesIntoThePictureIsInAllTilesOfItsWay) {
  const auto frame_at = [](const std::vector<double>& times) {
    scene::DescriptionBuilder b;
    scene::View view;
    view.frame_size = {16, 8};
    view.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Perspective, .9f, 0, .1f, 100.f});
    b.view(view);
    scene::Density halo{.kind = scene::Density::Kind::Halo, .color = {1, .5f, 0}, .amount = 1, .shape = {.1f, 0}};
    for (const double t : times) {
      scene::Pose p;
      p.turn = {.2f, 0, 0, 0, 0, .2f, 0, 0, 0, 0, .2f, 0, 0, 0, 0, 1};
      p.at = {-40 + 80 * t, 0, 0};
      halo.pose.push_back(p);
    }
    b.density(halo), b.overlay_step({});
    return b.finish();
  };
  const AirPicture picture{640, 320, 0};
  const auto frame = frame_at({.25, .75});
  const AirShutter air(*frame, picture);
  std::vector<std::byte> bytes(air.bytes());
  air.put(1, 0, 0, bytes);
  abi::AirShutter all;
  std::memcpy(&all, bytes.data(), sizeof all);
  std::vector<std::uint32_t> table(40 * 20);
  std::memcpy(table.data(), bytes.data() + std::size_t(4) * all.needs + sizeof(abi::AirNeed), 4 * table.size());
  std::size_t in = 0;
  for (std::uint32_t x = 0; x < 40; ++x) in += table[10 * 40 + x] != 0;
  EXPECT_EQ(in, 40u);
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
  ASSERT_EQ(p.record_count, 1 + 64u);  // one list, held once
  // Its chunks say so (a raster interpolates the value only then), and to no other the images that they stand beside.
  for (uint32_t i = 0; i < 3; ++i) EXPECT_EQ((p.list->flags[i] & kFlagColoured) != 0, i < 2) << i;
  EXPECT_EQ(p.list->images(0), DrawList::Images::None);
  EXPECT_FALSE(p.looks[0].meta[0] & kFlagColoured) << "a look has its first image's entry there";
  for (uint32_t k = 0; k < 2; ++k) {
    const DrawRecord r[] = {record_of(p, k, 0), record_of(p, k, 1), record_of(p, k, 2)};
    const auto* table = p.records.data() + k * p.record_count + 1;
    for (const std::array<float, 3> at : {std::array<float, 3>{0, 0, 0}, {1, 2, 3}, {-1, 5, 6}, {4, 0, -2}})
      EXPECT_NEAR(r[0].base[0] * at[0] + r[0].base[1] * at[1] + r[0].base[2] * at[2] + r[0].params[1], (at[2] + 2) / 8, 1e-6);
    EXPECT_EQ(r[0].meta[3], 1u);
    EXPECT_EQ(r[1].meta[3], 1u);
    EXPECT_EQ(r[1].params[1], 0.5f);
    EXPECT_EQ(r[2].meta[3], 0u);
    EXPECT_EQ(r[2].base[1], 0.25f);
    const auto entry = [&](uint32_t e) { return std::span(table[e / 4].mvp + 4 * (e % 4), 3); };
    const auto is = [&](uint32_t e, std::array<float, 3> srgb) {  // a table holds what the light meets
      const auto light = ir::to_light(srgb);
      for (int c = 0; c < 3; ++c) EXPECT_NEAR(entry(e)[c], light[c], 1e-6) << e << ' ' << c;
    };
    is(0, {1, 0, 0});
    is(51, {.6f, .4f, 0});  // two fifths of the way to green, in linear light
    is(127, {1.f / 255, 254.f / 255, 0});
    is(128, {1.f / 255, 1.f / 255, 1});  // the hard stop, one entry wide
    is(255, {1, 1, 1});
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
  ASSERT_EQ(p.record_count, 1u);
  EXPECT_EQ(record_of(p, 0, 0).meta[1], 1u);
  EXPECT_EQ(record_of(p, 1, 0).meta[1], 0u);
  const auto& u = p.steps.back();
  EXPECT_EQ(u.camPos[2], 5);
  EXPECT_EQ(u.camPos[3], 0);
  EXPECT_EQ(u.camBack[2], 1);
  EXPECT_EQ(u.background[0], 0.2139892578125f);  // decode 0.5 sRGB, then round to half
  EXPECT_EQ(u.env[0], 2.5f);
  EXPECT_EQ(u.band[1], 1u);
  EXPECT_EQ(u.lightDir[0][1], 0.6f);
  EXPECT_EQ(u.lightDir[0][2], 0.8f);
  EXPECT_EQ(u.lightE[0][1], 2.5f);  // a frame's lamps are light already
  const auto r = record_of(p, 1, 0);
  EXPECT_EQ(r.normal[0], -0.5f);
  EXPECT_EQ(r.normal[1], 0.5f);
  EXPECT_EQ(r.normal[4], 0);
  EXPECT_FLOAT_EQ(r.mvp[0], 2.0f / 3);
  EXPECT_FLOAT_EQ(r.mvp[14], 0.5f);
  for (int c = 0; c < 3; ++c) EXPECT_FLOAT_EQ(r.emission[c], ir::to_light(std::array<float, 3>{0, 0, 1.25f})[c]);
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

// Several lamps under one shutter: each at its own index, with its own light at every step, whatever the others do.
TEST(View3dPrepare, EachLampHoldsItsPlaceAndItsLightAtEveryStep) {
  auto settings = preset();
  settings.shutter_steps = 4;
  constexpr float kEv = 3.25f;
  const double exposure = 1 / (1.2 * std::exp2(double(kEv)));
  // Towards the lamp, colour and lux at each step; out at one step, turning, and one that holds still.
  struct Lit {
    float toward[3], colour[3];
    double lux;
  };
  constexpr Lit kDark{{0, 0, 0}, {0, 0, 0}, 0};
  constexpr Lit kSteps[4][3] = {
      {{{.36f, .48f, .8f}, {1, .9f, .7f}, 3000}, {{0, .6f, .8f}, {.2f, .4f, 1}, 41}, {{0, 0, 1}, {1, 1, 1}, 7}},
      {kDark, {{0, .6f, .8f}, {.2f, .4f, 1}, 41}, {{0, 0, 1}, {1, 1, 1}, 7}},
      {{{.36f, .48f, .8f}, {1, .3f, .1f}, 700}, {{0, 1, 0}, {.2f, .4f, 1}, 41}, {{0, 0, 1}, {1, 1, 1}, 7}},
      {{{.36f, .48f, .8f}, {1, .9f, .7f}, 3000}, {{0, 1, 0}, {.2f, .4f, 1}, 41}, {{0, 0, 1}, {1, 1, 1}, 7}}};
  scene::DescriptionBuilder b;
  auto view = ortho();
  view.exposure_ev100 = kEv;
  b.view(view);
  b.lamp({.value = {{{{.36f, .48f, .8f}, {}, {1, .9f, .7f}, 3000}, {}, {{.36f, .48f, .8f}, {}, {1, .3f, .1f}, 700}}, {0, 1, 2, 0}}});
  b.lamp({.value = {{{{0, .6f, .8f}, {}, {.2f, .4f, 1}, 41}, {{0, 1, 0}, {}, {.2f, .4f, 1}, 41}}, {0, 0, 1, 1}}});
  b.light({{0, 0, 1}, {1, 1, 1}, 7});
  // Overhead, horizon and below; then one of another colour in each of them. And light from all sides that grows.
  b.sky({{{{1, 2, 3}, {1, 2, 3}, {1, 2, 3}}, {{4, 5, 6}, {1, 2, 3}, {.5f, .6f, .7f}}}, {0, 1, 1, 1}});
  b.fill({{{.25f, .5f, .75f}, {1, 1, 1}}, {0, 0, 1, 1}});
  scene::Draw3 d;
  d.domain = RadiometricDomain::SceneReferred;
  d.model = {identity};
  b.draw3(d);
  b.overlay_step({});
  const auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, 4).has_errors());
  const auto p = prepare_view(*desc, settings, {});
  ASSERT_EQ(p.steps3d, 4u);
  ASSERT_EQ(p.lights, 3u);
  for (uint32_t k = 0; k < 4; ++k) {
    EXPECT_EQ(p.steps[k].band[1], 3u);
    for (uint32_t l = 0; l < 3; ++l) {
      SCOPED_TRACE(::testing::Message() << "step " << k << " lamp " << l);
      const Lit& want = kSteps[k][l];
      for (int c = 0; c < 3; ++c) {
        EXPECT_FLOAT_EQ(p.steps[k].lightDir[l][c], want.toward[c]);
        EXPECT_FLOAT_EQ(p.steps[k].lightE[l][c], float(double(want.colour[c]) * want.lux * exposure));
      }
    }
    // A surface that faces up gets two thirds of the colour overhead and one of the horizon's; one that faces down, what is below.
    const double fill = k < 2 ? .25 : 1;
    EXPECT_NEAR(p.steps[k].env[0] + p.steps[k].lightDir[6][3], ((k ? (2 * 4 + 1) / 3. : 1) + fill) * exposure, 1e-6) << k;
    EXPECT_NEAR(p.steps[k].env[0] - p.steps[k].lightDir[6][3], ((k ? .5 : 1) + fill) * exposure, 1e-6) << k;
  }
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
  ASSERT_EQ(p.record_count, 7u);  // nobody's, two cards', their planes, two glyphs'
  ASSERT_EQ(p.cards.size(), 1u);
  EXPECT_EQ(p.cards[0].draw, 1u);
  ASSERT_EQ(p.glyphs.size(), 2u);
  EXPECT_EQ(p.curves.size(), 4u * 8);
  EXPECT_EQ(p.glyphs[0].loc[0], p.glyphs[1].loc[0]);
  EXPECT_EQ(p.glyphs[0].loc[1], p.glyphs[1].loc[1]);
  ASSERT_EQ(p.records.size(), 7u);
  const auto& card = p.card(0, 1);
  EXPECT_EQ(card.meta[2], 1u);
  ASSERT_EQ(card.meta[3], 4u);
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
    ASSERT_EQ(g.loc[3], 5u + i);
    const auto& map = p.records[g.loc[3]];
    // Pixel (132,33) is (.975,.495) on the plane. A map from the rounded float MVP misses by 3e-8.
    const double w = row(map.normal, 32, -17);
    ASSERT_GT(w, 0);
    EXPECT_NEAR(row(map.mvp, 32, -17) / w, 0.975 - i, 1e-11);
    EXPECT_NEAR(row(map.model, 32, -17) / w, 0.495, 1e-11);
  }
}

// Under a camera that stands, a card that stands has the records of the first step: those that each step would give it.
TEST(View3dPrepare, ACardThatStandsHasOneStepsRecordsAtEach) {
  const auto records = [](bool apart, std::uint32_t which) {
    scene::DescriptionBuilder b;
    auto view = ortho();
    view.steps[0].projection = schema::Projection::Perspective, view.steps[0].vertical_fov = 0.7f;
    b.view(view);
    auto moved = identity, tilt = identity;
    moved[12] = 0.25f, tilt[2] = 0.3f, tilt[14] = 0.125f;
    auto second = square();
    second.transform[4] = 1;
    for (std::uint32_t c = 0; c < 3; ++c)
      b.card(c == which ? std::vector<scene::Mat4>{identity, moved} : std::vector<scene::Mat4>(apart ? 2 : 1, tilt),
             RadiometricDomain::DisplayReferred, {square(), second}, 42);
    b.overlay_step({});
    return prepare_view(*b.finish(), preset(), {});
  };
  for (std::uint32_t which = 0; which < 3; ++which) {
    const auto got = records(false, which), want = records(true, which);
    ASSERT_EQ(got.steps3d, 2u);
    ASSERT_EQ(got.record_count, 1u + 2 * 3 + 6);
    ASSERT_EQ(got.records.size(), want.records.size());
    EXPECT_EQ(std::memcmp(got.records.data(), want.records.data(), got.records.size() * sizeof got.records[0]), 0) << which;
    ASSERT_EQ(got.glyphs.size(), 6u);
    EXPECT_EQ(std::memcmp(got.glyphs.data(), want.glyphs.data(), got.glyphs.size() * sizeof got.glyphs[0]), 0) << which;
    const auto* second = got.records.data() + got.record_count;
    for (std::uint32_t c = 0; c < 3; ++c)
      EXPECT_EQ(std::memcmp(&second[1 + c], &got.records[1 + c], sizeof got.records[0]) == 0, c != which) << which << " " << c;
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
  auto p = prepare_view(*desc, s, {});
  ASSERT_EQ(p.glyphs.size(), std::size(bases));
  const auto boxes = plane_boxes(p, 64, 64);
  ASSERT_TRUE(boxes);
  const auto& clip = p.records.at(1).mvp;
  ASSERT_EQ(clip[0], 1.f/32);
  ASSERT_EQ(clip[5], 1.f/32);
  ASSERT_EQ(clip[15], 1.f);
  ASSERT_GT(clip[14], 0.f);
  ASSERT_LT(clip[14], 1.f);
  constexpr scene::Vec2 samples[] = {{.375f,.125f}, {.875f,.375f}, {.125f,.625f}, {.625f,.875f}};
  constexpr uint32_t stock[] = {0, 9, 6, 15, 6};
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
    EXPECT_EQ(support(source), stock[k]);  // The failing default remains a control.
    const auto& g = boxes->at(k);
    EXPECT_EQ(support(g), 15u);
    EXPECT_EQ(g.box[2] - g.box[0], 2 + 2*radius);  // Even after shear by 32.
    EXPECT_EQ(g.box[3] - g.box[1], 2 + 2*radius);
  }
  p.records[1].meta[0] &= ~kFlagDisplay;
  EXPECT_FALSE(plane_boxes(p, 64, 64));
  p.records[1].meta[0] |= kFlagDisplay;
  p.records[1].mvp[3] = .25f;
  EXPECT_FALSE(plane_boxes(p, 64, 64));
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
  const DrawList& l = *p.list;
  EXPECT_EQ(listed(l.opaque()), (std::vector<uint32_t>{2, 3}));
  EXPECT_EQ(listed(l.translucent()), (std::vector<uint32_t>{1}));
  ASSERT_EQ(l.meshes.size(), 4u);
  EXPECT_EQ(l.meshes[2], mesh.mesh);
  ASSERT_EQ(l.surfaces.size(), 2u);
  EXPECT_EQ(l.surface(0), nullptr);
  EXPECT_EQ(l.surface(2), nullptr);
  ASSERT_EQ(l.surface(1), &l.surfaces[0]);
  ASSERT_EQ(l.surface(3), &l.surfaces[1]);
  EXPECT_EQ(l.surfaces[0].layout, exprnodes::streams_layout(3, 4, 1));
  EXPECT_EQ(l.surfaces[0].indices(), 6u * 2 * 3);
  EXPECT_EQ(l.surfaces[1].layout, exprnodes::streams_layout(2, 5, 2));
  EXPECT_EQ(l.surfaces[1].indices(), 6u * 1 * 4);
  EXPECT_EQ(l.surface_groups, 1u);
  EXPECT_EQ(l.surfaces[0].vertices(0), 0u);
  EXPECT_EQ(l.surfaces[1].vertices(1), l.surfaces[0].layout.bytes() + l.surfaces[1].layout.draw_offset(1));
  EXPECT_EQ(l.surfaces[1].triangles(1), l.surfaces[0].layout.bytes() + l.surfaces[1].layout.index_offset(1));
}

// What the card makes a grid of is the places among themselves and their light over the largest number: neither where the camera
// stands nor how bright all of it is.
TEST(View3dPrepare, TheGridOfWhatSurfacesSendOnIsThePlacesAlone) {
  const auto sending = [](double x, float bright, bool changes) {
    scene::Scene3 s;
    s.origin = {x, 2 * x, -x};
    ir::SentValue v{std::vector<ir::SentValue::Place>(5)};
    for (int k = 0; k < 5; ++k) {
      s.sent.reaches.push_back(.5f + .1f * float(k));
      for (int c = 0; c < 3; ++c) v.at[size_t(k)][size_t(c)] = {bright * float(k + 1), bright * .5f, 0, -bright, bright * .25f};
    }
    const double step = ir::sent_step(s.sent.reaches);
    for (int k = 0; k < 5; ++k) {  // as the frame has them (eval/src/frame_light.h); the first lies next to the middle between two
      const double at[3] = {k * 1.1 + step * .5000001, k * k * .3, 2.5 - k};
      auto& to = s.sent.places.emplace_back();
      for (size_t c = 0; c < 3; ++c) to[c] = float(std::nearbyint(at[c] / step) * step - s.origin[c]);
    }
    s.sent.light.values = {v};
    if (changes) {
      ir::SentValue w = v;
      w.at[0][0][0] = 0;
      s.sent.light.values.push_back(w), s.sent.light.steps = {0, 1, 1, 0};
    }
    return s;
  };
  const SentPlaces one = SentPlaces::of(sending(0, 1, false), 0);
  EXPECT_EQ(one.at.size(), 5u);
  EXPECT_EQ(one.most, 5.f);
  const SentPlaces moved = SentPlaces::of(sending(8, 1, false), 0), brighter = SentPlaces::of(sending(0, 4, false), 0);
  EXPECT_EQ(moved.hash, one.hash);
  for (size_t x = 0; x < 3; ++x) EXPECT_EQ(moved.middle[x] - one.middle[x], (x == 1 ? -2 : x ? 1 : -1) * 8.f);
  EXPECT_EQ(brighter.hash, one.hash);
  EXPECT_EQ(brighter.most, 20.f);
  const scene::Scene3 changing = sending(0, 1, true);
  EXPECT_EQ(SentPlaces::of(changing, 0).hash, one.hash);
  EXPECT_NE(SentPlaces::of(changing, 1).hash, one.hash);
  const SentPlaces mean = SentPlaces::of(changing, 4);  // past the steps
  EXPECT_FLOAT_EQ(mean.light[0][0] * mean.most, .5f);
  EXPECT_FALSE(sends(scene::Scene3{}));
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
  EXPECT_EQ(none.record_count, 1u);
  ASSERT_EQ(p.images.size(), 2u);
  EXPECT_EQ(p.record_count, 3u);  // four entries, and two
  EXPECT_EQ(p.images[0].draw, 0u);
  EXPECT_EQ(p.images[0].first, kImagesARecord);
  EXPECT_EQ(p.images[1].draw, 2u);
  EXPECT_EQ(p.images[1].first, 2 * kImagesARecord);
  EXPECT_EQ(std::memcmp(&p.looks[1], &none.looks[1], sizeof(abi::Look)), 0);
  EXPECT_EQ(p.looks[0].meta[0] >> kImageKindsFrom, (1u << 0 | 1u << 2 | 1u << 3) | 1u << (kFirstImageFrom - kImageKindsFrom));
  EXPECT_EQ(p.looks[2].meta[0] >> kImageKindsFrom, 1u << 1 | 2u << (kFirstImageFrom - kImageKindsFrom));
  // What is never opaque says so in the same word, and is not taken for a draw with an image.
  auto glass = d, pane = with({Color});
  for (auto* g : {&glass, &pane}) g->translucent = g->glass = true;
  const auto q = of({glass, pane});
  EXPECT_EQ(q.looks[0].meta[0] >> kImageKindsFrom & 63u, 0u);
  EXPECT_EQ(q.looks[1].meta[0] >> kImageKindsFrom & 63u, 1u);
  for (const int k : {0, 1}) EXPECT_NE(q.looks[std::size_t(k)].meta[0] & kFlagGlass, 0u);
  EXPECT_EQ(q.looks[1].meta[0] >> kFirstImageFrom, q.images.at(0).first / kImagesARecord);
  abi::SurfaceImage e[4];
  std::memcpy(e, reinterpret_cast<const std::byte*>(p.records.data()) + p.images[0].first * sizeof e[0], sizeof e);
  EXPECT_EQ(std::vector(e[1].u, e[1].u + 3), (std::vector<float>{1, 3, 5}));
  EXPECT_EQ(std::vector(e[1].v, e[1].v + 3), (std::vector<float>{2, 4, 6}));
  EXPECT_EQ(e[1].bits, 2u);
  EXPECT_EQ(e[2].bits, 0u);
  EXPECT_EQ(e[3].bits, 1u);
  EXPECT_EQ(e[3].strength, .5f);
  // A kind for which the flags have no room is an entry like the others, before the lines, and the flags say that there is more.
  auto glossy = with({Color, Cut, Specular}), alone = with({Specular});
  glossy.lines = scene::SurfaceLines{5, 1, {1, 0, .5f, .25f}, .02f};
  const auto g = of({glossy, alone});
  ASSERT_EQ(g.images.size(), 2u);
  EXPECT_EQ(g.images[1].first, g.images[0].first + 5);
  EXPECT_EQ(g.looks[0].meta[0] & ~kFlagDisplay, kFlagMore | (1u << 0 | 1u << 5) << kImageKindsFrom | g.images[0].first / kImagesARecord << kFirstImageFrom);
  EXPECT_EQ(g.looks[1].meta[0] & ~kFlagDisplay, kFlagMore | g.images[1].first / kImagesARecord << kFirstImageFrom);
}

// Films are blended into what is behind them, and go with it while the shutter is open.
TEST(View3dPrepare, FilmsAreFaintRadiantSurfacesThatHoldStill) {
  scene::Draw3 mesh;
  mesh.model = {identity};
  mesh.mesh.bytes[0] = 7;
  mesh.translucent = true;
  mesh.domain = schema::RadiometricDomain::SceneReferred;
  mesh.material.base_color = {1, 1, 1, .01f};
  auto thicker = mesh, shown = mesh, moving = mesh;
  thicker.material.base_color[3] = .02f;
  shown.domain = schema::RadiometricDomain::DisplayReferred;
  scene::Pose there = identity;
  there.at[0] += 1;
  moving.model = {identity, there};
  scene::Draw3 formula = mesh;
  formula.kind = scene::Draw3::Kind::Kernel;
  formula.kernel.u_samples = formula.kernel.v_samples = 3;
  formula.kernel.leaf_count = 1;
  formula.kernel.params = {1.f};
  auto changing = formula;
  changing.kernel.params = {1.f, 2.f};
  scene::DescriptionBuilder b;
  b.view(ortho());
  auto pane = mesh, unseen = mesh;
  pane.glass = true, unseen.material.base_color[3] = 0;
  for (const auto& d : {mesh, thicker, shown, moving, formula, changing, pane, unseen}) b.draw3(d);
  b.overlay_step({});
  const auto p = prepare_view(*b.finish(), preset(), {});
  EXPECT_EQ(p.steps3d, 2u);
  const DrawList& l = *p.list;
  EXPECT_EQ(l.order, (std::vector<uint32_t>{1, 3, 5, 0, 4, 6, 2, 7}));
  EXPECT_EQ((std::array{l.fading, l.films, l.glass, l.films_end, l.others, l.other_films}), (std::array<uint32_t, 6>{0, 3, 5, 6, 6, 7}));
  EXPECT_TRUE(l.holds(0, {&mesh, 1}));
  auto begins = mesh;
  begins.model = moving.model;
  EXPECT_FALSE(l.holds(0, {&begins, 1})) << "it is a film no longer";
}

TEST(View3dPrepare, WhatLiesInTheAirHasANumberAfterAllDraws) {
  const auto with = [](schema::RadiometricDomain domain) {
    scene::DescriptionBuilder b;
    b.view(ortho());
    scene::Draw3 film;
    film.mesh.bytes[0] = 7;
    film.model = {identity};
    film.translucent = true;
    film.domain = schema::RadiometricDomain::SceneReferred;
    film.material.base_color[3] = .01f;
    b.draw3(film);
    b.density({scene::Density::Kind::Ball, false, domain, {1, 1, 1}, 1, {}, {{}}, {}});
    b.overlay_step({});
    return b.finish();
  };
  const auto light = with(schema::RadiometricDomain::SceneReferred), shown = with(schema::RadiometricDomain::DisplayReferred);
  const auto p = prepare_view(*light, preset(), {});
  EXPECT_EQ(p.draw_count, 1u);
  EXPECT_EQ(p.air_draw, 1u);
  EXPECT_EQ(p.display, std::vector<uint32_t>{1u << 1}) << "light as it is shown";
  ASSERT_EQ(p.record_count, 2u);  // nobody's and the air's
  ASSERT_EQ(p.records[1].meta[2], 1u);  // after the draws'
  EXPECT_EQ(p.entities.at(0), 0u);
  // Before a film the air would show light of the other kind, which one blend cannot hold.
  EXPECT_TRUE(p.list->films_taken);
  EXPECT_LT(p.list->films, p.list->films_end);
  const auto q = prepare_view(*shown, preset(), {});
  EXPECT_FALSE(q.list->films_taken);
  EXPECT_EQ(q.list->films, q.list->films_end);
  EXPECT_EQ(q.list->order.size(), 1u);
}

// A lit surface's colours are light where they are written, but where an image or a corner's value is still to be multiplied in
// (turning.h): for everything that a draw can be, and never for what is shown as it is.
TEST(View3dPrepare, AColourBecomesLightOnce) {
  const std::array<float, 3> stated{.05f, .42f, .4f}, light = ir::to_light(stated), glow{1, .1f, .02f}, glow_light = ir::to_light(glow);
  const auto stops = scene::make_stop_list({{0, {0, 1, 0, 1}}, {1, {1, 0, 0, 1}}}, schema::Interpolation::Linear, false);
  std::vector<scene::Draw3> draws;
  for (uint32_t k = 0; k < 64; ++k)
    for (const auto value : {std::optional<schema::SurfaceValue>{}, std::optional{schema::SurfaceValue::Z}, std::optional{schema::SurfaceValue::Vertex}}) {
      scene::Draw3 d;
      d.model = {identity};
      d.mesh.bytes[0] = 7;
      d.material = {{stated[0], stated[1], stated[2], 1}, 0, .5f, {glow[0], glow[1], glow[2]}};
      d.domain = k & 1 ? RadiometricDomain::DisplayReferred : RadiometricDomain::SceneReferred;
      if (k & 1) d.material.emission = {};
      for (const auto& [bit, kind] : {std::pair{2u, schema::SurfaceMapKind::Color}, {4u, schema::SurfaceMapKind::MetalRoughness}, {8u, schema::SurfaceMapKind::Emission}}) {
        if (!(k & bit)) continue;
        d.maps.emplace_back().kind = kind;
        d.maps.back().image.bytes[0] = 3;
      }
      if (k & 16) d.lines = scene::SurfaceLines{5, 5, {1, 0, .5f, 1}, .02f};
      d.vertex_colors = k & 32;
      if (value) d.color_by = scene::ValueColor{*value, 0, 1, stops};
      draws.push_back(d);
    }
  scene::DescriptionBuilder b;
  b.view(ortho());
  for (const auto& d : draws) b.draw3(d);
  const auto p = prepare_view(*b.finish(), preset(), {});
  uint32_t late = 0;
  for (uint32_t i = 0; i < draws.size(); ++i) {
    const scene::Draw3& d = draws[i];
    const abi::Look& look = p.looks[i];
    const bool lit = d.domain == RadiometricDomain::SceneReferred;
    const bool colours = std::ranges::contains(d.maps, schema::SurfaceMapKind::Color, &scene::SurfaceMap::kind) || d.lines || d.vertex_colors ||
                         (d.color_by && d.color_by->value == schema::SurfaceValue::Vertex);
    EXPECT_EQ(look_turns_at_pixel(look.meta[0]), lit && colours) << i;
    EXPECT_EQ(emission_turns_at_pixel(look.meta[0]), lit && std::ranges::contains(d.maps, schema::SurfaceMapKind::Emission, &scene::SurfaceMap::kind)) << i;
    EXPECT_EQ(look_turns_at_pixel(p.list->flags[i]), look_turns_at_pixel(look.meta[0])) << "a chunk's flags say it too: " << i;
    late += lit && colours;
    if (!d.color_by) {
      EXPECT_EQ(std::vector(look.base, look.base + 3), std::vector(lit && !colours ? light.begin() : stated.begin(), lit && !colours ? light.end() : stated.end())) << i;
    } else {
      const float* first = p.records.at(look.meta[3]).mvp;  // the list's first colour, a green
      EXPECT_EQ(first[0], lit && !colours ? ir::to_light(std::array{0.f, 1.f, 0.f})[0] : 0) << i;
    }
    if (lit) EXPECT_EQ(look.emission[0], emission_turns_at_pixel(look.meta[0]) ? glow[0] : glow_light[0]) << i;
  }
  EXPECT_EQ(late, 32 * 3 - 4 * 2) << "all of the lit but those of plain colours and of a value by place, with or without other images";
}

// The lines are one entry more, after the images', in what the shader counts by.
TEST(View3dPrepare, LinesOnASurfaceAreAnEntryAfterItsImages) {
  scene::Draw3 d;
  d.model = {identity};
  d.mesh.bytes[0] = 7;
  d.domain = RadiometricDomain::SceneReferred;
  d.lines = scene::SurfaceLines{5, 1, {1, 0, .5f, .25f}, .02f};
  scene::Draw3 both = d, none = d;
  both.lines->part = {.25f, .75f};
  scene::SurfaceMap m;
  m.image.bytes[0] = 3;
  both.maps.push_back(m), none.lines.reset();
  scene::DescriptionBuilder b;
  b.view(ortho());
  for (const auto* o : {&d, &both, &none}) b.draw3(*o);
  const auto p = prepare_view(*b.finish(), preset(), {});
  ASSERT_EQ(p.images.size(), 2u);
  EXPECT_EQ(p.images[1].first, p.images[0].first + kImagesARecord);
  EXPECT_EQ(p.looks[0].meta[0], kFlagMore | p.images[0].first / kImagesARecord << kFirstImageFrom);
  EXPECT_EQ(p.looks[1].meta[0], kFlagMore | 1u << kImageKindsFrom | p.images[1].first / kImagesARecord << kFirstImageFrom);
  EXPECT_EQ(p.looks[2].meta[0], 0u);
  for (const auto at : {p.images[0].first + 1, p.images[1].first + 2}) {
    abi::SurfaceLines l;
    std::memcpy(&l, reinterpret_cast<const std::byte*>(p.records.data()) + at * sizeof l, sizeof l);
    EXPECT_EQ(std::vector(l.color, l.color + 2), (std::vector<float>{1, 0}));
    EXPECT_NEAR(l.color[2], .21404, 1e-4);
    EXPECT_EQ(l.opacity, .25f);
    const bool part = at != p.images[0].first + 1;  // the middle half of what has five lines
    EXPECT_EQ(std::vector(l.every, l.every + 2), (std::vector<float>{part ? 2.f : 4.f, 1}));
    EXPECT_EQ(std::vector(l.from, l.from + 2), (std::vector<float>{part ? 1.f : 0.f, .5f}));
    EXPECT_FLOAT_EQ(l.width, float(.02 / 3 * 100));
  }
}

// A card that stands still keeps its depth at every step, whatever stands beside it in the records.
TEST(View3dPrepare, AStillCardKeepsItsDepthThroughTheShutter) {
  for (const bool air : {false, true}) {
    scene::DescriptionBuilder b;
    b.view(ortho());
    scene::Draw3 mover;
    mover.mesh.bytes[0] = 7;
    mover.model = {identity, identity};
    mover.model[1].at[0] = 1;
    b.draw3(mover);
    b.card({identity}, RadiometricDomain::DisplayReferred, {square()});
    if (air) b.density({scene::Density::Kind::Ball, false, RadiometricDomain::DisplayReferred, {1, 1, 1}, 1, {}, {{}}, {}});
    b.overlay_step({});
    const auto p = prepare_view(*b.finish(), preset(), {});
    ASSERT_EQ(p.steps3d, 2u);
    for (uint32_t r = 1; r < p.record_count; ++r)
      EXPECT_FALSE(std::memcmp(&p.records[r], &p.records[p.record_count + r], sizeof p.records[r])) << "record " << r << (air ? " beside air" : "");
    const auto& plane = p.records[p.records[1].meta[3]].mvp;
    EXPECT_TRUE(std::ranges::any_of(plane, [](float v) { return v != 0; }));
  }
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
  for (const auto& [draw, says] : {std::pair{graded, "tier1.cards[0].draws[0]: only a card's picture has"}, {blended, "a blend mode"}}) {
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
