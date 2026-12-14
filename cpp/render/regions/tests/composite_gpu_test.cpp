// Real engine.composite between fixture producers of the two input forms and a
// display-linear readback sink. The colour and ID comparisons are same-executor.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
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
  U w, h;
  A picture;
};
static_assert(sizeof(ViewPush) == 64 && sizeof(OverlayPush) == 32 && sizeof(CapturePush) == 24);

struct Inputs : CompositeFrame {
  const scene::FrameDescription& desc;
  Inputs(const scene::FrameDescription& d, const schema::PresetSettingsT& s, bool local, bool shrink)
      : CompositeFrame(d, s, [&](size_t i, U k) {
          const U x = U(d.scene3->draws[i].model[k][12]);
          if (bench) return Rect{0, 0, s.output_width/2, s.output_height/2};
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
  impl.exec.record = [what](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    auto emit = [&](auto p) { e->dispatch(c.pipelines[0], &p, sizeof p, (width + 7) / 8, (height + 7) / 8); };
    const auto& d = static_cast<const Inputs&>(*static_cast<const CompositeFrame*>(c.frame)).desc;
    const bool ids = c.uses.size() == 2;
    auto& u = c.uses[0];
    if (what == Capture) {
      emit(CapturePush{e->address(c.uses[1][0]), width, height, e->handle(u[0])});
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
  double ms = 0;
  A scratch = 0;
  U passes = 0;
};

struct Runner {
  gpu::Device& device;
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;

  void run(const scene::FrameDescription& d, U steps, std::string view, bool local, bool shrink, bool ids, Output& result) {
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    if (bench) {
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = "timed"; t->value = 1;
      p->tuning->entries.push_back(std::move(t));
    }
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
    const auto built = build_today(d, *registry, {SinkKind::Readback, false, ids});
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
    if (bench) {
      std::vector<A> stamps;
      for (U i=0; i<unit.passes.size(); ++i) {
        const auto& site=unit.passes[i];
        if (site.kind!=PassSite::Kind::Timestamp) continue;
        auto& work=inst.instance->works[site.work];
        if (work.implementation!="motion.composite") continue;
        auto t=rec->timestamp(i);
        ASSERT_TRUE(t && *t!=gpu::kTimestampNotYet);
        stamps.push_back(*t);
        result.scratch=work.sizes.slots.at(2);
        result.passes=work.fragment->passes.size();
      }
      ASSERT_EQ(stamps.size(),2u);
      ASSERT_GT(stamps[1],stamps[0]);
      result.ms=double(stamps[1]-stamps[0])*1e-6;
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
    pose[12] = float(3 + k * 2);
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

TEST(Fold, Matrix) {
  bool timed = std::getenv("PLD_TIME_FOLD") != nullptr;
  auto opts=tk::options();
  opts.validation=!timed;
  PLD_GPU_OPEN(d, opts);
  if (timed) ASSERT_FALSE(d->validationState().on());
  else {
    ASSERT_TRUE(d->validationState().api);
    if(d->facts().backend==gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  }
  bench=true;
  std::vector<Runner> runners;
  for(U arm=0;arm<3;arm++) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_composite(r, arm);
  Component sink;
  sink.name = "pixels";
  sink.kind = gpu::SlotKind::Bytes;
  sink.memory = gpu::Memory::Readback;
  sink.record_bytes = 16;
  ASSERT_TRUE(r.add_form({"check.out", {sink}, "exact"}));
  fixture(r, View, "engine.view3d", {kY10, kIds, {}}, "csView");
  fixture(r, Overlay, "engine.overlay2d", {kOverlay, kIds, {}}, "csOverlay");
  fixture(r, Capture, "engine.encode", {"check.out", "", {{kPicture}}}, "csCapture");
  runners.push_back({*d, r.freeze(), {}});
  auto& runner=runners.back();
  std::string why;
  runner.pipelines = Pipelines::warm(*runner.registry, *d, nullptr, &why);
  ASSERT_TRUE(runner.pipelines) << why;
  }
  for(U w:{1920u,3840u}) for(bool local:{false,true}) {
    width=w; height=width*9/16;
    auto desc=scene_for(8,true,false,42);
    std::array<std::vector<double>,3> times;
    Output results[3];
    for(U j=0;j<(timed?15u:1u);++j) {
      for(U k=0;k<3;k++) {
        U arm=(j+(j<9?k:5-k))%3;
        ASSERT_NO_FATAL_FAILURE(runners[arm].run(*desc,8,"AgX",local,false,true,results[arm]));
        if(j>=3) times[arm].push_back(results[arm].ms);
      }
      for(U arm:{1u,2u}) {
        ASSERT_EQ(results[0].ids,results[arm].ids);
        ASSERT_EQ(std::memcmp(results[0].picture.data(),results[arm].picture.data(),width*height*16),0) << arm;
        ASSERT_EQ(results[arm].passes,arm==1?8u:5u);
        ASSERT_EQ(results[arm].scratch*2,results[0].scratch);
      }
      ASSERT_EQ(results[0].ids[10*width+3],42u);
      ASSERT_EQ(results[0].ids[10*width+4],43u);
    }
    for(U arm=0;arm<3;arm++){
      auto& t=times[arm];
      std::sort(t.begin(),t.end());
      printf("FOLD w=%u local=%u arm=%u passes=%u scratch=%.3f ms=%.5f exact\n",width,U(local),arm,
        results[arm].passes,double(results[arm].scratch)/1048576,timed?(t[5]+t[6])/2:0.);
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
