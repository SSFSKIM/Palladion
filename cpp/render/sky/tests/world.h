// A small frame's light from all round through the graph, read back as numbers: its key views, its surfaces and what of a
// sky and a fill arrives at each pixel's nearest, on a GPU with rays.
#pragma once
#include <cmath>
#include <functional>

#include "palladion/gpu/testkit.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/sky/mirror.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_sky_check_shaders.h"
#include "raster_frames.h"
#include "some.h"

namespace palladion::render::sky::test {
using namespace graph;
using view3d::raster_test::A;
using view3d::raster_test::U;

inline constexpr char kRead[] = "check.read_around", kRow[] = "check.around";

/// What arrives of the light from overhead, from the horizon and from the ground, and of a fill.
using Arrives = std::array<float, 4>;
/// And where the surface is open: parts.slang's Opens.
using Opens = std::array<float, 8>;
inline float of_half(std::uint16_t h) {
  const int e = h >> 10 & 31, m = h & 1023;
  const float v = e ? std::ldexp(float(1024 + m), e - 25) : std::ldexp(float(m), -24);
  return h >> 15 ? -v : v;
}

struct ReadBackPush {  // shaders/sky/read_back.slang
  A light, a, b;
  U width, height;
  A knots, from, open_a, open_b;
};
static_assert(sizeof(ReadBackPush) == check::push::read_back::g::size);

inline void register_reader(Registry& r) {
  std::string why;
  NodeKind k;
  k.id = kRead;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Ingest;
  PortDecl in;
  in.name = "around";
  k.inputs = {in};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component words;
  words.name = "halves", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 8, words.memory = gpu::Memory::Readback;
  Component a = words, b;
  a.name = "open";
  b = a, b.name = "open 2";
  ASSERT_TRUE(r.add_form({kRow, {words, a, b}, ""}, &why)) << why;
  Implementation i;
  i.kind = kRead, i.id = "read";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {kRow, "", {{view3d::kAroundForm, view3d::kKnottedForm}}};
  i.exec.modules = {check::read_back()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csReadBack", "check.read_around"}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "read back";
    if (rays::parts::held(pc.device_class)) p.cost = Cost{Cost::Fs::fs(20'000'000'000), {}, {}, 4096};  // not what it takes
    for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB})
      p.uses.push_back({SlotRef::output(Port::Main, part), gpu::Access::Write, gpu::kStageCompute}), p.uses.push_back({SlotRef::input(0, 0, part), gpu::Access::Read, gpu::kStageCompute});
    if (nodes.front().inputs[0][0].form == view3d::kKnottedForm) p.uses.push_back({SlotRef::input(0, 0, view3d::AroundKnots), gpu::Access::Read, gpu::kStageCompute});
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{A(c.width) * c.height * 8, A(c.width) * c.height * 8, A(c.width) * c.height * 8}}; };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    ReadBackPush p{};
    p.light = e->address(c.uses[0].at(0)), p.a = e->address(c.uses[2].at(0)), p.b = e->address(c.uses[4].at(0));
    p.from = e->handle(c.uses[1].at(0)), p.open_a = e->handle(c.uses[3].at(0)), p.open_b = e->handle(c.uses[5].at(0));
    p.width = c.width, p.height = c.height;
    if (c.uses.size() > 6) p.knots = e->address(c.uses[6].at(0));
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer(kRead, cls, {"read"}, &why)) << why;
}

/// Runs an instance's units one after another. `out` gets what its outputs wrote for the CPU, one after another; `again`: something was
/// larger than its room, which `capacities` has learned. `times`, where the context asks for them: each pass's name and
/// nanoseconds. `why`: what each verdict that asked for the frame again demanded, by kind and capacity. `said`: the words that
/// each node's report came back with. `span`: nanoseconds from the first timed pass's begin to the last one's end, of each unit, added
/// up; less than the sum of `times` where passes run together.
inline void run(gpu::Device& d, const Instance& inst, InstanceContext& ctx, CapacityTable& capacities, std::vector<std::uint8_t>& out, bool& again,
                std::vector<std::pair<std::string, A>>* times = nullptr, std::map<std::string, U>* why = nullptr,
                std::map<std::string, std::vector<U>>* said = nullptr, A* span = nullptr, A* gpu = nullptr) {
  std::string error;
  if (span) *span = 0;
  for (U n = 0; n < inst.units.size() && !again; ++n) {
    const Unit& unit = inst.units[n];
    auto a = view3d::testing::serial_admit(d, unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(inst, n, *a.frame, ctx, &error)) << error;
    auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    ASSERT_TRUE(record(inst, n, *rec, d, ctx, &error)) << error;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent& event) {
      if (event.completion().outcome != gpu::Outcome::Completed) return;  // there is nothing to read then, and the wait says why
      for (const auto& j : unit.judged)
        if (j.segment == event.segment()) {
          const auto v = judge(inst, n, event.segment(), *raw);
          again |= v.retry;
          if (why) for (const auto& [c, demand] : v.demands) ++(*why)[inst.capacities[c].kind + "." + inst.capacities[c].role + " " + std::to_string(demand)];
          for (const auto& [c, demand] : v.demands) capacities.learn(inst.capacities[c], demand);
        }
      for (U s = 0; s < unit.slots.size(); ++s) {
        if (unit.graph.slots[s].memory != gpu::Memory::Readback || (unit.slots[s].role != SlotSite::Role::Product && !said)) continue;
        const auto bytes = raw->readback(s);
        if (unit.slots[s].role != SlotSite::Role::Product) {
          const auto* words = reinterpret_cast<const U*>(bytes.data());
          if (!bytes.empty()) (*said)[unit.labels.slots.at(s)].assign(words, words + bytes.size() / 4);
          continue;
        }
        const auto* at = reinterpret_cast<const std::uint8_t*>(bytes.data());
        if (!bytes.empty()) out.insert(out.end(), at, at + bytes.size());
      }
    });
    std::vector<gpu::SegmentRef> segs;
    for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
    const auto serial = d.submit(segs);
    ASSERT_NE(serial, 0u) << rec->refusal();
    const gpu::Completion done = d.wait(serial);
    ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what << "; " << rec->refusal();
    if (gpu && done.gpuEndNs > done.gpuStartNs) *gpu += done.gpuEndNs - done.gpuStartNs;
    std::optional<U> open;
    std::string name;
    A begun = ~A(0), ended = 0;
    for (U p = 0; times && p < unit.passes.size(); ++p) {
      if (unit.passes[p].kind != PassSite::Kind::Timestamp) {
        if (open && unit.passes[p].kind == PassSite::Kind::Work) name = unit.labels.passes.at(p);
      } else if (!open) {
        open = p;
      } else {
        const auto from = rec->timestamp(*open), to = rec->timestamp(p);
        if (from && to && *from != gpu::kTimestampNotYet && *to != gpu::kTimestampNotYet && *from <= *to)
          times->emplace_back(name, *to - *from), begun = std::min(begun, A(*from)), ended = std::max(ended, A(*to));
        open.reset();
      }
    }
    if (span && begun < ended) *span += ended - begun;
    a.frame->release();
    d.reclaim();
  }
}

struct World {
  gpu::Device& d;
  std::string group{};  // the engine's own where empty
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
  view3d::TestStore store;
  LocalCapacityTable capacities;
  KeptViews kept;
  U width = 320, height = 180, steps = 1, step = 0;
  bool whole = false;
  bool front = false;  // of the nearest see-through surfaces that fade, in place of the opaque ones
  bool goes_on = false, as_key = false;  // the light is a second node's, which has the first one's (as one that is kept, or as a key's)
  U asked = 0, asked_side = 1;           // and asks for one in so many squares of so many pixels
  U room = 0;  // where not 0, what each capacity begins with
  U attempts = 0;

  explicit World(gpu::Device& device) : d(device), store(device) {
    Registry r;
    register_today_kinds(r);
    exprnodes::register_kind(r);
    exprnodes::register_tape(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    view3d::register_surfaces_kind(r), view3d::register_surfaces(r);
    view3d::register_lit_kind(r);
    rays::register_rays(r);
    view3d::register_key_surfaces(r);
    register_sky(r), register_mirror(r);
    register_reader(r), register_some_kept(r);
    std::string why;
    registry = r.freeze(&why);
    EXPECT_TRUE(registry) << why;
    pipelines = Pipelines::begin(*registry, d, nullptr, &why, 0);
    EXPECT_TRUE(pipelines) << why;
  }

  void operator()(const std::shared_ptr<const scene::FrameDescription>& desc, const regions::ResourceFn& resources, std::vector<Arrives>& out,
                  std::vector<Opens>* opens = nullptr) {
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    p->settings->output_width = width, p->settings->output_height = height;
    p->settings->shutter_steps = steps, p->settings->samples_3d = 4;
    for (auto& line : p->class_preferences)
      if (!group.empty() && (line->node == kSkyLight || line->node == kSkyNow || line->node == kKeyLight)) line->implementations = {group};
    std::string why;
    const auto preset = resolve_preset(*p, *registry, d.deviceClass(), d.facts(), &why);
    ASSERT_TRUE(preset) << why;
    const auto settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);

    Lit lit = Lit::of(desc, *preset, {});
    GraphBuilder b(*registry);
    Params what{Value::of(desc->view->hash), Value::of(desc->scene3->hash), Value::u32(step)};
    if (front) what.push_back(Value::u32(0));
    const auto surfaces = b.add(front ? view3d::kFrontSurfaces : view3d::kSurfaces, std::move(what), {{}});
    auto light = lit.add(b, surfaces, step, whole, 1, front);
    ASSERT_TRUE(light);
    if (goes_on) {
      const auto most = b.add(kSomeKept, {Value::u32(asked), Value::u32(asked_side)}, {{Input::of(surfaces)}, {Input::of(*light)}});
      light = lit.add(b, surfaces, step, whole, 1, false, nullptr, {}, Lit::Goes{most, U(view3d::share_nodes(*desc->scene3).size()), as_key});
      ASSERT_TRUE(light);
    }
    b.picture(b.add(kRead, {}, {{Input::of(*light)}}));
    const auto built = b.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).message;
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(lowered.plan) << lowered.error;
    regions::Producers producers;
    const auto view = std::make_shared<const view3d::FrameData>(desc, *settings, resources, store);
    producers.view = view;
    const regions::FrameContext data(desc, *settings, resources, producers);
    const auto others = lit.contexts(*built.graph, view, resources, {}, nullptr, nullptr, nullptr, kept);
    InstanceContext ctx;
    ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get();
    ctx.registry = registry, ctx.preset = &*preset, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = &d, ctx.frame = data.context();
    ctx.node_frame = [&](const ir::Hash& node) -> const void* {
      const auto it = others.find(node);
      return it == others.end() ? nullptr : it->second->context();
    };
    if (room) {
      LocalResolver resolver(d, d.derivedBudget());
      ctx.resolver = &resolver;
      const Instantiated first = instantiate(ctx);
      ASSERT_TRUE(first.instance) << first.error;
      for (const auto& c : first.instance->capacities) capacities.learn(c, room);
    }
    for (attempts = 1;; ++attempts) {
      ASSERT_LT(attempts, 9u);
      LocalResolver resolver(d, d.derivedBudget());  // what an attempt that fell short made is not kept
      ctx.resolver = &resolver;
      Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << made.error;
      std::vector<std::uint8_t> bytes;
      bool again = false;
      ASSERT_NO_FATAL_FAILURE(run(d, *made.instance, ctx, capacities, bytes, again));
      if (again) continue;
      const std::size_t pixels = std::size_t(width) * height;
      ASSERT_EQ(bytes.size(), pixels * 24);
      out.resize(pixels);
      const auto* h = reinterpret_cast<const std::uint16_t*>(bytes.data());
      for (std::size_t k = 0; k < 4 * out.size(); ++k) out[k / 4][k % 4] = of_half(h[k]);
      if (!opens) return;
      opens->resize(pixels);
      for (std::size_t k = 0; k < pixels; ++k)
        for (U c = 0; c < 8; ++c) (*opens)[k][c] = of_half(h[4 * (pixels * (1 + c / 4) + k) + c % 4]);
      return;
    }
  }

};

}  // namespace palladion::render::sky::test
