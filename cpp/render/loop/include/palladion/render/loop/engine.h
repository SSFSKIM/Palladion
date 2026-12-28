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
// instances); a position's description goes once the position is committed. What a job was added with (its source,
// sinks, registry, preset and pipelines) and its streams' threads go once the job has ended, however it ended, and no
// attempt or output hold of it is left. A thread of the engine's own (the reaper) joins and destroys them, outside
// every lock, since a source or a sink can be slow to destroy. The job's failure and text stay the core's to answer.
//
// The output (S2, S7): the hook of the segment holding an output root's last write takes the readback hold of that
// root's Readback slot (Recording::holdReadback) and keeps it with the attempt's unit; the commit hands it to the
// stream's sink (Output::bytes) and drops it when the sink's commit returns; DiscardHold (a position never committed: a
// revoked, superseded or stopped attempt) drops it on the stream's thread. Holds are dropped outside every engine lock,
// never in a hook. A hold outlives its frame's release: its chunk stays charged, so Released tells the core that charge
// and HoldReleased, once the holds are dropped, that it came back (S4). A hold refused for good (Never: not a readback
// slot readable there, a slot its frame keeps, a frame finished) fails the job by name at once (Failure::HoldRefused);
// any other refusal (OwnEvent: ReadsInHook, or AHolderEnds) is told to the core, which goes cold and admits the unit
// without a loan, once a position. A sink's failed I/O fails the job by name (Failure::Sink) and refuses every later
// commit check of the job.
//
// What is stored (S3). A frame publishes a product only where another frame is known to want it: an edit job's, since
// the next edit of the same frame reads it; a master job's when another described position not yet committed asks for
// the same key, or a position kept that key not long ago. Not what lies under another stored product alone, wherever it is
// wanted, unless it was last kept under a different one. Everything else is kept: drawn into the frame's own slots, where
// views are recycled and scratch is shared, and gone with the frame. What a position chose holds for its later
// attempts, so a replay has the units it had, unless the store has the key by then. A key the store holds or an attempt
// is making is read, whatever the job. A product of a form that is for later (graph::Form::for_later), such as a sum that
// more is added to, is stored though nobody wants it yet, but for one that the position itself goes on from. After its job was stopped
// no described position wants the last one either, and it leaves as others do. A product the store has no room for takes the place of those nothing pins,
// before it is asked for and no more of them than it needs: first what is for later and has one after it, stored and trusted,
// that was made from it, also where the frame that asks could want it; then what no described position wants, then the rest, each
// least recently used first, and never what its own frame may still ask for. Where that makes no room, and nothing in
// flight could make it, it is kept rather than waited for. Two limits override the choice: a product that would take
// what one frame pins past the derived budget is kept, and a master's frame that its budget, or the
// device in one allocation, can never give because of what it keeps is made again with everything published.
//
// The frame's data and the worker's scratch (S11, S12). The loop holds an attempt's regions::FrameContext from its start
// until its last recording completes, retries included, and hands InstanceContext::frame its context(); a producer gets
// it back with FrameContext::from. Each pool thread owns one strip builder and one shape cache for its life, and the
// loop opens a regions::WorkerScope over them around each describe, instantiate, retry and prepare, never around record.
// Each has a builder of 2D coverage too, but that one frame of an edit at a time is made by a builder with every processor.
//
// Attribution is the interim one, the core's (core.h); the engine reads Device::errorCount() when asked.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"
#include "palladion/render/loop/core.h"
#include "palladion/render/loop/estimates.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/loop/sink.h"
#include "palladion/render/regions/context.h"

namespace palladion::render::loop {

// What the demand pass makes of one position: its graph, plan and context.
struct Described {
  // The data of the graph's contexts (graph.h), the frame's own first, each with its own settings. None: no node reads any. Null: of
  // a context that only the frames beside it have.
  std::vector<std::shared_ptr<const regions::FrameContext>> contexts;
  // Of the graph's nodes that are made from another description than the frame's (graph::InstanceContext::node_frame), by
  // hash.
  std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>> others;
  // By context, the data of the frames beside it whose nodes are in the graph, by their offset (graph/neighbours.h). A context is a
  // frame's own first picture or a view that it shows, by that frame's count; one beside it may show more than it does.
  std::vector<std::map<std::int32_t, std::shared_ptr<const regions::FrameContext>>> neighbours;
  std::shared_ptr<const graph::Graph> graph;
  std::shared_ptr<const graph::Canonical> canonical;
  std::shared_ptr<const graph::Plan> plan;
  // What it was lowered for, where that is not the job's: the same groups of implementations, and the same size.
  std::shared_ptr<const graph::ResolvedPreset> preset;
  // What the position reads from resident memory: one set, of this engine's store (Engine::residents()); null: nothing.
  std::shared_ptr<const ResidentSet> residents;
  // Whose frames' buffer sizes it starts from and teaches: its scene by a name that an edit leaves as it is, so that an
  // edit's first picture starts from what the one before needed. A frame of several scenes' pictures names them all, one to a
  // line, and starts from the largest of theirs. Frames of no name share theirs. Two scenes of one name
  // cost each other at most a frame drawn twice, or memory for a while: a size is in no picture and no key.
  std::string sizedAs;
  std::uint64_t frameKey = 0;     // the record's join key beside the position
  std::string name;               // the position to a person, where a refusal of its resident set says it: "scene frame 42"
  // Not empty: the source could not describe the position, for this reason, and nothing else here is read. The job ends
  // at once as Failure::Instantiation, "position N: <reason>", with no retry; earlier positions not yet committed are
  // dropped with it.
  std::string refusal;
  bool fault = false;  // the refusal is an error in the source, and not something the position asks for (Engine::faulted)
};

// A job's positions, described on a pool thread (the demand pass).
class JobSource {
 public:
  virtual ~JobSource() = default;
  // An exception it throws, or a null return, is a refusal of the position (Described::refusal).
  virtual std::shared_ptr<const Described> describe(std::uint32_t stream, std::uint32_t pos) = 0;
  // How many equal frames in a row the position stands for: it is described and drawn once, and put out that many times. 0,
  // where the stream's sink reads bytes: it is made for what it leaves in the store, and nobody is shown it.
  // The same answer for the whole job, from any thread, and it throws nothing. Only a proof that nothing drawn changes
  // over the whole of them (scene::OpenedScene::runs), or an equal key at every one of them, makes a run, never equal
  // keys at its ends alone.
  virtual std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const {
    (void)stream, (void)pos;
    return 1;
  }
  // The words that a position's frame has for who asked for it (graph::kToldPoint), once it is committed, on the stream's thread and
  // in the positions' order; and before the core hears of the commit, so a source that has more to ask for (Engine::extend)
  // does it before its stream runs dry. No words: its frame had none.
  virtual void told(std::uint32_t stream, std::uint32_t pos, std::span<const std::byte> words) { (void)stream, (void)pos, (void)words; }
};

// The pool's threads when nobody names a count: the CPUs this process may run on, less one each for the scheduler, the
// device's completion thread and a stream's delivery, and never fewer than 3.
std::uint32_t defaultPoolThreads(std::uint32_t cpus);
std::uint32_t usableCpus();
// A stream's window when its job names none: a frame for each of the pool's threads and three more, for those on the GPU
// and on their way out, shared by the job's streams, never below 4. The pool so has work while the oldest frames finish.
// More frames begun would all be ahead of what the GPU can take, each holding its memory, and where they read each
// other's products they stand in each other's way. On a Mac twice the threads, until the narrower one is timed there.
std::uint32_t defaultWindow(std::uint32_t threads, std::size_t streams);

struct EngineJob {
  // Its streams' rings are the sinks'. Window 0, which it is unless named: defaultWindow for the engine's pool.
  JobSpec spec = [] {
    JobSpec s;
    s.window = 0;
    return s;
  }();
  std::shared_ptr<JobSource> source;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  // They may still be being made (graph::Pipelines::begin): a frame waits for its own, before it takes any room, and one
  // that the device refuses ends the job by name when a frame needs it.
  std::shared_ptr<const graph::Pipelines> pipelines;
  ir::Hash renderEpoch;
  std::vector<std::shared_ptr<Sink>> sinks;  // per stream
  std::uint64_t estimateNs = 0;  // each unit's estimated GPU time, fixed (a test's); 0: learned per (plan, extent) (S6)
};

// What Engine::extend tells of a stream.
struct StreamMore {
  std::uint32_t positions = 0;  // in all, never fewer than before
  bool last = false;            // no more will come
  std::vector<std::uint32_t> starts = {};  // of the new ones (StreamSpec::starts)
};

// One submitted segment, as a test playing the GPU needs it (EngineOptions::onSubmitted).
struct SubmittedSegment {
  AttemptId att = 0;
  JobId job = 0;
  std::uint32_t pos = 0, unit = 0, round = 0, segment = 0;
  bool producer = false;  // its unit is made for one product; else it is the frame's own, which may publish some too
  bool ahead = false;     // of what makes products ahead of the frame at `pos` (StreamSpec::makesFor), and no picture
  std::shared_ptr<gpu::Recording> recording;
  std::vector<std::uint32_t> readbacks;  // the judged readback slots this segment writes
};

struct EngineOptions {
  Config core;  // frameLimit and residentLimit 0: the device's budgets' limits
  // 0: defaultPoolThreads of this machine. Each thread keeps its own strip builder and its own cache of decoded shapes.
  std::uint32_t poolThreads = 0;
  // Config::firstAlone: a wide window doesn't delay a job's first frame. Off for tests whose positions begin together.
  bool narrowStart = true;
  // Config::mastersAhead: the other master submissions that may be outstanding when one is granted, whatever T_q says.
  // Config::editQuietNs stays 0: a minute of it after each edit cost a master beside an author 5% and more, and the
  // authors' pictures came no sooner.
  std::uint32_t mastersAhead = 1;
  // Nonzero: the pool takes its tasks in an order drawn from this seed (a schedule test's shuffle), not FIFO.
  std::uint64_t shuffleSeed = 0;
  // S5's load guard: core.loadCeiling (hundredths of the one-minute load) when set, else PALLADION_LOAD_CEILING from the
  // process's environment (which only tools/env gives the daemon); while one is set, the load is sampled this often on
  // a thread of the engine's (0: never; a test injects samples with sampleLoad).
  std::uint32_t loadSampleMs = 1000;
  // Told when the guard begins to hold the master jobs back, and when it lets them go on, with the load that decided it: on
  // the scheduler's thread, so it returns at once.
  std::function<void(bool held, double load)> onLoadGuard;
  // Every product is published, whatever else wants it.
  bool publishAll = false;
  // An edit's frame writes what it publishes in its own unit (graph::Resolution::own_unit), so its views share scratch
  // with it and with each other; false: each has a unit of its own, and scratch of its own. A master's
  // frame does so with the products of which it makes many (graph::Form::together); its others are read by frames that
  // would then wait for the whole of it.
  bool hostProducts = true;
  // A job of several frames makes the products of forms that ask for it (graph::Form::ahead) ahead of them. Not an edit's, whose
  // one picture makes what it reads in its own unit.
  bool makeAhead = true;
  // Tests only: the GPU time that the estimates learn of a submission, at most, in place of what passed until its completion.
  std::uint64_t tookNs = 0;
  // Tests only: resident ranges are written through staging copies, as where the device maps no resident memory.
  bool stageResident = false;
  // The percent more than an earlier frame needed that a later one asks for (0: none), so that one which needs a little
  // more is not drawn twice. A frame that its room to spare would keep from being made is made without it.
  std::uint32_t capacityMargin = 12;
  // Called on the submitting thread after each submission is made (tests only).
  std::function<void(gpu::Serial, const std::vector<SubmittedSegment>&)> onSubmitted;
  // Tests only: the slots of a unit of an attempt's round that hold its output (whose readback holds the hook takes),
  // in place of the production rule (each Output root's Readback product slot). A test names a slot no frame keeps, or
  // one that is no Readback slot (a hold refused for good).
  std::function<std::vector<std::uint32_t>(AttemptId att, std::uint32_t round, const graph::Unit&)> outputSlots;
  // Tests only: the slot whose hold is taken in place of the one the production rule chose for the sink's layout (a slot
  // no frame keeps, holding the same bytes).
  std::function<std::uint32_t(const graph::Unit&, std::uint32_t chosen)> heldSlotOf;
  // Tests only: told, at record, the output slots of each unit of an attempt's round that has any (the GPU a test plays
  // writes the output there).
  std::function<void(AttemptId att, std::uint32_t round, const std::vector<std::uint32_t>& slots)> onOutputSlots;
  // Tests only: true answers that position's hold in that round as the layer's OwnEvent(ReadsInHook), without asking the
  // layer (which refuses so only over a lent chunk larger than its charge, in a budget without room for the rest);
  // `noLoan`: its frame was admitted without a loan.
  std::function<bool(std::uint32_t pos, std::uint32_t round, bool noLoan)> refuseHold;
  // Tests only: true gives the first try of that position no room in any pool whose size is learned, so it overflows.
  std::function<bool(std::uint32_t pos)> startSmall;
  // Tests only: told on the completion thread that what a unit of that position made is about to be thrown away. Nobody
  // knows it before this returns.
  std::function<void(std::uint32_t pos)> onReject;
  // Tests only: true refuses that unit's preparation before it asks its frame for anything.
  std::function<bool(JobId, AttemptId, const graph::Unit&)> refusePrepare;
  // Tests only: told of each instance made, on the thread that made it, before the core hears of it. One with
  // graph::Instance::only makes products ahead of the frame at `pos`.
  std::function<void(JobId, std::uint32_t pos, bool retry, const graph::Instance&)> onInstance;
  // Tests and measurements only: changes a frame's context before its first instance is made of it, such as to have each
  // of its dispatches timed (graph::InstanceContext::time_each_dispatch).
  std::function<void(graph::InstanceContext&)> onContext;
  // Tests only: told as a position is laid out ahead of its attempt, on the thread that does it: true before, false after.
  std::function<void(JobId, std::uint32_t pos, bool begins)> onLayout;
};

class Capacities;
class Residents;

class Engine {
 public:
  Engine(gpu::Device& device, EngineOptions options);
  // Stops its threads. The owner first lets every job finish and every submission be delivered (settle), so no layer
  // callback reaches a destroyed engine; the engine then lets go of every recording, frame and product it holds.
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // The device's resident store, which lives as long as the engine (a source may keep it longer, and ask no more of it).
  std::shared_ptr<ResidentStore> residents() const;
  // Lets go of every resident range that no position in line names and no attempt holds: for memory something outside the
  // loop needs, or an engine with nothing to do. The memory is back at the device once settle() returns true. What a
  // later frame needs of it is loaded again.
  void letGoResidents();
  // The same for all that the engine keeps between jobs: the products nobody reads too. No job may be running.
  void letGoIdle();
  // The jobs added since the last call were one request of the caller's, which ended. The engine has room in the product store
  // for the next one soon, on a thread of its own: a full store would make that one's every frame wait for frees.
  void requestEnded();

  // The pipelines that a position of `job` would use and that its set has not made: what it asks for once it has its turn,
  // but for what depends on what other frames made or needed. It is described for that, on this thread, which may be any.
  // It takes nothing from the frames that run, and the job may be one that is never added. Nothing where it can't be told.
  std::vector<gpu::Pipeline*> unmade(const EngineJob& job, std::uint32_t pos) const;

  void add(EngineJob job);
  // More of an open stream of the job (StreamSpec::open; `stream` counts within it). The source answers for each
  // position from here on. A stream that has drawn all it has holds nothing but what its sink does, and ends once it is
  // told of the last. Nothing on a job that has ended. Any thread.
  void extend(JobId job, std::uint32_t stream, StreamMore more);
  void cancel(JobId job);
  // A load sample, as the sampler takes one (getloadavg's one-minute figure): tests inject them.
  void sampleLoad(double oneMinute);
  // Blocks until the job finished or failed, at most `bound`; false when the bound passed.
  bool wait(JobId job, std::chrono::milliseconds bound);
  // Blocks until every job added has ended and been let go of (its source and sinks destroyed, its streams' threads
  // joined: wait() does not wait for that), the core is quiescent (every attempt drained), every counted layer callback
  // has run and the engine's queues are idle, at most `bound`.
  bool settle(std::chrono::milliseconds bound);
  // The same of one job, whatever others do: it has ended, its attempts are drained (so an error of theirs is counted by
  // now), and it is let go of.
  bool settle(JobId job, std::chrono::milliseconds bound);
  // How a job ended: the core's, or a refusal at add() (a device the engine cannot run jobs on yet: then
  // Failure::Instantiation, by name).
  Failure failure(JobId job);
  std::string failureText(JobId job);
  // Where a frame of the job waits for memory that other programs hold (Config::othersForNs).
  std::optional<Core::OthersWait> othersWait(JobId job) const;
  // How much of what a description makes for later (graph::Form::for_later) is there to go on from, `now`: how many products were
  // made, each from the one before, up to the last one that is stored and trusted; 0: none is. A store lets the older ones of a chain
  // go first, so a description that ends before those that are left finds none. `ever`: how far the chain was asked for so far, by any
  // description, however short this one is: whoever wants to know what is there asks with one as long as that. Of several chains, the least.
  // `preset`, `registry`, `epoch`: its job's. For a source whose positions leave such products to the next one (frames() is 0):
  // of a job that was stopped and is asked for again, those before that one have nothing left to make. Any thread.
  struct Standing { std::uint32_t now = 0, ever = 0; };
  Standing standing(const Described& d, const graph::ResolvedPreset& preset, const graph::RegistrySnapshot& registry, const ir::Hash& epoch) const;
  // Whether an error of the kind that can end a job as Impossible or Instantiation came up in it: an answer the layer's
  // contract rules out, state the engine should have had, or a source or a loader that threw. Where none did, what the job
  // asked for is what ended it, and another renderer may well draw it.
  bool faulted(JobId job) const;
  // The position of its first stream that ended the job, where one did: what a source over several scenes tells them by.
  std::optional<std::uint32_t> failedAt(JobId job);
  // Reads the core under its lock.
  void read(const std::function<void(const Core&)>& f) const;
  // What the engine holds now (a test's check that it lets go of what nothing needs).
  struct Holding {
    std::size_t attempts = 0, products = 0, described = 0, frames = 0;
    std::size_t holds = 0;      // readback holds kept for outputs not yet committed or discarded
    std::size_t discarded = 0;  // readback holds dropped by DiscardHold so far (outputs never committed)
    std::uint64_t passedLooked = 0;  // generations the reclaims have looked for among the products, all in all
    std::size_t jobs = 0, streamThreads = 0;  // jobs not yet let go of; threads of streams not yet joined
  };
  Holding holding();
  // Where a unit's record step goes: the placement call (gpu::Device::record) against the encoding (graph::record), and
  // the placement token's contentions (two placement calls on one frame at once; none by the core's order). And before
  // it the unit's CPU work, which writes what its passes read (graph::Instance's prepare).
  struct RecordTimes {
    std::uint64_t units = 0, placeNs = 0, encodeNs = 0, contended = 0, writeNs = 0;
  };
  RecordTimes recordTimes() const;
  // Products a position of this job made though another position had kept them (counted once a position and product):
  // that position not yet committed when this one asked, or committed. What keeping costs in repeated drawing, as far
  // back as the engine remembers kept products.
  struct KeptAsks {
    std::uint64_t live = 0, gone = 0;
  };
  KeptAsks keptAsks(JobId job) const;
  // The pool's threads: the option's, or what the engine chose for this machine.
  std::uint32_t poolThreads() const { return std::uint32_t(pool_.size()); }
  // How many unit shapes S6's estimates have learned from completions.
  std::size_t learnedShapes();

 private:
  friend struct EngineTestPeer;  // the trace tests' seam (tests/trace_test.cpp), outside the production interface
  void fault(JobId job);
  void faultOf(const Effect& e);
  // Product subscriptions still waiting for a callback or detachment.
  std::uint64_t productTicketsOutstanding() const { return productTickets_->registered - productTickets_->called - productTickets_->detached; }
  // Called on the stream thread after a commit's check and before its answer is posted, with the position, the attempt
  // and the check's result (a schedule that puts a core event between the check and the answer). Set before the first
  // job is added.
  std::function<void(std::uint32_t, AttemptId, CommitResult)> onCommitChecked_;
  // Called on the dropping thread after each readback hold of an attempt is dropped, with the holds of that frame left:
  // the layer's figure then, before the core hears of any of them. Set before the first job is added.
  std::function<void(AttemptId, std::size_t)> onHoldDropped_;
  class Resolver;
  class ViewsChooser;
  struct InSource;
  struct UnitTrack;
  // The product conformance driver runs the same worker synchronously;
  // no thread or scheduler can race a forced resolver interleaving.
  struct ProductProbe {
    std::function<void(Key)> before;
    std::function<void(Key, std::uint64_t, const graph::Resolution&, const ProductWalk&, const gpu::RoomTicket&)> after;
    std::function<void(const Event&)> posted;
    std::shared_ptr<gpu::ResidentRange> resident;  // a release deliberately later than engine teardown
  };
  Engine(gpu::Device&, EngineOptions, ProductProbe*);
  using HashedKeys = std::vector<std::pair<ir::Hash, Key>>;  // by hash
  void seedJob(EngineJob, std::uint32_t, std::shared_ptr<const Described>, HashedKeys wants = {});
  bool takePosted(Event&);
  ProductProbe* productProbe_ = nullptr;
  // A position of any job, by the core's stream index.
  using Where = std::tuple<JobId, std::uint32_t, std::uint32_t>;
  struct AttRt;
  struct JobRt;
  struct StreamRt;

  struct Inbox;
  class LettingGo;
  void post(Event e);
  // Testing: a thread is held up for `post` after each event it posts, a recording's for `letGo` before it lets go, and one
  // that gave memory back for `room` before it says so to who waits for it.
  void slowThreads(std::chrono::microseconds post, std::chrono::microseconds letGo, std::chrono::microseconds room = {});
  std::uint64_t now() const;
  // On the scheduler thread: what gone attempts, passed generations and committed positions held goes to the pool, which
  // destroys it: that costs what the scene does, and the scheduler has every frame to serve.
  void reclaim();
  void reapLoop();
  void reapDue();           // something an ended job may have waited for is gone: the reaper looks again
  void reapJob(JobId job);  // on the reaper's thread: lets go of an ended job, unless something of it is left

  void schedulerLoop();
  void readCharge(Event& e);
  void learnTiming(const Event& e);
  void learnFits(const Event& e);
  void learnSettled(const Event& e);
  Estimates::Key estimateKey(const std::shared_ptr<const graph::Plan>& plan, const graph::Instance& inst,
                             std::uint32_t unit);
  std::uint64_t planHash(const std::shared_ptr<const graph::Plan>& plan);  // under estM_
  void poolLoop();
  void streamLoop(StreamRt* s);
  void dispatch(Effect e);
  void execSched(const Effect& e);
  void execPool(const Effect& e);
  struct Ahead {
    JobId job = 0;
    std::uint32_t stream = 0, pos = 0;
  };
  // Has the nodes of a described position do the CPU work that they keep in its frame's data, so that its instance is made
  // quickly once it may have an attempt. It claims, pins and asks for nothing, and what it finds wrong is the attempt's to say.
  void layOut(const Ahead& a);
  void dropAhead(JobId job);  // what a stopped job still has to lay out
  // What an instance of the description is made from, but for what an attempt adds.
  graph::InstanceContext contextOf(const EngineJob& job, const Described& d) const;
  void execStream(StreamRt& s, const Effect& e);

  void doLoad(const Effect& e);
  void doInstantiate(const Effect& e, bool retry);
  // The pipelines a new instance's frame needs and its job's set has not made yet.
  struct Unmade {
    std::shared_ptr<const graph::Pipelines> of;
    std::vector<gpu::Pipeline*> pipelines;
    bool edit = false;  // somebody sits before the frame
  };
  gpu::RoomTicket buildInstance(const Effect& e, bool retry, Event& answer, Unmade& unmade);
  void doRecord(const Effect& e);
  bool remakeForRecord(const Effect&, Event&);
  std::uint64_t growthFor(const graph::Unit& unit, gpu::Frame& frame);
  std::uint64_t chargeOf(const gpu::Reservation&) const;
  // What a frame's units are charged together: what each has of its own, and beside it their shares of the queue's memory,
  // the largest of each kind, since they use one chunk in turn (sharingOne).
  struct Asks {
    std::uint64_t own = 0, shared = 0;
    std::uint64_t whole() const { return own + shared; }
  };
  Asks asksOf(const graph::Instance& frame) const;
  // Makes a fresh attempt's instance with the most views a pass that fit the job's memory, or with one view where a
  // refusal ends the job (the plan, "The composite's views per pass").
  struct Chosen {
    std::function<void()> undo;  // under eM_: set where memory cost it views, which its shape then keeps
  };
  graph::Instantiated makeWithViews(const Effect& e, const graph::InstanceContext& ctx, Resolver&, const Described& desc,
                                    std::uint64_t estimate, Chosen& chosen);
  // Whether the frame budget can give one frame of the job this much, once edits are gone, and the device each of the
  // chunks it is made of; `times`: that many such frames at once.
  bool fitsAFrame(const graph::Instance& frame, JobId job, std::uint32_t times = 1) const;
  // ... and what the system leaves the frames now (gpu::Budget::bound).
  bool fitsNow(const graph::Instance& frame, JobId job) const;
  // Whether what keeps the frame's unit from hosting is over once what it reads is trusted, and it doesn't fit as it is.
  bool fitsLater(const graph::Instance& frame, JobId job, const Resolver&) const;
  // Instantiates; again, with every product hosted that may be, where the frame doesn't fit as it is.
  static graph::Instantiated sharingOne(graph::Instantiated made, const std::vector<std::shared_ptr<gpu::Frame>>& carried = {});
  graph::Instantiated instantiate(const Effect& e, const graph::InstanceContext& ctx, Resolver&);
  // Whether as many such frames as the job needs at once fit the room its class can always count on. `gpuNs` is the time
  // of one, 0 while nothing has measured it.
  bool fitsItsFrames(const Asks& need, std::uint64_t gpuNs, JobId job, const Asks* ahead = nullptr) const;  // `ahead`: beside as many such, that make products ahead of them
  // Event::enough, for a job whose frames take the GPU so long (0: not known). Under eM_.
  struct AtOnce {
    std::uint32_t frames = 0, packs = 0;  // and of what makes products ahead of so many
  };
  static AtOnce enoughFrames(std::uint64_t gpuNs, const JobRt& job);
  void worked(const Effect& e, std::uint64_t ns);  // a pool thread's time for one position
  void registerPlacement(Req req, gpu::RoomTicket ticket = {}, bool product = false);  // empty to recheck
  static bool reclaimFreed(const gpu::Reclaimed&);  // whether this step returned non-speculative memory
  // What is over and waits to be destroyed, outside every lock. Its memory is on its way back, so whoever finds no room
  // takes it from the queue and destroys it (takeOver), and no wait is judged past it (settleOver). It is counted from
  // the take to its end, by job too: a job is let go of after everything its attempts held.
  struct Over {
    std::vector<std::unique_ptr<AttRt>> attempts;
    std::vector<std::shared_ptr<gpu::Product>> products;  // out of the store
    std::vector<std::pair<JobId, std::shared_ptr<const Described>>> described;
    std::size_t size() const { return attempts.size() + products.size() + described.size(); }
    Over();  // these where AttRt is whole
    ~Over();
    Over(Over&&) noexcept;
    Over& operator=(Over&&) noexcept;
  };
  Over takeGone();  // under coreM_ and eM_: the attempts whose instances the core is done with
  Over takeOver();  // ... and everything queued. The caller destroys either
  void destroy(Over o);
  void settleOver();  // the scheduler: returns once nothing taken out is left to destroy
  // Under coreM_ and eM_: what the store can give up for `bytes` more of a frame of position `at`. The products it may
  // take out now, taken out if they are enough (the caller destroys them outside both locks); and whether it could be
  // enough once other frames let go of theirs. `ahead`: for no frame yet, so only what no described position wants, and as
  // much of it as there is.
  struct Room {
    Over out;
    bool later = false;
  };
  Room makeRoom(std::uint64_t bytes, const Where& at, bool ahead = false);
  // Under coreM_ and eM_: takes out of `keys` what is for later (Want::chain) and has one after it among them, stored and trusted.
  void leaveLast(std::vector<Key>& keys) const;
  void makeRoomAhead();  // on the reaper's thread: what is missing of a quarter of the store, free for the next request
  // Under both locks, for the walk of `asks`: if the products that are larger than they have to be, of `among` or of all,
  // would give `bytes` made again, and a frame like the stream's last has the memory to make them, they leave (Stored::leaves).
  void leaveLarger(AttemptId asks, std::uint64_t bytes, const std::set<std::pair<Key, std::uint64_t>>* among = nullptr);
  void learnLarger(const Event& e);
  void evictProducts();  // Device pressure: retire store-only generations before the layer's reclaim
  void doSubmit(const Effect& e);
  void doCommit(StreamRt& s, const Effect& e);
  // One output slot of a unit: the segment of its last write, the slot, and the output's node (one output in every
  // round of the attempt, whose slot can move).
  struct OutputSlot {
    std::uint32_t segment = 0, slot = 0, node = 0;
  };
  // The slots of unit `u` (of a position described by `d`) holding its output in the layout its sink reads.
  std::vector<OutputSlot> outputSlots(const Described* d, BytesLayout layout, const graph::Unit& u, AttemptId att,
                                      std::uint32_t round) const;
  // A readback hold of an output.
  struct Held {
    std::unique_ptr<gpu::ReadbackHold> hold;
    std::uint32_t round = 0, unit = 0, node = 0;
  };
  // What the layer keeps charged for them: each distinct chunk's charge once (gpu.h, ReadbackHold).
  static std::uint64_t chargeOf(const std::vector<Held>& holds);
  // What an attempt keeps for its output of one frame, out of its units' tracks: from the frame's release, or from a
  // take (below), until the holds are dropped. `holds` is the taker's alone once taken; the rest is under eM_.
  struct Kept {
    JobId job = 0;
    FrameId frame = 0;
    std::vector<Held> holds;
    std::size_t count = 0;     // the holds it was made with
    std::uint64_t charge = 0;
    bool announced = false;    // its charge went out with the frame's Released: HoldReleased gives it back
    bool taken = false;        // by the commit or DiscardHold, which drops it
  };
  using KeptSet = std::vector<std::shared_ptr<Kept>>;
  // Under eM_: gives the attempt's surface to its consumer, if `frame` finished it.
  void giveSurfaces(AttRt& a, FrameId frame);
  // Under eM_: moves the holds of an attempt's units into kept_, one record a frame (all, or one frame's).
  void keepHolds(AttemptId att, AttRt& a, std::optional<FrameId> frame = {});
  KeptSet takeHolds(AttemptId att);
  std::vector<std::byte> takeTold(AttRt& a);  // under eM_
  // Drops what was taken, outside every lock, then tells the core the charge that came back.
  void dropHolds(AttemptId att, KeptSet kept);
  // A job's failure by name from outside the core (a sink's failed I/O, a refused description): no later commit check of
  // it passes.
  void failJob(JobId job, Failure f, const std::string& text) { failJob(job, f, text, nullptr); }
  void failJob(JobId job, Failure f, const std::string& text, const Effect* at);  // `at`: of the position it is about
  // ... because a node's own code threw in this attempt, which is a fault (faulted). Of an attempt already dead it is
  // neither: the attempt's answer is dropped, and the job goes on with what replaced it.
  void failThrown(AttemptId att, const std::string& text);
  // A position to a person, by its description's name where it has one: "position 40 (b.pldscene, scene frame 3)".
  std::string placeOf(JobId job, std::uint32_t stream, std::uint32_t pos) const;
  Core::Turn frameOf(std::uint32_t stream, std::uint32_t pos) const;  // Core::turnOf
  bool dead(AttemptId att) const;
  bool stopped(JobId job);  // its commits are refused from now on
  Key keyOf(const ir::Hash& h);
  std::vector<Key> keysOf(std::span<const ir::Hash>);  // under one taking of the lock
  // Under eM_: whether the attempt keeps a product that is neither stored nor being made. `fits`: publishing it leaves
  // what the frame pins within the derived budget. A lone picture publishes: an author's next edit may change what is drawn
  // over it alone. A frame of several does so where another wants the product, or asked for it before; but not where the
  // product lies under one that it publishes and is wanted under that one alone, since who finds that reads nothing below.
  bool keeps(const AttRt& a, Key key, const graph::ProductRequest& r, bool fits);
  // The choice alone, where publishing it fits: whether it is kept, and whether for lying under one that is stored.
  std::pair<bool, bool> choose(const AttRt& a, Key key, const graph::ProductRequest& r);
  // Under eM_: whether the frame's unit may write a product the attempt publishes (EngineOptions::hostProducts).
  bool mayHost(const AttRt& a, Key key, bool permitted = false) const;
  void dropWants(JobRt& j, const Where& at);  // under eM_
  void mayAsk(JobRt& j, std::size_t products);  // under eM_: sets the job's `asks`
  void trimKept();                              // under eM_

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
  // The pool's tasks: an edit's and every submit, which go first, then a master's, each in order of arrival, but a task
  // goes before those of later frames of its stream. A submit is short, its order was settled before it was queued, and
  // an edit can be waiting for a master's.
  std::deque<Effect> pq_[2];
  bool poolEmpty() const { return pq_[0].empty() && pq_[1].empty() && over_.empty() && ahead_.empty(); }  // under pM_
  std::uint64_t rng_ = 0;
  bool poolStop_ = false;
  std::uint32_t poolSize_ = 0;  // set before the threads start
  std::uint32_t poolBusy_ = 0;  // under pM_
  // One thread kept for the edits (under pM_): while an edit job is live, and for the edit reserve's linger after the
  // last one, one of them takes no master's task but a submit. A pool of one keeps none back.
  std::uint32_t masters_ = 0;   // threads inside a master's task, a submit not counted
  std::uint32_t edits_ = 0;     // live edit jobs
  std::uint64_t dueNs_ = 0;  // Core::dueNs after the last step; the scheduler's own
  std::chrono::steady_clock::time_point keptUntil_{};
  bool keptForEdits() const;
  bool masterMayRun() const;
  void editEnded();
  // Under pM_: after the edits' tasks and before the masters'. A backlog of more batches than threads goes first, so an
  // edit that keeps every thread busy holds what a window needs and not what the whole job has drawn.
  std::deque<Over> over_;
  // Under pM_: positions to lay out while they wait for the start before them, taken when there is nothing else to do. One
  // takes as long as many tasks, so a thread is left free for what comes meanwhile, the start's tasks above all; a pool of
  // one takes none.
  std::deque<Ahead> ahead_;
  bool mayLayOut() const;
  std::atomic<std::uint32_t> streamBusy_{0};
  std::uint64_t steps_ = 0;     // the scheduler's, for its reclaim

  mutable std::mutex eM_;  // the engine's state below
  std::map<JobId, std::unique_ptr<JobRt>> jobs_;
  std::vector<std::unique_ptr<StreamRt>> streams_;  // by the core's stream index
  std::map<AttemptId, std::unique_ptr<AttRt>> atts_;
  std::map<FrameId, std::shared_ptr<gpu::Frame>> frames_;
  FrameId nextFrame_ = 0;
  std::map<ir::Hash, Key> keys_;
  struct Stored {
    std::shared_ptr<gpu::Product> product;
    std::vector<std::uint32_t> split;  // its publisher's
    std::uint64_t charge = 0;          // on the derived budget
    std::uint64_t used = 0;            // when it was last answered, by useClock_
    std::vector<std::weak_ptr<gpu::Product>> names;  // whose structures its own name (graph::ProductRequest::names)
    // It is right and larger than it has to be (graph::Verdict::smaller), and by how much, once somebody has asked for it
    // since. It goes before others of its kind. Where the store has no room and such products made again would give it,
    // nobody more reads it (`leaves`): it goes with its last reader, and the next to ask makes it at the size it needs.
    bool larger = false, leaves = false;
    std::uint64_t less = 0;
    void sizeNow(std::uint64_t bytes) {  // as somebody asks for it: what it would be charged if it were made for them
      if (larger) less = charge - std::min(charge, bytes);
    }
  };
  std::map<std::pair<Key, std::uint64_t>, Stored> products_;
  std::uint64_t useClock_ = 0;
  std::uint64_t passedLooked_ = 0;
  struct Want {
    Where at;
    Key over = 0;  // the nearest product that every reader of this one there is under; 0: none
    // Of a form that is for later: the first of those that it was made from one after another, or itself, and how many they are.
    Key chain = 0;
    std::uint32_t before = 0;
  };
  std::multimap<Key, Want> wants_;  // the products each described position not yet committed can ask for
  // Products kept of late and who kept them, oldest first: as many as this, or twice what the live jobs' whole windows can
  // ask for, whichever is more, so a product held across frames is found again when its next position asks. By what the
  // windows can hold and not what is described at the time, or a film whose descriptions come late would draw more. Not as
  // long as a shot: a second render of it would then publish every view.
  static constexpr std::size_t kKeptBefore = 64;
  std::size_t windowAsks_ = 0;  // over the live jobs: positions described at once times JobRt::asks
  struct KeptBefore {
    Key key = 0;
    Where at;
    Key over = 0;  // Want's, there
  };
  std::list<KeptBefore> keptBefore_;
  std::unordered_map<Key, decltype(keptBefore_)::iterator> keptAt_;  // each one's place there: every product of every frame is looked up
  // By a product's form, how the last ones of it did, with those a frame kept where they fitted. One that needs more than
  // was guessed for it is rejected with all that its unit writes, so the frame's unit hosts only forms whose last ones all
  // fitted: one of them, and after an overflow so many in a row, two frames' views at eight steps. The first of a form
  // often overflows, its size unknown. A frame's many small layers, each at an estimate of its own, hardly ever come to
  // that.
  struct Fits {
    std::uint32_t inARow = 0;
    bool overflowed = false;
  };
  static constexpr std::uint32_t kFitsAfterOverflow = 16;
  std::map<std::string, Fits, std::less<>> fits_;  // under eM_
  // By what a frame's sizes are learned by, its shot's name and the forms of its products: whether the last such frame was
  // good as first drawn. The next then keeps nothing for a retry but its roots (graph::InstanceContext::keep_roots_only),
  // so that the rest shares memory, where the device's slots do. A shot's first frame, and the first after one that was
  // drawn again, keep it all, unless no second would then fit beside it.
  using Shape = std::pair<std::string, std::set<std::string>>;
  static Shape shapeOf(const Described& d);
  static constexpr std::size_t kShapes = 1024;
  std::map<Shape, bool> settled_;  // under eM_
  std::shared_ptr<Residents> residents_;
  // Lineages (gpu.h, Lineage): what a refused admission or creation handed back, presented by its retry so that the
  // layer tells a retry from an arrival (only a retry carrying its lineage can be answered Never). Kept from a Wait to
  // the retry's grant or Never. An admission's by its unit (attempt, round, unit), dropped with its attempt; a
  // resident range's and its staging's by the store, with the content; a derived product's by its key (each retry makes
  // a new product).
  std::map<std::tuple<AttemptId, std::uint32_t, std::uint32_t>, gpu::Lineage> admitLineage_;
  std::map<Key, gpu::Lineage> productLineage_;
  std::vector<JobId> accepted_;  // the jobs add() took and the reaper has not yet let go of
  std::size_t dropping_ = 0;     // under eM_: what was taken out (Over) and is not destroyed yet
  std::uint64_t destroyed_ = 0;  // under eM_: batches of it destroyed
  std::condition_variable dropped_;  // on eM_: one more is
  std::map<JobId, std::string> refused_;  // jobs add() refused, by name
  std::set<JobId> faulted_;

  std::shared_ptr<Capacities> capacities_;
  std::atomic<std::uint64_t> attributed_{0};

  std::thread scheduler_;
  std::vector<std::thread> pool_;
  std::thread reaper_;
  std::mutex rM_;  // a leaf: the reaper's flags
  std::condition_variable rCv_;
  bool reapDue_ = false, reapStop_ = false;
  bool roomDue_ = false;  // a request ended
  // S6's estimates and the submissions they learn from (any thread that instantiates or submits; the scheduler learns).
  struct Timing {
    std::uint64_t submitNs = 0;
    std::vector<Estimates::Key> units;
  };
  std::mutex estM_;
  Estimates estimates_;
  struct Wide;
  const std::unique_ptr<Wide> wide_;  // an edit's frame builds its 2D coverage on every processor
  std::map<const graph::Plan*, std::pair<std::weak_ptr<const graph::Plan>, std::uint64_t>> planHash_;
  std::map<gpu::Serial, Timing> timing_;
  mutable std::mutex placeM_;
  std::set<const gpu::Frame*> placing_;  // under placeM_: frames inside their placement call
  std::uint64_t placeContended_ = 0;
  RecordTimes recordTimes_;
  // Only an actual callback counts as called. An obsolete subscription can also detach.
  struct TicketCounts {
    std::atomic<std::uint64_t> registered{0}, called{0}, detached{0};
  };
  std::shared_ptr<TicketCounts> productTickets_ = std::make_shared<TicketCounts>();
  std::atomic<std::size_t> discardedHolds_{0};
  std::map<ir::Hash, std::uint32_t> ever_;  // under eM_, by the key of a chain's first product: Standing::ever
  std::multimap<AttemptId, std::shared_ptr<Kept>> kept_;  // under eM_: output holds out of their units' tracks
  gpu::Budget* masterBudget_ = nullptr;  // the master class's child of the frame budget, under an edit reserve
  std::thread sampler_;  // the load sampler while a ceiling is set; the reserve's linger tick
  std::mutex sM_;
  std::condition_variable sCv_;
  bool sStop_ = false;
};

}  // namespace palladion::render::loop
