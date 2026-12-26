// The members of the composite's identity group on W-3d's frame 317 at eight steps: equal words, and their times.
// The first member keeps one view and writes its run out after every step; the other folds all eight in one pass and
// needs them all at once. Under the moving camera every tile folds. Under a fixed one, only models moving, both pass
// over the tiles where nothing moves and are granted views drawn in part, all but those each wants whole.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <optional>
#include <string>

#include "cold.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"
#include "palladion/shaders/pld_regions_check_shaders.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"
#include "scratch.h"
#include "store.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using A = std::uint64_t;

struct SinkArgs {
  A overlay, entities, pixels;
  U w, h, first_row, rows;
  A out_id, picture;
};
static_assert(sizeof(SinkArgs) == check::push::control::g::size);

// A reader for the picture, so nothing upstream is dropped. It writes 20 bytes a pixel to device
// memory, where a real encode writes 1.5 to 4: read its time as a bound, and never as the fold's.
// No opening pick: its 4 bytes a pixel cross to the host, which no plain render asks for.
void register_sink(Registry& r, bool capture) {
  Component rgba;
  rgba.name = "rgba";
  rgba.kind = gpu::SlotKind::Bytes;
  rgba.record_bytes = 20;
  if (capture) rgba.memory = gpu::Memory::Readback;
  std::string why;
  ASSERT_TRUE(r.add_form({"onestep.sink", {rgba}, "exact"}, &why)) << why;
  Implementation i;
  i.kind = output_kind_id(OutputKind::Rgba8);
  i.id = "onestep.sink";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {"onestep.sink", "", {{regions::kPicture}}};
  i.exec.modules = {check::control()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{check::control(), "csEncode", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "sink";
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(1'000'000)}}};
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    f.passes.push_back(p);
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.counts = {{"pixels", A(c.width) * c.height, c.width}};
    return s;
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const SinkArgs push{0, 0, e->address(c.uses[1][0]), c.width, c.height, 0, c.height, 0, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines.front(), &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
}

// A screen overlay with ink in a few columns and rows. Where it changes, every other step adds a flash at two pixels.
void register_overlay(Registry& r, const scene::FrameDescription& desc) {
  Implementation i;
  i.kind = "engine.overlay2d";
  i.id = "foldgroup.overlay";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kOverlay, kIds, {}};
  const auto module = regions::check::input_check();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csOverlay", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "overlay";
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(200'000)}}};
    p.uses = {{SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    f.passes.push_back(p);
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.counts = {{"pixels", A(c.width) * c.height, c.width}};
    return s;
  };
  i.exec.record = [&desc](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const auto key = c.nodes.front()->params[0].hash;
    const auto step = std::ranges::find_if(desc.overlay, [&](const auto& o) { return o->hash == key; }) - desc.overlay.begin();
    struct { A records; U w, h, id, opaque; A tiles, entity; } push{e->address(c.uses[0][0]), c.width, c.height, 0, step % 2 ? 2u : 0u, 0, 0};
    e->dispatch(c.pipelines.front(), &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  std::string why;
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
}

struct Shot {
  const char* name;
  bool fixed_camera = false, transparent = false, ink = false;
  U from = 0, to = 0;  // of the still opaque draws, those that move too
};

std::shared_ptr<const scene::FrameDescription> describe(const perf::w3d::Workload& w, const Shot& shot) {
  const auto bytes = w.snapshot(317);
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  if (shot.fixed_camera) {
    snap->view->steps.resize(1);
    for (auto& card : snap->tier1->cards) card->plane.resize(1);
  }
  for (U at = 0; auto& draw : snap->tier1->draws) {
    if (draw->translucent || draw->model.size() != 1) continue;
    if (const U i = at++; i < shot.from || i >= shot.to) continue;
    std::array<float, 16> m;
    for (U i = 0; i < 16; ++i) m[i] = draw->model.front().m()->Get(i);
    draw->model.clear();
    for (U k = 0; k < 8; ++k, m[12] += .01f) draw->model.push_back(schema::Mat4f(::flatbuffers::span<const float, 16>(m)));
  }
  if (!shot.ink) {
    snap->overlay->steps.resize(1);
    snap->overlay->steps.front()->draws.clear();
  }
  if (!shot.transparent) {
    std::erase_if(snap->tier1->draws, [](const auto& d) { return d->translucent; });
    snap->tier1->cards.clear();
  }
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  ir::Diagnostics diagnostics;
  return scene::describe_snapshot(std::span(fb.GetBufferPointer(), fb.GetSize()), diagnostics);
}

struct Arm {
  const char* name;
  U views = 1;  // the steps that each of the fold's passes adds
  bool bounded = false;  // told where the view moves
  TileResolve tiles = TileResolve::Never;  // of its granted views
  U fill = 0;         // InstanceContext::lifetime_fill
  bool drop = false;  // its views leave out the first tile of their list
};

void register_views(Registry& r, const Arm& arm) {
  ensure_surface_forms(r);
  coverage2d::ensure_layer_form(r);
  Registry source = r;
  Registry& to = arm.drop ? source : r;
  register_view3d(to, ViewStorage::Recyclable, CountLinks::Granted, arm.tiles);
  if (!arm.drop) return;
  std::string error;
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d") continue;
    auto copy = *item;
    copy.exec.cpu = [prepare = copy.exec.cpu](const CpuContext& c) {
      prepare(c);
      const auto list = c.stream[0].subspan(sizeof(StepUniforms));  // slot zero is the step's
      if (list.empty()) throw std::logic_error("no list of tiles to shorten");
      std::memset(list.data(), 0xff, sizeof(U));
    };
    ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
  }
  for (auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
    ASSERT_TRUE(r.prefer("engine.view3d", cls, {view_implementation(cls, CountLinks::Granted)}, &error)) << error;
}

struct Pick final : Chooser {
  std::string id;
  U choose(std::string_view kind, std::string_view, std::span<const std::string> members) override {
    return kind == "engine.composite" ? U(std::ranges::find(members, id) - members.begin()) : 0;
  }
};

struct Sample {
  bool overflowed = false;  // the pools are learned now: run it again
  std::vector<std::pair<std::string, A>> passes;  // in submission order, adjacent work of one name together
  A whole = 0, span = 0;
  A reserved = 0;          // the whole frame's
  double active = 1, box = 1;  // the shares of the frame that the middle steps fold, and that their views draw
  std::vector<U> capture;  // 20 bytes a pixel, where asked for
};

// One timestamp between runs of differently named passes, as breakdown.h's: the lowered work and its
// order stay as they are, and the intervals add up to the span.
std::vector<std::pair<U, std::string>> bracket(Instance& inst, const gpu::Device& d) {
  auto& u = inst.units.front();
  auto& g = u.graph;
  const auto decls = std::move(g.passes);
  auto sites = std::move(u.passes);
  auto labels = std::move(u.labels.passes);
  g.passes.clear();
  u.passes.clear();
  u.labels.passes.clear();
  std::vector<std::pair<U, std::string>> stamps;
  auto stamp = [&](U first, U work, std::string name) {
    stamps.push_back({U(g.passes.size()), std::move(name)});
    g.passes.push_back({gpu::PassKind::Timestamp, first, 0});
    PassSite t;
    t.kind = PassSite::Kind::Timestamp;
    t.work = work;
    u.passes.push_back(std::move(t));
    u.labels.passes.emplace_back("onestep");
  };
  for (auto& list : g.lists) {
    const U first = list.firstPass;
    list.firstPass = U(g.passes.size());
    for (U p = first; p < first + list.passCount; ++p) {
      if (sites.at(p).kind == PassSite::Kind::LifetimeFill) {
        g.passes.push_back(decls.at(p));
        u.passes.push_back(std::move(sites[p]));
        u.labels.passes.push_back(std::move(labels.at(p)));
        continue;
      }
      const auto& w = inst.works.at(sites.at(p).work);
      auto name = w.fragment->passes.at(sites[p].tmpl).name;
      name = name.starts_with("steps.") ? "steps" : name.starts_with("compose.") ? "fold" : name == "sink" ? "sink" : "views";
      if (stamps.empty() || stamps.back().second != name) stamp(decls.at(p).firstUse, sites[p].work, name);
      g.passes.push_back(decls[p]);
      u.passes.push_back(std::move(sites[p]));
      u.labels.passes.push_back(std::move(labels.at(p)));
    }
    list.passCount = U(g.passes.size()) - list.firstPass;
  }
  stamp(U(g.uses.size()), u.passes.back().work, "end");
  ++g.lists.back().passCount;
  EXPECT_LE(stamps.size(), 24u);
  EXPECT_EQ(check_unit(u, d.deviceClass()), "");
  return stamps;
}

void run(gpu::Device& d, gpu::trace::TraceDevice* trace, const std::shared_ptr<const scene::FrameDescription>& desc,
         const ResourceFn& resources, TestStore& meshes, ShapeCache& shapes, U width, U height, const Arm& arm,
         bool capture, LocalCapacityTable& capacities, Sample& out) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  ASSERT_NO_FATAL_FAILURE(register_views(r, arm));
  regions::register_composite(r, regions::ViewReads::ActiveTiles);
  regions::register_composite_views(r, regions::ViewReads::ActiveTiles);
  ASSERT_NO_FATAL_FAILURE(register_overlay(r, *desc));
  ASSERT_NO_FATAL_FAILURE(register_sink(r, capture));
  const auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  s.output_width = width;
  s.output_height = height;
  s.shutter_steps = 8;
  s.samples_3d = 4;
  s.view_transform = "AgX";
  std::string why;
  const auto resolved = resolve_preset(*preset, *registry, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(resolved) << why;
  const auto built = build_today(*desc, *registry, {.outputs = {OutputKind::Rgba8}, .cache_write = false, .ids = false});
  ASSERT_TRUE(built.graph);
  const auto canon = canonical(*built.graph);
  const auto plan = lower(canon.shape, *resolved, *registry);
  ASSERT_TRUE(plan.plan) << plan.error;
  LocalResolver resolver(d, d.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  // Warm pools: about what this frame asks for at any size, measured at 4K (12.0M links and 0.18M
  // edges on 8.3M pixels, 0.54M tickets). A miss runs the frame again rather than timing a retry.
  const std::string impl = view_implementation(d.deviceClass(), CountLinks::Granted);
  const A pixels = A(width) * height;
  const bool small = pixels < 1'000'000;  // smaller pixels, more triangle edges in each
  if (!capacities.size()) for (auto [role, n] : {std::pair{"nodes", pixels * (small ? 8 : 2)}, {"edges", pixels / (small ? 1 : 8)}, {"tail32", pixels / 4},
                         {"tail128", small ? pixels / 8 : 4096}, {"lists", small ? pixels : pixels / 2}})
    capacities.learn({"engine.view3d", impl, role, resolved->key}, std::string_view(role) == "nodes" ? pixels / 4 : n);
  regions::Producers data;
  {
    regions::WorkerScope scope(nullptr, &shapes);
    data.view = std::make_shared<const FrameData>(desc, s, resources, meshes);
  }
  const regions::FrameContext frame(desc, s, resources, data, arm.bounded ? footprint(data.view) : regions::Footprint{}, true);
  ASSERT_EQ(frame.local(), arm.bounded);
  ASSERT_EQ(frame.single_run(), desc->overlay.size() <= 1);
  InstanceContext ctx;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = plan.plan.get();
  ctx.registry = registry;
  ctx.preset = &*resolved;
  ctx.resolver = &resolver;
  ctx.device = &d;
  ctx.capacities = &capacities;
  ctx.lifetime_fill = arm.fill;
  ctx.frame = frame.context();
  Pick pick;
  pick.id = arm.views > 1 ? "motion.composite.views" + std::to_string(arm.views) : "motion.composite";
  ctx.chooser = &pick;
  ctx.pipelines = Pipelines::warm(*registry, d, nullptr, &why);
  ASSERT_TRUE(ctx.pipelines) << why;
  auto inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  ASSERT_EQ(inst.instance->units.size(), 1u);
  const auto stamps = bracket(*inst.instance, d);
  const auto& u = inst.instance->units.front();
  ASSERT_EQ(u.judged.size(), 8u);
  ASSERT_EQ(u.recycling.views, arm.views == 8 && !arm.bounded ? 0u : 8u) << u.recycling.declined;
  ASSERT_EQ(std::ranges::count(u.needed, NeededInput::Verdict::Granted, &NeededInput::verdict), !arm.bounded ? 0 : arm.views > 1 ? 7 : 6);
  out.reserved = u.reservation.total() + u.reservation.queueScratch + u.reservation.queueTextures;
  const auto box = frame.middle_bounds();
  out.active = arm.bounded ? double(frame.active()) * 64 / (double(width) * height) : 1;
  out.box = double(box.x1 - box.x0) * (box.y1 - box.y0) / (double(width) * height);
  regions::ProducerCounts work;
  auto a = testing::serial_admit(d, u.reservation);
  ASSERT_TRUE(a.frame) << a.what;
  ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
  {
    auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
    const regions::CounterScope scope(&work);
    ASSERT_TRUE(record(*inst.instance, 0, *rec, d, ctx, &why)) << why;
    std::vector<gpu::SegmentRef> refs;
    for (U k = 0; k < u.graph.segments.size(); ++k) refs.push_back({rec, k});
    bool judged = false;
    rec->onSegment([&](gpu::SegmentEvent& event) {
      for (U i = 0; capture && !trace && i < u.slots.size(); ++i) {
        if (u.graph.slots[i].memory != gpu::Memory::Readback) continue;
        const auto b = rec->readback(i);
        if (b.size() != A(width) * height * 20) continue;
        out.capture.resize(b.size() / 4);
        std::memcpy(out.capture.data(), b.data(), b.size());
      }
      if (std::ranges::find(u.judged, event.segment(), &std::ranges::range_value_t<decltype(u.judged)>::segment) == u.judged.end()) return;
      const auto verdict = judge(*inst.instance, 0, event.segment(), *rec);
      if (!trace && (verdict.retry || verdict.reject)) {  // a trace runs no kernel and reports nothing
        EXPECT_FALSE(verdict.stray);
        out.overflowed = true;
        for (const auto& [i, n] : std::span(verdict.demands).first(verdict.count)) capacities.learn(inst.instance->capacities.at(i), n);
      }
      judged = true;
    });
    const auto serial = d.submit(refs);
    ASSERT_NE(serial, 0u) << rec->refusal();
    if (trace) trace->completeAll();
    const auto done = d.wait(serial);
    ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
    ASSERT_TRUE(judged);
    ASSERT_EQ(out.capture.empty(), !capture || trace);
    out.whole = done.gpuEndNs - done.gpuStartNs;
    A last = 0;
    for (U i = 0; i < stamps.size(); ++i) {
      const auto t = rec->timestamp(stamps[i].first);
      ASSERT_TRUE(t && *t && *t != gpu::kTimestampNotYet && *t >= last);
      if (i) out.passes.push_back({stamps[i - 1].second, *t - last}), out.span += *t - last;
      last = *t;
    }
  }
  if (arm.bounded) {  // the views that are not granted resolve whole
    const A pixels = A(width) * height, whole = arm.views > 1 ? 1 : 2, area = A(box.x1 - box.x0) * (box.y1 - box.y0);
    const A resolved = (work.view_resolve_pixels - whole * pixels) / (8 - whole);
    const bool listed = arm.tiles == TileResolve::Always ||
                        (arm.tiles == TileResolve::PerFrame && d.deviceClass() == gpu::DeviceClass::VulkanCore &&
                         2 * area >= 3 * A(frame.active()) * 64);
    if (listed) {  // a tile across two chunks counts in both
      ASSERT_GE(resolved, A(frame.active()) * 64);
      ASSERT_LT(resolved, area);
    } else {
      ASSERT_EQ(resolved, area);
    }
  }
  a.frame->release();
  ASSERT_TRUE(d.reclaim());
  ASSERT_EQ(d.errorCount(), 0u);
}

// The pixels of a shot's first arm are the reference for the others.
constexpr Arm moving[] = {{"first"}, {"views8", 8}, {"views4", 4}};
constexpr Arm fixed[] = {{"first", 1, true}, {"first_tiles", 1, true, TileResolve::Always},
                         {"views8", 8, true}, {"views8_tiles", 8, true, TileResolve::Always},
                         {"views8_frame", 8, true, TileResolve::PerFrame},
                         {"views4", 4, true}, {"views4_tiles", 4, true, TileResolve::Always}};
constexpr Shot shots[] = {{"moving_opaque"}, {"moving_opaque_ink", false, false, true}, {"moving_transparent", false, true},
                          {"fixed_opaque", true}, {"fixed_opaque_spread", true, false, false, 1, 4},
                          {"fixed_opaque_half", true, false, false, 0, 1}, {"fixed_transparent", true, true}};

void fold_group(gpu::Device& d, gpu::trace::TraceDevice* trace, bool timed) {
  const perf::w3d::Workload workload({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  TestStore meshes(d);
  ShapeCache shapes;
  const bool full = timed || (!trace && d.facts().executor == gpu::Executor::Hardware);
  const std::array<std::pair<U, U>, 2> sizes{full ? std::pair{1920u, 1080u} : std::pair{256u, 144u}, {3840u, 2160u}};
  for (const auto& shot : shots) {
    const auto desc = describe(workload, shot);
    ASSERT_TRUE(desc);
    ASSERT_EQ(desc->view->steps.size(), shot.fixed_camera ? 1u : 8u);
    ASSERT_EQ(desc->overlay.size(), shot.ink ? 8u : 1u);
    const std::span<const Arm> arms = shot.fixed_camera ? std::span<const Arm>(fixed) : moving;
    for (auto [width, height] : std::span(sizes).first(full || trace ? 2 : 1)) {
      SCOPED_TRACE(::testing::Message() << shot.name << " height " << height);
      std::vector<std::map<std::string, std::vector<double>>> seen(arms.size());
      std::vector<Sample> last(arms.size());
      std::vector<U> expected;
      LocalCapacityTable capacities;  // every arm's: each has the same pools to clear and to alias
      auto once = [&](const Arm& arm, Sample& f) {
        SCOPED_TRACE(arm.name);
        U tries = 0;
        do {
          ASSERT_LT(tries++, 8u) << "the pools never fit this frame";
          f = {};
          ASSERT_NO_FATAL_FAILURE(run(d, trace, desc, resources, meshes, shapes, width, height, arm, !timed, capacities, f));
        } while (f.overflowed);
      };
      if (timed) for (const auto& arm : arms) {  // learn before the first sample
        Sample f;
        ASSERT_NO_FATAL_FAILURE(once(arm, f));
      }
      const U rounds = timed ? 10 : 1;
      for (U round = 0; round < rounds; ++round) for (U i = 0; i < arms.size(); ++i) {
        const U arm = round % 2 ? U(arms.size()) - 1 - i : i;
        SCOPED_TRACE(arms[arm].name);
        Sample f;
        ASSERT_NO_FATAL_FAILURE(once(arms[arm], f));
        if (!timed && !trace) {
          // Every linear word and packed code, against the first member's.
          if (!arm) {
            expected = std::move(f.capture);
            ASSERT_TRUE(std::ranges::any_of(std::span(expected).first(A(width) * height), [&](U c) { return c != expected.front(); })) << "flat picture";
          } else {
            ASSERT_EQ(f.capture.size(), expected.size());
            ASSERT_EQ(std::memcmp(f.capture.data(), expected.data(), expected.size() * 4), 0);
          }
        }
        std::map<std::string, A> sum;
        for (const auto& [pass, ns] : f.passes) sum[pass] += ns;
        sum["whole"] = f.whole;
        if (timed) for (const auto& [pass, ns] : sum) seen[arm][pass].push_back(double(ns) / 1e6);
        f.capture.clear();
        last[arm] = std::move(f);
      }
      // What a view leaves out of its box holds values that no view has, and no word of the picture may show them. With
      // a tile left out that the fold does read, some must.
      if (!timed && width == sizes[0].first) for (Arm arm : arms) {
        if (arm.tiles == TileResolve::Never) continue;
        for (bool drop : {false, true}) for (U fill : {1u, 2u}) {
          if (drop && (fill > 1 || arm.tiles != TileResolve::Always)) continue;
          SCOPED_TRACE(::testing::Message() << arm.name << " fill " << fill << " drop " << drop);
          arm.fill = fill;
          arm.drop = drop;
          Sample f;
          ASSERT_NO_FATAL_FAILURE(once(arm, f));
          if (trace) continue;
          ASSERT_EQ(f.capture.size(), expected.size());
          ASSERT_EQ(std::memcmp(f.capture.data(), expected.data(), expected.size() * 4) != 0, drop);
        }
      }
      for (U arm = 0; arm < arms.size(); ++arm) {
        auto row = [&]() -> std::ostream& {
          return std::cout << "fold_group shot=" << shot.name << " size=" << width << "x" << height << " arm=" << arms[arm].name;
        };
        row() << " pass=memory reserved_bytes=" << last[arm].reserved << " active_share=" << last[arm].active
              << " box_share=" << last[arm].box << "\n";
        for (auto& [pass, v] : seen[arm]) {
          std::ranges::sort(v);
          row() << " pass=" << pass << " n=" << v.size() << " median_ms=" << v[v.size() / 2] << " min_ms=" << v.front()
                << " max_ms=" << v.back() << "\n";
        }
      }
    }
  }
}

TEST(FoldGroupTrace, EveryMemberLowersAndRecords) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    const auto trace = gpu::trace::TraceDevice::create(cls);
    ASSERT_NO_FATAL_FAILURE(fold_group(trace->device(), trace.get(), false));
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

TEST(FoldGroup, Validated) {
  auto options = tk::options();
  options.reclaimThread = false;
  options.submissionTiming = true;
  PLD_GPU_OPEN(d, options);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(fold_group(*d, nullptr, false));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(FoldGroupTiming, Passes) {
  if (!std::getenv("PALLADION_VIEW_TIMING")) GTEST_SKIP() << "run the validated gate first";
  auto options = tk::options();
  ASSERT_FALSE(options.validation);
  options.reclaimThread = false;
  options.submissionTiming = true;
  PLD_GPU_OPEN(d, options);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_FALSE(d->validationState().api || d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(fold_group(*d, nullptr, true));
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::view3d
