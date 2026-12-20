// graph-check's wait for room (frame_admit.h) on the trace device: no GPU.
#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <string>

#include "frame_admit.h"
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
                           "ticket 33554432 bytes", " rounds)"})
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

// A timed sample whose admission waited is void and re-taken: the first sample meets the idle buildup and waits, the
// retake takes the chunks it left and does not.
TEST(RoomWait, ATimedSampleThatWaitedIsVoidedAndRetaken) {
  auto td = device(32 * MiB);
  gpu::Device& d = td->device();
  Admitted first = admitWaiting(d, d.frameBudget(), of(16 * MiB, 0, 16 * MiB, 0), "the first frame");
  ASSERT_TRUE(first.frame) << first.error;
  first.frame->release();
  first.frame.reset();
  std::uint32_t taken = 0, voided = 0;
  const double ns = unwaitedSample<double>(
      [&](std::uint64_t& waits) {
        Admitted a = admitWaiting(d, d.frameBudget(), of(0, 16 * MiB, 0, 16 * MiB), "the timed frame");
        waits = a.waits;
        if (a.frame) a.frame->release();
        return double(100 + ++taken);  // the sample's figure: which take it was
      },
      -1, voided);
  EXPECT_EQ(voided, 1u);
  EXPECT_EQ(taken, 2u);
  EXPECT_EQ(ns, 102.0) << "the waited sample was used";
  // Every take waiting: no figure at all, never a waited one.
  std::uint32_t all = 0;
  EXPECT_EQ(unwaitedSample<double>([](std::uint64_t& waits) { return waits = 1, 7.0; }, -1, all), -1.0);
  EXPECT_EQ(all, 4u);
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
                           "limit 33554432", "used 16777216", " rounds)"})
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

}  // namespace
}  // namespace palladion::graph::check
