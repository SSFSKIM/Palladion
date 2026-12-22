// graph-check's wait for room (frame_admit.h) on the trace device: no GPU.
#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "frame_admit.h"
#include "memory_arms.h"
#include "take.h"
#include "palladion/graph/check/keep_awake.h"
#include "palladion/graph/instance.h"
#include "palladion/gpu/trace.h"

namespace palladion::graph::check {
namespace {

constexpr std::uint64_t MiB = 1024 * 1024;
using clock = std::chrono::steady_clock;

double ms_since(clock::time_point t0) { return std::chrono::duration<double, std::milli>(clock::now() - t0).count(); }

// A trace device whose frame budget is `frame` bytes, with its reclaim thread and no idle trim within a test (only
// pressure frees an idle chunk, so the idle buildup below is deterministic). A device at an earlier one's address
// starts with no waits and nothing outstanding.
std::unique_ptr<gpu::trace::TraceDevice> device(std::uint64_t frame) {
  gpu::DeviceOptions o;
  o.budgets.frame = frame;
  o.reclaimIdleMs = 600'000;
  auto td = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore, o);
  (void)takeRoomWaits(td->device());
  return td;
}

gpu::Reservation of(std::uint64_t scratch, std::uint64_t stream, std::uint64_t readback, std::uint64_t textures) {
  gpu::Reservation r;
  r.scratch = scratch, r.stream = stream, r.readback = readback, r.textures = textures;
  return r;
}

// A frame held (a leak): the next admission waits for room that never comes, and fails at the cap, loudly, with the
// pool's figures; it neither hangs nor passes.
TEST(RoomWait, AHeldFrameFailsWithinTheCapWithItsFigures) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  Admitted held = admitWaiting(d, d.frameBudget(), of(16 * MiB, 0, 0, 0), "the held frame");
  ASSERT_TRUE(held.frame) << held.error;
  const auto t0 = clock::now();
  const Admitted a = admitWaiting(d, d.frameBudget(), of(0, 0, 0, 32 * MiB), "the next frame", {},
                                  std::chrono::milliseconds(200));
  const double ms = ms_since(t0);
  EXPECT_FALSE(a.frame);
  EXPECT_GE(ms, 200.0);
  EXPECT_LT(ms, 5000.0) << "the cap did not bound the wait";
  EXPECT_GE(a.waits, 1u);
  for (const char* part : {"the next frame was not served within 200 ms: a frame of 33554432 bytes: ", "limit 33554432",
                           "used 16777216", "held >= used + idle = ", "pending frees ", "obstacle Budget",
                           "ticket 33554432 bytes", " ms of elapsed room-handling time over ",
                           " rounds, a diagnostic, not work time)"})
    EXPECT_NE(a.error.find(part), std::string::npos) << part << " | " << a.error;
  EXPECT_EQ(a.error.find("other frames"), std::string::npos) << "no other frame was named held: " << a.error;
  held.frame->release();
}

// Idle buildup: frames of one kind released, then a frame of another kind at the pool's bound. The admission waits
// (Bound: its batch sends the idle chunks to their free) and loops until it is admitted.
TEST(RoomWait, IdleBuildupWaitsAndPasses) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  Admitted first = admitWaiting(d, d.frameBudget(), of(16 * MiB, 0, 16 * MiB, 0), "the first frame");
  ASSERT_TRUE(first.frame) << first.error;
  EXPECT_EQ(first.waits, 0u);
  first.frame->release();
  first.frame.reset();
  const Admitted next = admitWaiting(d, d.frameBudget(), of(0, 16 * MiB, 0, 16 * MiB), "the next frame");
  ASSERT_TRUE(next.frame) << next.error;
  EXPECT_GE(next.waits, 1u) << "the pool was not at its bound with idle chunks of other kinds";
  next.frame->release();
  const RoomWaits w = takeRoomWaits(d);
  EXPECT_EQ(w.calls, 1u);
  EXPECT_EQ(w.waits, next.waits);
  EXPECT_EQ(w.loan_redos, 0u);
  EXPECT_NE(roomWaitsLine(w).find("[graph-check] room waits "), std::string::npos);
  EXPECT_NE(roomWaitsLine(w).find(" ms of elapsed room-handling time in all (a diagnostic, not work time)"), std::string::npos)
      << roomWaitsLine(w);
}

// A Never fails at once, with its text: a frame larger than the budget can ever hold.
TEST(RoomWait, ANeverFailsAtOnce) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  const auto t0 = clock::now();
  const Admitted a = admitWaiting(d, d.frameBudget(), of(0, 0, 0, 64 * MiB), "the huge frame");
  EXPECT_FALSE(a.frame);
  EXPECT_EQ(a.waits, 0u);
  EXPECT_LT(ms_since(t0), 1000.0);
  EXPECT_NE(a.error.find("the huge frame: a frame of 67108864 bytes was refused for good: "), std::string::npos)
      << a.error;
}

// A timed sample whose admission waited is void and re-taken (take.h): the first take meets the idle buildup and
// waits, the retake takes the chunks it left and does not; and exhaustion is named, with no figure.
TEST(RoomWait, ATimedSampleThatWaitedIsVoidedAndRetaken) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  Admitted first = admitWaiting(d, d.frameBudget(), of(16 * MiB, 0, 16 * MiB, 0), "the first frame");
  ASSERT_TRUE(first.frame) << first.error;
  first.frame->release();
  first.frame.reset();
  std::uint32_t taken = 0;
  const Taken<double> t = take<double>("the timed frame", [&](std::uint64_t& waits) {
    Admitted a = admitWaiting(d, d.frameBudget(), of(0, 16 * MiB, 0, 16 * MiB), "the timed frame");
    waits = a.waits;
    if (a.frame) a.frame->release();
    return Measured<double>::ok(double(100 + ++taken));  // the sample's figure: which take it was
  });
  EXPECT_EQ(t.voided, 1u);
  EXPECT_EQ(taken, 2u);
  ASSERT_TRUE(t.value) << t.error;
  EXPECT_EQ(*t.value, 102.0) << "the waited sample was used";
}

// Every take waiting: the bound runs out by name, and no figure leaves the take.
TEST(RoomWait, ExhaustedRetakesAreNamedAndGiveNoFigure) {
  std::uint32_t takes = 0;
  const Taken<double> t = take<double>("the sample", [&](std::uint64_t& waits) {
    waits = 1, ++takes;
    return Measured<double>::ok(7.0);
  });
  EXPECT_FALSE(t.value) << "a waited figure left the take";
  EXPECT_EQ(takes, 1u + kRetakes);
  EXPECT_EQ(t.voided, 1u + kRetakes);
  EXPECT_EQ(t.error, "the sample: every one of its 4 takes waited for room (the bound of 3 retakes ran out)");
}

// A sample that failed after waiting is no sample to re-take: it returns at once with its own error, and nothing is
// voided (a retake would hide the failure behind a later success).
TEST(RoomWait, AFailedSampleThatWaitedReturnsItsOwnErrorAtOnce) {
  std::uint32_t takes = 0;
  const Taken<double> t = take<double>("the sample", [&](std::uint64_t& waits) {
    waits = 1;
    return ++takes == 1 ? Measured<double>::failed("the first take failed") : Measured<double>::ok(5);
  });
  EXPECT_FALSE(t.value);
  EXPECT_EQ(t.error, "the first take failed");
  EXPECT_EQ(takes, 1u);
  EXPECT_EQ(t.voided, 0u);
}

// A graph timing's timestamps are judged inside its take: missing, pending, reversed or zero-length is a named
// error, never a -1 or a 0 standing in for a figure; and a take failing so enters no vector.
TEST(RoomWait, AGraphTimingWithBadTimestampsFailsByNameAndEntersNoVector) {
  constexpr std::uint64_t kNotYet = ~std::uint64_t(0);
  EXPECT_EQ(stampInterval("g", BracketKind::Work, std::nullopt, 5, kNotYet).error, "g: a timestamp was not answered");
  EXPECT_EQ(stampInterval("g", BracketKind::Work, 5, kNotYet, kNotYet).error, "g: a timestamp is still being checked");
  EXPECT_EQ(stampInterval("g", BracketKind::Work, 9, 9, kNotYet).error, "g: the bracket is zero-length (both 9)");
  EXPECT_EQ(stampInterval("g", BracketKind::Work, 9, 4, kNotYet).error, "g: the timestamps are reversed (9, 4)");
  const Measured<std::uint64_t> good = stampInterval("g", BracketKind::Work, 4, 9, kNotYet);
  ASSERT_TRUE(good.value) << good.error;
  EXPECT_EQ(*good.value, 5u);
  std::vector<double> figures;
  for (const auto& [a, b] : {std::pair<std::uint64_t, std::uint64_t>{4, 9}, {9, 4}}) {
    const Taken<double> t = take<double>("g", [&](std::uint64_t&) {
      const Measured<std::uint64_t> m = stampInterval("g", BracketKind::Work, a, b, kNotYet);
      return m.value ? Measured<double>::ok(double(*m.value)) : Measured<double>::failed(m.error);
    });
    if (t.value) figures.push_back(*t.value);
    else EXPECT_EQ(t.error, "g: the timestamps are reversed (9, 4)");
  }
  EXPECT_EQ(figures, std::vector<double>{5.0}) << "a failed timing entered the vector";
}

// A memory sample is judged inside its take: no timestamps, or other bytes than the first round's, fails by name at
// once, even when the take waited, so no retake hides it.
TEST(RoomWait, AMemoryTakeWithMissingTimestampsFailsByNameAndIsNotRetakenAway) {
  std::uint32_t takes = 0;
  const Taken<memory::Ran> t = take<memory::Ran>("graph-cost mad h16", [&](std::uint64_t& waits) {
    waits = 1;
    memory::Ran r;
    r.ns = ++takes == 1 ? -1 : 50;  // the first take has no timestamps; a retake would have
    return memory::judged(std::move(r), "graph-cost mad h16", std::nullopt);
  });
  EXPECT_FALSE(t.value);
  EXPECT_EQ(t.error, "graph-cost mad h16: no timestamps (no positive interval between them)");
  EXPECT_EQ(takes, 1u);
  memory::Ran other;
  other.ns = 50, other.digest = 2;
  EXPECT_EQ(memory::judged(other, "m", std::uint64_t(1)).error, "m: a round wrote other bytes than the first");
  memory::Ran same = other;
  EXPECT_TRUE(memory::judged(same, "m", std::uint64_t(2)).value);
}

// An execution's side effect (its hand-over) is committed only from the accepted take: a take that waited for room
// gives no figure to the median and commits nothing, as calibrate-filter's executions keep it.
TEST(RoomWait, AWaitedExecutionNeverEntersAMedianAndItsHandoverIsNotCommitted) {
  struct Execution {
    double ns = 0;
    std::uint64_t handover = 0;
  };
  std::vector<double> median;
  std::vector<std::uint64_t> handovers;
  std::uint32_t takes = 0;
  const Taken<Execution> t = take<Execution>("calibrate-filter.x", [&](std::uint64_t& waits) {
    ++takes;
    waits = takes == 1;  // the first execution's frames waited for room
    return Measured<Execution>::ok(Execution{takes == 1 ? 999.0 : 10.0, takes == 1 ? 77u : 3u});
  });
  ASSERT_TRUE(t.value) << t.error;
  median.push_back(t.value->ns);
  handovers.push_back(t.value->handover);
  EXPECT_EQ(t.voided, 1u);
  EXPECT_EQ(median, std::vector<double>{10.0}) << "the waited execution entered the median";
  EXPECT_EQ(handovers, std::vector<std::uint64_t>{3u}) << "the waited execution's hand-over was committed";
}

// One compute pass writing a 256 KiB scratch slot, then a 256 KiB readback slot: on a frame lent a larger idle scratch
// chunk at the pool's bound, the scratch block sits in the loan and the readback chunk is new memory at the bound, so
// the placement is answered OwnEvent(LoansEnd) (N2's model: core_test.cpp,
// Room.AFramesOwnLoanWithABlockInItAnswersLoansEndAndARedoWithoutLoansIsServed, there by a stream region).
gpu::PassGraph loanGraph() {
  gpu::PassGraph g;
  gpu::SlotDecl scratch, readback;
  scratch.memory = gpu::Memory::Scratch, scratch.bytes = 256 * 1024, scratch.key = 1;
  readback.memory = gpu::Memory::Readback, readback.bytes = 256 * 1024, readback.key = 2;
  g.slots = {scratch, readback};
  g.uses = {{0, gpu::Access::Write, gpu::kStageCompute}, {1, gpu::Access::Write, gpu::kStageCompute}};
  gpu::PassDecl p;
  p.kind = gpu::PassKind::Compute, p.firstUse = 0, p.useCount = 2;
  g.passes = {p};
  g.lists = {{0, 1}};
  g.segments = {{0, 1}};
  return g;
}

// The pool at its bound holding one idle 2 MiB scratch chunk (a 2 MiB budget, as N2's model), and a frame of 1 MiB
// scratch admitted into it: lent the 2 MiB chunk, unless `noLoan`.
std::shared_ptr<gpu::Frame> lentFrame(gpu::Device& d, bool noLoan) {
  Admitted x = admitWaiting(d, d.frameBudget(), of(2 * MiB, 0, 0, 0), "the first frame");
  EXPECT_TRUE(x.frame) << x.error;
  if (!x.frame) return nullptr;
  x.frame->release();
  x.frame.reset();
  gpu::Reservation r = of(1 * MiB, 0, 0, 0);
  r.noLoan = noLoan;
  Admitted f = admitWaiting(d, d.frameBudget(), r, "the frame");
  EXPECT_TRUE(f.frame) << f.error;
  return f.frame;
}

void let_go(Recorded& r, std::shared_ptr<gpu::Frame>& frame) {
  if (r.rec && r.rec->state() == gpu::RecordingState::Recording) r.rec->drop();
  r.rec.reset();
  if (frame) frame->release();
  frame.reset();
}

// A fresh frame lent a chunk meets its own loan at record (OwnEvent(LoansEnd)): it ends, is readmitted without loans
// as a new arrival, prepared again, and recorded again, once; the device counts the redo.
TEST(RoomWait, AFreshFramesLoansEndIsRedoneWithoutLoans) {
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
  ASSERT_TRUE(frame);
  ASSERT_EQ(frame->held(), 2 * MiB) << "the frame was not lent the idle chunk";
  const std::shared_ptr<gpu::Frame> keep = frame;  // the ended frame's object stays, so no new one takes its address
  const gpu::Frame* const first = frame.get();
  int prepared = 0;
  const gpu::Frame* seen = nullptr;
  const Readmit again{&d.frameBudget(), of(1 * MiB, 0, 0, 0), nullptr, [&](gpu::Frame& f) {
                        ++prepared;
                        seen = &f;
                      }};
  const gpu::PassGraph g = loanGraph();
  Recorded r = recordWaiting(d, frame, g, {}, {}, "the lent frame", &again);
  ASSERT_TRUE(r.rec) << r.error;
  EXPECT_EQ(r.rec->state(), gpu::RecordingState::Recording);
  EXPECT_EQ(r.redos, 1u);
  EXPECT_EQ(prepared, 1);
  EXPECT_NE(seen, first) << "the ended frame was prepared";
  EXPECT_NE(frame.get(), first) << "the frame recorded on is not the readmitted one";
  EXPECT_LE(frame->held(), frame->reserved()) << "the readmitted frame holds a loan";
  let_go(r, frame);
  const RoomWaits w = takeRoomWaits(d);
  EXPECT_EQ(w.loan_redos, 1u);
  EXPECT_GE(w.calls, 1u);
}

// A frame admitted without loans from the start (recycle_arm's, which a later attempt may continue) records the same
// graph with no redo: it holds no loan to meet.
TEST(RoomWait, AFrameAdmittedWithoutLoansMeetsNoLoansEnd) {
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, true);
  ASSERT_TRUE(frame);
  EXPECT_LE(frame->held(), frame->reserved()) << "a frame admitted with noLoan was lent a chunk";
  const gpu::Frame* const first = frame.get();
  const gpu::PassGraph g = loanGraph();
  Recorded r = recordWaiting(d, frame, g, {}, {}, "the continued frame", nullptr);
  ASSERT_TRUE(r.rec) << r.error;
  EXPECT_EQ(r.redos, 0u);
  EXPECT_EQ(frame.get(), first);
  let_go(r, frame);
  EXPECT_EQ(takeRoomWaits(d).loan_redos, 0u);
}

// A LoansEnd where no readmission is given (a frame admitted with noLoan, which cannot meet it) breaks the layer's
// contract: it fails by name, never redone. A lent frame stands in for the broken layer here.
TEST(RoomWait, ALoansEndWithNoReadmissionIsAContractViolation) {
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
  ASSERT_TRUE(frame);
  const gpu::Frame* const first = frame.get();
  const gpu::PassGraph g = loanGraph();
  Recorded r = recordWaiting(d, frame, g, {}, {}, "the continued frame", nullptr);
  EXPECT_FALSE(r.rec);
  EXPECT_EQ(r.redos, 0u);
  EXPECT_EQ(frame.get(), first) << "the frame was ended";
  EXPECT_NE(r.error.find("the continued frame: CONTRACT VIOLATION: "), std::string::npos) << r.error;
  EXPECT_NE(r.error.find("OwnEvent(LoansEnd)"), std::string::npos) << r.error;
  let_go(r, frame);
}

// One outstanding wait per device: a growth that gave up at its cap is still registered, and any other call on the
// device that starts before it resolves fails by name as a harness defect. Its frame's end resolves it.
TEST(RoomWait, ACallWhileAnotherWaitIsOutstandingIsAHarnessDefect) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  Admitted a = admitWaiting(d, d.frameBudget(), of(16 * MiB, 0, 0, 0), "frame A");
  Admitted b = admitWaiting(d, d.frameBudget(), of(16 * MiB, 0, 0, 0), "frame B");
  ASSERT_TRUE(a.frame && b.frame) << a.error << b.error;
  const Grown g = growWaiting(d, a.frame, 0, 16 * MiB, "frame A's growth", {}, std::chrono::milliseconds(100));
  ASSERT_FALSE(g.granted);
  EXPECT_NE(g.error.find("was not served within 100 ms"), std::string::npos) << g.error;
  const Admitted c = admitWaiting(d, d.frameBudget(), of(1 * MiB, 0, 0, 0), "frame C");
  EXPECT_FALSE(c.frame);
  EXPECT_EQ(c.waits, 0u);
  EXPECT_NE(c.error.find("frame C began while frame A's growth (a growth of 16777216 bytes) is still outstanding"),
            std::string::npos)
      << c.error;
  EXPECT_NE(c.error.find("a harness defect (one outstanding wait per device)"), std::string::npos) << c.error;
  a.frame->release();  // the growth is refused as its frame ends: the device's wait resolved
  a.frame.reset();
  Admitted e = admitWaiting(d, d.frameBudget(), of(1 * MiB, 0, 0, 0), "frame E");
  EXPECT_TRUE(e.frame) << e.error;
  if (e.frame) e.frame->release();
  b.frame->release();
}

// A wait starved by the arm's own other frames: the timeout says so, with the figures, and the held frame stays held.
TEST(RoomWait, AWaitStarvedByTheArmsOtherFramesSaysTheHarnessNeedsMoreBudget) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  Admitted held = admitWaiting(d, d.frameBudget(), of(16 * MiB, 0, 0, 0), "the carried frame");
  ASSERT_TRUE(held.frame) << held.error;
  const auto t0 = clock::now();
  const Admitted a = admitWaiting(d, d.frameBudget(), of(32 * MiB, 0, 0, 0), "the next unit",
                                  HeldOthers{1, held.frame->reserved()}, std::chrono::milliseconds(150));
  EXPECT_LT(ms_since(t0), 5000.0) << "the cap did not bound the wait";
  EXPECT_FALSE(a.frame);
  for (const char* part : {"the arm holds 1 other frames in this root (16777216 bytes) while its request waits: the "
                           "harness needs more budget",
                           "limit 33554432", "used 16777216", " rounds, a diagnostic, not work time)"})
    EXPECT_NE(a.error.find(part), std::string::npos) << part << " | " << a.error;
  EXPECT_EQ(held.frame->reserved(), 16 * MiB) << "the held frame was let go";
  held.frame->release();
}

// An instance of one unit with one Stream slot of `bytes` under `key`, and no CPU work: graph::prepare places the
// region (Frame::stream) and nothing else.
Instance streamInstance(std::uint32_t key, std::uint64_t bytes) {
  Instance inst;
  Unit u;
  gpu::SlotDecl stream;
  stream.memory = gpu::Memory::Stream, stream.bytes = bytes, stream.key = key;
  u.graph.slots = {stream};
  u.slots = {SlotSite{}};
  u.labels.slots = {"the stream slot"};
  inst.works.resize(1);
  inst.units.push_back(std::move(u));
  return inst;
}

// A unit's stream region answered Wait in its preparation (the frame's lent chunk, with no block in it, given back: N2's
// model, core_test.cpp, Room.AFramesOwnLoanWithNoBlockInItIsGivenBackAndTheRequestDecidedAnew) waits for its room and is
// prepared on the same frame.
TEST(RoomWait, AStreamRegionsWaitInPrepareWaitsAndPasses) {
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
  ASSERT_TRUE(frame);
  ASSERT_EQ(frame->held(), 2 * MiB) << "the frame was not lent the idle chunk";
  const gpu::Frame* const first = frame.get();
  const Instance inst = streamInstance(7, 512 * 1024);
  InstanceContext ctx;
  const PrepareUnit unit{&inst, 0, &ctx};
  const Readmit again{&d.frameBudget(), of(1 * MiB, 0, 0, 0), &unit, {}};
  const Prepared p = prepareWaiting(d, frame, unit, "the unit", &again);
  EXPECT_TRUE(p.prepared) << p.error;
  EXPECT_GE(p.waits, 1u) << "the region did not wait";
  EXPECT_EQ(p.redos, 0u);
  EXPECT_EQ(frame.get(), first);
  frame->release();
  const RoomWaits w = takeRoomWaits(d);
  EXPECT_EQ(w.loan_redos, 0u);
  EXPECT_GE(w.waits, 1u);
}

// A unit's stream region answered OwnEvent(LoansEnd) in prepare: the frame's lent chunk holds a block (a kept scratch
// slot of a completed recording, standing in for any block there) and the region needs new memory at the pool's bound.
// The frame ends, is readmitted without loans as a new arrival and prepared again, once.
TEST(RoomWait, AStreamRegionsLoansEndInPrepareIsRedoneWithoutLoans) {
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
  ASSERT_TRUE(frame);
  ASSERT_EQ(frame->held(), 2 * MiB) << "the frame was not lent the idle chunk";
  const std::shared_ptr<gpu::Frame> keep = frame;  // the ended frame's object stays, so no new one takes its address
  const gpu::Frame* const first = frame.get();
  {
    gpu::PassGraph g;
    gpu::SlotDecl scratch;
    scratch.memory = gpu::Memory::Scratch, scratch.bytes = 256 * 1024, scratch.key = 1, scratch.kept = true;
    g.slots = {scratch};
    g.uses = {{0, gpu::Access::Write, gpu::kStageCompute}};
    gpu::PassDecl pass;
    pass.kind = gpu::PassKind::Compute, pass.firstUse = 0, pass.useCount = 1;
    g.passes = {pass};
    g.lists = {{0, 1}};
    g.segments = {{0, 1}};
    Recorded r = recordWaiting(d, frame, g, {}, {}, "the kept slot", nullptr);
    ASSERT_TRUE(r.rec) << r.error;
    gpu::List* l = r.rec->list(0);
    ASSERT_TRUE(l);
    gpu::PassEncoder* e = l->compute(0);
    ASSERT_TRUE(e) << r.rec->refusal();
    e->end();
    ASSERT_TRUE(l->end()) << r.rec->refusal();
    const gpu::SegmentRef ref{r.rec, 0};
    ASSERT_NE(d.submit({&ref, 1}), 0u) << r.rec->refusal();
    td->completeAll();
  }
  ASSERT_EQ(frame->held(), 2 * MiB);
  const Instance inst = streamInstance(7, 512 * 1024);
  InstanceContext ctx;
  const PrepareUnit unit{&inst, 0, &ctx};
  const Readmit again{&d.frameBudget(), of(1 * MiB, 0, 0, 0), &unit, {}};
  const Prepared p = prepareWaiting(d, frame, unit, "the unit", &again);
  EXPECT_TRUE(p.prepared) << p.error;
  EXPECT_EQ(p.redos, 1u);
  EXPECT_NE(frame.get(), first) << "the frame prepared is not the readmitted one";
  EXPECT_LE(frame->held(), frame->reserved()) << "the readmitted frame holds a loan";
  frame->release();
  EXPECT_EQ(takeRoomWaits(d).loan_redos, 1u);
}

// A readmission refused after a LoansEnd (here a Never: a reservation larger than the budget) fails by name with its
// refusal, and leaves the caller the ended frame (released), never a null one: the caller's cleanup runs on it.
TEST(RoomWait, AFailedReadmissionReportsItsRefusalAndLeavesTheEndedFrame) {
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
  ASSERT_TRUE(frame);
  const gpu::Frame* const first = frame.get();
  const Readmit again{&d.frameBudget(), of(4 * MiB, 0, 0, 0), nullptr, {}};
  const gpu::PassGraph g = loanGraph();
  Recorded r = recordWaiting(d, frame, g, {}, {}, "the lent frame", &again);
  EXPECT_FALSE(r.rec);
  EXPECT_EQ(r.redos, 1u);
  EXPECT_NE(r.error.find("the lent frame: the frame ended for its loans (OwnEvent(LoansEnd) at the graph's placement) "
                         "was not readmitted: "),
            std::string::npos)
      << r.error;
  EXPECT_NE(r.error.find("was refused for good"), std::string::npos) << r.error;
  ASSERT_TRUE(frame) << "the caller was left a null frame";
  EXPECT_EQ(frame.get(), first);
  frame->release();  // the caller's cleanup: releasing the ended frame again changes nothing
  frame.reset();
}

// A LoansEnd met past the deadline: the release before the readmission passes the gate, so nothing is released or
// readmitted, the frame stays the caller's as it was, and the timeout is the usual one.
TEST(RoomWait, AReleaseThatCrossesTheDeadlineStopsBeforeReadmission) {
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
  ASSERT_TRUE(frame);
  const gpu::Frame* const first = frame.get();
  const Readmit again{&d.frameBudget(), of(1 * MiB, 0, 0, 0), nullptr, {}};
  std::string e;
  {
    RoomWait w(d, "the unit", std::chrono::milliseconds(1));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    e = redoWithoutLoans(w, frame, &again, "the graph's placement", "its loans");
    EXPECT_EQ(w.redos(), 0u) << "a redo began past the deadline";
  }
  EXPECT_NE(e.find("the unit was not served within 1 ms: the graph's placement, answered OwnEvent(LoansEnd)"),
            std::string::npos)
      << e;
  ASSERT_TRUE(frame);
  EXPECT_EQ(frame.get(), first) << "the frame was ended or replaced";
  gpu::PassGraph g;  // one scratch slot, which the frame's lent chunk holds: it records only on a frame not released
  gpu::SlotDecl scratch;
  scratch.memory = gpu::Memory::Scratch, scratch.bytes = 256 * 1024, scratch.key = 1;
  g.slots = {scratch};
  g.uses = {{0, gpu::Access::Write, gpu::kStageCompute}};
  gpu::PassDecl pass;
  pass.kind = gpu::PassKind::Compute, pass.firstUse = 0, pass.useCount = 1;
  g.passes = {pass};
  g.lists = {{0, 1}};
  g.segments = {{0, 1}};
  Recorded r = recordWaiting(d, frame, g, {}, {}, "the kept frame", nullptr);
  EXPECT_TRUE(r.rec) << "the frame was released past the deadline: " << r.error;
  EXPECT_EQ(takeRoomWaits(d).loan_redos, 0u);
  let_go(r, frame);
}

// A growth granted after the cap (at once by a slow call, or by a done fired after it) is the timeout: a standalone
// growth has no next call to pass the gate, so its grant is judged against the deadline itself.
TEST(RoomWait, AGrowthGrantedAfterTheCapTimesOut) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  Admitted a = admitWaiting(d, d.frameBudget(), of(1 * MiB, 0, 0, 0), "the frame");
  ASSERT_TRUE(a.frame) << a.error;
  {
    RoomWait w(d, "the growth", std::chrono::milliseconds(5));
    const std::string e = w.onGrow(a.frame, 4096, [](auto) {
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      return gpu::Grow::Granted;
    });
    EXPECT_NE(e.find("the growth was not served within 5 ms: a growth of 4096 bytes"), std::string::npos)
        << "a grant at once past the cap was taken: " << e;
  }
  {
    RoomWait w(d, "the growth", std::chrono::milliseconds(5));
    const std::string e = w.onGrow(a.frame, 4096, [](auto fire) {
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      fire(true, {});  // the done, called past the cap, before the wait begins
      return gpu::Grow::Waiting;
    });
    EXPECT_NE(e.find("the growth was not served within 5 ms: a growth of 4096 bytes"), std::string::npos)
        << "a grant by a done past the cap was taken: " << e;
  }
  a.frame->release();
}

// A budget whose every wait is answered at once, as a synchronous whenRoom callback is: the loop of wait and retry
// never blocks, and only the deadline ends it.
class AtOnce final : public gpu::Budget {
 public:
  const std::string& name() const override { return name_; }
  std::uint64_t limit() const override { return 1; }
  std::uint64_t used() const override { return 1; }
  void setLimit(std::uint64_t) override {}
  gpu::Budget* child(std::string, std::uint64_t) override { return nullptr; }
  bool whenRoom(const gpu::RoomTicket&, std::function<void()> fn) override {
    fn();
    return true;
  }

 private:
  std::string name_ = "at once";
};

// The cap is absolute: a ticket answered at once, again and again, still fails at the cap with the timeout's figures,
// and never retries past it.
TEST(RoomWait, ATicketAnsweredAtOnceForeverStillFailsAtTheCap) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  AtOnce b;
  RoomWait w(d, "the retry loop", std::chrono::milliseconds(100));
  const auto t0 = clock::now();
  std::string e;
  std::uint64_t retries = 0;
  while (e.empty() && ms_since(t0) < 5000) e = w.onTicket(b, {}, "a request", nullptr), ++retries;
  EXPECT_NE(e.find("the retry loop was not served within 100 ms: a request"), std::string::npos)
      << "no failure after " << retries << " retries in " << ms_since(t0) << " ms: " << e;
  EXPECT_LT(ms_since(t0), 1000.0) << "it retried past the cap";
  EXPECT_GE(w.rounds(), 2u);
}

// The no-loan state rides with the frame through every stage: a frame readmitted without loans at its preparation
// is marked so, and a LoansEnd on a frame so marked is a contract violation at record, never a second redo, though a
// readmission is offered there. (A frame admitted without loans cannot meet LoansEnd; a lent frame marked stands in
// for the broken layer.)
TEST(RoomWait, ALoansEndAtRecordAfterOneAtPrepareIsAContractViolation) {
  {
    auto td = device(2 * MiB);
    gpu::Device& d = td->device();
    std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
    ASSERT_TRUE(frame);
    EXPECT_FALSE(admittedWithoutLoans(frame));
    {
      gpu::PassGraph g;
      gpu::SlotDecl scratch;
      scratch.memory = gpu::Memory::Scratch, scratch.bytes = 256 * 1024, scratch.key = 1, scratch.kept = true;
      g.slots = {scratch};
      g.uses = {{0, gpu::Access::Write, gpu::kStageCompute}};
      gpu::PassDecl pass;
      pass.kind = gpu::PassKind::Compute, pass.firstUse = 0, pass.useCount = 1;
      g.passes = {pass};
      g.lists = {{0, 1}};
      g.segments = {{0, 1}};
      Recorded r = recordWaiting(d, frame, g, {}, {}, "the kept slot", nullptr);
      ASSERT_TRUE(r.rec) << r.error;
      gpu::List* l = r.rec->list(0);
      ASSERT_TRUE(l);
      gpu::PassEncoder* e = l->compute(0);
      ASSERT_TRUE(e);
      e->end();
      ASSERT_TRUE(l->end());
      const gpu::SegmentRef ref{r.rec, 0};
      ASSERT_NE(d.submit({&ref, 1}), 0u);
      td->completeAll();
    }
    const Instance inst = streamInstance(7, 512 * 1024);
    InstanceContext ctx;
    const PrepareUnit unit{&inst, 0, &ctx};
    const Readmit again{&d.frameBudget(), of(1 * MiB, 0, 0, 0), &unit, {}};
    const Prepared p = prepareWaiting(d, frame, unit, "the unit", &again);
    ASSERT_TRUE(p.prepared) << p.error;
    ASSERT_EQ(p.redos, 1u);
    EXPECT_TRUE(admittedWithoutLoans(frame)) << "the readmitted frame does not carry its no-loan state";
    frame->release();
  }
  auto td = device(2 * MiB);
  gpu::Device& d = td->device();
  std::shared_ptr<gpu::Frame> frame = lentFrame(d, false);
  ASSERT_TRUE(frame);
  markAdmittedWithoutLoans(frame);
  const Readmit again{&d.frameBudget(), of(1 * MiB, 0, 0, 0), nullptr, {}};
  const gpu::PassGraph g = loanGraph();
  Recorded r = recordWaiting(d, frame, g, {}, {}, "the unit", &again);
  EXPECT_FALSE(r.rec);
  EXPECT_EQ(r.redos, 0u) << "a second redo ran";
  EXPECT_NE(r.error.find("the unit: CONTRACT VIOLATION: the graph's placement was answered OwnEvent(LoansEnd) on a "
                         "frame admitted without loans"),
            std::string::npos)
      << r.error;
  frame->release();
}

// The keep-awake filler's admission that waited for room is counted to its timing caller (filler_wall_ns's `waits`),
// so its wall sample is voided, never a median's.
TEST(RoomWait, TheFillersWaitsReachItsTimingCaller) {
  gpu::DeviceOptions o;
  o.budgets.frame = 512 * 1024;
  o.reclaimIdleMs = 600'000;
  auto td = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile, o);
  gpu::Device& d = td->device();
  (void)takeRoomWaits(d);
  Admitted first = admitWaiting(d, d.frameBudget(), of(0, 0, 512 * 1024, 0), "the readback frame");
  ASSERT_TRUE(first.frame) << first.error;
  first.frame->release();  // an idle readback chunk at the pool's bound: the filler's scratch waits for its free
  first.frame.reset();
  gpu::trace::TraceDevice* t = td.get();
  KeepAwake awake(d, [t] { t->completeAll(); });
  ASSERT_GT(awake.rounds(), 0u);
  std::string error;
  std::uint64_t waits = 0;
  awake.filler_wall_ns(error, &waits);
  EXPECT_EQ(error, "");
  EXPECT_GE(waits, 1u) << "the filler's wait was not counted to its caller";
}

// The shared bracket validator names each way a bracket is no measurement: missing, pending, reversed and
// zero-length are four distinct errors, and none of them is a value (a zero, a wrapped difference) standing in.
TEST(Bracket, TheValidatorNamesEachInvalidBracket) {
  constexpr std::uint64_t kNotYet = ~std::uint64_t(0);
  const auto named = [&](std::optional<std::uint64_t> a, std::optional<std::uint64_t> b, const std::string& why,
                         BracketKind kind = BracketKind::Work) {
    const Measured<std::uint64_t> m = stampInterval("the bracket", kind, a, b, kNotYet);
    EXPECT_FALSE(m.value) << why << ": a value stood in (" << (m.value ? std::to_string(*m.value) : "") << ")";
    EXPECT_EQ(m.error, "the bracket: " + why);
  };
  named(std::nullopt, 5, "a timestamp was not answered");
  named(5, std::nullopt, "a timestamp was not answered");
  named(kNotYet, 5, "a timestamp is still being checked");
  named(5, kNotYet, "a timestamp is still being checked");
  named(9, 4, "the timestamps are reversed (9, 4)");
  named(9, 9, "the bracket is zero-length (both 9)");
  // Missing, pending and reversed are named for an empty bracket too.
  named(std::nullopt, 5, "a timestamp was not answered", BracketKind::Empty);
  named(kNotYet, 5, "a timestamp is still being checked", BracketKind::Empty);
  named(9, 4, "the timestamps are reversed (9, 4)", BracketKind::Empty);
  const Measured<std::uint64_t> one = stampInterval("the bracket", BracketKind::Work, 9, 10, kNotYet);
  ASSERT_TRUE(one.value) << one.error;
  EXPECT_EQ(*one.value, 1u);
}

// A zero-length reading is the measurement of a bracket empty by construction (the hand-over, the empty pair) and a
// named error on a bracket of work: the caller states which it holds.
TEST(Bracket, AnEmptyBracketsZeroIsAcceptedAndAWorkBracketsIsNamed) {
  constexpr std::uint64_t kNotYet = ~std::uint64_t(0);
  const Measured<std::uint64_t> empty = stampInterval("the empty pair", BracketKind::Empty, 9, 9, kNotYet);
  ASSERT_TRUE(empty.value) << empty.error;
  EXPECT_EQ(*empty.value, 0u);
  EXPECT_EQ(empty.error, "");
  const Measured<std::uint64_t> work = stampInterval("the work", BracketKind::Work, 9, 9, kNotYet);
  EXPECT_FALSE(work.value);
  EXPECT_EQ(work.error, "the work: the bracket is zero-length (both 9)");
}

// The keep-awake submission pair reads its six brackets through the validator: a stamp the device did not answer, or
// one still pending, is the arm's error by name (its segment and bracket), never answered=false or a zero sum.
TEST(Bracket, TheSubmissionPairNamesAnInvalidBracket) {
  auto td = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile, gpu::DeviceOptions{});
  gpu::trace::TraceDevice* t = td.get();
  KeepAwake awake(td->device(), [t] { t->completeAll(); });
  ASSERT_GT(awake.rounds(), 0u);
  {
    std::string e;
    const SubmissionArm a = awake.submission_arm(true, e);
    ASSERT_EQ(e, "") << "the answering device";
    EXPECT_GT(a.sums.handover_ns, 0u);
    EXPECT_GT(a.sums.work_ns, 0u);
  }
  for (const auto& [held, why] : {std::pair<bool, const char*>{false, "a timestamp was not answered"},
                                  {true, "a timestamp is still being checked"}}) {
    t->timestampChecks(held, !held);
    std::string e;
    const SubmissionArm a = awake.submission_arm(true, e);
    EXPECT_EQ(e, std::string("keep-awake submission pair (separate): segment 0's hand-over bracket: ") + why);
    EXPECT_EQ(a.sums.handover_ns + a.sums.empty_ns + a.sums.work_ns, 0u) << "a sum kept from an invalid arm";
  }
  t->timestampChecks(false, false);
}

// A memory sample whose bracket the validator refused fails its take by the validator's name, not as "no timestamps".
TEST(Bracket, AMemorySampleWithARefusedBracketFailsByTheValidatorsName) {
  memory::Ran r;
  r.interval_error = "its bracket: the bracket is zero-length (both 5)";
  EXPECT_EQ(memory::judged(r, "the form", std::nullopt).error, "the form: its bracket: the bracket is zero-length (both 5)");
}

// salt's first run (dispatch_every) is a cold sample: failed, it names its error; waited for room, it is unavailable
// by name; neither, its wall time. No later run's figure stands in.
TEST(Bracket, AColdSampleThatWaitedOrFailedHasNoFigure) {
  const ColdSample ok = coldSample("run", "", 0, 12.34);
  ASSERT_TRUE(ok.ms);
  EXPECT_EQ(ok.text(), "12.3 ms");
  const ColdSample waited = coldSample("run", "", 2, 12.34);
  EXPECT_FALSE(waited.ms);
  EXPECT_EQ(waited.text(), "unavailable (waited for room)");
  const ColdSample failed = coldSample("run", "boom", 0, 12.34);
  EXPECT_FALSE(failed.ms);
  EXPECT_EQ(failed.text(), "unavailable (failed: run: boom)");
  EXPECT_EQ(coldSample("run", "boom", 3, 12.34).text(), "unavailable (failed: run: boom)") << "the error is named first";
}

}  // namespace
}  // namespace palladion::graph::check
