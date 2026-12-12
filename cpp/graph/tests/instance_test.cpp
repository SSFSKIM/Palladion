// The instances (C12 N3, M2): valid pass graphs over every tuning field's sweep, run through the trace backend; L5's
// checks refusing seeded bad implementations; the verdict and the retry; stage 7 in structure; units of two frames
// that read each other.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <map>
#include <set>

#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;
using gpu::Outcome;

constexpr std::uint32_t kC = gpu::kStageCompute;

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

Graph surface_graph(const Registry& r) {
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
    std::function<Graph(const Registry&)> make;
    std::uint32_t steps = 1;
    bool surface = false;
  };
  const std::vector<Case> cases = {
      {false, "test graph of 30", [](const Registry& r) { return built(test_graph(r, 30)); }},
      {false, "three segments", [](const Registry& r) { return three_segments(r); }},
      {false, "shared chain",
       [](const Registry& r) { return chain(r, {{"t.tint_shared", tint(0.2f)}, {"t.pool_shared", seed(3)}}); }},
      {false, "surface", surface_graph, 1, true},
      {true, "today's 2D frame", [](const Registry& r) { return built(today_2d(r)); }},
      {true, "today's 3D frame at 2 steps", [](const Registry& r) { return built(today_3d(r, 2, true, true)); }, 2},
      {false, "a window of 1",
       [](const Registry& r) { return built(temporal_frame(r, 4, 1, SceneFrames{0, 10})); }},
      {true, "today's 3D frame at 2 steps under a denoiser's window of 1",
       [](const Registry& r) { return built(today_3d_window(r, 2, 4, 1, SceneFrames{0, 10})); }, 2},
  };
  std::size_t runs = 0;
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : cases) {
      World w(c.standins, cls);
      w.width = w.height = 160;  // a 64 KiB slot limit cuts the encode's output and the view's pool into parts
      const Graph g = c.make(w.r);
      for (const TuningField* field : w.r.tuning_fields())
        for (std::uint64_t v : field->sweep) {
          const ResolvedPreset pr = w.preset({{field->name, v}}, c.steps);
          const Planned p = plan_of(g, pr, w.r);
          ASSERT_TRUE(p.plan) << c.name << " " << field->name << "=" << v << ": " << p.error;
          for (Answer a : {Answer::Keep, Answer::Publish}) {
            const std::string where = std::string(c.name) + ", " + field->name + "=" + std::to_string(v) + ", " +
                                      name(a) + (cls == DeviceClass::AppleTile ? ", apple_tile" : ", vulkan_core");
            FixedResolver res(w.td->device(), a);
            InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
            if (c.surface) ctx.surfaces = w.td->surfaces(gpu::Format::RGBA8Unorm, w.width, w.height, 1);
            const Instantiated in = instantiate(ctx);
            ASSERT_TRUE(in.instance) << where << ": " << in.error;
            for (const Unit& u : in.instance->units) EXPECT_EQ(gpu::validate(u.graph, u.labels), "") << where;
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
  EXPECT_GT(runs, 600u);
}

// ---- L5's checks refuse ---------------------------------------------------------------------------------------

/// The error of instantiating fill -> tint -> offset -> encode with t.tint's implementation replaced.
std::string with_tint(std::function<Fragment(std::span<const NodeShape>, const PlanContext&)> plan,
                      std::function<Sizes(const SizeContext&)> sizes = {}) {
  ExecOptions o;
  o.replace = [&](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, plan);
    i.exec.sizes = sizes;
    return i;
  };
  World w(false, DeviceClass::VulkanCore, o);
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(w.r, {{"t.tint", tint(0.1f)}, {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  if (!p.plan) return "lowering: " + p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  return in.instance ? std::string() : in.error;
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

// ---- The verdict and the retry -----------------------------------------------------------------------------------

const char* const kFill = "t.fill#0.t.rgba16.rgba";
const char* const kTint = "t.tint#1.t.rgba16.rgba";
const char* const kPoolB = "t.pool#2.t.rgba16.rgba";
const char* const kStack = "t.stack#3.t.rgba16.rgba";
const char* const kEncode = "t.encode#5.t.readback8.bytes";

TEST(Verdict, AnOverflowPrivateToTheFrameCarriesOnlyWhatWasWrittenBeforeIt) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = three_segments(w.r);
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units[0];
  ASSERT_EQ(u.graph.segments.size(), 3u) << in.instance->print();
  ASSERT_EQ(u.judged.size(), 2u);
  // Kept: written before the overflow's segment (fill, tint), in it (pool B's product, the stack), after it (the root).
  for (const char* k : {kFill, kTint, kPoolB, kStack, kEncode}) {
    const std::int64_t s = slot_of(u, k);
    ASSERT_GE(s, 0) << k;
    EXPECT_TRUE(u.graph.slots[std::size_t(s)].kept) << k;
  }
  const JudgedSegment& second = u.judged[1].segment == 1 ? u.judged[1] : u.judged[0];
  ASSERT_EQ(second.segment, 1u);

  Runner run(*w.td);
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (seg == 1) run.words(rec, second.readbacks[0], {1024, 500});
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  const Verdict& v = out[0][1].verdict;
  EXPECT_TRUE(v.retry);
  EXPECT_FALSE(v.reject);  // the frame publishes nothing
  ASSERT_EQ(v.count, 1u);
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
  EXPECT_EQ(r.graph.slots[std::size_t(pool)].bytes, 1524u);
  EXPECT_EQ(rt.instance->demands.size(), 1u);

  // The layer accepts every carried declaration, on the same frame.
  const std::shared_ptr<gpu::Frame> frame = run.frames[0];
  run.before = nullptr;
  const std::vector<UnitOutcome> again = run.run(*rt.instance, ctx, &e);
  ASSERT_EQ(again.size(), 1u) << e;
  EXPECT_EQ(all_completed(again), "");
  EXPECT_EQ(run.frames[0], frame);
}

TEST(Verdict, AProducersOverflowIsRejectedAndItsHostIsProducedAgain) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(w.r, {{"t.pool_shared", seed(1)}, {"t.offset", amount(0.5f)}});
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
    if (ui == 0 && seg == 0) run.words(rec, producer.judged[0].readbacks[0], {1024, 1});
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
    const Graph g = three_segments(w.r);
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

TEST(Stage7, AnOverflowedFrameIsNotGivenAndItsRetryWritesTheSameSurface) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = surface_graph(w.r);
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
    if (seg == u.judged[0].segment) run.words(rec, u.judged[0].readbacks[0], {1024, 64});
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
Graph frame_reading(const Registry& r, float mine, float theirs, std::int32_t offset) {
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
      const Graph g = which == 0 ? frame_reading(w.r, 0.1f, 0.2f, +1) : frame_reading(w.r, 0.2f, 0.1f, -1);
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
  const Graph ga = frame_reading(w.r, 0.1f, 0.2f, +1), gb = frame_reading(w.r, 0.2f, 0.1f, -1);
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
  const Graph g = frame_reading(w.r, 0.1f, 0.2f, +1);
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
}

TEST(Reads, AReadOfAProductNothingProducedIsRefusedByNameBeforeRecording) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = frame_reading(w.r, 0.1f, 0.2f, +1);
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
  const Graph g = frame_reading(w.r, 0.1f, 0.2f, -1);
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
  const Graph g = built(temporal_frame(w.r, 4, 1, SceneFrames{0, 10}));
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
  const Graph g = chain(w.r, {{"t.tint_shared", tint(0.2f)}, {"t.tint_shared", tint(0.4f)}, {"t.blur", amount(1)}});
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
    GraphBuilder b(w.r);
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
    g = built(today_3d(w.r, 1, false, false));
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

  const Graph gi = built(today_3d(s.w.r, 1, true, false));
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
  const Graph g = chain(w.r, {{"t.tint_shared", tint(0.2f)}, {"t.pool", seed(1)}, {"t.pool_shared", seed(2)},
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
    if (ui == pu && seg == jb->segment) run.words(rec, jb->readbacks[0], {1024, 1});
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
    if (ui == pu && seg == producer.judged[0].segment) run.words(rec, producer.judged[0].readbacks[1], {2000, 2000});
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

TEST(Reads, AStoredProductOfAnotherDescriptionIsRefusedByName) {
  // Every frame's extent is the preset's output size, which the preset key holds, so a product of one key is at this
  // frame's extent. One the store gives at another extent, format or kind is refused by name before recording,
  // whether read or published into.
  World w;  // 64x64
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(w.r, {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}});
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

}  // namespace
}  // namespace palladion::graph
