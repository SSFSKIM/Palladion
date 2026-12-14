// Real engine.composite between fixture producers of the two input forms and a
// display-linear readback sink. The colour and ID comparisons are same-executor.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include "palladion/gpu/testkit.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_regions_check_shaders.h"

namespace palladion::render::regions {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
U width = 65, height = 33;
bool bench = false;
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
          if (bench) return local ? Rect{0, 0, s.output_width/2, s.output_height/2} : Rect{0, 0, s.output_width, s.output_height};
          return shrink ? Rect{0, 0, 1, 1} : Rect{x, 9, x + 6, 19};
        }, local || bench), desc(d) {}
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
  impl.exec.plan = [what](std::span<const NodeShape> nodes, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "fixture";
    if (what == Capture) p.uses.push_back({SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute});
    p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    if (nodes[0].ids) p.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
    f.passes.push_back(p);
    return f;
  };
  if (what == View) impl.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    if (c.width >= 1920) {
      if (c.width % 16 || c.height < 10) s.error = "unexpected benchmark dimensions";
      else s.outputs = {{0,0,0,0,64ull * (2*c.width + (c.height-2)*(c.width/16))}};
    }
    return s;
  };
  impl.exec.record = [what, linear = std::string_view(entry) == "csCodeLinear"](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    auto emit = [&](auto p) { e->dispatch(c.pipelines[0], &p, sizeof p, (width + 7) / 8, (height + 7) / 8); };
    const auto& d = static_cast<const Inputs&>(*static_cast<const CompositeFrame*>(c.frame)).desc;
    const bool ids = c.uses.size() == 2;
    auto& u = c.uses[0];
    if (what == Capture) {
      const auto& a = c.region;
      const CapturePush p{e->address(c.uses[1][0]), a.width, a.height, a.x, a.y, width, 0, e->handle(u[0])};
      if (linear) e->dispatch(c.pipelines[0], &p, sizeof p, (a.width+255)/256, a.height);
      else e->dispatch(c.pipelines[0], &p, sizeof p, (a.width + 7) / 8, (a.height + 7) / 8);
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
  std::vector<U> rgba;
  double ms = 0, through = 0, record = 0, instance = 0;
  U bands = 0;
};

void via_scratch(Registry& r, const char* entry) {
  NodeKind n;
  n.id = "control.local";
  n.inputs = r.kind("engine.encode")->inputs;
  n.output = as_port(0);
  ASSERT_TRUE(r.add_kind(n));
  Component c;
  c.name = "local";
  c.kind = gpu::SlotKind::Bytes;
  c.memory = gpu::Memory::Scratch;
  c.record_bytes = 4;
  ASSERT_TRUE(r.add_form({"control.scratch", {c}, "exact"}));
  fixture(r, Capture, n.id, {"control.scratch", "", {{kPicture}}}, entry);
  Implementation i;
  i.kind = "engine.encode";
  i.id = "control.copy";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {"check.out", "", {{"control.scratch"}}};
  i.exec.plan = [](std::span<const NodeShape>,const PlanContext&) {
    Fragment f;
    f.passes = {{"download",gpu::PassKind::Copy,0,Axis::None,
      {{SlotRef::input(0),gpu::Access::Read,gpu::kStageCopy},
       {SlotRef::output(),gpu::Access::Write,gpu::kStageCopy}}}};
    return f;
  };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass,0,0,A(c.width)*c.height*4); };
  std::string error;
  ASSERT_TRUE(r.add_implementation(i,&error)) << error;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind,cls,{i.id},&error)) << error;
}

BuildResult copied(const scene::FrameDescription& d, const RegistrySnapshot& r) {
  auto src = build_today(d, r, {.encode = {}, .cache_write=true, .ids=true});
  if (!src.graph) return src;
  GraphBuilder b(r);
  for (const auto& node : src.graph->nodes()) b.add(node.kind->id,node.params,node.inputs);
  const NodeRef comp{src.graph->picture_index()};
  b.root(RootKind::Ids,comp);
  auto local = b.add("control.local",{},{{Input::of(comp)}});
  b.picture(local);
  auto end = b.add("engine.encode",{Value::enumeration(U(SinkKind::Readback))},{{Input::of(local)}});
  b.root(RootKind::Output,end);
  return b.build();
}

struct Runner {
  gpu::Device& device;
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
  bool staged=false;

  void run(const scene::FrameDescription& d, U steps, std::string view, bool local, bool shrink, bool ids, Output& result,
           U rows = 0) {
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    if (bench) {
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = "timed";
      t->value = 1;
      p->tuning->entries.push_back(std::move(t));
    }
    auto band = std::make_unique<schema::TuningEntryT>();
    band->name = "band_bytes";
    band->value = rows * width * (16u + (bench ? 4u : 16u) + (ids ? 4u : 0u));
    p->tuning->entries.push_back(std::move(band));
    auto& s = *p->settings;
    s.shutter_steps = steps;
    s.output_width = width;
    s.output_height = height;
    s.view_transform = std::move(view);
    Inputs data(d, s, local, shrink);
    if (bench && steps == 8) { ASSERT_TRUE(data.single_run()); }
    EXPECT_EQ(data.local(), local && steps >= 3 && d.overlay.size() <= 1);
    std::string why;
    const auto preset = resolve_preset(*p, *registry, device.deviceClass(), device.facts(), &why);
    ASSERT_TRUE(preset) << why;
    const auto built = staged ? copied(d,*registry) : build_today(d, *registry, {SinkKind::Readback, false, ids});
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
    using Clock = std::chrono::steady_clock;
    auto before = Clock::now();
    const auto inst = instantiate(ctx);
    result.instance = std::chrono::duration<double,std::milli>(Clock::now() - before).count();
    ASSERT_TRUE(inst.instance) << inst.error;
    ASSERT_EQ(inst.instance->units.size(), 1u);
    const auto& unit = inst.instance->units[0];
    if (rows) {
      ASSERT_EQ(unit.runs.size(), 1u) << "composite and capture did not form a run";
      const auto& run = unit.runs.front();
      ASSERT_EQ(run.works.size(), 2u);
      ASSERT_EQ(run.band_rows, rows);
      result.bands = run.bands;
      ASSERT_EQ(run.bands, (height + rows - 1) / rows);
    } else {
      ASSERT_TRUE(unit.runs.empty());
    }
    auto a = device.admit(device.frameBudget(), unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
    before = Clock::now();
    auto rec = device.record(a.frame, unit.graph, unit.bindings, unit.labels);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    ASSERT_TRUE(record(*inst.instance, 0, *rec, device, ctx, &why)) << why;
    result.record = std::chrono::duration<double,std::milli>(Clock::now() - before).count();
    ASSERT_EQ(unit.graph.segments.size(), 1u);
    if (bench) result.rgba.resize(width * height);
    else result.picture.resize(width * height);
    if (ids) result.ids.resize(width * height);
    U captured = 0;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      for (U i = 0; i < unit.slots.size(); ++i) {
        if (unit.graph.slots[i].memory != gpu::Memory::Readback) continue;
        const auto bytes = raw->readback(i);
        if (bench && bytes.size() == result.rgba.size()*4 &&
            ctx.plan->products[unit.slots[i].index].form == "check.out") {
          std::memcpy(result.rgba.data(),bytes.data(),bytes.size());
          captured |= 1;
        } else if (!bench && bytes.size() == result.picture.size() * 16) {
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
    if (bench) {
      std::vector<A> stamps;
      for (U i = 0; i < unit.passes.size(); ++i) {
        const auto& at = unit.passes[i];
        if (at.kind != PassSite::Kind::Timestamp) continue;
        auto& work = inst.instance->works[at.work];
        if (work.implementation != "motion.composite" && work.implementation != "check.engine.encode" &&
            work.implementation != "check.control.local" && work.implementation != "control.copy") continue;
        auto t = rec->timestamp(i);
        ASSERT_TRUE(t && *t != gpu::kTimestampNotYet);
        stamps.push_back(*t);
      }
      ASSERT_EQ(stamps.size(), staged ? 4u : 2u);
      ASSERT_GT(stamps.back(), stamps.front());
      result.ms = double(stamps[1]-stamps.front()) * 1e-6;
      result.through = double(stamps.back()-stamps.front()) * 1e-6;
    }
    a.frame->release();
    ASSERT_EQ(captured, ids ? 3u : 1u);
  }
};

std::shared_ptr<const scene::FrameDescription> scene_for(U n, bool moving, bool split, U id) {
  scene::DescriptionBuilder builder;
  scene::View v;
  v.frame_size = {float(width), float(height)};
  constexpr scene::Mat4 identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  v.steps.push_back({identity, schema::Projection::Perspective, 1, 0, .1f, 100.f});
  builder.view(v);
  scene::Draw3 m;
  m.entity = id;
  m.domain = schema::RadiometricDomain::SceneReferred;
  for (U k = 0; k < (moving ? n : 1); ++k) {
    auto pose = identity;
    // A disjoint column on two tile rows, in the ragged rightmost group.
    pose[12] = float(!bench && k == 6 ? width - 3 : 3 + k * 2);
    m.model.push_back(pose);
  }
  builder.draw3(m);
  for (U k = 0; k < (split ? n : 1); ++k) {
    scene::Draw2 draw;
    draw.entity = id + 1;
    draw.opacity = split && k >= n / 2 ? 1.f : .25f;
    draw.color = {0, 0, 1, 1};
    draw.transform = {1, 0, 0, 1, 0, 0};
    builder.overlay_step({draw});
  }
  return builder.finish();
}

TEST(RegionsGpu, OrderedLocalCompositeMatchesEveryDisplayWordAndId) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_composite(r);
  Component sink;
  sink.name = "pixels";
  sink.kind = gpu::SlotKind::Bytes;
  sink.memory = gpu::Memory::Readback;
  sink.record_bytes = 16;
  ASSERT_TRUE(r.add_form({"check.out", {sink}, "exact"}));
  fixture(r, View, "engine.view3d", {kY10, kIds, {}}, "csView");
  fixture(r, Overlay, "engine.overlay2d", {kOverlay, kIds, {}}, "csOverlay");
  fixture(r, Capture, "engine.encode", {"check.out", "", {{kPicture}}}, "csCapture");
  Runner runner{*d, r.freeze(), {}};
  std::string why;
  runner.pipelines = Pipelines::warm(*runner.registry, *d, nullptr, &why);
  ASSERT_TRUE(runner.pipelines) << why;
  // Two steps have no sparse interior passes. The fixed-overlay path must
  // still preserve the final contribution and the opening pose's IDs.
  auto two = scene_for(2, true, false, 19);
  Output general, single;
  ASSERT_NO_FATAL_FAILURE(runner.run(*two, 2, "AgX", false, false, true, general));
  ASSERT_NO_FATAL_FAILURE(runner.run(*two, 2, "AgX", true, false, true, single));
  ASSERT_EQ(general.ids, single.ids);
  ASSERT_EQ(std::memcmp(general.picture.data(), single.picture.data(), width * height * 16), 0);
  // The background is an actual input even with both optional lists absent.
  scene::DescriptionBuilder empty;
  scene::View background;
  background.frame_size = {float(width), float(height)};
  background.background = {128, -128, 0};
  background.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  empty.view(background);
  auto blank = empty.finish();
  Output bg;
  ASSERT_NO_FATAL_FAILURE(runner.run(*blank, 8, "unregistered", true, false, true, bg));
  EXPECT_EQ(bg.picture[0], (std::array<float, 4>{65504, -65504, 0, 1}));
  EXPECT_EQ(bg.ids[0], 0u);
  for (auto view : {"test:reinhard-w4", "AgX", "ACES 2.1"}) {
    float once = 0;
    for (auto [n, moving, split] : {std::tuple{1u, false, false}, {8u, false, false}, {8u, true, false}, {8u, true, true}}) {
      SCOPED_TRACE(std::string(view) + (moving ? " moving" : " held") + (split ? " split" : ""));
      auto scene = scene_for(n, moving, split, 42);
      Output full, sparse, colour;
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, false, false, true, full));
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, false, true, sparse));
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, false, false, colour));
      for (U rows : {1u, 7u}) for (bool restrict : {false, true}) {
        SCOPED_TRACE(rows);
        Output sliced;
        ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, restrict, false, true, sliced, rows));
        ASSERT_EQ(full.ids, sliced.ids);
        ASSERT_EQ(std::memcmp(full.picture.data(), sliced.picture.data(), width * height * 16), 0) << restrict;
      }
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

TEST(BandCost, Matrix) {
  const bool timing = std::getenv("PLD_TIME_BAND") != nullptr;
  auto opts = tk::options();
  opts.validation = !timing;
  PLD_GPU_OPEN(d, opts);
  if (timing) {
    ASSERT_FALSE(d->validationState().on());
  } else {
    ASSERT_TRUE(d->validationState().api);
    if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  }
  std::vector<Runner> runners;
  for (U layout=0; layout<4; ++layout) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_composite(r);
  Component sink;
  sink.name = "pixels";
  sink.kind = gpu::SlotKind::Bytes;
  sink.memory = gpu::Memory::Readback;
  sink.record_bytes = 4;
  ASSERT_TRUE(r.add_form({"check.out", {sink}, "exact"}));
  fixture(r, View, "engine.view3d", {kY10, kIds, {}}, "csView");
  fixture(r, Overlay, "engine.overlay2d", {kOverlay, kIds, {}}, "csOverlay");
  const char* entry = (layout & 1) ? "csCodeLinear" : "csCode";
  if (layout >= 2) { ASSERT_NO_FATAL_FAILURE(via_scratch(r, entry)); }
  else fixture(r, Capture, "engine.encode", {"check.out", "", {{kPicture}}}, entry);
  runners.push_back({*d,r.freeze(),{},layout>=2});
  auto& runner=runners.back();
  std::string why;
  runner.pipelines = Pipelines::warm(*runner.registry, *d, nullptr, &why);
  ASSERT_TRUE(runner.pipelines) << why;
  }
  bench = true;
  width=3840; height=2160;
  for (U n : {1u,8u}) {
    const auto desc = scene_for(n, true, false, 42);
    const U rows[] = {height,182,32,8};
    struct Arm { std::vector<double> gpu, through, cpu, build; Output out; };
    for (U band : rows) {
      Arm arms[4];
      for (U j = 0; j < (timing ? 20u : 1u); ++j) {
        for (U k = 0; k < 4; ++k) {
          U id = (j + (j < 12 ? k : 3 - k)) % 4;
          Arm& a = arms[id];
          ASSERT_NO_FATAL_FAILURE(runners[id].run(*desc,n,"AgX",false,false,true,a.out,band));
          if (j>=4 || !timing) {
            a.gpu.push_back(a.out.ms);
            a.through.push_back(a.out.through);
            a.cpu.push_back(a.out.record);
            a.build.push_back(a.out.instance);
          }
        }
        ASSERT_EQ(arms[0].out.rgba[10*width+4],0xffff0000u);
        ASSERT_NE(arms[0].out.rgba[10*width+3],0xffff0000u);
        ASSERT_EQ(arms[0].out.ids[10*width+3],42u);
        ASSERT_EQ(arms[0].out.ids[10*width+4],43u);
        for (U k=1;k<4;++k) {
          ASSERT_EQ(arms[k].out.ids,arms[0].out.ids);
          ASSERT_EQ(std::memcmp(arms[0].out.rgba.data(),arms[k].out.rgba.data(),width*height*4),0);
        }
      }
      auto median = [](auto t) { std::sort(t.begin(),t.end()); return (t[(t.size()-1)/2]+t[t.size()/2])/2; };
      for(U k=0;k<4;++k) {
        auto& a=arms[k];
        std::printf("ROUTE n=%u rows=%u layout=%u gpu=%.5f through=%.5f record=%.5f instance=%.5f exact\n",
                    n,band,k,median(a.gpu),median(a.through),median(a.cpu),median(a.build));
      }
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
