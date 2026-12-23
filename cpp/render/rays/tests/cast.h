// A frame's scene asked by rays, through the graph: what a shadow pass will be, with rays given one by one and what each
// met read back. For the tests and the timings of rays.h, on the trace device or a GPU.
#pragma once
#include <gtest/gtest.h>

#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/shaders/pld_rays_check_shaders.h"
#include "scratch.h"
#include "store.h"

namespace palladion::render::rays::test {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;

struct Ray {
  float from[3], least, to[3], most;  // where it starts, its direction, and the distances it looks between
  U mask, pad[3];
};
struct Hit {
  U draw;  // and one; 0: no opaque triangle
  float at;
  U layers;  // triangles that are not opaque before it
  float through;
};
static_assert(sizeof(Ray) == 48 && sizeof(Hit) == 16);

/// What the kernel is given, and what comes back.
struct Ask {
  std::vector<Ray> rays;
  std::vector<Hit> hits;
  std::map<U, std::vector<float>> streams;  // by draw: a formula surface's product (expr.streams.v1)
  // In place of `rays`, a picture of a ray to the scene and one to the light, not read back.
  U width = 0, height = 0;
  float corner[4]{}, across[4]{}, down[4]{}, eye[4]{}, light[4]{};
};

struct AskPush {
  A rays, alphas, hits;
  U n, pad;
  A scene;
};
struct ShadowPush {
  float corner[4], across[4], down[4], eye[4], light[4];
  A out;
  U width, height;
  A scene, pad;  // to the block's 16
};
static_assert(sizeof(AskPush) == check::push::check::gAsk::size && offsetof(AskPush, scene) == check::push::check::gAsk::offset::scene);
static_assert(sizeof(ShadowPush) == check::push::check::gShadow::size &&
              offsetof(ShadowPush, scene) == check::push::check::gShadow::offset::scene);

inline constexpr char kCast[] = "check.cast";

/// The kind that asks, and its one implementation, over the `ask` that is current when a frame is made.
inline void register_cast(Registry& r, std::shared_ptr<Ask> ask) {
  NodeKind k;
  k.id = kCast;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Ingest;
  PortDecl scene;
  scene.name = "scene", scene.structure = Structure::Records;
  PortDecl streams = scene;
  streams.name = "streams", streams.list = true;
  k.inputs = {scene, streams};
  ParamDecl camera;  // what a shadow pass's own values stand for: they are no part of the scene
  camera.name = "camera", camera.type = ParamType::U32;
  k.params = {camera};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  std::string why;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "nothing", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
  ASSERT_TRUE(r.add_form({"check.nothing", {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = kCast, i.id = "cast";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {"check.nothing", "", {{kSceneForm}, {exprnodes::kForm}}};
  const auto m = check::check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csAsk", "check.ask"}, gpu::ComputePipelineDesc{m, "csShadow", "check.shadow"}};
  i.exec.plan = [ask](std::span<const NodeShape> n, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    using enum gpu::Access;
    f.slots = {{"rays", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"alphas", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"hits"},
               {"back", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
    PassTemplate p;
    p.name = "ask";
    constexpr U on = gpu::kStageCompute;
    p.uses = {{SlotRef::own(0), Read, on}, {SlotRef::own(1), Read, on}, {SlotRef::own(2), Write, on}, {SlotRef::output(), Write, on},
              {SlotRef::input(0), Read, on}};
    f.passes.push_back(p);
    const auto copy = [&](SlotRef from, U to) {
      PassTemplate q;
      q.name = "back", q.kind = gpu::PassKind::Copy;
      q.uses = {{from, Read, gpu::kStageCopy}, {SlotRef::own(to), Write, gpu::kStageCopy}};
      f.passes.push_back(std::move(q));
    };
    copy(SlotRef::own(2), 3);
    for (U e = 0; e < n[0].inputs[1].size(); ++e) {
      f.slots.push_back({"stream", gpu::SlotKind::Bytes, gpu::Memory::Readback});
      copy(SlotRef::input(1, std::int32_t(e)), 4 + e);
    }
    return f;
  };
  i.exec.sizes = [ask](const SizeContext& c) {
    Sizes s;
    const A pixels = ask->width ? A(ask->width) * ask->height * 4 : 0;
    const auto& draws = regions::FrameContext::from(c.frame).description->scene3->draws;
    s.slots = {std::max<A>(ask->rays.size() * sizeof(Ray), 48), std::max<A>(draws.size() * 4, 4),
               std::max<A>(pixels, ask->rays.size() * sizeof(Hit)), std::max<A>(ask->rays.size() * sizeof(Hit), 4)};
    for (const scene::Draw3& d : draws)
      if (d.kind == scene::Draw3::Kind::Kernel && s.slots.size() < c.fragment.slots.size())
        s.slots.push_back(exprnodes::streams_layout(d.kernel.u_samples, d.kernel.v_samples, U(d.kernel.params.size() / d.kernel.leaf_count)).bytes());
    return s;
  };
  i.exec.cpu = [ask](const CpuContext& c) {
    if (!ask->rays.empty()) std::memcpy(c.stream[0].data(), ask->rays.data(), ask->rays.size() * sizeof(Ray));
    const auto& draws = regions::FrameContext::from(c.frame).description->scene3->draws;
    auto* alphas = reinterpret_cast<float*>(c.stream[1].data());
    for (std::size_t k = 0; k < draws.size(); ++k) alphas[k] = draws[k].material.base_color[3];
  };
  i.exec.record = [ask](RecordContext& c) {
    if (c.tmpl.kind == gpu::PassKind::Copy) {
      c.list.copy(c.pass, 0, 0, c.sizes.slots[c.tmpl.uses[1].slot.index]);
      return;
    }
    auto* e = c.open();
    if (!e) return;
    const auto at = [&](U u) { return c.uses[u].at(0); };
    if (ask->width) {
      ShadowPush p;
      std::memcpy(&p, ask->corner, 80);
      p.out = e->address(at(2)), p.width = ask->width, p.height = ask->height, p.scene = e->handle(at(4));
      e->dispatch(c.pipelines[1], &p, sizeof p, (p.width + 7) / 8, (p.height + 7) / 8);
    } else {
      const AskPush p{e->address(at(0)), e->address(at(1)), e->address(at(2)), U(ask->rays.size()), 0, e->handle(at(4))};
      e->dispatch(c.pipelines[0], &p, sizeof p, (p.n + 63) / 64);
    }
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kCast, gpu::DeviceClass::VulkanCore, {"cast"}, &why)) << why;
}

/// Picks a member of a group by its name, else the first.
struct Named final : Chooser {
  std::string name;
  U choose(std::string_view, std::string_view, std::span<const std::string> members) override {
    for (U k = 0; k < members.size(); ++k)
      if (members[k] == name) return k;
    return 0;
  }
};

/// A device with what stays on it from frame to frame: the pipelines, the meshes and the products.
struct World {
  gpu::Device& d;
  gpu::trace::TraceDevice* trace;  // null on a GPU
  std::shared_ptr<Ask> ask = std::make_shared<Ask>();
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
  view3d::TestStore store;
  LocalResolver resolver;
  LocalCapacityTable capacities;
  Named chooser;
  U steps;
  std::optional<ResolvedPreset> preset;
  std::shared_ptr<const schema::PresetSettingsT> settings;
  std::function<void(InstanceContext&)> change;  // of a frame's context
  /// Of the last frame: its instances, first attempt first, and each pass's name and nanoseconds where it was timed.
  std::vector<Instance> attempts;
  std::vector<std::pair<std::string, A>> times;

  World(gpu::Device& device, gpu::trace::TraceDevice* t, U shutter_steps)
      : d(device), trace(t), store(device), resolver(device, device.derivedBudget()), steps(shutter_steps) {}
  void open() {
    Registry r;
    register_engine_forms(r);
    register_graph_tuning(r);
    exprnodes::register_kind(r);
    exprnodes::register_tape(r);
    register_rays(r);
    ASSERT_NO_FATAL_FAILURE(register_cast(r, ask));
    std::string why;
    registry = r.freeze(&why);
    ASSERT_TRUE(registry) << why;
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    p->settings->shutter_steps = steps;
    settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);
    preset = resolve_preset(*p, *registry, d.deviceClass(), d.facts(), &why);
    ASSERT_TRUE(preset) << why;
    pipelines = Pipelines::warm(*registry, d, nullptr, &why);
    ASSERT_TRUE(pipelines) << why;
  }

  /// One frame: its scene for rays, asked with `ask`. `streams`: with each formula surface's product read back.
  void frame(const std::shared_ptr<const scene::FrameDescription>& desc, const regions::ResourceFn& resources,
             std::shared_ptr<const exprnodes::Package> formulas, U camera = 0, bool streams = false, U moments = kMoments) {
    attempts.clear(), times.clear();
    const auto casters = Casters::of(desc, steps, moments);
    ASSERT_TRUE(casters);
    GraphBuilder b(*registry);
    const NodeRef scene = add_scene(b, *casters);
    std::vector<Input> products;
    std::vector<U> streamed;
    if (streams)
      for (U k = 0; k < desc->scene3->draws.size(); ++k)
        if (const auto& draw = desc->scene3->draws[k]; draw.kind == scene::Draw3::Kind::Kernel)
          products.push_back(Input::of(b.add(kExprSurface, expr_surface_params(draw.kernel)))), streamed.push_back(k);
    b.picture(b.add(kCast, {Value::u32(camera)}, {{Input::of(scene)}, products}));
    auto built = b.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(lowered.plan) << lowered.error;

    std::vector<ir::Hash> named;
    std::map<U, U> place_of;
    for (const Casters::Part& p : casters->parts)
      if (p.mesh) place_of[p.draw] = U(named.size()), named.push_back(desc->scene3->draws[p.draw].mesh);
    std::shared_ptr<const loop::ResidentSet> residents;
    if (!named.empty()) residents = view3d::resident_meshes(store, named, resources);
    regions::Producers producers;
    producers.expressions = exprnodes::FrameData::make(*desc, std::move(formulas));
    producers.rays = std::make_shared<const FrameData>(casters, residents, [&](U draw) {
      const U place = residents->place(place_of.at(draw));
      return FrameData::Mesh{view3d::packed_mesh(residents->layout(place)), place};
    });
    const regions::FrameContext data(desc, *settings, resources, producers);

    InstanceContext ctx;
    ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get();
    ctx.registry = registry, ctx.preset = &*preset, ctx.resolver = &resolver, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = &d, ctx.frame = data.context(), ctx.chooser = &chooser;
    if (change) change(ctx);
    Instantiated inst = instantiate(ctx);
    for (U attempt = 0;; ++attempt) {
      ASSERT_TRUE(inst.instance) << inst.error;
      ASSERT_LT(attempt, 4u);
      attempts.push_back(std::move(*inst.instance));
      std::vector<UnitOutcome> outcomes;
      ASSERT_NO_FATAL_FAILURE(run(attempts.back(), ctx, streamed, outcomes));
      bool again = false;
      for (const UnitOutcome& u : outcomes) again |= cutoff(u).has_value();
      if (!again) break;
      for (const auto& [id, demand] : demanded(outcomes, attempts.back())) capacities.learn(id, demand);
      inst = retry(attempts.back(), outcomes, ctx);
    }
  }

  std::map<std::string, A> spent() const {  // nanoseconds by pass
    std::map<std::string, A> out;
    for (const auto& [name, ns] : times) out[name] += ns;
    return out;
  }

 private:
  static std::map<CapacityId, A> demanded(const std::vector<UnitOutcome>& outcomes, const Instance& inst) {
    std::map<CapacityId, A> out;
    for (const UnitOutcome& u : outcomes)
      for (const SegmentOutcome& s : u)
        for (U k = 0; k < s.verdict.count; ++k)
          out[inst.capacities[s.verdict.demands[k].first]] = std::max(out[inst.capacities[s.verdict.demands[k].first]], s.verdict.demands[k].second);
    return out;
  }

  void run(const Instance& inst, InstanceContext& ctx, const std::vector<U>& streamed, std::vector<UnitOutcome>& outcomes) {
    std::string why;
    std::vector<std::shared_ptr<gpu::Recording>> recordings;
    std::vector<std::uint8_t> bad(inst.units.size());
    for (U n = 0; n < inst.units.size(); ++n) {
      const Unit& unit = inst.units[n];
      outcomes.emplace_back(unit.graph.segments.size());
      if (std::ranges::any_of(unit.after, [&](U v) { return bad[v] != 0; })) {  // what it reads was not made
        for (SegmentOutcome& s : outcomes.back()) s.submitted = false;
        bad[n] = 1;
        continue;
      }
      auto a = view3d::testing::serial_admit(d, unit.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      ASSERT_TRUE(prepare(inst, n, *a.frame, ctx, &why)) << why;
      auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
      ASSERT_TRUE(record(inst, n, *rec, d, ctx, &why)) << why;
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent& event) {
        if (trace) {  // nothing was computed for a judge to read
          for (const auto& j : unit.judged) judged += j.segment == event.segment();
          return;
        }
        SegmentOutcome& o = outcomes[n][event.segment()];
        if (!unit.judged.empty()) o.verdict = judge(inst, n, event.segment(), *raw);
        if (o.verdict.reject) event.reject("to be made again");
        for (U s = 0; s < unit.slots.size(); ++s) {
          const SlotSite& site = unit.slots[s];
          if (unit.graph.slots[s].memory != gpu::Memory::Readback || site.role != SlotSite::Role::Own ||
              unit.graph.slots[s].kind != gpu::SlotKind::Bytes || inst.works[site.index].implementation != "cast")
            continue;
          const auto bytes = raw->readback(s);
          if (site.component == 3) {
            ask->hits.resize(ask->rays.size());
            if (!ask->hits.empty()) std::memcpy(ask->hits.data(), bytes.data(), ask->hits.size() * sizeof(Hit));
          } else {
            auto& to = ask->streams[streamed.at(site.component - 4)];
            to.resize(bytes.size() / 4);
            std::memcpy(to.data(), bytes.data(), bytes.size());
          }
        }
      });
      std::vector<gpu::SegmentRef> segs;
      for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
      const auto serial = d.submit(segs);
      ASSERT_NE(serial, 0u) << rec->refusal();
      if (trace) trace->completeAll();
      const auto done = d.wait(serial);
      for (SegmentOutcome& s : outcomes.back()) {
        s.outcome = done.outcome;
        if (s.verdict.retry) bad[n] = 1;
      }
      if (!bad[n]) ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
      if (ctx.time_each_dispatch || ctx.time_each_pass) read_times(unit, *rec);
      a.frame->release();
      d.reclaim();
    }
  }

  void read_times(const Unit& unit, gpu::Recording& rec) {
    std::optional<U> open;
    std::string name;
    for (U p = 0; p < unit.passes.size(); ++p) {
      if (unit.passes[p].kind != PassSite::Kind::Timestamp) {
        if (open && unit.passes[p].kind == PassSite::Kind::Work) name = unit.labels.passes.at(p);
      } else if (!open) {
        open = p;
      } else {
        const auto from = rec.timestamp(*open), to = rec.timestamp(p);
        ASSERT_TRUE(from && to && *from != gpu::kTimestampNotYet && *to != gpu::kTimestampNotYet && *from <= *to);
        times.push_back({name, *to - *from});
        open.reset();
      }
    }
  }

 public:
  U judged = 0;
};

}  // namespace palladion::render::rays::test
