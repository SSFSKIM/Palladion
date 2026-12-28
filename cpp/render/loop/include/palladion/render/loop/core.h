// The frame loop's scheduler core (C12 N4, the frame loop plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md,
// S1): one deterministic state machine that makes every admission, credit, retry, cancellation, revocation, stop, freeze
// and ordering decision. Its inputs are events, each naming the attempt (and so the generation, S13) and the request it
// answers; its outputs are effects. It has no thread, no clock and no lock: the engine's scheduler thread drives it in
// production (engine.h), and the model drives it event by event in tests (tests/model.h), against a model of the layer
// and the sinks written from their contracts.
//
// What it decides, by the plan's items:
//   S3  producer claims by generation (the store, below); a reader in another instance is admitted only once the
//       generation it reads is trusted, or is submitted and expected to stand (Claim::early); the progress winner takes
//       over a claim not yet admitted. Of the frames of a shot, the first that wants a product makes it, whoever asks first
//       (firstWanting), so within a stream a frame waits only for an earlier one.
//   S4  one progress winner (the heads of the open streams: class, then the job's age, then the position); only the
//       winner waits while holding; it revokes others' revocable holdings, never waits on itself, unwinds and goes cold
//       when no independent return can cover its wait; effect leases (what an effect in flight can touch is released
//       only once it returned); draining.
//   S6  the credit ledger before every irreversible master act, a queued upload as prepaid debt carried by its actual
//       carrier, and a flush that needs no grant.
//   S7  eligibility after every carrying submission's final completion; the gate (a device-wide freeze while the count
//       holds an incident the loop has not attributed); attribution failing closed (the interim rule: before N2's
//       incident record every counted error is terminal and attributed to every job live since the count was last
//       read); the commit check is the sink thread's, under the job's lock (the guard effects); stop.
//   S8  interim: no incident is classified, so none is retried.
//   S10 interim trust: the error count read before a producer's first submission and again after its final completion;
//       equal means trusted.
//   S13 attempts and rounds: a draining attempt's events are processed for accounting and never for output.
//
// Every callback the layer or a sink makes posts an event and returns. A callback that runs before the call that caused
// it returns (a room waiter inside whenRoom, a growth answered inside grow) is one more event, matched to its request by
// its token: the core accepts the two in either order.
//
// The interim rules this core runs on (the layer at N2's M3, before its delivery group): every counted error is terminal
// for the jobs it is attributed to; attribution fails closed; trust is the errorCount interval; hold-dependent sink paths
// stay behind the sink seam (sink.h).
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <string>
#include <utility>
#include <vector>

#include "palladion/render/loop/counted.h"

namespace palladion::render::loop {

using JobId = std::uint32_t;
using AttemptId = std::uint32_t;  // never reused: an attempt's generation (S13); 0 is none
using Key = std::uint64_t;        // a product key's dense id (the engine maps ir::Hash to it)
// When a job was last live: the processed count when its last recording or outstanding submission ended (0: never).
// Its one read is against an attribution tag (atOrAfter); the model's digest hashes a mark below every tag it can meet
// as never (tests/model.cpp's World::digest), which is sound only while that is its one read. The type holds it: the
// value leaves only through rawOf, for the model's rank.
class LiveMark {
 public:
  void set(std::uint64_t processed) { v_ = processed; }
  bool atOrAfter(std::uint64_t tag) const { return v_ >= tag; }
  friend std::uint64_t rawOf(LiveMark m) { return m.v_; }

 private:
  std::uint64_t v_ = 0;
};

// The token of one request: every answered effect carries one, and its answer names it. Only the core issues one
// (Core::next, each above every token issued before), and a token is read only by equality, by order and as a map key:
// the model's digest hashes a token by its rank among the tokens present (tests/model.cpp's hashOf), which is sound only
// while nothing reads a token's value. That is held by the type, not by reading: no arithmetic and no conversion to an
// integer, but for the issue, the digest's rank and diagnostics (rawOf). A default token is none.
class Req {
 public:
  constexpr Req() = default;
  constexpr explicit operator bool() const { return v_ != 0; }  // not none
  friend constexpr bool operator==(Req, Req) = default;
  friend constexpr auto operator<=>(Req, Req) = default;
  // The token's value: for the model's rank and for diagnostics, never for a decision.
  friend constexpr std::uint64_t rawOf(Req r) { return r.v_; }

 private:
  friend class Core;  // next() issues
  constexpr explicit Req(std::uint64_t v) : v_(v) {}
  std::uint64_t v_ = 0;
};
using Serial = std::uint64_t;     // the layer's; 0 is none
using FrameId = std::uint64_t;    // the world's name for one gpu::Frame
using RangeId = std::uint64_t;    // a resident range's content id
using SetId = std::uint64_t;      // a set of them (RangeSet); 0 is none

enum class Class : std::uint8_t { Edit = 0, Master = 1 };  // lower is ahead (S5)
// A position's key: the whole (job, the stream's index in it, position), none of it truncated.
using PositionKey = std::tuple<JobId, std::uint32_t, std::uint32_t>;

// The model's mutants (S1's list): each removes one rule, and the model's check named beside it turns red. Off in
// production; the core reads it only where the rule is.
enum class Mutation : std::uint8_t {
  None,
  SkipGate,                  // the commit check skips the gate                                     -> gate
  StopOutsideLock,           // the stop is kept in the core and never reaches the commit check     -> stop
  CancelledCommits,          // the commit check skips "current and not cancelled"                  -> stale
  ReadBeforeTrust,           // a reader in another instance is admitted before its generation's trust -> trust
  KeepClaimOnRefusal,        // a refusal before recording leaves the claim to its dead attempt     -> progress
  NonWinnerWaitsHolding,     // a non-winner's parked holdings are not revocable                    -> progress
  NoColdRoute,               // the winner never unwinds and goes cold                              -> progress
  GrowthBeforeReturnLost,    // a growth answered before grow returned is dropped                   -> progress
  NoDrain,                   // a full ring's sink is never drained                                 -> progress
  TrustFromHook,             // trust taken at the producer's segment hook, not its final completion -> trust
  SettleWhileLive,           // a count change settled at once as idle, while a recording was live -> stop
  ReleaseBeforeLease,        // a frame released before its attempt's effect leases return         -> no refusal
  WinnerWaitsOnSelf,         // the winner waits on its own parked growth                           -> progress
  CommitAfterPackRejection,  // a pack's clean positions committed after another's rejection       -> clean
  RefundDebt,                // a queued copy's debt refunded                                       -> credit
  DebtBlocksCarrier,         // a queued copy's debt left blocking its own carrier (no flush)      -> progress
  PrepareBeforeProducer,     // a unit prepared before its round's producer unit is recorded      -> order
  IgnoreRetry,               // a frame unit's private overflow verdict lost                       -> clean
  WinnerWaitsOnParked,       // the winner waits on a claim whose producer is parked or waiting   -> progress
  // M2's (classes and the layer's reclaim):
  MasterAdmitUnderEdit,      // a master asks a frame admission while an edit item is admissible   -> class
  MasterSubmitUnderEdit,     // a master unit is granted while an edit attempt is not yet submitted -> class
  NoEditDependency,          // an edit waiting on a master producer neither takes it over nor lends it its class -> progress
  NoReclaim,                 // a device with no reclaim thread is never asked to reclaim           -> progress
  RetryRoundsHeld,           // a retry round's holdings are not revocable (M1's rule)             -> progress
  LoadGuardIgnored,          // master work admitted and submitted while the load guard pauses it  -> load
  NoPoolFallback,            // a winner's pool wait no return can end is left waiting               -> progress
  ForecastCharges,           // a frame is accounted at its forecast, its re-read charge ignored   -> charge
  NonWinnerWait,             // a non-winner asks the layer to wait instead of yielding            -> non-yielding
  TwoWaiting,                // another placement waits beside the winner's retry                  -> winner closes stall
  WaitOnYield,               // the first Yield parks on its ticket instead of retrying            -> progress
  ReaderKeepsFailedBinding,  // a rebuilt producer's reader keeps its rejected instance            -> product
  ColdOnPassOpen,            // trade away the pass-open refusal's lineage                         -> progress
  BothWait,                  // overlap the winner's growth and placement                        -> two waits
  DisplacedPlacementWaits,   // a kept placement outlives its winner                             -> lead
  ReAgeReplays,              // every unsuccessful replay goes to the back of the queue           -> progress
  AgeEndsWithReplay,         // a replay that ends unserved takes its position's age along         -> progress
  DoubleCountPlacement,     // add the refusing frame to its own whole request twice           -> progress
  PassingLimitFinal,        // treat the lowered, temporary child as a hard limit              -> progress
  SkipJointAdmission,       // rely on preflight after a sibling increased its charge          -> progress
  PerFrameOnly,             // every unit fits alone, so ignore the round's hard limit          -> progress
  ReturnOwnHoldings,          // count own frames or pins as a Device return                 -> progress
  BareDeviceWait,            // wait on the ticket with no owner-side judgement                    -> progress
  ResidentsCanReturn,        // use E6 even for the owner's permanent ranges                      -> progress
  RecordedBeforeRegister,    // eviction before a Device ticket is registered                    -> device retry
  SkipTicketRecheck,         // a return is visible but its callback has not yet posted Room      -> device retry
  StaleProductSample,       // treat a snapshot with products as independent of later trust    -> return
  SkipReturnsEpoch,         // judge a stale Device snapshot on the same ticket                 -> return
  PendingIsPermanent,        // ignore a device free which has not yet returned                   -> progress
  CountFinal,                // the old lone-bind rule, regardless of an outstanding free         -> progress
  NonWinnerFinal,            // judge while a different position can still return room            -> progress
  EvictPinned,               // pressure forgets that a reader holds the current generation       -> product
  RetryAfterEligible,       // revive a revoked output on its retired frame                    -> retired instance
  PinUntilCommit,           // finished readers keep product pins in the reorder buffer         -> progress
  SkipSupersededRoomCount,  // remove an obsolete request without retiring its waiter           -> product
  EraseBeforeDetach,        // forget the subscription before Room or detach acknowledgement    -> product
  KeepSupersededReads,      // a restarted walk retains the previous generation’s reads         -> product
  AbandonAdoptions,         // a takeover drops the other adopted claims                         -> product
  AdoptsWhatStands,         // ... adopts what the attempt's earlier rounds made, too            -> single flight
  KeepClaimWaiter,          // the superseded reader remains subscribed to an old producer      -> product
  KeepParkedProduct,       // an already consumed Wait survives the takeover                -> return
  SupersededVerdict,       // a pre-takeover walk still judges its obsolete demand             -> return
  RevokeResolversOnly,     // leave product holders parked behind the edit submit gate         -> return
  NoProductDetach,         // wait for a Device return that cannot occur                       -> no leak
  DetachLiveProduct,       // remove a waiting worker's only wake                             -> return
  RawProductCallback,      // a late callback borrows a dead inbox                            -> lifetime
  StrongProductCallback,   // a late callback owns the inbox after shutdown                   -> lifetime
  ProductDeviceAsRoot,     // conflate a Device product ticket with derived capacity          -> return
  AcquireAfterWait,        // a Keep retains more products after a refused acquisition          -> return
  HandlesAfterPost,        // worker retains product handles past its lease answer             -> return
  BlockedResolver,          // wait on the winner from an outstanding resolver                 -> return
  DestroyResolving,         // retire an instance while its resolver lease is still out          -> lease
  UnpinResolving,           // drop a passed generation still held by that worker               -> product
  KeepOldRead,              // retain the old instance until a fresh resolution succeeds        -> return
  OvertakeAdmission,        // a non-winner admitted before the synchronous retry answers       -> return
  WarmRolesOnly,            // newly required cold producer still permitted to borrow            -> device finality
  InflateProductHeld,     // the posted prefix charges an extra component                  -> finality
  EqualProductFinal,        // call an exact fit impossible                                     -> return
  ReplayWarmAgain,          // reset the mode instead of escalating                             -> return
  ClaimExactReplay,         // report exact replay but allow the layer to lend                  -> return
  KeepPartialClaims,        // pressure evicts only trusted products, not partial producers    -> return
  PlacementEvictionOnly,    // no owner pressure for a derived-product wait                      -> progress
  KeepProducts,              // do not evict unpinned generations before judging                   -> progress
  ReturnOnEmission,          // a replacement takes its own victim's room before release reports -> progress
  PostponeOnMaker,           // let a stream of fresh makers keep the winner from revoking        -> progress
  PostponeEveryFree,         // wait on every pending free instead of giving one retry            -> progress
  RevokeDespiteFree,         // re-take a maker before an independent free returns                -> return: revoked for memory a free gives
  DeviceTurnEndsAtRoom,      // a revoked maker takes the winner's room before its retry answers -> progress
  DeviceTurnUntilService,    // a standing Wait continues to gate other candidates                -> device turn
  ImmediateReplay,           // retry a non-winner without a room event                            -> progress
  ReadmitTogether,           // release every refused position's readmission at once              -> progress
  ReleasedTicket,            // retry on the released frame's ticket                             -> progress
  BindAloneLoops,            // unwind the winner instead of keeping its lineage                   -> progress
  BindAloneNoReclaim,        // leave the winner waiting on idle chunks                           -> progress
  RegrowNever,               // a budget-kind refusal after a grant goes cold at once               -> regrow
  RegrowUnbounded,           // ... regrown at its shortfall without a bound                        -> progress
  BindBlockOutlivesJob,      // an edit position's bind block is kept after its job ends            -> progress
  WinnerRoomTaken,           // an attempt behind a refused bind is admitted into its room            -> progress
  ParkHolding,               // ... parked keeping the frames it holds                              -> park
  ReclaimWakesAlways,        // a refused bind's wait woken by every reclaim that frees something    -> progress
  CoverOneShort,             // the winner's cover stops one revocation short of its need            -> cover
  ReserveNotPrechecked,      // a master frame above the lowered limit is asked for (answered never) -> progress
  CoverAtAnswerOnly,         // the winner's waits are covered only when answered (no pool fallback) -> progress
  ReclaimForLiveOnly,        // a reclaim is asked only for a live attempt's wait                   -> no leak
  LentSkipsCredit,           // master work lent an edit's class skips the backlog's bound          -> credit
  StagingKeptAfterCarrier,   // a carried copy's staging is still counted after its carrier ends    -> progress
  DisplacedGrowerWaits,      // a growth wait outlives its attempt's place as the winner             -> lead
  ReadmitWithoutCover,       // a position that lost to the winner is readmitted without the cover   -> progress
  CoverWaitLatched,          // ... its deferral judged again only when the winner's attempt changes -> cover-wait
  CoverReadsHeldOnly,        // ... its room read from frames held only, asks the layer may have placed not counted
  CoverAsksCountedTwice,     // ... the asks the winner's forecast already counts counted again as held -> witness
  // The medium read's fixes to the rule, reverted (worlds cover-same-stream, cover-child-limited):
  LostOnOwnStream,           // any frame of the winner's stream (its own, a later sibling's) is lost-evidence -> witness
  LearnRootRoom,             // a refused bind's need learned from the root's room, not the limiting budget -> cover-need
  // The pool's third form (#455): a unit unwound because a sibling was refused replays without a loan.
  ReplayMayBorrow,           // the replay admits as any admission does, a loan allowed               -> progress
  // #455's fourth form's caller contract: a frame that holds memory and waits on no ticket is ended by its owner without
  // any waiting frame progressing (a finished frame kept for in-order delivery is revocable, S4).
  EligibleHeld,              // a finished frame kept for delivery is not revocable                   -> cover
  // S4's (iii): a queued copy's staging, under a resident wait, is left for a later submission (which needs a pool
  // admission) rather than flushed.
  ResidentWaitStrandsDebt,   // the step's flush drops its resident-wait trigger                       -> resident (iii)
  // The engine's (its trace test's red arm, not the model's): an instantiation with a product answered Never waits on
  // a sibling product's Wait instead of failing, so the two trade the Never for ever       -> the job never ends
  ProductNeverIgnored,
  // A commit in flight cannot be recalled: its answer decides the attempt. Each ends one anyway, so a commit that then
  // wins delivers its position by an attempt recorded dead.
  StopKillsCommitting,       // a job's stop stamps and kills an attempt whose commit is in flight     -> delivered
  CancelKillsCommitting,     // an attempt's cancel stamps and kills it while its commit is in flight  -> delivered
  StopLeavesRefusedOpen,     // a stopped job's commit refused after the stop leaves its position unended -> stopped
  StopRefusalUnstamped,      // ... its live attempt falls through to Superseded with no cause       -> stopped
  // The kept readback hold's (S4, "The core accounts a kept hold as a holding of its own").
  SharesUncounted,           // a frame's share of the queue's memory is not accounted                    -> return
  SharesCountedEach,         // ... or is for each frame, though they use one chunk                       -> charge
  OldChunksStand,            // a chunk that a larger one has replaced is taken to be joined still         -> cover
  HoldUncounted,             // a released frame's kept hold is not accounted                            -> progress
  HoldAsReturning,           // a kept hold is taken for a return under way                              -> progress
  HoldForgottenAtCommit,     // ... is forgotten at the commit's answer, its sink's I/O still to end     -> progress
  HoldDropStale,             // a hold's drop is no fresh evidence for the device judgement              -> progress
  HoldSummedPerHold,         // a released frame's holds are charged a hold, not a chunk (the engine's)    -> charge
  HoldMayBorrow,             // a position whose hold was refused is readmitted with a loan              -> progress
  HoldNoSibling,             // the winner's own kept hold is not judged beside its placement            -> progress
  LostDeliveredOnStop,       // a stopped job's winning commit never ends Delivered (the sink's answer lost) -> delivered
  // The record's checks, each judged where the record is written (the model's recordStep). They show the checks fire;
  // none is known to be a fault that judging at the end of the run would miss.
  GpuDoneOfDead,             // a dead attempt's late GPU completion is stamped on its position's record -> record
  LastCauseWins,             // an attempt's record keeps its last cause, not its first                  -> cause
  CreationUnreported,        // a product creation's owner judgement leaves out the device's report       -> device finality
  LoserReturnsEarly,         // a position that lost on the device starts again beside the winner's wait      -> hold
  ParkedReturnsEarly,        // ... one unwound because it held memory behind the winner's refused bind      -> hold
  LaterRoundNeverFinal,      // a refusal beside frames carried from an earlier round only starts over    -> return
  AnyRoundForgets,           // what a position came down to is forgotten at a round before the refused one -> progress
  LosersComeBack,            // whom a starved winner revokes comes back beside it for ever               -> progress
  UnwindsUncounted,          // the winner starts over for ever where it alone holds what it waits for    -> return
  LastAskHostsAsSeen,        // the last ask hosts no product whose size nobody has met (engine)          -> the trace
  LastAskUnsaid,             // the engine is not told that a refusal of this attempt ends its job            -> progress
  ViewsByNumber,             // the composite steps down to fewer views whatever they need (engine)          -> the trace
  HoldNamesAttempt,          // the hold ends with the winner's attempt, before its cold replay              -> hold
  HoldOutlivesWinner,        // a hold stands after its winner ended or was displaced                        -> hold
  HeldClaimKept,             // a held producer keeps its claim, and the winner waits on it                  -> progress
  ProductTicketPassesTurn,   // a non-winner's product ticket asks again in the winner's device turn         -> return
  CoverSkipsPlacement,       // the winner's next need leaves out what its standing placement still asks      -> return
  AdmitInProductTurn,        // a non-winner is admitted beside the winner's queued Device creation          -> return
  DerivedTicketNoTurn,       // ... walks beside the winner's queued retry at the derived budget             -> return
  SupersededLosesTurn,       // the winner's superseded walk starts again without the turn its ticket began     -> return
  LayoutEndsJob,             // a producer that finds its generation at another layout fails its job           -> product
  SpareEndsJob,              // the store's refusal of a product asked for with room to spare fails its job    -> progress
  WaitSkipsRestart,          // the winner's superseded walk holds no room until it has asked again            -> return
  HostsOneKey,               // of the products a unit publishes only the first follows it                      -> product
  PrepareWhileRunning,       // a unit is prepared again on its frame once it is submitted                     -> frame data
  DryStreamEnds,             // an open stream ends once every position it has is committed                    -> progress
  KeepFinishedClaims,        // a claim stays when its generation has ended and nobody names it                -> claims
  GenerationStartsOver,      // a key whose claim left comes back at its first generation                      -> claims
  TakenOverUnnamed,          // a generation the winner takes over at its resolve is not named as passed       -> passed
  LoadRefusedAsBudget,       // a load the device refused waits as for resident room                          -> progress
  LoadBesideFrames,          // no frame is revoked for a load the device refused                            -> return
  EvictPinnedRange,          // a range is evicted though an attempt's set holds it                          -> lease
  EvictNearerSet,            // ... or though a position ahead of the one that asks names it                 -> evict
  PinBesideShortWinner,      // a loser takes a set nobody holds while the winner waits for resident room        -> progress
  HalfSetLoaded,             // a load starts though its whole set does not fit                              -> progress
  LoadBesideRefused,         // ... or though the budget refused the winner's load, which has asked again       -> progress
  WinnerMissingUncounted,    // ... though the room it takes is what a set ahead still misses                 -> evict
  UndescribedAheadUncounted, // ... or one a position ahead, whose set nobody knows yet, may need               -> resident
  RefusedLoaderKeeps,        // a loser whose load the device refused keeps its set pinned                   -> wait-hold (ii)
  UnpinAtDeath,              // a dead attempt's set is let go while its work is on the device                -> lease
  PinSetUntilCommit,         // ... a finished one's only at its commit                                      -> progress
  RangeTrustedEarly,         // a staged copy is trusted before its carrier has ended                         -> trust
  FailedRangeStays,          // a range whose copy failed is never let go                                    -> progress
  JudgeBeforeEvicting,       // the device's refusal ends a job while a range nobody holds stands             -> device finality
  SettledRangeStaysOpen,     // a settled range stays among those a step walks                               -> index
  RoomNotLookedAtAgain,      // an attempt refused room is not judged again when some may have come           -> index
  AttemptSearchesRecords,    // an attempt's start looks for its position in every attempt's record            -> growth
  OrderKeepsDead,            // the attempts' order is not made again when one of them dies                    -> index
  // One item of what the winner has only by leading (Core::Lead) not let go when the lead passes (its other three are
  // HoldOutlivesWinner, DisplacedPlacementWaits and DisplacedGrowerWaits):
  DeviceTurnOutlivesWinner,  // a placement's turn                                                          -> lead
  ProductTurnOutlivesWinner, // a creation's turn                                                           -> lead
  // One term of what the winner waits to be given (Core::WinnerWait) left out:
  WaitSkipsDevice,           // its ticket at the device                                                    -> hold
  WaitSkipsDeviceRetry,      // ... called, its retry not answered                                          -> hold
  WaitSkipsProducts,         // the products a walk would make in its room                                  -> return
  WalkBesideDerivedWait,     // ... of that, its creation's standing wait at the derived root               -> return
  DeviceAdmitAsRoom,         // an admission the device refused waits as for the frame budget's room            -> return
  JudgeBesideReturns,        // ends a job while another job's memory is on its way back                       -> return
  LayerSaysNever,            // leaves a lone frame to the layer's Never, which memory it cannot see delays     -> return
  JudgeFirstAsk,             // ends an already cold position on its first refusal, not on a fresh ask           -> device finality
  WaitSkipsChild,            // its frame need at the master class's child                                  -> return
  WindowOpensAtOnce,         // a stream's later positions start beside its first                        -> window
  WindowOpensAtSubmit,       // ... once the first one's round is submitted                              -> window
  WindowOpensAtRetry,        // ... once its first retry is made, whatever that one has yet to learn      -> window
  BeginsPastEnough,          // a frame begins though those before it keep the GPU busy                   -> window
  EnoughForEachStream,       // ... those of its own stream alone are counted                            -> window
  StartOpensAtOnce,          // what follows a start (StreamSpec::starts) is made beside it              -> start
  StartOpensAtSubmit,        // ... once the start's round is submitted                                  -> start
  StartWaitsItsTurn,         // a start is submitted after the frames before it                          -> start
  StartRefusedIsPassed,      // ... goes first, but where it gets no credit they take what there is       -> start
  ExtendDropsStarts,         // a stream that grows doesn't hear which of its new positions are starts   -> start
  SecondWaits,               // a second master submission waits beyond T_q                              -> credit
  WaitsBesideEdit,           // one waits beyond T_q while an edit job is live                           -> credit
  WaitsInQuiet,              // ... or before editQuietNs have passed since the last one                 -> credit
  RetryHidesRejection,       // an overflow private to its frame passes for the rejection of its pack    -> clean
  RetryLostToEarlierRound,   // a retry is judged by the submission its own rejection ended, too         -> lost
  CopyLostToRejection,       // a rejection fails the copies its submission carried                      -> lost
  ResizedEveryAsk,           // an instance may be made again at each ask, not once a turn                    -> turn
  LaterFrameFirst,           // a later frame asks for memory that one still being made ahead of it needs    -> turn
  FallbackBesideDead,        // the pool fallback doesn't wait for the frame of an attempt already revoked    -> return
  LeftOutStays,              // a frame waits for what was read ahead for it and it had no use for      -> reads
  HostsBehindLater,          // a frame hosts though it reads what a later one is to make                -> hosting
  WhoeverAsksMakes,          // a product is its first asker's, though an earlier frame wants it too         -> order
  JudgedBeforeTrust,         // a frame too large as it is fails though it reads what isn't trusted yet     -> progress
  WalksAgainAtOnce,          // ... or walks again before that is trusted                                   -> walks
  WalksBeforeDescribed,      // a frame's walk doesn't wait for the wants of an earlier one               -> order
  FirstWalksUntold,          // ... nor a stream's first for those of the next                            -> order
  GivenForgotten,            // a frame that doesn't make what it was given keeps the claim to it           -> claims
  GivenPastItsWalk,          // a frame is given what its walk has already passed without the store       -> walks
  AfterOneClean,             // a shot that had an overflow is trusted to fit again after one clean unit -> trust
  RejectedReadAgain,         // a rejected generation still stands, and whoever is drawn again reads it  -> product
  LostTeachesAlone,          // a frame lost with what it read is taken for one rejected in its pack     -> lost
  LostCommits,               // a frame whose source was rejected is committed as it was drawn           -> clean
  TrustAheadOfSource,        // a product is trusted ahead of what it was made from                      -> trust
  TrustForgotten,            // what couldn't be trusted before its source isn't asked about once that is -> due
  TrustByLaterReads,         // ... waits also for what a later round of its frame came to read         -> due
  OthersAreForGood,          // a frame is given up for what other programs hold, as if they never gave it back -> progress
  OthersForEver,             // ... or waits for them without an end                                    -> progress
  SleepsInFront,             // ... or keeps its place while it waits, before those who have room         -> its test
  LossUnheard,               // a frame whose source is lost before it is submitted is held as if it weren't -> due
  EarlyBehindJudged,         // one made from what an overflowing unit of its frame wrote is read ahead  -> trust
  PackedAgain,               // a position that lost its work to another's rejection is packed again     -> progress
  // What is made ahead (StreamSpec::makesFor):
  WalksBeforeMade,           // a frame's walk doesn't wait for what makes its products ahead            -> ahead
  MakesForItsMaker,          // ... and makes one of them if its maker has to start over during the walk     -> progress
  AheadEndsJob,              // what can't be made ahead ends the job, where the frame would make it     -> progress
  AheadNeverLeads,           // ... is never the winner, though the head frame waits for it              -> progress
  AheadOpensAtOnce,          // ... begins before the start ahead of it has shown its sizes              -> start
  AheadUncounted,            // ... doesn\'t count among what keeps the GPU busy                         -> window
  AheadWinnerCounts,         // ... that the winner's stream needs next waits for what waits for it          -> progress
};
const char* name(Mutation);
// S4's hold on the device is off under the mutants of three older rules that it also backs, so that each still shows
// what its own rule prevents (its test says so).
constexpr bool holdOff(Mutation m) {
  return m == Mutation::DeviceTurnEndsAtRoom || m == Mutation::ReturnOnEmission || m == Mutation::RevokeDespiteFree;
}

// What a job's record counts of the rework other jobs' priority cost it (the coordinator's ruling on point 1: Takeover's
// price, which reopens the form when a master's rework is measured above a few percent of its CPU time), and the pool
// fallback's firings (point 2's liveness rule).
// A job's record of what its work cost and met (S5, S6, point 2's figures). Every field is per job, accumulates over
// the job's life and never resets.
struct JobCounts {
  std::uint64_t takenOver = 0;        // its producers an edit took over (Takeover: their recordings are the rework)
  std::uint64_t droppedUnits = 0;     // recordings it made and never submitted
  std::uint64_t droppedEstimate = 0;  // their estimated GPU time, ns
  std::uint64_t revoked = 0;          // its attempts revoked (S4)
  std::uint64_t poolFallbacks = 0;    // its winner's waits the pool-bound fallback ended by revoking other holders
  std::uint64_t selfUnwinds = 0;      // its winner's partial set the pool-bound fallback unwound (the only holder)

  std::uint64_t bindParks = 0;        // its attempts parked behind a refused bind ahead of them (S4's winner's room)
  std::uint64_t parkUnwinds = 0;      // attempts unwound cold because they held frames where a park holds nothing (parked
                                      // behind a refused bind, or a master round above the edit reserve's limit)
  std::uint64_t bindRefusals = 0;     // record-time refusals of the physical kind (Refusal::Bind: a room condition)
  std::uint64_t budgetRefusals = 0;   // record-time refusals of the budget kind (Refusal::BindBudget, with a shortfall)
  std::uint64_t recordTooLarge = 0;   // positions failed by name as record-too-large (0 or 1: the job then ends)
  std::uint64_t regrows = 0;          // budget-kind refusals after a grant answered by growing at their shortfall
  // Readmissions the cover rule deferred (S4): a position that lost to the winner (revoked by it, or refused at bind
  // while the winner held frames) readmitted only into room that covers the winner's next need as well as its own.
  // Counted once per attempt deferred. Beside revoked, bindRefusals, droppedUnits and droppedEstimate: the waste the
  // rule avoids and the waits it costs.
  std::uint64_t coverDeferrals = 0;
  // Its positions held out after losing to the winner on the device (S4), and the time they were, on the events' clock.
  std::uint64_t deviceHolds = 0, deviceHoldNs = 0;
  // Cancels of an attempt (Event::Kind::CancelAttempt) that lost to its commit: the commit's check had run when the
  // cancel came, and the commit won (its check is the linearisation point). The attempt keeps Cause::None; this is the
  // record that a cancel came too late (S8's and S10's cancels are of suspect output).
  std::uint64_t cancelsLostToCommit = 0;
  // Admissions asked without a loan (Effect::noLoan): the replays of units unwound because a sibling was refused.
  std::uint64_t noLoanAdmits = 0;
  // An edit's: positions refused at bind that kept master admission out until they recorded (S5 across the cold gap),
  // and the core events processed while each did (summed over its blocks: the duration, in events).
  std::uint64_t bindBlocks = 0, bindBlockEvents = 0;
};

// The core's counters (reported by tests and rows; Core::Counters).
struct CoreCounters {
  std::uint64_t attempts = 0, cold = 0, retries = 0, revocations = 0, takeovers = 0, abandoned = 0, freezes = 0,
                failClosedStops = 0, idleSettled = 0, flushes = 0, drains = 0, grants = 0, creditWaits = 0,
                trustWithheld = 0, commits = 0, staleCommits = 0, runnableWaits = 0, parkTakeovers = 0,
                chainTakeovers = 0, siblingWaits = 0, resizes = 0;
  // M2: classes (B17's counts; the first two are the rule's breaches and stay zero), the edit dependency's forms,
  // and the rework they cost.
  std::uint64_t masterAdmitsUnderEdit = 0, masterSubmitsUnderEdit = 0, editTakeovers = 0, inheritedSubmits = 0,
                inheritedEstimate = 0, droppedUnits = 0, droppedEstimate = 0, reclaims = 0, masterAdmits = 0,
                masterSubmits = 0, editAdmits = 0, editSubmits = 0;
  // The load guard: its pauses, and its breaches (a master admission or submission asked while paused: stay zero).
  std::uint64_t loadPauses = 0, masterAdmitsPaused = 0, masterSubmitsPaused = 0;
  std::uint64_t generationsResized = 0;  // generations left because their producer asked for another layout
  std::uint64_t poolFallbacks = 0;  // the pool fallback's firings (point 2's liveness rule)
  std::uint64_t reserveLowers = 0, reserveRaises = 0;
  std::uint64_t bindRefusals = 0, bindWaits = 0, bindWakes = 0;
  std::uint64_t deviceAdmitWaits = 0;  // admissions the device refused (not the frame budget)
  // Parks that hold nothing (S4's winner's room): attempts parked behind a refused bind at admission and at growth;
  // those unwound cold for the frames they held; master rounds the edit reserve unwound cold.
  std::uint64_t bindParksAdmit = 0, bindParksGrow = 0, parkUnwinds = 0, reserveUnwinds = 0;
  std::uint64_t revokedForEdit = 0;  // attempts the cover revoked for an edit winner's wait
  std::uint64_t coverDeferrals = 0;  // readmissions the cover rule deferred (JobCounts::coverDeferrals, all jobs)
  std::uint64_t deviceHolds = 0, deviceHoldNs = 0;  // JobCounts's, all jobs
  std::uint64_t cancelsLostToCommit = 0;  // cancels that lost to their attempt's commit (JobCounts's, all jobs)
  // How the cover rule's deferrals ended: the room returned (winner and its forecast unchanged), the winner's
  // forecast changed, the winner changed (or the waiter became it); and deferrals of a re-ask after a Wait answer.
  std::uint64_t coverEndsRoom = 0, coverEndsNeed = 0, coverEndsWinner = 0, coverReasks = 0;
  // Re-asks deferred whose winner's forecast changed between the ask and the deferral (a Wait answer, then a forecast
  // rise before the wake): reported by the long stage, not asserted (cover-same-stream's comment says why).
  std::uint64_t coverReasksNeed = 0;
  std::uint64_t coverNeedsAbove = 0;  // a refused bind's learned need above its budget's limit: stays zero
  // Revocations, by any path, of an attempt whose readmission was asked while its position was lost (any cause: the
  // winner's cover, the pool fallback, an Eligible frame the head waits behind; reported, not asserted).
  std::uint64_t lostReadmitsRevoked = 0;
  // Stale passes: a lost position's readmission let through at its cover decision by the frames-held-only read that
  // counting the asks in flight would have deferred (0 by construction under the rule; CoverReadsHeldOnly's), and what
  // each readmission met next: recorded; revoked (any path) before recording; answered Wait (a wasted ask, its Wait and
  // a room waiter); its attempt ended some other way. Reported; two-classes asserts the Wait column.
  std::uint64_t coverStalePasses = 0, staleRecorded = 0, staleRevoked = 0, staleWaited = 0, staleOther = 0;
  // Passes the forecast's exclusion decides: the rule's read (the asks of the attempt the forecast is the remainder of
  // counted once, in the forecast) passes where counting them again as held would defer (CoverAsksCountedTwice's).
  std::uint64_t coverExclusionPasses = 0;
  // The most lost positions' asks in flight at once (S4's cover rule: each counts the others' as held until answered).
  std::uint64_t coverLostAsksTogether = 0;
  std::uint64_t displacedUnwinds = 0;  // a grower the winner's place passed from, unwound cold (S4)
  std::uint64_t lossesAtBind = 0;  // a refused bind taken for a loss to the winner (S4's cover rule)
  // The resident store: ranges loaded, those already there when a set was first named, those given up, those of them no
  // frame had read, and the entries walked to choose them.
  std::uint64_t rangeLoads = 0, rangeHits = 0, rangeEvictions = 0, rangesUnused = 0, evictionWalk = 0;
  std::uint64_t loadBytes = 0, loadTasks = 0, loadRefusals = 0;
  std::uint64_t regrows = 0;  // budget-kind refusals after a grant answered by growing again (at most 3 a unit)
  std::uint64_t conservativeYields = 0;  // a conservative master revoked for an edit's head (S5 under the baseline)
  std::uint64_t noLoanAdmits = 0;        // admissions asked without a loan (a replay after a sibling's refusal)
  std::uint64_t othersWaits = 0;         // asks put off because other programs held the device's memory
  std::uint64_t selfUnwinds = 0;         // the pool fallback's winner, its own partial set the only holder, unwound  // refused binds; those that waited; their wakes  // the edit reserve's limit changes
};

// What the step records and never reads (the coordinator's condition on the digest, 2026-12-16): the counters, each
// job's counts, and the bookkeeping that only feeds them (the cover rule's, a bind park's count-once). Every method
// returns void, so no decision of the core can read what it holds, and none of it is in the core's digest: two states
// the digest calls equal differ at most in what this records. The record side reads it through TallyView
// (tally_view.h), which the step's translation unit does not include: a decision that reads a count fails to compile.
class Tally {
 public:
  void add(std::uint64_t CoreCounters::*field, std::uint64_t n = 1) { c_.*field += n; }
  void job(JobId j, std::uint64_t JobCounts::*field, std::uint64_t n = 1) { jobs_[j].*field += n; }
  // A bind park, counted once an attempt (JobCounts::bindParks and the core's park at admission or growth).
  void bindParked(AttemptId a, JobId j, bool grow);
  // S4's cover rule: a readmission deferred (the winner's attempt and its forecast then, plus one; 0 unknown); the
  // rule passed without deferring (how a deferral ended, counted once); an ask made while its position was lost.
  void coverDeferred(AttemptId a, JobId j, AttemptId winner, std::uint64_t needSeen);
  // S4's hold on the device: a position held out at `ns`, and let go.
  void held(const PositionKey& p, std::uint64_t ns);
  void letGo(const PositionKey& p, std::uint64_t ns);
  void coverPassed(AttemptId a, bool isWinner, AttemptId winner, std::uint64_t needSeen);
  void coverAsked(AttemptId a, std::uint64_t needSeen, Req r);
  void coverAnswered(Req r);  // an admission's first answer: a lost position's ask is no longer in flight
  // A lost position's readmission passed on a stale read (marked at its cover decision); an attempt revoked (any path).
  void coverStalePass(AttemptId a);
  void staleOutcome(AttemptId a, int what);  // 1 recorded, 2 answered Wait, 3 ended otherwise
  void revoked(AttemptId a, bool recorded);

 private:
  friend class TallyView;
  struct Cover {
    bool counted = false, waiting = false, asked = false, reasked = false, stale = false, resolved = false;
    AttemptId latch = 0;
    std::uint64_t needSeen = 0, askNeed = 0;
  };
  CoreCounters c_;
  std::map<JobId, JobCounts> jobs_;
  std::map<AttemptId, Cover> cover_;
  std::map<PositionKey, std::uint64_t> held_;  // since when
  std::set<Req> lostAsks_;  // lost positions' asks in flight (CoreCounters::coverLostAsksTogether)
  std::set<AttemptId> parked_;
};

// What an instance needs of the loop, per unit (graph::Unit as the core sees it: N3's L4).
// A frame's share of the queue's memory (gpu.h, "The queue's memory"), which the frames of a queue use one after another: a
// budget is charged for a chunk of it once, the largest of the shares there. One of bytes, one of textures.
struct Share {
  std::uint64_t chunk = 0;  // which (0: none)
  std::uint64_t bytes = 0;  // what the frame is charged for it, by itself
  std::uint64_t size = 0;   // the chunk's
  bool stands = false;      // as the frame was admitted: other attempts' shares join it from then on, and no chunk before it
  bool operator==(const Share&) const = default;
};
using Shares = std::array<Share, 2>;

struct UnitSpec {
  std::uint64_t bytes = 0;     // what admitting its reservation charges the budget (Device::frameCharge, and queueCharge
                               // beside it), by itself; a unit that continues a frame: the growth it needs, charged exactly
                               // (0: none)
  // Of `bytes`, its share of the queue's memory (Share). The units of a frame that have one ask for the same, since each joins
  // the chunk that another of them holds.
  std::array<std::uint64_t, 2> share{};
  std::uint32_t segments = 1;  // all submitted in one call (S3)
  std::uint64_t estimate = 0;  // estimated GPU time, ns (S6)
  // The products it writes into the store, the attempt's claims: a producer's one, or those the frame's own unit hosts
  // (graph::Unit::products). They are trusted, fail and are rejected together.
  std::vector<Key> publishes{};
  bool producer = false;  // made for one product, publishes' only; else the frame's own unit, whatever it publishes
  std::int32_t continues = -1;    // a retry's unit: the previous round's unit whose frame it records on
  bool unjudged = false;          // no verdict of its own can end or repeat what it wrote (graph::Unit::judged is empty)
  std::vector<std::uint32_t> after{};  // units of its round whose products it reads, each before it (graph::Unit::after)
};

// A resident range a frame reads (NX9).
struct RangeNeed {
  RangeId id = 0;
  std::uint64_t bytes = 0;     // what the resident budget is charged for it
  bool staged = false;         // its memory is not mapped: a staging copy of `bytes`, charged until the copy completes
  std::uint64_t estimate = 0;  // that copy's estimated GPU time, ns
  std::uint64_t writeNs = 0;   // how long its loader says it writes, beyond copying the bytes
};
// All that one frame needs resident. It is loaded, pinned and waited for as one, so a frame costs the same whatever the
// scene's size. Two frames that need the same ranges name the same set.
struct RangeSet {
  SetId id = 0;
  std::vector<RangeNeed> needs;  // each range once
  std::string what;              // for the text that ends a job by it: the largest of them, by name
};

struct StreamSpec {
  std::uint32_t positions = 0;
  std::uint32_t ring = 0;  // surfaces in the sink's ring (0: the sink reads bytes)
  bool open = false;       // `positions` are its first ones, and Extend tells of more
  // The positions, rising, whose frames begin something of a size nobody has learned: a film's cut into a shot in 3D. What
  // follows one, up to the next, is described and no more until a round of it is clean, and it is submitted before
  // every other frame of its class but the winner's. The stream's own first position is Config::firstAlone's.
  std::vector<std::uint32_t> starts = {};
  // None: its positions are frames. Else it is the stream of the job (its index) whose frames' products this one makes
  // ahead of them: it has no sink and no positions of its own yet, and gets one for each Ahead of a frame's description
  // that has anything left to make.
  std::optional<std::uint32_t> makesFor = {};
};

struct JobSpec {
  JobId id = 0;
  Class cls = Class::Master;
  std::vector<StreamSpec> streams;  // each delivered in its own order, side by side
  // Of each stream: how many positions from its head on are described, and may have an attempt at once, where those before
  // them, of all its class's streams, do not keep the GPU busy already (Event::enough).
  std::uint32_t window = 4;
  // So many before one are enough though they do not (0: no such bound): where each holds so much memory that one more costs
  // the driver more than it brings. A shot's start waits for nothing all the same.
  std::uint32_t begun = 0;
};

// Why a job failed, by name (S4's impossible requests, S7's stop).
enum class Failure : std::uint8_t {
  None,
  Incident,       // a counted error attributed to it (S7); the text is the count's
  Impossible,     // a request its budget could never hold (S4)
  OthersHold,     // a request that an empty device would hold: other programs held its memory for as long as it waited
  RetryLimit,     // a frame retried past its bound (Config::retryLimit)
  DrainFailed,    // a sink whose consumer released nothing under an active drain (S7's sinks)
  Instantiation,  // an instance could not be made
  Cancelled,      // its client cancelled it
  HoldRefused,    // its output's readback hold refused for good (Never), naming the slot (S2's hold, M1's sinks)
  Sink,           // its sink failed by name: a failed I/O, or an output it could not take (S7's sinks)
};
const char* name(Failure);

// ---- Events ------------------------------------------------------------------------------------------------------

enum class Answer : std::uint8_t { Granted, Wait, Never };
// A record-time placement refusal, by the layer's answer (gpu.h, Refusal; #455's fourth form):
//  - Bind: Wait, a room condition; Event::flag: its ticket is registered, and its Room names the record's request;
//  - HolderEnds: OwnEvent(AHolderEnds). Cannot arise with form B: entrants yield and only the winner retries
//    with Wait. Retained for the pre-form-B layer.
//  - LoansEnd: OwnEvent(LoansEnd): its own loans are the obstacle: redone at once without loans;
//  - BindNever: Never, refused for good on this frame: go cold once, then end by name.
// BindBudget: of the reservation or budget kind, carrying the graph's shortfall (Event::demand): N2's typed refusal
// (#439); the engine maps no answer to it yet.
enum class Refusal : std::uint8_t { None, BeforeRecord, Bind, Counted, Skipped, BindBudget, HolderEnds, LoansEnd, BindNever,
  SourceLost,  // a product it reads had failed when it was recorded: nothing is counted, and its frame is made again
};
enum class Outcome : std::uint8_t { Completed, Failed, Invalidated };
enum class CommitResult : std::uint8_t { Done, Stale, Stopped, Gate, Delivered };

// One counted error as N2's incident record will name it (Device::errors(sinceId)), read only under final settlement:
// the seam that record replaces. It names a recording (its attempt), or the serials it was counted against, or nothing
// outstanding (pending-next: the next non-mark submission carries it).
struct IncidentNote {
  AttemptId recording = 0;
  std::vector<Serial> serials;
  bool pendingNext = false;
};

// A Device refusal needs owner evidence about permanent holdings (including sibling frames).
// Only Bound/Budget admissions and placements are compared with the joint frame limit.
enum class Obstacle : std::uint8_t { None, Root, Frame, Device, Gate, Other };
struct DeviceRoom {
  // pendingFrees: read after Device::reclaim, which waits for the frees other threads make. A free that calls no ticket
  // (of what a refused call had made) is over by then.
  std::uint64_t pendingFrees = 0, makersInFlight = 0, idleBytes = 0, stagingBytes = 0, spareRanges = 0;
  std::uint64_t pinnedProducts = 0;
  std::uint64_t residentUsed = 0;  // for the failure's text alone: no verdict reads it
  // The device's memory as the system tells it (0: it doesn't): all there is, what other programs hold of it, and what this
  // process does.
  std::uint64_t card = 0, others = 0, used = 0;
  bool outstanding() const { return pendingFrees || makersInFlight || idleBytes || stagingBytes || spareRanges; }
};

// What of a frame's products is made ahead of it, by an attempt of its own: a frame waits for what many frames read before
// it holds anything, and others are drawn meanwhile. Each is made for the first frame that needs it.
struct Ahead {
  std::vector<Key> makes;  // products of the frame's own walk
  std::vector<Key> reads;  // ... and what else the walk that makes them may ask for
};

struct Event {
  enum class Kind : std::uint8_t {
    AddJob,          // spec
    Cancel,          // job
    Described,       // stream, pos; the set of ranges the position needs; the products it wants, and which of them are to
                     // be made ahead of it (where a stream does: StreamSpec::makesFor); text: its name to a person
    Instantiated,    // att, req; units (round's), or text on failure; answer Wait: a derived product waits (its ticket
                     // kept); flag: a product was refused, and it had asked for more than it needs (its last ask does not)
    Admitted,        // att, req; answer; frame; value = reserved bytes, or a Wait's whole charge; its obstacle
    Room,            // req: the room waiter of an admission, an allocation, a staging, a placement or a product
    GrowAnswer,      // att, req; answer (Granted, Wait, Never = Refused)
    GrowDone,        // att, req; flag = granted
    Prepared,        // att, req; refusal
    Recorded,        // att, req; refusal (text: a BindNever's reason); value = recording id; flag: a Bind's ticket registered
    Submitted,       // req; serial (0: refused, or skipped when every attempt was dead); value = count before;
                     // copies = the queued copies it carried
    SegmentDone,     // att, unit (round in seg's high half), serial; outcome; errors; retry, reject, demand
    RecordingDone,   // att, unit, round; outcome; errors; retry: a segment of it asked for one (the engine's, not read here)
    SerialFinal,     // serial; outcome; errors
    CountRead,       // value = the device's error count; tag = the core's processed-event count when read
    TrustCount,      // req; value = count after the producer's final completion
    Committed,       // req; commit result; value = count the check read, tag = the processed count when it read it
    Delivered,       // req: the sink reported the commit's I/O done
    SurfaceReleased, // stream, value = surface index
    DrainAnswer,     // req; flag = something was released
    Finished,        // stream
    Released,        // frame: the release effect ran
    Loaded,          // att, req; value = how many of the ranges asked for are there, in order (one that needs a staged
                     // copy is written and not committed). All of them, or: Granted, the rest was skipped for a dead
                     // attempt; Wait, its obstacle (Device, or the resident budget) and demand = the bytes refused; Never;
                     // flag: the writer failed (text)
    CopyQueued,      // req; flag = committed (false: nothing to commit); serial = its own submission when the transfer
                     // queue took it at once (0: queued for the next submission)
    Flushed,         // req; serial; copies
    Revoke,          // att: revoke its revocable holdings (a test's or another stream's winner's)
    CancelAttempt,   // att: discard the attempt and produce its position again (S8's retry, S10's invalidation)
    Reclaimed,       // req; flag = the reclaim step freed something
    LoadSampled,     // value = the one-minute load average, in hundredths (S5's load guard)
    Tick,            // the clock moved (ns): what waits on time alone, the edit reserve's linger, is judged again
    Fail,            // job; value = Failure; text; att (0: none): the engine fails the job by name (a readback hold
                     // refused for good, ignored once that attempt is dead; a sink's failed I/O)
    HoldReleased,    // att, frame: the readback holds it kept for its output out of that (released) frame are dropped, its
                     // commit's I/O ended or DiscardHold ran; value = the charge that came back; reported after the drop
    LetGoIdle,       // every resident range that no described position names and no attempt holds is given up
    Extend,          // job, stream (of the job); an open stream has value positions in all; flag: no more will come;
                     // starts: of the new ones (StreamSpec::starts)
  };
  Kind kind = Kind::AddJob;
  JobId job = 0;
  AttemptId att = 0;
  Req req;
  std::uint32_t stream = 0, pos = 0, unit = 0, round = 0;
  Serial serial = 0;
  Answer answer = Answer::Granted;
  Refusal refusal = Refusal::None;
  Outcome outcome = Outcome::Completed;
  CommitResult commit = CommitResult::Done;
  bool flag = false;
  Obstacle obstacle = Obstacle::None;
  std::uint64_t placementBytes = 0;
  // Instantiated Wait on the derived root: other distinct products in this
  // instantiation and the permanent root limit. value is the refused charge.
  std::uint64_t productHeld = 0, productLimit = 0;
  std::optional<DeviceRoom> room;  // Reclaimed: one post-reclaim sample, never cached between judgements
  bool returning = false;  // Reclaimed: the layer still frees or makes something (idle memory it keeps is no return)
  bool passOpen = false;  // a physical refusal after bind: the recording failed its own outputs
  bool retry = false, reject = false;
  // Admitted: nothing was asked for. Frames have needed more since this instance was sized, and it is made again.
  bool outgrown = false;
  // SegmentDone: the readback hold of the unit's output was refused, not for good (gpu.h: ReadsInHook, AHolderEnds;
  // text: the position, the slot and the action). Released's value is the charge its attempt's kept holds leave.
  bool holdRefused = false;
  Shares shares{};  // Admitted: of `value`, the frame's shares of the queue's memory
  // Described: what tells frames of one kind from others, so what the GPU takes for one says what it takes for the next.
  std::uint64_t shape = 0;
  // Instantiated: so many frames of its shape, unfinished, keep the GPU busy while the next is made (0: not known yet).
  std::uint32_t enough = 0;
  bool fault = false;  // Instantiated: `text` is an error, and not something the job asks for (Engine::faulted)
  std::uint64_t value = 0, tag = 0, demand = 0, errors = 0;
  FrameId frame = 0;
  JobSpec spec;
  std::vector<UnitSpec> units;
  std::shared_ptr<const RangeSet> set;  // Described: null where the position needs none
  bool over = false;  // Instantiated: it doesn't fit as it is, and may once what it reads is trusted (Engine::fitsLater)
  std::vector<Key> leftOut;  // Instantiated: of what was read ahead for it (Core::readAhead), what the walk had no use for
  std::vector<Key> wants;  // Described: the products its walk may ask for that another frame's may too
  std::vector<Ahead> ahead;  // Described
  std::uint32_t pictures = 1;  // Described: how many frames its graph holds, its own and those that it shows (graph.h, a node's context)
  std::vector<Req> detached;  // Reclaimed: no Room was or can still be posted for these obsolete subscriptions
  std::vector<Req> copies;
  std::vector<std::uint32_t> starts;  // Extend
  std::string text;
  std::vector<IncidentNote> incidents;  // CountRead under final settlement: the incidents counted since the last read
  std::uint64_t ns = 0;  // when the world saw it (the record's timestamps; the core reads no clock)
  // The frame's charge (Frame::reserved(), and its share of the queue's memory) as read when the event was posted, after a record, a granted growth or a completion
  // (0: not read). The coordinator's ruling on point 2: the core accounts from what was charged, never from a forecast;
  // a frame is charged beyond its admission's forecast without a growth when a placement lands past its kind's part
  // (or fragmentation needs a new chunk) and when holdReadback tops up a larger lent readback chunk.
  std::uint64_t reserved = 0;
};

// ---- Effects -----------------------------------------------------------------------------------------------------

// Which thread runs an effect in production, and so which may be reordered in the model: the scheduler thread runs its
// effects in order, right after the step that made them; the pool runs its in any order; a stream's thread runs its in
// order.
enum class Lane : std::uint8_t { Scheduler, Pool, Stream };

struct Effect {
  enum class Kind : std::uint8_t {
    // Scheduler
    Guard,        // job; att, pos: the position's current attempt is `att` (0: none); flag: att cancelled
    Stop,         // job: the job is stopped (S7), set under its lock
    Attribute,    // value = the count now attributed (raised after the stops it decided)
    Admit,        // job, att, req, unit; value = bytes (an admission; a wait registers the room waiter at once); flag =
                  // on the master class's child budget (master work under an edit reserve)
    Grow,         // att, req, unit, frame; value = bytes
    Release,      // frame (answered by Released)
    Drop,         // att, unit, round: drop its recording (nothing more of it is submitted)
    ReadCount,    // read the count, tagged with the core's processed-event count (answered by CountRead)
    MarkTrust,    // req: onComplete(mark()) once the producer's final completion is delivered; reads the count there
    CommitCopy,   // req; range (Staged::commit: the copy is queued)
    Flush,        // req (flushUploads; answered by Flushed)
    RetireRange,  // range; att: for whose load or wait it goes (0: it failed, or nobody came for it)
    ReturnSurface,// stream, value = surface: back to the ring unused
    Reclaim,      // req: Device::reclaim(); flag: winner's Device pressure (evict first, then take one snapshot)
    SetLimit,     // value: the master class's frame budget limit (S5's edit reserve: Budget::setLimit on its child)
    // Pool (each holds its attempt's effect lease until answered)
    Describe,     // job, stream, pos; flag = its attempt waits for the start before it (StreamSpec::starts)
    Instantiate,  // job, att, req; flag = cold (demands first); lastAsk
    Retry,        // job, att, req
    Prepare,      // att, req, unit
    Record,       // job, att, req, unit
    Load,         // att, job, stream, pos, req; ranges: each allocated and written, and published where its memory is mapped
    Submit,       // req; entries (att, unit): every segment of each, in order. The step that makes the device's next
                  // non-mark submission while an incident is pending-next stops that submission's jobs under their
                  // locks as it submits (S7); the core stops them again when Submitted reaches it
    // Stream
    Commit,       // job, stream, pos, att, req; value = surface (~0: bytes)
    DiscardHold,  // stream, att: drop a completed output's hold (never given)
    Drain,        // stream, req
    Finish,       // stream
  };
  Kind kind = Kind::Describe;
  Lane lane = Lane::Scheduler;
  JobId job = 0;
  AttemptId att = 0;
  Req probe;  // Reclaim: the winner's kept ticket, to be checked again before a judgement (flag: under Device pressure)
  std::vector<Req> detach;  // obsolete Device product subscriptions (the marks may never move)
  Req req;
  std::uint32_t stream = 0, pos = 0, unit = 0, round = 0;
  FrameId frame = 0;
  RangeId range = 0;
  std::vector<RangeId> ranges;  // Load
  std::vector<Key> makes;       // Instantiate, of a position that makes products ahead: these, and it draws no frame
  bool flag = false;
  // Admit: exact idle chunks or fresh memory only, never a larger idle chunk lent at the pool's bound (gpu.h,
  // Reservation::noLoan, #455). Set for a unit unwound because a sibling was refused, until its position records a
  // round: replayed first, a unit that borrowed the chunk its sibling's room needs would borrow it again.
  bool noLoan = false;
  // Instantiate: memory was refused to an earlier attempt of the position with nothing left to come back, so a refusal of
  // this one ends its job by name. The engine makes it with the implementations that need the least.
  bool lastAsk = false;
  // Prepare and Record: Yield on first entry, Wait only on the winner's same-frame placement retry.
  bool waitOnRefusal = false;
  // Admit: the instance may be made again instead (Event::outgrown). It holds nothing yet, and was not made for this turn.
  bool mayOutgrow = false;
  bool productPressure = false;  // Reclaim: evict store-only generations even before a placement can be asked
  bool remake = false;  // Record: a pass-open failure invalidated this recording's produced bindings
  std::uint64_t value = 0;
  struct Entry {
    AttemptId att = 0;
    std::uint32_t unit = 0, round = 0;
  };
  std::vector<Entry> entries;
};
const char* name(Effect::Kind);
const char* name(Event::Kind);

// ---- The claims store (S3) ----------------------------------------------------------------------------------------

enum class ClaimState : std::uint8_t { Claimed, Admitted, Bound, Submitted, Trusted, Failed, Abandoned };
const char* name(ClaimState);

struct Claim {
  std::uint64_t gen = 0;
  ClaimState state = ClaimState::Abandoned;
  AttemptId producer = 0;
  // Set as its last write is submitted, where that write is expected to stand, and every write of its own frame that it
  // read: nothing judges it, or the shot's have been holding (Core::expectedToStand). So a reader in another frame may go
  // ahead behind it, and only that reader's commit waits for the trust (Core::readable).
  bool early = false;
  std::vector<AttemptId> waiters;  // readers in other instances, that wait for it or have gone ahead behind it
  std::set<PositionKey> consumers;  // distinct positions that read this generation (the record)
};

enum class Resolved : std::uint8_t { Read, Publish, Keep };

// One worker's walk. Only the core changes it, under the claim lock; the
// effect lease keeps it alive. No device handle crosses into this state.
struct ProductWalk {
  Req epoch;
  std::set<std::pair<Key, std::uint64_t>> pins;
  std::uint64_t held = 0, request = 0;
  Obstacle obstacle = Obstacle::None;
  bool waiting = false, never = false, error = false;
};

struct ProductOffer {
  std::uint64_t stored = 0;  // generation with a handle, if any
  bool sameLayout = true, fresh = false, renewing = false;
};

struct ProductStep {
  Resolved answer = Resolved::Keep;
  std::uint64_t gen = 0;
  bool acquire = false, pin = false;
  bool takeTicket = false, saveLineage = false, explain = false;
  // The generation asked for was held at another layout and is left behind: its holder gives it up, then asks again.
  std::uint64_t reopened = 0;
};

// ---- The credit ledger (S6) ---------------------------------------------------------------------------------------

struct Ledger {
  std::uint64_t tq = 4'000'000;  // T_q, ns
  std::uint64_t backlog = 0;     // master estimates granted and not yet returned, debt included
  struct Grant {
    std::uint64_t estimate = 0;
    Serial serial = 0;  // bound once its submission is made
    bool debt = false;  // a queued copy's prepaid debt
    Req submission;      // the Submit effect that carries this master unit (0: a copy's, or an edit's)
  };
  std::map<Req, Grant> grants;
  // Edit attempts not yet submitted (S5: while any is, no master unit is granted), set by the core before it asks.
  std::uint32_t editWaiting = 0;
  // `c` is the class the act is decided at (an edit's, or a master's that an edit depends on, passes the gate S5 sets);
  // `charged` is what the backlog would carry of it, held to T_q (S6, no backfill) whatever class decides it.
  bool fits(Class c, std::uint64_t charged) const;
  // `charged` is what the backlog carries: a master job's estimate, whatever class it was decided at (the backlog an
  // edit's bound is stated against counts master work that runs ahead of it, lent the edit's class or not).
  void grant(Req r, std::uint64_t charged, bool debt = false, Req submission = {});
  void refund(Req r);
  void bind(Req r, Serial s);
  void retire(Serial s);  // a serial's final completion returns every grant and debt it carried
  std::uint64_t uncarriedDebt() const;
  std::uint32_t submissions() const;  // master submissions granted and not yet final: a round's units, or a pack's, are one
  std::uint64_t debt() const;         // the estimates of the copies among the grants, carried or not
};

// ---- The core -----------------------------------------------------------------------------------------------------

// ---- The record (the plan's M1 "The record": identity, source, stages, end, warmth, cause) -------------------------

enum class Source : std::uint8_t { Produced, Hold, Repeat, Cache };   // M1 produces every position
enum class End : std::uint8_t { None, Committed, Delivered, Abandoned };
// Why an attempt ended other than by its commit. Overflow, a backend fault and a Metal timeout are each their own.
enum class Cause : std::uint8_t {
  None, OverflowGrowth, OverflowCapacity, BackendFault, MetalTimeout, PackRejection, LostSource, Revoked, Cancelled,
  Stopped, RefusedBeforeRecord, BindRefused, Superseded,
  RecordTooLarge,  // a cold placement refused for good
  HolderEnds,      // a placement answered OwnEvent(AHolderEnds): its scope stalled, this frame ended
  LoansEnd,        // a placement answered OwnEvent(LoansEnd): redone without loans
  HoldRefused,     // its output's readback hold was refused in the hook, its chunk lent: redone without a loan

};
const char* name(Source);
const char* name(End);
const char* name(Cause);

struct StageNote {
  enum class Stage : std::uint8_t { Describe, Instantiate, Prepare, Record, Admit } stage = Stage::Describe;
  AttemptId att = 0;
  std::uint32_t unit = 0;
  bool done = true;
  std::string reason;  // skipped: why
};
struct PositionRecord {
  Source source = Source::Produced;
  std::vector<StageNote> stages;
  End end = End::None;
  AttemptId by = 0;           // the attempt that committed it
  std::uint64_t gpuDoneNs = 0;   // the GPU queue's completion of its last submission
  std::uint64_t commitNs = 0;    // its commit check
  std::uint64_t sinkDoneNs = 0;  // its sink's completion (delivered)
};
struct AttemptRecord {
  JobId job = 0;
  std::uint32_t stream = 0, pos = 0;
  bool cold = false;  // a cold re-admission is cold
  Cause cause = Cause::None;
};
// One line per processed event: who it names.
struct LogLine {
  std::uint64_t seq = 0, ns = 0;
  Event::Kind kind = Event::Kind::AddJob;
  JobId job = 0;
  std::uint32_t stream = 0, pos = 0;
  AttemptId att = 0;  // its generation
  Req req;
};
struct ReaderCount {
  Key key = 0;
  std::uint64_t gen = 0;
  std::uint32_t consumers = 0;  // distinct positions that read it, not a list's arity
};

// How a submission's errors settle (S7, S8, S10). Interim is the layer on main (N2 at M3): an error counted before a
// submission's final completion may still land in it, so trust is the count interval up to that completion and a
// change of the count nobody can name fails closed. Final is N2's delivery group (M3d), modelled behind this setting
// until it is on main: the outcome is final at the final completion, an error counted after it (inside onDone) belongs
// to what is still outstanding or is pending-next, and each incident is read with what it names.
enum class Settlement : std::uint8_t { Interim, Final };

// Takeover: the edit takes the claim over (the master producer's attempt is revoked with its unsubmitted round, the
// generation moves to the edit's instance; S3's takeover widened from the winner's to any edit's). Inherit: the producer
// takes the edit's class for its whole round (the prerequisite prefix), admitted and submitted as edit work.
enum class ReserveForm : std::uint8_t { None, WhileLive, Standing };
const char* name(ReserveForm);

enum class EditDependency : std::uint8_t { Takeover, Inherit };
const char* name(EditDependency);

struct Config {
  std::uint64_t frameLimit = 0;     // the frame budget's limit (S4's view of it)
  std::uint64_t residentLimit = 0;  // the resident budget's
  // What one Load asks for at most, in bytes and in RangeNeed::writeNs, whichever ends it first, unless its first range
  // alone is more (0: no limit): a set loads on several threads. It also bounds an edit's wait behind a master's loads
  // (a cut that decodes its pictures): the pool takes an edit's work first and keeps a thread for it while one runs, so
  // only an edit that comes while every thread loads waits, and then for one of these.
  std::uint64_t loadBytes = 8u << 20;
  std::uint64_t loadNs = 2'000'000;
  std::uint64_t reportedBudget = 0;  // device's report at open: diagnostic only, not a hard limit
  std::uint64_t tq = 4'000'000;
  std::uint32_t packMax = 1;        // units per submission (S3: off by default)
  // Retries of one frame. A frame goes as far as the first of its stages that ran out of room, so a new scene may take one
  // retry for each: a blurred frame with glass and a sky has eight (its rays' structures and surfaces, the shares and key
  // views, the sky, the view; and the last four again for what its second view opens). A frame that shows others, as insets or
  // in a passage, has the stages of each: so many for every one of them (Event::pictures).
  std::uint32_t retryLimit = 8;
  bool transferQueue = false;       // a committed copy goes at once in a submission of its own
  // keep_clean_pack_segments (S7): a serial that is not Completed and has no counted incident (a pack's rejection)
  // keeps its clean Completed segments; only the rejected recording's position goes cold, with its dependents. Off
  // until N2's delivery group gives its written guarantee and its two tests pass on every executor; off, every position
  // with work in such a serial goes cold and the pack's outputs are quarantined.
  bool keepCleanPackSegments = false;
  Settlement settlement = Settlement::Interim;
  // How an edit's dependency on a master producer that has not submitted its last write is served (the plan's entry
  // condition "priority must reach the work an edit depends on"; the form is chosen on measured rework, M2).
  EditDependency editDependency = EditDependency::Takeover;
  // The layer's reclaim thread (DeviceOptions::reclaimThread). Without one, the core asks Device::reclaim() when an
  // admission waits and no frame of the device is in flight (gpu.h, Budget "Release").
  bool reclaimThread = true;
  // Enabled by the engine and every pooled model. A plain budget has no loans.
  bool noLoanAdmission = false;
  // S5's load guard: master admission and master submission pause while the sampled one-minute load is above this
  // (PALLADION_LOAD_CEILING, in hundredths), and resume once it is below 0.9 of it. 0: nothing pauses.
  std::uint64_t loadCeiling = 0;
  // A stream starts with one position, which so gets the pool's and the GPU's first turn, and its window opens once a
  // round of that position is clean. A frame can overflow several times over, each time by a pool that the one before
  // hid, so a scene whose sizes nobody has learned loses one frame to them and not a window of them. On in the engine;
  // off in the model's worlds that need several positions to start together. A master's first frame walks once the next one
  // is described: what the two share it then stores, and keeps to itself only what is its own. An edit's doesn't wait, since
  // its first picture is what an author waits for. The rest of the window is described while the first is on the GPU.
  bool firstAlone = false;
  // How many frames are enough before one of a shape that has not been told of (Event::enough). 0: as many as there are.
  std::uint32_t untold = 0;
  // A later frame asks for no memory that a frame still being made ahead of it is known to need (Core::neededAhead). Off
  // in the model's worlds that reach their case only without the rule: a later frame that holds such memory first. In the
  // engine it still does where an edit comes after it, or nothing has shown the size of the one ahead, or that one waits
  // for a claim.
  bool leaveRoomAhead = true;
  // What a judged unit published is read ahead of its verdict (Claim::early) where the shot's writes have been holding:
  // the last `standsAfter` units of the shot that published something came through, or `standsAfterOverflow` once one of
  // them has overflowed. A wrong guess costs the frames in flight behind it, which are drawn again. ~0u: never ahead.
  std::uint32_t standsAfter = 1;
  std::uint32_t standsAfterOverflow = 16;
  // Beyond T_q: master work is also granted while at most this many other master submissions are outstanding, whatever
  // the estimates, so the GPU finds the next frame waiting when one ends. Off while an edit job is live and for
  // `editQuietNs` after the last one ended (the core reads time only from its events). 0: T_q alone.
  std::uint32_t mastersAhead = 0;
  std::uint64_t editQuietNs = 0;
  // The conservative scheduler (M2's baseline): one attempt at a time on the device, windows of one, no packs.
  bool conservative = false;
  // S5's edit reserve: memory master frames may not take, by lowering the master class's frame budget (its child of
  // the frame budget) by `reserveBytes`: never (None); while an edit job is live and `reserveLingerNs` after the last
  // one ends (WhileLive; the core reads time only from its events); or always (Standing).
  ReserveForm reserveForm = ReserveForm::None;
  std::uint64_t reserveBytes = 0;
  std::uint64_t reserveLingerNs = 0;
  // Where the device refuses what would fit if other programs held none of its memory, the position is asked again every
  // `othersGapNs`. Between two asks it holds nothing and comes before nobody. Refused `othersForNs` after the first time and
  // later, its job ends as Failure::OthersHold.
  std::uint64_t othersGapNs = 2'000'000'000, othersForNs = 600'000'000'000;
  Mutation mutation = Mutation::None;
  bool log = false;                 // keep the per-event log: for a test, since it grows with every event
};

enum class Phase : std::uint8_t {
  Candidate,      // taking its surface and ranges
  Instantiating,  // an Instantiate or Retry effect in flight
  WaitingClaims,  // its reads in other instances are not yet readable (Core::readable; holds no frame)
  Admitting,      // its units admitted, or grown, one by one
  Preparing,
  Recording,
  Recorded,       // every unit recorded; units submitted by credit, in order
  Submitted,      // every unit submitted
  Final,          // every carrying submission final; trust reads outstanding
  Eligible,       // may commit
  Committing,     // its commit effect is out
  Committed,
  Draining,       // dead: waits for its effect leases and its submitted work
  Gone,
};
const char* name(Phase);

enum class Death : std::uint8_t { None, Revoked, Cold, Cancelled, Stopped, Affected, Superseded };

// The entries stepped over by walks of what the core keeps of its past, by what they are (counted.h).
struct Visits {
  std::uint64_t attempts = 0, records = 0, claims = 0, ranges = 0, submissions = 0, jobs = 0, streams = 0, positions = 0;
  std::uint64_t live = 0;  // the live attempts: not the past, but walked once an attempt and more
};

class Core {
 public:
  explicit Core(Config config);

  // Processes one event and runs the decisions it enables; the effects it made are appended to `out`.
  void step(const Event& e, std::vector<Effect>& out);

  // Resolve, as the resolver of an instantiation in flight for `att` calls it (under the store's lock in production):
  // Publish (`att` claims the key at a new generation) or Read (an existing generation; `att` waits for its trust unless
  // `att` produced it). The progress winner takes over a claim not yet admitted (S3).
  Resolved resolve(AttemptId att, Key key);
  // Before a walk asks for anything: of the products that its position may read, all that another attempt has submitted
  // the last write of are read at once, so that the walk asks for none of them by itself. Gives the generation of each;
  // 0: the walk asks. What it then has no use for, it hands back (Event::leftOut).
  std::vector<std::uint64_t> readAhead(AttemptId, const ProductWalk&, const std::vector<Key>&);
  void leaveOut(AttemptId, const std::vector<Key>&);  // ... or in the middle of the walk
  // Whether `att` may make its products in its frame's unit though it reads this one, which is not trusted yet: an earlier
  // position of its stream makes it. Hosting could close a circle of waits only through a frame that waits for a later
  // one. A frame waits as a whole, whatever it hosts: no unit of it is admitted while one of its reads isn't ready.
  bool madeAhead(AttemptId att, Key key) const;
  // The walk of `att` made this one inside its own unit, or did without the store: it asks for it no more.
  void keptOwn(AttemptId att, Key key);
  // A single critical section: ask, perform the requested acquisition
  // (if any), then commit its actual components or report its refusal.
  ProductStep productAsk(AttemptId, ProductWalk&, Key, ProductOffer);
  void productAccepted(ProductWalk&, Key, const ProductStep&, const std::vector<std::uint64_t>& components,
                       std::uint64_t alignment = 256) const;
  ProductStep productRefused(AttemptId, ProductWalk&, Key, ProductStep, bool waits, Obstacle, std::uint64_t) const;
  Answer productResult(const ProductWalk&, std::uint64_t limit, Event&) const;
  // A pass stopped after binding an output. Its instance gets a fresh generation of that exact layout;
  // other readers re-resolve. As for resolve, called by the worker under the store lock.
  std::uint64_t renewFailedProducer(AttemptId att, Key key);
  // Called under the same store lock as resolve. A trusted generation is evictable only after its last instance.
  bool evictProduct(Key key, std::uint64_t generation);
  // The generations that passed since the last call: failed, abandoned, taken over or evicted, each once. A store lets go
  // of what it keeps of these and need look at nothing else, as long as it adds a generation only under the lock its
  // productAsk was answered under: that one stands.
  std::vector<std::pair<Key, std::uint64_t>> takePassed() { return std::exchange(passed_, {}); }

  // ---- Reads (the model's invariants and the engine) ----
  std::uint64_t processed() const { return processed_; }
  std::uint64_t attributed() const { return attributed_; }
  std::uint64_t pendingNext() const { return pendingNext_; }  // an incident the next non-mark submission carries
  // Which pending incident: it changes each time one becomes pending, so the engine's upload lock carries each once
  // (a flush or submit made before the core processed the previous carrier must not carry it again).
  std::uint64_t pendingGeneration() const { return pendingGen_; }
  // The count of request tokens issued (the model's rank check reports a gap above the tokens present).
  std::uint64_t issuedRequests() const { return reqs_; }
  // The processed-event counts attribution compares (the model canonicalises event tags against them).
  std::vector<std::uint64_t> attributionMarks() const {
    std::vector<std::uint64_t> m{attributedTag_};
    for (const auto& [id, j] : jobs_) m.push_back(rawOf(j.lastLive));
    return m;
  }
  bool quiescent() const;  // every job finished or failed, nothing held
  bool trusted(Key, std::uint64_t generation) const;  // whether that generation of a product is stored and good
  bool atRest() const;  // the same but for jobs still open: a stream of theirs has run dry
  // S4's waits, as a state property (the model judges it after every step): empty while they hold, else the clause
  // broken. (leadHolds has the first clause: only the winner waits while holding.) (ii) A parked non-winner holds only
  // what is revocable or what its own submitted work uses, and one whose load was refused holds no set. (iii) While an
  // attempt waits for resident room, no resident return waits on a pool request.
  std::string waitHolds() const;
  bool jobDone(JobId) const;
  std::size_t openJobs() const { return openJobs_.size(); }
  // A position that waits for memory other programs hold: what was refused, as the device's room was then, how often since
  // `since`, and when it is asked for next (both on the events' time). It is over once its round is recorded.
  struct OthersWait {
    std::uint32_t asks = 0;
    bool gone = false;  // at the last refusal nobody else held any
    std::uint64_t since = 0, next = 0, refused = 0;
    DeviceRoom room;
  };
  std::optional<OthersWait> othersWait(JobId) const;  // of its streams' heads, the first that waits
  std::uint64_t dueNs() const;  // when a Tick is needed next (0: none is)
  bool loadPaused() const { return loadPaused_; }  // the load guard holds the master jobs back
  Failure failure(JobId) const;
  std::string failureText(JobId) const;
  // The position that ended the job, where one did: (stream of the job, position).
  std::optional<std::pair<std::uint32_t, std::uint32_t>> failedAt(JobId) const;
  std::uint32_t committed(JobId, std::uint32_t stream) const;
  std::uint32_t positions(JobId, std::uint32_t stream) const;  // how many it has, so far where it is open
  const Counted<std::map<Key, Claim>>& claims() const { return claims_; }
  const Ledger& ledger() const { return ledger_; }
  bool attemptDead(AttemptId) const;
  std::uint64_t lastRound(AttemptId) const;  // what the last frame made of its stream asked for (0: none yet)
  std::uint64_t lastRoundShare(AttemptId) const;  // ... of it, what frames use in turn
  Phase phase(AttemptId) const;
  std::uint64_t holdCharged(AttemptId a) const {  // what its kept holds are counted at, their frame released
    const auto it = holds_.find(a);
    return it == holds_.end() ? 0 : it->second.bytes();
  }
  std::uint64_t heldBytes() const;       // the frame budget as the core sees it held: the frames, and the kept holds
  std::uint64_t childHeldBytes() const;  // of those, what the master's child of it holds
  bool needsInstance(AttemptId) const;  // source pins end once every reader and trust check is done
  std::uint32_t attemptLeases(AttemptId) const;
  // The ring surface the attempt took as a candidate (its stream's sink's index), -1 for none: what the engine binds to
  // a surface output root (InstanceContext::surfaces).
  std::int32_t surfaceOf(AttemptId) const;
  JobId jobOf(AttemptId) const;
  AttemptId current(JobId, std::uint32_t stream, std::uint32_t pos) const;
  std::uint32_t liveAttempts() const;  // attempts neither dead nor committed
  // Live attempts parked behind a refused bind (no request out) that hold frames: none, ever (the model's park check).
  std::vector<AttemptId> parkedHolders() const;
  // What the progress winner waits for, in bytes of the frame budget: each unit's room wait or growth wait (S4).
  std::vector<std::uint64_t> winnerRoomNeeds() const;
  std::vector<Req> winnerWaitReqs() const;  // the requests those waits are answered under (Room, GrowDone)
  // Attempts the cover rule defers whose deferral no longer holds (the room covers both, it is the winner, or its
  // position no longer lost): none, ever, after a step (the model's cover-wait check: no waiter sleeps past its end).
  std::vector<AttemptId> staleCoverDeferrals() const;
  // What has become due and nobody acts on: none, ever, after a step of the core (the model's due check). An edit may wait for what a
  // frame has made and hold that frame's next submission back meanwhile, so neither may be left for that submission.
  std::vector<AttemptId> unaskedTrust() const;   // made a product in a round that has been judged, clean, all that round read trusted
  std::vector<AttemptId> unheardLosses() const;  // read what has failed or was replaced, with nothing of its own under way whose end would see that
  // S4's hold on the device: the position they lost to (while any is held), and the positions held.
  std::optional<loop::PositionKey> heldFor() const;
  bool winnerStarved() const;  // Position::unwound, starved
  std::vector<loop::PositionKey> heldOut() const;
  // The attempts whose device turn, or whose product turn, stands (0: none): no new candidate starts meanwhile.
  AttemptId deviceTurn() const { return lead_.deviceTurn; }
  AttemptId productTurn() const { return lead_.productTurn; }
  // Each position that has something only the winner may have, and what (Lead, with the two waits beside it).
  std::vector<std::pair<loop::PositionKey, std::string>> leadHolds() const;
  std::uint64_t frameCharged(FrameId) const;  // what the core counts a frame as charged (0: no such frame)
  // The progress winner's position, if any open stream has a head.
  std::optional<std::pair<JobId, std::uint32_t>> winnerHead() const;
  loop::PositionKey keyOf(std::uint32_t stream, std::uint32_t pos) const;  // of a stream index (winnerHead's)
  AttemptId winnerAttempt() const;
  // A stream's head and where its attempt stands (none: a Candidate): the model's check of when a window
  // opens.
  struct Head {
    std::uint32_t pos = 0;
    Phase phase = Phase::Candidate;
  };
  Head head(std::uint32_t stream) const;
  // The frame that a position is made for, by its stream and position: itself, but for one that makes products ahead.
  struct Turn {
    std::uint32_t stream = 0, pos = 0;
    bool frame = true;
  };
  Turn turnOf(std::uint32_t stream, std::uint32_t pos) const;
  std::uint32_t streamOf(JobId, std::uint32_t stream) const;  // the index of a job's stream among all
  // Whether a position waits for those before it, enough of them unfinished to keep the GPU busy (Event::enough).
  bool enoughBefore(std::uint32_t stream, std::uint32_t pos) const;
  using Counters = CoreCounters;
  // What the step recorded (the counters, each job's counts, the cover rule's bookkeeping): write-only here; the
  // record side reads it through TallyView (tally_view.h).
  const Tally& tally() const { return tally_; }

  // The record.
  using PositionKey = loop::PositionKey;
  const Counted<std::map<PositionKey, PositionRecord>>& positionRecords() const { return posRecords_; }
  const Counted<std::map<AttemptId, AttemptRecord>>& attemptRecords() const { return attRecords_; }
  const std::vector<LogLine>& log() const { return log_; }
  std::vector<ReaderCount> readers() const;
  // A product's generation that failed or was abandoned, whose claim no attempt names: none stands after a step.
  std::vector<Key> finishedClaims() const;
  std::vector<Key> waitsOn(AttemptId) const;  // the products whose trust it waits for
  // A claim held by an attempt whose instance doesn't make the product, with no instance to come that could: its askers
  // would wait for as long as the attempt lives. None stands after a step.
  std::vector<Key> unmadeClaims() const;
  // What a step walks in place of the whole (openJobs_, openStreams_, openRanges_, unfinished_), against the whole: empty
  // while they agree, else what differs.
  std::string indexFault() const;
  Visits visits() const;
  // The resident memory as the core counts it: every range asked for or there, with the staging of its copy.
  std::uint64_t residentHeld() const { return residentHeld_; }
  // The live sets and the idle ones, and the entries the idle ones still list: what bounds them is residents().
  std::size_t liveSets() const { return sets_.size(); }
  std::size_t idleSets() const { return idle_.size(); }
  std::size_t residents() const { return ranges_.size(); }
  bool pinsSet(AttemptId) const;
  Req loadWaitOf(AttemptId) const;  // the ticket its refused load waits on
  // The range is there and no attempt's set holds it (the model's check of what a judgement left).
  std::vector<RangeId> unpinnedRanges() const;
  static PositionKey positionKey(JobId j, std::uint32_t stream, std::uint32_t pos) { return {j, stream, pos}; }

  // A digest of the whole state (the model's visited set). A request token's word is its value, and its index is
  // appended to `reqAt`: the caller hashes it by its rank among the tokens present (Req).
  void digest(std::vector<std::uint64_t>& words, std::vector<std::size_t>& reqAt) const;
  // The live attempts, their phases and their units' waits (a stuck run's report).
  std::string describe() const;

  const Config& config() const { return config_; }

 private:
  friend struct EngineTestPeer;  // seed the synchronous product fixture's prior generations
  // What frame memory is to be taken: some frames' own, and the largest share of each kind, which they use in turn.
  struct Need {
    std::uint64_t own = 0;
    std::array<std::uint64_t, 2> share{};
    bool noLoan = false;  // asked for without a loan
    std::uint64_t whole() const { return own + share[0] + share[1]; }
    Need& operator+=(const Need& n) {
      own += n.own, noLoan |= n.noLoan;
      for (int k = 0; k < 2; ++k) share[k] = std::max(share[k], n.share[k]);
      return *this;
    }
    // At least so much altogether, the shares as they are.
    Need& atLeast(std::uint64_t bytes) { return own += bytes - std::min(bytes, whole()), *this; }
  };
  struct Unit {
    UnitSpec spec;
    FrameId frame = 0;
    bool admitted = false, grownOk = false;  // grownOk: a continuing unit's growth is granted (or none was needed)
    Req req;                               // admission, growth or kept placement request outstanding
    bool kept = false;  // keep this frame and retry with Wait until the placement succeeds or the attempt ends
    Obstacle obstacle = Obstacle::None;  // only a registered Wait retry can give caller-side evidence
    bool deviceAsk = false;  // an admission asked again after its Device ticket was called: its answer ends the turn
    std::uint64_t requestBytes = 0;  // placement or Bound/Budget admission, never an incremental shortfall
    bool remake = false;
    Req postponed;  // first Device ticket on which a pending free was given one more retry
    enum class Wait : std::uint8_t { None, Admit, Room, Grow, GrowDone, Placement } wait = Wait::None;
    bool roomSeen = false;                     // its room waiter ran before the admission's answer
    bool noLoanAsked = false;                  // its admission was asked without a loan (Effect::noLoan)
    bool onChild = false;                      // asked for on the master class's child budget (the edit reserve)
    bool granted = false;                      // a growth of its frame was granted (a grant's guarantee is owed)
    std::uint8_t regrows = 0;                  // budget-kind refusals after a grant answered by growing again
    bool refusedDone = false;                  // a refused recording's onDone is still to come (before it records again)
    std::optional<bool> growDone;              // a growth's done callback ran (before or after its answer)
    bool prepared = false, preparing = false, recording = false, recorded = false, recLive = false;
    bool submitting = false, submitted = false, done = false, dropped = false;
    Serial serial = 0;
    Req grant;
    std::uint32_t segsDone = 0;
    Outcome outcome = Outcome::Completed;
    std::uint64_t errors = 0;
    bool retry = false, reject = false;
    std::string holdRefused;  // its output's readback hold was refused in the hook: which, by name
    std::uint64_t demand = 0;
    std::uint64_t countBefore = 0;
    bool early = false;  // submitted: what it publishes may be read ahead of its trust (Claim::early)
    bool trustAsked = false, trusted = false;
    Req trustReq;
  };
  struct Round {
    std::vector<Unit> units;
    std::uint32_t reads = 0;  // how many of Attempt::reads there were as it was made: what it made was made of those
  };
  struct Attempt {
    AttemptId id = 0;
    JobId job = 0;
    std::uint32_t stream = 0, pos = 0;
    Class cls = Class::Master;
    Phase phase = Phase::Candidate;
    Death death = Death::None;
    bool cold = false;            // instantiated with its demands first (S4's cold route)
    bool lastAsk = false;         // Effect::lastAsk: only a refusal of such an attempt ends its job by name
    bool exact = false;           // it began with Position::exactReplay: none of its frames is lent a larger chunk
    bool coverDeferred = false;   // the cover rule defers its readmission now (judged again at every pump)
    // A derived product its instantiation needs was answered Wait: it instantiates again on that ticket's Room (its
    // pending request kept), never resolving again for nothing.
    Req productWait;  // drains by Room or an obsolete Device subscription’s detach acknowledgment
    Obstacle productObstacle = Obstacle::None;
    std::uint64_t productRequest = 0;
    Obstacle askAgain = Obstacle::None;  // what refused the superseded walk it starts over from
    // The winner's attempt when a deferral began: read only by the CoverWaitLatched mutant, and digested only under it.
    AttemptId coverLatch = 0;
    std::uint32_t leases = 0;     // effects in flight (S4)
    std::uint32_t retries = 0;
    Req req;                  // the Instantiate or Retry outstanding
    std::vector<Round> rounds;
    std::int32_t surface = -1;
    bool pinned = false;      // it holds its position's set: nothing of it is evicted
    bool roomShort = false;   // the winner, or a loader with part of its set asked for: it waits for resident room
    std::uint32_t loads = 0;  // Loads in flight
    Req loadWait;             // the ticket of a refused one, which asks again on its Room
    Obstacle loadObstacle = Obstacle::None;
    std::uint64_t loadRequest = 0;
    std::string loadText;      // the store's word on the refusal, for people
    std::uint64_t noRoomAt = 0;    // roomEpoch_ when its set last found no room ...
    std::uint64_t noRoomNeed = 0;  // ... for so much
    bool loadRefused = false;  // the resident budget refused it: others' loads wait until its set is there
    bool loadAsk = false;     // its Loads in flight, or its next, are the retry of one the device refused, in its turn
    std::vector<std::pair<Key, std::uint64_t>> claims;  // keys it publishes, with their generation
    std::vector<std::pair<Key, std::uint64_t>> reads;   // keys it reads from other instances
    std::vector<std::pair<Key, std::uint64_t>> ownReads;// keys it reads that it produced (speculative)
    bool resized = false;         // made again in this turn for memory, at sizes learned since (Event::outgrown)
    bool reresolve = false;       // a claim it waited on, or held, changed: instantiate again
    bool waitedRunnable = false;  // the record's: it waited on a runnable producer (S3's claim row)
    std::set<Key> adopted;        // claims kept for its next instance to produce, or given to it, none yet begun (S3's claim row, adopt)
    bool walksAgain = false;      // Event::over: once what it reads is trusted
    std::set<Key> kept;           // products its walk has passed without the store (keptOwn)
    std::set<Serial> outstanding; // its serials not yet final
    std::set<Serial> serials;     // every serial that carried its work
    bool holdsOutput = false;     // a completed output awaiting commit (a readback hold or a finished surface)
    Req commitReq;
    // A cancel came while its commit was in flight: the cancel's guard is out, and the commit's answer decides (Done
    // delivers it, anything else ends it Cancelled).
    bool cancelAsked = false;
    bool sourcesLost = false;
    std::map<std::uint32_t, std::uint64_t> demands;  // learned (unit index of the frame unit -> bytes) for cold
  };
  struct Position {
    AttemptId current = 0;
    bool described = false, describing = false, committed = false, stopped = false;
    std::uint64_t shape = 0;  // Event::shape
    bool tried = false;  // an attempt of it was started: the next is cold
    bool shown = false;  // a round of it was clean, so what its frame needs is learned, whatever becomes of the attempt
    std::vector<Key> wants;  // Event::wants, sorted, until it is committed or stopped
    std::vector<Ahead> ahead;  // Event::ahead, until every frame before it is described too (makeAhead)
    // Of a stream that makes products ahead: what this position makes, sorted, and the frame that first needs it.
    std::vector<Key> makes;
    std::uint32_t of = 0;
    std::uint32_t pictures = 1;  // Event::pictures
    SetId set = 0;  // the ranges its frame needs; live (sets_) until the position is committed or stopped
    std::uint64_t learned = 0;  // what its frames needed (the capacity table's entry for this position)
    std::uint32_t refusals = 0;  // attempts refused before recording (not placement refusals)
    bool alone = false;          // it lost its work to another's rejection: never packed again
    // A refused bind's room condition: the refused attempt, while its cold successor's admission waits for memory
    // another attempt may return (0: none).
    AttemptId bindWait = 0;
    AttemptId returning = 0;  // a Device victim until its last effect lease and frame have returned
    AttemptId refused = 0;   // original order until the replay is served or independently ended
    bool unwindWait = false;      // the wait is the pool fallback's self-unwind's (its reclaim), not a refused bind's
    bool countedReplay = false;  // the CountFinal mutant's single cold replay
    // A refused bind's wait woken by a reclaim that freed something (reclaimWoke), then refused again: the reclaim may
    // have freed only its own returned chunk, so this wait ends on another holder's return, not on a reclaim
    // (reclaimDeaf); a reclaim that frees nothing still reaches the pool fallback.
    bool reclaimWoke = false, reclaimDeaf = false;
    // S4's cover rule: it lost to the winner (an attempt revoked by the winner's cover or the pool fallback, or refused
    // at bind while the winner held frames); its next readmission waits for room that covers the winner's next need as
    // well as its own, unless it becomes the winner. Cleared when it is readmitted.
    bool lostToWinner = false;
    // What its units needed, learned when it lost (unitRole -> bytes): a revoked attempt's charges, or a refused
    // bind's lower bound (its frame's charge and all the room free then, and one more). The cover rule's own need.
    std::map<std::uint64_t, std::uint64_t> lostNeeds;
    // The units admitted when an attempt of it was unwound because a sibling was refused (markNoLoan), by role
    // (unitRole): each replays without a loan (Effect::noLoan) until the position records a round.
    std::set<std::uint64_t> noLoanUnits;
    // The units whose output's readback hold was refused with a loan (S4), by role: each is admitted without one until
    // the position commits. Not noLoanUnits, which a recorded round clears: the hook that asks runs after that.
    std::set<std::uint64_t> holdNoLoan;
    bool exactReplay = false;  // fresh Device replay, including any newly required producer
    // Memory was refused to it with nothing left to come back: its next attempt is its last ask (Effect::lastAsk).
    bool lastAsk = false;
    bool unwound = false;  // it held what is there itself, and has begun again once for it (lastStep)
    bool starved = false;  // everybody else's frames went once for it (poolFallback)
    // The latest of its rounds that memory was refused to so. What it has come down to (lastAsk, unwound, starved, exactReplay,
    // noLoanUnits) is forgotten once that one is recorded: a replay records the rounds before it anew every time.
    std::uint32_t refusedRound = 0;
  };
  struct Stream {
    JobId job = 0;
    std::uint32_t index = 0;
    Counted<std::vector<Position>> positions;
    std::uint32_t head = 0, committed = 0;  // the first position not committed; how many are
    bool open = false;                      // more positions may come (StreamSpec::open)
    std::vector<std::uint32_t> starts;      // StreamSpec::starts, and what Extend added
    // StreamSpec::makesFor, both ways, among all streams; and how many of the frames' positions have said what is to be
    // made ahead of them, in order. The positions that make are in the order of their frames.
    std::optional<std::uint32_t> makesFor, madeBy;
    std::uint32_t asked = 0;
    std::map<Key, std::uint32_t> making;  // of a stream that makes: what its open positions are to make, each by one of them
    // By shot (Core::shotOf): the judged units in a row that published something and held it, no more than decide
    // anything, and whether one had overflowed.
    struct Held {
      std::uint32_t inARow = 0;
      bool overflowed = false;
    };
    std::map<std::uint32_t, Held> held;
    std::uint32_t ring = 0;
    enum class Surf : std::uint8_t { Free, Held, Bound, Consumer } ;
    std::vector<Surf> surfaces;
    std::vector<AttemptId> surfaceOwner;
    bool committing = false;
    bool draining = false;
    Req drainReq;
    bool finishing = false, finished = false;
    // The forecast bytes of the last round instantiated on it (the loop's forecast of the frame its stream makes: the
    // cover rule's estimate of a winner position not yet instantiated).
    Need lastRound;
    std::map<std::uint64_t, std::uint32_t> enough;  // by shape: Event::enough, as it was last told
  };
  struct Job {
    JobSpec spec;
    std::uint64_t order = 0;
    bool stopped = false, finished = false;
    Failure failure = Failure::None;
    std::string text;
    std::optional<std::pair<std::uint32_t, std::uint32_t>> failedAt;  // (stream, position)
    std::vector<std::uint32_t> streams;  // indices into streams_
    std::uint32_t live = 0;        // recordings live and submissions outstanding now
    LiveMark lastLive;             // the processed count when it was last live
  };
  struct Range {
    RangeNeed need;
    enum class State : std::uint8_t { Absent, Loading, Staged, Committing, Queued, Carried, Published, Failed }
        state = State::Absent;
    bool trusted = false;
    std::uint64_t staging = 0;  // what its staged copy is charged, until the copy's carrier ends
    Serial carrier = 0;
    Req debt;
    std::uint64_t countBefore = 0;
    std::vector<SetId> sets;  // the live sets it is in
    SetId idleIn = 0;         // the last of the idle sets that lists it
    bool used = false;        // a frame read it since it was loaded: counted only, no decision
    bool there() const { return state >= State::Queued && state <= State::Published; }
    bool settled() const { return state == State::Published && trusted; }  // what an eviction may take, unpinned
  };
  // A set some described position not yet committed names, or an attempt pins.
  struct Set {
    std::shared_ptr<const RangeSet> of;
    std::set<std::pair<std::uint32_t, std::uint32_t>> named;  // (stream, position)
    std::uint32_t pins = 0;       // attempts that hold it
    std::uint32_t missing = 0;    // of its ranges, those not there
    std::uint32_t untrusted = 0;  // ... and those there and not trusted yet
    std::uint32_t failed = 0;
    std::uint64_t absent = 0;     // the bytes of those nobody is loading
    std::uint64_t bytes = 0;      // of all of them
    std::uint64_t settled = 0;    // of those there and trusted: at most what giving it up can bring
    bool taken = false;           // an attempt went on with it: counted only (Range::used)
  };
  // A set nobody names any more, for the ranges it was the last to use: the oldest goes first when room is short.
  struct IdleSet {
    SetId id = 0;
    std::vector<RangeId> left;
  };
  struct Submission {
    std::vector<Effect::Entry> entries;
    bool final = false;
    Outcome outcome = Outcome::Completed;
    std::uint64_t errors = 0;
    std::set<JobId> jobs;
  };
  struct FrameRec {
    AttemptId att = 0;
    std::uint64_t bytes = 0;       // its own; beside them its shares of what frames use in turn
    Shares shares{};
    bool releasing = false;
    std::uint32_t recordings = 0;  // live recordings on it
    bool child = false;            // admitted on the master class's child budget
    bool noLoan = false;           // admitted without a loan (Effect::noLoan)
  };
  // What an attempt's kept readback holds leave charged once their frame is released (S4), from Released to
  // HoldReleased: a holding of the attempt, revocable while it is Final or Eligible, a return under way once its
  // commit or its discard is out. The attempt is not Gone while it has one.
  struct HoldRec {
    struct Of {  // what one released frame left: charged where that frame was
      std::uint64_t bytes = 0;
      bool child = false;  // on the master class's child
    };
    std::map<FrameId, Of> frames;
    bool discarding = false;  // DiscardHold is out
    std::uint64_t bytes() const;
    std::uint64_t childBytes() const;
  };
  static Need needOf(const Unit& u);
  Need stillNeeds(const Attempt& a, const Unit& u) const;  // ... of a unit that has not asked yet, too
  // What a budget is charged for some frames, each chunk of the queue's memory once, as the layer charges it.
  class Charge {
   public:
    explicit Charge(const std::array<std::uint64_t, 2>& stands) : stands_(stands) {}
    void add(std::uint64_t own) { own_ += own; }
    void add(const FrameRec& f);
    // What attempt `by` (0: one that holds nothing) has still to take. A share joins a chunk as large, one of the attempt's own
    // before the one that stands; else it is of a new one, which stands from then on. Without a loan it joins only a chunk
    // of its own size, and beside a larger one that stands its new one stands for nobody else.
    void add(const Need& n, AttemptId by);
    void oneStands();  // the mutant OldChunksStand
    std::uint64_t total() const;

   private:
    struct Chunk {
      int kind = 0;
      Share share;  // chunk 0: to be made
      std::vector<AttemptId> by;
    };
    std::array<std::uint64_t, 2> stands_;
    std::array<int, 2> standsAt_{-1, -1};  // of chunks_
    std::uint64_t own_ = 0;
    std::vector<Chunk> chunks_;
  };
  // The frames, and the kept holds, of the attempts `of` says; with `child`, those on the master class's child.
  Charge charged(const std::function<bool(AttemptId)>& of, bool child) const;
  // What has been asked for and not answered, in the order the layer meets it, but for the asks of `but` and `nor`.
  void addAsked(Charge& to, AttemptId but, AttemptId nor, bool child) const;
  struct Pending {  // an effect in flight that names a request, for matching its answer
    AttemptId att = 0;
    std::uint32_t unit = 0, round = 0;
    Effect::Kind kind = Effect::Kind::Describe;
    std::vector<Effect::Entry> entries;
    RangeId range = 0;
    std::vector<RangeId> ranges;  // a Load's
    std::uint32_t stream = 0;
    std::uint32_t pos = 0;
    std::uint64_t returnsEpoch = 0;
    Req probe;  // Reclaim: only this placement or product refusal can be judged from its answer
    bool onDevice = false;  // a Device ticket of a creation, an admission or a range: detached when its attempt is dead
    bool roomWait = false;  // an admission answered "wait": the layer keeps its room waiter until it runs
  };

  // Handlers.
  void onAddJob(const Event&);
  void onCancel(const Event&);
  void onExtend(const Event& e);
  void onFail(const Event&);
  void onHoldReleased(const Event&);
  void discardHold(Attempt& a);  // drops what an attempt keeps for its output (once)
  bool holdReturning() const;    // a kept hold's return is under way, whatever the winner does
  static bool noLoanRole(const Position& p, std::uint64_t role) {
    return p.noLoanUnits.count(role) || p.holdNoLoan.count(role);
  }
  void onDescribed(const Event&);
  void onInstantiated(const Event&);
  // `refused`: what refused the walk given up, if it was answered Wait.
  void restartSuperseded(Attempt&, Effect::Kind, Req obsolete, Obstacle refused);
  void onAdmitted(const Event&);
  void onRoom(const Event&);
  void onGrowAnswer(const Event&);
  void onGrowDone(const Event&);
  void onPrepared(const Event&);
  void onRecorded(const Event&);
  void onSubmitted(const Event&);
  void onSegmentDone(const Event&);
  void onRecordingDone(const Event&);
  void onSerialFinal(const Event&);
  void onCountRead(const Event&);
  // The interim attribution (S7, before N2's incident record): the one seam the record replaces.
  void attributeInterim(std::uint64_t count, std::uint64_t tag);
  void attributeNotes(const Event& e);
  void askTrust(Attempt& a, std::uint32_t round);
  void askWaitingTrust(Attempt& a);  // ... for what earlier rounds made, as something it read comes to be trusted
  bool refusedPast(Attempt& a);
  bool serialClean(Serial s) const;
  bool cleanUnit(const Unit& u) const;
  // Whether a frame that reads `gen` of a product of another frame may go on: that write is trusted, or is submitted and
  // `early`. Its commit waits for the trust in either case (finalCheck).
  bool readable(const Claim& c, std::uint64_t gen) const {
    return c.gen == gen && (c.state == ClaimState::Trusted || (c.state == ClaimState::Submitted && c.early));
  }
  bool expectedToStand(const Attempt& a) const;
  void learnHeld(const Attempt& a, const Unit& u);
  static std::size_t shotOf(const Stream& st, std::uint32_t pos) {
    return std::size_t(std::ranges::upper_bound(st.starts, pos) - st.starts.begin());
  }
  std::uint32_t shotOf(const Turn& t) const { return std::uint32_t(shotOf(streams_[t.stream], t.pos)); }  // its frame's
  bool producerRunnable(const Attempt& p, Key key) const;
  // S5 and the edit dependency (M2).
  Class effClass(const Attempt& a) const;          // its class, or the edit's it is lent (Inherit)
  std::set<AttemptId> lentEdit() const;             // masters an edit depends on through a claim (Inherit)
  std::uint32_t editUnsubmitted() const;           // edit attempts whose current round is not yet submitted
  bool editAdmissible() const;
  // `countAsks`: the room read counts the asks in flight (the rule); false is the held-only read (CoverReadsHeldOnly's).
  // `exclude`: the asks of the attempt the forecast is the remainder of are left out of the held (the forecast counts
  // them); false counts them twice (CoverAsksCountedTwice's).
  bool coverMet(const Attempt& a, bool countAsks, bool exclude) const;
  // The progress winner's next need in bytes of the frame budget, the loop's own forecast: what its current round has
  // still to take (units not admitted at their instantiated size, growths not granted); with no round yet, its capacity
  // table entry, else its stream's last round. None only when neither exists (a first frame of a new shape); 0 with no
  // winner.
  // `at`, when given, is set to the position the forecast is for (stream index, position).
  // `from`: the attempt whose round the forecast is the remainder of (its asks in flight are in it), 0 for none.
  std::optional<Need> winnerNextNeed(std::pair<std::uint32_t, std::uint32_t>* at = nullptr, AttemptId* from = nullptr) const;
  // Everything the winner still waits to be given, whatever refused it. Whether another attempt may go ahead beside the
  // winner is asked of mayTake, coverMet and parkedBehindBind, and they read this alone: a new wait of the winner's is
  // added here. (What its set still misses is counted where a set asks for room: Core::claimed.)
  struct WinnerWait {
    std::optional<Need> frame;  // the frame bytes its stream takes next (winnerNextNeed); none: not known yet
    std::pair<std::uint32_t, std::uint32_t> at{~0u, ~0u};  // whose need that is (stream index, position)
    AttemptId from = 0;                                    // ... and the round it is the remainder of
    bool device = false;       // a creation or placement the device refused waits on its ticket
    bool deviceRetry = false;  // ... its ticket was called and the retry is not answered
    bool resident = false;     // its set does not fit beside what others hold, or the budget refused its load
    bool products = false;     // what a walk makes would take the winner's room: a retry at either budget (the device,
                               // the derived root) is not answered, its creation waits at the derived root, or its
                               // superseded walk has still to ask again
  };
  WinnerWait winnerWait() const;
  enum class Take : std::uint8_t { Walk, Product, Range, Admit, Grow };
  bool neededAhead(const Attempt& a) const;
  bool mayTake(const Attempt& a, Take t, std::uint64_t bytes = 0) const;  // `a` is not the winner
  bool coverMet(const Attempt& a) const {
    return coverMet(a, config_.mutation != Mutation::CoverReadsHeldOnly, config_.mutation != Mutation::CoverAsksCountedTwice);
  }
  // S4 on the device: only serving the winner shows that the room covers both, so a position that loses to it while it
  // waits on a Device ticket is held out until the winner's round is recorded or it is the winner no more.
  void holdOut(const Attempt& a);
  void passLead();    // the lead has passed: lets go all of Lead, and wakes the refused binds
  void beginProducts(const Attempt& winner, bool device);  // the products' turn, from its ticket's call
  void settleLead();  // ... and the attempts' own waits that only a winner may stand on; run at every pass of the pump
  void letGo(bool all);
  void lostToWinner(Attempt& a);                   // S4's cover rule: its position lost to the winner           // the cover rule's room: the winner's next need and its own                     // an edit attempt with a unit not yet admitted or grown
  // `a`'s claim on `key` at a new generation in state `next`, the old one left `left` and its readers woken.
  std::uint64_t openAnew(Attempt& a, Key key, ClaimState left, ClaimState next);
  bool unitSubmittedOrSubmitting(const Attempt& p, Key key) const;
  void editClaims();                               // Takeover: an edit takes over a master's unsubmitted claim
  void takeOver(Attempt& w, AttemptId victim);     // the generation of every claim `w` reads from `victim` moves to `w`
  bool inFlight() const;                           // a submission of the device not yet final, or one being made
  void maybeReclaim();
  void onReclaimed(const Event&);
  void dropUnit(Attempt& a, std::uint32_t round, std::uint32_t unit);
  void winnerClaims();  // S3 (ruled 2026-12-14): the winner's waits on claims  // a refusal past the bound fails the job by name  // final settlement: attribution by what each incident names
  void onTrustCount(const Event&);
  void onCommitted(const Event&);
  void onSurfaceReleased(const Event&);
  void onDrainAnswer(const Event&);
  void onFinished(const Event&);
  void onReleased(const Event&);
  void onLoaded(const Event&);
  void onCopyQueued(const Event&);
  void onFlushed(const Event&);
  void onRevoke(const Event&);
  void onCancelAttempt(const Event&);

  // Decisions.
  void pump();
  bool advance(Attempt& a, bool winner);
  bool takeSurface(Attempt& a, bool winner);
  bool setOfWinner(SetId id) const;
  bool takeSet(Attempt& a, bool winner);          // whether its set is pinned with every range there
  bool haveSet(Attempt& a, bool winner);          // ... with nothing done yet for the copies among them
  bool makeRoom(Attempt& a, bool winner, const Set& s, std::uint64_t need);
  bool couldHaveRoom(const Attempt& a, const Set& s, bool winner) const;
  std::uint64_t roomNeed(const Set& s) const;
  void roomChanged();
  std::uint64_t claimed(const Attempt& a, const Set& s) const;  // what other sets still miss and come before it
  std::uint64_t undescribedAhead(const Attempt& a) const;       // positions of its stream before it whose sets nobody knows yet
  void askLoads(Attempt& a, const Set& s);
  void commitStaged(Attempt& a, const Set& s);
  // Ranges no pinned set holds, those of the sets needed last first, until `bytes` of them: given up. `behind`: only
  // those of sets needed after it. What it gave up, in bytes.
  using Rank = std::tuple<int, Class, std::uint64_t, std::uint64_t, std::uint32_t>;
  std::uint64_t evict(AttemptId by, std::uint64_t bytes, const Set* keep, std::optional<Rank> behind, bool all);
  Rank rankOf(std::uint32_t stream, std::uint32_t pos) const;
  Rank rankOf(const Set& s) const;
  void revokePins(Attempt& w, const Set& s, std::uint64_t need);
  std::map<SetId, std::uint32_t> revocableSets(const Attempt& w, const Set& s) const;
  AttemptId pinToRevoke(const Attempt& w, const Set& s, std::uint64_t need, const std::map<SetId, std::uint32_t>& free,
                        std::uint64_t& walked) const;
  void nameSet(std::uint32_t stream, std::uint32_t pos, const std::shared_ptr<const RangeSet>&);
  void unnameSet(std::uint32_t stream, std::uint32_t pos);
  void pin(Attempt& a);
  void unpin(Attempt& a);
  void maybeIdle(SetId id);
  void compactIdle();
  bool listedIn(const IdleSet& i, RangeId id) const;  // for eviction
  bool rangePinned(const Range& r) const;
  void letGoIdle();
  void settleRanges();  // a range that failed, or was written and never committed, goes once nobody holds it
  void retire(Range& r, AttemptId by = 0);
  void endLoadWait(Attempt& a);
  const Attempt* deviceLoad() const;  // the winner, when it waits on the device for a load
  void flushDebt();
  void failRange(Range& r);
  void settleReaders(const Range& r);
  bool admitUnits(Attempt& a, bool winner);
  bool submitUnits(Attempt& a);
  void judge(Attempt& a);
  void finalCheck(Attempt& a);
  void commitHeads();
  void startAttempts();
  bool windowOpen(const Stream& st, std::uint32_t end) const;  // Config::firstAlone
  // StreamSpec::makesFor. How far a position is from its stream's head: what is made ahead just before its frame.
  std::uint64_t distance(std::uint32_t stream, std::uint32_t pos) const;
  std::optional<std::pair<std::uint32_t, std::uint32_t>> after(std::uint32_t stream, std::uint32_t pos) const;
  void makeAhead(std::uint32_t stream);
  const Position* makerBefore(std::uint32_t stream, std::uint32_t pos, Key key) const;
  bool behindMade(std::uint32_t stream, std::uint32_t pos) const;
  void made(Attempt& a);                                   // it is done
  void leaveAhead(Attempt& a);                             // ... or can't be: its frame makes the products
  void close(std::uint32_t stream, std::uint32_t pos, End end, AttemptId by);
  void closePassed();
  bool behindNext(const Attempt& a) const;                     // ... whether the first frame waits for the next one's wants
  // StreamSpec::starts: whether `pos` waits for the verdict of the start before it, and whether `a` is one others wait for.
  bool behindStart(const Stream& st, std::uint32_t pos) const;
  bool leadsShot(const Attempt& a) const;
  std::uint32_t shotBegin(const Stream& st, std::uint32_t pos) const;  // the start at or before `pos`, or the head past it
  // S3: the first frame of its shot, before `a`, that wants the product and whose walk can still make it; and whether `a`
  // would make one that an earlier frame, not yet described, may turn out to want.
  Attempt* firstWanting(const Attempt& a, Key key);
  bool behindWants(const Attempt& a) const;
  Resolved claimAnew(Attempt* a, AttemptId att, Key key, Claim& c, bool fresh);
  bool passedByStart(const Attempt& a) const;  // ... and whether one that is recorded is submitted before `a`
  bool winnerCover(Attempt& w, const Need& need);  // revoke others for `need`; false: nothing independent
  void coverWinner();  // the winner's outstanding waits, judged again
  void onLoad(const Event&);
  FrameId chargedFrame(const Event&) const;
  void reserveStep();
  bool mastersMayWait() const;  // Config::mastersAhead
  void bindWake(AttemptId except, bool byReclaim = false);
  void reinstantiate(Attempt& a, Effect::Kind kind);  // after a derived product's Room
  bool unwindReclaimDue() const;
  bool parkedBehindBind(const Attempt& a) const;  // a refused bind ahead of `a` waits for the room `a` would take
  int bindPark(Attempt& a, bool grow);  // 0: not parked; 1: parked, holding nothing; 2: it held frames and was unwound cold
  // Its admitted units but `refused` replay without a loan (an unwind a sibling's refusal caused).
  void markNoLoan(Attempt& a, std::optional<std::uint32_t> refused = std::nullopt);
  static std::uint64_t unitRole(const Unit& u);  // the product a producer is made for, or ~0 for the frame's own unit
  static bool writes(const Unit& u, Key key) { return std::ranges::count(u.spec.publishes, key) > 0; }
  // Each claim of `a` that `u` publishes and that is still its own, the generation it holds.
  template <class Act> void eachPublished(Attempt& a, const Unit& u, Act act);
  void selfUnwind(Attempt& w);
  bool coldWithoutLoans(const Attempt&) const;
  bool wholeAsk(const Attempt&) const;  // whether a refusal of it beside its own frames says what they need together
  bool jointLimit(Attempt&, const Unit&, bool reclaimed);
  void instanceFinal(Attempt&, const Unit&, const std::string&, Failure how = Failure::Impossible);
  void refusedIn(const Attempt& a);  // Position::refusedRound
  bool lastStep(const Attempt& w);  // it alone holds what it waits for: whether it has no step down left. Else one is taken
  bool holdsAlone(const Attempt& w) const;  // frames or holds, and nobody else any, a dead attempt's included
  bool ownReturning(const Attempt& w) const;  // a frame of its earlier round
  void goesCold(Attempt& w);
  void growthRefused(Attempt& a, std::uint32_t unit, bool never = false);
  void alone(Attempt& w);  // ends its job, or asks once more
  bool sleeps(std::uint32_t stream) const;  // its head waits for what other programs hold, and isn't asked for yet
  bool waitsForOthers(Attempt& w, std::uint64_t refused, const DeviceRoom& room);  // whether it is asked again later
  bool askOnceMore(Attempt& a);  // unwinds it, unless a refusal of it is final (Position::lastAsk); whether it did
  void placementFinal(Attempt& a, const std::string& text, Failure how = Failure::Impossible);
  Req deviceWait() const;
  const Unit* deviceUnit() const;  // the winner's unit whose placement or admission waits on a Device ticket
  void judgeDevice(Req probe, const DeviceRoom& room);
  bool revokeDeviceHolders(Attempt& winner);
  void served(AttemptId id);
  AttemptId readmitting_ = 0;  // one replay between its first ask and service or end
  std::set<std::pair<std::uint32_t, std::uint32_t>> bindWaiting_;  // (stream, pos) of positions with a bind wait
  // (stream, pos) of positions refused at bind and not yet recorded since: an edit's keeps master admission out (S5).
  std::set<std::pair<std::uint32_t, std::uint32_t>> bindPending_;
  std::uint64_t masterLimit() const;   // the master class's frame limit now
  bool winnerRoomWait() const;
  void poolFallback(bool returning = false);  // Event::returning
  void unwindCold(Attempt& a);
  void kill(Attempt& a, Death d);
  void maybeGone(Attempt& a);
  void returnSurfaceIfIdle(Attempt& a);
  void collect();
  void releaseFrames(Attempt& a);
  void abandonClaims(Attempt& a);
  void adopt(Attempt& a);
  void dropClaimsKeepingAdopted(Attempt& a);  // a re-resolve: every claim but those it took over
  void pass(Key key, Claim& c, ClaimState state);  // `c` to `state`; a generation that stood until now is named (passed_)
  void wakeWaiters(Claim& c);
  void stopWaiting(const Attempt& a);  // it waits on no claim it reads any more
  void letNames(const Attempt& a);     // it is about to name none of its generations: their claims may be finished
  static bool names(const Attempt& a, Key key);
  void rangeState(Range& r, Range::State s, bool trusted = false);  // every change of a range's state or trust
  void carryCopies(const Event&);
  Submission& submission(Serial s);  // its entry, made unfinished
  void stopJob(Job& j, Failure f, const std::string& text);
  void stopEnds(const Job& j, Attempt& a);                               // a stop's end of an attempt of its job
  void stopEnds(const Job& j, std::uint32_t stream, std::uint32_t pos);  // ... and of a position not committed
  void failJob(Job& j, Failure f, const std::string& text) { stopJob(j, f, text); }
  void failJob(Attempt& a, Failure f, const std::string& text) {
    if (streams_[a.stream].makesFor && f != Failure::Incident && config_.mutation != Mutation::AheadEndsJob) return leaveAhead(a);
    failAt(jobs_.at(a.job), streams_[a.stream].index, a.pos, f, text);
  }
  void failAt(Job& j, std::uint32_t stream, std::uint32_t pos, Failure f, const std::string& text) {
    if (!j.stopped) j.failedAt.emplace(stream, pos);
    stopJob(j, f, text);
  }
  void readCount();
  void liveUp(JobId);
  void liveDown(JobId);
  void finishStreams();
  void finished(std::uint32_t stream);

  // Helpers.
  Req next() { return Req(++reqs_); }
  Attempt* attempt(AttemptId id);
  const Attempt* attempt(AttemptId id) const;
  Round& round(Attempt& a) { return a.rounds.back(); }
  bool isWinner(const Attempt& a) const;
  std::uint64_t heldBy(const Attempt& a) const;  // frames it holds
  std::uint64_t revocable(const Attempt& a) const;
  bool revocableAttempt(const Attempt& a) const;
  // The live attempts in decision order: the winner first, then class, distance from the head, age. Kept between the
  // changes it follows (an attempt starts, dies or goes; a head moves; the winner changes), and made by orderNow().
  const std::vector<AttemptId>& priority() const;
  std::vector<AttemptId> orderNow() const;
  void emit(Effect e);
  void guard(Attempt& a, bool cancelled);

  Config config_;
  std::uint64_t processed_ = 0;
  std::uint64_t reqs_ = 0;  // the last token issued (next)
  AttemptId nextAttempt_ = 0;
  std::uint64_t jobOrder_ = 0;
  Counted<std::map<JobId, Job>> jobs_;
  Counted<std::vector<Stream>> streams_;
  // The ones a step walks: every other is finished.
  std::set<JobId> openJobs_;
  std::set<std::uint32_t> openStreams_;
  Counted<std::map<AttemptId, Attempt>> attempts_;
  std::uint32_t editsAlive_ = 0;  // the edits' among them that nothing ended
  mutable std::vector<AttemptId> order_;  // priority(), while orderStands_ and orderOf_ is the winner; not hashed
  mutable AttemptId orderOf_ = 0;
  mutable bool orderStands_ = false;
  bool outsideLock_ = false;  // the mutant StopOutsideLock only
  std::uint64_t pendingGen_ = 0;  // not hashed: no decision of the core reads it
  std::vector<AttemptId> gone_;  // attempts done with, erased at the end of the step
  // A claim leaves once its generation failed or was abandoned and no attempt names it (collect). Its key may come back:
  // its next generation is above every one a claim left with, so a generation is never named twice.
  Counted<std::map<Key, Claim>> claims_;
  std::uint64_t genFloor_ = 0;
  std::vector<std::pair<Key, std::uint64_t>> passed_;  // for takePassed; decides nothing, so not in the state's hash
  std::vector<Key> loose_;  // keys whose claim may be finished: a generation of theirs ended, or an attempt let it go
  Counted<std::map<RangeId, Range>> ranges_;  // those there or on their way, and the rest of the live sets'
  std::map<SetId, Set> sets_;
  std::vector<IdleSet> idle_;          // the oldest first
  std::size_t idleEntries_ = 0;        // the ranges they list; past a few times ranges_, each is listed by its latest only
  std::uint64_t idleSettled_ = 0;      // the bytes of those in no live set, there and trusted
  std::set<RangeId> openRanges_;       // written, being copied, not yet trusted, or failed: what a step walks
  std::uint64_t residentHeld_ = 0;
  // Moves when a set that found no room might find some; only then is it judged again, so none of this decides anything
  // (indexFault checks that) and none is in the state's hash.
  std::uint64_t roomEpoch_ = 1;
  std::optional<std::pair<JobId, std::uint32_t>> roomWinner_;  // winnerHead() then
  struct KeptPins {  // the pins the winner found not worth revoking
    AttemptId by = 0;
    std::uint64_t at = 0, need = 0;
    std::map<SetId, std::uint32_t> free;
  };
  std::optional<KeptPins> keptPins_;
  Counted<std::map<Serial, Submission>> submissions_;
  std::set<Serial> unfinished_;        // ... whose final completion has not come
  std::map<FrameId, FrameRec> frames_;
  std::array<std::uint64_t, 2> stands_{};  // by Share's kinds: the chunk that shares join, if a frame holds it
  std::map<AttemptId, HoldRec> holds_;
  std::map<Req, Pending> pending_;
  std::map<Req, bool> earlyRoom_;  // room waiters that ran before their request's answer was processed
  Ledger ledger_;
  // The gate (S7): what the loop has attributed, the processed count of that read, and an idle incident's carrier.
  std::uint64_t attributed_ = 0;
  std::uint64_t attributedTag_ = 0;
  std::uint64_t pendingNext_ = 0;  // idle incidents waiting for the next non-mark submission to carry them
  bool countAsked_ = false;
  std::vector<Effect>* out_ = nullptr;
  Tally tally_;
  Counted<std::map<PositionKey, PositionRecord>> posRecords_;
  Counted<std::map<AttemptId, AttemptRecord>> attRecords_;
  std::vector<LogLine> log_;
  std::vector<ReaderCount> pastReaders_;
  bool flushOut_ = false;  // a drain-only flush is out
  // Everything a position has only because it is the winner. It is replaced whole when the lead passes, whatever passed
  // it (a late edit, a cancel, a stop, a lost device), so what is added here is let go with the rest. Two more are the
  // attempt's own, and settleLead unwinds them: a kept placement (Unit::kept) and a growth waited for while holding
  // (Wait::GrowDone). What a position keeps when it leads no more is not here: the evidence its replay goes by
  // (exactReplay, noLoanUnits), a loser's marks, judged at every pass against whoever leads (lostToWinner, lostNeeds,
  // coverDeferred), the return of its own memory it waits for (returning, unwindWait), its turn among the replays
  // (readmitting_: any replay's), the claims it took over (a new winner takes them over in turn) and its part of the
  // edit class's reserve.
  struct Lead {
    std::optional<std::pair<JobId, std::uint32_t>> of;  // the position (winnerHead), so all this spans its cold gap
    AttemptId deviceTurn = 0;   // from the Device wake until the answer to that retry, not until success
    AttemptId productTurn = 0;  // protect a revoked product's room through its retry's answer
    bool productTurnDevice = false;  // ... a Device creation's, not the derived root's
    std::set<std::pair<std::uint32_t, std::uint32_t>> heldOut;  // S4's hold: the positions that lost to it on the device
    bool operator==(const Lead&) const = default;
  } lead_;
  // Room tickets of creations, and of admissions the device refused, cancelled attempts' included. The layer may never
  // call one: a return the loop makes itself (an eviction, a detachment) ends them.
  std::size_t ticketWaiters_ = 0;
  std::uint64_t returnsEpoch_ = 0;  // changes to possible returns invalidate a Device probe
  bool reclaimOut_ = false;  // a reclaim is out
  bool reclaimDue_ = false;  // something since the last reclaim may have made idle memory
  bool loadPaused_ = false;  // the load guard pauses master admission and submission
  bool reserveHeld_ = false;  // the edit reserve lowers the master class's limit
  bool editLive_ = false;  // an edit job was live at the last pass (kept for the reserve and for mastersAhead)
  std::map<std::pair<std::uint32_t, std::uint32_t>, OthersWait> others_;  // by (stream, position)
  std::uint64_t nowNs_ = 0, lastEditNs_ = 0;  // the latest event's time; the last time an edit job was live
  // A position's key names its stream by its index in the job (streams_ is every job's streams).
  PositionKey pkey(const Attempt& a) const { return positionKey(a.job, streams_[a.stream].index, a.pos); }
  PositionRecord& prec(const Attempt& a) { return posRecords_[pkey(a)]; }
  void note(const Attempt& a, StageNote::Stage s, std::uint32_t unit, bool done, std::string reason = {});
  void cause(const Attempt& a, Cause c);
  void onDelivered(const Event&);
};

}  // namespace palladion::render::loop
