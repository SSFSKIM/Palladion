// The shadows of clouds (engine.clouds.shade, engine.lamp_shares.clouds, engine.many_lamps.clouds) on a GPU, against lines through the clouds themselves.
#include <cstdlib>
#include <fstream>
#include <random>

#include "../../view3d/src/cloud_record.h"
#include "../../view3d/tests/smoke.h"
#include "palladion/render/view3d/cloud_shade.h"
#include "palladion/scene/clouds.h"
#include "palladion/scene/hashes.h"
#include "scenes.h"
#include "surfaces_here.h"

namespace palladion::render::shadows::test {
namespace {
namespace tk = gpu::testkit;
namespace clouds = view3d::clouds;

#define PLD_CLOUDS_OPEN(dev)                                                                         \
  gpu::DeviceOptions dev##Options = tk::options();                                                   \
  dev##Options.rays = true;                                                                          \
  PLD_GPU_OPEN(dev, dev##Options);                                                                   \
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on VulkanCore alone so far"; \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());                     \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;

struct Lamp {
  float at[3], half_u, u[3], half_v, v[3];
  U kind;
};
struct Look {
  view3d::SurfaceCamera camera;
  float one[2];
  U clouds, lamps, exact, many, names, pad;
  Lamp lamp[3];
};
static_assert(sizeof(Look) == 96 + 3 * 48);
struct Push {
  A look, seen;
  U row, had;
  A shares[2], tables[2], k, s, form, mood, noise, linear;
  U alone_room[2];
};
static_assert(sizeof(Push) == check::push::check_clouds::gCheckClouds::size);
constexpr char kCheckClouds[] = "check.clouds";

// Which lamps the check looks at: three at most.
std::vector<U> asked(const scene::Scene3& s) {
  std::vector<U> out = view3d::many_lamps(s) ? view3d::casting_lamps(s) : view3d::share_nodes(s).at(0);
  out.resize(std::min<std::size_t>(out.size(), 3));
  return out;
}
const view3d::FrameData& view_of(const void* frame) { return *regions::FrameContext::from(frame).producers.view; }

void register_check_clouds(Registry& r, std::shared_ptr<const Ask> ask) {
  std::string why;
  NodeKind k;
  k.id = kCheckClouds, k.stage = Stage::Frame, k.conversion = Conversion::Ingest;
  PortDecl surfaces, shares, shapes, noise;  // `shares`: what the clouds left, and what there was before them where anything else casts
  surfaces.name = "surfaces", shares.name = "shares", shares.list = true, shapes.name = "shapes", noise.name = "noise";
  k.inputs = {surfaces, shares, shapes, noise};
  ParamDecl nonce;
  nonce.name = "nonce", nonce.type = ParamType::U32;
  k.params = {nonce};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Implementation i;
  i.kind = kCheckClouds, i.id = "check", i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {"check.seen", "", {{view3d::kSurfacesForm}, {kLampSharesForm, view3d::kManySharesForm}, {view3d::kCloudShapesForm, view3d::kCloudsAllGasForm}, {view3d::kCloudNoiseForm}}};
  i.exec.modules = {check::check_clouds()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{check::check_clouds(), "csCheckClouds", "check.clouds", false, {{"kGas", true}}}};
  i.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) {
    using enum gpu::Access;
    constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
    Fragment f;
    f.cpu = true;
    f.slots = {{"look", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"seen"}};
    f.passes = {{"check.clouds", gpu::PassKind::Compute, 0, Axis::None,
                 {{SlotRef::own(0), Read, cs}, {SlotRef::own(1), Write, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesS), Read, cs},
                  {SlotRef::input(2), Read, cs}, {SlotRef::input(3), Read, cs}}, {}, {}},
                {"check.clouds.back", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(1), Read, copy}, {SlotRef::output(), Write, copy}}, {}, {}}};
    for (U e = 0; e < n[0].inputs[1].size(); ++e)
      for (const U part : {U(view3d::ManyLight), U(view3d::ManyTables)})
        if (part == view3d::ManyLight || n[0].inputs[1][e].form == view3d::kManySharesForm) f.passes[0].uses.push_back({SlotRef::input(1, std::int32_t(e), part), Read, cs});
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{A(c.width) * c.height * sizeof(Seen)}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {sizeof(Look) + sizeof(clouds::CloudRecord) * regions::FrameContext::from(c.frame).description->scene3->densities.size(), A(c.width) * c.height * sizeof(Seen)};
    return s;
  };
  i.exec.cpu = [ask](const CpuContext& c) {
    const auto& d = *regions::FrameContext::from(c.frame).description;
    const scene::Scene3& s = *d.scene3;
    const view3d::CloudAtlas atlas = view3d::cloud_atlas(s, regions::FrameContext::from(c.frame).producers.gases.get());
    Look l{};
    l.camera = view3d::surface_camera(d.view->steps[0], ask->width, ask->height);
    l.one[0] = 1.f / float(atlas.width), l.one[1] = 1.f / float(atlas.height), l.clouds = U(s.densities.size()), l.exact = ask->exact;
    l.many = view3d::many_lamps(s);
    for (const U k : asked(s)) {
      l.names |= k << 8 * l.lamps;
      const CastLamp a = cast_lamp(s.lamps[k], 0);
      Lamp& to = l.lamp[l.lamps++];
      for (int j = 0; j < 3; ++j) to.at[j] = a.kind ? a.at[j] : -a.away[j], to.u[j] = a.u[j], to.v[j] = a.v[j];
      to.half_u = a.half_u, to.half_v = a.half_v, to.kind = a.kind;
    }
    std::memcpy(c.stream[0].data(), &l, sizeof l);
    for (std::size_t k = 0; k < s.densities.size(); ++k) {
      const auto r = clouds::record_of(s.densities[k], atlas.grids[atlas.of[k]], view3d::air_inverse(d, s.densities[k], 0), {}, nullptr);
      std::memcpy(c.stream[0].data() + sizeof l + k * sizeof r, &r, sizeof r);
    }
  };
  i.exec.record = [ask](RecordContext& c) {
    if (c.template_index) return void(c.list.copy(c.pass, 0, 0, c.sizes.slots[1]));
    auto* e = c.open();
    if (!e) return;
    Push p{};
    p.look = e->address(c.uses[0][0]), p.seen = e->address(c.uses[1][0]), p.k = e->handle(c.uses[2][0]), p.s = e->handle(c.uses[3][0]);
    const bool many = view3d::many_lamps(*regions::FrameContext::from(c.frame).description->scene3);
    p.had = c.nodes[0]->inputs.at(1).size() > 1;
    p.tables[0] = p.tables[1] = p.look;  // where there are none; no null pointer may be pushed
    for (U k = 0; k <= p.had; ++k) {
      p.shares[k] = e->handle(c.uses[6 + k * (many ? 2 : 1)][0]);
      if (!many) continue;
      p.tables[k] = e->address(c.uses[7 + 2 * k][0]);
      const A bytes = c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + 7 + 2 * k].slot].bytes;
      p.alone_room[k] = U((bytes - view3d::ManyPlaces::of(c.width, c.height).alone) / view3d::kManyAloneBytes);
    }
    p.form = e->handle(c.uses[4][0]), p.mood = e->handle(c.uses[4].size() > 1 ? c.uses[4][1] : c.uses[5][0]), p.noise = e->handle(c.uses[5][0]), p.linear = view_of(c.frame).smooth();
    for (; p.row < c.height; p.row += 8) e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, 1);
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kCheckClouds, gpu::DeviceClass::VulkanCore, {"check"}, &why)) << why;
}

struct Puff {
  scene::Cloud cloud;
  float amount = .3f, shown = 1;
  std::array<double, 3> at{};
  double turn = 0;
  std::array<double, 3> scale{1, 1, 1};
  scene::Vec3 colour{1, 1, 1};
};
struct Shot {
  std::vector<Box> boxes;
  std::vector<Puff> puffs;
  std::vector<scene::Lamp> lamps;
  float tall = 0;  // seen from straight above, so many metres high; 0: from `eye`, a little down
  std::array<float, 3> eye{};
  bool solids = false;  // whether the boxes cast, too
};
Puff puff(double size, std::array<double, 3> at) {
  Puff p;
  const float s = float(size);
  p.cloud.balls = {{{0, 0, .1f * s}, s}, {{-1.15f * s, .1f * s, -.1f * s}, .75f * s}, {{1.1f * s, -.1f * s, -.05f * s}, .8f * s}, {{.35f * s, -.3f * s, .75f * s}, .7f * s}};
  p.cloud.billow = .25f * s, p.cloud.floor = -.55f * s, p.amount = 12.f / s, p.at = at;
  return p;
}
std::shared_ptr<const scene::FrameDescription> describe(const Shot& s) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  scene::CameraStep c;
  if (s.tall > 0) {
    c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -1000, 1};
    c.projection = schema::Projection::Orthographic, c.ortho_height = s.tall, c.near = 1, c.far = 2000;
  } else {  // along +y, a tenth down
    const float q = .1f, w = std::sqrt(1 - q * q);
    c.view_from_world = {1, 0, 0, 0, 0, -q * -1, -w, 0, 0, w, q, 0, -s.eye[0], -(q * s.eye[1] + w * s.eye[2]), w * s.eye[1] - q * s.eye[2], 1};
    c.projection = schema::Projection::Perspective, c.vertical_fov = .7f, c.near = .5f, c.far = 20000;
  }
  v.steps = {c};
  b.view(v);
  for (const auto& l : s.lamps) b.lamp(l);
  for (const Box& x : s.boxes) b.draw3(box(x));
  for (const Puff& p : s.puffs) {
    scene::Density d;
    d.kind = scene::Density::Kind::Cloud, d.covers = true, d.lit = true, d.color = p.colour, d.amount = p.amount, d.shape = {2, p.shown};
    scene::Pose at;
    const float q = float(std::cos(p.turn)), n = float(std::sin(p.turn));
    at.turn = {float(p.scale[0]) * q, float(p.scale[0]) * n, 0, 0, -float(p.scale[1]) * n, float(p.scale[1]) * q, 0, 0, 0, 0, float(p.scale[2]), 0, 0, 0, 0, 1};
    at.at = p.at, d.pose = {at};
    auto shape = std::make_shared<scene::Cloud>(p.cloud);
    shape->hash = scene::cloud_hash(*shape), d.cloud = std::move(shape);
    b.density(d);
  }
  return b.finish();
}
// `solids`: whether what else casts does.
void shaded(World& w, const std::shared_ptr<const scene::FrameDescription>& d, bool solids) {
  w.seen.clear(), w.times.clear(), w.reports.clear();
  GraphBuilder b(*w.registry);
  const NodeRef surfaces = b.add(view3d::kSurfaces, {Value::of(d->view->hash), Value::of(d->scene3->hash), Value::u32(0)}, {formula_surfaces(b, *d->scene3)});
  std::vector<std::shared_ptr<const rays::Casters>> casters;
  std::vector<NodeRef> before;
  if (solids) {
    rays::Casters::Choice choice;
    choice.bytes = [](const ir::Hash& mesh) { return resources()(mesh).size(); };
    const auto found = scenes_of(d, 1, choice);
    std::vector<CastScenes> scenes;
    for (const auto& s : found) {
      scenes.push_back(add_scenes(b, s));
      for (const auto& c : s.all())
        if (std::ranges::find(casters, c) == casters.end()) casters.push_back(c);
    }
    before = add_shares(b, *d, surfaces, scenes, 0, false);
  }
  ASSERT_TRUE(clouds_cast(*d));
  const auto gases = w.gases(*d);
  const auto shares = add_clouds(b, *d, surfaces, before, 0, gases.get());
  ASSERT_EQ(shares.size(), view3d::many_lamps(*d->scene3) ? 1 : view3d::share_nodes(*d->scene3).size());
  std::vector<Input> told{Input::of(shares[0])};
  if (solids) told.push_back(Input::of(before[0]));
  const auto shapes = view3d::add_cloud_shapes(b, *d->scene3, view3d::cloud_atlas(*d->scene3, gases.get()));
  b.picture(b.add(kCheckClouds, {Value::u32(0)}, {{Input::of(surfaces)}, told, {shapes[0]}, {shapes[1]}}));
  w.drawn(b, d, resources(), formulas(d), casters);
}
const Box kLand{{0, 0, -5}, {20000, 20000, 5}};

// A cloud's shadow is what lines through the cloud to the lamp say: small and sharp or far below and soft, of a sun, of a wide
// one and of a panel, on the land, on what stands in the cloud and on what is before it, for one cloud and for several; and where solids cast
// too, that much of what they leave.
TEST(CloudShadowsGpu, AShadowIsWhatTheCloudLetsBy) {
  PLD_CLOUDS_OPEN(dev);
  if (tk::executor() != "vulkan") GTEST_SKIP() << "lines through clouds outlast the watchdog of " << tk::executor();
  World w(*dev);
  w.ask->width = 480, w.ask->height = 270, w.ask->exact = 48;
  w.more = [&](Registry& r) {
    view3d::ensure_bodies_form(r);
    view3d::register_bodies(r);
    ASSERT_NO_FATAL_FAILURE(register_check_clouds(r, w.ask));
  };
  ASSERT_NO_FATAL_FAILURE(w.open());
  std::map<std::string, Shot> shots;
  const auto real = [](scene::Vec3 to, float angle = .0093f) {
    const float n = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    return sun({to[0] / n, to[1] / n, to[2] / n}, angle);
  };
  shots["low"] = {{kLand}, {puff(20, {0, 0, 40})}, {real({.5f, .2f, 1})}, 140};
  shots["high"] = {{kLand}, {puff(20, {300, 120, 600})}, {real({.5f, .2f, 1})}, 200};
  shots["wide sun"] = {{kLand}, {puff(20, {0, 0, 80})}, {real({.3f, .1f, 1}, .15f)}, 200};
  shots["two suns"] = {{kLand}, {puff(20, {0, 0, 50})}, {real({.8f, .2f, 1}), real({-.8f, .1f, 1}, .03f)}, 200};
  shots["panel"] = {{kLand}, {puff(1, {0, 0, 4})}, {panel(12, 1.5f, 1)}, 14};
  shots["thin"] = {{kLand}, {puff(20, {0, 0, 40})}, {real({.5f, .2f, 1})}, 140};
  shots["thin"].puffs[0].amount = .03f;
  shots["towers"] = {{kLand, {{0, 0, 20}, {4, 4, 20}}, {{-24, 3, 30}, {3, 3, 30}}, {{30, -8, 50}, {4, 4, 50}}}, {puff(20, {0, 0, 40})}, {real({.5f, .2f, 1})}, 140};
  shots["turned"] = {{kLand}, {puff(20, {0, 0, 40})}, {real({.5f, .2f, 1})}, 140};
  shots["turned"].puffs[0].turn = .6, shots["turned"].puffs[0].scale = {1.4, .8, .9}, shots["turned"].puffs[0].shown = 1;
  shots["horizon"] = {{kLand}, {puff(200, {-300, 1500, 700}), puff(150, {500, 2600, 800}), puff(260, {-900, 5000, 900}), puff(200, {1200, 7000, 900})}, {real({.4f, .5f, .8f})}, 0, {0, 0, 120}};
  const std::vector<Box> town{kLand, {{0, 0, 20}, {4, 4, 20}}, {{-24, 3, 30}, {3, 3, 30}}, {{30, -8, 50}, {4, 4, 50}}};
  shots["town"] = {town, {puff(20, {0, 0, 40})}, {real({.5f, .2f, 1}), real({-.4f, .5f, 1}, .03f)}, 140, {}, true};
  // Lamps of a kind that one product holds: with nothing else in their way, and with it.
  const std::vector<Box> room{kLand, {{-3, 1, 1}, {.5f, .5f, 1}}, {{2, -2, .6f}, {.6f, .6f, .6f}}};
  shots["ball"] = {{kLand}, {puff(1, {0, 0, 4})}, {ball({1, 0, 12}, .4f)}, 14};
  shots["balls and a sun"] = {room, {puff(1, {0, 0, 4})}, {ball({4, 0, 12}, .4f), real({-.3f, .4f, 1}), ball({-5, 2, 9}, .2f)}, 14, {}, true};
  // One too weak beside the other for its edges to show, behind a field of posts: the tiles know it by their blocks of 4 x 4 pixels.
  std::vector<Box> posts{kLand};
  for (int k = 0; k < 144; ++k) posts.push_back({{float(k % 16) * 1.5f - 11, float(k / 16) * 1.5f - 6, .5f}, {.2f, .2f, .5f}});
  shots["a weak ball"] = {posts, {puff(1, {0, 0, 4})}, {ball({3, 0, 12}, .4f), real({-.3f, .4f, 1})}, 14, {}, true};
  shots["a weak ball"].lamps[0].value.values[0].strength = 12;
  // One cloud at three places and in three sizes, each as thick for it, has one picture of a sun; and one that is turned has its own.
  shots["alike"] = {{kLand}, {puff(20, {-50, 10, 40}), puff(20, {40, -20, 60}), puff(20, {10, 30, 90}), puff(20, {-10, -30, 30})}, {real({.3f, .2f, 1})}, 160};
  for (int k = 1; k < 4; ++k) {
    const double size[]{1, .6, 1.3, 1};
    shots["alike"].puffs[k].scale = {size[k], size[k], size[k]}, shots["alike"].puffs[k].amount /= float(size[k]);
  }
  shots["alike"].puffs[3].turn = .8;
  // A sky of them, more than there were pictures for: the ground is told of all.
  Shot& sky = shots["a sky"] = {{kLand}, {}, {real({.4f, .1f, 1}), real({-.5f, .3f, 1}, .02f)}, 1000};
  std::mt19937 lot(7);
  const auto any = [&](double low, double high) { return std::uniform_real_distribution<>(low, high)(lot); };
  for (int k = 0; k < 700; ++k) {
    Puff p = puff(20, {any(-900, 900), any(-520, 520), any(60, 160)});
    const double size = .4 + .8 * std::pow(any(0, 1), 3);
    p.scale = {size, size, size}, p.amount /= float(size), p.turn = k % 5;
    sky.puffs.push_back(p);
  }
  // Smoke, halfway between two of its samples, by itself and beside a cloud.
  const auto blobs = std::make_shared<view3d::smokes::Smokes>();
  scene::Cloud::Gas gas;
  gas.was = blobs->add(view3d::smokes::smoke({-.3, 0, 3}, {3, 0, .5})), gas.is = blobs->add(view3d::smokes::smoke({.3, 0, 3.1}, {3, 0, .5}));
  gas.step = .2f, gas.opens = gas.closes = .1f, gas.cell = .05f, gas.most = float(view3d::smokes::kSmoke);
  w.blobs = blobs;
  Puff smoke;
  smoke.cloud = scene::gas_of(gas, {{-2, -2, 1}, {2, 2, 5}}, {{-2, -2, 1}, {2, 2, 5}}), smoke.amount = 2 * gas.most;
  shots["smoke"] = {{kLand}, {smoke}, {real({.5f, .2f, 1})}, 8};
  shots["smoke by a ball"] = {{kLand}, {smoke}, {ball({1, 0, 9}, .3f)}, 10};
  shots["smoke and a cloud"] = {{kLand}, {smoke, puff(1, {2.5, .5, 4})}, {real({.3f, .2f, 1}, .03f)}, 14};
  const char* out = std::getenv("PLD_CLOUD_SHADOWS");  // where pictures of them go
  for (const auto& [name, shot] : shots) {
    const auto d = describe(shot);
    if (name == "alike" || name == "a sky") {
      const auto all = view3d::cloud_shades(*d, 0);
      EXPECT_EQ(all->casts.size(), shot.puffs.size() * shot.lamps.size()) << name;
      EXPECT_EQ(all->maps.size(), name == "alike" ? 2 : 10) << name;
    }
    w.ask->exact = name == "a sky" ? 12 : 48;
    ASSERT_NO_FATAL_FAILURE(shaded(w, d, shot.solids)) << name;
    ASSERT_EQ(w.seen.size(), std::size_t(w.ask->width) * w.ask->height);
    const std::size_t lamps = shot.lamps.size();
    double mean = 0, worst = 0, in = 0;
    std::vector<double> off;
    for (const Seen& s : w.seen)
      if (s.picture[3] > 0)
        for (std::size_t j = 0; j < lamps; ++j) {
          const double e = std::abs(double(s.arrives[j]) - s.arrived[j] * s.exact[j]);  // `exact`: what there was before the clouds
          mean += e, worst = std::max(worst, e), in += s.arrived[j] < .98, off.push_back(e);
        }
    std::ranges::sort(off);
    std::printf("[clouds' shadows] %-15s %.4f off on the mean, 99 in 100 %.4f, %.3f at most; %.0f pixels in shade\n", name.c_str(), mean / double(off.size()), off[off.size() * 99 / 100], worst, in);
    EXPECT_GT(in, 2000) << name;
    EXPECT_LT(mean / double(off.size()), .01) << name;
    // Where shade lies on a sixth of the picture and on a third of it, and not on a fifteenth, more of it is edges.
    EXPECT_LT(off[off.size() * 99 / 100], name == "alike" || name == "a sky" ? .13 : .08) << name;
    if (name == "alike") {  // a picture for each, since each is turned by a hair: the same shade
      const auto shared = w.seen;
      Shot apart = shot;
      for (std::size_t k = 0; k < apart.puffs.size(); ++k) apart.puffs[k].turn += .0004 * double(k);
      const auto each = describe(apart);
      EXPECT_EQ(view3d::cloud_shades(*each, 0)->maps.size(), apart.puffs.size());
      ASSERT_NO_FATAL_FAILURE(shaded(w, each, false));
      double sum = 0, most = 0;
      for (std::size_t k = 0; k < shared.size(); ++k) {
        const double e = std::abs(double(w.seen[k].arrives[0]) - shared[k].arrives[0]);
        sum += e, most = std::max(most, e);
      }
      std::printf("[clouds' shadows] with a picture for each   %.5f apart on the mean, %.3f at most\n", sum / double(shared.size()), most);
      EXPECT_LT(sum / double(shared.size()), .0005);
      EXPECT_LT(most, .06);
    }
    if (out) {
      std::ofstream file(std::string(out) + "/" + name + ".pgm", std::ios::binary);
      file << "P5\n" << w.ask->width << " " << w.ask->height * 3 << "\n255\n";
      for (int part = 0; part < 3; ++part)
        for (const Seen& s : w.seen) {
          const double v = part == 0 ? s.arrives[0] : part == 1 ? s.arrived[0] * s.exact[0] : .5 + 2 * (s.arrives[0] - s.arrived[0] * s.exact[0]);
          file.put(char(std::clamp(v, 0., 1.) * 255));
        }
    }
  }
}
}  // namespace
}  // namespace palladion::render::shadows::test
