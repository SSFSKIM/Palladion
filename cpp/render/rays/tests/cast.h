// A frame's scene asked by rays, through the graph: what a shadow pass will be, with rays given one by one and what each
// met read back. For the tests and the timings of rays.h, on the trace device or a GPU.
#pragma once
#include <gtest/gtest.h>

#include <chrono>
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
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/shapes.h"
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
  U draw;  // and one; 0: no opaque triangle. As the kernel gives it, an instance and a geometry: World::frame says which draw
  float at;
  U layers;  // triangles that are not opaque before it
  float through;
};
static_assert(sizeof(Ray) == 48 && sizeof(Hit) == 16);

/// What the kernel is given, and what comes back.
struct Ask {
  std::vector<Ray> rays;
  std::vector<Hit> hits;
  std::map<U, std::vector<float>> streams;  // by draw: a formula surface's own, of its node's product (expr.streams.v1)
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

inline constexpr char kCast[] = "check.cast", kHits[] = "check.out.hits";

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
  PortDecl beside = scene;  // others of the frame, which nothing here asks
  beside.name = "beside", beside.list = true;
  k.inputs = {scene, streams, beside};
  ParamDecl camera;  // what a shadow pass's own values stand for: they are no part of the scene
  camera.name = "camera", camera.type = ParamType::U32;
  k.params = {camera};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  std::string why;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "hits", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
  ASSERT_TRUE(r.add_form({"check.hits", {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = kCast, i.id = "cast";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {"check.hits", "", {{kSceneForm}, {exprnodes::kForm}, {kSceneForm}}};
  const auto m = check::check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csAsk", "check.ask"}, gpu::ComputePipelineDesc{m, "csShadow", "check.shadow"}};
  i.exec.plan = [ask](std::span<const NodeShape> n, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    using enum gpu::Access;
    f.slots = {{"rays", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"alphas", gpu::SlotKind::Bytes, gpu::Memory::Stream},
               {"back", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
    PassTemplate p;
    p.name = "ask";
    constexpr U on = gpu::kStageCompute;
    p.uses = {{SlotRef::own(0), Read, on}, {SlotRef::own(1), Read, on}, {SlotRef::output(), Write, on}, {SlotRef::input(0), Read, on}};
    for (U e = 0; e < n[0].inputs[2].size(); ++e) p.uses.push_back({SlotRef::input(2, std::int32_t(e)), Read, on});
    // A Mac's bound on one dispatch wants a figure; of rays on an M2 Pro, some hundreds of ns each.
    if (pc.device_class == gpu::DeviceClass::AppleTile) p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    f.passes.push_back(p);
    const auto copy = [&](SlotRef from, U to) {
      PassTemplate q;
      q.name = "back", q.kind = gpu::PassKind::Copy;
      q.uses = {{from, Read, gpu::kStageCopy}, {SlotRef::own(to), Write, gpu::kStageCopy}};
      f.passes.push_back(std::move(q));
    };
    copy(SlotRef::output(), 2);
    for (U e = 0; e < n[0].inputs[1].size(); ++e) {
      f.slots.push_back({"stream", gpu::SlotKind::Bytes, gpu::Memory::Readback});
      copy(SlotRef::input(1, std::int32_t(e)), 3 + e);
    }
    return f;
  };
  i.exec.outputs = [ask](const SizeContext&) {
    return std::vector<std::vector<A>>{{std::max<A>({ask->width ? A(ask->width) * ask->height * 4 : 0, ask->rays.size() * sizeof(Hit), 4})}};
  };
  i.exec.sizes = [ask](const SizeContext& c) {
    Sizes s;
    const auto& scene = *regions::FrameContext::from(c.frame).description->scene3;
    s.slots = {std::max<A>(ask->rays.size() * sizeof(Ray), 48), std::max<A>(A(scene.draw_count) * 4, 4),
               std::max<A>(ask->rays.size() * sizeof(Hit), 4)};
    for (const exprnodes::Group& g : exprnodes::groups_of(*regions::FrameContext::from(c.frame).description->scene3))
      if (s.slots.size() < c.fragment.slots.size()) s.slots.push_back(g.bytes);
    return s;
  };
  i.exec.cpu = [ask](const CpuContext& c) {
    if (!ask->rays.empty()) std::memcpy(c.stream[0].data(), ask->rays.data(), ask->rays.size() * sizeof(Ray));
    const auto& scene = *regions::FrameContext::from(c.frame).description->scene3;
    auto* alphas = reinterpret_cast<float*>(c.stream[1].data());
    scene.each_draw([&](U k, const scene::Draw3& d) { alphas[k] = d.material.base_color[3]; });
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
      p.out = e->address(at(2)), p.width = ask->width, p.height = ask->height, p.scene = e->handle(at(3));
      e->dispatch(c.pipelines[1], &p, sizeof p, (p.width + 7) / 8, (p.height + 7) / 8);
    } else {
      const AskPush p{e->address(at(0)), e->address(at(1)), e->address(at(2)), U(ask->rays.size()), 0, e->handle(at(3))};
      e->dispatch(c.pipelines[0], &p, sizeof p, (p.n + 63) / 64);
    }
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
    ASSERT_TRUE(r.prefer(kCast, cls, {"cast"}, &why)) << why;

  NodeKind out;  // the hits as a frame's output, for the frame loop
  out.id = kHits, out.stage = Stage::Output, out.conversion = Conversion::OutputEncode;
  PortDecl picture;
  picture.name = "picture", picture.domain = Domain::DisplayLinear;
  out.inputs = {picture};
  out.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, raster});
  ASSERT_TRUE(r.add_kind(std::move(out), &why)) << why;
  c.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({"check.back", {c}, ""}, &why)) << why;
  Implementation b;
  b.kind = kHits, b.id = "hits";
  b.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  b.forms = {"check.back", "", {{"check.hits"}}};
  b.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "back", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  b.exec.outputs = [ask](const SizeContext&) { return std::vector<std::vector<A>>{{ask->rays.size() * sizeof(Hit)}}; };
  b.exec.record = [ask](RecordContext& c) { c.list.copy(c.pass, 0, 0, ask->rays.size() * sizeof(Hit)); };
  ASSERT_TRUE(r.add_implementation(std::move(b), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
    ASSERT_TRUE(r.prefer(kHits, cls, {"hits"}, &why)) << why;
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
  std::function<void(Registry&)> also;           // registers more, before open
  std::string asker = kCast;                     // the kind that asks the scene
  std::shared_ptr<const rows::Package> tables;   // of the frames' copies
  std::shared_ptr<const ir::Blobs> blobs;        // of the frames' meshes whose points are data over time
  bool ids = false;                              // with an ids root on it
  bool apart = false;                            // and what isn't opaque in a scene by itself, which nothing asks
  // A graph of the test's own, without the scene for rays or who asks it: its picture, what its nodes read of the frame, and
  // what an implementation called "cast" has read back into each of its slots.
  std::function<NodeRef(GraphBuilder&)> picture;
  std::function<void(regions::Producers&)> produce;
  std::function<void(U slot, std::span<const std::byte>)> back;
  /// Of the last frame: its instances, first attempt first, and each pass's name and nanoseconds where it was timed.
  std::vector<Instance> attempts;
  std::vector<std::pair<std::string, A>> times;
  double prepared = 0, recorded = 0;  // milliseconds of this thread, over the attempts

  World(gpu::Device& device, gpu::trace::TraceDevice* t, U shutter_steps)
      : d(device), trace(t), store(device), resolver(device, device.derivedBudget()), steps(shutter_steps) {}
  void open() {
    Registry r;
    register_engine_forms(r);
    register_graph_tuning(r);
    exprnodes::register_kind(r);
    exprnodes::register_tape(r);
    shapes::register_kind(r), shapes::register_shapes(r);
    register_rays(r);
    ASSERT_NO_FATAL_FAILURE(register_cast(r, ask));
    if (also) also(r);
    std::string why;
    registry = r.freeze(&why);
    ASSERT_TRUE(registry) << why;
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    p->settings->shutter_steps = steps;
    settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);
    preset = resolve_preset(*p, *registry, d.deviceClass(), d.facts(), &why);
    ASSERT_TRUE(preset) << why;
    pipelines = Pipelines::begin(*registry, d, nullptr, &why, 0);
    ASSERT_TRUE(pipelines) << why;
  }

  /// What a frame is made of: its scene for rays, asked with `ask`.
  struct Made {
    std::shared_ptr<const Graph> graph;
    std::shared_ptr<const Canonical> canonical;
    std::shared_ptr<const Plan> plan;
    std::shared_ptr<const loop::ResidentSet> residents;
    std::shared_ptr<const regions::FrameContext> context;
    std::vector<exprnodes::Group> streamed;  // the surfaces whose streams are read back
    std::shared_ptr<const Casters> casters;
  };
  void make(Made& m, loop::ResidentStore& meshes, const std::shared_ptr<const scene::FrameDescription>& desc,
            const regions::ResourceFn& resources, std::shared_ptr<const exprnodes::Package> formulas, U camera, bool streams, U moments,
            bool output = false) const {
    const auto lowered = [&](GraphBuilder& b) {
      auto built = b.build();
      ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
      m.graph = std::make_shared<const Graph>(std::move(*built.graph));
      m.canonical = std::make_shared<const Canonical>(canonical(*m.graph));
      Lowered plan = lower(m.canonical->shape, *preset, *registry);
      ASSERT_TRUE(plan.plan) << plan.error;
      m.plan = plan.plan;
    };
    if (picture) {
      GraphBuilder b(*registry);
      b.picture(picture(b));
      ASSERT_NO_FATAL_FAILURE(lowered(b));
      regions::Producers producers;
      producers.expressions = exprnodes::FrameData::make(*desc, std::move(formulas));
      produce(producers);
      m.context = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
      return;
    }
    Casters::Choice choice;
    choice.bytes = [&](const ir::Hash& mesh) { return resources(mesh).size(); };
    if (apart) choice.kind = Casters::Kind::Opaque;
    const auto casters = Casters::of(desc, steps, moments, choice);
    ASSERT_TRUE(casters);
    choice.kind = Casters::Kind::Translucent;
    const auto rest = apart ? Casters::of(desc, steps, moments, choice) : nullptr;
    m.casters = casters;
    GraphBuilder b(*registry);
    const NodeRef scene = add_scene(b, *casters);
    std::vector<Input> products;
    if (streams) products = formula_surfaces(b, *desc->scene3), m.streamed = exprnodes::groups_of(*desc->scene3);
    const NodeRef cast = b.add(asker, {Value::u32(camera)}, {{Input::of(scene)}, products, rest ? std::vector{Input::of(add_scene(b, *rest))} : std::vector<Input>{}});
    b.picture(cast);
    if (ids) b.root(RootKind::Ids, cast);
    if (output) b.root(RootKind::Output, b.add(kHits, {}, {{Input::of(cast)}}));
    ASSERT_NO_FATAL_FAILURE(lowered(b));

    std::vector<ir::Hash> named;
    std::map<U, U> place_of;
    const auto scenes = rest ? std::vector{casters, rest} : std::vector{casters};
    for (const auto& s : scenes)
      for (const Casters::Part& p : s->parts)
        for (U k = 0; p.mesh && k <= p.more.size(); ++k) place_of[p.draw_of(k)] = U(named.size()), named.push_back(desc->scene3->draw(p.draw_of(k)).mesh);
    if (!named.empty()) m.residents = view3d::resident_meshes(meshes, named, resources);
    regions::Producers producers;
    const scene::Scene3* const all = desc->scene3.get();
    if (auto samples = shapes::Residents::of(meshes, {&all, 1}, resources, blobs, true)) {
      const std::shared_ptr<const loop::ResidentSet> both[] = {m.residents, samples->set()};
      m.residents = meshes.join(both);
      producers.shapes = shapes::FrameData::make(*all, std::move(samples));
    }
    if (const auto works = rows::works_of(*desc->scene3); !works.empty()) {
      auto held = std::make_shared<rows::Residents>(works, desc);
      held->found(meshes.request(held->requests()), 0);
      producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{tables, works, std::move(held)});
    }
    producers.expressions = exprnodes::FrameData::make(*desc, std::move(formulas));
    producers.rays = std::make_shared<const FrameData>(scenes, m.residents, [&](U draw) {
      const U place = m.residents->place(place_of.at(draw));
      return FrameData::Mesh{view3d::packed_mesh(m.residents->layout(place)), place};
    });
    m.context = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
  }

  /// One frame. `streams`: with each formula surface's product read back.
  void frame(const std::shared_ptr<const scene::FrameDescription>& desc, const regions::ResourceFn& resources,
             std::shared_ptr<const exprnodes::Package> formulas, U camera = 0, bool streams = false, U moments = kMoments) {
    attempts.clear(), times.clear(), prepared = recorded = 0;
    Made m;
    ASSERT_NO_FATAL_FAILURE(make(m, store, desc, resources, std::move(formulas), camera, streams, moments));
    InstanceContext ctx;
    ctx.graph = m.graph.get(), ctx.canonical = m.canonical.get(), ctx.plan = m.plan.get();
    ctx.registry = registry, ctx.preset = &*preset, ctx.resolver = &resolver, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = &d, ctx.frame = m.context->context(), ctx.chooser = &chooser;
    if (change) change(ctx);
    Instantiated inst = instantiate(ctx);
    for (U attempt = 0;; ++attempt) {
      ASSERT_TRUE(inst.instance) << inst.error;
      ASSERT_LT(attempt, 4u);
      attempts.push_back(std::move(*inst.instance));
      std::vector<UnitOutcome> outcomes;
      ASSERT_NO_FATAL_FAILURE(run(attempts.back(), ctx, m.streamed, outcomes));
      bool again = false;
      for (const UnitOutcome& u : outcomes) again |= cutoff(u).has_value();
      if (!again) {
        // As a loop does: of what is a node's own, its frame's need is what it takes (Fragment::node_capacities).
        for (const UnitOutcome& u : outcomes)
          for (const SegmentOutcome& s : u)
            for (const auto& [c, need] : s.verdict.needs)
              if (const CapacityId& id = attempts.back().capacities[c]; !id.node.is_zero()) capacities.learn(id, need);
        break;
      }
      for (const auto& [id, demand] : demanded(outcomes, attempts.back())) capacities.learn(id, demand);
      inst = retry(attempts.back(), outcomes, ctx);
    }
    if (!m.casters) return;
    std::map<U, const Casters::Part*> parts;  // by an instance's index
    const auto part = [&](const auto& p) { parts[p.index & 0xFFFFFF] = &m.casters->parts[m.casters->structures[p.what & 0xFFFFFF].part]; };
    std::ranges::for_each(m.casters->placed, part), std::ranges::for_each(m.casters->copies, part);
    for (Hit& h : ask->hits)
      if (h.draw && parts.at((h.draw & 0xFFFF) - 1)->draw == (h.draw & 0xFFFF) - 1) h.draw = parts.at((h.draw & 0xFFFF) - 1)->draw_of(h.draw >> 16) + 1;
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
        for (const auto& [c, demand] : s.verdict.demands) out[inst.capacities[c]] = std::max(out[inst.capacities[c]], demand);
    return out;
  }

  void run(const Instance& inst, InstanceContext& ctx, const std::vector<exprnodes::Group>& streamed, std::vector<UnitOutcome>& outcomes) {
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
      const auto t0 = std::chrono::steady_clock::now();
      ASSERT_TRUE(prepare(inst, n, *a.frame, ctx, &why)) << why;
      const auto t1 = std::chrono::steady_clock::now();
      auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
      ASSERT_TRUE(record(inst, n, *rec, d, ctx, &why)) << why;
      prepared += std::chrono::duration<double, std::milli>(t1 - t0).count();
      recorded += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent& event) {
        if (trace) {  // nothing was computed for a judge to read
          for (const auto& j : unit.judged) judged += j.segment == event.segment();
          return;
        }
        if (event.completion().outcome != gpu::Outcome::Completed) return;  // said below; there is nothing to read
        SegmentOutcome& o = outcomes[n][event.segment()];
        if (!unit.judged.empty()) o.verdict = judge(inst, n, event.segment(), *raw);
        if (o.verdict.reject) event.reject("to be made again");
        for (U s = 0; s < unit.slots.size(); ++s) {
          const SlotSite& site = unit.slots[s];
          if (unit.graph.slots[s].memory != gpu::Memory::Readback || site.role != SlotSite::Role::Own ||
              unit.graph.slots[s].kind != gpu::SlotKind::Bytes || inst.works[site.index].implementation != "cast")
            continue;
          const auto bytes = raw->readback(s);
          if (back) {
            back(site.component, bytes);
          } else if (site.component == 2) {
            ask->hits.resize(ask->rays.size());
            if (!ask->hits.empty()) std::memcpy(ask->hits.data(), bytes.data(), ask->hits.size() * sizeof(Hit));
          } else {
            for (const exprnodes::Member& m : streamed.at(site.component - 3).members) {
              auto& to = ask->streams[m.draw];
              to.resize(m.layout.bytes() / 4);
              std::memcpy(to.data(), bytes.data() + m.offset, m.layout.bytes());
            }
          }
        }
      });
      std::vector<gpu::SegmentRef> segs;
      for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
      const auto serial = d.submit(segs);
      ASSERT_NE(serial, 0u) << rec->refusal();
      if (trace) trace->completeAll();
      gpu::Outcome outcome = gpu::Outcome::Completed;
      std::string what;
      try {
        (void)d.wait(serial);
      } catch (const gpu::SubmissionFailed& e) {  // a rejected segment's too
        outcome = e.outcome, what = e.what();
      }
      for (SegmentOutcome& s : outcomes.back()) {
        s.outcome = outcome;
        if (s.verdict.retry) bad[n] = 1;
      }
      if (!bad[n]) ASSERT_EQ(outcome, gpu::Outcome::Completed) << what;
      if (outcome == gpu::Outcome::Completed && (ctx.time_each_dispatch || ctx.time_each_pass)) read_times(unit, *rec);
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
        ASSERT_TRUE(from && to && *from != gpu::kTimestampNotYet && *to != gpu::kTimestampNotYet && *from <= *to) << name << ": " << from.value_or(0) << " to " << to.value_or(0);
        times.push_back({name, *to - *from});
        open.reset();
      }
    }
  }

 public:
  U judged = 0;
};

}  // namespace palladion::render::rays::test
