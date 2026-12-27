// engine.light_arrived beside light that can be told by hand: a sky over a floor, a lamp that brings nothing, a closed room that glows, a slab that
// glows over a floor.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

#include "../../sky/tests/world.h"
#include "palladion/render/traced/traced.h"
#include "palladion/render/view3d/arrived.h"
#include "surfaces_here.h"

namespace palladion::render::traced::test {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using A = std::uint64_t;
using V = std::array<float, 3>;

#define PLD_ARRIVED_OPEN(dev)                       \
  gpu::DeviceOptions dev##Options = tk::options();  \
  dev##Options.rays = true;                         \
  PLD_GPU_OPEN(dev, dev##Options);                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone"; \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;

const view3d::raster_test::Meshes& meshes() {
  static const view3d::raster_test::Meshes m;
  return m;
}

constexpr float kExposure = 1 / 1.2f;  // of a view whose exposure is 0 EV

struct Box {
  V at, half;
  float base = .5f, glow = 0, metal = 0, rough = 1, specular = 0;
};
struct Seen {
  std::vector<Box> boxes;
  float high = 10, tall = 4;  // straight down from so high, so many metres of it
  V overhead{}, horizon{};
  bool sun = false;
  std::shared_ptr<const scene::FrameDescription> made() const {
    scene::View v;
    v.frame_size = {16, 9};
    scene::CameraStep c;
    c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -high, 1};
    c.projection = schema::Projection::Orthographic;
    c.ortho_height = tall, c.near = .01f, c.far = 100;
    v.steps = {c};
    scene::DescriptionBuilder b;
    b.view(v);
    b.sky(scene::Within<scene::SkyValue>::of(std::vector<scene::SkyValue>{{overhead, horizon, V{}}}));
    if (sun) {
      scene::Lamp l;
      l.value = scene::Within<scene::LampValue>::of(std::vector<scene::LampValue>{{{.6f, 0, .8f}, {}, {1, 1, 1}, 5}});
      b.lamp(l);
    }
    for (const Box& x : boxes) {
      scene::Draw3 w;
      w.mesh = meshes().cube;
      w.model = {scene::Mat4{x.half[0], 0, 0, 0, 0, x.half[1], 0, 0, 0, 0, x.half[2], 0, x.at[0], x.at[1], x.at[2], 1}};
      w.domain = schema::RadiometricDomain::SceneReferred;
      w.material.base_color = {x.base, x.base, x.base, 1}, w.material.emission = {x.glow, x.glow, x.glow};
      w.material.metalness = x.metal, w.material.roughness = x.rough, w.material.specular = x.specular;
      b.draw3(w);
    }
    return b.finish();
  }
};
const Box kFloor{{0, 0, -.5f}, {60, 60, .5f}};

struct Place {
  U pixel = 0;  // from 1; 0: there is none
  V matte{}, gloss{};
  float close = 0, sharp = -1;
};
struct Places {
  U across = 0, down = 0;
  std::vector<Place> of;
  std::vector<std::uint8_t> bytes;
};
V radiance(U w) {
  const float unit = std::ldexp(1.f, int(w >> 27) - 24);
  return {float(w & 511) * unit, float(w >> 9 & 511) * unit, float(w >> 18 & 511) * unit};
}

constexpr char kRead[] = "check.read_arrived", kWords[] = "check.arrived";
void register_reader(Registry& r) {
  std::string why;
  NodeKind k;
  k.id = kRead, k.stage = Stage::Frame, k.conversion = Conversion::Ingest;
  PortDecl in;
  in.name = "arrived";
  k.inputs = {in};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = view3d::kArrivedBytes, words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {words}, ""}, &why)) << why;
  Implementation i;
  i.kind = kRead, i.id = "read", i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{view3d::kArrivedForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes.push_back({"read back", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::input(0, 0, view3d::ArrivedPlaces), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}}, {}, {}});
    return f;
  };
  static const auto bytes = [](const SizeContext& c) { return view3d::kArrivedBytes * view3d::arrived_places(c.width, c.height, 1); };  // the most
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{bytes(c)}}; };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse].slot].bytes); };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kRead, gpu::DeviceClass::VulkanCore, {"read"}, &why)) << why;
}

struct World {
  gpu::Device& d;
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
  view3d::TestStore store;
  LocalCapacityTable capacities;
  U width = 320, height = 180;

  explicit World(gpu::Device& device) : d(device), store(device) {
    Registry r;
    register_today_kinds(r);
    exprnodes::register_kind(r), exprnodes::register_tape(r);
    register_engine_forms(r), register_graph_tuning(r);
    view3d::register_surfaces_kind(r), view3d::register_surfaces(r);
    rays::register_rays(r);
    register_arrived(r);
    register_reader(r);
    std::string why;
    registry = r.freeze(&why);
    EXPECT_TRUE(registry) << why;
    pipelines = Pipelines::begin(*registry, d, nullptr, &why, 0);
    EXPECT_TRUE(pipelines) << why;
  }

  void operator()(const Seen& seen, const Arrived& how, Places& out) {
    const auto desc = seen.made();
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    p->settings->output_width = width, p->settings->output_height = height, p->settings->shutter_steps = 1, p->settings->samples_3d = 4;
    std::string why;
    const auto preset = resolve_preset(*p, *registry, d.deviceClass(), d.facts(), &why);
    ASSERT_TRUE(preset) << why;
    const auto settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);
    const regions::ResourceFn resources = [](const ir::Hash& h) { return meshes()(h); };
    const Things things = Things::of(desc, [&](const ir::Hash& h) { return meshes()(h).size(); });
    GraphBuilder b(*registry);
    const NodeRef surfaces = b.add(view3d::kSurfaces, {Value::of(desc->view->hash), Value::of(desc->scene3->hash), Value::u32(0)}, {{}});
    b.picture(b.add(kRead, {}, {{Input::of(add_arrived(b, *desc, things, {}, Input::of(surfaces), 0, how))}}));
    const auto built = b.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).message;
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(lowered.plan) << lowered.error;
    regions::Producers producers;
    const auto view = std::make_shared<const view3d::FrameData>(desc, *settings, resources, store);
    producers.view = view;
    producers.rays = std::make_shared<const rays::FrameData>(things.all(), view->residents(), [&](U draw) { return rays::FrameData::Mesh{view->mesh(draw), view->mesh(draw).place}; });
    const regions::FrameContext data(desc, *settings, resources, producers);
    InstanceContext ctx;
    ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get();
    ctx.registry = registry, ctx.preset = &*preset, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = &d, ctx.frame = data.context();
    for (U attempt = 1;; ++attempt) {
      ASSERT_LT(attempt, 9u);
      LocalResolver resolver(d, d.derivedBudget());
      ctx.resolver = &resolver;
      Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << made.error;
      out = {};
      bool again = false;
      ASSERT_NO_FATAL_FAILURE(sky::test::run(d, *made.instance, ctx, capacities, out.bytes, again));
      if (!again) break;
    }
    out.across = (width + how.cell - 1) / how.cell, out.down = (height + how.cell - 1) / how.cell;
    const std::size_t places = view3d::arrived_places(width, height, how.cell);
    ASSERT_GE(out.bytes.size(), places * view3d::kArrivedBytes);
    out.bytes.resize(places * view3d::kArrivedBytes);
    for (std::size_t k = 0; k < places; ++k) {
      std::array<U, 12> w;
      std::memcpy(w.data(), out.bytes.data() + k * sizeof w, sizeof w);
      out.of.push_back({w[3] >> 25, radiance(w[0]), radiance(w[1]), sky::test::of_half(std::uint16_t(w[2])), sky::test::of_half(std::uint16_t(w[2] >> 16))});
    }
  }
};
// The mean over the places, and how far the furthest is off it; of those alone that `take` takes.
struct Told {
  double matte[3]{}, gloss[3]{}, close = 0, off = 0;
  U places = 0;
};
Told told(const Places& p, const std::function<bool(U x, U y)>& take = {}) {
  Told o;
  const auto each = [&](const auto& f) {
    for (U y = 0; y < p.down; ++y)
      for (U x = 0; x < p.across; ++x)
        if (!take || take(x, y)) f(p.of[y * p.across + x]);
  };
  each([&](const Place& a) {
    if (!a.pixel) return;
    ++o.places, o.close += a.close;
    for (int c = 0; c < 3; ++c) o.matte[c] += a.matte[c], o.gloss[c] += a.gloss[c];
  });
  for (int c = 0; c < 3; ++c) o.matte[c] /= std::max(o.places, 1u), o.gloss[c] /= std::max(o.places, 1u);
  o.close /= std::max(o.places, 1u);
  each([&](const Place& a) { if (a.pixel) o.off = std::max(o.off, std::abs(a.matte[1] - o.matte[1])); });
  std::printf("  %u places: matte %.4f %.4f %.4f (one off by %.4f), gloss %.4f, close %.4f\n", o.places, o.matte[0], o.matte[1], o.matte[2], o.off, o.gloss[1], o.close);
  return o;
}

TEST(ArrivedLight, OfASkyOverAFloorAllAndOfALampNothing) {
  PLD_ARRIVED_OPEN(dev);
  std::printf("[arrived] device %s\n", tk::validationTag(*dev).c_str());
  World w(*dev);
  const V overhead{.6f, .3f, .9f}, horizon{.3f, .6f, .1f};
  for (const bool sun : {false, true})
    for (const U cell : {2u, 4u, 8u}) {
      Places got;
      ASSERT_NO_FATAL_FAILURE(w({{kFloor}, 10, 4, overhead, horizon, sun}, {cell, 32}, got));
      const Told t = told(got);
      EXPECT_EQ(t.places, got.across * got.down);
      for (const Place& a : got.of) {
        ASSERT_EQ((a.pixel - 1) % cell, cell / 2 - 1) << "the first of those nearest to the middle";
        ASSERT_EQ(a.close, 0) << "nothing is met";
        ASSERT_EQ(a.sharp, -1) << "it has no gloss";
      }
      for (int c = 0; c < 3; ++c) EXPECT_NEAR(t.matte[c], kExposure * (2 * overhead[c] + horizon[c]) / 3, 3e-3) << c;
      EXPECT_LT(t.off, .03);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// White things that glow alike and send half of all that comes back: every way brings the same, by however many turns it came.
TEST(ArrivedLight, InAClosedRoomThatGlowsEveryWayBringsTheSame) {
  PLD_ARRIVED_OPEN(dev);
  World w(*dev);
  Seen room{{}, 1.9f, 1};
  for (int k = 0; k < 6; ++k) {
    Box b{{0, 0, 1}, {1.8f, 1.8f, 1.8f}, .5f, .3f};
    b.half[k / 2] = .2f, b.at[k / 2] += (k % 2 ? 1 : -1) * 1.2f;
    room.boxes.push_back(b);
  }
  room.boxes.push_back({{0, 0, .01f}, {.1f, .1f, .02f}, 1, 0, 1, .8f, 1});  // a plate of rough metal, which sends on what comes, all of it
  Places got;
  ASSERT_NO_FATAL_FAILURE(w(room, {4, 64}, got));
  const auto plate = [&](U x, U y) { return std::abs((x + .5) * 4 - 160) < 16 && std::abs((y + .5) * 4 - 90) < 16; };  // 180 pixels are a metre
  const Told all = told(got, [&](U x, U y) { return !plate(x, y); }), metal = told(got, plate);
  const double level = kExposure * .3 / .5;
  EXPECT_NEAR(all.matte[1], level, .01 * level);
  EXPECT_NEAR(metal.matte[1], level, .02 * level);
  EXPECT_NEAR(metal.gloss[1], level, .02 * level);
  EXPECT_GT(all.close, .5);
  EXPECT_LT(all.close, 2);
  U glossy = 0;
  for (U y = 0; y < got.down; ++y)
    for (U x = 0; x < got.across; ++x) glossy += plate(x, y) && got.of[y * got.across + x].sharp > 0;
  EXPECT_EQ(glossy, 64u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ArrivedLight, ASlabThatGlowsOverAFloorCountsByWhatIsSeenOfIt) {
  PLD_ARRIVED_OPEN(dev);
  World w(*dev);
  // Black, a metre up and two across; seen from just under it.
  const Seen seen{{kFloor, {{0, 0, 1.1f}, {1, 1, .1f}, 0, 1}}, .9f, .4f};
  Places got, again;
  ASSERT_NO_FATAL_FAILURE(w(seen, {4, 128}, got));
  ASSERT_NO_FATAL_FAILURE(w(seen, {4, 128}, again));
  EXPECT_EQ(got.bytes, again.bytes);
  const Told middle = told(got, [&](U x, U y) { return std::abs((x + .5) * 4 - 160) < 20 && std::abs((y + .5) * 4 - 90) < 20; });
  // Four squares of one by one, a metre over a corner each.
  const double one = 1 / std::sqrt(2.), share = 4 * 2 * one * std::atan(one) / (2 * std::numbers::pi);
  EXPECT_NEAR(middle.matte[1], kExposure * share, .015 * kExposure);
  // One over the distance along a way is its cosine over a metre.
  double close = 0;
  constexpr int kSide = 400;
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < kSide; ++x) {
      const double u = (x + .5) / kSide * 2 - 1, v = (y + .5) / kSide * 2 - 1, r2 = 1 + u * u + v * v;
      close += 4. / (kSide * kSide) / (std::numbers::pi * r2 * r2 * std::sqrt(r2));
    }
  EXPECT_NEAR(middle.close, close, .02);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::traced::test
