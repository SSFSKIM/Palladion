// The scheduler core (core.h). Every decision is a function of the events processed so far.
#include "palladion/render/loop/core.h"

#include <algorithm>
#include <cassert>
#include <span>
#include <tuple>
#include <utility>

namespace palladion::render::loop {

const char* name(Mutation m) {
  switch (m) {
    case Mutation::None: return "none";
    case Mutation::SkipGate: return "skip-gate";
    case Mutation::StopOutsideLock: return "stop-outside-lock";
    case Mutation::CancelledCommits: return "cancelled-commits";
    case Mutation::ReadBeforeTrust: return "read-before-trust";
    case Mutation::KeepClaimOnRefusal: return "keep-claim-on-refusal";
    case Mutation::NonWinnerWaitsHolding: return "non-winner-waits-holding";
    case Mutation::NoColdRoute: return "no-cold-route";
    case Mutation::GrowthBeforeReturnLost: return "growth-before-return-lost";
    case Mutation::NoDrain: return "no-drain";
    case Mutation::TrustFromHook: return "trust-from-hook";
    case Mutation::SettleWhileLive: return "settle-while-live";
    case Mutation::ReleaseBeforeLease: return "release-before-lease";
    case Mutation::WinnerWaitsOnSelf: return "winner-waits-on-self";
    case Mutation::CommitAfterPackRejection: return "commit-after-pack-rejection";
    case Mutation::RefundDebt: return "refund-debt";
    case Mutation::DebtBlocksCarrier: return "debt-blocks-carrier";
    case Mutation::PrepareBeforeProducer: return "prepare-before-producer";
    case Mutation::IgnoreRetry: return "ignore-retry";
    case Mutation::WinnerWaitsOnParked: return "winner-waits-on-parked";
    case Mutation::MasterAdmitUnderEdit: return "master-admit-under-edit";
    case Mutation::MasterSubmitUnderEdit: return "master-submit-under-edit";
    case Mutation::NoEditDependency: return "no-edit-dependency";
    case Mutation::NoReclaim: return "no-reclaim";
    case Mutation::RetryRoundsHeld: return "retry-rounds-held";
    case Mutation::LoadGuardIgnored: return "load-guard-ignored";
    case Mutation::NoPoolFallback: return "no-pool-fallback";
    case Mutation::ForecastCharges: return "forecast-charges";
    case Mutation::NonWinnerWait: return "non-winner-wait";
    case Mutation::TwoWaiting: return "two-waiting";
    case Mutation::WaitOnYield: return "wait-on-yield";
    case Mutation::ReaderKeepsFailedBinding: return "reader-keeps-failed-binding";
    case Mutation::ColdOnPassOpen: return "cold-on-pass-open";
    case Mutation::BothWait: return "both-wait";
    case Mutation::DisplacedPlacementWaits: return "displaced-placement-waits";
    case Mutation::AgeEndsWithReplay: return "age-ends-with-replay";
    case Mutation::ReAgeReplays: return "re-age-replays";
    case Mutation::DoubleCountPlacement: return "double-count-placement";
    case Mutation::PassingLimitFinal: return "passing-limit-final";
    case Mutation::SkipJointAdmission: return "skip-joint-admission";
    case Mutation::PerFrameOnly: return "per-frame-only";
    case Mutation::ReturnOwnHoldings: return "return-own-holdings";
    case Mutation::BareDeviceWait: return "bare-device-wait";
    case Mutation::ResidentsCanReturn: return "residents-can-return";
    case Mutation::RecordedBeforeRegister: return "recorded-before-register";
    case Mutation::StaleProductSample: return "stale-product-sample";
    case Mutation::SkipReturnsEpoch: return "skip-returns-epoch";
    case Mutation::SkipTicketRecheck: return "skip-ticket-recheck";
    case Mutation::PendingIsPermanent: return "pending-is-permanent";
    case Mutation::CountFinal: return "count-final";
    case Mutation::NonWinnerFinal: return "non-winner-final";
    case Mutation::EvictPinned: return "evict-pinned";
    case Mutation::RetryAfterEligible: return "retry-after-eligible";
    case Mutation::PinUntilCommit: return "pin-until-commit";
    case Mutation::SkipSupersededRoomCount: return "skip-superseded-room-count";
    case Mutation::EraseBeforeDetach: return "erase-before-detach";
    case Mutation::KeepSupersededReads: return "keep-superseded-reads";
    case Mutation::AbandonAdoptions: return "abandon-adoptions";
    case Mutation::AdoptsWhatStands: return "adopts-what-stands";
    case Mutation::KeepClaimWaiter: return "keep-claim-waiter";
    case Mutation::KeepParkedProduct: return "keep-taken-parked-product";
    case Mutation::SupersededVerdict: return "superseded-verdict";
    case Mutation::RevokeResolversOnly: return "revoke-resolvers-only";
    case Mutation::NoProductDetach: return "no-product-detach";
    case Mutation::DetachLiveProduct: return "detach-live-product";
    case Mutation::RawProductCallback: return "raw-product-callback";
    case Mutation::StrongProductCallback: return "strong-product-callback";
    case Mutation::ProductDeviceAsRoot: return "product-device-as-root";
    case Mutation::AcquireAfterWait: return "acquire-after-wait";
    case Mutation::HandlesAfterPost: return "handles-after-post";
    case Mutation::BlockedResolver: return "blocked-resolver";
    case Mutation::DestroyResolving: return "destroy-resolving";
    case Mutation::UnpinResolving: return "unpin-resolving";
    case Mutation::KeepOldRead: return "keep-old-read";
    case Mutation::OvertakeAdmission: return "overtake-admission";
    case Mutation::WarmRolesOnly: return "warm-roles-only";
    case Mutation::InflateProductHeld: return "inflate-product-held";
    case Mutation::EqualProductFinal: return "equal-product-final";
    case Mutation::ReplayWarmAgain: return "replay-warm-again";
    case Mutation::ClaimExactReplay: return "claim-exact-replay";
    case Mutation::KeepPartialClaims: return "keep-partial-claims";
    case Mutation::PlacementEvictionOnly: return "placement-eviction-only";
    case Mutation::KeepProducts: return "keep-products";
    case Mutation::ReturnOnEmission: return "return-on-emission";
    case Mutation::PostponeOnMaker: return "postpone-on-maker";
    case Mutation::PostponeEveryFree: return "postpone-every-free";
    case Mutation::RevokeDespiteFree: return "revoke-despite-free";
    case Mutation::DeviceTurnEndsAtRoom: return "device-turn-ends-at-room";
    case Mutation::DeviceTurnUntilService: return "device-turn-until-service";
    case Mutation::LoserReturnsEarly: return "loser-returns-early";
    case Mutation::ParkedReturnsEarly: return "parked-returns-early";
    case Mutation::LaterRoundNeverFinal: return "later-round-never-final";
    case Mutation::AnyRoundForgets: return "any-round-forgets";
    case Mutation::LosersComeBack: return "losers-come-back";
    case Mutation::UnwindsUncounted: return "unwinds-uncounted";
    case Mutation::SharesUncounted: return "shares-uncounted";
    case Mutation::SharesCountedEach: return "shares-counted-each";
    case Mutation::OldChunksStand: return "old-chunks-stand";
    case Mutation::LastAskHostsAsSeen: return "last-ask-hosts-as-seen";
    case Mutation::LastAskUnsaid: return "last-ask-unsaid";
    case Mutation::ViewsByNumber: return "views-by-number";
    case Mutation::HoldNamesAttempt: return "hold-names-attempt";
    case Mutation::HoldOutlivesWinner: return "hold-outlives-winner";
    case Mutation::HeldClaimKept: return "held-claim-kept";
    case Mutation::ProductTicketPassesTurn: return "product-ticket-passes-turn";
    case Mutation::CoverSkipsPlacement: return "cover-skips-placement";
    case Mutation::AdmitInProductTurn: return "admit-in-product-turn";
    case Mutation::DerivedTicketNoTurn: return "derived-ticket-no-turn";
    case Mutation::WaitSkipsDevice: return "wait-skips-device";
    case Mutation::WaitSkipsDeviceRetry: return "wait-skips-device-retry";
    case Mutation::WaitSkipsProducts: return "wait-skips-products";
    case Mutation::WalkBesideDerivedWait: return "walk-beside-derived-wait";
    case Mutation::WaitSkipsChild: return "wait-skips-child";
    case Mutation::SupersededLosesTurn: return "superseded-loses-turn";
    case Mutation::LayoutEndsJob: return "layout-ends-job";
    case Mutation::SpareEndsJob: return "spare-ends-job";
    case Mutation::WaitSkipsRestart: return "wait-skips-restart";
    case Mutation::HostsOneKey: return "hosts-one-key";
    case Mutation::PrepareWhileRunning: return "prepare-while-running";
    case Mutation::DryStreamEnds: return "dry-stream-ends";
    case Mutation::KeepFinishedClaims: return "keep-finished-claims";
    case Mutation::GenerationStartsOver: return "generation-starts-over";
    case Mutation::TakenOverUnnamed: return "taken-over-unnamed";
    case Mutation::LoadRefusedAsBudget: return "load-refused-as-budget";
    case Mutation::LoadBesideFrames: return "load-beside-frames";
    case Mutation::EvictPinnedRange: return "evict-pinned-range";
    case Mutation::EvictNearerSet: return "evict-nearer-set";
    case Mutation::PinBesideShortWinner: return "pin-beside-short-winner";
    case Mutation::HalfSetLoaded: return "half-set-loaded";
    case Mutation::LoadBesideRefused: return "load-beside-refused";
    case Mutation::WinnerMissingUncounted: return "winner-missing-uncounted";
    case Mutation::UndescribedAheadUncounted: return "undescribed-ahead-uncounted";
    case Mutation::RefusedLoaderKeeps: return "refused-loader-keeps";
    case Mutation::UnpinAtDeath: return "unpin-at-death";
    case Mutation::PinSetUntilCommit: return "pin-set-until-commit";
    case Mutation::RangeTrustedEarly: return "range-trusted-early";
    case Mutation::FailedRangeStays: return "failed-range-stays";
    case Mutation::JudgeBeforeEvicting: return "judge-before-evicting";
    case Mutation::SettledRangeStaysOpen: return "settled-range-stays-open";
    case Mutation::RoomNotLookedAtAgain: return "room-not-looked-at-again";
    case Mutation::AttemptSearchesRecords: return "attempt-searches-records";
    case Mutation::OrderKeepsDead: return "order-keeps-dead";
    case Mutation::DeviceTurnOutlivesWinner: return "device-turn-outlives-winner";
    case Mutation::ProductTurnOutlivesWinner: return "product-turn-outlives-winner";
    case Mutation::DeviceAdmitAsRoom: return "device-admit-as-room";
    case Mutation::JudgeBesideReturns: return "judge-beside-returns";
    case Mutation::LayerSaysNever: return "layer-says-never";
    case Mutation::JudgeFirstAsk: return "judge-first-ask";
    case Mutation::ImmediateReplay: return "immediate-replay";
    case Mutation::ReadmitTogether: return "readmit-together";
    case Mutation::ReleasedTicket: return "released-ticket";
    case Mutation::BindAloneLoops: return "bind-alone-loops";
    case Mutation::BindAloneNoReclaim: return "bind-alone-no-reclaim";
    case Mutation::RegrowNever: return "regrow-never";
    case Mutation::RegrowUnbounded: return "regrow-unbounded";
    case Mutation::BindBlockOutlivesJob: return "bind-block-outlives-job";
    case Mutation::WinnerRoomTaken: return "winner-room-taken";
    case Mutation::ParkHolding: return "park-holding";
    case Mutation::ReclaimWakesAlways: return "reclaim-wakes-always";
    case Mutation::CoverOneShort: return "cover-one-short";
    case Mutation::ReserveNotPrechecked: return "reserve-not-prechecked";
    case Mutation::CoverAtAnswerOnly: return "cover-at-answer-only";
    case Mutation::ReclaimForLiveOnly: return "reclaim-for-live-only";
    case Mutation::LentSkipsCredit: return "lent-skips-credit";
    case Mutation::StagingKeptAfterCarrier: return "staging-kept-after-carrier";
    case Mutation::ReadmitWithoutCover: return "readmit-without-cover";
    case Mutation::LostOnOwnStream: return "lost-on-own-stream";
    case Mutation::LearnRootRoom: return "learn-root-room";
    case Mutation::ReplayMayBorrow: return "replay-may-borrow";
    case Mutation::EligibleHeld: return "eligible-held";
    case Mutation::CoverWaitLatched: return "cover-wait-latched";
    case Mutation::CoverReadsHeldOnly: return "cover-reads-held-only";
    case Mutation::CoverAsksCountedTwice: return "cover-asks-counted-twice";
    case Mutation::DisplacedGrowerWaits: return "displaced-grower-waits";
    case Mutation::ResidentWaitStrandsDebt: return "resident-wait-strands-debt";
    case Mutation::ProductNeverIgnored: return "product-never-ignored";
    case Mutation::StopKillsCommitting: return "stop-kills-committing";
    case Mutation::CancelKillsCommitting: return "cancel-kills-committing";
    case Mutation::StopLeavesRefusedOpen: return "stop-leaves-refused-open";
    case Mutation::StopRefusalUnstamped: return "stop-refusal-unstamped";
    case Mutation::HoldUncounted: return "hold-uncounted";
    case Mutation::HoldAsReturning: return "hold-as-returning";
    case Mutation::HoldForgottenAtCommit: return "hold-forgotten-at-commit";
    case Mutation::HoldDropStale: return "hold-drop-stale";
    case Mutation::HoldSummedPerHold: return "hold-summed-per-hold";
    case Mutation::HoldMayBorrow: return "hold-may-borrow";
    case Mutation::HoldNoSibling: return "hold-no-sibling";
    case Mutation::LostDeliveredOnStop: return "lost-delivered-on-stop";
    case Mutation::GpuDoneOfDead: return "gpu-done-of-dead";
    case Mutation::LastCauseWins: return "last-cause-wins";
    case Mutation::CreationUnreported: return "creation-unreported";
    case Mutation::WindowOpensAtOnce: return "window-opens-at-once";
    case Mutation::WindowOpensAtSubmit: return "window-opens-at-submit";
    case Mutation::WindowOpensAtRetry: return "window-opens-at-retry";
    case Mutation::BeginsPastEnough: return "begins-past-enough";
    case Mutation::EnoughForEachStream: return "enough-for-each-stream";
    case Mutation::StartOpensAtOnce: return "start-opens-at-once";
    case Mutation::StartOpensAtSubmit: return "start-opens-at-submit";
    case Mutation::StartWaitsItsTurn: return "start-waits-its-turn";
    case Mutation::StartRefusedIsPassed: return "start-refused-is-passed";
    case Mutation::ExtendDropsStarts: return "extend-drops-starts";
    case Mutation::SecondWaits: return "second-waits";
    case Mutation::WaitsBesideEdit: return "waits-beside-edit";
    case Mutation::WaitsInQuiet: return "waits-in-quiet";
    case Mutation::RetryHidesRejection: return "retry-hides-rejection";
    case Mutation::RetryLostToEarlierRound: return "retry-lost-to-earlier-round";
    case Mutation::CopyLostToRejection: return "copy-lost-to-rejection";
    case Mutation::ResizedEveryAsk: return "resized-every-ask";
    case Mutation::LaterFrameFirst: return "later-frame-first";
    case Mutation::FallbackBesideDead: return "fallback-beside-dead";
    case Mutation::LeftOutStays: return "left-out-stays";
    case Mutation::PackedAgain: return "packed-again";
    case Mutation::AfterOneClean: return "after-one-clean";
    case Mutation::RejectedReadAgain: return "rejected-read-again";
    case Mutation::LostTeachesAlone: return "lost-teaches-alone";
    case Mutation::LostCommits: return "lost-commits";
    case Mutation::TrustAheadOfSource: return "trust-ahead-of-source";
    case Mutation::TrustForgotten: return "trust-forgotten";
    case Mutation::TrustByLaterReads: return "trust-by-later-reads";
    case Mutation::LossUnheard: return "loss-unheard";
    case Mutation::OthersAreForGood: return "others-are-for-good";
    case Mutation::OthersForEver: return "others-for-ever";
    case Mutation::SleepsInFront: return "sleeps-in-front";
    case Mutation::EarlyBehindJudged: return "early-behind-judged";
    case Mutation::WhoeverAsksMakes: return "whoever-asks-makes";
    case Mutation::JudgedBeforeTrust: return "judged-before-trust";
    case Mutation::WalksAgainAtOnce: return "walks-again-at-once";
    case Mutation::WalksBeforeDescribed: return "walks-before-described";
    case Mutation::FirstWalksUntold: return "first-walks-untold";
    case Mutation::GivenForgotten: return "given-forgotten";
    case Mutation::GivenPastItsWalk: return "given-past-its-walk";
    case Mutation::HostsBehindLater: return "hosts-behind-later";
    case Mutation::WalksBeforeMade: return "walks-before-made";
    case Mutation::MakesForItsMaker: return "makes-for-its-maker";
    case Mutation::AheadEndsJob: return "ahead-ends-job";
    case Mutation::AheadNeverLeads: return "ahead-never-leads";
    case Mutation::AheadOpensAtOnce: return "ahead-opens-at-once";
    case Mutation::AheadUncounted: return "ahead-uncounted";
    case Mutation::AheadWinnerCounts: return "ahead-winner-counts";
  }
  return "?";
}

const char* name(ReserveForm f) {
  switch (f) {
    case ReserveForm::None: return "none";
    case ReserveForm::WhileLive: return "while-live";
    case ReserveForm::Standing: return "standing";
  }
  return "?";
}

const char* name(EditDependency d) { return d == EditDependency::Takeover ? "takeover" : "inherit"; }

const char* name(Failure f) {
  switch (f) {
    case Failure::None: return "none";
    case Failure::Incident: return "incident";
    case Failure::Impossible: return "impossible";
    case Failure::OthersHold: return "others-hold";
    case Failure::RetryLimit: return "retry-limit";
    case Failure::DrainFailed: return "drain-failed";
    case Failure::Instantiation: return "instantiation";
    case Failure::Cancelled: return "cancelled";
    case Failure::HoldRefused: return "hold-refused";
    case Failure::Sink: return "sink";
  }
  return "?";
}

const char* name(ClaimState s) {
  switch (s) {
    case ClaimState::Claimed: return "claimed";
    case ClaimState::Admitted: return "admitted";
    case ClaimState::Bound: return "bound";
    case ClaimState::Submitted: return "submitted";
    case ClaimState::Trusted: return "trusted";
    case ClaimState::Failed: return "failed";
    case ClaimState::Abandoned: return "abandoned";
  }
  return "?";
}

const char* name(Phase p) {
  switch (p) {
    case Phase::Candidate: return "candidate";
    case Phase::Instantiating: return "instantiating";
    case Phase::WaitingClaims: return "waiting-claims";
    case Phase::Admitting: return "admitting";
    case Phase::Preparing: return "preparing";
    case Phase::Recording: return "recording";
    case Phase::Recorded: return "recorded";
    case Phase::Submitted: return "submitted";
    case Phase::Final: return "final";
    case Phase::Eligible: return "eligible";
    case Phase::Committing: return "committing";
    case Phase::Committed: return "committed";
    case Phase::Draining: return "draining";
    case Phase::Gone: return "gone";
  }
  return "?";
}

const char* name(Source s) {
  switch (s) {
    case Source::Produced: return "produced";
    case Source::Hold: return "hold";
    case Source::Repeat: return "repeat";
    case Source::Cache: return "cache";
  }
  return "?";
}

const char* name(End e) {
  switch (e) {
    case End::None: return "none";
    case End::Committed: return "committed";
    case End::Delivered: return "delivered";
    case End::Abandoned: return "abandoned";
  }
  return "?";
}

const char* name(Cause c) {
  switch (c) {
    case Cause::None: return "none";
    case Cause::OverflowGrowth: return "overflow-growth";
    case Cause::OverflowCapacity: return "overflow-capacity";
    case Cause::BackendFault: return "backend-fault";
    case Cause::MetalTimeout: return "metal-timeout";
    case Cause::PackRejection: return "pack-rejection";
    case Cause::LostSource: return "lost-source";
    case Cause::Revoked: return "revoked";
    case Cause::Cancelled: return "cancelled";
    case Cause::Stopped: return "stopped";
    case Cause::RefusedBeforeRecord: return "refused-before-record";
    case Cause::BindRefused: return "bind-refused";
    case Cause::RecordTooLarge: return "record-too-large";
    case Cause::HolderEnds: return "holder-ends";
    case Cause::LoansEnd: return "loans-end";
    case Cause::HoldRefused: return "hold-refused";

    case Cause::Superseded: return "superseded";
  }
  return "?";
}

const char* name(Effect::Kind k) {
  switch (k) {
    case Effect::Kind::Guard: return "guard";
    case Effect::Kind::Stop: return "stop";
    case Effect::Kind::Attribute: return "attribute";
    case Effect::Kind::Admit: return "admit";
    case Effect::Kind::Grow: return "grow";
    case Effect::Kind::Release: return "release";
    case Effect::Kind::Drop: return "drop";
    case Effect::Kind::ReadCount: return "read-count";
    case Effect::Kind::MarkTrust: return "mark-trust";
    case Effect::Kind::CommitCopy: return "commit-copy";
    case Effect::Kind::Flush: return "flush";
    case Effect::Kind::RetireRange: return "retire-range";
    case Effect::Kind::ReturnSurface: return "return-surface";
    case Effect::Kind::Reclaim: return "reclaim";
    case Effect::Kind::SetLimit: return "set-limit";
    case Effect::Kind::Describe: return "describe";
    case Effect::Kind::Instantiate: return "instantiate";
    case Effect::Kind::Retry: return "retry";
    case Effect::Kind::Prepare: return "prepare";
    case Effect::Kind::Record: return "record";
    case Effect::Kind::Load: return "load";
    case Effect::Kind::Submit: return "submit";
    case Effect::Kind::Commit: return "commit";
    case Effect::Kind::DiscardHold: return "discard-hold";
    case Effect::Kind::Drain: return "drain";
    case Effect::Kind::Finish: return "finish";
  }
  return "?";
}

const char* name(Event::Kind k) {
  switch (k) {
    case Event::Kind::AddJob: return "add-job";
    case Event::Kind::Cancel: return "cancel";
    case Event::Kind::Described: return "described";
    case Event::Kind::Instantiated: return "instantiated";
    case Event::Kind::Admitted: return "admitted";
    case Event::Kind::Room: return "room";
    case Event::Kind::GrowAnswer: return "grow-answer";
    case Event::Kind::GrowDone: return "grow-done";
    case Event::Kind::Prepared: return "prepared";
    case Event::Kind::Recorded: return "recorded";
    case Event::Kind::Submitted: return "submitted";
    case Event::Kind::SegmentDone: return "segment-done";
    case Event::Kind::RecordingDone: return "recording-done";
    case Event::Kind::SerialFinal: return "serial-final";
    case Event::Kind::CountRead: return "count-read";
    case Event::Kind::TrustCount: return "trust-count";
    case Event::Kind::Committed: return "committed";
    case Event::Kind::Delivered: return "delivered";
    case Event::Kind::SurfaceReleased: return "surface-released";
    case Event::Kind::DrainAnswer: return "drain-answer";
    case Event::Kind::Finished: return "finished";
    case Event::Kind::Released: return "released";
    case Event::Kind::Loaded: return "loaded";
    case Event::Kind::CopyQueued: return "copy-queued";
    case Event::Kind::Flushed: return "flushed";
    case Event::Kind::Revoke: return "revoke";
    case Event::Kind::CancelAttempt: return "cancel-attempt";
    case Event::Kind::Reclaimed: return "reclaimed";
    case Event::Kind::LoadSampled: return "load-sampled";
    case Event::Kind::Fail: return "fail";
    case Event::Kind::HoldReleased: return "hold-released";
    case Event::Kind::Tick: return "tick";
    case Event::Kind::LetGoIdle: return "let-go-idle";
    case Event::Kind::Extend: return "extend";
  }
  return "?";
}

// ---- The ledger ------------------------------------------------------------------------------------------------

bool Ledger::fits(Class c, std::uint64_t charged) const {
  if (c == Class::Master && editWaiting > 0) return false;  // S5: the gate holds master acts, never an edit's
  if (!charged) return true;                                 // edit work: the backlog carries none of it
  return backlog == 0 || backlog + charged <= tq;            // S6, no backfill: master work, lent an edit's class or not
}

void Ledger::grant(Req r, std::uint64_t charged, bool debt, Req submission) {
  grants[r] = Grant{charged, 0, debt, submission};
  backlog += charged;
}

void Ledger::refund(Req r) {
  auto it = grants.find(r);
  if (it == grants.end()) return;
  backlog -= it->second.estimate;
  grants.erase(it);
}

void Ledger::bind(Req r, Serial s) {
  auto it = grants.find(r);
  if (it != grants.end()) it->second.serial = s;
}

void Ledger::retire(Serial s) {
  for (auto it = grants.begin(); it != grants.end();) {
    if (it->second.serial == s) {
      backlog -= it->second.estimate;
      it = grants.erase(it);
    } else {
      ++it;
    }
  }
}

std::uint64_t Ledger::uncarriedDebt() const {
  std::uint64_t d = 0;
  for (const auto& [r, g] : grants)
    if (g.debt && g.serial == 0) d += g.estimate + 1;  // +1: a debt of no estimate still needs its carrier
  return d;
}

std::uint32_t Ledger::submissions() const {
  std::uint32_t n = 0;
  Req last;  // a submission's grants are made together, so they stand together
  for (const auto& [r, g] : grants)
    if (g.submission && g.submission != last) ++n, last = g.submission;
  return n;
}

std::uint64_t Ledger::debt() const {
  std::uint64_t d = 0;
  for (const auto& [r, g] : grants) d += g.debt ? g.estimate : 0;
  return d;
}

// ---- The core ----------------------------------------------------------------------------------------------------

Core::Core(Config config) : config_(config) { ledger_.tq = config.tq; }

Core::Attempt* Core::attempt(AttemptId id) {
  auto it = attempts_.find(id);
  return it == attempts_.end() ? nullptr : &it->second;
}
const Core::Attempt* Core::attempt(AttemptId id) const {
  auto it = attempts_.find(id);
  return it == attempts_.end() ? nullptr : &it->second;
}

void Core::emit(Effect e) {
  switch (e.kind) {
    case Effect::Kind::Describe:
    case Effect::Kind::Instantiate:
    case Effect::Kind::Retry:
    case Effect::Kind::Prepare:
    case Effect::Kind::Record:
    case Effect::Kind::Load:
    case Effect::Kind::Submit: e.lane = Lane::Pool; break;
    case Effect::Kind::Commit:
    case Effect::Kind::DiscardHold:
    case Effect::Kind::Drain:
    case Effect::Kind::Finish: e.lane = Lane::Stream; break;
    default: e.lane = Lane::Scheduler; break;
  }
  // The mutant StopOutsideLock: a stop's guard writes leave the scheduler's order, so a commit check can pass after it.
  if (outsideLock_ && (e.kind == Effect::Kind::Guard || e.kind == Effect::Kind::Stop)) e.lane = Lane::Pool;
  out_->push_back(std::move(e));
}

void Core::note(const Attempt& a, StageNote::Stage s, std::uint32_t unit, bool done, std::string reason) {
  prec(a).stages.push_back(StageNote{s, a.id, unit, done, std::move(reason)});
}

void Core::cause(const Attempt& a, Cause c) {
  AttemptRecord& r = attRecords_[a.id];
  if (r.cause == Cause::None || config_.mutation == Mutation::LastCauseWins) r.cause = c;
}

void Core::guard(Attempt& a, bool cancelled) {
  Effect g;
  g.kind = Effect::Kind::Guard;
  g.job = a.job;
  g.stream = a.stream;
  g.pos = a.pos;
  g.att = a.id;
  g.flag = cancelled;
  emit(g);
}

void Core::liveUp(JobId j) {
  auto it = jobs_.find(j);
  if (it != jobs_.end()) ++it->second.live;
}

void Core::liveDown(JobId j) {
  auto it = jobs_.find(j);
  if (it == jobs_.end() || it->second.live == 0) return;
  if (--it->second.live == 0) it->second.lastLive.set(processed_);
}

void Core::readCount() {
  if (countAsked_) return;
  countAsked_ = true;
  Effect e;
  e.kind = Effect::Kind::ReadCount;
  emit(e);
}

std::uint64_t Core::HoldRec::bytes() const {
  std::uint64_t b = 0;
  for (const auto& [f, h] : frames) b += h.bytes;
  return b;
}

std::uint64_t Core::HoldRec::childBytes() const {
  std::uint64_t b = 0;
  for (const auto& [f, h] : frames)
    if (h.child) b += h.bytes;
  return b;
}

Core::Need Core::needOf(const Unit& u) {
  Need n{.own = 0, .share = u.spec.share, .noLoan = u.noLoanAsked};
  return n.atLeast(u.spec.bytes);
}

Core::Need Core::stillNeeds(const Attempt& a, const Unit& u) const {
  Need n = needOf(u);
  n.noLoan |= noLoanRole(streams_[a.stream].positions[a.pos], unitRole(u));
  return n;
}

void Core::Charge::add(const FrameRec& f) {
  own_ += f.bytes;
  for (int k = 0; k < 2; ++k) {
    const Share& s = f.shares[k];
    if (!s.chunk) continue;
    auto c = std::ranges::find_if(chunks_, [&](const Chunk& x) { return x.kind == k && x.share.chunk == s.chunk; });
    if (c == chunks_.end()) {
      if (s.chunk == stands_[k]) standsAt_[k] = int(chunks_.size());
      c = chunks_.insert(c, Chunk{k, s, {}});
    }
    c->share.bytes = std::max(c->share.bytes, s.bytes);
    c->by.push_back(f.att);
  }
}

void Core::Charge::add(const Need& n, AttemptId by) {
  own_ += n.own;
  for (int k = 0; k < 2; ++k) {
    const std::uint64_t share = n.share[k];
    if (!share) continue;
    const auto serves = [&](const Chunk& c) { return c.kind == k && (n.noLoan ? c.share.size == share : c.share.size >= share); };
    Chunk* to = nullptr;
    for (Chunk& c : chunks_)
      if (by && serves(c) && std::ranges::find(c.by, by) != c.by.end() && (!to || c.share.size < to->share.size)) to = &c;
    Chunk* const stands = standsAt_[k] < 0 ? nullptr : &chunks_[std::size_t(standsAt_[k])];
    if (!to && stands && serves(*stands)) to = stands;
    if (!to) {
      if (!n.noLoan || !stands || stands->share.size < share) standsAt_[k] = int(chunks_.size());
      to = &chunks_.emplace_back(Chunk{k, {0, 0, share, false}, {}});
    }
    to->share.bytes = std::max(to->share.bytes, share);
    to->by.push_back(by);
  }
}

void Core::Charge::oneStands() {
  for (int i = 0; i < int(chunks_.size()); ++i)
    if (int& at = standsAt_[chunks_[i].kind]; at < 0 || chunks_[at].share.size < chunks_[i].share.size) at = i;
}

std::uint64_t Core::Charge::total() const {
  std::uint64_t b = own_;
  for (const Chunk& c : chunks_) b += c.share.bytes;
  return b;
}

Core::Charge Core::charged(const std::function<bool(AttemptId)>& of, bool child) const {
  Charge c(stands_);
  for (const auto& [id, f] : frames_)
    if ((!child || f.child) && of(f.att)) c.add(f);
  for (const auto& [id, h] : holds_)
    if (of(id)) c.add(child ? h.childBytes() : h.bytes());
  if (config_.mutation == Mutation::OldChunksStand) c.oneStands();
  return c;
}

namespace {
bool everyone(AttemptId) { return true; }
}  // namespace

void Core::addAsked(Charge& to, AttemptId but, AttemptId nor, bool child) const {
  std::vector<std::tuple<Req, AttemptId, const Unit*>> asked;
  for (const auto& [id, o] : attempts_)
    if (id != but && id != nor && !o.rounds.empty())
      for (const Unit& u : o.rounds.back().units)
        if ((u.wait == Unit::Wait::Admit || u.wait == Unit::Wait::Grow) && (!child || u.onChild)) asked.emplace_back(u.req, id, &u);
  std::ranges::sort(asked);
  for (const auto& [req, id, u] : asked) to.add(needOf(*u), id);
}

std::uint64_t Core::heldBytes() const { return charged(everyone, false).total(); }
std::uint64_t Core::childHeldBytes() const { return charged(everyone, true).total(); }

// The frame an event's re-read charge (Event::reserved) is of. The charge only grows while the frame lives, so the
// core's figure follows it up and never down (a read made before a growth the core already counted lowers nothing).
FrameId Core::chargedFrame(const Event& e) const {
  FrameId f = e.frame;
  const auto frameOf = [&](AttemptId att, std::uint32_t round, std::uint32_t unit) -> FrameId {
    const Attempt* a = attempt(att);
    if (!a || round >= a->rounds.size() || unit >= a->rounds[round].units.size()) return 0;
    return a->rounds[round].units[unit].frame;
  };
  if (!f)
    if (auto pit = pending_.find(e.req); e.req && pit != pending_.end())
      f = frameOf(pit->second.att, pit->second.round, pit->second.unit);
  if (!f) f = frameOf(e.att, e.round, e.unit);
  return f;
}

std::uint64_t Core::frameCharged(FrameId f) const {
  auto it = frames_.find(f);
  return it == frames_.end() ? 0 : it->second.bytes + it->second.shares[0].bytes + it->second.shares[1].bytes;
}

std::uint64_t Core::heldBy(const Attempt& a) const {
  return charged([&](AttemptId id) { return id == a.id; }, false).total();
}

// What revoking `a` would return (S4): everything held before its first submit, and a completed output's hold.
bool Core::revocableAttempt(const Attempt& a) const {
  if (a.death != Death::None) return false;
  if (a.commitReq) return false;  // its commit is out: only its own answer decides
  if (a.phase == Phase::Eligible) return config_.mutation != Mutation::EligibleHeld;
  // Its work is final and it waits for trust: what it keeps then is its output's hold, revocable as when Eligible.
  if (a.phase == Phase::Final) return holds_.count(a.id) && config_.mutation != Mutation::EligibleHeld;
  if (a.phase >= Phase::Committing) return false;
  // Its submitted work drains first. A retry round whose earlier rounds are final holds only what it took before its
  // own first submit (the holdings table: an admitted frame and unsubmitted recordings are revocable, only what a
  // submitted recording uses drains), so it is revocable like a first round.
  if (!a.outstanding.empty()) return false;
  if (config_.mutation == Mutation::RetryRoundsHeld && !a.serials.empty()) return false;
  // A retry being instantiated (or waiting on its reads) has no round of its own yet: the last round is the finished one
  // whose submissions are all final (none outstanding), so it holds only the frames it carries, revocable as above.
  const bool noRoundYet = a.phase == Phase::Instantiating || a.phase == Phase::WaitingClaims;
  // A submit step between its grant and its submit is still revocable: what it submits then drains (S4).
  if (!a.rounds.empty() && !noRoundYet)
    for (const Unit& u : a.rounds.back().units)
      if (u.submitted) return false;
  if (config_.mutation == Mutation::NonWinnerWaitsHolding) return false;
  return true;
}

std::uint64_t Core::revocable(const Attempt& a) const { return revocableAttempt(a) ? heldBy(a) : 0; }

std::optional<std::pair<JobId, std::uint32_t>> Core::winnerHead() const {
  std::optional<std::tuple<Class, std::uint64_t, std::uint32_t, bool, std::uint32_t>> best;
  std::optional<std::pair<JobId, std::uint32_t>> out;
  for (const std::uint32_t s : openStreams_) {
    const Stream& st = streams_[s];
    const Job& j = jobs_.at(st.job);
    if (j.stopped || st.finishing || st.head >= st.positions.size() || sleeps(s)) continue;
    if (st.makesFor && config_.mutation == Mutation::AheadNeverLeads) continue;
    const Turn t = turnOf(s, st.head);
    const auto k = std::make_tuple(j.spec.cls, j.order, t.pos, t.frame, s);
    if (!best || k < *best) {
      best = k;
      out = std::make_pair(JobId(s), st.head);
    }
  }
  return out;  // (stream index, position)
}

AttemptId Core::winnerAttempt() const {
  const auto w = winnerHead();
  if (!w) return 0;
  return streams_[w->first].positions[w->second].current;
}

bool Core::isWinner(const Attempt& a) const {
  if (a.death != Death::None) return false;
  return winnerAttempt() == a.id;
}

std::vector<AttemptId> Core::orderNow() const {
  std::vector<std::tuple<int, Class, std::uint64_t, std::uint64_t, AttemptId>> v;
  const AttemptId w = winnerAttempt();
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None) continue;
    v.emplace_back(id == w ? 0 : 1, effClass(a), distance(a.stream, a.pos), jobs_.at(a.job).order, id);
  }
  std::sort(v.begin(), v.end());
  std::vector<AttemptId> out;
  for (const auto& t : v) out.push_back(std::get<4>(t));
  return out;
}

const std::vector<AttemptId>& Core::priority() const {
  const AttemptId w = winnerAttempt();
  // A lent class (Inherit) follows the claims' states, which change in many places.
  if (!orderStands_ || orderOf_ != w || config_.editDependency == EditDependency::Inherit) {
    order_ = orderNow();
    orderOf_ = w;
    orderStands_ = true;
  }
  return order_;
}

template <class Act> void Core::eachPublished(Attempt& a, const Unit& u, Act act) {
  for (const auto& [key, gen] : a.claims) {
    if (!writes(u, key) || (config_.mutation == Mutation::HostsOneKey && key != u.spec.publishes.front())) continue;
    if (Claim& c = claims_.at(key); c.gen == gen && c.producer == a.id) act(key, c);
  }
}

Resolved Core::claimAnew(Attempt* a, AttemptId att, Key key, Claim& c, bool fresh) {
  if (config_.mutation != Mutation::TakenOverUnnamed) pass(key, c, c.state);  // a takeover ends one that stood
  if (fresh) c.gen = genFloor_;
  else pastReaders_.push_back(ReaderCount{key, c.gen, std::uint32_t(c.consumers.size())});
  ++c.gen;
  c.state = ClaimState::Claimed;
  c.early = false;
  c.producer = att;
  c.consumers.clear();
  if (a) a->claims.emplace_back(key, c.gen);
  return Resolved::Publish;
}

Core::Turn Core::turnOf(std::uint32_t stream, std::uint32_t pos) const {
  const Stream& st = streams_[stream];
  if (!st.makesFor) return {stream, pos, true};
  return {*st.makesFor, st.positions[pos].of, false};
}

std::uint32_t Core::streamOf(JobId job, std::uint32_t stream) const { return jobs_.at(job).streams.at(stream); }

// A committed one is behind all: its attempt has only to go.
std::uint64_t Core::distance(std::uint32_t stream, std::uint32_t pos) const {
  const Turn t = turnOf(stream, pos);
  const std::uint32_t head = streams_[t.stream].head;
  if (t.frame) return std::uint64_t(std::uint32_t(pos - head)) << 1 | 1;
  return streams_[stream].positions[pos].committed ? ~std::uint64_t(0) : std::uint64_t(t.pos - std::min(t.pos, head)) << 1;
}

// The position whose turn comes after this one's, of its frames and what is made ahead of them.
std::optional<std::pair<std::uint32_t, std::uint32_t>> Core::after(std::uint32_t stream, std::uint32_t pos) const {
  const Turn t = turnOf(stream, pos);
  const Stream& frames = streams_[t.stream];
  const std::uint32_t next = t.frame ? pos + 1 : std::max(t.pos, frames.head);
  if (frames.madeBy) {
    const Stream& m = streams_[*frames.madeBy];
    for (std::uint32_t p = t.frame ? m.head : pos + 1; p < m.positions.size() && m.positions[p].of <= next; ++p)
      if (!m.positions[p].committed) return std::pair{*frames.madeBy, p};
  }
  return next < frames.positions.size() ? std::optional(std::pair{t.stream, next}) : std::nullopt;
}

// Every frame whose turn has come to say so has what it needs made ahead of it, but for what is there, is being made, or is
// to be made for a frame before it. In the frames' order: of two that need a product, the first has it made.
void Core::makeAhead(std::uint32_t stream) {
  Stream& st = streams_[stream];
  if (!st.madeBy || jobs_.at(st.job).stopped) return;
  Stream& m = streams_[*st.madeBy];
  for (; st.asked < st.positions.size() && st.positions[st.asked].described; ++st.asked) {
    Position& p = st.positions[st.asked];
    for (Ahead& x : std::exchange(p.ahead, {})) {
      std::ranges::sort(x.makes);
      std::erase_if(x.makes, [&](Key k) {
        const auto c = claims_.find(k);
        if (c != claims_.end() && c->second.state != ClaimState::Failed && c->second.state != ClaimState::Abandoned) return true;
        return m.making.contains(k);  // for a frame before it
      });
      if (x.makes.empty()) continue;
      Position q;
      q.described = true;
      q.of = st.asked;
      q.pictures = p.pictures;
      q.wants = x.makes;
      q.wants.insert(q.wants.end(), x.reads.begin(), x.reads.end());
      std::ranges::sort(q.wants);
      q.makes = std::move(x.makes);
      for (const Key k : q.makes) m.making.emplace(k, std::uint32_t(m.positions.size()));
      m.positions.push_back(std::move(q));
      roomChanged();
      if (p.set) nameSet(*st.madeBy, std::uint32_t(m.positions.size()) - 1, sets_.at(p.set).of);
    }
  }
}

// Whether a position waits for what makes, ahead of an earlier frame or of its own, something that it may ask for: until
// that one's walk is over, since from then on the product has a maker to wait for. It holds nothing meanwhile, and what it
// waits for never waits for it: each waits for those before it alone, and a frame's products come before the frame.
bool Core::behindMade(std::uint32_t stream, std::uint32_t pos) const {
  const Turn t = turnOf(stream, pos);
  const Stream& frames = streams_[t.stream];
  if (!frames.madeBy || config_.mutation == Mutation::WalksBeforeMade) return false;
  const Position& p = streams_[stream].positions[pos];
  if (!p.ahead.empty()) return true;  // a frame before it is still to say what it needs
  return std::ranges::any_of(p.wants, [&](Key k) {
    const Position* q = makerBefore(stream, pos, k);
    const Attempt* a = q ? attempt(q->current) : nullptr;
    return q && (!a || a->death != Death::None || a->reresolve || a->phase < Phase::WaitingClaims);
  });
}

// What makes this product ahead of an earlier frame or of the position's own, where that is not done yet.
const Core::Position* Core::makerBefore(std::uint32_t stream, std::uint32_t pos, Key key) const {
  const Turn t = turnOf(stream, pos);
  const Stream& frames = streams_[t.stream];
  if (!frames.madeBy) return nullptr;
  const Stream& m = streams_[*frames.madeBy];
  const auto it = m.making.find(key);
  return it != m.making.end() && (t.frame ? m.positions[it->second].of <= pos : it->second < pos) ? &m.positions[it->second] : nullptr;
}

void Core::close(std::uint32_t stream, std::uint32_t pos, End end, AttemptId by) {
  Stream& m = streams_[stream];
  Position& p = m.positions[pos];
  p.committed = true;
  ++m.committed;
  unnameSet(stream, pos);
  p.wants.clear();
  for (const Key k : p.makes) m.making.erase(k);
  p.makes.clear();
  p.holdNoLoan.clear();
  p.bindWait = 0;
  bindPending_.erase({stream, pos});
  bindWaiting_.erase({stream, pos});
  PositionRecord& r = posRecords_[positionKey(m.job, m.index, pos)];
  r.end = end;
  r.by = by;
  while (m.head < m.positions.size() && m.positions[m.head].committed) ++m.head;
  orderStands_ = false;
}

// Nothing is delivered, so they are done in any order.
void Core::made(Attempt& a) {
  ++returnsEpoch_;
  unpin(a);
  if (ticketWaiters_) reclaimDue_ = true;
  a.phase = Phase::Committed;
  close(a.stream, a.pos, End::Committed, a.id);
  maybeGone(a);
}

// What can't be made ahead ends no job. Its keys are free again: who wants one makes it as if nothing had been made ahead,
// and what ends that frame's job then is its own.
void Core::leaveAhead(Attempt& a) {
  const std::uint32_t stream = a.stream, pos = a.pos;
  cause(a, Cause::Superseded);
  kill(a, Death::Superseded);
  close(stream, pos, End::Abandoned, 0);
}

// One whose frame is committed is of no use to it, and may have lost its attempt: it doesn't begin again.
void Core::closePassed() {
  for (const std::uint32_t si : openStreams_) {
    const Stream& m = streams_[si];
    if (!m.makesFor || jobs_.at(m.job).stopped) continue;
    for (std::uint32_t p = m.head; p < m.positions.size() && m.positions[p].of < streams_[*m.makesFor].head; ++p)
      if (const Position& q = m.positions[p]; !q.committed && !q.current && !q.returning) close(si, p, End::Abandoned, 0);
  }
}

std::uint32_t Core::shotBegin(const Stream& st, std::uint32_t pos) const {
  const std::size_t shot = shotOf(st, pos);
  return shot ? std::max(st.head, st.starts[shot - 1]) : st.head;
}

// Which thread asks first says nothing about which frame needs a product first. A later frame that made it had the
// earlier one wait for it, or lose it to that one with all it had made. The claim goes to the first frame that wants it, as
// one taken over does: its walk finds it adopted and makes it, and one whose walk ends without it, or that dies, gives it
// up, which wakes who was told to read it. A retry is told to read nothing that is still to be made: it holds its frames.
Core::Attempt* Core::firstWanting(const Attempt& a, Key key) {
  if (config_.mutation == Mutation::WhoeverAsksMakes || a.death != Death::None || !a.rounds.empty()) return nullptr;
  const Turn t = turnOf(a.stream, a.pos);
  Stream& st = streams_[t.stream];
  for (std::uint32_t p = shotBegin(st, t.pos); p < t.pos; ++p) {
    const Position& pos = st.positions[p];
    if (!std::ranges::binary_search(pos.wants, key)) continue;
    Attempt* f = attempt(pos.current);
    if (f && f->death == Death::None && f->rounds.empty() &&
        (!f->kept.contains(key) || config_.mutation == Mutation::GivenPastItsWalk) &&
        (f->phase == Phase::Candidate || f->phase == Phase::Instantiating))
      return f;
  }
  return nullptr;
}

// Only a frame with something to make waits, and only for descriptions under way, which wait for nothing here.
bool Core::behindWants(const Attempt& a) const {
  const Stream& st = streams_[a.stream];
  if (config_.mutation == Mutation::WalksBeforeDescribed || st.makesFor) return false;  // every frame before its own is described
  bool open = false;
  for (std::uint32_t p = shotBegin(st, a.pos); p < a.pos; ++p) open |= st.positions[p].describing;
  return open && std::ranges::any_of(st.positions[a.pos].wants, [&](Key k) {
    const auto c = claims_.find(k);
    return c == claims_.end() || c->second.state == ClaimState::Failed || c->second.state == ClaimState::Abandoned;
  });
}

void Core::keptOwn(AttemptId att, Key key) {
  if (Attempt* a = attempt(att)) a->kept.insert(key);
}

bool Core::madeAhead(AttemptId att, Key key) const {
  const auto c = claims_.find(key);
  const auto a = attempts_.find(att), maker = c == claims_.end() ? attempts_.end() : attempts_.find(c->second.producer);
  if (a == attempts_.end() || maker == attempts_.end()) return false;
  const Turn mine = turnOf(a->second.stream, a->second.pos), its = turnOf(maker->second.stream, maker->second.pos);
  return mine.stream == its.stream && (std::pair(its.pos, its.frame) < std::pair(mine.pos, mine.frame) ||
                                       config_.mutation == Mutation::HostsBehindLater);
}

Resolved Core::resolve(AttemptId att, Key key) {
  Attempt* a = attempt(att);
  ++returnsEpoch_;  // the resolver can pin or replace a generation between scheduler steps
  const auto [at, fresh] = claims_.try_emplace(key);
  Claim& c = at->second;
  const PositionKey pk = a ? pkey(*a) : PositionKey{};
  if (fresh || c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) {
    Attempt* f = a ? firstWanting(*a, key) : nullptr;
    if (!f) return claimAnew(a, att, key, c, fresh);
    claimAnew(f, f->id, key, c, fresh);
    f->adopted.insert(key);  // and `att` reads it, below
  }
  // A claim it adopted: produce it. The adoption stands until an instance of it stands (onInstantiated), so a restart
  // of the winner never gives the claim back.
  if (c.producer == att && a && a->adopted.count(key)) return Resolved::Publish;
  if (c.producer == att) {
    // A retry of the producer itself: the product its earlier round published is read while it stands.
    if (a) a->ownReads.emplace_back(key, c.gen);
    c.consumers.insert(pk);
    return Resolved::Read;
  }
  if (c.state == ClaimState::Trusted) {
    if (a) a->reads.emplace_back(key, c.gen);
    c.consumers.insert(pk);
    return Resolved::Read;
  }
  // A live generation of another attempt. The winner never waits on a claim not yet admitted: it takes it over.
  if (a && c.state == ClaimState::Claimed && isWinner(*a)) {
    if (Attempt* former = attempt(c.producer)) {
      if (former->phase == Phase::WaitingClaims) tally_.add(&CoreCounters::chainTakeovers);  // it waited on a claim of its own
      former->reresolve = true;
      former->adopted.erase(key);
      std::erase_if(former->claims, [&](const auto& k) { return k.first == key; });
    }
    tally_.add(&CoreCounters::takeovers);
    const Resolved r = claimAnew(a, att, key, c, false);
    adopt(*a);  // kept across the winner's restarts, as one taken over at a step (winnerClaims)
    return r;
  }
  if (a) a->reads.emplace_back(key, c.gen);
  c.consumers.insert(pk);
  if (std::find(c.waiters.begin(), c.waiters.end(), att) == c.waiters.end()) c.waiters.push_back(att);
  return Resolved::Read;
}

std::vector<std::uint64_t> Core::readAhead(AttemptId att, const ProductWalk& walk, const std::vector<Key>& keys) {
  std::vector<std::uint64_t> out(keys.size());
  const Attempt* a = attempt(att);
  if (!a || a->death != Death::None || a->req != walk.epoch || a->reresolve) return out;
  for (std::size_t k = 0; k < keys.size(); ++k) {
    // Not one that is still to be submitted: whether to wait for it or to take it over is asked when it is needed.
    const auto c = claims_.find(keys[k]);
    if (c == claims_.end() || (c->second.state != ClaimState::Submitted && c->second.state != ClaimState::Trusted) || c->second.producer == att)
      continue;
    if (resolve(att, keys[k]) == Resolved::Read) out[k] = c->second.gen;
  }
  return out;
}

// Its frame reads none of them: from here on it waits for none and is not lost with one. (One that is lost while the walk
// still runs has it walk again, whether it would have been read or not.)
void Core::leaveOut(AttemptId att, const std::vector<Key>& keys) {
  Attempt* p = attempt(att);
  if (!p) return;
  Attempt& a = *p;
  for (const Key key : keys) {
    // Of each walk since the last round (those before are its own: Round::reads), since one may have walked more than once.
    const auto from = a.reads.begin() + (a.rounds.empty() ? 0 : a.rounds.back().reads);
    const auto gone = std::remove_if(from, a.reads.end(), [&](const auto& r) { return r.first == key; });
    if (gone == a.reads.end()) continue;
    a.reads.erase(gone, a.reads.end());
    if (std::ranges::count(a.reads, key, &std::pair<Key, std::uint64_t>::first)) continue;
    if (const auto c = claims_.find(key); c != claims_.end()) {
      std::erase(c->second.waiters, a.id);
      c->second.consumers.erase(pkey(a));
    }
    if (ticketWaiters_) reclaimDue_ = true;  // the store may give it up now
    loose_.push_back(key);
  }
}

ProductStep Core::productAsk(AttemptId att, ProductWalk& walk, Key key, ProductOffer offer) {
  const Attempt* a = attempt(att);
  if (offer.fresh || !a || a->death != Death::None) return {};
  if (offer.renewing) {
    // Taken over since its first walk, and perhaps ended since then: its claim has another producer, or has left.
    const auto c = claims_.find(key);
    if (c == claims_.end() || c->second.producer != att) return {};
  } else {
    // Its maker's walk was over as this one began, and has to start over: so does this one, and waits for it again.
    if (const auto c = claims_.find(key);
        a->rounds.empty() && config_.mutation != Mutation::WalksBeforeMade && config_.mutation != Mutation::MakesForItsMaker &&
        (c == claims_.end() || c->second.state == ClaimState::Failed || c->second.state == ClaimState::Abandoned) &&
        makerBefore(a->stream, a->pos, key))
      attempt(att)->reresolve = true;
    if ((a->req != walk.epoch || a->reresolve) && config_.mutation != Mutation::SupersededVerdict) return {};
    // Keep walks the inputs in this unit; it must not make another claim
    // or pin a suffix behind the request that stopped this walk.
    if (walk.waiting && config_.mutation != Mutation::AcquireAfterWait &&
        config_.mutation != Mutation::ProductNeverIgnored) return {};
  }
  ProductStep s;
  s.answer = offer.renewing ? Resolved::Publish : resolve(att, key);
  s.gen = claims_.at(key).gen;
  s.acquire = offer.stored != s.gen;
  if (!s.acquire && s.answer == Resolved::Publish && !offer.sameLayout) {
    s.answer = Resolved::Keep;
    if (config_.mutation == Mutation::LayoutEndsJob) {
      s.explain = !walk.error;
      walk.error = true;
      return s;
    }
    // A generation nobody has produced is its producer's to size. One made at another layout (an earlier walk of its
    // own, before a larger size was learned, or a reader's) is left for a new one, and the caller asks again. A position's
    // sizes only grow, but for the spare on them, which it gives up once: so this ends.
    s.reopened = s.gen;
    s.gen = openAnew(*attempt(att), key, ClaimState::Abandoned, claims_.at(key).state);
    tally_.add(&CoreCounters::generationsResized);
  }
  s.pin = s.answer != Resolved::Keep;
  return s;
}

void Core::productAccepted(ProductWalk& walk, Key key, const ProductStep& s,
                           const std::vector<std::uint64_t>& components, std::uint64_t alignment) const {
  if (!s.pin || !walk.pins.emplace(key, s.gen).second || walk.waiting) return;
  // Charge the actual layout (a Read can adopt a different split). The
  // layer rounds each component, not the total; the model uses quanta.
  for (auto bytes : components) walk.held += (bytes + alignment - 1) & ~(alignment - 1);
}

ProductStep Core::productRefused(AttemptId att, ProductWalk& walk, Key key, ProductStep s,
                                 bool waits, Obstacle obstacle, std::uint64_t request) const {
  s.pin = false;
  s.answer = Resolved::Keep;
  s.saveLineage = waits;
  const Attempt* a = attempt(att);
  if (!a || a->death != Death::None || claims_.at(key).gen != s.gen ||
      (walk.epoch && (a->req != walk.epoch || a->reresolve) && config_.mutation != Mutation::SupersededVerdict))
    return s;
  if (waits && !walk.waiting) {
    walk.waiting = s.takeTicket = true;
    walk.obstacle = config_.mutation == Mutation::ProductDeviceAsRoot && obstacle == Obstacle::Device
                        ? Obstacle::Root : obstacle;
    walk.request = request;
  }
  s.explain = !walk.error || (!waits && !walk.never);
  walk.error = true;
  if (!waits) walk.never = true;
  return s;
}

Answer Core::productResult(const ProductWalk& walk, std::uint64_t limit, Event& d) const {
  // A Never on a lineage retry wins over a sibling's Wait. Otherwise
  // each retry can make the other product an arrival again, indefinitely.
  if (walk.waiting && (!walk.never || config_.mutation == Mutation::ProductNeverIgnored)) {
    d.obstacle = walk.obstacle;
    d.value = walk.request;
    d.productHeld = walk.held + (config_.mutation == Mutation::InflateProductHeld ? 256 : 0);
    d.productLimit = limit;
    return d.answer = Answer::Wait;
  }
  return walk.error ? Answer::Never : Answer::Granted;
}

std::uint64_t Core::renewFailedProducer(AttemptId att, Key key) {
  Attempt* a = attempt(att);
  auto it = claims_.find(key);
  if (!a || a->death != Death::None || it == claims_.end() || it->second.producer != att) return 0;
  // Only the rejected unit's own production failed. Other recorded units keep their generations.
  return openAnew(*a, key, ClaimState::Failed, ClaimState::Admitted);
}

std::uint64_t Core::openAnew(Attempt& a, Key key, ClaimState left, ClaimState next) {
  Claim& c = claims_.at(key);
  const auto old = std::pair{key, c.gen};
  pass(key, c, left);
  wakeWaiters(c);
  std::erase(a.claims, old);
  ++returnsEpoch_;
  claimAnew(&a, a.id, key, c, false);  // it is this frame's to make again, whoever else wants it
  c.state = next;
  for (auto& kg : a.ownReads)
    if (kg == old) kg.second = c.gen;
  return c.gen;
}

// Eligible has finished all its readers and trust checks. Only the output waits for commit;
// keeping source pins too can block the head that must commit before this position.
bool Core::needsInstance(AttemptId id) const {
  if (config_.mutation == Mutation::DestroyResolving)
    if (const Attempt* a = attempt(id); a && a->reresolve && a->leases) return false;
  const Phase p = phase(id);
  // A fresh Candidate never consumes the superseded instance. Its old
  // pins must retire even while a winner's turn gates the next walk.
  if (p == Phase::Gone || (p == Phase::Candidate && !attemptLeases(id))) return false;
  return config_.mutation == Mutation::PinUntilCommit || p < Phase::Eligible || p == Phase::Draining;
}

bool Core::trusted(Key key, std::uint64_t generation) const {
  const auto it = claims_.find(key);
  return it != claims_.end() && it->second.gen == generation && it->second.state == ClaimState::Trusted;
}

bool Core::evictProduct(Key key, std::uint64_t generation) {
  if (config_.mutation == Mutation::KeepProducts) return false;
  auto it = claims_.find(key);
  if (it == claims_.end() || it->second.gen != generation || it->second.state != ClaimState::Trusted) return false;
  const auto kg = std::pair{key, generation};
  for (const auto& [id, a] : attempts_) {
    if (!needsInstance(id) || config_.mutation == Mutation::EvictPinned) continue;
    if (std::ranges::find(a.claims, kg) != a.claims.end() || std::ranges::find(a.reads, kg) != a.reads.end() ||
        std::ranges::find(a.ownReads, kg) != a.ownReads.end()) return false;
  }
  // The next resolve publishes a new generation. Never leave a Trusted claim naming an empty store slot.
  // This eviction is part of the probe, before its outstanding sample.
  pass(key, it->second, ClaimState::Abandoned);
  loose_.push_back(key);
  return true;
}

std::vector<ReaderCount> Core::readers() const {
  std::vector<ReaderCount> out = pastReaders_;
  for (const auto& [k, c] : claims_)
    out.push_back(ReaderCount{k, c.gen, std::uint32_t(c.consumers.size())});
  return out;
}

Visits Core::visits() const {
  Visits v{attRecords_.visited(),  posRecords_.visited(), claims_.visited(), ranges_.visited(),
           submissions_.visited(), jobs_.visited(),       streams_.visited()};
  for (const Stream& s : streams_.uncounted()) v.positions += s.positions.visited();
  v.live = attempts_.visited();
  return v;
}

void Core::pass(Key key, Claim& c, ClaimState state) {
  if (c.gen && c.state != ClaimState::Failed && c.state != ClaimState::Abandoned) passed_.emplace_back(key, c.gen);
  c.state = state;
}

void Core::wakeWaiters(Claim& c) {
  for (AttemptId w : std::exchange(c.waiters, {}))
    if (Attempt* r = attempt(w); r && r->death == Death::None) {
      // Readers re-resolve when the generation they waited on failed or was abandoned; a trusted one admits them.
      if (c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) r->reresolve = true;
      if (c.state == ClaimState::Trusted) askWaitingTrust(*r);
    }
}

// Whoever waits for such a product may keep the retry of its maker from being submitted, so it can't be left for the end.
void Core::askWaitingTrust(Attempt& a) {
  if (config_.mutation == Mutation::TrustForgotten || a.reresolve) return;  // it is about to give up what it made
  const std::size_t judged = a.rounds.size() - (a.rounds.size() && a.phase == Phase::Submitted);
  for (std::uint32_t r = 0; r < judged; ++r) askTrust(a, r);
}

// Keeps what the attempt has claimed and nobody has begun to make, for its next walk to publish. Only that: what an
// earlier round of it made stands, and a retry reads it. Told to publish that, it would record a second producer of the
// generation, which the layer refuses, and the job would end.
void Core::adopt(Attempt& a) {
  for (const auto& [key, gen] : a.claims)
    if (const Claim& c = claims_.at(key);
        (c.gen == gen && c.state == ClaimState::Claimed) || config_.mutation == Mutation::AdoptsWhatStands)
      a.adopted.insert(key);
}

void Core::dropClaimsKeepingAdopted(Attempt& a) {
  std::vector<std::pair<Key, std::uint64_t>> keep;
  for (const auto& kg : a.claims)
    if (a.adopted.count(kg.first)) keep.push_back(kg);
  std::erase_if(a.claims, [&](const auto& kg) { return a.adopted.count(kg.first) > 0; });
  abandonClaims(a);
  a.claims = std::move(keep);
}

void Core::abandonClaims(Attempt& a) {
  for (const auto& [key, gen] : a.claims) {
    auto it = claims_.find(key);
    if (it == claims_.end()) continue;
    Claim& c = it->second;
    if (c.gen != gen || c.producer != a.id) continue;
    if (c.state == ClaimState::Trusted || c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) continue;
    pass(key, c, ClaimState::Abandoned);
    tally_.add(&CoreCounters::abandoned);
    wakeWaiters(c);
  }
  if (config_.mutation != Mutation::KeepClaimWaiter) stopWaiting(a);
}

void Core::stopWaiting(const Attempt& a) {
  for (const auto& [key, gen] : a.reads) std::erase(claims_.at(key).waiters, a.id);
}

void Core::letNames(const Attempt& a) {
  for (const auto* named : {&a.claims, &a.reads, &a.ownReads})
    for (const auto& [key, gen] : *named) loose_.push_back(key);
}

void Core::discardHold(Attempt& a) {
  const auto h = holds_.find(a.id);
  if (!a.holdsOutput && (h == holds_.end() || h->second.discarding)) return;
  Effect e;
  e.kind = Effect::Kind::DiscardHold;
  e.stream = a.stream;
  e.att = a.id;
  emit(e);
  a.holdsOutput = false;
  if (h != holds_.end()) h->second.discarding = true;
}

// Independent of the winner: a commit out ends with its sink's I/O, and a discard with its own effect.
bool Core::holdReturning() const {
  for (const auto& [id, h] : holds_) {
    if (config_.mutation == Mutation::HoldAsReturning) return true;
    const Attempt* a = attempt(id);
    if (h.discarding || !a || a->death != Death::None || a->commitReq || a->phase >= Phase::Committing) return true;
  }
  return false;
}

void Core::releaseFrames(Attempt& a) {
  if (a.leases > 0 && config_.mutation != Mutation::ReleaseBeforeLease) return;
  for (auto& [id, f] : frames_) {
    if (f.att != a.id || f.releasing) continue;
    f.releasing = true;
    Effect e;
    e.kind = Effect::Kind::Release;
    e.att = a.id;
    e.frame = id;
    emit(e);
  }
}

void Core::kill(Attempt& a, Death d) {
  if (d == Death::Cold && config_.mutation == Mutation::NoColdRoute) return;  // the mutant: the attempt keeps waiting
  if (a.death != Death::None) return;
  if (config_.mutation == Mutation::RetryAfterEligible && a.phase == Phase::Eligible && d == Death::Revoked) {
    // Reuse the finished output's last frame instead of instantiating a fresh successor.
    Effect x;
    x.kind = Effect::Kind::Record;
    x.job = a.job;
    x.att = a.id;
    x.frame = round(a).units.back().frame;
    x.waitOnRefusal = true;
    emit(x);
    return;
  }
  ++returnsEpoch_;
  a.death = d;
  editsAlive_ -= a.cls == Class::Edit;
  if (config_.mutation != Mutation::OrderKeepsDead) orderStands_ = false;
  if (lead_.deviceTurn == a.id && config_.mutation != Mutation::DeviceTurnOutlivesWinner) lead_.deviceTurn = 0;
  if (lead_.productTurn == a.id) lead_.productTurn = 0;
  // A new refusal preserves its original turn even if another wake arrives before Released.
  // A genuinely independent end frees the turn; Release is dispatched before the next admission.
  served(a.id);
  if (a.phase != Phase::Committed) a.phase = Phase::Draining;
  Stream& st = streams_[a.stream];
  Position& p = st.positions[a.pos];
  if (p.current == a.id && !p.committed) p.current = 0;
  if (d == Death::Revoked && deviceWait() && config_.mutation != Mutation::ReturnOnEmission) p.returning = a.id;
  if (config_.mutation == Mutation::HoldNamesAttempt && lead_.of == std::pair{JobId(a.stream), a.pos}) letGo(true);
  guard(a, true);
  if (config_.mutation != Mutation::HeldClaimKept || !lead_.heldOut.contains({a.stream, a.pos})) abandonClaims(a);
  if (a.phase == Phase::Draining) {
    for (std::uint32_t ri = 0; ri < a.rounds.size(); ++ri)
      for (std::uint32_t i = 0; i < a.rounds[ri].units.size(); ++i) {
        Unit& u = a.rounds[ri].units[i];
        if (u.recorded && !u.submitting && !u.submitted && !u.dropped) dropUnit(a, ri, i);
      }
  }
  releaseFrames(a);
  returnSurfaceIfIdle(a);  // now, unless a submit in flight or an outstanding serial may still write it
  if (!a.commitReq) discardHold(a);
  endLoadWait(a);
  if (config_.mutation == Mutation::UnpinAtDeath) unpin(a);  // else once its last work is done (maybeGone)
  if (d == Death::Revoked) {
    tally_.add(&CoreCounters::revocations);
    tally_.job(a.job, &JobCounts::revoked);
    bool recorded = false;
    if (!a.rounds.empty())
      for (const Unit& u : a.rounds.back().units) recorded |= u.recorded;
    tally_.revoked(a.id, recorded);
  } else if (d != Death::None) {
    tally_.staleOutcome(a.id, 3);
  }
  maybeGone(a);
}

// A recording made and never submitted is dropped (Dropped, nothing counted): its recording is the rework the record
// counts (the edit dependency's forms are chosen on it).
void Core::dropUnit(Attempt& a, std::uint32_t round, std::uint32_t unit) {
  Unit& u = a.rounds[round].units[unit];
  u.dropped = true;
  tally_.add(&CoreCounters::droppedUnits);
  tally_.add(&CoreCounters::droppedEstimate, u.spec.estimate);
  tally_.job(a.job, &JobCounts::droppedUnits);
  tally_.job(a.job, &JobCounts::droppedEstimate, u.spec.estimate);
  Effect e;
  e.kind = Effect::Kind::Drop;
  e.att = a.id;
  e.unit = unit;
  e.round = round;
  emit(e);
}

// A dead attempt's surface goes back once nothing can still write it: no submit of it in flight, no serial of it
// outstanding, and no commit of it out (S4's effect leases, applied to the ring).
void Core::returnSurfaceIfIdle(Attempt& a) {
  if (a.surface < 0 || a.commitReq || a.leases) return;  // a record in flight may still bind it
  for (Serial o : a.outstanding)
    if (o) return;
  for (const Round& r : a.rounds)
    for (const Unit& u : r.units)
      if (u.submitting && !u.submitted) return;
  Stream& st = streams_[a.stream];
  Effect e;
  e.kind = Effect::Kind::ReturnSurface;
  e.stream = a.stream;
  e.value = std::uint64_t(a.surface);
  emit(e);
  st.surfaces[a.surface] = Stream::Surf::Free;
  st.surfaceOwner[a.surface] = 0;
  a.surface = -1;
}

void Core::maybeGone(Attempt& a) {
  if (a.phase == Phase::Gone) return;
  if (a.death != Death::None) returnSurfaceIfIdle(a);  // each lease or serial returned may free it
  if (a.death == Death::None && a.phase != Phase::Committed) return;
  if (a.leases > 0 || !a.outstanding.empty() || a.commitReq) return;
  for (const Round& r : a.rounds)
    for (const Unit& u : r.units)
      if (u.recLive || u.wait == Unit::Wait::Admit || u.wait == Unit::Wait::Grow) return;
  for (const auto& [id, f] : frames_)
    if (f.att == a.id) {
      if (!f.releasing) releaseFrames(a);
      return;
    }
  if (a.surface >= 0 || a.holdsOutput || holds_.count(a.id)) return;
  stopWaiting(a);
  letNames(a);
  unpin(a);
  Position& p = streams_[a.stream].positions[a.pos];
  if (p.returning == a.id) p.returning = 0;
  ++returnsEpoch_;
  a.phase = Phase::Gone;
  if (ticketWaiters_) reclaimDue_ = true;  // its last reader or producer pin can now go
  gone_.push_back(a.id);  // erased when the step ends: callers up the stack may still hold the reference
}

void Core::collect() {
  for (const AttemptId id : gone_) {
    const Attempt& a = attempts_.at(id);
    editsAlive_ -= a.cls == Class::Edit && a.death == Death::None;
    attempts_.erase(id);
  }
  if (!gone_.empty()) orderStands_ = false;
  gone_.clear();
  if (config_.mutation == Mutation::KeepFinishedClaims) loose_.clear();
  for (const Key key : loose_) {
    const auto it = claims_.find(key);
    if (it == claims_.end()) continue;
    const Claim& c = it->second;
    if (c.state != ClaimState::Failed && c.state != ClaimState::Abandoned) continue;
    if (std::ranges::any_of(attempts_, [&](const auto& x) { return names(x.second, key); })) continue;
    pastReaders_.push_back(ReaderCount{key, c.gen, std::uint32_t(c.consumers.size())});
    if (config_.mutation != Mutation::GenerationStartsOver) genFloor_ = std::max(genFloor_, c.gen);
    claims_.erase(it);
  }
  loose_.clear();
}

bool Core::names(const Attempt& a, Key key) {
  const auto is = [&](const auto& kg) { return kg.first == key; };
  return a.adopted.contains(key) || std::ranges::any_of(a.claims, is) || std::ranges::any_of(a.reads, is) ||
         std::ranges::any_of(a.ownReads, is);
}

std::string Core::indexFault() const {
  std::set<JobId> jobs;
  std::set<std::uint32_t> streams;
  std::set<RangeId> open;
  std::set<Serial> serials;
  std::uint64_t held = 0, idle = 0;
  for (const auto& [id, j] : jobs_)
    if (!j.finished) jobs.insert(id);
  for (std::uint32_t s = 0; s < streams_.size(); ++s) {
    if (!streams_[s].finished) streams.insert(s);
    std::uint32_t committed = 0;
    for (const Position& p : streams_[s].positions) committed += p.committed;
    if (committed != streams_[s].committed) return "the committed positions of stream " + std::to_string(s);
  }
  std::map<SetId, Set> sets;
  for (const auto& [id, s] : sets_) sets[id].of = s.of;
  for (const auto& [id, a] : attempts_)
    if (a.pinned) ++sets[streams_[a.stream].positions[a.pos].set].pins;
  for (std::uint32_t s = 0; s < streams_.size(); ++s)
    for (std::uint32_t p = 0; p < streams_[s].positions.size(); ++p) {
      const Position& pos = streams_[s].positions[p];
      if (pos.set && !pos.committed && !pos.stopped) sets[pos.set].named.insert({s, p});
    }
  for (auto& [id, s] : sets) {
    const auto it = sets_.find(id);
    if (it == sets_.end()) return "a set in use and forgotten";
    for (const RangeNeed& n : s.of->needs) {
      const auto rit = ranges_.find(n.id);
      if (rit == ranges_.end() || !std::ranges::count(rit->second.sets, id)) return "the sets of range " + std::to_string(n.id);
      const Range& r = rit->second;
      s.missing += !r.there();
      s.untrusted += r.there() && !r.trusted;
      s.failed += r.state == Range::State::Failed;
      s.absent += r.state == Range::State::Absent ? r.need.bytes : 0;
      s.settled += r.settled() ? r.need.bytes : 0;
    }
    const Set& c = it->second;
    if (s.named != c.named || s.pins != c.pins || s.missing != c.missing || s.untrusted != c.untrusted ||
        s.failed != c.failed || s.absent != c.absent || s.settled != c.settled)
      return "what set " + std::to_string(id) + " counts";
    if (s.named.empty() && !s.pins) return "set " + std::to_string(id) + " is in no use and live";
  }
  for (const auto& [id, r] : ranges_) {
    using S = Range::State;
    if (r.state != S::Absent) held += r.need.bytes + r.staging;
    if (r.settled() && r.sets.empty()) idle += r.need.bytes;
    if (r.state == S::Absent && r.sets.empty()) return "range " + std::to_string(id) + " is not there and in no live set";
    if (r.state != S::Absent && r.state != S::Loading && !(r.state == S::Published && r.trusted)) open.insert(id);
  }
  for (const auto& [s, sub] : submissions_)
    if (!sub.final) serials.insert(s);
  std::set<PositionKey> tried;
  for (const auto& [id, r] : attRecords_) tried.insert(positionKey(r.job, r.stream, r.pos));
  for (const Stream& s : streams_)
    if (s.finished && !s.making.empty()) return "what the finished stream " + std::to_string(s.index) + " of job " + std::to_string(s.job) + " was to make";
  for (const Stream& s : streams_)
    for (std::uint32_t p = 0; p < s.positions.size(); ++p) {
      if (s.positions[p].tried != tried.contains(positionKey(s.job, s.index, p)))
        return "the tried positions of stream " + std::to_string(s.index) + " of job " + std::to_string(s.job);
    }
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || a.loadWait || a.noRoomAt != roomEpoch_ || winnerHead() != roomWinner_) continue;
    const Set& s = sets_.at(streams_[a.stream].positions[a.pos].set);
    if (s.absent && !s.failed && (roomNeed(s) != a.noRoomNeed || couldHaveRoom(a, s, isWinner(a))))
      return "refusals of room that no longer hold";
  }
  if (keptPins_ && keptPins_->at == roomEpoch_ && winnerHead() == roomWinner_)
    if (const auto it = attempts_.find(keptPins_->by); it != attempts_.end() && it->second.death == Death::None) {
      const Set& s = sets_.at(streams_[it->second.stream].positions[it->second.pos].set);
      std::uint64_t walked = 0;
      if (revocableSets(it->second, s) == keptPins_->free && pinToRevoke(it->second, s, keptPins_->need, keptPins_->free, walked))
        return "pins kept that would make the winner's room";
    }
  std::uint32_t edits = 0;
  for (const auto& [id, a] : attempts_) edits += a.death == Death::None && a.cls == Class::Edit;
  if (edits != editsAlive_) return "the edits' attempts alive";
  if (jobs != openJobs_) return "the open jobs";
  if (streams != openStreams_) return "the open streams";
  if (open != openRanges_) return "the ranges not settled";
  if (held != residentHeld_ || idle != idleSettled_) return "the resident bytes held";
  if (serials != unfinished_) return "the submissions not final";
  if (priority() != orderNow()) return "the attempts in their order";
  return {};
}

std::vector<Key> Core::waitsOn(AttemptId id) const {
  std::vector<Key> out;
  if (const Attempt* a = attempt(id); a && a->death == Death::None && a->phase == Phase::WaitingClaims && !a->reresolve)
    for (const auto& [key, gen] : a->reads) out.push_back(key);
  return out;
}

std::vector<Key> Core::finishedClaims() const {
  std::vector<Key> out;
  for (const auto& [key, c] : claims_)
    if ((c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) &&
        std::ranges::find(loose_, key) == loose_.end() &&
        std::ranges::none_of(attempts_, [&](const auto& x) { return names(x.second, key); }))
      out.push_back(key);
  return out;
}

std::vector<Key> Core::unmadeClaims() const {
  std::vector<Key> out;
  for (const auto& [key, c] : claims_) {
    if (c.state > ClaimState::Submitted) continue;
    const auto it = attempts_.find(c.producer);
    if (it == attempts_.end()) continue;
    const Attempt& a = it->second;
    if (a.death != Death::None || a.phase <= Phase::Instantiating || a.rounds.empty() || a.reresolve) continue;
    if (std::ranges::none_of(a.rounds, [&](const Round& r) {
          return std::ranges::any_of(r.units, [&](const Unit& u) { return writes(u, key); });
        }))
      out.push_back(key);
  }
  return out;
}

void Core::stopJob(Job& j, Failure f, const std::string& text) {
  if (j.stopped) return;
  j.stopped = true;
  // Its positions' bind blocks end with it (cancelled, failed by name, record-too-large included).
  if (config_.mutation != Mutation::BindBlockOutlivesJob)
    for (auto it = bindPending_.begin(); it != bindPending_.end();)
      it = streams_[it->first].job == j.spec.id ? bindPending_.erase(it) : std::next(it);
  std::erase_if(bindWaiting_, [&](const auto& sp) { return streams_[sp.first].job == j.spec.id; });
  std::erase_if(others_, [&](const auto& x) { return streams_[x.first.first].job == j.spec.id; });
  j.failure = f;
  j.text = text;
  outsideLock_ = config_.mutation == Mutation::StopOutsideLock;
  Effect stop;
  stop.kind = Effect::Kind::Stop;
  stop.job = j.spec.id;
  emit(stop);
  // A commit in flight cannot be recalled: the stop's guard write above refuses its check if the check has not run, and
  // its answer decides the attempt and its position (onCommitted: Done delivers it; any other answer ends both as the
  // stop ends them, stopEnds).
  std::vector<AttemptId> ids;
  std::set<std::pair<std::uint32_t, std::uint32_t>> inFlight;  // (stream, position)
  for (const auto& [id, a] : attempts_)
    if (a.job == j.spec.id) {
      if (a.commitReq && config_.mutation != Mutation::StopKillsCommitting) inFlight.insert({a.stream, a.pos});
      else ids.push_back(id);
    }
  for (AttemptId id : ids)
    if (Attempt* a = attempt(id); a && a->phase != Phase::Committed) stopEnds(j, *a);
  for (std::uint32_t s : j.streams)
    for (std::uint32_t p = 0; p < streams_[s].positions.size(); ++p)
      if (!inFlight.count({s, p})) stopEnds(j, s, p);
  outsideLock_ = false;
}

// How a stop ends an attempt of its job (its cause and death by the job's failure), and a position not committed. An
// attempt whose cancel is pending ends Cancelled: the cancel came first (the first cause), whatever then stops its job
// (a Gate answer's own count read failing it closed included: onCommitted has cleared its commit by then).
void Core::stopEnds(const Job& j, Attempt& a) {
  const bool cancelled = a.cancelAsked || j.failure == Failure::Cancelled;
  cause(a, cancelled ? Cause::Cancelled : Cause::Stopped);
  kill(a, cancelled ? Death::Cancelled : Death::Stopped);
}
void Core::stopEnds(const Job& j, std::uint32_t stream, std::uint32_t p) {
  Position& pos = streams_[stream].positions[p];
  if (pos.committed) return;
  pos.stopped = true;
  unnameSet(stream, p);
  pos.wants.clear();
  pos.ahead.clear();
  for (const Key k : pos.makes) streams_[stream].making.erase(k);
  pos.makes.clear();
  posRecords_[positionKey(j.spec.id, streams_[stream].index, p)].end = End::Abandoned;
}

// A position whose attempts keep being refused before they record makes no progress: past the retry bound its job
// fails by name rather than starting cold attempts forever.
bool Core::refusedPast(Attempt& a) {
  Position& p = streams_[a.stream].positions[a.pos];
  if (++p.refusals <= config_.retryLimit) return false;
  failJob(a, Failure::RetryLimit, "a position was refused before recording past the retry bound");
  return true;
}

void Core::unwindCold(Attempt& a) {
  if (config_.mutation == Mutation::NoColdRoute) return;
  tally_.add(&CoreCounters::cold);
  Position& p = streams_[a.stream].positions[a.pos];
  for (const auto& [u, d] : a.demands) p.learned = std::max(p.learned, d);
  cause(a, Cause::OverflowGrowth);
  kill(a, Death::Cold);
}

// The winner's wait for `need` more bytes of the frame budget (S4): covered only by returns independent of it. Revokes
// the revocable holdings of other attempts, the lowest class and the furthest from its head first, until the need is
// covered. False when nothing independent could cover it.
bool Core::winnerCover(Attempt& w, const Need& need) {
  // Under the edit reserve a master winner's frames are on the master class's child: its wait is covered only if the
  // child can also return `need` (from master frames), besides the frame budget.
  const bool child = config_.reserveForm != ReserveForm::None && effClass(w) == Class::Master;
  const auto childHeldBy = [&](const Attempt& a) { return charged([&](AttemptId id) { return id == a.id; }, true).total(); };
  // Whether the need fits beside what those of `stays` hold. What frames use in turn goes with the last that holds it, so what
  // others leave is judged together. A lowered limit of the child's can sit below its charge.
  const auto fits = [&](const std::function<bool(AttemptId)>& stays, bool onChild) {
    Charge c = charged(stays, onChild);
    c.add(need, w.id);
    return c.total() <= (onChild ? masterLimit() : config_.frameLimit);
  };
  if (fits(everyone, false) && (!child || fits(everyone, true))) return true;  // free in the core's view: the layer's return covers it
  std::set<AttemptId> stays{w.id};
  const auto staying = [&](AttemptId id) { return stays.contains(id); };
  std::vector<std::tuple<Class, std::uint64_t, std::uint64_t, AttemptId>> victims;
  for (const auto& [id, a] : attempts_) {
    if (id == w.id) continue;
    if (!heldBy(a)) continue;
    // Submitted work completes; dead attempts release; partly submitted work returns with it.
    if (a.death != Death::None || (a.phase >= Phase::Submitted && a.phase != Phase::Final && a.phase != Phase::Eligible) ||
        !revocableAttempt(a)) continue;
    victims.emplace_back(effClass(a), ~distance(a.stream, a.pos), ~jobs_.at(a.job).order, id);
  }
  if (!fits(staying, false) || (child && !fits(staying, true))) return false;
  // Lowest class first (Master > Edit), then furthest from its head, then youngest job.
  std::sort(victims.begin(), victims.end(), [](const auto& x, const auto& y) {
    if (std::get<0>(x) != std::get<0>(y)) return std::get<0>(x) > std::get<0>(y);
    return std::make_tuple(std::get<1>(x), std::get<2>(x), std::get<3>(x)) <
           std::make_tuple(std::get<1>(y), std::get<2>(y), std::get<3>(y));
  });
  for (const auto& v : victims) stays.insert(std::get<3>(v));
  bool covered = fits(staying, false), coveredC = !child || fits(staying, true);
  for (const auto& v : victims) {
    if (covered && coveredC) break;
    Attempt* a = attempt(std::get<3>(v));
    if (covered && !childHeldBy(*a)) continue;  // only the child is short: a victim off it returns nothing there
    stays.erase(a->id);
    covered = fits(staying, false), coveredC = !child || fits(staying, true);
    if (config_.mutation == Mutation::CoverOneShort && covered && coveredC)
      break;  // the mutant: the revocation that would cover the need is not made
    if (effClass(w) == Class::Edit) tally_.add(&CoreCounters::revokedForEdit);
    lostToWinner(*a);
    cause(*a, Cause::Revoked);
    kill(*a, Death::Revoked);
  }
  return true;
}

// The winner's outstanding waits, judged again each time the pump runs (S4), not only when a wait is answered: an
// attempt that waited as a non-winner may since have become the winner, and a holder that was draining then may since
// have become revocable (a retry round whose earlier rounds are final). The edit gate (S5) holds a master's admitted
// frame unsubmitted and its staged copy uncommitted, so neither returns by its own progress; a wait counting on them
// would wait for ever. What covers a wait is unchanged, so a wait already covered revokes nothing more.
void Core::coverWinner() {
  if (config_.mutation == Mutation::CoverAtAnswerOnly) return;
  Attempt* w = attempt(winnerAttempt());
  if (!w || w->death != Death::None) return;
  // S4, holdings "Admitted frame, unsubmitted recordings" and the
  // "Derived product memory" wait. A master's recorded work behind the
  // edit gate cannot drain. Drop its recordings and release after leases;
  // never revoke submitted work or a completed output for a source pin.
  if (w->productWait && config_.mutation != Mutation::KeepPartialClaims) {
    const auto order = priority();
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
      Attempt* a = attempt(*it);
      if (a == w || a->phase >= Phase::Submitted || !revocableAttempt(*a) ||
          (config_.mutation == Mutation::RevokeResolversOnly &&
           a->phase != Phase::Instantiating && a->phase != Phase::WaitingClaims) ||
          (a->claims.empty() && a->reads.empty() && a->ownReads.empty() &&
           !(w->productObstacle == Obstacle::Device && heldBy(*a)))) continue;
      lostToWinner(*a);
      cause(*a, Cause::Revoked);
      kill(*a, Death::Revoked);
      reclaimDue_ = true;
    }
  }
  const std::vector<Unit> units = w->rounds.empty() ? std::vector<Unit>{} : w->rounds.back().units;
  for (std::uint32_t i = 0; i < units.size(); ++i) {
    const Unit& u = units[i];
    if (u.wait == Unit::Wait::Room && u.obstacle == Obstacle::Device) {
      continue;  // the frame budget's room is not what it waits for
    } else if (u.wait == Unit::Wait::Room) {
      if (!jointLimit(*w, u, false) && !winnerCover(*w, needOf(u))) goesCold(*w);
    } else if (u.wait == Unit::Wait::GrowDone) {
      if (!winnerCover(*w, needOf(u)) && config_.mutation != Mutation::WinnerWaitsOnSelf) growthRefused(*w, i);
    }
    if (w->death != Death::None) return;
  }
}

// ---- Events ------------------------------------------------------------------------------------------------------

void Core::step(const Event& e, std::vector<Effect>& out) {
  out_ = &out;
  ++processed_;
  nowNs_ = std::max(nowNs_, e.ns);
  // The re-read charge's frame, found before the handler (which may retire the request that names it), applied after
  // it against the charge as it was before the handler: a read already includes any growth granted before it was
  // taken, so a growth handler's addition is replaced by the read, never added to it (an asynchronously granted growth
  // read at its GrowAnswer and again at its GrowDone is counted once).
  const FrameId charged = e.reserved ? chargedFrame(e) : 0;
  std::uint64_t chargedBefore = 0;
  if (charged)
    if (auto it = frames_.find(charged); it != frames_.end()) chargedBefore = it->second.bytes;
  AttemptId releasedOwner = 0;  // a released frame's attempt, found before the handler forgets the frame
  if (e.kind == Event::Kind::Released)
    if (auto it = frames_.find(e.frame); it != frames_.end()) releasedOwner = it->second.att;
  // Events after which the frame pool may hold idle memory a reclaim could free, or a refusal is fresh.
  switch (e.kind) {
    case Event::Kind::Admitted:
    case Event::Kind::GrowAnswer:
    case Event::Kind::Released:
    case Event::Kind::SerialFinal:
    case Event::Kind::RecordingDone: reclaimDue_ = true; break;
    case Event::Kind::HoldReleased: reclaimDue_ |= config_.mutation != Mutation::HoldDropStale; break;
    default: break;
  }
  // A prior answer still in the inbox can retire a lease or pin, change a charge,
  // return a frame or settle a product. Invalidate conservatively, not on clock/load
  // ticks (which can be unbounded) or the probe's own answer.
  // The kept refusal's own onDone merely closes that recording: the frame,
  // pin set and ticket all stay put (an actual retirement is counted below).
  if (e.kind != Event::Kind::Reclaimed && e.kind != Event::Kind::Tick && e.kind != Event::Kind::LoadSampled &&
      !(e.kind == Event::Kind::RecordingDone && e.att == winnerAttempt() && deviceWait()) &&
      !(e.kind == Event::Kind::HoldReleased && config_.mutation == Mutation::HoldDropStale))
    ++returnsEpoch_;
  if (config_.log) {
    LogLine l{processed_, e.ns, e.kind, e.job, e.stream, e.pos, e.att, e.req};
    if (const Attempt* a = attempt(e.att)) {
      l.job = a->job;
      l.stream = a->stream;
      l.pos = a->pos;
    }
    log_.push_back(l);
  }
  switch (e.kind) {
    case Event::Kind::AddJob: onAddJob(e); break;
    case Event::Kind::Cancel: onCancel(e); break;
    case Event::Kind::Described: onDescribed(e); break;
    case Event::Kind::Instantiated: onInstantiated(e); break;
    case Event::Kind::Admitted: onAdmitted(e); break;
    case Event::Kind::Room: onRoom(e); break;
    case Event::Kind::GrowAnswer: onGrowAnswer(e); break;
    case Event::Kind::GrowDone: onGrowDone(e); break;
    case Event::Kind::Prepared: onPrepared(e); break;
    case Event::Kind::Recorded: onRecorded(e); break;
    case Event::Kind::Submitted: onSubmitted(e); break;
    case Event::Kind::SegmentDone: onSegmentDone(e); break;
    case Event::Kind::RecordingDone: onRecordingDone(e); break;
    case Event::Kind::SerialFinal: onSerialFinal(e); break;
    case Event::Kind::CountRead: onCountRead(e); break;
    case Event::Kind::TrustCount: onTrustCount(e); break;
    case Event::Kind::Committed: onCommitted(e); break;
    case Event::Kind::Delivered: onDelivered(e); break;
    case Event::Kind::SurfaceReleased: onSurfaceReleased(e); break;
    case Event::Kind::DrainAnswer: onDrainAnswer(e); break;
    case Event::Kind::Finished: onFinished(e); break;
    case Event::Kind::Released: onReleased(e); break;
    case Event::Kind::Loaded: onLoaded(e); break;
    case Event::Kind::CopyQueued: onCopyQueued(e); break;
    case Event::Kind::Flushed: onFlushed(e); break;
    case Event::Kind::Revoke: onRevoke(e); break;
    case Event::Kind::CancelAttempt: onCancelAttempt(e); break;
    case Event::Kind::Reclaimed: onReclaimed(e); break;
    case Event::Kind::LoadSampled: onLoad(e); break;
    case Event::Kind::Tick: break;  // the pump's reserve step reads the new time
    case Event::Kind::Fail: onFail(e); break;
    case Event::Kind::HoldReleased: onHoldReleased(e); break;
    case Event::Kind::LetGoIdle: letGoIdle(); break;
    case Event::Kind::Extend: onExtend(e); break;
  }
  // A frame-less effect can finish a return too. Recheck a parked Device judgement on its answer.
  if ((!bindPending_.empty() || ticketWaiters_) && e.kind != Event::Kind::Reclaimed && e.kind != Event::Kind::Tick &&
      e.kind != Event::Kind::LoadSampled &&
      !(e.kind == Event::Kind::HoldReleased && config_.mutation == Mutation::HoldDropStale) && deviceWait())
    reclaimDue_ = true;
  if (charged && config_.mutation != Mutation::ForecastCharges)
    if (auto it = frames_.find(charged); it != frames_.end()) it->second.bytes = std::max(chargedBefore, e.reserved);
  for (const auto& [st, ps] : bindPending_)
    if (jobs_.at(streams_[st].job).spec.cls == Class::Edit) tally_.job(streams_[st].job, &JobCounts::bindBlockEvents);
  if (!bindWaiting_.empty()) {
    // Events after which memory another attempt held may be back (each names the attempt whose memory it is, when it
    // has one: a bind wait does not end on its own attempt's returns).
    switch (e.kind) {
      case Event::Kind::Released: bindWake(releasedOwner); break;
      case Event::Kind::HoldReleased: bindWake(e.att); break;
      case Event::Kind::SerialFinal: bindWake(0); break;
      case Event::Kind::Reclaimed: if (e.flag) bindWake(0, true); break;
      default: break;
    }
  }
  pump();
  collect();
  out_ = nullptr;
}

void Core::onAddJob(const Event& e) {
  Job j;
  j.spec = e.spec;
  j.order = ++jobOrder_;
  for (std::uint32_t s = 0; s < e.spec.streams.size(); ++s) {
    Stream st;
    st.job = e.spec.id;
    st.index = s;
    st.positions.resize(e.spec.streams[s].positions);
    st.ring = e.spec.streams[s].ring;
    st.open = e.spec.streams[s].open;
    st.starts = e.spec.streams[s].starts;
    const std::uint32_t first = std::uint32_t(streams_.size()) - s;  // the job's, among all
    if (e.spec.streams[s].makesFor) st.makesFor = first + *e.spec.streams[s].makesFor;
    for (std::uint32_t m = 0; m < e.spec.streams.size(); ++m)
      if (e.spec.streams[m].makesFor == s) st.madeBy = first + m;
    st.surfaces.assign(st.ring, Stream::Surf::Free);
    st.surfaceOwner.assign(st.ring, 0);
    j.streams.push_back(std::uint32_t(streams_.size()));
    openStreams_.insert(std::uint32_t(streams_.size()));
    streams_.push_back(std::move(st));
  }
  jobs_[e.spec.id] = std::move(j);
  openJobs_.insert(e.spec.id);
}

// The engine's own failure by name (S2's hold, S7's sinks). A hold refused for good on an attempt already dead (being
// discarded or stopped) needs nothing: that attempt would never commit.
void Core::onFail(const Event& e) {
  if (e.att) {
    Attempt* a = attempt(e.att);
    if (!a || a->death != Death::None) return;
    if (streams_[a->stream].makesFor) return failJob(*a, Failure(e.value), e.text);
  }
  auto it = jobs_.find(e.job);
  if (it == jobs_.end()) return;
  if (e.flag && e.stream < streams_.size()) failAt(it->second, streams_[e.stream].index, e.pos, Failure(e.value), e.text);
  else failJob(it->second, Failure(e.value), e.text);
}

void Core::onCancel(const Event& e) {
  auto it = jobs_.find(e.job);
  if (it != jobs_.end()) stopJob(it->second, Failure::Cancelled, "cancelled");
}

// More of an open stream. The job may have ended meanwhile, or be ending: then nobody draws them.
void Core::onExtend(const Event& e) {
  const auto it = jobs_.find(e.job);
  if (it == jobs_.end() || it->second.stopped || e.stream >= it->second.streams.size()) return;
  Stream& st = streams_[it->second.streams[e.stream]];
  if (!st.open) return;
  if (e.value > st.positions.size()) {
    if (config_.mutation != Mutation::ExtendDropsStarts) st.starts.insert(st.starts.end(), e.starts.begin(), e.starts.end());
    st.positions.resize(e.value);
    orderStands_ = false;
  }
  st.open = !e.flag;
}

void Core::onDescribed(const Event& e) {
  if (e.stream >= streams_.size()) return;
  Position& p = streams_[e.stream].positions[e.pos];
  p.describing = false;
  p.described = true;
  p.shape = e.shape;
  p.pictures = std::max(e.pictures, 1u);
  if (!p.committed && !p.stopped) {
    p.wants = e.wants;
    std::ranges::sort(p.wants);
    if (streams_[e.stream].madeBy) p.ahead = e.ahead;
  }
  roomChanged();
  posRecords_[positionKey(streams_[e.stream].job, streams_[e.stream].index, e.pos)].stages.push_back(
      StageNote{StageNote::Stage::Describe, 0, 0, true, {}});
  if (!e.set || p.committed || p.stopped) return makeAhead(e.stream);
  // Room for all of it at once, and for the staging of one copy beside it, is what it can never do without.
  std::uint64_t bytes = 0, staging = 0;
  if (sets_.contains(e.set->id)) return nameSet(e.stream, e.pos, e.set), makeAhead(e.stream);  // asked when it came
  for (const RangeNeed& n : e.set->needs) {
    bytes += n.bytes;
    if (n.staged) staging = std::max(staging, n.bytes);
  }
  if (bytes + staging > config_.residentLimit) {
    failAt(jobs_.at(streams_[e.stream].job), streams_[e.stream].index, e.pos, Failure::Impossible,
            "position " + std::to_string(e.pos) + (e.text.empty() ? "" : " (" + e.text + ")") + " needs " +
                std::to_string(bytes) + " resident bytes in " + std::to_string(e.set->needs.size()) + " ranges" +
                (staging ? " and " + std::to_string(staging) + " to stage them" : "") + ", over the resident limit of " +
                std::to_string(config_.residentLimit) + (e.set->what.empty() ? "" : "; the largest: " + e.set->what));
    return;
  }
  nameSet(e.stream, e.pos, e.set);
  makeAhead(e.stream);
}

// A takeover can precede the worker answer, race its Room, or come
// after the answer while it is parked. The invalidated walk must not
// wait for a return: the unmade claim itself may have nothing to drop.
void Core::restartSuperseded(Attempt& a, Effect::Kind kind, Req obsolete, Obstacle refused) {
  if (ticketWaiters_) reclaimDue_ = true;
  if (obsolete) {
    if (config_.mutation == Mutation::EraseBeforeDetach) pending_.erase(obsolete);
    else pending_.at(obsolete).att = 0;  // drain separately from this attempt
  }
  a.productWait = {};
  a.productObstacle = Obstacle::None;
  a.productRequest = 0;
  // The winner may have queued its own refusal already. Do not
  // re-take the returned products ahead of that pending walk.
  if (const Attempt* head = attempt(winnerAttempt());
      head && head != &a && head->phase == Phase::Instantiating) {
    passLead();
    if (lead_.productTurn != head->id) lead_.productTurnDevice = bool(deviceWait());
    lead_.productTurn = head->id;
  }
  if (kind == Effect::Kind::Retry) {
    cause(a, Cause::LostSource);
    tally_.add(&CoreCounters::cold);
    kill(a, Death::Cold);  // a fresh round cannot inherit the carry
  } else {
    a.reresolve = false;
    if (config_.mutation != Mutation::KeepClaimWaiter) stopWaiting(a);
    letNames(a);
    if (config_.mutation != Mutation::KeepSupersededReads) a.reads.clear();
    a.ownReads.clear();
    if (config_.mutation == Mutation::AbandonAdoptions) a.adopted.clear();
    dropClaimsKeepingAdopted(a);
    a.phase = Phase::Candidate;
    a.askAgain = refused;
  }
}

void Core::onInstantiated(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Effect::Kind kind = pit->second.kind;
  pending_.erase(pit);
  if (e.answer == Answer::Wait) {
    // A derived product it needs was answered Wait (gpu.h, Product::refused): the layer keeps the ticket's waiter, and
    // its Room instantiates again (onRoom), the product's retry presenting its lineage (the engine's).
    Pending w;
    w.att = e.att;
    w.kind = kind;
    w.onDevice = e.obstacle == Obstacle::Device;
    w.roomWait = true;
    pending_[e.req] = w;
    ++ticketWaiters_;
    reclaimDue_ = true;
  }
  Attempt* a = attempt(e.att);
  if (!a) return;
  if (a->leases) --a->leases;
  if (a->req == e.req && config_.mutation != Mutation::LeftOutStays) leaveOut(a->id, e.leftOut);
  const bool superseded = a->req != e.req || a->reresolve;
  if (a->req == e.req) a->req = Req{};
  if (lead_.productTurn == a->id && e.answer != Answer::Wait) lead_.productTurn = 0;
  // S3: the subset visited by a resolution changes at a takeover. A
  // previous walk may have followed a producer edge that is now a hit.
  // Its registered ticket still drains but cannot answer another walk.
  if (a->death == Death::None && superseded && config_.mutation != Mutation::SupersededVerdict) {
    restartSuperseded(*a, kind, e.answer == Answer::Wait ? e.req : Req{},
                      e.answer == Answer::Wait ? e.obstacle : Obstacle::None);
    return;
  }
  const bool spared = e.flag && config_.mutation != Mutation::SpareEndsJob;
  if (e.answer == Answer::Wait && a->death == Death::None) {
    // M2 “An instance’s finality”: only the direct derived root is a hard
    // limit. A temporary reduction, if introduced, must wait as WhileLive does.
    if (e.obstacle == Obstacle::Root && e.value &&
        (e.productHeld > e.productLimit || e.value > e.productLimit - e.productHeld ||
         (config_.mutation == Mutation::EqualProductFinal && e.value == e.productLimit - e.productHeld))) {
      if (spared && askOnceMore(*a)) return;
      const std::string why = "the loop judged the instance final: a product of " + std::to_string(e.value) +
          " bytes beside " + std::to_string(e.productHeld) + " required product bytes for position " +
          std::to_string(a->pos) + " of job " + std::to_string(a->job) + " exceeds the derived root limit of " +
          std::to_string(e.productLimit) + " bytes";
      note(*a, StageNote::Stage::Instantiate, 0, false, why);
      cause(*a, Cause::RecordTooLarge);
      failJob(*a, Failure::Impossible, why);
      return;
    }
    note(*a, StageNote::Stage::Instantiate, 0, false, "a derived product waits for room");
    a->productWait = e.req;
    a->productObstacle = e.obstacle;
    a->productRequest = e.value;
    adopt(*a);  // the instance never stood: what it was to produce is still Publish on re-entry
    return;
  }
  if (a->death != Death::None) {
    abandonClaims(*a);  // claims its resolve made while it was being revoked
    maybeGone(*a);
    return;
  }
  if (!e.text.empty()) {
    if (spared && askOnceMore(*a)) return;
    note(*a, StageNote::Stage::Instantiate, 0, false, e.text);
    failJob(*a, Failure::Instantiation, e.text);
    return;
  }
  note(*a, StageNote::Stage::Instantiate, 0, true);
  if (e.units.empty() && streams_[a->stream].makesFor) {  // made ahead: another has made all of it since, or its walk did without
    if (a->rounds.empty()) {
      a->adopted.clear();
      abandonClaims(*a);
      made(*a);
    } else {
      cause(*a, Cause::LostSource);
      tally_.add(&CoreCounters::cold);
      kill(*a, Death::Cold);
    }
    return;
  }
  // What it is not making after its walk is left to who wants it: what the walk did without, and what another makes, who may
  // yet give it up. Nobody is to wait for this one to make it.
  if (Stream& m = streams_[a->stream]; m.makesFor)
    std::erase_if(m.positions[a->pos].makes, [&](Key k) {
      const auto c = claims_.find(k);
      return (c == claims_.end() || c->second.producer != a->id) && m.making.erase(k);
    });
  Round r;
  for (const UnitSpec& s : e.units) {
    Unit u;
    u.spec = s;
    if (s.continues >= 0 && !a->rounds.empty() && std::size_t(s.continues) < a->rounds.back().units.size()) {
      const Unit& prev = a->rounds.back().units[s.continues];
      u.frame = prev.frame;
      u.admitted = prev.frame != 0;
      u.grownOk = s.bytes == 0;
    } else {
      u.grownOk = true;
    }
    r.units.push_back(u);
  }
  // Frames of the previous round's units that no unit of this round continues are done.
  if (!a->rounds.empty()) {
    for (std::uint32_t i = 0; i < a->rounds.back().units.size(); ++i) {
      bool continued = false;
      for (const UnitSpec& s : e.units) continued |= s.continues == std::int32_t(i);
      const FrameId f = a->rounds.back().units[i].frame;
      if (!continued && f) {
        auto fit = frames_.find(f);
        if (fit != frames_.end() && !fit->second.releasing) {
          fit->second.releasing = true;
          Effect rel;
          rel.kind = Effect::Kind::Release;
          rel.att = a->id;
          rel.frame = f;
          emit(rel);
        }
      }
    }
  }
  const bool isRetry = !a->rounds.empty();
  auto& pos = streams_[a->stream].positions[a->pos];
  if (pos.exactReplay || a->exact)  // the attempt keeps it, whatever its position has got over since
    for (const Unit& u : r.units) pos.noLoanUnits.insert(unitRole(u));
  {
    Need forecast;
    for (const Unit& u : r.units) forecast += needOf(u);
    streams_[a->stream].lastRound = forecast;
    if (e.enough) streams_[a->stream].enough[pos.shape] = e.enough;
  }
  r.reads = std::uint32_t(a->reads.size());
  a->rounds.push_back(std::move(r));
  if (isRetry) {
    // A retry whose re-resolution now reads another attempt's generation that is not yet readable has no carry to wait
    // with (only the winner waits while holding, and never on a claim): it goes cold, and the cold attempt waits for the
    // claim holding nothing.
    for (const auto& [key, gen] : a->reads) {
      if (!readable(claims_.at(key), gen)) {
        cause(*a, Cause::LostSource);
        tally_.add(&CoreCounters::cold);
        kill(*a, Death::Cold);  // may erase the attempt: nothing reads it after
        return;
      }
    }
  }
  // A cold whole frame its budget could not hold even with every independent return taken fails by name.
  Charge alone({});
  for (const Unit& u : a->rounds.back().units)
    if (u.spec.continues < 0) alone.add(needOf(u), a->id);
  const std::uint64_t total = alone.total();
  // Also where all it reads has come to be trusted since it was walked: that is what it is to walk again for.
  a->walksAgain = e.over && a->rounds.size() == 1 && config_.mutation != Mutation::JudgedBeforeTrust;
  if (config_.frameLimit && total > config_.frameLimit && a->rounds.size() == 1 && !a->walksAgain) {
    failJob(*a, Failure::Impossible,
            "a frame needs " + std::to_string((total >> 20) + 1) + " MB of the card, more than the " + std::to_string(config_.frameLimit >> 20) +
                " MB that frames could ever hold: fewer steps of the shutter, a smaller picture or shapes of fewer points need less");
    return;
  }
  // Its adoptions are ordinary claims now; one the instance does not publish (its graph reads it instead) is given up:
  // abandoned, its readers woken.
  for (Key key : a->adopted) {
    bool published = false;
    for (const Unit& u : a->rounds.back().units) published |= writes(u, key);
    if (published || config_.mutation == Mutation::GivenForgotten) continue;
    Claim& c = claims_.at(key);
    if (c.producer == a->id && c.state != ClaimState::Abandoned && c.state != ClaimState::Failed &&
        c.state != ClaimState::Trusted) {
      pass(key, c, ClaimState::Abandoned);
      tally_.add(&CoreCounters::abandoned);
      wakeWaiters(c);
    }
    std::erase_if(a->claims, [&](const auto& kg) { return kg.first == key; });
    loose_.push_back(key);
  }
  a->adopted.clear();
  a->phase = a->reads.empty() ? Phase::Admitting : Phase::WaitingClaims;
}

void Core::onAdmitted(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  tally_.coverAnswered(e.req);
  const bool early = earlyRoom_.erase(e.req) > 0;
  Attempt* a = attempt(pd.att);
  if (e.outgrown) {
    // Nothing was asked for: its walk starts over (advance), and what it published is claimed anew at the new sizes.
    if (!a || pd.round >= a->rounds.size()) return;
    a->rounds[pd.round].units[pd.unit].wait = Unit::Wait::None;
    if (a->death != Death::None) {
      maybeGone(*a);
      return;
    }
    tally_.add(&CoreCounters::resizes);
    a->resized = a->reresolve = true;
    return;
  }
  if (a && pd.round < a->rounds.size())
    if (Unit& u = a->rounds[pd.round].units[pd.unit]; std::exchange(u.deviceAsk, false) && lead_.deviceTurn == a->id)
      lead_.deviceTurn = 0;  // the retry of an admission the device had refused is answered
  if (e.answer == Answer::Granted) {
    FrameRec& fr = frames_[e.frame];
    fr = FrameRec{};
    fr.att = pd.att;
    fr.bytes = e.value - e.shares[0].bytes - e.shares[1].bytes;
    if (config_.mutation != Mutation::SharesUncounted) fr.shares = e.shares;
    for (int k = 0; k < 2; ++k)
      if (Share& s = fr.shares[k]; s.chunk) {
        if (config_.mutation == Mutation::SharesCountedEach) s.chunk = ~e.frame;
        if (s.stands) stands_[k] = s.chunk;
      }
    if (a && pd.round < a->rounds.size() && pd.unit < a->rounds[pd.round].units.size()) {
      fr.child = a->rounds[pd.round].units[pd.unit].onChild;
      fr.noLoan = a->rounds[pd.round].units[pd.unit].noLoanAsked;
    }
    if (!a || a->death != Death::None || pd.round + 1 != a->rounds.size()) {
      // Admitted for an attempt that died meanwhile: give it back.
      frames_[e.frame].releasing = true;
      Effect rel;
      rel.kind = Effect::Kind::Release;
      rel.att = pd.att;
      rel.frame = e.frame;
      emit(rel);
      if (a) {
        if (pd.round < a->rounds.size()) a->rounds[pd.round].units[pd.unit].wait = Unit::Wait::None;
        maybeGone(*a);
      }
      return;
    }
    Unit& u = a->rounds[pd.round].units[pd.unit];
    u.wait = Unit::Wait::None;
    u.admitted = true;
    a->resized = false;
    u.frame = e.frame;
    u.postponed = {};
    streams_[a->stream].positions[a->pos].lostToWinner = false;  // readmitted: the cover rule's wait is over
    eachPublished(*a, u, [](Key, Claim& c) {
      if (c.state == ClaimState::Claimed) c.state = ClaimState::Admitted;
    });
    return;
  }
  // A "wait" leaves a room waiter with the layer whether or not its attempt still lives: it is kept (and a reclaim asked
  // for it) until it runs, since the engine is quiescent only once every callback it registered has run.
  const auto keepWaiter = [&] {
    if (e.answer != Answer::Wait || early) return;
    Pending& w = pending_[e.req] = pd;
    w.kind = Effect::Kind::Admit;
    w.roomWait = true;
    if (e.obstacle != Obstacle::Device || config_.mutation == Mutation::DeviceAdmitAsRoom) return;
    w.onDevice = true;  // nothing may ever call it: detached once its attempt is dead
    tally_.add(&CoreCounters::deviceAdmitWaits);
    ++ticketWaiters_;
    reclaimDue_ = true;
  };
  if (!a || pd.round >= a->rounds.size()) {
    keepWaiter();
    return;
  }
  Unit& u = a->rounds[pd.round].units[pd.unit];
  if (a->death != Death::None) {
    if (!u.roomSeen) keepWaiter();
    u.roomSeen = false;
    u.wait = Unit::Wait::None;
    maybeGone(*a);
    return;
  }
  if (e.answer == Answer::Never) {
    u.wait = Unit::Wait::None;
    if (askOnceMore(*a)) return;
    failJob(*a, Failure::Impossible, e.text.empty() ? "an admission the budget could never hold" : e.text);
    return;
  }
  // Wait.
  tally_.staleOutcome(a->id, 2);
  a->resized = false;  // it asks again in another turn
  u.req = e.req;
  if (early || u.roomSeen) {
    u.roomSeen = false;
    u.wait = Unit::Wait::None;  // its waiter already ran: ask again
    return;
  }
  u.wait = Unit::Wait::Room;
  u.obstacle = config_.mutation == Mutation::DeviceAdmitAsRoom ? Obstacle::Root : e.obstacle;
  u.requestBytes = e.value;
  keepWaiter();
  if (isWinner(*a) && u.obstacle == Obstacle::Device) {
    // Room under the frame budget would not help it: judged as a placement the device refused (judgeDevice). As there,
    // a pending free buys one retry, and a retry refused again revokes what holds the device.
    if (u.postponed && u.postponed != e.req && config_.mutation != Mutation::PostponeEveryFree) {
      u.postponed = {};
      poolFallback();
      if (a->death == Death::None) revokeDeviceHolders(*a);
    }
  } else if (isWinner(*a)) {
    if (!jointLimit(*a, u, false) && !winnerCover(*a, needOf(u))) {
      // Nothing independent can cover it: unwind its own partial set and go cold, unless it holds nothing (then the
      // layer's own return covers it, or the layer answers never).
      goesCold(*a);
    }
  }
  // A "wait" at the frame pool's bound, with only idle chunks of other sizes, is answered by the reclaim step: never
  // asserted on (the plan's entry item). Without the layer's reclaim thread, the core asks for it.
  maybeReclaim();
}

// Nothing of the device is in flight: no submission not yet final, none being made, no flush out.
bool Core::inFlight() const {
  if (flushOut_) return true;
  if (!unfinished_.empty()) return true;
  for (const auto& [id, a] : attempts_)
    for (const Round& r : a.rounds)
      for (const Unit& u : r.units)
        if (u.submitting) return true;
  return false;
}

// Device::reclaim(), which an owner whose device has no reclaim thread calls when an admission says "wait" and none of
// its frames is in flight (gpu.h, Budget "Release"). While a frame is in flight its completion returns memory and
// wakes the waiter, whose retry then asks again.
void Core::maybeReclaim() {
  if (reclaimOut_ || !reclaimDue_ || config_.mutation == Mutation::NoReclaim) return;
  // With a reclaim thread the layer frees idle memory itself. A placement still needs the loop's own
  // reclaim evidence: fallback for the winner and a genuine return for a parked non-winner.
  // No layer thread can evict store-only products. A Device ticket can
  // originate at creation as well as placement, before any frame exists.
  if (config_.reclaimThread && !ticketWaiters_ && !winnerRoomWait() && bindWaiting_.empty()) return;
  if (inFlight()) return;
  reclaimOut_ = true;
  reclaimDue_ = false;  // asked again only after something could have made idle memory (or a fresh refusal)
  tally_.add(&CoreCounters::reclaims);
  Effect r;
  r.kind = Effect::Kind::Reclaim;
  r.productPressure = ticketWaiters_ && config_.mutation != Mutation::PlacementEvictionOnly;
  // A published resident may never be retired (M2). Detach the owner's
  // interest only after death or supersession; the layer can still call.
  if (ticketWaiters_ && config_.mutation != Mutation::NoProductDetach)
    for (const auto& [req, wait] : pending_)
      if (wait.onDevice && (attemptDead(wait.att) || config_.mutation == Mutation::DetachLiveProduct))
        r.detach.push_back(req);
  r.req = next();
  Pending p;
  p.kind = Effect::Kind::Reclaim;
  if (const Req ticket = deviceWait()) {
    p.probe = ticket;
    p.returnsEpoch = returnsEpoch_;
    if (config_.mutation != Mutation::SkipTicketRecheck) r.probe = ticket;
    r.flag = true;
  } else if (const Attempt* w = attempt(winnerAttempt());
             w && w->death == Death::None && !w->rounds.empty() && config_.mutation != Mutation::SkipTicketRecheck) {
    for (const Unit& u : w->rounds.back().units)
      if (u.wait == Unit::Wait::Room || u.wait == Unit::Wait::Placement) {
        r.probe = u.req;
        break;
      }
  }
  pending_[r.req] = p;
  emit(r);
}

void Core::onReclaimed(const Event& e) {
  auto it = pending_.find(e.req);
  if (it == pending_.end()) return;
  const Req probe = it->second.probe;
  const auto sampled = it->second.returnsEpoch;
  pending_.erase(it);
  reclaimOut_ = false;
  for (Req q : e.detached)
    if (auto w = pending_.find(q); w != pending_.end()) {
      pending_.erase(w);
      --ticketWaiters_;
    }
  // Something freed is not this waiter's retry getting further: asked again (while a wait remains) until a reclaim
  // frees nothing, which then reaches the pool fallback.
  if (e.flag) reclaimDue_ = true;
  // Only a self-unwind waits specifically for a reclaim following its own frames' return.
  for (auto it = bindWaiting_.begin(); it != bindWaiting_.end();) {
    Position& p = streams_[it->first].positions[it->second];
    bool back = p.unwindWait;
    for (const auto& [id, f] : frames_) back &= f.att != p.bindWait;
    back &= !holds_.count(p.bindWait);
    if (!back) {  // its frames are not all back yet: the reclaim it waits for comes after them
      ++it;
      continue;
    }
    p.bindWait = 0;
    p.unwindWait = false;
    tally_.add(&CoreCounters::bindWakes);
    it = bindWaiting_.erase(it);
  }
  if (!e.flag) {
    if (probe && e.room) {
      if (deviceWait() != probe) return;  // an earlier refusal's sample cannot speak for this one
      // S4: a pending free buys one more retry, not an unlimited stream of postponements. Several
      // reclaims can answer for this same ticket. Makers count at finality, never as a reason not to revoke.
      if (e.room->makersInFlight && config_.mutation == Mutation::PostponeOnMaker) return;
      if (e.room->pendingFrees && config_.mutation != Mutation::RevokeDespiteFree &&
          config_.mutation != Mutation::PendingIsPermanent) {
        if (attempt(winnerAttempt())->productWait == probe || deviceLoad()) return;
        for (Unit& unit : attempt(winnerAttempt())->rounds.back().units)
          if (unit.req == probe) {
            if (!unit.postponed) unit.postponed = probe;
            if (unit.postponed == probe || config_.mutation == Mutation::PostponeEveryFree) return;
          }
      }
    }
    poolFallback(e.returning);
    if (probe && e.room) {
      if (sampled != returnsEpoch_ && config_.mutation != Mutation::SkipReturnsEpoch &&
          !(e.room->pinnedProducts && config_.mutation == Mutation::StaleProductSample)) {
        // The ticket still waits, but more may now be evictable. Repeat eviction,
        // reclaim and ticket revalidation before treating the holdings as permanent.
        reclaimDue_ = true;
        return;
      }
      judgeDevice(probe, *e.room);
    }
  }
  // What it freed wakes the waiters (their room events). A wait still unanswered after a reclaim that freed nothing,
  // with nothing in flight, is one the layer answers as it can: the waiter's retry asks again.
}

Req Core::deviceWait() const {
  if (ticketWaiters_) {
    const Attempt* w = attempt(winnerAttempt());
    if (w && w->death == Death::None && !w->reresolve && w->productObstacle == Obstacle::Device)
      return w->productWait;
  }
  if (const Unit* u = deviceUnit()) return u->req;
  if (const Attempt* a = deviceLoad()) return a->loadWait;
  return {};
}

const Core::Attempt* Core::deviceLoad() const {
  const Attempt* w = ticketWaiters_ ? attempt(winnerAttempt()) : nullptr;
  return w && w->death == Death::None && w->loadWait && w->loadObstacle == Obstacle::Device ? w : nullptr;
}

const Core::Unit* Core::deviceUnit() const {
  if (bindPending_.empty() && !ticketWaiters_) return nullptr;
  const Attempt* w = attempt(winnerAttempt());
  if (!w || w->death != Death::None || w->rounds.empty()) return nullptr;
  for (const Unit& u : w->rounds.back().units)
    if (u.obstacle == Obstacle::Device && (u.wait == Unit::Wait::Placement || u.wait == Unit::Wait::Room)) return &u;
  return nullptr;
}

// Device pressure crosses roots. A parked, unsubmitted attempt may hold its set of ranges, or an instance
// pinning an otherwise evictable product, with no frame charged at all.
bool Core::revokeDeviceHolders(Attempt& w) {
  bool revoked = false;
  const SetId mine = streams_[w.stream].positions[w.pos].set;
  auto order = priority();
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    Attempt* a = attempt(*it);
    if (!a || a == &w || !revocableAttempt(*a)) continue;
    bool holds = holds_.count(a->id) != 0;
    holds |= needsInstance(a->id) && (!a->claims.empty() || !a->reads.empty() || !a->ownReads.empty());
    holds |= a->pinned && streams_[a->stream].positions[a->pos].set != mine;
    // An edit's gate can keep a frame from its submission for as long as the edit waits for its load.
    holds |= deviceLoad() && heldBy(*a) > 0 && config_.mutation != Mutation::LoadBesideFrames;
    if (!holds) continue;
    lostToWinner(*a);
    cause(*a, Cause::Revoked);
    kill(*a, Death::Revoked);
    revoked = true;
  }
  return revoked;
}

// M2, "An instance's finality" in the frame-loop plan: the owner judges the whole
// requirement. This is a verdict about a still-waiting ticket, never a layer Never.
void Core::instanceFinal(Attempt& w, const Unit& u, const std::string& detail, Failure how) {
  const std::string why = "the loop judged the instance final: " + detail;
  if (w.lastAsk)
    note(w, u.wait == Unit::Wait::Room ? StageNote::Stage::Admit : StageNote::Stage::Record,
         pending_.at(u.req).unit, false, why);
  placementFinal(w, why, how);
}

// What `w` asks for fits a device that nobody else uses. The others may give theirs back, which no event tells: it lets go of
// all it holds and is asked again after a while. False: that was so for as long as it waits, or it is made ahead of a frame,
// which makes it then and does the waiting.
bool Core::waitsForOthers(Attempt& w, std::uint64_t refused, const DeviceRoom& room) {
  if (streams_[w.stream].makesFor) return false;
  OthersWait& o = others_[{w.stream, w.pos}];
  // They gave it back between the refusal and this sample: asked again at once, and one more refusal then is the device's own.
  if (std::exchange(o.gone, !room.others) && o.gone) return false;
  if (!o.asks++) o.since = nowNs_;
  o.refused = refused, o.room = room;
  if (!o.gone && nowNs_ - o.since >= config_.othersForNs && config_.mutation != Mutation::OthersForEver) return false;
  o.next = o.gone ? nowNs_ : nowNs_ + config_.othersGapNs;
  tally_.add(&CoreCounters::othersWaits);
  cause(w, Cause::BindRefused);
  selfUnwind(w);
  if (o.gone) return true;
  // Its turn passes to whoever has room, so nothing keeps that from them: neither its stream's places among the refused, nor
  // what the stream would make behind it, or ahead of what is behind it, which it would have to take back at each ask.
  streams_[w.stream].positions[w.pos].refused = 0;
  if (config_.mutation != Mutation::SleepsInFront)
    std::erase_if(bindPending_, [&](const auto& at) { return turnOf(at.first, at.second).stream == w.stream; });
  std::vector<AttemptId> behind;
  for (const auto& [id, a] : attempts_)
    if (turnOf(a.stream, a.pos).stream == w.stream && id != w.id && a.death == Death::None && revocableAttempt(a)) behind.push_back(id);
  for (const AttemptId id : behind)
    if (Attempt* a = attempt(id); a && a->death == Death::None) cause(*a, Cause::Revoked), kill(*a, Death::Revoked);
  return true;
}

bool Core::sleeps(std::uint32_t stream) const {
  const std::uint32_t frames = streams_[stream].makesFor.value_or(stream);
  const auto o = others_.find({frames, streams_[frames].head});
  if (o == others_.end() || config_.mutation == Mutation::SleepsInFront) return false;
  if (o->second.next > nowNs_) return true;
  // Its time has come. One at a time: not before the one that has the turn is through, or lets go to wait like it.
  return config_.conservative && std::ranges::any_of(attempts_, [&](const auto& x) {
    const Attempt& a = x.second;
    return turnOf(a.stream, a.pos).stream != frames && a.death == Death::None && a.phase != Phase::Committed &&
           effClass(a) <= jobs_.at(streams_[stream].job).spec.cls;
  });
}

std::optional<Core::OthersWait> Core::othersWait(JobId job) const {
  const auto it = std::ranges::find_if(others_, [&](const auto& x) { return streams_[x.first.first].job == job; });
  return it == others_.end() ? std::nullopt : std::optional(it->second);
}

std::uint64_t Core::dueNs() const {
  std::uint64_t due = 0;
  for (const auto& [at, o] : others_)
    if (o.next > nowNs_ && (!due || o.next < due)) due = o.next;
  return due;
}

void Core::judgeDevice(Req probe, const DeviceRoom& room) {
  if (deviceWait() != probe || inFlight()) return;
  Attempt& w = *attempt(winnerAttempt());
  const bool creation = w.productWait == probe;
  const Unit* u = creation ? nullptr : deviceUnit();
  const bool load = !creation && !u && deviceLoad() == &w;
  const bool admission = u && u->wait == Unit::Wait::Room;
  const bool placement = u && !admission;  // the one of the four with a frame of its own
  if (!creation && !u && !load) return;
  if (placement && !frames_.contains(u->frame)) return;
  // A range nobody holds goes before anybody is revoked, and before any verdict.
  const std::uint64_t refused = creation ? w.productRequest : load ? w.loadRequest : u->requestBytes;
  const SetId mine = streams_[w.stream].positions[w.pos].set;
  const auto live = sets_.find(mine);
  if (config_.mutation != Mutation::JudgeBeforeEvicting &&
      evict(w.id, refused, live == sets_.end() ? nullptr : &live->second, {}, true)) {
    reclaimDue_ = true;
    return;
  }
  // For a load the frames others hold are revoked with the rest, unless one is on its way back already.
  if (load && !holdReturning() && std::ranges::none_of(frames_, [](const auto& f) { return f.second.releasing; }) &&
      revokeDeviceHolders(w)) {
    reclaimDue_ = true;
    return;
  }
  // S3 records the entire round before submitting any unit. Its sibling frames cannot
  // return independently. A frame outside this set (even one draining) still can.
  for (const auto& [id, f] : frames_)
    if ((f.att != w.id || f.releasing) && config_.mutation != Mutation::JudgeBesideReturns) return;
  if (holdReturning()) return;  // a kept hold on its way back; one that is not is revoked below
  // What it keeps for its output out of a frame its retry no longer needs is a sibling holding too.
  const bool ownHold = holds_.count(w.id);
  const bool joint = frames_.size() > (placement ? 1u : 0u) || ownHold;
  if (config_.mutation == Mutation::ReturnOwnHoldings && (joint || room.pinnedProducts)) return;
  if (config_.mutation == Mutation::BareDeviceWait) return;
  if (revokeDeviceHolders(w)) {
    reclaimDue_ = true;
    return;  // use a fresh snapshot after the retirements and the products they unpin
  }
  // A grant or an allocation already made but still in the inbox is a possible return too. A queued
  // upload's staging is drained by the pump; an in-progress revocation can still own an effect lease.
  for (const auto& [id, a] : attempts_)
    if (id != w.id && (a.leases || a.commitReq || a.phase == Phase::Final ||
                       (a.pinned && streams_[a.stream].positions[a.pos].set != mine)) &&
        config_.mutation != Mutation::JudgeBesideReturns) return;
  for (const auto& [req, p] : pending_)
    if (!p.roomWait && (p.kind == Effect::Kind::Admit || p.kind == Effect::Kind::Load ||
                        p.kind == Effect::Kind::CommitCopy)) return;
  if (ledger_.uncarriedDebt()) return;
  if (room.outstanding() && config_.mutation != Mutation::PendingIsPermanent) return;
  const std::uint64_t residents = residentHeld_;
  if (residents && config_.mutation == Mutation::ResidentsCanReturn) return;
  if (config_.mutation == Mutation::LayerSaysNever && !joint && !residents && !room.pinnedProducts) return;
  // Nothing in flight, nothing of the loop's left to give back or evict: the refusal stands if it repeats on a fresh ask.
  // The cold round's asks are that. A position that was cold already gets one more round. What memory the loop does not
  // own is on the device is not known here and changes no verdict (its use is told in the text).
  Position& p = streams_[w.stream].positions[w.pos];
  const bool again = w.cold && !w.lastAsk && config_.mutation != Mutation::JudgeFirstAsk;
  if (!w.cold || again) p.lastAsk = true;
  // Between attempts an unpinned hit can be evicted. The cold replay must
  // admit even a newly required producer without loans: it gets one cold turn.
  if ((!w.cold || again) && config_.noLoanAdmission && config_.mutation != Mutation::WarmRolesOnly)
    p.exactReplay = true;
  if ((creation || load) && (!w.cold || again)) {
    // A product's or a load's refusal has no owning frame. Retire the failed walk's
    // partial charges before the fresh cold walk, including a retry's carry.
    cause(w, Cause::BindRefused);
    selfUnwind(w);
    return;
  }
  if (again || (joint && !wholeAsk(w))) {
    if (!again) p.exactReplay = config_.noLoanAdmission;
    selfUnwind(w);  // discard carry and any sibling loans before judging the joint requirement
    return;
  }
  // A placement's bytes have its frame's own reservation, and so has what is used.
  const std::uint64_t beside = room.used - std::min(room.used, placement ? frameCharged(u->frame) : 0);
  const bool fitsAlone = beside <= room.card && refused <= room.card - beside &&
                         config_.mutation != Mutation::OthersAreForGood;
  if (fitsAlone && waitsForOthers(w, refused, room)) return;
  const Failure how = fitsAlone && room.others && !streams_[w.stream].makesFor ? Failure::OthersHold : Failure::Impossible;
  const std::uint64_t kept = holdCharged(w.id);
  const std::uint64_t siblings = heldBy(w) - kept - (placement ? frameCharged(u->frame) : 0);
  const std::string reported = creation && config_.mutation == Mutation::CreationUnreported ? std::string("(left out)")
      : config_.reportedBudget ? std::to_string(config_.reportedBudget) + " bytes (as the device reported it at open)"
      : "not reported by the device";
  const std::string others = room.residentUsed > residents ? std::to_string(room.residentUsed - residents) +
      " resident bytes that are not the loop's, " : "";
  std::string why = (creation ? "a product creation of " : admission ? "an admission of " : placement ? "a placement of "
                     : "a load of ") +
      std::to_string(refused) + " bytes" + (load && !w.loadText.empty() ? " (" + w.loadText + ")" : "") + " with " + std::to_string(siblings) + " sibling frame bytes" +
      (kept ? " and " + std::to_string(kept) + " bytes of its output's kept readback holds" : "") + " for position " +
      std::to_string(w.pos) +
      " of job " + std::to_string(w.job) + " cannot fit with its permanent holdings (the device's reported budget: " +
      reported + ", residents " + std::to_string(residents) + " bytes, " + others + "pinned products " +
      std::to_string(room.pinnedProducts) + " bytes; the layer cannot judge these holdings permanent)";
  if (how == Failure::OthersHold)
    why = "other programs held " + std::to_string(room.others) + " of the device's " + std::to_string(room.card) + " bytes for the " +
          std::to_string((nowNs_ - others_.at({w.stream, w.pos}).since) / 1'000'000'000) + " s that it was asked for again: " + why;
  if (!u) {
    const auto detail = "the loop judged the instance final: " + why;
    note(w, StageNote::Stage::Instantiate, 0, false, detail);
    placementFinal(w, detail, how);
  } else {
    instanceFinal(w, *u, why, how);
  }
}

// S5's edit reserve: held always (Standing), or while an edit job is live and for the linger after the last one ends
// (WhileLive, on the events' time); lowering and raising the master class's limit are effects (Budget::setLimit).
void Core::reserveStep() {
  const bool reserve = config_.reserveForm != ReserveForm::None && config_.reserveBytes;
  if (!reserve && !config_.mastersAhead) return;
  bool editLive = false;
  for (const JobId id : openJobs_) editLive |= jobs_.at(id).spec.cls == Class::Edit;
  // The linger runs from the step at which the last edit job ended (its own event's time), not from the last step
  // that saw one live.
  if (editLive || editLive_) lastEditNs_ = std::max(lastEditNs_, nowNs_ ? nowNs_ : 1);
  editLive_ = editLive;
  if (!reserve) return;
  const bool want = config_.reserveForm == ReserveForm::Standing || editLive ||
                    (lastEditNs_ && nowNs_ < lastEditNs_ + config_.reserveLingerNs);
  if (want == reserveHeld_) return;
  reserveHeld_ = want;
  tally_.add(want ? &CoreCounters::reserveLowers : &CoreCounters::reserveRaises);
  if (!want) bindWake(0);  // a raised limit is a real return
  Effect x;
  x.kind = Effect::Kind::SetLimit;
  x.value = masterLimit();
  emit(x);
}

// S4's winner, read across a refused bind: while a position ahead of `a` in priority waits to record again after a
// refused bind (refused and not yet recorded), `a` is not admitted into the room it waits for; a position in the gap
// between its refused attempt and its successor counts as ahead. It ends when that position records, is revoked out of
// the lead, or ends. The edit-over-master block (editAdmissible) is the same reading across classes.
bool Core::parkedBehindBind(const Attempt& a) const {
  if (bindPending_.empty()) return false;
  const std::vector<AttemptId>& order = priority();
  for (const auto& [s, p] : bindPending_) {
    if (s == a.stream && p == a.pos) continue;  // its own (a position refused too waits behind one ahead of it)
    const Position& pos = streams_[s].positions[p];
    if (jobs_.at(streams_[s].job).stopped) continue;
    if (pos.current == winnerAttempt() && winnerWait().device && coverMet(a)) continue;
    const Position& mine = streams_[a.stream].positions[a.pos];
    // Two replays of the same priority class: serve the older refused frame first. The progress winner
    // comes ahead of either, and a replay already asking for room keeps the turn until service or end.
    if (mine.refused && pos.refused && !isWinner(a) && pos.current != winnerAttempt() &&
        jobs_.at(streams_[s].job).spec.cls == effClass(a)) {
      if (config_.mutation == Mutation::ReadmitTogether) continue;
      if (pos.refused < mine.refused) return true;
      continue;
    }
    const Attempt* c = attempt(pos.current);
    if (!c || c->death != Death::None) {
      // The gap (its successor not yet there, or revoked): ahead of `a` only if it would rank ahead of it, by class
      // first (an edit is never parked behind a master's refused bind), then within its stream by position.
      // Within its class, by the keys the attempts' priority uses (the winner's head first, then distance from its
      // stream's head, then job order); a tie between streams goes to the lower stream.
      const Class pc = jobs_.at(streams_[s].job).spec.cls;
      if (pc != effClass(a)) {
        if (pc == Class::Edit) return true;
        continue;
      }
      const auto wh = winnerHead();
      const auto key = [&](std::uint32_t st, std::uint32_t ps, bool w) {
        return std::make_tuple(w ? 0 : 1, distance(st, ps), jobs_.at(streams_[st].job).order, st);
      };
      const bool gapWins = wh && wh->first == s && wh->second == p;
      if (key(s, p, gapWins) < key(a.stream, a.pos, winnerAttempt() == a.id)) return true;
      continue;
    }
    for (AttemptId id : order) {
      if (id == a.id) break;
      if (id == c->id) return true;
    }
  }
  return false;
}

// Parked behind a refused bind, an attempt holds nothing: a frame it holds may be the room the refused position needs
// at its record, and the position it waits for cannot take it (as under the edit reserve, a holder is unwound cold).
int Core::bindPark(Attempt& a, bool grow) {
  if (!parkedBehindBind(a) || config_.mutation == Mutation::WinnerRoomTaken) return 0;
  tally_.bindParked(a.id, a.job, grow);
  if (heldBy(a) == 0 || config_.mutation == Mutation::ParkHolding) return 1;
  tally_.job(a.job, &JobCounts::parkUnwinds);
  tally_.add(&CoreCounters::parkUnwinds);
  // Beside the winner's wait on the device it lost to the winner, as one revoked or refused there did.
  if (config_.mutation != Mutation::ParkedReturnsEarly) holdOut(a);
  unwindCold(a);
  if (a.death == Death::None) kill(a, Death::Cold);
  return 2;
}

std::vector<AttemptId> Core::parkedHolders() const {
  std::vector<AttemptId> out;
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || a.rounds.empty() || a.phase != Phase::Admitting) continue;
    // Where admitUnits parks it: its first unit not yet admitted or grown, with no request out.
    bool parks = false;
    for (const Unit& u : a.rounds.back().units) {
      if (u.admitted && (u.grownOk || u.refusedDone)) continue;
      parks = (u.wait == Unit::Wait::None || u.wait == Unit::Wait::Room) && !u.refusedDone;
      break;
    }
    if (parks && heldBy(a) > 0 && parkedBehindBind(a)) out.push_back(id);
  }
  return out;
}

std::vector<Req> Core::winnerWaitReqs() const {
  std::vector<Req> out;
  const Attempt* w = attempt(winnerAttempt());
  if (!w || w->death != Death::None || w->rounds.empty()) return out;
  for (const Unit& u : w->rounds.back().units)
    if ((u.wait == Unit::Wait::Room && u.obstacle != Obstacle::Device) || u.wait == Unit::Wait::GrowDone)
      out.push_back(u.req);
  return out;
}

std::vector<std::uint64_t> Core::winnerRoomNeeds() const {
  std::vector<std::uint64_t> out;
  const Attempt* w = attempt(winnerAttempt());
  if (!w || w->death != Death::None || w->rounds.empty()) return out;
  for (const Unit& u : w->rounds.back().units)
    if ((u.wait == Unit::Wait::Room && u.obstacle != Obstacle::Device) || u.wait == Unit::Wait::GrowDone)
      out.push_back(u.spec.bytes);
  return out;
}

void Core::holdOut(const Attempt& a) {
  if (config_.mutation == Mutation::LoserReturnsEarly || holdOff(config_.mutation)) return;
  if (const WinnerWait w = winnerWait(); !w.device && !w.deviceRetry) {
    // Neither having begun again nor the others' frames helped the winner: whoever came back beside it would only be in its
    // way once more.
    if (!winnerStarved() || config_.mutation == Mutation::LosersComeBack) return;
  }
  passLead();
  if (lead_.heldOut.insert({a.stream, a.pos}).second) tally_.held(pkey(a), nowNs_);
}

bool Core::winnerStarved() const {
  const auto head = winnerHead();
  if (!head) return false;
  const Position& p = streams_[head->first].positions[head->second];
  return p.unwound || p.starved;
}

void Core::letGo(bool all) {
  std::erase_if(lead_.heldOut, [&](const auto& h) {
    if (!all && !jobs_.at(streams_[h.first].job).stopped) return false;
    tally_.letGo(keyOf(h.first, h.second), nowNs_);
    return true;
  });
}

void Core::passLead() {
  const auto head = winnerHead();
  if (lead_.of == head) return;
  const Lead was = lead_;
  lead_ = {};
  lead_.of = head;
  if (config_.mutation == Mutation::DeviceTurnOutlivesWinner) lead_.deviceTurn = was.deviceTurn;
  if (config_.mutation == Mutation::ProductTurnOutlivesWinner) {
    lead_.productTurn = was.productTurn;
    lead_.productTurnDevice = was.productTurnDevice;
  }
  if (config_.mutation == Mutation::HoldOutlivesWinner && !was.heldOut.empty()) {
    lead_.of = was.of;
    lead_.heldOut = was.heldOut;
  } else {
    for (const auto& [s, p] : was.heldOut) tally_.letGo(keyOf(s, p), nowNs_);
  }
  bindWake(0);  // a refused bind waited for room beside the winner before
}

void Core::beginProducts(const Attempt& winner, bool device) {
  passLead();
  lead_.productTurn = winner.id;
  lead_.productTurnDevice = device;
}

void Core::settleLead() {
  passLead();
  letGo(false);
  if (config_.mutation == Mutation::CoverAtAnswerOnly) return;
  // Only the winner may wait on its own frame. A displaced growth would gate the new winner's admissions;
  // a displaced placement would leave a second waiting holder in the layer.
  const AttemptId w = winnerAttempt();
  std::vector<AttemptId> displaced;
  for (const auto& [id, a] : attempts_) {
    if (id == w || a.death != Death::None || a.rounds.empty()) continue;
    if (std::ranges::any_of(a.rounds.back().units, [&](const Unit& u) {
          return (u.wait == Unit::Wait::GrowDone && config_.mutation != Mutation::DisplacedGrowerWaits) ||
                 (u.kept && config_.mutation != Mutation::DisplacedPlacementWaits);
        }))
      displaced.push_back(id);
  }
  for (AttemptId id : displaced)
    if (Attempt* a = attempt(id); a && a->death == Death::None) {
      tally_.add(&CoreCounters::displacedUnwinds);
      unwindCold(*a);
    }
}

std::vector<std::pair<Core::PositionKey, std::string>> Core::leadHolds() const {
  std::vector<std::pair<PositionKey, std::string>> out;
  const auto of = [&](AttemptId id) {
    const Attempt* a = attempt(id);
    return a ? pkey(*a) : PositionKey{};
  };
  Lead bare;
  bare.of = lead_.of;
  if (lead_.of && lead_ != bare) out.emplace_back(keyOf(lead_.of->first, lead_.of->second), "its lead's record");
  if (lead_.deviceTurn) out.emplace_back(of(lead_.deviceTurn), "the device's turn");
  if (lead_.productTurn) out.emplace_back(of(lead_.productTurn), "the products' turn");
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || a.rounds.empty()) continue;
    for (const Unit& u : a.rounds.back().units) {
      if (u.kept) out.emplace_back(pkey(a), "a kept placement");
      if (u.wait == Unit::Wait::GrowDone && heldBy(a) > 0) out.emplace_back(pkey(a), "a growth waited for while holding");
    }
  }
  return out;
}

std::optional<Core::PositionKey> Core::heldFor() const {
  return lead_.of && !lead_.heldOut.empty() ? std::optional(keyOf(lead_.of->first, lead_.of->second)) : std::nullopt;
}

Core::PositionKey Core::keyOf(std::uint32_t stream, std::uint32_t pos) const {
  return positionKey(streams_[stream].job, streams_[stream].index, pos);
}

std::vector<Core::PositionKey> Core::heldOut() const {
  std::vector<PositionKey> out;
  for (const auto& [s, p] : lead_.heldOut) out.push_back(keyOf(s, p));
  return out;
}

void Core::lostToWinner(Attempt& a) {
  holdOut(a);
  Position& p = streams_[a.stream].positions[a.pos];
  p.lostToWinner = true;
  // What its units were charged: its own need, learned (a revoked record's charge counts its record-time charges).
  if (!a.rounds.empty())
    for (std::uint32_t i = 0; i < a.rounds.back().units.size(); ++i)
      if (const Unit& u = a.rounds.back().units[i]; u.admitted && u.frame) {
        std::uint64_t& n = p.lostNeeds[unitRole(u)];
        n = std::max(n, frameCharged(u.frame));
      }
}

Core::WinnerWait Core::winnerWait() const {
  WinnerWait w;
  const AttemptId id = winnerAttempt();
  w.frame = winnerNextNeed(&w.at, &w.from);
  w.device = config_.mutation != Mutation::WaitSkipsDevice && deviceWait();
  w.deviceRetry = config_.mutation != Mutation::WaitSkipsDeviceRetry && id &&
                  (lead_.deviceTurn == id || (lead_.productTurn == id && lead_.productTurnDevice));
  const Attempt* a = attempt(id);
  w.resident = a && a->death == Death::None &&
               (a->roomShort || (a->loadWait && a->loadObstacle != Obstacle::Device) ||
                (a->loadRefused && config_.mutation != Mutation::LoadBesideRefused));
  w.products = config_.mutation != Mutation::WaitSkipsProducts &&
               (lead_.deviceTurn || lead_.productTurn ||
                // superseded, it has still to ask again, and may be held up before it can
                (a && a->death == Death::None && a->askAgain != Obstacle::None &&
                 config_.mutation != Mutation::WaitSkipsRestart) ||
                (a && a->productWait && a->productObstacle == Obstacle::Root &&
                 config_.mutation != Mutation::WalkBesideDerivedWait));
  return w;
}

// Whether the room `a` would take is needed by frames ahead of it that are still being described or made: work on the CPU
// that ends by itself, and they then wait for `a` or revoke it. One that waits for something, a claim or a product's
// room, holds nobody back: `a` may be what ends that wait. Nor does one whose size nothing has shown yet. What has been
// asked for and not answered counts as taken: the answer may be that a frame ahead is to be made again.
bool Core::neededAhead(const Attempt& a) const {
  if (!config_.leaveRoomAhead || config_.mutation == Mutation::LaterFrameFirst) return false;
  // In the order the layer meets them: what is held, what has been asked for, this one, then those still being made.
  Charge taken = charged(everyone, false);
  addAsked(taken, a.id, 0, false);
  for (const Unit& u : a.rounds.back().units)
    if (!u.admitted) taken.add(stillNeeds(a, u), a.id);
  bool ahead = false;
  bool asked = false;  // a frame ahead has its first ask out
  const auto needs = [&](const Stream& st, const Position& p) {
    Need n = Need(st.lastRound).atLeast(p.learned);
    n.noLoan = p.exactReplay;
    ahead |= n.whole() != 0;
    taken.add(n, 0);
  };
  for (AttemptId id : priority()) {
    if (id == a.id) break;
    const Attempt* o = attempt(id);
    if (o->death == Death::None && o->phase == Phase::Instantiating && !o->productWait && (o->rounds.empty() || o->resized))
      needs(streams_[o->stream], streams_[o->stream].positions[o->pos]);
    asked |= !o->rounds.empty() && o->rounds.back().units.front().wait == Unit::Wait::Admit;
  }
  const Turn t = turnOf(a.stream, a.pos);
  const Stream& st = streams_[t.stream];
  for (std::uint32_t p = st.head; p < t.pos; ++p)
    if (const Position& q = st.positions[p]; q.describing && !q.current) needs(st, q);
  if (!ahead && !asked) return false;
  return taken.total() > config_.frameLimit;
}

bool Core::mayTake(const Attempt& a, Take t, std::uint64_t bytes) const {
  const WinnerWait w = winnerWait();
  switch (t) {
    case Take::Walk:  // a loser on the device waits the winner's round out
      return !w.products && !lead_.heldOut.contains({a.stream, a.pos});
    case Take::Product: return !w.products || config_.mutation == Mutation::ProductTicketPassesTurn;
    case Take::Range:  // what the device or the resident budget has goes to the winner while it waits on it
      return !w.device && !w.deviceRetry && (!w.resident || config_.mutation == Mutation::PinBesideShortWinner) &&
             !lead_.heldOut.contains({a.stream, a.pos});
    case Take::Admit: {
      if (w.deviceRetry && config_.mutation != Mutation::AdmitInProductTurn) return false;
      // Head of the line: while an attempt ahead of this one waits for room, it asks for none.
      for (AttemptId id : priority()) {
        if (id == a.id) break;
        const Attempt* o = attempt(id);
        if (!o->rounds.empty() &&
            std::ranges::any_of(o->rounds.back().units, [](const Unit& u) { return u.wait == Unit::Wait::Room; }))
          return false;
      }
      return !neededAhead(a);
    }
    case Take::Grow: {  // only the winner waits to grow
      const std::uint64_t held = heldBytes();
      return config_.frameLimit >= held && config_.frameLimit - held >= bytes;
    }
  }
  return true;
}

std::optional<Core::Need> Core::winnerNextNeed(std::pair<std::uint32_t, std::uint32_t>* at, AttemptId* from) const {
  if (from) *from = 0;
  // What a round has still to take, at the loop's forecast: units not admitted, growths not granted, and, until its
  // retry is answered, what a refused placement asks beyond its frame's charge.
  const auto remainder = [this](const Attempt& of) {
    Need need;
    for (const Unit& u : of.rounds.back().units)
      if (!u.admitted || !u.grownOk) need += stillNeeds(of, u);  // a regrowth after a refusal counts while it drains
      else if (const auto f = frames_.find(u.frame); u.kept && config_.mutation != Mutation::CoverSkipsPlacement)
        need.own += u.requestBytes - std::min(u.requestBytes, f == frames_.end() ? 0 : f->second.bytes);
    return need;
  };
  const auto wh = winnerHead();
  if (!wh) return Need{};
  if (at) *at = {wh->first, wh->second};
  const Stream& st = streams_[wh->first];
  const Attempt* w = attempt(st.positions[wh->second].current);
  if (!w || w->death != Death::None || w->rounds.empty() || w->phase < Phase::Admitting) {
    // No round yet: its capacity table entry, else the frame its stream makes (its last round's forecast). Unknown only
    // for a first frame of a new shape (its instantiation re-evaluates).
    const Need f = Need(st.lastRound).atLeast(st.positions[wh->second].learned);
    if (!f.whole()) return std::nullopt;
    return f;
  }
  if (const Need need = remainder(*w); need.whole()) {
    if (from) *from = w->id;
    return need;
  }
  // Its round holds all it takes: its next need is that of the next position in its turn, at the loop's forecast (its own
  // instantiated round; else what the capacity table learned for it, at least the winner's own round, the frame its
  // stream makes). None after the last one: the winner's end re-evaluates.
  const auto next = after(wh->first, wh->second);
  if (!next) return Need{};
  const Position& np = streams_[next->first].positions[next->second];
  if (at) *at = *next;
  if (const Attempt* n = attempt(np.current);
      n && n->death == Death::None && !n->rounds.empty() && n->phase >= Phase::Admitting) {
    if (from) *from = n->id;
    return remainder(*n);
  }
  if (next->first != wh->first) {  // what makes ahead is of another size than the frames
    const Need f = Need(streams_[next->first].lastRound).atLeast(np.learned);
    return f.whole() ? std::optional(f) : std::nullopt;
  }
  Need round;
  for (const Unit& u : w->rounds.back().units) round += needOf(u);
  return round.atLeast(np.learned);
}

bool Core::coverMet(const Attempt& a, bool countAsks, bool exclude) const {
  const WinnerWait w = winnerWait();
  const std::optional<Need>& wn = w.frame;
  if (!wn) return false;  // the winner's forecast is not known yet: its instantiation re-evaluates
  // The forecast may be its own position's (the winner's stream's next, a window over one): one need, not two.
  const bool same = w.at == std::pair{a.stream, a.pos};
  // Its own need: what its round has still to take, each unit at the larger of its forecast and what the position
  // learned it needed when it lost.
  const Position& p = streams_[a.stream].positions[a.pos];
  Need own;
  if (!a.rounds.empty())
    for (std::uint32_t i = 0; i < a.rounds.back().units.size(); ++i) {
      const Unit& u = a.rounds.back().units[i];
      if (u.admitted && u.grownOk) continue;
      const auto ln = p.lostNeeds.find(unitRole(u));
      own += stillNeeds(a, u).atLeast(ln == p.lostNeeds.end() ? 0 : ln->second);
    }
  // The room is what the layer may still place: the frames held, and every other attempt's admission or growth asked
  // and not answered yet (outstanding from its send to its first answer: Unit::wait is Admit or Grow, and any answer
  // moves it, a Wait to Room or GrowDone, which hold nothing), as the learned need reads the winner's asks. Not this
  // attempt's own (its need counts them), nor those of the attempt whose round the forecast is the remainder of (`from`:
  // the forecast counts them).
  Charge held = charged(everyone, false), childHeld = charged(everyone, true);
  if (countAsks) addAsked(held, a.id, exclude ? w.from : 0, false), addAsked(childHeld, a.id, exclude ? w.from : 0, true);
  const Attempt* from = attempt(w.from);
  const bool winnersFirst = from && std::ranges::any_of(from->rounds.back().units, [](const Unit& u) { return u.wait == Unit::Wait::Admit; });
  const auto fits = [&](const Charge& of, std::uint64_t limit, const Need& winners) {
    Charge mine = of, both = of;
    if (!same && winnersFirst) mine.add(winners, w.from);
    mine.add(own, a.id);
    if (same || !winnersFirst) (same ? both : mine).add(winners, w.from);
    return std::max(mine.total(), both.total()) <= limit;
  };
  if (!fits(held, config_.frameLimit, *wn)) return false;
  if (effClass(a) == Class::Master && config_.reserveForm != ReserveForm::None &&
      config_.mutation != Mutation::WaitSkipsChild) {
    // Both on the master class's child: its room must cover both there too (a winner off it needs none there).
    const Attempt* o = attempt(winnerAttempt());
    if (!fits(childHeld, masterLimit(), o && effClass(*o) == Class::Master ? *wn : Need{})) return false;
  }
  return true;
}

std::vector<AttemptId> Core::staleCoverDeferrals() const {
  std::vector<AttemptId> out;
  for (const auto& [id, a] : attempts_) {
    if (!a.coverDeferred || a.death != Death::None || a.phase != Phase::Admitting) continue;
    const Position& p = streams_[a.stream].positions[a.pos];
    if (!p.lostToWinner || isWinner(a) || coverMet(a)) out.push_back(id);
  }
  return out;
}

std::vector<AttemptId> Core::unaskedTrust() const {
  std::vector<AttemptId> out;
  const auto standsUntrusted = [&](const Attempt& a, const auto& kg) {
    const Claim& c = claims_.at(kg.first);
    return c.gen == kg.second && c.producer == a.id && c.state == ClaimState::Submitted;
  };
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || a.reresolve) continue;
    // A round is submitted whole, so while it is on the GPU its judgement is on its way.
    const std::size_t judged = a.rounds.size() - (a.rounds.size() && a.phase == Phase::Submitted);
    for (const Round& r : std::span(a.rounds).first(judged)) {
      if (std::ranges::any_of(std::span(a.reads).first(r.reads), [&](const auto& kg) {
            const Claim& c = claims_.at(kg.first);
            return c.gen != kg.second || c.state != ClaimState::Trusted;
          })) continue;
      if (std::ranges::any_of(r.units, [&](const Unit& u) {
            return !u.trusted && !u.trustAsked && cleanUnit(u) &&
                   std::ranges::any_of(a.claims, [&](const auto& kg) { return writes(u, kg.first) && standsUntrusted(a, kg); });
          })) {
        out.push_back(id);
        break;
      }
    }
  }
  return out;
}

std::vector<AttemptId> Core::unheardLosses() const {
  std::vector<AttemptId> out;
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || a.phase >= Phase::Eligible) continue;  // from there on all it read was trusted
    // It walks again; or what it read is looked at as its walk ends, or as what it has submitted does.
    if (a.phase == Phase::Instantiating || a.phase == Phase::Submitted || (a.reresolve && a.phase <= Phase::Admitting)) continue;
    if (std::ranges::any_of(a.reads, [&](const auto& kg) {
          const Claim& c = claims_.at(kg.first);
          return c.gen != kg.second || c.state == ClaimState::Failed || c.state == ClaimState::Abandoned;
        })) out.push_back(id);
  }
  return out;
}

bool Core::unwindReclaimDue() const {
  for (const auto& [s, p] : bindWaiting_) {
    const Position& pos = streams_[s].positions[p];
    if (!pos.unwindWait) continue;
    bool back = true;
    for (const auto& [id, f] : frames_) back &= f.att != pos.bindWait;
    back &= !holds_.count(pos.bindWait);
    if (back) return true;
  }
  return false;
}

// A replay owns the turn until service or end. A wake alone is not service. Its position's age outlives the turn: it ends
// where the whole round is recorded, and a replay that ends before (its own loans end, an edit passes it) leaves it.
void Core::served(AttemptId id) {
  if (readmitting_ == id) {
    if (const Attempt* a = attempt(id); a && config_.mutation == Mutation::AgeEndsWithReplay) {
      Position& p = streams_[a->stream].positions[a->pos];
      if (p.bindWait != id) p.refused = 0;
    }
    readmitting_ = 0;
  }
}

void Core::bindWake(AttemptId except, bool byReclaim) {
  for (auto it = bindWaiting_.begin(); it != bindWaiting_.end();) {
    Position& p = streams_[it->first].positions[it->second];
    if (p.bindWait == except || p.unwindWait) {
      ++it;
      continue;
    }
    if (byReclaim && p.reclaimDeaf && config_.mutation != Mutation::ReclaimWakesAlways) {
      ++it;
      continue;
    }
    if (p.bindWait) tally_.add(&CoreCounters::bindWakes);
    p.reclaimWoke = byReclaim;
    p.reclaimDeaf = false;
    p.bindWait = 0;
    it = bindWaiting_.erase(it);
  }
}

std::uint64_t Core::masterLimit() const {
  if (!reserveHeld_) return config_.frameLimit;
  return config_.frameLimit > config_.reserveBytes ? config_.frameLimit - config_.reserveBytes : 0;
}

bool Core::winnerRoomWait() const {
  const Attempt* w = attempt(winnerAttempt());
  if (!w || w->death != Death::None) return false;
  if (streams_[w->stream].positions[w->pos].bindWait) return true;  // a refused bind's room condition
  if (w->rounds.empty()) return false;
  for (const Unit& u : w->rounds.back().units)
    if (u.wait == Unit::Wait::Room ||
        (u.wait == Unit::Wait::Placement && config_.mutation != Mutation::BindAloneNoReclaim)) return true;
  return false;
}

// A cold replay re-admits the whole set with noLoan. A carried round or a newly added
// sibling can still change the requirement: give it a fresh admission before declaring failure.
bool Core::coldWithoutLoans(const Attempt& w) const {
  if (!config_.noLoanAdmission || !w.cold || w.rounds.size() != 1) return false;
  const Position& p = streams_[w.stream].positions[w.pos];
  for (const Unit& u : w.rounds.back().units)
    if (u.admitted && !noLoanRole(p, unitRole(u))) return false;
  return true;
}

// The last ask of a round after its first one carries frames, all of them admitted for this ask and without a loan.
bool Core::wholeAsk(const Attempt& w) const {
  if (coldWithoutLoans(w)) return true;
  return w.lastAsk && config_.mutation != Mutation::LaterRoundNeverFinal &&
         (!config_.noLoanAdmission ||
          std::ranges::all_of(frames_, [&](const auto& f) { return f.second.att != w.id || f.second.noLoan; }));
}

// Refusal::bytes() is the admission's whole charge or includes the placement's existing
// reservation. Add only the simultaneous sibling charges on the root or standing child.
// A passing reserve can be raised. Products are charged to the independent derived root.
// What the winner's output still holds of an earlier round's frame isn't counted. The answer then decides only whether the
// winner waits for one more reclaim before it unwinds, and its unwind lets the hold go.
bool Core::jointLimit(Attempt& w, const Unit& u, bool reclaimed) {
  const bool admission = u.wait == Unit::Wait::Room;
  if (!u.requestBytes || config_.mutation == Mutation::PerFrameOnly) return false;
  if (u.obstacle == Obstacle::Device) return false;  // no limit of the loop's refused it
  if (admission && config_.mutation == Mutation::SkipJointAdmission) return false;
  if (!admission && (u.obstacle != Obstacle::Root || u.remake)) return false;
  const auto own = frames_.find(u.frame);
  if (!admission && own == frames_.end()) return false;
  Charge siblingsOf(stands_), childOf(stands_);
  for (const auto& [id, f] : frames_) {
    if (f.att != w.id) continue;
    FrameRec of = f;
    if (id == u.frame && config_.mutation != Mutation::DoubleCountPlacement) of.bytes = 0;  // a placement's bytes have them
    siblingsOf.add(of);
    if (f.child) childOf.add(of);
  }
  const std::uint64_t siblings = siblingsOf.total(), child = childOf.total();
  const auto exceeds = [&](std::uint64_t other, std::uint64_t limit) {
    return other > limit || u.requestBytes > limit - other;
  };
  const bool root = exceeds(siblings, config_.frameLimit);
  if (!root) {
    if (!(admission ? u.onChild : own->second.child) || !exceeds(child, masterLimit())) return false;
    // WhileLive includes the linger. Its ceiling is the root; a raise is a marked return,
    // so keep this ticket and let that event wake it rather than rebuilding the same round.
    if (config_.reserveForm == ReserveForm::WhileLive && config_.mutation != Mutation::PassingLimitFinal)
      return true;
  }
  // Test at the admission's Wait and again in coverWinner after a sibling's charge changes.
  // Keep the request for a reclaim instead of immediately unwinding on failed cover.
  if (!reclaimed) return true;
  if (!wholeAsk(w)) {
    Position& p = streams_[w.stream].positions[w.pos];
    p.lastAsk = true;  // what its own frames need together is over the limit
    if (w.rounds.size() > 1) p.exactReplay = config_.noLoanAdmission;
    // Either request can lose on replay: a producer's record may race a later admission.
    if (admission) p.noLoanUnits.insert(unitRole(u));
    return false;
  }
  instanceFinal(w, u, "position " + std::to_string(w.pos) + " of job " + std::to_string(w.job) +
      (admission ? " needs an admission of " : " needs a placement of ") + std::to_string(u.requestBytes) + " bytes beside " +
      std::to_string(root ? siblings : child) + " sibling frame bytes, above the " +
      (root ? "frame root" : "standing master child") + " limit of " +
      std::to_string(root ? config_.frameLimit : masterLimit()) + " bytes");
  return true;
}

// The pool fallback (the coordinator's ruling on point 2: a liveness rule, not arithmetic). The layer said "wait" to the
// winner's admission, nothing is in flight that could wake it (no submission, no release under way) and a reclaim freed
// nothing: whatever the core's byte view says (it is a forecast; the pool may hold more than the budget was charged,
// a larger idle chunk lent to a smaller frame), the revocable holders are revoked, the lowest class and the furthest
// from its head first being all of them. Each firing is counted in the winner's job.
void Core::poolFallback(bool returning) {
  if (config_.mutation == Mutation::NoPoolFallback || config_.mutation == Mutation::CoverAtAnswerOnly ||
      !winnerRoomWait() || inFlight())
    return;
  // A return is under way: also a dead attempt's, which may have to wait for an effect's lease first. One revoked by the
  // winner's cover while it was prepared is such, and the next answer decides whether the others go too.
  for (const auto& [id, f] : frames_)
    if (f.releasing || (attemptDead(f.att) && config_.mutation != Mutation::FallbackBesideDead)) return;
  if (holdReturning()) return;
  Attempt* w = attempt(winnerAttempt());
  std::vector<AttemptId> victims;
  for (const auto& [id, a] : attempts_)
    if (id != w->id && revocableAttempt(a) && heldBy(a) > 0) victims.push_back(id);
  if (victims.empty()) {
    // Only when every frame and kept hold is the winner's own (none of a dead attempt still to return).
    const bool ownHold = holds_.count(w->id) != 0;
    if (!holdsAlone(*w) || w->rounds.empty()) return;
    if (config_.mutation == Mutation::HoldNoSibling && ownHold) return;
    // The layer decides the lone case. Device waits need the matching post-reclaim
    // sample in judgeDevice, not an unconditional unwind of their siblings.
    for (const Unit& u : w->rounds.back().units) {
      if (u.wait == Unit::Wait::Room && (u.obstacle == Obstacle::Device || jointLimit(*w, u, true))) return;
      if (u.wait == Unit::Wait::Placement &&
          ((frames_.size() == 1 && !ownHold) || u.obstacle == Obstacle::Device || jointLimit(*w, u, true))) return;
    }
    if (!returning && lastStep(*w)) return alone(*w);
    selfUnwind(*w);
    return;
  }
  tally_.add(&CoreCounters::poolFallbacks);
  tally_.job(w->job, &JobCounts::poolFallbacks);
  for (AttemptId id : victims)
    if (Attempt* a = attempt(id); a && a->death == Death::None) {
      lostToWinner(*a);
      cause(*a, Cause::Revoked);
      kill(*a, Death::Revoked);
    }
  streams_[w->stream].positions[w->pos].starved = true;
}

// ---- The tally (write-only to the step) ----------------------------------------------------------------------

void Tally::bindParked(AttemptId a, JobId j, bool grow) {
  if (!parked_.insert(a).second) return;
  ++jobs_[j].bindParks;
  ++(grow ? c_.bindParksGrow : c_.bindParksAdmit);
}

void Tally::coverDeferred(AttemptId a, JobId j, AttemptId winner, std::uint64_t needSeen) {
  Cover& c = cover_[a];
  if (!c.waiting) c.latch = winner, c.needSeen = needSeen;
  c.waiting = true;
  if (!c.counted) {
    c.counted = true;
    ++jobs_[j].coverDeferrals;
    ++c_.coverDeferrals;
  }
  if (c.asked && !c.reasked) {
    c.reasked = true;
    ++c_.coverReasks;
    if (needSeen != c.askNeed) ++c_.coverReasksNeed;
  }
}

void Tally::held(const PositionKey& p, std::uint64_t ns) {
  held_[p] = ns;
  ++jobs_[std::get<0>(p)].deviceHolds;
  ++c_.deviceHolds;
}

void Tally::letGo(const PositionKey& p, std::uint64_t ns) {
  const auto it = held_.find(p);
  if (it == held_.end()) return;
  jobs_[std::get<0>(p)].deviceHoldNs += ns - it->second;
  c_.deviceHoldNs += ns - it->second;
  held_.erase(it);
}

void Tally::coverPassed(AttemptId a, bool isWinner, AttemptId winner, std::uint64_t needSeen) {
  const auto it = cover_.find(a);
  if (it == cover_.end() || !it->second.waiting) return;
  Cover& c = it->second;
  c.waiting = false;
  if (isWinner || c.latch != winner) ++c_.coverEndsWinner;
  else if (needSeen != c.needSeen) ++c_.coverEndsNeed;
  else ++c_.coverEndsRoom;
}

void Tally::coverStalePass(AttemptId a) {
  Cover& c = cover_[a];
  ++c_.coverStalePasses;
  c.stale = true;
  c.resolved = false;
}

void Tally::staleOutcome(AttemptId a, int what) {
  const auto it = cover_.find(a);
  if (it == cover_.end() || !it->second.stale || it->second.resolved) return;
  it->second.resolved = true;
  ++(what == 1 ? c_.staleRecorded : what == 2 ? c_.staleWaited : c_.staleOther);
}

void Tally::revoked(AttemptId a, bool recorded) {
  const auto it = cover_.find(a);
  if (it == cover_.end()) return;
  if (it->second.asked) ++c_.lostReadmitsRevoked;
  if (it->second.stale && !it->second.resolved && !recorded) {
    it->second.resolved = true;
    ++c_.staleRevoked;
  }
}

void Tally::coverAnswered(Req r) { lostAsks_.erase(r); }

void Tally::coverAsked(AttemptId a, std::uint64_t needSeen, Req r) {
  lostAsks_.insert(r);
  c_.coverLostAsksTogether = std::max<std::uint64_t>(c_.coverLostAsksTogether, lostAsks_.size());
  Cover& c = cover_[a];
  c.asked = true;
  c.askNeed = needSeen;
}

// An unwind a sibling's refusal caused (an admission's or a growth's wait or refusal, or a placement refused at record,
// while the attempt's other units hold the room): the units it had admitted, the refused one (`refused`) aside, replay
// without a loan (the pool's third form, #455). Under the pool's bound the refused sibling's exact match comes back with
// the unwind, so the pool retires nothing for it; a unit replayed first that borrowed a larger idle chunk would borrow it
// again, and the pair would cycle. A unit is named by its role (the product it is made for, or the frame's own), since a
// cold replay's round may hold other units at other indices. Kept until the position records a round.
std::uint64_t Core::unitRole(const Unit& u) { return u.spec.producer ? u.spec.publishes.front() : ~std::uint64_t(0); }

void Core::markNoLoan(Attempt& a, std::optional<std::uint32_t> refused) {
  if (!config_.noLoanAdmission || config_.mutation == Mutation::ReplayMayBorrow || a.rounds.empty()) return;
  Position& p = streams_[a.stream].positions[a.pos];
  const std::vector<Unit>& units = a.rounds.back().units;
  for (std::uint32_t i = 0; i < units.size(); ++i)
    if (units[i].admitted && refused != i) p.noLoanUnits.insert(unitRole(units[i]));
}

bool Core::holdsAlone(const Attempt& w) const {
  return heldBy(w) > 0 && std::ranges::all_of(frames_, [&](const auto& f) { return f.second.att == w.id; }) &&
         holds_.size() == std::size_t(holds_.count(w.id));
}

bool Core::ownReturning(const Attempt& w) const {
  return std::ranges::any_of(frames_, [&](const auto& f) { return f.second.att == w.id && f.second.releasing; });
}

void Core::refusedIn(const Attempt& a) {
  std::uint32_t& at = streams_[a.stream].positions[a.pos].refusedRound;
  const std::uint32_t made = std::uint32_t(a.rounds.size());
  // Refused as it is made, a round is not among them yet.
  at = std::max(at, a.phase == Phase::Instantiating || !made ? made : made - 1);
}

// What a refusal that nobody else can lift leads to: it begins again as it was, its frames without loans; then for its last
// ask; then its job ends by name. A limit that is lowered while an edit is live comes back, and a wait for that counts for
// nothing.
bool Core::lastStep(const Attempt& w) {
  if (config_.mutation == Mutation::UnwindsUncounted) return false;
  if (config_.reserveForm == ReserveForm::WhileLive && reserveHeld_ && effClass(w) == Class::Master) return false;
  Position& p = streams_[w.stream].positions[w.pos];
  if (std::exchange(p.unwound, true)) {
    if (w.lastAsk) return true;
    p.lastAsk = true;
    p.exactReplay = config_.noLoanAdmission;
  }
  return false;
}

// The winner's admission waits, and nothing independent can cover it. Where its own frames alone hold the budget and it has
// begun again for that once, the pool's fallback judges it (lastStep), after a reclaim.
void Core::goesCold(Attempt& w) {
  if (!heldBy(w) || ownReturning(w)) return;  // asked again once that is back
  bool& again = streams_[w.stream].positions[w.pos].unwound;
  if (holdsAlone(w) && config_.mutation != Mutation::UnwindsUncounted) {
    if (again) {
      reclaimDue_ = true;
      return;
    }
    again = true;
    refusedIn(w);
  }
  markNoLoan(w);
  unwindCold(w);
}

// `never`: whoever else holds memory, it would be refused.
void Core::growthRefused(Attempt& a, std::uint32_t unit, bool never) {
  if (isWinner(a) && a.rounds.back().units[unit].wait == Unit::Wait::GrowDone && ownReturning(a)) return;  // judged again then
  if (isWinner(a) && (never || holdsAlone(a))) {
    if (lastStep(a)) return alone(a);
    refusedIn(a);
  }
  markNoLoan(a, unit);
  unwindCold(a);
}

void Core::alone(Attempt& w) {
  std::uint64_t asked = 0;
  if (!w.rounds.empty())
    for (const Unit& u : w.rounds.back().units)
      if (u.wait != Unit::Wait::None || !u.admitted) asked = std::max(asked, std::max(u.requestBytes, u.spec.bytes));
  placementFinal(w, "the loop judged the instance final: position " + std::to_string(w.pos) + " of job " + std::to_string(w.job) +
                        " asks for " + std::to_string(asked) + " bytes of frame memory beside its own " + std::to_string(heldBy(w)) +
                        ", nobody else holds any, and it is refused every time (the frame limit: " +
                        std::to_string(effClass(w) == Class::Master ? masterLimit() : config_.frameLimit) + " bytes)");
}

// The pool fallback with no one else to revoke: the winner's own partial set is what holds the pool (a larger idle
// chunk lent to one of its units, which the reclaim cannot free while lent). Restore the whole partial set,
// reclaim and replay without loans. Another refusal is not evidence of impossibility.
void Core::selfUnwind(Attempt& w) {
  Position& p = streams_[w.stream].positions[w.pos];
  if (p.bindWait) return;
  refusedIn(w);
  tally_.add(&CoreCounters::selfUnwinds);
  tally_.job(w.job, &JobCounts::selfUnwinds);
  p.unwindWait = true;
  p.bindWait = w.id;
  bindWaiting_.insert({w.stream, w.pos});
  reclaimDue_ = true;
  markNoLoan(w);
  unwindCold(w);
  if (w.death == Death::None) kill(w, Death::Cold);
}

// S5's load guard: master admission and submission pause above the ceiling and resume below 0.9 of it (hysteresis, so
// a load hovering at the line does not toggle the guard at every sample).
void Core::onLoad(const Event& e) {
  if (!config_.loadCeiling) return;
  if (!loadPaused_ && e.value > config_.loadCeiling) {
    loadPaused_ = true;
    tally_.add(&CoreCounters::loadPauses);
  } else if (loadPaused_ && e.value * 10 < config_.loadCeiling * 9) {
    loadPaused_ = false;
  }
}

// An instantiation asked again after its derived product's ticket (Effect::Kind::Instantiate or Retry, as first asked).
void Core::reinstantiate(Attempt& a, Effect::Kind kind) {
  a.req = next();
  Effect x;
  x.kind = kind;
  x.att = a.id;
  x.req = a.req;
  x.job = a.job;
  x.stream = a.stream;
  x.pos = a.pos;
  if (kind == Effect::Kind::Instantiate) {
    x.flag = a.cold;
    x.lastAsk = a.lastAsk && config_.mutation != Mutation::LastAskUnsaid;
    x.value = streams_[a.stream].positions[a.pos].learned;
    x.makes = streams_[a.stream].positions[a.pos].makes;
  }
  Pending pd;
  pd.att = a.id;
  pd.kind = kind;
  pending_[x.req] = pd;
  ++a.leases;
  emit(x);
}

void Core::onRoom(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) {
    earlyRoom_[e.req] = true;  // before its request's answer: kept for it (a stale one is never asked for)
    return;
  }
  const Pending pd = pit->second;
  if (pd.kind == Effect::Kind::Instantiate || pd.kind == Effect::Kind::Retry) {
    // A derived product's ticket: the waiting attempt instantiates again; a waiter whose attempt is gone has run.
    Attempt* a = attempt(pd.att);
    if (config_.mutation != Mutation::SkipSupersededRoomCount || (a && !a->reresolve)) --ticketWaiters_;
    pending_.erase(pit);
    if (a && a->death == Death::None && a->productWait == e.req && a->phase == Phase::Instantiating && !a->req) {
      // Asked again in the winner's turn, a non-winner would make its product in the room the winner's retry asks for.
      // It lets its walk go, as a superseded one does, and waits the turn out as any other candidate.
      const bool winner = isWinner(*a);
      if ((a->reresolve && config_.mutation != Mutation::KeepParkedProduct) ||
          (!winner && !mayTake(*a, Take::Product))) {
        restartSuperseded(*a, pd.kind, {}, a->productObstacle);
        return;
      }
      const bool device = a->productObstacle == Obstacle::Device;
      if (winner && (device || config_.mutation != Mutation::DerivedTicketNoTurn)) beginProducts(*a, device);
      a->productWait = {};
      a->productObstacle = Obstacle::None;
      a->productRequest = 0;
      reinstantiate(*a, pd.kind);
    }
    return;
  }
  if (pd.kind == Effect::Kind::Record) {
    pending_.erase(pit);
    if (config_.mutation == Mutation::ReleasedTicket) bindWake(0);
    if (Attempt* a = attempt(pd.att); a && a->death == Death::None) {
      Unit& u = a->rounds[pd.round].units[pd.unit];
      if (u.wait == Unit::Wait::Placement && u.req == e.req) {
        u.wait = Unit::Wait::None;
        // Protect only the interval from the ticket's call to the answer of the queued retry. Even
        // a standing Wait ends it: candidates then run under the cover rule, not behind a device gate.
        if (u.obstacle == Obstacle::Device && isWinner(*a) && config_.mutation != Mutation::DeviceTurnEndsAtRoom) {
          passLead();
          lead_.deviceTurn = a->id;
        }
        u.obstacle = Obstacle::None;
        // Still revocable if displaced between the wake and the actual retry.
        tally_.add(&CoreCounters::bindWakes);
      }
    }
    return;
  }
  if (pd.kind == Effect::Kind::Load) {
    if (!pd.roomWait) {
      earlyRoom_[e.req] = true;  // before the answer it belongs to
      return;
    }
    if (pd.onDevice) --ticketWaiters_;
    pending_.erase(pit);
    if (Attempt* a = attempt(pd.att); a && a->death == Death::None && a->loadWait == e.req) {
      // As an admission's: the turn is the winner's until its retry is answered.
      if (a->loadObstacle == Obstacle::Device && isWinner(*a) && config_.mutation != Mutation::DeviceTurnEndsAtRoom) {
        passLead();
        lead_.deviceTurn = a->id;
        a->loadAsk = true;
      }
      a->loadWait = Req{};
      a->noRoomAt = 0;
      a->loadObstacle = Obstacle::None;
      a->loadRequest = 0;
    }
    return;
  }
  if (pd.onDevice) --ticketWaiters_;
  Attempt* a = attempt(pd.att);
  if (!a || pd.round >= a->rounds.size() || pd.unit >= a->rounds[pd.round].units.size() ||
      a->rounds[pd.round].units[pd.unit].req != e.req) {
    pending_.erase(pit);  // a waiter of a round or request that is gone
    return;
  }
  Unit& u = a->rounds[pd.round].units[pd.unit];
  if (u.wait == Unit::Wait::Room) {
    // As a placement's: the turn is the winner's until its retry is answered.
    if (u.obstacle == Obstacle::Device && isWinner(*a) && a->death == Death::None &&
        config_.mutation != Mutation::DeviceTurnEndsAtRoom) {
      passLead();
      lead_.deviceTurn = a->id;
      u.deviceAsk = true;
    }
    u.wait = Unit::Wait::None;
    u.obstacle = Obstacle::None;
    u.requestBytes = 0;
    pending_.erase(pit);
  } else if (u.wait == Unit::Wait::Admit) {
    u.roomSeen = true;  // the waiter ran inside whenRoom, before admit's answer was processed
  } else {
    pending_.erase(pit);  // the waiter kept for an attempt that died while it waited: it has run
  }
}

void Core::onGrowAnswer(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  Attempt* a = attempt(pd.att);
  if (!a || pd.round >= a->rounds.size()) {
    pending_.erase(pit);
    return;
  }
  Unit& u = a->rounds[pd.round].units[pd.unit];
  auto applyGrow = [&](bool granted, bool never = false) {
    u.wait = Unit::Wait::None;
    pending_.erase(e.req);
    if (granted) {
      served(a->id);
      u.grownOk = true;
      u.granted = true;
      if (auto fit = frames_.find(u.frame); fit != frames_.end()) fit->second.bytes += u.spec.bytes;
    } else if (a->death == Death::None) {
      growthRefused(*a, pd.unit, never);
    }
  };
  if (a->death != Death::None) {
    if (e.answer != Answer::Wait || u.growDone) {
      u.wait = Unit::Wait::None;
      pending_.erase(e.req);
      if (e.answer == Answer::Granted || (u.growDone && *u.growDone))
        if (auto fit = frames_.find(u.frame); fit != frames_.end()) fit->second.bytes += u.spec.bytes;
    } else {
      u.wait = Unit::Wait::GrowDone;
    }
    maybeGone(*a);
    return;
  }
  if (e.answer == Answer::Granted) return applyGrow(true);
  if (e.answer == Answer::Never) return applyGrow(false, true);
  // Waiting. A done callback that ran before grow returned is its answer.
  if (u.growDone) {
    const bool g = *u.growDone;
    u.growDone.reset();
    if (config_.mutation == Mutation::GrowthBeforeReturnLost) {
      u.wait = Unit::Wait::GrowDone;  // the early answer is dropped: it waits for a done that never comes
      return;
    }
    return applyGrow(g);
  }
  u.wait = Unit::Wait::GrowDone;
  if (isWinner(*a)) {
    if (!winnerCover(*a, needOf(u)) && config_.mutation != Mutation::WinnerWaitsOnSelf) {
      growthRefused(*a, pd.unit);
    } else {
      maybeReclaim();
    }
  } else {
    markNoLoan(*a, pd.unit);
    unwindCold(*a);  // only the winner waits to grow (S4)
  }
}

void Core::onGrowDone(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  Attempt* a = attempt(pd.att);
  if (!a || pd.round >= a->rounds.size()) {
    pending_.erase(pit);
    return;
  }
  Unit& u = a->rounds[pd.round].units[pd.unit];
  if (u.wait == Unit::Wait::Grow) {
    u.growDone = e.flag;  // before grow's own answer was processed
    return;
  }
  if (u.wait != Unit::Wait::GrowDone) return;
  u.wait = Unit::Wait::None;
  pending_.erase(pit);
  if (e.flag) {
    if (auto fit = frames_.find(u.frame); fit != frames_.end()) fit->second.bytes += u.spec.bytes;
    served(a->id);
    if (a->death == Death::None) u.grownOk = u.granted = true;
  } else if (a->death == Death::None) {
    markNoLoan(*a, pd.unit);  // its growth refused
    unwindCold(*a);
  }
  if (a->death != Death::None) maybeGone(*a);
}

void Core::onPrepared(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  Attempt* a = attempt(pd.att);
  if (!a) return;
  if (a->leases) --a->leases;
  Unit& u = a->rounds[pd.round].units[pd.unit];
  u.preparing = false;
  if (a->death != Death::None) {
    releaseFrames(*a);
    maybeGone(*a);
    return;
  }
  if (e.refusal != Refusal::None) {
    // A refusal before recording: the product stays Empty; the claim is abandoned by name and its readers re-resolve.
    note(*a, StageNote::Stage::Prepare, pd.unit, false, e.text.empty() ? "refused before recording" : e.text);
    if (config_.mutation == Mutation::KeepClaimOnRefusal) a->claims.clear();
    cause(*a, Cause::RefusedBeforeRecord);
    if (refusedPast(*a)) return;
    tally_.add(&CoreCounters::cold);
    kill(*a, Death::Cold);
    return;
  }
  note(*a, StageNote::Stage::Prepare, pd.unit, true);
  u.prepared = true;
}

// A final answer about the warm frame is not an answer about its cold replacement.
bool Core::askOnceMore(Attempt& a) {
  if (a.lastAsk || (a.cold && config_.mutation == Mutation::JudgeFirstAsk)) return false;
  streams_[a.stream].positions[a.pos].lastAsk = true;
  refusedIn(a);
  cause(a, Cause::BindRefused);
  markNoLoan(a);
  unwindCold(a);
  return true;
}

void Core::placementFinal(Attempt& a, const std::string& text, Failure how) {
  if (askOnceMore(a)) return;
  cause(a, Cause::RecordTooLarge);
  tally_.job(a.job, &JobCounts::recordTooLarge);
  failJob(a, how, text.empty() ? "a placement was refused for good" : text);
}

void Core::onRecorded(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  Attempt* a = attempt(pd.att);
  if (e.refusal == Refusal::Bind && e.flag) {
    // A placement answered Wait whose ticket the layer keeps (Event::flag): its waiter is kept until it runs (onRoom),
    // whatever became of this attempt.
    Pending w = pd;
    w.roomWait = true;
    pending_[e.req] = w;
  }
  if (!a) return;
  if (a->leases) --a->leases;
  Unit& u = a->rounds[pd.round].units[pd.unit];
  u.recording = false;
  // The turn of another unit's admission may end here before its answer. Nothing is lost: that ask ran in the very step
  // its ticket was called, so the memory was the admission's, or refused again, before this event.
  if (lead_.deviceTurn == a->id && (e.refusal != Refusal::Bind || config_.mutation != Mutation::DeviceTurnUntilService))
    lead_.deviceTurn = 0;
  // A replacement product may itself have been refused. It made no recording and has no onDone.
  if (e.answer != Answer::Granted || e.refusal == Refusal::Skipped || e.refusal == Refusal::BeforeRecord) {
    if (auto f = frames_.find(u.frame); f != frames_.end() && f->second.recordings) --f->second.recordings;
    u.recLive = false;  // no recording was made
    liveDown(a->job);
  }
  if (e.refusal == Refusal::None) {
    served(a->id);
    u.kept = false;
    u.postponed = {};
    u.obstacle = Obstacle::None;
    u.requestBytes = 0;
    u.remake = false;
    u.recorded = true;
    tally_.staleOutcome(a->id, 1);
  }
  if (a->death != Death::None) {
    // A refusal met by work that lost its attempt meanwhile is pressure its job met all the same: counted once.
    if (e.refusal == Refusal::Bind || e.refusal == Refusal::HolderEnds) tally_.job(a->job, &JobCounts::bindRefusals);
    if (e.refusal == Refusal::BindBudget) tally_.job(a->job, &JobCounts::budgetRefusals);
    if (u.recorded && !u.dropped) dropUnit(*a, pd.round, pd.unit);
    releaseFrames(*a);
    maybeGone(*a);
    return;
  }
  switch (e.refusal) {
    case Refusal::None:
      note(*a, StageNote::Stage::Record, pd.unit, true);
      eachPublished(*a, u, [](Key, Claim& c) {
        if (c.state <= ClaimState::Admitted) c.state = ClaimState::Bound;
      });
      break;
    case Refusal::SourceLost:
      // Read ahead of its trust (Claim::early), and its maker failed before this was recorded.
      note(*a, StageNote::Stage::Record, pd.unit, false, "a product it reads failed");
      cause(*a, Cause::LostSource);
      tally_.add(&CoreCounters::cold);
      kill(*a, Death::Affected);
      break;
    case Refusal::BindNever:
      // Refused for good (the layer's Never: the device's final refusal, or larger than its budget can ever hold).
      note(*a, StageNote::Stage::Record, pd.unit, false, "placement refused for good");
      placementFinal(*a, e.text);
      break;
    case Refusal::LoansEnd:
      // Its own loans are the obstacle: redone at once without loans (the units it admitted replay with noLoan), not
      // counted toward the retry bound, waiting on nothing.
      note(*a, StageNote::Stage::Record, pd.unit, false, "own loans end");
      cause(*a, Cause::LoansEnd);
      markNoLoan(*a);
      unwindCold(*a);
      if (a->death == Death::None) kill(*a, Death::Cold);
      break;
    case Refusal::BindBudget:
      // The reservation's kind, after a grant (N2's named exception: a range of the frame returned between the dry run
      // and the record, so first fit placed differently): grown again at the shortfall it carries, at most 3 times a
      // unit, counted in the job's record and not toward the retry bound; past that, or with no grant before it, it
      // goes cold under the room rule as the physical kind does.
      tally_.job(a->job, &JobCounts::budgetRefusals);
      if ((e.obstacle == Obstacle::Frame ? isWinner(*a) : u.granted) && config_.mutation != Mutation::RegrowNever &&
          (u.regrows < 3 || config_.mutation == Mutation::RegrowUnbounded)) {
        ++u.regrows;
        tally_.add(&CoreCounters::regrows);
        tally_.job(a->job, &JobCounts::regrows);
        note(*a, StageNote::Stage::Record, pd.unit, false, "refused at record after a grant: grown again");
        if (e.obstacle == Obstacle::Frame) u.kept = true;
        u.refusedDone = true;
        u.grownOk = false;
        u.spec.bytes = std::max<std::uint64_t>(e.demand, 1);
        break;
      }
      [[fallthrough]];
    case Refusal::HolderEnds:
    case Refusal::Bind: {
      // The first call yields. The winner alone retries once immediately, on this same frame, then parks
      // only on a ticket from that retry. A non-winner dies cold and never registers a released ticket.
      const bool holderEnds = e.refusal == Refusal::HolderEnds;
      note(*a, StageNote::Stage::Record, pd.unit, false, holderEnds ? "a holder ends (scope stalled)" : "bind refused");
      tally_.add(&CoreCounters::bindRefusals);
      if (e.refusal != Refusal::BindBudget) tally_.job(a->job, &JobCounts::bindRefusals);  // a budget kind is counted above
      if (bindPending_.insert({a->stream, a->pos}).second && a->cls == Class::Edit) tally_.job(a->job, &JobCounts::bindBlocks);
      Position& p = streams_[a->stream].positions[a->pos];
      // Refused while the winner held the room: frames held by the winner or by its stream's earlier positions (still
      // returning), or an admission or growth the winner has asked for and not yet had answered (the layer may already
      // have placed it). It lost to the winner (S4's cover rule).
      if (const auto wh = winnerHead(); wh && !(a->stream == wh->first && a->pos == wh->second)) {
        holdOut(*a);  // on the device whether the winner holds a frame or not
        bool holds = false;
        for (const auto& [fid, f] : frames_)
          if (const Attempt* o = attempt(f.att);
              o && o->stream == wh->first &&
              (config_.mutation == Mutation::LostOnOwnStream || (o->id != a->id && o->pos <= wh->second)))
            holds = true;
        for (const auto& [id, h] : holds_)
          if (const Attempt* o = attempt(id); o && o->stream == wh->first && o->id != a->id && o->pos <= wh->second)
            holds = true;
        bool growthWaits = false;
        // The winner's asks the layer may already have placed (not room for the waiter), on the root and, for a unit on
        // the master class's child, on the child too; and what the winner holds on each.
        Charge heldC = charged(everyone, false), childHeldC = charged(everyone, true);
        std::uint64_t winnerRoot = 0, winnerChild = 0;
        if (const Attempt* w = attempt(winnerAttempt()); w && w->death == Death::None && !w->rounds.empty()) {
          for (const Unit& x : w->rounds.back().units)
            if (x.wait == Unit::Wait::Admit || x.wait == Unit::Wait::Grow) {
              holds = true;
              heldC.add(needOf(x), w->id), winnerRoot += x.spec.bytes;
              if (x.onChild) childHeldC.add(needOf(x), w->id), winnerChild += x.spec.bytes;
            }
          for (const auto& [fid, f] : frames_)
            if (f.att == w->id) winnerRoot += frameCharged(fid), winnerChild += f.child ? frameCharged(fid) : 0;
        }
        for (const auto& [id, o] : attempts_)
          for (const Unit& x : o.rounds.empty() ? std::vector<Unit>{} : o.rounds.back().units)
            growthWaits |= x.wait == Unit::Wait::Grow || x.wait == Unit::Wait::GrowDone;
        if (holds) {
          // Its own need, learned: the record needed more than its frame's charge and the room free then on the budget
          // that limits it (the master class's child for a frame charged there: the frame's own budget, a carried
          // frame's included). A growth waiting refuses placements whatever the room (the layer's chain), so then only
          // one more than its charge is learned.
          const auto fr = frames_.find(u.frame);
          const bool onChild = fr != frames_.end() ? fr->second.child : u.onChild;
          const std::uint64_t held = heldC.total();
          const std::uint64_t rootRoom = config_.frameLimit > held ? config_.frameLimit - held : 0;
          std::uint64_t childRoom = rootRoom;
          if (onChild) {
            const std::uint64_t childHeld = childHeldC.total();
            childRoom = masterLimit() > childHeld ? masterLimit() - childHeld : 0;
          }
          const bool byChild = onChild && childRoom < rootRoom;  // the budget whose room bounds it
          std::uint64_t room = 0;
          if (!growthWaits || config_.mutation == Mutation::LearnRootRoom)
            room = config_.mutation == Mutation::LearnRootRoom ? rootRoom : std::min(rootRoom, childRoom);
          const std::uint64_t fresh = frameCharged(u.frame) + room + 1;
          const std::uint64_t limit = byChild ? masterLimit() : config_.frameLimit;
          // Where the winner holds some of that budget, a need learned on it is never above its limit (the model's
          // cover-need check). Where it holds none there, a need above the limit is a frame that cannot fit on its own:
          // left to the impossible-request path, not learned.
          if (fresh > limit && (byChild ? winnerChild : winnerRoot) > 0) tally_.add(&CoreCounters::coverNeedsAbove);
          if (fresh <= limit || config_.mutation == Mutation::LearnRootRoom) {
            std::uint64_t& n = p.lostNeeds[unitRole(u)];
            n = std::max(n, fresh);
          }
          tally_.add(&CoreCounters::lossesAtBind);
          lostToWinner(*a);
        }
      }
      if (config_.mutation == Mutation::NonWinnerFinal && !isWinner(*a) && e.obstacle == Obstacle::Device) {
        failJob(*a, Failure::Impossible, "a non-winner judged its own device refusal");
        break;
      }
      if (config_.mutation == Mutation::CountFinal && isWinner(*a) && frames_.size() == 1) {
        // Restore the old judgement exactly here: release, wait for our own reclaim, readmit once,
        // then end by name even though an asynchronous free may still be pending.
        if (p.countedReplay) {
          failJob(*a, Failure::Impossible, "a recording refused again after one cold readmission");
        } else {
          p.countedReplay = true;
          selfUnwind(*a);
        }
        break;
      }
      if (e.refusal == Refusal::Bind && isWinner(*a) && config_.mutation != Mutation::BindAloneLoops &&
          !(e.passOpen && config_.mutation == Mutation::ColdOnPassOpen)) {
        // Yield carries no evidence forward. The frame, not the loop, remembers the gate lineage.
        if (u.kept && e.flag) {
          u.obstacle = e.obstacle;
          u.requestBytes = e.placementBytes;
        }
        u.kept = true;
        u.remake = e.passOpen;
        u.refusedDone = e.answer == Answer::Granted;  // the old onDone and Room can come in either order
        if (e.flag) {
          u.req = e.req;
          u.wait = Unit::Wait::Placement;
          reclaimDue_ = true;
          tally_.add(&CoreCounters::bindWaits);
          // Charge the postponement at the retry answer, not its reclaim: a Room may beat every
          // subsequent sample. Only revocation is due here; judgement still needs a fresh sample.
          if (u.obstacle == Obstacle::Device && u.postponed && u.postponed != e.req &&
              config_.mutation != Mutation::PostponeEveryFree) {
            u.postponed = {};
            poolFallback();
            if (a->death == Death::None) revokeDeviceHolders(*a);
          }
        }
        break;
      }
      cause(*a, holderEnds ? Cause::HolderEnds : Cause::BindRefused);
      if (!isWinner(*a)) {
        p.reclaimDeaf = p.reclaimWoke;
        p.reclaimWoke = false;
        // Keep the position's original age across an unsuccessful replay. Re-aging on every refusal lets two
        // positions alternate forever on each other's immediate release while an older head is still busy.
        if (!p.refused || config_.mutation == Mutation::ReAgeReplays) p.refused = a->id;
        p.bindWait = a->id;
        bindWaiting_.insert({a->stream, a->pos});
        tally_.add(&CoreCounters::bindWaits);
        if (config_.mutation == Mutation::ImmediateReplay) bindWake(0);
      }
      markNoLoan(*a, pd.unit);  // a placement refused at record
      unwindCold(*a);
      if (a->death == Death::None) kill(*a, Death::Cold);
      break;
    }
    case Refusal::Counted:
      note(*a, StageNote::Stage::Record, pd.unit, false, "refused, counted");
      cause(*a, Cause::BackendFault);
      readCount();
      failJob(*a, Failure::Incident, "a recording was refused: " + e.text);
      break;
    case Refusal::BeforeRecord:
    case Refusal::Skipped:
      note(*a, StageNote::Stage::Record, pd.unit, false, "refused before recording");
      if (config_.mutation == Mutation::KeepClaimOnRefusal) a->claims.clear();
      cause(*a, Cause::RefusedBeforeRecord);
      if (refusedPast(*a)) break;
      tally_.add(&CoreCounters::cold);
      kill(*a, Death::Cold);
      break;
  }
}

void Core::onSubmitted(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  std::set<AttemptId> seen;
  std::set<JobId> jobs;
  for (const Effect::Entry& en : pd.entries) {
    Attempt* a = attempt(en.att);
    if (!a) continue;
    if (seen.insert(a->id).second && a->leases) --a->leases;
    Unit& u = a->rounds[en.round].units[en.unit];
    u.submitting = false;
    if (!e.serial) {
      if (u.grant) ledger_.refund(u.grant);  // unused: refunded
      u.grant = Req{};
      // Never submitted: its recording is dropped (nothing of it ran).
      if (a->death != Death::None && u.recorded && !u.dropped) dropUnit(*a, en.round, en.unit);
      continue;
    }
    u.submitted = true;
    u.serial = e.serial;
    u.countBefore = e.value;
    if (u.grant) ledger_.bind(u.grant, e.serial);
    a->outstanding.insert(e.serial);
    a->serials.insert(e.serial);
    jobs.insert(a->job);
    if (config_.mutation == Mutation::PrepareWhileRunning) {
      Effect x;
      x.kind = Effect::Kind::Prepare;
      x.att = en.att, x.unit = en.unit, x.round = en.round;
      x.frame = u.frame;
      x.req = next();
      ++a->leases;
      emit(x);
    }
    // What it read of other frames was readable when it was admitted, so only its own frame can hold its readers back:
    // its verdict, that of a unit it comes after, and an earlier round's product.
    const auto& units = a->rounds[en.round].units;
    u.early = u.spec.unjudged || expectedToStand(*a);
    if (config_.mutation != Mutation::EarlyBehindJudged) {
      for (const std::uint32_t before : u.spec.after) u.early &= units[before].early;
      for (const auto& [key, gen] : a->ownReads) u.early &= readable(claims_.at(key), gen);
    }
    eachPublished(*a, u, [&](Key, Claim& c) {
      if (c.state <= ClaimState::Bound) c.state = ClaimState::Submitted, c.early = u.early;
    });
  }
  for (AttemptId id : seen)
    if (Attempt* a = attempt(id)) {
      if (!e.serial) liveDown(a->job);
      if (a->death != Death::None) {
        releaseFrames(*a);
        returnSurfaceIfIdle(*a);
        maybeGone(*a);
      } else if (!e.serial) {
        // The layer refused a submit the loop made: counted, so terminal (interim); or a stopped recording in its pack
        // made it give nothing (uncounted): submit again.
        if (e.refusal == Refusal::Counted) {
          readCount();
          cause(*a, Cause::BackendFault);
          failJob(*a, Failure::Incident, "a submission was refused: " + e.text);
        } else if (a->phase == Phase::Submitted) {
          a->phase = Phase::Recorded;
        }
      }
    }
  if (e.serial) {
    Submission& s = submission(e.serial);
    s.entries.insert(s.entries.end(), pd.entries.begin(), pd.entries.end());
    s.jobs.insert(jobs.begin(), jobs.end());
    for (Req c : e.copies) ledger_.bind(c, e.serial);
    carryCopies(e);
    if (pendingNext_) {
      // The pending incident rides it: its attempts are Affected from now, so its jobs stop before any later commit
      // check (S7); its completion reports it again uncounted.
      pendingNext_ = 0;
      for (JobId id : s.jobs)
          if (auto jit = jobs_.find(id); jit != jobs_.end() && !jit->second.finished)
            stopJob(jit->second, Failure::Incident, "the submission carrying a pending incident is its");
    }
  }
}

void Core::onSegmentDone(const Event& e) {
  Attempt* a = attempt(e.att);
  if (!a || e.round >= a->rounds.size() || e.unit >= a->rounds[e.round].units.size()) {
    if (e.errors) readCount();
    return;
  }
  Unit& u = a->rounds[e.round].units[e.unit];
  ++u.segsDone;
  if (e.outcome > u.outcome) u.outcome = e.outcome;
  u.errors += e.errors;
  u.retry |= e.retry && !(config_.mutation == Mutation::IgnoreRetry && !u.spec.producer);
  u.reject |= e.reject;
  u.demand = std::max(u.demand, e.demand);
  if (e.reject) learnHeld(*a, u);
  if (e.holdRefused) u.holdRefused = e.text.empty() ? "a readback hold was refused" : e.text;
  if (e.errors) readCount();
  if (config_.mutation == Mutation::TrustFromHook && e.outcome == Outcome::Completed && !e.retry &&
      u.segsDone == u.spec.segments)
    eachPublished(*a, u, [&](Key, Claim& c) {
      if (c.state == ClaimState::Trusted) return;
      c.state = ClaimState::Trusted;
      u.trusted = true;
      wakeWaiters(c);
    });
}

void Core::onRecordingDone(const Event& e) {
  Attempt* a = attempt(e.att);
  if (e.errors) readCount();
  if (!a || e.round >= a->rounds.size() || e.unit >= a->rounds[e.round].units.size()) return;
  Unit& u = a->rounds[e.round].units[e.unit];
  if (u.refusedDone) {
    // The onDone of a recording refused at record that the unit answers by growing again: not the unit's end.
    u.refusedDone = false;
    if (u.recLive) {
      u.recLive = false;
      liveDown(a->job);
    }
    if (auto fit = frames_.find(u.frame); fit != frames_.end() && fit->second.recordings) --fit->second.recordings;
    if (a->death != Death::None) maybeGone(*a);
    return;
  }
  u.done = true;
  if (e.outcome > u.outcome) u.outcome = e.outcome;
  u.errors += e.errors;
  if (u.outcome == Outcome::Completed && !u.reject) learnHeld(*a, u);
  if (u.recLive) {
    u.recLive = false;
    liveDown(a->job);
  }
  if (auto fit = frames_.find(u.frame); fit != frames_.end() && fit->second.recordings) --fit->second.recordings;
  if (a->death != Death::None) {
    maybeGone(*a);
    return;
  }
  if (a->phase == Phase::Submitted && a->outstanding.empty()) judge(*a);
}

// Of a shot, since a cut's first frames may need what no frame before them did.
void Core::learnHeld(const Attempt& a, const Unit& u) {
  if (u.spec.unjudged || u.spec.publishes.empty()) return;
  Stream::Held& h = streams_[a.stream].held[shotOf(turnOf(a.stream, a.pos))];
  if (u.reject) h = {.inARow = 0, .overflowed = true};
  else h.inARow = std::min(h.inARow + 1, h.overflowed ? config_.standsAfterOverflow : config_.standsAfter);
}

bool Core::expectedToStand(const Attempt& a) const {
  const Stream& st = streams_[a.stream];
  const auto h = st.held.find(shotOf(turnOf(a.stream, a.pos)));
  const Stream::Held held = h == st.held.end() ? Stream::Held{} : h->second;
  return held.inARow >= (held.overflowed && config_.mutation != Mutation::AfterOneClean ? config_.standsAfterOverflow
                                                                                          : config_.standsAfter);
}

void Core::onSerialFinal(const Event& e) {
  ledger_.retire(e.serial);
  flushOut_ = false;
  if (e.errors) readCount();
  auto sit = submissions_.find(e.serial);
  if (sit == submissions_.end()) return;
  Submission& s = sit->second;
  s.final = true;
  unfinished_.erase(e.serial);
  s.outcome = e.outcome;
  s.errors = e.errors;
  // Copies it carried: published once it completed clean, trusted by the count interval (S10).
  for (const RangeId rid : std::vector(openRanges_.begin(), openRanges_.end())) {
    Range& r = ranges_.at(rid);
    if (r.state != Range::State::Carried || r.carrier != e.serial) continue;
    if (config_.mutation != Mutation::StagingKeptAfterCarrier) residentHeld_ -= std::exchange(r.staging, 0);
    roomChanged();
    // As the layer settles a copy: by the errors counted, and never by a rejection, which is about a unit (gpu.h, Staged).
    const bool clean = !e.errors && (e.outcome == Outcome::Completed || config_.mutation != Mutation::CopyLostToRejection);
    if (clean && config_.settlement != Settlement::Final) {
      rangeState(r, Range::State::Published, config_.mutation == Mutation::RangeTrustedEarly);
      Effect m;
      m.kind = Effect::Kind::MarkTrust;
      m.req = next();
      m.range = rid;
      Pending p;
      p.kind = Effect::Kind::MarkTrust;
      p.range = rid;
      pending_[m.req] = p;
      emit(m);
      continue;
    }
    if (clean) rangeState(r, Range::State::Published, true);
    else failRange(r);
    settleReaders(r);
  }
  const bool rejectedClean = e.outcome != Outcome::Completed && e.errors == 0;
  std::set<AttemptId> rejecting;  // whose units were rejected in it: verdicts of dead attempts too
  if (rejectedClean)
    for (const Effect::Entry& en : s.entries)
      if (const Attempt* a = attempt(en.att); a && a->rounds[en.round].units[en.unit].reject) rejecting.insert(en.att);
  std::set<AttemptId> seen;
  for (const Effect::Entry& en : s.entries) {
    if (!seen.insert(en.att).second) continue;
    Attempt* a = attempt(en.att);
    if (!a) continue;
    a->outstanding.erase(e.serial);
    liveDown(a->job);
    if (a->death == Death::None || config_.mutation == Mutation::GpuDoneOfDead)
      prec(*a).gpuDoneNs = e.ns;  // the GPU queue's completion, apart from the sink's
    if (a->death != Death::None) returnSurfaceIfIdle(*a);  // finished in a serial, never given
    if (a->death != Death::None) {
      maybeGone(*a);
      continue;
    }
    if (rejectedClean) {
      // A pack's rejection with no incident: every attempt with work in it is Affected (cold, without the pack), and its
      // outputs are quarantined (S7). Only the one attempt whose units alone were rejected keeps its frames for a retry.
      // An overflow private to its frame rejects nothing, so with it alone something else ended the submission.
      bool ownReject = rejecting.size() == 1 && rejecting.contains(a->id);
      if (config_.mutation == Mutation::RetryHidesRejection)
        for (const Effect::Entry& x : s.entries)
          if (x.att == a->id) ownReject |= a->rounds[x.round].units[x.unit].reject || a->rounds[x.round].units[x.unit].retry;
      if (!ownReject && !config_.keepCleanPackSegments && config_.mutation != Mutation::CommitAfterPackRejection &&
          config_.mutation != Mutation::LostCommits) {
        if (rejecting.empty() && config_.mutation != Mutation::LostTeachesAlone) {
          // Nothing of it was rejected: what one of its frames read was, or will never run.
          cause(*a, Cause::LostSource);
          tally_.add(&CoreCounters::cold);
          kill(*a, Death::Affected);
          continue;
        }
        // Alone from now on, so one that overflowed too does so again with nobody beside it, and may retry: only a retry
        // teaches the engine a size, or ends the job of a frame no size helps.
        streams_[a->stream].positions[a->pos].alone = config_.mutation != Mutation::PackedAgain;
        cause(*a, Cause::PackRejection);
        tally_.add(&CoreCounters::cold);
        kill(*a, Death::Affected);
        continue;
      }
    }
    if (a->phase == Phase::Submitted && a->outstanding.empty()) {
      bool done = true;
      for (const Unit& u : round(*a).units) done &= u.done || !u.submitted;
      if (done) judge(*a);
    }
  }
}

void Core::judge(Attempt& a) {
  Round& r = round(a);
  for (const Unit& u : r.units)
    if (!u.done) return;
  std::uint64_t errors = 0;
  bool failed = false, retry = false, reject = false;
  for (const Unit& u : r.units) {
    errors += u.errors;
    failed |= u.outcome != Outcome::Completed;
    retry |= u.retry;
    reject |= u.reject;
  }
  for (Serial s : a.serials)
    if (auto it = submissions_.find(s); it != submissions_.end()) {
      errors += it->second.errors;
      const bool rejection = it->second.outcome != Outcome::Completed && it->second.errors == 0;
      // One of an earlier round was ended by this attempt's own rejection, which this round answers: any other sent the
      // attempt cold as it ended (onSerialFinal). What this round reads of that one is what its frame kept, from segments
      // that completed before the rejected one (graph::cutoff; a rejection doesn't reach back). A product it reads, its
      // own or another's, is trusted before the commit (finalCheck).
      const bool earlier = std::ranges::none_of(r.units, [&](const Unit& u) { return u.serial == s; });
      if (rejection && earlier && config_.mutation != Mutation::RetryLostToEarlierRound) continue;
      if (!(rejection && (config_.keepCleanPackSegments || config_.mutation == Mutation::CommitAfterPackRejection)))
        failed |= it->second.outcome != Outcome::Completed && !(retry || reject);
    }
  if (errors) {
    // Interim (S8): every counted error is terminal for the jobs it is attributed to.
    cause(a, Cause::BackendFault);
    readCount();
    failJob(a, Failure::Incident, "a counted error reached its submission");
    return;
  }
  // A readback hold refused in the hook (S4): a room condition, never a count toward the retry bound. Its chunk was lent
  // beyond the frame's charge, and a warm retry would keep that chunk, so the position goes cold once, with the unit
  // admitted without a loan until the position commits. Refused in an attempt admitted without one, the job ends.
  if (!failed)
    for (const Unit& u : r.units) {
      if (u.holdRefused.empty()) continue;
      const auto fit = frames_.find(u.frame);
      if (fit == frames_.end() || fit->second.noLoan) {
        failJob(a, Failure::HoldRefused,
                "a readback hold was refused in an attempt admitted without loans: " + u.holdRefused);
        return;
      }
      if (config_.mutation != Mutation::HoldMayBorrow)
        streams_[a.stream].positions[a.pos].holdNoLoan.insert(unitRole(u));
      for (std::uint32_t i = 0; i < r.units.size(); ++i)
        if (r.units[i].demand) a.demands[i] = std::max(a.demands[i], r.units[i].demand);
      askTrust(a, std::uint32_t(a.rounds.size() - 1));  // its clean producers stand
      cause(a, Cause::HoldRefused);
      unwindCold(a);
      return;
    }
  if (retry || reject) {
    if (++a.retries > config_.retryLimit * streams_[a.stream].positions[a.pos].pictures) {
      failJob(a, Failure::RetryLimit, "a frame retried past its bound");
      return;
    }
    tally_.add(&CoreCounters::retries);
    for (std::uint32_t i = 0; i < r.units.size(); ++i) {
      const Unit& u = r.units[i];
      if (u.demand) a.demands[i] = std::max(a.demands[i], u.demand);
      if (u.reject && config_.mutation != Mutation::RejectedReadAgain)
        eachPublished(a, u, [&](Key key, Claim& c) {
          pass(key, c, ClaimState::Failed);
          wakeWaiters(c);
        });
    }
    Position& p = streams_[a.stream].positions[a.pos];
    for (const auto& [u, d] : a.demands) p.learned = std::max(p.learned, d);
    // Its clean producers stand: the retry reads them (resolve answers Read to their own producer), so their trust is
    // asked now, not only when a last round ends final.
    askTrust(a, std::uint32_t(a.rounds.size() - 1));
    // A producer quarantined with its submission (a pack's rejection) is not trusted: its generation fails, its readers
    // re-resolve, and the retry produces it again (resolve claims a new generation). A clean one that was not asked for,
    // since something its frame read is not trusted yet, stands: it is asked for as that is (askWaitingTrust).
    for (const Unit& u : r.units)
      if (!u.trusted && !u.trustAsked && !cleanUnit(u) && config_.mutation != Mutation::RejectedReadAgain)
        eachPublished(a, u, [&](Key key, Claim& c) {
          if (c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) return;
          pass(key, c, ClaimState::Failed);
          wakeWaiters(c);
        });
    a.phase = Phase::Instantiating;
    a.req = next();
    Effect x;
    x.kind = Effect::Kind::Retry;
    x.att = a.id;
    x.req = a.req;
    x.job = a.job;
    x.stream = a.stream;
    x.pos = a.pos;
    Pending pd;
    pd.att = a.id;
    pd.kind = Effect::Kind::Retry;
    pending_[x.req] = pd;
    ++a.leases;
    emit(x);
    return;
  }
  if (failed && config_.mutation != Mutation::LostCommits) {
    // Invalidated with no incident: a source failed or will never run.
    cause(a, Cause::LostSource);
    tally_.add(&CoreCounters::cold);
    kill(a, Death::Affected);
    return;
  }
  // Final. Frames whose work is done go back (an output's hold is apart); producers' trust reads are taken.
  a.phase = Phase::Final;
  streams_[a.stream].positions[a.pos].shown = true;
  for (const Round& rr : a.rounds)
    for (const Unit& u : rr.units)
      if (u.frame)
        if (auto fit = frames_.find(u.frame); fit != frames_.end() && !fit->second.releasing) {
          fit->second.releasing = true;
          Effect rel;
          rel.kind = Effect::Kind::Release;
          rel.att = a.id;
          rel.frame = u.frame;
          emit(rel);
        }
  finalCheck(a);
}

// A serial that ended Completed with no counted error; with keep_clean_pack_segments, a rejection with no incident
// keeps its clean segments (S7).
bool Core::serialClean(Serial s) const {
  const auto it = submissions_.find(s);
  if (it == submissions_.end() || !it->second.final) return false;
  if (it->second.errors) return false;
  return it->second.outcome == Outcome::Completed || config_.keepCleanPackSegments;
}

// Its submission ended clean too: one that a pack's rejection ended is quarantined.
bool Core::cleanUnit(const Unit& u) const {
  return u.done && u.outcome == Outcome::Completed && !u.retry && !u.reject && !u.errors && serialClean(u.serial);
}

// Ask trust for the clean producer units of round `ri` (S10): the count interval under interim settlement; at once
// under final settlement, whose outcome is final.
void Core::askTrust(Attempt& a, std::uint32_t ri) {
  // Trust runs along the chain in order: what it made of another frame's product is trusted after that one is. A retry may
  // read what another frame made of this round's, so what only the retry reads isn't waited for: each would wait for the other.
  Round& r = a.rounds[ri];
  if (config_.mutation != Mutation::TrustAheadOfSource)
    for (const auto& [key, gen] : std::span(a.reads).first(config_.mutation == Mutation::TrustByLaterReads ? a.reads.size() : r.reads))
      if (const Claim& c = claims_.at(key); c.gen != gen || c.state != ClaimState::Trusted) return;
  for (std::uint32_t i = 0; i < r.units.size(); ++i) {
    Unit& u = r.units[i];
    if (u.spec.publishes.empty() || u.trusted || u.trustAsked) continue;
    if (!cleanUnit(u)) continue;
    if (config_.settlement == Settlement::Final) {
      // Its outcome is final at its final completion: nothing counted later lands in it (S10 under final settlement).
      u.trusted = true;
      eachPublished(a, u, [&](Key, Claim& c) {
        if (c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) return;
        c.state = ClaimState::Trusted;
        wakeWaiters(c);
      });
      continue;
    }
    u.trustAsked = true;
    u.trustReq = next();
    Effect m;
    m.kind = Effect::Kind::MarkTrust;
    m.req = u.trustReq;
    m.att = a.id;
    m.unit = i;
    m.round = ri;
    Pending pd;
    pd.att = a.id;
    pd.unit = i;
    pd.round = m.round;
    pd.kind = Effect::Kind::MarkTrust;
    pending_[m.req] = pd;
    emit(m);
  }
}

void Core::finalCheck(Attempt& a) {
  if (a.phase != Phase::Final || a.death != Death::None) return;
  if (a.sourcesLost) {
    cause(a, Cause::LostSource);
    tally_.add(&CoreCounters::cold);
    kill(a, Death::Affected);
    return;
  }
  bool waits = false;
  for (const auto& [key, gen] : a.reads) {
    const Claim& c = claims_.at(key);
    if ((c.gen == gen && c.state == ClaimState::Trusted) || config_.mutation == Mutation::LostCommits) continue;
    if (config_.mutation == Mutation::ReadBeforeTrust && c.gen == gen && c.state != ClaimState::Failed &&
        c.state != ClaimState::Abandoned)
      continue;
    if (!readable(c, gen)) {
      cause(a, Cause::LostSource);
      kill(a, Death::Affected);
      return;
    }
    waits = true;  // its maker is submitted, so this ends without anything the winner must do
  }
  if (waits) return;
  for (std::uint32_t r = 0; r < a.rounds.size(); ++r) askTrust(a, r);  // what was not asked while a read was not trusted
  for (const Unit& u : round(a).units)
    if (!u.spec.publishes.empty() && !u.trusted) return;
  for (const auto& [key, gen] : a.ownReads) {
    const Claim& c = claims_.at(key);
    if (c.gen != gen || c.state != ClaimState::Trusted) {
      if (c.gen != gen || c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) {
        cause(a, Cause::LostSource);
        kill(a, Death::Affected);
      }
      return;
    }
  }
  if (a.pinned && sets_.at(streams_[a.stream].positions[a.pos].set).untrusted) return;
  if (streams_[a.stream].makesFor) return made(a);
  ++returnsEpoch_;
  a.phase = Phase::Eligible;
  if (config_.mutation != Mutation::PinSetUntilCommit) unpin(a);  // nothing of it reads them any more
  a.holdsOutput = true;
  if (ticketWaiters_) reclaimDue_ = true;
}

void Core::onTrustCount(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  if (pd.range) {
    auto rit = ranges_.find(pd.range);
    if (rit == ranges_.end()) return;
    Range& r = rit->second;
    if (e.value == r.countBefore) {
      rangeState(r, Range::State::Published, true);
    } else {
      tally_.add(&CoreCounters::trustWithheld);
      failRange(r);
    }
    settleReaders(r);
    return;
  }
  Attempt* a = attempt(pd.att);
  if (!a || pd.round >= a->rounds.size()) return;
  Unit& u = a->rounds[pd.round].units[pd.unit];
  const bool clean = e.value == u.countBefore;
  eachPublished(*a, u, [&](Key key, Claim& c) {
    if (clean && c.state != ClaimState::Failed && c.state != ClaimState::Abandoned) {
      c.state = ClaimState::Trusted;
      u.trusted = true;
    } else if (!clean) {
      tally_.add(&CoreCounters::trustWithheld);
      pass(key, c, ClaimState::Failed);  // retired: losing a valid hit is safe
    }
    wakeWaiters(c);
  });
  if (a->death != Death::None) return;
  if (!clean) {
    cause(*a, Cause::LostSource);
    tally_.add(&CoreCounters::cold);
    kill(*a, Death::Affected);
    return;
  }
  finalCheck(*a);
}

// The count changed: attribute it (S7). Before N2's incident record lands nothing is classified, so the loop fails
// closed: every job live since the count was last read stops; a change with nothing live over that whole interval is an
// unscoped idle incident, settled at once (the next non-mark submission carries it, and its completion reports it).
void Core::onCountRead(const Event& e) {
  countAsked_ = false;
  if (e.value <= attributed_) {
    if (e.value == attributed_ && e.tag > attributedTag_) attributedTag_ = e.tag;  // read unchanged
    return;
  }
  if (config_.settlement == Settlement::Final && e.incidents.size() == e.value - attributed_) {
    attributeNotes(e);
    return;
  }
  attributeInterim(e.value, e.tag);  // interim, or a read that names fewer incidents than were counted: fail closed
}

// Final settlement: each incident affects what it names (S7, S8): a recording's attempt; every attempt with work in the
// serials it was counted against; or, counted with nothing outstanding, the next non-mark submission, which carries it.
// Every incident is terminal for the jobs it reaches (no timeout is classified here).
void Core::attributeNotes(const Event& e) {
  for (const IncidentNote& n : e.incidents) {
    std::set<JobId> reach;
    if (n.recording)
      if (const Attempt* a = attempt(n.recording)) reach.insert(a->job);
    for (Serial s : n.serials)
      if (auto it = submissions_.find(s); it != submissions_.end()) reach.insert(it->second.jobs.begin(), it->second.jobs.end());
    if (n.pendingNext) {
      ++pendingNext_;
      ++pendingGen_;
      tally_.add(&CoreCounters::idleSettled);
    }
    for (JobId id : reach) {
      auto jit = jobs_.find(id);
      if (jit == jobs_.end() || jit->second.finished) continue;
      stopJob(jit->second, Failure::Incident, "an incident was counted against its work");
    }
  }
  attributed_ = e.value;
  attributedTag_ = e.tag;
  Effect a;
  a.kind = Effect::Kind::Attribute;
  a.value = attributed_;
  emit(a);
}

// The seam N2's incident record replaces (Device::errors(sinceId), attribution by id, pendingNext on an incident, a
// gap marker failing closed). Until then the loop cannot classify a change of the count, so it fails closed.
void Core::attributeInterim(std::uint64_t count, std::uint64_t tag) {
  Event e;
  e.value = count;
  e.tag = tag;
  std::vector<JobId> suspects;
  for (auto& [id, j] : jobs_)
    if (j.live > 0 || j.lastLive.atOrAfter(attributedTag_)) suspects.push_back(id);
  if (suspects.empty() || config_.mutation == Mutation::SettleWhileLive) {
    pendingNext_ += e.value - attributed_;
    ++pendingGen_;
    tally_.add(&CoreCounters::idleSettled);
  } else {
    for (JobId id : suspects) {
      Job& j = jobs_.at(id);
      if (j.finished) continue;
      tally_.add(&CoreCounters::failClosedStops);
      stopJob(j, Failure::Incident, "an error was counted while it was live (attributed failing closed)");
    }
  }
  attributed_ = e.value;
  attributedTag_ = e.tag;
  Effect a;
  a.kind = Effect::Kind::Attribute;
  a.value = attributed_;
  emit(a);
}

void Core::onCommitted(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  Stream& st = streams_[pd.stream];
  st.committing = false;
  Attempt* a = attempt(pd.att);
  if (a) a->commitReq = Req{};
  Position& p = st.positions[a ? a->pos : e.pos];
  const std::uint32_t pos = a ? a->pos : e.pos;
  if (e.commit == CommitResult::Done && e.value == attributed_ && e.tag > attributedTag_)
    attributedTag_ = e.tag;  // the check read the count unchanged: the interval to attribute starts there
  if (e.commit == CommitResult::Done) {
    // The commit won: irrevocable. The position is committed; any newer attempt of it is superseded. A cancel that came
    // while it was in flight lost (its check is the commit's linearisation point): the record counts it.
    if (a && a->cancelAsked) {
      tally_.add(&CoreCounters::cancelsLostToCommit);
      tally_.job(a->job, &JobCounts::cancelsLostToCommit);
    }
    if (!p.committed) ++st.committed;
    p.committed = true;
    unnameSet(pd.stream, pos);
    p.wants.clear();
    p.holdNoLoan.clear();
    others_.erase({pd.stream, pos});
    if (config_.mutation == Mutation::HoldForgottenAtCommit) holds_.erase(pd.att);
    bindPending_.erase({pd.stream, pos});
    PositionRecord& pr = posRecords_[positionKey(st.job, st.index, pos)];
    pr.end = End::Committed;
    pr.by = pd.att;
    pr.commitNs = e.ns;
    tally_.add(&CoreCounters::commits);
    if (p.current && p.current != pd.att)
      if (Attempt* b = attempt(p.current)) {
        cause(*b, Cause::Superseded);
        kill(*b, Death::Superseded);
      }
    p.current = pd.att;
    while (st.head < st.positions.size() && st.positions[st.head].committed) ++st.head;
    orderStands_ = false;
    if (a) {
      a->phase = Phase::Committed;
      a->holdsOutput = false;  // the sink holds it now; a surface is the consumer's
      if (a->surface >= 0) {
        st.surfaces[a->surface] = Stream::Surf::Consumer;
        st.surfaceOwner[a->surface] = 0;
        a->surface = -1;
      }
      maybeGone(*a);
    }
    return;
  }
  if (e.commit == CommitResult::Gate) {
    tally_.add(&CoreCounters::freezes);
    Event c;
    c.kind = Event::Kind::CountRead;
    c.value = e.value;
    c.tag = e.tag;
    onCountRead(c);
  } else {
    tally_.add(&CoreCounters::staleCommits);
  }
  // It lost. A stop or a cancel that left it to this answer ends it now (no re-arm: commitHeads serves no stopped job,
  // and a cancelled attempt does not commit), and a stopped job's position as the stop ends it.
  auto jit = jobs_.find(st.job);
  if (jit != jobs_.end() && jit->second.stopped && config_.mutation != Mutation::StopLeavesRefusedOpen)
    stopEnds(jit->second, pd.stream, pos);
  if (!a) return;
  if (a->death == Death::None && a->cancelAsked) {
    cause(*a, Cause::Cancelled);
    kill(*a, Death::Cancelled);
  } else if (a->death == Death::None && jit != jobs_.end() && jit->second.stopped &&
             config_.mutation != Mutation::StopRefusalUnstamped) {
    stopEnds(jit->second, *a);
  }
  if (a->death != Death::None || e.commit != CommitResult::Gate) {
    // It lost: what it held for the commit goes now.
    if (a->death == Death::None) kill(*a, Death::Superseded);
    discardHold(*a);
    if (a->surface >= 0) {
      Effect r;
      r.kind = Effect::Kind::ReturnSurface;
      r.stream = a->stream;
      r.value = std::uint64_t(a->surface);
      emit(r);
      st.surfaces[a->surface] = Stream::Surf::Free;
      st.surfaceOwner[a->surface] = 0;
      a->surface = -1;
    }
    maybeGone(*a);
    return;
  }
  a->phase = Phase::Eligible;  // the gate was closed: commit again once attributed (if the job still runs)
}

void Core::onDelivered(const Event& e) {
  const auto ait = attRecords_.find(e.att);
  if (ait == attRecords_.end()) return;
  const AttemptRecord& r = ait->second;
  const auto it = posRecords_.find(positionKey(r.job, r.stream, r.pos));
  if (it == posRecords_.end() || it->second.by != e.att || it->second.end != End::Committed) return;
  if (config_.mutation == Mutation::LostDeliveredOnStop && jobs_.at(r.job).stopped) return;
  it->second.end = End::Delivered;
  it->second.sinkDoneNs = e.ns;
}

void Core::onSurfaceReleased(const Event& e) {
  if (e.stream >= streams_.size()) return;
  Stream& st = streams_[e.stream];
  if (e.value < st.surfaces.size() && st.surfaces[e.value] == Stream::Surf::Consumer)
    st.surfaces[e.value] = Stream::Surf::Free;
}

void Core::onDrainAnswer(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  Stream& st = streams_[pd.stream];
  st.draining = false;
  // A failure only while the consumer still holds every surface: a drain that found nothing because the consumer
  // released on its own meanwhile (or a dead attempt's surface came back) is no failure, and a later need drains again.
  bool allConsumer = true;
  for (auto s : st.surfaces) allConsumer &= s == Stream::Surf::Consumer;
  if (!e.flag && allConsumer) failJob(jobs_.at(st.job), Failure::DrainFailed, "the sink's consumer released nothing under an active drain");
}

void Core::onFinished(const Event& e) {
  if (e.stream < streams_.size()) finished(e.stream);
}

void Core::finished(std::uint32_t stream) {
  Stream& st = streams_[stream];
  st.finishing = false;
  st.finished = true;
  openStreams_.erase(stream);
  Job& j = jobs_.at(st.job);
  bool all = true;
  for (std::uint32_t s : j.streams) all &= streams_[s].finished;
  j.finished = all;
  if (all) openJobs_.erase(st.job);
}

void Core::onReleased(const Event& e) {
  auto fit = frames_.find(e.frame);
  if (fit == frames_.end()) return;
  const AttemptId owner = fit->second.att;
  const bool child = fit->second.child;
  frames_.erase(fit);
  Attempt* a = attempt(owner);
  // The chunks its output's holds keep outlive the frame: from here they are counted as the attempt's, where the
  // frame's own figure counted them until now (S4), and until their drop is reported (HoldReleased).
  if (a && e.value && config_.mutation != Mutation::HoldUncounted) {
    HoldRec& h = holds_[owner];
    h.frames[e.frame] = HoldRec::Of{e.value, child};
    if (a->death != Death::None && !a->commitReq) {  // it died before its frame was back
      h.discarding = false;
      discardHold(*a);
    }
  }
  if (a) maybeGone(*a);
}

void Core::onHoldReleased(const Event& e) {
  if (auto it = holds_.find(e.att); it != holds_.end()) {
    it->second.frames.erase(e.frame);
    if (it->second.frames.empty()) holds_.erase(it);
  }
  if (Attempt* a = attempt(e.att)) maybeGone(*a);
}

void Core::onRevoke(const Event& e) {
  if (Attempt* a = attempt(e.att); a && revocableAttempt(*a)) {
    cause(*a, Cause::Revoked);
    kill(*a, Death::Revoked);
  }
}

void Core::onCancelAttempt(const Event& e) {
  if (Attempt* a = attempt(e.att); a && a->death == Death::None && a->phase != Phase::Committed) {
    // Its job has stopped (only an attempt whose commit is in flight outlives the stop): the stop came first and its
    // commit's answer ends it as the stop does. A cancel taken before the stop stays pending (stopEnds honours it).
    if (auto jit = jobs_.find(a->job); jit != jobs_.end() && jit->second.stopped) return;
    // Its commit is in flight and cannot be recalled: the cancel's guard goes out now, so a check not yet run refuses,
    // and the answer decides (onCommitted: Done delivers it and counts the cancel as lost; any other ends it Cancelled).
    if (a->commitReq && config_.mutation != Mutation::CancelKillsCommitting) {
      if (!a->cancelAsked) guard(*a, true);
      a->cancelAsked = true;
      return;
    }
    cause(*a, Cause::Cancelled);
    kill(*a, Death::Cancelled);
  }
}

// ---- Residency (NX9) ------------------------------------------------------------------------------------------

void Core::rangeState(Range& r, Range::State s, bool trusted) {
  using S = Range::State;
  const auto count = [&](std::uint32_t one) {  // 1, or its negative
    for (const SetId id : r.sets) {
      Set& c = sets_.at(id);
      if (!r.there()) c.missing += one;
      if (r.there() && !r.trusted) c.untrusted += one;
      if (r.state == S::Failed) c.failed += one;
      if (r.state == S::Absent) c.absent = one == 1 ? c.absent + r.need.bytes : c.absent - r.need.bytes;
      if (r.settled()) c.settled = one == 1 ? c.settled + r.need.bytes : c.settled - r.need.bytes;
    }
    if (r.settled() && r.sets.empty()) idleSettled_ = one == 1 ? idleSettled_ + r.need.bytes : idleSettled_ - r.need.bytes;
  };
  count(~0u);
  if (r.state == S::Absent && s != S::Absent) residentHeld_ += r.need.bytes;
  if (r.state != S::Absent && s == S::Absent) residentHeld_ -= r.need.bytes + std::exchange(r.staging, 0);
  if ((r.state == S::Absent) != (s == S::Absent) || (s == S::Published && trusted)) roomChanged();
  r.state = s;
  r.trusted = trusted;
  count(1);
  const bool settled = s == S::Absent || s == S::Loading || (s == S::Published && trusted);
  if (settled && config_.mutation != Mutation::SettledRangeStaysOpen) openRanges_.erase(r.need.id);
  else openRanges_.insert(r.need.id);
}

// A described position names its set until it is committed or stopped.
void Core::nameSet(std::uint32_t stream, std::uint32_t pos, const std::shared_ptr<const RangeSet>& of) {
  streams_[stream].positions[pos].set = of->id;
  const auto [it, fresh] = sets_.try_emplace(of->id);
  Set& s = it->second;
  s.named.insert({stream, pos});
  if (!fresh) return;
  s.of = of;
  if (const auto was = std::ranges::find(idle_, of->id, &IdleSet::id); was != idle_.end()) {
    idleEntries_ -= was->left.size();
    idle_.erase(was);
  }
  for (const RangeNeed& n : of->needs) {
    Range& r = ranges_[n.id];
    if (!r.need.id) r.need = n;
    if (r.settled()) {
      s.settled += n.bytes;
      if (r.sets.empty()) idleSettled_ -= n.bytes;
    }
    r.sets.push_back(of->id);
    s.bytes += n.bytes;
    s.missing += !r.there();
    s.untrusted += r.there() && !r.trusted;
    s.failed += r.state == Range::State::Failed;
    if (r.state == Range::State::Absent) s.absent += n.bytes;
    else tally_.add(&CoreCounters::rangeHits);
  }
}

void Core::unnameSet(std::uint32_t stream, std::uint32_t pos) {
  roomChanged();
  const SetId id = streams_[stream].positions[pos].set;
  const auto it = sets_.find(id);
  if (it == sets_.end() || !it->second.named.erase({stream, pos})) return;
  maybeIdle(id);
}

void Core::pin(Attempt& a) {
  if (std::exchange(a.pinned, true)) return;
  ++sets_.at(streams_[a.stream].positions[a.pos].set).pins;
}

void Core::unpin(Attempt& a) {
  if (!std::exchange(a.pinned, false)) return;
  const SetId id = streams_[a.stream].positions[a.pos].set;
  if (!--sets_.at(id).pins) roomChanged();
  maybeIdle(id);
}

// A set in no use leaves, and what it has there is listed for eviction as last used now.
void Core::maybeIdle(SetId id) {
  const auto it = sets_.find(id);
  if (!it->second.named.empty() || it->second.pins) return;
  const std::shared_ptr<const RangeSet> of = it->second.of;
  const bool taken = it->second.taken;
  sets_.erase(it);
  IdleSet idle{id, {}};
  for (const RangeNeed& n : of->needs) {
    const auto rit = ranges_.find(n.id);
    Range& r = rit->second;
    std::erase(r.sets, id);
    if (r.sets.empty() && r.settled()) idleSettled_ += n.bytes;
    r.used |= taken;
    if (r.state != Range::State::Absent) {
      r.idleIn = id;
      idle.left.push_back(n.id);
    } else if (r.sets.empty()) {
      ranges_.erase(rit);
    }
  }
  if (idle.left.empty()) return;
  idleEntries_ += idle.left.size();
  idle_.push_back(std::move(idle));
  // Jobs that differ in a few meshes each list them all: past a bound, a range stays with its latest set alone.
  if (idleEntries_ > 4 * ranges_.size() + 64) compactIdle();
}

// Not once it went, or came to use again: the set that lets it go next lists it anew.
bool Core::listedIn(const IdleSet& i, RangeId id) const {
  const auto it = ranges_.find(id);
  return it != ranges_.end() && it->second.idleIn == i.id && it->second.sets.empty();
}

void Core::compactIdle() {
  idleEntries_ = 0;
  for (IdleSet& i : idle_) {
    std::erase_if(i.left, [&](RangeId rid) { return !listedIn(i, rid); });
    idleEntries_ += i.left.size();
  }
  std::erase_if(idle_, [](const IdleSet& i) { return i.left.empty(); });
}

bool Core::rangePinned(const Range& r) const {
  return std::ranges::any_of(r.sets, [&](SetId id) { return sets_.at(id).pins > 0; });
}

bool Core::setOfWinner(SetId id) const {
  const auto w = winnerHead();
  return w && streams_[w->first].positions[w->second].set == id;
}

Req Core::loadWaitOf(AttemptId id) const {
  const Attempt* a = attempt(id);
  return a ? a->loadWait : Req{};
}

bool Core::pinsSet(AttemptId id) const {
  const Attempt* a = attempt(id);
  return a && a->pinned;
}

std::vector<RangeId> Core::unpinnedRanges() const {
  std::vector<RangeId> out;
  for (const auto& [id, r] : ranges_)
    if (r.state == Range::State::Published && r.trusted && !rangePinned(r)) out.push_back(id);
  return out;
}

void Core::retire(Range& r, AttemptId by) {
  Effect x;
  x.kind = Effect::Kind::RetireRange;
  x.att = by;
  x.range = r.need.id;
  emit(x);
  ++returnsEpoch_;
  rangeState(r, Range::State::Absent);
  r.used = false;
  if (r.sets.empty()) ranges_.erase(x.range);
}

// What a client asks between two jobs; one it comes amid keeps all it names. A range not trusted yet stays, as for evict().
void Core::letGoIdle() {
  std::vector<RangeId> idle;
  for (const IdleSet& i : idle_)
    for (const RangeId id : i.left)
      if (listedIn(i, id) && ranges_.at(id).settled()) idle.push_back(id);
  for (const RangeId id : idle) {
    Range& r = ranges_.at(id);
    tally_.add(&CoreCounters::rangeEvictions);
    if (!r.used) tally_.add(&CoreCounters::rangesUnused);
    retire(r);
  }
  compactIdle();
  if (!idle.empty()) reclaimDue_ = true;
}

// A range that was written and never committed, or whose copy failed, goes once no attempt holds it.
void Core::settleRanges() {
  for (const RangeId id : std::vector(openRanges_.begin(), openRanges_.end())) {
    const auto it = ranges_.find(id);
    if (it == ranges_.end()) continue;
    Range& r = it->second;
    const bool goes = r.state == Range::State::Staged ||
                      (r.state == Range::State::Failed && config_.mutation != Mutation::FailedRangeStays);
    if (goes && !rangePinned(r)) retire(r);
  }
}

// The order positions are served in, for one that may have no attempt yet: the winner, then priority()'s keys.
Core::Rank Core::rankOf(std::uint32_t stream, std::uint32_t pos) const {
  const auto w = winnerHead();
  const Stream& st = streams_[stream];
  const Job& j = jobs_.at(st.job);
  return {w && w->first == stream && w->second == pos ? 0 : 1, j.spec.cls, distance(stream, pos), j.order, stream};
}

Core::Rank Core::rankOf(const Set& s) const {
  Rank best{2, Class::Master, 0, 0, 0};
  for (const auto& [stream, pos] : s.named) best = std::min(best, rankOf(stream, pos));
  return best;
}

// The room `a` may not take: what sets needed before its own, or already begun, still miss. A range that several of them
// miss counts for each, so a loser may wait where it need not; it is one range once anybody loads it.
std::uint64_t Core::claimed(const Attempt& a, const Set& mine) const {
  if (config_.mutation == Mutation::WinnerMissingUncounted) return 0;
  const Rank rank = rankOf(a.stream, a.pos);
  std::uint64_t b = 0;
  for (const auto& [id, s] : sets_)
    if (&s != &mine && s.absent && (s.pins || rankOf(s) < rank)) b += s.absent;
  return b;
}

std::uint64_t Core::evict(AttemptId by, std::uint64_t bytes, const Set* keep, std::optional<Rank> behind, bool all) {
  // The sets it may take from, those needed last first; one with nothing to give is not looked into.
  std::vector<std::pair<Rank, SetId>> order;
  std::uint64_t most = idleSettled_;
  for (const auto& [id, s] : sets_) {
    if (&s == keep || !s.settled || (s.pins && config_.mutation != Mutation::EvictPinnedRange)) continue;
    const Rank rank = rankOf(s);
    if (behind && rank <= *behind && config_.mutation != Mutation::EvictNearerSet) continue;
    order.emplace_back(rank, id);
    most += s.settled;
  }
  if (!most || (most < bytes && !all)) return 0;
  std::vector<RangeId> victims;
  std::uint64_t got = 0;
  for (IdleSet& i : idle_) {
    if (got >= bytes) break;
    std::size_t at = 0, stay = 0;
    for (; at < i.left.size() && got < bytes; ++at) {
      const RangeId id = i.left[at];
      tally_.add(&CoreCounters::evictionWalk);
      if (!listedIn(i, id)) continue;
      i.left[stay++] = id;
      const Range& r = ranges_.at(id);
      if (!r.settled()) continue;
      victims.push_back(id);
      got += r.need.bytes;
    }
    i.left.erase(i.left.begin() + stay, i.left.begin() + at);
    idleEntries_ -= at - stay;
  }
  std::erase_if(idle_, [](const IdleSet& i) { return i.left.empty(); });
  if (got < bytes) std::sort(order.begin(), order.end(), std::greater<>());
  // A range two sets share goes with the nearer of them, or stays with one that may not be touched.
  std::set<SetId> passed;
  for (const auto& [rank, id] : order) {
    if (got >= bytes) break;
    passed.insert(id);
    for (const RangeNeed& n : sets_.at(id).of->needs) {
      if (got >= bytes) break;
      tally_.add(&CoreCounters::evictionWalk);
      const Range& r = ranges_.at(n.id);
      if (!r.settled() || !std::ranges::all_of(r.sets, [&](SetId x) { return passed.contains(x); })) continue;
      victims.push_back(n.id);
      got += n.bytes;
    }
  }
  if (got < bytes && !all) return 0;
  for (const RangeId id : victims) {
    Range& r = ranges_.at(id);
    bool used = r.used;
    for (const SetId x : r.sets) used |= sets_.at(x).taken;
    tally_.add(&CoreCounters::rangeEvictions);
    if (!used) tally_.add(&CoreCounters::rangesUnused);
    retire(r, by);
  }
  return got;
}

// Descriptions end in any order, and one still being made may name the very ranges that are there. It is work on the CPU,
// which ends by itself.
std::uint64_t Core::undescribedAhead(const Attempt& a) const {
  if (config_.mutation == Mutation::UndescribedAheadUncounted) return 0;
  const Turn t = turnOf(a.stream, a.pos);
  const Stream& st = streams_[t.stream];
  std::uint64_t n = 0;
  for (std::uint32_t p = st.head; p < t.pos; ++p) n += st.positions[p].describing;
  return n;
}

// Room for `need` bytes. A loser takes what is free beyond what sets ahead of it still miss, and evicts only what is
// needed after it. While positions ahead are being described it evicts nothing, and leaves each as much again as it needs
// itself. The winner evicts whatever no attempt holds, then revokes those that have submitted nothing; the rest let their
// sets go as their work ends. A refusal stands until roomChanged(): it walks every set behind.
bool Core::makeRoom(Attempt& a, bool winner, const Set& s, std::uint64_t need) {
  const std::uint64_t unknown = winner ? 0 : undescribedAhead(a);
  const std::uint64_t taken = residentHeld_ + (winner ? 0 : claimed(a, s)) + need * (1 + unknown);
  if (taken <= config_.residentLimit) return true;
  if (config_.mutation == Mutation::HalfSetLoaded && !winner) return true;
  if (!unknown &&
      evict(a.id, taken - config_.residentLimit, &s, winner ? std::nullopt : std::optional(rankOf(a.stream, a.pos)), false))
    return true;
  a.noRoomAt = roomEpoch_;
  a.noRoomNeed = need;
  if (winner) revokePins(a, s, need);
  return false;
}

// What makeRoom() refused `a` for, from nothing kept: the model's check that the refusal still holds.
bool Core::couldHaveRoom(const Attempt& a, const Set& s, bool winner) const {
  const std::uint64_t unknown = winner ? 0 : undescribedAhead(a);
  std::uint64_t taken = residentHeld_ + (winner ? 0 : claimed(a, s)) + roomNeed(s) * (1 + unknown);
  if (unknown) return taken <= config_.residentLimit;
  const Rank rank = rankOf(a.stream, a.pos);
  for (const auto& [id, r] : ranges_)
    if (r.settled() && std::ranges::all_of(r.sets, [&](SetId x) {
          const Set& o = sets_.at(x);
          return &o != &s && !o.pins && (winner || rankOf(o) > rank);
        }))
      taken -= std::min(taken, r.need.bytes);
  return taken <= config_.residentLimit;
}

// Something that a refusal of room rests on is another: a range or a hold gone, a position described, committed or stopped.
void Core::roomChanged() {
  if (config_.mutation != Mutation::RoomNotLookedAtAgain) ++roomEpoch_;
}

// What its set asks room for: all of it that nobody loads, and the staging of the first of that, if it takes one.
std::uint64_t Core::roomNeed(const Set& s) const {
  for (const RangeNeed& n : s.of->needs)
    if (ranges_.at(n.id).state == Range::State::Absent) return s.absent + (n.staged ? n.bytes : 0);
  return s.absent;
}

// The attempt whose pins the winner takes next for its `need` beside what it has: the last in line of those that can be
// revoked, while that is what the room is short of. `free`: the sets they hold.
AttemptId Core::pinToRevoke(const Attempt& w, const Set& s, std::uint64_t need, const std::map<SetId, std::uint32_t>& free,
                            std::uint64_t& walked) const {
  const std::uint64_t mine = s.bytes - s.absent + need;
  std::uint64_t most = mine;
  for (const auto& [id, n] : free) {
    const Set& x = sets_.at(id);
    // A set may hold both kinds: a device that maps its memory has a texture staged all the same.
    most += (x.bytes - x.absent) * (std::ranges::any_of(x.of->needs, &RangeNeed::staged) ? 2 : 1);
  }
  if (most <= config_.residentLimit) return 0;
  std::uint64_t bytes = 0;
  std::set<SetId> gives;
  for (const auto& [id, n] : free)
    for (const RangeNeed& r : sets_.at(id).of->needs) {
      ++walked;
      const Range& x = ranges_.at(r.id);
      if (x.state == Range::State::Absent) continue;
      SetId first = 0;  // of those that pin it, which counts it
      if (std::ranges::any_of(x.sets, [&](SetId o) {
            if (!sets_.at(o).pins && &sets_.at(o) != &s) return false;
            if (!first) first = o;
            return !free.contains(o);
          }))
        continue;
      gives.insert(id);
      if (first == id) bytes += r.bytes + x.staging;
    }
  if (!bytes || bytes + mine <= config_.residentLimit) return 0;
  AttemptId last = 0;
  std::tuple<Class, std::uint64_t, std::uint64_t, AttemptId> lowest{};
  for (const auto& [id, a] : attempts_) {
    if (!a.pinned || id == w.id || !gives.contains(streams_[a.stream].positions[a.pos].set)) continue;
    const auto key = std::make_tuple(effClass(a), distance(a.stream, a.pos), jobs_.at(a.job).order, id);
    if (!last || key > lowest) lowest = key, last = id;
  }
  return last;
}

// The pinned sets that no attempt holds but those that can be revoked, and by how many; never the winner's own.
std::map<SetId, std::uint32_t> Core::revocableSets(const Attempt& w, const Set& s) const {
  std::map<SetId, std::uint32_t> free;
  for (const auto& [id, a] : attempts_)
    if (a.pinned && id != w.id && revocableAttempt(a)) ++free[streams_[a.stream].positions[a.pos].set];
  std::erase_if(free, [&](const auto& f) { return f.second != sets_.at(f.first).pins || &sets_.at(f.first) == &s; });
  return free;
}

void Core::revokePins(Attempt& w, const Set& s, std::uint64_t need) {
  for (;;) {
    std::map<SetId, std::uint32_t> free = revocableSets(w, s);
    if (keptPins_ && keptPins_->by == w.id && keptPins_->at == roomEpoch_ && keptPins_->need == need && keptPins_->free == free) return;
    std::uint64_t walked = 0;
    const AttemptId last = pinToRevoke(w, s, need, free, walked);
    tally_.add(&CoreCounters::evictionWalk, walked);
    if (!last) {
      keptPins_ = KeptPins{w.id, roomEpoch_, need, std::move(free)};
      return;
    }
    Attempt& a = *attempt(last);
    lostToWinner(a);
    cause(a, Cause::Revoked);
    kill(a, Death::Revoked);
  }
}

// Pins a candidate's set, and has what it misses loaded. True once every range of it is there; a copy still queued is,
// since the layer orders a reader behind it. An attempt asks only when the whole set fits, so none waits holding a part.
bool Core::takeSet(Attempt& a, bool winner) {
  if (haveSet(a, winner)) return true;
  if (a.pinned) commitStaged(a, sets_.at(streams_[a.stream].positions[a.pos].set));
  return false;
}

bool Core::haveSet(Attempt& a, bool winner) {
  const SetId id = streams_[a.stream].positions[a.pos].set;
  a.roomShort = false;
  if (!id) return true;
  if (const auto w = winnerHead(); w != roomWinner_) {
    roomWinner_ = w;
    roomChanged();
  }
  Set& s = sets_.at(id);
  if (s.failed) {  // it is loaded again once its last reader has let it go
    unpin(a);
    return false;
  }
  // Nobody takes hold of another set while the winner waits for the room it would keep.
  if (!winner && !a.pinned && !setOfWinner(id) && !mayTake(a, Take::Range)) return false;
  if (!s.missing) {
    pin(a);
    s.taken = true;
    endLoadWait(a);
    return true;
  }
  if (a.loadWait) {
    // The budget refused what the core counted as free: memory of the loop's is still on its way back, or is another's.
    if (winner && a.loadObstacle != Obstacle::Device && a.loadRequest) {
      if (a.noRoomAt != roomEpoch_ && evict(a.id, a.loadRequest, &s, {}, true)) {
        a.loadRequest = 0;
      } else {
        a.noRoomAt = roomEpoch_;
        revokePins(a, s, config_.residentLimit);
      }
    }
    return false;
  }
  if (s.absent) {
    if (!winner && !mayTake(a, Take::Range)) return false;
    bool room = false;
    if (a.noRoomAt != roomEpoch_) room = makeRoom(a, winner, s, roomNeed(s));
    else if (winner) revokePins(a, s, a.noRoomNeed);
    if (!room) {
      if (winner) pin(a);
      a.roomShort = a.pinned;
      return false;
    }
  }
  pin(a);
  if (s.absent) askLoads(a, s);
  return false;
}

// Every range nobody loads yet, in tasks of Config::loadBytes and loadNs. Staging is taken as far as it fits beside all of the set.
void Core::askLoads(Attempt& a, const Set& s) {
  const std::uint64_t all = residentHeld_ + s.absent;
  std::uint64_t spare = config_.residentLimit > all ? config_.residentLimit - all : 0;
  std::uint64_t bytes = 0, ns = 0;
  Effect x;
  const auto send = [&] {
    if (x.ranges.empty()) return;
    x.kind = Effect::Kind::Load;
    x.att = a.id;
    x.job = a.job;
    x.stream = a.stream;
    x.pos = a.pos;
    x.req = next();
    Pending pd;
    pd.kind = Effect::Kind::Load;
    pd.att = a.id;
    pd.ranges = x.ranges;
    pending_[x.req] = pd;
    ++a.leases;
    ++a.loads;
    tally_.add(&CoreCounters::loadTasks);
    emit(x);
    x = Effect{};
    bytes = ns = 0;
  };
  for (const RangeNeed& n : s.of->needs) {
    Range& r = ranges_.at(n.id);
    if (r.state != Range::State::Absent) continue;
    const std::uint64_t staging = n.staged ? n.bytes : 0;
    if (staging > spare) {
      a.roomShort = true;
      break;
    }
    spare -= staging;
    if ((config_.loadBytes && bytes + n.bytes > config_.loadBytes) ||
        (config_.loadNs && ns + n.writeNs > config_.loadNs))
      send();
    r.staging = staging;
    residentHeld_ += staging;
    rangeState(r, Range::State::Loading);
    x.ranges.push_back(n.id);
    bytes += n.bytes;
    ns += n.writeNs;
  }
  send();
}

void Core::onLoaded(const Event& e) {
  const auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  Pending pd = std::move(pit->second);
  pending_.erase(pit);
  const std::vector<RangeId> asked = std::exchange(pd.ranges, {});
  for (std::size_t i = 0; i < asked.size(); ++i) {
    Range& r = ranges_.at(asked[i]);
    if (i < e.value) {
      tally_.add(&CoreCounters::rangeLoads);
      tally_.add(&CoreCounters::loadBytes, r.need.bytes);
      if (r.need.staged) rangeState(r, Range::State::Staged);
      else rangeState(r, Range::State::Published, true);  // written by the CPU: nothing on the GPU produced it
    } else {
      rangeState(r, Range::State::Absent);
      if (r.sets.empty()) ranges_.erase(asked[i]);
    }
  }
  Attempt* a = attempt(pd.att);
  if (a) {
    --a->leases;
    if (!--a->loads && std::exchange(a->loadAsk, false) && lead_.deviceTurn == a->id) lead_.deviceTurn = 0;
  }
  const bool live = a && a->death == Death::None;
  if (e.answer == Answer::Wait) {
    tally_.add(&CoreCounters::loadRefusals);
    if (live && e.obstacle != Obstacle::Device) a->loadRefused = true;
    // Its waiter runs whether or not anybody still waits for it, and one of the device's may never: detached then.
    if (!earlyRoom_.erase(e.req)) {
      const bool device = e.obstacle == Obstacle::Device && config_.mutation != Mutation::LoadRefusedAsBudget;
      const bool waits = live && !a->loadWait;
      if (waits) {
        a->loadWait = e.req;
        a->noRoomAt = 0;
        a->loadObstacle = device ? Obstacle::Device : Obstacle::None;
        a->loadRequest = e.demand;
        a->loadText = e.text;
      }
      pd.att = waits ? a->id : 0;
      pd.roomWait = true;
      pd.onDevice = device;
      pending_[e.req] = pd;
      if (device) {
        ++ticketWaiters_;
        reclaimDue_ = true;
      }
    }
    // A loser waits holding nothing. What it loaded stays, held by nobody.
    if (live && !isWinner(*a) && config_.mutation != Mutation::RefusedLoaderKeeps) unpin(*a);
  } else if (live && (e.flag || e.answer == Answer::Never)) {
    note(*a, StageNote::Stage::Instantiate, 0, false, e.text);
    failJob(*a, e.flag ? Failure::Instantiation : Failure::Impossible,
            e.text.empty() ? "a resident range that can never be allocated" : e.text);
    return;
  }
  if (a && !live) maybeGone(*a);
}

// The wait is over with nothing asked: its set is there, or the attempt is dead. The layer keeps the waiter.
void Core::endLoadWait(Attempt& a) {
  if (std::exchange(a.loadAsk, false) && lead_.deviceTurn == a.id) lead_.deviceTurn = 0;
  if (a.loadWait) {
    if (const auto it = pending_.find(a.loadWait); it != pending_.end()) it->second.att = 0;
    if (ticketWaiters_) reclaimDue_ = true;
  }
  a.loadWait = Req{};
  a.noRoomAt = 0;
  a.loadObstacle = Obstacle::None;
  a.loadRequest = 0;
  a.loadRefused = false;
  a.roomShort = false;
}

// The staged copies of its set, by whoever wrote them. A copy's commit is an irreversible master act: a grant, which
// becomes prepaid debt once queued (S6). Its class is the highest among the live attempts whose sets have the range
// (priority follows dependency): an edit waiting on a master's copy never waits behind the gate it holds closed itself.
void Core::commitStaged(Attempt& a, const Set& s) {
  for (const RangeId id : std::vector(openRanges_.begin(), openRanges_.end())) {
    Range& r = ranges_.at(id);
    if (r.state != Range::State::Staged || !std::ranges::count(r.sets, s.of->id)) continue;
    const auto reads = [&](const Attempt& o) { return std::ranges::count(r.sets, streams_[o.stream].positions[o.pos].set) > 0; };
    Class cls = effClass(a);
    for (const auto& [oid, o] : attempts_)
      if (o.death == Death::None && reads(o)) cls = std::min(cls, effClass(o));
    // The backlog carries the copy when master work reads it (the work it runs ahead of an edit is master work).
    bool master = a.cls == Class::Master;
    for (const SetId sid : r.sets)
      for (const auto& [stream, pos] : sets_.at(sid).named) master |= jobs_.at(streams_[stream].job).spec.cls == Class::Master;
    ledger_.editWaiting = editUnsubmitted();
    if (cls == Class::Master && config_.mutation == Mutation::MasterSubmitUnderEdit) ledger_.editWaiting = 0;
    if (cls == Class::Master && loadPaused_ && config_.mutation != Mutation::LoadGuardIgnored) return;
    // A copy goes ahead where a frame may (else the frames behind it would, one after another), and the copies ahead
    // are bounded as the backlog is, by themselves.
    const std::uint64_t estimate = master ? r.need.estimate : 0, debt = ledger_.debt();
    if (!ledger_.fits(cls, estimate) && !(mastersMayWait() && (!debt || debt + r.need.estimate <= ledger_.tq))) {
      tally_.add(&CoreCounters::creditWaits);
      flushDebt();
      return;
    }
    const Req q = next();
    ledger_.grant(q, estimate, true);
    tally_.add(&CoreCounters::grants);
    rangeState(r, Range::State::Committing);  // in flight; CopyQueued says where it went
    r.debt = q;
    Effect x;
    x.kind = Effect::Kind::CommitCopy;
    x.req = q;
    x.range = id;
    Pending pd;
    pd.kind = Effect::Kind::CommitCopy;
    pd.range = id;
    pd.att = a.id;
    pending_[q] = pd;
    emit(x);
  }
}

// A queued copy holds staging that only its carrier returns: a flush carries it, and needs no grant.
void Core::flushDebt() {
  if (!ledger_.uncarriedDebt() || flushOut_ || config_.mutation == Mutation::DebtBlocksCarrier) return;
  Effect f;
  f.kind = Effect::Kind::Flush;
  f.req = next();
  Pending p;
  p.kind = Effect::Kind::Flush;
  pending_[f.req] = p;
  flushOut_ = true;
  tally_.add(&CoreCounters::flushes);
  emit(f);
}

// Its copy failed. Who has submitted nothing with it starts again; the rest are judged as their work ends.
void Core::failRange(Range& r) {
  rangeState(r, Range::State::Failed);
  std::vector<AttemptId> readers;
  for (const auto& [id, a] : attempts_)
    if (a.death == Death::None && a.pinned && a.phase != Phase::Candidate &&
        std::ranges::count(r.sets, streams_[a.stream].positions[a.pos].set))
      readers.push_back(id);
  for (const AttemptId id : readers) {
    Attempt& a = *attempt(id);
    a.sourcesLost = true;
    if (!revocableAttempt(a)) continue;
    cause(a, Cause::LostSource);
    tally_.add(&CoreCounters::cold);
    kill(a, Death::Cold);
  }
}

void Core::settleReaders(const Range& r) {
  std::vector<AttemptId> readers;
  for (const auto& [id, a] : attempts_)
    if (a.pinned && std::ranges::count(r.sets, streams_[a.stream].positions[a.pos].set)) readers.push_back(id);
  for (const AttemptId id : readers) finalCheck(*attempt(id));
}

void Core::onCopyQueued(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  const Pending pd = pit->second;
  pending_.erase(pit);
  auto rit = ranges_.find(pd.range);
  if (rit == ranges_.end()) return;
  Range& r = rit->second;
  if (!e.flag) {
    ledger_.refund(e.req);  // nothing to commit: an unused grant
    rangeState(r, Range::State::Staged);
    return;
  }
  reclaimDue_ |= ticketWaiters_ > 0;  // a walk that stood at it goes on to its next range, which the device may have refused
  r.countBefore = e.value;
  r.debt = e.req;
  if (config_.mutation == Mutation::RefundDebt) ledger_.refund(e.req);
  if (e.serial) {
    // The transfer queue took it at once: the debt is that copy's own submission's.
    ledger_.bind(e.req, e.serial);
    rangeState(r, Range::State::Carried);
    r.carrier = e.serial;
    submission(e.serial);
    pendingNext_ = 0;  // a non-mark submission: a pending incident rides it, and the copy fails with it
  } else {
    rangeState(r, Range::State::Queued);
  }
}

void Core::onFlushed(const Event& e) {
  auto pit = pending_.find(e.req);
  if (pit == pending_.end()) return;
  pending_.erase(pit);
  if (!e.serial || e.copies.empty()) {
    flushOut_ = false;
    return;
  }
  submission(e.serial);  // a flush carrying copies: its final completion settles them
  pendingNext_ = 0;  // a pending incident rides it: the copies it carries fail with it (no attempt has work in it)
  for (Req c : e.copies) ledger_.bind(c, e.serial);
  carryCopies(e);
}

// The queued copies a submission or a flush says it carries.
void Core::carryCopies(const Event& e) {
  if (e.copies.empty()) return;
  for (const RangeId rid : std::vector(openRanges_.begin(), openRanges_.end())) {
    Range& r = ranges_.at(rid);
    if (r.state != Range::State::Queued || std::find(e.copies.begin(), e.copies.end(), r.debt) == e.copies.end()) continue;
    rangeState(r, Range::State::Carried, r.trusted);
    r.carrier = e.serial;
  }
}

Core::Submission& Core::submission(Serial s) {
  const auto [it, fresh] = submissions_.try_emplace(s);
  if (fresh) unfinished_.insert(s);
  return it->second;
}

// ---- Decisions ---------------------------------------------------------------------------------------------------

bool Core::takeSurface(Attempt& a, bool winner) {
  Stream& st = streams_[a.stream];
  if (st.ring == 0 || a.surface >= 0) return true;
  for (std::uint32_t i = 0; i < st.surfaces.size(); ++i)
    if (st.surfaces[i] == Stream::Surf::Free) {
      st.surfaces[i] = Stream::Surf::Held;
      st.surfaceOwner[i] = a.id;
      a.surface = std::int32_t(i);
      return true;
    }
  if (!winner) return false;
  // The winner: revoke an unsubmitted holder (the furthest from the head first); else drain the consumer.
  AttemptId victim = 0;
  std::uint32_t far = 0;
  for (std::uint32_t i = 0; i < st.surfaces.size(); ++i)
    if (st.surfaces[i] == Stream::Surf::Held)
      if (const Attempt* o = attempt(st.surfaceOwner[i]); o && o->id != a.id && revocableAttempt(*o) && o->pos >= far) {
        far = o->pos;
        victim = o->id;
      }
  if (victim) {
    Attempt* v = attempt(victim);
    lostToWinner(*v);
    cause(*v, Cause::Revoked);
    kill(*v, Death::Revoked);
    return false;
  }
  bool allConsumer = true;
  for (auto s : st.surfaces) allConsumer &= s == Stream::Surf::Consumer;
  if (allConsumer && !st.draining && config_.mutation != Mutation::NoDrain) {
    st.draining = true;
    st.drainReq = next();
    Effect d;
    d.kind = Effect::Kind::Drain;
    d.stream = a.stream;
    d.req = st.drainReq;
    Pending pd;
    pd.kind = Effect::Kind::Drain;
    pd.stream = a.stream;
    pending_[d.req] = pd;
    tally_.add(&CoreCounters::drains);
    emit(d);
  }
  return false;
}

bool Core::admitUnits(Attempt& a, bool winner) {
  bool changed = false;
  Round& r = round(a);
  const std::uint32_t ri = std::uint32_t(a.rounds.size() - 1);
  bool allRecorded = true;
  for (std::uint32_t i = 0; i < r.units.size(); ++i) {
    Unit& u = r.units[i];
    if (!u.admitted) {
      allRecorded = false;
      if (u.wait == Unit::Wait::Room && !winner && heldBy(a) > 0)
        if (const int k = bindPark(a, false)) return k == 2 || changed;
      if (u.wait != Unit::Wait::None) return changed;
      // The cover rule's deferral is a judgement of this pump (below): it holds only while the rule defers it.
      const bool wasDeferred = a.coverDeferred;
      a.coverDeferred = false;
      if (config_.mutation == Mutation::CoverWaitLatched && wasDeferred && a.coverLatch == winnerAttempt()) {
        a.coverDeferred = true;  // the mutant: not judged again until the winner's attempt changes
        return changed;
      }
      if (streams_[a.stream].positions[a.pos].bindWait) return changed;  // a refused bind's room condition
      // S4's winner across a refused bind, before the class and load gates: a master an edit's refused bind gates holds
      // nothing either (the edit's record may need its frame).
      if (const int k = bindPark(a, false)) return k == 2 || changed;
      // S5: while any edit item is admissible, no master item is admitted; nor while the load guard pauses master work.
      const bool underEdit = effClass(a) == Class::Master && editAdmissible();
      if (underEdit && config_.mutation != Mutation::MasterAdmitUnderEdit) return changed;
      const bool paused = effClass(a) == Class::Master && loadPaused_;
      if (paused && config_.mutation != Mutation::LoadGuardIgnored) return changed;
      if (paused) tally_.add(&CoreCounters::masterAdmitsPaused);
      if (effClass(a) == Class::Master && config_.reserveForm != ReserveForm::None) {
        // The edit reserve: the round holds all its units at once before it submits, so it is judged whole against the
        // master class's limit (its carried frames at their charge, the rest at their forecast). Larger than a standing
        // reserve's limit, it can never be admitted and fails by name; larger than a passing one's, it holds nothing
        // while the reserve holds (a carried frame is unwound) and is asked for once the core's own raise comes.
        Charge round({});
        std::vector<Need> rest;  // joins what the round has
        for (const Unit& x : r.units) {
          const auto fit = x.admitted ? frames_.find(x.frame) : frames_.end();
          if (fit == frames_.end()) {
            rest.push_back(needOf(x));
            continue;
          }
          round.add(fit->second);
          round.add(x.spec.bytes - std::min(x.spec.bytes, frameCharged(x.frame)));
        }
        for (const Need& n : rest) round.add(n, a.id);
        if (round.total() > masterLimit() && config_.mutation != Mutation::ReserveNotPrechecked) {
          if (config_.reserveForm == ReserveForm::Standing) {
            if (askOnceMore(a)) return true;
            failJob(a, Failure::Impossible,
                    "a master round larger than its class's limit under the standing edit reserve");
            return true;
          }
          if (heldBy(a) > 0) {
            tally_.job(a.job, &JobCounts::parkUnwinds);
            tally_.add(&CoreCounters::reserveUnwinds);
            unwindCold(a);
            if (a.death == Death::None) kill(a, Death::Cold);
            return true;
          }
          return changed;
        }
      }
      // S4's cover rule: a position that lost to the winner is readmitted only into room that covers the winner's next
      // need as well as its own (both the loop's forecasts), or once it is the winner. Judged again at every pump, so
      // the room returning, the winner ending or its need changing ends the deferral at that step.
      Position& lp = streams_[a.stream].positions[a.pos];
      if (lp.lostToWinner && config_.mutation != Mutation::ReadmitWithoutCover) {
        const std::optional<Need> wn = winnerWait().frame;
        const std::uint64_t needSeen = wn ? wn->whole() + 1 : 0;
        if (!winner && !coverMet(a)) {
          a.coverDeferred = true;
          if (!wasDeferred) a.coverLatch = winnerAttempt();  // the CoverWaitLatched mutant's latch
          tally_.coverDeferred(a.id, a.job, winnerAttempt(), needSeen);
          return changed;
        }
        tally_.coverPassed(a.id, winner, winnerAttempt(), needSeen);
        // The record's mark, at the decision itself: a pass that holds on the held-only read and not counting the asks
        // in flight (never under the rule, which reads the latter; the CoverReadsHeldOnly mutant's stale pass).
        if (!winner && coverMet(a, false, true) && !coverMet(a, true, true)) tally_.coverStalePass(a.id);
        if (!winner && coverMet(a, true, true) && !coverMet(a, true, false)) tally_.add(&CoreCounters::coverExclusionPasses);
      }
      if (!winner && !mayTake(a, Take::Admit)) return changed;
      if (lp.refused && config_.mutation != Mutation::ReadmitTogether) {
        if (readmitting_ && readmitting_ != a.id) {
          // A later edit can pass the replay. Do not make the new winner depend on a master it gates.
          Attempt* older = attempt(readmitting_);
          if (!winner || !older || !revocableAttempt(*older)) return changed;
          lostToWinner(*older);
          cause(*older, Cause::Revoked);
          kill(*older, Death::Revoked);
        }
        readmitting_ = a.id;
      }
      u.req = next();
      u.wait = Unit::Wait::Admit;
      if (lp.lostToWinner) {
        const std::optional<Need> wn = winnerWait().frame;
        tally_.coverAsked(a.id, wn ? wn->whole() + 1 : 0, u.req);
      }
      if (underEdit) tally_.add(&CoreCounters::masterAdmitsUnderEdit);
      tally_.add(effClass(a) == Class::Edit ? &CoreCounters::editAdmits : &CoreCounters::masterAdmits);
      Effect x;
      x.kind = Effect::Kind::Admit;
      x.job = a.job;
      x.att = a.id;
      x.req = u.req;
      x.unit = i;
      x.round = ri;
      x.value = u.spec.bytes;
      x.flag = effClass(a) == Class::Master && config_.reserveForm != ReserveForm::None;  // on the master class's child
      u.onChild = x.flag;
      // In the winner's turn on the device the room is its own only until this ask is answered: it asks.
      x.mayOutgrow = i == 0 && a.rounds.size() == 1 && !u.deviceAsk && !a.lastAsk &&
                     (!a.resized || config_.mutation == Mutation::ResizedEveryAsk);
      x.noLoan = noLoanRole(lp, unitRole(u)) && config_.mutation != Mutation::ClaimExactReplay;
      u.noLoanAsked = x.noLoan;
      if (x.noLoan) {
        tally_.add(&CoreCounters::noLoanAdmits);
        tally_.job(a.job, &JobCounts::noLoanAdmits);
      }
      Pending pd;
      pd.att = a.id;
      pd.unit = i;
      pd.round = ri;
      pd.kind = Effect::Kind::Admit;
      pending_[x.req] = pd;
      emit(x);
      return true;
    }
    if (!u.grownOk) {
      allRecorded = false;
      if (u.wait != Unit::Wait::None || u.refusedDone) return changed;
      // A grow may register a wait. Do not overlap it with an earlier placement, even one still on its worker.
      if (config_.mutation != Mutation::BothWait)
        for (std::uint32_t k = 0; k < i; ++k)
          if (r.units[k].recording || r.units[k].wait == Unit::Wait::Placement) return changed;
      // S4's winner across a refused bind: a growth takes frame-budget room as an admission does.
      if (const int k = bindPark(a, true)) return k == 2 || changed;
      const bool underEdit = effClass(a) == Class::Master && editAdmissible();
      if (underEdit && config_.mutation != Mutation::MasterAdmitUnderEdit) return changed;
      const bool paused = effClass(a) == Class::Master && loadPaused_;
      if (paused && config_.mutation != Mutation::LoadGuardIgnored) return changed;
      if (paused) tally_.add(&CoreCounters::masterAdmitsPaused);
      if (!winner && !mayTake(a, Take::Grow, u.spec.bytes)) {
        // Only the winner waits to grow; any other attempt whose growth does not fit now goes cold.
        unwindCold(a);
        return true;
      }
      u.req = next();
      u.wait = Unit::Wait::Grow;
      if (underEdit) tally_.add(&CoreCounters::masterAdmitsUnderEdit);
      Effect x;
      x.kind = Effect::Kind::Grow;
      x.att = a.id;
      x.req = u.req;
      x.unit = i;
      x.round = ri;
      x.frame = u.frame;
      x.value = u.spec.bytes;
      Pending pd;
      pd.att = a.id;
      pd.unit = i;
      pd.round = ri;
      pd.kind = Effect::Kind::Grow;
      pending_[x.req] = pd;
      emit(x);
      return true;
    }
    if (!u.prepared) {
      allRecorded = false;
      if (u.preparing) continue;
      // N3's prepare checks its reads (L5.read): a product is Producing only once its producer unit's recording bound
      // it, so a unit prepares only after every earlier unit of its round is recorded.
      bool earlierOpen = false;
      for (std::uint32_t k = 0; k < i; ++k) earlierOpen |= !r.units[k].recorded;
      if (earlierOpen && config_.mutation != Mutation::PrepareBeforeProducer) continue;
      u.preparing = true;
      ++a.leases;
      Effect x;
      x.kind = Effect::Kind::Prepare;
      x.waitOnRefusal = winner && u.kept;
      x.att = a.id;
      x.req = next();
      x.unit = i;
      x.round = ri;
      x.frame = u.frame;
      Pending pd;
      pd.att = a.id;
      pd.unit = i;
      pd.round = ri;
      pd.kind = Effect::Kind::Prepare;
      pending_[x.req] = pd;
      emit(x);
      changed = true;
      continue;
    }
    if (!u.recorded) {
      allRecorded = false;
      if (u.wait == Unit::Wait::Placement || u.refusedDone) return changed;
      if (u.recording) continue;
      if (config_.mutation != Mutation::BothWait &&
          std::any_of(r.units.begin(), r.units.end(), [](const Unit& x) {
            return x.wait == Unit::Wait::Grow || x.wait == Unit::Wait::GrowDone;
          })) continue;
      // Producer units first (S3): a reader recorded before its producer binds an Empty product.
      bool earlierOpen = false;
      for (std::uint32_t k = 0; k < i; ++k) earlierOpen |= !r.units[k].recorded;
      if (earlierOpen) continue;
      u.recording = true;
      u.recLive = true;
      liveUp(a.job);
      ++a.leases;
      if (auto fit = frames_.find(u.frame); fit != frames_.end()) ++fit->second.recordings;
      Effect x;
      x.kind = Effect::Kind::Record;
      x.waitOnRefusal = winner && u.kept;
      x.remake = u.remake;
      x.job = a.job;
      x.att = a.id;
      x.req = next();
      x.unit = i;
      x.round = ri;
      x.frame = u.frame;
      x.stream = a.stream;
      x.value = a.surface >= 0 && i + 1 == r.units.size() ? std::uint64_t(a.surface) : ~std::uint64_t(0);
      Pending pd;
      pd.att = a.id;
      pd.unit = i;
      pd.round = ri;
      pd.kind = Effect::Kind::Record;
      pending_[x.req] = pd;
      emit(x);
      changed = true;
      continue;
    }
  }
  if (allRecorded) {
    a.phase = Phase::Recorded;
    if (lead_.of == std::pair{JobId(a.stream), a.pos}) letGo(true);
    // The whole round recorded, the refused unit with it: the position's bind markers end.
    Position& p = streams_[a.stream].positions[a.pos];
    p.refused = 0;
    p.countedReplay = false;
    if (ri >= p.refusedRound || config_.mutation == Mutation::AnyRoundForgets) {
      p.noLoanUnits.clear();
      p.exactReplay = p.lastAsk = p.unwound = p.starved = false;
      p.refusedRound = 0;
      others_.erase({a.stream, a.pos});
    }
    p.reclaimWoke = p.reclaimDeaf = false;
    bindPending_.erase({a.stream, a.pos});
    return true;
  }
  return changed;
}

// S6 beyond T_q: whether master work may be granted behind what the GPU runs, whatever the estimates.
bool Core::mastersMayWait() const {
  if (!config_.mastersAhead || ledger_.editWaiting) return false;
  if (editLive_) {
    if (config_.mutation != Mutation::WaitsBesideEdit) return false;
  } else if (lastEditNs_ && nowNs_ < lastEditNs_ + config_.editQuietNs) {
    if (config_.mutation != Mutation::WaitsInQuiet) return false;
  }
  return ledger_.submissions() <= config_.mastersAhead + (config_.mutation == Mutation::SecondWaits);
}

// Every unit of the round in one submission, in unit order, after one credit decision (S6); with packMax above one,
// recorded rounds of other attempts join it.
bool Core::submitUnits(Attempt& a) {
  if (passedByStart(a)) return false;
  Round& r = round(a);
  const auto alone = [&](const Attempt& x) { return streams_[x.stream].positions[x.pos].alone; };
  const std::uint32_t packMax = config_.conservative || alone(a) ? 1 : config_.packMax;
  if (packMax > 1) {
    // A pack forms from attempts recorded together: wait for one that has everything admitted and is only preparing
    // or recording (finite work that waits on nothing), while the pack has room for it.
    for (const auto& [id, o] : attempts_) {
      if (id == a.id || o.death != Death::None || o.phase != Phase::Admitting || o.rounds.empty() || alone(o)) continue;
      bool ready = true;
      for (const Unit& u : o.rounds.back().units) ready &= u.admitted && u.grownOk;
      if (ready && r.units.size() + o.rounds.back().units.size() <= packMax) return false;
    }
  }
  // What the backlog carries of a round: a master job's estimates, whatever class it is decided at.
  const auto chargeOf = [](const Attempt& g) {
    std::uint64_t c = 0;
    if (g.cls == Class::Master)
      for (const Unit& u : g.rounds.back().units) c += u.spec.estimate;
    return c;
  };
  std::uint64_t charged = chargeOf(a);
  // S5 and S6: while any edit attempt is not yet submitted (the one asking included: an edit passes the gate, a master
  // joining its pack does not), no master unit is granted; a master an edit depends on is decided at the edit's class
  // (Inherit), and its work still waits for the backlog's bound (priority is what it inherits, not credit).
  const Class cls = effClass(a);
  if (cls == Class::Master && loadPaused_) {
    if (config_.mutation != Mutation::LoadGuardIgnored) return false;  // the load guard: resumed by a lower sample
    tally_.add(&CoreCounters::masterSubmitsPaused);
  }
  if (config_.mutation == Mutation::LentSkipsCredit && cls == Class::Edit) charged = 0;
  ledger_.editWaiting = editUnsubmitted();
  const bool underEdit = cls == Class::Master && ledger_.editWaiting > 0;
  if (config_.mutation == Mutation::MasterSubmitUnderEdit) ledger_.editWaiting = 0;
  if (!ledger_.fits(cls, charged) && !mastersMayWait()) {
    tally_.add(&CoreCounters::creditWaits);
    if (ledger_.uncarriedDebt() && !flushOut_ && config_.mutation != Mutation::DebtBlocksCarrier) {
      // Uncarried debt stops the grant, and its backlog has no serial to complete: flush it (no grant needed).
      Effect f;
      f.kind = Effect::Kind::Flush;
      f.req = next();
      Pending p;
      p.kind = Effect::Kind::Flush;
      pending_[f.req] = p;
      flushOut_ = true;
      tally_.add(&CoreCounters::flushes);
      emit(f);
    }
    return false;
  }
  std::vector<Attempt*> group{&a};
  std::uint32_t units = std::uint32_t(r.units.size());
  if (packMax > 1) {
    for (AttemptId id : priority()) {
      if (units >= packMax) break;
      Attempt* o = attempt(id);
      if (o == &a || o->phase != Phase::Recorded || o->death != Death::None || alone(*o) || passedByStart(*o)) continue;
      const std::uint64_t oc = chargeOf(*o);
      if (units + round(*o).units.size() > packMax) continue;
      if (!ledger_.fits(effClass(*o), charged + oc)) continue;
      if (effClass(*o) == Class::Master && loadPaused_ && config_.mutation != Mutation::LoadGuardIgnored) continue;
      if (effClass(*o) == Class::Master && ledger_.editWaiting > 0) tally_.add(&CoreCounters::masterSubmitsUnderEdit);
      charged += oc;
      units += std::uint32_t(round(*o).units.size());
      group.push_back(o);
    }
  }
  if (underEdit) tally_.add(&CoreCounters::masterSubmitsUnderEdit);
  Effect x;
  x.kind = Effect::Kind::Submit;
  x.req = next();
  Pending pd;
  pd.kind = Effect::Kind::Submit;
  for (Attempt* g : group) {
    Round& gr = round(*g);
    const std::uint32_t ri = std::uint32_t(g->rounds.size() - 1);
    const bool lent = g->cls == Class::Master && effClass(*g) == Class::Edit;
    for (std::uint32_t i = 0; i < gr.units.size(); ++i) {
      Unit& u = gr.units[i];
      u.submitting = true;
      u.grant = next();
      // The backlog carries a master job's estimate whatever class it was decided at; an edit's is counted apart.
      ledger_.grant(u.grant, g->cls == Class::Master ? u.spec.estimate : 0, false, g->cls == Class::Master ? x.req : Req{});
      tally_.add(&CoreCounters::grants);
      if (lent) tally_.add(&CoreCounters::inheritedEstimate, u.spec.estimate);
      x.entries.push_back(Effect::Entry{g->id, i, ri});
    }
    if (lent) tally_.add(&CoreCounters::inheritedSubmits);
    tally_.add(g->cls == Class::Edit ? &CoreCounters::editSubmits : &CoreCounters::masterSubmits);
    ++g->leases;
    liveUp(g->job);
    g->phase = Phase::Submitted;
  }
  pd.entries = x.entries;
  pending_[x.req] = pd;
  emit(x);
  return true;
}

bool Core::advance(Attempt& a, bool winner) {
  if (a.death != Death::None) return false;
  if (a.reresolve && a.productWait && config_.mutation != Mutation::KeepParkedProduct) {
    restartSuperseded(a, pending_.at(a.productWait).kind, a.productWait, a.productObstacle);
    return true;
  }
  if (a.reresolve && (a.phase == Phase::WaitingClaims || a.phase == Phase::Candidate || a.phase == Phase::Admitting)) {
    // A claim it read failed, was abandoned or was taken over: instantiate again (its answers are not replayed).
    bool holdsFrames = heldBy(a) > 0;
    if (holdsFrames) {
      tally_.add(&CoreCounters::cold);
      cause(a, Cause::LostSource);
      kill(a, Death::Cold);
      return true;
    }
    // An admission in flight is answered first (a grant then sends it cold, above). A room waiter of the old round
    // stays pending until its callback runs, which finds its request gone (onRoom) and drops it.
    for (const Round& r : a.rounds)
      for (const Unit& u : r.units)
        if (u.wait == Unit::Wait::Admit) return false;
    a.reresolve = false;
    a.rounds.clear();
    letNames(a);
    dropClaimsKeepingAdopted(a);
    a.reads.clear();
    a.ownReads.clear();
    a.phase = Phase::Candidate;
  }
  if (a.reresolve && a.phase > Phase::Admitting && a.phase < Phase::Submitted && config_.mutation != Mutation::LossUnheard) {
    // What it read ahead of its trust is lost. An edit that waits for what an earlier round of it made may keep it from being
    // submitted, so that isn't left for the layer to say.
    tally_.add(&CoreCounters::cold);
    cause(a, Cause::LostSource);
    kill(a, Death::Cold);
    return true;
  }
  switch (a.phase) {
    case Phase::Candidate: {
      // Authorize the new walk only once the failed walk's pins were
      // reaped. The admission guard alone is too late for product creation.
      // The winner no more, it waits holding nothing.
      if (!winner && a.loadWait && config_.mutation != Mutation::RefusedLoaderKeeps) unpin(a);
      if (ticketWaiters_ && streams_[a.stream].positions[a.pos].unwindWait) return false;
      if (!winner && !mayTake(a, Take::Walk)) return false;
      if (!takeSurface(a, winner)) return false;
      if (!takeSet(a, winner)) return false;
      if (behindMade(a.stream, a.pos) || behindWants(a) || behindNext(a)) return false;
      a.phase = Phase::Instantiating;
      a.kept.clear();
      a.req = next();
      Effect x;
      x.kind = Effect::Kind::Instantiate;
      x.att = a.id;
      x.req = a.req;
      x.job = a.job;
      x.stream = a.stream;
      x.pos = a.pos;
      x.flag = a.cold;
      x.lastAsk = a.lastAsk && config_.mutation != Mutation::LastAskUnsaid;
      x.value = streams_[a.stream].positions[a.pos].learned;
      x.makes = streams_[a.stream].positions[a.pos].makes;
      Pending pd;
      pd.att = a.id;
      pd.kind = Effect::Kind::Instantiate;
      pending_[x.req] = pd;
      ++a.leases;
      // The winner asks again for what its superseded walk was refused. The room is still its own: no neighbour's walk
      // starts before the answer, which is what ends the turn.
      if (const Obstacle refused = std::exchange(a.askAgain, Obstacle::None);
          winner && refused != Obstacle::None && config_.mutation != Mutation::SupersededLosesTurn)
        beginProducts(a, refused == Obstacle::Device);
      emit(x);
      return true;
    }
    case Phase::WaitingClaims: {
      bool ready = true;
      for (const auto& [key, gen] : a.reads) {
        Claim& c = claims_.at(key);
        // It stays among the waiters, to hear of a failure before it is recorded. One that is to walk again for the trust
        // waits for that.
        if (a.walksAgain ? c.gen == gen && c.state == ClaimState::Trusted : readable(c, gen)) continue;
        if (c.gen != gen || c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) {
          a.reresolve = true;
          return true;
        }
        if (winner && c.state == ClaimState::Claimed) {
          // The winner never waits on a claim not yet admitted: it takes it over and produces the product itself.
          if (Attempt* former = attempt(c.producer)) {
            former->reresolve = true;
            std::erase_if(former->claims, [&](const auto& k) { return k.first == key; });
          }
          pass(key, c, ClaimState::Abandoned);
          loose_.push_back(key);
          tally_.add(&CoreCounters::takeovers);
          a.reresolve = true;
          return true;
        }
        if (config_.mutation == Mutation::ReadBeforeTrust) continue;
        ready = false;
        if (std::find(c.waiters.begin(), c.waiters.end(), a.id) == c.waiters.end()) c.waiters.push_back(a.id);
      }
      if (!ready && !(a.walksAgain && config_.mutation == Mutation::WalksAgainAtOnce)) return false;
      if (std::exchange(a.walksAgain, false)) {  // now its frame's unit may host what it makes
        adopt(a);
        a.reresolve = true;
        return true;
      }
      a.phase = Phase::Admitting;
      return true;
    }
    case Phase::Admitting:
      return admitUnits(a, winner);
    case Phase::Recorded:
      return submitUnits(a);
    case Phase::Final:
      finalCheck(a);
      return a.phase != Phase::Final;
    default:
      return false;
  }
}

Core::Head Core::head(std::uint32_t stream) const {
  const Stream& st = streams_.at(stream);
  const Attempt* a = st.head < st.positions.size() ? attempt(st.positions[st.head].current) : nullptr;
  if (!a || a->death != Death::None) return {st.head};
  return {st.head, a->phase};
}

// Read from what is there: the first position's last round is clean (each retry before it may have met one more size
// nobody had learned) or committed, or a later one has begun (so the window was open).
bool Core::windowOpen(const Stream& st, std::uint32_t end) const {
  if (!config_.firstAlone || config_.mutation == Mutation::WindowOpensAtOnce) return true;
  if (st.head) return true;
  const Attempt* a = attempt(st.positions[0].current);
  const Phase opens = config_.mutation == Mutation::WindowOpensAtSubmit ? Phase::Submitted : Phase::Final;
  if (a && a->death == Death::None &&
      (a->phase >= opens || (config_.mutation == Mutation::WindowOpensAtRetry && a->rounds.size() > 1))) return true;
  for (std::uint32_t p = 1; p < end; ++p)
    if (const Position& later = st.positions[p]; later.tried) return true;
  return false;
}

bool Core::behindNext(const Attempt& a) const {
  const Stream& st = streams_[a.stream];
  return config_.firstAlone && !a.pos && a.cls == Class::Master && st.positions.size() > 1 && st.positions[1].describing &&
         config_.mutation != Mutation::FirstWalksUntold;
}

// More would wait their turn on the GPU with their memory held, and be thrown away when an author edits. The streams of a
// class share the GPU and the memory (a film's chunks are drawn two at a time), so the count is of them all, the nearest to
// each one's head first. Only those before it count, so a head never waits, and one that begins again waits for nothing
// that waits for it. A start does not wait: its verdict has to be there by its turn.
bool Core::enoughBefore(std::uint32_t stream, std::uint32_t pos) const {
  const Turn t = turnOf(stream, pos);
  const Stream& st = streams_.at(t.stream);
  const auto told = st.enough.find(st.positions[t.pos].shape);
  std::uint32_t enough = told == st.enough.end() ? config_.untold : told->second;
  // A bound on frames is for the memory each holds, of which what makes ahead has little.
  const std::uint32_t most = t.frame ? jobs_.at(st.job).spec.begun : 0;
  if (!(enough || most) || (t.frame && pos == st.head) || std::ranges::binary_search(st.starts, t.pos)) return false;
  const std::uint64_t at = distance(stream, pos) >> 1;
  std::uint32_t before = 0, frames = 0;
  const auto held = [&] { return (enough && before >= enough) || (most && frames >= most); };
  for (const std::uint32_t si : openStreams_) {
    const Stream& of = streams_[si];
    const std::uint32_t its = of.makesFor.value_or(si);
    if (its != t.stream && (jobs_.at(of.job).spec.cls != jobs_.at(st.job).spec.cls || config_.mutation == Mutation::EnoughForEachStream)) continue;
    if (of.makesFor && config_.mutation == Mutation::AheadUncounted) continue;
    for (std::uint32_t p = of.head; p < of.positions.size() && !held(); ++p) {
      if (of.positions[p].committed) continue;
      // Of two as near, what is made ahead comes before the frames, and the lower stream first.
      if (std::tuple(distance(si, p) >> 1, !of.makesFor, its, p) >= std::tuple(at, t.frame, t.stream, pos)) break;
      const Attempt* a = attempt(of.positions[p].current);
      // A frame counts those of its own stream that have yet to begin, and what is to be made ahead of them. What makes ahead is
      // held back only by what has begun: a frame that waits for it holds nothing.
      bool counts = t.frame && its == t.stream;
      if (a && a->death == Death::None && (t.frame || a->phase != Phase::Candidate || !behindMade(si, p))) counts = a->phase < Phase::Final;
      before += counts, frames += counts && !of.makesFor;
    }
  }
  // Of the streams of a job as near to their heads, the winner's need not be the lowest, and what the winner is to have waits for
  // nothing: another would give way to it, and it wouldn't begin.
  if (!held()) return false;
  const auto w = t.frame || config_.mutation == Mutation::AheadWinnerCounts ? std::nullopt : winnerHead();
  return !w || *w != std::pair(JobId(stream), pos);
}

// The nearest start alone counts: one behind another goes ahead beside it. One before the head is committed, so the head
// never waits, and what waits has no attempt: it holds nothing that the start could need.
bool Core::behindStart(const Stream& st, std::uint32_t pos) const {
  const auto next = std::ranges::upper_bound(st.starts, pos);
  if (next == st.starts.begin() || config_.mutation == Mutation::StartOpensAtOnce) return false;
  const std::uint32_t start = next[-1];
  if (start == pos || start < st.head || st.positions[start].shown) return false;
  if (config_.mutation == Mutation::StartOpensAtSubmit)
    if (const Attempt* a = attempt(st.positions[start].current); a && a->phase >= Phase::Submitted) return false;
  return true;
}

bool Core::leadsShot(const Attempt& a) const {
  const Turn t = turnOf(a.stream, a.pos);
  const Stream& st = streams_[t.stream];
  return std::ranges::binary_search(st.starts, t.pos) && !st.positions[t.pos].shown;
}

// The rounds a recorded start passes get no credit until it has some, though they would fit where it doesn't: a start's time
// is not known, so it counts as T_q, and light frames taking each other's place would keep the backlog too long for it up to
// its own turn. So it waits for what is outstanding and one round of the winner's, and the GPU has work meanwhile: with
// Config::mastersAhead it is granted behind the last of that. Every stream's rounds count, since they share the backlog, but
// only of its class: a master that an edit waits for may not wait for a start which that edit holds back.
bool Core::passedByStart(const Attempt& a) const {
  if (config_.mutation == Mutation::StartWaitsItsTurn || leadsShot(a) || isWinner(a)) return false;
  return std::ranges::any_of(attempts_, [&](const auto& x) {
    const Attempt& o = x.second;
    if (o.death != Death::None || o.phase != Phase::Recorded || !leadsShot(o) || effClass(o) != effClass(a)) return false;
    if (config_.mutation != Mutation::StartRefusedIsPassed) return true;
    std::uint64_t cost = 0;
    for (const Unit& u : o.rounds.back().units) cost += u.spec.estimate;
    return ledger_.fits(effClass(o), cost) || mastersMayWait();
  });
}

void Core::startAttempts() {
  // One position: described first, then given an attempt.
  const auto startAt = [&](JobId jid, std::uint32_t si, std::uint32_t p, bool begins = true) {
    Stream& st = streams_[si];
    Position& pos = st.positions[p];
    if (pos.committed || pos.stopped || pos.current || pos.returning) return;
    if (!pos.described) {
      if (!pos.describing) {
        pos.describing = true;
        Effect d;
        d.kind = Effect::Kind::Describe;
        d.job = jid;
        d.stream = si;
        d.pos = p;
        d.flag = behindStart(st, p);
        emit(d);
      }
      return;
    }
    const Turn t = turnOf(si, p);
    // While its head waits for other programs, what the stream made beyond it would only take from what there is.
    if (const auto o = others_.find({t.stream, streams_[t.stream].head}); o != others_.end() && o->second.next > nowNs_) return;
    if (!begins || (behindStart(streams_[t.stream], t.pos) && (t.frame || config_.mutation != Mutation::AheadOpensAtOnce)) || behindMade(si, p) ||
        (config_.mutation != Mutation::BeginsPastEnough && enoughBefore(si, p)))
      return;
    Attempt a;
    a.id = ++nextAttempt_;
    a.job = jid;
    a.stream = si;
    a.pos = p;
    a.cls = jobs_.at(jid).spec.cls;
    bool again = std::exchange(pos.tried, true);  // a re-admission is cold
    if (config_.mutation == Mutation::AttemptSearchesRecords)
      for (const auto& [id, r] : attRecords_) again |= r.job == jid && r.stream == st.index && r.pos == p;
    a.cold = (again || pos.learned > 0) && config_.mutation != Mutation::ReplayWarmAgain;
    a.lastAsk = pos.lastAsk;
    a.exact = pos.exactReplay;
    attRecords_[a.id] = AttemptRecord{jid, st.index, p, a.cold, Cause::None};
    pos.current = a.id;
    tally_.add(&CoreCounters::attempts);
    editsAlive_ += a.cls == Class::Edit;
    attempts_[a.id] = std::move(a);
    orderStands_ = false;
    guard(attempts_[pos.current], false);
  };
  if (config_.conservative) {
    // The baseline: one attempt at a time on the device, the winner's head, nothing ahead of it described. An edit's
    // head does not wait behind a master that has submitted nothing (S5): the master is revoked and runs again after
    // (a master blocked by the edit reserve or the load guard would otherwise wait for the edit it keeps out).
    const auto w = winnerHead();
    const bool editHead = w && jobs_.at(streams_[w->first].job).spec.cls == Class::Edit;
    for (auto& [id, a] : attempts_) {
      if (a.death != Death::None || a.phase == Phase::Committed) continue;
      if (editHead && effClass(a) == Class::Master && revocableAttempt(a)) {
        tally_.add(&CoreCounters::conservativeYields);
        cause(a, Cause::Revoked);
        kill(a, Death::Revoked);
        continue;
      }
      return;
    }
    if (w) startAt(streams_[w->first].job, w->first, w->second);
    return;
  }
  // The nearest to their heads first, whichever stream they are of (enoughBefore).
  struct Open {  // a stream that has positions to give, how many from its head, and how many of them begin
    std::uint32_t stream = 0, described = 0, begun = 0, made = 0;  // `made`: the next of the stream that makes ahead of it
  };
  std::vector<Open> open;
  std::uint32_t furthest = 0;
  for (const std::uint32_t si : openStreams_) {
    const Stream& st = streams_[si];
    const Job& j = jobs_.at(st.job);
    if (j.stopped || st.finishing || st.finished || st.makesFor) continue;
    const std::uint32_t end = std::min<std::uint32_t>(std::uint32_t(st.positions.size()), st.head + j.spec.window);
    if (st.head >= end) continue;
    const std::uint32_t n = end - st.head;
    const bool narrow = n > 1 && !windowOpen(st, end);
    // While the first is alone: a master's next, whose wants it waits for, and the rest once the first is on the GPU, where they
    // take no thread from it.
    const Attempt* first = narrow ? attempt(st.positions[0].current) : nullptr;
    const std::uint32_t told = !narrow || (first && first->phase >= Phase::Submitted) ? n : j.spec.cls == Class::Master ? 2 : 1;
    open.push_back({si, told, narrow ? 1 : n, st.madeBy ? streams_[*st.madeBy].head : 0}), furthest = std::max(furthest, told);
  }
  for (std::uint32_t d = 0; d < furthest; ++d)
    for (Open& o : open) {
      if (d >= o.described) continue;
      const Stream& st = streams_[o.stream];
      if (st.madeBy)  // what is made ahead of a frame before the frame
        for (const Stream& m = streams_[*st.madeBy]; o.made < m.positions.size() && m.positions[o.made].of <= st.head + d; ++o.made)
          startAt(st.job, *st.madeBy, o.made, d < o.begun);
      startAt(st.job, o.stream, st.head + d, d < o.begun);
    }
}

void Core::commitHeads() {
  for (const std::uint32_t si : openStreams_) {
    Stream& st = streams_[si];
    if (st.committing || st.finishing) continue;
    Job& j = jobs_.at(st.job);
    if (j.stopped) continue;
    if (st.head >= st.positions.size()) continue;
    Position& p = st.positions[st.head];
    Attempt* a = attempt(p.current);
    if (!a || a->phase != Phase::Eligible || a->death != Death::None) continue;
    a->phase = Phase::Committing;
    a->commitReq = next();
    st.committing = true;
    Effect c;
    c.kind = Effect::Kind::Commit;
    c.job = st.job;
    c.stream = si;
    c.pos = st.head;
    c.att = a->id;
    c.req = a->commitReq;
    c.value = a->surface >= 0 ? std::uint64_t(a->surface) : ~std::uint64_t(0);
    Pending pd;
    pd.att = a->id;
    pd.stream = si;
    pd.kind = Effect::Kind::Commit;
    pending_[c.req] = pd;
    emit(c);
  }
}

void Core::finishStreams() {
  std::vector<std::uint32_t> over;  // those with no sink to end
  for (const std::uint32_t si : openStreams_) {
    Stream& st = streams_[si];
    if (st.finishing || st.committing) continue;
    const Job& j = jobs_.at(st.job);
    if (st.makesFor) {
      const Stream& f = streams_[*st.makesFor];
      if (j.stopped || (st.head >= st.positions.size() && f.head >= f.positions.size() && !f.open)) over.push_back(si);
      continue;
    }
    const bool complete = st.head >= st.positions.size() && (!st.open || config_.mutation == Mutation::DryStreamEnds);
    if (!complete && !j.stopped) continue;
    st.finishing = true;
    Effect f;
    f.kind = Effect::Kind::Finish;
    f.stream = si;
    f.job = st.job;
    emit(f);
  }
  for (const std::uint32_t si : over) finished(si);
}

// S3's claim row (ruled 2026-12-14). A producer is runnable for a key when the product's last write is submitted, or
// when its attempt holds everything it needs to record and submit that write (every unit of its round admitted, or
// grown when it continues a frame) and is neither parked nor waiting on anything: no unit waiting for room, an
// admission or a growth, no claim of its own pending, not instantiating, not draining. A wait for credit is not among
// the ruled states (it ends as the backlog completes, independent of the winner): a unit waiting only for credit stays
// runnable.
bool Core::producerRunnable(const Attempt& p, Key key) const {
  if (p.death != Death::None || p.reresolve || p.rounds.empty()) return false;
  const Round& r = p.rounds.back();
  std::optional<std::uint32_t> k;
  for (std::uint32_t i = 0; i < r.units.size(); ++i)
    if (writes(r.units[i], key)) k = i;
  if (!k) return false;
  const Unit& pu = r.units[*k];
  // The last write is submitted, and no verdict asks for it again: its completion ends the wait.
  if (pu.submitted && !pu.retry && !pu.reject) return true;
  switch (p.phase) {
    case Phase::Admitting:
    case Phase::Preparing:
    case Phase::Recording:
    case Phase::Recorded:
    case Phase::Submitted: break;
    default: return false;  // a candidate, instantiating, waiting on its own claims, draining
  }
  // Its units are submitted once every unit of the round is recorded (Phase::Recorded), so what it needs to submit the
  // last write is every unit of the round.
  for (std::uint32_t i = 0; i < r.units.size(); ++i) {
    const Unit& u = r.units[i];
    const bool holds = u.spec.continues < 0 ? u.admitted : (u.grownOk || u.admitted);
    if (!holds || u.wait != Unit::Wait::None) return false;
  }
  return true;
}

// The winner waits on a claim only while that wait is certain to end without anything the winner must cause: its
// producer is runnable for the key. Otherwise the winner takes the claim over: the producer's attempt is revoked (S4:
// submitted work drains, effect leases return first, the rest is dropped; its unsubmitted claims are abandoned, so a
// bound product is abandoned and the store makes a fresh one), and the winner, re-resolving, claims the next
// generation and produces it. Evaluated at every step, so a producer that parks or starts waiting after the winner's
// check is taken over at that event. Once the winner produces, the same holds for every claim it reads.
void Core::winnerClaims() {
  if (config_.mutation == Mutation::WinnerWaitsOnParked) return;
  Attempt* w = attempt(winnerAttempt());
  if (!w || w->death != Death::None) return;
  std::vector<AttemptId> victims;
  for (const auto& [key, gen] : w->reads) {
    const auto it = claims_.find(key);
    if (it == claims_.end()) continue;
    const Claim& c = it->second;
    if (c.gen != gen || c.producer == w->id) continue;
    if (c.state == ClaimState::Trusted || c.state == ClaimState::Failed || c.state == ClaimState::Abandoned) continue;
    const Attempt* p = attempt(c.producer);
    if (!p || p->death != Death::None) continue;  // its abandonment wakes the winner
    // Its last write is submitted (in whatever round wrote it; a verdict asking for it again fails the claim): wait.
    if (c.state == ClaimState::Submitted) continue;
    if (producerRunnable(*p, key)) {  // runnable before its submit: the case the rule keeps from a takeover
      if (!w->waitedRunnable) tally_.add(&CoreCounters::runnableWaits);
      w->waitedRunnable = true;
      continue;
    }
    // A revocation abandons all its claims; one the winner reads that it has submitted is waited on until it settles
    // (trusted or failed, neither needing the winner), and the takeover is taken at that event.
    // Not reached in M1's worlds (winner-reads-submitted-sibling closes with it unreached); M2's two-job world, where
    // another job's earlier serial holds the trust count, decides it.
    bool readsSubmitted = false;
    for (const auto& [k2, g2] : w->reads) {
      const auto i2 = claims_.find(k2);
      readsSubmitted |= i2 != claims_.end() && i2->second.gen == g2 && i2->second.producer == p->id &&
                        i2->second.state == ClaimState::Submitted;
    }
    if (readsSubmitted) {
      tally_.add(&CoreCounters::siblingWaits);
      continue;
    }
    if (p->phase == Phase::WaitingClaims) tally_.add(&CoreCounters::chainTakeovers);
    else tally_.add(&CoreCounters::parkTakeovers);
    victims.push_back(p->id);
  }
  for (AttemptId v : victims) takeOver(*w, v);
}

// `w` takes over every claim it reads whose producer is `victim`: the victim's attempt is revoked (S4: its submitted
// work drains, its effect leases return first, the rest is dropped; its unsubmitted claims are abandoned), and the
// generation moves to `w`'s instance at once, so no other attempt claims it first; `w` restarts to produce it.
void Core::takeOver(Attempt& w, AttemptId victim) {
  Attempt* p = attempt(victim);
  if (!p || p->death != Death::None) return;
  std::vector<Key> keys;
  for (const auto& [key, gen] : w.reads)
    if (claims_.at(key).gen == gen && claims_.at(key).producer == victim) keys.push_back(key);
  tally_.add(&CoreCounters::takeovers);
  if (isWinner(w)) lostToWinner(*p);
  cause(*p, Cause::Revoked);
  kill(*p, Death::Revoked);  // abandons its unsubmitted claims and wakes `w` to re-resolve
  for (Key key : keys) {
    Claim& c = claims_.at(key);
    if (c.state != ClaimState::Abandoned) continue;
    pastReaders_.push_back(ReaderCount{key, c.gen, std::uint32_t(c.consumers.size())});
    ++c.gen;
    c.state = ClaimState::Claimed;
    c.early = false;
    c.producer = w.id;
    c.consumers.clear();
    std::erase(c.waiters, w.id);
    std::erase_if(w.reads, [&](const auto& kg) { return kg.first == key; });
    w.claims.emplace_back(key, c.gen);
  }
  adopt(w);  // it restarts to produce what it took over, and a restart never hands a claim back
  w.reresolve = true;
}

// ---- Classes (S5) and the edit's dependencies ---------------------------------------------------------------------

// Under Inherit, a master whose claim an edit (or a master lent an edit's class) waits on takes the edit's class for
// its whole round: it is admitted, ordered and granted as edit work (S3, "Priority follows dependency").
std::set<AttemptId> Core::lentEdit() const {
  std::set<AttemptId> lent;
  if (config_.editDependency != EditDependency::Inherit || config_.mutation == Mutation::NoEditDependency) return lent;
  if (!editsAlive_) return lent;
  for (bool grew = true; grew;) {
    grew = false;
    for (const auto& [id, a] : attempts_) {
      if (a.death != Death::None || !(a.cls == Class::Edit || lent.count(id))) continue;
      for (const auto& [key, gen] : a.reads) {
        const auto it = claims_.find(key);
        if (it == claims_.end() || it->second.gen != gen) continue;
        const ClaimState st = it->second.state;
        if (st == ClaimState::Trusted || st == ClaimState::Failed || st == ClaimState::Abandoned) continue;
        const Attempt* p = attempt(it->second.producer);
        if (p && p->death == Death::None && p->cls == Class::Master && lent.insert(p->id).second) grew = true;
      }
    }
  }
  return lent;
}

Class Core::effClass(const Attempt& a) const {
  if (a.cls == Class::Edit || config_.editDependency != EditDependency::Inherit) return a.cls;
  return lentEdit().count(a.id) ? Class::Edit : Class::Master;
}

// Edit attempts (or masters lent an edit's class) whose current round is not yet submitted: while any is, no master
// unit is granted (S5, S6).
std::uint32_t Core::editUnsubmitted() const {
  if (!editsAlive_) return 0;
  const std::set<AttemptId> lent = lentEdit();
  std::uint32_t n = 0;
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || !(a.cls == Class::Edit || lent.count(id))) continue;
    if (a.phase < Phase::Submitted) ++n;
  }
  return n;
}

// An edit item is admissible: an edit attempt (or one lent an edit's class) with a unit of its current round not yet
// admitted or grown. While one is, no master unit asks for admission or growth (S5).
bool Core::editAdmissible() const {
  // S5 applied to the position across the cold gap, not a new class rule: between a refused edit attempt's death and
  // its successor's admission no edit attempt is live, yet the edit's work is, so a master admitted in that gap would
  // take the room its record-time charge needs again. Once the successor is admitted, S5's attempt rule covers it until
  // it submits; the block ends when the position records, commits, or its job ends by any route.
  for (const auto& [s, p] : bindPending_)
    if (jobs_.at(streams_[s].job).spec.cls == Class::Edit) return true;
  const std::set<AttemptId> lent = lentEdit();
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || a.phase != Phase::Admitting || a.rounds.empty()) continue;
    if (!(a.cls == Class::Edit || lent.count(id))) continue;
    for (const Unit& u : a.rounds.back().units)
      if (!u.admitted || !u.grownOk) return true;
  }
  return false;
}

// The unit of `p`'s current round that publishes `key` is submitted or being submitted (its last write is on its way).
bool Core::unitSubmittedOrSubmitting(const Attempt& p, Key key) const {
  if (p.rounds.empty()) return false;
  for (const Unit& u : p.rounds.back().units)
    if (writes(u, key)) return u.submitted || u.submitting;
  return false;
}

// Under Takeover: an edit that reads a claim whose producer is a master that has not submitted the product's last
// write takes it over (S3's takeover, widened from the winner's to any edit's over a master), so no edit waits on
// master work that the edit's own gate (S5, S6) holds back. A producer whose last write is submitted or being
// submitted is waited on (that ends without the edit). The rework is the producer's unsubmitted round, counted.
void Core::editClaims() {
  if (config_.editDependency != EditDependency::Takeover || config_.mutation == Mutation::NoEditDependency) return;
  if (std::ranges::none_of(openJobs_, [&](JobId id) { return jobs_.at(id).spec.cls == Class::Edit; })) return;
  for (const AttemptId id : std::vector(priority())) {  // a copy: a takeover ends attempts
    Attempt* e = attempt(id);
    if (!e || e->death != Death::None || e->cls != Class::Edit) continue;
    std::vector<AttemptId> victims;
    for (const auto& [key, gen] : e->reads) {
      const auto it = claims_.find(key);
      if (it == claims_.end() || it->second.gen != gen || it->second.producer == e->id) continue;
      const ClaimState st = it->second.state;
      if (st != ClaimState::Claimed && st != ClaimState::Admitted && st != ClaimState::Bound) continue;
      const Attempt* p = attempt(it->second.producer);
      if (!p || p->death != Death::None || p->cls != Class::Master) continue;
      if (unitSubmittedOrSubmitting(*p, key)) continue;
      if (std::find(victims.begin(), victims.end(), p->id) == victims.end()) victims.push_back(p->id);
    }
    for (AttemptId v : victims) {
      tally_.add(&CoreCounters::editTakeovers);
      tally_.job(attempt(v)->job, &JobCounts::takenOver);
      takeOver(*e, v);
    }
  }
}

void Core::pump() {
  for (int pass = 0; pass < 256; ++pass) {
    const std::size_t before = out_->size();
    const auto head = winnerHead();
    reserveStep();
    settleLead();
    coverWinner();
    editClaims();
    winnerClaims();
    closePassed();
    finishStreams();
    commitHeads();
    settleRanges();
    startAttempts();
    bool changed = false;
    const AttemptId w = winnerAttempt();
    const std::vector<AttemptId> order = priority();  // a copy: a step of one attempt can have the order made again
    for (AttemptId id : order)
      if (Attempt* a = attempt(id)) changed |= advance(*a, id == w);
    if (!changed && out_->size() == before && head == winnerHead()) break;  // a lead passed in this pass is settled
  }
  // An admission waiting at the pool's bound with nothing in flight: no completion will call its waiter (the layer calls
  // it only once its retry gets further), so the reclaim step is asked now (gpu.h, "Release").
  // A waiter counts while the layer keeps it, whether or not its attempt lives: the waiter of a cancelled attempt is
  // answered only by the room it waits for, and nothing is quiescent until it is.
  if (unwindReclaimDue()) {
    reclaimDue_ = true;
    maybeReclaim();
  } else if (config_.reclaimThread) {
    if (ticketWaiters_ || winnerRoomWait() || !bindWaiting_.empty()) maybeReclaim();
  } else {
    bool waiting = false;
    for (const auto& [id, a] : attempts_)
      for (const Round& r : a.rounds)
        for (const Unit& u : r.units) waiting |= u.wait == Unit::Wait::Room || u.wait == Unit::Wait::GrowDone;
    for (const auto& [req, p] : pending_)
      waiting |= p.roomWait && config_.mutation != Mutation::ReclaimForLiveOnly &&
                 !(p.kind == Effect::Kind::Record && config_.mutation == Mutation::BindAloneNoReclaim);
    for (const auto& [id, a] : attempts_) waiting |= a.death == Death::None && a.loadWait;
    waiting |= winnerRoomWait() || !bindWaiting_.empty();  // a refused bind's room condition included
    if (waiting) maybeReclaim();
  }
  // A queued copy whose debt no attempt will carry (its job stopped or cancelled, nothing left to submit) is drained by
  // a flush, which needs no grant: no debt is left without a serial to retire it (S6).
  if (ledger_.uncarriedDebt()) {
    // ... and when a resident wait would strand it: its staging returns only once a serial carries it.
    bool carrier = false, residentWait = false;
    for (const auto& [id, a] : attempts_) carrier |= a.death == Death::None && a.phase != Phase::Committed;
    for (const auto& [id, a] : attempts_) residentWait |= a.death == Death::None && (a.roomShort || a.loadWait);
    if (!carrier || deviceWait() || (residentWait && config_.mutation != Mutation::ResidentWaitStrandsDebt)) flushDebt();
  }
}

// ---- Reads -------------------------------------------------------------------------------------------------------

bool Core::jobDone(JobId id) const {
  auto it = jobs_.find(id);
  return it != jobs_.end() && it->second.finished;
}

Failure Core::failure(JobId id) const {
  auto it = jobs_.find(id);
  return it == jobs_.end() ? Failure::None : it->second.failure;
}

std::string Core::failureText(JobId id) const {
  auto it = jobs_.find(id);
  return it == jobs_.end() ? std::string{} : it->second.text;
}

std::optional<std::pair<std::uint32_t, std::uint32_t>> Core::failedAt(JobId id) const {
  auto it = jobs_.find(id);
  return it == jobs_.end() ? std::nullopt : it->second.failedAt;
}

std::uint32_t Core::committed(JobId id, std::uint32_t stream) const {
  auto it = jobs_.find(id);
  if (it == jobs_.end() || stream >= it->second.streams.size()) return 0;
  return streams_[it->second.streams[stream]].committed;
}

std::uint32_t Core::positions(JobId id, std::uint32_t stream) const {
  const auto it = jobs_.find(id);
  if (it == jobs_.end() || stream >= it->second.streams.size()) return 0;
  return std::uint32_t(streams_[it->second.streams[stream]].positions.size());
}

bool Core::attemptDead(AttemptId id) const {
  const Attempt* a = attempt(id);
  return !a || a->death != Death::None;
}

std::uint64_t Core::lastRoundShare(AttemptId id) const {
  const Attempt* a = attempt(id);
  return a ? streams_[a->stream].lastRound.share[0] + streams_[a->stream].lastRound.share[1] : 0;
}
std::uint64_t Core::lastRound(AttemptId id) const {
  const Attempt* a = attempt(id);
  return a ? streams_[a->stream].lastRound.whole() : 0;
}

Phase Core::phase(AttemptId id) const {
  const Attempt* a = attempt(id);
  return a ? a->phase : Phase::Gone;
}

std::uint32_t Core::attemptLeases(AttemptId id) const {
  const Attempt* a = attempt(id);
  return a ? a->leases : 0;
}

std::int32_t Core::surfaceOf(AttemptId id) const {
  const Attempt* a = attempt(id);
  return a ? a->surface : -1;
}

JobId Core::jobOf(AttemptId id) const {
  if (const Attempt* a = attempt(id)) return a->job;
  auto it = attRecords_.find(id);
  return it == attRecords_.end() ? 0 : it->second.job;
}

AttemptId Core::current(JobId job, std::uint32_t stream, std::uint32_t pos) const {
  auto it = jobs_.find(job);
  if (it == jobs_.end() || stream >= it->second.streams.size()) return 0;
  return streams_[it->second.streams[stream]].positions[pos].current;
}

std::uint32_t Core::liveAttempts() const {
  std::uint32_t n = 0;
  for (const auto& [id, a] : attempts_) n += a.death == Death::None && a.phase != Phase::Committed;
  return n;
}

// S4's waits (core.h). The model's waits are a retry's growth (a unit in GrowDone), an admission's room (a unit in
// Room) and a range's resident room; derived products and surfaces keep no wait on a unit here, and would fall under
// the same holding test.
std::string Core::waitHolds() const {
  const AttemptId w = winnerAttempt();
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None || a.rounds.empty()) continue;
    if (id == w) {
      bool placement = false, grow = false;
      for (const Unit& u : a.rounds.back().units) {
        placement |= u.wait == Unit::Wait::Placement;
        grow |= u.wait == Unit::Wait::GrowDone;
      }
      if (placement && grow) return "two waits: winner waits on both growth and placement";
      continue;
    }
    bool room = false;
    for (const Unit& u : a.rounds.back().units) room |= u.wait == Unit::Wait::Room;
    // (ii) A parked admission is not (i): its ask is a separate request that holds nothing. What its attempt holds
    // meanwhile is revocable, or is a frame its own submitted work uses, which drains at that work's completion.
    if (room && heldBy(a) > 0 && !revocableAttempt(a))
      for (const auto& [fid, f] : frames_) {
        if (f.att != id) continue;
        bool drains = false;
        for (const Unit& u : a.rounds.back().units) drains |= u.frame == fid && u.submitted;
        if (!drains)
          return "wait-hold (ii): attempt " + std::to_string(id) + " parks holding frame " + std::to_string(fid) +
                 ", neither revocable nor used by its submitted work";
      }
  }
  // (ii), resident: a loser whose load was refused waits holding nothing. Its set was let go with the refusal, and it is
  // a candidate, which holds no frame.
  bool residentWait = false;
  for (const auto& [id, a] : attempts_) {
    if (a.death != Death::None) continue;
    residentWait |= a.roomShort || a.loadWait;
    if (a.loadWait && id != w && a.pinned)
      return "wait-hold (ii): attempt " + std::to_string(id) + " waits for a load that was refused and holds its set";
  }
  // (iii) While an attempt waits for resident room, every resident return comes by an event that needs no pool request:
  // a queued copy's staging has a flush in flight (ResidentWaitStrandsDebt leaves it to a later submission), a carried
  // one's returns at its carrier's completion, and a set is let go by its attempts' own ends or the winner's revocation.
  if (residentWait && ledger_.uncarriedDebt() && !flushOut_)
    return "resident (iii): a queued copy's staging returns only with a later submission while an attempt waits for room";
  return {};
}

bool Core::quiescent() const { return openJobs_.empty() && atRest(); }

bool Core::atRest() const {
  // Every request answered (trust marks, room waiters, allocations, flushes) and every submission final: nothing the
  // layer or a sink can still call back about.
  if (!pending_.empty() || !holds_.empty()) return false;
  if (ledger_.backlog || !ledger_.grants.empty()) return false;  // credit or debt not yet returned
  if (!unfinished_.empty()) return false;
  return attempts_.empty() || std::all_of(attempts_.begin(), attempts_.end(), [](const auto& kv) {
           return kv.second.phase == Phase::Committed && kv.second.leases == 0;
         });
}

std::string Core::describe() const {
  std::string o;
  const auto add = [&](const std::string& x) { o += x; };
  add("held " + std::to_string(heldBytes()) + "/" + std::to_string(config_.frameLimit) + " backlog " +
      std::to_string(ledger_.backlog) + " winner " + std::to_string(winnerAttempt()) + " reclaimDue " +
      std::to_string(reclaimDue_) + " reclaimOut " + std::to_string(reclaimOut_) + " inFlight " + std::to_string(inFlight()) + "\n");
  for (const auto& [id, a] : attempts_) {
    add("  att " + std::to_string(id) + " job " + std::to_string(a.job) + " pos " + std::to_string(a.pos) + " " +
        name(a.phase) + (a.productWait ? " parked on product ticket" : "") +
        (a.death != Death::None ? " dead" : "") + " leases " + std::to_string(a.leases) + " held " +
        std::to_string(heldBy(a)) + " units:");
    if (!a.rounds.empty())
      for (const Unit& u : a.rounds.back().units)
        add(" [" + std::to_string(u.spec.bytes) + (u.admitted ? " adm" : "") + " wait" +
            std::to_string(int(u.wait)) + (u.recorded ? " rec" : "") + (u.submitted ? " sub" : "") + "]");
    add("\n");
  }
  for (const auto& [id, h] : holds_)
    for (const auto& [f, of] : h.frames)
      add("  hold of att " + std::to_string(id) + " from frame " + std::to_string(f) + " " + std::to_string(of.bytes) +
          (of.child ? " child" : "") + (h.discarding ? " discarding" : "") + "\n");
  return o;
}

// ---- Digest ------------------------------------------------------------------------------------------------------

namespace {
struct Words {
  std::vector<std::uint64_t>& w;
  std::vector<std::size_t>& reqAt;
  void operator()(std::uint64_t x) { w.push_back(x); }
  // A request token: its value now, ranked among every token present by the caller (core.h's Req).
  void operator()(Req r) {
    reqAt.push_back(w.size());
    w.push_back(rawOf(r));
  }
};
}  // namespace

void Core::digest(std::vector<std::uint64_t>& words, std::vector<std::size_t>& reqAt) const {
  Words h{words, reqAt};
  // reqs_ is not hashed: next() issues above every token present, which is all a successor can tell of it (Req).
  h(nextAttempt_);
  h(attributed_);
  // attributedTag_ is not hashed raw (a processed-event count: every path length to it would be a distinct state). Every
  // rule reads it only against the other attribution marks and pending event tags, never as a count, and the world's
  // digest hashes its rank among them (attributionMarks).
  h(pendingNext_);
  h(countAsked_);
  h(flushOut_);
  h(lead_.deviceTurn);
  h(lead_.productTurn);
  h(lead_.productTurn && lead_.productTurnDevice);
  // The position is the winner's (passLead), hashed for the mutants that keep it.
  if (!lead_.heldOut.empty()) h(std::uint64_t(lead_.of->first) << 32 ^ lead_.of->second ^ 0x401d000000000000ull);
  for (const auto& [s, p] : lead_.heldOut) h(std::uint64_t(s) << 32 ^ p ^ 0x401e000000000000ull);
  h(readmitting_);
  h(reclaimOut_);
  h(reclaimDue_);
  for (const auto& [id, j] : jobs_) {
    h(id);
    h(j.stopped | j.finished << 2);  // a failure is j.failure
    h(std::uint64_t(j.failure));
    h(j.live);
    h(j.lastLive.atOrAfter(attributedTag_));
  }
  for (const Stream& st : streams_) {
    h(st.head);
    h(std::uint64_t(st.positions.size()) << 1 | st.open);
    h(st.committing | st.draining << 1 | st.finishing << 2 | st.finished << 3);
    h(st.lastRound.whole() ^ 0x1a570000ull);
    for (const std::uint64_t s : st.lastRound.share)
      if (s) h(s ^ 0x1a580000ull);
    for (const auto& [shape, n] : st.enough) h(shape ^ std::uint64_t(n) << 32);
    for (const auto& [shot, held] : st.held) h(0x4e1d000000000000ull | std::uint64_t(shot) << 24 | held.inARow << 1 | held.overflowed);
    h(st.drainReq);
    if (st.madeBy) h(st.asked ^ 0x105e1000ull);
    if (st.makesFor)
      for (const Position& p : st.positions) {
        h(p.of ^ 0x105e2000ull);
        for (const Key k : p.makes) h(k ^ 0x105e3000ull);
      }
    for (const Position& p : st.positions)
      h(std::uint64_t(p.current) << 8 | p.described | p.describing << 1 | p.committed << 2 | p.stopped << 3 |
        std::uint64_t(p.learned) << 40 | std::uint64_t(p.refusals) << 4 | std::uint64_t(p.alone) << 38 |
        std::uint64_t(p.bindWait != 0) << 39 |
        std::uint64_t(p.unwindWait) << 36 |
        std::uint64_t(p.countedReplay) << 34 | std::uint64_t(p.reclaimWoke) << 32 | std::uint64_t(p.reclaimDeaf) << 33 |
        std::uint64_t(p.pictures - 1) << 48);
    for (const Position& p : st.positions) {
      h(std::uint64_t(p.lostToWinner) ^ 0x10570000ull);
      h(p.bindWait);
      h(p.refused);
      h(p.returning);
      for (const auto& [i, n] : p.lostNeeds) h(i << 48 ^ n ^ 0x10580000ull);
      if (p.exactReplay) h(0x105a0000ull);
      if (p.lastAsk) h(0x105b1000ull);
      if (p.unwound) h(0x105b4000ull);
      if (p.starved) h(0x105b7000ull);
      if (p.refusedRound) h(p.refusedRound ^ 0x105b5000ull);
      if (p.tried) h(0x105d0000ull);
      if (p.shown && !st.starts.empty()) h(0x105d1000ull);
      for (std::uint64_t r : p.noLoanUnits) h(r ^ 0x10590000ull);
      for (std::uint64_t r : p.holdNoLoan) h(r ^ 0x10560000ull);
    }
    for (auto s : st.surfaces) h(std::uint64_t(s));
    for (auto o : st.surfaceOwner) h(o);
  }
  for (const auto& [id, a] : attempts_) {
    h(id);
    if (a.lastAsk) h(0x105b2000ull);
    if (a.exact) h(0x105b6000ull);
    if (a.walksAgain) h(0x105b8000ull);
    if (a.resized) h(0x105b3000ull);
    h(std::uint64_t(a.phase) | std::uint64_t(a.death) << 8 | std::uint64_t(a.leases) << 16 | std::uint64_t(a.cold) << 32 |
      std::uint64_t(a.reresolve) << 33 | std::uint64_t(a.holdsOutput) << 34 |
      std::uint64_t(a.sourcesLost) << 36 | std::uint64_t(a.coverDeferred) << 37 | std::uint64_t(bool(a.productWait)) << 38 |
      std::uint64_t(a.cancelAsked) << 39);
    // The counters and the bookkeeping that feeds them are the Tally's, which no decision reads (core.h): out of the
    // digest. coverLatch decides only under its mutant, and is digested only there.
    if (config_.mutation == Mutation::CoverWaitLatched) h(a.coverLatch);
    h(a.retries);
    for (Key k : a.adopted) h(k ^ 0xad00000000ull);
    for (Key k : a.kept) h(k ^ 0xad20000000ull);
    if (a.askAgain != Obstacle::None) h(std::uint64_t(a.askAgain) ^ 0xad10000000ull);
    h(a.req);
    if (a.productWait) {
      h(a.productWait);
      h(std::uint64_t(a.productObstacle));
      h(a.productRequest);
    }
    h(a.commitReq);
    h(std::uint64_t(a.surface + 1));
    for (const Round& r : a.rounds) {
      h(0xabcdull | std::uint64_t(r.reads) << 32);
      for (const Unit& u : r.units) {
        h(u.frame);
        if (u.wait == Unit::Wait::Room) {
          h(u.requestBytes);
          h(std::uint64_t(u.obstacle));
          h(u.postponed);
        }
        if (u.kept) {
          h(0x4b45505400000000ull | std::uint64_t(u.obstacle));
          h(u.requestBytes);
          h(u.remake);
          h(u.postponed);
        }
        h(u.req);
        h(u.grant);
        h(u.trustReq);
        if (u.deviceAsk) h(0x105c0000ull);
        h(std::uint64_t(u.wait) | u.admitted << 8 | u.grownOk << 9 | u.roomSeen << 10 | u.prepared << 11 |
          u.preparing << 12 | u.recording << 13 | u.recorded << 14 | u.recLive << 15 | u.submitting << 16 |
          u.submitted << 17 | u.done << 18 | u.dropped << 19 | u.retry << 20 | u.reject << 21 | u.trustAsked << 22 |
          u.trusted << 23 | std::uint64_t(u.growDone ? 1 + *u.growDone : 0) << 24 | std::uint64_t(u.outcome) << 28);
        if (!u.holdRefused.empty()) h(0x105e0000ull);
        if (u.early) h(0x106e0000ull);
        if (u.noLoanAsked && !u.admitted) h(0x105f0000ull);  // from the admission on, its frame's (above)
        h(u.serial);
        h(u.segsDone);
        h(u.errors);
        h(u.demand);
        h(u.countBefore);
        h(u.spec.bytes);
        for (const std::uint64_t s : u.spec.share)
          if (s) h(s ^ 0x105fc000ull);
        if (!u.spec.producer)
          for (const Key k : u.spec.publishes) h(k ^ 0x40570000ull);
        h(std::uint64_t(u.regrows) | std::uint64_t(u.refusedDone) << 8 | std::uint64_t(u.granted) << 9 |
          std::uint64_t(u.onChild) << 10);
      }
    }
    for (const auto& [k, g] : a.claims) h(k << 20 ^ g);
    for (const auto& [k, g] : a.reads) h(k << 21 ^ g);
    for (const auto& [k, g] : a.ownReads) h(k << 22 ^ g);
    h(std::uint64_t(a.pinned) | std::uint64_t(a.roomShort) << 1 | std::uint64_t(a.loadAsk) << 2 |
      std::uint64_t(a.loadRefused) << 3 |
      std::uint64_t(a.loadObstacle) << 4 | std::uint64_t(a.loads) << 8 | a.loadRequest << 16);
    h(a.loadWait);
    for (Serial s : a.outstanding) h(s);
    for (Serial s : a.serials) h(s ^ 0x5555);
    for (const auto& [u, d] : a.demands) h(std::uint64_t(u) << 48 ^ d);
  }
  h(genFloor_);
  for (const auto& [k, c] : claims_) {
    h(k);
    h(c.gen << 8 | std::uint64_t(c.state) | std::uint64_t(c.early) << 7);
    h(c.producer);
    for (AttemptId w : c.waiters) h(w);
  }
  for (const auto& [id, r] : ranges_) {
    h(id);
    h(std::uint64_t(r.state) | std::uint64_t(r.trusted) << 8 | r.staging << 16);
    h(r.idleIn);
    h(r.carrier);
    h(r.debt);
    h(r.countBefore);
  }
  for (const auto& [id, c] : sets_) {
    h(id << 8 | c.pins);
    for (const auto& [stream, pos] : c.named) h(std::uint64_t(stream) << 32 | pos);
  }
  for (const IdleSet& i : idle_) {
    bool any = false;
    for (const RangeId id : i.left) {
      if (!listedIn(i, id)) continue;
      if (!std::exchange(any, true)) h(0x1d1e000000000000ull ^ i.id);
      h(id);
    }
  }
  for (const auto& [s, sub] : submissions_) {
    h(s);
    h(sub.final | std::uint64_t(sub.outcome) << 1);
    h(sub.errors);
  }
  for (const auto& [id, f] : frames_) {
    h(id);
    h(f.att);
    h(f.bytes);
    h(f.releasing | std::uint64_t(f.recordings) << 2 | std::uint64_t(f.child) << 40);
    for (const Share& s : f.shares)
      if (s.chunk) h(s.chunk ^ 0x105f8000ull), h(s.bytes), h(s.size << 1 | (s.chunk == stands_[std::size_t(&s - f.shares.data())]));
    if (f.noLoan) h(0x105c0000ull);
  }
  for (const auto& [id, x] : holds_) {
    h(id ^ 0x105d0000ull);
    h(x.discarding | x.frames.size() << 1);
    for (const auto& [f, of] : x.frames) {
      h(f);
      h(of.bytes << 1 | of.child);
    }
  }
  for (const auto& [r, p] : pending_) {
    h(r);
    h(std::uint64_t(p.kind) | std::uint64_t(p.roomWait) << 8 | std::uint64_t(p.onDevice) << 9);
    if (p.onDevice) h(p.att);
    if (p.kind == Effect::Kind::Reclaim) {
      h(p.probe);
      if (p.probe) h(p.returnsEpoch != returnsEpoch_);  // equality matters, not the absolute epoch
    }
    if (p.kind == Effect::Kind::Record) h(std::uint64_t(p.att) << 32 | p.round << 16 | p.unit);
  }
  for (const auto& [r, b] : earlyRoom_) h(r);
  h(ledger_.backlog);
  h(ledger_.editWaiting);
  h(loadPaused_);
  h(reserveHeld_);
  h(lastEditNs_ ? 1 : 0);
  h(editLive_);
  for (const auto& [at, o] : others_)
    h(std::uint64_t(at.first) << 40 | std::uint64_t(at.second) << 24 | std::min<std::uint64_t>((o.next - o.since) / config_.othersGapNs, 0xffff) << 2 |
      o.gone << 1 | (o.next > nowNs_) | std::uint64_t(3) << 62);
  if (config_.mastersAhead) h(lastEditNs_ && nowNs_ < lastEditNs_ + config_.editQuietNs);
  for (const auto& [st, ps] : bindPending_) h(std::uint64_t(st) << 32 | ps | std::uint64_t(1) << 63);
  for (const auto& [r, g] : ledger_.grants) {
    h(r);
    h(g.estimate);
    h(g.serial);
    h(g.debt);
    if (config_.mastersAhead) h(g.submission);
  }
}

}  // namespace palladion::render::loop
