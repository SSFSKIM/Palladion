// The model that checks the scheduler core (the plan's S1 and M1): the real core driven event by event against a model
// of the layer and the sinks written from their contracts (gpu.h; the sink interface, sink.h), not against the trace
// device. A world runs every sequence of its actions to a stated depth, each state judged by the invariants after every
// step, and its final states (nothing left to do but inject) by progress and no leak.
//
// What one action of the model is: one step of the core (one event), one effect executed (the scheduler's in order, the
// pool's in any order, a stream's in order), the delivery of the oldest submission's hooks, the final completion of the
// oldest delivered one, an injected incident, a consumer's release, an external revocation. Two effects park between two
// actions: a prepare after its stream spans were given (begun, not ended) and a submit between its grant and its
// submit (emitted, not executed).
//
// What the model cannot see (stated with every run): two threads inside one core step (the core has one thread by
// construction; the posting of events is what the thread-sanitizer runs cover); the layer's internals beyond its stated
// contract; a driver that orders wrongly; a real encoder beyond the modelled acknowledgment; fragmentation beyond the
// modelled arena rule (a growth that fits in aggregate whose bind is refused); histories longer than its depth.
#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/render/loop/core.h"
#include "palladion/render/loop/tally_view.h"

namespace palladion::render::loop::model {

// A frame pool chunk's kind (gpu.h's FrameKind: 0 Scratch, 1 Stream, 2 Readback, 3 Textures) and size class. The
// model's sizes are already size classes (gpu.h rounds each part up to one of a few sizes).
using Part = std::pair<std::uint8_t, std::uint64_t>;

// What one unit of a position's work is in the world: its bytes, segments and GPU estimate, and whether its first try
// overflows (judged at its last segment with `demand`, the capacity a retry needs).
struct UnitPlan {
  std::uint64_t bytes = 1;
  std::uint32_t segments = 1;
  std::uint64_t estimate = 1;
  bool overflow = false;
  std::uint64_t demand = 0;
  std::uint64_t carryGrowth = 0;  // a carried retry's growth (its kept slots stay): 0 is demand - bytes
  // A readback chunk held from its first segment on (an output root whose last write is in that segment): out of
  // reuse and charged to the frame's reservation until the frame goes, so a carried retry's readback on the same
  // frame is refused at record (uncounted) unless the frame has room beyond it (N2's M3d holdReadback).
  std::uint64_t holdChunk = 0;
  // The layer's charges past the admission's forecast without a growth (N2's exactness condition): `bindCharge`, a
  // placement past its kind's part (or one fragmentation pushes into a new chunk while the live total still fits) that
  // the layer places in a new chunk and charges when the budget has room (else the bind is refused, uncounted);
  // `holdRemainder`, the rest of a larger lent readback chunk holdReadback charges to the frame and its budget.
  std::uint64_t bindCharge = 0;
  std::uint64_t holdRemainder = 0;
  std::uint64_t carryCharge = 0;  // `bindCharge`, of its carried retry's placement
  // N2's named exception to a grant's guarantee (#439): a carried retry whose frame had a range returned between its
  // growth's dry run and its record (its earlier round's recording ending in that window) is refused at record with
  // the budget kind, carrying this shortfall, at most `returnRefusals` times; `returnPersistent`: whether or not a
  // range came back (the mutant RegrowUnbounded's world).
  std::uint64_t returnShortfall = 0;
  std::uint32_t returnRefusals = 0;
  bool returnPersistent = false;
  // The pool's third form: its reservation's parts over several kinds, summing to `bytes` (empty: one Scratch part of
  // `bytes`). A growth's or a placement's chunk is of its first part's kind. Last, since the worlds build plans by
  // aggregate.
  std::vector<Part> parts{};
  // The readback holds its hook takes of its output (Recording::holdReadback, at its last segment's completion, a round
  // that is retried taking none), each (chunk, bytes): the frame's chunk by index, and what the frame is charged for it.
  // A hold keeps its whole chunk charged past its frame, until its commit's I/O ends or DiscardHold drops it (gpu.h,
  // ReadbackHold); holds of one chunk share the charge. In the third form the chunk is the frame's part of that index,
  // which can be lent larger than its charge: the first hold charges the rest, or is refused where that has no room.
  std::vector<std::pair<std::uint32_t, std::uint64_t>> outputs{};
  std::uint64_t share = 0;  // of `bytes`, its share of the queue's memory (gpu.h); in a world without the pool
  bool judged = true;  // a verdict of its own can still end or repeat what it wrote (graph::Unit::judged); `overflow` needs it
  std::uint32_t overflowAt = ~0u;  // the segment that overflows; else the last
  std::uint32_t readsFrom = 0;     // the first segment that binds what the unit reads
};

struct PositionPlan {
  UnitPlan frame;                  // the frame's own unit
  std::optional<UnitPlan> least{};  // ... made with the implementations that need the least (Effect::lastAsk)
  std::vector<Key> reads;          // products it reads: produced in its own instance when the resolver says Publish
  std::vector<Key> alsoWants{};    // products its description names that its walk doesn't ask for: it takes another form
  std::vector<Key> beside{};       // ... of these, the ones its frame unit does not read (an ids root's product)
  // ... that a walk keeps to the frame while nobody has claimed them (Engine::keeps). A retry asks for one that somebody
  // has claimed since.
  std::vector<Key> kept{};
  // The frame's unit where it hosts what the position publishes of these, by the graph's rules (instance.h, L4) and where
  // it fits a frame; `own`, those it may not host (graph::Resolution::own_unit). Absent: it may host none.
  struct Hosting {
    UnitPlan unit;
    std::set<Key> own{};
    bool atLast = false;  // it hosts at its last ask alone (Engine::mayHost: nobody has met their sizes)
  };
  std::optional<Hosting> hosting{};
  // Event::ahead, in a job that has a stream for it (StreamSpec::makesFor), and what the walk that makes them passes over
  // and leaves to the frame. Such a walk makes no frame: the plan's other things are the frame's.
  std::vector<Ahead> ahead{};
  std::vector<Key> notAhead{};
  std::vector<RangeNeed> ranges;   // the resident ranges it needs, its set
  std::uint64_t shape = 0;         // Event::shape
  std::uint32_t enough = 0;        // Event::enough of its instance (0: not known)
  bool describedLate = false;      // its description ends at any point, not where it is asked for
  bool refuseBeforeRecordOnce = false;  // its first prepare is refused (short of its reservation)
  bool bindRefusedAfterGrowth = false;  // a growth granted in aggregate whose bind is refused (no arena of the kind)
};

enum class Consumer : std::uint8_t { Eager, Withhold, Never };

struct JobPlan {
  JobSpec spec;
  // Every stream of the job has these positions. An open one starts with the spec's count of them, gets each other at any
  // step and is closed at any, before it has them all too.
  std::vector<PositionPlan> positions;
  std::map<std::uint32_t, std::vector<std::uint32_t>> own{};  // by stream: which of them its are, if not all in order
  std::vector<std::uint32_t> laterStarts{};  // of those an open stream gets (StreamMore::starts)
  Consumer consumer = Consumer::Eager;
  // Arrives at any point of a run (an action), not at its start. Late jobs come after the others in `jobs` and arrive
  // in that order (the core numbers streams as jobs arrive).
  bool late = false;
};

struct WorldConfig {
  // A frame that isn't its stream's head begins only where fewer than this many of its class are unfinished nearer to
  // their heads (0: not checked), whatever the core's own reckoning says.
  std::uint32_t begunAtMost = 0;
  std::string name;
  Config core;
  std::vector<JobPlan> jobs;
  std::map<Key, UnitPlan> products;  // the producer unit of each product key
  // Injections, each at most its count over a run.
  std::uint32_t submissionFaults = 0;  // a device verdict counted against a submission before its hooks are delivered
  std::uint32_t lateFaults = 0;        // counted after its hooks, before its final completion
  std::uint32_t recordingErrors = 0;   // raised while a recording is live with segments not yet submitted
  std::uint32_t idleErrors = 0;        // with nothing live or outstanding: the next submission carries it
  std::uint32_t doneFaults = 0;        // final settlement: counted inside onDone, after its submission's outcome
  std::uint32_t earlyRooms = 0;        // a room waiter called inside whenRoom (a ticket the layer no longer keeps)
  std::uint32_t resizes = 0;           // an admission answered that its instance is to be made again (Event::outgrown)
  std::uint32_t revokes = 0;           // external revocations (another stream's winner)
  std::uint32_t cancels = 0;           // attempts discarded and their positions produced again
  std::uint32_t loadSpikes = 0;        // a load sample above core.loadCeiling (a lower one follows while it is high)
  // A split of a world by k, the spikes that fire before its first late job arrives (all of them if it never does), -1
  // for none: before the arrival a spike may fire only while fewer than k have, and the arrival waits until k have; the
  // state before the arrival is never final. Every run has one k in 0..loadSpikes, so the sub-worlds cover the world.
  int spikesBeforeArrival = -1;
  std::uint32_t jobCancels = 0;        // a client's cancel of a whole job (Engine::cancel), at any point after it arrives
  std::uint32_t letGoes = 0;           // a client asks for every range in no use to go (Engine::letGoResidents), at any point
  JobId cancelOnly = 0;                // the job such a cancel names (0: any)
  JobId badWriter = 0;                 // the job whose loader fails on `badRange`
  RangeId badRange = 0;
  std::uint64_t foreignResident = 0;   // of the resident budget, another owner's: given back at any point
  std::uint64_t loadsAtMost = ~0ull;   // ranges loaded over a run that ends
  bool noWaste = false;                // no range is evicted before a frame has read it
  std::uint32_t uncommittableCopies = 0;  // a Staged::commit() that finds nothing to commit
  // A growth that would wait refused inside grow, before it returns (the circle rule's synchronous refusal: gpu.h, grow).
  std::uint32_t syncGrowRefusals = 0;
  // No pool in credit-only worlds. The physical model is #455 ("Release", "Needs").
  // Chunks of a kind and a size class; a frame's chunks held apart
  // from what its budget is charged (a growth's grant is a charge, its chunk is taken at placement; a frame returns the
  // chunks it holds). An admission takes, per part, an exact idle chunk (same kind and class), else fresh memory under
  // the root's bound, else (not Effect::noLoan) the smallest larger idle chunk of the kind, lent; all or nothing. A
  // refusal opens or restates its owner's need (a position-unit's admission, a refused placement's frame, a waiting
  // growth's frame). The planner runs after every action: a need eligible (its budget has credit, (H - I) + T <= L)
  // that drives (fresh from its refusal until its projected fit first holds, or while its owner's ticket sleeps, or a
  // growth while it waits) starts the free of idle chunks not its matches, one matching no other need's part first,
  // then the least recently used, until H + M <= L. A started free completes at the reclaim step (the reclaim thread,
  // an action; else Device::reclaim). Room waiters the pool can now serve are called each as its own action (service
  // in no order). The device's own refusals free idle chunks too: the next reclaim step after the device refuses
  // memory, and every step while a wait on the device stands, frees all of them, whoever's step it is. The core's own
  // Device::reclaim() does so when it runs; a reclaim thread's step does so at any moment (Action::ReclaimStep), before,
  // between or after the core's own. No other reclaim frees an idle chunk, the idle time apart.
  bool pooled = false;
  // With shares of the queue's memory and no pool: a chunk of theirs counts whole against the frame limit, too, however small
  // the shares that are left in it. That is what a share joining a larger chunk is lent.
  bool sharesLend = false;
  // With nothing in flight the idle time may have passed, at any step: then it frees the idle chunks (each stands for
  // one larger than the floor a pool keeps). Off, the time never passes: fewer frees, the harder case for the loop.
  bool idlePoint = false;
  // Form B: Yield never starts a wait. The one winner's retry can Wait; if a second holder waits on
  // the same credit the layer answers AHolderEnds. Every model placement checks that never happens.
  // The device form: frame chunks, resident allocation and staging, products and an asynchronous free share
  // the device. Worlds size the initial admissions to fit; only an additional placement can hit the device.
  std::uint64_t deviceLimit = 0, initialPending = 0, productBytes = 0;
  std::uint64_t derivedLimit = 0;  // productBytes charged when the resolver creates each generation
  bool refusePlacedTexture = false;  // physical placement in an existing arena; no new budget charge
  std::map<Key, std::uint64_t> productSizes;   // differing whole creation charges, in bytes
  std::map<Key, std::uint64_t> learnedSizes;   // ... once a larger capacity has been learned (Action::Learn, any step)
  // ... with room to spare on what it needs, until its position's last ask (Event::flag says a refusal met one).
  std::map<Key, std::uint64_t> spareSizes;
  std::map<Key, std::vector<Key>> productInputs;  // inputs visited only when their consumer misses
  bool unitReads = false;  // a producer's unit binds those inputs, after the units that make them; else the frame's unit alone does
  std::map<Key, std::uint64_t> retrySizes;  // ... as a retry asks for it: what no first round learns
  bool overflowsAnew = false;               // a cold attempt's first round overflows as a warm one's
  bool waitsBesideOwn = false;  // a layer that answers "wait" for ever to an admission beside a frame of the same attempt
  // A description names the products of `reads`, and what they are made of (Event::wants). False: it names none, so
  // whichever frame of a shot asks first makes a product, and an earlier one may have to take it over.
  bool saysWants = true;
  // No frame makes a product that is to be made ahead.
  bool onlyAhead = false;
  // A job may end because one of its frames was retried past the bound.
  bool retriesRunOut = false;
  // No frame waits for a product that a later frame of its shot is still to make.
  bool makersInOrder = false;
  std::uint32_t walksAtMost = 0;  // how often a position's walk may run, every start of it counted (0: not checked)
  bool delayWorkerReturn = false;  // the worker can pause after posting its result
  bool splitProducts = false;  // suspend each resolver after its first generation
  bool delayTrust = false;  // a completed mark's callback races the head's reclaim
  bool delayFreeCallback = false;  // publish a return immediately before the snapshot, callback still queued
  bool requireKeptRetry = false;   // that return suffices: the warm placement must not be judged final
  std::uint64_t foreignBytes = 0;  // held on the device by nobody the core knows of, for good
  // ... or by other programs, as the system tells, which may give it back at any point (othersReturn) or don't.
  std::uint64_t othersBytes = 0;
  bool othersReturn = false;
  bool checkReplayOrder = false, checkDeviceTurn = false;
  bool countRevocations = false;  // count, by winner's job, the revocations each position met on the device
  // Another source keeps a make or a free outstanding at every snapshot. A maker gives no wake;
  // each completed non-speculative free does, though a new one has taken its place.
  bool makerStream = false, freeStream = false;
  // A physical view refusal after this unit bound its outputs; optionally its first retry also makes
  // a new chunk, so the gate entry for the view is not held until the next call.
  enum class PassOpen : std::uint8_t { None, Once, Always, MakeOnRetry } passOpen = PassOpen::None;
  std::vector<Part> initialIdle;  // the third form: idle chunks at the start, least recently used first
  bool effectsReadMark = true;         // effects skip a revoked attempt's work (an economy: safety must not need it)
  bool impossibleAllowed = false;      // a job may fail by name as impossible
  bool refuseHolds = false;            // every output's readback hold is refused in its hook: such a job ends by name
  bool drainFailAllowed = false;       // a job may fail by name when its consumer never releases
  // The layer's behaviour found in N2's #408 review: a reader stopped only by its dependency, with a segment not yet
  // submitted, ends Failed (no incident) instead of Invalidated. The loop must treat the two alike. The model applies
  // it to every dependency stop.
  bool dependencyStopFails = false;
  // The hang guard: no submission's completion comes (a hung GPU), and with `watchdog` the layer's watchdog ends each
  // withheld one as device-lost (an incident counted against it, then its delivery), an action that always comes, not
  // an injection: without it the progress check must report the wait with no exit.
  bool deliveryWithheld = false;
  bool watchdog = false;
  std::uint32_t maxDepth = 400;
  std::uint32_t attemptBound = 6;  // attempts one position may take before the run counts as a cycle
  std::uint64_t maxStates = 4'000'000;
  // The core's Tally (its counters' bookkeeping) in the state digest. Out of it, two paths to one state merge and a
  // count is a lower bound that depends on the order of exploration; a world that asserts a count reached on a path
  // (a directed check) digests it.
  bool digestTally = false;
  // The checker's test of its cycle rule: an action always enabled that flips one bit of the world and does nothing
  // else, so a run can go round two states for ever.
  bool spin = false;
  // Under the coverage run (coverageRun()): this world's budget, when the default does not reach its coverage (0: the
  // default). Raised per world, never the assertion dropped.
  std::uint64_t coverageStates = 0;
  std::uint32_t coverageWalks = 0;
  // ... and the walks in which one actor is kept waiting for long (model.cpp, walks): what a budget reaches only past
  // its early branchings, they reach at the cost of a few thousand walks. Never fewer than starvedWalks().
  std::uint32_t starvedWalks = 0;
};

struct Action {
  enum class Kind : std::uint8_t {
    CoreStep, Sched, SchedEarlyRoom, Pool, PoolEnd, Stream, Deliver, Finalize, InjectSubmission, InjectLate,
    InjectRecording, InjectIdle, InjectDone, ConsumerRelease, Revoke, CancelAttempt, AddJob, CancelJob, LoadHigh, LoadCalm, ReturnInWindow,
    Wake,      // the third form: the layer calls a room waiter it can now serve (index into ready)
    FreeDone,  // the third form: the reclaim thread completes the started frees
    Spin,      // the checker's own test (WorldConfig::spin): flips a bit and nothing else
    DeviceLost,  // the layer's watchdog (WorldConfig::watchdog): a submission withheld past its deadline ends lost
    ExpireReserve,  // the linger timer fires once nothing else can end the wait
    EvictProduct,  // optional store eviction after the last reader
    WorkerReturn,  // after publishing the answer, no new scheduler event
    Learn,  // another frame's overflow teaches the larger sizes (WorldConfig::learnedSizes): later walks ask at them
    ReclaimStep,  // the reclaim thread's own step frees the idle chunks (the device's pressure, or idlePoint)
    SchedIdlePoint,  // the core's own Device::reclaim() finds that the idle time has passed (idlePoint)
    ForeignResident,  // another owner's resident memory comes back (WorldConfig::foreignResident)
    EndQuiet,  // editQuietNs pass since the last edit job, at any point while a master job runs
    LetGoIdle,  // Engine::letGoResidents (WorldConfig::letGoes)
    SchedOutgrown,  // an admission finds that its instance's sizes have been outgrown (WorldConfig::resizes)
    Extend,  // an open stream of a job (index: the job's place << 8 | the stream) gets one position more
    Close,   // ... will get no more
    OthersReturn,  // the other programs give back what they hold on the device (WorldConfig::othersBytes)
    AskAgain,      // the time comes at which the core asks again for what they hold (Core::dueNs)
  };
  Kind kind = Kind::CoreStep;
  std::uint32_t index = 0;
};
const char* name(Action::Kind);

// What a run saw (a named case's witness that its interleaving was reached).
struct Witness {
  std::uint64_t gateRefusals = 0, staleRefusals = 0, stopRefusals = 0, earlyRooms = 0, growBeforeReturn = 0,
                bindRefusals = 0, prepareRefusals = 0, takeovers = 0, readAhead = 0, leftOut = 0, abandoned = 0, colds = 0, revocations = 0, resizes = 0,
                drains = 0, drainFailures = 0, flushes = 0, debtCarriedByOther = 0, trustWithheld = 0, packs = 0,
                packRejections = 0, idleSettled = 0, failClosed = 0, countBeforeDelivery = 0, parkedPrepares = 0,
                parkedSubmits = 0, retries = 0, commits = 0, failedJobs = 0, completedJobs = 0, readerWaits = 0,
                waitsPastBound = 0, copiesPastBound = 0, editsBehindTwo = 0,  // Config::mastersAhead
                // Positions that make products ahead: done, and given up; and frames that began while one of a frame before
                // them was yet to be done.
                madeAhead = 0, leftAhead = 0, passedAhead = 0,
                sharesTogether = 0,  // frames that held one chunk of the queue's memory at a time, at most
                sharesApart = 0,     // shares asked for without a loan that got a chunk beside a larger one that stood
                sharesOwn = 0,       // shares that joined one of their attempt's own frames' that didn't stand
                sharesLent = 0,      // admissions that waited though their budget had room: a chunk was larger than its shares
                heldByEnough = 0,  // positions described that waited, those before them enough (Event::enough)
                transferCopies = 0, uncommittedCopies = 0, refusedCarriers = 0, revokedWhilePreparing = 0,
                revokedAfterGrant = 0, cancelledButCommitted = 0, lateVerdicts = 0, doneOutstanding = 0,
                donePendingNext = 0, trustedPastDone = 0, heldRefusals = 0, heldRecorded = 0,
                // An output's readback holds: refused (in a no-loan frame too), a lent chunk charged whole, discarded
                holdRefusals = 0, unlentHoldRefusals = 0, holdTopUps = 0, holdsDiscarded = 0,
                revokedAtFinal = 0,  // ... of an attempt whose trust was still to come
                sharedRejections = 0, runnableWaits = 0, parkTakeovers = 0, chainTakeovers = 0,
                siblingWaits = 0, dependencyStopFailed = 0,
                cancelledHoldingSurface = 0,  // an attempt cancelled while it held a ring surface
                ringRace = 0,  // a death while another kind's dead attempt still held a surface, this one holding one
                // M2
                editTakeovers = 0, inheritedSubmits = 0, inheritedEstimate = 0, droppedUnits = 0, droppedEstimate = 0,
                reclaims = 0, idleWaits = 0, lateJobs = 0, editFirstCommits = 0, masterBehindEdit = 0,
                loadPauses = 0, poolFallbacks = 0, maxLive = 0, silentCharges = 0, limitChanges = 0,
                reserveLowers = 0, bindWaits = 0, budgetRefusals = 0, regrows = 0, bindBlocks = 0, selfUnwinds = 0, recordTooLarge = 0,
                bindParks = 0, parkUnwinds = 0, arenaFresh = 0, arenaLends = 0, revokedForEdit = 0, coverDeferrals = 0, coverEndsRoom = 0, coverEndsNeed = 0,
                coverEndsWinner = 0, coverReasks = 0, coverReasksNeed = 0, coverNeedsAbove = 0, displacedUnwinds = 0, lossesAtBind = 0, lostReadmitsRevoked = 0, coverStalePasses = 0, staleRecorded = 0, staleRevoked = 0, staleWaited = 0, staleOther = 0, coverExclusionPasses = 0, coverLostAsksTogether = 0,
                // The pool's third form
                loans = 0, noLoanAdmits = 0, retirements = 0, needsOpened = 0, overtakes = 0, wakes = 0,
                noLoanRefusals = 0, overtakenServed = 0,
                passOpenRefusals = 0, passOpenRemakes = 0, renewedProducts = 0, layerNever = 0, makeOnRetry = 0,
                holderEndsAnswers = 0, yieldedBesideWinner = 0, readmittedBesideWinner = 0,
                deviceRefusals = 0, deviceStanding = 0, deviceWhileDraining = 0, deviceWhileFreeing = 0,
                admittedBesideDeviceWait = 0, foreignReturns = 0, reopenedOnWait = 0, deviceNonWinner = 0, deviceRevokedRange = 0, productEvictions = 0, deviceWhileLone = 0,
                freshAfterRevoke = 0, freshAfterCancel = 0, stoppedPastReader = 0,
                lateTrust = 0, admitAfterCharge = 0, productWaits = 0, pinnedDuringPressure = 0,
                keptPlacements = 0, placementRetries = 0, evictionOnly = 0, delayedCallbacks = 0, lateRooms = 0, ownSteps = 0, idlePoints = 0,
                bindWakes = 0, deviceLosts = 0,
                // A commit's check that ran while the core's stop of its job was queued (the stop came too late).
                stoppedButCommitted = 0,
                cancelsLostToCommit = 0,  // the core's count of cancels that lost to their attempt's commit
                // A Gate answer to an attempt whose cancel is pending, whose count read then stopped its job.
                cancelGateStops = 0,
                stopThenCancel = 0,  // a cancel that came after its attempt's job had stopped (too late: the stop decides)
                // An edit's arrival that passed the lead inside a turn: a placement's, an admission's, a Device
                // creation's, a creation's at the derived budget.
                leadPassedInPlacement = 0, leadPassedInAdmission = 0, leadPassedInDeviceCreation = 0, leadPassedInCreation = 0,
                generationsResized = 0,  // left for another layout (the core's)
                leftBesideDeviceWait = 0,  // ... while an admission or a placement waited on the device
                // Device turns begun; positions held out after losing on the device, by how they lost; how holds
                // ended (the winner's round recorded, or its job cancelled, ended by name, stopped or displaced);
                // products a served winner had made anew; and, with countRevocations, a position revoked twice for one
                // winner and the most any was revoked.
                deviceTurns = 0, heldRevoked = 0, heldParked = 0, heldAtBind = 0, holdsServed = 0, holdsCancelled = 0,
                holdsEndedByName = 0, holdsStopped = 0, holdsDisplaced = 0, madeByWinner = 0, revokedAgain = 0,
                mostRevocations = 0,
                deviceAdmitWaits = 0,  // admissions the device refused
                deviceLoadWaits = 0, budgetLoadWaits = 0,  // ... loads, and those the resident budget refused
                evictions = 0, reloads = 0, badWrites = 0,
                lastAsks = 0,          // instances made as a position's last ask
                takenByRetry = 0,  // products a retry took over that its earlier round had kept to itself
                earlyReads = 0, earlyOfEarly = 0,  // a reader bound a product not trusted yet; a product made of one
                dependencyStopped = 0, sourceLostAtRecord = 0,  // ... whose maker then failed: after its submit, before its record
                hostings = 0, hostedAhead = 0, hostedAgain = 0, hostsNothingAgain = 0,  // frame's units that host: made, a retry's, given up in one
                extendedDry = 0, closedDry = 0,  // an open stream with every position committed: got more, got its end
                // StreamSpec::starts: positions described that wait for a start; attempts of a start that ended while such a
                // one waited; and starts submitted while an older frame of the stream was recorded and not submitted; steps that
                // left a recorded start without credit, and an older frame recorded behind it.
                behindStarts = 0, startsLost = 0, startsAhead = 0, startsRefused = 0,
                editSubmitsWhileMasterRecorded = 0;  // the last field (merge's end marker)
  std::set<std::string> ends;  // every distinct final outcome
  void merge(const Witness& o);
};

struct Result {
  bool ok = true;
  std::string violation;  // the invariant that broke, with the trace
  std::uint64_t states = 0, unique = 0, finals = 0, maxDepth = 0;  // states: transitions taken
  bool complete = false;  // the reachable space closed within the depth and state bounds
  Witness witness;
  // The kinds of transition taken (an action's kind with the event or effect it carries: transitionKind).
  std::set<std::uint32_t> kinds;
  std::uint32_t walks = 0;  // seeded walks to the end (the coverage run): seeds 1..walks
  // The rank check (rankCheckRun()): states that reached one digest a second time, each compared with the first; of
  // them, pairs whose raw tokens differ (merged by the rank alone), those holding a none token beside present ones
  // (case a), and those whose issue counter is past the tokens present (an id retired, case b).
  std::uint64_t rankMerges = 0, rankRenamed = 0, rankSentinel = 0, rankRetired = 0;
};

// How much a run searches. By default it is a share: each world to a budget (the coverage run), and the mutants.
// PALLADION_LOOP_MODEL_WHOLE=1 is the whole search, each world to its close or its bound, and the mutants: the hosted
// check of a landing sets it (ci/hosts.toml), and whoever changes the core or this model runs it before the change is
// handed on. So does what needs whole worlds: another state bound, the long worlds, writing the manifest, the rank check.
bool wholeRun();
// The coverage run: any but the whole one. Each world is explored to a budget, depth first to its state budget and then
// by seeded walks to the end, and is reported bounded, never closed; its test asserts coverage in place of closure: every
// transition kind that the whole search takes of it (the kinds manifest), every named witness and every class of end.
bool coverageRun();
// Not under PLD_LOOP_MODEL_COVERAGE=1, the coverage run and nothing else, which the sanitizer builds take: a mutant
// checks the checker, not memory. A mutant's own world is searched until the check turns red, under any run.
bool mutantsRun();
// PLD_LOOP_MODEL_RANK_CHECK=1: every state that reaches a digest already seen is compared with the first state that
// reached it, through each enabled action: the effects emitted, every check's verdict and the successor's digest.
bool rankCheckRun();
std::uint64_t coverageStates();
std::uint32_t coverageWalks();
// The walks of every world in which one actor is kept waiting: 1,000 in a share, and in the whole search from where a world
// that didn't close was entered. None under PLD_LOOP_MODEL_COVERAGE=1, but for the worlds that ask.
std::uint32_t starvedWalks();

class World {
 public:
  explicit World(const WorldConfig& config);

  std::vector<Action> actions(const Core& core) const;
  void apply(Core& core, const Action& a);
  // The invariants after a step: "" or the name of the broken one with what broke it.
  std::string check(const Core& core) const;
  // Progress and no leak, at a final state (nothing left but injections).
  std::string checkFinal(const Core& core) const;
  // A live attempt whose commit was refused at its job's stop, judged in the step that takes the refusal: its first cause
  // stamped, dead, and its position abandoned; "" or what broke.
  std::string refusedEnd(const Core& core, AttemptId att) const;
  bool drawnClean(AttemptId att) const;  // every unit of its last round ran, and none is to be drawn again
  void startStep(const Core& core, const std::vector<Effect>& out);  // StreamSpec::starts, after a step of the core
  bool final(const Core& core) const;
  // `reqAt` receives the index of every request token's word (Core::digest): hashOf ranks them.
  void digest(std::vector<std::uint64_t>& w, std::vector<std::size_t>& reqAt, const Core& core) const;
  const Witness& witness() const { return witness_; }
  std::string describe(const Core& core) const;  // the state, for a violation's report

  // ---- The model's state (public for the cases' filters) ----
  using Generation = std::pair<Key, std::uint64_t>;
  struct Frame {
    AttemptId att = 0;
    std::uint64_t bytes = 0;
    bool toppedUp = false;    // holdReadback charged the rest of its lent readback chunk
    bool noLoan = false;
    Core::PositionKey position{};
    std::uint64_t chunk = 0, share = 0, chunkSize = 0;  // of the queue's memory: which chunk, its share, beside `bytes`, and the chunk's size
    bool master = false;      // a master job's: charged to the master class's child budget too
    bool window = false;      // a growth's dry run was taken and its record has not come
    bool returned = false;    // a recording of it ended inside that window (a range came back)
    bool windowShortfall = false;  // its carried unit plans a budget-kind refusal if a range comes back in the window
    std::uint32_t returnsUsed = 0;  // budget-kind refusals it has given
    bool released = false, finished = false, fragmented = false;
    std::uint64_t held = 0;  // a readback chunk held in it
    std::uint32_t liveRecs = 0;
    std::uint64_t order = 0;
    Req growReq;  // a growth waiting
    std::uint64_t growBytes = 0;
    // The third form: the chunks it holds (what Frame::held() sums), and the bytes placed in them per kind.
    std::vector<Part> phys;
    std::uint64_t placed[4] = {0, 0, 0, 0};
    std::uint64_t topped = 0;  // the chunks a hold has charged whole, a bit each
    std::uint32_t passOpens = 0;
    bool deviceEntered = false;  // same-frame lineage; a real return permits another entry
    bool onRoot = false;         // its placement's ticket is the frame root's: a return elsewhere does not call it
    bool refused = false;
    Req placement;  // ticket of this frame's kept placement
    bool waiting = false;  // a refused Wait placement, never a Yield
  };
  // The third form's open needs, by owner: (0, position key, unit role) an admission's handle (the role: the product
  // a producer is made for, or ~0 for the frame's own), (1, frame, unit) a refused placement's, (2, frame, 0) a waiting
  // growth's.
  // Frame-owned needs carry the frame in the third place and an empty position.
  using NeedKey = std::tuple<std::uint8_t, Core::PositionKey, std::uint64_t>;
  struct Need {
    JobId job = 0;
    std::vector<Part> parts;
    std::uint64_t charge = 0;  // the budget charge it still needs (0: a placement whose growth was granted)
    bool master = false;  // on the master class's child budget too
    bool fresh = true;    // from its refusal until its projected fit first holds
  };
  struct Wait3 {  // a third-form room waiter's retry, kept until its call runs
    std::vector<Part> parts;
    bool noLoan = false, master = false;
    NeedKey owner;
    AttemptId att = 0;
  };
  struct Rec {
    AttemptId att = 0;
    std::uint32_t unit = 0, round = 0;
    FrameId frame = 0;
    std::uint32_t segments = 1, submitted = 0, delivered = 0;
    enum class State : std::uint8_t { Recording, Submitted, Done, Refused, Dropped } state = State::Recording;
    std::uint32_t pendingErrors = 0;  // counted, not yet delivered
    bool failed = false;              // a segment failed or was rejected: the rest are Invalidated
    bool producer = false;
    std::vector<Generation> writes;
    std::vector<Generation> reads;  // ... of what it does not write itself
    bool overflow = false;
    std::uint32_t overflowAt = 0, readsFrom = 0;
    std::uint64_t demand = 0;
    std::uint64_t holdChunk = 0;
    std::uint64_t holdRemainder = 0;
    std::vector<std::pair<std::uint32_t, std::uint64_t>> outputs;
    std::vector<std::pair<RangeId, std::uint32_t>> ranges;  // what it pins, by generation
    std::int32_t surface = -1;
    std::uint32_t stream = 0;
    bool doneSent = false;
  };
  struct Seg {
    std::uint32_t rec = 0, segment = 0;
  };
  struct Sub {
    Serial serial = 0;
    std::vector<Seg> segs;
    std::vector<Req> copies;
    std::uint32_t errors = 0;  // counted against it
    bool hooks = false, final = false, rejected = false;
    Outcome outcome = Outcome::Completed;
    std::set<JobId> jobs;
    std::set<AttemptId> atts;
    std::set<AttemptId> rejectedBy;  // whose units were rejected in it
    std::uint64_t estimate = 0;  // the master estimates it carries (truth for the credit check)
    bool master = false;         // it carries a master's units (a copy alone does not make it one)
  };
  struct Product {
    enum class State : std::uint8_t { Empty, Producing, Complete, Failed } state = State::Empty;
    Serial by = 0;
    bool tainted = false;  // truth: a serial that produced it did not end clean
    // Submitted, and a reader may go ahead of its trust: nothing judges its write or any it was made from, or the
    // rejections the core has heard of let it expect that they stand (Config::standsAfter).
    bool early = false;
    std::uint64_t bytes = 0;  // its layout: the size it was made at
  };
  struct Surface {
    enum class State : std::uint8_t { Free, Bound, Finished, Consumer } state = State::Free;
    AttemptId att = 0;
    Serial by = 0;
  };
  struct Range {
    bool staged = false, published = false, failed = false;
    bool counted = false;  // the error count was read after its copy's final completion
    std::uint64_t bytes = 0, staging = 0;
    std::uint32_t gen = 0;  // the times it was loaded
    bool read = false;      // ... and recorded with since (WorldConfig::noWaste)
    Req copy;
    Serial carrier = 0;
    bool queued = false;
  };
  struct Incident {
    std::set<JobId> owners;       // truth
    std::set<AttemptId> atts;     // the attempts it reaches
    std::uint64_t countedAt = 0;  // the step it was counted at
    bool idle = false, carried = false;
    Serial carrier = 0;        // an idle incident's carrying submission
    bool ownersKnown = false;  // the core has processed that submission (its jobs stop there, S7)
  };
  struct Inst {  // what the world instantiated for an attempt's round
    bool cold = false;
    bool learned = false;  // its walk, not over yet, reads the learned sizes
    struct Made {
      bool producer = false;           // a unit made for one product; else the frame's
      std::vector<Generation> writes;  // what it publishes, at the generation it claimed
    };
    std::vector<Made> units;
    std::vector<UnitPlan> plans;  // per unit, as the next
    std::vector<std::int32_t> continues;
    std::vector<std::pair<Key, std::uint64_t>> reads;  // the frame unit's reads (external and own)
    std::vector<bool> external;                        // per read: produced in another instance
    std::map<Key, std::uint64_t> ahead;  // of a walk not over yet: read ahead for it (Core::readAhead) and not asked for
    void add(UnitPlan plan, Made of, std::int32_t on = -1) {
      plans.push_back(std::move(plan)), units.push_back(std::move(of)), continues.push_back(on);
    }
    bool makes(Key k) const {
      return std::ranges::any_of(units, [&](const Made& u) {
        return std::ranges::any_of(u.writes, [&](const Generation& g) { return g.first == k; });
      });
    }
  };
  struct Guard {
    bool stopped = false;
    std::map<Core::PositionKey, AttemptId> current;  // position key -> attempt
    std::set<AttemptId> cancelled;
    std::set<Core::PositionKey> committed;
  };
  struct Commit {
    JobId job = 0;
    std::uint32_t stream = 0, pos = 0;
    AttemptId att = 0;
    std::uint64_t step = 0;
  };

  // What an attempt keeps for its output out of one frame (the engine's Kept): the chunks its readback holds keep,
  // charged by themselves once that frame has finished.
  struct OutHold {
    bool finished = false;  // its frame is
    Core::PositionKey position{};
    bool master = false;                       // on the master class's child too
    std::map<std::uint32_t, Part> chunks;      // by the frame's index, whole
    std::uint32_t holds = 0;
    bool announced = false;                    // Released told the core their charge
    bool inIo = false;                         // its commit is done and its sink's I/O is not
    std::uint64_t charge() const {
      std::uint64_t b = 0;
      for (const auto& [at, c] : chunks) b += c.second;
      return b;
    }
  };

  WorldConfig cfg;
  std::uint64_t steps = 0;
  std::deque<Event> events;
  std::vector<Effect> sched, pool;
  std::vector<std::vector<Effect>> streamQ;
  std::vector<Effect> preparing;  // prepares begun, not ended (their stream spans given)
  std::map<FrameId, Frame> frames;
  std::map<std::pair<AttemptId, FrameId>, OutHold> outHolds;
  bool keepsOutput(AttemptId att) const;
  FrameId nextFrame = 0;
  std::map<Core::PositionKey, AttemptId> unserved;  // oldest refused frame, from the history, not the core's order
  bool splitReturn = false;  // staged allocation retired once with one of its two frees still pending
  bool waitingForRetryAnswer = false;  // the first retry after the model saw the revoked range return
  std::uint64_t pendingDevice = 0;  // non-speculative free completing independently of reclaim
  std::uint64_t frameUsed = 0;
  // The queue's memory (gpu.h, "The queue's memory"), of one kind: the chunk that new shares join, while a frame holds it.
  // A budget is charged each chunk once, the largest share there.
  std::uint64_t sharedChunk = 0, sharedBytes = 0, nextChunk = 0;
  struct ShareAsk {  // an admission that waits
    std::uint64_t share = 0;
    bool noLoan = false;
    AttemptId att = 0;
  };
  std::map<Req, ShareAsk> shareAsks;  // of roomWaiters
  std::uint64_t chunkCharge(std::uint64_t chunk, bool master) const;
  std::uint64_t sharesUsed(bool master) const;
  std::uint64_t joins(const ShareAsk&) const;  // the chunk it joins: one of its attempt's own frames', else the one that stands; 0: a new one
  bool lent(std::uint64_t bytes, const ShareAsk&) const;  // WorldConfig::sharesLend: no room for it in the pool
  std::uint64_t added(std::uint64_t bytes, const ShareAsk&, bool master) const;  // what an admission of `bytes` charges a budget
  bool shareFits(std::uint64_t bytes, const ShareAsk&, bool master) const;       // ... and whether its chain has room for it
  std::string shareCheck(const Core&) const;
  std::string sharesCovered(const Core&, const std::function<bool(AttemptId)>& inFlight, const std::function<bool(std::size_t)>& answered, bool child) const;
  // The third form: idle chunks, least recently used first; chunks whose free has started; open needs; room waiters'
  // retries; waiters the layer calls now (each its own action).
  std::vector<Part> idle3, freeing;
  std::map<NeedKey, Need> needs;
  std::map<Req, Wait3> waits3;
  std::vector<Req> ready;
  std::map<Req, AttemptId> besideRoom;  // a Reclaim's: the winner whose room had come by then, and nobody had said so
  bool pressure = false;  // the device refused memory and no reclaim step has run since
  bool devicePressed() const;
  bool nothingInFlight() const;
  bool closesStall(FrameId refused) const;
  void releaseFrame(FrameId id);
  bool serveDue = false;             // memory came back: served after the planner has run (not state: within an action)
  std::set<NeedKey> overtaken;       // owners a younger admission overtook while they waited, not yet served
  std::uint32_t lateAdded = 0;              // late jobs that have arrived
  struct Open {
    std::uint32_t positions = 0;
    bool closed = false;
  };
  std::map<std::pair<JobId, std::uint32_t>, Open> open;  // the streams that were open at first, by job and stream of it
  // Frame-budget admissions waiting, with what each asks. The layer calls a waiter only once its retry gets further
  // (gpu.h, Budget::whenRoom), never on every return.
  std::vector<std::pair<Req, std::uint64_t>> roomWaiters;
  std::set<Req> masterWaiters;  // of roomWaiters, a master job's (its class's child budget limits it too)
  // The placement token (a named cap): per frame, the unit whose placement span is open, from its growth's dry run (the
  // Grow effect) or its Record's issue to the Record's handling. Two open spans on one frame break "placement".
  std::map<FrameId, std::tuple<AttemptId, std::uint32_t, std::uint32_t>> placing;
  std::uint64_t masterLimit = 0;  // the master class's child budget's limit, once set
  bool masterLimited = false;     // setLimit was called on it (until then, the frame budget's limit)
  std::vector<Req> residentWaiters;  // allocations and stagings waiting
  std::vector<Rec> recs;
  std::vector<Sub> subs;  // by serial - 1
  std::map<std::pair<Key, std::uint64_t>, Product> products;
  std::map<Req, std::vector<Generation>> workerTails;
  std::map<Req, std::vector<Generation>> asked;  // prefix through the first refusal
  std::map<Req, std::uint64_t> refusedBytes;     // ... whose size was this
  bool learned = false;  // Action::Learn was taken
  std::set<AttemptId> remade;  // told to be made again, and not yet answered otherwise: once a turn
  std::set<Core::PositionKey> untaught;  // sent cold after an overflow, with no retry made: the engine knows no size yet
  std::set<std::pair<std::uint32_t, std::uint32_t>> bare;  // stream, position: made for a last ask, with nothing to spare since
  std::set<Req> productWaiters;
  // The attempts instantiated without a word that it was their position's last ask (Effect::lastAsk). The core's digest has
  // the mark of each live one.
  std::set<AttemptId> notLastAsks;
  std::set<AttemptId> attemptsBegun;  // that have asked for an instance
  std::set<Req> deviceAdmits;  // admissions the device refused: called on a return to it, or detached
  std::set<Req> deviceLoads;   // ... loads
  std::set<Req> deviceProducts;  // typed device refusals, kept independently of the core's routing
  // At device close, a detached callback can run on the last resident
  // drop after the inbox dies. A weak callback cannot enter then.
  enum class LateAccess { None, Weak, Borrowed };
  LateAccess lateAccess = LateAccess::None;
  std::map<Core::PositionKey, std::uint32_t> walked;  // WorldConfig::walksAtMost
  // By (job, stream, shot): the units in a row that held what they published, and whether one had overflowed.
  std::map<std::tuple<JobId, std::uint32_t, std::uint32_t>, std::pair<std::uint32_t, bool>> held;
  std::set<Req> resolving;  // partial insts whose next key has not been asked yet
  std::set<std::pair<Key, std::uint64_t>> evictedTrusted;  // settled evidence, not resident memory
  std::vector<std::vector<Surface>> surfaces;  // per stream
  std::map<RangeId, Range> ranges;  // those there
  std::map<RangeId, std::uint32_t> loadedTimes;
  std::set<std::pair<RangeId, std::uint32_t>> failedRanges;  // by generation
  std::set<Core::PositionKey> described;  // the core has heard of them
  std::uint64_t foreignResident = 0;
  std::uint64_t others = 0;  // what other programs hold on the device now
  std::uint64_t outside() const { return cfg.foreignBytes + others; }
  std::set<Req> triedBesideFree;  // device tickets sampled beside a free on its way back
  std::uint64_t residentUsed = 0;
  std::vector<Req> queuedCopies;
  std::uint64_t errorCount = 0, injected = 0;
  std::uint32_t idlePending = 0;  // idle errors the next non-mark submission carries
  std::vector<Incident> incidents;
  std::vector<IncidentNote> unread;  // final settlement: incidents the core has not read (N2's record)
  Serial doneWindow = 0;             // final settlement: the submission whose onDone runs now (after its outcome)
  std::set<Serial> doneFaulted;      // submissions an error was counted after, inside their onDone
  std::map<JobId, Guard> guards;
  std::uint64_t attributed = 0;
  std::vector<Commit> commits;
  std::map<AttemptId, Inst> insts;  // the latest round's
  std::map<AttemptId, std::uint32_t> roundsOf;
  std::set<AttemptId> refusedOnce;  // positions whose first prepare was refused (by position key)
  std::set<Core::PositionKey> refusedPositions;
  std::set<AttemptId> holdsDiscarded;
  std::set<JobId> editsLive;  // the edit jobs the core has been told of, until they are done
  bool quiet = false;         // the last of them is over and editQuietNs have not passed
  std::map<std::uint32_t, std::uint32_t> begunTo;  // per stream: the last position described (what the core's own flags say)
  // Per start whose verdict has not come (stream, position): its attempt. And those with a clean round, which the core's own
  // flags say too, once it has heard.
  std::map<std::pair<std::uint32_t, std::uint32_t>, AttemptId> startOf;
  std::set<std::pair<std::uint32_t, std::uint32_t>> startsShown;
  std::set<AttemptId> retiredInstances;  // eligibility reached, including a direct handoff to commit
  // Cancels the core took while their attempt lived and had not committed. Digested while the attempt is not gone (the
  // cancel check's verdict on it can still change); once it is gone its cause and its death are final (recordStep).
  std::set<AttemptId> cancelTaken;
  std::vector<std::pair<Req, Serial>> markTrusts;  // onComplete(mark()) waiting: the mark's serial
  std::map<Req, RangeId> markRanges;               // ... of a range's copy
  std::uint32_t usedSubmissionFaults = 0, usedLateFaults = 0, usedRecordingErrors = 0, usedIdle = 0, usedEarly = 0, usedResizes = 0,
                usedRevokes = 0, usedCancels = 0, usedUncommittable = 0, usedDone = 0, usedJobCancels = 0, usedLetGoes = 0, usedLoadSpikes = 0, usedSyncGrow = 0;
  bool loadHigh = false;  // the last load sample the world gave was above the ceiling
  bool spun = false;      // WorldConfig::spin's bit
  bool eagerGuards = true;  // guard writes run with their step when no commit is queued (they commute otherwise)
  // The rank check's record, not state (never digested): with recordEffects, every effect the core emitted since
  // lastEffects was last cleared.
  bool recordEffects = false;
  std::vector<Effect> lastEffects;
  std::string violation;  // set by apply for a breach seen at its moment (an effect on a released frame, ...)
  Witness witness_;

 private:
  // S4 oracle. A scoped frontier is represented by forgetting a served signature:
  // absolute counts would distinguish equivalent states and hide cycles.
  enum Scope : std::uint8_t { FrameRoot, MasterChild, Derived, Device };
  struct Ticket {
    AttemptId att;
    NeedKey key;  // scope, position, role (not the transient attempt or request)
    FrameId frame;
    std::uint64_t bytes;
    bool child;
    bool growth;
    std::uint64_t generation;
    Req request;
    bool load = false;
  };
  std::map<Req, Ticket> tickets;
  std::map<Req, Ticket> retryTurns;  // actual queued retries, through their answer
  // The winner whose Device placement or product creation has the turn, as the world sees it begin (the ticket's Room;
  // at the derived root, the wait itself) and end (the retry's answer), and whether the device refused it or the
  // derived root did; and the product walks already out when it began, which S4 lets finish (it defers new candidates).
  AttemptId turnOf = 0;
  bool turnDevice = false;
  FrameId turnFrame = 0;
  bool turnLoad = false;
  bool walksOnly = false;  // the turn is a creation's
  std::set<Req> walksBefore;
  // S4's hold as the world derives it: the positions that lost to the winner's position while it waited on the device.
  std::optional<Core::PositionKey> lostTo;
  std::set<Core::PositionKey> lostOut;
  std::map<Core::PositionKey, std::multiset<JobId>> revokedFor;  // WorldConfig::countRevocations: by winner's job
  static bool deviceTicket(const Ticket&);
  static std::optional<Core::PositionKey> winnerPosition(const Core&);
  void settleLost(const Core&);
  void beginTurn(const Ticket&);
  void endTurn();
  void acquisition(const Core&, const Effect&, bool product = false);
  void retryTurn(const Core&, const Event&, const std::vector<Effect>&);
  struct Rung {
    unsigned at = 0;
    AttemptId att = 0;
    bool again = false;  // a cold round asked once more at the same rung (the verdict's fresh ask)
    bool told = false;   // that ask was already the one the engine was told is the last
  };
  std::map<NeedKey, Rung> frontier;
  std::map<Core::PositionKey, AttemptId> quietAt;  // the attempt first unwound because its Device refusal stood
  void moved(Scope scope, const Core::PositionKey* from = nullptr);
  std::uint64_t productSize(Key key, bool large, bool spare) const;  // what a walk asks for
  std::uint64_t productUsed() const;
  bool mayHost(const Core&, AttemptId, const Inst&) const;  // every product the instance reads from the store is trusted
  bool host(const Core&, AttemptId, Inst&, const PositionPlan::Hosting&) const;  // the frame's unit takes over its producers
  std::vector<Generation> unitReads(const Core& core, AttemptId att, const Inst& inst, std::uint32_t u) const;
  void ownUnits(Inst&) const;                                         // ... and gives them back
  bool workerPin(Generation kg) const;
  void leaveProduct(Generation kg);
  std::uint64_t heldBytes(Generation kg, std::uint64_t otherwise) const;  // what the store holds it at
  bool collectProducts(Core&, std::optional<std::uint32_t> spontaneous = {});
  bool workerRuns(const Core&, const Effect&) const;
  void observeWait(const Core&, const Event&);
  bool inSetOf(const Core&, AttemptId, RangeId) const;
  void loadChecks(const Core&, const std::vector<Effect>& out);
  void stranded(const Core& core, const Ticket& t, unsigned rung, bool cold);
  unsigned mode(const Ticket&) const;
  bool enabled(const Core&, const Ticket&, bool judging) const;
  std::string returnCheck(const Core&) const;
  std::string finalError(const Core&, const Ticket&) const;
  void post(Event e);
  void absorb(std::vector<Effect>& out);
  void execSched(Core& core, const Effect& e, bool earlyRoom, bool idlePoint = false, bool outgrown = false);
  void applyGuard(const Effect& e);
  void execPool(Core& core, const Effect& e);
  void endPrepare(Core& core, const Effect& e);
  void goAhead(const Core& core, const Event& e);
  void execStream(Core& core, const Effect& e);
  void deliver(Core& core);
  void finalize(Core& core);
  bool endedForRetry(const Sub& s, AttemptId att) const;
  void lostCheck(const Core& core, AttemptId att);
  void finishFrame(FrameId f);
  bool holdOutputs(const Rec& r, Frame& f);  // the hook's holds; false: one was refused
  std::uint64_t announcedCharge(const OutHold& h) const;
  void dropHolds(AttemptId att, std::optional<FrameId> of = {});  // all of them, or one frame's
  void memoryReturned(bool elsewhere = false);  // elsewhere: on the device, not under the frame root
  void serveReturned();  // what memoryReturned serves: under the third form, once the planner has run
  void creditBound(std::uint64_t work, bool copy);
  void editStep(const Core& core, const Event& e, const std::vector<Effect>& out);  // Config::mastersAhead, at each step
  bool lateToCome() const;  // a late job has not arrived yet
  std::string checkNothingHeld(const Core& core) const;
  std::string checkDry(const Core& core) const;
  // A committed copy's master estimate: its range's (r.copy names the copy, set once), 0 for an edit job's range.
  std::uint64_t copyEstimate(Req c) const;
  std::uint64_t rangeEstimate(RangeId id) const;
  const RangeNeed& needOf(RangeId id) const;
  std::shared_ptr<const RangeSet> setOf(const PositionPlan&) const;
  std::vector<Key> wantsOf(const PositionPlan&) const;
  void residentReturned();
  bool liveAnything() const;
  std::uint64_t masterUsed() const;
  std::string coverCheck(const Core& core) const;  // S4's cover sufficiency, after a core step
  // The record as an action found it (recordsBefore), and what the action wrote judged against it (recordStep): a
  // check that reads the record reads only what the digest keeps of it (digestRecord) and what the action itself wrote.
  struct Stamps {
    std::uint64_t gpuDoneNs = 0, commitNs = 0, sinkDoneNs = 0;
  };
  struct RecordsBefore {
    std::map<Core::PositionKey, Stamps> positions;  // each position record's timestamps
    std::vector<std::pair<AttemptId, AttemptRecord>> attempts;
    std::vector<Failure> failures;                          // per cfg.jobs
    std::vector<Generation> standing;                       // the claims' generations that have not ended
  };
  RecordsBefore recordsBefore(const Core& core) const;
  std::string recordStep(const Core& core, const RecordsBefore& before, std::optional<std::uint64_t> eventNs) const;
  std::string passedStep(Core& core, const RecordsBefore& before) const;
  std::string deviceFinality(const Core& core, const JobPlan& jp) const;
  void digestRecord(std::vector<std::uint64_t>& w, const Core& core) const;
  bool lastCoreStep = false;                      // the action just applied was a core step (not state: no digest)
  std::uint64_t masterLim() const { return masterLimited ? masterLimit : cfg.core.frameLimit; }
  std::vector<Part> partsOf(AttemptId att, std::uint32_t unit, std::uint64_t bytes) const;
  std::uint64_t held3() const;  // held bytes: idle, freeing and every frame's chunks
  // An admission's dry run: per part, the chunk it takes and the idle index it comes from (-1: fresh); nothing when a
  // part is not served.
  std::optional<std::vector<std::pair<Part, int>>> dry3(const std::vector<Part>& parts, bool noLoan) const;
  bool credit3(std::uint64_t charge, bool master) const;
  NeedKey ownerOf(AttemptId att, std::uint32_t unit, JobId* job) const;
  void openNeed(const NeedKey& k, JobId job, std::vector<Part> parts, std::uint64_t charge, bool master);
  bool place3(Frame& f, Part p);  // a chunk for a placement past what the frame holds: false when refused
  void planner(const Core& core);
  bool final_() const { return cfg.core.settlement == Settlement::Final; }
  void fireMarks();
  const JobPlan& jobPlan(JobId j) const;
  const PositionPlan& positionPlan(JobId j, std::uint32_t stream, std::uint32_t pos) const;  // of a stream of frames
  Event description(const Effect& e) const;
  // The frame that a position is made for: itself, but for one that makes products ahead (Core::turnOf).
  Core::PositionKey frameOf(const Core& core, const Core::PositionKey& k) const;
  bool makesAhead(const Core::PositionKey& k) const;
  const PositionPlan& planOf(const Core& core, const Core::PositionKey& k) const;
  const PositionPlan& planOf(const Core& core, AttemptId att) const;
  const PositionPlan& planOf(const Effect& e) const;
  std::uint32_t streamOfJob(JobId j) const;
};

// Runs every sequence of the world's actions to its depth (depth-first, each state expanded once at its smallest depth
// seen), checking the invariants after every step and progress and no leak at every final state.
// With a prefix: the actions are applied first (each checked), and the exploration runs from the state they reach (a
// named case whose interleaving lies deep in its world's space: the prefix is a directed walk to it).
Result explore(const WorldConfig& config, const std::vector<Action>& prefix = {});

// A directed walk: at each step `pick` chooses among the enabled actions (an index into them), until `goal` holds or
// the run ends. Returns the actions taken, or nothing when the goal was not reached.
using Pick = std::function<std::size_t(const World&, const Core&, const std::vector<Action>&)>;
using Goal = std::function<bool(const World&, const Core&)>;
std::optional<std::vector<Action>> steer(const WorldConfig& config, const Pick& pick, const Goal& goal,
                                         std::uint32_t maxSteps = 600);

// The trace of one violating run: the actions from the start.
std::string replay(const WorldConfig& config, const std::vector<Action>& trace);

}  // namespace palladion::render::loop::model
