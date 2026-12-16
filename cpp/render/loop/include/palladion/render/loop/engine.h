// The frame loop's production driver (C12 N4, the frame loop plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md,
// S1, S2, S7, S11, S12): the scheduler core (core.h) run on threads against the layer (gpu.h) and N3's instances
// (graph/instance.h).
//
// Threads, by the core's lanes:
//   - one scheduler thread owns the core under its lock: it takes posted events in order, steps the core on each, and
//     runs the step's Scheduler-lane effects right after it, in order, before the next event;
//   - a pool runs Pool-lane effects (describe, instantiate, retry, prepare, record, submit) in any order;
//   - one thread per stream runs its Stream-lane effects (commit, discard, drain, finish) in order.
// Every callback the layer or a sink makes (onSegment, onDone, onComplete, a room waiter, a growth's answer, a release's
// wake) posts one event and returns (S2: onSegment also judges and rejects, constant work). An event of a submission
// reaches the core only after the core has heard of the submission (its Submitted), and a recording's done only after
// its Recorded, so a callback that runs before the call that caused it returns is one more event in the right place.
//
// Locks, in the order they may be taken: the upload lock (a copy's commit, a submission and a flush, each with the
// bookkeeping and the event that publish it, so a copy's carrier is the submission that carried it), a job's lock (the
// commit check, S7), the core's, the engine's state, a recording's track. The inbox's lock is a leaf. No layer call is
// made under the engine's state lock that can call back into the engine.
//
// Lifetime: every callback posts into the inbox, which callbacks share and which the engine closes when it goes, so a
// late callback (a room waiter, a mark's completion, a consumer's release) is dropped, never run on a destroyed engine.
// Callbacks the layer calls exactly once are counted, and settle() waits for them.
//
// What the engine holds for an attempt (its instances, recordings, context and resolver) goes once the core reports the
// attempt gone; a product generation goes once the store has moved past it (its readers hold it through their
// instances); a position's description goes once the position is committed.
//
// A refused admission's need (gpu.h, "Needs"; the plan's adoption of N2's NeedHandle) is the position's unit's, not the
// attempt's: kept under (round, unit) within its position across the reclaim, a cold unwind (which destroys the
// attempt) and the retry, and presented by that unit's next admission on the budget it was opened on. Never re-keyed
// onto another unit. It goes when the unit is admitted (a served admission consumes it), when the admission answers
// never, when the position ends (committed, which supersedes any newer attempt; cancelled; its job failed or ended),
// and when the position's current attempt has instantiated and has no unit under its key that admits (a need left
// open for nothing would keep the root under pressure). Taken, presented and stored only on the scheduler thread,
// under the engine's state lock.
//
// Stand-ins (the plan's names; each replaced in one place when its owner lands):
//   - standin::FrameContext is regions::FrameContext (S11, #393): the loop holds it per attempt from its start until its
//     last recording completes, and hands InstanceContext::frame its context();
//   - standin::WorkerScope is regions::WorkerScope (S12): opened around each instantiate, retry and prepare, never
//     around record;
//   - no readback hold (R1): a bytes sink gets no bytes (Output::bytes is null), and DiscardHold does nothing;
//   - interim attribution stays the core's (core.h); the engine reads Device::errorCount() when asked.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"
#include "palladion/render/loop/core.h"
#include "palladion/render/loop/sink.h"

namespace palladion::render::loop {

namespace standin {
// regions::FrameContext's names (S11): const fields description, settings, resources, producers; context() is what
// InstanceContext::frame receives, and from() gets the context back from it.
struct FrameContext {
  std::shared_ptr<const void> description;  // shared_ptr<const scene::FrameDescription>
  std::shared_ptr<const void> settings;     // schema::PresetSettingsT
  std::shared_ptr<const void> resources;    // regions::ResourceFn
  std::shared_ptr<const void> producers;    // regions::Producers
  const void* context() const { return this; }
  static const FrameContext* from(const void* c) { return static_cast<const FrameContext*>(c); }
};
// regions::WorkerScope{strips, shapes} (S12): nothing to lease in M1, so it holds nothing.
class WorkerScope {
 public:
  WorkerScope() = default;
  WorkerScope(const WorkerScope&) = delete;
  WorkerScope& operator=(const WorkerScope&) = delete;
};
}  // namespace standin

// What the demand pass makes of one position: its graph, plan and context.
struct Described {
  std::shared_ptr<const standin::FrameContext> context;
  std::shared_ptr<const graph::Graph> graph;
  std::shared_ptr<const graph::Canonical> canonical;
  std::shared_ptr<const graph::Plan> plan;
  std::vector<RangeNeed> ranges;  // resident ranges the position needs (NX9)
  std::uint64_t frameKey = 0;     // the record's join key beside the position
};

// A job's positions, described on a pool thread (the demand pass).
class JobSource {
 public:
  virtual ~JobSource() = default;
  virtual std::shared_ptr<const Described> describe(std::uint32_t stream, std::uint32_t pos) = 0;
};

struct EngineJob {
  JobSpec spec;  // its streams' rings are the sinks'
  std::shared_ptr<JobSource> source;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  std::shared_ptr<const graph::Pipelines> pipelines;
  ir::Hash renderEpoch;
  std::vector<std::shared_ptr<Sink>> sinks;  // per stream
  std::uint64_t estimateNs = 100'000;        // each unit's estimated GPU time until estimates are learned (S6, M2)
};

// One submitted segment, as a test playing the GPU needs it (EngineOptions::onSubmitted).
struct SubmittedSegment {
  AttemptId att = 0;
  JobId job = 0;
  std::uint32_t pos = 0, unit = 0, round = 0, segment = 0;
  bool producer = false;  // its unit publishes a product
  std::shared_ptr<gpu::Recording> recording;
  std::vector<std::uint32_t> readbacks;  // the judged readback slots this segment writes
};

struct EngineOptions {
  Config core;  // frameLimit and residentLimit 0: the device's budgets' limits
  std::uint32_t poolThreads = 3;
  // Nonzero: the pool takes its tasks in an order drawn from this seed (a schedule test's shuffle), not FIFO.
  std::uint64_t shuffleSeed = 0;
  // Called on the submitting thread after each submission is made (tests only).
  std::function<void(gpu::Serial, const std::vector<SubmittedSegment>&)> onSubmitted;
  // A test hook, unset in production: called on a pool thread with each unit an instantiation made (its position, the
  // round it is made for, its index) before the loop reads it. It only raises the unit's reservation (a test world that
  // needs units of given sizes); it changes nothing else of the unit.
  std::function<void(std::uint32_t pos, std::uint32_t round, std::uint32_t unit, graph::Unit&)> onUnit;
  // A test hook, unset in production: called on the scheduler thread with each admission's answer, after the engine has
  // taken it. True cancels the attempt (its position is produced again): a test playing a revocation the engine does
  // not make itself yet (M2's pool-bound fallback, which revokes on the layer's "wait").
  std::function<bool(AttemptId, std::uint32_t round, std::uint32_t unit, const gpu::Admission&)> onAdmission;
};

class Engine {
 public:
  Engine(gpu::Device& device, EngineOptions options);
  // Stops its threads. The owner first lets every job finish and every submission be delivered (settle), so no layer
  // callback reaches a destroyed engine; the engine then lets go of every recording, frame and product it holds.
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  void add(EngineJob job);
  void cancel(JobId job);
  // Blocks until the job finished or failed, at most `bound`; false when the bound passed.
  bool wait(JobId job, std::chrono::milliseconds bound);
  // Blocks until every job added has ended, the core is quiescent (every attempt drained), every counted layer callback
  // has run and the engine's queues are idle, at most `bound`.
  bool settle(std::chrono::milliseconds bound);
  // How a job ended: the core's, or a refusal at add() (a device the engine cannot run jobs on yet: then
  // Failure::Instantiation, by name).
  Failure failure(JobId job);
  std::string failureText(JobId job);
  // Reads the core under its lock.
  void read(const std::function<void(const Core&)>& f) const;
  // What the engine holds now (a test's check that it lets go of what nothing needs).
  struct Holding {
    std::size_t attempts = 0, products = 0, described = 0, frames = 0, needs = 0;
  };
  Holding holding();

 private:
  class Resolver;
  class Capacities;
  struct UnitTrack;
  struct AttRt;
  struct JobRt;
  struct StreamRt;
  struct RangeRt;
  struct HeldNeed {
    gpu::NeedHandle handle;
    gpu::Budget* budget = nullptr;  // the budget it was opened on: presented only there
  };
  using PositionId = std::tuple<JobId, std::uint32_t, std::uint32_t>;  // job, the stream's index in it, position
  using UnitNeeds = std::map<std::pair<std::uint32_t, std::uint32_t>, HeldNeed>;  // by (round, unit)

  struct Inbox;
  void post(Event e);
  std::uint64_t now() const;
  void reclaim();  // on the scheduler thread: drops what gone attempts, passed generations and committed positions held
  // On the scheduler thread, after each step and before its effects run: the needs of ended positions, and of keys no
  // unit of the position's current, accepted instance admits under.
  void dropNeeds();

  void schedulerLoop();
  void poolLoop();
  void streamLoop(StreamRt* s);
  void dispatch(Effect e);
  void execSched(const Effect& e);
  void execPool(const Effect& e);
  void execStream(StreamRt& s, const Effect& e);

  void doInstantiate(const Effect& e, bool retry);
  void doRecord(const Effect& e);
  void doSubmit(const Effect& e);
  void doCommit(StreamRt& s, const Effect& e);
  bool dead(AttemptId att) const;
  Key keyOf(const ir::Hash& h);

  gpu::Device& dev_;
  EngineOptions options_;
  std::chrono::steady_clock::time_point start_;

  mutable std::mutex coreM_;
  mutable std::condition_variable coreCv_;
  Core core_;

  std::shared_ptr<Inbox> inbox_;  // shared with every callback
  std::mutex uploadM_;            // a copy's commit, a submission, a flush: each with its bookkeeping and event
  std::vector<Req> queuedCopies_;  // under uploadM_: committed copies no submission has carried yet
  std::uint64_t carriedGen_ = 0;   // under uploadM_: the pending incident's generation a carrier already took

  std::mutex pM_;
  std::condition_variable pCv_;
  std::deque<Effect> pq_;
  std::uint64_t rng_ = 0;
  bool poolStop_ = false;
  std::uint32_t poolBusy_ = 0;  // under pM_
  std::atomic<std::uint32_t> streamBusy_{0};
  std::uint64_t steps_ = 0;     // the scheduler's, for its reclaim

  std::mutex eM_;  // the engine's state below
  std::map<JobId, std::unique_ptr<JobRt>> jobs_;
  std::vector<std::unique_ptr<StreamRt>> streams_;  // by the core's stream index
  std::map<AttemptId, std::unique_ptr<AttRt>> atts_;
  std::map<FrameId, std::shared_ptr<gpu::Frame>> frames_;
  FrameId nextFrame_ = 0;
  std::map<ir::Hash, Key> keys_;
  std::map<std::pair<Key, std::uint64_t>, std::pair<std::shared_ptr<gpu::Product>, std::vector<std::uint32_t>>> products_;
  std::map<RangeId, std::unique_ptr<RangeRt>> ranges_;
  std::map<PositionId, UnitNeeds> needs_;  // refused units' open needs, by position
  std::vector<JobId> accepted_;  // every job add() took
  std::map<JobId, std::string> refused_;  // jobs add() refused, by name

  std::unique_ptr<Capacities> capacities_;
  graph::FirstChooser chooser_;
  std::atomic<std::uint64_t> attributed_{0};

  std::thread scheduler_;
  std::vector<std::thread> pool_;
};

}  // namespace palladion::render::loop
