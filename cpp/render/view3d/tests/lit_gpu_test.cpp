// engine.lit3d on a GPU: with all light arriving, against engine.view3d's picture of the same frame; and with shares that
// the test knows, against the sum of the lamps' own light times them.
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <numbers>

#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/layers.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/scene/hashes.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"
#include "films.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
constexpr char kShares[] = "check.shares", kRead[] = "check.read_view", kReadWide[] = "check.read_wide_view", kWords[] = "check.view_words";
constexpr U kPattern = 0, kNone = 15, kLamp = 16;  // csShares'

struct Pixel {
  float samples[4][8], surface[4], count, tile;  // the last the brightest light that its tile says it has
};
static_assert(sizeof(Pixel) == 38 * 4);
struct SharesPush {
  A rest;
  U size[2], room, which;
  A light;
};
static_assert(sizeof(SharesPush) == check::push::control::gShares::size);
struct ViewPush {
  A words, store, rest;
  U size[2];
  A k, s, more, ow, light, edge;
};
static_assert(sizeof(ViewPush) == check::push::control::gView::size);

void register_ends(Registry& r) {
  using enum gpu::Access;
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  std::string why;
  {
    NodeKind k;
    k.id = kShares;
    k.stage = Stage::Data;
    PortDecl in;
    in.name = "surfaces";
    k.inputs = {in};
    ParamDecl which;
    which.name = "which", which.type = ParamType::U32;
    k.params = {which};
    k.output = as_port(0);
    ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
    Implementation i;
    i.kind = kShares, i.id = "shares";
    i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
    i.forms = {kLampSharesForm, "", {{kSurfacesForm, kDrawnForm}}};
    i.exec.modules = {check::control()};
    i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csShares", "check.shares"},
                        gpu::ComputePipelineDesc{i.exec.modules[0], "csSharesRest", "check.shares.rest"}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
      Fragment f;
      PassTemplate p;
      p.name = "shares", p.cost = loop::test::fixture_cost(pc);
      p.cost->dispatches = 2;
      p.uses = {{SlotRef::output(Port::Main, LampSharesLight), Write, cs}, {SlotRef::output(Port::Main, LampSharesRest), Write, cs},
                {SlotRef::input(0, 0, SurfacesK), Read, cs}};
      f.passes = {p};
      return f;
    };
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, A(c.width) * c.height * 12}}; };
    i.exec.record = [](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      const U room = c.width * c.height * 3;
      const SharesPush push{e->address(c.uses[1][0]), {c.width, c.height}, room, c.nodes[0]->params[0].u, e->handle(c.uses[0][0])};
      e->dispatch(c.pipelines[0], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
      e->dispatch(c.pipelines[1], &push, sizeof push, (room + 63) / 64);
      e->end();
    };
    ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
    for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer(kShares, cls, {"shares"}, &why)) << why;
  }
  NodeKind k;
  k.id = kRead;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Composite;
  PortDecl seen;
  seen.name = "surfaces";
  k.inputs = {r.kind("engine.composite")->inputs.at(0), seen};
  k.inputs[0].list = false, k.inputs[0].optional = false;
  k.output = [](const TypeArgs& a) { return ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, a.first(0)->raster}; };
  NodeKind wide = k;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  wide.id = kReadWide, wide.conversion = Conversion::Ingest, wide.inputs[0] = seen, wide.inputs[0].name = "light";
  ASSERT_TRUE(r.add_kind(std::move(wide), &why)) << why;
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4, words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {words}, ""}, &why)) << why;
  Implementation i;
  i.id = "read";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {kWords, "", {{kStoredView}, {kSurfacesForm, kDrawnForm}}};
  i.exec.modules = {check::control()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csView", "check.view"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.slots = {{"words"}};
    PassTemplate p, q;
    p.name = "read", p.cost = loop::test::fixture_cost(pc);
    p.uses = {{SlotRef::own(0), Write, cs}};
    for (const U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(1, 0, component), Read, cs});
    for (U component = 0; component < 4; ++component) p.uses.push_back({SlotRef::input(0, 0, component), Read, cs});
    q.name = "back", q.kind = gpu::PassKind::Copy;
    q.uses = {{SlotRef::own(0), Read, copy}, {SlotRef::output(), Write, copy}};
    f.passes = {p, q};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{A(c.width) * c.height * sizeof(Pixel)}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {A(c.width) * c.height * sizeof(Pixel)};
    return s;
  };
  i.exec.record = [](RecordContext& c) {
    if (c.template_index) {
      c.list.copy(c.pass, 0, 0, c.sizes.slots[0]);
      return;
    }
    auto* e = c.open();
    if (!e) return;
    const auto h = [&](U use) { return e->handle(c.uses[use][0]); };
    const ViewPush push{e->address(c.uses[0][0]), e->address(c.uses[8][0]), e->address(c.uses[4][0]), {c.width, c.height}, h(1), h(2), h(3), h(5), h(6), h(7)};
    e->dispatch(c.pipelines[0], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  for (const char* kind : {kRead, kReadWide}) {
    i.kind = kind;
    ASSERT_TRUE(r.add_implementation(i, &why)) << why;
    for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer(kind, cls, {"read"}, &why)) << why;
  }
}

struct Case {
  U width = 128, height = 72;
  A dispatch_ns = 0;
  bool lit = true;
  std::optional<U> shares;  // csShares' `which`
  U margin = 0;             // with one: kWideLit
  U step = 0, light = 0;
  bool drawn = false;  // its surfaces give their raster
};

// No sample shows more than its tile says there is (palladion/tile_light.slang), and that is not much more than its brightest does: a rim's
// pixel says the mean of what each of its surfaces can show, which is a little over what their mean can. But `once` is false where a
// pixel is stored again under what lies over it.
double look_most(double r, double g, double b) {  // palladion/look_most.slang's lookMost
  const double m = std::max({r + .8 * (r - .8 * g - .2 * b), g + .4 * (g - .5 * r - .5 * b), b + .8 * (b - .5 * r - .5 * g)});
  return m * (1 + .51 / (1 + 2.6 * m * m));
}
void its_tiles_are_true(const std::vector<Pixel>& all, U across, bool once) {
  std::map<U, std::pair<double, double>> tiles;  // what it says, and what there is
  for (U i = 0; i < all.size(); ++i) {
    auto& [says, is] = tiles[i / across / kLightTile * ((across + kLightTile - 1) / kLightTile) + i % across / kLightTile];
    says = all[i].tile;
    for (const auto& s : all[i].samples) is = std::max(is, std::max({s[0], s[1], s[2]}) + look_most(s[4], s[5], s[6]));
  }
  U lit = 0;
  for (const auto& [at, tile] : tiles) {
    lit += tile.second > 0;
    ASSERT_GE(std::max(tile.first, .5), tile.second * (1 - 1e-6)) << "tile " << at;
    if (once) ASSERT_LE(tile.first, tile.second * 1.1) << "tile " << at;
  }
  ASSERT_GT(lit, 0u);
}

struct Reader {
  gpu::Device& d;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pl;
  TestStore store;
  std::multiset<std::string> ran, passes;  // the last frame's implementations; and its passes, by their templates' names
  explicit Reader(gpu::Device& device, bool layers = false) : d(device), store(device) {
    Registry r;
    register_today_kinds(r);
    exprnodes::register_kind(r);
    exprnodes::register_tape(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_view3d(r);
    register_surfaces_kind(r);
    register_surfaces(r);
    register_lit_kind(r);
    register_lit(r);
    register_ends(r);
    if (layers) light_layers(r);
    std::string why;
    reg = r.freeze(&why);
    EXPECT_TRUE(reg) << why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
  }
  void operator()(const std::shared_ptr<const scene::FrameDescription>& desc, const Meshes& meshes, const Case& ask, std::vector<Pixel>& out) {
    Frame f;
    std::shared_ptr<const schema::PresetSettingsT> settings;
    ASSERT_NO_FATAL_FAILURE(preset_of(d, *reg, {.width = ask.width, .height = ask.height, .steps = U(scene::scene3_steps(*desc)), .dispatch_ns = ask.dispatch_ns}, {}, f.preset, &settings));
    GraphBuilder b(*reg);
    const std::vector<Input> formulas = formula_surfaces(b, *desc->scene3);
    std::vector<Input> shares;
    Params view{Value::of(desc->view->hash), Value::of(desc->scene3->hash), Value::u32(ask.step)};
    const U across = ask.width + 2 * ask.margin, down = ask.height + 2 * ask.margin;
    Params wide = view;
    if (ask.margin) wide.push_back(Value::u32(across)), wide.push_back(Value::u32(down)), view.push_back(Value::u32(ask.light));
    const auto found = ask.margin ? b.add(kWideSurfaces, wide, {formulas, {}}) : b.add(ask.drawn ? kDrawnSurfaces : kSurfaces, wide, {formulas});
    if (ask.shares) shares.push_back(Input::of(b.add(kShares, {Value::u32(*ask.shares)}, {{Input::of(found)}})));
    const auto drawn = ask.lit ? ask.margin ? b.add(kWideLit, view, {formulas, {Input::of(found)}, shares, {}, {}}) : b.add(kLit, view, {formulas, {Input::of(found)}, shares, {}, {}, {}, {}}) : b.add("engine.view3d", view, {formulas});
    b.picture(b.add(ask.margin ? kReadWide : kRead, {}, {{Input::of(drawn)}, {Input::of(found)}}));
    f.built = b.build();
    ASSERT_TRUE(f.built.graph) << f.built.errors.at(0).message;
    f.canon = canonical(*f.built.graph);
    f.lowered = lower(f.canon.shape, *f.preset, *reg);
    ASSERT_TRUE(f.lowered.plan) << f.lowered.error;
    const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
    regions::Producers producers;
    producers.view = std::make_shared<const FrameData>(desc, *settings, resources, store);
    producers.expressions = exprnodes::FrameData::make(*desc, exprnodes::Package::open(resources, exprnodes::surfaces_of({&desc, 1})));
    f.data = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
    for (U attempts = 1;; ++attempts) {
      ASSERT_LE(attempts, 4u) << "drawn again with what it asked for, and that was too small";
      f.resolver = std::make_unique<LocalResolver>(d, d.derivedBudget());
      f.resolver->policy = [](const ProductRequest&) { return Answer::Keep; };
      f.ctx = {};
      f.ctx.graph = &*f.built.graph, f.ctx.canonical = &f.canon, f.ctx.plan = f.lowered.plan.get();
      f.ctx.registry = reg, f.ctx.preset = &*f.preset, f.ctx.resolver = f.resolver.get(), f.ctx.capacities = &f.capacities;
      f.ctx.pipelines = pl, f.ctx.device = &d, f.ctx.frame = f.data->context();
      f.inst = instantiate(f.ctx);
      ASSERT_TRUE(f.inst.instance) << f.inst.error;
      std::vector<std::uint8_t> bytes;
      std::vector<std::pair<std::string, A>> demands;
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, bytes, nullptr, &demands));
      if (!demands.empty()) {
        const std::string view3d = view_implementation(d.deviceClass(), CountLinks::Granted), lit = lit_implementation(d.deviceClass()), surfaces = surfaces_implementation(d.deviceClass());
        for (const auto& [role, demand] : demands)
          for (const auto& [kind, id] : {std::pair<std::string, std::string>{kSurfaces, surfaces}, {kDrawnSurfaces, surfaces}, {kWideSurfaces, surfaces}, {kWideLit, "lit.surfaces.wide"}, {kLit, lit}, {kLit, lit + ".opaque"},
                                         {kLit, "lit.surfaces.air"}, {kLit, "lit.surfaces.opaque.air"}, {kWideLit, "lit.surfaces.wide.air"}, {"engine.view3d", view3d + ".air"}, {"engine.view3d", view3d + ".opaque.air"},
                                         {"engine.view3d", view3d}, {"engine.view3d", view3d + ".opaque"}})
            f.capacities.learn({kind, id, role, f.preset->key}, demand);
        continue;
      }
      ran = f.ran(), passes.clear();
      for (const Unit& u : f.inst.instance->units)
        for (const PassSite& s : u.passes)
          if (s.kind == PassSite::Kind::Work) passes.insert(f.inst.instance->works[s.work].fragment->passes[s.tmpl].name);
      ASSERT_EQ(bytes.size(), std::size_t(across) * down * sizeof(Pixel));
      out.resize(std::size_t(across) * down);
      std::memcpy(out.data(), bytes.data(), bytes.size());
      its_tiles_are_true(out, across, !passes.contains("tail"));
      return;
    }
  }
};

// What csShares gives the surface at a place of the light texture or of the list, of lamp `lamp`.
double share(U at, U lamp) { return double((at * (37 + 10 * lamp) + 101 * lamp) % 1024) / 1023; }

const std::array<std::tuple<const char*, Scene, Case>, 14> kCases{{{"opaque", {.back = true}, {}},
                                                                  {"hills", {.hills = true}, {.width = 250, .height = 141}},
                                                                  {"cut", {.hills = true, .camera = .3f}, {.dispatch_ns = 300'000}},
                                                                  {"formula", {.formula = true, .sampled = true}, {}},
                                                                  {"images", {.formula = true, .sampled = true, .images = true}, {}},
                                                                  {"margin, images", {.formula = true, .sampled = true, .images = true}, {.margin = 16}},
                                                                  {"glass", {.translucent = true, .hills = true}, {.width = 200, .height = 112}},
                                                                  {"margin", {.back = true, .fov = .5f}, {.margin = 48}},
                                                                  {"margin, hills, cut", {.hills = true, .camera = .3f}, {.width = 131, .height = 61, .dispatch_ns = 300'000, .margin = 21}},
                                                                  {"margin, formula", {.formula = true, .sampled = true}, {.margin = 16}},
                                                                  {"margin, glass left out, another step's light",
                                                                   {.translucent = true, .hills = true, .steps = 4, .lamp_goes = true}, {.margin = 32, .step = 1, .light = 3}},
                                                                  {"air", {.hills = true, .air = true}, {}},
                                                                  {"air, glass", {.translucent = true, .hills = true, .air = true}, {}},
                                                                  {"air, margin", {.back = true, .fov = .5f, .air = true}, {.margin = 48}}}};
// The frame without a margin whose engine.view3d shows what a case with one does.
std::pair<Scene, Case> whole(Scene s, Case c) {
  if (!c.margin) return {s, c};
  s.fov = 2 * std::atan(std::tan(s.fov / 2) * float(c.height + 2 * c.margin) / float(c.height));
  s.translucent = false, s.steps = 1, s.camera_step = c.step, s.lamp_step = c.light;
  c.width += 2 * c.margin, c.height += 2 * c.margin, c.margin = c.step = c.light = 0;
  return {s, c};
}

TEST(LitGpu, WithAllLightArrivingItIsTheViewWithoutShadow) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Reader read(*dev);
  for (const auto& [name, scene, ask] : kCases) {
    // engine.lit3d.wide is Vulkan's alone, and so is what lies in the air.
    if ((ask.margin || scene.air) && dev->deviceClass() != gpu::DeviceClass::VulkanCore) continue;
    SCOPED_TRACE(name);
    std::vector<Pixel> today, lit;
    const auto desc = describe(meshes, scene, ask.width, ask.height);
    auto [plain, large] = whole(scene, ask);
    large.lit = false;
    ASSERT_NO_FATAL_FAILURE(read(describe(meshes, plain, large.width, large.height), meshes, large, today));
    ASSERT_NO_FATAL_FAILURE(read(desc, meshes, ask, lit));
    EXPECT_EQ(read.ran.count((ask.margin ? "lit.surfaces.wide" : lit_implementation(dev->deviceClass()) + (scene.translucent ? "" : ".opaque")) + (scene.air ? ".air" : "")), 1u);
    ASSERT_EQ(lit.size(), today.size());
    const U across = ask.width + 2 * ask.margin;
    // Seen from its side a pixel spans several of an image's texels, and the least difference in its place tells.
    const U few = scene.images ? 8 : 0;
    // Where a lamp stands low over a surface, or behind it, its relief gets less of that than the view without shadow gives (lamps_of.slang's
    // overOwn): those are darker, and few.
    U compared = 0, wrong = 0, edges = 0, far = 0, low = 0;
    double most = 0;
    for (std::size_t i = 0; i < lit.size(); ++i) {
      const Pixel &a = today[i], &b = lit[i];
      // Whole pixels of one triangle: today's is shaded at the centre, which is their surface's point too. At an edge the
      // two take light at places up to a pixel apart, and of small triangles on one surface today's takes one each, some
      // of them past their own edge; there the two must be alike in most places.
      bool whole = b.count < 2;
      for (U j = 1; j < 4; ++j) whole &= b.surface[j] == b.surface[0] && std::ranges::equal(a.samples[j], a.samples[0]);
      for (U j = 0; j < 4; ++j) {
        double off = 0, size = 1e-3;
        for (U c = 0; c < 7; ++c) off = std::max(off, std::abs(double(a.samples[j][c]) - b.samples[j][c])), size = std::max(size, std::abs(double(a.samples[j][c])));
        if (whole) {
          bool darker = scene.images;
          for (U c = 0; c < 7; ++c) darker &= b.samples[j][c] <= a.samples[j][c] + .02 * size + .04;
          ++compared, most = std::max(most, off / size);
          if (darker && off > .02 * size + .04) {
            ++low;
            continue;
          }
          // A sun with a width sets over that width, so where it is about to, a hundredth of its light is left.
          if (off > .02 * size + .04 && ++wrong > few && wrong <= few + 6)
            ADD_FAILURE() << "pixel " << i % across << "," << i / across << " sample " << j << ": " << b.samples[j][0] << " " << b.samples[j][4] << " " << b.samples[j][5]
                          << " for " << a.samples[j][0] << " " << a.samples[j][4] << " " << a.samples[j][5];
        } else {
          ++edges, far += off > .25 * size;
        }
      }
    }
    std::printf("[lit] %s: %u samples compared, largest difference %.4f; %u darker under a low lamp; %u at edges, %u of them far off\n", name, compared, most, low, edges, far);
    EXPECT_LE(wrong, few);
    EXPECT_LE(low, 100u);  // 52 as it was written
    EXPECT_GT(compared, ask.width * ask.height);
    EXPECT_GT(edges, 1000u);
    EXPECT_LT(far, edges / 8);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where its surfaces give their raster, it draws the opaque things no second time and shows the same: in short lists and
// long ones, under films, and where nothing transparent is.
TEST(LitGpu, WhatItsSurfacesHaveDrawnIsNotDrawnAgain) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Reader read(*dev);
  for (const auto& [name, scene] : {std::pair<const char*, Scene>{"glass", {.translucent = true, .hills = true}}, {"through one another", {.hills = true, .glass = true}},
                                    {"a pile", {.hills = true, .pile = 40}}, {"nothing over it", {.hills = true}}}) {
    SCOPED_TRACE(name);
    Case ask{.width = 200, .height = 113, .shares = kLamp};  // which says the same wherever in the list a surface lies
    const auto desc = describe(meshes, scene, ask.width, ask.height);
    std::vector<Pixel> want, got;
    ASSERT_NO_FATAL_FAILURE(read(desc, meshes, ask, want));
    const bool lists = read.ran.contains(lit_implementation(dev->deviceClass()));
    EXPECT_EQ(lists, scene.translucent || scene.glass || scene.pile);
    EXPECT_EQ(read.passes.count("opaque"), 1u + lists);
    ask.drawn = true;
    ASSERT_NO_FATAL_FAILURE(read(desc, meshes, ask, got));
    EXPECT_EQ(read.passes.count("opaque"), 1u);
    U wrong = 0;
    for (std::size_t i = 0; i < got.size(); ++i) wrong += std::memcmp(got[i].samples, want[i].samples, sizeof got[i].samples) != 0;
    std::printf("[lit] %s: %u of %zu pixels differ\n", name, wrong, got.size());
    EXPECT_EQ(wrong, 0u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A small panel far off is the sun it stands in for: on what is opaque, and on what is transparent over it.
TEST(LitGpu, APanelFarOffIsASun) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Reader read(*dev);
  for (const auto& [name, scene, ask] : kCases) {
    // engine.lit3d.wide is Vulkan's alone, and so is what lies in the air.
    if ((ask.margin || scene.air) && dev->deviceClass() != gpu::DeviceClass::VulkanCore) continue;
    SCOPED_TRACE(name);
    const auto suns = describe(meshes, scene, ask.width, ask.height);
    const auto panels = panels_for(*suns);
    std::vector<Pixel> want, got;
    ASSERT_NO_FATAL_FAILURE(read(suns, meshes, ask, want));
    ASSERT_NO_FATAL_FAILURE(read(panels, meshes, ask, got));
    double light = 0, apart = 0;
    for (std::size_t i = 0; i < got.size(); ++i)
      for (U j = 0; j < 4; ++j)
        for (U c = 0; c < 7; ++c) light += want[i].samples[j][c], apart += std::abs(got[i].samples[j][c] - want[i].samples[j][c]);
    std::printf("[lit] %s: a panel for each sun, %.4f of the light off\n", name, apart / light);
    // Each kind of lamp fits the highlight in a way of its own (cpp/render/light holds both to the integral), and they part
    // where a hill sees it flat; a box that has none before the camera shows the rest of the light.
    EXPECT_LT(apart, (scene.hills || scene.formula || scene.translucent ? .1 : .02) * light);
    EXPECT_GT(light, 100.);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What is shaded of a ring given as a formula, and the images on it, are the formula's and not the triangles': coarse or fine,
// they say only where it is seen.
TEST(LitGpu, AFormulaIsShadedAsItIsAndNotAsItsTrianglesAre) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Reader read(*dev);
  for (const bool images : {false, true}) {
    const Case ask{.width = 800, .height = 450};
    std::vector<Pixel> want, got[2];
    const auto draw = [&](bool sampled, U finer, std::vector<Pixel>& out) {
      ASSERT_NO_FATAL_FAILURE(read(describe(meshes, {.empty = true, .formula = true, .sampled = sampled, .finer = finer, .images = images}, ask.width, ask.height), meshes, ask, out));
    };
    draw(true, 4, want), draw(true, 1, got[0]), draw(false, 1, got[1]);
    if (HasFatalFailure()) return;
    double apart[2]{}, light = 0;
    U compared = 0;
    for (std::size_t i = 0; i < want.size(); ++i) {
      bool whole = true;  // not where the triangles make another outline
      for (const auto* p : {&want[i], &got[0][i], &got[1][i]})
        for (U j = 0; j < 4; ++j) whole &= p->count == 1 && p->surface[j] > 0;
      if (!whole) continue;
      ++compared;
      for (U c = 0; c < 7; ++c) {
        light += want[i].samples[0][c];
        for (int k = 0; k < 2; ++k) apart[k] += std::abs(got[k][i].samples[0][c] - want[i].samples[0][c]);
      }
    }
    std::printf("[lit] a coarse ring%s: %u pixels, %.4f of the light off by its corners, %.4f moved onto it\n", images ? " with images" : "", compared, apart[0] / light, apart[1] / light);
    EXPECT_GT(compared, 20'000u);
    EXPECT_LT(apart[1], apart[0] / 2.5);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A sheet whose cells are ten times as wide as the picture is where its triangles are: its images lie on it to a small part of a
// pixel, as on the same sheet whose hits are not moved.
TEST(LitGpu, AFlatFormulasImagesStayWhereTheyAre) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Reader read(*dev);
  const Case ask{.width = 800, .height = 450};
  std::vector<Pixel> got[2];
  for (const bool sampled : {false, true})
    ASSERT_NO_FATAL_FAILURE(read(describe(meshes, {.empty = true, .formula = true, .sampled = sampled, .sheet = true, .images = true}, ask.width, ask.height), meshes, ask, got[sampled]));
  double most = 0, apart = 0;
  U compared = 0;
  for (std::size_t i = 0; i < got[0].size(); ++i) {
    if (got[0][i].count != 1 || got[1][i].count != 1) continue;
    ++compared;
    for (U c = 0; c < 7; ++c) most = std::max(most, double(got[1][i].samples[0][c])), apart = std::max(apart, double(std::abs(got[0][i].samples[0][c] - got[1][i].samples[0][c])));
  }
  std::printf("[lit] a sheet of three cells: %u pixels, %.6f of the light off at most\n", compared, apart / most);
  EXPECT_GT(compared, 300'000u);
  EXPECT_LT(apart, .05 * most);  // a surface's normal is told in 11 bits a side, and an image leans from it there; places in steps of an 8,192nd of a cell would leave .45
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where the second lamp lights only some of the draws, and in another picture only the others, the two add up to one that it
// lights whole and one that it doesn't light, at every sample, through whatever is seen there.
TEST(LitGpu, ALampLightsOnlyWhatItIsFor) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Reader read(*dev);
  for (const auto& [name, scene, ask] : kCases) {
    if (scene.air || (ask.margin && dev->deviceClass() != gpu::DeviceClass::VulkanCore)) continue;
    SCOPED_TRACE(name);
    const auto desc = describe(meshes, scene, ask.width, ask.height);
    const U things = desc->scene3->draw_count + U(desc->scene3->cards.size());
    // `which`: 1 the odd draws, 2 the even ones, 3 all.
    const auto unlit = [&](U which) {
      auto d = std::make_shared<scene::FrameDescription>(*desc);
      auto s = std::make_shared<scene::Scene3>(*desc->scene3);
      s->draw_lamps = {{1, 3}};
      for (U k = 0; k < things; ++k) s->lamps_of.push_back(which >> (k & 1 ? 0 : 1) & 1);
      s->hash = scene::scene3_hash(*s);
      d->scene3 = s;
      return std::shared_ptr<const scene::FrameDescription>(d);
    };
    std::vector<Pixel> all, none, some, others;
    ASSERT_NO_FATAL_FAILURE(read(desc, meshes, ask, all));
    ASSERT_NO_FATAL_FAILURE(read(unlit(3), meshes, ask, none));
    ASSERT_NO_FATAL_FAILURE(read(unlit(1), meshes, ask, some));
    ASSERT_NO_FATAL_FAILURE(read(unlit(2), meshes, ask, others));
    U wrong = 0, apart[2]{};
    for (std::size_t i = 0; i < all.size(); ++i)
      for (U j = 0; j < 4; ++j)
        for (U c = 0; c < 7; ++c) {
          const double whole = all[i].samples[j][c], dark = none[i].samples[j][c], a = some[i].samples[j][c], b = others[i].samples[j][c];
          apart[0] += std::abs(a - whole) > .02, apart[1] += std::abs(b - whole) > .02;
          if (std::abs(a + b - whole - dark) > 4e-3 * (std::abs(whole) + std::abs(dark)) + 1e-5 && ++wrong <= 6)
            ADD_FAILURE() << "pixel " << i % (ask.width + 2 * ask.margin) << "," << i / (ask.width + 2 * ask.margin) << " sample " << j << " part " << c << ": " << a << " + " << b << " for " << whole << " + " << dark;
        }
    std::printf("[lit] %s: %u and %u parts of samples without the second lamp's light, %u wrong\n", name, apart[0], apart[1], wrong);
    EXPECT_EQ(wrong, 0u);
    EXPECT_GT(apart[0], 40u);
    EXPECT_GT(apart[1], 40u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The picture is linear in what the second lamp, the sky and the fill give each of a surface's two parts: with both factors at
// once it is what each part has alone, added up.
TEST(LitGpu, APartOfALightIsTakenByItsOwnFactor) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Reader read(*dev);
  for (const auto& [name, scene, ask] : kCases) {
    if (scene.air || scene.steps > 1 || (ask.margin && dev->deviceClass() != gpu::DeviceClass::VulkanCore)) continue;
    for (const bool round : {false, true}) {
      SCOPED_TRACE(std::string(name) + (round ? ", from all round" : ", a lamp"));
      const auto desc = describe(meshes, scene, ask.width, ask.height);
      const auto with = [&](float matte, float mirrored) {
        auto d = std::make_shared<scene::FrameDescription>(*desc);
        auto s = std::make_shared<scene::Scene3>(*desc->scene3);
        if (round) {
          scene::SkyValue sky{{.3f, .5f, 1}, {.6f, .6f, .7f}, {.2f, .15f, .1f}};
          sky.mirrored = {sky.overhead, sky.horizon, sky.ground}, sky.apart = 1;
          for (auto* part : {&sky.overhead, &sky.horizon, &sky.ground}) for (float& v : *part) v *= matte;
          for (auto& part : sky.mirrored) for (float& v : part) v *= mirrored;
          s->sky.values = {sky};
          s->fill.values = {{{.2f * matte, .1f * matte, .1f * matte}, {.2f * mirrored, .1f * mirrored, .1f * mirrored}, 1}};
        } else {
          for (scene::LampValue& v : s->lamps[1].value.values) v.specular = mirrored, v.diffuse = matte;
        }
        s->hash = scene::scene3_hash(*s);
        d->scene3 = s;
        return std::shared_ptr<const scene::FrameDescription>(d);
      };
      std::vector<Pixel> dark, matte, glints, both;
      ASSERT_NO_FATAL_FAILURE(read(with(0, 0), meshes, ask, dark));
      ASSERT_NO_FATAL_FAILURE(read(with(1, 0), meshes, ask, matte));
      ASSERT_NO_FATAL_FAILURE(read(with(0, 1), meshes, ask, glints));
      ASSERT_NO_FATAL_FAILURE(read(with(.3f, 1.7f), meshes, ask, both));
      U wrong = 0, shown[2]{};
      for (std::size_t i = 0; i < both.size(); ++i)
        for (U j = 0; j < 4; ++j)
          for (U c = 0; c < 7; ++c) {
            const double none = dark[i].samples[j][c], a = matte[i].samples[j][c] - none, b = glints[i].samples[j][c] - none, got = both[i].samples[j][c];
            shown[0] += a > .02, shown[1] += b > .02;
            const double want = none + .3 * a + 1.7 * b;
            if (std::abs(got - want) > 6e-3 * (std::abs(none) + std::abs(a) + 2 * std::abs(b)) + 1e-5 && ++wrong <= 6)
              ADD_FAILURE() << "pixel " << i % (ask.width + 2 * ask.margin) << "," << i / (ask.width + 2 * ask.margin) << " sample " << j << " part " << c << ": " << got << " for " << want
                            << " (" << none << " + .3 of " << a << " + 1.7 of " << b << ")";
          }
      std::printf("[lit] %s, %s: %u parts of samples with matte light and %u with glints, %u wrong\n", name, round ? "from all round" : "a lamp", shown[0], shown[1], wrong);
      EXPECT_EQ(wrong, 0u);
      EXPECT_GT(shown[0], 100u);
      EXPECT_GT(shown[1], 20u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A thin sheet sends on what falls on its other side as a plain surface of that colour sends back what falls on it from
// before: under each kind of lamp, turned over about the sheet's plane, and under light from all round. What it keeps for the side
// that is lit is the rest. Its share and its colour as numbers or by images, its own colour or another, opaque and see-through.
TEST(LitGpu, ASheetSendsOnWhatFallsOnItsOtherSide) {
  PLD_GPU_OPEN(dev, tk::options());
  Reader read(*dev);
  Sheets s;
  const auto mesh = s.square({0, 0, 1}, true);
  const std::array<float, 3> own{.7f, .5f, .2f}, dyed{.9f, .3f, .6f};
  constexpr float kShare = .6f;
  const auto plain = [&](std::array<float, 3> c, float times, bool clear) {
    scene::Draw3 d = sheet(mesh);
    d.material = {{c[0] * times, c[1] * times, c[2] * times, clear ? .5f : 1.f}, 0, .7f, {}, 0};  // nothing of it mirrored: that has one side
    d.translucent = clear;
    return d;
  };
  const auto lit_by = [&](const scene::Draw3& d, int lamp, float side) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.background = {0, 0, 0}, v.frame_size = {12, 8};
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -4, 1}, schema::Projection::Orthographic, 1, 4, .1f, 100.f});
    b.view(v);
    if (lamp == 0) b.light({{.3f, .5f, side}, {1, .9f, .8f}, 3});
    if (lamp == 1 || lamp == 2) {
      scene::Lamp l;
      l.kind = lamp == 1 ? schema::LightKind::Ball : schema::LightKind::Rectangle, l.casts_shadows = false, l.angular_size = 0;
      scene::LampValue x;
      x.color = {1, .9f, .8f}, x.strength = 9;
      if (lamp == 1) x.at = {.6f, -.3f, 1.2f * side}, x.radius = .3f, x.angle = float(2 * std::numbers::pi);  // it shines to every side
      if (lamp == 2) l.width = 1.5f, l.height = .8f, x.place = {1, 0, 0, 0, 0, side, 0, 0, 0, 0, side, 0, .6f, -.3f, 1.2f * side, 1};  // its light goes towards the sheet
      l.value = scene::Within<scene::LampValue>::of({&x, 1});
      b.lamp(l);
    }
    if (lamp == 3) b.environment({.35f, .3f, .4f});
    b.draw3(d);
    return b.finish();
  };
  for (const bool clear : {false, true})
    for (const int lamp : {0, 1, 2, 3})
      for (const bool images : {false, true})
        for (const bool its_own : {true, false}) {
          SCOPED_TRACE(std::string(clear ? "see-through" : "opaque") + ", lamp " + std::to_string(lamp) + (images ? ", images" : "") + (its_own ? ", its own colour" : ", another"));
          scene::Draw3 d = plain(own, 1, clear);
          d.material.through = images ? 1 : kShare, d.material.through_own = its_own;
          std::array<float, 3> goes = dyed;
          if (images) {
            d.maps = {on(Kind::Translucency, s.plain(3, 4, 5, 153)), on(Kind::TranslucentColor, s.plain(243, 149, 203))};
            for (std::size_t c = 0; c < 3; ++c) goes[c] = float(std::pow((std::array{243, 149, 203}[c] / 255. + .055) / 1.055, 2.4));
          } else {
            d.material.through_color = dyed;
          }
          if (its_own) for (std::size_t c = 0; c < 3; ++c) goes[c] *= own[c];
          std::vector<Pixel> front, behind, back, on_through;
          const Case ask{.width = 96, .height = 64};
          ASSERT_NO_FATAL_FAILURE(read(lit_by(d, lamp, 1), s, ask, front));
          ASSERT_NO_FATAL_FAILURE(read(lit_by(d, lamp, -1), s, ask, behind));
          ASSERT_NO_FATAL_FAILURE(read(lit_by(plain(own, 1 - kShare, clear), lamp, 1), s, ask, back));
          ASSERT_NO_FATAL_FAILURE(read(lit_by(plain(goes, kShare, clear), lamp, 1), s, ask, on_through));
          U shown = 0, wrong = 0;
          for (std::size_t i = 0; i < front.size(); ++i)
            for (U j = 0; j < 4; ++j)
              for (U c = 0; c < 7; ++c) {
                const double kept = back[i].samples[j][c], sent = on_through[i].samples[j][c];
                const double a = front[i].samples[j][c], b = behind[i].samples[j][c];
                shown += sent > .01;
                // Light from all round comes to both sides at once.
                const double before = lamp == 3 ? kept + sent : kept, after = lamp == 3 ? kept + sent : sent;
                const bool light = c != 3;  // the opacity
                if (light && (std::abs(a - before) > 6e-3 * std::abs(before) + 1e-3 || std::abs(b - after) > 6e-3 * std::abs(after) + 1e-3) && ++wrong <= 4)
                  ADD_FAILURE() << "pixel " << i % ask.width << "," << i / ask.width << " part " << c << ": lit from before " << a << " for " << before << ", from behind " << b << " for " << after;
              }
          EXPECT_EQ(wrong, 0u);
          EXPECT_GT(shown, 1000u);
        }
  EXPECT_TRUE(tk::noErrors(*dev));
}

std::shared_ptr<const scene::FrameDescription> dressed(const Meshes& meshes, Scene scene, const Case& ask, std::function<void(scene::Draw3&)> change) {
  scene.dress = &change;
  return describe(meshes, scene, ask.width, ask.height);
}
double farthest(const std::vector<Pixel>& a, const std::vector<Pixel>& b, U* differ = nullptr, double by = .01) {
  double most = 0;
  for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
    for (U j = 0; j < 4; ++j)
      for (U c = 0; c < 7; ++c) {
        const double off = std::abs(double(a[i].samples[j][c]) - b[i].samples[j][c]) / (1 + std::abs(double(a[i].samples[j][c])));
        most = std::max(most, off);
        if (differ) *differ += off > by;
      }
  return a.size() == b.size() ? most : 999;
}

// A coat, a sheen and a gloss drawn out by nothing leave the picture that it is without them, in the kernels for them too.
TEST(LitGpu, LayersOfNothingChangeNothing) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Reader plain(*dev), read(*dev, true);
  for (const auto& [name, scene, ask] : kCases) {
    if (scene.steps > 1) continue;
    SCOPED_TRACE(name);
    const auto desc = describe(meshes, scene, ask.width, ask.height);
    std::vector<Pixel> without, none, coated;
    ASSERT_NO_FATAL_FAILURE(plain(desc, meshes, ask, without));
    ASSERT_NO_FATAL_FAILURE(read(dressed(meshes, scene, ask, [](scene::Draw3& d) { d.layers = std::make_shared<const scene::SurfaceLayers>(scene::SurfaceLayers{.sheen_roughness = .3f}); }), meshes, ask, none));
    U differ = 0;
    const double most = farthest(without, none, &differ);
    std::printf("[lit] %s: layers of nothing change %u parts by over a hundredth, at most %.5f\n", name, differ, most);
    EXPECT_LE(differ, 40u);  // the light from all round comes by another kernel, of whose surfaces a few edge pixels differ
    ASSERT_NO_FATAL_FAILURE(read(dressed(meshes, scene, ask, [](scene::Draw3& d) { d.layers = std::make_shared<const scene::SurfaceLayers>(scene::SurfaceLayers{.coat = 1, .coat_roughness = .1f, .sheen = {.5f, .2f, .2f}, .sheen_roughness = .3f}); }), meshes, ask, coated));
    differ = 0;
    farthest(without, coated, &differ);
    EXPECT_GT(differ, 300u) << "a coat and a sheen don't show";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Varnish: a coat that is painted on (SurfaceMark) is the one that a surface has by itself, and lies where it is painted alone.
TEST(LitGpu, ACoatLiesWhereItIsPainted) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Reader read(*dev, true);
  scene::Mark m;
  m.sheer = true, m.colors = m.metals = m.roughens = m.glows = false, m.coats = m.coat_roughens = true, m.coat = 1, m.coat_roughness = .1f;
  m.sides = schema::MarkSides::Both, m.near = -INFINITY, m.far = INFINITY, m.full = -1, m.none = -1.1f;  // from whichever side
  for (const auto& [name, scene, ask] : kCases) {
    if (scene.steps > 1) continue;
    SCOPED_TRACE(name);
    const auto with = [&](float coat, std::optional<float> size) {
      return dressed(meshes, scene, ask, [=](scene::Draw3& d) {
        d.layers = std::make_shared<const scene::SurfaceLayers>(scene::SurfaceLayers{.coat = coat, .coat_roughness = coat ? .1f : 0, .sheen_roughness = .3f});
        if (!size) return;
        auto on = m;
        on.size = {*size, *size};
        d.marks = {{std::make_shared<const scene::Mark>(on), {{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}}, false}};
      });
    };
    std::vector<Pixel> without, coated, painted, aside;
    ASSERT_NO_FATAL_FAILURE(read(with(0, {}), meshes, ask, without));
    ASSERT_NO_FATAL_FAILURE(read(with(1, {}), meshes, ask, coated));
    ASSERT_NO_FATAL_FAILURE(read(with(0, 0.f), meshes, ask, painted));
    ASSERT_NO_FATAL_FAILURE(read(with(0, 1e-6f), meshes, ask, aside));
    U shows = 0, differ = 0;
    farthest(without, coated, &shows);
    const double most = farthest(coated, painted, &differ);
    std::printf("[lit] %s: a coat changes %u parts by over a hundredth, painted on %u of them otherwise, at most %.5f\n", name, shows, differ, most);
    EXPECT_GT(shows, 300u);
    EXPECT_LE(differ, shows / 200);
    differ = 0;
    farthest(without, aside, &differ);
    EXPECT_LE(differ, 40u) << "where none is painted";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(LitGpu, AnImageOfALayerIsItsNumbers) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Meshes meshes;
  const auto image = [&](std::array<std::uint8_t, 4> texel) {
    std::vector<std::uint8_t> px;
    for (int i = 0; i < 16; ++i) px.insert(px.end(), texel.begin(), texel.end());
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateImageDataDirect(fb, 4, 4, &px));
    const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
    const auto h = ir::blake3(b);
    meshes.bytes[h].assign(b.begin(), b.end());
    return h;
  };
  using Kind = schema::SurfaceMapKind;
  using Layers = scene::SurfaceLayers;
  const float half = float(std::pow((188 / 255. + .055) / 1.055, 2.4));
  const struct {
    const char* name;
    Kind kind;
    ir::Hash image;
    Layers worn, told;
  } looks[] = {{"coat", Kind::Coat, image({128, 51, 9, 9}), {.coat = 1, .coat_roughness = 1}, {.coat = 128 / 255.f, .coat_roughness = .2f}},
               {"a level normal of the coat", Kind::CoatNormal, image({128, 128, 255, 255}), {.coat = 1, .coat_roughness = .4f}, {.coat = 1, .coat_roughness = .4f}},
               {"sheen", Kind::Sheen, image({188, 188, 255, 102}), {.sheen = {1, .5f, .5f}, .sheen_roughness = 1}, {.sheen = {half, .5f * half, .5f}, .sheen_roughness = .4f}},
               {"a gloss drawn out across", Kind::Anisotropy, image({128, 255, 153, 9}), {.anisotropy = 1}, {.anisotropy = .6f, .turn = 1.5707963f}}};
  Reader read(*dev, true);
  for (const auto& look : looks) {
    SCOPED_TRACE(look.name);
    const auto with = [&](const Layers& layers, bool worn) {
      return dressed(meshes, {.formula = true}, {}, [&, layers, worn](scene::Draw3& d) {
        if (d.kind != scene::Draw3::Kind::Kernel) return;
        d.layers = std::make_shared<const Layers>(layers);
        if (!worn) return;
        scene::SurfaceMap m;
        m.kind = look.kind, m.image = look.image, m.to_image = {1, 0, 0, -1, 0, 1};
        d.maps.push_back(m);
      });
    };
    std::vector<Pixel> worn, told, none;
    ASSERT_NO_FATAL_FAILURE(read(with(look.worn, true), meshes, {}, worn));
    ASSERT_NO_FATAL_FAILURE(read(with(look.told, false), meshes, {}, told));
    ASSERT_NO_FATAL_FAILURE(read(with({}, false), meshes, {}, none));
    U shows = 0, off = 0;
    farthest(told, none, &shows);
    // An image leans the coat from what the triangle has there, whose normal the view's surface tells to a thousandth.
    const double by = look.kind == Kind::CoatNormal ? .035 : .01, most = farthest(worn, told, &off, by);
    std::printf("[lit] %s: %u parts show it; its image is off by over %.3f in %u, at most %.5f\n", look.name, shows, by, off, most);
    EXPECT_GT(shows, 200u);
    EXPECT_LE(off, shows / 50);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Rays are asked by a surface's own normal, and of a lamp behind that they say nothing, which reads as all of its light. So where a lamp
// gives the bare surface nothing it gives none to the relief of an image or of a coat that leans towards it either. (All the light lets it
// shine there where nothing is in its way along the face; until rays are asked for that, nothing is nearer to it than everything.)
TEST(LitGpu, ALampBehindASurfaceGivesItsReliefNothing) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  using Kind = schema::SurfaceMapKind;
  Meshes meshes;
  const auto leaning = [&](std::uint8_t x, std::uint8_t y) {
    std::vector<std::uint8_t> px;
    for (int i = 0; i < 16; ++i) px.insert(px.end(), {x, y, 200, 255});
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateImageDataDirect(fb, 4, 4, &px));
    const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
    const auto h = ir::blake3(b);
    meshes.bytes[h].assign(b.begin(), b.end());
    return h;
  };
  const std::array ways{leaning(228, 128), leaning(28, 128), leaning(128, 228), leaning(128, 28)};
  for (const Kind kind : {Kind::Normal, Kind::CoatNormal}) {
    Reader read(*dev, kind == Kind::CoatNormal);
    const auto draw = [&](const ir::Hash* image, U shares, std::vector<Pixel>& out) {
      read(dressed(meshes, {.formula = true}, {}, [&, image](scene::Draw3& d) {
             if (d.kind != scene::Draw3::Kind::Kernel) return;
             if (kind == Kind::CoatNormal) d.layers = std::make_shared<const scene::SurfaceLayers>(scene::SurfaceLayers{.coat = 1, .coat_roughness = .5f});
             if (!image) return;
             scene::SurfaceMap m;
             m.kind = kind, m.image = *image, m.to_image = {1, 0, 0, -1, 0, 1};
             d.maps.push_back(m);
           }), meshes, {.shares = shares}, out);
    };
    U behind = 0, shines = 0, leant = 0;
    for (U lamp = 0; lamp < 2; ++lamp) {
      std::vector<Pixel> bare[2];
      ASSERT_NO_FATAL_FAILURE(draw(nullptr, kNone, bare[0]));
      ASSERT_NO_FATAL_FAILURE(draw(nullptr, kLamp + lamp, bare[1]));
      for (const ir::Hash& way : ways) {
        std::vector<Pixel> worn[2];
        ASSERT_NO_FATAL_FAILURE(draw(&way, kNone, worn[0]));
        ASSERT_NO_FATAL_FAILURE(draw(&way, kLamp + lamp, worn[1]));
        for (std::size_t i = 0; i < bare[0].size(); ++i) {
          if (bare[0][i].count != 1 || worn[0][i].count != 1) continue;
          double of[2]{};
          for (U c = 4; c < 7; ++c)
            of[0] = std::max(of[0], std::abs(double(bare[1][i].samples[0][c]) - bare[0][i].samples[0][c])), of[1] = std::max(of[1], std::abs(double(worn[1][i].samples[0][c]) - worn[0][i].samples[0][c]));
          if (of[0] == 0) ++behind, shines += of[1] > .01;
          else leant += std::abs(of[1] - of[0]) > .05 * of[0];
        }
      }
    }
    std::printf("[lit] relief of %s: %u places that a lamp is behind, at %u of them it shines; elsewhere %u differ by it\n", kind == Kind::Normal ? "an image" : "a coat", behind, shines, leant);
    EXPECT_GT(behind, 1000u);
    EXPECT_GT(leant, 300u) << "the relief doesn't show";
    EXPECT_LE(shines, behind / 500);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(LitGpu, EachLampIsTakenByItsShareAtEachSurface) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Reader read(*dev);
  double red[2]{}, blue[2]{};
  for (const auto& [name, scene, ask] : kCases) {
    // engine.lit3d.wide is Vulkan's alone, and so is what lies in the air.
    if ((ask.margin || scene.air) && dev->deviceClass() != gpu::DeviceClass::VulkanCore) continue;
    if (scene.translucent && !ask.margin) continue;  // what lies over it keeps its own light
    SCOPED_TRACE(name);
    const auto desc = describe(meshes, scene, ask.width, ask.height);
    std::vector<Pixel> none, lamps[2], got;
    const auto draw = [&](U which, std::vector<Pixel>& out) {
      Case c = ask;
      c.shares = which;
      read(desc, meshes, c, out);
    };
    ASSERT_NO_FATAL_FAILURE(draw(kNone, none));
    ASSERT_NO_FATAL_FAILURE(draw(kLamp, lamps[0]));
    ASSERT_NO_FATAL_FAILURE(draw(kLamp + 1, lamps[1]));
    ASSERT_NO_FATAL_FAILURE(draw(kPattern, got));
    const U across = ask.width + 2 * ask.margin;
    U checked = 0, listed = 0, dimmed = 0, wrong = 0;
    for (std::size_t i = 0; i < got.size(); ++i)
      for (U j = 0; j < 4; ++j) {
        const float surface = got[i].surface[j];
        // The list's order is any: each frame has its own, so a sample is known by what it shows without lamps.
        ASSERT_EQ(surface > 0, none[i].surface[j] > 0);
        const U at = surface > 1 ? U(surface) - 2 + 5 : U(i);
        ++checked, listed += surface > 1;
        for (U k = 0; k < 2; ++k) red[k] += lamps[k][i].samples[j][4] - none[i].samples[j][4], blue[k] += lamps[k][i].samples[j][6] - none[i].samples[j][6];
        for (U c = 0; c < 7; ++c) {
          const double base = none[i].samples[j][c];
          const double a = lamps[0][i].samples[j][c] - base, b = lamps[1][i].samples[j][c] - base;
          const double want = surface > 0 ? base + a * share(at, 0) + b * share(at, 1) : base;
          dimmed += a + b > .01 && want < .9 * (base + a + b);
          const double fine = 2e-3 * (std::abs(base) + std::abs(a) + std::abs(b)) + 1e-6;
          if (std::abs(want - got[i].samples[j][c]) > fine && ++wrong <= 6)
            ADD_FAILURE() << "pixel " << i % across << "," << i / across << " sample " << j << " part " << c << ": " << got[i].samples[j][c] << " for " << want
                          << " (" << base << " + " << a << " + " << b << ")";
        }
      }
    std::printf("[lit] %s: %u samples, %u of a surface in the list, %u dimmed parts, %u wrong\n", name, checked, listed, dimmed, wrong);
    EXPECT_EQ(wrong, 0u);
    EXPECT_GT(listed, 500u);
    EXPECT_GT(dimmed, 2000u);
  }
  EXPECT_GT(red[0] * blue[1], 2 * blue[0] * red[1]) << "the first lamp is the warm one: " << red[0] << " " << blue[0] << ", " << red[1] << " " << blue[1];
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
