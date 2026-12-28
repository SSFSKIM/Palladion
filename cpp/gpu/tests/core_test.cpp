// The state machines of gpu.h (recording, frame, product, resident range, surface, outcome propagation, error
// attribution, admission and release against a budget), driven through the trace device, which records what it is
// given and runs nothing. The test plays the GPU: it completes submissions in order with the outcome it chooses.
//
// The room's proof set: the cases the medium reads of c33a3227d and ae72c4742, the inventory of the room model's
// disagreements with production (and pins 5-8) and the shared closure turned red, each asserting only what a caller
// observes (what is reported or answered, who is called and how often, what is made). Any restructure of how waiting,
// deficit wakes, lineage or a met cut are recorded keeps them green. One filter runs them all:
//   --gtest_filter=Room.APlacementHeldBehindAGrowthInheritsItsObstaclesAndTheStallIsReported:Room.AStaleTicketsWakeEndsNoWaitingAndTheGrowthCircleIsStillRefused:Room.ALineagesShapeIsTheExactBytesSoAnotherSizeOfTheSameChargeArrives:Room.APassOpenRefusalIsItsOwnRecordingsLineageSoAnotherRecordingsFirstWaits:Room.AStallClosedOnlyByASpeculativeFreeIsJudgedWhenTheFreeCompletes:Room.APlacementsBatchBesideItsOwnBlockedLoanWaitsForTheBatchAndIsServed:Room.S12AFramesLoanSmallerThanTheRefusedChunkIsGivenBackNotAnsweredNever:Room.TheStandingRefusalsGiveBackDecidesTheWholeRequestAgainAndServesIt:Room.AnAttemptALimitCutUndidHandsBackNoLineageAndItsRetryIsAnArrival:Room.ARetryHeldBackAtTheGateKeepsItsLineage:Room.APlacementRefusedForCreditWhoseChunkTheDeviceRefusedIsInTheDevicesStall:Room.ASecondResizeWaitsWhileTheFirstIsInFlightAndNeverIsJudgedFirst:FramePool.ALimitLoweredBeforeAPlacementsUnstartedMakeAnswersTheRegion:Room.AYoungerGrowthThatFitsWaitsBehindAnOlderOneAndTheCircleRefusesTheYoungest:Delivery.AReadbackHoldsTopUpInAStalledScopeAnswersAHolderEnds:Room.AStallLinkedThroughNodesEachHeldByTheOtherAloneIsReported:Room.ACohortsLastExitIsNotAStallBeforeItsRecoveryCompletes:Room.AToldDeviceRecordWhoseTicketWokeKeepsThePressureStepDue:Room.ARegisteredGrowthStillWaitsAfterItsFrameAsksForWhatItHolds:Room.ALocalDeficitItsOwnRoomAnsweredClosesNoGrowthCircle:Room.AServedNormalMakeEndsTheRequestsEarlierLineage:FramePool.ACutAPlacementsMakeMetIsAnsweredBeforeItsCreditIsDecidedAgain:FramePool.AnUnclaimedPlacementsTicketIsCalledAtOnceAndItsRetryWaitsAfresh:Room.AnOlderCallsExitKeepsTheNewerRefusalAnotherCallRecordedOnTheFrame:Room.AGrowthsCallbackIsTakenInWithoutACopyAndRegisteredWhole:Room.AFrameDroppedWithoutAReleaseEndsItsWaiting:FramePool.ACutAPlacementsMakeMetIsAnsweredBeforeItsLocalReservationIsCheckedAgain:Room.AToldRefusalBesideAGrowthWaitsOnWhenTheGrowthIsServed:Room.AGrowWhileItsGrowthWaitsIsACallThatEndsItsToldRefusal:FramePool.AReleasedFramesFinalAnswerStandsAtItsCallsExit:FramePool.APlacementsCutIsAnUncountedPhysicalRefusal:FramePool.ACutPlacementIsAnsweredNotReplayedThoughAnotherCallPlacedItsRegionMeanwhile:FramePool.ADeviceRefusalIsAnsweredForItsRequestThoughTheRetryLacksCredit:Room.ACutsTicketStandsBesideTheGrowthCircleItsExitOpens:Room.AnExitsTicketSamplesItsFramesRoomInTheHoldThatArmedIt:Room.AReadbackHoldAndARuleRefusedRecordAreCallsThatEndTheFramesToldRefusal:Room.APassRefusedAfterItsOpenIsAnsweredAsTheRecordingsCommitFoundTheDevice:Room.ADeviceExitBesideTheGrowthCircleItsMakerKeptOpenIsNoSecondEnd:FramePool.ARecordingTheKeptDeviceRefusalAnswersIsRefusedAsTheDevicesRefusal:Room.APassRefusedAfterADrainSinceItsCommitIsNotAnsweredNever:Room.ARefusedPassesOwnTeardownDoesNotCallItsTicket:Room.AnOwnEventTheRetryMeetsStandsOverTheDevicesRefusalMetFirst:Room.AKeptMakesWaitIsJudgedOnItsOwnChunkNotTheFramesLaterRequest:Room.APassRefusedAfterAGatedDrainOutsideARecoveryIsNotAnsweredNever:Room.APassRefusedAfterARecoveryWithNoFreeIsNotAnsweredNever:Room.APassRefusedAfterARecoveryAndANewMakerSinceItsCommitIsCalledAsItRegisters:Room.ARefusalThatAddsNoChargeWaitsForAReturnUnderABudgetCutBelowItsReservation:FramePool.AKeptRefusalWhoseRequestNeedsExactlyItsBudgetWaitsForAReturn:Room.AKeptRefusalWhoseFramesOwnRoomCameBackIsATicketAndItsRetryPlacesThere:Room.AFreshMakeWithinItsFramesGrownReservationIsCalledByACutThatMakesItImpossible:Room.AReleasedFramesPassRefusedAfterARecoveryIsATicketAndItsRetryReportsTheRelease:Room.ADeviceRefusalACutMadeImpossibleIsCalledAtOnceAndItsRetryAnswersNever:FramePool.ACutWhoseFramesOwnRoomCameBackIsATicketAndItsRetryPlacesThere:Room.AStaleTicketsWakeLeavesANewerRefusalWithTheSameSamplesWaiting:Room.ACutBetweenADecidingRetryAndItsExitCallsTheExitsTicket:Room.AStaleTicketsWakeLeavesANewerRefusalWhoseSamplesItSharesAfterACutBeforeItsRetry:Room.AWakeOfARefusalWithEveryWakeInputOfTheNewerLeavesTheNewerWaiting:Room.ARefusalWokenBesideItsFramesGrowthIsNotCountedOnceTheGrowthIsServed:Room.NoMakerRefusalsAreNotCalledByASpeculativeDrainTheyDidNotSee:Room.AGatedMakersRefusalIsNotCalledByItsOwnSpeculativeDrain
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "../src/guard_layer.h"
#include "../src/lineage.h"
#include "../src/watchdog.h"
#include "builder.h"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <mutex>
#include <algorithm>
#include <map>
#include <unordered_set>
#include <random>
#include <regex>
#include <set>
#include <cstdlib>
#include <functional>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#include <unistd.h>
#endif

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024, MiB = 1024 * KiB;

// The text of an incident the device's record still holds (gpu.h, Device::errors); empty when it holds none of that id.
std::string textOf(Device& d, uint64_t id) {
    for (const Incident& e : d.errors(id ? id - 1 : 0).incidents)
        if (e.id == id) return e.text;
    return {};
}
// A completion's first incident's text.
std::string firstText(Device& d, const Completion& c) { return c.incidents.empty() ? std::string() : textOf(d, c.incidents.front()); }

// `b`'s kept memory to its free (gpu.h, "Release"), by a limit nothing fits under for one reclaim step: what is alive
// after it is no longer explained by what the layer keeps for reuse.
void giveBackKept(Device& d, Budget& b) {
    const uint64_t limit = b.limit();
    b.setLimit(1);
    EXPECT_TRUE(d.reclaim());
    b.setLimit(limit);
    EXPECT_EQ(d.outstanding().spareRanges, 0u);
    EXPECT_EQ(d.outstanding().pendingFrees, 0u);
}

// Product::resize answered None: resized.
bool resized(const Refusal& r) { return !r; }
// A room ticket on `b`'s root marks, for a case that waits for room under it: the refusal of a range as large as its
// limit while anything is charged under it (a wait needs a refusal: there is no bare waiter). Empty when nothing is.
RoomTicket roomTicket(Device& d, Budget& b) {
    if (!b.used()) return {};
    return d.allocate(b, b.limit(), "room ticket")->refused().ticket();
}

struct Fixture {
    std::unique_ptr<TraceDevice> t;
    ~Fixture() {
        // What a case leaves undelivered, deliberately or at a failed assertion, completes cleanly here, so the device
        // closes as the contract asks (gpu.h, Device). The case's recordings went before (declared after this).
        t->completeAll();
        EXPECT_EQ(t->badFrees(), 0u) << "the core freed an allocation that was not alive";
        EXPECT_EQ(t->lifetimeViolations(), 0u) << t->lastLifetimeViolation();
        EXPECT_EQ(detail::budgetUnderruns(t->device()), 0u) << "a budget was credited past what it had charged";
    }
    explicit Fixture(DeviceClass c = DeviceClass::VulkanCore, DeviceOptions o = {}, bool reclaimThread = false) {
        if (!o.budgets.frame) o.budgets.frame = 64 * KiB;
        if (!o.budgets.resident) o.budgets.resident = 64 * KiB;
        if (!o.budgets.derived) o.budgets.derived = 64 * KiB;
        if (!o.budgets.surface) o.budgets.surface = 64 * KiB;
        // A slow host ages nothing that a case left kept: the case of the age sets its own.
        if (o.reclaimKeptMs == DeviceOptions{}.reclaimKeptMs) o.reclaimKeptMs = 600'000;
        o.reclaimThread = reclaimThread;  // by default the reclaim step runs only where a test calls Device::reclaim
        t = TraceDevice::create(c, o);
    }
    Device& d() { return t->device(); }
    std::shared_ptr<Frame> admit(uint64_t scratch = 8 * KiB, uint64_t stream = 0, uint64_t readback = 0,
                                 uint64_t textures = 0, std::vector<std::shared_ptr<Surface>> surfaces = {}) {
        Reservation r;
        r.scratch = scratch, r.stream = stream, r.readback = readback, r.textures = textures, r.surfaces = surfaces;
        Admission a = d().admit(d().frameBudget(), r);
        EXPECT_TRUE(a.frame) << a.what;
        return a.frame;
    }
    // Records every list of `r` (compute, copy, fill, hand-off and timestamp passes; render passes with attachments
    // as their uses say) and ends them.
    static bool recordAll(Recording& r, const PassGraph& g) {
        bool ok = true;
        for (uint32_t l = 0; l < g.lists.size(); ++l) {
            List* list = r.list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
                const PassDecl& pd = g.passes[p];
                switch (pd.kind) {
                    case PassKind::Compute: {
                        PassEncoder* e = list->compute(p);
                        if (!e) return false;
                        e->end();
                        break;
                    }
                    case PassKind::Native: {
                        PassEncoder* e = list->native(p);
                        if (!e) return false;
                        e->end();
                        break;
                    }
                    case PassKind::Render: {
                        std::vector<Attachment> atts;
                        for (uint32_t i = 0; i < pd.useCount; ++i) {
                            const UseDecl& u = g.uses[pd.firstUse + i];
                            if (!(u.stages & (kStageColorTarget | kStageDepthTarget))) continue;
                            Attachment a;
                            a.use = i, a.load = u.access != Access::Write, a.store = u.access != Access::Read;
                            atts.push_back(a);
                        }
                        PassEncoder* e = list->render(p, atts);
                        if (!e) return false;
                        e->end();
                        break;
                    }
                    case PassKind::BuildStructures: {
                        PassEncoder* e = list->build(p);
                        if (!e) return false;
                        e->end();
                        break;
                    }
                    case PassKind::Copy: ok &= list->copy(p, 0, 0, 16); break;
                    case PassKind::Fill: ok &= list->fill(p, 0, 16, 7); break;
                    case PassKind::HandOff: ok &= list->handOff(p); break;
                    case PassKind::Timestamp: ok &= list->timestamp(p); break;
                }
                if (!ok) return false;
            }
            ok &= list->end();
        }
        return ok;
    }
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>& f, const PassGraph& g, const Bindings& b = {},
                                      bool lists = true) {
        auto r = d().record(f, g, b);
        if (lists && r->state() == RecordingState::Recording) EXPECT_TRUE(recordAll(*r, g)) << r->refusal();
        return r;
    }
    Serial submit(const std::shared_ptr<Recording>& r, uint32_t seg) {
        SegmentRef s{r, seg};
        return d().submit({&s, 1});
    }
    Serial submitAll(const std::shared_ptr<Recording>& r) {
        Serial last = 0;
        for (uint32_t s = 0; s < r->segments(); ++s) last = submit(r, s);
        return last;
    }
};

// The unit of a case that counts a budget out in whole parts: 1, 2, 4, every count from 8 to 16, every even one to 32
// and every multiple of 4 to 64 are chunk sizes of the pool's own (gpu.h, "Release"), so each part is charged what the
// case says. In KiB those parts would be rounded up to powers of two and fill the budget early.
constexpr uint64_t kUnit = 128 * KiB;
// Every root's budget `n` units.
DeviceOptions units(uint64_t n = 64) {
    DeviceOptions o;
    o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = n * kUnit;
    return o;
}

std::string outcomes(const std::vector<std::pair<uint32_t, Outcome>>& v) {
    std::string s;
    for (auto& [seg, o] : v) s += std::to_string(seg) + ":" + outcomeName(o) + " ";
    return s;
}

// ---- Classes, facts, modules ----------------------------------------------------------------------------------------

TEST(Device, ReportsItsClassAndFacts) {
    for (DeviceClass c : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
        Fixture f(c);
        EXPECT_EQ(f.d().deviceClass(), c);
        EXPECT_EQ(classOf(f.d().facts()), c);
    }
    EXPECT_STREQ(className(DeviceClass::AppleTile), "apple_tile");
    EXPECT_STREQ(className(DeviceClass::VulkanCore), "vulkan_core");
    EXPECT_EQ(uint32_t(DeviceClass::AppleTile), 1u);
    EXPECT_EQ(uint32_t(DeviceClass::VulkanCore), 2u);
    EXPECT_EQ(classNamed("vulkan_core"), DeviceClass::VulkanCore);
    DeviceFacts f;  // a device that meets neither class does not open
    f.backend = Backend::Vulkan, f.apiVersion = (1u << 22) | (2u << 12), f.requiredFeatures = true;
    EXPECT_FALSE(classOf(f));
    f.backend = Backend::Metal, f.appleGpu = true, f.appleFamily = 6;
    EXPECT_FALSE(classOf(f));
}

// A backend arms only the hooks it names and refuses every other: the trace device has the verdict and the loss, and
// neither the lost completion signal (nothing signals on it) nor the dropped feedback (Metal's).
TEST(Device, TheTraceDeviceArmsTheHooksItNamesAndRefusesTheOthers) {
    using H = detail::BackendImpl::Hook;
    for (DeviceClass c : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
        Fixture f(c);
        detail::BackendImpl& b = detail::backendOf(f.d());
        EXPECT_FALSE(b.armNext(H::LoseCompletionSignal));
        EXPECT_FALSE(b.armNext(H::DropFeedback));
        EXPECT_TRUE(b.armNext(H::FailSubmission));
        EXPECT_TRUE(b.armNext(H::LoseDevice));
    }
}

// Every driver call is counted in its class as well as in the total: the trace device's are memory (a frame's chunk
// made at admission) and nothing else, and it begins no encoder.
TEST(Device, ADriverCallIsCountedInItsClass) {
    Fixture f;
    detail::resetDriverCounts();
    auto frame = f.admit();
    const detail::DriverCounts c = detail::driverCounts();
    uint64_t made = 0, memory = 0, encoders = 0;
    for (size_t r = 0; r < detail::kRoles; ++r) {
        made += c.made[r], encoders += c.encoders[r];
        memory += c.madeOf[size_t(detail::DriverClass::Memory)][r];
    }
    EXPECT_GT(memory, 0u);
    EXPECT_EQ(memory, made);
    EXPECT_EQ(encoders, 0u);
    frame->release();
}

// The float16 facts are Vulkan's feature and float-controls properties, reported only; a trace device of either class
// reports none of them (device_class.h).
TEST(Device, TheFloat16FactsAreFalseOnATraceDeviceOfEitherClass) {
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        Fixture f(c);
        EXPECT_FALSE(f.d().facts().shaderFloat16);
        EXPECT_FALSE(f.d().facts().roundingModeRTEFloat16);
        EXPECT_FALSE(f.d().facts().denormPreserveFloat16);
    }
}

TEST(Device, AValueForAConstantThatTheModuleLacksAndASecondOneAreRefused) {
    Fixture f;
    auto m = std::make_shared<ShaderModule>(*trace::module("m"));
    m->constants = {{"kBodies", 3}};
    EXPECT_TRUE(f.d().computePipeline({.module = m, .entry = "main", .label = "has", .constants = {{"kBodies", 0}}}));
    EXPECT_FALSE(f.d().computePipeline({.module = m, .entry = "main", .label = "lacks", .constants = {{"kBody", 0}}}));
    EXPECT_FALSE(f.d().renderPipeline({.module = m, .vertex = "vs", .label = "lacks", .constants = {{"kBody", 0}}}));
    EXPECT_FALSE(f.d().computePipeline({.module = m, .entry = "main", .label = "twice", .constants = {{"kBodies", 0}, {"kBodies", 0}}}));
}

TEST(Device, APipelineCarriesItsModulesMarks) {
    Fixture f;
    auto marked = f.d().computePipeline({trace::module("k", true, true), "main", "k"});
    auto plain = f.d().computePipeline({trace::module("p"), "main", "p"});
    ASSERT_TRUE(marked && plain);
    EXPECT_TRUE(marked->noContract());
    EXPECT_TRUE(marked->mutationSafe());
    EXPECT_FALSE(plain->noContract());
    EXPECT_FALSE(plain->mutationSafe());
    EXPECT_EQ(marked->module().id, "k");
}

TEST(Device, AMutatedDeviceIsMadeOnlyUnderTheBatterysVariable) {
    DeviceOptions o;
    o.mutation = Mutation::InList;
    unsetenv("PALLADION_GPU_MUTATIONS");
    EXPECT_FALSE(TraceDevice::create(DeviceClass::VulkanCore, o));
    setenv("PALLADION_GPU_MUTATIONS", "1", 1);
    EXPECT_TRUE(TraceDevice::create(DeviceClass::VulkanCore, o));
    unsetenv("PALLADION_GPU_MUTATIONS");
}

TEST(Device, AMutatedAppleDeviceRefusesAnUnmarkedModule) {
    setenv("PALLADION_GPU_MUTATIONS", "1", 1);
    DeviceOptions o;
    o.mutation = Mutation::InList;
    Fixture apple(DeviceClass::AppleTile, o), vk(DeviceClass::VulkanCore, o);
    unsetenv("PALLADION_GPU_MUTATIONS");
    EXPECT_FALSE(apple.d().computePipeline({trace::module("plain"), "main", "plain"}));
    EXPECT_EQ(apple.d().errorCount(), 1u);
    EXPECT_TRUE(apple.d().computePipeline({trace::module("safe", false, true), "main", "safe"}));
    EXPECT_TRUE(vk.d().computePipeline({trace::module("plain"), "main", "plain"}));
}

// The hang rule on every executor (gpu.h, Mutation): under each mutation, a device of either class refuses indirect
// arguments a pass wrote, at record and by the rule's name, and takes a Stream slot's; an unmutated device takes both.
TEST(Device, AMutatedDeviceOfEitherClassRefusesGpuWrittenIndirectArguments) {
    Builder b;
    const uint32_t args = b.scratch(), out = b.scratch();
    b.compute({{args, W, kStageCompute}});
    b.compute({{args, R, kStageIndirect}, {out, W, kStageCompute}});
    const PassGraph gpuWritten = b.build();
    Builder s;
    const uint32_t sargs = s.stream(256, 5), sout = s.scratch();
    s.compute({{sargs, R, kStageIndirect}, {sout, W, kStageCompute}});
    const PassGraph cpuWritten = s.build();
    for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
        for (Mutation m : {Mutation::None, Mutation::InList, Mutation::EarlierList, Mutation::Product, Mutation::Carried,
                           Mutation::Upload, Mutation::TransferWait, Mutation::CompletionAsVisibility}) {
            SCOPED_TRACE(std::string(cls == DeviceClass::VulkanCore ? "vulkan" : "apple") + ", " + mutationName(m));
            DeviceOptions o;
            o.mutation = m;
            setenv("PALLADION_GPU_MUTATIONS", "1", 1);
            Fixture f(cls, o);
            unsetenv("PALLADION_GPU_MUTATIONS");
            auto fr = f.admit(8 * KiB, 1 * KiB);
            auto r = f.d().record(fr, gpuWritten);
            if (m == Mutation::None) {
                EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
            } else {
                EXPECT_EQ(r->state(), RecordingState::Refused);
                EXPECT_NE(r->refusal().find("indirect arguments come only from a Stream slot"), std::string::npos)
                    << r->refusal();
            }
            r->drop();
            ASSERT_FALSE(fr->stream(5, 256).bytes.empty());
            auto rs = f.d().record(fr, cpuWritten);
            EXPECT_EQ(rs->state(), RecordingState::Recording) << rs->refusal();
            rs->drop();
        }
}

// A Native pass records commands no module mark covers, so on a mutated Apple device it is refused unless its
// recording call declares them mutation-safe; elsewhere, and on an unmutated device, it is taken either way.
TEST(Device, AMutatedAppleDeviceRefusesANativePassNotDeclaredMutationSafe) {
    setenv("PALLADION_GPU_MUTATIONS", "1", 1);
    DeviceOptions o;
    o.mutation = Mutation::InList;
    Fixture apple(DeviceClass::AppleTile, o), vk(DeviceClass::VulkanCore, o);
    unsetenv("PALLADION_GPU_MUTATIONS");
    Fixture plain(DeviceClass::AppleTile);
    Builder b;
    const uint32_t s = b.scratch();
    b.pass(PassKind::Native, {{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto run = [&](Fixture& f, NativeSafety safety) {
        auto r = f.d().record(f.admit(), g);
        PassEncoder* e = r->list(0)->native(0, safety);
        if (e) e->end();
        return std::pair{e != nullptr, r->refusal()};
    };
    const auto [undeclared, why] = run(apple, NativeSafety::Undeclared);
    EXPECT_FALSE(undeclared);
    EXPECT_NE(why.find("not declared mutation-safe"), std::string::npos) << why;
    EXPECT_EQ(apple.d().errorCount(), 1u);
    EXPECT_TRUE(run(apple, NativeSafety::MutationSafe).first);
    EXPECT_TRUE(run(vk, NativeSafety::Undeclared).first);
    EXPECT_TRUE(run(plain, NativeSafety::Undeclared).first);
}

// A timestamp whose bracket's check waits (Metal, past the queued wait's hold) reads kTimestampNotYet, and is asked
// again: it then reads its value, or none once the check refused it.
TEST(Device, ATimestampNotYetCheckedIsAskedAgain) {
    for (bool refused : {false, true}) {
        Fixture f;
        Builder b;
        b.timestamp();
        const PassGraph g = b.build();
        auto r = f.d().record(f.admit(), g);
        ASSERT_TRUE(r->list(0)->timestamp(0) && r->list(0)->end());
        const SegmentRef ref{r, 0};
        const Serial s = f.d().submit({&ref, 1});
        EXPECT_FALSE(r->timestamp(0)) << "before its segment completed";
        f.t->timestampChecks(true);
        f.t->complete(s);
        EXPECT_EQ(r->timestamp(0), kTimestampNotYet);
        EXPECT_EQ(r->timestamp(0), kTimestampNotYet) << "still waiting";
        f.t->timestampChecks(false, refused);
        if (refused) EXPECT_FALSE(r->timestamp(0));
        else EXPECT_EQ(r->timestamp(0), (s << 20) + 1);
    }
}

// ---- Validation and the four binding checks -------------------------------------------------------------------------

// A pin that passed its checks as the recording was dropped is not recorded (whole-layer read I1): the drop released the
// recording's pins once, and a pin recorded after would hold the range for as long as the handle lives.
TEST(Record, APinRacingADropIsNotRecorded) {
    Fixture f;
    auto range = f.d().allocate(f.d().residentBudget(), 256, "r");
    ASSERT_TRUE(range->publish());
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build(), {}, false);
    ASSERT_EQ(r->state(), RecordingState::Recording);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Pin);
    Pin got;
    std::thread pinner([&] { got = r->pin(range); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Pin, 5000);
    if (parked) r->drop();
    core.releasePark(detail::Core::ParkPoint::Pin);
    pinner.join();
    ASSERT_TRUE(parked);
    EXPECT_FALSE(got.ok()) << "a pin was recorded on a dropped recording";
    std::weak_ptr<ResidentRange> held = range;
    range.reset();
    EXPECT_TRUE(held.expired()) << "the dropped recording holds the range";
}

// ---- Groups of ranges -----------------------------------------------------------------------------------------------

struct Ranges {
    std::vector<std::shared_ptr<ResidentRange>> all;
    Ranges(Device& d, uint32_t n, bool publish = true) {
        for (uint32_t i = 0; i < n; ++i) {
            all.push_back(d.allocate(d.residentBudget(), 256, "range " + std::to_string(i)));
            if (publish) EXPECT_TRUE(all.back()->publish());
        }
    }
};
std::shared_ptr<Recording> one_pass(Fixture& f) {
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build(), {}, false);
    EXPECT_EQ(r->state(), RecordingState::Recording);
    return r;
}

TEST(Group, IsOfRangesOfItsDeviceWithMemory) {
    Fixture f, other;
    Ranges r(f.d(), 2), theirs(other.d(), 1);
    std::string why;
    const auto refused = [&](std::vector<std::shared_ptr<ResidentRange>> of) {
        why.clear();
        return f.d().group(of, &why) ? std::string("made") : why;
    };
    EXPECT_NE(refused({}).find("names none"), std::string::npos) << why;
    EXPECT_NE(refused({r.all[0], nullptr}).find("null"), std::string::npos) << why;
    EXPECT_NE(refused({r.all[0], theirs.all[0]}).find("another device's"), std::string::npos) << why;
    auto texture = f.d().allocateTexture(f.d().residentBudget(), {Format::R8Unorm, 16, 16, 1, 1, 1, kTexSampled}, "t");
    EXPECT_TRUE(texture->publish());
    auto g = f.d().group(std::vector{r.all[1], r.all[0], r.all[1], texture}, &why);
    ASSERT_TRUE(g) << why;
    EXPECT_EQ(g->size(), 4u);
    auto rec = one_pass(f);
    const auto at = rec->pin(g);
    ASSERT_EQ(at.size(), 4u);
    EXPECT_EQ(at[0], rec->pin(r.all[1]).address);
    EXPECT_EQ(at[1], rec->pin(r.all[0]).address);
    EXPECT_EQ(at[2], at[0]);
    EXPECT_NE(at[3], 0u);
    EXPECT_EQ(at[3], rec->pin(texture).handle);
    auto elsewhere = one_pass(other);
    EXPECT_TRUE(elsewhere->pin(g).empty());
    EXPECT_NE(elsewhere->refusal().find("another device's"), std::string::npos) << elsewhere->refusal();
}

// What is retired is pinned by no recording after, whether the group was found published before or not; the memory stays
// for the recordings that have it and for the group, and goes with the last of them.
TEST(Group, ARetiredRangeIsRefusedByNameAndGoesWithItsLastHolder) {
    Fixture f;
    Ranges r(f.d(), 3);
    const auto used = f.d().residentBudget().used();
    auto g = f.d().group(r.all);
    auto first = one_pass(f);
    ASSERT_EQ(first->pin(g).size(), 3u);
    r.all[1]->retire();
    auto second = one_pass(f);
    EXPECT_TRUE(second->pin(g).empty());
    EXPECT_NE(second->refusal().find("range 'range 1' cannot be pinned: it is retired"), std::string::npos) << second->refusal();
    r.all.clear();
    second->drop();
    EXPECT_EQ(f.d().residentBudget().used(), used) << "the group and the first recording have them";
    g.reset();
    EXPECT_EQ(f.d().residentBudget().used(), used) << "the first recording has the group";
    first->drop();
    first.reset(), second.reset();
    f.t->device().reclaim();
    EXPECT_LT(f.d().residentBudget().used(), used);
}

// A range that another thread retires while a pin reads the group's: that pin may have it, as one made a moment earlier
// would, and the next is refused.
TEST(Group, ARetirementWhileTheRangesAreReadIsSeenByTheNextPin) {
    Fixture f;
    Ranges r(f.d(), 2);
    auto g = f.d().group(r.all);
    auto rec = one_pass(f);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::GroupCheck);
    size_t got = 0;
    std::thread pinner([&] { got = rec->pin(g).size(); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::GroupCheck, 5000);
    if (parked) r.all[0]->retire();
    core.releasePark(detail::Core::ParkPoint::GroupCheck);
    pinner.join();
    ASSERT_TRUE(parked);
    EXPECT_EQ(got, 2u);
    auto next = one_pass(f);
    EXPECT_TRUE(next->pin(g).empty()) << "the group is taken for published after a range of it was retired";
}

TEST(Group, APinRacingADropIsNotRecorded) {
    Fixture f;
    Ranges r(f.d(), 2);
    auto g = f.d().group(r.all);
    auto rec = one_pass(f);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Pin);
    size_t got = 1;
    std::thread pinner([&] { got = rec->pin(g).size(); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Pin, 5000);
    if (parked) rec->drop();
    core.releasePark(detail::Core::ParkPoint::Pin);
    pinner.join();
    ASSERT_TRUE(parked);
    EXPECT_EQ(got, 0u) << "a pin was recorded on a dropped recording";
    std::weak_ptr<ResidentGroup> held = g;
    g.reset();
    EXPECT_TRUE(held.expired()) << "the dropped recording holds the group";
}

// A range that is not published yet is asked for at every pin, and its recording waits for its copy as for one pinned by
// itself; with none left the group is found published.
TEST(Group, AnUploadingRangeIsPinnedAndAnAllocatedOneRefused) {
    Fixture f;
    Ranges r(f.d(), 2, false);
    ASSERT_TRUE(r.all[0]->publish());
    auto g = f.d().group(r.all);
    auto early = one_pass(f);
    EXPECT_TRUE(early->pin(g).empty());
    EXPECT_NE(early->refusal().find("'range 1' cannot be pinned: it is neither uploading nor published"), std::string::npos) << early->refusal();
    ASSERT_TRUE(f.d().stage(r.all[1])->commit());
    ASSERT_EQ(r.all[1]->state(), RangeState::Uploading);
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph graph = b.build();
    for (int k = 0; k < 2; ++k) {
        auto rec = f.record(f.admit(), graph, {}, false);
        ASSERT_EQ(rec->pin(g).size(), 2u) << rec->refusal();
        ASSERT_TRUE(Fixture::recordAll(*rec, graph));
        const Serial s = f.submitAll(rec);
        ASSERT_TRUE(s) << rec->refusal();
        EXPECT_LE(r.all[1]->uploadSerial(), s);
        f.t->complete(s);
        EXPECT_EQ(r.all[1]->state(), RangeState::Published);
    }
}

// However many passes pin a group, a recording keeps it once.
// A texture is as good a member as bytes: its copy orders and can invalidate the reader, and it is refused once retired.
TEST(Group, ATexturesCopyAndRetirementCountAsARangesDo) {
    DeviceOptions o;
    o.transferQueue = true;
    DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
    facts.transferQueue = true;
    Fixture f;
    f.t = TraceDevice::create(DeviceClass::VulkanCore, facts, o);
    Ranges r(f.d(), 1);
    auto texture = f.d().allocateTexture(f.d().residentBudget(), {Format::R8Unorm, 16, 16, 1, 1, 1, kTexSampled}, "t");
    ASSERT_TRUE(f.d().stage(texture)->commit());
    ASSERT_EQ(texture->state(), RangeState::Uploading);
    const auto copy = f.t->pending();
    ASSERT_EQ(copy.size(), 1u);
    auto g = f.d().group(std::vector{r.all[0], texture});
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto reader = f.record(f.admit(), b.build());
    ASSERT_EQ(reader->pin(g).size(), 2u) << reader->refusal();
    const Serial s = f.submitAll(reader);
    ASSERT_NE(s, 0u);
    texture->retire();
    Completion c;
    f.d().onComplete(s, [&](const Completion& x) { c = x; });
    f.t->complete(copy[0], true, "fault");
    f.t->completeAll();
    EXPECT_EQ(c.outcome, Outcome::Invalidated);
    auto later = one_pass(f);
    EXPECT_TRUE(later->pin(g).empty());
    EXPECT_NE(later->refusal().find("'t' cannot be pinned"), std::string::npos) << later->refusal();
}
TEST(Group, IsKeptOnceByARecording) {
    Fixture f;
    Ranges r(f.d(), 2);
    auto g = f.d().group(r.all);
    auto rec = one_pass(f);
    ASSERT_EQ(rec->pin(g).size(), 2u);
    const long holders = g.use_count();
    for (int k = 0; k < 5; ++k) ASSERT_EQ(rec->pin(g).size(), 2u);
    EXPECT_EQ(g.use_count(), holders);
}

TEST(Record, RefusesAGraphThatBreaksARuleNamingIt) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, R, kStageCompute}});
    GraphLabels labels{{"pool"}, {"build"}};
    auto r = f.d().record(frame, b.build(), {}, labels);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("rule 3"), std::string::npos) << r->refusal();
    EXPECT_NE(r->refusal().find("'pool'"), std::string::npos) << r->refusal();
    Completion done;
    r->onDone([&](const Completion& c) { done = c; });
    EXPECT_EQ(done.incidents.size(), 1u) << "a counted error, delivered by onDone since nothing was submitted";
    EXPECT_EQ(f.d().errorCount(), 1u);
}

TEST(Record, BindingsAreInjective) {
    Fixture f;
    auto frame = f.admit();
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    Builder b;
    const uint32_t x = b.product(true), y = b.product(true);
    b.compute({{x, W, kStageCompute}, {y, W, kStageCompute}});
    Bindings bind{{{p, 0, nullptr, 0}, {p, 0, nullptr, 0}}};
    auto r = f.d().record(frame, b.build(), bind);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("two slots are bound to component 0"), std::string::npos) << r->refusal();
    // Two planes of one surface likewise.
    auto planes = f.t->surface({PlaneDesc{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}}}, "s").surface;
    auto sframe = f.admit(1 * KiB, 0, 0, 0, {planes});
    Builder c;
    const uint32_t s1 = c.surface(), s2 = c.surface();
    c.compute({{s1, W, kStageCompute}, {s2, W, kStageCompute}});
    c.handOff({s1, s2});
    Bindings sb{{{nullptr, 0, planes, 0}, {nullptr, 0, planes, 0}}};
    auto r2 = f.d().record(sframe, c.build(), sb);
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("two slots are bound to plane 0"), std::string::npos) << "[" << r2->refusal() << "]";
}

// A product's components become readable together (gpu.h, Product): a recording that produces any of them produces
// every one, or a reader of one it left out would read memory nothing wrote as Complete (or, after a failed
// generation, what a dropped retry declared instead of what an abandoned producer still writes). Refused by name.
TEST(Record, AProducerBindsEveryComponentOfItsProduct) {
    Fixture f;
    const std::vector<ComponentDesc> two{{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 256, {}, "b"}};
    auto p = f.d().product(f.d().derivedBudget(), two, "p");
    Builder b;
    const uint32_t x = b.product(true);
    b.compute({{x, W, kStageCompute}});
    auto r = f.d().record(f.admit(), b.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r->state(), RecordingState::Refused) << "a producer of component 0 alone was accepted";
    EXPECT_NE(r->refusal().find("product 'p' is produced without its component 1: a producer binds every component "
                                "of the product as produced"),
              std::string::npos)
        << r->refusal();
    // The refusal left p as it was; a producer of both its components is then accepted.
    EXPECT_EQ(p->state(), ProductState::Empty);
    Builder both;
    const uint32_t y0 = both.product(true), y1 = both.product(true);
    both.compute({{y0, W, kStageCompute}, {y1, W, kStageCompute}});
    auto r2 = f.d().record(f.admit(), both.build(), Bindings{{{p, 0, nullptr, 0}, {p, 1, nullptr, 0}}});
    EXPECT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
    EXPECT_EQ(p->state(), ProductState::Producing);
}

// A kept slot read by every graph of a frame, as a renderer reads one every frame: what the layer retains of its
// readers (to hold an overwrite until each is submitted) is bounded by the readers still pending, not by the graphs
// that read it, with every handle kept; and the overwrite after them is accepted.
TEST(Record, AKeptSlotsReadersRetainedAreThosePendingThroughThousandsOfCarries) {
    Fixture f;
    auto frame = f.admit();
    Builder w;
    const uint32_t k = w.scratch(256, 9);
    w.slot(k).kept = true;
    w.compute({{k, W, kStageCompute}});
    const PassGraph writer = w.build();
    Builder rd;
    const uint32_t c = rd.scratch(256, 9);
    rd.slot(c).carried = true, rd.slot(c).kept = true;
    rd.compute({{c, R, kStageCompute}, {rd.scratch(256, 1), W, kStageCompute}});
    const PassGraph reader = rd.build();
    std::vector<std::shared_ptr<Recording>> kept;
    kept.push_back(f.record(frame, writer));
    ASSERT_NE(f.submitAll(kept.back()), 0u);
    f.t->completeAll();
    size_t most = 0;
    for (int i = 0; i < 3000; ++i) {
        kept.push_back(f.record(frame, reader));
        ASSERT_EQ(kept.back()->state(), RecordingState::Recording) << kept.back()->refusal();
        most = std::max(most, detail::retainedReaders(*frame));
        ASSERT_NE(f.submitAll(kept.back()), 0u);
        f.t->completeAll();
    }
    EXPECT_LE(most, 1u) << "retained readers grew with the graphs that read the slot";
    Builder ow;
    const uint32_t o = ow.scratch(256, 9);
    ow.slot(o).carried = true;
    ow.compute({{o, W, kStageCompute}});
    auto r = f.record(frame, ow.build());
    EXPECT_NE(f.submitAll(r), 0u) << r->refusal();
}

// What a kept slot's overwrite waits for, passed on through a graph that carries the slot read-only: the last reading
// segment of each earlier graph that left it unwritten. R reads the slot in both its segments, P carries it read-only,
// O overwrites it. O submitted after R's first segment and P, before R's second: refused by that segment's name; after
// R's second, or with R dropped at its first: accepted.
TEST(Record, AnOverwriteWaitsForTheLastReadingSegmentOfAReaderPassedOnThroughAReadOnlyCarry) {
    Builder w;
    const uint32_t k = w.scratch(256, 9);
    w.slot(k).kept = true;
    w.compute({{k, W, kStageCompute}});
    const PassGraph writer = w.build();
    Builder rb;
    const uint32_t rk = rb.scratch(256, 9);
    rb.slot(rk).carried = true, rb.slot(rk).kept = true;
    rb.compute({{rk, R, kStageCompute}, {rb.scratch(256, 1), W, kStageCompute}});
    rb.compute({{rk, R, kStageCompute}, {rb.scratch(256, 2), W, kStageCompute}});
    const PassGraph reader = rb.lists({1}).segments({1}).build();
    Builder pb;
    const uint32_t pk = pb.scratch(256, 9);
    pb.slot(pk).carried = true, pb.slot(pk).kept = true;
    pb.compute({{pk, R, kStageCompute}, {pb.scratch(256, 3), W, kStageCompute}});
    const PassGraph passOn = pb.build();
    Builder ob;
    const uint32_t ok = ob.scratch(256, 9);
    ob.slot(ok).carried = true;
    ob.compute({{ok, W, kStageCompute}});
    const PassGraph overwrite = ob.build();
    enum class After { ReadersFirstSegment, ReadersSecondSegment, ReaderDropped };
    for (After after : {After::ReadersFirstSegment, After::ReadersSecondSegment, After::ReaderDropped}) {
        SCOPED_TRACE(int(after));
        Fixture f;
        auto frame = f.admit();
        auto wr = f.record(frame, writer);
        ASSERT_NE(f.submitAll(wr), 0u) << wr->refusal();
        f.t->completeAll();
        auto r = f.record(frame, reader);
        auto p = f.record(frame, passOn);
        auto o = f.record(frame, overwrite);
        ASSERT_EQ(r->segments(), 2u);
        for (auto* x : {&r, &p, &o}) ASSERT_EQ((*x)->state(), RecordingState::Recording) << (*x)->refusal();
        ASSERT_NE(f.submit(r, 0), 0u) << r->refusal();
        ASSERT_NE(f.submit(p, 0), 0u) << p->refusal();
        if (after == After::ReadersSecondSegment) ASSERT_NE(f.submit(r, 1), 0u) << r->refusal();
        if (after == After::ReaderDropped) r->drop();
        const Serial s = f.submit(o, 0);
        if (after == After::ReadersFirstSegment) {
            EXPECT_EQ(s, 0u) << "the overwrite went before the reader's second segment";
            EXPECT_EQ(o->state(), RecordingState::Refused);
            const std::string want = "segment 0 writes carried slot 0 before segment 1 of recording " +
                                     std::to_string(r->id()) + ", which reads what the slot holds, is submitted";
            EXPECT_NE(o->refusal().find(want), std::string::npos) << "[" << o->refusal() << "]";
        } else {
            EXPECT_NE(s, 0u) << o->refusal();
        }
    }
}

// A renderer abandoning a frame mid-record: the recording's last handle goes while one of its lists is still being
// recorded. The list's native recording is discarded before anything the recording holds goes back (gpu.h, "A
// recording's lifetime as its lists see it"), so when onDone runs no native list is alive, and the product the callback
// lets go of is named by none.
TEST(Record, ALastHandleReleasedWithAListOpenDiscardsTheNativeListBeforeReleasingAnything) {
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    Builder b;
    b.fill(b.product(true));
    const PassGraph g = b.build();
    auto frame = f.admit();
    auto r = f.d().record(frame, g, Bindings{{{p, 0, nullptr, 0}}});
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    ASSERT_TRUE(r->list(0)->fill(0, 0, 16, 0));  // the list is left unended
    ASSERT_GT(f.t->nativeListsAlive(), 0u) << "nothing native is held: the case is vacuous";
    frame->release();
    frame.reset();
    uint64_t aliveAtDone = ~uint64_t(0);
    r->onDone([&](const Completion&) {
        aliveAtDone = f.t->nativeListsAlive();
        p.reset();  // the owner's last reference: the product goes now
    });
    r.reset();
    EXPECT_EQ(aliveAtDone, 0u) << "onDone ran while the abandoned list's native recording was alive";
    EXPECT_EQ(p, nullptr) << "onDone did not run";
    EXPECT_EQ(f.t->lifetimeViolations(), 0u) << f.t->lastLifetimeViolation();
}

// The trace device's lifetime check reads the allocations a list names out of its pushed blocks: the address of one
// counts when it is freed under the list, and two counts beside each other never do, whatever they are.
TEST(Record, APushedAddressNamesItsAllocationAndPushedCountsNameNone) {
    for (bool address : {true, false}) {
        SCOPED_TRACE(address ? "an address" : "counts");
        DeviceOptions o;
        o.reclaimThread = false;
        o.budgets.frame = o.budgets.resident = 64 * KiB;
        auto t = TraceDevice::create(DeviceClass::VulkanCore, o);
        Device& d = t->device();
        auto range = d.allocate(d.residentBudget(), 8 * KiB, "range");  // the device's first allocation
        ASSERT_TRUE(range->publish()) << range->refusal();
        const uint64_t at = range->location().buffer << 32;
        ASSERT_NE(at, 0u);
        Reservation r;
        r.scratch = 8 * KiB;
        const Admission a = d.admit(d.frameBudget(), r);
        ASSERT_TRUE(a.frame) << a.what;
        Builder b;
        b.compute({{b.scratch(), W, kStageCompute}});
        const PassGraph g = b.build();
        auto pipe = d.computePipeline({trace::module("p"), "main", "p"});  // outlives the recording that uses it
        auto rec = d.record(a.frame, g);
        ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
        uint64_t push[16] = {};
        for (uint64_t k = 0; k < 16; ++k) push[k] = address ? at + 64 * k : (k + 1) << 32 | 320;
        PassEncoder* e = rec->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->dispatch(pipe.get(), push, sizeof push, 1);
        range.reset();  // kept for reuse, until the device refuses memory
        t->capMemory(t->liveBytes());
        ASSERT_EQ(d.allocate(d.residentBudget(), 16 * KiB, "refused")->state(), RangeState::Refused);
        const uint64_t live = t->liveAllocations();
        ASSERT_TRUE(d.reclaim());
        ASSERT_EQ(t->liveAllocations(), live - 1) << "the range was not freed under the open list";
        EXPECT_EQ(t->lifetimeViolations(), address ? 1u : 0u) << t->lastLifetimeViolation();
        e->end();
        rec->list(0)->end();
        rec->drop();
        rec.reset();
        a.frame->release();
    }
}

// ---- detail::continueRenderPass (the plan's M3 item B.1): a render pass suspended at one list's end and resumed at
// the next's start, as one pass drawn from two command buffers. The refusals are the core's, held here.

// Two lists of one segment: list 0 a Render pass writing T (cleared), list 1 a Render pass reading and writing T.
// `computeFirst` adds a Compute pass writing B at list 0's head, which list 1's pass reads at its fragment stage.
PassGraph twoListRender(bool computeFirst = false, uint32_t* passOfList1 = nullptr) {
    Builder b;
    const uint32_t T = b.texture(kTexColorTarget, Format::RGBA8Unorm, 16, 16);
    const uint32_t B = computeFirst ? b.scratch(256) : 0;  // a slot with no use is refused (rule 5)
    if (computeFirst) b.compute({{B, W, kStageCompute}});
    b.render({{T, W, kStageColorTarget}});
    if (computeFirst) b.render({{T, RW, kStageColorTarget}, {B, R, kStageFragment}});
    else b.render({{T, RW, kStageColorTarget}});
    const uint32_t first = computeFirst ? 2 : 1;
    if (passOfList1) *passOfList1 = first;
    return b.lists({first}).build();
}

// Records list `l`'s passes (Compute and Render; every Render pass with `att`), then ends it.
bool recordWith(Recording& r, const PassGraph& g, uint32_t l, const Attachment& att) {
    List* list = r.list(l);
    if (!list) return false;
    for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
        PassEncoder* e = g.passes[p].kind == PassKind::Render ? list->render(p, {&att, 1}) : list->compute(p);
        if (!e) return false;
        e->end();
    }
    return list->end();
}

// A frame for `g` alone, on its need.
std::shared_ptr<Frame> admitFor(Fixture& f, const PassGraph& g) {
    const Reservation r = f.d().need(g);
    return f.admit(r.scratch, r.stream, r.readback, r.textures);
}

size_t barriersIn(const std::vector<detail::Command>& cmds) {
    size_t n = 0;
    for (const detail::Command& c : cmds) n += c.kind == detail::Command::Barrier;
    return n;
}

TEST(ContinueRenderPass, AResumedPassHasNothingRecordedBetweenAndIsTheSuspendedPassContinued) {
    for (DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
        SCOPED_TRACE(className(cls));
        Fixture f(cls);
        const PassGraph g = twoListRender();
        Attachment att;  // the instance's: cleared once, stored
        att.clear[0] = 0.25f, att.clear[3] = 1.0f;
        // Without the hook the derivation orders list 1's target access after list 0's write: a barrier at its head.
        {
            auto r = f.record(admitFor(f, g), g, {}, false);
            Attachment load = att;
            load.load = true;
            ASSERT_TRUE(recordWith(*r, g, 0, att) && recordWith(*r, g, 1, load)) << r->refusal();
            const Serial s = f.submitAll(r);
            ASSERT_NE(s, 0u) << r->refusal();
            ASSERT_GT(barriersIn(f.t->submission(s)->segments[0].lists[1]), 0u) << "no barrier to drop: no power";
            f.t->completeAll();
        }
        auto r = f.record(admitFor(f, g), g, {}, false);
        ASSERT_EQ(detail::continueRenderPass(*r, 1), "");
        ASSERT_TRUE(recordWith(*r, g, 0, att) && recordWith(*r, g, 1, att)) << r->refusal();
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u) << r->refusal();
        const auto rec = f.t->submission(s);
        ASSERT_EQ(rec->segments.size(), 1u);
        EXPECT_EQ(barriersIn(rec->segments[0].lists[0]) + barriersIn(rec->segments[0].lists[1]), 0u)
            << "a barrier at the boundary";
        EXPECT_TRUE(rec->head.empty() && rec->uploads.empty()) << "glue at the submission's head";
        EXPECT_TRUE(rec->segments[0].end.empty()) << "glue after the segment";
    }
}

TEST(ContinueRenderPass, AResumptionWithOtherAttachmentsIsRefusedAtSubmit) {
    Fixture f;
    const PassGraph g = twoListRender();
    auto r = f.record(admitFor(f, g), g, {}, false);
    ASSERT_EQ(detail::continueRenderPass(*r, 1), "");
    Attachment att, other;
    att.clear[3] = 1.0f, other.clear[3] = 0.5f;
    ASSERT_TRUE(recordWith(*r, g, 0, att) && recordWith(*r, g, 1, other)) << r->refusal();
    EXPECT_EQ(f.submitAll(r), 0u);
    EXPECT_NE(r->refusal().find("segment 0: list 1 resumes list 0's render pass with other attachments or area"),
              std::string::npos)
        << r->refusal();
    EXPECT_TRUE(f.t->submitted().empty()) << "a refused resumption reached the backend";
}

TEST(ContinueRenderPass, ADependencyBetweenTheSuspendedPassAndItsResumptionIsRefusedWhenItOpens) {
    Fixture f;
    uint32_t p1 = 0;
    const PassGraph g = twoListRender(true, &p1);
    auto r = f.record(admitFor(f, g), g, {}, false);
    ASSERT_EQ(detail::continueRenderPass(*r, 1), "");
    Attachment att;
    ASSERT_TRUE(recordWith(*r, g, 0, att)) << r->refusal();
    EXPECT_EQ(r->list(1)->render(p1, {&att, 1}), nullptr);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("resumes list 0's render pass, and a dependency"), std::string::npos) << r->refusal();
    EXPECT_NE(r->refusal().find("would be recorded between them"), std::string::npos) << r->refusal();
}

// A later pass of the resuming list that depends on an earlier list has its dependency before that pass, after the
// resumed one: nothing is recorded between the suspended pass and its resumption, and the resumption stands.
TEST(ContinueRenderPass, ALaterPassOfTheResumingListThatDependsOutsideItHasItsDependencyAfterTheResumedPass) {
    for (DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
        SCOPED_TRACE(className(cls));
        Fixture f(cls);
        Builder b;
        const uint32_t T = b.texture(kTexColorTarget, Format::RGBA8Unorm, 16, 16);
        const uint32_t B = b.scratch(256);
        b.compute({{B, W, kStageCompute}});
        b.render({{T, W, kStageColorTarget}});
        b.render({{T, RW, kStageColorTarget}});
        b.compute({{B, R, kStageCompute}});
        const PassGraph g = b.lists({2}).build();
        auto r = f.record(admitFor(f, g), g, {}, false);
        ASSERT_EQ(detail::continueRenderPass(*r, 1), "");
        Attachment att;
        ASSERT_TRUE(recordWith(*r, g, 0, att)) << r->refusal();
        ASSERT_TRUE(recordWith(*r, g, 1, att)) << r->refusal();
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u) << r->refusal();
        const auto& l1 = f.t->submission(s)->segments[0].lists[1];
        size_t before = 0, between = 0, passes = 0;
        for (const detail::Command& c : l1) {
            if (c.kind == detail::Command::Pass) ++passes;
            else if (c.kind == detail::Command::Barrier) ++(passes == 0 ? before : between);
        }
        EXPECT_EQ(before, 0u) << "a barrier between the suspended pass and its resumption";
        EXPECT_GT(between, 0u) << "the compute pass's dependency on list 0 is not recorded before it: no power";
    }
}

TEST(ContinueRenderPass, IsRefusedByNameWhereItCannotBe) {
    const auto refusal = [](Fixture& f, const PassGraph& g, uint32_t list) {
        auto r = f.record(admitFor(f, g), g, {}, false);
        return detail::continueRenderPass(*r, list);
    };
    Fixture f;
    const PassGraph g = twoListRender();
    EXPECT_NE(refusal(f, g, 0).find("list 0 has no list before it"), std::string::npos);
    EXPECT_NE(refusal(f, g, 2).find("list 2 has no list before it"), std::string::npos);
    {
        Builder b;
        const uint32_t T = b.texture(kTexColorTarget, Format::RGBA8Unorm, 16, 16);
        b.render({{T, W, kStageColorTarget}});
        b.render({{T, RW, kStageColorTarget}});
        EXPECT_NE(refusal(f, b.lists({1}).segments({1}).build(), 1).find("are in different segments"),
                  std::string::npos);
    }
    {
        Builder b;
        const uint32_t T = b.texture(kTexColorTarget, Format::RGBA8Unorm, 16, 16);
        b.render({{T, W, kStageColorTarget}});
        b.compute({{b.scratch(256), W, kStageCompute}});
        EXPECT_NE(refusal(f, b.lists({1}).build(), 1).find("is not a Render pass"), std::string::npos);
    }
    {
        Builder b;
        const uint32_t T = b.texture(kTexColorTarget, Format::RGBA8Unorm, 16, 16);
        const uint32_t U = b.texture(kTexColorTarget, Format::RGBA8Unorm, 16, 16);
        b.render({{T, W, kStageColorTarget}});
        b.render({{U, W, kStageColorTarget}});
        EXPECT_NE(refusal(f, b.lists({1}).build(), 1).find("draw into different targets"), std::string::npos);
    }
    {
        auto r = f.record(admitFor(f, g), g, {}, false);
        Attachment att;
        ASSERT_NE(r->list(0)->render(0, {&att, 1}), nullptr);
        EXPECT_NE(detail::continueRenderPass(*r, 1).find("has opened a pass"), std::string::npos);
    }
    {
        DeviceOptions o;
        o.sync = SyncMode::Oracle;
        Fixture oracle(DeviceClass::VulkanCore, o);
        EXPECT_NE(refusal(oracle, g, 1).find("SyncMode::Oracle"), std::string::npos);
    }
}

TEST(Record, ACarriedKeyIsOneThePreviousRecordingKeptAtTheSameSize) {
    Fixture f;
    auto frame = f.admit();
    Builder first;
    const uint32_t k = first.scratch(256, 9);
    first.slot(k).kept = true;
    first.compute({{k, W, kStageCompute}});
    auto r1 = f.record(frame, first.build());
    Builder wrongKey;
    const uint32_t a = wrongKey.scratch(256, 8);
    wrongKey.slot(a).carried = true;
    wrongKey.compute({{a, R, kStageCompute}, {wrongKey.scratch(256, 1), W, kStageCompute}});
    auto r2 = f.d().record(frame, wrongKey.build());
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("key 8 is not kept"), std::string::npos) << r2->refusal();
    Builder wrongSize;
    const uint32_t c = wrongSize.scratch(512, 9);
    wrongSize.slot(c).carried = true;
    wrongSize.compute({{c, R, kStageCompute}});
    auto r3 = f.d().record(frame, wrongSize.build());
    EXPECT_EQ(r3->state(), RecordingState::Refused);
    EXPECT_NE(r3->refusal().find("another size"), std::string::npos) << r3->refusal();
}

TEST(Record, AProductSlotMatchesItsComponentAndAProducedOneHasNoProducer) {
    Fixture f;
    auto frame = f.admit();
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 512, {}, "a"}}, "p");
    Builder reader;
    const uint32_t x = reader.product(false, 256);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto r = f.d().record(frame, reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("does not match component 0"), std::string::npos) << r->refusal();
    Builder producer;
    const uint32_t y = producer.product(true, 512);
    producer.compute({{y, W, kStageCompute}});
    auto r1 = f.record(frame, producer.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r1->state(), RecordingState::Recording);
    auto r2 = f.d().record(frame, producer.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r2->state(), RecordingState::Refused) << "a second producer";
    EXPECT_NE(r2->refusal().find("already has a producer"), std::string::npos) << r2->refusal();
}

TEST(Record, EveryPlaneOfASurfaceIsNamedByTheSameHandOff) {
    Fixture f;
    const PlaneDesc y{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}};
    const PlaneDesc uv{SlotKind::Texture, 0, {Format::RG8Unorm, 8, 8, 1, 1, 1, kTexStorage | kTexColorTarget}};
    auto s = f.t->surface({y, uv}, "nv12").surface;
    auto frame = f.admit(1 * KiB, 0, 0, 0, {s});
    Builder b;
    const uint32_t py = b.surface(Format::R8Unorm), puv = b.surface(Format::RG8Unorm, 8, 8);
    b.compute({{py, W, kStageCompute}, {puv, W, kStageCompute}});
    b.handOff({py});
    b.handOff({puv});
    auto r = f.d().record(frame, b.build(), Bindings{{{nullptr, 0, s, 0}, {nullptr, 0, s, 1}}});
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("different hand-offs"), std::string::npos) << "[" << r->refusal() << "]";
    Builder one;
    const uint32_t only = one.surface(Format::R8Unorm);
    one.compute({{only, W, kStageCompute}});
    one.handOff({only});
    auto r2 = f.d().record(frame, one.build(), Bindings{{{nullptr, 0, s, 0}}});
    EXPECT_EQ(r2->state(), RecordingState::Refused) << "plane 1 unbound";
    EXPECT_NE(r2->refusal().find("plane 1"), std::string::npos) << r2->refusal();
}

TEST(Record, KeysAreUniqueInAGraph) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t a = b.scratch(256, 3), c = b.scratch(256, 3);
    b.compute({{a, W, kStageCompute}, {c, W, kStageCompute}});
    EXPECT_EQ(validate(b.build()), "") << "validate reads no key";
    auto r = f.d().record(frame, b.build());
    EXPECT_EQ(r->state(), RecordingState::Refused);
}

// ---- Recording ------------------------------------------------------------------------------------------------------

TEST(Recording, PassesOpenInGraphOrderAndAsDeclared) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t s = b.scratch(), t = b.texture();
    b.compute({{s, W, kStageCompute}});
    b.render({{t, W, kStageColorTarget}});
    const PassGraph g = b.build();
    auto r = f.d().record(frame, g);
    EXPECT_FALSE(r->list(0)->compute(1)) << "out of order";
    EXPECT_EQ(r->state(), RecordingState::Refused);
    auto r2 = f.d().record(frame, g);
    ASSERT_TRUE(r2->list(0)->compute(0));
    r2->list(0)->compute(0);  // a pass is open
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    auto r3 = f.d().record(frame, g);
    r3->list(0)->compute(0)->end();
    Attachment load;
    load.use = 0, load.load = true;
    EXPECT_FALSE(r3->list(0)->render(1, {&load, 1})) << "an attachment loaded where its use says Write";
    EXPECT_NE(r3->refusal().find("loads where its use is a Write"), std::string::npos) << r3->refusal();
}

TEST(Recording, AnAddressIsHandedOutOnlyByADeclaredUse) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t s = b.scratch(), t = b.texture(kTexStorage);
    b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    b.compute({{t, R, kStageCompute}}, kPassNoAddress);
    auto r = f.d().record(frame, b.build());
    PassEncoder* e = r->list(0)->compute(0);
    ASSERT_TRUE(e);
    EXPECT_NE(e->address(0), 0u);
    EXPECT_EQ(e->address(1), 0u) << "a texture has a handle";
    EXPECT_NE(e->handle(1), 0u);
    const Location loc = e->location(0);
    EXPECT_EQ(e->address(0), (loc.buffer << 32) + loc.offset) << "address == gpuAddress(buffer) + offset";
    e->end();
    PassEncoder* k = r->list(0)->compute(1);
    ASSERT_TRUE(k);
    EXPECT_NE(k->handle(0), 0u);
    k->end();
    EXPECT_TRUE(r->list(0)->end());
}

TEST(Recording, APushedBlockIsAtMost128Bytes) {
    Fixture f;
    auto frame = f.admit();
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    auto r = f.d().record(frame, b.build());
    PassEncoder* e = r->list(0)->compute(0);
    uint8_t push[129] = {};
    e->dispatch(pipe.get(), push, 128, 1);
    EXPECT_EQ(r->state(), RecordingState::Recording);
    e->dispatch(pipe.get(), push, 129, 1);
    EXPECT_EQ(r->state(), RecordingState::Refused);
}

// The pushed block's size, where the module records it (ShaderEntry::pushBytes): exactly the padded size of the block
// the entry reads, refused by name otherwise; 0 for an entry that reads none; unchecked where the module records none.
std::shared_ptr<const ShaderModule> sized(std::vector<ShaderEntry> entries) {
    auto m = std::make_shared<ShaderModule>(*trace::module("sized"));
    m->entries = std::move(entries);
    return m;
}

TEST(Recording, APushedBlockIsExactlyTheSizeTheEntryReadsWhereTheModuleRecordsIt) {
    Fixture f;
    auto frame = f.admit();
    auto m = sized({{"reads", EntryStage::Compute, {64, 1, 1}, 0, 0, 80}, {"none", EntryStage::Compute, {64, 1, 1}, 0, 0, 0},
                    {"older", EntryStage::Compute, {64, 1, 1}, 0, 0}});
    auto reads = f.d().computePipeline({m, "reads", "reads"}), none = f.d().computePipeline({m, "none", "none"}),
         older = f.d().computePipeline({m, "older", "older"}), hand = f.d().computePipeline({trace::module("k"), "main", "k"});
    ASSERT_TRUE(reads && none && older && hand);
    EXPECT_EQ(reads->pushBytes(), 80u);
    EXPECT_EQ(none->pushBytes(), 0u);
    EXPECT_EQ(older->pushBytes(), kPushBytesUnknown);
    EXPECT_EQ(hand->pushBytes(), kPushBytesUnknown);
    const auto run = [&](Pipeline* p, uint32_t bytes) {
        Builder b;
        const uint32_t s = b.scratch();
        b.compute({{s, W, kStageCompute}});
        auto r = f.d().record(frame, b.build());
        PassEncoder* e = r->list(0)->compute(0);
        uint8_t push[kPushBytes] = {};
        e->dispatch(p, push, bytes, 1);
        const std::string why = r->refusal();
        if (r->state() == RecordingState::Recording) e->end(), r->list(0)->end();
        return why;
    };
    EXPECT_EQ(run(reads.get(), 80), "");
    // The padded size: a C++ mirror 8 bytes short of the block's tail padding is refused, by name.
    EXPECT_NE(run(reads.get(), 72).find("a pushed block of 72 bytes to pipeline 'reads', whose entry reads one of 80"),
              std::string::npos);
    EXPECT_EQ(run(none.get(), 0), "");
    EXPECT_NE(run(none.get(), 16).find("reads none (push 0 bytes)"), std::string::npos);
    EXPECT_EQ(run(older.get(), 24), "");  // unknown: not checked
    EXPECT_EQ(run(hand.get(), 24), "");
}

TEST(Pipelines, ARenderPipelinesSizeIsItsStagesNonZeroOneAndTwoDifferentSizesAreRefused) {
    Fixture f;
    auto m = sized({{"vsNone", EntryStage::Vertex, {1, 1, 1}, 0, 0, 0}, {"vs16", EntryStage::Vertex, {1, 1, 1}, 0, 0, 16},
                    {"fs16", EntryStage::Fragment, {1, 1, 1}, 0, 0, 16}, {"fs32", EntryStage::Fragment, {1, 1, 1}, 1, 0, 32},
                    {"fsNone", EntryStage::Fragment, {1, 1, 1}, 0, 0, 0}});
    const auto make = [&](const char* vs, const char* fs) {
        RenderPipelineDesc r;
        r.module = m, r.vertex = vs, r.fragment = fs, r.label = std::string(vs) + "/" + fs;
        r.colors.push_back({Format::RGBA8Unorm});
        return f.d().renderPipeline(r);
    };
    auto a = make("vsNone", "fs32"), b = make("vs16", "fsNone"), c = make("vs16", "fs16"), d = make("vsNone", "fsNone"),
         depthOnly = make("vs16", "");
    ASSERT_TRUE(a && b && c && d && depthOnly);
    EXPECT_EQ(a->pushBytes(), 32u);  // a stage that reads no block beside one that does
    EXPECT_EQ(b->pushBytes(), 16u);
    EXPECT_EQ(c->pushBytes(), 16u);
    EXPECT_EQ(d->pushBytes(), 0u);
    EXPECT_EQ(depthOnly->pushBytes(), 16u);
    EXPECT_EQ(f.d().errorCount(), 0u);
    EXPECT_FALSE(make("vs16", "fs32"));  // two different non-zero sizes: a draw pushes one block
    EXPECT_EQ(f.d().errorCount(), 1u);
    // The refusal, raised with nothing in scope, goes with the next submission.
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), g.build());
    const Serial next = f.submitAll(r);
    Completion done;
    f.d().onComplete(next, [&](const Completion& c) { done = c; });
    f.t->completeAll();
    EXPECT_NE(firstText(f.d(), done).find("its vertex entry vs16 reads a pushed block of 16 bytes and its fragment entry fs32 one of 32"),
              std::string::npos)
        << firstText(f.d(), done);
}

// A direct dispatch past the device's groups per dimension is refused by name (DeviceFacts::limits.maxDispatch; the
// trace device's is 65535, lavapipe's too), on any backend, where the API alone would leave it undefined.
TEST(Recording, ADispatchPastTheDevicesGroupLimitIsRefused) {
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    ASSERT_EQ(f.d().facts().limits.maxDispatch[1], 65535u);
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    const uint8_t push[16] = {};
    // An Apple class reports no tighter limit than Metal's own (kMetalMaxDispatch): 65,536 groups are recorded.
    {
        Fixture apple(DeviceClass::AppleTile);
        auto p = apple.d().computePipeline({trace::module("k"), "main", "k"});
        ASSERT_EQ(apple.d().facts().limits.maxDispatch[0], kMetalMaxDispatch);
        auto r = apple.d().record(apple.admit(), g);
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->dispatch(p.get(), push, 16, 65536, 65536);
        EXPECT_EQ(r->refusal(), "") << "the Metal path at 65,536 groups";
    }
    for (const std::array<uint32_t, 3> at : {std::array<uint32_t, 3>{65535, 65535, 65535}, {65536, 1, 1}, {1, 65536, 1},
                                             {1, 1, 65536}}) {
        auto r = f.d().record(f.admit(), g);
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->dispatch(pipe.get(), push, 16, at[0], at[1], at[2]);
        if (at[0] == 65535 && at[1] == 65535) {
            EXPECT_EQ(r->refusal(), "");
            continue;
        }
        EXPECT_NE(r->refusal().find("dispatch: pass 0: 65536 groups in dimension"), std::string::npos) << r->refusal();
    }
}

// An indirect call takes its arguments from a use of its pass at kStageIndirect, refused by name otherwise: any use past
// the pass's, whatever its sign as an int, and one declared for something else. The backend is handed none of them.
TEST(Recording, AnIndirectCallsArgumentsAreAUseOfItsPassAtTheIndirectStage) {
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    RenderPipelineDesc rd;
    rd.module = trace::module("k"), rd.vertex = "main", rd.label = "draw", rd.colors.push_back({Format::RGBA8Unorm});
    auto draw = f.d().renderPipeline(rd);
    ASSERT_TRUE(pipe && draw);
    Builder b;
    const uint32_t args = b.stream(64), out = b.scratch(64), tex = b.texture();
    b.compute({{args, R, kStageIndirect}, {out, W, kStageCompute}});
    b.render({{args, R, kStageIndirect}, {tex, W, kStageColorTarget}});
    b.lists({0, 1});
    const PassGraph g = b.build();
    const uint8_t push[16] = {};
    for (const uint32_t pass : {0u, 1u})
        for (const uint32_t use : {0u, 1u, 2u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu}) {
            SCOPED_TRACE("pass " + std::to_string(pass) + ", use " + std::to_string(use));
            auto frame = f.admit();
            ASSERT_FALSE(frame->stream(g.slots[args].key, 64).bytes.empty());
            auto r = f.d().record(frame, g);
            Attachment to;
            to.use = 1;
            PassEncoder* e = pass ? r->list(1)->render(1, {&to, 1}) : r->list(0)->compute(0);
            ASSERT_TRUE(e) << r->refusal();
            if (pass) e->drawIndirect(draw.get(), push, 16, use, 0);
            else e->dispatchIndirect(pipe.get(), push, 16, use, 0);
            const std::string at = std::string(pass ? "drawIndirect" : "dispatchIndirect") + ": pass " + std::to_string(pass) + ": ";
            EXPECT_EQ(r->refusal(), use == 0   ? ""
                                    : use == 1 ? at + "its arguments' use is not declared at kStageIndirect"
                                               : at + "its arguments' use " + std::to_string(use) + " is not one of the pass's 2");
        }
}

// A push that holds null where the pipeline's entry reads a pointer (ShaderEntry::pointers) is refused, by the pass and the
// field, for every call that records something; a render pipeline's fields are its two entries'.
TEST(Recording, ANullPointerThatTheEntryReadsIsRefusedByItsField) {
    Fixture f;
    auto m = sized({{"cs", EntryStage::Compute, {64, 1, 1}, 0, 0, 32, PushPointers{{0, "to"}, {16, "steps[1].from"}}},
                    {"none", EntryStage::Compute, {64, 1, 1}, 0, 0, 32, PushPointers{}},
                    {"unrecorded", EntryStage::Compute, {64, 1, 1}, 0, 0, 32},
                    {"vs", EntryStage::Vertex, {1, 1, 1}, 0, 0, 32, PushPointers{{8, "corners"}, {0, "to"}}},
                    {"fs", EntryStage::Fragment, {1, 1, 1}, 0, 0, 32, PushPointers{{0, "to"}, {24, "looks"}}}});
    auto cs = f.d().computePipeline({m, "cs", "cs"}), none = f.d().computePipeline({m, "none", "none"}),
         unrecorded = f.d().computePipeline({m, "unrecorded", "unrecorded"});
    RenderPipelineDesc rd;
    rd.module = m, rd.vertex = "vs", rd.fragment = "fs", rd.label = "drawn", rd.colors.push_back({Format::RGBA8Unorm});
    auto drawn = f.d().renderPipeline(rd);
    ASSERT_TRUE(cs && none && unrecorded && drawn);
    const auto names = [](const Pipeline& p) {
        std::string s;
        for (const PushPointer& x : p.pushPointers()) s += std::to_string(x.offset) + x.name + " ";
        return s;
    };
    EXPECT_EQ(names(*cs), "0to 16steps[1].from ");
    EXPECT_EQ(names(*none) + names(*unrecorded), "");
    EXPECT_EQ(names(*drawn), "0to 8corners 24looks ");
    Builder b;
    const uint32_t args = b.stream(64), out = b.scratch(64), tex = b.texture();
    b.compute({{args, R, kStageIndirect}, {out, W, kStageCompute}});
    b.render({{args, R, kStageIndirect}, {tex, W, kStageColorTarget}});
    b.lists({0, 1});
    const PassGraph g = b.build();
    using Push = std::array<uint64_t, 4>;
    enum How { Direct, NoGroups, Indirect, Draw, NoVertices, NoInstances, DrawIndirect };
    const auto run = [&](Pipeline& p, How how, Push push) {
        auto frame = f.admit();
        EXPECT_FALSE(frame->stream(g.slots[args].key, 64).bytes.empty());
        auto r = f.d().record(frame, g);
        Attachment to;
        to.use = 1;
        PassEncoder* e = how < Draw ? r->list(0)->compute(0) : r->list(1)->render(1, {&to, 1});
        if (how == Direct) e->dispatch(&p, &push, sizeof push, 1);
        else if (how == NoGroups) e->dispatch(&p, &push, sizeof push, 4, 0, 4);
        else if (how == Indirect) e->dispatchIndirect(&p, &push, sizeof push, 0, 0);
        else if (how == Draw) e->draw(&p, &push, sizeof push, 3);
        else if (how == NoVertices) e->draw(&p, &push, sizeof push, 0);
        else if (how == NoInstances) e->draw(&p, &push, sizeof push, 3, 0);
        else e->drawIndirect(&p, &push, sizeof push, 0, 0);
        EXPECT_EQ(r->state(), r->refusal().empty() ? RecordingState::Recording : RecordingState::Refused);
        return r->refusal();
    };
    const std::string ends = ", which its entry reads";
    const Push whole{1, 1, 1, 1}, empty{};
    for (const How how : {Direct, Indirect}) {
        const std::string at = how == Direct ? "dispatch: pass 0: " : "dispatchIndirect: pass 0: ";
        EXPECT_EQ(run(*cs, how, {1, 0, 1, 0}), "") << "what it does not read";
        EXPECT_EQ(run(*cs, how, {1, 0, uint64_t(1) << 32, 0}), "") << "an address whose low word is zero";
        EXPECT_EQ(run(*cs, how, {0, 1, 1, 1}), at + "pipeline 'cs' is pushed a null pointer in to, at byte 0" + ends);
        EXPECT_EQ(run(*cs, how, {1, 1, 0, 1}), at + "pipeline 'cs' is pushed a null pointer in steps[1].from, at byte 16" + ends);
        EXPECT_EQ(run(*none, how, empty), "");
        EXPECT_EQ(run(*unrecorded, how, empty), "");
    }
    EXPECT_EQ(run(*cs, NoGroups, empty), "");
    for (const How how : {Draw, DrawIndirect}) {
        const std::string at = how == Draw ? "draw: pass 1: " : "drawIndirect: pass 1: ";
        EXPECT_EQ(run(*drawn, how, whole), "");
        EXPECT_EQ(run(*drawn, how, {1, 0, 0, 1}), at + "pipeline 'drawn' is pushed a null pointer in corners, at byte 8" + ends);
        EXPECT_EQ(run(*drawn, how, {1, 1, 0, 0}), at + "pipeline 'drawn' is pushed a null pointer in looks, at byte 24" + ends);
    }
    EXPECT_EQ(run(*drawn, NoVertices, empty) + run(*drawn, NoInstances, empty), "");
}

// Where the module does not record its block's size, a push that ends before a pointer's 8 bytes do is refused by that
// pointer, and nothing past the push is read: the block lies at the end of its allocation (a sanitizer's build sees a read).
TEST(Recording, AShortPushIsRefusedByThePointerItEndsBefore) {
    Fixture f;
    auto m = sized({{"cs", EntryStage::Compute, {64, 1, 1}, 0, 0, kPushBytesUnknown, PushPointers{{0, "to"}, {16, "from"}}}});
    auto cs = f.d().computePipeline({m, "cs", "cs"});
    ASSERT_TRUE(cs);
    Builder b;
    b.compute({{b.scratch(64), W, kStageCompute}});
    b.lists({0});
    const PassGraph g = b.build();
    for (const uint32_t bytes : {0u, 4u, 8u, 16u, 20u, 24u, 32u}) {
        const std::vector<uint32_t> push(bytes / 4, 1);
        auto r = f.d().record(f.admit(), g);
        r->list(0)->compute(0)->dispatch(cs.get(), push.data(), bytes, 1);
        EXPECT_EQ(r->refusal(), bytes >= 24 ? ""
                                            : "dispatch: pass 0: pipeline 'cs': a push of " + std::to_string(bytes) +
                                                  " bytes ends before pointer " + (bytes < 8 ? "to, at byte 0" : "from, at byte 16") +
                                                  ", which its entry reads");
    }
}

// PassEncoder::address, handle, location and stream of a use that the pass has not: refused by name. A use it has keeps its
// zeros: a texture's address, a byte slot's handle, any address in a pass that takes none, and the stream of a slot that is
// not written as it is recorded.
TEST(Recording, WhatAPassAsksOfNoUseOfItsIsRefused) {
    Fixture f;
    Builder b;
    const uint32_t tex = b.texture(), out = b.scratch(64);
    b.compute({{tex, W, kStageCompute}});
    b.compute({{tex, R, kStageCompute}, {out, W, kStageCompute}});
    b.compute({{tex, R, kStageCompute}}, kPassNoAddress);
    b.lists({0, 1, 2});
    const PassGraph g = b.build();
    // What the pass gives for a use: whether it is empty, and what the recording was refused for.
    const auto run = [&](uint32_t pass, uint32_t use, const std::string& call, bool& empty) {
        auto r = f.d().record(f.admit(), g);
        const PassEncoder* e = r->list(pass)->compute(pass);
        empty = call == "address" ? !e->address(use)
                : call == "handle" ? !e->handle(use)
                : call == "location" ? !e->location(use).buffer
                                     : e->stream(use).empty();
        return r->refusal();
    };
    bool empty = false;
    for (const auto& [use, call] : {std::pair{0u, "handle"}, {1u, "address"}, {1u, "location"}}) {
        EXPECT_EQ(run(1, use, call, empty), "");
        EXPECT_FALSE(empty) << call;
    }
    for (const auto& [pass, use, call] :
         {std::tuple{1u, 0u, "address"}, {1u, 1u, "handle"}, {2u, 0u, "address"}, {2u, 0u, "location"}, {1u, 1u, "stream"}}) {
        EXPECT_EQ(run(pass, use, call, empty), "") << call;
        EXPECT_TRUE(empty) << call;
    }
    for (const std::string call : {"address", "handle", "location", "stream"})
        for (const uint32_t use : {2u, 0x80000000u, ~0u}) {
            EXPECT_EQ(run(1, use, call, empty), call + ": pass 1: use " + std::to_string(use) + " is not one of the pass's 2");
            EXPECT_TRUE(empty) << call;
        }
}

// The bump helper's record-time check (gpu.h, the bump helper; residues 31 and 35): an unguarded pool's dispatches add
// their threads x largest request to the pool's load across the recording, and the one that takes capacity + load to
// 2^32 is refused, naming the pass and the pool; a guarded pool's check is capacity + kBumpInFlight x largest request,
// at its declaration. What a declaration alone shows wrong is refused at once.
TEST(Recording, ABumpPoolWhoseCounterCouldWrapIsRefusedByName) {
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});  // 64 threads a group
    ASSERT_EQ(pipe->groupThreads(), 64u);
    Builder b;
    const uint32_t pool = b.scratch(64), args = b.scratch(16), tex = b.texture();
    b.fill(pool);                                                         // 0
    b.fill(args);                                                         // 1
    b.compute({{pool, RW, kStageCompute}, {args, R, kStageIndirect}});    // 2
    b.compute({{pool, RW, kStageCompute}});                               // 3
    b.render({{pool, RW, kStageFragment}, {tex, W, kStageColorTarget}});  // 4
    b.lists({0, 3, 4});
    const PassGraph g = b.build();
    constexpr uint32_t kTop = 0xFFFFFFFFu;
    // Runs `body` on pass `pass` of a fresh recording (the earlier passes recorded, the compute ones by `before`); the
    // refusal.
    auto run = [&](uint32_t pass, const std::function<void(PassEncoder&)>& body,
                   const std::function<void(PassEncoder&)>& before = {}) {
        auto r = f.d().record(f.admit(), g);
        for (uint32_t p = 0; p <= pass && r->state() == RecordingState::Recording; ++p) {
            List& l = *r->list(p < 3 ? 0 : p - 2);
            if (p < 2) {
                l.fill(p, 0, p == 0 ? 64 : 16, 0);
                continue;
            }
            PassEncoder* e = p == 4 ? l.render(p, std::array{Attachment{.use = 1}}) : l.compute(p);
            if (!e) break;
            if (p == pass) body(*e);
            else if (before) before(*e);
            e->end();
        }
        return r->refusal();
    };
    const uint8_t push[16] = {};
    // Within the bound: 4096 threads of 5 words over a capacity of 1000.
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 5});
                  e.dispatch(pipe.get(), push, 16, 64);
              }),
              "");
    // Over it: 64 threads of 5 words with 99 words of room.
    std::string why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = kTop - 99, .maxRequest = 5});
        e.dispatch(pipe.get(), push, 16, 1);
    });
    EXPECT_NE(why.find("dispatch: pass 2: the pool in slot 0 at offset 0"), std::string::npos) << why;
    EXPECT_NE(why.find("could wrap"), std::string::npos) << why;
    // Dispatches add up, in one pass and across passes: 2^30 threads of one word over a capacity of 2^31, twice.
    const uint32_t half = 1u << 31, groups30 = 1u << 12;  // 2^12 x 2^12 groups of 64
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = half, .maxRequest = 1});
                  e.dispatch(pipe.get(), push, 16, groups30, groups30);
              }),
              "");
    why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = half, .maxRequest = 1});
        e.dispatch(pipe.get(), push, 16, groups30, groups30);
        e.dispatch(pipe.get(), push, 16, groups30, groups30);
    });
    EXPECT_NE(why.find("could wrap"), std::string::npos) << why;
    why = run(
        3,
        [&](PassEncoder& e) {
            e.bump({.use = 0, .capacity = half, .maxRequest = 1});
            e.dispatch(pipe.get(), push, 16, groups30, groups30);
        },
        [&](PassEncoder& e) {
            e.bump({.use = 0, .capacity = half, .maxRequest = 1});
            e.dispatch(pipe.get(), push, 16, groups30, groups30);
        });
    EXPECT_NE(why.find("dispatch: pass 3: the pool in slot 0"), std::string::npos) << "named by the pass that "
                                                                                        "passed the bound: " << why;
    // An indirect dispatch declares its maximum, and is counted by it.
    why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = 1000, .maxRequest = 5});
        e.dispatchIndirect(pipe.get(), push, 16, 1, 0);
    });
    EXPECT_NE(why.find("declares no maximum thread count"), std::string::npos) << why;
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .maxThreads = 1u << 20});
                  e.dispatchIndirect(pipe.get(), push, 16, 1, 0);
              }),
              "");
    why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = kTop - 99, .maxRequest = 5, .maxThreads = 20});
        e.dispatchIndirect(pipe.get(), push, 16, 1, 0);
    });
    EXPECT_NE(why.find("could wrap"), std::string::npos) << why;
    // What a declaration alone shows wrong.
    why = run(4, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("bump: pass 4: an unguarded pool whose use is not at kStageCompute alone"), std::string::npos)
        << why;
    why = run(2, [&](PassEncoder& e) { e.bump({.use = 1, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("not ReadWrite"), std::string::npos) << why;
    for (uint64_t at : {uint64_t(52), uint64_t(56), uint64_t(64), uint64_t(68), UINT64_MAX - 3}) {
        why = run(2, [&](PassEncoder& e) { e.bump({.use = 0, .offset = at, .capacity = 1000, .maxRequest = 5}); });
        EXPECT_NE(why.find("does not lie in its slot"), std::string::npos) << "offset " << at << ": " << why;
    }
    EXPECT_EQ(run(2, [&](PassEncoder& e) { e.bump({.use = 0, .offset = 48, .capacity = 1000, .maxRequest = 5}); }),
              "")
        << "the slot's last 16 bytes";
    why = run(2, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 0}); });
    EXPECT_NE(why.find("a largest request of 0 words"), std::string::npos) << why;
    why = run(
        3, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 2000, .maxRequest = 5}); },
        [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("declared with another capacity"), std::string::npos) << why;
    why = run(
        3, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = BumpForm::Guarded}); },
        [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("declared with another capacity or form"), std::string::npos) << why;
    // Kernels sharing a pool may differ in what their demand is (the pool's LowerBound when any is).
    EXPECT_EQ(run(
                  3,
                  [&](PassEncoder& e) {
                      e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .demand = BumpDemand::LowerBound});
                  },
                  [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); }),
              "");
    // A guarded pool, at a fragment stage too: capacity + 2^24 x largest request < 2^32, whatever the threads.
    EXPECT_EQ(run(4, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 255, .form = BumpForm::Guarded});
                  e.draw(pipe.get(), push, 16, 3, 1u << 30);
              }),
              "");
    why = run(4, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = 1000, .maxRequest = 256, .form = BumpForm::Guarded});
    });
    EXPECT_NE(why.find("bump: pass 4: a guarded pool of capacity 1000"), std::string::npos) << why;
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = BumpForm::Guarded});
                  e.dispatchIndirect(pipe.get(), push, 16, 1, 0);  // no maximum: a guarded pool counts no threads
              }),
              "");
}

// An unguarded pool's load is counted per recording, from a header the graph writes whole: a pool bumped across
// recordings bumps by the guarded form, so an unguarded pool in a carried slot is refused by name, with that way out,
// whatever writes it; in any other slot an earlier fill or copy of the graph writes the header's 16 bytes, checked
// once every earlier pass is recorded (at the latest, when the pool's segment is submitted). A guarded pool's check
// rests on no load, so it may live in a carried slot as it is.
TEST(Recording, AnUnguardedPoolsHeaderIsWrittenWholeByAnEarlierFillOrCopyAndNeverCarried) {
    // Carried: refused even when a covering fill precedes it; the guarded form accepted either way.
    Builder first;
    const uint32_t k = first.scratch(64, 9);
    first.slot(k).kept = true;
    first.compute({{k, W, kStageCompute}});
    for (bool write : {false, true})
        for (BumpForm form : {BumpForm::Unguarded, BumpForm::Guarded}) {
            Fixture f;
            auto frame = f.admit();
            auto r1 = f.record(frame, first.build());
            ASSERT_EQ(r1->refusal(), "");
            Builder b;
            const uint32_t c = b.scratch(64, 9);
            b.slot(c).carried = true;
            if (write) b.fill(c);
            const uint32_t pass = b.compute({{c, RW, kStageCompute}});
            auto r = f.d().record(frame, b.build());
            ASSERT_EQ(r->refusal(), "");
            if (write) ASSERT_TRUE(r->list(0)->fill(0, 0, 64, 0));
            PassEncoder* e = r->list(0)->compute(pass);
            ASSERT_TRUE(e);
            e->bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = form});
            e->end();
            if (form == BumpForm::Unguarded) {
                const std::string why = r->refusal();
                EXPECT_NE(why.find("bump: pass " + std::to_string(pass) + ": an unguarded pool in carried slot"),
                          std::string::npos)
                    << why;
                EXPECT_NE(why.find("the guarded form"), std::string::npos) << "names the way out: " << why;
            } else {
                EXPECT_EQ(r->refusal(), "") << (write ? "written first" : "guarded, not written");
            }
            r->drop();
        }
    // Not carried: the fill before the bump covers its header or not; in its own list, recorded after the bump's, it
    // is judged at submit. Pass 0 fills the 64-byte slot from `from` for `bytes`; pass 1 bumps the header at 0 (list
    // 1 when `lists`).
    struct Case {
        uint64_t from, bytes;
        bool lists;
        bool ok;
    };
    for (const Case c : {Case{16, 48, false, false}, Case{0, 64, false, true}, Case{0, 16, false, true},
                         Case{4, 16, false, false}, Case{16, 48, true, false}, Case{0, 64, true, true}}) {
        Fixture f;
        Builder b;
        const uint32_t pool = b.scratch(64);
        b.fill(pool);
        b.compute({{pool, RW, kStageCompute}});
        if (c.lists) b.lists({1});
        auto r = f.d().record(f.admit(), b.build());
        auto bump = [&] {
            PassEncoder* e = r->list(c.lists ? 1 : 0)->compute(1);
            ASSERT_TRUE(e);
            e->bump({.use = 0, .capacity = 1000, .maxRequest = 5});
            e->end();
        };
        if (c.lists) bump();  // before the fill is recorded
        ASSERT_TRUE(r->list(0)->fill(0, c.from, c.bytes, 0));
        if (!c.lists) bump();
        for (uint32_t l = 0; l < (c.lists ? 2u : 1u); ++l) ASSERT_TRUE(r->list(l)->end()) << r->refusal();
        const Serial s = f.submitAll(r);
        const std::string at = "fill " + std::to_string(c.from) + "+" + std::to_string(c.bytes) +
                               (c.lists ? ", in an earlier list" : "");
        if (c.ok) {
            EXPECT_NE(s, 0u) << at << ": " << r->refusal();
        } else {
            EXPECT_EQ(s, 0u) << at;
            EXPECT_NE(r->refusal().find("pass 1: the unguarded pool in slot 0 at offset 0: no earlier fill or copy of "
                                        "the graph writes its header's 16 bytes"),
                      std::string::npos)
                << at << ": " << r->refusal();
        }
    }
}

// The header check costs nothing on a slot no unguarded pool can use: only fills and copies of a slot with a ReadWrite
// use at kStageCompute alone are tracked (SlotFacts::bumpHeader); a graph of ordinary transfers tracks none.
TEST(Recording, OnlyASlotThatCanHoldAnUnguardedHeaderTracksItsWrites) {
    Fixture f;
    Builder b;
    const uint32_t plain = b.scratch(64), dst = b.scratch(64), pool = b.scratch(64), rendered = b.scratch(64),
                   tex = b.texture();
    b.fill(plain);                                                         // 0: not a header's slot
    b.copy(plain, dst);                                                    // 1: nor this
    b.fill(pool);                                                          // 2: a header's slot (pass 4)
    b.fill(rendered);                                                      // 3: read-written at a fragment stage only
    b.compute({{pool, RW, kStageCompute}});                                // 4
    b.render({{rendered, RW, kStageFragment}, {tex, W, kStageColorTarget}});  // 5
    const PassGraph g = b.build();
    auto r = f.record(f.admit(), g);
    ASSERT_EQ(r->refusal(), "");
    EXPECT_EQ(detail::trackedByteWrites(*r), 1u) << "the fill of the slot an unguarded pool can use, alone";
}

TEST(Recording, AnUnguardedBumpPoolIsRefusedInANativePass) {
    Fixture f;
    Builder b;
    const uint32_t pool = b.scratch(64);
    b.fill(pool);
    b.pass(PassKind::Native, {{pool, RW, kStageCompute}});
    const PassGraph g = b.build();
    for (BumpForm form : {BumpForm::Unguarded, BumpForm::Guarded}) {
        auto r = f.d().record(f.admit(), g);
        ASSERT_TRUE(r->list(0)->fill(0, 0, 64, 0));
        PassEncoder* e = r->list(0)->native(1);
        ASSERT_TRUE(e);
        e->bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = form});
        e->end();
        if (form == BumpForm::Unguarded)
            EXPECT_NE(r->refusal().find("an unguarded pool in a Native pass"), std::string::npos) << r->refusal();
        else
            EXPECT_EQ(r->refusal(), "");
    }
}

// ---- Submission, completion, mark -----------------------------------------------------------------------------------

TEST(Submit, NeverBlocksCompletesInSerialOrderAndMarkFollowsEverythingBefore) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f1 = f.admit(), f2 = f.admit();
    auto r1 = f.record(f1, g), r2 = f.record(f2, g);
    const Serial s1 = f.submitAll(r1), s2 = f.submitAll(r2);
    ASSERT_TRUE(s1 && s2 && s2 > s1);
    const Serial m = f.d().mark();
    std::vector<Serial> seen;
    for (Serial x : {m, s2, s1}) f.d().onComplete(x, [&](const Completion& c) { seen.push_back(c.serial); });
    EXPECT_TRUE(seen.empty());
    EXPECT_FALSE(f.t->complete(s2)) << "the oldest first";
    EXPECT_TRUE(f.t->complete(s1));
    EXPECT_EQ(seen, (std::vector<Serial>{s1}));
    EXPECT_TRUE(f.t->complete());
    EXPECT_EQ(seen, (std::vector<Serial>{s1, s2, m})) << "the mark follows everything submitted before it";
    EXPECT_EQ(f.d().finished(), m);
    EXPECT_EQ(f.d().wait(s2).outcome, Outcome::Completed);
    // A mark with nothing outstanding completes at once.
    const Serial m2 = f.d().mark();
    EXPECT_EQ(f.d().finished(), m2);
}

// Nothing a recording holds is released while one of its lists is being recorded (gpu.h, Recording): a render pass is
// open on a later segment's texture slot, on this thread, when another thread delivers the failure of an earlier
// segment. The recording stops (its later segments never run), the open pass records nothing more and its end()
// touches nothing freed, and the texture and the slot's memory go back only once the list has ended. The texture stays
// placed (gpu.h, "Release"): going back is joining the frame pool's kept images, where a later frame could bind it.
TEST(Record, AStoppedRecordingReleasesNothingWhileOneOfItsListsIsRecorded) {
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    Builder b;
    const uint32_t a = b.scratch(256), s = b.scratch(256), tex = b.texture();
    b.compute({{a, W, kStageCompute}});                                // 0: segment 0
    b.render({{s, W, kStageFragment}, {tex, W, kStageColorTarget}});  // 1: segment 1
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    auto r = f.d().record(f.admit(), g);
    ASSERT_EQ(r->refusal(), "");
    PassEncoder* e0 = r->list(0)->compute(0);
    ASSERT_TRUE(e0);
    e0->end();
    ASSERT_TRUE(r->list(0)->end());
    const Serial s0 = f.submit(r, 0);
    ASSERT_NE(s0, 0u);
    PassEncoder* e1 = r->list(1)->render(1, std::array{Attachment{.use = 1}});
    ASSERT_TRUE(e1);
    const auto kept = [&] { return detail::coreOf(f.d()).reclaimStats().keptImages; };
    ASSERT_EQ(f.t->placedTextures(), 1u);
    ASSERT_EQ(kept(), 0u);
    ASSERT_EQ(f.t->bytes(*r, s).size(), 256u);
    std::thread deliver([&] { f.t->complete(s0, true, "a fault"); });
    deliver.join();
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("segment 0"), std::string::npos) << r->refusal();
    EXPECT_EQ(f.t->placedTextures(), 1u) << "the texture was unplaced under the open pass";
    EXPECT_EQ(kept(), 0u) << "the texture went back to the kept images under the open pass";
    EXPECT_EQ(f.t->bytes(*r, s).size(), 256u) << "the slot's memory went back under the open pass";
    const uint8_t push[16] = {};
    e1->draw(pipe.get(), push, 16, 3);  // records nothing more, and refuses nothing more
    e1->end();
    EXPECT_FALSE(r->list(1)->end()) << "a list of a stopped recording does not end as if it would run";
    EXPECT_EQ(kept(), 1u) << "the list has ended: its recording's texture goes back, kept placed";
    EXPECT_EQ(f.t->placedTextures(), 1u) << "and stays placed";
    EXPECT_EQ(f.t->bytes(*r, s).size(), 0u) << "and its slot's memory";
    EXPECT_EQ(f.submit(r, 1), 0u) << "its later segment never runs";
    EXPECT_EQ(f.d().errorCount(), 1u) << "the fault alone: the open pass's calls after it count nothing";
}

// No callback runs while its thread holds a lock of the layer's (the device's, a recording's pins or bump state, the
// submitters'): recorders on other threads admit, record, pin, submit and let go, while this thread completes. Every
// hook, waiter and growth callback, and the destructor of what each one owns, checks the count of layer locks held on
// the thread it runs on (layerLocksHeld). PLD_CALLBACK_ROUNDS sets each recorder's rounds.
TEST(Record, NoCallbackRunsWhileItsThreadHoldsALayerLock) {
    const char* env = std::getenv("PLD_CALLBACK_ROUNDS");
    const int rounds = env ? std::atoi(env) : 60;
    constexpr int kRecorders = 3;
    std::atomic<int> underLock{0}, ran{0}, destroyed{0};
    const auto check = [&] {
        if (detail::layerLocksHeld()) ++underLock;
        ++ran;
    };
    struct Owned {  // what a callback owns: destroyed wherever its last copy goes
        std::atomic<int>* underLock;
        std::atomic<int>* destroyed;
        ~Owned() {
            if (detail::layerLocksHeld()) ++*underLock;
            ++*destroyed;
        }
    };
    const auto owned = [&] { return std::make_shared<Owned>(Owned{&underLock, &destroyed}); };
    {
        Fixture f;
        Builder b;
        const uint32_t s0 = b.scratch(1 * KiB), s1 = b.scratch(1 * KiB);
        b.compute({{s0, W, kStageCompute}});
        b.compute({{s1, W, kStageCompute}});
        b.lists({1}).segments({1});
        const PassGraph g = b.build();
        std::atomic<int> working{kRecorders};
        std::vector<std::thread> recorders;
        for (int i = 0; i < kRecorders; ++i)
            recorders.emplace_back([&, i] {
                for (int round = 0; round < rounds; ++round) {
                    Reservation res;
                    res.scratch = 4 * KiB;
                    Admission a = f.d().admit(f.d().frameBudget(), res);
                    if (!a.frame) {  // the budget is full: wait for room, then go on
                        std::atomic<bool> room{false};
                        f.d().frameBudget().whenRoom(a.refused.ticket(), [&room, &check, o = owned()] {
                            check();
                            room = true;
                        });
                        while (!room.load()) std::this_thread::yield();
                        continue;
                    }
                    auto range = f.d().allocate(f.d().residentBudget(), 256, "r" + std::to_string(i));
                    if (auto st = f.d().stage(range)) st->commit();
                    if (round % 2) (void)a.frame->grow(1, 1 * KiB, [&check, o = owned()](bool, const std::string&) {
                        check();
                    });
                    auto r = f.d().record(a.frame, g);
                    r->onSegment([&check, o = owned()](SegmentEvent&) { check(); });
                    r->onDone([&check, o = owned()](const Completion&) { check(); });
                    (void)r->pin(range);
                    if (!Fixture::recordAll(*r, g)) continue;
                    const Serial last = f.submitAll(r);
                    if (last) f.d().onComplete(last, [&check, o = owned()](const Completion&) { check(); });
                    if (round % 3 == 0) r->drop();
                    a.frame->release();
                }
                --working;
            });
        while (working.load()) f.t->complete() || (std::this_thread::yield(), true);
        for (std::thread& t : recorders) t.join();
        f.t->completeAll();
        f.d().wait(f.d().mark());
    }
    EXPECT_GT(ran.load(), kRecorders * rounds) << "the callbacks did not run: the case is vacuous";
    EXPECT_GT(destroyed.load(), 0);
    EXPECT_EQ(underLock.load(), 0) << "a callback, or what one owned, ran on a thread holding a layer lock";
}

// The same rule with the lists on threads of their own and no device lock on their path (NX3): each list of a later
// segment opens a pass on its own slot and texture, reads them while the pass is open, and ends, while another thread
// delivers the failure of the first segment: before any list starts, or once 0 to 4 of them have begun, by the round.
// However the two interleave, no slot's memory goes while a pass that binds it is open, and once the last list has
// finished everything goes back, once: the slots' memory, and every texture to the kept images. ThreadSanitizer reads
// the count's handshake (RecordingImpl::releaseHeld) here. A thread that waits for another blocks: lists that read
// until the stop came would hold the device's lock in turn, and a delivery, which needs that lock, could starve.
TEST(Record, AStopRacingListsOnOtherThreadsReleasesOnlyAfterTheLastListFinishes) {
    constexpr uint32_t kLists = 4, kRounds = 200;
    uint32_t openedBeforeStop = 0, refusedAfterStop = 0;
    for (uint32_t round = 0; round < kRounds; ++round) {
        Fixture f;
        auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
        Builder b;
        b.compute({{b.scratch(256), W, kStageCompute}});
        std::vector<uint32_t> slots;
        for (uint32_t i = 0; i < kLists; ++i) {
            const uint32_t s = b.scratch(256), t = b.texture();
            b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
            slots.push_back(s);
        }
        static_assert(kLists == 4);
        b.lists({1, 2, 3, 4}).segments({1});
        const PassGraph g = b.build();
        auto r = f.d().record(f.admit(16 * KiB, 0, 0, 32 * KiB), g);
        ASSERT_EQ(r->refusal(), "");
        PassEncoder* e0 = r->list(0)->compute(0);
        ASSERT_TRUE(e0);
        e0->end();
        ASSERT_TRUE(r->list(0)->end());
        const Serial s0 = f.submit(r, 0);
        ASSERT_NE(s0, 0u);
        const auto kept = [&] { return detail::coreOf(f.d()).reclaimStats().keptImages; };
        ASSERT_EQ(kept(), 0u);
        std::atomic<uint32_t> opened{0}, lost{0};
        std::mutex m;
        std::condition_variable cv;
        bool go = false, stopped = false;  // these and begun: under m
        uint32_t begun = 0;                // lists whose pass has opened or been refused
        const auto tell = [&](auto change) {
            {
                std::lock_guard<std::mutex> l(m);
                change();
            }
            cv.notify_all();
        };
        const auto await = [&](auto reached) {
            std::unique_lock<std::mutex> l(m);
            cv.wait(l, reached);
        };
        std::vector<std::thread> lists;
        for (uint32_t i = 0; i < kLists; ++i)
            lists.emplace_back([&, i] {
                await([&] { return go; });
                List* l = r->list(i + 1);
                PassEncoder* e = l->compute(i + 1);
                if (e) ++opened;
                tell([&] { ++begun; });
                if (e) {
                    const uint8_t push[16] = {};
                    const auto use = [&](int times) {
                        for (int n = 0; n < times; ++n) {
                            if (f.t->bytes(*r, slots[i]).size() != 256) ++lost;  // its slot's memory, still held
                            (void)e->address(0), (void)e->handle(1);
                            e->dispatch(pipe.get(), push, 16, 1);
                        }
                    };
                    // The pass stays open across the stop: used while the delivery may be running, and after it.
                    use(16);
                    await([&] { return stopped; });
                    use(4);
                    e->end();
                }
                l->end();
            });
        // One round in six delivers before any list starts (the stop first); the rest race it, once 0 to 4 have begun.
        const uint32_t step = round % (kLists + 2);
        const bool stopFirst = step == 0;
        if (stopFirst) f.t->complete(s0, true, "a fault"), stopped = true;
        std::thread deliver([&] {
            if (stopFirst) return;
            await([&] { return go && begun >= step - 1; });
            f.t->complete(s0, true, "a fault");
            tell([&] { stopped = true; });
        });
        tell([&] { go = true; });
        for (auto& t : lists) t.join();
        deliver.join();
        EXPECT_EQ(lost.load(), 0u) << "round " << round << ": a slot's memory went under an open pass";
        EXPECT_EQ(r->state(), RecordingState::Refused);
        for (uint32_t s : slots) EXPECT_EQ(f.t->bytes(*r, s).size(), 0u) << "round " << round << ": slot " << s;
        EXPECT_EQ(kept(), kLists) << "round " << round << ": every texture back, kept placed, once";
        EXPECT_EQ(f.d().errorCount(), 1u) << "round " << round << ": the fault alone";
        opened.load() ? ++openedBeforeStop : ++refusedAfterStop;
    }
    // Both orders were seen: lists that opened before the stop, and rounds where the stop came first.
    std::printf("[core] %u of %u rounds had a list open when the recording stopped\n", openedBeforeStop, kRounds);
    EXPECT_GT(openedBeforeStop, 0u);
    EXPECT_GT(refusedAfterStop, 0u);
}

// The lifetime rule (gpu.h, Recording) as one property over seeded interleavings. Each list is recorded on a thread of
// its own, which opens its pass (pushing the addresses the pass's uses name), then ends its list or abandons it, a
// pass left open among them, and lets go of its handle; meanwhile another thread submits segments, fails them or has
// its hook reject them, drops the recording, resizes its products, releases its frame and lets go of its own handle,
// in an order the seed picks. Nothing a native list names is freed or unplaced while that list is still recorded or in
// flight, and once everything is over, everything is freed. PLD_LIFETIME_SEEDS sets how many seeds run.
TEST(Record, NothingANativeListNamesIsFreedWhileItIsRecordedOrInFlight) {
    const char* env = std::getenv("PLD_LIFETIME_SEEDS");
    const int seeds = env ? std::atoi(env) : 300;
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    Builder b;
    const uint32_t a = b.scratch(256), tex = b.texture(), p = b.product(false, 256), q = b.product(true, 256);
    b.compute({{a, W, kStageCompute}, {p, R, kStageCompute}, {q, W, kStageCompute}});         // 0: list 0, segment 0
    b.render({{tex, W, kStageColorTarget}, {a, R, kStageFragment}, {q, R, kStageFragment}});  // 1: list 1, segment 1
    b.compute({{a, RW, kStageCompute}, {p, R, kStageCompute}});                               // 2: list 2, segment 1
    b.lists({1, 2}).segments({1});
    const PassGraph g = b.build();
    Builder pb;
    pb.compute({{pb.product(true, 256), W, kStageCompute}});
    const PassGraph pg = pb.build();
    const Reservation need = f.d().need(g);
    const uint64_t baseline = f.t->liveAllocations();
    auto jitter = [](std::mt19937& rng) {
        if (rng() % 2) std::this_thread::yield();
        else std::this_thread::sleep_for(std::chrono::microseconds(rng() % 40));
    };
    for (int seed = 0; seed < seeds; ++seed) {
        SCOPED_TRACE("seed " + std::to_string(seed));
        std::mt19937 rng{uint32_t(seed)};
        std::shared_ptr<Frame> frame = f.d().admit(f.d().frameBudget(), need).frame;
        ASSERT_TRUE(frame);
        auto pp = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "p"}}, "p");
        auto qq = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "q"}}, "q");
        // p's producer, never submitted: the reader below binds p Producing (a reader of an Empty product is refused
        // at record), and dropping the producer fails p, which lets it be resized under the reader (case 4).
        std::shared_ptr<Recording> producer = f.d().record(frame, pg, Bindings{{{pp, 0, nullptr, 0}}});
        ASSERT_EQ(producer->refusal(), "");
        std::shared_ptr<Recording> r = f.d().record(frame, g, Bindings{{{}, {}, {pp, 0, nullptr, 0}, {qq, 0, nullptr, 0}}});
        ASSERT_EQ(r->refusal(), "");
        const bool reject = rng() % 3 == 0;
        r->onSegment([reject](SegmentEvent& e) {
            if (reject) e.reject("rejected by its hook");
        });
        std::vector<std::thread> lists;
        for (uint32_t li = 0; li < 3; ++li)
            lists.emplace_back([&, li, mine = r, s = rng()]() mutable {
                std::mt19937 lr{s};
                List* l = mine->list(li);
                jitter(lr);
                PassEncoder* e = li == 1 ? l->render(1, std::array{Attachment{.use = 0}}) : l->compute(li);
                if (e) {
                    uint64_t push[4] = {};
                    for (uint32_t u = 0; u < 3; ++u) push[u] = e->address(u);
                    jitter(lr);
                    if (li == 1) e->draw(pipe.get(), push, sizeof push, 3);
                    else e->dispatch(pipe.get(), push, sizeof push, 1);
                    jitter(lr);
                    if (lr() % 5) e->end();  // else left open: the list's end is refused, or never comes
                }
                if (lr() % 5) l->end();  // else abandoned
                jitter(lr);
                mine.reset();
            });
        bool released = false;
        for (int step = 0; step < 14; ++step) {
            jitter(rng);
            switch (rng() % 8) {
                case 0:
                    if (r) f.submit(r, 0);
                    break;
                case 1:
                    if (r) f.submit(r, 1);
                    break;
                case 2: f.t->complete(0, rng() % 2 == 0, "a fault"); break;
                case 3:
                    if (r && rng() % 3 == 0) r->drop();
                    break;
                case 4:
                    if (producer) producer.reset();  // dropped: p fails, and is resized below while r binds it
                    resized(pp->resize(0, 256));
                    break;
                case 5: resized(qq->resize(0, 256)); break;
                case 6:
                    if (!released && rng() % 2) frame->release(), released = true;
                    break;
                case 7:
                    if (rng() % 3 == 0) r.reset();
                    break;
            }
        }
        for (std::thread& t : lists) t.join();
        if (r) f.submit(r, 0), f.submit(r, 1);
        f.t->completeAll();
        r.reset(), producer.reset();
        if (!released) frame->release();
        frame.reset(), pp.reset(), qq.reset();
        ASSERT_EQ(f.t->lifetimeViolations(), 0u) << f.t->lastLifetimeViolation();
        ASSERT_EQ(f.t->badFrees(), 0u);
        // Everything is let go once it is over (gpu.h, "Release"): after the reclaim step nothing is retired, no frame
        // holds a chunk, the only allocations left are the frame pool's idle chunks and the products' memory kept for
        // the next, and the only textures placed are its kept images.
        f.d().reclaim();
        const detail::ReclaimStats rs = detail::coreOf(f.d()).reclaimStats();
        const detail::FramePoolStats fp = detail::coreOf(f.d()).framePool();
        ASSERT_EQ(rs.retired, 0u);
        ASSERT_EQ(rs.framesInFlight, 0u);
        ASSERT_EQ(fp.bytes, fp.idleBytes) << "a frame holds a chunk";
        ASSERT_EQ(f.t->placedTextures(), rs.keptImages) << "a placed texture that is no kept image";
        ASSERT_EQ(f.d().derivedBudget().used(), 0u);
        ASSERT_EQ(f.t->liveAllocations(), baseline + fp.chunks + f.d().outstanding().spareRanges)
            << "everything else is freed once it is over";
        if (seed % 2 == 0 && seed + 1 < seeds) continue;  // the next seed's products take what this one's left
        giveBackKept(f.d(), f.d().derivedBudget());
        ASSERT_EQ(f.t->liveAllocations(), baseline + fp.chunks) << "counted as kept, and not given back";
    }
}

// A resized component's old memory stays charged to its budget for as long as a recording binding it holds it, and is
// credited when the last one lets it go, not at the resize: an owner that drops a producer whose list is still open,
// keeps its handle and resizes the failed product, again and again, holds every generation it made, and the budget
// says so. A resize that needs room for both generations and finds none is refused, as any resize that does not fit.
TEST(Record, AResizedComponentsOldMemoryStaysChargedUntilItsLastHolderGoes) {
    Fixture f;
    auto frame = f.admit();
    Budget& derived = f.d().derivedBudget();  // 64 KiB
    Builder b;
    const uint32_t x = b.product(true, 4 * KiB);
    b.compute({{x, W, kStageCompute}});
    const PassGraph g = b.build();
    auto p = f.d().product(derived, {{SlotKind::Bytes, 4 * KiB, {}, "p"}}, "p");
    ASSERT_EQ(derived.used(), 4 * KiB);
    const uint64_t live0 = f.t->liveAllocations();
    std::vector<std::shared_ptr<Recording>> held;
    for (uint64_t gen = 1; gen <= 4; ++gen) {
        auto r = f.d().record(frame, g, Bindings{{{p, 0, nullptr, 0}}});
        ASSERT_EQ(r->refusal(), "");
        ASSERT_TRUE(r->list(0)->compute(0));  // its list stays open
        r->drop();
        ASSERT_EQ(p->state(), ProductState::Failed);
        ASSERT_TRUE(resized(p->resize(0, 4 * KiB)));
        held.push_back(r);
        EXPECT_EQ(f.t->liveAllocations(), live0 + gen) << "every generation a held recording binds is alive";
        EXPECT_EQ(derived.used(), (gen + 1) * 4 * KiB) << "and charged: the held ones and the current one";
    }
    // The budget full: no room for another generation while the current one is held.
    auto big = f.d().product(derived, {{SlotKind::Bytes, 44 * KiB, {}, "big"}}, "big");
    ASSERT_EQ(derived.used(), 64 * KiB);
    {
        auto r = f.d().record(frame, g, Bindings{{{p, 0, nullptr, 0}}});
        ASSERT_TRUE(r->list(0)->compute(0));
        r->drop();
        EXPECT_FALSE(resized(p->resize(0, 4 * KiB))) << "the old generation is held: the new one needs room of its own";
        EXPECT_EQ(derived.used(), 64 * KiB);
        r->list(0)->end();  // the list goes: its generation, the current one, is held by nothing but the product
        EXPECT_TRUE(resized(p->resize(0, 4 * KiB))) << "an unheld old generation goes at the resize: room for the delta";
        EXPECT_EQ(derived.used(), 64 * KiB);
    }
    big.reset();
    ASSERT_EQ(derived.used(), 20 * KiB);
    for (size_t i = 0; i < held.size(); ++i) {
        held[i]->list(0)->end();  // its list ends: the generation it held goes, and its charge with it
        EXPECT_EQ(derived.used(), (held.size() - i) * 4 * KiB);
    }
    // Credited at once, and with a frame in flight kept for the next of their size (gpu.h, "Release").
    f.d().reclaim();
    EXPECT_EQ(f.t->liveAllocations(), live0 + f.d().outstanding().spareRanges);
    giveBackKept(f.d(), derived);
    EXPECT_EQ(f.t->liveAllocations(), live0);
    held.clear();
    p.reset();
    EXPECT_EQ(derived.used(), 0u);
}

// Memory of no bytes is refused by name (gpu.h, Device::product, allocate): a budget charges a part 256-byte aligned,
// which is nothing for zero bytes, while a device allocates at least 256, so a zero-byte part would hold memory no
// budget counts. A product with such a component, a resize to zero, a zero-byte range and a texture of no texels
// are each refused, and nothing is allocated or charged.
TEST(Budget, MemoryOfNoBytesIsRefusedByNameAndNothingIsHeldUncharged) {
    Fixture f;
    Budget& derived = f.d().derivedBudget();
    const uint64_t live0 = f.t->liveAllocations();
    auto p = f.d().product(derived, {{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 0, {}, "empty"}}, "p");
    EXPECT_EQ(p->state(), ProductState::Refused);
    EXPECT_NE(p->refusal().find("'empty'"), std::string::npos) << p->refusal();
    EXPECT_NE(p->refusal().find("no bytes"), std::string::npos) << p->refusal();
    TextureDesc none;
    none.width = 0, none.height = 16;
    auto t = f.d().product(derived, {{SlotKind::Texture, 0, none, "flat"}}, "t");
    EXPECT_EQ(t->state(), ProductState::Refused);
    EXPECT_NE(t->refusal().find("'flat'"), std::string::npos) << t->refusal();
    EXPECT_EQ(derived.used(), 0u);
    EXPECT_EQ(f.t->liveAllocations(), live0);

    auto q = f.d().product(derived, {{SlotKind::Bytes, 256, {}, "q"}}, "q");
    ASSERT_EQ(q->state(), ProductState::Empty);
    EXPECT_FALSE(resized(q->resize(0, 0))) << "a resize to zero bytes";
    EXPECT_EQ(q->component(0).bytes, 256u) << "a refused resize changes nothing";
    EXPECT_EQ(derived.used(), 256u);

    auto r = f.d().allocate(f.d().residentBudget(), 0, "nothing");
    EXPECT_EQ(r->state(), RangeState::Refused);
    EXPECT_NE(r->refusal().find("no bytes"), std::string::npos) << r->refusal();
    auto rt = f.d().allocateTexture(f.d().residentBudget(), none, "flat texture");
    EXPECT_EQ(rt->state(), RangeState::Refused);
    EXPECT_NE(rt->refusal().find("no bytes"), std::string::npos) << rt->refusal();
    EXPECT_EQ(f.d().residentBudget().used(), 0u);
    EXPECT_EQ(f.t->liveAllocations(), live0 + 1) << "q's memory alone";
}

// A hook's target goes outside the device's lock (gpu.h, Recording::onSegment, onDone): a replaced hook, and a hook that
// replaces itself while it runs, are destroyed with no layer lock held, so what their captures release may call back
// into the layer.
TEST(Record, AReplacedHooksTargetIsDestroyedOutsideTheDevicesLock) {
    struct Probe {
        std::atomic<int>* destroyed;
        std::atomic<int>* underLock;
        ~Probe() {
            if (detail::layerLocksHeld()) ++*underLock;
            ++*destroyed;
        }
    };
    std::atomic<int> destroyed{0}, underLock{0};
    auto probe = [&] { return std::make_shared<Probe>(&destroyed, &underLock); };
    // A capture held by value, each copy's destruction seen: no copy of a hook is destroyed under a lock either.
    struct Copied {
        std::atomic<int>* underLock;
        explicit Copied(std::atomic<int>* u) : underLock(u) {}
        Copied(const Copied& o) : underLock(o.underLock) {}
        ~Copied() {
            if (detail::layerLocksHeld()) ++*underLock;
        }
    };
    {
        Fixture f;
        Builder b;
        b.compute({{b.scratch(), W, kStageCompute}});
        const PassGraph g = b.build();
        auto r = f.record(f.admit(), g);
        r->onSegment([p = probe()](SegmentEvent&) {});
        r->onSegment([p = probe()](SegmentEvent&) {});  // the first goes here
        r->onDone([p = probe()](const Completion&) {});
        r->onDone([p = probe(), c = Copied(&underLock)](const Completion&) {});  // the first goes here
        EXPECT_EQ(destroyed.load(), 2);
        // A hook that replaces itself while it runs: its target's last copy goes when the pump is done with it.
        bool ran = false;
        r->onSegment([&, p = probe()](SegmentEvent&) {
            ran = true;
            r->onSegment([](SegmentEvent&) {});
        });
        EXPECT_EQ(destroyed.load(), 3) << "the second segment hook went when the third replaced it";
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u);
        f.t->complete(s);
        EXPECT_TRUE(ran);
        EXPECT_EQ(destroyed.load(), 5) << "the self-replacing hook, and the done hook once called, have gone";
        r.reset();
    }
    EXPECT_EQ(destroyed.load(), 5) << "every hook has gone";
    EXPECT_EQ(underLock.load(), 0) << "a hook's target was destroyed under a layer lock";
}

// Under SyncMode::Oracle a submission is waited for in submit (Backend::drain). Made on the delivering thread (inside a
// segment hook or a completion waiter), it would wait for the thread that has to complete it: it is refused by name, and
// the recording with it.
TEST(Submit, ABlockingSubmitOnTheDeliveringThreadIsRefusedByName) {
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    Fixture f(DeviceClass::VulkanCore, o);
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = f.admit();
    auto first = f.record(frame, g), second = f.record(frame, g);
    Serial inner = ~Serial(0);
    first->onSegment([&](SegmentEvent&) { inner = f.submit(second, 0); });
    const Serial s = f.submitAll(first);
    ASSERT_NE(s, 0u);
    EXPECT_EQ(f.d().wait(s).outcome, Outcome::Completed);
    EXPECT_EQ(inner, 0u) << "the hook's submit was not refused";
    EXPECT_EQ(second->state(), RecordingState::Refused);
    EXPECT_NE(second->refusal().find("delivering thread"), std::string::npos) << second->refusal();
    // From an owner's thread the same submit goes.
    auto third = f.record(frame, g);
    EXPECT_NE(f.submitAll(third), 0u);
    f.t->completeAll();
    // A submission of empty segments alone is an ordinary one: under Oracle its own submit drives it to its end and
    // delivers it on the caller's thread, which is then the delivering thread: a submit from its hook is refused by name.
    Builder w;
    const uint32_t k = w.scratch(256, 9);
    w.slot(k).kept = true;
    w.compute({{k, W, kStageCompute}});
    auto writer = f.record(frame, w.build());
    Builder rd;
    const uint32_t c = rd.scratch(256, 9);
    rd.slot(c).carried = true;
    rd.compute({{c, R, kStageCompute}, {rd.scratch(256, 1), W, kStageCompute}});
    auto reader = f.record(frame, rd.build());
    ASSERT_EQ(reader->state(), RecordingState::Recording) << reader->refusal();
    writer->drop();  // the slot's last write will never be submitted: the reader's segment is empty
    auto fourth = f.record(frame, g);
    Serial fromEmpty = ~Serial(0);
    reader->onSegment([&](SegmentEvent&) { fromEmpty = f.submit(fourth, 0); });
    ASSERT_NE(f.submitAll(reader), 0u) << reader->refusal();
    EXPECT_EQ(fromEmpty, 0u) << "a submit from an empty segment's hook was not refused";
    EXPECT_NE(fourth->refusal().find("delivering thread"), std::string::npos) << fourth->refusal();
}

// Under Oracle a submit returns once its submission is delivered, its hooks returned, even when another deliverer takes
// that delivery: here a mark() made in the gap between the submission's end and the submitter's own pump (the park
// point Finished, in backendFinished) delivers it and is held inside its hook while the submitter goes on.
TEST(Submit, UnderOracleASubmitReturnsAfterItsDeliveryWhenAnotherDelivererTakesIt) {
    for (bool emptyOne : {false, true}) {
        SCOPED_TRACE(emptyOne ? "empty segments alone" : "a segment that runs");
        DeviceOptions o;
        o.sync = SyncMode::Oracle;
        Fixture f(DeviceClass::VulkanCore, o);
        auto frame = f.admit();
        Builder w;
        const uint32_t k = w.scratch(256, 9);
        w.slot(k).kept = true;
        w.compute({{k, W, kStageCompute}});
        auto writer = f.record(frame, w.build());
        Builder rd;
        const uint32_t c = rd.scratch(256, 9);
        rd.slot(c).carried = true;
        rd.compute({{c, R, kStageCompute}, {rd.scratch(256, 1), W, kStageCompute}});
        if (!emptyOne) ASSERT_NE(f.submitAll(writer), 0u);
        auto reader = f.record(frame, rd.build());
        ASSERT_EQ(reader->state(), RecordingState::Recording) << reader->refusal();
        if (emptyOne) writer->drop();
        std::mutex m;
        std::condition_variable cv;
        bool inHook = false, open = false;
        std::atomic<bool> hookReturned{false}, returned{false}, settledAtReturn{false};
        reader->onSegment([&](SegmentEvent&) {
            std::unique_lock<std::mutex> l(m);
            inHook = true;
            cv.notify_all();
            cv.wait(l, [&] { return open; });
            hookReturned = true;
        });
        auto& core = detail::coreOf(f.d());
        std::thread submitter, marker;
        // On every exit, a failed assertion's included: the park released, the hook's gate opened, both threads joined.
        struct Finish {
            std::function<void()> fn;
            ~Finish() { fn(); }
        } finish{[&] {
            core.releasePark(detail::Core::ParkPoint::Finished);
            {
                std::lock_guard<std::mutex> l(m);
                open = true;
                cv.notify_all();
            }
            if (submitter.joinable()) submitter.join();
            if (marker.joinable()) marker.join();
        }};
        core.armPark(detail::Core::ParkPoint::Finished);
        submitter = std::thread([&] {
            EXPECT_NE(f.submitAll(reader), 0u);
            settledAtReturn = reader->settled(0) && hookReturned.load();
            returned = true;
        });
        ASSERT_TRUE(core.waitParked(detail::Core::ParkPoint::Finished, 5000)) << "the submission's end did not park";
        marker = std::thread([&] { f.d().mark(); });  // delivers the finished submission, held in its hook
        {
            std::unique_lock<std::mutex> l(m);
            ASSERT_TRUE(cv.wait_for(l, std::chrono::seconds(5), [&] { return inHook; })) << "the mark did not deliver it";
        }
        core.releasePark(detail::Core::ParkPoint::Finished);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        EXPECT_FALSE(returned.load()) << "submit returned while its hook, on another deliverer, had not";
        {
            std::lock_guard<std::mutex> l(m);
            open = true;
            cv.notify_all();
        }
        submitter.join();
        marker.join();
        EXPECT_TRUE(settledAtReturn.load()) << "submit returned before its segment was settled";
    }
}

// Under Oracle a submit of no segments from a hook would wait for itself as any other: it gives zero, and counts nothing
// (it names no recording).
TEST(Submit, UnderOracleASubmitOfNoSegmentsFromAHookGivesZero) {
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    Fixture f(DeviceClass::VulkanCore, o);
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = f.admit();
    auto first = f.record(frame, g);
    Serial inner = ~Serial(0);
    first->onSegment([&](SegmentEvent&) { inner = f.d().submit({}); });
    const uint64_t before = f.d().errorCount();
    ASSERT_NE(f.submitAll(first), 0u);
    EXPECT_EQ(inner, 0u) << "a submit of no segments from a hook made a submission it would wait for";
    EXPECT_EQ(f.d().errorCount(), before);
}

// The delivering thread stays the delivering thread inside what a hook's call runs at once: a refusal's onDone, run by
// the refused submit before it returns, is still on it, and an Oracle submit from there is refused by name too.
TEST(Submit, UnderOracleASubmitFromARefusalsImmediateOnDoneInAHookIsRefusedByName) {
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    Fixture f(DeviceClass::VulkanCore, o);
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = f.admit();
    auto first = f.record(frame, g), second = f.record(frame, g), third = f.record(frame, g);
    Serial fromDone = ~Serial(0);
    second->onDone([&](const Completion&) { fromDone = f.submit(third, 0); });
    first->onSegment([&](SegmentEvent&) { EXPECT_EQ(f.submit(second, 0), 0u); });
    ASSERT_NE(f.submitAll(first), 0u);
    EXPECT_EQ(second->state(), RecordingState::Refused);
    EXPECT_EQ(fromDone, 0u) << "a submit from the refused recording's onDone, inside the hook, was not refused";
    EXPECT_NE(third->refusal().find("delivering thread"), std::string::npos) << third->refusal();
}

// The completing thread is the delivering thread for its whole window, not only its delivery: memory the backend
// released as a submission ended (as Metal releases its parked removals) calls a waiter on that thread before the
// submission is delivered, and an Oracle submit from what that waiter's call runs at once (a refusal's onDone) is
// refused by name, where it would wait for the thread that has to complete it.
TEST(Submit, UnderOracleASubmitFromAWaiterCalledAsASubmissionEndsIsRefusedByName) {
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    Fixture f(DeviceClass::VulkanCore, o);
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = f.admit();  // held: no idle reclaim step notes the release first
    auto first = f.record(frame, g), second = f.record(frame, g), third = f.record(frame, g);
    Serial fromDone = ~Serial(0);
    second->onDone([&](const Completion&) { fromDone = f.submit(third, 0); });
    bool called = false, beforeDelivery = false;
    // Past a failed assertion the case returns with the waiter still registered: the frame's release as the locals go
    // would call it on them. Gone before them, this makes it do nothing.
    struct Live {
        std::shared_ptr<bool> on = std::make_shared<bool>(true);
        ~Live() { *on = false; }
    } live;
    Budget& budget = f.d().frameBudget();
    ASSERT_TRUE(budget.whenRoom(roomTicket(f.d(), budget), [&, on = live.on] {
        if (!*on) return;
        called = true;
        beforeDelivery = !first->settled(0);
        EXPECT_EQ(f.submit(second, 0), 0u);
    }));
    ASSERT_FALSE(called);
    // A release made on the completing thread as `first` ends (as Metal releases its parked removals there): under
    // Oracle that is this thread, inside the submit, and it publishes it as it next takes the device's lock, in
    // backendFinished. One byte the backend says it released, beyond what any free gave back.
    detail::backendOf(f.d()).releasedHere(1);
    ASSERT_NE(f.submitAll(first), 0u);
    ASSERT_TRUE(called) << "the release called no waiter";
    EXPECT_TRUE(beforeDelivery) << "the waiter was called after the delivery, not in the window before it";
    EXPECT_EQ(second->state(), RecordingState::Refused);
    EXPECT_EQ(fromDone, 0u) << "a submit from the refused recording's onDone, in the completing thread's window, went";
    EXPECT_NE(third->refusal().find("delivering thread"), std::string::npos) << third->refusal();
}

// Under Oracle a submit waits for its submission, a submission of empty segments alone included: with a staged copy's
// submission still on the device ahead of it, the submit drives that one to its end and returns with both delivered.
TEST(Submit, UnderOracleAnAllEmptySubmissionBehindOutstandingWorkIsDeliveredBySubmit) {
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    Fixture f(DeviceClass::VulkanCore, o);
    auto frame = f.admit();
    Builder w;
    const uint32_t k = w.scratch(256, 9);
    w.slot(k).kept = true;
    w.compute({{k, W, kStageCompute}});
    auto writer = f.record(frame, w.build());
    Builder rd;
    const uint32_t c = rd.scratch(256, 9);
    rd.slot(c).carried = true;
    rd.compute({{c, R, kStageCompute}, {rd.scratch(256, 1), W, kStageCompute}});
    auto reader = f.record(frame, rd.build());
    ASSERT_EQ(reader->state(), RecordingState::Recording) << reader->refusal();
    writer->drop();
    auto range = f.d().allocate(f.d().residentBudget(), 1 * KiB, "lut");
    f.d().stage(range)->commit();
    const Serial copy = f.d().flushUploads();
    ASSERT_EQ(f.t->pending(), std::vector<Serial>{copy}) << "the copy's submission is outstanding";
    int events = 0;
    reader->onSegment([&](SegmentEvent&) { ++events; });
    const Serial s = f.submitAll(reader);
    ASSERT_NE(s, 0u) << reader->refusal();
    EXPECT_EQ(events, 1) << "submit returned before its submission was delivered";
    EXPECT_GE(f.d().finished(), s);
    EXPECT_TRUE(f.t->pending().empty());
    EXPECT_EQ(range->state(), RangeState::Published);
}

// gpu.h, Device::submit: a submit of an already submitted segment is refused and counted; while the recording is
// Submitted its error reaches its onDone, and once it is Done the refusal is synchronous only (errorCount, refusal()).
TEST(Submit, ARefusalAfterDoneIsSynchronousOnly) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = f.admit();
    auto submitted = f.record(frame, g);
    Completion seen;
    submitted->onDone([&](const Completion& c) { seen = c; });
    ASSERT_NE(f.submitAll(submitted), 0u);
    EXPECT_EQ(f.submit(submitted, 0), 0u);
    EXPECT_EQ(submitted->state(), RecordingState::Submitted);
    f.t->completeAll();
    EXPECT_EQ(seen.incidents.size(), 1u) << "a Submitted recording's refusal reaches its onDone";
    auto done = f.record(frame, g);
    ASSERT_NE(f.submitAll(done), 0u);
    f.t->completeAll();
    ASSERT_EQ(done->state(), RecordingState::Done);
    const uint64_t before = f.d().errorCount();
    EXPECT_EQ(f.submit(done, 0), 0u);
    EXPECT_EQ(f.d().errorCount(), before + 1);
    EXPECT_NE(done->refusal().find("already submitted"), std::string::npos) << done->refusal();
    EXPECT_EQ(done->state(), RecordingState::Done);
    // The refusal after Done is an incident naming the recording and no serial, which nothing delivers.
    const IncidentRead rd = f.d().errors(before);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_EQ(rd.incidents[0].scope, IncidentScope::Recording);
    EXPECT_EQ(rd.incidents[0].recording, done->id());
    EXPECT_TRUE(rd.incidents[0].serials.empty());
    EXPECT_EQ(rd.incidents[0].code, int64_t(LayerRule::Submit));
    Completion late;
    late.incidents.assign(99, 1);
    done->onDone([&](const Completion& c) { late = c; });
    EXPECT_TRUE(late.incidents.empty()) << "an onDone registered after Done gets the delivered completion";
}

// A submission of empty segments alone is an ordinary submission with no lists: under Derived its hooks have not run
// when submit returns (it is delivered at its completion, by whoever delivers), under Oracle they have.
TEST(Submit, AnAllEmptySubmissionIsDeliveredAtItsCompletionNotInsideSubmitExceptUnderOracle) {
    for (SyncMode mode : {SyncMode::Derived, SyncMode::Oracle}) {
        SCOPED_TRACE(mode == SyncMode::Oracle ? "Oracle" : "Derived");
        DeviceOptions o;
        o.sync = mode;
        Fixture f(DeviceClass::VulkanCore, o);
        auto frame = f.admit();
        Builder w;
        const uint32_t k = w.scratch(256, 9);
        w.slot(k).kept = true;
        w.compute({{k, W, kStageCompute}});
        auto writer = f.record(frame, w.build());
        Builder rd;
        const uint32_t c = rd.scratch(256, 9);
        rd.slot(c).carried = true;
        rd.compute({{c, R, kStageCompute}, {rd.scratch(256, 1), W, kStageCompute}});
        auto reader = f.record(frame, rd.build());
        ASSERT_EQ(reader->state(), RecordingState::Recording) << reader->refusal();
        writer->drop();
        int events = 0, dones = 0;
        reader->onSegment([&](SegmentEvent& e) {
            ++events;
            EXPECT_EQ(e.completion().outcome, Outcome::Invalidated);
        });
        reader->onDone([&](const Completion&) { ++dones; });
        const Serial s = f.submitAll(reader);
        ASSERT_NE(s, 0u) << reader->refusal();
        if (mode == SyncMode::Derived) {
            EXPECT_EQ(events, 0) << "delivered inside its submit";
            EXPECT_EQ(f.t->pending(), std::vector<Serial>{s}) << "not given to the device";
            EXPECT_TRUE(f.t->submission(s) && f.t->submission(s)->segments.empty()) << "it carries no lists";
            f.t->completeAll();
        }
        EXPECT_EQ(events, 1);
        EXPECT_EQ(dones, 1);
        EXPECT_TRUE(f.t->pending().empty());
    }
}

// A budget's room waiter is called once memory comes back, by the time the layer call that gave it back returns, and
// never under the device's lock: whichever call credits (a completion, a list's end, a drop, a resize, a destructor),
// over seeded sequences of recording, submitting, completing, dropping, resizing, releasing and letting go. Sequence 0
// is the case that stranded the wake: a two-segment producer whose first segment is in flight is dropped before its
// final write, its failed product resized, and the completion frees and credits the old memory with no other call
// after it. PLD_WAKE_SEEDS sets how many random sequences run. The threaded arm is below.
// A device's refusal calls its own caller at most once, by its recovery (gpu.h, "Room"): the first refusal under no
// pressure gates the device, and its waiter is called once as the recovery completes; every refusal while the device
// is gated (a range, a texture, a product, a staging buffer and a surface) waits on a real return and is not called at
// once (it would retry and be refused again, without end, under a refusing device). Memory coming back calls it.
TEST(Budget, ADeviceRefusalDoesNotCallItsOwnCallerAtOnce) {
    Fixture f;
    auto range = f.d().allocate(f.d().residentBudget(), 4 * KiB, "staged");
    ASSERT_EQ(range->state(), RangeState::Allocated);
    auto keep = f.d().allocate(f.d().residentBudget(), 4 * KiB, "comes back");
    ASSERT_EQ(keep->state(), RangeState::Allocated);
    f.t->capMemory(f.t->liveBytes());
    auto first = f.d().allocate(f.d().residentBudget(), 4 * KiB, "first");
    ASSERT_EQ(first->state(), RangeState::Refused);
    EXPECT_EQ(first->refused().obstacle(), RoomObstacle::Device);
    EXPECT_EQ(first->refused().bytes(), 4 * KiB) << "a range's ticket carries its aligned bytes";
    int recovery = 0;
    ASSERT_TRUE(f.d().residentBudget().whenRoom(first->refused().ticket(), [&] { ++recovery; }));
    EXPECT_EQ(recovery, 1) << "the first refusal's recovery did not call it once";
    const PlaneDesc y{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}};
    const TextureDesc td{Format::RGBA8Unorm, 16, 16, 1, 1, 1, kTexSampled};
    struct Try {
        const char* what;
        Budget& budget;
        std::function<Refusal()> attempt;  // its refusal
        uint64_t bytes;                    // what its ticket carries: the request's charge on its budget
    };
    std::vector<Try> tries = {
        {"range", f.d().residentBudget(),
         [&] { return f.d().allocate(f.d().residentBudget(), 4 * KiB, "r")->refused(); }, 4 * KiB},
        {"texture", f.d().residentBudget(),
         [&] { return f.d().allocateTexture(f.d().residentBudget(), td, "t")->refused(); }, textureBytes(td)},
        {"product", f.d().derivedBudget(),
         [&] { return f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4 * KiB, {}, "c"}}, "p")->refused(); },
         4 * KiB},
        {"staging", f.d().residentBudget(), [&] { return f.d().stage(range)->refused(); }, 4 * KiB},
        {"surface", f.d().surfaceBudget(), [&] { return f.t->surface({y}, "s").refused; }, textureBytes(y.texture)},
    };
    std::vector<int> calls(tries.size(), 0);
    for (size_t i = 0; i < tries.size(); ++i) {
        const Refusal r = tries[i].attempt();
        ASSERT_TRUE(r.waits()) << tries[i].what << " was not refused by the device with a wait";
        EXPECT_EQ(r.obstacle(), RoomObstacle::Device) << tries[i].what;
        EXPECT_EQ(r.bytes(), tries[i].bytes) << tries[i].what << "'s ticket does not carry its charge";
        tries[i].budget.whenRoom(r.ticket(), [&calls, i] { ++calls[i]; });
        EXPECT_EQ(calls[i], 0) << "the " << tries[i].what << "'s own refusal called its waiter";
    }
    keep.reset();  // the resident budget's memory comes back (its root's waiters are called)
    for (size_t i = 0; i < tries.size(); ++i)
        if (&tries[i].budget == &f.d().residentBudget()) EXPECT_EQ(calls[i], 1) << tries[i].what;
}

// The rollback still calls a caller its reservation refused: with a reservation's memory held in the making, a second
// call the budget refuses for its bytes waits, and is called when the device refuses the first.
TEST(Budget, ARefusedReservationCallsWhomItsBytesRefused) {
    DeviceOptions o;
    o.budgets.resident = 8 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    f.t->capMemory(f.t->liveBytes());  // the first one's memory is refused when it is made
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Create);
    std::shared_ptr<ResidentRange> first;
    std::thread maker([&] { first = f.d().allocate(f.d().residentBudget(), 8 * KiB, "first"); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Create, 5000);
    bool called = false;
    if (parked) {
        auto second = f.d().allocate(f.d().residentBudget(), 8 * KiB, "second");
        EXPECT_EQ(second->state(), RangeState::Refused) << "the budget held the first one's bytes";
        f.d().residentBudget().whenRoom(second->refused().ticket(), [&] { called = true; });
        EXPECT_FALSE(called);
    }
    core.releasePark(detail::Core::ParkPoint::Create);
    maker.join();
    ASSERT_TRUE(parked);
    EXPECT_EQ(first->state(), RangeState::Refused);
    EXPECT_TRUE(called) << "the first one's rollback left the call it refused waiting";
}

// No alternation with nothing returned (the pressure world's sequence range-held(R1) range(R3) cap range(R2)
// range(R2)): R3 is refused beside R1's reservation; R2, begun after, is refused by the device, and its rollback is a
// marked change under the root that may call R3 once. The device is gated from R2's refusal on, and R1 is still
// making, so R2's retries take the gate's wait: they charge nothing, roll nothing back and call no one, R3's retry
// (refused again for R1's bytes) included, nor R2 itself. R1's rollback calls R3's retry. (Before the fourth form the
// premise was the deleted witness: a rollback called only the calls refused while it was in flight.)
TEST(Budget, ARefusalBesideAHeldReservationAndADeviceRefusedOneDoNotAlternate) {
    Fixture f;  // a resident budget of 64 KiB
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Create);
    std::shared_ptr<ResidentRange> r1;
    std::thread maker([&] { r1 = f.d().allocate(f.d().residentBudget(), 32 * KiB, "R1"); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Create, 5000);
    int r3Calls = 0, r3Again = 0, r2Calls = 0;
    if (parked) {
        auto r3 = f.d().allocate(f.d().residentBudget(), 48 * KiB, "R3");
        EXPECT_EQ(r3->state(), RangeState::Refused) << "the budget held R1's bytes";
        EXPECT_TRUE(r3->refused().waits());
        f.d().residentBudget().whenRoom(r3->refused().ticket(), [&] { ++r3Calls; });
        f.t->capMemory(f.t->liveBytes());  // the device refuses what is made from here
        auto r2 = f.d().allocate(f.d().residentBudget(), 32 * KiB, "R2");  // made and refused: the device gated
        EXPECT_EQ(r2->state(), RangeState::Refused);
        EXPECT_TRUE(r2->refused().waits()) << r2->refusal();
        f.d().residentBudget().whenRoom(r2->refused().ticket(), [&] { ++r2Calls; });
        EXPECT_LE(r3Calls, 1) << "R2's rollback, one marked change, called R3 more than once";
        auto r3b = f.d().allocate(f.d().residentBudget(), 48 * KiB, "R3");  // R3's retry: R1's bytes still held
        EXPECT_EQ(r3b->state(), RangeState::Refused);
        EXPECT_TRUE(r3b->refused().waits()) << r3b->refusal();
        f.d().residentBudget().whenRoom(r3b->refused().ticket(), [&] { ++r3Again; });
        for (int i = 0; i < 2; ++i) {  // R2's retries: the gate is not available while R1 makes
            auto again = f.d().allocate(f.d().residentBudget(), 32 * KiB, "R2");
            EXPECT_EQ(again->state(), RangeState::Refused);
            EXPECT_TRUE(again->refused().waits()) << again->refusal();
            f.d().residentBudget().whenRoom(again->refused().ticket(), [&] { ++r2Calls; });
        }
        EXPECT_EQ(r3Again, 0) << "a gated retry of R2's called R3: the exchange goes on with nothing returned";
        EXPECT_EQ(r2Calls, 0) << "R2 was called with nothing returned to it";
    }
    core.releasePark(detail::Core::ParkPoint::Create);
    maker.join();
    ASSERT_TRUE(parked);
    EXPECT_EQ(r1->state(), RangeState::Refused);
    EXPECT_EQ(r3Again, 1) << "R1's rollback left the call it refused waiting";
    f.t->capMemory(~uint64_t(0));
}

// A frame of surfaces only reserves no bytes: released with its surface unused, it credits nothing, and an admission
// waiting for that surface is called all the same. A null surface in a reservation is refused by name, for good.
TEST(Budget, ASurfaceOnlyFrameReleasedUnusedCallsTheAdmissionWaitingForItsSurface) {
    Fixture f;
    const PlaneDesc y{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}};
    auto s = f.t->surface({y}, "s").surface;
    ASSERT_TRUE(s);
    auto first = f.admit(0, 0, 0, 0, {s});
    ASSERT_TRUE(first);
    Reservation r;
    r.surfaces = {s};
    const Admission second = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(second.frame);
    ASSERT_FALSE(second.refused.never()) << second.what;
    bool called = false;
    f.d().frameBudget().whenRoom(second.refused.ticket(), [&] { called = true; });
    ASSERT_FALSE(called);
    first->release();
    EXPECT_TRUE(called) << "the surface came back Free and the admission waiting for it was not called";
    const Admission retry = f.d().admit(f.d().frameBudget(), r);
    EXPECT_TRUE(retry.frame) << retry.what;
    if (retry.frame) retry.frame->release();
    Reservation null;
    null.surfaces = {nullptr};
    const Admission none = f.d().admit(f.d().frameBudget(), null);
    EXPECT_FALSE(none.frame);
    EXPECT_TRUE(none.refused.never()) << none.what;
    EXPECT_NE(none.what.find("null surface"), std::string::npos) << none.what;
}

TEST(Budget, ARoomWaiterIsCalledByTheCallThatMadeRoomAndNeverUnderTheLock) {
    const char* env = std::getenv("PLD_WAKE_SEEDS");
    const int seeds = env ? std::atoi(env) : 300;
    Builder b;
    const uint32_t a = b.scratch(256), q = b.product(true, 4 * KiB);
    b.compute({{a, W, kStageCompute}});  // 0: list 0, segment 0
    b.compute({{q, W, kStageCompute}});  // 1: list 1, segment 1: the product's final write
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    enum Kind { Admit, Record, Open, Close, End, Submit, Complete, Drop, Resize, Release, LetGo, Kinds };
    struct Step {
        Kind kind;
        uint32_t arg = 0;
    };
    {
        SCOPED_TRACE("sequence 0: the stranded wake");
        Fixture f;
        Budget& derived = f.d().derivedBudget();
        int calls = 0;
        auto qq = f.d().product(derived, {{SlotKind::Bytes, 4 * KiB, {}, "q"}}, "q");
        auto frame = f.admit();
        auto r = f.d().record(frame, g, Bindings{{{}, {qq, 0, nullptr, 0}}});
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->end();
        ASSERT_TRUE(r->list(0)->end());
        const Serial s0 = f.submit(r, 0);
        ASSERT_NE(s0, 0u);
        r->drop();  // before its final write
        ASSERT_EQ(qq->state(), ProductState::Failed);
        ASSERT_TRUE(resized(qq->resize(0, 4 * KiB)));
        ASSERT_EQ(derived.used(), 8 * KiB) << "the old generation, held by the recording in flight, and the new";
        ASSERT_TRUE(derived.whenRoom(roomTicket(f.d(), derived), [&] {
            EXPECT_FALSE(detail::deviceLockHeld(f.d())) << "a room waiter ran under the device's lock";
            ++calls;
        }));
        ASSERT_TRUE(f.t->complete(s0));
        EXPECT_EQ(calls, 1) << "the completion that freed the old generation woke its waiter, before it returned";
        EXPECT_EQ(derived.used(), 4 * KiB);
        r.reset();
        frame->release();
    }
    for (int seed = 0; seed < seeds; ++seed) {
        SCOPED_TRACE("sequence " + std::to_string(seed + 1));
        std::vector<Step> steps;
        std::mt19937 rng{uint32_t(seed)};
        for (int i = 0; i < 24; ++i) steps.push_back({Kind(rng() % Kinds), uint32_t(rng() % 4)});
        Fixture f;
        struct Waiter {
            Budget* budget;
            uint64_t usedWhenRegistered = 0;
            bool waiting = false;
            int calls = 0;
        };
        std::array<Waiter, 2> waiters{{{&f.d().derivedBudget()}, {&f.d().frameBudget()}}};
        auto qq = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4 * KiB, {}, "q"}}, "q");
        std::shared_ptr<Frame> frame;
        std::shared_ptr<Recording> r;
        PassEncoder* open[2] = {nullptr, nullptr};
        auto arm = [&] {
            for (Waiter& w : waiters)
                if (!w.waiting) {
                    // A ticket on the budget's root marks (nothing charged: no room to come back, no waiter).
                    w.waiting = true, w.usedWhenRegistered = w.budget->used();
                    if (!w.budget->whenRoom(roomTicket(f.d(), *w.budget), [&w, &f] {
                            EXPECT_FALSE(detail::deviceLockHeld(f.d())) << "a room waiter ran under the device's lock";
                            w.waiting = false, ++w.calls;
                        }))
                        w.waiting = false;
                }
        };
        auto check = [&](const char* after) {
            for (Waiter& w : waiters)
                EXPECT_FALSE(w.waiting && w.budget->used() < w.usedWhenRegistered)
                    << "budget '" << w.budget->name() << "' has room again after " << after << " (" << w.budget->used()
                    << " used, " << w.usedWhenRegistered << " when its waiter waited), and its waiter was not called";
        };
        static const char* names[] = {"admit",  "record", "open", "close",   "end",   "submit",
                                      "complete", "drop", "resize", "release", "let go"};
        for (const Step& st : steps) {
            arm();
            switch (st.kind) {
                case Admit:
                    if (!frame) frame = f.admit();
                    break;
                case Record:
                    if (frame && !r) r = f.d().record(frame, g, Bindings{{{}, {qq, 0, nullptr, 0}}});
                    break;
                case Open:
                    if (r && !open[st.arg % 2]) open[st.arg % 2] = r->list(st.arg % 2)->compute(st.arg % 2);
                    break;
                case Close:
                    if (open[st.arg % 2]) open[st.arg % 2]->end(), open[st.arg % 2] = nullptr;
                    break;
                case End:
                    if (r && !open[st.arg % 2]) r->list(st.arg % 2)->end();
                    break;
                case Submit:
                    if (r) f.submit(r, st.arg % 2);
                    break;
                case Complete: f.t->complete(0, st.arg == 0, "a fault"); break;
                case Drop:
                    if (r) r->drop();
                    break;
                case Resize: resized(qq->resize(0, 4 * KiB)); break;
                case Release:
                    if (frame) frame->release(), frame.reset();
                    break;
                case LetGo:
                    r.reset(), open[0] = open[1] = nullptr;
                    break;
                case Kinds: break;
            }
            check(names[st.kind]);
        }
        // Everything goes: each release that makes room wakes what waits.
        arm();
        for (PassEncoder*& e : open)
            if (e) e->end(), e = nullptr;
        r.reset();
        check("letting the recording go");
        arm();
        f.t->completeAll();
        check("completing everything");
        arm();
        if (frame) frame->release(), frame.reset();
        check("releasing the frame");
        arm();
        qq.reset();
        check("dropping the product");
    }
}

// The threaded arm: a waiter runs on the thread whose call made the room, before that call returns, never on another
// thread leaving the layer. This thread arms one known waiter, then makes the room (a product's last handle); two
// other threads only read the budget, leaving the layer all the while. Each waiter must have run exactly once, on this
// thread, when the call returns. The observations outlive the device.
TEST(Budget, ARoomWaiterRunsOnlyOnTheThreadWhoseCallMadeRoom) {
    const char* env = std::getenv("PLD_WAKE_ROUNDS");
    const int rounds = env ? std::atoi(env) : 2000;
    std::mutex om;
    std::vector<std::thread::id> ranOn(static_cast<size_t>(rounds));
    std::vector<int> count(static_cast<size_t>(rounds));
    int missing = 0, elsewhere = 0;
    std::atomic<bool> stop{false};
    {
        Fixture f;
        Budget& derived = f.d().derivedBudget();
        std::vector<std::thread> readers;
        for (int i = 0; i < 2; ++i)
            readers.emplace_back([&] {
                while (!stop) (void)derived.used();
            });
        const std::thread::id me = std::this_thread::get_id();
        for (int i = 0; i < rounds; ++i) {
            auto p = f.d().product(derived, {{SlotKind::Bytes, 1 * KiB, {}, "p"}}, "p");
            derived.whenRoom(roomTicket(f.d(), derived), [&, i] {
                std::lock_guard<std::mutex> l(om);
                ranOn[size_t(i)] = std::this_thread::get_id(), ++count[size_t(i)];
            });
            p.reset();  // its memory goes, and its credit wakes the waiter: here, before this returns
            std::lock_guard<std::mutex> l(om);
            if (count[size_t(i)] != 1) ++missing;
            else if (ranOn[size_t(i)] != me) ++elsewhere;
        }
        stop = true;
        for (std::thread& t : readers) t.join();
    }
    EXPECT_EQ(missing, 0) << "of " << rounds << " waiters, these had not run once when the crediting call returned";
    EXPECT_EQ(elsewhere, 0) << "of " << rounds << " waiters, these ran on a thread whose call made no room";
}

// A waiter that throws terminates the process, at the throw (gpu.h: a waiter or hook does not throw): here one woken
// by a completion that frees a resized product's old memory, with no destructor around the call.
void wakeAThrowingWaiterFromACompletion() {
    Fixture f;
    Builder b;
    const uint32_t a = b.scratch(256), q = b.product(true, 4 * KiB);
    b.compute({{a, W, kStageCompute}});
    b.compute({{q, W, kStageCompute}});
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    auto qq = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4 * KiB, {}, "q"}}, "q");
    auto r = f.d().record(f.admit(), g, Bindings{{{}, {qq, 0, nullptr, 0}}});
    PassEncoder* e = r->list(0)->compute(0);
    e->end();
    r->list(0)->end();
    const Serial s0 = f.submit(r, 0);
    r->drop();
    resized(qq->resize(0, 4 * KiB));  // the old generation, held by the segment in flight
    Budget& derived = f.d().derivedBudget();
    derived.whenRoom(roomTicket(f.d(), derived), [] { throw std::runtime_error("a waiter threw"); });
    f.t->complete(s0);
}
TEST(BudgetDeathTest, AThrowingWaiterTerminates) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(wakeAThrowingWaiterFromACompletion(), "a waiter threw");
}

// A surface whose later plane the device refuses frees each plane it made, once, and charges nothing.
TEST(Surface, APlaneRefusedFreesTheEarlierPlanesOnce) {
    Fixture f;
    const uint64_t live = f.t->liveAllocations(), made = f.t->allocationsMade(), used = f.d().surfaceBudget().used();
    f.t->refuseAllocationsAfter(1);
    const PlaneDesc y{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}};
    const PlaneDesc uv{SlotKind::Texture, 0, {Format::RG8Unorm, 8, 8, 1, 1, 1, kTexStorage | kTexColorTarget}};
    EXPECT_EQ(f.t->surface({y, uv}, "nv12").surface, nullptr);
    EXPECT_EQ(f.t->allocationsMade(), made + 1) << "the first plane was made, the second refused";
    EXPECT_EQ(f.d().surfaceBudget().used(), used);
    EXPECT_EQ(f.t->liveAllocations(), live + 1) << "the made plane was freed on the refused thread";
    ASSERT_TRUE(f.d().reclaim().allowed);  // no reclaim thread: the owner's call frees it
    EXPECT_EQ(f.t->badFrees(), 0u) << "a plane freed twice";
    EXPECT_EQ(f.t->liveAllocations(), live);
}

// A closing device calls no waiter and destroys what waiters own: a waiter owning a product's last handle, whose
// destruction credits the product's budget, with a second waiter on that budget (under another root, or the same).
TEST(Device, AClosingDeviceDestroysWhatItsWaitersOwnAndCallsNone) {
    for (bool sameRoot : {false, true}) {
        SCOPED_TRACE(sameRoot ? "one root" : "two roots");
        int calls = 0;  // outlives the device
        auto t = TraceDevice::create(DeviceClass::VulkanCore);
        Budget& home = t->device().residentBudget();
        Budget& other = sameRoot ? home : t->device().derivedBudget();
        auto p = t->device().product(other, {{SlotKind::Bytes, 256, {}, "a"}}, "p");
        // Tickets on the roots' marks: refusals of a range as large as the budget beside what is charged under it.
        auto keep = t->device().allocate(home, 256, "keep");
        ASSERT_TRUE(home.whenRoom(roomTicket(t->device(), home), [p, keep, &calls] { ++calls; }));
        p.reset(), keep.reset();  // the waiter owns their last handles
        ASSERT_TRUE(other.whenRoom(roomTicket(t->device(), other), [&calls] { ++calls; }));
        t.reset();
        EXPECT_EQ(calls, 0);
    }
}

// A device closed with a submission not yet delivered, or with a recording still alive, ends the process by name (the
// close's contract, gpu.h, Device), in every build.
void closeWithASubmissionUndelivered() {
    auto t = TraceDevice::create(DeviceClass::VulkanCore);
    Device& d = t->device();
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = d.admit(d.frameBudget(), d.need(g)).frame;
    {
        auto r = d.record(frame, g);
        Fixture::recordAll(*r, g);
        const SegmentRef ref{r, 0};
        d.submit({&ref, 1});
    }
    frame.reset();
    t.reset();
}
void closeWithARecordingAlive() {
    auto t = TraceDevice::create(DeviceClass::VulkanCore);
    Device& d = t->device();
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = d.record(d.admit(d.frameBudget(), d.need(g)).frame, g);
    t.reset();
}
// The delivery watchdog (gpu.h, "Nothing blocks without bound"; the plan's residue 48): a submission made and not
// delivered, with no delivery progress for the bound, ends the process by name, judged on the watchdog's thread. The
// scripted stall: the pump held in the middle of a delivery (its park point) after the device has ended the
// submission, on the thread that completed it, asleep; a submission the device never ends; and a hook that spins in
// its delivery, alone or pinned with three more spinning threads to one CPU (Linux), where its threads wait to run
// about three quarters of the interval. Each line names its case, what the process did over the stall (from its CPU
// time and its threads' run-queue wait) and delivery's rate.
enum class Stall { Parked, NeverEnded, Spinning, SpinningPinned };
[[noreturn]] void spin() {
    for (volatile uint64_t i = 0;; i = i + 1) {
    }
}
void stallDelivery(Stall how) {
    auto t = TraceDevice::create(DeviceClass::VulkanCore);
    t->watchDelivery(std::chrono::milliseconds(1000));
    Device& d = t->device();
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = d.admit(d.frameBudget(), d.need(g)).frame;
    auto r = d.record(frame, g);
    if (how == Stall::Spinning) r->onSegment([](SegmentEvent&) { spin(); });
#if defined(__linux__)
    if (how == Stall::SpinningPinned)
        r->onSegment([](SegmentEvent&) {
            // This thread and three more on the first CPU this process may use.
            cpu_set_t allowed, one;
            CPU_ZERO(&allowed);
            CPU_ZERO(&one);
            if (sched_getaffinity(0, sizeof allowed, &allowed) != 0) std::abort();
            int cpu = 0;
            while (!CPU_ISSET(cpu, &allowed)) ++cpu;
            CPU_SET(cpu, &one);
            if (sched_setaffinity(0, sizeof one, &one) != 0) std::abort();
            for (int i = 0; i < 3; ++i) std::thread(spin).detach();  // they inherit the affinity
            spin();
        });
#endif
    Fixture::recordAll(*r, g);
    const SegmentRef ref{r, 0};
    d.submit({&ref, 1});
    if (how == Stall::Parked) detail::coreOf(d).armPark(detail::Core::ParkPoint::Delivery);
    if (how != Stall::NeverEnded)
        std::thread([&t] { t->complete(); }).detach();  // the device ends it; its delivery is held, parked or spinning
    std::this_thread::sleep_for(std::chrono::seconds(30));  // the watchdog ends the process long before
    std::fprintf(stderr, "the watchdog did not fire\n");
}
// What a sleeping stall reads as: blocked where the system reports its run-queue wait (Linux, macOS), little CPU
// where it does not. Decided here, in the test's own process, and judged in the death test's re-executed child: a
// fresh parent and its child must judge the same sleeping stall the same way (on palladion-cpu they did not while
// availability asked for a non-zero delay, which a young process truly reads as zero).
std::string asleep() { return detail::runWaitSource() ? "blocked" : "little CPU"; }
/// The line that ends it. A machine without a free core lets its threads wait to run for longer than they work: then it is named starved,
/// at four times the bound.
std::string stallLine(const char* is, int ended) {
    const auto line = [&](const char* after, const char* bound, const std::string& kind) {
        return std::string("\\[gpu\\]\\[trace\\] watchdog: submission 1 is ") + is + ", with no delivery progress for " + after +
               "\\.[0-9] s \\(delivered through 0, made through 1, the device ended through " + std::to_string(ended) +
               "; 0 delivered in the last minute, 0 since; bound " + bound + "; the process used [0-9.]+ s of CPU over the "
               "stall and (its threads waited [0-9.]+ s to run|no run-queue wait known): " + kind + "\\): aborting";
    };
    return "(" + line("1", "1 s", asleep()) + "|" + line("4", "4 s, given to a starved process", "starved") + ")";
}
TEST(DeviceDeathTest, AStalledDeliveryEndsTheProcessByNameWithinTheBound) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const auto t0 = std::chrono::steady_clock::now();
    EXPECT_DEATH(stallDelivery(Stall::Parked), stallLine("finished on the device and not delivered", 1));
    EXPECT_DEATH(stallDelivery(Stall::NeverEnded), stallLine("outstanding on the device", 0));
    EXPECT_LT(std::chrono::steady_clock::now() - t0, std::chrono::seconds(20)) << "not within the bound";
}

// The spinning forms spin a CPU for seconds: they run only where asked (PALLADION_GPU_SCHED_TESTS=1), on a host whose
// load allows it, never on one driving a display.
bool schedTestsAsked() {
    const char* v = std::getenv("PALLADION_GPU_SCHED_TESTS");
    return v && std::strcmp(v, "1") == 0;
}
TEST(DeviceDeathTest, AHookSpinningInItsDeliveryIsNamedWorkingAndEndsAtTheBound) {
    if (!schedTestsAsked()) GTEST_SKIP() << "spins a CPU: PALLADION_GPU_SCHED_TESTS=1 asks for it";
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(stallDelivery(Stall::Spinning),
                 "submission 1 is finished on the device and not delivered, with no delivery progress for 1\\.[0-9] s "
                 ".*bound 1 s; the process used [0-9.]+ s of CPU over the stall and .*: working\\): aborting");
}
TEST(DeviceDeathTest, AStallWhoseThreadsWaitToRunIsNamedStarvedAndGivenFourTimesTheBound) {
    if (std::getenv("PALLADION_GPU_STARVED_CHILD")) stallDelivery(Stall::SpinningPinned);  // the child below
    if (!schedTestsAsked()) GTEST_SKIP() << "spins a CPU: PALLADION_GPU_SCHED_TESTS=1 asks for it";
#if !defined(__linux__)
    GTEST_SKIP() << "no CPU affinity on this system: the starved arm is shown under a real load (the report)";
#else
    // How it runs: on the trace device, four spinning threads pinned to one CPU, judged on the kernel's own figures
    // (not a loaded host, not made-up figures). It runs as a child of this test whose line is kept and printed.
    char self[4096] = {};
    const ssize_t len = readlink("/proc/self/exe", self, sizeof self - 1);  // this binary (popen's shell is another)
    ASSERT_GT(len, 0);
    const std::string command = "PALLADION_GPU_STARVED_CHILD=1 '" + std::string(self, size_t(len)) +
                                "' --gtest_filter=DeviceDeathTest.AStallWhoseThreadsWaitToRunIsNamedStarvedAndGivenFour"
                                "TimesTheBound 2>&1";
    const auto t0 = std::chrono::steady_clock::now();
    FILE* child = popen(command.c_str(), "r");
    ASSERT_TRUE(child);
    std::string out;
    char buf[512];
    while (std::fgets(buf, sizeof buf, child)) out += buf;
    const int status = pclose(child);
    const auto took = std::chrono::steady_clock::now() - t0;
    const size_t at = out.find("[gpu][trace] watchdog:");
    ASSERT_NE(at, std::string::npos) << out;
    const std::string line = out.substr(at, out.find('\n', at) - at);
    std::printf("[gpu] the starved arm (four spinning threads pinned to one CPU, the kernel's figures), %.1f s: %s\n",
                std::chrono::duration<double>(took).count(), line.c_str());
    EXPECT_NE(status, 0) << "the child was not ended";
    EXPECT_TRUE(std::regex_search(line, std::regex("with no delivery progress for 4\\.[0-9] s .*bound 4 s, given to a "
                                                   "starved process; the process used [0-9.]+ s of CPU over the stall "
                                                   "and its threads waited [0-9.]+ s to run: starved\\): aborting")))
        << line;
    EXPECT_GE(took, std::chrono::seconds(4)) << "not given four times the bound";
#endif
}

#if PALLADION_GPU_PIPELINE_GUARD
// The pipeline guard (gpu.h, Pipeline; the sanitize and thread-sanitize presets): a pipeline destroyed while a
// recording that used it is not done, or while a list that used it is still being recorded, ends the process by name.
// (a) with a submission of it undelivered (the shape the outstanding-work case had before its fix); (b) while another
// thread has a list that used it open.
struct GuardedUse {
    std::unique_ptr<TraceDevice> t = TraceDevice::create(DeviceClass::VulkanCore);
    std::shared_ptr<Frame> frame;
    std::shared_ptr<Recording> r;
    std::shared_ptr<Pipeline> p;
    explicit GuardedUse(const char* label) {
        Device& d = t->device();
        Builder b;
        b.compute({{b.scratch(), W, kStageCompute}});
        const PassGraph g = b.build();
        frame = d.admit(d.frameBudget(), d.need(g)).frame;
        r = d.record(frame, g);
        p = d.computePipeline({trace::module("k"), "main", label});
    }
    void dispatch() {
        PassEncoder* e = r->list(0)->compute(0);
        e->dispatch(p.get(), nullptr, 0, 1);
        e->end();
    }
};
void destroyedInFlight() {
    GuardedUse u("in flight");
    u.dispatch();
    u.r->list(0)->end();
    const SegmentRef ref{u.r, 0};
    u.t->device().submit({&ref, 1});
    u.p.reset();  // the trace device has not completed it
}
void destroyedWhileRecorded() {
    GuardedUse u("open list");
    std::thread([&u] { u.dispatch(); }).join();  // that thread's list stays open: not ended
    u.p.reset();
}
TEST(DeviceDeathTest, APipelineDestroyedWhileAUseIsOutstandingEndsTheProcessByName) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(destroyedInFlight(), "pipeline 'in flight' destroyed with 1 list\\(s\\) that used it outstanding");
    EXPECT_DEATH(destroyedWhileRecorded(), "pipeline 'open list' destroyed with 1 list\\(s\\) that used it outstanding");
}
// What the rule allows stays quiet: destroyed once the recording is done (delivered), and after a dropped recording
// whose ended list was never submitted.
TEST(Pipelines, DestroyedOnceItsRecordingsAreDoneIsQuiet) {
    {
        GuardedUse u("delivered");
        u.dispatch();
        u.r->list(0)->end();
        const SegmentRef ref{u.r, 0};
        const Serial s = u.t->device().submit({&ref, 1});
        u.t->completeAll();
        u.t->device().wait(s);
        u.p.reset();
    }
    {
        GuardedUse u("dropped");
        u.dispatch();
        u.r->list(0)->end();
        u.r->drop();
        u.p.reset();
    }
}
// A caller that keeps the rule exactly never meets the guard: the count falls (releaseHeld) before onDone is called and
// before the serial is delivered, so a pipeline destroyed inside onDone, or on another thread the moment wait returns,
// is quiet. Many times, for the thread-sanitize preset.
TEST(Pipelines, DestroyedInsideOnDoneOrTheMomentWaitReturnsIsQuiet) {
    for (int i = 0; i < 200; ++i) {
        {
            GuardedUse u("inside onDone");
            u.dispatch();
            u.r->list(0)->end();
            auto held = std::make_shared<std::shared_ptr<Pipeline>>(std::move(u.p));
            u.r->onDone([held](const Completion&) { held->reset(); });
            const SegmentRef ref{u.r, 0};
            const Serial s = u.t->device().submit({&ref, 1});
            u.t->completeAll();
            u.t->device().wait(s);
            EXPECT_FALSE(*held);
        }
        {
            GuardedUse u("after wait");
            u.dispatch();
            u.r->list(0)->end();
            const SegmentRef ref{u.r, 0};
            const Serial s = u.t->device().submit({&ref, 1});
            std::thread waiter([&u, s] {
                u.t->device().wait(s);
                u.p.reset();
            });
            u.t->completeAll();
            waiter.join();
        }
    }
}
#endif

// Pipelines are made under no layer lock (gpu.h, Pipeline): a creation held in the driver (the park point just before
// the backend's create call) leaves the device's lock free, and neither a frame recorded and submitted beside it nor a
// creation from another module, which reaches the backend's create call while the first is held, waits for it. On a
// timeout the park is released and every thread joined before the case fails, so a lock that creeps in ends as this
// case's failure, not a hung run.
TEST(Pipelines, ACreationHeldInTheDriverBlocksNeitherRecordingNorAnotherCreation) {
    Fixture f;
    Device& d = f.d();
    detail::coreOf(d).armPark(detail::Core::ParkPoint::PipelineCreate);
    std::shared_ptr<Pipeline> first;
    std::thread creator([&] { first = d.computePipeline({trace::module("first"), "main", "first"}); });
    // Each job on a thread of its own, given 5 s: whether it finished in time.
    std::vector<std::thread> beside;
    auto inTime = [&](std::function<void()> job) {
        auto done = std::make_shared<std::atomic<bool>>(false);
        beside.emplace_back([job, done] { job(), *done = true; });
        for (int i = 0; i < 500 && !*done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return done->load();
    };
    const bool held = detail::coreOf(d).waitParked(detail::Core::ParkPoint::PipelineCreate, 5000);
    bool frameInTime = false, otherInTime = false, lockFree = false;
    uint64_t builtBeside = 0;
    std::shared_ptr<Pipeline> second;
    if (held) {
        lockFree = !detail::deviceLockHeld(d);
        // A frame: recorded, submitted and delivered while the creation is held.
        Builder b;
        const uint32_t sl = b.scratch();
        b.fill(sl);
        const PassGraph g = b.build();
        auto frame = f.admit();
        frameInTime = inTime([&d, &f, g, frame] {
            auto r = d.record(frame, g);
            if (!Fixture::recordAll(*r, g)) return;
            const SegmentRef ref{r, 0};
            const Serial sr = d.submit({&ref, 1});
            f.t->completeAll();
            d.wait(sr);
        });
        // A creation of another module beside it (the park holds only the first arrival): it reaches the backend.
        const uint64_t before = detail::backendOf(d).cacheStats().missBuilds;
        otherInTime = inTime([&d, &second] { second = d.computePipeline({trace::module("second"), "main", "second"}); });
        builtBeside = detail::backendOf(d).cacheStats().missBuilds - before;
    }
    detail::coreOf(d).releasePark(detail::Core::ParkPoint::PipelineCreate);
    for (std::thread& t : beside) t.join();
    creator.join();
    ASSERT_TRUE(held) << "the first creation never reached the driver";
    EXPECT_TRUE(lockFree) << "a creation held in the driver holds the device's lock";
    EXPECT_TRUE(frameInTime) << "a frame waited for a creation held in the driver";
    EXPECT_TRUE(otherInTime) << "a second creation waited for one held in the driver";
    EXPECT_EQ(builtBeside, 1u) << "the second creation did not reach the backend while the first was held";
    EXPECT_TRUE(first);
    EXPECT_TRUE(second);
}

// A backend whose submit returned without taking the submission (DropSubmission): nothing would ever complete it.
void submitWhatTheBackendDrops() {
    auto t = TraceDevice::create(DeviceClass::VulkanCore);
    Device& d = t->device();
    ASSERT_TRUE(detail::backendOf(d).armNext(detail::BackendImpl::Hook::DropSubmission));
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = d.admit(d.frameBudget(), d.need(g)).frame;
    auto r = d.record(frame, g);
    Fixture::recordAll(*r, g);
    const SegmentRef ref{r, 0};
    d.submit({&ref, 1});
}

// The core checks, as each submit returns, that the backend took the serial: a miss ends the process naming the serial
// and the backend, at once, not at the watchdog's bound.
TEST(DeviceDeathTest, ASubmissionTheBackendDidNotTakeEndsTheProcessByName) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(submitWhatTheBackendDrops(),
                 "the vulkan backend \\(trace vulkan\\) returned from submit without taking serial 1 \\(it took 0\\)");
}

TEST(DeviceDeathTest, AClosingDeviceWithWorkLeftEndsTheProcessByName) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(closeWithASubmissionUndelivered(), "closed with 1 submissions not yet delivered");
    EXPECT_DEATH(closeWithARecordingAlive(), "closed with 1 recordings still alive");
}

// One submission on `d`, waited for, whose onComplete callback is `then`: registered before the device can deliver it, so
// that it runs on the delivering thread. Every handle but the submission's own is gone on return.
void deliverThen(Device& d, std::function<void()> then) {
    std::atomic<bool> registered{false};
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = d.admit(d.frameBudget(), d.need(g)).frame;
    auto r = d.record(frame, g);
    r->onSegment([&](SegmentEvent&) {
        while (!registered) std::this_thread::yield();
    });
    Fixture::recordAll(*r, g);
    const SegmentRef ref{r, 0};
    const Serial s = d.submit({&ref, 1});
    d.onComplete(s, [then = std::move(then)](const Completion&) { then(); });
    registered = true;
    d.wait(s);
}

// wait returns once a submission is delivered, and only then does the delivering thread run its onComplete callbacks and
// let go of the submission, which may hold a recording's last handle. A close waits for that.
TEST(Submit, ACloseWaitsForTheLastDeliveryToLetGo) {
    auto d = TraceDevice::running(DeviceClass::VulkanCore);
    std::atomic<bool> over{false};
    deliverThen(*d, [&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        over = true;
    });
    d.reset();
    EXPECT_TRUE(over);
}

// It waits on a thread that is delivering for another device too: only a device's own delivery is never waited for there.
TEST(Submit, ACloseInAnotherDevicesCallbackWaitsForTheLastDelivery) {
    auto a = TraceDevice::running(DeviceClass::VulkanCore), b = TraceDevice::running(DeviceClass::VulkanCore);
    std::atomic<bool> closing{false}, over{false}, waited{false};
    deliverThen(*b, [&] {
        while (!closing) std::this_thread::yield();  // under way when the close begins
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        over = true;
    });
    deliverThen(*a, [&] {
        closing = true;
        b.reset();
        waited = over.load();
    });
    a.reset();
    EXPECT_TRUE(waited);
}

// A submission's outcome is the worst of its segments' after their hooks, Failed over Invalidated: here one segment
// Invalidated (it reads a product whose producer failed) and one rejected in its hook, in either order.
TEST(Submit, ASubmissionIsFailedWhenAnySegmentFailsAndAnotherIsInvalidated) {
    for (bool rejectedFirst : {false, true}) {
        SCOPED_TRACE(rejectedFirst ? "the rejected segment first" : "the invalidated segment first");
        Fixture f;
        auto frame = f.admit(16 * KiB);
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "p"}}, "p");
        Builder producer;
        producer.compute({{producer.product(true, 256), W, kStageCompute}});
        auto rp = f.record(frame, producer.build(), Bindings{{{p, 0, nullptr, 0}}});
        Builder reader;
        const uint32_t x = reader.product(false, 256);
        reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
        auto ri = f.record(frame, reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
        Builder plain;
        plain.compute({{plain.scratch(), W, kStageCompute}});
        auto rr = f.record(frame, plain.build());
        rr->onSegment([](SegmentEvent& e) { e.reject("not wanted"); });
        const Serial s1 = f.submit(rp, 0);
        ASSERT_NE(s1, 0u);
        const std::array<SegmentRef, 2> both = rejectedFirst ? std::array<SegmentRef, 2>{{{rr, 0}, {ri, 0}}}
                                                             : std::array<SegmentRef, 2>{{{ri, 0}, {rr, 0}}};
        const Serial s2 = f.d().submit(both);
        ASSERT_NE(s2, 0u);
        Outcome seen = Outcome::Completed;
        f.d().onComplete(s2, [&](const Completion& c) { seen = c.outcome; });
        ASSERT_TRUE(f.t->complete(s1, true, "a fault"));
        ASSERT_TRUE(f.t->complete(s2));
        EXPECT_EQ(seen, Outcome::Failed);
        Outcome thrown = Outcome::Completed;
        try {
            f.d().wait(s2);
        } catch (const SubmissionFailed& e) {
            thrown = e.outcome;
        }
        EXPECT_EQ(thrown, Outcome::Failed);
    }
}

// Segment 0 and then segment 1 of a one-segment recording in one batch: the second is refused before it is read.
TEST(Submit, ASegmentPastTheRecordingsLastIsRefusedBeforeItIsRead) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build());
    const std::array<SegmentRef, 2> refs{{{r, 0}, {r, 1}}};
    EXPECT_EQ(f.d().submit(refs), 0u);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("segment 1 is past the recording's 1"), std::string::npos) << r->refusal();
}

// A clean segment its owner rejects in its hook fails its submission's completion, as onComplete and wait report it.
TEST(Submit, ASegmentRejectedInItsHookFailsItsSubmission) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build());
    r->onSegment([](SegmentEvent& e) { e.reject("not wanted"); });
    const Serial s = f.submit(r, 0);
    ASSERT_NE(s, 0u);
    Outcome seen = Outcome::Completed;
    f.d().onComplete(s, [&](const Completion& c) { seen = c.outcome; });
    ASSERT_TRUE(f.t->complete(s));
    EXPECT_EQ(seen, Outcome::Failed);
    EXPECT_THROW(f.d().wait(s), SubmissionFailed);
}

// A closing device calls no waiter: a staged upload committed and not flushed, its handles dropped, keeps its range
// until the device closes, and the range's credit then wakes no one.
// A staged copy is its range's one writer while it records outside the lock (whole-layer read C1): a second commit of
// the same range, and publish(), are refused meanwhile, so nothing sets an Uploading range over a Published one; a range
// retired meanwhile gets no copy, and the copy's staging and charge go back at once.
TEST(Uploads, AStagedCopyIsTheRangesOneWriterWhileItRecords) {
    enum Other { SecondCommit, Publish, Retire };
    for (Other other : {SecondCommit, Publish, Retire}) {
        SCOPED_TRACE(int(other));
        Fixture f;
        auto range = f.d().allocate(f.d().residentBudget(), 4 * KiB, "r");
        ASSERT_EQ(range->state(), RangeState::Allocated);
        auto s1 = f.d().stage(range);
        auto s2 = f.d().stage(range);
        ASSERT_FALSE(s1->bytes().empty());
        ASSERT_FALSE(s2->bytes().empty());
        const uint64_t charged = f.d().residentBudget().used();  // the range and two copies' staging
        auto& core = detail::coreOf(f.d());
        core.armPark(detail::Core::ParkPoint::Commit);
        bool first = false;
        std::thread committer([&] { first = s1->commit(); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Commit, 5000);
        bool won = false;
        if (parked) {
            if (other == SecondCommit) {
                won = s2->commit();
                f.d().flushUploads();
                f.t->completeAll();
            } else if (other == Publish) {
                won = range->publish();
            } else {
                range->retire();
            }
        }
        core.releasePark(detail::Core::ParkPoint::Commit);
        committer.join();
        ASSERT_TRUE(parked);
        f.d().flushUploads();
        f.t->completeAll();
        if (other == Retire) {
            EXPECT_FALSE(first) << "a retired range got its copy";
            EXPECT_EQ(range->state(), RangeState::Retired);
            EXPECT_EQ(f.d().residentBudget().used(), charged - 4 * KiB) << "the given-up copy's charge stayed";
        } else {
            EXPECT_FALSE(won) << "a second writer won while the copy recorded";
            EXPECT_TRUE(first);
            EXPECT_EQ(range->state(), RangeState::Published);
        }
    }
}

TEST(Device, AClosingDeviceCallsNoWaiter) {
    bool called = false;
    {
        Fixture f;
        auto range = f.d().allocate(f.d().residentBudget(), 256, "r");
        auto staged = f.d().stage(range);
        ASSERT_TRUE(staged && staged->commit());
        staged.reset(), range.reset();  // the queued upload holds the range now
        f.d().residentBudget().whenRoom(roomTicket(f.d(), f.d().residentBudget()), [&] {
            called = true;
            Builder b;
            b.compute({{b.scratch(), W, kStageCompute}});
            f.d().record(f.admit(), b.build());  // what a waiter does: retry, here on a device that is going
        });
    }
    EXPECT_FALSE(called);
}

// Another device's budget, frame or recording is refused: their state is under that device's lock.
TEST(Device, AnotherDevicesBudgetFrameOrRecordingIsRefused) {
    Fixture f, other;
    Reservation res;
    res.scratch = 1 * KiB;
    Admission a = f.d().admit(other.d().frameBudget(), res);
    EXPECT_FALSE(a.frame);
    EXPECT_TRUE(a.refused.never());
    EXPECT_NE(a.what.find("another device's"), std::string::npos) << a.what;
    auto range = f.d().allocate(other.d().residentBudget(), 256, "r");
    EXPECT_EQ(range->state(), RangeState::Refused);
    EXPECT_NE(range->refusal().find("another device's"), std::string::npos) << range->refusal();
    auto p = f.d().product(other.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    EXPECT_EQ(p->state(), ProductState::Refused);
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = f.d().record(other.admit(), g);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("the frame is another device's"), std::string::npos) << r->refusal();
    auto theirs = other.record(other.admit(), g);
    EXPECT_EQ(f.submit(theirs, 0), 0u) << "a recording of another device";
    EXPECT_EQ(theirs->state(), RecordingState::Recording) << "and nothing of it changed";
    EXPECT_NE(other.submit(theirs, 0), 0u);
}


// The remaining entry points that take another device's object refuse it by name, before reading any of its state
// (under that device's lock): a surface in an admission's reservation, a range staged or pinned, and a frame given
// with a graph that is invalid as well (the frame is let go, not held by the refused recording).
TEST(Device, AnotherDevicesSurfaceRangeOrFrameIsRefusedAtEveryEntryPoint) {
    Fixture f, other;
    Reservation res;
    res.scratch = 1 * KiB;
    res.surfaces = other.t->surfaces(Format::R8Unorm, 16, 16, 1);
    Admission a = f.d().admit(f.d().frameBudget(), res);
    EXPECT_FALSE(a.frame);
    EXPECT_TRUE(a.refused.never()) << "a wait for another device's surface could never end";
    EXPECT_NE(a.what.find("is another device's"), std::string::npos) << a.what;
    EXPECT_EQ(res.surfaces[0]->state(), SurfaceState::Free) << "and it is not held";

    auto theirs = other.d().allocate(other.d().residentBudget(), 256, "theirs");
    ASSERT_EQ(theirs->state(), RangeState::Allocated);
    const uint64_t used = f.d().residentBudget().used(), live = f.t->liveAllocations();
    auto staged = f.d().stage(theirs);
    EXPECT_FALSE(staged && staged->commit()) << "another device's range was staged";
    EXPECT_EQ(f.d().residentBudget().used(), used);
    EXPECT_EQ(f.t->liveAllocations(), live);
    EXPECT_EQ(theirs->state(), RangeState::Allocated);

    auto published = other.d().allocate(other.d().residentBudget(), 256, "published");
    ASSERT_TRUE(published->publish());
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build(), {}, false);
    const Pin pin = r->pin(published);
    EXPECT_EQ(pin.address, 0u);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("'published' cannot be pinned: it is another device's"), std::string::npos)
        << r->refusal();

    Builder bad;
    bad.compute({{bad.scratch(), R, kStageCompute}});  // read before any write: invalid
    std::weak_ptr<Frame> frame;
    {
        auto theirFrame = other.admit();
        frame = theirFrame;
        auto r2 = f.d().record(theirFrame, bad.build());
        EXPECT_EQ(r2->state(), RecordingState::Refused);
        EXPECT_NE(r2->refusal().find("the frame is another device's"), std::string::npos) << r2->refusal();
        theirFrame.reset();
        EXPECT_TRUE(frame.expired()) << "the refused recording holds another device's frame";
    }
}

// An owner's objects are made with no lock of the layer's held (the threading model: reserve under the device's lock,
// create outside it, publish under it): a resident range and texture, a product and its resize, a surface. A refusal
// by the device gives the reservation back.
TEST(Device, AnOwnersObjectsAreMadeWithNoLayerLockHeld) {
    Fixture f;
    TextureDesc td;
    td.format = Format::R8Unorm, td.width = td.height = 16, td.usage = kTexSampled;
    auto range = f.d().allocate(f.d().residentBudget(), 256, "r");
    auto tex = f.d().allocateTexture(f.d().residentBudget(), td, "t");
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    ASSERT_EQ(p->state(), ProductState::Empty);
    ASSERT_TRUE(resized(p->resize(0, 512)));
    auto sf = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
    ASSERT_EQ(range->state(), RangeState::Allocated);
    ASSERT_EQ(tex->state(), RangeState::Allocated);
    ASSERT_TRUE(sf[0]);
    for (detail::MemKind k : {detail::MemKind::Resident, detail::MemKind::Product, detail::MemKind::Surface})
        EXPECT_EQ(f.t->allocationsUnderLock(k), 0u) << "memory of kind " << int(k) << " made under a layer lock";
    const uint64_t resident = f.d().residentBudget().used(), derived = f.d().derivedBudget().used();
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(f.d().residentBudget(), 256, "refused")->state(), RangeState::Refused);
    EXPECT_EQ(f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4096, {}, "b"}}, "q")->state(), ProductState::Refused);
    EXPECT_FALSE(resized(p->resize(0, 1024)));
    EXPECT_EQ(f.t->surfaces(Format::R8Unorm, 16, 16, 1)[0], nullptr);
    EXPECT_EQ(f.d().residentBudget().used(), resident) << "a refused range kept its reservation";
    EXPECT_EQ(f.d().derivedBudget().used(), derived) << "a refused product or resize kept its reservation";
    f.t->refuseAllocationsAfter(~uint64_t(0));
}

// A resident texture's table entry is made outside the device's lock (allocateTexture), so owners allocating at once on
// several threads each get an entry of their own: no two live textures share a table index.
TEST(Device, ResidentTexturesAllocatedAtOnceOnSeveralThreadsHaveDistinctTableIndices) {
    DeviceOptions o;
    o.budgets.resident = 256 * 1024 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    TextureDesc td;
    td.format = Format::R8Unorm, td.width = td.height = 1, td.usage = kTexSampled;
    constexpr int kThreads = 8, kEach = 4000;
    std::vector<std::vector<std::shared_ptr<ResidentRange>>> made(kThreads);
    std::atomic<int> ready{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i)
        threads.emplace_back([&, i] {
            ++ready;
            while (ready.load() < kThreads) {
            }
            for (int j = 0; j < kEach; ++j) made[i].push_back(f.d().allocateTexture(f.d().residentBudget(), td, "t"));
        });
    for (auto& t : threads) t.join();
    std::set<TableIndex> seen;
    uint64_t live = 0;
    for (auto& v : made)
        for (auto& r : v) {
            ASSERT_EQ(r->state(), RangeState::Allocated) << r->refusal();
            ASSERT_TRUE(r->publish());  // its index is answered once published
            ASSERT_NE(r->index(), kNoTableIndex);
            seen.insert(r->index()), ++live;
        }
    EXPECT_EQ(seen.size(), live) << "two live resident textures share a table index";
}

// A resident texture the backend can give no table entry (a full table) is refused: its reservation and its memory go
// back, and the refusal names the table. A table entry is the only name long-lived data may hold (gpu.h).
TEST(Device, AResidentTextureWithNoTableEntryLeftIsRefusedAndGivesItsMemoryBack) {
    Fixture f;
    TextureDesc td;
    td.format = Format::R8Unorm, td.width = td.height = 16, td.usage = kTexSampled;
    f.t->capTableEntries(1);
    auto first = f.d().allocateTexture(f.d().residentBudget(), td, "first");
    ASSERT_EQ(first->state(), RangeState::Allocated) << first->refusal();
    const uint64_t used = f.d().residentBudget().used(), live = f.t->liveAllocations();
    auto second = f.d().allocateTexture(f.d().residentBudget(), td, "second");
    EXPECT_EQ(second->state(), RangeState::Refused) << "a resident texture with no table entry was handed out";
    EXPECT_NE(second->refusal().find("table"), std::string::npos) << second->refusal();
    EXPECT_EQ(f.d().residentBudget().used(), used) << "a refused texture kept its reservation";
    f.d().reclaim();
    EXPECT_EQ(f.t->liveAllocations(), live) << "a refused texture kept its memory";
    EXPECT_EQ(f.t->tableEntriesLive(), 1u);
    first.reset();
    f.d().reclaim();
    EXPECT_EQ(f.t->tableEntriesLive(), 0u) << "a texture's table entry outlived it";
    auto third = f.d().allocateTexture(f.d().residentBudget(), td, "third");
    EXPECT_EQ(third->state(), RangeState::Allocated) << third->refusal();
    f.t->capTableEntries(~uint64_t(0));
}

// The guard mode is a promise to report a kernel that leaves its memory: a device that cannot does not open with it,
// rather than run unguarded without a word.
TEST(Device, OneThatCannotGuardDoesNotOpenWithTheGuardAskedFor) {
    DeviceOptions o;
    o.guard = true;
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
        EXPECT_EQ(TraceDevice::create(c, o), nullptr) << "opened, with no guard";
}

TEST(Device, TheGuardIsRefusedOfALayerThatWouldIgnoreItByTheVersionFoundAndTheOneNeeded) {
    using detail::guardLayerRefusal, detail::layerVersion;
    EXPECT_EQ(guardLayerRefusal(detail::kGuardLayer, true, true), "");
    EXPECT_EQ(guardLayerRefusal(layerVersion(1, 5, 0), true, true), "");
    const std::string old = guardLayerRefusal(layerVersion(1, 3, 280), true, true);
    EXPECT_NE(old.find("1.3.280"), std::string::npos) << old;
    EXPECT_NE(old.find("1.4.363"), std::string::npos) << old;
    EXPECT_NE(guardLayerRefusal(detail::kGuardLayer, false, true).find("VK_EXT_layer_settings"), std::string::npos);
    EXPECT_NE(guardLayerRefusal(detail::kGuardLayer, true, false).find("VK_EXT_debug_utils"), std::string::npos);
}

TEST(Device, TheGuardRaisesTheLimitOnOpenFilesNoFurtherThanItNeedsAndIsRefusedPastTheHardOne) {
    using detail::guardFileLimit;
    const uint64_t one = detail::guardFiles(40, 1), two = detail::guardFiles(40, 2);
    EXPECT_GE(one, 40u + 512);
    EXPECT_EQ(two, one + 512) << "a device beside it whose fences are still to come";
    EXPECT_EQ(guardFileLimit(one, 1u << 20, 1u << 20).soft, 1u << 20) << "never lowered";
    EXPECT_EQ(guardFileLimit(two, 1024, 1u << 20).soft, two);
    EXPECT_EQ(guardFileLimit(two, 1024, two).refusal, "");
    const auto past = guardFileLimit(two, 512, two - 1);
    EXPECT_EQ(past.soft, 512u);
    EXPECT_NE(past.refusal.find(std::to_string(two)), std::string::npos) << past.refusal;
    EXPECT_NE(past.refusal.find(std::to_string(two - 1)), std::string::npos) << past.refusal;
}

// What an owner lets go of is never freed on the thread that lets it go, at an idle point or not (gpu.h, "Release"): it
// is queued, and the reclaim step frees it with no lock of the layer's held (a freeing driver call is made outside the
// device's lock). On a device with no reclaim thread nothing frees it but Device::reclaim: a product's memory, a
// range's, a texture's, a surface's planes.
TEST(Device, AnOwnersDropAtAnIdlePointFreesNothingOnItsThread) {
    Fixture f;  // no reclaim thread
    const uint64_t before = f.t->liveAllocations();
    detail::resetInstruments();
    {
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
        auto r = f.d().allocate(f.d().residentBudget(), 256, "r");
        TextureDesc td;
        td.format = Format::R8Unorm, td.width = td.height = 16, td.usage = kTexSampled;
        auto t = f.d().allocateTexture(f.d().residentBudget(), td, "t");
        auto s = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
        ASSERT_TRUE(s[0]);
    }
    const uint64_t made = f.t->liveAllocations() - before;
    ASSERT_GE(made, 4u) << "nothing was freed on the dropping thread, so all of it is still there";
    detail::Instruments in = detail::instruments();
    uint64_t frees = 0;
    for (uint64_t v : in.backendFrees) frees += v;
    EXPECT_EQ(frees, 0u) << "an idle owner's drop made a backend free on the dropping thread";
    EXPECT_EQ(f.d().outstanding().pendingFrees, made - 2) << "the dropped objects are not queued for the step";
    EXPECT_EQ(f.d().outstanding().spareRanges, 2u) << "what a range and a product let go at an idle point was not kept";
    // The owner's call frees them: counted by kind, and as frees made off a reclaim thread.
    ASSERT_TRUE(f.d().reclaim().allowed);
    in = detail::instruments();
    EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Product)], 1u);
    EXPECT_GE(in.backendFrees[size_t(detail::MemKind::Resident)], 2u) << "the range's memory and the texture's";
    EXPECT_GE(in.backendFrees[size_t(detail::MemKind::Surface)], 1u);
    frees = 0;
    for (uint64_t v : in.backendFrees) frees += v;
    EXPECT_EQ(frees, made);
    EXPECT_EQ(in.backendFreesOffReclaimThread, frees);
    EXPECT_EQ(f.t->liveAllocations(), before);
    EXPECT_EQ(f.d().outstanding().pendingFrees, 0u);
    // A refused product or surface gives back what it had made (its first component's memory, its first plane's), to
    // the same queue: nothing freed on the refused thread.
    const uint64_t queuedFrees = frees;
    f.t->refuseAllocationsAfter(1);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 256, {}, "b"}}, "p");
    EXPECT_EQ(p->state(), ProductState::Refused);
    f.t->refuseAllocationsAfter(1);
    PlaneDesc plane;
    plane.kind = SlotKind::Texture;
    plane.texture.format = Format::R8Unorm, plane.texture.width = plane.texture.height = 16;
    plane.texture.usage = kTexSampled;
    EXPECT_FALSE(f.t->surface({plane, plane}, "s").surface);
    f.t->refuseAllocationsAfter(~0ull);
    in = detail::instruments();
    frees = 0;
    for (uint64_t v : in.backendFrees) frees += v;
    EXPECT_EQ(frees, queuedFrees) << "a refusal's free was made on the refused thread";
    ASSERT_TRUE(f.d().reclaim().allowed);
    EXPECT_EQ(f.t->liveAllocations(), before) << "a refusal's made parts were not freed by the step";
    EXPECT_EQ(f.t->freesUnderLock(), 0u) << "a free made under a layer lock";
}

// With a reclaim thread the same drop is freed by that thread, unasked: no free is made on any other thread, and a
// drop made with a lock of the caller's own held, on a thread that is not the device's, neither frees nor waits for the
// step (the drop takes the device's lock for its own bookkeeping and wakes the reclaim thread, nothing more).
TEST(Device, TheReclaimThreadFreesWhatAnIdleOwnerDrops) {
    DeviceOptions o;
    o.reclaimIdleMs = o.reclaimKeptMs = 0;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    const uint64_t before = f.t->liveAllocations();
    detail::resetInstruments();
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    TextureDesc td;
    td.format = Format::R8Unorm, td.width = td.height = 16, td.usage = kTexSampled;
    auto t = f.d().allocateTexture(f.d().residentBudget(), td, "t");
    ASSERT_NE(p->state(), ProductState::Refused) << p->refusal();
    ASSERT_EQ(f.t->liveAllocations(), before + 2);
    std::mutex callers;  // a lock of the caller's own, held across the drop (an engine's, a store's)
    std::thread dropper([&] {
        std::lock_guard<std::mutex> hold(callers);
        p.reset();
        t.reset();
    });
    dropper.join();
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (f.t->liveAllocations() != before && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ASSERT_EQ(f.t->liveAllocations(), before) << "the reclaim thread did not free them";
    const detail::Instruments in = detail::instruments();
    EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Product)], 1u);
    EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Resident)], 1u);
    EXPECT_EQ(in.backendFreesOffReclaimThread, 0u) << "a free was made off the reclaim thread";
    EXPECT_EQ(f.t->freesUnderLock(), 0u);
}

// The mode a daemon runs in: a reclaim thread, here with reclaimIdleMs at a minute, so a free that waited for the idle
// time fails the case. A wait on the device that stays (the gated retry's Device ticket, registered and not called) is
// served by a drop on another root without the idle wait: the drop frees nothing on its thread, but the device's
// decision finds a retired entry that can be taken under a waiter that stays, presses (pressForDevice), and the
// reclaim thread frees it at once; the memory's return calls the waiter, and its retry fits.
TEST(Device, ADropUnderADeviceWaitIsFreedAtOnceByTheReclaimThread) {
    DeviceOptions o;
    o.reclaimIdleMs = 60000;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    const auto wait = [](auto pred) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!pred() && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    };
    const uint64_t before = f.t->liveAllocations();
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 8 * KiB, {}, "a"}}, "p");
    ASSERT_NE(p->state(), ProductState::Refused) << p->refusal();
    f.t->capMemory(f.t->liveBytes());
    // The first refusal opens a recovery and waits for it; its retry, gated, is refused by the device and stays.
    auto first = f.d().allocate(f.d().residentBudget(), 8 * KiB, "r");
    ASSERT_TRUE(first->refused().waits()) << first->refusal();
    auto gated = f.d().allocate(f.d().residentBudget(), 8 * KiB, "r", first->refused().lineage());
    ASSERT_TRUE(gated->refused().waits()) << gated->refusal();
    ASSERT_EQ(gated->refused().ticket().obstacle(), RoomObstacle::Device);
    std::atomic<int> calls{0};
    ASSERT_TRUE(f.d().residentBudget().whenRoom(gated->refused().ticket(), [&] { ++calls; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));  // the refusals' own pressure steps, spent
    ASSERT_EQ(calls.load(), 0) << "the ticket did not stay: the case shows nothing";
    ASSERT_EQ(f.t->liveAllocations(), before + 1);
    detail::resetInstruments();
    const auto t0 = std::chrono::steady_clock::now();
    p.reset();
    wait([&] { return calls.load() >= 1 && f.t->liveAllocations() == before; });
    ASSERT_EQ(calls.load(), 1) << "the waiter was not called";
    EXPECT_EQ(f.t->liveAllocations(), before) << "the drop under a device wait was not freed";
    EXPECT_LT(std::chrono::steady_clock::now() - t0, std::chrono::seconds(5));
    const detail::Instruments in = detail::instruments();
    EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Product)], 1u);
    EXPECT_EQ(in.backendFreesOffReclaimThread, 0u) << "freed off the reclaim thread";
    // Its retry fits (asked until the free's acknowledgement is published: the step's thread publishes it after the
    // backend's count moved).
    std::shared_ptr<ResidentRange> retry;
    wait([&] {
        if (!retry || retry->state() != RangeState::Allocated)
            retry = f.d().allocate(f.d().residentBudget(), 8 * KiB, "r", gated->refused().lineage());
        return retry->state() == RangeState::Allocated;
    });
    EXPECT_EQ(retry->state(), RangeState::Allocated) << retry->refusal();
}

// A range let go under a wait on the device strands no waiter. A plain range let go is kept for reuse, but not while
// such a wait stands: it is retired, and the reclaim thread frees it at once, with a frame still in flight, or with none
// and the idle time and the time memory is kept minutes away. The waiter is on another root, which the drop credits
// nothing, and asks nothing meanwhile: only the free can call it, and its one retry fits.
TEST(Device, ARangeLetGoUnderADeviceWaitIsGivenUpAtOnce) {
    for (const bool idle : {false, true}) {
    SCOPED_TRACE(idle ? "no frame in flight" : "a frame in flight");
    DeviceOptions o;
    o.reclaimIdleMs = 60000;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    Budget& waiting = f.d().derivedBudget();
    auto range = f.d().allocate(f.d().residentBudget(), 16 * KiB, "range");
    ASSERT_EQ(range->state(), RangeState::Allocated) << range->refusal();
    const auto frame = idle ? nullptr : f.admit();
    f.t->capMemory(f.t->liveBytes());
    auto first = f.d().allocate(waiting, 8 * KiB, "r");
    ASSERT_TRUE(first->refused().waits()) << first->refusal();
    auto gated = f.d().allocate(waiting, 8 * KiB, "r", first->refused().lineage());
    ASSERT_TRUE(gated->refused().waits()) << gated->refusal();
    ASSERT_EQ(gated->refused().ticket().obstacle(), RoomObstacle::Device);
    std::atomic<int> calls{0};
    ASSERT_TRUE(waiting.whenRoom(gated->refused().ticket(), [&] { ++calls; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));  // the refusals' own pressure steps, spent
    ASSERT_EQ(calls.load(), 0) << "the ticket did not stay: the case shows nothing";
    const uint64_t live = f.t->liveAllocations();
    detail::resetInstruments();
    range.reset();
    EXPECT_EQ(f.d().outstanding().spareRanges, 0u) << "kept beside a wait on the device";
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!calls.load() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ASSERT_EQ(calls.load(), 1) << "nothing freed the range for the waiter";
    detail::Instruments in = detail::instruments();
    EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Resident)], 1u);
    EXPECT_EQ(in.backendFreesOffReclaimThread, 0u) << "freed off the reclaim thread";
    auto retry = f.d().allocate(waiting, 8 * KiB, "r", gated->refused().lineage());
    EXPECT_EQ(retry->state(), RangeState::Allocated) << retry->refusal();
    EXPECT_EQ(f.t->liveAllocations(), live) << "the range gone, the retry's made";
    if (frame) frame->release();
    }
}

// The backend's allocations are counted by what they are for: a product's component, a resident range and a resident
// texture, a frame pool's chunks by kind; a second frame of the same shape, served from the pool, makes none.
TEST(Device, BackendAllocationsAreCountedByKind) {
    Fixture f;
    detail::resetInstruments();
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 512, {}, "b"}}, "p");
    auto r = f.d().allocate(f.d().residentBudget(), 256, "r");
    TextureDesc td;
    td.format = Format::R8Unorm, td.width = td.height = 16, td.usage = kTexSampled;
    auto t = f.d().allocateTexture(f.d().residentBudget(), td, "t");
    detail::Instruments in = detail::instruments();
    EXPECT_EQ(in.backendAllocs[size_t(detail::MemKind::Product)], 2u);
    EXPECT_EQ(in.backendAllocs[size_t(detail::MemKind::Resident)], 2u);
    f.admit(8 * KiB, 4 * KiB)->release();
    in = detail::instruments();
    EXPECT_EQ(in.backendAllocs[size_t(detail::MemKind::Scratch)], 1u);
    EXPECT_EQ(in.backendAllocs[size_t(detail::MemKind::Stream)], 1u);
    uint64_t allocs = 0, frees = 0;
    for (uint64_t v : in.backendAllocs) allocs += v;
    for (uint64_t v : in.backendFrees) frees += v;
    EXPECT_EQ(allocs, f.t->allocationsMade()) << "an allocation the backend made was not counted";
    f.admit(8 * KiB, 4 * KiB)->release();
    in = detail::instruments();
    uint64_t again = 0;
    for (uint64_t v : in.backendAllocs) again += v;
    EXPECT_EQ(again, allocs) << "a frame of a shape the pool had served made a backend allocation";
    EXPECT_EQ(frees, 0u);
}

// With no growth waiting, neither an admission nor a frame's finish walks the device's frames: what one admit and one
// finish visit does not depend on how many frames are held (a caller that keeps thousands of frames referenced paid a
// walk of them all on every admission and every finish, under the device's lock, on the admitting and delivering
// roles). The figures are printed for the report, untimed.
TEST(Budget, NoGrowthWaitingAnAdmissionAndAFinishVisitNoFrameHowEverManyAreHeld) {
    uint64_t admitVisits[3] = {}, finishVisits[3] = {};
    const uint32_t held[3] = {8, 1000, 30000};
    for (int k = 0; k < 3; ++k) {
        DeviceOptions o;
        o.budgets.frame = uint64_t(held[k] + 2) * KiB;
        Fixture f(DeviceClass::VulkanCore, o);
        std::vector<std::shared_ptr<Frame>> frames;
        for (uint32_t i = 0; i < held[k]; ++i) {
            frames.push_back(f.admit(KiB));
            ASSERT_TRUE(frames.back());
            if (i % 2) frames.back()->release();  // half finished and still referenced, half live
        }
        detail::resetInstruments();
        auto one = f.admit(KiB);
        ASSERT_TRUE(one);
        admitVisits[k] = detail::instruments().walkVisits;
        detail::resetInstruments();
        one->release();
        finishVisits[k] = detail::instruments().walkVisits;
        std::printf("[core] %u frames held, no growth waiting: one admission visits %llu frames, one finish %llu\n",
                    held[k], (unsigned long long)admitVisits[k], (unsigned long long)finishVisits[k]);
    }
    for (int k = 1; k < 3; ++k) {
        EXPECT_EQ(admitVisits[k], admitVisits[0]) << held[k] << " frames held";
        EXPECT_EQ(finishVisits[k], finishVisits[0]) << held[k] << " frames held";
    }
}

// The rest of the same shape (the threading model, "How much work a hold does"): binding a stream region walks only
// the frame's own recordings, not every live recording; a credit with no room waiter walks no budget, however many
// the owner made; an admission finds an idle chunk by its shape, not by walking every idle chunk a burst left.
TEST(Budget, AStreamBindingACreditAndAnAdmissionWalkNothingTheCallerHoldsElsewhere) {
    uint64_t streamVisits[2] = {}, creditVisits[2] = {}, admitVisits[2] = {};
    const uint32_t held[2] = {8, 1000};
    for (int k = 0; k < 2; ++k) {
        DeviceOptions o;
        o.budgets.frame = 512ull << 20;
        Fixture f(DeviceClass::VulkanCore, o);
        // Recordings live on other frames.
        Builder other;
        other.compute({{other.scratch(256), W, kStageCompute}});
        const PassGraph og = other.build();
        std::vector<std::shared_ptr<Frame>> frames;
        std::vector<std::shared_ptr<Recording>> recs;
        for (uint32_t i = 0; i < held[k]; ++i) {
            frames.push_back(f.admit(KiB));
            recs.push_back(f.d().record(frames.back(), og));
            ASSERT_EQ(recs.back()->state(), RecordingState::Recording);
        }
        // A stream slot whose region is handed out after the recording began: the binding walks this frame's own.
        auto frame = f.admit(4 * KiB, 1 * KiB);
        Builder g;
        const uint32_t strips = g.stream(256, 7), out = g.scratch();
        g.compute({{strips, R, kStageCompute}, {out, W, kStageCompute}});
        auto r = f.d().record(frame, g.build());
        ASSERT_EQ(r->state(), RecordingState::Recording);
        detail::resetInstruments();
        ASSERT_FALSE(frame->stream(7, 256).bytes.empty());
        streamVisits[k] = detail::instruments().walkVisits;
        // Child budgets the owner made, and a credit with no one waiting for room.
        for (uint32_t i = 0; i < held[k]; ++i) f.d().frameBudget().child("child " + std::to_string(i), KiB);
        auto one = f.admit(KiB);
        detail::resetInstruments();
        one->release();
        creditVisits[k] = detail::instruments().walkVisits;
        // Idle chunks a burst left, of several sizes and many requests, then an admission of a size none has, and one
        // of a size many have, for a request none was made for.
        std::vector<std::shared_ptr<Frame>> burst;
        for (uint32_t i = 0; i < held[k]; ++i) burst.push_back(f.admit(256 * (i % 60 + 1)));
        for (auto& b : burst) b->release();
        ASSERT_GE(f.t->framePool().idleChunks, held[k]);
        detail::resetInstruments();
        ASSERT_TRUE(f.admit(512 * KiB));
        admitVisits[k] = detail::instruments().walkVisits;
        detail::resetInstruments();
        ASSERT_TRUE(f.admit(16 * KiB - 256));
        EXPECT_LE(detail::instruments().walkVisits, admitVisits[k] + 64)
            << "an admission walked every idle chunk of its size";
        std::printf("[core] %u held elsewhere: a stream binding visits %llu, a credit %llu, an admission %llu\n", held[k],
                    (unsigned long long)streamVisits[k], (unsigned long long)creditVisits[k],
                    (unsigned long long)admitVisits[k]);
        r.reset();
        recs.clear();
    }
    EXPECT_EQ(streamVisits[1], streamVisits[0]) << "a stream binding walked every live recording";
    EXPECT_EQ(creditVisits[1], creditVisits[0]) << "a credit with no waiter walked every budget";
    EXPECT_EQ(admitVisits[1], admitVisits[0]) << "an admission walked every idle chunk";
}

// A growth's callback is handed to its deferred call by move: no copy of what it captured is destroyed under a lock of
// the layer's, whether the growth is refused by its frame's release, granted, or refused by the circle rule.
TEST(Budget, AGrowthsCallbackIsNeverCopiedUnderALock) {
    std::atomic<int> underLock{0};
    struct Copied {
        std::atomic<int>* underLock;
        explicit Copied(std::atomic<int>* u) : underLock(u) {}
        Copied(const Copied& o) : underLock(o.underLock) {}
        ~Copied() {
            if (detail::layerLocksHeld()) ++*underLock;
        }
    };
    {
        // a's growth is refused by its frame's release, which makes the room that grants b's.
        Fixture f(DeviceClass::VulkanCore, units());
        auto a = f.admit(30 * kUnit), b = f.admit(30 * kUnit), c = f.admit(2 * kUnit);
        ASSERT_TRUE(a && b && c);
        int granted = 0, refused = 0;
        const uint64_t more = 6 * kUnit;
        EXPECT_EQ(a->grow(1, more, [c = Copied(&underLock), &refused](bool g, const std::string&) { refused += !g; }),
                  Grow::Waiting);
        EXPECT_EQ(b->grow(1, more, [c = Copied(&underLock), &granted](bool g, const std::string&) { granted += g; }),
                  Grow::Waiting);
        a->release();
        EXPECT_EQ(refused, 1);
        EXPECT_EQ(granted, 1);
        b->release(), c->release();
    }
    {
        // Refused by the circle rule: every frame holding memory on the budget waits to grow; the youngest is refused.
        Fixture f(DeviceClass::VulkanCore, units());
        auto a = f.admit(32 * kUnit), b = f.admit(32 * kUnit);
        ASSERT_TRUE(a && b);
        int refused = 0;
        EXPECT_EQ(a->grow(1, 6 * kUnit, [c = Copied(&underLock)](bool, const std::string&) {}), Grow::Waiting);
        b->grow(1, 6 * kUnit, [c = Copied(&underLock), &refused](bool g, const std::string&) { refused += !g; });
        EXPECT_EQ(refused, 1) << "the circle rule refused nothing";
        a->release(), b->release();
    }
    EXPECT_EQ(underLock.load(), 0) << "a copy of a growth callback's capture was destroyed under a layer lock";
}

// The circle is decided again when the last frame that did not wait finishes on delivery, not only at a release: C,
// released while its submission is in flight, still holds memory as A and B ask to grow, so neither ask closes the
// circle; C's delivery then finishes it, its 4 units serve neither growth, and the youngest growth is refused there.
// Before, nothing decided the circle on that path: both growers and every later admission waited for good.
TEST(Budget, TheCircleIsDecidedWhenTheLastFrameNotWaitingFinishesOnDelivery) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto a = f.admit(30 * kUnit), b = f.admit(30 * kUnit), c = f.admit(4 * kUnit);
    ASSERT_TRUE(a && b && c);
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    const PassGraph graph = g.build();
    {
        auto r = f.record(c, graph);
        ASSERT_NE(f.submitAll(r), 0u);
    }
    c->release();  // in flight: it finishes on delivery
    int granted = 0, refused = 0;
    std::string why;
    const auto done = [&](bool ok, const std::string& w) {
        if (ok) ++granted;
        else ++refused, why = w;
    };
    ASSERT_EQ(a->grow(1, 8 * kUnit, done), Grow::Waiting);
    ASSERT_EQ(b->grow(1, 8 * kUnit, done), Grow::Waiting);
    EXPECT_EQ(refused + granted, 0) << "the circle closed while C still held memory";
    f.t->completeAll();  // C's delivery finishes it
    EXPECT_EQ(refused, 1) << "C finished on delivery, and nothing decided the circle";
    EXPECT_NE(why.find("waits to grow"), std::string::npos) << why;
    b->release();  // the refused younger one goes: its memory serves the older growth
    EXPECT_EQ(granted, 1) << "the older growth was not granted when the younger frame went";
    a->release();
}

// A product or surface of another device is refused by name: its state is guarded by that device's lock.
TEST(Record, AProductOrSurfaceOfAnotherDeviceIsRefusedByName) {
    Fixture f, other;
    auto frame = f.admit();
    auto p = other.d().product(other.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "theirs");
    Builder reader;
    const uint32_t x = reader.product(false, 256);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto r = f.d().record(frame, reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("product 'theirs' of another device"), std::string::npos) << r->refusal();
    auto s = other.t->surfaces(Format::R8Unorm, 16, 16, 1)[0];
    Builder writer;
    const uint32_t y = writer.surface();
    writer.compute({{y, W, kStageCompute}});
    writer.handOff({y});
    auto r2 = f.d().record(frame, writer.build(), Bindings{{{nullptr, 0, s, 0}}});
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("of another device"), std::string::npos) << r2->refusal();
}

TEST(Submit, WaitThrowsOnAFailedSubmission) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    auto r = f.record(f.admit(), b.build());
    const Serial s1 = f.submitAll(r);
    f.t->complete(s1, true, "a fault");
    EXPECT_THROW(f.d().wait(s1), SubmissionFailed);
    EXPECT_EQ(f.d().errorCount(), 1u);
}

// The CPU reads a Readback slot in the hook of its last writer's segment: a later graph that carries it and writes it is
// submitted only after that hook has returned. Submitted early, from inside that very hook, or once settled() says so.
TEST(Submit, AWriteOfACarriedReadbackSlotWaitsForItsLastWritersHook) {
    enum When { Early, InHook, AfterHook };
    for (When when : {Early, InHook, AfterHook}) {
        Fixture f;
        auto frame = f.admit(8 * KiB, 0, 4 * KiB);
        Builder a;
        const uint32_t rb = a.readback(256, 9);
        a.slot(rb).kept = true;
        a.compute({{rb, W, kStageCompute}});
        GraphLabels la;
        la.slots = {"counts"};
        auto r1 = f.d().record(frame, a.build(), {}, la);
        ASSERT_TRUE(Fixture::recordAll(*r1, a.build()));
        Builder b;
        const uint32_t c = b.readback(256, 9);
        b.slot(c).carried = true;
        b.compute({{c, W, kStageCompute}});
        GraphLabels lb;
        lb.slots = {"counts"};
        auto r2 = f.d().record(frame, b.build(), {}, lb);
        ASSERT_TRUE(Fixture::recordAll(*r2, b.build()));
        std::string seen;
        Serial inHook = 1;
        bool settledInHook = true;
        r1->onSegment([&](SegmentEvent&) {
            seen.assign(reinterpret_cast<const char*>(r1->readback(rb).data()), 4);
            settledInHook = r1->settled(0);
            if (when == InHook) inHook = f.submit(r2, 0);
        });
        ASSERT_NE(f.submitAll(r1), 0u);
        EXPECT_FALSE(r1->settled(0));
        f.t->bytes(*r1, rb)[0] = std::byte{'o'};
        if (when == Early) EXPECT_EQ(f.submit(r2, 0), 0u);
        f.t->completeAll();
        EXPECT_EQ(seen[0], 'o');
        EXPECT_FALSE(settledInHook) << "a segment is settled when its hook returns";
        EXPECT_TRUE(r1->settled(0));
        if (when == InHook) EXPECT_EQ(inHook, 0u);
        if (when == AfterHook) {
            EXPECT_NE(f.submit(r2, 0), 0u) << r2->refusal();
            continue;
        }
        EXPECT_EQ(r2->state(), RecordingState::Refused);
        // The refusal names the slot, the refused segment and the earlier writer's segment.
        const std::string why = r2->refusal();
        EXPECT_NE(why.find("'counts'"), std::string::npos) << why;
        EXPECT_NE(why.find("segment 0 of recording " + std::to_string(r2->id())), std::string::npos) << why;
        EXPECT_NE(why.find("segment 0 of recording " + std::to_string(r1->id())), std::string::npos) << why;
    }
}

TEST(Submit, ASegmentReadingAProductBeforeItsProducerIsSubmittedIsRefused) {
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    Builder producer;
    const uint32_t y = producer.product(true);
    producer.compute({{y, W, kStageCompute}});
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rp = f.record(f.admit(), producer.build(), Bindings{{{p, 0, nullptr, 0}}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(f.submit(rr, 0), 0u);
    EXPECT_EQ(rr->state(), RecordingState::Refused);
    EXPECT_NE(rr->refusal().find("before its producer is submitted"), std::string::npos) << rr->refusal();
    // In one submission, producer first, it is taken.
    auto rr2 = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    SegmentRef both[] = {{rp, 0}, {rr2, 0}};
    EXPECT_NE(f.d().submit(both), 0u);
}

// ---- Outcomes: failure, rejection, invalidation ---------------------------------------------------------------------

// A producer recording of three segments: the product's last write in segment `productSeg`, a kept slot written in
// segment `keptSeg`, a Readback slot in segment 0.
struct ThreeSegments {
    PassGraph g;
    uint32_t product, kept, readback;
    ThreeSegments(uint32_t productSeg, uint32_t keptSeg) {
        Builder b;
        product = b.product(true);
        kept = b.scratch(256, 40);
        b.slot(kept).kept = true;
        readback = b.readback(256, 41);
        const uint32_t s = b.scratch(256, 42);
        for (uint32_t seg = 0; seg < 3; ++seg) {
            std::vector<U> uses{{s, seg == 0 ? W : RW, kStageCompute}};
            if (seg == 0) uses.push_back({readback, W, kStageCompute});
            if (seg == productSeg) uses.push_back({product, W, kStageCompute});
            if (seg == keptSeg) uses.push_back({kept, W, kStageCompute});
            PassDecl p{PassKind::Compute, uint32_t(b.g.uses.size()), uint32_t(uses.size()), 0};
            for (const U& u : uses) b.g.uses.push_back({u.slot, u.access, u.stages});
            b.g.passes.push_back(p);
        }
        g = b.lists({1, 2}).segments({1, 2}).build();
    }
};

TEST(Outcome, ARejectedSegmentInvalidatesTheLaterOnesOfItsRecordingAndReachesNotBack) {
    // The product's last write in segment 0, a kept slot written in segment 1; segment 1 rejected.
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    auto frame = f.admit();
    ThreeSegments t(0, 1);
    auto r = f.record(frame, t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    std::vector<std::pair<uint32_t, Outcome>> seen;
    std::vector<ProductState> productAtHook;
    r->onSegment([&](SegmentEvent& e) {
        seen.push_back({e.segment(), e.completion().outcome});
        productAtHook.push_back(p->state());
        if (e.segment() == 1) e.reject("an overflow");
    });
    const Serial s0 = f.submit(r, 0), s1 = f.submit(r, 1), s2 = f.submit(r, 2);
    // A reader of the product, submitted after segment 0.
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
    const Serial sr = f.submitAll(rr);
    ASSERT_TRUE(s0 && s1 && s2 && sr);
    Completion readerDone, second;
    rr->onDone([&](const Completion& c) { readerDone = c; });
    f.d().onComplete(s1, [&](const Completion& c) { second = c; });
    f.t->completeAll();
    EXPECT_EQ(outcomes(seen), "0:completed 1:completed 2:invalidated ");
    EXPECT_EQ(second.outcome, Outcome::Failed) << "a rejected segment's submission is as a failed one";
    EXPECT_THROW(f.d().wait(s1), SubmissionFailed);
    EXPECT_EQ(productAtHook[0], ProductState::Producing) << "settled when the hook returns, not before";
    EXPECT_EQ(p->state(), ProductState::Complete) << "a rejection does not reach back";
    EXPECT_EQ(readerDone.outcome, Outcome::Completed);
    // The kept slot was last written in the rejected segment: the frame's next graph cannot carry it.
    Builder next;
    const uint32_t k = next.scratch(256, 40);
    next.slot(k).carried = true;
    next.compute({{k, R, kStageCompute}, {next.scratch(256, 1), W, kStageCompute}});
    EXPECT_EQ(f.d().record(frame, next.build())->state(), RecordingState::Refused);
}

TEST(Outcome, AKeptSlotSettledBeforeARejectionIsCarried) {
    // The kept slot written in segment 0, the product's last write in segment 1, which is rejected.
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    auto frame = f.admit();
    ThreeSegments t(1, 0);
    auto r = f.record(frame, t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    r->onSegment([&](SegmentEvent& e) {
        if (e.segment() == 1) e.reject("the shared pool overflowed");
    });
    // A reader of the product submitted behind segment 1.
    f.submit(r, 0);
    f.submit(r, 1);
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
    f.submitAll(rr);
    Completion readerDone;
    rr->onDone([&](const Completion& c) { readerDone = c; });
    EXPECT_NE(f.submit(r, 2), 0u) << "the hook has not run yet: still submittable";
    f.t->completeAll();
    EXPECT_EQ(p->state(), ProductState::Failed);
    EXPECT_EQ(readerDone.outcome, Outcome::Invalidated);
    // The kept slot settled in segment 0: carried by the frame's next graph.
    Builder next;
    const uint32_t k = next.scratch(256, 40);
    next.slot(k).carried = true;
    next.compute({{k, R, kStageCompute}, {next.scratch(256, 1), W, kStageCompute}});
    auto rn = f.record(frame, next.build());
    EXPECT_EQ(rn->state(), RecordingState::Recording) << rn->refusal();
    // The product may be produced again.
    Builder again;
    const uint32_t y = again.product(true);
    again.compute({{y, W, kStageCompute}});
    EXPECT_EQ(f.record(f.admit(), again.build(), Bindings{{{p, 0, nullptr, 0}}})->state(), RecordingState::Recording);
}

TEST(Outcome, AReaderOfACarriedSlotIsInvalidatedSlotBySlot) {
    // Graph 1 of a frame keeps two slots, one last written in segment 0 and one in segment 1, and its segment 1 is
    // rejected. Graph 2, recorded and submitted before that verdict, carries one of them: invalidated only when it
    // carries the one last written in the rejected segment.
    for (bool carriesTheRejected : {false, true}) {
        Fixture f;
        auto frame = f.admit(16 * KiB);
        Builder g1;
        const uint32_t early = g1.scratch(256, 50), late = g1.scratch(256, 51);
        g1.slot(early).kept = g1.slot(late).kept = true;
        g1.compute({{early, W, kStageCompute}});
        g1.compute({{late, W, kStageCompute}});
        auto r1 = f.record(frame, g1.lists({1}).segments({1}).build());
        r1->onSegment([](SegmentEvent& e) {
            if (e.segment() == 1) e.reject("an overflow private to the frame");
        });
        f.submitAll(r1);
        Builder g2;
        const uint32_t k = g2.scratch(256, carriesTheRejected ? 51 : 50);
        g2.slot(k).carried = true;
        g2.compute({{k, R, kStageCompute}, {g2.scratch(256, 52), W, kStageCompute}});
        auto r2 = f.record(frame, g2.build());
        ASSERT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
        const Serial s2 = f.submitAll(r2);
        Completion c;
        f.d().onComplete(s2, [&](const Completion& x) { c = x; });
        f.t->completeAll();
        EXPECT_EQ(c.outcome, carriesTheRejected ? Outcome::Invalidated : Outcome::Completed) << carriesTheRejected;
    }
}

// A product of two components written in different segments: settled at the later one, and failed by a drop before it.
TEST(Outcome, AProductOfSeveralComponentsIsSettledAtItsLastComponentsSegment) {
    for (bool drop : {false, true}) {
        Fixture f;
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 256, {}, "b"}}, "p");
        Builder b;
        const uint32_t a = b.product(true), c = b.product(true);
        b.compute({{a, W, kStageCompute}});
        b.compute({{c, W, kStageCompute}});
        auto r = f.record(f.admit(), b.lists({1}).segments({1}).build(), Bindings{{{p, 0, nullptr, 0}, {p, 1, nullptr, 0}}});
        ASSERT_NE(f.submit(r, 0), 0u);
        f.t->completeAll();
        EXPECT_EQ(p->state(), ProductState::Producing) << "component b is written in segment 1";
        if (drop) {
            r->drop();
            EXPECT_EQ(p->state(), ProductState::Failed) << "its last write was never submitted";
        } else {
            ASSERT_NE(f.submit(r, 1), 0u);
            f.t->completeAll();
            EXPECT_EQ(p->state(), ProductState::Complete);
        }
    }
}

TEST(Outcome, AFailedProducerInvalidatesItsReadersAndTheLaterSegmentsOfItsOwnRecording) {
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    ThreeSegments t(0, 2);
    auto r = f.record(f.admit(), t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    std::vector<std::pair<uint32_t, Outcome>> seen;
    r->onSegment([&](SegmentEvent& e) { seen.push_back({e.segment(), e.completion().outcome}); });
    const Serial s0 = f.submit(r, 0);
    f.submit(r, 1);
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
    const Serial sr = f.submitAll(rr);
    Completion readerC;
    f.d().onComplete(sr, [&](const Completion& c) { readerC = c; });
    f.t->complete(s0, true, "a fault");
    f.t->completeAll();
    EXPECT_EQ(outcomes(seen), "0:failed 1:invalidated ");
    EXPECT_EQ(readerC.outcome, Outcome::Invalidated);
    EXPECT_EQ(r->state(), RecordingState::Refused) << "no more of it is submitted";
    EXPECT_EQ(f.submit(r, 2), 0u);
    EXPECT_EQ(p->state(), ProductState::Failed);
}

// A Readback slot its frame keeps is not readable once the recording is done (whole-layer read C7, gpu.h readback):
// the frame may let the block go or a later graph write it, so no view of it outlives the recording's hold.
TEST(Outcome, AKeptReadbackSlotIsNotReadableOnceTheRecordingIsDone) {
    Fixture f;
    auto frame = f.admit(8 * KiB, 0, 4 * KiB);
    Builder a;
    const uint32_t rb = a.readback(256, 9);
    a.slot(rb).kept = true;
    a.compute({{rb, W, kStageCompute}});
    GraphLabels la;
    la.slots = {"counts"};
    auto r = f.d().record(frame, a.build(), {}, la);
    ASSERT_TRUE(Fixture::recordAll(*r, a.build()));
    size_t inHook = 0;
    r->onSegment([&](SegmentEvent&) { inHook = r->readback(rb).size(); });
    ASSERT_NE(f.submitAll(r), 0u);
    f.t->completeAll();
    EXPECT_EQ(inHook, 256u);
    EXPECT_TRUE(r->readback(rb).empty()) << "a kept slot's view outlived the recording's hold";
}

TEST(Outcome, AReadbackSlotIsReadableInTheHookOfTheSegmentHoldingItsLastWrite) {
    Fixture f;
    ThreeSegments t(2, 2);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    auto r = f.record(f.admit(), t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    std::vector<size_t> sizes;
    uint32_t value = 0;
    r->onSegment([&](SegmentEvent& e) {
        auto bytes = r->readback(t.readback);
        sizes.push_back(bytes.size());
        if (e.segment() == 0 && bytes.size() >= 4) std::memcpy(&value, bytes.data(), 4);
    });
    EXPECT_TRUE(r->readback(t.readback).empty()) << "not before its segment completed";
    f.submitAll(r);
    // The test plays the GPU: the kernel's output lands before the completion that makes it readable.
    const uint32_t demand = 12345;
    std::memcpy(f.t->bytes(*r, t.readback).data(), &demand, 4);
    f.t->completeAll();
    EXPECT_EQ(sizes, (std::vector<size_t>{256, 0, 0})) << "readable only in its last writer's hook";
    EXPECT_EQ(value, demand);
    EXPECT_EQ(r->readback(t.readback).size(), 0u) << "released with the recording, once done";
}

// A Readback slot is readable only in its last writer's hook (whole-layer re-read R7): a later segment's hook of the same
// recording may run after another graph's carried write of the slot was submitted and completed, so it would read that
// graph's bytes, or race them.
TEST(Outcome, AReadbackSlotIsNotReadableInALaterSegmentsHook) {
    Fixture f;
    auto frame = f.admit(8 * KiB, 0, 4 * KiB);
    Builder a;
    const uint32_t rb = a.readback(256, 9);
    a.slot(rb).kept = true;
    a.compute({{rb, W, kStageCompute}});
    a.compute({{a.scratch(), W, kStageCompute}});
    const PassGraph ga = a.lists({1}).segments({1}).build();
    GraphLabels la;
    la.slots = {"counts", "s"};
    auto r1 = f.d().record(frame, ga, {}, la);
    ASSERT_TRUE(Fixture::recordAll(*r1, ga));
    Builder b;
    const uint32_t c = b.readback(256, 9);
    b.slot(c).carried = true;
    b.compute({{c, W, kStageCompute}});
    GraphLabels lb;
    lb.slots = {"counts"};
    auto r2 = f.d().record(frame, b.build(), {}, lb);
    ASSERT_TRUE(Fixture::recordAll(*r2, b.build()));
    std::vector<size_t> sizes;
    r1->onSegment([&](SegmentEvent&) { sizes.push_back(r1->readback(rb).size()); });
    f.t->completeAll();
    ASSERT_NE(f.submit(r1, 0), 0u);
    f.t->completeAll();  // its last writer's hook has returned
    ASSERT_NE(f.submit(r2, 0), 0u);  // the carried overwrite, completed before the first graph's next segment
    f.t->bytes(*r2, c)[0] = std::byte{'b'};
    f.t->completeAll();
    ASSERT_NE(f.submit(r1, 1), 0u);
    f.t->completeAll();
    EXPECT_EQ(sizes, (std::vector<size_t>{256, 0})) << "a later segment's hook read what another graph wrote";
}

// Empty outside that hook (re-read R8): between hooks, with its writer Good, and on another thread while the hook runs.
TEST(Outcome, AReadbackSlotIsEmptyBetweenHooksAndOnAnotherThread) {
    Fixture f;
    Builder b;
    const uint32_t rb = b.readback(256, 9);
    b.compute({{rb, W, kStageCompute}});
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.lists({1}).segments({1}).build());
    size_t inHook = 0, otherThread = 99;
    r->onSegment([&](SegmentEvent& e) {
        if (e.segment() != 0) return;
        inHook = r->readback(rb).size();
        std::thread([&] { otherThread = r->readback(rb).size(); }).join();
    });
    f.submit(r, 0);
    f.t->completeAll();
    EXPECT_EQ(inHook, 256u);
    EXPECT_EQ(otherThread, 0u) << "read on another thread while the hook ran";
    EXPECT_TRUE(r->readback(rb).empty()) << "read between hooks";
    f.submit(r, 1);
    f.t->completeAll();
}

TEST(Outcome, AReadbackOfAFailedWriterIsRefused) {
    Fixture f;
    Builder b;
    const uint32_t rb = b.readback();
    b.compute({{rb, W, kStageCompute}});
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.lists({1}).segments({1}).build());
    size_t inHook = 99;
    r->onSegment([&](SegmentEvent& e) {
        if (e.segment() == 0) inHook = r->readback(rb).size();
    });
    const Serial s0 = f.submit(r, 0);
    f.submit(r, 1);
    f.t->complete(s0, true, "fault");
    f.t->completeAll();
    EXPECT_EQ(inHook, 0u);
}

// ---- Errors per submission ------------------------------------------------------------------------------------------

// A recording's own error fails that recording's segments, not the segments of other recordings packed with it nor the
// copies batched at the submission's head.
TEST(Errors, ARecordingsErrorFailsItsOwnSegmentsAndNotItsPackMates) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto r1 = f.d().record(f.admit(), g);
    PassEncoder* e = r1->list(0)->compute(0);
    f.t->raise("validation on the recording thread");
    e->end();
    r1->list(0)->end();
    auto r2 = f.record(f.admit(), g);
    auto range = f.d().allocate(f.d().residentBudget(), 256, "lut");
    auto staged = f.d().stage(range);
    ASSERT_TRUE(staged->commit());
    std::vector<std::pair<uint32_t, Outcome>> seen1, seen2;
    Completion c1, c2;
    r1->onSegment([&](SegmentEvent& ev) {
        seen1.push_back({ev.segment(), ev.completion().outcome});
        c1 = ev.completion();
    });
    r2->onSegment([&](SegmentEvent& ev) {
        seen2.push_back({ev.segment(), ev.completion().outcome});
        c2 = ev.completion();
    });
    SegmentRef both[] = {{r1, 0}, {r2, 0}};
    const Serial serial = f.d().submit(both);
    ASSERT_NE(serial, 0u);
    Completion whole;
    f.d().onComplete(serial, [&](const Completion& c) { whole = c; });
    f.t->completeAll();
    EXPECT_EQ(outcomes(seen1), "0:failed ");
    EXPECT_EQ(c1.incidents.size(), 1u);
    EXPECT_EQ(firstText(f.d(), c1), "validation on the recording thread");
    EXPECT_EQ(outcomes(seen2), "0:completed ");
    EXPECT_EQ(c2.incidents.size(), 0u);
    EXPECT_EQ(range->state(), RangeState::Published) << "the batched copy is not the recording's";
    EXPECT_EQ(whole.incidents.size(), 1u) << "the submission delivers the errors of what it carried";
    EXPECT_EQ(f.d().errorCount(), 1u);
}

TEST(Errors, AreCountedAgainstTheSubmissionTheyBelongTo) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    // Raised on a thread recording a list: the recording's, delivered with its first submission.
    auto r1 = f.d().record(f.admit(), g);
    PassEncoder* e = r1->list(0)->compute(0);
    f.t->raise("validation on the recording thread");
    e->end();
    r1->list(0)->end();
    // Raised with nothing in scope while one submission is outstanding: that one, and none later.
    auto r2 = f.record(f.admit(), g);
    const Serial s2 = f.submitAll(r2);
    f.t->raise("a late driver callback");
    const Serial s1 = f.submitAll(r1);
    // Raised with nothing outstanding: the next submission.
    std::vector<Completion> got(4);
    f.d().onComplete(s2, [&](const Completion& c) { got[0] = c; });
    f.d().onComplete(s1, [&](const Completion& c) { got[1] = c; });
    f.t->completeAll();
    f.t->raise("seen with nothing outstanding");
    auto r3 = f.record(f.admit(), g);
    const Serial s3 = f.submitAll(r3);
    f.d().onComplete(s3, [&](const Completion& c) { got[2] = c; });
    auto r4 = f.record(f.admit(), g);
    const Serial s4 = f.submitAll(r4);
    f.d().onComplete(s4, [&](const Completion& c) { got[3] = c; });
    f.t->completeAll();
    EXPECT_EQ(got[0].incidents.size(), 1u);
    EXPECT_EQ(firstText(f.d(), got[0]), "a late driver callback");
    EXPECT_EQ(got[0].outcome, Outcome::Failed);
    EXPECT_EQ(got[1].incidents.size(), 1u);
    EXPECT_EQ(firstText(f.d(), got[1]), "validation on the recording thread");
    EXPECT_EQ(got[2].incidents.size(), 1u);
    EXPECT_EQ(firstText(f.d(), got[2]), "seen with nothing outstanding");
    EXPECT_EQ(got[3].incidents.size(), 0u);
    EXPECT_EQ(got[3].outcome, Outcome::Completed);
    EXPECT_EQ(f.d().errorCount(), 3u);
}

// A mark runs no work: an error that found nothing outstanding passes it by and fails the next submission of work.
TEST(Errors, AnErrorWithNothingOutstandingPassesAMarkByForTheNextWork) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    f.t->raise("seen with nothing outstanding");
    EXPECT_NO_THROW(f.d().wait(f.d().mark()));
    auto r = f.record(f.admit(), g);
    const Serial s = f.submitAll(r);
    f.t->completeAll();
    EXPECT_THROW(f.d().wait(s), SubmissionFailed);
    EXPECT_EQ(f.d().errorCount(), 1u);
}

// A recording's onDone runs after its submission's final settlement (gpu.h, SegmentEvent; M3d): an error counted with no
// scope inside it is no longer the settled submission's, whose outcome, products and copies are final. With nothing
// else outstanding it waits for the next submission of work (pendingNext). Whole-layer read I3's rule still holds:
// wait() never succeeds on a completion that carries incidents, and this one carries none.
TEST(Errors, AnErrorCountedInsideAnOnDoneIsNotTheSettledSubmissions) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = f.record(f.admit(), g);
    r->onDone([&](const Completion&) { f.t->raise("a driver's message during the last onDone"); });
    const Serial s = f.submitAll(r);
    f.t->completeAll();
    const Completion got = f.d().wait(s);
    EXPECT_TRUE(got.incidents.empty());
    const IncidentRead rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_EQ(rd.incidents[0].scope, IncidentScope::Unscoped);
    EXPECT_TRUE(rd.incidents[0].pendingNext);
    EXPECT_TRUE(rd.incidents[0].serials.empty());
}

TEST(Errors, TheDevicesVerdictFailsItsOwnSubmissionAlone) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    std::vector<Serial> serials;
    for (int i = 0; i < 3; ++i) serials.push_back(f.submitAll(f.record(f.admit(), g)));
    std::vector<Outcome> got;
    for (Serial x : serials) f.d().onComplete(x, [&](const Completion& c) { got.push_back(c.outcome); });
    f.t->complete(serials[0], true, "MTL4CommitFeedback.error");
    f.t->completeAll();
    EXPECT_EQ(got, (std::vector<Outcome>{Outcome::Failed, Outcome::Completed, Outcome::Completed}));
    EXPECT_EQ(f.d().errorCount(), 1u);
}

// A lost device ends the process (gpu.h, kDeviceLostExit). A device fault the driver reports outside a wait or a
// submission (the trace device's lose): one reason line, serial unknown, then _exit(86), with submissions outstanding
// and a waiter registered, neither of which is called.
void faultWithWorkOutstanding() {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    const Serial s = f.submitAll(f.record(f.admit(), g));
    f.d().onComplete(s, [](const Completion&) { std::fprintf(stderr, "a callback ran on the way out\n"); });
    f.t->lose("the driver reported VK_ERROR_DEVICE_LOST");
}
TEST(DeviceLoss, ADeviceFaultEndsTheProcess) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(faultWithWorkOutstanding(), ::testing::ExitedWithCode(kDeviceLostExit),
                "\\[gpu\\] device lost: trace DeviceFault \\(trace/0\\) serial unknown: the driver reported "
                "VK_ERROR_DEVICE_LOST");
}

// The other sites on the trace device: an armed failed wait as the submission completes (its serial in the line), a
// refused batch at submit, and the observer's error with nothing outstanding. Hardware arms them too
// (battery/errors_test.cpp, DeviceLoss).
void armedLoss(detail::BackendImpl::Hook h) {
    Fixture f;
    ASSERT_TRUE(detail::backendOf(f.d()).armNext(h));
    if (h == detail::BackendImpl::Hook::LoseObservedEnd) std::this_thread::sleep_for(std::chrono::seconds(10));
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    f.submitAll(f.record(f.admit(), g));
    f.t->completeAll();
}
TEST(DeviceLoss, AFailedWaitEndsTheProcess) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(armedLoss(detail::BackendImpl::Hook::LoseDevice), ::testing::ExitedWithCode(kDeviceLostExit),
                "\\[gpu\\] device lost: trace LoseDevice \\(trace/0\\) serial [0-9]+: the completion's wait failed");
    EXPECT_EXIT(armedLoss(detail::BackendImpl::Hook::LoseDeviceUnknownResult),
                ::testing::ExitedWithCode(kDeviceLostExit), "device lost: trace LoseDeviceUnknownResult .* serial [0-9]+: ");
}
// Under SyncMode::Oracle the trace device's own drain completes the submission inside submit: an armed loss ends the
// process there as it does in run() and TraceDevice::complete(), not a clean completion.
void armedLossUnderOracle() {
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_TRUE(detail::backendOf(f.d()).armNext(detail::BackendImpl::Hook::LoseDevice));
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    f.submitAll(f.record(f.admit(), g));
}
TEST(DeviceLoss, AFailedWaitEndsTheProcessUnderOracle) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(armedLossUnderOracle(), ::testing::ExitedWithCode(kDeviceLostExit),
                "\\[gpu\\] device lost: trace LoseDevice \\(trace/0\\) serial [0-9]+: the completion's wait failed");
}
TEST(DeviceLoss, ARefusedBatchEndsTheProcess) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(armedLoss(detail::BackendImpl::Hook::RefuseSubmission), ::testing::ExitedWithCode(kDeviceLostExit),
                "\\[gpu\\] device lost: trace RefuseSubmission \\(trace/0\\) serial [0-9]+: the queue refused");
}
TEST(DeviceLoss, AnObserverErrorEndsTheProcess) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(armedLoss(detail::BackendImpl::Hook::LoseObservedEnd), ::testing::ExitedWithCode(kDeviceLostExit),
                "\\[gpu\\] device lost: trace LoseObservedEnd \\(trace/0\\) serial unknown: the end-time");
}

// An exception out of a backend's submit: the fault may be the layer's own, so the process ends by SIGABRT after the
// line (stallAbort's form), for a dump; the submission's serial is in it, and the exception's text is the detail.
TEST(DeviceLoss, AThrowingSubmitEndsTheProcess) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(armedLoss(detail::BackendImpl::Hook::ThrowSubmission), ::testing::KilledBySignal(SIGABRT),
                "\\[gpu\\] device lost: trace SubmitThrew \\(exception/0\\) serial [0-9]+: the trace device's submit "
                "threw \\(testing: ThrowSubmission\\)");
}

// A validation message raised as the device closes, after the core has gone (vkDestroyDevice's own findings), reaches
// no core: the backend reports it on its own.
TEST(Errors, AMessageRaisedAsTheDeviceClosesReachesNoCore) {
    auto seen = std::make_shared<TraceDevice::AtClose>();
    {
        Fixture f;
        f.t->raiseAtClose(seen);
        Builder b;
        b.compute({{b.scratch(), W, kStageCompute}});
        f.submitAll(f.record(f.admit(), b.build()));
        f.t->completeAll();
    }
    EXPECT_EQ(seen->reachedCore, 0u);
    EXPECT_EQ(seen->routedAway, 1u);
}

// A fault the device reports while the pump is inside a segment's hook (a validation message with nothing in scope,
// counted against every outstanding submission, the one being delivered among them) fails that segment and its
// submission: the outcome is decided again under the lock once the hook returns.
TEST(Errors, AFaultReportedWhileASegmentsHookRunsFailsItsSubmission) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build());
    Outcome inHook = Outcome::Failed;
    r->onSegment([&](SegmentEvent& e) {
        inHook = e.completion().outcome;
        f.t->raise("a fault reported during the hook");
    });
    Outcome done = Outcome::Completed;
    r->onDone([&](const Completion& c) { done = c.outcome; });
    const Serial s = f.submit(r, 0);
    ASSERT_NE(s, 0u);
    Outcome seen = Outcome::Completed;
    f.d().onComplete(s, [&](const Completion& c) { seen = c.outcome; });
    ASSERT_TRUE(f.t->complete(s));
    EXPECT_EQ(inHook, Outcome::Completed) << "the hook ran before the fault";
    EXPECT_EQ(seen, Outcome::Failed);
    EXPECT_EQ(done, Outcome::Failed) << "the recording's own completion";
    EXPECT_THROW(f.d().wait(s), SubmissionFailed);
}

// The watchdog's line says how much CPU the process used over the stall (from the observation that last saw progress
// to the one that found the stall), beside the wall seconds: near zero is a deadlock, near the wall time times the
// working threads is work or starvation.
// A stall's end with stdout's lock held by another thread, output buffered behind it: the line still arrives and the
// process ends by SIGABRT (status 134), taking no stdio lock; a wait on one would end it by the alarm instead.
void stallWithStdoutHeld() {
    std::printf("[watchdog test] buffered behind a held lock");
    std::atomic<bool> held{false};
    std::thread([&held] {
        flockfile(stdout);
        held = true;
        for (;;) pause();
    }).detach();
    while (!held) std::this_thread::yield();
    alarm(20);
    detail::stallAbort("[gpu] the stall's line, stdout's lock held elsewhere\n");
}

TEST(WatchdogDeathTest, AStallEndsBySigabrtWithItsLineAndTakesNoStdioLock) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(stallWithStdoutHeld(), ::testing::KilledBySignal(SIGABRT),
                "\\[gpu\\] the stall's line, stdout's lock held elsewhere");
}

TEST(Watchdog, TheDeliveryLineNamesItsCaseTheCpuTimeOverTheStallAndDeliverysRate) {
    using detail::DeliveryWatch;
    detail::DeliveryProgress p;
    DeliveryWatch w(nullptr);  // no run-queue wait known: a stall of little CPU names neither starved nor blocked
    const auto t0 = DeliveryWatch::Clock::now();
    const auto at = [&](int ms) { return t0 + std::chrono::milliseconds(ms); };
    constexpr uint64_t s = 1'000'000'000;
    char line[1024] = {};
    const auto bound = std::chrono::seconds(1);
    // A minute of delivery at a steady rate (one per wake), then the next serial made and never delivered.
    uint64_t serial = 0;
    for (int ms = 0; ms <= 60'000; ms += 250) {
        p.made = p.delivered = ++serial, ++p.count;
        EXPECT_FALSE(w.observe(p, serial, at(ms), line, sizeof line, "vulkan", bound, 10 * s));
    }
    p.made = serial + 1;  // outstanding from here, and the device has not ended it
    EXPECT_FALSE(w.observe(p, serial, at(60'250), line, sizeof line, "vulkan", bound, 20 * s));
    EXPECT_FALSE(w.observe(p, serial, at(60'750), line, sizeof line, "vulkan", bound, 20 * s));
    EXPECT_TRUE(w.observe(p, serial, at(61'250), line, sizeof line, "vulkan", bound, 20 * s + s / 10));
    const std::string l = line;
    EXPECT_NE(l.find("[gpu][vulkan] watchdog: submission 242 is outstanding on the device, with no delivery progress "
                     "for 1.0 s (delivered through 241, made through 242, the device ended through 241; 240 delivered "
                     "in the last minute, 0 since; bound 1 s; the process used 0.1 s of CPU over the stall and no "
                     "run-queue wait known: little CPU): aborting (crash-only)"),
              std::string::npos)
        << l;
    // The device ended it: the delivery is what holds.
    DeliveryWatch w2(nullptr);
    p.made = 7, p.delivered = 6;
    EXPECT_FALSE(w2.observe(p, 7, at(0), line, sizeof line, "metal", bound, 0));
    EXPECT_FALSE(w2.observe(p, 7, at(500), line, sizeof line, "metal", bound, 0));
    EXPECT_TRUE(w2.observe(p, 7, at(1000), line, sizeof line, "metal", bound, 0));
    EXPECT_NE(std::string(line).find("submission 7 is finished on the device and not delivered"), std::string::npos)
        << line;
    EXPECT_GT(detail::processCpuNs(), 0u);
}

// The lines a stall prints of a submission's marks (PALLADION_MARKS=1): the totals, and the work around the first mark
// not done.
TEST(Watchdog, AStallsMarksNameTheFirstWorkNotDoneAndItsNeighbours) {
    std::deque<std::string> names;  // each mark's own string, as a backend's are
    std::vector<detail::MarkState> marks;
    const auto add = [&](const char* name, bool done, int count = 1) {
        for (int i = 0; i < count; ++i) marks.push_back({&names.emplace_back(name), done});
    };
    add("early", true);
    add("bin", true, 40);
    add("sort", true);
    add("walk", true);  // the same work, some of it done: two entries
    add("walk", false, 3);
    add("resolve", false);
    add("copy, pass 9", false);
    add("late", false);
    EXPECT_EQ(detail::marksReport("vulkan", 7, marks, 0),
              "[gpu][vulkan] marks: submission 7: 43 of 49 done; the first not done is number 44, walk\n"
              "    done      sort\n"
              "    done      walk\n"
              "    not done  walk x 3\n"
              "    not done  resolve\n"
              "    not done  copy, pass 9\n");
    // Nothing done; everything done, with work past the last query; none at all.
    EXPECT_EQ(detail::marksReport("vulkan", 8, std::span(marks).subspan(43, 3), 0),
              "[gpu][vulkan] marks: submission 8: 0 of 3 done; the first not done is number 1, walk\n"
              "    not done  walk x 3\n");
    EXPECT_EQ(detail::marksReport("vulkan", 9, std::span(marks).first(42), 5),
              "[gpu][vulkan] marks: submission 9: 42 of 42 done; 5 more pieces of work got no mark\n");
    EXPECT_EQ(detail::marksReport("vulkan", 10, {}, 0), "[gpu][vulkan] marks: submission 10: 0 of 0 done\n");
}

// The judgement on fixed figures (ns over the stall's wall time; CPU and wait are sums over the process's threads): the
// starved arm's own shape, a spin and many threads working on each system, a sleep, and the boundaries the shares draw.
TEST(Watchdog, AStallIsJudgedFromItsCpuTimeAndItsThreadsRunQueueWait) {
    using detail::judgeStall;
    using K = detail::StallKind;
    constexpr uint64_t s = 1'000'000'000, ms = 1'000'000;
    const uint64_t wall = 4 * s;
    // Linux-shaped (schedstat's run delay is wait alone).
    EXPECT_EQ(judgeStall(wall, 4 * s, 12 * s), K::Starved) << "four spinners on one CPU: each 1/4 running, 3/4 waiting";
    EXPECT_EQ(judgeStall(wall, 3980 * ms, 20 * ms), K::Working) << "a spin: CPU about the wall time, little delay";
    EXPECT_EQ(judgeStall(wall, 64 * s, 300 * ms), K::Working) << "sixteen spinners on sixteen free CPUs";
    EXPECT_EQ(judgeStall(wall, 19200 * ms, 12800 * ms), K::Working) << "eight threads on a busy host, each 60% running";
    EXPECT_EQ(judgeStall(wall, 16 * s, 16 * s), K::Starved) << "eight threads given half of what they wanted";
    // macOS-shaped (runnable time less CPU time: the report's readings).
    EXPECT_EQ(judgeStall(s, 943'700'000, 56'100'000), K::Working) << "a spin alone for 1 s";
    EXPECT_EQ(judgeStall(2 * s, 226 * ms, 4054 * ms), K::Starved) << "two spinners at a load of 261";
    EXPECT_EQ(judgeStall(s, 14'000, 500'000), K::Blocked) << "asleep for 1 s";
    // The boundaries: a quarter of a thread's worth wanted; half of it waiting.
    EXPECT_EQ(judgeStall(wall, s / 2, s / 2), K::Starved);
    EXPECT_EQ(judgeStall(wall, s / 2, s / 2 - 1), K::Blocked);
    EXPECT_EQ(judgeStall(wall, s, 0), K::Working);
    EXPECT_EQ(judgeStall(wall, 2 * s, 2 * s - 1), K::Working);
    EXPECT_EQ(judgeStall(wall, 10 * ms, s / 2), K::Blocked) << "waiting most of what it wanted, but wanting little";
    // No run-queue wait known: little CPU names neither; much CPU is still working.
    EXPECT_EQ(judgeStall(wall, 10 * ms, detail::kNoRunWait), K::LittleCpu);
    EXPECT_EQ(judgeStall(wall, 4 * s, detail::kNoRunWait), K::Working);
    EXPECT_EQ(judgeStall(0, 0, 0), K::LittleCpu) << "an interval of no length names nothing";
    EXPECT_EQ(judgeStall(0, s, 3 * s), K::LittleCpu);
    EXPECT_STREQ(detail::stallKindName(K::Working), "working");
    EXPECT_STREQ(detail::stallKindName(K::Starved), "starved");
    EXPECT_STREQ(detail::stallKindName(K::Blocked), "blocked");
    EXPECT_STREQ(detail::stallKindName(K::LittleCpu), "little CPU");
}

// Linux's figure as a watchdog reads it: each task's increase since the last read, so a thread that exits does not take
// back what it waited before (the plain sum would fall by 500 here).
TEST(Watchdog, AThreadThatExitsDoesNotTakeItsEarlierWaitBack) {
    detail::TaskWaits w;
    EXPECT_EQ(w.add({{1, 100}, {2, 500}}), 600u);
    EXPECT_EQ(w.add({{1, 150}}), 650u) << "2 exited";
    EXPECT_EQ(w.add({{1, 150}, {3, 20}}), 670u) << "3 is new: counted in full";
    EXPECT_EQ(w.add({{1, 140}, {3, 30}}), 680u) << "a figure that went down adds nothing";
    EXPECT_EQ(w.add({}), detail::kNoRunWait) << "nothing read";
    EXPECT_EQ(detail::TaskWaits().add({{9, 0}}), 0u) << "a zero figure is a figure: a task that never waited";
    // Availability: a delay of zero beside slices run is counted ("0 0 1", "303255 0 1" in fresh processes on
    // palladion-cpu); no slices, or no file read, is not.
    EXPECT_TRUE(detail::runDelayCounted(1, 1));
    EXPECT_FALSE(detail::runDelayCounted(3, 0));
    EXPECT_FALSE(detail::runDelayCounted(0, 0));
    // A real zero over a stall with little CPU names blocked, not little CPU.
    EXPECT_EQ(detail::judgeStall(1'000'000'000, 0, 0), detail::StallKind::Blocked);
}

// Linux's witness that run delay is counted, read inside this test process: each task's schedstat (on-CPU ns, run
// delay ns, timeslices run), the main task's and a thread's started just now. The kernel keeps the slice count and the
// delay together (kernel/sched/stats.h, sched_info_arrive, v6.8), so a delay of zero beside slices is a real zero.
// Where the kernel cannot count, the file is absent (v5.15 on: CONFIG_SCHED_INFO off) or reads "0 0 0" (v5.10:
// neither CONFIG_SCHEDSTATS nor delay accounting on), and no source is relied on.
#if defined(__linux__)
TEST(Watchdog, LinuxShowsItCountsRunDelayByItsOwnTasksSlices) {
    const auto read = [](const char* path) {
        char text[128] = {};
        FILE* f = std::fopen(path, "r");
        if (!f) return std::string("(none)");
        const bool got = std::fgets(text, sizeof text, f) != nullptr;
        std::fclose(f);
        std::string s = got ? text : "(empty)";
        if (!s.empty() && s.back() == '\n') s.pop_back();
        return s;
    };
    std::string fresh;
    std::thread([&] { fresh = read("/proc/thread-self/schedstat"); }).join();
    std::printf("[gpu] schedstat (on-CPU ns, run delay ns, slices) in this test: main task \"%s\", a fresh thread "
                "\"%s\"\n",
                read("/proc/thread-self/schedstat").c_str(), fresh.c_str());
    EXPECT_TRUE(detail::runWaitSource()) << "this kernel was not shown to count run delay: the slice counts read zero";
}
#endif

// macOS's run-queue wait from proc_pid_rusage: runnable time counts time on a core, so the wait is it less the CPU
// time. The probe's readings (MacBook, a real load of 16-24): a thread spinning alone for 1 s read 999.8 ms runnable
// and 943.7 ms of CPU; asleep for 1 s, 0.514 ms runnable and 0.014 ms of CPU. Taken as the wait, runnable time would
// call the spin starved.
TEST(Watchdog, MacOSsRunQueueWaitIsRunnableTimeLessCpuTime) {
    using detail::judgeStall;
    using K = detail::StallKind;
    constexpr uint64_t ms = 1'000'000, us = 1'000;
    const auto wait = [](uint64_t runnableNs, uint64_t cpuNs) {
        // In mach units of 125/3 ns (Apple silicon), from one read: what the figure moves by over the interval.
        const uint64_t a = detail::runWaitFromRusage(24, 24, 125, 3), b = detail::runWaitFromRusage(
                                                                         24 + runnableNs * 3 / 125, 24 + cpuNs * 3 / 125, 125, 3);
        return b - a;
    };
    const uint64_t spinWait = wait(999'800 * us, 943'700 * us);
    EXPECT_NEAR(double(spinWait), double(56'100 * us), double(us));
    EXPECT_EQ(judgeStall(1000 * ms, 943'700 * us, spinWait), K::Working);
    EXPECT_EQ(judgeStall(1000 * ms, 943'700 * us, 999'800 * us), K::Starved) << "runnable time taken as the wait";
    EXPECT_EQ(judgeStall(1000 * ms, 14 * us, wait(514 * us, 14 * us)), K::Blocked) << "asleep";
    // At start-up the CPU time leads: the figure is offset, not negative, and moves by the wait from there.
    const uint64_t early = detail::runWaitFromRusage(12, 53, 125, 3);  // 0.5 ms runnable, 2.2 ms of CPU
    EXPECT_NE(early, detail::kNoRunWait);
    EXPECT_LT(early, detail::kRunWaitOffset);
    EXPECT_EQ(detail::runWaitFromRusage(0, 53, 125, 3), detail::kNoRunWait) << "no runnable time reported";
}

// The bound a stall is given, from the figures over it: starved, four times the bound and then the same line; blocked,
// the bound; a run-queue wait that cannot be read, little CPU at the bound. The wait is read only while a stall runs.
TEST(Watchdog, AStarvedStallIsGivenFourTimesTheBoundAndABlockedOneEndsAtIt) {
    using detail::DeliveryWatch;
    static std::atomic<uint64_t> wait{0}, reads{0};
    const detail::RunWaitSource source = [] { return ++reads, wait.load(); };
    const auto t0 = DeliveryWatch::Clock::now();
    const auto at = [&](int ms) { return t0 + std::chrono::milliseconds(ms); };
    constexpr uint64_t msNs = 1'000'000;
    const auto bound = std::chrono::seconds(1);
    char line[1024] = {};
    // Each case: a second of steady delivery, then a stall in which the process uses `cpuPerS` of CPU and its threads
    // wait `waitPerS` to run, each per second (ms); the time it ends at, or -1.
    bool noSource = false;  // a host not shown to count
    const auto stall = [&](uint64_t cpuPerS, uint64_t waitPerS, int failFromMs = 1'000'000) {
        DeliveryWatch w(noSource ? detail::RunWaitSource{} : source);
        detail::DeliveryProgress p;
        uint64_t serial = 0;
        for (int ms = 0; ms <= 1000; ms += 250) {
            p.made = p.delivered = ++serial, ++p.count;
            EXPECT_FALSE(w.observe(p, serial, at(ms), line, sizeof line, "trace", bound, 0));
        }
        EXPECT_EQ(reads.load(), 0u) << "read while delivery moved";
        p.made = serial + 1;
        for (int ms = 0; ms <= 10'000; ms += 250) {
            wait = waitPerS == ~uint64_t(0) || ms >= failFromMs ? detail::kNoRunWait
                                                                : 1'000 * msNs + waitPerS * msNs * uint64_t(ms) / 1000;
            if (w.observe(p, serial, at(1250 + ms), line, sizeof line, "trace", bound, cpuPerS * msNs * uint64_t(ms) / 1000))
                return ms;
        }
        return -1;
    };
    EXPECT_EQ(stall(100, 900), 4000) << "starved: given four times the bound";
    EXPECT_NE(std::string(line).find("with no delivery progress for 4.0 s"), std::string::npos) << line;
    EXPECT_NE(std::string(line).find("bound 4 s, given to a starved process; the process used 0.4 s of CPU over the "
                                     "stall and its threads waited 3.4 s to run: starved): aborting"),
              std::string::npos)
        << line;
    EXPECT_GT(reads.load(), 0u);
    reads = 0;
    EXPECT_EQ(stall(0, 5), 1000) << "blocked: the bound";
    EXPECT_NE(std::string(line).find("bound 1 s; the process used 0.0 s of CPU over the stall and its threads waited "
                                     "0.0 s to run: blocked): aborting"),
              std::string::npos)
        << line;
    reads = 0;
    EXPECT_EQ(stall(1000, 10), 1000) << "working: the bound";
    EXPECT_NE(std::string(line).find(": working): aborting"), std::string::npos) << line;
    reads = 0;
    EXPECT_EQ(stall(0, ~uint64_t(0)), 1000) << "the wait cannot be read: little CPU, the bound";
    EXPECT_NE(std::string(line).find("and no run-queue wait known: little CPU): aborting"), std::string::npos) << line;
    // A host that cannot be shown to count (every slice count zero, or no task file: runDelayCounted false), so no
    // source: the same starved figures give little CPU at the bound, which is not lengthened.
    reads = 0;
    EXPECT_FALSE(detail::runDelayCounted(4, 0));
    noSource = true;
    EXPECT_EQ(stall(100, 900), 1000) << "no source: little CPU, the bound";
    noSource = false;
    EXPECT_NE(std::string(line).find("bound 1 s; the process used 0.1 s of CPU over the stall and no run-queue wait "
                                     "known: little CPU): aborting"),
              std::string::npos)
        << line;
    EXPECT_EQ(reads.load(), 0u) << "no source is read";
    // A stall that read starved at the bound, then a read that failed: the wait is unknown for the rest of the stall,
    // so little CPU, and the longer bound ends there.
    reads = 0;
    EXPECT_EQ(stall(100, 900, 1500), 1500) << "a failed read: no longer bound";
    EXPECT_NE(std::string(line).find("bound 1 s; the process used 0.1 s of CPU over the stall and no run-queue wait "
                                     "known: little CPU): aborting"),
              std::string::npos)
        << line;
}

TEST(Watchdog, ThePeriodicLineCountsDeliveryAndAnIdleDeviceStaysSilent) {
    using detail::DeliveryWatch;
    detail::DeliveryProgress p;
    DeliveryWatch w;
    const auto t0 = DeliveryWatch::Clock::now();
    const auto at = [&](int s) { return t0 + std::chrono::seconds(s); };
    char line[512] = {};
    EXPECT_FALSE(w.periodic(p, at(0), line, sizeof line, "vulkan"));
    EXPECT_FALSE(w.periodic(p, at(61), line, sizeof line, "vulkan")) << "idle: nothing made, nothing delivered";
    p.made = 12, p.delivered = 10, p.count = 10;
    EXPECT_FALSE(w.periodic(p, at(90), line, sizeof line, "vulkan")) << "a minute has not passed since the last";
    EXPECT_TRUE(w.periodic(p, at(122), line, sizeof line, "vulkan"));
    EXPECT_STREQ(line, "[gpu][vulkan] delivery: 10 delivered in the last 61.0 s, through serial 10; 2 outstanding\n");
    EXPECT_TRUE(w.periodic(p, at(183), line, sizeof line, "vulkan")) << "nothing delivered, and work outstanding";
    EXPECT_STREQ(line, "[gpu][vulkan] delivery: 0 delivered in the last 61.0 s, through serial 10; 2 outstanding\n");
    p.delivered = 12, p.count = 12;
    EXPECT_TRUE(w.periodic(p, at(244), line, sizeof line, "vulkan")) << "delivered since the last line";
    EXPECT_FALSE(w.periodic(p, at(305), line, sizeof line, "vulkan")) << "idle again: silent";
}

// The trace device's watchdog prints the periodic line only where PALLADION_GPU_DELIVERY_LINES=1 asks; prints it while
// the delivering thread is held inside the pump with the device's lock (the line takes no lock the completer or a
// submitter can hold); and prints nothing while the device is idle.
TEST(Watchdog, ThePeriodicLineIsAskedForTakesNoLayerLockAndIsSilentWhenIdle) {
    const auto run = [](bool asked, bool hold) {
        if (asked) setenv("PALLADION_GPU_DELIVERY_LINES", "1", 1);
        else unsetenv("PALLADION_GPU_DELIVERY_LINES");
        ::testing::internal::CaptureStderr();
        {
            DeviceOptions o;
            o.reclaimThread = false;
            auto t = TraceDevice::create(DeviceClass::VulkanCore, o);
            t->watchDelivery(std::chrono::seconds(20), std::chrono::milliseconds(200));
            Device& d = t->device();
            Builder b;
            b.compute({{b.scratch(), W, kStageCompute}});
            const PassGraph g = b.build();
            for (int i = 0; i < 3; ++i) {
                auto frame = d.admit(d.frameBudget(), d.need(g)).frame;
                auto r = d.record(frame, g);
                Fixture::recordAll(*r, g);
                const SegmentRef ref{r, 0};
                d.submit({&ref, 1});
            }
            std::thread completer;
            if (hold) {
                detail::coreOf(d).armPark(detail::Core::ParkPoint::Delivery);
                completer = std::thread([&t] { t->completeAll(); });  // held in the pump, under the device's lock
                EXPECT_TRUE(detail::coreOf(d).waitParked(detail::Core::ParkPoint::Delivery, 2000));
                std::this_thread::sleep_for(std::chrono::milliseconds(700));
                detail::coreOf(d).releasePark(detail::Core::ParkPoint::Delivery);
                completer.join();
            } else {
                t->completeAll();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(700));  // delivered: one line, then silence
        }
        unsetenv("PALLADION_GPU_DELIVERY_LINES");
        return ::testing::internal::GetCapturedStderr();
    };
    const std::string notAsked = run(false, false);
    EXPECT_EQ(notAsked.find("delivery:"), std::string::npos) << notAsked;
    const std::string held = run(true, true);
    EXPECT_NE(held.find("[gpu][trace] delivery: 0 delivered in the last 0."), std::string::npos) << held;
    EXPECT_NE(held.find("through serial 0; 3 outstanding"), std::string::npos) << held;
    EXPECT_NE(held.find("through serial 3; 0 outstanding"), std::string::npos) << held;
    // After the line that counted the deliveries, an idle device prints nothing more.
    const size_t last = held.rfind("delivery:");
    EXPECT_NE(held.substr(last).find("3 delivered"), std::string::npos) << held;
}

// An observer's stamps (EndStamps): a stamp never written, overwritten by a serial N later, or being written reads as
// none, never as a wrong time; a reader racing a writer over the same slots reads either the right time or none.
TEST(Watchdog, AnObserversStampIsRightOrNoneNeverAWrongTime) {
    detail::EndStamps<8> st;
    EXPECT_EQ(st.get(5), 0u) << "never written";
    st.put(5, 500);
    EXPECT_EQ(st.get(5), 500u);
    st.put(13, 1300);  // 8 later: the same slot
    EXPECT_EQ(st.get(5), 0u) << "overwritten";
    EXPECT_EQ(st.get(13), 1300u);
    // A writer that stamps every serial with ten times itself, and readers that must never see another value. A fresh
    // ring: the one above still holds 13's stamp of 1300, which a reader reaching 13 before the writer would read.
    detail::EndStamps<8> race;
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> wrong{0}, right{0}, at{0};
    std::atomic<int> started{0};
    // It starts once every reader has, and writes until the readers have read many stamps (bounded).
    std::thread writer([&] {
        while (started.load() < 3) std::this_thread::yield();
        for (uint64_t s = 1; s < 200000 || (right.load() < 1000 && s < 100000000); ++s) race.put(s, s * 10), at.store(s);
        stop = true;
    });
    // Each reader reads the serials just behind the writer (the slots it is overwriting), and some ahead of it.
    std::vector<std::thread> readers;
    for (int r = 0; r < 3; ++r)
        readers.emplace_back([&, r] {
            started++;
            for (uint64_t k = uint64_t(r); !stop.load(); ++k) {
                const uint64_t s = at.load() + 2 - k % 10;
                if (s == 0) continue;
                if (const uint64_t ns = race.get(s); ns) (ns == s * 10 ? right : wrong)++;
            }
        });
    writer.join();
    for (auto& t : readers) t.join();
    EXPECT_EQ(wrong.load(), 0u);
    EXPECT_GT(right.load(), 0u);
}

// ---- Admission, growth, release -------------------------------------------------------------------------------------

// needOf is what a frame holding only that graph reserves: slots of odd sizes take the memory they are given.
TEST(Budget, NeedOfIsEnoughForTheGraphWhateverItsSlotSizes) {
    Fixture f;
    Builder b;
    const uint32_t s1 = b.scratch(100), s2 = b.scratch(100), st1 = b.stream(10), st2 = b.stream(300), rb = b.readback(4);
    const uint32_t tx = b.texture(kTexStorage, Format::R8Unorm, 3, 5);
    b.compute({{st1, R, kStageCompute}, {st2, R, kStageCompute}, {s1, W, kStageCompute}, {s2, W, kStageCompute}});
    b.compute({{s1, R, kStageCompute}, {s2, R, kStageCompute}, {rb, W, kStageCompute}, {tx, W, kStageCompute}});
    const PassGraph g = b.build();
    Admission a = f.d().admit(f.d().frameBudget(), needOf(g, f.d().deviceClass()));
    ASSERT_TRUE(a.frame) << a.what;
    for (const SlotDecl& sd : g.slots)
        if (sd.memory == Memory::Stream) ASSERT_FALSE(a.frame->stream(sd.key, sd.bytes).bytes.empty());
    auto r = f.record(a.frame, g);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
}

// A graph's frame-local keys: unique, and none of them kWholeFrame, which a whole-frame growth reserves. Each refused by
// record, by name.
TEST(Budget, AFrameLocalSlotsKeyIsUniqueAndNeverTheWholeFrameKey) {
    Fixture f;
    auto frame = f.admit(16 * KiB);
    Builder b;
    const uint32_t s1 = b.scratch(256), s2 = b.scratch(256);
    b.compute({{s1, W, kStageCompute}, {s2, W, kStageCompute}});
    PassGraph same = b.build();
    same.slots[s2].key = same.slots[s1].key;
    auto r1 = f.d().record(frame, same);
    EXPECT_EQ(r1->state(), RecordingState::Refused);
    EXPECT_NE(r1->refusal().find("has a key another frame-local slot of the graph has"), std::string::npos)
        << r1->refusal();
    PassGraph whole = b.build();
    whole.slots[s1].key = kWholeFrame;
    auto r2 = f.d().record(frame, whole);
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("has the key kWholeFrame, reserved"), std::string::npos) << r2->refusal();
    // A whole-frame growth's refusal refuses no live recording's stream slot.
    EXPECT_EQ(frame->grow(kWholeFrame, uint64_t(1) << 40, nullptr), Grow::Refused);
}

// need counts a texture at no less than its bytes, whatever the backend's footprint says: need >= needOf part by part
// (fail-first: with the footprint scripted below the texels' bytes, need's textures fell under needOf's).
TEST(Budget, NeedIsNeverBelowNeedOfWhenADriversFootprintIsSmallerThanTheTexels) {
    Fixture f;
    Builder b;
    const uint32_t tx = b.texture(kTexStorage, Format::RGBA8Unorm, 64, 64);  // 16 KiB of texels
    b.compute({{tx, W, kStageCompute}});
    const PassGraph g = b.build();
    const Reservation of = needOf(g, f.d().deviceClass());
    EXPECT_EQ(f.d().need(g).textures, of.textures) << "the trace device's footprint is the texture's bytes";
    const auto scripted = [&](uint64_t bytes) {  // a device of its own: one keeps what it has placed
        Fixture other;
        other.t->scriptFootprint(bytes);
        return other.d().need(g);
    };
    const Reservation n = scripted(4 * KiB);
    EXPECT_GE(n.textures, of.textures);
    EXPECT_EQ(n.scratch, of.scratch);
    EXPECT_EQ(n.stream, of.stream);
    EXPECT_EQ(n.readback, of.readback);
    EXPECT_EQ(scripted(64 * KiB).textures, 64 * KiB) << "a larger footprint is counted whole";
}

// ---- The border no texture lies across (DeviceLimits::textureBorder) -------------------------------------------------

// Textures of these many KiB each in a graph of their own, each written once: one byte a texel, 1024 a row.
PassGraph texturesOf(const std::vector<uint64_t>& kib, uint64_t scratch = 0) {
    Builder b;
    for (uint64_t k : kib) b.compute({{b.texture(kTexStorage, Format::R8Unorm, 1024, uint32_t(k)), W, kStageCompute}});
    if (scratch) b.compute({{b.scratch(scratch), W, kStageCompute}});
    return b.build();
}
DeviceOptions bordered(uint64_t border, uint64_t budget = 256 * MiB) {
    DeviceOptions o;
    o.textureBorder = border;
    o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = budget;
    return o;
}
// The textures the device made, none across a multiple of `border`; how many arenas they are in.
size_t arenasClearOf(const TraceDevice& t, uint64_t border) {
    std::set<uint64_t> arenas;
    for (const TraceDevice::TexturePlace& p : t.texturePlaces()) {
        arenas.insert(p.arena);
        EXPECT_EQ(p.offset / border, (p.offset + p.bytes - 1) / border)
            << p.bytes << " bytes at " << p.offset << " lie across a multiple of " << border;
    }
    return arenas.size();
}

TEST(TextureBorder, APlaceMovesUpOnlyWhereItWouldLieAcross) {
    using detail::clearOfBorder;
    EXPECT_EQ(clearOfBorder(900, 500, 0), 900u) << "no border";
    EXPECT_EQ(clearOfBorder(0, 1000, 1000), 0u) << "as large as the border, at a multiple";
    EXPECT_EQ(clearOfBorder(500, 500, 1000), 500u) << "it ends at the multiple";
    EXPECT_EQ(clearOfBorder(501, 500, 1000), 1000u);
    EXPECT_EQ(clearOfBorder(1000, 1, 1000), 1000u);
    EXPECT_EQ(clearOfBorder(2300, 800, 1000), 3000u) << "the next multiple, wherever it is";
    EXPECT_EQ(clearOfBorder(0, 2500, 1000), 0u) << "larger than the border: at a multiple";
    EXPECT_EQ(clearOfBorder(1, 2500, 1000), 1000u);
    EXPECT_EQ(clearOfBorder(UINT64_MAX - 1, 100, uint64_t(1) << 32), UINT64_MAX) << "saturates";
}

// The two sum to 1.25 MiB, a size class, which leaves nothing for the 256 KiB that the second leaves free before the
// border: counted, one chunk holds both and the frame grows by nothing. A third that fits there costs nothing more.
TEST(TextureBorder, AnAdmissionCountsWhatABorderLeavesFree) {
    struct Case {
        std::vector<uint64_t> kib;
        uint64_t border, need;
    };
    for (const Case& c : {Case{{768, 512}, MiB, 1536 * KiB}, Case{{768, 512, 256}, MiB, 1536 * KiB},
                          Case{{768, 512}, 0, 1280 * KiB}, Case{{768, 256}, MiB, 1 * MiB}}) {
        Fixture f(DeviceClass::VulkanCore, bordered(c.border));
        const PassGraph g = texturesOf(c.kib);
        const Reservation need = f.d().need(g);
        EXPECT_EQ(need.textures, c.need);
        EXPECT_GE(need.textures, needOf(g, f.d().deviceClass()).textures);
        Admission a = f.d().admit(f.d().frameBudget(), need);
        ASSERT_TRUE(a.frame) << a.what;
        const uint64_t reserved = a.frame->reserved();
        EXPECT_EQ(a.frame->shortfall(g), 0u);
        auto r = f.record(a.frame, g);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        EXPECT_EQ(a.frame->reserved(), reserved) << "charged for a chunk more";
        EXPECT_EQ(a.frame->held(), need.textures) << "one chunk of its size class";
        EXPECT_EQ(arenasClearOf(*f.t, c.border ? c.border : uint64_t(1) << 40), 1u);
    }
}

// Other kinds have no border: their part is their sum, and a slot lies across one.
TEST(TextureBorder, OnlyTexturesAreHeldToIt) {
    Fixture f(DeviceClass::VulkanCore, bordered(64 * KiB));
    const PassGraph g = texturesOf({48, 48}, 300 * KiB);
    const Reservation need = f.d().need(g);
    EXPECT_EQ(need.scratch, 300 * KiB);
    EXPECT_EQ(need.textures, 112 * KiB);
    Admission a = f.d().admit(f.d().frameBudget(), need);
    ASSERT_TRUE(a.frame) << a.what;
    auto r = f.record(a.frame, g);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(arenasClearOf(*f.t, 64 * KiB), 1u);
}

// Over drawn graphs: a frame admitted for one records it in one chunk; a second graph beside it, live, is granted its
// dry run's shortfall and then records with no charge beyond the grant, so the dry run placed as the record does; and
// no texture lies across a border.
TEST(TextureBorder, TheDryRunPlacesAsRecordDoes) {
    std::mt19937 rng(20251226);
    uint64_t moved = 0, grown = 0;
    for (int round = 0; round < 300; ++round) {
        const uint64_t border = (64 * KiB) << (rng() % 5);
        const auto draw = [&] {
            std::vector<uint64_t> kib(1 + rng() % 12);
            for (uint64_t& k : kib) k = 1 + rng() % (rng() % 3 ? border / KiB / 3 : border / KiB);
            return kib;
        };
        Fixture f(round % 2 ? DeviceClass::VulkanCore : DeviceClass::AppleTile, bordered(border));
        const PassGraph one = texturesOf(draw()), two = texturesOf(draw());
        const Reservation need = f.d().need(one);
        moved += need.textures > needOf(one, f.d().deviceClass()).textures;
        Admission a = f.d().admit(f.d().frameBudget(), need);
        ASSERT_TRUE(a.frame) << a.what;
        const uint64_t admitted = a.frame->reserved();
        EXPECT_EQ(a.frame->shortfall(one), 0u);
        auto r = f.record(a.frame, one);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        EXPECT_EQ(a.frame->reserved(), admitted);
        EXPECT_EQ(arenasClearOf(*f.t, border), 1u);
        const uint64_t more = a.frame->shortfall(two);
        ASSERT_EQ(a.frame->grow(two, nullptr), Grow::Granted);
        EXPECT_EQ(a.frame->reserved(), admitted + more);
        auto s = f.record(a.frame, two);
        ASSERT_EQ(s->state(), RecordingState::Recording) << s->refusal();
        EXPECT_EQ(a.frame->reserved(), admitted + more) << "the record was charged beyond its dry run";
        grown += more > 0;
        arenasClearOf(*f.t, border);
        if (HasFailure()) FAIL() << "round " << round << ", border " << border;
    }
    EXPECT_GT(moved, 50u);
    EXPECT_GT(grown, 50u);
}

TEST(TextureBorder, ATextureLargerThanItIsRefusedByName) {
    Fixture f(DeviceClass::VulkanCore, bordered(256 * KiB));
    const std::string named = "is larger than 262144, a border no texture may lie across";
    auto frame = f.admit(0, 0, 0, 4 * MiB);
    EXPECT_EQ(f.record(frame, texturesOf({256}))->state(), RecordingState::Recording) << "as large as the border";
    const PassGraph g = texturesOf({4, 257});
    auto r = f.d().record(frame, g);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("slot"), std::string::npos) << r->refusal();
    EXPECT_NE(r->refusal().find(named), std::string::npos) << r->refusal();
    EXPECT_EQ(frame->grow(g, nullptr), Grow::Refused);
    TextureDesc d;
    d.format = Format::R8Unorm, d.width = 1024, d.height = 257, d.usage = kTexSampled;
    auto range = f.d().allocateTexture(f.d().residentBudget(), d, "wide");
    EXPECT_EQ(range->state(), RangeState::Refused);
    EXPECT_TRUE(range->refused().never());
    EXPECT_NE(range->refusal().find(named), std::string::npos) << range->refusal();
    // Within it by its bytes, larger as the device places it: refused for good, not for want of room.
    f.t->scriptFootprint(257 * KiB);
    const PassGraph small = texturesOf({4});
    EXPECT_EQ(frame->grow(small, nullptr), Grow::Refused);
    r = f.d().record(frame, small);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_TRUE(r->refused().never());
    EXPECT_NE(r->refusal().find(named), std::string::npos) << r->refusal();
    d.height = 4;
    range = f.d().allocateTexture(f.d().residentBudget(), d, "padded");
    EXPECT_EQ(range->state(), RangeState::Refused);
    EXPECT_NE(range->refusal().find(named), std::string::npos) << range->refusal();
    auto product = f.d().product(f.d().derivedBudget(), {{SlotKind::Texture, 0, d, "t"}}, "padded");
    EXPECT_EQ(product->state(), ProductState::Refused);
    EXPECT_NE(product->refusal().find(named), std::string::npos) << product->refusal();
    f.t->scriptFootprint(0);
    EXPECT_EQ(f.d().allocateTexture(f.d().residentBudget(), d, "within")->state(), RangeState::Allocated);
}

TEST(TextureBorder, IsAPowerOfTwoOfAtLeast64KiB) {
    for (uint64_t b : {uint64_t(1), 32 * KiB, 96 * KiB, 3 * MiB})
        EXPECT_EQ(TraceDevice::create(DeviceClass::VulkanCore, bordered(b)), nullptr) << b;
    for (uint64_t b : {uint64_t(0), 64 * KiB, uint64_t(1) << 32}) {
        auto t = TraceDevice::create(DeviceClass::VulkanCore, bordered(b));
        ASSERT_TRUE(t) << b;
        EXPECT_EQ(t->device().facts().limits.textureBorder, b);
    }
    EXPECT_EQ(trace::factsFor(DeviceClass::VulkanCore).limits.textureBorder, 0u);
}

// The device refusing a frame's memory part-way: what was made for it goes back, a rollback (D12: its free is no room
// for it), retired, and the reclaim step frees it, once: the retire list's work, no pressure free (Reclaimed::pressure
// counts only qualifying frees: a driving need's, a lowered limit's, the device mark's idle memory). A wait while
// memory may come back (whenRoom then calls); never when nothing can.
TEST(Budget, ADeviceRefusingAFramesMemoryFreesWhatWasMadeOnceAndWaitsOnlyForWhatCanComeBack) {
    Fixture f;
    Reservation r;
    r.scratch = 4 * KiB, r.readback = 4 * KiB;
    const uint64_t before = f.t->liveAllocations();
    f.t->refuseAllocationsAfter(1);
    int recovery = 0;
    {
        // The first device refusal under no pressure gates the device and starts its cohort's recovery: a wait, which
        // the recovery calls once, when the chunk made for it (its own rollback, speculative) is freed and acknowledged.
        Admission a = f.d().admit(f.d().frameBudget(), r);
        EXPECT_FALSE(a.frame);
        ASSERT_TRUE(a.refused.waits()) << a.what;
        EXPECT_NE(a.what.find("the device refused"), std::string::npos) << a.what;
        f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++recovery; });
        EXPECT_EQ(recovery, 0) << "called before its own speculative chunk's free was acknowledged";
    }
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
    EXPECT_EQ(f.t->liveAllocations(), before + 1) << "nothing is freed on the admitting thread";
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(recovery, 1) << "the cohort's recovery did not call the refused call once";
    EXPECT_EQ(f.t->liveAllocations(), before);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().pressureFrees, 0u);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().idleFrees, 1u);
    EXPECT_EQ(f.t->badFrees(), 0u);
    {
        // Gated: a fresh gated entry the device refuses waits (a device refusal itself never answers Never) and hands
        // back its lineage; its ticket is called at once, nothing being able to come back (E6), and its retry presenting
        // the lineage, with nothing moved, gets the standing refusal: Never.
        Admission a = f.d().admit(f.d().frameBudget(), r);
        EXPECT_FALSE(a.frame);
        ASSERT_TRUE(a.refused.waits()) << a.what;
        ASSERT_TRUE(a.refused.lineage()) << "a refusal after a gated entry handed back no lineage";
        int called = 0;
        f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++called; });
        EXPECT_EQ(called, 1) << "nothing can come back, and the ticket was not called for its retry";
        Reservation retry = r;
        retry.retryOf = a.refused.lineage();
        a = f.d().admit(f.d().frameBudget(), retry);
        EXPECT_FALSE(a.frame);
        EXPECT_TRUE(a.refused.never()) << "gated, with nothing under the budget, and nothing idle, to come back: "
                                       << a.what;
    }
    EXPECT_EQ(f.t->liveAllocations(), before);
    // With a frame held, a wait, woken when that frame's memory returns.
    f.t->refuseAllocationsAfter(~uint64_t(0));
    auto held = f.admit(4 * KiB);
    f.t->refuseAllocationsAfter(0);
    Admission a = f.d().admit(f.d().frameBudget(), r);
    EXPECT_FALSE(a.frame);
    EXPECT_FALSE(a.refused.never());
    EXPECT_NE(a.what.find("the device refused"), std::string::npos) << a.what;
    bool room = false;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { room = true; });
    f.t->refuseAllocationsAfter(~uint64_t(0));
    held->release();
    held.reset();
    f.d().finished();  // a device call: deferred callbacks run
    EXPECT_TRUE(room);
    EXPECT_TRUE(f.d().admit(f.d().frameBudget(), r).frame);
}

// Two jobs' budgets under the frame budget: a device refusal on the empty one is a wait while the other holds a frame,
// and that frame's release wakes it.
TEST(Budget, ADeviceRefusalOnAnEmptyChildWaitsForASiblingsMemory) {
    Fixture f;
    Budget* a = f.d().frameBudget().child("a", 32 * KiB);
    Budget* b = f.d().frameBudget().child("b", 32 * KiB);
    Reservation r;
    r.scratch = 4 * KiB;
    Admission held = f.d().admit(*b, r);
    ASSERT_TRUE(held.frame) << held.what;
    f.t->refuseAllocationsAfter(0);
    Admission x = f.d().admit(*a, r);
    EXPECT_FALSE(x.frame);
    EXPECT_FALSE(x.refused.never()) << "the sibling's frame will finish and free device memory";
    EXPECT_NE(x.what.find("the device refused"), std::string::npos) << x.what;
    // The first device refusal under no pressure is its cohort's: the recovery calls it once (here at once: nothing
    // was being made). Its retry, gated, is the wait the sibling's memory answers.
    int recovery = 0;
    a->whenRoom(x.refused.ticket(), [&] { ++recovery; });
    EXPECT_EQ(recovery, 1) << "the first refusal's recovery did not call it once";
    x = f.d().admit(*a, r);
    ASSERT_FALSE(x.frame);
    EXPECT_FALSE(x.refused.never()) << "gated: the sibling's frame will finish and free device memory";
    bool room = false;
    a->whenRoom(x.refused.ticket(), [&] { room = true; });
    EXPECT_FALSE(room) << "nothing has come back yet";
    f.t->refuseAllocationsAfter(~uint64_t(0));
    held.frame->release();  // the frame finishes here, and its credit's callbacks run before release returns
    held.frame.reset();
    EXPECT_TRUE(room);
    EXPECT_TRUE(f.d().admit(*a, r).frame);
}

// The window between a refusal and the caller's whenRoom: a release that passes in it is not lost.
TEST(Budget, AReleaseBetweenARefusalAndWhenRoomIsNotLost) {
    Fixture f(DeviceClass::VulkanCore, units());
    Budget& b = f.d().frameBudget();
    Admission held = f.d().admit(b, {40 * kUnit, 0, 0, 0, {}});
    ASSERT_TRUE(held.frame);
    Admission x = f.d().admit(b, {40 * kUnit, 0, 0, 0, {}});
    ASSERT_FALSE(x.frame);
    ASSERT_FALSE(x.refused.never());
    // The only frame there is finishes before the caller registers: no later release will come.
    held.frame->release();
    held.frame.reset();
    bool room = false;
    b.whenRoom(x.refused.ticket(), [&] { room = true; });
    EXPECT_TRUE(room) << "the waiter sleeps on a release it missed";
    Admission again = f.d().admit(b, {40 * kUnit, 0, 0, 0, {}});
    EXPECT_TRUE(again.frame);
    // A registration with nothing missed waits for the next release.
    Admission y = f.d().admit(b, {40 * kUnit, 0, 0, 0, {}});
    ASSERT_FALSE(y.frame);
    bool later = false;
    b.whenRoom(y.refused.ticket(), [&] { later = true; });
    EXPECT_FALSE(later);
    again.frame->release();
    EXPECT_TRUE(later);
}

// A credit under one branch of the root wakes a waiter two levels down another branch (wakeAll's recursion): a device
// refusal on a grandchild waits for a release under the root's other child.
TEST(Budget, AReleaseUnderOneBranchWakesAWaiterOnAGrandchildOfTheOther) {
    Fixture f;
    Budget* jobs = f.d().frameBudget().child("jobs", 32 * KiB);
    Budget* job = jobs->child("job", 16 * KiB);
    Budget* other = f.d().frameBudget().child("other", 32 * KiB);
    Reservation r;
    r.scratch = 4 * KiB;
    Admission held = f.d().admit(*other, r);
    ASSERT_TRUE(held.frame) << held.what;
    f.t->refuseAllocationsAfter(0);
    Admission x = f.d().admit(*job, r);
    ASSERT_FALSE(x.frame);
    EXPECT_FALSE(x.refused.never()) << "the other branch's frame will free device memory";
    int recovery = 0;  // the first refusal's cohort recovery calls it once; its retry, gated, waits
    job->whenRoom(x.refused.ticket(), [&] { ++recovery; });
    EXPECT_EQ(recovery, 1);
    x = f.d().admit(*job, r);
    ASSERT_FALSE(x.frame);
    EXPECT_FALSE(x.refused.never()) << "gated: the other branch's frame will free device memory";
    bool room = false;
    job->whenRoom(x.refused.ticket(), [&] { room = true; });
    EXPECT_FALSE(room);
    f.t->refuseAllocationsAfter(~uint64_t(0));
    held.frame->release();
    held.frame.reset();
    EXPECT_TRUE(room) << "the grandchild's waiter was not woken";
    EXPECT_TRUE(f.d().admit(*job, r).frame);
}

// An admission that waits only for a surface its consumer holds is woken when the consumer releases it (no memory
// returns then: the frame that held it was credited before).
TEST(Budget, AnAdmissionWaitingForASurfaceIsWokenWhenItsConsumerReleasesIt) {
    Fixture f;
    auto s = f.t->surfaces(Format::R8Unorm, 16, 16, 1)[0];
    auto frame = f.admit(1 * KiB, 0, 0, 0, {s});
    Builder b;
    const uint32_t slot = b.surface(Format::R8Unorm, 16, 16);
    b.compute({{slot, W, kStageCompute}});
    b.handOff({slot});
    const PassGraph g = b.build();
    auto r = f.record(frame, g, Bindings{{{nullptr, 0, s, 0}}});
    ASSERT_NE(f.submitAll(r), 0u);
    f.t->completeAll();
    ASSERT_TRUE(s->give());
    frame->release();  // its memory returns now, before the next admission waits
    frame.reset();
    ASSERT_EQ(s->state(), SurfaceState::ConsumerHeld);
    const Reservation next{1 * KiB, 0, 0, 0, {s}};
    Admission x = f.d().admit(f.d().frameBudget(), next);
    ASSERT_FALSE(x.frame);
    ASSERT_FALSE(x.refused.never());
    bool room = false;
    f.d().frameBudget().whenRoom(x.refused.ticket(), [&] { room = true; });
    EXPECT_FALSE(room);
    EXPECT_TRUE(s->released());
    EXPECT_TRUE(room) << "the consumer's release woke nobody";
    EXPECT_TRUE(f.d().admit(f.d().frameBudget(), next).frame);
}

TEST(Budget, AdmissionReservesWaitsAndRefusesWhatCouldNeverFit) {
    Fixture f(DeviceClass::VulkanCore, units());
    Budget& b = f.d().frameBudget();
    auto a1 = f.d().admit(b, {40 * kUnit, 0, 0, 0, {}});
    ASSERT_TRUE(a1.frame);
    EXPECT_EQ(b.used(), 40 * kUnit);
    auto a2 = f.d().admit(b, {40 * kUnit, 0, 0, 0, {}});
    EXPECT_FALSE(a2.frame);
    EXPECT_FALSE(a2.refused.never()) << "wait";
    bool room = false;
    b.whenRoom(a2.refused.ticket(), [&] { room = true; });
    auto a3 = f.d().admit(b, {1024 * kUnit, 0, 0, 0, {}});
    EXPECT_TRUE(a3.refused.never());
    a1.frame->release();
    EXPECT_TRUE(room);
    EXPECT_EQ(b.used(), 0u);
    auto a4 = f.d().admit(b, {40 * kUnit, 0, 0, 0, {}});
    EXPECT_TRUE(a4.frame);
    // A child budget counts against its parent.
    Budget* job = b.child("job", 16 * kUnit);
    EXPECT_FALSE(f.d().admit(*job, {32 * kUnit, 0, 0, 0, {}}).frame);
    auto a5 = f.d().admit(*job, {16 * kUnit, 0, 0, 0, {}});
    EXPECT_TRUE(a5.frame);
    EXPECT_EQ(b.used(), 56 * kUnit);
    // A frame no one holds is released.
    a5.frame.reset();
    EXPECT_EQ(b.used(), 40 * kUnit);
}

TEST(Budget, AFramesMemoryReturnsWhenItIsReleasedAndItsLastRecordingIsDone) {
    Fixture f;
    Budget& b = f.d().frameBudget();
    auto frame = f.admit(8 * KiB);
    Builder g;
    const uint32_t s = g.scratch(4 * KiB);
    g.compute({{s, W, kStageCompute}});
    auto r = f.record(frame, g.build());
    f.submitAll(r);
    frame->release();
    EXPECT_EQ(b.used(), 8 * KiB) << "the recording is not done";
    EXPECT_EQ(f.t->framePool().idleChunks, 0u);
    f.t->completeAll();
    EXPECT_EQ(b.used(), 0u);
    EXPECT_EQ(f.t->framePool().idleChunks, f.t->framePool().chunks) << "its chunks went back to the frame pool";
    EXPECT_GT(f.t->framePool().idleChunks, 0u);
}

TEST(Budget, AGraphThatNeedsMoreThanItsFrameHoldsIsRefusedUntilTheFrameGrows) {
    Fixture f;
    auto frame = f.admit(1 * KiB);
    Builder g;
    const uint32_t s = g.scratch(4 * KiB);
    g.compute({{s, W, kStageCompute}});
    auto r = f.d().record(frame, g.build());
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("budget 'frame'"), std::string::npos) << r->refusal();
    EXPECT_EQ(frame->grow(0, 4 * KiB, {}), Grow::Granted);
    EXPECT_EQ(f.d().record(frame, g.build())->state(), RecordingState::Recording);
}

TEST(Budget, WaitingGrowthsAreServedOldestFirstAndACircleRefusesTheYoungest) {
    Fixture f(DeviceClass::VulkanCore, units());  // a frame budget of 64 units
    auto older = f.admit(30 * kUnit), younger = f.admit(30 * kUnit);
    std::vector<std::string> order;
    std::string refused;
    EXPECT_EQ(older->grow(1, 8 * kUnit, [&](bool ok, const std::string& why) {
                  order.push_back("older");
                  if (!ok) refused = why;
              }),
              Grow::Waiting);
    EXPECT_TRUE(order.empty());
    EXPECT_EQ(younger->grow(1, 8 * kUnit, [&](bool ok, const std::string& why) {
                  order.push_back(ok ? "younger" : "younger refused");
                  if (!ok) refused = why;
              }),
              Grow::Waiting);
    // Both hold memory and both wait: none can release. The youngest's growth is refused for good.
    EXPECT_EQ(order, (std::vector<std::string>{"younger refused"}));
    EXPECT_NE(refused.find("waits to grow"), std::string::npos) << refused;
    // Its owner drops that frame; the elder's growth is then granted.
    younger->release();
    EXPECT_EQ(order, (std::vector<std::string>{"younger refused", "older"}));
    EXPECT_EQ(older->reserved(), 38 * kUnit);
    // A growth larger than the budget could ever hold fails by name at once.
    EXPECT_EQ(older->grow(2, 128 * kUnit, {}), Grow::Refused);
}

// Growth order (gpu.h: a growth that waits is served before any new admission on its budget, the oldest frame's
// first): an older growth that does not fit is not overtaken by younger growths that arrive after it on a chain they
// share and would fit; each registers and waits. A non-waiting holder keeps the scope open (no stall, so no circle
// refusal); its release is the room, and the older growth is served first. Holds the model's mutation 56, which no
// finite world can show (the order guards against starvation under unbounded arrival).
TEST(Budget, AnOlderGrowthIsServedBeforeYoungerOnesThatArriveAfterItAndWouldFit) {
    Fixture f(DeviceClass::VulkanCore, units());  // a frame budget of 64 units
    auto older = f.admit(16 * kUnit), y1 = f.admit(8 * kUnit), y2 = f.admit(8 * kUnit);
    auto holder = f.admit(24 * kUnit);  // holds memory and never waits: the scope stays open
    ASSERT_TRUE(older && y1 && y2 && holder);
    ASSERT_EQ(f.d().frameBudget().used(), 56 * kUnit);
    std::vector<std::string> order;
    auto note = [&](const char* who) {
        return [&order, who](bool ok, const std::string&) { order.push_back(std::string(who) + (ok ? "" : " refused")); };
    };
    EXPECT_EQ(older->grow(1, 16 * kUnit, note("older")), Grow::Waiting);  // 8 units free: it does not fit
    EXPECT_EQ(y1->grow(1, 4 * kUnit, note("y1")), Grow::Waiting) << "a younger growth that fits overtook the older one";
    EXPECT_EQ(y2->grow(1, 4 * kUnit, note("y2")), Grow::Waiting) << "a younger growth that fits overtook the older one";
    EXPECT_TRUE(order.empty()) << "a growth was served or refused before room came";
    holder->release();  // the room
    ASSERT_FALSE(order.empty());
    EXPECT_EQ(order.front(), "older") << "a younger growth was served before the older one";
    EXPECT_EQ(order, (std::vector<std::string>{"older", "y1", "y2"}));
    older->release(), y1->release(), y2->release();
}

TEST(Budget, AWaitingGrowthIsServedBeforeANewAdmission) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto a = f.admit(30 * kUnit), b = f.admit(30 * kUnit);
    auto c = f.admit(2 * kUnit);
    ASSERT_TRUE(a && b && c);
    bool granted = false;
    EXPECT_EQ(a->grow(1, 6 * kUnit, [&](bool ok, const std::string&) { granted = ok; }), Grow::Waiting);
    c->release();  // 4 units free: not enough yet
    EXPECT_FALSE(granted);
    EXPECT_FALSE(f.d().admit(f.d().frameBudget(), {1 * kUnit, 0, 0, 0, {}}).frame) << "the growth goes first";
    b->release();
    EXPECT_TRUE(granted);
}

// A frame whose growth waits is held by nothing of the device's: when its handles go it goes, the growth is refused,
// and what it reserved comes back.
TEST(Budget, AFrameWhoseGrowthWaitsGoesWithItsHandles) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto b = f.admit(30 * kUnit);
    std::weak_ptr<Frame> gone;
    struct Seen {
        bool called = false, granted = true;
        std::string why;
    };
    auto seen = std::make_shared<Seen>();  // the closure owns what it writes: it may be delivered late
    {
        auto a = f.admit(30 * kUnit);
        gone = a;
        EXPECT_EQ(a->grow(1, 6 * kUnit,
                          [seen](bool ok, const std::string& w) {
                              seen->called = true, seen->granted = ok, seen->why = w;
                          }),
                  Grow::Waiting);
    }
    EXPECT_TRUE(gone.expired()) << "the waiting growth holds its frame";
    EXPECT_TRUE(f.d().admit(f.d().frameBudget(), {30 * kUnit, 0, 0, 0, {}}).frame)
        << "its reservation did not come back";
    // Its refusal is delivered by a call that runs callbacks (a destructor's wait for one).
    b->release();
    EXPECT_TRUE(seen->called);
    EXPECT_FALSE(seen->granted);
    EXPECT_NE(seen->why.find("released"), std::string::npos) << seen->why;
}

// ---- The frame pool (gpu.h, "Release") -------------------------------------------------------------------------------


// One frame of `scratch` and `readback` bytes: admitted, a graph writing both recorded and submitted. Its frame is
// released at once; its memory returns when the test completes its submission.
Serial frameOf(Fixture& f, uint64_t scratch, uint64_t readback = 0) {
    Reservation r;
    r.scratch = scratch, r.readback = readback;
    Admission a = f.d().admit(f.d().frameBudget(), r);
    EXPECT_TRUE(a.frame) << a.what;
    if (!a.frame) return 0;
    Builder b;
    const uint32_t s = b.scratch(scratch);
    if (readback) b.compute({{s, W, kStageCompute}, {b.readback(readback), W, kStageCompute}});
    else b.compute({{s, W, kStageCompute}});
    auto rec = f.record(a.frame, b.build());
    const Serial serial = f.submitAll(rec);
    a.frame->release();
    return serial;
}

// A growth in progress is room that can come back: on an empty pool whose bound holds one chunk, an admission that grows
// the pool (its chunk counted against the bound while it is made outside the lock) leaves a second one of the same size
// at the bound with nothing used, idle or freeing; that second one waits, and is not refused for good, since the frame
// the first one gets can give its chunk back. Its waiter for room is called as that frame goes, or at once if the device
// refuses the growth.
void admitBesideAGrowth(bool refuseTheGrowth) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    Reservation r;
    r.scratch = 64 * KiB;  // the whole pool
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission first;
    std::thread grower([&] { first = f.d().admit(f.d().frameBudget(), r); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    Admission second;
    bool called = false;
    if (parked) {
        second = f.d().admit(f.d().frameBudget(), r);
        if (!second.frame && !second.refused.never())
            f.d().frameBudget().whenRoom(second.refused.ticket(), [&] { called = true; });
        if (refuseTheGrowth) f.t->capMemory(f.t->liveBytes());
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    grower.join();
    ASSERT_TRUE(parked) << "the first admission did not grow the pool";
    EXPECT_FALSE(second.frame) << "two frames of the whole pool at once";
    EXPECT_FALSE(second.refused.never()) << "refused for good beside a growth that can come back: " << second.what;
    EXPECT_EQ(bool(first.frame), !refuseTheGrowth) << first.what;
    if (refuseTheGrowth) EXPECT_TRUE(called) << "a refused growth left a waiter for room waiting";
    if (first.frame) {
        first.frame->release();
        EXPECT_TRUE(called) << "the frame that took the grown chunk went, and the waiter was not called";
        const Admission retry = f.d().admit(f.d().frameBudget(), r);
        EXPECT_TRUE(retry.frame) << retry.what;
        if (retry.frame) retry.frame->release();
    }
}
TEST(FramePool, AnAdmissionBesideAGrowthWaitsAndIsCalledAsTheGrownFrameGoes) { admitBesideAGrowth(false); }
TEST(FramePool, AnAdmissionBesideARefusedGrowthIsCalledAsTheGrowthIsRefused) { admitBesideAGrowth(true); }

// A refused growth calls its own grower only through its cohort's recovery, once (gpu.h, "Room"): the first device
// refusal under no pressure gates the device and its recovery calls it; its retry, gated and refused again, waits for
// room that can come back (a frame holding memory) and is not called at once (it would retry and be refused again,
// without end), and is called as that frame goes.
TEST(FramePool, ARefusedGrowthCallsItsOwnWaiterOnlyByItsRecovery) {
    Fixture f;
    auto held = f.admit(8 * KiB);
    ASSERT_TRUE(held);
    f.t->capMemory(f.t->liveBytes());
    Reservation r;
    r.scratch = 32 * KiB;
    Admission a = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(a.frame);
    ASSERT_FALSE(a.refused.never()) << a.what;
    int recovery = 0;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++recovery; });
    EXPECT_EQ(recovery, 1) << "the first refusal's recovery did not call it once";
    a = f.d().admit(f.d().frameBudget(), r);  // its retry, gated
    ASSERT_FALSE(a.frame);
    ASSERT_FALSE(a.refused.never()) << a.what;
    int calls = 0;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++calls; });
    EXPECT_EQ(calls, 0) << "the refused grower's gated retry called its waiter";
    held->release();
    EXPECT_EQ(calls, 1) << "the frame holding memory went, and the waiter was not called";
    EXPECT_EQ(recovery, 1);
}

// A growth refused outside the lock, beside which another admission was told to wait, calls that admission (its
// rollback is a marked change) and its own grower only through its cohort's recovery, once (P1, the pressure world):
// the grower's gated retry is not called at once, with nothing returned to it.
TEST(FramePool, ARefusedGrowthCallsTheAdmissionBesideItAndItsGrowerOnlyByItsRecovery) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission grown;
    std::thread grower([&] {
        Reservation r;
        r.scratch = 56 * kUnit;
        grown = f.d().admit(f.d().frameBudget(), r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    Admission beside;
    int besideCalls = 0;
    if (parked) {
        Reservation r;
        r.scratch = 16 * kUnit;  // at the bound beside the growth: told to wait
        beside = f.d().admit(f.d().frameBudget(), r);
        if (!beside.frame && !beside.refused.never()) f.d().frameBudget().whenRoom(beside.refused.ticket(), [&] { ++besideCalls; });
        f.t->capMemory(f.t->liveBytes());  // the held growth is refused
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    grower.join();
    ASSERT_TRUE(parked) << "the first admission did not grow the pool";
    ASSERT_FALSE(grown.frame);
    ASSERT_FALSE(beside.frame || beside.refused.never()) << beside.what;
    EXPECT_EQ(besideCalls, 1) << "the admission told to wait beside the refused growth was not called";
    int growerCalls = 0;
    if (!grown.refused.never()) f.d().frameBudget().whenRoom(grown.refused.ticket(), [&] { ++growerCalls; });
    EXPECT_EQ(growerCalls, 1) << "the refused grower's cohort recovery did not call it once";
    // The grower's retry, gated (its first refusal made no gated entry, so it presents no lineage): a fresh gated entry
    // the device refuses, a Wait with a new lineage. Nothing returned to it and nothing can come back (E6): its ticket
    // is called at once, for the retry that presents the lineage, which gets the standing refusal (Never).
    Reservation r;
    r.scratch = 56 * kUnit;
    r.retryOf = grown.refused.lineage();
    EXPECT_FALSE(r.retryOf) << "a refusal of a call that reserved in Normal handed back a lineage";
    const Admission retry = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(retry.frame);
    ASSERT_TRUE(retry.refused.waits()) << retry.what;
    int retryCalls = 0;
    f.d().frameBudget().whenRoom(retry.refused.ticket(), [&] { ++retryCalls; });
    EXPECT_EQ(retryCalls, 1) << "nothing can come back, and the gated retry's ticket was not called for its retry";
    r.retryOf = retry.refused.lineage();
    const Admission last = f.d().admit(f.d().frameBudget(), r);
    EXPECT_TRUE(last.refused.never()) << "the retry presenting its lineage, nothing moved: " << last.what;
    EXPECT_EQ(growerCalls, 1);
    f.t->capMemory(~uint64_t(0));
}

// A refused growth calls only the admissions told to wait after it began (the pressure world's S1, admit-held(C) cap
// admit(A) admit(B) admit(A) admit(B)): with C's growth held outside the lock, A's and B's own growths are refused by
// the device in turn and each is told to wait beside C's. Neither refusal is for the other's sake, so neither calls
// the other: otherwise each call is a retry that is refused and calls back, for as long as C's growth is held. C's
// refusal calls both.
TEST(FramePool, GrowthsRefusedBesideAHeldOneDoNotCallEachOther) {
    Fixture f(DeviceClass::VulkanCore, units());  // a frame budget of 64 units
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission c;
    std::thread grower([&] {
        Reservation r;
        r.scratch = 8 * kUnit;
        c = f.d().admit(f.d().frameBudget(), r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    int aCalls = 0, bCalls = 0;
    if (parked) {
        f.t->capMemory(f.t->liveBytes());
        for (int round = 0; round < 2; ++round)
            for (auto [bytes, calls] : {std::pair{56 * kUnit, &aCalls}, std::pair{16 * kUnit, &bCalls}}) {
                Reservation r;
                r.scratch = bytes;
                const Admission a = f.d().admit(f.d().frameBudget(), r);
                EXPECT_FALSE(a.frame);  // EXPECT: an ASSERT here would leave the held growth parked
                EXPECT_FALSE(a.refused.never()) << "refused for good beside a growth that can come back: " << a.what;
                if (!a.frame && !a.refused.never() && *calls == round) f.d().frameBudget().whenRoom(a.refused.ticket(), [calls] { ++*calls; });
            }
        EXPECT_EQ(aCalls, 0) << "a growth begun after A was told to wait, refused, called A";
        EXPECT_EQ(bCalls, 0) << "a growth begun after B was told to wait, refused, called B";
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    grower.join();
    ASSERT_TRUE(parked);
    EXPECT_FALSE(c.frame);
    EXPECT_EQ(aCalls, 1) << "C's refusal left A waiting";
    EXPECT_EQ(bCalls, 1) << "C's refusal left B waiting";
    f.t->capMemory(~uint64_t(0));
}

// The mark that an admission waited beside a growth goes with the growths it stood for: once the last one is made, a
// later grower's own refusal calls no one (its waiter waits for memory to come back).
TEST(FramePool, AGrowthMadeLeavesNoCallForALaterRefusal) {
    DeviceOptions o;
    o.budgets.frame = 128 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission first;
    std::thread grower([&] {
        Reservation r;
        r.scratch = 64 * KiB;
        first = f.d().admit(f.d().frameBudget(), r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    Admission beside;
    if (parked) {
        Reservation r;
        r.scratch = 128 * KiB;  // at the bound beside the growth: told to wait
        beside = f.d().admit(f.d().frameBudget(), r);
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    grower.join();
    ASSERT_TRUE(parked);
    ASSERT_TRUE(first.frame) << first.what;
    EXPECT_FALSE(beside.frame || beside.refused.never()) << beside.what;
    f.t->capMemory(f.t->liveBytes());
    Reservation r;
    r.scratch = 32 * KiB;
    Admission later = f.d().admit(f.d().frameBudget(), r);  // grows, and the device refuses
    ASSERT_FALSE(later.frame);
    ASSERT_FALSE(later.refused.never()) << later.what;
    int recovery = 0;  // the first device refusal under no pressure: its cohort's recovery calls it once
    f.d().frameBudget().whenRoom(later.refused.ticket(), [&] { ++recovery; });
    EXPECT_EQ(recovery, 1);
    later = f.d().admit(f.d().frameBudget(), r);  // its retry, gated
    ASSERT_FALSE(later.frame);
    ASSERT_FALSE(later.refused.never()) << later.what;
    int calls = 0;
    f.d().frameBudget().whenRoom(later.refused.ticket(), [&] { ++calls; });
    EXPECT_EQ(calls, 0) << "a refusal called a waiter for a growth already made";
    first.frame->release();
    EXPECT_EQ(calls, 1);
}

// An admission at the pool's bound whose request retiring idle could fit schedules exactly its shortfall and holds
// nothing (gpu.h, "Release", "Room"): a 1 MiB root with its 1 MiB scratch chunk idle, and a request of 512 KiB scratch
// and 512 KiB readback, which the idle chunk serves neither exactly nor (with a fresh readback) as a loan within the
// bound. Its batch sends the chunk to its free below the floor the idle point keeps; the reclaim step frees it, which
// calls the waiter, and the retry is admitted.
TEST(FramePool, AnAdmissionAtTheBoundSchedulesItsShortfallAndIsCalled) {
    DeviceOptions o;
    o.budgets.frame = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto whole = f.admit(1 * MiB);
    ASSERT_TRUE(whole);
    whole->release();  // its 1 MiB scratch chunk is idle
    Reservation r;
    r.scratch = 512 * KiB, r.readback = 512 * KiB;
    const Admission a = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(a.frame);
    ASSERT_FALSE(a.refused.never()) << a.what;
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 1 * MiB) << "its batch did not start";
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).growing, 0u) << "a waiting call holds a reservation";
    bool called = false;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { called = true; });
    ASSERT_FALSE(called);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_TRUE(called) << "the completed free did not call the waiter";
    const Admission retry = f.d().admit(f.d().frameBudget(), r);
    EXPECT_TRUE(retry.frame) << retry.what;
    if (retry.frame) retry.frame->release();
}

// The frame loop's smallest world (`pool-loan-cycle`): a frame budget of 4 MiB, under the 16 MiB idle floor. One 4 MiB
// frame goes through, leaving its chunk idle. An attempt admits a 1 MiB producer, which is lent the idle 4 MiB chunk at
// the bound, and a 1 MiB reader, which waits at the bound with nothing idle (the lent chunk is no idle chunk: nothing
// to retire, no batch). The owner unwinds the attempt (the producer released: the chunk idle again) and reclaims at
// that idle point, which keeps it under the floor. The producer, replayed first after its sibling's refusal, asks with
// Reservation::noLoan: its batch retires the 4 MiB chunk, and after a reclaim both units are admitted on fresh
// chunks and the round submits. (Replayed without the form, it is lent the chunk again: ALoanReplayedFirst... below.)
TEST(FramePool, TheLoopsSmallestWorldSubmitsAfterOneUnwind) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    ASSERT_EQ(f.t->framePool().idleBytes, 4 * MiB);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "product"}}, "product");
    ASSERT_EQ(p->state(), ProductState::Empty);
    Reservation unit;
    unit.scratch = 1 * MiB;
    Admission producer = f.d().admit(f.d().frameBudget(), unit);
    ASSERT_TRUE(producer.frame) << producer.what;
    EXPECT_EQ(producer.frame->held(), 4 * MiB) << "the producer was to be lent the idle chunk";
    Admission reader = f.d().admit(f.d().frameBudget(), unit);
    ASSERT_FALSE(reader.frame || reader.refused.never()) << reader.what;
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 0u) << "a batch with nothing idle";
    // The unwind: the producer goes unsubmitted; its chunk goes idle, and the idle point keeps it under the floor.
    producer.frame->release();
    producer.frame.reset();
    const Reclaimed kept = f.d().reclaim();
    ASSERT_TRUE(kept);
    EXPECT_EQ(kept.freed(), 0u);
    EXPECT_EQ(f.t->framePool().idleBytes, 4 * MiB);
    // The replay, the producer first, with the no-loan form: its batch.
    Reservation cold = unit;
    cold.noLoan = true;
    producer = f.d().admit(f.d().frameBudget(), cold);
    ASSERT_FALSE(producer.frame || producer.refused.never()) << producer.what;
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 4 * MiB);
    const Reclaimed at = f.d().reclaim();
    ASSERT_TRUE(at);
    EXPECT_TRUE(at.pressure) << "the batch's free";
    EXPECT_EQ(at.frameBytes[size_t(FrameKind::Scratch)], 4 * MiB);
    EXPECT_EQ(at.frameChunks, 1u);
    producer = f.d().admit(f.d().frameBudget(), cold);
    ASSERT_TRUE(producer.frame) << producer.what;
    Builder pb;
    pb.compute({{pb.product(true), W, kStageCompute}, {pb.scratch(1 * MiB), W, kStageCompute}});
    auto made = f.record(producer.frame, pb.build(), Bindings{{{p, 0, nullptr, 0}}});
    ASSERT_EQ(made->state(), RecordingState::Recording) << made->refusal();
    reader = f.d().admit(f.d().frameBudget(), unit);
    ASSERT_TRUE(reader.frame) << reader.what;
    Builder rb;
    rb.compute({{rb.product(false), R, kStageCompute}, {rb.scratch(1 * MiB), W, kStageCompute}});
    auto read = f.record(reader.frame, rb.build(), Bindings{{{p, 0, nullptr, 0}}});
    ASSERT_EQ(read->state(), RecordingState::Recording) << read->refusal();
    const Serial produced = f.submitAll(made), readAt = f.submitAll(read);
    ASSERT_NE(produced, 0u) << made->refusal();
    ASSERT_NE(readAt, 0u) << read->refusal();
    producer.frame->release();
    reader.frame->release();
    f.t->completeAll();
    EXPECT_EQ(f.d().wait(produced).outcome, Outcome::Completed);
    EXPECT_EQ(f.d().wait(readAt).outcome, Outcome::Completed);
    EXPECT_EQ(f.t->framePool().bytes, 2 * MiB) << "the round's two 1 MiB chunks, made after the 4 MiB one was freed";
}

// Loans are decided over the whole request (needplan::decide): a 3 MiB root with an idle 2 MiB scratch chunk, and a
// request of 1 MiB scratch + 1 MiB stream. Fresh first, the scratch part would take 1 MiB and leave no room for the
// stream part (2 + 1 + 1 > 3); the combination that borrows the idle scratch chunk for the scratch part fits
// (2 + 1 <= 3), and the request is admitted at once, lent.
TEST(FramePool, AWholeRequestLoanFitsWhereFreshFirstWouldNot) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    {
        auto two = f.admit(2 * MiB);
        ASSERT_TRUE(two);
        two->release();
    }
    Reservation r;
    r.scratch = 1 * MiB, r.stream = 1 * MiB;
    const Admission a = f.d().admit(f.d().frameBudget(), r);
    ASSERT_TRUE(a.frame) << a.what;
    EXPECT_EQ(a.frame->held(), 3 * MiB) << "the 2 MiB scratch chunk lent, the stream chunk fresh";
    EXPECT_EQ(a.frame->reserved(), 2 * MiB);
    EXPECT_EQ(f.t->framePool().made, 2u);
    a.frame->release();
    // With Reservation::noLoan the same request has no combination that fits: its batch retires the scratch chunk.
    Reservation cold = r;
    cold.noLoan = true;
    Admission b = f.d().admit(f.d().frameBudget(), cold);
    ASSERT_FALSE(b.frame || b.refused.never()) << b.what;
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 2 * MiB);
    f.d().reclaim();
    b = f.d().admit(f.d().frameBudget(), cold);
    ASSERT_TRUE(b.frame) << b.what;
    EXPECT_EQ(b.frame->held(), b.frame->reserved());
    b.frame->release();
}

// A frame lent a larger idle chunk at the bound holds more than its charge (Frame::held against reserved()).
TEST(FramePool, AFrameLentALargerChunkHoldsMoreThanItsCharge) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto whole = f.admit(4 * MiB);
    EXPECT_EQ(whole->held(), 4 * MiB);
    EXPECT_EQ(whole->reserved(), 4 * MiB);
    whole->release();
    whole.reset();
    auto lent = f.admit(1 * MiB);
    ASSERT_TRUE(lent);
    EXPECT_EQ(lent->reserved(), 1 * MiB);
    EXPECT_EQ(lent->held(), 4 * MiB) << "the idle 4 MiB chunk, lent at the bound";
    lent->release();
    EXPECT_EQ(lent->held(), 0u) << "a finished frame holds no chunk";
}

// No stale pressure: a batch is one call's, scheduled once. A steady loop after the request it served reuses its
// chunks with no pressure step, the pool stable.
TEST(FramePool, AServedBatchLeavesNoPressureAndTheLoopIsSteadyAfter) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_NE(frameOf(f, 8 * MiB), 0u);
    f.t->completeAll();
    auto a = f.admit(1 * MiB);  // lent the idle 8 MiB chunk: the pool at its bound, the budget with room
    ASSERT_TRUE(a);
    Reservation two;
    two.scratch = 2 * MiB, two.noLoan = true;
    Admission c = f.d().admit(f.d().frameBudget(), two);
    ASSERT_FALSE(c.frame || c.refused.never()) << c.what;  // at the bound with nothing idle: no batch
    a->release();
    c = f.d().admit(f.d().frameBudget(), two);  // its retry: the 8 MiB chunk is its shortfall's batch
    ASSERT_FALSE(c.frame || c.refused.never()) << c.what;
    const Reclaimed freed = f.d().reclaim();
    EXPECT_TRUE(freed.pressure);
    EXPECT_EQ(freed.frameBytes[size_t(FrameKind::Scratch)], 8 * MiB);
    c = f.d().admit(f.d().frameBudget(), two);  // the room came back: served
    ASSERT_TRUE(c.frame) << c.what;
    c.frame->release();
    a.reset(), c.frame.reset();
    const uint64_t pressureFrees = detail::coreOf(f.d()).reclaimStats().pressureFrees;
    int pressureSteps = 0;
    uint64_t made = 0, freedChunks = 0;
    for (int i = 0; i < 60; ++i) {
        ASSERT_NE(frameOf(f, 4 * MiB), 0u);
        f.t->completeAll();
        const Reclaimed r = f.d().reclaim();
        ASSERT_TRUE(r);
        pressureSteps += r.pressure;
        if (i == 0) made = f.t->framePool().made, freedChunks = f.t->framePool().freed;
    }
    EXPECT_EQ(pressureSteps, 0);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().pressureFrees, pressureFrees);
    EXPECT_EQ(f.t->framePool().made, made) << "the loop made chunks after its first frame";
    EXPECT_EQ(f.t->framePool().freed, freedChunks) << "the loop freed chunks";
    EXPECT_EQ(f.t->framePool().bytes, 6 * MiB) << "c's 2 MiB chunk and the loop's 4 MiB one, under the floor";
}

// Each figure of Reclaimed counts what this call freed, under its own name: frame-pool chunks by kind (a free of one
// kind never under another), staging, kept ranges, retired memory. A frame's chunk going back to its pool is none.
TEST(FramePool, ReclaimedCountsEachFreeUnderItsOwnKind) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.budgets.resident = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    // Idle staging: a copy's staging memory goes back to the staging pool when the copy completes.
    auto range = f.d().allocate(f.d().residentBudget(), 4 * KiB, "staged");
    ASSERT_TRUE(f.d().stage(range)->commit());
    f.d().flushUploads();
    f.t->completeAll();
    const uint64_t staging = detail::coreOf(f.d()).reclaimStats().stagingIdleBytes;
    ASSERT_GT(staging, 0u);
    // A kept range and a retired texture: let go while a frame is in flight (not freed at once).
    auto holder = f.admit(0, 4 * KiB);
    ASSERT_TRUE(holder);
    f.d().allocate(f.d().residentBudget(), 8 * KiB, "kept").reset();
    TextureDesc td;
    td.format = Format::RGBA8Unorm, td.width = td.height = 32, td.usage = kTexSampled;
    auto tex = f.d().allocateTexture(f.d().residentBudget(), td, "retired");
    ASSERT_EQ(tex->state(), RangeState::Allocated);
    tex.reset();
    holder->release();
    holder.reset();
    // Frame chunks of every kind, idle: their going back to the pool is no reclaim's.
    auto whole = f.admit(1 * MiB, 2 * MiB, 3 * MiB, 4 * MiB);
    ASSERT_TRUE(whole);
    whole->release();
    whole.reset();
    // A lowered limit puts the frame root's pool over it: its idle chunks go, whatever the floor; staging and kept ranges
    // are no pool's and stay under the floor; what was retired is freed.
    f.d().frameBudget().setLimit(1 * KiB);
    const Reclaimed r = f.d().reclaim();
    ASSERT_TRUE(r);
    EXPECT_TRUE(r.pressure);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Scratch)], 1 * MiB);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Stream)], 2 * MiB + 4 * KiB);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Readback)], 3 * MiB);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Textures)], 4 * MiB);
    EXPECT_EQ(r.frameChunks, 5u);
    EXPECT_EQ(r.stagingBytes, 0u);
    EXPECT_EQ(r.keptBytes, 0u);
    EXPECT_GT(r.retiredBytes, 0u) << "the texture let go on a frame's path";
    for (uint64_t b : r.deferredBytes) EXPECT_EQ(b, 0u) << "the trace device releases at once";
    EXPECT_EQ(r.freed(), 10 * MiB + 4 * KiB + r.retiredBytes);
    EXPECT_EQ(f.t->framePool().bytes, 0u);
    f.d().frameBudget().setLimit(64 * MiB);
    // The device refusing memory marks pressure everywhere: the idle staging and the kept range go too.
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(f.d().residentBudget(), 16 * KiB, "refused")->state(), RangeState::Refused);
    f.t->refuseAllocationsAfter(~uint64_t(0));
    const Reclaimed s = f.d().reclaim();
    ASSERT_TRUE(s);
    EXPECT_TRUE(s.pressure);
    for (uint64_t b : s.frameBytes) EXPECT_EQ(b, 0u);
    EXPECT_EQ(s.frameChunks, 0u);
    EXPECT_EQ(s.stagingBytes, staging);
    EXPECT_EQ(s.keptBytes, 8 * KiB);
    EXPECT_EQ(s.retiredBytes, 0u);
    EXPECT_EQ(s.freed(), staging + 8 * KiB);
    for (uint64_t b : s.deferredBytes) EXPECT_EQ(b, 0u);
    // Nothing left: a step frees nothing, and says so.
    const Reclaimed n = f.d().reclaim();
    EXPECT_TRUE(n);
    EXPECT_FALSE(n.pressure);
    EXPECT_EQ(n.freed(), 0u);
}

// Reclaimed's bool is today's: whether the call was allowed. An `if` reads it; a conversion that is not asked for
// does not compile. Refused on a frame-path thread, it is not allowed and does nothing.
static_assert(!std::is_convertible_v<Reclaimed, bool>, "Reclaimed converts to bool only where asked");
static_assert(std::is_constructible_v<bool, Reclaimed>, "if (d.reclaim()) still reads");
TEST(FramePool, AReclaimRefusedOnTheFramePathIsNotAllowedAndFreesNothing) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto whole = f.admit(4 * MiB);
    whole->release();
    whole.reset();
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto frame = f.admit(4 * KiB);
    ASSERT_TRUE(frame);
    f.d().frameBudget().setLimit(1 * KiB);  // pressure: a step would free the idle chunk
    auto rec = f.record(frame, b.build());
    ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    Reclaimed inside;
    inside.allowed = true;
    rec->onSegment([&](SegmentEvent&) { inside = f.d().reclaim(); });
    f.submitAll(rec);
    frame->release();
    f.t->completeAll();
    EXPECT_FALSE(inside.allowed);
    EXPECT_FALSE(inside);
    EXPECT_EQ(inside.freed(), 0u);
    EXPECT_FALSE(inside.pressure);
    if (const Reclaimed r = f.d().reclaim())
        EXPECT_GT(r.freed(), 0u) << "the owner's own call frees what the hook's did not";
    else ADD_FAILURE() << "a reclaim on the owner's thread was not allowed";
    f.d().frameBudget().setLimit(64 * MiB);
}

// A refusal at the pool's bound opens a need on each path that meets the bound: an admission, a record-time placement,
// and a growth whose bytes do not fit under the bound. Each comes with nothing idle under the root, so a reclaim then
// frees nothing and is no pressure step; the need stays open while its owner lives, and a chunk let go under the root
// (below the 16 MiB floor) that serves it not goes to its free, which the next step completes. With no need the floor
// keeps that chunk.
namespace {
// A waiter retires nothing (gpu.h, "Release", "Room"): with nothing idle a reclaim frees nothing; once `letGo` leaves
// a chunk idle, still nothing until `retry` (the waiter's retry, called by the marked change) schedules its batch,
// whose free the next reclaim makes, a pressure step.
void expectBatchOnRetry(Fixture& f, const std::function<void()>& letGo, const std::function<void()>& retry,
                        uint64_t idleBytes, FrameKind kind, const char* path) {
    SCOPED_TRACE(path);
    const Reclaimed none = f.d().reclaim();
    EXPECT_TRUE(none);
    EXPECT_FALSE(none.pressure) << "nothing idle: no pressure step";
    EXPECT_EQ(none.freed(), 0u);
    letGo();
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 0u) << "a waiter retired a chunk";
    retry();
    const Reclaimed r = f.d().reclaim();
    EXPECT_TRUE(r.pressure) << "the retry's batch";
    EXPECT_EQ(r.frameBytes[size_t(kind)], idleBytes);
    EXPECT_EQ(r.frameChunks, 1u);
}
}  // namespace

TEST(FramePool, AnAdmissionRefusedAtTheBoundWithNothingIdleBatchesOnItsRetry) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    auto whole = f.admit(2 * MiB);  // lent the idle 4 MiB chunk: the pool at its bound, the budget with room
    ASSERT_TRUE(whole);
    Reservation r;
    r.scratch = 1 * MiB, r.noLoan = true;
    const Admission a = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(a.frame || a.refused.never()) << a.what;
    EXPECT_NE(a.what.find("at its bound"), std::string::npos) << a.what;
    bool called = false;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { called = true; });
    expectBatchOnRetry(
        f,
        [&] {
            whole->release();
            EXPECT_TRUE(called) << "the release did not call the waiter";
        },
        [&] {
            const Admission b = f.d().admit(f.d().frameBudget(), r);
            EXPECT_FALSE(b.frame || b.refused.never()) << b.what;
        },
        4 * MiB, FrameKind::Scratch, "admission");
}

// A placement routes through the same decision as a one-part request (gpu.h, "Release", "Room"): a 4 MiB root holds a
// 2 MiB scratch frame and an idle 2 MiB stream chunk; a recording on the frame whose readback slot needs a new 1 MiB
// arena is refused at the bound, and the refusal schedules its shortfall (the stream chunk); after the reclaim the
// same recording places.
TEST(FramePool, APlacementRefusedAtTheBoundSchedulesItsShortfall) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    {
        auto st = f.admit(0, 2 * MiB);
        ASSERT_TRUE(st);
        st->release();
    }
    auto frame = f.admit(2 * MiB);
    ASSERT_TRUE(frame);
    ASSERT_EQ(f.t->framePool().idleBytes, 2 * MiB);
    Builder b;
    b.compute({{b.scratch(1 * MiB), W, kStageCompute}, {b.readback(1 * MiB), W, kStageCompute}});
    const PassGraph g = b.build();
    auto rec = f.d().record(frame, g);
    ASSERT_EQ(rec->state(), RecordingState::Refused);
    EXPECT_EQ(rec->refusalKind(), RefusalKind::Physical) << rec->refusal();
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 2 * MiB) << "the placement's batch";
    rec.reset();
    const Reclaimed r = f.d().reclaim();
    EXPECT_TRUE(r.pressure);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Stream)], 2 * MiB);
    rec = f.d().record(frame, g);
    EXPECT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    rec.reset();
    frame->release();
}

// A growth grants credit, not placement (gpu.h, "Release", "Room"): one that waits past the pool's bound retires
// nothing, and once granted the pool keeps its idle chunk under the floor.
TEST(FramePool, AGrowthThatWaitsPastTheBoundRetiresNothing) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    // Two 4 MiB chunks idle, one of each kind; two frames under a 2 MiB child are each lent one: nothing idle.
    {
        auto first = f.admit(4 * MiB, 0, 4 * MiB);
        first->release();
    }
    Budget* child = f.d().frameBudget().child("child", 2 * MiB);
    Reservation r1, r2;
    r1.scratch = 512 * KiB, r2.readback = 1 * MiB;
    Admission one = f.d().admit(*child, r1), two = f.d().admit(*child, r2);
    ASSERT_TRUE(one.frame && two.frame) << one.what << two.what;
    ASSERT_EQ(f.t->framePool().idleChunks, 0u);
    bool granted = false;
    EXPECT_EQ(two.frame->grow(kWholeFrame, 768 * KiB, [&](bool g, const std::string&) { granted = g; }), Grow::Waiting);
    one.frame->release();
    EXPECT_TRUE(granted) << "the release gave the child room";
    const Reclaimed r = f.d().reclaim();
    EXPECT_FALSE(r.pressure) << "a growth retired a chunk";
    EXPECT_EQ(r.freed(), 0u);
    EXPECT_EQ(f.t->framePool().idleBytes, 4 * MiB);
    two.frame->release();
}

// A staged copy refused by the resident budget's limit opens no need: idle chunks are not in Budget::used(), so no
// reclaim could change that answer (its wait is on the credit its ticket names). The root's idle chunk then stays
// under the floor.
TEST(FramePool, AStagedCopyRefusedByTheResidentBudgetOpensNoNeed) {
    Fixture f;  // a resident budget of 64 KiB
    auto range = f.d().allocate(f.d().residentBudget(), 32 * KiB, "big");
    ASSERT_EQ(range->state(), RangeState::Allocated);
    Reservation r;
    r.scratch = 16 * KiB;
    Admission a = f.d().admit(f.d().residentBudget(), r);  // a frame under the resident root: its pool holds a chunk
    ASSERT_TRUE(a.frame) << a.what;
    auto st = f.d().stage(range);
    ASSERT_TRUE(st->bytes().empty()) << "the copy's 32 KiB do not fit beside 48 KiB charged";
    st.reset();
    a.frame->release();
    const Reclaimed rec = f.d().reclaim();
    EXPECT_TRUE(rec);
    EXPECT_FALSE(rec.pressure) << "a budget refusal opened a need under the resident root";
    EXPECT_EQ(rec.freed(), 0u);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().pressureFrees, 0u);
}

// A batch retires its shortfall, the least recently used idle chunk first: a 4.5 MiB root lends its idle 4 MiB
// scratch chunk to a unit of 1 MiB; the sibling's 1 MiB waits (nothing idle); a 256 KiB stream region then made fresh
// in the first frame fits. At the unwind both chunks go idle, the scratch one first; the sibling's no-loan retry needs
// 768 KiB more room and retires the scratch chunk alone, the stream chunk staying idle, and both units are admitted.
TEST(FramePool, ABatchRetiresTheLeastRecentlyUsedChunksUpToItsShortfall) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    Reservation unit;
    unit.scratch = 1 * MiB;
    Admission first = f.d().admit(f.d().frameBudget(), unit);
    ASSERT_TRUE(first.frame) << first.what;
    ASSERT_EQ(first.frame->held(), 4 * MiB);
    Reservation cold = unit;
    cold.noLoan = true;
    Admission sibling = f.d().admit(f.d().frameBudget(), cold);
    ASSERT_FALSE(sibling.frame || sibling.refused.never()) << sibling.what;
    ASSERT_FALSE(first.frame->stream(7, 256 * KiB).bytes.empty());  // a fresh 256 KiB stream chunk: it fits under the bound
    first.frame->release();
    first.frame.reset();
    sibling = f.d().admit(f.d().frameBudget(), cold);
    ASSERT_FALSE(sibling.frame || sibling.refused.never()) << sibling.what;
    const Reclaimed r = f.d().reclaim();
    EXPECT_TRUE(r.pressure);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Scratch)], 4 * MiB);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Stream)], 0u) << "the batch retired past its shortfall";
    EXPECT_EQ(f.t->framePool().idleBytes, 256 * KiB);
    Admission again = f.d().admit(f.d().frameBudget(), unit), beside = f.d().admit(f.d().frameBudget(), unit);
    EXPECT_TRUE(again.frame && beside.frame) << again.what << beside.what;
}

// Which idle chunks a batch frees: the least recently used first until they cover the shortfall, but none that the rest
// cover it without. So small chunks a loop takes in every frame stay when a large one is needed, however old they are at
// that moment, and a large one that nothing uses any more goes before a small one in use that would just cover it.
TEST(FramePool, ABatchFreesNoChunkThatTheOthersCoverItsShortfallWithout) {
    namespace np = detail::needplan;
    using detail::MemKind;
    const auto freed = [](uint64_t shortfall, std::vector<np::Idle> idle, uint64_t keepScratch = 0) {
        np::Plan p;
        p.outcome = np::Outcome::Batch, p.shortfall = shortfall, p.keep[0] = keepScratch;
        std::vector<size_t> v = np::victims(p, idle);
        std::sort(v.begin(), v.end());
        return v;
    };
    const np::Idle s1{MemKind::Stream, 300, 1}, s2{MemKind::Stream, 1000, 2}, large{MemKind::Textures, 30000, 3};
    EXPECT_EQ(freed(20000, {s1, s2, large}), std::vector<size_t>{2}) << "small ones went with the large one that covers";
    EXPECT_EQ(freed(900, {s1, s2, large}), std::vector<size_t>{1}) << "an older small one covers: the large one stays";
    EXPECT_EQ(freed(200, {s1, s2, large}), std::vector<size_t>{0});
    EXPECT_EQ(freed(31000, {s1, s2, large}), (std::vector<size_t>{1, 2}));
    // The stale one is the oldest: it goes, and what the loop takes every frame stays.
    EXPECT_EQ(freed(900, {{MemKind::Textures, 30000, 1}, {MemKind::Stream, 1000, 2}}), std::vector<size_t>{0});
    // Of two that either could stay, the one used later does.
    EXPECT_EQ(freed(60500, {{MemKind::Scratch, 30000, 1}, {MemKind::Scratch, 30000, 2}, {MemKind::Textures, 40000, 3}}), (std::vector<size_t>{0, 2}));
    // What the plan keeps never goes, whatever covers.
    EXPECT_EQ(freed(900, {{MemKind::Scratch, 1000, 1}, {MemKind::Stream, 600, 2}, {MemKind::Stream, 700, 3}}, 1000), (std::vector<size_t>{1, 2}));
}

// The same on a device: at its bound, a request that needs a large chunk's room frees that chunk alone, and the small
// stream chunks, idle for longer, serve the next frame without a make.
TEST(FramePool, ABatchForALargeChunkLeavesTheSmallIdleOnes) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto small = f.admit(0, 256 * KiB), large = f.admit(4 * MiB);
    ASSERT_TRUE(small && large);
    small->release(), large->release();
    Reservation other;
    other.textures = 5 * MiB;
    Admission w = f.d().admit(fb, other);
    ASSERT_FALSE(w.frame || w.refused.never()) << w.what;
    const Reclaimed r = f.d().reclaim();
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Scratch)], 4 * MiB);
    EXPECT_EQ(r.frameBytes[size_t(FrameKind::Stream)], 0u) << "a small chunk went that the large one made needless";
    w = f.d().admit(fb, other);
    ASSERT_TRUE(w.frame) << w.what;
    const uint64_t made = f.t->framePool().made;
    EXPECT_TRUE(f.admit(0, 256 * KiB));
    EXPECT_EQ(f.t->framePool().made, made);
}

// A chunk an admission makes outside the lock is its own until its frame takes it: another call's refusal at the bound
// and a reclaim meanwhile do not free it (one chunk made, none freed).
TEST(FramePool, AChunkMadeForARetryIsNotReclaimedBeforeTheRetryTakesIt) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Claimed);
    Admission got;
    std::thread admitter([&] {
        Reservation r;
        r.scratch = 1 * MiB;  // an empty pool with room: the chunk is made outside the lock
        got = f.d().admit(f.d().frameBudget(), r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
    Reclaimed r;
    if (parked) {
        Reservation big;
        big.scratch = 3 * MiB + 512 * KiB;  // the budget has room; the pool's bound, with the made chunk, does not
        const Admission refused = f.d().admit(f.d().frameBudget(), big);
        EXPECT_FALSE(refused.frame || refused.refused.never()) << refused.what;
        r = f.d().reclaim();
    }
    core.releasePark(detail::Core::ParkPoint::Claimed);
    admitter.join();
    ASSERT_TRUE(parked) << "the admission made no chunk";
    EXPECT_EQ(r.freed(), 0u) << "the reclaim freed the chunk made for the retry";
    ASSERT_TRUE(got.frame) << got.what;
    EXPECT_EQ(f.t->framePool().made, 1u) << "the retry made its chunk again";
    EXPECT_EQ(f.t->framePool().freed, 0u);
    got.frame->release();
}

// A pressure step whose free the backend holds until a serial: the call that started it counts it as deferred (room
// the serial's completion brings), not as freed; the later step acknowledges it in the pool, and counts it as freed
// only when that step's own ask released it (the trace device's held free), not when the device had released it on
// the completing thread (Metal's park): gpu.h, Reclaimed::freed. The room it gives back serves the open needs, so a chunk
// that goes idle after it stays pooled under the floor. Two backends' forms: the trace device's held free, which
// the later ask releases, and Metal's park, which the device releases as the serial completes and the later ask only
// acknowledges (TraceDevice::parkFrees).
namespace {
void heldPressureFree(bool park) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto second = f.admit(512 * KiB);  // a chunk held through the case, let go at its end
    ASSERT_TRUE(second);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    auto lent = f.admit(2 * MiB);  // lent the idle 4 MiB chunk
    ASSERT_TRUE(lent);
    Reservation unit;
    unit.scratch = 1 * MiB, unit.noLoan = true;
    const Admission waits = f.d().admit(f.d().frameBudget(), unit);  // at the bound with nothing idle: no batch
    ASSERT_FALSE(waits.frame || waits.refused.never()) << waits.what;
    // Work in flight on another root, which the backend's free of the chunk waits behind.
    Reservation small;
    small.scratch = 4 * KiB;
    Admission other = f.d().admit(f.d().residentBudget(), small);
    ASSERT_TRUE(other.frame) << other.what;
    Builder b;
    b.compute({{b.scratch(4 * KiB), W, kStageCompute}});
    const Serial s = f.submitAll(f.record(other.frame, b.build()));
    ASSERT_NE(s, 0u);
    other.frame->release();
    if (park) f.t->parkFrees(s);
    else f.t->holdFrees(s);
    lent->release();
    lent.reset();
    const Admission batch = f.d().admit(f.d().frameBudget(), unit);  // the waiter's retry: its batch
    ASSERT_FALSE(batch.frame || batch.refused.never()) << batch.what;
    const Reclaimed started = f.d().reclaim();
    EXPECT_TRUE(started.pressure);
    EXPECT_EQ(started.deferredBytes[size_t(FrameKind::Scratch)], 4 * MiB) << "the free this call started";
    EXPECT_EQ(started.frameBytes[size_t(FrameKind::Scratch)], 0u) << "counted as released while the backend holds it";
    EXPECT_EQ(started.freed(), 0u);
    EXPECT_GE(f.t->heldFrees(), 1u);
    // The chunk is on its way out: a retry waits with nothing more scheduled (the started free is its room), and is
    // admitted once the pool has the room back. A call by scope before that (the device's release of a parked free is
    // a marked change) is a spurious one: its retry waits again.
    Admission retry = f.d().admit(f.d().frameBudget(), unit);
    ASSERT_FALSE(retry.frame || retry.refused.never()) << retry.what;
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 4 * MiB) << "a second batch for started room";
    auto room = std::make_shared<bool>(false);
    f.d().frameBudget().whenRoom(retry.refused.ticket(), [room] { *room = true; });
    EXPECT_FALSE(*room) << "called for memory the backend still holds";
    const uint64_t live = f.t->liveBytes();
    ASSERT_TRUE(f.t->complete(s));
    if (park) EXPECT_EQ(f.t->liveBytes(), live - 4 * MiB) << "the park is released as its serial completes";
    if (*room) {
        retry = f.d().admit(f.d().frameBudget(), unit);
        EXPECT_FALSE(retry.frame) << "admitted before a reclaim step acknowledged the release in the pool";
        ASSERT_FALSE(retry.refused.never()) << retry.what;
        room = std::make_shared<bool>(false);
        f.d().frameBudget().whenRoom(retry.refused.ticket(), [room] { *room = true; });
    }
    const Reclaimed acknowledged = f.d().reclaim();
    EXPECT_EQ(acknowledged.freed(), park ? 0u : 4 * MiB)
        << (park ? "a release made on the completing thread counted in the call that only acknowledged it"
                 : "the held free this call released is not counted");
    EXPECT_EQ(acknowledged.frameBytes[size_t(FrameKind::Scratch)], park ? 0u : 4 * MiB);
    for (uint64_t x : acknowledged.deferredBytes) EXPECT_EQ(x, 0u);
    EXPECT_EQ(f.t->framePool().bytes, 512 * KiB) << "the pool's bound not given the room back";
    EXPECT_TRUE(*room);
    // No pressure outlives the batch: a second chunk going idle now stays under the floor.
    second->release();
    const Reclaimed after = f.d().reclaim();
    EXPECT_FALSE(after.pressure) << "pressure outlived the free that served the needs";
    EXPECT_EQ(f.t->framePool().idleBytes, 512 * KiB);
    if (park) f.t->parkFrees(0);
    else f.t->holdFrees(0);
}
}  // namespace

TEST(FramePool, AHeldPressureFreeIsDeferredAndCountedOnce) { heldPressureFree(false); }
TEST(FramePool, AParkedPressureFreeIsDeferredAndCountedOnce) { heldPressureFree(true); }

// The reclaim thread steps for a batch only when a chunk goes to its free: a waiter with nothing idle makes no step
// (it does not spin), a chunk let go under its root is retired only by the waiter's retry, and that batch wakes the
// thread, which frees it under the floor (the idle step's delay set far off, so only the pressure step can).
TEST(FramePool, TheReclaimThreadStepsForABatchOnlyWhenAChunkGoesToItsFree) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    o.reclaimIdleMs = 600000;
    Fixture f(DeviceClass::VulkanCore, o, true);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    auto whole = f.admit(2 * MiB);  // lent the idle 4 MiB chunk: the pool at its bound, the budget with room
    ASSERT_TRUE(whole);
    Reservation r;
    r.scratch = 1 * MiB, r.noLoan = true;
    const Admission a = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(a.frame || a.refused.never()) << a.what;
    const auto& core = detail::coreOf(f.d());
    const uint64_t runs = core.reclaimStats().runs;
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_EQ(core.reclaimStats().runs, runs) << "a waiter with nothing idle under it ran a step";
    whole->release();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(f.t->framePool().freed, 0u) << "a chunk let go was freed with no batch";
    const Admission b = f.d().admit(f.d().frameBudget(), r);  // the waiter's retry: its batch
    ASSERT_FALSE(b.frame || b.refused.never()) << b.what;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (f.t->framePool().freed == 0 && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    EXPECT_EQ(f.t->framePool().freed, 1u) << "the batch's chunk was not freed";
    EXPECT_EQ(core.reclaimStats().pressureFrees, 1u);
    const uint64_t after = core.reclaimStats().runs;
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_EQ(core.reclaimStats().runs, after) << "the reclaim thread kept stepping after the free";
}

// ---- Room (gpu.h, "Release", "Room"): the pool frees idle memory under a root only for a call's batch ----------

namespace {
// Work in flight on the resident root, so that a free the device is asked for now waits for `s` (holdFrees,
// parkFrees).
// `mayWait`: where a gated device may keep the gate (another call's make window, speculative frees not yet
// acknowledged; gpu.h, "Room"), a wait is an answer, and nothing is put in flight (0).
Serial inFlightOnResident(Fixture& f, bool mayWait = false) {
    Reservation small;
    small.scratch = 4 * KiB;
    Admission other = f.d().admit(f.d().residentBudget(), small);
    if (mayWait && other.refused.waits()) return 0;
    EXPECT_TRUE(other.frame) << other.what;
    if (!other.frame) return 0;
    Builder b;
    b.compute({{b.scratch(4 * KiB), W, kStageCompute}});
    const Serial s = f.submitAll(f.record(other.frame, b.build()));
    other.frame->release();
    return s;
}
}  // namespace

// An admission of two kinds holds its whole reservation across its makes (gpu.h, "Release", "Room"): with its scratch
// chunk made and its stream chunk being made, another call's refusal at the bound and a reclaim meanwhile free
// nothing of it, and its frame takes both chunks.
TEST(FramePool, AnAdmissionHoldsItsMadeChunkThroughItsNextMake) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Claimed);
    Admission got;
    std::thread admitter([&] {
        Reservation r;
        r.scratch = 1 * MiB, r.stream = 1 * MiB;  // two kinds, each made outside the lock
        got = f.d().admit(f.d().frameBudget(), r);
    });
    bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);  // the scratch chunk made
    detail::PoolView mid;
    Reclaimed r;
    if (parked) {
        core.armPark(detail::Core::ParkPoint::Growth);
        core.releasePark(detail::Core::ParkPoint::Claimed);
        parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);  // the stream chunk about to be made
    }
    Admission competitor;
    if (parked) {
        mid = detail::poolView(f.d(), f.d().frameBudget());
        Reservation big;
        big.scratch = 6 * MiB + 512 * KiB;  // the budget has room; the pool's bound, with the call's chunks, does not
        competitor = f.d().admit(f.d().frameBudget(), big);
        EXPECT_FALSE(competitor.frame || competitor.refused.never()) << competitor.what;
        r = f.d().reclaim();
    }
    core.releasePark(detail::Core::ParkPoint::Claimed);
    core.releasePark(detail::Core::ParkPoint::Growth);
    admitter.join();
    ASSERT_TRUE(parked) << "the admission did not make its two chunks outside the lock";
    EXPECT_EQ(mid.held, 2 * MiB) << "the whole reservation, held across the makes";
    EXPECT_EQ(mid.growing, 1u) << "its stream chunk, reserved and not yet made";
    EXPECT_TRUE(mid.idle.empty() && mid.claimed.empty()) << "its made chunk was let out of the call";
    EXPECT_EQ(r.freed(), 0u) << "the reclaim freed the call's own scratch chunk";
    ASSERT_TRUE(got.frame) << got.what;
    EXPECT_EQ(f.t->framePool().made, 2u);
    EXPECT_EQ(f.t->framePool().freed, 0u);
    got.frame->release();
}

// A waiter refused beside another call's reservation is called when that reservation is rolled back (gpu.h, "Room": a
// reservation released without a commit is a marked change under its root). A 64-unit frame budget; A's admission of
// 48 units is held before its make; B asks a 32-unit range of the same budget, refused on the credit A's reservation
// holds, and registers its ticket. The device then refuses A's make: A's charge goes back, which is the room B lacked,
// and B must be called.
TEST(FramePool, AWaiterRefusedBesideAReservationIsCalledByItsRollback) {
    Fixture f(DeviceClass::VulkanCore, units());  // a frame budget of 64 units
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission a;
    std::thread admitter([&] {
        Reservation r;
        r.scratch = 48 * kUnit;
        a = f.d().admit(fb, r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    std::atomic<int> called{0};
    std::shared_ptr<ResidentRange> b;
    if (parked) {
        b = f.d().allocate(fb, 32 * kUnit, "b");
        EXPECT_EQ(b->state(), RangeState::Refused) << "B was to be refused beside A's reservation";
        fb.whenRoom(b->refused().ticket(), [&] { ++called; });
        f.t->capMemory(f.t->liveBytes());  // A's make is refused
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    admitter.join();
    f.t->capMemory(~uint64_t(0));
    ASSERT_TRUE(parked);
    ASSERT_FALSE(a.frame) << "A's make was to be refused";
    EXPECT_EQ(fb.used(), 0u) << "A's charge stayed";
    EXPECT_EQ(called.load(), 1) << "B stranded: A's rollback gave its room back and nothing called it";
    b = f.d().allocate(fb, 32 * kUnit, "b");
    EXPECT_EQ(b->state(), RangeState::Allocated);
}

// The same with a creation's reservation (a defect at main): A's 48 KiB range is held before its driver call, B's
// 32 KiB range is refused beside it and registers its ticket, and the device refuses A's range. A's rollback is the
// room B lacked: B must be called.
TEST(FramePool, AWaiterRefusedBesideACreationsReservationIsCalledByItsRollback) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Create);
    std::shared_ptr<ResidentRange> a;
    std::thread creator([&] { a = f.d().allocate(rb, 48 * KiB, "a"); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Create, 5000);
    std::atomic<int> called{0};
    std::shared_ptr<ResidentRange> b;
    if (parked) {
        b = f.d().allocate(rb, 32 * KiB, "b");
        EXPECT_EQ(b->state(), RangeState::Refused) << "B was to be refused beside A's reservation";
        rb.whenRoom(b->refused().ticket(), [&] { ++called; });
        f.t->capMemory(f.t->liveBytes());  // A's driver call is refused
    }
    core.releasePark(detail::Core::ParkPoint::Create);
    creator.join();
    f.t->capMemory(~uint64_t(0));
    ASSERT_TRUE(parked);
    ASSERT_EQ(a->state(), RangeState::Refused) << "A was to be refused by the device";
    EXPECT_EQ(called.load(), 1) << "B stranded: A's rollback gave its room back and nothing called it";
}

// The idle trim during an admission's makes (a defect at main, found by the hosted fix; forced on trace): a frame
// budget of 96 MiB, the reclaim thread off and its idle delay zero; a 4K frame asks 32 MiB scratch and 64 MiB textures.
// Its scratch chunk is made, then its textures chunk is held before its make while a reclaim runs on another thread,
// held after its frees. At main the made scratch chunk sat idle for the call's retry and the device looked idle (no
// frame in flight), so the idle step trimmed it beyond the 16 MiB floor; still counted until its free completed, it
// left the retry at the bound, told to wait: a spurious refusal. Under the whole-request commit the call is a frame in
// flight from its commit and its made chunk is no idle chunk: nothing is trimmed and it commits.
TEST(FramePool, TheIdleTrimTakesNothingOfAnAdmissionBetweenItsMakes) {
    DeviceOptions o;
    o.budgets.frame = 96 * MiB;
    o.reclaimIdleMs = 0;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Made);
    Admission got;
    std::thread admitter([&] {
        Reservation r;
        r.scratch = 32 * MiB, r.textures = 64 * MiB;
        got = f.d().admit(f.d().frameBudget(), r);
    });
    bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);  // the scratch chunk made
    if (parked) {
        core.armPark(detail::Core::ParkPoint::Growth);
        core.releasePark(detail::Core::ParkPoint::Made);
        parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);  // the textures chunk about to be made
    }
    std::thread reclaimer;
    bool held = false;
    if (parked) {
        core.armPark(detail::Core::ParkPoint::Freed);
        reclaimer = std::thread([&] { f.d().reclaim(); });
        held = core.waitParked(detail::Core::ParkPoint::Freed, 5000);  // its frees made, not yet counted
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    core.releasePark(detail::Core::ParkPoint::Made);
    admitter.join();
    core.releasePark(detail::Core::ParkPoint::Freed);
    if (reclaimer.joinable()) reclaimer.join();
    ASSERT_TRUE(parked) << "the admission did not make its two chunks outside the lock";
    EXPECT_TRUE(held) << "the reclaim did not run during the makes";
    EXPECT_EQ(f.t->framePool().freed, 0u) << "the idle trim freed a chunk of the admission in progress";
    ASSERT_TRUE(got.frame) << "a spurious refusal: " << got.what;
    EXPECT_EQ(got.frame->reserved(), 96 * MiB);
    EXPECT_EQ(f.t->framePool().made, 2u);
    got.frame->release();
}

// A chunk being made for another call is no idle chunk: a 4.5 MiB pool, its idle 4 MiB chunk lent to a 1 MiB frame, a
// 512 KiB chunk being made for a third call, and a waiter of 512 KiB scratch and 256 KiB readback. Once both frames go,
// the waiter's scratch has its exact chunk, and its readback the room its batch (the 4 MiB chunk, never its own
// match) makes; the retry is admitted after the reclaim.
TEST(FramePool, AWaiterBesideAChunkBeingMadeIsAdmittedOnceBothFramesGo) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Made);
    Admission x;
    std::thread maker([&] {
        Reservation r;
        r.scratch = 512 * KiB;
        x = f.d().admit(f.d().frameBudget(), r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    Reservation one, two;
    one.scratch = 1 * MiB;
    two.scratch = 512 * KiB, two.readback = 256 * KiB;
    Admission lent, waiter;
    if (parked) {
        lent = f.d().admit(f.d().frameBudget(), one);  // lent the idle 4 MiB chunk
        EXPECT_TRUE(lent.frame) << lent.what;
        waiter = f.d().admit(f.d().frameBudget(), two);
        EXPECT_FALSE(waiter.frame || waiter.refused.never()) << waiter.what;
    }
    core.releasePark(detail::Core::ParkPoint::Made);
    maker.join();
    ASSERT_TRUE(parked);
    ASSERT_TRUE(x.frame && lent.frame) << x.what << lent.what;
    x.frame->release();
    lent.frame->release();
    f.d().reclaim();
    waiter = f.d().admit(f.d().frameBudget(), two);
    ASSERT_FALSE(waiter.frame || waiter.refused.never()) << "the 4 MiB chunk was to be its batch: " << waiter.what;
    EXPECT_EQ(f.t->framePool().idleBytes, 512 * KiB) << "its batch retired its own match";
    f.d().reclaim();
    waiter = f.d().admit(f.d().frameBudget(), two);
    EXPECT_TRUE(waiter.frame) << "a stall: " << waiter.what;
    if (waiter.frame) waiter.frame->release();
}

// A free a batch started counts as room for its request: a frame released after that free's serial completed but
// before the reclaim that acknowledges it goes idle, and that reclaim leaves it pooled.
TEST(FramePool, AStartedFreeIsRoomAChunkReleasedBeforeItsAcknowledgementStaysPooled) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto second = f.admit(512 * KiB);
    ASSERT_TRUE(second);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    auto lent = f.admit(2 * MiB);  // lent the idle 4 MiB chunk
    ASSERT_TRUE(lent);
    Reservation unit;
    unit.scratch = 1 * MiB, unit.noLoan = true;
    const Admission waits = f.d().admit(f.d().frameBudget(), unit);  // at the bound, nothing idle: no batch
    ASSERT_FALSE(waits.frame || waits.refused.never()) << waits.what;
    const Serial s = inFlightOnResident(f);
    ASSERT_NE(s, 0u);
    f.t->parkFrees(s);
    lent->release();
    const Admission batch = f.d().admit(f.d().frameBudget(), unit);  // its retry: the batch
    ASSERT_FALSE(batch.frame || batch.refused.never()) << batch.what;
    const Reclaimed started = f.d().reclaim();
    EXPECT_EQ(started.deferredBytes[size_t(FrameKind::Scratch)], 4 * MiB);
    ASSERT_TRUE(f.t->complete(s));  // the device releases the parked free
    second->release();              // before any reclaim acknowledges it
    const Reclaimed acknowledged = f.d().reclaim();
    EXPECT_EQ(acknowledged.freed(), 0u) << "the 512 KiB chunk freed for a request the started free already served";
    EXPECT_EQ(f.t->framePool().idleBytes, 512 * KiB);
    f.t->parkFrees(0);
}

// Two waiters of different sizes against a full pool whose idle chunk is of another kind: the first's batch retires
// it, the second's request is covered by that started free and schedules nothing. Once the deferred free is
// acknowledged both are called, and a chunk released after stays pooled.
TEST(FramePool, TwoWaitersLeaveNoStalePressureAfterADeferredFree) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto second = f.admit(512 * KiB);
    ASSERT_TRUE(second);
    {
        auto stream = f.admit(0, 4 * MiB);  // an idle 4 MiB stream chunk: the pool is full
        ASSERT_TRUE(stream);
        stream->release();
    }
    Reservation a, b;
    a.scratch = 1 * MiB, b.scratch = 2 * MiB;
    const Serial s = inFlightOnResident(f);
    ASSERT_NE(s, 0u);
    f.t->holdFrees(s);
    const Admission w1 = f.d().admit(f.d().frameBudget(), a), w2 = f.d().admit(f.d().frameBudget(), b);
    ASSERT_FALSE(w1.frame || w1.refused.never() || w2.frame || w2.refused.never()) << w1.what << w2.what;
    int called = 0;
    f.d().frameBudget().whenRoom(w1.refused.ticket(), [&] { ++called; });
    f.d().frameBudget().whenRoom(w2.refused.ticket(), [&] { ++called; });
    f.d().reclaim();  // the stream chunk's free, held until `s`
    ASSERT_TRUE(f.t->complete(s));
    f.d().reclaim();  // acknowledged: room for both
    EXPECT_EQ(called, 2);
    second->release();
    const Reclaimed after = f.d().reclaim();
    EXPECT_FALSE(after.pressure) << "a stale batch flushed the chunk released after the deferred free";
    EXPECT_EQ(f.t->framePool().idleBytes, 512 * KiB);
    f.t->holdFrees(0);
}

// The device-level walk (M6), kept beside the exhaustive model below for what that model cannot reach: the device's
// lock boundary under real threads, real whenRoom tickets, a call parked in its first-make window (before its first
// chunk is made) or its second (between its two makes) while the world goes on, owners dropped mid-wait, and retries
// of another request. A small world on the trace device: two frames, the parked call's third frame, two kinds, three
// chunk sizes, a deferred free under held or parked frees, and two waiters that register a ticket on each refusal; one
// waiter and, at random, the parked call are under a child budget of the root. Steps: admit, release, wait,
// release-waiter, withdraw (the answer dropped, its ticket left registered), reclaim, defer, complete, parked-admit
// (either window), release-third, child-limit (the child's limit between 2 MiB and 512 KiB), device-fail (the next
// wait's attempt meets the device capped at its live bytes) and restate (a retry of the waiter's other request, its
// earlier ticket left registered). After every step: (u) every chunk the pool holds in view is in exactly one state
// (idle, claimed or retiring); (b) the parked call keeps its reservation while it is out; (t) no registration is
// called twice. At each sequence's end, the drain: every frame released, the child's limit restored, everything
// completed, reclaimed once and then until nothing is retiring; then every registration the waiters made, the latest
// or one left behind, has been called, and each waiter's retry is admitted within three rounds of reclaim and retry.
// PALLADION_NEED_SEED and PALLADION_NEED_RUNS move the seed and the number of sequences.
TEST(FramePool, TheDeviceWalkKeepsReservationsAndTicketsAndDrains) {
    const char* seedEnv = std::getenv("PALLADION_NEED_SEED");
    const char* runsEnv = std::getenv("PALLADION_NEED_RUNS");
    const uint64_t seed = seedEnv ? std::strtoull(seedEnv, nullptr, 10) : 20261216;
    const int runs = runsEnv ? std::atoi(runsEnv) : 2000;
    constexpr int kSteps = 40;
    std::printf("[need-walk] seed %llu, %d sequences of %d steps\n", (unsigned long long)seed, runs, kSteps);
    detail::resetInstruments();
    std::mt19937_64 rng(seed);
    uint64_t checked = 0, firstWindows = 0, secondWindows = 0, calls = 0;
    for (int run = 0; run < runs; ++run) {
        DeviceOptions o;
        o.budgets.frame = 4 * MiB + 512 * KiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        Budget* child = fb.child("walk-child", 2 * MiB);
        bool capNext = false;
        auto& core = detail::coreOf(f.d());
        auto res = [](uint64_t s, uint64_t rb) {
            Reservation r;
            r.scratch = s, r.readback = rb;
            return r;
        };
        const Reservation shapes[] = {res(4 * MiB, 0), res(1 * MiB, 0), res(0, 1 * MiB), res(512 * KiB, 256 * KiB)};
        struct Waiter {
            Reservation r, alt;  // its request, and the other it may restate its need as (restate)
            Budget* bud = nullptr;
            Admission adm;  // its last answer
            std::shared_ptr<Frame> frame;
            std::shared_ptr<std::atomic<int>> ticket;  // its latest registration's calls (null: none out)
            bool open() const { return !frame && adm.refused.waits(); }
        };
        Waiter ws[2] = {{res(1 * MiB, 0), res(0, 1 * MiB), child, {}, {}, {}},
                        {res(512 * KiB, 1 * MiB), res(1 * MiB, 0), &fb, {}, {}, {}}};
        std::vector<std::shared_ptr<std::atomic<int>>> registrations;
        std::shared_ptr<Frame> frames[3];
        Serial deferred = 0;
        bool parkMode = false;
        Admission transient;  // a refused answer the world drops after the step's check
        std::string trail;
        auto fail = [&](const std::string& what) {
            ADD_FAILURE() << what << " (seed " << seed << ", sequence " << run << "):" << trail;
        };
        auto in = [](const std::vector<detail::PoolChunkView>& v, uint64_t id) {
            for (const auto& c : v)
                if (c.id == id) return true;
            return false;
        };
        auto check = [&](const char* step, bool parkedCall, const std::vector<uint64_t>&) -> bool {
            const auto v = detail::poolView(f.d(), fb);
            ++checked;
            // (u): each chunk in one state.
            for (const auto& c : v.idle)
                if (in(v.claimed, c.id) || in(v.retiringChunks, c.id))
                    return fail(std::string("(u) a chunk in two states, at ") + step), false;
            for (const auto& c : v.claimed)
                if (in(v.retiringChunks, c.id)) return fail(std::string("(u) a claimed chunk retiring, at ") + step), false;
            // (b): the parked call keeps its reservation while it is out (its chunk not yet made).
            if (parkedCall && v.growing == 0)
                return fail(std::string("(b) a call's reservation left it while the call was out, at ") + step), false;
            // (t): no registration called twice.
            for (const auto& r : registrations)
                if (r->load() > 1) return fail(std::string("(t) a registration called twice, at ") + step), false;
            return true;
        };
        auto wait = [&](Waiter& w) {
            if (capNext) f.t->capMemory(f.t->liveBytes());
            w.adm = f.d().admit(*w.bud, w.r);
            if (std::exchange(capNext, false)) f.t->capMemory(~uint64_t(0));
            w.frame = w.adm.frame;
            if (w.frame || w.adm.refused.never()) return;
            w.ticket = std::make_shared<std::atomic<int>>(0);
            registrations.push_back(w.ticket);
            w.bud->whenRoom(w.adm.refused.ticket(), [t = w.ticket] { ++*t; });
        };
        std::function<bool(bool, const std::vector<uint64_t>&)> step = [&](bool parkedCall,
                                                                          const std::vector<uint64_t>& own) -> bool {
            int op = int(rng() % (parkedCall ? 11 : 14));
            if (parkedCall && op >= 9) op += 2;  // inside a window: no nested parked call, the child's credit and the cap
            const int i = int(rng() % 2), k = int(rng() % 4);
            const char* name = "";
            switch (op) {
                case 0:
                    if (!frames[i]) {
                        Admission a = f.d().admit(fb, shapes[k]);
                        frames[i] = a.frame;
                        if (!a.frame) transient = std::move(a);
                    }
                    name = "admit";
                    break;
                case 1:
                    if (frames[i]) frames[i]->release(), frames[i].reset();
                    name = "release";
                    break;
                case 2:
                    if (!ws[i].frame) wait(ws[i]);
                    name = "wait";
                    break;
                case 3:
                    if (ws[i].frame) ws[i].frame->release(), ws[i].frame.reset(), ws[i].adm = {}, ws[i].ticket.reset();
                    name = "release-waiter";
                    break;
                case 4:
                    ws[i].adm = {};  // dropped mid-wait: its ticket still registered (and checked)
                    name = "withdraw";
                    break;
                case 13:  // a retry of the other request, its old ticket still out
                    if (!ws[i].frame) std::swap(ws[i].r, ws[i].alt), wait(ws[i]);
                    name = "restate";
                    break;
                case 5:
                    f.d().reclaim();
                    name = "reclaim";
                    break;
                case 6:
                    if (!deferred) {
                        // A gated device keeps the gate for the call in a window, or until its speculative frees
                        // are acknowledged: the work put in flight may wait, and then nothing is deferred.
                        deferred = inFlightOnResident(f, true);
                        parkMode = (rng() & 1) != 0;
                        if (deferred && parkMode) f.t->parkFrees(deferred);
                        else if (deferred) f.t->holdFrees(deferred);
                    }
                    name = "defer";
                    break;
                case 7:
                    if (deferred) {
                        f.t->complete(deferred);
                        if (parkMode) f.t->parkFrees(0);
                        else f.t->holdFrees(0);
                        deferred = 0;
                    }
                    name = "complete";
                    break;
                case 8:
                    if (frames[2]) frames[2]->release(), frames[2].reset();
                    name = "release-third";
                    break;
                case 11:
                    child->setLimit(child->limit() == 2 * MiB ? 512 * KiB : 2 * MiB);
                    name = "child-limit";
                    break;
                case 12:
                    capNext = true;
                    name = "device-fail";
                    break;
                case 9:
                case 10: {  // a call of two kinds, parked in its first-make window (9) or its second (10)
                    name = "parked-admit";
                    if (frames[2]) break;
                    const bool first = op == 9;
                    Budget& pb = (rng() & 1) ? *child : fb;
                    const auto v = detail::poolView(f.d(), fb);
                    bool exact = false;
                    for (const auto& c : v.idle)
                        exact = exact || (c.kind == detail::MemKind::Scratch && c.bytes == 512 * KiB) ||
                                (c.kind == detail::MemKind::Readback && c.bytes == 256 * KiB);
                    if (exact || v.held + 768 * KiB > v.limit || fb.used() + 768 * KiB > fb.limit() ||
                        pb.used() + 768 * KiB > pb.limit())
                        break;
                    trail += std::string(first ? " parked-admit/1" : " parked-admit/2") + (&pb == child ? "c{" : "{");
                    core.armPark(first ? detail::Core::ParkPoint::Growth : detail::Core::ParkPoint::Claimed);
                    Admission got;
                    std::thread t([&] { got = f.d().admit(pb, res(512 * KiB, 256 * KiB)); });
                    bool parked = core.waitParked(first ? detail::Core::ParkPoint::Growth
                                                        : detail::Core::ParkPoint::Claimed,
                                                  5000);
                    std::vector<uint64_t> mine;
                    if (parked && !first) {
                        for (const auto& c : detail::poolView(f.d(), fb).claimed) mine.push_back(c.id);
                        core.armPark(detail::Core::ParkPoint::Growth);
                        core.releasePark(detail::Core::ParkPoint::Claimed);
                        parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
                    }
                    (first ? firstWindows : secondWindows) += parked;
                    bool ok = true;
                    for (int n = int(rng() % 4); parked && ok && n > 0; --n) ok = step(true, mine);
                    core.releasePark(detail::Core::ParkPoint::Claimed);
                    core.releasePark(detail::Core::ParkPoint::Growth);
                    t.join();
                    frames[2] = got.frame;
                    if (!got.frame) transient = std::move(got);
                    trail += " }";
                    if (!ok) return false;
                    if (!parked) return fail("the parked call did not park"), false;
                    break;
                }
            }
            trail += std::string(" ") + name + (op <= 4 ? std::to_string(i) : "");
            const bool ok = check(name, parkedCall, own);
            transient = {};  // dropped
            return ok;
        };
        bool ok = true;
        for (int s = 0; ok && s < kSteps; ++s) ok = step(false, {});
        // The drain.
        if (ok) {
            trail += " | drain";
            for (auto& fr : frames)
                if (fr) fr->release(), fr.reset();
            for (auto& w : ws)
                if (w.frame) w.frame->release(), w.frame.reset(), w.adm = {}, w.ticket.reset();
            child->setLimit(2 * MiB);
            capNext = false;
            if (deferred) f.t->complete(deferred), deferred = 0;
            f.t->holdFrees(0);
            f.t->parkFrees(0);
            // Reclaimed at least once (an owner reclaims when an admission says "wait" and none of its frames is in
            // flight), then until nothing is retiring.
            for (int n = 0; n < 8 && (n == 0 || detail::poolView(f.d(), fb).retiring); ++n) f.t->completeAll(), f.d().reclaim();
            ok = check("drain", false, {});
            if (ok && detail::poolView(f.d(), fb).retiring) ok = false, fail("frees still started after the drain");
            // Every registration is answered: each one the waiters made, the latest or one left behind by a dropped
            // handle, a restatement or an admission, has been called (every request fits now: frames released, the
            // child's limit restored, the device's cap lifted).
            for (size_t r = 0; ok && r < registrations.size(); ++r)
                if (registrations[r]->load() == 0) {
                    bool latest = false, handle = false;
                    for (auto& w : ws)
                        if (w.ticket == registrations[r]) latest = true, handle = w.open();
                    ok = false, fail(std::string("a registration was never answered after the drain (") +
                                     (latest ? "a waiter's latest" : "a stale one") +
                                     (latest ? (handle ? ", waiting)" : ", withdrawn)") : ")"));
                }
            for (auto& w : ws) {
                if (!ok || (!w.open() && !w.ticket)) continue;
                for (int n = 0; n < 3 && !w.frame; ++n) {
                    w.adm = f.d().admit(*w.bud, w.r);
                    w.frame = w.adm.frame;
                    if (!w.frame) f.d().reclaim();
                }
                if (!w.frame) ok = false, fail("a waiter's retry was not admitted after the drain");
                else w.frame->release(), w.frame.reset();
            }
        }
        for (const auto& r : registrations) calls += uint64_t(r->load());
        for (auto& fr : frames)
            if (fr) fr->release();
        if (deferred) f.t->complete(deferred);
        f.t->holdFrees(0);
        f.t->parkFrees(0);
        if (!ok) break;
    }
    const detail::Instruments in = detail::instruments();
    std::printf("[need-walk] %llu steps checked; parked in the first-make window %llu times, the second %llu; %llu "
                "ticket calls\n[need-walk] counters: admissions %llu (waited %llu), admission tickets called %llu, of "
                "whose retries waited with nothing scheduled %llu, batches %llu\n",
                (unsigned long long)checked, (unsigned long long)firstWindows, (unsigned long long)secondWindows,
                (unsigned long long)calls, (unsigned long long)in.admissions, (unsigned long long)in.admissionsWaited,
                (unsigned long long)in.ticketCalls, (unsigned long long)in.waitsNothingScheduled,
                (unsigned long long)in.batches);
}

// A placement refused at the bound with nothing idle schedules nothing, and a refused recording leaves nothing behind:
// once the frame goes its chunk stays idle under the floor.
TEST(FramePool, ARefusedPlacementWithNothingIdleRetiresNothing) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    auto frame = f.admit(2 * MiB);  // lent the idle 4 MiB chunk: the pool at its bound, nothing idle
    ASSERT_TRUE(frame);
    Builder b;
    b.compute({{b.scratch(1 * MiB), W, kStageCompute}, {b.readback(1 * MiB), W, kStageCompute}});
    auto rec = f.d().record(frame, b.build());
    ASSERT_EQ(rec->state(), RecordingState::Refused) << "the readback arena at the bound";
    EXPECT_EQ(detail::poolView(f.d(), f.d().frameBudget()).retiring, 0u);
    rec.reset();
    frame->release();
    const Reclaimed r = f.d().reclaim();
    EXPECT_EQ(r.freed(), 0u);
    EXPECT_FALSE(r.pressure);
    EXPECT_EQ(f.t->framePool().idleBytes, 4 * MiB);
}

// ---- The medium read of 1e0fa1fa7..1e9207a92 (2026-12-16 15:45Z): its findings as named cases ----------------------

namespace {
Reservation parts(uint64_t scratch, uint64_t stream, uint64_t readback) {
    Reservation r;
    r.scratch = scratch, r.stream = stream, r.readback = readback;
    return r;
}
// Retries each waiter, a reclaim before each round, until one is admitted: the one admitted, or -1.
int firstAdmitted(Fixture& f, std::vector<std::pair<Reservation, Admission*>> ws, int rounds = 3) {
    for (int round = 0; round < rounds; ++round) {
        f.d().reclaim();
        for (size_t i = 0; i < ws.size(); ++i) {
            *ws[i].second = f.d().admit(f.d().frameBudget(), ws[i].first);
            if (ws[i].second->frame) return int(i);
        }
    }
    return -1;
}
}  // namespace

// M1: nothing strands a request beside redundant idle copies of its shape. A 2 MiB root holds two 1 MiB scratch frames;
// a request of 1 MiB scratch and 1 MiB stream waits; both frames go. One scratch chunk serves its scratch part; the
// other must go for its stream part, and a reclaim and a retry then get it through.
TEST(FramePool, M1ARequestBesideRedundantCopiesOfItsShapeDoesNotStrand) {
    DeviceOptions o;
    Fixture f(DeviceClass::VulkanCore, o);
    const Reservation one = parts(1 * MiB, 0, 0), both = parts(1 * MiB, 1 * MiB, 0);
    f.d().frameBudget().setLimit(std::max(2 * f.d().frameCharge(one), f.d().frameCharge(both)));
    auto a = f.admit(1 * MiB), b = f.admit(1 * MiB);
    ASSERT_TRUE(a && b);
    Admission r = f.d().admit(f.d().frameBudget(), both);
    ASSERT_FALSE(r.frame || r.refused.never()) << r.what;
    a->release(), b->release();
    const int got = firstAdmitted(f, {{both, &r}});
    EXPECT_EQ(got, 0) << "the request stranded: "
                      << detail::poolView(f.d(), f.d().frameBudget()).idle.size() << " chunks idle";
    if (r.frame) r.frame->release();
}

// M1's circular form: scratch and stream held, then released, under two requests that each need one of them and a
// readback chunk; each one's match is the room the other's readback needs. Nothing strands: at least one whole
// request gets through.
TEST(FramePool, M1TwoRequestsWhoseMatchesAreEachOthersRoomDoNotStrand) {
    DeviceOptions o;
    Fixture f(DeviceClass::VulkanCore, o);
    const Reservation p = parts(1 * MiB, 0, 1 * MiB), q = parts(0, 1 * MiB, 1 * MiB);
    f.d().frameBudget().setLimit(std::max(f.d().frameCharge(p), f.d().frameCharge(q)));
    auto s = f.admit(1 * MiB), t = f.admit(0, 1 * MiB);
    ASSERT_TRUE(s && t);
    Admission pa = f.d().admit(f.d().frameBudget(), p), qa = f.d().admit(f.d().frameBudget(), q);
    ASSERT_FALSE(pa.frame || pa.refused.never()) << pa.what;
    ASSERT_FALSE(qa.frame || qa.refused.never()) << qa.what;
    s->release(), t->release();
    const int got = firstAdmitted(f, {{p, &pa}, {q, &qa}});
    EXPECT_NE(got, -1) << "neither request got through: each one's match held the other's only room";
    if (pa.frame) pa.frame->release();
    if (qa.frame) qa.frame->release();
}

// M2: nothing strands a waiter beside a sibling that withdraws. A 1 MiB root holds 1 MiB scratch; a scratch and a
// stream waiter of that size queue (the stream one with its ticket registered); the frame goes and the scratch waiter
// withdraws. The release is a marked change: the stream waiter is called (its retry then batches the scratch chunk).
TEST(FramePool, M2AWaiterBesideAWithdrawnSiblingDoesNotStrand) {
    DeviceOptions o;
    o.reclaimIdleMs = 600000;
    Fixture f(DeviceClass::VulkanCore, o, true);
    const Reservation sc = parts(1 * MiB, 0, 0), st = parts(0, 1 * MiB, 0);
    f.d().frameBudget().setLimit(std::max(f.d().frameCharge(sc), f.d().frameCharge(st)));
    auto h = f.admit(1 * MiB);
    ASSERT_TRUE(h);
    Admission s = f.d().admit(f.d().frameBudget(), sc), t = f.d().admit(f.d().frameBudget(), st);
    ASSERT_FALSE(s.frame || s.refused.never()) << s.what;
    ASSERT_FALSE(t.frame || t.refused.never()) << t.what;
    std::atomic<int> called{0};
    f.d().frameBudget().whenRoom(t.refused.ticket(), [&] { ++called; });
    h->release();
    s = {};  // withdrawn
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (called.load() == 0 && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    EXPECT_EQ(called.load(), 1) << "the stream waiter was never called after its sibling withdrew (runs "
                                << detail::coreOf(f.d()).reclaimStats().runs << ", idle "
                                << f.t->framePool().idleBytes << ")";
}

// M3: no bound on speculative frees for a waiter that cannot fit. A 4 MiB root holds 3 MiB; a 2 MiB stream waiter
// queues. A 1 MiB scratch frame admitted, released and reclaimed, again and again: no free of its chunk makes room
// for the waiter (1 MiB at most), yet the waiter retires every replacement. The chunk should stay pooled.
TEST(FramePool, M3AWaiterThatCannotFitStartsNoFreeOfAReplacement) {
    DeviceOptions o;
    Fixture f(DeviceClass::VulkanCore, o);
    f.d().frameBudget().setLimit(4 * MiB);
    auto h = f.admit(3 * MiB);
    ASSERT_TRUE(h);
    const Reservation st = parts(0, 2 * MiB, 0);
    Admission w = f.d().admit(f.d().frameBudget(), st);
    ASSERT_FALSE(w.frame || w.refused.never()) << w.what;
    const uint64_t made0 = f.t->framePool().made, freed0 = f.t->framePool().freed;
    for (int i = 0; i < 5; ++i) {
        auto x = f.admit(1 * MiB);
        ASSERT_TRUE(x);
        x->release();
        f.d().reclaim();
    }
    EXPECT_EQ(f.t->framePool().made - made0, 1u) << "a chunk made again for each frame";
    EXPECT_EQ(f.t->framePool().freed - freed0, 0u) << "each replacement freed for a waiter it could not let fit";
}

// M4: the reclaim thread does not spin. A waiting 32 MiB scratch + 8 MiB stream admission has its exact 32 MiB scratch
// chunk idle, over the 16 MiB floor, past the idle deadline (1 ms). Whatever the steps do with it, once they settle
// they find no work: counted, not timed, the case waits until the thread has run 50 more steps, or 500 ms pass.
TEST(FramePool, M4TheReclaimThreadDoesNotSpinBesideAWaitersIdleMatch) {
    DeviceOptions o;
    o.reclaimIdleMs = 1;
    Fixture f(DeviceClass::VulkanCore, o, true);
    const Reservation wr = parts(32 * MiB, 8 * MiB, 0);
    f.d().frameBudget().setLimit(f.d().frameCharge(wr));
    auto h = f.admit(32 * MiB);
    ASSERT_TRUE(h);
    Admission w = f.d().admit(f.d().frameBudget(), wr);
    ASSERT_FALSE(w.frame || w.refused.never()) << w.what;
    h->release();
    h.reset();
    auto& core = detail::coreOf(f.d());
    // The first idle step (the deadline's) and whatever the release's free asked run first.
    const auto settle = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    while (std::chrono::steady_clock::now() < settle) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const uint64_t runs = core.reclaimStats().runs, freed = f.t->framePool().freed;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (core.reclaimStats().runs < runs + 50 && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const uint64_t empty = core.reclaimStats().runs - runs;
    EXPECT_EQ(f.t->framePool().freed, freed) << "the steps freed something";
    EXPECT_LE(empty, 1u) << "the reclaim thread ran " << empty << " empty steps beside the waiter's idle match";
}

// M7: on the trace device a parked free's id goes straight back to the same-size reuse list when its serial lands. A
// replacement allocated with that id and freed before the core acknowledges the old free consumes the old release's
// acknowledgement: the replacement's memory is not released.
TEST(FramePool, M7AReplacementFreedBeforeAParkedAcknowledgementIsReleased) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    const Serial s = inFlightOnResident(f);
    ASSERT_NE(s, 0u);
    detail::BackendImpl& b = detail::backendOf(f.d());
    f.t->parkFrees(s);
    detail::Allocation c;
    ASSERT_TRUE(b.allocate(detail::MemKind::Scratch, 64 * KiB, c));
    EXPECT_EQ(b.free(c), s) << "parked under the submission";
    ASSERT_TRUE(f.t->complete(s));  // released on the completing thread
    f.t->parkFrees(0);
    const uint64_t live = f.t->liveBytes();
    detail::Allocation n;
    ASSERT_TRUE(b.allocate(detail::MemKind::Scratch, 64 * KiB, n));
    EXPECT_EQ(f.t->liveBytes(), live + 64 * KiB);
    const bool sameId = n.id == c.id;
    EXPECT_EQ(b.free(n), 0u);
    EXPECT_EQ(f.t->liveBytes(), live) << "the replacement (id " << n.id << (sameId ? ", the parked one's" : "")
                                      << ") was not released: its free took the old acknowledgement";
    EXPECT_EQ(b.free(c), 0u) << "the old free's acknowledgement";
    EXPECT_EQ(f.t->liveBytes(), live) << "the acknowledgement released memory";
}

// M8: `pressure` reports a step that started no qualifying free. (1) A deferred pressure free keeps its mark across
// the backend's hold, so the call that only acknowledges its release reports pressure again. (2) A device's refusal
// with nothing anywhere to free reports a pressure step.
namespace {
void ackOnly(bool park) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    ASSERT_NE(frameOf(f, 4 * MiB), 0u);
    f.t->completeAll();
    auto lent = f.admit(2 * MiB);
    ASSERT_TRUE(lent);
    Reservation unit;
    unit.scratch = 1 * MiB, unit.noLoan = true;
    const Admission waits = f.d().admit(f.d().frameBudget(), unit);
    ASSERT_FALSE(waits.frame || waits.refused.never()) << waits.what;
    const Serial s = inFlightOnResident(f);
    if (park) f.t->parkFrees(s);
    else f.t->holdFrees(s);
    lent->release();
    const Admission batch = f.d().admit(f.d().frameBudget(), unit);  // the waiter's retry: its batch
    ASSERT_FALSE(batch.frame || batch.refused.never()) << batch.what;
    const Reclaimed started = f.d().reclaim();
    EXPECT_TRUE(started.pressure);
    EXPECT_EQ(started.deferredBytes[size_t(FrameKind::Scratch)], 4 * MiB);
    ASSERT_TRUE(f.t->complete(s));
    const Reclaimed ack = f.d().reclaim();
    // The held free is released by this call's ask (counted); the parked one was released on the completing thread
    // (counted in no call's figure): gpu.h, Reclaimed::freed.
    EXPECT_EQ(ack.freed(), park ? 0u : 4 * MiB);
    EXPECT_FALSE(ack.pressure) << "the acknowledgement-only call reported pressure";
    if (park) f.t->parkFrees(0);
    else f.t->holdFrees(0);
}
}  // namespace
TEST(FramePool, M8AnAcknowledgementOnlyReclaimReportsNoPressureHeld) { ackOnly(false); }
TEST(FramePool, M8AnAcknowledgementOnlyReclaimReportsNoPressureParked) { ackOnly(true); }
TEST(FramePool, M8ADeviceRefusalWithNothingToFreeReportsNoPressure) {
    Fixture f;
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(f.d().residentBudget(), 16 * KiB, "refused")->state(), RangeState::Refused);
    f.t->refuseAllocationsAfter(~uint64_t(0));
    const Reclaimed r = f.d().reclaim();
    EXPECT_TRUE(r);
    EXPECT_EQ(r.freed(), 0u);
    for (uint64_t x : r.deferredBytes) EXPECT_EQ(x, 0u);
    EXPECT_FALSE(r.pressure) << "a step with an empty worklist reported pressure";
}

// The advisor's loan case (group progress), a pool-level case with the test playing the caller: 4 MiB idle as 1 MiB
// scratch + 3 MiB stream. The first unit asks 1 MiB scratch + 1 MiB stream and is lent the 3 MiB stream chunk; its
// sibling needs 1 MiB scratch and is refused at the bound (nothing idle: no batch); the first unit is released (the
// unwind), which gives the sibling its exact match back. Replayed first without the no-loan form, the first unit is
// lent the stream chunk again and the sibling refused again: the cycle. Replayed with it (Reservation::noLoan: exact
// matches or fresh memory only), the first unit's batch retires the stream chunk in its way; the sibling is admitted,
// and after a reclaim both units are admitted together, the first not lent. The form's first caller is the loop's M2
// (#463).
TEST(FramePool, ALoanReplayedFirstAfterASiblingsRefusalCyclesWithoutTheNoLoanFormAndProgressesWithIt) {
    DeviceOptions o;
    Fixture f(DeviceClass::VulkanCore, o);
    const Reservation whole = parts(1 * MiB, 3 * MiB, 0), first = parts(1 * MiB, 1 * MiB, 0), sib = parts(1 * MiB, 0, 0);
    f.d().frameBudget().setLimit(f.d().frameCharge(whole));
    {
        auto w = f.admit(1 * MiB, 3 * MiB);
        ASSERT_TRUE(w);
        w->release();
    }
    Admission u, s;
    // The attempt: the first unit is lent the larger chunk, the sibling refused, the first unit released.
    u = f.d().admit(f.d().frameBudget(), first);
    ASSERT_TRUE(u.frame) << u.what;
    EXPECT_GT(u.frame->held(), u.frame->reserved()) << "the first unit was to be lent the 3 MiB stream chunk";
    s = f.d().admit(f.d().frameBudget(), sib);
    ASSERT_FALSE(s.frame || s.refused.never()) << s.what;
    u.frame->release(), u.frame.reset();
    f.d().reclaim();
    // Without the no-loan form: lent again, the sibling refused again.
    u = f.d().admit(f.d().frameBudget(), first);
    ASSERT_TRUE(u.frame) << u.what;
    EXPECT_GT(u.frame->held(), u.frame->reserved()) << "the plain replay is lent the stream chunk again";
    s = f.d().admit(f.d().frameBudget(), sib);
    EXPECT_FALSE(s.frame) << "the sibling got through behind a lent replay";
    if (s.frame) s.frame->release(), s.frame.reset();
    u.frame->release(), u.frame.reset();
    f.d().reclaim();
    // With it: the first unit waits instead, and the round completes.
    Reservation cold = first;
    cold.noLoan = true;
    bool done = false, lent = false;
    int rounds = 0;
    for (; rounds < 3 && !done; ++rounds) {
        u = f.d().admit(f.d().frameBudget(), cold);
        if (u.frame) lent |= u.frame->held() > u.frame->reserved();
        s = f.d().admit(f.d().frameBudget(), sib);
        done = u.frame && s.frame;
        if (u.frame) u.frame->release(), u.frame.reset();
        if (s.frame) s.frame->release(), s.frame.reset();
        f.d().reclaim();
    }
    EXPECT_TRUE(done) << "the round never completed in " << rounds << " rounds with the no-loan form";
    EXPECT_FALSE(lent) << "a no-loan replay was lent a larger chunk";
}

// The model's overtaking trace as a device case: overtaking is the caller's to gate (the pool keeps no order among
// siblings). A 4 MiB root: A holds 2 MiB scratch; with the limit lowered to 3 MiB, B (1 MiB scratch + 1 MiB readback)
// waits on its budget and registers its ticket; the limit goes back to 4 MiB, which calls B, and A is released. C (2 MiB
// readback) is admitted first and takes the room B was called for. B's retry is refused and registers again; its batch
// frees A's idle chunk, and after a reclaim B's ticket fires again and its retry is admitted.
TEST(FramePool, ACalledWaiterOvertakenByACallAlreadyOutRetriesAndIsAdmitted) {
    DeviceOptions o;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    fb.setLimit(4 * MiB);
    auto a = f.admit(2 * MiB);
    ASSERT_TRUE(a);
    fb.setLimit(3 * MiB);
    const Reservation rb = parts(1 * MiB, 0, 1 * MiB), rc = parts(0, 0, 2 * MiB);
    Admission b = f.d().admit(fb, rb);
    ASSERT_FALSE(b.frame || b.refused.never()) << b.what;
    std::atomic<int> calls{0};
    fb.whenRoom(b.refused.ticket(), [&] { ++calls; });
    fb.setLimit(4 * MiB);
    a->release();
    EXPECT_EQ(calls.load(), 1) << "B was not called once";
    Admission c = f.d().admit(fb, rc);  // overtakes: the pool keeps no order among siblings
    ASSERT_TRUE(c.frame) << c.what;
    b = f.d().admit(fb, rb);
    ASSERT_FALSE(b.frame || b.refused.never()) << "B was to be refused behind C: " << b.what;
    std::atomic<int> again{0};
    fb.whenRoom(b.refused.ticket(), [&] { ++again; });  // its ticket registered again
    f.d().reclaim();  // its batch: A's idle scratch chunk
    EXPECT_EQ(again.load(), 1) << "B's ticket did not fire again after its batch";
    b = f.d().admit(fb, rb);
    EXPECT_TRUE(b.frame) << b.what;
    if (b.frame) b.frame->release();
    c.frame->release();
}

// ---- The medium read of 1e0fa1fa7..8ea3495dc (2026-12-16 ~16:35Z): its findings as named cases ----------------------

// A limit lowered before an unstarted make undoes the admission, and the undo is answered against the new limit (M2 of
// the closing read): an admission of 1 MiB scratch + 1 MiB stream is held after its scratch chunk is made.
//  - Cut below the request (1 MiB): the retry could only be refused, so the undo answers never at once.
//  - Cut to the request but below what the pool holds (an idle readback chunk beside it): the undo waits with a ticket
//    on the marks before the cut, called as it registers, with no other change (a ticket on the marks after the cut
//    and the rollback would sleep until something else marked, and nothing need).
TEST(FramePool, ALimitLoweredBeforeAnUnstartedMakeUndoesTheAdmission) {
    const Reservation r = parts(1 * MiB, 1 * MiB, 0);
    {
        DeviceOptions o;
        o.budgets.frame = 2 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        core.armPark(detail::Core::ParkPoint::Claimed);
        Admission got;
        std::thread t([&] { got = f.d().admit(fb, r); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
        if (parked) fb.setLimit(1 * MiB);
        core.releasePark(detail::Core::ParkPoint::Claimed);
        t.join();
        ASSERT_TRUE(parked);
        ASSERT_FALSE(got.frame) << "a chunk was made past the lowered limit";
        EXPECT_TRUE(got.refused.never()) << "cut below the request, the undo waits: " << got.what;
        EXPECT_EQ(f.t->framePool().made, 1u) << "the stream chunk was made";
        const auto v = detail::poolView(f.d(), fb);
        EXPECT_EQ(v.retiring, 1 * MiB) << "the made scratch chunk was not sent to its free";
        EXPECT_EQ(v.growing, 0u);
        EXPECT_EQ(fb.used(), 0u) << "the charge stayed";
    }
    {
        DeviceOptions o;
        o.budgets.frame = 3 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        {
            auto x = f.admit(0, 0, 1 * MiB);  // an idle readback chunk: no match for the request
            ASSERT_TRUE(x);
            x->release();
        }
        auto& core = detail::coreOf(f.d());
        core.armPark(detail::Core::ParkPoint::Claimed);
        Admission got;
        std::thread t([&] { got = f.d().admit(fb, r); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
        if (parked) fb.setLimit(2 * MiB);
        core.releasePark(detail::Core::ParkPoint::Claimed);
        t.join();
        ASSERT_TRUE(parked);
        ASSERT_FALSE(got.frame || got.refused.never()) << got.what;
        EXPECT_NE(got.what.find("lowered"), std::string::npos) << got.what;
        std::atomic<int> calls{0};
        fb.whenRoom(got.refused.ticket(), [&] { ++calls; });
        EXPECT_EQ(calls.load(), 1) << "the undo's wait sleeps though the cut it answers came before it";
        f.d().reclaim();
        got = f.d().admit(fb, r);
        EXPECT_TRUE(got.frame) << got.what;
        if (got.frame) got.frame->release();
    }
}

// M6 of the closing read: an admission whose make throws (the backend's own allocation failing by exception) leaves
// nothing taken, reserved or charged; its made chunk goes to its free, and the same request is admitted after.
TEST(FramePool, AnAdmissionWhoseMakeThrowsLeavesNothingBehind) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    const Reservation r = parts(1 * MiB, 1 * MiB, 0);
    f.t->throwOnAllocate(1);  // the scratch chunk is made; the stream chunk's make throws
    bool threw = false;
    try {
        (void)f.d().admit(fb, r);
    } catch (const std::bad_alloc&) {
        threw = true;
    }
    ASSERT_TRUE(threw) << "the injected throw did not reach the caller";
    auto v = detail::poolView(f.d(), fb);
    EXPECT_EQ(fb.used(), 0u) << "the charge stayed";
    EXPECT_EQ(v.growing, 0u) << "a make stayed counted as in progress";
    EXPECT_EQ(v.held, v.retiring) << "the pool holds more than the made chunk going to its free";
    f.d().reclaim();
    v = detail::poolView(f.d(), fb);
    EXPECT_EQ(v.held, 0u);
    Admission got = f.d().admit(fb, r);
    EXPECT_TRUE(got.frame) << got.what;
    if (got.frame) got.frame->release();
}

// M5 of the closing read: a device waiter's bound takes the call's own made bytes out of the samples taken since it
// made them, never out of the commit's, which holds none. The device capped at 4 MiB holds a persistent 1 MiB range
// and another root's 1 MiB product; an admission of 1 MiB scratch + 2 MiB stream commits (2 MiB live), makes its
// scratch chunk and is refused its stream chunk; the product is released and freed before the call samples. The call
// waits (the range can come back); its scratch chunk freed, the device holds 1 MiB, below the 2 MiB at the commit, and
// the request fits: its ticket must be called (a bound of max(2, 2) - 1 = 1 MiB would leave it asleep).
TEST(FramePool, M5ADeviceWaitersBoundKeepsTheCommitsSampleWhole) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB, o.budgets.resident = 4 * MiB, o.budgets.derived = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    auto persistent = f.d().allocate(f.d().residentBudget(), 1 * MiB, "persistent");
    ASSERT_NE(persistent->state(), RangeState::Refused);
    ComponentDesc c;
    c.kind = SlotKind::Bytes, c.bytes = 1 * MiB, c.label = "c";
    auto product = f.d().product(f.d().derivedBudget(), {c}, "other");
    ASSERT_NE(product->state(), ProductState::Refused);
    f.t->capMemory(f.t->liveBytes() + 2 * MiB);
    core.armPark(detail::Core::ParkPoint::Claimed);
    Admission got;
    std::thread t([&] { got = f.d().admit(fb, parts(1 * MiB, 2 * MiB, 0)); });
    bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);  // the scratch chunk made
    if (parked) {
        core.armPark(detail::Core::ParkPoint::Made);
        core.releasePark(detail::Core::ParkPoint::Claimed);
        parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);  // the stream chunk refused, not yet sampled
    }
    if (parked) {
        product.reset();
        f.d().reclaim();
    }
    core.releasePark(detail::Core::ParkPoint::Claimed);
    core.releasePark(detail::Core::ParkPoint::Made);
    t.join();
    ASSERT_TRUE(parked);
    ASSERT_FALSE(got.frame || got.refused.never()) << got.what;
    ASSERT_NE(got.what.find("refused"), std::string::npos) << got.what;
    std::atomic<int> calls{0};
    fb.whenRoom(got.refused.ticket(), [&] { ++calls; });
    f.d().reclaim();  // the call's own scratch chunk freed
    EXPECT_EQ(calls.load(), 1) << "the waiter sleeps with the device holding less than at its commit";
    got = f.d().admit(fb, parts(1 * MiB, 2 * MiB, 0));
    EXPECT_TRUE(got.frame) << "its retry does not fit: " << got.what;
    if (got.frame) got.frame->release();
}

// B1 of the fourth form's design read, red until the fourth form: two admissions that each fit the device alone keep
// waking each other through the frees their failed prefixes make. A 4 MiB pool, a device capped at 2 MiB; A and B each
// ask 1 MiB scratch + 1 MiB readback. Both make their scratch chunk and are held; both second makes fail; both roll
// back (no reclaim thread), neither is answered never (each sees the other's reservation or free); a reclaim frees
// both chunks and both are called; and the round repeats exactly. Rounds are forced as long as both wait again; the
// form must break the repetition (one admitted or answered never) within two.
TEST(FramePool, B1TwoAdmissionsThatEachFitAloneDoNotWakeEachOtherForEver) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    f.t->capMemory(2 * MiB);
    const Reservation r = parts(1 * MiB, 0, 1 * MiB);
    int spun = 0;
    for (int round = 0; round < 4; ++round) {
        core.armPark(detail::Core::ParkPoint::Claimed);
        Admission a, b;
        std::thread ta([&] { a = f.d().admit(fb, r); });
        std::thread tb([&] { b = f.d().admit(fb, r); });
        for (int i = 0; i < 400 && f.t->liveBytes() < 2 * MiB; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        core.releasePark(detail::Core::ParkPoint::Claimed);
        ta.join();
        tb.join();
        if (a.frame || a.refused.never() || b.frame || b.refused.never()) {
            if (a.frame) a.frame->release();
            if (b.frame) b.frame->release();
            break;
        }
        std::atomic<int> calls{0};
        fb.whenRoom(a.refused.ticket(), [&] { ++calls; });
        fb.whenRoom(b.refused.ticket(), [&] { ++calls; });
        f.d().reclaim();
        if (calls.load() < 2) break;  // not both called: no exact repetition
        ++spun;
    }
    EXPECT_LT(spun, 2) << "both admissions were refused, rolled back and called again in " << spun
                       << " rounds with nothing released but their own failed prefixes";
}

// ---- The fourth form's own cases (gpu.h, "Room", Refusal, RoomTicket) ----------------------------------------------

// A Frame ticket (a frame-local shortage) is the one ticket that can outlive its scope: registered after its frame is
// gone it is refused (false), keeping nothing; registered while the frame lives it is called by the frame's release
// (its retry answers never), and a late registration after the release is called at once.
TEST(Room, AFrameTicketThatOutlivesItsFrameIsRefusedByWhenRoom) {
    Fixture f;
    Budget& fb = f.d().frameBudget();
    auto frame = f.admit(1 * KiB);  // no stream room: a region is a local deficit (a grow answers it)
    const Frame::StreamAnswer a = frame->stream(7, 4 * KiB);
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits());
    int called = 0, late = 0, gone = 0;
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++called; }));
    EXPECT_EQ(called, 0) << "a frame's ticket called with nothing changed in its frame";
    frame->release();
    EXPECT_EQ(called, 1) << "the frame's release did not call its ticket";
    EXPECT_TRUE(frame->stream(7, 4 * KiB).refused.never()) << "a released frame's placement still waits";
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++late; }));
    EXPECT_EQ(late, 1) << "a registration after the release was not called at once";
    frame.reset();  // the frame goes
    EXPECT_FALSE(fb.whenRoom(a.refused.ticket(), [&] { ++gone; })) << "a ticket whose frame is gone was kept";
    EXPECT_EQ(gone, 0);
    // A root-scoped ticket is never refused by whenRoom, and an empty one always is.
    auto keep = f.d().allocate(f.d().residentBudget(), 4 * KiB, "keep");
    const RoomTicket root = roomTicket(f.d(), f.d().residentBudget());
    ASSERT_TRUE(root);
    EXPECT_TRUE(fb.whenRoom(root, [] {})) << "a root-scoped ticket was refused (registered on another root's budget)";
    EXPECT_FALSE(fb.whenRoom(RoomTicket{}, [] {}));
    // Another device's ticket is refused.
    Fixture other;
    EXPECT_FALSE(other.d().frameBudget().whenRoom(root, [] {}));
}

// Each Never text says why the answer is final, one kind per assertion (gpu.h, Refusal).
TEST(Room, EachNeverTextSaysWhyTheAnswerIsFinal) {
    DeviceOptions o;
    o.budgets.resident = 64 * KiB, o.budgets.derived = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& rb = f.d().residentBudget();
    // Larger than a budget can ever hold.
    auto big = f.d().allocate(rb, 128 * KiB, "big");
    ASSERT_TRUE(big->refused().never());
    EXPECT_NE(big->refusal().find("is larger than budget '" + rb.name() + "' can ever hold (its limit is " +
                                  std::to_string(64 * KiB) + " bytes)"),
              std::string::npos)
        << big->refusal();
    // A stage of another device's range.
    Fixture other;
    auto foreign = other.d().allocate(other.d().residentBudget(), 1 * KiB, "foreign");
    auto st = f.d().stage(foreign);
    ASSERT_TRUE(st->refused().never());
    EXPECT_EQ(st->refusal(), "the range is another device's");
    // A stage of a range that is not Allocated.
    auto published = f.d().allocate(rb, 1 * KiB, "published");
    ASSERT_TRUE(published->publish());
    st = f.d().stage(published);
    ASSERT_TRUE(st->refused().never());
    EXPECT_EQ(st->refusal(), "the range is published, not Allocated");
    // A staging charge larger than the resident budget can ever hold (a range of the derived budget's).
    auto large = f.d().allocate(f.d().derivedBudget(), 512 * KiB, "large");
    ASSERT_EQ(large->state(), RangeState::Allocated) << large->refusal();
    st = f.d().stage(large);
    ASSERT_TRUE(st->refused().never());
    EXPECT_NE(st->refusal().find("is larger than budget '" + rb.name() + "' can ever hold"), std::string::npos)
        << st->refusal();
    EXPECT_TRUE(st->bytes().empty());
    // The device's final refusal: nothing on the device, a cap at nothing. The first refusal, under no pressure,
    // waits for its recovery; its retry, gated, is refused by the device and waits too (a device refusal itself never
    // answers Never); the retry presenting that refusal's lineage, nothing moved, meets nothing that can come back.
    published.reset(), large.reset(), foreign.reset();
    st.reset();
    f.d().reclaim();
    f.t->capMemory(f.t->liveBytes());
    auto first = f.d().allocate(rb, 4 * KiB, "first");
    ASSERT_TRUE(first->refused().waits()) << first->refusal();
    auto gated = f.d().allocate(rb, 4 * KiB, "last");
    ASSERT_TRUE(gated->refused().waits()) << gated->refusal();
    auto last = f.d().allocate(rb, 4 * KiB, "last", gated->refused().lineage());
    ASSERT_TRUE(last->refused().never()) << last->refusal();
    EXPECT_NE(last->refusal().find("refused by the device, and nothing the device holds can come back"),
              std::string::npos)
        << last->refusal();
}

// A readback hold's top-up in a stalled scope answers AHolderEnds, not ReadsInHook (pin 8; the model's D4): F holds a
// 16-unit readback chunk lent for its 8-unit part, B holds 16 units of scratch, and the frame root's limit is cut to
// what they are charged. In F's hook, B's stream region is refused for the root's credit (it waits), then F's hold asks
// the chunk's other 8 units of it: F and B both wait on credit only they hold, nothing else able to give it: a holder
// must end.
TEST(Delivery, AReadbackHoldsTopUpInAStalledScopeAnswersAHolderEnds) {
    Fixture f(DeviceClass::VulkanCore, units(128));
    Budget& budget = f.d().frameBudget();
    auto B = f.admit(16 * kUnit);
    ASSERT_TRUE(B);
    {  // the pool at its bound with two idle readback chunks, 96 and 16 units
        auto big = f.admit(0, 0, 96 * kUnit), small = f.admit(0, 0, 16 * kUnit);
        ASSERT_TRUE(big && small);
        big->release(), small->release();
    }
    auto F = f.admit(0, 0, 8 * kUnit);  // lent the 16-unit chunk at the bound, charged 8 units
    ASSERT_TRUE(F);
    budget.setLimit(24 * kUnit);  // the root's credit: what B and F are charged, no more
    Builder b;
    const uint32_t rb = b.readback(8 * kUnit);
    b.fill(rb);
    const PassGraph g = b.build();
    auto r = f.record(F, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    Refusal bAnswer, answer;
    bool hookRan = false, held = false;
    r->onSegment([&](SegmentEvent&) {
        hookRan = true;
        bAnswer = B->stream(1, 8 * kUnit).refused;  // a new chunk's credit the root cannot give: B waits
        Recording::ReadbackAnswer a = r->holdReadback(rb);
        held = a.hold != nullptr, answer = a.refused;
    });
    f.submitAll(r);
    f.t->completeAll();
    ASSERT_TRUE(hookRan);
    ASSERT_TRUE(bAnswer.waits()) << "B's region was not refused for the root's credit";
    EXPECT_FALSE(held);
    EXPECT_EQ(answer.action(), Refusal::Action::AHolderEnds)
        << "a readback top-up in a stalled scope was answered " << int(answer.action()) << ", not AHolderEnds";
    r.reset();
    F->release();
    B->release();
}

// A readback hold whose chunk's charge does not fit its frame's budget answers the caller's own remedy, never a wait
// (gpu.h, Refusal::Action::ReadsInHook): the bytes are readable only inside the hook, so the caller copies or consumes
// them there. Outside the hook, a hold is refused for good.
TEST(Delivery, AReadbackHoldItsBudgetCannotChargeAnswersReadsInHook) {
    Fixture f(DeviceClass::VulkanCore, units());
    Budget& budget = f.d().frameBudget();
    {  // the pool at its bound with two idle readback chunks, 48 and 16 units
        auto big = f.admit(0, 0, 48 * kUnit), small = f.admit(0, 0, 16 * kUnit);
        big->release(), small->release();
    }
    auto frame = f.admit(0, 0, 8 * kUnit);  // lent the 16-unit chunk at the bound, charged 8 units
    ASSERT_TRUE(frame);
    budget.setLimit(8 * kUnit);  // no room for the chunk's other 8 units
    Builder b;
    const uint32_t rb = b.readback(8 * kUnit);
    b.fill(rb);
    const PassGraph g = b.build();
    auto r = f.record(frame, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    Refusal answer;
    bool hookRan = false, readable = false, held = false;
    r->onSegment([&](SegmentEvent&) {
        hookRan = true;
        Recording::ReadbackAnswer a = r->holdReadback(rb);
        held = a.hold != nullptr, answer = a.refused;
        readable = !r->readback(rb).empty();
    });
    f.submitAll(r);
    f.t->completeAll();
    ASSERT_TRUE(hookRan);
    EXPECT_FALSE(held);
    EXPECT_EQ(answer.state(), Refusal::State::OwnEvent);
    EXPECT_EQ(answer.action(), Refusal::Action::ReadsInHook);
    EXPECT_FALSE(answer.ticket()) << "a readback refusal carried a ticket";
    EXPECT_TRUE(readable) << "the bytes were not readable in the hook whose hold was refused";
    EXPECT_TRUE(r->holdReadback(rb).refused.never()) << "a hold outside the hook was not refused for good";
    r.reset();
    frame->release();
}

// G1 on trace: a credit that comes while a gated call holds the gate makes the return to Normal owed to that call's
// exit; meanwhile no other call reserves beside it (its never-judgement rests on meeting no other maker). The device
// refuses a first range (it is gated); a second range enters under the gate and is held in its make; the derived
// budget's limit is raised (a credit under another root); a product then waits on the gate instead of reserving. The
// gated range is refused (a Wait: a device refusal itself never answers Never); the product's ticket is called as it
// leaves.
TEST(Room, G1ACreditUnderAGatedCallIsOwedToItsExit) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    Budget& rb = f.d().residentBudget();
    f.t->capMemory(f.t->liveBytes());
    auto first = f.d().allocate(rb, 4 * KiB, "first");  // under no pressure: the device is gated by it
    ASSERT_TRUE(first->refused().waits()) << first->refusal();
    core.armPark(detail::Core::ParkPoint::Create);
    std::shared_ptr<ResidentRange> gated;
    std::thread maker([&] { gated = f.d().allocate(rb, 4 * KiB, "gated"); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Create, 5000);
    Refusal beside;
    int called = 0;
    if (parked) {
        f.d().derivedBudget().setLimit(f.d().derivedBudget().limit() + 4 * KiB);  // a credit under another root
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4 * KiB, {}, "c"}}, "beside");
        beside = p->refused();
        if (beside.waits()) f.d().derivedBudget().whenRoom(beside.ticket(), [&] { ++called; });
        EXPECT_EQ(called, 0) << "the product was called while the gated call held the gate";
    }
    core.releasePark(detail::Core::ParkPoint::Create);
    maker.join();
    ASSERT_TRUE(parked);
    ASSERT_TRUE(beside.waits()) << "a call reserved beside a gated call after a credit under another root";
    EXPECT_TRUE(gated->refused().waits()) << gated->refusal();
    EXPECT_EQ(called, 1) << "the gate waiter was not called as the gated call left";
}

// The loan rule (gpu.h, Refusal::Action::LoansEnd), with no block in the loan: the pool at its bound only because of
// the frame's own loan (an idle 2 MiB scratch chunk lent to a 1 MiB frame at the bound) and a stream region needing a
// new chunk. The loan, with no block in it, is given back under the same lock and the request decided anew: a batch
// that retires it, a Wait its free answers, and the retry is served.
TEST(Room, AFramesOwnLoanWithNoBlockInItIsGivenBackAndTheRequestDecidedAnew) {
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(2 * MiB);
        ASSERT_TRUE(x);
        x->release();  // an idle 2 MiB scratch chunk: the pool at its bound
    }
    auto F = f.admit(1 * MiB);  // lent the 2 MiB chunk at the bound, charged 1 MiB
    ASSERT_TRUE(F);
    ASSERT_TRUE(detail::poolView(f.d(), fb).idle.empty());
    Frame::StreamAnswer a = F->stream(1, 512 * KiB);
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits()) << "the loan given back, the request decided anew answers a wait";
    const detail::PoolView v = detail::poolView(f.d(), fb);
    EXPECT_EQ(v.idle.size() + v.retiringChunks.size(), 1u) << "F's loan was not given back";
    std::atomic<int> calls{0};
    fb.whenRoom(a.refused.ticket(), [&] { ++calls; });
    f.d().reclaim();  // the given-back loan freed
    EXPECT_EQ(calls.load(), 1) << "the region's waiter was not called when its own loan's room came back";
    a = F->stream(1, 512 * KiB);
    EXPECT_FALSE(a.bytes.empty()) << "the region was not served once the loan's room came back";
    F->release();
}

// The loan rule with a block in the loan: the same pool, the frame's scratch slot placed in its lent chunk. The answer
// is OwnEvent(LoansEnd), no ticket; its caller ends the frame and readmits it without loans
// (Reservation::noLoan), and the redo's region is served.
TEST(Room, AFramesOwnLoanWithABlockInItAnswersLoansEndAndARedoWithoutLoansIsServed) {
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(2 * MiB);
        ASSERT_TRUE(x);
        x->release();
    }
    auto F = f.admit(1 * MiB);
    ASSERT_TRUE(F);
    Builder b;
    b.compute({{b.scratch(256 * KiB), W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = f.record(F, g);  // its scratch slot sits in the loan
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    Frame::StreamAnswer a = F->stream(1, 512 * KiB);
    ASSERT_TRUE(a.bytes.empty());
    EXPECT_EQ(a.refused.state(), Refusal::State::OwnEvent);
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::None) << "an OwnEvent carries no ticket";
    EXPECT_EQ(a.refused.bytes(), 0u);
    EXPECT_EQ(a.refused.action(), Refusal::Action::LoansEnd);
    EXPECT_FALSE(a.refused.ticket()) << "LoansEnd carried a ticket";
    r.reset();
    F->release();
    F.reset();
    Reservation redo;
    redo.scratch = 1 * MiB, redo.noLoan = true;
    Admission ad = f.d().admit(fb, redo);
    for (int i = 0; i < 2 && !ad.frame && ad.refused.waits(); ++i) {
        f.d().reclaim();  // with no loan, the pool's decision retires the old one (a batch)
        ad = f.d().admit(fb, redo);
    }
    ASSERT_TRUE(ad.frame) << ad.what;
    a = ad.frame->stream(1, 512 * KiB);
    EXPECT_FALSE(a.bytes.empty()) << "the redo without loans met a loan again";
    ad.frame->release();
}

// A placement's batch beside the frame's own blocked loan (D3; the model's "Batch beside the frame's own loan"): the
// pool at its bound holds the frame's 2 MiB scratch loan, a block in it, and an idle 1 MiB readback chunk. A stream
// region's new chunk does not fit, but sending the idle chunk to its free would make it fit: the decision schedules
// that batch, and the region waits for it (a Bound ticket), not LoansEnd: the frame is not ended for room the batch
// gives. Once the batch's free completes its waiter is called and the retry is served.
TEST(Room, APlacementsBatchBesideItsOwnBlockedLoanWaitsForTheBatchAndIsServed) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(2 * MiB);
        auto y = f.admit(0, 0, 1 * MiB);
        ASSERT_TRUE(x && y);
        x->release(), y->release();  // idle: a 2 MiB scratch chunk and a 1 MiB readback chunk, the pool at its bound
    }
    auto F = f.admit(1 * MiB);  // lent the 2 MiB scratch chunk at the bound, charged 1 MiB
    ASSERT_TRUE(F);
    ASSERT_EQ(detail::poolView(f.d(), fb).idle.size(), 1u) << "F was not lent the scratch chunk";
    Builder b;
    b.compute({{b.scratch(256 * KiB), W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = f.record(F, g);  // its scratch slot sits in the loan: the loan is blocked
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    Frame::StreamAnswer a = F->stream(1, 512 * KiB);
    ASSERT_TRUE(a.bytes.empty());
    EXPECT_NE(a.refused.action(), Refusal::Action::LoansEnd) << "a batch beside the frame's own loan ended the frame";
    ASSERT_TRUE(a.refused.waits()) << "the region did not wait for its batch";
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
    const detail::PoolView v = detail::poolView(f.d(), fb);
    EXPECT_EQ(v.idle.size(), 0u) << "the batch did not send the idle chunk to its free";
    std::atomic<int> calls{0};
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls.load(), 0);
    f.d().reclaim();  // the batch's free completes
    EXPECT_EQ(calls.load(), 1) << "the region's waiter was not called when its batch's free completed";
    a = F->stream(1, 512 * KiB);
    EXPECT_FALSE(a.bytes.empty()) << "the region was not served after its batch";
    r.reset();
    F->release();
}

// Reservation::noLoan holds for the frame's whole life (gpu.h): a chunk a placement needs is exact or fresh, never a
// larger idle chunk lent. The pool at its bound: an idle 2 MiB stream chunk and the frame's own 1 MiB of scratch. A
// stream region needs a new 512 KiB chunk. A frame admitted with loans is lent the 2 MiB chunk for it, and its next
// region then meets its own blocked loan (LoansEnd). A frame admitted without loans schedules the batch that retires
// the idle chunk instead and waits for it (a Bound ticket); once the reclaim step has freed it, both regions are
// served from fresh chunks of their own size, and no LoansEnd is met.
namespace {
void placementBesideALargerIdleChunk(bool noLoan) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(0, 2 * MiB);
        ASSERT_TRUE(x);
        x->release();
    }
    Reservation res;
    res.scratch = 1 * MiB, res.noLoan = noLoan;
    Admission ad = f.d().admit(fb, res);
    ASSERT_TRUE(ad.frame) << ad.what;
    auto F = ad.frame;
    detail::resetInstruments();
    Frame::StreamAnswer a = F->stream(1, 512 * KiB);
    if (!noLoan) {
        ASSERT_FALSE(a.bytes.empty()) << "a frame admitted with loans was not lent the idle chunk";
        EXPECT_GT(F->held(), F->reserved()) << "the region's chunk was not a loan";
        EXPECT_EQ(detail::instruments().loansDeclined, 0u);
        a = F->stream(2, 1 * MiB);
        ASSERT_TRUE(a.bytes.empty());
        EXPECT_EQ(a.refused.action(), Refusal::Action::LoansEnd) << "the control met no LoansEnd behind its own loan";
        F->release();
        return;
    }
    ASSERT_TRUE(a.bytes.empty()) << "a frame admitted without loans was served at the bound: lent?";
    EXPECT_LE(F->held(), F->reserved());
    ASSERT_TRUE(a.refused.waits()) << "the region did not wait for its batch";
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
    EXPECT_EQ(detail::poolView(f.d(), fb).idle.size(), 0u) << "the batch did not send the idle chunk to its free";
    EXPECT_EQ(detail::instruments().loansDeclined, 1u) << "the loan it declined was not counted";
    std::atomic<int> calls{0};
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls.load(), 0);
    f.d().reclaim();  // the batch's free completes: no holder ended
    EXPECT_EQ(calls.load(), 1) << "the region's waiter was not called when its batch's free completed";
    a = F->stream(1, 512 * KiB);
    ASSERT_FALSE(a.bytes.empty()) << "the region was not served after its batch";
    EXPECT_LE(F->held(), F->reserved()) << "a frame admitted without loans holds a chunk larger than its charge";
    a = F->stream(2, 1 * MiB);
    EXPECT_NE(a.refused.action(), Refusal::Action::LoansEnd) << "a frame admitted without loans met LoansEnd";
    EXPECT_FALSE(a.bytes.empty()) << "the second region was not served";
    EXPECT_LE(F->held(), F->reserved());
    F->release();
}
}  // namespace
TEST(Room, AFrameAdmittedWithLoansIsLentAPlacementsChunkAndMeetsLoansEnd) { placementBesideALargerIdleChunk(false); }
TEST(Room, AFrameAdmittedWithoutLoansBatchesForAPlacementsChunkAndNeverMeetsLoansEnd) {
    placementBesideALargerIdleChunk(true);
}

// A readback hold on a chunk a no-loan frame took at record is never refused for the chunk's uncharged rest
// (ReadsInHook): there is none. The pool at its bound with an idle 32 KiB readback chunk; the frame records a graph
// with an 8 KiB readback slot it reserved no readback for. Admitted with loans it is lent the 32 KiB chunk, charged
// 8 KiB, and with its budget lowered to what it holds, the hold is refused. Admitted without loans, its record waits
// for the batch that retires the idle chunk; recorded again after the reclaim step, its chunk is its slot's size and
// the hold is granted under the same lowered budget.
namespace {
void holdOnAChunkTakenAtRecord(bool noLoan) {
    DeviceOptions o;
    o.budgets.frame = 64 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(0, 0, 32 * KiB);
        ASSERT_TRUE(x);
        x->release();
    }
    Reservation res;
    res.scratch = 32 * KiB, res.noLoan = noLoan;
    Admission ad = f.d().admit(fb, res);
    ASSERT_TRUE(ad.frame) << ad.what;
    auto frame = ad.frame;
    Builder b;
    const uint32_t rb = b.readback(8 * KiB);
    b.fill(rb);
    const PassGraph g = b.build();
    auto r = f.record(frame, g);
    if (noLoan) {
        ASSERT_EQ(r->state(), RecordingState::Refused) << "a no-loan frame's readback chunk was served at the bound: lent?";
        ASSERT_TRUE(r->refused().waits()) << r->refusal();
        EXPECT_EQ(r->refused().obstacle(), RoomObstacle::Bound);
        std::atomic<int> calls{0};
        ASSERT_TRUE(fb.whenRoom(r->refused().ticket(), [&] { ++calls; }));
        r.reset();
        f.d().reclaim();
        EXPECT_EQ(calls.load(), 1) << "the record's waiter was not called when its batch's free completed";
        r = f.record(frame, g);
    }
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->held() > frame->reserved(), !noLoan);
    fb.setLimit(40 * KiB);  // what the frame is charged: no room for a lent chunk's other 24 KiB
    Refusal answer;
    bool hookRan = false;
    std::unique_ptr<ReadbackHold> hold;
    r->onSegment([&](SegmentEvent&) {
        hookRan = true;
        Recording::ReadbackAnswer a = r->holdReadback(rb);
        hold = std::move(a.hold), answer = a.refused;
    });
    f.submitAll(r);
    f.t->completeAll();
    ASSERT_TRUE(hookRan);
    if (noLoan) {
        EXPECT_TRUE(hold) << "a hold on a no-loan frame's chunk was refused";
        EXPECT_NE(answer.action(), Refusal::Action::ReadsInHook);
    } else {
        EXPECT_FALSE(hold);
        EXPECT_EQ(answer.action(), Refusal::Action::ReadsInHook) << "the control's hold on its lent chunk was granted";
    }
    hold.reset();
    r.reset();
    frame->release();
}
}  // namespace
TEST(Room, AHoldOnAChunkLentAtRecordIsRefusedForItsRest) { holdOnAChunkTakenAtRecord(false); }
TEST(Room, AHoldOnANoLoanFramesChunkTakenAtRecordIsNeverRefusedForItsRest) { holdOnAChunkTakenAtRecord(true); }

// The free a no-loan frame's placement waits for depends on no work of that frame's that is not yet submitted. The
// frame has submitted a recording (serial `s`, still in flight), holds a second one it has not submitted, and asks a
// region at the bound: its batch retires the idle chunk. With the device holding every free until `s` completes (as a
// backend whose submitted work still names the memory answers), the reclaim step leaves the free started and the
// region waits, not ended and not final. `s` completes, with nothing of the frame's submitted or ended since, and the
// next step frees the chunk: the waiter is called and the region served. The unsubmitted recording then goes as usual.
TEST(Room, ANoLoanFramesBatchWaitsOnlyForSubmittedWorkNeverItsOwnUnsubmitted) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(0, 2 * MiB);
        ASSERT_TRUE(x);
        x->release();
    }
    Reservation res;
    res.scratch = 1 * MiB, res.noLoan = true;
    Admission ad = f.d().admit(fb, res);
    ASSERT_TRUE(ad.frame) << ad.what;
    auto F = ad.frame;
    Builder b;
    b.compute({{b.scratch(128 * KiB), W, kStageCompute}});
    const PassGraph g = b.build();
    auto first = f.record(F, g), second = f.record(F, g);
    ASSERT_EQ(first->state(), RecordingState::Recording) << first->refusal();
    ASSERT_EQ(second->state(), RecordingState::Recording) << second->refusal();
    const Serial s = f.submitAll(first);  // in flight
    ASSERT_NE(s, 0u);
    f.t->holdFrees(s);
    Frame::StreamAnswer a = F->stream(1, 512 * KiB);
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits()) << "the region did not wait for its batch";
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
    std::atomic<int> calls{0};
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    f.d().reclaim();  // the free is asked and held behind `s`
    EXPECT_GE(f.t->heldFrees(), 1u) << "the device did not hold the batch's free";
    EXPECT_EQ(calls.load(), 0) << "the waiter was called before the free completed";
    Frame::StreamAnswer again = F->stream(1, 512 * KiB);
    ASSERT_TRUE(again.bytes.empty());
    EXPECT_TRUE(again.refused.waits()) << "a region waiting on a started free was ended or answered final";
    std::atomic<int> calls2{0};
    if (again.refused.waits()) fb.whenRoom(again.refused.ticket(), [&] { ++calls2; });
    ASSERT_TRUE(f.t->complete(s));  // the submitted work ends: nothing of the frame's was submitted or ended for it
    f.d().reclaim();
    EXPECT_GE(calls.load() + calls2.load(), 1) << "no waiter was called when the held free completed";
    a = F->stream(1, 512 * KiB);
    EXPECT_FALSE(a.bytes.empty()) << "the region was not served once the submitted work had ended";
    EXPECT_LE(F->held(), F->reserved());
    f.t->holdFrees(0);
    EXPECT_NE(f.submitAll(second), 0u) << second->refusal();
    f.t->completeAll();
    first.reset(), second.reset();
    F->release();
}

// The lowered-limit exception by name. A limit lowered below the pool stops new chunks, not the reuse of held ones:
// a loan commits there because it makes nothing new, while a no-loan frame's fresh chunk does not fit until the pool
// is back within its limit. The pool holds 8 MiB (the frame's 2 MiB of scratch, an idle 4 MiB stream chunk and a more
// recent idle 2 MiB one) when its limit is lowered to 4.5 MiB: the lowering sends the 4 MiB chunk to its free (the
// least recently used, enough to come within the limit) and keeps the 2 MiB one idle, in a pool that still holds 8 MiB
// until the reclaim step runs. A 512 KiB region then: a frame admitted with loans is lent the idle 2 MiB chunk at
// once. A frame admitted without loans waits on the free already started (it covers its chunk: no batch, the idle
// chunk stays); after the reclaim step the pool is within its limit and the region is served from a fresh chunk. It
// still finishes once the memory has returned, with no holder ended.
namespace {
void placementUnderALoweredLimit(bool noLoan) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(0, 4 * MiB), y = f.admit(0, 2 * MiB);
        ASSERT_TRUE(x && y);
        x->release(), y->release();  // the 4 MiB chunk the least recently used
    }
    Reservation res;
    res.scratch = 2 * MiB, res.noLoan = noLoan;
    Admission ad = f.d().admit(fb, res);
    ASSERT_TRUE(ad.frame) << ad.what;
    auto F = ad.frame;
    fb.setLimit(4 * MiB + 512 * KiB);
    detail::PoolView v = detail::poolView(f.d(), fb);
    ASSERT_EQ(v.idle.size(), 1u) << "the lowering was to keep the 2 MiB chunk idle";
    ASSERT_GT(v.held, v.limit) << "the pool is not over its lowered limit";
    ASSERT_EQ(v.retiring, 4 * MiB);
    Frame::StreamAnswer a = F->stream(1, 512 * KiB);
    if (!noLoan) {
        EXPECT_FALSE(a.bytes.empty()) << "a loan that makes nothing new did not commit under the lowered limit";
        EXPECT_GT(F->held(), F->reserved());
    } else {
        ASSERT_TRUE(a.bytes.empty()) << "a no-loan frame was served in a pool over its limit: lent?";
        ASSERT_TRUE(a.refused.waits()) << "the region was ended or answered final under the lowered limit";
        EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
        EXPECT_EQ(detail::poolView(f.d(), fb).idle.size(), 1u) << "a batch was scheduled though the started free covers it";
        std::atomic<int> calls{0};
        ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls.load(), 0);
        f.d().reclaim();  // the memory returns
        EXPECT_EQ(calls.load(), 1) << "the waiter was not called when the pool came back within its limit";
        v = detail::poolView(f.d(), fb);
        EXPECT_LE(v.held, v.limit);
        a = F->stream(1, 512 * KiB);
        EXPECT_FALSE(a.bytes.empty()) << "the no-loan frame's region was not served once the memory had returned";
        EXPECT_LE(F->held(), F->reserved());
    }
    F->release();
}
}  // namespace
TEST(Room, UnderALoweredLimitALoanCommitsBecauseItMakesNothingNew) { placementUnderALoweredLimit(false); }
TEST(Room, UnderALoweredLimitANoLoanFramesPlacementWaitsAndFinishesOnceMemoryReturns) {
    placementUnderALoweredLimit(true);
}

// Form S's stall answer with three independent holders (the model's caller; gpu.h, "Stalls"): A, B and D each hold
// 1 MiB under a child budget of 3 MiB, and each asks a stream region whose new chunk needs 512 KiB of credit the child
// lacks. A and B are refused while D does not wait (no stall: a Wait each, registered). D's refusal closes the stall:
// its own answer is AHolderEnds, no ticket, and the pass at its hold's end calls A's and B's waiters once each. While
// the scope stays stalled every call answers AHolderEnds (level-triggered; a retry ends and restarts waiting in one
// step). D ends (a survivor stays): A is served.
TEST(Room, AStallOfThreeHoldersCallsEachRegisteredWaiterOnceAndAnswersAHolderEndsWhileItLasts) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 3 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one), D = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame && D.frame);
    ASSERT_EQ(c->used(), c->limit());
    std::atomic<int> aCalls{0}, bCalls{0};
    Frame::StreamAnswer a = A.frame->stream(1, 512 * KiB);
    ASSERT_TRUE(a.refused.waits()) << "one waiting frame is never a stall";
    ASSERT_TRUE(c->whenRoom(a.refused.ticket(), [&] { ++aCalls; }));
    Frame::StreamAnswer b = B.frame->stream(1, 512 * KiB);
    ASSERT_TRUE(b.refused.waits()) << "a stall reported while D holds memory and does not wait";
    ASSERT_TRUE(c->whenRoom(b.refused.ticket(), [&] { ++bCalls; }));
    EXPECT_EQ(aCalls.load() + bCalls.load(), 0);
    Frame::StreamAnswer d = D.frame->stream(1, 512 * KiB);
    EXPECT_EQ(d.refused.state(), Refusal::State::OwnEvent);
    EXPECT_EQ(d.refused.action(), Refusal::Action::AHolderEnds);
    EXPECT_FALSE(d.refused.ticket());
    EXPECT_EQ(aCalls.load(), 1) << "the stall's pass did not call A's waiter once";
    EXPECT_EQ(bCalls.load(), 1) << "the stall's pass did not call B's waiter once";
    for (int i = 0; i < 2; ++i) {  // every call while it lasts
        a = A.frame->stream(1, 512 * KiB);
        EXPECT_EQ(a.refused.action(), Refusal::Action::AHolderEnds) << "A's retry, round " << i;
        b = B.frame->stream(1, 512 * KiB);
        EXPECT_EQ(b.refused.action(), Refusal::Action::AHolderEnds) << "B's retry, round " << i;
    }
    EXPECT_EQ(aCalls.load(), 1);
    EXPECT_EQ(bCalls.load(), 1);
    D.frame->release();  // the caller ends one holder; A and B survive
    a = A.frame->stream(1, 512 * KiB);
    EXPECT_FALSE(a.bytes.empty()) << "a survivor was not served after a holder ended";
    A.frame->release();
    B.frame->release();
}

// A mixed stall: A waits on its registered growth, B on a placement's credit, under a child budget both fill. B's
// refusal closes the stall: AHolderEnds to B (a waiter not on a growth), and A's growth stays registered (its done is not
// called) until room returns: B's end grants it.
TEST(Room, AMixedStallAnswersAHolderEndsAndKeepsTheGrowthRegistered) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame);
    std::atomic<int> done{0}, granted{0};
    ASSERT_EQ(A.frame->grow(kWholeFrame, 512 * KiB,
                            [&](bool g, const std::string&) {
                                ++done;
                                granted += g;
                            }),
              Grow::Waiting);
    Frame::StreamAnswer b = B.frame->stream(1, 512 * KiB);
    EXPECT_EQ(b.refused.action(), Refusal::Action::AHolderEnds) << "the mixed stall did not answer B";
    EXPECT_EQ(done.load(), 0) << "the growth was refused (or granted) in a stall not all on growths";
    B.frame->release();
    EXPECT_EQ(done.load(), 1);
    EXPECT_EQ(granted.load(), 1) << "B's end did not grant A's growth";
    A.frame->release();
}

// A placement held back by growth order inherits the obstacles of the growth it waits behind (the medium read of
// c33a3227d, finding 1; needplan::behindGrowths). A and B each hold 1 MiB of a 2.5 MiB child, the root with room to
// spare. A's 1 MiB grow waits (the child refuses it). B's 512 KiB stream region needs 512 KiB of extra credit, which
// the child could give, but A's growth is registered on its chain: refused with Growth. B is stuck while A is, so the
// stall is reported, mixed (A on a growth, B on a placement): AHolderEnds to B, and B's end serves A's growth. Had B
// taken no obstacle of A's, the closure would drop it, and A with it: neither told, both waiting for ever.
TEST(Room, APlacementHeldBehindAGrowthInheritsItsObstaclesAndTheStallIsReported) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB + 512 * KiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    std::atomic<int> done{0}, granted{0};
    ASSERT_EQ(A.frame->grow(kWholeFrame, 1 * MiB,
                            [&](bool g, const std::string&) {
                                ++done;
                                granted += g;
                            }),
              Grow::Waiting);
    const Frame::StreamAnswer b = B.frame->stream(1, 512 * KiB);
    ASSERT_TRUE(b.bytes.empty());
    EXPECT_EQ(b.refused.action(), Refusal::Action::AHolderEnds)
        << "the stall of a placement held behind a growth was not reported (obstacle "
        << int(b.refused.waits() ? b.refused.obstacle() : RoomObstacle::None) << ")";
    EXPECT_EQ(done.load(), 0) << "the growth was refused (or granted) in a stall not all on growths";
    B.frame->release();
    EXPECT_EQ(done.load(), 1);
    EXPECT_EQ(granted.load(), 1) << "B's end did not serve A's growth";
    A.frame->release();
}

// Growth order beside the frame root's own credit (pin 7, the model's O1): A's 3 MiB growth passes the root's credit
// left (2 MiB); B's younger 1 MiB growth fits it but waits behind A's (growths first, none overtakes an older one). B's
// registration closes a growth circle on the root's credit, where only A and B hold: the youngest registered growth,
// B's, is refused, and B's end serves A's.
TEST(Room, AYoungerGrowthThatFitsWaitsBehindAnOlderOneAndTheCircleRefusesTheYoungest) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(f.d().frameBudget(), one), B = f.d().admit(f.d().frameBudget(), one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    std::atomic<int> aDone{0}, aGranted{0}, bDone{0}, bGranted{0};
    ASSERT_EQ(A.frame->grow(kWholeFrame, 3 * MiB,
                            [&](bool g, const std::string&) {
                                ++aDone;
                                aGranted += g;
                            }),
              Grow::Waiting);
    const Grow b = B.frame->grow(kWholeFrame, 1 * MiB, [&](bool g, const std::string&) {
        ++bDone;
        bGranted += g;
    });
    EXPECT_NE(b, Grow::Granted) << "the younger growth overtook the older one on its chain";
    EXPECT_EQ(bDone.load(), 1) << "the growth circle did not refuse the youngest growth";
    EXPECT_EQ(bGranted.load(), 0);
    EXPECT_EQ(aDone.load(), 0) << "the older growth was answered";
    B.frame->release();
    EXPECT_EQ(aDone.load(), 1);
    EXPECT_EQ(aGranted.load(), 1) << "B's end did not serve A's growth";
    A.frame->release();
}

// The growth circle: A and B each hold 1 MiB of a 2 MiB child budget and each answered a frame-local deficit (a stream
// region larger than its reservation). Nothing is refused while only deficits wait. B's grow registers and closes the
// circle: the youngest registered growth (B's) is refused (done(false): end this frame), and B stops waiting. A's grow
// then waits with no second refusal while B still holds memory; B's end grants it.
TEST(Room, TheGrowthCircleRefusesTheYoungestRegisteredGrowthOnceAndItsEndServesTheOther) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame);
    Frame::StreamAnswer a = A.frame->stream(1, 1536 * KiB), b = B.frame->stream(1, 1536 * KiB);
    ASSERT_TRUE(a.refused.waits() && b.refused.waits()) << "a frame-local deficit answers a wait";
    std::atomic<int> aDone{0}, aGranted{0}, bDone{0}, bGranted{0};
    const Grow bg = B.frame->grow(1, 512 * KiB, [&](bool g, const std::string&) {
        ++bDone;
        bGranted += g;
    });
    EXPECT_NE(bg, Grow::Granted);
    EXPECT_EQ(bDone.load(), 1) << "the circle did not refuse the youngest registered growth";
    EXPECT_EQ(bGranted.load(), 0);
    ASSERT_EQ(A.frame->grow(1, 512 * KiB,
                            [&](bool g, const std::string&) {
                                ++aDone;
                                aGranted += g;
                            }),
              Grow::Waiting);
    EXPECT_EQ(aDone.load(), 0) << "a second growth refused while the first refused frame still holds memory";
    B.frame->release();  // its caller's step: the end the refusal asked for
    EXPECT_EQ(aDone.load(), 1);
    EXPECT_EQ(aGranted.load(), 1) << "B's end did not serve A's growth";
    A.frame->release();
}

// A registered growth waits on through its frame's other calls (the medium read of ae72c4742, finding 1): A and B each
// hold 1 MiB of a full 2 MiB child, A's as a stream region. A registers a 512 KiB grow, then asks for its region again
// (served from what it holds). B's 512 KiB grow registers and closes the circle: both wait to grow where only they
// hold, so the youngest registered growth, B's, is refused. Had A's call ended A's waiting, the circle would count one
// waiter and neither growth would ever be answered.
TEST(Room, ARegisteredGrowthStillWaitsAfterItsFrameAsksForWhatItHolds) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation a1, b1;
    a1.stream = 1 * MiB, b1.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, a1), B = f.d().admit(*c, b1);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    ASSERT_FALSE(A.frame->stream(1, 512 * KiB).bytes.empty()) << "A's region was not served from its reservation";
    std::atomic<int> aDone{0}, bDone{0}, bGranted{0};
    ASSERT_EQ(A.frame->grow(kWholeFrame, 512 * KiB, [&](bool, const std::string&) { ++aDone; }), Grow::Waiting);
    ASSERT_FALSE(A.frame->stream(1, 512 * KiB).bytes.empty()) << "A's region, which it holds, was not served";
    ASSERT_EQ(B.frame->grow(kWholeFrame, 512 * KiB,
                            [&](bool g, const std::string&) {
                                ++bDone;
                                bGranted += g;
                            }),
              Grow::Waiting);
    EXPECT_EQ(bDone.load(), 1) << "the circle of two registered growths was not refused: A's call ended its waiting";
    EXPECT_EQ(bGranted.load(), 0);
    EXPECT_EQ(aDone.load(), 0);
    B.frame->release();  // the end the refusal asked for: A's growth is served
    EXPECT_EQ(aDone.load(), 1);
    A.frame->release();
}

// A local deficit its frame's own room has answered closes no growth circle (the medium read of ae72c4742, finding 2):
// A and B each hold 1 MiB of a full 2 MiB child. A's first recording places a 1 MiB scratch slot in A's reservation; a
// second one needs another and answers a frame-local deficit (a Frame ticket). The first recording ends, returning its
// slot: the deficit's ticket wakes (A's room came back), no growth registered and no callback. B's 512 KiB grow then
// waits alone (A no longer waits): nothing is refused. A's ticket, registered late, is called at once, and its retry
// fits with no growth. Counted as waiting to grow, A's answered deficit would close the circle with B, whose growth
// would be refused (done(false)).
TEST(Room, ALocalDeficitItsOwnRoomAnsweredClosesNoGrowthCircle) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    Builder b;
    b.compute({{b.scratch(1 * MiB), W, kStageCompute}});
    const PassGraph g = b.build();
    auto first = f.d().record(A.frame, g);
    ASSERT_EQ(first->state(), RecordingState::Recording) << first->refusal();
    auto second = f.d().record(A.frame, g);
    ASSERT_EQ(second->state(), RecordingState::Refused);
    ASSERT_TRUE(second->refused().waits()) << second->refusal();
    ASSERT_EQ(second->refused().obstacle(), RoomObstacle::Frame) << second->refusal();
    const RoomTicket deficit = second->refused().ticket();
    second.reset();
    first.reset();  // its slot back: A's room came back, which answers the deficit
    std::atomic<int> bDone{0}, bGranted{0};
    ASSERT_EQ(B.frame->grow(kWholeFrame, 512 * KiB,
                            [&](bool g2, const std::string&) {
                                ++bDone;
                                bGranted += g2;
                            }),
              Grow::Waiting);
    EXPECT_EQ(bDone.load(), 0) << "B's growth was refused in a circle with A's answered deficit";
    int late = 0;
    ASSERT_TRUE(c->whenRoom(deficit, [&] { ++late; }));
    EXPECT_EQ(late, 1) << "A's deficit ticket, registered after its room came back, was not called at once";
    auto retry = f.d().record(A.frame, g);
    EXPECT_EQ(retry->state(), RecordingState::Recording) << retry->refusal();
    EXPECT_EQ(bDone.load(), 0);
    retry.reset();
    A.frame->release();  // c's credit back: B's growth is served
    EXPECT_EQ(bDone.load(), 1);
    EXPECT_EQ(bGranted.load(), 1);
    B.frame->release();
}

// A stale ticket's wake ends no waiting (the medium read of c33a3227d, finding 2): under a 2 MiB child A holds 1 MiB and
// B starts empty. B's 1 MiB stream region answers a frame-local deficit (a Frame ticket, kept); B grows 1 MiB, granted
// (its generation moves), then registers a further 512 KiB grow, which waits. B's old Frame ticket, registered now,
// wakes at once (its generation moved), but B waits on its growth, not on that refusal: it stays waiting. A's 512 KiB
// grow then closes the circle, and exactly one of the two growths is refused. Had the stale wake cleared B's waiting,
// the judgement's fast path would see one waiting frame and refuse neither: both growths waiting for ever.
TEST(Room, AStaleTicketsWakeEndsNoWaitingAndTheGrowthCircleIsStillRefused) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, Reservation{});
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    const Frame::StreamAnswer b = B.frame->stream(1, 1 * MiB);  // more than B's reservation: a frame-local deficit
    ASSERT_TRUE(b.refused.waits());
    ASSERT_EQ(b.refused.obstacle(), RoomObstacle::Frame);
    ASSERT_EQ(B.frame->grow(1, 1 * MiB, nullptr), Grow::Granted);
    std::atomic<int> aDone{0}, aGranted{0}, bDone{0}, bGranted{0};
    ASSERT_EQ(B.frame->grow(2, 512 * KiB,
                            [&](bool g, const std::string&) {
                                ++bDone;
                                bGranted += g;
                            }),
              Grow::Waiting);
    int stale = 0;
    ASSERT_TRUE(c->whenRoom(b.refused.ticket(), [&] { ++stale; }));
    EXPECT_EQ(stale, 1) << "the stale Frame ticket was not called at once (its frame's generation moved)";
    ASSERT_EQ(A.frame->grow(1, 512 * KiB,
                            [&](bool g, const std::string&) {
                                ++aDone;
                                aGranted += g;
                            }),
              Grow::Waiting);
    EXPECT_EQ(aDone.load() + bDone.load(), 1)
        << "the growth circle was not refused: the stale wake cleared B's waiting while its growth waited";
    EXPECT_EQ(aGranted.load() + bGranted.load(), 0);
    if (aDone.load()) A.frame->release();
    if (bDone.load()) B.frame->release();
    if (!aDone.load()) A.frame->release();
    if (!bDone.load()) B.frame->release();
}

// The fast path: a single waiting frame is never reported, however often it retries (a Wait each time), beside a
// frame that holds the rest of the child's credit and does not wait.
TEST(Room, ASingleWaitingFrameIsNeverAStall) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame);
    for (int i = 0; i < 3; ++i) {
        const Frame::StreamAnswer a = A.frame->stream(1, 512 * KiB);
        EXPECT_TRUE(a.refused.waits()) << "round " << i << ": a single waiting frame was answered other than a wait";
    }
    A.frame->release();
    B.frame->release();
}

// A lineage's shape is the request's exact bytes (the medium read of c33a3227d, finding 3): 256 and 255 bytes are one
// charge (both align to 256) but two requests. A 256-byte range refused by a gated entry hands back its lineage; the
// same request presenting it, with nothing moved and nothing else able to come back, gets its standing refusal (Never),
// while a 255-byte request presenting it is an arrival: a gated entry, which the device refuses with a wait.
TEST(Room, ALineagesShapeIsTheExactBytesSoAnotherSizeOfTheSameChargeArrives) {
    Fixture f;
    f.t->capMemory(f.t->liveBytes());
    auto r = f.d().allocate(f.d().residentBudget(), 256, "r");  // gates the device (entered in Normal: no lineage)
    ASSERT_TRUE(r->refused().waits()) << r->refusal();
    r = f.d().allocate(f.d().residentBudget(), 256, "r");  // a gated entry, refused: its lineage
    ASSERT_TRUE(r->refused().waits() && r->refused().lineage()) << r->refusal();
    const Lineage l = r->refused().lineage();
    auto same = f.d().allocate(f.d().residentBudget(), 256, "same", l);
    EXPECT_TRUE(same->refused().never()) << "the same request presenting its lineage was not held back: " << same->refusal();
    auto other = f.d().allocate(f.d().residentBudget(), 255, "other", l);
    EXPECT_TRUE(other->refused().waits())
        << "255 bytes presenting 256 bytes' lineage got that lineage's standing refusal: " << other->refusal();
}

// These distinct (stream key, bytes) pairs had the same request digest and both need a 72 GiB chunk. Only
// credit grows here: the trace cap refuses every make before allocating. A fresh request must not inherit Never.
TEST(Room, AStreamRequestDoesNotInheritAnotherKeysStandingRefusal) {
    constexpr uint64_t gib = uint64_t(1) << 30;
    DeviceOptions o;
    o.budgets.frame = 80 * gib;
    Fixture f(DeviceClass::VulkanCore, o);
    auto frame = f.admit();
    ASSERT_TRUE(frame);
    f.t->capMemory(f.t->liveBytes());
    ASSERT_EQ(frame->grow(kWholeFrame, 72 * gib, nullptr), Grow::Granted);
    constexpr uint64_t bytes = 64 * gib + 1;
    ASSERT_TRUE(frame->stream(0x02000000, bytes).refused.waits());
    ASSERT_TRUE(frame->stream(0x02000000, bytes).refused.waits());  // gated refusal
    const auto other = frame->stream(0x03000000, bytes ^ 0x1d700000eull);
    EXPECT_FALSE(other.refused.never());
    EXPECT_TRUE(other.refused.waits());
    frame->release();
}

// A 256-byte allocation and staging a 258-byte range once had the same lineage digest. Lifting the trace cap
// moves no return or credit: a held retry still waits, but staging is a different operation and must make memory.
TEST(Room, StagingDoesNotInheritAnAllocationsStandingRefusal) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    auto target = f.d().allocate(rb, 258, "target");
    ASSERT_EQ(target->state(), RangeState::Allocated);
    f.t->capMemory(f.t->liveBytes());
    ASSERT_TRUE(f.d().allocate(rb, 256, "first")->refused().waits());
    auto gated = f.d().allocate(rb, 256, "gated");
    ASSERT_TRUE(gated->refused().lineage()) << gated->refusal();
    f.t->capMemory(~uint64_t(0));
    auto copy = f.d().stage(target, gated->refused().lineage());
    EXPECT_EQ(copy->bytes().size(), 258u) << copy->refusal();
}

// Separate one field at a time, with no help from the digest. For the record compare independently built
// descriptors as well: neither the digest alone nor the list's identity is the request.
TEST(Room, EqualDigestsDoNotHideDifferentFixedFieldsOrPlacementWords) {
    using namespace detail;
    const auto distinct = [](LineageShape a, LineageShape b) {
        b.digest = a.digest;
        EXPECT_NE(a, b);
    };
    const auto bytes = [](LineageOp op, uint64_t n) { return fixedShape(op, std::array{n}); };
    distinct(bytes(LineageOp::Allocate, 256), bytes(LineageOp::Stage, 256));
    for (LineageOp op : {LineageOp::Allocate, LineageOp::Stage}) distinct(bytes(op, 255), bytes(op, 256));
    const TextureDesc base{Format::RGBA8Unorm, 16, 16, 1, 1, 1, kTexStorage};
    const auto texture = [](const TextureDesc& t) { return fixedShape(LineageOp::Texture, textureWords(t)); };
    TextureDesc other = base;
    other.format = Format::R32Uint;
    distinct(texture(base), texture(other));
    for (auto field : {&TextureDesc::width, &TextureDesc::height, &TextureDesc::layers, &TextureDesc::levels,
                       &TextureDesc::samples, &TextureDesc::usage}) {
        other = base;
        ++(other.*field);
        distinct(texture(base), texture(other));
    }
    const auto record = [](uint64_t size) {
        auto list = std::make_shared<FrameRequest::Placements>();
        list->words = {uint64_t(MemKind::Scratch), size, 256};
        return FrameRequest{0, 0, std::move(list)};
    };
    EXPECT_EQ(record(256), record(256));
    EXPECT_NE(record(256), record(255));
}

TEST(Room, StreamKeyAndExactBytesEachDistinguishRequestsInOneChunkClass) {
    for (bool changeKey : {false, true}) {
        Fixture f;
        auto frame = f.admit();
        ASSERT_TRUE(frame);
        f.t->capMemory(f.t->liveBytes());
        ASSERT_TRUE(frame->stream(1, 256).refused.waits());
        ASSERT_TRUE(frame->stream(1, 256).refused.waits());
        EXPECT_TRUE(frame->stream(changeKey ? 2 : 1, changeKey ? 256 : 255).refused.waits());
        frame->release();
    }
}

// A permutation leaves both the total and count alone; a one-byte change can leave even each charge alone.
TEST(Room, AProductsLineageDistinguishesPermutationsAndSmallSizeChanges) {
    Fixture f;
    f.t->capMemory(f.t->liveBytes());
    const auto make = [&](uint64_t a, uint64_t b, Lineage retryOf) {
        return f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, a, {}, "a"}, {SlotKind::Bytes, b, {}, "b"}},
                             "p", retryOf);
    };
    ASSERT_TRUE(make(256, 255, {})->refused().waits());
    auto gated = make(256, 255, {});
    ASSERT_TRUE(gated->refused().lineage()) << gated->refusal();
    const Lineage l = gated->refused().lineage();
    EXPECT_TRUE(make(256, 255, l)->refused().never());
    EXPECT_TRUE(make(255, 256, l)->refused().waits());
    EXPECT_TRUE(make(256, 254, l)->refused().waits());
}

// The two unbounded list shapes share a mixer. Force a collision of the first digest, then of the second too:
// only a third list with a different count must still be distinguished under the double collision.
TEST(Room, AListsSecondDigestAndCountStandBehindItsFirst) {
    using namespace detail;
    std::vector<ComponentDesc> parts{{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 255, {}, "b"}};
    const auto a = listShape(LineageOp::Product, parts);
    std::swap(parts[0], parts[1]);
    auto b = listShape(LineageOp::Product, parts);
    b.digest = a.digest;
    EXPECT_NE(a, b);
    parts.pop_back();
    auto c = listShape(LineageOp::Product, parts);
    c.digest = a.digest;
    c.fields[1] = a.fields[1];
    EXPECT_NE(a, c);
}

// Structured lists often change only the last size or exchange two adjacent components. Both digests should
// diffuse even these changes across the word, not leave most bits predictable (a single FNV round did).
TEST(Room, BothListDigestsMixSmallChangesAndAdjacentSwaps) {
    using namespace detail;
    constexpr uint32_t pairs = 4096;
    for (bool swap : {false, true}) {
        uint32_t first = 0, second = 0;
        std::vector<PlaneDesc> list{{SlotKind::Bytes, 0, {}}, {SlotKind::Bytes, 0, {}}};
        for (uint32_t i = 1; i <= pairs; ++i) {
            list[0].bytes = i, list[1].bytes = i + 1;
            const auto a = listShape(LineageOp::Surface, list);
            if (swap) std::swap(list[0], list[1]);
            else ++list[1].bytes;
            const auto b = listShape(LineageOp::Surface, list);
            ASSERT_NE(a, b) << "swap=" << swap << ", i=" << i;
            first += std::popcount(a.digest ^ b.digest);
            second += std::popcount(a.fields[1] ^ b.fields[1]);
        }
        EXPECT_GE(first, 24 * pairs) << "swap=" << swap;
        EXPECT_GE(second, 24 * pairs) << "swap=" << swap;
    }
}

// The lineage value (gpu.h, Lineage): under pressure, a retry presenting its refusal's value with nothing the gate
// reads moved makes no entry (the standing refusal: no make, though the device would now take it: an external lift is
// no event); the same call without it, or with another shape's or root's value, is an arrival and makes.
TEST(Room, ARetryPresentingItsLineageIsHeldBackAndAnArrivalMakes) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    f.t->capMemory(f.t->liveBytes());
    auto first = f.d().allocate(rb, 4 * KiB, "r");  // under no pressure: it gates the device
    ASSERT_TRUE(first->refused().waits());
    auto gated = f.d().allocate(rb, 4 * KiB, "r");  // an arrival, gated: a gated entry the device refuses
    ASSERT_TRUE(gated->refused().waits()) << gated->refusal();
    const Lineage l = gated->refused().lineage();
    ASSERT_TRUE(l) << "a refusal after a gated entry handed back no lineage";
    f.t->capMemory(~uint64_t(0));  // memory from outside the layer: no event
    const uint64_t made = f.t->allocationsMade();
    auto held = f.d().allocate(rb, 4 * KiB, "r", l);
    EXPECT_EQ(held->state(), RangeState::Refused) << "a retry presenting its lineage, nothing moved, made an entry";
    EXPECT_TRUE(held->refused().waits()) << held->refusal();
    EXPECT_EQ(f.t->allocationsMade(), made);
    auto otherShape = f.d().allocate(rb, 8 * KiB, "r", l);
    EXPECT_EQ(otherShape->state(), RangeState::Allocated) << "another shape's value was not an arrival";
    auto otherRoot = f.d().allocate(f.d().derivedBudget(), 4 * KiB, "r", l);
    EXPECT_EQ(otherRoot->state(), RangeState::Allocated) << "another root's value was not an arrival";
    auto arrival = f.d().allocate(rb, 4 * KiB, "r");
    EXPECT_EQ(arrival->state(), RangeState::Allocated) << "the same call without its value was not an arrival";
}

// Two concurrent resizes (pin 5, the model's D9: production's order and charge): while R1 is in flight, the product is
// busy, so a second resize R2 waits on the budget (the root's marks, which R1's exit moves), but one larger than the
// budget can ever hold is refused for good first, busy or not; and R1 holds its whole new size from its reservation
// until it publishes, the old generation still charged beside it, which goes as R1 publishes (nothing binds it).
TEST(Room, ASecondResizeWaitsWhileTheFirstIsInFlightAndNeverIsJudgedFirst) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    Budget& derived = f.d().derivedBudget();  // 64 KiB
    auto p = f.d().product(derived, {{SlotKind::Bytes, 4 * KiB, {}, "p"}}, "p");
    ASSERT_EQ(derived.used(), 4 * KiB);
    core.armPark(detail::Core::ParkPoint::Create);
    Refusal first;
    std::thread t([&] { first = p->resize(0, 16 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Create, 5000);
    uint64_t during = 0;
    Refusal second, tooLarge;
    if (parked) {
        during = derived.used();
        second = p->resize(0, 8 * KiB);
        tooLarge = p->resize(0, 128 * KiB);
    }
    core.releasePark(detail::Core::ParkPoint::Create);
    t.join();
    ASSERT_TRUE(parked) << "R1 made nothing outside the lock";
    EXPECT_EQ(during, 4 * KiB + 16 * KiB) << "R1's whole new size is not held beside the old generation in flight";
    EXPECT_TRUE(second.waits()) << "a second resize while one is in flight did not wait";
    EXPECT_EQ(second.obstacle(), RoomObstacle::Budget);
    EXPECT_TRUE(tooLarge.never()) << "one larger than the budget can ever hold was judged busy before never";
    EXPECT_TRUE(resized(first)) << "R1 was not served";
    EXPECT_EQ(derived.used(), 16 * KiB) << "the old generation's charge did not go as R1 published";
    std::atomic<int> calls{0};
    ASSERT_TRUE(derived.whenRoom(second.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls.load(), 1) << "R1's exit did not call the second resize's waiter";
    EXPECT_TRUE(resized(p->resize(0, 8 * KiB)));
}

// The placement arm of a limit lowered before an unstarted make (pin 6; M2's admission arm,
// FramePool.ALimitLoweredBeforeAnUnstartedMakeUndoesTheAdmission): F's stream region reserves a fresh 512 KiB chunk in
// the pool and is held before its make (ParkPoint::Reserved); the root's limit is cut.
//  - Below the request (F's reservation with the region's credit): nothing made, and the region waits on the pool's
//    bound, a ticket on the marks before the cut, called as it registers; its retry answers never, deciding against
//    the limit then (gpu.h, Refusal: Never only from the state at the moment of the answer).
//  - To the request but below what the pool holds (an idle readback chunk beside it): the same ticket, called as it
//    registers; nothing is made past the limit.
TEST(FramePool, ALimitLoweredBeforeAPlacementsUnstartedMakeAnswersTheRegion) {
    for (const bool below : {true, false}) {
        SCOPED_TRACE(below ? "cut below the request" : "cut below the pool");
        DeviceOptions o;
        o.budgets.frame = 3 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        {
            auto x = f.admit(0, 0, 1 * MiB);  // an idle readback chunk: no match for the region
            ASSERT_TRUE(x);
            x->release();
        }
        auto F = f.admit(1 * MiB);
        ASSERT_TRUE(F);
        const uint64_t made = f.t->framePool().made;
        core.armPark(detail::Core::ParkPoint::Reserved);
        Frame::StreamAnswer a;
        std::thread t([&] { a = F->stream(1, 512 * KiB); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Reserved, 5000);
        if (parked) fb.setLimit(below ? 1 * MiB + 256 * KiB : 2 * MiB);
        core.releasePark(detail::Core::ParkPoint::Reserved);
        t.join();
        ASSERT_TRUE(parked) << "the region reserved no fresh chunk";
        EXPECT_TRUE(a.bytes.empty()) << "a chunk was made past the lowered limit";
        EXPECT_EQ(f.t->framePool().made, made) << "the region's chunk was made";
        ASSERT_TRUE(a.refused.waits()) << "the cut was answered Never from the request its make sampled";
        EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
        int calls = 0;
        ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls, 1) << "the cut's ticket, on the marks before it, was not called as it registered";
        if (below) {
            const Frame::StreamAnswer retry = F->stream(1, 512 * KiB);
            EXPECT_TRUE(retry.bytes.empty());
            EXPECT_TRUE(retry.refused.never()) << "cut below the request, its retry was not answered never";
        }
        EXPECT_EQ(detail::poolView(f.d(), fb).growing, 0u);
        F->release();
    }
}

// A cut a placement's make met is answered before its credit is decided again (the medium read of ae72c4742, finding
// 4): G and F each hold 1 MiB of scratch under a 3 MiB frame root; F's 512 KiB stream region reserves a fresh chunk
// and is held before its make (ParkPoint::Reserved); the root is cut to 2 MiB, below what the pool holds and below
// F's request with its credit (`growth`: a growth of G's registers in the gap too). F's region waits on the pool's
// bound with a ticket on the marks before the cut, called as it registers, and nothing is made; decided again, F's
// retry would wait for credit (or behind the growth) on the marks after the cut, which nothing need move.
TEST(FramePool, ACutAPlacementsMakeMetIsAnsweredBeforeItsCreditIsDecidedAgain) {
    for (const bool growth : {false, true}) {
        SCOPED_TRACE(growth ? "a growth registered in the gap" : "the credit cut");
        DeviceOptions o;
        o.budgets.frame = 3 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        auto G = f.admit(1 * MiB), F = f.admit(1 * MiB);
        ASSERT_TRUE(G && F);
        const uint64_t made = f.t->framePool().made;
        std::atomic<int> gDone{0};
        core.armPark(detail::Core::ParkPoint::Reserved);
        Frame::StreamAnswer a;
        std::thread t([&] { a = F->stream(1, 512 * KiB); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Reserved, 5000);
        if (parked) {
            fb.setLimit(2 * MiB);
            if (growth) EXPECT_EQ(G->grow(kWholeFrame, 256 * KiB, [&](bool, const std::string&) { ++gDone; }), Grow::Waiting);
        }
        core.releasePark(detail::Core::ParkPoint::Reserved);
        t.join();
        ASSERT_TRUE(parked) << "the region reserved no fresh chunk";
        EXPECT_TRUE(a.bytes.empty()) << "a chunk was made past the lowered limit";
        EXPECT_EQ(f.t->framePool().made, made) << "the region's chunk was made";
        ASSERT_TRUE(a.refused.waits()) << "the cut's answer is Never though the request fits the new limit";
        EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound) << "the cut's undo answered as a placement decided again";
        int calls = 0;
        ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls, 1) << "the cut's ticket, on the marks before it, was not called as it registered";
        F->release();
        G->release();
    }
}

// An unclaimed placement's ticket is sampled before its chunk's retire (the model's fifth finding of the medium read
// of ae72c4742): G and F each hold 1 MiB of scratch under a 3 MiB frame root. F's 512 KiB stream region's chunk is
// made, and held before F's retry takes it (ParkPoint::Claimed); the root is cut to 2 MiB, below F's credit. F's
// retry is refused for credit, and the call's exit retires the chunk it made and did not take (a marked change): the
// refusal's ticket, on the marks before that, is called as it registers. F's immediate retry is refused for credit
// again before it makes anything, with a fresh wait.
TEST(FramePool, AnUnclaimedPlacementsTicketIsCalledAtOnceAndItsRetryWaitsAfresh) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    auto G = f.admit(1 * MiB), F = f.admit(1 * MiB);
    ASSERT_TRUE(G && F);
    core.armPark(detail::Core::ParkPoint::Claimed);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
    if (parked) fb.setLimit(2 * MiB);
    core.releasePark(detail::Core::ParkPoint::Claimed);
    t.join();
    ASSERT_TRUE(parked) << "the region's chunk was not made";
    ASSERT_TRUE(a.bytes.empty()) << "the region was placed past the lowered limit";
    ASSERT_TRUE(a.refused.waits()) << "refused for good though the request fits the root's limit";
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Budget);
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the ticket, on the marks before the unclaimed chunk's retire, was not called as it registered";
    const uint64_t made = f.t->framePool().made;
    const Frame::StreamAnswer again = F->stream(1, 512 * KiB);
    EXPECT_TRUE(again.bytes.empty());
    ASSERT_TRUE(again.refused.waits());
    EXPECT_EQ(again.refused.obstacle(), RoomObstacle::Budget);
    EXPECT_EQ(f.t->framePool().made, made) << "the retry made a chunk";
    int fresh = 0;
    ASSERT_TRUE(fb.whenRoom(again.refused.ticket(), [&] { ++fresh; }));
    EXPECT_EQ(fresh, 0) << "the retry's fresh wait was called at registration with nothing moved";
    G->release();  // credit back under the root: the waiter is called
    EXPECT_EQ(fresh, 1);
    F->release();
}

// A growth's callback is taken in without a copy, and registered only once nothing left can throw (the medium read of
// 366932730, finding 2): A and B each hold 1 MiB of a full 2 MiB child. A's 512 KiB grow passes a callback whose copy
// throws: the grow waits (no throw), and B's end serves it, calling the callback once. Copied after the registration,
// the throw would leave a registered growth with no callback, counted as a waiter for a grow that failed.
TEST(Room, AGrowthsCallbackIsTakenInWithoutACopyAndRegisteredWhole) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    struct ThrowsWhenCopied {
        std::shared_ptr<std::atomic<int>> calls;
        std::shared_ptr<std::atomic<bool>> armed;
        ThrowsWhenCopied(std::shared_ptr<std::atomic<int>> c, std::shared_ptr<std::atomic<bool>> a)
            : calls(std::move(c)), armed(std::move(a)) {}
        ThrowsWhenCopied(const ThrowsWhenCopied& o) : calls(o.calls), armed(o.armed) {
            if (*armed) throw std::runtime_error("the callback's copy threw");
        }
        ThrowsWhenCopied(ThrowsWhenCopied&&) = default;
        void operator()(bool, const std::string&) const { ++*calls; }
    };
    auto calls = std::make_shared<std::atomic<int>>(0);
    auto armed = std::make_shared<std::atomic<bool>>(false);
    std::function<void(bool, const std::string&)> done{ThrowsWhenCopied(calls, armed)};
    *armed = true;
    Grow g = Grow::Refused;
    ASSERT_NO_THROW(g = A.frame->grow(kWholeFrame, 512 * KiB, std::move(done))) << "the grow copied its callback";
    *armed = false;
    EXPECT_EQ(g, Grow::Waiting);
    EXPECT_EQ(detail::waitingFrames(f.d()), 1u) << "the waiting growth is not counted once";
    B.frame->release();  // c's credit back: A's growth is served
    EXPECT_EQ(calls->load(), 1) << "the served growth's callback was not called once";
    EXPECT_EQ(detail::waitingFrames(f.d()), 0u);
    A.frame->release();
}

// A frame whose last handle goes without a release ends its waiting (the medium read of 366932730, finding 3): A and B
// each hold 512 KiB of a full 1 MiB child, and each one's 256 KiB stream region, past its reservation, waits for
// credit (no growth, no callback). Both handles are dropped: neither frame waits any more, and the count the stall's
// fast path reads is back to none; a frame that then waits alone is the one waiter. Left counted, two such drops would
// defeat the fast path for good.
TEST(Room, AFrameDroppedWithoutAReleaseEndsItsWaiting) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 1 * MiB);
    ASSERT_TRUE(c);
    Reservation half;
    half.scratch = 512 * KiB;
    Admission A = f.d().admit(*c, half), B = f.d().admit(*c, half);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    const Frame::StreamAnswer a = A.frame->stream(1, 256 * KiB), b = B.frame->stream(1, 256 * KiB);
    ASSERT_TRUE(a.bytes.empty() && b.bytes.empty());
    ASSERT_TRUE(a.refused.waits() && b.refused.state() != Refusal::State::None);
    ASSERT_EQ(detail::waitingFrames(f.d()), 2u);
    A.frame.reset(), B.frame.reset();  // their last handles: no release() call
    EXPECT_EQ(detail::waitingFrames(f.d()), 0u) << "a frame dropped without a release is still counted as waiting";
    // The fast path survives: a frame that then waits alone is the one waiter (fewer than two: no stall judged).
    Admission C = f.d().admit(*c, half);
    ASSERT_TRUE(C.frame) << C.what;
    ASSERT_TRUE(C.frame->stream(1, 1 * MiB).refused.waits());  // past its reservation: a frame-local deficit
    EXPECT_EQ(detail::waitingFrames(f.d()), 1u) << "the dropped frames still count beside the one waiting";
    C.frame->release();
}

// A met cut is answered before the placement's local reservation is checked again (the medium read of 366932730,
// finding 4): G and F each hold 1 MiB of scratch under a 3 MiB frame root; F's 512 KiB stream region reserves a fresh
// chunk and is held before its make (ParkPoint::Reserved). Meanwhile a recording on F takes 1 MiB of scratch from F's
// arena, and stays live (F's reservation now fully used), and the root is cut to 2 MiB. F's region waits on the pool's
// bound with a ticket on the marks before the cut, called as it registers, nothing made; its placement replayed, the
// frame-local check would answer a Frame ticket instead.
TEST(FramePool, ACutAPlacementsMakeMetIsAnsweredBeforeItsLocalReservationIsCheckedAgain) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    auto G = f.admit(1 * MiB), F = f.admit(1 * MiB);
    ASSERT_TRUE(G && F);
    Builder b;
    b.compute({{b.scratch(1 * MiB), W, kStageCompute}});
    const PassGraph g = b.build();
    const uint64_t made = f.t->framePool().made;
    std::shared_ptr<Recording> live;
    core.armPark(detail::Core::ParkPoint::Reserved);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Reserved, 5000);
    if (parked) {
        live = f.d().record(F, g);  // F's arena, its whole reservation
        fb.setLimit(2 * MiB);
    }
    core.releasePark(detail::Core::ParkPoint::Reserved);
    t.join();
    ASSERT_TRUE(parked) << "the region reserved no fresh chunk";
    ASSERT_TRUE(live && live->state() == RecordingState::Recording) << (live ? live->refusal() : std::string("none"));
    EXPECT_TRUE(a.bytes.empty()) << "a chunk was made past the lowered limit";
    EXPECT_EQ(f.t->framePool().made, made) << "the region's chunk was made";
    ASSERT_TRUE(a.refused.waits());
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound) << "the cut's undo answered as a placement replayed";
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the cut's ticket, on the marks before it, was not called as it registered";
    live.reset();
    F->release();
    G->release();
}

// A placement's cut is a physical memory refusal, uncounted (the medium read of 366932730..f5f2d85ce, finding 1): the
// caller broke no rule, so no error is counted (a counted one stops the job's output) and a recording's kind is not
// Other (which is final). G holds 1 MiB of scratch under a 3 MiB frame root, and F 1 MiB of the other kind: a
// recording's 512 KiB scratch slot, or a 512 KiB stream region, which no arena of F's holds, reserves a fresh chunk and
// is held before its make. The root is cut to 2 MiB, below what the pool holds and above F's request. The placement is
// refused with a Bound wait on the marks before the cut, called as it registers, nothing made and no error counted; the
// recording's refusal is Physical, naming its slot and its budget.
// What a completion waiter registered after the recording is done is given (gpu.h, Recording::onDone: its `what`
// the recording's refusal()).
std::string lateDoneWhat(Recording& r) {
    std::string what = "<not called>";
    r.onDone([&](const Completion& c) { what = c.what; });
    return what;
}

TEST(FramePool, APlacementsCutIsAnUncountedPhysicalRefusal) {
    for (const bool rec : {true, false}) {
        SCOPED_TRACE(rec ? "a recording's slot" : "a stream region");
        DeviceOptions o;
        o.budgets.frame = 3 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        auto G = f.admit(1 * MiB), F = rec ? f.admit(0, 1 * MiB) : f.admit(1 * MiB);
        ASSERT_TRUE(G && F);
        Builder b;
        b.compute({{b.scratch(512 * KiB), W, kStageCompute}});
        const PassGraph g = b.build();
        const uint64_t made = f.t->framePool().made, errors = f.d().errorCount();
        core.armPark(detail::Core::ParkPoint::Reserved);
        std::shared_ptr<Recording> r;
        Frame::StreamAnswer a;
        std::thread t([&] {
            if (rec) r = f.d().record(F, g);
            else a = F->stream(1, 512 * KiB);
        });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Reserved, 5000);
        if (parked) fb.setLimit(2 * MiB);
        core.releasePark(detail::Core::ParkPoint::Reserved);
        t.join();
        ASSERT_TRUE(parked) << "the placement reserved no fresh chunk";
        EXPECT_EQ(f.t->framePool().made, made) << "the placement's chunk was made";
        Refusal answer = a.refused;
        if (rec) {
            ASSERT_TRUE(r);
            ASSERT_EQ(r->state(), RecordingState::Refused);
            EXPECT_EQ(r->refusalKind(), RefusalKind::Physical) << r->refusal();
            EXPECT_NE(r->refusal().find("slot "), std::string::npos) << r->refusal();
            EXPECT_NE(r->refusal().find("budget '"), std::string::npos) << r->refusal();
            EXPECT_EQ(lateDoneWhat(*r), r->refusal()) << "a late onDone was given the cut's placeholder";
            answer = r->refused();
        } else {
            EXPECT_TRUE(a.bytes.empty()) << "a chunk was made past the lowered limit";
        }
        EXPECT_EQ(f.d().errorCount(), errors) << "the cut counted an error" << (r ? ": " + r->refusal() : std::string());
        ASSERT_TRUE(answer.waits()) << (r ? r->refusal() : std::string());
        EXPECT_EQ(answer.obstacle(), RoomObstacle::Bound);
        int calls = 0;
        ASSERT_TRUE(fb.whenRoom(answer.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls, 1) << "the cut's ticket, on the marks before it, was not called as it registered";
        r.reset();
        F->release();
        G->release();
    }
}

// A released frame's final answer stands at its call's exit (the medium read of 366932730..f5f2d85ce, finding 3): a
// terminal answer comes first (Composer::exit), so a cut or a device refusal the call met is never answered for a
// retry that found its frame released. G holds 1 MiB of scratch under a 3 MiB frame
// root. F's call reserves a fresh 512 KiB chunk and is held (a stream region: F holds 1 MiB of scratch and a live
// recording of 256 KiB that keeps its charge; a recording: F holds 1 MiB of stream, no arena of the slot's kind). F is
// released; the device refuses the make (the region) or the root is cut to 2 MiB, below what the pool holds, where F's
// request still fits. The retry finds F released: the region's Never, the recording's final refusal; the reservation
// is given back either way.
TEST(FramePool, AReleasedFramesFinalAnswerStandsAtItsCallsExit) {
    enum class Form { StreamDevice, StreamCut, RecordCut };
    for (const Form form : {Form::StreamDevice, Form::StreamCut, Form::RecordCut}) {
        SCOPED_TRACE(form == Form::StreamDevice ? "a stream region, the device's refusal"
                     : form == Form::StreamCut  ? "a stream region, a cut"
                                                : "a recording, a cut");
        DeviceOptions o;
        o.budgets.frame = 3 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        const bool rec = form == Form::RecordCut;
        auto G = f.admit(1 * MiB);
        auto F = rec ? f.admit(0, 1 * MiB) : f.admit(1 * MiB);
        ASSERT_TRUE(G && F);
        std::shared_ptr<Recording> live;
        if (!rec) {
            Builder lb;
            lb.compute({{lb.scratch(256 * KiB), W, kStageCompute}});
            live = f.d().record(F, lb.build());
            ASSERT_TRUE(live && live->state() == RecordingState::Recording) << (live ? live->refusal() : std::string("none"));
        }
        Builder sb;
        sb.compute({{sb.scratch(512 * KiB), W, kStageCompute}});
        const PassGraph slot = sb.build();
        const auto park = form == Form::StreamDevice ? detail::Core::ParkPoint::Made : detail::Core::ParkPoint::Reserved;
        if (form == Form::StreamDevice) f.t->capMemory(f.t->liveBytes());  // the region's chunk is refused
        core.armPark(park);
        Frame::StreamAnswer a;
        std::shared_ptr<Recording> r;
        std::thread t([&] {
            if (rec) r = f.d().record(F, slot);
            else a = F->stream(1, 512 * KiB);
        });
        const bool parked = core.waitParked(park, 5000);
        if (parked) {
            F->release();
            if (form != Form::StreamDevice) fb.setLimit(2 * MiB);
        }
        core.releasePark(park);
        t.join();
        ASSERT_TRUE(parked) << "the call reserved no fresh chunk";
        EXPECT_EQ(detail::poolView(f.d(), fb).growing, 0u) << "the reservation was not given back";
        if (rec) {
            ASSERT_TRUE(r);
            ASSERT_EQ(r->state(), RecordingState::Refused);
            EXPECT_TRUE(r->refused().never()) << "the released frame's refusal was answered as a wait: " << r->refusal();
        } else {
            EXPECT_TRUE(a.bytes.empty());
            EXPECT_TRUE(a.refused.never()) << "the released frame's Never was replaced by its call's exit";
        }
        r.reset(), live.reset();
        G->release();
    }
}

// A cut a placement's make met is answered without the placement replayed, even where the request would now be served
// (the medium read of 366932730..f5f2d85ce, finding 6; gpu.h, "Room"): F holds 1 MiB of scratch and G 512 KiB of
// stream under a 2 MiB frame root. F's 512 KiB stream region reserves a fresh chunk and is held before its make. G
// ends, and F's same region, asked again from another thread, is served by G's idle chunk (Exact, no make). The root
// is cut to 1.5 MiB, below what the pool holds. The held call's make is undone: it answers the cut (empty, a Bound
// wait on the marks before the cut, called as it registers), where a replay would find the region now current and
// return it, its publication suppressing the cut's answer.
TEST(FramePool, ACutPlacementIsAnsweredNotReplayedThoughAnotherCallPlacedItsRegionMeanwhile) {
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(1 * MiB), G = f.admit(0, 512 * KiB);
    ASSERT_TRUE(F && G);
    const uint64_t made = f.t->framePool().made;
    core.armPark(detail::Core::ParkPoint::Reserved);
    Frame::StreamAnswer a, served;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Reserved, 5000);
    if (parked) {
        G->release();
        served = F->stream(1, 512 * KiB);  // G's idle chunk, taken whole: no make, no park
        fb.setLimit(1 * MiB + 512 * KiB);
    }
    core.releasePark(detail::Core::ParkPoint::Reserved);
    t.join();
    ASSERT_TRUE(parked) << "the region reserved no fresh chunk";
    ASSERT_EQ(served.bytes.size(), 512 * KiB) << "G's idle chunk did not serve the region";
    EXPECT_EQ(f.t->framePool().made, made) << "a chunk was made past the lowered limit";
    EXPECT_TRUE(a.bytes.empty()) << "the cut's undo was answered by a replay that found the region";
    ASSERT_TRUE(a.refused.waits());
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the cut's ticket, on the marks before it, was not called as it registered";
    EXPECT_EQ(detail::poolView(f.d(), fb).growing, 0u);
    F->release();
}

// A device refusal a placement's make met is answered for its request though the retry lacks credit (the high read of
// f5f2d85ce..176eaf348, finding A; gpu.h, "Room": the device obstacle). G and F each hold 1 MiB under a 3 MiB frame
// root (F of the other kind for a recording's scratch slot), and the device holds no more. F's 512 KiB placement
// reserves a fresh chunk and the device refuses its make under no pressure; held there, G grows by 1 MiB, the credit
// F's extra charge was to take. F's retry stops at its credit, before the device's refusal is reported: the exit still
// answers the device's refusal (a Device wait), not the retry's Budget wait, whose marks are sampled after the rollback
// and which the device's recovery does not call.
TEST(FramePool, ADeviceRefusalIsAnsweredForItsRequestThoughTheRetryLacksCredit) {
    for (const bool rec : {true, false}) {
        SCOPED_TRACE(rec ? "a recording's slot" : "a stream region");
        DeviceOptions o;
        o.budgets.frame = 3 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        auto& core = detail::coreOf(f.d());
        auto G = f.admit(1 * MiB), F = rec ? f.admit(0, 1 * MiB) : f.admit(1 * MiB);
        ASSERT_TRUE(G && F);
        Builder b;
        b.compute({{b.scratch(512 * KiB), W, kStageCompute}});
        const PassGraph g = b.build();
        f.t->capMemory(f.t->liveBytes());
        core.armPark(detail::Core::ParkPoint::Made);
        std::shared_ptr<Recording> r;
        Frame::StreamAnswer a;
        std::thread t([&] {
            if (rec) r = f.d().record(F, g);
            else a = F->stream(1, 512 * KiB);
        });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
        Grow grown = Grow::Refused;
        if (parked) grown = G->grow(kWholeFrame, 1 * MiB, [](bool, const std::string&) {});
        core.releasePark(detail::Core::ParkPoint::Made);
        t.join();
        ASSERT_TRUE(parked) << "the placement's make was not refused";
        ASSERT_EQ(grown, Grow::Granted) << "G's growth did not take the credit";
        Refusal answer = a.refused;
        if (rec) {
            ASSERT_TRUE(r);
            ASSERT_EQ(r->state(), RecordingState::Refused);
            answer = r->refused();
        } else {
            EXPECT_TRUE(a.bytes.empty());
        }
        ASSERT_TRUE(answer.waits()) << (r ? r->refusal() : std::string());
        EXPECT_EQ(answer.obstacle(), RoomObstacle::Device) << "the device's refusal was lost to the retry's credit wait";
        r.reset();
        F->release();
        G->release();
    }
}

// A cut's ticket stands beside the growth circle its exit opens (the high read of f5f2d85ce..176eaf348, finding B;
// gpu.h, "Room", "Stalls"): F then G each hold 1 MiB of scratch under a 3 MiB frame root. F's 512 KiB stream region
// reserves a fresh chunk and is held before its make; the root is cut to 2 MiB, and F and G each register a 256 KiB
// growth, a circle the maker in flight keeps open. F's exit undoes its make: its region answers the cut (a Bound wait
// on the marks before it, called as it registers), and the circle, open once F has left, refuses the youngest growth,
// G's: one end instruction. Judged a stall with F's growth beside it, the cut's answer would be AHolderEnds, a second.
TEST(Room, ACutsTicketStandsBesideTheGrowthCircleItsExitOpens) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(1 * MiB), G = f.admit(1 * MiB);
    ASSERT_TRUE(F && G);
    std::atomic<int> fDone{0}, gDone{0};
    std::atomic<bool> gGranted{true};
    core.armPark(detail::Core::ParkPoint::Reserved);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Reserved, 5000);
    Grow fg = Grow::Refused, gg = Grow::Refused;
    if (parked) {
        fb.setLimit(2 * MiB);
        fg = F->grow(kWholeFrame, 256 * KiB, [&](bool, const std::string&) { ++fDone; });
        gg = G->grow(kWholeFrame, 256 * KiB, [&](bool granted, const std::string&) { gGranted = granted, ++gDone; });
    }
    core.releasePark(detail::Core::ParkPoint::Reserved);
    t.join();
    ASSERT_TRUE(parked) << "the region reserved no fresh chunk";
    ASSERT_EQ(fg, Grow::Waiting);
    ASSERT_EQ(gg, Grow::Waiting);
    EXPECT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits()) << "the cut's answer is no wait: action " << int(a.refused.action());
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the cut's ticket, on the marks before it, was not called as it registered";
    EXPECT_EQ(gDone.load(), 1) << "the circle did not refuse the youngest growth";
    EXPECT_FALSE(gGranted.load());
    EXPECT_EQ(fDone.load(), 0) << "F's growth, the older, was answered";
    F->release();
    G->release();
}

// A call's exit answers with its frame's room as the retry that armed it found it (the high read of
// f5f2d85ce..176eaf348, finding C; gpu.h, "RoomTicket": a placement's ticket carries its frame's local generation).
// A resident range stays (memory that can come back). F holds 1 MiB of scratch, all of it in a live recording's slot,
// and 1 MiB of stream; H holds 1 MiB of scratch. The device holds no more: H's stream region is refused under no
// pressure, which gates the device, and H's call ends that refusal. F's 512 KiB scratch recording makes a gated entry,
// is refused its make, and its retry arms the exit; held before the exit's hold, F's first recording is dropped (its
// slot back) or F is released, each moving F's local generation and no device mark. The exit's Device ticket, sampled
// as the retry found F, is called as it registers; sampled in the exit's hold, it would sleep though the retry fits.
TEST(Room, AnExitsTicketSamplesItsFramesRoomInTheHoldThatArmedIt) {
    for (const bool release : {false, true}) {
        SCOPED_TRACE(release ? "F released before the exit" : "F's slot back before the exit");
        DeviceOptions o;
        o.budgets.frame = 8 * MiB, o.budgets.resident = 4 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        auto range = f.d().allocate(f.d().residentBudget(), 1 * MiB, "kept");
        ASSERT_NE(range->state(), RangeState::Refused);
        auto F = f.admit(1 * MiB, 1 * MiB), H = f.admit(1 * MiB);
        ASSERT_TRUE(F && H);
        Builder lb;
        lb.compute({{lb.scratch(1 * MiB), W, kStageCompute}});
        std::shared_ptr<Recording> live = f.d().record(F, lb.build());
        ASSERT_TRUE(live && live->state() == RecordingState::Recording) << (live ? live->refusal() : std::string("none"));
        f.t->capMemory(f.t->liveBytes());
        const Frame::StreamAnswer h = H->stream(1, 512 * KiB);
        ASSERT_TRUE(h.bytes.empty() && h.refused.waits());
        ASSERT_TRUE(detail::pressureView(f.d()).gated) << "H's refusal did not gate the device";
        Builder hb;
        hb.compute({{hb.scratch(64 * KiB), W, kStageCompute}});
        ASSERT_EQ(H->grow(hb.build(), [](bool, const std::string&) {}), Grow::Granted);  // a call: H waits no more
        Builder gb;
        gb.compute({{gb.scratch(512 * KiB), W, kStageCompute}});
        const PassGraph g = gb.build();
        core.armPark(detail::Core::ParkPoint::Exiting);
        std::shared_ptr<Recording> r;
        std::thread t([&] { r = f.d().record(F, g); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Exiting, 5000);
        if (parked) {
            if (release) F->release();
            else live.reset();
        }
        core.releasePark(detail::Core::ParkPoint::Exiting);
        t.join();
        ASSERT_TRUE(parked) << "the recording reached no exit";
        ASSERT_TRUE(r);
        ASSERT_EQ(r->state(), RecordingState::Refused);
        const Refusal answer = r->refused();
        ASSERT_TRUE(answer.waits()) << r->refusal();
        EXPECT_EQ(answer.obstacle(), RoomObstacle::Device) << r->refusal();
        int calls = 0;
        ASSERT_TRUE(fb.whenRoom(answer.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls, 1) << "the exit's ticket sampled F's room after the retry: it sleeps though the retry fits";
        r.reset(), live.reset();
        if (!release) F->release();
        H->release();
        range.reset();
    }
}

// A readback hold, and a recording refused for a rule, are calls of their frame (D1; the high read of
// f5f2d85ce..176eaf348, finding D: every public entry that places for a frame constructs DeviceImpl::FrameCall): each
// ends the frame's told refusal. A (1 MiB of readback, a live recording reading back 256 bytes) and B (1 MiB of
// scratch) fill a 2 MiB child. B's stream region waits for credit; A's own, beside it, is told the stall (AHolderEnds).
// B ends. A's recording completes and its hook holds the readback (granted: its chunk is charged whole) and drops it;
// or A records a graph that breaks a rule. C is admitted into B's space, and its stream region waits for credit where
// only A and C hold: A's call ended its told refusal, so C waits alone (a plain Wait), where a refusal that outlived
// the call would tell C the stall.
TEST(Room, AReadbackHoldAndARuleRefusedRecordAreCallsThatEndTheFramesToldRefusal) {
    for (const bool hold : {true, false}) {
        SCOPED_TRACE(hold ? "a readback hold" : "a recording refused for a rule");
        DeviceOptions o;
        o.budgets.frame = 16 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget* c = f.d().frameBudget().child("c", 2 * MiB);
        ASSERT_TRUE(c);
        Reservation rb, one;
        rb.readback = 1 * MiB, one.scratch = 1 * MiB;
        Admission A = f.d().admit(*c, rb), B = f.d().admit(*c, one);
        ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
        Builder g1;
        const uint32_t slot = g1.readback(256);
        g1.fill(slot);
        auto r = f.record(A.frame, g1.build());
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Frame::StreamAnswer b = B.frame->stream(1, 256 * KiB);  // past B's reservation: credit c lacks
        ASSERT_TRUE(b.bytes.empty() && b.refused.waits());
        const Frame::StreamAnswer a = A.frame->stream(1, 256 * KiB);
        ASSERT_TRUE(a.bytes.empty());
        ASSERT_EQ(a.refused.action(), Refusal::Action::AHolderEnds) << "A's refusal beside B's was not told";
        B.frame->release();
        ASSERT_TRUE(detail::frameWaitView(*A.frame).told);
        if (hold) {
            std::unique_ptr<ReadbackHold> held;
            r->onSegment([&](SegmentEvent&) { held = r->holdReadback(slot).hold; });
            f.submitAll(r);
            f.t->completeAll();
            ASSERT_TRUE(held) << "the readback hold was not granted";
            held.reset();
        } else {
            Builder bad;
            const uint32_t s = bad.scratch();
            bad.compute({{s, R, kStageCompute}});  // a scratch slot read before any write: a rule broken
            auto refused = f.d().record(A.frame, bad.build());
            ASSERT_EQ(refused->state(), RecordingState::Refused);
        }
        EXPECT_FALSE(detail::frameWaitView(*A.frame).told) << "A's call left its told refusal";
        Admission C = f.d().admit(*c, one);
        ASSERT_TRUE(C.frame) << C.what;
        const Frame::StreamAnswer cAnswer = C.frame->stream(1, 256 * KiB);
        ASSERT_TRUE(cAnswer.bytes.empty());
        EXPECT_TRUE(cAnswer.refused.waits()) << "C's region does not wait";
        EXPECT_EQ(cAnswer.refused.action(), Refusal::Action::None) << "A's told refusal outlived its call: C told a stall";
        r.reset();
        C.frame->release();
        A.frame->release();
    }
}

// A pass refused for memory after its open is answered as the recording's commit found the device (the same-hold
// audit of 176eaf348: the driver refuses outside the lock, and refuseOnRecorder sampled the device only in its later
// hold). A persistent range keeps something able to come back. F's recording of one placed texture is committed; its
// pass's open is refused for memory (the trace) and held before the refusal is recorded. Meanwhile an unrelated
// resident texture is released and its free acknowledged (a non-speculative return); or another maker's speculative
// prefix, pending when the recording was committed, drains, completing its recovery; or a gated maker's prefix drains
// outside any recovery (no return, no cohort moved). The recording's Device ticket, built from the commit's baseline,
// is called as it registers; sampled after, it would sleep though room came back.
TEST(Room, APassRefusedAfterItsOpenIsAnsweredAsTheRecordingsCommitFoundTheDevice) {
    // Credit: the root's limit raised, nothing freed (E3 alone). Refused: a maker refused on its first make, its
    // recovery completing with nothing freed (the cohort alone). Each arm isolates one of the baseline's reads.
    enum class Gap { Return, Recovery, Drain, Credit, Refused };
    for (const Gap gap : {Gap::Return, Gap::Recovery, Gap::Drain, Gap::Credit, Gap::Refused}) {
        SCOPED_TRACE(gap == Gap::Return     ? "a texture's free is acknowledged"
                     : gap == Gap::Recovery ? "a speculative prefix drains, completing its recovery"
                     : gap == Gap::Drain    ? "a gated maker's prefix drains outside any recovery"
                     : gap == Gap::Credit   ? "the root's limit is raised"
                                            : "a maker refused on its first make completes a recovery");
        const bool spec = gap == Gap::Recovery || gap == Gap::Drain;
        Fixture f;
        auto& core = detail::coreOf(f.d());
        auto holder = f.d().allocate(f.d().residentBudget(), 8 * KiB, "holder");  // persistent: E6 stays false
        ASSERT_EQ(holder->state(), RangeState::Allocated);
        TextureDesc td;
        td.format = Format::R8Unorm, td.width = td.height = 16, td.usage = kTexSampled;
        auto other = f.d().allocateTexture(f.d().residentBudget(), td, "other");  // freed whole (no kept range)
        ASSERT_EQ(other->state(), RangeState::Allocated);
        auto frame = f.admit(0, 0, 0, 8 * KiB);  // its texture chunk
        ASSERT_TRUE(frame);
        Admission m;
        if (gap == Gap::Drain) {  // a refusal under no pressure gates the device; its recovery completes at once
            f.t->refuseAllocationsAfter(0);
            auto refused = f.d().allocate(f.d().residentBudget(), 8 * KiB, "refused");
            f.t->refuseAllocationsAfter(~uint64_t(0));
            ASSERT_EQ(refused->state(), RangeState::Refused);
            ASSERT_TRUE(detail::pressureView(f.d()).gated);
        }
        if (spec) {  // another maker's prefix made and its second part refused: speculative, its free pending
            f.t->refuseAllocationsAfter(1);
            Reservation rm;
            rm.scratch = 8 * KiB, rm.readback = 8 * KiB;
            m = f.d().admit(f.d().frameBudget(), rm);
            f.t->refuseAllocationsAfter(~uint64_t(0));
            ASSERT_FALSE(m.frame);
        }
        Builder b;
        const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
        b.compute({{t, W, kStageCompute}});
        auto r = f.d().record(frame, b.build());
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const detail::PressureView before = detail::pressureView(f.d());
        f.t->refusePassOpensAfter(0);
        core.armPark(detail::Core::ParkPoint::PassRefused);
        bool opened = true;
        std::thread th([&] { opened = r->list(0)->compute(0) != nullptr; });
        const bool parked = core.waitParked(detail::Core::ParkPoint::PassRefused, 5000);
        if (parked) {
            f.t->refusePassOpensAfter(~uint64_t(0));
            if (gap == Gap::Return) other.reset();
            if (gap == Gap::Credit) f.d().frameBudget().setLimit(f.d().frameBudget().limit() + 64 * KiB);
            if (gap == Gap::Refused) {
                f.t->refuseAllocationsAfter(0);
                EXPECT_EQ(f.d().allocate(f.d().residentBudget(), 8 * KiB, "refused")->state(), RangeState::Refused);
                f.t->refuseAllocationsAfter(~uint64_t(0));
            }
            if (gap != Gap::Credit && gap != Gap::Refused) f.d().reclaim();  // a return (E2), or a prefix's drain
        }
        core.releasePark(detail::Core::ParkPoint::PassRefused);
        th.join();
        ASSERT_TRUE(parked) << "the pass's open was not refused for memory";
        EXPECT_FALSE(opened);
        const detail::PressureView after = detail::pressureView(f.d());
        if (gap == Gap::Return) EXPECT_NE(after.returnGen, before.returnGen) << "the free was no return";
        if (gap == Gap::Recovery) EXPECT_NE(after.cohort, before.cohort) << "the prefix's recovery did not complete";
        if (gap == Gap::Drain || gap == Gap::Credit) {
            EXPECT_EQ(after.returnGen, before.returnGen) << "the gap was a return";
            EXPECT_EQ(after.cohort, before.cohort) << "the gap completed a recovery";
        }
        if (gap == Gap::Refused) {
            EXPECT_EQ(after.returnGen, before.returnGen) << "the refusal was a return";
            EXPECT_NE(after.cohort, before.cohort) << "the refusal's recovery did not complete";
        }
        ASSERT_EQ(r->state(), RecordingState::Refused);
        ASSERT_EQ(r->refusalKind(), RefusalKind::Physical) << r->refusal();
        const Refusal answer = r->refused();
        ASSERT_TRUE(answer.waits()) << r->refusal();
        int calls = 0;
        ASSERT_TRUE(f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls, 1) << "the pass's refusal sampled the device after the gap: it sleeps though room came back";
        r.reset();
        frame->release();
    }
}

// A device refusal's exit beside a growth circle its maker kept open is no second end (the high read of
// 176eaf348..0bc817f75, finding 1; gpu.h, "Stalls": an all-growth circle gets only the youngest growth's refusal). F
// then G each hold 1 MiB of scratch under a 3 MiB frame root, and the device holds no more. F's 512 KiB stream region
// reserves a fresh chunk and the device refuses its make; held there, F and G each register a 1.5 MiB growth, each of
// which would fit without the other's holder: a circle the maker in flight keeps open. F's retry meets the growths; its
// exit answers the device's refusal, and the circle refuses G's growth, the youngest: one end, F not told.
TEST(Room, ADeviceExitBesideTheGrowthCircleItsMakerKeptOpenIsNoSecondEnd) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(1 * MiB), G = f.admit(1 * MiB);
    ASSERT_TRUE(F && G);
    f.t->capMemory(f.t->liveBytes());
    std::atomic<int> fDone{0}, gDone{0};
    std::atomic<bool> gGranted{true};
    core.armPark(detail::Core::ParkPoint::Made);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    Grow fg = Grow::Refused, gg = Grow::Refused;
    if (parked) {
        fg = F->grow(kWholeFrame, 1536 * KiB, [&](bool, const std::string&) { ++fDone; });
        gg = G->grow(kWholeFrame, 1536 * KiB, [&](bool granted, const std::string&) { gGranted = granted, ++gDone; });
    }
    core.releasePark(detail::Core::ParkPoint::Made);
    t.join();
    ASSERT_TRUE(parked) << "the region's make was not refused";
    ASSERT_EQ(fg, Grow::Waiting);
    ASSERT_EQ(gg, Grow::Waiting);
    EXPECT_TRUE(a.bytes.empty());
    EXPECT_NE(a.refused.action(), Refusal::Action::AHolderEnds) << "F's device refusal was told the circle: a second end";
    EXPECT_TRUE(a.refused.waits());
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Device);
    EXPECT_EQ(gDone.load(), 1) << "the circle did not refuse the youngest growth";
    EXPECT_FALSE(gGranted.load());
    EXPECT_EQ(fDone.load(), 0) << "F's growth, the older, was answered";
    F->release();
    G->release();
}

// A recording the kept device refusal answers is refused as the device's refusal (the high read of
// 176eaf348..0bc817f75, finding 2; gpu.h, Recording::refusal, refusalKind, refusalShortfall): its kind Physical, its
// diagnostic the device's, its shortfall none, whatever its retry met first. F's 512 KiB scratch slot reserves a fresh
// chunk and the device refuses its make; held there, G takes the credit F's extra charge was to take (a 1 MiB growth),
// or a live recording on F takes F's whole reservation (a frame-local deficit). Its retry stops there; the exit answers
// the device's refusal, and the recording says so.
TEST(FramePool, ARecordingTheKeptDeviceRefusalAnswersIsRefusedAsTheDevicesRefusal) {
    for (const bool credit : {true, false}) {
        SCOPED_TRACE(credit ? "the retry meets its credit" : "the retry meets its frame's own room");
        DeviceOptions o;
        o.budgets.frame = credit ? 3 * MiB : 8 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        auto& core = detail::coreOf(f.d());
        auto G = f.admit(1 * MiB);
        auto F = credit ? f.admit(0, 1 * MiB) : f.admit(1 * MiB, 1 * MiB);
        ASSERT_TRUE(G && F);
        Builder b;
        b.compute({{b.scratch(credit ? 512 * KiB : 1536 * KiB), W, kStageCompute}});
        const PassGraph g = b.build();
        Builder lb;
        lb.compute({{lb.scratch(1 * MiB), W, kStageCompute}});
        const PassGraph whole = lb.build();
        f.t->capMemory(f.t->liveBytes());
        core.armPark(detail::Core::ParkPoint::Made);
        std::shared_ptr<Recording> r, live;
        std::thread t([&] { r = f.d().record(F, g); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
        if (parked) {
            if (credit) EXPECT_EQ(G->grow(kWholeFrame, 1 * MiB, [](bool, const std::string&) {}), Grow::Granted);
            else live = f.d().record(F, whole);  // F's scratch arena, whole: F's reservation used
        }
        core.releasePark(detail::Core::ParkPoint::Made);
        t.join();
        ASSERT_TRUE(parked) << "the slot's make was not refused";
        if (!credit) ASSERT_TRUE(live && live->state() == RecordingState::Recording);
        ASSERT_TRUE(r);
        ASSERT_EQ(r->state(), RecordingState::Refused);
        ASSERT_TRUE(r->refused().waits()) << r->refusal();
        EXPECT_EQ(r->refused().obstacle(), RoomObstacle::Device) << r->refusal();
        EXPECT_EQ(r->refusalKind(), RefusalKind::Physical) << r->refusal();
        EXPECT_EQ(r->refusalShortfall(), 0u) << r->refusal();
        EXPECT_NE(r->refusal().find("the device refused"), std::string::npos) << r->refusal();
        EXPECT_EQ(r->refusal().find("Frame::grow"), std::string::npos) << r->refusal();
        EXPECT_EQ(lateDoneWhat(*r), r->refusal()) << "a late onDone was given the retry's report";
        r.reset(), live.reset();
        F->release();
        G->release();
    }
}

// A pass refused after its open is not answered Never on a drain since its recording's commit (the high read of
// 176eaf348..0bc817f75, finding 3; gpu.h, "Room": the standing refusal's finality needs nothing to have moved). F owns
// the only published memory; another maker's speculative prefix, pending, holds the rest. F's recording's pass is
// refused for memory (its lineage held); a recording of the same graph, committed before the prefix drains, has its
// pass refused too, held before the refusal is recorded, while the prefix drains. Nothing can come back now and its
// lineage is held, but a free settled since its commit: a Device ticket, called as it registers, not Never.
TEST(Room, APassRefusedAfterADrainSinceItsCommitIsNotAnsweredNever) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    auto frame = f.admit(0, 0, 0, 8 * KiB);  // its texture chunk
    ASSERT_TRUE(frame);
    f.t->refuseAllocationsAfter(1);
    Reservation rm;
    rm.scratch = 8 * KiB, rm.readback = 8 * KiB;
    const Admission m = f.d().admit(f.d().frameBudget(), rm);  // its scratch made, its readback refused: speculative
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_FALSE(m.frame);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    const PassGraph g = b.build();
    auto r1 = f.d().record(frame, g);
    ASSERT_EQ(r1->state(), RecordingState::Recording) << r1->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(r1->list(0)->compute(0));
    ASSERT_EQ(r1->state(), RecordingState::Refused);
    ASSERT_TRUE(r1->refused().waits()) << r1->refusal();
    auto r2 = f.d().record(frame, g);
    ASSERT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
    core.armPark(detail::Core::ParkPoint::PassRefused);
    bool opened = true;
    std::thread th([&] { opened = r2->list(0)->compute(0) != nullptr; });
    const bool parked = core.waitParked(detail::Core::ParkPoint::PassRefused, 5000);
    if (parked) {
        f.t->refusePassOpensAfter(~uint64_t(0));
        f.d().reclaim();  // the prefix drains
    }
    core.releasePark(detail::Core::ParkPoint::PassRefused);
    th.join();
    ASSERT_TRUE(parked) << "the second pass's open was not refused for memory";
    EXPECT_FALSE(opened);
    ASSERT_EQ(r2->state(), RecordingState::Refused);
    const Refusal answer = r2->refused();
    EXPECT_FALSE(answer.never()) << "a drain since its commit was answered Never: " << r2->refusal();
    ASSERT_TRUE(answer.waits()) << r2->refusal();
    EXPECT_EQ(answer.obstacle(), RoomObstacle::Device);
    int calls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the drain since its commit did not call it as it registered";
    r1.reset(), r2.reset();
    frame->release();
}

// A refused pass's own teardown does not call its ticket (the high read of 176eaf348..0bc817f75, finding 5; gpu.h,
// "Room": a Frame-generation sample is never moved by the recording's own unwind of what it placed): else each retry
// refused again wakes itself as it is dropped, a livelock. A persistent range keeps something able to come back. F's
// recording of one placed texture has its pass refused for memory; its ticket is registered, then the recording is
// dropped: nothing returned that its refusal could use.
TEST(Room, ARefusedPassesOwnTeardownDoesNotCallItsTicket) {
    Fixture f;
    auto holder = f.d().allocate(f.d().residentBudget(), 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto frame = f.admit(0, 0, 0, 8 * KiB);
    ASSERT_TRUE(frame);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    auto r = f.d().record(frame, b.build());
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(r->list(0)->compute(0));
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_EQ(r->state(), RecordingState::Refused);
    const Refusal answer = r->refused();
    ASSERT_TRUE(answer.waits()) << r->refusal();
    int calls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 0) << "the refused pass's ticket was called as it registered";
    const int registered = calls;
    r.reset();  // its own teardown: what it placed goes back to its frame
    EXPECT_EQ(calls, registered) << "the refused pass's own teardown called its ticket";
    frame->release();
}

// An own event the retry meets stands over the device's refusal its call met first (e4's ruling on the open ordering
// of the composer's table; gpu.h, Refusal::State): the caller's act comes first, and the request it then makes meets
// the device afresh. F is lent an idle 2 MiB scratch chunk at a 2 MiB frame root, and its live recording places a
// scratch slot in it (a blocked loan); the root is raised to 3 MiB. F's 512 KiB stream region reserves a fresh chunk
// beside the loan and the device refuses its make; held there, the root is lowered back to 2 MiB, so the make's room
// rolled back leaves the pool at its bound with only F's own loan in the way. F's retry meets the blocked loan:
// OwnEvent(LoansEnd), not the device's Wait. F ends and is readmitted without loans (a batch retires the old chunk):
// under no pressure its make's refusal gates the device, and its retry, gated, gets an ordinary Device ticket that the
// device's next return calls (a persistent range's release, acknowledged: E2).
TEST(Room, AnOwnEventTheRetryMeetsStandsOverTheDevicesRefusalMetFirst) {
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Budget& fb = f.d().frameBudget();
    auto holder = f.d().allocate(f.d().residentBudget(), 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    {
        auto x = f.admit(2 * MiB);
        ASSERT_TRUE(x);
        x->release();  // an idle 2 MiB scratch chunk: the pool at its bound
    }
    auto F = f.admit(1 * MiB);  // lent the 2 MiB chunk at the bound, charged 1 MiB
    ASSERT_TRUE(F);
    Builder b;
    b.compute({{b.scratch(256 * KiB), W, kStageCompute}});
    auto r = f.record(F, b.build());  // its scratch slot sits in the loan: the loan is blocked
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    fb.setLimit(3 * MiB);  // room for one fresh chunk beside the loan
    f.t->refuseAllocationsAfter(0);
    core.armPark(detail::Core::ParkPoint::Made);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    if (parked) fb.setLimit(2 * MiB);  // the make's room, rolled back, leaves the pool at its bound
    core.releasePark(detail::Core::ParkPoint::Made);
    t.join();
    ASSERT_TRUE(parked) << "the region's make was not refused";
    ASSERT_TRUE(a.bytes.empty());
    EXPECT_EQ(a.refused.state(), Refusal::State::OwnEvent) << "the device's refusal met first was answered";
    EXPECT_EQ(a.refused.action(), Refusal::Action::LoansEnd);
    EXPECT_FALSE(a.refused.ticket()) << "LoansEnd carried a ticket";
    r.reset();
    F->release();
    F.reset();
    Reservation redo;
    redo.scratch = 1 * MiB, redo.noLoan = true;
    Admission ad = f.d().admit(fb, redo);
    for (int i = 0; i < 2 && !ad.frame && ad.refused.waits() && ad.refused.obstacle() != RoomObstacle::Device; ++i) {
        f.d().reclaim();  // with no loan, the pool's decision retires the old one (a batch)
        ad = f.d().admit(fb, redo);
    }
    ASSERT_FALSE(ad.frame) << "the readmission was served: the device refused nothing";
    ASSERT_TRUE(ad.refused.waits()) << ad.what;
    EXPECT_EQ(ad.refused.obstacle(), RoomObstacle::Device) << "the readmission did not meet the device: " << ad.what;
    Admission again = f.d().admit(fb, redo);  // gated now
    ASSERT_FALSE(again.frame);
    ASSERT_TRUE(again.refused.waits()) << again.what;
    EXPECT_EQ(again.refused.obstacle(), RoomObstacle::Device) << again.what;
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(again.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 0) << "the readmission's ticket was called before anything came back";
    holder.reset();  // a real return: published memory released and acknowledged (E2)
    f.d().reclaim();
    EXPECT_EQ(calls, 1) << "the device's next return did not call the readmission's ticket";
    f.t->refuseAllocationsAfter(~uint64_t(0));
}

// A kept make's wait is judged on its own chunk, not on the frame's later request (the seventh read, F4; gpu.h,
// "Stalls": a waiting frame's obstacles are the ones its request meets). F holds 2 MiB of scratch and G 1 MiB under a
// 3.5 MiB frame root, and the device holds no more. F's 512 KiB stream region is refused at its make, in Normal, and
// held at its exit. G's 1 MiB region waits for credit; another key of F asks for 2 MiB and is answered Never, leaving
// that 2 MiB chunk as the frame's latest request. F's exit answers the device's refusal: 512 KiB fits both the pool
// and the credit, so no stall closes on F, and its answer is a plain Device wait. Judged on the 2 MiB chunk, the pool
// would look closed and F would be told AHolderEnds, a false end.
TEST(Room, AKeptMakesWaitIsJudgedOnItsOwnChunkNotTheFramesLaterRequest) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(2 * MiB), G = f.admit(1 * MiB);
    ASSERT_TRUE(F && G);
    f.t->capMemory(f.t->liveBytes());
    core.armPark(detail::Core::ParkPoint::Exiting);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Exiting, 5000);
    Frame::StreamAnswer g, big;
    if (parked) {
        g = G->stream(1, 1 * MiB);    // waits for credit
        big = F->stream(2, 2 * MiB);  // never: the frame's latest request is its 2 MiB chunk
    }
    core.releasePark(detail::Core::ParkPoint::Exiting);
    t.join();
    ASSERT_TRUE(parked) << "F's call did not reach its exit";
    ASSERT_TRUE(g.bytes.empty() && g.refused.waits()) << "G's region did not wait";
    ASSERT_TRUE(big.bytes.empty() && big.refused.never()) << "F's 2 MiB region was not answered Never";
    ASSERT_TRUE(a.bytes.empty()) << "F's region was made";
    EXPECT_NE(a.refused.action(), Refusal::Action::AHolderEnds) << "F was told a stall its own chunk does not close";
    EXPECT_TRUE(a.refused.waits());
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Device);
    F->release();
    G->release();
}

// A pass refused after its open is not answered Never on a gated drain outside any recovery since its commit (the
// seventh read, F3, the settled free alone): F's first pass is refused for memory (its lineage held, the device gated,
// nothing exposed), then a gated maker's prefix is made and its second part refused (speculative, pending, no
// recovery: the device was gated already). A second recording's pass is refused and held before its refusal is
// recorded while the prefix drains: no return, no cohort moved, nothing left to come back, its lineage held. Only the
// settled free since its commit keeps it from Never.
TEST(Room, APassRefusedAfterAGatedDrainOutsideARecoveryIsNotAnsweredNever) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    auto frame = f.admit(0, 0, 0, 8 * KiB);  // its texture chunk, the only memory
    ASSERT_TRUE(frame);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    const PassGraph g = b.build();
    auto r1 = f.d().record(frame, g);
    ASSERT_EQ(r1->state(), RecordingState::Recording) << r1->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(r1->list(0)->compute(0));  // the frame's lineage held; the device gated, no recovery (nothing exposed)
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_EQ(r1->state(), RecordingState::Refused);
    ASSERT_TRUE(r1->refused().waits()) << r1->refusal();
    f.t->refuseAllocationsAfter(1);
    Reservation rm;
    rm.scratch = 8 * KiB, rm.readback = 8 * KiB;
    const Admission m = f.d().admit(f.d().frameBudget(), rm);  // a gated entry: its scratch made, its readback refused
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_FALSE(m.frame);
    auto r2 = f.d().record(frame, g);
    ASSERT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
    const detail::PressureView before = detail::pressureView(f.d());
    f.t->refusePassOpensAfter(0);
    core.armPark(detail::Core::ParkPoint::PassRefused);
    bool opened = true;
    std::thread th([&] { opened = r2->list(0)->compute(0) != nullptr; });
    const bool parked = core.waitParked(detail::Core::ParkPoint::PassRefused, 5000);
    if (parked) {
        f.t->refusePassOpensAfter(~uint64_t(0));
        f.d().reclaim();  // the prefix drains
    }
    core.releasePark(detail::Core::ParkPoint::PassRefused);
    th.join();
    ASSERT_TRUE(parked) << "the second pass's open was not refused for memory";
    EXPECT_FALSE(opened);
    const detail::PressureView after = detail::pressureView(f.d());
    EXPECT_EQ(after.returnGen, before.returnGen) << "the gap was a return";
    EXPECT_TRUE(after.gated) << "the device left pressure in the gap";
    EXPECT_EQ(after.cohort, before.cohort) << "the drain completed a recovery";
    ASSERT_EQ(r2->state(), RecordingState::Refused);
    const Refusal answer = r2->refused();
    EXPECT_FALSE(answer.never()) << "the gap since its commit was answered Never: " << r2->refusal();
    ASSERT_TRUE(answer.waits()) << r2->refusal();
    EXPECT_EQ(answer.obstacle(), RoomObstacle::Device);
    int calls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the gap since its commit did not call it as it registered";
    r1.reset(), r2.reset();
    frame->release();
}

// A pass refused after its open is not answered Never on a recovery with no free since its commit (the seventh read,
// F3, the cohort alone): F's first pass is refused for memory (its lineage held, the device gated); a credit under
// another root (the resident one's limit raised) brings the device back to Normal without moving the frame root's
// marks or the return generation. A second recording's pass is refused and held before its refusal is recorded while
// a maker is refused on its first make, which completes a recovery with nothing freed: its lineage held, nothing to
// come back. Only the recovery since its commit keeps it from Never.
TEST(Room, APassRefusedAfterARecoveryWithNoFreeIsNotAnsweredNever) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    auto frame = f.admit(0, 0, 0, 8 * KiB);  // its texture chunk, the only memory
    ASSERT_TRUE(frame);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    const PassGraph g = b.build();
    auto r1 = f.d().record(frame, g);
    ASSERT_EQ(r1->state(), RecordingState::Recording) << r1->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(r1->list(0)->compute(0));  // the frame's lineage held; the device gated, no recovery (nothing exposed)
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_EQ(r1->state(), RecordingState::Refused);
    ASSERT_TRUE(r1->refused().waits()) << r1->refusal();
    Budget& rb = f.d().residentBudget();
    rb.setLimit(rb.limit() + 64 * KiB);  // E3 under the resident root: Normal again
    ASSERT_FALSE(detail::pressureView(f.d()).gated) << "the credit did not end the pressure";
    auto r2 = f.d().record(frame, g);
    ASSERT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
    const detail::PressureView before = detail::pressureView(f.d());
    f.t->refusePassOpensAfter(0);
    core.armPark(detail::Core::ParkPoint::PassRefused);
    bool opened = true;
    std::thread th([&] { opened = r2->list(0)->compute(0) != nullptr; });
    const bool parked = core.waitParked(detail::Core::ParkPoint::PassRefused, 5000);
    if (parked) {
        f.t->refusePassOpensAfter(~uint64_t(0));
        f.t->refuseAllocationsAfter(0);
        EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);
        f.t->refuseAllocationsAfter(~uint64_t(0));
    }
    core.releasePark(detail::Core::ParkPoint::PassRefused);
    th.join();
    ASSERT_TRUE(parked) << "the second pass's open was not refused for memory";
    EXPECT_FALSE(opened);
    const detail::PressureView after = detail::pressureView(f.d());
    EXPECT_EQ(after.returnGen, before.returnGen) << "the gap was a return";
    EXPECT_TRUE(after.gated) << "the device left pressure in the gap";
    EXPECT_NE(after.cohort, before.cohort) << "the refusal's recovery did not complete";
    ASSERT_EQ(r2->state(), RecordingState::Refused);
    const Refusal answer = r2->refused();
    EXPECT_FALSE(answer.never()) << "the gap since its commit was answered Never: " << r2->refusal();
    ASSERT_TRUE(answer.waits()) << r2->refusal();
    EXPECT_EQ(answer.obstacle(), RoomObstacle::Device);
    int calls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the gap since its commit did not call it as it registered";
    r1.reset(), r2.reset();
    frame->release();
}

// A pass refused after its open is called as it registers when a recovery completed since its commit, though a new
// maker has put the device under pressure again (e4's ruling on the seventh read's Q2; gpu.h, "Room": the Device
// obstacle). A persistent range keeps something able to come back. F's recording of one placed texture is committed;
// its pass's open is refused for memory and held before the refusal is recorded. Meanwhile a maker is refused on its
// first make, which completes a recovery with nothing freed, and another maker enters and is held while its memory is
// made. The pass's refusal is exposed by that maker, but the recovery it did not see calls its ticket at once.
TEST(Room, APassRefusedAfterARecoveryAndANewMakerSinceItsCommitIsCalledAsItRegisters) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    Budget& rb = f.d().residentBudget();
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto frame = f.admit(0, 0, 0, 8 * KiB);
    ASSERT_TRUE(frame);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    auto r = f.d().record(frame, b.build());
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    const detail::PressureView before = detail::pressureView(f.d());
    f.t->refusePassOpensAfter(0);
    core.armPark(detail::Core::ParkPoint::PassRefused);
    bool opened = true;
    std::thread th([&] { opened = r->list(0)->compute(0) != nullptr; });
    const bool parked = core.waitParked(detail::Core::ParkPoint::PassRefused, 5000);
    std::thread maker;
    bool makerHeld = false;
    if (parked) {
        f.t->refusePassOpensAfter(~uint64_t(0));
        f.t->refuseAllocationsAfter(0);
        EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // its recovery completes
        f.t->refuseAllocationsAfter(~uint64_t(0));
        core.armPark(detail::Core::ParkPoint::Create);
        maker = std::thread([&] { (void)f.d().allocate(rb, 8 * KiB, "maker"); });
        makerHeld = core.waitParked(detail::Core::ParkPoint::Create, 5000);  // a maker in flight: exposed
    }
    core.releasePark(detail::Core::ParkPoint::PassRefused);
    th.join();
    const detail::PressureView after = detail::pressureView(f.d());
    int calls = 0;
    bool registered = false;
    Refusal answer;
    if (r->state() == RecordingState::Refused) {
        answer = r->refused();
        if (answer.waits()) registered = f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++calls; });
    }
    const int atRegistration = calls;
    core.releasePark(detail::Core::ParkPoint::Create);
    if (maker.joinable()) maker.join();
    ASSERT_TRUE(parked) << "the pass's open was not refused for memory";
    ASSERT_TRUE(makerHeld) << "the new maker was not held while its memory was made";
    EXPECT_FALSE(opened);
    EXPECT_EQ(after.returnGen, before.returnGen) << "the gap was a return";
    EXPECT_NE(after.cohort, before.cohort) << "the refusal's recovery did not complete";
    ASSERT_EQ(r->state(), RecordingState::Refused);
    ASSERT_TRUE(answer.waits()) << r->refusal();
    EXPECT_EQ(answer.obstacle(), RoomObstacle::Device);
    ASSERT_TRUE(registered);
    EXPECT_EQ(atRegistration, 1) << "the recovery since its commit did not call it as it registered";
    r.reset();
    frame->release();
}

// A refusal for memory its call adds no charge for waits for a return though its budget was cut below its frame's
// reservation (the seventh read, F5; gpu.h, Budget::setLimit: lowering revokes nothing held). A persistent range keeps
// something able to come back. F holds an 8 KiB texture arena; its budget is cut to 4 KiB. A small texture still
// records in that arena, and then its pass's open is refused for memory, or its placement is refused by the driver at
// record. Its ticket carries the frame's 8 KiB reservation: judged on that, the cut made it impossible and it was
// called as it registered, and each retry, refused again, would loop. Judged on the new charge, none, it waits, and
// the range's release (acknowledged: E2) calls it.
TEST(Room, ARefusalThatAddsNoChargeWaitsForAReturnUnderABudgetCutBelowItsReservation) {
    for (const bool atOpen : {true, false}) {
        SCOPED_TRACE(atOpen ? "a pass's memory at its open" : "a placed texture at record");
        Fixture f;
        Budget& fb = f.d().frameBudget();
        auto holder = f.d().allocate(f.d().residentBudget(), 8 * KiB, "holder");  // persistent: E6 stays false
        ASSERT_EQ(holder->state(), RangeState::Allocated);
        auto frame = f.admit(0, 0, 0, 8 * KiB);  // its texture arena
        ASSERT_TRUE(frame);
        fb.setLimit(4 * KiB);  // below the frame's reservation: nothing held is revoked
        Builder b;
        const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
        b.compute({{t, W, kStageCompute}});
        const PassGraph g = b.build();
        if (!atOpen) f.t->refuseTexturePlacementsAfter(0);
        auto r = f.d().record(frame, g);
        f.t->refuseTexturePlacementsAfter(~uint64_t(0));
        if (atOpen) {
            ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
            f.t->refusePassOpensAfter(0);
            EXPECT_FALSE(r->list(0)->compute(0));
            f.t->refusePassOpensAfter(~uint64_t(0));
        }
        ASSERT_EQ(r->state(), RecordingState::Refused);
        EXPECT_EQ(r->refusalKind(), RefusalKind::Physical) << r->refusal();
        const Refusal answer = r->refused();
        ASSERT_TRUE(answer.waits()) << r->refusal();
        EXPECT_EQ(answer.obstacle(), RoomObstacle::Device);
        EXPECT_EQ(answer.bytes(), 8 * KiB) << "the ticket's bytes are not the frame's reservation";
        int calls = 0;
        ASSERT_TRUE(fb.whenRoom(answer.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls, 0) << "a request that adds no charge was called as it registered: its retry would loop";
        holder.reset();  // a real return: published memory released and acknowledged (E2)
        f.d().reclaim();
        EXPECT_EQ(calls, 1) << "the return did not call it";
        r.reset();
        frame->release();
    }
}

// Two refused no-maker frames are not called by a speculative drain neither of them saw (e4's ruling on the seventh
// read's Q1; gpu.h, "Room": the device's obstacle). The exception wakes a refusal its call made no chunk for only
// through the recovery it opens when it observed a make in flight or speculative bytes outstanding; widened to any
// speculative free, frames whose refusals churn speculative frees would call each other without end. A persistent range keeps something able to come back.
// H holds memory and does not wait, so F and G waiting on the device are no stall. F's and G's passes are refused for
// memory at their opens, nothing outstanding, and their tickets registered; then a gated maker's prefix is made and
// its second part refused, and the prefix drains. Neither is called; the range's release calls both.
TEST(Room, NoMakerRefusalsAreNotCalledByASpeculativeDrainTheyDidNotSee) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto F = f.admit(0, 0, 0, 8 * KiB), G = f.admit(0, 0, 0, 8 * KiB), H = f.admit(8 * KiB);
    ASSERT_TRUE(F && G && H);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    const PassGraph g = b.build();
    auto rf = f.d().record(F, g), rg = f.d().record(G, g);
    ASSERT_EQ(rf->state(), RecordingState::Recording) << rf->refusal();
    ASSERT_EQ(rg->state(), RecordingState::Recording) << rg->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(rf->list(0)->compute(0));
    EXPECT_FALSE(rg->list(0)->compute(0));
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_TRUE(rf->refused().waits()) << rf->refusal();
    ASSERT_TRUE(rg->refused().waits()) << rg->refusal();
    int fCalls = 0, gCalls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(rf->refused().ticket(), [&] { ++fCalls; }));
    ASSERT_TRUE(f.d().frameBudget().whenRoom(rg->refused().ticket(), [&] { ++gCalls; }));
    ASSERT_EQ(fCalls + gCalls, 0) << "a refusal was called as it registered";
    f.t->refuseAllocationsAfter(1);
    Reservation rm;
    rm.scratch = 8 * KiB, rm.readback = 8 * KiB;
    const Admission m = f.d().admit(f.d().frameBudget(), rm);  // gated: its scratch made, its readback refused
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_FALSE(m.frame);
    f.d().reclaim();  // the prefix drains: no return
    EXPECT_EQ(fCalls, 0) << "F was called by a speculative drain it did not see";
    EXPECT_EQ(gCalls, 0) << "G was called by a speculative drain it did not see";
    holder.reset();  // a real return: published memory released and acknowledged (E2)
    f.d().reclaim();
    EXPECT_EQ(fCalls, 1) << "the return did not call F";
    EXPECT_EQ(gCalls, 1) << "the return did not call G";
    rf.reset(), rg.reset();
    F->release();
    G->release();
    H->release();
}

// A maker refused at a gated entry is not called when the speculative prefix it made drains (gpu.h, "Room": the device's
// obstacle, never on the release of memory a refused call made and never published): the exception for a refusal its
// call made no chunk for does not reach it. A persistent range keeps something able to come back. A first refusal
// gates the device; then an admission's gated entry makes its scratch and the device refuses its readback. Its
// ticket waits through its own prefix's drain, and the range's release calls it.
TEST(Room, AGatedMakersRefusalIsNotCalledByItsOwnSpeculativeDrain) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    f.t->refuseAllocationsAfter(0);
    ASSERT_EQ(f.d().allocate(rb, 8 * KiB, "first")->state(), RangeState::Refused);  // gates the device
    f.t->refuseAllocationsAfter(1);
    Reservation rm;
    rm.scratch = 8 * KiB, rm.readback = 8 * KiB;
    const Admission m = f.d().admit(f.d().frameBudget(), rm);  // a gated entry: its scratch made, its readback refused
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_FALSE(m.frame);
    ASSERT_TRUE(m.refused.waits()) << m.what;
    EXPECT_EQ(m.refused.obstacle(), RoomObstacle::Device);
    ASSERT_TRUE(m.refused.lineage()) << "the refusal was not at a gated entry";
    int calls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(m.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 0) << "the gated maker's refusal was called as it registered";
    f.d().reclaim();  // its own prefix drains
    EXPECT_EQ(calls, 0) << "the gated maker's refusal was called by its own speculative drain";
    holder.reset();  // a real return
    f.d().reclaim();
    EXPECT_EQ(calls, 1) << "the return did not call it";
}

// A kept device refusal whose request needs exactly the most room its budget could ever give is not called as it
// registers (the seventh read's F5 boundary, restated for the eighth read's shape: a registration judges a fresh make
// on its whole request, and one equal to the limit still fits). A persistent range keeps something able to come back;
// a refused allocation gates the device. F holds 1 MiB of scratch under a 1.5 MiB frame root, and the device holds no
// more; F's 512 KiB stream region needs the whole 1.5 MiB, and the device refuses its make. Its ticket waits, and the
// range's release calls it.
TEST(FramePool, AKeptRefusalWhoseRequestNeedsExactlyItsBudgetWaitsForAReturn) {
    DeviceOptions o;
    o.budgets.frame = 1 * MiB + 512 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& rb = f.d().residentBudget();
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto F = f.admit(1 * MiB);
    ASSERT_TRUE(F);
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // the device gated
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes());
    const Frame::StreamAnswer a = F->stream(1, 512 * KiB);
    ASSERT_TRUE(a.bytes.empty());
    EXPECT_FALSE(a.refused.never()) << "a request its budget can just hold was answered Never";
    ASSERT_TRUE(a.refused.waits());
    EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Device);
    EXPECT_EQ(a.refused.bytes(), 1 * MiB + 512 * KiB);
    int calls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 0) << "a request its budget can just hold was called as it registered";
    holder.reset();  // a real return: published memory released and acknowledged (E2)
    f.d().reclaim();
    EXPECT_EQ(calls, 1) << "the return did not call it";
    F->release();
}

// A kept device refusal is not answered Never from the frame's room as its make found it (the eighth read, finding 1;
// gpu.h, Refusal: Never is answered only from a check against the state at the moment of the answer). F holds 1 MiB of
// scratch and 1 MiB of stream under a 3 MiB frame root, its scratch all held by a live recording. F's 512 KiB scratch
// slot needs a fresh chunk, and the device refuses its make. Held at its exit, the live recording is dropped (its
// scratch comes back to F's arena) and the root is cut to F's reservation, below what the make's request needed. The
// answer is a ticket, called as it registers (that request no longer fits), and its retry places the slot in the
// scratch that came back.
TEST(Room, AKeptRefusalWhoseFramesOwnRoomCameBackIsATicketAndItsRetryPlacesThere) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(1 * MiB, 1 * MiB);
    ASSERT_TRUE(F);
    Builder lb;
    lb.compute({{lb.scratch(1 * MiB), W, kStageCompute}});
    const PassGraph whole = lb.build();
    auto live = f.d().record(F, whole);  // F's scratch arena, whole
    ASSERT_EQ(live->state(), RecordingState::Recording) << live->refusal();
    Builder b;
    b.compute({{b.scratch(512 * KiB), W, kStageCompute}});
    const PassGraph g = b.build();
    f.t->capMemory(f.t->liveBytes());
    core.armPark(detail::Core::ParkPoint::Exiting);
    std::shared_ptr<Recording> r;
    std::thread t([&] { r = f.d().record(F, g); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Exiting, 5000);
    if (parked) {
        live.reset();                // its scratch comes back to F's arena
        fb.setLimit(F->reserved());  // below the make's request; nothing held is revoked
    }
    core.releasePark(detail::Core::ParkPoint::Exiting);
    t.join();
    ASSERT_TRUE(parked) << "the slot's call did not reach its exit";
    ASSERT_TRUE(r);
    ASSERT_EQ(r->state(), RecordingState::Refused);
    const Refusal answer = r->refused();
    EXPECT_FALSE(answer.never()) << "answered Never from the room its make found: " << r->refusal();
    ASSERT_TRUE(answer.waits()) << r->refusal();
    EXPECT_EQ(answer.obstacle(), RoomObstacle::Device);
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(answer.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "a request the cut made impossible was not called as it registered";
    auto again = f.d().record(F, g);  // the device still capped: only the scratch that came back can place it
    EXPECT_EQ(again->state(), RecordingState::Recording)
        << "its retry was not placed in the scratch that came back: " << again->refusal();
    again.reset(), r.reset();
    F->release();
}

// A device refusal of a fresh make is judged on its whole request, though its frame's reservation holds it (the
// eighth read, finding 2: a request within its frame's reservation still needs fresh memory, which a cut can make
// impossible; the ninth read, R9-2: nothing else calls it here). A persistent range keeps something able to come back;
// a refused allocation gates the device. F holds 1 MiB of scratch under a 3 MiB frame root and grows its reservation
// by 512 KiB; then the device refuses its 512 KiB stream region's gated make, whose request is exactly F's grown
// reservation. Held at its exit, the root is cut to 1 MiB, below the request (nothing held is revoked). Registered
// after the cut, it is called, and its retry answers Never: it does not sleep. Two judgements call it: its request no
// longer fits (registration's `fits`), and the cut moved F's room, which the retry named in its hold (R9-3;
// DeviceImpl::limitLowered). Each alone keeps it green; with the naming removed, `bytes <= reserved_` back turns it
// red, so the case still pins `fits`.
TEST(Room, AFreshMakeWithinItsFramesGrownReservationIsCalledByACutThatMakesItImpossible) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget& rb = f.d().residentBudget();
    auto& core = detail::coreOf(f.d());
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto F = f.admit(1 * MiB);
    ASSERT_TRUE(F);
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // the device gated
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    ASSERT_EQ(F->grow(kWholeFrame, 512 * KiB, {}), Grow::Granted);
    f.t->capMemory(f.t->liveBytes());
    core.armPark(detail::Core::ParkPoint::Exiting);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Exiting, 5000);
    if (parked) fb.setLimit(1 * MiB);  // below the request; F's retry named it, so the cut moves its room too
    core.releasePark(detail::Core::ParkPoint::Exiting);
    t.join();
    ASSERT_TRUE(parked) << "the region's call did not reach its exit";
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits());
    ASSERT_EQ(a.refused.obstacle(), RoomObstacle::Device);
    ASSERT_EQ(a.refused.bytes(), F->reserved()) << "the region's request is not its frame's grown reservation";
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "a fresh make the cut made impossible sleeps";
    const Frame::StreamAnswer retry = F->stream(1, 512 * KiB);
    EXPECT_TRUE(retry.bytes.empty());
    EXPECT_TRUE(retry.refused.never()) << "its retry did not answer Never";
    F->release();
}

// A stale ticket's wake does not end a newer refusal of its frame whose samples match but whose wake differs (the ninth
// read, R9-1; gpu.h, "Stalls": a frame waits until a runnable wake of the refusal it waits on). Under a 3 MiB frame
// root F and G each hold 1 MiB of textures, so neither's own memory makes E6 true; F grows by 512 KiB and a refused
// allocation gates the device. The device refuses F's 512 KiB stream make, and the root is cut to 1 MiB at its exit:
// its ticket X asks 1.5 MiB with no cohort. Then the driver refuses a texture placed in F's arena: ticket Y, 1.5 MiB,
// but no new charge, and it waits. X, registered late, is called (its request no longer fits); Y is not, and F still
// waits on it. So G, refused the same way, closes the two-holder stall on the device and is told AHolderEnds. Were F's
// record ended by X's wake, G would wait alone and both would sleep. Since R9-3 the cut also moves F's room (its retry
// named it), so X's frame generation is no longer Y's and a match on samples would tell them apart here too; with that
// naming removed, X and Y share every sample, and woke without the serial turns the case red.
TEST(Room, AStaleTicketsWakeLeavesANewerRefusalWithTheSameSamplesWaiting) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget& rb = f.d().residentBudget();
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(0, 0, 0, 1 * MiB), G = f.admit(0, 0, 0, 1 * MiB);
    ASSERT_TRUE(F && G);
    ASSERT_EQ(F->grow(kWholeFrame, 512 * KiB, {}), Grow::Granted);
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // the device gated
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes());
    core.armPark(detail::Core::ParkPoint::Exiting);
    Frame::StreamAnswer x;
    std::thread t([&] { x = F->stream(1, 512 * KiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Exiting, 5000);
    if (parked) fb.setLimit(1 * MiB);  // F's retry named it, so the cut moves its room too
    core.releasePark(detail::Core::ParkPoint::Exiting);
    t.join();
    ASSERT_TRUE(parked) << "F's stream call did not reach its exit";
    ASSERT_TRUE(x.bytes.empty());
    ASSERT_TRUE(x.refused.waits());
    ASSERT_EQ(x.refused.obstacle(), RoomObstacle::Device);
    Builder b;
    const uint32_t tex = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{tex, W, kStageCompute}});
    const PassGraph g = b.build();
    f.t->refuseTexturePlacementsAfter(0);
    auto ry = f.d().record(F, g);
    f.t->refuseTexturePlacementsAfter(~uint64_t(0));
    ASSERT_EQ(ry->state(), RecordingState::Refused);
    const Refusal y = ry->refused();
    ASSERT_TRUE(y.waits()) << ry->refusal();
    ASSERT_EQ(y.obstacle(), RoomObstacle::Device);
    EXPECT_EQ(y.bytes(), x.refused.bytes()) << "the two refusals' requests differ";
    int xCalls = 0, yCalls = 0;
    ASSERT_TRUE(fb.whenRoom(y.ticket(), [&] { ++yCalls; }));
    EXPECT_EQ(yCalls, 0) << "a refusal that adds no charge was called as it registered";
    ASSERT_TRUE(fb.whenRoom(x.refused.ticket(), [&] { ++xCalls; }));
    EXPECT_EQ(xCalls, 1) << "the stale ticket, which the cut made impossible, was not called";
    EXPECT_EQ(yCalls, 0);
    f.t->refuseTexturePlacementsAfter(0);
    auto rg = f.d().record(G, g);
    f.t->refuseTexturePlacementsAfter(~uint64_t(0));
    ASSERT_EQ(rg->state(), RecordingState::Refused);
    EXPECT_EQ(rg->refused().action(), Refusal::Action::AHolderEnds)
        << "F's refusal was ended by the stale ticket's wake, so G waits alone: " << rg->refusal();
    ry.reset(), rg.reset();
    F->release();
    G->release();
}

// A cut between a placement's deciding retry and its exit calls the exit's ticket, though no ticket had named the frame
// before (the ninth read, R9-3; gpu.h, "Stalls": a limit cut moves the room of every frame whose retry has decided).
// A persistent range keeps something able to come back; a refused allocation gates the device. F's first 1 MiB of
// scratch is under a 3 MiB frame root; the device refuses its 512 KiB stream region's make. Held there, F grows by
// 1 MiB, granted at once, so the retry finds a larger reservation; held at its exit, the root is cut to 1.5 MiB. The
// ticket's request is the make's, 1.5 MiB, which still fits, and its samples are the retry's: only the cut moving F's
// room calls it. Its retry answers Never: the region now needs F's grown reservation, more than the limit.
TEST(Room, ACutBetweenADecidingRetryAndItsExitCallsTheExitsTicket) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget& rb = f.d().residentBudget();
    auto& core = detail::coreOf(f.d());
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto F = f.admit(1 * MiB);
    ASSERT_TRUE(F);
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // the device gated
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes());
    core.armPark(detail::Core::ParkPoint::Made);
    core.armPark(detail::Core::ParkPoint::Exiting);
    Frame::StreamAnswer a;
    std::thread t([&] { a = F->stream(1, 512 * KiB); });
    const bool made = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    Grow grown = Grow::Refused;
    if (made) grown = F->grow(kWholeFrame, 1 * MiB, {});
    core.releasePark(detail::Core::ParkPoint::Made);
    const bool exiting = made && core.waitParked(detail::Core::ParkPoint::Exiting, 5000);
    if (exiting) fb.setLimit(1 * MiB + 512 * KiB);
    core.releasePark(detail::Core::ParkPoint::Exiting);
    t.join();
    ASSERT_TRUE(made) << "the region's make was not refused";
    ASSERT_TRUE(exiting) << "the region's call did not reach its exit";
    ASSERT_EQ(grown, Grow::Granted);
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits());
    ASSERT_EQ(a.refused.obstacle(), RoomObstacle::Device);
    EXPECT_LE(a.refused.bytes(), fb.limit()) << "the ticket's own request no longer fits: not this world";
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the cut after its retry decided did not call the exit's ticket";
    const Frame::StreamAnswer retry = F->stream(1, 512 * KiB);
    EXPECT_TRUE(retry.bytes.empty());
    EXPECT_TRUE(retry.refused.never()) << "its retry did not answer Never";
    F->release();
}

// A stale ticket's wake does not end a newer refusal that shares all its samples and bytes, with the cut before the
// stale ticket's retry samples the frame, so neither the cut nor R9-3's naming moves the frame's room after it (the
// tenth read, R10-1: the serial and registration's `fits` each isolated). Under a 3 MiB frame root F and G each hold
// 1 MiB of textures; F grows by 512 KiB; a refused allocation gates the device, which is capped at what it holds. F's
// recording X places a small texture, then needs a fresh 512 KiB scratch chunk: the device refuses that gated make,
// and X's first attempt has unwound, its texture's image kept. Held there, a second recording of F takes the
// texture's old place (its kept image), the root is cut to 1 MiB, and the driver refuses texture placements. X's
// retry samples F after the cut and is refused placing its texture at a new place in F's arena, before its scratch
// slot's size check; the exit answers the scratch make's refusal: 1.5 MiB, F's room current, no cohort. Then F's
// recording Y is refused the same texture: the same samples and 1.5 MiB, but no new charge. Y registered waits; X
// registered is called (only `fits`: its request no longer fits), and its wake leaves Y. So G, refused the same way,
// closes the two-holder stall on the device and is told AHolderEnds. X and Y share every sample but differ in
// whether they add a charge: a comparison of samples alone (the token and frame generation) cannot tell them apart and
// turns this red; one of every wake input (6a9209045's) still can. The case where every input matches and only the
// serial tells two refusals apart is Room.AWakeOfARefusalWithEveryWakeInputOfTheNewerLeavesTheNewerWaiting.
TEST(Room, AStaleTicketsWakeLeavesANewerRefusalWhoseSamplesItSharesAfterACutBeforeItsRetry) {
    int xCalls = 0, yCalls = 0;  // before the frames: a waiter a failed check leaves is called as they end
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget& rb = f.d().residentBudget();
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(0, 0, 0, 1 * MiB), G = f.admit(0, 0, 0, 1 * MiB);
    ASSERT_TRUE(F && G);
    ASSERT_EQ(F->grow(kWholeFrame, 512 * KiB, {}), Grow::Granted);
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // the device gated
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes());
    Builder tb;
    const uint32_t tex = tb.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    tb.compute({{tex, W, kStageCompute}});
    const PassGraph texOnly = tb.build();
    Builder xb;
    const uint32_t xt = xb.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    const uint32_t xs = xb.scratch(512 * KiB);
    xb.compute({{xt, W, kStageCompute}, {xs, W, kStageCompute}});
    const PassGraph xg = xb.build();
    core.armPark(detail::Core::ParkPoint::Made);
    std::shared_ptr<Recording> rx, live;
    std::thread t([&] { rx = f.d().record(F, xg); });
    const bool made = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    if (made) {
        live = f.d().record(F, texOnly);  // the texture's old place, its kept image
        fb.setLimit(1 * MiB);
        f.t->refuseTexturePlacementsAfter(0);
    }
    core.releasePark(detail::Core::ParkPoint::Made);
    t.join();
    ASSERT_TRUE(made) << "X's scratch make was not refused";
    ASSERT_TRUE(live && live->state() == RecordingState::Recording) << (live ? live->refusal() : "");
    ASSERT_TRUE(rx);
    ASSERT_EQ(rx->state(), RecordingState::Refused);
    const Refusal x = rx->refused();
    ASSERT_TRUE(x.waits()) << rx->refusal();
    ASSERT_EQ(x.obstacle(), RoomObstacle::Device);
    auto ry = f.d().record(F, texOnly);
    ASSERT_EQ(ry->state(), RecordingState::Refused);
    const Refusal y = ry->refused();
    ASSERT_TRUE(y.waits()) << ry->refusal();
    ASSERT_EQ(y.obstacle(), RoomObstacle::Device);
    EXPECT_EQ(y.bytes(), x.bytes()) << "the two refusals' requests differ";
    ASSERT_TRUE(fb.whenRoom(y.ticket(), [&] { ++yCalls; }));
    EXPECT_EQ(yCalls, 0) << "a refusal that adds no charge was called as it registered";
    ASSERT_TRUE(fb.whenRoom(x.ticket(), [&] { ++xCalls; }));
    EXPECT_EQ(xCalls, 1) << "the stale ticket, which the cut made impossible, was not called";
    EXPECT_EQ(yCalls, 0);
    auto rg = f.d().record(G, texOnly);
    f.t->refuseTexturePlacementsAfter(~uint64_t(0));
    ASSERT_EQ(rg->state(), RecordingState::Refused);
    EXPECT_EQ(rg->refused().action(), Refusal::Action::AHolderEnds)
        << "F's refusal was ended by the stale ticket's wake, so G waits alone: " << rg->refusal();
    rx.reset(), ry.reset(), rg.reset(), live.reset();
    F->release();
    G->release();
}

// A wake of a refusal whose every wake input is the newer refusal's leaves the newer one waiting (the eleventh read:
// only the serial tells them apart). Under a 2 MiB frame root F alone holds 1 MiB of textures. Two recordings' passes
// are refused at their opens, X's (a 16x16 texture) then Y's (32x32), as in
// APassOpenRefusalIsItsOwnRecordingsLineageSoAnotherRecordingsFirstWaits: both tickets carry no frame generation, no
// cohort, F's reservation and no new charge, on the same samples. X alone is registered while nothing else can come
// back, and is called at once; F still waits on Y. G is admitted with 1 MiB of scratch, so Y, registered now, waits.
// G's 512 KiB stream region needs credit F holds: F and G each hold and wait, and G is told AHolderEnds. Were F's
// record ended by X's wake, registering Y would not restore it, G would wait alone and both could sleep.
TEST(Room, AWakeOfARefusalWithEveryWakeInputOfTheNewerLeavesTheNewerWaiting) {
    int xCalls = 0, yCalls = 0;  // before the frames: a waiter a failed check leaves is called as they end
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto F = f.admit(0, 0, 0, 1 * MiB);
    ASSERT_TRUE(F);
    auto graph = [](uint32_t side) {
        Builder b;
        const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, side, side);
        b.compute({{t, W, kStageCompute}});
        return b.build();
    };
    const PassGraph gx = graph(16), gy = graph(32);  // two requests: their placed textures differ
    auto rx = f.d().record(F, gx);
    ASSERT_EQ(rx->state(), RecordingState::Recording) << rx->refusal();
    auto ry = f.d().record(F, gy);
    ASSERT_EQ(ry->state(), RecordingState::Recording) << ry->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(rx->list(0)->compute(0));
    EXPECT_FALSE(ry->list(0)->compute(0));
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_EQ(rx->state(), RecordingState::Refused);
    ASSERT_EQ(ry->state(), RecordingState::Refused);
    const Refusal x = rx->refused(), y = ry->refused();
    ASSERT_TRUE(x.waits()) << rx->refusal();
    ASSERT_TRUE(y.waits()) << ry->refusal();
    ASSERT_EQ(x.obstacle(), RoomObstacle::Device);
    ASSERT_EQ(y.obstacle(), RoomObstacle::Device);
    EXPECT_EQ(y.bytes(), x.bytes()) << "the two refusals' requests differ";
    ASSERT_TRUE(fb.whenRoom(x.ticket(), [&] { ++xCalls; }));
    EXPECT_EQ(xCalls, 1) << "X was not called as it registered (nothing else holds memory)";
    auto G = f.admit(1 * MiB);
    ASSERT_TRUE(G);
    ASSERT_TRUE(fb.whenRoom(y.ticket(), [&] { ++yCalls; }));
    EXPECT_EQ(yCalls, 0) << "Y was called as it registered, though G can give memory back";
    const Frame::StreamAnswer g = G->stream(1, 512 * KiB);
    ASSERT_TRUE(g.bytes.empty());
    EXPECT_EQ(g.refused.action(), Refusal::Action::AHolderEnds)
        << "F's refusal was ended by X's wake, so G waits alone";
    rx.reset(), ry.reset();
    G->release();
    F->release();
}

// A refusal whose wake came while its frame's growth was registered does not stay counted once the growth is served
// (N2's addition to the tenth read: the woke-during-growth false end). Under a 2 MiB frame root an older A is admitted
// empty and F with 1 MiB of textures. A's 2 MiB growth waits on F; F's 512 KiB growth waits behind A. A small F
// recording's pass is refused at its open; only F holds memory, so its Device ticket is called as it registers. A is
// released, with no credit to give, so F's growth is served. G is admitted with 512 KiB of scratch, so something can
// come back for F, and G's 512 KiB stream region needs credit F holds. F's refusal was answered: G is not told
// AHolderEnds against it.
TEST(Room, ARefusalWokenBesideItsFramesGrowthIsNotCountedOnceTheGrowthIsServed) {
    // Before the frames: a growth's callback or a waiter a failed check leaves pending is called as they end.
    bool aDone = false, fGranted = false;
    int calls = 0;
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto A = f.admit(0);
    auto F = f.admit(0, 0, 0, 1 * MiB);
    ASSERT_TRUE(A && F);
    ASSERT_EQ(A->grow(kWholeFrame, 2 * MiB, [&](bool, const std::string&) { aDone = true; }), Grow::Waiting);
    ASSERT_EQ(F->grow(kWholeFrame, 512 * KiB, [&](bool granted, const std::string&) { fGranted = granted; }),
              Grow::Waiting);
    Builder b;
    const uint32_t tex = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{tex, W, kStageCompute}});
    auto r = f.d().record(F, b.build());
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(r->list(0)->compute(0));
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_EQ(r->state(), RecordingState::Refused);
    const Refusal answer = r->refused();
    ASSERT_TRUE(answer.waits()) << r->refusal();
    ASSERT_TRUE(fb.whenRoom(answer.ticket(), [&] { ++calls; }));
    ASSERT_EQ(calls, 1) << "F's ticket was not called as it registered (nothing else holds memory)";
    A->release();
    ASSERT_TRUE(aDone);
    ASSERT_TRUE(fGranted) << "F's growth was not served once A was released";
    auto G = f.admit(512 * KiB);
    ASSERT_TRUE(G);
    const Frame::StreamAnswer g = G->stream(1, 512 * KiB);
    ASSERT_TRUE(g.bytes.empty());
    EXPECT_NE(g.refused.action(), Refusal::Action::AHolderEnds)
        << "G was told to end a holder against F, whose refusal was already answered";
    r.reset();
    G->release();
    F->release();
}

// A released frame's pass refused after its open is not answered Never while its live recording still holds the
// frame's memory (the eighth read, finding 3). F holds an 8 KiB texture arena, where its recording places a texture.
// Since the recording's commit, a maker refused on its first make completes a recovery; F is released (its recording
// still holds the 8 KiB) and its budget is cut to 4 KiB. Then the pass's open is refused for memory. Its answer is a
// ticket, not Never with "nothing the device holds can come back": the recovery since the commit calls it as it
// registers, and its retry reports the release.
TEST(Room, AReleasedFramesPassRefusedAfterARecoveryIsATicketAndItsRetryReportsTheRelease) {
    Fixture f;
    Budget& fb = f.d().frameBudget();
    Budget& rb = f.d().residentBudget();
    auto frame = f.admit(0, 0, 0, 8 * KiB);
    ASSERT_TRUE(frame);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = f.d().record(frame, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    const detail::PressureView before = detail::pressureView(f.d());
    f.t->refuseAllocationsAfter(0);
    EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // its recovery completes
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_NE(detail::pressureView(f.d()).cohort, before.cohort) << "no recovery completed";
    frame->release();  // its recording still holds the 8 KiB
    fb.setLimit(4 * KiB);
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(r->list(0)->compute(0));
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_EQ(r->state(), RecordingState::Refused);
    const Refusal answer = r->refused();
    EXPECT_FALSE(answer.never()) << r->refusal();
    EXPECT_EQ(r->refusal().find("nothing the device holds can come back"), std::string::npos) << r->refusal();
    ASSERT_TRUE(answer.waits()) << r->refusal();
    EXPECT_EQ(answer.obstacle(), RoomObstacle::Device);
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(answer.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the recovery since its commit did not call it as it registered";
    auto again = f.d().record(frame, g);
    EXPECT_EQ(again->state(), RecordingState::Refused);
    EXPECT_EQ(again->refusal(), "the frame is released");
    again.reset(), r.reset();
}

// A device refusal a cut then made impossible is a ticket called as it registers, and Never comes from its retry,
// deciding against the state then (e4's ruling on the eighth read: deviceAnswer and the kept placement answer alike;
// gpu.h, Refusal). A persistent range keeps something able to come back; a refused allocation gates the device, which
// is capped at what it holds. An admission of 1 MiB of scratch (deviceAnswer), or F's 512 KiB stream region beside its
// 1 MiB of scratch (the kept placement), is refused by the device; the frame root is then cut below the request.
TEST(Room, ADeviceRefusalACutMadeImpossibleIsCalledAtOnceAndItsRetryAnswersNever) {
    for (const bool admission : {true, false}) {
        SCOPED_TRACE(admission ? "an admission (deviceAnswer)" : "a kept placement");
        DeviceOptions o;
        o.budgets.frame = 3 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& fb = f.d().frameBudget();
        Budget& rb = f.d().residentBudget();
        auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
        ASSERT_EQ(holder->state(), RangeState::Allocated);
        std::shared_ptr<Frame> F = admission ? nullptr : f.admit(1 * MiB);
        ASSERT_TRUE(admission || F);
        f.t->refuseAllocationsAfter(0);
        EXPECT_EQ(f.d().allocate(rb, 8 * KiB, "refused")->state(), RangeState::Refused);  // the device gated
        f.t->refuseAllocationsAfter(~uint64_t(0));
        f.t->capMemory(f.t->liveBytes());
        Reservation req;
        req.scratch = 1 * MiB;
        Refusal refused;
        if (admission) {
            const Admission a = f.d().admit(fb, req);
            ASSERT_FALSE(a.frame);
            refused = a.refused;
        } else {
            const Frame::StreamAnswer a = F->stream(1, 512 * KiB);
            ASSERT_TRUE(a.bytes.empty());
            refused = a.refused;
        }
        ASSERT_TRUE(refused.waits());
        EXPECT_EQ(refused.obstacle(), RoomObstacle::Device);
        fb.setLimit(admission ? 512 * KiB : 1 * MiB);  // below the request; nothing held is revoked
        int calls = 0;
        ASSERT_TRUE(fb.whenRoom(refused.ticket(), [&] { ++calls; }));
        EXPECT_EQ(calls, 1) << "a request the cut made impossible was not called as it registered";
        if (admission) {
            req.retryOf = refused.lineage();
            const Admission retry = f.d().admit(fb, req);
            EXPECT_FALSE(retry.frame);
            EXPECT_TRUE(retry.refused.never()) << retry.what;
        } else {
            const Frame::StreamAnswer retry = F->stream(1, 512 * KiB);
            EXPECT_TRUE(retry.bytes.empty());
            EXPECT_TRUE(retry.refused.never()) << "its retry did not answer Never";
            F->release();
        }
    }
}

// A cut a placement's make met is not answered Never from the frame's room as that make found it (the audit of every
// Never against gpu.h's rule, Refusal: Never only from the state at the moment of the answer). F holds 1 MiB of scratch
// and 1 MiB of stream under a 3 MiB frame root, its scratch all held by a live recording. F's 512 KiB scratch slot
// reserves a fresh chunk and is held before its make; the root is cut to F's reservation, below the make's request,
// so the make is undone. Held at its exit, the live recording is dropped (its scratch comes back to F's arena). The
// answer is a Bound ticket called as it registers, and its retry places the slot in the scratch that came back.
TEST(FramePool, ACutWhoseFramesOwnRoomCameBackIsATicketAndItsRetryPlacesThere) {
    DeviceOptions o;
    o.budgets.frame = 3 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(1 * MiB, 1 * MiB);
    ASSERT_TRUE(F);
    Builder lb;
    lb.compute({{lb.scratch(1 * MiB), W, kStageCompute}});
    const PassGraph whole = lb.build();
    auto live = f.d().record(F, whole);  // F's scratch arena, whole
    ASSERT_EQ(live->state(), RecordingState::Recording) << live->refusal();
    Builder b;
    b.compute({{b.scratch(512 * KiB), W, kStageCompute}});
    const PassGraph g = b.build();
    const uint64_t made = f.t->framePool().made;
    core.armPark(detail::Core::ParkPoint::Reserved);
    core.armPark(detail::Core::ParkPoint::Exiting);
    std::shared_ptr<Recording> r;
    std::thread t([&] { r = f.d().record(F, g); });
    const bool reserved = core.waitParked(detail::Core::ParkPoint::Reserved, 5000);
    if (reserved) fb.setLimit(F->reserved());  // below the make's request: the make is undone
    core.releasePark(detail::Core::ParkPoint::Reserved);
    const bool exiting = reserved && core.waitParked(detail::Core::ParkPoint::Exiting, 5000);
    if (exiting) live.reset();  // its scratch comes back to F's arena
    core.releasePark(detail::Core::ParkPoint::Exiting);
    t.join();
    ASSERT_TRUE(reserved) << "the slot reserved no fresh chunk";
    ASSERT_TRUE(exiting) << "the slot's call did not reach its exit";
    EXPECT_EQ(f.t->framePool().made, made) << "the slot's chunk was made past the lowered limit";
    ASSERT_TRUE(r);
    ASSERT_EQ(r->state(), RecordingState::Refused);
    const Refusal answer = r->refused();
    EXPECT_FALSE(answer.never()) << "answered Never from the room its make found: " << r->refusal();
    ASSERT_TRUE(answer.waits()) << r->refusal();
    EXPECT_EQ(answer.obstacle(), RoomObstacle::Bound);
    int calls = 0;
    ASSERT_TRUE(fb.whenRoom(answer.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 1) << "the cut's ticket was not called as it registered";
    auto again = f.d().record(F, g);
    EXPECT_EQ(again->state(), RecordingState::Recording)
        << "its retry was not placed in the scratch that came back: " << again->refusal();
    again.reset(), r.reset();
    F->release();
}

// A told refusal recorded beside a frame's registered growth waits on when the growth is served (D1; the told edge of
// growth's end): A and B each hold 1 MiB of a full 2 MiB child. B's stream region waits for credit; A's 512 KiB grow
// registers, a mixed stall (B told). A's own stream region, held behind its growth, is told the stall (AHolderEnds).
// B ends: A's growth is served (A holds 1.5 MiB). C is admitted with the last 512 KiB, and its stream region waits for
// credit where only A and C hold: A, told, waits until its own next call, so C is told the stall too. Ended with A's
// growth, A's told refusal would leave C alone: a plain Wait.
TEST(Room, AToldRefusalBesideAGrowthWaitsOnWhenTheGrowthIsServed) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one, half;
    one.scratch = 1 * MiB, half.scratch = 512 * KiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    const Frame::StreamAnswer b = B.frame->stream(1, 256 * KiB);  // past B's reservation: credit c lacks
    ASSERT_TRUE(b.bytes.empty() && b.refused.waits());
    std::atomic<int> aDone{0};
    ASSERT_EQ(A.frame->grow(kWholeFrame, 512 * KiB, [&](bool, const std::string&) { ++aDone; }), Grow::Waiting);
    const Frame::StreamAnswer a = A.frame->stream(1, 256 * KiB);  // behind its own growth
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_EQ(a.refused.action(), Refusal::Action::AHolderEnds) << "A's refusal beside its growth was not told";
    B.frame->release();
    ASSERT_EQ(aDone.load(), 1) << "B's end did not serve A's growth";
    Admission C = f.d().admit(*c, half);
    ASSERT_TRUE(C.frame) << C.what;
    const Frame::StreamAnswer cAnswer = C.frame->stream(1, 256 * KiB);
    ASSERT_TRUE(cAnswer.bytes.empty());
    EXPECT_EQ(cAnswer.refused.action(), Refusal::Action::AHolderEnds)
        << "A's told refusal ended with its growth: C waits alone";
    C.frame->release();
    A.frame->release();
}

// A grow while the frame's growth waits is a call (D1; the medium read of 366932730..f5f2d85ce, finding 2): it ends the
// told refusal beside the growth, the growth waiting on. As AToldRefusalBesideAGrowthWaitsOnWhenTheGrowthIsServed, until
// A, told, calls grow before B ends: for a small scratch graph its arena holds (Granted, nothing short), or for bytes
// (Refused: its growth waits). B ends and serves A's growth; C's stream region then waits where only A and C hold, and
// A no longer waits: C waits alone, a plain Wait (a told record that outlived A's call would tell C the stall).
TEST(Room, AGrowWhileItsGrowthWaitsIsACallThatEndsItsToldRefusal) {
    for (const bool graphForm : {true, false}) {
        SCOPED_TRACE(graphForm ? "grow for a graph" : "grow for bytes");
        DeviceOptions o;
        o.budgets.frame = 16 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget* c = f.d().frameBudget().child("c", 2 * MiB);
        ASSERT_TRUE(c);
        Reservation one, half;
        one.scratch = 1 * MiB, half.scratch = 512 * KiB;
        Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
        ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
        const Frame::StreamAnswer b = B.frame->stream(1, 256 * KiB);  // past B's reservation: credit c lacks
        ASSERT_TRUE(b.bytes.empty() && b.refused.waits());
        std::atomic<int> aDone{0};
        ASSERT_EQ(A.frame->grow(kWholeFrame, 512 * KiB, [&](bool, const std::string&) { ++aDone; }), Grow::Waiting);
        const Frame::StreamAnswer a = A.frame->stream(1, 256 * KiB);  // behind its own growth
        ASSERT_TRUE(a.bytes.empty());
        ASSERT_EQ(a.refused.action(), Refusal::Action::AHolderEnds) << "A's refusal beside its growth was not told";
        if (graphForm) {
            Builder gb;
            gb.compute({{gb.scratch(64 * KiB), W, kStageCompute}});
            const PassGraph g = gb.build();
            EXPECT_EQ(A.frame->grow(g, [](bool, const std::string&) {}), Grow::Granted);
        } else {
            EXPECT_EQ(A.frame->grow(2, 64 * KiB, [](bool, const std::string&) {}), Grow::Refused);
        }
        EXPECT_TRUE(detail::frameWaitView(*A.frame).waiting) << "A's call ended its growth's waiting";
        EXPECT_FALSE(detail::frameWaitView(*A.frame).told) << "A's call left its told refusal";
        B.frame->release();
        ASSERT_EQ(aDone.load(), 1) << "B's end did not serve A's growth";
        Admission C = f.d().admit(*c, half);
        ASSERT_TRUE(C.frame) << C.what;
        const Frame::StreamAnswer cAnswer = C.frame->stream(1, 256 * KiB);
        ASSERT_TRUE(cAnswer.bytes.empty());
        EXPECT_TRUE(cAnswer.refused.waits()) << "C's region does not wait";
        EXPECT_EQ(cAnswer.refused.action(), Refusal::Action::None) << "A's told refusal outlived its grow: C told a stall";
        C.frame->release();
        A.frame->release();
    }
}

// An attempt a lowered limit undid hands back no lineage (D11, P1's text: the entry is cleared as it leaves), so the
// retry that presents what it was handed is an arrival. H holds 1 MiB of the 4 MiB frame root. The device refuses R
// (1 MiB scratch + 1 MiB stream) under no pressure, then at a gated entry: lineage L. With the device's memory back
// (no event), a gated range is served and publishes: the device is Normal, nothing the gate reads moved. M, an
// admission of 1 MiB, is held before its make; R presenting L attempts (Normal: nothing holds it back) and is held
// with its scratch chunk made. The limit is cut to 3 MiB, below what the pool holds: R's attempt is undone, a Bound
// wait that hands back nothing. M's make is then refused by the device (no credit, no return: the device gated
// again), and the reclaim step frees R's speculative chunk (no return). With the device's memory back again, the
// retry presenting what the cut handed back is an arrival and is served; had the cut handed back L, L would be held
// (nothing the gate reads moved since its entry): the standing refusal, for room the device would give.
TEST(Room, AnAttemptALimitCutUndidHandsBackNoLineageAndItsRetryIsAnArrival) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB, o.budgets.resident = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget& rb = f.d().residentBudget();
    auto& core = detail::coreOf(f.d());
    auto H = f.admit(0, 0, 1 * MiB);  // holds pool room, and keeps E6 false
    ASSERT_TRUE(H);
    Reservation r = parts(1 * MiB, 1 * MiB, 0);
    f.t->capMemory(f.t->liveBytes());
    Admission a = f.d().admit(fb, r);  // under no pressure: it gates the device
    ASSERT_TRUE(a.refused.waits()) << a.what;
    a = f.d().admit(fb, r);  // gated: a gated entry the device refuses
    ASSERT_TRUE(a.refused.waits()) << a.what;
    ASSERT_TRUE(a.refused.lineage());
    r.retryOf = a.refused.lineage();  // L
    f.t->capMemory(~uint64_t(0));
    auto served = f.d().allocate(rb, 4 * KiB, "served");  // a gated arrival the device serves: back to Normal
    ASSERT_EQ(served->state(), RangeState::Allocated) << served->refusal();
    ASSERT_FALSE(detail::pressureView(f.d()).gated);
    core.armPark(detail::Core::ParkPoint::Growth);  // M, held before its make
    Admission m;
    std::thread tm([&] { m = f.d().admit(fb, parts(1 * MiB, 0, 0)); });
    const bool mParked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    core.armPark(detail::Core::ParkPoint::Claimed);  // R, held with its scratch chunk made
    Admission cut;
    std::thread tr([&] { cut = f.d().admit(fb, r); });
    const bool rParked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
    if (mParked && rParked) fb.setLimit(3 * MiB);  // below what the pool holds (H, M's and R's reservations)
    core.releasePark(detail::Core::ParkPoint::Claimed);
    tr.join();
    f.t->capMemory(f.t->liveBytes());  // M's make refused: the device gated again
    core.releasePark(detail::Core::ParkPoint::Growth);
    tm.join();
    ASSERT_TRUE(mParked && rParked) << "M or R made nothing outside the lock";
    ASSERT_FALSE(cut.frame);
    ASSERT_TRUE(cut.refused.waits()) << cut.what;
    ASSERT_EQ(cut.refused.obstacle(), RoomObstacle::Bound) << cut.what;
    EXPECT_FALSE(cut.refused.lineage()) << "the attempt the cut undid handed back the lineage it presented";
    ASSERT_FALSE(m.frame);
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.d().reclaim();  // R's made scratch chunk, speculative, freed: no return (E2)
    f.t->capMemory(~uint64_t(0));  // the device would take R now: no event the gate reads
    r.retryOf = cut.refused.lineage();
    a = f.d().admit(fb, r);
    EXPECT_TRUE(a.frame) << "the retry after the cut was held back as its old lineage's: " << a.what;
    if (a.frame) a.frame->release();
    H->release();
}

// A retry held back at the gate keeps its lineage (D11's other arm): the standing refusal hands back the lineage the
// retry presented, and presenting what it handed back is held back again, with nothing made.
TEST(Room, ARetryHeldBackAtTheGateKeepsItsLineage) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    f.t->capMemory(f.t->liveBytes());
    auto first = f.d().allocate(rb, 4 * KiB, "r");  // under no pressure: it gates the device
    ASSERT_TRUE(first->refused().waits());
    auto gated = f.d().allocate(rb, 4 * KiB, "r");  // a gated entry the device refuses
    ASSERT_TRUE(gated->refused().lineage()) << gated->refusal();
    f.t->capMemory(~uint64_t(0));  // memory from outside the layer: no event
    const uint64_t made = f.t->allocationsMade();
    auto held = f.d().allocate(rb, 4 * KiB, "r", gated->refused().lineage());
    ASSERT_EQ(held->state(), RangeState::Refused) << "the retry presenting its lineage was not held back";
    EXPECT_TRUE(held->refused().lineage()) << "the standing refusal did not hand back the lineage presented";
    auto again = f.d().allocate(rb, 4 * KiB, "r", held->refused().lineage());
    EXPECT_EQ(again->state(), RangeState::Refused) << "presenting the handed-back lineage was an arrival";
    EXPECT_EQ(f.t->allocationsMade(), made) << "a held-back retry made memory";
}

// A caller that never presents its value beside one that does: X arrives fresh each time (a gated entry, refused, a
// Wait by its own acts); Y presents its value and is held back. A real return (the holder's release, acknowledged:
// E2) lets Y enter, and Y is served.
TEST(Room, ACallerThatNeverPresentsItsLineageLeavesOneThatDoesServedOnARealReturn) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    auto holder = f.d().allocate(rb, 8 * KiB, "holder");
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    f.t->capMemory(f.t->liveBytes());
    ASSERT_TRUE(f.d().allocate(rb, 4 * KiB, "x")->refused().waits());  // gates the device
    auto y = f.d().allocate(rb, 4 * KiB, "y");
    ASSERT_TRUE(y->refused().waits());
    Lineage ly = y->refused().lineage();
    ASSERT_TRUE(ly);
    for (int i = 0; i < 3; ++i) {
        EXPECT_TRUE(f.d().allocate(rb, 4 * KiB, "x")->refused().waits()) << "X, fresh, round " << i;
        auto again = f.d().allocate(rb, 4 * KiB, "y", ly);
        EXPECT_TRUE(again->refused().waits()) << "Y, held back, round " << i << ": " << again->refusal();
        if (again->refused().lineage()) ly = again->refused().lineage();
    }
    holder.reset();  // a real return: published memory released and acknowledged (E2)
    f.d().reclaim();
    auto served = f.d().allocate(rb, 4 * KiB, "y", ly);
    EXPECT_EQ(served->state(), RangeState::Allocated) << "Y was not served after a real return: " << served->refusal();
}

// Never's one site, E43: a retry presenting its lineage, made before its ticket is called while a release it needs is
// in progress, answers Wait, not Never (E6 counts every pending free as able to come back). An idle 1 MiB chunk of a
// released frame is the only memory left; the device refuses A twice (the second a gated entry); the pressure step's
// free of the idle chunk is held after the free, before its acknowledgement. A's retry then waits; once the free is
// acknowledged (non-speculative: E2), its ticket is called and its retry is admitted.
TEST(Room, E43ARetryBeforeAPendingReleaseIsAcknowledgedWaitsNotNever) {
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Budget& fb = f.d().frameBudget();
    {
        auto x = f.admit(1 * MiB);
        ASSERT_TRUE(x);
        x->release();  // its 1 MiB chunk idle: the only memory left
    }
    f.t->capMemory(f.t->liveBytes());
    Reservation r;
    r.stream = 512 * KiB;
    Admission a = f.d().admit(fb, r);  // under no pressure: gates the device
    ASSERT_FALSE(a.frame || a.refused.never()) << a.what;
    a = f.d().admit(fb, r);  // gated: a gated entry the device refuses
    ASSERT_TRUE(a.refused.waits()) << a.what;
    r.retryOf = a.refused.lineage();
    ASSERT_TRUE(r.retryOf);
    std::atomic<int> calls{0};
    fb.whenRoom(a.refused.ticket(), [&] { ++calls; });
    ASSERT_EQ(calls.load(), 0);
    core.armPark(detail::Core::ParkPoint::Freed);
    std::thread step([&] { f.d().reclaim(); });  // the pressure step: the idle chunk to its free
    const bool held = core.waitParked(detail::Core::ParkPoint::Freed, 5000);
    Admission early;
    if (held) early = f.d().admit(fb, r);  // before the free is acknowledged
    core.releasePark(detail::Core::ParkPoint::Freed);
    step.join();
    ASSERT_TRUE(held) << "the pressure step freed nothing";
    EXPECT_FALSE(early.frame);
    EXPECT_TRUE(early.refused.waits()) << "a retry while a release it needs is in progress was answered: " << early.what;
    EXPECT_GE(calls.load(), 1) << "the acknowledged free did not call the device waiter";
    if (early.refused.lineage()) r.retryOf = early.refused.lineage();
    a = f.d().admit(fb, r);
    EXPECT_TRUE(a.frame) << "the retry after the acknowledged free was not admitted: " << a.what;
    if (a.frame) a.frame->release();
}

// The closure's scopes (the model's Y2 form): a circle on a child budget's credit beside another root's frame, maker
// and free in progress. A and B each hold 1 MiB of a 2 MiB child of the frame root and each wait for 512 KiB of its
// credit. Under the resident root a frame holds memory and never waits, an admission is held in its make, and the
// pressure step's free of an idle chunk is held before its acknowledgement: none of them is charged through the child,
// so the circle is reported (counted device-wide, another root's busy loop would hide it for ever).
TEST(Room, ACreditCircleBesideAnotherRootsMakerAndFreeInProgressIsReported) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Budget& rb = f.d().residentBudget();
    Reservation one;
    one.scratch = 1 * MiB;
    Admission H = f.d().admit(rb, one);  // another root's frame: holds, never waits
    ASSERT_TRUE(H.frame) << H.what;
    {
        Admission x = f.d().admit(rb, one);
        ASSERT_TRUE(x.frame) << x.what;
        x.frame->release();  // an idle chunk under the resident root, for the pressure step's free
    }
    Budget* c = f.d().frameBudget().child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame);
    Frame::StreamAnswer a = A.frame->stream(1, 512 * KiB);
    ASSERT_TRUE(a.refused.waits());
    std::atomic<int> aCalls{0};
    ASSERT_TRUE(c->whenRoom(a.refused.ticket(), [&] { ++aCalls; }));
    // Another root's maker, held in its make.
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission m;
    std::thread maker([&] {
        Reservation big;
        big.scratch = 2 * MiB;
        m = f.d().admit(rb, big);
    });
    const bool making = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    // The device's pressure (a refused range), and the pressure step's free of the idle chunk held before it counts.
    const uint64_t cap = f.t->liveBytes();
    f.t->capMemory(cap);
    auto refused = f.d().allocate(rb, 64 * KiB, "pressure");
    core.armPark(detail::Core::ParkPoint::Freed);
    std::thread step([&] { f.d().reclaim(); });
    const bool freeing = core.waitParked(detail::Core::ParkPoint::Freed, 5000);
    Frame::StreamAnswer b;
    if (making && freeing) b = B.frame->stream(1, 512 * KiB);
    const int aSeen = aCalls.load();
    core.releasePark(detail::Core::ParkPoint::Freed);
    step.join();
    f.t->capMemory(~uint64_t(0));
    core.releasePark(detail::Core::ParkPoint::Growth);
    maker.join();
    ASSERT_TRUE(making) << "the other root's admission made nothing outside the lock";
    ASSERT_TRUE(freeing) << "the pressure step freed nothing";
    ASSERT_EQ(refused->state(), RangeState::Refused);
    EXPECT_EQ(b.refused.action(), Refusal::Action::AHolderEnds)
        << "the circle under the child was not reported beside another root's maker and free in progress";
    EXPECT_EQ(aSeen, 1) << "the stall's pass did not call A's waiter once";
    if (m.frame) m.frame->release();
    A.frame->release();
    B.frame->release();
    H.frame->release();
}

// A stall that only a speculative free's completion closes is judged as that free completes (the medium read of
// c33a3227d, finding 6). A and B each hold 1 MiB under the frame root; C, under the resident root, holds 1 MiB it grew
// to with nothing placed. The device is gated, its recovery complete, with 512 KiB of headroom. A's and B's 1 MiB
// streams are gated device refusals (Device tickets of no cohort), and C keeps the device's scope open. M, a gated
// admission, makes 512 KiB, is refused its second part and rolls back: its chunk, speculative, pending its free (M's
// ticket is not registered). C ends: a credit under the resident root alone, no chunk, and the pending free keeps the
// scope open; its credit, under another root with no gated call holding the gate, takes the device out of pressure. The
// reclaim step frees the chunk, speculative (no E2) and no recovery's (no cohort): only that hold's stall judgement
// calls A and B. It also pins a Normal refusal and the same-key lineage kept after another root's credit: A's first
// retry attempts (Normal) and the device refuses it under no pressure, a plain Wait on a Device ticket of the recovery
// that refusal begins (owed its cleanup opportunity: no stall obstacle), which has completed when A registers. A's
// next call is no fresh entry: its lineage, entered before C ended, is still held (no E2, no E3 under its own root, and
// the refused attempt keeps it), so the standing refusal answers it, a Device record of no cohort, and A is told the
// stall (AHolderEnds) with nothing made.
TEST(Room, AStallClosedOnlyByASpeculativeFreeIsJudgedWhenTheFreeCompletes) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget& rb = f.d().residentBudget();
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(fb, one), B = f.d().admit(fb, one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    Admission C = f.d().admit(rb, Reservation{});
    ASSERT_TRUE(C.frame) << C.what;
    ASSERT_EQ(C.frame->grow(kWholeFrame, 1 * MiB, nullptr), Grow::Granted);  // holds 1 MiB of credit, no chunk
    f.t->capMemory(f.t->liveBytes() + 512 * KiB);
    // The device gated by a refusal under no pressure, whose recovery (nothing made, nothing pending) completes.
    const uint64_t cohort0 = detail::pressureView(f.d()).cohort;
    auto pressure = f.d().allocate(rb, 1 * MiB, "pressure");
    ASSERT_EQ(pressure->state(), RangeState::Refused);
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    ASSERT_TRUE(detail::pressureView(f.d()).available);
    ASSERT_EQ(detail::pressureView(f.d()).cohort, cohort0 + 1) << "the recovery did not complete";
    std::atomic<int> aCalls{0}, bCalls{0};
    const Frame::StreamAnswer a = A.frame->stream(1, 1 * MiB);  // a gated entry the device refuses
    ASSERT_TRUE(a.refused.waits());
    ASSERT_EQ(a.refused.obstacle(), RoomObstacle::Device);
    ASSERT_TRUE(fb.whenRoom(a.refused.ticket(), [&] { ++aCalls; }));
    const Frame::StreamAnswer b = B.frame->stream(1, 1 * MiB);
    ASSERT_TRUE(b.refused.waits());
    ASSERT_EQ(b.refused.obstacle(), RoomObstacle::Device);
    ASSERT_TRUE(fb.whenRoom(b.refused.ticket(), [&] { ++bCalls; }));
    ASSERT_EQ(aCalls.load() + bCalls.load(), 0) << "called while C held memory beside them";
    // M: gated, its scratch made in the headroom, its stream refused; the made chunk, speculative, to its free.
    Reservation rm;
    rm.scratch = 512 * KiB, rm.stream = 512 * KiB;
    const Admission m = f.d().admit(fb, rm);
    ASSERT_FALSE(m.frame);
    ASSERT_TRUE(m.refused.waits()) << m.what;
    ASSERT_FALSE(detail::pressureView(f.d()).available) << "no speculative free pending";
    C.frame->release();  // a credit under the resident root alone
    EXPECT_EQ(aCalls.load() + bCalls.load(), 0) << "judged stalled while the speculative free was pending";
    EXPECT_FALSE(detail::pressureView(f.d()).gated) << "C's credit did not take the device out of pressure";
    const detail::PressureView before = detail::pressureView(f.d());
    const Reclaimed freed = f.d().reclaim();
    ASSERT_EQ(freed.speculativeBytes, 512 * KiB) << "the reclaim step did not free the speculative chunk";
    EXPECT_EQ(detail::pressureView(f.d()).returnGen, before.returnGen) << "the free was a return (E2)";
    EXPECT_EQ(detail::pressureView(f.d()).cohort, before.cohort) << "the free completed a recovery";
    EXPECT_EQ(aCalls.load(), 1) << "the free's completion closed the stall and did not call A's waiter once";
    EXPECT_EQ(bCalls.load(), 1) << "the free's completion closed the stall and did not call B's waiter once";
    // A's first retry: an attempt the device refuses under no pressure, in the recovery that refusal begins.
    const uint64_t cohortBefore = detail::pressureView(f.d()).cohort;
    const Frame::StreamAnswer first = A.frame->stream(1, 1 * MiB);
    ASSERT_TRUE(first.bytes.empty());
    ASSERT_TRUE(first.refused.waits());
    EXPECT_EQ(first.refused.action(), Refusal::Action::None) << "A's Normal refusal was told a stall";
    ASSERT_EQ(first.refused.obstacle(), RoomObstacle::Device);
    EXPECT_EQ(detail::frameWaitView(*A.frame).cohort, cohortBefore) << "A's Normal refusal is in no recovery";
    EXPECT_TRUE(detail::pressureView(f.d()).gated) << "the device's refusal did not gate it";
    EXPECT_EQ(detail::pressureView(f.d()).cohort, cohortBefore + 1) << "the refusal's recovery did not complete";
    std::atomic<int> firstCalls{0};
    ASSERT_TRUE(fb.whenRoom(first.refused.ticket(), [&] { ++firstCalls; }));
    EXPECT_EQ(firstCalls.load(), 1) << "the recovery, completed, did not call A's late registration once";
    // A's next call: its lineage still held, the standing refusal, told the stall; no fresh entry, nothing made.
    const uint64_t made = f.t->allocationsMade();
    const Frame::StreamAnswer retry = A.frame->stream(1, 1 * MiB);
    EXPECT_TRUE(retry.bytes.empty());
    EXPECT_EQ(retry.refused.action(), Refusal::Action::AHolderEnds) << "A's retry was not told its stall";
    EXPECT_EQ(f.t->allocationsMade(), made) << "A's retry made memory";
    EXPECT_TRUE(detail::frameWaitView(*A.frame).lineageHeld) << "A's lineage was not held: a fresh entry";
    EXPECT_EQ(detail::frameWaitView(*A.frame).cohort, detail::needplan::kNoCohort)
        << "the standing refusal's record has a cohort";
    EXPECT_TRUE(detail::frameWaitView(*B.frame).told) << "B is no longer told";
    EXPECT_EQ(detail::pressureView(f.d()).cohort, cohortBefore + 1) << "A's retry began a recovery: a fresh entry";
    EXPECT_EQ(aCalls.load(), 1);
    EXPECT_EQ(bCalls.load(), 1) << "the stall's report at A's retry called B's waiter, which was called already";
    A.frame->release();
    B.frame->release();
}

// A waiting placement's device obstacle is judged from what its request meets now, not from its refusal's ticket
// alone (D8). F, under a child budget c, and B, under the frame root, each hold 1 MiB; a 256 KiB range is also charged
// to c. The device refuses F's 512 KiB stream region under no pressure, then at a gated entry: its lineage for that
// chunk is held. c's limit is lowered (no credit): F's retry is refused for credit (a Budget ticket), and its chunk
// would still meet the device (the lineage held, nothing the gate reads moved). B's region is then refused by the
// device (its rollback, a marked change, calls F's credit ticket). F's retry closes the stall: F and B both wait on the
// device, where only they hold, with nothing else able to give room: AHolderEnds to F, B's waiter called. Judged by
// the tickets alone F would wait on c's credit only, which no partner holds, and B would be left alone in the
// device's scope: no stall, F told to wait.
TEST(Room, APlacementRefusedForCreditWhoseChunkTheDeviceRefusedIsInTheDevicesStall) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget* c = fb.child("c", 2 * MiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission F = f.d().admit(*c, one), B = f.d().admit(fb, one);
    ASSERT_TRUE(F.frame && B.frame) << F.what << " / " << B.what;
    auto range = f.d().allocate(*c, 256 * KiB, "c's range");  // c's credit, held by no frame
    ASSERT_EQ(range->state(), RangeState::Allocated) << range->refusal();
    f.t->capMemory(f.t->liveBytes());
    Frame::StreamAnswer a = F.frame->stream(1, 512 * KiB);  // under no pressure: it gates the device
    ASSERT_TRUE(a.refused.waits());
    a = F.frame->stream(1, 512 * KiB);  // gated: a gated entry the device refuses (F's lineage for the chunk)
    ASSERT_TRUE(a.refused.waits());
    ASSERT_EQ(a.refused.obstacle(), RoomObstacle::Device);
    c->setLimit(1 * MiB + 512 * KiB);  // F's request still fits c, its extra credit no longer does (no credit)
    a = F.frame->stream(1, 512 * KiB);
    ASSERT_TRUE(a.refused.waits()) << "F's retry was not refused for credit";
    ASSERT_EQ(a.refused.obstacle(), RoomObstacle::Budget);
    std::atomic<int> fCalls{0};
    ASSERT_TRUE(c->whenRoom(a.refused.ticket(), [&] { ++fCalls; }));
    ASSERT_EQ(fCalls.load(), 0);
    const Frame::StreamAnswer b = B.frame->stream(1, 512 * KiB);  // a gated entry the device refuses
    ASSERT_TRUE(b.bytes.empty());
    ASSERT_TRUE(b.refused.waits()) << "B's refusal: F's credit ticket was not woken by B's rollback first";
    ASSERT_EQ(b.refused.obstacle(), RoomObstacle::Device);
    std::atomic<int> bCalls{0};
    ASSERT_TRUE(fb.whenRoom(b.refused.ticket(), [&] { ++bCalls; }));
    ASSERT_EQ(bCalls.load(), 0);
    a = F.frame->stream(1, 512 * KiB);  // F's retry: refused for credit again, its chunk still the device's
    EXPECT_EQ(a.refused.action(), Refusal::Action::AHolderEnds)
        << "the device's stall was not reported: F's chunk the device refused was not its obstacle";
    EXPECT_EQ(bCalls.load(), 1) << "the stall's pass did not call B's waiter once";
    f.t->capMemory(~uint64_t(0));
    F.frame->release();
    B.frame->release();
}

// The closure's partner rule over inherited nodes (needplan::stallGroups; gpu.h, "Stalls": a partner holding there):
// an obstacle holds a frame in the closure when another member holds in its scope, not when two members do. Under the
// frame root, c1 has 2 MiB, 512 KiB of it a range's (held by no frame), and c2 has 1.5 MiB. G, admitted empty under
// c2, registers a 1 MiB growth there (it holds nothing). X holds 1 MiB under c2; H holds 1 MiB under c1 and registers a
// 1 MiB growth, refused by c1 (it could fit there, past the range) and held behind G's (growths first): H takes c2,
// where X holds, from G. X's 512 KiB stream region needs 512 KiB of c2's credit, which fits but waits behind both
// growths (Growth): X takes c1, where H holds, from H. Each frame's closed obstacle is a node only the other holds in,
// linked through the middle growth: the stall is reported (mixed: AHolderEnds to X). Under the rule of two members in
// each closed scope neither node counts, and both frames would be dropped: no stall.
TEST(Room, AStallLinkedThroughNodesEachHeldByTheOtherAloneIsReported) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Budget* c1 = fb.child("c1", 2 * MiB);
    Budget* c2 = fb.child("c2", 1 * MiB + 512 * KiB);
    ASSERT_TRUE(c1 && c2);
    auto range = f.d().allocate(*c1, 512 * KiB, "c1's range");  // c1's credit, held by no frame
    ASSERT_EQ(range->state(), RangeState::Allocated) << range->refusal();
    Reservation one;
    one.scratch = 1 * MiB;
    Admission G = f.d().admit(*c2, Reservation{});
    Admission X = f.d().admit(*c2, one);
    Admission H = f.d().admit(*c1, one);
    ASSERT_TRUE(G.frame && X.frame && H.frame) << G.what << " / " << X.what << " / " << H.what;
    std::atomic<int> gDone{0}, hDone{0};
    ASSERT_EQ(G.frame->grow(kWholeFrame, 1 * MiB, [&](bool, const std::string&) { ++gDone; }), Grow::Waiting);
    ASSERT_EQ(H.frame->grow(kWholeFrame, 1 * MiB, [&](bool, const std::string&) { ++hDone; }), Grow::Waiting);
    const Frame::StreamAnswer x = X.frame->stream(1, 512 * KiB);
    ASSERT_TRUE(x.bytes.empty());
    EXPECT_EQ(x.refused.action(), Refusal::Action::AHolderEnds)
        << "a stall linked through nodes each held by the other alone was not reported (obstacle "
        << int(x.refused.waits() ? x.refused.obstacle() : RoomObstacle::None) << ")";
    EXPECT_EQ(gDone.load() + hDone.load(), 0) << "a growth was answered in a stall not all on growths";
    X.frame->release();  // c2's credit back: G's growth is served (H's still waits on c1)
    EXPECT_EQ(gDone.load(), 1);
    H.frame->release();
    G.frame->release();
}

// A Device refusal carrying a recovery cohort is owed its cleanup opportunity, so it is no stall obstacle
// (needplan::deviceObstacle). A and B each hold 1 MiB under the frame root and ask 1 MiB stream regions the device
// cannot hold, under no pressure: both are makers of one cohort. B's make is refused first (the device gates, its
// recovery starts, A still in flight); then A's: A's exit is the cohort's last, and the recovery completes in that very
// hold, after A's answer is judged. Read from their tickets alone, A and B would both wait on the device where only they
// hold, nothing else outside: AHolderEnds to A before the recovery its cohort is owed. A waits instead, and the
// recovery calls both.
TEST(Room, ACohortsLastExitIsNotAStallBeforeItsRecoveryCompletes) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(fb, one), B = f.d().admit(fb, one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    f.t->capMemory(f.t->liveBytes() + 512 * KiB);
    core.armPark(detail::Core::ParkPoint::Growth);  // A, held before its make
    Frame::StreamAnswer a;
    std::thread t([&] { a = A.frame->stream(1, 1 * MiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    Frame::StreamAnswer b;
    std::atomic<int> bCalls{0};
    if (parked) {
        b = B.frame->stream(1, 1 * MiB);  // refused, A still in flight: the device gates, its recovery starts
        if (b.refused.waits()) fb.whenRoom(b.refused.ticket(), [&] { ++bCalls; });
    }
    const int bBefore = bCalls.load();
    core.releasePark(detail::Core::ParkPoint::Growth);
    t.join();
    f.t->capMemory(~uint64_t(0));
    ASSERT_TRUE(parked) << "A made nothing outside the lock";
    ASSERT_TRUE(b.refused.waits()) << "B's refusal, with A in flight, did not wait";
    EXPECT_EQ(bBefore, 0);
    EXPECT_NE(a.refused.action(), Refusal::Action::AHolderEnds)
        << "the cohort's last exit was told a holder must end before its recovery completed";
    EXPECT_TRUE(a.refused.waits());
    EXPECT_EQ(bCalls.load(), 1) << "the recovery did not call B's waiter";
    A.frame->release();
    B.frame->release();
}

// The pressure step is due for a told Device record whose ticket woke (D1; decide presses for every record the stall
// counts waiting on the device): A and B stall on gated device refusals (both told); A ends, its chunk idle and its
// credit back (E3: B's ticket woke). B, told, still counts as waiting, and the idle chunk is outside the device's scope
// only because the pressure step would retire it: the press is scheduled, and the reclaim step retires and frees the
// chunk. Without it the step runs as an idle point, which keeps the chunk (under the pool's floor).
TEST(Room, AToldDeviceRecordWhoseTicketWokeKeepsThePressureStepDue) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(fb, one), B = f.d().admit(fb, one);
    ASSERT_TRUE(A.frame && B.frame) << A.what << " / " << B.what;
    f.t->capMemory(f.t->liveBytes() + 512 * KiB);
    auto pressure = f.d().allocate(f.d().residentBudget(), 1 * MiB, "pressure");  // gates; its recovery completes
    ASSERT_EQ(pressure->state(), RangeState::Refused);
    const Frame::StreamAnswer a = A.frame->stream(1, 1 * MiB);  // gated entries the device refuses: no cohort
    ASSERT_TRUE(a.refused.waits());
    const Frame::StreamAnswer b = B.frame->stream(1, 1 * MiB);
    ASSERT_EQ(b.refused.action(), Refusal::Action::AHolderEnds) << "A and B did not stall on the device";
    f.t->capMemory(~uint64_t(0));
    f.d().reclaim();  // the pressure so far, spent: nothing idle
    A.frame->release();  // its chunk idle, its credit back: B's ticket woke, B told and waiting
    const Reclaimed r = f.d().reclaim();
    EXPECT_TRUE(r.pressure) << "no pressure step was due for B's told record";
    EXPECT_EQ(r.frameChunks, 1u) << "the idle chunk was not retired and freed";
    EXPECT_EQ(detail::poolView(f.d(), fb).idle.size(), 0u);
    B.frame->release();
}

// A frame whose grow would fit now is not stuck: A answered a frame-local deficit whose growth its child budget can
// still give; B waits on the child's credit. A has no obstacle, so B is told to wait, not AHolderEnds; A's grow is
// granted.
TEST(Room, AFrameWhoseGrowWouldFitIsNotStuckAndNoOtherIsToldAHolderEnds) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget* c = f.d().frameBudget().child("c", 2 * MiB + 256 * KiB);
    ASSERT_TRUE(c);
    Reservation one;
    one.scratch = 1 * MiB;
    Admission A = f.d().admit(*c, one), B = f.d().admit(*c, one);
    ASSERT_TRUE(A.frame && B.frame);
    Frame::StreamAnswer a = A.frame->stream(1, 1 * MiB + 256 * KiB);  // a deficit of 256 KiB, which c can still give
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits());
    Frame::StreamAnswer b = B.frame->stream(1, 512 * KiB);  // 512 KiB of credit c does not have
    ASSERT_TRUE(b.bytes.empty());
    EXPECT_TRUE(b.refused.waits()) << "a frame whose grow fits was counted stuck: B was told AHolderEnds";
    EXPECT_EQ(A.frame->grow(1, 256 * KiB, nullptr), Grow::Granted);
    A.frame->release();
    B.frame->release();
}

// S12's gap (the ruling on the device loan rule; the model's S12, mutation 28 beside it): a frame that still holds a
// loan never gets Never, whatever the loan's size against the chunk the device refused. F holds a 1 MiB scratch chunk
// lent at the pool's bound for its 512 KiB part, with no block in it, and asks a 1.5 MiB stream region; the device has
// 768 KiB free, so the loan's chunk and the free room together would hold it. The refusal waits; the retry it is called
// for, with nothing moved and nothing but F's own chunks on the device (E6), would be Never: instead the loan is given
// back and the whole request decided again (D7): the same chunk, its lineage still held, meets the standing refusal,
// now a Wait (the loan's chunk, idle on the device, can come back). Once the pressure step frees the loan, the redo
// without it fits.
TEST(Room, S12AFramesLoanSmallerThanTheRefusedChunkIsGivenBackNotAnsweredNever) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto z = f.admit(2 * MiB + 768 * KiB);  // holds the pool near its bound while F is admitted
    ASSERT_TRUE(z);
    {
        auto x = f.admit(1 * MiB);
        ASSERT_TRUE(x);
        x->release();  // an idle 1 MiB scratch chunk
    }
    auto F = f.admit(512 * KiB);  // at the bound: lent the idle 1 MiB chunk, charged 512 KiB
    ASSERT_TRUE(F);
    z->release();
    z.reset();
    ASSERT_EQ(F->grow(kWholeFrame, 1536 * KiB, nullptr), Grow::Granted);  // reserved 2 MiB
    Frame::StreamAnswer a = F->stream(1, 1536 * KiB);  // at the bound: Z's idle chunk to its free (a batch)
    ASSERT_TRUE(a.bytes.empty());
    f.d().reclaim();
    ASSERT_EQ(detail::poolView(f.d(), fb).held, 1 * MiB) << "only F's loan in the pool";
    f.t->capMemory(f.t->liveBytes() + 768 * KiB);
    a = F->stream(1, 1536 * KiB);  // the device refuses it (under no pressure: it gates the device)
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits()) << "a device refusal itself answered other than a wait";
    a = F->stream(1, 1536 * KiB);  // gated: a fresh gated entry the device refuses
    ASSERT_TRUE(a.refused.waits());
    std::atomic<int> calls{0};
    fb.whenRoom(a.refused.ticket(), [&] { ++calls; });
    ASSERT_EQ(calls.load(), 1) << "nothing but F's own chunks can come back: its ticket is called for its retry";
    a = F->stream(1, 1536 * KiB);  // the standing refusal, nothing moved
    EXPECT_FALSE(a.refused.never()) << "a frame still holding a loan was answered Never";
    EXPECT_TRUE(a.refused.waits()) << "the loan, with no block in it, was not given back and the request decided again";
    const detail::PoolView v = detail::poolView(f.d(), fb);
    EXPECT_EQ(v.idle.size() + v.retiringChunks.size(), 1u) << "F's loan was not given back";
    std::atomic<int> after{0};
    fb.whenRoom(a.refused.ticket(), [&] { ++after; });
    f.d().reclaim();  // the pressure step frees the given-back loan (published memory: E2)
    EXPECT_EQ(after.load(), 1) << "the waiter was not called when the loan's memory came back";
    a = F->stream(1, 1536 * KiB);
    EXPECT_FALSE(a.bytes.empty()) << "the redo without the loan did not fit: " << int(a.refused.state());
    F->release();
}

// The standing refusal's give-back decides the whole request again (D7, gpu.h "Room": "an unblocked loan is given back
// and the request decided again"), not the standing refusal alone. F holds a 1 MiB scratch chunk lent for its 512 KiB
// part, with no block in it, and has grown to 1600 KiB; its 1088 KiB stream region takes a chunk of its own bytes
// (the 1152 KiB size class would pass the reservation beside the loan). The device refuses it under no pressure, then
// at a gated entry, and then takes memory again (an external lift: no event). The retry, nothing moved, meets the
// standing refusal with nothing but F's own memory on the device: the loan is given back, and the request decided
// again takes the size class, a request whose lineage the device never refused: an arrival, made and served now. A
// re-run of the standing refusal alone would answer Wait for room the device would give.
TEST(Room, TheStandingRefusalsGiveBackDecidesTheWholeRequestAgainAndServesIt) {
    DeviceOptions o;
    o.budgets.frame = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto z = f.admit(2 * MiB + 768 * KiB);  // holds the pool near its bound while F is admitted
    ASSERT_TRUE(z);
    {
        auto x = f.admit(1 * MiB);
        ASSERT_TRUE(x);
        x->release();  // an idle 1 MiB scratch chunk
    }
    auto F = f.admit(512 * KiB);  // at the bound: lent the idle 1 MiB chunk, charged 512 KiB
    ASSERT_TRUE(F);
    z->release();
    z.reset();
    ASSERT_EQ(F->grow(kWholeFrame, 1088 * KiB, nullptr), Grow::Granted);  // reserved 1600 KiB
    constexpr uint64_t kRegion = 1088 * KiB;
    Frame::StreamAnswer a = F->stream(1, kRegion);  // at the bound: Z's idle chunk to its free (a batch)
    ASSERT_TRUE(a.bytes.empty());
    f.d().reclaim();
    ASSERT_EQ(detail::poolView(f.d(), fb).held, 1 * MiB) << "only F's loan in the pool";
    f.t->refuseAllocationsAfter(0);
    a = F->stream(1, kRegion);  // the device refuses it (under no pressure: it gates the device)
    ASSERT_TRUE(a.refused.waits()) << int(a.refused.state());
    a = F->stream(1, kRegion);  // gated: a gated entry the device refuses
    ASSERT_TRUE(a.refused.waits()) << int(a.refused.state());
    f.t->refuseAllocationsAfter(~uint64_t(0));  // the device would take it now: no event the gate reads
    a = F->stream(1, kRegion);  // the standing refusal: the loan given back, the request decided again
    EXPECT_FALSE(a.bytes.empty()) << "the give-back re-ran the standing refusal alone (state "
                                  << int(a.refused.state()) << "), not the whole request's decision";
    const detail::PoolView v = detail::poolView(f.d(), fb);
    EXPECT_EQ(v.idle.size() + v.retiringChunks.size(), 1u) << "F's loan was not given back";
    F->release();
}

// E17's shape on trace, as production stages it: a speculative prefix pending keeps the gate shut, so a frame's
// retry for a new chunk in that interval is answered by the gate (not by the device: the gate is no room, so the frame
// does not wait), every time, and its ticket is called once, when the free is acknowledged and the gate opens.
TEST(Room, ARetryWhileASpeculativeFreeIsPendingWaitsOnTheGateAndIsCalledWhenItOpens) {
    Fixture f;
    auto holder = f.d().allocate(f.d().residentBudget(), 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto F = f.admit(8 * KiB);
    ASSERT_TRUE(F);
    ASSERT_EQ(F->grow(kWholeFrame, 16 * KiB, nullptr), Grow::Granted);  // room in its reservation for a new chunk
    // M: its scratch is made (the prefix) and its readback refused; the prefix, speculative, goes to its free, pending.
    f.t->refuseAllocationsAfter(1);
    Reservation rm;
    rm.scratch = 8 * KiB, rm.readback = 8 * KiB;
    const Admission m = f.d().admit(f.d().frameBudget(), rm);
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_FALSE(m.frame);
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    ASSERT_FALSE(detail::pressureView(f.d()).available) << "the speculative prefix pending did not shut the gate";
    Builder b;
    b.compute({{b.scratch(16 * KiB), W, kStageCompute}});  // a new chunk for F
    const PassGraph g = b.build();
    std::atomic<int> calls{0};
    for (int i = 0; i < 2; ++i) {
        auto r = f.d().record(F, g);
        ASSERT_EQ(r->state(), RecordingState::Refused) << "round " << i;
        EXPECT_TRUE(r->refused().waits()) << r->refusal();
        EXPECT_NE(r->refusal().find("wait for the gate"), std::string::npos) << "round " << i << ": " << r->refusal();
        f.d().frameBudget().whenRoom(r->refused().ticket(), [&] { ++calls; });
    }
    EXPECT_EQ(calls.load(), 0) << "called while the gate was shut";
    const Reclaimed freed = f.d().reclaim();  // the prefix freed and acknowledged: the gate opens
    ASSERT_EQ(freed.speculativeBytes, 8 * KiB);
    EXPECT_TRUE(detail::pressureView(f.d()).available);
    EXPECT_EQ(calls.load(), 2) << "each registered gate ticket was not called once as the gate opened";
    auto served = f.record(F, g);
    EXPECT_EQ(served->state(), RecordingState::Recording) << served->refusal();
}

// G2 on trace: a placement's never-judgement leaves out the memory its target frame holds for itself, which comes back
// only when the waiting caller gives the frame up. A frame holds a 1 MiB scratch chunk, the device can hold nothing
// more, and a stream region needs a new 1 MiB chunk. Its first refusal (under no pressure) waits for its recovery; its
// retry, gated, is refused by the device too, which itself never answers Never: a Wait, whose ticket is called at once
// since nothing but its own frame holds memory (E6); the retry after it, with nothing moved, gets the standing refusal:
// Never. An admission its frame's charge blocks waits; giving the frame up serves it.
TEST(Room, G2APlacementsOwnFrameIsNotMemoryThatCanComeBack) {
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto frame = f.admit(1 * MiB);
    ASSERT_TRUE(frame);
    f.t->capMemory(f.t->liveBytes());
    Frame::StreamAnswer a = frame->stream(7, 1 * MiB);
    ASSERT_TRUE(a.bytes.empty());
    ASSERT_TRUE(a.refused.waits());
    int recovered = 0;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++recovered; });
    EXPECT_EQ(recovered, 1) << "the recovery did not call the placement";
    a = frame->stream(7, 1 * MiB);  // its gated entry, refused: Wait
    ASSERT_TRUE(a.refused.waits()) << "a device refusal answered Never itself";
    int nothingBack = 0;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++nothingBack; });
    EXPECT_EQ(nothingBack, 1) << "nothing but its own frame can come back (E6), and its ticket was not called";
    a = frame->stream(7, 1 * MiB);  // the retry with nothing moved: the standing refusal
    EXPECT_TRUE(a.refused.never()) << "a gated placement with only its own frame holding memory still waits";
    Reservation r;
    r.scratch = 2 * MiB;
    Admission b = f.d().admit(f.d().frameBudget(), r);
    ASSERT_TRUE(b.refused.waits()) << b.what;
    int calls = 0;
    f.d().frameBudget().whenRoom(b.refused.ticket(), [&] { ++calls; });
    frame->release();
    frame.reset();
    EXPECT_EQ(calls, 1) << "giving the frame up did not call the admission its charge blocked";
    f.t->capMemory(~uint64_t(0));
    for (int i = 0; i < 3 && !b.frame; ++i) {  // the frame's idle chunk is in the way: the retry's batch frees it
        b = f.d().admit(f.d().frameBudget(), r);
        if (!b.frame) f.d().reclaim();
    }
    EXPECT_TRUE(b.frame) << b.what;
    if (b.frame) b.frame->release();
}

// ---- E17's independent read at 9d33554f5: two breaks inferred from the code, each shown here first (red at that
// head, before any fix; ruling-third-form.md, "RULING: E17 changed after the independent read") --------------------

// (a) A placement refused for its frame's credit is called when its frame's own slot comes back. Frame A holds a
// scratch chunk and a stream chunk (U each) on a root of 3U beside another frame of U. An earlier recording holds A's
// scratch; a second recording of the same graph fits A's reservation (used + size), misses first fit and needs a new
// scratch arena, whose extra credit the full root refuses: a Budget ticket on the root's marks. The earlier recording
// finishes with A open: its slot is A's again and the same request now places, yet only A's own generation moved.
TEST(Room, APlacementRefusedForCreditIsCalledWhenItsFramesOwnSlotComesBack) {
    constexpr uint64_t U = 64 * KiB;
    DeviceOptions o;
    o.budgets.frame = 3 * U;
    Fixture f(DeviceClass::VulkanCore, o);
    auto other = f.admit(U);  // another allocation charged U under the root
    ASSERT_TRUE(other);
    auto a = f.admit(U, U);  // A: scratch U and stream U; the root is full
    ASSERT_TRUE(a);
    ASSERT_EQ(f.d().frameBudget().used(), 3 * U);
    Builder b;
    b.compute({{b.scratch(U), W, kStageCompute}});
    const PassGraph g = b.build();
    auto earlier = f.record(a, g);  // holds A's scratch chunk whole
    ASSERT_EQ(earlier->state(), RecordingState::Recording) << earlier->refusal();
    auto refused = f.d().record(a, g);
    ASSERT_EQ(refused->state(), RecordingState::Refused);
    ASSERT_TRUE(refused->refused().waits()) << refused->refusal();
    ASSERT_NE(refused->refusal().find("does not fit budget"), std::string::npos) << refused->refusal();
    std::atomic<int> calls{0};
    ASSERT_TRUE(f.d().frameBudget().whenRoom(refused->refused().ticket(), [&] { ++calls; }));
    ASSERT_EQ(calls.load(), 0) << "called while the earlier recording still holds the slot";
    refused.reset();
    ASSERT_NE(f.submitAll(earlier), 0u);
    f.t->completeAll();  // the earlier recording finishes; A stays open
    earlier.reset();
    (void)f.d().finished();  // a device call: deferred callbacks run
    EXPECT_EQ(calls.load(), 1) << "A's own scratch slot came back and the same request now places, but its Budget "
                                  "ticket (the root's marks) was not called";
    auto retry = f.record(a, g);
    EXPECT_EQ(retry->state(), RecordingState::Recording) << "the retry was not served: " << retry->refusal();
}

// (a) with its ticket registered late: A's own scratch slot comes back before the refusal's ticket is registered; the
// registration judges the frame's generation then and calls it at once. A same-shape smaller graph places too.
TEST(Room, AFramesOwnSlotComingBackCallsALateRegistrationAndASmallerSameShapeGraphPlaces) {
    constexpr uint64_t U = 64 * KiB;
    DeviceOptions o;
    o.budgets.frame = 3 * U;
    Fixture f(DeviceClass::VulkanCore, o);
    auto other = f.admit(U);
    ASSERT_TRUE(other);
    auto a = f.admit(U, U);
    ASSERT_TRUE(a);
    Builder b;
    b.compute({{b.scratch(U), W, kStageCompute}});
    const PassGraph g = b.build();
    auto earlier = f.record(a, g);
    ASSERT_EQ(earlier->state(), RecordingState::Recording) << earlier->refusal();
    auto refused = f.d().record(a, g);
    ASSERT_TRUE(refused->refused().waits()) << refused->refusal();
    const RoomTicket ticket = refused->refused().ticket();
    refused.reset();
    ASSERT_NE(f.submitAll(earlier), 0u);
    f.t->completeAll();
    earlier.reset();
    std::atomic<int> calls{0};
    ASSERT_TRUE(f.d().frameBudget().whenRoom(ticket, [&] { ++calls; }));
    EXPECT_EQ(calls.load(), 1) << "a ticket registered after its frame's own slot came back was not called at once";
    Builder small;
    small.compute({{small.scratch(U / 2), W, kStageCompute}});
    auto retry = f.record(a, small.build());
    EXPECT_EQ(retry->state(), RecordingState::Recording) << "the smaller graph was not served: " << retry->refusal();
}

// (a), the readback-hold form: the last drop of a readback hold on a live frame makes its chunk take placements again;
// a placement refused for the extra credit of a new arena while the chunk was held is not called by it.
TEST(Room, APlacementRefusedForCreditIsCalledWhenItsFramesReadbackHoldIsDropped) {
    Fixture f(DeviceClass::VulkanCore, units());  // a frame root of 64 units
    auto frame = f.admit(0, 0, 8 * kUnit);  // one readback chunk of 8 units
    std::unique_ptr<ReadbackHold> hold;
    {
        Builder g1;
        const uint32_t rb = g1.readback(256);
        g1.fill(rb);
        auto r = f.record(frame, g1.build());
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        r->onSegment([&](SegmentEvent&) { hold = r->holdReadback(rb).hold; });
        f.submitAll(r);
        f.t->completeAll();
        ASSERT_TRUE(hold);
    }
    auto filler = f.admit(56 * kUnit);
    ASSERT_EQ(f.d().frameBudget().used(), 64 * kUnit);
    Builder g2;
    const uint32_t rb = g2.readback(4 * kUnit);
    g2.fill(rb);
    const PassGraph graph = g2.build();
    auto refused = f.d().record(frame, graph);  // a held chunk takes nothing new: a new arena, whose credit is refused
    ASSERT_EQ(refused->state(), RecordingState::Refused);
    ASSERT_TRUE(refused->refused().waits()) << refused->refusal();
    ASSERT_NE(refused->refusal().find("does not fit budget"), std::string::npos) << refused->refusal();
    std::atomic<int> calls{0};
    ASSERT_TRUE(f.d().frameBudget().whenRoom(refused->refused().ticket(), [&] { ++calls; }));
    ASSERT_EQ(calls.load(), 0);
    refused.reset();
    hold.reset();  // the frame lives: its chunk is its own again
    EXPECT_EQ(calls.load(), 1) << "the last readback hold went and the same request now places, but its Budget ticket "
                                  "(the root's marks) was not called";
    auto retry = f.record(frame, graph);
    EXPECT_EQ(retry->state(), RecordingState::Recording) << "the retry was not served: " << retry->refusal();
    filler->release();
}

// (b), no holder: a texture the device refuses to place in memory the frame already has (no fresh make), with nothing
// else on the device. An isolated failure is final: within a few retries the answer is Never, not a Device ticket
// that its registration calls at once, for ever.
TEST(Room, ANoMakerDeviceRefusalWithNothingElseOnTheDeviceEndsInNever) {
    Fixture f;
    auto frame = f.admit(0, 0, 0, 8 * KiB);  // the target frame and its texture chunk: the only memory
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    const PassGraph g = b.build();
    f.t->refuseTexturePlacementsAfter(0);
    int waits = 0, calledAtOnce = 0;
    bool never = false;
    for (int i = 0; i < 8; ++i) {
        auto r = f.d().record(frame, g);
        ASSERT_EQ(r->state(), RecordingState::Refused);
        const Refusal answer = r->refused();
        if (answer.never()) {
            never = true;
            break;
        }
        ASSERT_TRUE(answer.waits()) << r->refusal();
        ++waits;
        int called = 0;
        f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++called; });
        calledAtOnce += called;
    }
    f.t->refuseTexturePlacementsAfter(~uint64_t(0));
    EXPECT_TRUE(never) << waits << " retries answered Wait, " << calledAtOnce
                       << " of their tickets called at once at registration, and no Never";
    EXPECT_LE(calledAtOnce, 1) << "a no-maker Device ticket called at once at each registration";
}

// A pass-open device refusal records the lineage of the recording whose pass was refused, not of what its frame recorded
// since (the medium read of c33a3227d, finding 4): F records G1 and then G2, with nothing else on the device; G1's pass
// is refused for memory, then G2's. G2's refusal is its own lineage's first, so it waits. Had G1's refusal recorded the
// frame's latest request (G2's), G2's first refusal would meet that lineage held with nothing able to come back: Never,
// for a request the device had never refused.
TEST(Room, APassOpenRefusalIsItsOwnRecordingsLineageSoAnotherRecordingsFirstWaits) {
    Fixture f;
    auto frame = f.admit(0, 0, 0, 64 * KiB);  // the frame and its texture chunk: the only memory
    ASSERT_TRUE(frame);
    auto graph = [](uint32_t side) {
        Builder b;
        const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, side, side);
        b.compute({{t, W, kStageCompute}});
        return b.build();
    };
    const PassGraph g1 = graph(16), g2 = graph(32);  // two requests: their placed textures differ
    auto r1 = f.d().record(frame, g1);
    ASSERT_EQ(r1->state(), RecordingState::Recording) << r1->refusal();
    auto r2 = f.d().record(frame, g2);
    ASSERT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
    f.t->refusePassOpensAfter(0);
    EXPECT_FALSE(r1->list(0)->compute(0));
    ASSERT_EQ(r1->state(), RecordingState::Refused);
    ASSERT_EQ(r1->refusalKind(), RefusalKind::Physical) << r1->refusal();
    ASSERT_TRUE(r1->refused().waits()) << r1->refusal();
    EXPECT_FALSE(r2->list(0)->compute(0));
    f.t->refusePassOpensAfter(~uint64_t(0));
    ASSERT_EQ(r2->state(), RecordingState::Refused);
    ASSERT_EQ(r2->refusalKind(), RefusalKind::Physical) << r2->refusal();
    EXPECT_TRUE(r2->refused().waits()) << "G2's first refusal met G1's refusal as its own lineage: " << r2->refusal();
}

// (b), a persistent holder: a texture the device refuses to place (no fresh make) while another maker's speculative
// prefix is pending its free. The prefix drains (its free is acknowledged): the refusal gets that one cleanup
// opportunity, a call, though no non-speculative memory returned and something (the holder) can still come back.
TEST(Room, ANoMakerDeviceRefusalIsCalledOnceAfterTheSpeculativePrefixItMetDrains) {
    Fixture f;
    auto holder = f.d().allocate(f.d().residentBudget(), 8 * KiB, "holder");  // persistent: E6 stays false
    ASSERT_EQ(holder->state(), RangeState::Allocated);
    auto target = f.admit(0, 0, 0, 8 * KiB);  // the target frame and its texture chunk
    ASSERT_TRUE(target);
    Builder b;
    const uint32_t t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    b.compute({{t, W, kStageCompute}});
    const PassGraph g = b.build();
    // Another maker, M: its scratch is made (the prefix) and its readback refused; the prefix, speculative, goes to
    // its free, pending.
    f.t->refuseAllocationsAfter(1);
    Reservation rm;
    rm.scratch = 8 * KiB, rm.readback = 8 * KiB;
    const Admission m = f.d().admit(f.d().frameBudget(), rm);
    f.t->refuseAllocationsAfter(~uint64_t(0));
    ASSERT_FALSE(m.frame);
    ASSERT_TRUE(m.refused.waits()) << m.what;
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    // The no-maker refusal, while the prefix is pending.
    f.t->refuseTexturePlacementsAfter(0);
    auto r = f.d().record(target, g);
    f.t->refuseTexturePlacementsAfter(~uint64_t(0));
    ASSERT_EQ(r->state(), RecordingState::Refused);
    const Refusal answer = r->refused();
    ASSERT_TRUE(answer.waits()) << r->refusal();
    std::atomic<int> calls{0};
    ASSERT_TRUE(f.d().frameBudget().whenRoom(answer.ticket(), [&] { ++calls; }));
    ASSERT_EQ(calls.load(), 0) << "called before the prefix drained";
    int mCalls = 0;
    f.d().frameBudget().whenRoom(m.refused.ticket(), [&] { ++mCalls; });
    ASSERT_EQ(mCalls, 0);
    const Reclaimed freed = f.d().reclaim();  // the prefix's free, acknowledged: speculative, no return
    ASSERT_EQ(freed.speculativeBytes, 8 * KiB) << "the prefix was not freed by this step";
    EXPECT_EQ(freed.freed(), 0u);
    EXPECT_EQ(mCalls, 1) << "M's cohort recovery did not call M";
    EXPECT_FALSE(detail::pressureView(f.d()).nothingBack);
    EXPECT_EQ(calls.load(), 1) << "the no-maker refusal was not called after the speculative prefix it met drained "
                                  "(no E2, no cohort, E6 false)";
}

// The read's (b3), the model's world B3': a placement's chunk made for its retry and left unclaimed (the retry was
// refused for credit) is retired as speculative in the call's exit, so the gate stays shut until its free is
// acknowledged and no isolated gated attempt meets the memory it holds. The device is gated (a range refused), then
// given room for one 1 MiB chunk. F's stream region k1 needs a new chunk: its call enters the gate, makes it, and is
// held before its retry. Meanwhile a second call on F takes an idle 2 MiB stream chunk (an exact match, no gate) for
// region k2, so F's arenas hold its whole reservation and k1's retry needs 1 MiB of credit its budget does not have:
// refused, the chunk unclaimed. A loser outside the frame root's pool (a resident range) asks for memory the unclaimed
// chunk holds; a pressure trim then frees that chunk. The loser must be called when that free is acknowledged (it waits
// on the gate, which opens then), not left on a Device ticket no speculative free moves.
TEST(Room, B3AnUnclaimedChunkKeepsTheGateShutUntilItsFreeIsAcknowledged) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Budget* c = f.d().frameBudget().child("c", 16 * MiB);
    ASSERT_TRUE(c);
    Reservation rf;
    rf.scratch = 1 * MiB, rf.stream = 1 * MiB;
    Admission af = f.d().admit(*c, rf);
    ASSERT_TRUE(af.frame) << af.what;
    std::shared_ptr<Frame> F = af.frame;
    Reservation rh;
    rh.scratch = 2 * MiB;
    Admission ah = f.d().admit(*c, rh);  // another holder under c: the credit k1's retry needs is not there
    ASSERT_TRUE(ah.frame) << ah.what;
    {
        Reservation rg;
        rg.stream = 2 * MiB;
        Admission ag = f.d().admit(f.d().frameBudget(), rg);
        ASSERT_TRUE(ag.frame) << ag.what;
        ag.frame->release();  // its 2 MiB stream chunk idle: k2's exact match
    }
    ASSERT_FALSE(F->stream(1, 1 * MiB).bytes.empty());  // k0 fills F's stream arena
    ASSERT_EQ(F->grow(kWholeFrame, 2 * MiB, nullptr), Grow::Granted);  // reserved 4 MiB, 2 MiB in arenas
    c->setLimit(c->used());  // no credit left under c
    // The device gated: a range refused with nothing to spare.
    f.t->capMemory(f.t->liveBytes());
    auto gate = f.d().allocate(f.d().residentBudget(), 64 * KiB, "gate");
    ASSERT_EQ(gate->state(), RangeState::Refused) << gate->refusal();
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes() + 1 * MiB);  // room for k1's chunk, and no more
    core.armPark(detail::Core::ParkPoint::Claimed);
    Frame::StreamAnswer a1;
    std::thread t1([&] { a1 = F->stream(2, 1 * MiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
    bool second = false;
    if (parked) second = !F->stream(3, 2 * MiB).bytes.empty();  // the idle 2 MiB chunk, exact: no gate
    core.releasePark(detail::Core::ParkPoint::Claimed);
    t1.join();
    ASSERT_TRUE(parked) << "k1's call made no chunk for its retry";
    ASSERT_TRUE(second) << "k2 did not take the idle chunk";
    ASSERT_TRUE(a1.bytes.empty()) << "k1's retry was not refused for credit";
    ASSERT_TRUE(a1.refused.waits());
    // The loser, outside the frame root's pool: the memory it needs is the unclaimed chunk's.
    auto lo = f.d().allocate(f.d().residentBudget(), 512 * KiB, "loser");
    ASSERT_EQ(lo->state(), RangeState::Refused) << "the loser was made beside the unclaimed chunk";
    ASSERT_TRUE(lo->refused().waits()) << lo->refusal();
    std::atomic<int> called{0};
    f.d().residentBudget().whenRoom(lo->refused().ticket(), [&] { ++called; });
    EXPECT_EQ(called.load(), 0) << "the loser was called before the unclaimed chunk's free";
    f.d().reclaim();  // the pressure trim: the unclaimed chunk freed (speculative)
    EXPECT_EQ(called.load(), 1) << "the loser was not called when the unclaimed chunk's free was acknowledged (no "
                                   "Device wake: the chunk went idle and its exit counted nothing speculative)";
    auto again = f.d().allocate(f.d().residentBudget(), 512 * KiB, "loser");
    EXPECT_EQ(again->state(), RangeState::Allocated) << again->refusal();
    ah.frame->release();
    F->release();
}

// P1 (the model's world P1, mutation 58 beside it: "the entry kept after a served make"): a frame's gated entry holds
// its lineage only once the device has refused it. F's stream region k1 enters the gate under pressure and the device
// makes its chunk; held at ParkPoint::Claimed, a recording on F takes F's reservation whole (its scratch slot in an idle
// chunk of its size: an exact match, no gate), so k1's retry meets a frame-local deficit and leaves the chunk
// unclaimed, retired as speculative. Its free acknowledged (speculative: no E2) and F grown (a charge, no credit: no
// E3), k1 asked again is an arrival: it enters and is served, the device having the room. Held as a retry of a refused
// lineage, it got the standing refusal: Never here, nothing but F's own memory being able to come back.
TEST(Room, P1AGatedEntryTheDeviceServedHoldsNoLineageAndTheRequestAskedAgainIsServed) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Budget& fb = f.d().frameBudget();
    {
        auto g = f.admit(2 * MiB);
        ASSERT_TRUE(g);
        g->release();  // an idle 2 MiB scratch chunk: the recording's exact match
    }
    auto F = f.admit(0, 1 * MiB);
    ASSERT_TRUE(F);
    ASSERT_FALSE(F->stream(1, 1 * MiB).bytes.empty());  // k0 fills F's stream arena
    ASSERT_EQ(F->grow(kWholeFrame, 2 * MiB, nullptr), Grow::Granted);  // reserved 3 MiB, 1 MiB in arenas
    // The device gated: a range refused with nothing to spare.
    f.t->capMemory(f.t->liveBytes());
    auto gate = f.d().allocate(f.d().residentBudget(), 64 * KiB, "gate");
    ASSERT_EQ(gate->state(), RangeState::Refused) << gate->refusal();
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes() + 1 * MiB);  // room for k1's chunk, and no more
    Builder b;
    b.compute({{b.scratch(2 * MiB), W, kStageCompute}});
    const PassGraph g = b.build();
    std::shared_ptr<Recording> r;
    core.armPark(detail::Core::ParkPoint::Claimed);
    Frame::StreamAnswer a1;
    std::thread t1([&] { a1 = F->stream(2, 1 * MiB); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
    if (parked) r = f.record(F, g);  // F's reservation used whole: 1 MiB of k0, 2 MiB of the slot
    core.releasePark(detail::Core::ParkPoint::Claimed);
    t1.join();
    ASSERT_TRUE(parked) << "k1's call made no chunk for its retry";
    ASSERT_TRUE(r && r->state() == RecordingState::Recording) << (r ? r->refusal() : std::string("no recording"));
    ASSERT_TRUE(a1.bytes.empty()) << "k1's retry took its chunk";
    ASSERT_TRUE(a1.refused.waits());
    ASSERT_EQ(detail::poolView(f.d(), fb).retiringChunks.size(), 1u) << "k1's unclaimed chunk was not retired";
    const uint64_t e2 = detail::pressureView(f.d()).returnGen;
    f.d().reclaim();  // the unclaimed chunk's free, acknowledged
    ASSERT_EQ(F->grow(kWholeFrame, 1 * MiB, nullptr), Grow::Granted);  // reserved 4 MiB: k1 fits it again
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    ASSERT_EQ(detail::pressureView(f.d()).returnGen, e2) << "a speculative free moved E2";
    const Frame::StreamAnswer a2 = F->stream(2, 1 * MiB);
    EXPECT_FALSE(a2.bytes.empty()) << "k1 asked again after its served entry was held back as a refused lineage's retry"
                                   << " (state " << int(a2.refused.state()) << ")";
    r.reset();
    F->release();
}

// P1's production-only case (the same fix): a call that published ended no lineage, so the same request made again by
// the same frame while the device stays Gated (the same graph recorded again: a scratch chunk of the same kind and
// size) was held as a retry of a refused lineage, and answered Never with the device having room. F's first recording
// enters the gate under pressure and the device makes its chunk; held at ParkPoint::Claimed, a range is refused at the
// gate and registers, so F's publication leaves the device Gated. F's second recording of the graph enters and is
// served.
TEST(Room, P1TheSameRequestAfterAPublishedGatedEntryEntersAgainAndIsServed) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(0, 1 * MiB);
    ASSERT_TRUE(F);
    ASSERT_EQ(F->grow(kWholeFrame, 2 * MiB, nullptr), Grow::Granted);  // reserved 3 MiB, 1 MiB in arenas
    f.t->capMemory(f.t->liveBytes());
    auto gate = f.d().allocate(f.d().residentBudget(), 64 * KiB, "gate");
    ASSERT_EQ(gate->state(), RangeState::Refused) << gate->refusal();
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes() + 2 * MiB);  // room for both recordings' chunks
    Builder b;
    b.compute({{b.scratch(1 * MiB), W, kStageCompute}});
    const PassGraph g = b.build();
    std::shared_ptr<Recording> r1;
    std::shared_ptr<ResidentRange> waiter;
    std::atomic<int> gateCalls{0};
    core.armPark(detail::Core::ParkPoint::Claimed);
    std::thread t1([&] { r1 = f.record(F, g); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
    if (parked) {
        waiter = f.d().allocate(f.d().residentBudget(), 64 * KiB, "waiter");  // the gate is the recording's
        if (waiter->state() == RangeState::Refused && waiter->refused().waits())
            f.d().residentBudget().whenRoom(waiter->refused().ticket(), [&] { ++gateCalls; });
    }
    core.releasePark(detail::Core::ParkPoint::Claimed);
    t1.join();
    ASSERT_TRUE(parked) << "the first recording made no chunk";
    ASSERT_TRUE(r1 && r1->state() == RecordingState::Recording) << (r1 ? r1->refusal() : std::string("none"));
    ASSERT_EQ(waiter->state(), RangeState::Refused) << "the range was made beside the recording's maker";
    ASSERT_TRUE(detail::pressureView(f.d()).gated) << "the publication left Gated with a call waiting on the gate";
    auto r2 = f.record(F, g);
    EXPECT_EQ(r2->state(), RecordingState::Recording)
        << "the same request after a published gated entry was held as a refused lineage's retry: " << r2->refusal();
    r2.reset(), r1.reset();
    F->release();
}

// A served Normal make ends the request's earlier lineage (the medium read of ae72c4742, finding 3). F's recording of a
// graph is refused at a gated entry: its lineage holds. The resident root's limit is raised (a credit there: the device
// is Normal; no E2, no E3 under F's root), and with driver room for two chunks the same graph records in Normal, served.
// While that recording holds its chunk, an oversized resident range is refused by the device, which gates it again. A
// second recording of the graph needs the same fresh part: served, since the Normal make ended the old lineage. Held
// by it, the second would be the standing refusal, and with only its own frame holding memory, Never, though the
// device has the room. A Normal attempt the device refuses keeps the lineage (the case of a stall closed only by a
// speculative free walks that), and so does the newer refusal a gated entry records: the third recording, refused at
// its gated entry with no room, holds its lineage, and its retry is held back (nothing made).
TEST(Room, AServedNormalMakeEndsTheRequestsEarlierLineage) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto F = f.admit(0, 1 * MiB);
    ASSERT_TRUE(F);
    ASSERT_EQ(F->grow(kWholeFrame, 4 * MiB, nullptr), Grow::Granted);  // reserved 5 MiB, 1 MiB in arenas
    f.t->capMemory(f.t->liveBytes());
    auto gate = f.d().allocate(f.d().residentBudget(), 64 * KiB, "gate");
    ASSERT_EQ(gate->state(), RangeState::Refused) << gate->refusal();
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    Builder b;
    b.compute({{b.scratch(1 * MiB), W, kStageCompute}});
    const PassGraph g = b.build();
    auto refused = f.d().record(F, g);  // a gated entry the device refuses: the lineage holds
    ASSERT_EQ(refused->state(), RecordingState::Refused) << refused->refusal();
    refused.reset();
    f.d().residentBudget().setLimit(16 * MiB);  // a credit on the resident root: Normal
    ASSERT_FALSE(detail::pressureView(f.d()).gated) << "the raised limit did not take the device out of pressure";
    f.t->capMemory(f.t->liveBytes() + 2 * MiB);  // room for two chunks
    auto r1 = f.d().record(F, g);
    ASSERT_EQ(r1->state(), RecordingState::Recording) << "the Normal make was not served: " << r1->refusal();
    auto big = f.d().allocate(f.d().residentBudget(), 4 * MiB, "big");  // the device refuses it: Gated again
    ASSERT_EQ(big->state(), RangeState::Refused) << big->refusal();
    ASSERT_TRUE(detail::pressureView(f.d()).gated);
    const uint64_t made = f.t->allocationsMade();
    auto r2 = f.d().record(F, g);
    EXPECT_EQ(r2->state(), RecordingState::Recording)
        << "the request a Normal make served was held by its earlier lineage: " << r2->refusal();
    EXPECT_FALSE(r2->refused().never()) << "Never with the device's room for the chunk";
    EXPECT_EQ(f.t->allocationsMade(), made + 1) << "the second recording's chunk was not made";
    // The newer refusal holds: no room left, the third recording's gated entry is refused, and its retry is held back.
    auto r3 = f.d().record(F, g);
    ASSERT_EQ(r3->state(), RecordingState::Refused) << r3->refusal();
    const uint64_t made3 = f.t->allocationsMade();
    auto r3b = f.d().record(F, g);
    EXPECT_EQ(r3b->state(), RecordingState::Refused) << r3b->refusal();
    EXPECT_EQ(f.t->allocationsMade(), made3) << "the retry of a refused gated entry was not held back";
    r3b.reset(), r3.reset(), r2.reset(), r1.reset();
    F->release();
}

// An older call's exit ends only the lineage its attempt saw, not a newer refusal another thread's call recorded on the
// frame meanwhile (finding 3's fix, the concurrent arm). F's scratch recording is refused at a gated entry (its lineage
// holds); a credit on the resident root makes the device Normal, and the same recording on another thread attempts in
// Normal (its exit would end that lineage), is made and held before it takes its chunk (ParkPoint::Claimed). F then
// records a texture the device refuses to place in F's texture chunk: a record-time refusal, the frame's newer
// lineage. The older call exits served. The texture recording's retry, the device still refusing, finds that newer
// lineage held and nothing but F's own memory able to come back: Never, nothing made. Ended by the older call's exit,
// the retry would be an arrival, a fresh Wait.
TEST(Room, AnOlderCallsExitKeepsTheNewerRefusalAnotherCallRecordedOnTheFrame) {
    DeviceOptions o;
    o.budgets.frame = 16 * MiB, o.budgets.resident = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    auto F = f.admit(0, 1 * MiB, 0, 8 * KiB);
    ASSERT_TRUE(F);
    ASSERT_EQ(F->grow(kWholeFrame, 4 * MiB, nullptr), Grow::Granted);
    f.t->capMemory(f.t->liveBytes());
    auto gate = f.d().allocate(f.d().residentBudget(), 64 * KiB, "gate");
    ASSERT_EQ(gate->state(), RangeState::Refused) << gate->refusal();
    Builder bs;
    bs.compute({{bs.scratch(1 * MiB), W, kStageCompute}});
    const PassGraph gs = bs.build();
    Builder bt;
    const uint32_t tex = bt.texture(kTexStorage, Format::RGBA8Unorm, 16, 16);
    bt.compute({{tex, W, kStageCompute}});
    const PassGraph gt = bt.build();
    auto refused = f.d().record(F, gs);  // a gated entry the device refuses: the scratch request's lineage holds
    ASSERT_EQ(refused->state(), RecordingState::Refused) << refused->refusal();
    refused.reset();
    f.d().residentBudget().setLimit(16 * MiB);  // a credit on the resident root: Normal
    ASSERT_FALSE(detail::pressureView(f.d()).gated);
    f.t->capMemory(f.t->liveBytes() + 1 * MiB);
    std::shared_ptr<Recording> older, newer;
    core.armPark(detail::Core::ParkPoint::Claimed);
    std::thread t([&] { older = f.d().record(F, gs); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
    if (parked) {
        f.t->refuseTexturePlacementsAfter(0);
        newer = f.d().record(F, gt);  // a record-time refusal: the frame's newer lineage
    }
    core.releasePark(detail::Core::ParkPoint::Claimed);
    t.join();
    ASSERT_TRUE(parked) << "the older call made no chunk";
    ASSERT_EQ(older->state(), RecordingState::Recording) << older->refusal();
    ASSERT_EQ(newer->state(), RecordingState::Refused) << newer->refusal();
    ASSERT_TRUE(newer->refused().waits()) << newer->refusal();
    newer.reset();
    const uint64_t made = f.t->allocationsMade();
    auto retry = f.d().record(F, gt);
    f.t->refuseTexturePlacementsAfter(~uint64_t(0));
    ASSERT_EQ(retry->state(), RecordingState::Refused) << retry->refusal();
    EXPECT_TRUE(retry->refused().never())
        << "the newer refusal's lineage was ended by the older call's exit: " << retry->refusal();
    EXPECT_EQ(f.t->allocationsMade(), made);
    retry.reset(), older.reset();
    F->release();
}

namespace {
// Until the reclaim thread is quiet: at least `atLeast` steps run, then none for 100 ms (a press it had is spent).
void settleReclaim(Device& d, uint64_t atLeast = 0) {
    auto& core = detail::coreOf(d);
    for (int i = 0; i < 500 && core.reclaimStats().runs < atLeast; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    uint64_t runs = core.reclaimStats().runs;
    for (int i = 0; i < 50; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const uint64_t now = core.reclaimStats().runs;
        if (now == runs) return;
        runs = now;
    }
}
// A Device waiter: `r` admitted on `b` until its refusal's ticket stays registered (a ticket called at registration,
// such as a refusal's recovery's, is answered by the retry it calls for, presenting the lineage). `calls` counts the
// kept ticket's calls; null when the admission did not come to wait.
struct DeviceWaiter {
    Admission a;
    Reservation r;
    std::shared_ptr<std::atomic<int>> calls;
};
DeviceWaiter waitOnDevice(Device& d, Budget& b, Reservation r) {
    DeviceWaiter w;
    w.r = r;
    for (int i = 0; i < 4; ++i) {
        const uint64_t before = detail::coreOf(d).reclaimStats().runs;
        w.a = d.admit(b, w.r);
        if (!w.a.refused.waits()) return w;
        settleReclaim(d, before + 1);  // the refusal's own press, spent on nothing idle
        auto c = std::make_shared<std::atomic<int>>(0);
        b.whenRoom(w.a.refused.ticket(), [c] { ++*c; });
        if (c->load() == 0) {
            w.calls = c;
            return w;
        }
        w.r.retryOf = w.a.refused.lineage();
    }
    return w;
}
bool within(const std::function<bool()>& ok, int ms = 5000) {
    for (int i = 0; i < ms / 10 && !ok(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return ok();
}
}  // namespace

// The pressure step's due wake (the model's completeness check counts it as a due wake for a Device waiter beside an
// idle chunk): production wakes the reclaim then. A Device waiter C is registered first, with nothing idle, so its
// registration's press is spent; a frame stays in flight, so there is no idle point and the idle trim frees nothing.
// Then a chunk goes idle with no E2 and no E3: (a) another frame's loan, with no block in it, given back by the loan
// rule at its credit; (b) an admission undone by a limit lowered before its second make, its rollback returning the
// chunk its commit took. The decision's press (decide(): a Device ticket that stays, beside an idle chunk) wakes the
// reclaim thread, whose pressure step retires the chunk; its free's acknowledgement (E2) calls C, and C's retry is
// served. No call of the test's runs the reclaim step.
TEST(Room, AChunkGoingIdleBesideADeviceWaiterWakesTheReclaim) {
    {  // (a) a loan given back at the credit
        DeviceOptions o;
        o.budgets.frame = 2 * MiB;
        Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        {
            auto x = f.admit(2 * MiB);
            ASSERT_TRUE(x);
            x->release();  // an idle 2 MiB scratch chunk: the pool at its bound
        }
        Budget* c2 = fb.child("c2", 4 * MiB);
        Reservation rl;
        rl.scratch = 1 * MiB;
        Admission al = f.d().admit(*c2, rl);  // lent the 2 MiB chunk at the bound, charged 1 MiB: in flight
        ASSERT_TRUE(al.frame) << al.what;
        ASSERT_TRUE(detail::poolView(f.d(), fb).idle.empty());
        fb.setLimit(8 * MiB);
        Reservation rh;
        rh.scratch = 3 * MiB;
        Admission ah = f.d().admit(*c2, rh);  // another holder under c2: no credit left there
        ASSERT_TRUE(ah.frame) << ah.what;
        f.t->capMemory(f.t->liveBytes() + 512 * KiB);  // room for the loan holder's new region, not for C
        Reservation rc;
        rc.scratch = 1 * MiB;
        DeviceWaiter c = waitOnDevice(f.d(), fb, rc);
        ASSERT_TRUE(c.calls) << "C did not come to wait on the device: " << c.a.what;
        ASSERT_TRUE(detail::poolView(f.d(), fb).idle.empty()) << "a chunk was idle at C's registration";
        settleReclaim(f.d());
        const detail::ReclaimStats before = core.reclaimStats();
        // The loan rule at the credit: with the loan its own, the region's arena needs 1.5 MiB of credit c2 has not
        // got (though c2 could hold it), so the loan, with no block in it, is given back and the region placed anew (a
        // chunk the device has room for).
        const Frame::StreamAnswer s = al.frame->stream(1, 512 * KiB);
        EXPECT_FALSE(s.bytes.empty()) << "the region was not placed anew without the loan (state "
                                      << int(s.refused.state()) << ")";
        EXPECT_TRUE(within([&] { return c.calls->load() > 0; }))
            << "C was not called: the reclaim was not woken for the given-back loan (idle chunks "
            << detail::poolView(f.d(), fb).idle.size() << ", reclaim runs " << core.reclaimStats().runs - before.runs
            << ")";
        EXPECT_TRUE(detail::poolView(f.d(), fb).idle.empty()) << "the given-back loan is still idle";
        EXPECT_GT(core.reclaimStats().pressureFrees, before.pressureFrees) << "no pressure step freed it";
        if (c.calls->load() > 0) {
            Reservation retry = c.r;
            retry.retryOf = c.a.refused.lineage();
            Admission again = f.d().admit(fb, retry);
            EXPECT_TRUE(again.frame) << "C's retry was not served: " << again.what;
            if (again.frame) again.frame->release();
        }
        ah.frame->release();
        al.frame->release();
    }
    {  // (b) a rollback returning the chunk its commit took
        DeviceOptions o;
        o.budgets.frame = 8 * MiB;
        Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
        Budget& fb = f.d().frameBudget();
        auto& core = detail::coreOf(f.d());
        auto K = f.admit(64 * KiB);  // in flight throughout: no idle point
        ASSERT_TRUE(K);
        {
            auto x = f.admit(1 * MiB);
            ASSERT_TRUE(x);
            x->release();  // an idle 1 MiB scratch chunk: D's commit takes it
        }
        settleReclaim(f.d());
        f.t->capMemory(f.t->liveBytes() + 512 * KiB);  // room for D's first make, and no more
        Reservation rd;
        rd.scratch = 1 * MiB, rd.stream = 512 * KiB, rd.readback = 512 * KiB;
        core.armPark(detail::Core::ParkPoint::Claimed);
        Admission ad;
        std::thread td([&] { ad = f.d().admit(fb, rd); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Claimed, 5000);
        DeviceWaiter c;
        Reservation rc;
        rc.stream = 1 * MiB;  // no match for the returned scratch chunk: its retry needs the room the free gives back
        uint64_t held = 0;
        if (parked) {
            c = waitOnDevice(f.d(), fb, rc);  // refused by the device while D makes: its recovery waits for D
            held = detail::poolView(f.d(), fb).held;
            fb.setLimit(held - 512 * KiB);  // below the pool before D's second make; the pool within it once undone
        }
        core.releasePark(detail::Core::ParkPoint::Claimed);
        td.join();
        ASSERT_TRUE(parked) << "D made no first chunk";
        ASSERT_TRUE(c.calls) << "C did not come to wait on the device: " << c.a.what;
        ASSERT_FALSE(ad.frame) << "D was not undone by the lowered limit";
        EXPECT_TRUE(within([&] { return c.calls->load() > 0; }))
            << "C was not called (idle chunks " << detail::poolView(f.d(), fb).idle.size() << ")";
        EXPECT_TRUE(detail::poolView(f.d(), fb).idle.empty())
            << "the chunk D's rollback returned is still idle: the reclaim was not woken for it";
        if (c.calls->load() > 0) {
            Reservation retry = c.r;
            retry.retryOf = c.a.refused.lineage();
            Admission again = f.d().admit(fb, retry);
            EXPECT_TRUE(again.frame) << "C's retry was not served: " << again.what;
            if (again.frame) again.frame->release();
        }
        K->release();
    }
}

// Device::outstanding: what may still come back, or is still being made, read under one hold. With a frame in flight
// (so a dropped object goes to the reclaim step, not to its free at once): a dropped plain range is kept (spare), a
// dropped texture is retired (a pending free), a released frame's chunk is idle, and a staged copy holds staging
// memory. A free parked at ParkPoint::Freed is still pending (in progress); once its step completes it is not.
TEST(Room, OutstandingReadsWhatMayComeBackAndAFreeInProgress) {
    DeviceOptions o;
    o.budgets.frame = 1 * MiB, o.budgets.resident = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Outstanding n = f.d().outstanding();
    EXPECT_EQ(n.pendingFrees + n.makersInFlight + n.idleBytes + n.stagingBytes + n.spareRanges + n.spareBytes, 0u);
    auto K = f.admit(64 * KiB);  // in flight throughout
    ASSERT_TRUE(K);
    {
        auto x = f.admit(128 * KiB);
        ASSERT_TRUE(x);
        x->release();  // its 128 KiB scratch chunk idle
    }
    f.d().allocate(f.d().residentBudget(), 16 * KiB, "kept").reset();  // a plain range dropped: kept for reuse
    const TextureDesc td{Format::RGBA8Unorm, 16, 16, 1, 1, 1, kTexSampled};
    f.d().allocateTexture(f.d().residentBudget(), td, "retired").reset();  // a texture dropped: retired
    n = f.d().outstanding();
    EXPECT_EQ(n.idleBytes, 128 * KiB);
    EXPECT_EQ(n.spareRanges, 1u);
    EXPECT_EQ(n.spareBytes, 16 * KiB);
    EXPECT_EQ(n.pendingFrees, 1u) << "the dropped texture is not a pending free";
    EXPECT_EQ(n.makersInFlight, 0u);
    auto range = f.d().allocate(f.d().residentBudget(), 8 * KiB, "staged");
    ASSERT_EQ(range->state(), RangeState::Allocated);
    auto st = f.d().stage(range);
    ASSERT_TRUE(st && !st->bytes().empty());
    EXPECT_GE(f.d().outstanding().stagingBytes, 8 * KiB) << "a staged copy's staging memory is not counted";
    core.armPark(detail::Core::ParkPoint::Freed);
    std::thread t([&] { f.d().reclaim(); });  // frees the retired texture (no pressure, no idle point)
    const bool parked = core.waitParked(detail::Core::ParkPoint::Freed, 5000);
    const Outstanding during = f.d().outstanding();
    core.releasePark(detail::Core::ParkPoint::Freed);
    t.join();
    ASSERT_TRUE(parked) << "the reclaim step started no free";
    EXPECT_EQ(during.pendingFrees, 1u) << "a free in progress is not pending";
    EXPECT_EQ(f.d().outstanding().pendingFrees, 0u) << "a completed free is still pending";
    st.reset();
    K->release();
}

// An owner's reclaim returns only once the frees another thread is making have ended. A product of two components whose
// second the device refuses leaves the first to be freed, speculative: with the device already short of memory (the
// second refusal), that free is no return and calls nobody, so an owner that saw it pending would wait for ever. `held`:
// the backend answers it with a submission in flight, as Metal does, which is delivered before the free's thread hands it
// back, so it comes back due. The other thread is a second owner's and no reclaim thread, which would hide what is missed.
namespace {
void reclaimBesideAFree(bool held) {
    DeviceOptions o;
    o.budgets.derived = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    auto frame = f.admit(4 * KiB);
    ASSERT_TRUE(frame);
    Builder b;
    b.compute({{b.scratch(4 * KiB), W, kStageCompute}});
    const Serial s = held ? f.submitAll(f.record(frame, b.build())) : 0;
    const std::vector<ComponentDesc> two{{SlotKind::Bytes, 64 * KiB, {}, "a"}, {SlotKind::Bytes, 64 * KiB, {}, "b"}};
    f.t->capMemory(f.t->liveBytes() + 96 * KiB);
    auto first = f.d().product(f.d().derivedBudget(), two, "p");
    ASSERT_TRUE(first->refused().waits()) << first->refusal();
    ASSERT_EQ(first->refused().ticket().obstacle(), RoomObstacle::Device);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.d().outstanding().pendingFrees, 0u);
    core.armPark(detail::Core::ParkPoint::Freed);
    if (held) f.t->parkFrees(s);
    auto again = f.d().product(f.d().derivedBudget(), two, "p", first->refused().lineage());
    EXPECT_TRUE(again->refused().waits()) << again->refusal();
    std::thread other([&] { f.d().reclaim(); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Freed, 5000);
    std::atomic<int> calls{0};
    EXPECT_TRUE(f.d().derivedBudget().whenRoom(again->refused().ticket(), [&] { ++calls; }));
    const uint64_t during = f.d().outstanding().pendingFrees;
    if (held) f.t->completeAll();  // the device releases the memory, and the submission is delivered
    std::atomic<bool> back{false};
    uint64_t after = 0;
    std::thread owner([&] {
        f.d().reclaim();
        after = f.d().outstanding().pendingFrees;
        back = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const bool early = back;
    core.releasePark(detail::Core::ParkPoint::Freed);
    owner.join();
    other.join();
    if (held) f.t->parkFrees(0);
    frame->release();
    ASSERT_TRUE(parked) << "nothing was freed";
    EXPECT_EQ(during, 1u);
    EXPECT_FALSE(early) << "reclaim returned beside a free in progress";
    EXPECT_EQ(after, 0u);
    EXPECT_EQ(calls.load(), 0) << "the free of what no call published called a ticket";
}
}  // namespace
TEST(Room, ReclaimWaitsForAnotherThreadsFrees) { reclaimBesideAFree(false); }
TEST(Room, ReclaimAsksAgainForWhatAnotherThreadHandsBackDue) { reclaimBesideAFree(true); }

// A ticket called inside a step, here by the bound the system's budget gives back while the step has a texture to free, may
// call reclaim: it does not wait for the frees of its own step.
TEST(Room, ReclaimInsideATicketsCallReturns) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto held = f.admit(4 * MiB);
    ASSERT_TRUE(held);
    f.t->memoryBudget(f.t->budgetedBytes() - 1 * MiB);
    ASSERT_TRUE(f.d().reclaim());  // the frame pool's bound is lowered
    Reservation r;
    r.scratch = 8 * MiB;
    const Admission waits = f.d().admit(f.d().frameBudget(), r);
    ASSERT_TRUE(waits.refused.waits()) << waits.what;
    int calls = 0;
    ASSERT_TRUE(f.d().frameBudget().whenRoom(waits.refused.ticket(), [&] { ++calls, f.d().reclaim(); }));
    f.d().allocateTexture(f.d().residentBudget(), {Format::RGBA8Unorm, 16, 16, 1, 1, 1, kTexSampled}, "retired").reset();
    ASSERT_EQ(f.d().outstanding().pendingFrees, 1u);
    f.t->memoryBudget(f.t->budgetedBytes() + 64 * MiB);
    ASSERT_EQ(calls, 0);
    f.d().reclaim();
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(f.d().outstanding().pendingFrees, 0u);
    held->release();
}

// Device::outstanding counts a make in flight: a range's memory parked at ParkPoint::Made, between its reservation and
// its exit, is one maker; once it publishes, none.
TEST(Room, OutstandingCountsAMakeInFlight) {
    DeviceOptions o;
    o.budgets.resident = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Made);
    std::shared_ptr<ResidentRange> r;
    std::thread t([&] { r = f.d().allocate(f.d().residentBudget(), 24 * KiB, "made"); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);
    const Outstanding during = f.d().outstanding();
    core.releasePark(detail::Core::ParkPoint::Made);
    t.join();
    ASSERT_TRUE(parked) << "the range was not made";
    EXPECT_EQ(during.makersInFlight, 1u);
    ASSERT_EQ(r->state(), RangeState::Allocated);
    EXPECT_EQ(f.d().outstanding().makersInFlight, 0u);
}

// A refusal's obstacle and bytes (RoomTicket::obstacle, bytes; Refusal's reads): one refusal per obstacle a call can
// meet, each with the request's charge on its budget, and none on a refusal that does not wait. The device's, for each
// creation, is Budget.ADeviceRefusalDoesNotCallItsOwnCallerAtOnce; an OwnEvent's (LoansEnd),
// Room.AFramesOwnLoanWithABlockInItAnswersLoansEndAndARedoWithoutLoansIsServed.
TEST(Room, ARefusalReadsTheObstacleItMetAndTheRequestsBytes) {
    EXPECT_EQ(Refusal{}.obstacle(), RoomObstacle::None);
    EXPECT_EQ(Refusal{}.bytes(), 0u);
    {  // Budget (a range, a staged copy), Never (larger than the budget can ever hold)
        DeviceOptions o;
        o.budgets.resident = 1 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        auto keep = f.d().allocate(f.d().residentBudget(), 768 * KiB, "keep");
        ASSERT_EQ(keep->state(), RangeState::Allocated);
        auto r = f.d().allocate(f.d().residentBudget(), 300 * KiB, "r");
        ASSERT_TRUE(r->refused().waits()) << r->refusal();
        EXPECT_EQ(r->refused().obstacle(), RoomObstacle::Budget);
        EXPECT_EQ(r->refused().bytes(), 300 * KiB);
        auto st = f.d().stage(keep);
        ASSERT_TRUE(st && st->refused().waits());
        EXPECT_EQ(st->refused().obstacle(), RoomObstacle::Budget);
        EXPECT_EQ(st->refused().bytes(), 768 * KiB) << "a staged copy's ticket carries its staging charge";
        auto big = f.d().allocate(f.d().residentBudget(), 2 * MiB, "big");
        ASSERT_TRUE(big->refused().never());
        EXPECT_EQ(big->refused().obstacle(), RoomObstacle::None) << "a Never carries no ticket";
        EXPECT_EQ(big->refused().bytes(), 0u);
    }
    {  // Bound (an admission at its pool's bound, the idle chunk no match): its frame charge
        DeviceOptions o;
        o.budgets.frame = 2 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        {
            auto x = f.admit(2 * MiB);
            ASSERT_TRUE(x);
            x->release();
        }
        const Reservation rb = parts(0, 0, 1 * MiB);
        Admission a = f.d().admit(f.d().frameBudget(), rb);
        ASSERT_TRUE(a.refused.waits()) << a.what;
        EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Bound);
        EXPECT_EQ(a.refused.bytes(), f.d().frameCharge(rb));
    }
    {  // Device, the standing refusal's Device, then Gate (a maker in flight while Gated)
        DeviceOptions o;
        o.budgets.resident = 1 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        auto& core = detail::coreOf(f.d());
        auto keep = f.d().allocate(f.d().residentBudget(), 16 * KiB, "keep");  // something that can come back
        f.t->capMemory(f.t->liveBytes());
        auto r = f.d().allocate(f.d().residentBudget(), 64 * KiB, "r");  // gates the device
        ASSERT_TRUE(r->refused().waits());
        EXPECT_EQ(r->refused().obstacle(), RoomObstacle::Device);
        EXPECT_EQ(r->refused().bytes(), 64 * KiB);
        r = f.d().allocate(f.d().residentBudget(), 64 * KiB, "r", r->refused().lineage());  // a gated entry, refused
        ASSERT_TRUE(r->refused().waits());
        ASSERT_TRUE(r->refused().lineage());
        r = f.d().allocate(f.d().residentBudget(), 64 * KiB, "r", r->refused().lineage());  // held at the gate
        ASSERT_TRUE(r->refused().waits()) << r->refusal();
        EXPECT_EQ(r->refused().obstacle(), RoomObstacle::Device) << "the standing refusal's Wait is not a Device one";
        EXPECT_EQ(r->refused().bytes(), 64 * KiB);
        f.t->capMemory(f.t->liveBytes() + 32 * KiB);
        core.armPark(detail::Core::ParkPoint::Create);
        std::shared_ptr<ResidentRange> maker;
        std::thread t([&] { maker = f.d().allocate(f.d().residentBudget(), 32 * KiB, "maker"); });
        const bool parked = core.waitParked(detail::Core::ParkPoint::Create, 5000);
        std::shared_ptr<ResidentRange> g;
        if (parked) g = f.d().allocate(f.d().residentBudget(), 8 * KiB, "gated");
        core.releasePark(detail::Core::ParkPoint::Create);
        t.join();
        ASSERT_TRUE(parked) << "the maker made no memory";
        ASSERT_TRUE(g && g->refused().waits());
        EXPECT_EQ(g->refused().obstacle(), RoomObstacle::Gate);
        EXPECT_EQ(g->refused().bytes(), 8 * KiB);
    }
    {  // Surface (a surface the reservation names is another frame's), Growth (a growth waits on the chain)
        DeviceOptions o;
        o.budgets.frame = 128 * KiB;
        Fixture f(DeviceClass::VulkanCore, o);
        auto s = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
        ASSERT_TRUE(s[0]);
        Reservation rs;
        rs.scratch = 64 * KiB, rs.surfaces = {s[0]};
        Admission holder = f.d().admit(f.d().frameBudget(), rs);
        ASSERT_TRUE(holder.frame) << holder.what;
        Admission busy = f.d().admit(f.d().frameBudget(), rs);
        ASSERT_TRUE(busy.refused.waits()) << busy.what;
        EXPECT_EQ(busy.refused.obstacle(), RoomObstacle::Surface);
        EXPECT_EQ(busy.refused.bytes(), f.d().frameCharge(rs));
        auto h = f.admit(64 * KiB);  // the budget whole
        ASSERT_TRUE(h);
        ASSERT_EQ(holder.frame->grow(1, 64 * KiB, [](bool, const std::string&) {}), Grow::Waiting);
        const Reservation rx = parts(32 * KiB, 0, 0);
        Admission x = f.d().admit(f.d().frameBudget(), rx);
        ASSERT_TRUE(x.refused.waits()) << x.what;
        EXPECT_EQ(x.refused.obstacle(), RoomObstacle::Growth);
        EXPECT_EQ(x.refused.bytes(), f.d().frameCharge(rx));
        h->release();  // the growth served
        holder.frame->release();
    }
    {  // Frame (a frame-local shortage: no bytes), and a placement's Budget: its reservation with the new chunk
        DeviceOptions o;
        o.budgets.frame = 4 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget* c = f.d().frameBudget().child("c", 2 * MiB);
        Reservation r1;
        r1.scratch = 1 * MiB;
        Admission F = f.d().admit(*c, r1);
        ASSERT_TRUE(F.frame) << F.what;
        Frame::StreamAnswer a = F.frame->stream(1, 2 * MiB);
        ASSERT_TRUE(a.refused.waits());
        EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Frame);
        EXPECT_EQ(a.refused.bytes(), 0u) << "a Frame ticket carries bytes";
        Admission H = f.d().admit(*c, r1);  // c's credit whole
        ASSERT_TRUE(H.frame) << H.what;
        a = F.frame->stream(1, 512 * KiB);  // a new stream arena: 512 KiB beyond F's reservation, which c lacks
        ASSERT_TRUE(a.refused.waits());
        EXPECT_EQ(a.refused.obstacle(), RoomObstacle::Budget);
        EXPECT_EQ(a.refused.bytes(), 1 * MiB + 512 * KiB) << "a placement's ticket carries its frame's reservation "
                                                              "with the new chunk placed";
        H.frame->release();
        F.frame->release();
    }
}

// R2: a device waiter whose wait becomes a pool refusal is called, so its retry batches. A 2 MiB root, a resident
// allocation live, the device capped at its live bytes: a 2 MiB readback request is refused by the device. The mark is
// spent by a reclaim, the cap lifted, and a 2 MiB scratch frame admitted and released before the ticket registers (its
// credit back to the root). The device would give memory now, but the pool is at its bound with an idle chunk that is
// no match: nothing frees it unless the waiter is called and its retry schedules the batch.
TEST(FramePool, R2ADeviceWaiterThatBecomesPoolBoundIsCalled) {
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    o.budgets.resident = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto range = f.d().allocate(f.d().residentBudget(), 64 * KiB, "live");
    ASSERT_EQ(range->state(), RangeState::Allocated);
    f.t->capMemory(f.t->liveBytes());
    const Reservation rb = parts(0, 0, 2 * MiB);
    Admission w = f.d().admit(fb, rb);
    ASSERT_FALSE(w.frame || w.refused.never()) << w.what;
    ASSERT_NE(w.what.find("the device refused"), std::string::npos) << w.what;
    f.d().reclaim();  // the mark spent
    f.t->capMemory(~uint64_t(0));
    {
        auto x = f.admit(2 * MiB);
        ASSERT_TRUE(x);
        x->release();
    }
    std::atomic<int> calls{0};
    fb.whenRoom(w.refused.ticket(), [&] { ++calls; });
    for (int i = 0; i < 3 && !calls.load(); ++i) f.d().reclaim();
    EXPECT_EQ(calls.load(), 1) << "the device waiter was never called: the idle scratch chunk stays";
    for (int i = 0; i < 3 && calls.load() && !w.frame; ++i) {
        w = f.d().admit(fb, rb);
        if (!w.frame) f.d().reclaim();
    }
    EXPECT_TRUE(w.frame) << w.what;
    if (w.frame) w.frame->release();
}

// Two admissions a device that gives nothing more refuses end in never, not in calls back and forth (the model's capped
// worlds; mutation 8 there). A's 1 MiB scratch admission is held before its make; B's 1 MiB stream admission is refused
// by the device beside A's reservation (which might yet be made), so B waits on the device, and the device is gated.
// Then A's make is refused: A and B were both of the cohort B's refusal closed, so its recovery, complete as A leaves,
// calls each once; their retries are gated, nothing can come back, and each is answered never on the retry that
// presents its gated refusal's lineage.
TEST(FramePool, TwoAdmissionsACappedDeviceRefusesEndInNever) {
    DeviceOptions o;
    o.budgets.frame = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    f.t->capMemory(f.t->liveBytes());
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission a;
    std::thread first([&] {
        Reservation r;
        r.scratch = 1 * MiB;
        a = f.d().admit(fb, r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    Reservation rb;
    rb.stream = 1 * MiB;
    Admission b;
    std::atomic<int> calls{0};
    if (parked) {
        b = f.d().admit(fb, rb);
        if (!b.frame && !b.refused.never()) fb.whenRoom(b.refused.ticket(), [&] { ++calls; });
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    first.join();
    ASSERT_TRUE(parked) << "A did not reach its make";
    EXPECT_FALSE(b.frame || b.refused.never()) << "B, refused beside A's reservation, waits on the device: " << b.what;
    ASSERT_TRUE(a.refused.waits()) << "A, of the recovering cohort, does not wait for its recovery: " << a.what;
    EXPECT_EQ(calls.load(), 1) << "B's device ticket was not called once by the cohort's recovery";
    int aCalls = 0;
    fb.whenRoom(a.refused.ticket(), [&] { ++aCalls; });
    EXPECT_EQ(aCalls, 1) << "the completed recovery did not call A once";
    // Each retry, gated, makes a fresh gated entry (neither earlier refusal was one: no lineage to present); the device
    // refuses it, a Wait with a lineage, its ticket called at once (nothing can come back, E6); the retry presenting
    // it gets the standing refusal, Never.
    auto finalRetry = [&](Reservation r, const char* who) {
        EXPECT_FALSE(r.retryOf) << who << ": a refusal of a call that made no gated entry handed back a lineage";
        Admission x = f.d().admit(fb, r);
        ASSERT_TRUE(x.refused.waits()) << who << "'s gated retry: " << x.what;
        int called = 0;
        fb.whenRoom(x.refused.ticket(), [&] { ++called; });
        EXPECT_EQ(called, 1) << who << "'s ticket was not called for its retry";
        r.retryOf = x.refused.lineage();
        x = f.d().admit(fb, r);
        EXPECT_TRUE(x.refused.never()) << who << "'s retry presenting its lineage: " << x.what;
    };
    rb.retryOf = b.refused.lineage();
    finalRetry(rb, "B");
    Reservation ra;
    ra.scratch = 1 * MiB;
    ra.retryOf = a.refused.lineage();
    finalRetry(ra, "A");
    EXPECT_EQ(calls.load(), 1);
}

// R4: a registered no-loan ticket keeps the no-loan rule in its dry answer. A root holds idle 1 MiB scratch, 3 MiB
// stream and 2 MiB stream (the 3 MiB the least recently used). A no-loan request for 1 MiB scratch + 1 MiB stream is
// refused at the bound; its batch retires the 3 MiB stream chunk (never its own scratch match) and leaves the 2 MiB
// one idle. Its ticket, registered then, is not called before the free completes (starting a free is no marked
// change); after the reclaim it is, and its retry is admitted with no loan.
TEST(FramePool, R4ANoLoanRequestsBatchKeepsItsMatchAndItsRetryIsNotLent) {
    DeviceOptions o;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    const Reservation a = parts(1 * MiB, 3 * MiB, 0), b = parts(0, 2 * MiB, 0);
    fb.setLimit(f.d().frameCharge(a) + f.d().frameCharge(b));
    {
        auto x = f.admit(1 * MiB, 3 * MiB);
        auto y = f.admit(0, 2 * MiB);
        ASSERT_TRUE(x && y);
        x->release();
        y->release();
    }
    Reservation u = parts(1 * MiB, 1 * MiB, 0);
    u.noLoan = true;
    Admission w = f.d().admit(fb, u);
    ASSERT_FALSE(w.frame || w.refused.never()) << w.what;
    std::atomic<int> calls{0};
    fb.whenRoom(w.refused.ticket(), [&] { ++calls; });
    EXPECT_EQ(calls.load(), 0) << "the ticket was called before its batch's free completed";
    f.d().reclaim();
    EXPECT_EQ(calls.load(), 1) << "the ticket did not fire once the room came back";
    w = f.d().admit(fb, u);
    ASSERT_TRUE(w.frame) << w.what;
    EXPECT_EQ(w.frame->held(), w.frame->reserved()) << "the no-loan retry was lent";
    w.frame->release();
}

// ---- The closing read of 8ea3495dc..99463b565 (2026-12-16 ~17:20Z): its production finding as a named case --------

// F3: every registration is answered. A 1 MiB root holds a 1 MiB scratch frame; a 1 MiB stream request is refused on
// its budget and registers its ticket; the scratch frame is released, its chunk idle below the floor and no match.
// The release calls the ticket (by scope), and its retry, stopped at the pool's bound, schedules its batch and is
// admitted after a reclaim.
TEST(FramePool, F3ATicketRefusedOnItsBudgetIsCalledAndItsRetryBatches) {
    DeviceOptions o;
    o.budgets.frame = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto h = f.admit(1 * MiB);
    ASSERT_TRUE(h);
    const Reservation rs = parts(0, 1 * MiB, 0);
    Admission w = f.d().admit(fb, rs);
    ASSERT_FALSE(w.frame || w.refused.never()) << w.what;
    std::atomic<int> calls{0};
    fb.whenRoom(w.refused.ticket(), [&] { ++calls; });
    h->release();
    for (int i = 0; i < 3 && !calls.load(); ++i) f.d().reclaim();
    EXPECT_EQ(calls.load(), 1) << "the registration was never answered: the idle scratch chunk stays";
    for (int i = 0; i < 3 && calls.load() && !w.frame; ++i) {
        w = f.d().admit(fb, rs);  // its retry: its batch, then its frame
        if (!w.frame) f.d().reclaim();
    }
    EXPECT_TRUE(w.frame) << w.what;
    if (w.frame) w.frame->release();
}

// The loop's consumer shape (#419's engine, Engine::execSched's Admit): every Wait registers whenRoom at once, and every
// call (a spurious one included) re-asks with a fresh request, whose Wait registers again. On a device with the
// reclaim thread (the daemon's), such a unit makes its own progress: its refusal's batch starts before admit returns,
// and the completed free calls it.
namespace {
struct LoopUnit {
    struct Calls {
        std::mutex m;
        std::condition_variable cv;
        int calls = 0, seen = 0;
    };
    Device& d;
    Budget& b;
    Reservation r;
    std::shared_ptr<Calls> c = std::make_shared<Calls>();
    int asks = 0;
    Admission ask() {
        ++asks;
        Admission a = d.admit(b, r);
        if (!a.frame && !a.refused.never())
            b.whenRoom(a.refused.ticket(), [c = c] {
                std::lock_guard<std::mutex> l(c->m);
                ++c->calls;
                c->cv.notify_all();
            });
        return a;
    }
    bool called(int ms = 5000) {  // the next call, consumed
        std::unique_lock<std::mutex> l(c->m);
        if (!c->cv.wait_for(l, std::chrono::milliseconds(ms), [&] { return c->calls > c->seen; })) return false;
        ++c->seen;
        return true;
    }
    // Re-asks on each call until admitted or refused for good, at most `maxCalls` calls.
    Admission run(Admission a, int maxCalls, std::string* why) {
        for (int n = 0; !a.frame && !a.refused.never(); ++n) {
            if (n == maxCalls) {
                *why = "more than " + std::to_string(maxCalls) + " calls";
                return a;
            }
            if (!called()) {
                *why = "a Wait never called within 5 s, after " + std::to_string(n) + " calls";
                return a;
            }
            a = ask();
        }
        return a;
    }
};
}  // namespace

// Bounds, per batch the request needs (here one each): a unit refused at the pool's bound is called once, when its
// batch's frees complete; one refused on its budget first is called once more, by the release that gives it credit
// (its retry then schedules the batch).
TEST(FramePool, TheLoopsShapeIsAdmittedWithinItsCallBound) {
    constexpr int kBatches = 1;
    {  // at the budget first (F3's world), then at the pool's bound with a mismatched idle chunk below the floor
        DeviceOptions o;
        o.budgets.frame = 1 * MiB;
        Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
        auto h = f.admit(1 * MiB);
        ASSERT_TRUE(h);
        LoopUnit u{f.d(), f.d().frameBudget(), parts(0, 1 * MiB, 0)};
        Admission a = u.ask();
        ASSERT_FALSE(a.frame || a.refused.never()) << a.what;
        h->release();
        std::string why;
        a = u.run(std::move(a), 1 + kBatches, &why);
        EXPECT_TRUE(a.frame) << why << " (" << a.what << ")";
        EXPECT_LE(u.c->seen, 1 + kBatches) << "calls";
        std::printf("[loop-shape] budget, then bound: admitted after %d calls (bound %d)\n", u.c->seen, 1 + kBatches);
        if (a.frame) a.frame->release();
    }
    {  // at the bound from the start: its batch starts before admit returns
        DeviceOptions o;
        o.budgets.frame = 1 * MiB;
        Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
        {
            auto x = f.admit(512 * KiB), y = f.admit(512 * KiB);
            ASSERT_TRUE(x && y);
            x->release(), y->release();
        }
        LoopUnit v{f.d(), f.d().frameBudget(), parts(0, 0, 1 * MiB)};
        Admission a = v.ask();
        ASSERT_FALSE(a.frame || a.refused.never()) << a.what;
        EXPECT_GT(detail::poolView(f.d(), f.d().frameBudget()).retiring + f.t->framePool().freed, 0u)
            << "the refusal's batch did not start before admit returned";
        std::string why;
        a = v.run(std::move(a), kBatches, &why);
        EXPECT_TRUE(a.frame) << why << " (" << a.what << ")";
        EXPECT_LE(v.c->seen, kBatches) << "calls";
        std::printf("[loop-shape] bound: admitted after %d calls (bound %d)\n", v.c->seen, kBatches);
        if (a.frame) a.frame->release();
    }
}

TEST(FramePool, TheLoopsShapeOnAPoolThatCannotFitItReachesANamedRefusal) {
    DeviceOptions o;
    o.budgets.frame = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    auto h = f.admit(1 * MiB);
    ASSERT_TRUE(h);
    LoopUnit u{f.d(), f.d().frameBudget(), parts(0, 1 * MiB, 0)};
    Admission a = u.ask();
    ASSERT_FALSE(a.frame || a.refused.never()) << a.what;
    f.d().frameBudget().setLimit(512 * KiB);  // the request can never fit now
    std::string why;
    a = u.run(std::move(a), 1, &why);
    EXPECT_TRUE(a.refused.never()) << why << " (" << a.what << ")";
    EXPECT_NE(a.what.find("can ever hold"), std::string::npos) << a.what;
    h->release();
}

// ---- The low read of 99463b565..ad509df88 (2026-12-16 ~18:2xZ): its regression as a named case --------------------

// L1: two two-part requests that both start growing must not livelock. A 2 MiB pool; A asks 1 MiB scratch + 1 MiB
// stream, B 1 MiB readback + 1 MiB textures, each in the loop's shape (it registers on a Wait; a call is a fresh
// re-ask). At ad509df88 each round went: A makes its scratch chunk and is held after it; B makes its readback chunk and
// is held before taking it; A's retry is stopped at the bound and returns its scratch idle; B's retry is stopped too,
// returns its readback idle, and its batch retires A's scratch; A, called while that free is pending, re-asks before
// the reclaim and its batch retires B's readback; the reclaim frees both and both are called, for ever. Under the
// whole-request reservation A holds all its room across its makes and B waits holding nothing (it makes nothing). Within
// three rounds one of them must be admitted.
TEST(FramePool, L1TwoTwoPartRequestsThatBothStartGrowingDoNotLivelock) {
    using P = detail::Core::ParkPoint;
    DeviceOptions o;
    o.budgets.frame = 2 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& fb = f.d().frameBudget();
    auto& core = detail::coreOf(f.d());
    const Reservation ra = parts(1 * MiB, 1 * MiB, 0);
    Reservation rb;
    rb.readback = 1 * MiB, rb.textures = 1 * MiB;
    std::shared_ptr<std::atomic<int>> tick[2];  // each owner's latest registration's calls
    std::shared_ptr<Frame> frames[2];
    auto settle = [&](Admission& a, int who) {  // the loop's shape: register on a Wait
        if (a.frame) frames[who] = a.frame;
        else if (!a.refused.never()) {
            tick[who] = std::make_shared<std::atomic<int>>(0);
            fb.whenRoom(a.refused.ticket(), [t = tick[who]] { ++*t; });
        }
    };
    auto called = [&](int who) { return tick[who] && tick[who]->load() > 0; };
    int rounds = 0;
    std::string trail;
    for (; rounds < 3 && !frames[0] && !frames[1]; ++rounds) {
        Admission ga, gb;
        std::atomic<bool> aDone{false}, bDone{false};
        core.armPark(P::Claimed);
        std::thread ta([&] { ga = f.d().admit(fb, ra); aDone = true; });
        const bool aParked = core.waitParked(P::Claimed, 2000);
        core.armPark(P::Made);
        std::thread tb([&] { gb = f.d().admit(fb, rb); bDone = true; });
        bool bParked = false;
        for (int i = 0; i < 200 && !bDone && !bParked; ++i) bParked = core.waitParked(P::Made, 10);
        core.releasePark(P::Claimed);
        for (int i = 0; i < 300 && !aDone; ++i) {  // A's retry; A held at Made only where B was not
            if (!bParked && core.waitParked(P::Made, 0)) core.releasePark(P::Made);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ta.join();
        settle(ga, 0);
        core.releasePark(P::Made);
        tb.join();
        settle(gb, 1);
        trail += " round " + std::to_string(rounds + 1) + (aParked ? " A-made" : "") + (bParked ? " B-made" : "") +
                 (frames[0] ? " A-admitted" : "") + (frames[1] ? " B-admitted" : "");
        if (frames[0] || frames[1]) break;
        if (called(0)) {  // A, called while B's batch's free is pending, re-asks before the reclaim
            Admission r = f.d().admit(fb, ra);
            settle(r, 0);
            trail += " A-reasked";
        }
        f.d().reclaim();
        if (frames[0] || frames[1] || !called(0) || !called(1)) {
            trail += std::string(" after the reclaim: A ") + (called(0) ? "called" : "waiting") + ", B " +
                     (called(1) ? "called" : "waiting");
            break;
        }
    }
    EXPECT_TRUE(frames[0] || frames[1]) << "neither admitted after " << rounds << " rounds:" << trail;
    std::printf("[L1]%s\n", trail.c_str());
    for (auto& fr : frames)
        if (fr) fr->release();
}

TEST(FramePool, AChunkIsRoundedToItsSizeClassAndTheBudgetChargesIt) {
    using detail::framepool::chunkSize;
    EXPECT_EQ(chunkSize(0), 0u);
    EXPECT_EQ(chunkSize(1), 256u);
    EXPECT_EQ(chunkSize(256), 256u);
    EXPECT_EQ(chunkSize(257), 512u);
    EXPECT_EQ(chunkSize(40 * KiB), 64 * KiB);
    EXPECT_EQ(chunkSize(512 * KiB + 1), 1 * MiB);
    EXPECT_EQ(chunkSize(1 * MiB), 1 * MiB);
    std::set<uint64_t> small;
    for (uint64_t b = 1; b <= 1 * MiB; b += 251) small.insert(chunkSize(b));
    EXPECT_EQ(small.size(), 13u) << "powers of two from 256 bytes to 1 MiB";
    EXPECT_EQ(chunkSize(1 * MiB + 1), 1 * MiB + 128 * KiB);
    EXPECT_EQ(chunkSize(3 * MiB), 3 * MiB);
    EXPECT_EQ(chunkSize(3 * MiB + 1), 3 * MiB + 256 * KiB);
    for (uint64_t b = 1 * MiB + 1; b < 64 * MiB; b = b * 9 / 7 + 4097) {
        EXPECT_GE(chunkSize(b), b);
        EXPECT_LE(chunkSize(b), b + b / 8 + detail::kAlign) << b;
    }
    DeviceOptions o;
    o.budgets.frame = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto a = f.admit(1 * MiB + 1);
    ASSERT_TRUE(a);
    EXPECT_EQ(a->reserved(), 1 * MiB + 128 * KiB);
    EXPECT_EQ(f.d().frameBudget().used(), 1 * MiB + 128 * KiB);
    a->release();
    // A frame whose estimate differs a little takes the same chunk.
    auto b = f.admit(1 * MiB + 100 * KiB);
    ASSERT_TRUE(b);
    EXPECT_EQ(f.t->framePool().made, 1u);
    EXPECT_EQ(f.t->framePool().reused, 1u);
}

// The layer's figures of what it charges (gpu.h, Device::frameCharge, growCharge, stagingCharge): the frame pool's size
// classes part by part, the 256-byte alignment for a growth and a staged copy; each saturates at UINT64_MAX, which no
// budget ever fits, so a reservation or growth whose figure would wrap is refused as never fitting, not charged the
// wrapped figure.
TEST(FramePool, TheChargeFiguresAreThePoolsRoundingAndSaturate) {
    constexpr uint64_t kMax = UINT64_MAX;
    Fixture f;
    const Device& d = f.d();
    Reservation r;
    r.scratch = 1, r.stream = 1 * MiB + 1, r.textures = 3 * MiB + 1;
    EXPECT_EQ(d.frameCharge(r), 256 + (1 * MiB + 128 * KiB) + (3 * MiB + 256 * KiB));
    EXPECT_EQ(d.frameCharge(Reservation{}), 0u);
    EXPECT_EQ(d.growCharge(0), 0u);
    EXPECT_EQ(d.growCharge(1), 256u);
    EXPECT_EQ(d.growCharge(3 * MiB + 1), 3 * MiB + 256);  // a growth is charged its bytes, not a chunk's size class
    EXPECT_EQ(d.stagingCharge(1000), 1024u);
    EXPECT_EQ(d.stagingCharge(64 * KiB + 1), 64 * KiB + 256);  // the staging pool's 128 KiB class is no budget's
    // Saturation: a part whose alignment or size class would wrap, and parts whose sum would.
    EXPECT_EQ(detail::framepool::chunkSize(kMax - 100), kMax);
    EXPECT_EQ(detail::framepool::chunkSize(kMax - (uint64_t(1) << 59)), kMax);
    Reservation huge;
    huge.scratch = kMax - 100;
    EXPECT_EQ(d.frameCharge(huge), kMax);
    Reservation wraps;
    wraps.scratch = wraps.stream = wraps.readback = wraps.textures = uint64_t(1) << 62;  // four chunks of 2^62
    EXPECT_EQ(d.frameCharge(wraps), kMax);
    EXPECT_EQ(d.growCharge(kMax - 10), kMax);
    EXPECT_EQ(d.stagingCharge(kMax), kMax);
}

TEST(FramePool, AReservationWhoseChargeWouldWrapIsRefusedAsNeverFitting) {
    Fixture f;
    Reservation huge;
    huge.scratch = UINT64_MAX - 100;  // aligned, wrapped to 0: a frame that holds nothing
    Reservation wraps;
    wraps.scratch = wraps.stream = wraps.readback = wraps.textures = uint64_t(1) << 62;  // summed, wrapped to 0
    for (const Reservation& r : {huge, wraps}) {
        const Admission a = f.d().admit(f.d().frameBudget(), r);
        EXPECT_FALSE(a.frame) << "admitted, holding " << (a.frame ? a.frame->reserved() : 0) << " bytes";
        EXPECT_TRUE(a.refused.never()) << a.what;
        EXPECT_EQ(f.d().frameBudget().used(), 0u);
    }
}

TEST(FramePool, AGrowthWhoseChargeWouldWrapIsRefusedAsNeverFitting) {
    Fixture f;
    auto fr = f.admit(8 * KiB);
    ASSERT_TRUE(fr);
    const uint64_t used = f.d().frameBudget().used();
    // Aligned, wrapped to 0; and aligned without wrapping, but wrapping once added to what the frame holds.
    for (const uint64_t bytes : {UINT64_MAX - 10, UINT64_MAX - 4 * KiB}) {
        EXPECT_EQ(fr->grow(kWholeFrame, bytes, {}), Grow::Refused) << bytes;
        EXPECT_EQ(f.d().frameBudget().used(), used) << bytes;
        EXPECT_EQ(fr->reserved(), used) << bytes;
    }
    fr->release();
}

// At a limit of UINT64_MAX (Budget::setLimit accepts it), a saturated figure is still one the budget could never hold:
// refused as never fitting, not charged, its fit check, charge and reservation not wrapped, and never asked of the
// device.
TEST(FramePool, ASaturatedReservationIsRefusedAsNeverFittingAtTheLargestLimit) {
    Fixture f;
    f.d().frameBudget().setLimit(UINT64_MAX);
    Reservation huge;
    huge.scratch = UINT64_MAX - 100;
    ASSERT_EQ(f.d().frameCharge(huge), UINT64_MAX);
    const Admission a = f.d().admit(f.d().frameBudget(), huge);
    EXPECT_FALSE(a.frame);
    EXPECT_TRUE(a.refused.never());
    EXPECT_NE(a.what.find("can ever hold"), std::string::npos) << a.what;
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
}

TEST(FramePool, ASaturatedGrowthIsRefusedAsNeverFittingAtTheLargestLimit) {
    Fixture f;
    auto fr = f.admit(8 * KiB);
    ASSERT_TRUE(fr);
    f.d().frameBudget().setLimit(UINT64_MAX);
    const uint64_t used = f.d().frameBudget().used();
    ASSERT_EQ(f.d().growCharge(UINT64_MAX - 10), UINT64_MAX);
    EXPECT_EQ(fr->grow(kWholeFrame, UINT64_MAX - 10, {}), Grow::Refused);
    EXPECT_EQ(f.d().frameBudget().used(), used);
    EXPECT_EQ(fr->reserved(), used);
    fr->release();
}

// Near the largest limits what a budget has given out and what is asked of it add up past 2^64: no room, though each
// alone is within the limit. A growth waits for the other frame and is then granted at its figure; an admission beside
// it waits too.
TEST(FramePool, ABudgetNearTheLargestLimitDoesNotGrantWhatWouldWrap) {
    for (uint64_t limit : {UINT64_MAX - 1, UINT64_MAX}) {
        SCOPED_TRACE(limit == UINT64_MAX ? "the largest limit" : "one below it");
        Fixture f;
        auto fr = f.admit(8 * KiB), other = f.admit(8 * KiB);
        ASSERT_TRUE(fr && other);
        Budget& b = f.d().frameBudget();
        b.setLimit(limit);
        const uint64_t ask = 0 - 12 * KiB;  // 2^64 - 12 KiB: with one frame's 8 KiB it fits, with both it wraps
        ASSERT_EQ(f.d().growCharge(ask), ask);
        std::vector<bool> answers;
        EXPECT_EQ(fr->grow(kWholeFrame, ask, [&](bool ok, const std::string&) { answers.push_back(ok); }),
                  Grow::Waiting);
        EXPECT_EQ(b.used(), 16 * KiB) << "charged past the limit, and wrapped";
        other->release();
        EXPECT_EQ(answers, std::vector<bool>{true});
        EXPECT_EQ(b.used(), 8 * KiB + ask);
        Reservation r;
        r.scratch = 8 * KiB;  // 4 KiB are left
        const Admission a = f.d().admit(b, r);
        EXPECT_FALSE(a.frame) << "admitted past the limit";
        EXPECT_EQ(a.refused.state(), Refusal::State::Wait);
        EXPECT_EQ(b.used(), 8 * KiB + ask);
        fr->release();
        EXPECT_EQ(b.used(), 0u);
    }
}

TEST(FramePool, ASteadyLoopMakesAndFreesNothingAfterWarmUp) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::AppleTile, o);
    std::deque<Serial> inFlight;
    uint64_t made = 0, freed = 0;
    for (uint32_t i = 0; i < 400; ++i) {
        // Three in flight, and a fourth admitted; the scratch estimate varies inside one size class.
        inFlight.push_back(frameOf(f, 4 * MiB + (1 + i % 7) * 4 * KiB, 64 * KiB));
        if (inFlight.size() > 3) {
            ASSERT_TRUE(f.t->complete(inFlight.front()));
            inFlight.pop_front();
        }
        if (i == 20) made = f.t->framePool().made, freed = f.t->framePool().freed;
    }
    EXPECT_EQ(f.t->framePool().made, made) << "the loop made chunks after its warm-up";
    EXPECT_EQ(f.t->framePool().freed, freed) << "the loop freed chunks after its warm-up";
    EXPECT_LE(made, 8u) << "four frames' worth, of two kinds";
    f.t->completeAll();
}

namespace {
uint64_t backendAllocs() {
    uint64_t n = 0;
    for (uint64_t k : detail::instruments().backendAllocs) n += k;
    return n;
}
uint64_t backendFrees() {
    uint64_t n = 0;
    for (uint64_t k : detail::instruments().backendFrees) n += k;
    return n;
}
template <class P>
bool within10s(P pred) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!pred() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return pred();
}

// A size that wanders: each step moves it by up to a quarter of its range, over [lo, hi] in proportion, so successive
// frames of one part differ and no two parts move together.
struct Wander {
    uint32_t x;
    double lo, hi, at = 0.5;
    uint64_t next() {
        x = x * 1664525u + 1013904223u;
        at = std::clamp(at + (double(x >> 8) / double(1u << 24) - 0.5) * 0.5, 0.0, 1.0);
        return uint64_t(lo * std::pow(hi / lo, at));
    }
};
struct PoolRow {
    uint64_t warmMade = 0, afterMade = 0, bytes = 0;
};
// `frames` frames of `frame(i)` (each submits and answers its serial), four out at once: the backend's allocations up
// to `warm` and after it, and what the pool holds at the end.
template <class F>
PoolRow pipelined(Fixture& f, uint32_t frames, uint32_t warm, F&& frame) {
    PoolRow row;
    std::deque<Serial> inFlight;
    detail::resetInstruments();
    for (uint32_t i = 0; i < frames; ++i) {
        if (i == warm) row.warmMade = backendAllocs();
        inFlight.push_back(frame(i));
        if (inFlight.size() == 4) {
            EXPECT_TRUE(f.t->complete(inFlight.front()));
            inFlight.pop_front();
        }
    }
    row.afterMade = backendAllocs() - row.warmMade;
    f.t->completeAll();
    row.bytes = f.t->framePool().bytes;
    return row;
}
}  // namespace

// A 2D frame's parts follow its content: small, and a new size almost every frame. The pool's sizes are few, so after
// its warm-up such a loop makes no memory, and what the pool holds is set by those sizes and the frames in flight, not
// by how long the loop runs: at most four frames' chunks of every size a part takes (64 KiB to 1 MiB, of four kinds).
TEST(FramePool, ALoopWhoseSmallPartsChangeSizeEveryFrameSettlesAndStaysBounded) {
    DeviceOptions o;
    o.budgets.frame = 1024 * MiB;  // far off: the pool's own sizes bound it, not its limit
    Fixture f(DeviceClass::VulkanCore, o);
    Wander part[4] = {{1, 40.0 * KiB, 640.0 * KiB}, {2, 40.0 * KiB, 640.0 * KiB},
                      {3, 40.0 * KiB, 640.0 * KiB}, {4, 40.0 * KiB, 640.0 * KiB}};
    std::set<uint64_t> sizes;
    const PoolRow row = pipelined(f, 800, 400, [&](uint32_t) {
        Reservation r;
        r.scratch = part[0].next(), r.stream = part[1].next(), r.readback = part[2].next(), r.textures = part[3].next();
        sizes.insert(r.scratch / detail::kAlign);
        Admission a = f.d().admit(f.d().frameBudget(), r);
        EXPECT_TRUE(a.frame) << a.what;
        Builder b;
        b.compute({{b.scratch(r.scratch), W, kStageCompute}, {b.readback(r.readback), W, kStageCompute}});
        const Serial s = f.submitAll(f.record(a.frame, b.build()));
        a.frame->release();
        return s;
    });
    std::printf("[frame-pool] small parts of %zu sizes: %llu allocations in the first 400 frames, %llu in the next "
                "400; %.1f MiB held\n",
                sizes.size(), (unsigned long long)row.warmMade, (unsigned long long)row.afterMade,
                double(row.bytes) / double(MiB));
    ASSERT_GT(sizes.size(), 300u) << "the parts hardly changed size: the case says nothing";
    EXPECT_EQ(row.afterMade, 0u) << "a warm loop made memory";
    EXPECT_LE(row.bytes, 4 * 4 * (64 + 128 + 256 + 512 + 1024) * KiB);
}

TEST(FramePool, NeverHoldsMoreThanItsBudgetWhateverTheFramesSizes) {
    DeviceOptions o;
    o.budgets.frame = 12 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    uint32_t x = 12345;
    auto next = [&] { return x = x * 1664525u + 1013904223u; };
    std::deque<Serial> inFlight;
    uint64_t admitted = 0;
    for (uint32_t i = 0; i < 600; ++i) {
        // Sizes over three doublings, so most frames find no idle chunk of their size.
        const uint64_t scratch = 1 * MiB + (next() >> 8) % (7 * MiB);
        Reservation r;
        r.scratch = scratch;
        Admission a = f.d().admit(f.d().frameBudget(), r);
        if (!a.frame && inFlight.empty()) {
            // At the bound with only idle chunks of other sizes: the owner of a device with no reclaim thread calls the
            // reclaim step, which frees them (pressure), and the frame is admitted.
            ASSERT_FALSE(a.refused.never()) << a.what;
            ASSERT_TRUE(f.d().reclaim());
            a = f.d().admit(f.d().frameBudget(), r);
            ASSERT_TRUE(a.frame) << "nothing in flight, nothing idle, and a frame that fits the budget waits: " << a.what;
        }
        if (!a.frame) {
            ASSERT_FALSE(a.refused.never()) << a.what;
            ASSERT_TRUE(f.t->complete(inFlight.front()));
            inFlight.pop_front();
        } else {
            ++admitted;
            Builder b;
            b.compute({{b.scratch(scratch), W, kStageCompute}});
            auto rec = f.record(a.frame, b.build());
            inFlight.push_back(f.submitAll(rec));
            a.frame->release();
        }
        const auto p = f.t->framePool();
        ASSERT_LE(p.bytes, p.limit) << "step " << i;
        ASSERT_EQ(f.t->liveBytes(), p.bytes) << "the pool's account of what it holds, step " << i;
        if (inFlight.size() > 4 || (next() & 3) == 0) {
            if (!inFlight.empty()) {
                ASSERT_TRUE(f.t->complete(inFlight.front()));
                inFlight.pop_front();
            }
        }
    }
    EXPECT_GT(admitted, 300u);
    EXPECT_GT(f.t->framePool().freed, 0u) << "the bound never had to free a chunk: the case says nothing";
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().pressureFrees, f.t->framePool().freed) << "every free relieved pressure";
    f.t->completeAll();
}

// Idle chunks are freed only by the reclaim step: never by a count of submissions, and once nothing has been in flight
// for the device's idle time (none here) down to the 16 MiB floor, the most recently used staying.
TEST(FramePool, AnIdleChunkIsFreedOnlyAtAnIdlePointDownToTheFloor) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimIdleMs = 0;
    Fixture f(DeviceClass::VulkanCore, o);
    // Eight frames of 4 MiB at once, then none: 32 MiB idle.
    for (int i = 0; i < 8; ++i) frameOf(f, 4 * MiB);
    f.t->completeAll();
    EXPECT_EQ(f.t->framePool().idleBytes, 32 * MiB);
    // However many submissions complete after, nothing is freed (the burst's surplus is not released into the frames
    // that follow it).
    for (uint32_t k = 0; k < 200; ++k) {
        frameOf(f, 1 * KiB);
        f.t->completeAll();
    }
    EXPECT_EQ(f.t->framePool().freed, 0u);
    // With a frame in flight, the reclaim step trims nothing.
    auto held = f.admit(4 * KiB);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.t->framePool().freed, 0u);
    held->release();
    held.reset();
    // At an idle point: down to the floor, the most recently used kept.
    ASSERT_TRUE(f.d().reclaim());
    // Newest first while the floor holds them: the held frame's 4 KiB chunk, the small frames' 1 KiB one and three of
    // the 4 MiB ones; the other five go.
    const auto p = f.t->framePool();
    EXPECT_EQ(p.freed, 5u);
    EXPECT_EQ(p.idleBytes, 12 * MiB + 5 * KiB);
    EXPECT_EQ(f.t->liveBytes(), p.bytes);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().pressureFrees, 0u);
}

namespace {
// One job of nine units, all out at once, each with a scratch slot and a texture of its own extent. Every unit asks for
// a little more texture memory than the one before and all round to one chunk size, so any unit's chunk serves any
// other's request, and only its own holds its image. Returns whether every unit was admitted and recorded.
bool nineUnitJob(Fixture& f) {
    std::vector<std::shared_ptr<Frame>> frames;
    for (uint32_t i = 0; i < 9; ++i) {
        Builder b;
        const uint32_t s = b.scratch(4 * MiB);
        const uint32_t t = b.texture(kTexStorage | kTexSampled, Format::RGBA8Unorm, 1024, 513 + 4 * i);
        b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
        const PassGraph g = b.build();
        Admission a = f.d().admit(f.d().frameBudget(), f.d().need(g));
        EXPECT_TRUE(a.frame) << "unit " << i << ": " << a.what;
        if (!a.frame) return false;
        auto r = f.record(a.frame, g);
        EXPECT_EQ(r->state(), RecordingState::Recording) << "unit " << i << ": " << r->refusal();
        if (r->state() != RecordingState::Recording) return false;
        EXPECT_NE(f.submitAll(r), 0u);
        frames.push_back(a.frame);
    }
    f.t->completeAll();
    for (auto& fr : frames) fr->release();
    return true;
}
}  // namespace

// A warm daemon between two edits: a job, a pause with nothing in flight, the same job again. The pause gives back
// nothing, so the second job asks the device for no memory and places no texture: each unit is given the chunk its own
// request last held, with its image in it.
TEST(FramePool, TheSameJobAfterAnIdlePauseMakesNoMemoryAndPlacesNoTexture) {
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        SCOPED_TRACE(className(c));
        DeviceOptions o;
        o.budgets.frame = 256 * MiB;
        Fixture f(c, o, /*reclaimThread=*/true);  // the options a daemon opens with
        ASSERT_TRUE(nineUnitJob(f));
        const auto warm = f.t->framePool();
        ASSERT_EQ(warm.idleBytes, warm.bytes);
        ASSERT_EQ(f.t->textures().made, 9u);
        for (int again = 0; again < 2; ++again) {
            detail::resetInstruments();
            std::this_thread::sleep_for(std::chrono::milliseconds(600));  // past the 250 ms the pool once waited
            EXPECT_EQ(backendFrees(), 0u) << "the pause gave memory back";
            EXPECT_EQ(f.t->framePool().idleBytes, warm.idleBytes);
            ASSERT_TRUE(nineUnitJob(f));
            EXPECT_EQ(backendAllocs(), 0u) << "the repeated job made memory";
            EXPECT_EQ(backendFrees(), 0u) << "the repeated job freed memory";
            EXPECT_EQ(f.t->textures().made, 9u) << "the repeated job placed textures its chunks already held";
        }
    }
}

// The same trim, unasked, by the device's own thread once the idle time has passed: the pools and the kept ranges to
// their floors, and not before. Not set, the time is the device class's.
TEST(FramePool, TheReclaimThreadTrimsAfterTheIdleTimeAndNotBefore) {
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        Fixture f(c);
        ASSERT_TRUE(f.d().options().reclaimIdleMs);
        EXPECT_EQ(*f.d().options().reclaimIdleMs, defaultReclaimIdleMs(c)) << className(c);
    }
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimIdleMs = 1500;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    for (int i = 0; i < 8; ++i) frameOf(f, 4 * MiB);
    const auto t0 = std::chrono::steady_clock::now();
    f.t->completeAll();
    EXPECT_TRUE(within10s([&] { return f.t->framePool().freed != 0; })) << "nothing was trimmed once the time passed";
    EXPECT_GE(std::chrono::steady_clock::now() - t0, std::chrono::milliseconds(1500)) << "trimmed before its time";
    EXPECT_TRUE(within10s([&] { return f.t->framePool().idleBytes == 16 * MiB; }));
    EXPECT_EQ(f.t->framePool().freed, 4u);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().pressureFrees, 0u);
}

// How often the log said that idle memory went for the system's sake, at `level`.
size_t saidAt(const std::string& log, const char* level) {
    const std::string line = std::string("the system's memory is at its ") + level + " level: ";
    size_t n = 0;
    for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + 1)) ++n;
    return n;
}

// What the system says of its memory changes how long idle memory waits, not what a running loop reuses: at the warning
// the time is at most a minute (longer than any pause here), at the critical level everything idle goes as it
// arrives, floor or not and a frame open or not, and what goes idle after it goes a quarter of a second later, not
// before; back at normal, idle memory waits its time again.
TEST(FramePool, IdleMemoryGoesWhenTheSystemIsShortOfMemory) {
    for (bool thread : {false, true}) {
        SCOPED_TRACE(thread ? "reclaim thread" : "the owner's calls alone");
        DeviceOptions o;
        o.budgets.frame = 64 * MiB;
        Fixture f(DeviceClass::AppleTile, o, thread);
        const auto idle = [&] { return f.t->framePool().idleBytes; };
        const auto step = [&] {
            if (!thread) EXPECT_TRUE(f.d().reclaim());
        };
        for (int i = 0; i < 6; ++i) frameOf(f, 4 * MiB);
        f.t->completeAll();
        f.t->systemMemory(detail::SystemMemory::Warning);
        step();
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        step();
        EXPECT_EQ(idle(), 24 * MiB) << "a warning alone cost a short pause its memory";
        auto open = f.admit(4 * MiB);
        ASSERT_EQ(idle(), 20 * MiB);
        ::testing::internal::CaptureStderr();
        const uint64_t runs = detail::coreOf(f.d()).reclaimStats().runs;
        f.t->systemMemory(detail::SystemMemory::Critical);
        step();
        EXPECT_TRUE(within10s([&] { return idle() == 0 && detail::coreOf(f.d()).reclaimStats().runs > runs; }))
            << "idle memory kept while the system has none";
        // Still critical: a running loop reuses its chunk; the pause after it does not keep one.
        frameOf(f, 4 * MiB);
        f.t->completeAll();
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        step();
        EXPECT_EQ(idle(), 4 * MiB) << "trimmed with a frame in flight";
        const auto t0 = std::chrono::steady_clock::now();
        open->release();
        open.reset();
        step();
        const uint64_t early = idle();
        const bool before = std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(250);
        const std::string arrival = ::testing::internal::GetCapturedStderr();  // the thread wrote its line long since
        if (before) {
            EXPECT_EQ(early, 8 * MiB) << "a pause under a quarter of a second cost its memory";
            EXPECT_EQ(saidAt(arrival, "critical"), 1u) << "in the log: " << arrival;
        }
        EXPECT_NE(arrival.find("critical level: giving back 20.0 MiB"), std::string::npos) << "in the log: " << arrival;
        ::testing::internal::CaptureStderr();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        step();
        EXPECT_TRUE(within10s([&] { return idle() == 0; })) << "under the floor, and kept at the critical level";
        std::this_thread::sleep_for(std::chrono::milliseconds(100));  // the reclaim thread writes its line after it
        const std::string later = ::testing::internal::GetCapturedStderr();
        if (before) EXPECT_EQ(saidAt(later, "critical"), 1u) << "in the log: " << later;
        f.t->systemMemory(detail::SystemMemory::Normal);
        for (int i = 0; i < 6; ++i) frameOf(f, 4 * MiB);
        f.t->completeAll();
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        step();
        EXPECT_EQ(idle(), 24 * MiB) << "back at normal, and not kept";
    }
}

// The critical level asks for memory while it lasts. One that has gone before any step ran asks for nothing: the next
// step takes nothing for it and says nothing. A refusal of the device's in the same time still has its step.
TEST(FramePool, ACriticalLevelThatHasGoneTakesNothing) {
    for (detail::SystemMemory after : {detail::SystemMemory::Normal, detail::SystemMemory::Warning}) {
        SCOPED_TRACE(after == detail::SystemMemory::Normal ? "back to normal" : "back to the warning");
        DeviceOptions o;
        o.budgets.frame = 64 * MiB;
        Fixture f(DeviceClass::AppleTile, o);
        f.t->systemMemory(detail::SystemMemory::Critical);
        f.t->systemMemory(after);
        frameOf(f, 4 * MiB);
        f.t->completeAll();
        ::testing::internal::CaptureStderr();
        EXPECT_TRUE(f.d().reclaim());
        EXPECT_EQ(f.t->framePool().idleBytes, 4 * MiB) << "swept for a level that has gone";
        // A device refusal, noted between the two reports, is not the level's to take back.
        f.t->systemMemory(detail::SystemMemory::Critical);
        f.t->capMemory(f.t->liveBytes());
        Reservation r;
        r.scratch = 32 * MiB;
        EXPECT_FALSE(f.d().admit(f.d().frameBudget(), r).frame);
        f.t->systemMemory(after);
        EXPECT_TRUE(f.d().reclaim());
        EXPECT_EQ(f.t->framePool().idleBytes, 0u) << "the device's refusal went with the level";
        const std::string said = ::testing::internal::GetCapturedStderr();
        EXPECT_EQ(saidAt(said, "critical") + saidAt(said, "warning"), 0u) << "in the log: " << said;
        f.t->capMemory(~0ull);
    }
}

// At the critical level a trim leaves no floor, so what it takes goes for the system's sake though the idle time itself
// has passed: said, once.
TEST(FramePool, ATrimWithoutAFloorIsSaidPastTheIdleTimeToo) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimIdleMs = 100;
    Fixture f(DeviceClass::AppleTile, o);
    ::testing::internal::CaptureStderr();
    f.t->systemMemory(detail::SystemMemory::Critical);
    EXPECT_TRUE(f.d().reclaim());  // its arrival, with nothing idle
    frameOf(f, 4 * MiB);
    f.t->completeAll();
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.t->framePool().idleBytes, 0u);
    EXPECT_TRUE(f.d().reclaim());
    const std::string said = ::testing::internal::GetCapturedStderr();
    EXPECT_EQ(saidAt(said, "critical"), 1u) << "in the log: " << said;
    EXPECT_NE(said.find("critical level: giving back 4.0 MiB"), std::string::npos) << "in the log: " << said;
}

// What a device says on stderr, kept out of the test's output for as long as this lives.
struct Unsaid {
    Unsaid() { ::testing::internal::CaptureStderr(); }
    ~Unsaid() { (void)::testing::internal::GetCapturedStderr(); }
};

// While the system warns, what nothing took for that time goes, whatever the pool keeps else: at a pause all of it, in one
// step that the log says once, and before its time nothing.
TEST(FramePool, WhatNothingTookGoesWhileTheSystemWarns) {
    EXPECT_EQ(DeviceOptions{}.reclaimShortMs, 3'000u);
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimShortMs = 1500;
    Fixture f(DeviceClass::AppleTile, o, /*reclaimThread=*/true);
    ::testing::internal::CaptureStderr();
    for (int i = 0; i < 6; ++i) frameOf(f, 4 * MiB);
    const auto t0 = std::chrono::steady_clock::now();
    f.t->completeAll();
    f.t->systemMemory(detail::SystemMemory::Warning);
    EXPECT_TRUE(within10s([&] { return f.t->framePool().freed != 0; })) << "the time passed and nothing went";
    EXPECT_GE(std::chrono::steady_clock::now() - t0, std::chrono::milliseconds(1500)) << "gone before its time";
    EXPECT_TRUE(within10s([&] { return f.t->framePool().idleBytes == 0; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // its line comes after the step
    const std::string said = ::testing::internal::GetCapturedStderr();
    EXPECT_NE(said.find("warning level: giving back 24.0 MiB"), std::string::npos) << "in the log: " << said;
    EXPECT_EQ(saidAt(said, "warning"), 1u) << "in the log: " << said;
}

// The warning arrives beside a loop at work, and lasts: the chunk that each frame hands on to the next stays, and nothing is
// made anew; what the loop has no more use for goes, though a frame is always in flight.
TEST(FramePool, AWarningLeavesALoopAtWorkWhatItsFramesHandOn) {
    for (bool thread : {false, true}) {
        SCOPED_TRACE(thread ? "reclaim thread" : "the owner's calls alone");
        DeviceOptions o;
        o.budgets.frame = 64 * MiB;
        o.budgets.resident = 64 * MiB;
        o.reclaimShortMs = 500;
        Fixture f(DeviceClass::AppleTile, o, thread);
        const Unsaid unsaid;
        frameOf(f, 32 * MiB);  // a heavy frame of before
        f.t->completeAll();
        f.d().allocate(f.d().residentBudget(), 8 * MiB, "a range of before");  // let go at once, and kept
        auto open = f.admit(4 * MiB);
        for (int i = 0; i < 2; ++i) frameOf(f, 4 * MiB);
        const uint64_t made = f.t->framePool().made;
        f.t->systemMemory(detail::SystemMemory::Warning);
        for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2); std::chrono::steady_clock::now() < until;) {
            f.t->completeAll();  // the frame before gives its chunk, which this one takes
            frameOf(f, 4 * MiB);
            if (!thread) EXPECT_TRUE(f.d().reclaim());
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        EXPECT_EQ(f.t->framePool().made, made) << "a chunk that a frame handed on was freed and made again";
        EXPECT_GE(f.t->framePool().freed, 1u) << "a chunk no frame took stayed";
        EXPECT_LE(f.t->framePool().bytes, 12 * MiB);
        EXPECT_EQ(f.d().outstanding().spareBytes, 0u) << "a range nothing took stayed";
        open->release();
        f.t->completeAll();
    }
}

// Whoever holds memory only to have it again is told while the system says that it is short: as the level arrives, and once
// in each pause; not at the normal level, and not on a card of its own whose budget leaves little. What the owner lets go of
// on a thread of its own, after the call, goes too, with no other request.
TEST(FramePool, OwnersAreToldThatTheSystemIsShortOfMemory) {
    using namespace std::chrono_literals;
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.budgets.resident = 64 * MiB;
    o.reclaimShortMs = 300;
    Fixture f(DeviceClass::AppleTile, o, /*reclaimThread=*/true);
    const Unsaid unsaid;
    std::atomic<int> told{0};
    auto range = f.d().allocate(f.d().residentBudget(), 8 * MiB, "kept for later");
    f.d().onMemoryShort([&] { ++told; });
    frameOf(f, 4 * MiB);
    f.t->completeAll();
    std::this_thread::sleep_for(600ms);
    EXPECT_EQ(told, 0) << "at the normal level";
    f.t->systemMemory(detail::SystemMemory::Warning);
    EXPECT_TRUE(within10s([&] { return told == 2; })) << told << " calls: the level's arrival, and the pause";
    std::this_thread::sleep_for(700ms);
    EXPECT_EQ(told, 2) << "told again in one pause";
    range.reset();  // the owner's thread, later than the call
    EXPECT_TRUE(within10s([&] { return f.d().outstanding().spareBytes == 0 && f.t->liveBytes() == 0; })) << "what an owner let go of stayed";
    frameOf(f, 4 * MiB);
    f.t->completeAll();
    EXPECT_TRUE(within10s([&] { return told == 3; })) << "the next pause";
    f.t->systemMemory(detail::SystemMemory::Critical);
    EXPECT_TRUE(within10s([&] { return told == 4; })) << "a worse level";
    f.t->systemMemory(detail::SystemMemory::Normal);
    f.d().onMemoryShort(nullptr);
    f.t->systemMemory(detail::SystemMemory::Warning);
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(told, 4) << "called after it was taken away";
    f.d().onMemoryShort([&] { ++told; });  // the level came before its owner
    EXPECT_TRUE(within10s([&] { return told >= 5; }));
    f.d().onMemoryShort(nullptr);
}

TEST(FramePool, ABudgetThatLeavesLittleTellsNoOwner) {
    using namespace std::chrono_literals;
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimShortMs = 100;
    o.reclaimWarnedIdleMs = 100;
    o.lowHeadroomBytes = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    const Unsaid unsaid;
    std::atomic<int> told{0};
    f.d().onMemoryShort([&] { ++told; });
    for (int i = 0; i < 6; ++i) frameOf(f, 4 * MiB);
    f.t->memoryBudget(f.t->budgetedBytes() + 1 * MiB);
    f.t->completeAll();
    EXPECT_TRUE(within10s([&] { return f.t->framePool().idleBytes == 16 * MiB; }));
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(told, 0);
    f.d().onMemoryShort(nullptr);
}

// Taking the function away waits for a call of it that is running, so that its owner can go right after.
TEST(FramePool, AnOwnerThatGoesIsNotCalledAnyMore) {
    using namespace std::chrono_literals;
    DeviceOptions o;
    o.reclaimShortMs = 50;
    Fixture f(DeviceClass::AppleTile, o, /*reclaimThread=*/true);
    std::atomic<bool> in{false}, out{false};
    f.d().onMemoryShort([&] {
        in = true;
        std::this_thread::sleep_for(200ms);
        out = true;
    });
    f.t->systemMemory(detail::SystemMemory::Warning);
    EXPECT_TRUE(within10s([&] { return in.load(); }));
    f.d().onMemoryShort(nullptr);
    EXPECT_TRUE(out) << "the call was still running";
}

// How often the log said that idle memory went because the system's budget left little.
size_t saidOfHeadroom(const std::string& log) {
    const std::string line = "the system leaves this process ";
    size_t n = 0;
    for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + 1)) ++n;
    return n;
}

// A budget that leaves little beyond what the process holds is the system's warning: an idle device's memory goes after
// the shorter time, by a step the reclaim thread takes to read it, down to the floor, and the log says why. With more
// left, idle memory waits its own time; the thread reads the budget again each shorter time, so little left later in
// the pause is met too.
TEST(FramePool, IdleMemoryIsTrimmedSoonerWhileTheSystemsBudgetLeavesLittle) {
    using namespace std::chrono_literals;
    for (bool later : {false, true}) {
        SCOPED_TRACE(later ? "little left after the first reading of the pause" : "little left as the pause begins");
        DeviceOptions o;
        o.budgets.frame = 64 * MiB;
        o.reclaimWarnedIdleMs = 1500;
        o.lowHeadroomBytes = 8 * MiB;
        Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
        const auto runs = [&] { return detail::coreOf(f.d()).reclaimStats().runs; };
        const auto left = [&](uint64_t bytes) { f.t->memoryBudget(f.t->budgetedBytes() + bytes); };
        ::testing::internal::CaptureStderr();
        for (int i = 0; i < 6; ++i) frameOf(f, 4 * MiB);
        left(later ? 8 * MiB : 8 * MiB - 1);
        const auto idleFrom = std::chrono::steady_clock::now();
        f.t->completeAll();
        if (later) {
            std::this_thread::sleep_for(500ms);  // past the steps for what the frames let go
            const uint64_t before = runs();
            EXPECT_TRUE(within10s([&] { return runs() > before; })) << "the idle device never read the budget";
            EXPECT_GE(std::chrono::steady_clock::now() - idleFrom, 1500ms) << "read before its time";
            EXPECT_EQ(f.t->framePool().idleBytes, 24 * MiB) << "enough was left, and idle memory did not keep its own time";
            left(8 * MiB - 1);
        }
        EXPECT_TRUE(within10s([&] { return f.t->framePool().freed != 0; })) << "the warned time passed and nothing went";
        EXPECT_GE(std::chrono::steady_clock::now() - idleFrom, later ? 3000ms : 1500ms) << "trimmed before its time";
        EXPECT_TRUE(within10s([&] { return f.t->framePool().idleBytes == 16 * MiB; }));
        EXPECT_EQ(f.t->framePool().bound, 64 * MiB) << "new frames were held to a budget the process is not over";
        std::this_thread::sleep_for(300ms);  // its line comes after the step
        const uint64_t done = runs();
        std::this_thread::sleep_for(1700ms);
        EXPECT_EQ(runs(), done) << "read again with nothing left to trim";
        EXPECT_EQ(f.t->framePool().idleBytes, 16 * MiB);
        const std::string said = ::testing::internal::GetCapturedStderr();
        EXPECT_NE(said.find("the system leaves this process 8.0 MiB of device memory beyond the 24.0 MiB it holds: giving back 8.0 MiB"),
                  std::string::npos) << "in the log: " << said;
        EXPECT_EQ(saidOfHeadroom(said), 1u) << "in the log: " << said;
        EXPECT_EQ(saidAt(said, "warning"), 0u) << "in the log: " << said;
    }
}

// A device at work keeps what is idle however little the budget leaves, and takes no step to read it; a reading of
// little left that has passed by the time the device is idle shortens nothing.
TEST(FramePool, LittleLeftOfTheSystemsBudgetTakesNothingFromARunningLoop) {
    using namespace std::chrono_literals;
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimWarnedIdleMs = 200;
    o.lowHeadroomBytes = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    const auto stats = [&] { return detail::coreOf(f.d()).reclaimStats(); };
    const Unsaid unsaid;
    auto open = f.admit(4 * MiB);
    ASSERT_TRUE(open);
    for (int i = 0; i < 6; ++i) frameOf(f, 4 * MiB);
    f.t->completeAll();
    f.t->memoryBudget(f.t->budgetedBytes() + 1 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    std::this_thread::sleep_for(300ms);  // past the steps for what the frames let go
    const uint64_t before = stats().runs;
    std::this_thread::sleep_for(700ms);
    EXPECT_EQ(stats().runs, before) << "a device at work was stepped to read the budget";
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.t->framePool().idleBytes, 24 * MiB) << "a running loop lost memory";
    const uint64_t recovered = f.t->budgetedBytes() + 64 * MiB;
    f.t->memoryBudget(recovered);
    open->release();
    open.reset();
    EXPECT_TRUE(within10s([&] { return stats().systemBudget == recovered; })) << "the idle device never read the budget";
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(f.t->framePool().idleBytes, 28 * MiB) << "trimmed for a budget that had recovered";
}

// With no more idle than a trim leaves, there is nothing to read the budget for: the thread sleeps through the time.
TEST(FramePool, LittleLeftIsNotReadForWhereATrimWouldTakeNothing) {
    using namespace std::chrono_literals;
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimWarnedIdleMs = 1000;
    o.lowHeadroomBytes = 8 * MiB;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    const auto runs = [&] { return detail::coreOf(f.d()).reclaimStats().runs; };
    for (int i = 0; i < 4; ++i) frameOf(f, 4 * MiB);
    f.t->completeAll();
    f.t->memoryBudget(f.t->budgetedBytes() + 1 * MiB);
    std::this_thread::sleep_for(500ms);  // past the steps for what the frames let go
    ASSERT_EQ(f.t->framePool().idleBytes, 16 * MiB);
    const uint64_t before = runs();
    std::this_thread::sleep_for(1500ms);
    EXPECT_EQ(runs(), before) << "read with nothing a trim would take";
}

// What counts as little is a sixteenth of the heap where the owner says nothing, and the level the backend hears stands
// where it is the more severe.
TEST(FramePool, LittleLeftIsASixteenthOfTheHeapAndNoLessThanWhatTheSystemSays) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    o.reclaimWarnedIdleMs = 0;
    Fixture f(DeviceClass::VulkanCore, o);
    const auto idle = [&] { return f.t->framePool().idleBytes; };
    const auto left = [&](uint64_t bytes) { f.t->memoryBudget(f.t->budgetedBytes() + bytes, 128 * MiB); };
    for (int i = 0; i < 6; ++i) frameOf(f, 4 * MiB);
    f.t->completeAll();
    ::testing::internal::CaptureStderr();
    left(8 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(idle(), 24 * MiB);
    left(8 * MiB - 1);
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(idle(), 16 * MiB);
    // Both speak: the critical level's trim leaves no floor, long after its arrival's sweep.
    f.t->systemMemory(detail::SystemMemory::Critical);
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(idle(), 0u);
    frameOf(f, 4 * MiB);
    f.t->completeAll();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    left(1 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(idle(), 0u) << "little left of the budget hid the critical level";
    const std::string said = ::testing::internal::GetCapturedStderr();
    EXPECT_EQ(saidOfHeadroom(said), 1u) << "in the log: " << said;
    EXPECT_EQ(saidAt(said, "critical"), 2u) << "in the log: " << said;
}

// What an owner reckons new frames with (Budget::bound): the frame budget's limit, or less while the system leaves the
// process little. The reclaim step that reads the budget says what it left, and a frame that waits is called with the
// room there to see. The other budgets, and the frame budget's children, go by their limits.
TEST(FramePool, AnOwnerReadsWhatNewFramesAreHeldTo) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    uint64_t seen = 0;  // before the device, whose end may call a waiter still registered
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& frames = f.d().frameBudget();
    Budget* child = frames.child("edits", 32 * MiB);
    EXPECT_EQ(frames.bound(), 64 * MiB);
    EXPECT_EQ(f.d().reclaim().frameBound, 64 * MiB);
    auto open = f.admit(8 * MiB);
    ASSERT_TRUE(open);
    f.t->memoryBudget(f.t->budgetedBytes() - 1 * MiB);
    EXPECT_EQ(frames.bound(), 64 * MiB) << "changed between two readings";
    const Reclaimed fell = f.d().reclaim();
    EXPECT_EQ(fell.frameBound, 7 * MiB);
    EXPECT_EQ(frames.bound(), 7 * MiB);
    EXPECT_EQ(frames.bound(), f.t->framePool().bound);
    EXPECT_EQ(frames.limit(), 64 * MiB);
    EXPECT_EQ(child->bound(), 32 * MiB);
    EXPECT_EQ(f.d().residentBudget().bound(), f.d().residentBudget().limit());
    // The room an owner reckons with the limit is not there: the frame waits, and is called as the bound rises.
    Reservation r;
    r.scratch = 8 * MiB;
    const Admission waiting = f.d().admit(frames, r);
    ASSERT_FALSE(waiting.frame);
    ASSERT_TRUE(waiting.refused.waits()) << waiting.what;
    ASSERT_TRUE(frames.whenRoom(waiting.refused.ticket(), [&] { seen = frames.bound(); }));
    ASSERT_EQ(seen, 0u);
    f.t->memoryBudget(f.t->budgetedBytes() + 16 * MiB);
    const Reclaimed rose = f.d().reclaim();
    EXPECT_EQ(rose.frameBound, 24 * MiB);
    EXPECT_EQ(seen, 24 * MiB) << "called before the new bound could be read, or not at all";
    EXPECT_TRUE(f.admit(8 * MiB));
    // An owner's lower limit is the smaller then.
    frames.setLimit(16 * MiB);
    EXPECT_EQ(frames.bound(), 16 * MiB);
    frames.setLimit(64 * MiB);
    EXPECT_EQ(frames.bound(), 24 * MiB);
    f.t->memoryBudget(1024 * MiB);
    EXPECT_EQ(f.d().reclaim().frameBound, 64 * MiB);
    EXPECT_EQ(frames.bound(), 64 * MiB);
}

// The system's budget (VK_EXT_memory_budget) as each reclaim step reads it. Once it is less than the process holds,
// everything idle goes and new frames are held to what is left; more of it back, and the frame that waits is called;
// enough for the limit, and the limit holds again. No frame in flight loses memory.
TEST(FramePool, ItsBoundFollowsWhatTheSystemLetsTheProcessHold) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB, o.budgets.resident = 64 * MiB;
    int called = 0;  // before the device, whose end may call a waiter still registered
    Fixture f(DeviceClass::VulkanCore, o);
    const auto pool = [&] { return f.t->framePool(); };
    const auto budget = [&](int64_t beside) { f.t->memoryBudget(uint64_t(int64_t(f.t->budgetedBytes()) + beside)); };
    ::testing::internal::CaptureStderr();
    auto open = f.admit(8 * MiB);
    ASSERT_TRUE(open);
    std::vector<std::shared_ptr<Frame>> two{f.admit(8 * MiB), f.admit(8 * MiB)};
    for (auto& fr : two) fr->release();
    two.clear();
    f.d().allocate(f.d().residentBudget(), 4 * MiB, "dropped").reset();  // under the floor a trim leaves
    budget(0);  // all of it held, and no more: nothing changes
    EXPECT_TRUE(f.d().reclaim());
    ASSERT_EQ(pool().idleBytes, 16 * MiB);
    ASSERT_EQ(pool().bound, 64 * MiB);
    ASSERT_EQ(f.d().outstanding().spareBytes, 4 * MiB);
    budget(-12 * int64_t(MiB));
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.d().outstanding().spareBytes, 0u);
    EXPECT_EQ(pool().idleBytes, 0u);
    EXPECT_EQ(pool().bytes, 8 * MiB);
    EXPECT_EQ(pool().bound, 16 * MiB);  // its budget: 28 MiB were held
    EXPECT_EQ(pool().limit, 64 * MiB) << "the owner's limit is the owner's";
    auto second = f.admit(8 * MiB);
    ASSERT_TRUE(second);
    Reservation r;
    r.scratch = 8 * MiB;
    Admission third = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(third.frame);
    ASSERT_TRUE(third.refused.waits()) << third.what;
    f.d().frameBudget().whenRoom(third.refused.ticket(), [&] { ++called; });
    // Less again, with every byte a frame's: none of it goes until a frame ends, and then it does.
    budget(-8 * int64_t(MiB));
    const uint64_t freed = pool().freed;
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(pool().freed, freed) << "a frame in flight lost its memory";
    EXPECT_EQ(pool().bound, 8 * MiB);
    EXPECT_EQ(called, 0);
    second->release();
    second.reset();
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(pool().bytes, 8 * MiB) << "what the frame left stayed over the bound";
    third = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(third.frame);
    called = 0;
    f.d().frameBudget().whenRoom(third.refused.ticket(), [&] { ++called; });
    budget(8 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(pool().bound, 16 * MiB);
    EXPECT_EQ(called, 1) << "the waiting frame was not told of the room";
    second = f.admit(8 * MiB);
    ASSERT_TRUE(second);
    f.t->memoryBudget(1024 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(pool().bound, 64 * MiB);
    f.t->memoryBudget(std::nullopt);
    const std::string said = ::testing::internal::GetCapturedStderr();
    EXPECT_NE(said.find(": idle memory goes, and new frames get 16 MiB of the frame pool's 64 MiB\n"), std::string::npos) << said;
    EXPECT_NE(said.find("the system has device memory again"), std::string::npos) << said;
    EXPECT_EQ(std::count(said.begin(), said.end(), '\n'), 2) << said;
}

// Another program holds what a range needs. Its refusal is no final one though nothing here could come back, and once that
// program gives memory back the same request, which the gate held back till then, is made.
TEST(Device, WhatAnotherProgramGivesBackOpensTheGate) {
    DeviceOptions o;
    o.budgets.resident = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    constexpr uint64_t kCard = 256 * MiB;
    f.t->memoryBudget(1 * MiB, kCard);
    f.t->capMemory(1 * MiB);
    (void)f.d().reclaim();
    EXPECT_EQ(f.d().outstanding().systemOthers, kCard - 1 * MiB);
    Lineage of;
    const auto ask = [&] {
        auto r = f.d().allocate(f.d().residentBudget(), 8 * MiB, "r", of);
        of = r->refused().lineage();
        return r;
    };
    for (int k = 0; k < 3; ++k) {
        const auto r = ask();
        ASSERT_TRUE(r->refused().waits()) << k << ": " << r->refusal();
        (void)f.d().reclaim();
    }
    f.t->capMemory(8 * MiB);
    EXPECT_TRUE(ask()->refused().waits()) << "nothing told of it yet";
    f.t->memoryBudget(1 * MiB + 4096, kCard);  // however little it is
    (void)f.d().reclaim();
    EXPECT_FALSE(ask()->refused());
    // Nobody else's now: what is refused is refused for good.
    f.t->memoryBudget(kCard, kCard);
    (void)f.d().reclaim();
    f.t->capMemory(1 * MiB);
    of = {};
    bool never = false;
    for (int k = 0; k < 4 && !never; ++k) {  // what it kept of the last goes first
        never = ask()->refused().never();
        (void)f.d().reclaim();
    }
    EXPECT_TRUE(never);
}

// A range replaced every frame, as an animated mesh is: its memory comes back to it, with no allocation and no free
// after the first two, in a budget with room for no more than its two memories too; and it is charged what it asked for.
TEST(Device, ARangeReplacedEveryFrameKeepsItsTwoMemories) {
    const uint64_t bytes = 40'000, exact = detail::alignUp(bytes), rounded = detail::kept::sizeClass(exact);
    ASSERT_GT(rounded, exact);
    for (bool roomy : {true, false}) {
        SCOPED_TRACE(roomy ? "roomy" : "room for two and no more");
        DeviceOptions o;
        o.budgets.resident = roomy ? 1 * MiB : 2 * exact;
        Fixture f(DeviceClass::VulkanCore, o);
        detail::resetInstruments();
        std::shared_ptr<ResidentRange> mesh;
        for (int i = 0; i < 100; ++i) {
            auto frame = f.admit(256);
            auto next = f.d().allocate(f.d().residentBudget(), bytes, "mesh");
            ASSERT_EQ(next->state(), RangeState::Allocated) << "frame " << i << ": " << next->refusal();
            mesh = std::move(next);  // the last frame's goes
            EXPECT_EQ(f.d().residentBudget().used(), exact);
            EXPECT_EQ(f.d().outstanding().spareBytes, i ? rounded : 0u);
            EXPECT_EQ(f.d().outstanding().spareRanges, i ? 1u : 0u);
            ASSERT_TRUE(f.d().reclaim());
            frame->release();
        }
        const detail::Instruments in = detail::instruments();
        EXPECT_EQ(in.backendAllocs[size_t(detail::MemKind::Resident)], 2u);
        EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Resident)], 0u);
    }
}

// A loop that uploads every frame beside a resident budget with room for one upload and no more: its staging buffer is
// made once and found again, since idle staging is no budget's. And what is idle of it has a bound of its own.
TEST(Device, ALoopThatUploadsBesideAFullBudgetKeepsItsStagingBuffer) {
    const uint64_t bytes = 100 * KiB, held = 512 * KiB;
    DeviceOptions o;
    o.budgets.resident = held + detail::alignUp(bytes) + detail::charges::staging(bytes);
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& b = f.d().residentBudget();
    const auto meshes = f.d().allocate(b, held, "meshes");
    ASSERT_EQ(meshes->state(), RangeState::Allocated) << meshes->refusal();
    detail::resetInstruments();
    std::shared_ptr<ResidentRange> mesh;
    const auto upload = [&](uint64_t n) {
        auto frame = f.admit(256);
        mesh.reset();
        mesh = f.d().allocate(b, n, "mesh");
        ASSERT_EQ(mesh->state(), RangeState::Allocated) << mesh->refusal();
        auto staged = f.d().stage(mesh);
        ASSERT_TRUE(staged->commit()) << staged->refusal();
        staged.reset();
        f.d().flushUploads();
        f.t->completeAll();
        ASSERT_TRUE(f.d().reclaim());
        frame->release();
    };
    for (int i = 0; i < 50 && !HasFatalFailure(); ++i) upload(bytes);
    const detail::Instruments in = detail::instruments();
    EXPECT_EQ(in.backendAllocs[size_t(detail::MemKind::Staging)], 1u);
    EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Staging)], 0u);
    // Uploads of many sizes, up to 6 MiB: the longest idle go, down to the bound.
    b.setLimit(64 * MiB);
    for (uint64_t n = 6 * MiB; n > 1 * MiB && !HasFatalFailure(); n -= n / 7) upload(n);
    EXPECT_GT(detail::coreOf(f.d()).reclaimStats().stagingIdleBytes, 8 * MiB);
    EXPECT_LE(detail::coreOf(f.d()).reclaimStats().stagingIdleBytes, 16 * MiB);
    // Larger ones find theirs again too.
    detail::resetInstruments();
    for (int i = 0; i < 4 && !HasFatalFailure(); ++i) upload(20 * MiB);
    EXPECT_EQ(detail::instruments().backendAllocs[size_t(detail::MemKind::Staging)], 1u);
    // Eight frames in flight whose uploads end together: past the floor, and all of them come back to the next eight.
    b.setLimit(256 * MiB);
    detail::resetInstruments();
    auto frame = f.admit(256);
    for (int round = 0; round < 4; ++round) {
        std::vector<std::shared_ptr<ResidentRange>> eight;
        for (int i = 0; i < 8; ++i) {
            eight.push_back(f.d().allocate(b, 4 * MiB, "mesh"));
            ASSERT_TRUE(f.d().stage(eight.back())->commit());
            f.d().flushUploads();
        }
        f.t->completeAll();
        ASSERT_TRUE(f.d().reclaim());
    }
    EXPECT_EQ(detail::instruments().backendAllocs[size_t(detail::MemKind::Staging)], 8u);
    frame->release();
}

// A loop that lets its range go between two frames, with none in flight (its host was late, or it has one frame at a
// time), finds the memory again. What an owner let go so and nobody took goes once the device has had nothing to do for
// as long as memory is kept, under the floor of the idle trim too and long before its time.
TEST(Device, ARangeLetGoBetweenFramesServesTheNextUntilAPauseEndsIt) {
    const auto resident = [](const uint64_t (&by)[detail::kMemKinds]) { return by[size_t(detail::MemKind::Resident)]; };
    {
        Fixture f;
        detail::resetInstruments();
        for (int i = 0; i < 20; ++i) {
            auto frame = f.admit(256);
            EXPECT_TRUE(f.d().reclaim());
            auto range = f.d().allocate(f.d().residentBudget(), 8 * KiB, "mesh");
            ASSERT_EQ(range->state(), RangeState::Allocated) << range->refusal();
            frame->release(), frame.reset();
            range.reset();
            EXPECT_EQ(f.d().outstanding().spareRanges, 1u);
        }
        EXPECT_EQ(resident(detail::instruments().backendAllocs), 1u);
        EXPECT_EQ(resident(detail::instruments().backendFrees), 0u);
        EXPECT_TRUE(f.d().reclaim());  // the owner's own, with nothing in flight: it is done with it
        EXPECT_EQ(resident(detail::instruments().backendFrees), 1u);
    }
    DeviceOptions o;
    o.reclaimKeptMs = 300, o.reclaimIdleMs = 3'600'000;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    const uint64_t before = f.t->liveAllocations();
    f.d().allocate(f.d().residentBudget(), 8 * KiB, "scene").reset();
    EXPECT_TRUE(within10s([&] { return f.t->liveAllocations() == before; })) << "kept through a pause";
}

// An upload that finds no staging idle makes one while an earlier upload's comes back. The pool then holds both, since
// both were wanted at once, and the next time as many are wanted none is made.
TEST(Device, StagingThatComesBackWhileAnotherIsMadeStays) {
    using detail::Core;
    constexpr uint64_t kEach = 4 * MiB, kFew = 5;  // past the floor of 16 MiB
    DeviceOptions o;
    o.budgets.resident = 256 * MiB, o.reclaimThread = false;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Budget& b = f.d().residentBudget();
    auto frame = f.admit(256);
    std::vector<std::shared_ptr<ResidentRange>> ranges;
    for (uint64_t i = 0; i <= kFew; ++i) ranges.push_back(f.d().allocate(b, kEach, "mesh"));
    const auto made = [] { return detail::instruments().backendAllocs[size_t(detail::MemKind::Staging)]; };
    detail::resetInstruments();
    std::vector<std::unique_ptr<Staged>> staged;
    for (uint64_t i = 0; i < kFew; ++i) staged.push_back(f.d().stage(ranges[i]));
    ASSERT_EQ(made(), kFew);
    core.armPark(Core::ParkPoint::Made);
    std::unique_ptr<Staged> last;
    std::thread upload([&] { last = f.d().stage(ranges[kFew]); });
    const bool parked = core.waitParked(Core::ParkPoint::Made, 5000);
    staged.front().reset();
    core.releasePark(Core::ParkPoint::Made);
    upload.join();
    ASSERT_TRUE(parked);
    ASSERT_FALSE(last->bytes().empty()) << last->refusal();
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(detail::instruments().backendFrees[size_t(detail::MemKind::Staging)], 0u) << "made one and freed one";
    EXPECT_EQ(core.reclaimStats().stagingIdleBytes, kEach);
    staged.front() = f.d().stage(ranges[0]);
    EXPECT_EQ(made(), kFew + 1) << "as many uploads as before made staging again";
    frame->release();
}

// Submits with no gap between them, one always in: a free waits for those that were in as it asked and for none that
// came after, and one that would rather have a quiet moment gives up on it after its rounds.
TEST(Device, SubmitsWithNoGapBetweenThemHoldNoFreeUp) {
    using Gate = detail::SubmitGate;
    for (bool quiet : {false, true}) {
        SCOPED_TRACE(quiet ? "a free nothing waits for" : "a free the bound forces");
        Gate gate;
        std::atomic<bool> freed{false};
        auto in = std::make_unique<Gate::In>(gate);
        std::thread free([&] { gate.yield(quiet), freed = true; });
        const uint64_t rounds = quiet ? uint64_t(Gate::kQuietRounds) : 1;
        for (uint64_t round = 1; round <= rounds; ++round) {
            EXPECT_TRUE(within10s([&] { return gate.yields.load() == round; })) << "round " << round;
            EXPECT_FALSE(freed.load());
            auto next = std::make_unique<Gate::In>(gate);  // in before the last leaves
            in = std::move(next);
        }
        EXPECT_TRUE(within10s([&] { return freed.load(); })) << "it waits for submits that came after it asked";
        in.reset();
        free.join();
        EXPECT_EQ(gate.yields.load(), rounds);
    }
}

// The driver takes one submit or free at a time. A sweep of many frees lets a submit that comes during one go before
// the next, so no submit waits behind more than one.
TEST(Device, ASubmitGoesBeforeTheNextOfManyFrees) {
    using detail::Core;
    DeviceOptions o;
    o.budgets.resident = 4 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    Budget& budget = f.d().residentBudget();
    auto frame = f.admit(256);
    Builder b;
    b.compute({{b.scratch(256), W, kStageCompute}});
    const auto rec = f.record(frame, b.build());
    constexpr uint64_t kMany = 20;
    std::vector<std::shared_ptr<ResidentRange>> ranges;
    for (uint64_t i = 0; i < kMany; ++i) ranges.push_back(f.d().allocate(budget, (i + 1) * 4 * KiB, "range"));
    ranges.clear();
    ASSERT_EQ(f.d().outstanding().spareRanges, kMany);
    budget.setLimit(1);  // all of them are past it
    ASSERT_EQ(f.d().outstanding().pendingFrees, kMany);
    detail::resetInstruments();
    core.armPark(Core::ParkPoint::Freeing);
    core.armPark(Core::ParkPoint::Submission);
    std::thread sweep([&] { EXPECT_TRUE(f.d().reclaim()); });
    const bool freeing = core.waitParked(Core::ParkPoint::Freeing, 10'000);  // the first free, no submit before it
    std::thread submitter([&] { f.submitAll(rec); });
    const bool submitting = core.waitParked(Core::ParkPoint::Submission, 10'000);
    core.releasePark(Core::ParkPoint::Freeing);
    EXPECT_TRUE(within10s([&] { return core.reclaimStats().yieldedToSubmits || backendFrees() == kMany; }));
    EXPECT_EQ(backendFrees(), 1u) << "frees went on beside a submit";
    core.releasePark(Core::ParkPoint::Submission);
    submitter.join();
    sweep.join();
    EXPECT_TRUE(freeing && submitting);
    EXPECT_EQ(backendFrees(), kMany);
    EXPECT_EQ(core.reclaimStats().yieldedToSubmits, 1u);
    f.t->completeAll();
    frame->release();
}

// Frees that have fallen behind what is let go wait for no submit: a step with more than a 64th of the device's memory
// to free makes them all while a submit is in.
TEST(Device, ABacklogOfFreesWaitsForNoSubmit) {
    using detail::Core;
    DeviceOptions o;
    o.budgets.resident = 1024 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto& core = detail::coreOf(f.d());
    const uint64_t share = f.d().facts().limits.memoryBudget / 64;
    auto frame = f.admit(256);
    Builder b;
    b.compute({{b.scratch(256), W, kStageCompute}});
    const auto rec = f.record(frame, b.build());
    std::vector<std::shared_ptr<ResidentRange>> ranges;
    for (int i = 0; i < 4; ++i) ranges.push_back(f.d().allocate(f.d().residentBudget(), share / 4 + 1 * MiB, "range"));
    ranges.clear();
    f.d().residentBudget().setLimit(1);  // all of them are past it
    ASSERT_EQ(f.d().outstanding().pendingFrees, 4u);
    detail::resetInstruments();
    core.armPark(Core::ParkPoint::Submission);
    std::thread submitter([&] { f.submitAll(rec); });
    const bool submitting = core.waitParked(Core::ParkPoint::Submission, 10'000);
    std::thread sweep([&] { EXPECT_TRUE(f.d().reclaim()); });
    EXPECT_TRUE(within10s([&] { return backendFrees() == 4; })) << "the backlog waited for the submit";
    core.releasePark(Core::ParkPoint::Submission);
    submitter.join();
    sweep.join();
    EXPECT_TRUE(submitting);
    EXPECT_EQ(core.reclaimStats().yieldedToSubmits, 0u);
    f.t->completeAll();
    frame->release();
}

// Ranges whose size changes every frame, with frames always in flight (graph-entries-cost's case at a 32nd of its size:
// 32 MB in a budget of 1 GiB). What the layer keeps for reuse stays within what the live ones leave of the budget, but
// for its size classes' eighth, by frees that are the reclaim step's alone; nothing is refused, and most ranges find
// memory of their size class.
TEST(Device, WhatIsKeptForReuseStaysWithinItsBudget) {
    for (bool ramp : {false, true}) {
        SCOPED_TRACE(ramp ? "every size new" : "random sizes");
        DeviceOptions o;
        o.budgets.resident = 32 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& b = f.d().residentBudget();
        auto open = f.admit(256);
        detail::resetInstruments();
        uint32_t x = 12345;
        std::deque<std::shared_ptr<ResidentRange>> live;
        const uint32_t frames = 1500;
        uint64_t asked = 0, most = 0;
        for (uint32_t i = 0; i < frames; ++i) {
            x = x * 1664525u + 1013904223u;
            // 0.5 to 1.5 MiB; or 256 bytes more a frame.
            const uint64_t bytes = ramp ? 768 * KiB + i * 256 : 512 * KiB + (x >> 8) % (1 * MiB);
            auto range = f.d().allocate(b, bytes, "range");
            ASSERT_EQ(range->state(), RangeState::Allocated) << "frame " << i << ": " << range->refusal();
            asked += bytes;
            live.push_back(std::move(range));
            if (live.size() > 16) live.pop_front();
            const uint64_t kept = f.d().outstanding().spareBytes;
            ASSERT_LE(kept + b.used(), b.limit() / 8 * 9) << "frame " << i;
            most = std::max(most, kept);
            ASSERT_TRUE(f.d().reclaim());
            ASSERT_LE(f.t->liveBytes(), b.limit() / 8 * 9 + 1 * MiB) << "freed by no step, frame " << i;
        }
        const uint64_t made = detail::instruments().backendAllocs[size_t(detail::MemKind::Resident)];
        std::printf("[kept] %s: %.0f MiB asked for in %u ranges, %llu allocations, at most %.1f MiB kept of 32\n",
                    ramp ? "every size new" : "random sizes", double(asked) / double(MiB), frames, (unsigned long long)made,
                    double(most) / double(MiB));
        EXPECT_GT(most, 8 * MiB) << "little was ever kept: the case says nothing";
        EXPECT_LT(made, frames / 3) << "sizes that differ a little did not find each other's memory";
        live.resize(4);
        b.setLimit(b.used() + 2 * MiB);
        EXPECT_LE(f.d().outstanding().spareBytes, 2 * MiB / 8 * 9) << "a lowered limit left kept memory past it";
        open->release();
    }
}

// What an owner asks for adds up to what its budget is charged: ranges of odd sizes that come to the limit exactly are all
// served, at every retry too, with no wait for room that their own rounding took.
TEST(Device, RangesWhoseBytesComeToTheLimitAreAllServed) {
    const std::vector<uint64_t> sizes{1 * MiB + 256, 700'000, 2 * MiB + 100 * KiB, 300'001, 5 * MiB + 1};
    uint64_t asked = 0, rounded = 0;
    for (const uint64_t n : sizes) asked += detail::alignUp(n), rounded += detail::kept::sizeClass(n);
    ASSERT_GT(rounded, asked + asked / 32);
    DeviceOptions o;
    o.budgets.resident = asked;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& b = f.d().residentBudget();
    auto frame = f.admit(256);
    detail::resetInstruments();
    for (int round = 0; round < 3; ++round) {
        std::vector<std::shared_ptr<ResidentRange>> held;
        for (const uint64_t n : sizes) {
            held.push_back(f.d().allocate(b, n, "range"));
            ASSERT_EQ(held.back()->state(), RangeState::Allocated) << "round " << round << ": " << held.back()->refusal();
        }
        EXPECT_EQ(b.used(), b.limit());
    }
    // Let go from a full budget, all five were kept and served the next rounds.
    const detail::Instruments in = detail::instruments();
    EXPECT_EQ(in.backendAllocs[size_t(detail::MemKind::Resident)], sizes.size());
    EXPECT_EQ(in.backendFrees[size_t(detail::MemKind::Resident)], 0u);
    frame->release();
}

// A product let go with a frame in flight gives its byte components' memory to the next product of their size classes,
// with no allocation and no free: each component its own, two of one size too, for a resize as well. It is charged what
// it asked for. A texture component's memory goes back to the device, and a product with one is made whole.
TEST(Device, ADroppedProductsMemoryServesTheNextOfItsSizes) {
    DeviceOptions o;
    o.budgets.derived = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& b = f.d().derivedBudget();
    const auto bytes = [](uint64_t n) { return ComponentDesc{SlotKind::Bytes, n, {}, "bytes"}; };
    const auto made = [] { return detail::instruments().backendAllocs[size_t(detail::MemKind::Product)]; };
    const auto freed = [] { return detail::instruments().backendFrees[size_t(detail::MemKind::Product)]; };
    auto frame = f.admit(256);
    detail::resetInstruments();
    auto p = f.d().product(b, {bytes(100'000), bytes(100'000), bytes(40'000)}, "first");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    const std::set<uint64_t> first{p->location(0).buffer, p->location(1).buffer, p->location(2).buffer};
    ASSERT_EQ(first.size(), 3u);
    p.reset();
    EXPECT_EQ(b.used(), 0u);
    EXPECT_EQ(f.d().outstanding().spareRanges, 3u);
    // Two of the three in a larger product: not enough of the one size, so it is made whole and the three stay.
    p = f.d().product(b, {bytes(100'000), bytes(99'000), bytes(98'500)}, "three of one size");
    EXPECT_EQ(made(), 6u);
    EXPECT_EQ(f.d().outstanding().spareRanges, 3u);
    auto q = f.d().product(b, {bytes(39'000), bytes(98'500), bytes(99'999)}, "second");
    ASSERT_EQ(q->state(), ProductState::Empty) << q->refusal();
    EXPECT_EQ(made(), 6u);
    EXPECT_EQ((std::set<uint64_t>{q->location(0).buffer, q->location(1).buffer, q->location(2).buffer}), first);
    p.reset();
    EXPECT_EQ(b.used(), detail::alignUp(39'000) + detail::alignUp(98'500) + detail::alignUp(99'999));
    // Its smallest component grown to the others' size: from what is kept, and its old memory is kept in turn.
    const uint64_t small = q->location(0).buffer;
    ASSERT_FALSE(q->resize(0, 100'000));
    EXPECT_NE(q->location(0).buffer, small);
    EXPECT_EQ(q->component(0).bytes, 100'000u);
    EXPECT_EQ(b.used(), detail::alignUp(100'000) + detail::alignUp(98'500) + detail::alignUp(99'999));
    ASSERT_FALSE(q->resize(0, 40'000));
    EXPECT_EQ(q->location(0).buffer, small);
    EXPECT_EQ(made(), 6u);
    EXPECT_EQ(freed(), 0u);
    q.reset();
    // Beside a texture nothing is reused, and only the bytes are kept.
    const uint64_t kept = f.d().outstanding().spareRanges;
    TextureDesc t;
    t.format = Format::RGBA8Unorm, t.width = t.height = 64;
    auto mixed = f.d().product(b, {bytes(100'000), ComponentDesc{SlotKind::Texture, 0, t, "picture"}}, "mixed");
    ASSERT_EQ(mixed->state(), ProductState::Empty) << mixed->refusal();
    EXPECT_EQ(made(), 8u);
    mixed.reset();
    EXPECT_EQ(f.d().outstanding().spareRanges, kept + 1);
    EXPECT_EQ(b.used(), 0u);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(freed(), 1u);
    frame->release();
}

// The memory of a product its owner dropped, or resized, serves no other while a list that names it is open or a
// submission that names it is in flight; once they have ended it does.
TEST(Device, AProductsMemoryServesNoOtherWhileWorkNamesIt) {
    for (const bool submitted : {false, true})
        for (const bool byResize : {false, true}) {
            if (submitted && byResize) continue;  // only a product whose producer failed is resized
            SCOPED_TRACE(submitted ? "dropped in flight" : byResize ? "resized under a list" : "dropped under a list");
            Fixture f;
            const auto make = [&] {
                return f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4 * KiB, {}, "p"}}, "p");
            };
            auto other = f.admit(256);  // in flight throughout, so that what is let go is kept
            auto p = make();
            const uint64_t was = p->location(0).buffer;
            Builder b;
            b.compute({{b.product(true, 4 * KiB), W, kStageCompute}});
            auto r = f.d().record(f.admit(256), b.build(), Bindings{{{p, 0, nullptr, 0}}});
            ASSERT_EQ(r->refusal(), "");
            PassEncoder* e = r->list(0)->compute(0);
            ASSERT_TRUE(e);
            if (submitted) {
                e->end();
                ASSERT_TRUE(r->list(0)->end());
                ASSERT_NE(f.submitAll(r), 0u);
            } else {
                r->drop();
            }
            if (byResize) {
                ASSERT_TRUE(resized(p->resize(0, 4 * KiB)));
                EXPECT_NE(p->location(0).buffer, was);
            } else {
                p.reset();
            }
            auto meanwhile = make();
            ASSERT_EQ(meanwhile->state(), ProductState::Empty) << meanwhile->refusal();
            EXPECT_NE(meanwhile->location(0).buffer, was);
            EXPECT_EQ(f.d().outstanding().spareRanges, 0u);
            if (submitted) f.t->completeAll();
            else r->list(0)->end();
            EXPECT_EQ(f.d().outstanding().spareRanges, 1u);
            EXPECT_EQ(make()->location(0).buffer, was);
        }
}

// A full budget from which products are dropped by their bytes has room for a new one of as many: at the limit exactly,
// whatever the sizes, and the device never holds more than the size classes' eighth beyond the limit after a step.
TEST(Device, ProductsDroppedByTheirBytesLeaveRoomForAsMany) {
    DeviceOptions o;
    o.budgets.derived = 16 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& b = f.d().derivedBudget();
    auto frame = f.admit(256);
    const uint64_t before = f.t->liveBytes();
    std::deque<std::shared_ptr<Product>> live;
    uint32_t x = 7;
    uint64_t least = ~0ull;
    for (int i = 0; i < 600; ++i) {
        x = x * 1664525u + 1013904223u;
        uint64_t bytes = 256 * KiB + (x >> 8) % (2 * MiB);
        while (b.used() + detail::alignUp(bytes) > b.limit()) {  // the oldest go, by what was asked for
            const uint64_t gap = b.limit() - b.used();
            if (gap >= 256 * KiB) bytes = gap;  // which is filled to the byte
            else live.pop_front();
        }
        auto p = f.d().product(b, {{SlotKind::Bytes, bytes, {}, "page"}}, "page");
        ASSERT_EQ(p->state(), ProductState::Empty) << "product " << i << ": " << p->refusal();
        live.push_back(std::move(p));
        if (i > 50) least = std::min(least, b.used());
        ASSERT_TRUE(f.d().reclaim());
        ASSERT_LE(f.t->liveBytes() - before, b.limit() / 8 * 9) << "product " << i;
    }
    EXPECT_GT(least, 12 * MiB) << "the budget was never full: the case says nothing";
    frame->release();
}

// A device's largest allocation need not be a size class, nor aligned. A request within it is never rounded past it, so
// what the device can hold is served: at the limit and just under it, and each finds the memory the other left.
TEST(Device, ARequestWithinTheLargestAllocationIsNotRoundedPastIt) {
    for (const uint64_t most : {3 * MiB + 100 * KiB, 3 * MiB + 100 * KiB + 17}) {
        SCOPED_TRACE(most);
        ASSERT_GT(detail::kept::sizeClass(most), most);
        DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
        facts.limits.maxSlotBytes = most;
        DeviceOptions o;
        o.budgets.resident = o.budgets.derived = 16 * MiB, o.budgets.frame = 64 * KiB;
        o.reclaimKeptMs = 600'000, o.reclaimThread = false;
        auto t = TraceDevice::create(DeviceClass::VulkanCore, facts, o);
        Device& d = t->device();
        Budget& b = d.residentBudget();
        auto frame = d.admit(d.frameBudget(), {256, 0, 0, 0, {}}).frame;  // in flight, so that what is let go is kept
        ASSERT_TRUE(frame);
        detail::resetInstruments();
        for (const uint64_t bytes : {most, most - 1, most - 50 * KiB, most}) {
            auto r = d.allocate(b, bytes, "range");
            ASSERT_EQ(r->state(), RangeState::Allocated) << bytes << ": " << r->refusal();
            EXPECT_EQ(b.used(), detail::alignUp(bytes));
        }
        EXPECT_EQ(detail::instruments().backendAllocs[size_t(detail::MemKind::Resident)], 1u);
        for (const uint64_t bytes : {most, most - 50 * KiB}) {  // and their copies' staging
            auto r = d.allocate(b, bytes, "range");
            EXPECT_EQ(d.stage(r)->bytes().size(), bytes);
        }
        EXPECT_EQ(detail::instruments().backendAllocs[size_t(detail::MemKind::Staging)], 1u);
        // A product's components the same, made, found again and resized.
        const auto part = [](uint64_t n) { return ComponentDesc{SlotKind::Bytes, n, {}, "part"}; };
        for (const uint64_t bytes : {most, most - 50 * KiB}) {
            auto p = d.product(d.derivedBudget(), {part(most), part(bytes)}, "in parts");
            ASSERT_EQ(p->state(), ProductState::Empty) << bytes << ": " << p->refusal();
        }
        EXPECT_EQ(detail::instruments().backendAllocs[size_t(detail::MemKind::Product)], 2u);
        auto grown = d.product(d.derivedBudget(), {part(4 * KiB)}, "grown");
        ASSERT_TRUE(resized(grown->resize(0, most - 1)));  // into what the parts left
        EXPECT_EQ(detail::instruments().backendAllocs[size_t(detail::MemKind::Product)], 3u);
        auto other = d.product(d.derivedBudget(), {part(most)}, "the other part");
        auto made = d.product(d.derivedBudget(), {part(4 * KiB)}, "made");  // in what `grown` left
        ASSERT_TRUE(resized(made->resize(0, most)));  // none is left: the device makes it
        EXPECT_EQ(detail::instruments().backendAllocs[size_t(detail::MemKind::Product)], 4u);
        // Past it, the device is asked and refuses.
        EXPECT_EQ(d.allocate(b, most + 256, "too large")->state(), RangeState::Refused);
        frame->release();
    }
}

// The size a resident byte range or a product's component takes: aligned, at most an eighth more than asked, few sizes
// a doubling.
TEST(Device, AResidentRangesSizeClassIsAtMostAnEighthMore) {
    std::set<uint64_t> classes;
    for (uint64_t n = 1; n < 64 * MiB; n += 1 + n / 97) {
        const uint64_t c = detail::kept::sizeClass(n);
        ASSERT_GE(c, detail::alignUp(n));
        ASSERT_LE((c - detail::alignUp(n)) * 8, detail::alignUp(n)) << n;
        ASSERT_EQ(c % detail::kAlign, 0u);
        ASSERT_EQ(detail::kept::sizeClass(c), c) << n;
        if (n > 1 * MiB) classes.insert(c);
    }
    EXPECT_LE(classes.size(), 6 * 8 + 1u);
    EXPECT_EQ(detail::kept::sizeClass(~uint64_t(0)), ~uint64_t(0));
}

// What was kept for DeviceOptions::reclaimKeptMs and not reused goes, by the reclaim thread, with a frame in flight the
// whole time; an idle device's time does not count.
TEST(Device, AKeptRangeGoesOnceItWasUnusedForItsTime) {
    using namespace std::chrono_literals;
    EXPECT_EQ(DeviceOptions{}.reclaimKeptMs, 10'000u);
    for (bool pause : {false, true}) {
        SCOPED_TRACE(pause ? "with an idle time between" : "a frame in flight throughout");
        DeviceOptions o;
        o.reclaimKeptMs = 1500;
        Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
        auto open = f.admit(256);
        const auto kept = std::chrono::steady_clock::now();
        f.d().allocate(f.d().residentBudget(), 16 * KiB, "dropped").reset();
        ASSERT_EQ(f.d().outstanding().spareRanges, 1u);
        if (pause) {
            open->release();
            open.reset();
            std::this_thread::sleep_for(2000ms);
            EXPECT_EQ(f.d().outstanding().spareRanges, 1u) << "a pause aged it";
            open = f.admit(256);
        }
        EXPECT_TRUE(within10s([&] { return f.d().outstanding().spareRanges == 0; })) << "kept for ever";
        EXPECT_GE(std::chrono::steady_clock::now() - kept, pause ? 3000ms : 1500ms) << "gone before its time";
        open->release();
    }
}

// The device full of memory the layer keeps for reuse: a request it refuses says so, waits, and is served by the memory
// the next step frees, called for it. With nothing kept, the refusal is the device's.
TEST(Device, ARefusalWithKeptMemoryWaitsForItsSweepAndIsServed) {
    for (bool some : {true, false}) {
        SCOPED_TRACE(some ? "four ranges kept" : "nothing kept");
        DeviceOptions o;
        o.budgets.resident = 1 * MiB;
        int calls = 0, asked = 0;  // before the device, whose end calls a waiter still registered
        Fixture f(DeviceClass::VulkanCore, o);
        Budget& b = f.d().residentBudget();
        auto open = f.admit(256);
        std::vector<std::shared_ptr<ResidentRange>> ranges;
        for (int i = 0; i < 4; ++i) ranges.push_back(f.d().allocate(b, 32 * KiB, "range"));
        if (some) ranges.clear();
        f.t->capMemory(f.t->liveBytes());
        std::shared_ptr<ResidentRange> r;
        const auto ask = [&](Lineage lineage) {
            ++asked;
            r = f.d().allocate(b, 100 * KiB, "larger", lineage);
            if (r->refused().waits()) EXPECT_TRUE(b.whenRoom(r->refused().ticket(), [&] { ++calls; }));
        };
        ask({});
        ASSERT_TRUE(r->refused().waits()) << r->refusal();
        EXPECT_EQ(r->refused().obstacle(), RoomObstacle::Device);
        EXPECT_EQ(r->refusal() == "refused by the device", !some) << r->refusal();
        ASSERT_EQ(calls, 1) << "the recovery";
        ask(r->refused().lineage());
        ASSERT_TRUE(r->refused().waits()) << r->refusal();
        ASSERT_EQ(calls, 1);
        ASSERT_TRUE(f.d().reclaim());
        EXPECT_EQ(f.d().outstanding().spareRanges, 0u);
        EXPECT_EQ(calls, some ? 2 : 1) << "the sweep did not call the ticket";
        if (some) {
            ask(r->refused().lineage());
            EXPECT_EQ(r->state(), RangeState::Allocated) << r->refusal();
            EXPECT_EQ(asked, 3);
        }
        f.t->capMemory(~uint64_t(0));
        open->release();
    }
}

// The lowered bound is no limit: a larger frame waits until it is the only one with memory and gets in alone, a frame
// in flight grows past the bound, and neither moves it for the requests after them, of whatever size.
TEST(FramePool, AFrameLargerThanItsLoweredBoundRunsAlone) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    const auto pool = [&] { return f.t->framePool(); };
    const auto ask = [&](uint64_t bytes) {
        Reservation r;
        r.scratch = bytes;
        return f.d().admit(f.d().frameBudget(), r);
    };
    const Unsaid unsaid;
    auto small = f.admit(8 * MiB);
    ASSERT_TRUE(small);
    f.t->memoryBudget(4 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    ASSERT_EQ(pool().bound, 4 * MiB);
    EXPECT_EQ(small->grow(1, 10 * MiB, {}), Grow::Granted);
    {
        Builder b;
        b.compute({{b.scratch(10 * MiB, 1), W, kStageCompute}});
        const auto rec = f.record(small, b.build());
        EXPECT_EQ(rec->state(), RecordingState::Recording) << "a frame in flight was held to the lowered bound: " << rec->refusal();
        f.submitAll(rec);
        f.t->completeAll();
    }
    Admission large = ask(32 * MiB);
    ASSERT_FALSE(large.frame);
    ASSERT_TRUE(large.refused.waits()) << large.what;
    small->release();
    small.reset();
    EXPECT_TRUE(f.d().reclaim());  // what the small one left goes: it is over the bound
    // Alone, and the device refuses its memory: the bound is still what the system said.
    f.t->capMemory(f.t->liveBytes() + 16 * MiB);
    large = ask(32 * MiB);
    EXPECT_FALSE(large.frame);
    EXPECT_EQ(pool().bound, 4 * MiB) << "a failed make moved the bound";
    f.t->capMemory(~0ull);
    EXPECT_TRUE(f.d().reclaim());
    for (int round = 0; round < 2; ++round) {
        large = ask(32 * MiB);
        if (round) {  // the last round's idle memory first
            EXPECT_FALSE(large.frame);
            EXPECT_TRUE(f.d().reclaim());
            large = ask(32 * MiB);
        }
        ASSERT_TRUE(large.frame) << large.what;
        EXPECT_EQ(pool().bound, 4 * MiB) << "the bound took a frame's size";
        EXPECT_FALSE(ask(2 * MiB).frame) << "admitted beside a frame that runs alone";
        const uint64_t made = pool().made;
        large.frame->release();
        large = ask(32 * MiB);
        ASSERT_TRUE(large.frame) << large.what;
        EXPECT_EQ(pool().made, made) << "the next of its size, with no step between, made its memory again";
        large.frame->release();
        large = {};
        EXPECT_TRUE(f.d().reclaim());
        EXPECT_EQ(pool().bytes, 0u) << "its memory stayed over the bound";
        std::vector<Admission> twos{ask(2 * MiB), ask(2 * MiB)};
        EXPECT_TRUE(twos[0].frame && twos[1].frame);
        EXPECT_FALSE(ask(1 * MiB).frame) << "the bound was full";
        EXPECT_FALSE(ask(32 * MiB).frame);
        for (auto& a : twos) a.frame->release();
        // Idle, and within the bound: another size takes their room, and what it needs of it only.
        const uint64_t freed = pool().freed;
        Admission three = ask(3 * MiB);
        EXPECT_FALSE(three.frame) << "its memory and what is idle pass the bound";
        EXPECT_TRUE(f.d().reclaim());
        EXPECT_EQ(pool().freed, freed + 2);
        three = ask(3 * MiB);
        ASSERT_TRUE(three.frame) << three.what;
        three.frame->release();
        three = {};
        EXPECT_TRUE(f.d().reclaim());
    }
}

// A picture made of two frames: the first is held until the second is there, so its memory is not another's to wait for. A
// frame that says nothing of it, or a third one's memory, waits as before; and the bound is what it was.
TEST(FramePool, FramesOfOnePictureRunTogetherPastTheLoweredBound) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    const Unsaid unsaid;
    const auto ask = [&](uint64_t bytes, std::vector<std::shared_ptr<Frame>> beside) {
        Reservation r;
        r.scratch = bytes, r.beside = std::move(beside);
        return f.d().admit(f.d().frameBudget(), r);
    };
    Admission first = ask(8 * MiB, {});
    ASSERT_TRUE(first.frame) << first.what;
    f.t->memoryBudget(4 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    ASSERT_EQ(f.t->framePool().bound, 4 * MiB);
    EXPECT_TRUE(ask(8 * MiB, {}).refused.waits());
    EXPECT_TRUE(ask(1 * MiB, {}).refused.waits());
    Admission second = ask(8 * MiB, {first.frame, first.frame, nullptr});
    ASSERT_TRUE(second.frame) << second.what;
    EXPECT_EQ(f.t->framePool().bound, 4 * MiB);
    // Of three frames a picture holds two: the other's memory it waits for.
    EXPECT_TRUE(ask(8 * MiB, {first.frame}).refused.waits());
    second.frame->release();
    second = {};
    EXPECT_TRUE(f.d().reclaim());
    second = ask(8 * MiB, {first.frame});
    EXPECT_TRUE(second.frame) << second.what;
    // The limit is the owner's: past it they wait, however they are held.
    EXPECT_TRUE(ask(56 * MiB, {first.frame, second.frame}).refused.waits());
    first.frame->release(), second.frame->release();
}

// What other frames have counts against the bound whatever the request needs made: one that would reuse idle memory
// alone still waits where a frame in flight has grown past it.
TEST(FramePool, AFrameThatWouldReuseIdleMemoryIsHeldToTheLoweredBoundToo) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    const Unsaid unsaid;
    auto open = f.admit(8 * MiB);
    f.admit(16 * MiB)->release();
    f.t->memoryBudget(16 * MiB);  // 24 MiB are held
    EXPECT_TRUE(f.d().reclaim());
    ASSERT_EQ(f.t->framePool().bound, 16 * MiB);
    f.admit(8 * MiB)->release();
    ASSERT_EQ(f.t->framePool().idleBytes, 8 * MiB);
    EXPECT_EQ(open->grow(1, 10 * MiB, {}), Grow::Granted);
    Builder b;
    b.compute({{b.scratch(10 * MiB, 1), W, kStageCompute}});
    const auto rec = f.record(open, b.build());
    ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    ASSERT_EQ(f.t->framePool().idleBytes, 8 * MiB);
    Reservation r;
    r.scratch = 8 * MiB;
    const Admission again = f.d().admit(f.d().frameBudget(), r);
    EXPECT_FALSE(again.frame) << "it reused idle memory past the bound";
    EXPECT_TRUE(again.refused.waits()) << again.what;
    f.submitAll(rec);
    f.t->completeAll();
}

// The budget is one heap's: memory of the host's, which stream regions are on a discrete GPU, is neither counted for it
// nor freed for it, and no frame waits for having some.
TEST(FramePool, TheSystemsBudgetCountsItsOwnHeapsMemory) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    const Unsaid unsaid;
    auto open = f.admit(8 * MiB, 4 * MiB);
    f.admit(8 * MiB, 8 * MiB)->release();  // its two chunks idle
    ASSERT_EQ(f.t->framePool().idleBytes, 16 * MiB);
    ASSERT_EQ(f.t->budgetedBytes() + 12 * MiB, f.t->liveBytes());
    f.t->memoryBudget(8 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.t->framePool().idleBytes, 8 * MiB) << "the stream chunk went for a heap it is not of";
    EXPECT_EQ(f.t->framePool().bound, 8 * MiB);
    Reservation r;
    r.stream = 16 * MiB;
    EXPECT_TRUE(f.d().admit(f.d().frameBudget(), r).frame) << "a frame of the host's memory alone was held back";
    r.scratch = 1 * MiB;
    EXPECT_FALSE(f.d().admit(f.d().frameBudget(), r).frame);
}

// Two steps at once, one's reading of the budget older than the other's frees: it is not acted on, or what the other
// gave back would be taken again.
TEST(FramePool, AReadingOfTheBudgetOlderThanAnotherStepsFreesIsNotActedOn) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    const Unsaid unsaid;
    auto open = f.admit(8 * MiB);
    std::vector<std::shared_ptr<Frame>> two{f.admit(8 * MiB), f.admit(8 * MiB)};
    for (auto& fr : two) fr->release();
    two.clear();
    f.t->memoryBudget(16 * MiB);  // 24 MiB are held
    f.t->onMemoryBudgetRead([&] {
        std::thread([&] {
            EXPECT_TRUE(f.d().reclaim());
            EXPECT_EQ(f.t->framePool().bound, 16 * MiB);
            f.admit(8 * MiB)->release();
        }).join();
    });
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.t->framePool().idleBytes, 8 * MiB) << "idle memory went twice for one shortage";
    EXPECT_EQ(f.t->framePool().bound, 16 * MiB) << "the room was taken twice";
    EXPECT_TRUE(f.d().reclaim());  // and read again
    EXPECT_EQ(f.t->framePool().idleBytes, 8 * MiB);
    EXPECT_EQ(f.t->framePool().bound, 16 * MiB);
}

// The device's own thread follows a lowered bound back up with nothing else to do: it reads the budget again each
// second while the bound is lowered, and never while it is not.
TEST(FramePool, TheReclaimThreadReadsTheSystemsBudgetAgainWhileItsBoundIsLowered) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    std::atomic<int> called{0};
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    const auto runs = [&] { return detail::coreOf(f.d()).reclaimStats().runs; };
    const Unsaid unsaid;
    auto open = f.admit(8 * MiB);
    ASSERT_TRUE(open);
    f.t->memoryBudget(1024 * MiB);
    const uint64_t before = runs();
    std::this_thread::sleep_for(std::chrono::milliseconds(1300));
    EXPECT_EQ(runs(), before) << "steps with nothing to do";
    f.t->memoryBudget(7 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    ASSERT_EQ(f.t->framePool().bound, 7 * MiB);
    Reservation r;
    r.scratch = 8 * MiB;
    const Admission waiting = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(waiting.frame);
    f.d().frameBudget().whenRoom(waiting.refused.ticket(), [&] { ++called; });
    f.t->memoryBudget(1024 * MiB);
    EXPECT_TRUE(within10s([&] { return called.load() != 0; })) << "the room came back and no one looked";
    EXPECT_EQ(f.t->framePool().bound, 64 * MiB);
}

// A device opened on a card that others fill gets the limits of one opened on an empty card, and its frame pool a bound:
// the share of what the system leaves that its limit is of the whole. Both move with the readings, none is for good.
TEST(FramePool, ADeviceOpenedOnAFullCardHasAnEmptyOnesLimitsAndABoundThatLifts) {
    const DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
    const uint64_t heap = facts.limits.memoryBudget;
    DeviceOptions o;
    o.reclaimThread = false;
    for (bool thread : {false, true}) {
        SCOPED_TRACE(thread ? "the reclaim thread reads" : "the owner's steps read");
        o.reclaimThread = thread;
        std::atomic<int> called{0};  // before the device, whose end calls a waiter still registered
        const auto empty = TraceDevice::create(DeviceClass::VulkanCore, facts, o);
        const Unsaid unsaid;
        const auto t = TraceDevice::create(DeviceClass::VulkanCore, facts, o, 68 * MiB);
        Device& d = t->device();
        Budget* const mine[] = {&d.residentBudget(), &d.derivedBudget(), &d.frameBudget(), &d.surfaceBudget()};
        Budget* const theirs[] = {&empty->device().residentBudget(), &empty->device().derivedBudget(),
                                  &empty->device().frameBudget(), &empty->device().surfaceBudget()};
        for (int i = 0; i < 4; ++i) EXPECT_EQ(mine[i]->limit(), theirs[i]->limit()) << mine[i]->name();
        EXPECT_EQ(t->framePool().bound, 34 * MiB) << "no reading before the first frame";
        EXPECT_EQ(empty->framePool().bound, heap / 2);
        const auto ask = [&](uint64_t bytes) {
            Reservation r;
            r.scratch = bytes;
            return d.admit(d.frameBudget(), r);
        };
        const Admission one = ask(24 * MiB);
        ASSERT_TRUE(one.frame) << one.what;
        // Past the bound beside the first, within the limit: a wait, which the reading's rise ends with nothing else.
        const Admission two = ask(100 * MiB);
        ASSERT_FALSE(two.frame) << "admitted past what the system leaves";
        ASSERT_TRUE(two.refused.waits()) << two.what;
        EXPECT_EQ(two.refused.obstacle(), RoomObstacle::Bound);
        ASSERT_TRUE(d.frameBudget().whenRoom(two.refused.ticket(), [&] { ++called; }));
        EXPECT_FALSE(called.load());
        const Admission never = ask(d.frameBudget().limit() + 1);
        EXPECT_TRUE(never.refused.never()) << "a frame larger than the limit";
        t->memoryBudget(heap - heap / 40);  // an empty card's: the driver keeps some
        if (thread) EXPECT_TRUE(within10s([&] { return called.load() != 0; })) << "the memory came back and no one looked";
        else EXPECT_TRUE(d.reclaim());
        EXPECT_EQ(called.load(), 1);
        EXPECT_EQ(t->framePool().bound, heap / 2);
        const Admission again = ask(100 * MiB);
        ASSERT_TRUE(again.frame) << again.what;
        one.frame->release(), again.frame->release();
    }
}

// The bound is a share of each reading, not all of it: on a partly full card the frames in flight together are held to
// a half of what there is, as they were when the limit was that half.
TEST(FramePool, FramesOnAPartlyFullCardShareTheHalfOfWhatItHasThatTheirLimitIsOfAll) {
    const DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
    const uint64_t heap = facts.limits.memoryBudget, half = heap / 16;
    DeviceOptions o;
    o.reclaimThread = false;
    int called = 0;
    const Unsaid unsaid;
    const auto t = TraceDevice::create(DeviceClass::VulkanCore, facts, o, heap / 8);
    Device& d = t->device();
    const auto ask = [&](uint64_t bytes) {
        Reservation r;
        r.scratch = bytes;
        return d.admit(d.frameBudget(), r);
    };
    EXPECT_EQ(t->framePool().bound, half);
    const Admission one = ask(half / 2), two = ask(half / 2);
    ASSERT_TRUE(one.frame && two.frame) << two.what;
    const Admission three = ask(half / 2);
    ASSERT_FALSE(three.frame) << "frames took what is the other budgets'";
    ASSERT_TRUE(three.refused.waits()) << three.what;
    ASSERT_TRUE(d.frameBudget().whenRoom(three.refused.ticket(), [&] { ++called; }));
    // Half the heap: a share of it, up, and down again when others take some back.
    t->memoryBudget(heap / 2);
    EXPECT_TRUE(d.reclaim());
    EXPECT_EQ(t->framePool().bound, heap / 4);
    EXPECT_EQ(called, 1);
    t->memoryBudget(heap / 4);
    EXPECT_TRUE(d.reclaim());
    EXPECT_EQ(t->framePool().bound, half * 2);
    // An owner that empties the pool by its limit, as the daemon does, does not lose the bound with it.
    const uint64_t limit = d.frameBudget().limit();
    d.frameBudget().setLimit(1);
    EXPECT_TRUE(d.reclaim());
    d.frameBudget().setLimit(limit);
    EXPECT_EQ(t->framePool().bound, half * 2);
    t->memoryBudget(heap);
    EXPECT_TRUE(d.reclaim());
    EXPECT_EQ(t->framePool().bound, limit);
    // From then the other way too, with a frame in flight.
    t->memoryBudget(heap / 8);
    EXPECT_TRUE(d.reclaim());
    EXPECT_EQ(t->framePool().bound, half);
    one.frame->release(), two.frame->release();
}

// A limit an owner set is its owner's: a reading that leaves less than it, and no less than is held, moves nothing.
TEST(FramePool, AnOwnersFrameLimitIsNotSharedWithTheReading) {
    DeviceOptions o;
    o.reclaimThread = false;
    o.budgets.frame = 256 * MiB;
    const auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o, 68 * MiB);
    EXPECT_EQ(t->device().frameBudget().limit(), 256 * MiB);
    EXPECT_EQ(t->framePool().bound, 256 * MiB);
    EXPECT_TRUE(t->device().reclaim());
    EXPECT_EQ(t->framePool().bound, 256 * MiB);
}

// On a full card the resident and derived limits are larger than what is free, so it is the device that refuses: within
// its limit an allocation waits on the device, as it does on any card, and never answers that no budget could hold it.
TEST(Device, AFullCardsRefusalWithinTheLimitIsTheDevices) {
    DeviceOptions o;
    o.reclaimThread = false;
    const Unsaid unsaid;
    const auto t = TraceDevice::create(DeviceClass::VulkanCore, trace::factsFor(DeviceClass::VulkanCore), o, 68 * MiB);
    Device& d = t->device();
    t->capMemory(68 * MiB);
    const auto held = d.allocate(d.residentBudget(), 40 * MiB, "held");
    ASSERT_EQ(held->state(), RangeState::Allocated) << held->refusal();
    const auto r = d.allocate(d.residentBudget(), 100 * MiB, "mesh");
    ASSERT_EQ(r->state(), RangeState::Refused);
    EXPECT_TRUE(r->refused().waits()) << r->refusal();
    EXPECT_EQ(r->refused().obstacle(), RoomObstacle::Device);
    const auto p = d.product(d.derivedBudget(), {{SlotKind::Bytes, 100 * MiB, {}, "p"}}, "p");
    ASSERT_EQ(p->state(), ProductState::Refused);
    EXPECT_TRUE(p->refused().waits()) << p->refusal();
    EXPECT_EQ(p->refused().obstacle(), RoomObstacle::Device);
    const auto never = d.allocate(d.residentBudget(), d.residentBudget().limit() + 1, "larger");
    EXPECT_TRUE(never->refused().never()) << never->refusal();
    t->capMemory(~uint64_t(0));
}

// Device::reclaim gives back what was let go and what a need sent to its free. A wait on another budget gains nothing
// from the frame pool, so the call an owner makes for it takes nothing from the pool.
TEST(FramePool, AReclaimForAWaitOnAnotherBudgetKeepsTheFramePool) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    for (int i = 0; i < 8; ++i) frameOf(f, 4 * MiB);
    f.t->completeAll();
    ASSERT_EQ(f.t->framePool().idleBytes, 32 * MiB);
    Budget& derived = f.d().derivedBudget();  // 64 KiB
    auto held = f.d().product(derived, {{SlotKind::Bytes, 48 * KiB, {}, "a"}}, "held");
    ASSERT_EQ(held->state(), ProductState::Empty) << held->refusal();
    auto refused = f.d().product(derived, {{SlotKind::Bytes, 32 * KiB, {}, "a"}}, "refused");
    ASSERT_EQ(refused->state(), ProductState::Refused);
    ASSERT_EQ(refused->refused().ticket().obstacle(), RoomObstacle::Budget);
    int calls = 0;
    derived.whenRoom(refused->refused().ticket(), [&] { ++calls; });
    const Reclaimed idle = f.d().reclaim();
    ASSERT_TRUE(idle);
    EXPECT_EQ(idle.freed(), 0u) << "a wait on the derived budget cost the frame pool its chunks";
    EXPECT_EQ(calls, 0);
    held.reset();  // the wait's own event: its credit
    EXPECT_EQ(calls, 1);
    const Reclaimed dropped = f.d().reclaim();
    ASSERT_TRUE(dropped);
    EXPECT_EQ(dropped.keptBytes, 48 * KiB);
    EXPECT_EQ(dropped.freed(), 48 * KiB) << "more than what was let go";
    EXPECT_EQ(f.t->framePool().freed, 0u);
    EXPECT_EQ(f.t->framePool().idleBytes, 32 * MiB);
}

// A batch on a device with nothing in flight frees its shortfall and no more: it is a need, not the idle time passing.
TEST(FramePool, ABatchOnAnIdleDeviceFreesOnlyItsShortfall) {
    DeviceOptions o;
    o.budgets.frame = 40 * MiB;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    for (int i = 0; i < 8; ++i) frameOf(f, 4 * MiB);
    f.t->completeAll();
    ASSERT_EQ(f.t->framePool().idleBytes, 32 * MiB);
    Reservation r;
    r.scratch = 16 * MiB, r.noLoan = true;
    const Admission a = f.d().admit(f.d().frameBudget(), r);
    ASSERT_FALSE(a.frame || a.refused.never()) << a.what;
    std::atomic<int> calls{0};
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++calls; });
    EXPECT_TRUE(within10s([&] { return calls.load() && f.t->framePool().freed >= 2; }))
        << "the batch's free did not call its waiter";
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    EXPECT_EQ(f.t->framePool().freed, 2u) << "8 MiB short: two chunks of 4 MiB";
    EXPECT_EQ(f.t->framePool().idleBytes, 24 * MiB);
    const Admission retry = f.d().admit(f.d().frameBudget(), r);
    ASSERT_TRUE(retry.frame) << retry.what;
    retry.frame->release();
}

// While a wait on the device stands, a reclaim leaves nothing idle anywhere, whatever the idle time and the floor: the
// frame loop judges a request the device cannot hold only once nothing idle is left (Outstanding), so memory kept
// beside the ticket would leave that request waiting for ever. The waiter does what the loop does: it asks again, with
// its lineage, each time its ticket is called. Everything here goes idle after the refusal's own pressure is spent. On
// a root nothing credits, the ticket stands and asks for it; on a root whose own memory went idle, the credit calls the
// ticket first, and the refusal of the retry asks. Either way the request ends as it must: never.
TEST(FramePool, AReclaimBesideADeviceTicketLeavesNothingIdleOnAnyRoot) {
    for (bool thread : {false, true})
        for (int on = 0; on < 4; ++on) {
            DeviceOptions o;
            o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = 64 * MiB;
            Fixture f(DeviceClass::VulkanCore, o, thread);
            Budget* const roots[4] = {&f.d().surfaceBudget(), &f.d().frameBudget(), &f.d().derivedBudget(),
                                      &f.d().residentBudget()};
            Budget& root = *roots[on];
            SCOPED_TRACE(std::string(thread ? "reclaim thread" : "the owner's calls alone") + ", a ticket on '" +
                         root.name() + "'");
            std::vector<std::shared_ptr<Frame>> holders;
            for (int k = 1; k < 4; ++k) {
                Reservation r;
                r.scratch = (k == 1 ? 24 : 1) * MiB, r.textures = (k == 1 ? 2 : 0) * MiB;  // past the floor, and under
                Admission a = f.d().admit(*roots[k], r);
                ASSERT_TRUE(a.frame) << a.what;
                holders.push_back(a.frame);
            }
            auto staged = f.d().allocate(f.d().residentBudget(), 4 * KiB, "staged");
            ASSERT_TRUE(f.d().stage(staged)->commit());
            f.d().flushUploads();  // in flight: its staging is not idle yet
            auto range = f.d().allocate(f.d().residentBudget(), 8 * KiB, "kept");
            ASSERT_EQ(range->state(), RangeState::Allocated);
            f.t->capMemory(f.t->liveBytes());
            std::atomic<int> calls{0};
            Refusal last;
            const auto ask = [&](Lineage lineage) {
                auto p = f.d().product(root, {{SlotKind::Bytes, 32 * MiB, {}, "p"}}, "p", lineage);
                EXPECT_EQ(p->state(), ProductState::Refused);
                last = p->refused();
                if (last.waits()) root.whenRoom(last.ticket(), [&] { ++calls; });
            };
            // Asks again for each call so far, as the loop does on its Room event. Answers whether the wait is over.
            int answered = 0;
            const auto retry = [&] {
                while (last.waits() && answered < calls.load()) ++answered, ask(last.lineage());
                return !last.waits();
            };
            ask({});
            ASSERT_FALSE(retry()) << "nothing has come back yet, and everything still can";
            ASSERT_EQ(last.ticket().obstacle(), RoomObstacle::Device);
            ASSERT_TRUE(f.d().reclaim());  // the refusals' pressure, spent: nothing is idle yet
            ASSERT_FALSE(retry());
            range.reset();  // a frame is in flight: kept for reuse
            f.t->completeAll();
            staged.reset();
            for (auto& h : holders) h->release();
            holders.clear();
            if (!thread) {
                const Outstanding before = f.d().outstanding();
                EXPECT_EQ(before.idleBytes, 28 * MiB) << "three roots' chunks";
                EXPECT_GT(before.spareRanges, 0u);
            }
            EXPECT_TRUE(within10s([&] {
                if (!thread) EXPECT_TRUE(f.d().reclaim());
                return retry();
            })) << "a request the device can never hold still waits";
            EXPECT_TRUE(last.never());
            const Outstanding n = f.d().outstanding();
            EXPECT_EQ(n.idleBytes, 0u);
            EXPECT_EQ(n.stagingBytes, 0u);
            EXPECT_EQ(n.spareRanges, 0u);
            EXPECT_EQ(n.spareBytes, 0u);
        }
}

// A plain range let go with a frame in flight is kept for the next of its size, unless a wait on the device stands:
// then it goes to its free, which calls the ticket, whichever root the ticket is on. One kept before the wait began is
// freed for it too.
TEST(FramePool, ARangeLetGoUnderADeviceWaitIsFreedAndCallsIt) {
    for (bool sameRoot : {false, true})
        for (bool before : {false, true}) {
            SCOPED_TRACE(std::string(sameRoot ? "the range's root" : "another root") +
                         (before ? ", let go before the wait" : ", let go under the wait"));
            DeviceOptions o;
            o.budgets.frame = o.budgets.resident = o.budgets.derived = 1 * MiB;
            Fixture f(DeviceClass::VulkanCore, o);
            Budget& root = sameRoot ? f.d().residentBudget() : f.d().derivedBudget();
            auto open = f.admit(4 * KiB);
            auto range = f.d().allocate(f.d().residentBudget(), 64 * KiB, "range");
            ASSERT_EQ(range->state(), RangeState::Allocated);
            f.t->capMemory(f.t->liveBytes());
            if (before) {
                range.reset();
                EXPECT_EQ(f.d().outstanding().spareRanges, 1u) << "no wait stands: kept for reuse";
            }
            Refusal last;
            int calls = 0;
            const auto ask = [&](Lineage lineage) {
                auto p = f.d().product(root, {{SlotKind::Bytes, 128 * KiB, {}, "p"}}, "p", lineage);
                last = p->refused();
                if (last.waits()) root.whenRoom(last.ticket(), [&] { ++calls; });
            };
            ask({});  // its cohort's refusal, called once by the recovery; the retry's stands
            ASSERT_EQ(calls, 1);
            ask(last.lineage());
            ASSERT_TRUE(last.waits());
            ASSERT_EQ(last.ticket().obstacle(), RoomObstacle::Device);
            ASSERT_EQ(calls, 1);
            if (!before) {
                range.reset();
                const Outstanding n = f.d().outstanding();
                EXPECT_EQ(n.spareRanges, 0u) << "kept beside a wait on the device";
                EXPECT_EQ(n.pendingFrees, 1u);
            }
            ASSERT_TRUE(f.d().reclaim());
            EXPECT_EQ(calls, 2) << "the range's return did not call the ticket";
            const Outstanding n = f.d().outstanding();
            EXPECT_EQ(n.idleBytes + n.stagingBytes + n.spareRanges + n.pendingFrees, 0u);
            open->release();
        }
}

// The frame loop's self-unwind, with the lent chunk past the 16 MiB floor. A unit is lent the pool's one larger chunk,
// its sibling waits at the bound, and the owner releases the unit and reclaims. Nothing asks for the chunk then, so it
// stays; the replay, which takes no loan, is refused, and that refusal is the need that frees it, by the reclaim
// thread or, without one, by the owner's next reclaim.
TEST(FramePool, AnUnwoundLoansChunkIsFreedForTheReplayThatTakesNone) {
    for (bool thread : {false, true}) {
        SCOPED_TRACE(thread ? "reclaim thread" : "the owner's calls alone");
        DeviceOptions o;
        o.budgets.frame = 32 * MiB;
        Fixture f(DeviceClass::VulkanCore, o, thread);
        ASSERT_NE(frameOf(f, 32 * MiB), 0u);
        f.t->completeAll();
        Reservation unit;
        unit.scratch = 1 * MiB;
        Admission lent = f.d().admit(f.d().frameBudget(), unit);
        ASSERT_TRUE(lent.frame) << lent.what;
        ASSERT_EQ(lent.frame->held(), 32 * MiB) << "the unit was to be lent the larger chunk";
        const Admission sibling = f.d().admit(f.d().frameBudget(), unit);
        ASSERT_TRUE(sibling.refused.waits()) << sibling.what;
        lent.frame->release();
        lent.frame.reset();
        const Reclaimed unwound = f.d().reclaim();
        ASSERT_TRUE(unwound);
        EXPECT_EQ(unwound.freed(), 0u) << "no need asked for the chunk";
        EXPECT_EQ(f.t->framePool().idleBytes, 32 * MiB);
        Reservation cold = unit;
        cold.noLoan = true;
        const Admission replay = f.d().admit(f.d().frameBudget(), cold);
        ASSERT_TRUE(replay.refused.waits()) << replay.what;
        std::atomic<int> calls{0};
        f.d().frameBudget().whenRoom(replay.refused.ticket(), [&] { ++calls; });
        if (!thread) {
            const Reclaimed freed = f.d().reclaim();
            ASSERT_TRUE(freed);
            EXPECT_EQ(freed.frameBytes[size_t(FrameKind::Scratch)], 32 * MiB);
        }
        EXPECT_TRUE(within10s([&] { return calls.load() >= 1; })) << "the replay's need freed nothing";
        const Admission first = f.d().admit(f.d().frameBudget(), cold), second = f.d().admit(f.d().frameBudget(), unit);
        EXPECT_TRUE(first.frame) << first.what;
        EXPECT_TRUE(second.frame) << second.what;
        if (first.frame) first.frame->release();
        if (second.frame) second.frame->release();
    }
}

// The device refusing a frame's chunk: nothing is freed on the admitting thread; the admission waits, the reclaim
// step frees the idle chunks under the pressure it marked (counted), and the retried admission is served.
TEST(FramePool, ADeviceRefusalIsAWaitAndTheReclaimStepFreesTheIdleChunks) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    frameOf(f, 6 * MiB);
    f.t->completeAll();
    EXPECT_EQ(f.t->framePool().idleBytes, 6 * MiB);
    // Memory shared with others: room for 8 MiB of the device's in all.
    f.t->capMemory(8 * MiB);
    Reservation r;
    r.scratch = 1 * MiB, r.readback = 4 * MiB;
    Admission a = f.d().admit(f.d().frameBudget(), r);
    EXPECT_FALSE(a.frame);
    EXPECT_FALSE(a.refused.never());
    EXPECT_NE(a.what.find("the device refused"), std::string::npos) << a.what;
    EXPECT_EQ(f.t->framePool().freed, 0u);
    bool room = false;
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { room = true; });
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_TRUE(room) << "the reclaim step's frees wake the waiter";
    EXPECT_GE(detail::coreOf(f.d()).reclaimStats().pressureFrees, 1u);
    a = f.d().admit(f.d().frameBudget(), r);
    EXPECT_TRUE(a.frame) << a.what;
    a.frame->release();
    // A frame the device cannot hold whatever is freed: it waits, and its chunks stay the pool's.
    r.readback = 8 * MiB;
    a = f.d().admit(f.d().frameBudget(), r);
    EXPECT_FALSE(a.frame);
    EXPECT_NE(a.what.find("the device refused"), std::string::npos) << a.what;
    EXPECT_EQ(f.t->liveBytes(), f.t->framePool().bytes);
}

// Every allocation the device refuses (a resident range, a product's memory), as a frame's chunk: refused, with
// pressure marked; the reclaim step frees the idle chunks, and the retry is served (ruling 5: this replaces the
// free-on-refusal on the allocating thread).
TEST(FramePool, AResidentRangeAndAProductRefusedByTheDeviceAreServedAfterTheReclaimStep) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB, o.budgets.resident = 64 * MiB, o.budgets.derived = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    frameOf(f, 6 * MiB);
    frameOf(f, 3 * MiB);
    f.t->completeAll();
    ASSERT_EQ(f.t->framePool().idleBytes, 9 * MiB);
    // The device holds nothing more than these.
    f.t->capMemory(f.t->liveBytes());
    auto range = f.d().allocate(f.d().residentBudget(), 4 * MiB, "range");
    EXPECT_EQ(range->state(), RangeState::Refused);
    EXPECT_EQ(f.t->framePool().idleChunks, 2u) << "nothing freed on the allocating thread";
    bool room = false;
    f.d().residentBudget().whenRoom(range->refused().ticket(), [&] { room = true; });
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_TRUE(room);
    EXPECT_EQ(f.t->framePool().idleChunks, 0u);
    range = f.d().allocate(f.d().residentBudget(), 4 * MiB, "range");
    EXPECT_NE(range->state(), RangeState::Refused);
    auto staged = f.d().stage(range);
    ASSERT_TRUE(staged);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 1 * MiB, {}, "component"}}, "product");
    EXPECT_EQ(p->state(), ProductState::Empty);
    // Nothing idle is left: a refusal now is the device's.
    auto big = f.d().allocate(f.d().residentBudget(), 32 * MiB, "too big");
    EXPECT_EQ(big->state(), RangeState::Refused);
}

// A free the backend answers with a serial (its own queued work still names what it was asked to free: Vulkan's image
// initialisation at the head of a submission that does not hold the image) is no free. The memory stays on the retire
// list, no room is reported for it, and the device's refusal meanwhile is a wait, not a refusal for good: the memory
// can come back. Once that serial is delivered the reclaim step frees it, and the retry is served.
TEST(FramePool, MemoryTheBackendStillHoldsIsMemoryThatCanComeBack) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB, o.budgets.resident = 64 * MiB, o.budgets.derived = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 2 * MiB, {}, "component"}}, "held");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    // A submission in flight on a frame of another root: the backend's queued work that names the product's memory.
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto fr = f.admit();
    auto r = f.record(fr, g);
    const Serial s = f.submitAll(r);
    ASSERT_NE(s, 0u);
    fr->release();
    f.t->holdFrees(s);
    p.reset();  // a frame is in flight: to the retire list
    f.t->capMemory(f.t->liveBytes());  // the device holds nothing more than this
    Budget& derived = f.d().derivedBudget();
    Reservation want;
    want.scratch = 1 * MiB;
    Admission a = f.d().admit(derived, want);
    ASSERT_FALSE(a.frame);
    EXPECT_FALSE(a.refused.never()) << a.what;
    const uint64_t marks = detail::roomMarks(f.d(), derived);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_GE(f.t->heldFrees(), 1u) << "the reclaim step did not ask the backend to free it";
    EXPECT_EQ(detail::roomMarks(f.d(), derived), marks) << "room reported for memory the backend still holds";
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().retired, 1u) << "memory the backend still holds left the retire list";
    a = f.d().admit(derived, want);
    EXPECT_FALSE(a.frame);
    EXPECT_FALSE(a.refused.never()) << "memory a submission still holds was not counted as able to come back: " << a.what;
    ASSERT_TRUE(f.t->complete(s));
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_GT(detail::roomMarks(f.d(), derived), marks);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().retired, 0u);
    a = f.d().admit(derived, want);
    EXPECT_TRUE(a.frame) << a.what;
    if (a.frame) a.frame->release();
}

// An admission whose new chunk the device refuses, while room came back meanwhile (a frame released as the chunk was
// asked for outside the lock), answers wait with the epoch it was decided at, not never: its waiter is called at once.
TEST(FramePool, RoomThatCameBackWhileAChunkWasRefusedIsNotMissed) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    auto fr = f.admit(8 * KiB);
    ASSERT_TRUE(fr);
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission got;
    std::thread admitter([&] {
        Reservation r;
        r.scratch = 16 * KiB;  // no chunk of this size: the pool grows, outside the lock
        got = f.d().admit(f.d().frameBudget(), r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    if (parked) {
        f.t->refuseAllocationsAfter(0);
        fr->release();  // room comes back while the growth is outside the lock
        fr.reset();
    }
    core.releasePark(detail::Core::ParkPoint::Growth);
    admitter.join();
    ASSERT_TRUE(parked) << "the admission did not grow the pool";
    ASSERT_FALSE(got.frame);
    EXPECT_FALSE(got.refused.never()) << "room came back during the refused growth, and the answer was never: " << got.what;
    bool called = false;
    f.d().frameBudget().whenRoom(got.refused.ticket(), [&] { called = true; });
    EXPECT_TRUE(called) << "the room that came back during the refused growth was missed";
    f.t->refuseAllocationsAfter(~uint64_t(0));
}

// A free the backend held comes due when its submission is delivered: the reclaim thread frees it then, though
// frames are still in flight (no idle point), and a waiter for room is called. Before, a due held free waited for
// the next idle point.
TEST(FramePool, AHeldFreeComesDueAndIsFreedWhileFramesAreInFlight) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB, o.budgets.resident = 64 * MiB, o.budgets.derived = 64 * MiB;
    o.reclaimIdleMs = 60'000;  // no idle step inside the case: only a due held free can wake the step
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 2 * MiB, {}, "component"}}, "held");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto f1 = f.admit();
    const Serial s1 = f.submitAll(f.record(f1, g));
    auto f2 = f.admit();
    const Serial s2 = f.submitAll(f.record(f2, g));  // stays in flight to the end: no idle point
    ASSERT_TRUE(s1 && s2);
    f1->release(), f2->release();
    f1.reset(), f2.reset();
    f.t->holdFrees(s1);
    p.reset();  // frames are in flight: to the retire list
    f.t->capMemory(f.t->liveBytes());
    Budget& derived = f.d().derivedBudget();
    Reservation want;
    want.scratch = 1 * MiB;
    const uint64_t runs = detail::coreOf(f.d()).reclaimStats().runs;
    Admission a = f.d().admit(derived, want);  // the device refuses: pressure, and the step asks the backend
    ASSERT_FALSE(a.frame);
    ASSERT_FALSE(a.refused.never()) << a.what;
    // The first device refusal under no pressure is its cohort's: the recovery calls it once (nothing was being made
    // or pending). Its retry, gated, is the wait the due held free answers.
    int recovery = 0;
    derived.whenRoom(a.refused.ticket(), [&] { ++recovery; });
    EXPECT_EQ(recovery, 1) << "the first refusal's recovery did not call it once";
    a = f.d().admit(derived, want);
    ASSERT_FALSE(a.frame);
    ASSERT_FALSE(a.refused.never()) << a.what;
    std::atomic<bool> room{false};
    derived.whenRoom(a.refused.ticket(), [&] { room = true; });
    auto waitFor = [](auto pred) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!pred() && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return pred();
    };
    ASSERT_TRUE(waitFor([&] { return detail::coreOf(f.d()).reclaimStats().runs > runs && f.t->heldFrees() >= 1; }))
        << "the reclaim thread did not ask the backend to free it";
    ASSERT_FALSE(room.load()) << "room reported for memory the backend still holds";
    ASSERT_EQ(detail::coreOf(f.d()).reclaimStats().retired, 1u);
    ASSERT_TRUE(f.t->complete(s1));  // s2 is still in flight
    EXPECT_TRUE(waitFor([&] { return room.load(); })) << "a due held free waited for an idle point";
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().retired, 0u);
}

// Frame-local textures stay placed between frames: a slot's image is kept where it sits in its chunk and bound again by
// a later slot of the same place and description, told that its contents are dead (BackendImpl::reuseTexture), and two
// shapes that alternate in one chunk cost images, not memory. A kept image is undefined at its next use: under the
// poison mode its memory holds the pattern at binding, not what the other shape's image (sharing the range) or its own
// last frame left there.
TEST(FramePool, KeptImagesShareAChunkAndAreUndefinedAtTheirNextUse) {
    DeviceOptions o;
    o.poison = true, o.poisonPattern = 0xA5A5A5A5u;
    Fixture f(DeviceClass::VulkanCore, o);
    auto shape = [](Format fm, uint32_t w, uint32_t h) {
        Builder b;
        const uint32_t t = b.texture(kTexStorage | kTexSampled, fm, w, h);
        b.compute({{t, W, kStageCompute}});
        return b.build();
    };
    const PassGraph A = shape(Format::R32Uint, 32, 32), B = shape(Format::RGBA8Unorm, 16, 48);
    // One frame of `g` (the same reservation each time, so the same chunk): the first words of its texture at binding,
    // then the pass's write (the trace device's GPU is the test) of `word` over all of it.
    auto frame = [&](const PassGraph& g, uint32_t word) {
        auto fr = f.admit(0, 0, 0, 8 * KiB);
        auto r = f.record(fr, g);
        std::span<std::byte> bytes = f.t->bytes(*r, 0);
        uint32_t first = 0;
        if (bytes.size() >= 4) std::memcpy(&first, bytes.data(), 4);
        for (size_t i = 0; i + 4 <= bytes.size(); i += 4) std::memcpy(bytes.data() + i, &word, 4);
        EXPECT_NE(f.submitAll(r), 0u);
        f.t->completeAll();
        fr->release();
        return first;
    };
    EXPECT_EQ(frame(A, 0x11111111u), o.poisonPattern);
    EXPECT_EQ(frame(B, 0x22222222u), o.poisonPattern) << "B's image shares A's range: it starts from the pattern";
    const auto warm = f.t->textures();
    EXPECT_EQ(warm.made, 2u);
    EXPECT_EQ(f.t->framePool().chunks, 1u) << "both shapes' images sit in one chunk";
    for (uint32_t i = 0; i < 8; ++i) {
        EXPECT_EQ(frame(i % 2 ? B : A, 0x30000000u + i), o.poisonPattern)
            << "frame " << i << ": a kept image holds what the last frame left in its range";
    }
    const auto after = f.t->textures();
    EXPECT_EQ(after.made, warm.made) << "alternating shapes made images once warm";
    EXPECT_EQ(after.reused - warm.reused, 8u) << "each kept image bound again was told its contents are dead";
    EXPECT_EQ(after.live, 2u);
    EXPECT_EQ(f.t->framePool().chunks, 1u);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().keptImages, 2u);
    // The chunk's images go with it, at the reclaim step, before its memory.
    f.t->capMemory(0);
    {
        Reservation big;
        big.scratch = 32 * KiB;
        EXPECT_FALSE(f.d().admit(f.d().frameBudget(), big).frame);  // refused: pressure
    }
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.t->textures().live, 0u);
    EXPECT_EQ(f.t->framePool().chunks, 0u);
    EXPECT_EQ(detail::coreOf(f.d()).reclaimStats().keptImages, 0u);
}

TEST(FramePool, AnArenaOfAnotherKindIsChargedToTheBudget) {
    Fixture f(DeviceClass::VulkanCore, units(58));
    auto frame = f.admit(8 * kUnit);
    Builder b;
    b.compute({{b.scratch(1 * kUnit), W, kStageCompute}, {b.readback(2 * kUnit), W, kStageCompute}});
    auto r = f.record(frame, b.build());
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), 10 * kUnit);
    EXPECT_EQ(f.d().frameBudget().used(), 10 * kUnit);
    auto other = f.admit(48 * kUnit);  // the budget whole
    ASSERT_TRUE(other);
    Builder c;
    c.compute({{c.scratch(1 * kUnit), W, kStageCompute}, {c.texture(kTexStorage), W, kStageCompute}});
    auto r2 = f.d().record(frame, c.build());
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("grow it"), std::string::npos) << r2->refusal();
    f.submitAll(r);
    f.t->completeAll();
    frame->release();
    other->release();
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
    EXPECT_EQ(f.t->framePool().bytes, 10 * kUnit + 48 * kUnit);
}

// #504's held-chunk cases (FramePool.AnAdmissionsHeldChunksAreTrimmedOnceItEnds and
// FramePool.TheReclaimThreadTrimsAnEndedAdmissionsHeldChunks at main) in the whole-request commit, where an admission
// holds no idle chunk for a retry (its first case is FramePool.TheIdleTrimTakesNothingOfAnAdmissionBetweenItsMakes,
// above): what an admission undone between its makes leaves is freed without being asked. The two cases below: a
// 96 MiB frame root, the reclaim thread on, no idle delay and no reclaim called; a frame asks 32 MiB scratch and 64 MiB
// textures, and the root's limit is lowered to 32 MiB while its scratch chunk is made, so its textures make never
// starts and the call is undone. Its made chunk goes to its free (speculative, a rollback's), and the reclaim thread,
// woken by the retire, frees it: nothing is left idle or held. Whether the admission made its chunk outside the lock.
bool undoAnAdmissionBetweenItsMakes(Fixture& f) {
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Made);
    Admission got;
    std::thread admitter([&] {
        Reservation r;
        r.scratch = 32 * MiB, r.textures = 64 * MiB;
        got = f.d().admit(f.d().frameBudget(), r);
    });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Made, 5000);  // the scratch chunk made
    if (parked) f.d().frameBudget().setLimit(32 * MiB);  // below the pool before the textures make starts
    core.releasePark(detail::Core::ParkPoint::Made);
    admitter.join();
    EXPECT_FALSE(got.frame) << "the lowered limit was to undo the admission before its second make";
    return parked;
}

// The reclaim step that frees the undone admission's chunk, seen whole. A step takes a chunk off idle or the retire
// list under its first lock, frees it outside the lock, and counts it freed only under its second
// (DeviceImpl::reclaimStep), so the idle count, which reads 0 here throughout, says nothing of the step being done:
// both counts are waited for.
bool freedWithNoneIdle(const TraceDevice::FramePool& p) { return p.idleChunks == 0 && p.freed >= 1; }

// `pred` polled until it holds, bounded generously (the step follows the retire at once: no idle delay); whether it
// held.
template <class Pred>
bool pollFor(Pred pred) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!pred() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return pred();
}

// What the undone admission made is freed without being asked, waited for on both counts (as #536's
// TheReclaimThreadTrimsAnEndedAdmissionsHeldChunks at main now is).
TEST(FramePool, TheReclaimThreadFreesWhatAnAdmissionUndoneBetweenItsMakesLeaves) {
    DeviceOptions o;
    o.budgets.frame = 96 * MiB;
    o.reclaimIdleMs = 0;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    ASSERT_TRUE(undoAnAdmissionBetweenItsMakes(f)) << "the admission made no chunk outside the lock";
    ASSERT_EQ(f.t->framePool().made, 1u) << "the textures chunk was made after the cut";
    EXPECT_TRUE(pollFor([&] { return freedWithNoneIdle(f.t->framePool()); }))
        << "the reclaim thread did not free what the undone admission made";
    EXPECT_EQ(f.t->framePool().freed, 1u);
    EXPECT_EQ(f.t->framePool().idleChunks, 0u);
}

// #536's FramePool.TheReclaimThreadsTrimShowsNoIdleChunkBeforeItCountsItsFrees at main, in the undone admission: the
// gap the wait above covers, held open. The step that frees the chunk is parked after its free (ParkPoint::Freed),
// before its second lock: the device has the chunk's memory back, the idle count reads 0 and `freed` still 0, so a
// wait on the idle count alone would be done there; the wait on both is still waiting, and holds once the park ends.
// The fixture's first idle step is let finish before the park is armed, so the one step that parks is the free.
TEST(FramePool, TheReclaimThreadShowsNoIdleChunkBeforeItCountsAnUndoneAdmissionsFree) {
    DeviceOptions o;
    o.budgets.frame = 96 * MiB;
    o.reclaimIdleMs = 0;
    Fixture f(DeviceClass::VulkanCore, o, /*reclaimThread=*/true);
    auto& core = detail::coreOf(f.d());
    // The step at the device's first idle point, which finds nothing: after it the thread sleeps until there is work.
    ASSERT_TRUE(pollFor([&] { return core.reclaimStats().runs >= 1; })) << "the reclaim thread ran no first idle step";
    const uint64_t live = f.t->liveBytes();  // before the admission's make
    core.armPark(detail::Core::ParkPoint::Freed);
    const bool parked = undoAnAdmissionBetweenItsMakes(f);
    const bool held = parked && core.waitParked(detail::Core::ParkPoint::Freed, 5000);
    TraceDevice::FramePool inGap{};
    uint64_t liveInGap = 0;
    if (held) inGap = f.t->framePool(), liveInGap = f.t->liveBytes();
    core.releasePark(detail::Core::ParkPoint::Freed);
    ASSERT_TRUE(parked) << "the admission made no chunk outside the lock";
    ASSERT_TRUE(held) << "the reclaim thread's step did not reach its free";
    EXPECT_EQ(inGap.made, 1u);
    EXPECT_EQ(liveInGap, live) << "the step held is not the one that frees the chunk: its memory is still live";
    EXPECT_EQ(inGap.idleChunks, 0u);
    EXPECT_EQ(inGap.freed, 0u) << "the step counted its free before its second lock";
    EXPECT_FALSE(freedWithNoneIdle(inGap)) << "the wait on both counts was done in the gap";
    EXPECT_TRUE(pollFor([&] { return freedWithNoneIdle(f.t->framePool()); })) << "the step did not count its free";
    EXPECT_EQ(f.t->framePool().freed, 1u);
}

// ---- Refusal of memory: the dependent pass cannot be opened ---------------------------------------------------------

TEST(Refusal, ARefusedGrowthMakesTheDependentPassUnopenableAndTheRecordingRefusedAtOnce) {
    Fixture f;
    auto frame = f.admit(4 * KiB, 1 * KiB);
    Builder g;
    const uint32_t strips = g.stream(1 * KiB, 7), out = g.scratch();
    g.compute({{out, W, kStageCompute}});
    g.compute({{strips, R, kStageCompute}, {out, RW, kStageCompute}});
    // The CPU's estimate was too small: the region of key 7 is not handed out yet when the graph is recorded.
    auto r = f.d().record(frame, g.build());
    ASSERT_EQ(r->state(), RecordingState::Recording);
    PassEncoder* e = r->list(0)->compute(0);
    ASSERT_TRUE(e);
    e->end();
    // The strips outgrew the budget: the growth is refused, and so is the recording, at once, naming the slot.
    EXPECT_EQ(frame->grow(7, 1024 * KiB, {}), Grow::Refused);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("stream slot 0"), std::string::npos) << r->refusal();
    EXPECT_FALSE(r->list(0)->compute(1));
    bool done = false;
    r->onDone([&](const Completion&) { done = true; });
    EXPECT_TRUE(done) << "nothing was submitted: released at once";
}

TEST(Refusal, AStreamSlotWhoseRegionWasNeverHandedOutCannotBeRead) {
    Fixture f;
    auto frame = f.admit(4 * KiB, 1 * KiB);
    Builder g;
    const uint32_t strips = g.stream(256, 7), out = g.scratch();
    g.compute({{strips, R, kStageCompute}, {out, W, kStageCompute}});
    auto r = f.d().record(frame, g.build());
    EXPECT_FALSE(r->list(0)->compute(0));
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("never handed out"), std::string::npos) << r->refusal();
}

TEST(Refusal, ARefusedResidentAllocationYieldsNoAddressAndItsReaderIsRefusedAtOnce) {
    Fixture f;
    auto small = f.d().allocate(f.d().residentBudget(), 4 * KiB, "small");
    auto big = f.d().allocate(f.d().residentBudget(), 1024 * KiB, "big");
    EXPECT_EQ(small->state(), RangeState::Allocated);
    EXPECT_EQ(big->state(), RangeState::Refused);
    EXPECT_EQ(big->cpu(), nullptr);
    EXPECT_NE(big->refusal().find("budget 'resident'"), std::string::npos) << big->refusal();
    EXPECT_TRUE(small->publish());
    Builder g;
    const uint32_t out = g.scratch();
    g.compute({{out, W, kStageCompute}});
    auto r = f.d().record(f.admit(), g.build());
    EXPECT_TRUE(r->pin(small).ok());
    EXPECT_FALSE(r->pin(big).ok());
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("'big'"), std::string::npos) << r->refusal();
    EXPECT_FALSE(r->list(0)->compute(0)) << "no pass of it is opened";
}

TEST(Refusal, ARangeNotUploadedOrPublishedCannotBePinned) {
    Fixture f;
    auto range = f.d().allocate(f.d().residentBudget(), 1 * KiB, "mesh");
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.d().record(f.admit(), g.build());
    EXPECT_FALSE(r->pin(range).ok());
    EXPECT_EQ(r->state(), RecordingState::Refused);
}

// ---- Uploads --------------------------------------------------------------------------------------------------------

TEST(Uploads, AQueuedCopyPrecedesEverySegmentOfTheNextSubmissionAndFlushReturnsItsSerial) {
    Fixture f;
    auto range = f.d().allocate(f.d().residentBudget(), 1 * KiB, "mesh");
    auto staged = f.d().stage(range);
    ASSERT_EQ(staged->bytes().size(), 1 * KiB);
    EXPECT_TRUE(staged->commit());
    EXPECT_EQ(range->state(), RangeState::Uploading);
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), g.build());
    EXPECT_TRUE(r->pin(range).ok()) << "an Uploading range can be pinned";
    const Serial s = f.submitAll(r);
    auto rec = f.t->submission(s);
    ASSERT_TRUE(rec);
    ASSERT_EQ(rec->uploads.size(), 1u);
    ASSERT_FALSE(rec->head.empty());
    EXPECT_EQ(rec->head.front().kind, detail::Command::Upload) << "the copy is at the head";
    EXPECT_EQ(rec->head.back().kind, detail::Command::Barrier) << "then the dependency for every later reader";
    f.t->completeAll();
    EXPECT_EQ(range->state(), RangeState::Published);
    // With no frame after it: flushUploads.
    auto range2 = f.d().allocate(f.d().residentBudget(), 1 * KiB, "lut");
    auto staged2 = f.d().stage(range2);
    staged2->commit();
    const Serial fl = f.d().flushUploads();
    ASSERT_TRUE(f.t->submission(fl));
    EXPECT_EQ(f.t->submission(fl)->uploads.size(), 1u);
    f.t->complete(fl);
    EXPECT_EQ(range2->state(), RangeState::Published);
    // Nothing queued: a mark.
    const Serial m = f.d().flushUploads();
    EXPECT_EQ(f.d().finished(), m);
}

// A range retired while its copy is on the transfer queue: the copy failing still invalidates the reader that pinned it.
TEST(Uploads, ACopyThatFailsAfterItsRangeIsRetiredStillInvalidatesItsReader) {
    for (bool retire : {false, true}) {
        DeviceOptions o;
        o.transferQueue = true;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = 64 * KiB;
        DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
        facts.transferQueue = true;
        Fixture f;
        f.t = TraceDevice::create(DeviceClass::VulkanCore, facts, o);
        auto range = f.d().allocate(f.d().residentBudget(), 512, "lut");
        auto staged = f.d().stage(range);
        ASSERT_FALSE(staged->bytes().empty());
        ASSERT_TRUE(staged->commit());
        const auto copy = f.t->pending();
        ASSERT_EQ(copy.size(), 1u) << "the copy is on the transfer queue at once";
        Builder g;
        g.compute({{g.scratch(), W, kStageCompute}});
        auto r = f.record(f.admit(), g.build());
        ASSERT_TRUE(r->pin(range).ok());
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u);
        if (retire) range->retire();
        Completion c;
        f.d().onComplete(s, [&](const Completion& x) { c = x; });
        f.t->complete(copy[0], true, "fault");
        f.t->completeAll();
        EXPECT_EQ(c.outcome, Outcome::Invalidated) << retire;
    }
}

// A range a segment read while it was Uploading is held by that segment only until the segment settles: retired by its
// owner afterwards, it goes back to its budget at once, though the recording's handle is still held.
TEST(Uploads, ARetiredRangeASettledSegmentReadWhileUploadingIsNotHeldByTheRecording) {
    Fixture f;
    Budget& resident = f.d().residentBudget();
    auto range = f.d().allocate(resident, 512, "lut");
    auto staged = f.d().stage(range);
    ASSERT_FALSE(staged->bytes().empty());
    ASSERT_TRUE(staged->commit());
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), g.build());
    ASSERT_TRUE(r->pin(range).ok());
    const Serial s = f.submitAll(r);
    ASSERT_NE(s, 0u);
    f.t->completeAll();
    ASSERT_EQ(f.d().wait(s).outcome, Outcome::Completed);
    ASSERT_EQ(r->state(), RecordingState::Done);
    EXPECT_EQ(resident.used(), 512u);
    staged.reset();
    range->retire();
    range.reset();
    EXPECT_EQ(resident.used(), 0u) << "the settled segment still held the retired range";
    r.reset();
    EXPECT_EQ(resident.used(), 0u);
}

TEST(Uploads, StagingMemoryRefusedLeavesTheRangeAllocatedAndAFailedCopyFailsItsReaders) {
    DeviceOptions o;
    o.budgets.resident = 3 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto range = f.d().allocate(f.d().residentBudget(), 2 * KiB, "big");
    auto staged = f.d().stage(range);
    EXPECT_TRUE(staged->bytes().empty()) << "no room for staging";
    EXPECT_FALSE(staged->commit());
    EXPECT_EQ(range->state(), RangeState::Allocated);
    auto r2 = f.d().allocate(f.d().residentBudget(), 512, "small");
    auto st2 = f.d().stage(r2);
    ASSERT_FALSE(st2->bytes().empty());
    st2->commit();
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), g.build());
    r->pin(r2);
    const Serial s = f.submitAll(r);
    Completion c;
    f.d().onComplete(s, [&](const Completion& x) { c = x; });
    f.t->complete(s, true, "fault");
    EXPECT_EQ(r2->state(), RangeState::Failed);
    EXPECT_EQ(c.outcome, Outcome::Failed);
}

// ---- Frames: stream regions, kept slots ------------------------------------------------------------------------------

TEST(Frame, AStreamSlotBindsToTheFramesRegionOfItsKeyInEveryGraph) {
    Fixture f;
    auto frame = f.admit(8 * KiB, 2 * KiB);
    auto region = frame->stream(7, 512).bytes;
    ASSERT_EQ(region.size(), 512u);
    std::memset(region.data(), 0x5A, 512);
    Builder g;
    const uint32_t s = g.stream(512, 7), out = g.scratch(256, 1);
    g.compute({{s, R, kStageCompute}, {out, W, kStageCompute}});
    auto r1 = f.record(frame, g.build());
    auto r2 = f.record(frame, g.build());
    EXPECT_EQ(f.t->bytes(*r1, s).data(), region.data());
    EXPECT_EQ(f.t->bytes(*r2, s).data(), region.data());
    EXPECT_EQ(uint8_t(f.t->bytes(*r2, s)[0]), 0x5A) << "never poisoned: the CPU wrote it";
    // Grown beyond it: a new region for later graphs; the recordings holding the old keep theirs.
    auto bigger = frame->stream(7, 1024).bytes;
    ASSERT_EQ(bigger.size(), 1024u);
    EXPECT_NE(bigger.data(), region.data());
    EXPECT_EQ(f.t->bytes(*r1, s).data(), region.data());
}

// A slot written as it is recorded (SlotDecl::recorded): two rows of a table read by two passes, in a segment of its
// own, then a pass in a second segment.
PassGraph tableGraph(bool recorded, uint32_t& table, uint64_t bytes = 512) {
    Builder g;
    table = g.stream(bytes, 7);
    g.slot(table).recorded = recorded;
    const uint32_t out = g.scratch(256, 1);
    g.compute({{table, R, kStageCompute}, {out, W, kStageCompute}});
    g.compute({{table, R, kStageCompute}, {out, RW, kStageCompute}});
    g.compute({{out, RW, kStageCompute}});
    g.lists({0, 2}).segments({0, 1});
    return g.build();
}

// A retry is recorded while a segment of the recording it replaces is still in flight, and writes other addresses: the
// segment in flight reads its own. The control binds the frame's one region of the key, as a slot without the flag does:
// the retry's bytes are then what the first one's GPU reads.
TEST(Frame, WhatIsWrittenAsItIsRecordedIsItsRecordingsAlone) {
    for (const bool recorded : {true, false}) {
        SCOPED_TRACE(recorded ? "of its recording" : "control: the frame's region");
        Fixture f;
        auto frame = f.admit(8 * KiB, 2 * KiB);
        uint32_t table = 0;
        const PassGraph g = tableGraph(recorded, table);
        const auto rows = [&](Recording& r, uint8_t value) {  // the first list's two passes, each writing its row
            for (uint32_t p = 0; p < 2; ++p) {
                PassEncoder* e = r.list(0)->compute(p);
                ASSERT_TRUE(e) << r.refusal();
                std::span<std::byte> all = e->stream(0);
                EXPECT_EQ(all.empty(), !recorded);
                if (!recorded) all = frame->stream(7, 512).bytes;
                ASSERT_EQ(all.size(), 512u);
                std::memset(all.data() + 256 * p, value + int(p), 256);
                EXPECT_TRUE(e->stream(1).empty()) << "a scratch slot is no table";
                e->end();
                EXPECT_TRUE(e->stream(0).empty()) << "the pass has ended";
            }
            ASSERT_TRUE(r.list(0)->end());
        };
        if (!recorded) ASSERT_EQ(frame->stream(7, 512).bytes.size(), 512u);
        auto first = f.d().record(frame, g);
        ASSERT_EQ(first->state(), RecordingState::Recording) << first->refusal();
        rows(*first, 0x11);
        ASSERT_NE(f.submit(first, 0), 0u);
        first->drop();  // the retry's cause; its segment 0 is on the GPU
        auto retry = f.d().record(frame, g);
        ASSERT_EQ(retry->state(), RecordingState::Recording) << retry->refusal();
        rows(*retry, 0x22);
        EXPECT_EQ(uint8_t(f.t->bytes(*first, table)[0]), recorded ? 0x11 : 0x22);
        EXPECT_EQ(uint8_t(f.t->bytes(*first, table)[256]), recorded ? 0x12 : 0x23);
        EXPECT_EQ(uint8_t(f.t->bytes(*retry, table)[256]), 0x23);
        EXPECT_EQ(f.d().errorCount(), 0u);
        f.t->completeAll();
        retry->drop();
        EXPECT_EQ(frame->used(), recorded ? 0u : 512u) << "a table goes back with its recording";
    }
}

// The rules on the flag are met by every graph, one whose shape without it was recorded before included (validate's
// answer is remembered by shape), and the poison fills the slot, whose contents are dead when it is bound.
TEST(Frame, WhatIsWrittenAsItIsRecordedIsAStreamSlotAndPoisoned) {
    DeviceOptions o;
    o.poison = true, o.poisonPattern = 0xA5A5A5A5u;
    Fixture f(DeviceClass::VulkanCore, o);
    auto frame = f.admit(8 * KiB, 2 * KiB);
    uint32_t table = 0;
    auto r = f.d().record(frame, tableGraph(true, table));
    uint32_t v = 0;
    std::memcpy(&v, f.t->bytes(*r, table).data(), 4);
    EXPECT_EQ(v, 0xA5A5A5A5u);
    PassEncoder* e = r->list(0)->compute(0);
    ASSERT_TRUE(e);
    EXPECT_NE(e->address(0), 0u);
    r->drop();
    EXPECT_TRUE(e->stream(0).empty()) << "the recording has stopped";
    Builder g;
    const uint32_t s = g.scratch();
    g.compute({{s, W, kStageCompute}});
    EXPECT_NE(f.d().record(frame, g.build())->state(), RecordingState::Refused);
    g.slot(s).recorded = true;
    auto refused = f.d().record(frame, g.build());
    EXPECT_EQ(refused->state(), RecordingState::Refused);
    EXPECT_NE(refused->refusal().find("written as it is recorded"), std::string::npos) << refused->refusal();
}

TEST(Frame, AKeptSlotSurvivesItsGraphAndNothingElseDoes) {
    Fixture f;
    auto frame = f.admit(8 * KiB);
    Builder g1;
    const uint32_t keep = g1.scratch(256, 1), drop = g1.scratch(256, 2);
    g1.slot(keep).kept = true;
    g1.compute({{keep, W, kStageCompute}, {drop, W, kStageCompute}});
    auto r1 = f.record(frame, g1.build());
    f.submitAll(r1);
    std::memset(f.t->bytes(*r1, keep).data(), 0x11, 256);
    f.t->completeAll();
    EXPECT_EQ(frame->used(), 256u) << "the kept slot, and only it";
    Builder g2;
    const uint32_t k2 = g2.scratch(256, 1);
    g2.slot(k2).carried = true;
    g2.compute({{k2, R, kStageCompute}, {g2.scratch(256, 3), W, kStageCompute}});
    auto r2 = f.record(frame, g2.build());
    EXPECT_EQ(uint8_t(f.t->bytes(*r2, k2)[0]), 0x11);
    Builder g3;  // key 2 was not kept
    const uint32_t k3 = g3.scratch(256, 2);
    g3.slot(k3).carried = true;
    g3.compute({{k3, R, kStageCompute}});
    EXPECT_EQ(f.d().record(frame, g3.build())->state(), RecordingState::Refused);
}

TEST(Frame, PoisonFillsWhatIsNeitherCarriedNorStream) {
    DeviceOptions o;
    o.poison = true, o.poisonPattern = 0xA5A5A5A5u;
    Fixture f(DeviceClass::VulkanCore, o);
    auto frame = f.admit(8 * KiB, 1 * KiB);
    auto region = frame->stream(9, 256).bytes;
    std::memset(region.data(), 0, 256);
    Builder g;
    const uint32_t s = g.stream(256, 9), out = g.scratch(256, 1);
    g.compute({{s, R, kStageCompute}, {out, W, kStageCompute}});
    auto r = f.record(frame, g.build());
    uint32_t v = 0;
    std::memcpy(&v, f.t->bytes(*r, out).data(), 4);
    EXPECT_EQ(v, 0xA5A5A5A5u);
    std::memcpy(&v, f.t->bytes(*r, s).data(), 4);
    EXPECT_EQ(v, 0u);
}

// A producer that leaves part of a product unwritten leaves the pattern there, not what the memory held before: here
// the bytes an earlier product, made whole, left in the same memory, whether the device made that again or the layer
// kept it.
TEST(Frame, PoisonFillsAProductAsItsFirstProducerBindsIt) {
    for (int c = 0; c < 4; ++c) {
        const bool poison = c & 1, kept = c & 2;
        SCOPED_TRACE(std::string(poison ? "poison" : "no poison") + (kept ? ", kept memory" : ""));
        DeviceOptions o;
        o.poison = poison, o.poisonPattern = 0xA5A5A5A5u;
        Fixture f(DeviceClass::VulkanCore, o);
        const auto make = [&](int written, uint8_t value) {
            auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "p"}}, "p");
            Builder b;
            const uint32_t out = b.product(true, 256);
            b.compute({{out, W, kStageCompute}});
            auto r = f.record(f.admit(1 * KiB), b.build(), Bindings{{{p, 0, nullptr, 0}}});
            std::memset(f.t->bytes(*r, out).data(), value, written);
            f.submitAll(r);
            f.t->completeAll();
            EXPECT_EQ(p->state(), ProductState::Complete);
            return p;
        };
        auto whole = make(256, 0x11);
        const uint64_t was = whole->location(0).buffer;
        whole.reset();
        EXPECT_EQ(f.d().outstanding().spareRanges, 1u);
        if (!kept) giveBackKept(f.d(), f.d().derivedBudget());
        auto half = make(128, 0x22);
        ASSERT_EQ(half->location(0).buffer, was) << "the case is not over the first product's memory";
        for (int reader = 0; reader < 2; ++reader) {
            Builder b;
            const uint32_t in = b.product(false, 256);
            b.compute({{in, R, kStageCompute}, {b.scratch(256), W, kStageCompute}});
            auto r = f.record(f.admit(1 * KiB), b.build(), Bindings{{{half, 0, nullptr, 0}, {}}});
            const auto got = f.t->bytes(*r, in);
            EXPECT_EQ(uint8_t(got[127]), 0x22) << "a reader filled it";
            EXPECT_EQ(uint8_t(got[128]), poison ? 0xA5 : 0x11);
            EXPECT_EQ(uint8_t(got[255]), poison ? 0xA5 : 0x11);
        }
    }
}

// A product written over two segments: neither the second one nor a new producer after the second is rejected fills
// over what the first settled. A component resized meanwhile has new memory, which is filled.
TEST(Frame, PoisonLeavesWhatAnEarlierSegmentOfAProductSettled) {
    DeviceOptions o;
    o.poison = true, o.poisonPattern = 0xA5A5A5A5u;
    Fixture f(DeviceClass::VulkanCore, o);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 256, {}, "b"}}, "p");
    const auto graph = [](uint64_t second) {
        Builder b;
        const uint32_t a = b.product(true, 256), c = b.product(true, second);
        b.compute({{a, W, kStageCompute}});
        b.compute({{a, RW, kStageCompute}, {c, W, kStageCompute}});
        b.lists({1}).segments({1});
        return b.build();
    };
    const Bindings bind{{{p, 0, nullptr, 0}, {p, 1, nullptr, 0}}};
    const auto first = [](std::span<std::byte> s) { return uint8_t(s[0]); };
    auto frame = f.admit(1 * KiB);
    auto r = f.record(frame, graph(256), bind);
    ASSERT_EQ(r->segments(), 2u);
    EXPECT_EQ(first(f.t->bytes(*r, 0)), 0xA5);
    EXPECT_EQ(first(f.t->bytes(*r, 1)), 0xA5);
    r->onSegment([](SegmentEvent& e) {
        if (e.segment() == 1) e.reject("overflow");
    });
    f.submit(r, 0);
    std::memset(f.t->bytes(*r, 0).data(), 0x11, 256);
    f.t->completeAll();
    f.submit(r, 1);
    EXPECT_EQ(first(f.t->bytes(*r, 0)), 0x11) << "the second segment filled what the first settled";
    std::memset(f.t->bytes(*r, 1).data(), 0x22, 256);
    f.t->completeAll();
    ASSERT_EQ(p->state(), ProductState::Failed);
    r.reset();
    {
        const Refusal refused = p->resize(1, 512);
        ASSERT_FALSE(refused.waits() || refused.never());
    }
    auto retry = f.record(frame, graph(512), bind);
    ASSERT_EQ(retry->state(), RecordingState::Recording) << retry->refusal();
    EXPECT_EQ(first(f.t->bytes(*retry, 0)), 0x11) << "the retry filled what the first segment settled";
    EXPECT_EQ(first(f.t->bytes(*retry, 1)), 0xA5) << "a resized component's new memory was not filled";
}

// ---- Surfaces -------------------------------------------------------------------------------------------------------

struct SurfaceCase {
    PassGraph g;
    uint32_t slot;
    SurfaceCase() {
        Builder b;
        slot = b.surface(Format::R8Unorm, 16, 16);
        b.compute({{slot, W, kStageCompute}});
        b.handOff({slot});
        g = b.build();
    }
};

TEST(Surface, IsGivenOnlyAfterCompletionAndIsWrittenAgainWhenItWasNot) {
    Fixture f;
    auto ring = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
    auto s = ring[0];
    EXPECT_FALSE(f.d().admit(f.d().frameBudget(), {1 * KiB, 0, 0, 0, {s, s}}).frame) << "one surface, two names";
    auto frame = f.admit(1 * KiB, 0, 0, 0, {s});
    EXPECT_EQ(s->state(), SurfaceState::Held);
    EXPECT_FALSE(f.d().admit(f.d().frameBudget(), {1 * KiB, 0, 0, 0, {s}}).frame) << "the ring bounds frames in flight";
    SurfaceCase c;
    auto r = f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}});
    EXPECT_EQ(s->state(), SurfaceState::Bound);
    const Serial serial = f.submitAll(r);
    EXPECT_EQ(s->state(), SurfaceState::Finished);
    EXPECT_EQ(s->finishedBy(), serial);
    EXPECT_FALSE(s->give()) << "not before its serial completed";
    EXPECT_EQ(f.d().record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}})->state(), RecordingState::Refused)
        << "not written again before its serial completed";
    f.t->completeAll();
    // The frame loop judged the frame wrong: not given; its retry writes the same surface again.
    auto retry = f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}});
    ASSERT_EQ(retry->state(), RecordingState::Recording) << retry->refusal();
    f.submitAll(retry);
    f.t->completeAll();
    EXPECT_TRUE(s->give());
    EXPECT_EQ(s->state(), SurfaceState::ConsumerHeld);
    frame->release();
    EXPECT_EQ(s->state(), SurfaceState::ConsumerHeld) << "the consumer holds it";
    EXPECT_TRUE(s->released());
    EXPECT_EQ(s->state(), SurfaceState::Free);
}

// The planes of an encoder's 4:2:0 surface.
std::vector<PlaneDesc> nv12Planes(uint32_t w = 16, uint32_t h = 16) {
    std::vector<PlaneDesc> p(2);
    p[0].texture.format = Format::R8Unorm, p[0].texture.width = w, p[0].texture.height = h;
    p[1].texture.format = Format::RG8Unorm, p[1].texture.width = w / 2, p[1].texture.height = h / 2;
    for (PlaneDesc& x : p) x.texture.usage = kTexStorage;
    return p;
}

// Memory another API owns, imported as a surface (import.h): one surface a memory, in whatever state it is, charged to
// the surface budget while it lives.
TEST(Surface, AnImportIsOneSurfaceAMemoryThroughAFrameAndItsConsumer) {
    Fixture f;
    Budget& b = f.d().surfaceBudget();
    auto import = [&](uint64_t key) { return f.t->importSurface(key, 5000, nv12Planes(), "import"); };
    auto a = import(7).surface;
    ASSERT_TRUE(a);
    EXPECT_EQ(a->state(), SurfaceState::Free);
    EXPECT_EQ(b.used(), 5120u) << "its bytes, 256-byte aligned";
    EXPECT_EQ(import(7).surface, a);
    EXPECT_NE(import(8).surface, a);  // let go at once
    EXPECT_EQ(b.used(), 5120u);
    Builder g;
    std::vector<uint32_t> slots;
    for (const PlaneDesc& p : nv12Planes())
        slots.push_back(g.surface(p.texture.format, p.texture.width, p.texture.height)),
            g.slot(slots.back()).texture.usage = kTexStorage;
    g.compute({{slots[0], W, kStageCompute}, {slots[1], W, kStageCompute}});
    g.handOff({slots[0], slots[1]});
    const PassGraph graph = g.build();
    const Bindings bind{{{nullptr, 0, a, 0}, {nullptr, 0, a, 1}}};
    for (int round = 0; round < 2; ++round) {
        auto frame = f.admit(1 * KiB, 0, 0, 0, {a});
        ASSERT_TRUE(frame);
        EXPECT_EQ(import(7).surface, a);
        auto r = f.record(frame, graph, bind);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        f.submitAll(r);
        f.t->completeAll();
        EXPECT_TRUE(a->give());
        frame->release();
        EXPECT_FALSE(f.d().admit(f.d().frameBudget(), {1 * KiB, 0, 0, 0, {a}}).frame) << "its consumer holds it";
        EXPECT_EQ(import(7).surface, a);
        EXPECT_TRUE(a->released());
    }
    EXPECT_EQ(b.used(), 5120u);
}

// The end of an import lets go of its textures and gives the device no memory: none was the device's.
TEST(Surface, AnImportEndsFreeingNoMemoryAndItsMemoryIsImportedAnew) {
    Fixture f;
    Budget& b = f.d().surfaceBudget();
    const uint64_t live = f.t->liveBytes();
    auto a = f.t->importSurface(7, 5000, nv12Planes(), "first").surface;
    ASSERT_TRUE(a);
    a.reset();
    EXPECT_EQ(b.used(), 0u);
    // Again before the first one's planes are let go: a surface of its own.
    a = f.t->importSurface(7, 5000, nv12Planes(), "second").surface;
    ASSERT_TRUE(a);
    EXPECT_EQ(a->state(), SurfaceState::Free);
    EXPECT_EQ(f.t->importedPlanes(), 4u);
    const Reclaimed r = f.d().reclaim();
    EXPECT_EQ(r.freed() + r.speculativeBytes, 0u);
    EXPECT_EQ(f.t->importedPlanes(), 2u);
    EXPECT_EQ(f.t->importSurface(7, 5000, nv12Planes(), "third").surface, a);
    EXPECT_EQ(f.t->liveBytes(), live);
    a.reset();
    EXPECT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.t->importedPlanes(), 0u);
    EXPECT_EQ(f.t->liveBytes(), live);
}

TEST(Surface, AnImportIsRefusedByItsBudgetOrByName) {
    DeviceOptions o;
    o.budgets.surface = 8 * KiB;
    Fixture f(DeviceClass::AppleTile, o);
    Budget& b = f.d().surfaceBudget();
    const auto big = f.t->importSurface(1, 8 * KiB + 1, nv12Planes(), "big");
    EXPECT_FALSE(big.surface);
    EXPECT_TRUE(big.refused.never());
    f.t->takeImports(false);
    const auto odd = f.t->importSurface(1, 4 * KiB, nv12Planes(), "odd");
    EXPECT_FALSE(odd.surface);
    EXPECT_TRUE(odd.refused.never());
    EXPECT_EQ(odd.what, "surface 'odd' plane 0: the test refuses it");
    EXPECT_EQ(b.used(), 0u);
    EXPECT_EQ(f.d().errorCount(), 0u);
    f.t->takeImports(true);
    auto held = f.t->importSurface(1, 8 * KiB, nv12Planes(), "held").surface;
    ASSERT_TRUE(held);
    const auto wait = f.t->importSurface(2, 4 * KiB, nv12Planes(), "waits");
    EXPECT_FALSE(wait.surface);
    ASSERT_EQ(wait.refused.state(), Refusal::State::Wait);
    EXPECT_EQ(wait.refused.obstacle(), RoomObstacle::Budget);
    int called = 0;
    ASSERT_TRUE(b.whenRoom(wait.refused.ticket(), [&] { ++called; }));
    held.reset();
    EXPECT_EQ(called, 1);
    EXPECT_TRUE(f.t->importSurface(2, 4 * KiB, nv12Planes(), "served").surface);
}

// Two calls that import one memory at once get one surface, charged once; what the other made is let go.
TEST(Surface, ImportsOfOneMemoryAtOnceAreOneSurface) {
    for (int round = 0; round < 200; ++round) {
        Fixture f;
        std::shared_ptr<Surface> got[2];
        std::atomic<int> ready{0};
        std::vector<std::thread> threads;
        for (int k = 0; k < 2; ++k)
            threads.emplace_back([&, k] {
                ++ready;
                while (ready.load() < 2) std::this_thread::yield();
                got[k] = f.t->importSurface(7, 5000, nv12Planes(), "both").surface;
            });
        for (auto& t : threads) t.join();
        ASSERT_TRUE(got[0]);
        ASSERT_EQ(got[0], got[1]);
        ASSERT_EQ(f.d().surfaceBudget().used(), 5120u);
        EXPECT_TRUE(f.d().reclaim());
        ASSERT_EQ(f.t->importedPlanes(), 2u);
    }
}

// A surface ending while its memory is imported again leaves the new one's entry: the next import finds it. A third
// thread keeps the device's lock busy, so that the end waits for it with the last reference gone.
TEST(Surface, AnImportStaysFoundWhileAnEarlierOneOfItsMemoryEnds) {
    Fixture f;
    std::shared_ptr<Surface> ending = f.t->importSurface(7, 5000, nv12Planes(), "round").surface;
    std::atomic<bool> done{false};
    std::thread busy([&] {
        while (!done.load()) (void)f.d().surfaceBudget().used();
    });
    bool found = true;
    for (int round = 0; round < 1000 && found; ++round) {
        std::shared_ptr<Surface> next;
        std::atomic<int> ready{0};
        auto together = [&] {
            ++ready;
            while (ready.load() < 2) {}
        };
        std::thread t([&] {
            together();
            next = f.t->importSurface(7, 5000, nv12Planes(), "round").surface;
        });
        together();
        ending.reset();
        t.join();
        found = next && f.t->importSurface(7, 5000, nv12Planes(), "round").surface == next;
        EXPECT_TRUE(found) << "round " << round;
        ending = std::move(next);
    }
    done = true;
    busy.join();
}

TEST(Surface, ARejectedSegmentsSurfaceIsNotGiven) {
    Fixture f;
    auto s = f.t->surfaces(Format::R8Unorm, 16, 16, 1)[0];
    auto frame = f.admit(1 * KiB, 0, 0, 0, {s});
    SurfaceCase c;
    auto r = f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}});
    r->onSegment([](SegmentEvent& e) { e.reject("overflow"); });
    f.submitAll(r);
    f.t->completeAll();
    EXPECT_FALSE(s->give());
    EXPECT_EQ(f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}})->state(), RecordingState::Recording);
}

// A segment accepted as already Invalidated (gpu.h, Outcome) runs nothing, and its hand-off is still the graph's use of
// the surface ending: Finished at its serial, never given (it is not Completed), back to Free with the frame, not Held.
// Its submission was of empty segments alone: on the queue with no lists, delivered in serial order at its completion.
TEST(Surface, AnEmptySegmentsSurfaceIsNotGivenAndGoesBackToFree) {
    Fixture f;
    auto s = f.t->surfaces(Format::R8Unorm, 16, 16, 1)[0];
    auto frame = f.admit(8 * KiB, 0, 0, 0, {s});
    Builder w;
    const uint32_t k = w.scratch(256, 9);
    w.slot(k).kept = true;
    w.compute({{k, W, kStageCompute}});
    auto writer = f.record(frame, w.build());
    Builder rd;
    const uint32_t c = rd.scratch(256, 9);
    rd.slot(c).carried = true;
    const uint32_t surf = rd.surface(Format::R8Unorm, 16, 16);
    rd.compute({{c, R, kStageCompute}, {surf, W, kStageCompute}});
    rd.handOff({surf});
    Bindings b;
    b.slots.resize(2);
    b.slots[surf].surface = s;
    auto reader = f.record(frame, rd.build(), b);
    ASSERT_EQ(reader->state(), RecordingState::Recording) << reader->refusal();
    std::vector<std::pair<uint32_t, Outcome>> seen;
    reader->onSegment([&](SegmentEvent& e) { seen.push_back({e.segment(), e.completion().outcome}); });
    writer->drop();  // the slot's last write will never be submitted
    const size_t before = f.t->pending().size();
    const Serial serial = f.submitAll(reader);
    ASSERT_NE(serial, 0u) << reader->refusal();
    EXPECT_EQ(f.t->pending().size(), before + 1) << "a submission of empty segments alone is an ordinary one";
    EXPECT_TRUE(seen.empty()) << "delivered inside its submit";
    f.t->completeAll();
    EXPECT_EQ(outcomes(seen), "0:invalidated ");
    EXPECT_EQ(s->state(), SurfaceState::Finished);
    EXPECT_EQ(s->finishedBy(), serial);
    EXPECT_FALSE(s->give()) << "its segment did not complete";
    frame->release();
    f.t->completeAll();
    EXPECT_EQ(s->state(), SurfaceState::Free);
}

// ---- Release at the completion of the last submitted segment --------------------------------------------------------

TEST(Release, WhatARecordingHoldsGoesAtItsLastSubmittedSegmentsCompletion) {
    for (int how = 0; how < 3; ++how) {  // finished, refused, dropped
        Fixture f;
        auto range = f.d().allocate(f.d().residentBudget(), 1 * KiB, "lut");
        range->publish();
        auto frame = f.admit(8 * KiB, 1 * KiB);
        ASSERT_FALSE(frame->stream(5, 256).bytes.empty());
        Builder b;
        const uint32_t st = b.stream(256, 5), s = b.scratch(1 * KiB, 1);
        b.compute({{st, R, kStageCompute}, {s, W, kStageCompute}});
        b.compute({{s, RW, kStageCompute}});
        const PassGraph g = b.lists({1}).segments({1}).build();
        auto r = f.d().record(frame, g);
        ASSERT_TRUE(r->pin(range).ok());
        r->list(0)->compute(0)->end();
        ASSERT_TRUE(r->list(0)->end());
        std::vector<std::pair<uint32_t, Outcome>> seen;
        r->onSegment([&](SegmentEvent& e) { seen.push_back({e.segment(), e.completion().outcome}); });
        f.submit(r, 0);
        bool done = false;
        r->onDone([&](const Completion&) { done = true; });
        range->retire();
        if (how == 0) {
            r->list(1)->compute(1)->end();
            r->list(1)->end();
            f.submit(r, 1);
        }
        if (how == 1) {
            EXPECT_FALSE(r->list(1)->compute(0)) << "out of order";
            EXPECT_EQ(r->state(), RecordingState::Refused);
        }
        if (how == 2) r->drop();
        frame->release();
        EXPECT_FALSE(done) << "a submitted segment still reads and writes them";
        EXPECT_GT(f.d().frameBudget().used(), 0u);
        EXPECT_EQ(range->state(), RangeState::Retired);
        f.t->completeAll();
        EXPECT_TRUE(done) << how;
        EXPECT_EQ(f.d().frameBudget().used(), 0u) << how;
        EXPECT_EQ(outcomes(seen), how == 0 ? "0:completed 1:completed " : "0:completed ") << how;
    }
}

// A recording refused or dropped after its first segment was submitted: that segment completes as it would have, and
// what it wrote (a product, a kept slot, a Readback slot) is settled as it would have been.
TEST(Release, ASegmentSubmittedBeforeARefusalOrADropCompletesAsItWouldHave) {
    for (bool refuse : {true, false}) {
        Fixture f;
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
        auto frame = f.admit();
        ThreeSegments t(0, 0);
        auto r = f.record(frame, t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}}, false);
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->end();
        ASSERT_TRUE(r->list(0)->end());
        std::vector<std::pair<uint32_t, Outcome>> seen;
        size_t readbackInHook = 0;
        r->onSegment([&](SegmentEvent& e) {
            seen.push_back({e.segment(), e.completion().outcome});
            readbackInHook = r->readback(t.readback).size();
        });
        Completion done;
        r->onDone([&](const Completion& c) { done = c; });
        ASSERT_NE(f.submit(r, 0), 0u);
        if (refuse) {
            EXPECT_FALSE(r->list(2)->compute(1)) << "out of order";
            EXPECT_EQ(r->state(), RecordingState::Refused);
        } else {
            r->drop();
        }
        f.t->completeAll();
        EXPECT_EQ(outcomes(seen), "0:completed ") << refuse;
        EXPECT_EQ(readbackInHook, 256u) << refuse;
        EXPECT_EQ(p->state(), ProductState::Complete) << refuse;
        // The kept slot was last written in segment 0: the frame's next graph carries it.
        Builder next;
        const uint32_t k = next.scratch(256, 40);
        next.slot(k).carried = true;
        next.compute({{k, R, kStageCompute}, {next.scratch(256, 1), W, kStageCompute}});
        EXPECT_EQ(f.d().record(frame, next.build())->state(), RecordingState::Recording) << refuse;
    }
}

TEST(Release, ARecordingWhoseLastHandleGoesIsDropped) {
    Fixture f;
    auto frame = f.admit(8 * KiB);
    Builder b;
    b.compute({{b.scratch(1 * KiB, 1), W, kStageCompute}});
    bool done = false;
    {
        auto r = f.record(frame, b.build());
        r->onDone([&](const Completion& c) { done = c.outcome == Outcome::Failed; });
        EXPECT_EQ(frame->used(), 1 * KiB);
    }
    EXPECT_EQ(frame->used(), 0u) << "its memory went back to the frame";
    // Its hook runs by the device's next call at the latest (a destructor may run where no callback may).
    auto again = f.record(frame, b.build());
    EXPECT_TRUE(done);
    // A frame released with such a recording finishes, and its reservation returns to the budget.
    again.reset();
    const uint64_t before = f.d().frameBudget().used();
    frame->release();
    EXPECT_LT(f.d().frameBudget().used(), before);
}

TEST(Release, NothingOutlivesTheHandlesToIt) {
    // A product's producer, a kept slot's last writer and a surface's finisher refer to segments of recordings that
    // hold the frame, the product and the surface in turn: none of it may hold the rest alive.
    Fixture f;
    const uint64_t before = f.t->liveAllocations();
    {
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
        auto surfaces = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
        auto frame = f.admit(8 * KiB, 0, 0, 0, surfaces);
        Builder a;
        const uint32_t made = a.product(true), k = a.scratch(256, 40), sf = a.surface();
        a.slot(k).kept = true;
        a.compute({{made, W, kStageCompute}, {k, W, kStageCompute}, {sf, W, kStageCompute}});
        a.handOff({sf});
        auto r1 = f.record(frame, a.build(), Bindings{{{p, 0, nullptr, 0}, {}, {nullptr, 0, surfaces[0], 0}}});
        Builder b;
        const uint32_t c = b.scratch(256, 40);
        b.slot(c).carried = true;
        b.compute({{c, R, kStageCompute}, {b.scratch(256, 1), W, kStageCompute}});
        auto r2 = f.record(frame, b.build());
        // One submitted and completed, one never submitted, a second producer never submitted.
        EXPECT_NE(f.submitAll(r1), 0u);
        f.t->completeAll();
        auto q = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "q");
        Builder m;
        m.compute({{m.product(true), W, kStageCompute}});
        auto r3 = f.record(f.admit(), m.build(), Bindings{{{q, 0, nullptr, 0}}});
    }
    f.t->completeAll();
    // What was let go while a frame was in flight waits on the retire list for the reclaim step (an idle point now).
    EXPECT_GT(detail::coreOf(f.d()).reclaimStats().retired, 0u);
    ASSERT_TRUE(f.d().reclaim());
    // Every allocation is gone but the frame pool's idle chunks, which no frame holds, and what is kept for reuse.
    EXPECT_EQ(f.t->framePool().chunks, f.t->framePool().idleChunks);
    EXPECT_EQ(f.t->liveAllocations(), before + f.t->framePool().idleChunks + f.d().outstanding().spareRanges);
    giveBackKept(f.d(), f.d().derivedBudget());
    EXPECT_EQ(f.t->liveAllocations(), before + f.t->framePool().idleChunks);
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
    EXPECT_EQ(f.d().derivedBudget().used(), 0u);
}

// A recording holds the products it binds only until its last submitted segment completes, like its other memory.
TEST(Release, AProductItsOwnerDroppedReturnsAtItsLastRecordingsCompletion) {
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    Builder b;
    b.compute({{b.product(true), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build(), Bindings{{{p, 0, nullptr, 0}}});
    ASSERT_NE(f.submitAll(r), 0u);
    p.reset();
    EXPECT_GT(f.d().derivedBudget().used(), 0u) << "the submitted segment still writes it";
    f.t->completeAll();
    EXPECT_EQ(r->state(), RecordingState::Done);
    EXPECT_EQ(f.d().derivedBudget().used(), 0u) << "the recording, still held, holds it no more";
    EXPECT_TRUE(f.t->bytes(*r, 0).empty()) << "and hands back no view of the memory it released";
}

// The same for a surface: once the recording is done, its slot gives no view of the plane.
TEST(Release, ADoneRecordingGivesNoViewOfASurfaceItBound) {
    Fixture f;
    auto surfaces = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
    auto frame = f.admit(8 * KiB, 0, 0, 0, surfaces);
    Builder b;
    const uint32_t sf = b.surface();
    b.compute({{sf, W, kStageCompute}});
    b.handOff({sf});
    auto r = f.record(frame, b.build(), Bindings{{{nullptr, 0, surfaces[0], 0}}});
    EXPECT_FALSE(f.t->bytes(*r, sf).empty());
    ASSERT_NE(f.submitAll(r), 0u);
    f.t->completeAll();
    EXPECT_EQ(r->state(), RecordingState::Done);
    EXPECT_TRUE(f.t->bytes(*r, sf).empty());
}

TEST(Release, ARecordingThatSubmittedNothingReleasesAtOnce) {
    Fixture f;
    auto frame = f.admit(8 * KiB);
    Builder b;
    b.compute({{b.scratch(1 * KiB, 1), W, kStageCompute}});
    auto r = f.record(frame, b.build());
    EXPECT_EQ(frame->used(), 1 * KiB);
    bool done = false;
    r->onDone([&](const Completion&) { done = true; });
    r->drop();
    EXPECT_TRUE(done);
    EXPECT_EQ(r->state(), RecordingState::Dropped);
    EXPECT_EQ(frame->used(), 0u);
    EXPECT_EQ(f.submit(r, 0), 0u) << "what it had not submitted never has a serial";
}

// Delivered completions (gpu.h, Device::wait): the last kCompletionWindow serials keep their whole Completion, older
// ones are answered from a watermark with their failures retained, and what the device holds stays bounded however
// many submissions it delivers.
namespace completions = detail::completions;

// One submission of a small frame; completed at once, cleanly or with the device's verdict `what`.
Serial oneSubmission(Fixture& f, bool failed = false, const std::string& what = {}) {
    const Serial s = frameOf(f, 4 * KiB);
    EXPECT_TRUE(f.t->complete(s, failed, what));
    return s;
}

TEST(Completions, ASteadyLoopFarPastTheWindowHoldsAFixedWindowAndItsFailures) {
    Fixture f;
    const uint64_t n = 3 * completions::kWindow + 500;
    detail::CompletionStats first;
    for (uint64_t i = 0; i < n; ++i) {
        // A verdict only on the failures: a clean end with a message is an error counted against it (M2).
        const bool fail = i % 1000 == 999;
        oneSubmission(f, fail, fail ? "verdict" : "");
        const detail::CompletionStats st = detail::coreOf(f.d()).completions();
        if (i == 10) first = st;
        ASSERT_LE(st.held, completions::kWindow) << "at submission " << i;
        ASSERT_LE(st.failuresHeld, completions::kFailures) << "at submission " << i;
    }
    const detail::CompletionStats last = detail::coreOf(f.d()).completions();
    EXPECT_EQ(last.held, completions::kWindow);
    EXPECT_EQ(last.capacity, first.capacity) << "the window grew";
    EXPECT_EQ(last.failuresHeld, n / 1000) << "every failure is retained while the failures fit";
    EXPECT_EQ(last.forgotten, 0u);
}

TEST(Completions, AnOldSerialIsAnsweredFromTheWatermarkAndItsFailureIsRetained) {
    Fixture f;
    const Serial ok = oneSubmission(f);
    const Serial bad = oneSubmission(f, true, "the device's verdict");
    for (uint64_t i = 0; i < completions::kWindow + 10; ++i) oneSubmission(f);
    const Serial recent = oneSubmission(f, true, "recent");
    ASSERT_LT(ok + completions::kWindow, f.d().finished()) << "the old serials are past the window";
    // Within the window: the whole completion.
    try {
        f.d().wait(recent);
        ADD_FAILURE() << "a failed recent serial waited cleanly";
    } catch (const SubmissionFailed& e) {
        EXPECT_EQ(e.outcome, Outcome::Failed);
        EXPECT_NE(std::string(e.what()).find("recent"), std::string::npos) << e.what();
    }
    // Past it: Completed, unless a retained failure, which keeps its outcome, count and first error.
    const Completion c = f.d().wait(ok);
    EXPECT_EQ(c.serial, ok);
    EXPECT_EQ(c.outcome, Outcome::Completed);
    try {
        f.d().wait(bad);
        ADD_FAILURE() << "an old failed serial waited cleanly";
    } catch (const SubmissionFailed& e) {
        EXPECT_EQ(e.serial, bad);
        EXPECT_EQ(e.outcome, Outcome::Failed);
        EXPECT_NE(std::string(e.what()).find("the device's verdict"), std::string::npos) << e.what();
    }
    Completion seen;
    f.d().onComplete(bad, [&](const Completion& x) { seen = x; });
    EXPECT_EQ(seen.serial, bad);
    EXPECT_EQ(seen.outcome, Outcome::Failed);
    EXPECT_EQ(seen.incidents.size(), 1u);
    // A mark's serial is answered the same way.
    const Serial mk = f.d().mark();
    EXPECT_EQ(f.d().wait(mk).outcome, Outcome::Completed);
}

TEST(Completions, ASerialAtOrBelowAForgottenFailureThrowsSerialForgotten) {
    Fixture f;
    const Serial early = oneSubmission(f);
    std::vector<Serial> failed;
    for (uint64_t i = 0; i < completions::kFailures + 2; ++i) failed.push_back(oneSubmission(f, true, "verdict"));
    const Serial after = oneSubmission(f);
    for (uint64_t i = 0; i < completions::kWindow; ++i) oneSubmission(f);
    const detail::CompletionStats st = detail::coreOf(f.d()).completions();
    EXPECT_EQ(st.forgotten, failed[1]) << "the two oldest failures were dropped";
    EXPECT_EQ(st.failuresHeld, completions::kFailures);
    for (Serial s : {early, failed[0], failed[1]}) {
        try {
            f.d().wait(s);
            ADD_FAILURE() << "serial " << s << " was answered";
        } catch (const SerialForgotten& e) {
            EXPECT_EQ(e.serial, s);
        } catch (const SubmissionFailed&) {
            ADD_FAILURE() << "serial " << s << " was answered as failed";
        }
    }
    EXPECT_THROW(f.d().wait(failed[2]), SubmissionFailed) << "the oldest retained failure";
    EXPECT_EQ(f.d().wait(after).outcome, Outcome::Completed);
    Completion seen;
    f.d().onComplete(early, [&](const Completion& x) { seen = x; });
    EXPECT_EQ(seen.outcome, Outcome::Failed);
    EXPECT_NE(seen.what.find("forgotten"), std::string::npos) << seen.what;
}


// ---------------------------------------------------------------------------------------------------------------------
// M3d, the delivery group: the incident record, final settlement, the record-time refusals of a reader, the carrier of a
// staged copy, the readback hold and a budget's limit. The frame loop's named cases (its plan's M1 model) that live at
// the layer's boundary are mirrored here by name.
// ---------------------------------------------------------------------------------------------------------------------

Incident verdict(IncidentDomain domain, int64_t code, std::string text) {
    Incident e;
    e.source = IncidentSource::Device, e.domain = domain, e.code = code, e.text = std::move(text);
    return e;
}
Incident metalTimeout() { return verdict(IncidentDomain::MetalCommandQueue, kMetalCommandQueueTimeout, "timeout"); }

PassGraph oneCompute() {
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    return b.build();
}
PassGraph producerOf() {
    Builder b;
    b.compute({{b.product(true, 256), W, kStageCompute}});
    return b.build();
}
PassGraph readerOf() {
    Builder b;
    b.compute({{b.product(false, 256), R, kStageCompute}});
    return b.build();
}
Bindings bindP(const std::shared_ptr<Product>& p) { return Bindings{{{p, 0, nullptr, 0}}}; }
std::shared_ptr<Product> productP(Device& d, const char* label = "p") {
    return d.product(d.derivedBudget(), {{SlotKind::Bytes, 256, {}, label}}, label);
}

// count-before-delivery: an incident is in errorCount() and the record before any completion it belongs to is
// delivered, naming what it was counted against; an unscoped one names every outstanding submission of work.
TEST(Delivery, CountBeforeDelivery) {
    Fixture f;
    const PassGraph g = oneCompute();
    auto r1 = f.record(f.admit(), g), r2 = f.record(f.admit(), g);
    const Serial s1 = f.submitAll(r1), s2 = f.submitAll(r2);
    const Serial m = f.d().mark();  // a mark is no submission of work: no incident names it
    f.t->raiseUnscoped("a driver thread's message");
    EXPECT_EQ(f.d().errorCount(), 1u);
    IncidentRead rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_EQ(rd.incidents[0].id, 1u);
    EXPECT_EQ(rd.incidents[0].scope, IncidentScope::Unscoped);
    EXPECT_EQ(rd.incidents[0].serials, (std::vector<Serial>{s1, s2})) << "not the mark " << m;
    EXPECT_FALSE(rd.incidents[0].pendingNext);
    EXPECT_LT(f.d().finished(), s1);
    Completion c1, c2;
    f.d().onComplete(s1, [&](const Completion& c) { c1 = c; });
    f.d().onComplete(s2, [&](const Completion& c) { c2 = c; });
    ASSERT_TRUE(f.t->complete(s1));
    // The later submission's own verdict: counted as its end reaches the core, before its delivery.
    detail::Core& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Finished);
    std::thread later([&] { f.t->complete(s2, {verdict(IncidentDomain::Vulkan, -4, "the device's verdict")}); });
    ASSERT_TRUE(core.waitParked(detail::Core::ParkPoint::Finished, 5000));
    EXPECT_EQ(f.d().errorCount(), 2u) << "counted before its delivery";
    rd = f.d().errors(1);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_EQ(rd.incidents[0].scope, IncidentScope::Submission);
    EXPECT_EQ(rd.incidents[0].serials, std::vector<Serial>{s2});
    EXPECT_EQ(rd.incidents[0].domain, IncidentDomain::Vulkan);
    EXPECT_EQ(rd.incidents[0].code, -4);
    EXPECT_LT(f.d().finished(), s2) << "not yet delivered";
    core.releasePark(detail::Core::ParkPoint::Finished);
    later.join();
    EXPECT_EQ(c1.incidents, std::vector<uint64_t>{1});
    EXPECT_EQ(c1.outcome, Outcome::Failed);
    EXPECT_EQ(c2.incidents, (std::vector<uint64_t>{1, 2}));
}

// packed-timeout: each of a submission's errors is an incident of its own, and one error over a submission that packs
// several recordings is one incident, which every segment's event carries by the same id.
TEST(Delivery, PackedTimeout) {
    Fixture f;
    const PassGraph g = oneCompute();
    std::vector<std::shared_ptr<Recording>> rs;
    std::vector<std::vector<uint64_t>> seen(3);
    for (int i = 0; i < 3; ++i) {
        rs.push_back(f.record(f.admit(4 * KiB), g));
        rs.back()->onSegment([&seen, i](SegmentEvent& e) { seen[size_t(i)] = e.completion().incidents; });
    }
    SegmentRef pack[] = {{rs[0], 0}, {rs[1], 0}, {rs[2], 0}};
    const Serial s = f.d().submit(pack);
    Completion c;
    f.d().onComplete(s, [&](const Completion& x) { c = x; });
    ASSERT_TRUE(f.t->complete(s, {metalTimeout()}));
    EXPECT_EQ(c.incidents, std::vector<uint64_t>{1}) << "one timeout over a pack is one incident";
    for (const auto& v : seen) EXPECT_EQ(v, std::vector<uint64_t>{1}) << "each segment carries the one id";
    const IncidentRead one = f.d().errors(0);
    ASSERT_EQ(one.incidents.size(), 1u);
    EXPECT_TRUE(one.incidents[0].metalTimeout());
    EXPECT_EQ(one.incidents[0].serials, std::vector<Serial>{s});
    // Several errors in one submission (Metal: one per commit's feedback): each its own incident.
    std::vector<std::shared_ptr<Recording>> more;
    for (int i = 0; i < 2; ++i) more.push_back(f.record(f.admit(4 * KiB), g));
    SegmentRef pack2[] = {{more[0], 0}, {more[1], 0}};
    const Serial s2 = f.d().submit(pack2);
    Completion c2;
    f.d().onComplete(s2, [&](const Completion& x) { c2 = x; });
    ASSERT_TRUE(f.t->complete(s2, {metalTimeout(), metalTimeout(),
                                   verdict(IncidentDomain::MetalCommandQueue, 6, "MTL4CommandQueueErrorInternal")}));
    EXPECT_EQ(c2.incidents, (std::vector<uint64_t>{2, 3, 4}));
    const IncidentRead three = f.d().errors(1);
    ASSERT_EQ(three.incidents.size(), 3u);
    EXPECT_TRUE(three.incidents[0].metalTimeout() && three.incidents[1].metalTimeout());
    EXPECT_FALSE(three.incidents[2].metalTimeout()) << "a mixed set: the loop's precedence reads each code";
    for (const Incident& e : three.incidents) EXPECT_EQ(e.serials, std::vector<Serial>{s2});
    EXPECT_EQ(f.d().errorCount(), 4u);
}

// recording-error-idle: nothing outstanding, a recording's list raises: the incident names the recording and no
// serial, is not pending for the next submission, and reaches the completion of the recording's next segment, its
// record unchanged.
TEST(Delivery, RecordingErrorIdle) {
    Fixture f;
    const PassGraph g = oneCompute();
    auto r = f.d().record(f.admit(), g);
    PassEncoder* e = r->list(0)->compute(0);
    f.t->raise("validation on the recording thread");
    e->end();
    r->list(0)->end();
    IncidentRead rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    const Incident first = rd.incidents[0];
    EXPECT_EQ(first.scope, IncidentScope::Recording);
    EXPECT_EQ(first.recording, r->id());
    EXPECT_TRUE(first.serials.empty());
    EXPECT_FALSE(first.pendingNext);
    EXPECT_EQ(first.domain, IncidentDomain::Validation);
    // Another recording's submission made now does not take it.
    auto other = f.record(f.admit(), g);
    const Serial so = f.submitAll(other);
    const Serial s = f.submitAll(r);
    Completion co, c;
    f.d().onComplete(so, [&](const Completion& x) { co = x; });
    f.d().onComplete(s, [&](const Completion& x) { c = x; });
    f.t->completeAll();
    EXPECT_TRUE(co.incidents.empty());
    EXPECT_EQ(co.outcome, Outcome::Completed);
    EXPECT_EQ(c.incidents, std::vector<uint64_t>{1});
    rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_TRUE(rd.incidents[0].serials.empty()) << "a recording's incident is never given a serial";
    EXPECT_EQ(rd.incidents[0].recording, r->id());
}

// unscoped-idle: an error with nothing live and nothing outstanding is pending for the next submission of work, passes
// a mark by, and gains that submission's serial once, without being counted again.
TEST(Delivery, UnscopedIdle) {
    Fixture f;
    f.t->raiseUnscoped("seen with nothing outstanding");
    IncidentRead rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_TRUE(rd.incidents[0].pendingNext);
    EXPECT_TRUE(rd.incidents[0].serials.empty());
    EXPECT_EQ(rd.incidents[0].source, IncidentSource::Injected);
    const Serial m = f.d().mark();
    EXPECT_NO_THROW(f.d().wait(m));
    EXPECT_TRUE(f.d().errors(0).incidents[0].pendingNext) << "a mark carries none";
    auto r = f.record(f.admit(), oneCompute());
    const Serial s = f.submitAll(r);
    rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_FALSE(rd.incidents[0].pendingNext);
    EXPECT_EQ(rd.incidents[0].serials, std::vector<Serial>{s});
    EXPECT_EQ(f.d().errorCount(), 1u) << "not counted again";
    f.t->completeAll();
    EXPECT_THROW(f.d().wait(s), SubmissionFailed);
    EXPECT_EQ(f.d().wait(f.d().mark()).incidents.size(), 0u);
}

// The device goes away with an incident still pending for a next submission that never comes.
TEST(Delivery, ADeviceClosesWithAnIncidentStillPending) {
    Fixture f;
    f.t->raiseUnscoped("never carried");
    EXPECT_TRUE(f.d().errors(0).incidents.at(0).pendingNext);
    f.t->completeAll();
    f.t.reset();  // closes with the designation pending: nothing to carry it, and nothing goes wrong
    f.t = TraceDevice::create(DeviceClass::VulkanCore);  // the fixture's checks run on a fresh device
}

// The gap marker: a reader that falls behind the record is told, in the same answer, the first id still held and how
// many were lost; one that kept up meets none.
TEST(Delivery, AReaderBehindTheRecordIsToldWhatWasLost) {
    Fixture f;
    for (uint64_t i = 0; i < kIncidentRecord + 10; ++i) f.t->raiseUnscoped("message " + std::to_string(i + 1));
    const uint64_t n = kIncidentRecord + 10;
    ASSERT_EQ(f.d().errorCount(), n);
    IncidentRead rd = f.d().errors(0);
    EXPECT_EQ(rd.count, n);
    EXPECT_EQ(rd.firstHeld, 11u);
    EXPECT_EQ(rd.lost, 10u);
    ASSERT_EQ(rd.incidents.size(), kIncidentRecord);
    EXPECT_EQ(rd.incidents.front().id, 11u);
    EXPECT_EQ(rd.incidents.front().text, "message 11");
    EXPECT_EQ(rd.incidents.back().id, n);
    rd = f.d().errors(10);  // read up to the first id held: nothing lost
    EXPECT_EQ(rd.lost, 0u);
    EXPECT_EQ(rd.incidents.size(), kIncidentRecord);
    rd = f.d().errors(n - 1);
    EXPECT_EQ(rd.lost, 0u);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_EQ(rd.incidents[0].id, n);
    rd = f.d().errors(n);
    EXPECT_TRUE(rd.incidents.empty());
    EXPECT_EQ(rd.lost, 0u);
    // Every pending one, held or not, is carried by the next submission of work.
    auto r = f.record(f.admit(), oneCompute());
    const Serial s = f.submitAll(r);
    Completion c;
    f.d().onComplete(s, [&](const Completion& x) { c = x; });
    f.t->completeAll();
    EXPECT_EQ(c.incidents.size(), n);
    EXPECT_EQ(f.d().errors(n - 1).incidents.at(0).serials, std::vector<Serial>{s});
}

// Domains and codes: a rule of this interface (Layer, its LayerRule) and a validation message.
TEST(Delivery, AnInterfaceRuleIsALayerIncidentWithItsRule) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), R, kStageCompute}});  // reads what nothing wrote: rule 3
    auto r = f.d().record(f.admit(), b.build());
    ASSERT_EQ(r->state(), RecordingState::Refused);
    const IncidentRead rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_EQ(rd.incidents[0].source, IncidentSource::Interface);
    EXPECT_EQ(rd.incidents[0].domain, IncidentDomain::Layer);
    EXPECT_EQ(rd.incidents[0].code, int64_t(LayerRule::Record));
    EXPECT_EQ(rd.incidents[0].codeName, "Record");
    EXPECT_EQ(rd.incidents[0].recording, r->id());
    EXPECT_EQ(rd.incidents[0].text, r->refusal());
}

// late-error-seeds-reader: an error with no scope counted after a producer's hook, inside a later hook of the same
// submission, fails the product (no Complete before it), the submission and the staged copy at its head; a reader bound
// to the producer meanwhile is Invalidated, and one recorded after is refused (uncounted) and its pin refused.
TEST(Delivery, LateErrorSeedsReader) {
    Fixture f;
    auto P = productP(f.d());
    auto range = f.d().allocate(f.d().residentBudget(), 256, "lut");
    auto staged = f.d().stage(range);
    ASSERT_TRUE(staged->commit());
    auto prod = f.record(f.admit(), producerOf(), bindP(P));
    auto other = f.record(f.admit(), oneCompute());
    std::shared_ptr<Recording> during;  // recorded inside the window: names the producer
    ProductState inProducersHook = ProductState::Refused;
    prod->onSegment([&](SegmentEvent&) { inProducersHook = P->state(); });
    other->onSegment([&](SegmentEvent&) {
        EXPECT_EQ(P->state(), ProductState::Producing) << "Complete before the final settlement";
        EXPECT_EQ(range->state(), RangeState::Uploading) << "Published before the final settlement";
        during = f.d().record(f.admit(), readerOf(), bindP(P));
        f.t->raiseUnscoped("late, after the producer's hook");
    });
    SegmentRef both[] = {{prod, 0}, {other, 0}};
    const Serial s = f.d().submit(both);
    ASSERT_NE(s, 0u);
    EXPECT_EQ(range->uploadSerial(), s);
    Completion done;
    prod->onDone([&](const Completion& c) { done = c; });
    f.t->completeAll();
    EXPECT_EQ(inProducersHook, ProductState::Producing);
    EXPECT_THROW(f.d().wait(s), SubmissionFailed);
    EXPECT_EQ(P->state(), ProductState::Failed);
    EXPECT_EQ(range->state(), RangeState::Failed);
    EXPECT_EQ(done.outcome, Outcome::Failed) << "the producer's onDone, after the final settlement";
    ASSERT_TRUE(during && during->state() == RecordingState::Recording) << (during ? during->refusal() : "");
    ASSERT_TRUE(Fixture::recordAll(*during, readerOf()));
    const uint64_t before = f.d().errorCount();
    const Serial sd = f.submitAll(during);
    ASSERT_NE(sd, 0u);
    f.t->completeAll();
    try {
        f.d().wait(sd);
        ADD_FAILURE() << "a reader of a failed product completed";
    } catch (const SubmissionFailed& e) {
        EXPECT_EQ(e.outcome, Outcome::Invalidated);
    }
    auto after = f.d().record(f.admit(), readerOf(), bindP(P));
    EXPECT_EQ(after->state(), RecordingState::Refused);
    auto pinner = f.d().record(f.admit(), oneCompute());
    EXPECT_FALSE(pinner->pin(range).ok()) << "a range whose carrier failed is pinned";
    EXPECT_EQ(f.d().errorCount(), before) << "none of the dependents' refusals is counted";
}

// The injection inside the carrying submission's onDone: onDone runs after the final settlement, so the error is no
// longer that submission's. Its products and copies stay as settled, Complete and Published, its completion Completed:
// the record agrees with them, and the error is pending for the next submission of work.
TEST(Delivery, AnErrorInsideOnDoneComesAfterTheSettlement) {
    Fixture f;
    auto P = productP(f.d());
    auto range = f.d().allocate(f.d().residentBudget(), 256, "lut");
    auto staged = f.d().stage(range);
    ASSERT_TRUE(staged->commit());
    auto prod = f.record(f.admit(), producerOf(), bindP(P));
    ProductState atDone = ProductState::Refused;
    RangeState rangeAtDone = RangeState::Refused;
    prod->onDone([&](const Completion&) {
        atDone = P->state(), rangeAtDone = range->state();
        f.t->raiseUnscoped("inside onDone");
    });
    const Serial s = f.submitAll(prod);
    f.t->completeAll();
    EXPECT_EQ(atDone, ProductState::Complete) << "onDone ran before the final settlement";
    EXPECT_EQ(rangeAtDone, RangeState::Published);
    EXPECT_EQ(f.d().wait(s).outcome, Outcome::Completed);
    EXPECT_EQ(P->state(), ProductState::Complete);
    const IncidentRead rd = f.d().errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_TRUE(rd.incidents[0].pendingNext);
    auto reader = f.record(f.admit(), readerOf(), bindP(P));
    ASSERT_EQ(reader->state(), RecordingState::Recording) << reader->refusal();
    const Serial sr = f.submitAll(reader);
    f.t->completeAll();
    EXPECT_THROW(f.d().wait(sr), SubmissionFailed) << "the next submission carries it";
}

// mixed-pack-innocent-head: a pack of an innocent producer, a producer its owner rejects (an overflow, no incident),
// and a reader of the rejected one. The innocent segment is final and untouched: Completed, its product Complete with
// the bytes it has alone, its onDone Completed; the dependent is Invalidated, uncounted, in the pack and in a later
// one; the submission is Failed with no incident. Either order of the two producers.
TEST(Delivery, MixedPackInnocentHead) {
    for (bool rejectedFirst : {false, true}) {
        SCOPED_TRACE(rejectedFirst ? "the rejected producer first" : "the innocent producer first");
        Fixture f;
        auto A = productP(f.d(), "a"), B = productP(f.d(), "b");
        // The innocent producer alone, for its bytes.
        auto alone = f.record(f.admit(), producerOf(), bindP(A));
        auto writeA = [&](Recording& r) {
            std::span<std::byte> b = f.t->bytes(r, 0);
            for (size_t i = 0; i < b.size(); ++i) b[i] = std::byte(i * 7 + 3);
        };
        writeA(*alone);
        const Serial sa = f.submitAll(alone);
        f.t->completeAll();
        ASSERT_EQ(f.d().wait(sa).outcome, Outcome::Completed);
        auto A2 = productP(f.d(), "a2");
        auto innocent = f.record(f.admit(4 * KiB), producerOf(), bindP(A2));
        writeA(*innocent);
        auto rejected = f.record(f.admit(4 * KiB), producerOf(), bindP(B));
        auto dependent = f.record(f.admit(4 * KiB), readerOf(), bindP(B));  // bound to B's producer
        auto later = f.record(f.admit(4 * KiB), readerOf(), bindP(B));
        rejected->onSegment([](SegmentEvent& e) { e.reject("the pool overflowed"); });
        Outcome innocentSeg = Outcome::Failed, dependentSeg = Outcome::Completed;
        innocent->onSegment([&](SegmentEvent& e) { innocentSeg = e.completion().outcome; });
        dependent->onSegment([&](SegmentEvent& e) { dependentSeg = e.completion().outcome; });
        Completion innocentDone;
        innocent->onDone([&](const Completion& c) { innocentDone = c; });
        std::vector<SegmentRef> pack;
        if (rejectedFirst) pack = {{rejected, 0}, {innocent, 0}, {dependent, 0}};
        else pack = {{innocent, 0}, {rejected, 0}, {dependent, 0}};
        const Serial s = f.d().submit(pack);
        ASSERT_NE(s, 0u);
        Completion c;
        f.d().onComplete(s, [&](const Completion& x) { c = x; });
        f.t->completeAll();
        EXPECT_EQ(c.outcome, Outcome::Failed);
        EXPECT_TRUE(c.incidents.empty()) << "a rejection is a verdict, not an incident";
        EXPECT_EQ(innocentSeg, Outcome::Completed);
        EXPECT_EQ(innocentDone.outcome, Outcome::Completed);
        EXPECT_EQ(A2->state(), ProductState::Complete) << "the innocent neighbour's product was touched";
        EXPECT_EQ(B->state(), ProductState::Failed);
        EXPECT_EQ(dependentSeg, Outcome::Invalidated) << "a reader of the rejected recording is not Completed";
        const Serial sl = f.submitAll(later);
        ASSERT_NE(sl, 0u) << later->refusal();
        f.t->completeAll();
        try {
            f.d().wait(sl);
            ADD_FAILURE() << "the later dependent completed";
        } catch (const SubmissionFailed& e) {
            EXPECT_EQ(e.outcome, Outcome::Invalidated);
        }
        EXPECT_EQ(f.d().errorCount(), 0u);
        // The innocent product reads clean afterwards, with the bytes the same producer gives alone: each read through
        // a fresh reader bound to it, after the settlement and before that reader completes (a product's bytes are
        // reachable on the trace device only through a live recording that binds it).
        auto readAlone = f.record(f.admit(4 * KiB), readerOf(), bindP(A));
        auto readPacked = f.record(f.admit(4 * KiB), readerOf(), bindP(A2));
        ASSERT_EQ(readPacked->state(), RecordingState::Recording) << readPacked->refusal();
        const Serial sra = f.submitAll(readAlone), srp = f.submitAll(readPacked);
        const std::span<std::byte> aloneBytes = f.t->bytes(*readAlone, 0), packed = f.t->bytes(*readPacked, 0);
        ASSERT_EQ(aloneBytes.size(), 256u);
        ASSERT_EQ(packed.size(), 256u);
        EXPECT_TRUE(std::equal(packed.begin(), packed.end(), aloneBytes.begin(), aloneBytes.end()))
            << "the innocent neighbour's bytes differ from its producer's alone";
        f.t->completeAll();
        EXPECT_EQ(f.d().wait(sra).outcome, Outcome::Completed);
        EXPECT_EQ(f.d().wait(srp).outcome, Outcome::Completed);
    }
}

// empty-after-refusal: a producer refused at record leaves its product Empty, and a reader of it is refused at record,
// counted (its caller could know); recorded behind a producer, it is accepted.
TEST(Delivery, EmptyAfterRefusal) {
    Fixture f;
    auto P = productP(f.d());
    auto gone = f.admit();
    gone->release();
    auto refused = f.d().record(gone, producerOf(), bindP(P));
    ASSERT_EQ(refused->state(), RecordingState::Refused);
    EXPECT_EQ(P->state(), ProductState::Empty);
    const uint64_t before = f.d().errorCount();
    auto reader = f.d().record(f.admit(), readerOf(), bindP(P));
    EXPECT_EQ(reader->state(), RecordingState::Refused);
    EXPECT_EQ(reader->lists(), 0u);
    EXPECT_NE(reader->refusal().find("product 'p', which nothing had produced"), std::string::npos) << reader->refusal();
    EXPECT_EQ(f.d().errorCount(), before + 1);
    EXPECT_EQ(f.d().errors(before).incidents.at(0).code, int64_t(LayerRule::Record));
    auto prod = f.record(f.admit(), producerOf(), bindP(P));
    auto again = f.record(f.admit(), readerOf(), bindP(P));
    EXPECT_EQ(again->state(), RecordingState::Recording) << again->refusal();
    ASSERT_NE(f.submitAll(prod), 0u);
    ASSERT_NE(f.submitAll(again), 0u);
    f.t->completeAll();
    EXPECT_EQ(f.d().errorCount(), before + 1);
}

// cross-instance-reader: a reader of another producer's product, the producer rejected before the reader binds (refused
// at record, uncounted), after it binds (Invalidated at submit), after both are submitted (Invalidated at completion),
// and replaced by a new producer while the reader waits (Invalidated: bound to the generation that failed).
TEST(Delivery, CrossInstanceReader) {
    Fixture f;
    const auto reject = [](SegmentEvent& e) { e.reject("overflow"); };
    const auto invalidated = [&](Serial s) {
        try {
            f.d().wait(s);
        } catch (const SubmissionFailed& e) {
            return e.outcome == Outcome::Invalidated;
        }
        return false;
    };
    {  // before bind
        auto P = productP(f.d());
        auto prod = f.record(f.admit(4 * KiB), producerOf(), bindP(P));
        prod->onSegment(reject);
        f.submitAll(prod);
        f.t->completeAll();
        ASSERT_EQ(P->state(), ProductState::Failed);
        auto r = f.d().record(f.admit(4 * KiB), readerOf(), bindP(P));
        EXPECT_EQ(r->state(), RecordingState::Refused);
        EXPECT_NE(r->refusal().find("which had failed when this recording bound it"), std::string::npos) << r->refusal();
    }
    {  // after bind
        auto P = productP(f.d());
        auto prod = f.record(f.admit(4 * KiB), producerOf(), bindP(P));
        auto r = f.record(f.admit(4 * KiB), readerOf(), bindP(P));
        prod->onSegment(reject);
        f.submitAll(prod);
        f.t->completeAll();
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u) << r->refusal();
        f.t->completeAll();
        EXPECT_TRUE(invalidated(s));
    }
    {  // after submit
        auto P = productP(f.d());
        auto prod = f.record(f.admit(4 * KiB), producerOf(), bindP(P));
        auto r = f.record(f.admit(4 * KiB), readerOf(), bindP(P));
        prod->onSegment(reject);
        f.submitAll(prod);
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u) << r->refusal();
        f.t->completeAll();
        EXPECT_TRUE(invalidated(s));
    }
    {  // replaced while the reader waits
        auto P = productP(f.d());
        auto prod = f.record(f.admit(4 * KiB), producerOf(), bindP(P));
        auto r = f.record(f.admit(4 * KiB), readerOf(), bindP(P));
        prod->drop();
        ASSERT_EQ(P->state(), ProductState::Failed);
        auto prod2 = f.record(f.admit(4 * KiB), producerOf(), bindP(P));
        ASSERT_EQ(P->state(), ProductState::Producing);
        f.submitAll(prod2);
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u) << r->refusal();
        f.t->completeAll();
        EXPECT_TRUE(invalidated(s));
        EXPECT_EQ(P->state(), ProductState::Complete) << "the new generation";
    }
    EXPECT_EQ(f.d().errorCount(), 0u) << "a dependent of another's failure counts nothing";
}

// debt-ride: a copy queued with no serial rides the next submission of work, whoever's, which uploadSerial names; a
// commit with nothing to commit and a refused submit carry nothing; flushUploads' own submission and the transfer
// queue's carry theirs.
TEST(Delivery, DebtRide) {
    Fixture f;
    auto range = f.d().allocate(f.d().residentBudget(), 256, "lut");
    EXPECT_EQ(range->uploadSerial(), 0u);
    auto staged = f.d().stage(range);
    ASSERT_TRUE(staged->commit());
    EXPECT_EQ(range->state(), RangeState::Uploading);
    EXPECT_EQ(range->uploadSerial(), 0u) << "queued: no carrier yet";
    EXPECT_FALSE(staged->commit()) << "nothing to commit";
    EXPECT_EQ(range->uploadSerial(), 0u);
    // A refused submit carries nothing.
    auto r = f.record(f.admit(), oneCompute());
    EXPECT_EQ(f.submit(r, 1), 0u);
    EXPECT_EQ(range->uploadSerial(), 0u);
    auto carrier = f.record(f.admit(), oneCompute());
    const Serial s = f.submitAll(carrier);
    EXPECT_EQ(range->uploadSerial(), s);
    f.t->completeAll();
    EXPECT_EQ(range->state(), RangeState::Published);
    EXPECT_EQ(range->uploadSerial(), s) << "it stays";
    // flushUploads' own.
    auto r2 = f.d().allocate(f.d().residentBudget(), 256, "lut2");
    auto st2 = f.d().stage(r2);
    ASSERT_TRUE(st2->commit());
    const Serial fl = f.d().flushUploads();
    EXPECT_EQ(r2->uploadSerial(), fl);
    f.t->completeAll();
    EXPECT_EQ(r2->state(), RangeState::Published);
    // The transfer queue takes it at once.
    DeviceOptions o;
    o.transferQueue = true;
    o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = 64 * KiB;
    DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
    facts.transferQueue = true;
    Fixture g;
    g.t = TraceDevice::create(DeviceClass::VulkanCore, facts, o);
    auto r3 = g.d().allocate(g.d().residentBudget(), 512, "lut3");
    auto st3 = g.d().stage(r3);
    ASSERT_TRUE(st3->commit());
    const auto pending = g.t->pending();
    ASSERT_EQ(pending.size(), 1u);
    EXPECT_EQ(r3->uploadSerial(), pending[0]);
    g.t->completeAll();
    EXPECT_EQ(r3->state(), RangeState::Published);
}

// The readback hold: given only inside the hook of the segment holding the slot's last write, for a slot its frame
// does not keep; it takes the frame's readback chunk out of reuse, and keeps it charged to the frame's budget past the
// frame's finish until the last drop, which answers a waiting admission.
TEST(Delivery, AReadbackHoldKeepsItsChunkChargedAndUnreusedUntilItsDrop) {
    Fixture f(DeviceClass::VulkanCore, units());
    Builder b;
    const uint32_t rb = b.readback(4096);
    b.fill(rb);
    const PassGraph g = b.build();
    auto frame = f.admit(0, 0, 8 * kUnit);
    auto r = f.record(frame, g);
    std::unique_ptr<ReadbackHold> hold, outside;
    uint64_t addressHeld = 0;
    r->onSegment([&](SegmentEvent&) {
        const auto bytes = r->readback(rb);
        hold = r->holdReadback(rb).hold;
        ASSERT_TRUE(hold);
        EXPECT_EQ(hold->slot(), rb);
        EXPECT_EQ(hold->bytes().data(), bytes.data());
        EXPECT_EQ(hold->bytes().size(), 4096u);
        addressHeld = reinterpret_cast<uint64_t>(bytes.data());
    });
    EXPECT_FALSE(r->holdReadback(rb).hold) << "outside the hook";
    std::memset(f.t->bytes(*r, rb).data(), 0x5a, 4096);
    f.submitAll(r);
    f.t->completeAll();
    ASSERT_TRUE(hold);
    EXPECT_FALSE(r->holdReadback(rb).hold) << "after the hook";
    // A later graph of the same frame takes nothing of the held chunk (it grows past it).
    auto later = f.record(frame, g);
    ASSERT_EQ(later->state(), RecordingState::Recording) << later->refusal();
    const uint64_t laterAddress = reinterpret_cast<uint64_t>(f.t->bytes(*later, rb).data());
    EXPECT_NE(laterAddress, addressHeld) << "a held chunk took a new slot";
    f.submitAll(later);
    f.t->completeAll();
    later.reset(), r.reset();
    frame->release();
    frame.reset();
    EXPECT_EQ(std::to_integer<int>(hold->bytes()[100]), 0x5a) << "the held bytes changed";
    EXPECT_EQ(f.d().frameBudget().used(), 8 * kUnit) << "the held chunk stays charged past the frame's finish";
    // An admission that needs that room waits, and the drop (from another thread) answers it.
    Reservation big;
    big.scratch = 60 * kUnit;
    Admission a = f.d().admit(f.d().frameBudget(), big);
    ASSERT_FALSE(a.frame);
    ASSERT_FALSE(a.refused.never()) << a.what;
    std::atomic<int> called{0}, returned{0};
    f.d().frameBudget().whenRoom(a.refused.ticket(), [&] { ++called; });
    f.d().frameBudget().whenRoom(roomTicket(f.d(), f.d().frameBudget()), [&] { ++returned; });  // its root's room
    EXPECT_EQ(called.load(), 0);
    std::thread([&] { hold.reset(); }).join();
    EXPECT_EQ(returned.load(), 1) << "the drop was no real return";
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
    // The budget has room now; the pool's idle chunks (the held one among them) are in the way: the retry's batch
    // sends them to their free (gpu.h, "Release", "Room"), and after the reclaim the next retry is admitted.
    f.d().reclaim();
    EXPECT_EQ(called.load(), 1) << "the waiting admission was not answered";
    Admission retry = f.d().admit(f.d().frameBudget(), big);
    if (!retry.frame) {
        ASSERT_FALSE(retry.refused.never()) << retry.what;
        f.d().reclaim();
        retry = f.d().admit(f.d().frameBudget(), big);
    }
    EXPECT_TRUE(retry.frame) << retry.what;
}

// What a hold keeps charged (gpu.h, ReadbackHold::chunkCharge and chunk): the charge is its chunk's, so two holds on
// slots of one chunk name the same chunk and the whole chunk's bytes, and after the frame's finish the budget counts
// that figure once, until the last of them drops.
TEST(Delivery, TwoReadbackHoldsInOneChunkNameOneChunkAndOneCharge) {
    Fixture f;
    Budget& budget = f.d().frameBudget();
    Builder b;
    const uint32_t first = b.readback(256), second = b.readback(512);
    b.fill(first);
    b.fill(second);
    const PassGraph g = b.build();
    auto frame = f.admit(0, 0, 8 * KiB);
    auto r = f.record(frame, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    std::unique_ptr<ReadbackHold> a, c;
    r->onSegment([&](SegmentEvent&) {
        if (!a) a = r->holdReadback(first).hold;
        if (!c) c = r->holdReadback(second).hold;
    });
    f.submitAll(r);
    f.t->completeAll();
    ASSERT_TRUE(a && c);
    EXPECT_NE(a->chunk(), 0u);
    EXPECT_EQ(a->chunk(), c->chunk()) << "two holds in one chunk named two chunks";
    EXPECT_EQ(a->chunkCharge(), 8 * KiB) << "the whole chunk, not the slot";
    EXPECT_EQ(c->chunkCharge(), 8 * KiB);
    EXPECT_EQ(frame->reserved(), 8 * KiB) << "while the frame lives the charge is the frame's";
    EXPECT_EQ(budget.used(), 8 * KiB);
    r.reset();
    frame->release();
    frame.reset();
    EXPECT_EQ(budget.used(), a->chunkCharge()) << "the sum over distinct chunks: one charge for two holds";
    const uint64_t id = c->chunk(), charge = c->chunkCharge();
    a.reset();
    EXPECT_EQ(budget.used(), 8 * KiB) << "a drop that was not the chunk's last credited it";
    EXPECT_EQ(c->chunk(), id) << "a hold's chunk moved in its life";
    EXPECT_EQ(c->chunkCharge(), charge) << "a hold's charge moved in its life";
    c.reset();
    EXPECT_EQ(budget.used(), 0u) << "the last drop did not credit the chunk";
}

// Holds in two chunks are two charges under two ids. A last drop while its frame lives credits nothing (the chunk is
// the frame's again, in its reservation); after the frames' finish the budget counts each chunk still held, whichever
// drops first. An id is not reused by a chunk held later.
TEST(Delivery, ReadbackHoldsInTwoChunksAreTwoChargesWhicheverDropsFirst) {
    Fixture f;
    Budget& budget = f.d().frameBudget();
    Builder b;
    const uint32_t rb = b.readback(256);
    b.fill(rb);
    const PassGraph g = b.build();
    auto hold = [&](const std::shared_ptr<Frame>& frame) {
        auto r = f.record(frame, g);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        std::unique_ptr<ReadbackHold> h;
        r->onSegment([&](SegmentEvent&) { h = r->holdReadback(rb).hold; });
        f.submitAll(r);
        f.t->completeAll();
        return h;
    };
    auto one = f.admit(0, 0, 8 * KiB), two = f.admit(0, 0, 16 * KiB), three = f.admit(0, 0, 8 * KiB);
    auto h1 = hold(one), h2 = hold(two), h3 = hold(three);
    ASSERT_TRUE(h1 && h2 && h3);
    EXPECT_NE(h1->chunk(), h2->chunk());
    EXPECT_NE(h1->chunk(), h3->chunk());
    EXPECT_NE(h2->chunk(), h3->chunk());
    EXPECT_EQ(h1->chunkCharge(), 8 * KiB);
    EXPECT_EQ(h2->chunkCharge(), 16 * KiB);
    const uint64_t gone = h3->chunk();
    EXPECT_EQ(budget.used(), 32 * KiB);
    h3.reset();  // its frame lives: the chunk is the frame's again, and nothing is credited
    EXPECT_EQ(budget.used(), 32 * KiB) << "a last drop inside its frame's life credited the budget";
    EXPECT_EQ(three->reserved(), 8 * KiB);
    auto again = hold(three);  // the same frame holds the chunk again: the same charge under the same id
    ASSERT_TRUE(again);
    EXPECT_EQ(again->chunk(), gone);
    again.reset();
    one->release(), two->release(), three->release();
    one.reset(), two.reset(), three.reset();
    EXPECT_EQ(budget.used(), h1->chunkCharge() + h2->chunkCharge()) << "the sum over the chunks still held";
    auto four = f.admit(0, 0, 8 * KiB);  // takes the idle chunk `three` gave back
    auto h4 = hold(four);
    ASSERT_TRUE(h4);
    EXPECT_NE(h4->chunk(), gone) << "a chunk held by a later frame took an id that was used before";
    EXPECT_NE(h4->chunk(), h1->chunk());
    EXPECT_NE(h4->chunk(), h2->chunk());
    four->release();
    four.reset();
    EXPECT_EQ(budget.used(), h1->chunkCharge() + h2->chunkCharge() + h4->chunkCharge());
    h2.reset();  // the larger first
    EXPECT_EQ(budget.used(), h1->chunkCharge() + h4->chunkCharge());
    h1.reset();
    EXPECT_EQ(budget.used(), h4->chunkCharge());
    h4.reset();
    EXPECT_EQ(budget.used(), 0u);
}

// A chunk lent beyond its frame's charge (a larger idle chunk served at the pool's bound) is charged the rest as it is
// first held, before the hold is granted: the hold's figure is the whole chunk from its first reading, the frame's
// reservation has it, and it is what the budget counts after the frame's finish and credits at the drop.
TEST(Delivery, AReadbackHoldOnALentChunkIsChargedTheWholeChunkFromItsGrant) {
    Fixture f(DeviceClass::VulkanCore, units());
    Budget& budget = f.d().frameBudget();
    {  // the pool at its bound with two idle readback chunks, 48 and 16 units
        auto big = f.admit(0, 0, 48 * kUnit), small = f.admit(0, 0, 16 * kUnit);
        ASSERT_TRUE(big && small);
        big->release(), small->release();
    }
    auto frame = f.admit(0, 0, 8 * kUnit);  // lent the 16-unit chunk at the bound, charged 8 units
    ASSERT_TRUE(frame);
    ASSERT_EQ(frame->reserved(), 8 * kUnit);
    ASSERT_EQ(frame->held(), 16 * kUnit) << "the frame was to be lent the idle 16-unit chunk";
    ASSERT_EQ(budget.used(), 8 * kUnit);
    Builder b;
    const uint32_t rb = b.readback(256);
    b.fill(rb);
    const PassGraph g = b.build();
    auto r = f.record(frame, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    std::unique_ptr<ReadbackHold> h;
    uint64_t chargeInHook = 0, usedInHook = 0;
    r->onSegment([&](SegmentEvent&) {
        h = r->holdReadback(rb).hold;
        if (h) chargeInHook = h->chunkCharge(), usedInHook = budget.used();
    });
    f.submitAll(r);
    f.t->completeAll();
    ASSERT_TRUE(h);
    EXPECT_EQ(chargeInHook, 16 * kUnit) << "the figure at the grant was not the whole chunk";
    EXPECT_EQ(usedInHook, 16 * kUnit) << "the rest was not charged before the hold was granted";
    EXPECT_EQ(frame->reserved(), 16 * kUnit) << "while the frame lives the charge is the frame's";
    r.reset();
    frame->release();
    frame.reset();
    EXPECT_EQ(h->chunkCharge(), 16 * kUnit);
    EXPECT_EQ(budget.used(), h->chunkCharge());
    h.reset();
    EXPECT_EQ(budget.used(), 0u);
}

// A slot its frame keeps is not held (a later graph of the frame may write it); a frame not yet finished gets the
// chunk back at the drop.
TEST(Delivery, AKeptSlotIsNotHeldAndADropBeforeTheFinishGivesTheChunkBack) {
    Fixture f;
    Builder kb;
    const uint32_t kept = kb.readback(256, 7);
    kb.fill(kept);
    kb.slot(kept).kept = true;
    const PassGraph kg = kb.build();
    auto frame = f.admit(0, 0, 8 * KiB);
    auto r = f.record(frame, kg);
    bool refused = false;
    r->onSegment([&](SegmentEvent&) { refused = !r->holdReadback(kept).hold && !r->readback(kept).empty(); });
    f.submitAll(r);
    f.t->completeAll();
    EXPECT_TRUE(refused) << "a kept slot was held (or its readback was empty)";
    Builder b;
    const uint32_t rb = b.readback(256);
    b.fill(rb);
    const PassGraph g = b.build();
    auto frame2 = f.admit(0, 0, 8 * KiB);
    auto a = f.record(frame2, g);
    std::unique_ptr<ReadbackHold> hold;
    a->onSegment([&](SegmentEvent&) { hold = a->holdReadback(rb).hold; });
    f.submitAll(a);
    f.t->completeAll();
    ASSERT_TRUE(hold);
    const uint64_t first = reinterpret_cast<uint64_t>(hold->bytes().data());
    a.reset();
    hold.reset();  // the frame lives: its chunk is its own again
    auto c = f.record(frame2, g);
    EXPECT_EQ(reinterpret_cast<uint64_t>(f.t->bytes(*c, rb).data()), first) << "the chunk was not given back";
    f.submitAll(c);
    f.t->completeAll();
    c.reset();
    frame->release(), frame2->release();
}

// Budget::setLimit: raising it answers a waiter; lowering it revokes nothing held and refuses new charges until the
// use is under it; an admission waiting is called (a marked change), and its retry, now larger than the limit, is
// answered never; a growth that is larger is refused.
TEST(Delivery, ABudgetsLimitMovesUnderItsHolders) {
    Fixture f(DeviceClass::VulkanCore, units());
    Budget& fb = f.d().frameBudget();
    ASSERT_EQ(fb.limit(), 64 * kUnit);
    auto held = f.admit(48 * kUnit);
    Reservation r32;
    r32.scratch = 32 * kUnit;
    Admission w = f.d().admit(fb, r32);
    ASSERT_FALSE(w.frame || w.refused.never()) << w.what;
    std::atomic<int> raised{0};
    fb.whenRoom(w.refused.ticket(), [&] { ++raised; });
    fb.setLimit(128 * kUnit);  // a real return
    EXPECT_EQ(raised.load(), 1);
    Admission got = f.d().admit(fb, r32);
    ASSERT_TRUE(got.frame) << got.what;
    // Lowered under what is held: nothing revoked.
    fb.setLimit(40 * kUnit);
    EXPECT_EQ(held->reserved(), 48 * kUnit);
    EXPECT_EQ(fb.used(), 80 * kUnit);
    Reservation r8;
    r8.scratch = 8 * kUnit;
    Admission small = f.d().admit(fb, r8);
    ASSERT_FALSE(small.frame || small.refused.never()) << "a new charge over the lowered limit: " << small.what;
    std::atomic<int> smallCalled{0};
    fb.whenRoom(small.refused.ticket(), [&] { ++smallCalled; });
    // A waiting admission now larger than the limit: never.
    Admission bigger = f.d().admit(fb, r32);
    ASSERT_FALSE(bigger.frame || bigger.refused.never()) << bigger.what;
    std::atomic<int> biggerCalled{0};
    fb.whenRoom(bigger.refused.ticket(), [&] { ++biggerCalled; });
    fb.setLimit(24 * kUnit);
    EXPECT_EQ(biggerCalled.load(), 1) << "an admission that can never fit was not answered";
    EXPECT_TRUE(f.d().admit(fb, r32).refused.never());
    // The lowered limit is a marked change: the small one is called too (by scope, gpu.h "Release", "Room"); its
    // retry waits again, and the raised limit calls it.
    EXPECT_EQ(smallCalled.load(), 1);
    small = f.d().admit(fb, r8);
    ASSERT_FALSE(small.frame || small.refused.never()) << small.what;
    std::atomic<int> smallAgain{0};
    fb.whenRoom(small.refused.ticket(), [&] { ++smallAgain; });
    // A growth waiting that the lowered limit can never hold: refused.
    fb.setLimit(128 * kUnit);
    EXPECT_EQ(smallAgain.load(), 1);
    std::atomic<int> growthAnswer{-1};
    ASSERT_EQ(held->grow(0, 56 * kUnit, [&](bool granted, const std::string&) { growthAnswer = granted; }),
              Grow::Waiting);
    fb.setLimit(64 * kUnit);
    EXPECT_EQ(growthAnswer.load(), 0) << "a growth larger than the lowered limit was not refused";
    got.frame->release();
    held->release();
    EXPECT_EQ(fb.used(), 0u);
}
// The completion window is published with the delivery it belongs to: inside the onDone of the submission whose
// serial takes an old one's slot, that old serial still answers as itself (its own outcome, never the newer one's),
// from a completion waiter and from a wait on another thread. (The fix wave's finding 1: the window's slot was written
// before onDone ran, while answer() still read it by the old delivered serial.)
TEST(Delivery, AnOldSerialAnswersAsItselfInsideTheOnDoneOfTheSerialTakingItsSlot) {
    Fixture f;
    const Serial first = f.d().submit({});
    ASSERT_TRUE(f.t->complete(first, true, "a fault"));
    for (uint32_t i = 0; i + 2 < completions::kWindow + 1; ++i) f.d().mark();  // serials 2 .. kWindow
    const PassGraph g = oneCompute();
    auto r = f.record(f.admit(), g);
    Serial seenSerial = 0;
    Outcome seenOutcome = Outcome::Completed;
    bool threw = false, completedInstead = false;
    r->onDone([&](const Completion&) {
        f.d().onComplete(first, [&](const Completion& c) { seenSerial = c.serial, seenOutcome = c.outcome; });
        std::thread([&] {
            try {
                completedInstead = f.d().wait(first).outcome == Outcome::Completed;
            } catch (const SubmissionFailed&) {
                threw = true;
            }
        }).join();
    });
    const Serial s = f.submitAll(r);
    ASSERT_EQ(s % completions::kWindow, first % completions::kWindow) << "the case needs the slot shared";
    ASSERT_TRUE(f.t->complete(s));
    f.d().wait(f.d().mark());
    EXPECT_EQ(seenSerial, first);
    EXPECT_EQ(seenOutcome, Outcome::Failed);
    EXPECT_TRUE(threw) << "a wait on the failed serial did not throw";
    EXPECT_FALSE(completedInstead);
}

// A held readback, taken in the hook of a recording of `frame` (one readback slot of `bytes`, filled).
std::unique_ptr<ReadbackHold> holdOne(Fixture& f, const std::shared_ptr<Frame>& frame, uint64_t bytes = 8 * KiB) {
    Builder b;
    const uint32_t rb = b.readback(bytes);
    b.fill(rb);
    const PassGraph g = b.build();
    auto r = f.record(frame, g);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    std::unique_ptr<ReadbackHold> h;
    r->onSegment([&](SegmentEvent&) { h = r->holdReadback(rb).hold; });
    f.submitAll(r);
    f.t->completeAll();
    return h;
}
uint64_t heldBytes(Fixture& f) {
    const auto st = f.t->framePool();
    return st.bytes - st.idleBytes;
}

// Each held chunk is charged for itself, the whole chunk, until its own drop, whatever its size against the frame's
// charge for it (a larger idle chunk served at the pool's bound) and whichever hold goes first. (The fix wave's finding
// 2: the charges were spread over the held chunks at the frame's finish, so a lent 48-unit chunk stayed held with
// nothing charged for it once the other hold was dropped.)
TEST(Delivery, EachHeldReadbackChunkIsChargedForItselfUntilItsDrop) {
    Fixture f(DeviceClass::VulkanCore, units());
    Budget& budget = f.d().frameBudget();
    {  // the pool at its bound with two idle readback chunks, 48 and 16 units
        auto big = f.admit(0, 0, 48 * kUnit), small = f.admit(0, 0, 16 * kUnit);
        big->release(), small->release();
    }
    ASSERT_EQ(f.t->framePool().idleBytes, 64 * kUnit);
    auto frame = f.admit(0, 0, 8 * kUnit);
    auto h1 = holdOne(f, frame, 8 * kUnit), h2 = holdOne(f, frame, 8 * kUnit);
    ASSERT_TRUE(h1 && h2);
    // Two chunks of one frame: two ids (ReadbackHold::chunk names the chunk, not the frame), each its own charge.
    EXPECT_NE(h1->chunk(), h2->chunk()) << "two held chunks of one frame shared an id";
    EXPECT_EQ(h1->chunkCharge() + h2->chunkCharge(), heldBytes(f));
    frame->release();
    frame.reset();
    EXPECT_EQ(budget.used(), heldBytes(f)) << "after the frame's finish";
    EXPECT_EQ(budget.used(), h1->chunkCharge() + h2->chunkCharge()) << "the sum over the distinct chunks";
    h1.reset();
    EXPECT_GT(heldBytes(f), 0u);
    EXPECT_EQ(budget.used(), heldBytes(f)) << "after the first drop";
    EXPECT_EQ(budget.used(), h2->chunkCharge()) << "the surviving chunk's own charge";
    h2.reset();
    EXPECT_EQ(heldBytes(f), 0u);
    EXPECT_EQ(budget.used(), 0u) << "after the last drop";
}

// A cursor at or past the count reads nothing and has lost nothing, at any value. (The fix wave's finding 6:
// errors(UINT64_MAX) wrapped the cursor to zero.)
TEST(Delivery, ACursorAtOrPastTheCountReadsNothingAndLosesNothing) {
    Fixture f;
    f.t->raiseUnscoped("one");
    for (uint64_t since : {uint64_t(1), uint64_t(5), ~uint64_t(0)}) {
        SCOPED_TRACE(since);
        const IncidentRead rd = f.d().errors(since);
        EXPECT_TRUE(rd.incidents.empty());
        EXPECT_EQ(rd.lost, 0u);
        EXPECT_EQ(rd.count, 1u);
        EXPECT_EQ(rd.firstHeld, 1u);
    }
}


// A chunk that goes idle while its root's pool is over a lowered limit marks pressure, so the reclaim step frees it
// past the floor it keeps otherwise. (The fix wave's finding 3: setLimit marked pressure once, and a chunk held then
// came back idle with none marked.)
TEST(Delivery, AChunkThatGoesIdleOverALoweredLimitIsFreedByTheReclaimStep) {
    Fixture f;
    {
        auto big = f.admit(0, 0, 64 * KiB);
        big->release();
    }
    auto frame = f.admit(0, 0, 8 * KiB);
    auto h = holdOne(f, frame);
    ASSERT_TRUE(h);
    frame->release();
    frame.reset();
    f.d().frameBudget().setLimit(4 * KiB);
    f.d().reclaim();  // the pressure setLimit marked, spent while the chunk is still held
    h.reset();
    f.d().reclaim();
    EXPECT_EQ(f.t->framePool().idleBytes, 0u) << "an idle chunk kept over the lowered limit";
}

// A hold refused because the rest of a lent chunk does not fit: a larger idle chunk served at the pool's bound, under a
// child budget too small for the whole chunk. The caller sees null, the readback keeps its default lifetime (readable
// in the hook, empty after it), and nothing more is charged: the frame's finish gives back all it held.
TEST(Delivery, AHoldWhoseLentChunkDoesNotFitIsRefusedAndChargesNothing) {
    Fixture f(DeviceClass::VulkanCore, units());
    Budget& root = f.d().frameBudget();
    Budget* child = root.child("small", 16 * kUnit);
    {
        auto big = f.admit(0, 0, 48 * kUnit);
        big->release();
    }
    auto filler = f.admit(16 * kUnit);  // the pool at its bound: the idle 48-unit chunk and this frame's 16 units
    Reservation rv;
    rv.readback = 8 * kUnit;
    Admission a = f.d().admit(*child, rv);
    ASSERT_TRUE(a.frame) << a.what;
    EXPECT_EQ(f.t->framePool().idleBytes, 0u) << "the 48-unit chunk was not lent at the bound";
    EXPECT_EQ(child->used(), 8 * kUnit);
    Builder b;
    const uint32_t rb = b.readback(8 * kUnit);
    b.fill(rb);
    const PassGraph g = b.build();
    auto r = f.record(a.frame, g);
    std::unique_ptr<ReadbackHold> h;
    bool readableInHook = false, called = false;
    r->onSegment([&](SegmentEvent&) {
        called = true;
        readableInHook = !r->readback(rb).empty();
        h = r->holdReadback(rb).hold;
    });
    f.submitAll(r);
    f.t->completeAll();
    ASSERT_TRUE(called);
    EXPECT_TRUE(readableInHook);
    EXPECT_FALSE(h) << "a hold whose chunk's rest does not fit the child budget was given";
    EXPECT_TRUE(r->readback(rb).empty()) << "the default lifetime: empty after the hook";
    EXPECT_EQ(child->used(), 8 * kUnit) << "the refused hold charged something";
    EXPECT_EQ(root.used(), 24 * kUnit);
    a.frame->release();
    a.frame.reset();
    r.reset();
    EXPECT_EQ(child->used(), 0u);
    EXPECT_EQ(root.used(), 16 * kUnit) << "only the filler's charge is left";
    EXPECT_EQ(f.t->framePool().idleBytes, 48 * kUnit) << "the lent chunk is idle again";
    filler->release();
}

// ---- Growth for placement (gpu.h, Frame::shortfall and Frame::grow(graph)) -----------------------------------------

// A frame's shortfall for a graph is what placing it adds beyond the frame's slack, by the placement record makes (its
// kind, first fit, alignment, fragmentation); a byte total cannot see it. These fill the frame's budget with a second
// frame, so that only a grant can give the graph its room. Where the grant's new chunk is of a kind the pool holds no
// idle chunk of, the budget is a child of a larger root, so that the pool's bound (the root's limit, idle chunks
// counted) does not refuse the chunk: that refusal is the device's, which a grant does not cover.

// The frame loop's case (N3): room left in the frame's scratch chunk, the graph needs a texture, the budget is full. By
// the byte total the frame has room (a growth of 0 is granted, and the record is refused for a new texture chunk); by
// placement it is short a texture chunk, its growth waits, is granted as the budget gets room, and the graph places
// with no record-time charge.
TEST(Budget, AGrowthForAGraphCoversItsPlacementNotItsBytes) {
    Fixture f(DeviceClass::VulkanCore, units(1024));
    Budget& b = *f.d().frameBudget().child("placement", 64 * kUnit);
    auto frame = f.d().admit(b, {16 * kUnit, 0, 0, 0, {}}).frame;
    auto filler = f.d().admit(b, {48 * kUnit, 0, 0, 0, {}}).frame;
    ASSERT_TRUE(frame && filler);
    ASSERT_EQ(b.used(), 64 * kUnit);
    Builder g;
    const uint32_t t = g.texture(kTexSampled | kTexStorage, Format::RGBA8Unorm, 16, 16);  // 1 KiB
    g.compute({{t, W, kStageCompute}});
    const PassGraph graph = g.build();
    // By the byte total it fits: the frame holds 16 units and uses none.
    ASSERT_LE(f.d().need(graph).total(), frame->reserved() - frame->used());
    EXPECT_EQ(frame->shortfall(graph), 1 * KiB) << "a texture chunk of its footprint, beyond a slack of 0";
    std::vector<std::string> calls;
    EXPECT_EQ(frame->grow(graph, [&](bool ok, const std::string& why) { calls.push_back(ok ? "granted" : why); }),
              Grow::Waiting);
    EXPECT_EQ(frame->reserved(), 16 * kUnit);
    EXPECT_TRUE(calls.empty());
    filler->release();
    EXPECT_EQ(calls, (std::vector<std::string>{"granted"}));
    EXPECT_EQ(frame->reserved(), 16 * kUnit + 1 * KiB);
    EXPECT_EQ(b.used(), 16 * kUnit + 1 * KiB);
    EXPECT_EQ(frame->shortfall(graph), 0u);
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), 16 * kUnit + 1 * KiB) << "a record-time charge after a grant";
    EXPECT_EQ(b.used(), 16 * kUnit + 1 * KiB);
}

// A graph that places as the frame is has a shortfall of 0, and its growth is granted at once with nothing charged,
// even behind a waiting growth on its budget.
TEST(Budget, AGraphThatPlacesHasNoShortfallAndItsGrowthChargesNothing) {
    Fixture f;
    Builder g;
    const uint32_t s = g.scratch(3 * KiB), t = g.texture(kTexSampled | kTexStorage, Format::RGBA8Unorm, 16, 16);
    const uint32_t rb = g.readback(1 * KiB);
    g.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    g.copy(s, rb);
    const PassGraph graph = g.build();
    const Reservation need = f.d().need(graph);
    Admission a = f.d().admit(f.d().frameBudget(), need);
    ASSERT_TRUE(a.frame) << a.what;
    f.d().frameBudget().setLimit(a.frame->reserved() + 32 * KiB);
    auto other = f.admit(32 * KiB);  // the budget whole
    ASSERT_TRUE(other);
    ASSERT_EQ(other->grow(kWholeFrame, 1 * KiB, {}), Grow::Waiting);
    const uint64_t used = f.d().frameBudget().used(), reserved = a.frame->reserved();
    EXPECT_EQ(a.frame->shortfall(graph), 0u);
    bool called = false;
    EXPECT_EQ(a.frame->grow(graph, [&](bool, const std::string&) { called = true; }), Grow::Granted);
    EXPECT_FALSE(called) << "a growth granted at once calls nothing";
    EXPECT_EQ(a.frame->reserved(), reserved);
    EXPECT_EQ(f.d().frameBudget().used(), used);
    auto r = f.record(a.frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(a.frame->reserved(), reserved);
    other->release();
}

// Two kinds short at once, each past 1 MiB, are granted in one step at one figure, and the graph places with no
// record-time charge. The figure is placement's own: with the grant, the first new chunk takes its size class (12.5%
// over its block), which the second must not then find short.
TEST(Budget, TwoKindsShortAtOnceAreGrantedInOneStep) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto frame = f.admit(1 * MiB);
    Builder g;
    const uint32_t s = g.scratch(512 * KiB);  // fits the scratch chunk
    const uint32_t t = g.texture(kTexSampled | kTexStorage, Format::RGBA8Unorm, 513, 512);  // 1 MiB + 2 KiB
    const uint32_t rb = g.readback(1 * MiB + 1);
    g.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    g.copy(s, rb);
    const PassGraph graph = g.build();
    const uint64_t sf = frame->shortfall(graph);
    const uint64_t tex = detail::alignUp(textureBytes(graph.slots[t].texture)), rbBytes = detail::alignUp(1 * MiB + 1);
    EXPECT_GE(sf, tex + rbBytes);
    EXPECT_LE(sf, detail::framepool::chunkSize(tex) + detail::framepool::chunkSize(rbBytes));
    Budget& b = f.d().frameBudget();
    const uint64_t used = b.used(), reserved = frame->reserved();
    int calls = 0;
    EXPECT_EQ(frame->grow(graph, [&](bool, const std::string&) { ++calls; }), Grow::Granted);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(frame->reserved() - reserved, sf);
    EXPECT_EQ(b.used() - used, sf);
    EXPECT_EQ(frame->shortfall(graph), 0u);
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved() - reserved, sf) << "a record-time charge after a grant";
    EXPECT_EQ(b.used() - used, sf);
}

// Fragmentation: the frame's free scratch adds up to the slot, but no free range holds it.
TEST(Budget, AShortfallSeesFragmentation) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(8 * kUnit);
    {
        Builder g1;  // four 2-unit slots; the second and the fourth kept, the others returned when it is done
        const uint32_t a = g1.scratch(2 * kUnit), b = g1.scratch(2 * kUnit);
        const uint32_t c = g1.scratch(2 * kUnit), d = g1.scratch(2 * kUnit);
        g1.slot(b).kept = g1.slot(d).kept = true;
        g1.compute({{a, W, kStageCompute}, {b, W, kStageCompute}, {c, W, kStageCompute}, {d, W, kStageCompute}});
        auto r = f.record(frame, g1.build());
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        f.submitAll(r);
        f.t->completeAll();
    }
    ASSERT_EQ(frame->used(), 4 * kUnit);
    auto filler = f.admit(56 * kUnit);
    Builder g2;
    const uint32_t s = g2.scratch(4 * kUnit);
    g2.compute({{s, W, kStageCompute}});
    const PassGraph graph = g2.build();
    ASSERT_LE(f.d().need(graph).total(), frame->reserved() - frame->used()) << "by its bytes it fits";
    EXPECT_EQ(frame->shortfall(graph), 4 * kUnit);
    // Recorded as it is, it is refused for a new chunk the full budget cannot hold, and the refusal names the figure.
    auto refused = f.record(frame, graph);
    ASSERT_EQ(refused->state(), RecordingState::Refused);
    EXPECT_NE(refused->refusal().find("shortfall is " + std::to_string(4 * kUnit) + " bytes"), std::string::npos)
        << refused->refusal();
    bool granted = false;
    EXPECT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { granted = ok; }), Grow::Waiting);
    filler->release();
    EXPECT_TRUE(granted);
    EXPECT_EQ(frame->reserved(), 12 * kUnit);
    // The filler's chunk went to its free for the open needs (the growth's room, the refused recording's chunk): the
    // pool has the room once the reclaim step completes it.
    f.d().reclaim();
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), 12 * kUnit);
    EXPECT_EQ(f.d().frameBudget().used(), 12 * kUnit);
}

// A served wait reruns its dry run under the serving hold: the frame's own recording, done meanwhile, returned the
// memory the graph needed, and the growth is granted at the figure it has then (here none), not the one it waited
// with.
TEST(Budget, AServedGrowthForAGraphIsServedAtItsFigureThen) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(8 * kUnit);
    Builder g1;
    const uint32_t a = g1.scratch(8 * kUnit);
    g1.compute({{a, W, kStageCompute}});
    auto first = f.record(frame, g1.build());
    ASSERT_EQ(first->state(), RecordingState::Recording) << first->refusal();
    f.submitAll(first);  // in flight: it holds the frame's scratch until it is done
    auto filler = f.admit(56 * kUnit);
    Builder g2;
    const uint32_t s = g2.scratch(8 * kUnit);
    g2.compute({{s, W, kStageCompute}});
    const PassGraph graph = g2.build();
    EXPECT_EQ(frame->shortfall(graph), 8 * kUnit);
    std::vector<bool> calls;
    EXPECT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { calls.push_back(ok); }), Grow::Waiting);
    f.t->completeAll();  // the first recording is done: its slot returns to the frame
    EXPECT_EQ(calls, (std::vector<bool>{true})) << "served as the frame's own memory came back";
    EXPECT_EQ(frame->reserved(), 8 * kUnit) << "served at the 8 units it waited with, not at its figure then";
    EXPECT_EQ(f.d().frameBudget().used(), 64 * kUnit);
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), 8 * kUnit);
    filler->release();
}

// The record-time charge stays as the backstop: its refusal names the graph's current shortfall, and one grow by that
// figure (here the byte form, for the frame as a whole) converges, past 1 MiB, where a chunk's size class differs from
// its block.
TEST(Budget, TheBackstopsRefusalNamesTheShortfallAndOneGrowByItConverges) {
    DeviceOptions o;
    o.budgets.frame = 64 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& b = *f.d().frameBudget().child("placement", 8 * MiB);
    auto frame = f.d().admit(b, {1 * MiB, 0, 0, 0, {}}).frame;
    auto filler = f.d().admit(b, {7 * MiB, 0, 0, 0, {}}).frame;
    ASSERT_TRUE(frame && filler);
    Builder g;
    const uint32_t s = g.scratch(4 * KiB);
    const uint32_t t = g.texture(kTexSampled | kTexStorage, Format::RGBA8Unorm, 513, 512);
    const uint32_t rb = g.readback(1 * MiB + 1);
    g.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    g.copy(s, rb);
    const PassGraph graph = g.build();
    auto refused = f.record(frame, graph);
    ASSERT_EQ(refused->state(), RecordingState::Refused);
    std::smatch m;
    const std::string text = refused->refusal();
    ASSERT_TRUE(std::regex_search(text, m, std::regex("shortfall is ([0-9]+) bytes"))) << text;
    const uint64_t figure = std::stoull(m[1].str());
    EXPECT_EQ(figure, frame->shortfall(graph));
    filler->release();
    const uint64_t reserved = frame->reserved();
    ASSERT_EQ(frame->grow(kWholeFrame, figure, {}), Grow::Granted);
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), reserved + figure) << "the grow by the refusal's figure did not converge";
    EXPECT_EQ(b.used(), frame->reserved());
}

// A readback hold dropped on a live frame makes its chunk usable again: a growth for a graph that fits that chunk, and
// waits while it is held, is served by the drop alone, with nothing charged.
TEST(Budget, ADroppedReadbackHoldServesAGrowthForAGraphThatFitsItsChunk) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(0, 0, 8 * kUnit);  // one readback chunk of 8 units
    std::unique_ptr<ReadbackHold> hold;
    {
        Builder g1;
        const uint32_t rb = g1.readback(256);
        g1.fill(rb);
        auto r = f.record(frame, g1.build());
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        r->onSegment([&](SegmentEvent&) { hold = r->holdReadback(rb).hold; });
        f.submitAll(r);
        f.t->completeAll();
        ASSERT_TRUE(hold);
    }
    auto filler = f.admit(56 * kUnit);
    ASSERT_EQ(f.d().frameBudget().used(), 64 * kUnit);
    Builder g2;
    const uint32_t rb = g2.readback(4 * kUnit);
    g2.fill(rb);
    const PassGraph graph = g2.build();
    ASSERT_EQ(frame->shortfall(graph), 4 * kUnit) << "a held chunk takes nothing new";
    std::vector<bool> calls;
    ASSERT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { calls.push_back(ok); }), Grow::Waiting);
    hold.reset();  // the frame lives: its chunk is its own again
    EXPECT_EQ(calls, (std::vector<bool>{true})) << "the drop did not serve the growth";
    EXPECT_EQ(frame->reserved(), 8 * kUnit);
    EXPECT_EQ(f.d().frameBudget().used(), 64 * kUnit);
    auto r = f.record(frame, graph);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), 8 * kUnit);
    filler->release();
}

// The least figure that places the graph, not the first one a rising walk meets: a larger early chunk may absorb later
// slots, so a figure past the least one can also place. Each case is granted on a budget with exactly that much room,
// and records with no more charged. The frame holds no scratch chunk and no slack.
void leastFigurePlaces(const std::vector<uint64_t>& scratch, uint64_t least) {
    DeviceOptions o;
    o.budgets.frame = 256 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Reservation r;
    r.textures = 4 * KiB;
    Budget& b = *f.d().frameBudget().child("least", f.d().frameCharge(r) + least);
    auto frame = f.d().admit(b, r).frame;
    ASSERT_TRUE(frame);
    Builder g;
    for (const uint64_t bytes : scratch) g.compute({{g.scratch(bytes), W, kStageCompute}});
    const PassGraph graph = g.build();
    EXPECT_EQ(frame->shortfall(graph), least);
    const uint64_t reserved = frame->reserved();
    EXPECT_EQ(frame->grow(graph, {}), Grow::Granted) << "a budget with exactly the least figure's room";
    EXPECT_EQ(frame->reserved(), reserved + least);
    auto rec = f.record(frame, graph);
    ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    EXPECT_EQ(frame->reserved(), reserved + least) << "a record-time charge after a grant";
    EXPECT_EQ(b.used(), b.limit());
}

// Placed at their sizes the four need 36,860 KiB; at that reservation the second takes its size class and the fourth
// a chunk of its own (36,920 KiB); at 36,864 KiB the first takes its size class and holds the other three.
TEST(Budget, AGrowthForAGraphIsTheLeastFigureThatPlacesIt) {
    leastFigurePlaces({34816 * KiB, 1856 * KiB, 4 * KiB, 184 * KiB}, 36864 * KiB);
}

// Slots of at most 1 MiB grow a frame by their own bytes: a growth rounds none of them, as an admission's parts are.
// Were the first's chunk rounded, it would hold no more of the second and the least figure would be 192 KiB.
TEST(Budget, AGrowthForAGraphOfSmallSlotsTakesTheirBytes) {
    leastFigurePlaces({65 * KiB, 64 * KiB}, 129 * KiB);
}

// An admission's chunk is rounded and a growth's is not, on one frame: the budget is charged exactly the chunks the
// frame holds, the pool counts the same bytes, and all of it comes back at the finish. The frame's own slack, the
// rounding of its first chunk, is used before anything is grown.
TEST(Budget, AnAdmissionsRoundedChunkAndAGrowthsExactOneAreChargedWhatThePoolHolds) {
    DeviceOptions o;
    o.budgets.frame = 1 * MiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Budget& b = f.d().frameBudget();
    auto frame = f.admit(65 * KiB);
    ASSERT_TRUE(frame);
    const auto lent = [&] { return f.t->framePool().bytes - f.t->framePool().idleBytes; };
    const auto agree = [&](uint64_t bytes) {
        EXPECT_EQ(frame->reserved(), bytes);
        EXPECT_EQ(frame->held(), bytes);
        EXPECT_EQ(b.used(), bytes);
        EXPECT_EQ(lent(), bytes);
    };
    agree(128 * KiB);
    Builder g;
    for (uint64_t bytes : {65 * KiB, 63 * KiB, 70 * KiB}) g.compute({{g.scratch(bytes), W, kStageCompute}});
    const PassGraph graph = g.build();
    EXPECT_EQ(frame->shortfall(graph), 70 * KiB) << "the first two fill the rounded chunk";
    ASSERT_EQ(frame->grow(graph, {}), Grow::Granted);
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    agree(198 * KiB);
    f.submitAll(r);
    f.t->completeAll();
    frame->release();
    EXPECT_EQ(b.used(), 0u);
    EXPECT_EQ(lent(), 0u);
    EXPECT_EQ(f.t->framePool().idleBytes, 198 * KiB);
}

// The least figure sits at a size-class threshold rather than at a trial's requirement: placed at their sizes the
// three need 35.875 MiB + 512; there the second takes its size class (36 MiB + 256); at 36 MiB, the first's size class,
// the first's chunk holds the other two.
TEST(Budget, AGrowthForAGraphsLeastFigureMaySitAtASizeClass) {
    leastFigurePlaces({32 * MiB + 256, 1 * MiB + 256, 2 * MiB + 896 * KiB}, 36 * MiB);
}

// A frame released while its recordings are live refuses its waiting growth for a graph at the release: no later
// serve reports a grant for a frame that record() already refuses, even when one of its recordings gives back the
// memory the graph needed.
TEST(Budget, AReleasedFramesGrowthForAGraphIsRefusedNeverGranted) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(16 * kUnit);
    std::vector<std::shared_ptr<Recording>> live;
    for (int i = 0; i < 2; ++i) {
        Builder g;
        const uint32_t s = g.scratch(8 * kUnit);
        g.compute({{s, W, kStageCompute}});
        live.push_back(f.record(frame, g.build()));
        ASSERT_EQ(live.back()->state(), RecordingState::Recording) << live.back()->refusal();
        ASSERT_NE(f.submitAll(live.back()), 0u);
    }
    auto filler = f.admit(48 * kUnit);
    Builder g;
    const uint32_t s = g.scratch(8 * kUnit);
    g.compute({{s, W, kStageCompute}});
    const PassGraph graph = g.build();
    ASSERT_EQ(frame->shortfall(graph), 8 * kUnit);
    std::vector<bool> calls;
    ASSERT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { calls.push_back(ok); }), Grow::Waiting);
    frame->release();
    EXPECT_EQ(calls, (std::vector<bool>{false})) << "not refused at the release";
    ASSERT_TRUE(f.t->complete());  // the first recording is done: its 8 units return to the frame
    EXPECT_EQ(calls, (std::vector<bool>{false})) << "a released frame's growth was granted";
    f.t->completeAll();
    live.clear();
    filler->release();
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
}

// A graph that places as the frame is, asked for while the same frame's growth waits, is Granted with nothing charged,
// and the waiting growth is left as it was: served later at its own figure.
TEST(Budget, AGraphWithNoShortfallIsGrantedWhileItsFramesGrowthWaits) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(8 * kUnit);
    auto filler = f.admit(56 * kUnit);
    Builder big;
    const uint32_t b = big.scratch(16 * kUnit);
    big.compute({{b, W, kStageCompute}});
    const PassGraph bigGraph = big.build();
    std::vector<bool> calls;
    ASSERT_EQ(frame->grow(bigGraph, [&](bool ok, const std::string&) { calls.push_back(ok); }), Grow::Waiting);
    Builder small;
    const uint32_t s = small.scratch(4 * kUnit);
    small.compute({{s, W, kStageCompute}});
    const PassGraph smallGraph = small.build();
    ASSERT_EQ(frame->shortfall(smallGraph), 0u);
    bool called = false;
    EXPECT_EQ(frame->grow(smallGraph, [&](bool, const std::string&) { called = true; }), Grow::Granted);
    EXPECT_FALSE(called);
    EXPECT_EQ(frame->reserved(), 8 * kUnit);
    EXPECT_TRUE(calls.empty()) << "the waiting growth was answered";
    filler->release();
    EXPECT_EQ(calls, (std::vector<bool>{true})) << "the waiting growth was not left as it was";
    EXPECT_EQ(frame->reserved(), 24 * kUnit);
}

// A record refused for placement and one refused for physical memory are told apart without reading the text: the
// first is RefusalKind::Placement with the graph's shortfall, the second RefusalKind::Physical with none (a growth
// does not answer it), and its text names no shortfall.
TEST(Budget, APlacementRefusalAndAPhysicalOneAreToldApartByKind) {
    Builder g;
    const uint32_t t = g.texture(kTexSampled | kTexStorage, Format::RGBA8Unorm, 16, 16);  // 1 KiB
    g.compute({{t, W, kStageCompute}});
    const PassGraph graph = g.build();
    {
        // The budget is full: the new texture chunk is refused by the budget.
        Fixture f(DeviceClass::VulkanCore, units());
        auto frame = f.admit(16 * kUnit);
        auto filler = f.admit(48 * kUnit);
        auto r = f.record(frame, graph);
        ASSERT_EQ(r->state(), RecordingState::Refused);
        EXPECT_EQ(r->refusalKind(), RefusalKind::Placement) << r->refusal();
        EXPECT_EQ(r->refusalShortfall(), 1 * KiB);
        EXPECT_NE(r->refusal().find("shortfall is 1024 bytes"), std::string::npos) << r->refusal();
        filler->release();
    }
    {
        // The budget has room, but the pool is at its bound (the root's limit, an idle scratch chunk counted) and
        // holds no idle texture chunk: the device refuses the new chunk.
        Fixture f(DeviceClass::VulkanCore, units());
        auto frame = f.admit(16 * kUnit);
        auto filler = f.admit(40 * kUnit);
        f.admit(8 * kUnit)->release();  // an idle 8-unit scratch chunk: the pool holds 64 units
        ASSERT_EQ(f.d().frameBudget().used(), 56 * kUnit);
        auto r = f.record(frame, graph);
        ASSERT_EQ(r->state(), RecordingState::Refused);
        EXPECT_EQ(r->refusalKind(), RefusalKind::Physical) << r->refusal();
        EXPECT_EQ(r->refusalShortfall(), 0u);
        EXPECT_EQ(r->refusal().find("shortfall"), std::string::npos) << r->refusal();
        EXPECT_EQ(frame->reserved(), 16 * kUnit) << "a physical refusal charged the budget";
        filler->release();
    }
    {
        // Not refused, and refused for a rule: None, and Other.
        Fixture f(DeviceClass::VulkanCore, units());
        auto frame = f.admit(16 * kUnit);
        auto ok = f.record(frame, graph);
        EXPECT_EQ(ok->refusalKind(), RefusalKind::None);
        Builder bad;
        bad.slot(bad.scratch(256)).key = kWholeFrame;  // reserved for a growth of the whole frame: a rule broken
        bad.compute({{0, W, kStageCompute}});
        auto r = f.record(frame, bad.build());
        ASSERT_EQ(r->state(), RecordingState::Refused);
        EXPECT_EQ(r->refusalKind(), RefusalKind::Other) << r->refusal();
        EXPECT_EQ(r->refusalShortfall(), 0u);
    }
}

// The named exception (gpu.h, Device::frameCharge): a range of the frame returned between a grant and its record can
// change first fit. The frame's scratch holds holes of 3, 2, 3 and 4 units, the 1 unit after the first held by a
// recording in flight; a graph of 4, 1, 2, 2 and 3 units places in them as they are (a grant of 0). The recording then
// completes, the first hole becomes 4 units, the 4-unit slot takes it, and the 3-unit slot finds no hole: the record
// ends in the backstop's refusal with the new shortfall, and one more grow records.
TEST(Budget, ARangeReturnedBetweenAGrantAndItsRecordCanChangeFirstFit) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(16 * kUnit);
    // [a 3][x 1][k1 1][b 2][k2 1][c 3][k3 1][d 4] KiB: x and the k's kept.
    const uint64_t sizes[] = {3 * kUnit, 1 * kUnit, 1 * kUnit, 2 * kUnit, 1 * kUnit, 3 * kUnit, 1 * kUnit, 4 * kUnit};
    const bool keep[] = {false, true, true, false, true, false, true, false};
    Builder g1;
    for (uint32_t i = 0; i < 8; ++i) {
        g1.slot(g1.scratch(sizes[i], 100 + i)).kept = keep[i];
        g1.compute({{i, W, kStageCompute}});
    }
    auto r1 = f.record(frame, g1.build());
    ASSERT_EQ(r1->state(), RecordingState::Recording) << r1->refusal();
    f.submitAll(r1);
    f.t->completeAll();  // a, b, c and d return: holes of 3, 2, 3 and 4 units
    // A recording that carries x without keeping it, and keeps the k's: in flight, it holds x.
    Builder g2;
    for (const uint32_t i : {1u, 2u, 4u, 6u}) {
        const uint32_t s = g2.scratch(sizes[i], 100 + i);
        g2.slot(s).carried = true, g2.slot(s).kept = i != 1;
        g2.compute({{s, R, kStageCompute}});
    }
    auto r2 = f.record(frame, g2.build());
    ASSERT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
    f.submitAll(r2);
    auto filler = f.admit(48 * kUnit);
    Builder g3;
    for (const uint64_t bytes : {4 * kUnit, 1 * kUnit, 2 * kUnit, 2 * kUnit, 3 * kUnit})
        g3.compute({{g3.scratch(bytes), W, kStageCompute}});
    const PassGraph graph = g3.build();
    ASSERT_EQ(frame->shortfall(graph), 0u);
    ASSERT_EQ(frame->grow(graph, {}), Grow::Granted);
    f.t->completeAll();  // the second recording is done: x returns, and the first hole is 4 units
    auto refused = f.record(frame, graph);
    ASSERT_EQ(refused->state(), RecordingState::Refused);
    EXPECT_EQ(refused->refusalKind(), RefusalKind::Placement) << refused->refusal();
    EXPECT_EQ(refused->refusalShortfall(), 3 * kUnit) << refused->refusal();
    EXPECT_NE(refused->refusal().find("shortfall is " + std::to_string(3 * kUnit) + " bytes"), std::string::npos)
        << refused->refusal();
    bool granted = false;
    ASSERT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { granted = ok; }), Grow::Waiting);
    filler->release();
    EXPECT_TRUE(granted);
    f.d().reclaim();  // the filler's chunk went to its free for the open needs: the room is the pool's once it is done
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), 19 * kUnit);
    EXPECT_EQ(f.d().frameBudget().used(), 19 * kUnit);
}

// The stream regions of a graph are placed before it (Frame::stream), so a growth for it covers those the frame has not:
// here one of 8 units, where the frame's chunk has room for one of 1 unit and holds the third already. In a budget with
// exactly that much room the regions and the graph place with nothing more charged. Before the growth the region is refused.
TEST(Budget, AGrowthForAGraphCoversTheStreamRegionsTheFrameHasNot) {
    Fixture f(DeviceClass::VulkanCore, units(1024));
    Budget& b = *f.d().frameBudget().child("placement", 23 * kUnit);
    auto frame = f.d().admit(b, {4 * kUnit, 4 * kUnit, 0, 0, {}}).frame;
    auto filler = f.d().admit(b, {8 * kUnit, 0, 0, 0, {}}).frame;
    ASSERT_TRUE(frame && filler);
    ASSERT_FALSE(frame->stream(7, 2 * kUnit).bytes.empty());
    Builder g;
    const uint32_t big = g.stream(8 * kUnit, 8), small = g.stream(kUnit, 9), held = g.stream(2 * kUnit, 7);
    const uint32_t out = g.scratch(7 * kUnit);
    g.compute({{big, R, kStageCompute}, {small, R, kStageCompute}, {held, R, kStageCompute}, {out, W, kStageCompute}});
    const PassGraph graph = g.build();
    EXPECT_EQ(frame->shortfall(graph), 15 * kUnit) << "8 of stream memory and 7 of scratch, beyond a slack of 0";
    EXPECT_TRUE(frame->stream(8, 8 * kUnit).bytes.empty());
    std::vector<bool> calls;
    EXPECT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { calls.push_back(ok); }), Grow::Waiting);
    filler->release();
    EXPECT_EQ(calls, (std::vector<bool>{true}));
    EXPECT_EQ(frame->reserved(), 23 * kUnit);
    for (const uint32_t s : {big, small, held}) {
        const SlotDecl& d = graph.slots[s];
        EXPECT_FALSE(frame->stream(d.key, d.bytes).bytes.empty()) << s;
        if (s == big) EXPECT_EQ(frame->shortfall(graph), 0u) << "the graph's part of the grant is still there";
    }
    auto r = f.record(frame, graph);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(frame->reserved(), 23 * kUnit) << "a charge after the grant";
}

// A stream slot whose region is smaller than it takes a new one, and the old one's range is the next region's: unless a
// recording holds it.
TEST(Budget, AGrowthForAGraphSeesAnOutgrownStreamRegionReturn) {
    for (const bool recorded : {false, true}) {
        SCOPED_TRACE(recorded);
        Fixture f(DeviceClass::VulkanCore, units(1024));
        auto frame = f.admit(1 * kUnit, 4 * kUnit);
        ASSERT_FALSE(frame->stream(101, 4 * kUnit).bytes.empty());
        std::shared_ptr<Recording> live;
        if (recorded) {
            Builder g;
            const uint32_t s = g.stream(4 * kUnit, 101), out = g.scratch(kUnit);
            g.compute({{s, R, kStageCompute}, {out, W, kStageCompute}});
            live = f.record(frame, g.build());
            ASSERT_EQ(live->state(), RecordingState::Recording) << live->refusal();
        }
        Builder g;
        const uint32_t moved = g.stream(6 * kUnit, 101), next = g.stream(4 * kUnit, 102);
        const uint32_t rb = g.readback(kUnit);
        g.copy(moved, rb);
        g.copy(next, rb);
        const PassGraph graph = g.build();
        const uint64_t more = frame->shortfall(graph), reserved = frame->reserved();
        EXPECT_EQ(more, (recorded ? 11 : 7) * kUnit);
        ASSERT_EQ(frame->grow(graph, {}), Grow::Granted);
        for (const uint32_t s : {moved, next}) ASSERT_FALSE(frame->stream(graph.slots[s].key, graph.slots[s].bytes).bytes.empty());
        auto r = f.record(frame, graph);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        EXPECT_EQ(frame->reserved(), reserved + more);
    }
}

// A growth for a graph that waits is served as its stream regions find room on the frame itself. A recording lets go of a
// region that the graph outgrows, and gives the frame nothing else back: the graph's second region fits where it was.
TEST(Budget, AWaitingGrowthForAGraphIsServedWhenARecordingLetsGoOfAnOutgrownRegion) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(1 * kUnit, 16 * kUnit);
    ASSERT_FALSE(frame->stream(101, 4 * kUnit).bytes.empty());
    Builder first;
    const uint32_t s = first.stream(4 * kUnit, 101), out = first.scratch(kUnit);
    first.slot(out).kept = true;
    first.compute({{s, R, kStageCompute}, {out, W, kStageCompute}});
    auto live = f.record(frame, first.build());
    ASSERT_EQ(live->state(), RecordingState::Recording) << live->refusal();
    f.submitAll(live);
    auto other = f.admit(4 * kUnit);
    f.d().frameBudget().setLimit(f.d().frameBudget().used());
    Builder g;
    g.stream(12 * kUnit, 101), g.stream(4 * kUnit, 102);
    const PassGraph graph = g.build();
    ASSERT_EQ(frame->shortfall(graph), 4 * kUnit);
    std::vector<bool> calls;
    ASSERT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { calls.push_back(ok); }), Grow::Waiting);
    f.t->completeAll();
    EXPECT_EQ(calls, (std::vector<bool>{true}));
    EXPECT_EQ(frame->reserved(), 17 * kUnit) << "granted with nothing charged";
    EXPECT_EQ(frame->shortfall(graph), 0u);
    other->release();
}

// Or its owner places the graph's second region first, where it fits exactly: what the first one lacks is then less, and
// the budget has that much.
TEST(Budget, AWaitingGrowthForAGraphIsServedWhenItsOwnerPlacesARegion) {
    Fixture f(DeviceClass::VulkanCore, units());
    auto frame = f.admit(1 * kUnit, 4 * kUnit);
    auto other = f.admit(4 * kUnit);
    f.d().frameBudget().setLimit(f.d().frameBudget().used() + 3 * kUnit);
    Builder g;
    g.stream(3 * kUnit, 101), g.stream(4 * kUnit, 102);
    const PassGraph graph = g.build();
    ASSERT_EQ(frame->shortfall(graph), 4 * kUnit);
    std::vector<bool> calls;
    ASSERT_EQ(frame->grow(graph, [&](bool ok, const std::string&) { calls.push_back(ok); }), Grow::Waiting);
    ASSERT_FALSE(frame->stream(102, 4 * kUnit).bytes.empty());
    EXPECT_EQ(calls, (std::vector<bool>{true}));
    EXPECT_EQ(frame->reserved(), 8 * kUnit);
    EXPECT_EQ(frame->shortfall(graph), 0u);
    other->release();
}

// Any frame and any graph: once its growth is granted, its stream regions and then the graph place with nothing charged.
// Sizes on both sides of 1 MiB, where a chunk may take a size class above its block.
TEST(Budget, AfterItsGrowthAGraphAndItsStreamRegionsChargeNothing) {
    std::mt19937 rng(48);
    const auto pick = [&](uint32_t n) { return uint32_t(rng() % n); };
    const auto bytes = [&] { return pick(3) ? 256 * uint64_t(1 + pick(64)) : MiB / 2 + 256 * uint64_t(pick(8192)); };
    uint32_t grown = 0, moved = 0;
    for (uint32_t k = 0; k < 400; ++k) {
        SCOPED_TRACE(k);
        DeviceOptions o;
        o.budgets.frame = 256 * MiB;
        Fixture f(DeviceClass::VulkanCore, o);
        auto frame = f.admit(bytes(), bytes(), pick(2) ? bytes() : 0);
        const auto graph = [&] {
            Builder g;
            const uint32_t rb = g.readback(bytes());
            g.fill(rb);
            for (uint32_t s = 0, n = pick(4); s < n; ++s) {
                const uint32_t x = g.stream(bytes(), 100 + s);
                // One in three is written as it is recorded: placed anew for this recording, whatever region its key has.
                g.slot(x).recorded = !pick(3);
                g.copy(x, rb);
            }
            for (uint32_t s = 0, n = 1 + pick(4); s < n; ++s) {
                const uint32_t x = g.scratch(bytes(), 1000 + pick(1u << 20) * 8 + s);
                g.slot(x).kept = !pick(2);
                g.compute({{x, W, kStageCompute}});
            }
            return g.build();
        };
        for (uint32_t round = 0; round < 3; ++round) {
            const PassGraph now = graph();
            const uint64_t more = frame->shortfall(now), reserved = frame->reserved();
            ASSERT_EQ(frame->grow(now, {}), Grow::Granted);
            grown += more > 0;
            for (const SlotDecl& d : now.slots)
                if (d.memory == Memory::Stream && d.kind == SlotKind::Bytes && !d.recorded) {
                    moved += round > 0;
                    ASSERT_FALSE(frame->stream(d.key, d.bytes).bytes.empty());
                }
            auto r = f.record(frame, now);
            ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
            ASSERT_EQ(frame->reserved(), reserved + more);
            f.submitAll(r);
            if (pick(2)) f.t->completeAll();
        }
        f.t->completeAll();
    }
    EXPECT_GT(grown, 400u);
    EXPECT_GT(moved, 400u);
}

// The walk to the least figure is bounded by the figure at which every new chunk takes its size class, not by a count
// of slots: a chunk that takes its size class moves the thresholds of the chunks after it, so one slot may cross a
// threshold again. Here the walk takes 19 trials to the least figure; it is granted on a budget with exactly that much
// room. Nothing is recorded: the graph's chunks would be gigabytes.
TEST(Budget, AGrowthForAGraphsLeastFigureIsFoundHoweverManyThresholdsItCrosses) {
    constexpr uint64_t GiB = 1024 * MiB;
    // 2 GiB + 133 MiB + 512 KiB; the figure at which every new chunk takes its size class is 2,421,817,344.
    constexpr uint64_t least = 2287599872;
    DeviceOptions o;
    o.budgets.frame = 4 * GiB;
    Fixture f(DeviceClass::VulkanCore, o);
    Reservation r;
    r.textures = 4 * KiB;
    Budget& b = *f.d().frameBudget().child("least", f.d().frameCharge(r) + least);
    auto frame = f.d().admit(b, r).frame;
    ASSERT_TRUE(frame);
    Builder g;
    g.compute({{g.scratch(GiB + 256), W, kStageCompute}});
    g.compute({{g.scratch(64 * MiB + 256), W, kStageCompute}});
    for (uint64_t k = 1; k <= 5; ++k) g.compute({{g.readback(MiB + 256 * k), W, kStageCompute}});
    g.compute({{g.scratch(GiB + 256), W, kStageCompute}});
    const PassGraph graph = g.build();
    EXPECT_EQ(frame->shortfall(graph), least);
    EXPECT_EQ(frame->grow(graph, {}), Grow::Granted) << "a budget with exactly the least figure's room";
    EXPECT_EQ(frame->shortfall(graph), 0u) << "the grant does not place the graph";
    EXPECT_EQ(b.used(), b.limit());
}

// ---- Speculative releases (Allocation::speculative) ----------------------------------------------------------------
// The backend's release counts split by the allocation's bit: `released` counts every byte, `releasedSpeculative` the
// bytes of allocations marked speculative, and this thread's record carries both until taken. The allocations are the
// case's own, made on the backend (the core's accounting never held them), and the case takes this thread's record
// itself before the core takes its lock on this thread, so the core publishes none of them.
struct ReleaseCounts {
    uint64_t bytes = 0, speculative = 0;
};
ReleaseCounts releaseCounts(detail::BackendImpl& b) {
    ReleaseCounts c;
    c.speculative = b.releasedSpeculative.load(std::memory_order_acquire);  // first: speculative <= bytes as read
    c.bytes = b.released.load(std::memory_order_acquire);
    return c;
}
detail::Allocation backendMade(detail::BackendImpl& b, uint64_t bytes, bool speculative) {
    detail::Allocation a;
    EXPECT_TRUE(b.allocate(detail::MemKind::Scratch, bytes, a));
    a.speculative = speculative;
    return a;
}

// Freed by the backend, released at once: a speculative allocation's bytes go to both counts and a published one's to
// `released` alone, in the totals and in this thread's record, which a take zeroes.
TEST(SpeculativeRelease, AnImmediateReleaseCountsItsBytesInBothCountsOnlyWhenSpeculative) {
    Fixture f;
    detail::BackendImpl& b = detail::backendOf(f.d());
    ASSERT_TRUE(b.countsReleases());
    (void)b.takeReleasedHere();
    const ReleaseCounts before = releaseCounts(b);
    const detail::Allocation spec = backendMade(b, 4 * KiB, true), kept = backendMade(b, 8 * KiB, false);
    ASSERT_EQ(b.free(spec), 0u);
    ASSERT_EQ(b.free(kept), 0u);
    const ReleaseCounts after = releaseCounts(b);
    EXPECT_EQ(after.bytes - before.bytes, 12 * KiB);
    EXPECT_EQ(after.speculative - before.speculative, 4 * KiB);
    EXPECT_LE(after.speculative, after.bytes);
    const detail::BackendImpl::Released r = b.takeReleasedHere();
    EXPECT_EQ(r.bytes, 12 * KiB);
    EXPECT_EQ(r.speculative, 4 * KiB);
    const detail::BackendImpl::Released again = b.takeReleasedHere();
    EXPECT_EQ(again.bytes, 0u) << "a take did not zero this thread's record";
    EXPECT_EQ(again.speculative, 0u);
}

// A backend that does not count its releases (countsReleases false): the core counts what a reclaim's free released,
// with the allocation's bit. And a free the backend holds until a serial counts nothing then; asked again after that
// serial's delivery (a speculative free completing late), it counts, the bit intact. The same on a backend that counts
// its own releases.
TEST(SpeculativeRelease, AReleaseCountedByTheCoreCarriesTheBitAndAHeldOneCountsOnlyWhenItGoes) {
    for (const bool core : {true, false}) {
        SCOPED_TRACE(core ? "counted by the core" : "counted by the backend");
        Fixture f;
        f.t->releasesCountedByCore(core);
        detail::BackendImpl& b = detail::backendOf(f.d());
        ASSERT_EQ(b.countsReleases(), !core);
        (void)b.takeReleasedHere();
        const ReleaseCounts c0 = releaseCounts(b);
        detail::Allocation spec = backendMade(b, 4 * KiB, true), kept = backendMade(b, 2 * KiB, false);
        ASSERT_EQ(detail::freeAsReclaimed(f.d(), kept), 0u);
        ASSERT_EQ(detail::freeAsReclaimed(f.d(), spec), 0u);
        const ReleaseCounts c1 = releaseCounts(b);
        EXPECT_EQ(c1.bytes - c0.bytes, 6 * KiB);
        EXPECT_EQ(c1.speculative - c0.speculative, 4 * KiB);
        detail::BackendImpl::Released r = b.takeReleasedHere();
        EXPECT_EQ(r.bytes, 6 * KiB);
        EXPECT_EQ(r.speculative, 4 * KiB);

        // Held: a submission in flight names it (holdFrees), so the free answers its serial and releases nothing.
        detail::Allocation late = backendMade(b, 16 * KiB, true), plain = backendMade(b, 1 * KiB, false);
        Builder g;
        g.compute({{g.scratch(), W, kStageCompute}});
        const PassGraph graph = g.build();
        auto frame = f.admit();
        auto rec = f.record(frame, graph);
        const Serial s = f.submitAll(rec);
        ASSERT_NE(s, 0u);
        frame->release();
        f.t->holdFrees(s);
        detail::resetInstruments();
        EXPECT_EQ(detail::freeAsReclaimed(f.d(), late), s);
        EXPECT_EQ(detail::freeAsReclaimed(f.d(), plain), s);
        {
            uint64_t frees = 0;
            for (uint64_t v : detail::instruments().backendFrees) frees += v;
            EXPECT_EQ(frees, 0u) << "a held free counted as done";
        }
        // What the core keeps to ask again is what is asked again below: the bit must survive in it.
        EXPECT_TRUE(late.speculative) << "the core's held record lost the bit";
        EXPECT_FALSE(plain.speculative);
        ASSERT_NE(late.id, 0u);
        const ReleaseCounts c2 = releaseCounts(b);
        EXPECT_EQ(c2.bytes, c1.bytes) << "a held free counted as released";
        EXPECT_EQ(c2.speculative, c1.speculative);
        r = b.takeReleasedHere();
        EXPECT_EQ(r.bytes, 0u);
        ASSERT_TRUE(f.t->complete(s));
        (void)b.takeReleasedHere();  // the delivery's own releases (the frame's chunk on a reclaim), not the case's
        const ReleaseCounts c3 = releaseCounts(b);
        const uint64_t deliveryFrees = [] {
            uint64_t n = 0;
            for (uint64_t v : detail::instruments().backendFrees) n += v;
            return n;
        }();
        EXPECT_EQ(detail::freeAsReclaimed(f.d(), late), 0u);
        EXPECT_EQ(detail::freeAsReclaimed(f.d(), plain), 0u);
        {
            uint64_t frees = 0;
            for (uint64_t v : detail::instruments().backendFrees) frees += v;
            EXPECT_EQ(frees - deliveryFrees, 2u) << "a free asked twice was not counted once";
        }
        EXPECT_EQ(late.id, 0u) << "freed, and still kept to ask again";
        const ReleaseCounts c4 = releaseCounts(b);
        EXPECT_EQ(c4.bytes - c3.bytes, 17 * KiB);
        EXPECT_EQ(c4.speculative - c3.speculative, 16 * KiB) << "the bit did not reach the late release";
        EXPECT_LE(c4.speculative, c4.bytes);
        r = b.takeReleasedHere();
        EXPECT_EQ(r.bytes, 17 * KiB);
        EXPECT_EQ(r.speculative, 16 * KiB);
    }
}

// This thread's record is this thread's and this backend's: another thread's take, or a take on another backend,
// finds nothing and leaves it; the owner's take returns it whole and zeroes it.
TEST(SpeculativeRelease, TakeReleasedHereIsThisThreadsAndThisBackends) {
    Fixture f, other;
    detail::BackendImpl& b = detail::backendOf(f.d());
    detail::BackendImpl& o = detail::backendOf(other.d());
    (void)b.takeReleasedHere();
    b.releasedHere(3 * KiB, true);
    b.releasedHere(5 * KiB);
    detail::BackendImpl::Released elsewhere{1, 1};
    std::thread([&] { elsewhere = b.takeReleasedHere(); }).join();
    EXPECT_EQ(elsewhere.bytes, 0u) << "another thread took this thread's releases";
    EXPECT_EQ(elsewhere.speculative, 0u);
    const detail::BackendImpl::Released onOther = o.takeReleasedHere();
    EXPECT_EQ(onOther.bytes, 0u) << "another backend's take returned this backend's releases";
    EXPECT_EQ(onOther.speculative, 0u);
    const detail::BackendImpl::Released mine = b.takeReleasedHere();
    EXPECT_EQ(mine.bytes, 8 * KiB);
    EXPECT_EQ(mine.speculative, 3 * KiB);
    EXPECT_LE(mine.speculative, mine.bytes);
    const detail::BackendImpl::Released again = b.takeReleasedHere();
    EXPECT_EQ(again.bytes, 0u);
    EXPECT_EQ(again.speculative, 0u);
}

// ---- Indexed draws (gpu.h, PassEncoder::drawIndexed) -------------------------------------------------------------

std::shared_ptr<Pipeline> indexedPipeline(Fixture& f) {
    RenderPipelineDesc r;
    r.module = trace::module("indexed"), r.vertex = "vs", r.fragment = "fs", r.label = "indexed";
    r.colors.push_back({Format::RGBA8Unorm});
    return f.d().renderPipeline(r);
}
// A published range of `bytes`, written in place.
std::shared_ptr<ResidentRange> mappedRange(Fixture& f, uint64_t bytes, ResidentUsage usage, const char* label) {
    auto r = f.d().allocate(f.d().residentBudget(), bytes, label, {}, usage);
    EXPECT_EQ(r->state(), RangeState::Allocated) << r->refusal();
    EXPECT_TRUE(r->cpu());
    EXPECT_TRUE(r->publish());
    return r;
}
// One flagged render pass (and, with `compute`, a compute pass before it), recorded up to the open render pass.
struct IndexedPass {
    std::shared_ptr<Frame> frame;
    std::shared_ptr<Recording> r;
    PassEncoder* e = nullptr;
};
IndexedPass openIndexedPass(Fixture& f, uint32_t flags = kPassIndexPinned) {
    Builder b;
    const uint32_t t = b.texture();
    b.render({{t, W, kStageColorTarget}}, flags);
    IndexedPass out;
    out.frame = f.admit();
    out.r = f.d().record(out.frame, b.build());
    EXPECT_EQ(out.r->state(), RecordingState::Recording) << out.r->refusal();
    out.e = out.r->list(0)->render(0, std::array{Attachment{.use = 0}});
    EXPECT_TRUE(out.e) << out.r->refusal();
    return out;
}

// A gated Bytes refusal stands for the same size and kind only. An Index request presenting it must get its own
// attempt, not the Bytes request's Never, and only its own lineage can hold its retry back.
TEST(IndexedDraw, AnIndexRangeDoesNotInheritABytesRangesStandingRefusal) {
    Fixture f;
    Budget& rb = f.d().residentBudget();
    f.t->capMemory(f.t->liveBytes());
    ASSERT_TRUE(f.d().allocate(rb, 256, "first")->refused().waits());  // enter pressure
    auto bytes = f.d().allocate(rb, 256, "bytes");
    ASSERT_TRUE(bytes->refused().lineage()) << bytes->refusal();
    auto index = f.d().allocate(rb, 256, "index", bytes->refused().lineage(), ResidentUsage::Index);
    ASSERT_TRUE(index->refused().waits() && index->refused().lineage()) << index->refusal();
    auto retry = f.d().allocate(rb, 256, "retry", index->refused().lineage(), ResidentUsage::Index);
    EXPECT_TRUE(retry->refused().never()) << retry->refusal();
}

// A range allocated ResidentUsage::Index is a buffer of its own kind (the trace device records what each allocation was
// made as), reads its usage back, and its staged copy's dependency alone reaches the index fetch: a Bytes range's is
// exactly the dependency of before, on both classes, and a batch holding both kinds is one dependency that reaches it.
TEST(IndexedDraw, AnIndexRangeIsItsOwnKindAndOnlyItsUploadReachesTheIndexFetch) {
    using namespace detail;
    const Dep before{kStageCopy, kAccCopyWrite, kStagesAll, kAccDevice & ~kAccWrites};
    const Dep widened{kStageCopy, kAccCopyWrite, kStagesAll | kStageIndex, (kAccDevice & ~kAccWrites) | kAccIndexRead};
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        Fixture f(c);
        auto bytes = f.d().allocate(f.d().residentBudget(), 256, "bytes");
        auto index = f.d().allocate(f.d().residentBudget(), 256, "index", {}, ResidentUsage::Index);
        EXPECT_EQ(bytes->usage(), ResidentUsage::Bytes);
        EXPECT_EQ(index->usage(), ResidentUsage::Index);
        EXPECT_EQ(f.t->usageOf(*bytes), ResidentUsage::Bytes);
        EXPECT_EQ(f.t->usageOf(*index), ResidentUsage::Index);
        EXPECT_NE(bytes->location().buffer, index->location().buffer);
        const auto uploadDep = [&](std::initializer_list<std::shared_ptr<ResidentRange>> ranges) {
            for (const auto& r : ranges) {
                auto st = f.d().stage(r);
                EXPECT_TRUE(st->commit());
            }
            const Serial s = f.d().flushUploads();
            auto rec = f.t->submission(s);
            EXPECT_TRUE(rec);
            std::vector<Dep> deps;
            for (const Command& x : rec->head)
                if (x.kind == Command::Barrier) deps.push_back(x.barrier.dep);
            f.t->completeAll();
            EXPECT_EQ(deps.size(), 1u);
            return deps.empty() ? Dep{} : deps[0];
        };
        EXPECT_EQ(uploadDep({bytes}), before) << className(c) << ": a Bytes range's upload changed";
        EXPECT_EQ(uploadDep({index}), widened) << className(c);
        auto b2 = f.d().allocate(f.d().residentBudget(), 256, "bytes 2");
        auto i2 = f.d().allocate(f.d().residentBudget(), 256, "index 2", {}, ResidentUsage::Index);
        EXPECT_EQ(uploadDep({b2, i2}), widened) << className(c) << ": one batch, one dependency";
        // A texture is Bytes; a refused range reads back what it was asked as.
        TextureDesc td;
        td.format = Format::R8Unorm, td.width = td.height = 4, td.usage = kTexSampled;
        EXPECT_EQ(f.d().allocateTexture(f.d().residentBudget(), td, "t")->usage(), ResidentUsage::Bytes);
        EXPECT_EQ(f.d().allocate(f.d().residentBudget(), 0, "none", {}, ResidentUsage::Index)->usage(), ResidentUsage::Index);
    }
}

// On the transfer queue: the next main-queue submission's wait names the index fetch only when a copy it waits for went
// into an Index range; a wait for Bytes ranges' copies names every stage as before.
TEST(IndexedDraw, ATransferWaitNamesTheIndexFetchOnlyForAnIndexRangesCopy) {
    DeviceOptions o;
    o.transferQueue = true;
    o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = 64 * KiB;
    DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
    facts.transferQueue = true;
    Fixture f;
    f.t = TraceDevice::create(DeviceClass::VulkanCore, facts, o);
    const auto waitStages = [&](ResidentUsage u) {
        auto range = f.d().allocate(f.d().residentBudget(), 256, "r", {}, u);
        auto st = f.d().stage(range);
        EXPECT_TRUE(st->commit());
        Builder g;
        g.compute({{g.scratch(), W, kStageCompute}});
        auto r = f.record(f.admit(), g.build());
        EXPECT_TRUE(r->pin(range).ok());
        const Serial s = f.submitAll(r);
        auto rec = f.t->submission(s);
        EXPECT_TRUE(rec && rec->waits.size() == 1u);
        const uint32_t stages = rec && !rec->waits.empty() ? rec->waits[0].stages : 0u;
        f.t->completeAll();
        return stages;
    };
    EXPECT_EQ(waitStages(ResidentUsage::Bytes), detail::kStagesAll);
    EXPECT_EQ(waitStages(ResidentUsage::Index), detail::kStagesAll | kStageIndex);
    EXPECT_EQ(waitStages(ResidentUsage::Bytes), detail::kStagesAll) << "the index stage outlived its wait";
}

// A range retired on a frame's path is kept for the next range of its size and kind only: a Bytes range never takes an
// Index range's buffer (whose usage it would then carry), nor the other way round.
TEST(IndexedDraw, AKeptRangeIsTakenOnlyByARangeOfItsOwnKind) {
    Fixture f;
    auto frame = f.admit();  // a frame in flight: a retired range is kept, not freed
    {
        auto index = f.d().allocate(f.d().residentBudget(), 512, "index", {}, ResidentUsage::Index);
        ASSERT_EQ(index->state(), RangeState::Allocated);
    }
    const uint64_t made = f.t->allocationsMade();
    auto bytes = f.d().allocate(f.d().residentBudget(), 512, "bytes");
    EXPECT_EQ(f.t->allocationsMade(), made + 1) << "a Bytes range took an Index range's buffer";
    EXPECT_EQ(f.t->usageOf(*bytes), ResidentUsage::Bytes);
    auto again = f.d().allocate(f.d().residentBudget(), 512, "index again", {}, ResidentUsage::Index);
    EXPECT_EQ(f.t->allocationsMade(), made + 1) << "the kept Index buffer was not reused";
    EXPECT_EQ(f.t->usageOf(*again), ResidentUsage::Index);
    frame->release();
}

// An indexed draw's push is checked as any draw's (ShaderEntry::pointers), where it draws something.
TEST(IndexedDraw, ANullPointerThatAnEntryReadsIsRefused) {
    Fixture f;
    RenderPipelineDesc rd;
    rd.module = sized({{"vs", EntryStage::Vertex, {1, 1, 1}, 0, 0, 8, PushPointers{{0, "corners"}}}});
    rd.vertex = "vs", rd.label = "drawn", rd.colors.push_back({Format::RGBA8Unorm});
    auto pipe = f.d().renderPipeline(rd);
    ASSERT_TRUE(pipe);
    const uint64_t null = 0, some = 1;
    for (const auto& [push, indices, instances, refused] :
         {std::tuple{&some, 3u, 1u, false}, {&null, 3u, 1u, true}, {&null, 0u, 1u, false}, {&null, 3u, 0u, false}}) {
        auto range = mappedRange(f, 256, ResidentUsage::Index, "indices");
        IndexedPass a = openIndexedPass(f);
        ASSERT_TRUE(a.e);
        a.e->drawIndexed(pipe.get(), push, sizeof *push, IndexSource::pinned(a.r->pin(range)), indices, instances);
        EXPECT_EQ(a.r->refusal(), refused ? "drawIndexed: pass 0: pipeline 'drawn' is pushed a null pointer in corners, at byte 0, which its entry reads" : "");
    }
}

// A retired range's buffer comes back to the next Index range of its size, so a Pin another recording took of the
// retired range names a buffer this recording pinned: it is refused all the same, by the recording it names.
TEST(IndexedDraw, AnOldPinOfAKeptBufferIsNotThisRecordingsPin) {
    Fixture f;
    auto pipe = indexedPipeline(f);
    ASSERT_TRUE(pipe);
    auto frame = f.admit();  // a frame in flight: a retired range is kept, not freed
    Pin old;
    uint64_t buffer = 0;
    {
        auto first = mappedRange(f, 256, ResidentUsage::Index, "first");
        IndexedPass a = openIndexedPass(f);
        ASSERT_TRUE(a.e);
        old = a.r->pin(first);
        ASSERT_TRUE(old.ok());
        EXPECT_NE(old.owner, 0u);
        buffer = first->location().buffer;
        a.e->drawIndexed(pipe.get(), nullptr, 0, IndexSource::pinned(old), 3);
        a.e->end();
        ASSERT_TRUE(a.r->list(0)->end()) << a.r->refusal();
        EXPECT_NE(f.submitAll(a.r), 0u);
        f.t->completeAll();
    }
    auto second = mappedRange(f, 256, ResidentUsage::Index, "second");
    ASSERT_EQ(second->location().buffer, buffer) << "the kept buffer did not come back";
    IndexedPass b = openIndexedPass(f);
    ASSERT_TRUE(b.e);
    ASSERT_TRUE(b.r->pin(second).ok());
    const uint64_t errors = f.d().errorCount();
    b.e->drawIndexed(pipe.get(), nullptr, 0, IndexSource::pinned(old), 3);
    EXPECT_EQ(b.r->state(), RecordingState::Refused);
    EXPECT_NE(b.r->refusal().find("not one this recording took"), std::string::npos) << b.r->refusal();
    EXPECT_EQ(f.d().errorCount(), errors + 1);
    EXPECT_EQ(f.t->indexedDraws().size(), 1u) << "the old pin drew the kept buffer's new range";
    frame->release();
}

// Two devices that allocate and record alike give a buffer the same handle, and their recordings the same id: one's pin
// passed to the other's recording names a buffer that recording pinned. It is refused all the same (Pin::owner is
// unique in the process).
TEST(IndexedDraw, AnotherDevicesPinOfTheSameHandleIsNotThisRecordingsPin) {
    Fixture fx, fy;
    auto px = indexedPipeline(fx), py = indexedPipeline(fy);
    ASSERT_TRUE(px && py);
    auto rx = mappedRange(fx, 256, ResidentUsage::Index, "x's");
    auto ry = mappedRange(fy, 256, ResidentUsage::Index, "y's");
    IndexedPass x = openIndexedPass(fx), y = openIndexedPass(fy);
    ASSERT_TRUE(x.e && y.e);
    const Pin xs = x.r->pin(rx), ys = y.r->pin(ry);
    ASSERT_TRUE(xs.ok() && ys.ok());
    ASSERT_EQ(xs.location.buffer, ys.location.buffer) << "the two devices' handles differ: the case shows nothing";
    ASSERT_EQ(x.r->id(), y.r->id()) << "the two recordings' ids differ: the case shows nothing";
    EXPECT_NE(xs.owner, ys.owner);
    const uint64_t errors = fy.d().errorCount();
    y.e->drawIndexed(py.get(), nullptr, 0, IndexSource::pinned(xs), 3);
    EXPECT_EQ(y.r->state(), RecordingState::Refused);
    EXPECT_NE(y.r->refusal().find("not one this recording took"), std::string::npos) << y.r->refusal();
    EXPECT_EQ(fy.d().errorCount(), errors + 1);
    EXPECT_TRUE(fy.t->indexedDraws().empty()) << "x's pin drew y's range";
    x.e->drawIndexed(px.get(), nullptr, 0, IndexSource::pinned(xs), 3);  // its own recording's: drawn
    EXPECT_EQ(fx.t->indexedDraws().size(), 1u) << x.r->refusal();
}

// The draw reaches the backend with the range the recording pinned, found by the Pin's buffer: its address and extent
// are the range's own, whatever the Pin's other fields say. Zero indices or instances record nothing and refuse nothing.
TEST(IndexedDraw, TheBackendGetsThePinnedRangesBufferAddressAndExtent) {
    Fixture f;
    auto pipe = indexedPipeline(f);
    ASSERT_TRUE(pipe);
    auto range = mappedRange(f, 256, ResidentUsage::Index, "mesh");
    IndexedPass x = openIndexedPass(f);
    ASSERT_TRUE(x.e);
    Pin pin = x.r->pin(range);
    ASSERT_TRUE(pin.ok());
    Pin forged = pin;
    forged.address += 4096;  // the layer reads the range, not this
    x.e->drawIndexed(pipe.get(), nullptr, 0, IndexSource::pinned(forged, 64), 48, 2);
    x.e->drawIndexed(pipe.get(), nullptr, 0, IndexSource::pinned(pin, 0), 0);
    x.e->drawIndexed(pipe.get(), nullptr, 0, IndexSource::pinned(pin, 0), 3, 0);
    x.e->drawIndexed(pipe.get(), nullptr, 0, IndexSource::pinned(pin, 252), 1);  // the range's last index
    x.e->end();
    ASSERT_TRUE(x.r->list(0)->end()) << x.r->refusal();
    EXPECT_EQ(x.r->state(), RecordingState::Recording) << x.r->refusal();
    const auto draws = f.t->indexedDraws();
    ASSERT_EQ(draws.size(), 2u);
    EXPECT_EQ(draws[0].recording, x.r->id());
    EXPECT_EQ(draws[0].pass, 0u);
    EXPECT_EQ(draws[0].buffer, range->location().buffer);
    EXPECT_EQ(draws[0].address, pin.address);
    EXPECT_EQ(draws[0].bytes, 256u);
    EXPECT_EQ(draws[0].offset, 64u);
    EXPECT_EQ(draws[0].count, 48u);
    EXPECT_EQ(draws[0].instances, 2u);
    EXPECT_EQ(draws[1].offset, 252u);
    EXPECT_EQ(draws[1].count, 1u);
    EXPECT_NE(f.submitAll(x.r), 0u);
    f.t->completeAll();  // before `pipe` goes: it outlives the recording that drew with it (gpu.h, Pipeline)
    EXPECT_EQ(f.d().errorCount(), 0u);
}

// Each refusal names its cause, counts one error, and refuses the recording.
TEST(IndexedDraw, EachRefusalNamesItsCause) {
    struct Case {
        const char* what;
        std::function<void(Fixture&, PassEncoder*, Recording&, Pipeline*)> draw;
        uint32_t flags = kPassIndexPinned;
        bool compute = false;
    };
    const auto pinned = [](Fixture& f, Recording& r, ResidentUsage u, uint64_t bytes = 256) {
        return r.pin(mappedRange(f, bytes, u, "mesh"));
    };
    const std::vector<Case> cases = {
        {"not a Render pass",
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pinned(f, r, ResidentUsage::Index)), 3);
         },
         kPassIndexPinned, true},
        {"not built",
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             IndexSource s = IndexSource::pinned(pinned(f, r, ResidentUsage::Index));
             s.kind = IndexSource::Kind::Slot;
             e->drawIndexed(p, nullptr, 0, s, 3);
         }},
        {"not flagged kPassIndexPinned",
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pinned(f, r, ResidentUsage::Index)), 3);
         },
         0},
        {"not one this recording took",
         [&](Fixture& f, PassEncoder* e, Recording&, Pipeline* p) {
             Builder b;
             b.compute({{b.scratch(), W, kStageCompute}});
             auto other = f.d().record(f.admit(), b.build());
             const Pin pin = other->pin(mappedRange(f, 256, ResidentUsage::Index, "other's"));
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pin), 3);
         }},
        {"was not allocated ResidentUsage::Index",
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pinned(f, r, ResidentUsage::Bytes)), 3);
         }},
        {"is not a multiple of 4",
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pinned(f, r, ResidentUsage::Index), 2), 3);
         }},
        {"run past range",  // the offset past the range's end
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pinned(f, r, ResidentUsage::Index), 260), 0);
         }},
        {"run past range",  // one index too many
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pinned(f, r, ResidentUsage::Index), 4), 64);
         }},
        {"run past range",  // a count whose bytes overflow 32 bits
         [&](Fixture& f, PassEncoder* e, Recording& r, Pipeline* p) {
             e->drawIndexed(p, nullptr, 0, IndexSource::pinned(pinned(f, r, ResidentUsage::Index)), 0x40000001u);
         }},
    };
    for (const Case& c : cases) {
        Fixture f;
        auto pipe = indexedPipeline(f);
        ASSERT_TRUE(pipe);
        Builder b;
        if (c.compute) b.compute({{b.scratch(), W, kStageCompute}});
        else b.render({{b.texture(), W, kStageColorTarget}}, c.flags);
        auto r = f.d().record(f.admit(), b.build());
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        PassEncoder* e = c.compute ? r->list(0)->compute(0) : r->list(0)->render(0, std::array{Attachment{.use = 0}});
        ASSERT_TRUE(e) << r->refusal();
        const uint64_t errors = f.d().errorCount();
        c.draw(f, e, *r, pipe.get());
        EXPECT_EQ(r->state(), RecordingState::Refused) << c.what;
        EXPECT_NE(r->refusal().find("drawIndexed"), std::string::npos) << r->refusal();
        EXPECT_NE(r->refusal().find(c.what), std::string::npos) << r->refusal();
        EXPECT_EQ(f.d().errorCount(), errors + 1) << c.what;
        EXPECT_TRUE(f.t->indexedDraws().empty()) << c.what;
        e->end();
    }
}

// The index buffer is a name the list holds (the lifetime rule): retired and let go by its owner while the draw's
// submission is in flight, the range's memory stays until the recording's last segment completes, and goes after.
TEST(IndexedDraw, TheIndexBufferOutlivesItsOwnersHandleUntilTheDrawCompletes) {
    Fixture f;
    auto pipe = indexedPipeline(f);
    IndexedPass x = openIndexedPass(f);
    ASSERT_TRUE(x.e);
    auto range = mappedRange(f, 256, ResidentUsage::Index, "mesh");
    const Pin pin = x.r->pin(range);
    x.e->drawIndexed(pipe.get(), nullptr, 0, IndexSource::pinned(pin), 6);
    x.e->end();
    ASSERT_TRUE(x.r->list(0)->end());
    const Serial s = f.submitAll(x.r);
    ASSERT_NE(s, 0u);
    x.frame->release();
    const uint64_t live = f.t->liveAllocations();
    range->retire();
    range.reset();
    f.d().reclaim();
    EXPECT_EQ(f.t->liveAllocations(), live) << "the index buffer went while its draw was in flight";
    f.t->completeAll();
    x.r.reset();
    f.d().reclaim();
    EXPECT_EQ(f.t->lifetimeViolations(), 0u) << f.t->lastLifetimeViolation();
}

}  // namespace
}  // namespace palladion::gpu
