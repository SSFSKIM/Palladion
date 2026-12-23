// engine.expr_surface on the trace device (no GPU: nothing a kernel computes is checked here; that is the identity
// harness's, pld-exprnodes-check): both evaluators' registration (D18), the fragment, sizes and CPU work, the pushed
// block and declared uses, the cut (D21), reuse across frames, the counts, and the refusals by name.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <set>

#include <bit>
#include <cstring>
#include <mutex>
#include <thread>
#include <tuple>

#include "fixtures.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/expr/prepass.h"
#include "palladion/render/expr/tape.h"

namespace palladion::render::exprnodes::test {
namespace {

using namespace graph;
using gpu::DeviceClass;

constexpr DeviceClass kClasses[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
const char* name(DeviceClass c) { return c == DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"; }

/// A frame of `cases`, its package opened over them.
struct World {
  Resources res;
  std::shared_ptr<const scene::FrameDescription> d;
  std::shared_ptr<const Package> pkg;
  explicit World(const std::vector<SurfaceCase>& cases) {
    std::vector<scene::Draw3> draws;
    for (const SurfaceCase& c : cases) draws.push_back(kernel_draw(c, res, leaf_count_of(c)));
    d = frame_of(std::move(draws));
    pkg = Package::open(res.fn(), surfaces_of(std::span(&d, 1)));
  }
};

/// The graph passes the expression node recorded in `u`.
std::vector<std::uint32_t> expr_passes(const Unit& u) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t p = 0; p < u.labels.passes.size(); ++p)
    if (u.labels.passes[p].starts_with("engine.expr_surface#")) out.push_back(p);
  return out;
}

TEST(ExprNode, TapeIsRegisteredWithTheEngineAndKernelThroughThePackageHook) {
  const auto orders = two_orders();
  World w({orders[0], orders[1]});
  const auto tape = tape_registry();
  const Implementation* t = tape->implementation(kKind, kTapeImplementation);
  ASSERT_NE(t, nullptr);
  EXPECT_EQ(t->group_id(), "tape");
  EXPECT_EQ(t->classes, (std::vector<DeviceClass>{DeviceClass::AppleTile, DeviceClass::VulkanCore}));
  EXPECT_EQ(t->forms.main, kForm);
  EXPECT_EQ(t->forms.ids, "");
  EXPECT_FALSE(t->exec.regional) << "a Records writer declares no regional";
  for (const auto& m : t->exec.modules) EXPECT_FALSE(m->noContract) << m->id;
  EXPECT_EQ(tape->implementation(kKind, kKernelImplementation), nullptr) << "the engine's snapshot holds no kernels";

  const auto kernel = kernel_registry(w.pkg);
  const Implementation* k = kernel->implementation(kKind, kKernelImplementation);
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->group_id(), "kernel");
  EXPECT_EQ(k->exec.modules.size(), 1 + w.pkg->structures().size());  // the fused module, then the kernels
  for (std::size_t i = 1; i < k->exec.modules.size(); ++i)
    EXPECT_EQ(k->exec.modules[i]->id.rfind("exprnodes.kernel.", 0), 0u) << k->exec.modules[i]->id;
  EXPECT_NE(tape->content_hash(), kernel->content_hash());

  for (DeviceClass c : kClasses) {
    SCOPED_TRACE(name(c));
    std::string e;
    const auto group = [&](const char* preset, const RegistrySnapshot& reg) -> std::string {
      const auto p = builtin_preset(preset, reg);
      if (!p) return "no preset";
      const auto r = resolve_preset(*p, reg, c, gpu::trace::factsFor(c), &e);
      return r ? std::string(r->group(kKind)) : "unresolved";
    };
    EXPECT_EQ(group("preview", *tape), "tape") << e;
    EXPECT_EQ(group("preview", *kernel), "tape") << e;
    EXPECT_EQ(group("master-1080p", *kernel), "kernel") << e;
    // A preset whose evaluator is the kernel fails to resolve against a snapshot without the package's group, by name.
    EXPECT_EQ(group("master-1080p", *tape), "unresolved");
    EXPECT_NE(e.find("kernel"), std::string::npos) << e;
  }
}

// A preset resolves a group for every implemented kind, whatever the scene holds, so a package with no expression
// surface needs a `kernel` group too, or no master preset would resolve for it. Its group has no emitted kernel, is one
// snapshot for every such package, and still refuses a surface by name.
TEST(ExprNode, APackageWithNoSurfaceHasAnEmptyKernelGroupThatEveryBuiltInPresetResolves) {
  World w({two_orders()[0]});
  const auto empty = [&] { return Package::open(w.res.fn(), {}); };
  const auto reg = kernel_registry(empty());
  const Implementation* k = reg->implementation(kKind, kKernelImplementation);
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->group_id(), kKernelGroup);
  EXPECT_EQ(k->exec.modules.size(), 1u) << "the fused module alone";
  EXPECT_EQ(kernel_registry(empty())->content_hash(), reg->content_hash()) << "the same for every such package";
  EXPECT_NE(kernel_registry(w.pkg)->content_hash(), reg->content_hash());
  for (DeviceClass c : kClasses)
    for (const std::string& preset : builtin_preset_names()) {
      SCOPED_TRACE(std::string(name(c)) + ", " + preset);
      std::string e;
      const auto p = builtin_preset(preset, *reg);
      ASSERT_TRUE(p);
      const auto r = resolve_preset(*p, *reg, c, gpu::trace::factsFor(c), &e);
      ASSERT_TRUE(r) << e;
      EXPECT_EQ(r->group(kKind), preset.starts_with("master") ? "kernel" : "tape");
    }
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, reg, w.d, w.pkg, w.res);
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  ASSERT_FALSE(in.instance);
  EXPECT_NE(in.error.find("was not lowered when the package opened"), std::string::npos) << in.error;
}

TEST(ExprNode, RecordsTodaysThreePassesWithTheirDeclaredUsesAndPackedStreams) {
  const auto orders = two_orders();
  World w({orders[0], orders[1]});
  for (DeviceClass c : kClasses)
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
      SCOPED_TRACE(std::string(name(c)) + (ev == Evaluator::Tape ? " tape" : " kernel"));
      auto dev = gpu::trace::TraceDevice::running(c);
      std::vector<std::pair<Pass, Options::Dispatched>> seen;
      Options o;
      o.observe = [&](Pass p, const Options::Dispatched& d) { seen.emplace_back(p, d); };
      FrameSetup f(*dev, ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(w.pkg, o), w.d, w.pkg, w.res);
      ASSERT_TRUE(f.error.empty()) << f.error;
      ASSERT_EQ(f.data->nodes().size(), 2u);
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      ASSERT_EQ(in.instance->units.size(), 1u);
      const Unit& u = in.instance->units[0];
      const auto passes = expr_passes(u);
      ASSERT_EQ(passes.size(), 6u) << in.instance->print();
      for (std::size_t k = 0; k < passes.size(); ++k) {
        const gpu::PassDecl& p = u.graph.passes[passes[k]];
        EXPECT_EQ(p.kind, gpu::PassKind::Compute);
        const bool eval = k % 3 == 0;
        ASSERT_EQ(p.useCount, eval ? 3u : 2u);
        const gpu::UseDecl& in0 = u.graph.uses[p.firstUse];
        EXPECT_EQ(in0.access, gpu::Access::Read);
        EXPECT_EQ(u.graph.slots[in0.slot].memory, gpu::Memory::Stream);
        const gpu::UseDecl& out = u.graph.uses[p.firstUse + p.useCount - 1];
        EXPECT_EQ(out.access, eval ? gpu::Access::Write : gpu::Access::ReadWrite);
        EXPECT_EQ(u.parts[p.firstUse + p.useCount - 1].parts, 0) << "a whole write";
      }
      // The product: the layout's bytes, from the values alone.
      for (std::size_t k = 0; k < 2; ++k) EXPECT_EQ(f.layouts[k].bytes(), streams_layout(24, 16, 1).bytes());
      auto a = dev->admit(dev->frameBudget(), u.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      std::string error;
      regions::ProducerCounts n;
      {
        regions::CounterScope scope(&n);
        ASSERT_TRUE(prepare(*in.instance, 0, *a.frame, f.ic, &error)) << error;
      }
      // The CPU work packed today's job record and the leaves, then the tape or the constants.
      for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
        const gpu::SlotDecl& sd = u.graph.slots[s];
        if (sd.memory != gpu::Memory::Stream) continue;
        const std::span<std::byte> region = a.frame->stream(sd.key, sd.bytes).bytes;
        ASSERT_GE(region.size(), sd.bytes);
        const std::string& label = u.labels.slots[s];
        if (label.find("input") != std::string::npos) {
          ASSERT_EQ(sd.bytes, 64u + 4u * leaf_count_of(orders[0]));
          std::uint32_t job[16];
          std::memcpy(job, region.data(), 64);
          expr::Outputs o2;
          o2.steps = 1, o2.count = 24 * 16, o2.cells = 23 * 15, o2.seam_words = 1;
          EXPECT_EQ(job[expr::abi::kJobCount], 384u);
          EXPECT_EQ(job[expr::abi::kJobMode], expr::abi::kModeGrid);
          EXPECT_EQ(job[expr::abi::kJobGridU], 24u);
          EXPECT_EQ(job[expr::abi::kJobGridV], 16u);
          EXPECT_EQ(job[expr::abi::kJobU0], std::bit_cast<std::uint32_t>(-1.0f));
          EXPECT_EQ(job[expr::abi::kJobSurface], 1u);
          EXPECT_EQ(job[expr::abi::kJobLeafStride], 0u);
          EXPECT_EQ(job[expr::abi::kJobOutA], o2.draw_offset(0) / 4);
          EXPECT_EQ(job[expr::abi::kJobOutB], expr::abi::kNoRegion);
          EXPECT_EQ(job[expr::abi::kJobOutF], o2.flags_offset(0) / 4);
          EXPECT_EQ(job[expr::abi::kJobOutI], o2.index_offset(0) / 4);
          EXPECT_EQ(job[expr::abi::kJobOutS], o2.seam_offset(0) / 4);
          float leaf;
          std::memcpy(&leaf, region.data() + 64, 4);
          EXPECT_EQ(leaf, 0.6f);
        }
      }
      // Counted where the CPU work ran: two evaluations, and every byte written (each region is written whole here).
      std::uint64_t streams = 0;
      for (const gpu::SlotDecl& sd : u.graph.slots) streams += sd.memory == gpu::Memory::Stream ? sd.bytes : 0;
      EXPECT_EQ(n.tape_evaluations, ev == Evaluator::Tape ? 2u : 0u);
      EXPECT_EQ(n.kernel_evaluations, ev == Evaluator::Kernel ? 2u : 0u);
      EXPECT_EQ(n.expr_stream_bytes, streams);
      EXPECT_GT(n.expr_prepare_ns, 0u);
      auto rec = dev->record(a.frame, u.graph, u.bindings, u.labels);
      ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
      ASSERT_TRUE(record(*in.instance, 0, *rec, *dev, f.ic, &error)) << error;
      // Uncut: per node, one fused dispatch a pass over its whole axis (24 x 16: 6 main groups and 1 seam word a step).
      ASSERT_EQ(seen.size(), 2u * 3u);
      for (const auto& [p, d] : seen) {
        const ExprPush& q = d.push;
        EXPECT_TRUE(d.fused);
        EXPECT_NE(q.job, 0u);
        EXPECT_EQ(q.leaves, q.job + 64);
        EXPECT_NE(q.out, 0u);
        EXPECT_EQ(q.unit_base, 0u);
        EXPECT_EQ(q.unit_end, p == Pass::Evaluate ? 6u : 7u);
        EXPECT_EQ(q.units_a_step, p == Pass::Evaluate ? 6u : 7u);
        EXPECT_EQ(q.main_units, 6u);
        EXPECT_EQ(d.x, q.unit_end);
        EXPECT_EQ(d.y, 1u);
        if (p == Pass::Evaluate) EXPECT_NE(q.aux, q.job);
      }
      gpu::Serial last = 0;
      for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
        const gpu::SegmentRef seg{rec, s};
        last = dev->submit({&seg, 1});
        EXPECT_NE(last, 0u) << rec->refusal();
      }
      if (last) EXPECT_EQ(dev->wait(last).outcome, gpu::Outcome::Completed);
      a.frame->release();
    }
}

// The aux region holds what the evaluator reads: the tape (Tape), the hoisted constants (Kernel), by (resource,
// ordered outputs): the two orders of one graph have their own lowerings.
TEST(ExprNode, EachOrderOfOneGraphHasItsOwnLoweringAndAuxiliaryData) {
  const auto orders = two_orders();
  World w({orders[0], orders[1]});
  ASSERT_EQ(w.pkg->surfaces().size(), 2u);
  const Surface& a = w.pkg->surfaces()[0];
  const Surface& b = w.pkg->surfaces()[1];
  EXPECT_EQ(a.key.kernel, b.key.kernel) << "one graph, one resource";
  EXPECT_NE(a.outputs_hash, b.outputs_hash);
  EXPECT_NE(a.tape, b.tape);
  // The hoisted constants are the graph's, the same set in either order; the structure key holds the order, so each
  // order has its own kernel.
  EXPECT_EQ(a.constants, b.constants);
  EXPECT_NE(a.structure, b.structure);
  for (const Surface* s : {&a, &b}) {
    std::string e;
    auto l = expr::lower(orders[0].graph, s->key.outputs, 2, e);
    ASSERT_TRUE(l) << e;
    auto t = expr::compile_tape(*l, e);
    ASSERT_TRUE(t) << e;
    EXPECT_EQ(s->tape, t->words);
    std::vector<std::uint32_t> bits;
    for (float c : l->constants) bits.push_back(std::bit_cast<std::uint32_t>(c));
    EXPECT_EQ(s->constants, bits);
    EXPECT_EQ(s->structure, l->structure);
  }
}

TEST(ExprNode, AForcedCutRecordsEveryWorkgroupOnceAsItsOwnDispatch) {
  SurfaceCase c = seam_surfaces()[9];  // torus 2048 x 16, four steps
  World w({c});
  for (Form form : {Form::Fused, Form::Separate}) {
    SCOPED_TRACE(form == Form::Fused ? "fused" : "separate");
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    std::map<std::tuple<int, bool, std::uint32_t, std::uint32_t>, int> seen;  // pass, seam, group, step
    Options o;
    o.form = form;
    o.coefficients = finest_fixture(1000);
    o.observe = [&](Pass p, const Options::Dispatched& d) {
      EXPECT_EQ(d.x * d.y, 1u);
      if (d.fused) {
        const ExprPush& q = d.push;
        ASSERT_EQ(q.unit_end, q.unit_base + 1);
        const std::uint32_t group = q.unit_base % q.units_a_step;
        const bool seam = group >= q.main_units;
        ++seen[{int(p), seam, seam ? group - q.main_units : group, q.unit_base / q.units_a_step}];
      } else {
        const Rect& r = d.rect;
        EXPECT_EQ(r.groups * r.steps, 1u);
        EXPECT_EQ(d.separate.group_base, r.group);
        EXPECT_EQ(d.separate.sample_base, r.group * 64);
        EXPECT_EQ(d.separate.step_base, r.step);
        ++seen[{int(p), r.seam, r.group, r.step}];
      }
    };
    FrameSetup f(*dev, tape_registry(o), w.d, w.pkg, w.res, 4, Answer::Keep, {}, {{"dispatch_ns", 1000}});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Products got = run_frame(f);
    ASSERT_TRUE(got.error.empty()) << got.error;
    const StreamsLayout l = f.layouts[0];
    ASSERT_EQ(l.steps, 4u);
    const std::uint64_t g = l.count / 64, s = l.seam_words;
    EXPECT_EQ(seen.size(), (g + 2 * (g + s)) * 4);
    for (const auto& [k, n] : seen) EXPECT_EQ(n, 1);
  }
}

// D21 under the fused form: a chunk is one dispatch whose workgroups, unit_base + y kFold + x below unit_end, are its
// units, and every chunk of every pass records exactly its Cost::dispatches (1), on both classes and evaluators: chunks
// that straddle a step's main and seam units and its step boundary (3, 7 and 19 units of a 20-unit step), the whole
// axis uncut, and an axis past kFold on every pass (the fold: x = kFold, y = 2, the second row partly filled). Each
// chunk's one dispatch is read at the encoder and met with N3's count of its record call, and its range is the site's.
// Every (pass, unit) is dispatched once, and the pushed n and g are the layout's.
TEST(ExprNode, EachChunkIsOneDispatchCoveringItsUnitsOnce) {
  auto tor = [](auto u, auto v, auto t, auto) { return torus(u, v, t); };
  struct Case {
    const char* name;
    std::uint32_t u, v, chunk;  // chunk: units a chunk (0: uncut)
  };
  const Case cases[] = {{"48x24 by 3", 48, 24, 3},    {"48x24 by 7", 48, 24, 7}, {"48x24 by 19", 48, 24, 19},
                        {"48x24 uncut", 48, 24, 0},   {"2x1022 by 16", 2, 1022, 16},
                        {"1024x520 uncut (folded)", 1024, 520, 0}};
  for (const Case& k : cases)
    for (DeviceClass cls : kClasses)
      for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
        SCOPED_TRACE(std::string(k.name) + " " + name(cls) + (ev == Evaluator::Tape ? " tape" : " kernel"));
        constexpr std::uint32_t K = 4;
        SurfaceCase c = seam_case("chunks", k.u, k.v, {0, 1, 0, 1}, {0.0f, 0.4f, 1.3f, 2.9f}, tor);
        World w({c});
        const StreamsLayout l = streams_layout(k.u, k.v, K);
        auto dev = gpu::trace::TraceDevice::running(cls);
        Options o;
        Coefficients unit;
        unit.name = "one microsecond a unit";
        // Cut: one microsecond a unit, dispatch_ns the chunk's units in microseconds. Uncut: a picosecond a unit, so no
        // class's default bound cuts the axis.
        for (int p = 0; p < 3; ++p) unit.group_fs[p] = Coefficients::Fs::fs(k.chunk ? 1'000'000'000 : 1'000);
        o.coefficients = unit;
        std::mutex lock;  // the observer and N3's recorded count are told on the recording threads
        std::map<std::pair<int, std::uint32_t>, int> units;  // (pass, unit) -> times dispatched
        std::uint64_t padding = 0;
        std::set<int> folded;  // the passes a dispatch of which folded (y > 1)
        // What the encoder received, per recording thread, since that thread's last counted record call: N3's count
        // is told on the same thread right after the call returns, so the two meet by thread.
        using Call = std::pair<Pass, Options::Dispatched>;
        std::map<std::thread::id, std::vector<Call>> pending;
        o.observe = [&](Pass p, const Options::Dispatched& d) {
          std::lock_guard<std::mutex> g(lock);
          pending[std::this_thread::get_id()].emplace_back(p, d);
          ASSERT_TRUE(d.fused);
          ASSERT_FALSE(d.indirect);
          ASSERT_EQ(d.bytes, sizeof(ExprPush));
          const ExprPush& q = d.push;
          EXPECT_EQ(q.units_a_step, extent(p, l) / K);
          EXPECT_EQ(q.main_units, (l.count + 63) / 64);
          const std::uint32_t n = q.unit_end - q.unit_base;
          EXPECT_EQ(d.x, std::min(n, kFold));
          EXPECT_EQ(d.y, (n + kFold - 1) / kFold);
          EXPECT_EQ(d.z, 1u);
          if (d.y > 1) folded.insert(int(p));
          const std::uint64_t pad = std::uint64_t(d.x) * d.y - n;
          EXPECT_LT(pad, d.x) << "a fold's padding is part of its last row";
          padding += pad;
          for (std::uint32_t y = 0; y < d.y; ++y)
            for (std::uint32_t x = 0; x < d.x; ++x) {
              const std::uint64_t id = std::uint64_t(q.unit_base) + std::uint64_t(y) * kFold + x;
              if (id < q.unit_end) ++units[{int(p), std::uint32_t(id)}];
            }
        };
        std::vector<std::pair<std::string, std::uint64_t>> tuning;
        if (k.chunk) tuning.push_back({"dispatch_ns", std::uint64_t(k.chunk) * 1000});
        FrameSetup f(*dev, ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(w.pkg, o), w.d, w.pkg, w.res, K,
                     Answer::Keep, {}, tuning);
        ASSERT_TRUE(f.error.empty()) << f.error;
        ASSERT_TRUE(f.ic.count_dispatches);
        // Per record call (a pass site, one chunk): N3's count at its counting encoder (instance.cpp, count_dispatches:
        // a direct dispatch of non-zero groups, an indirect one) and the calls the encoder received in it.
        struct Site {
          std::uint32_t unit, pass;
          std::uint64_t n;
          std::vector<Call> calls;
        };
        std::vector<Site> sites;
        f.ic.recorded_dispatches = [&](std::uint32_t u, std::uint32_t pass, std::uint64_t n) {
          std::lock_guard<std::mutex> g(lock);
          auto it = pending.find(std::this_thread::get_id());
          sites.push_back({u, pass, n, it == pending.end() ? std::vector<Call>{} : std::move(it->second)});
          if (it != pending.end()) pending.erase(it);
        };
        std::uint64_t chunks = 0;
        // Per pass, as (begin, end, index, count): the chunks the plan placed (every expression site, counted or not)
        // and the ranges the encoder was handed.
        using Range = std::tuple<std::uint64_t, std::uint64_t, std::uint32_t, std::uint32_t>;
        std::map<int, std::vector<Range>> planned, dispatched;
        const Products got = run_frame(f, [&](const graph::Instance& in, std::uint32_t ui, const gpu::Recording&) {
          std::lock_guard<std::mutex> g(lock);
          for (std::uint32_t q = 0; q < in.units[ui].passes.size(); ++q) {
            if (q >= in.units[ui].labels.passes.size() ||
                !in.units[ui].labels.passes[q].starts_with("engine.expr_surface#"))
              continue;
            const PassSite& s = in.units[ui].passes[q];
            planned[int(s.tmpl)].emplace_back(s.chunk.begin, s.chunk.end, s.chunk.index, s.chunk.count);
          }
          for (const Site& site : sites) {
            if (site.unit != ui) continue;
            const PassSite& s = in.units[ui].passes[site.pass];
            if (!in.units[ui].labels.passes[site.pass].starts_with("engine.expr_surface#")) continue;
            ++chunks;
            const std::string where = in.units[ui].labels.passes[site.pass];
            // N3's rule for a Calibrated row, held here for every chunk: exactly its Cost::dispatches (1).
            EXPECT_EQ(site.n, in.works[s.work].cuts[s.tmpl].dispatches) << where;
            EXPECT_EQ(site.n, 1u) << where;
            // The one call N3 counted is the encoder's one call, at this site, over exactly the site's chunk.
            ASSERT_EQ(site.calls.size(), 1u) << where;
            const auto& [p, d] = site.calls[0];
            EXPECT_EQ(d.site, site.pass) << where;
            EXPECT_EQ(d.chunk, s.chunk) << where;
            const std::uint64_t begin = s.chunk.end ? s.chunk.begin : 0, end = s.chunk.end ? s.chunk.end : extent(p, l);
            EXPECT_EQ(d.push.unit_base, begin) << where;
            EXPECT_EQ(d.push.unit_end, end) << where;
            dispatched[int(p)].emplace_back(d.push.unit_base, d.push.unit_end, s.chunk.index, s.chunk.count);
          }
        });
        ASSERT_TRUE(got.error.empty()) << got.error;
        for (const auto& [t, calls] : pending) EXPECT_TRUE(calls.empty()) << "a dispatch outside a counted record call";
        // The cut asked for happened: per pass, the chunks of `k.chunk` units over its extent, the last one short (N3's
        // lowering: the fewest chunks within the bound, each `most` units but the last), uncut one chunk of it all. The
        // plan's sites and the encoder's dispatches are those chunks one to one.
        for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
          const std::uint64_t e = extent(p, l), c = k.chunk ? k.chunk : e, n = (e + c - 1) / c;
          std::vector<Range> want;
          for (std::uint64_t i = 0; i < n; ++i)
            want.emplace_back(i * c, std::min(e, (i + 1) * c), std::uint32_t(i), std::uint32_t(n));
          std::sort(planned[int(p)].begin(), planned[int(p)].end());
          std::sort(dispatched[int(p)].begin(), dispatched[int(p)].end());
          EXPECT_EQ(planned[int(p)], want) << "pass " << int(p) << ": the plan's chunks are not the cut asked for";
          EXPECT_EQ(dispatched[int(p)], want) << "pass " << int(p) << ": the dispatches are not the plan's chunks";
          if (k.chunk) EXPECT_GT(n, 1u) << "pass " << int(p) << ": a cut case that cuts nothing";
        }
        std::uint64_t whole = 0;
        for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
          whole += extent(p, l);
          for (std::uint32_t id = 0; id < extent(p, l); ++id) {
            const auto it = units.find({int(p), id});
            EXPECT_TRUE(it != units.end() && it->second == 1) << "pass " << int(p) << " unit " << id;
          }
        }
        EXPECT_EQ(units.size(), whole);
        EXPECT_GT(chunks, 0u);
        if (std::string(k.name).find("folded") != std::string::npos) {
          // Every pass folds, with a partly filled second row.
          EXPECT_EQ(folded, (std::set<int>{int(Pass::Evaluate), int(Pass::Fixup), int(Pass::Flags)}));
          EXPECT_GT(padding, 0u);
        } else {
          EXPECT_TRUE(folded.empty());
          EXPECT_EQ(padding, 0u);
        }
      }
}

// A surface held across frames is evaluated once: the second frame reads the first's published product, and sizes
// nothing (no CPU work runs for it).
TEST(ExprNode, AHeldSurfaceIsEvaluatedOnceAcrossFrames) {
  const auto orders = two_orders();
  World w({orders[0]});
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  LocalResolver store(*dev, dev->derivedBudget());
  store.policy = [](const ProductRequest&) { return Answer::Publish; };
  const auto reg = tape_registry();
  for (int frame = 0; frame < 2; ++frame) {
    FrameSetup f(*dev, reg, w.d, w.pkg, w.res, 1, Answer::Publish, {}, {}, &store);
    ASSERT_TRUE(f.error.empty()) << f.error;
    regions::ProducerCounts n;
    regions::CounterScope scope(&n);
    const Products got = run_frame(f);
    ASSERT_TRUE(got.error.empty()) << got.error;
    EXPECT_EQ(n.tape_evaluations, frame == 0 ? 1u : 0u);
    EXPECT_EQ(n.expr_stream_bytes > 0, frame == 0);
    EXPECT_EQ(n.expr_prepare_ns > 0, frame == 0);
  }
}

/// The first error of instantiating a frame of `cases` whose description is `d`, on a trace device.
std::string refusal(const std::shared_ptr<const scene::FrameDescription>& d, const World& w, std::uint32_t steps = 1,
                    std::vector<std::pair<std::string, std::uint64_t>> tuning = {}) {
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, tape_registry(), d, w.pkg, w.res, steps, Answer::Keep, {}, std::move(tuning));
  if (!f.error.empty()) return f.error;
  const Instantiated in = instantiate(f.ic);
  return in.instance ? std::string() : in.error;
}

TEST(ExprNode, ItsRefusalsAreByName) {
  const auto orders = two_orders();
  World w({orders[0]});
  ASSERT_EQ(refusal(w.d, w), "");
  // leaf_steps neither 1 nor the frame's shutter steps.
  {
    SurfaceCase c = orders[0];
    c.leaves = {0.1f, 0.2f, 0.3f};
    World x({c});
    const std::string e = refusal(x.d, x, 2);
    EXPECT_NE(e.find("leaf_steps is 3"), std::string::npos) << e;
  }
  // A grid below 2 x 2.
  {
    SurfaceCase c = orders[0];
    c.v = 1;
    World x({c});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("at least 2 x 2"), std::string::npos) << e;
  }
  // A surface the package did not lower when it opened.
  {
    World x({orders[0]});
    x.pkg = Package::open(x.res.fn(), {});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("was not lowered when the package opened"), std::string::npos) << e;
  }
  // leaf_steps 0 (a leaf block shorter than one step) and past abi.h's steps a dispatch: refused by name in sizes, not
  // as a zero-sized product.
  {
    SurfaceCase c = orders[0];
    ASSERT_GT(leaf_count_of(c), 0u);
    c.leaves.clear();
    World x({c});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("leaf_steps is 0, outside 1 to abi.h's 65535"), std::string::npos) << e;
  }
  {
    SurfaceCase c = orders[0];
    c.u = c.v = 2;
    c.leaves = leaves_at(leaf_count_of(c), std::vector<float>(65536, 0.25f));
    World x({c});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("leaf_steps is 65536, outside 1 to abi.h's 65535"), std::string::npos) << e;
  }
  // A product past slot_bytes_limit.
  {
    const std::string e = refusal(w.d, w, 1, {{"slot_bytes_limit", 4096}});
    EXPECT_NE(e.find("the streams need"), std::string::npos) << e;
  }
}

// A dispatch lasts at least as long as its deepest thread (kDepth): a tape deep enough that one dispatch alone is past
// apple_tile's hard ceiling (hard_dispatch_ns) is refused at its finest chunk by name, under the table's own row; the
// same surface under Kernel, whose depth is cheap, is admitted.
TEST(ExprNode, ADeepTapeIsRefusedAtItsFinestChunk) {
  using E = pe::Builder::E;
  pe::Builder b;
  const E u = b.param(0), v = b.param(1);
  // 20,000 trips of an invariant update: about 40,000 tape instructions a sample, about 34 ms of depth at 850 ns.
  const E z = b.loop(20'000, {u}, [&](E, std::span<const E>) -> std::vector<E> { return {v}; })[0];
  World w({make_case("deep tape", std::move(b), {u.id, v.id, z.id}, 8, 8, {0, 1, 0, 1}, {0.0f})});
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  {
    FrameSetup f(*dev, tape_registry(), w.d, w.pkg, w.res, 1, Answer::Keep, {}, {});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound) << in.error;
    EXPECT_EQ(in.refusal->pass, 0u);  // the evaluate pass
    EXPECT_GT(in.refusal->estimate_ps, in.refusal->bound_ps);
    EXPECT_NE(in.error.find(kKind), std::string::npos) << in.error;
  }
  {
    FrameSetup f(*dev, kernel_registry(w.pkg), w.d, w.pkg, w.res, 1, Answer::Keep, {}, {});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    EXPECT_TRUE(in.instance) << in.error;
  }
}

// The bound holds one dispatch (N3's PassCut::single: one fixed term, one depth): a tape whose one dispatch is under
// apple_tile's default bound is admitted at its finest chunk, though the totals' three fixed terms and three depths
// (and the former charge of three fixed terms and one depth) are over it.
TEST(ExprNode, ATapeUnderTheBoundInOneDispatchIsAdmitted) {
  using E = pe::Builder::E;
  pe::Builder b;
  const E u = b.param(0), v = b.param(1);
  const E z = b.loop(4'450, {u}, [&](E, std::span<const E>) -> std::vector<E> { return {v}; })[0];
  World w({make_case("boundary tape", std::move(b), {u.id, v.id, z.id}, 8, 8, {0, 1, 0, 1}, {0.0f})});
  const Surface* s = w.pkg->find(w.d->scene3->draws[0].kernel.kernel, outputs_hash(w.d->scene3->draws[0].kernel.outputs));
  ASSERT_TRUE(s && s->error.empty());
  const StreamsLayout l = streams_layout(8, 8, 1);
  const Coefficients c = coefficients(DeviceClass::AppleTile, Evaluator::Tape);
  const auto counts = counts_of(l, s->tape_operations);
  const std::uint64_t bound = graph::kAppleTileDispatchNs * 1000;
  const std::uint64_t one = single_ps(Pass::Evaluate, c, counts, l, 1);
  // Three fixed terms, one depth (the fixed term in picoseconds, rounded up).
  const std::uint64_t former = one + 2 * ((c.dispatch_fs[int(Pass::Evaluate)].value() + 999) / 1000);
  std::printf("{\"boundary_tape_operations\": %llu, \"single_ms\": %.3f, \"former_ms\": %.3f, \"totals_ms\": %.3f}\n",
              (unsigned long long)s->tape_operations, double(one) / 1e9, double(former) / 1e9,
              double(estimate_ps(Pass::Evaluate, c, counts, l, 1)) / 1e9);
  ASSERT_LE(one, bound);
  ASSERT_GT(former, bound);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, tape_registry(), w.d, w.pkg, w.res, 1, Answer::Keep, {}, {});
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(in.instance->over_bound_chunks, 0u) << "within the bound, not only under the hard ceiling";
}

// D21: N3's lowering reads the declaration. A fixture row whose whole pass is over dispatch_ns is cut into the fewest
// chunks within it, each recorded as one dispatch of its units; one whose finest chunk is over it is lowered there, a
// unit a chunk, and reported; past apple_tile's hard ceiling it is refused with a typed DispatchBound naming the
// evaluate pass.
TEST(ExprNode, TheLoweringReadsTheDeclaration) {
  const auto orders = two_orders();
  World w({orders[0]});  // 24 x 16, one step: 6 groups, and one seam group
  const StreamsLayout l = streams_layout(24, 16, 1);
  ASSERT_EQ(extent(Pass::Evaluate, l), 6u);
  ASSERT_EQ(extent(Pass::Fixup, l), 7u);
  const std::vector<std::pair<std::string, std::uint64_t>> tuning = {{"dispatch_ns", 1000}};
  for (DeviceClass cls : kClasses) {
    SCOPED_TRACE(name(cls));
    auto dev = gpu::trace::TraceDevice::running(cls);
    {
      // 100 ns a dispatch, 150 ns a unit, and the bound holds one dispatch (N3's PassCut::single: one fixed term):
      // every pass holds 6 units a chunk, so evaluate's 6 units are 1 chunk and fix-up's and flags' 7 are 2 each.
      Options o;
      Coefficients c;
      c.name = "over the bound whole";
      for (int p = 0; p < 3; ++p) c.dispatch_fs[p] = Coefficients::Fs::fs(100'000'000), c.group_fs[p] = Coefficients::Fs::fs(150'000'000);
      o.coefficients = c;
      std::map<int, std::uint64_t> units;
      o.observe = [&](Pass p, const Options::Dispatched& d) { units[int(p)] += d.push.unit_end - d.push.unit_base; };
      FrameSetup f(*dev, tape_registry(o), w.d, w.pkg, w.res, 1, Answer::Keep, {}, tuning);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(expr_passes(in.instance->units[0]).size(), 1u + 2u + 2u) << in.instance->print();
      (void)run_frame(f);
      EXPECT_EQ(units[0], 6u);
      EXPECT_EQ(units[1], 7u);
      EXPECT_EQ(units[2], 7u);
    }
    // One evaluate unit over the bound: under the class's hard ceiling each unit is an over-bound chunk of its own,
    // counted and reported; past the ceiling apple_tile refuses the frame by name, and vulkan_core, which has none, does
    // not.
    const std::uint64_t ceiling_ps = hard_dispatch_ns(DeviceClass::AppleTile) * 1000;
    for (const std::uint64_t unit_ps : {std::uint64_t(2'000'000), ceiling_ps + 1'000'000}) {
      const bool past = unit_ps > ceiling_ps;
      SCOPED_TRACE(past ? "past the ceiling" : "over the bound");
      Options o;
      Coefficients c;
      c.name = "over the bound at its finest chunk";
      c.group_fs[0] = Coefficients::Fs::fs(unit_ps * 1000);
      o.coefficients = c;
      FrameSetup f(*dev, tape_registry(o), w.d, w.pkg, w.res, 1, Answer::Keep, {}, tuning);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      if (past && cls == DeviceClass::AppleTile) {
        ASSERT_FALSE(in.instance);
        ASSERT_TRUE(in.refusal);
        EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound) << in.error;
        EXPECT_EQ(in.refusal->pass, 0u);  // the evaluate pass
        EXPECT_EQ(in.refusal->estimate_ps, unit_ps);
        EXPECT_EQ(in.refusal->bound_ps, ceiling_ps);
        EXPECT_NE(in.error.find("expr.evaluate"), std::string::npos) << in.error;
      } else {
        ASSERT_TRUE(in.instance) << in.error;
        EXPECT_EQ(in.instance->over_bound_chunks, 6u) << "evaluate's six units";
        bool reported = false;
        for (const std::string& r : in.instance->reports) reported |= r.find("expr.evaluate") != std::string::npos;
        EXPECT_TRUE(reported);
      }
    }
  }
}

// Two draws equal but for the sign of a zero in the domain are two nodes (the graph hashes raw bits), each evaluated.
TEST(ExprNode, DrawsDifferingOnlyInASignedZeroAreTwoNodes) {
  SurfaceCase a = two_orders()[0];
  a.domain = {0.0f, -1.0f, 0.0f, 1.0f};
  SurfaceCase b = a;
  b.domain[0] = -0.0f;
  World w({a, b});
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, tape_registry(), w.d, w.pkg, w.res);
  ASSERT_TRUE(f.error.empty()) << f.error;
  ASSERT_EQ(f.data->nodes().size(), 2u);
  EXPECT_NE(std::bit_cast<std::uint32_t>(values_of(f.data->nodes()[0].params).domain[0]),
            std::bit_cast<std::uint32_t>(values_of(f.data->nodes()[1].params).domain[0]));
  regions::ProducerCounts n;
  regions::CounterScope scope(&n);
  const Products got = run_frame(f);
  ASSERT_TRUE(got.error.empty()) << got.error;
  EXPECT_EQ(n.tape_evaluations, 2u);
}

// N3's guard over provisional figures: on apple_tile the plan lists the three expression passes as provisional, and
// no compute pass of the frame without a Cost.
// No row is Calibrated (cost.cpp: sitting 125436's rows were withdrawn with the fused form): the plan lists all three.
TEST(ExprNode, ThePlanListsTheThreePassesAsProvisionalOnAppleTile) {
  World w({two_orders()[0]});
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, ev == Evaluator::Tape ? tape_registry() : kernel_registry(w.pkg), w.d, w.pkg, w.res);
    ASSERT_TRUE(f.error.empty()) << f.error;
    std::set<std::string> provisional;
    for (const ProvisionalCost& c : f.plan->provisional_costs()) {
      EXPECT_FALSE(c.no_cost) << c.implementation << " " << c.name;
      if (!c.no_cost) provisional.insert(c.name);
    }
    EXPECT_EQ(provisional, (std::set<std::string>{"expr.evaluate", "expr.fixup", "expr.flags"}));
  }
}

// N3's check of every declared Cost, on both classes, over the engine's registry with the Tape evaluator and a package's
// with the Kernel evaluator, in both forms: no Calibrated row without its swept ranges, every charged term ranged.
TEST(ExprNode, EveryDeclaredCostPassesN3sCheck) {
  World w({two_orders()[0]});
  for (Form form : {Form::Fused, Form::Separate}) {
    Options o;
    o.form = form;
    for (const auto& reg : {tape_registry(o), kernel_registry(w.pkg, o)})
      for (DeviceClass cls : kClasses) {
        const std::vector<std::string> found = check_declared_costs(*reg, cls);
        std::string all;
        for (const std::string& f : found) all += f + "; ";
        EXPECT_TRUE(found.empty()) << name(cls) << (form == Form::Fused ? " fused: " : " separate: ") << all;
      }
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
