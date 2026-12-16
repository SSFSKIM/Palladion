// Real engine.composite between fixture producers of the two input forms and a
// display-linear readback sink. The colour and ID comparisons are same-executor.
#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <string>

#include "palladion/gpu/testkit.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_regions_check_shaders.h"
#include "palladion/shaders/pld_pixel_check_shaders.h"

namespace palladion::render::regions {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
constexpr U width = 65, height = 33;
using A = std::uint64_t;
struct ViewPush {
  A store;
  U w, h, x, id;
  A ow, s, edge, depth, entity;
};
struct OverlayPush {
  A records;
  U w, h, id, opaque;
  A entity;
};
struct CapturePush {
  A pixels;
  U w, h, x, y, pitch, pad;
  A picture;
};
static_assert(sizeof(ViewPush) == 64 && sizeof(OverlayPush) == 32 && sizeof(CapturePush) == 40);

struct Inputs : CompositeFrame {
  const scene::FrameDescription& desc;
  Inputs(const scene::FrameDescription& d, const schema::PresetSettingsT& s, bool local, bool shrink)
      : CompositeFrame(d, s, [&](size_t i, U k) {
          const U x = U(d.scene3->draws[i].model[k][12]);
          return shrink ? Rect{0, 0, 1, 1} : Rect{x, 9, x + 6, 19};
        }, local), desc(d) {}
};

enum Producer { View, Overlay, Capture };

void fixture(Registry& r, Producer what, std::string kind, PortForms forms, const char* entry) {
  Implementation impl;
  impl.id = "check." + kind;
  impl.kind = kind;
  impl.forms = std::move(forms);
  impl.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  auto mod = check::input_check();
  impl.exec.modules = {mod};
  impl.exec.pipelines = {gpu::ComputePipelineDesc{mod, entry, entry}};
  impl.exec.regional = what == Capture;
  impl.exec.plan = [what](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "fixture";
    // Tiny synthetic passes. Charge each byte read or written (IDs
    // included) twice the ~5 ps/B slope of the 64 vs 32 B run sweep.
    // L4's direct RGBA32F readback reached 156.66 ms / 4K including
    // composition; use that envelope instead for a readback on Vulkan.
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    const U bytes = what == View ? 92 : what == Overlay ? 20 : 32;
    const U texel_fs = !apple && what == Capture ? 19'000'000 : 10'000 * bytes;
    p.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull), {}, {{std::string(kTexels), Cost::Fs::fs(texel_fs)}}};
    if (what == Capture) p.uses.push_back({SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute});
    p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    if (nodes[0].ids) p.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
    f.passes.push_back(p);
    return f;
  };
  impl.exec.record = [what](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    auto emit = [&](auto p) { e->dispatch(c.pipelines[0], &p, sizeof p, (width + 7) / 8, (height + 7) / 8); };
    const auto& d = static_cast<const Inputs&>(*static_cast<const CompositeFrame*>(c.frame)).desc;
    const bool ids = c.uses.size() == 2;
    auto& u = c.uses[0];
    if (what == Capture) {
      const auto& a = c.region;
      const CapturePush p{e->address(c.uses[1][0]), a.width, a.height, a.x, a.y, width, 0, e->handle(u[0])};
      e->dispatch(c.pipelines[0], &p, sizeof p, (a.width + 7) / 8, (a.height + 7) / 8);
    } else if (what == View) {
      const auto& draw = d.scene3->draws[0];
      const U x = U(draw.model[c.nodes[0]->params[2].u][12]);
      emit(ViewPush{e->address(u[4]), width, height, x, ids ? draw.entity : 0, e->handle(u[0]), e->handle(u[1]),
                    e->handle(u[2]), e->handle(u[3]), ids ? e->handle(c.uses[1][0]) : 0});
    } else {
      for (auto& step : d.overlay) {
        if (step->hash != c.nodes[0]->params[0].hash) continue;
        auto& draw = *step->draws[0];
        emit(OverlayPush{e->address(u[0]), width, height, ids ? draw.entity : 0, U(draw.opacity == 1),
                         ids ? e->handle(c.uses[1][0]) : 0});
        break;
      }
    }
    e->end();
  };
  std::string error;
  ASSERT_TRUE(r.add_implementation(impl, &error)) << error;
  for (auto cls : impl.classes) ASSERT_TRUE(r.prefer(kind, cls, {impl.id}, &error)) << error;
}

struct Output {
  std::vector<std::array<float, 4>> picture;
  std::vector<U> ids;
};

struct Runner {
  gpu::Device& device;
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;

  void run(const scene::FrameDescription& d, U steps, std::string view, bool local, bool shrink, bool ids, Output& result,
           U rows = 0) {
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    auto band = std::make_unique<schema::TuningEntryT>();
    band->name = "band_bytes";
    band->value = rows * width * (ids ? 36u : 32u);  // two float4 outputs, optional picking
    p->tuning->entries.push_back(std::move(band));
    auto& s = *p->settings;
    s.shutter_steps = steps;
    s.output_width = width;
    s.output_height = height;
    s.view_transform = std::move(view);
    Inputs data(d, s, local, shrink);
    EXPECT_EQ(data.local(), local && steps >= 3 && d.overlay.size() <= 1);
    std::string why;
    const auto preset = resolve_preset(*p, *registry, device.deviceClass(), device.facts(), &why);
    ASSERT_TRUE(preset) << why;
    const auto built = build_today(d, *registry, {{OutputKind::Rgba8}, false, ids});
    ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
    const auto canon = canonical(*built.graph);
    const auto plan = graph::lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(plan.plan) << plan.error;
    LocalResolver resolver(device, device.derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    ctx.registry = registry;
    ctx.preset = &*preset;
    ctx.resolver = &resolver;
    ctx.pipelines = pipelines;
    ctx.device = &device;
    ctx.frame = static_cast<const CompositeFrame*>(&data);
    const auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    ASSERT_EQ(inst.instance->units.size(), 1u);
    const auto& unit = inst.instance->units[0];
    if (rows) {
      ASSERT_EQ(unit.runs.size(), 1u) << "composite and capture did not form a run";
      const auto& run = unit.runs.front();
      ASSERT_EQ(run.works.size(), 2u);
      ASSERT_EQ(run.band_rows, rows);
      ASSERT_EQ(run.bands, (height + rows - 1) / rows);
    } else {
      ASSERT_TRUE(unit.runs.empty());
    }
    auto a = device.admit(device.frameBudget(), unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
    auto rec = device.record(a.frame, unit.graph, unit.bindings, unit.labels);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    ASSERT_TRUE(record(*inst.instance, 0, *rec, device, ctx, &why)) << why;
    ASSERT_EQ(unit.graph.segments.size(), 1u);
    result.picture.resize(width * height);
    if (ids) result.ids.resize(width * height);
    U captured = 0;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      for (U i = 0; i < unit.slots.size(); ++i) {
        if (unit.graph.slots[i].memory != gpu::Memory::Readback) continue;
        const auto bytes = raw->readback(i);
        if (bytes.size() == result.picture.size() * 16) {
          std::memcpy(result.picture.data(), bytes.data(), bytes.size());
          captured |= 1;
        } else if (ids && bytes.size() == result.ids.size() * 4) {
          std::memcpy(result.ids.data(), bytes.data(), bytes.size());
          captured |= 2;
        }
      }
    });
    const gpu::SegmentRef seg{rec, 0};
    const auto serial = device.submit({&seg, 1});
    ASSERT_NE(serial, 0u) << rec->refusal();
    device.wait(serial);
    a.frame->release();
    ASSERT_EQ(captured, ids ? 3u : 1u);
  }
};

std::shared_ptr<const scene::FrameDescription> scene_for(U n, bool moving, bool split, U id,
                                                         bool under = true, bool over = true) {
  scene::DescriptionBuilder builder;
  scene::View v;
  v.frame_size = {width, height};
  if (!under) v.background = {.13f, .42f, .89f};
  constexpr scene::Mat4 identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  v.steps.push_back({identity, schema::Projection::Perspective, 1, 0, .1f, 100.f});
  builder.view(v);
  scene::Draw3 m;
  m.entity = id;
  m.domain = schema::RadiometricDomain::SceneReferred;
  for (U k = 0; k < (moving ? n : 1); ++k) {
    auto pose = identity;
    // A disjoint column on two tile rows, in the ragged rightmost group.
    pose[12] = float(k == 6 ? width - 3 : 3 + k * 2);
    m.model.push_back(pose);
  }
  if (under) builder.draw3(m);
  for (U k = 0; over && k < (split ? n : 1); ++k) {
    scene::Draw2 draw;
    draw.entity = id + 1;
    draw.opacity = split && k >= n / 2 ? 1.f : .25f;
    draw.color = {0, 0, 1, 1};
    draw.transform = {1, 0, 0, 1, 0, 0};
    builder.overlay_step({draw});
  }
  return builder.finish();
}

void pair_caller(Registry&, const Registry&);

void configure(Registry& r, const Registry* from = nullptr) {
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  if (from) {
    ASSERT_NO_FATAL_FAILURE(pair_caller(r, *from));
  } else {
    register_composite(r);
  }
  Component sink;
  sink.name = "pixels";
  sink.kind = gpu::SlotKind::Bytes;
  sink.memory = gpu::Memory::Readback;
  sink.record_bytes = 16;
  ASSERT_TRUE(r.add_form({"check.out", {sink}, "exact"}));
  fixture(r, View, "engine.view3d", {kY10, kIds, {}}, "csView");
  fixture(r, Overlay, "engine.overlay2d", {kOverlay, kIds, {}}, "csOverlay");
  fixture(r, Capture, "engine.out.rgba8", {"check.out", "", {{kPicture}}}, "csCapture");
}

// Test-only caller, separate module and binding order. No registration in
// the engine, no picker, no implicit multi-step implementation.
void pair_caller(Registry& r, const Registry& source) {
  for (auto id : {kOverlay, kPicture, kPicking}) ASSERT_TRUE(r.add_form(*source.form(id)));
  auto impl = *source.implementation("engine.composite", "motion.composite");
  impl.id = "check.pair";
  impl.group.clear();
  const auto mod = check::pixel_check();
  impl.exec.modules = {mod};
  impl.exec.pipelines = {gpu::ComputePipelineDesc{mod, "csPair", impl.id}};
  impl.exec.regional = false;
  impl.exec.plan = [plan = impl.exec.plan](std::span<const NodeShape> nodes, const PlanContext& pc) {
    auto f = plan(nodes, pc);
    // Make a six-use range starting at 1. The ordinary composite uses
    // table then tile map, and the test caller uses tile map then table.
    auto& uses = f.passes.at(0).uses;
    std::swap(uses.at(0), uses.at(1));
    return f;
  };
  impl.exec.record = [](RecordContext& c) {
    ASSERT_EQ(c.uses.size(), 8u);
    auto* e = c.open();
    if (!e) return;
    struct Push {
      U w, h;
      alignas(kCompositeInputAlignment) std::byte inputs[kCompositeInputBytes];
      A dst;
    };
    using P = check::push::pixel_check::p;
    static_assert(sizeof(Push) == P::size && offsetof(Push, inputs) == P::offset::tables &&
                  offsetof(Push, dst) == P::offset::outputImage);
    Push push{c.width, c.height, {}, e->handle(c.uses.back()[0])};
    write_composite_inputs(c, *e, 1, push.inputs);
    e->dispatch(c.pipelines[0], &push, sizeof push, (c.width + 15) / 16, (c.height + 7) / 8);
    e->end();
  };
  std::string error;
  ASSERT_TRUE(r.add_implementation(impl, &error)) << error;
  for (auto cls : impl.classes) ASSERT_TRUE(r.prefer(impl.kind, cls, {impl.id}, &error)) << error;
}

TEST(RegionsGpu, OutputCallerMatchesStandaloneAtEveryPixel) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Registry source, other;
  ASSERT_NO_FATAL_FAILURE(configure(source));
  ASSERT_NO_FATAL_FAILURE(configure(other, &source));
  Runner standalone{*d, source.freeze(), {}}, pairs{*d, other.freeze(), {}};
  for (auto* runner : {&standalone, &pairs}) {
    std::string why;
    runner->pipelines = Pipelines::warm(*runner->registry, *d, nullptr, &why);
    ASSERT_TRUE(runner->pipelines) << why;
  }
  for (bool under : {false, true}) for (bool over : {false, true}) {
    const auto scene = scene_for(1, false, false, 42, under, over);
    for (auto view : {"test:reinhard-w4", "AgX", "ACES 2.1"}) {
      SCOPED_TRACE(::testing::Message() << view << " view=" << under << " overlay=" << over);
      Output expected, actual;
      ASSERT_NO_FATAL_FAILURE(standalone.run(*scene, 1, view, false, false, false, expected));
      ASSERT_NO_FATAL_FAILURE(pairs.run(*scene, 1, view, false, false, false, actual));
      EXPECT_EQ(std::memcmp(expected.picture.data(), actual.picture.data(), width * height * 16), 0);
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(RegionsGpu, OrderedLocalCompositeMatchesEveryDisplayWordAndId) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Registry r;
  ASSERT_NO_FATAL_FAILURE(configure(r));
  Runner runner{*d, r.freeze(), {}};
  std::string why;
  runner.pipelines = Pipelines::warm(*runner.registry, *d, nullptr, &why);
  ASSERT_TRUE(runner.pipelines) << why;
  auto sliced = [&](const scene::FrameDescription& scene, U steps, const char* view, const Output& oracle,
                    U rows, bool local, bool ids) {
    SCOPED_TRACE(::testing::Message() << "rows " << rows << ", local " << local << ", ids " << ids);
    Output result;
    ASSERT_NO_FATAL_FAILURE(runner.run(scene, steps, view, local, false, ids, result, rows));
    if (ids) EXPECT_EQ(oracle.ids, result.ids);
    EXPECT_EQ(std::memcmp(oracle.picture.data(), result.picture.data(), width * height * 16), 0);
  };
  // Two steps have no sparse interior passes. The fixed-overlay path must
  // still preserve the final contribution and the opening pose's IDs.
  auto two = scene_for(2, true, false, 19);
  Output general, single;
  ASSERT_NO_FATAL_FAILURE(runner.run(*two, 2, "AgX", false, false, true, general));
  ASSERT_NO_FATAL_FAILURE(runner.run(*two, 2, "AgX", true, false, true, single));
  ASSERT_EQ(general.ids, single.ids);
  ASSERT_EQ(std::memcmp(general.picture.data(), single.picture.data(), width * height * 16), 0);
  ASSERT_NO_FATAL_FAILURE(sliced(*two, 2, "AgX", general, 7, true, true));
  // The background is an actual input even with both optional lists absent.
  scene::DescriptionBuilder empty;
  scene::View background;
  background.frame_size = {width, height};
  background.background = {128, -128, 0};
  background.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  empty.view(background);
  auto blank = empty.finish();
  Output bg;
  ASSERT_NO_FATAL_FAILURE(runner.run(*blank, 8, "unregistered", true, false, true, bg));
  EXPECT_EQ(bg.picture[0], (std::array<float, 4>{65504, -65504, 0, 1}));
  EXPECT_EQ(bg.ids[0], 0u);
  ASSERT_NO_FATAL_FAILURE(sliced(*blank, 8, "unregistered", bg, 7, true, true));
  for (auto view : {"test:reinhard-w4", "AgX", "ACES 2.1"}) {
    float once = 0;
    for (auto [n, moving, split] : {std::tuple{1u, false, false}, {8u, false, false}, {8u, true, false}, {8u, true, true}}) {
      SCOPED_TRACE(std::string(view) + (moving ? " moving" : " held") + (split ? " split" : ""));
      auto scene = scene_for(n, moving, split, 42);
      Output full, sparse, colour;
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, false, false, true, full));
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, false, true, sparse));
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, false, false, colour));
      for (U rows : {1u, 7u}) {
        ASSERT_NO_FATAL_FAILURE(sliced(*scene, n, view, full, rows, false, true));
        ASSERT_NO_FATAL_FAILURE(sliced(*scene, n, view, full, rows, true, true));
      }
      ASSERT_NO_FATAL_FAILURE(sliced(*scene, n, view, full, 7, true, false));
      ASSERT_EQ(full.ids, sparse.ids);
      ASSERT_EQ(full.ids[10 * width + 3], 42u);
      ASSERT_EQ(full.ids[10 * width + 4], 43u);
      ASSERT_EQ(full.ids[10 * width + 20], 0u);
      ASSERT_EQ(std::memcmp(full.picture.data(), sparse.picture.data(), width * height * 16), 0);
      ASSERT_EQ(std::memcmp(full.picture.data(), colour.picture.data(), width * height * 16), 0);
      if (n == 1) once = full.picture[width][0];
      if (n == 8 && !split) {
        EXPECT_NEAR(once, 1.f / 6, 1e-6f);
        EXPECT_NE(full.picture[width][0], once) << "a one-step shortcut must change the last bit";
      }
      if (std::string_view(view) == "test:reinhard-w4") {
        // One lit step at x=3, or every step for a held pose. Close each run once.
        const float x = moving ? (split ? .5f : .25f) : 2.f;
        const float red = x * (1 + x / 16) / (1 + x);
        EXPECT_NEAR(full.picture[10 * width + 3][0], split ? red / 2 : red, 1e-6);
        EXPECT_NEAR(full.picture[10 * width + 3][2], split ? .5f : 0.f, 1e-6);
        EXPECT_FLOAT_EQ(full.picture[width + 1][1], 0.f);
        if (moving && !split) {
          EXPECT_GT(full.picture[10 * width + width - 1][0], 0.f);
          EXPECT_GT(full.picture[17 * width + width - 1][0], 0.f);
        }
      }
      if (moving && !split) {
        Output wrong;
        ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, true, true, wrong));
        EXPECT_NE(std::memcmp(full.picture.data(), wrong.picture.data(), width * height * 16), 0);
      }
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
