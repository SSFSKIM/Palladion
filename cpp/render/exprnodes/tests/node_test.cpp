// engine.expr_surface on the trace device (no GPU: nothing a kernel computes is checked here; that is the identity
// harness's, pld-exprnodes-check): both evaluators' registration (D18), the fragment, sizes and CPU work, the pushed
// block and declared uses, the cut (D21), reuse across frames, the counts, and the refusals by name.
#include <gtest/gtest.h>

#include <bit>
#include <set>

#include <bit>
#include <cstring>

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
  EXPECT_EQ(k->exec.modules.size(), 2 + w.pkg->structures().size());
  for (std::size_t i = 2; i < k->exec.modules.size(); ++i)
    EXPECT_EQ(k->exec.modules[i]->id.rfind("exprnodes.kernel.", 0), 0u) << k->exec.modules[i]->id;
  EXPECT_NE(tape->content_hash(), kernel->content_hash());

  for (DeviceClass c : kClasses) {
    SCOPED_TRACE(name(c));
    std::string e;
    auto p = builtin_preset("preview", *tape);
    ASSERT_TRUE(p);
    auto r = resolve_preset(*p, *tape, c, gpu::trace::factsFor(c), &e);
    ASSERT_TRUE(r) << e;
    EXPECT_EQ(r->group(kKind), "tape");
    auto q = builtin_preset("preview", *kernel);
    ASSERT_TRUE(q);
    r = resolve_preset(*q, *kernel, c, gpu::trace::factsFor(c), &e);
    ASSERT_TRUE(r) << e;
    EXPECT_EQ(r->group(kKind), "kernel");
    // A preset whose line names `kernel` against a snapshot without the package's members fails to resolve, by name.
    EXPECT_FALSE(resolve_preset(*q, *tape, c, gpu::trace::factsFor(c), &e));
    EXPECT_NE(e.find("kernel"), std::string::npos) << e;
  }
}

TEST(ExprNode, RecordsTodaysThreePassesWithTheirDeclaredUsesAndPackedStreams) {
  const auto orders = two_orders();
  World w({orders[0], orders[1]});
  for (DeviceClass c : kClasses)
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
      SCOPED_TRACE(std::string(name(c)) + (ev == Evaluator::Tape ? " tape" : " kernel"));
      auto dev = gpu::trace::TraceDevice::running(c);
      std::vector<std::pair<Pass, ExprPush>> seen;
      Options o;
      o.observe = [&](Pass p, const Rect&, const ExprPush& q) { seen.emplace_back(p, q); };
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
      ASSERT_TRUE(prepare(*in.instance, 0, *a.frame, f.ic, &error)) << error;
      // The CPU work packed today's job record and the leaves, then the tape or the constants.
      for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
        const gpu::SlotDecl& sd = u.graph.slots[s];
        if (sd.memory != gpu::Memory::Stream) continue;
        const auto region = a.frame->stream(sd.key, sd.bytes);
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
      const Counters n = f.data->counters();
      EXPECT_EQ(n.tape_evaluations, ev == Evaluator::Tape ? 2u : 0u);
      EXPECT_EQ(n.kernel_evaluations, ev == Evaluator::Kernel ? 2u : 0u);
      EXPECT_GT(n.expr_stream_bytes, 2u * 64u);
      auto rec = dev->record(a.frame, u.graph, u.bindings, u.labels);
      ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
      ASSERT_TRUE(record(*in.instance, 0, *rec, *dev, f.ic, &error)) << error;
      // Uncut: per node, today's dispatches: evaluate one, fix-up and flags two each (the seam beside the main one).
      ASSERT_EQ(seen.size(), 2u * 5u);
      for (const auto& [p, q] : seen) {
        EXPECT_NE(q.job, 0u);
        EXPECT_EQ(q.leaves, q.job + 64);
        EXPECT_NE(q.out, 0u);
        EXPECT_EQ(q.sample_base, 0u);
        EXPECT_EQ(q.step_base, 0u);
        EXPECT_EQ(q.group_base, 0u);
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
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  std::map<std::tuple<int, bool, std::uint32_t, std::uint32_t>, int> seen;
  Options o;
  o.coefficients = finest_fixture(1000);
  o.observe = [&](Pass p, const Rect& r, const ExprPush& q) {
    EXPECT_EQ(r.groups * r.steps, 1u);
    EXPECT_EQ(q.group_base, r.group);
    EXPECT_EQ(q.sample_base, r.group * 64);
    EXPECT_EQ(q.step_base, r.step);
    ++seen[{int(p), r.seam, r.group, r.step}];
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

// A surface held across frames is evaluated once: the second frame reads the first's published product, and sizes
// nothing (no CPU work runs for it).
TEST(ExprNode, AHeldSurfaceIsEvaluatedOnceAcrossFrames) {
  const auto orders = two_orders();
  World w({orders[0]});
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  LocalResolver store(*dev, dev->derivedBudget());
  store.policy = [](const ProductRequest&) { return Answer::Publish; };
  const auto reg = tape_registry();
  std::uint64_t evaluations[2] = {};
  for (int frame = 0; frame < 2; ++frame) {
    FrameSetup f(*dev, reg, w.d, w.pkg, w.res, 1, Answer::Publish, {}, {}, &store);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Products got = run_frame(f);
    ASSERT_TRUE(got.error.empty()) << got.error;
    evaluations[frame] = f.data->counters().tape_evaluations;
  }
  EXPECT_EQ(evaluations[0], 1u);
  EXPECT_EQ(evaluations[1], 0u);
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

// D21: N3's lowering reads the declaration. A fixture row whose whole pass is over dispatch_ns is cut into the fewest
// chunks within it, each recorded as the rectangles it covers; one whose finest chunk is over it is refused on apple_tile
// with a typed DispatchBound naming the evaluate pass, and only reported on vulkan_core.
// A dispatch lasts at least as long as its deepest thread (kDepth): a tape deep enough that one dispatch alone is over
// apple_tile's default bound is refused at its finest chunk by name, under the table's own row; the same surface under
// Kernel, whose depth is cheap, is admitted.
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
  const std::uint64_t former = one + 2 * c.dispatch_ps[int(Pass::Evaluate)];  // three fixed terms, one depth
  std::printf("{\"boundary_tape_operations\": %llu, \"single_ms\": %.3f, \"former_ms\": %.3f, \"totals_ms\": %.3f}\n",
              (unsigned long long)s->tape_operations, double(one) / 1e9, double(former) / 1e9,
              double(estimate_ps(Pass::Evaluate, c, counts, l, 1)) / 1e9);
  ASSERT_LE(one, bound);
  ASSERT_GT(former, bound);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, tape_registry(), w.d, w.pkg, w.res, 1, Answer::Keep, {}, {});
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  EXPECT_TRUE(in.instance) << in.error;
}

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
      for (int p = 0; p < 3; ++p) c.dispatch_ps[p] = 100'000, c.group_ps[p] = 150'000;
      o.coefficients = c;
      std::map<int, std::uint64_t> units;
      o.observe = [&](Pass p, const Rect& r, const ExprPush&) { units[int(p)] += std::uint64_t(r.groups) * r.steps; };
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
    {
      Options o;
      Coefficients c;
      c.name = "over the bound at its finest chunk";
      c.group_ps[0] = 2'000'000;
      o.coefficients = c;
      FrameSetup f(*dev, tape_registry(o), w.d, w.pkg, w.res, 1, Answer::Keep, {}, tuning);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      if (cls == DeviceClass::AppleTile) {
        ASSERT_FALSE(in.instance);
        ASSERT_TRUE(in.refusal);
        EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound) << in.error;
        EXPECT_EQ(in.refusal->pass, 0u);  // the evaluate pass
        EXPECT_EQ(in.refusal->estimate_ps, 2'000'000u);
        EXPECT_EQ(in.refusal->bound_ps, 1'000'000u);
        EXPECT_NE(in.error.find("expr.evaluate"), std::string::npos) << in.error;
      } else {
        ASSERT_TRUE(in.instance) << in.error;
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
  const Products got = run_frame(f);
  ASSERT_TRUE(got.error.empty()) << got.error;
  EXPECT_EQ(f.data->counters().tape_evaluations, 2u);
}

// N3's guard over provisional figures: on apple_tile the plan lists the three expression passes as provisional, and
// no compute pass of the frame without a Cost.
// apple_tile's fix-up and flags rows are Calibrated (cost.cpp): the plan lists evaluate alone as provisional there.
TEST(ExprNode, ThePlanListsOnlyEvaluateAsProvisionalOnAppleTile) {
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
    EXPECT_EQ(provisional, (std::set<std::string>{"expr.evaluate"}));
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
