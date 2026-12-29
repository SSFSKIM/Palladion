// One frame of a small scene through the graph, from the description to an output kind's bytes, for the tests of the
// forms that read a view's raster (raster_outputs.h). The view, the composite and the output kinds are the production
// ones; the overlay is a fixture kernel whose records take every branch of the composite's arithmetic.
#pragma once
#include <functional>
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <map>
#include <numbers>
#include <optional>
#include <set>

#include "meshes.h"
#include "output_planes.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/shapes/shapes.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/air_over.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/raster_outputs.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/solids.h"
#include "scratch.h"
#include "store.h"
#include "tail_control.h"

namespace palladion::render::view3d::raster_test {

using namespace graph;
using loop::FusedOutput;
using U = std::uint32_t;
using A = std::uint64_t;
constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};

struct OverlayPush {
  A records;
  U width, height;
  A tiles;  // of motion.overlay.v2; the other kernel has none
  U shift = 0, pad = 0;
};
static_assert(sizeof(OverlayPush) == loop::check::push::check::gOverlay::size);

/// The overlay as motion.overlay.v1, or with `tiled` as v2, of the same records.
inline void register_overlay(Registry& r, bool tiled) {
  Implementation i;
  i.kind = "engine.overlay2d";
  i.id = tiled ? "check.csOverlayTiled" : "check.csOverlay";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {tiled ? regions::kOverlayTiled : regions::kOverlay, kIds, {}};
  const auto m = loop::check::check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, tiled ? "csOverlayTiled" : "csOverlay", i.id}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "overlay";
    p.cost = loop::test::fixture_cost(pc);
    p.uses = {{SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    if (nodes.front().ids) p.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
    f.passes.push_back(std::move(p));
    return f;
  };
  if (tiled)
    i.exec.outputs = [](const SizeContext& c) {
      return std::vector<std::vector<A>>{{regions::overlay_pixel_bytes(c.width, c.height), regions::overlay_tile_bytes(c.width, c.height)}, {0}};
    };
  i.exec.record = [tiled](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const auto& u = c.uses[0];
    // A step's overlay goes three px for each hundredth that its first draw is less opaque.
    U shift = 0;
    for (const auto& o : regions::FrameContext::from(c.frame).description->overlay)
      if (o->hash == c.nodes.front()->params[0].hash && !o->draws.empty()) shift = 3 * U(std::lround(100 * (1 - o->draws[0]->opacity)));
    const OverlayPush p{e->address(u[tiled ? U(regions::OverlayPixels) : 0]), c.width, c.height, tiled ? e->address(u[regions::OverlayTiles]) : 0, shift};
    const U group = tiled ? regions::kOverlayTile : 8;
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + group - 1) / group, (c.height + group - 1) / group);
    e->end();
  };
  std::string why;
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
}

/// The production registry of an engine, with the surface kinds' two planes or their linear one, each written to
/// Readback memory. `raster`: with the forms under test. `tiled`: overlays store only their tiles with ink.
/// `shutter`: register_shutter's. `both_sorts`: with the view's member that sorts its lists the other way.
/// `beside`: only the forms of the outputs beside sRGB, or all but those. `codes`: with shutter_codes, for one plane. `air`: with what lays lines and the air
/// over a frame from two views.
/// `last`: what is done to it when all is there.
inline std::shared_ptr<const RegistrySnapshot> registry(bool one_plane, bool raster = true, bool tiled = false,
                                                       const ShutterOptions& shutter = {}, bool both_sorts = false,
                                                       std::optional<bool> beside = {}, bool codes = false, bool air = false, void (*last)(Registry&) = nullptr) {
  Registry r;
  register_today_kinds(r);
  exprnodes::register_kind(r);
  exprnodes::register_tape(r);
  shapes::register_kind(r), shapes::register_shapes(r);
  if (air) rows::register_kind(r), rows::add_rows(r, rows::Package::open({})), register_lines_kind(r), register_lines(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_bodies(r);
  register_view3d(r, ViewStorage::Stored, CountLinks::Granted, TileResolve::PerFrame, true, Layers::TileMemory);
  if (both_sorts) register_other_tail_sort(r);
  regions::register_composite(r);
  regions::register_composite_views(r);
  loop::register_output_forms(r);
  loop::test::register_readback_forms(r);
  register_overlay(r, tiled);
  std::string why;
  coverage2d::register_layer2d(r);
  coverage2d::register_cards2d(r);
  for (const char* kind : {coverage2d::kLayerKind, coverage2d::kCardsKind})
    for (auto cls : kClasses) EXPECT_TRUE(r.prefer(kind, cls, {coverage2d::kGroup}, &why)) << why;
  ShutterOptions with = shutter;
  with.cards = true;
  register_shutter(r, with);
  register_surfaces_kind(r), register_surfaces(r);
  register_lit_kind(r), register_lit(r, ViewStorage::Stored, TileResolve::PerFrame, true);
  register_shutter_lookup(r, with);
  const auto add = [&](const Implementation& i) {
    EXPECT_TRUE(r.add_implementation(i, &why)) << why;
    for (auto cls : i.classes) EXPECT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
  };
  const auto surface = [&](OutputKind k, bool wide = false) { return one_plane ? loop::test::linear_check(k, wide) : loop::test::planes_check(k, wide); };
  add(loop::output_implementation_of(OutputKind::Rgba8));
  add(loop::output_implementation_of(OutputKind::Nv12));
  add(surface(OutputKind::Surface));
  add(surface(OutputKind::Surface10));
  EXPECT_TRUE(r.add_implementation(surface(OutputKind::Surface10, true), &why)) << why;  // preset_of names it
  for (FusedOutput o : loop::kFusedOutputs) {
    if ((one_plane ? planar(o) : linear(o)) || beside.value_or(wide(o)) != wide(o)) continue;
    const auto form = [&](FusedForm f, U link) {
      if (planar(o) || linear(o)) f.chain.back().group = surface(kind_of(o), wide(o)).id;
      if (planar(o)) f.exec = loop::test::captured(std::move(f.exec), f.id, bits_of(o), link);
      EXPECT_TRUE(r.add_fused(std::move(f), &why)) << why;
    };
    FusedForm two = loop::fused_output(o);
    form(two, 1);
    for (auto cls : kClasses)
      if (raster && two.runs_on(cls)) form(raster_output(o, cls), 2);
  }
  if (codes)
    for (FusedForm& f : shutter_codes(r, with)) {
      f.chain.back().group = surface(f.id.ends_with("10") ? OutputKind::Surface10 : OutputKind::Surface).id;
      EXPECT_TRUE(r.add_fused(std::move(f), &why)) << why;
    }
  if (last) last(r);
  auto snapshot = r.freeze(&why);
  EXPECT_TRUE(snapshot) << why;
  return snapshot;
}

struct Scene {
  bool overlay = false, translucent = false, empty = false, hills = false;
  bool back = false;     // a lit surface with two sides, seen from behind
  bool formula = false;  // three rings, two of them the same surface in two places
  bool sampled = false;  // these read samples: no hit on them is moved (surfaces.h)
  bool turned = false;   // their normals point inward, their u runs down along the grid, and both sides are drawn
  bool sheet = false;    // one sheet of four samples a side, far larger than the picture, in place of them
  bool crowd = false;    // before them forty out of sight, each with a kernel of its own
  U finer = 1;           // so many times their samples, along each way
  bool glass = false;    // lit transparent things through the opaque ones, and before them two that no light is asked for
  float camera = 0;  // where the camera is on its way
  U steps = 1;
  float fov = .9f;
  bool lamp_goes = false;           // the first lamp turns, and it and the sky brighten from step to step
  U camera_step = 0, lamp_step = 0;  // what the first step shows
  bool images = false;  // on the rings, one for each thing that an image says of a surface
  bool matte = false;  // no surface mirrors much
  U pile = 0;  // that many transparent cubes about one place, some of which let nothing through
  bool air = false;  // a glow, a cloud and a mist, of scene light and as it is shown
  bool unmirrored = false;  // every surface stands as it was made, so that a raster may leave out faces (raster_step.h)
  bool mirrored_aside = false;  // one out of sight does not
  const std::function<void(scene::Draw3&)>* dress = nullptr;  // done to each lit draw
};

/// Lit and display-referred draws over one another, some mirrored, behind and past the frame's edge, over a background
/// no half holds exactly.
inline std::shared_ptr<const scene::FrameDescription> describe(const Meshes& meshes, const Scene& scene, U width, U height) {
  scene::DescriptionBuilder b;
  const auto add = [&](scene::Draw3& d) {
    if (scene.dress && d.domain == schema::RadiometricDomain::SceneReferred) (*scene.dress)(d);
    b.draw3(d);
  };
  scene::View v;
  v.background = {.13f, .27f, .41f};
  v.frame_size = {8.f * float(width) / float(height), 8.f};
  for (U k = 0; k < scene.steps; ++k)
    v.steps.push_back({{std::cos(scene.camera), 0, std::sin(scene.camera), 0, 0, 1, 0, 0, -std::sin(scene.camera), 0,
                        std::cos(scene.camera), 0, .01f * float(k + scene.camera_step) + 3.7f * scene.camera, scene.camera, -9, 1}, schema::Projection::Perspective, scene.fov, 0, .1f, 100.f});
  b.view(v);
  if (!scene.lamp_goes) {
    b.light({{-.3f, -.5f, -1}, {1, .9f, .8f}, 3});
  } else {
    std::vector<scene::LampValue> goes;
    for (U k = 0; k < scene.steps; ++k) goes.push_back({{-.3f + .3f * float(k + scene.lamp_step), -.5f, -1}, {}, {1, .9f, .8f}, 3 + float(k + scene.lamp_step)});
    scene::Lamp lamp;
    lamp.value = scene::Within<scene::LampValue>::of(goes);
    b.lamp(lamp);
    std::vector<scene::SkyValue> sky;
    for (U k = 0; k < scene.steps; ++k) {
      const float e = .05f + .1f * float(k + scene.lamp_step);
      sky.push_back({{e, e, e}, {e, e, e}, {e, e, e}});
    }
    b.sky(scene::Within<scene::SkyValue>::of(sky));
  }
  b.light({{1, .2f, -.4f}, {.3f, .5f, 1}, 40});  // far past white
  if (!scene.lamp_goes) b.environment({.05f, .06f, .08f});
  if (scene.air) {
    using enum scene::Density::Kind;
    constexpr auto kLight = schema::RadiometricDomain::SceneReferred;  // so a surface's light stays light
    scene::Pose ball;
    ball.turn = {2, 0, 0, 0, 0, 1.5f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1};
    ball.at = {.5, .3, -.5};
    b.density({Halo, false, kLight, {2, 1.6f, .8f}, 1, {.1f, 0}, {ball}, {}});
    ball.at = {-1.5, 0, 1};
    b.density({Ball, true, kLight, {.8f, .8f, .8f}, 1.2f, {}, {ball}, {}});
    b.density({Haze, true, kLight, {.4f, .5f, .7f}, .04f, {}, {{}}, {}});
  }
  const auto put = [&](const ir::Hash& mesh, float x, float y, float z, float size, float turn, bool lit, scene::Vec4 colour,
                       float mirror = 1, bool translucent = false, bool glass = false) {
    scene::Draw3 d;
    if (scene.unmirrored) mirror = std::abs(mirror);
    const float c = std::cos(turn) * size, s = std::sin(turn) * size;
    d.mesh = mesh;
    d.model = {scene::Mat4{mirror * c, mirror * s, 0, 0, -s * .8f, c * .8f, .6f * size, 0, s * .6f, -c * .6f, .8f * size, 0, x, y, z, 1}};
    d.domain = lit ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
    d.material = {colour, lit && !scene.matte ? .3f : 0.f, scene.matte ? 1.f : .45f, {}};
    d.double_sided = mesh == meshes.fan;
    d.translucent = translucent, d.glass = glass;
    d.entity = U(1 + x * 7 + 50);
    add(d);
  };
  if (!scene.empty) {
    put(meshes.cube, -1.8f, .4f, 0, 1.2f, .4f, true, {1.3f, .3f, -.2f, 1});  // held to 1 and 0
    put(meshes.cube, 1.1f, -.6f, -.7f, 1.4f, 1.1f, true, {.2f, .7f, .4f, 1}, -1);
    put(meshes.fan, 0, 0, 1.2f, 3.1f, .2f, false, {.95f, .85f, .1f, 1});
    put(meshes.fan, .3f, .2f, .9f, 2.7f, .5f, true, {.4f, .5f, .9f, 1});
    put(meshes.cube, 4.6f, 1.9f, .2f, 1.1f, .8f, false, {.15f, .35f, .75f, 1});
  }
  if (scene.back) {
    scene::Draw3 d;
    d.mesh = meshes.fan;
    d.model = {scene::Mat4{-1.5f, 0, .4f, 0, 0, 1.6f, 0, 0, -.4f, 0, -1.5f, 0, -2.6f, -1.4f, -2, 1}};  // turned about, not mirrored
    d.domain = schema::RadiometricDomain::SceneReferred;
    d.material = {{.6f, .6f, .3f, 1}, 0, scene.matte ? 1.f : .5f, {}};
    d.double_sided = true;
    d.entity = 77;
    add(d);
  }
  if (scene.hills) put(meshes.hills, .2f, -.3f, -1, 4.4f, .15f, true, {.7f, .65f, .5f, 1});
  if (scene.crowd)
    for (const auto& outputs : meshes.crowd) {
      scene::Draw3 d;
      d.kind = scene::Draw3::Kind::Kernel;
      d.kernel = {meshes.ring, outputs, 1, {}, 9, 9, {0, 1, 0, 1}};
      d.kernel.params.assign(scene.steps, .4f);
      d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -60, 1}};
      d.domain = schema::RadiometricDomain::SceneReferred;
      b.draw3(d);
    }
  if (scene.formula) {
    std::vector rings{std::tuple{-1.9f, -1.6f, .4f, 24u}, {2.2f, 1.4f, 1.9f, 33u}, {.4f, 1.7f, .4f, 24u}};
    if (scene.sheet) rings = {{0.f, 0.f, .4f, 4u}};
    std::vector<U> outputs = scene.sheet ? meshes.sheet_outputs[scene.sampled] : scene.sampled ? meshes.sampled_outputs : meshes.ring_outputs;
    if (scene.turned) std::swap(outputs[0], outputs[1]);
    for (const auto& [x, y, time, samples] : rings) {
      scene::Draw3 d;
      d.kind = scene::Draw3::Kind::Kernel;
      d.kernel = {scene.sampled ? meshes.sampled_ring : meshes.ring, outputs, 1, {}, (samples - 1) * scene.finer + 1, (scene.sheet ? 3 : 16) * scene.finer + 1, {scene.turned ? 1.f : 0.f, scene.turned ? 0.f : 1.f, 0, 1}};
      for (U k = 0; k < scene.steps; ++k) d.kernel.params.push_back(time + .1f * float(k));
      d.model = {scene::Mat4{1, 0, 0, 0, 0, .8f, .6f, 0, 0, -.6f, .8f, 0, x, y, 1.5f, 1}};
      d.domain = schema::RadiometricDomain::SceneReferred;
      d.material = {{.3f, .6f, .8f, 1}, .1f, .4f, {}};
      d.entity = samples, d.double_sided = scene.turned || scene.sheet;
      if (scene.images)
        for (const auto kind : schema::EnumValuesSurfaceMapKind()) {
          if (kind > schema::SurfaceMapKind::Cut) break;  // not drawn yet
          scene::SurfaceMap m;
          m.kind = kind, m.image = meshes.pattern;
          m.to_image = {1, 0, 0, -1, 0, 1};
          if (scene.sheet) m.to_image = {150, 0, 0, -150, 0, 1};
          m.wrap_u = m.wrap_v = schema::Spread::Repeat;
          if (kind == schema::SurfaceMapKind::Emission) d.material.emission = {.2f, .1f, .3f};
          d.material.roughness = 1;  // which the image takes to a quarter: no highlight that a hair's breadth moves
          if (kind != schema::SurfaceMapKind::Cut) d.maps.push_back(m);
        }
      add(d);
    }
  }
  if (scene.translucent) put(meshes.cube, 0, 0, 2.f, .8f, .3f, true, {.5f, .5f, .5f, .4f}, 1, true);
  if (scene.glass) {
    put(meshes.hills, -.1f, .2f, .3f, 3.6f, .9f, true, {.3f, .6f, .8f, .35f}, 1, true);
    put(meshes.cube, .4f, .5f, 1.1f, 1.3f, .7f, true, {.7f, .4f, .3f, .5f}, -1, true, true);
    put(meshes.fan, -.6f, -.3f, 1.9f, 2.2f, .4f, true, {.5f, .6f, .3f, 1}, 1, true);
    put(meshes.cube, -1.4f, -.7f, 1.6f, 1.5f, 1.2f, true, {.3f, .5f, .6f, .2f}, 1, true, true);
    put(meshes.cube, 0, 0, 3.f, 1.6f, .3f, false, {.5f, .5f, .5f, .4f}, 1, true);  // has its light
    put(meshes.cube, 0, 0, 3.5f, 1.4f, .3f, true, {.5f, .5f, .5f, 0}, 1, true);    // not to be seen
  }
  for (U k = 0; k < scene.pile; ++k) {
    // By threes in one place. Their faces cross, and the later ones are smaller, so that pixels hold every count of them.
    const float a = 2.4f * float(k / 3), out = .012f * float(k / 3);
    put(meshes.cube, out * std::cos(a), out * std::sin(a), 2.5f + .3f * std::sin(5 * a), 2.2f - 1.8f * float(k / 3 * 3) / float(scene.pile), a, k % 2,
        {.3f + .2f * std::sin(a), .5f, .5f + .4f * std::cos(a), k % 11 == 7 ? 1.f : .02f + .01f * float(k % 7)}, 1, true);
  }
  if (scene.mirrored_aside) {
    scene::Draw3 d;
    d.mesh = meshes.cube;
    d.model = {scene::Mat4{-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -60, 1}};
    d.domain = schema::RadiometricDomain::SceneReferred;
    b.draw3(d);
  }
  if (scene.overlay)
    for (U k = 0; k < scene.steps; ++k) b.overlay_step({scene::Draw2{}});
  return b.finish();
}

/// The frame with a panel far off for each sun, as large to see and as bright.
inline std::shared_ptr<const scene::FrameDescription> panels_for(const scene::FrameDescription& suns) {
  auto panels = std::make_shared<scene::FrameDescription>(suns);
  auto lamps = std::make_shared<scene::Scene3>(*suns.scene3);
  for (scene::Lamp& l : lamps->lamps) {
    constexpr double kFar = 3000;
    const double side = 2 * kFar * std::tan(double(l.angular_size) / 2) * std::sqrt(std::numbers::pi) / 2;  // as large to see
    l.kind = schema::LightKind::Rectangle, l.width = l.height = float(side), l.angular_size = 0;
    for (scene::LampValue& v : l.value.values) {
      const double length = std::hypot(double(v.direction[0]), double(v.direction[1]), double(v.direction[2]));
      const std::array<double, 3> to{v.direction[0] / length, v.direction[1] / length, v.direction[2] / length};
      const double flat = std::hypot(to[0], to[1]);
      const std::array<double, 3> x = flat > 1e-6 ? std::array{-to[1] / flat, to[0] / flat, 0.} : std::array{1., 0., 0.};
      const std::array<double, 3> y{to[1] * x[2] - to[2] * x[1], to[2] * x[0] - to[0] * x[2], to[0] * x[1] - to[1] * x[0]};
      for (U a = 0; a < 3; ++a) v.place[a] = float(x[a]), v.place[4 + a] = float(y[a]), v.place[8 + a] = float(to[a]), v.place[12 + a] = float(to[a] * kFar);
      v.place[15] = 1;
      v.strength = float(v.strength * std::numbers::pi * kFar * kFar);
      v.direction = {};
    }
  }
  panels->scene3 = lamps;
  return panels;
}

/// What a frame is asked for beside its description.
struct Ask {
  FusedOutput form = FusedOutput::Rgba8;
  U width = 128, height = 72, steps = 1;
  A dispatch_ns = 0;
  A slot_bytes = 0;    // the most that a slot holds, where not the device's
  bool fused = true;  // off: every link by itself
  bool ids = false;
  bool two_views = false;  // a moving shutter by engine.shutter (shutter.h)
  bool wide = false;       // or by engine.shutter.lookup
  bool lit = false;        // the views are engine.lit3d's, all of the light arriving
  const char* transform = "AgX", *output = "sRGB";
  schema::MovingPlaces places = schema::MovingPlaces::resting;
  std::vector<std::pair<std::string, A>> pools;  // of the views' lists, by the capacity's name
  std::string view;  // the member of engine.view3d to draw with, or the device's
  enum class Cards { Paths, Pictures, PicturesUnordered } cards = Cards::Paths;  // the last: each pixel puts them in order
  FinishBy finish;  // with it, a glow starts from the frame's first view
  const char* shutter = "shutter.lookup";  // the member of engine.shutter that the preset names
  std::function<Answer(const ProductRequest&)> store = [](const ProductRequest&) { return Answer::Keep; };
  bool kernels = false;  // formulas are answered for by kernels of their own, as the masters have it
};

/// The linear plane without what its rows hold past the even width, which is unspecified.
inline std::vector<std::uint8_t> tight(const std::vector<std::uint8_t>& plane, U bits, U width, U height) {
  const loop::Extent e = loop::even_extent(width, height);
  const U pitch = loop::surface_pitch(width, bits), row = e.width * (bits > 8 ? 2 : 1);
  std::vector<std::uint8_t> out;
  for (std::size_t at = 0; at + pitch <= plane.size(); at += pitch)
    out.insert(out.end(), plane.begin() + at, plane.begin() + at + row);
  EXPECT_EQ(out.size(), std::size_t(row) * e.height * 3 / 2);
  return out;
}

/// The outputs a form is for.
inline std::vector<const char*> outputs_of(FusedOutput o) {
  if (loop::wide(o)) return {"Rec.709", "Display P3", "PQ"};
  return {"sRGB"};
}

/// Holds everything an instance points into.
struct Frame {
  std::optional<ResolvedPreset> preset;
  BuildResult built;
  Canonical canon;
  Lowered lowered;
  std::shared_ptr<const regions::FrameContext> data;
  std::unique_ptr<LocalResolver> resolver;
  LocalCapacityTable capacities;
  std::map<CapacityId, std::uint64_t> demands;  // of this frame, by the attempts before
  InstanceContext ctx;
  tail_control::Pick pick;
  Instantiated inst;

  std::multiset<std::string> ran() const {
    std::multiset<std::string> out;
    for (const Unit& u : inst.instance->units) {
      std::set<U> works;
      for (const PassSite& s : u.passes)
        if (s.kind == PassSite::Kind::Work && works.insert(s.work).second) out.insert(inst.instance->works[s.work].implementation);
    }
    return out;
  }
};

/// The preset that `ask` names, with `extra` tuning over its own.
inline void preset_of(const gpu::Device& d, const RegistrySnapshot& reg, const Ask& ask,
                      const std::vector<std::pair<std::string, A>>& extra, std::optional<ResolvedPreset>& out,
                      std::shared_ptr<const schema::PresetSettingsT>* settings = nullptr) {
  auto p = builtin_preset(ask.kernels ? "master-1080p" : "preview", reg);
  ASSERT_TRUE(p);
  p->settings->output_width = ask.width;
  p->settings->output_height = ask.height;
  p->settings->shutter_steps = ask.steps;
  p->settings->samples_3d = 4;
  p->settings->view_transform = ask.transform;
  p->settings->moving_places = ask.places;
  p->settings->output_transform = ask.output;
  if (ask.output != std::string("sRGB"))
    for (auto& line : p->class_preferences)
      if (line->node == "engine.out.surface10")
        for (const char* id : {"check.out.surface10.wide", "check.out.surface10-linear.wide"})
          if (reg.implementation(line->node, id)) line->implementations = {id};
  const auto tune = [&](const char* name, A value) {
    std::erase_if(p->tuning->entries, [&](const auto& e) { return e->name == name; });
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = name;
    t->value = value;
    p->tuning->entries.push_back(std::move(t));
  };
  if (ask.dispatch_ns) tune("dispatch_ns", ask.dispatch_ns);
  if (ask.slot_bytes) tune("slot_bytes_limit", ask.slot_bytes);
  tune("unfused", !ask.fused);
  for (auto& line : p->class_preferences)
    if (line->node == kShutter) line->implementations = {ask.shutter};
  for (const auto& [name, value] : extra) tune(name.c_str(), value);
  std::string why;
  out = resolve_preset(*p, reg, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(out) << why;
  if (settings) *settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);
}

/// Every pixel may be an edge: the stored view needs no second attempt under that preset. Its records come after the
/// tiles' light.
inline void learn_edges(const gpu::Device& d, const Ask& ask, const ResolvedPreset& preset, LocalCapacityTable& capacities) {
  const std::string view = ask.view.empty() ? view_implementation(d.deviceClass(), CountLinks::Granted) : ask.view;
  const auto all = [](A width, A height) { return graph::light_records(width, height) + width * height; };
  for (const std::string& member : {view, view + ".opaque", view + ".tile", view + ".pictures"})
    capacities.learn({"engine.view3d", member, "edges", preset.key}, all(ask.width, ask.height));
  if (ask.lit) {
    const A pixels = A(ask.width) * ask.height;
    for (const std::string& member : {lit_implementation(d.deviceClass()), lit_implementation(d.deviceClass()) + ".opaque"}) capacities.learn({kLit, member, "edges", preset.key}, all(ask.width, ask.height));
    for (const char* kind : {kSurfaces, kDrawnSurfaces}) capacities.learn({kind, surfaces_implementation(d.deviceClass()), "rest", preset.key}, 3 * pixels);
  }
  if (ask.wide) {
    const A pixels = A(ask.width + 256) * (ask.height + 256);
    const bool metal = d.deviceClass() == gpu::DeviceClass::AppleTile;
    capacities.learn({kWideLit, metal ? "lit.surfaces.wide.metal" : "lit.surfaces.wide", "edges", preset.key}, all(ask.width + 256, ask.height + 256));
    for (const char* kind : {kWideSurfaces, kWideDrawnSurfaces, kWideUnderSurfaces}) capacities.learn({kind, surfaces_implementation(d.deviceClass()), "rest", preset.key}, 3 * pixels);
    for (const char* member : {metal ? "shutter.glass.metal" : "shutter.glass", "shutter.glass.air"}) capacities.learn({kShutterGlass, member, "edges", preset.key}, all(ask.width + 256, ask.height + 256));
    capacities.learn({kAirOver, kAirOver, "records", preset.key}, pixels / 16);
    capacities.learn({kSolids, kSolids, "tiles", preset.key}, pixels / 256 + 1024);
  }
  for (const auto& [name, records] : ask.pools) {
    for (const std::string& member : {view, view + ".tile"}) capacities.learn({"engine.view3d", member, name, preset.key}, records);
    capacities.learn({kShutter, ask.shutter, name, preset.key}, records);
    for (const char* member : {d.deviceClass() == gpu::DeviceClass::AppleTile ? "shutter.glass.metal" : "shutter.glass", "shutter.glass.air"}) capacities.learn({kShutterGlass, member, name, preset.key}, records);
    capacities.learn({kLit, lit_implementation(d.deviceClass()), name, preset.key}, records);
  }
}

/// The frame's graph, what its nodes read and its capacities: everything before a plan.
inline void build_frame(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg,
                        const std::shared_ptr<const scene::FrameDescription>& desc, const Meshes& meshes, TestStore& store,
                        const Ask& ask, Frame& f) {
  std::shared_ptr<const schema::PresetSettingsT> settings;
  ASSERT_NO_FATAL_FAILURE(preset_of(d, *reg, ask, {}, f.preset, &settings));
  const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
  regions::Producers producers;
  CardFrames pictures;
  std::vector<Params> kept, drawn;
  if (ask.cards != Ask::Cards::Paths) {
    const auto layers = std::make_shared<coverage2d::LayerStore>();
    layers->draw_on(d.deviceClass());
    const auto views = views_of(*desc, {{kind_of(ask.form)}, false, ask.ids, ask.two_views});
    pictures = card_frames(*desc, ask.width, ask.height, resources, layers->cells(), {}, {}, ask.cards == Ask::Cards::Pictures, views, &store);
    ASSERT_TRUE(!desc->scene3 || desc->scene3->cards.empty() || !pictures.steps.empty());
    producers.layers = coverage2d::LayerData::make(pictures.contents(), layers);
    for (const auto& step : pictures.steps)
      if (step && step->drawn) producers.drawn_steps.push_back(step->drawn);
  }
  producers.view = std::make_shared<const FrameData>(desc, *settings, resources, store, std::vector<loop::ResidentRequest>{}, pictures);
  if (ask.two_views) producers.shutter = std::make_shared<const ShutterData>(producers.view, ask.wide, bool(ask.finish));
  TodayRoots roots{{kind_of(ask.form)}, false, ask.ids, ask.two_views};
  roots.lit = ask.lit;
  pictures.inputs(roots, kept, drawn);
  if (desc->scene3) roots.cards_in_views = cards_in_views(*desc->scene3, pictures.at(0));
  if (has_lines(*desc)) {  // constant columns; the fixture's registry has no row formulas
    const bool whole = ask.two_views && ask.wide;
    roots.lines = [&, whole](GraphBuilder& b) { return add_lines(b, *desc, ask.width, ask.height, 0, whole); };
    producers.lines = ViewLines::of(*desc, ask.width, ask.height, 0, whole);
    const auto& works = producers.lines->works;
    auto residents = std::make_shared<rows::Residents>(works, nullptr);
    residents->found(store.request(residents->requests()), 0);
    producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{rows::Package::open({}), works, residents});
  }
  roots.bodies = [&](GraphBuilder& b, std::uint32_t step) { return add_bodies(b, *desc, step); };
  roots.walk_of = [&](std::uint32_t body, std::uint32_t step) { return walk_of(*desc, body, step); };
  roots.one_walk = one_walk(*desc);
  if (ask.two_views && ask.wide && shutter_draws(*desc, ask.width, ask.height)) roots.wide = {ask.width + 2 * producers.shutter->margin, ask.height + 2 * producers.shutter->margin}, roots.margin = producers.shutter->margin;
  f.built = build_today(*desc, *reg, roots, {}, kept, drawn, {}, nullptr, ask.finish);
  ASSERT_TRUE(f.built.graph) << f.built.errors.at(0).message;
  producers.expressions = exprnodes::FrameData::make(*desc, exprnodes::Package::open(resources, exprnodes::surfaces_of({&desc, 1})));
  const scene::Scene3* scene = desc->scene3.get();
  if (auto samples = scene ? shapes::Residents::of(store, {&scene, 1}, resources, meshes.blobs, false) : nullptr) producers.shapes = shapes::FrameData::make(*scene, std::move(samples));
  f.data = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
  learn_edges(d, ask, *f.preset, f.capacities);
}

/// `f.inst` says why where there is no instance.
inline void try_frame(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
                              const std::shared_ptr<const scene::FrameDescription>& desc, const Meshes& meshes, TestStore& store,
                              const Ask& ask, Frame& f) {
  ASSERT_NO_FATAL_FAILURE(build_frame(d, reg, desc, meshes, store, ask, f));
  f.canon = canonical(*f.built.graph);
  f.lowered = lower(f.canon.shape, *f.preset, *reg);
  ASSERT_TRUE(f.lowered.plan) << f.lowered.error;
  f.resolver = std::make_unique<LocalResolver>(d, d.derivedBudget());
  f.resolver->policy = ask.store;
  f.ctx.graph = &*f.built.graph;
  f.ctx.canonical = &f.canon;
  f.ctx.plan = f.lowered.plan.get();
  f.ctx.registry = reg;
  f.ctx.preset = &*f.preset;
  f.ctx.resolver = f.resolver.get();
  f.ctx.capacities = &f.capacities;
  f.ctx.demands = f.demands;
  f.ctx.pipelines = pl;
  f.ctx.device = &d;
  f.ctx.frame = f.data->context();
  f.ctx.count_dispatches = true;
  if (!ask.view.empty()) f.pick.member = ask.view, f.ctx.chooser = &f.pick;
  f.inst = instantiate(f.ctx);
}
inline void instantiate_frame(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
                              const std::shared_ptr<const scene::FrameDescription>& desc, const Meshes& meshes, TestStore& store,
                              const Ask& ask, Frame& f) {
  ASSERT_NO_FATAL_FAILURE(try_frame(d, reg, pl, desc, meshes, store, ask, f));
  ASSERT_TRUE(f.inst.instance) << f.inst.error;
}

/// Records and submits every unit; `out` gets the last Readback slot that a pass of the output kind or its form wrote.
/// The pools must hold what they are asked for, or `demands` gets those that did not, and nothing after them is run.
inline void run(gpu::Device& d, gpu::trace::TraceDevice* trace, Frame& f, std::vector<std::uint8_t>& out,
                regions::ProducerCounts* counts = nullptr, std::vector<std::pair<std::string, A>>* demands = nullptr,
                loop::FoldedRows* rows = nullptr) {  // what the frame's linear plane told of its rows
  const regions::CounterScope scope(counts);
  std::string why;
  for (U n = 0; n < f.inst.instance->units.size(); ++n) {
    const Unit& unit = f.inst.instance->units[n];
    auto a = testing::serial_admit(d, unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(*f.inst.instance, n, *a.frame, f.ctx, &why)) << why;
    auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    ASSERT_TRUE(record(*f.inst.instance, n, *rec, d, f.ctx, &why)) << why;
    bool again = false;
    std::string asked;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent& event) {
      if (trace) return;
      for (const auto& j : unit.judged)
        if (j.segment == event.segment()) {
          const auto verdict = judge(*f.inst.instance, n, event.segment(), *raw);
          again |= verdict.retry;
          EXPECT_FALSE(verdict.reject);
          for (const auto& [i, demand] : verdict.demands) {
            const CapacityId& of = f.inst.instance->capacities.at(i);
            if (verdict.retry) asked += of.kind + "'s " + of.role + " (" + of.implementation + "): " + std::to_string(demand) + "; ";
            if (demands) {
              demands->emplace_back(of.role, demand), f.capacities.learn(of, demand);
              f.demands[of] = std::max(f.demands[of], demand);
            }
          }
          const Work& w = f.inst.instance->works[j.work];
          for (const loop::RowCells& of : loop::kRowCells)
            if (rows && w.fragment->judged[j.point].name == of.point)
              *rows = loop::fold_row_cells(of, raw->readback(j.readbacks.at(0)), w.width, w.height);
        }
      for (U i = 0; i < unit.slots.size(); ++i) {
        if (unit.graph.slots[i].memory != gpu::Memory::Readback || unit.slots[i].role != SlotSite::Role::Product) continue;
        const auto bytes = raw->readback(i);
        if (!bytes.empty()) out.assign(reinterpret_cast<const std::uint8_t*>(bytes.data()), reinterpret_cast<const std::uint8_t*>(bytes.data()) + bytes.size());
      }
    });
    std::vector<gpu::SegmentRef> segs;
    for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
    const auto serial = d.submit(segs);
    ASSERT_NE(serial, 0u) << rec->refusal();
    if (trace) trace->completeAll();
    ASSERT_EQ(d.wait(serial).outcome, gpu::Outcome::Completed);
    if (!demands) ASSERT_FALSE(again) << "the reference has to be whole at its first attempt; it asked for " << asked;
    a.frame->release();
    d.reclaim();
    if (again) return;
  }
}

}  // namespace palladion::render::view3d::raster_test
