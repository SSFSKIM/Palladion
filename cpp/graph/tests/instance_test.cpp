// The instances (C12 N3, M2): valid pass graphs over every tuning field's sweep, run through the trace backend; L5's
// checks refusing seeded bad implementations; the verdict and the retry; stage 7 in structure; units of two frames
// that read each other.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <iostream>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>

#include "palladion/graph/key.h"
#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;
using gpu::Outcome;

constexpr std::uint32_t kC = gpu::kStageCompute;

/// An unguarded pool's header that overflowed: its use counter at `used`, past a capacity of 256, and `rest` more
/// refused (the layer's bump layout), so its demand is used + rest.
gpu::BumpCounterWords over(std::uint32_t used, std::uint64_t rest) {
  return {used, 256, std::uint32_t(rest), std::uint32_t(rest >> 32)};
}

std::string all_completed(const std::vector<UnitOutcome>& out) {
  for (std::size_t u = 0; u < out.size(); ++u)
    for (std::size_t s = 0; s < out[u].size(); ++s) {
      const SegmentOutcome& o = out[u][s];
      if (!o.submitted || o.outcome != Outcome::Completed || o.verdict.retry)
        return "unit " + std::to_string(u) + " segment " + std::to_string(s) + ": " +
               (!o.submitted ? "not submitted" : o.outcome != Outcome::Completed ? gpu::outcomeName(o.outcome) : "overflowed");
    }
  return {};
}

Graph surface_graph(const RegistrySnapshot& r) {
  GraphBuilder b(r);
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef p = b.add("t.pool", seed(1), {{Input::of(f)}});
  b.picture(p);
  b.root(RootKind::Output, b.add("t.encode_surface", {}, {{Input::of(p)}}));
  return built(b.build());
}

// ---- Every instance is a valid pass graph -----------------------------------------------------------------------

TEST(Instances, ValidOverEveryTuningFieldsSweepAndRunThroughTheTraceBackend) {
  struct Case {
    bool standins;
    const char* name;
    std::function<Graph(const RegistrySnapshot&)> make;
    std::uint32_t steps = 1;
    bool surface = false;
  };
  const std::vector<Case> cases = {
      {false, "test graph of 30", [](const RegistrySnapshot& r) { return built(test_graph(r, 30)); }},
      {false, "three segments", [](const RegistrySnapshot& r) { return three_segments(r); }},
      {false, "shared chain",
       [](const RegistrySnapshot& r) { return chain(r, {{"t.tint_shared", tint(0.2f)}, {"t.pool_shared", seed(3)}}); }},
      {false, "surface", surface_graph, 1, true},
      {true, "today's 2D frame", [](const RegistrySnapshot& r) { return built(today_2d(r)); }},
      {true, "today's 3D frame at 2 steps", [](const RegistrySnapshot& r) { return built(today_3d(r, 2, true, true)); }, 2},
      {false, "a window of 1",
       [](const RegistrySnapshot& r) { return built(temporal_frame(r, 4, 1, SceneFrames{0, 10})); }},
      {true, "today's 3D frame at 2 steps under a denoiser's window of 1",
       [](const RegistrySnapshot& r) { return built(today_3d_window(r, 2, 4, 1, SceneFrames{0, 10})); }, 2},
  };
  std::size_t runs = 0;
  // apple_tile's list cuts (L4) over these graphs: instances, list starts and judged starts moved to a run's end, and
  // instances refused because a judged start could not move; printed per case.
  struct Moves {
    std::size_t instances = 0, lists = 0, judged = 0, refused = 0;
  };
  std::map<std::string, Moves> moves;
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : cases) {
      World w(c.standins, cls);
      w.width = w.height = 160;  // a 64 KiB slot limit cuts the encode's output and the view's pool into parts
      const Graph g = c.make(*w.snapshot());
      for (const TuningField* field : w.r.tuning_fields())
        for (std::uint64_t v : field->sweep) {
          const ResolvedPreset pr = w.preset({{field->name, v}}, c.steps);
          const Planned p = plan_of(g, pr, w.r);
          ASSERT_TRUE(p.plan) << c.name << " " << field->name << "=" << v << ": " << p.error;
          for (const auto& [a, own] : {std::pair(Answer::Keep, true), std::pair(Answer::Publish, true), std::pair(Answer::Publish, false)}) {
            const std::string where = std::string(c.name) + ", " + field->name + "=" + std::to_string(v) + ", " +
                                      name(a) + (own ? "" : " hosted") + (cls == DeviceClass::AppleTile ? ", apple_tile" : ", vulkan_core");
            FixedResolver res(w.td->device(), a);
            res.own_unit = [own = own](const ProductRequest&) { return own; };
            InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
            if (c.surface) ctx.surfaces = w.td->surfaces(gpu::Format::RGBA8Unorm, w.width, w.height, 1);
            const Instantiated in = instantiate(ctx);
            if (cls == DeviceClass::AppleTile) {
              Moves& m = moves[c.name];
              ++m.instances;
              if (!in.instance && in.error.find("run of render passes") != std::string::npos) ++m.refused;
              if (in.instance)
                for (const Unit& u : in.instance->units) m.lists += u.moved_lists, m.judged += u.moved_judged;
            }
            ASSERT_TRUE(in.instance) << where << ": " << in.error;
            for (const Unit& u : in.instance->units) EXPECT_EQ(gpu::validate(u.graph, u.labels), "") << where;
            if (!own) {
              EXPECT_EQ(in.instance->units.size(), 1u) << where;
              std::uint32_t published = 0;
              for (const ProductAnswer& x : in.instance->answers) published += x.asked && x.answer == Answer::Publish;
              EXPECT_EQ(in.instance->units[0].products.size(), published) << where;
              EXPECT_EQ(check_unit(in.instance->units[0], cls), "") << where;
            }
            Runner run(*w.td);
            std::string e;
            const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
            ASSERT_FALSE(out.empty()) << where << ": " << e;
            EXPECT_EQ(all_completed(out), "") << where;
            if (c.surface) EXPECT_TRUE(ctx.surfaces[0]->give()) << where;
            run.release();
            ++runs;
          }
        }
    }
  EXPECT_GT(runs, 900u);
  for (const auto& [name, m] : moves)
    std::printf("list cuts on apple_tile, %s: %zu instances, %zu list starts and %zu judged starts moved to a run's "
                "end, %zu refused\n",
                name.c_str(), m.instances, m.lists, m.judged, m.refused);
}

// Eight views are separate logical producers, but once a view has resolved, its private
// attachments and fragment pool can serve the next view. Kept products and the judged
// readbacks still belong to their original steps.
TEST(ShutterStorage, ViewsShareOnlyDeadScratchAndConsumeInOrder) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    World w(true, cls, {}, false);
    w.width = 3840;
    w.height = 2160;
    const Graph g = built(today_3d(*w.snapshot(), 8));
    const ResolvedPreset pr = w.preset({{"lists_per_frame", 4}, {"stream_steps", 1}}, 8);
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.reuse_scratch = false;
    const Instantiated control = instantiate(ctx);
    ASSERT_TRUE(control.instance) << control.error;
    ctx.reuse_scratch = true;
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& ref = control.instance->units.back();
    const Unit& u = in.instance->units.back();
    const auto& a = ref.reservation;
    const auto& b = u.reservation;
    EXPECT_GE(a.textures, b.textures + 7ull * 3840 * 2160 * 4 * (8 + 4 + 4));
    EXPECT_GE(a.scratch, b.scratch + 7ull * 3840 * 2160 * 16);
    EXPECT_EQ(a.stream, b.stream);
    EXPECT_EQ(a.readback, b.readback);
    std::set<std::uint32_t> readbacks;
    for (const auto& j : u.judged)
      for (auto s : j.readbacks) {
        ASSERT_LT(s, u.graph.slots.size());
        EXPECT_EQ(u.graph.slots[s].memory, gpu::Memory::Readback);
        EXPECT_TRUE(readbacks.insert(s).second);
      }
    EXPECT_EQ(u.judged.size(), 8u);
    // Compare each pass with its unpooled counterpart, including the last readers.
    // A shared slot must not be reused until its earlier value has no remaining use.
    ASSERT_EQ(u.labels.passes.size(), ref.labels.passes.size());
    std::map<std::uint32_t, std::uint32_t> remap, owner;
    unsigned views = 0, consumed = 0;
    for (std::size_t i = 0; i < u.passes.size(); ++i) {
      const std::string& label = u.labels.passes[i];
      if (label.ends_with(".opaque")) ++views;
      if (label.find(".composite[") != std::string::npos) {
        EXPECT_EQ(u.passes[i].repetition, consumed);
        EXPECT_EQ(views, ++consumed) << label;
      }
      const auto it = std::find(ref.labels.passes.begin(), ref.labels.passes.end(), label);
      ASSERT_NE(it, ref.labels.passes.end());
      const auto& x = ref.graph.passes[it - ref.labels.passes.begin()];
      const auto& y = u.graph.passes[i];
      ASSERT_EQ(x.useCount, y.useCount);
      std::set<std::uint32_t> distinct;
      for (unsigned k = 0; k < x.useCount; ++k) {
        const auto& before = ref.graph.uses[x.firstUse + k];
        const auto& after = u.graph.uses[y.firstUse + k];
        EXPECT_TRUE(distinct.insert(after.slot).second);
        auto [pos, fresh] = remap.emplace(before.slot, after.slot);
        EXPECT_EQ(pos->second, after.slot);
        if (fresh) owner[after.slot] = before.slot;
        EXPECT_EQ(owner.at(after.slot), before.slot) << label;
        EXPECT_EQ(before.access, after.access);
        EXPECT_EQ(before.stages, after.stages);
      }
    }
    EXPECT_EQ(consumed, 8u);
  }
}

// The layer tracks a bump pool's capacity and invocation count by (slot, offset)
// across the entire recording. Each header needs its own identity even after reset.
TEST(ShutterStorage, BumpHeadersWithDifferentCapacitiesRecordSeparately) {
  ExecOptions opts;
  opts.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.pool") return std::nullopt;
    auto i = impl(kind, kind, "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("header")};
      f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}),
                  pass("bump", gpu::PassKind::Compute,
                       {use(SlotRef::own(0), gpu::Access::ReadWrite, kC), use(SlotRef::input(0), gpu::Access::Read, kC),
                        use(SlotRef::output(), gpu::Access::Write, kC)})};
      return f;
    });
    i.exec.record = [](RecordContext& c) {
      if (c.tmpl.kind == gpu::PassKind::Fill) {
        c.list.fill(c.pass, 0, sizeof(gpu::BumpCounterWords), 0);
      } else if (auto* enc = c.open()) {
        enc->bump({.use = 0, .capacity = c.nodes[0]->params[0].u, .maxRequest = 1});
        enc->dispatch(c.pipelines[0], nullptr, 0, 1);
        enc->end();
      }
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, opts);
  const auto pr = w.preset();
  const auto g = chain(*w.snapshot(), {{"t.pool", seed(256)}, {"t.pool", seed(512)}});
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const auto in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  Runner run(*w.td);
  std::string error;
  const auto out = run.run(*in.instance, ctx, &error);
  EXPECT_EQ(out.size(), 1u) << error;
  EXPECT_EQ(all_completed(out), "");
  run.release();
}

// ---- Lifetime-local slots (SlotTemplate::lifetime_local) -----------------------------------------------------------

ir::Hash hashed(const std::string& s) { return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); }

/// Today's 3D frame at `steps` steps with an overlay of its own per step: as many engine.overlay2d nodes in the frame's
/// unit, whose "tiles" slots have equal descriptors.
Graph overlay_per_step(const RegistrySnapshot& r, std::uint32_t steps) {
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  std::vector<Input> views, overlays;
  for (std::uint32_t k = 0; k < steps; ++k) {
    views.push_back(Input::of(b.add("engine.view3d", {Value::of(hashed("view")), Value::of(hashed("scene3")), Value::u32(k)}, {{}})));
    overlays.push_back(Input::of(
        b.add("engine.overlay2d", {Value::of(hashed("overlay step " + std::to_string(k))), Value::f32s(size), Value::f32s(std::array<float, 2>{})})));
  }
  const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                             {std::move(views), std::move(overlays)});
  b.picture(comp);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(comp)}}));
  return built(b.build());
}

/// The frame unit's scratch reservation on apple_tile at an extent: with reuse off; on, nothing declared; on, with own
/// slot `slot` of implementation `id` declared lifetime-local.
struct Reserved {
  std::uint64_t off = 0, undeclared = 0, declared = 0;
};
Reserved reserved(const std::string& id, std::uint32_t slot, std::uint32_t width, std::uint32_t height,
                  std::uint32_t steps, const std::function<Graph(const RegistrySnapshot&)>& make) {
  Reserved out;
  for (const bool declare : {false, true}) {
    ExecOptions o;
    if (declare) o.wrap = lifetime_local(id, slot);
    World w(true, DeviceClass::AppleTile, o, false);
    w.width = width;
    w.height = height;
    const Graph g = make(*w.snapshot());
    const ResolvedPreset pr = w.preset({{"lists_per_frame", 4}, {"stream_steps", 1}}, steps);
    const Planned p = plan_of(g, pr, w.r);
    EXPECT_TRUE(p.plan) << p.error;
    if (!p.plan) return out;
    FixedResolver res(w.td->device(), Answer::Keep);
    InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    for (const bool reuse : {false, true}) {
      ctx.reuse_scratch = reuse;
      const Instantiated in = instantiate(ctx);
      EXPECT_TRUE(in.instance) << in.error;
      if (!in.instance) return out;
      const std::uint64_t scratch = in.instance->units.back().reservation.scratch;
      (reuse ? (declare ? out.declared : out.undeclared) : out.off) = scratch;
    }
  }
  return out;
}

// A byte slot with ReadWrite uses is kept to itself in case it holds a bump pool's header; declared lifetime-local, it
// serves the later lifetimes of its descriptor. The stand-in view's "heads" (cleared, then ReadWrite in every band's
// build) across eight views saves seven of its eight; the stand-in overlay's "tiles" (written by "bin", ReadWrite in
// "coarse") across two overlays saves one. On apple_tile, where #343's copy-read exclusion does not apply.
TEST(LifetimeLocal, ADeclaredReadWriteSlotIsReusedAndSavesItsLaterLifetimes) {
  const auto at = [](std::uint64_t b) { return (b + 255) / 256 * 256; };
  for (const auto [width, height] : {std::pair{320u, 180u}, std::pair{3840u, 2160u}}) {
    const std::uint64_t pixels = std::uint64_t(width) * height;
    const std::string where = std::to_string(width) + "x" + std::to_string(height);
    const Reserved heads = reserved("standin.abuf", 5, width, height, 8,
                                    [](const RegistrySnapshot& r) { return built(today_3d(r, 8)); });
    EXPECT_LE(heads.undeclared, heads.off) << where;
    ASSERT_GE(heads.undeclared, heads.declared) << where;
    EXPECT_GE(heads.undeclared - heads.declared, 7 * pixels * 4) << where << ": heads, 8 views";
    EXPECT_LE(heads.undeclared - heads.declared, 7 * at(pixels * 4)) << where << ": heads, 8 views";
    const Reserved tiles = reserved("standin.tier0", 1, width, height, 2,
                                    [](const RegistrySnapshot& r) { return overlay_per_step(r, 2); });
    const std::uint64_t tile_bytes = std::max<std::uint64_t>(pixels / 16, 256);
    ASSERT_GE(tiles.undeclared, tiles.declared) << where;
    EXPECT_GE(tiles.undeclared - tiles.declared, tile_bytes) << where << ": tiles, 2 overlays";
    EXPECT_LE(tiles.undeclared - tiles.declared, at(tile_bytes)) << where << ": tiles, 2 overlays";
    std::printf("lifetime-local scratch on apple_tile at %s: heads over 8 views %llu bytes undeclared, %llu declared "
                "(%llu with reuse off); tiles over 2 overlays %llu undeclared, %llu declared (%llu with reuse off)\n",
                where.c_str(), (unsigned long long)heads.undeclared, (unsigned long long)heads.declared,
                (unsigned long long)heads.off, (unsigned long long)tiles.undeclared,
                (unsigned long long)tiles.declared, (unsigned long long)tiles.off);
  }
}

/// A world whose t.pool is replaced by an implementation of `slots` and `passes`, own slot 0 declared lifetime-local.
ExecOptions pool_replaced(std::vector<SlotTemplate> slots, std::vector<PassTemplate> passes) {
  ExecOptions opts;
  opts.replace = [slots, passes](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.pool") return std::nullopt;
    return impl(kind, kind, "", {"t.rgba16", "", {}}, [slots, passes](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = slots;
      f.slots[0].lifetime_local = true;
      f.passes = passes;
      return f;
    });
  };
  return opts;
}

// Each lifetime of a declared slot begins with a whole Write: one whose first use is a ReadWrite, a Read or a Write of
// a part is refused at instantiation by name (the slot and the pass), typed Defect, with reuse on or off; one that
// begins with a whole Write (a Fill) instantiates.
TEST(LifetimeLocal, ADeclaredSlotWhoseFirstUseIsNotAWholeWriteIsRefusedByName) {
  const gpu::Access R = gpu::Access::Read, W = gpu::Access::Write, RW = gpu::Access::ReadWrite;
  const UseTemplate in = use(SlotRef::input(0), R, kC), out = use(SlotRef::output(), W, kC);
  struct Case {
    const char* name;
    std::vector<PassTemplate> passes;
    const char* pass;  // the refused pass's template name; null: instantiates
    const char* what;
  };
  const std::vector<Case> cases = {
      {"a ReadWrite first", {pass("update", gpu::PassKind::Compute, {use(SlotRef::own(0), RW, kC), in, out})}, "update",
       "a ReadWrite"},
      {"a Read first",
       {pass("peek", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), in, out}),
        pass("fill", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC), in, out})},
       "peek", "a Read"},
      {"a part first",
       {pass("half", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC, 2, false, 0), in}),
        pass("other", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC, 2, false, 1), in}),
        pass("use", gpu::PassKind::Compute, {use(SlotRef::own(0), RW, kC), in, out})},
       "half", "a Write of part 0 of 2"},
      // One pass naming the slot twice, parts 0 and 1 of 3: coalesced into one use recording both (UsePart::more),
      // still no whole Write.
      {"two parts of three in one pass",
       {pass("halves", gpu::PassKind::Compute,
             {use(SlotRef::own(0), W, kC, 3, false, 0), use(SlotRef::own(0), W, kC, 3, false, 1), in}),
        pass("use", gpu::PassKind::Compute, {use(SlotRef::own(0), RW, kC), in, out})},
       "halves", "a Write of part 0 of 3 and part 1 of 3"},
      // One pass naming every part of three: coalesced into a cover of the slot, which is a whole Write (96f457b61).
      {"every part of three in one pass",
       {pass("thirds", gpu::PassKind::Compute,
             {use(SlotRef::own(0), W, kC, 3, false, 0), use(SlotRef::own(0), W, kC, 3, false, 1),
              use(SlotRef::own(0), W, kC, 3, false, 2), in}),
        pass("use", gpu::PassKind::Compute, {use(SlotRef::own(0), RW, kC), in, out})},
       nullptr, ""},
      {"a whole Write first",
       {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), W, gpu::kStageCopy)}),
        pass("update", gpu::PassKind::Compute, {use(SlotRef::own(0), RW, kC), in, out})},
       nullptr, ""},
  };
  for (const Case& c : cases)
    for (const bool reuse : {false, true}) {
      const std::string where = std::string(c.name) + (reuse ? ", reuse on" : ", reuse off");
      World w(false, DeviceClass::AppleTile, pool_replaced({bytes("scratch")}, c.passes));
      const auto pr = w.preset();
      const auto g = chain(*w.snapshot(), {{"t.pool", seed(1)}, {"t.pool", seed(2)}});
      const auto p = plan_of(g, pr, w.r);
      ASSERT_TRUE(p.plan) << where << ": " << p.error;
      FixedResolver res(w.td->device(), Answer::Keep);
      auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
      ctx.reuse_scratch = reuse;
      const auto inst = instantiate(ctx);
      if (!c.pass) {
        EXPECT_TRUE(inst.instance) << where << ": " << inst.error;
        continue;
      }
      ASSERT_FALSE(inst.instance) << where;
      ASSERT_TRUE(inst.refusal) << where << ": " << inst.error;
      EXPECT_EQ(inst.refusal->kind, Refusal::Kind::Defect) << where;
      EXPECT_NE(inst.error.find("lifetime-local"), std::string::npos) << where << ": " << inst.error;
      EXPECT_NE(inst.error.find(".scratch'"), std::string::npos) << where << ": " << inst.error;
      EXPECT_NE(inst.error.find("." + std::string(c.pass) + "'"), std::string::npos) << where << ": " << inst.error;
      EXPECT_NE(inst.error.find(std::string("is ") + c.what + ", not a whole Write"), std::string::npos)
          << where << ": " << inst.error;
    }
}

/// t.pool as BumpHeadersWithDifferentCapacitiesRecordSeparately has it (a Fill clears the header, a compute pass bumps
/// it), its header declared lifetime-local when `declare`: the only record callback that calls bump. With `direct` it
/// opens its compute pass on RecordContext::list itself rather than through open().
ExecOptions bumping_pool(bool declare, bool direct = false) {
  ExecOptions opts;
  opts.replace = [declare, direct](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.pool") return std::nullopt;
    auto i = impl(kind, kind, "", {"t.rgba16", "", {}}, [declare](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("header")};
      f.slots[0].lifetime_local = declare;
      f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}),
                  pass("bump", gpu::PassKind::Compute,
                       {use(SlotRef::own(0), gpu::Access::ReadWrite, kC), use(SlotRef::input(0), gpu::Access::Read, kC),
                        use(SlotRef::output(), gpu::Access::Write, kC)})};
      return f;
    });
    i.exec.record = [direct](RecordContext& c) {
      if (c.tmpl.kind == gpu::PassKind::Fill) {
        c.list.fill(c.pass, 0, sizeof(gpu::BumpCounterWords), 0);
      } else if (auto* enc = direct ? c.list.compute(c.pass) : c.open()) {
        enc->bump({.use = 0, .capacity = c.nodes[0]->params[0].u, .maxRequest = 1});
        enc->dispatch(c.pipelines[0], nullptr, 0, 1);
        enc->end();
      }
    };
    return i;
  };
  return opts;
}

// A bump pool's header is identified by (slot, offset) for the whole recording, so a slot declared lifetime-local holds
// none: a record callback's bump that names one is refused, typed Defect, naming the slot and the pass, through the
// context's refusal (the recording fails). With reuse on (the two headers share a slot) and off alike: the declaration,
// not the merge, is what it contradicts. Whether the callback opens its pass through open() or on RecordContext::list
// itself: the list it is handed is the checking one.
TEST(LifetimeLocal, ABumpNamingADeclaredSlotIsRefusedByName) {
  for (const bool direct : {false, true})
  for (const bool reuse : {false, true}) {
    SCOPED_TRACE(std::string(direct ? "opened on the list" : "opened through open()") + (reuse ? ", reuse on" : ", reuse off"));
    World w(false, DeviceClass::AppleTile, bumping_pool(true, direct));
    const auto pr = w.preset();
    const auto g = chain(*w.snapshot(), {{"t.pool", seed(256)}, {"t.pool", seed(512)}});
    const auto p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.reuse_scratch = reuse;
    const auto in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units.back();
    std::size_t headers = 0;
    for (const std::string& l : u.labels.slots) headers += l.find(".header") != std::string::npos;
    EXPECT_EQ(headers, reuse ? 1u : 2u) << "reuse " << reuse << ": the declared headers share one slot";
    gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), u.reservation);
    ASSERT_TRUE(adm.frame) << adm.what;
    std::string e;
    const std::uint32_t ui = std::uint32_t(in.instance->units.size() - 1);
    ASSERT_TRUE(prepare(*in.instance, ui, *adm.frame, ctx, &e)) << e;
    auto rec = w.td->device().record(adm.frame, u.graph, u.bindings, u.labels);
    std::optional<Refusal> refusal;
    EXPECT_FALSE(record(*in.instance, ui, *rec, w.td->device(), ctx, &e, &refusal)) << "reuse " << reuse;
    ASSERT_TRUE(refusal) << "reuse " << reuse << ": " << e;
    EXPECT_EQ(refusal->kind, Refusal::Kind::Defect);
    EXPECT_NE(e.find(".bump'"), std::string::npos) << e;
    EXPECT_NE(e.find(".header"), std::string::npos) << e;
    EXPECT_NE(e.find("lifetime-local"), std::string::npos) << e;
    rec->drop();
    adm.frame->release();
  }
}

/// t.pool with a lifetime-local header (a no-header slot) whose compute pass declares a Cost of `declared` dispatches
/// (Calibrated where `calibrated`, with its swept fixed and run ranges at that count and a provisional figure): its record
/// callback bumps the header when `bump`, then makes `dispatches` dispatches.
ExecOptions counted_pool(bool bump, std::uint32_t dispatches, std::uint32_t declared = 1, bool calibrated = false) {
  ExecOptions opts;
  opts.replace = [bump, dispatches, declared, calibrated](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.pool") return std::nullopt;
    auto i = impl(kind, kind, "", {"t.rgba16", "", {}}, [declared, calibrated](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("header")};
      f.slots[0].lifetime_local = true;
      f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}),
                  pass("bump", gpu::PassKind::Compute,
                       {use(SlotRef::own(0), gpu::Access::ReadWrite, kC), use(SlotRef::input(0), gpu::Access::Read, kC),
                        use(SlotRef::output(), gpu::Access::Write, kC)})};
      f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes[1].cost->dispatches = declared;
      if (calibrated) {
        f.passes[1].cost->provenance = Cost::Provenance::Calibrated;
        f.passes[1].cost->swept = {{"fixed", declared, declared}};
        f.passes[1].cost->swept_run = Cost::RunRange{declared, declared};
        f.passes[1].cost->provisional = Cost::Terms{Cost::Fs::fs(1'000'000'000), {}, {}};
      }
      return f;
    });
    i.exec.record = [bump, dispatches](RecordContext& c) {
      if (c.tmpl.kind == gpu::PassKind::Fill) {
        c.list.fill(c.pass, 0, sizeof(gpu::BumpCounterWords), 0);
      } else if (auto* enc = c.open()) {
        if (bump) enc->bump({.use = 0, .capacity = 256, .maxRequest = 1});
        for (std::uint32_t k = 0; k < dispatches; ++k) enc->dispatch(c.pipelines[0], nullptr, 0, 1);
        enc->end();
      }
    };
    return i;
  };
  return opts;
}

// A Calibrated Cost's chunk records exactly its declared count (Cost::dispatches): under count_dispatches a Calibrated
// pass declaring 2 that records 1 is refused by name, typed Defect; recording 2 records; a Provisional pass declaring 2
// that records 1 still records (its count may vary by chunk).
TEST(DispatchCount, ACalibratedChunkRecordsExactlyItsDeclaredCount) {
  struct Case {
    const char* name;
    bool calibrated;
    std::uint32_t dispatches;
    bool refused;
  };
  for (const Case& c : {Case{"Calibrated, 1 of 2", true, 1, true}, Case{"Calibrated, 2 of 2", true, 2, false},
                        Case{"Provisional, 1 of 2", false, 1, false}}) {
    SCOPED_TRACE(c.name);
    World w(false, DeviceClass::AppleTile, counted_pool(false, c.dispatches, 2, c.calibrated));
    const auto pr = w.preset();
    const auto g = chain(*w.snapshot(), {{"t.pool", seed(256)}});
    const auto p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.count_dispatches = true;
    const auto in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const std::uint32_t ui = std::uint32_t(in.instance->units.size() - 1);
    const Unit& u = in.instance->units[ui];
    gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), u.reservation);
    ASSERT_TRUE(adm.frame) << adm.what;
    std::string e;
    ASSERT_TRUE(prepare(*in.instance, ui, *adm.frame, ctx, &e)) << e;
    auto rec = w.td->device().record(adm.frame, u.graph, u.bindings, u.labels);
    std::optional<Refusal> refusal;
    const bool recorded = record(*in.instance, ui, *rec, w.td->device(), ctx, &e, &refusal);
    if (!c.refused) {
      EXPECT_TRUE(recorded) << e;
    } else {
      EXPECT_FALSE(recorded);
      EXPECT_NE(e.find(".bump'"), std::string::npos) << e;
      EXPECT_NE(e.find("made 1 dispatches, and its Calibrated Cost declares exactly 2"), std::string::npos) << e;
      ASSERT_TRUE(refusal) << e;
      EXPECT_EQ(refusal->kind, Refusal::Kind::Defect);
    }
    rec->drop();
    adm.frame->release();
  }
}

// Both recording checks on one unit at once: a unit with a no-header slot (the checking list) recorded under
// count_dispatches (the counting list stacked over it). A bump of the declared slot is refused by name, as without
// counting; a record call making more dispatches than its Cost declares is refused by name, as without a no-header slot;
// one that does neither records. Each refusal is typed Defect.
TEST(LifetimeLocal, ANoHeaderUnitUnderTheDispatchCountKeepsBothChecks) {
  struct Case {
    const char* name;
    bool bump;
    std::uint32_t dispatches;
    const char* refused;  // a fragment of the refusal; null: records
  };
  for (const Case& c : {Case{"a bump of the declared slot", true, 1, "lifetime-local"},
                        Case{"two dispatches of a Cost of one", false, 2, "made 2 dispatches, and its Cost declares at most 1"},
                        Case{"neither", false, 1, nullptr}}) {
    SCOPED_TRACE(c.name);
    World w(false, DeviceClass::AppleTile, counted_pool(c.bump, c.dispatches));
    const auto pr = w.preset();
    const auto g = chain(*w.snapshot(), {{"t.pool", seed(256)}});
    const auto p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.count_dispatches = true;
    const auto in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const std::uint32_t ui = std::uint32_t(in.instance->units.size() - 1);
    const Unit& u = in.instance->units[ui];
    ASSERT_FALSE(u.no_header.empty()) << "the declared header holds no bump pool's header";
    gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), u.reservation);
    ASSERT_TRUE(adm.frame) << adm.what;
    std::string e;
    ASSERT_TRUE(prepare(*in.instance, ui, *adm.frame, ctx, &e)) << e;
    auto rec = w.td->device().record(adm.frame, u.graph, u.bindings, u.labels);
    std::optional<Refusal> refusal;
    const bool recorded = record(*in.instance, ui, *rec, w.td->device(), ctx, &e, &refusal);
    if (!c.refused) {
      EXPECT_TRUE(recorded) << e;
    } else {
      EXPECT_FALSE(recorded);
      EXPECT_NE(e.find(".bump'"), std::string::npos) << e;
      EXPECT_NE(e.find(c.refused), std::string::npos) << e;
      ASSERT_TRUE(refusal) << e;
      EXPECT_EQ(refusal->kind, Refusal::Kind::Defect);
    }
    rec->drop();
    adm.frame->release();
  }
}

/// t.pool with engine.view3d's Build call shape: its render pass is opened on RecordContext::list with an attachment
/// span the callback builds (a transient extent: discard, no store), never through open(), and bumps a guarded pool
/// at own slot `bumped` (0 "counters", undeclared; 1 "scratch", declared lifetime-local). Both are cleared whole first.
ExecOptions view_build_shape(std::uint32_t bumped) {
  ExecOptions opts;
  opts.replace = [bumped](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.pool") return std::nullopt;
    auto i = impl(kind, kind, "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      const std::uint32_t fr = gpu::kStageFragment;
      Fragment f;
      f.slots = {bytes("counters"), bytes("scratch"),
                 texture("extent", gpu::Format::R32Uint, gpu::kTexColorTarget | gpu::kTexTransient)};
      f.slots[1].lifetime_local = true;
      f.passes = {pass("clear_counters", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}),
                  pass("clear_scratch", gpu::PassKind::Fill, {use(SlotRef::own(1), gpu::Access::Write, gpu::kStageCopy)}),
                  pass("build", gpu::PassKind::Render,
                       {use(SlotRef::own(2), gpu::Access::Write, gpu::kStageColorTarget),
                        use(SlotRef::own(0), gpu::Access::ReadWrite, fr), use(SlotRef::own(1), gpu::Access::ReadWrite, fr)}),
                  pass("resolve", gpu::PassKind::Compute,
                       {use(SlotRef::own(1), gpu::Access::Read, kC), use(SlotRef::input(0), gpu::Access::Read, kC),
                        use(SlotRef::output(), gpu::Access::Write, kC)})};
      return f;
    });
    i.exec.record = [bumped](RecordContext& c) {
      if (c.tmpl.kind == gpu::PassKind::Fill) {
        c.list.fill(c.pass, 0, sizeof(gpu::BumpCounterWords), 0);
      } else if (c.tmpl.kind == gpu::PassKind::Render) {
        gpu::Attachment extent;
        extent.use = c.uses[0][0];
        extent.discard = true;
        extent.store = false;
        if (auto* enc = c.list.render(c.pass, {&extent, 1})) {
          enc->bump({.use = c.uses[1 + bumped][0], .capacity = 256, .maxRequest = 1, .form = gpu::BumpForm::Guarded});
          enc->end();
        }
      } else if (auto* enc = c.open()) {
        enc->dispatch(c.pipelines[0], nullptr, 0, 1);
        enc->end();
      }
    };
    return i;
  };
  return opts;
}

// The fill leaves a transient texture alone: only its own pass may use it (pass_graph.h, rule 10), so the unit would be
// refused, and that pass discards what the texture held.
TEST(LifetimeLocal, TheLifetimeFillLeavesATransientTextureAlone) {
  World w(false, DeviceClass::AppleTile, view_build_shape(1));
  const Graph g = chain(*w.snapshot(), {{"t.pool", seed(1)}});
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  for (const bool reuse : {false, true}) {
    SCOPED_TRACE(reuse ? "reuse on" : "reuse off");
    InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.reuse_scratch = reuse;
    ctx.lifetime_fill = 1;
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units.back();
    EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
    const std::int64_t extent = slot_of(u, ".extent");
    ASSERT_GE(extent, 0);
    ASSERT_TRUE(u.graph.slots[std::size_t(extent)].texture.usage & gpu::kTexTransient);
    const std::map<std::uint32_t, std::uint32_t> fills = lifetime_fills(u);
    EXPECT_FALSE(fills.contains(std::uint32_t(extent)));
    const std::set<std::uint32_t> all = textures_to_fill(u);
    EXPECT_FALSE(all.empty());
    for (const std::uint32_t s : all) EXPECT_TRUE(fills.contains(s)) << u.labels.slots[s];
  }
}

/// What a record hands the layer, call by call, as text: every List and PassEncoder call with its arguments (a
/// pipeline by its address: the instance and its warmed set are the same), forwarded to the recording's own.
struct Tap {
  std::string log;
  struct Encoder final : gpu::PassEncoder {
    gpu::PassEncoder* in;
    std::string* log;
    void put(std::string s) { *log += s + "\n"; }
    static std::string bytes(const void* p, std::uint32_t n) {
      std::string o;
      for (std::uint32_t k = 0; k < n; ++k) o += std::to_string(int(static_cast<const std::uint8_t*>(p)[k])) + ",";
      return o;
    }
    std::uint64_t address(std::uint32_t use) const override { return in->address(use); }
    std::uint64_t handle(std::uint32_t use) const override { return in->handle(use); }
    gpu::Location location(std::uint32_t use) const override { return in->location(use); }
    std::span<std::byte> stream(std::uint32_t use) const override { return in->stream(use); }
    void dispatch(gpu::Pipeline* p, const void* push, std::uint32_t n, std::uint32_t x, std::uint32_t y, std::uint32_t z) override {
      put("dispatch " + std::to_string(std::uintptr_t(p)) + " " + bytes(push, n) + " " + std::to_string(x) + " " +
          std::to_string(y) + " " + std::to_string(z));
      in->dispatch(p, push, n, x, y, z);
    }
    void dispatchIndirect(gpu::Pipeline* p, const void* push, std::uint32_t n, std::uint32_t use, std::uint64_t at) override {
      put("dispatchIndirect " + std::to_string(std::uintptr_t(p)) + " " + bytes(push, n) + " " + std::to_string(use) +
          " " + std::to_string(at));
      in->dispatchIndirect(p, push, n, use, at);
    }
    void draw(gpu::Pipeline* p, const void* push, std::uint32_t n, std::uint32_t v, std::uint32_t i) override {
      put("draw " + std::to_string(std::uintptr_t(p)) + " " + bytes(push, n) + " " + std::to_string(v) + " " + std::to_string(i));
      in->draw(p, push, n, v, i);
    }
    void drawIndirect(gpu::Pipeline* p, const void* push, std::uint32_t n, std::uint32_t use, std::uint64_t at) override {
      put("drawIndirect " + std::to_string(std::uintptr_t(p)) + " " + bytes(push, n) + " " + std::to_string(use) + " " +
          std::to_string(at));
      in->drawIndirect(p, push, n, use, at);
    }
    void drawIndexed(gpu::Pipeline* p, const void* push, std::uint32_t n, const gpu::IndexSource& src,
                     std::uint32_t count, std::uint32_t i) override {
      put("drawIndexed " + std::to_string(std::uintptr_t(p)) + " " + bytes(push, n) + " " + std::to_string(src.offset) +
          " " + std::to_string(count) + " " + std::to_string(i));
      in->drawIndexed(p, push, n, src, count, i);
    }
    void cull(gpu::CullFaces faces) override {
      put("cull " + std::to_string(int(faces)));
      in->cull(faces);
    }
    void tile(gpu::Pipeline* p, const void* push, std::uint32_t n) override {
      put("tile " + std::to_string(std::uintptr_t(p)) + " " + bytes(push, n));
      in->tile(p, push, n);
    }
    void bump(const gpu::BumpPool& b) override {
      put("bump " + std::to_string(b.use) + " " + std::to_string(b.offset) + " " + std::to_string(b.capacity));
      in->bump(b);
    }
    void buildBottom(std::span<const gpu::BottomBuild> b) override { in->buildBottom(b); }
    void buildTop(const gpu::TopBuild& b) override { in->buildTop(b); }
    void references(std::span<const gpu::StructurePlace> from, std::uint32_t use, std::uint64_t at) override {
      in->references(from, use, at);
    }
    void compactedSizes(std::span<const gpu::StructurePlace> from, std::uint32_t use, std::uint64_t at) override {
      in->compactedSizes(from, use, at);
    }
    void compact(const gpu::StructurePlace& from, const gpu::StructurePlace& into) override { in->compact(from, into); }
    void* native() override { return in->native(); }
    void end() override {
      put("end");
      in->end();
    }
  };
  struct List final : gpu::List {
    gpu::List* in;
    std::string* log;
    std::optional<Encoder> enc;
    gpu::PassEncoder* wrap(gpu::PassEncoder* e) {
      if (!e) return nullptr;
      enc.emplace();
      enc->in = e;
      enc->log = log;
      return &*enc;
    }
    gpu::PassEncoder* compute(std::uint32_t p) override {
      *log += "compute " + std::to_string(p) + "\n";
      return wrap(in->compute(p));
    }
    gpu::PassEncoder* render(std::uint32_t p, std::span<const gpu::Attachment> a, gpu::RenderArea r) override {
      *log += "render " + std::to_string(p) + " " + std::to_string(a.size()) + "\n";
      return wrap(in->render(p, a, r));
    }
    gpu::PassEncoder* native(std::uint32_t p, gpu::NativeSafety s) override {
      *log += "native " + std::to_string(p) + "\n";
      return wrap(in->native(p, s));
    }
    gpu::PassEncoder* build(std::uint32_t p) override {
      *log += "build " + std::to_string(p) + "\n";
      return wrap(in->build(p));
    }
    bool copy(std::uint32_t p, std::uint64_t a, std::uint64_t b, std::uint64_t n, std::uint32_t l, std::uint32_t r) override {
      *log += "copy " + std::to_string(p) + " " + std::to_string(a) + " " + std::to_string(b) + " " + std::to_string(n) + "\n";
      return in->copy(p, a, b, n, l, r);
    }
    bool fill(std::uint32_t p, std::uint64_t at, std::uint64_t n, std::uint32_t v) override {
      *log += "fill " + std::to_string(p) + " " + std::to_string(at) + " " + std::to_string(n) + " " + std::to_string(v) + "\n";
      return in->fill(p, at, n, v);
    }
    bool handOff(std::uint32_t p) override { return in->handOff(p); }
    bool timestamp(std::uint32_t p) override { return in->timestamp(p); }
    bool end() override {
      *log += "list end\n";
      return in->end();
    }
  };
  struct Recording final : gpu::Recording {
    gpu::Recording* in;
    std::vector<std::unique_ptr<List>> lists_;
    gpu::RecordingState state() const override { return in->state(); }
    std::uint64_t id() const override { return in->id(); }
    bool settled(std::uint32_t s) const override { return in->settled(s); }
    std::string refusal() const override { return in->refusal(); }
    gpu::RefusalKind refusalKind() const override { return in->refusalKind(); }
    gpu::Refusal refused() const override { return in->refused(); }
    std::uint64_t refusalShortfall() const override { return in->refusalShortfall(); }
    std::uint32_t lists() const override { return in->lists(); }
    std::uint32_t segments() const override { return in->segments(); }
    std::uint32_t sharedSlots() const override { return in->sharedSlots(); }
    gpu::List* list(std::uint32_t i) override {
      if (lists_.size() <= i) lists_.resize(i + 1);
      gpu::List* l = in->list(i);
      if (!l) return nullptr;
      if (!lists_[i]) lists_[i] = std::make_unique<List>();
      lists_[i]->in = l;
      lists_[i]->log = log;
      return lists_[i].get();
    }
    gpu::Pin pin(const std::shared_ptr<gpu::ResidentRange>& r) override { return in->pin(r); }
    std::span<const std::uint64_t> pin(const std::shared_ptr<gpu::ResidentGroup>& g) override { return in->pin(g); }
    void onSegment(std::function<void(gpu::SegmentEvent&)> fn) override { in->onSegment(std::move(fn)); }
    void onDone(std::function<void(const gpu::Completion&)> fn) override { in->onDone(std::move(fn)); }
    std::span<const std::byte> readback(std::uint32_t s) const override { return in->readback(s); }
    ReadbackAnswer holdReadback(std::uint32_t s) override { return in->holdReadback(s); }
    std::optional<std::uint64_t> timestamp(std::uint32_t p) const override { return in->timestamp(p); }
    void drop() override { in->drop(); }
    std::string* log = nullptr;
  };
};

/// Every unit of `inst` recorded on the trace device through a Tap, in order: the calls it handed the layer.
std::string tapped(World& w, const Instance& inst, const InstanceContext& ctx) {
  Tap tap;
  for (std::uint32_t ui = 0; ui < inst.units.size(); ++ui) {
    const Unit& u = inst.units[ui];
    gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), u.reservation);
    EXPECT_TRUE(adm.frame) << adm.what;
    if (!adm.frame) return {};
    std::string e;
    EXPECT_TRUE(prepare(inst, ui, *adm.frame, ctx, &e)) << e;
    auto rec = w.td->device().record(adm.frame, u.graph, u.bindings, u.labels);
    Tap::Recording r;
    r.in = rec.get();
    r.log = &tap.log;
    tap.log += "unit " + std::to_string(ui) + "\n";
    EXPECT_TRUE(record(inst, ui, r, w.td->device(), ctx, &e)) << e;
    rec->drop();
    adm.frame->release();
  }
  return tap.log;
}

// A unit with a declared slot records through the checking encoder; one that declares no pool hands the layer the
// same calls through it as the same unit, undeclared, records directly: today's 3D frame at 8 steps with the view's
// "heads" declared, against the same instance with its no_header cleared.
TEST(LifetimeLocal, TheCheckingEncoderHandsTheLayerTheSameCallsAsTheLayersOwn) {
  ExecOptions o;
  o.wrap = lifetime_local("standin.abuf", 5);
  World w(true, DeviceClass::AppleTile, o);
  const Graph g = built(today_3d(*w.snapshot(), 8));
  const ResolvedPreset pr = w.preset({{"lists_per_frame", 4}, {"stream_steps", 1}}, 8);
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_FALSE(in.instance->units.back().no_header.empty()) << "the frame unit declares its views' heads";
  Instance direct = *in.instance;
  for (Unit& u : direct.units) u.no_header.clear();
  const std::string through = tapped(w, *in.instance, ctx), straight = tapped(w, direct, ctx);
  EXPECT_NE(through.find("dispatch "), std::string::npos);
  EXPECT_NE(through.find("render "), std::string::npos);
  EXPECT_EQ(through, straight);
}

// engine.view3d's Build shape (view_build_shape): a render pass opened on RecordContext::list with the callback's own
// attachment span, in a unit with a declared slot. Its bump of the undeclared "counters" is accepted and hands the
// layer the same calls through the checking list as the same instance recorded directly; its bump of the declared
// "scratch" is refused by name, typed Defect.
TEST(LifetimeLocal, ARenderPassOpenedOnTheListIsCheckedToo) {
  for (const std::uint32_t bumped : {0u, 1u}) {
    SCOPED_TRACE(bumped ? "bumps the declared scratch" : "bumps the undeclared counters");
    World w(false, DeviceClass::AppleTile, view_build_shape(bumped));
    const auto pr = w.preset();
    const auto g = chain(*w.snapshot(), {{"t.pool", seed(1)}, {"t.pool", seed(2)}});
    const auto p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
    const auto in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const std::uint32_t ui = std::uint32_t(in.instance->units.size() - 1);
    const Unit& u = in.instance->units[ui];
    ASSERT_FALSE(u.no_header.empty());
    if (!bumped) {
      Instance direct = *in.instance;
      for (Unit& x : direct.units) x.no_header.clear();
      const std::string through = tapped(w, *in.instance, ctx), straight = tapped(w, direct, ctx);
      EXPECT_NE(through.find("render "), std::string::npos) << through;
      EXPECT_NE(through.find("bump "), std::string::npos) << through;
      EXPECT_EQ(through, straight);
      continue;
    }
    gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), u.reservation);
    ASSERT_TRUE(adm.frame) << adm.what;
    std::string e;
    ASSERT_TRUE(prepare(*in.instance, ui, *adm.frame, ctx, &e)) << e;
    auto rec = w.td->device().record(adm.frame, u.graph, u.bindings, u.labels);
    std::optional<Refusal> refusal;
    EXPECT_FALSE(record(*in.instance, ui, *rec, w.td->device(), ctx, &e, &refusal));
    ASSERT_TRUE(refusal) << e;
    EXPECT_EQ(refusal->kind, Refusal::Kind::Defect);
    EXPECT_NE(e.find(".build'"), std::string::npos) << e;
    EXPECT_NE(e.find(".scratch"), std::string::npos) << e;
    EXPECT_NE(e.find("lifetime-local"), std::string::npos) << e;
    rec->drop();
    adm.frame->release();
  }
}

// The per-lifetime fill (InstanceContext::lifetime_fill), structurally on the trace device, which runs no kernel:
// today's 3D frame at 8 steps with the view's "heads" declared. Every Scratch slot reuse made hold several lifetimes
// gets a fill (a texture a clear) before the first use of each, that use a whole Write of the same slot; the patterns
// differ per lifetime and per fill; a frame-local texture gets one with reuse off too, where bytes get none; off, there
// is none; and the instance records and completes.
TEST(LifetimeLocal, TheLifetimeFillGoesBeforeEachLifetimesFirstWrite) {
  ExecOptions o;
  o.wrap = lifetime_local("standin.abuf", 5);
  World w(true, DeviceClass::AppleTile, o);
  w.width = 320;
  w.height = 180;
  const Graph g = built(today_3d(*w.snapshot(), 8));
  const ResolvedPreset pr = w.preset({{"lists_per_frame", 4}, {"stream_steps", 1}}, 8);
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  for (const std::uint32_t fill : {0u, 1u, 2u})
    for (const bool reuse : {false, true}) {
      SCOPED_TRACE("fill " + std::to_string(fill) + (reuse ? ", reuse on" : ", reuse off"));
      InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      ctx.reuse_scratch = reuse;
      ctx.lifetime_fill = fill;
      const Instantiated in = instantiate(ctx);
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units.back();
      EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
      EXPECT_EQ(check_unit(u, DeviceClass::AppleTile), "");
      const std::map<std::uint32_t, std::uint32_t> lifetimes = lifetime_fills(u);
      std::map<std::uint32_t, std::uint32_t> fills;  // per slot
      std::uint32_t textures = 0;                    // of textures
      for (std::uint32_t q = 0; q < u.passes.size(); ++q) {
        if (u.passes[q].kind != PassSite::Kind::LifetimeFill) continue;
        const gpu::PassDecl& f = u.graph.passes[q];
        ASSERT_EQ(f.useCount, 1u);
        const std::uint32_t s = u.graph.uses[f.firstUse].slot;
        EXPECT_EQ(u.graph.slots[s].memory, gpu::Memory::Scratch);
        if (u.graph.slots[s].kind == gpu::SlotKind::Bytes) {
          ASSERT_EQ(f.kind, gpu::PassKind::Fill);
          EXPECT_EQ(u.passes[q].pattern, lifetime_fill_pattern(fill, fills[s]));
        } else {
          ASSERT_EQ(f.kind, gpu::PassKind::Render);
          float v = 0;
          std::memcpy(&v, &u.passes[q].pattern, 4);
          EXPECT_EQ(v, lifetime_fill_texel(fill, fills[s], u.graph.slots[s].texture.format));
          ++textures;
        }
        ++fills[s];
        // The next pass that is no fill uses the slot first in its lifetime, by a Write: a whole one where reuse shares the
        // slot, which it does only then; a texture of one lifetime may be written in parts, the first of them here.
        std::uint32_t n = q + 1;
        while (n < u.passes.size() && u.passes[n].kind == PassSite::Kind::LifetimeFill) ++n;
        ASSERT_LT(n, u.passes.size());
        bool written = false;
        for (std::uint32_t i = u.graph.passes[n].firstUse; i < u.graph.passes[n].firstUse + u.graph.passes[n].useCount; ++i)
          written |= u.graph.uses[i].slot == s && u.graph.uses[i].access == gpu::Access::Write &&
                     (lifetimes.at(s) == 1 ? !u.parts[i].part : !u.parts[i].parts && !u.parts[i].rows);
        if (lifetimes.at(s) == 1)
          for (std::uint32_t i = 0; i < f.firstUse; ++i) EXPECT_NE(u.graph.uses[i].slot, s) << u.labels.passes[q];
        EXPECT_TRUE(written) << u.labels.passes[q] << " before " << u.labels.passes[n];
      }
      if (!fill) {
        EXPECT_TRUE(fills.empty());
        continue;
      }
      // Every frame-local texture, whatever its lifetimes; bytes only where reuse gave a slot several.
      const std::set<std::uint32_t> all = textures_to_fill(u);
      EXPECT_FALSE(all.empty());
      for (const std::uint32_t s : all) EXPECT_TRUE(fills.contains(s)) << u.labels.slots[s] << " is not filled";
      for (const auto& [s, n] : fills) EXPECT_TRUE(all.contains(s) || (reuse && n > 1)) << u.labels.slots[s] << ": " << n;
      if (!reuse) {
        EXPECT_EQ(textures, all.size());
        continue;
      }
      EXPECT_GT(textures, all.size()) << "no texture reuse shared was filled";
      // The heads: one slot holding all eight views' lifetimes, filled eight times with eight patterns.
      std::size_t heads = 0;
      for (const auto& [s, n] : fills)
        if (u.labels.slots[s].find(".heads") != std::string::npos) {
          ++heads;
          EXPECT_EQ(n, 8u) << u.labels.slots[s];
        }
      EXPECT_EQ(heads, 1u);
      std::set<std::uint32_t> mine;
      for (const auto& [s, n] : fills)
        for (std::uint32_t k = 0; k < n; ++k) mine.insert(lifetime_fill_pattern(fill, k));
      EXPECT_EQ(mine.size(), std::max_element(fills.begin(), fills.end(), [](auto& a, auto& b) { return a.second < b.second; })->second);
      Runner run(*w.td);
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
      ASSERT_FALSE(out.empty()) << e;
      EXPECT_EQ(all_completed(out), "");
      run.release();
    }
  // Two fills share no pattern, so each lifetime's unwritten words differ between them.
  for (std::uint32_t k = 0; k < 8; ++k)
    for (std::uint32_t j = 0; j < 8; ++j) EXPECT_NE(lifetime_fill_pattern(1, k), lifetime_fill_pattern(2, j));
  std::set<std::uint32_t> eight;
  for (std::uint32_t k = 0; k < 8; ++k) eight.insert(lifetime_fill_pattern(1, k));
  EXPECT_EQ(eight.size(), 8u);
}

TEST(ShutterStorage, JudgedAccumulatorNeverStraddlesItsProducersVerdict) {
  ExecOptions opts;
  opts.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.stack") return std::nullopt;
    return impl(kind, kind, "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("status", gpu::Memory::Readback)};
      f.passes = {pass("accumulate", gpu::PassKind::Compute,
                       {use(SlotRef::input(0, SlotRef::kStep), gpu::Access::Read, kC),
                        use(SlotRef::output(), gpu::Access::Write, kC, 0, true),
                        use(SlotRef::own(0), gpu::Access::Write, kC, UseTemplate::kPerRepetition)}, Axis::Step)};
      f.judged = {{"check", {0}}};
      return f;
    });
  };
  World w(false, DeviceClass::VulkanCore, opts);
  const auto pr = w.preset({{"stream_steps", 1}});
  const auto g = three_segments(*w.snapshot());
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const auto in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(in.instance->units.back().judged.size(), 3u);
}

// ---- Works abreast (Fragment::abreast) ------------------------------------------------------------------------

/// t.pool and t.pool_shared ordered abreast; `of_node`: with capacities of each node's own.
ExecOptions pools_abreast(bool of_node = false) {
  ExecOptions o;
  o.wrap = [of_node](const std::string& id, Executable& x) {
    if (id != "t.pool" && id != "t.pool_shared") return;
    x.plan = [base = x.plan, of_node](std::span<const NodeShape> s, const PlanContext& c) {
      Fragment f = base(s, c);
      f.abreast = true, f.node_capacities = of_node;
      return f;
    };
  };
  return o;
}

/// A unit's passes of works of a kind, in order: (its place among all passes, the seed of its node, its template).
struct PoolPass {
  std::size_t at;
  std::uint32_t seed, tmpl;
  bool operator==(const PoolPass&) const = default;
};
std::vector<PoolPass> pool_passes(const Instance& in, const Unit& u) {
  std::vector<PoolPass> out;
  for (std::size_t k = 0; k < u.passes.size(); ++k) {
    if (u.passes[k].kind != PassSite::Kind::Work) continue;
    const Work& w = in.works[u.passes[k].work];
    if (w.implementation.rfind("t.pool", 0) == 0) out.push_back({k, w.nodes.front()->params.at(0).u, u.passes[k].tmpl});
  }
  return out;
}

TEST(Abreast, WorksThatWaitOnNoneOfOneAnotherTakeTheirPassesTogether) {
  for (const auto& [cls, of_node] : {std::pair{DeviceClass::VulkanCore, false}, {DeviceClass::AppleTile, false}, {DeviceClass::VulkanCore, true}}) {
    SCOPED_TRACE(std::string(gpu::className(cls)) + (of_node ? ", capacities of each node's own" : ""));
    World w(false, cls, pools_abreast(of_node));
    // Four pools, each over a tint of its own, folded by a stack.
    GraphBuilder b(*w.snapshot());
    const NodeRef f = b.add("t.fill", den1());
    std::vector<Input> layers;
    for (std::uint32_t k = 1; k <= 4; ++k)
      layers.push_back(Input::of(b.add("t.pool", seed(k), {{Input::of(b.add("t.tint", tint(0.1f * float(k)), {{Input::of(f)}}))}})));
    const NodeRef s = b.add("t.stack", {}, {layers});
    b.picture(s);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(s)}}));
    const Graph g = built(b.build());

    for (const std::uint64_t room : {std::uint64_t(64) << 20, std::uint64_t(0)}) {
      const ResolvedPreset pr = w.preset({{"abreast_bytes", room}});
      const Planned p = plan_of(g, pr, w.r);
      ASSERT_TRUE(p.plan) << p.error;
      FixedResolver res(w.td->device(), Answer::Keep);
      const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      const Instantiated in = instantiate(ctx);
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units.back();
      EXPECT_EQ(check_unit(u, cls), "");
      const std::vector<PoolPass> passes = pool_passes(*in.instance, u);
      ASSERT_EQ(passes.size(), 16u);
      std::set<std::uint32_t> segments;
      for (const JudgedSegment& j : u.judged) segments.insert(j.segment);
      std::size_t alike = 0;  // neighbours that are the same pass of two pools
      for (std::size_t k = 1; k < passes.size(); ++k)
        alike += passes[k].at == passes[k - 1].at + 1 && passes[k].tmpl == passes[k - 1].tmpl && passes[k].seed != passes[k - 1].seed;
      if (room) {
        // Each template's four follow one another, and what the pools read is all made before the first of them.
        EXPECT_EQ(alike, 12u) << in.instance->print();
        EXPECT_EQ(passes.back().at, passes.front().at + 15) << in.instance->print();
        EXPECT_EQ(segments.size(), 1u) << in.instance->print();
        EXPECT_EQ(u.graph.segments.size(), 2u) << in.instance->print();
      } else {
        EXPECT_EQ(segments.size(), 4u) << in.instance->print();
        if (cls == DeviceClass::VulkanCore) EXPECT_EQ(alike, 0u) << in.instance->print();
      }

      // The third pool overflows: the retry makes the row anew, that one at its demand.
      const auto third = std::ranges::find_if(u.judged, [&](const JudgedSegment& j) { return in.instance->works[j.work].nodes.front()->params.at(0).u == 3; });
      ASSERT_NE(third, u.judged.end());
      Runner run(*w.td);
      run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
        if (seg == third->segment) run.words(rec, third->readbacks[0], over(1024, 500));
      };
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
      ASSERT_EQ(out.size(), 1u) << e;
      EXPECT_EQ(cutoff(out[0]), std::optional<std::uint32_t>(third->segment));
      const Instantiated rt = retry(*in.instance, out, ctx);
      ASSERT_TRUE(rt.instance) << rt.error;
      EXPECT_EQ(check_unit(rt.instance->units[0], cls), "");
      if (room) EXPECT_EQ(pool_passes(*rt.instance, rt.instance->units[0]).size(), 16u) << rt.instance->print();
      run.before = nullptr;
      const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
      ASSERT_EQ(again.size(), 1u) << e;
      EXPECT_EQ(all_completed(again), "");
    }
  }
}

TEST(Abreast, OnlyWorksThatDoNotWaitOnOneAnotherAndOnlySoMuchScratchAtOnce) {
  World w(false, DeviceClass::VulkanCore, pools_abreast());
  const auto order = [&](const Graph& g, std::uint64_t room) {
    std::vector<std::uint32_t> seeds;
    const ResolvedPreset pr = w.preset({{"abreast_bytes", room}});
    const Planned p = plan_of(g, pr, w.r);
    EXPECT_TRUE(p.plan) << p.error;
    if (!p.plan) return seeds;
    FixedResolver res(w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    EXPECT_TRUE(in.instance) << in.error;
    if (!in.instance) return seeds;
    EXPECT_EQ(check_unit(in.instance->units.back(), DeviceClass::VulkanCore), "");
    for (const PoolPass& x : pool_passes(*in.instance, in.instance->units.back()))
      if (x.tmpl < 2) seeds.push_back(x.seed);
    return seeds;
  };
  using Seeds = std::vector<std::uint32_t>;
  const auto stacked = [&](const std::function<std::vector<Input>(GraphBuilder&, NodeRef)>& layers) {
    GraphBuilder b(*w.snapshot());
    const NodeRef f = b.add("t.fill", den1());
    const std::vector<Input> made = layers(b, f);
    const NodeRef s = b.add("t.stack", {}, {made});
    b.picture(s);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(s)}}));
    return built(b.build());
  };
  const auto pool = [](GraphBuilder& b, const char* kind, std::uint32_t k, NodeRef in) { return b.add(kind, seed(k), {{Input::of(in)}}); };

  // The second reads the first through a tint, so the third goes with the first alone.
  const Graph waits = stacked([&](GraphBuilder& b, NodeRef f) {
    const NodeRef one = pool(b, "t.pool", 1, f), two = pool(b, "t.pool", 2, b.add("t.tint", tint(0.2f), {{Input::of(one)}}));
    return std::vector<Input>{Input::of(one), Input::of(two), Input::of(pool(b, "t.pool", 3, f))};
  });
  Seeds got = order(waits, std::uint64_t(64) << 20);
  EXPECT_TRUE(got == (Seeds{1, 3, 1, 3, 2, 2}) || got == (Seeds{3, 1, 3, 1, 2, 2})) << ::testing::PrintToString(got);

  // Two kinds that read one another across: a row of either is an order, of both none.
  const Graph crossed = stacked([&](GraphBuilder& b, NodeRef f) {
    const NodeRef a = pool(b, "t.pool", 1, f), c = pool(b, "t.pool_shared", 2, f);
    return std::vector<Input>{Input::of(pool(b, "t.pool_shared", 3, a)), Input::of(pool(b, "t.pool", 4, c))};
  });
  got = order(crossed, std::uint64_t(64) << 20);
  std::ranges::sort(got);
  EXPECT_EQ(got, (Seeds{1, 1, 2, 2, 3, 3, 4, 4}));

  // Four with room for the scratch of two: the counter's header and 256 words each.
  const Graph four = stacked([&](GraphBuilder& b, NodeRef f) {
    std::vector<Input> layers;
    for (std::uint32_t k = 1; k <= 4; ++k) layers.push_back(Input::of(pool(b, "t.pool", k, f)));
    return layers;
  });
  got = order(four, 2 * (sizeof(gpu::BumpCounterWords) + 4 * 256));
  ASSERT_EQ(got.size(), 8u);
  for (const std::size_t row : {0, 4}) {
    EXPECT_NE(got[row], got[row + 1]);
    EXPECT_EQ(got[row], got[row + 2]) << ::testing::PrintToString(got);
    EXPECT_EQ(got[row + 1], got[row + 3]) << ::testing::PrintToString(got);
  }
}

// The row that one implementation's works make can have a work of another wait on itself: it writes its product first,
// for the second of the row, and reads what the first of the row made. It goes alone.
TEST(Abreast, AWorkThatWaitsOnItselfThroughARowIsInNone) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    const bool late = kind == "t.pool";  // writes its product last; t.pool_shared, which comes after it, first
    if (!late && kind != "t.pool_shared") return std::nullopt;
    return impl(kind, kind, "", {"t.rgba16", "", {}}, [late](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("own")};
      const auto own = [](gpu::Access a) { return use(SlotRef::own(0), a, kC); };
      const auto in = use(SlotRef::input(0), gpu::Access::Read, kC), out = use(SlotRef::output(), gpu::Access::Write, kC);
      if (late) f.passes = {pass("p0", gpu::PassKind::Compute, {own(gpu::Access::Write)}), pass("p1", gpu::PassKind::Compute, {own(gpu::Access::Read), in, out})};
      else f.passes = {pass("p0", gpu::PassKind::Compute, {own(gpu::Access::Write), out}), pass("p1", gpu::PassKind::Compute, {own(gpu::Access::ReadWrite), in})};
      f.abreast = true;
      return f;
    });
  };
  World w(false, DeviceClass::VulkanCore, o);
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  const auto node = [&](const char* kind, std::uint32_t k, NodeRef in) { return b.add(kind, seed(k), {{Input::of(in)}}); };
  const NodeRef a1 = node("t.pool", 1, f), x = node("t.pool_shared", 2, a1), x2 = node("t.pool_shared", 3, f), a2 = node("t.pool", 4, x);
  const NodeRef s = b.add("t.stack", {}, {{Input::of(x), Input::of(x2), Input::of(a2)}});
  b.picture(s);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(s)}}));
  const Graph g = built(b.build());
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(check_unit(in.instance->units.back(), DeviceClass::VulkanCore), "");
  EXPECT_EQ(pool_passes(*in.instance, in.instance->units.back()).size(), 8u);
}

TEST(Abreast, AWorkWithNoReportThisFrameGoesWithTheOthers) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.pool") return std::nullopt;
    Implementation i = impl(kind, kind, "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("own"), bytes("report", gpu::Memory::Readback)};
      f.passes = {pass("draw", gpu::PassKind::Compute, {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::Write, kC),
                                                        use(SlotRef::output(), gpu::Access::Write, kC)}),
                  pass("report", gpu::PassKind::Compute, {use(SlotRef::own(0), gpu::Access::Read, kC), use(SlotRef::own(1), gpu::Access::Write, kC)})};
      f.judged = {{"check", {1}}};
      f.abreast = true;
      return f;
    });
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {256, 256};
      if (c.nodes[0]->params[0].u == 2) s.absent = {1};
      return s;
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  std::vector<Input> layers;
  for (std::uint32_t k = 1; k <= 3; ++k) layers.push_back(Input::of(b.add("t.pool", seed(k), {{Input::of(f)}})));
  const NodeRef s = b.add("t.stack", {}, {layers});
  b.picture(s);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(s)}}));
  const Graph g = built(b.build());
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  EXPECT_EQ(check_unit(u, DeviceClass::VulkanCore), "");
  ASSERT_EQ(u.judged.size(), 2u) << in.instance->print();
  EXPECT_EQ(u.judged[0].segment, u.judged[1].segment);
  std::vector<std::uint32_t> order;
  for (const PoolPass& x : pool_passes(*in.instance, u)) order.push_back(x.tmpl);
  EXPECT_EQ(order, (std::vector<std::uint32_t>{0, 0, 0, 1, 1})) << in.instance->print();
}

// ---- L5's checks refuse ---------------------------------------------------------------------------------------

/// The error of instantiating fill -> tint -> offset -> encode with t.tint's implementation replaced by `replacement`,
/// and the refusal's type.
std::pair<std::string, std::optional<Refusal>> refused_with_tint(const Implementation& replacement) {
  ExecOptions o;
  o.replace = [&](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    return replacement;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  if (!p.plan) return {"lowering: " + p.error, std::nullopt};
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  return {in.instance ? std::string() : in.error, in.refusal};
}
std::string with_tint(const Implementation& replacement) { return refused_with_tint(replacement).first; }

/// The same, t.tint's implementation planned by `plan` and sized by `sizes`.
std::string with_tint(std::function<Fragment(std::span<const NodeShape>, const PlanContext&)> plan,
                      std::function<Sizes(const SizeContext&)> sizes = {}) {
  Implementation i = impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, std::move(plan));
  i.exec.sizes = std::move(sizes);
  return with_tint(i);
}

TEST(L5, AGoodImplementationPasses) { EXPECT_EQ(with_tint(generic), ""); }

TEST(L5, AMissingPartIsRefused) {
  const std::string e = with_tint([](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes = {pass("half", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::output(), gpu::Access::Write, kC, 2, false, 0)})};
    return f;
  });
  EXPECT_NE(e.find("L5.parts"), std::string::npos) << e;
  EXPECT_NE(e.find("parts {0} of 2"), std::string::npos) << e;
}

TEST(L5, AReadBeforeTheLastPartIsRefused) {
  const std::string e = with_tint([](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes = {pass("first", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::output(), gpu::Access::Write, kC, 2, false, 0)}),
                pass("peek", gpu::PassKind::Compute, {use(SlotRef::output(), gpu::Access::Read, kC)}),
                pass("second", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::output(), gpu::Access::Write, kC, 2, false, 1)})};
    return f;
  });
  EXPECT_NE(e.find("L5.parts"), std::string::npos) << e;
  EXPECT_NE(e.find("peek"), std::string::npos) << e;
}

TEST(L5, ASecondBandOfARenderTargetDeclaredWriteIsRefused) {
  const std::string e = with_tint(
      [](std::span<const NodeShape>, const PlanContext&) {
        Fragment f;
        f.slots = {texture("canvas", gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled)};
        f.passes = {pass("draw", gpu::PassKind::Render,
                         {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageColorTarget, UseTemplate::kPerRepetition)},
                         Axis::Band),
                    pass("resolve", gpu::PassKind::Compute,
                         {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::Read, kC),
                          use(SlotRef::output(), gpu::Access::Write, kC)})};
        return f;
      },
      [](const SizeContext&) {
        Sizes s;
        s.bands = 2;
        return s;
      });
  EXPECT_NE(e.find("L5.target"), std::string::npos) << e;
  EXPECT_NE(e.find("draw[1]"), std::string::npos) << e;
}

TEST(L5, AJudgedSegmentThatSharesItsReadbackIsRefused) {
  const std::string e = with_tint([](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {bytes("counter"), bytes("rb1", gpu::Memory::Readback), bytes("rb2", gpu::Memory::Readback)};
    f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}),
                pass("report1", gpu::PassKind::Copy,
                     {use(SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy), use(SlotRef::own(1), gpu::Access::Write, gpu::kStageCopy)}),
                pass("work", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::ReadWrite, kC),
                      use(SlotRef::output(), gpu::Access::Write, kC)}),
                pass("report2", gpu::PassKind::Copy,
                     {use(SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy), use(SlotRef::own(2), gpu::Access::Write, gpu::kStageCopy)})};
    f.judged = {{"one", {1}}, {"two", {1, 2}}};
    return f;
  });
  EXPECT_NE(e.find("L5.readback"), std::string::npos) << e;
}

TEST(L5, AReservationBelowTheSumIsRefused) {
  const std::string e = with_tint(
      [](std::span<const NodeShape>, const PlanContext&) {
        Fragment f;
        f.slots = {bytes("data", gpu::Memory::Stream)};
        f.passes = {pass("main", gpu::PassKind::Compute,
                         {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::Read, kC),
                          use(SlotRef::output(), gpu::Access::Write, kC)})};
        return f;
      },
      [](const SizeContext&) {
        Sizes s;
        s.slots = {4096};
        s.reserve = {256};  // below its bytes
        return s;
      });
  EXPECT_NE(e.find("L5.reservation"), std::string::npos) << e;
  EXPECT_NE(e.find("stream"), std::string::npos) << e;
}

// A pass's uses of one slot are coalesced into one graph use, which records exactly the parts they wrote: it is whole
// only when one of them was whole or its parts cover the slot exactly. Each t.pool of fill -> t.pool -> t.pool ->
// encode on apple_tile has pass "halves", which writes the parts `first` of its scratch, each {part, parts}, and reads
// its input; then, when `later` is not empty, pass "rest", which writes those; then pass "use", which reads the scratch
// and the input and writes the output.
struct Coalesced {
  std::string error;
  std::vector<std::string> scratch;  // the labels of the unit's slots that hold a scratch
  bool whole = false;                // the first t.pool's "halves" use of its scratch is a whole Write
  std::optional<Refusal> refusal;    // Instantiated::refusal
  std::string refused_kind;          // the kind of the refusal's node, where it names one
  std::uint32_t first_pool = Refusal::kUnknown;  // the first t.pool's canonical node (inputs precede their consumers)
};

using Parts = std::vector<std::pair<std::uint16_t, std::uint16_t>>;

Coalesced coalesced(bool reuse, Parts first, Parts later = {}) {
  ExecOptions opts;
  opts.replace = [first, later](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.pool") return std::nullopt;
    return impl(kind, kind, "", {"t.rgba16", "", {}}, [first, later](std::span<const NodeShape>, const PlanContext&) {
      const auto parts = [](const Parts& of) {
        std::vector<UseTemplate> uses;
        for (const auto& [k, n] : of) uses.push_back(use(SlotRef::own(0), gpu::Access::Write, kC, n, false, k));
        uses.push_back(use(SlotRef::input(0), gpu::Access::Read, kC));
        return uses;
      };
      Fragment f;
      f.slots = {bytes("scratch")};
      f.passes = {pass("halves", gpu::PassKind::Compute, parts(first))};
      if (!later.empty()) f.passes.push_back(pass("rest", gpu::PassKind::Compute, parts(later)));
      f.passes.push_back(pass("use", gpu::PassKind::Compute,
                              {use(SlotRef::own(0), gpu::Access::Read, kC), use(SlotRef::input(0), gpu::Access::Read, kC),
                               use(SlotRef::output(), gpu::Access::Write, kC)}));
      return f;
    });
  };
  World w(false, DeviceClass::AppleTile, opts);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.pool", seed(1)}, {"t.pool", seed(2)}});
  const Planned p = plan_of(g, pr, w.r);
  Coalesced c;
  if (!p.plan) {
    c.error = "lowering: " + p.error;
    return c;
  }
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.reuse_scratch = reuse;
  const Instantiated in = instantiate(ctx);
  for (std::uint32_t v = 0; v < p.canonical.shape.nodes.size() && c.first_pool == Refusal::kUnknown; ++v)
    if (p.canonical.shape.nodes[v].kind == "t.pool") c.first_pool = v;
  if (!in.instance) {
    c.error = in.error;
    c.refusal = in.refusal;
    if (in.refusal && in.refusal->node < p.plan->nodes.size()) c.refused_kind = p.plan->nodes[in.refusal->node].shape.kind;
    return c;
  }
  for (const Unit& u : in.instance->units) {
    for (const std::string& l : u.labels.slots)
      if (l.find(".scratch") != std::string::npos) c.scratch.push_back(l);
    for (std::size_t p = 0; p < u.graph.passes.size(); ++p) {
      if (!u.labels.passes[p].ends_with(".halves") || u.labels.passes[p].find("#1.") == std::string::npos) continue;
      const gpu::PassDecl& pd = u.graph.passes[p];
      for (std::uint32_t k = pd.firstUse; k < pd.firstUse + pd.useCount; ++k)
        if (u.labels.slots[u.graph.uses[k].slot].find(".scratch") != std::string::npos)
          c.whole = u.graph.uses[k].access == gpu::Access::Write && u.parts[k].parts == 0;
    }
  }
  return c;
}

TEST(L5, CoalescedPartsThatLeaveOneUnwrittenAreNoWholeWrite) {
  // Parts 0 and 1 of 3 in one pass, then a read of the whole: part 2 was never written, whether or not scratch is
  // reused (reused, node 2 would read node 1's part 2).
  for (bool reuse : {false, true}) {
    const Coalesced c = coalesced(reuse, {{0, 3}, {1, 3}});
    std::string scratch;
    for (const std::string& l : c.scratch) scratch += " [" + l + "]";
    EXPECT_NE(c.error.find("L5.parts"), std::string::npos) << "reuse " << reuse << ": " << c.error << "; scratch" << scratch;
    EXPECT_NE(c.error.find(".use' reads slot "), std::string::npos) << c.error;
    EXPECT_NE(c.error.find(".scratch'"), std::string::npos) << c.error;
    EXPECT_NE(c.error.find("parts {0, 1} of 3 were written"), std::string::npos) << c.error;
  }
}

// The refusal of a read of a part never written is a Defect naming the node and the pass template that read it: the
// first t.pool's "use", template 1 of its fragment (after "halves").
TEST(L5, AReadOfAnUnwrittenPartIsADefectNamingItsNodeAndPass) {
  for (bool reuse : {false, true}) {
    const Coalesced c = coalesced(reuse, {{0, 3}, {1, 3}});
    ASSERT_NE(c.error.find("parts {0, 1} of 3 were written"), std::string::npos) << c.error;
    ASSERT_TRUE(c.refusal) << "reuse " << reuse;
    EXPECT_EQ(c.refusal->kind, Refusal::Kind::Defect);
    ASSERT_NE(c.first_pool, Refusal::kUnknown);
    EXPECT_EQ(c.refusal->node, c.first_pool) << "reuse " << reuse << ": the first t.pool, whose \"use\" reads";
    EXPECT_EQ(c.refused_kind, "t.pool");
    EXPECT_EQ(c.refusal->pass, 1u) << "reuse " << reuse << ": the pass template that read it, \"use\"";
  }
}

TEST(L5, ASinglePartCoverIsWholeInEitherDeclarationOrder) {
  // Part 0 of 1 covers the slot whichever use names it: written beside part 0 of 2, before or after it, the coalesced
  // use is one whole Write, so the later read is accepted and reuse gives node 1's scratch to node 2 in both orders.
  for (const Parts& order : {Parts{{0, 1}, {0, 2}}, Parts{{0, 2}, {0, 1}}})
    for (bool reuse : {false, true}) {
      const std::string where = "part " + std::to_string(order[0].first) + " of " + std::to_string(order[0].second) +
                                " first, reuse " + std::to_string(reuse);
      const Coalesced c = coalesced(reuse, order);
      ASSERT_EQ(c.error, "") << where;
      EXPECT_TRUE(c.whole) << where;
      if (reuse) {
        ASSERT_EQ(c.scratch.size(), 1u) << where;
        EXPECT_EQ(c.scratch[0], "t.pool#1.scratch | t.pool#2.scratch") << where;
      } else {
        EXPECT_EQ(c.scratch.size(), 2u) << where;
      }
    }
}

TEST(L5, CoalescedPartsCompletedByALaterPassStayOutOfReuse) {
  // The slot's first use writes parts 0 and 1 of 3, and the next pass part 2: a complete set before the read, so it
  // instantiates, but its first use is no whole Write, so its scratch is never another node's.
  for (bool reuse : {false, true}) {
    const Coalesced c = coalesced(reuse, {{0, 3}, {1, 3}}, {{2, 3}});
    ASSERT_EQ(c.error, "") << "reuse " << reuse;
    EXPECT_FALSE(c.whole);
    EXPECT_EQ(c.scratch.size(), 2u) << "reuse " << reuse;
    for (const std::string& l : c.scratch) EXPECT_EQ(l.find(" | "), std::string::npos) << l;
  }
}

TEST(L5, CoalescedPartsThatCoverTheSlotAreAWholeWrite) {
  // Parts 2, 0 and 1 of 3 in one pass cover the slot exactly: one whole Write, which reuse may give node 1's scratch to
  // node 2.
  for (bool reuse : {false, true}) {
    const Coalesced c = coalesced(reuse, {{2, 3}, {0, 3}, {1, 3}});
    ASSERT_EQ(c.error, "") << "reuse " << reuse;
    EXPECT_TRUE(c.whole) << "reuse " << reuse;
    if (reuse) {
      ASSERT_EQ(c.scratch.size(), 1u);
      EXPECT_EQ(c.scratch[0], "t.pool#1.scratch | t.pool#2.scratch");
    } else {
      EXPECT_EQ(c.scratch.size(), 2u);
    }
  }
}

TEST(L5, PartsOfDifferentCountsAreCountedApart) {
  // Thirds 0, 1 and 2 cover the slot whatever part of 4 is written between them; without third 2, the read of the
  // whole is still refused.
  for (bool reuse : {false, true}) {
    const Coalesced c = coalesced(reuse, {{0, 3}, {3, 4}}, {{1, 3}, {2, 3}});
    EXPECT_EQ(c.error, "") << "reuse " << reuse;
    EXPECT_EQ(c.scratch.size(), 2u) << "reuse " << reuse;
    const Coalesced d = coalesced(reuse, {{0, 3}, {3, 4}}, {{1, 3}});
    EXPECT_NE(d.error.find("L5.parts"), std::string::npos) << "reuse " << reuse << ": " << d.error;
    EXPECT_NE(d.error.find("parts {0, 1} of 3, parts {3} of 4 were written"), std::string::npos) << d.error;
  }
}

TEST(L5, APartPerRepetitionPastWhatAUseCanNameIsRefused) {
  // 65,538 bands: band 64's part of an unsplit scratch slot is part 64 of 65,538, which a use's 16 bits cannot hold
  // (narrowed, it would be part 64 of 2 beside the pass's part 0 of 2).
  const std::string e = with_tint(
      [](std::span<const NodeShape>, const PlanContext&) {
        Fragment f;
        f.slots = {bytes("scratch")};
        f.passes = {pass("bands", gpu::PassKind::Compute,
                         {use(SlotRef::own(0), gpu::Access::Write, kC, 2, false, 0),
                          use(SlotRef::own(0), gpu::Access::Write, kC, UseTemplate::kPerRepetition),
                          use(SlotRef::input(0), gpu::Access::Read, kC)},
                         Axis::Band),
                    pass("resolve", gpu::PassKind::Compute,
                         {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::Read, kC),
                          use(SlotRef::output(), gpu::Access::Write, kC)})};
        return f;
      },
      [](const SizeContext&) {
        Sizes s;
        s.bands = 65538;
        return s;
      });
  EXPECT_NE(e.find("L5.parts"), std::string::npos) << e;
  EXPECT_NE(e.find("bands[0]"), std::string::npos) << e;
  EXPECT_NE(e.find("part 0 of 65538"), std::string::npos) << e;
}

// ---- List cuts on a tile GPU ------------------------------------------------------------------------------------

/// Three render passes drawing into the node's output as their one colour attachment (a run on a tile GPU), the first
/// with `judged` also writing a readback its judged point reports.
Implementation draws(const std::string& kind, bool judged) {
  Implementation i = impl(kind, kind, "", {"t.rgba16", "", {}}, [judged](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    const std::uint32_t ct = gpu::kStageColorTarget, fr = gpu::kStageFragment;
    std::vector<UseTemplate> first{use(SlotRef::input(0), gpu::Access::Read, fr), use(SlotRef::output(), gpu::Access::Write, ct)};
    if (judged) {
      f.slots = {bytes("rb", gpu::Memory::Readback)};
      first.push_back(use(SlotRef::own(0), gpu::Access::Write, fr));
      f.judged = {{"run", {0}}};
      f.capacities = {"run"};
    }
    f.passes = {pass("draw_a", gpu::PassKind::Render, std::move(first)),
                pass("draw_b", gpu::PassKind::Render, {use(SlotRef::output(), gpu::Access::ReadWrite, ct)}),
                pass("draw_c", gpu::PassKind::Render, {use(SlotRef::output(), gpu::Access::ReadWrite, ct)})};
    return f;
  });
  if (judged) {
    i.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.slots = {sizeof(gpu::BumpCounterWords)};
      return s;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
  }
  return i;
}

ExecOptions draws_options(const std::string& kind, bool judged) {
  ExecOptions o;
  o.fusions = false;
  o.replace = [kind, judged](const std::string& k) -> std::optional<Implementation> {
    if (k != kind) return std::nullopt;
    return draws(kind, judged);
  };
  return o;
}

/// The instance of fill -> `kind` (as `draws`) -> offset -> encode on `cls` at `lists` lists a frame, fusions off;
/// its world and resolver outlive it.
struct Draws {
  World w;
  std::unique_ptr<FixedResolver> res;
  Instantiated in;
  Draws(DeviceClass cls, const std::string& kind, bool judged, Answer answer = Answer::Keep, std::uint64_t lists = 3)
      : w(false, cls, draws_options(kind, judged)) {
    const ResolvedPreset pr = w.preset({{"lists_per_frame", lists}});
    const Graph g = chain(*w.snapshot(), {{kind, kind == "t.tint" ? tint(0.1f) : seed(1)}, {"t.offset", amount(0.5f)}});
    const Planned p = plan_of(g, pr, w.r);
    if (!p.plan) {
      in.error = "lowering: " + p.error;
      return;
    }
    res = std::make_unique<FixedResolver>(w.td->device(), answer);
    in = instantiate(w.context(g, p.canonical, *p.plan, pr, *res));
  }
};

std::int64_t pass_at(const Unit& u, const std::string& part) {
  for (std::size_t k = 0; k < u.labels.passes.size(); ++k)
    if (u.labels.passes[k].find(part) != std::string::npos) return std::int64_t(k);
  return -1;
}

TEST(ListCuts, ARunOfRenderPassesOnATileGpuHasNoListBoundaryInside) {
  const Draws d(DeviceClass::AppleTile, "t.tint", false);
  const Instantiated& in = d.in;
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  const std::int64_t a = pass_at(u, "draw_a"), c = pass_at(u, "draw_c");
  ASSERT_GE(a, 0) << in.instance->print();
  ASSERT_EQ(c, a + 2) << in.instance->print();
  // Six passes at three lists would start lists at 2 and 4; the start at 2 is inside the run, and moves to its end.
  ASSERT_EQ(u.graph.passes.size(), 6u) << in.instance->print();
  ASSERT_EQ(u.graph.lists.size(), 2u) << in.instance->print();
  EXPECT_EQ(u.graph.lists[1].firstPass, std::uint32_t(c + 1)) << in.instance->print();
  EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
}

TEST(ListCuts, ALoneListStartInsideARunMovesToItsEnd) {
  // Two lists: the one start, at 3 of six passes, is inside the run and is moved, not dropped.
  const Draws d(DeviceClass::AppleTile, "t.tint", false, Answer::Keep, 2);
  ASSERT_TRUE(d.in.instance) << d.in.error;
  const Unit& u = d.in.instance->units.back();
  ASSERT_EQ(u.graph.passes.size(), 6u) << d.in.instance->print();
  ASSERT_EQ(u.graph.lists.size(), 2u) << d.in.instance->print();
  EXPECT_EQ(u.graph.lists[1].firstPass, std::uint32_t(pass_at(u, "draw_c") + 1));
}

TEST(ListCuts, VulkanCoreCutsAsBefore) {
  const Draws d(DeviceClass::VulkanCore, "t.tint", false);
  const Instantiated& in = d.in;
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  const std::size_t m = u.graph.passes.size();
  ASSERT_EQ(u.graph.lists.size(), 3u) << in.instance->print();
  EXPECT_EQ(u.graph.lists[1].firstPass, std::uint32_t(m / 3));  // inside the run: k*m/3, as before
  EXPECT_EQ(u.graph.lists[2].firstPass, std::uint32_t(2 * m / 3));
  EXPECT_GT(u.graph.lists[1].firstPass, std::uint32_t(pass_at(u, "draw_a")));
  EXPECT_LE(u.graph.lists[1].firstPass, std::uint32_t(pass_at(u, "draw_c")));
}

TEST(ListCuts, AJudgedSegmentStartInsideARunMovesToItsEnd) {
  for (DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    const Draws d(cls, "t.pool", true);
    const Instantiated& in = d.in;
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units.back();
    const std::int64_t a = pass_at(u, "draw_a"), c = pass_at(u, "draw_c");
    ASSERT_GE(a, 0);
    ASSERT_EQ(u.graph.segments.size(), 2u) << in.instance->print();
    ASSERT_EQ(u.judged.size(), 1u);
    EXPECT_EQ(u.judged[0].segment, 0u);
    // The second segment's first pass: after the run on a tile GPU; after the readback's write elsewhere.
    const std::uint32_t second = u.graph.lists[u.graph.segments[1].firstList].firstPass;
    EXPECT_EQ(second, std::uint32_t(cls == DeviceClass::AppleTile ? c + 1 : a + 1)) << in.instance->print();
    for (std::size_t l = 1; l < u.graph.lists.size() && cls == DeviceClass::AppleTile; ++l) {
      const std::uint32_t f = u.graph.lists[l].firstPass;
      EXPECT_FALSE(f > std::uint32_t(a) && f <= std::uint32_t(c)) << in.instance->print();
    }
    EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
  }
}

TEST(ListCuts, AJudgedSegmentStartThatCannotMovePastAProductsLastWriteIsRefusedByName) {
  // A producer unit: the run's last pass is its product's last write, so the segment cannot follow the run.
  const Draws t(DeviceClass::AppleTile, "t.pool_shared", true, Answer::Publish);
  const Instantiated& tile = t.in;
  ASSERT_FALSE(tile.instance);
  EXPECT_NE(tile.error.find("run of render passes"), std::string::npos) << tile.error;
  EXPECT_NE(tile.error.find("'run'"), std::string::npos) << tile.error;
  EXPECT_NE(tile.error.find("t.pool_shared"), std::string::npos) << tile.error;
  const Draws c(DeviceClass::VulkanCore, "t.pool_shared", true, Answer::Publish);
  const Instantiated& core = c.in;
  EXPECT_TRUE(core.instance) << core.error;
}

// ---- Readback roots (L4) ------------------------------------------------------------------------------------------

/// t.encode as a pool that writes its output first: clear, produce (the output and a pool, bumping a counter), report
/// (the counter into a readback its judged point names), then a tail that reads the pool. The judged readback is last
/// written after the output, so a segment ending there would leave the Readback root before the unit's last segment.
Implementation judged_encode() {
  using gpu::Access;
  Implementation i = impl("t.encode", "t.encode.judged", "", {"t.readback8", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {bytes("counter"), bytes("pool"), bytes("report", gpu::Memory::Readback), bytes("tail")};
    f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), Access::Write, gpu::kStageCopy)}),
                pass("produce", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), Access::Read, kC), use(SlotRef::output(), Access::Write, kC),
                      use(SlotRef::own(1), Access::Write, kC), use(SlotRef::own(0), Access::ReadWrite, kC)}),
                pass("report", gpu::PassKind::Copy,
                     {use(SlotRef::own(0), Access::Read, gpu::kStageCopy), use(SlotRef::own(2), Access::Write, gpu::kStageCopy)}),
                pass("tail", gpu::PassKind::Compute, {use(SlotRef::own(1), Access::Read, kC), use(SlotRef::own(3), Access::Write, kC)})};
    f.judged = {{"pool", {2}}};
    f.capacities = {"pool"};
    return f;
  });
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {sizeof(gpu::BumpCounterWords), 4 * c.learned[0].value_or(256), sizeof(gpu::BumpCounterWords), 16};
    return s;
  };
  i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
    Judgement j;
    gpu::BumpCounterWords w;
    if (words[0].size() >= sizeof w) std::memcpy(&w, words[0].data(), sizeof w);
    if (w.overflowed(gpu::BumpForm::Unguarded)) j.overflowed(0, w.demand(gpu::BumpForm::Unguarded));
    return j;
  };
  return i;
}

/// The output root's slot of a unit: the frame unit's one piece of t.encode's product.
std::int64_t encode_root(const Plan& P, const Unit& u) {
  for (std::size_t s = 0; s < u.slots.size(); ++s)
    if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && P.products[u.slots[s].index].root &&
        P.nodes[P.products[u.slots[s].index].node].shape.kind == "t.encode")
      return std::int64_t(s);
  return -1;
}

// A Readback root lies in its unit's last segment and is not kept, so its owner can hold it in that segment's hook
// (gpu::Recording::holdReadback refuses a kept slot); a judged point whose readback is written after it is judged in
// the last segment too. Overflowed there after the hold, the frame's retry writes the root again in fresh storage and
// never into the held bytes.
TEST(ReadbackRoot, IsHeldInTheLastSegmentAndARetryAfterTheHoldWritesFreshStorage) {
  ExecOptions o;
  o.fusions = false;
  o.replace = [](const std::string& k) -> std::optional<Implementation> {
    if (k != "t.encode") return std::nullopt;
    return judged_encode();
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.3f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 1u);
  const Unit& u = in.instance->units[0];
  const std::int64_t root = encode_root(*p.plan, u);
  ASSERT_GE(root, 0) << in.instance->print();
  const std::int32_t last = std::int32_t(u.graph.segments.size()) - 1;
  // No segment ends after the report: the root and the judged point share the last (here the only) segment.
  EXPECT_EQ(u.graph.segments.size(), 1u) << in.instance->print();
  EXPECT_EQ(u.slots[std::size_t(root)].last_segment, last) << in.instance->print();
  EXPECT_FALSE(u.graph.slots[std::size_t(root)].kept) << in.instance->print();
  ASSERT_EQ(u.judged.size(), 1u);
  EXPECT_EQ(std::int32_t(u.judged[0].segment), last);

  Runner run(*w.td);
  std::unique_ptr<gpu::ReadbackHold> hold;
  // On every exit: the hold dropped, then the frames released, before the device closes.
  struct Done {
    Runner& run;
    std::unique_ptr<gpu::ReadbackHold>& hold;
    ~Done() {
      hold.reset();
      run.release();
    }
  } done{run, hold};
  gpu::Refusal refused;
  bool asked = false;
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    std::span<std::byte> b = w.td->bytes(rec, std::uint32_t(root));
    std::memset(b.data(), 0xA5, b.size());  // what the GPU wrote
    if (seg == u.judged[0].segment) run.words(rec, u.judged[0].readbacks[0], over(1024, 64));
  };
  run.hook = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (std::int32_t(seg) != last) return;
    asked = true;
    gpu::Recording::ReadbackAnswer a = rec.holdReadback(std::uint32_t(root));
    hold = std::move(a.hold);
    refused = a.refused;
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_TRUE(asked);
  ASSERT_TRUE(hold) << "the output root's hold was refused (never: " << refused.never() << ")";
  ASSERT_FALSE(hold->bytes().empty());
  const std::vector<std::byte> held(hold->bytes().begin(), hold->bytes().end());
  EXPECT_TRUE(std::ranges::all_of(held, [](std::byte x) { return x == std::byte{0xA5}; }));
  EXPECT_TRUE(out[0][u.judged[0].segment].verdict.retry);

  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->units.size(), 1u);
  const Unit& r = rt.instance->units[0];
  const std::int64_t again = encode_root(*p.plan, r);
  ASSERT_GE(again, 0);
  EXPECT_FALSE(r.graph.slots[std::size_t(again)].carried);  // written again, not carried
  EXPECT_EQ(first_access(r, std::uint32_t(again)), std::optional(gpu::Access::Write));
  const std::byte* written = nullptr;
  run.before = [&](std::uint32_t, std::uint32_t, gpu::Recording& rec) {
    std::span<std::byte> b = w.td->bytes(rec, std::uint32_t(again));
    written = b.data();
    std::memset(b.data(), 0x5A, b.size());
  };
  run.hook = nullptr;
  const std::vector<UnitOutcome> second = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(second.size(), 1u) << e;
  EXPECT_EQ(all_completed(second), "");
  ASSERT_NE(written, nullptr);
  EXPECT_NE(written, hold->bytes().data()) << "the retry wrote the root into the held chunk";
  EXPECT_TRUE(std::ranges::equal(held, hold->bytes())) << "the held bytes changed under the retry";
}

// A Readback root whose last write a judged segment's end would have to pass (on a tile GPU, moved to the end of a run
// of render passes on the same attachments) is refused by name, as a Producer unit's product is; elsewhere the segment
// ends before the run and the root lies in the last segment.
TEST(ReadbackRoot, ARootTheSegmentCannotFollowIsRefusedByName) {
  // t.encode as three render passes on one colour attachment of its own, the first writing a judged readback, the last
  // writing the output (the Readback root) from its fragment stage.
  const auto replace = [](const std::string& k) -> std::optional<Implementation> {
    if (k != "t.encode") return std::nullopt;
    using gpu::Access;
    Implementation i = impl("t.encode", "t.encode.draws", "", {"t.readback8", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      const std::uint32_t ct = gpu::kStageColorTarget, fr = gpu::kStageFragment;
      f.slots = {bytes("rb", gpu::Memory::Readback),
                 texture("target", gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled)};
      f.passes = {pass("draw_a", gpu::PassKind::Render,
                       {use(SlotRef::input(0), Access::Read, fr), use(SlotRef::own(1), Access::Write, ct),
                        use(SlotRef::own(0), Access::Write, fr)}),
                  pass("draw_b", gpu::PassKind::Render, {use(SlotRef::own(1), Access::ReadWrite, ct)}),
                  pass("draw_c", gpu::PassKind::Render,
                       {use(SlotRef::own(1), Access::ReadWrite, ct), use(SlotRef::output(), Access::Write, fr)})};
      f.judged = {{"run", {0}}};
      f.capacities = {"run"};
      return f;
    });
    i.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.slots = {sizeof(gpu::BumpCounterWords), 0};
      return s;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
    return i;
  };
  for (DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    ExecOptions o;
    o.fusions = false;
    o.replace = replace;
    World w(false, cls, o);
    const ResolvedPreset pr = w.preset();
    const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.3f)}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    if (cls == DeviceClass::AppleTile) {
      ASSERT_FALSE(in.instance);
      EXPECT_NE(in.error.find("run of render passes"), std::string::npos) << in.error;
      EXPECT_NE(in.error.find("'run'"), std::string::npos) << in.error;
      EXPECT_NE(in.error.find("Readback root t.encode#"), std::string::npos) << in.error;
    } else {
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units.back();
      const std::int64_t root = encode_root(*p.plan, u);
      ASSERT_GE(root, 0);
      ASSERT_EQ(u.graph.segments.size(), 2u) << in.instance->print();
      EXPECT_EQ(u.slots[std::size_t(root)].last_segment, 1) << in.instance->print();
      EXPECT_FALSE(u.graph.slots[std::size_t(root)].kept) << in.instance->print();
    }
  }
}

// ---- The verdict and the retry -----------------------------------------------------------------------------------

const char* const kFill = "t.fill#0.t.rgba16.rgba";
const char* const kTint = "t.tint#1.t.rgba16.rgba";
const char* const kPoolB = "t.pool#2.t.rgba16.rgba";
const char* const kStack = "t.stack#3.t.rgba16.rgba";
const char* const kEncode = "t.encode#5.t.readback8.bytes";

TEST(Verdict, AnOverflowPrivateToTheFrameCarriesOnlyWhatWasWrittenBeforeIt) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  ASSERT_EQ(u.graph.segments.size(), 3u) << in.instance->print();
  ASSERT_EQ(u.judged.size(), 2u);
  // Kept: written before the overflow's segment (fill, tint) and in it (pool B's product, the stack). The root, a
  // Readback root written in the last segment, is not: its owner holds it there.
  for (const char* k : {kFill, kTint, kPoolB, kStack}) {
    const std::int64_t s = slot_of(u, k);
    ASSERT_GE(s, 0) << k;
    EXPECT_TRUE(u.graph.slots[std::size_t(s)].kept) << k;
  }
  ASSERT_GE(slot_of(u, kEncode), 0);
  EXPECT_FALSE(u.graph.slots[std::size_t(slot_of(u, kEncode))].kept);
  EXPECT_EQ(u.slots[std::size_t(slot_of(u, kEncode))].last_segment, 2);
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  ASSERT_EQ(second.segment, 1u);

  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const Verdict& v = out[0][1].verdict;
  EXPECT_TRUE(v.retry);
  EXPECT_FALSE(v.reject);  // the frame publishes nothing
  ASSERT_EQ(v.demands.size(), 1u);
  EXPECT_EQ(v.demands[0].second, 1524u);
  EXPECT_EQ(cutoff(out[0]), std::optional<std::uint32_t>(1));

  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->units.size(), 1u);
  const Unit& r = rt.instance->units[0];
  EXPECT_EQ(r.continues, std::optional<std::uint32_t>(0));
  // Of what was kept before the cutoff, the retry carries what it reads: the tint (the fill is read only by the tint).
  EXPECT_EQ(carried(r), (std::set<std::string>{kTint}));
  for (const std::string& l : r.labels.passes) {
    EXPECT_NE(l.rfind("t.fill#", 0), 0u) << l;
    EXPECT_NE(l.rfind("t.tint#", 0), 0u) << l;
  }
  // The accumulator is produced again from its first step, which writes it whole: it is not added twice.
  const std::int64_t stack = slot_of(r, kStack);
  ASSERT_GE(stack, 0);
  EXPECT_FALSE(r.graph.slots[std::size_t(stack)].carried);
  EXPECT_EQ(first_access(r, std::uint32_t(stack)), std::optional(gpu::Access::Write));
  // The pool that overflowed is sized from its demand.
  const std::int64_t pool = slot_of(r, "t.pool#4.pool");
  ASSERT_GE(pool, 0);
  EXPECT_EQ(r.graph.slots[std::size_t(pool)].bytes, 4u * 1524);  // the demand in words, 4 bytes each
  EXPECT_EQ(rt.instance->demands.size(), 1u);

  // The layer accepts every carried declaration, on the same frame.
  const std::shared_ptr<gpu::Frame> frame = run.frames[0];
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(run.frames[0], frame);
}

// Records that lie as an input's do are no use over an input made again in another order, so a retry makes them again.
TEST(Verdict, ARetryCarriesNothingThatLiesAsItsInputsDo) {
  ExecOptions o;
  o.lies_as_inputs = true;
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  ASSERT_EQ(u.judged.size(), 2u);
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(cutoff(out[0]), std::optional<std::uint32_t>(1));
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  const Unit& r = rt.instance->units[0];
  EXPECT_EQ(carried(r), std::set<std::string>{});
  for (const char* made : {"t.fill#", "t.tint#"})
    EXPECT_TRUE(std::ranges::any_of(r.labels.passes, [&](const std::string& l) { return l.starts_with(made); })) << made;
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
}

// Nor of use to another frame: a kind that keeps such a product from frame to frame isn't registered (Registry), and a plan
// in which another frame reads one is refused.
TEST(Verdict, NothingThatLiesAsItsInputsDoIsStored) {
  for (const bool lies : {false, true}) {
    ExecOptions o;
    o.lies_as_inputs = lies;
    World w(false, DeviceClass::VulkanCore, o);
    const ResolvedPreset pr = w.preset();
    const Planned kept = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.2f)}}), pr, w.r);
    EXPECT_TRUE(kept.plan) << kept.error;
    const Planned by_offset = plan_of(built(temporal_frame(*w.snapshot(), 4, 1, SceneFrames{0, 10})), pr, w.r);
    EXPECT_EQ(by_offset.plan != nullptr, !lies) << by_offset.error;
    if (lies) EXPECT_NE(by_offset.error.find("another frame reads its product, which would be stored for it, and form 't.rgba16'"), std::string::npos) << by_offset.error;
  }
}

// ---- A continued unit's CPU work ---------------------------------------------------------------------------------

/// three_segments with t.stack writing a Stream slot from the CPU: its calls counted, its slot's bytes set by `bytes`
/// (read each time the stack is sized). The tail pool overflows in the first run, so its unit is retried with the
/// stack made again.
struct StreamRetry {
  std::shared_ptr<std::atomic<std::uint32_t>> calls = std::make_shared<std::atomic<std::uint32_t>>(0);
  std::shared_ptr<std::atomic<std::uint64_t>> size = std::make_shared<std::atomic<std::uint64_t>>(4096);
  std::shared_ptr<std::atomic<std::uint64_t>> reserve = std::make_shared<std::atomic<std::uint64_t>>(8192);
  ExecOptions options() const {
    ExecOptions o;
    o.replace = [calls = calls, size = size, reserve = reserve](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.stack") return std::nullopt;
      Implementation i = impl("t.stack", "t.stack", "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
        Fragment f;
        f.slots = {bytes("uniforms", gpu::Memory::Stream)};
        f.passes = {pass("add", gpu::PassKind::Compute,
                         {use(SlotRef::input(0, SlotRef::kStep), gpu::Access::Read, kC),
                          use(SlotRef::own(0), gpu::Access::Read, kC), use(SlotRef::output(), gpu::Access::Write, kC, 0, true)},
                         Axis::Step)};
        f.cpu = true;
        return f;
      });
      i.exec.sizes = [size, reserve](const SizeContext&) {
        Sizes s;
        s.slots = {size->load()};
        s.reserve = {reserve->load()};  // room for the retry's larger size, so the frame need not grow for it
        return s;
      };
      i.exec.cpu = [calls](const CpuContext& c) {
        ++*calls;
        if (!c.stream[0].empty()) std::memset(c.stream[0].data(), 0x5A, c.stream[0].size());
      };
      return i;
    };
    return o;
  }
};

TEST(Prepare, AnUnchangedWorkOfAContinuedUnitMakesNoCpuCall) {
  StreamRetry s;
  World w(false, DeviceClass::VulkanCore, s.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const std::int64_t uniforms = slot_of(u, "t.stack#3.uniforms");
  ASSERT_GE(uniforms, 0) << in.instance->print();
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  ASSERT_EQ(second.segment, 1u);

  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  EXPECT_EQ(*s.calls, 1u);
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  const Unit& r = rt.instance->units[0];
  ASSERT_EQ(r.continues, std::optional<std::uint32_t>(0));
  ASSERT_GE(slot_of(r, "t.stack#3.uniforms"), 0) << rt.instance->print();  // the stack is made again

  // The retry's stack reads the region the first run's CPU call wrote, on the same frame: no second call.
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(*s.calls, 1u);
  const gpu::SlotDecl& d = u.graph.slots[std::size_t(uniforms)];
  const std::span<std::byte> region = run.frames[0]->stream(d.key, d.bytes).bytes;
  ASSERT_GE(region.size(), d.bytes);
  EXPECT_TRUE(std::all_of(region.begin(), region.begin() + std::ptrdiff_t(d.bytes),
                          [](std::byte b) { return b == std::byte{0x5A}; }));
}

TEST(Prepare, AContinuedUnitsStreamSlotOfAChangedSizeIsRefusedByName) {
  StreamRetry s;
  World w(false, DeviceClass::VulkanCore, s.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(*s.calls, 1u);

  *s.size = 8192;  // the retry sizes the stack's stream slot larger than the region the frame holds under its key
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  EXPECT_TRUE(again.empty());
  EXPECT_NE(e.find("t.stack#3.uniforms"), std::string::npos) << e;
  EXPECT_NE(e.find("4096"), std::string::npos) << e;
  EXPECT_NE(e.find("8192"), std::string::npos) << e;
  EXPECT_EQ(*s.calls, 1u);  // refused, not written
}

TEST(Prepare, AContinuedUnitsWorkHandedOtherSizesIsRunAgain) {
  StreamRetry s;
  World w(false, DeviceClass::VulkanCore, s.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(*s.calls, 1u);

  // Same key and bytes, but the work's sizes (what its CPU call is handed, a capacity it may upload among them) differ:
  // the region is written again.
  *s.reserve = 6144;
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(*s.calls, 2u);
}

TEST(Prepare, AContinuedUnitWhoseLastAttemptSubmittedNothingWritesAgain) {
  StreamRetry s;
  World w(false, DeviceClass::VulkanCore, s.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(*s.calls, 1u);
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  EXPECT_FALSE(rt.instance->units[0].written.empty());

  // The retry is prepared (its regions may be rewritten, by another work when its pick changed) and submits nothing:
  // the next retry does not know which work's bytes its regions hold, so it writes them again.
  run.before = nullptr;
  const std::vector<UnitOutcome> second_out = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(second_out.size(), 1u) << e;
  ASSERT_EQ(*s.calls, 1u);
  std::vector<UnitOutcome> none = second_out;
  for (SegmentOutcome& o : none[0]) o.submitted = false;
  const Instantiated unsure = retry(*rt.instance, none, ctx);
  ASSERT_TRUE(unsure.instance) << unsure.error;
  EXPECT_TRUE(unsure.instance->units[0].written.empty());
  const std::vector<UnitOutcome> again = run.run(*unsure.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(*s.calls, 2u);
}

TEST(Prepare, AUnitThatDoesNotContinueWritesItsStreamSlots) {
  StreamRetry s;
  World w(false, DeviceClass::VulkanCore, s.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  // Two frames' instances of the same graph, neither a retry: each makes its own call into a region of its own frame.
  for (std::uint32_t k = 1; k <= 2; ++k) {
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_FALSE(in.instance->units[0].continues);
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
    ASSERT_EQ(out.size(), 1u) << e;
    EXPECT_EQ(all_completed(out), "");
    EXPECT_EQ(*s.calls, k);
    const Unit& u = in.instance->units[0];
    const std::int64_t uniforms = slot_of(u, "t.stack#3.uniforms");
    ASSERT_GE(uniforms, 0);
    const gpu::SlotDecl& d = u.graph.slots[std::size_t(uniforms)];
    const std::span<std::byte> region = run.frames[0]->stream(d.key, d.bytes).bytes;
    ASSERT_GE(region.size(), d.bytes);
    EXPECT_EQ(region[0], std::byte{0x5A});
    run.release();
  }
}

// ---- Demands from an earlier instance of the frame --------------------------------------------------------------

/// The frame of three_segments under `pr`, run until its tail pool overflows (a demand of 1524 words) and retried:
/// the retry, grown, as N4 would have it before it finds the grown retry cannot bind.
struct Grown {
  World w;
  ResolvedPreset pr;
  Graph g;
  Planned p;
  std::unique_ptr<FixedResolver> res;
  InstanceContext ctx;
  Instantiated first, retried;
  explicit Grown(std::vector<std::pair<std::string, std::uint64_t>> tuning) {
    pr = w.preset(tuning);
    g = three_segments(*w.snapshot());
    p = plan_of(g, pr, w.r);
    if (!p.plan) return;
    res = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
    ctx = w.context(g, p.canonical, *p.plan, pr, *res);
    first = instantiate(ctx);
    if (!first.instance) return;
    const Unit& u = first.instance->units[0];
    const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
    Runner run(*w.td);
    run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
      if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
    };
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*first.instance, ctx, &e);
    if (out.size() == 1) retried = retry(*first.instance, out, ctx);
    run.release();
  }
};

/// Each slot's bytes by its label.
std::map<std::string, std::uint64_t> slot_bytes(const Unit& u) {
  std::map<std::string, std::uint64_t> out;
  for (std::size_t s = 0; s < u.graph.slots.size(); ++s) out[u.labels.slots[s]] = u.graph.slots[s].bytes;
  return out;
}

TEST(Demands, AFreshInstanceIsSizedByTheDemandsItIsGivenWithCapacitiesOff) {
  Grown f({{"capacities", 0}});
  ASSERT_TRUE(f.p.plan) << f.p.error;
  ASSERT_TRUE(f.first.instance) << f.first.error;
  ASSERT_TRUE(f.retried.instance) << f.retried.error;
  ASSERT_EQ(f.retried.instance->demands.size(), 1u);
  const auto& [id, demand] = *f.retried.instance->demands.begin();
  EXPECT_EQ(demand, 1524u);
  // A table that learned less, which `capacities` off does not read anyway.
  LocalCapacityTable table;
  table.learn(id, 300);
  InstanceContext ctx = f.ctx;
  ctx.capacities = &table;
  ctx.demands = f.retried.instance->demands;
  const Instantiated fresh = instantiate(ctx);
  ASSERT_TRUE(fresh.instance) << fresh.error;
  const Unit& u = fresh.instance->units[0];
  EXPECT_FALSE(u.continues);
  const std::int64_t pool = slot_of(u, "t.pool#4.pool");
  ASSERT_GE(pool, 0);
  EXPECT_EQ(u.graph.slots[std::size_t(pool)].bytes, 4u * 1524);
  // Every slot the grown retry has is the same size here; none is carried.
  const std::map<std::string, std::uint64_t> grown = slot_bytes(f.retried.instance->units[0]), mine = slot_bytes(u);
  for (const auto& [label, bytes] : grown) {
    const auto it = mine.find(label);
    ASSERT_NE(it, mine.end()) << label;
    EXPECT_EQ(it->second, bytes) << label;
  }
  EXPECT_TRUE(carried(u).empty());
  EXPECT_EQ(fresh.instance->demands, ctx.demands);
  EXPECT_EQ(table.size(), 1u);  // not written at instantiation
  EXPECT_EQ(table.get(id), std::optional<std::uint64_t>(300));
}

// SizeContext::demanded and demand tell this frame's demands from history, indexed as `learned`: history alone reads
// false (and no demand), whatever its value; a demand given fresh, carried by a retry, or reseeded from one reads true,
// and `learned` and demand() are that demand, history unread, whether it is larger or smaller than the demand. An
// index outside the fragment's capacities reads false and no demand.
TEST(Demands, DemandedTellsThisFramesDemandFromHistory) {
  struct Seen {
    std::optional<std::uint64_t> learned, demand, outside_demand;
    bool demanded = false, outside = true;
    bool operator==(const Seen&) const = default;
  };
  auto seen = std::make_shared<std::vector<Seen>>();
  ExecOptions o;
  o.wrap = [seen](const std::string& id, Executable& x) {
    if (id != "t.pool") return;
    x.sizes = [seen, inner = x.sizes](const SizeContext& c) {
      seen->push_back({c.learned.empty() ? std::nullopt : c.learned[0], c.demand(0), c.demand(1), c.demanded(0),
                       c.demanded(1)});
      return inner(c);
    };
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const CapacityId id{"t.pool", "t.pool", "pool", pr.key};
  // What every t.pool sizing of an instance saw (they share one capacity), after `make` instantiates.
  const auto one = [&](const std::string& where, const auto& make, Instantiated* keep = nullptr) -> std::optional<Seen> {
    seen->clear();
    Instantiated in = make();
    EXPECT_TRUE(in.instance) << where << ": " << in.error;
    if (keep) *keep = std::move(in);
    EXPECT_FALSE(seen->empty()) << where;
    if (seen->empty()) return std::nullopt;
    for (const Seen& s : *seen) EXPECT_EQ(s, seen->front()) << where;
    return seen->front();
  };
  const auto fresh = [&](std::optional<std::uint64_t> history, std::optional<std::uint64_t> demand) {
    return [&, history, demand] {
      LocalCapacityTable table;
      if (history) table.learn(id, *history);
      InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      ctx.capacities = &table;
      if (demand) ctx.demands[id] = *demand;
      return instantiate(ctx);
    };
  };
  const auto expect = [](const std::optional<Seen>& s, const std::string& where, std::optional<std::uint64_t> learned,
                         bool demanded) {
    ASSERT_TRUE(s) << where;
    EXPECT_EQ(s->learned, learned) << where;
    EXPECT_EQ(s->demanded, demanded) << where;
    EXPECT_EQ(s->demand, demanded ? learned : std::nullopt) << where;
    EXPECT_FALSE(s->outside) << where << ": an index outside the capacities";
    EXPECT_EQ(s->outside_demand, std::nullopt) << where;
  };
  expect(one("no value", fresh(std::nullopt, std::nullopt)), "no value", std::nullopt, false);
  expect(one("history only", fresh(10, std::nullopt)), "history only", 10, false);
  expect(one("demand this frame", fresh(std::nullopt, 4)), "demand this frame", 4, true);
  expect(one("history 4 + demand 10", fresh(4, 10)), "history 4 + demand 10", 10, true);
  expect(one("history 10 + demand 4", fresh(10, 4)), "history 10 + demand 4", 4, true);

  // Carried: pool B's judged segment overflows (over(1024, 500): 1,524), and the retry is sized from its carried demand.
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  const Unit& u = first.instance->units[0];
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*first.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  Instantiated retried;
  expect(one("carried", [&] { return retry(*first.instance, out, ctx); }, &retried), "carried", 1524, true);
  run.release();
  ASSERT_TRUE(retried.instance);
  ASSERT_EQ(retried.instance->demands.size(), 1u);
  EXPECT_EQ(retried.instance->demands.begin()->first, id);
  // Reseeded: a fresh instance given the retry's demands, over a history that learned less.
  expect(one("reseeded",
             [&] {
               LocalCapacityTable table;
               table.learn(id, 300);
               InstanceContext again = w.context(g, p.canonical, *p.plan, pr, res);
               again.capacities = &table;
               again.demands = retried.instance->demands;
               return instantiate(again);
             }),
         "reseeded", 1524, true);
}

TEST(Demands, AGivenDemandIsUsedBeforeTheLearnedTable) {
  Grown f({});
  ASSERT_TRUE(f.retried.instance) << f.retried.error;
  const auto& [id, demand] = *f.retried.instance->demands.begin();
  LocalCapacityTable table;
  table.learn(id, 300);
  InstanceContext ctx = f.ctx;
  ctx.capacities = &table;
  const Instantiated learned = instantiate(ctx);
  ASSERT_TRUE(learned.instance) << learned.error;
  const std::int64_t at = slot_of(learned.instance->units[0], "t.pool#4.pool");
  ASSERT_GE(at, 0);
  EXPECT_EQ(learned.instance->units[0].graph.slots[std::size_t(at)].bytes, 4u * 300);
  ctx.demands = {{id, demand}};
  const Instantiated fresh = instantiate(ctx);
  ASSERT_TRUE(fresh.instance) << fresh.error;
  const std::int64_t pool = slot_of(fresh.instance->units[0], "t.pool#4.pool");
  ASSERT_GE(pool, 0);
  EXPECT_EQ(fresh.instance->units[0].graph.slots[std::size_t(pool)].bytes, 4u * 1524);
}

TEST(Demands, AnIdTheInstanceDoesNotHaveIsIgnored) {
  Grown f({});
  ASSERT_TRUE(f.first.instance) << f.first.error;
  InstanceContext ctx = f.ctx;
  ctx.demands = {{CapacityId{"t.absent", "t.absent", "pool", f.pr.key}, 99999}};
  const Instantiated fresh = instantiate(ctx);
  ASSERT_TRUE(fresh.instance) << fresh.error;
  EXPECT_EQ(slot_bytes(fresh.instance->units[0]), slot_bytes(f.first.instance->units[0]));
  EXPECT_EQ(fresh.instance->capacities, f.first.instance->capacities);
  EXPECT_TRUE(fresh.instance->demands.empty());  // nothing for the caller to learn from it
}

TEST(Verdict, AProducersOverflowIsRejectedAndItsHostIsProducedAgain) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.pool_shared", seed(1)}, {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Publish);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 2u);
  const Unit& producer = in.instance->units[0];
  ASSERT_EQ(producer.kind, Unit::Kind::Producer);
  ASSERT_EQ(producer.graph.segments.size(), 2u) << in.instance->print();
  ASSERT_EQ(producer.judged.size(), 1u);
  EXPECT_EQ(producer.judged[0].segment, 0u);  // before the product's last write
  const std::uint32_t q = *producer.product;
  const ir::Hash key = in.instance->answers[q].key;
  const std::shared_ptr<gpu::Product> product = in.instance->answers[q].product;
  const auto asked = [&]() {
    return std::count_if(res.asked.begin(), res.asked.end(), [&](const ProductRequest& x) { return x.key == key; });
  };
  EXPECT_EQ(asked(), 1);

  Runner run(*w.td);
  run.pipelined = true;  // the host's segments are in flight when the producer's is judged
  run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
    if (ui == 0 && seg == 0) run.words(rec, producer.judged[0].readbacks[0], over(1024, 1));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 2u) << e;
  EXPECT_TRUE(out[0][0].verdict.retry);
  EXPECT_TRUE(out[0][0].verdict.reject);
  EXPECT_NE(out[0][1].outcome, Outcome::Completed);
  EXPECT_EQ(product->state(), gpu::ProductState::Failed);  // never published
  for (const SegmentOutcome& o : out[1]) EXPECT_EQ(o.outcome, Outcome::Invalidated);

  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  EXPECT_EQ(asked(), 2);  // asked again
  ASSERT_EQ(rt.instance->units.size(), 2u);
  EXPECT_EQ(rt.instance->units[0].continues, std::optional<std::uint32_t>(0));
  EXPECT_EQ(rt.instance->units[1].continues, std::optional<std::uint32_t>(1));
  EXPECT_TRUE(carried(rt.instance->units[1]).empty());  // the host's slots are produced again
  EXPECT_EQ(rt.instance->units[1].labels.passes, in.instance->units[1].labels.passes);

  // The product that failed is replaced, never published into again (the resolver's contract).
  const std::shared_ptr<gpu::Product> again_product = rt.instance->answers[q].product;
  ASSERT_TRUE(again_product);
  EXPECT_NE(again_product, product);

  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 2u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(product->state(), gpu::ProductState::Failed);
  EXPECT_EQ(again_product->state(), gpu::ProductState::Complete);
}

TEST(Verdict, AFailureInEachSegmentOfAThreeSegmentRecording) {
  // What the retry carries: of the slots kept and last written before the failed segment, those it reads.
  const std::set<std::string> want[3] = {{}, {kTint}, {kStack}};
  for (std::uint32_t failed = 0; failed < 3; ++failed) {
    World w;
    const ResolvedPreset pr = w.preset();
    const Graph g = three_segments(*w.snapshot());
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    Runner run(*w.td);
    run.fail = [&](std::uint32_t, std::uint32_t seg) { return seg == failed; };
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
    ASSERT_EQ(out.size(), 1u) << e;
    EXPECT_EQ(out[0][failed].outcome, Outcome::Failed) << failed;
    EXPECT_EQ(cutoff(out[0]), std::optional(failed));
    const Instantiated rt = retry(*in.instance, out, ctx);
    ASSERT_TRUE(rt.instance) << rt.error;
    EXPECT_EQ(carried(rt.instance->units[0]), want[failed]) << failed;
    run.fail = nullptr;
    const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
    ASSERT_EQ(again.size(), 1u) << failed << ": " << e;
    EXPECT_EQ(all_completed(again), "") << failed;
  }
}

// ---- Stage 7, in structure --------------------------------------------------------------------------------------

// With time_each_dispatch (test-only), the surface's hand-off follows the closing stamp of its last writer's bracket, so
// that interval holds the dispatch alone; the hand-off is still after the surface's last write.
TEST(Stage7, UnderTimeEachDispatchTheHandOffFollowsTheLastWritersBracket) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = surface_graph(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.surfaces = w.td->surfaces(gpu::Format::RGBA8Unorm, w.width, w.height, 1);
  ctx.time_each_dispatch = true;
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  std::size_t handoffs = 0;
  for (std::size_t k = 0; k < u.passes.size(); ++k) {
    if (u.passes[k].kind != PassSite::Kind::HandOff) continue;
    ++handoffs;
    ASSERT_GE(k, 2u);
    EXPECT_EQ(u.passes[k - 1].kind, PassSite::Kind::Timestamp) << in.instance->print();
    EXPECT_EQ(u.passes[k - 2].kind, PassSite::Kind::Work) << in.instance->print();
  }
  EXPECT_EQ(handoffs, 1u);
  EXPECT_EQ(check_unit(u, w.cls), "");
}

/// t.encode_surface judged on words it writes beside the surface, with a pass after it: one compute pass, or a run of three
/// render passes on one target, whose first writes the words and whose last the surface.
Implementation judged_surface(bool run) {
  Implementation i = impl("t.encode_surface", "t.encode_surface", "", {"t.surface8", "", {}}, [run](std::span<const NodeShape>, const PlanContext&) {
    using gpu::Access;
    enum Slot : std::uint32_t { Words, Mid, Tail, Target };
    const std::uint32_t ct = gpu::kStageColorTarget, fr = gpu::kStageFragment, at = run ? fr : kC;
    Fragment f;
    f.slots = {bytes("words", gpu::Memory::Readback), bytes("mid"), bytes("tail"), texture("target", gpu::Format::RGBA8Unorm, gpu::kTexColorTarget)};
    const UseTemplate input = use(SlotRef::input(0), Access::Read, at), words = use(SlotRef::own(Words), Access::Write, at),
                      surface = use(SlotRef::output(), Access::Write, at), mid = use(SlotRef::own(Mid), Access::Write, at);
    if (run)
      f.passes = {pass("draw_a", gpu::PassKind::Render, {input, words, use(SlotRef::own(Target), Access::Write, ct)}),
                  pass("draw_b", gpu::PassKind::Render, {use(SlotRef::own(Target), Access::ReadWrite, ct)}),
                  pass("draw_c", gpu::PassKind::Render, {surface, mid, use(SlotRef::own(Target), Access::ReadWrite, ct)})};
    else
      f.passes = {pass("write", gpu::PassKind::Compute, {input, words, surface, mid})}, f.slots.pop_back();
    f.passes.push_back(pass("tail", gpu::PassKind::Compute, {use(SlotRef::own(Mid), Access::Read, kC), use(SlotRef::own(Tail), Access::Write, kC)}));
    f.judged = {{"words", {Words}}};
    return f;
  });
  i.exec.sizes = [run](const SizeContext&) {
    Sizes s;
    s.slots = {16, 16, 16};
    if (run) s.slots.push_back(0);
    return s;
  };
  i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
  return i;
}

// A judged writer's segment takes its surface's hand-off along, so the hand-off is no submission of its own and doesn't
// wait for the next; also where a tile GPU moves the segment's end to the end of a run whose last pass is the writer.
TEST(Stage7, AJudgedWritersHandOffIsInItsSegment) {
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore})
    for (const bool run : {false, true})
      for (const std::uint64_t timed : {0, 1}) {
        SCOPED_TRACE(std::string(gpu::className(cls)) + (run ? " a run" : " one pass") + (timed ? " timed" : ""));
        ExecOptions o;
        o.replace = [run](const std::string& k) { return k == "t.encode_surface" ? std::optional(judged_surface(run)) : std::nullopt; };
        World w(false, cls, o);
        const ResolvedPreset pr = w.preset({{"timed", timed}});
        GraphBuilder b(*w.snapshot());
        const NodeRef f = b.add("t.fill", den1());
        b.picture(f);
        b.root(RootKind::Output, b.add("t.encode_surface", {}, {{Input::of(f)}}));
        const Graph g = built(b.build());
        const Planned p = plan_of(g, pr, w.r);
        ASSERT_TRUE(p.plan) << p.error;
        FixedResolver res(w.td->device(), Answer::Keep);
        InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
        ctx.surfaces = w.td->surfaces(gpu::Format::RGBA8Unorm, w.width, w.height, 1);
        const Instantiated in = instantiate(ctx);
        ASSERT_TRUE(in.instance) << in.error;
        const Unit& u = in.instance->units.back();
        const auto segment_of = [&](std::int64_t pass) {
          std::int64_t s = -1;
          for (const auto& seg : u.graph.segments) s += u.graph.lists[seg.firstList].firstPass <= pass;
          return s;
        };
        const std::int64_t writer = pass_at(u, run ? "draw_c" : "write"), tail = pass_at(u, "tail"), hand = pass_at(u, "handoff");
        ASSERT_TRUE(writer >= 0 && tail > writer && hand == writer + 1) << in.instance->print();
        EXPECT_EQ(u.graph.segments.size(), 2u) << in.instance->print();
        EXPECT_EQ(segment_of(hand), segment_of(writer)) << in.instance->print();
        // Elsewhere than on a tile GPU the segment ends inside the run, before the surface's writer.
        const bool inside = run && cls == DeviceClass::VulkanCore;
        EXPECT_EQ(segment_of(writer), inside ? 1 : 0) << in.instance->print();
        EXPECT_EQ(segment_of(tail), 1) << in.instance->print();
        EXPECT_EQ(u.moved_judged, run && !inside ? 1u : 0u);
        EXPECT_EQ(check_unit(u, cls), "");
      }
}

// A surface's plane is bound whole, so a byte component slot_bytes_limit would cut into parts is refused by name: every
// part would be given the same plane from its start. At the limit exactly it is one part, and is bound.
TEST(Stage7, ASurfaceFormsByteComponentThatWouldBeCutIntoPartsIsRefusedByName) {
  World w;
  Component luma;
  luma.name = "luma";
  luma.kind = gpu::SlotKind::Bytes;
  luma.record_bytes = 4;
  ASSERT_TRUE(w.r.add_form({"t.linear", {luma}, "", true}));
  NodeKind k = *w.snapshot()->kind("t.encode_surface");
  k.id = "t.encode_linear";
  ASSERT_TRUE(w.r.add_kind(k));
  add(w.r, impl(k.id, k.id, "", {"t.linear", "", {}}, generic));
  line(w.r, k.id, {k.id});
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  b.picture(f);
  b.root(RootKind::Output, b.add(k.id, {}, {{Input::of(f)}}));
  const Graph g = built(b.build());
  const std::uint64_t whole = std::uint64_t(w.width) * w.height * 4;
  const auto surface = w.td->surface({{gpu::SlotKind::Bytes, whole, {}}}, "linear");
  ASSERT_TRUE(surface.surface) << surface.what;
  for (const std::uint64_t limit : {whole, whole - 4, whole / 4}) {
    SCOPED_TRACE("a limit of " + std::to_string(limit));
    const ResolvedPreset pr = w.preset({{"slot_bytes_limit", limit}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.surfaces = {surface.surface};
    const Instantiated in = instantiate(ctx);
    if (limit == whole) {
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units.back();
      std::uint32_t planes = 0;
      for (const gpu::SlotDecl& d : u.graph.slots) planes += d.own == gpu::Ownership::EncoderSurface;
      EXPECT_EQ(planes, 1u);
      EXPECT_EQ(check_unit(u, w.cls), "");
      continue;
    }
    EXPECT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::Defect);
    EXPECT_EQ(in.refusal->node, node_of(p, k.id));
    for (const std::string part : {"t.encode_linear", "'luma'", "'t.linear'", "slot_bytes_limit"})
      EXPECT_NE(in.error.find(part), std::string::npos) << part << ": " << in.error;
    EXPECT_NE(in.error.find(std::to_string(limit == whole - 4 ? 2 : 4) + " parts"), std::string::npos) << in.error;
  }
}

TEST(Stage7, AnOverflowedFrameIsNotGivenAndItsRetryWritesTheSameSurface) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = surface_graph(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.surfaces = w.td->surfaces(gpu::Format::RGBA8Unorm, w.width, w.height, 1);
  const std::shared_ptr<gpu::Surface> surface = ctx.surfaces[0];
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const auto check = [&](const Unit& u) {
    std::int64_t plane = -1;
    for (std::size_t s = 0; s < u.graph.slots.size(); ++s)
      if (u.graph.slots[s].own == gpu::Ownership::EncoderSurface) plane = std::int64_t(s);
    ASSERT_GE(plane, 0);
    EXPECT_EQ(u.bindings.slots[std::size_t(plane)].surface, surface);
    EXPECT_EQ(first_access(u, std::uint32_t(plane)), std::optional(gpu::Access::Write));
    ASSERT_FALSE(u.graph.passes.empty());
    EXPECT_EQ(u.graph.passes.back().kind, gpu::PassKind::HandOff);
    EXPECT_EQ(u.reservation.surfaces, std::vector<std::shared_ptr<gpu::Surface>>{surface});
  };
  ASSERT_EQ(in.instance->units.size(), 1u);
  check(in.instance->units[0]);
  const Unit& u = in.instance->units[0];
  ASSERT_EQ(u.judged.size(), 1u);

  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == u.judged[0].segment) run.words(rec, u.judged[0].readbacks[0], over(1024, 64));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const Verdict& v = out[0][u.judged[0].segment].verdict;
  EXPECT_TRUE(v.retry);
  EXPECT_FALSE(v.reject);  // so the owner does not give the surface, and retries
  EXPECT_FALSE(surface->give());  // nor could it: the segment with the hand-off was never submitted

  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->units.size(), 1u);
  check(rt.instance->units[0]);
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_TRUE(surface->give());
}

// ---- Units of two frames that read each other ------------------------------------------------------------------

/// A frame whose tint (colour `mine`, at "tinted") is read by the other frame at `offset` (+1: the next frame's, -1: the
/// previous one's), and which reads the other frame's tint (colour `theirs`) through that frame's node, in its graph.
Graph frame_reading(const RegistrySnapshot& r, float mine, float theirs, std::int32_t offset) {
  GraphBuilder b(r);
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef t = b.add("t.tint", tint(mine), {{Input::of(f)}}, "tinted");
  const NodeRef o = b.add("t.tint", tint(theirs), {{Input::of(b.add("t.fill", den1(), {}, {}, offset))}}, "tinted", offset);
  const Input other = Input::frame(offset, "tinted", o);
  const NodeRef tm = b.add("t.temporal", amount(0.5f),
                           {{Input::of(t)}, {offset < 0 ? other : Input::absent()}, {offset > 0 ? other : Input::absent()}});
  b.picture(tm);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(tm)}}));
  return built(b.build());
}

/// The answer an instance took for the tint of frame offset `frame`.
const ProductAnswer& tint_answer(const Instance& I, const Plan& P, std::int32_t frame) {
  for (std::uint32_t i = 0; i < P.nodes.size(); ++i)
    if (P.nodes[i].shape.kind == "t.tint" && P.nodes[i].frame == frame) return I.answers[*P.nodes[i].main];
  ADD_FAILURE() << "no tint of frame " << frame;
  return I.answers[0];
}

TEST(Units, EitherOfTwoFramesThatReadEachOtherProducesWhatItReadsWithNothingPublished) {
  for (Answer a : {Answer::Keep, Answer::Publish})
    for (int which = 0; which < 2; ++which) {
      World w;
      const ResolvedPreset pr = w.preset();
      const Graph g = which == 0 ? frame_reading(*w.snapshot(), 0.1f, 0.2f, +1) : frame_reading(*w.snapshot(), 0.2f, 0.1f, -1);
      const Planned p = plan_of(g, pr, w.r);
      ASSERT_TRUE(p.plan) << p.error;
      FixedResolver res(w.td->device(), a);
      const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      const Instantiated in = instantiate(ctx);
      ASSERT_TRUE(in.instance) << in.error;
      // Both tints are asked of the resolver, the other frame's with offset_read; each is produced here.
      EXPECT_EQ(res.asked.size(), 2u);
      EXPECT_EQ(in.instance->units.size(), a == Answer::Publish ? 3u : 1u);
      std::size_t tints = 0;
      for (const Unit& u : in.instance->units)
        for (const std::string& l : u.labels.passes) tints += l.rfind("t.tint#", 0) == 0;
      EXPECT_EQ(tints, 2u);
      Runner run(*w.td);
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
      ASSERT_FALSE(out.empty()) << e;
      EXPECT_EQ(all_completed(out), "") << name(a) << " " << which;
      run.release();
    }
}

TEST(Units, TwoFramesReadingEachOtherShareWhatTheFirstPublished) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph ga = frame_reading(*w.snapshot(), 0.1f, 0.2f, +1), gb = frame_reading(*w.snapshot(), 0.2f, 0.1f, -1);
  const Planned pa = plan_of(ga, pr, w.r), pb = plan_of(gb, pr, w.r);
  ASSERT_TRUE(pa.plan && pb.plan) << pa.error << pb.error;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const InstanceContext ca = w.context(ga, pa.canonical, *pa.plan, pr, res), cb = w.context(gb, pb.canonical, *pb.plan, pr, res);
  // Frame A first: it publishes both tints, its own and the next frame's.
  const Instantiated ia = instantiate(ca);
  ASSERT_TRUE(ia.instance) << ia.error;
  const Instance& A = *ia.instance;
  ASSERT_EQ(A.units.size(), 3u);
  Runner run(*w.td);
  std::string e;
  ASSERT_FALSE(run.run(A, ca, &e).empty()) << e;
  // Then frame B reads both: the resolver answers Read only for what A produced.
  const Instantiated ib = instantiate(cb);
  ASSERT_TRUE(ib.instance) << ib.error;
  const Instance& B = *ib.instance;
  ASSERT_EQ(B.units.size(), 1u);
  EXPECT_EQ(tint_answer(B, *pb.plan, 0).answer, Answer::Read);
  EXPECT_EQ(tint_answer(B, *pb.plan, -1).answer, Answer::Read);
  EXPECT_EQ(tint_answer(B, *pb.plan, 0).product, tint_answer(A, *pa.plan, +1).product);
  EXPECT_EQ(tint_answer(B, *pb.plan, -1).product, tint_answer(A, *pa.plan, 0).product);
  EXPECT_TRUE(tint_answer(B, *pb.plan, -1).offset_read);
  Runner run_b(*w.td);
  const std::vector<UnitOutcome> out = run_b.run(B, cb, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  run.release();
  run_b.release();
}

// ---- A read nothing produced -------------------------------------------------------------------------------------

TEST(Reads, TheLocalResolverNeverReadsWhatNobodyProducedOrIsProducing) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = frame_reading(*w.snapshot(), 0.1f, 0.2f, +1);
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  // Asked twice before anything is recorded, it answers Publish both times (into the same products), never Read.
  const Instantiated first = instantiate(ctx);
  const Instantiated second = instantiate(ctx);
  ASSERT_TRUE(first.instance && second.instance) << first.error << second.error;
  for (const Instantiated* in : {&first, &second})
    for (std::int32_t f : {0, 1}) EXPECT_EQ(tint_answer(*in->instance, *p.plan, f).answer, Answer::Publish) << f;
  // Once the first is recorded, its products are being produced, and read.
  Runner run(*w.td);
  std::string e;
  ASSERT_FALSE(run.run(*first.instance, ctx, &e).empty()) << e;
  const Instantiated third = instantiate(ctx);
  ASSERT_TRUE(third.instance) << third.error;
  for (std::int32_t f : {0, 1}) EXPECT_EQ(tint_answer(*third.instance, *p.plan, f).answer, Answer::Read) << f;
  run.release();
  // Complete, it is read as trusted, unless a test says it is not; the hook is asked of nothing else.
  for (const bool says : {true, false}) {
    res.trusted = says ? std::function<bool(const ProductRequest&)>{} : [](const ProductRequest&) { return false; };
    for (std::int32_t f : {0, 1}) {
      ProductRequest again;
      again.key = tint_answer(*third.instance, *p.plan, f).key;
      ASSERT_EQ(res.find(again.key)->state(), gpu::ProductState::Complete) << f;
      const Resolution read = res.resolve(again);
      EXPECT_EQ(read.answer, Answer::Read) << f;
      EXPECT_EQ(read.trusted, says) << f;
    }
  }
}

TEST(Reads, AReadOfAProductNothingProducedIsRefusedByNameBeforeRecording) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = frame_reading(*w.snapshot(), 0.1f, 0.2f, +1);
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Read);  // a seeded bad resolver: Read with an empty product
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_NE(check_reads(*in.instance, 0).find("L5.read"), std::string::npos);
  Runner run(*w.td);
  std::string e;
  EXPECT_TRUE(run.run(*in.instance, ctx, &e).empty());
  EXPECT_NE(e.find("L5.read"), std::string::npos) << e;
  EXPECT_NE(e.find("which is empty"), std::string::npos) << e;
  ASSERT_EQ(run.recordings.size(), 1u);
  EXPECT_FALSE(run.recordings[0]);  // never recorded
  run.release();
}

TEST(Reads, NoReuseProducesAndKeepsEveryProductOtherFramesIncluded) {
  World w;
  const ResolvedPreset pr = w.preset({{"no_reuse", 1}});
  const Graph g = frame_reading(*w.snapshot(), 0.1f, 0.2f, -1);
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 1u);
  for (std::int32_t f : {0, -1}) {
    EXPECT_EQ(tint_answer(*in.instance, *p.plan, f).answer, Answer::Keep) << f;
    EXPECT_TRUE(tint_answer(*in.instance, *p.plan, f).asked) << f;
  }
  for (const gpu::SlotDecl& d : in.instance->units[0].graph.slots) EXPECT_NE(d.own, gpu::Ownership::SharedDerived);
  // A resolver that publishes under no_reuse is refused by name.
  struct Publishing final : Resolver {
    gpu::Device* d;
    Resolution resolve(const ProductRequest& r) override {
      return {Answer::Publish, d->product(d->derivedBudget(), r.components, r.label), {}};
    }
  } publishing;
  publishing.d = &w.td->device();
  const Instantiated refused = instantiate(w.context(g, p.canonical, *p.plan, pr, publishing));
  EXPECT_FALSE(refused.instance);
  EXPECT_NE(refused.error.find("under no_reuse"), std::string::npos) << refused.error;
}

TEST(Reads, ANeighboursNodeIsSizedAndRunOnTheFrameItBelongsTo) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = built(temporal_frame(*w.snapshot(), 4, 1, SceneFrames{0, 10}));
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  int host = 0, prev = 0, next = 0;
  ctx.frame = &host;
  ctx.frame_at = [&](std::int32_t o) -> const void* { return o < 0 ? &prev : &next; };
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  std::set<std::int32_t> seen;
  for (const Work& wk : in.instance->works) {
    const std::int32_t f = p.plan->nodes[wk.node].frame;
    seen.insert(f);
    EXPECT_EQ(wk.frame, f == 0 ? static_cast<const void*>(&host) : f < 0 ? &prev : &next) << wk.implementation;
    // Every frame's extent is the preset's output size, the neighbours' too.
    EXPECT_EQ(wk.width, w.width) << wk.implementation;
    EXPECT_EQ(wk.height, w.height) << wk.implementation;
  }
  EXPECT_EQ(seen, (std::set<std::int32_t>{-1, 0, 1}));
}


// ---- What a hit's instance holds, and the questions asked -----------------------------------------------------

TEST(Reads, AHitsInstanceHoldsNothingUnderIt) {
  // fill -> A (shared) -> B (shared) -> blur (the picture) -> encode. The first frame publishes A and B; A is then
  // evicted. The next frame reads B and asks nothing under it: no question, work, slot or unit of A or of the fill.
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.tint_shared", tint(0.4f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  std::vector<std::uint32_t> shared;  // A, then B
  std::uint32_t fill = 0;
  for (std::uint32_t i = 0; i < p.plan->nodes.size(); ++i) {
    if (p.plan->nodes[i].shape.kind == "t.tint_shared") shared.push_back(i);
    if (p.plan->nodes[i].shape.kind == "t.fill") fill = i;
  }
  ASSERT_EQ(shared.size(), 2u);
  const std::uint32_t qa = *p.plan->nodes[shared[0]].main, qb = *p.plan->nodes[shared[1]].main;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  ASSERT_EQ(first.instance->units.size(), 3u);  // A's producer, B's, the frame's
  Runner run(*w.td);
  std::string e;
  ASSERT_FALSE(run.run(*first.instance, ctx, &e).empty()) << e;
  run.release();
  const ir::Hash ka = first.instance->answers[qa].key;
  res.forget(ka);

  const Instantiated hit = instantiate(ctx);
  ASSERT_TRUE(hit.instance) << hit.error;
  const Instance& I = *hit.instance;
  EXPECT_EQ(I.answers[qb].answer, Answer::Read);
  EXPECT_FALSE(I.answers[qa].asked);
  EXPECT_EQ(std::count(res.asked().begin(), res.asked().end(), ka), 1);  // the first frame's question only
  ASSERT_EQ(I.units.size(), 1u);
  const auto under = [&](const std::string& label) {
    return label.rfind("t.tint_shared#" + std::to_string(shared[0]) + ".", 0) == 0 ||
           label.rfind("t.fill#" + std::to_string(fill) + ".", 0) == 0;
  };
  for (const Unit& u : I.units) {
    for (const std::string& l : u.labels.passes) EXPECT_FALSE(under(l)) << l;
    for (const std::string& l : u.labels.slots) EXPECT_FALSE(under(l)) << l;
  }
  for (const Work& wk : I.works) EXPECT_TRUE(wk.node != shared[0] && wk.node != fill) << wk.implementation;
  Runner again(*w.td);
  const std::vector<UnitOutcome> out = again.run(I, ctx, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  again.release();
}

TEST(Reads, TheQuestionsAndTheirOrderAreTheSameWhateverTheBuildOrder) {
  // Two shared tints over one fill, mixed: built in either order, the resolver is asked the same keys in the same order.
  World w;
  const ResolvedPreset pr = w.preset();
  std::optional<std::vector<ir::Hash>> first;
  for (int order = 0; order < 2; ++order) {
    GraphBuilder b(*w.snapshot());
    const NodeRef f = b.add("t.fill", den1());
    NodeRef t[2];
    for (int k = 0; k < 2; ++k) {
      const int which = order == 0 ? k : 1 - k;
      t[which] = b.add("t.tint_shared", tint(which == 0 ? 0.1f : 0.2f), {{Input::of(f)}});
    }
    const NodeRef m = b.add("t.mix", {}, {{Input::of(t[0])}, {Input::of(t[1])}});
    const NodeRef bl = b.add("t.blur", amount(1), {{Input::of(m)}});
    b.picture(bl);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(bl)}}));
    const Graph g = built(b.build());
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Publish);
    ASSERT_TRUE(instantiate(w.context(g, p.canonical, *p.plan, pr, res)).instance);
    std::vector<ir::Hash> keys;
    for (const ProductRequest& r : res.asked) keys.push_back(r.key);
    EXPECT_EQ(keys.size(), 2u);
    if (!first) first = keys;
    else EXPECT_EQ(keys, *first);
  }
}

// ---- A stored product's split and description -----------------------------------------------------------------

/// Today's 3D frame at one step, 160x160 under a 64 KiB slot limit: the view's store is cut into 2 parts at its first
/// size, and into 4 with a learned capacity of 4000 records.
struct SplitWorld {
  World w{true};
  ResolvedPreset pr;
  Graph g;
  Planned p;
  std::uint32_t view = 0, q = 0;
  std::string store;
  SplitWorld() {
    w.width = w.height = 160;
    pr = w.preset({{"slot_bytes_limit", 65536}});
    g = built(today_3d(*w.snapshot(), 1, false, false));
    p = plan_of(g, pr, w.r);
    for (std::uint32_t i = 0; p.plan && i < p.plan->nodes.size(); ++i)
      if (p.plan->nodes[i].shape.kind == "engine.view3d") view = i;
    if (p.plan) q = *p.plan->nodes[view].main;
    store = "engine.view3d#" + std::to_string(view) + ".y10.v1.store";
  }
  std::vector<std::uint64_t> store_slots(const Unit& u) const {
    std::vector<std::uint64_t> bytes;
    for (std::size_t s = 0; s < u.labels.slots.size(); ++s)
      if (u.labels.slots[s].find(store) != std::string::npos) bytes.push_back(u.graph.slots[s].bytes);
    return bytes;
  }
};

TEST(Reads, AReaderTakesTheSplitTheProductWasStoredAt) {
  SplitWorld s;
  ASSERT_TRUE(s.p.plan) << s.p.error;
  LocalCapacityTable small, big;
  {
    FixedResolver probe(s.w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, probe));
    ASSERT_TRUE(in.instance) << in.error;
    for (const CapacityId& id : in.instance->capacities)
      if (id.kind == "engine.view3d" && id.role == "store") big.learn(id, 4000);
    ASSERT_EQ(big.size(), 1u);
  }
  std::optional<ir::Hash> key;
  for (int order = 0; order < 2; ++order) {
    LocalCapacityTable& producer_table = order == 0 ? small : big;
    LocalCapacityTable& reader_table = order == 0 ? big : small;
    const std::size_t stored = order == 0 ? 2 : 4, own = order == 0 ? 4 : 2;
    const std::string where = order == 0 ? "stored in 2 parts, read by a frame that counts 4"
                                         : "stored in 4 parts, read by a frame that counts 2";
    LocalResolver res(s.w.td->device(), s.w.td->device().derivedBudget());
    const InstanceContext pc = s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, res, nullptr, &producer_table);
    const Instantiated made = instantiate(pc);
    ASSERT_TRUE(made.instance) << where << ": " << made.error;
    const ProductAnswer& pa = made.instance->answers[s.q];
    ASSERT_EQ(pa.answer, Answer::Publish) << where;
    EXPECT_EQ(s.store_slots(made.instance->units[*pa.unit]).size(), stored) << where;
    if (!key) key = pa.key;
    EXPECT_EQ(pa.key, *key) << where;  // one key at either split: no part count is in it
    Runner run(*s.w.td);
    std::string e;
    ASSERT_FALSE(run.run(*made.instance, pc, &e).empty()) << where << ": " << e;

    // What the reader would produce itself: the other count.
    FixedResolver keep(s.w.td->device(), Answer::Keep);
    const Instantiated mine =
        instantiate(s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, keep, nullptr, &reader_table));
    ASSERT_TRUE(mine.instance) << where << ": " << mine.error;
    EXPECT_EQ(s.store_slots(mine.instance->units.back()).size(), own) << where;

    // Reading, it binds the whole stored component at the stored split, and runs.
    const InstanceContext rc = s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, res, nullptr, &reader_table);
    const Instantiated read = instantiate(rc);
    ASSERT_TRUE(read.instance) << where << ": " << read.error;
    ASSERT_EQ(read.instance->answers[s.q].answer, Answer::Read) << where;
    const gpu::Product& product = *read.instance->answers[s.q].product;
    const std::vector<std::uint64_t> bound = s.store_slots(read.instance->units.back());
    ASSERT_EQ(bound.size(), stored) << where;
    for (std::size_t k = 0; k < stored; ++k) EXPECT_EQ(bound[k], product.component(4 + k).bytes) << where << ", part " << k;
    Runner reader(*s.w.td);
    const std::vector<UnitOutcome> out = reader.run(*read.instance, rc, &e);
    ASSERT_FALSE(out.empty()) << where << ": " << e;
    EXPECT_EQ(all_completed(out), "") << where;
    reader.release();
    run.release();
  }
}

TEST(Reads, AReadNodesIdsProductionIsSizedAsThisFrameSizesIt) {
  // The view's product is stored with its store in 2 parts. A frame that counts 4 reads it and asks for ids, so the view
  // is produced once more for its ids; that production's main product, which only it reads, takes this frame's own
  // split and sizes (4 parts), never the stored product's, which would be too small for what it writes.
  SplitWorld s;
  ASSERT_TRUE(s.p.plan) << s.p.error;
  LocalCapacityTable small, big;
  {
    FixedResolver probe(s.w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, probe));
    ASSERT_TRUE(in.instance) << in.error;
    for (const CapacityId& id : in.instance->capacities)
      if (id.kind == "engine.view3d" && id.role == "store") big.learn(id, 4000);
    ASSERT_EQ(big.size(), 1u);
  }
  LocalResolver res(s.w.td->device(), s.w.td->device().derivedBudget());
  const InstanceContext pc = s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, res, nullptr, &small);
  const Instantiated made = instantiate(pc);
  ASSERT_TRUE(made.instance) << made.error;
  Runner run(*s.w.td);
  std::string e;
  ASSERT_FALSE(run.run(*made.instance, pc, &e).empty()) << e;

  const Graph gi = built(today_3d(*s.w.snapshot(), 1, true, false));
  const Planned pi = plan_of(gi, s.pr, s.w.r);
  ASSERT_TRUE(pi.plan) << pi.error;
  std::optional<std::uint32_t> view;
  for (std::uint32_t i = 0; i < pi.plan->nodes.size(); ++i)
    if (pi.plan->nodes[i].shape.kind == "engine.view3d") view = i;
  ASSERT_TRUE(view);
  const std::uint32_t q = *pi.plan->nodes[*view].main;
  const InstanceContext rc = s.w.context(gi, pi.canonical, *pi.plan, s.pr, res, nullptr, &big);
  const Instantiated read = instantiate(rc);
  ASSERT_TRUE(read.instance) << read.error;
  ASSERT_EQ(read.instance->answers[q].answer, Answer::Read);
  const Unit& frame = read.instance->units.back();
  const std::string v = "engine.view3d#" + std::to_string(*view);
  std::size_t stored_parts = 0, shadow_parts = 0;
  std::uint64_t shadow_bytes = 0;
  for (std::size_t sl = 0; sl < frame.labels.slots.size(); ++sl) {
    const std::string& l = frame.labels.slots[sl];
    if (l.find(v + ".y10.v1.store") != std::string::npos) ++stored_parts;
    if (l.find(v + ".shadow.y10.v1.store") != std::string::npos) {
      ++shadow_parts;
      shadow_bytes += frame.graph.slots[sl].bytes;
    }
  }
  EXPECT_EQ(stored_parts, 2u);  // the product read, at its stored split
  EXPECT_EQ(shadow_parts, 4u);  // the ids production's own, at this frame's
  EXPECT_EQ(shadow_bytes, 4000u * 64);
  Runner reader(*s.w.td);
  const std::vector<UnitOutcome> out = reader.run(*read.instance, rc, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  reader.release();
  run.release();
}

TEST(Verdict, ASharedProductAProducerKeptIsCarriedAndNotAskedAgain) {
  // fill -> A (shared, kept) -> pool (judged) -> B (shared, published, judged) -> offset -> encode. B's producer unit
  // holds A, kept and written in its first segment; B's pool overflows in its second. The retry carries A without
  // asking for it again, though the resolver would now answer publish.
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.pool", seed(1)}, {"t.pool_shared", seed(2)},
                              {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  std::optional<std::uint32_t> a, b;
  for (std::uint32_t i = 0; i < p.plan->nodes.size(); ++i) {
    if (p.plan->nodes[i].shape.kind == "t.tint_shared") a = i;
    if (p.plan->nodes[i].shape.kind == "t.pool_shared") b = i;
  }
  ASSERT_TRUE(a && b);
  const std::uint32_t qa = *p.plan->nodes[*a].main, qb = *p.plan->nodes[*b].main;
  ir::Hash ka;
  {
    FixedResolver probe(w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, probe));
    ASSERT_TRUE(in.instance) << in.error;
    ka = in.instance->answers[qa].key;
  }
  int asked_a = 0;
  FixedResolver res(w.td->device(), Answer::Publish);
  res.by = [&](const ProductRequest& r) {
    if (r.key == ka) return ++asked_a == 1 ? Answer::Keep : Answer::Publish;
    return Answer::Publish;
  };
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->answers[qa].answer, Answer::Keep);
  const std::uint32_t pu = *in.instance->answers[qb].unit;
  const Unit& producer = in.instance->units[pu];
  const JudgedSegment* jb = nullptr;
  for (const JudgedSegment& j : producer.judged)
    if (in.instance->works[j.work].node == *b) jb = &j;
  ASSERT_TRUE(jb);
  ASSERT_GT(jb->segment, 0u);  // A's slot is written in an earlier segment
  const std::string a_slot = "t.tint_shared#" + std::to_string(*a) + ".";
  ASSERT_GE(slot_of(producer, a_slot), 0);

  Runner run(*w.td);
  run.pipelined = true;
  run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
    if (ui == pu && seg == jb->segment) run.words(rec, jb->readbacks[0], over(1024, 1));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), in.instance->units.size()) << e;

  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  EXPECT_EQ(asked_a, 1);  // not asked again
  EXPECT_TRUE(rt.instance->answers[qa].carried);
  for (const Unit& u : rt.instance->units) EXPECT_NE(u.product, std::optional<std::uint32_t>(qa));
  const Unit& again = rt.instance->units[*rt.instance->answers[qb].unit];
  bool carried_a = false;
  for (const std::string& l : carried(again)) carried_a |= l.rfind(a_slot, 0) == 0;
  EXPECT_TRUE(carried_a) << rt.instance->print();
  run.before = nullptr;
  const std::vector<UnitOutcome> done = run.run(*rt.instance, ctx, &e);
  ASSERT_FALSE(done.empty()) << e;
  EXPECT_EQ(all_completed(done), "");
  run.release();
}

TEST(Verdict, AnOverflowThatAddsPartsToAPublishedProductPublishesANewOne) {
  // The view publishes with its store in 2 parts; the store overflows with a demand of 4000 records, so the retry's
  // store takes 4. The resolver replaces the failed product with one at the new split (never resizing it), and the
  // retry runs.
  SplitWorld s;
  ASSERT_TRUE(s.p.plan) << s.p.error;
  LocalResolver res(s.w.td->device(), s.w.td->device().derivedBudget());
  const InstanceContext ctx = s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const std::uint32_t pu = *in.instance->answers[s.q].unit;
  const Unit& producer = in.instance->units[pu];
  ASSERT_EQ(producer.judged.size(), 1u);
  ASSERT_EQ(producer.judged[0].readbacks.size(), 2u);
  const std::shared_ptr<gpu::Product> before = in.instance->answers[s.q].product;
  EXPECT_EQ(before->components(), 6u);  // four textures and the store in 2 parts
  Runner run(*s.w.td);
  run.pipelined = true;
  run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
    if (ui == pu && seg == producer.judged[0].segment) run.words(rec, producer.judged[0].readbacks[1], over(2000, 2000));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), in.instance->units.size()) << e;
  EXPECT_EQ(before->state(), gpu::ProductState::Failed);

  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  const std::shared_ptr<gpu::Product> after = rt.instance->answers[s.q].product;
  ASSERT_TRUE(after);
  EXPECT_NE(after, before);
  EXPECT_EQ(after->components(), 8u);  // the store in 4 parts
  EXPECT_EQ(s.store_slots(rt.instance->units[*rt.instance->answers[s.q].unit]).size(), 4u);
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_FALSE(again.empty()) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(after->state(), gpu::ProductState::Complete);
  EXPECT_EQ(before->state(), gpu::ProductState::Failed);
  run.release();
}

// A malformed resolver reply (a product to publish into whose components are not the request's, a Read whose split
// does not describe the product it returns) is the resolver's, outside its contract: untyped. A stored product whose
// form differs from this frame's (a texture's format or extent, a component's kind) is a Defect.
TEST(Refusals, AMalformedResolverReplyIsUntypedAndAStoredFormMismatchIsADefect) {
  World w;  // 64x64
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  const std::uint32_t usage = w.r.form("t.rgba16")->components[0].usage;
  struct Stored final : Resolver {
    gpu::Device* d = nullptr;
    Answer a = Answer::Read;
    gpu::ComponentDesc c;
    std::vector<std::uint32_t> split;
    Resolution resolve(const ProductRequest& r) override {
      return {a, d->product(d->derivedBudget(), {c}, r.label), split};
    }
  };
  const auto tex = [&](gpu::Format f, std::uint32_t wd, std::uint32_t ht) {
    gpu::ComponentDesc c;
    c.kind = gpu::SlotKind::Texture;
    c.texture = {f, wd, ht, 1, 1, 1, usage};
    c.label = "t.rgba16.rgba";
    return c;
  };
  gpu::ComponentDesc bytes;
  bytes.kind = gpu::SlotKind::Bytes;
  bytes.bytes = 64 * 64 * 8;
  bytes.label = "t.rgba16.rgba";
  const gpu::ComponentDesc right = tex(gpu::Format::RGBA16Float, 64, 64);
  struct Case {
    const char* what;
    Answer a;
    gpu::ComponentDesc c;
    std::vector<std::uint32_t> split;
    std::optional<Refusal::Kind> kind;
  };
  const std::vector<Case> cases = {
      {"read at another extent", Answer::Read, tex(gpu::Format::RGBA16Float, 32, 32), {}, Refusal::Kind::Defect},
      {"read in another format", Answer::Read, tex(gpu::Format::R32Float, 64, 64), {}, Refusal::Kind::Defect},
      {"read as bytes", Answer::Read, bytes, {}, Refusal::Kind::Defect},
      {"read, a split of two slots for its one", Answer::Read, right, {2}, std::nullopt},
      {"read, a split of two components for its form's one", Answer::Read, right, {1, 1}, std::nullopt},
      {"published into at another extent", Answer::Publish, tex(gpu::Format::RGBA16Float, 32, 32), {}, std::nullopt},
  };
  for (const Case& c : cases) {
    Stored res;
    res.d = &w.td->device();
    res.a = c.a;
    res.c = c.c;
    res.split = c.split;
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    ASSERT_FALSE(in.instance) << c.what;
    ASSERT_EQ(in.refusal.has_value(), c.kind.has_value()) << c.what;
    if (c.kind) EXPECT_EQ(in.refusal->kind, *c.kind) << c.what;
  }
}

TEST(Reads, AStoredProductOfAnotherDescriptionIsRefusedByName) {
  // Every frame's extent is the preset's output size, which the preset key holds, so a product of one key is at this
  // frame's extent. One the store gives at another extent, format or kind is refused by name before recording,
  // whether read or published into.
  World w;  // 64x64
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  const std::uint32_t usage = w.r.form("t.rgba16")->components[0].usage;
  struct Stored final : Resolver {
    gpu::Device* d = nullptr;
    Answer a = Answer::Read;
    gpu::ComponentDesc c;
    Resolution resolve(const ProductRequest& r) override { return {a, d->product(d->derivedBudget(), {c}, r.label), {}}; }
  };
  const auto tex = [&](gpu::Format f, std::uint32_t wd, std::uint32_t ht) {
    gpu::ComponentDesc c;
    c.kind = gpu::SlotKind::Texture;
    c.texture = {f, wd, ht, 1, 1, 1, usage};
    c.label = "t.rgba16.rgba";
    return c;
  };
  gpu::ComponentDesc bytes;
  bytes.kind = gpu::SlotKind::Bytes;
  bytes.bytes = 64 * 64 * 8;
  bytes.label = "t.rgba16.rgba";
  struct Case {
    Answer a;
    gpu::ComponentDesc c;
    const char* want;  // in the error; empty: instantiates
  };
  const std::vector<Case> cases = {
      {Answer::Read, tex(gpu::Format::RGBA16Float, 64, 64), ""},
      {Answer::Read, tex(gpu::Format::RGBA16Float, 32, 32), "is stored as format"},
      {Answer::Read, tex(gpu::Format::R32Float, 64, 64), "is stored as format"},
      {Answer::Read, bytes, "is stored as bytes"},
      {Answer::Publish, tex(gpu::Format::RGBA16Float, 64, 64), ""},
      {Answer::Publish, tex(gpu::Format::RGBA16Float, 32, 32), "the product to publish into"},
  };
  for (const Case& c : cases) {
    Stored res;
    res.d = &w.td->device();
    res.a = c.a;
    res.c = c.c;
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    const std::string where = std::string(name(c.a)) + " " + std::to_string(std::uint32_t(c.c.texture.format)) + " " +
                              std::to_string(c.c.texture.width) + "x" + std::to_string(c.c.texture.height);
    if (!*c.want) {
      EXPECT_TRUE(in.instance) << where << ": " << in.error;
      continue;
    }
    EXPECT_FALSE(in.instance) << where;
    EXPECT_NE(in.error.find(c.want), std::string::npos) << where << ": " << in.error;
    EXPECT_NE(in.error.find("t.tint_shared"), std::string::npos) << where << ": " << in.error;
  }
  // The read case names both extents.
  Stored res;
  res.d = &w.td->device();
  res.c = tex(gpu::Format::RGBA16Float, 32, 32);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  EXPECT_NE(in.error.find("at 32x32, and this frame reads it as format"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find("at 64x64"), std::string::npos) << in.error;
  // A preset with no output size is refused by name: it is every frame's extent.
  std::string e;
  const std::optional<ResolvedPreset> none = preset_for(w.r, w.cls, {}, 1, 0, 0, &e);
  ASSERT_TRUE(none) << e;
  FixedResolver keep(w.td->device(), Answer::Keep);
  const Instantiated no_size = instantiate(w.context(g, p.canonical, *p.plan, *none, keep));
  EXPECT_FALSE(no_size.instance);
  EXPECT_NE(no_size.error.find("no output size"), std::string::npos) << no_size.error;
}


// ---- Output kinds ----------------------------------------------------------------------------------------------

// No output asked for is a legal ask: the frame unit starts from the picture, so a graph with no output root and no
// cache write instantiates and produces the picture; with the ids root alone, too.
TEST(OutputKinds, NoOutputStillProducesThePicture) {
  World s(true);
  for (bool ids : {false, true}) {
    GraphBuilder b(*s.snapshot());
    const std::array<float, 2> size{64, 64};
    const NodeRef ov = b.add("engine.overlay2d", {Value::of(ir::blake3({})), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
    const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                               {{Input::absent()}, {Input::of(ov)}});
    b.picture(comp);
    if (ids) b.root(RootKind::Ids, comp);
    const BuildResult r = b.build();
    ASSERT_TRUE(r.graph) << (r.errors.empty() ? "" : r.errors[0].to_string());
    const ResolvedPreset pr = s.preset();
    const Planned p = plan_of(*r.graph, pr, s.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver keep(s.td->device(), Answer::Keep);
    const Instantiated in = instantiate(s.context(*r.graph, p.canonical, *p.plan, pr, keep));
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units.back();
    EXPECT_GE(slot_of(u, "t.picture."), 0) << "ids " << ids;
    EXPECT_LT(slot_of(u, "t.readback8."), 0) << "ids " << ids;
  }
}

// ---- Records: a table of records, read whole ---------------------------------------------------------------------

ProductType records() { return {Domain::Data, Structure::Records, Coverage::None, {}}; }

/// t.rec.make (stage 1: a table of `rows` records of 16 bytes, its size from Executable::outputs unless `unsized`, with a
/// reach of `reach`), t.rec.use (stage 6: `in` and a Records `table`), the byte form t.records; with `make_form` and
/// `use_forms` as the implementations' forms.
struct RecordsWorld {
  World w;
  std::string error;  // the first registration refused
  explicit RecordsWorld(std::string make_form = "t.records", std::vector<std::string> use_table = {},
                        bool unsized = false, std::uint32_t reach = 0, std::uint32_t row_bytes = 16,
                        std::uint32_t use_reach = 0, DeviceClass cls = DeviceClass::VulkanCore) : w(false, cls) {
    Component rows;
    rows.name = "rows";
    rows.kind = gpu::SlotKind::Bytes;
    rows.record_bytes = 16;
    w.r.add_form({"t.records", {rows}, "", false});
    NodeKind make;
    make.id = "t.rec.make";
    make.stage = Stage::Data;
    make.params = {u32("rows")};
    make.output = fixed(records());
    if (reach) {
      make.reach = [reach](std::span<const Value>) { return reach; };
      make.entity = EntityRule::Keep;
    }
    w.r.add_kind(std::move(make));
    NodeKind use;
    use.id = "t.rec.use";
    use.stage = Stage::Frame;
    use.inputs = {port("in", display()), port("table", records())};
    use.output = as_port(0);
    if (use_reach) {
      use.reach = [use_reach](std::span<const Value>) { return use_reach; };
      use.entity = EntityRule::Keep;
    }
    w.r.add_kind(std::move(use));
    Implementation m = impl("t.rec.make", "t.rec.make", "", {make_form, "", {}}, generic);
    if (!unsized)
      m.exec.outputs = [row_bytes](const SizeContext& c) {
        return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(c.nodes[0]->params[0].u) * row_bytes}};
      };
    const auto add_one = [&](Implementation i) {
      std::string e;
      if (!w.r.add_implementation(std::move(i), &e) && error.empty()) error = e;
    };
    add_one(std::move(m));
    if (error.empty()) line(w.r, "t.rec.make", {"t.rec.make"});
    add_one(impl("t.rec.use", "t.rec.use", "", {"t.rgba16", "", {{}, use_table}}, generic));
    if (error.find("t.rec.use") == std::string::npos) line(w.r, "t.rec.use", {"t.rec.use"});
  }
  /// fill -> use.in, make(rows) -> use.table; use is the picture, under an encode root.
  BuildResult graph(std::uint32_t rows = 37) const {
    GraphBuilder b(*w.snapshot());
    const NodeRef use = b.add("t.rec.use", {}, {{Input::of(b.add("t.fill", den1()))}, {Input::of(b.add("t.rec.make", {Value::u32(rows)}))}});
    b.picture(use);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(use)}}));
    return b.build();
  }
};

// Five independent tables, each read only by its own judged draw. Hoisting the unjudged writes ahead of
// every judged pass, or starting all the draws abreast, holds all five tables at once. Count actual live
// slots (not just the order of the draws); one draw may need two tables together.
TEST(MemoryOrder, WideTablesLastOnlyUntilTheirDraw) {
  for (const auto cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const auto& [abreast, pair, recycle] :
         {std::tuple{false, false, false}, {true, false, false}, {false, true, false}, {true, false, true}}) {
      SCOPED_TRACE(::testing::Message() << gpu::className(cls) << " abreast=" << abreast << " pair=" << pair << " recycle=" << recycle);
      RecordsWorld rw("t.records", {}, false, 0, 16, 0, cls);
      World& w = rw.w;
      NodeKind draw;
      draw.id = "t.rec.draw";
      draw.stage = Stage::Frame;
      draw.inputs = {port("in", display()), port("tables", records())};
      draw.inputs[1].list = true;
      draw.output = as_port(0);
      w.r.add_kind(std::move(draw));
      Implementation i = impl("t.rec.draw", "t.rec.draw", "", {"t.rgba16", "", {}},
                              [=](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = generic(s, c);
        f.slots = {bytes("report", gpu::Memory::Readback)};
        f.passes.push_back(pass("report", gpu::PassKind::Compute,
                                {use(SlotRef::output(), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::Write, kC)}));
        f.judged = {{"draw", {0}}};
        f.abreast = abreast;
        f.recyclable = recycle;
        return f;
      });
      i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
      add(w.r, std::move(i));
      line(w.r, "t.rec.draw", {"t.rec.draw"});

      GraphBuilder b(*w.snapshot());
      const NodeRef fill = b.add("t.fill", den1());
      std::vector<Input> layers;
      std::uint32_t rows = 1u << 22;  // 64 MiB per table; distinct seeds keep them distinct
      for (int k = 0; k < 5; ++k) {
        std::vector<Input> tables{Input::of(b.add("t.rec.make", {Value::u32(rows++)}))};
        if (pair && k == 2) tables.push_back(Input::of(b.add("t.rec.make", {Value::u32(rows++)})));
        // When there's also a separate judged picture per draw, delaying the tables behind every
        // ready pass would simply make all five pictures live side by side instead.
        const NodeRef picture = pair ? b.add("t.pool", seed(k + 1), {{Input::of(fill)}}) : fill;
        layers.push_back(Input::of(b.add("t.rec.draw", {}, {{Input::of(picture)}, tables})));
      }
      const NodeRef picture = b.add("t.stack", {}, {layers});
      b.picture(picture);
      b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(picture)}}));
      const Graph g = built(b.build());
      const ResolvedPreset pr = w.preset();
      const Planned p = plan_of(g, pr, w.r);
      ASSERT_TRUE(p.plan) << p.error;
      FixedResolver res(w.td->device(), Answer::Keep);
      InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      ctx.keep_roots_only = true;
      const Instantiated in = instantiate(ctx);
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units.back();
      EXPECT_EQ(check_unit(u, cls), "");
      if (recycle) EXPECT_EQ(u.recycling.views, 5u) << in.instance->print();
      std::set<std::uint32_t> live;
      std::size_t peak = 0, made = 0;
      for (const auto& use : u.graph.uses) {
        if (u.graph.slots[use.slot].bytes < (1ull << 26)) continue;
        if (use.access == gpu::Access::Write) {
          live.insert(use.slot);
          ++made;
          peak = std::max(peak, live.size());
        } else {
          EXPECT_EQ(live.erase(use.slot), 1u);
        }
      }
      EXPECT_TRUE(live.empty());
      EXPECT_EQ(made, pair ? 6u : 5u);
      EXPECT_EQ(peak, pair ? 2u : 1u) << in.instance->print();
      // The device packs by barrier step, not by pass: a draw's report is a separate step and gives
      // the next table its predecessor's space, with a little room for alignment and unequal sizes.
      EXPECT_LT(u.reservation.scratch, (pair ? 129ull : 65ull) << 20) << in.instance->print();

      if (pair) {
        int live_pictures = 0;
        for (const auto& label : u.labels.passes) {
          if (label.starts_with("t.pool#") && label.ends_with(".consume")) ++live_pictures;
          if (label.starts_with("t.rec.draw#") && label.ends_with(".main")) --live_pictures;
          ASSERT_LE(live_pictures, 1) << in.instance->print();
        }
        EXPECT_EQ(live_pictures, 0);
      }

      // With carry enabled, a refusal of the third draw keeps only the first two tables and draws.
      // A write delayed past the second verdict must run again, not be read as if already accepted.
      if (pair || recycle || abreast) continue;
      ctx.keep_roots_only = false;
      const Instantiated first = instantiate(ctx);
      ASSERT_TRUE(first.instance) << first.error;
      const Unit& unit = first.instance->units.back();
      ASSERT_EQ(unit.judged.size(), 5u);
      std::vector<UnitOutcome> out(1, UnitOutcome(unit.graph.segments.size()));
      out.front()[unit.judged[2].segment].verdict.retry = true;
      const Instantiated again = retry(*first.instance, out, ctx);
      ASSERT_TRUE(again.instance) << again.error;
      const Unit& next = again.instance->units.back();
      EXPECT_EQ(check_unit(next, cls), "");
      EXPECT_EQ(next.judged.size(), 3u);
      EXPECT_EQ(std::ranges::count_if(next.labels.passes, [](const auto& name) { return name.starts_with("t.rec.make#"); }), 3);
    }
}

// A Records product is a byte slot whose size is its implementation's outputs, read whole by its consumer.
TEST(Records, AProducerAndAConsumerLowerAndInstantiate) {
  RecordsWorld rw;
  ASSERT_EQ(rw.error, "");
  const BuildResult b = rw.graph(37);
  ASSERT_TRUE(b.graph) << (b.errors.empty() ? "" : b.errors[0].to_string());
  const ResolvedPreset pr = rw.w.preset();
  const Planned p = plan_of(*b.graph, pr, rw.w.r);
  ASSERT_TRUE(p.plan) << p.error;
  bool typed = false;
  for (const PlanNode& n : p.plan->nodes)
    if (n.shape.kind == "t.rec.make") typed = n.shape.type.structure == Structure::Records;
  EXPECT_TRUE(typed);
  FixedResolver keep(rw.w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(rw.w.context(*b.graph, p.canonical, *p.plan, pr, keep));
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  const std::int64_t s = slot_of(u, "t.records.rows");
  ASSERT_GE(s, 0);
  EXPECT_EQ(u.graph.slots[std::size_t(s)].kind, gpu::SlotKind::Bytes);
  EXPECT_EQ(u.graph.slots[std::size_t(s)].bytes, 37u * 16u);
}

// T1 both ways, on structure alone (Data and no coverage on each side): a Records table into t.grade's Data/PerPixel
// field port, and a Data/PerPixel field into a Records port.
TEST(Records, ARecordsProductFeedsOnlyARecordsPortAndARecordsPortReadsOnlyRecords) {
  RecordsWorld rw;
  ASSERT_EQ(rw.error, "");
  GraphBuilder a(*rw.w.snapshot());
  const NodeRef t = a.add("t.grade", {Value::f32(1)},
                          {{Input::of(a.add("t.fill", den1()))}, {Input::of(a.add("t.rec.make", {Value::u32(4)}))}});
  a.picture(t);
  a.root(RootKind::Output, a.add("t.encode", {}, {{Input::of(t)}}));
  const BuildResult ra = a.build();
  EXPECT_FALSE(ra.graph);
  EXPECT_EQ(ra.rules(), (std::vector<std::string>{"T1"}));
  GraphBuilder b(*rw.w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef u = b.add("t.rec.use", {}, {{Input::of(f)}, {Input::of(b.add("t.field", {Value::u32(1)}))}});
  b.picture(u);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(u)}}));
  const BuildResult rb = b.build();
  EXPECT_FALSE(rb.graph);
  EXPECT_EQ(rb.rules(), (std::vector<std::string>{"T1"}));
}

// A texture or surface form for Records is refused by name: on a port reading Records when the implementation is
// registered; for a product of that structure when the plan is lowered (a kind's output type is a function of the
// graph, so registration cannot know it).
TEST(Records, ATextureOrSurfaceFormForRecordsIsRefusedByName) {
  {
    RecordsWorld rw("t.records", {"t.rgba16"});
    EXPECT_NE(rw.error.find("t.rec.use"), std::string::npos) << rw.error;
    EXPECT_NE(rw.error.find("'t.rgba16'"), std::string::npos) << rw.error;
    EXPECT_NE(rw.error.find("Records"), std::string::npos) << rw.error;
  }
  {
    RecordsWorld rw("t.records", {"t.records"});
    EXPECT_EQ(rw.error, "") << "a byte form on a Records port is accepted";
  }
  for (const char* form : {"t.rgba16", "t.surface8"}) {
    RecordsWorld rw(form);
    ASSERT_EQ(rw.error, "") << form;
    const BuildResult b = rw.graph();
    ASSERT_TRUE(b.graph) << form;
    const Planned p = plan_of(*b.graph, rw.w.preset(), rw.w.r);
    EXPECT_FALSE(p.plan) << form;
    EXPECT_NE(p.error.find("t.rec.make"), std::string::npos) << p.error;
    EXPECT_NE(p.error.find(std::string("'") + form + "'"), std::string::npos) << p.error;
    EXPECT_NE(p.error.find("Records"), std::string::npos) << p.error;
  }
}

// No raster sizes a Records product: an implementation that gives no outputs for it is refused by name, where a
// byte form of a raster product would take the raster's records.
TEST(Records, ARecordsProductWithNoSizeIsRefusedByName) {
  RecordsWorld rw("t.records", {}, true);
  ASSERT_EQ(rw.error, "");
  const BuildResult b = rw.graph();
  ASSERT_TRUE(b.graph);
  const ResolvedPreset pr = rw.w.preset();
  const Planned p = plan_of(*b.graph, pr, rw.w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver keep(rw.w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(rw.w.context(*b.graph, p.canonical, *p.plan, pr, keep));
  EXPECT_FALSE(in.instance);
  EXPECT_NE(in.error.find("t.rec.make"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find("Records"), std::string::npos) << in.error;
}

// Reach is pixels of the output's raster: a node that writes Records has none, so a reach on it is refused (T11). On a
// node that reads Records and writes a raster, reach bounds what it does to its raster inputs; the table is read whole
// whatever the reach, so nothing refuses it there.
TEST(Records, AReachOnANodeThatWritesRecordsIsRefused) {
  RecordsWorld rw("t.records", {}, false, 2);
  ASSERT_EQ(rw.error, "");
  const BuildResult b = rw.graph();
  EXPECT_FALSE(b.graph);
  EXPECT_EQ(b.rules(), (std::vector<std::string>{"T11"}));
}

// A size that is no whole number of records is refused by name: a slot ending in part of a record could be published
// and then not read back.
TEST(Records, ARecordsSizeOfPartRecordsIsRefusedByName) {
  RecordsWorld rw("t.records", {}, false, 0, 17);
  ASSERT_EQ(rw.error, "");
  const BuildResult b = rw.graph(3);
  ASSERT_TRUE(b.graph);
  const ResolvedPreset pr = rw.w.preset();
  const Planned p = plan_of(*b.graph, pr, rw.w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver keep(rw.w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(rw.w.context(*b.graph, p.canonical, *p.plan, pr, keep));
  EXPECT_FALSE(in.instance);
  EXPECT_NE(in.error.find("51 bytes, which is no whole number of 16-byte records"), std::string::npos) << in.error;
}

// A defect found at instantiation (here an implementation sizing its Records output at part of a record) is typed
// Defect and names its node; it carries no figures.
TEST(Refusals, ADefectFoundAtInstantiationIsTypedDefectAndNamesItsNode) {
  RecordsWorld rw("t.records", {}, false, 0, 17);
  ASSERT_EQ(rw.error, "");
  const BuildResult b = rw.graph(3);
  ASSERT_TRUE(b.graph);
  const ResolvedPreset pr = rw.w.preset();
  const Planned p = plan_of(*b.graph, pr, rw.w.r);
  ASSERT_TRUE(p.plan) << p.error;
  std::optional<std::uint32_t> node;
  for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v)
    if (p.plan->nodes[v].shape.kind == "t.rec.make") node = v;
  ASSERT_TRUE(node);
  FixedResolver keep(rw.w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(rw.w.context(*b.graph, p.canonical, *p.plan, pr, keep));
  ASSERT_FALSE(in.instance);
  ASSERT_TRUE(in.refusal);
  EXPECT_EQ(in.refusal->kind, Refusal::Kind::Defect);
  EXPECT_EQ(in.refusal->node, *node);
  EXPECT_EQ(in.refusal->pass, Refusal::kUnknown);
  EXPECT_EQ(in.refusal->estimate_ps, 0u);
  EXPECT_EQ(in.refusal->bound_ps, 0u);
}

// So is an L5 check's refusal (here a read of a part never written, which names the reader: L5's other checks name no
// node); and a refusal of none of the kinds (a context that lacks a resolver, the loop's own wiring) carries none.
TEST(Refusals, AnL5RefusalIsADefectAndTheCallersOwnWiringIsUntyped) {
  // L5.parts: the output written in one part of two.
  const auto [e, l5] = refused_with_tint(impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>,
                                                                                              const PlanContext&) {
    Fragment f;
    f.passes = {pass("half", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::output(), gpu::Access::Write, kC, 2, false, 0)})};
    return f;
  }));
  ASSERT_NE(e, "");
  ASSERT_TRUE(l5);
  EXPECT_EQ(l5->kind, Refusal::Kind::Defect);
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.resolver = nullptr;
  const Instantiated wiring = instantiate(ctx);
  ASSERT_FALSE(wiring.instance);
  EXPECT_FALSE(wiring.refusal);
  ctx.resolver = &res;
  const Instantiated fine = instantiate(ctx);
  ASSERT_TRUE(fine.instance) << fine.error;
  EXPECT_FALSE(fine.refusal);
}

// A lowering refusal is typed Defect and names its node: a Records node stored in a form that is not bytes only.
TEST(LoweringRefusals, ARecordsFormRefusalIsADefectNamingItsNode) {
  for (const char* form : {"t.rgba16", "t.surface8"}) {
    RecordsWorld rw(form);
    ASSERT_EQ(rw.error, "") << form;
    const BuildResult b = rw.graph();
    ASSERT_TRUE(b.graph) << form;
    const Planned p = plan_of(*b.graph, rw.w.preset(), rw.w.r);
    defect_at(p, node_of(p, "t.rec.make"), form);
  }
}

// A node that reads Records and writes a raster may have reach (with its entity rule): it bounds what the node does to
// its raster inputs, and the table is read whole. Such a node builds, lowers and instantiates.
TEST(Records, ANodeThatReadsRecordsMayHaveReach) {
  RecordsWorld rw("t.records", {}, false, 0, 16, 3);
  ASSERT_EQ(rw.error, "");
  const BuildResult b = rw.graph();
  ASSERT_TRUE(b.graph) << (b.errors.empty() ? "" : b.errors[0].to_string());
  const ResolvedPreset pr = rw.w.preset();
  const Planned p = plan_of(*b.graph, pr, rw.w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver keep(rw.w.td->device(), Answer::Keep);
  EXPECT_TRUE(instantiate(rw.w.context(*b.graph, p.canonical, *p.plan, pr, keep)).instance);
}

std::string all_errors(const BuildResult& r) {
  std::string s;
  for (const GraphError& e : r.errors) s += e.to_string() + "\n";
  return s;
}

// T3 and T6 leave a table out: a kind turning a raster at half the frame's grid into a table (SrgbEncoded at stage 5,
// so T2 and T5 hold) is neither a reduction of structure nor a read at another raster. A resampled port on a kind that
// writes a table still wants a render-to-texture kind on its edge.
TEST(Records, ATableFromARasterIsNoReductionAndReadsAtAnyRaster) {
  Registry r;
  register_test_kinds(r);
  NodeKind src;
  src.id = "t.rec.layer";
  src.stage = Stage::Layer;
  src.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, frame_raster(false, 2)});
  ASSERT_TRUE(r.add_kind(std::move(src)));
  NodeKind tab;
  tab.id = "t.rec.tabulate";
  tab.stage = Stage::Layer;
  tab.inputs = {port("in", {Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, {}})};
  tab.output = fixed({Domain::SrgbEncoded, Structure::Records, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(tab)));
  NodeKind res;
  res.id = "t.rec.resampled";
  res.stage = Stage::Data;
  PortDecl in = port("in", data());
  in.resampled = true;
  res.inputs = {in};
  res.output = fixed(records());
  ASSERT_TRUE(r.add_kind(std::move(res)));
  const auto snap = r.freeze();
  GraphBuilder b(*snap);
  const NodeRef t = b.add("t.rec.tabulate", {}, {{Input::of(b.add("t.rec.layer", {}))}});
  const NodeRef s = b.add("t.rec.resampled", {}, {{Input::of(b.add("t.field", {Value::u32(1)}))}});
  const NodeRef f = b.add("t.fill", den1());
  b.picture(f);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(f)}}));
  b.root(RootKind::Ids, t);  // two roots on the tables, refused under "roots" (no ids port), so that both are built
  b.root(RootKind::Ids, s);
  const BuildResult r6 = b.build();
  ASSERT_EQ(r6.errors.size(), 1u) << all_errors(r6);
  EXPECT_EQ(r6.errors[0].rule, "T6") << all_errors(r6);
  EXPECT_NE(r6.errors[0].to_string().find("t.rec.resampled"), std::string::npos) << all_errors(r6);
}

// A Records port declares no raster, coverage or resampling: none applies to a table.
TEST(Records, ARecordsPortWithARasterCoverageOrResamplingIsNotRegistered) {
  for (int k = 0; k < 3; ++k) {
    Registry r;
    NodeKind use;
    use.id = "t.rec.bad";
    use.stage = Stage::Frame;
    PortDecl table = port("table", records());
    if (k == 0) table.raster = frame_raster();
    if (k == 1) table.coverage = Coverage::Overlay;
    if (k == 2) table.resampled = true;
    use.inputs = {port("in", display()), table};
    use.output = as_port(0);
    std::string e;
    EXPECT_FALSE(r.add_kind(std::move(use), &e)) << k;
    EXPECT_NE(e.find("'table'"), std::string::npos) << e;
    EXPECT_NE(e.find("Records"), std::string::npos) << e;
  }
}

// ---- The layer's threading model (M3, part 1) -------------------------------------------------------------------

/// Admits, prepares, records and submits every unit of an instance on the trace device, recording through `rec_dev`,
/// and leaves its submissions pending; "" or what failed. The caller completes them and releases `frames`.
std::string submit_all(gpu::trace::TraceDevice& td, gpu::Device& rec_dev, const Instance& inst, const InstanceContext& ctx,
                       std::vector<std::shared_ptr<gpu::Frame>>& frames,
                       std::vector<std::shared_ptr<gpu::Recording>>& recordings) {
  gpu::Device& dev = td.device();
  for (std::uint32_t ui = 0; ui < inst.units.size(); ++ui) {
    const Unit& u = inst.units[ui];
    gpu::Admission adm = dev.admit(dev.frameBudget(), u.reservation);
    if (!adm.frame) return "unit " + std::to_string(ui) + " was not admitted: " + adm.what;
    frames.push_back(adm.frame);
    std::string e;
    if (!prepare(inst, ui, *adm.frame, ctx, &e)) return e;
    auto rec = dev.record(adm.frame, u.graph, u.bindings, u.labels);
    recordings.push_back(rec);
    if (!record(inst, ui, *rec, rec_dev, ctx, &e)) return e;
    for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
      gpu::SegmentRef ref{rec, s};
      if (!dev.submit(std::span<const gpu::SegmentRef>(&ref, 1))) return "segment " + std::to_string(s) + " was refused";
    }
  }
  return {};
}

TEST(Threading, RecordingAFrameCreatesNothingItsPipelinesWereWarmedBefore) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  CountingDevice counting(w.td->device());
  std::string e;
  const std::shared_ptr<const Pipelines> pipes = Pipelines::warm(*w.snapshot(), counting, nullptr, &e);
  ASSERT_TRUE(pipes) << e;
  EXPECT_GT(pipes->size(), 0u);
  EXPECT_EQ(counting.created, pipes->size());  // every pipeline made here, by an Owner, before any frame
  EXPECT_EQ(pipes->created(), pipes->size());
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.pipelines = pipes;
  ctx.device = &counting;
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(in.instance->pipelines, pipes);  // the instance holds the set it was made against
  counting.created = 0;
  for (int frame = 0; frame < 3; ++frame) {
    std::vector<std::shared_ptr<gpu::Frame>> frames;
    std::vector<std::shared_ptr<gpu::Recording>> recordings;
    EXPECT_EQ(submit_all(*w.td, counting, *in.instance, ctx, frames, recordings), "");
    w.td->completeAll();
    for (auto& f : frames) f->release();
  }
  EXPECT_EQ(counting.created, 0u);  // a record callback creates nothing: no pipeline, product or range
}

TEST(Threading, PipelinesWarmedOnAnyNumberOfThreadsAreTheSameSet) {
  World w;
  const std::shared_ptr<const RegistrySnapshot> A = w.snapshot();
  Registry more(*A);
  fused(more, "t.fuse.offset_tint", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint", 0}});
  const std::shared_ptr<const RegistrySnapshot> B = more.freeze();
  // Every item of a registry with its pipelines' labels, in order.
  const auto held = [&](const RegistrySnapshot& r, const Pipelines& set) {
    std::vector<std::string> out;
    const auto item = [&](const std::string& id, const std::vector<gpu::Pipeline*>* made) {
      out.push_back(id + (made ? ":" : " is missing"));
      for (std::size_t k = 0; made && k < made->size(); ++k) out.back() += " " + ((*made)[k] ? (*made)[k]->label() : "none");
    };
    for (const auto& i : r.implementations())
      if (i->runs_on(w.cls)) item(i->id, set.of(*i));
    for (const FusedForm* f : r.fused_forms())
      if (f->runs_on(w.cls)) item(f->id, set.of(*f));
    return out;
  };
  std::string e;
  const auto one = Pipelines::warm(*A, w.td->device(), nullptr, &e);
  ASSERT_TRUE(one) << e;
  ASSERT_GT(one->size(), 8u) << "fewer pipelines than threads";
  for (const std::uint32_t threads : {4u, 8u, 1000u}) {
    CountingDevice counting(w.td->device());
    const auto set = Pipelines::warm(*A, counting, nullptr, &e, threads);
    ASSERT_TRUE(set) << e;
    EXPECT_EQ(held(*A, *set), held(*A, *one)) << threads;
    EXPECT_EQ(set->size(), one->size());
    EXPECT_EQ(set->created(), one->created());
    EXPECT_EQ(counting.created, one->created());
    const auto further = Pipelines::warm(*B, counting, set.get(), &e, threads);
    ASSERT_TRUE(further) << e;
    EXPECT_EQ(further->created(), 1u) << "only the fused form's";
    EXPECT_EQ(further->size(), set->size() + 1);
    for (const auto& i : A->implementations())
      if (const auto* made = set->of(*i)) EXPECT_EQ(*further->of(*i), *made) << i->id << " is not shared";
  }
}

TEST(Threading, PipelinesWarmedForAPresetAreThoseOfItsGroups) {
  World w;
  const ResolvedPreset pr = w.preset();
  Registry more(*w.snapshot());
  Implementation other = *more.implementation("t.tint", "t.tint");
  other.id = other.group = "t.tint.other";
  ASSERT_TRUE(more.add_implementation(std::move(other)));
  fused(more, "t.fuse.chosen", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint", 0}});
  fused(more, "t.fuse.other", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint.other", 0}});
  const std::shared_ptr<const RegistrySnapshot> B = more.freeze();
  std::string e;
  const auto all = Pipelines::warm(*B, w.td->device(), nullptr, &e);
  ASSERT_TRUE(all) << e;
  const auto set = Pipelines::warm(*B, w.td->device(), all.get(), &e, 1, &pr);
  ASSERT_TRUE(set) << e;
  EXPECT_EQ(set->created(), 0u);
  std::set<std::string> left;
  for (const auto& i : B->implementations())
    if (all->of(*i) && !set->of(*i)) left.insert(i->id);
  for (const FusedForm* f : B->fused_forms())
    if (all->of(*f) && !set->of(*f)) left.insert(f->id);
  EXPECT_EQ(left, (std::set<std::string>{"t.fuse.other", "t.tint.other"}));
  World apple(true, DeviceClass::AppleTile);
  EXPECT_FALSE(Pipelines::warm(*apple.snapshot(), apple.td->device(), nullptr, &e, 1, &pr));
  EXPECT_NE(e.find("another device class"), std::string::npos) << e;
}

/// A device that refuses two pipelines, by label, and the earlier one only once the later was refused.
class RefusingDevice final : public CountingDevice {
 public:
  RefusingDevice(gpu::Device& d, std::string earlier, std::string later)
      : CountingDevice(d), earlier_(std::move(earlier)), later_(std::move(later)) {}
  bool throws = false;  // the earlier one, in place of a refusal
  std::shared_ptr<gpu::Pipeline> computePipeline(const gpu::ComputePipelineDesc& d) override {
    std::unique_lock l(m_);
    if (d.label == later_) {
      refused_ = true;
      cv_.notify_all();
      return nullptr;
    }
    if (d.label != earlier_) {
      l.unlock();
      return CountingDevice::computePipeline(d);
    }
    EXPECT_TRUE(cv_.wait_for(l, std::chrono::seconds(60), [&] { return refused_; })) << "no other thread came to " << later_;
    if (throws) throw std::runtime_error("the driver gave up");
    return nullptr;
  }

 private:
  const std::string earlier_, later_;
  std::mutex m_;
  std::condition_variable cv_;
  bool refused_ = false;
};

TEST(Threading, TheFirstRefusalInOrderIsTheOneNamedWhateverEndsFirst) {
  World w;
  std::vector<std::pair<std::string, std::string>> order;  // id, label
  for (const auto& i : w.snapshot()->implementations())
    if (i->runs_on(w.cls))
      for (const auto& d : i->exec.pipelines) order.emplace_back(i->id, std::visit([](const auto& x) { return x.label; }, d));
  ASSERT_GT(order.size(), 4u);
  for (const std::size_t at : {1, 3})
    ASSERT_EQ(std::ranges::count(order, order[at].second, [](const auto& o) { return o.second; }), 1) << order[at].second;
  std::string e;
  CountingDevice all(w.td->device());  // the fused forms' too, which `order` has not
  ASSERT_TRUE(Pipelines::warm(*w.snapshot(), all, nullptr, &e, 4)) << e;
  RefusingDevice device(w.td->device(), order[1].second, order[3].second);
  EXPECT_FALSE(Pipelines::warm(*w.snapshot(), device, nullptr, &e, 4));
  EXPECT_NE(e.find("'" + order[1].first + "'"), std::string::npos) << e;
  EXPECT_LE(device.created, all.created - 2);  // how many the other threads make before they hear of it is the host's affair
  RefusingDevice throwing(w.td->device(), order[1].second, order[3].second);
  throwing.throws = true;
  EXPECT_THROW(Pipelines::warm(*w.snapshot(), throwing, nullptr, &e, 4), std::runtime_error);
}

// Pipelines made beside the frames (Pipelines::begin): what a frame waits for is counted, not timed.

/// The labels of the pipelines that recording the instance uses, by a set in which every one is made.
std::set<std::string> used_labels(const Instance& inst) {
  std::set<std::string> out;
  for (const Work& w : inst.works)
    for (const gpu::Pipeline* p : w.pipelines) out.insert(p->label());
  return out;
}

/// Waits until every pipeline of the set is made: false where one was refused. What `settled` tells to one who asks when none
/// is outstanding may come before the maker's thread has completed the set.
bool completes(const Pipelines& set) {
  while (!set.complete()) {
    if (set.refused()) return false;
    std::this_thread::yield();
  }
  return true;
}

/// The registry with one more implementation, which has a pipeline that no graph here uses, under its own label.
std::shared_ptr<const RegistrySnapshot> with_unused(const RegistrySnapshot& base) {
  Registry r(base);
  Implementation i = *r.implementation("t.tint", "t.tint");
  i.id = i.group = "t.tint.unused";
  i.exec.modules.push_back(gpu::trace::module("t.unused", i.exec.modules.front()->noContract));
  i.exec.pipelines.front() = gpu::ComputePipelineDesc{i.exec.modules.back(), "main", "t.unused"};
  EXPECT_TRUE(r.add_implementation(std::move(i)));
  return r.freeze();
}

TEST(Beside, AFrameWaitsForThePipelinesItUsesAndForNoOther) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated whole = instantiate(ctx);
  ASSERT_TRUE(whole.instance) << whole.error;
  EXPECT_TRUE(unmade(*whole.instance, w.td->device()).empty()) << "every one is made";

  HoldingDevice device(w.td->device());
  std::string e;
  const auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 2);
  ASSERT_TRUE(set) << e;
  EXPECT_FALSE(set->complete());
  ctx.pipelines = set, ctx.device = &device;
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const std::vector<gpu::Pipeline*> wanted = unmade(*in.instance, device);
  std::set<std::string> labels;
  for (const gpu::Pipeline* x : wanted) labels.insert(x->label());
  EXPECT_EQ(labels.size(), wanted.size()) << "one is named twice";
  EXPECT_EQ(labels, used_labels(*whole.instance));
  EXPECT_LT(wanted.size(), set->size()) << "the registry holds no more than the frame uses";

  // The device makes these and no other: the frame is recorded and submitted while the rest are held.
  device.let(labels);
  EXPECT_EQ(set->await(wanted), "");
  EXPECT_EQ(device.made(), labels);
  std::vector<std::shared_ptr<gpu::Frame>> frames;
  std::vector<std::shared_ptr<gpu::Recording>> recordings;
  EXPECT_EQ(submit_all(*w.td, device, *in.instance, ctx, frames, recordings), "");
  w.td->completeAll();
  for (auto& f : frames) f->release();
  EXPECT_FALSE(set->complete());

  // And the rest are made without being asked for. Then nothing tells the set from one that was warmed.
  std::promise<std::string> over;
  set->settled([&](const std::string& refused) { over.set_value(refused); });
  device.let_all();
  EXPECT_EQ(over.get_future().get(), "");
  EXPECT_TRUE(set->complete());
  EXPECT_EQ(device.created, set->size());
  EXPECT_EQ(set->created(), set->size());
  for (const auto& i : w.snapshot()->implementations()) {
    const auto *made = set->of(*i), *warmed = w.pipelines()->of(*i);
    ASSERT_EQ(!made, !warmed) << i->id;
    for (std::size_t k = 0; made && k < made->size(); ++k) {
      EXPECT_FALSE(Pipelines::stands_in((*made)[k])) << i->id;
      EXPECT_EQ((*made)[k]->label(), (*warmed)[k]->label());
    }
  }
  const Instantiated later = instantiate(ctx);
  ASSERT_TRUE(later.instance) << later.error;
  EXPECT_TRUE(unmade(*later.instance, device).empty());
}

TEST(Beside, APassThatNobodyAskedForWaitsForItsOwnAsItRecords) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.blur", amount(1)}, {"t.tint", tint(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  HoldingDevice device(w.td->device());
  std::string e;
  const auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1);
  ASSERT_TRUE(set) << e;
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.pipelines = set, ctx.device = &device;
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  std::set<std::string> labels;
  for (const gpu::Pipeline* x : unmade(*in.instance, device)) labels.insert(x->label());
  std::vector<std::shared_ptr<gpu::Frame>> frames;
  std::vector<std::shared_ptr<gpu::Recording>> recordings;
  auto recorded = std::async(std::launch::async, [&] { return submit_all(*w.td, device, *in.instance, ctx, frames, recordings); });
  EXPECT_EQ(recorded.wait_for(std::chrono::milliseconds(20)), std::future_status::timeout);
  device.let(labels);
  EXPECT_EQ(recorded.get(), "");
  EXPECT_EQ(device.made(), labels);
  w.td->completeAll();
  for (auto& f : frames) f->release();
  device.let_all();
}

// With no thread for the rest: an instance that records unasked has all of its own made side by side, and nobody else's are.
TEST(Beside, WithoutThreadsOnlyWhatFramesAskForIsMade) {
  World w;
  const auto registry = with_unused(*w.snapshot());
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  HoldingDevice device(w.td->device());
  std::string e;
  auto set = Pipelines::begin(*registry, device, nullptr, &e, 0);
  ASSERT_TRUE(set) << e;
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.pipelines = set, ctx.device = &device;
  Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  std::set<std::string> labels;
  for (const gpu::Pipeline* x : unmade(*in.instance, device)) labels.insert(x->label());
  ASSERT_GT(labels.size(), 1u);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  EXPECT_TRUE(device.await_held(0).empty()) << "one is begun, and nobody asked";
  std::vector<std::shared_ptr<gpu::Frame>> frames;
  std::vector<std::shared_ptr<gpu::Recording>> recordings;
  auto recorded = std::async(std::launch::async, [&] { return submit_all(*w.td, device, *in.instance, ctx, frames, recordings); });
  const auto held = device.await_held(std::min<std::size_t>(labels.size(), std::max(2u, std::thread::hardware_concurrency())));
  EXPECT_TRUE(std::ranges::all_of(held, [&](const std::string& l) { return labels.contains(l); }));
  device.let_all();
  EXPECT_EQ(recorded.get(), "");
  w.td->completeAll();
  for (auto& f : frames) f->release();
  EXPECT_EQ(device.made(), labels);
  EXPECT_FALSE(set->complete());
  // It goes without making the rest.
  recordings.clear(), in = {}, ctx.pipelines = nullptr, set.reset();
  EXPECT_EQ(device.made(), labels);
}

TEST(Beside, TheRestAreMadeByFewAndNoneIsBegunWhileAFrameWaits) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  const auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1);
  ASSERT_TRUE(set) << e;
  ASSERT_GT(set->size(), 4u);
  const std::string under_way = *device.await_held(1).begin();
  std::vector<gpu::Pipeline*> others;  // two that nothing has begun
  for (const auto& i : w.snapshot()->implementations())
    if (const auto* of = set->of(*i))
      for (gpu::Pipeline* p : *of)
        if (others.size() < 2 && p->label() != under_way && std::ranges::find(others, p) == others.end()) others.push_back(p);
  ASSERT_EQ(others.size(), 2u);
  std::promise<std::string> there;
  set->first(others, [&](const std::string& refused) { there.set_value(refused); });
  const std::multiset<std::string> three{under_way, others[0]->label(), others[1]->label()};
  EXPECT_EQ(device.await_held(3), three) << "both of the frame's at once, beside the one";
  // Its thread has done with that one and begins no other: not while the frame waits.
  device.let({under_way});
  while (!device.made().contains(under_way)) std::this_thread::yield();
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  EXPECT_EQ(device.await_held(2), (std::multiset<std::string>{others[0]->label(), others[1]->label()}));
  device.let({others[0]->label(), others[1]->label()});
  EXPECT_EQ(there.get_future().get(), "");
  EXPECT_EQ(device.await_held(1).size(), 1u);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  EXPECT_EQ(device.await_held(1).size(), 1u) << "one at a time again";
  EXPECT_EQ(device.made().size(), 3u);
  device.let_all();
}

/// `n` different ones of the set's, as a frame would name them.
std::vector<gpu::Pipeline*> some_of(const RegistrySnapshot& registry, const Pipelines& set, std::size_t n) {
  std::vector<gpu::Pipeline*> out;
  for (const auto& i : registry.implementations())
    if (const auto* of = set.of(*i))
      for (gpu::Pipeline* p : *of)
        if (out.size() < n && std::ranges::find(out, p) == out.end()) out.push_back(p);
  EXPECT_EQ(out.size(), n);
  return out;
}

TEST(Beside, WhatNobodyAsksForIsMadeWhileNobodyDraws) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  std::atomic<bool> idle{false};
  const auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 2, nullptr, [&] { return idle.load(); });
  ASSERT_TRUE(set) << e;
  ASSERT_GT(set->size(), 6u);
  const auto quiet = [] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); };
  quiet();
  EXPECT_TRUE(device.await_held(0).empty()) << "one is begun, and somebody draws";
  // A frame's own are made all the same, and end nothing of that.
  const std::vector<gpu::Pipeline*> wanted = some_of(*w.snapshot(), *set, 2);
  const std::set<std::string> labels{wanted[0]->label(), wanted[1]->label()};
  device.let(labels);
  EXPECT_EQ(set->await(wanted), "");
  quiet();
  EXPECT_TRUE(device.await_held(0).empty());
  EXPECT_EQ(device.made(), labels);
  // The drawing over, they come, by as many threads as was said.
  idle = true;
  const std::multiset<std::string> under_way = device.await_held(2);
  EXPECT_EQ(under_way.size(), 2u);
  // It begins again: those under way end, and no other is begun.
  idle = false;
  device.let({under_way.begin(), under_way.end()});
  while (device.made().size() < 4) std::this_thread::yield();
  quiet();
  EXPECT_TRUE(device.await_held(0).empty());
  device.let_all();
  idle = true;
  EXPECT_TRUE(completes(*set));
}

TEST(Beside, WhatNobodyAsksForIsLetGoOfWithItsSetThoughSomebodyDraws) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  std::atomic<bool> idle{false};
  const auto plain = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1, nullptr, [&] { return idle.load(); });
  ASSERT_TRUE(plain) << e;
  // A request's own, of a package's code: nobody has them once it is over.
  std::vector<std::weak_ptr<int>> its;
  for (int request = 0; request < 3; ++request) {
    Registry more(*w.snapshot());
    const auto code = std::make_shared<int>(request);
    its.push_back(code);
    fused(more, "t.fuse.offset_tint", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint", 0}}, true, nullptr, false, false,
          [&code](const std::string&, Executable& x) {
            x.plan = [code, plan = std::move(x.plan)](std::span<const NodeShape> s, const PlanContext& c) { return plan(s, c); };
          });
    const auto registry = more.freeze();
    const auto set = Pipelines::begin(*registry, device, plain.get(), &e, 1);
    ASSERT_TRUE(set) << e;
    ASSERT_EQ(set->created(), 1u);
  }
  ASSERT_EQ(its.size(), 3u);
  for (const auto& i : its) EXPECT_TRUE(i.expired()) << "its code is still held";
  EXPECT_TRUE(device.made().empty());
  idle = true;
  device.let_all();
  EXPECT_TRUE(completes(*plain));
  EXPECT_EQ(device.created, plain->size()) << "one was made for nobody";
}

TEST(Beside, WhatAPackageHadMadeIsThereWhenItIsOpenedAgain) {
  World w;
  HoldingDevice device(w.td->device());
  device.let_all();
  std::string e;
  const auto plain = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1, nullptr, [] { return false; });
  ASSERT_TRUE(plain) << e;
  std::weak_ptr<const gpu::ShaderModule> beside;  // another module of the last request's item
  // Each request's own item and module; `code`: what is in it.
  const auto request = [&](std::uint8_t code, bool empty = false, std::uint32_t constant = 0) {
    Registry more(*w.snapshot());
    fused(more, "t.fuse.offset_tint", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint", 0}}, true, nullptr, false, false,
          [&](const std::string&, Executable& x) {
            auto& desc = std::get<gpu::ComputePipelineDesc>(x.pipelines.at(0));
            auto its = std::make_shared<gpu::ShaderModule>(*desc.module);
            its->spirv.assign(empty ? 0 : 8, code), its->msl = empty ? "" : std::string(4, char('a' + code));
            if (constant) its->constants.push_back({"kOf", constant});
            std::ranges::replace(x.modules, desc.module, std::shared_ptr<const gpu::ShaderModule>(its));
            desc.module = its;
            auto other = std::make_shared<gpu::ShaderModule>(*its);
            other->id += ".other";
            beside = other, x.modules.push_back(other);
          });
    const auto registry = more.freeze();
    const auto set = Pipelines::begin(*registry, device, plain.get(), &e, 1);
    EXPECT_FALSE(beside.expired());
    EXPECT_TRUE(set) << e;
    const auto* const of = set->of("", "t.fuse.offset_tint");
    EXPECT_EQ(set->await(*of), "");
    std::vector<gpu::Pipeline*> now = *of;
    EXPECT_TRUE(Pipelines::fill(now));
    return std::pair(now.at(0), set->created());
  };
  const auto first = request(1);
  EXPECT_EQ(first.second, 1u);
  EXPECT_TRUE(beside.expired()) << "a pipeline is kept, and not all that its package brought";
  EXPECT_EQ(request(1), std::pair(first.first, std::size_t(0))) << "the same code, in a module of its own";
  EXPECT_EQ(request(2).second, 1u) << "other code by the same name";
  EXPECT_EQ(request(1), std::pair(first.first, std::size_t(0))) << "still there";
  EXPECT_EQ(request(1, false, 1).second, 1u);
  EXPECT_EQ(request(1, false, 2).second, 1u) << "the same code, whose constant is another";
  EXPECT_EQ(request(0, true).second, 1u);
  EXPECT_EQ(request(0, true).second, 1u) << "without code nothing says that they are the same";
}

TEST(Beside, WhoWaitsForAllGetsThemHoweverLongOthersDraw) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  const auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 2, nullptr, [] { return false; });
  ASSERT_TRUE(set) << e;
  std::atomic<bool> told{false};
  set->settled([&](const std::string&) { told = true; });  // who only listens has nothing made
  device.let_all();
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  EXPECT_FALSE(told);
  EXPECT_TRUE(device.made().empty());
  EXPECT_EQ(set->await_all(), "");
  EXPECT_TRUE(completes(*set));
  while (!told) std::this_thread::yield();
  EXPECT_EQ(device.created, set->size());
}

TEST(Beside, WhatALaterFrameWillUseIsMadeBesideWhatOneWaitsFor) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  const auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1, nullptr, [] { return false; });
  ASSERT_TRUE(set) << e;
  const std::vector<gpu::Pipeline*> all = some_of(*w.snapshot(), *set, 3);
  std::promise<std::string> there;
  set->first(std::span(all).first(1), [&](const std::string& refused) { there.set_value(refused); });
  EXPECT_EQ(device.await_held(1).size(), 1u);
  set->later(all);  // one of them is under way
  EXPECT_EQ(device.await_held(3), (std::multiset<std::string>{all[0]->label(), all[1]->label(), all[2]->label()}));
  // A frame that comes to one waits for that very creation.
  std::promise<std::string> came;
  set->first(std::span(all).last(1), [&](const std::string& refused) { came.set_value(refused); });
  device.let({all[2]->label()});
  EXPECT_EQ(came.get_future().get(), "");
  device.let({all[0]->label(), all[1]->label()});
  EXPECT_EQ(there.get_future().get(), "");
  while (device.made().size() < 3 || device.created < 3) std::this_thread::yield();  // one is counted after it is made
  EXPECT_EQ(device.created, 3u);
  device.let_all();
}

TEST(Beside, NothingIsBegunForALaterFrameWhileAnEditsWaits) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1, nullptr, [] { return false; });
  ASSERT_TRUE(set) << e;
  const std::vector<gpu::Pipeline*> all = some_of(*w.snapshot(), *set, 5);
  const auto quiet = [] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); };
  std::promise<std::string> there;
  set->first(std::span(all).first(1), [&](const std::string& refused) { there.set_value(refused); }, true);
  EXPECT_EQ(device.await_held(1).size(), 1u);
  set->later(std::span(all).subspan(1, 2));
  quiet();
  EXPECT_EQ(device.await_held(1), std::multiset<std::string>{all[0]->label()}) << "one is begun, and somebody sits there";
  // Another frame's own are.
  set->first(std::span(all).subspan(3, 1), [](const std::string&) {});
  EXPECT_EQ(device.await_held(2), (std::multiset<std::string>{all[0]->label(), all[3]->label()}));
  device.let({all[0]->label()});
  EXPECT_EQ(there.get_future().get(), "");
  EXPECT_EQ(device.await_held(3), (std::multiset<std::string>{all[1]->label(), all[2]->label(), all[3]->label()}));
  device.let_all();
  while (device.made().size() < 4) std::this_thread::yield();
}

// Nor after its set has gone, for the sets that share the makers.
TEST(Beside, AnEditThatIsGoneHoldsNothingUp) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  const auto plain = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1, nullptr, [] { return false; });
  ASSERT_TRUE(plain) << e;
  Registry more(*w.snapshot());
  fused(more, "t.fuse.offset_tint", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint", 0}});
  const auto registry = more.freeze();
  auto own = Pipelines::begin(*registry, device, plain.get(), &e, 1);
  ASSERT_TRUE(own) << e;
  const std::vector<gpu::Pipeline*> one = some_of(*w.snapshot(), *plain, 1);
  own->first(*own->of(*registry->fused_forms().at(0)), [](const std::string&) {}, true);
  EXPECT_EQ(device.await_held(1).size(), 1u);
  own.reset();
  device.let_all();
  plain->later(one);
  while (!device.made().contains(one[0]->label())) std::this_thread::yield();
}

TEST(Beside, SetsThatShareABaseMakeEachPipelineOnce) {
  World w;
  const auto A = w.snapshot();
  Registry more(*A);
  fused(more, "t.fuse.offset_tint", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint", 0}});
  const auto B = more.freeze();
  HoldingDevice device(w.td->device());
  std::string e;
  const auto first = Pipelines::begin(*A, device, nullptr, &e, 2);
  ASSERT_TRUE(first) << e;
  const auto second = Pipelines::begin(*B, device, first.get(), &e, 2);  // while the first has none
  ASSERT_TRUE(second) << e;
  EXPECT_EQ(second->created(), 1u) << "only the fused form's";
  EXPECT_EQ(second->size(), first->size() + 1);
  const auto third = Pipelines::begin(*B, device, first.get(), &e, 2);
  ASSERT_TRUE(third) << e;
  EXPECT_EQ(third->created(), 0u) << "what its base has not, another set has begun";
  // Asked for of the second, made by the first's threads or their own, and there in both.
  std::vector<gpu::Pipeline*> all;
  for (const auto& i : A->implementations())
    if (const auto* of = second->of(*i)) all.insert(all.end(), of->begin(), of->end());
  device.let_all();
  EXPECT_EQ(second->await(all), "");
  std::promise<void> over[2];
  first->settled([&](const std::string&) { over[0].set_value(); });
  second->settled([&](const std::string&) { over[1].set_value(); });
  for (auto& o : over) o.get_future().get();
  EXPECT_TRUE(completes(*first) && completes(*second));
  EXPECT_EQ(device.created, second->size());
  for (const auto& i : A->implementations())
    if (const auto* of = first->of(*i)) EXPECT_EQ(*second->of(*i), *of) << i->id;
  // A warmed set shares what is made of a begun one, and waits for nothing.
  const auto warmed = Pipelines::warm(*B, device, second.get(), &e);
  ASSERT_TRUE(warmed) << e;
  EXPECT_EQ(warmed->created(), 0u);
}

TEST(Threading, MembersOfOneKernelHaveOnePipelineOfIt) {
  World w;
  Registry more(*w.snapshot());
  Implementation twin = *more.implementation("t.tint", "t.tint");
  twin.id = twin.group = "t.tint.twin";
  ASSERT_TRUE(more.add_implementation(std::move(twin)));
  const auto registry = more.freeze();
  std::string e;
  for (const bool beside : {false, true}) {
    CountingDevice device(w.td->device());
    const auto set = beside ? Pipelines::begin(*registry, device, nullptr, &e, 2) : Pipelines::warm(*registry, device, nullptr, &e, 2);
    ASSERT_TRUE(set) << e;
    std::promise<void> over;
    set->settled([&](const std::string&) { over.set_value(); });
    over.get_future().get();
    ASSERT_TRUE(completes(*set));
    const auto *one = set->of("t.tint", "t.tint"), *other = set->of("t.tint", "t.tint.twin");
    ASSERT_TRUE(one && other);
    EXPECT_EQ(*one, *other);
    EXPECT_EQ(device.created, set->created());
    EXPECT_EQ(set->size(), w.pipelines()->size() + one->size());
    EXPECT_EQ(set->created(), w.pipelines()->created());
  }
}

TEST(Beside, ARefusedPipelineIsToldToWhoUsesItAndMadeAgainByTheNextSet) {
  World w;
  const auto registry = with_unused(*w.snapshot());
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated whole = instantiate(ctx);
  ASSERT_TRUE(whole.instance) << whole.error;
  const std::string used = *used_labels(*whole.instance).begin();
  const auto settled = [](const Pipelines& set) {
    std::promise<std::string> over;
    set.settled([&](const std::string& refused) { over.set_value(refused); });
    return over.get_future().get();
  };
  // Records and submits the frame: "" or what failed.
  const auto drawn = [&](const std::shared_ptr<const Pipelines>& set, gpu::Device& device) {
    ctx.pipelines = set, ctx.device = &device;
    const Instantiated in = instantiate(ctx);
    if (!in.instance) return in.error;
    std::vector<std::shared_ptr<gpu::Frame>> frames;
    std::vector<std::shared_ptr<gpu::Recording>> recordings;
    const std::string said = submit_all(*w.td, device, *in.instance, ctx, frames, recordings);
    if (!said.empty()) recordings.back()->drop();
    w.td->completeAll();
    for (auto& f : frames) f->release();
    return said;
  };
  for (const bool throws : {false, true})
    for (const std::string& label : {std::string("t.unused"), used}) {
      SCOPED_TRACE(label + (throws ? " throws" : " is refused"));
      HoldingDevice device(w.td->device());
      device.throws = throws;
      device.refuse(label);
      device.let_all();
      std::string e;
      const auto bad = Pipelines::begin(*registry, device, nullptr, &e, 2);
      ASSERT_TRUE(bad) << e;
      const std::string said = drawn(bad, device);
      EXPECT_EQ(said.empty(), label != used) << said;
      if (label == used) EXPECT_NE(said.find("was refused by the device"), std::string::npos) << said;
      const std::string all = settled(*bad);
      EXPECT_TRUE(bad->refused());
      EXPECT_NE(all.find("was refused by the device"), std::string::npos) << all;
      EXPECT_EQ(all.find("the driver gave up") != std::string::npos, throws) << all;
      EXPECT_EQ(all.find("'t.tint.unused'") != std::string::npos, label != used) << all;
      EXPECT_FALSE(bad->complete());

      device.refuse("");
      const std::uint64_t before = device.created;
      const auto good = Pipelines::begin(*registry, device, bad.get(), &e, 2);
      ASSERT_TRUE(good) << e;
      EXPECT_EQ(settled(*good), "");
      EXPECT_TRUE(completes(*good) && !good->refused());
      EXPECT_EQ(good->created(), 1u) << "only what was refused is made again";
      EXPECT_EQ(device.created, before + 1);
      EXPECT_EQ(drawn(good, device), "");
    }
}

TEST(Beside, TheLastSetWaitsForWhatIsUnderWayAndDropsTheRest) {
  World w;
  HoldingDevice device(w.td->device());
  std::string e;
  auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 2);
  ASSERT_TRUE(set) << e;
  ASSERT_GT(set->size(), 4u);
  device.await_held(2);
  bool told = false;
  set->settled([&](const std::string&) { told = true; });
  auto gone = std::async(std::launch::async, [&] { set.reset(); });
  EXPECT_EQ(gone.wait_for(std::chrono::milliseconds(20)), std::future_status::timeout);
  device.let_all();
  gone.get();
  EXPECT_EQ(device.created, 2u);
  EXPECT_FALSE(told);
}

TEST(Threading, AnImplementationNotInTheInstancesSetIsRefusedByName) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  // Warmed on a registry without t.blur's implementation: instantiation refuses it, naming it.
  Registry bare;
  register_test_forms(bare);
  register_test_kinds(bare);
  std::string e;
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.pipelines = Pipelines::warm(*bare.freeze(), w.td->device(), nullptr, &e);
  ASSERT_TRUE(ctx.pipelines) << e;
  const Instantiated in = instantiate(ctx);
  EXPECT_FALSE(in.instance);
  EXPECT_NE(in.error.find("not in the instance's warmed pipelines"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find("t.blur"), std::string::npos) << in.error;
  // An instance made with no set at all (to inspect) is never recorded.
  ctx.pipelines = nullptr;
  const Instantiated bare_in = instantiate(ctx);
  ASSERT_TRUE(bare_in.instance) << bare_in.error;
  Runner run(*w.td);
  std::string re;
  EXPECT_TRUE(run.run(*bare_in.instance, ctx, &re).empty());
  EXPECT_NE(re.find("no warmed pipelines"), std::string::npos) << re;
  gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), bare_in.instance->units[0].reservation);
  ASSERT_TRUE(adm.frame);
  auto rec = w.td->device().record(adm.frame, bare_in.instance->units[0].graph, bare_in.instance->units[0].bindings,
                                   bare_in.instance->units[0].labels);
  ASSERT_TRUE(prepare(*bare_in.instance, 0, *adm.frame, ctx, &re)) << re;
  EXPECT_FALSE(record(*bare_in.instance, 0, *rec, w.td->device(), ctx, &re));
  EXPECT_NE(re.find("is not in the instance's warmed pipelines"), std::string::npos) << re;
  rec->drop();
  rec.reset();
  adm.frame->release();
}

TEST(Threading, AUnitsListsRecordedOnSeveralThreadsAtOnce) {
  for (bool standins : {false, true}) {
    World w(standins);
    const Graph g = standins ? built(today_3d(*w.snapshot(), 2, true, true)) : built(test_graph(*w.snapshot(), 30));
    const ResolvedPreset pr = w.preset({{"lists_per_frame", 4}}, standins ? 2 : 1);
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    std::size_t lists = 0;
    for (const Unit& u : in.instance->units) lists = std::max(lists, u.graph.lists.size());
    EXPECT_GE(lists, 4u);
    for (int round = 0; round < 20; ++round) {
      Runner run(*w.td);
      run.threads = 4;
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
      ASSERT_FALSE(out.empty()) << e;
      EXPECT_EQ(all_completed(out), "");
      run.release();
    }
    EXPECT_EQ(w.td->device().errorCount(), 0u);
    EXPECT_EQ(w.td->lifetimeViolations(), 0u) << w.td->lastLifetimeViolation();
  }
}

TEST(Threading, ARunThatStopsEarlyCompletesWhatItSubmittedFirst) {
  // Two shared products read by the frame: one published from a unit of its own, submitted first (pipelined, so its
  // submissions are pending); the other answered read though nobody produced it, so the frame unit fails before it is
  // recorded. The run must not leave the first unit's submissions undelivered (a device closes only with none).
  World w;
  const ResolvedPreset pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef a = b.add("t.tint_shared", tint(0.2f), {{Input::of(f)}});
  const NodeRef c = b.add("t.pool_shared", seed(3), {{Input::of(f)}});
  const NodeRef m = b.add("t.mix", {}, {{Input::of(a)}, {Input::of(c)}});
  b.picture(m);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(m)}}));
  const Graph g = built(b.build());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Read);
  int asked = 0;  // the first product asked is published from a unit of its own; the second is read, unproduced
  res.by = [&asked](const ProductRequest&) { return asked++ == 0 ? Answer::Publish : Answer::Read; };
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 2u) << in.instance->print();
  Runner run(*w.td);
  run.pipelined = true;
  std::string e;
  EXPECT_TRUE(run.run(*in.instance, ctx, &e).empty());
  EXPECT_NE(e.find("L5.read"), std::string::npos) << e;
  // The producer's segments were completed, and their hooks have returned, before the run returned: the caller may then
  // let the instance and its warmed set go (whoever holds an instance keeps it until every recording made from it is
  // done), and the device may close.
  EXPECT_TRUE(w.td->pending().empty());
  ASSERT_FALSE(w.td->submitted().empty());
  for (gpu::Serial s : w.td->submitted()) EXPECT_LE(s, w.td->device().finished());
  ASSERT_TRUE(run.recordings[0]);
  for (std::uint32_t seg = 0; seg < run.recordings[0]->segments(); ++seg) EXPECT_TRUE(run.recordings[0]->settled(seg)) << seg;
  run.release();
}

// ---- The judge's fixed storage ------------------------------------------------------------------------------------

TEST(Judge, AJudgementReportsEachCapacityOnceAtItsLargestDemandAndDropsNone) {
  Judgement j;
  j.overflowed(0, 10);
  j.overflowed(0, 20);
  j.overflowed(0, 15);
  EXPECT_EQ(j.count, 1u);
  EXPECT_EQ(j.overflows[0].demand, 20u);
  for (std::uint32_t c = 1; c < kMaxCapacitiesPerFragment; ++c) j.overflowed(c, 100 + c);
  EXPECT_EQ(j.count, kMaxCapacitiesPerFragment);
  for (std::uint32_t c = 1; c < kMaxCapacitiesPerFragment; ++c) EXPECT_EQ(j.overflows[c].demand, 100u + c);
}

/// A tint whose one judged point reports `caps` capacities, each overflowed with demand 100 + its index, over
/// `readbacks` readback slots; of them, those in `unwritten` have no reporting pass (one that `read` reads instead).
Implementation many_capacities(std::uint32_t caps, std::uint32_t readbacks, std::set<std::uint32_t> unwritten = {},
                               bool read = false) {
  Implementation i = impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, [=](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {bytes("counter")};
    std::vector<UseTemplate> report{use(SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy)};
    std::vector<std::uint32_t> rbs;
    for (std::uint32_t r = 0; r < readbacks; ++r) {
      f.slots.push_back(bytes("rb" + std::to_string(r), gpu::Memory::Readback));
      rbs.push_back(r + 1);
    }
    f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}),
                pass("work", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::ReadWrite, kC),
                      use(SlotRef::output(), gpu::Access::Write, kC)})};
    for (std::uint32_t r = 0; r < readbacks; ++r)
      if (!unwritten.count(r))
        f.passes.push_back(pass("report" + std::to_string(r), gpu::PassKind::Copy,
                                {use(SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy),
                                 use(SlotRef::own(r + 1), gpu::Access::Write, gpu::kStageCopy)}));
      else if (read)
        f.passes.push_back(pass("peek" + std::to_string(r), gpu::PassKind::Copy,
                                {use(SlotRef::own(r + 1), gpu::Access::Read, gpu::kStageCopy),
                                 use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}));
    f.judged = {{"point", rbs}};
    for (std::uint32_t c = 0; c < caps; ++c) f.capacities.push_back("c" + std::to_string(c));
    return f;
  });
  i.exec.judge = [caps](std::uint32_t, std::span<const std::span<const std::byte>>) {
    Judgement j;
    for (std::uint32_t c = 0; c < caps; ++c) j.overflowed(c, 100 + c);
    return j;
  };
  return i;
}

// Two independent readbacks judge one tint. Its whole output already exists when the first
// report passes. A later overflow must not let the retry use that output instead of sizing tint.
enum class LateReport { Terminal, InPlace, ReplayWriter, Fold, Sibling, Passed };

void check_late_report(LateReport test) {
  ExecOptions options;
  options.fusions = false;
  const auto demand = test == LateReport::Terminal ? kUnmeetableDemand : std::uint64_t{4096};
  bool overflow = test != LateReport::Passed;
  options.replace = [&](const std::string& kind) -> std::optional<Implementation> {
    if (test == LateReport::ReplayWriter && kind == "t.offset")
      return impl(kind, kind, "", {"t.rgba16", "", {}}, [](std::span<const NodeShape> s, const PlanContext& c) {
        auto f = generic(s, c);
        f.passes.front().uses.front().access = gpu::Access::ReadWrite;
        return f;
      });
    if (kind != "t.tint") return std::nullopt;
    auto i = many_capacities(1, 2);
    i.exec.plan = [base = i.exec.plan, test](std::span<const NodeShape> s, const PlanContext& c) {
      auto f = base(s, c);
      f.judged = {{"first", {1}}, {"second", {2}}};
      if (test == LateReport::InPlace || test == LateReport::ReplayWriter) f.passes[1].uses[0].access = gpu::Access::ReadWrite;
      return f;
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {c.learned[0].value_or(256), 16, 16};
      return s;
    };
    i.exec.judge = [&](std::uint32_t point, std::span<const std::span<const std::byte>>) {
      Judgement j;
      if (point == 1 && overflow) j.overflowed(0, demand);
      return j;
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, options);
  const auto pr = w.preset({{"stream_steps", 1}});
  GraphBuilder b(*w.snapshot());
  const auto fill = b.add("t.fill", den1());
  auto input = fill;
  if (test == LateReport::ReplayWriter) input = b.add("t.offset", amount(1), {{Input::of(fill)}});
  const auto tinted = b.add("t.tint", tint(0.1f), {{Input::of(input)}});
  auto last = tinted;
  if (test == LateReport::Fold) {
    last = b.add("t.stack", {}, {{Input::of(tinted), Input::of(fill)}});
    last = b.add("t.stack", {}, {{Input::of(last), Input::of(fill)}});
  }
  if (test == LateReport::Sibling)
    last = b.add("t.mix", {}, {{Input::of(tinted)}, {Input::of(b.add("t.fill", seed(0)))}});
  last = b.add("t.blur", amount(1), {{Input::of(last)}});
  b.picture(last);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(last)}}));
  const auto g = built(b.build());
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const auto first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  const Unit& u = first.instance->units.back();
  ASSERT_EQ(u.judged.size(), 2u);
  ASSERT_EQ(u.judged[0].segment, 0u);
  ASSERT_EQ(u.judged[1].segment, 1u);
  ASSERT_GE(u.graph.segments.size(), 3u);
  const auto early = [&](std::string label) {
    const auto slot = slot_of(u, label);
    ASSERT_GE(slot, 0) << label;
    ASSERT_TRUE(u.graph.slots[slot].kept) << label;
    ASSERT_EQ(u.slots[slot].last_segment, 0) << label;
  };
  early("t.tint#" + std::to_string(node_of(p, "t.tint")) + ".t.rgba16.rgba");
  if (test == LateReport::Fold) {  // stream_steps promotes both folds before the reports
    std::size_t folds = 0;
    for (auto w : u.works)
      if (first.instance->works[w].implementation == "t.stack") {
        early("t.stack#" + std::to_string(first.instance->works[w].node) + ".");
        ++folds;
      }
    ASSERT_EQ(folds, 2u);
  }
  if (test == LateReport::Sibling)
    early("t.fill#" + std::to_string(p.plan->nodes[node_of(p, "t.mix")].wiring[1][0].node) + ".");
  if (test == LateReport::InPlace || test == LateReport::ReplayWriter) early("t.fill#");
  if (test == LateReport::ReplayWriter) early("t.offset#");

  Runner run(*w.td);
  if (!overflow) run.fail = [](std::uint32_t, std::uint32_t seg) { return seg == 2; };
  std::string error;
  const auto outcomes = run.run(*first.instance, ctx, &error);
  ASSERT_EQ(outcomes.size(), 1u) << error;
  ASSERT_EQ(cutoff(outcomes.front()), overflow ? 1u : 2u);
  ASSERT_FALSE(outcomes[0][0].verdict.retry);
  const auto& second = outcomes[0][1].verdict;
  ASSERT_EQ(second.retry, overflow);
  ASSERT_FALSE(second.reject);
  if (overflow) {
    ASSERT_EQ(second.demands.size(), 1u);
    ASSERT_EQ(second.demands[0].second, demand);
  }
  const auto again = retry(*first.instance, outcomes, ctx);
  if (test == LateReport::Terminal) {
    ASSERT_FALSE(again.instance);
    ASSERT_TRUE(again.refusal) << again.error;
    EXPECT_EQ(again.refusal->kind, Refusal::Kind::Unsizable);
    EXPECT_EQ(again.refusal->node, node_of(p, "t.tint"));
    EXPECT_NE(again.error.find("capacity 'c0'"), std::string::npos) << again.error;
    return;
  }
  ASSERT_TRUE(again.instance) << again.error;
  const Unit& r = again.instance->units.back();
  if (!overflow) {
    EXPECT_EQ(carried(r), (std::set<std::string>{kTint}));
    return;
  }
  if (test == LateReport::InPlace || test == LateReport::ReplayWriter) {
    EXPECT_TRUE(carried(r).empty());
  } else {
    std::set<std::string> allowed;
    for (const auto& name : u.labels.slots)
      if (name.starts_with("t.fill#")) allowed.insert(name);
    EXPECT_EQ(allowed.size(), test == LateReport::Sibling ? 2u : 1u);
    EXPECT_EQ(carried(r), allowed);
  }
  ASSERT_EQ(r.judged.size(), 2u);
  const auto& work = again.instance->works[r.judged[0].work];
  EXPECT_EQ(work.sizes.slots[0], demand);
  if (test == LateReport::InPlace || test == LateReport::ReplayWriter) {
    const auto slot = slot_of(r, "t.fill#");
    ASSERT_GE(slot, 0);
    EXPECT_EQ(first_access(r, std::uint32_t(slot)), gpu::Access::Write);
    const auto fill_at = std::ranges::find_if(r.passes, [&](const auto& site) {
      return site.kind == PassSite::Kind::Work && again.instance->works[site.work].implementation == "t.fill";
    });
    const auto tint_at = std::ranges::find_if(r.passes, [&](const auto& site) {
      return site.kind == PassSite::Kind::Work && site.work == r.judged[0].work && site.tmpl == 1;
    });
    ASSERT_NE(tint_at, r.passes.end());
    EXPECT_LT(fill_at, tint_at);
  }
  overflow = false;
  const auto done = run.run(*again.instance, ctx, &error);
  ASSERT_EQ(done.size(), 1u) << error;
  EXPECT_EQ(all_completed(done), "");
}

TEST(LateJudge, UnmeetableDemandReachesSizing) { check_late_report(LateReport::Terminal); }
TEST(LateJudge, RestoresInputBeforeReplayingInPlaceAtDemand) { check_late_report(LateReport::InPlace); }
TEST(LateJudge, RestoresTheInputOfAReplayedInPlaceWriter) { check_late_report(LateReport::ReplayWriter); }
TEST(LateJudge, ReplaysAnAlreadyWrittenFold) { check_late_report(LateReport::Fold); }
TEST(LateJudge, CarriesAnIndependentSibling) { check_late_report(LateReport::Sibling); }
TEST(LateJudge, FailureAfterBothReportsStillCarriesTheTint) { check_late_report(LateReport::Passed); }

// The pool reads the same logical product that a later failed tint updates in place.
// Its own report passed and its output was kept. A reader of a vetoed product still has to replay.
TEST(LateJudge, APassedReaderOfAnInvalidatedProductReplays) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    auto i = many_capacities(1, 2);
    i.exec.plan = [base = i.exec.plan](std::span<const NodeShape> s, const PlanContext& c) {
      auto f = base(s, c);
      f.passes[1].uses[0].access = gpu::Access::ReadWrite;
      f.judged = {{"first", {1}}, {"last", {2}}};
      return f;
    };
    i.exec.judge = [](std::uint32_t point, std::span<const std::span<const std::byte>>) {
      Judgement j;
      if (point == 1) j.overflowed(0, 4096);
      return j;
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const auto pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const auto fill = b.add("t.fill", den1());
  const auto read = b.add("t.pool", seed(1), {{Input::of(fill)}});
  const auto mutate = b.add("t.tint", tint(0.1f), {{Input::of(fill)}});
  const auto mix = b.add("t.mix", {}, {{Input::of(read)}, {Input::of(mutate)}});
  b.picture(mix);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(mix)}}));
  const auto g = built(b.build());
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const auto first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  const Unit& u = first.instance->units.back();
  ASSERT_EQ(u.judged.size(), 3u);
  const auto pool = node_of(p, "t.pool");
  const auto q = *p.plan->nodes[pool].main;
  Runner run(*w.td);
  std::string error;
  const auto out = run.run(*first.instance, ctx, &error);
  ASSERT_EQ(out.size(), 1u) << error;
  ASSERT_EQ(cutoff(out[0]), 2u);
  ASSERT_EQ(first.instance->works[u.judged[0].work].node, pool);
  ASSERT_FALSE(out[0][u.judged[0].segment].verdict.retry);
  const auto kept = std::ranges::find_if(u.slots, [&](const SlotSite& s) {
    return s.role == SlotSite::Role::Product && s.index == q;
  });
  ASSERT_NE(kept, u.slots.end());
  ASSERT_TRUE(u.graph.slots[kept - u.slots.begin()].kept);
  ASSERT_LT(kept->last_segment, 2);
  const auto again = retry(*first.instance, out, ctx);
  ASSERT_TRUE(again.instance) << again.error;
  const auto& r = again.instance->units.back();
  EXPECT_TRUE(std::ranges::any_of(r.judged, [&](const auto& j) { return again.instance->works[j.work].node == pool; }));
  EXPECT_TRUE(carried(r).empty());
}

// Step zero uses two store pieces before learning. The shared retry demand would lay it out
// as one; a reader must see both original pieces, or a fresh production if either is missing.
enum class Missing { None, LastPart, WholeView };

void check_store_split(Missing unavailable) {
  const bool missing = unavailable != Missing::None;
  ExecOptions o;
  o.wrap = [](const std::string& id, Executable& x) {
    if (id == "standin.composite") {
      // Make a kept reader of the first store before the second report. The normal
      // composite reads every view; this independent pick uses only the first one.
      x.plan = [base = x.plan](std::span<const NodeShape> s, const PlanContext& c) {
        auto f = base(s, c);
        if (s.front().ids) {
          auto& uses = f.passes.front().uses;
          uses.resize(4);  // leave the colour fold; the pick below writes the ids instead
          f.passes.push_back(pass("pick", gpu::PassKind::Compute,
                                  {use(SlotRef::input(0, 0, 4), gpu::Access::Read, kC),
                                   use(SlotRef::output(Port::Ids), gpu::Access::Write, kC, 0, true)}, Axis::Step));
        }
        return f;
      };
    }
    if (id != "standin.abuf") return;
    x.outputs = [](const SizeContext& c) {
      const auto step = c.nodes.front()->params[2].u;
      const auto records = c.learned[1].value_or(step ? 256 : 1600);
      return std::vector<std::vector<std::uint64_t>>{{0, 0, 0, 0, records * 64}, {0}};
    };
  };
  World w(true, DeviceClass::VulkanCore, o);
  const auto pr = w.preset({{"slot_bytes_limit", 65536}, {"stream_steps", 1}}, 2);
  const auto g = views(*w.snapshot(), 2, {}, {}, true);
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
  auto first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  Unit& u = first.instance->units.back();
  ASSERT_EQ(u.judged.size(), 2u);
  const auto& last = u.judged[1];
  const auto& accepted = first.instance->works[u.judged[0].work];
  ASSERT_EQ(accepted.nodes.front()->params[2].u, 0u);
  ASSERT_EQ(accepted.capacities, first.instance->works[last.work].capacities);
  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t segment, gpu::Recording& rec) {
    if (segment == last.segment) run.words(rec, last.readbacks.at(1), over(356, 0));
  };
  std::string error;
  const auto out = run.run(*first.instance, ctx, &error);
  ASSERT_EQ(out.size(), 1u) << error;
  ASSERT_EQ(cutoff(out[0]), last.segment);
  ASSERT_FALSE(out[0][u.judged[0].segment].verdict.retry);
  const auto pick = *p.plan->nodes[node_of(p, "engine.composite")].ids;
  const auto pick_slot = [&](const Unit& unit) {
    for (std::size_t k = 0; k < unit.slots.size(); ++k)
      if (unit.slots[k].role == SlotSite::Role::Product && unit.slots[k].index == pick) return k;
    return unit.slots.size();
  };
  ASSERT_LT(pick_slot(u), u.slots.size());
  ASSERT_TRUE(u.graph.slots[pick_slot(u)].kept);
  ASSERT_LT(u.slots[pick_slot(u)].last_segment, std::int32_t(last.segment));
  std::size_t pieces = 0;
  for (std::size_t k = 0; k < u.slots.size(); ++k) {
    const auto& s = u.slots[k];
    if (s.role != SlotSite::Role::Product || s.index != *p.plan->nodes[accepted.node].main) continue;
    ASSERT_TRUE(u.graph.slots[k].kept);
    ASSERT_LT(s.last_segment, std::int32_t(last.segment));
    if (s.component == 4) {
      ASSERT_EQ(s.parts, 2u);
      ++pieces;
    }
    // Leave the early pick intact: only the missing input can force it to replay.
    if (unavailable == Missing::WholeView || (unavailable == Missing::LastPart && s.part == 1))
      u.graph.slots[k].kept = false;
  }
  ASSERT_EQ(pieces, 2u);
  const auto again = retry(*first.instance, out, ctx);
  ASSERT_TRUE(again.instance) << again.error;
  const auto& r = again.instance->units.back();
  EXPECT_EQ(r.judged.size(), missing ? 2u : 1u);
  ASSERT_LT(pick_slot(r), r.slots.size());
  EXPECT_EQ(r.graph.slots[pick_slot(r)].carried, !missing);
  std::map<std::uint32_t, std::uint64_t> read;
  for (const auto& use : r.graph.uses) {
    const auto& s = r.slots[use.slot];
    if (s.role != SlotSite::Role::Product || s.node != accepted.node) continue;
    const auto& d = r.graph.slots[use.slot];
    EXPECT_EQ(d.carried, !missing);
    if (s.component == 4 && use.access == gpu::Access::Read) {
      EXPECT_EQ(s.parts, missing ? 1u : 2u);
      read[s.part] = d.bytes;
    }
  }
  const std::map<std::uint32_t, std::uint64_t> old{{0, 65536}, {1, (1600 - 1024) * 64}};
  const std::map<std::uint32_t, std::uint64_t> fresh{{0, 356 * 64}};
  EXPECT_EQ(read, missing ? fresh : old);
  run.before = nullptr;
  const auto done = run.run(*again.instance, ctx, &error);
  ASSERT_EQ(done.size(), 1u) << error;
  EXPECT_EQ(all_completed(done), "");
}

TEST(LateJudge, ANewSmallerSplitCannotTruncateAnAcceptedView) { check_store_split(Missing::None); }
TEST(LateJudge, AnUnavailablePieceReplaysTheWholeView) { check_store_split(Missing::LastPart); }
TEST(LateJudge, NoAvailablePiecesReplayTheAcceptedViewsReader) { check_store_split(Missing::WholeView); }

// A is written by fill, updated by B (offset) before the cutoff, then read and
// updated by C (mix) in the failed segment. Re-making A alone loses B's update.
TEST(LateJudge, TheCutoffWriterSeesThePrefixWritersUpdate) {
  ExecOptions o;
  o.fusions = false;
  bool overflow = true;
  o.wrap = [&](const std::string& id, Executable& x) {
    if (id == "t.offset") {
      x.plan = [](std::span<const NodeShape> s, const PlanContext& c) {
        auto f = generic(s, c);
        f.passes.front().uses.front().access = gpu::Access::ReadWrite;
        return f;
      };
    }
    if (id != "t.mix") return;
    x.plan = [](std::span<const NodeShape> s, const PlanContext& c) {
      auto f = many_capacities(1, 2).exec.plan(s, c);
      f.passes[1].uses.push_back(use(SlotRef::input(1), gpu::Access::ReadWrite, kC));
      std::swap(f.passes[1], f.passes[2]);  // first report before C reads its two inputs
      f.judged = {{"first", {1}}, {"last", {2}}};
      return f;
    };
    x.judge = [&](std::uint32_t point, std::span<const std::span<const std::byte>>) {
      Judgement j;
      if (point == 1 && overflow) j.overflowed(0, 4096);
      return j;
    };
  };
  World w(false, DeviceClass::VulkanCore, o);
  const auto pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const auto a = b.add("t.fill", den1());
  const auto offset = b.add("t.offset", amount(1), {{Input::of(a)}});
  const auto mix = b.add("t.mix", {}, {{Input::of(offset)}, {Input::of(a)}});
  b.picture(mix);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(mix)}}));
  const auto g = built(b.build());
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const auto first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  const auto& u = first.instance->units.back();
  const auto sa = slot_of(u, "t.fill#"), sb = slot_of(u, "t.offset#");
  ASSERT_GE(sa, 0);
  ASSERT_GE(sb, 0);
  ASSERT_EQ(u.slots[sa].last_segment, 1);
  ASSERT_EQ(u.slots[sb].last_segment, 0);
  ASSERT_TRUE(u.graph.slots[sb].kept);
  Runner run(*w.td);
  std::string error;
  const auto out = run.run(*first.instance, ctx, &error);
  ASSERT_EQ(out.size(), 1u) << error;
  ASSERT_EQ(cutoff(out.front()), 1u);
  const auto next = retry(*first.instance, out, ctx);
  ASSERT_TRUE(next.instance) << next.error;
  const auto& r = next.instance->units.back();
  const auto input = slot_of(r, "t.fill#");
  ASSERT_GE(input, 0);
  std::vector<std::string> updates;
  for (std::size_t i = 0; i < r.passes.size(); ++i) {
    const auto& pass = r.graph.passes[i];
    for (std::uint32_t j = 0; j < pass.useCount; ++j) {
      const auto& use = r.graph.uses[pass.firstUse + j];
      if (use.slot == std::uint32_t(input) && use.access == gpu::Access::ReadWrite)
        updates.push_back(next.instance->works[r.passes[i].work].implementation);
    }
  }
  EXPECT_EQ(updates, (std::vector<std::string>{"t.offset", "t.mix"}));
  overflow = false;
  const auto done = run.run(*next.instance, ctx, &error);
  ASSERT_EQ(done.size(), 1u) << error;
  EXPECT_EQ(all_completed(done), "");
}

// A resolver hit leaves a shadow for the ids root. Its in-place update
// may run again as a shadow below a carried offset, or as a main work when
// the resolver changes its answer. The mix must see exactly one update.
enum class ShadowRetry { PrivateFill, BehindOffset, ReadToKeep };

void check_shadow_retry(ShadowRetry shape) {
  ExecOptions o;
  o.fusions = false;
  o.wrap = [shape](const std::string& id, Executable& x) {
    if (id != "t.ids_shared") return;
    x.plan = [shape](std::span<const NodeShape> s, const PlanContext& c) {
      auto f = generic(s, c);
      if (s.front().ids || shape == ShadowRetry::ReadToKeep)
        f.passes.front().uses.front().access = gpu::Access::ReadWrite;
      return f;
    };
  };
  World w(false, DeviceClass::VulkanCore, o);
  const auto pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const auto fill = b.add("t.fill", den1());
  const auto ids = b.add("t.ids_shared", tint(0.3f), {{Input::of(fill)}});
  auto input = ids;
  if (shape == ShadowRetry::BehindOffset) input = b.add("t.offset", amount(1), {{Input::of(ids)}});
  const auto a = b.add("t.pool", seed(1), {{Input::of(input)}});
  auto last = b.add("t.pool", seed(2), {{Input::of(a)}});
  if (shape != ShadowRetry::PrivateFill) last = b.add("t.mix", {}, {{Input::of(last)}, {Input::of(fill)}});
  b.picture(last);
  b.root(RootKind::Ids, ids);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(last)}}));
  const auto g = built(b.build());
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Publish);
  const auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
  Runner run(*w.td);
  std::string error;
  {
    const auto pub = instantiate(ctx);
    ASSERT_TRUE(pub.instance) << pub.error;
    const auto out = run.run(*pub.instance, ctx, &error);
    ASSERT_EQ(out.size(), pub.instance->units.size()) << error;
    ASSERT_EQ(all_completed(out), "");
    run.release();
  }
  res.by = [](const ProductRequest&) { return Answer::Read; };
  const auto first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  const auto& n = p.plan->nodes[node_of(p, "t.ids_shared")];
  ASSERT_EQ(first.instance->answers[*n.main].answer, Answer::Read);
  const auto& u = first.instance->units.back();
  ASSERT_EQ(u.judged.size(), 2u);
  const auto& cut = u.judged[1];
  const auto root = [&](const Unit& unit) {
    for (std::size_t i = 0; i < unit.slots.size(); ++i)
      if (unit.slots[i].role == SlotSite::Role::Product && unit.slots[i].index == *n.ids) return i;
    return unit.slots.size();
  };
  ASSERT_LT(root(u), u.slots.size());
  ASSERT_TRUE(u.graph.slots[root(u)].kept);
  ASSERT_LT(u.slots[root(u)].last_segment, std::int32_t(cut.segment));
  ASSERT_TRUE(std::ranges::any_of(u.works, [&](auto i) {
    const auto& x = first.instance->works[i];
    return x.shadow && x.ids && x.implementation == "t.ids_shared";
  }));
  run.before = [&](std::uint32_t, std::uint32_t segment, gpu::Recording& rec) {
    if (segment == cut.segment) run.words(rec, cut.readbacks[0], over(356, 0));
  };
  const auto out = run.run(*first.instance, ctx, &error);
  ASSERT_EQ(out.size(), 1u) << error;
  ASSERT_EQ(cutoff(out.front()), cut.segment);
  if (shape == ShadowRetry::ReadToKeep) res.by = [](const ProductRequest&) { return Answer::Keep; };
  const auto next = retry(*first.instance, out, ctx);
  ASSERT_TRUE(next.instance) << next.error;
  const auto& r = next.instance->units.back();
  ASSERT_LT(root(r), r.slots.size());
  EXPECT_FALSE(r.graph.slots[root(r)].carried);
  EXPECT_EQ(std::ranges::any_of(r.works, [&](auto i) { return next.instance->works[i].shadow; }),
            shape != ShadowRetry::ReadToKeep);
  if (shape == ShadowRetry::BehindOffset) {
    const auto offset = slot_of(r, "t.offset#");
    ASSERT_GE(offset, 0);
    EXPECT_TRUE(r.graph.slots[offset].carried);
  }
  if (shape == ShadowRetry::ReadToKeep) {
    ASSERT_TRUE(next.instance->answers[*n.main].asked);
    EXPECT_EQ(next.instance->answers[*n.main].answer, Answer::Keep);
  }
  if (shape != ShadowRetry::PrivateFill) {
    // Trace has no shaders. Model the fill as a counter: a whole write
    // initializes it, the in-place use increments it, the mix observes it.
    const auto before = slot_of(u, "t.fill#");
    ASSERT_GE(before, 0);
    ASSERT_FALSE(u.slots[before].shadow);
    ASSERT_TRUE(u.graph.slots[before].kept);
    ASSERT_LT(u.slots[before].last_segment, std::int32_t(cut.segment));
    const auto after = slot_of(r, "t.fill#");
    ASSERT_GE(after, 0);
    unsigned updates = 0;
    for (const auto& use : u.graph.uses)
      if (use.slot == std::uint32_t(before) && use.access == gpu::Access::ReadWrite) ++updates;
    ASSERT_EQ(updates, 1u);
    if (!r.graph.slots[after].carried) updates = 0;
    bool observed = false;
    for (std::size_t i = 0; i < r.passes.size(); ++i) {
      const auto& pass = r.graph.passes[i];
      for (std::uint32_t k = 0; k < pass.useCount; ++k) {
        const auto& use = r.graph.uses[pass.firstUse + k];
        if (use.slot != std::uint32_t(after)) continue;
        if (use.access == gpu::Access::Write) updates = 0;
        if (use.access == gpu::Access::ReadWrite) ++updates;
        if (next.instance->works[r.passes[i].work].implementation == "t.mix") {
          EXPECT_EQ(updates, 1u);
          observed = true;
        }
      }
    }
    EXPECT_TRUE(observed);
  }
  run.before = nullptr;
  const auto done = run.run(*next.instance, ctx, &error);
  ASSERT_EQ(done.size(), 1u) << error;
  EXPECT_EQ(all_completed(done), "");
}

TEST(LateJudge, AShadowWritingItsPrivateFillReplaysOnAnUnrelatedOverflow) {
  check_shadow_retry(ShadowRetry::PrivateFill);
}
TEST(LateJudge, AShadowBelowACarriedOffsetUpdatesTheFillOnce) { check_shadow_retry(ShadowRetry::BehindOffset); }
TEST(LateJudge, AShadowBecomingAMainWorkUpdatesTheFillOnce) { check_shadow_retry(ShadowRetry::ReadToKeep); }

TEST(Judge, TimedReportCopyKeepsTheClosingStampButNeverTheNextOpeningStamp) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    return many_capacities(1, 1);
  };
  World w(false, DeviceClass::VulkanCore, o);
  const auto pr = w.preset({{"timed", 1}});
  const auto g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
  for (bool include : {true, false}) {
    ctx.bracket_only = [=](const Work& work) { return include || work.nodes.front()->kind->id != "t.tint"; };
    const auto in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units.back();
    ASSERT_EQ(u.judged.size(), 1u);
    const auto& segment = u.graph.segments.at(u.judged.front().segment);
    const auto& last = u.graph.lists.at(segment.firstList + segment.listCount - 1);
    const auto next = last.firstPass + last.passCount;
    ASSERT_LT(next, u.passes.size());
    EXPECT_EQ(u.graph.passes.at(next - 1 - include).kind, gpu::PassKind::Copy);
    if (include) EXPECT_EQ(u.passes.at(next - 1).kind, PassSite::Kind::Timestamp);
    EXPECT_EQ(u.passes.at(next).kind, PassSite::Kind::Timestamp);
    EXPECT_NE(u.passes.at(next).work, u.judged.front().work);
  }
}

// A judged capacity of a work with no `sizes` callback is held to the same stop: learned at kUnmeetableDemand (a demand
// no size can meet), the work is refused at sizing, Unsizable, naming the capacity, never admitted again; a finite
// demand instantiates.
TEST(Judge, AnUnmeetableDemandStopsAWorkWithNoSizesCallback) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    return many_capacities(1, 1);
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const CapacityId id{"t.tint", "t.tint", "c0", pr.key};
  for (const std::uint64_t demand : {std::uint64_t(100), kUnmeetableDemand}) {
    auto ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.demands[id] = demand;
    const Instantiated in = instantiate(ctx);
    if (demand != kUnmeetableDemand) {
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_FALSE(in.instance->works.at(in.instance->units.back().judged.at(0).work).exec->sizes)
          << "the case is a work with no sizes callback";
      continue;
    }
    ASSERT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::Unsizable);
    EXPECT_EQ(in.refusal->node, node_of(p, "t.tint"));
    EXPECT_NE(in.error.find("capacity 'c0'"), std::string::npos) << in.error;
    EXPECT_NE(in.error.find("repeat identical work"), std::string::npos) << in.error;
  }
}

TEST(Judge, EveryCapacityAJudgeReportsReachesTheVerdict) {
  // Five capacities overflow at one point: M2's Judgement held four and dropped the fifth, whose retry would then be
  // sized at the capacity that overflowed, and overflow again.
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    return many_capacities(5, 1);
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const Unit& u = in.instance->units[0];
  ASSERT_EQ(u.judged.size(), 1u);
  const Verdict& v = out[0][u.judged[0].segment].verdict;
  EXPECT_TRUE(v.retry);
  ASSERT_EQ(v.demands.size(), 5u);
  std::set<std::uint64_t> demands;
  for (const auto& [capacity, demand] : v.demands) demands.insert(demand);
  EXPECT_EQ(demands, (std::set<std::uint64_t>{100, 101, 102, 103, 104}));
  run.release();
}

// A judge that reports a demand at an index outside its fragment's capacities: the verdict still withholds the frame
// (retry), records the work and the index (Verdict::stray), and the retry refuses the frame by name, typed Defect,
// rather than drop the demand and repeat identical work. An in-range report retries as usual.
TEST(Judge, ADemandOutsideTheFragmentsCapacitiesIsTerminalNotARetry) {
  for (const std::uint32_t index : {0u, 5u}) {
    const std::string where = "capacity index " + std::to_string(index);
    ExecOptions o;
    o.replace = [index](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.tint") return std::nullopt;
      Implementation i = many_capacities(1, 1);
      i.exec.judge = [index](std::uint32_t, std::span<const std::span<const std::byte>>) {
        Judgement j;
        j.overflowed(index, 300);
        return j;
      };
      return i;
    };
    World w(false, DeviceClass::VulkanCore, o);
    const ResolvedPreset pr = w.preset();
    const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
    ASSERT_EQ(out.size(), 1u) << e;
    const Unit& u = in.instance->units[0];
    ASSERT_EQ(u.judged.size(), 1u);
    const Verdict& v = out[0][u.judged[0].segment].verdict;
    EXPECT_TRUE(v.retry) << where << ": the frame is withheld either way";
    const Instantiated rt = retry(*in.instance, out, ctx);
    run.release();
    if (index == 0) {
      EXPECT_FALSE(v.stray) << where;
      ASSERT_EQ(v.demands.size(), 1u) << where;
      EXPECT_EQ(v.demands[0].second, 300u) << where;
      EXPECT_TRUE(rt.instance) << where << ": " << rt.error;
      continue;
    }
    EXPECT_TRUE(v.stray) << where;
    EXPECT_EQ(v.stray_work, u.judged[0].work) << where;
    EXPECT_EQ(v.stray_capacity, 5u) << where;
    EXPECT_EQ(v.demands.size(), 0u) << where << ": no demand is recorded for it";
    ASSERT_FALSE(rt.instance) << where;
    ASSERT_TRUE(rt.refusal) << where << ": " << rt.error;
    EXPECT_EQ(rt.refusal->kind, Refusal::Kind::Defect) << where;
    EXPECT_EQ(rt.refusal->node, node_of(p, "t.tint")) << where;
    for (const std::string want : {"node " + std::to_string(node_of(p, "t.tint")), std::string("capacity index 5"),
                                   std::string("declares 1"), std::string("repeat identical work")})
      EXPECT_NE(rt.error.find(want), std::string::npos) << where << ": " << want << ": " << rt.error;
  }
}

// A judge's fixed storage holds kMax distinct capacities. On a fragment of so many, a judge reporting each and then
// one more fills it before that arrives: it is kept as dropped, never lost, and the verdict treats it as outside the
// capacities: the frame is withheld and the retry refuses it by name, typed Defect, with all the demands recorded.
TEST(Judge, AnIndexPastTheJudgesStorageIsKeptAndIsTerminal) {
  constexpr std::uint32_t kAll = kMaxCapacitiesPerFragment;
  {
    Judgement j;
    for (std::uint32_t c = 0; c < kAll; ++c) j.overflowed(c, 100 + c);
    j.overflowed(kAll, 999);
    j.overflowed(kAll + 1, 999);
    EXPECT_EQ(j.count, kAll);
    EXPECT_EQ(j.dropped, std::optional<std::uint32_t>(kAll)) << "the first dropped index";
    EXPECT_FALSE(j.fits());
  }
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = many_capacities(kAll, 1);
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) {
      Judgement j;
      for (std::uint32_t c = 0; c < kAll; ++c) j.overflowed(c, 100 + c);
      j.overflowed(kAll, 999);
      return j;
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const Unit& u = in.instance->units[0];
  ASSERT_EQ(u.judged.size(), 1u);
  const Verdict& v = out[0][u.judged[0].segment].verdict;
  EXPECT_TRUE(v.retry);
  EXPECT_EQ(v.demands.size(), kAll);
  EXPECT_TRUE(v.stray);
  EXPECT_EQ(v.stray_capacity, kAll);
  const Instantiated rt = retry(*in.instance, out, ctx);
  run.release();
  ASSERT_FALSE(rt.instance);
  ASSERT_TRUE(rt.refusal) << rt.error;
  EXPECT_EQ(rt.refusal->kind, Refusal::Kind::Defect);
  EXPECT_EQ(rt.refusal->node, node_of(p, "t.tint"));
  EXPECT_NE(rt.error.find("capacity index " + std::to_string(kAll) + ", and its fragment declares " + std::to_string(kAll)), std::string::npos) << rt.error;
}

// Provenance is per index: a fragment of four capacities, c1 demanded this frame (7) and c2 known from history alone
// (11), c0 and c3 with neither, reads each at its own index in both `sizes` and `outputs`; an index past the four reads
// false and no demand.
TEST(Demands, DemandedIsReadPerCapacityIndexInSizesAndOutputs) {
  struct Seen {
    std::vector<std::optional<std::uint64_t>> learned, demand;
    std::vector<bool> demanded;
  };
  auto seen = std::make_shared<std::map<std::string, Seen>>();
  const auto look = [seen](const std::string& where, const SizeContext& c) {
    Seen& s = (*seen)[where];
    s = {};
    for (std::size_t k = 0; k < 5; ++k) {
      s.learned.push_back(k < c.learned.size() ? c.learned[k] : std::nullopt);
      s.demand.push_back(c.demand(k));
      s.demanded.push_back(c.demanded(k));
    }
  };
  ExecOptions o;
  o.replace = [look](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = many_capacities(4, 1);
    i.exec.sizes = [look](const SizeContext& c) {
      look("sizes", c);
      return Sizes{};
    };
    i.exec.outputs = [look](const SizeContext& c) {
      look("outputs", c);
      return std::vector<std::vector<std::uint64_t>>{};
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  LocalCapacityTable table;
  table.learn({"t.tint", "t.tint", "c2", pr.key}, 11);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.capacities = &table;
  ctx.demands[{"t.tint", "t.tint", "c1", pr.key}] = 7;
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  using V = std::optional<std::uint64_t>;
  for (const char* where : {"sizes", "outputs"}) {
    ASSERT_TRUE(seen->count(where)) << where << " was not called";
    const Seen& s = seen->at(where);
    EXPECT_EQ(s.learned, (std::vector<V>{std::nullopt, 7, 11, std::nullopt, std::nullopt})) << where;
    EXPECT_EQ(s.demanded, (std::vector<bool>{false, true, false, false, false})) << where;
    EXPECT_EQ(s.demand, (std::vector<V>{std::nullopt, 7, std::nullopt, std::nullopt, std::nullopt})) << where;
  }
}

// A valid judge that fills its storage: an eight-capacity fragment reporting each of 0 to 7, then one of them again,
// keeps nothing as dropped, records no stray, and the retry is made, sized from the eight demands.
TEST(Judge, AJudgeFillingItsStorageWithValidIndicesRetriesAsUsual) {
  {
    Judgement j;
    for (std::uint32_t c = 0; c < 8; ++c) j.overflowed(c, 100 + c);
    j.overflowed(3, 999);
    EXPECT_EQ(j.count, 8u);
    EXPECT_EQ(j.dropped, std::nullopt) << "a repeated index is no new one";
    EXPECT_EQ(j.overflows[3].demand, 999u) << "the repeat raises its demand";
  }
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = many_capacities(8, 1);
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) {
      Judgement j;
      for (std::uint32_t c = 0; c < 8; ++c) j.overflowed(c, 100 + c);
      j.overflowed(3, 999);
      return j;
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const Unit& u = in.instance->units[0];
  ASSERT_EQ(u.judged.size(), 1u);
  const Verdict& v = out[0][u.judged[0].segment].verdict;
  EXPECT_TRUE(v.retry);
  EXPECT_FALSE(v.stray);
  ASSERT_EQ(v.demands.size(), 8u);
  std::set<std::uint64_t> demands;
  for (const auto& [capacity, demand] : v.demands) demands.insert(demand);
  EXPECT_EQ(demands, (std::set<std::uint64_t>{100, 101, 102, 999, 104, 105, 106, 107}));
  const Instantiated rt = retry(*in.instance, out, ctx);
  run.release();
  ASSERT_TRUE(rt.instance) << rt.error;
  EXPECT_EQ(rt.instance->demands.size(), 8u);
}

TEST(Judge, AJudgedReadbackNoPassWritesIsRefusedNamingThePointAndTheSlot) {
  // The fragment lowers (its readbacks are Readback slots), and the instance refuses it: with the slot dropped the judge
  // would be handed fewer words than it declared, and with its only readback dropped the point would never be judged.
  for (const auto& [readbacks, unwritten, read, role] :
       {std::tuple{1u, 0u, false, "'rb0'"}, std::tuple{3u, 1u, false, "'rb1'"}, std::tuple{3u, 2u, true, "'rb2'"}}) {
    const std::string e = with_tint(many_capacities(1, readbacks, {unwritten}, read));
    EXPECT_NE(e.find("L5.readback"), std::string::npos) << e;
    EXPECT_NE(e.find("judged point 'point'"), std::string::npos) << e;
    EXPECT_NE(e.find(role), std::string::npos) << e;
    EXPECT_NE(e.find("which no pass writes"), std::string::npos) << e;
  }
  // Every readback written, it instantiates.
  EXPECT_EQ(with_tint(many_capacities(1, 3)), "");
}

// Under time_each_dispatch a dispatch's two stamps lie in one submission: a judged segment that ends at a dispatch's
// write of its readback ends after that dispatch's closing stamp, so the interval never spans two submissions (nor
// loses its closing stamp when the verdict stops the next one).
TEST(Judge, UnderTimeEachDispatchASegmentEndsAfterTheReadbackWritersClosingStamp) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("counter"), bytes("rb", gpu::Memory::Readback)};
      f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)}),
                  pass("work", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), gpu::Access::Read, kC), use(SlotRef::own(0), gpu::Access::ReadWrite, kC),
                        use(SlotRef::output(), gpu::Access::Write, kC)}),
                  pass("report", gpu::PassKind::Compute,  // a dispatch writes the readback
                       {use(SlotRef::own(0), gpu::Access::Read, kC), use(SlotRef::own(1), gpu::Access::Write, kC)})};
      f.judged = {{"point", {1}}};
      f.capacities = {"c0"};
      return f;
    });
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.time_each_dispatch = true;
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  ASSERT_EQ(u.judged.size(), 1u);
  ASSERT_GE(u.graph.segments.size(), 2u) << in.instance->print();
  std::vector<std::uint32_t> seg(u.passes.size(), 0);
  for (std::uint32_t sg = 0; sg < u.graph.segments.size(); ++sg)
    for (std::uint32_t l = u.graph.segments[sg].firstList; l < u.graph.segments[sg].firstList + u.graph.segments[sg].listCount; ++l)
      for (std::uint32_t q = u.graph.lists[l].firstPass; q < u.graph.lists[l].firstPass + u.graph.lists[l].passCount; ++q)
        seg[q] = sg;
  std::size_t bracketed = 0;
  bool report = false;
  for (std::size_t q = 1; q + 1 < u.passes.size(); ++q) {
    if (u.passes[q].kind != PassSite::Kind::Work || u.passes[q - 1].kind != PassSite::Kind::Timestamp ||
        u.passes[q + 1].kind != PassSite::Kind::Timestamp)
      continue;
    ++bracketed;
    report |= u.labels.passes[q].find(".report") != std::string::npos;
    EXPECT_EQ(seg[q - 1], seg[q + 1]) << u.labels.passes[q] << ": its stamps in two segments\n" << in.instance->print();
  }
  EXPECT_TRUE(report) << "the readback's writer is bracketed";
  EXPECT_GE(bracketed, 4u);
  EXPECT_EQ(check_unit(u, w.cls), "");
}

// So is a fragment check's refusal when lowered: a fragment past the judge's fixed storage.
TEST(LoweringRefusals, AFragmentCheckRefusalIsADefectNamingItsNode) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    return many_capacities(std::uint32_t(kMaxCapacitiesPerFragment + 1), 1);
  };
  World w(false, DeviceClass::VulkanCore, o);
  const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}}), w.preset(), w.r);
  defect_at(p, node_of(p, "t.tint"), "past the judge's storage");
}

TEST(Judge, AFragmentPastTheJudgesFixedStorageIsRefusedWhenLowered) {
  for (const auto& [caps, readbacks, want] :
       {std::tuple{std::uint32_t(kMaxCapacitiesPerFragment + 1), 1u, "capacities, past the"},
        std::tuple{1u, std::uint32_t(kMaxReadbacksPerPoint + 1), "readback slots, past the"}}) {
    ExecOptions o;
    o.replace = [caps, readbacks](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.tint") return std::nullopt;
      return many_capacities(caps, readbacks);
    };
    World w(false, DeviceClass::VulkanCore, o);
    const ResolvedPreset pr = w.preset();
    const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}}), pr, w.r);
    EXPECT_FALSE(p.plan);
    EXPECT_NE(p.error.find(want), std::string::npos) << p.error;
  }
  // At the limits, it lowers.
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    return many_capacities(kMaxCapacitiesPerFragment, kMaxReadbacksPerPoint);
  };
  World w(false, DeviceClass::VulkanCore, o);
  const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}}), w.preset(), w.r);
  EXPECT_TRUE(p.plan) << p.error;
}

// ---- Registry snapshots and warmed sets while frames are in flight -----------------------------------------------

TEST(Snapshots, APackageRegisteredWhileFramesOfTheOldSnapshotAreInFlight) {
  World w;
  const std::shared_ptr<const RegistrySnapshot> A = w.snapshot();
  const std::shared_ptr<const Pipelines> PA = w.pipelines();
  // A chain no fused form of A covers, and one B's will: fill -> offset -> tint -> encode.
  const Graph g = chain(*w.snapshot(), {{"t.offset", amount(0.5f)}, {"t.tint", tint(0.3f)}});
  const ResolvedPreset pa = w.preset();
  const Lowered before = lower(canonical(g).shape, pa, *A);
  ASSERT_TRUE(before.plan) << before.error;
  for (const PlanChain& c : before.plan->chains) EXPECT_NE(c.id, "t.fuse.offset_tint");

  // Frames lowered, instantiated, recorded and submitted against A on four threads, left in flight...
  constexpr int kThreads = 4, kFrames = 6;
  struct Lane {
    std::vector<std::shared_ptr<gpu::Frame>> frames;
    std::vector<std::shared_ptr<gpu::Recording>> recordings;
    std::vector<Instance> instances;
    std::vector<std::shared_ptr<const Plan>> plans;
    std::string error;
  };
  std::vector<Lane> lanes(kThreads);
  std::atomic<bool> go{false};
  std::vector<std::jthread> threads;
  // Joins the threads, then completes what they submitted, then releases their frames: on every exit, a failed
  // assertion's or an exception's included, so the failure is reported rather than a joinable thread terminating the
  // test, and the device closes with every submission delivered. Each step is idempotent.
  const auto join = [&] {
    go = true;
    for (std::jthread& t : threads)
      if (t.joinable()) t.join();
  };
  const auto settle = [&] {
    join();
    w.td->completeAll();
    for (Lane& lane : lanes) {
      for (const auto& f : lane.frames) f->release();
      lane.frames.clear();
    }
  };
  struct Settled {
    const decltype(settle)& run;
    ~Settled() { run(); }
  } settled{settle};
  threads.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t)
    threads.emplace_back([&, t]() {
      while (!go) std::this_thread::yield();
      Lane& lane = lanes[std::size_t(t)];
      try {
        FixedResolver res(w.td->device(), Answer::Keep);
        for (int k = 0; k < kFrames && lane.error.empty(); ++k) {
          const Canonical c = canonical(g);
          const Lowered l = lower(c.shape, pa, *A);
          if (!l.plan) {
            lane.error = l.error;
            break;
          }
          lane.plans.push_back(l.plan);
          InstanceContext ctx;
          ctx.graph = &g;
          ctx.canonical = &c;
          ctx.plan = l.plan.get();
          ctx.registry = A;
          ctx.preset = &pa;
          ctx.resolver = &res;
          ctx.pipelines = PA;
          ctx.device = &w.td->device();
          Instantiated in = instantiate(ctx);
          if (!in.instance) {
            lane.error = in.error;
            break;
          }
          lane.instances.push_back(std::move(*in.instance));
          lane.error = submit_all(*w.td, w.td->device(), lane.instances.back(), ctx, lane.frames, lane.recordings);
        }
      } catch (const std::exception& x) {  // for the test's thread to report
        lane.error = std::string("threw: ") + x.what();
      } catch (...) {
        lane.error = "threw";
      }
    });
  // ...while B, A with one kind and one fused form more, is built from A and warmed from A's set.
  go = true;
  Registry rb(*A);
  NodeKind late;
  late.id = "t.late";
  late.stage = Stage::Frame;
  late.inputs = {port("in", display())};
  late.params = {f32("amount")};
  late.output = as_port(0);
  ASSERT_TRUE(rb.add_kind(late));
  add(rb, impl("t.late", "t.late", "", {"t.rgba16", "", {}}, generic));
  line(rb, "t.late", {"t.late"});
  fused(rb, "t.fuse.offset_tint", {{"t.offset", "t.offset", 0}, {"t.tint", "t.tint", 0}});
  const std::shared_ptr<const RegistrySnapshot> B = rb.freeze();
  std::string e;
  const std::shared_ptr<const Pipelines> PB = Pipelines::warm(*B, w.td->device(), PA.get(), &e);
  ASSERT_TRUE(PB) << e;
  join();
  for (const Lane& lane : lanes) EXPECT_EQ(lane.error, "");

  // What extending A cost: B shares every item of A by pointer and holds three more; only the preset lines are copied.
  const auto ca = A->counts(), cb = B->counts();
  EXPECT_EQ(cb.kinds, ca.kinds + 1);
  EXPECT_EQ(cb.implementations, ca.implementations + 1);
  EXPECT_EQ(cb.fused, ca.fused + 1);
  EXPECT_EQ(cb.lines, ca.lines + 2);  // t.late's line on each class
  EXPECT_EQ(B->implementation("t.tint", "t.tint"), A->implementation("t.tint", "t.tint"));
  EXPECT_EQ(B->kind("t.tint"), A->kind("t.tint"));
  const std::size_t shared_items = ca.kinds + ca.implementations + ca.forms + ca.tuning + ca.fused;
  std::printf("snapshot extension: %zu items shared (%zu kinds, %zu implementations, %zu forms, %zu tuning fields, %zu "
              "fused forms), %zu item pointers copied, 3 items added, %zu preset lines copied by value\n",
              shared_items, ca.kinds, ca.implementations, ca.forms, ca.tuning, ca.fused,
              shared_items + 3, cb.lines);
  std::printf("warm from A's set: %zu pipelines shared, %zu created\n", PB->size() - PB->created(), PB->created());
  EXPECT_EQ(PB->created(), 2u);  // t.late's pipeline and the fused form's: the rest shared with A's set
  EXPECT_EQ(PB->size(), PA->size() + 2);
  EXPECT_EQ(*PB->of("t.offset", "t.offset"), *PA->of("t.offset", "t.offset"));
  EXPECT_FALSE(PA->of("t.late", "t.late"));
  EXPECT_NE(A->content_hash(), B->content_hash());

  // A's frames complete as they were recorded, holding A and its set; their plans are what A gave before B existed.
  settle();
  for (const Lane& lane : lanes) {
    EXPECT_EQ(lane.instances.size(), std::size_t(kFrames));
    for (const Instance& i : lane.instances) {
      EXPECT_EQ(i.registry, A);
      EXPECT_EQ(i.pipelines, PA);
      EXPECT_TRUE(i.chains.empty() ||
                  std::none_of(i.chains.begin(), i.chains.end(), [&](std::uint32_t c) {
                    return lane.plans[0]->chains[c].id == "t.fuse.offset_tint";
                  }));
    }
    for (const auto& pl : lane.plans) EXPECT_EQ(*pl, *before.plan);
  }
  const Lowered after = lower(canonical(g).shape, pa, *A);
  ASSERT_TRUE(after.plan);
  EXPECT_EQ(*after.plan, *before.plan);

  // Later frames read B: the chain fuses there, and the new kind runs with its pipeline from B's set.
  std::string pe;
  const std::optional<ResolvedPreset> pb = preset_for(rb, w.cls, {}, 1, w.width, w.height, &pe);
  ASSERT_TRUE(pb) << pe;
  const Lowered lb = lower(canonical(g).shape, *pb, *B);
  ASSERT_TRUE(lb.plan) << lb.error;
  EXPECT_TRUE(std::any_of(lb.plan->chains.begin(), lb.plan->chains.end(),
                          [](const PlanChain& c) { return c.id == "t.fuse.offset_tint"; }));
  for (const Graph& gb : {g, chain(*B, {{"t.late", amount(0.25f)}})}) {
    const Canonical cb = canonical(gb);
    const Lowered l = lower(cb.shape, *pb, *B);
    ASSERT_TRUE(l.plan) << l.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    InstanceContext ctx;
    ctx.graph = &gb;
    ctx.canonical = &cb;
    ctx.plan = l.plan.get();
    ctx.registry = B;
    ctx.preset = &*pb;
    ctx.resolver = &res;
    ctx.pipelines = PB;
    ctx.device = &w.td->device();
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    Runner run(*w.td);
    const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &pe);
    ASSERT_FALSE(out.empty()) << pe;
    EXPECT_EQ(all_completed(out), "");
    run.release();
    // B's frames with A's set: the fused form, or the new kind, is not warmed there and is refused by name.
    ctx.pipelines = PA;
    const Instantiated stale = instantiate(ctx);
    EXPECT_FALSE(stale.instance);
    EXPECT_NE(stale.error.find("not in the instance's warmed pipelines"), std::string::npos) << stale.error;
  }
}


TEST(Snapshots, AnImplementationRegisteredAgainUnderItsNameIsNeverGivenAnotherRegistrationsPipelines) {
  // Two registries, each registering t.offset with one module, its entries "main", "vs" and "fs" and its pipelines in
  // one order: in A, a render pipeline into RGBA16Float, in B the same entries into RGBA8Unorm with blending. Names,
  // modules and entries are all the same; the render state is not. A set warmed for B from A's must make B's own, and
  // neither set serves the other's instance.
  const std::shared_ptr<const gpu::ShaderModule> m = module("t.offset.shared");
  const auto offset = [m](gpu::ColorTargetDesc target) {
    return [m, target](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.offset") return std::nullopt;
      Implementation i = impl("t.offset", "t.offset", "", {"t.rgba16", "", {}}, generic);
      i.exec.modules = {m};
      gpu::RenderPipelineDesc draw;
      draw.module = m;
      draw.vertex = "vs";
      draw.fragment = "fs";
      draw.colors = {target};
      draw.label = "t.offset.draw";
      i.exec.pipelines = {gpu::ComputePipelineDesc{m, "main", "t.offset.main"}, draw};
      return i;
    };
  };
  ExecOptions oa, ob;
  oa.replace = offset({gpu::Format::RGBA16Float});
  ob.replace = offset({gpu::Format::RGBA8Unorm, true, gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha});
  World w(false, DeviceClass::VulkanCore, oa);
  const std::shared_ptr<const RegistrySnapshot> A = w.snapshot();
  const std::shared_ptr<const Pipelines> PA = w.pipelines();
  Registry rb;
  register_exec(rb, ob);
  const std::shared_ptr<const RegistrySnapshot> B = rb.freeze();
  std::string e;
  const std::shared_ptr<const Pipelines> PB = Pipelines::warm(*B, w.td->device(), PA.get(), &e);
  ASSERT_TRUE(PB) << e;
  // No item of B is one of A's, so nothing is shared, t.offset's pipelines included.
  EXPECT_EQ(PB->created(), PB->size());
  const std::vector<gpu::Pipeline*>* a = PA->of("t.offset", "t.offset");
  const std::vector<gpu::Pipeline*>* b = PB->of("t.offset", "t.offset");
  ASSERT_TRUE(a && b);
  ASSERT_EQ(a->size(), 2u);
  ASSERT_EQ(b->size(), 2u);
  for (std::size_t k = 0; k < 2; ++k) EXPECT_NE((*a)[k], (*b)[k]) << k;
  // Each set answers for its own registration of t.offset, and for no other.
  EXPECT_EQ(PA->of(*A->implementation("t.offset", "t.offset")), a);
  EXPECT_EQ(PB->of(*B->implementation("t.offset", "t.offset")), b);
  EXPECT_FALSE(PA->of(*B->implementation("t.offset", "t.offset")));
  EXPECT_FALSE(PB->of(*A->implementation("t.offset", "t.offset")));

  // A graph of each registry instantiated against the other's set is refused, naming the implementation; with its own,
  // it instantiates.
  std::string pe;
  const std::optional<ResolvedPreset> pb = preset_for(rb, w.cls, {}, 1, w.width, w.height, &pe);
  ASSERT_TRUE(pb) << pe;
  const ResolvedPreset pa = w.preset();
  for (const auto& [reg, preset, own, other] : {std::tuple{A, &pa, PA, PB}, std::tuple{B, &*pb, PB, PA}}) {
    const Graph g = chain(*reg, {{"t.offset", amount(0.5f)}});
    const Canonical c = canonical(g);
    const Lowered l = lower(c.shape, *preset, *reg);
    ASSERT_TRUE(l.plan) << l.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    InstanceContext ctx;
    ctx.graph = &g;
    ctx.canonical = &c;
    ctx.plan = l.plan.get();
    ctx.registry = reg;
    ctx.preset = preset;
    ctx.resolver = &res;
    ctx.device = &w.td->device();
    ctx.pipelines = other;
    const Instantiated stale = instantiate(ctx);
    EXPECT_FALSE(stale.instance);
    EXPECT_NE(stale.error.find("from another registration of it"), std::string::npos) << stale.error;
    EXPECT_NE(stale.error.find("t.offset"), std::string::npos) << stale.error;
    ctx.pipelines = own;
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    Runner run(*w.td);
    const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &pe);
    ASSERT_FALSE(out.empty()) << pe;
    EXPECT_EQ(all_completed(out), "");
    run.release();
  }
}


// ---- Reservations are the device's need; the plan never sees the device -------------------------------------------

TEST(Reservation, EachUnitReservesItsDevicesNeedAndThePlanIsTheSameOnEveryDevice) {
  World w(true, DeviceClass::VulkanCore, {}, false);
  const Graph g = built(today_3d(*w.snapshot(), 2, true, true));
  const ResolvedPreset pr = w.preset({}, 2);
  // The plan is lowered with no device at all (lower's signature takes none, nor does its memo key), once.
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  const PlanKey key = plan_key(p.canonical.shape, pr, *w.snapshot());
  // Two devices of the class: the trace device as it is, and one that pads every texture by 4 KiB.
  CountingDevice padded(w.td->device());
  padded.pad = 4096;
  std::string e;
  const std::shared_ptr<const Pipelines> padded_pipes = Pipelines::warm(*w.snapshot(), padded, nullptr, &e);
  ASSERT_TRUE(padded_pipes) << e;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext plain = w.context(g, p.canonical, *p.plan, pr, res);
  InstanceContext pads = plain;
  pads.device = &padded;
  pads.pipelines = padded_pipes;
  const Instantiated a = instantiate(plain), b = instantiate(pads);
  ASSERT_TRUE(a.instance && b.instance) << a.error << b.error;
  ASSERT_EQ(a.instance->units.size(), b.instance->units.size());
  std::size_t textured = 0;
  for (std::size_t ui = 0; ui < a.instance->units.size(); ++ui) {
    const Unit& ua = a.instance->units[ui];
    const Unit& ub = b.instance->units[ui];
    EXPECT_EQ(ua.labels.passes, ub.labels.passes);  // the same graph: one plan, two devices
    const gpu::Reservation na = w.td->device().need(ua.graph), nb = padded.need(ub.graph);
    // The trace device places a texture at its bytes (its backend's footprint is the texture's size, aligned 1), so
    // its need equals needOf; the stream reservation is the instance's own (each stream slot's reserve), on both.
    EXPECT_EQ(na.textures, gpu::needOf(ua.graph, w.cls).textures);
    EXPECT_EQ(ua.reservation.textures, na.textures);
    EXPECT_EQ(ub.reservation.textures, nb.textures);
    EXPECT_EQ(ua.reservation.scratch, na.scratch);
    EXPECT_EQ(ua.reservation.readback, na.readback);
    EXPECT_EQ(ub.reservation.scratch, ua.reservation.scratch);
    EXPECT_EQ(ub.reservation.stream, ua.reservation.stream);
    if (na.textures) {
      ++textured;
      EXPECT_GT(ub.reservation.textures, ua.reservation.textures);
    }
    // growth is what placing the unit on the frame takes, not the unit's reservation: the trace device places the graph
    // in what needOf gives, so a frame admitted at that needs nothing, though the padded reservation is larger.
    gpu::Reservation lower_bound = gpu::needOf(ub.graph, w.cls);
    lower_bound.stream = ub.reservation.stream;
    gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), lower_bound);
    ASSERT_TRUE(adm.frame) << adm.what;
    EXPECT_EQ(growth(ub, *adm.frame), 0u);
    adm.frame->release();
    // Without its textures' part, or its stream part, it is short of them however much it has free of the rest.
    for (std::uint64_t gpu::Reservation::* part : {&gpu::Reservation::textures, &gpu::Reservation::stream}) {
      if (!(lower_bound.*part)) continue;
      gpu::Reservation bare = lower_bound;
      bare.*part = 0;
      bare.scratch += lower_bound.*part;
      gpu::Admission odd = w.td->device().admit(w.td->device().frameBudget(), bare);
      ASSERT_TRUE(odd.frame) << odd.what;
      EXPECT_GT(growth(ub, *odd.frame), 0u);
      odd.frame->release();
    }
  }
  EXPECT_GT(textured, 0u);
  // The plan, and its key, are what they were: the device reached the instances only.
  const Planned again = plan_of(g, pr, w.r);
  ASSERT_TRUE(again.plan);
  EXPECT_EQ(*again.plan, *p.plan);
  EXPECT_EQ(plan_key(again.canonical.shape, pr, *w.snapshot()), key);
  // Pipelines warmed on one device and a reservation sized for another, or pipelines with no device, are refused.
  InstanceContext mixed = plain;
  mixed.device = &padded;
  const Instantiated m = instantiate(mixed);
  EXPECT_FALSE(m.instance);
  EXPECT_NE(m.error.find("warmed on another device"), std::string::npos) << m.error;
  mixed.device = nullptr;
  const Instantiated n = instantiate(mixed);
  EXPECT_FALSE(n.instance);
  EXPECT_NE(n.error.find("no device"), std::string::npos) << n.error;
}

// ---- The judge's limits against every graph the repository builds ------------------------------------------------

struct LimitCounts {
  std::size_t readbacks = 0, fragment_caps = 0, segment_caps = 0;
};

LimitCounts limit_counts(const Instance& inst) {
  LimitCounts c;
  for (const Work& w : inst.works) {
    for (const JudgedPoint& j : w.fragment->judged) c.readbacks = std::max(c.readbacks, j.readbacks.size());
    c.fragment_caps = std::max(c.fragment_caps, w.fragment->capacities.size());
  }
  for (const Unit& u : inst.units)
    for (const JudgedSegment& j : u.judged) {
      std::set<std::uint32_t> caps;
      for (const JudgedSegment& k : u.judged)
        if (k.segment == j.segment) caps.insert(inst.works[k.work].capacities.begin(), inst.works[k.work].capacities.end());
      c.segment_caps = std::max(c.segment_caps, caps.size());
    }
  return c;
}

TEST(Judge, EveryGraphTheRepositoryBuildsIsWellInsideTheJudgesLimits) {
  struct Case {
    std::string name;
    bool standins;
    std::uint32_t steps;
    std::function<Graph(const RegistrySnapshot&)> make;
  };
  std::vector<Case> cases = {
      {"test graph of 30", false, 1, [](const RegistrySnapshot& r) { return built(test_graph(r, 30)); }},
      {"test graph of 200", false, 1, [](const RegistrySnapshot& r) { return built(test_graph(r, 200)); }},
      {"three segments", false, 1, [](const RegistrySnapshot& r) { return three_segments(r); }},
      {"shared chain", false, 1,
       [](const RegistrySnapshot& r) { return chain(r, {{"t.tint_shared", tint(0.2f)}, {"t.pool_shared", seed(3)}}); }},
      {"pools", false, 1,
       [](const RegistrySnapshot& r) { return chain(r, {{"t.pool", seed(1)}, {"t.pool_shared", seed(2)}, {"t.offset", amount(0.5f)}}); }},
      {"surface", false, 1, [](const RegistrySnapshot& r) { return surface_graph(r); }},
      {"today's 2D frame, ids and cache", true, 1, [](const RegistrySnapshot& r) { return built(today_2d(r, true, true)); }},
  };
  for (std::uint32_t steps : {1u, 2u, 4u, 8u})
    cases.push_back({"today's 3D frame at " + std::to_string(steps) + " steps, ids and cache", true, steps,
                     [steps](const RegistrySnapshot& r) { return built(today_3d(r, steps, true, true)); }});
  for (std::uint32_t k : {0u, 1u, 3u}) {
    cases.push_back({"a window of " + std::to_string(k), false, 1,
                     [k](const RegistrySnapshot& r) { return built(temporal_frame(r, 4, k, SceneFrames{0, 10})); }});
    cases.push_back({"today's 3D frame at 8 steps under a window of " + std::to_string(k), true, 8,
                     [k](const RegistrySnapshot& r) { return built(today_3d_window(r, 8, 4, k, SceneFrames{0, 10})); }});
  }
  LimitCounts most;
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : cases) {
      World w(c.standins, cls);
      const Graph g = c.make(*w.snapshot());
      const ResolvedPreset pr = w.preset({}, c.steps);
      const Planned p = plan_of(g, pr, w.r);
      ASSERT_TRUE(p.plan) << c.name << ": " << p.error;
      LimitCounts row;
      for (Answer a : {Answer::Keep, Answer::Publish}) {
        FixedResolver res(w.td->device(), a);
        InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
        if (c.name == "surface") ctx.surfaces = w.td->surfaces(gpu::Format::RGBA8Unorm, w.width, w.height, 1);
        const Instantiated in = instantiate(ctx);
        ASSERT_TRUE(in.instance) << c.name << ": " << in.error;
        const LimitCounts n = limit_counts(*in.instance);
        for (const Unit& u : in.instance->units)  // each report has the place of its own capacity in its segment's list
          for (const JudgedSegment& j : u.judged)
            for (std::size_t k = 0; k < j.places.size(); ++k)
              EXPECT_EQ(u.reported.at(j.segment).at(j.places[k]), in.instance->works[j.work].capacities.at(k)) << c.name;
        row = {std::max(row.readbacks, n.readbacks), std::max(row.fragment_caps, n.fragment_caps),
               std::max(row.segment_caps, n.segment_caps)};
      }
      if (cls == DeviceClass::VulkanCore)
        std::printf("judge limits | %-60s | readbacks/point %zu of %zu | capacities/fragment %zu of %zu | "
                    "capacities/segment %zu\n",
                    c.name.c_str(), row.readbacks, kMaxReadbacksPerPoint, row.fragment_caps, kMaxCapacitiesPerFragment,
                    row.segment_caps);
      most = {std::max(most.readbacks, row.readbacks), std::max(most.fragment_caps, row.fragment_caps),
              std::max(most.segment_caps, row.segment_caps)};
    }
  // The ruling: where a real graph comes within 2 of a limit, the storage is raised rather than the graph refused.
  EXPECT_LT(most.readbacks + 2, kMaxReadbacksPerPoint);
  EXPECT_LT(most.fragment_caps + 2, kMaxCapacitiesPerFragment);
}

// The slot keys' room (instance.h, above SlotSite): no key is 0 or all ones (the layer's reserved whole-frame growth
// key), own keys and product keys never meet, and each limit refuses at its own bound.
TEST(SlotKeys, NoKeyIsZeroOrAllOnesAndEachLimitRefusesAtItsBound) {
  constexpr std::uint32_t kAllOnes = ~0u, top = kMaxSlotKeyNodes - 1;
  // The one key that would be all ones: the last node field, a shadow work, the last template. Its node is refused.
  EXPECT_FALSE(own_slot_key(kMaxSlotKeyNodes, 0x3FFF, true));
  EXPECT_FALSE(own_slot_key(kMaxSlotKeyNodes, 0, false));
  EXPECT_FALSE(product_slot_key(kMaxSlotKeyNodes, Port::Main, 0, 0, false));
  EXPECT_EQ(own_slot_key(top, 0x3FFF, true), 0xFFFEFFFFu);
  EXPECT_EQ(product_slot_key(top, Port::Ids, 7, 1023, true), 0xFFFE7FFFu);
  EXPECT_EQ(own_slot_key(0, 0, false), 0x18000u);
  EXPECT_EQ(product_slot_key(0, Port::Main, 0, 0, false), 0x10000u);
  EXPECT_FALSE(own_slot_key(0, 0x4000, false));
  EXPECT_FALSE(product_slot_key(0, Port::Main, 8, 0, false));
  EXPECT_FALSE(product_slot_key(0, Port::Main, 0, 1024, false));
  for (std::uint32_t node : {0u, top})
    for (bool shadow : {false, true}) {
      for (std::uint32_t t = 0; t < 0x4000; ++t) {
        const auto k = own_slot_key(node, t, shadow);
        ASSERT_TRUE(k);
        ASSERT_NE(*k, 0u);
        ASSERT_NE(*k, kAllOnes);
        ASSERT_TRUE(*k & 0x8000);  // an own key
      }
      for (Port port : {Port::Main, Port::Ids})
        for (std::uint32_t c = 0; c < 8; ++c)
          for (std::uint32_t p = 0; p < 1024; ++p) {
            const auto k = product_slot_key(node, port, c, p, shadow);
            ASSERT_TRUE(k);
            ASSERT_NE(*k, 0u);
            ASSERT_NE(*k, kAllOnes);
            ASSERT_FALSE(*k & 0x8000);  // a product key
          }
    }
}

// ---- A record callback's pins (RecordContext::pin) --------------------------------------------------------------

/// t.tint recording through its usual implementation, with `before` run first in its record callback (the pin a
/// producer such as engine.view3d takes on a mesh before it dispatches).
ExecOptions pinning(std::function<void(RecordContext&)> before) {
  ExecOptions o;
  o.replace = [before](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = impl("t.tint", "t.tint.pin", "", {"t.rgba16", "", {}}, generic);
    i.exec.record = [before, inner = i.exec.record](RecordContext& c) {
      before(c);
      inner(c);
    };
    return i;
  };
  return o;
}

/// One unit's instance (t.tint after t.fill), admitted and prepared, ready for recordings of its unit.
struct PinRun {
  World w;
  ResolvedPreset pr;
  Graph g;
  Planned p;
  std::unique_ptr<FixedResolver> res;
  InstanceContext ctx;
  Instantiated in;
  std::shared_ptr<gpu::Frame> frame;

  /// `held`: the test's range handle (which the callback reads), released before the device goes, whatever assertion
  /// ended the test; and every pending submission completed, which the device requires of its owner before it goes.
  PinRun(const ExecOptions& o, std::shared_ptr<gpu::ResidentRange>* held)
      : w(false, DeviceClass::VulkanCore, o), held_(held) {
    pr = w.preset();
    g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}});
    p = plan_of(g, pr, w.r);
    if (!p.plan) {
      ADD_FAILURE() << p.error;
      return;
    }
    res = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
    ctx = w.context(g, p.canonical, *p.plan, pr, *res);
    in = instantiate(ctx);
    if (!in.instance || in.instance->units.size() != 1) {
      ADD_FAILURE() << "one unit expected: " << in.error;
      return;
    }
    frame = admitted();
  }
  bool ok() const { return in.instance && frame; }
  /// A frame admitted for the unit and prepared (a retry records into a frame of its own, as the Runner's does).
  std::shared_ptr<gpu::Frame> admitted() {
    gpu::Device& dev = w.td->device();
    gpu::Admission adm = dev.admit(dev.frameBudget(), in.instance->units[0].reservation);
    if (!adm.frame) {
      ADD_FAILURE() << adm.what;
      return nullptr;
    }
    std::string e;
    if (!prepare(*in.instance, 0, *adm.frame, ctx, &e)) ADD_FAILURE() << e;
    return adm.frame;
  }
  /// A recording of the unit into `into` (the first frame when none), recorded; `error` holds what record reported.
  std::shared_ptr<gpu::Recording> recorded(std::string* error, std::shared_ptr<gpu::Frame> into = nullptr) {
    const Unit& u = in.instance->units[0];
    auto rec = w.td->device().record(into ? into : frame, u.graph, u.bindings, u.labels);
    if (!record(*in.instance, 0, *rec, w.td->device(), ctx, error) && error && error->empty()) *error = "refused";
    return rec;
  }
  bool submit(const std::shared_ptr<gpu::Recording>& rec) {
    for (std::uint32_t s = 0; s < rec->segments(); ++s) {
      gpu::SegmentRef ref{rec, s};
      if (!w.td->device().submit(std::span<const gpu::SegmentRef>(&ref, 1))) return false;
    }
    return true;
  }
  /// A published resident range of `n` bytes, its first word `word`, under `label`.
  std::shared_ptr<gpu::ResidentRange> range(std::string label, std::uint32_t word, std::uint64_t n = 256) {
    gpu::Device& dev = w.td->device();
    auto r = dev.allocate(dev.residentBudget(), n, std::move(label));
    if (!r || r->state() != gpu::RangeState::Allocated || !r->cpu()) {
      ADD_FAILURE() << "the range was not allocated mapped";
      return r;
    }
    std::memcpy(r->cpu(), &word, sizeof word);
    if (!r->publish()) ADD_FAILURE() << "the range was not published";
    return r;
  }
  std::uint64_t resident() { return w.td->device().residentBudget().used(); }
  ~PinRun() {
    if (held_) held_->reset();
    if (w.td) w.td->completeAll();
  }

 private:
  std::shared_ptr<gpu::ResidentRange>* held_ = nullptr;
};

static_assert(!std::is_copy_constructible_v<RecordingReach> && !std::is_move_constructible_v<RecordingReach> &&
                  !std::is_copy_assignable_v<RecordingReach> && !std::is_move_assignable_v<RecordingReach>,
              "a record callback cannot keep its context's reach to the recording");

TEST(RecordPin, ACallbacksPinOfAPublishedRangeResolvesItForThePass) {
  std::shared_ptr<gpu::ResidentRange> mesh;
  std::vector<gpu::Pin> pins;
  PinRun run(pinning([&](RecordContext& c) { pins.push_back(c.pin(mesh)); }), &mesh);
  ASSERT_TRUE(run.ok());
  mesh = run.range("mesh.positions", 0x5EED1234u);
  std::string e;
  auto rec = run.recorded(&e);
  ASSERT_EQ(e, "");
  EXPECT_NE(rec->state(), gpu::RecordingState::Refused) << rec->refusal();
  ASSERT_FALSE(pins.empty());
  for (const gpu::Pin& pin : pins) {
    EXPECT_TRUE(pin.ok());
    // The pin resolves the range the node named: its location, and (bytes) its address; the trace device runs no code,
    // so what the pass would read there is the range's own bytes, read back here through the range.
    EXPECT_EQ(pin.location.buffer, mesh->location().buffer);
    EXPECT_EQ(pin.location.offset, mesh->location().offset);
    EXPECT_NE(pin.address, 0u);
  }
  std::uint32_t first = 0;
  std::memcpy(&first, mesh->cpu(), sizeof first);
  EXPECT_EQ(first, 0x5EED1234u);
  ASSERT_TRUE(run.submit(rec));
  run.w.td->completeAll();
  EXPECT_EQ(run.w.td->lifetimeViolations(), 0u) << run.w.td->lastLifetimeViolation();
}

TEST(RecordPin, APinOfARetiredRangeLeavesTheRecordingRefusedAndRecordNamesTheRange) {
  std::shared_ptr<gpu::ResidentRange> mesh;
  std::vector<gpu::Pin> pins;
  PinRun run(pinning([&](RecordContext& c) { pins.push_back(c.pin(mesh)); }), &mesh);
  ASSERT_TRUE(run.ok());
  mesh = run.range("mesh.retired", 7);
  mesh->retire();
  std::string e;
  auto rec = run.recorded(&e);
  EXPECT_EQ(rec->state(), gpu::RecordingState::Refused);
  ASSERT_FALSE(pins.empty());
  EXPECT_FALSE(pins.front().ok());
  EXPECT_NE(e.find("mesh.retired"), std::string::npos) << e;
  rec.reset();
}

TEST(RecordPin, AContextWithoutARecordingRefusesItsPinByName) {
  // Nothing outside a test reaches this path: record makes every context with its recording. A copy made without one
  // refuses the pin, naming the range and the cause, and does not pin silently.
  std::shared_ptr<gpu::ResidentRange> mesh;
  std::string refusal;
  bool ok = true;
  PinRun run(pinning([&](RecordContext& c) {
    const RecordContext bare{c.list,  c.device,         c.pipelines, c.graph, c.pass,  c.tmpl,  c.template_index,
                             c.repetition, c.count, c.uses, c.nodes, c.sizes, c.width, c.height, c.frame};
    ok = bare.pin(mesh).ok();
    refusal = bare.refusal();
  }), &mesh);
  ASSERT_TRUE(run.ok());
  mesh = run.range("mesh.bare", 4);
  std::string e;
  auto rec = run.recorded(&e);
  EXPECT_FALSE(ok);
  EXPECT_NE(refusal.find("mesh.bare"), std::string::npos) << refusal;
  EXPECT_NE(refusal.find("holds no recording"), std::string::npos) << refusal;
  rec.reset();
}

TEST(RecordPin, ARetryPinsAgainAndTheEarlierRecordingsPinIsNotReused) {
  // Two recordings of the one unit, each pinning in its own callback. The range is retired while both are in flight:
  // its memory goes only when the later recording completes too, so that recording held a pin of its own.
  std::shared_ptr<gpu::ResidentRange> mesh;
  std::vector<gpu::Pin> pins;
  PinRun run(pinning([&](RecordContext& c) { pins.push_back(c.pin(mesh)); }), &mesh);
  ASSERT_TRUE(run.ok());
  const std::uint64_t before = run.resident();
  mesh = run.range("mesh.retry", 1);
  const std::uint64_t with = run.resident();
  ASSERT_GT(with, before);
  std::string e;
  auto first = run.recorded(&e);
  ASSERT_EQ(e, "");
  const std::size_t first_pins = pins.size();
  ASSERT_GT(first_pins, 0u);
  ASSERT_TRUE(run.submit(first));
  std::shared_ptr<gpu::Frame> again = run.admitted();
  ASSERT_TRUE(again);
  auto retry = run.recorded(&e, again);
  ASSERT_EQ(e, "");
  EXPECT_EQ(pins.size(), 2 * first_pins);  // the retry's callback pinned again
  ASSERT_TRUE(run.submit(retry));
  mesh->retire();
  mesh.reset();
  EXPECT_EQ(run.resident(), with);  // pinned by both
  ASSERT_GE(run.w.td->pending().size(), 2u);
  // Complete the first recording's submissions only.
  for (std::uint32_t s = 0; s < first->segments(); ++s) ASSERT_TRUE(run.w.td->complete());
  EXPECT_EQ(run.resident(), with) << "the retry's pin went with the first recording's";
  run.w.td->completeAll();
  EXPECT_EQ(run.resident(), before);
  EXPECT_EQ(run.w.td->lifetimeViolations(), 0u) << run.w.td->lastLifetimeViolation();
}

TEST(RecordPin, ARetryOnTheFrameItContinuesPinsAfreshThroughItsCompletion) {
  // The retry path itself: the unit's segment fails, retry() instantiates it again on the same frame, and its recording
  // calls the callback again, which pins afresh. While the retry's segment is in flight the range is retired: its
  // memory stays (the retry's own pin holds it, the failed recording's having gone with that recording) and goes when
  // the retry completes.
  std::shared_ptr<gpu::ResidentRange> mesh;
  std::vector<gpu::Pin> pins;
  PinRun run(pinning([&](RecordContext& c) { pins.push_back(c.pin(mesh)); }), &mesh);
  ASSERT_TRUE(run.ok());
  run.frame.reset();  // the Runner admits the unit's frame itself
  const std::uint64_t before = run.resident();
  mesh = run.range("mesh.continued", 5);
  const std::uint64_t with = run.resident();
  Runner runner(*run.w.td);
  runner.fail = [](std::uint32_t, std::uint32_t segment) { return segment == 0; };
  std::string e;
  const std::vector<UnitOutcome> out = runner.run(*run.in.instance, run.ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(cutoff(out[0]), std::optional<std::uint32_t>(0));
  const std::size_t first_pins = pins.size();
  ASSERT_GT(first_pins, 0u);
  EXPECT_EQ(run.resident(), with);  // the failed recording completed; the range is still its owner's
  const Instantiated rt = retry(*run.in.instance, out, run.ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->units.size(), 1u);
  EXPECT_EQ(rt.instance->units[0].continues, std::optional<std::uint32_t>(0));
  const std::shared_ptr<gpu::Frame> frame = runner.frames[0];
  runner.fail = nullptr;
  bool held_in_flight = false;
  runner.before = [&](std::uint32_t, std::uint32_t segment, gpu::Recording&) {
    if (segment != 0 || !mesh) return;
    mesh->retire();
    mesh.reset();
    held_in_flight = run.resident() == with;
  };
  const std::vector<UnitOutcome> again = runner.run(*rt.instance, run.ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(runner.frames[0], frame);  // the same frame, continued
  ASSERT_GT(pins.size(), first_pins);  // the retry's callback pinned again
  for (std::size_t k = first_pins; k < pins.size(); ++k) EXPECT_TRUE(pins[k].ok());
  EXPECT_TRUE(held_in_flight) << "the retry's segment ran without a pin of its own";
  runner.release();
  EXPECT_EQ(run.resident(), before);
  EXPECT_EQ(run.w.td->lifetimeViolations(), 0u) << run.w.td->lastLifetimeViolation();
}

TEST(RecordPin, ThePinIsReleasedWithTheRecording) {
  std::shared_ptr<gpu::ResidentRange> mesh;
  PinRun run(pinning([&](RecordContext& c) { c.pin(mesh); }), &mesh);
  ASSERT_TRUE(run.ok());
  const std::uint64_t before = run.resident();
  // Submitted: the retired range's memory stays until the recording's last submitted segment completes.
  {
    mesh = run.range("mesh.submitted", 2);
    const std::uint64_t with = run.resident();
    std::string e;
    auto rec = run.recorded(&e);
    ASSERT_EQ(e, "");
    ASSERT_TRUE(run.submit(rec));
    mesh->retire();
    mesh.reset();
    EXPECT_EQ(run.resident(), with);
    run.w.td->completeAll();
    EXPECT_EQ(run.resident(), before);
  }
  // Submitted nothing: the pin goes at once, when the recording goes, with nobody releasing it.
  {
    mesh = run.range("mesh.unsubmitted", 3);
    const std::uint64_t with = run.resident();
    std::shared_ptr<gpu::Frame> second = run.admitted();
    ASSERT_TRUE(second);
    std::string e;
    auto rec = run.recorded(&e, second);
    ASSERT_EQ(e, "");
    mesh->retire();
    mesh.reset();
    EXPECT_EQ(run.resident(), with);  // the unsubmitted recording still holds its pin
    rec.reset();
    EXPECT_EQ(run.resident(), before);
  }
  EXPECT_EQ(run.w.td->lifetimeViolations(), 0u) << run.w.td->lastLifetimeViolation();
}

// ---- Which elements' ids a node reads -------------------------------------------------------------------------

/// The frame unit's slots whose label holds `part`.
std::size_t slots_with(const Unit& u, const std::string& part) {
  return std::size_t(std::count_if(u.labels.slots.begin(), u.labels.slots.end(),
                                   [&](const std::string& l) { return l.find(part) != std::string::npos; }));
}

/// The labels of a unit's passes that use slot `slot`.
std::vector<std::string> passes_using(const Unit& u, std::int64_t slot) {
  std::vector<std::string> out;
  for (std::size_t p = 0; p < u.graph.passes.size(); ++p) {
    const gpu::PassDecl& d = u.graph.passes[p];
    for (std::uint32_t k = 0; k < d.useCount; ++k)
      if (std::int64_t(u.graph.uses[d.firstUse + k].slot) == slot) {
        out.push_back(u.labels.passes[p]);
        break;
      }
  }
  return out;
}

// Today's eight-step 3D frame asking for ids: kept, the views' ids ride on their own productions, one view's of eight;
// read, one view is produced once more for its ids, not eight.
TEST(IdsRead, OneIdsSlotInsteadOfEightWithEverythingKept) {
  World s(true);
  const ResolvedPreset pr = s.preset({}, 8);
  const Graph plain = built(today_3d(*s.snapshot(), 8, false, false));
  const Graph with = built(today_3d(*s.snapshot(), 8, true, false));
  const Planned pp = plan_of(plain, pr, s.r), pw = plan_of(with, pr, s.r);
  ASSERT_TRUE(pp.plan && pw.plan) << pp.error << pw.error;
  for (Answer a : {Answer::Keep, Answer::Read}) {
    FixedResolver rp(s.td->device(), a), rw(s.td->device(), a);
    const Instantiated ip = instantiate(s.context(plain, pp.canonical, *pp.plan, pr, rp));
    const Instantiated iw = instantiate(s.context(with, pw.canonical, *pw.plan, pr, rw));
    ASSERT_TRUE(ip.instance && iw.instance) << ip.error << iw.error;
    ASSERT_EQ(iw.instance->units.size(), 1u);
    const Unit& u = iw.instance->units[0];
    EXPECT_EQ(slots_with(u, ".ids.v1.entity"), 3u) << name(a);  // the view's, the overlay's, the composite's
    EXPECT_EQ(slots_with(u, "engine.view3d#0.ids.v1.entity"), 1u) << name(a);
    if (a == Answer::Keep) {
      EXPECT_EQ(u.graph.passes.size(), ip.instance->units[0].graph.passes.size());
      EXPECT_EQ(slots_with(u, ".shadow."), 0u);
    } else {
      // Every view's main product is read: only the first is produced again, for its ids, with the overlay.
      std::set<std::string> shadows;
      for (const std::string& l : u.labels.passes)
        if (const auto at = l.find(".shadow."); at != std::string::npos) shadows.insert(l.substr(0, at));
      EXPECT_EQ(shadows, (std::set<std::string>{"engine.view3d#0", "engine.overlay2d#8"}));
    }
  }
}

// A step whose element the composite does not declare is bound no ids, even where something else demanded them: the
// overlay on every step and the view an ids root names at step 3.
TEST(IdsRead, AStepWhoseElementIsNotDeclaredIsBoundNoIds) {
  World s(true);
  const ResolvedPreset pr = s.preset({}, 8);
  const Graph g = views(*s.snapshot(), 8, {}, {3});
  const Planned p = plan_of(g, pr, s.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(s.td->device(), Answer::Keep);
  const Instantiated in = instantiate(s.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  const std::int64_t step3 = slot_of(u, "engine.view3d#3.ids.v1.entity");
  const std::int64_t overlay = slot_of(u, "engine.overlay2d#8.ids.v1.entity");
  ASSERT_GE(step3, 0);
  ASSERT_GE(overlay, 0);
  for (const std::string& l : passes_using(u, step3)) EXPECT_EQ(l.find("engine.composite"), std::string::npos) << l;
  std::vector<std::string> reads;
  for (const std::string& l : passes_using(u, overlay))
    if (l.find("engine.composite") != std::string::npos) reads.push_back(l);
  EXPECT_EQ(reads, (std::vector<std::string>{"engine.composite#9.composite[0]"}));
}

/// The stand-in composite's group with a second member whose fragment, with ids, reads the ids of element `e` of the
/// view3d port.
void composite_reading(Registry& r, std::int32_t e) {
  using gpu::Access;
  const PortForms forms{"t.picture", kIds, {{kY10}, {"t.overlay"}}};
  add(r, impl("engine.composite", "standin.composite.reads", "standin.composite", forms,
              [e](std::span<const NodeShape> sh, const PlanContext&) {
                std::vector<UseTemplate> uses{use(SlotRef::input(0, SlotRef::kStep), Access::Read, kC),
                                              use(SlotRef::input(1, SlotRef::kStep), Access::Read, kC),
                                              use(SlotRef::output(), Access::Write, kC, 0, true)};
                if (sh[0].ids) {
                  uses.push_back(use(SlotRef::input(0, e, SlotRef::kAll, Port::Ids), Access::Read, kC));
                  uses.push_back(use(SlotRef::output(Port::Ids), Access::Write, kC, 0, true));
                }
                Fragment f;
                f.passes = {pass("composite", gpu::PassKind::Compute, std::move(uses), Axis::Step)};
                return f;
              }));
}

TEST(IdsRead, ACompositeThatReadsAnUndeclaredElementsIdsIsRefusedByName) {
  World bad(true);
  composite_reading(bad.r, 3);
  const Planned p = plan_of(built(today_3d(*bad.snapshot(), 8, true, false)), bad.preset({}, 8), bad.r);
  EXPECT_FALSE(p.plan);
  EXPECT_NE(p.error.find("implementation 'standin.composite.reads' with ids"), std::string::npos) << p.error;
  EXPECT_NE(p.error.find("reads the ids of element 3 of port 'view3d', which kind 'engine.composite' does not declare"),
            std::string::npos)
      << p.error;
  // The same member reading the first element's ids lowers, and so does the bad one where no ids are asked for.
  World good(true);
  composite_reading(good.r, 0);
  const Planned q = plan_of(built(today_3d(*good.snapshot(), 8, true, false)), good.preset({}, 8), good.r);
  EXPECT_TRUE(q.plan) << q.error;
  const Planned r = plan_of(built(today_3d(*bad.snapshot(), 8, false, false)), bad.preset({}, 8), bad.r);
  EXPECT_TRUE(r.plan) << r.error;
}


// ---- Sizing after the answer ------------------------------------------------------------------------------------
// The instance lays a node's products out and asks for them from the form, the raster and the implementation's optional
// `outputs`; an implementation's `sizes` runs once per work the instance records, after the resolver has answered.

/// Counts the calls of `sizes`, by implementation or fused-form id, of a world built with its options.
struct SizeCounts {
  std::shared_ptr<std::map<std::string, int>> calls = std::make_shared<std::map<std::string, int>>();
  ExecOptions options(ExecOptions o = {}) const {
    o.wrap = [c = calls](const std::string& id, Executable& x) {
      x.sizes = [c, id, inner = x.sizes](const SizeContext& sc) {
        ++(*c)[id];
        return inner ? inner(sc) : Sizes{};
      };
    };
    return o;
  }
  int operator[](const std::string& id) const {
    auto it = calls->find(id);
    return it == calls->end() ? 0 : it->second;
  }
  void reset() const { calls->clear(); }
};

/// A capacity table that counts its lookups, by kind.
class CountingTable final : public CapacityTable {
 public:
  std::optional<std::uint64_t> get(const CapacityId& id) const override {
    ++gets[id.kind];
    return inner.get(id);
  }
  void learn(const CapacityId& id, std::uint64_t demand) override { inner.learn(id, demand); }
  mutable std::map<std::string, int> gets;
  LocalCapacityTable inner;
};

TEST(Sizing, AHitIsNeverSizedAndItsCapacitiesAreNeverLookedUp) {
  // fill -> pool (shared, judged on its capacity "pool") -> blur (the picture) -> encode.
  for (Answer a : {Answer::Read, Answer::Keep, Answer::Publish}) {
    SizeCounts n;
    World w(false, DeviceClass::VulkanCore, n.options());
    const ResolvedPreset pr = w.preset();
    const Graph g = chain(*w.snapshot(), {{"t.pool_shared", seed(1)}, {"t.blur", amount(1)}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), a);
    CountingTable table;
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res, nullptr, &table));
    ASSERT_TRUE(in.instance) << name(a) << ": " << in.error;
    const int want = a == Answer::Read ? 0 : 1;
    EXPECT_EQ(n["t.pool_shared"], want) << name(a);
    EXPECT_EQ(table.gets["t.pool_shared"], want) << name(a);
    EXPECT_EQ(n["t.fill"], want) << name(a);  // under the hit, or produced once
    EXPECT_EQ(n["t.blur"], 1) << name(a);
    EXPECT_EQ(n["t.encode"], 1) << name(a);
  }
}

TEST(Sizing, ANodeWhoseIdsAreDemandedIsSizedOncePerWorkThatWritesIt) {
  // fill -> ids_shared (A) -> blur (the picture) -> encode, with an ids root on A. Kept: A's work writes its ids, sized
  // once. Read: only A's shadow production is, once (and the fill's, which it reads). Published: A's producer and the
  // frame's shadow production, once each.
  for (Answer a : {Answer::Read, Answer::Keep, Answer::Publish}) {
    SizeCounts n;
    World w(false, DeviceClass::VulkanCore, n.options());
    const ResolvedPreset pr = w.preset();
    GraphBuilder b(*w.snapshot());
    const NodeRef f = b.add("t.fill", den1());
    const NodeRef ids = b.add("t.ids_shared", tint(0.3f), {{Input::of(f)}});
    const NodeRef bl = b.add("t.blur", amount(1), {{Input::of(ids)}});
    b.picture(bl);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(bl)}}));
    b.root(RootKind::Ids, ids);
    const Graph g = built(b.build());
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), a);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    ASSERT_TRUE(in.instance) << name(a) << ": " << in.error;
    EXPECT_EQ(n["t.ids_shared"], a == Answer::Publish ? 2 : 1) << name(a);
    EXPECT_EQ(n["t.fill"], a == Answer::Publish ? 2 : 1) << name(a);
  }
}

TEST(Sizing, AHashAskedAgainIsSizedByItsProducerAloneAndAgainOnceEvicted) {
  // fill -> tint (shared) -> blur -> encode, three times against one resolver: the first publishes the tint, the second
  // reads it, the third, after it was evicted, publishes it again.
  SizeCounts n;
  World w(false, DeviceClass::VulkanCore, n.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  std::uint32_t q = 0;
  for (const PlanNode& pn : p.plan->nodes)
    if (pn.shape.kind == "t.tint_shared") q = *pn.main;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  std::string e;

  const Instantiated first = instantiate(ctx);
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_EQ(first.instance->answers[q].answer, Answer::Publish);
  EXPECT_EQ(n["t.tint_shared"], 1);
  Runner run(*w.td);
  ASSERT_FALSE(run.run(*first.instance, ctx, &e).empty()) << e;
  run.release();

  const Instantiated second = instantiate(ctx);
  ASSERT_TRUE(second.instance) << second.error;
  EXPECT_EQ(second.instance->answers[q].answer, Answer::Read);
  EXPECT_EQ(n["t.tint_shared"], 1);  // the second asked and read it: not sized
  EXPECT_EQ(n["t.fill"], 1);

  res.forget(first.instance->answers[q].key);
  const Instantiated third = instantiate(ctx);
  ASSERT_TRUE(third.instance) << third.error;
  EXPECT_EQ(third.instance->answers[q].answer, Answer::Publish);
  EXPECT_EQ(n["t.tint_shared"], 2);
  EXPECT_EQ(n["t.fill"], 2);
  Runner again(*w.td);
  const std::vector<UnitOutcome> out = again.run(*third.instance, ctx, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  again.release();
}

TEST(Sizing, ARetrySizesWhatItProducesAgainFromTheDemand) {
  SizeCounts n;
  World w(false, DeviceClass::VulkanCore, n.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.pool_shared", seed(1)}, {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Publish);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(n["t.pool_shared"], 1);
  const Unit& producer = in.instance->units[0];
  ASSERT_EQ(producer.kind, Unit::Kind::Producer);
  ASSERT_EQ(producer.judged.size(), 1u);
  Runner run(*w.td);
  run.pipelined = true;  // the host's segments are in flight when the producer's is judged
  run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
    if (ui == 0 && seg == 0) run.words(rec, producer.judged[0].readbacks[0], over(1024, 1));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 2u) << e;
  ASSERT_TRUE(out[0][0].verdict.retry);
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  EXPECT_EQ(n["t.pool_shared"], 2);  // produced again: sized again, from the demand
  std::uint32_t v = 0;
  for (std::uint32_t i = 0; i < p.plan->nodes.size(); ++i)
    if (p.plan->nodes[i].shape.kind == "t.pool_shared") v = i;
  const std::int64_t pool = slot_of(rt.instance->units[0], "t.pool_shared#" + std::to_string(v) + ".pool");
  ASSERT_GE(pool, 0);
  EXPECT_EQ(rt.instance->units[0].graph.slots[std::size_t(pool)].bytes, 4u * 1025);
  run.release();
}

TEST(Sizing, ATakenChainIsSizedOnceAsItsFusedFormAndItsLinksNever) {
  SizeCounts n;
  World w(false, DeviceClass::VulkanCore, n.options());
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.2f)}, {"t.offset", amount(0.5f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  const Instance& I = *in.instance;
  ASSERT_FALSE(I.chains.empty());
  std::set<std::uint32_t> linked;
  for (std::uint32_t c : I.chains) {
    const PlanChain& ch = p.plan->chains[c];
    EXPECT_EQ(n[ch.id], 1) << ch.id;
    linked.insert(ch.nodes.begin(), ch.nodes.end());
  }
  for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v) {
    const PlanNode& pn = p.plan->nodes[v];
    EXPECT_EQ(n[pn.members[I.picks[v]]], linked.count(v) ? 0 : 1) << "node " << v << " (" << pn.shape.kind << ")";
  }
}

TEST(Sizing, ANodeThatCannotBeSizedFailsTheFrameOnlyWhereItIsProduced) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint_shared") return std::nullopt;
    Implementation i = impl("t.tint_shared", "t.tint_shared", "", {"t.rgba16", "", {}}, generic);
    i.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.error = "its pool is past every slot";
      return s;
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  for (Answer a : {Answer::Read, Answer::Keep, Answer::Publish}) {
    FixedResolver res(w.td->device(), a);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    if (a == Answer::Read) {
      EXPECT_TRUE(in.instance) << in.error;
      continue;
    }
    EXPECT_FALSE(in.instance) << name(a);
    EXPECT_NE(in.error.find("(t.tint_shared), implementation 't.tint_shared' cannot be sized: its pool is past every slot"),
              std::string::npos)
        << name(a) << ": " << in.error;
  }
}

// The frame loop routes a refusal by its type, never by its text: a node whose `sizes` gives an error, on a work the
// instance records, is Unsizable and names the node.
TEST(Refusals, AnUnsizableWorkIsTypedUnsizableAndNamesItsNode) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint_shared") return std::nullopt;
    Implementation i = impl("t.tint_shared", "t.tint_shared", "", {"t.rgba16", "", {}}, generic);
    i.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.error = "its pool is past every slot";
      return s;
    };
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  std::optional<std::uint32_t> node;
  for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v)
    if (p.plan->nodes[v].shape.kind == "t.tint_shared") node = v;
  ASSERT_TRUE(node);
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_FALSE(in.instance);
  ASSERT_TRUE(in.refusal);
  EXPECT_EQ(in.refusal->kind, Refusal::Kind::Unsizable);
  EXPECT_EQ(in.refusal->node, *node);
  EXPECT_EQ(in.refusal->pass, Refusal::kUnknown);
  // Under a hit the node is never sized: no refusal at all.
  FixedResolver read(w.td->device(), Answer::Read);
  const Instantiated hit = instantiate(w.context(g, p.canonical, *p.plan, pr, read));
  ASSERT_TRUE(hit.instance) << hit.error;
  EXPECT_FALSE(hit.refusal);
}

TEST(Sizing, AHitIsNeverSizedWhereItsImplementationLaysItsOutputsOut) {
  // The tint (shared) declares `outputs`, as the overlay's implementation will: read, its layout is asked for and it is
  // never sized; kept or published, it is sized once.
  for (Answer a : {Answer::Read, Answer::Keep, Answer::Publish}) {
    auto outputs = std::make_shared<int>(0), sizes = std::make_shared<int>(0);
    ExecOptions o;
    o.replace = [&](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.tint_shared") return std::nullopt;
      Implementation i = impl("t.tint_shared", "t.tint_shared", "", {"t.rgba16", "", {}}, generic);
      i.exec.outputs = [outputs](const SizeContext&) {
        ++*outputs;
        return std::vector<std::vector<std::uint64_t>>{{0}};
      };
      i.exec.sizes = [sizes](const SizeContext&) {
        ++*sizes;
        return Sizes{};
      };
      return i;
    };
    World w(false, DeviceClass::VulkanCore, o);
    const ResolvedPreset pr = w.preset();
    const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), a);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    ASSERT_TRUE(in.instance) << name(a) << ": " << in.error;
    EXPECT_EQ(*outputs, 1) << name(a);  // its layout, before the ask
    EXPECT_EQ(*sizes, a == Answer::Read ? 0 : 1) << name(a);
  }
}

TEST(Sizing, AHitsRequestIsLaidOutFromItsOutputsAndLearnedCapacity) {
  // The 3D view's store is a byte component its implementation lays out from its learned capacity: read, the view is
  // asked for with this frame's layout of it, 4000 records of 64 bytes in 4 parts, and is not sized.
  SplitWorld s;
  ASSERT_TRUE(s.p.plan) << s.p.error;
  CountingTable table;
  {
    FixedResolver probe(s.w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, probe));
    ASSERT_TRUE(in.instance) << in.error;
    for (const CapacityId& id : in.instance->capacities)
      if (id.kind == "engine.view3d" && id.role == "store") table.learn(id, 4000);
  }
  FixedResolver res(s.w.td->device(), Answer::Read);
  const Instantiated in = instantiate(s.w.context(s.g, s.p.canonical, *s.p.plan, s.pr, res, nullptr, &table));
  ASSERT_TRUE(in.instance) << in.error;
  const ir::Hash key = in.instance->answers[s.q].key;
  const auto it = std::find_if(res.asked.begin(), res.asked.end(), [&](const ProductRequest& r) { return r.key == key; });
  ASSERT_NE(it, res.asked.end());
  ASSERT_EQ(it->split.size(), 5u);
  EXPECT_EQ(it->split[4], 4u);
  std::uint64_t store = 0;
  for (std::size_t k = 4; k < it->components.size(); ++k) store += it->components[k].bytes;
  EXPECT_EQ(store, 4000u * 64);
  EXPECT_GT(table.gets["engine.view3d"], 0);  // its layout reads the capacity
}


// ---- What CPU work is handed of its outputs ---------------------------------------------------------------------
// Sizes::output_bytes: the bytes the instance laid out for a work's products, after learned capacities and demands. A
// view whose stream data embeds its store's capacity (as Tier 1's report does) is run again when only that grew.

/// The stand-ins with CPU work on the 3D view (its uniforms, a Stream slot, take its store's laid-out size) and on the
/// composite (its uniforms, unchanged by any capacity): each call recorded with what it was handed.
struct ViewCpu {
  struct Call {
    std::string implementation;
    std::uint32_t step = 0;  // the view's step selector (the composite: none)
    std::vector<std::vector<std::uint64_t>> output_bytes;
  };
  static constexpr std::uint32_t kNoStep = ~0u;
  std::shared_ptr<std::vector<Call>> calls = std::make_shared<std::vector<Call>>();
  ExecOptions options() const {
    ExecOptions o;
    o.wrap = [calls = calls](const std::string& id, Executable& x) {
      if (id != "standin.abuf" && id != "standin.composite") return;
      x.plan = [inner = x.plan](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = inner(s, c);
        f.cpu = true;
        return f;
      };
      x.cpu = [calls, id](const CpuContext& c) {
        const bool view = id == "standin.abuf";
        calls->push_back({id, view ? c.nodes.front()->params[2].u : kNoStep, c.sizes.output_bytes});
        if (c.stream.empty() || c.stream[0].size() < sizeof(std::uint64_t)) return;
        const std::uint64_t store = view && !c.sizes.output_bytes.empty() && c.sizes.output_bytes[0].size() > 4
                                        ? c.sizes.output_bytes[0][4]
                                        : 0;
        std::memcpy(c.stream[0].data(), &store, sizeof store);
      };
    };
    return o;
  }
  std::vector<Call> of(const std::string& implementation, std::size_t from = 0) const {
    std::vector<Call> out;
    for (std::size_t k = from; k < calls->size(); ++k)
      if ((*calls)[k].implementation == implementation) out.push_back((*calls)[k]);
    return out;
  }
};

/// The bytes of a unit's slots for a view's store (its parts summed), by the view's canonical node; the shadow's apart.
std::uint64_t store_bytes(const Unit& u, std::uint32_t view) {
  const std::string label = "engine.view3d#" + std::to_string(view) + ".y10.v1.store";
  std::uint64_t total = 0;
  for (std::size_t s = 0; s < u.labels.slots.size(); ++s)
    if (u.labels.slots[s].find(label) != std::string::npos) total += u.graph.slots[s].bytes;
  return total;
}

/// The views of a unit's works (not shadow productions), by step: their work index.
std::map<std::uint32_t, std::uint32_t> view_works(const Instance& I, const Unit& u) {
  std::map<std::uint32_t, std::uint32_t> out;
  for (std::uint32_t w : u.works)
    if (I.works[w].implementation == "standin.abuf" && !I.works[w].shadow) out[I.works[w].nodes.front()->params[2].u] = w;
  return out;
}

/// A world of `steps` views over the stand-ins with ViewCpu's CPU work, its plan, and the frame's instance under Keep.
struct ViewWorld {
  ViewCpu cpu;
  World w;
  ResolvedPreset pr;
  Graph g;
  Planned p;
  std::unique_ptr<FixedResolver> res;
  ViewWorld(std::uint32_t steps, std::uint32_t extent = 64, std::vector<std::pair<std::string, std::uint64_t>> tuning = {})
      : w(true, DeviceClass::VulkanCore, cpu.options()) {
    w.width = w.height = extent;
    pr = w.preset(tuning, steps);
    g = views(*w.snapshot(), steps, {}, {}, false);
    p = plan_of(g, pr, w.r);
    res = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
  }
  InstanceContext context(CapacityTable* t = nullptr) const { return w.context(g, p.canonical, *p.plan, pr, *res, nullptr, t); }
  /// The judged segment of the view of step `k` in unit `u`, or null.
  const JudgedSegment* judged(const Instance& I, const Unit& u, std::uint32_t k) const {
    for (const JudgedSegment& j : u.judged)
      if (I.works[j.work].implementation == "standin.abuf" && I.works[j.work].nodes.front()->params[2].u == k) return &j;
    return nullptr;
  }
};

TEST(OutputBytes, CpuWorkIsHandedTheBytesLaidOutAfterALearnedCapacity) {
  // 160x160 under a 64 KiB slot limit with a learned store of 4000 records: the store is laid out in 4 parts, and the
  // view's CPU work is handed their sum.
  ViewWorld v(1, 160, {{"slot_bytes_limit", 65536}});
  ASSERT_TRUE(v.p.plan) << v.p.error;
  LocalCapacityTable table;
  table.learn({"engine.view3d", "standin.abuf", "store", v.pr.key}, 4000);
  const InstanceContext ctx = v.context(&table);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const std::map<std::uint32_t, std::uint32_t> views = view_works(*in.instance, u);
  ASSERT_EQ(views.size(), 1u);
  const Work& view = in.instance->works[views.at(0)];
  EXPECT_EQ(store_bytes(u, view.node), 4000u * 64);
  Runner run(*v.w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const std::vector<ViewCpu::Call> calls = v.cpu.of("standin.abuf");
  ASSERT_EQ(calls.size(), 1u);
  const std::vector<std::vector<std::uint64_t>> want{{0, 0, 0, 0, 4000u * 64}, {}};
  EXPECT_EQ(calls[0].output_bytes, want);
  EXPECT_EQ(view.sizes.output_bytes, want);  // what record is handed too
  const std::vector<ViewCpu::Call> composite = v.cpu.of("standin.composite");
  ASSERT_EQ(composite.size(), 1u);
  EXPECT_EQ(composite[0].output_bytes, (std::vector<std::vector<std::uint64_t>>{{0}, {}}));  // a texture
  run.release();
}

TEST(OutputBytes, ARetryThatGrowsOnlyAnOutputCapacityMakesTheCpuCallWithTheDemand) {
  ViewWorld v(1);
  ASSERT_TRUE(v.p.plan) << v.p.error;
  const InstanceContext ctx = v.context();
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const JudgedSegment* j = v.judged(*in.instance, u, 0);
  ASSERT_TRUE(j) << in.instance->print();
  Runner run(*v.w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == j->segment) run.words(rec, j->readbacks[1], over(1024, 500));  // the store's pool alone
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(v.cpu.of("standin.abuf").size(), 1u);
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  const Unit& r = rt.instance->units[0];
  ASSERT_EQ(r.continues, std::optional<std::uint32_t>(0));
  const std::map<std::uint32_t, std::uint32_t> before = view_works(*in.instance, u), after = view_works(*rt.instance, r);
  ASSERT_EQ(after.size(), 1u);
  const Work &was = in.instance->works[before.at(0)], &now = rt.instance->works[after.at(0)];
  EXPECT_EQ(now.sizes.slots, was.sizes.slots);  // only the output grew
  EXPECT_EQ(store_bytes(r, now.node), 1524u * 64);

  const std::size_t first = v.cpu.calls->size();
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  const std::vector<ViewCpu::Call> calls = v.cpu.of("standin.abuf", first);
  ASSERT_EQ(calls.size(), 1u);  // written again: its stream embeds the store's size
  ASSERT_EQ(calls[0].output_bytes.size(), 2u);
  EXPECT_EQ(calls[0].output_bytes[0][4], 1524u * 64);
  run.release();
}

TEST(OutputBytes, ARetryThatChangesNothingStillSkipsTheCpuCall) {
  // The view's segment fails (no demand): the retry makes the view and the composite again, handed all the same, so
  // neither CPU call is made again.
  ViewWorld v(1);
  ASSERT_TRUE(v.p.plan) << v.p.error;
  const InstanceContext ctx = v.context();
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const JudgedSegment* j = v.judged(*in.instance, u, 0);
  ASSERT_TRUE(j);
  Runner run(*v.w.td);
  run.fail = [&](std::uint32_t, std::uint32_t seg) { return seg == j->segment; };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const std::size_t first = v.cpu.calls->size();
  ASSERT_EQ(first, 2u);
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(view_works(*rt.instance, rt.instance->units[0]).size(), 1u);  // made again
  run.fail = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(v.cpu.calls->size(), first);
  run.release();
}

TEST(OutputBytes, OnlyAnOutputCapacityGrownRewritesEachViewMadeAgainAndSkipsTheUnchangedComposite) {
  // Three steps; the store's pool of step 1's view overflows (its node pool fits). The retry makes again the views from
  // that step on, each sized as before but for its store, and the composite, unchanged: each view made again is
  // handed, and uploads, its grown store, which is what its unit lays out; the composite's call is skipped.
  ViewWorld v(3);
  ASSERT_TRUE(v.p.plan) << v.p.error;
  const InstanceContext ctx = v.context();
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  const JudgedSegment* j = v.judged(*in.instance, u, 1);
  ASSERT_TRUE(j) << in.instance->print();
  Runner run(*v.w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == j->segment) run.words(rec, j->readbacks[1], over(1024, 500));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(v.cpu.of("standin.abuf").size(), 3u);
  ASSERT_EQ(v.cpu.of("standin.composite").size(), 1u);
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  const Unit& r = rt.instance->units[0];
  const std::map<std::uint32_t, std::uint32_t> before = view_works(*in.instance, u), after = view_works(*rt.instance, r);
  ASSERT_TRUE(after.count(1)) << rt.instance->print();
  ASSERT_GE(after.size(), 2u) << rt.instance->print();  // a view that did not overflow is made again too
  bool composite_again = false;
  for (std::uint32_t w : r.works) composite_again |= rt.instance->works[w].implementation == "standin.composite";
  ASSERT_TRUE(composite_again) << rt.instance->print();
  for (const auto& [k, w] : after) {
    EXPECT_EQ(rt.instance->works[w].sizes.slots, in.instance->works[before.at(k)].sizes.slots) << "step " << k;
    EXPECT_EQ(store_bytes(r, rt.instance->works[w].node), 1524u * 64) << "step " << k;
  }

  const std::size_t first = v.cpu.calls->size();
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  std::set<std::uint32_t> rewritten;
  for (const ViewCpu::Call& c : v.cpu.of("standin.abuf", first)) {
    rewritten.insert(c.step);
    ASSERT_EQ(c.output_bytes.size(), 2u);
    EXPECT_EQ(c.output_bytes[0][4], store_bytes(r, rt.instance->works[after.at(c.step)].node)) << "step " << c.step;
  }
  std::set<std::uint32_t> made;
  for (const auto& [k, w] : after) made.insert(k);
  EXPECT_EQ(rewritten, made);
  EXPECT_TRUE(v.cpu.of("standin.composite", first).empty());  // unchanged: skipped
  run.release();
}


TEST(OutputBytes, AFusedFormIsHandedEachLinksIdsAndRunsAgainWhenOnlyAnEarlierLinksGrew) {
  // fill -> ids_shared (A) -> ids_offset (B) -> blur -> encode, A and B fused by t.fuse.ids_shared_offset, which writes
  // ids, with an ids root on A alone. A's ids hold a byte component ("hits", laid out from A's capacity), which only
  // the per-link sizes show: the chain's own (B's) are the same at any size of A's. The chain's CPU work uploads it.
  using Bytes = std::vector<std::vector<std::uint64_t>>;
  struct Call {
    Bytes output_bytes;
    std::vector<Bytes> links;
  };
  auto calls = std::make_shared<std::vector<Call>>();
  ExecOptions o;
  o.fused_ids = true;
  o.ids_bytes = true;
  o.wrap = [calls](const std::string& id, Executable& x) {
    if (id != "t.fuse.ids_shared_offset") return;
    x.plan = [inner = x.plan](std::span<const NodeShape> s, const PlanContext& c) {
      Fragment f = inner(s, c);
      f.slots.push_back(bytes("uniforms", gpu::Memory::Stream));
      f.passes[0].uses.push_back(use(SlotRef::own(std::uint32_t(f.slots.size() - 1)), gpu::Access::Read, kC));
      f.cpu = true;
      return f;
    };
    x.cpu = [calls](const CpuContext& c) {
      calls->push_back({c.sizes.output_bytes, c.sizes.link_output_bytes});
      const std::uint64_t hits = c.sizes.link_output_bytes.empty() ? 0 : c.sizes.link_output_bytes[0][1].back();
      for (std::span<std::byte> r : c.stream)
        if (r.size() >= sizeof hits) std::memcpy(r.data(), &hits, sizeof hits);
    };
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef a = b.add("t.ids_shared", tint(0.3f), {{Input::of(f)}});
  const NodeRef off = b.add("t.ids_offset", amount(0.5f), {{Input::of(a)}});
  const NodeRef bl = b.add("t.blur", amount(1), {{Input::of(off)}});
  b.picture(bl);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(bl)}}));
  b.root(RootKind::Ids, a);
  const Graph g = built(b.build());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  std::uint32_t va = 0;
  for (std::uint32_t i = 0; i < p.plan->nodes.size(); ++i)
    if (p.plan->nodes[i].shape.kind == "t.ids_shared") va = i;
  ASSERT_TRUE(p.plan->nodes[va].shape.ids);
  LocalCapacityTable table;
  const CapacityId hits{"t.ids_shared", "t.ids_shared", "hits", pr.key};
  table.learn(hits, 1000);
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res, nullptr, &table);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Instance& I = *in.instance;
  ASSERT_EQ(I.chains.size(), 1u) << I.print();
  ASSERT_EQ(p.plan->chains[I.chains[0]].id, "t.fuse.ids_shared_offset");
  const std::string a_hits = "t.ids_shared#" + std::to_string(va) + ".t.ids.hits.hits";
  const auto laid_out = [&](const Unit& u) {
    std::uint64_t total = 0;
    for (std::size_t sl = 0; sl < u.labels.slots.size(); ++sl)
      if (u.labels.slots[sl].find(a_hits) != std::string::npos) total += u.graph.slots[sl].bytes;
    return total;
  };
  EXPECT_EQ(laid_out(I.units[0]), 4000u) << I.print();

  Runner run(*w.td);
  run.fail = [](std::uint32_t, std::uint32_t seg) { return seg == 0; };  // a retry, from the start
  std::string e;
  std::vector<UnitOutcome> out = run.run(I, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(calls->size(), 1u);
  const Bytes b_link{{0}, {}};  // the chain's own, the last link's: its texture, no ids
  EXPECT_EQ((*calls)[0].output_bytes, b_link);
  // A's main product, inside the chain, is not written (empty); its ids are.
  EXPECT_EQ((*calls)[0].links, (std::vector<Bytes>{{{}, {0, 4000}}, b_link}));

  // A retry that changes nothing skips the chain's CPU call.
  const Instantiated same = retry(I, out, ctx);
  ASSERT_TRUE(same.instance) << same.error;
  ASSERT_EQ(same.instance->chains.size(), 1u);
  out = run.run(*same.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  EXPECT_EQ(calls->size(), 1u);

  // A's capacity learned larger meanwhile: the next retry lays A's ids out larger, and the chain's call is made again.
  table.learn(hits, 2000);
  const Instantiated grown = retry(*same.instance, out, ctx);
  ASSERT_TRUE(grown.instance) << grown.error;
  ASSERT_EQ(grown.instance->chains.size(), 1u);
  EXPECT_EQ(laid_out(grown.instance->units[0]), 8000u);
  run.fail = nullptr;
  out = run.run(*grown.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  EXPECT_EQ(all_completed(out), "");
  ASSERT_EQ(calls->size(), 2u);
  EXPECT_EQ((*calls)[1].output_bytes, b_link);
  EXPECT_EQ((*calls)[1].links, (std::vector<Bytes>{{{}, {0, 8000}}, b_link}));
  run.release();
}


// ---- A CPU model of a unit's passes (after the recycle row's, in recycle_test.cpp) --------------------------------
//
// The trace device runs no kernel, so bytes are computed here: every pass of a unit, in the unit's order, over its
// slots. Each slot starts a run filled with poison that differs per run and per slot; a Stream slot holds what the CPU
// writes there (a function of its key alone); a carried slot holds what the frame kept from the previous run, and a
// carried slot the frame does not hold fails. A pass computes, per pixel of what it covers, each word it writes from
// its node, template, repetition and the words it reads at that pixel, so a word read that no pass of the right run
// wrote changes the result. An ids product's words reach only ids writes, as a pass's colour does not depend on whether
// it also writes ids. Byte slots are read one word per pixel whatever their size, so a pool grown by a retry's demand
// reads as the first fit's. After a run the frame holds what a retry may carry: the kept slots, and of a run its
// overflow cut off only those last written before the cutoff (retry's rule; a slot carried in and not written here
// stays). A carried slot the frame does not hold is recorded in `misses`.
using ModelWords = std::vector<std::uint32_t>;

std::uint32_t model_mix(std::uint32_t h, std::uint32_t v) {
  h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2);
  h *= 0x85EBCA6Bu;
  return h ^ (h >> 13);
}

struct PassModel {
  const Plan* plan = nullptr;
  std::map<std::uint64_t, ModelWords> frame;  // by slot key: what a retry of the last run may carry
  /// By slot key: each Readback root a run completed, as its owner holds it in its segment's hook (it is not kept).
  std::map<std::uint64_t, ModelWords> held;
  /// By (product, component, part): each piece a run without a cutoff wrote for the store.
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, ModelWords> stored;
  std::uint32_t runs = 0;
  std::vector<std::string> misses;  // the labels of carried slots the frame did not hold

  static std::uint32_t per_pixel(const gpu::SlotDecl& d, std::uint64_t px) {
    if (d.kind == gpu::SlotKind::Texture)
      return std::uint32_t(gpu::textureBytes(d.texture) / (std::uint64_t(d.texture.width) * d.texture.height) / 4);
    return d.bytes >= 4 * px ? 1 : 0;
  }

  /// Runs unit `ui` of `in`: every pass, or with a `cutoff` (the segment its overflow cut it at) the passes through
  /// that segment, as the device ran them before the verdict.
  void execute(const Instance& in, std::uint32_t ui, std::optional<std::uint32_t> cutoff = std::nullopt) {
    const std::uint32_t upto = cutoff ? *cutoff + 1 : ~0u;
    const Unit& u = in.units[ui];
    const gpu::PassGraph& g = u.graph;
    ++runs;
    std::vector<ModelWords> mem(g.slots.size());
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
      const gpu::SlotDecl& d = g.slots[s];
      const std::uint64_t words = d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) / 4 : (d.bytes + 3) / 4;
      if (d.carried) {
        auto it = frame.find(d.key);
        if (it == frame.end()) misses.push_back(u.labels.slots[s]);
        if (it != frame.end()) {
          mem[s] = it->second;
          mem[s].resize(words, 0xC0FFEEu);
          continue;
        }
      }
      mem[s].resize(words);
      const bool cpu = d.kind == gpu::SlotKind::Bytes && d.memory == gpu::Memory::Stream;
      const std::uint32_t seed = cpu ? model_mix(0x57EAu, std::uint32_t(d.key)) : model_mix(model_mix(0xBAD0u, runs), s);
      for (std::uint64_t i = 0; i < words; ++i) mem[s][i] = model_mix(seed, std::uint32_t(i));
    }
    std::uint32_t last_pass = std::uint32_t(g.passes.size());
    if (upto < g.segments.size()) last_pass = g.lists[g.segments[upto].firstList].firstPass;
    for (std::uint32_t pi = 0; pi < last_pass; ++pi) {
      const PassSite& site = u.passes[pi];
      if (site.kind != PassSite::Kind::Work) continue;
      const gpu::PassDecl& pd = g.passes[pi];
      const Work& work = in.works[site.work];
      const PassTemplate& tmpl = work.fragment->passes[site.tmpl];
      const std::uint64_t width = work.width, px = width * work.height;
      std::uint64_t p0 = 0, p1 = px;
      if (site.run >= 0) p0 = std::uint64_t(site.region.y) * width, p1 = std::uint64_t(site.region.y + site.region.height) * width;
      struct Slot {
        std::uint32_t slot, per;
        bool reads, writes;
        std::uint32_t use;
        bool ids;
      };
      std::vector<Slot> slots;
      for (std::uint32_t t = 0; t < tmpl.uses.size(); ++t) {
        const UseTemplate& ut = tmpl.uses[t];
        const gpu::Access acc = ut.accumulate ? (site.repetition ? gpu::Access::ReadWrite : gpu::Access::Write) : ut.access;
        for (std::uint32_t k : site.uses[t]) {
          const std::uint32_t s = g.uses[pd.firstUse + k].slot;
          const bool ids = u.slots[s].role == SlotSite::Role::Product && plan->products[u.slots[s].index].port == Port::Ids;
          slots.push_back({s, per_pixel(g.slots[s], px), acc != gpu::Access::Write, acc != gpu::Access::Read, t, ids});
        }
      }
      for (std::uint64_t p = p0; p < p1; ++p) {
        std::uint32_t h = model_mix(model_mix(model_mix(0x5EEDu, work.node), site.tmpl), site.repetition), hi = h;
        for (const Slot& x : slots)
          if (x.reads)
            for (std::uint32_t w = 0; w < x.per; ++w) {
              const std::uint32_t v = mem[x.slot][p * x.per + w];
              if (!x.ids) h = model_mix(h, v);
              hi = model_mix(hi, v);
            }
        for (const Slot& x : slots)
          if (x.writes)
            for (std::uint32_t w = 0; w < x.per; ++w)
              mem[x.slot][p * x.per + w] = model_mix(model_mix(x.ids ? hi : h, x.use), w);
      }
    }
    frame.clear();
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
      const SlotSite& site = u.slots[s];
      const bool before = !cutoff || site.last_segment < std::int32_t(*cutoff);
      if (site.role == SlotSite::Role::Product && !site.shadow && plan->products[site.index].root &&
          g.slots[s].memory == gpu::Memory::Readback && !g.slots[s].kept && site.last_segment >= 0 && before)
        held[g.slots[s].key] = mem[s];
      if (site.role == SlotSite::Role::Product && !cutoff && std::ranges::find(u.products, site.index) != u.products.end() &&
          g.slots[s].own == gpu::Ownership::SharedDerived)
        stored[{site.index, site.component, site.part}] = mem[s];
      if (g.slots[s].kept && before) frame[g.slots[s].key] = std::move(mem[s]);
    }
  }
};

// ---- Carry through successive retries ------------------------------------------------------------------------------

/// Today's 3D frame over the stand-ins at eight steps, its fold (engine.composite) reading four of each view's five
/// pieces (all but its depth), as the real fold does; with `ids`, an ids root on the composite, written by the fold's
/// first step from the first step's view's ids and the overlay's (the opening pick). Each attempt runs on the trace
/// device, the test writing a judged view's readbacks as an overflow where it is asked to.
struct Successive {
  static constexpr std::uint32_t kSteps = 8;
  static constexpr std::uint32_t kDepth = 3;  // the component of y10.v1 the fold does not read
  /// An overflow at the view of `step`: its node pool (`store` false) or its store.
  struct Over {
    std::uint32_t step;
    bool store = false;
  };
  struct Attempt {
    std::uint32_t views = 0, shadows = 0;  // view works in the unit, and of them the shadow productions
    std::optional<std::uint32_t> cutoff;   // the segment its overflow cut it at (none: the last attempt)
    std::string print;
  };

  static ExecOptions options() {
    ExecOptions o;
    o.wrap = [](const std::string& id, Executable& x) {
      if (id != "standin.composite") return;
      x.sizes = [](const SizeContext& c) {  // the accumulator: four words per pixel (the CPU model folds through it)
        Sizes z;
        z.slots = {16, std::uint64_t(c.width) * c.height * 16};
        return z;
      };
      // As the real fold's (render/regions, composite.cpp): one pass per step into its own accumulator, the picture
      // written by the last; the first also writes the ids from the first step's elements (the opening pick).
      x.plan = [](std::span<const NodeShape> s, const PlanContext&) {
        constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write, RW = gpu::Access::ReadWrite;
        const NodeShape& n = s[0];
        const std::uint32_t steps = std::uint32_t(n.inputs[0].size());
        Fragment f;
        f.slots = {bytes("uniforms", gpu::Memory::Stream), bytes("runs")};
        for (std::uint32_t k = 0; k < steps; ++k) {
          const bool last = k + 1 == steps;
          std::vector<UseTemplate> uses{use(SlotRef::own(0), R, kC)};
          for (std::uint32_t c = 0; c < 5; ++c)
            if (c != kDepth) uses.push_back(use(SlotRef::input(0, std::int32_t(k), c), R, kC));
          uses.push_back(use(SlotRef::input(1, n.inputs[1].size() == 1 ? 0 : std::int32_t(k)), R, kC));
          uses.push_back(use(SlotRef::own(1), !k ? W : last ? R : RW, kC));
          if (last) uses.push_back(use(SlotRef::output(), W, kC));
          if (!k && n.ids) {
            uses.push_back(use(SlotRef::input(0, 0, SlotRef::kAll, Port::Ids), R, kC));
            uses.push_back(use(SlotRef::input(1, 0, SlotRef::kAll, Port::Ids), R, kC));
            uses.push_back(use(SlotRef::output(Port::Ids), W, kC));
          }
          f.passes.push_back(pass("compose." + std::to_string(k), gpu::PassKind::Compute, std::move(uses)));
        }
        return f;
      };
    };
    return o;
  }

  World w{true, DeviceClass::VulkanCore, options()};
  ResolvedPreset pr;
  Graph g;
  Planned p;
  FixedResolver res{w.td->device(), Answer::Keep};
  InstanceContext ctx;
  Runner run{*w.td};
  std::deque<Instantiated> made;  // every attempt's instance, kept while the runner's recordings name them
  std::vector<Attempt> attempts;
  /// Per piece attempt `from` kept of a product asked to be followed (go): its slot's declaration there.
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, gpu::SlotDecl> kept_first;
  std::string error;
  std::function<void(std::size_t)> next;  // before attempt a's retry

  explicit Successive(bool ids) {
    pr = w.preset({}, kSteps);
    g = views(*w.snapshot(), kSteps, {}, {}, ids);
    p = plan_of(g, pr, w.r);
    if (p.plan) ctx = w.context(g, p.canonical, *p.plan, pr, res);
  }
  ~Successive() { run.release(); }

  std::string kind(const Instance&, const Work& x) const { return p.plan->nodes[x.node].shape.kind; }
  std::uint32_t step(const Work& x) const { return x.nodes.front()->params[2].u; }
  /// The view node of a step.
  std::uint32_t view(std::uint32_t s) const {
    for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v)
      if (p.plan->nodes[v].shape.kind == "engine.view3d" && g.nodes()[p.canonical.graph_node[v]].params[2].u == s) return v;
    ADD_FAILURE() << "no view at step " << s;
    return 0;
  }
  /// The node of a kind (one such node).
  std::uint32_t node(const std::string& k) const {
    for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v)
      if (p.plan->nodes[v].shape.kind == k) return v;
    ADD_FAILURE() << "no " << k;
    return 0;
  }
  /// A unit's slots of a product's pieces (not a shadow's), by (component, part).
  static std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> pieces(const Unit& u, std::uint32_t q) {
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> out;
    for (std::uint32_t s = 0; s < u.slots.size(); ++s)
      if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.slots[s].index == q)
        out[{u.slots[s].component, u.slots[s].part}] = s;
    return out;
  }
  /// A unit's print line of the slot labelled `label` exactly, or "".
  static std::string line_of(const std::string& print, const std::string& label) {
    std::size_t at = 0;
    while ((at = print.find(" " + label + " ", at)) != std::string::npos) {
      const std::size_t b = print.rfind('\n', at) + 1, e = print.find('\n', at);
      const std::string l = print.substr(b, e - b);
      if (l.rfind("  slot ", 0) == 0) return l;
      at = e;
    }
    return {};
  }

  /// Runs the first attempt and a retry after each overflow of `overs` in turn, recording each attempt's views, and of
  /// attempt `from` (0: the first) the pieces of `mark`'s products it kept.
  void go(const std::vector<Over>& overs, const std::vector<std::uint32_t>& mark, std::size_t from = 0) {
    ASSERT_TRUE(p.plan) << p.error;
    made.push_back(instantiate(ctx));
    for (std::size_t a = 0;; ++a) {
      SCOPED_TRACE("attempt " + std::to_string(a + 1));
      const Instantiated& cur = made.back();
      ASSERT_TRUE(cur.instance) << cur.error;
      const Instance& in = *cur.instance;
      ASSERT_EQ(in.units.size(), 1u) << in.print();
      const Unit& u = in.units[0];
      Attempt at;
      at.print = in.print();
      for (std::uint32_t x : u.works)
        if (kind(in, in.works[x]) == "engine.view3d") {
          ++at.views;
          at.shadows += in.works[x].shadow;
        }
      attempts.push_back(at);
      const JudgedSegment* hit = nullptr;
      if (a < overs.size()) {
        for (const JudgedSegment& j : u.judged)
          if (kind(in, in.works[j.work]) == "engine.view3d" && step(in.works[j.work]) == overs[a].step) hit = &j;
        ASSERT_TRUE(hit) << "no judged view at step " << overs[a].step << "\n" << at.print;
      }
      run.before = [&, hit, store = a < overs.size() && overs[a].store](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
        if (hit && seg == hit->segment) run.words(rec, hit->readbacks[store ? 1 : 0], over(1024, 4096));
      };
      std::vector<UnitOutcome> out = run.run(in, ctx, &error);
      ASSERT_EQ(out.size(), 1u) << error;
      if (a == from)
        for (std::uint32_t q : mark)
          for (const auto& [piece, sl] : pieces(u, q))
            if (u.graph.slots[sl].kept) kept_first[{q, piece.first, piece.second}] = u.graph.slots[sl];
      if (a == overs.size()) {
        EXPECT_EQ(all_completed(out), "");
        return;
      }
      ASSERT_TRUE(cutoff(out[0])) << "attempt " << a + 1 << " fit";
      ASSERT_EQ(*cutoff(out[0]), hit->segment);
      attempts.back().cutoff = hit->segment;
      if (next) next(a);
      made.push_back(retry(in, out, ctx));
    }
  }

  /// Whether attempt `a`'s unit has a slot of product `q` (not a shadow's), and whether every such slot is carried.
  bool slotted(std::size_t a, std::uint32_t q) const { return !pieces(made[a].instance->units[0], q).empty(); }
  bool carried_whole(std::size_t a, std::uint32_t q) const {
    const Unit& u = made[a].instance->units[0];
    const auto in = pieces(u, q);
    if (in.empty()) return false;
    for (const auto& [piece, sl] : in)
      if (!u.graph.slots[sl].carried) return false;
    return true;
  }
  /// Byte equality at zero tolerance on the CPU model: the first fit run whole against the attempts run in turn on
  /// one frame (each through its overflowed segment, carrying on what it wrote before it), compared on every root
  /// product's pieces (the output's, and the composite's ids when they are a root). The last attempt must hold the
  /// first fit's root pieces exactly (no root dropped or added), and no attempt may carry a slot the frame did not
  /// hold. What differs, or "".
  std::string root_bytes_finding() const {
    const Plan& P = *p.plan;
    PassModel fit, replay;
    fit.plan = replay.plan = &P;
    fit.execute(*made[0].instance, 0);
    for (std::size_t a = 0; a < attempts.size(); ++a) replay.execute(*made[a].instance, 0, attempts[a].cutoff);
    std::string out;
    for (const std::string& l : replay.misses) out += "carried slot " + l + ", which the frame does not hold; ";
    // Root pieces by (product, component, part): their frame keys and labels.
    using Piece = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
    const auto roots = [&](const Unit& u) {
      std::map<Piece, std::pair<std::uint64_t, std::string>> r;
      for (std::uint32_t sl = 0; sl < u.slots.size(); ++sl) {
        const SlotSite& site = u.slots[sl];
        if (site.role != SlotSite::Role::Product || site.shadow || !P.products[site.index].root) continue;
        if (u.graph.slots[sl].own != gpu::Ownership::FrameLocal) continue;
        r[{site.index, site.component, site.part}] = {u.graph.slots[sl].key, u.labels.slots[sl]};
      }
      return r;
    };
    const auto first = roots(made[0].instance->units[0]), last = roots(made.back().instance->units[0]);
    if (first.empty()) out += "the first fit holds no root piece; ";
    for (const auto& [piece, kl] : first)
      if (!last.count(piece)) out += "root piece " + kl.second + " is not in the last attempt; ";
    for (const auto& [piece, kl] : last)
      if (!first.count(piece)) out += "root piece " + kl.second + " is not in the first fit; ";
    for (const auto& [piece, kl] : first) {
      const auto it = last.find(piece);
      if (it == last.end()) continue;
      // A root is read where the frame holds it (kept) or where its owner held it (a Readback root, in its hook).
      const auto find = [](const PassModel& m, std::uint64_t key) -> const ModelWords* {
        if (const auto k = m.frame.find(key); k != m.frame.end()) return &k->second;
        if (const auto k = m.held.find(key); k != m.held.end()) return &k->second;
        return nullptr;
      };
      const ModelWords* xw = find(fit, kl.first);
      const ModelWords* yw = find(replay, it->second.first);
      if (!xw || !yw) {
        out += "root piece " + kl.second + " is not held after the " + (!xw ? "first fit; " : "last attempt; ");
        continue;
      }
      if ((*xw).size() != (*yw).size()) {
        out += "root piece " + kl.second + " holds " + std::to_string((*yw).size()) + " words, not " +
               std::to_string((*xw).size()) + "; ";
        continue;
      }
      std::size_t differ = 0;
      for (std::size_t i = 0; i < (*xw).size(); ++i) differ += (*xw)[i] != (*yw)[i];
      if (differ)
        out += "root piece " + kl.second + ": " + std::to_string(differ) + " of " + std::to_string((*xw).size()) +
               " words differ from the first fit's; ";
    }
    return out;
  }
  void same_root_bytes() const { EXPECT_EQ(root_bytes_finding(), ""); }

  std::vector<std::uint32_t> views_per_attempt() const {
    std::vector<std::uint32_t> out;
    for (const Attempt& a : attempts) out.push_back(a.views);
    return out;
  }
  /// The pieces of `q` attempt `from` kept (the first fit, unless go was told otherwise), as the last attempt holds them. The trace device computes nothing and
  /// maps no Scratch or texture memory, so what is compared is what makes the bytes the first fit's: each piece is in
  /// the last attempt carried, at the first attempt's frame key and declaration (kind, size, extent), and no pass of the
  /// last attempt writes it.
  void same_bytes(std::uint32_t q) {
    const Unit& u = made.back().instance->units[0];
    const auto in = pieces(u, q);
    std::size_t n = 0;
    for (const auto& [piece, first] : kept_first) {
      if (std::get<0>(piece) != q) continue;
      ++n;
      auto it = in.find({std::get<1>(piece), std::get<2>(piece)});
      ASSERT_NE(it, in.end()) << "product " << q << "'s piece " << std::get<1>(piece) << "." << std::get<2>(piece)
                              << " is not in the last attempt";
      const gpu::SlotDecl& d = u.graph.slots[it->second];
      const std::string& label = u.labels.slots[it->second];
      EXPECT_TRUE(d.carried) << label;
      EXPECT_EQ(d.key, first.key) << label;
      EXPECT_EQ(d.kind, first.kind) << label;
      EXPECT_EQ(d.bytes, first.bytes) << label;
      EXPECT_TRUE(d.texture == first.texture) << label;
      for (const gpu::PassDecl& pd : u.graph.passes)
        for (std::uint32_t k = 0; k < pd.useCount; ++k) {
          const gpu::UseDecl& use = u.graph.uses[pd.firstUse + k];
          EXPECT_FALSE(use.slot == it->second && use.access != gpu::Access::Read) << label << " is written again";
        }
    }
    EXPECT_GT(n, 0u) << "product " << q << " was not kept by the attempt followed";
  }
};

// A product named alone (InstanceContext::only) over a chain of three judged inputs, the first and the third stored and the
// second the frame's own: all are made in one unit with one verdict, so where a stage overflows, the later ones, made from
// what it left, say nothing of their own demands. Each attempt learns one more, and the one that completes stores the bytes
// that the frame's own instance stores.
TEST(Successive, APackOverAChainLearnsOneDemandPerAttemptAndEndsWithTheFramesBytes) {
  constexpr std::array<std::uint32_t, 3> kDemand = {700, 900, 1100};  // of 256
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    SCOPED_TRACE(gpu::className(cls));
    World w(false, cls);
    const Graph g = chain(*w.snapshot(), {{"t.pool_shared", seed(1)}, {"t.pool", seed(2)}, {"t.pool_shared", seed(3)},
                                          {"t.tint_shared", tint(0.3f)}, {"t.tint", tint(0.6f)}});
    const ResolvedPreset pr = w.preset();
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    std::array<std::uint32_t, 3> stage{};
    std::uint32_t named = ~0u;
    for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v) {
      const std::string& kind = p.plan->nodes[v].shape.kind;
      if (kind.starts_with("t.pool")) stage[g.nodes()[p.canonical.graph_node[v]].params[0].u - 1] = v;
      if (kind == "t.tint_shared") named = *p.plan->nodes[v].main;
    }
    const std::uint32_t first = *p.plan->nodes[stage[0]].main, third = *p.plan->nodes[stage[2]].main;

    // Runs an instance and its retries, each stage's counter as a GPU would leave it: its demand where every stage before
    // it fit, and nothing where it was made from what an overflow left. The attempts, and what the last one stored.
    const auto through = [&](std::vector<std::uint32_t> only) -> std::pair<std::uint32_t, PassModel> {
      LocalResolver res(w.td->device(), w.td->device().derivedBudget());
      res.own_unit = [](const ProductRequest&) { return false; };
      InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      ctx.only = std::move(only);
      Runner run(*w.td);
      PassModel model;
      model.plan = &*p.plan;
      std::deque<Instantiated> made;
      made.push_back(instantiate(ctx));
      for (std::uint32_t attempts = 1; attempts <= 8; ++attempts) {
        SCOPED_TRACE("attempt " + std::to_string(attempts));
        const Instantiated& cur = made.back();
        EXPECT_TRUE(cur.instance) << cur.error;
        if (!cur.instance) break;
        const Instance& in = *cur.instance;
        EXPECT_EQ(in.only, ctx.only.empty() ? std::nullopt : std::optional(ctx.only));
        EXPECT_EQ(in.units.size(), 1u) << in.print();
        EXPECT_EQ(in.units[0].graph.segments.size(), 1u) << "one verdict";
        EXPECT_EQ(in.units[0].judged.size(), 3u);
        // The first and the third are of one kind, so of one capacity, whose demand the third raises again.
        EXPECT_EQ(in.demands.size(), std::min(attempts - 1, 2u));
        run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
          bool whole = true;
          for (const std::uint32_t v : stage)
            for (const JudgedSegment& j : in.units[ui].judged) {
              if (j.segment != seg || in.works[j.work].node != v) continue;
              gpu::BumpCounterWords c;
              c.capacity = std::uint32_t(in.works[j.work].sizes.slots[1] / 4);
              c.used = whole ? kDemand[std::size_t(std::ranges::find(stage, v) - stage.begin())] : 0;
              whole = whole && c.used <= c.capacity;
              run.words(rec, j.readbacks[0], c);
            }
        };
        std::string e;
        const std::vector<UnitOutcome> out = run.run(in, ctx, &e);
        EXPECT_EQ(out.size(), 1u) << e;
        if (out.size() != 1) break;
        const std::optional<std::uint32_t> cut = cutoff(out[0]);
        model.execute(in, 0, cut);
        if (!cut) {
          run.release();
          EXPECT_TRUE(model.misses.empty());
          return {attempts, std::move(model)};
        }
        for (const std::uint32_t q : {first, third, named}) {
          const auto x = res.find(in.answers[q].key);
          EXPECT_FALSE(x && x->state() == gpu::ProductState::Complete) << "a unit that failed stores nothing";
        }
        made.push_back(retry(in, out, ctx));
      }
      run.release();
      ADD_FAILURE() << "it did not end";
      return {0, std::move(model)};
    };
    const auto [frame_took, frame] = through({});
    const auto [pack_took, pack] = through({named});
    EXPECT_EQ(frame_took, 4u) << "each demand is learned by an attempt of its own, and the fourth completes";
    EXPECT_EQ(pack_took, 4u);
    std::set<std::uint32_t> products;
    for (const auto& [piece, words] : pack.stored) {
      products.insert(std::get<0>(piece));
      ASSERT_TRUE(frame.stored.contains(piece));
      EXPECT_FALSE(words.empty());
      EXPECT_EQ(words, frame.stored.at(piece)) << "product " << std::get<0>(piece);
    }
    EXPECT_EQ(products, (std::set<std::uint32_t>{first, third, named}));
    EXPECT_EQ(pack.stored.size(), frame.stored.size());
    EXPECT_EQ(w.td->device().errorCount(), 0u);
  }
}

/// Two overflows of the view at one step, its node pool and then its store: the second retry carries every view before
/// the step, which the first retry carried, as the first did. The fold reads four of a view's five pieces, so the
/// first retry's unit holds the depth only by the carry rule (a product carried and referenced is slotted whole).
TEST(Successive, TwoOverflowsAtOneStepCarryThePrefixBothTimes) {
  for (std::uint32_t k : {0u, 3u, 7u}) {
    SCOPED_TRACE("step " + std::to_string(k));
    Successive s(false);
    std::vector<std::uint32_t> mark;
    for (std::uint32_t v = 0; v < k; ++v) mark.push_back(*s.p.plan->nodes[s.view(v)].main);
    ASSERT_NO_FATAL_FAILURE(s.go({{k, false}, {k, true}}, mark));
    std::cout << "[ successive ] step " << k << ": views";
    for (std::uint32_t n : s.views_per_attempt()) std::cout << " " << n;
    std::cout << "\n";
    EXPECT_EQ(s.views_per_attempt(), (std::vector<std::uint32_t>{8, 8 - k, 8 - k}));
    for (std::size_t a = 1; a < s.attempts.size(); ++a) {
      EXPECT_EQ(s.attempts[a].shadows, 0u);
      for (std::uint32_t v = 0; v < k; ++v) {
        const std::string depth = "engine.view3d#" + std::to_string(s.view(v)) + ".y10.v1.depth";
        const std::string l = Successive::line_of(s.attempts[a].print, depth);
        EXPECT_NE(l.find(" carried kept "), std::string::npos) << "attempt " << a + 1 << ": '" << l << "'\n" << s.attempts[a].print;
      }
    }
    for (std::uint32_t q : mark) ASSERT_NO_FATAL_FAILURE(s.same_bytes(q));
    ASSERT_NO_FATAL_FAILURE(s.same_root_bytes());
  }
}

/// Two overflows at different steps, i then j > i: the second retry carries the views the first carried and those the
/// first rendered before j. (An overflow at j < i cannot follow one at i: the first retry renders no view before i.)
TEST(Successive, TwoOverflowsAtDifferentStepsCarryWhatEachRetryHeld) {
  for (const auto& [i, j] : std::vector<std::pair<std::uint32_t, std::uint32_t>>{{1, 5}, {3, 4}, {2, 7}}) {
    SCOPED_TRACE("steps " + std::to_string(i) + " then " + std::to_string(j));
    Successive s(false);
    std::vector<std::uint32_t> mark;
    for (std::uint32_t v = 0; v < i; ++v) mark.push_back(*s.p.plan->nodes[s.view(v)].main);
    ASSERT_NO_FATAL_FAILURE(s.go({{i, false}, {j, false}}, mark));
    std::cout << "[ successive ] steps " << i << " then " << j << ": views";
    for (std::uint32_t n : s.views_per_attempt()) std::cout << " " << n;
    std::cout << "\n";
    EXPECT_EQ(s.views_per_attempt(), (std::vector<std::uint32_t>{8, 8 - i, 8 - j}));
    for (std::uint32_t v = 0; v < j; ++v) {
      const std::string depth = "engine.view3d#" + std::to_string(s.view(v)) + ".y10.v1.depth";
      const std::string l = Successive::line_of(s.attempts[2].print, depth);
      EXPECT_NE(l.find(" carried kept "), std::string::npos) << "view " << v << ": '" << l << "'\n" << s.attempts[2].print;
      if (v < i) {
        const std::string l1 = Successive::line_of(s.attempts[1].print, depth);
        EXPECT_NE(l1.find(" carried kept "), std::string::npos) << "view " << v << ": '" << l1 << "'\n" << s.attempts[1].print;
      }
    }
    for (std::uint32_t q : mark) ASSERT_NO_FATAL_FAILURE(s.same_bytes(q));
    ASSERT_NO_FATAL_FAILURE(s.same_root_bytes());
  }
}

/// A frame that keeps nothing for a retry (InstanceContext::keep_roots_only) draws every view again after an overflow, to
/// the same bytes. Each attempt goes by its own: kept from the first retry on, the second carries what that one held; and
/// one that keeps no more of its own still hands on what it was carried.
TEST(Successive, AFrameThatKeepsItsRootsAloneIsMadeAgainWhole) {
  for (const bool ids : {false, true})  // with ids roots, which stay
    for (const auto& [first, later, views] : {std::tuple{true, true, std::vector<std::uint32_t>{8, 8, 8}}, {true, false, {8, 8, 2}}, {false, true, {8, 5, 5}}}) {
      SCOPED_TRACE(::testing::Message() << (ids ? "ids, " : "") << "the first " << first << ", the later " << later);
      Successive s(ids);
      s.ctx.keep_roots_only = first;
      s.next = [&, later = later](std::size_t) { s.ctx.keep_roots_only = later; };
      ASSERT_NO_FATAL_FAILURE(s.go({{3, false}, {6, true}}, {}));
      EXPECT_EQ(s.views_per_attempt(), views);
      ASSERT_NO_FATAL_FAILURE(s.same_root_bytes());
      if (!first) continue;
      const Unit& u = s.made[0].instance->units[0];
      std::size_t kept = 0;
      for (std::uint32_t k = 0; k < u.slots.size(); ++k)
        if (u.graph.slots[k].kept) {
          ++kept;
          EXPECT_TRUE(s.p.plan->products[u.slots[k].index].root) << u.labels.slots[k];
        }
      EXPECT_EQ(kept > 0, ids);
    }
}

/// The negative control: a product carried into the unit that is neither a root nor read there gets no slot, so the
/// unit does not keep it. The first retry (overflow at step 3) runs the pick, which reads the first view's ids and the
/// overlay's, and keeps them; its overflow at step 4 comes after the pick, so the second retry carries the pick, and
/// nothing in it reads those ids.
TEST(Successive, ACarriedProductNothingHereReadsIsNotExtended) {
  Successive s(true);
  const std::uint32_t composite = s.node("engine.composite"), view0 = s.view(0), overlay = s.node("engine.overlay2d");
  const std::uint32_t pick = *s.p.plan->nodes[composite].ids;
  const std::uint32_t ids0 = *s.p.plan->nodes[view0].ids, ids_overlay = *s.p.plan->nodes[overlay].ids;
  ASSERT_NO_FATAL_FAILURE(s.go({{3, false}, {4, false}}, {}));
  std::cout << "[ successive ] ids, steps 3, 4: views";
  for (const auto& a : s.attempts) std::cout << " " << a.views << (a.shadows ? "(" + std::to_string(a.shadows) + " shadow)" : "");
  std::cout << "\n";
  const Unit& first = s.made[1].instance->units[0];
  for (std::uint32_t q : {ids0, ids_overlay}) {
    ASSERT_TRUE(s.carried_whole(1, q)) << s.attempts[1].print;
    for (const auto& [piece, sl] : Successive::pieces(first, q)) ASSERT_TRUE(first.graph.slots[sl].kept) << first.labels.slots[sl];
  }
  ASSERT_TRUE(s.carried_whole(2, pick)) << s.attempts[2].print;
  EXPECT_FALSE(s.slotted(2, ids0)) << s.attempts[2].print;
  EXPECT_FALSE(s.slotted(2, ids_overlay)) << s.attempts[2].print;
  EXPECT_EQ(s.views_per_attempt(), (std::vector<std::uint32_t>{8, 5, 4}));
}

/// The advisor's shape on this fixture: the composite's ids are an ids root, written by the fold's first step (its
/// opening pick) from the first view's ids. A first fit runs the fold after every view; a retry that carries the views
/// before its step runs the pick first. So once a retry has completed the pick before its own overflow, the pick is
/// carried, nothing still running reads the first view's ids, and the retry does not keep them: a later retry must not
/// demand them again, or it makes a shadow production of the first view for ids nobody reads.
TEST(Successive, IdsNoReaderStillRunsAreNotDemanded) {
  Successive s(true);
  const std::uint32_t composite = s.node("engine.composite"), view0 = s.view(0), overlay = s.node("engine.overlay2d");
  const std::uint32_t pick = *s.p.plan->nodes[composite].ids;
  const std::uint32_t ids0 = *s.p.plan->nodes[view0].ids, ids_overlay = *s.p.plan->nodes[overlay].ids;
  ASSERT_NO_FATAL_FAILURE(s.go({{3, false}, {4, false}, {4, true}}, {pick}, 1));
  std::cout << "[ successive ] ids, steps 3, 4, 4: views";
  for (const auto& a : s.attempts) std::cout << " " << a.views << (a.shadows ? "(" + std::to_string(a.shadows) + " shadow)" : "");
  std::cout << "\n";
  // The first retry runs the pick, reading the first view's ids (carried); its overflow, at step 4, comes after it.
  ASSERT_FALSE(s.carried_whole(1, pick)) << s.attempts[1].print;
  ASSERT_TRUE(s.carried_whole(1, ids0)) << s.attempts[1].print;
  // From the second retry on, the pick is carried; the first view's ids and the overlay's, carried into the second
  // retry, are read by nothing there: no slot, so not kept (the negative control: not extended).
  for (std::size_t a : {2u, 3u}) {
    EXPECT_TRUE(s.carried_whole(a, pick)) << "attempt " << a + 1 << "\n" << s.attempts[a].print;
    EXPECT_FALSE(s.slotted(a, ids0)) << "attempt " << a + 1 << "\n" << s.attempts[a].print;
    EXPECT_FALSE(s.slotted(a, ids_overlay)) << "attempt " << a + 1 << "\n" << s.attempts[a].print;
  }
  EXPECT_EQ(s.views_per_attempt(), (std::vector<std::uint32_t>{8, 5, 4, 4}));
  EXPECT_EQ(s.attempts.back().shadows, 0u) << s.attempts.back().print;
  ASSERT_NO_FATAL_FAILURE(s.same_bytes(pick));
  ASSERT_NO_FATAL_FAILURE(s.same_root_bytes());
}

/// The byte check's own misses, shown on instances altered after they ran (the model is all the check reads): a retry
/// that carries a slot its predecessor last wrote in the overflowed segment, which the frame cannot hold; and a last
/// attempt that dropped the output root, while the composite's ids root still compares equal.
TEST(Successive, TheByteCheckFailsOnACarryOfAnOverflowedWriteAndOnADroppedRoot) {
  {
    Successive s(false);
    ASSERT_NO_FATAL_FAILURE(s.go({{3, false}, {3, true}}, {}));
    ASSERT_EQ(s.root_bytes_finding(), "");
    // Attempt 1 last wrote view 3's product in its overflowed segment; mark it carried into the first retry.
    const std::uint32_t q = *s.p.plan->nodes[s.view(3)].main;
    const Unit& first = s.made[0].instance->units[0];
    bool overflowed_write = false;
    for (const auto& [piece, sl] : Successive::pieces(first, q))
      overflowed_write |= first.slots[sl].last_segment == std::int32_t(*s.attempts[0].cutoff);
    ASSERT_TRUE(overflowed_write);
    Unit& retry1 = s.made[1].instance->units[0];
    const auto in1 = Successive::pieces(retry1, q);
    ASSERT_FALSE(in1.empty());
    for (const auto& [piece, sl] : in1) retry1.graph.slots[sl].carried = true;
    const std::string f = s.root_bytes_finding();
    EXPECT_NE(f.find("carried slot engine.view3d#" + std::to_string(s.view(3)) + "."), std::string::npos) << f;
  }
  {
    Successive s(true);
    ASSERT_NO_FATAL_FAILURE(s.go({{3, false}, {4, false}, {4, true}}, {}));
    ASSERT_EQ(s.root_bytes_finding(), "");
    // The last attempt without the output root: its slot no longer a product's.
    Unit& last = s.made.back().instance->units[0];
    const std::uint32_t out = *s.p.plan->nodes[s.node("engine.out.rgba8")].main;
    bool dropped = false;
    for (SlotSite& site : last.slots)
      if (site.role == SlotSite::Role::Product && site.index == out) {
        site.role = SlotSite::Role::Own;
        dropped = true;
      }
    ASSERT_TRUE(dropped);
    const std::string f = s.root_bytes_finding();
    EXPECT_NE(f.find("root piece engine.out.rgba8#"), std::string::npos) << f;
    EXPECT_NE(f.find("is not in the last attempt"), std::string::npos) << f;
  }
}

/// While a reader of the ids still runs, they stay demanded: two overflows at step 3, each before the pick completes
/// (the first fit's pick is in its last segment, the first retry's in the overflow's segment), so neither retry carries
/// the pick; each runs it, reading the first view's ids and the overlay's, carried whole from the first fit.
TEST(Successive, IdsAReaderStillRunsAreReadEachRetry) {
  Successive s(true);
  const std::uint32_t composite = s.node("engine.composite"), view0 = s.view(0), overlay = s.node("engine.overlay2d");
  const std::uint32_t pick = *s.p.plan->nodes[composite].ids;
  const std::uint32_t ids0 = *s.p.plan->nodes[view0].ids, ids_overlay = *s.p.plan->nodes[overlay].ids;
  ASSERT_NO_FATAL_FAILURE(s.go({{3, false}, {3, true}}, {ids0, ids_overlay}));
  std::cout << "[ successive ] ids, steps 3, 3: views";
  for (const auto& a : s.attempts) std::cout << " " << a.views << (a.shadows ? "(" + std::to_string(a.shadows) + " shadow)" : "");
  std::cout << "\n";
  EXPECT_EQ(s.views_per_attempt(), (std::vector<std::uint32_t>{8, 5, 5}));
  for (std::size_t a : {1u, 2u}) {
    EXPECT_EQ(s.attempts[a].shadows, 0u);
    EXPECT_TRUE(s.slotted(a, pick) && !s.carried_whole(a, pick)) << "attempt " << a + 1 << ": the pick runs\n" << s.attempts[a].print;
    EXPECT_TRUE(s.carried_whole(a, ids0)) << "attempt " << a + 1 << "\n" << s.attempts[a].print;
    EXPECT_TRUE(s.carried_whole(a, ids_overlay)) << "attempt " << a + 1 << "\n" << s.attempts[a].print;
  }
  ASSERT_NO_FATAL_FAILURE(s.same_bytes(ids0));
  ASSERT_NO_FATAL_FAILURE(s.same_bytes(ids_overlay));
}

/// The positive control with a shadow: every view read from the store, so the first view is produced again for its
/// ids, which the pick reads. The overflow is at that production (step 0), before the pick's segment, so the retry
/// carries nothing: the pick runs again, and the shadow production is made again, with ids.
TEST(Successive, IdsAReaderStillRunsMakeTheShadowAgain) {
  Successive s(true);
  ASSERT_TRUE(s.p.plan) << s.p.error;
  const std::uint32_t composite = s.node("engine.composite"), view0 = s.view(0);
  const std::uint32_t pick = *s.p.plan->nodes[composite].ids, ids0 = *s.p.plan->nodes[view0].ids;
  bool reading = false;
  s.res.by = [&](const ProductRequest& r) {
    if (r.label.rfind(std::string(kY10) + "@", 0) != 0) return Answer::Keep;
    return reading ? Answer::Read : Answer::Publish;
  };
  {
    const Instantiated pub = instantiate(s.ctx);
    ASSERT_TRUE(pub.instance) << pub.error;
    std::string e;
    const std::vector<UnitOutcome> out = s.run.run(*pub.instance, s.ctx, &e);
    ASSERT_EQ(out.size(), pub.instance->units.size()) << e;
    ASSERT_EQ(all_completed(out), "");
    s.run.release();
  }
  reading = true;
  ASSERT_NO_FATAL_FAILURE(s.go({{0, false}}, {}));
  std::cout << "[ successive ] ids, views read, step 0: views";
  for (const auto& a : s.attempts) std::cout << " " << a.views << (a.shadows ? "(" + std::to_string(a.shadows) + " shadow)" : "");
  std::cout << "\n";
  for (std::size_t a : {0u, 1u}) {
    const Instance& in = *s.made[a].instance;
    EXPECT_EQ(s.attempts[a].views, 1u) << s.attempts[a].print;
    EXPECT_EQ(s.attempts[a].shadows, 1u) << s.attempts[a].print;
    for (std::uint32_t x : in.units[0].works)
      if (in.works[x].shadow) {
        EXPECT_EQ(in.works[x].node, view0);
        EXPECT_TRUE(in.works[x].ids) << "attempt " << a + 1 << ": the shadow production writes the ids";
      }
    EXPECT_TRUE(s.slotted(a, ids0) && !s.carried_whole(a, ids0)) << s.attempts[a].print;
    EXPECT_TRUE(s.slotted(a, pick) && !s.carried_whole(a, pick)) << s.attempts[a].print;
  }
  // The retry's ids as the first fit's: the same pieces at the same frame keys and declarations, written again.
  const Unit &u0 = s.made[0].instance->units[0], &u1 = s.made[1].instance->units[0];
  for (std::uint32_t q : {ids0, pick}) {
    const auto a = Successive::pieces(u0, q), b = Successive::pieces(u1, q);
    ASSERT_EQ(a.size(), b.size());
    for (const auto& [piece, sl] : a) {
      const gpu::SlotDecl &x = u0.graph.slots[sl], &y = u1.graph.slots[b.at(piece)];
      EXPECT_EQ(x.key, y.key) << u0.labels.slots[sl];
      EXPECT_TRUE(x.texture == y.texture) << u0.labels.slots[sl];
    }
  }
}

// ---- A chain open only on a later retry -------------------------------------------------------------------------

/// X -> A -> B, all with ids (t.ids_offset, t.ids_shared, t.ids_offset), ids roots on A and B; t.ids_* judged, each
/// reporting after its outputs, so each ends a segment. The resolver answers Read for A's shared product on the first
/// two attempts and Keep on the third, so a fresh instance would fuse A and B then (t.fuse.ids_shared_offset, with
/// ids). Each of the first two attempts overflows at B: the first carries A's ids (its shadow production wrote them
/// before B), and the first retry, whose B reads A's ids, no longer reads X's. The second retry makes A's main product
/// by A's own work and B's by B's: B ran on its own before, and a retry takes no match over such a node (another form
/// could want other bytes in the stream regions B left). It reads A's carried ids, so nothing writes them or X's again.
///
/// With `under`, B is read only by a shared product under a judged picture (B -> t.tint_shared -> t.pool), which the
/// resolver answers Read twice and then Keep, and A is kept: the first two attempts make A and B for their ids alone, by
/// shadow productions, so no attempt lowered them and the second retry takes the match. Its ids fragment writes A's ids,
/// though they are carried, from X's, which the first retry, reading A's, did not hold: the unit makes them again for that
/// alone (ids_demand).
void check_late_match(bool under) {
  constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write;
  ExecOptions o;
  o.fused_ids = true;
  o.wrap = [](const std::string& id, Executable& x) {
    if (id != "t.ids_offset" && id != "t.ids_shared") return;
    x.plan = [](std::span<const NodeShape> s, const PlanContext& c) {
      Fragment f = generic(s, c);
      f.slots = {bytes("counter"), bytes("readback", gpu::Memory::Readback)};
      f.passes[0].uses.push_back(use(SlotRef::own(0), W, kC));
      f.passes.push_back(pass("report", gpu::PassKind::Copy,
                              {use(SlotRef::own(0), R, gpu::kStageCopy), use(SlotRef::own(1), W, gpu::kStageCopy)}));
      f.judged = {{"pool", {1}}};
      f.capacities = {"pool"};
      return f;
    };
    x.sizes = [](const SizeContext&) {
      Sizes z;
      z.slots = {sizeof(gpu::BumpCounterWords), sizeof(gpu::BumpCounterWords)};
      return z;
    };
    x.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      gpu::BumpCounterWords c{};
      if (words[0].size() >= sizeof c) std::memcpy(&c, words[0].data(), sizeof c);
      if (c.overflowed(gpu::BumpForm::Unguarded)) j.overflowed(0, c.demand(gpu::BumpForm::Unguarded));
      return j;
    };
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const NodeRef fill = b.add("t.fill", den1());
  const NodeRef x = b.add("t.ids_offset", amount(0.25f), {{Input::of(fill)}});
  const NodeRef a = b.add("t.ids_shared", tint(0.3f), {{Input::of(x)}});
  const NodeRef bn = b.add("t.ids_offset", amount(0.5f), {{Input::of(a)}});
  NodeRef last = bn;
  if (under) last = b.add("t.pool", seed(1), {{Input::of(b.add("t.tint_shared", tint(0.7f), {{Input::of(bn)}}))}});
  b.picture(last);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(last)}}));
  b.root(RootKind::Ids, a);
  b.root(RootKind::Ids, bn);
  const Graph g = built(b.build());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  std::optional<std::uint32_t> nx, na, nb;
  for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v) {
    const PlanNode& n = p.plan->nodes[v];
    if (n.shape.kind == "t.ids_shared") na = v;
  }
  ASSERT_TRUE(na);
  for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v) {
    const PlanNode& n = p.plan->nodes[v];
    if (n.shape.kind != "t.ids_offset") continue;
    (n.wiring[0][0].node == *na ? nb : nx) = v;
  }
  ASSERT_TRUE(nx && nb);
  bool chain = false;
  for (const PlanChain& c : p.plan->chains) chain |= c.id == "t.fuse.ids_shared_offset" && c.with_ids;
  ASSERT_TRUE(chain) << "the plan has no match of t.fuse.ids_shared_offset with ids";
  const std::uint32_t ids_x = *p.plan->nodes[*nx].ids, ids_a = *p.plan->nodes[*na].ids;

  int phase = 0;  // 0: publish the product asked first (A's, or `under` the tint's); 1, 2: read it; 3: keep it
  FixedResolver res(w.td->device(), Answer::Keep);
  const std::string kept = under ? "t.rgba16@" + std::to_string(*na) : std::string();
  res.by = [&](const ProductRequest& q) { return q.label == kept ? Answer::Keep : phase == 0 ? Answer::Publish : phase < 3 ? Answer::Read : Answer::Keep; };
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  Runner run(*w.td);
  std::string e;
  {
    const Instantiated pub = instantiate(ctx);
    ASSERT_TRUE(pub.instance) << pub.error;
    const std::vector<UnitOutcome> out = run.run(*pub.instance, ctx, &e);
    ASSERT_EQ(out.size(), pub.instance->units.size()) << e;
    ASSERT_EQ(all_completed(out), "");
    run.release();
  }
  const auto has = [](const Unit& u, std::uint32_t q) {
    for (const SlotSite& s : u.slots)
      if (s.role == SlotSite::Role::Product && !s.shadow && s.index == q) return true;
    return false;
  };
  const auto carried_q = [](const Unit& u, std::uint32_t q) {
    for (std::uint32_t s = 0; s < u.slots.size(); ++s)
      if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.slots[s].index == q && u.graph.slots[s].carried)
        return true;
    return false;
  };
  std::deque<Instantiated> made;
  phase = 1;
  made.push_back(instantiate(ctx));
  std::cout << "[ fused retry ] works per attempt:";
  for (std::uint32_t attempt = 0;; ++attempt) {
    SCOPED_TRACE("attempt " + std::to_string(attempt + 1));
    ASSERT_TRUE(made.back().instance) << made.back().error;
    const Instance& in = *made.back().instance;
    ASSERT_EQ(in.units.size(), 1u) << in.print();
    const Unit& u = in.units[0];
    std::cout << " [";
    for (std::uint32_t wk : u.works)
      std::cout << " " << in.works[wk].implementation << (in.works[wk].shadow ? "(shadow)" : "") << (in.works[wk].ids ? "+ids" : "");
    std::cout << " ]";
    if (attempt < 2) {
      EXPECT_TRUE(in.chains.empty()) << "A is read, or neither A nor B is lowered: no chain";
      const JudgedSegment* at = nullptr;
      for (const JudgedSegment& j : u.judged)
        if (in.works[j.work].node == *nb && in.works[j.work].shadow == under) at = &j;
      ASSERT_TRUE(at) << in.print();
      if (attempt == 0) {
        // A's ids, written by its shadow production, end a segment before B's.
        const std::int64_t s = slot_of(u, "t.ids_shared#" + std::to_string(*na) + ".");
        bool kept_before = false;
        for (std::uint32_t sl = 0; sl < u.slots.size(); ++sl)
          if (u.slots[sl].role == SlotSite::Role::Product && u.slots[sl].index == ids_a)
            kept_before = u.graph.slots[sl].kept && u.slots[sl].last_segment < std::int32_t(at->segment);
        EXPECT_TRUE(kept_before) << s << "\n" << in.print();
      } else {
        EXPECT_TRUE(carried_q(u, ids_a)) << in.print();
        EXPECT_FALSE(has(u, ids_x)) << "the first retry reads no ids of X\n" << in.print();
      }
      run.before = [&, at](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
        if (seg == at->segment) run.words(rec, at->readbacks[0], over(1024, 500));
      };
      const std::vector<UnitOutcome> out = run.run(in, ctx, &e);
      ASSERT_EQ(out.size(), 1u) << e;
      ASSERT_EQ(cutoff(out[0]), std::optional<std::uint32_t>(at->segment));
      phase = int(attempt) + 2;
      made.push_back(retry(in, out, ctx));
      continue;
    }
    // The second retry: A kept. Its match with B is open to a fresh instance, and to this one where neither was lowered.
    EXPECT_EQ(in.chains.size(), under) << in.print();
    EXPECT_TRUE(carried_q(u, ids_a)) << in.print();
    EXPECT_EQ(has(u, ids_x), under) << "read by the fused form, or by nothing\n" << in.print();
    std::vector<std::string> made_by;
    for (std::uint32_t wk : u.works)
      if (in.works[wk].node == *na || in.works[wk].node == *nb)
        made_by.push_back(in.works[wk].implementation + (in.works[wk].ids ? "+ids" : ""));
    EXPECT_EQ(made_by, under ? (std::vector<std::string>{"t.fuse.ids_shared_offset+ids"})
                             : (std::vector<std::string>{"t.ids_shared", "t.ids_offset+ids"})) << in.print();
    {
      const Instantiated f = instantiate(ctx);
      ASSERT_TRUE(f.instance) << f.error;
      EXPECT_EQ(f.instance->chains.size(), 1u) << "open to a fresh instance";
    }
    run.before = nullptr;
    const std::vector<UnitOutcome> out = run.run(in, ctx, &e);
    ASSERT_EQ(out.size(), 1u) << e;
    EXPECT_EQ(all_completed(out), "");
    break;
  }
  std::cout << "\n";
  run.release();
}

TEST(FusedRetry, AChainOpenOnlyOnALaterRetryIsNotTakenAndTheCarriedIdsAreRead) { check_late_match(false); }
TEST(FusedRetry, AChainOverNodesNoAttemptLoweredHoldsTheIdsItReadsThroughACarriedLink) { check_late_match(true); }


// ---- What the frame's unit hosts (Resolution::own_unit) -----------------------------------------------------------

/// t.fill, the shared tint, the shared pool, t.encode: the tint and the pool answered `tint` and `pool`, each published
/// from a unit of its own where `tint_own`, `pool_own`.
struct TwoShared {
  World w;
  ResolvedPreset pr = w.preset();
  Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.pool_shared", seed(3)}});
  Planned p = plan_of(g, pr, w.r);
  FixedResolver res{w.td->device(), Answer::Publish};
  bool tint_own = true, pool_own = true;
  InstanceContext ctx;
  TwoShared() {
    if (!p.plan) return;
    ctx = w.context(g, p.canonical, *p.plan, pr, res);
    res.own_unit = [this](const ProductRequest& r) { return r.key == key("t.tint_shared") ? tint_own : pool_own; };
  }
  std::uint32_t q(const std::string& kind) const { return *p.plan->nodes[node_of(p, kind)].main; }
  ir::Hash key(const std::string& kind) const {
    const PlanProduct& x = p.plan->products[q(kind)];
    return product_key(g.nodes()[p.canonical.graph_node[x.node]].hash, x.port, pr.key, ctx.render_epoch,
                       stored_layout(x.form, pr.tuning("slot_bytes_limit").value_or(0)));
  }
};

// The frame's unit comes after every producer's, so a product a producer reads has a unit of its own, whatever the
// resolver permits. The other way round it is hosted: the producer is done first.
TEST(HostedProducts, OneAProducerReadsHasAUnitOfItsOwnAndOneThatReadsAProducersIsHosted) {
  TwoShared f;
  ASSERT_TRUE(f.p.plan) << f.p.error;
  const std::uint32_t tinted = f.q("t.tint_shared"), pooled = f.q("t.pool_shared");
  f.tint_own = false;
  const Instantiated in = instantiate(f.ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 3u);
  EXPECT_TRUE(in.instance->units.back().products.empty());
  EXPECT_FALSE(in.instance->hosts(tinted));
  ASSERT_EQ(in.instance->reports.size(), 1u);
  EXPECT_EQ(in.instance->reports[0], "hosting: product " + std::to_string(tinted) + " of node " +
                                         std::to_string(node_of(f.p, "t.tint_shared")) +
                                         " (t.tint_shared), permitted in the frame's unit, has a unit of its own: the unit of product " +
                                         std::to_string(pooled) + " of node " + std::to_string(node_of(f.p, "t.pool_shared")) +
                                         " (t.pool_shared) reads it");

  std::swap(f.tint_own, f.pool_own);
  const Instantiated other = instantiate(f.ctx);
  ASSERT_TRUE(other.instance) << other.error;
  ASSERT_EQ(other.instance->units.size(), 2u);
  EXPECT_EQ(other.instance->units[0].products, std::vector<std::uint32_t>{tinted});
  EXPECT_EQ(other.instance->units[0].product, std::optional(tinted));
  EXPECT_EQ(other.instance->units[1].products, std::vector<std::uint32_t>{pooled});
  EXPECT_FALSE(other.instance->units[1].product);
  EXPECT_EQ(other.instance->units[1].after, std::vector<std::uint32_t>{0});
  EXPECT_EQ(other.instance->answers[tinted].unit, std::optional<std::uint32_t>(0));
  EXPECT_EQ(other.instance->answers[pooled].unit, std::optional<std::uint32_t>(1));
  EXPECT_TRUE(other.instance->hosts(pooled) && !other.instance->hosts(tinted));
  EXPECT_TRUE(other.instance->reports.empty());
  Runner run(*f.w.td);
  run.pipelined = true;
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*other.instance, f.ctx, &e);
  ASSERT_EQ(out.size(), 2u) << e;
  EXPECT_EQ(all_completed(out), "");
  for (const std::uint32_t q : {tinted, pooled}) EXPECT_EQ(other.instance->answers[q].product->state(), gpu::ProductState::Complete);
}

// In a retry whose frame's unit completed there is no unit left to host a product: it has its own, the instance the
// resolver's asking for one gives.
TEST(HostedProducts, OneInARetryWhoseFrameCompletedHasAUnitOfItsOwn) {
  TwoShared f;
  ASSERT_TRUE(f.p.plan) << f.p.error;
  const Instantiated in = instantiate(f.ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 3u);
  // The pool's unit failed and the frame completed, by hand: the layer fails a frame that read what failed.
  std::vector<UnitOutcome> out;
  for (const Unit& u : in.instance->units) out.emplace_back(u.graph.segments.size(), SegmentOutcome{true, Outcome::Completed, {}});
  const std::uint32_t pooled = f.q("t.pool_shared");
  const std::uint32_t failed = *in.instance->answers[pooled].unit;
  out[failed].back().outcome = Outcome::Failed;
  const Instantiated same = retry(*in.instance, out, f.ctx);
  ASSERT_TRUE(same.instance) << same.error;
  EXPECT_FALSE(same.instance->units.empty());
  for (const Unit& u : same.instance->units) EXPECT_EQ(u.kind, Unit::Kind::Producer) << "the frame's unit is done";
  f.pool_own = false;
  const Instantiated rt = retry(*in.instance, out, f.ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->reports.size(), 1u);
  EXPECT_NE(rt.instance->reports[0].find("t.pool_shared), permitted in the frame's unit, has a unit of its own: the frame's unit completed in an earlier attempt"),
            std::string::npos)
      << rt.instance->reports[0];
  EXPECT_FALSE(rt.instance->hosts(pooled));
  Instance quiet = *rt.instance;
  quiet.reports.clear();
  EXPECT_EQ(quiet.print(), same.instance->print());
}

// A hosting unit is one segment however many judged points it holds, and one verdict: of hundreds of parts, each with a
// capacity of its own, in one attempt.
struct ManyParts {
  World w;
  ResolvedPreset pr = w.preset();
  Graph g;
  Planned p;
  FixedResolver res{w.td->device(), Answer::Publish};
  InstanceContext ctx;
  static constexpr std::uint32_t kLoose = 128;  // a part that used less is one that made again would be smaller

  ManyParts(std::uint32_t structures, std::uint32_t views, bool own = true) {  // `own`: capacities of each structure's own
    const auto kind_of = [&](const std::string& id, bool of_node) {
      NodeKind kind = *w.snapshot()->kind("t.pool_shared");
      Implementation i = *w.snapshot()->implementation("t.pool_shared", "t.pool_shared");
      kind.id = i.kind = i.id = id;
      i.exec.plan = [plan = i.exec.plan, of_node](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = plan(s, c);
        f.node_capacities = of_node;
        return f;
      };
      i.exec.judge = [judge = i.exec.judge](std::uint32_t point, std::span<const std::span<const std::byte>> words) {
        Judgement j = judge(point, words);
        gpu::BumpCounterWords c;
        std::memcpy(&c, words[0].data(), sizeof c);
        if (j.fits()) c.used < kLoose ? j.smaller(0, c.used) : j.needed(0, c.used);
        return j;
      };
      if (!w.r.add_kind(kind)) throw std::runtime_error(id);
      add(w.r, i);
      line(w.r, id, {id});
    };
    kind_of("t.structure", own);
    for (std::uint32_t k = 0; k < views; ++k) kind_of("t.view." + std::to_string(k), false);
    pr = w.preset();
    GraphBuilder b(*w.snapshot());
    const NodeRef f = b.add("t.fill", den1());
    std::vector<Input> made;
    for (std::uint32_t k = 0; k < structures + views; ++k)
      made.push_back(Input::of(b.add(k < structures ? "t.structure" : "t.view." + std::to_string(k - structures), seed(k), {{Input::of(f)}})));
    const NodeRef picture = b.add("t.stack", {}, {made});
    b.picture(picture);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(picture)}}));
    g = built(b.build());
    p = plan_of(g, pr, w.r);
    if (!p.plan) throw std::runtime_error(p.error);
    res.own_unit = [](const ProductRequest&) { return false; };
    ctx = w.context(g, p.canonical, *p.plan, pr, res);
  }
  std::uint32_t seed_of(const Instance& in, const JudgedSegment& j) const { return in.works[j.work].nodes.front()->params.at(0).u; }
};

TEST(HostedProducts, AFrameHostsHoweverManyCapacitiesItsPartsHave) {
  for (const auto& [structures, views] : {std::pair{60u, 8u}, {100u, 8u}, {0u, 65u}}) {
    SCOPED_TRACE(::testing::Message() << structures << " structures, " << views << " views");
    ManyParts m(structures, views);
    const Instantiated in = instantiate(m.ctx);
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_EQ(in.instance->units.size(), 1u);
    const Unit& u = in.instance->units[0];
    EXPECT_EQ(u.graph.segments.size(), 1u);
    EXPECT_EQ(u.products.size(), structures + views);
    EXPECT_EQ(u.judged.size(), structures + views);
    EXPECT_EQ(u.reported.at(0).size(), structures + views);
    EXPECT_EQ(check_unit(u, m.w.cls), "");
    EXPECT_TRUE(in.instance->reports.empty());
  }
}

// Parts of one capacity: the largest of their demands is what a retry needs, whichever of them asks for it.
TEST(HostedProducts, AVerdictTellsTheLargestDemandOfACapacity) {
  ManyParts m(3, 0, false);
  const Instantiated in = instantiate(m.ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.at(0);
  ASSERT_EQ(u.reported.at(0).size(), 1u);
  Runner run(*m.w.td);
  run.before = [&](std::uint32_t, std::uint32_t, gpu::Recording& rec) {
    for (const JudgedSegment& j : u.judged) run.words(rec, j.readbacks[0], over(std::array{500u, 900u, 700u}[m.seed_of(*in.instance, j)], 0));
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, m.ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  ASSERT_EQ(out[0][0].verdict.demands.size(), 1u);
  EXPECT_EQ(out[0][0].verdict.demands[0].second, 900u);
  run.release();
}

TEST(HostedProducts, OneVerdictHoldsTheDemandsOfHundredsOfParts) {
  constexpr std::uint32_t kParts = 350;
  // How many overflow, from the last one back: all of them, more than a byte counts; and the last alone.
  for (const std::uint32_t over_of : {kParts, 256u, 1u}) {
    SCOPED_TRACE(::testing::Message() << over_of << " of " << kParts << " overflow");
    ManyParts m(kParts, 0);
    const Instantiated in = instantiate(m.ctx);
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_EQ(in.instance->units.size(), 1u);
    const Unit& u = in.instance->units[0];
    ASSERT_EQ(u.graph.segments.size(), 1u);
    const auto demand = [](std::uint32_t part) { return 300u + part; };  // of 256
    const auto fails = [&](std::uint32_t part) { return part >= kParts - over_of; };
    Runner run(*m.w.td);
    run.before = [&](std::uint32_t, std::uint32_t, gpu::Recording& rec) {
      for (const JudgedSegment& j : u.judged) {
        gpu::BumpCounterWords c;
        c.capacity = 256, c.used = fails(m.seed_of(*in.instance, j)) ? demand(m.seed_of(*in.instance, j)) : 200;
        run.words(rec, j.readbacks[0], c);
      }
    };
    run.hook = [&](std::uint32_t unit, std::uint32_t segment, gpu::Recording& rec) {
      Verdict v = room(u, segment);
      const auto *const demands = v.demands.data(), *const needs = v.needs.data();
      using Clock = std::chrono::steady_clock;
      double best = 1e9;
      for (int lap = 0; lap < 50; ++lap) {
        const auto from = Clock::now();
        judge(*in.instance, unit, segment, rec, v);
        best = std::min(best, std::chrono::duration<double, std::micro>(Clock::now() - from).count());
        EXPECT_TRUE(v.demands.data() == demands && v.needs.data() == needs) << "it stays in the room it was given";
      }
      std::printf("[ verdict ] %u judged works, %u over: %.1f us\n", kParts, over_of, best);
    };
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*in.instance, m.ctx, &e);
    ASSERT_EQ(out.size(), 1u) << e;
    const Verdict& v = out[0][0].verdict;
    EXPECT_TRUE(v.retry && v.reject);
    EXPECT_TRUE(v.needs.empty()) << "what held says nothing where the frame is made again";
    std::map<std::uint32_t, std::uint64_t> told;
    for (const auto& [capacity, most] : v.demands) EXPECT_TRUE(told.emplace(capacity, most).second);
    EXPECT_EQ(told.size(), over_of);
    for (const JudgedSegment& j : u.judged) {
      const std::uint32_t part = m.seed_of(*in.instance, j), capacity = in.instance->works[j.work].capacities.at(0);
      EXPECT_EQ(told.contains(capacity) ? told.at(capacity) : 0, fails(part) ? demand(part) : 0) << part;
    }
    // One retry, sized by all of them.
    const Instantiated rt = retry(*in.instance, out, m.ctx);
    ASSERT_TRUE(rt.instance) << rt.error;
    EXPECT_EQ(rt.instance->demands.size(), over_of);
    run.before = nullptr, run.hook = nullptr;
    const std::vector<UnitOutcome> again = run.run(*rt.instance, m.ctx, &e);
    ASSERT_EQ(again.size(), 1u) << e;
    EXPECT_EQ(all_completed(again), "");
    EXPECT_EQ(again[0][0].verdict.needs.size(), kParts) << "of one that fits, each is told";
    run.release();
    // What it stores is what units of their own store at those sizes, and its picture that of a frame that keeps them.
    PassModel hosted, apart, kept;
    hosted.plan = apart.plan = kept.plan = &*m.p.plan;
    hosted.execute(*in.instance, 0, 0), hosted.execute(*rt.instance, 0);
    m.ctx.demands = rt.instance->demands;
    m.res.own_unit = [](const ProductRequest&) { return true; };
    const Instantiated separate = instantiate(m.ctx);
    ASSERT_TRUE(separate.instance) << separate.error;
    ASSERT_EQ(separate.instance->units.size(), kParts + 1);
    for (std::uint32_t k = 0; k < kParts; ++k) apart.execute(*separate.instance, k);
    m.res.answer = Answer::Keep;
    const Instantiated own = instantiate(m.ctx);
    ASSERT_TRUE(own.instance) << own.error;
    kept.execute(*own.instance, 0);
    EXPECT_EQ(hosted.stored.size(), kParts);
    EXPECT_TRUE(hosted.stored == apart.stored);
    EXPECT_FALSE(hosted.held.empty());
    EXPECT_TRUE(hosted.held == kept.held);
  }
}

// A product that is right, and that its judge finds to be larger than it has to be, sends nothing round again. The verdict
// names it for whoever stores it, and only then; and where its unit is made again for another part, it is made so too.
TEST(HostedProducts, AProductLargerThanItHasToBeIsNamedAndMakesNothingAgain) {
  constexpr std::uint32_t kParts = 4;
  const std::array<std::uint32_t, kParts> used = {200, 100, 90, 210};  // of 256; the second and the third would be smaller
  for (const bool own : {false, true})  // hosted by the frame's unit, and in units of their own
    for (const Answer answer : {Answer::Publish, Answer::Keep})
      for (const bool fails : {false, true}) {  // the last part, of one unit
        if (fails && own) continue;
        SCOPED_TRACE(::testing::Message() << (own ? "own units, " : "one unit, ") << name(answer) << (fails ? ", one overflows" : ""));
        ManyParts m(kParts, 0);
        m.res.answer = answer;
        m.res.own_unit = [=](const ProductRequest&) { return own; };
        const Instantiated in = instantiate(m.ctx);
        ASSERT_TRUE(in.instance) << in.error;
        const bool stored = answer == Answer::Publish;
        ASSERT_EQ(in.instance->units.size(), own && stored ? kParts + 1 : 1u);
        Runner run(*m.w.td);
        run.before = [&](std::uint32_t ui, std::uint32_t segment, gpu::Recording& rec) {
          for (const JudgedSegment& j : in.instance->units[ui].judged) {
            const std::uint32_t part = m.seed_of(*in.instance, j);
            gpu::BumpCounterWords c;
            c.capacity = 256, c.used = fails && part == 3 ? 700 : used[part];
            if (j.segment == segment) run.words(rec, j.readbacks[0], c);
          }
        };
        run.hook = [&](std::uint32_t ui, std::uint32_t segment, gpu::Recording& rec) {
          Verdict v = room(in.instance->units[ui], segment);
          const auto* const smaller = v.smaller.data();
          for (int lap = 0; lap < 3; ++lap) judge(*in.instance, ui, segment, rec, v);
          EXPECT_TRUE(v.smaller.data() == smaller) << "it stays in the room it was given";
        };
        std::string e;
        const std::vector<UnitOutcome> out = run.run(*in.instance, m.ctx, &e);
        ASSERT_EQ(out.size(), in.instance->units.size()) << e;
        std::map<std::uint32_t, std::uint64_t> told;  // by the part's seed
        std::size_t needs = 0;
        for (std::uint32_t ui = 0; ui < out.size(); ++ui)
          for (const SegmentOutcome& s : out[ui]) {
            needs += s.verdict.needs.size();
            for (const Verdict::Smaller& x : s.verdict.smaller) {
              const std::vector<std::uint32_t>& works = in.instance->units[ui].works;
              const auto w = std::ranges::find(works, x.product, [&](std::uint32_t k) { return *m.p.plan->nodes[in.instance->works[k].node].main; });
              ASSERT_NE(w, works.end());
              EXPECT_EQ(in.instance->works[*w].capacities.at(0), x.capacity);
              EXPECT_TRUE(told.emplace(in.instance->works[*w].nodes.front()->params.at(0).u, x.demand).second);
            }
          }
        EXPECT_EQ(told, stored ? (std::map<std::uint32_t, std::uint64_t>{{1, 100}, {2, 90}}) : (std::map<std::uint32_t, std::uint64_t>{}));
        if (!fails) {
          EXPECT_EQ(all_completed(out), "");
          for (const UnitOutcome& u : out) {
            EXPECT_FALSE(cutoff(u));
            for (const SegmentOutcome& s : u) EXPECT_FALSE(s.verdict.retry || s.verdict.reject);
          }
          EXPECT_EQ(needs, kParts) << "each part's need, a smaller one's too";
          run.release();
          continue;
        }
        const Instantiated rt = retry(*in.instance, out, m.ctx);
        ASSERT_TRUE(rt.instance) << rt.error;
        std::map<std::uint32_t, std::uint64_t> made;
        for (const Unit& u : rt.instance->units)
          for (const std::uint32_t k : u.works)
            if (const Work& w = rt.instance->works[k]; !w.fragment->judged.empty()) made[w.nodes.front()->params.at(0).u] = w.sizes.slots.at(1) / 4;
        EXPECT_EQ(made.at(3), 700u);
        if (stored) EXPECT_EQ(made, (std::map<std::uint32_t, std::uint64_t>{{0, 256}, {1, 100}, {2, 90}, {3, 700}}));
        run.release();
      }
}

// A capacity that several nodes share is sized for all of them: that one's product would be smaller says nothing of the
// others, so a retry for another reason leaves it alone.
TEST(HostedProducts, AProductThatWouldBeSmallerDoesNotSizeWhatOthersNeed) {
  ManyParts m(2, 1, false);  // two of one capacity, and one of another
  const Instantiated in = instantiate(m.ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.at(0);
  Runner run(*m.w.td);
  run.before = [&](std::uint32_t, std::uint32_t, gpu::Recording& rec) {
    for (const JudgedSegment& j : u.judged) {
      gpu::BumpCounterWords c;
      c.capacity = 256, c.used = std::array{250u, 90u, 700u}[m.seed_of(*in.instance, j)];
      run.words(rec, j.readbacks[0], c);
    }
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, m.ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  EXPECT_EQ(out[0][0].verdict.smaller.size(), 1u);
  const Instantiated rt = retry(*in.instance, out, m.ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->demands.size(), 1u);
  EXPECT_EQ(rt.instance->demands.begin()->second, 700u);
  run.release();
}

// A reader may update an input it is handed in place, which a kept product allows. One published is every reader's: the
// reader is refused whether the product has a unit of its own or the frame's unit hosts it.
TEST(HostedProducts, AReaderThatWritesItsInputIsRefusedWhereTheInputIsPublished) {
  ExecOptions o;
  o.fusions = false;
  o.replace = [](const std::string& k) -> std::optional<Implementation> {
    if (k != "t.offset") return std::nullopt;
    return impl(k, k, "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("update", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), gpu::Access::ReadWrite, kC), use(SlotRef::output(), gpu::Access::Write, kC)})};
      return f;
    });
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.2f)}, {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated kept = instantiate(ctx);
  ASSERT_TRUE(kept.instance) << kept.error;
  res.answer = Answer::Publish;
  const Instantiated separate = instantiate(ctx);
  EXPECT_FALSE(separate.instance);
  EXPECT_NE(separate.error.find("is a product read here and has a writing use"), std::string::npos) << separate.error;
  res.own_unit = [](const ProductRequest&) { return false; };
  const Instantiated hosted = instantiate(ctx);
  EXPECT_FALSE(hosted.instance);
  ASSERT_TRUE(hosted.refusal) << hosted.error;
  EXPECT_EQ(hosted.refusal->kind, Refusal::Kind::Defect);
  EXPECT_EQ(hosted.refusal->node, node_of(p, "t.offset"));
  for (const std::string part : {"t.offset", "writes its input", "t.tint_shared", "which this unit publishes"})
    EXPECT_NE(hosted.error.find(part), std::string::npos) << part << ": " << hosted.error;
}

// A frame that hosts a product and writes an encoder surface overflows once: its verdict comes after the surface's last
// write, in the one segment there is, and rejects it, so the surface is not given; the retry writes the product and the
// same surface again.
TEST(HostedProducts, ARejectedFramesSurfaceIsNotGivenAndItsRetryWritesBoth) {
  World w;
  const ResolvedPreset pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const NodeRef pool = b.add("t.pool_shared", seed(1), {{Input::of(b.add("t.fill", den1()))}});
  b.picture(pool);
  b.root(RootKind::Output, b.add("t.encode_surface", {}, {{Input::of(pool)}}));
  const Graph g = built(b.build());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Publish);
  res.own_unit = [](const ProductRequest&) { return false; };
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.surfaces = w.td->surfaces(gpu::Format::RGBA8Unorm, w.width, w.height, 1);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 1u);
  const Unit& u = in.instance->units[0];
  const std::uint32_t q = *p.plan->nodes[node_of(p, "t.pool_shared")].main;
  EXPECT_EQ(u.products, std::vector<std::uint32_t>{q});
  EXPECT_EQ(u.graph.segments.size(), 1u);
  EXPECT_EQ(check_unit(u, w.cls), "");
  ASSERT_EQ(u.judged.size(), 1u);
  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t, gpu::Recording& rec) { run.words(rec, u.judged[0].readbacks[0], over(1024, 1)); };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  EXPECT_TRUE(out[0][0].verdict.retry && out[0][0].verdict.reject);
  EXPECT_FALSE(ctx.surfaces[0]->give());
  EXPECT_EQ(in.instance->answers[q].product->state(), gpu::ProductState::Failed);
  const Instantiated rt = retry(*in.instance, out, ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->units.size(), 1u);
  EXPECT_EQ(rt.instance->units[0].products, u.products);
  EXPECT_TRUE(carried(rt.instance->units[0]).empty());
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_TRUE(ctx.surfaces[0]->give());
  EXPECT_EQ(rt.instance->answers[q].product->state(), gpu::ProductState::Complete);
}

// ---- What a retry's frame is asked to grow by (growth) ------------------------------------------------------------

/// Today's 3D frame of two steps, its composite's stream slot of `uniforms` bytes and its overlay's of `draws`, run once
/// and retried. The retry is left to the test: what its frame is grown by, and whether it is then placed.
struct Retried {
  static ExecOptions options(std::uint64_t uniforms, std::uint64_t draws) {
    ExecOptions o;
    o.wrap = [uniforms, draws](const std::string& id, Executable& x) {
      if (id != "standin.tier0" && id != "standin.composite") return;
      x.sizes = [base = x.sizes, bytes = id == "standin.tier0" ? draws : uniforms](const SizeContext& c) {
        Sizes s = base ? base(c) : Sizes{{0}};
        s.slots[0] = bytes;
        return s;
      };
    };
    return o;
  }
  World w;
  ResolvedPreset pr;
  Graph g;
  Planned p;
  FixedResolver res;
  InstanceContext ctx;
  Runner run;
  Instantiated first, again;
  std::string error;
  explicit Retried(std::uint64_t uniforms = 256, std::uint64_t draws = 4096, bool shares = false)
      : w(true, DeviceClass::VulkanCore, options(uniforms, draws), shares), pr(w.preset({}, 2)),
        g(built(today_3d(*w.snapshot(), 2))), p(plan_of(g, pr, w.r)), res(w.td->device(), Answer::Keep), run(*w.td) {
    ctx = w.context(g, p.canonical, *p.plan, pr, res);
  }
  ~Retried() { run.release(); }
  /// Runs the frame, its last view's nodes demanding `nodes` more than they had (none: its last segment fails), and
  /// retries it, `between` the two.
  void go(std::optional<std::uint32_t> nodes, const std::function<void()>& between = {}) {
    first = instantiate(ctx);
    ASSERT_TRUE(first.instance) << first.error;
    ASSERT_EQ(first.instance->units.size(), 1u);
    const Unit& u = first.instance->units[0];
    const JudgedSegment& last = *std::ranges::max_element(u.judged, {}, &JudgedSegment::segment);
    run.fail = [&](std::uint32_t, std::uint32_t seg) { return !nodes && seg + 1 == u.graph.segments.size(); };
    run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
      if (nodes && seg == last.segment) run.words(rec, last.readbacks[0], over(1024, *nodes));
    };
    const std::vector<UnitOutcome> out = run.run(*first.instance, ctx, &error);
    ASSERT_EQ(out.size(), 1u) << error;
    ASSERT_TRUE(cutoff(out[0]));
    if (between) between();
    again = retry(*first.instance, out, ctx);
    ASSERT_TRUE(again.instance) << again.error;
    ASSERT_EQ(again.instance->units.size(), 1u);
  }
  const Unit& unit() const { return again.instance->units[0]; }
  gpu::Frame& frame() const { return *run.frames[0]; }
  /// Grows the frame by growth(unit) in a frame budget with that much room and no more, then prepares and records the
  /// unit: why it was refused, or empty.
  std::string placed() {
    gpu::Device& d = w.td->device();
    const std::uint64_t more = growth(unit(), frame()), want = frame().reserved() + more;
    d.frameBudget().setLimit(d.frameBudget().used());
    d.reclaim();  // no idle chunk of an earlier frame's in the pool
    d.frameBudget().setLimit(d.frameBudget().used() + more);
    if (more && frame().grow(gpu::kWholeFrame, more, nullptr) != gpu::Grow::Granted) return "not grown";
    std::string e;
    if (!prepare(*again.instance, 0, frame(), ctx, &e)) return e;
    const auto rec = d.record(run.frames[0], unit().graph, unit().bindings, unit().labels);
    if (rec->state() == gpu::RecordingState::Refused) return rec->refusal();
    rec->drop();
    EXPECT_EQ(frame().reserved(), want);
    return "";
  }
};

/// What the frame has free, whatever kind of memory it is in, less than the unit's whole reservation.
std::uint64_t by_the_total(const Unit& u, const gpu::Frame& f) {
  const std::uint64_t need = u.reservation.total(), free = f.reserved() - f.used();
  return need > free ? need - free : 0;
}

// A pool that overflowed is sized again, and the frame has bytes free, but not of its kind or not together: they are no
// room for the pool, so the frame grows by more than its free bytes leave short.
TEST(Growth, CoversAPoolTheFramesFreeBytesDoNotHold) {
  for (const bool shares : {false, true}) {
    Retried r(256, 4096, shares);
    ASSERT_NO_FATAL_FAILURE(r.go(40000));
    if (!shares) EXPECT_GT(growth(r.unit(), r.frame()), 2 * by_the_total(r.unit(), r.frame()));
    EXPECT_EQ(r.placed(), "") << shares;
  }
}

// A failed segment is made again at the sizes it had: its frame has room for that, and its stream regions, which it
// still holds, are not asked for again. In a budget that is full the retry goes on.
TEST(Growth, AsksNothingForTheStreamRegionsTheFrameHolds) {
  Retried r(4 << 20);
  ASSERT_NO_FATAL_FAILURE(r.go({}));
  EXPECT_GT(by_the_total(r.unit(), r.frame()), 1u << 20);
  EXPECT_EQ(growth(r.unit(), r.frame()), 0u);
  EXPECT_EQ(r.placed(), "");
}

// The retry makes the overlay that the attempt before it read, whose stream region the frame never had: the growth covers
// that region as well, so prepare is not refused it where the budget has no more room.
TEST(Growth, CoversAStreamRegionTheAttemptBeforeHadNot) {
  constexpr std::uint64_t kDraws = 256 << 10;
  Retried r(256, kDraws);
  const Instantiated kept = instantiate(r.ctx);
  ASSERT_TRUE(kept.instance) << kept.error;
  const std::uint32_t overlay = *r.p.plan->nodes[node_of(r.p, "engine.overlay2d")].main;
  Answer answer = Answer::Publish;
  r.res.by = [&, key = kept.instance->answers[overlay].key](const ProductRequest& q) { return q.key == key ? answer : Answer::Keep; };
  {
    const Instantiated maker = instantiate(r.ctx);
    ASSERT_TRUE(maker.instance) << maker.error;
    Runner other(*r.w.td);
    ASSERT_EQ(other.run(*maker.instance, r.ctx, &r.error).size(), 2u) << r.error;
    other.release();
  }
  answer = Answer::Read;
  ASSERT_NO_FATAL_FAILURE(r.go(4096, [&] { answer = Answer::Keep; }));
  EXPECT_GE(growth(r.unit(), r.frame()), kDraws);
  EXPECT_LT(by_the_total(r.unit(), r.frame()), kDraws);
  EXPECT_EQ(r.placed(), "");
}

}  // namespace
}  // namespace palladion::graph
