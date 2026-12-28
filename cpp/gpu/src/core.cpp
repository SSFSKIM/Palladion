// The device core (core.h): the state machines of gpu.h over a backend.
//
// One lock (DeviceImpl::m_) guards every state machine. No callback runs under it: a call collects what it must call
// (completion events, hooks, budget room) into a Deferred list and runs it after unlocking. Completions are delivered
// by one thread at a time (whichever finds the next serial deliverable), in serial order; within a submission segment
// by segment, each hook returning before the next segment's outcome is settled.
//
// Objects (frames, ranges, products, surfaces, recordings) refer to their device by pointer: they must be released
// before it.
#include "core.h"
#include "lives.h"
#include "lineage.h"

#include <algorithm>
#include <cassert>
#include <atomic>
#include <cstdio>
#include <exception>
#include <cstdlib>
#include <cstring>
#include <array>
#include <list>
#include <ranges>
#include <map>
#include <set>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace palladion::gpu::detail {

namespace {
thread_local Role tlRole = Role::Other;
struct Counters {
    std::atomic<uint64_t> made[kRoles], released[kRoles], residency[kRoles];
    std::atomic<uint64_t> madeOf[kDriverClasses][kRoles], releasedOf[kDriverClasses][kRoles];
    std::atomic<uint64_t> encoders[kRoles];
};
Counters counters;
}  // namespace

namespace {
struct InstrumentCounters {
    std::atomic<uint64_t> submits{0}, submitNs{0}, submitMaxNs{0}, backendSubmitNs{0};
    std::atomic<uint64_t> lockWaits[kRoles], lockWaitNs[kRoles];
    std::atomic<uint64_t> endedOnHost{0};
    std::atomic<uint64_t> delivered{0}, finishToDeliveryNs{0}, finishToDeliveryMaxNs{0}, delayedBehindEarlier{0};
    std::atomic<uint64_t> heldBehindEarlierNs{0}, heldBehindEarlierMaxNs{0};
    std::atomic<uint64_t> hooks{0}, hookNs{0}, hookMaxNs{0};
    std::atomic<uint64_t> admissions{0}, admissionsWaited{0}, walkVisits{0};
    std::atomic<uint64_t> ticketCalls{0}, waitsNothingScheduled{0}, batches{0}, loansDeclined{0};
    std::atomic<uint64_t> recordLockWaits{0}, recordLockWaitNs{0}, submitLockWaits{0}, submitLockWaitNs{0};
    std::atomic<uint64_t> lockHoldMaxNs{0};
    std::atomic<uint64_t> backendAllocs[kMemKinds], backendFrees[kMemKinds], backendFreesOffReclaimThread{0};
    std::atomic<bool> timeHolds{false};  // the instrumented arm: the device's lock's holds are timed
};
InstrumentCounters inst;
thread_local bool tlInRecord = false;
thread_local bool tlReclaimThread = false;  // a device's own reclaim thread (DeviceImpl::reclaimLoop)
void countBackendAlloc(MemKind k) { inst.backendAllocs[size_t(k)].fetch_add(1, std::memory_order_relaxed); }
void countBackendFree(MemKind k) {
    inst.backendFrees[size_t(k)].fetch_add(1, std::memory_order_relaxed);
    if (!tlReclaimThread) inst.backendFreesOffReclaimThread.fetch_add(1, std::memory_order_relaxed);
}  // inside Device::record: its lock waits are counted apart from Recording's

uint64_t nowNs() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
void addMax(std::atomic<uint64_t>& sum, std::atomic<uint64_t>& max, uint64_t v) {
    sum.fetch_add(v, std::memory_order_relaxed);
    uint64_t m = max.load(std::memory_order_relaxed);
    while (v > m && !max.compare_exchange_weak(m, v, std::memory_order_relaxed)) {
    }
}
// A hook's call, timed.
template <class F>
void timedHook(F&& f) noexcept {
    assert(layerLocksHeld() == 0 && "a hook ran under a lock of the layer's");
    const uint64_t t0 = nowNs();
    f();
    inst.hooks.fetch_add(1, std::memory_order_relaxed);
    addMax(inst.hookNs, inst.hookMaxNs, nowNs() - t0);
}
}  // namespace

// The layer's own locks (the device's, a recording's pins and bump state, the submitters'), counted per thread as they
// are held, so a test can tell that a callback runs with none (layerLocksHeld). The backends' leaf locks, held only
// around their own maps, are not among them. One word: the low half counts every layer lock, the high half a
// recording's leaves (pin and bump) apart, so raise can tell them from the submitters' lock at no further cost.
thread_local uint32_t tlLayerLocks = 0;
constexpr uint32_t kLeafShift = 16;
template <class M, bool RecordingLeaf = false>
class Counted {
    static constexpr uint32_t kStep = 1u | (RecordingLeaf ? 1u << kLeafShift : 0u);

public:
    void lock() {
        m_.lock();
        tlLayerLocks += kStep;
    }
    bool try_lock() {
        if (!m_.try_lock()) return false;
        tlLayerLocks += kStep;
        return true;
    }
    void unlock() {
        tlLayerLocks -= kStep;
        m_.unlock();
    }

private:
    M m_;
};
using LayerMutex = Counted<std::recursive_mutex>;
using LeafMutex = Counted<std::mutex, true>;  // a recording's pin and bump locks
using SubmitMutex = Counted<std::mutex>;      // the submitters' lock

uint32_t layerLocksHeld() { return tlLayerLocks & ((1u << kLeafShift) - 1); }
[[maybe_unused]] uint32_t recordingLeavesHeld() { return tlLayerLocks >> kLeafShift; }

// The submitters' lock as submit, flushUploads and a transfer-queue commit take it: uncontended, one try; else the
// wait is timed (Instruments::submitLockWaits).
std::unique_lock<SubmitMutex> submitters(SubmitMutex& m) {
    if (m.try_lock()) return std::unique_lock<SubmitMutex>(m, std::adopt_lock);
    const uint64_t t0 = nowNs();
    m.lock();
    inst.submitLockWaits.fetch_add(1, std::memory_order_relaxed);
    inst.submitLockWaitNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
    return std::unique_lock<SubmitMutex>(m, std::adopt_lock);
}

// A lock as the device's entry points take it: uncontended, one try; else the wait is timed and counted by the
// waiting thread's role (Instruments::lockWaits).
template <class M>
class TimedLock {
public:
    explicit TimedLock(M& m) : m_(m) {
        if (m_.try_lock()) return;
        const uint64_t t0 = nowNs();
        m_.lock();
        const size_t r = size_t(tlRole);
        inst.lockWaits[r].fetch_add(1, std::memory_order_relaxed);
        inst.lockWaitNs[r].fetch_add(nowNs() - t0, std::memory_order_relaxed);
    }
    ~TimedLock() { m_.unlock(); }
    TimedLock(const TimedLock&) = delete;
    TimedLock& operator=(const TimedLock&) = delete;

private:
    M& m_;
};

Instruments instruments() {
    Instruments o;
    o.submits = inst.submits, o.submitNs = inst.submitNs, o.submitMaxNs = inst.submitMaxNs;
    o.backendSubmitNs = inst.backendSubmitNs;
    for (size_t r = 0; r < kRoles; ++r) o.lockWaits[r] = inst.lockWaits[r], o.lockWaitNs[r] = inst.lockWaitNs[r];
    o.delivered = inst.delivered, o.finishToDeliveryNs = inst.finishToDeliveryNs, o.endedOnHost = inst.endedOnHost;
    o.finishToDeliveryMaxNs = inst.finishToDeliveryMaxNs, o.delayedBehindEarlier = inst.delayedBehindEarlier;
    o.heldBehindEarlierNs = inst.heldBehindEarlierNs, o.heldBehindEarlierMaxNs = inst.heldBehindEarlierMaxNs;
    o.hooks = inst.hooks, o.hookNs = inst.hookNs, o.hookMaxNs = inst.hookMaxNs;
    o.admissions = inst.admissions, o.admissionsWaited = inst.admissionsWaited, o.walkVisits = inst.walkVisits;
    o.ticketCalls = inst.ticketCalls, o.waitsNothingScheduled = inst.waitsNothingScheduled, o.batches = inst.batches;
    o.loansDeclined = inst.loansDeclined;
    o.recordLockWaits = inst.recordLockWaits, o.recordLockWaitNs = inst.recordLockWaitNs;
    o.submitLockWaits = inst.submitLockWaits, o.submitLockWaitNs = inst.submitLockWaitNs;
    o.lockHoldMaxNs = inst.lockHoldMaxNs, o.holdsTimed = inst.timeHolds.load();
    for (size_t k = 0; k < kMemKinds; ++k) o.backendAllocs[k] = inst.backendAllocs[k], o.backendFrees[k] = inst.backendFrees[k];
    o.backendFreesOffReclaimThread = inst.backendFreesOffReclaimThread;
    return o;
}

void timeLockHolds(bool on) { inst.timeHolds.store(on, std::memory_order_relaxed); }

void resetInstruments() {
    for (auto* a : {&inst.submits, &inst.submitNs, &inst.submitMaxNs, &inst.backendSubmitNs, &inst.delivered,
                    &inst.finishToDeliveryNs, &inst.finishToDeliveryMaxNs, &inst.delayedBehindEarlier,
                    &inst.heldBehindEarlierNs, &inst.heldBehindEarlierMaxNs, &inst.hooks,
                    &inst.hookNs, &inst.hookMaxNs, &inst.admissions, &inst.admissionsWaited, &inst.walkVisits, &inst.ticketCalls,
                    &inst.waitsNothingScheduled, &inst.batches, &inst.loansDeclined, &inst.endedOnHost, &inst.recordLockWaits,
                    &inst.recordLockWaitNs, &inst.submitLockWaits, &inst.submitLockWaitNs, &inst.lockHoldMaxNs,
                    &inst.backendFreesOffReclaimThread})
        a->store(0);
    for (size_t k = 0; k < kMemKinds; ++k) inst.backendAllocs[k] = 0, inst.backendFrees[k] = 0;
    for (size_t r = 0; r < kRoles; ++r) inst.lockWaits[r] = 0, inst.lockWaitNs[r] = 0;
}

Role role() { return tlRole; }
// Inside the completing thread's window on this thread: what a callback there runs at once (a refusal's onDone, a
// record's, a growth's refusal) takes the role of its own call, and is still on the thread that has to deliver. The
// window is backendFinished's whole call, not only its delivery (pump): the release of its lock runs what the memory
// the backend released with the submission made due (a waiter, a growth's callback; Metal's parked removals), before
// pump begins.
thread_local int tlDelivering = 0;
struct DeliveryDepth {
    DeliveryDepth() { ++tlDelivering; }
    ~DeliveryDepth() { --tlDelivering; }
};
// The recording and segment whose onSegment hook this thread is running (none: null). A Readback slot is readable only
// there (RecordingImpl::readback): on another thread, or between hooks, nothing is.
struct InHook {
    const void* rec = nullptr;
    uint32_t seg = 0;
};
thread_local InHook tlInHook;
RoleScope::RoleScope(Role r) : prev_(tlRole) { tlRole = r; }
RoleScope::~RoleScope() { tlRole = prev_; }

void countDriver(DriverOp op, DriverClass cls, uint64_t n) {
    const size_t r = size_t(tlRole), k = size_t(cls);
    auto& c = op == DriverOp::Made ? counters.made : op == DriverOp::Released ? counters.released : counters.residency;
    c[r].fetch_add(n, std::memory_order_relaxed);
    if (op == DriverOp::Made) counters.madeOf[k][r].fetch_add(n, std::memory_order_relaxed);
    if (op == DriverOp::Released) counters.releasedOf[k][r].fetch_add(n, std::memory_order_relaxed);
}

void countEncoder() { counters.encoders[size_t(tlRole)].fetch_add(1, std::memory_order_relaxed); }

DriverCounts driverCounts() {
    DriverCounts out;
    for (size_t r = 0; r < kRoles; ++r) {
        out.made[r] = counters.made[r].load(std::memory_order_relaxed);
        out.released[r] = counters.released[r].load(std::memory_order_relaxed);
        out.residency[r] = counters.residency[r].load(std::memory_order_relaxed);
        out.encoders[r] = counters.encoders[r].load(std::memory_order_relaxed);
        for (size_t k = 0; k < kDriverClasses; ++k) {
            out.madeOf[k][r] = counters.madeOf[k][r].load(std::memory_order_relaxed);
            out.releasedOf[k][r] = counters.releasedOf[k][r].load(std::memory_order_relaxed);
        }
    }
    return out;
}

void resetDriverCounts() {
    for (size_t r = 0; r < kRoles; ++r) {
        counters.made[r] = 0;
        counters.released[r] = 0;
        counters.residency[r] = 0;
        counters.encoders[r] = 0;
        for (size_t k = 0; k < kDriverClasses; ++k) counters.madeOf[k][r] = 0, counters.releasedOf[k][r] = 0;
    }
}

const char* roleName(Role r) {
    switch (r) {
        case Role::Other: return "other";
        case Role::Admitting: return "admitting";
        case Role::Recording: return "recording";
        case Role::Committing: return "committing";
        case Role::Submitting: return "submitting";
        case Role::Delivering: return "delivering";
        case Role::Reclaiming: return "reclaiming";
    }
    return "unknown";
}

const char* memKindName(MemKind k) {
    switch (k) {
        case MemKind::Scratch: return "scratch";
        case MemKind::Stream: return "stream";
        case MemKind::Readback: return "readback";
        case MemKind::Textures: return "textures";
        case MemKind::Resident: return "resident";
        case MemKind::Staging: return "staging";
        case MemKind::Product: return "product";
        case MemKind::Surface: return "surface";
        case MemKind::ResidentIndex: return "resident index";
        case MemKind::ProductTextures: return "product textures";
    }
    return "unknown";
}

namespace needplan {
std::vector<size_t> victims(const Plan& p, const std::vector<Idle>& idle) {
    std::vector<bool> kept(idle.size(), false);
    for (size_t k = 0; k < 4; ++k) {
        if (!p.keep[k]) continue;
        long best = -1;
        for (size_t i = 0; i < idle.size(); ++i)
            if (size_t(idle[i].kind) == k && idle[i].bytes == p.keep[k] && (best < 0 || idle[i].age > idle[size_t(best)].age))
                best = long(i);
        if (best >= 0) kept[size_t(best)] = true;
    }
    std::vector<size_t> order;
    for (size_t i = 0; i < idle.size(); ++i)
        if (!kept[i]) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return idle[a].age < idle[b].age; });
    std::vector<size_t> out;
    uint64_t got = 0;
    for (size_t i : order) {
        if (got >= p.shortfall) break;
        out.push_back(i), got += idle[i].bytes;
    }
    // Older ones that a later, larger one made needless stay: the next frame would make them again.
    for (size_t n = out.size(); n-- > 0;)
        if (got - idle[out[n]].bytes >= p.shortfall) got -= idle[out[n]].bytes, out.erase(out.begin() + std::ptrdiff_t(n));
    return out;
}
}  // namespace needplan

// A ticket stores its obstacle as needplan's value and RoomTicket::obstacle reads it as gpu.h's: the two enums map one
// to one, by value.
static_assert(uint8_t(needplan::Obstacle::None) == uint8_t(RoomObstacle::None) &&
                  uint8_t(needplan::Obstacle::Bound) == uint8_t(RoomObstacle::Bound) &&
                  uint8_t(needplan::Obstacle::Budget) == uint8_t(RoomObstacle::Budget) &&
                  uint8_t(needplan::Obstacle::Device) == uint8_t(RoomObstacle::Device) &&
                  uint8_t(needplan::Obstacle::Gate) == uint8_t(RoomObstacle::Gate) &&
                  uint8_t(needplan::Obstacle::Surface) == uint8_t(RoomObstacle::Surface) &&
                  uint8_t(needplan::Obstacle::Growth) == uint8_t(RoomObstacle::Growth) &&
                  uint8_t(needplan::Obstacle::Frame) == uint8_t(RoomObstacle::Frame),
              "needplan::Obstacle and gpu::RoomObstacle map one to one");

// The frame's call and its room's sample live with the frame (the unnamed namespace below), declared here for the
// ticket helper.
namespace {
class FrameImpl;
class DeviceImpl;
class FrameSample;

// A call of a frame into the layer (gpu.h, "Stalls"; D1: its call ends the refusal it waits on, told or not; a
// registered growth waits on), constructed in the entry's hold before anything the entry decides: for a frame of the
// device that is not released, it ends that refusal, the one way to (DeviceImpl::beginCall is private to it). Every
// public entry that takes a frame and can place for it constructs one: Frame::stream and Device::record (on each
// attempt), both Frame::grow forms, Recording::holdReadback. A query (Frame::shortfall, reserved, used, held) is no
// call, and Frame::release ends the frame instead (ended). It alone samples the frame's room for a ticket (sample).
class FrameCall {
public:
    FrameCall(DeviceImpl& d, FrameImpl* f);  // under d's lock
    // The refusal this call has just recorded, `serial` (TA::serial of its ticket), is answered as no wait
    // (Recording::holdReadback, ReadsInHook): it ends as the call's start ended the one before.
    void noWait(uint64_t serial);
    // The frame's room as this call's hold found it: what a placement's ticket carries (TA::placement).
    FrameSample sample() const;
    FrameCall(const FrameCall&) = delete;
    FrameCall& operator=(const FrameCall&) = delete;

private:
    DeviceImpl& d_;
    FrameImpl* f_;
};

// A frame's usable-local-change generation as an entry's hold found it (FrameCall::sample), the only form a placement's
// ticket takes it in (TA::placement, DeviceImpl::placementAnswer): a ticket answered in a later hold (a call's exit, a
// pass refused after its open) carries the sample of the hold that decided, never one read where it is built, so a
// slot coming back or a release in between calls it (the same-hold rule; gpu.h, RoomTicket).
class FrameSample {
public:
    FrameSample() = default;
    FrameImpl* frame() const { return f_; }
    uint64_t seq() const { return seq_; }
    uint64_t gen() const { return gen_; }

private:
    friend class FrameCall;
    FrameSample(FrameImpl* f, uint64_t seq, uint64_t gen) : f_(f), seq_(seq), gen_(gen) {}
    FrameImpl* f_ = nullptr;
    uint64_t seq_ = 0, gen_ = 0;
};

// The one answer of a placement call (record, Frame::stream) or of a pass's memory refusal after its open: its Refusal
// and, for a recording, its kind, diagnostic and shortfall (gpu.h, Recording::refused, refusal, refusalKind,
// refusalShortfall). Only the Composer builds one, from the one fact it picks, so no path answers a call apart from it
// and none mixes two facts into one answer. Not composed(): the call's own answer stands as its attempt built it.
class Composer;
class CallAnswer {
public:
    bool composed() const { return composed_; }
    const Refusal& refused() const { return refused_; }
    RefusalKind kind() const { return kind_; }
    const std::string& why() const { return why_; }
    uint64_t shortfall() const { return shortfall_; }
    // The diagnostic, moved out (record's and a pass's report): a move, which cannot throw once a wait is recorded.
    std::string takeWhy() { return std::move(why_); }

private:
    friend class Composer;
    CallAnswer() = default;
    CallAnswer(Refusal r, RefusalKind kind, std::string why)
        : composed_(true), refused_(r), kind_(kind), why_(std::move(why)) {}
    bool composed_ = false;
    Refusal refused_;
    RefusalKind kind_ = RefusalKind::None;
    std::string why_;
    uint64_t shortfall_ = 0;  // a physical refusal carries none (gpu.h, RefusalKind)
};
}  // namespace

// The one place a ticket and a refusal are built and read (gpu.h, RoomTicket, Refusal): callers only pass them back.
struct TicketAccess {
    // A ticket of `token` (needplan::Token), refused under `scope` on device `device`; `frame`: a frame's admission
    // number (a Frame ticket's frame; a placement's Device ticket's, whose own memory its E6 counts out), 0 none.
    static RoomTicket ticket(const needplan::Token& token, uint64_t device, const void* scope, uint64_t frame,
                             uint64_t bytes) {
        RoomTicket t;
        t.obstacle_ = uint8_t(token.obstacle);
        t.device_ = device, t.scope_ = scope, t.frame_ = frame, t.bytes_ = bytes;
        switch (token.obstacle) {
            case needplan::Obstacle::Device:
                t.sample_[0] = token.returnGen, t.sample_[1] = token.credits, t.sample_[2] = token.cohort;
                break;
            case needplan::Obstacle::Gate: t.sample_[0] = token.returnGen; break;
            case needplan::Obstacle::Frame: t.sample_[0] = token.frameGen; break;
            default: t.sample_[0] = token.marks; break;
        }
        return t;
    }
    static needplan::Token token(const RoomTicket& t) {
        const auto o = needplan::Obstacle(t.obstacle_);
        switch (o) {
            case needplan::Obstacle::Device:
                return {o, 0, t.sample_[0], t.sample_[1], t.sample_[2], 0};
            case needplan::Obstacle::Gate: return {o, 0, t.sample_[0], 0, needplan::kNoCohort, 0};
            case needplan::Obstacle::Frame: return {o, 0, 0, 0, needplan::kNoCohort, t.sample_[0]};
            default: return {o, t.sample_[0], 0, 0, needplan::kNoCohort, 0};
        }
    }
    static uint64_t device(const RoomTicket& t) { return t.device_; }
    static const void* scope(const RoomTicket& t) { return t.scope_; }
    static uint64_t frame(const RoomTicket& t) { return t.frame_; }
    static uint64_t bytes(const RoomTicket& t) { return t.bytes_; }
    static uint64_t frameGen(const RoomTicket& t) { return t.frameGen_; }
    // A device refusal no fresh make caused (a placed texture in an arena the frame holds, a pass's memory at its
    // open): its request adds no charge, so a registration judges it on none (DeviceImpl::nowFor's `fits`).
    static bool noMake(const RoomTicket& t) { return t.noMake_; }
    static void markNoMake(Refusal& r) {
        if (r.state_ == Refusal::State::Wait) r.ticket_.noMake_ = true;
    }
    // The serial of the refusal that recorded its frame's wait (DeviceImpl::placementAnswer), 0 for none: a wake of the
    // ticket acts on that record alone.
    static uint64_t serial(const RoomTicket& t) { return t.serial_; }
    static void issue(Refusal& r, uint64_t serial) {
        if (r.state_ == Refusal::State::Wait) r.ticket_.serial_ = serial;
    }
    // Lineage (gpu.h): an admission's or a creation's gated entry, and what its retry presents.
    static Lineage lineage(uint64_t device, const void* root, const LineageShape& shape, uint64_t returnGen,
                           uint64_t credits) {
        Lineage l;
        l.entered_ = true, l.device_ = device, l.root_ = root, l.shape_ = shape;
        l.returnGen_ = returnGen, l.credits_ = credits;
        return l;
    }
    static bool matches(const Lineage& l, uint64_t device, const void* root, const LineageShape& shape) {
        return l.entered_ && l.device_ == device && l.root_ == root && l.shape_ == shape;
    }
    static uint64_t returnGen(const Lineage& l) { return l.returnGen_; }
    static uint64_t credits(const Lineage& l) { return l.credits_; }
    static void setLineage(Refusal& r, const Lineage& l) { r.lineage_ = l; }
    // A placement's ticket (not a Frame ticket, which samples the generation itself): its frame's identity and its
    // usable-local-change generation at the refusal, so a slot coming back to the frame calls it.
    static void placement(Refusal& r, const FrameSample& s) {
        if (r.state_ != Refusal::State::Wait || r.ticket_.obstacle_ == uint8_t(needplan::Obstacle::Frame)) return;
        r.ticket_.frame_ = s.seq(), r.ticket_.frameGen_ = s.gen() + 1;  // 0: none
    }
    static Refusal wait(const RoomTicket& t) {
        Refusal r;
        r.state_ = Refusal::State::Wait, r.ticket_ = t;
        return r;
    }
    static Refusal never() {
        Refusal r;
        r.state_ = Refusal::State::Never;
        return r;
    }
    static Refusal ownEvent(Refusal::Action a) {
        Refusal r;
        r.state_ = Refusal::State::OwnEvent, r.action_ = a;
        return r;
    }
};
// The ticket's form (gpu.h, RoomTicket): plain ids and generations.
static_assert(std::is_trivially_copyable_v<RoomTicket> && std::is_trivially_destructible_v<RoomTicket>);
static_assert(std::is_trivially_copyable_v<Refusal> && std::is_trivially_destructible_v<Refusal>);
static_assert(std::is_trivially_copyable_v<Lineage> && std::is_trivially_destructible_v<Lineage>);
static_assert(std::is_trivially_destructible_v<Frame::StreamAnswer>);

namespace {

using TA = TicketAccess;

class DeviceImpl;
class RecordingImpl;
class FrameImpl;
class WaitBook;
class ProductImpl;
class SurfaceImpl;
class RangeImpl;
class BudgetImpl;
// A maker's entry (needplan::enter) and where it is charged: the budget whose chain it is charged along, and whether it
// places or admits in that root's frame pool (the stall's scopes, needplan::StallBudget::poolMakers).
struct MakerEntry : needplan::Entry {
    BudgetImpl* on = nullptr;
    bool pool = false;
};

// A chunk the frame pool has to make before a call can go on: made outside the device's lock (NX3), then the call is
// retried and takes it.
struct Growth {
    BudgetImpl* root = nullptr;
    MemKind kind = MemKind::Scratch;
    uint64_t size = 0;
    // Its root's marks as its room was reserved: a limit cut's undo waits on them (the cut moved them), so it is called
    // at once.
    uint64_t marks = 0;
    explicit operator bool() const { return size != 0; }
};

using Deferred = std::vector<std::function<void()>>;

// An admission's or a creation's call on this thread (DeviceImpl::LineageScope, gpu.h Lineage): the lineage its retry
// presented, its root and its shape. A callback runs outside it (LineageOutside): a call it makes is its own.
struct LineageCall {
    bool active = false;
    Lineage presented;
    const BudgetImpl* root = nullptr;
    LineageShape shape;
};
thread_local LineageCall tlLineage;
struct LineageOutside {
    LineageCall prev = tlLineage;
    LineageOutside() { tlLineage = {}; }
    ~LineageOutside() { tlLineage = prev; }
    LineageOutside(const LineageOutside&) = delete;
    LineageOutside& operator=(const LineageOutside&) = delete;
};

// A call's own callbacks, made under the lock and run by the call after unlocking. A callback does not throw (gpu.h):
// a throw terminates here, at the throw.
void runAll(Deferred& d) noexcept {
    // The threading model's own check, on in every build with assertions (the sanitize presets): a callback, and the
    // destruction of what it captured, run with no lock of the layer's held on this thread.
    assert((d.empty() || layerLocksHeld() == 0) && "a callback ran under a lock of the layer's");
    if (d.empty()) return;
    LineageOutside outside;
    for (auto& f : d) f();
    d.clear();
}
// A hook or waiter called directly, under the same rule.
template <class F, class... A>
void callOut(F& f, A&... a) noexcept {
    assert(layerLocksHeld() == 0 && "a callback ran under a lock of the layer's");
    LineageOutside outside;
    f(a...);
}
static_assert(noexcept(runAll(std::declval<Deferred&>())), "a callback's throw terminates at the throw");

// The device's lock, and the callbacks a hold of it defers: a budget's room waiters, whatever credit made room for them
// (a completion, a list's end, a drop, a resize, a destructor), and what a destructor made, since a destructor may run
// under the lock, where no callback may run. Only the holder defers (under the lock), and its outermost release takes
// what its hold deferred, so the list is empty whenever the lock is free and every callback runs on the thread whose
// call deferred it, after that thread has released the lock: never on another thread's call, so never under a mutex
// some other caller holds. No caller decides whether to run them.
class DeviceMutex {
public:
    // Recursive. Whether a hold is the thread's outermost is a count only the holder touches, so no thread-local and no
    // atomic is added to taking the lock.
    // Uncontended, one try; else the wait is timed and counted by the waiting thread's role (Instruments::lockWaits).
    // A wait inside Device::record is counted apart (Instruments::recordLockWaits). The instrumented arm
    // (timeLockHolds) also times each outermost hold; otherwise no clock is read while the lock is held or uncontended.
    void lock() {
        if (!m_.try_lock()) {
            const uint64_t t0 = nowNs();
            m_.lock();
            const uint64_t ns = nowNs() - t0;
            if (tlInRecord) {
                inst.recordLockWaits.fetch_add(1, std::memory_order_relaxed);
                inst.recordLockWaitNs.fetch_add(ns, std::memory_order_relaxed);
            } else {
                const size_t r = size_t(tlRole);
                inst.lockWaits[r].fetch_add(1, std::memory_order_relaxed);
                inst.lockWaitNs[r].fetch_add(ns, std::memory_order_relaxed);
            }
        }
        if (depth_++ == 0) heldSince_ = inst.timeHolds.load(std::memory_order_relaxed) ? nowNs() : 0;
    }
    // Releases one hold; the outermost takes what its hold deferred into `taken`, for the caller to run once unlocked.
    // Before it lets go, while still holding, the outermost runs the release hook when something a waiter could wait on
    // changed in the hold (DeviceImpl::decide): what that defers is taken with the rest.
    void unlock(Deferred& taken) {
        for (int i = 0; depth_ == 1 && changed_ && hook_ && !closing_ && i < 64; ++i) {
            changed_ = false;
            hook_(hookCtx_);
        }
        if (--depth_ == 0) {
            for (auto& f : pending_) taken.push_back(std::move(f));
            pending_.clear();
            if (heldSince_) {
                uint64_t held = nowNs() - heldSince_, m = inst.lockHoldMaxNs.load(std::memory_order_relaxed);
                while (held > m && !inst.lockHoldMaxNs.compare_exchange_weak(m, held, std::memory_order_relaxed)) {
                }
            }
        }
        m_.unlock();
    }
    // Under the lock. A closing device's are kept, never run, and destroyed outside the lock (destroyDiscarded).
    void defer(std::function<void()> f) { (closing_ ? discarded_ : pending_).push_back(std::move(f)); }
    // Under the lock, first of a closing device's steps (DeviceImpl::~DeviceImpl): from here nothing deferred runs.
    void close() {
        closing_ = true;
        for (auto& f : pending_) discarded_.push_back(std::move(f));
        pending_.clear();
    }
    bool closing() const { return closing_; }  // under the lock
    // Under the lock: something a waiter could wait on changed (a credit, a free, a surface freed, a growth's or a
    // reservation's end, a frame's finish or release, a growth waiting or no longer).
    void changed() { changed_ = true; }
    void onRelease(void (*hook)(void*), void* ctx) { hook_ = hook, hookCtx_ = ctx; }
    bool nothingDeferred() const { return pending_.empty(); }  // under the lock
    // Not held: destroys what was discarded, and what that destruction discards in turn, outside the lock.
    void destroyDiscarded() {
        for (;;) {
            Deferred d, taken;
            lock();
            d.swap(discarded_);
            unlock(taken);
            if (d.empty()) return;
        }
    }
    void defer(Deferred& d) {
        for (auto& f : d) defer(std::move(f));
        d.clear();
    }
    // A destructor's callbacks, made under the lock it has released: run once the thread holds it no more.
    void settle(Deferred& d) {
        lock();
        defer(d);
        Deferred taken;
        unlock(taken);
        runAll(taken);
    }
    bool tryLockElsewhere() {  // testing (deviceLockHeld)
        if (!m_.try_lock()) return false;
        m_.unlock();
        return true;
    }

private:
    LayerMutex m_;
    uint32_t depth_ = 0;
    uint64_t heldSince_ = 0;  // the outermost hold's start, on the instrumented arm (holder only)
    Deferred pending_;
    bool closing_ = false;
    Deferred discarded_;
    bool changed_ = false;
    void (*hook_)(void*) = nullptr;
    void* hookCtx_ = nullptr;
};

class DeviceLock {
public:
    explicit DeviceLock(DeviceMutex& m) : m_(m) { m_.lock(); }
    ~DeviceLock() {
        Deferred taken;
        m_.unlock(taken);
        runAll(taken);
    }
    DeviceLock(const DeviceLock&) = delete;
    DeviceLock& operator=(const DeviceLock&) = delete;

private:
    DeviceMutex& m_;
};

// A hold made under the submitters' lock: what it deferred is handed to `out`, which the call runs once it has let the
// submitters' lock go too (a callback runs under no lock of the layer's; a waiter may submit).
class DeviceLockInto {
public:
    DeviceLockInto(DeviceMutex& m, Deferred& out) : m_(m), out_(out) { m_.lock(); }
    ~DeviceLockInto() { m_.unlock(out_); }
    DeviceLockInto(const DeviceLockInto&) = delete;
    DeviceLockInto& operator=(const DeviceLockInto&) = delete;

private:
    DeviceMutex& m_;
    Deferred& out_;
};

// For a call that unlocks on its way (a hook, a wait): unlock() takes what the hold deferred and runs nothing (the
// condition variable's wait unlocks through it, holding its own mutex); runTaken() runs it, unlocked, where the call
// can, and the end of the hold runs the rest.
class DeviceUniqueLock {
public:
    explicit DeviceUniqueLock(DeviceMutex& m) : m_(m) { lock(); }
    ~DeviceUniqueLock() {
        if (owns_) unlock();
        runAll(taken_);
    }
    void lock() {
        m_.lock();
        owns_ = true;
    }
    void unlock() {
        owns_ = false;
        m_.unlock(taken_);
    }
    void runTaken() { runAll(taken_); }  // unlocked
    // The waits the threading model allows on the device's lock (wait(serial), the reclaim thread's, an owner's reclaim
    // for another thread's frees and a close for the delivering thread) go through here: a hold that waits has nothing
    // deferred, run already or never made (asserted in builds with assertions).
    template <class Cv, class... A>
    auto waitOn(Cv& cv, A&&... a) {
        assert(owns_ && taken_.empty() && m_.nothingDeferred() && "a hold waited with callbacks deferred");
        return cv.wait(*this, std::forward<A>(a)...);
    }
    template <class Cv, class T>
    auto waitUntil(Cv& cv, const T& due) {
        assert(owns_ && taken_.empty() && m_.nothingDeferred() && "a hold waited with callbacks deferred");
        return cv.wait_until(*this, due);
    }
    DeviceUniqueLock(const DeviceUniqueLock&) = delete;
    DeviceUniqueLock& operator=(const DeviceUniqueLock&) = delete;

private:
    DeviceMutex& m_;
    bool owns_ = false;
    Deferred taken_;
};

enum class Verdict : uint8_t { Pending, Good, Bad };

// What other objects read of a recording's segments: each one's serial (0: not submitted) and verdict. Kept apart from
// the recording, so that what refers to a segment (a product's producer, a kept slot's last writer, a surface's
// finisher, a reader's writers) does not keep the recording, its frame and its products alive: those hold the
// recording's objects in turn, and a cycle would leak them all.
struct SegLedger {
    uint64_t recording = 0;  // the recording's id
    std::vector<Serial> serial;
    std::vector<Verdict> verdict;
    // Accepted as already Invalidated (empty: gpu.h, Outcome): known bad at submit, while its verdict stays Pending
    // until its event, so that Recording::settled and the Readback hook's wait see its hook as not yet returned.
    std::vector<uint8_t> emptyAtSubmit;
    int32_t stoppedAt = INT32_MAX;  // its first segment that will never be submitted (the recording stopped there)
};

// A segment of a recording, as other objects refer to it.
struct SegRef {
    std::shared_ptr<SegLedger> ledger;
    int32_t seg = -1;
    explicit operator bool() const { return ledger && seg >= 0; }
    bool operator==(const SegRef& o) const { return ledger == o.ledger && seg == o.seg; }
    Verdict verdict() const { return ledger->verdict[size_t(seg)]; }
    Serial serial() const { return ledger->serial[size_t(seg)]; }
    bool neverSubmitted() const { return serial() == 0 && seg >= ledger->stoppedAt; }
    bool pending() const { return serial() == 0 && seg < ledger->stoppedAt; }  // may still be submitted
};

// ---------------------------------------------------------------------------------------------------------------------
// Budgets
// ---------------------------------------------------------------------------------------------------------------------

// A chunk of the queue's memory (gpu.h, "The queue's memory"), from the commit that makes it or takes it from the idle
// until its last holder finishes. Under the device's lock.
struct QueueChunk {
    // The kinds that have one, by the index a share of them has.
    static constexpr int kKinds = 2;
    static constexpr MemKind kindOf(int i) { return i ? MemKind::Textures : MemKind::Scratch; }
    Allocation alloc;    // id 0: not made yet
    uint64_t bytes = 0;  // the chunk's
    uint32_t turn = 0;   // whose (FramePool::OfQueue)
    bool stands = true;  // new shares join it, from when it is made; false: a frame's admitted without loans, of its own size, beside a larger one
    // The frames that hold it, by the budget each was admitted under and what its share is charged.
    struct Holder {
        const BudgetImpl* budget = nullptr;
        uint64_t charge = 0;
    };
    std::vector<Holder> holders;
    // What it is charged to `b`: the most a holder under `b` is charged, for they use the same bytes in turn.
    uint64_t chargeAt(const BudgetImpl* b) const;
    // Its images, by place: each one's description, its texture, the recordings that bind it now, and when it was last
    // bound (`ticks`).
    struct Image {
        TextureDesc desc;
        uint64_t texture = 0, used = 0;
        uint32_t users = 0;
    };
    std::unordered_map<uint64_t, std::vector<Image>> images;
    size_t imageCount = 0;
    uint64_t ticks = 0;
};

// The frame pool of a root budget (core.h, framepool): the chunks frames under it took, lent or idle. `held` is never
// more than the root's limit: a frame's chunks are never more than its reservation, which the budget charged, and idle
// chunks are freed before a new chunk would pass the limit.
struct FramePool {
    // What an admission asked for, by kind, before any rounding: requests of one size class differ here, and a unit
    // that comes back asks the same again.
    using Asked = std::array<uint64_t, 4>;
    struct Chunk {
        Allocation alloc;
        bool fresh = false;  // made for a call's retry (makeChunk), which takes it: no reuse
        Asked asked{};       // the request of the frame that last held it, whose images it keeps (keptImages_)
        uint64_t age = 0;    // when it went idle (the pool's count): the reclaim step keeps the most recent
    };
    // The idle chunks, by kind and size, each shape's oldest first: an admission's lookup is a search of the shapes and
    // of a shape's few most recent, never a walk of every idle chunk (a burst's stay idle until the reclaim step).
    class Idle {
    public:
        void push(const Allocation& a, bool fresh, const Asked& asked) {
            shapes_[{int(a.kind), a.bytes}].push_back({a, fresh, asked, ++age_});
            ++count_, bytes_ += a.bytes;
        }
        // An idle chunk of exactly this kind and size: one the same request last held, whose kept images the frame
        // binds again, if one of the shape's kAskedLook most recent is; else the most recent.
        static constexpr size_t kAskedLook = 64;  // past any loop's units, short of a walk of a burst's chunks
        bool takeExact(MemKind kind, uint64_t size, const Asked& asked, Chunk& out) {
            auto it = shapes_.find({int(kind), size});
            if (it != shapes_.end()) {
                auto& v = it->second;
                const size_t looked = std::min(v.size(), kAskedLook);
                for (size_t i = 1; i <= looked; ++i) {
                    inst.walkVisits.fetch_add(1, std::memory_order_relaxed);
                    if (v[v.size() - i].asked == asked) return takeId(kind, size, v[v.size() - i].alloc.id, out);
                }
            }
            return take(it, out);
        }
        // The most recent of the smallest idle size of this kind that holds `size`.
        bool takeAtLeast(MemKind kind, uint64_t size, Chunk& out) {
            auto it = shapes_.lower_bound({int(kind), size});
            return it != shapes_.end() && it->first.first == int(kind) && take(it, out);
        }
        // The idle chunk with this allocation id, of this kind and size (an admission's own, made for it).
        bool takeId(MemKind kind, uint64_t size, uint64_t id, Chunk& out) {
            auto it = shapes_.find({int(kind), size});
            if (it == shapes_.end()) return false;
            auto& v = it->second;
            for (size_t i = v.size(); i-- > 0;)
                if (v[i].alloc.id == id) {
                    out = v[i];
                    v.erase(v.begin() + std::ptrdiff_t(i));
                    if (v.empty()) shapes_.erase(it);
                    --count_, bytes_ -= out.alloc.bytes;
                    return true;
                }
            return false;
        }
        // Whether takeExact would find one (the decision's lookup).
        bool hasExact(MemKind kind, uint64_t size) const {
            auto it = shapes_.find({int(kind), size});
            return it != shapes_.end() && !it->second.empty();
        }
        // The bytes of the chunk a loan takes when no exact one is idle (takeAtLeast): the smallest idle size of this
        // kind larger than `size`; 0 when there is none.
        uint64_t loanBytes(MemKind kind, uint64_t size) const {
            auto it = shapes_.upper_bound({int(kind), size});
            return it != shapes_.end() && it->first.first == int(kind) && !it->second.empty() ? it->first.second : 0;
        }
        // Every idle chunk, the most recent first, taken out (the reclaim step and the close: off the frame's path).
        std::vector<Chunk> takeAll() {
            std::vector<Chunk> all;
            for (auto& [shape, v] : shapes_) all.insert(all.end(), v.begin(), v.end());
            std::sort(all.begin(), all.end(), [](const Chunk& a, const Chunk& b) { return a.age > b.age; });
            shapes_.clear(), count_ = 0, bytes_ = 0;
            return all;
        }
        // Puts a chunk back with its age (the reclaim step's kept ones).
        void restore(const Chunk& c) {
            auto& v = shapes_[{int(c.alloc.kind), c.alloc.bytes}];
            v.insert(std::upper_bound(v.begin(), v.end(), c.age, [](uint64_t age, const Chunk& x) { return age < x.age; }),
                     c);
            ++count_, bytes_ += c.alloc.bytes;
        }
        template <class F>
        void forEach(F&& f) const {
            for (const auto& [shape, v] : shapes_)
                for (const Chunk& c : v) f(c);
        }
        bool empty() const { return count_ == 0; }
        size_t size() const { return count_; }
        uint64_t bytes() const { return bytes_; }

    private:
        bool take(std::map<std::pair<int, uint64_t>, std::vector<Chunk>>::iterator it, Chunk& out) {
            if (it == shapes_.end() || it->second.empty()) return false;
            out = it->second.back();
            it->second.pop_back();
            if (it->second.empty()) shapes_.erase(it);
            --count_, bytes_ -= out.alloc.bytes;
            return true;
        }
        std::map<std::pair<int, uint64_t>, std::vector<Chunk>> shapes_;
        size_t count_ = 0;
        uint64_t bytes_ = 0, age_ = 0;
    };
    Idle idle;
    uint64_t held = 0, chunks = 0;
    // Chunks counted in `held` while they are made outside the lock (makeChunk): room that can come back (E6: nothingBack),
    // as the grower's frame goes, or at once if the device refuses the chunk (decide() sees `held` fall).
    uint64_t growing = 0;
    uint64_t made = 0, freed = 0, reused = 0;
    uint64_t textureMade = 0, textureFreed = 0;  // of made and freed, the chunks of texture memory
    uint64_t backendHeld = 0;  // its chunks on the retire list that the backend held until a serial (not teardown)
    // Of `held`, the chunks whose free has started (on the retire list, or taken by a reclaim step): counted as
    // returned room by the decision (needplan::decide).
    uint64_t retiring = 0;
    // Admission tickets under this root called and not yet followed by an admission's answer: the counters'
    // attribution of a retry to a call (Instruments::waitsNothingScheduled), an estimate, since a retry names no ticket.
    uint64_t calls = 0;
    // Chunks made outside the lock for a call's retry (makeChunk), counted in `held` and outside the idle set, so that
    // no other call takes them and no reclaim step frees them: the retry takes its own (DeviceImpl::takeChunk), and a
    // call that leaves one unused publishes it idle as it returns (ClaimScope).
    std::vector<Chunk> claimed;
    // The queue's memory, by QueueChunk's kinds. Its turns (DeviceOptions::queueChunks), which the frames take one after
    // another: of each, the chunk that new shares join while it has a holder, and the last one's allocation, looked for
    // among the idle once it has none. And whether an admission makes a chunk now, for any turn.
    struct OfQueue {
        struct Turn {
            std::shared_ptr<QueueChunk> stands;
            uint64_t last = 0;
        };
        Turn turns[DeviceOptions::kMostQueueChunks];
        uint32_t next = 0;
        bool making = false;
        Turn& turn() { return turns[next]; }
    };
    OfQueue queue[QueueChunk::kKinds];
    // `held` and `retiring` by kind, for what the system's budget counts (BudgetImpl::systemBound).
    uint64_t heldBy[kMemKinds] = {}, retiringBy[kMemKinds] = {};
    void hold(MemKind k, uint64_t bytes) { held += bytes, heldBy[size_t(k)] += bytes; }
    void unhold(MemKind k, uint64_t bytes) { held -= bytes, heldBy[size_t(k)] -= bytes; }
    void retire(MemKind k, uint64_t bytes) { retiring += bytes, retiringBy[size_t(k)] += bytes; }
    void retired(MemKind k, uint64_t bytes) {
        const uint64_t gone = std::min(retiring, bytes);
        retiring -= gone, retiringBy[size_t(k)] -= gone;
    }
    // Sums over the kinds in `kinds` (one bit a MemKind).
    static constexpr uint32_t kAll = (1u << kMemKinds) - 1;
    static uint64_t sum(const uint64_t (&by)[kMemKinds], uint32_t kinds) {
        uint64_t n = 0;
        for (size_t k = 0; k < kMemKinds; ++k) n += kinds >> k & 1 ? by[k] : 0;
        return n;
    }
    uint64_t idleOf(uint32_t kinds) const {
        uint64_t n = 0;
        idle.forEach([&](const Chunk& c) { n += kinds >> int(c.alloc.kind) & 1 ? c.alloc.bytes : 0; });
        return n;
    }
};

// Memory of no owner kept for the next request of its size and kind: resident byte ranges, products' chunks and idle
// staging (gpu.h, "Release"). A request takes the most recently kept of its size, so what a loop no longer
// needs grows old. Under the device's lock; a steady loop's keeping and taking allocate nothing.
class KeptMemory {
public:
    using Time = std::chrono::steady_clock::time_point;
    struct Entry {
        Allocation alloc;
        BudgetImpl* root = nullptr;  // the root it was charged to, which counts it; none for idle staging
        uint64_t charged = 0;        // a range: what it was charged there, the bytes asked for, not its size class
        Time since;                  // by the device's active clock (DeviceImpl::activeNow)
        bool idle = false;           // an owner let it go with no frame in flight: a pause ends its keeping
        bool ahead = false;          // made for products to come (Device::makeAhead): goes before the rest
        uint64_t image = 0;          // a product's chunk: the texture still placed in it, all of it, and its description
        TextureDesc desc{};
        bool product() const { return productKind(alloc.kind); }
    };
    void push(const Entry& e);
    bool take(MemKind k, uint64_t bytes, Allocation& out) {
        Entry e;
        if (!take(k, bytes, nullptr, [](uint64_t) { return true; }, e)) return false;
        return out = e.alloc, true;
    }
    // The most recently kept of this kind and size. A chunk of textures: one with the image `want` describes, else one
    // with none, else one whose image `clear` says may have another in its place.
    template <class F>
    bool take(MemKind k, uint64_t bytes, const TextureDesc* want, F&& clear, Entry& out) {
        const auto at = bySize_.find({int(k), bytes});
        if (at == bySize_.end() || at->second.empty()) return false;
        std::vector<Place>& v = at->second;
        size_t found = v.size();
        if (holdsTextures(k)) {
            size_t bare = v.size();
            for (size_t i = v.size(); i-- > 0 && found == v.size();) {
                if (want && v[i]->image && v[i]->desc == *want) found = i;
                if (!v[i]->image && bare == v.size()) bare = i;
            }
            if (found == v.size()) found = bare;
            for (size_t i = v.size(); i-- > 0 && found == v.size();)
                if (clear(v[i]->image)) found = i;
            if (found == v.size()) return false;
        } else {
            found = v.size() - 1;
        }
        out = *v[found];
        remove(v[found]);
        return true;
    }
    size_t count(MemKind k, uint64_t bytes) const {
        const auto at = bySize_.find({int(k), bytes});
        return at == bySize_.end() ? 0 : at->second.size();
    }
    const Entry* oldest() const { return byAge_.empty() ? nullptr : &byAge_.front(); }
    // Takes out the oldest; or the oldest of a root's (none: of the staging), of its products' chunks or of its ranges,
    // one made ahead before the rest.
    Entry takeOldest() {
        const Entry e = byAge_.front();
        remove(byAge_.begin());
        return e;
    }
    bool takeOldest(const BudgetImpl* root, bool products, Entry& out);
    // Takes out each entry `goes(entry)` says, the most recently kept asked first.
    template <class F>
    void takeOut(F&& goes, std::vector<Entry>& out) {
        for (auto it = byAge_.end(); it != byAge_.begin();) {
            --it;
            if (goes(*it)) out.push_back(*it), it = remove(it);
        }
    }
    bool empty() const { return byAge_.empty(); }
    size_t size() const { return byAge_.size(); }
    uint64_t bytes() const { return bytes_; }
    uint64_t bytesOf(uint32_t kinds) const { return FramePool::sum(by_, kinds); }  // one bit a MemKind
    bool anyIdle() const { return idle_ != 0; }

private:
    using Place = std::list<Entry>::iterator;
    Place remove(Place it);  // the next
    std::list<Entry> byAge_, free_;  // oldest first; list nodes to use again
    std::map<std::pair<int, uint64_t>, std::vector<Place>> bySize_;  // each oldest first
    uint64_t bytes_ = 0, by_[kMemKinds] = {};
    size_t idle_ = 0;  // of them, those let go with no frame in flight (Entry::idle)
    size_t ahead_ = 0;
};

// What a root's products hold of the device (gpu.h, "A product's memory"), in the device's bytes: chunks whole, from before their
// make to their free. `kept`: of it, chunks with no product (KeptMemory). `leaving`: on their way to their free. And what
// products are charged of the root's `used_`.
struct ProductsHeld {
    uint64_t held = 0, kept = 0, leaving = 0, charged = 0;
    // What only a product's end gives back.
    uint64_t standing() const { return held - std::min(held, satAdd(kept, leaving)); }
};

class BudgetImpl final : public Budget {
public:
    BudgetImpl(DeviceImpl* d, std::string name, uint64_t limit, BudgetImpl* parent)
        : dev_(d), name_(std::move(name)), limit_(limit), parent_(parent) {}
    const std::string& name() const override { return name_; }
    uint64_t limit() const override;
    uint64_t bound() const override { return std::min(lim(), systemBound.load(std::memory_order_relaxed)); }
    void setLimit(uint64_t bytes) override;
    uint64_t used() const override;
    Budget* child(std::string name, uint64_t limit) override;
    bool whenRoom(const RoomTicket& t, std::function<void()> fn) override;

    // Under the device's lock. No sum: at a limit near 2^64 what is used and what is asked may add up past it.
    static bool within(uint64_t used, uint64_t bytes, uint64_t limit) { return used <= limit && bytes <= limit - used; }
    bool fits(uint64_t bytes) const {
        for (const BudgetImpl* b = this; b; b = b->parent_)
            if (!within(b->used_, bytes, b->lim())) return false;
        return true;
    }
    // UINT64_MAX is a saturated charge (core.h, charges): never fits, a limit of UINT64_MAX included.
    bool everFits(uint64_t bytes) const {
        for (const BudgetImpl* b = this; b; b = b->parent_)
            if (bytes == UINT64_MAX || bytes > b->lim()) return false;
        return true;
    }
    uint64_t room() const {
        uint64_t r = ~0ull;
        for (const BudgetImpl* b = this; b; b = b->parent_) r = std::min(r, b->lim() - std::min(b->lim(), b->used_));
        return r;
    }
    void charge(uint64_t bytes) {
        for (BudgetImpl* b = this; b; b = b->parent_) b->used_ += bytes;
        boundKept();
    }
    // The queue's memory (gpu.h): what joining `c` at `charge` adds along the chain, whether that fits beside `bytes`, and
    // the join and the leave themselves. A commit undone (`undone`) returns what it charged and brings no room back, as
    // rollBack does: a gated call's own is no credit to it.
    using Joins = std::span<const std::pair<const QueueChunk*, uint64_t>>;
    uint64_t addedHere(Joins) const;    // to this budget
    uint64_t addedAtMost(Joins) const;  // the most to one on its chain
    bool fitsBeside(uint64_t bytes, Joins) const;
    void join(QueueChunk& c, uint64_t charge);
    void leave(QueueChunk& c, uint64_t charge, bool undone);
    // A root's: what its products hold, and how much that may be: its limit and one part in `productsMore` of it, less what
    // others than products are charged. What is kept goes to its free while they hold more.
    ProductsHeld products;
    uint64_t productsMore = products::kOtherMore;
    uint64_t productsHold(bool more = true) const {
        const uint64_t most = more ? satAdd(lim(), lim() / productsMore) : lim(), others = used_ - std::min(used_, products.charged);
        return most - std::min(most, others);
    }
    bool productsWithin() const;  // whether what is kept may stay: past the limit itself only while the system has memory
    // Whether `bytes` more fit once everything kept has gone.
    bool productsFit(uint64_t bytes) const { return within(products.standing(), bytes, productsHold()); }
    // What products hold past that, beyond what the root is charged past its limit: who makes room for one has made it for both.
    uint64_t productsPast() const {
        const uint64_t standing = products.standing(), hold = satAdd(productsHold(), used_ - std::min(used_, lim()));
        return standing - std::min(standing, hold);
    }
    // A root's: what was charged to it of KeptMemory's ranges. Never more than its limit leaves beside what is charged now, so
    // that what a full budget lets go is kept for what takes its place: whatever a charge, a credit or a lowered limit
    // puts past that goes to its free, the longest kept first.
    uint64_t kept = 0;
    bool keptWithin() const { return !kept || within(used_, kept, lim()); }
    void boundKept();
    // Memory came back (credit): the root's credits and marks move (E3 and E1: gpu.h, "Room"), and decide() answers
    // the waiters once the hold ends; their calls run on the crediting thread once it releases the lock, before its
    // call returns. A credit past what is charged is a core bug: it aborts a build with assertions, and is counted
    // (budgetUnderruns) and clamped otherwise.
    void credit(uint64_t bytes);
    // A reservation released without a commit, under the lock: what the caller itself reserved (`bytes` of its chain's
    // charge, 0 for room in the frame pool alone) goes back. A marked change (its root's room tickets are called); no
    // credit moves (it answers no device wait: a reservation that made nothing gives the device nothing).
    void rollBack(uint64_t bytes);
    // A marked change under the root that is no credit (gpu.h, "Room"): a chunk lent, claimed or being made going idle
    // or back, a reservation released, a pool's free completed, a lowered limit, a growth that stops waiting, a
    // surface freed, device memory released and acknowledged. Every room ticket under the root is called (decide()).
    void marked();
    // A credit under the root: memory back to it, or a raised limit (E3; the device leaves pressure, needplan::
    // credited).
    void roomCameBack();
    void surfaceFreed();  // a surface back to Free: a marked change; the credits (memory back) do not move
    void deviceReleased();  // device memory released and acknowledged (noteReleases): a marked change
    uint64_t creditsLocked() const { return root()->credits_; }
    uint64_t marksLocked() const { return root()->marks_; }
    BudgetImpl* root() {
        BudgetImpl* b = this;
        while (b->parent_) b = b->parent_;
        return b;
    }
    const BudgetImpl* root() const {
        const BudgetImpl* b = this;
        while (b->parent_) b = b->parent_;
        return b;
    }
    bool of(const DeviceImpl* d) const { return dev_ == d; }
    // Whether `o` is this budget or under it.
    bool holds(const BudgetImpl* o) const {
        for (const BudgetImpl* b = o; b; b = b->parent_)
            if (b == this) return true;
        return false;
    }
    bool sharesChain(const BudgetImpl* o) const {
        for (const BudgetImpl* b = this; b; b = b->parent_)
            for (const BudgetImpl* c = o; c; c = c->parent_)
                if (b == c) return true;
        return false;
    }
    BudgetImpl* parent() const { return parent_; }
    uint64_t usedLocked() const { return used_; }
    // Unfinished frames that hold memory under this budget (the growth circle counts them by budget, never by walking
    // the frames): `holding_` of this budget's own, `subtreeHolding_` of it and every budget under it. Under the lock.
    void holdingChanged(int64_t delta);
    uint64_t subtreeHolding() const { return subtreeHolding_; }
    void holdingChangedLocked(int64_t delta) {
        holding_ += uint64_t(delta);
        for (BudgetImpl* b = this; b; b = b->parent_) b->subtreeHolding_ += uint64_t(delta);
    }
    // Readback holds alive on frames under this budget, and makers charged along a chain through it (`poolMakers`, a
    // root's: those placing or admitting in its frame pool): a stall's outside things, by scope. Under the lock.
    uint64_t subtreeHolds() const { return subtreeHolds_; }
    void holdsChangedLocked(int64_t delta) {
        for (BudgetImpl* b = this; b; b = b->parent_) b->subtreeHolds_ += uint64_t(delta);
    }
    uint64_t subtreeMakers() const { return subtreeMakers_; }
    uint64_t poolMakers() const { return poolMakers_; }
    void makersChangedLocked(int64_t delta, bool pool) {
        BudgetImpl* top = this;
        for (BudgetImpl* b = this; b; b = b->parent_) b->subtreeMakers_ += uint64_t(delta), top = b;
        if (pool) top->poolMakers_ += uint64_t(delta);
    }
    FramePool pool;  // a root's: the memory of the frames admitted under it
    // The frame budget's, written under the device's lock and read by bound() with none: how much memory of `systemKinds` new frames may bring the pool to while
    // the system leaves the process little (DeviceImpl::followSystemBudget). An estimate's bound, so it
    // refuses nothing for good and holds back no frame admitted already (DeviceImpl::admitOnce).
    static constexpr uint64_t kNotLowered = ~0ull;
    std::atomic<uint64_t> systemBound = kNotLowered;
    uint32_t systemKinds = 0;  // the kinds the system's budget counts, one bit a MemKind

private:
    DeviceImpl* dev_;
    std::string name_;
    // Written under the device's lock (setLimit), read by limit() with none: atomic.
    std::atomic<uint64_t> limit_;
    uint64_t lim() const { return limit_.load(std::memory_order_relaxed); }
    BudgetImpl* parent_;
    uint64_t used_ = 0;
    uint64_t holding_ = 0, subtreeHolding_ = 0, subtreeHolds_ = 0, subtreeMakers_ = 0, poolMakers_ = 0;
    std::vector<std::unique_ptr<BudgetImpl>> children_;
    // A root's marked changes (gpu.h, "Room"): every credit, and every other change a room ticket may wait on (a
    // reservation released, a chunk going idle, a free completed, device memory released, a lowered limit, a surface
    // freed, a growth that stops waiting). Its Bound, Budget, Surface and Growth tickets sample it.
    uint64_t marks_ = 0;
    uint64_t credits_ = 0;  // a root's: the returns of budget memory to it and raised limits (E3; no surface)
    // The charge given back up the chain, nothing marked (credit's and rollBack's).
    void uncharge(uint64_t bytes);

};

uint64_t QueueChunk::chargeAt(const BudgetImpl* b) const {
    uint64_t most = 0;
    for (const Holder& h : holders)
        if (h.charge > most && b->holds(h.budget)) most = h.charge;
    return most;
}

// ---------------------------------------------------------------------------------------------------------------------
// Memory held by frames
// ---------------------------------------------------------------------------------------------------------------------

// A frame's readback chunk taken out of reuse by holds (gpu.h, Recording::holdReadback). Under the device's lock.
struct ChunkHold {
    Allocation alloc;
    FrameImpl* frame = nullptr;  // the frame whose arena it is, until the frame finishes (null from then)
    BudgetImpl* budget = nullptr;  // from the frame's finish: the frame's budget, still charged `charged` for it
    uint64_t charged = 0;
    uint32_t holds = 0;
    std::vector<Allocation> guarded;  // from the frame's finish: what its slots there lived in (FrameImpl::guarded)
    // ReadbackHold::chunk(): unique in the process, never reused (a pointer would be, by a later chunk's hold).
    const uint64_t id = nextId.fetch_add(1, std::memory_order_relaxed);
    static inline std::atomic<uint64_t> nextId{1};
};

struct Arena {
    Allocation alloc;
    std::map<uint64_t, uint64_t> free;  // offset -> size
    std::shared_ptr<ChunkHold> hold;     // held (holds > 0): nothing is placed in it
    // The frame's reservation counted for it: its part at admission, what allocBlock counted for a later one; a hold
    // tops it up to the whole chunk (a larger chunk served at the pool's bound is lent beyond its charge). The
    // arenas' charges sum to physical_.
    uint64_t charge = 0;
    bool held() const { return hold && hold->holds > 0; }
};

// A frame-local slot as record places it (DeviceImpl::placeOf), or as Frame::stream places its region: its kind, and its
// bytes and alignment as the backend places it (a transient texture on apple_tile takes none).
struct Place {
    MemKind kind = MemKind::Scratch;
    uint64_t bytes = 0, align = kAlign;
    // A stream region of the frame's, under its key: placed only where the frame's region of the key does not hold the
    // bytes. Not a slot written as it is recorded, which is of the same kind and placed anew for each recording.
    bool region = false;
    uint32_t key = 0;
    // The block of slots that share memory. It may be larger than the border no texture lies across: they keep off it.
    bool many = false;
};

// Why FrameImpl::allocBlock placed nothing: the frame's reservation had no room (a growth answers it: a Frame ticket);
// its budget had none for a new chunk's record-time charge, or a growth waits on its chain (Credit: a Budget or Growth
// ticket); the frame pool's bound (Bound), the gate (Gate) or the device (Physical) refused the chunk (no growth answers
// them); or it can never be placed (Never: larger than its budget can ever hold).
enum class AllocFail : uint8_t { None, Reservation, Credit, Bound, Gate, Physical, Never, Standing, Loans };

// Placement's one definition, shared by FrameImpl::allocBlock and the dry run of a growth for a graph
// (FrameImpl::placeAt). A block takes the first free range, in a usable arena of its kind, that holds it at an
// offset aligned as the backend places it (what lies before that offset stays free), a texture across no multiple of
// `border` (DeviceLimits::textureBorder, clearOfBorder; no other kind has one); the range is taken from `arenas`.
bool takeFit(std::vector<Arena>& arenas, MemKind kind, uint64_t size, uint64_t align, uint64_t border, int& arena,
             uint64_t& offset) {
    if (!holdsTextures(kind)) border = 0;
    for (size_t a = 0; a < arenas.size(); ++a) {
        if (arenas[a].alloc.kind != kind || arenas[a].held()) continue;  // a held chunk takes nothing new
        std::map<uint64_t, uint64_t>& free = arenas[a].free;
        for (auto it = free.begin(); it != free.end(); ++it) {
            const uint64_t start = it->first, len = it->second;
            const uint64_t at0 = clearOfBorder((start + align - 1) / align * align, size, border);
            if (satAdd(at0, size) > start + len) continue;
            const uint64_t rest = start + len - (at0 + size), at = at0 + size;
            free.erase(it);
            if (at0 > start) free[start] = at0 - start;
            if (rest) free[at] = rest;
            arena = int(a), offset = at0;
            return true;
        }
    }
    return false;
}
// A block's range back among the free ones of its arena, joined to its neighbours.
void giveRange(Arena& a, uint64_t offset, uint64_t size) {
    auto it = a.free.emplace(offset, size).first;
    if (it != a.free.begin()) {
        auto prev = std::prev(it);
        if (prev->first + prev->second == it->first) {
            prev->second += it->second;
            a.free.erase(it);
            it = prev;
        }
    }
    auto nx = std::next(it);
    if (nx != a.free.end() && it->first + it->second == nx->first) {
        it->second += nx->second;
        a.free.erase(nx);
    }
}
// Else a new chunk: of the block's size class (framepool::placedSize) where the reservation still holds that much
// beyond the frame's arenas, else of the block's size.
uint64_t newChunk(uint64_t size, uint64_t physical, uint64_t reserved) {
    const uint64_t chunk = framepool::placedSize(size);
    return satAdd(physical, chunk) > reserved ? size : chunk;
}

// A piece of a frame's memory that a slot or a stream region takes. Held by the recordings that bind it and, while it
// is kept or the current region of its key, by the frame; it returns to the frame when no one holds it.
struct Block {
    MemKind kind = MemKind::Scratch;
    int arena = -1;  // -1: no memory (a transient texture on apple_tile, an empty slot)
    uint64_t offset = 0, bytes = 0, charged = 0;
    uint64_t memId = 0;
    // Where a kernel finds it: `start` in `buffer`. The arena's, at `offset`, but under DeviceOptions::guard a buffer of
    // its own and of its exact size, at 0 (FrameImpl::guarded), its place in the arena then only an account.
    uint64_t buffer = 0, address = 0, start = 0;
    std::byte* cpu = nullptr;
    int holders = 0;
    uint32_t key = 0;     // a stream region's key
    // The texture objects placed in it (BackendImpl::placeTexture), released with the block: a texture slot's one, or those
    // of the slots that share it (lives.h). `offset` from the block's.
    struct Image {
        uint64_t offset = 0;
        TextureDesc desc;
        uint64_t texture = 0;
    };
    std::vector<Image> images;
    // In the queue's memory, at `offset` of this chunk and in no arena; its texture is the chunk's, which counts its users.
    std::shared_ptr<QueueChunk> queue;
};

// What a refusal met and sampled (a waiter's token without its callback): a waiting frame's last refusal, judged for a
// wake before a stall is (DeviceImpl::judgeStall).
struct RoomSample {
    needplan::Token token;
    BudgetImpl* budget = nullptr;
    uint64_t bytes = 0, frameGen = 0;
    bool noMake = false;  // TA::noMake: judged on no new charge
    uint64_t serial = 0;  // TA::serial: the refusal this record is
};

// What the passes of one graph leave in a Structure slot (gpu.h, "Rays"), as an identity: made by the recording that
// writes the slot, and shared with what it leaves them in, a kept slot or a product, and with every graph that reads
// them there. So it tells these structures from any that later take their memory. For each top-level structure built in
// the slot, by its pass, it says what that one's instances name. The lists' threads write it under its own leaf; submit
// reads it, once the lists that wrote have ended.
struct StructureContents {
    struct Named {
        uint32_t slot = 0;  // of the graph that built the top-level structure
        std::weak_ptr<StructureContents> contents;
        std::string label;
        std::string rewritten;  // the last pass of that graph to write the slot, if it comes after the build; else empty
    };
    mutable LeafMutex m;
    std::map<uint32_t, std::vector<Named>> tops;
};

struct Kept {
    Block* block = nullptr;
    uint64_t bytes = 0;
    std::shared_ptr<StructureContents> structures;  // a Structure slot's
    Obligations obligations;  // concrete: what a carrying graph's dependency names
    SegRef lastWriter;        // the segment holding its last write (empty: none known)
    // The segments that read what its last write left (of the graph that wrote it and of later graphs that carried it
    // unwritten) and may still be submitted: an overwrite is submitted after each of them, or a dependency could not
    // order the read before it. One per recording, its last reading segment (submitting and stopping both act on a
    // prefix of a recording's segments), and only those pending: bounded by the readers in flight, however many
    // graphs read the slot.
    std::vector<SegRef> readers;
};

// ---------------------------------------------------------------------------------------------------------------------
// Resident ranges, products, surfaces
// ---------------------------------------------------------------------------------------------------------------------

KeptMemory::Place KeptMemory::remove(Place it) {
    auto& places = bySize_.at({int(it->alloc.kind), it->alloc.bytes});
    if (places.back() == it) places.pop_back();
    else places.erase(std::find(places.begin(), places.end(), it));  // an old one: near the front
    if (it->root) (it->product() ? it->root->products.kept : it->root->kept) -= it->product() ? it->alloc.bytes : it->charged;
    // An emptied `places` stays: there are few sizes.
    bytes_ -= it->alloc.bytes, by_[size_t(it->alloc.kind)] -= it->alloc.bytes, idle_ -= it->idle, ahead_ -= it->ahead;
    const Place next = std::next(it);
    free_.splice(free_.begin(), byAge_, it);
    return next;
}

void KeptMemory::push(const Entry& e) {
    const Allocation& a = e.alloc;
    auto& places = bySize_[{int(a.kind), a.bytes}];
    if (free_.empty()) free_.emplace_back();
    places.push_back(free_.begin());  // the last that can throw
    free_.front() = e;
    byAge_.splice(byAge_.end(), free_, free_.begin());
    if (e.root) (e.product() ? e.root->products.kept : e.root->kept) += e.product() ? a.bytes : e.charged;
    bytes_ += a.bytes, by_[size_t(a.kind)] += a.bytes, idle_ += e.idle, ahead_ += e.ahead;
}

bool KeptMemory::takeOldest(const BudgetImpl* root, bool products, Entry& out) {
    for (const bool ahead : {true, false})
        for (Place it = byAge_.begin(); (!ahead || ahead_) && it != byAge_.end(); ++it)
            if (it->root == root && it->product() == products && it->ahead == ahead) {
                out = *it;
                remove(it);
                return true;
            }
    return false;
}

class RangeImpl final : public ResidentRange {
public:
    RangeImpl(DeviceImpl* d, BudgetImpl* b, uint64_t bytes, std::string label, bool texture,
              ResidentUsage usage = ResidentUsage::Bytes)
        : dev_(d), budget_(b), bytes_(bytes), label_(std::move(label)), texture_(texture), usage_(usage) {}
    ~RangeImpl() override;
    RangeState state() const override;
    ResidentUsage usage() const override { return usage_; }
    const std::string& label() const override { return label_; }
    uint64_t bytes() const override { return bytes_; }
    std::string refusal() const override;
    Refusal refused() const override;
    std::byte* cpu() override { return alloc.cpu; }
    Location location() const override { return {alloc.buffer, 0}; }
    TableIndex index() const override;
    uint64_t handle() const override;
    uint64_t address() const override { return texture_ ? 0 : alloc.address; }
    bool publish() override;
    void retire() override;
    Serial uploadSerial() const override { return uploadSerial_.load(std::memory_order_acquire); }

    DeviceImpl* dev_;
    BudgetImpl* budget_;
    uint64_t bytes_;
    // The submission that carried its staged copy (0: none yet), written under the lock as one takes it (headUploads).
    std::atomic<Serial> uploadSerial_{0};
    std::string label_;
    bool texture_;
    ResidentUsage usage_;  // Index: its memory is MemKind::ResidentIndex
    // Read without the lock by a recording thread's pin (NX3: recording takes no lock a submit, an admission or a
    // completion holds); written under it.
    std::atomic<RangeState> state_{RangeState::Allocated};
    std::string refusal_;
    Refusal refused_;  // set before the range is returned, never after
    Allocation alloc;
    uint64_t charged = 0;
    TableIndex index_ = kNoTableIndex;
    TextureDesc desc_;  // a texture's
    std::atomic<bool> retired{false};
    // Under the lock: a staged copy's commit is recording it outside the lock (StagedImpl::commit). The one writer:
    // another commit and publish() are refused meanwhile, and the commit publishes nothing if the range was retired.
    bool committing = false;
    bool copyFailed = false;  // its staged copy did not complete cleanly (retire() does not hide it from readers)
};

class GroupImpl final : public ResidentGroup {
public:
    GroupImpl(DeviceImpl* d, std::vector<std::shared_ptr<RangeImpl>> of) : dev_(d), ranges(std::move(of)) {
        for (const auto& r : ranges) addresses.push_back(r->texture_ ? r->handle() : r->alloc.address), allocations->push_back(r->alloc.id);
    }
    uint32_t size() const override { return uint32_t(ranges.size()); }

    DeviceImpl* dev_;
    const std::vector<std::shared_ptr<RangeImpl>> ranges;
    std::vector<uint64_t> addresses;  // a texture's handle
    // The count of the device's retirements at which every range was last found Published, which ends only in a
    // retirement: at that count they still are. 0: never.
    std::atomic<uint64_t> published{0};
    const std::shared_ptr<std::vector<uint64_t>> allocations = std::make_shared<std::vector<uint64_t>>();
};

class StagedImpl final : public Staged {
public:
    StagedImpl(DeviceImpl* d, std::shared_ptr<RangeImpl> r) : dev_(d), range_(std::move(r)) {}
    ~StagedImpl() override;
    std::span<std::byte> bytes() override { return alloc.cpu ? std::span<std::byte>{alloc.cpu, range_->bytes_} : std::span<std::byte>{}; }
    bool commit() override;
    Refusal refused() const override { return refused_; }
    std::string refusal() const override { return refusal_; }

    DeviceImpl* dev_;
    std::shared_ptr<RangeImpl> range_;
    Allocation alloc;
    uint64_t charged = 0;
    Refusal refused_;      // set before the staged copy is returned, never after
    std::string refusal_;  // its text
};

// One generation of a product component's memory, which every recording binding it holds as long as it holds the
// product (SlotBind::mem): a resize retires the old generation through those recordings. It stays charged to its budget
// until it goes, let go and credited under the device's lock when the last of them lets it go (RecordingImpl::
// releaseHeld), or at once when none binds it.
struct OwnedAlloc {
    explicit OwnedAlloc(DeviceImpl* d) : dev(d) {}
    ~OwnedAlloc();
    DeviceImpl* dev;
    // Where it lies (gpu.h, "A product's memory"): a share of a shared chunk, a chunk of its own, or the driver's own memory.
    enum class How : uint8_t { None, Shared, Alone, Apart } how = How::None;
    // As a binding names it: its chunk's id and buffer, its own address, CPU view and texture. `offset` in the chunk.
    Allocation a;
    uint64_t offset = 0;
    Allocation chunk;    // whole; Shared: its id alone
    uint64_t bytes = 0;  // Shared: its share. Apart: what the root counts for it
    TextureDesc desc;    // a texture's
    BudgetImpl* budget = nullptr;
    uint64_t charged = 0;
};

class ProductImpl final : public Product {
public:
    ProductImpl(DeviceImpl* d, BudgetImpl* b, std::vector<ComponentDesc> c, std::string label)
        : dev_(d), budget_(b), comps_(std::move(c)), label_(std::move(label)) {}
    ~ProductImpl() override;
    ProductState state() const override;
    Refusal refused() const override;
    Refusal refused_;  // its creation's refusal, set before the product is returned
    std::string refusal() const override;
    const std::string& label() const override { return label_; }
    size_t components() const override { return comps_.size(); }
    const ComponentDesc& component(size_t i) const override { return comps_[i]; }
    Location location(size_t i) const override;
    Refusal resize(size_t component, uint64_t bytes, Lineage retryOf = {}) override;
    // Under the lock: component `i` is `bytes` in new memory, charged already; its old memory goes.
    void renew(size_t i, uint64_t bytes, std::shared_ptr<OwnedAlloc> fresh);

    DeviceImpl* dev_;
    BudgetImpl* budget_;
    std::vector<ComponentDesc> comps_;
    std::string label_;
    ProductState state_ = ProductState::Empty;
    bool resizing_ = false;  // a resize's memory is being made, outside the lock
    std::string refusal_;
    std::vector<std::shared_ptr<OwnedAlloc>> mem;  // per component
    std::vector<uint64_t> memIds;
    // Per component: the stages that wrote it (its latest producer's), and every stage a reader read it at.
    std::vector<Obligations> writes;
    std::vector<uint32_t> readerStages;
    // Per component: what productions that never completed wrote (generations failed or dropped, some of whose
    // segments may still be running), which every later producer's dependency names beside the latest producer's
    // writes. Cleared when the component's memory is new.
    std::vector<Obligations> abandoned;
    std::vector<std::shared_ptr<StructureContents>> structures;  // per Structure component: its latest producer's
    std::vector<uint8_t> poisoned;  // per component: its memory was filled as a producer first bound it (poison, fillLives)
    bool writesKnown = false;  // a producer has been recorded since the product's memory was made
    SegRef producer;           // Producing: the segment holding the product's last write
    uint64_t generation = 0;   // counts productions begun
};

class SurfaceImpl final : public Surface {
public:
    SurfaceImpl(DeviceImpl* d, std::vector<PlaneDesc> p, std::string label)
        : dev_(d), planes_(std::move(p)), label_(std::move(label)) {}
    ~SurfaceImpl() override;
    SurfaceState state() const override;
    size_t planes() const override { return planes_.size(); }
    const PlaneDesc& plane(size_t i) const override { return planes_[i]; }
    Serial finishedBy() const override;
    bool give() override;
    bool released() override;

    DeviceImpl* dev_;
    std::vector<PlaneDesc> planes_;
    std::string label_;
    SurfaceState state_ = SurfaceState::Free;
    std::vector<Allocation> allocs;
    std::vector<uint64_t> memIds;
    uint64_t charged = 0;
    uint64_t importKey = 0;      // its entry in DeviceImpl::imports_ (0: its memory is the device's)
    FrameImpl* frame = nullptr;  // the frame holding it (Held, Bound, Finished)
    SegRef finisher;             // Bound or Finished: the segment with its hand-off
    Serial finishSerial = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// Frames
// ---------------------------------------------------------------------------------------------------------------------

class FrameImpl final : public Frame, public std::enable_shared_from_this<FrameImpl> {
public:
    FrameImpl(DeviceImpl* d, BudgetImpl* b, uint64_t seq) : dev_(d), budget_(b), seq_(seq) {}
    ~FrameImpl() override;  // a frame no one holds is released (no recording of it can be live: each holds it)
    uint64_t reserved() const override;
    uint64_t held() const override;
    uint64_t used() const override;
    std::array<QueueShare, 2> queued() const override;
    StreamAnswer stream(uint32_t key, uint64_t bytes) override;
    Grow grow(uint32_t key, uint64_t bytes, std::function<void(bool, const std::string&)> done) override;
    uint64_t shortfall(const PassGraph& graph) const override;
    Grow grow(const PassGraph& graph, std::function<void(bool, const std::string&)> done) override;
    void release() override;

    StreamAnswer streamOnce(uint32_t key, uint64_t bytes, Growth* need);  // takes the lock

    // Under the lock.
    std::vector<std::shared_ptr<RecordingImpl>> liveOfFrame();
    // Every live recording of the frame whose Stream slot of `key` waits for a region is Refused at once.
    void refuseStreams(uint32_t key, const std::string& why, Deferred& d);
    // need: where a new chunk is needed, it is named there instead of made (made outside the lock; the caller retries).
    // fail: why nothing was placed, when it was not (a chunk named in `need` is neither); `answer`: its Refusal, built
    // in this hold (gpu.h, "Room"), or none when its call's exit builds it (what makeChunk met: DeviceImpl::Call).
    Block* allocBlock(MemKind kind, uint64_t bytes, std::string& why, uint64_t align = kAlign, Growth* need = nullptr,
                      AllocFail* fail = nullptr, Refusal* answer = nullptr, bool many = false);  // Place::many
    // The frame's own loan as its obstacle (gpu.h, Refusal::Action::LoansEnd), under the lock: a lent arena (a chunk
    // served at the pool's bound, larger than its charge) without which `without` holds. With no block in it, it is
    // given back idle (its pool's again, a marked change: the pressure step may retire it) and GaveBack; with one,
    // LoansEnd (a redo admitted without loans does not meet it). None: no loan is the obstacle.
    enum class OwnLoan : uint8_t { None, GaveBack, LoansEnd };
    template <class F>
    OwnLoan ownLoan(F&& without);
    // The frame's own chunks as it holds them for itself (its arenas, a loan whole, a chunk of the queue's that no other
    // frame holds): what E6 counts out for it. And what its root was charged for the last.
    uint64_t ownChunkBytes() const {
        uint64_t n = 0;
        for (const Arena& a : arenas) n += a.alloc.bytes;
        for (const Share& s : queue_)
            if (s.alone()) n += s.chunk->bytes;
        return n;
    }
    uint64_t ownQueueCharge() const {
        uint64_t n = 0;
        for (const Share& s : queue_)
            if (s.alone()) n += s.charge;
        return n;
    }
    // Its text, for a LoansEnd answer.
    static std::string loansEndText() {
        return "the frame's own loan (a chunk lent beyond its charge at the pool's bound) is the obstacle, and a block "
               "sits in it: end the frame and readmit it without loans (Reservation::noLoan)";
    }
    void hold(Block* b) { ++b->holders; }
    // `own`: a recording's own unwind of what it placed before it was refused (or before its retry), which is no change
    // of the frame's room (its generation stays).
    void unhold(Block* b, bool own = false);
    // Under the lock: the frame's room changed for a Frame ticket (gpu.h, "Room"): a grow granted or refused, a usable
    // block returned, the last hold on a held chunk dropped, the frame released.
    void roomChanged();
    void maybeFinish(Deferred& d);  // released and no recording live: everything returns to the budget
    // Under the lock: its reservation grows (the budget's holding tally counts it from its first byte), and whether a
    // growth waits (the device's list of waiting frames, in admission order).
    void reserve(uint64_t bytes);
    void setWaiting(bool on);
    // Under the lock: a growth of `size`, charged as it is (Frame::grow's rules); `places`, for a growth for a graph,
    // are the slots whose dry run a served wait reruns.
    Grow growLocked(uint32_t key, uint64_t size, std::vector<Place> places,
                    std::function<void(bool, const std::string&)>& done, Deferred& d);
    // Under the lock, changing nothing: allocBlock's placement of `places`, in order (a stream region as streamOnce has
    // it placed: none where the frame's region of its key holds it), against the frame as it is, at a reservation of
    // `reservedAt`: what its arenas' bytes and its used bytes would then reach (`top`), and the least reservation above
    // `reservedAt` at which a choice of newChunk's would change (`next`; UINT64_MAX: none).
    struct PlaceTrial {
        uint64_t top = 0, next = UINT64_MAX;
    };
    PlaceTrial placeAt(const std::vector<Place>& places, uint64_t reservedAt) const;
    // Under the lock: Frame::shortfall of `places`.
    uint64_t shortfallOf(const std::vector<Place>& places) const;

    DeviceImpl* dev_;
    BudgetImpl* budget_;
    uint64_t seq_;  // admission order: a frame's age; a ticket names the frame by it
    uint64_t gen_ = 0;  // its room's generation, which a Frame ticket samples (roomChanged)
    bool ticketed_ = false;  // in the device's table of frames a ticket names (DeviceImpl::frames_) until it goes
    uint64_t reserved_ = 0, used_ = 0;
    // Its share of the queue's memory, by QueueChunk's kinds: what one graph may place there, and what that is charged.
    struct Share {
        std::shared_ptr<QueueChunk> chunk;
        uint64_t bytes = 0, charge = 0;
        bool alone() const { return chunk && chunk->holders.size() == 1; }
        uint64_t beyond() const { return chunk ? chunk->bytes - charge : 0; }  // of the chunk, past what it is charged
    };
    Share queue_[QueueChunk::kKinds];
    uint64_t queueCharge() const { return queue_[0].charge + queue_[1].charge; }
    std::string besideShare() const {
        return queueCharge() ? " beside its share of the queue's memory of " + std::to_string(queueCharge()) + " bytes" : std::string();
    }
    // Whether the frame could ever hold `bytes` of its own beside its share.
    bool everFits(uint64_t bytes) const { return budget_->everFits(satAdd(bytes, queueCharge())); }
    // Whether a chunk of the queue's, larger than this frame's share is charged and held by no other frame, is what keeps
    // a request of `chunk` more pool bytes and `extra` more credit from fitting: the loan rule's, for a redo without loans
    // holds none (gpu.h, LoansEnd). Its arenas' loans are counted out with it.
    bool queueLoan(uint64_t chunk, uint64_t extra) const;
    // The frame holds memory of either kind: counted once among its budget's holders (BudgetImpl::holdingChanged).
    bool counted_ = false;
    void countHolding();
    uint64_t physical_ = 0;  // the bytes of its arenas: never more than reserved_ (the pool's bound rests on it)
    // Admitted without loans (Reservation::noLoan): for its whole life no chunk is lent to it, at its admission or
    // for a placement's chunk (DeviceImpl::takeChunk), so it holds no loan and never meets LoansEnd.
    bool noLoan_ = false;
    FramePool::Asked asked_{};  // its admission's request, by kind: what its chunks are looked up and given back under
    std::vector<Arena> arenas;
    std::vector<std::unique_ptr<Block>> blocks;
    // DeviceOptions::guard: every placed block's own buffer and its arena. They live until the frame finishes, not until
    // their block goes: its place is taken again while the work before still uses it.
    std::vector<std::pair<int, Allocation>> guarded;
    std::unordered_map<uint32_t, Block*> streams;  // the current region per key
    std::map<uint32_t, Kept> kept;                 // what the latest recording left kept
    std::vector<std::shared_ptr<SurfaceImpl>> surfaces;
    int liveRecordings = 0;
    // Its recordings not yet done, by id (liveOfFrame walks these, never the device's every live recording).
    std::map<uint64_t, std::weak_ptr<RecordingImpl>> recs_;
    bool released_ = false, finished_ = false;
    bool inFlight = false;  // admitted and not finished (DeviceImpl::framesInFlight_)
    uint64_t waitBytes = 0;  // a registered growth's (wait().growthRegistered)
    uint32_t waitKey = 0;
    bool waitForGraph = false;      // the waiting growth is for a graph: served at its dry run's figure then
    std::vector<Place> waitPlaces;  // that graph's slots
    std::function<void(bool, const std::string&)> waitDone;
    // What a placement request needs of the device (D8: the stall's Device and Pool obstacles are judged from it, not
    // from the refusal's ticket alone): the fresh chunk it would make (`bytes`, 0 for none: a frame-local deficit, a
    // readback's top-up, record-time memory) of `kind`, and the request a device refusal of it records. The three
    // together are its lineage key. `reqChunk_`: the current request's, set by every placement refusal path;
    // `deficitNeed_`: the growth a frame-local deficit of it needs. A refusal the frame waits on records both.
    struct WaitChunk {
        MemKind kind = MemKind::Scratch;
        uint64_t bytes = 0;
        FrameRequest request;
        bool operator==(const WaitChunk&) const = default;
    } reqChunk_;
    uint64_t deficitNeed_ = 0;
    // Form S (gpu.h, "Stalls"): the frame's wait record. Written only by the six frame wait transitions (WaitBook's:
    // beginCall, refused, told, woke, growth, ended), which also keep the registered growths and the count of waiting
    // frames; the stall reads it only through DeviceImpl::stallFact. A frame waits by the one definition while a growth
    // of its own is registered (until served, refused or released), or from a refusal of one of its own requests on a
    // room obstacle (the device, its chain's credit, the pool's bound, a growth, a frame-local deficit; not the gate, a
    // maker in flight) until a runnable wake for room, its next call into the layer, or its end. Neither a call at a
    // stall's edge nor the AHolderEnds answer ends it (`told`: one of them came).
    struct Wait {
        enum class Kind : uint8_t { None, Placement, Deficit } kind = Kind::None;  // the refusal it waits on
        bool growthRegistered = false;  // a growth of its own registered (WaitBook::growths)
        bool told = false;
        bool ended = false;  // released: it waits no more, a registered growth's refusal still to come
        RoomSample rec;      // what the refusal met and sampled: its ticket, the cohort included
        uint64_t need = 0;   // the credit its chain refused, or the growth its frame-local deficit needs
        WaitChunk chunk;     // the request's fresh chunk at the refusal
        bool waits() const { return !ended && (kind != Kind::None || growthRegistered); }
    };
    // The record is private to WaitRecord, whose one friend is WaitBook (the six transitions); every other site, the
    // frame's own members included, reads it through the const accessor wait(), so a write anywhere else does not
    // compile, a whole replacement (a copy or a move into it) included. Every record carries the serial issued when its
    // refusal was made (DeviceImpl::placementAnswer; its ticket carries the same), and a ticket's wake or an answer's
    // withdrawal acts only on the record whose serial it holds: nothing is matched by generation and bytes alone (the
    // frame's own call, and its end, end whatever it waits on).
    class WaitRecord {
    public:
        WaitRecord() = default;
        WaitRecord(const WaitRecord&) = delete;
        WaitRecord(WaitRecord&&) = delete;
        WaitRecord& operator=(const WaitRecord&) = delete;
        WaitRecord& operator=(WaitRecord&&) = delete;
        const Wait& get() const { return w_; }

    private:
        friend class WaitBook;
        Wait w_;
    } wait_;
    const Wait& wait() const { return wait_.get(); }
    // Its lineage at the gate (gpu.h, "Room"; the model's kGateReads): `reqKey_`, this call's request (record: its
    // graph's placements; stream: key and bytes); for the lineage `linKey_` (that request and the fresh part it was
    // making), whether it made a gated entry the device refused (or met a record-time device refusal), and the marks
    // the gate's decision read then: E2 (the device's non-speculative return generation), E3 (its root's credits: a
    // credit anywhere on its chain). Set at the entry; a call whose makes the device served ends it as it leaves
    // (exitCall). The frame is the lineage's record (one request in flight at a time); a different request replaces it.
    FrameRequest reqKey_;
    WaitChunk linKey_;
    bool linEntered_ = false;
    uint64_t linE2_ = 0, linE3_ = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// Recordings
// ---------------------------------------------------------------------------------------------------------------------

struct SlotBind {
    Block* block = nullptr;  // frame-local
    std::shared_ptr<ProductImpl> product;
    std::shared_ptr<OwnedAlloc> mem;  // the product component's memory bound (a resize retires it to here)
    uint32_t component = 0;
    std::shared_ptr<SurfaceImpl> surface;
    uint32_t plane = 0;
    uint64_t memId = 0, buffer = 0, address = 0, offset = 0;
    uint64_t at = 0;  // its place in `block`, which it may share (lives.h)
    std::byte* cpu = nullptr;
    uint64_t texture = 0;  // a texture slot's object
    bool fresh = false;    // a product's component whose memory nothing has written: this graph is its first producer
    SegRef carriedFrom;  // a carried slot: its last writer when it was bound
    std::vector<SegRef> carriedReaders;  // a carried slot this graph writes: the pending readers it waits for
    SegRef producedBy;   // a product read here: its producer when bound (empty: Complete then)
    uint64_t productGeneration = 0;
    // A Structure slot: what it held when it was bound, and what this graph leaves in it (null: it writes none).
    std::shared_ptr<StructureContents> held, built;
};

struct SegState {
    std::vector<uint64_t> incidents;  // its recording's, delivered with it (they fail it, and none of its pack-mates)
    Outcome outcome = Outcome::Completed;
    bool inHook = false;
    std::vector<SegRef> reads;                        // the last writers of the products and carried slots it reads
    std::vector<std::shared_ptr<RangeImpl>> uploads;  // ranges its recording pinned while they were Uploading
    // Accepted as already Invalidated: known at submit to depend on something failed or never written, it runs nothing
    // on the device (gpu.h, Outcome).
    bool empty = false;
};

class ListImpl;
#if PALLADION_GPU_PIPELINE_GUARD
void releasePipelineUses(std::vector<const Pipeline*>& uses);
#endif

class PassImpl final : public PassEncoder {
public:
    uint64_t address(uint32_t use) const override;
    uint64_t handle(uint32_t use) const override;
    Location location(uint32_t use) const override;
    std::span<std::byte> stream(uint32_t use) const override;
    void dispatch(Pipeline*, const void*, uint32_t pushBytes, uint32_t, uint32_t, uint32_t) override;
    void dispatchIndirect(Pipeline*, const void*, uint32_t pushBytes, uint32_t use, uint64_t) override;
    void draw(Pipeline*, const void*, uint32_t pushBytes, uint32_t, uint32_t) override;
    void drawIndirect(Pipeline*, const void*, uint32_t pushBytes, uint32_t use, uint64_t) override;
    void cull(CullFaces) override;
    void drawIndexed(Pipeline*, const void*, uint32_t pushBytes, const IndexSource&, uint32_t, uint32_t) override;
    void tile(Pipeline*, const void*, uint32_t pushBytes) override;
    void bump(const BumpPool&) override;
    void buildBottom(std::span<const BottomBuild>) override;
    void buildTop(const TopBuild&) override;
    void references(std::span<const StructurePlace>, uint32_t use, uint64_t offset) override;
    void compactedSizes(std::span<const StructurePlace>, uint32_t use, uint64_t offset) override;
    void compact(const StructurePlace& from, const StructurePlace& into) override;
    void* native() override;
    void end() override;

    // A Build pass's calls (gpu.h, "Rays"): whether one may record, and each thing it names, resolved; the answer is
    // what is wrong (empty: nothing).
    bool building(const char* call);
    // `what`, and its index `at` where it is one of many: words only a refusal spells, for a scene names thousands.
    std::string structureAt(const StructurePlace&, bool write, const char* what, StructureView& out, int64_t at = -1) const;
    std::string bytesAt(uint32_t use, uint64_t offset, uint64_t align, uint64_t bytes, const std::string& what,
                        bool scratch, BuildBytes& out) const;
    std::string sourceAt(const BuildSource&, uint64_t align, uint64_t bytes, const std::string& what, BuildBytes& out) const;
    void refuseBuild(const char* call, const std::string& why);
    // What the backend noted while it recorded the call (memory the driver refused) refuses the recording.
    void settleBuild(const char* call) const;

    bool check(Pipeline*, uint32_t pushBytes, std::optional<uint32_t> indirectUse, const char* call, const uint32_t* groups = nullptr);
    // Refuses a push that holds null where the pipeline's entries read a pointer (ShaderEntry::pointers). Of a call that
    // check() passed and that records something. A pipeline whose block's size is not known (kPushBytesUnknown) may be
    // pushed too few bytes to hold a pointer: that is refused too, and only the bytes pushed are read.
    bool pointers(const Pipeline&, const void* push, uint32_t pushBytes, const char* call);
    bool isUse(uint32_t use, const char* call) const;  // refuses one past the pass's
    // The bump helper's check at a dispatch; `groups` null for an indirect one.
    bool bumpLoad(Pipeline&, const uint32_t* groups, const char* call);
    SlotView view(uint32_t use) const;

    ListImpl* list = nullptr;
    uint32_t pass = 0;
    bool open = false;
    std::vector<BumpPool> pools;  // declared by bump() since the pass opened
    TileShape target;  // a pass with a tile size: its colour attachments, in the order it was given them
};

class ListImpl final : public List {
public:
    PassEncoder* compute(uint32_t pass) override;
    PassEncoder* render(uint32_t pass, std::span<const Attachment>, RenderArea) override;
    PassEncoder* native(uint32_t pass, NativeSafety) override;
    bool copy(uint32_t pass, uint64_t srcOffset, uint64_t dstOffset, uint64_t size, uint32_t level,
              uint32_t bytesPerRow) override;
    bool fill(uint32_t pass, uint64_t offset, uint64_t size, uint32_t value) override;
    bool handOff(uint32_t pass) override;
    bool timestamp(uint32_t pass) override;
    PassEncoder* build(uint32_t pass) override;
    bool end() override;

    // Opens `pass` if it is the list's next and of `kind` and `check` passes; else refuses (a counted error, the
    // recording Refused). Then the backend records it: `fill` completes what it is given. No lock (NX3).
    bool open(uint32_t pass, PassKind kind, const char* call, const std::function<std::string()>& check = {},
              const std::function<void(PassOpen&)>& fill = {});

    RecordingImpl* rec = nullptr;
    uint32_t index = 0;
    uint32_t next = 0;  // the next pass to open, relative to the list's first
    uint32_t sizesAsked = 0;  // compacted sizes (kCompactedSizesPerList)
    bool ended = false;
    // On the list's thread: a pass was opened and the list has not finished (RecordingImpl::listsRecording).
    bool recording = false;
    // The list is no longer recorded (ended, refused, or of a recording that stopped): its native recording is ended
    // or discarded first, then what its recording holds may go. On the list's thread, with no lock held.
    void finish();
    // Its native recording closed and discarded (a list that will not run): nothing of it references what its
    // recording holds once that goes.
    void discardNative();
    std::vector<Command> commands;
    PassImpl enc;
    std::shared_ptr<NativeList> nat;  // the backend's recording of it (null on the trace device), until submitted
    // detail::continueRenderPass: the attachments and area of its first pass when it resumes, and of its last when it
    // suspends (written on the list's thread before its end(); read at submit, after the segment's lists ended).
    std::vector<Attachment> resumedAtts, suspendedAtts;
    RenderArea resumedArea, suspendedArea;
#if PALLADION_GPU_PIPELINE_GUARD
    // The pipelines this list drew or dispatched with, each counted once (the pipeline guard; gpu.h, Pipeline). Written
    // on the list's thread; given back by its recording's release (releaseHeld), after the list has finished.
    const Pipeline* guardLast = nullptr;
    std::vector<const Pipeline*> guardUses;
    void noteUse(const Pipeline* p);
#endif
};

class SegmentEventImpl final : public SegmentEvent {
public:
    uint32_t segment() const override { return seg; }
    const Completion& completion() const override { return c; }
    void reject(std::string_view why) override {
        if (!rejected) rejected = true, reason.assign(why);
    }
    uint32_t seg = 0;
    Completion c;
    bool rejected = false;
    std::string reason;
};

class RecordingImpl final : public Recording, public std::enable_shared_from_this<RecordingImpl> {
public:
    ~RecordingImpl() override;
    RecordingState state() const override;
    uint64_t id() const override { return id_; }
    bool settled(uint32_t segment) const override;
    std::string refusal() const override;
    RefusalKind refusalKind() const override;
    Refusal refused() const override;
    uint64_t refusalShortfall() const override;
    uint32_t lists() const override { return uint32_t(lists_.size()); }
    uint32_t segments() const override { return uint32_t(segs.size()); }
    uint32_t sharedSlots() const override { return shared_; }
    uint32_t shared_ = 0;  // Layout::sharing
    List* list(uint32_t i) override { return i < lists_.size() ? lists_[i].get() : nullptr; }
    Pin pin(const std::shared_ptr<ResidentRange>&) override;
    std::span<const uint64_t> pin(const std::shared_ptr<ResidentGroup>&) override;
    static std::string unpinnable(const RangeImpl*, RangeState);
    void onSegment(std::function<void(SegmentEvent&)> fn) override;
    void onDone(std::function<void(const Completion&)> fn) override;
    std::span<const std::byte> readback(uint32_t slot) const override;
    std::span<const std::byte> readbackLocked(uint32_t slot) const;  // under the device's lock
    ReadbackAnswer holdReadback(uint32_t slot) override;
    std::optional<uint64_t> timestamp(uint32_t pass) const override;
    void drop() override;
    // The caller's last handle released (recordOnce's CallerHandle): dropped at once if not over. Its lists go with the
    // handle, as with the recording's own end (~RecordingImpl).
    void callerReleased();

    // A recording thread reads these without the device's lock (NX3: recording takes no lock that a submit, an
    // admission or a completion holds): the state is atomic, and what a pass reads of the recording (its graph,
    // derivation, seeds and slot bindings) does not change once it is bound. The rest is under the device's lock.
    bool live() const { return state_.load(std::memory_order_acquire) == RecordingState::Recording; }
    // A Stream slot not yet bound to a region: its binding is written before the flag clears (release), and a pass
    // reads the flag first (acquire).
    bool pendingAt(uint32_t s) const { return pending_[s].load(std::memory_order_acquire); }
    void setPending(uint32_t s, bool v) { pending_[s].store(v, std::memory_order_release); }
    // A refusal on a recording thread: the one place it takes the device's lock (the caller broke a rule, or memory
    // was refused), held for bookkeeping only, never across a backend call or a hook.
    // kind: what refusalKind() answers, when this is the recording's first refusal (None: Other).
    void refuseOnRecorder(std::string why, bool counted, LayerRule rule = LayerRule::Pass,
                          RefusalKind kind = RefusalKind::None);
    // An incident counted against it (Incident, scope Recording), delivered with its next segment or its onDone.
    void countIncident(Incident e);
    void countError(LayerRule rule, const std::string& what);
    void refuse(std::string why, Deferred& d, LayerRule rule);  // an interface rule broken: Refused at once, and an error
    void refuseMemory(std::string why, Deferred& d);  // memory refused: Refused at once
    // `done` false: its onDone is left to the caller (a delivery, which calls maybeDone at its final settlement).
    void stop(RecordingState st, std::string why, Deferred& d, bool done = true);
    void maybeDone(Deferred& d);
    // The lifetime rule (gpu.h, Recording). One count, of the recording's lists whose native recording is live: a list
    // counts from its first opened pass until its native recording has ended or been discarded (its end, a refusal at
    // its end, or the recording's last handle), touched only then, so nothing is counted per object or per bind. What
    // a verdict, a stop, a destructor or a product's resize would release meanwhile stays on the recording's retire
    // list: everything the recording holds (its slots' frame memory, its products and their memory, a resized
    // component's old memory among it, its surfaces and pins), released together here, the list's one drain, once the
    // recording is over, every segment it submitted has settled, and the count is zero.
    // Under the device's lock. Lock-free against the lists (NX3), as a pair of sequentially consistent handshakes: a
    // list counts itself in listsRecording and then reads the state; the releaser changes the state, sets
    // releasePending, and then reads the count. Either the list sees the recording stopped and touches nothing, or the
    // releaser sees the list and leaves the release to the list's finish, which reads releasePending after its count
    // falls to zero.
    void releaseHeld(Deferred& d);
    std::atomic<uint32_t> listsRecording{0};
    std::atomic<bool> releasePending{false};
    int32_t lastSubmitted() const;
    std::string slotName(uint32_t s) const {
        return s < labels.slots.size() && !labels.slots[s].empty() ? "'" + labels.slots[s] + "'" : std::to_string(s);
    }
    std::string passName(uint32_t p) const {
        return p < labels.passes.size() && !labels.passes[p].empty() ? "'" + labels.passes[p] + "'" : std::to_string(p);
    }

    DeviceImpl* dev = nullptr;
    uint64_t id_ = 0;
    // Pin::owner on its pins of Index ranges: unique in the process, where id_ is unique only on its device (a buffer
    // handle can repeat on another device, so a buffer and a device's id together do not say whose pin it is).
    const uint64_t owner_ = [] {
        static std::atomic<uint64_t> next{0};
        return next.fetch_add(1, std::memory_order_relaxed) + 1;
    }();
    std::shared_ptr<FrameImpl> frame;
    bool counted = false;  // counted among the frame's live recordings
    std::shared_ptr<const PassGraph> graph;
    GraphLabels labels;
    std::shared_ptr<const Derivation> derived;
    std::atomic<RecordingState> state_{RecordingState::Recording};
    std::string refusal_;
    RefusalKind refusalKind_ = RefusalKind::None;  // set where record refuses for memory: Placement or Physical
    // The device's state and its frame's room in the hold that committed it (recordOnce), for a pass's memory refusal
    // after its open, which the driver answers outside the lock: the refusal is judged against them (its finality and
    // its ticket's samples), by the Composer alone (Composer::passOpen).
    class OpenBase {
    public:
        OpenBase() = default;
        OpenBase(uint64_t g, uint64_t c, uint64_t k, uint64_t n, const FrameSample& s)
            : returnGen(g), credits(c), cohort(k), frees(n), frame(s) {}

    private:
        friend class Composer;
        uint64_t returnGen = 0, credits = 0;  // DeviceImpl::AtCommit's
        uint64_t cohort = 0;
        uint64_t frees = 0;  // DeviceImpl::freesSettled_
        FrameSample frame;
    } openBase_;
    // Its placements' request (DeviceImpl::requestKey, set where record sets its frame's): the lineage a device refusal
    // of this recording's memory records, at record time or at a pass's open, whatever its frame recorded since.
    FrameRequest reqKey_;
    // A memory refusal's answer (Wait with the obstacle the placement met, or Never), under the lock; a refused
    // recording with none answers Never (refused()).
    Refusal refused_;
    uint64_t refusalShortfall_ = 0;
    std::vector<SlotBind> slots;
    // The queue's memory (gpu.h): per slot whether it is there (null: none is), whether its segments go to the queue as
    // one, and the pass at which each segment that begins to use it does, with the textures that die there. Set at record.
    std::shared_ptr<const std::vector<uint8_t>> inQueue;
    bool whole = false;
    struct QueueHead {
        uint32_t pass = 0;
        std::vector<uint64_t> textures;
    };
    std::vector<QueueHead> queueHeads;
    // Whether pass `p` begins an encoder in a segment that uses the queue's memory, at its first use of it or later: on
    // Metal each such encoder orders itself, a consumer barrier reaching no other.
    bool encoderInQueue(uint32_t p) const {
        if (queueHeads.empty() || !derived->passes[p].beginsEncoder || p < queueHeads.front().pass) return false;
        if (whole) return true;
        const auto seg = [&](uint32_t x) { return derived->segmentOfList[derived->listOfPass[x]]; };
        return std::ranges::any_of(queueHeads, [&](const QueueHead& h) { return seg(h.pass) == seg(p); });
    }
    std::unique_ptr<std::atomic<bool>[]> pending_;       // per slot (pendingAt)
    std::unique_ptr<std::atomic<uint32_t>[]> listsEnded_;  // per segment: lists ended, counted as a list's thread ends it
    // detail::continueRenderPass: per list, whether its first pass resumes the previous list's last (empty: none).
    // Set before any list opens a pass; read on the lists' threads and at submit.
    std::vector<uint8_t> resumes;
    bool resumesAt(uint32_t list) const { return list < resumes.size() && resumes[list]; }
    std::vector<Seed> seeds;
    std::vector<std::unique_ptr<ListImpl>> lists_;
    std::vector<SegState> segs;
    std::shared_ptr<SegLedger> ledger = std::make_shared<SegLedger>();  // each segment's serial and verdict
    SegRef ref(uint32_t seg) const { return {ledger, int32_t(seg)}; }
    // Pins: added by pin() on any thread, read by submit and released at done, under pinM_ (never held across anything
    // else).
    mutable LeafMutex pinM_;
    std::vector<std::shared_ptr<RangeImpl>> pins;
    std::vector<std::shared_ptr<RangeImpl>> uploadingPins;
    std::vector<std::shared_ptr<GroupImpl>> groups;  // each once
    // The pinned Index ranges by their buffer (Pin::location), for an indexed draw's source: held by `pins`. On a device
    // with rays, every pinned byte range too, for a build's sources.
    std::unordered_map<uint64_t, RangeImpl*> indexPins, buildPins;
    bool hasStructures = false;  // its graph has a Structure slot
    // Why pass `p`, which asks rays of a top-level structure, may not run: what that one names is not what the graph
    // binds, or the pass does not Read it (gpu.h, "Rays"). Empty where it may. Once every list up to the pass's ended.
    using HeldAt = std::vector<std::pair<const StructureContents*, uint32_t>>;  // what the slots hold, and where: ascending
    HeldAt heldAt() const;
    std::string unnamedStructure(uint32_t p, const HeldAt& held) const;
    std::function<void(SegmentEvent&)> segmentHook;
    std::function<void(const Completion&)> doneHook;
    Completion doneCompletion;
    bool doneFired = false;
    bool poisoned = false;  // a segment went bad: the later ones are Invalidated
    std::vector<uint64_t> pendingIncidents;  // counted against it, not yet delivered (its next segment, or onDone)
    uint32_t submittedCount = 0, settledCount = 0;
    mutable std::vector<uint64_t> timestamps;  // per pass, once its segment Completed (0: none; kTimestampNotYet: ask again)
    std::vector<Serial> timestampSerial;  // per pass, the submission that wrote it
    Serial lastSerial = 0;
    // The bump helper's pools (PassEncoder::bump), by slot and header offset: what was declared, and the load (threads
    // x largest request) every dispatch declaring it has added. Kernels sharing a pool may differ in BumpDemand (the
    // pool's is LowerBound when any is: gpu.h), which no check here needs.
    struct BumpState {
        uint32_t capacity = 0;
        BumpForm form = BumpForm::Unguarded;
        uint64_t load = 0;  // unguarded: threads x largest request, saturating
    };
    // bumpPools, byteWrites and openHeaders are shared by the recording's lists, which run on their own threads with
    // no device lock (NX3): under bumpM_, held only for their own operations.
    mutable LeafMutex bumpM_;
    std::map<std::pair<uint32_t, uint64_t>, BumpState> bumpPools;
    // The byte ranges fills and copies have written, by slot, for the slots that can hold an unguarded pool's header
    // (SlotFacts::bumpHeader: a ReadWrite use at kStageCompute alone, which an unguarded pool's use must be), and the
    // unguarded headers no recorded one covered yet, judged at submit. Other slots' fills and copies cost nothing.
    struct ByteWrite {
        uint32_t pass;
        uint64_t begin, end;
    };
    std::map<uint32_t, std::vector<ByteWrite>> byteWrites;
    struct OpenHeader {
        uint32_t pass, slot;
        uint64_t offset;
    };
    std::vector<OpenHeader> openHeaders;
    // Whether a fill or copy recorded in a pass before `pass` wrote the 16 bytes at `offset` of `slot`.
    bool headerWritten(uint32_t pass, uint32_t slot, uint64_t offset) const {
        auto it = byteWrites.find(slot);
        if (it == byteWrites.end()) return false;
        for (const ByteWrite& w : it->second)
            if (w.pass < pass && w.begin <= offset && offset + sizeof(BumpCounterWords) <= w.end) return true;
        return false;
    }
    std::string headerUnwritten(const OpenHeader& h) const {
        return "bump: pass " + passName(h.pass) + ": the unguarded pool in slot " + slotName(h.slot) + " at offset " +
               std::to_string(h.offset) + ": no earlier fill or copy of the graph writes its header's 16 bytes";
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// The device
// ---------------------------------------------------------------------------------------------------------------------

struct SubmissionState {
    std::shared_ptr<SubmissionRec> rec;
    bool finished = false, failed = false;
    // Its final settlement is made (pump): nothing more is counted against it, while its recordings' onDone run before
    // it is delivered (it stays in subs_ until then, so a completion waiter registered meanwhile is kept).
    bool settled = false;
    uint64_t gpuStartNs = 0, gpuEndNs = 0;
    uint64_t finishedAtNs = 0;  // when its end reached the core (steady clock): Instruments
    uint64_t endedAtNs = 0;     // when the device ended it, where the backend knows (Core::backendFinished)
    std::vector<uint64_t> incidents;  // counted against it (its own, and unscoped ones counted while it was outstanding)
    struct Seg {
        std::shared_ptr<RecordingImpl> rec;
        uint32_t seg = 0;
    };
    std::vector<Seg> segs;
    std::vector<std::shared_ptr<RangeImpl>> uploads;
    std::vector<std::function<void(const Completion&)>> waiters;
    // The native lists of its empty segments, which the backend never gets: they go with the submission's state, at its
    // delivery, as a submitted list goes with its flight.
    std::vector<std::shared_ptr<NativeList>> unrun;
};

Incident layerIncident(LayerRule rule, const std::string& what);  // an interface rule's incident, its scope unset

thread_local uint64_t tlRecording = 0;  // the recording whose list this thread is recording
thread_local Serial tlSubmitting = 0;  // the submission this thread is handing to the backend (outside the lock)

// The frame wait transitions (gpu.h, "Stalls"): the only code with write access to a frame's wait record
// (FrameImpl::WaitRecord befriends this type alone), to the registered growths and to the count of waiting frames,
// which it owns; every other site reads them through const views. Each transition that can change whether the frame
// waits returns whether it did, so its device names a frame that starts waiting and marks the change (DeviceImpl's
// transitions of the same names, the only callers). Under the device's lock.
//  - beginCall: the frame's call into the layer ends the refusal it waits on (a registered growth waits on).
//  - refused: a refusal it waits on, its record (ticket, need, the request's chunk); `deficit`: a frame-local one.
//    `yield`: the second form's (none yet: always false).
//  - told: a stall's report reached it (AHolderEnds, or a call at the stall's edge): it waits on until its call.
//  - woke: the runnable wake of the wait it is in ends it (DeviceImpl::woke matches the ticket).
//  - growth: its growth registered (`on`), or served, refused or released (its own membership only).
//  - ended: its end (release, or its last handle dropped): it waits no more.
class WaitBook {
public:
    // One per device, never replaced whole: a copy or a move would write the growths and the count past the transitions.
    WaitBook() = default;
    WaitBook(const WaitBook&) = delete;
    WaitBook(WaitBook&&) = delete;
    WaitBook& operator=(const WaitBook&) = delete;
    WaitBook& operator=(WaitBook&&) = delete;
    bool beginCall(FrameImpl& f);
    bool refused(FrameImpl& f, const RoomSample& rec, uint64_t need, bool deficit, bool yield,
                 const FrameImpl::WaitChunk& chunk);
    void told(FrameImpl& f);
    bool woke(FrameImpl& f);
    bool growth(FrameImpl& f, bool on);
    bool ended(FrameImpl& f);
    uint64_t count() const { return count_; }  // frames waiting by the one definition
    const std::map<uint64_t, FrameImpl*>& growths() const { return growths_; }  // by admission order, oldest first

private:
    bool counted(const FrameImpl& f, bool was);
    // The frames whose growth waits, by admission order (oldest first). The one list of frames the device keeps: no
    // walk on the frame's path or in an admission depends on how many frames a caller still references (the threading
    // model, "How much work a hold does"); with none waiting, a finish and an admission visit none.
    std::map<uint64_t, FrameImpl*> growths_;
    uint64_t count_ = 0;
};

inline bool WaitBook::counted(const FrameImpl& f, bool was) {
    const bool now = f.wait().waits();
    if (now == was) return false;
    if (now) ++count_;
    else --count_;
    return true;
}

inline bool WaitBook::beginCall(FrameImpl& f) {
    FrameImpl::Wait& w = f.wait_.w_;
    const bool was = w.waits();
    w.kind = FrameImpl::Wait::Kind::None, w.told = false;
    return counted(f, was);
}

inline bool WaitBook::refused(FrameImpl& f, const RoomSample& rec, uint64_t need, bool deficit, bool yield,
                              const FrameImpl::WaitChunk& chunk) {
    (void)yield;  // the second form's: none yet
    FrameImpl::Wait& w = f.wait_.w_;
    const bool was = w.waits();
    w.rec = rec, w.need = need, w.chunk = chunk, w.told = false;
    w.kind = deficit ? FrameImpl::Wait::Kind::Deficit : FrameImpl::Wait::Kind::Placement;
    return counted(f, was);
}

inline void WaitBook::told(FrameImpl& f) { f.wait_.w_.told = true; }

inline bool WaitBook::woke(FrameImpl& f) {
    FrameImpl::Wait& w = f.wait_.w_;
    const bool was = w.waits();
    w.kind = FrameImpl::Wait::Kind::None, w.told = false;
    return counted(f, was);
}

inline bool WaitBook::growth(FrameImpl& f, bool on) {
    FrameImpl::Wait& w = f.wait_.w_;
    const bool was = w.waits();
    if (on) growths_.emplace(f.seq_, &f);  // first, the one step that can throw: nothing else has changed yet
    else growths_.erase(f.seq_);
    // Its end ends only its own membership: a refusal recorded beside it waits on (its ticket woke with the frame's
    // room, roomChanged; a told one counts until the frame's call, D1).
    w.growthRegistered = on;
    return counted(f, was);
}

inline bool WaitBook::ended(FrameImpl& f) {
    FrameImpl::Wait& w = f.wait_.w_;
    const bool was = w.waits();
    w.ended = true, w.kind = FrameImpl::Wait::Kind::None, w.told = false;
    return counted(f, was);
}

class DeviceImpl final : public Device, public Core {
public:
    DeviceImpl(std::unique_ptr<BackendImpl> b, const DeviceOptions& o, DeviceFacts f, DeviceClass c);
    ~DeviceImpl() override;

    DeviceClass deviceClass() const override { return class_; }
    const DeviceFacts& facts() const override { return facts_; }
    const DeviceOptions& options() const override { return opts_; }
    Budget& residentBudget() override { return *resident_; }
    Budget& derivedBudget() override { return *derived_; }
    Budget& frameBudget() override { return *frame_; }
    Budget& surfaceBudget() override { return *surface_; }
    Admission admit(Budget&, const Reservation&) override;
    uint64_t frameCharge(const Reservation& r) const override {
        uint64_t parts[4];
        return charges::frame(r, parts);
    }
    uint64_t growCharge(uint64_t bytes) const override { return charges::growth(bytes); }
    uint64_t stagingCharge(uint64_t bytes) const override { return charges::staging(bytes); }
    std::array<uint64_t, 2> queueCharge(const Reservation& r) const override {
        const auto of = [&](uint64_t share) { return queueOn_ && share ? framepool::chunkSize(share) : 0; };
        return {of(r.queueScratch), of(r.queueTextures)};
    }
    Reservation need(const PassGraph&) override;
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>&, const PassGraph&, const Bindings&,
                                      const GraphLabels&) override;
    Serial submit(std::span<const SegmentRef>) override;
    void onComplete(Serial, std::function<void(const Completion&)> fn) override;
    Serial mark() override;
    Completion wait(Serial) override;
    Serial finished() const override;
    using Device::allocate;
    std::shared_ptr<ResidentRange> allocate(Budget&, uint64_t bytes, std::string label, Lineage retryOf,
                                            ResidentUsage usage) override;
    std::shared_ptr<ResidentRange> allocateTexture(Budget&, const TextureDesc&, std::string label,
                                                   Lineage retryOf = {}) override;
    std::shared_ptr<ResidentGroup> group(std::span<const std::shared_ptr<ResidentRange>>, std::string* why) override;
    std::unique_ptr<Staged> stage(const std::shared_ptr<ResidentRange>&, Lineage retryOf = {}) override;
    Serial flushUploads() override;
    std::shared_ptr<Product> product(Budget&, std::vector<ComponentDesc>, std::string label,
                                     Lineage retryOf = {}) override;
    StructureSizes structureSizes(const StructureDesc&) const override;
    struct Placing;
    bool reserveProduct(ProductImpl& p, BudgetImpl* b, Budget& budget, uint64_t& total, Placing& placing);
    static uint64_t charged(const ComponentDesc& c) {
        return alignUp(c.kind == SlotKind::Texture ? textureBytes(c.texture) : c.bytes);
    }
    std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&) override;
    std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&) override;
    std::shared_ptr<Pipeline> tilePipeline(const TilePipelineDesc&) override;
    uint64_t errorCount() const override { return errors_.load(); }
    PipelineCounts pipelineCounts() const override {
        const auto s = backend_->cacheStats();
        return {s.missBuilds, s.hitBuilds, s.offeredMisses};
    }
    uint64_t budgetUnderruns_ = 0;  // credits past what a budget had charged (BudgetImpl::credit), under the lock
    size_t recordingsAlive_ = 0;    // recordings made and not yet destroyed (a closing device's check), under the lock
    uint64_t tableAddress() const override { return backend_->tableAddress(); }
    uint64_t samplerHandle(const SamplerDesc& s) const override { return backend_->samplerHandle(s); }
    ValidationState validationState() const override { return backend_->validationState(); }

    void backendFinished(Serial, std::span<const Incident> errors, uint64_t gpuStartNs, uint64_t gpuEndNs,
                         uint64_t hostEndNs) override;
    using Core::raise;
    void raise(Incident e) override;
    void raiseUnscoped(Incident e) override;
    IncidentRead errors(uint64_t sinceId) const override;
    detail::SurfaceAnswer makeSurface(std::vector<PlaneDesc>, std::string label, Lineage retryOf = {}) override;
    detail::SurfaceAnswer importSurface(SurfaceImport) override;
    std::span<std::byte> slotBytes(Recording&, uint32_t slot) override;

    // Under the lock.
    SubmissionState& newSubmission(std::shared_ptr<SubmissionRec> rec);
    void serveGrowths(Deferred& d);
    // Whether a slot binds to the frame's stream region of its key: a Stream slot, but one written as it is recorded.
    static bool regional(const SlotDecl& sd) {
        return sd.own == Ownership::FrameLocal && sd.kind == SlotKind::Bytes && sd.memory == Memory::Stream && !sd.recorded;
    }
    // Whether record places a frame-local slot in new memory of the frame's: not one bound to a stream region, nor a
    // carried one (the frame keeps it).
    static bool placed(const SlotDecl& sd) { return sd.own == Ownership::FrameLocal && !regional(sd) && !sd.carried; }
    // Why no texture of `bytes` is placed or made here: it is larger than the border no texture lies across
    // (DeviceLimits::textureBorder), so it would lie across one wherever it went. Empty: none.
    std::string borderRefusal(uint64_t bytes) const {
        const uint64_t border = facts_.limits.textureBorder;
        if (!border || bytes <= border) return {};
        return "a texture of " + std::to_string(bytes) + " bytes is larger than " + std::to_string(border) +
               ", a border no texture may lie across on this device (DeviceLimits::textureBorder)";
    }
    // Why this device makes no texture of `d`, whatever memory it has: msaaRefusal, borderRefusal. Empty: it does. Of a
    // frame's texture its bytes are asked here, and what the backend places, which can be more, where it is placed
    // (FrameImpl::allocBlock).
    std::string textureRefusal(const TextureDesc& d) const {
        std::string why = msaaRefusal(facts_, d);
        return why.empty() ? borderRefusal(textureBytes(d)) : why;
    }
    // The same of a texture in memory of its own (a resident one, a product's, a surface's), at the backend's size too.
    std::string ownTextureRefusal(const TextureDesc& d) const {
        std::string why = textureRefusal(d);
        return why.empty() && facts_.limits.textureBorder ? borderRefusal(backend_->footprint(d).bytes) : why;
    }
    // The first frame-local texture of the graph that this device does not make (textureRefusal), and why; `why` left empty
    // when it makes them all. A product's component or a surface's plane was checked where it was made, as it is (a slot
    // may bind a plane for part of its usage).
    uint32_t deniedSlot(const PassGraph& g, std::string& why) const {
        for (uint32_t s = 0; s < g.slots.size(); ++s)
            if (g.slots[s].own == Ownership::FrameLocal && g.slots[s].kind == SlotKind::Texture)
                if (why = textureRefusal(g.slots[s].texture); !why.empty()) return s;
        return 0;
    }
    // Such a slot as record places it; and what a graph has placed on its frame (Frame::shortfall's dry run): its stream
    // slots' regions, which Frame::stream places before the record, then such slots in record's order.
    Place placeOf(const SlotDecl& sd);
    // Where the graph's slots lie in memory they share, and the dependencies that asks for (lives.h): one answer for what a
    // frame reserves, what a growth asks and what record places. Kept by the graph's shape and its slots' sizes. From any
    // thread, with the device's lock or without.
    std::shared_ptr<const Layout> layoutFor(const PassGraph& g);
    static Place placeOf(LifeKind k, const Layout::Block& b) {
        return {k == LifeKind::Textures ? MemKind::Textures : MemKind::Scratch, b.bytes, b.align, false, 0, true};
    }
    // The frame's own block that slot `s` lies in with others, by which it is told from other such blocks, or -1: it has
    // one of its own. Slots of the queue's class have one too, where the frame's share does not hold them.
    static int sharedBlock(const Layout& at, const PassGraph& g, size_t s) {
        return at.of[s] == LifeClass::Apart ? -1 : int((size_t(at.of[s]) - 1) * kLifeKinds + size_t(lifeKindOf(g.slots[s])));
    }
    bool shareOn_ = false;  // DeviceOptions::shareMemory, as this device takes it
    LeafMutex layoutsM_;
    std::unordered_map<Hash128, std::shared_ptr<const Layout>, Hash128Hasher> layouts_;
    std::deque<Hash128> layoutsAge_;  // the oldest first
    // A record's request for the lineage key: its graph's placements in order (kind, bytes, alignment, a texture's
    // description). Pointers, labels and recording ids are not in it.
    FrameRequest requestKey(const PassGraph& g);
    std::vector<Place> placesOf(const PassGraph& g, const FrameImpl& f);
    // `shared`: per slot whether it lies in the queue's memory; empty: none does.
    std::vector<Place> placesOf(const PassGraph& g, const Layout& at, const std::vector<uint8_t>& shared);

    // ---- The queue's memory (gpu.h) --------------------------------------------------------------------------------
    bool queueOn_ = false;  // DeviceOptions::queueMemory, as this device takes it
    uint32_t queueTurns_ = 1;  // DeviceOptions::queueChunks
    // Per slot of a graph, whether it can be placed there; empty: none can.
    std::vector<uint8_t> queueSlots(const PassGraph& g);
    // Of them, those that frame `f` places there: a kind's all or none. Empty: none. Where each lies is `at`'s (layoutFor),
    // which need asks for too: so the share it names is what record places.
    std::vector<uint8_t> queuePlaces(const PassGraph& g, const Layout& at, const FrameImpl& f);
    // The chunk's image of this place and description, bound by one more recording; 0 when the device refuses it.
    uint64_t queueImage(QueueChunk& c, uint64_t offset, const TextureDesc& d);
    void queueImageDone(QueueChunk& c, uint64_t offset, uint64_t texture);
    // Frame `f` lets its share `i` go: the last holder's chunk goes idle, its images kept with it.
    void dropShare(FrameImpl& f, int i, bool undone = false);
    // A placed recording's heads (RecordingImpl::queueHeads).
    static void queueHeadsOf(RecordingImpl& r);

    // ---- Waiting (gpu.h, Budget::whenRoom, "Room": the fourth form) ---------------------------------------------
    // One function, decide(), answers every waiter: run under the lock as a hold that changed something a waiter could
    // wait on ends (DeviceMutex::changed), it walks only the registered waiters (and the frames whose growth waits),
    // calling those whose ticket wakes, once each. needplan decides: who may make (gateAvailable, enter, leave), what
    // the device's pressure becomes (toNormal, acknowledged, credited, recover), when a device refusal is final
    // (deviceNever), what a ticket samples (its token constructors) and when it is called (wakes, with Now filled from
    // the device's state: nowFor). The exhaustive model (tests/room_model.cpp) runs the same functions.
    // A registered ticket: its token, the budget it was refused under (its root's marks and credits; its chain, for
    // whether the request can ever fit), the request's bytes, and a frame (a Frame ticket's; a placement's Device
    // ticket's, whose own memory its E6 counts out: G2).
    struct Waiter {
        needplan::Token token;
        BudgetImpl* budget = nullptr;
        uint64_t bytes = 0;
        uint64_t frame = 0;
        uint64_t frameGen = 0;  // a placement's: its frame's local generation at the refusal, plus one (0: none)
        bool noMake = false;    // TA::noMake: judged on no new charge
        uint64_t serial = 0;    // TA::serial: the frame's wait record its wake ends (0: none)
        std::function<void()> fn;
    };
    std::vector<Waiter> waiters_;
    uint64_t gateWaiters_ = 0;  // of waiters_, the Gate tickets: needplan::leave's "a Gate token waiting"
    // The device's pressure (needplan::Pressure), under the lock.
    needplan::Pressure pressureState_;
    // This device's identity, unique in the process: a ticket names its device by it (gpu.h, RoomTicket).
    const uint64_t id_ = nextDeviceId();
    static uint64_t nextDeviceId() {
        static std::atomic<uint64_t> ids{0};
        return ids.fetch_add(1, std::memory_order_relaxed) + 1;
    }
    // The frames a ticket names, by admission number: entered by the refusal that names the frame, left as the frame
    // goes (~FrameImpl, by its ticketed_ flag), so Budget::whenRoom finds a frame's ticket's frame, or that it is gone.
    std::unordered_map<uint64_t, FrameImpl*> frames_;
    // Form S (gpu.h, "Room"): the readback holds alive (a stall's other holders). Frames waiting by the one definition
    // (the stall judgement's fast path: fewer than two, no stall) are book_.count().
    uint64_t readbackHolds_ = 0;
    uint64_t refusalSerial_ = 0;  // the last serial a recorded refusal was issued (placementAnswer)
    // The frame wait transitions (gpu.h, "Stalls"): WaitBook's, the one writer of a frame's wait record, of the
    // registered growths and of the count of waiting frames (book_), with the device's part: a frame that starts
    // waiting is named, and a change of waiting is marked (a pass judges the stall). Under the lock.
    //  - beginCall: the frame's call into the layer ends the refusal it waits on (a registered growth waits on). Private:
    //    a call reaches it only by constructing a FrameCall.
    //  - refused: a placement's refusal `r` (a Wait) it waits on; `deficit`: a frame-local one. `yield`: the second
    //    form's (none yet: always false).
    //  - told: a stall's report reached it (AHolderEnds, or a call at the stall's edge): it waits on until its call.
    //  - woke: a runnable wake of waiter `w`'s ticket ends the refusal the frame waits on only when it is that refusal:
    //    its serial is the record's (WaitRecord). A growth registered beside it waits on (its grant or refusal ends
    //    it). A stale ticket's wake (a refusal the frame has moved past) says nothing about it.
    //  - growth: its growth registered (`on`), or served, refused or released (its own membership only).
    //  - ended: its end (release): it waits no more.
    //  - withdraw: an answer that is not given (a throw after its refusal was recorded, or a refusal its call
    //    consumes as no wait) takes back the record whose serial it issued, if the frame still waits on it; a later
    //    record stays.
private:
    friend class FrameCall;
    void beginCall(FrameImpl& f);

public:
    // `chunk`: the request's fresh chunk (a kept make's, taken at the make); null, the frame's current request's. `r`
    // carries the serial placementAnswer issued it (TA::issue), which the record keeps.
    void refused(FrameImpl& f, const Refusal& r, bool deficit, bool yield, const FrameImpl::WaitChunk* chunk = nullptr);
    void told(FrameImpl& f);
    void withdraw(FrameImpl& f, uint64_t serial);
    void woke(const Waiter& w);
    void growth(FrameImpl& f, bool on);
    void ended(FrameImpl& f);
    void waitFlipped(FrameImpl& f, bool flipped);  // the device's part of a transition that changed whether f waits
    WaitBook book_;
    // Growth order (needplan::behindGrowths) over the growths registered now (WaitBook::growths, by admission order): whether a
    // request is held behind one, `self` the registered growth it is (null: any other request, on budget `on`).
    // `counted`: a walk of the frame's path (Instruments::walkVisits, as forWaiting).
    bool heldBehindGrowths(const BudgetImpl* on, const FrameImpl* self, bool counted) const;
    // A frame's Device record the pressure step is due for (decide presses for it; the stall counts the idle memory it
    // would retire as outside the device's scope): not woken, or told (the stall counts a told frame waiting whether or
    // not its ticket woke: D1). Not a growth's or a frame-local deficit's.
    // What the stall reads of a frame (gpu.h, "Stalls"), derived from its wait record alone: whether it waits, and on
    // what (a registered growth, a frame-local deficit, a placement's refusal), whether it holds memory, whether it was
    // told, its refusal's ticket (obstacle, cohort) and whether that ticket's wake has come, the credit or growth it
    // needs, its request's chunk and whether that chunk's lineage is held at the gate. Every stall decision
    // (stalledGroups, judgeStall's report, pressDue, detail::frameWaitView) reads a frame only through it.
    struct StallFact {
        enum class Kind : uint8_t { None, Growth, Deficit, Placement } kind = Kind::None;
        bool waits = false, holds = false, told = false, woken = false, lineageHeld = false;
        needplan::Obstacle obstacle = needplan::Obstacle::None;
        uint64_t cohort = needplan::kNoCohort, need = 0;
        FrameImpl::WaitChunk chunk;
    };
    StallFact stallFact(const FrameImpl& f) const;
    bool pressDue(const FrameImpl& f) const {
        const StallFact s = stallFact(f);
        return s.kind == StallFact::Kind::Placement && s.obstacle == needplan::Obstacle::Device && (s.told || !s.woken);
    }
    // A linked group of stalled frames, and its needplan::Scope (needplan::stalled, needplan::growthCircle read it).
    struct StallGroup {
        std::vector<FrameImpl*> frames;
        needplan::Scope scope;
    };
    // The frames judged stalled now, by linked group (gpu.h, "Stalls"): needplan::stallGroups, the obstacle table,
    // scopes, closure and links the model runs, over the facts of this hold (the waiting frames, every registered
    // growth, each budget's and the device's counters), then needplan::stalled.
    std::vector<StallGroup> stalledGroups() const;
    // Whether `self` (waiting, counted) is among the frames of a stall that tells its waiters: a refusal's own answer
    // (AHolderEnds). A growth circle's one end is the youngest growth's refusal (judgeStall): a refusal in one waits.
    bool stalledWith(FrameImpl& self) const;
    // The one stall judgement, level-triggered, at the end of every pass (decide): a stall all on growths refuses the
    // youngest registered growth (Frame::grow's done(false): end this frame); any other calls its waiters once.
    void judgeStall(Deferred& d);
    FrameImpl* ticketedFrame(uint64_t seq) const {
        auto it = frames_.find(seq);
        return it == frames_.end() ? nullptr : it->second;
    }
    void nameFrame(FrameImpl& f);  // a ticket names it (under the lock)
    // A limit lowered on `b` (under the lock): the frames a ticket names under it have their room changed, so a Frame
    // ticket the cut made impossible is called (its retry answers never).
    void limitLowered(BudgetImpl* b);
    // A maker's samples at its reservation (its commit): what a Device ticket samples, and what "E2 or E3 since the
    // commit" compares against.
    struct AtCommit {
        uint64_t returnGen = 0, credits = 0;
    };
    AtCommit atCommit(const BudgetImpl* b) const { return {pressureState_.returnGen, b->creditsLocked()}; }
    bool returnedSince(const AtCommit& at, const BudgetImpl* b) const {
        return pressureState_.returnGen != at.returnGen || b->creditsLocked() != at.credits;
    }
    // E6 (gpu.h, "Room"): nothing held, idle, being made or on its way to its free on the device, but `ownEntries`
    // frees of the caller's own rollback (R2) and, for a placement, what `ownFrame` holds for itself (G2).
    // Nor do other programs hold any, as the system was last read.
    bool nothingBack(size_t ownEntries, const FrameImpl* ownFrame) const;
    uint64_t othersHold() const;  // Outstanding::systemOthers
    // Now, for a waiter's token (needplan::wakes). `fits` judges the request's new charge against the limits now: none
    // for a refusal no fresh make caused (`noMake`: a placed texture in an arena the frame holds, a pass's memory),
    // since a lowered limit revokes nothing held; for every other request its whole `bytes`, so a ticket a cut made
    // impossible is called at once and its retry, deciding against the state then, answers Never.
    needplan::Now nowFor(const needplan::Token& t, BudgetImpl* budget, uint64_t bytes, uint64_t frame,
                         bool noMake) const;
    // needplan's predicate; and for a placement's ticket, a usable change of its frame's own room since the refusal (a
    // slot come back, the last readback hold dropped; not the recording's own unwind), or its frame gone.
    bool wakes(const Waiter& w) const { return wakesOf(w.token, w.budget, w.bytes, w.frame, w.frameGen, w.noMake); }
    bool wakesOf(const needplan::Token& t, BudgetImpl* budget, uint64_t bytes, uint64_t frame, uint64_t frameGen,
                 bool noMake) const {
        if (needplan::wakes(t, nowFor(t, budget, bytes, frame, noMake))) return true;
        if (!frameGen) return false;
        const FrameImpl* f = ticketedFrame(frame);
        return !f || frameGenOf(*f) + 1 != frameGen;
    }
    static uint64_t frameGenOf(const FrameImpl& f);
    // A placement's refusal (FrameImpl::allocBlock, the call's exit, a pass refused after its open): its ticket names
    // the frame and carries its room as the deciding hold found it (`s`, a FrameCall's sample; never read here).
    // `local` false: a refusal for the device's own memory outside the frame's arenas (a pass's attachment view at its
    // open), which the frame's local room cannot answer: its ticket carries no frame generation (gpu.h, RoomTicket).
    // `chunk`: the fresh chunk the refused request would make, when it is not the frame's current request's (a kept
    // make's, answered at the call's exit: another call of the frame may have asked since).
    Refusal placementAnswer(Refusal r, const FrameSample& s, bool local = true,
                            const FrameImpl::WaitChunk* chunk = nullptr);
    // Budget::whenRoom, under the lock: false (keeping nothing) for another device's ticket or a Frame ticket whose
    // frame is gone; else judged now (a late registration sees what it missed) and called at once, or kept.
    bool registerTicket(const RoomTicket& t, std::function<void()> fn);
    // The answers (gpu.h, Refusal), under the refusing hold. A room ticket samples its root's marks now; a Device
    // ticket the maker's samples at its commit and its cohort; a Gate ticket the return generation now; a Frame ticket
    // the frame's generation now.
    // An admission's or a creation's call, on its thread (gpu.h, Lineage): the lineage its retry presented, its root and
    // its shape. A presented value that matches is handed back by a refusal made before the call attempted anything
    // (held back at the gate: the standing refusal; a room or gate wait); an attempt a lowered limit undid hands back
    // none (its entry is cleared as it leaves: the retry is an arrival); a refusal after a gated entry hands back a new
    // one (deviceWait), carrying the marks the gate's decision read then (kGateReads: E2, the device's
    // non-speculative return generation; E3, the root's credits).
    struct LineageScope {
        LineageCall prev;
        LineageScope(const Lineage& l, const LineageShape& shape) : prev(tlLineage) {
            tlLineage = {true, l, nullptr, shape};
        }
        void at(const BudgetImpl* b) { tlLineage.root = b ? b->root() : nullptr; }
        ~LineageScope() { tlLineage = prev; }
        LineageScope(const LineageScope&) = delete;
        LineageScope& operator=(const LineageScope&) = delete;
    };
    bool presentedMatches() const {
        return tlLineage.active && tlLineage.root &&
               TA::matches(tlLineage.presented, id_, tlLineage.root, tlLineage.shape);
    }
    // While the device is Gated, a presented lineage with nothing the gate reads moved since its entry is held back.
    bool presentedHeld() const {
        return presentedMatches() && lineageHeld(true, TA::returnGen(tlLineage.presented),
                                                 TA::credits(tlLineage.presented), tlLineage.root);
    }
    Refusal handBack(Refusal r) const {
        if (r.waits() && !r.lineage() && presentedMatches()) TA::setLineage(r, tlLineage.presented);
        return r;
    }
    // The standing refusal for an admission's or a creation's retry held back at the gate (no entry); `what` names it.
    Refusal standingForValue(BudgetImpl* b, uint64_t bytes, std::string& why, const std::string& what) {
        Refusal r = handBack(standingRefusal(b, bytes, nullptr));
        why = r.never() ? deviceFinal(what + " was")
                        : what + ": the device refused its last attempt under memory pressure and nothing it waits on "
                                 "has moved since";
        return r;
    }
    Refusal roomWait(needplan::Obstacle o, BudgetImpl* b, uint64_t bytes, uint64_t marks) const {
        return handBack(TA::wait(TA::ticket(needplan::roomToken(o, marks), id_, b, 0, bytes)));
    }
    Refusal roomWait(needplan::Obstacle o, BudgetImpl* b, uint64_t bytes) const {
        return roomWait(o, b, bytes, b->marksLocked());
    }
    Refusal gateWait(BudgetImpl* b, uint64_t bytes) const {
        return handBack(TA::wait(TA::ticket(needplan::gateToken(pressureState_), id_, b, 0, bytes)));
    }
    Refusal deviceWait(const needplan::Entry& e, const AtCommit& at, BudgetImpl* b, uint64_t bytes, FrameImpl* f) {
        if (f) nameFrame(*f);
        Refusal r = TA::wait(TA::ticket(needplan::deviceToken(e, at.returnGen, at.credits), id_, b, f ? f->seq_ : 0, bytes));
        // An admission's or a creation's gated entry, refused: a new lineage, with the marks it read at its entry.
        if (!f && e.gated && tlLineage.active && tlLineage.root)
            TA::setLineage(r, TA::lineage(id_, tlLineage.root, tlLineage.shape, at.returnGen, at.credits));
        return handBack(r);
    }
    Refusal frameWait(FrameImpl& f);
    // A device refusal's answer for a maker, in its exit hold after its rollback and needplan::leave: a Device ticket on
    // its commit's samples, never Never (gpu.h, "Room": Never is the standing refusal's, on a retry that made no entry;
    // a gated entry's refusal hands back a new lineage, deviceWait).
    Refusal deviceAnswer(const needplan::Entry& e, const AtCommit& at, BudgetImpl* b, uint64_t bytes, size_t ownEntries,
                         FrameImpl* f) {
        // Never has one judgement, the standing refusal's on the retry (gpu.h, "Room"): a device refusal itself waits.
        (void)ownEntries;
        return deviceWait(e, at, b, bytes, f);
    }
    // A device refusal no fresh make caused (record's placed texture; a pass's attachment view, Composer::passOpen,
    // from the same parts): every device refusal in Normal gates the device, here with a recovery of no maker of its
    // own; its Device ticket has no cohort unless the refusal was exposed. `request`: the refused recording's own
    // placement key (RecordingImpl::reqKey_), not its frame's latest.
    Refusal deviceRefusalWithoutMaker(BudgetImpl* b, uint64_t bytes, FrameImpl* f, const FrameRequest& request) {
        const auto key = withoutMakerKey(f, request);
        if (const Refusal s = standingWithoutMaker(f, key)) return s;
        const bool exposed = recordWithoutMaker(f, key);
        Refusal r = deviceWait(needplan::Entry{false, exposed ? pressureState_.cohort : needplan::kNoCohort},
                               atCommit(b), b, bytes, f);
        TA::markNoMake(r);  // placed in an arena the frame holds: no new charge
        return r;
    }
    // Its parts. Its lineage's key, recorded as the frame's request (record-time memory: no fresh chunk).
    FrameImpl::WaitChunk withoutMakerKey(FrameImpl* f, const FrameRequest& request) {
        const FrameImpl::WaitChunk key{MemKind::Textures, 0, request};
        if (f) f->reqChunk_ = key;
        return key;
    }
    // The standing refusal's finality: with nothing the gate reads moved since its lineage's refusal and nothing but
    // what it holds for itself able to come back, Never, or LoansEnd while its frame holds a loan (as standingRefusal);
    // else none (its loan given back, if one held no block).
    Refusal standingWithoutMaker(FrameImpl* f, const FrameImpl::WaitChunk& key) {
        if (f && frameHeld(*f, key) &&
            needplan::deviceNever(needplan::Entry{true, needplan::kNoCohort}, false, !nothingBack(0, f))) {
            const int l = loanBeforeNever(f);
            if (l == 2) return TA::ownEvent(Refusal::Action::LoansEnd);
            if (l == 0) return TA::never();
        }
        return {};
    }
    // The refusal recorded: the device gates, and the frame's lineage holds. Exposed (a maker in flight or
    // speculative bytes pending hold room it may need): one cleanup opportunity, its ticket in the recovery that
    // completes when they drain (true: its ticket takes the cohort). Isolated: no recovery; its retry with nothing
    // moved gets the standing refusal (Never when nothing else can come back).
    bool recordWithoutMaker(FrameImpl* f, const FrameImpl::WaitChunk& key) {
        const bool exposed = needplan::exposedRefusal(pressureState_);
        needplan::refusedWithoutMaker(pressureState_, exposed);
        m_.changed();
        notePressure();
        if (f) {
            frameEntered(*f, key);  // the device refused it: the record holds, whatever this call's exit finds
            if (tlCall && tlCall->lineageFrame == f) tlCall->lineageFrame = nullptr;
        }
        return exposed;
    }
    // A fresh-making call's reservation and exit (gpu.h, "Room"), under the lock: whether it may reserve now (else a
    // Gate ticket), its entry, and its exit in the one hold that also rolls back, retires its speculative bytes (`spec`),
    // builds its answer and detaches the callbacks.
    bool gateAvailable() const { return needplan::gateAvailable(pressureState_); }
    MakerEntry enterMaker(BudgetImpl* on, bool pool) {
        MakerEntry m;
        static_cast<needplan::Entry&>(m) = needplan::enter(pressureState_);
        m.on = on, m.pool = pool;
        if (on) on->makersChangedLocked(1, pool);
        return m;
    }
    void leaveMaker(const MakerEntry& e, needplan::Exit x, uint64_t spec) {
        if (e.on) e.on->makersChangedLocked(-1, e.pool);
        needplan::leave(pressureState_, e, x, spec, gateWaiters_ != 0);
        m_.changed();
    }
    // Speculative bytes retired outside a maker's exit: an idle chunk that still carries the mark, sent to its free.
    void retiredIdle(const Allocation& a) {
        if (a.speculative) needplan::retiredSpeculative(pressureState_, a.bytes);
    }
    // A credit under any root (E3: the device leaves pressure, owed while a gated call holds the gate).
    void credited() {
        needplan::credited(pressureState_);
        m_.changed();
    }
    // The never-texts (gpu.h, Refusal): the device's final refusal, and a request larger than a budget can ever hold.
    static std::string deviceFinal(const std::string& what) {
        return what + " refused by the device, and nothing the device holds can come back";
    }
    static std::string tooLarge(const std::string& what, const BudgetImpl* b, uint64_t bytes);
    void decide();
    static void decideHook(void* d) { static_cast<DeviceImpl*>(d)->decide(); }
    void settleBad(RecordingImpl& r, uint32_t fromSeg);
    void settleGood(RecordingImpl& r, uint32_t seg);
    void headUploads(SubmissionRec& rec, SubmissionState& s, Serial serial);
    // ---- Memory the device takes and gives back (the plan's NX3 Budget: "A steady frame frees nothing and creates
    // nothing"). Every device allocation is made by the caller (outside the lock where it can wait); a refusal is not
    // retried here: it marks pressure, the reclaim step frees idle memory, and the caller waits for room. Every free goes
    // through `retire`, which frees nothing: to the retire list, which only the reclaim step frees (a plain resident
    // range and a product's component but a texture to the kept memory instead). Under the lock.
    struct Retired {
        Allocation alloc;                    // its memory (id 0: none)
        uint64_t placed = 0;                 // a placed texture object (a kept image)
        TableIndex entry = kNoTableIndex;    // a resident texture's table entry
        // The backend still held it when last asked (BackendImpl::free): not asked again before this serial is
        // delivered. 0: free it at the next step.
        Serial after = 0;
        BudgetImpl* pool = nullptr;  // a frame pool's chunk: its root, whose pool counts the chunk until it is freed
        bool staging = false;        // an idle staging buffer: counted in stagingHeld_ until it is freed
        // A product's memory: its root, which counts it (ProductsHeld) until it is freed. Or the image of a product's texture that
        // had a share of a chunk: `place` is that share's, free again with it (ProductChunks::Pending).
        BudgetImpl* products = nullptr;
        uint64_t place = 0;
        bool kept = false;     // a kept range (KeptMemory) sent to its free (Reclaimed::keptBytes)
        bool aged = false;     // for its age alone: nothing waits for its free
        bool pressed = false;  // a pool's chunk sent to its free for an unserved need (Reclaimed::pressure)
        // Set by freeNow: its memory's release completed in this step on the calling thread (Reclaimed::freed). A
        // free asked again that the backend had released on another thread (a parked removal, released as its
        // serial landed) answers 0 with no release here: acknowledged, and counted in no figure of the step's.
        bool releasedNow = false;
        // What a product's memory counts at its root. A texture of the driver's own memory: at the driver's size.
        uint64_t counts = 0;
        uint64_t holds() const { return counts ? counts : alloc.bytes; }
    };
    bool alloc(MemKind k, uint64_t bytes, Allocation& out) {
        if (!backend_->allocate(k, bytes, out)) return notePressure(), false;
        out.kind = k;
        countBackendAlloc(k);
        return true;
    }
    // An owner's object's memory, made with no lock of the layer's held (the threading model: a creating driver call
    // is made outside the device's lock): the caller reserved its budget and entered as a maker under the lock before,
    // and publishes the result, or rolls it back, as it leaves under it after.
    bool create(MemKind k, SlotKind kind, uint64_t bytes, const TextureDesc& t, Allocation& out) {
        assert(layerLocksHeld() == 0 && "a creating driver call under a lock of the layer's");
        parkAt(ParkPoint::Create);  // testing: a reservation held while its memory is made
        const bool ok = kind != SlotKind::Texture ? backend_->allocate(k, bytes, out) : backend_->allocateTexture(k, t, out);
        parkAt(ParkPoint::Driven);  // testing: made by the driver, not yet counted
        if (ok) out.kind = k, countBackendAlloc(k);
        parkAt(ParkPoint::Made);  // testing: its answer held before the lock is taken again
        return ok;
    }
    // A slot's or a region's own buffer under the guard, made under the lock (a test's mode). Its bytes are no one's: it
    // stands beside the frame's memory, so its return answers no wait.
    bool allocateGuarded(MemKind k, uint64_t bytes, Allocation& out) {
        if (!backend_->allocate(k, bytes, out)) return false;
        out.kind = k, out.bytes = 0;
        countBackendAlloc(k);
        return true;
    }
    // A creation's made part going to its free because the call was refused or undone: speculative (gpu.h, "Room"),
    // never kept for reuse. Its bytes, for the maker's exit (needplan::leave's `spec`).
    uint64_t rollBackMade(Allocation a) {
        a.speculative = true;
        retire({a});
        return a.bytes;
    }
    // To the retire list, for the reclaim step to free (never on the caller's thread).
    void retire(Retired r);
    // The memory of a range, `charged` under `root`: plain bytes are kept for the next
    // allocation of their size (the steady loop that replaces a range each frame), but while a wait on the device
    // stands; else as retire.
    void letGo(const Allocation& a, TableIndex entry, BudgetImpl* root, uint64_t charged);
    // Kept memory of `root` to its free, the longest kept first, until it is within the root's bounds
    // (BudgetImpl::keptWithin, productsWithin). On the thread that put it past: the reclaim step frees it.
    void boundKept(BudgetImpl* root) {
        KeptMemory::Entry e;
        while (!root->keptWithin() && kept_.takeOldest(root, false, e)) retireKept(e, false, retired_);
        while (!root->productsWithin() && kept_.takeOldest(root, true, e)) retireKept(e, false, retired_);
        dueHeld_ = true;
        reclaimCv_.notify_all();
    }
    // ---- Products' memory (gpu.h, "A product's memory"). Under the lock but where said.
    // A root's shared chunks, the oldest first, and the shares whose texture nobody uses any more but whose image still stands.
    struct ProductChunks {
        std::vector<Arena> shared;
        struct Pending {
            uint64_t id = 0, chunk = 0, offset = 0, bytes = 0, texture = 0;
            bool undone = false;  // of a call that came to nothing: speculative (gpu.h, "Room")
        };
        std::vector<Pending> pending;
        // The smallest shared chunk the device refused since the reclaim step `refusedIn` (freesBegun_): none that large is
        // asked for until another has freed something.
        uint64_t refused = ~uint64_t(0), refusedIn = 0;
    };
    std::map<BudgetImpl*, ProductChunks> products_;
    uint64_t placeIds_ = 0;
    void place(BudgetImpl* root, Placing& p);
    void placeAhead(BudgetImpl* root, Placing& p);  // makeAhead's
    uint64_t sharedChunk(BudgetImpl* root, uint64_t bytes, uint64_t total);
    bool make(Placing& p);  // with no lock held
    void publish(BudgetImpl* root, Placing& p, std::span<const std::shared_ptr<OwnedAlloc>> into);
    uint64_t undo(BudgetImpl* root, Placing& p);
    struct ProductCall;
    void letGoProduct(OwnedAlloc& m);
    void letGoImage(BudgetImpl* root, uint64_t chunk, uint64_t offset, uint64_t bytes, uint64_t image, bool undone);
    void placeFree(BudgetImpl* root, const ProductChunks::Pending& x);
    void giveShare(BudgetImpl* root, uint64_t chunk, uint64_t offset, uint64_t bytes);
    void clearPending(BudgetImpl* root);
    void placeCleared(BudgetImpl* root, uint64_t place);
    void keepProductChunk(BudgetImpl* root, const Allocation& chunk, uint64_t image, const TextureDesc& desc, bool ahead);
    uint64_t aloneChunk(uint64_t own, bool texture) const {  // the class of a component's own chunk
        const uint64_t c = memoryFor(own), border = facts_.limits.textureBorder;
        return texture && border ? std::min(c, std::max(border, own)) : c;
    }
    // To its free: its image first, whose object lies in it. Its bytes, for a maker's exit, where a refused call made it.
    // `counts`: what the root counts for it, where that isn't its bytes.
    uint64_t retireProduct(BudgetImpl* root, Allocation chunk, uint64_t image, bool speculative, std::vector<Retired>& to, uint64_t counts = 0);
    uint64_t makeAhead(Budget&, std::span<const ComponentDesc>) override;
    ProductMemoryStats productMemory(const Budget&) const override;

    // The memory a request of `bytes` takes, by which kept memory is found too: its size class (kept::sizeClass), or the
    // device's largest allocation where the class is past that and the request is not. One size serves all at the top,
    // whether or not the limit is a class's or aligned.
    uint64_t memoryFor(uint64_t bytes) const {
        if (opts_.guard) return bytes;  // a class's rounding would hide the end of what was asked for
        const uint64_t c = kept::sizeClass(bytes), most = facts_.limits.maxSlotBytes;
        return most && bytes <= most ? std::min(c, most) : c;
    }
    void retireKept(const KeptMemory::Entry& e, bool pressed, std::vector<Retired>& to) {
        const Allocation& a = e.alloc;
        if (e.product()) retireProduct(e.root, a, e.image, false, to);
        else to.push_back({a});
        Retired& x = to.back();
        x.pressed = pressed, x.kept = a.kind != MemKind::Staging;
        if (!x.kept) stagingIdle_ -= a.bytes, x.staging = true;  // held until it is freed
    }
    // The clock kept memory ages by: it stands still while the device is idle, so a pause ages nothing (what a paused
    // device keeps is the idle time's to trim).
    KeptMemory::Time activeNow() const {
        return (idleLocked() ? idleSince_ : std::chrono::steady_clock::now()) - paused_;
    }
    void leavingIdle() {  // before the first frame or submission of a device that has none
        if (!idleLocked()) return;
        paused_ += std::chrono::steady_clock::now() - idleSince_;
        if (!kept_.empty()) reclaimCv_.notify_all();  // it ages again: the thread has a time to wait for
    }
    std::chrono::milliseconds keptFor() const { return std::chrono::milliseconds(opts_.reclaimKeptMs); }
    // When what owners let go with no frame in flight is due to go: nothing has been in flight since for as long as memory
    // is kept, so it was no loop's between two frames. None while the device has work.
    std::optional<KeptMemory::Time> keptIdleDueLocked() const {
        if (!idleLocked() || !kept_.anyIdle()) return std::nullopt;
        return idleSince_ + keptFor();
    }
    // When the longest kept is due to go for its age; none while the device is idle, unless it is already.
    std::optional<KeptMemory::Time> keptDueLocked() const {
        const KeptMemory::Entry* e = kept_.oldest();
        if (!e || (idleLocked() && activeNow() < e->since + keptFor())) return std::nullopt;
        return e->since + keptFor() + paused_;
    }
    struct CreationGuard;  // a creation's exceptional exit (allocate, allocateTexture, stage, product, makeSurface)
    void keepHeld(const Retired& r);
    void freeAlloc(const Allocation& a) { retire({a}); }
    // The backend calls, in order: objects, entries, then memory. Each entry comes back, in order, with what the
    // backend still holds of it and its `after` (0: all of it freed).
    std::vector<Retired> freeNow(const std::vector<Retired>& rs);
    bool takeable(const Retired& r) const { return r.after <= delivered_; }  // under the lock
    // Under the lock: an entry the backend held whose serial has been delivered (the step frees it now, idle or not).
    // Set by the delivery that reaches heldNext_ and by keepHeld for an answer already due; the step clears it as it
    // takes the list.
    bool dueHeld_ = false;
    bool dueHeldLocked() const { return dueHeld_; }
    // Under the lock: a chunk of `root`'s pool the backend still holds, which can come back.
    bool heldChunkLocked(const BudgetImpl* root) const;
    // The device refused memory: pressure on every pool, spent by the next step.
    void notePressure() {
        pressure_ = true;
        reclaimCv_.notify_all();
    }
    // ---- Room (gpu.h, "Release", "Room"). Under the lock.
    // A pool's chunk to its free (the retire list, which only the reclaim step frees), counted as started.
    // `pressed`: a qualifying free (a batch's, a lowered limit's): Reclaimed::pressure for the call that asks it first.
    void retirePoolChunk(BudgetImpl* root, const Allocation& a, bool pressed) {
        retireImagesOf(a.id, retired_);
        Retired x{a};
        x.pool = root, x.pressed = pressed;
        retired_.push_back(x);
        root->pool.retire(a.kind, a.bytes);
        poolRetired_ = true;
        reclaimCv_.notify_all();
    }
    // DeviceOptions::fillLives, which Vulkan alone does; and the pattern of a slot.
    bool fillsLives() const { return opts_.fillLives && api_ == Api::Vulkan; }
    uint32_t fillOf(const GraphLabels& labels, uint32_t s) const {
        return opts_.fillOf ? opts_.fillOf(s < labels.slots.size() && !labels.slots[s].empty() ? labels.slots[s] : "slot " + std::to_string(s)) : *opts_.fillLives;
    }
    // DeviceOptions::poison: a slot's memory, whole words of it.
    void poisonFill(std::byte* at, uint64_t bytes) const {
        const uint32_t pattern = opts_.poisonPattern;
        for (uint64_t i = 0; i + 4 <= bytes; i += 4) std::memcpy(at + i, &pattern, 4);
    }
    // A lowered limit's excess (Budget::setLimit), a reason to free of its own: idle chunks to their free, the least
    // recently used first, while the pool holds more than its limit with its started frees counted out.
    void trimToLimit(BudgetImpl* root) {
        FramePool& p = root->pool;
        if (p.held - std::min(p.held, p.retiring) <= root->limit() || p.idle.empty()) return;
        std::vector<FramePool::Chunk> all = p.idle.takeAll();  // the most recent first
        for (const FramePool::Chunk& c : all) p.idle.restore(c);
        for (size_t i = all.size(); i-- > 0 && p.held - std::min(p.held, p.retiring) > root->limit();) {
            FramePool::Chunk c;
            const Allocation& a = all[i].alloc;
            if (p.idle.takeId(a.kind, a.bytes, a.id, c)) retiredIdle(c.alloc), retirePoolChunk(root, c.alloc, true);
        }
    }
    // Under the lock: the system's budget as the device's opening or a reclaim step read it, and the frame pool's bound by
    // it, for new frames. Two things lower it, and each reading moves it both ways:
    //  - the pool's share of the reading (kFrameShare), where the limit is the device's default (no owner set one).
    //    A budget close under the heap's size is an empty device's (the driver keeps some): the limit holds.
    //  - the process holding more than the budget. The step then frees everything idle of the kinds the budget counts (true:
    //    it sweeps them), as for a device's refusal, and new frames are held to what is left, until the limit fits again.
    // What changed, said once each way, goes to `said`.
    bool followSystemBudget(const BackendImpl::MemoryBudget& m, std::string& said) {
        // The limit to come back to: the default even while an owner lowers it for a time, as the daemon does to empty
        // the pool, or its return would find no bound until the next reading.
        const bool shared = frame_->limit() <= defaultFrameLimit_;
        const uint64_t was = frame_->systemBound.load(), limit = shared ? defaultFrameLimit_ : frame_->limit();
        const bool over = m.used > m.budget;
        uint64_t to = limit;
        if (shared && m.budget) {
            const uint64_t share = m.budget / kFrameShare;
            if (share < limit - limit / (was == BudgetImpl::kNotLowered ? 16 : 32)) to = share;
        }
        if (over || systemShort_) {
            // Its room: the budget, less what the process holds beside the frame pool, the idle rest counted as gone.
            uint64_t mine = satAdd(FramePool::sum(frame_->pool.heldBy, m.kinds), m.budget);
            if (over) {
                mine = satAdd(mine, kept_.bytesOf(m.kinds));
                for (const BudgetImpl* b : {resident_.get(), derived_.get(), surface_.get()})
                    mine = satAdd(mine, b->pool.idleOf(m.kinds));
            }
            const uint64_t room = mine - std::min(mine, m.used);
            systemShort_ = room < limit;
            to = std::min(to, room);
        }
        frame_->systemKinds = m.kinds;
        frame_->systemBound = to < limit ? to : BudgetImpl::kNotLowered;
        if (frame_->systemBound > was) frame_->marked();  // room for a waiting frame
        const bool lowered = was == BudgetImpl::kNotLowered && to < limit;
        if (lowered) reclaimCv_.notify_all();  // the thread's to follow, whoever's step this is
        auto mib = [](uint64_t b) { return std::to_string(b >> 20) + " MiB"; };
        if (lowered)
            said = "the system lets this process hold " + mib(m.budget) + " of device memory and it holds " + mib(m.used) + ": " +
                   (over ? "idle memory goes, and " : "") + "new frames get " + mib(to) + " of the frame pool's " + mib(limit);
        else if (was != BudgetImpl::kNotLowered && to >= limit)
            said = "the system has device memory again: new frames get the whole frame pool";
        return over;
    }
    // The decision for a whole request under `root` (needplan::decide over its idle set), and a Batch's victims sent to
    // their free: the shortfall the plan names (needplan::victims), never a chunk the plan keeps. The caller
    // that scheduled it holds nothing; the completed frees are the marked change its ticket waits for.
    // `more`: fresh bytes beside the parts (a chunk of the queue's memory).
    needplan::Plan decideRoom(BudgetImpl* root, const uint64_t parts[4], bool loan, uint64_t more = 0) {
        return decideOver(root, parts, loan, root->limit(), FramePool::kAll, more);
    }
    // The same over the pool's memory of `kinds` alone, bounded by `limit`.
    needplan::Plan decideOver(BudgetImpl* root, const uint64_t parts[4], bool loan, uint64_t limit, uint32_t kinds, uint64_t more) {
        const FramePool& p = root->pool;
        needplan::Plan pl = needplan::decide(parts, IdleLookup{&p.idle, kinds == FramePool::kAll ? p.idle.bytes() : p.idleOf(kinds)},
                                             FramePool::sum(p.heldBy, kinds), FramePool::sum(p.retiringBy, kinds), limit, loan, more);
        if (pl.outcome != needplan::Outcome::Batch) return pl;
        std::vector<needplan::Idle> idle;
        std::vector<Allocation> allocs;
        p.idle.forEach([&](const FramePool::Chunk& c) {
            if (!(kinds >> int(c.alloc.kind) & 1)) return;
            idle.push_back({c.alloc.kind, c.alloc.bytes, c.age});
            allocs.push_back(c.alloc);
        });
        for (size_t v : needplan::victims(pl, idle)) {
            FramePool::Chunk c;
            const Allocation& a = allocs[v];
            if (root->pool.idle.takeId(a.kind, a.bytes, a.id, c)) retiredIdle(c.alloc), retirePoolChunk(root, c.alloc, true);
        }
        inst.batches.fetch_add(1, std::memory_order_relaxed);
        return pl;
    }
    uint64_t heldOf(const std::vector<std::shared_ptr<Frame>>& frames, const BudgetImpl* root, uint32_t kinds) const;
    // An admission's plan `pl` under a lowered systemBound: its memory of the kinds the bound counts, beside what other
    // frames have of them, within the bound. A request that is larger, alone or with the frames its asker holds beside it, waits
    // until no other frame has any and is then held to their size, so an estimate refuses nothing for good; the bound stays what it was.
    // `fresh` and `taken`: its chunks of the queue's memory by kind, to be made, and taken from the idle already.
    needplan::Plan withinSystem(BudgetImpl* root, const uint64_t parts[4], bool loan, const needplan::Plan& pl,
                                const uint64_t (&fresh)[kMemKinds], const uint64_t (&taken)[kMemKinds],
                                const std::vector<std::shared_ptr<Frame>>& beside) {
        const uint32_t kinds = root->systemKinds;
        if (root->systemBound == BudgetImpl::kNotLowered || pl.outcome != needplan::Outcome::Commit) return pl;
        uint64_t mine[4] = {}, whole = 0;
        for (int k = 0; k < 4; ++k)
            if (kinds >> k & 1) mine[k] = parts[k], whole = satAdd(whole, parts[k]);
        const uint64_t more = FramePool::sum(fresh, kinds), mineIdle = FramePool::sum(taken, kinds);
        whole = satAdd(whole, satAdd(more, mineIdle));
        if (!whole) return pl;
        const FramePool& p = root->pool;
        const uint64_t held = FramePool::sum(p.heldBy, kinds), bound = root->systemBound;
        const uint64_t active = held - std::min(held, satAdd(satAdd(p.idleOf(kinds), mineIdle), FramePool::sum(p.retiringBy, kinds)));
        needplan::Plan wait;
        wait.outcome = needplan::Outcome::Wait;
        const bool passes = !BudgetImpl::within(active, whole, bound);
        const uint64_t askers = passes && active ? heldOf(beside, root, kinds) : 0;
        if (passes && active > askers) return wait;
        needplan::Plan own = decideOver(root, mine, loan, std::max(bound, satAdd(whole, askers)), kinds, more);
        if (own.outcome != needplan::Outcome::Commit) return own;
        for (int k = 0; k < 4; ++k)
            if (!mine[k]) own.step[k] = pl.step[k], own.keep[k] = pl.keep[k];
        return own;
    }
    // The room counters (Instruments): an admission ticket called, and an admission's answer under the root (a frame,
    // a batch scheduled, or a wait with none), which takes one outstanding call.
    void noteCall(BudgetImpl* root) {
        inst.ticketCalls.fetch_add(1, std::memory_order_relaxed);
        ++root->pool.calls;
    }
    void noteAnswer(BudgetImpl* root, bool waitedWithNothing) {
        FramePool& p = root->pool;
        if (!p.calls) return;
        --p.calls;
        if (waitedWithNothing) inst.waitsNothingScheduled.fetch_add(1, std::memory_order_relaxed);
    }
    // needplan::decide's View over a pool's idle set.
    struct IdleLookup {
        const FramePool::Idle* idle;
        uint64_t bytes;  // of the idle chunks the decision is over
        bool hasExact(MemKind k, uint64_t b) const { return idle->hasExact(k, b); }
        uint64_t loanBytes(MemKind k, uint64_t b) const { return idle->loanBytes(k, b); }
        uint64_t idleBytes() const { return bytes; }
    };
    // The chunks this thread's call made for its retries (makeChunk), by root and id; null outside such a call.
    struct Claim {
        BudgetImpl* root;
        uint64_t id;
    };
    static inline thread_local std::vector<Claim>* tlClaims = nullptr;
    // Under the lock: this thread's own claimed chunk of `root` with this id (any id when `id` is 0) of this kind and
    // size, taken out of the pool's claimed set and the thread's list.
    bool takeClaimed(BudgetImpl* root, MemKind kind, uint64_t size, uint64_t id, FramePool::Chunk& out,
                     bool atLeast = false) {
        if (!tlClaims) return false;
        FramePool& p = root->pool;
        for (size_t i = 0; i < tlClaims->size(); ++i) {
            const Claim c = (*tlClaims)[i];
            if (c.root != root || (id && c.id != id)) continue;
            for (size_t j = 0; j < p.claimed.size(); ++j) {
                const Allocation& a = p.claimed[j].alloc;
                if (a.id != c.id || a.kind != kind || (atLeast ? a.bytes < size : a.bytes != size)) continue;
                out = p.claimed[j];
                p.claimed.erase(p.claimed.begin() + std::ptrdiff_t(j));
                tlClaims->erase(tlClaims->begin() + std::ptrdiff_t(i));
                return true;
            }
        }
        return false;
    }
    // A chunk this thread's call took or made, kept for its retry: outside the idle set until the call returns. Its
    // pushes do not allocate: takeChunk reserved room for them before the reservation the make was for.
    bool claim(BudgetImpl* root, const Allocation& a) {
        if (!tlClaims || !a.id) return false;
        root->pool.claimed.push_back({a, true});
        tlClaims->push_back({root, a.id});
        return true;
    }
    // What a placement call (record, Frame::stream) met on the way to its answer, recorded where it met it and read by
    // the Composer alone, which picks one fact at the call's exit and composes the call's answer from it.
    class CallFacts {
    public:
        // Each attempt's hold: the frame's room as its FrameCall found it. The retry, the call's last attempt, leaves
        // its own, which an answer composed for the call carries (the same-hold rule; gpu.h, RoomTicket).
        void attempt(const FrameSample& s) { sample_ = s; }
        // The recording's slot a placement is for (record; a stream region has none), read by `making`.
        void placing(uint32_t slot) { placing_ = slot; }
        // The maker's commit, at its entry (takeChunk): what its Device ticket samples.
        void committed(const AtCommit& at) { at_ = at; }
        // A make's request: a fresh reservation's (takeChunk, for makeChunk), or the in-lock fallback's within the
        // call's maker span. Its frame's budget, the reservation the frame needs (whether it can ever fit), the frame,
        // the chunk, and the slot being placed: what the device's refusal of the make, or a cut, is reported for. And
        // the chunk as the frame's wait records it (its kind, bytes and lineage key), taken now: a later request of
        // the frame, another call's, replaces the frame's own (FrameImpl::reqChunk_).
        void making(BudgetImpl* b, uint64_t needs, FrameImpl* f, MemKind kind, uint64_t chunk) {
            made_ = {b, needs, f, kind, chunk, placing_, f->reqChunk_};
        }
        // A lowered limit undid the reservation before its make (makeChunk): its root's marks from before the cut.
        void cut(uint64_t marks) { cutMarks_ = marks; }
        // The call's own answer as its last attempt built it, at the exit (ClaimScope::finish). `memory`: a refusal
        // for memory (else a rule broken, a released or another device's frame, a failed product read: final). `rec`:
        // record's recording, whose slots the report names.
        void own(const Refusal& r, bool memory, const RecordingImpl* rec) { own_ = r, ownMemory_ = memory, rec_ = rec; }

    private:
        friend class Composer;
        FrameSample sample_;
        uint32_t placing_ = UINT32_MAX;
        AtCommit at_;
        struct Made {
            BudgetImpl* budget = nullptr;
            uint64_t bytes = 0;
            FrameImpl* frame = nullptr;
            MemKind kind = MemKind::Scratch;
            uint64_t chunk = 0;
            uint32_t slot = UINT32_MAX;
            FrameImpl::WaitChunk wait;
        } made_;
        uint64_t cutMarks_ = 0;
        Refusal own_;
        bool ownMemory_ = false;
        const RecordingImpl* rec_ = nullptr;
    };
    // A placement call (record, Frame::stream): what it did as a maker (gpu.h, "Room"). Its first Fresh reservation
    // (takeChunk, for a chunk made outside the lock by makeChunk) enters it as a fresh-making call, once per call; it
    // leaves as the call returns, in the exit hold that also publishes what its claims left unused (exitCall), so it
    // holds the gate, under pressure, from that reservation to its return. What makeChunk met (the device's refusal,
    // or a lowered limit that undid the reservation) is not made again by the retry, which reports it; its answer is
    // composed in the exit hold, after the call has left (Composer::exit).
    struct Call {
        bool entered = false;
        MakerEntry entry;
        Growth pending;  // a Fresh reservation not yet taken by makeChunk: given back at an exceptional exit
        // What makeChunk met: the retry makes nothing again (takeChunk), a cut's retry places nothing, and the call
        // leaves as refused on the device's (exitCall). The answer to it is the Composer's, from the facts.
        enum class Met : uint8_t { None, Device, Cut } met = Met::None;
        // The frame whose lineage this call's attempt ends unless the device refuses it (takeChunk): the one its gated
        // entry recorded (frameEntered: it holds only once the device has refused the entry), or the earlier one of the
        // same request its Normal attempt meets (the model's). `lin*`: that record as the attempt found it; a newer one
        // (another refusal since) is not this call's to end.
        FrameImpl* lineageFrame = nullptr;
        FrameImpl::WaitChunk linKey;
        uint64_t linE2 = 0, linE3 = 0;
        CallFacts facts;
    };
    static inline thread_local Call* tlCall = nullptr;
    // The exit hold of a placement call: an untaken reservation given back, its unused claims retired as speculative
    // (idle when the call published), needplan::leave counting them (leaveCall, under the lock), then the call's one
    // answer (Composer::exit). `published`: the call's result holds what it placed.
    CallAnswer exitCall(Call& c, std::vector<Claim>& mine, bool published);
    void leaveCall(Call& c, std::vector<Claim>& mine, bool published) {
        if (c.pending) {
            FramePool& p = c.pending.root->pool;
            p.unhold(c.pending.kind, c.pending.size), --p.growing;
            c.pending.root->rollBack(0);  // its pool room back: a marked change
            c.pending = {};
        }
        // Unclaimed (made for a retry that did not use it): with nothing published, retired as speculative here and
        // counted in the exit (needplan::leave's `spec`), so the gate stays shut until its free is acknowledged and no
        // isolated gated attempt meets the memory it holds; a call that published leaves it idle, its pool's.
        uint64_t spec = 0;
        for (const Claim& cl : mine) {
            FramePool& p = cl.root->pool;
            for (size_t j = 0; j < p.claimed.size(); ++j)
                if (p.claimed[j].alloc.id == cl.id) {
                    Allocation a = p.claimed[j].alloc;
                    p.claimed.erase(p.claimed.begin() + std::ptrdiff_t(j));
                    if (published) {
                        a.speculative = false;
                        giveChunk(cl.root, a, FramePool::Asked{}, true);
                    } else {
                        a.speculative = true;
                        retirePoolChunk(cl.root, a, false);
                        cl.root->marked();  // its pool's room, once freed: the root's waiters may retry then
                        spec += a.bytes;
                    }
                    break;
                }
        }
        mine.clear();
        m_.changed();
        FrameImpl* const lineageFrame = c.lineageFrame;
        c.lineageFrame = nullptr;
        if (c.entered) {
            c.entered = false;
            const needplan::Exit x = c.met == Call::Met::Device ? needplan::Exit::Refused
                                     : published               ? needplan::Exit::Published
                                                               : needplan::Exit::Undone;
            leaveMaker(c.entry, x, spec);
            // The standing refusal's premise is that the device refused the lineage's last attempt: a gated entry whose
            // makes the device served (published, left unclaimed, or undone by a cut or an exception) records nothing,
            // so the frame's next request is an arrival, as an admission or a creation gets a Lineage only from a
            // device refusal after its gated entry.
            if (lineageFrame && c.met != Call::Met::Device && lineageFrame->linKey_ == c.linKey &&
                lineageFrame->linE2_ == c.linE2 && lineageFrame->linE3_ == c.linE3)
                lineageFrame->linEntered_ = false;
        } else if (spec) {
            needplan::retiredSpeculative(pressureState_, spec);  // a claim outside a maker's span (none is expected)
        }
    }
    // A call that may make chunks for its retries (record, Frame::stream): its claims and its maker, left at its end
    // (finish on a return; the destructor on an exceptional exit, as undone).
    class ClaimScope {
    public:
        explicit ClaimScope(DeviceImpl* d) : d_(d), prevClaims_(tlClaims), prevCall_(tlCall) {
            tlClaims = &mine_, tlCall = &call_;
        }
        ~ClaimScope() {
            tlClaims = prevClaims_, tlCall = prevCall_;
            // An exceptional exit: undone, and nothing answered (its caller gets the exception).
            if (!finished_ && (!mine_.empty() || call_.entered || call_.pending)) {
                DeviceLock l(d_->m_);
                d_->leaveCall(call_, mine_, false);
            }
        }
        // The exit: the call's one answer (Composer::exit), from what it met and its own answer (`own`; `memory`: a
        // refusal for memory; `rec`: record's recording, whose slots the report names).
        CallAnswer finish(bool published, const Refusal& own, bool memory, const RecordingImpl* rec = nullptr) {
            tlClaims = prevClaims_, tlCall = prevCall_;
            finished_ = true;
            call_.facts.own(own, memory, rec);
            d_->parkAt(ParkPoint::Exiting);  // testing: the retry done, the exit's hold not yet taken
            return d_->exitCall(call_, mine_, published);
        }
        ClaimScope(const ClaimScope&) = delete;
        ClaimScope& operator=(const ClaimScope&) = delete;

    private:
        DeviceImpl* d_;
        std::vector<Claim>* prevClaims_;
        Call* prevCall_;
        std::vector<Claim> mine_;
        Call call_;
        bool finished_ = false;
    };
    // Pool chunks put on the retire list since the reclaim step last took it: the reclaim thread runs a step for them.
    bool poolRetired_ = false;
    // Staging memory (the staging pool): taken at Device::stage on the caller's thread, returned at the copy's
    // completion; idle staging is no budget's: boundStaging bounds it, and it ages as kept ranges do.
    uint64_t stagingClass(uint64_t bytes) const;
    bool takeStaging(uint64_t size, Allocation& out);  // from the pool (under the lock)
    void giveStaging(const Allocation& a);
    void boundStaging();
    // Kept images (frame-local textures stay placed): by the chunk they sit in (0: a memoryless one), then by place and
    // description. A kept image is undefined at its next use (BackendImpl::reuseTexture).
    struct KeptImage {
        uint64_t offset = 0;
        TextureDesc desc;
        uint64_t texture = 0;
    };
    // The oldest beyond it is retired. A blurred 3D frame has 30 to 60 textures in a chunk, which frames of three or four
    // layouts take in turn: with fewer kept than two layouts have, each frame makes most of its images anew.
    static constexpr size_t kKeptPerChunk = 256;  // in a chunk of the queue's, those no recording binds
    uint64_t takeImage(uint64_t chunk, uint64_t offset, const TextureDesc& d);
    void keepImage(uint64_t chunk, uint64_t offset, const TextureDesc& d, uint64_t texture);
    void retireImagesOf(uint64_t chunk, std::vector<Retired>& out);
    // The frame pool (under the lock). takeChunk, a placement's chunk (record, Frame::stream): this call's own made
    // chunk; else the decision for the one part (decideRoom): an idle chunk of the kind and size, fresh memory under the
    // bound (reserved and named as a Growth, made outside the lock, when the caller can leave it; else made under the
    // lock), a larger idle chunk lent at the bound (never to a frame admitted without loans). Else `fail` says why: the pool's bound (a Batch scheduled or a
    // Wait), the gate, the device (refused here, or by this call's makeChunk), or a lowered limit that undid this
    // call's reservation. A fresh make enters the call as a maker (Call). The caller waits. giveChunk: a chunk goes
    // idle, a marked change. Only the reclaim step frees an idle chunk.
    static constexpr int kGrowthRetries = 8;  // then a call makes its chunk under the lock (another took them each time)
    // What takeChunk met; for the in-lock fallback's own maker (a call not yet a maker: its entry and exit are this
    // hold), its entry and samples, which the device's answer is built from.
    struct Took {
        AllocFail fail = AllocFail::None;
        // Bound: the pool's decision scheduled a batch (its victims sent to their free) of `shortfall` idle bytes for
        // this request, which waits for it; else a plain wait at the bound.
        bool batched = false;
        uint64_t shortfall = 0;
        bool ownMaker = false;
        MakerEntry entry;
        AtCommit at;
        FrameImpl* frame = nullptr;  // in: the placement's frame, the lineage's record
        uint64_t needs = 0;          // in: the frame's reservation once the request's chunk is placed
    };
    // The gate form (gpu.h, "Room"): while the device is Gated, a lineage that made a gated entry makes another only
    // after a mark the gate's decision reads moved since (kGateReads: E2, E3 under its root); else it gets the standing
    // refusal without entering. Gate availability and a frame-local wake are no such mark.
    bool lineageHeld(bool entered, uint64_t e2, uint64_t e3, const BudgetImpl* root) const {
        return needplan::lineageHeld(pressureState_.gated, entered,
                                     pressureState_.returnGen != e2 || root->creditsLocked() != e3);
    }
    bool frameHeld(const FrameImpl& f, const FrameImpl::WaitChunk& key) const;
    // Where the standing refusal's answer would be Never and frame `f` holds a loan (any size): 1, an unblocked loan
    // given back; 2, a blocked one (LoansEnd); 0, none (or no frame).
    int loanBeforeNever(FrameImpl* f);
    void frameEntered(FrameImpl& f, const FrameImpl::WaitChunk& key);
    // The standing refusal (no entry): Never when nothing but what the frame holds for itself can come back (E6, every
    // pending free counted as able to), else Wait on a fresh Device ticket. Never's one judgement (gpu.h, "Room").
    // A frame that still holds a loan never gets Never (Never is judged only over a redo without loans): an unblocked
    // loan is given back and `redecide` set, the caller deciding the whole request again (no answer here); a blocked
    // one answers LoansEnd. A caller with a frame passes `redecide`.
    Refusal standingRefusal(BudgetImpl* b, uint64_t bytes, FrameImpl* f, bool* redecide = nullptr) {
        m_.changed();  // a suppressed retry is a pass: its hold's end judges the stall
        // Its lineage held: no E2 or E3 since its refused gated entry; final when nothing else can come back (E6).
        if (needplan::deviceNever(needplan::Entry{true, needplan::kNoCohort}, false, !nothingBack(0, f))) {
            switch (loanBeforeNever(f)) {
                case 1:
                    assert(redecide && "an unblocked loan given back with no caller to decide the request again");
                    if (redecide) *redecide = true;
                    return {};
                case 2: return TA::ownEvent(Refusal::Action::LoansEnd);
                default: return TA::never();
            }
        }
        return deviceWait(needplan::Entry{true, needplan::kNoCohort}, atCommit(b), b, bytes, f);
    }
    bool takeChunk(BudgetImpl* root, MemKind kind, uint64_t size, Allocation& out, Growth* need, Took& took);
    // A placement's chunk, made outside the lock for its call's retry, which takes it (claimed). False when the device
    // refused it or a lowered limit undid the reservation: the call's retry reports that (Call::met).
    bool makeChunk(Growth& g);
    // An admission's commit (gpu.h, "Release", "Room"): what it holds between its reservation and its last make. The
    // frame is charged, its surfaces held, its exact and lent chunks taken and its fresh bytes counted in the pool's
    // held bytes as one reservation, all under the hold that decided it; only the makes are left, outside the lock,
    // and only the device (or a limit lowered below the pool before a make starts) can undo it. With fresh parts it is
    // a maker (gpu.h, "Room"): entered in that hold, left in the one hold of its end.
    struct Commit {
        // Its parts, by MemKind, then its chunks of the queue's memory, by QueueChunk's kinds: Fresh where one is to be
        // made (its frame joined it at the commit; only once made does it stand), else None.
        static constexpr int kParts = 4 + QueueChunk::kKinds;
        static MemKind kindOf(int k) { return k < 4 ? MemKind(k) : QueueChunk::kindOf(k - 4); }
        std::shared_ptr<FrameImpl> frame;
        uint64_t parts[kParts] = {}, total = 0;
        uint64_t asks = 0;          // `total`, and what it asks for beside it of the queue's memory (Refusal::bytes)
        needplan::Step step[kParts] = {};
        Allocation chunk[kParts];      // each part's chunk: taken at the commit, or made
        uint64_t unmade[kParts] = {};  // of the fresh bytes, those not yet made (still reserved in `held`)
        uint64_t growing = 0;       // of its fresh parts, those not yet made (counted in the pool's `growing`)
        bool undone = false;        // rolled back (rollBackCommit)
        bool maker = false;         // entered as a maker (fresh parts), not yet left
        MakerEntry entry;           // its entry
        AtCommit at;                // sampled at the commit (a Device ticket's)
        uint64_t marks = 0;         // its root's marks at the commit (a limit cut's undo waits on them: the cut moved them)
    };
    // The call, under the lock: its checks (never; a wait for a surface, a growth, credit), the decision, the gate,
    // and then a Commit (`c.frame` set), a Batch scheduled or a Wait.
    Admission admitOnce(BudgetImpl* b, const Reservation& r, Commit& c);
    // A committed call's makes, outside the lock, and its end: the frame, or its rollback and a wait (or never).
    Admission makeCommitted(BudgetImpl* b, Commit& c);
    // Under the lock: the committed frame with its arenas, in kind order.
    std::shared_ptr<FrameImpl> finishCommit(Commit& c);
    // Under the lock: a committed call undone (a device refusal, a limit lowered before a make, an exception): what it
    // took goes back idle, what it made goes to its free once, speculative (no batch's: not pressed), its unmade bytes
    // and its charge go back, its surfaces are freed (a marked change for others). Its speculative bytes and its
    // retire-list entries (its own rollback, which its E6 counts out).
    void rollBackCommit(BudgetImpl* b, Commit& c, uint64_t& spec, size_t& entries);
    // Under the lock, for a wait the device refuses that stays: pressure while memory a pressure step frees now is
    // there (any root's idle chunks, the kept ranges and staging, retired objects due now), so the reclaim thread frees
    // it even with frames open; none for a chunk or an entry the backend holds until a serial (the delivery that makes
    // it due marks the list and wakes the step).
    void pressForDevice() {
        if (sweepable()) notePressure();
    }
    // Whether anything of the layer's is idle or free to go: what the next step under the device's pressure frees.
    // `returns`: leaving out what a refused call made, which is no return to anyone.
    bool sweepable(bool returns = false) const {
        for (const BudgetImpl* x : {resident_.get(), derived_.get(), frame_.get(), surface_.get()})
            if (!x->pool.idle.empty()) return true;
        return !kept_.empty() || std::any_of(retired_.begin(), retired_.end(), [&](const Retired& r) {
            return takeable(r) && !(returns && r.alloc.speculative);
        });
    }
    // What a creation the device refused says: that it is the device's only when the layer has nothing left to give back
    // to it. (Its Wait is the same either way: memory's return calls it.)
    std::string deviceRefused() const {
        return sweepable(true) || freesInProgress_
                   ? "the device is full until the reclaim step frees the memory the layer keeps"
                   : "refused by the device";
    }
    // Under the lock: whether a wait on the device stands, a registered ticket's that does not wake or a frame's
    // refusal not yet answered (what decide() presses for).
    bool deviceWaitStands() const {
        for (const Waiter& w : waiters_)
            if (w.token.obstacle == needplan::Obstacle::Device && !wakes(w)) return true;
        if (book_.count())
            for (const auto& [seq, f] : frames_)
                if (pressDue(*f)) return true;
        return false;
    }
    // A surface back to Free: a marked change on every root (an admission on any root may name it).
    void surfacesFreed() {
        for (BudgetImpl* x : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) x->surfaceFreed();
    }
    // For Device tickets that stay (decide(), registerTicket): their roots holding an idle chunk or one the backend
    // holds are the device's mark; any such wait, pressForDevice.
    void pressDevice(const std::vector<const BudgetImpl*>& roots) {
        for (const BudgetImpl* x : roots)
            if (!x->pool.idle.empty() || heldChunkLocked(x)) return notePressure();
        pressForDevice();
    }
    // Under the lock: this thread's releases since it last published are acknowledged (gpu.h, "Room"; Reclaimed's
    // final sentence): every root's marked change for any byte released, speculative included (physical room for the
    // room tickets), and E2 when non-speculative bytes are among them (needplan::acknowledged). Called by every thread
    // that releases, as it takes the lock after its release, so the calls it makes run there.
    // Frees completed and acknowledged, speculative or not (noteReleases): a pass-open baseline's (RecordingImpl::
    // openBase_), since a speculative drain moves neither E2 nor, outside a recovery, the cohort.
    uint64_t freesSettled_ = 0;
    void noteReleases() {
        const BackendImpl::Released r = backend_->takeReleasedHere();
        if (!r.bytes) return;
        for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) b->deviceReleased();
        needplan::acknowledged(pressureState_, r.bytes, r.speculative);
        ++freesSettled_;
        m_.changed();
    }
    std::shared_ptr<Recording> recordOnce(const std::shared_ptr<Frame>&, const PassGraph&, const Bindings&,
                                          const GraphLabels&, const std::shared_ptr<const Layout>&, Growth* need);
    void giveChunk(BudgetImpl* root, const Allocation& a, const FramePool::Asked& asked, bool fresh = false);
    // The reclaim step: what is retired freed (a batch's chunks among it); under the device's pressure every pool's
    // idle chunks, the idle staging and the kept ranges freed (counted); once the device has been idle for its time,
    // those trimmed to their floors. The one judgement of when to trim, whoever calls. Called without the lock. What it
    // freed (gpu.h, Reclaimed).
    Reclaimed reclaimStep();
    bool idleLocked() const { return framesInFlight_ == 0 && subs_.empty(); }
    // Of an idle device: when its idle memory is due to be trimmed, and what each trim leaves, by the system's level.
    std::chrono::steady_clock::time_point trimDueLocked() const {
        const SystemMemory level = systemLevelLocked();
        uint32_t ms = *opts_.reclaimIdleMs;
        if (level == SystemMemory::Warning) ms = std::min(ms, opts_.reclaimWarnedIdleMs);
        if (level == SystemMemory::Critical) ms = std::min(ms, kCriticalIdleMs);
        return idleSince_ + std::chrono::milliseconds(ms);
    }
    // The more severe of what the backend heard and what the system's budget says: little of it left is a warning.
    SystemMemory systemLevelLocked() const {
        return std::max(systemMemory_.value_or(SystemMemory::Normal),
                        budgetLow_ && !budgetStale_ ? SystemMemory::Warning : SystemMemory::Normal);
    }
    // Of an idle device with memory a trim would take: when a step is due only to read what the system's budget leaves.
    std::chrono::steady_clock::time_point headroomDueLocked() const {
        const std::chrono::milliseconds warned{opts_.reclaimWarnedIdleMs};
        const auto first = idleSince_ + warned;
        return budgetReadAt_ < first ? first : budgetReadAt_ + std::max(warned, kBudgetReadEvery);
    }
    uint64_t trimFloorLocked() const { return systemLevelLocked() == SystemMemory::Critical ? 0 : framepool::kFloorBytes; }
    static constexpr uint32_t kCriticalIdleMs = 250;
    void systemMemory(SystemMemory level) override {
        DeviceLock l(m_);
        criticalDue_ = level == SystemMemory::Critical && (criticalDue_ || systemMemory_ != level);
        systemMemory_ = level;
        for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) b->boundKept();
        reclaimCv_.notify_all();
    }
    void becameIdle() {
        idleSince_ = std::chrono::steady_clock::now();
        idleStepDone_ = false;
        reclaimCv_.notify_all();
    }
    bool reclaimWorkLocked() const;  // something the trim would free
    void reclaimLoop();
    FramePoolStats framePool() const override;
    CompletionStats completions() const override;
    ReclaimStats reclaimStats() const override;
    std::optional<SystemMemory> systemMemoryHeard() const override {
        DeviceLock l(m_);
        return systemMemory_;
    }
    Reclaimed reclaim() override;
    Outstanding outstanding() const override;
    void armPark(ParkPoint p) override {
        Park& k = parks_[size_t(p)];
        std::lock_guard<std::mutex> l(k.m);
        k.armed = true;
    }
    bool waitParked(ParkPoint p, uint32_t ms) override {
        Park& k = parks_[size_t(p)];
        std::unique_lock<std::mutex> l(k.m);
        return k.cv.wait_for(l, std::chrono::milliseconds(ms), [&] { return k.parked; });
    }
    void releasePark(ParkPoint p) override {
        Park& k = parks_[size_t(p)];
        std::lock_guard<std::mutex> l(k.m);
        k.armed = false;
        k.cv.notify_all();
    }
    // A park point: held while armed (testing only; one bool read otherwise).
    void parkAt(ParkPoint p) {
        Park& k = parks_[size_t(p)];
        if (!k.armed.load(std::memory_order_acquire)) return;
        std::unique_lock<std::mutex> l(k.m);
        if (!k.armed) return;
        // Only the first arrival is held at these: a test holds one call there and goes on with the rest.
        if ((p == ParkPoint::PipelineCreate || p == ParkPoint::Commit || p == ParkPoint::Pin || p == ParkPoint::GroupCheck || p == ParkPoint::Growth ||
             p == ParkPoint::Create || p == ParkPoint::Made || p == ParkPoint::Freed || p == ParkPoint::Driven ||
             p == ParkPoint::Exiting) &&
            k.parked)
            return;
        k.parked = true;
        k.cv.notify_all();
        k.cv.wait(l, [&] { return !k.armed; });
        k.parked = false;
    }
    uint64_t nextMemId() { return ++memIds_; }
    // The incident record (gpu.h, Incident), under the lock: an incident's id is the count as it is counted, and it is
    // in the record before the count shows it, so a reader that read errorCount() finds it there.
    uint64_t countIncident(Incident&& e) {
        const uint64_t id = errors_.load(std::memory_order_relaxed) + 1;
        e.id = id;
        incidents_[(id - 1) % kIncidentRecord] = std::move(e);
        errors_.store(id, std::memory_order_release);
        return id;
    }
    // The record's entry of `id` while it still holds it (else null).
    Incident* heldIncident(uint64_t id) {
        const uint64_t n = errors_.load(std::memory_order_relaxed);
        if (id == 0 || id > n || id + kIncidentRecord <= n) return nullptr;
        return &incidents_[(id - 1) % kIncidentRecord];
    }
    std::string incidentText(uint64_t id) {
        if (const Incident* e = heldIncident(id)) return e->text;
        return "incident " + std::to_string(id) + " (no longer held)";
    }
    void countAgainst(SubmissionState& s, Incident e) {
        e.scope = IncidentScope::Submission;
        e.serials.assign(1, s.rec->serial);
        e.recording = 0, e.pendingNext = false;
        s.incidents.push_back(countIncident(std::move(e)));
    }
    void countUnscoped(Incident e);
    // This device's budget, or null for another device's.
    BudgetImpl* ours(Budget& b) {
        auto* bi = static_cast<BudgetImpl*>(&b);
        return bi->of(this) ? bi : nullptr;
    }
    static std::string foreign(Budget& b) { return "budget '" + b.name() + "' is another device's"; }
    void pump();
    // The backend's queue submission of `rec`, outside the device's lock, with submitM_ held (NX3).
    void handToBackend(const std::shared_ptr<SubmissionRec>& rec);
    SubmitMutex submitM_;  // submitters only: serials reach the backend in order; never held by a recording thread
    SubmitGate submits_;  // what lets them past the frees

    // Recursive: an object's destructor takes it, and the last reference to an object may be dropped by a call that
    // already holds it.
    mutable DeviceMutex m_;
    std::condition_variable_any cv_;
    std::unique_ptr<BackendImpl> backend_;
    DeviceOptions opts_;
    DeviceFacts facts_;
    // detail::waiveIndirectHangRule: the symbolic checker's trace devices only, which run no kernel.
    bool indirectHangRuleWaived_ = false;
    // Testing (detail::setFailedGenerationEmpty): a reader bound to a generation the product's state marks Failed is
    // empty at submit; off, only one whose generation was replaced is (the life-cycle check's comparison run).
    bool failedGenerationEmpty_ = true;
    DeviceClass class_;
    Api api_;
    std::unique_ptr<BudgetImpl> resident_, derived_, frame_, surface_;
    std::atomic<uint64_t> retirements_{1};  // of resident ranges, and one (GroupImpl::published)
    std::unordered_map<uint64_t, std::weak_ptr<SurfaceImpl>> imports_;  // surfaces over other APIs' memory, by its key
    std::map<Serial, std::unique_ptr<SubmissionState>> subs_;  // made and not yet delivered
    // Delivered completions (core.h, completions; gpu.h, Device::wait), in memory made once: the whole Completion of
    // the last kWindow serials at window_[serial % kWindow], and the last kFailures failures, oldest at failuresHead_.
    struct FailureKept {
        Serial serial = 0;
        Outcome outcome = Outcome::Failed;
        std::vector<uint64_t> incidents;
        std::string what;
    };
    std::vector<Completion> window_;
    std::vector<FailureKept> failures_;
    size_t failuresHead_ = 0, failuresHeld_ = 0;
    Serial forgotten_ = 0;  // the newest failure dropped from failures_
    struct Park {
        std::mutex m;
        std::condition_variable cv;
        std::atomic<bool> armed{false};
        bool parked = false;
    };
    Park parks_[size_t(ParkPoint::GroupCheck) + 1];  // by ParkPoint
    // The reclaim step's state (under the lock).
    std::vector<Retired> retired_;
    Serial heldNext_ = 0;  // the smallest `after` of what the backend held (0: none): its delivery wakes the reclaim step
    // Frees taken off the lists and not yet published (a reclaim step's, an owner's at an idle point): memory that can
    // come back (E6: nothingBack) while their lock is let go.
    uint64_t freesInProgress_ = 0;
    std::condition_variable_any freesEnded_;  // none is in progress any more: an owner's reclaim waits for it
    KeptMemory kept_;  // idle staging, kept resident ranges and products' components
    uint64_t stagingHeld_ = 0, stagingIdle_ = 0, stagingMade_ = 0, stagingReused_ = 0;
    // Staging a copy has: being made for it, written or in flight. Its most at once since stagingPeakSince_, and in the
    // time before that.
    uint64_t stagingUsed_ = 0, stagingPeak_ = 0, stagingPeakBefore_ = 0;
    KeptMemory::Time stagingPeakSince_{};
    std::unordered_map<uint64_t, std::vector<KeptImage>> keptImages_;
    uint64_t keptCount_ = 0;
    uint32_t framesInFlight_ = 0;
    std::chrono::steady_clock::time_point idleSince_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::duration paused_{};  // of the device's life, the idle time before the current pause
    bool pressure_ = false, stopping_ = false;
    std::optional<SystemMemory> systemMemory_;  // as the backend last reported it; none: it has reported none
    // The default limits, each a fraction of the device's memory: a half for frames, an eighth each for the rest.
    static constexpr uint64_t kFrameShare = 2, kOtherShare = 8;
    // What of the device's memory may wait for its free in one step that lets submits go first (freeNow). Beside the
    // default limits a twelfth is left (gpu.h, BudgetLimits).
    static constexpr uint64_t kBacklogShare = 64;
    uint64_t defaultFrameLimit_ = 0;  // the frame budget's where no owner sets one: its bound then follows the same share
    bool systemShort_ = false;        // the process held more than its budget, and the limit does not fit yet
    // While the frame pool's bound is lowered (BudgetImpl::systemBound), when a step is due to read the system's budget again.
    std::chrono::steady_clock::time_point budgetReadDue_;
    static constexpr std::chrono::milliseconds kBudgetReadEvery{1000}, kStaleReadAgain{10};
    bool budgetStale_ = false;  // the last reading was not acted on: another step was freeing beside it
    std::chrono::steady_clock::time_point budgetReadAt_;  // the last reading acted on
    bool budgetLow_ = false;  // it left less than DeviceOptions::lowHeadroomBytes
    uint64_t freesBegun_ = 0;   // reclaim steps that freed something
    BackendImpl::MemoryBudget systemRead_;  // as the last step read it
    bool criticalDue_ = false;  // the critical level arrived and still lasts, and no step has freed for it yet
    bool idleStepDone_ = false;  // the pools have been trimmed in the current idle period
    uint64_t lastDeliveredAtNs_ = 0;  // when the last delivery (its hooks and waiters) was over: Instruments
    uint64_t reclaimRuns_ = 0, pressureFrees_ = 0, idleFrees_ = 0;
    std::condition_variable_any reclaimCv_;
    std::thread reclaimer_;
    void keep(const Completion& c);
    // What wait answers for a delivered serial; throws SerialForgotten.
    Completion answer(Serial serial) const;
    Serial nextSerial_ = 1;
    Serial delivered_ = 0;  // every serial up to it has been delivered
    bool delivering_ = false;
    std::thread::id deliverer_;  // the thread that delivers, while delivering_
    std::atomic<uint64_t> errors_{0};
    uint64_t memIds_ = 0;
    uint64_t recordingIds_ = 0;
    uint64_t frameSeq_ = 0;
    // A walk of the frames whose growth waits (book_.growths()), counted (Instruments::walkVisits).
    template <class F>
    void forWaiting(F&& f) {
        if (book_.growths().empty()) return;  // the frame's path with no waiter: no walk, and no counter touched
        inst.walkVisits.fetch_add(book_.growths().size(), std::memory_order_relaxed);
        for (auto& [seq, w] : book_.growths()) f(w);
    }
    struct Upload {
        std::shared_ptr<RangeImpl> range;
        Allocation staging;
        uint64_t charged = 0;  // what the resident budget is credited when the copy completes
        UploadRec up;
        std::shared_ptr<NativeUpload> native;  // recorded at commit (null on a backend that records it at submit)
    };
    std::vector<Upload> queuedUploads_;
    std::map<Serial, std::vector<Upload>> uploadsInFlight_;
    Serial lastTransfer_ = 0, waitedTransfer_ = 0;
    // A transfer-queue copy since the last wait went into an Index range: the next wait names the index fetch too.
    bool transferIndex_ = false;
    // The incident record (gpu.h): the last kIncidentRecord, at (id - 1) % kIncidentRecord, made once.
    std::vector<Incident> incidents_ = std::vector<Incident>(kIncidentRecord);
    // Unscoped incidents counted with no submission of work outstanding: the next one made carries them (pendingNext).
    std::vector<uint64_t> pendingNext_;
    std::unordered_map<uint64_t, std::weak_ptr<RecordingImpl>> live_;  // live recordings by id
    void forgetLive(RecordingImpl& r);  // out of live_ and its frame's list (under the lock)
    TableIndex tableNext_ = 0;
};

// ---- A placement call's one answer ----------------------------------------------------------------------------------

// The one place a placement call's answer is composed (record, Frame::stream, and a pass's memory refusal after its
// open). It reads the facts the call recorded as it met them (DeviceImpl::CallFacts, RecordingImpl::OpenBase), picks
// one by a fixed precedence and composes the answer from that one alone: its action and ticket; its kind, slot,
// diagnostic and shortfall; whether a stall is judged on it; and its finality. The precedence, first first:
//  1. Terminal: the call's own answer is final (Never, an own event) or no memory refused it (a rule broken, a released
//     or another device's frame, a failed product read). It stands.
//  2. The device refused the call's make (Call::Met::Device): a Device ticket on the maker's commit, for the make's
//     request (gpu.h, "Room": the device obstacle).
//  3. A lowered limit undid the call's make before it began (Call::Met::Cut): a Bound ticket on its root's marks from
//     before the cut, called at once; its retry answers never when its request no longer fits (gpu.h, "Room").
//  4. The retry's own refusal, a wait: it stands, answered in its own hold (own).
// 2 and 3 never meet in one call: the first one met ends the call's makes (takeChunk).
class Composer {
public:
    // The retry's own refusal `a`, in the hold that met it for frame `f` (FrameImpl::allocBlock, record's placed
    // texture): answered there as a placement's (the same-hold rule), unless a fact the exit composes outranks it (the
    // call met the device or a cut, and `a` waits): then nothing is answered or recorded here.
    static Refusal own(DeviceImpl& d, const DeviceImpl::Call& c, const Refusal& a, FrameImpl* f);
    // The call's exit hold, after it has left as a maker (DeviceImpl::exitCall). `published`: it placed.
    static CallAnswer exit(DeviceImpl& d, const DeviceImpl::Call& c, bool published);
    // A pass's memory refusal after its open (RecordingImpl::refuseOnRecorder; `why`, the driver's): the device refused
    // memory no fresh make asked for, judged against the device and the frame's room as the recording's commit found
    // them (OpenBase), the driver having answered outside the lock.
    static CallAnswer passOpen(DeviceImpl& d, const RecordingImpl& r, std::string why);

private:
    static CallAnswer device(DeviceImpl& d, const DeviceImpl::Call& c);
    static CallAnswer cut(DeviceImpl& d, const DeviceImpl::Call& c);
    // The report's slot ("slot 'x': "), when the make was for one of the recording's slots.
    static std::string slotOf(const DeviceImpl::CallFacts& x);
};

Refusal Composer::own(DeviceImpl& d, const DeviceImpl::Call& c, const Refusal& a, FrameImpl* f) {
    assert(c.facts.sample_.frame() == f && "a placement outside its frame's call");
    if (c.met != DeviceImpl::Call::Met::None) {
        // The exit answers the call (2 or 3) unless `a` is final, and its ticket will carry this retry's sample of the
        // frame's room: the frame is named in this hold, so a cut before the exit changes its room
        // (DeviceImpl::limitLowered walks the named frames) and calls that ticket. The retry's own `a` is empty when the
        // device refused the call's make (allocBlock), so this does not wait on `a` waiting.
        if (f) d.nameFrame(*f);
        if (a.waits()) return {};  // 2 or 3: the exit answers
    }
    return d.placementAnswer(a, c.facts.sample_);
}

CallAnswer Composer::exit(DeviceImpl& d, const DeviceImpl::Call& c, bool published) {
    const DeviceImpl::CallFacts& x = c.facts;
    // Published, it answers None: a call refused once and served on its retry reports nothing, though the pressure
    // state recorded the refusal (Exit::Refused) and gates.
    if (published) return {};
    if (!x.ownMemory_ || (x.own_ && !x.own_.waits())) return {};  // 1
    switch (c.met) {
        case DeviceImpl::Call::Met::Device: return device(d, c);  // 2
        case DeviceImpl::Call::Met::Cut: return cut(d, c);        // 3
        case DeviceImpl::Call::Met::None: break;
    }
    return {};  // 4
}

CallAnswer Composer::device(DeviceImpl& d, const DeviceImpl::Call& c) {
    const DeviceImpl::CallFacts& x = c.facts;
    const auto& m = x.made_;
    assert(m.budget && m.frame == x.sample_.frame() && "a device refusal with no make's request for the retry's frame");
    // Its report first, while nothing is recorded, and only a recording's (a stream region carries none): nothing
    // fallible of the composer's runs once placementAnswer has recorded the frame's wait, so a throw cannot leave the
    // frame counted as waiting with no answer given.
    std::string why;
    if (x.rec_)
        why = slotOf(x) + "the device refused " + std::to_string(m.chunk) + " bytes of " + memKindName(m.kind) +
              ": physical memory, which no growth answers (budget '" + m.budget->name() + "')";
    // On the maker's commit, never Never itself (Never is the standing refusal's, on a retry that made no entry),
    // answered as a placement's: its frame's room as the retry found it, its frame's wait, and a stall that tells its
    // waiters (stalledWith: a growth circle's one end is judgeStall's).
    const Refusal r =
        d.placementAnswer(d.deviceWait(c.entry, x.at_, m.budget, m.bytes, m.frame), x.sample_, true, &m.wait);
    return CallAnswer(r, RefusalKind::Physical, std::move(why));
}

CallAnswer Composer::cut(DeviceImpl& d, const DeviceImpl::Call& c) {
    const DeviceImpl::CallFacts& x = c.facts;
    const auto& m = x.made_;
    assert(m.budget && m.frame == x.sample_.frame() && "a cut with no make's request for the retry's frame");
    // A Bound ticket on its root's marks from before the cut, which the cut moved: called as it registers, so the frame
    // does not wait on it and no stall reads it (a growth's stall answer never replaces it). Never Never here, even
    // when the new limit cannot hold `m.bytes`: that is the frame's room as the make found it, sampled earlier in the
    // call, and the frame's own room may have come back since (gpu.h, Refusal: Never only from the state at the moment
    // of the answer). Its retry decides against the limit then (FrameImpl::allocBlock: Never when its request cannot
    // fit). It carries its frame's room as any placement's ticket does.
    Refusal r = d.roomWait(needplan::Obstacle::Bound, m.budget, m.bytes, x.cutMarks_);
    d.nameFrame(*m.frame);
    TA::placement(r, x.sample_);
    std::string why;  // a recording's report (a stream region carries none)
    if (x.rec_)
        why = slotOf(x) + "the frame pool's limit (" + std::to_string(m.budget->root()->limit()) +
              " bytes) was lowered below what it holds before a new " + memKindName(m.kind) + " chunk of " +
              std::to_string(m.chunk) + " bytes was made (budget '" + m.budget->name() + "')";
    return CallAnswer(r, RefusalKind::Physical, std::move(why));
}

std::string Composer::slotOf(const DeviceImpl::CallFacts& x) {
    const RecordingImpl* r = x.rec_;
    return r && x.made_.slot < r->graph->slots.size() ? "slot " + r->slotName(x.made_.slot) + ": " : std::string();
}

CallAnswer Composer::passOpen(DeviceImpl& d, const RecordingImpl& r, std::string why) {
    const RecordingImpl::OpenBase& base = r.openBase_;
    FrameImpl* const f = r.frame.get();
    BudgetImpl* const b = f->budget_;
    // What moved since the commit, each of the baseline's reads: a return (E2), a credit under its root (E3), a
    // recovery completed (an exposure that ended in the gap: its cohort), a free settled (a speculative drain outside a
    // recovery moves neither E2 nor the cohort).
    const bool returned = d.pressureState_.returnGen != base.returnGen;
    const bool credited = b->creditsLocked() != base.credits;
    const bool recovered = d.pressureState_.cohort != base.cohort;
    const bool freed = d.freesSettled_ != base.frees;
    const auto key = d.withoutMakerKey(f, r.reqKey_);
    // Final only with nothing moved since the commit as well: what came back since may answer its retry.
    Refusal a = returned || credited || recovered || freed ? Refusal() : d.standingWithoutMaker(f, key);
    if (!a) {
        const bool exposed = d.recordWithoutMaker(f, key);
        // The device as the commit found it, so that what moved since calls it as it registers: a return or a credit
        // through its samples, a recovery through the cohort the completion moved past, a settled free through a return
        // generation the device has moved past. An extra wake costs a retry refused again; a lost one is a hang.
        DeviceImpl::AtCommit at{base.returnGen, base.credits};
        if (freed && !returned) at.returnGen = d.pressureState_.returnGen - 1;
        // A recovery completed since the commit outranks a renewed exposure (e4's ruling): that recovery is an event
        // the refusal did not see, so its ticket is called as it registers, not left for the new one's completion.
        const uint64_t cohort = recovered ? base.cohort : exposed ? d.pressureState_.cohort : needplan::kNoCohort;
        a = d.deviceWait(needplan::Entry{false, cohort}, at, b, f->reserved_, f);
        TA::markNoMake(a);  // memory outside the frame's arenas, made by no chunk of its own: no new charge
    }
    // Memory outside the frame's arenas: no frame generation, so the recording's own teardown, which returns its slots
    // to the frame, does not call it (a retry refused again would wake itself as it is dropped).
    a = d.placementAnswer(a, base.frame, false);
    if (a.never()) why += "; " + DeviceImpl::deviceFinal("the pass's memory was");
    if (a.action() == Refusal::Action::LoansEnd) why += "; " + FrameImpl::loansEndText();
    return CallAnswer(a, RefusalKind::Physical, std::move(why));
}

CallAnswer DeviceImpl::exitCall(Call& c, std::vector<Claim>& mine, bool published) {
    DeviceLock l(m_);
    leaveCall(c, mine, published);
    return Composer::exit(*this, c, published);
}

// ---- Budget ---------------------------------------------------------------------------------------------------------

thread_local uint64_t tlCredits = 0;  // creditsOnThisThread (testing)

uint64_t BudgetImpl::used() const {
    DeviceLock l(dev_->m_);
    return satAdd(used_, parent_ ? 0 : productsPast());
}


void BudgetImpl::credit(uint64_t bytes) {
    if (!bytes) return;
    uncharge(bytes);
    roomCameBack();
    boundKept();  // what was let go under a limit lowered past it
}

bool BudgetImpl::productsWithin() const {
    return !products.kept || within(products.held - products.leaving, kept, productsHold(dev_->systemLevelLocked() == SystemMemory::Normal));
}

void BudgetImpl::boundKept() {
    if (BudgetImpl* r = root(); !r->keptWithin() || !r->productsWithin()) dev_->boundKept(r);
}

uint64_t BudgetImpl::addedHere(Joins joins) const {
    uint64_t add = 0;
    for (const auto& [c, charge] : joins) add = satAdd(add, charge - std::min(charge, c->chargeAt(this)));
    return add;
}

uint64_t BudgetImpl::addedAtMost(Joins joins) const {
    uint64_t most = 0;
    for (const BudgetImpl* b = this; b; b = b->parent_) most = std::max(most, b->addedHere(joins));
    return most;
}

bool BudgetImpl::fitsBeside(uint64_t bytes, Joins joins) const {
    for (const BudgetImpl* b = this; b; b = b->parent_)
        if (!within(b->used_, satAdd(bytes, b->addedHere(joins)), b->lim())) return false;
    return true;
}

void BudgetImpl::join(QueueChunk& c, uint64_t charge) {
    for (BudgetImpl* b = this; b; b = b->parent_) b->used_ += charge - std::min(charge, c.chargeAt(b));
    c.holders.push_back({this, charge});
    boundKept();
}

void BudgetImpl::leave(QueueChunk& c, uint64_t charge, bool undone) {
    const auto it = std::ranges::find_if(c.holders, [&](const QueueChunk::Holder& h) { return h.budget == this && h.charge == charge; });
    assert(it != c.holders.end() && "a frame leaves a chunk of the queue's that it does not hold");
    c.holders.erase(it);
    uint64_t back = 0;  // of the last, the root
    for (BudgetImpl* b = this; b; b = b->parent_) {
        back = charge - std::min(charge, c.chargeAt(b));
        assert(back <= b->used_ && "more of the queue's memory credited than was charged");
        b->used_ -= std::min(back, b->used_);
    }
    // A mark either way: a child's credit, or the last frame but one to hold it, which its last may wait for.
    if (back) ++tlCredits;
    if (back && !undone) roomCameBack();
    else marked();
    boundKept();
}

void BudgetImpl::uncharge(uint64_t bytes) {
    if (!bytes) return;
    ++tlCredits;
    for (BudgetImpl* b = this; b; b = b->parent_) {
        if (bytes > b->used_) {
            ++dev_->budgetUnderruns_;
#ifndef NDEBUG
            std::fprintf(stderr, "palladion gpu: budget '%s' credited %llu bytes with %llu charged\n", b->name_.c_str(),
                         static_cast<unsigned long long>(bytes), static_cast<unsigned long long>(b->used_));
            std::abort();
#endif
        }
        b->used_ -= std::min(bytes, b->used_);
    }
}

void BudgetImpl::rollBack(uint64_t bytes) {
    uncharge(bytes);
    ++root()->marks_;
    dev_->m_.changed();
}

void BudgetImpl::marked() {
    ++root()->marks_;
    dev_->m_.changed();
}

uint64_t BudgetImpl::limit() const { return lim(); }

void BudgetImpl::setLimit(uint64_t bytes) {
    DeviceLock l(dev_->m_);  // its release answers the waiters this changes (decide), on this thread
    const bool raised = bytes > lim();
    limit_.store(bytes, std::memory_order_relaxed);
    // Raised: a credit, room under the root. Lowered: a marked change all the same, so that a waiting room ticket now
    // larger than its budget can ever hold is called and its retry answered never; a Device or Gate ticket so made
    // impossible is called by the decision (its request no longer fits), a frame's ticket under it by its frame's room
    // changing.
    if (raised) {
        roomCameBack();
    } else {
        marked();
        dev_->limitLowered(this);
    }
    // The root's pool is bounded by its limit: its excess is freed (DeviceImpl::trimToLimit, as decide() runs). So is
    // what is kept beside what is charged.
    boundKept();
}

void BudgetImpl::roomCameBack() {
    ++root()->credits_, ++root()->marks_;
    dev_->credited();
}

void BudgetImpl::surfaceFreed() {
    ++root()->marks_;
    dev_->m_.changed();
}

void BudgetImpl::deviceReleased() {
    ++root()->marks_;
    dev_->m_.changed();
}

void BudgetImpl::holdingChanged(int64_t delta) {
    holdingChangedLocked(delta);
    dev_->m_.changed();
}

Budget* BudgetImpl::child(std::string name, uint64_t limit) {
    DeviceLock l(dev_->m_);
    children_.push_back(std::make_unique<BudgetImpl>(dev_, std::move(name), limit, this));
    return children_.back().get();
}

bool BudgetImpl::whenRoom(const RoomTicket& t, std::function<void()> fn) {
    if (!t) return false;  // a Refusal that does not wait: nothing to keep
    DeviceLock l(dev_->m_);
    if (dev_->m_.closing()) {
        dev_->m_.defer(std::move(fn));  // discarded: a closing device calls no waiter
        return true;
    }
    return dev_->registerTicket(t, std::move(fn));
}

void DeviceImpl::nameFrame(FrameImpl& f) {
    if (f.ticketed_) return;
    frames_.emplace(f.seq_, &f);  // first, the one step that can throw: a throw leaves the frame unnamed, as it was
    f.ticketed_ = true;
}

uint64_t DeviceImpl::frameGenOf(const FrameImpl& f) { return f.gen_; }

bool DeviceImpl::frameHeld(const FrameImpl& f, const FrameImpl::WaitChunk& key) const {
    return f.linKey_ == key && lineageHeld(f.linEntered_, f.linE2_, f.linE3_, f.budget_->root());
}

int DeviceImpl::loanBeforeNever(FrameImpl* f) {
    if (!f) return 0;
    switch (f->ownLoan([](const Arena&) { return true; })) {
        case FrameImpl::OwnLoan::GaveBack: return 1;
        case FrameImpl::OwnLoan::LoansEnd: return 2;
        default: return f->queue_[0].beyond() || f->queue_[1].beyond() ? 2 : 0;  // no other holds it, or not all is gone
    }
}

void DeviceImpl::frameEntered(FrameImpl& f, const FrameImpl::WaitChunk& key) {
    f.linKey_ = key, f.linEntered_ = true;
    f.linE2_ = pressureState_.returnGen, f.linE3_ = f.budget_->root()->creditsLocked();
}

Refusal DeviceImpl::placementAnswer(Refusal r, const FrameSample& s, bool local, const FrameImpl::WaitChunk* chunk) {
    if (!r.waits() || !s.frame()) return r;
    FrameImpl& f = *s.frame();
    const needplan::Obstacle o = TA::token(r.ticket()).obstacle;
    if (o == needplan::Obstacle::Frame) {  // a frame-local deficit: its caller grows the frame (never AHolderEnds)
        TA::issue(r, ++refusalSerial_);  // the record's identity, which its ticket carries
        refused(f, r, true, false, chunk);
        return r;
    }
    nameFrame(f);
    if (local) TA::placement(r, s);
    if (o == needplan::Obstacle::Gate) return r;  // the gate is a maker in flight: no waiting
    const uint64_t serial = ++refusalSerial_;
    TA::issue(r, serial);  // the record's identity, which its ticket carries
    refused(f, r, false, false, chunk);
    // Stalled with it counted: a holder must end (gpu.h, Refusal::Action::AHolderEnds). It stays waiting, told. The
    // judgement allocates: should it throw, the wait just recorded goes with the answer that is not given.
    bool stalled = false;
    try {
        stalled = stalledWith(f);
    } catch (...) {
        withdraw(f, serial);
        throw;
    }
    if (stalled) {
        told(f);
        return TA::ownEvent(Refusal::Action::AHolderEnds);
    }
    return r;
}

// ---- The frame wait transitions: the device's part (WaitBook writes the record) ---------------------------------

void DeviceImpl::waitFlipped(FrameImpl& f, bool flipped) {
    if (!flipped) return;
    if (f.wait().waits()) nameFrame(f);
    m_.changed();  // a pass judges the stall: a frame's waiting is what it reads
}

void DeviceImpl::beginCall(FrameImpl& f) { waitFlipped(f, book_.beginCall(f)); }

FrameCall::FrameCall(DeviceImpl& d, FrameImpl* f) : d_(d), f_(f && f->dev_ == &d && !f->released_ ? f : nullptr) {
    if (f_) d_.beginCall(*f_);
}

void FrameCall::noWait(uint64_t serial) {
    if (f_) d_.withdraw(*f_, serial);
}

FrameSample FrameCall::sample() const { return f_ ? FrameSample(f_, f_->seq_, f_->gen_) : FrameSample(); }

void DeviceImpl::refused(FrameImpl& f, const Refusal& r, bool deficit, bool yield, const FrameImpl::WaitChunk* chunk) {
    const RoomTicket& t = r.ticket();
    const RoomSample rec{TA::token(t), static_cast<BudgetImpl*>(const_cast<void*>(TA::scope(t))), TA::bytes(t),
                         TA::frameGen(t), TA::noMake(t), TA::serial(t)};
    const uint64_t need = deficit ? f.deficitNeed_ : TA::bytes(t) > f.reserved_ ? TA::bytes(t) - f.reserved_ : 0;
    nameFrame(f);  // may allocate: before the record changes
    waitFlipped(f, book_.refused(f, rec, need, deficit, yield, chunk ? *chunk : f.reqChunk_));
}

void DeviceImpl::told(FrameImpl& f) { book_.told(f); }

void DeviceImpl::withdraw(FrameImpl& f, uint64_t serial) {
    const FrameImpl::Wait& w = f.wait();
    if (!serial || w.kind == FrameImpl::Wait::Kind::None || w.rec.serial != serial) return;
    waitFlipped(f, book_.beginCall(f));  // the frame's state as before that refusal's record: none (its call began)
}

void DeviceImpl::woke(const Waiter& w) {
    FrameImpl* f = w.frame ? ticketedFrame(w.frame) : nullptr;
    if (!f || f->wait().kind == FrameImpl::Wait::Kind::None) return;
    // It ends the frame's wait only when its ticket is the record's own, by the refusal's serial (WaitRecord): a stale
    // ticket of the same frame wakes its own waiter and leaves a newer record waiting, whatever samples they share. A
    // registered growth beside it waits on (WaitBook::woke keeps it and its count).
    if (w.serial && w.serial == f->wait().rec.serial) waitFlipped(*f, book_.woke(*f));
}

void DeviceImpl::growth(FrameImpl& f, bool on) {
    if (on) nameFrame(f);  // may allocate: before the growth is registered (a throw leaves nothing changed)
    waitFlipped(f, book_.growth(f, on));
}

void DeviceImpl::ended(FrameImpl& f) { waitFlipped(f, book_.ended(f)); }

DeviceImpl::StallFact DeviceImpl::stallFact(const FrameImpl& f) const {
    const FrameImpl::Wait& w = f.wait();
    StallFact s;
    s.waits = w.waits(), s.holds = f.counted_ && !f.finished_ && !f.released_;
    if (!s.waits) return s;
    s.told = w.told;
    if (w.growthRegistered) {  // its growth's facts are the growth's (WaitBook::growths): it waits until served or refused
        s.kind = StallFact::Kind::Growth, s.need = f.waitBytes;
        return s;
    }
    s.kind = w.kind == FrameImpl::Wait::Kind::Deficit ? StallFact::Kind::Deficit : StallFact::Kind::Placement;
    const RoomSample& r = w.rec;
    s.woken = wakesOf(r.token, r.budget, r.bytes, f.seq_, r.frameGen, r.noMake);
    s.obstacle = r.token.obstacle, s.cohort = r.token.cohort, s.need = w.need, s.chunk = w.chunk;
    s.lineageHeld = w.chunk.request && frameHeld(f, w.chunk);
    return s;
}

bool DeviceImpl::heldBehindGrowths(const BudgetImpl* on, const FrameImpl* self, bool counted) const {
    if (book_.growths().empty()) return false;  // the frame's path with no growth registered: no walk, no counter touched
    if (counted) inst.walkVisits.fetch_add(book_.growths().size(), std::memory_order_relaxed);
    std::vector<const FrameImpl*> gs;
    gs.reserve(book_.growths().size());
    size_t me = needplan::kNotAGrowth;
    for (const auto& [seq, g] : book_.growths()) {
        if (g == self) me = gs.size();
        gs.push_back(g);
    }
    const BudgetImpl* const req = self ? self->budget_ : on;
    return needplan::behindGrowths(
        gs.size(), me, [&](size_t i, size_t j) { return gs[i]->seq_ < gs[j]->seq_; },
        [&](size_t i, size_t j) { return gs[i]->budget_->sharesChain(j == needplan::kNotAGrowth ? req : gs[j]->budget_); },
        needplan::NoInherit{});
}

std::vector<DeviceImpl::StallGroup> DeviceImpl::stalledGroups() const {
    using Node = const BudgetImpl*;
    // The frames holding memory that wait, by gpu.h's one definition: a runnable wake not yet delivered ends a
    // placement's wait (a told frame waits until its own next call); a registered growth's facts are its growth's
    // (the growths' list below), a frame-local deficit waits for its caller's grow.
    std::vector<needplan::StallWait<Node>> waits;
    std::vector<FrameImpl*> frames;  // parallel to `waits`: the template's groups index into it
    for (const auto& [seq, f] : frames_) {
        const StallFact s = stallFact(*f);
        if (!s.waits || !s.holds) continue;
        needplan::StallWait<Node> w{seq, f->budget_, 0, false, 0, false, false};
        if (s.kind == StallFact::Kind::Growth) {
            w.need = s.need;
        } else if (s.kind == StallFact::Kind::Deficit) {
            // An answered local deficit waits while its Frame ticket does not wake (the model's stallWaiter): its
            // frame's room come back (a slot returned) answers it, whether or not a callback is registered.
            if (s.woken) continue;
            w.need = s.need, w.deficit = true;
        } else {
            const bool woken = s.woken;
            if (!s.told && woken) continue;
            // Its request's chunk (D8): the pool's bound judged against it now; the device by the evidence the layer
            // has (needplan::deviceObstacle): its refusal's ticket while it does not wake and carries no recovery
            // cohort, or the lineage for this very chunk held (the device refused it at a gated entry, nothing the gate
            // reads moved since).
            const FrameImpl::WaitChunk& c = s.chunk;
            w.need = s.need, w.chunk = c.bytes;
            w.exact = c.bytes && f->budget_->root()->pool.idle.hasExact(c.kind, c.bytes);
            w.deviceRefused = needplan::deviceObstacle(s.obstacle, s.cohort != needplan::kNoCohort, woken,
                                                       c.bytes && s.lineageHeld);
        }
        waits.push_back(w), frames.push_back(f);
    }
    if (waits.size() < 2) return {};
    std::vector<needplan::StallGrowth<Node>> growths;
    growths.reserve(book_.growths().size());
    for (const auto& [seq, g] : book_.growths()) growths.push_back({seq, g->budget_, g->waitBytes});
    auto budget = [](Node b) {
        return needplan::StallBudget<Node>{b->parent() ? b->parent() : b, b->usedLocked(), b->limit(),
                                           b->subtreeHolding(), b->subtreeMakers() != 0, b->subtreeHolds() != 0,
                                           b->pool.held, b->poolMakers() != 0, b->pool.retiring != 0};
    };
    // The device's scope: every frame holding memory; outside it besides those, a maker, a free pending or in
    // progress, a readback hold, and idle or kept memory while a frame or a call waits on a Device ticket (told
    // included: the pressure step is due for it, decide).
    needplan::StallDevice dev{};
    for (const BudgetImpl* r : {resident_.get(), derived_.get(), frame_.get(), surface_.get()})
        dev.frames += r->subtreeHolding(), dev.idle = dev.idle || r->pool.idle.size() != 0;
    dev.idle = dev.idle || !kept_.empty();
    dev.makers = pressureState_.makers != 0;
    dev.pending = freesInProgress_ != 0 || !retired_.empty();
    dev.readback = readbackHolds_ != 0;
    // The same records decide presses for (pressDue): a registered Device ticket that does not wake, a frame's Device
    // record not woken or told.
    for (const Waiter& w : waiters_)
        dev.deviceWaits = dev.deviceWaits || (w.token.obstacle == needplan::Obstacle::Device && !wakes(w));
    for (const auto& [seq, f] : frames_) dev.deviceWaits = dev.deviceWaits || pressDue(*f);
    const std::vector<needplan::StallGroup> gs = needplan::stallGroups<Node>(
        std::span<const needplan::StallWait<Node>>(waits), std::span<const needplan::StallGrowth<Node>>(growths),
        budget, dev, [](uint64_t a, uint64_t b) { return a < b; });
    std::vector<StallGroup> out;
    for (const needplan::StallGroup& g : gs) {
        if (!needplan::stalled(g.scope)) continue;  // its members hold, all wait, nothing else is in its closed scopes
        StallGroup& o = out.emplace_back();
        o.scope = g.scope;
        for (size_t i : g.frames) o.frames.push_back(frames[i]);
    }
    return out;
}

bool DeviceImpl::stalledWith(FrameImpl& self) const {
    // The fast path, a necessary condition for a non-empty closure: fewer than two frames waiting on anything (one
    // device-wide count, not waiters per obstacle) is never a stall.
    if (book_.count() < 2) return false;
    for (const StallGroup& g : stalledGroups())
        if (!needplan::growthCircle(g.scope) && std::find(g.frames.begin(), g.frames.end(), &self) != g.frames.end())
            return true;
    return false;
}

void DeviceImpl::judgeStall(Deferred& d) {
    if (book_.count() < 2) return;  // the fast path (stalledWith)
    for (const StallGroup& g : stalledGroups()) {
        if (needplan::growthCircle(g.scope)) {
            // The one place the layer picks (a growth waiter waits on its grow's callback, with no call AHolderEnds could
            // answer): the youngest registered growth of the group is refused; that frame stops waiting, still holds its
            // memory and owes its end, its caller's own step. With none registered yet, the deficits' grows are their
            // answer.
            const size_t y = needplan::youngestGrowth(
                g.frames.size(), [&](size_t i) { return stallFact(*g.frames[i]).kind == StallFact::Kind::Growth; },
                [&](size_t i, size_t j) { return g.frames[i]->seq_ < g.frames[j]->seq_; });
            if (y == needplan::kNotAGrowth) continue;
            FrameImpl* const youngest = g.frames[y];
            youngest->setWaiting(false);
            std::string why = "every frame holding memory on budget '" + youngest->budget_->name() +
                              "' and the budgets it shares room with waits to grow: the youngest's growth is refused "
                              "(end this frame)";
            if (youngest->waitDone)
                d.push_back([done = std::move(youngest->waitDone), why = std::move(why)] { done(false, why); });
            youngest->waitDone = nullptr;
            continue;
        }
        // Every waiter there not on a growth or a frame-local deficit is called once; their frames stay waiting, told.
        for (FrameImpl* f : g.frames) {
            if (stallFact(*f).kind != StallFact::Kind::Placement) continue;
            told(*f);
            for (size_t i = 0; i < waiters_.size();) {
                if (waiters_[i].frame != f->seq_) {
                    ++i;
                    continue;
                }
                if (waiters_[i].token.obstacle == needplan::Obstacle::Gate) --gateWaiters_;
                d.push_back(std::move(waiters_[i].fn));
                waiters_[i] = std::move(waiters_.back());
                waiters_.pop_back();
            }
        }
    }
}

Refusal DeviceImpl::frameWait(FrameImpl& f) {
    nameFrame(f);
    return TA::wait(TA::ticket(needplan::frameToken(f.gen_), id_, f.budget_, f.seq_, 0));
}

void DeviceImpl::limitLowered(BudgetImpl* b) {
    for (auto& [seq, f] : frames_)
        if (b->holds(f->budget_)) f->roomChanged();
}

std::string DeviceImpl::tooLarge(const std::string& what, const BudgetImpl* b, uint64_t bytes) {
    const BudgetImpl* over = b;
    for (const BudgetImpl* x = b; x; x = x->parent())
        if (bytes == UINT64_MAX || bytes > x->limit()) {
            over = x;
            break;
        }
    return what + " is larger than budget '" + over->name() + "' can ever hold (its limit is " +
           std::to_string(over->limit()) + " bytes)";
}

uint64_t DeviceImpl::othersHold() const {
    const uint64_t others = systemRead_.heap - std::min(systemRead_.heap, systemRead_.budget);
    return others > systemRead_.heap / 16 ? others : 0;
}

bool DeviceImpl::nothingBack(size_t ownEntries, const FrameImpl* ownFrame) const {
    if (pressureState_.makers || othersHold()) return false;
    const BudgetImpl* frameRoot = ownFrame ? ownFrame->budget_->root() : nullptr;
    for (const BudgetImpl* x : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) {
        // A pool's chunks on their way to their free stay in `held` until freed: they are the retire list's entries
        // (and the frees in progress) below, where the caller's own rollback is counted out.
        uint64_t used = x->usedLocked(), held = x->pool.held - std::min(x->pool.held, x->pool.retiring);
        if (x == frameRoot) {
            used -= std::min(used, ownFrame->reserved_ + ownFrame->ownQueueCharge());
            held -= std::min(held, ownFrame->ownChunkBytes());  // its chunks, a loan whole (G2)
        }
        if (used || held) return false;
    }
    if (!kept_.empty() || stagingHeld_) return false;
    return retired_.size() + freesInProgress_ <= ownEntries;
}

needplan::Now DeviceImpl::nowFor(const needplan::Token& t, BudgetImpl* budget, uint64_t bytes, uint64_t frame,
                                  bool noMake) const {
    needplan::Now n;
    const BudgetImpl* root = budget->root();
    n.marks = root->marksLocked(), n.credits = root->creditsLocked();
    n.returnGen = pressureState_.returnGen, n.cohort = pressureState_.cohort;
    n.available = needplan::gateAvailable(pressureState_);
    const FrameImpl* f = frame ? ticketedFrame(frame) : nullptr;
    if (t.obstacle == needplan::Obstacle::Frame) {
        n.frameGen = f ? f->gen_ : 0;
        n.frameGone = !f || f->released_;
    }
    if (t.obstacle == needplan::Obstacle::Device) n.nothingBack = nothingBack(0, f);
    n.fits = noMake || budget->everFits(satAdd(bytes, f ? f->queueCharge() : 0));  // a frame's own bytes, beside its share
    return n;
}

bool DeviceImpl::registerTicket(const RoomTicket& t, std::function<void()> fn) {
    if (TA::device(t) != id_) return false;  // another device's: its scope is not here
    Waiter w;
    w.token = TA::token(t);
    // A budget of this device (the ticket names this device): every budget lives as long as its device.
    w.budget = static_cast<BudgetImpl*>(const_cast<void*>(TA::scope(t)));
    w.bytes = TA::bytes(t), w.frame = TA::frame(t), w.frameGen = TA::frameGen(t), w.noMake = TA::noMake(t);
    w.serial = TA::serial(t);
    if (w.token.obstacle == needplan::Obstacle::Frame && !ticketedFrame(w.frame)) return false;  // its frame is gone
    w.fn = std::move(fn);
    // Judged now, against the state now: an event between the refusal and this call is not missed (late registration).
    if (wakes(w)) {
        if (w.budget->root() == frame_.get()) noteCall(frame_.get());
        woke(w);  // a runnable wake
        m_.defer(std::move(w.fn));
        return true;
    }
    if (w.token.obstacle == needplan::Obstacle::Gate) ++gateWaiters_;
    if (w.token.obstacle == needplan::Obstacle::Device) pressDevice({w.budget->root()});
    waiters_.push_back(std::move(w));
    m_.changed();  // a registration is a pass: a stall already judged calls it now
    return true;
}

void DeviceImpl::decide() {
    // Its cost, with G frames whose growth waits and W waiters: G squared (serving the growths and deciding their
    // circles walks the waiting growths against each other), each times a chain's depth, plus W; never the frames or
    // the flights.
    Deferred d;
    // Growths first, then each root's limit (a lowered one's excess to its free), then the recovery, then the waiters
    // (the model's decision pass, tests/room_model.cpp decidePass).
    serveGrowths(d);
    for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) trimToLimit(b);
    needplan::recover(pressureState_);  // completed: its cohort's Device tickets wake (their cohort moved)
    std::vector<const BudgetImpl*> stays;
    for (size_t i = 0; i < waiters_.size();) {
        Waiter& w = waiters_[i];
        if (!wakes(w)) {
            if (w.token.obstacle == needplan::Obstacle::Device) stays.push_back(w.budget->root());
            ++i;
            continue;
        }
        if (w.token.obstacle == needplan::Obstacle::Gate) --gateWaiters_;
        if (w.budget->root() == frame_.get()) noteCall(frame_.get());
        woke(w);  // a runnable wake
        d.push_back(std::move(w.fn));
        waiters_[i] = std::move(waiters_.back());
        waiters_.pop_back();
    }
    // Waiting records not (yet) registered: a frame's device refusal that stays unresolved presses the device as a
    // registered one does (another root's frame ending credits only that root; its idle chunks need the pressure step
    // before an E2 can come).
    if (book_.count())
        for (const auto& [seq, f] : frames_)
            if (pressDue(*f)) stays.push_back(f->budget_->root());
    if (!stays.empty()) pressDevice(stays);
    // Last, in the same hold: the one stall judgement, its callbacks after the growths' and the wakes' (gpu.h, "Room").
    judgeStall(d);
    m_.defer(d);
}

// ---- Frames ---------------------------------------------------------------------------------------------------------

FrameImpl::~FrameImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        // Released with its last handle (no release() call): its waiting ends with it, as release()'s does.
        if (!released_) dev_->ended(*this);
        released_ = true;
        maybeFinish(d);
        assert(finished_ && !wait().growthRegistered && "a frame destroyed unfinished, or on the device's waiting list");
        if (ticketed_) {  // a ticket naming it finds it gone from now (Budget::whenRoom answers false)
            dev_->frames_.erase(seq_);
            dev_->m_.changed();
        }
    }
    dev_->m_.settle(d);
}

void FrameImpl::reserve(uint64_t bytes) {
    reserved_ += bytes;
    countHolding();
}

void FrameImpl::countHolding() {
    const bool holds = !finished_ && (reserved_ || queue_[0].chunk || queue_[1].chunk);
    if (holds != counted_) counted_ = holds, budget_->holdingChanged(holds ? +1 : -1);
}

void FrameImpl::roomChanged() {
    ++gen_;
    if (ticketed_) dev_->m_.changed();  // only a frame a ticket names has a waiter on it
}

void FrameImpl::setWaiting(bool on) {
    if (on == wait().growthRegistered) return;
    dev_->growth(*this, on);  // a growth waits on its chain's room: form S's waiting too
    if (!on) waitForGraph = false, waitPlaces.clear(), roomChanged();  // its growth granted or refused
    // A growth that stops waiting (granted, refused or released) is a marked change: an admission waits behind a
    // waiting growth on its chain (growths first), and is called when the growth leaves the list.
    if (!on) budget_->marked();
    dev_->m_.changed();
}

uint64_t FrameImpl::reserved() const {
    DeviceLock l(dev_->m_);
    return reserved_;
}

uint64_t FrameImpl::held() const {
    DeviceLock l(dev_->m_);
    uint64_t bytes = 0;
    for (const Arena& a : arenas) bytes += a.alloc.bytes;
    return bytes;
}

std::array<QueueShare, 2> FrameImpl::queued() const {
    DeviceLock l(dev_->m_);
    std::array<QueueShare, 2> out;
    for (int i = 0; i < QueueChunk::kKinds; ++i)
        if (const auto& c = queue_[i].chunk)
            out[size_t(i)] = {c->alloc.id, queue_[i].charge, c->bytes, budget_->root()->pool.queue[i].turns[c->turn].stands == c};
    return out;
}

uint64_t FrameImpl::used() const {
    DeviceLock l(dev_->m_);
    return used_;
}

template <class F>
FrameImpl::OwnLoan FrameImpl::ownLoan(F&& without) {
    for (Arena& a : arenas) {
        if (!a.alloc.id || a.alloc.bytes <= a.charge || !without(a)) continue;
        uint64_t freeBytes = 0;
        for (const auto& [offset, len] : a.free) freeBytes += len;
        if (a.held() || freeBytes != a.alloc.bytes) return OwnLoan::LoansEnd;
        dev_->giveChunk(budget_->root(), a.alloc, asked_);
        physical_ -= a.charge;
        a = Arena{};  // its index stays (blocks name arenas by index); nothing is placed in it again
        return OwnLoan::GaveBack;
    }
    return OwnLoan::None;
}

bool FrameImpl::queueLoan(uint64_t chunk, uint64_t extra) const {
    uint64_t beyond = 0;
    for (const Share& s : queue_)
        if (s.alone()) beyond += s.beyond();
    if (!beyond) return false;
    for (const Arena& a : arenas) beyond += a.alloc.bytes - std::min(a.alloc.bytes, a.charge);
    const BudgetImpl* root = budget_->root();
    return BudgetImpl::within(root->pool.held - std::min(root->pool.held, beyond), chunk, root->limit()) && (!extra || budget_->fits(extra));
}

Block* FrameImpl::allocBlock(MemKind kind, uint64_t bytes, std::string& why, uint64_t align, Growth* need,
                             AllocFail* fail, Refusal* answer, bool many) {
    const uint64_t size = alignUp(bytes);
    align = std::max<uint64_t>(align, kAlign);
    // The retry's own refusal: the call's answer unless what makeChunk met outranks it (Composer::own).
    auto failed = [&](AllocFail f, const Refusal& a) -> Block* {
        if (fail) *fail = f;
        assert(DeviceImpl::tlCall && "a placement outside its frame's call");
        if (answer) *answer = Composer::own(*dev_, *DeviceImpl::tlCall, a, this);
        return nullptr;
    };
    reqChunk_ = {};  // none, until the request reaches a new chunk
    const uint64_t border = dev_->facts_.limits.textureBorder;
    if (kind == MemKind::Textures && !many && !(why = dev_->borderRefusal(size)).empty()) return failed(AllocFail::Never, TA::never());
    if (used_ + size > reserved_) {
        // A real local deficit: a grow answers it (a Frame ticket on the frame's room), unless the frame could never
        // hold it (its grow is refused as larger than the budget could ever hold).
        if (!everFits(satAdd(used_, size))) {
            why = DeviceImpl::tooLarge("a reservation of " + std::to_string(satAdd(used_, size)) +
                                           " bytes for the frame's placements" + besideShare(),
                                       budget_, satAdd(satAdd(used_, size), queueCharge()));
            return failed(AllocFail::Never, TA::never());
        }
        why = "the frame has " + std::to_string(reserved_ - used_) + " bytes free and needs " + std::to_string(size) +
              " (grow it: Frame::grow)";
        deficitNeed_ = used_ + size - reserved_;  // what its caller's grow asks its chain for (a stall's obstacle)
        return failed(AllocFail::Reservation, dev_->frameWait(*this));
    }
    auto b = std::make_unique<Block>();
    b->kind = kind, b->bytes = bytes, b->charged = size, b->memId = dev_->nextMemId();
    if (size > 0) {
        // First fit in an arena of the kind (takeFit); else a new arena of the kind, inside the reservation (newChunk).
        int arena = -1;
        uint64_t offset = 0;
        if (takeFit(arenas, kind, size, align, border, arena, offset)) b->arena = arena, b->offset = offset;
        if (b->arena < 0) {
            // Where the frame's arenas already hold the whole reservation (its room is in an arena of another kind, or
            // in free ranges none of which holds the block), the budget is charged what the new chunk adds, so that a
            // frame's arenas are never more than its reservation (the pool's bound rests on it): the record-time
            // charge, the backstop that a growth for the graph (Frame::grow(graph)) makes unneeded. With no room for
            // that, or a growth waiting on the budget, the slot is refused (a Growth or Budget ticket on its root's
            // marks: a sibling's reservation blocks it, not the frame) and its owner grows the frame.
            const uint64_t chunk = newChunk(size, physical_, reserved_);
            const uint64_t extra = physical_ + chunk > reserved_ ? physical_ + chunk - reserved_ : 0;
            // The chunk this request makes, and the key takeChunk's gated entry records for it (DeviceImpl::frameHeld).
            reqChunk_ = {kind, chunk, reqKey_};
            // The frame's reservation once the chunk is placed: what its request needs its chain to hold.
            const uint64_t needs = satAdd(reserved_, extra);
            if (!everFits(needs)) {
                why = DeviceImpl::tooLarge("a new " + std::string(memKindName(kind)) + " arena of " +
                                               std::to_string(chunk) + " bytes for the frame (" +
                                               std::to_string(needs) + " bytes reserved)" + besideShare(),
                                           budget_, satAdd(needs, queueCharge()));
                return failed(AllocFail::Never, TA::never());
            }
            // The frame's own loan as the obstacle at the pool or its credit (the model's ownLoan): the request fits
            // both with the loan not the frame's.
            BudgetImpl* const root = budget_->root();
            auto fitsWithout = [&](const Arena& a) {
                const uint64_t phys = physical_ - a.charge, ch = newChunk(size, phys, reserved_);
                const uint64_t ex = phys + ch > reserved_ ? phys + ch - reserved_ : 0;
                return (!ex || budget_->fits(ex)) &&
                       BudgetImpl::within(root->pool.held - a.alloc.bytes, ch, root->limit());
            };
            // True when it answered: `out` is the block placed anew with the loan given back (or that placement's
            // refusal), or null with LoansEnd.
            auto loanRule = [&](Block*& out) {
                OwnLoan l = ownLoan(fitsWithout);
                if (l == OwnLoan::None && queueLoan(chunk, extra)) l = OwnLoan::LoansEnd;
                if (l == OwnLoan::None) return false;
                if (l == OwnLoan::GaveBack) {
                    out = allocBlock(kind, bytes, why, align, need, fail, answer, many);  // decided anew, without it
                } else {
                    why = loansEndText();
                    out = failed(AllocFail::Loans, TA::ownEvent(Refusal::Action::LoansEnd));
                }
                return true;
            };
            if (extra) {
                const bool waits = dev_->heldBehindGrowths(budget_, nullptr, true);
                Block* anew = nullptr;
                if (!waits && !budget_->fits(extra) && loanRule(anew)) return anew;
                if (waits || !budget_->fits(extra)) {
                    why = "the frame's arenas hold its whole reservation and a new " + std::string(memKindName(kind)) +
                          " arena of " + std::to_string(size) + " bytes does not fit budget '" + budget_->name() +
                          "' (grow it: Frame::grow)";
                    return failed(AllocFail::Credit,
                                  dev_->roomWait(waits ? needplan::Obstacle::Growth : needplan::Obstacle::Budget,
                                                 budget_, needs));
                }
            }
            Arena ar;
            DeviceImpl::Took took;
            took.frame = this, took.needs = needs;
            if (!dev_->takeChunk(budget_->root(), kind, chunk, ar.alloc, need, took)) {
                if (need && *need) return nullptr;  // made outside the lock, then the caller retries
                Block* anew = nullptr;
                // The frame's own loan as the obstacle only at a plain wait at the bound: a batch scheduled for this
                // request is its room, which it waits for (the model's), not a reason to give back or end the frame.
                if (took.fail == AllocFail::Bound && !took.batched && loanRule(anew)) return anew;
                Refusal a;
                switch (took.fail) {
                    case AllocFail::Bound:
                        why = "the frame pool is at its bound (" + std::to_string(root->limit()) + " bytes) with no chunk of " +
                              memKindName(kind) + " that holds " + std::to_string(chunk) + " bytes" +
                              (took.batched ? ": " + std::to_string(took.shortfall) +
                                                  " idle bytes sent to their free for this request"
                                            : std::string(": physical memory, which no growth answers"));
                        a = dev_->roomWait(needplan::Obstacle::Bound, budget_, needs);
                        break;
                    case AllocFail::Gate:
                        why = "the device is under memory pressure and another call is making memory: " +
                              std::to_string(chunk) + " bytes of " + memKindName(kind) +
                              " wait for the gate (physical memory, which no growth answers)";
                        a = dev_->gateWait(budget_, needs);
                        break;
                    case AllocFail::Standing: {  // a retry with nothing the gate reads moved since its refusal
                        bool redecide = false;
                        a = dev_->standingRefusal(budget_, needs, this, &redecide);
                        // Its own unblocked loan given back: the whole request decided again, from its arenas on (the
                        // model's), so a request the room given back serves is served now.
                        if (redecide) return allocBlock(kind, bytes, why, align, need, fail, answer, many);
                        if (a.action() == Refusal::Action::LoansEnd) {
                            took.fail = AllocFail::Loans;
                            why = loansEndText();
                            break;
                        }
                        why = a.never() ? DeviceImpl::deviceFinal("a new " + std::string(memKindName(kind)) +
                                                                  " chunk of " + std::to_string(chunk) + " bytes was")
                                        : "the device refused this request's last attempt under memory pressure and "
                                          "nothing it waits on has moved since: " +
                                              std::to_string(chunk) + " bytes of " + memKindName(kind) +
                                              " (physical memory, which no growth answers)";
                        break;
                    }
                    default: {  // the device, here or at this call's makeChunk; or a lowered limit there
                        DeviceImpl::Call* call = DeviceImpl::tlCall;
                        const bool cut = call && call->met == DeviceImpl::Call::Met::Cut;
                        why = cut ? "the frame pool's limit (" + std::to_string(root->limit()) +
                                        " bytes) was lowered below what it holds before a new " +
                                        memKindName(kind) + " chunk of " + std::to_string(chunk) + " bytes was made"
                                  : "the device refused " + std::to_string(chunk) + " bytes of " + memKindName(kind) +
                                        ": physical memory, which no growth answers";
                        // Its own maker's refusal is answered here (never Never itself); the call's (at makeChunk, or
                        // within its maker's span) by its exit, once the call has left (Composer::exit).
                        if (took.ownMaker) a = dev_->deviceWait(took.entry, took.at, budget_, needs, this);
                        break;
                    }
                }
                return failed(took.fail, a);
            }
            if (extra) budget_->charge(extra), reserve(extra);
            if (chunk > size) ar.free[size] = chunk - size;  // the block takes the chunk's head
            ar.charge = chunk;
            physical_ += chunk;
            arenas.push_back(std::move(ar));
            b->arena = int(arenas.size() - 1), b->offset = 0;
        }
        const Allocation& al = arenas[size_t(b->arena)].alloc;
        b->buffer = al.buffer, b->address = al.address + b->offset, b->cpu = al.cpu ? al.cpu + b->offset : nullptr;
        b->start = b->offset;
        // The chunk's buffer goes on past this block and hides its end. No room or budget is asked again: the mode is a
        // test's, and its memory is beside what the frame accounts for (gpu.h, DeviceOptions::guard).
        if (Allocation own; dev_->opts_.guard && kind != MemKind::Textures) {
            if (dev_->allocateGuarded(kind, bytes, own)) {
                b->buffer = own.buffer, b->address = own.address, b->cpu = own.cpu, b->start = 0;
                guarded.push_back({b->arena, own});
            } else {
                dev_->countUnscoped(layerIncident(LayerRule::BackendRefused, "guard: no memory for a buffer of " + std::to_string(bytes) +
                                                                         " bytes of its own: a " + memKindName(kind) +
                                                                         " slot or region is not guarded"));
            }
        }
    }
    used_ += size;
    blocks.push_back(std::move(b));
    return blocks.back().get();
}

void FrameImpl::unhold(Block* b, bool own) {
    if (--b->holders > 0) {
        // A recording lets go of a stream region. The frame may hold it alone now, and one that a waiting graph
        // outgrows is then room in that graph's dry run (placeAt).
        if (waitForGraph && b->kind == MemKind::Stream) dev_->m_.changed();
        return;
    }
    if (b->queue) {  // none of the frame's memory: only the chunk's image has one user fewer
        for (const Block::Image& i : b->images) dev_->queueImageDone(*b->queue, b->offset + i.offset, i.texture);
        blocks.erase(std::find_if(blocks.begin(), blocks.end(), [&](const auto& x) { return x.get() == b; }));
        return;
    }
    if (!own) roomChanged();  // a usable block returned to the frame (not a recording's own unwind)
    // Nothing was recorded against an unwound placement: its own buffer (the guard's) goes now, or an owner that records
    // into one frame again and again while it waits for room would gather them.
    if (own)
        if (auto it = std::ranges::find(guarded, b->buffer, [](const auto& g) { return g.second.buffer; });
            it != guarded.end()) {
            dev_->retire({it->second});
            guarded.erase(it);
        }
    // Kept placed where it sits, for a later frame's slot of its place and description (a chunk's images go when the
    // reclaim step frees the chunk).
    for (const Block::Image& i : b->images)
        dev_->keepImage(b->arena >= 0 ? arenas[size_t(b->arena)].alloc.id : 0, b->offset + i.offset, i.desc, i.texture);
    if (b->arena >= 0) giveRange(arenas[size_t(b->arena)], b->offset, b->charged);
    used_ -= b->charged;
    if (waitForGraph) dev_->m_.changed();  // its growth for a graph is served at its figure now (serveGrowths)
    if (b->kind == MemKind::Stream) {
        auto it = streams.find(b->key);
        if (it != streams.end() && it->second == b) streams.erase(it);
    }
    blocks.erase(std::find_if(blocks.begin(), blocks.end(), [&](const auto& x) { return x.get() == b; }));
}

void FrameImpl::maybeFinish(Deferred& d) {
    if (!released_ || finished_ || liveRecordings > 0) return;
    finished_ = true;
    roomChanged();  // closed: a Frame ticket's retry answers never
    if (inFlight) {
        inFlight = false;
        if (--dev_->framesInFlight_ == 0 && dev_->idleLocked()) dev_->becameIdle();
    }
    for (auto& [key, k] : kept) unhold(k.block);
    kept.clear();
    std::vector<Block*> current;
    for (auto& [key, b] : streams) current.push_back(b);
    for (Block* b : current) unhold(b);
    // A held chunk is not the pool's yet: it stays charged to this frame's budget until its last hold goes, counted
    // as memory held on the budget (the growth circle's tallies), which its drop gives back (ReadbackHoldImpl). Each
    // keeps its own arena's charge, the whole chunk (holdReadback topped it up), whichever drop comes first.
    uint64_t stillHeld = 0;
    for (Arena& a : arenas) {
        if (a.held()) {
            a.hold->frame = nullptr;
            a.hold->budget = budget_;
            for (auto& [arena, own] : guarded)
                if (arena == int(&a - arenas.data())) a.hold->guarded.push_back(std::exchange(own, {}));
            a.hold->charged = std::min(a.charge, reserved_ - stillHeld);
            stillHeld += a.hold->charged;
            budget_->holdingChanged(+1);
            continue;
        }
        if (a.hold) a.hold->frame = nullptr;  // dropped already: nothing holds it
        dev_->giveChunk(budget_->root(), a.alloc, asked_);
    }
    for (const auto& [arena, own] : guarded) dev_->retire({own});
    guarded.clear();
    arenas.clear();
    physical_ = 0;
    bool surfaceBack = false;
    for (auto& s : surfaces)
        if (s->state_ == SurfaceState::Held || s->state_ == SurfaceState::Finished) {
            s->state_ = SurfaceState::Free;
            s->frame = nullptr;
            s->finisher = {};
            surfaceBack = true;
        }
    surfaces.clear();
    // A surface back to Free is a marked change whether or not bytes are credited below (a frame of surfaces only
    // reserves none): decide() answers whoever waits for it, on any root. It is no memory: a Device ticket (its
    // credits) is not answered by it.
    if (surfaceBack) dev_->surfacesFreed();
    if (wait().growthRegistered) {
        setWaiting(false);
        // Moved, never copied: a copy of what it captured would be destroyed here, under the lock.
        if (waitDone) d.push_back([done = std::move(waitDone)] { done(false, "the frame was released"); });
        waitDone = nullptr;
    }
    for (int i = 0; i < QueueChunk::kKinds; ++i) dev_->dropShare(*this, i);
    budget_->credit(reserved_ - stillHeld);
    reserved_ = 0;
    countHolding();  // it leaves the device's tallies at its finish
    dev_->m_.changed();  // decide() serves the growths and decides the circles as the hold ends
}

Frame::StreamAnswer FrameImpl::stream(uint32_t key, uint64_t bytes) {
    RoleScope role_(Role::Recording);
    DeviceImpl::ClaimScope call(dev_);
    StreamAnswer out;
    for (int attempt = 0;; ++attempt) {
        Growth need;
        out = streamOnce(key, bytes, attempt < DeviceImpl::kGrowthRetries ? &need : nullptr);
        if (!need) break;
        // Refused (the device, or a lowered limit): the retry reports it (DeviceImpl::Call), making nothing again.
        if (!dev_->makeChunk(need)) attempt = DeviceImpl::kGrowthRetries - 1;
    }
    // The call's exit (one hold): what it made and did not use goes idle, it leaves as a maker, and its one answer is
    // composed now that it has left (Composer::exit). Every refusal of a stream region is for memory.
    const CallAnswer a = call.finish(!out.bytes.empty(), out.refused, true);
    if (a.composed()) out.refused = a.refused();
    return out;
}

Frame::StreamAnswer FrameImpl::streamOnce(uint32_t key, uint64_t bytes, Growth* need) {
    DeviceLock l(dev_->m_);
    StreamAnswer out;
    if (released_) {
        out.refused = TA::never();
        return out;
    }
    // A call: it ends the refusal the frame waits on (a refusal in this hold restarts it); a registered growth waits on
    // until it is served or refused, whatever the frame asks meanwhile.
    const FrameCall fc(*dev_, this);
    if (DeviceImpl::tlCall) DeviceImpl::tlCall->facts.attempt(fc.sample());
    // A limit lowered below the pool undid this call's make (makeChunk): nothing is placed again; the call's exit
    // answers the cut (Composer::exit).
    if (DeviceImpl::Call* call = DeviceImpl::tlCall; call && call->met == DeviceImpl::Call::Met::Cut) return out;
    reqKey_ = {key, bytes, nullptr};  // a stream region: its key and exact bytes
    auto it = streams.find(key);
    Block* cur = it == streams.end() ? nullptr : it->second;
    // The current region when it is large enough; else a new one. A region no recording holds moves (it is
    // returned); one a recording holds stays where it is for that recording.
    if (cur && cur->bytes >= bytes) {
        out.bytes = {cur->cpu, cur->bytes};
        return out;
    }
    std::string why;
    AllocFail fail = AllocFail::None;
    Block* b = allocBlock(MemKind::Stream, bytes, why, kAlign, need, &fail, &out.refused);
    if (!b) return out;
    b->key = key;
    hold(b);  // the frame's hold on its current region
    if (cur) {
        streams.erase(key);
        unhold(cur);
    }
    streams[key] = b;
    // Live recordings whose Stream slot of this key waits for a region bind to this one.
    for (auto& r : liveOfFrame()) {
        for (uint32_t s = 0; s < r->slots.size(); ++s) {
            SlotBind& sb = r->slots[s];
            const SlotDecl& sd = r->graph->slots[s];
            if (!r->pendingAt(s) || sd.key != key || sd.bytes > b->bytes) continue;
            sb.block = b;
            hold(b);
            sb.memId = b->memId, sb.buffer = b->buffer, sb.address = b->address, sb.cpu = b->cpu, sb.offset = b->start;
            r->setPending(s, false);  // after the binding: a pass that reads the flag clear reads the binding
        }
    }
    out.bytes = {b->cpu, b->bytes};
    return out;
}

Grow FrameImpl::grow(uint32_t key, uint64_t bytes, std::function<void(bool, const std::string&)> done) {
    RoleScope role_(Role::Recording);
    Deferred d;
    Grow result = Grow::Refused;
    {
        DeviceLock l(dev_->m_);
        if (!released_) {
            const FrameCall fc(*dev_, this);  // a second growth is refused while one waits
            if (!wait().growthRegistered) result = growLocked(key, charges::growth(bytes), {}, done, d);
        }
    }
    runAll(d);
    return result;
}

uint64_t FrameImpl::shortfall(const PassGraph& graph) const {
    RoleScope role_(Role::Recording);
    DeviceLock l(dev_->m_);
    if (released_) return 0;
    return shortfallOf(dev_->placesOf(graph, *this));
}

Grow FrameImpl::grow(const PassGraph& graph, std::function<void(bool, const std::string&)> done) {
    RoleScope role_(Role::Recording);
    Deferred d;
    Grow result = Grow::Refused;
    {
        DeviceLock l(dev_->m_);
        std::string denied;  // record's to name: it refuses the graph, so no growth for it is charged or waits
        dev_->deniedSlot(graph, denied);
        if (!released_ && denied.empty()) {
            const FrameCall fc(*dev_, this);
            std::vector<Place> places = dev_->placesOf(graph, *this);
            // As the backend places it, a texture can be larger than its bytes: record's to name too (allocBlock).
            if (std::ranges::any_of(places, [&](const Place& p) {
                    return p.kind == MemKind::Textures && !p.many && !dev_->borderRefusal(alignUpSat(p.bytes)).empty();
                }))
                return Grow::Refused;
            const uint64_t size = shortfallOf(places);
            // None short: granted at once, nothing charged, a growth waiting on the budget not overtaken (nothing is
            // taken from it) and the frame's own waiting growth left as it is. Else refused while the frame's growth
            // waits, as the byte form is.
            if (!size) result = Grow::Granted;
            else if (!wait().growthRegistered) result = growLocked(kWholeFrame, size, std::move(places), done, d);
        }
    }
    runAll(d);
    return result;
}

Grow FrameImpl::growLocked(uint32_t key, uint64_t size, std::vector<Place> places,
                           std::function<void(bool, const std::string&)>& done, Deferred& d) {
    if (!everFits(satAdd(reserved_, size))) {
        refuseStreams(key, "a growth of " + std::to_string(size) + " bytes" + besideShare() + " is larger than budget '" +
                               budget_->name() + "' could ever hold",
                      d);
        roomChanged();  // refused: its Frame ticket's retry answers
        return Grow::Refused;
    }
    // A new grow registers behind any registered growth on a chain meeting its own (growths first).
    const bool olderWaits = dev_->heldBehindGrowths(budget_, nullptr, true);
    if (!olderWaits && budget_->fits(size)) {
        budget_->charge(size);
        reserve(size);
        roomChanged();  // granted
        return Grow::Granted;
    }
    // A refusal by the circle rule also refuses the stream slots that wait for it. The frame is held weakly: a frame
    // whose handles all go is released, which refuses the growth (and a frame gone has no recordings left to refuse
    // streams of). The callback is built first, its caller's moved in (no copy), and only then is the growth
    // registered: a throw leaves no growth registered, no callback lost, nothing counted (WaitBook::growth commits its
    // list entry before the record and the count).
    std::weak_ptr<FrameImpl> weak = shared_from_this();
    auto body = [weak, key, done = std::move(done)](bool granted, const std::string& why) {
        if (auto self = granted ? nullptr : weak.lock()) {
            Deferred dd;
            {
                DeviceLock ll(self->dev_->m_);
                self->refuseStreams(key, "growth refused: " + why, dd);
            }
            runAll(dd);
        }
        if (done) done(granted, why);
    };
    std::function<void(bool, const std::string&)> callback(std::move(body));  // may allocate: before registering
    setWaiting(true);
    waitBytes = size, waitKey = key;
    waitForGraph = !places.empty(), waitPlaces = std::move(places);
    waitDone.swap(callback);  // cannot throw
    // decide() serves it, or refuses it by the circle rule, as this hold ends (I17).
    return Grow::Waiting;
}

FrameImpl::PlaceTrial FrameImpl::placeAt(const std::vector<Place>& places, uint64_t reservedAt) const {
    std::vector<Arena> sim = arenas;  // a copy: the dry run takes its ranges from the copy's free lists
    const uint64_t border = dev_->facts_.limits.textureBorder;
    uint64_t physical = physical_, used = used_, most = used_;
    PlaceTrial t;
    for (const Place& p : places) {
        const uint64_t size = alignUpSat(p.bytes);
        if (size == 0) continue;
        const Block* moved = nullptr;  // the region a stream slot outgrew
        if (p.region) {
            const auto it = streams.find(p.key);
            if (it != streams.end() && it->second->bytes >= p.bytes) continue;  // bound where it is (Frame::stream)
            if (it != streams.end()) moved = it->second;
        }
        used = satAdd(used, size), most = std::max(most, used);
        // It returns once the new one is placed, where no recording holds it.
        const auto returned = [&] {
            if (!moved || moved->holders > 1) return;
            used -= moved->charged;
            if (moved->arena >= 0) giveRange(sim[size_t(moved->arena)], moved->offset, moved->charged);
        };
        int arena = -1;
        uint64_t offset = 0;
        if (takeFit(sim, p.kind, size, std::max<uint64_t>(p.align, kAlign), border, arena, offset)) {
            returned();
            continue;
        }
        const uint64_t chunk = newChunk(size, physical, reservedAt);
        // A block given its size where its size class is larger would take the class at a reservation of this much.
        if (chunk == size && framepool::placedSize(size) > size)
            t.next = std::min(t.next, satAdd(physical, framepool::placedSize(size)));
        Arena ar;
        ar.alloc.kind = p.kind;
        if (chunk > size) ar.free[size] = chunk - size;  // the block takes the chunk's head
        physical = satAdd(physical, chunk);
        sim.push_back(std::move(ar));
        returned();
    }
    t.top = std::max(physical, most);
    return t;
}

uint64_t FrameImpl::shortfallOf(const std::vector<Place>& places) const {
    // The least reservation R at which placement needs no more than R, less reserved_. Placement depends on R only
    // through newChunk's choices, and a trial at R names the next threshold T above R (the least reservation at which a
    // block it gave its size would take its size class): every reservation in [R, T) makes the same choices, so places
    // identically and needs the same N. If N <= R, R is the least (every smaller one was ruled out below). Else no
    // reservation in [R, min(T, N)) places, and the walk steps to min(T, N): it skips no reservation that places, so it
    // returns the least one. A larger figure may be needed by a lower one and not by itself, since a larger early chunk
    // can hold later slots; a walk that rose by what each trial needed would stop past the least.
    //
    // The walk's bound is the cap, the reservation at which every new chunk takes its size class: it places (each of
    // its choices holds there), so the least is at most the cap and the walk stops on reaching it. No count of slots
    // bounds it: a chunk that takes its size class moves the thresholds of the chunks after it, so one slot can cross a
    // threshold again. It ends: each step raises R strictly (T and N are both above R), never past the cap, and only to
    // a threshold or a trial's need, of which there are finitely many below the cap (sums of the slots' sizes and size
    // classes).
    const uint64_t cap = std::max(placeAt(places, UINT64_MAX).top, reserved_);
    uint64_t r = reserved_;
    while (r < cap) {
        const PlaceTrial t = placeAt(places, r);
        if (t.top <= r) break;
        r = std::min({t.next, t.top, cap});
    }
    return r - reserved_;
}

std::vector<std::shared_ptr<RecordingImpl>> FrameImpl::liveOfFrame() {
    std::vector<std::shared_ptr<RecordingImpl>> out;  // by id: the map's order
    inst.walkVisits.fetch_add(recs_.size(), std::memory_order_relaxed);
    for (auto& [id, w] : recs_)
        if (auto r = w.lock(); r && r->live()) out.push_back(r);
    return out;
}

void DeviceImpl::forgetLive(RecordingImpl& r) {
    live_.erase(r.id_);
    if (r.frame && r.frame->dev_ == this) r.frame->recs_.erase(r.id_);
}

void FrameImpl::refuseStreams(uint32_t key, const std::string& why, Deferred& d) {
    if (key == kWholeFrame) return;  // a growth for the frame as a whole names no slot
    for (auto& r : liveOfFrame())
        for (uint32_t s = 0; s < r->slots.size(); ++s)
            if (r->pendingAt(s) && r->graph->slots[s].key == key) {
                r->refuseMemory("stream slot " + r->slotName(s) + " (key " + std::to_string(key) + "): " + why, d);
                break;
            }
}

void FrameImpl::release() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        if (released_) return;
        released_ = true;
        dev_->ended(*this);  // its end ends its waiting
        roomChanged();  // released: a Frame ticket's retry answers never
        dev_->m_.changed();  // a released frame no longer closes a circle
        // Its growth for a graph is refused now, not served while its recordings finish: record() refuses a released
        // frame, so no grant could be used. Moved, never copied: a copy of what it captured would be destroyed here.
        if (wait().growthRegistered && waitForGraph) {
            setWaiting(false);
            if (waitDone) d.push_back([done = std::move(waitDone)] { done(false, "the frame was released"); });
            waitDone = nullptr;
        }
        maybeFinish(d);
    }
    runAll(d);
}

void DeviceImpl::serveGrowths(Deferred& d) {
    // Oldest frame first: a waiting growth that fits is granted; one that does not blocks the younger ones on a chain
    // meeting its own, which may not overtake it (growth order: served and refused growths have left WaitBook::growths, so an
    // older growth still registered there is one this pass did not serve).
    if (book_.growths().empty()) return;
    std::vector<FrameImpl*> waiters;  // in admission order; a grant takes one off the list below
    forWaiting([&](FrameImpl* w) { waiters.push_back(w); });
    for (FrameImpl* f : waiters) {
        // A growth for a graph is served at the figure its dry run gives under this hold: the frame's own placements
        // may have moved since it began to wait (a recording done returns its slots). None short: granted, nothing
        // charged.
        if (f->waitForGraph) {
            f->waitBytes = f->shortfallOf(f->waitPlaces);
            if (!f->waitBytes) {
                f->setWaiting(false);
                if (f->waitDone) d.push_back([done = std::move(f->waitDone)] { done(true, ""); });
                f->waitDone = nullptr;
                continue;
            }
        }
        // Larger than its budget could ever hold (a limit lowered since it began to wait): refused, as grow refuses one
        // at once.
        if (!f->everFits(satAdd(f->reserved_, f->waitBytes))) {
            f->setWaiting(false);
            std::string why = "a growth of " + std::to_string(f->waitBytes) + " bytes" + f->besideShare() + " is larger than budget '" +
                              f->budget_->name() + "' could ever hold";
            if (f->waitDone) d.push_back([done = std::move(f->waitDone), why = std::move(why)] { done(false, why); });
            f->waitDone = nullptr;
            continue;
        }
        if (heldBehindGrowths(nullptr, f, false) || !f->budget_->fits(f->waitBytes)) continue;
        f->budget_->charge(f->waitBytes);
        f->reserve(f->waitBytes);
        f->setWaiting(false);
        if (f->waitDone) d.push_back([done = std::move(f->waitDone)] { done(true, ""); });
        f->waitDone = nullptr;
    }
}

// ---- Resident ranges ------------------------------------------------------------------------------------------------

RangeImpl::~RangeImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        dev_->letGo(alloc, index_, budget_->root(), charged);
        budget_->credit(charged);
    }
    dev_->m_.settle(d);
}

RangeState RangeImpl::state() const {
    DeviceLock l(dev_->m_);
    return state_;
}

std::string RangeImpl::refusal() const {
    DeviceLock l(dev_->m_);
    return refusal_;
}

Refusal RangeImpl::refused() const {
    DeviceLock l(dev_->m_);
    return state_ == RangeState::Refused ? refused_ : Refusal{};
}

TableIndex RangeImpl::index() const {
    DeviceLock l(dev_->m_);
    return texture_ && state_ == RangeState::Published ? index_ : kNoTableIndex;
}

uint64_t RangeImpl::handle() const { return texture_ && alloc.texture ? dev_->backend_->textureHandle(alloc.texture, false) : 0; }

bool RangeImpl::publish() {
    DeviceLock l(dev_->m_);
    if (state_ != RangeState::Allocated || committing) return false;
    state_ = RangeState::Published;
    return true;
}

void RangeImpl::retire() {
    DeviceLock l(dev_->m_);
    retired = true;
    if (state_ != RangeState::Refused) state_ = RangeState::Retired;
    ++dev_->retirements_;
}

StagedImpl::~StagedImpl() {
    RoleScope role_(Role::Committing);
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        if (alloc.id) {
            dev_->giveStaging(alloc);  // never committed: back to the staging pool
            dev_->resident_->credit(charged);
        }
    }
    dev_->m_.settle(d);
}

// On the caller's thread: the copy is recorded into a command buffer of its own here, outside the device's lock, and
// the next submission attaches it ahead of every segment (NX3). The range is Uploading once the copy is queued: a
// reader that pins it then is behind it.
bool StagedImpl::commit() {
    RoleScope role_(Role::Committing);
    Allocation staging;
    UploadRec up;
    bool transfer = false;
    {
        DeviceLock l(dev_->m_);
        if (!alloc.id) return false;
        if (range_->state_ != RangeState::Allocated || range_->committing) {
            // Another writer won (a commit, publish() or retire()): this copy is given up now, its staging back to the
            // pool and its charge to the budget.
            dev_->giveStaging(std::exchange(alloc, {}));
            dev_->resident_->credit(std::exchange(charged, 0));
            return false;
        }
        range_->committing = true;  // the one writer until it is queued or given up
        staging = alloc;
        alloc = {};  // a second commit finds nothing to commit
        up.range = range_->alloc.id, up.offset = 0, up.bytes = range_->bytes_, up.label = range_->label_;
        up.staging = staging, up.target = range_->alloc;
        up.texture = range_->texture_, up.desc = range_->desc_;
        transfer = dev_->opts_.transferQueue && dev_->facts_.transferQueue && dev_->api_ == Api::Vulkan;
    }
    dev_->parkAt(DeviceImpl::ParkPoint::Commit);  // testing: a commit held while it records outside the lock
    // Retired while it recorded: the copy is given up, its staging back to the pool and its charge to the budget.
    const auto givenUp = [&] {
        range_->committing = false;
        if (!range_->retired) return false;
        dev_->giveStaging(staging);
        dev_->resident_->credit(charged);
        charged = 0;
        return true;
    };
    std::shared_ptr<NativeUpload> native;
    if (!transfer) {
        std::vector<Command> lowered(1);
        lowered[0].kind = Command::Upload;
        lowered[0].pass = 0;
        lowerUploadBatch(lowered, dev_->api_, dev_->opts_.sync, dev_->opts_.mutation,
                         up.target.kind == MemKind::ResidentIndex);
        native = dev_->backend_->recordUpload(up, lowered);
    }
    if (transfer) {
        // At once, on the transfer queue: a submission of its own, made here.
        std::shared_ptr<SubmissionRec> rec;
        Deferred d;
        SubmitGate::In in(dev_->submits_);
        std::unique_lock<SubmitMutex> order = submitters(dev_->submitM_);
        bool gone = false;
        {
            DeviceLockInto l(dev_->m_, d);
            gone = givenUp();
            if (!gone) {
                range_->state_ = RangeState::Uploading;
                rec = std::make_shared<SubmissionRec>();
                rec->queue = 1;
                SubmissionState& s = dev_->newSubmission(rec);
                dev_->queuedUploads_.push_back({range_, staging, charged, up, nullptr});
                dev_->headUploads(*rec, s, rec->serial);
                dev_->lastTransfer_ = rec->serial;
                dev_->transferIndex_ |= up.target.kind == MemKind::ResidentIndex;
                charged = 0;
            }
        }
        if (!gone) dev_->handToBackend(rec);
        order.unlock();
        in.leave();
        runAll(d);
        return !gone;
    }
    {
        DeviceLock l(dev_->m_);
        if (!givenUp()) {
            range_->state_ = RangeState::Uploading;
            dev_->queuedUploads_.push_back({range_, staging, charged, up, std::move(native)});
            charged = 0;
            return true;
        }
    }
    native.reset();  // the given-up copy's command buffer, with no lock held
    return false;
}

// ---- Products -------------------------------------------------------------------------------------------------------

// The components of one call: where each is to lie, and the memory the call makes for them. It holds what it takes from
// `place` on, and gives it back with `undo`, unless `publish` has handed it on.
struct DeviceImpl::Placing {
    struct Part {
        MemKind kind = MemKind::Product;
        bool texture = false, structure = false, apart = false;
        TextureDesc desc;
        uint64_t bytes = 0, align = kAlign;  // as it is placed beside others
        uint64_t own = 0;                    // in memory of its own: the exact size under guard, or where the device has no more
        OwnedAlloc::How how = OwnedAlloc::How::None;
        int fresh = -1;       // of `Placing::fresh`: the memory made for it; else `chunk` is there already
        Allocation chunk;
        uint64_t offset = 0;
        uint64_t image = 0;   // its texture: found with the chunk, or made by this call
        bool ahead = false;   // `chunk` was kept as made ahead (Device::makeAhead)
    };
    struct Fresh {
        Arena arena;  // its kind and bytes, then what was made; of a shared chunk, the shares left
        bool shared = false, apart = false;
        uint64_t counts = 0;  // what the root counts for it
        bool made = false;
    };
    BudgetImpl* root = nullptr;  // from `place` on
    std::vector<Part> parts;
    std::vector<Fresh> fresh;

    // `c` as the device places it. With no lock held: the backend may ask the driver.
    void add(DeviceImpl& d, const ComponentDesc& c) {
        Part p;
        p.structure = c.kind == SlotKind::Structure;
        p.apart = d.opts_.guard || !d.opts_.poolProducts;
        if (c.kind == SlotKind::Texture) {
            p.texture = true, p.desc = c.texture, p.kind = MemKind::ProductTextures;
            const uint64_t least = textureBytes(c.texture);
            if (least && d.ownTextureRefusal(c.texture).empty()) {
                const TextureFootprint f = d.backend_->footprint(c.texture);
                p.bytes = alignUp(std::max(f.bytes, least)), p.align = std::max<uint64_t>(f.align, kAlign);
                p.own = p.bytes;
                p.apart |= f.apart || !d.borderRefusal(p.bytes).empty();
            }
        } else {
            p.bytes = alignUp(c.bytes);
            const uint64_t most = d.facts_.limits.maxSlotBytes;
            p.own = d.opts_.guard || (most && p.bytes > most) ? c.bytes : p.bytes;
        }
        parts.push_back(p);
    }
    bool drives() const {  // whether it asks the driver for anything
        return !fresh.empty() || std::ranges::any_of(parts, [](const Part& p) { return p.texture && !p.image && !p.apart; });
    }
};

// A product's call as a maker (gpu.h, "Room"), from its reservation on. It leaves by `leave`, or, by an exception, undone.
struct DeviceImpl::ProductCall {
    DeviceImpl* d;
    Placing& placing;
    BudgetImpl* b = nullptr;
    uint64_t charge = 0;
    MakerEntry entry{};
    bool active = false;
    // Under the lock, refused or undone: what it took goes back, and its reservation, a marked change and no credit.
    void leave(needplan::Exit x) {
        active = false;
        if (x == needplan::Exit::Refused) d->notePressure();
        const uint64_t spec = d->undo(b->root(), placing);
        b->root()->products.charged -= charge;
        b->rollBack(charge);
        d->leaveMaker(entry, x, spec);
    }
    ~ProductCall() {
        if (!active) return;
        Deferred dd;
        {
            DeviceLock l(d->m_);
            leave(needplan::Exit::Undone);
        }
        d->m_.settle(dd);
    }
};

OwnedAlloc::~OwnedAlloc() {
    Deferred d;
    {
        DeviceLock l(dev->m_);
        if (how != How::None) {
            dev->letGoProduct(*this);
            budget->root()->products.charged -= charged;
            budget->credit(charged);
        }
    }
    dev->m_.settle(d);
}

ProductImpl::~ProductImpl() {
    DeviceLock l(dev_->m_);
    mem.clear();  // no recording binds it (each holds the product): its memory goes now, and its charge
}

ProductState ProductImpl::state() const {
    DeviceLock l(dev_->m_);
    return state_;
}

std::string ProductImpl::refusal() const {
    DeviceLock l(dev_->m_);
    return refusal_;
}

Location ProductImpl::location(size_t i) const {
    DeviceLock l(dev_->m_);
    return i < mem.size() ? Location{mem[i]->a.buffer, mem[i]->offset} : Location{};
}

void ProductImpl::renew(size_t i, uint64_t bytes, std::shared_ptr<OwnedAlloc> fresh) {
    mem[i] = std::move(fresh);
    memIds[i] = dev_->nextMemId();
    comps_[i].bytes = bytes;
    // New memory: nothing wrote it and nothing reads it.
    writes[i] = {};
    readerStages[i] = 0;
    abandoned[i] = {};
    poisoned[i] = false;
}

Refusal ProductImpl::resize(size_t i, uint64_t bytes, Lineage retryOf) {
    // Reserved under the lock, made outside it, published under it (the threading model), as a maker (gpu.h, "Room").
    // Meanwhile the product is marked resizing (a second resize waits on the root's marks, which this one's exit moves
    // whatever way it leaves) and its component is unchanged; what changed in between (a recording that bound it, or
    // began producing it) is read again before the new memory is published.
    uint64_t now = 0;
    bool wasHeld = false;
    DeviceImpl::AtCommit at;
    DeviceImpl::Placing placing;
    if (i < comps_.size() && comps_[i].kind != SlotKind::Texture)  // neither changes in a product's life
        placing.add(*dev_, ComponentDesc{comps_[i].kind, bytes, {}, {}});
    struct Call : DeviceImpl::ProductCall {  // an exceptional exit ends the resizing too
        ProductImpl* p;
        ~Call() {
            if (!active) return;
            Deferred d;
            {
                DeviceLock l(p->dev_->m_);
                p->resizing_ = false;
                leave(needplan::Exit::Undone);
            }
            p->dev_->m_.settle(d);
        }
    } call{{dev_, placing}, this};
    DeviceImpl::LineageScope lineage(retryOf, fixedShape(LineageOp::Resize,
        std::array<uint64_t, 3>{reinterpret_cast<uintptr_t>(this), i, bytes}));
    lineage.at(budget_);
    {
        DeviceLock l(dev_->m_);
        if (i >= comps_.size() || comps_[i].kind == SlotKind::Texture || bytes == 0) return TA::never();
        if (state_ == ProductState::Complete || state_ == ProductState::Refused) return TA::never();
        if (state_ == ProductState::Producing) return TA::ownEvent(Refusal::Action::ProducerSettles);
        now = alignUp(bytes);
        // Larger than the budget can ever hold is final whatever else is in flight (not a wait a second resize's exit
        // would call at once).
        if (!budget_->everFits(now)) return TA::never();
        if (resizing_) return dev_->roomWait(needplan::Obstacle::Budget, budget_, now);
        // The old generation is retired without waiting: freed and credited now unless a recording binds it, else when
        // the last recording binding it releases what it holds, which is after every list of it that may name the
        // memory has ended or been discarded and every segment of it that ran has completed (gpu.h, Recording). Held,
        // it stays charged, so the new generation needs room of its own; unheld, room for the difference (all copies
        // of `mem` are made and dropped under the lock, so the count is exact).
        const uint64_t old = alignUp(comps_[i].bytes);
        const uint64_t diff = now > old ? now - old : 0;
        wasHeld = mem[i].use_count() > 1;
        const uint64_t need = wasHeld ? now : diff;
        if (need && !budget_->fits(need)) {
            // Room once the old memory is unbound, which credits nothing (the product still holds it): the caller's
            // own event, not a room ticket's.
            if (wasHeld && budget_->fits(diff)) return TA::ownEvent(Refusal::Action::LastUnbind);
            return dev_->roomWait(needplan::Obstacle::Budget, budget_, now);
        }
        auto fresh = std::make_shared<OwnedAlloc>(dev_);
        BudgetImpl* const root = budget_->root();
        dev_->place(root, placing);
        if (!placing.drives()) {  // no driver call, no maker
            dev_->publish(root, placing, {&fresh, 1});
            fresh->budget = budget_, fresh->charged = now;
            renew(i, bytes, std::move(fresh));
            root->products.charged += now;
            budget_->charge(now);  // after the old memory's credit, so that the bound never sees both
            return {};
        }
        if (!dev_->gateAvailable()) return dev_->undo(root, placing), dev_->gateWait(budget_, now);
        if (dev_->presentedHeld()) {
            dev_->undo(root, placing);
            std::string why;
            return dev_->standingForValue(budget_, now, why, "product '" + label_ + "''s resize");
        }
        root->products.charged += now;
        budget_->charge(now);  // reserved; the old generation's charge goes with it (OwnedAlloc)
        resizing_ = true;
        call.b = budget_, call.charge = now, call.entry = dev_->enterMaker(budget_, false), call.active = true;
        at = dev_->atCommit(budget_);
    }
    const bool ok = dev_->make(placing);
    DeviceLock l(dev_->m_);
    resizing_ = false;
    const bool held = mem[i].use_count() > 1;
    if (!ok) {
        call.leave(needplan::Exit::Refused);  // the reservation back: a marked change (a second resize's wait)
        return dev_->deviceAnswer(call.entry, at, budget_, now, 0, nullptr);
    }
    // No longer a resize that holds: a producer began (or the product completed), or a recording bound the old
    // generation and the budget cannot hold both.
    const bool producerBegan = state_ != ProductState::Failed && state_ != ProductState::Empty;
    if (producerBegan || (held && !wasHeld && !budget_->fits(0))) {
        call.leave(needplan::Exit::Undone);
        if (!producerBegan) return TA::ownEvent(Refusal::Action::LastUnbind);
        return state_ == ProductState::Producing ? TA::ownEvent(Refusal::Action::ProducerSettles) : TA::never();
    }
    auto fresh = std::make_shared<OwnedAlloc>(dev_);  // a throw here: `call` undoes the make and the reservation
    dev_->publish(budget_->root(), placing, {&fresh, 1});
    call.active = false;
    fresh->budget = budget_, fresh->charged = now;
    renew(i, bytes, std::move(fresh));
    budget_->marked();  // its exit marks the root: a second resize waiting on it is called
    dev_->leaveMaker(call.entry, needplan::Exit::Published, 0);
    return {};
}

Refusal ProductImpl::refused() const {
    DeviceLock l(dev_->m_);
    return state_ == ProductState::Refused ? refused_ : Refusal{};
}

// ---- Surfaces -------------------------------------------------------------------------------------------------------

SurfaceImpl::~SurfaceImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        for (const Allocation& a : allocs) dev_->freeAlloc(a);
        dev_->surface_->credit(charged);
        // Its entry, unless its memory has been imported again since its last reference went.
        if (auto it = dev_->imports_.find(importKey); it != dev_->imports_.end() && it->second.expired())
            dev_->imports_.erase(it);
    }
    dev_->m_.settle(d);
}

SurfaceState SurfaceImpl::state() const {
    DeviceLock l(dev_->m_);
    return state_;
}

Serial SurfaceImpl::finishedBy() const {
    DeviceLock l(dev_->m_);
    return state_ == SurfaceState::Finished ? finishSerial : 0;
}

bool SurfaceImpl::give() {
    DeviceLock l(dev_->m_);
    if (state_ != SurfaceState::Finished || !finisher || finishSerial > dev_->delivered_) return false;
    if (finisher.verdict() != Verdict::Good) return false;
    state_ = SurfaceState::ConsumerHeld;
    if (frame) {
        auto& v = frame->surfaces;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const auto& p) { return p.get() == this; }), v.end());
    }
    frame = nullptr;
    finisher = {};
    return true;
}

bool SurfaceImpl::released() {
    DeviceLock l(dev_->m_);
    if (state_ != SurfaceState::ConsumerHeld) return false;
    state_ = SurfaceState::Free;
    // An admission on any root may wait for this surface: decide() answers it (no memory came back: no credits).
    dev_->surfacesFreed();
    return true;
}

// ---- Recordings -----------------------------------------------------------------------------------------------------

bool RecordingImpl::settled(uint32_t segment) const {
    DeviceLock l(dev->m_);
    return segment < ledger->verdict.size() && ledger->verdict[segment] != Verdict::Pending;
}

RecordingState RecordingImpl::state() const { return state_.load(std::memory_order_acquire); }

void RecordingImpl::refuseOnRecorder(std::string why, bool counted, LayerRule rule, RefusalKind kind) {
    Deferred d;
    {
        DeviceLock l(dev->m_);
        // Whether this refusal's own answer recorded its frame's wait, in this hold: a waiting answer, or a stall's
        // AHolderEnds, which records the wait told (placementAnswer). Only this call's composer sets it, to the
        // serial that record was issued, never an earlier refusal of the recording (`refused_` keeps that one), so the
        // rollback below takes back this record alone.
        uint64_t recorded = 0;  // its serial (WaitRecord); 0: none
        if (state() != RecordingState::Refused && refusalKind_ == RefusalKind::None) {
            refusalKind_ = kind;
            // The device refused memory no fresh make asked for (a pass's attachment view): a Device ticket.
            if (kind == RefusalKind::Physical && frame && live()) {
                const uint64_t before = dev->refusalSerial_;
                CallAnswer a = Composer::passOpen(*dev, *this, std::move(why));
                refused_ = a.refused(), refusalShortfall_ = a.shortfall();
                // The serial its answer's record was issued, if it recorded one (a wait, or AHolderEnds told).
                if ((refused_.waits() || refused_.action() == Refusal::Action::AHolderEnds) &&
                    dev->refusalSerial_ != before)
                    recorded = dev->refusalSerial_;
                why = a.takeWhy();
            }
        }
        // The recording's stop allocates (its settlement, its completion's snapshot). Should it throw once the pass's
        // answer has recorded the frame's wait, that wait goes with the answer that is not given, as placementAnswer's
        // own judgement does: a call of the frame ends the refusal it waits on, its told flag with it (FrameCall).
        try {
            if (counted) refuse(std::move(why), d, rule);
            else refuseMemory(std::move(why), d);
        } catch (...) {
            if (recorded) dev->withdraw(*frame, recorded);  // that record alone, if the frame still waits on it
            throw;
        }
    }
    runAll(d);
}

std::string RecordingImpl::refusal() const {
    DeviceLock l(dev->m_);
    return refusal_;
}

Refusal RecordingImpl::refused() const {
    if (!dev) return TA::never();  // never a recording of a device (cannot be handed out)
    DeviceLock l(dev->m_);
    if (state() != RecordingState::Refused) return {};
    // A memory refusal's answer; any other refusal (a rule broken, a product refused, a stream's growth refused, a
    // stop) is final for this recording.
    return refused_ ? refused_ : TA::never();
}

RefusalKind RecordingImpl::refusalKind() const {
    DeviceLock l(dev->m_);
    if (state() != RecordingState::Refused) return RefusalKind::None;
    return refusalKind_ != RefusalKind::None ? refusalKind_ : RefusalKind::Other;
}

uint64_t RecordingImpl::refusalShortfall() const {
    DeviceLock l(dev->m_);
    return state() == RecordingState::Refused && refusalKind_ == RefusalKind::Placement ? refusalShortfall_ : 0;
}

void RecordingImpl::countIncident(Incident e) {
    e.scope = IncidentScope::Recording;
    e.recording = id_;
    e.serials.clear(), e.pendingNext = false;
    pendingIncidents.push_back(dev->countIncident(std::move(e)));
}

Incident layerIncident(LayerRule rule, const std::string& what) {
    Incident e;
    e.source = IncidentSource::Interface, e.domain = IncidentDomain::Layer;
    e.code = int64_t(rule), e.codeName = layerRuleName(rule);
    e.text = what;
    return e;
}

void RecordingImpl::countError(LayerRule rule, const std::string& what) { countIncident(layerIncident(rule, what)); }

void RecordingImpl::refuse(std::string why, Deferred& d, LayerRule rule) {
    if (!live()) return;
    countError(rule, why);
    stop(RecordingState::Refused, std::move(why), d);
}

void RecordingImpl::refuseMemory(std::string why, Deferred& d) {
    if (!live()) return;
    stop(RecordingState::Refused, std::move(why), d);
}

int32_t RecordingImpl::lastSubmitted() const { return int32_t(submittedCount) - 1; }

void RecordingImpl::stop(RecordingState st, std::string why, Deferred& d, bool done) {
    state_ = st;
    ledger->stoppedAt = int32_t(submittedCount);
    if (refusal_.empty()) refusal_ = std::move(why);
    // What it had not submitted never runs: its products fail, its kept slots go, its surfaces are not given.
    if (submittedCount < segs.size()) dev->settleBad(*this, submittedCount);
    if (done) maybeDone(d);
}

void RecordingImpl::releaseHeld(Deferred& d) {
    if (!releasePending.load(std::memory_order_seq_cst) || listsRecording.load(std::memory_order_seq_cst) > 0) return;
    if (!releasePending.exchange(false, std::memory_order_seq_cst)) return;
    // Release what it held: its slots' memory (kept slots stay with the frame, which holds them too), its surfaces,
    // its pins, its hold on stream regions.
    for (uint32_t s = 0; s < slots.size(); ++s) {
        SlotBind& sb = slots[s];
        if (sb.block) {
            // Its memory goes back to the frame, which may reuse it, or keeps it for a later graph, which may write it
            // or let it go: no view of it remains here either way, so readback() gives nothing from now (gpu.h).
            sb.cpu = nullptr;
            frame->unhold(sb.block);
        }
        sb.block = nullptr;
        if (sb.surface && sb.surface->state_ == SurfaceState::Bound && sb.surface->finisher.ledger == ledger)
            sb.surface->state_ = SurfaceState::Held, sb.surface->finisher = {};
        // Its products and surfaces too: a product its owner dropped returns to its budget now, not when this
        // recording's last handle goes.
        // The CPU view goes; the GPU-side binding stays as it was, since a recording thread still inside a pass of a
        // recording stopped under it may read it (nothing it records runs).
        if (sb.product || sb.surface) sb.cpu = nullptr;
        sb.product.reset();
        sb.mem.reset();
        sb.surface.reset();
    }
    // Taken under the leaf and let go after it: a range's last handle takes the device's lock as it goes, which no
    // leaf may be held under.
    std::vector<std::shared_ptr<RangeImpl>> gonePins, goneUploading;
    std::vector<std::shared_ptr<GroupImpl>> goneGroups;
    {
        TimedLock<LeafMutex> l(pinM_);
        gonePins.swap(pins);
        goneUploading.swap(uploadingPins);
        goneGroups.swap(groups);
        indexPins.clear();
        buildPins.clear();
    }
    gonePins.clear();
    goneUploading.clear();
    goneGroups.clear();
#if PALLADION_GPU_PIPELINE_GUARD
    for (auto& li : lists_)
        if (li) releasePipelineUses(li->guardUses), li->guardLast = nullptr;
#endif
    if (counted) {
        counted = false;
        --frame->liveRecordings;
        frame->maybeFinish(d);
    }
}

void RecordingImpl::maybeDone(Deferred& d) {
    if (doneFired) return;
    const bool over = state_ == RecordingState::Refused || state_ == RecordingState::Dropped ||
                      state_ == RecordingState::Submitted;
    if (!over || settledCount < submittedCount) return;
    doneFired = true;
    if (state_ == RecordingState::Submitted) state_ = RecordingState::Done;
    releasePending.store(true, std::memory_order_seq_cst);
    releaseHeld(d);
    Completion c;
    c.serial = lastSerial;
    c.outcome = Outcome::Completed;
    // The recording's worst (gpu.h, Recording::onDone): Failed over Invalidated over Completed; a rejected segment,
    // Completed on the device, is as a Failed one.
    for (size_t i = 0; i < segs.size(); ++i)
        if (ledger->serial[i] && ledger->verdict[i] == Verdict::Bad) {
            const Outcome o = segs[i].outcome == Outcome::Completed ? Outcome::Failed : segs[i].outcome;
            if (o == Outcome::Failed || c.outcome == Outcome::Completed) c.outcome = o;
        }
    if (state_ == RecordingState::Refused || state_ == RecordingState::Dropped) c.outcome = Outcome::Failed;
    c.incidents = std::move(pendingIncidents);
    pendingIncidents.clear();
    c.what = refusal_;
    doneCompletion = c;
    dev->forgetLive(*this);
    if (doneHook) {
        // Moved, never copied, into the deferred call: no copy of its captures is destroyed here, under the lock.
        d.push_back([fn = std::move(doneHook), c] { fn(c); });
        doneHook = nullptr;
    }
    dev->cv_.notify_all();
}

// Why range `r`, found in state `st`, cannot be pinned, or "".
std::string RecordingImpl::unpinnable(const RangeImpl* r, RangeState st) {
    if (r && !r->retired && (st == RangeState::Uploading || st == RangeState::Published)) return {};
    std::string why = "range '" + (r ? r->label_ : std::string("?")) + "' cannot be pinned: ";
    if (r && st == RangeState::Refused) why += r->refusal_;
    else if (r && st == RangeState::Failed) why += "its upload failed";
    else if (r && r->retired) why += "it is retired";
    else why += "it is neither uploading nor published";
    return why;
}

// On any thread, without the device's lock: a range's state and retirement are atomic, and its memory and table entry
// are fixed once it is allocated. A range published between the read and the push is waited on by a submission that
// needs no wait; one retired after it stays pinned, as a pin made a moment earlier would.
Pin RecordingImpl::pin(const std::shared_ptr<ResidentRange>& range) {
    Pin p;
    auto r = std::static_pointer_cast<RangeImpl>(range);
    if (!live()) return p;
    if (r && r->dev_ != dev) {
        refuseOnRecorder("range '" + r->label_ + "' cannot be pinned: it is another device's", false);
        return p;
    }
    const RangeState st = r ? r->state_.load() : RangeState::Refused;
    if (const std::string why = unpinnable(r.get(), st); !why.empty()) {
        refuseOnRecorder(why, false);
        return p;
    }
    dev->parkAt(DeviceImpl::ParkPoint::Pin);  // testing: a pin held between its checks and its record
    {
        // Live again under the leaf: a recording stopped meanwhile (a drop) has released its pins (releaseHeld, under
        // this leaf) and never drains again, so a pin recorded after would hold the range for good.
        TimedLock<LeafMutex> l(pinM_);
        if (!live()) return p;
        pins.push_back(r);
        if (st == RangeState::Uploading) uploadingPins.push_back(r);
        if (r->usage_ == ResidentUsage::Index) indexPins.emplace(r->alloc.buffer, r.get());
        if (dev->facts_.rays.enabled && !r->texture_) buildPins.emplace(r->alloc.buffer, r.get());
    }
    p.address = r->alloc.address;
    p.location = {r->alloc.buffer, 0};
    if (r->usage_ == ResidentUsage::Index || (dev->facts_.rays.enabled && !r->texture_)) p.owner = owner_;
    if (r->texture_) {
        p.index = r->index_;
        p.handle = dev->backend_->textureHandle(r->alloc.texture, false);
    }
    return p;
}

std::span<const uint64_t> RecordingImpl::pin(const std::shared_ptr<ResidentGroup>& group) {
    auto g = std::static_pointer_cast<GroupImpl>(group);
    if (!live()) return {};
    if (!g || g->dev_ != dev) {
        refuseOnRecorder(g ? "a group of ranges cannot be pinned: it is another device's" : "no group of ranges to pin", false);
        return {};
    }
    std::vector<std::shared_ptr<RangeImpl>> uploading;
    // Read before the ranges are: one retired while they are read makes the count another, and the next pin reads them all
    // again. A count read after them would keep a range pinned for good that went meanwhile.
    const uint64_t count = dev->retirements_.load();
    if (g->published.load() != count) {
        for (const auto& r : g->ranges) {
            const RangeState st = r->state_.load();
            if (const std::string why = unpinnable(r.get(), st); !why.empty()) {
                refuseOnRecorder(why, false);
                return {};
            }
            if (st == RangeState::Uploading) uploading.push_back(r);
        }
        dev->parkAt(DeviceImpl::ParkPoint::GroupCheck);  // testing: its ranges read, that answer not yet kept
        if (uploading.empty())  // an uploading one can fail with no retirement: asked again each time until it is over
            for (uint64_t was = g->published.load(); was < count && !g->published.compare_exchange_weak(was, count);) {}
    }
    dev->parkAt(DeviceImpl::ParkPoint::Pin);
    {
        TimedLock<LeafMutex> l(pinM_);  // live again under it, as for one range
        if (!live()) return {};
        if (std::find(groups.begin(), groups.end(), g) == groups.end()) groups.push_back(g);
        uploadingPins.insert(uploadingPins.end(), uploading.begin(), uploading.end());
    }
    return g->addresses;
}

// A replaced hook's target is destroyed after the lock is let go: what its captures release may call into the layer.
void RecordingImpl::onSegment(std::function<void(SegmentEvent&)> fn) {
    std::function<void(SegmentEvent&)> replaced;
    {
        DeviceLock l(dev->m_);
        replaced = std::exchange(segmentHook, std::move(fn));
    }
}

void RecordingImpl::onDone(std::function<void(const Completion&)> fn) {
    std::function<void(const Completion&)> replaced;
    DeviceUniqueLock l(dev->m_);
    if (!doneFired) {
        replaced = std::exchange(doneHook, std::move(fn));
        l.unlock();
        return;
    }
    // Its `what` is the recording's refusal() as it stands now: record's exit composes a refused recording's report
    // after the refusal fired its completion (Composer::exit), so the snapshot taken then may be the retry's.
    Completion c = doneCompletion;
    c.what = refusal_;
    l.unlock();
    callOut(fn, c);
}

std::span<const std::byte> RecordingImpl::readback(uint32_t slot) const {
    DeviceLock l(dev->m_);
    return readbackLocked(slot);
}

// The hold's drop (its destructor): from any thread, as a range's release (RangeImpl's destructor).
class ReadbackHoldImpl final : public ReadbackHold {
public:
    ReadbackHoldImpl(DeviceImpl* d, std::shared_ptr<ChunkHold> h, std::span<const std::byte> b, uint32_t slot,
                     BudgetImpl* budget)
        : dev_(d), hold_(std::move(h)), bytes_(b), slot_(slot), budget_(budget), chunk_(hold_->id),
          chunkCharge_(hold_->alloc.bytes) {}
    ~ReadbackHoldImpl() override;
    std::span<const std::byte> bytes() const override { return bytes_; }
    uint32_t slot() const override { return slot_; }
    uint64_t chunkCharge() const override { return chunkCharge_; }
    uint64_t chunk() const override { return chunk_; }

private:
    DeviceImpl* dev_;
    std::shared_ptr<ChunkHold> hold_;
    std::span<const std::byte> bytes_;
    uint32_t slot_;
    BudgetImpl* budget_;  // its frame's: the scopes the hold is counted in (a budget lives as long as its device)
    // Fixed at the grant (gpu.h, ReadbackHold): the chunk's id and its whole bytes, which holdReadback has made the
    // arena's charge before it grants, and which the frame's finish keeps charged for it (ChunkHold::charged).
    uint64_t chunk_;
    uint64_t chunkCharge_;
};

Recording::ReadbackAnswer RecordingImpl::holdReadback(uint32_t slot) {
    ReadbackAnswer out;
    out.refused = TA::never();  // not a readback slot readable here, a slot its frame keeps, or its frame finished
    if (!dev) return out;
    DeviceLock l(dev->m_);
    FrameCall fc(*dev, frame.get());  // its frame's call, whatever it answers
    const std::span<const std::byte> b = readbackLocked(slot);
    if (b.empty()) return out;
    // A slot its frame keeps: a later graph of the frame may write it (gpu.h, Recording::holdReadback).
    if (graph->slots[slot].kept) return out;
    const Block* blk = slots[slot].block;
    if (!blk || blk->arena < 0 || !frame || frame->finished_) return out;
    Arena& a = frame->arenas[size_t(blk->arena)];
    // The whole chunk is charged while it is held: a chunk larger than the frame's charge for it (served at the pool's
    // bound) is charged the rest now, or not held when the budget has no room for it, or a growth waits on its chain.
    if (a.charge < a.alloc.bytes) {
        const uint64_t rest = a.alloc.bytes - a.charge;
        const bool waits = dev->heldBehindGrowths(frame->budget_, nullptr, true);
        // Not waited for: the bytes are readable only inside this hook (readbackLocked), so the caller copies or
        // consumes them there, or ends the frame (gpu.h, Refusal::Action::ReadsInHook). No ticket.
        if (waits || !frame->budget_->fits(rest)) {
            frame->reqChunk_ = {};  // its credit alone: no fresh chunk
            // In a scope stalled with the frame counted: a holder must end (AHolderEnds); else not waitable.
            const Refusal r = dev->placementAnswer(
                dev->roomWait(waits ? needplan::Obstacle::Growth : needplan::Obstacle::Budget, frame->budget_,
                              satAdd(frame->reserved_, rest)),
                fc.sample());
            if (r.state() == Refusal::State::OwnEvent) {
                out.refused = r;
                return out;
            }
            fc.noWait(TA::serial(r.ticket()));  // consumed: the caller reads in its hook (not a wait)
            out.refused = TA::ownEvent(Refusal::Action::ReadsInHook);
            return out;
        }
        frame->budget_->charge(rest);
        frame->reserve(rest);
        frame->physical_ += rest;
        a.charge = a.alloc.bytes;
    }
    if (!a.hold) {
        a.hold = std::make_shared<ChunkHold>();
        a.hold->alloc = a.alloc;
        a.hold->frame = frame.get();
    }
    ++a.hold->holds;
    ++dev->readbackHolds_;  // a stall's other holder while it lives, in the scopes its frame is charged through
    frame->budget_->holdsChangedLocked(1);
    out.hold = std::make_unique<ReadbackHoldImpl>(dev, a.hold, b, slot, frame->budget_);
    out.refused = {};
    return out;
}

ReadbackHoldImpl::~ReadbackHoldImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        --dev_->readbackHolds_;
        budget_->holdsChangedLocked(-1);
        dev_->m_.changed();  // a holder dropped: a pass judges the stall
        // The last drop of a chunk whose frame has finished: the chunk goes to its pool and its charge to the budget,
        // a real return (its waiters are answered as this hold ends, on this thread). While the frame lives, the
        // chunk is the frame's again.
        if (--hold_->holds == 0 && !hold_->frame && hold_->budget) {
            BudgetImpl* b = hold_->budget;
            dev_->giveChunk(b->root(), hold_->alloc, FramePool::Asked{});
            for (const Allocation& own : hold_->guarded) dev_->retire({own});
            hold_->guarded.clear();
            b->holdingChanged(-1);
            b->credit(hold_->charged);
            hold_->budget = nullptr, hold_->charged = 0;
        } else if (hold_->holds == 0 && hold_->frame) {
            // The chunk takes placements again: the frame's room changed (a Frame ticket), and its growth for a graph
            // is served at its figure now.
            hold_->frame->roomChanged();
            if (hold_->frame->waitForGraph) dev_->m_.changed();
        }
    }
    dev_->m_.settle(d);
}

std::span<const std::byte> RecordingImpl::readbackLocked(uint32_t slot) const {
    if (slot >= slots.size() || !derived || !derived->invalid.empty()) return {};
    const SlotDecl& sd = graph->slots[slot];
    if (sd.own != Ownership::FrameLocal || sd.kind != SlotKind::Bytes || sd.memory != Memory::Readback) return {};
    const SlotBind& sb = slots[slot];
    if (!sb.cpu) return {};
    // Only inside the onSegment hook of the segment that holds its last write, on the thread running it (gpu.h): a
    // later segment's hook may run after a carried write of the slot by another graph, and between hooks or on another
    // thread nothing orders the read against such a write. Every earlier segment that wrote it completed Good, and the
    // last one has completed and is not yet judged.
    const SlotFacts& f = derived->slots[slot];
    if (f.lastWriteSegment < 0) return {};
    if (tlInHook.rec != static_cast<const void*>(this) || int32_t(tlInHook.seg) != f.lastWriteSegment) return {};
    for (uint32_t s : f.segments) {
        if (int32_t(s) > f.lastWriteSegment) break;
        const SegState& st = segs[s];
        const bool judging = int32_t(s) == f.lastWriteSegment && st.inHook && st.outcome == Outcome::Completed;
        if (!judging && ledger->verdict[s] != Verdict::Good) return {};
    }
    if (sb.carriedFrom && sb.carriedFrom.verdict() != Verdict::Good) return {};
    return {sb.cpu, sd.bytes};
}

std::optional<uint64_t> RecordingImpl::timestamp(uint32_t pass) const {
    DeviceLock l(dev->m_);
    if (pass >= timestamps.size() || !timestamps[pass]) return std::nullopt;
    if (timestamps[pass] == kTimestampNotYet) timestamps[pass] = dev->backend_->timestamp({timestampSerial[pass], id_, pass});
    if (!timestamps[pass]) return std::nullopt;
    return timestamps[pass];
}

// Nothing in flight holds it (a submission holds its recordings until delivered): a recording whose last handle goes
// before it is over is dropped, so its frame's memory and the frame itself are not held forever.
RecordingImpl::~RecordingImpl() {
    if (!dev) return;
    // Its lists' native recordings end before anything they reference is released (a list not submitted never runs).
    for (auto& l : lists_)
        if (l) l->discardNative();
    Deferred d;
    {
        DeviceLock l(dev->m_);
        listsRecording.store(0, std::memory_order_seq_cst);  // its lists go with it: none is recorded any more
        if (live()) stop(RecordingState::Dropped, "its last handle was released before it was over", d);
        else maybeDone(d);
        releaseHeld(d);
        --dev->recordingsAlive_;
    }
    dev->m_.settle(d);
}

void RecordingImpl::callerReleased() {
    if (!dev) return;
    // As the destructor does: the lists' native recordings end before anything they reference is released, outside the
    // device's lock. Nothing else touches them now: the caller's handles are all gone, so no thread may use a List of
    // this recording (gpu.h: its lists go with its last handle) or submit it (a SegmentRef holds a handle); a submitted
    // list's native recording has moved to its submission, which holds it.
    for (auto& l : lists_)
        if (l) l->discardNative();
    Deferred d;
    {
        DeviceLock l(dev->m_);
        listsRecording.store(0, std::memory_order_seq_cst);  // no list of it is recorded any more
        if (live()) stop(RecordingState::Dropped, "its last handle was released before it was over", d);
        releaseHeld(d);
    }
    dev->m_.settle(d);
}

void RecordingImpl::drop() {
    Deferred d;
    {
        DeviceLock l(dev->m_);
        if (!live()) return;
        stop(RecordingState::Dropped, "dropped by its owner", d);
    }
    runAll(d);
}

// ---- Passes ---------------------------------------------------------------------------------------------------------

// A pass's calls take no lock: the recording's graph and bindings are fixed once a pass can open, and one list (with
// its open pass) is used by one thread at a time. What an open pass names of its slots, while its recording is live:
// after a stop, nothing (gpu.h, PassEncoder).
uint64_t PassImpl::address(uint32_t use) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    if (!open || !r.live() || !isUse(use, "address") || (pd.flags & kPassNoAddress)) return 0;
    const uint32_t slot = r.graph->uses[pd.firstUse + use].slot;
    if (r.graph->slots[slot].kind != SlotKind::Bytes) return 0;
    return r.slots[slot].address;
}

std::span<std::byte> PassImpl::stream(uint32_t use) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    if (!open || !r.live() || !isUse(use, "stream")) return {};
    const uint32_t slot = r.graph->uses[pd.firstUse + use].slot;
    const SlotDecl& sd = r.graph->slots[slot];
    std::byte* cpu = r.slots[slot].cpu;
    if (!sd.recorded || !cpu) return {};
    return {cpu, sd.bytes};
}

uint64_t PassImpl::handle(uint32_t use) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    if (!open || !r.live() || !isUse(use, "handle")) return 0;
    const UseDecl& u = r.graph->uses[pd.firstUse + use];
    if (r.graph->slots[u.slot].kind == SlotKind::Structure) {
        if (pd.kind != PassKind::Compute || !list->nat) return 0;
        const SlotView v = view(use);
        (void)takeRefusal();
        const uint64_t h = list->nat->structureHandle({v, 0, v.bytes, true});
        settleBuild("handle");
        return h;
    }
    if (r.graph->slots[u.slot].kind != SlotKind::Texture) return 0;
    const SlotBind& sb = r.slots[u.slot];
    return sb.texture ? r.dev->backend_->textureHandle(sb.texture, u.access != Access::Read) : 0;
}

SlotView PassImpl::view(uint32_t use) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    SlotView v;
    if (use >= pd.useCount) return v;
    const uint32_t slot = r.graph->uses[pd.firstUse + use].slot;
    const SlotDecl& sd = r.graph->slots[slot];
    const SlotBind& sb = r.slots[slot];
    if (sd.kind == SlotKind::Texture) {
        v.texture = sb.texture;
        v.desc = sd.texture;
    } else {
        v.buffer = sb.buffer, v.offset = sb.offset, v.address = sb.address, v.bytes = sd.bytes;
    }
    return v;
}

void* PassImpl::native() {
    if (!open || !list->rec->live()) return nullptr;
    return list->nat ? list->nat->native() : nullptr;
}

Location PassImpl::location(uint32_t use) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    if (!open || !r.live() || !isUse(use, "location") || (pd.flags & kPassNoAddress)) return {};
    const SlotBind& sb = r.slots[r.graph->uses[pd.firstUse + use].slot];
    return {sb.buffer, sb.offset};
}

bool PassImpl::check(Pipeline* p, uint32_t pushBytes, std::optional<uint32_t> indirectUse, const char* call,
                     const uint32_t* groups) {
    RecordingImpl& r = *list->rec;
    // A recording that stopped records nothing more: its refusal (or the failure that stopped it) was counted once.
    // What the pass's list binds stays until the list finishes (releaseHeld), so a stop between here and the backend's
    // call frees nothing it reads.
    if (!r.live()) return false;
    std::string why;
    const PassDecl& pd = r.graph->passes[pass];
    if (!open) why = "the pass is not open";
    else if (!p) why = "no pipeline";
    else if (pushBytes > kPushBytes) why = "a pushed block of " + std::to_string(pushBytes) + " bytes (at most 128)";
    else if (p->pushBytes() != kPushBytesUnknown && pushBytes != p->pushBytes())
        why = "a pushed block of " + std::to_string(pushBytes) + " bytes to pipeline '" + p->label() + "', whose entry " +
              (p->pushBytes() ? "reads one of " + std::to_string(p->pushBytes()) + " (its padded size)"
                              : std::string("reads none (push 0 bytes)"));
    else if (p->tileShape().samples && std::string_view(call) != "tile")
        why = "pipeline '" + p->label() + "' is a tile kernel's, which PassEncoder::tile alone runs";
    else if (indirectUse && *indirectUse >= pd.useCount)
        why = "its arguments' use " + std::to_string(*indirectUse) + " is not one of the pass's " + std::to_string(pd.useCount);
    else if (indirectUse && !(r.graph->uses[pd.firstUse + *indirectUse].stages & kStageIndirect))
        why = "its arguments' use is not declared at kStageIndirect";
    for (int i = 0; why.empty() && groups && i < 3; ++i)
        if (groups[i] > r.dev->facts_.limits.maxDispatch[i])
            why = std::to_string(groups[i]) + " groups in dimension " + std::to_string(i) + ", past the device's " +
                  std::to_string(r.dev->facts_.limits.maxDispatch[i]) + " (DeviceFacts::limits.maxDispatch)";
    if (why.empty()) {
#if PALLADION_GPU_PIPELINE_GUARD
        list->noteUse(p);
#endif
        return true;
    }
    r.refuseOnRecorder(std::string(call) + ": pass " + r.passName(pass) + ": " + why, true);
    return false;
}

bool PassImpl::pointers(const Pipeline& p, const void* push, uint32_t pushBytes, const char* call) {
    for (const PushPointer& f : p.pushPointers()) {
        const bool ends = f.offset + sizeof(uint64_t) > pushBytes;
        uint64_t v = 0;
        if (!ends) std::memcpy(&v, static_cast<const std::byte*>(push) + f.offset, sizeof v);
        if (v) continue;  // a pointer
        RecordingImpl& r = *list->rec;
        std::string why = std::string(call) + ": pass " + r.passName(pass) + ": pipeline '" + p.label() + "'";
        why += ends ? ": a push of " + std::to_string(pushBytes) + " bytes ends before pointer " + f.name
                    : " is pushed a null pointer in " + f.name;
        why += ", at byte " + std::to_string(f.offset) + ", which its entry reads";
        r.refuseOnRecorder(std::move(why), true);
        return false;
    }
    return true;
}

bool PassImpl::isUse(uint32_t use, const char* call) const {
    RecordingImpl& r = *list->rec;
    const uint32_t n = r.graph->passes[pass].useCount;
    if (use < n) return true;
    std::string why = std::string(call) + ": pass " + r.passName(pass) + ": use " + std::to_string(use) + " is not one of the pass's " +
                      std::to_string(n);
    r.refuseOnRecorder(std::move(why), true);
    return false;
}

// The bump helper's declarations (gpu.h, the bump helper). Checked here what a declaration alone shows, a guarded
// pool's whole check among it; an unguarded pool's load at each dispatch (bumpLoad).
void PassImpl::bump(const BumpPool& b) {
    RoleScope role_(Role::Recording);
    RecordingImpl& r = *list->rec;
    if (!r.live()) return;  // a stopped recording records nothing more (its stop was counted once)
    std::string why;
    {
        TimedLock<LeafMutex> l(r.bumpM_);
        const PassDecl& pd = r.graph->passes[pass];
        const bool guarded = b.form == BumpForm::Guarded;
        const UseDecl* u = b.use < pd.useCount ? &r.graph->uses[pd.firstUse + b.use] : nullptr;
        if (!open) why = "the pass is not open";
        else if (!u) why = "use " + std::to_string(b.use) + " is not one of the pass's";
        else if (r.graph->slots[u->slot].kind != SlotKind::Bytes) why = "the pool's header is not in a Bytes slot";
        else if (u->access != Access::ReadWrite) why = "the pool's use is not ReadWrite (a kernel bumps its header)";
        else if (const uint64_t bytes = r.graph->slots[u->slot].bytes;
                 b.offset % 4 || b.offset > bytes || bytes - b.offset < sizeof(BumpCounterWords))
            why = "the header (16 bytes at offset " + std::to_string(b.offset) + ") does not lie in its slot, aligned";
        else if (b.maxRequest == 0) why = "a largest request of 0 words";
        else if (!guarded && pd.kind == PassKind::Native)
            why = "an unguarded pool in a Native pass, whose dispatches the layer cannot count";
        else if (!guarded && u->stages != kStageCompute)
            why = "an unguarded pool whose use is not at kStageCompute alone: a rasterised stage's invocations are the "
                  "rasteriser's and no recording call knows them, so it bumps by the guarded form";
        else if (!guarded && r.graph->slots[u->slot].carried)
            why = "an unguarded pool in carried slot " + r.slotName(u->slot) + ": its use counter is what an earlier "
                  "recording left, whose load this one cannot count; a pool bumped across recordings bumps by the "
                  "guarded form (or takes a fresh header in a slot that is not carried)";
        else if (guarded && (uint64_t(1) << 32) - b.capacity <= kBumpInFlight * b.maxRequest)
            why = "a guarded pool of capacity " + std::to_string(b.capacity) + " whose largest request (" +
                  std::to_string(b.maxRequest) + ") x the invocations in flight (kBumpInFlight, 2^24) reaches 2^32 "
                  "with it";
        if (why.empty()) {
            auto [it, fresh] = r.bumpPools.try_emplace({u->slot, b.offset});
            RecordingImpl::BumpState& st = it->second;
            if (fresh) st.capacity = b.capacity, st.form = b.form;
            else if (st.capacity != b.capacity || st.form != b.form)
                why = "the pool was declared with another capacity or form earlier in the recording";
        }
        if (why.empty() && !guarded) {
            pools.push_back(b);  // its dispatches are counted (bumpLoad)
            // Its header written whole before it: by a fill or copy already recorded, else judged at submit, when
            // every earlier pass is (an earlier list may be recorded after this one).
            if (!r.headerWritten(pass, u->slot, b.offset)) r.openHeaders.push_back({pass, u->slot, b.offset});
        }
    }
    if (!why.empty()) r.refuseOnRecorder("bump: pass " + r.passName(pass) + ": " + why, true, LayerRule::Bump);
}

// The load a dispatch adds to each unguarded pool its pass declared: its threads (a direct dispatch's groups x threads
// per group; an indirect one's declared maximum) x the pool's largest request. Refuses the recording, naming the pass
// and the pool, when a pool's capacity plus its load reaches 2^32: its use counter could wrap.
bool PassImpl::bumpLoad(Pipeline& p, const uint32_t* groups, const char* call) {
    if (pools.empty()) return true;
    RecordingImpl& r = *list->rec;
    std::string refusal;
    {
        TimedLock<LeafMutex> l(r.bumpM_);
        const PassDecl& pd = r.graph->passes[pass];
        for (const BumpPool& b : pools) {
            const uint32_t slot = r.graph->uses[pd.firstUse + b.use].slot;
            RecordingImpl::BumpState& st = r.bumpPools[{slot, b.offset}];
            const std::string pool = "the pool in slot " + r.slotName(slot) + " at offset " + std::to_string(b.offset);
            std::string why;
            // Products saturate at 2^33, past anything the check accepts, so none overflows.
            constexpr uint64_t kCap = uint64_t(1) << 33;
            const auto mul = [](uint64_t a, uint64_t c) -> uint64_t { return a && c && a > kCap / c ? kCap : a * c; };
            uint64_t threads = 0;
            if (!groups) {
                threads = b.maxThreads;
                if (!threads) why = "an indirect dispatch that bumps " + pool + " declares no maximum thread count";
            } else {
                threads = mul(mul(mul(groups[0], groups[1]), groups[2]), p.groupThreads());
                if (!p.groupThreads())
                    why = "pipeline '" + p.label() + "' does not give its threads per group, so its bump of " + pool +
                          " cannot be counted";
            }
            const uint64_t room = (uint64_t(1) << 32) - 1 - st.capacity;  // what the load may reach
            if (why.empty() && threads) {
                st.load = std::min(st.load + mul(threads, b.maxRequest), kCap);
                if (st.load > room)
                    why = pool + ": capacity " + std::to_string(st.capacity) + " + threads x largest request (" +
                          std::to_string(threads) + " x " + std::to_string(b.maxRequest) +
                          " in this dispatch, with the recording's earlier dispatches of the pool) reaches 2^32: its "
                          "use counter could wrap";
            }
            if (!why.empty()) {
                refusal = std::string(call) + ": pass " + r.passName(pass) + ": " + why;
                break;
            }
        }
    }
    if (refusal.empty()) return true;
    r.refuseOnRecorder(std::move(refusal), true, LayerRule::Bump);
    return false;
}

// The work of an open pass is recorded by the backend outside the device's lock: one list is used by one thread at a
// time, and its native recording is that list's alone.
void PassImpl::dispatch(Pipeline* p, const void* push, uint32_t pushBytes, uint32_t x, uint32_t y, uint32_t z) {
    RoleScope role_(Role::Recording);
    const std::array<uint32_t, 3> groups{x, y, z};
    if (!check(p, pushBytes, {}, "dispatch", groups.data()) || !bumpLoad(*p, groups.data(), "dispatch")) return;
    if (x && y && z && pointers(*p, push, pushBytes, "dispatch") && list->nat) list->nat->dispatch(*p, push, pushBytes, x, y, z);
}
void PassImpl::dispatchIndirect(Pipeline* p, const void* push, uint32_t pushBytes, uint32_t use, uint64_t offset) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, use, "dispatchIndirect") || !bumpLoad(*p, nullptr, "dispatchIndirect") ||
        !pointers(*p, push, pushBytes, "dispatchIndirect") || !list->nat)
        return;
    list->nat->dispatchIndirect(*p, push, pushBytes, view(use), offset);
}
void PassImpl::draw(Pipeline* p, const void* push, uint32_t pushBytes, uint32_t vertices, uint32_t instances) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, {}, "draw") || !vertices || !instances || !pointers(*p, push, pushBytes, "draw") || !list->nat) return;
    list->nat->draw(*p, push, pushBytes, vertices, instances);
}
void PassImpl::drawIndirect(Pipeline* p, const void* push, uint32_t pushBytes, uint32_t use, uint64_t offset) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, use, "drawIndirect") || !pointers(*p, push, pushBytes, "drawIndirect") || !list->nat) return;
    list->nat->drawIndirect(*p, push, pushBytes, view(use), offset);
}
void PassImpl::cull(CullFaces faces) {
    RoleScope role_(Role::Recording);
    RecordingImpl& r = *list->rec;
    if (r.live() && r.graph->passes[pass].kind == PassKind::Render && list->nat) list->nat->cull(faces);
}
// Metal checks a tile kernel against its pass in its validation layer only, so what it would find is found here.
void PassImpl::tile(Pipeline* p, const void* push, uint32_t pushBytes) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, {}, "tile")) return;
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    const TileShape& made = p->tileShape();
    const auto words = [](const TileShape& t) {
        std::string s = std::to_string(t.samples) + "x";
        for (Format f : t.colors) s += std::string(" ") + formatName(f);
        return s;
    };
    std::string why;
    if (pd.kind != PassKind::Render || !pd.tileWidth) why = "the pass gives no tile size (PassDecl::tileWidth)";
    else if (!made.samples) why = "pipeline '" + p->label() + "' is no tile kernel's (Device::tilePipeline)";
    else if (made.colors != target.colors || made.samples != target.samples)
        why = "pipeline '" + p->label() + "' was made for colour attachments " + words(made) + ", and the pass has " +
              words(target);
    else if (p->groupThreads() < pd.tileWidth * pd.tileHeight)
        why = "pipeline '" + p->label() + "' takes " + std::to_string(p->groupThreads()) + " threads a tile, and a tile of " +
              std::to_string(pd.tileWidth) + " x " + std::to_string(pd.tileHeight) + " has " +
              std::to_string(pd.tileWidth * pd.tileHeight);
    if (!why.empty()) return r.refuseOnRecorder("tile: pass " + r.passName(pass) + ": " + why, true);
    if (pointers(*p, push, pushBytes, "tile") && list->nat) list->nat->tile(*p, push, pushBytes, pd.tileWidth, pd.tileHeight);
}
// The source is resolved to the range the recording holds (by the Pin's buffer among its Index pins), and the address
// and extent are that range's, never the caller's Pin fields. Checked in 64 bits: the offset within the range, then the
// count within what lies after it.
void PassImpl::drawIndexed(Pipeline* p, const void* push, uint32_t pushBytes, const IndexSource& src, uint32_t indices,
                           uint32_t instances) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, {}, "drawIndexed")) return;
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    std::string why;
    SlotView v;
    if (pd.kind != PassKind::Render) {
        why = "an indexed draw in a pass that is not a Render pass";
    } else if (src.kind == IndexSource::Kind::Slot) {
        why = "its indices' source is a slot (IndexSource::Kind::Slot), which is not built: they come from a pinned "
              "resident range";
    } else if (src.kind != IndexSource::Kind::Pinned) {
        why = "its indices' source is of an unknown kind";
    } else if (!(pd.flags & kPassIndexPinned)) {
        why = "its index read is not declared: the pass is not flagged kPassIndexPinned";
    } else {
        std::string label;
        bool found = false, index = false;
        uint64_t bytes = 0;
        {
            TimedLock<LeafMutex> l(r.pinM_);
            if (!r.live()) return;  // stopped meanwhile: its pins are gone, and it records nothing more
            auto it = r.indexPins.find(src.pin.location.buffer);
            if (it != r.indexPins.end() && src.pin.owner != r.owner_) {
                // This recording pinned the buffer, but the Pin is another recording's: of a retired range whose
                // buffer was kept for this one, or of another device's buffer with the same handle.
            } else if (it != r.indexPins.end()) {
                const RangeImpl& x = *it->second;
                found = index = true;
                label = x.label_, bytes = x.bytes_;
                v.buffer = x.alloc.buffer, v.offset = 0, v.address = x.alloc.address, v.bytes = bytes;
            } else if (src.pin.location.buffer) {
                for (const auto& x : r.pins)
                    if (!x->texture_ && x->alloc.buffer == src.pin.location.buffer) {
                        found = true, label = x->label_;
                        break;
                    }
            }
        }
        if (!found) why = "its Pin is not one this recording took of a resident byte range";
        else if (!index) why = "range '" + label + "' was not allocated ResidentUsage::Index";
        else if (src.offset % 4)
            why = "offset " + std::to_string(src.offset) + " into range '" + label + "' is not a multiple of 4";
        else if (src.offset > bytes || uint64_t(indices) > (bytes - src.offset) / 4)
            why = std::to_string(indices) + " indices at offset " + std::to_string(src.offset) + " run past range '" +
                  label + "' (" + std::to_string(bytes) + " bytes)";
    }
    if (!why.empty()) {
        r.refuseOnRecorder("drawIndexed: pass " + r.passName(pass) + ": " + why, true);
        return;
    }
    if (indices && instances && pointers(*p, push, pushBytes, "drawIndexed") && list->nat)
        list->nat->drawIndexed(*p, push, pushBytes, v, src.offset, indices, instances);
}

// ---- Rays (gpu.h, "Rays") -------------------------------------------------------------------------------------------

bool PassImpl::building(const char* call) {
    RecordingImpl& r = *list->rec;
    if (!r.live()) return false;
    if (open && r.graph->passes[pass].kind == PassKind::BuildStructures) return true;
    refuseBuild(call, open ? "a pass that is not a Build pass" : "the pass is not open");
    return false;
}

void PassImpl::refuseBuild(const char* call, const std::string& why) {
    RecordingImpl& r = *list->rec;
    if (r.live()) r.refuseOnRecorder(std::string(call) + ": pass " + r.passName(pass) + ": " + why, true);
}

void PassImpl::settleBuild(const char* call) const {
    bool memory = false;
    std::string why = takeRefusal(&memory);
    if (why.empty()) return;
    RecordingImpl& r = *list->rec;
    if (memory) why += ": physical memory, which no growth answers";
    r.refuseOnRecorder(std::string(call) + ": pass " + r.passName(pass) + ": refused by the device: " + why, false,
                       LayerRule::Pass, memory ? RefusalKind::Physical : RefusalKind::None);
}

std::string PassImpl::structureAt(const StructurePlace& at, bool write, const char* name, StructureView& out,
                                  int64_t index) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    const uint32_t align = r.dev->facts_.rays.structureAlign;
    if (at.use < pd.useCount) {
        const UseDecl& u = r.graph->uses[pd.firstUse + at.use];
        const SlotDecl& sd = r.graph->slots[u.slot];
        if (sd.kind == SlotKind::Structure && u.access != (write ? Access::Read : Access::Write) && at.offset % align == 0 &&
            at.bytes && at.offset <= sd.bytes && at.bytes <= sd.bytes - at.offset) {
            out = {view(at.use), at.offset, at.bytes, false};
            return {};
        }
    }
    std::string what = name;
    if (index >= 0) what = what.substr(0, what.find('#')) + std::to_string(index) + what.substr(what.find('#') + 1);
    if (at.use >= pd.useCount) return what + " names no use of the pass";
    const UseDecl& u = r.graph->uses[pd.firstUse + at.use];
    const SlotDecl& sd = r.graph->slots[u.slot];
    const std::string slot = "slot " + r.slotName(u.slot);
    if (sd.kind != SlotKind::Structure) return what + " is in " + slot + ", which holds no structures (SlotKind::Structure)";
    if (u.access == (write ? Access::Read : Access::Write))
        return what + " is in " + slot + ", which the pass does not " + (write ? "write" : "read");
    if (at.offset % align)
        return what + " is at " + std::to_string(at.offset) + " of " + slot + ", not a multiple of " + std::to_string(align);
    return what + ", " + std::to_string(at.bytes) + " bytes at " + std::to_string(at.offset) + ", is not within " + slot +
           " (" + std::to_string(sd.bytes) + " bytes)";
}

std::string PassImpl::bytesAt(uint32_t use, uint64_t offset, uint64_t align, uint64_t bytes, const std::string& what,
                              bool scratch, BuildBytes& out) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    if (use >= pd.useCount) return what + " names no use of the pass";
    const UseDecl& u = r.graph->uses[pd.firstUse + use];
    const SlotDecl& sd = r.graph->slots[u.slot];
    const std::string slot = "slot " + r.slotName(u.slot);
    if (sd.kind != SlotKind::Bytes) return what + ": " + slot + " is not a byte slot";
    if (scratch && (sd.own != Ownership::FrameLocal || sd.memory != Memory::Scratch || u.access != Access::Write))
        return what + ": " + slot + " is not a Write of the frame's own Scratch memory, which all build scratch is";
    if (!scratch && u.access == Access::Write) return what + ": the pass does not read " + slot;
    if (!scratch && (sd.own == Ownership::EncoderSurface || sd.memory == Memory::Readback))
        return what + ": " + slot + " is Readback memory or an encoder's surface, which feeds no build";
    if (!(u.stages & kStageStructure)) return what + ": " + slot + " is not used at kStageStructure";
    if (offset % align)
        return what + ": offset " + std::to_string(offset) + " of " + slot + " is not a multiple of " + std::to_string(align);
    if (offset > sd.bytes || bytes > sd.bytes - offset)
        return what + ": " + std::to_string(bytes) + " bytes at " + std::to_string(offset) + " run past " + slot + " (" +
               std::to_string(sd.bytes) + " bytes)";
    out = {view(use), offset};
    return {};
}

std::string PassImpl::sourceAt(const BuildSource& s, uint64_t align, uint64_t bytes, const std::string& what,
                               BuildBytes& out) const {
    if (s.kind == BuildSource::Kind::Slot) return bytesAt(s.use, s.offset, align, bytes, what, false, out);
    RecordingImpl& r = *list->rec;
    if (!(r.graph->passes[pass].flags & kPassBuildPinned))
        return what + ": a pinned range in a pass not flagged kPassBuildPinned";
    TimedLock<LeafMutex> l(r.pinM_);
    if (!r.live()) return "the recording stopped";  // its pins are gone, and its refusal was counted once
    const auto it = r.buildPins.find(s.pin.location.buffer);
    if (it == r.buildPins.end() || s.pin.owner != r.owner_)
        return what + ": its Pin is not one this recording took of a resident byte range";
    const RangeImpl& x = *it->second;
    if (s.offset % align || s.offset > x.bytes_ || bytes > x.bytes_ - s.offset)
        return what + ": " + std::to_string(bytes) + " bytes at " + std::to_string(s.offset) + " are not within range '" +
               x.label_ + "' (" + std::to_string(x.bytes_) + " bytes) at a multiple of " + std::to_string(align);
    out.slot.buffer = x.alloc.buffer, out.slot.address = x.alloc.address, out.slot.bytes = x.bytes_;
    out.offset = s.offset;
    return {};
}

void PassImpl::buildBottom(std::span<const BottomBuild> builds) {
    RoleScope role_(Role::Recording);
    if (!building("buildBottom")) return;
    const DeviceImpl& dev = *list->rec->dev;
    std::vector<BottomView> out;
    out.reserve(builds.size());
    // What each build writes, as (buffer, first byte, past the last): one call's are apart, having no order.
    std::vector<std::array<uint64_t, 3>> written;
    std::string why;
    for (size_t i = 0; i < builds.size() && why.empty(); ++i) {
        const BottomBuild& b = builds[i];
        const std::string me = "structure " + std::to_string(i);
        if (!b.desc || b.desc->top) {
            why = me + " has no description of a bottom-level structure";
            break;
        }
        const StructureSizes z = dev.structureSizes(*b.desc);
        BottomView v;
        v.desc = b.desc;
        const uint64_t scratch = b.from ? z.refit : z.build;
        if (!z.refusal.empty()) why = me + ": " + z.refusal;
        else if (b.triangles.size() != b.desc->triangles.size())
            why = me + " has " + std::to_string(b.triangles.size()) + " sets of triangles where its description has " +
                  std::to_string(b.desc->triangles.size());
        else if (b.from && !b.desc->refit) why = me + " is refitted, and its description does not say it may be";
        // A refit may be into a compacted copy's bytes: only the copy's maker knows them.
        else if (!b.from && b.into.bytes < z.structure)
            why = me + " is given " + std::to_string(b.into.bytes) + " bytes and takes " + std::to_string(z.structure);
        if (why.empty()) why = structureAt(b.into, true, "structure #", v.into, int64_t(i));
        if (why.empty() && b.from) why = structureAt(*b.from, false, "structure #'s source", v.from.emplace(), int64_t(i));
        if (why.empty() && b.from && b.into.bytes < b.from->bytes)
            why = me + " is given " + std::to_string(b.into.bytes) + " bytes and what it is refitted from has " +
                  std::to_string(b.from->bytes);
        if (why.empty())
            why = bytesAt(b.scratch, b.scratchOffset, dev.facts_.rays.scratchAlign, scratch, me + "'s scratch", true, v.scratch);
        for (size_t k = 0; k < b.triangles.size() && why.empty(); ++k) {
            const TriangleDesc& t = b.desc->triangles[k];
            const TriangleData& d = b.triangles[k];
            const std::string set = me + "'s triangles " + std::to_string(k);
            TriangleView& tv = v.triangles.emplace_back();
            // The last vertex is read as far as its position goes.
            why = sourceAt(d.vertices, 4, uint64_t(t.vertices - 1) * t.stride + 12, set + ": vertices", tv.vertices);
            if (why.empty() && t.indexed) why = sourceAt(d.indices, 4, uint64_t(t.triangles) * 12, set + ": indices", tv.indices);
            if (why.empty() && t.transformed) why = sourceAt(d.transform, 16, 48, set + ": transform", tv.transform);
        }
        if (!why.empty()) break;
        const auto range = [&](const SlotView& s, uint64_t offset, uint64_t bytes) {
            if (bytes) written.push_back({s.buffer, s.offset + offset, s.offset + offset + bytes});
        };
        range(v.into.slot, v.into.offset, v.into.bytes), range(v.scratch.slot, v.scratch.offset, scratch);
        out.push_back(std::move(v));
    }
    std::sort(written.begin(), written.end());
    for (size_t i = 1; i < written.size() && why.empty(); ++i)
        if (written[i][0] == written[i - 1][0] && written[i][1] < written[i - 1][2])
            why = "two structures or scratches of the call overlap, and nothing orders its builds";
    if (!why.empty()) return refuseBuild("buildBottom", why);
    if (out.empty() || !list->nat) return;
    (void)takeRefusal();
    list->nat->buildBottom(out);
    settleBuild("buildBottom");
}

void PassImpl::buildTop(const TopBuild& b) {
    RoleScope role_(Role::Recording);
    if (!building("buildTop")) return;
    RecordingImpl& r = *list->rec;
    const PassGraph& g = *r.graph;
    const PassDecl& pd = g.passes[pass];
    const RayFacts& rays = r.dev->facts_.rays;
    const auto slotOf = [&](uint32_t use) { return g.uses[pd.firstUse + use].slot; };
    TopView v;
    const bool written = b.count;  // the records are the graph's own
    v.desc = b.desc, v.instances = b.instances, v.count = written ? b.count : uint32_t(b.instances.size());
    std::string why;
    StructureSizes z;
    if (!b.desc || !b.desc->top) why = "it has no description of a top-level structure";
    else if (z = r.dev->structureSizes(*b.desc); !z.refusal.empty()) why = z.refusal;
    else if (written && !b.instances.empty()) why = "it is given both instances and a count of records written before";
    else if (v.count > b.desc->instances)
        why = std::to_string(v.count) + " instances where its description allows " + std::to_string(b.desc->instances);
    else if (b.into >= pd.useCount) why = "the structure names no use of the pass";
    if (why.empty()) why = structureAt({b.into, 0, g.slots[slotOf(b.into)].bytes}, true, "the structure", v.into);
    if (why.empty() && v.into.bytes < z.structure)
        why = "its slot has " + std::to_string(v.into.bytes) + " bytes and it takes " + std::to_string(z.structure);
    v.into.top = true;
    if (why.empty()) why = bytesAt(b.scratch, b.scratchOffset, rays.scratchAlign, z.build, "its scratch", true, v.scratch);
    if (why.empty())
        why = bytesAt(b.records, b.recordsOffset, 16, v.count * uint64_t(rays.instanceBytes),
                      "its instances' records", false, v.records);
    if (why.empty() && !written) {
        const SlotDecl& sd = g.slots[slotOf(b.records)];
        const SlotBind& sb = r.slots[slotOf(b.records)];
        if (sd.own != Ownership::FrameLocal || sd.memory != Memory::Stream || !sb.cpu)
            why = "its instances' records are not in a Stream slot";
        else if (!sd.recorded)
            why = "its instances' records are written as it is recorded, into a slot that is not (SlotDecl::recorded)";
        else v.recordsCpu = sb.cpu + b.recordsOffset;
    }
    const bool product = why.empty() && g.slots[slotOf(b.into)].own == Ownership::SharedDerived;
    const size_t names = written ? b.named.size() : b.instances.size();
    if (why.empty() && written && !names) why = "it is given records and no structure they name";
    std::vector<StructureView> structures(names);
    std::set<uint32_t> slotsNamed;
    std::vector<const SlotDecl*> usesNamed(pd.useCount);  // each checked whole where first named, then by its place alone
    std::vector<SlotView> views(pd.useCount);
    for (size_t i = 0; i < names && why.empty(); ++i) {
        if (!written && b.instances[i].index >> 24) {
            why = "instance " + std::to_string(i) + "'s index is " + std::to_string(b.instances[i].index) + ", past 24 bits";
            break;
        }
        const StructurePlace& at = written ? b.named[i] : b.instances[i].structure;
        if (const SlotDecl* sd = at.use < pd.useCount ? usesNamed[at.use] : nullptr;
            sd && at.offset % rays.structureAlign == 0 && at.bytes && at.offset <= sd->bytes && at.bytes <= sd->bytes - at.offset) {
            structures[i] = {views[at.use], at.offset, at.bytes, false};
            continue;
        }
        why = structureAt(at, false, written ? "named structure #" : "instance #'s structure", structures[i], int64_t(i));
        if (why.empty()) usesNamed[at.use] = &g.slots[slotOf(at.use)], views[at.use] = structures[i].slot;
    }
    for (uint32_t u = 0; u < pd.useCount && why.empty(); ++u)
        if (usesNamed[u]) slotsNamed.insert(slotOf(u));
    std::vector<StructureContents::Named> named;
    for (uint32_t s : slotsNamed) {
        if (!why.empty()) break;
        const SlotBind& sb = r.slots[s];
        const std::string label = sb.product ? "product '" + sb.product->label_ + "'" : "slot " + r.slotName(s);
        if (product && !sb.product)
            why = "a product's structure names " + label + ", which is the frame's own and goes with it";
        const int32_t last = r.derived->slots[s].lastWritePass;
        named.push_back({s, sb.built ? sb.built : sb.held, label, last > int32_t(pass) ? r.passName(uint32_t(last)) : ""});
    }
    if (!why.empty()) return refuseBuild("buildTop", why);
    {
        StructureContents& c = *r.slots[slotOf(b.into)].built;
        TimedLock<LeafMutex> l(c.m);
        c.tops[pass] = std::move(named);
    }
    if (!list->nat) return;
    v.structures = structures;
    (void)takeRefusal();
    list->nat->buildTop(v);
    settleBuild("buildTop");
}

void PassImpl::references(std::span<const StructurePlace> from, uint32_t use, uint64_t offset) {
    RoleScope role_(Role::Recording);
    if (!building("references")) return;
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    std::vector<StructureView> out(from.size());
    std::string why;
    for (size_t i = 0; i < from.size() && why.empty(); ++i)
        why = structureAt(from[i], false, "structure #", out[i], int64_t(i));
    BuildBytes to;
    if (why.empty()) why = bytesAt(use, offset, 8, from.size() * 8, "their references", false, to);
    std::byte* cpu = nullptr;
    if (why.empty()) {
        const uint32_t slot = r.graph->uses[pd.firstUse + use].slot;
        if (r.graph->slots[slot].memory != Memory::Stream || !r.slots[slot].cpu) why = "their references are not in a Stream slot";
        else if (!r.graph->slots[slot].recorded)
            why = "their references are written as it is recorded, into a slot that is not (SlotDecl::recorded)";
        else cpu = r.slots[slot].cpu + offset;
    }
    if (!why.empty()) return refuseBuild("references", why);
    if (out.empty() || !list->nat) return;
    (void)takeRefusal();
    list->nat->references(out, cpu);
    settleBuild("references");
}

void PassImpl::compactedSizes(std::span<const StructurePlace> from, uint32_t use, uint64_t offset) {
    RoleScope role_(Role::Recording);
    if (!building("compactedSizes")) return;
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    std::vector<StructureView> out(from.size());
    std::string why;
    for (size_t i = 0; i < from.size() && why.empty(); ++i)
        why = structureAt(from[i], false, "structure #", out[i], int64_t(i));
    if (why.empty() && (use >= pd.useCount || !(r.graph->uses[pd.firstUse + use].stages & kStageCopy)))
        why = "the sizes' use is not a Write of a byte slot at kStageCopy";
    BuildBytes to;
    if (why.empty()) {
        const SlotDecl& sd = r.graph->slots[r.graph->uses[pd.firstUse + use].slot];
        if (offset % 8 || offset > sd.bytes || from.size() * 8 > sd.bytes - offset)
            why = std::to_string(from.size()) + " sizes at offset " + std::to_string(offset) +
                  " are not 8 bytes each, 8-aligned, within their slot (" + std::to_string(sd.bytes) + " bytes)";
        else if (from.size() > kCompactedSizesPerList - list->sizesAsked)
            why = "more than " + std::to_string(kCompactedSizesPerList) + " compacted sizes asked for in one list";
        to = {view(use), offset};
    }
    if (!why.empty()) return refuseBuild("compactedSizes", why);
    list->sizesAsked += uint32_t(from.size());
    if (out.empty() || !list->nat) return;
    (void)takeRefusal();
    list->nat->compactedSizes(out, to);
    settleBuild("compactedSizes");
}

void PassImpl::compact(const StructurePlace& from, const StructurePlace& into) {
    RoleScope role_(Role::Recording);
    if (!building("compact")) return;
    StructureView a, b;
    std::string why = structureAt(from, false, "the source", a);
    if (why.empty()) why = structureAt(into, true, "the copy", b);
    if (!why.empty()) return refuseBuild("compact", why);
    if (!list->nat) return;
    (void)takeRefusal();
    list->nat->compact(a, b);
    settleBuild("compact");
}

RecordingImpl::HeldAt RecordingImpl::heldAt() const {
    HeldAt out;
    for (uint32_t s = 0; s < slots.size(); ++s)
        if (slots[s].held) out.emplace_back(slots[s].held.get(), s);
    std::sort(out.begin(), out.end());
    return out;
}
std::string RecordingImpl::unnamedStructure(uint32_t p, const HeldAt& held) const {
    const PassGraph& g = *graph;
    const PassDecl& pd = g.passes[p];
    if (pd.kind == PassKind::BuildStructures) return {};
    std::vector<uint32_t> uses;  // the pass's slots, ascending, once a structure asks: one may name as many as the pass uses
    // `here`: this graph built it, and `since` is its first pass after that. Under the lock of what holds `named`.
    const auto judge = [&](uint32_t top, const std::vector<StructureContents::Named>& named, bool here, uint32_t since) -> std::string {
        if (uses.empty()) {
            for (uint32_t u = pd.firstUse; u < pd.firstUse + pd.useCount; ++u) uses.push_back(g.uses[u].slot);
            std::sort(uses.begin(), uses.end());
        }
        for (const StructureContents::Named& n : named) {
            const auto who = [&] {
                return "pass " + passName(p) + " asks rays of the structure in slot " + slotName(top) + ", which names structures in " + n.label;
            };
            uint32_t s = n.slot;
            if (!here) {  // another graph's: the slot that holds the very structures it names, if one does
                const auto contents = n.contents.lock();
                const auto at = std::lower_bound(held.begin(), held.end(), std::pair{static_cast<const StructureContents*>(contents.get()), 0u});
                if (!contents || at == held.end() || at->first != contents.get()) return who() + ": the graph binds no slot that still holds them";
                s = at->second;
                if (!n.rewritten.empty())
                    return who() + ": pass " + n.rewritten + " of the graph that built it wrote that slot since, so it is to be built again";
            }
            if (!std::binary_search(uses.begin(), uses.end(), s)) return who() + ": the pass does not Read them";
            const std::vector<uint32_t>& writes = derived->slots[s].writes;
            if (const auto w = std::lower_bound(writes.begin(), writes.end(), since); w != writes.end() && *w < p)
                return who() + ": pass " + passName(*w) + " wrote that slot since, so it is to be built again";
        }
        return {};
    };
    for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) {
        const uint32_t top = g.uses[i].slot;
        if (g.slots[top].kind != SlotKind::Structure) continue;
        const SlotBind& sb = slots[top];
        // The last one built in the slot before the pass: by this graph, else by what the slot held when it was bound.
        if (sb.built) {
            TimedLock<LeafMutex> l(sb.built->m);
            if (auto it = sb.built->tops.lower_bound(p); it != sb.built->tops.begin()) {
                --it;
                if (std::string why = judge(top, it->second, true, it->first + 1); !why.empty()) return why;
                continue;
            }
        }
        if (!sb.held) continue;
        TimedLock<LeafMutex> l(sb.held->m);
        if (!sb.held->tops.empty())
            if (std::string why = judge(top, sb.held->tops.rbegin()->second, false, 0); !why.empty()) return why;
    }
    return {};
}

void PassImpl::end() {
    RoleScope role_(Role::Recording);
    if (!open) return;
    open = false;
    if (list->nat) list->nat->close();
}

// ---- Lists ----------------------------------------------------------------------------------------------------------

// On the list's thread, with no lock (NX3): the checks read the list's own state, the recording's fixed graph and
// derivation, its atomic state and slot flags; the lowering writes the list's own commands. Only a refusal takes the
// device's lock. Before the pass reads a binding the list counts itself as recorded (RecordingImpl::releaseHeld's
// handshake), so nothing a stopped recording held goes while the list can still read it.
bool ListImpl::open(uint32_t pass, PassKind kind, const char* call, const std::function<std::string()>& check,
                    const std::function<void(PassOpen&)>& fill) {
    RoleScope role_(Role::Recording);
    RecordingImpl& r = *rec;
    if (!recording && !ended) {
        recording = true;
        r.listsRecording.fetch_add(1, std::memory_order_seq_cst);
    }
    // A refused or dropped recording opens nothing (its refusal was counted once). A list that had opened a pass stays
    // counted until its end() or the recording's last handle.
    // A list refused before it opened a pass read nothing: it finishes at once (its native list first).
    const auto refusedBeforeAnyPass = [this] {
        if (next == 0) discardNative(), finish();
        return false;
    };
    if (r.state_.load(std::memory_order_seq_cst) != RecordingState::Recording) return refusedBeforeAnyPass();
    // The list's native recording, made on this thread at its first pass (a backend's command buffer).
    if (!nat && !ended) nat = std::shared_ptr<NativeList>(r.dev->backend_->list({r.id_, index, r.graph}));
    const PassGraph& g = *r.graph;
    std::string why;
    if (ended || enc.open) {
        why = std::string(call) + ": list " + std::to_string(index) + (ended ? " has ended" : " has a pass open");
    } else if (next >= g.lists[index].passCount || pass != g.lists[index].firstPass + next) {
        why = std::string(call) + ": pass " + r.passName(pass) + " is not list " + std::to_string(index) +
              "'s next in graph order";
    } else if (g.passes[pass].kind != kind) {
        why = std::string(call) + ": pass " + r.passName(pass) + " is not of this kind";
    } else if (std::string bad = check ? check() : std::string(); !bad.empty()) {
        why = std::string(call) + ": pass " + r.passName(pass) + ": " + bad;
    }
    if (!why.empty()) {
        r.refuseOnRecorder(std::move(why), true);
        return refusedBeforeAnyPass();
    }
    // A pass that declares a use of a slot without memory cannot be opened.
    const PassDecl& pd = g.passes[pass];
    for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i)
        if (r.pendingAt(g.uses[i].slot)) {
            r.refuseOnRecorder("pass " + r.passName(pass) + " reads stream slot " + r.slotName(g.uses[i].slot) +
                                   ", whose region was never handed out",
                               false);
            return refusedBeforeAnyPass();
        }
    const size_t from = commands.size();
    lowerPass(commands, *r.derived, pass, r.dev->opts_.sync, r.dev->opts_.mutation, r.seeds);
    const bool resuming = kind == PassKind::Render && next == 0 && r.resumesAt(index);
    const RecordingImpl::QueueHead* head = nullptr;  // where the recording begins to use the queue's memory
    for (const RecordingImpl::QueueHead& h : r.queueHeads)
        if (h.pass == pass) head = &h;
    // A resumed pass goes on behind what its suspended part waited for.
    if (head || (r.dev->api_ == Api::Metal && !resuming && r.encoderInQueue(pass)))
        lowerQueueHead(commands, from, r.dev->api_, r.dev->opts_.mutation);
    const bool suspending = kind == PassKind::Render && next + 1 == g.lists[index].passCount && r.resumesAt(index + 1);
    if (resuming) {
        // Nothing may be recorded between a suspended pass and its resumption. What the instance orders itself (the
        // suspended pass's target writes before this pass's target accesses) is dropped; any other dependency here
        // would have to be recorded before the pass suspends, which no list can do: refused.
        constexpr uint32_t kTargets = kStageColorTarget | kStageDepthTarget;
        std::string bad;
        size_t to = from;
        for (size_t i = from; i < commands.size() && bad.empty(); ++i) {
            const Command& cmd = commands[i];
            if (cmd.kind == Command::Barrier && ((cmd.barrier.dep.srcStages & ~kTargets) ||
                                                 (cmd.barrier.dep.dstStages & ~kTargets)))
                bad = "render: pass " + r.passName(pass) + " resumes list " + std::to_string(index - 1) +
                      "'s render pass, and a dependency (stages " + std::to_string(cmd.barrier.dep.srcStages) +
                      " before " + std::to_string(cmd.barrier.dep.dstStages) +
                      ") would be recorded between them: a resumed pass's dependencies are recorded before the pass "
                      "suspends";
            if (cmd.kind != Command::Barrier) commands[to++] = cmd;
        }
        commands.resize(to);
        if (!bad.empty()) {
            commands.resize(from);
            r.refuseOnRecorder(std::move(bad), true);
            return refusedBeforeAnyPass();
        }
    }
    ++next;
    enc.list = this, enc.pass = pass;
    enc.pools.clear();
    enc.target.colors.clear(), enc.target.samples = 0;
    enc.open = kind == PassKind::Compute || kind == PassKind::Render || kind == PassKind::Native ||
               kind == PassKind::BuildStructures;
    tlRecording = r.id_;
    if (nat) {
        PassOpen po;
        po.kind = kind, po.pass = pass;
        po.lowered = std::span<const Command>(commands.data() + from, commands.size() - from);
        if (head) po.dead = head->textures;
        for (uint32_t i = 0; i < r.derived->passes[pass].beginCount; ++i)
            po.begins.push_back(r.slots[r.derived->begins[r.derived->passes[pass].firstBegin + i]].texture);
        if (kind == PassKind::Native) {
            uint32_t st = 0;
            for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) st |= g.uses[i].stages;
            po.nativeEncoder = st & (kStageVertex | kStageFragment | kStageColorTarget | kStageDepthTarget | kStageTile)
                                   ? Encoder::Render
                                   : Encoder::Compute;
        }
        if (fill) fill(po);
        po.suspending = suspending, po.resuming = resuming;
        if (r.dev->fillsLives()) {
            for (uint32_t i = 0; i < pd.useCount; ++i) {
                const uint32_t s = g.uses[pd.firstUse + i].slot;
                const SlotDecl& sd = g.slots[s];
                const bool own = sd.own == Ownership::FrameLocal && sd.memory == Memory::Scratch && !sd.carried;
                if (sd.kind == SlotKind::Structure || (!own && !r.slots[s].fresh)) continue;
                if (r.dev->opts_.guard && sd.kind == SlotKind::Bytes && sd.bytes % 4) continue;  // a buffer of just its bytes, and fills go by words
                // Nothing stands between the halves of a continued render pass: what the second alone uses is not filled.
                const bool first = !resuming && r.derived->slots[s].firstPass == int32_t(pass);
                const bool last = !suspending && own && r.derived->slots[s].lastPass == int32_t(pass) && !sd.kept;
                if (!first && !last) continue;
                const uint32_t pattern = r.dev->fillOf(r.labels, s);
                if (first) po.fillBefore.push_back({enc.view(i), pattern});
                if (last) po.fillAfter.push_back({enc.view(i), pattern});
            }
        }
        (void)takeRefusal();  // none left from an earlier call on this thread
        nat->open(po);
        bool memory = false;
        if (std::string why = takeRefusal(&memory); !why.empty()) {  // the pass is not begun: nothing more is recorded
            if (memory) r.dev->parkAt(DeviceImpl::ParkPoint::PassRefused);  // testing: refused, outside the lock
            // A driver out of memory (an attachment view) is physical, as at the texture's placement: no growth
            // answers it, and it carries no shortfall.
            if (memory) why += ": physical memory, which no growth answers";
            r.refuseOnRecorder(std::string(call) + ": pass " + r.passName(pass) + ": refused by the device: " + why,
                               false, LayerRule::Pass, memory ? RefusalKind::Physical : RefusalKind::None);
            return false;
        }
    }
    return true;
}

PassEncoder* ListImpl::compute(uint32_t pass) { return open(pass, PassKind::Compute, "compute") ? &enc : nullptr; }

PassEncoder* ListImpl::render(uint32_t pass, std::span<const Attachment> atts, RenderArea area) {
    std::vector<Attachment> a(atts.begin(), atts.end());
    const ListDecl& ld = rec->graph->lists[index];
    const bool resumes = pass == ld.firstPass && rec->resumesAt(index);
    const bool suspends = pass + 1 == ld.firstPass + ld.passCount && rec->resumesAt(index + 1);
    const bool ok = open(pass, PassKind::Render, "render", [&]() -> std::string {
        const PassGraph& g = *rec->graph;
        const PassDecl& pd = g.passes[pass];
        std::vector<int> seen(pd.useCount, 0);
        int depth = 0;
        for (const Attachment& x : a) {
            if (x.use >= pd.useCount) return "an attachment names use " + std::to_string(x.use) + ", which it has not";
            const UseDecl& u = g.uses[pd.firstUse + x.use];
            if (!(u.stages & (kStageColorTarget | kStageDepthTarget)))
                return "an attachment names use " + std::to_string(x.use) + ", which is at no target stage";
            if (seen[x.use]++) return "two attachments name use " + std::to_string(x.use);
            if ((u.stages & kStageDepthTarget) && depth++)
                return "use " + std::to_string(x.use) + " is a second depth attachment (a resolve's target is named by "
                       "the attachment it resolves)";
            if (u.access == Access::Write && x.load) return "an attachment loads where its use is a Write";
            // A resuming pass is the suspended one continued: its load and clear are the instance's, applied once.
            if (u.access != Access::Write && !x.load && !resumes)
                return "an attachment clears or discards where its use reads";
            if (u.access == Access::Read && x.store) return "an attachment stores where its use is a Read";
        }
        for (const Attachment& x : a) {
            if (x.resolve == kNoResolve) continue;
            const std::string what = "an attachment's resolve names use " + std::to_string(x.resolve);
            if (!rec->dev->facts_.tile.depthResolve)
                return "an attachment has a resolve, which the device does not do (DeviceFacts::tile.depthResolve)";
            if (x.resolve >= pd.useCount) return what + ", which it has not";
            if (resumes || suspends) return what + ", in a pass that is continued";
            const UseDecl &from = g.uses[pd.firstUse + x.use], &to = g.uses[pd.firstUse + x.resolve];
            if (seen[x.resolve]++) return what + ", which another attachment or resolve names";
            if (to.access != Access::Write || to.stages != kStageDepthTarget || from.stages != kStageDepthTarget)
                return what + ": it goes from a depth target's use to a Write at kStageDepthTarget alone";
            const TextureDesc &s = g.slots[from.slot].texture, &t = g.slots[to.slot].texture;
            if (s.samples <= 1 || t.samples > 1 || s.format != Format::Depth32Float || t.format != Format::Depth32Float)
                return what + ": it goes from a multisampled Depth32Float texture to one of one sample";
            if (std::max(1u, s.width >> x.level) != t.width || std::max(1u, s.height >> x.level) != t.height)
                return what + ", a texture of another extent";
        }
        for (uint32_t i = 0; i < pd.useCount; ++i)
            if ((g.uses[pd.firstUse + i].stages & (kStageColorTarget | kStageDepthTarget)) && !seen[i])
                return "use " + std::to_string(i) + " is at a target stage and has no attachment";
        for (const Attachment& x : a) {
            const SlotDecl& sd = g.slots[g.uses[pd.firstUse + x.use].slot];
            if (sd.kind != SlotKind::Texture) return "an attachment names a byte slot";
            if (x.level >= std::max(1u, sd.texture.levels) || x.layer >= std::max(1u, sd.texture.layers))
                return "an attachment's level or layer is outside its texture";
        }
        if (area.width) {
            for (const Attachment& x : a) {
                const TextureDesc& t = g.slots[g.uses[pd.firstUse + x.use].slot].texture;
                const uint64_t w = std::max<uint64_t>(1, t.width >> x.level), h = std::max<uint64_t>(1, t.height >> x.level);
                if (uint64_t(area.x) + area.width > w || uint64_t(area.y) + area.height > h)
                    return "the render area is outside an attachment";
            }
        }
        return {};
    }, [&](PassOpen& po) {
        const PassGraph& g = *rec->graph;
        const PassDecl& pd = g.passes[pass];
        po.area = area;
        po.tileWidth = pd.tileWidth, po.tileHeight = pd.tileHeight;
        for (const Attachment& x : a) {
            const UseDecl& u = g.uses[pd.firstUse + x.use];
            AttachmentView v;
            v.slot = enc.view(x.use);
            v.att = x;
            v.depth = (u.stages & kStageDepthTarget) != 0, v.kept = u.access == Access::Read;
            if (x.resolve != kNoResolve) v.resolve = enc.view(x.resolve), v.resolves = true;
            v.poisonClear = (rec->dev->opts_.poison || rec->dev->fillsLives()) && u.access == Access::Write && x.discard;
            v.poisonPattern = rec->dev->fillsLives() && v.poisonClear ? rec->dev->fillOf(rec->labels, u.slot) : rec->dev->opts_.poisonPattern;
            po.attachments.push_back(v);
        }
    });
    if (ok && rec->graph->passes[pass].tileWidth)
        for (const Attachment& x : a) {
            const UseDecl& u = rec->graph->uses[rec->graph->passes[pass].firstUse + x.use];
            if (!(u.stages & kStageColorTarget)) continue;
            const TextureDesc& t = rec->graph->slots[u.slot].texture;
            enc.target.colors.push_back(t.format), enc.target.samples = std::max(1u, t.samples);
        }
    if (ok && resumes) resumedAtts = a, resumedArea = area;
    if (ok && suspends) suspendedAtts = a, suspendedArea = area;
    return ok ? &enc : nullptr;
}

PassEncoder* ListImpl::native(uint32_t pass, NativeSafety safety) {
    // The hang rule, kept by the device: under a mutation on an Apple GPU, a Native pass runs only what its recording
    // call declares mutation-safe (its commands are the caller's, which no module mark covers).
    const DeviceImpl& dev = *rec->dev;
    const bool refuse = dev.opts_.mutation != Mutation::None && dev.facts_.appleGpu && safety != NativeSafety::MutationSafe;
    return open(pass, PassKind::Native, "native", [refuse]() -> std::string {
               return refuse ? "a Native pass not declared mutation-safe (NativeSafety), on a device that runs a "
                               "mutation on an Apple GPU"
                             : std::string();
           })
               ? &enc
               : nullptr;
}

namespace {
uint64_t texelBytes(Format f) {
    TextureDesc t;
    t.format = f, t.width = t.height = 1;
    return textureBytes(t);
}
}  // namespace

bool ListImpl::copy(uint32_t pass, uint64_t srcOffset, uint64_t dstOffset, uint64_t size, uint32_t level,
                    uint32_t bytesPerRow) {
    int src = -1, dst = -1;
    return open(pass, PassKind::Copy, "copy", [&]() -> std::string {
        const PassGraph& g = *rec->graph;
        const PassDecl& pd = g.passes[pass];
        for (uint32_t i = 0; i < pd.useCount; ++i) (g.uses[pd.firstUse + i].access == Access::Read ? src : dst) = int(i);
        if (pd.useCount != 2 || src < 0 || dst < 0) return "a copy has one Read use (its source) and one writing use";
        const SlotDecl& s = g.slots[g.uses[pd.firstUse + uint32_t(src)].slot];
        const SlotDecl& t = g.slots[g.uses[pd.firstUse + uint32_t(dst)].slot];
        if (s.kind == SlotKind::Texture && t.kind == SlotKind::Texture) return "a copy between two textures";
        if (s.kind == SlotKind::Bytes && t.kind == SlotKind::Bytes) {
            if (!size || size % 4 || srcOffset % 4 || dstOffset % 4) return "a copy's offsets and size are multiples of 4";
            if (srcOffset + size > s.bytes || dstOffset + size > t.bytes) return "a copy reaches past its slots";
            if (const uint32_t slot = g.uses[pd.firstUse + uint32_t(dst)].slot; rec->derived->slots[slot].bumpHeader)
            {
                TimedLock<LeafMutex> l(rec->bumpM_);
                rec->byteWrites[slot].push_back({pass, dstOffset, dstOffset + size});
            }
            return {};
        }
        const SlotDecl& tex = s.kind == SlotKind::Texture ? s : t;
        const SlotDecl& buf = s.kind == SlotKind::Texture ? t : s;
        const uint64_t off = s.kind == SlotKind::Texture ? dstOffset : srcOffset;
        if (level >= std::max(1u, tex.texture.levels)) return "a copy's level is outside its texture";
        const uint64_t w = std::max<uint64_t>(1, tex.texture.width >> level), h = std::max<uint64_t>(1, tex.texture.height >> level);
        const uint64_t row = bytesPerRow ? bytesPerRow : w * texelBytes(tex.texture.format);
        if (row < w * texelBytes(tex.texture.format) || row % 4 || off % 4) return "a copy's rows are too short or unaligned";
        if (tex.texture.samples > 1 || tex.texture.layers > 1) return "a copy of a multisampled or layered texture";
        if (off + row * h * std::max(1u, tex.texture.layers) > buf.bytes) return "a copy reaches past its byte slot";
        return {};
    }, [&](PassOpen& po) {
        po.src = enc.view(uint32_t(src)), po.dst = enc.view(uint32_t(dst));
        po.srcOffset = srcOffset, po.dstOffset = dstOffset, po.size = size, po.level = level;
        const SlotView& tex = po.src.isTexture() ? po.src : po.dst;
        po.bytesPerRow = bytesPerRow;
        if (tex.isTexture() && !bytesPerRow)
            po.bytesPerRow = uint32_t(std::max<uint64_t>(1, tex.desc.width >> level) * texelBytes(tex.desc.format));
    });
}

bool ListImpl::fill(uint32_t pass, uint64_t offset, uint64_t size, uint32_t value) {
    return open(pass, PassKind::Fill, "fill", [&]() -> std::string {
        if (offset % 4 || size % 4) return "a fill's offset and size are multiples of 4";
        const PassGraph& g = *rec->graph;
        const PassDecl& pd = g.passes[pass];
        if (pd.useCount != 1) return "a fill has one use";
        const SlotDecl& sd = g.slots[g.uses[pd.firstUse].slot];
        if (sd.kind != SlotKind::Bytes) return "a fill writes a byte slot";
        if (!size || offset + size > sd.bytes) return "a fill reaches past its slot";
        if (const uint32_t slot = g.uses[pd.firstUse].slot; rec->derived->slots[slot].bumpHeader) {
            TimedLock<LeafMutex> l(rec->bumpM_);
            rec->byteWrites[slot].push_back({pass, offset, offset + size});
        }
        return {};
    }, [&](PassOpen& po) {
        po.dst = enc.view(0);
        po.dstOffset = offset, po.size = size, po.value = value;
    });
}

bool ListImpl::handOff(uint32_t pass) {
    return open(pass, PassKind::HandOff, "handOff", {}, [&](PassOpen& po) {
        const uint32_t n = rec->graph->passes[pass].useCount;
        po.surfaces.reserve(n);
        for (uint32_t i = 0; i < n; ++i) po.surfaces.push_back(enc.view(i));
    });
}
bool ListImpl::timestamp(uint32_t pass) { return open(pass, PassKind::Timestamp, "timestamp"); }
PassEncoder* ListImpl::build(uint32_t pass) { return open(pass, PassKind::BuildStructures, "build") ? &enc : nullptr; }

#if PALLADION_GPU_PIPELINE_GUARD
// The pipeline guard's registry: each pipeline's uses outstanding (a list that drew or dispatched with it, until its
// recording is done and none of its lists is recorded) and its label. A lock of its own, a leaf; only in the guarded
// presets.
struct PipelineUses {
    uint64_t count = 0;
    std::string label;
};
std::mutex& guardM() {
    static auto* m = new std::mutex;  // outlives every static pipeline
    return *m;
}
std::unordered_map<const Pipeline*, PipelineUses>& pipelineRegistry() {
    static auto* u = new std::unordered_map<const Pipeline*, PipelineUses>;
    return *u;
}

void ListImpl::noteUse(const Pipeline* p) {
    if (p == guardLast) return;
    guardLast = p;
    if (std::find(guardUses.begin(), guardUses.end(), p) != guardUses.end()) return;
    guardUses.push_back(p);
    std::lock_guard<std::mutex> l(guardM());
    PipelineUses& u = pipelineRegistry()[p];
    if (u.count++ == 0) u.label = p->label();
}

void releasePipelineUses(std::vector<const Pipeline*>& uses) {
    if (uses.empty()) return;
    std::lock_guard<std::mutex> l(guardM());
    for (const Pipeline* p : uses)
        if (auto it = pipelineRegistry().find(p); it != pipelineRegistry().end() && --it->second.count == 0) pipelineRegistry().erase(it);
    uses.clear();
}
#endif

void ListImpl::discardNative() {
    if (enc.open) {
        enc.open = false;
        if (nat) nat->close();
    }
    nat.reset();
}

void ListImpl::finish() {
    if (!recording) return;
    recording = false;
    // The last list out releases what a done recording held, if the release is waiting for it; else it stays the
    // releaser's (maybeDone), which reads the count after setting releasePending.
    if (rec->listsRecording.fetch_sub(1, std::memory_order_seq_cst) != 1 ||
        !rec->releasePending.load(std::memory_order_seq_cst))
        return;
    Deferred d;
    {
        DeviceLock l(rec->dev->m_);
        rec->releaseHeld(d);
    }
    runAll(d);
}

bool ListImpl::end() {
    RoleScope role_(Role::Recording);
    RecordingImpl& r = *rec;
    // A list that will not run: its native recording is closed and discarded, then it finishes, and what a stopped
    // recording held may go (releaseHeld). Its end() returns false.
    const auto wontRun = [this] {
        discardNative();
        finish();
        return false;
    };
    if (ended) return false;
    if (!r.live()) return wontRun();
    if (enc.open) {
        r.refuseOnRecorder("end: list " + std::to_string(index) + " has a pass open", true, LayerRule::ListEnd);
        return wontRun();
    }
    if (next != r.graph->lists[index].passCount) {
        r.refuseOnRecorder("end: list " + std::to_string(index) + " has passes not recorded", true, LayerRule::ListEnd);
        return wontRun();
    }
    tlRecording = r.id_;  // what ending the native list raises is the recording's
    if (!nat) nat = std::shared_ptr<NativeList>(r.dev->backend_->list({r.id_, index, r.graph}));  // a list of no pass
    if (nat) nat->end();
    tlRecording = 0;
    if (!r.live()) return wontRun();
    ended = true;
    // After the list's commands and native recording: submit reads them once it counts every list ended (acquire).
    r.listsEnded_[r.derived->segmentOfList[index]].fetch_add(1, std::memory_order_release);
    finish();  // its native recording is ended: nothing more of it reads what its recording holds
    return true;
}

// ---- The device -----------------------------------------------------------------------------------------------------

DeviceImpl::DeviceImpl(std::unique_ptr<BackendImpl> b, const DeviceOptions& o, DeviceFacts f, DeviceClass c)
    : backend_(std::move(b)), opts_(o), facts_(std::move(f)), class_(c), api_(apiOf(c)) {
    backend_->core = this;
    if (!opts_.reclaimIdleMs) opts_.reclaimIdleMs = defaultReclaimIdleMs(c);
    const uint64_t total = facts_.limits.memoryBudget ? facts_.limits.memoryBudget : (uint64_t(4) << 30);
    auto pick = [](uint64_t set, uint64_t dflt) { return set ? set : dflt; };
    resident_ = std::make_unique<BudgetImpl>(this, "resident", pick(o.budgets.resident, total / kOtherShare), nullptr);
    derived_ = std::make_unique<BudgetImpl>(this, "derived", pick(o.budgets.derived, total / kOtherShare), nullptr);
    derived_->productsMore = products::kDerivedMore;
    frame_ = std::make_unique<BudgetImpl>(this, "frame", pick(o.budgets.frame, total / kFrameShare), nullptr);
    if (!o.budgets.frame) defaultFrameLimit_ = total / kFrameShare;
    surface_ = std::make_unique<BudgetImpl>(this, "surface", pick(o.budgets.surface, total / kOtherShare), nullptr);
    m_.onRelease(&DeviceImpl::decideHook, this);
    // A mutated device keeps to its own memory unless it is the queue's that it mutates: a full dependency before each
    // graph would hide what the others drop.
    const bool asIs = !opts_.poison && !opts_.guard && (opts_.mutation == Mutation::None || opts_.mutation == Mutation::QueueMemory);
    queueTurns_ = std::clamp(opts_.queueChunks, 1u, DeviceOptions::kMostQueueChunks);
    // As it does the dependencies that shared places add: the others would hide behind them.
    shareOn_ = opts_.shareMemory && !opts_.poison && !opts_.guard && (opts_.mutation == Mutation::None || opts_.mutation == Mutation::SharedMemory);
    opts_.shareMemory = shareOn_;
    const char* queue = std::getenv("PALLADION_GPU_QUEUE_MEMORY");
    queueOn_ = asIs && opts_.queueMemory.value_or(queue && std::string_view(queue) == "1");
    opts_.queueMemory = queueOn_;
    window_.resize(completions::kWindow);
    failures_.resize(completions::kFailures);
    // What the system leaves is met before the first frame: the limits say nothing of it.
    if (const std::optional<BackendImpl::MemoryBudget> system = backend_->memoryBudget()) {
        std::string said;
        {
            DeviceLock l(m_);
            (void)followSystemBudget(*system, said);  // nothing is idle yet
            systemRead_ = *system, budgetReadAt_ = std::chrono::steady_clock::now();
            budgetReadDue_ = budgetReadAt_ + kBudgetReadEvery;
        }
        if (!said.empty()) std::fprintf(stderr, "palladion gpu: %s\n", said.c_str());
    }
    if (opts_.reclaimThread) reclaimer_ = std::thread([this] { reclaimLoop(); });
    backend_->watchSystemMemory();  // reports into the core: never under its lock
}

// Closed by its owner after wait(mark()) has returned, with no call into it in flight and no recording left (gpu.h,
// Device): an undelivered submission or a recording still alive is fatal, by name. Then, on this one thread:
//  1. Under the lock, closing is set: from here no room waiter is called and nothing deferred runs; what a credit or
//     a destructor defers is kept and destroyed outside the lock. The reclaim thread is told to stop.
//  2. Still under the lock, the room waiters (into what is kept) and the queued uploads are detached.
//  3. Outside the lock, the reclaim thread is joined; the uploads go (their ranges' last handles credit the resident
//     budget, which wakes no one, and their copies give their command buffers back while the backend can take them),
//     then what was kept, repeatedly until none is left: a capture owning a last handle credits from its destruction,
//     never inside a list being iterated.
//  4. The backend shuts down, and everything the device still holds is freed (the retire list, kept images, staging,
//     the pools' idle chunks). Last, the backend stops naming the core.
DeviceImpl::~DeviceImpl() {
    std::vector<Upload> queued;
    {
        // wait returns as soon as its submission is delivered, and the delivering thread lets go of the submission after
        // that: the last handle of a recording, or of its frame, may still be that thread's. This device's own delivery
        // alone is not waited for on its own thread; a callback of another device's waits as any thread does.
        DeviceUniqueLock l(m_);
        l.waitOn(cv_, [&] { return !delivering_ || deliverer_ == std::this_thread::get_id(); });
    }
    {
        DeviceLock l(m_);
        const char* what = nullptr;
        size_t n = 0;
        if (!subs_.empty()) what = "submissions not yet delivered (wait for Device::mark() first)", n = subs_.size();
        else if (recordingsAlive_) what = "recordings still alive (let every recording go first)", n = recordingsAlive_;
        if (what) {
            std::fprintf(stderr, "palladion gpu: a device closed with %zu %s\n", n, what);
            std::abort();
        }
        m_.close();
        stopping_ = true;
        reclaimCv_.notify_all();
        for (Waiter& w : waiters_) m_.defer(std::move(w.fn));  // discarded: a closing device calls no waiter
        waiters_.clear();
        queued.swap(queuedUploads_);
    }
    if (reclaimer_.joinable()) reclaimer_.join();
    // Copies recorded and never submitted give their command buffers back while the backend can take them; their
    // staging is freed with the rest below.
    std::vector<Allocation> queuedStaging;
    for (Upload& u : queued) queuedStaging.push_back(u.staging);
    queued.clear();
    m_.destroyDiscarded();
    backend_->shutdown();
    // Everything the device holds is freed directly: nothing is in flight.
    std::vector<Retired> all;
    all.swap(retired_);
    for (auto& [chunk, v] : keptImages_)
        for (const KeptImage& k : v) all.push_back({{}, k.texture});
    keptImages_.clear();
    for (auto& [serial, a] : uploadsInFlight_)
        for (Upload& u : a) all.push_back({u.staging});
    for (const Allocation& a : queuedStaging) all.push_back({a});
    std::vector<KeptMemory::Entry> kept;
    kept_.takeOut([](const KeptMemory::Entry&) { return true; }, kept);
    for (const KeptMemory::Entry& e : kept)
        if (e.image) all.push_back({{}, e.image});
    for (const KeptMemory::Entry& e : kept) all.push_back({e.alloc});
    for (const auto& [root, chunks] : products_)
        for (const Arena& c : chunks.shared) all.push_back({c.alloc});  // of shares whose image has just been retired
    for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) {
        for (const auto& c : b->pool.idle.takeAll()) all.push_back({c.alloc});
        for (const auto& c : std::exchange(b->pool.claimed, {})) all.push_back({c.alloc});
    }
    freeNow(all);  // after wait(mark()): nothing is held by a submission any more
    (void)backend_->takeReleasedHere();  // published to no one: the core goes
    // The core's state goes now: what the backend reports from here (a validation layer's findings at its own close)
    // reaches no core.
    backend_->core = nullptr;
}

// ---- The frame pool -------------------------------------------------------------------------------------------------

bool DeviceImpl::takeChunk(BudgetImpl* root, MemKind kind, uint64_t size, Allocation& out, Growth* need, Took& took) {
    FramePool& p = root->pool;
    FramePool::Chunk c;
    // This call's own, made for this retry (makeChunk): counted in `held` already, outside the idle set.
    if (takeClaimed(root, kind, size, 0, c)) {
        out = c.alloc;
        return true;
    }
    Call* call = tlCall;
    // The one decision, for the one part (gpu.h, "Release", "Room"): a Batch it schedules is performed by the
    // placement's retry (its owner waits for the completed frees, a marked change).
    uint64_t parts[4] = {};
    parts[size_t(kind)] = size;
    // A frame admitted without loans takes none here either (gpu.h, Reservation::noLoan): where a larger idle chunk
    // would be lent, its decision is the batch that retires it, or the wait on frees already started.
    const bool loan = !(took.frame && took.frame->noLoan_);
    if (!loan) {  // counted before the decision retires anything: what the loan would have answered
        const needplan::Plan lent = needplan::decide(parts, IdleLookup{&p.idle, p.idle.bytes()}, p.held, p.retiring, root->limit(), true);
        if (lent.outcome == needplan::Outcome::Commit && lent.step[size_t(kind)] == needplan::Step::Loan)
            inst.loansDeclined.fetch_add(1, std::memory_order_relaxed);
    }
    const needplan::Plan pl = decideRoom(root, parts, loan);
    const needplan::Step step = pl.outcome == needplan::Outcome::Commit ? pl.step[size_t(kind)] : needplan::Step::None;
    auto take = [&] {
        out = c.alloc;
        out.speculative = false;  // taken: a refused placement's chunk is used now
        if (!c.fresh) ++p.reused;
        return true;
    };
    switch (step) {
        case needplan::Step::Exact:
            if (p.idle.takeExact(kind, size, took.frame ? took.frame->asked_ : FramePool::Asked{}, c)) return take();
            break;
        case needplan::Step::Loan:  // at the bound: the smallest of its kind that holds it
            if (p.idle.takeAtLeast(kind, size, c)) return take();
            break;
        case needplan::Step::Fresh: {
            // What this call's makeChunk met is reported, not made again (record(), Frame::stream).
            if (call && call->met != Call::Met::None) {
                took.fail = AllocFail::Physical;
                return false;
            }
            const bool inSpan = call && call->entered;  // a maker already: the gate is its own
            if (!inSpan && !gateAvailable()) {
                took.fail = AllocFail::Gate;
                return false;
            }
            // The gate form: the frame's lineage for this fresh part, held back while nothing it reads moved.
            const FrameImpl::WaitChunk key{kind, size, took.frame ? took.frame->reqKey_ : FrameRequest{}};
            if (!inSpan && took.frame && frameHeld(*took.frame, key)) {
                took.fail = AllocFail::Standing;
                return false;
            }
            if (need && call) {
                // Room for the make's claim, taken before anything is recorded or reserved (claim): once the chunk is
                // made, its two records are pushed into capacity already there, so no throw can leave it owned by no
                // one. Each reservation counted in `growing` pushes at most one claim, so the pool's list needs room
                // for its claims plus every make in flight, this one included; this thread's list needs one more.
                // First, so a throw here leaves nothing behind: no lineage entered, no maker, no reservation.
                p.claimed.reserve(p.claimed.size() + p.growing + 1);
                if (tlClaims) tlClaims->reserve(tlClaims->size() + 1);
            }
            // A gated entry records the frame's lineage; it holds only once the device refuses it (exitCall; the
            // fallback below), so a served one leaves the frame's next request an arrival. Nothing from here to the
            // reservation's `return false` can throw, so the record is always the call's to undo (`lineageFrame`).
            const bool enters = !inSpan && took.frame && pressureState_.gated;
            if (enters) frameEntered(*took.frame, key);
            // The attempt ends the request's lineage unless the device refuses it: a gated entry's own, or an earlier
            // gated entry's that a Normal attempt of the same request meets (a served, unclaimed or undone make ends it).
            const bool ends = enters || (!inSpan && took.frame && took.frame->linEntered_ && took.frame->linKey_ == key);
            if (need && call) {
                if (!inSpan)
                    call->entered = true, call->entry = enterMaker(took.frame ? took.frame->budget_ : root, true),
                    call->facts.committed(atCommit(root));
                if (ends)
                    call->lineageFrame = took.frame, call->linKey = key, call->linE2 = took.frame->linE2_,
                    call->linE3 = took.frame->linE3_;
                // The request this reservation is for: what makeChunk's refusal or a cut is reported for.
                if (took.frame) call->facts.making(took.frame->budget_, took.needs, took.frame, kind, size);
                p.hold(kind, size);  // counted from now: no other call takes the room while this one is made
                ++p.growing;
                *need = {root, kind, size, root->marksLocked()};
                call->pending = *need;
                return false;
            }
            // The in-lock fallback (another call took this one's made chunks each time): a maker whose entry and exit
            // are this hold, or, within the call's maker span, part of it.
            if (!inSpan)
                took.ownMaker = true, took.entry = enterMaker(took.frame ? took.frame->budget_ : root, true),
                took.at = atCommit(root);
            parkAt(ParkPoint::Growth);
            const bool ok = alloc(kind, size, out);  // refused: pressure is marked
            if (ok) p.hold(kind, size), ++p.chunks, ++p.made, p.textureMade += kind == MemKind::Textures;
            if (took.ownMaker) leaveMaker(took.entry, ok ? needplan::Exit::Published : needplan::Exit::Refused, 0);
            if (ok && ends) took.frame->linEntered_ = false;  // served: the request's lineage ends
            if (ok) return true;
            if (!took.ownMaker && call) {  // within the call's maker span: its exit answers it, for this request
                call->met = Call::Met::Device;
                if (took.frame) call->facts.making(took.frame->budget_, took.needs, took.frame, kind, size);
            }
            took.fail = AllocFail::Physical;
            return false;
        }
        case needplan::Step::None:
            took.fail = AllocFail::Bound;
            took.batched = pl.outcome == needplan::Outcome::Batch, took.shortfall = pl.shortfall;
            return false;
    }
    assert(false && "a step needplan::decide chose found nothing to take");
    return false;
}

bool DeviceImpl::makeChunk(Growth& g) {
    Call* call = tlCall;
    assert(call && "a chunk made for a retry outside a placement call");
    parkAt(ParkPoint::Reserved);  // testing: its room reserved, its make not begun (a limit cut may land here)
    {
        // A limit lowered below the pool since the room was reserved: no new chunk until the pool is within it
        // (Budget::setLimit). The reservation goes back, a marked change, and the call's retry reports the cut.
        DeviceLock l(m_);
        FramePool& p = g.root->pool;
        if (p.held > g.root->limit()) {
            --p.growing, p.unhold(g.kind, g.size);
            call->pending = {};
            g.root->rollBack(0);  // its pool room back: a marked change
            call->met = Call::Met::Cut;
            call->facts.cut(g.marks);
            return false;
        }
    }
    parkAt(ParkPoint::Growth);
    Allocation a;
    const bool ok = backend_->allocate(g.kind, g.size, a);  // a throw: the call's exit gives the reservation back
    if (ok) countBackendAlloc(g.kind);
    parkAt(ParkPoint::Made);  // testing: its answer held before the lock is taken again
    {
        DeviceLock l(m_);
        FramePool& p = g.root->pool;
        --p.growing;
        call->pending = {};
        if (!ok) {
            // The room it held in the pool comes back: a released reservation, a marked change. The call's retry
            // reports the device's refusal; its exit answers it.
            p.unhold(g.kind, g.size);
            notePressure();
            g.root->rollBack(0);
            call->met = Call::Met::Device;
            return false;
        }
        // Made: its chunk is the grower's, whose retry takes it; no one else is answered by it (no change marked).
        a.kind = g.kind;
        ++p.chunks, ++p.made, p.textureMade += g.kind == MemKind::Textures;
        // The retry's, outside the idle set: no other call takes it and no reclaim step frees it (ClaimScope).
        if (!claim(g.root, a)) giveChunk(g.root, a, FramePool::Asked{}, true);
    }
    parkAt(ParkPoint::Claimed);  // testing: published, its retry not yet begun
    return true;
}

void DeviceImpl::giveChunk(BudgetImpl* root, const Allocation& a, const FramePool::Asked& asked, bool fresh) {
    if (!a.id) return;
    root->marked();  // a chunk lent or claimed goes idle: room a waiter's decision may take or retire
    root->pool.idle.push(a, fresh, asked);
    if (idleLocked()) reclaimCv_.notify_all();
}

// ---- Kept images ----------------------------------------------------------------------------------------------------

uint64_t DeviceImpl::takeImage(uint64_t chunk, uint64_t offset, const TextureDesc& d) {
    auto it = keptImages_.find(chunk);
    if (it == keptImages_.end()) return 0;
    auto& v = it->second;
    for (size_t i = v.size(); i-- > 0;)
        if (v[i].offset == offset && v[i].desc == d) {
            const uint64_t t = v[i].texture;
            v.erase(v.begin() + std::ptrdiff_t(i));
            --keptCount_;
            return t;
        }
    return 0;
}

void DeviceImpl::keepImage(uint64_t chunk, uint64_t offset, const TextureDesc& d, uint64_t texture) {
    auto& v = keptImages_[chunk];
    v.push_back({offset, d, texture});
    ++keptCount_;
    if (v.size() > kKeptPerChunk) {
        retire({{}, v.front().texture});
        v.erase(v.begin());
        --keptCount_;
    }
}

void DeviceImpl::retireImagesOf(uint64_t chunk, std::vector<Retired>& out) {
    auto it = keptImages_.find(chunk);
    if (it == keptImages_.end()) return;
    for (const KeptImage& k : it->second) out.push_back({{}, k.texture});
    keptCount_ -= it->second.size();
    keptImages_.erase(it);
}

// ---- Staging --------------------------------------------------------------------------------------------------------

// Few sizes, so that the copies of a steady loop find theirs: the frame pool's, from 64 KiB, and no more than the device's
// largest allocation for a copy that is within it (as memoryFor).
uint64_t DeviceImpl::stagingClass(uint64_t bytes) const {
    const uint64_t c = framepool::chunkSize(std::max<uint64_t>(bytes, uint64_t(64) << 10));
    const uint64_t most = facts_.limits.maxSlotBytes;
    return most && bytes <= most ? std::min(c, most) : c;
}

bool DeviceImpl::takeStaging(uint64_t size, Allocation& out) {
    if (!kept_.take(MemKind::Staging, size, out)) return false;
    stagingIdle_ -= size, stagingUsed_ += size;
    ++stagingReused_;
    boundStaging();
    return true;
}

void DeviceImpl::giveStaging(const Allocation& a) {
    if (!a.id) return;
    kept_.push({a, nullptr, 0, activeNow()});
    stagingIdle_ += a.bytes, stagingUsed_ -= a.bytes;
    boundStaging();
    if (idleLocked() || kept_.size() == 1) reclaimCv_.notify_all();  // its trim, or its age, is the thread's to wait for
}

// Under the lock, as staging is taken, made or given back: all of it stays within the most that copies had at once
// lately, which is what a steady loop comes back to however many frames it has in flight, or within the floor of a trim.
// The longest idle goes.
void DeviceImpl::boundStaging() {
    if (const KeptMemory::Time now = activeNow(); now - stagingPeakSince_ >= keptFor()) {
        stagingPeakBefore_ = now - stagingPeakSince_ < 2 * keptFor() ? stagingPeak_ : 0;
        stagingPeak_ = 0, stagingPeakSince_ = now;
    }
    stagingPeak_ = std::max(stagingPeak_, stagingUsed_);
    const uint64_t bound = std::max({framepool::kFloorBytes, stagingPeak_, stagingPeakBefore_});
    if (stagingUsed_ + stagingIdle_ <= bound) return;
    for (KeptMemory::Entry old; stagingUsed_ + stagingIdle_ > bound && kept_.takeOldest(nullptr, false, old);)
        retireKept(old, false, retired_);
    dueHeld_ = true;
    reclaimCv_.notify_all();
}

// ---- Retiring and the reclaim step ----------------------------------------------------------------------------------

void DeviceImpl::retire(Retired r) {
    if (!r.alloc.id && !r.placed && r.entry == kNoTableIndex) return;
    // Never freed here: a freeing driver call is the reclaim step's (the device's reclaim thread, an explicit
    // Device::reclaim, the destructor), so no owner's or frame's thread pays for one, at an idle point or not. The
    // wake below reaches the reclaim thread, whose step takes what is takeable; a device without one frees it at its
    // owner's next Device::reclaim.
    retired_.push_back(r);
    // Nothing reuses what is retired, so its free gains nothing by waiting for an idle point: due now unless a
    // submission still holds it (the reclaim thread's next step takes it, with frames in flight or not).
    if (takeable(r)) dueHeld_ = true;
    reclaimCv_.notify_all();
}

void DeviceImpl::letGo(const Allocation& a, TableIndex entry, BudgetImpl* root, uint64_t charged) {
    // A speculative range (made by a refused call) goes to its free: kept, it would never come back as the return its
    // pending count waits for (needplan::Pressure::pendingSpec). So does a range let go while a wait on the device
    // stands, frames in flight or not: its return is what the wait is for.
    // Under the guard its size is its own, and nothing is kept: a use after it was let go meets no buffer.
    if (!a.id || a.texture || !residentKind(a.kind) || entry != kNoTableIndex || a.speculative || opts_.guard || deviceWaitStands()) {
        Retired r{a};
        r.entry = entry;
        return retire(r);
    }
    // Let go with no frame in flight, off a frame's path: a loop's between two frames, which the next one takes, or
    // what an owner is done with, which a pause tells apart (keptIdleDueLocked).
    const bool idle = role() == Role::Other && framesInFlight_ == 0;
    kept_.push({a, root, charged, activeNow(), idle});  // its charge is the root's still: the bound is judged at the credit
    reclaimCv_.notify_all();
}

std::vector<DeviceImpl::Retired> DeviceImpl::freeNow(const std::vector<Retired>& rs) {
    RoleScope role_(Role::Reclaiming);
    std::vector<Retired> left = rs;  // each one's parts the backend still holds
    uint64_t bytes = 0;
    for (Retired& r : left) r.after = 0, bytes += r.alloc.bytes;  // asked again now: only this answer counts
    // Submits go before each free, unless the frees have fallen behind what is let go: a step that waits frees slower
    // than a busy loop can make, and what waits for its free is in no bound. The next step finds what came meanwhile.
    const bool gives = bytes <= facts_.limits.memoryBudget / kBacklogShare;
    for (Retired& r : left)
        if (r.placed) {
            if (gives) submits_.yield(false);
            r.after = backend_->unplaceTexture(r.placed);
            if (!r.after) r.placed = 0;
        }
    for (Retired& r : left)
        if (r.entry != kNoTableIndex) backend_->releaseTableEntry(r.entry), r.entry = kNoTableIndex;
    for (size_t i = 0; i < left.size(); ++i) {
        Retired& r = left[i];
        if (!r.alloc.id) continue;
        const MemKind kind = r.alloc.kind;
        if (gives) submits_.yield(r.aged);
        parkAt(ParkPoint::Freeing);  // testing: past the submits, its free not yet asked
        const uint64_t before = backend_->releasedHereSoFar();
        const Serial s = backend_->free(r.alloc);
        r.after = std::max(r.after, s);
        if (!s && !backend_->countsReleases()) backend_->releasedHere(r.alloc.bytes, r.alloc.speculative);
        // A first ask answered 0 is released in this step on this thread (at once, or, on Metal, at the step's
        // residency commit below); one asked again only if the backend released it in this call.
        if (!s) {
            countBackendFree(kind);  // the answer that ends it: once for an allocation, however often it was asked
            r.releasedNow = rs[i].after == 0 || backend_->releasedHereSoFar() > before, r.alloc = {};
        }
    }
    backend_->reclaim();
    return left;
}

bool DeviceImpl::heldChunkLocked(const BudgetImpl* root) const { return root->pool.backendHeld != 0; }

// Under the lock: what the backend still held goes back on the retire list, asked again once its `after` is delivered.
void DeviceImpl::keepHeld(const Retired& r) {
    m_.changed();
    retired_.push_back(r);
    if (r.pool) ++r.pool->pool.backendHeld;
    if (r.after <= delivered_) {  // already due: the step frees it, idle or not
        dueHeld_ = true;
        return reclaimCv_.notify_all();
    }
    if (!heldNext_ || r.after < heldNext_) heldNext_ = r.after;
}

bool DeviceImpl::reclaimWorkLocked() const {
    if (pressure_ || criticalDue_ || poolRetired_) return true;
    for (const Retired& r : retired_)
        if (takeable(r)) return true;
    if (kept_.bytes() > trimFloorLocked()) return true;
    for (const BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) {
        uint64_t idle = 0;
        idle += b->pool.idle.bytes();
        if (idle > trimFloorLocked()) return true;
    }
    return false;
}

static_assert(size_t(MemKind::Scratch) == size_t(FrameKind::Scratch) &&
                  size_t(MemKind::Stream) == size_t(FrameKind::Stream) &&
                  size_t(MemKind::Readback) == size_t(FrameKind::Readback) &&
                  size_t(MemKind::Textures) == size_t(FrameKind::Textures) && kFrameKinds == 4,
              "a frame pool's chunk's MemKind indexes Reclaimed::frameBytes");

Reclaimed DeviceImpl::reclaimStep() {
    RoleScope role_(Role::Reclaiming);
    Reclaimed out;
    out.allowed = true;
    std::vector<Retired> todo;
    bool pressureStep = false, trim = false, forSystem = false;
    SystemMemory level = SystemMemory::Normal, heard = level;  // the system's, and of it what the backend heard
    uint64_t idleFreed = 0;  // idle memory this step sent to its free
    Deferred d;
    // The system's budget, asked with no lock held. A reading beside another step's frees is stale: what they gave back
    // may be in it, and acting on it would take that much again. It is read again soon.
    uint64_t frees = 0;
    bool beside = false;
    {
        DeviceLock l(m_);
        frees = freesBegun_, beside = freesInProgress_ != 0;
    }
    const std::optional<BackendImpl::MemoryBudget> system = backend_->memoryBudget();
    std::string budgetSaid;
    {
        DeviceLock l(m_);
        budgetStale_ = system && (beside || frees != freesBegun_);
        const bool over = system && !budgetStale_ && followSystemBudget(*system, budgetSaid);
        out.frameBound = frame_->bound();
        const auto counted = [&](MemKind k) { return over && system->kinds >> int(k) & 1; };
        const auto now = std::chrono::steady_clock::now();
        if (!budgetStale_) {
            const uint64_t before = othersHold();
            systemRead_ = system.value_or(BackendImpl::MemoryBudget{}), budgetReadAt_ = now;
            // The gate holds a refused request back until something returns, and what others give back is such a return (E2).
            if (othersHold() < before) {
                needplan::acknowledged(pressureState_, 1, 0);
                m_.changed();
            }
            const uint64_t left = systemRead_.budget - std::min(systemRead_.budget, systemRead_.used);
            budgetLow_ = system && left < opts_.lowHeadroomBytes.value_or(systemRead_.heap / 16);
        }
        budgetReadDue_ = now + (budgetStale_ ? kStaleReadAgain : kBudgetReadEvery);
        // The device's refusal, or the system's critical level as it arrives: every pool's, spent by this step.
        const bool critical = std::exchange(criticalDue_, false);
        const bool pressure = std::exchange(pressure_, false) || critical;
        trim = idleLocked() && now >= trimDueLocked();
        poolRetired_ = false;
        const uint64_t floor = trimFloorLocked();
        // Given back for the system's sake, not for a need of the device's or its own idle time: said in the log. A trim
        // is, at the critical level (it leaves no floor), and at the warning before the idle time itself has passed.
        level = systemLevelLocked(), heard = systemMemory_.value_or(SystemMemory::Normal);
        for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) b->boundKept();
        forSystem = critical ||
                    (trim && (level == SystemMemory::Critical ||
                              (level == SystemMemory::Warning &&
                               now < idleSince_ + std::chrono::milliseconds(*opts_.reclaimIdleMs))));
        // What the backend still holds stays (Retired::after) until its serial is delivered: one pass, which also finds
        // the next serial a held entry waits for (the delivery that reaches it marks the list due again).
        std::vector<Retired> stay;
        heldNext_ = 0, dueHeld_ = false;
        for (Retired& r : retired_) {
            if (!takeable(r)) {
                if (!heldNext_ || r.after < heldNext_) heldNext_ = r.after;
                stay.push_back(r);
                continue;
            }
            if (r.pool && r.after) --r.pool->pool.backendHeld;  // a held chunk, taken to be asked again
            todo.push_back(r);
        }
        retired_.swap(stay);
        // Idle chunks: every one under the device's pressure, at the trim those beyond the floor (the most recently
        // used stay). Nothing is protected (gpu.h, "Release", "Room").
        for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) {
            FramePool& p = b->pool;
            if (!pressure && !trim && !over) continue;
            uint64_t kept = 0;
            for (const FramePool::Chunk& c : p.idle.takeAll()) {  // the most recent first
                const Allocation a = c.alloc;
                const bool swept = pressure || counted(a.kind);
                if (!swept && (!trim || kept + a.bytes <= floor)) {
                    kept += a.bytes;
                    p.idle.restore(c);
                    continue;
                }
                retireImagesOf(a.id, todo);
                retiredIdle(a);  // an unused chunk a refused placement made: still speculative
                Retired chunk{a};
                chunk.pool = b;  // counted in the pool until it is freed (below)
                chunk.pressed = swept;
                p.retire(a.kind, a.bytes), idleFreed += a.bytes;
                todo.push_back(chunk);
            }
        }
        // Idle staging and kept ranges: freed under the device's pressure, else trimmed to the floor with the pools (a
        // root's mark is no reason: they are no pool's, and freeing them lifts no bound); those the system's
        // budget counts go while the process is over it.
        if (!kept_.empty() && (pressure || trim || over)) {
            uint64_t stays = 0;
            std::vector<KeptMemory::Entry> swept, rest;
            kept_.takeOut([&](const KeptMemory::Entry& e) { return pressure || counted(e.alloc.kind); }, swept);
            for (const bool ahead : {false, true})  // what was used stays before what was made ahead
                kept_.takeOut(
                    [&](const KeptMemory::Entry& e) {
                        if (e.ahead != ahead) return false;
                        const bool goes = trim && stays + e.alloc.bytes > floor;
                        if (!goes) stays += e.alloc.bytes;
                        return goes;
                    },
                    rest);
            for (const KeptMemory::Entry& e : swept) retireKept(e, true, todo), idleFreed += e.alloc.bytes;
            for (const KeptMemory::Entry& e : rest) retireKept(e, false, todo), idleFreed += e.alloc.bytes;
        }
        // What owners let go with no frame in flight: after a pause, or at once for an owner that asks here itself.
        if (const auto due = keptIdleDueLocked(); due && (now >= *due || !tlReclaimThread)) {
            std::vector<KeptMemory::Entry> let;
            kept_.takeOut([](const KeptMemory::Entry& e) { return e.idle; }, let);
            for (const KeptMemory::Entry& e : let) retireKept(e, false, todo), idleFreed += e.alloc.bytes;
        }
        // What was kept too long goes at every step: one of them on the device's own thread, whose next step takes the
        // next, so that a need that comes meanwhile is met first.
        const KeptMemory::Time old = activeNow() - keptFor();
        for (size_t n = tlReclaimThread ? 1 : kept_.size(); n && kept_.oldest() && kept_.oldest()->since <= old; --n) {
            const KeptMemory::Entry e = kept_.takeOldest();
            retireKept(e, false, todo), idleFreed += e.alloc.bytes;
            todo.back().aged = true;
        }
        // A pressure step is one that starts a qualifying free (a batch's, a lowered limit's, the device's mark):
        // an entry asked again (Retired::after set) is an acknowledgement, another call's (gpu.h, Reclaimed).
        for (const Retired& r : todo) pressureStep |= r.pressed && r.after == 0;
        if (!todo.empty()) ++freesInProgress_, ++freesBegun_;
    }
    // Images before the chunks they sit in, entries, then memory (freeNow's order), outside the lock.
    std::vector<Retired> left;
    if (!todo.empty()) left = freeNow(todo);
    parkAt(ParkPoint::Freed);  // testing: its frees made, the lock not yet taken again
    {
        DeviceLock l(m_);
        if (!todo.empty()) {
            m_.changed();
            if (!--freesInProgress_) freesEnded_.notify_all();
        }
        // Only what was freed counts and makes room: what the backend still holds goes back on the retire list, and a
        // pool's chunk (an idle staging buffer) stays counted in its pool until it is freed. What this call counts is
        // what this step released on this thread, whoever started its free (gpu.h, Reclaimed::freed): an entry asked
        // before (Retired::after set when it was taken) and released now counts as well, one another thread released
        // (a parked removal) is acknowledged and counts nowhere; one the backend holds after this call's first ask is
        // deferred (a frame pool's chunk, by kind). Speculative memory counts apart.
        uint64_t freed = 0;
        for (size_t i = 0; i < todo.size(); ++i) {
            const Retired& r = todo[i];
            const bool started = r.after == 0;
            const uint64_t bytes = r.alloc.id ? r.alloc.bytes : 0;
            if (left[i].after) {
                keepHeld(left[i]);
                if (started && r.pool) out.deferredBytes[size_t(r.alloc.kind)] += bytes;
                continue;
            }
            ++freed;
            if (r.pool) {
                FramePool& p = r.pool->pool;
                p.unhold(r.alloc.kind, r.alloc.bytes), --p.chunks, ++p.freed, p.textureFreed += r.alloc.kind == MemKind::Textures;
                p.retired(r.alloc.kind, r.alloc.bytes);
                r.pool->marked();  // a free completed: a marked change under its root (gpu.h, "Release", "Room")
            }
            if (r.staging) stagingHeld_ -= r.alloc.bytes;
            if (r.products && r.alloc.id) r.products->products.held -= r.holds(), r.products->products.leaving -= r.holds();
            if (r.place) placeCleared(r.products, r.place);
            if (!left[i].releasedNow) continue;
            if (r.pool) ++out.frameChunks;
            if (r.alloc.speculative) out.speculativeBytes += bytes;
            else if (r.pool) out.frameBytes[size_t(r.alloc.kind)] += bytes;
            else if (r.staging) out.stagingBytes += bytes;
            else if (r.kept) out.keptBytes += bytes;
            else out.retiredBytes += bytes;
        }
        (pressureStep ? pressureFrees_ : idleFrees_) += freed;
        ++reclaimRuns_;
        if (trim) idleStepDone_ = true;
        // Device memory came back where the backend released it; a pool's held count fell (decide() answers both).
        if (freed) m_.changed();
        noteReleases();
    }
    runAll(d);
    // So that a slow first frame after a pause can be explained: its memory is made again. The bytes are those this step
    // sent to their free; the backend may hold some until the work in flight ends.
    if (forSystem && idleFreed && level != heard)
        std::fprintf(stderr,
                     "palladion gpu: the system leaves this process %.1f MiB of device memory beyond the %.1f MiB it holds: "
                     "giving back %.1f MiB of idle memory\n",
                     double(system->budget - std::min(system->budget, system->used)) / double(1u << 20),
                     double(system->used) / double(1u << 20), double(idleFreed) / double(1u << 20));
    else if (forSystem && idleFreed)
        std::fprintf(stderr,
                     "palladion gpu: the system's memory is at its %s level: giving back %.1f MiB of idle memory\n",
                     level == SystemMemory::Critical ? "critical" : "warning", double(idleFreed) / double(1u << 20));
    if (!budgetSaid.empty()) std::fprintf(stderr, "palladion gpu: %s\n", budgetSaid.c_str());
    out.pressure = pressureStep;
    return out;
}

void DeviceImpl::reclaimLoop() {
    tlReclaimThread = true;
    DeviceUniqueLock l(m_);
    while (!stopping_) {
        // A held free that is due runs now, idle or not; a root's held mark only when something under it is idle (a
        // mark with nothing to free runs no step: the chunk that goes idle under it wakes this thread). None of these
        // is a reason to trim: the step judges the idle time itself.
        const bool trimmable = idleLocked() && (!idleStepDone_ || reclaimWorkLocked());
        // The next step due by the clock, if any: the idle time's, one to read what the system's budget leaves an idle
        // device, or a lowered bound's to follow that budget.
        std::optional<std::chrono::steady_clock::time_point> next;
        if (trimmable) next = trimDueLocked();
        if (trimmable && backend_->tellsMemoryBudget() && reclaimWorkLocked()) next = std::min(*next, headroomDueLocked());
        if (budgetStale_ || frame_->systemBound != BudgetImpl::kNotLowered)
            next = next ? std::min(*next, budgetReadDue_) : budgetReadDue_;
        for (const auto due : {keptDueLocked(), keptIdleDueLocked()})
            if (due) next = next ? std::min(*next, *due) : *due;
        if (pressure_ || criticalDue_ || dueHeldLocked() || poolRetired_ ||
            (next && std::chrono::steady_clock::now() >= *next)) {
            l.unlock();
            l.runTaken();
            reclaimStep();
            l.lock();
            continue;
        }
        if (next) {
            l.waitUntil(reclaimCv_, *next);
            continue;
        }
        l.waitOn(reclaimCv_);
    }
}

Outstanding DeviceImpl::outstanding() const {
    DeviceLock l(m_);
    Outstanding o;
    o.pendingFrees = retired_.size() + freesInProgress_;  // as nothingBack counts them
    o.makersInFlight = pressureState_.makers;
    for (const BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()})
        o.idleBytes += b->pool.idle.bytes();
    o.stagingBytes = stagingHeld_;
    o.spareRanges = kept_.size(), o.spareBytes = kept_.bytes();
    o.systemHeap = systemRead_.heap, o.systemOthers = othersHold(), o.systemUsed = budgetStale_ ? 0 : systemRead_.used;
    return o;
}

ReclaimStats DeviceImpl::reclaimStats() const {
    DeviceLock l(m_);
    ReclaimStats st;
    st.runs = reclaimRuns_, st.pressureFrees = pressureFrees_, st.idleFrees = idleFrees_;
    st.retired = retired_.size(), st.keptImages = keptCount_;
    st.stagingBytes = stagingHeld_, st.stagingIdleBytes = stagingIdle_;
    st.stagingMade = stagingMade_, st.stagingReused = stagingReused_;
    st.yieldedToSubmits = submits_.yields;
    st.framesInFlight = framesInFlight_;
    st.systemBudget = systemRead_.budget, st.systemUsed = systemRead_.used, st.systemHeap = systemRead_.heap;
    return st;
}

Reclaimed DeviceImpl::reclaim() {
    if (framePath(role())) {
        raise(layerIncident(LayerRule::Reclaim,
                            "Device::reclaim called on a thread that is recording, committing, submitting or delivering"));
        return {};
    }
    const bool within = role() == Role::Reclaiming;  // a ticket called by a step of this thread's, whose free it is
    Reclaimed out = reclaimStep();
    // Another thread's step may be freeing what a refused call made: no return, so its end calls no ticket for the
    // device (gpu.h, Reclaimed), and an owner that reads outstanding() meanwhile would wait for a call that never comes.
    // Nor does the end of what that step hands back as held by a submission delivered by now: that is asked again here.
    while (!within) {
        {
            DeviceUniqueLock l(m_);
            l.waitOn(freesEnded_, [&] { return !freesInProgress_; });
            if (std::ranges::none_of(retired_, [&](const Retired& r) { return takeable(r); })) break;
        }
        const Reclaimed more = reclaimStep();
        out.pressure |= more.pressure, out.frameBound = more.frameBound;
        for (size_t k = 0; k < kFrameKinds; ++k)
            out.frameBytes[k] += more.frameBytes[k], out.deferredBytes[k] += more.deferredBytes[k];
        out.frameChunks += more.frameChunks, out.stagingBytes += more.stagingBytes, out.keptBytes += more.keptBytes;
        out.retiredBytes += more.retiredBytes, out.speculativeBytes += more.speculativeBytes;
    }
    return out;
}

ProductMemoryStats DeviceImpl::productMemory(const Budget& budget) const {
    DeviceLock l(m_);
    const BudgetImpl* const root = static_cast<const BudgetImpl&>(budget).root();
    const ProductsHeld& h = root->products;
    ProductMemoryStats st;
    st.held = h.held, st.kept = h.kept, st.leaving = h.leaving, st.charged = h.charged;
    st.hold = root->productsHold(), st.past = root->productsPast();
    if (const auto it = products_.find(const_cast<BudgetImpl*>(root)); it != products_.end()) {
        st.pending = it->second.pending.size();
        for (const Arena& c : it->second.shared) {
            ++st.chunks, st.chunkBytes += c.alloc.bytes;
            for (const auto& [at, bytes] : c.free) st.gapBytes += bytes;
        }
    }
    return st;
}

FramePoolStats DeviceImpl::framePool() const {
    DeviceLock l(m_);
    const FramePool& p = frame_->pool;
    FramePoolStats st;
    st.chunks = p.chunks, st.bytes = p.held, st.made = p.made, st.freed = p.freed, st.reused = p.reused;
    st.textureMade = p.textureMade, st.textureFreed = p.textureFreed;
    st.limit = frame_->limit(), st.bound = frame_->bound();
    st.idleChunks = p.idle.size(), st.idleBytes = p.idle.bytes();
    return st;
}

Serial DeviceImpl::finished() const {
    DeviceLock l(m_);
    return delivered_;
}

CompletionStats DeviceImpl::completions() const {
    DeviceLock l(m_);
    CompletionStats st;
    st.held = std::min<uint64_t>(delivered_, completions::kWindow);
    st.capacity = window_.capacity();
    st.failuresHeld = failuresHeld_;
    st.forgotten = forgotten_;
    return st;
}

void DeviceImpl::keep(const Completion& c) {
    window_[c.serial % completions::kWindow] = c;
    if (c.outcome == Outcome::Completed) return;
    if (failuresHeld_ == completions::kFailures) {
        forgotten_ = failures_[failuresHead_].serial;
        failuresHead_ = (failuresHead_ + 1) % completions::kFailures;
        --failuresHeld_;
    }
    FailureKept& k = failures_[(failuresHead_ + failuresHeld_) % completions::kFailures];
    k.serial = c.serial, k.outcome = c.outcome, k.incidents = c.incidents, k.what = c.what;
    ++failuresHeld_;
}

Completion DeviceImpl::answer(Serial serial) const {
    if (serial + completions::kWindow > delivered_) return window_[serial % completions::kWindow];
    // Past the window: the retained failures are in serial order.
    size_t lo = 0, hi = failuresHeld_;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (failures_[(failuresHead_ + mid) % completions::kFailures].serial < serial) lo = mid + 1;
        else hi = mid;
    }
    Completion c;
    c.serial = serial;
    if (lo < failuresHeld_) {
        const FailureKept& k = failures_[(failuresHead_ + lo) % completions::kFailures];
        if (k.serial == serial) {
            c.outcome = k.outcome, c.incidents = k.incidents, c.what = k.what;
            return c;
        }
    }
    if (serial <= forgotten_)
        throw SerialForgotten(serial, "serial " + std::to_string(serial) + " is older than the last " +
                                          std::to_string(completions::kWindow) + " delivered and at or below serial " +
                                          std::to_string(forgotten_) +
                                          ", the newest failure forgotten: how it ended is no longer known");
    return c;
}

std::shared_ptr<const Layout> DeviceImpl::layoutFor(const PassGraph& g) {
    Hash128 key;
    std::shared_ptr<const Derivation> base = Memo::process().get(g, api_, &key);
    const auto footprint = [this](const SlotDecl& sd) -> Life {
        if (sd.kind != SlotKind::Texture) return {0, 0, alignUp(sd.bytes), kAlign};
        if ((sd.texture.usage & kTexTransient) && class_ == DeviceClass::AppleTile) return {};
        const TextureFootprint fp = backend_->footprint(sd.texture);
        return {0, 0, alignUp(std::max(fp.bytes, textureBytes(sd.texture))), std::max<uint64_t>(fp.align, kAlign)};
    };
    if (!(shareOn_ || queueOn_) || !base->invalid.empty()) return layoutOf(g, std::move(base), footprint, {}, false);
    key.hi = shapeMix(key.hi, g.pieces);
    for (const SlotDecl& sd : g.slots) {
        key.lo = shapeMix(key.lo, sd.bytes);
        if (sd.kind == SlotKind::Texture)
            for (uint64_t v : textureWords(sd.texture)) key.lo = shapeMix(key.lo, v);
        key.hi = shapeMix(key.hi, key.lo);
    }
    {
        std::lock_guard<LeafMutex> l(layoutsM_);
        if (auto it = layouts_.find(key); it != layouts_.end()) return it->second;
    }
    const std::vector<uint8_t> queued = queueSlots(g);
    std::vector<LifeClass> of(g.slots.size(), LifeClass::Apart);
    for (size_t s = 0; s < g.slots.size(); ++s)
        if (shares(g.slots[s])) of[s] = !queued.empty() && queued[s] ? LifeClass::Queue : shareOn_ ? LifeClass::Frame : LifeClass::Apart;
    std::shared_ptr<const Layout> made = layoutOf(g, base, footprint, std::move(of), shareOn_, facts_.limits.textureBorder);
    if (opts_.mutation == Mutation::SharedMemory) {  // the places without what they ask for
        auto bare = std::make_shared<Layout>(*made);
        bare->derived = base, made = std::move(bare);
    }
    constexpr size_t kLayouts = 256;  // of the frames in flight, and of a loop's few shapes
    std::lock_guard<LeafMutex> l(layoutsM_);
    if (layouts_.emplace(key, made).second) layoutsAge_.push_back(key);
    if (layoutsAge_.size() > kLayouts) layouts_.erase(layoutsAge_.front()), layoutsAge_.pop_front();
    return made;
}

Reservation DeviceImpl::need(const PassGraph& g) {
    Reservation r = needOf(g, class_);
    r.textures = 0;
    const std::shared_ptr<const Layout> at = layoutFor(g);
    for (size_t s = 0; s < g.slots.size(); ++s)
        if (at->of[s] != LifeClass::Apart && g.slots[s].kind != SlotKind::Texture) r.scratch -= alignUp(g.slots[s].bytes);
    for (const LifeClass c : {LifeClass::Frame, LifeClass::Queue}) {
        const Layout::Block &bytes = at->blockOf(c, LifeKind::Bytes), &textures = at->blockOf(c, LifeKind::Textures);
        (c == LifeClass::Queue ? r.queueScratch : r.scratch) += bytes.bytes;
        (c == LifeClass::Queue ? r.queueTextures : r.textures) += textures.bytes + (std::max(textures.align, kAlign) - kAlign);
    }
    for (const SlotDecl& sd : g.slots) {
        if (sd.own != Ownership::FrameLocal || sd.carried || sd.kind != SlotKind::Texture) continue;
        if (at->of[size_t(&sd - g.slots.data())] != LifeClass::Apart) continue;
        if ((sd.texture.usage & kTexTransient) && class_ == DeviceClass::AppleTile) continue;
        const TextureFootprint fp = backend_->footprint(sd.texture);
        // At least its bytes (no API promises a driver's size is at least the texels').
        // Placed at its alignment: at most align - 1 bytes before it stay free in the arena.
        r.textures += alignUp(std::max(fp.bytes, textureBytes(sd.texture))) + (std::max<uint64_t>(fp.align, kAlign) - kAlign);
    }
    // Within the border no texture is moved for it. Past it, record places them in this order in the frame's one chunk of
    // them (takeFit), so what it needs is the end of the last of them there: a chunk that holds it places each where one
    // without end does.
    const uint64_t border = facts_.limits.textureBorder;
    if (border && r.textures > border) {
        std::vector<Arena> chunk(1);
        chunk[0].alloc.kind = MemKind::Textures, chunk[0].free[0] = UINT64_MAX;
        for (const Place& p : placesOf(g, *at, queueSlots(g))) {
            if (p.kind != MemKind::Textures) continue;
            const uint64_t size = alignUpSat(p.bytes);
            int arena = -1;
            uint64_t offset = 0;
            if (!size) continue;
            const bool fits = takeFit(chunk, p.kind, size, std::max<uint64_t>(p.align, kAlign), border, arena, offset);
            r.textures = fits ? std::max(r.textures, offset + size) : UINT64_MAX;
        }
    }
    return r;
}

// ---- The queue's memory ---------------------------------------------------------------------------------------------

std::vector<uint8_t> DeviceImpl::queueSlots(const PassGraph& g) {
    std::vector<uint8_t> in;
    if (!queueOn_) return in;
    for (size_t s = 0; s < g.slots.size(); ++s) {
        const SlotDecl& sd = g.slots[s];
        if (sd.own != Ownership::FrameLocal || sd.carried || sd.kept || sd.recorded) continue;
        if (sd.kind == SlotKind::Texture ? (sd.texture.usage & kTexTransient) && class_ == DeviceClass::AppleTile
                                         : sd.kind != SlotKind::Bytes || sd.memory != Memory::Scratch || !sd.bytes)
            continue;
        // One that no border would let through goes to the frame's own memory, where it is refused by name.
        if (sd.kind == SlotKind::Texture && facts_.limits.textureBorder && !borderRefusal(alignUpSat(placeOf(sd).bytes)).empty()) continue;
        if (in.empty()) in.resize(g.slots.size());
        in[s] = 1;
    }
    if (!g.pieces || in.empty() || g.segments.size() < 2) return in;
    std::vector<uint32_t> at(g.slots.size(), UINT32_MAX);  // the segment that uses it
    for (uint32_t x = 0; x < g.segments.size(); ++x)
        for (uint32_t l = g.segments[x].firstList; l < g.segments[x].firstList + g.segments[x].listCount; ++l)
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
                for (uint32_t u = g.passes[p].firstUse; u < g.passes[p].firstUse + g.passes[p].useCount; ++u) {
                    uint32_t& a = at[g.uses[u].slot];
                    if (a != x && a != UINT32_MAX) in[g.uses[u].slot] = 0;
                    a = x;
                }
    return in;
}

std::vector<uint8_t> DeviceImpl::queuePlaces(const PassGraph& g, const Layout& at, const FrameImpl& f) {
    std::vector<uint8_t> in;
    if (!f.queue_[0].chunk && !f.queue_[1].chunk) return in;
    in = queueSlots(g);
    const uint64_t top[QueueChunk::kKinds] = {at.blockOf(LifeClass::Queue, LifeKind::Bytes).bytes, at.blockOf(LifeClass::Queue, LifeKind::Textures).bytes};
    bool any = false;
    for (size_t s = 0; s < in.size(); ++s)
        if (in[s]) {
            const int i = g.slots[s].kind == SlotKind::Texture;
            in[s] = f.queue_[i].chunk && top[i] <= f.queue_[i].bytes, any |= in[s];
        }
    if (!any) in.clear();
    return in;
}

uint64_t DeviceImpl::queueImage(QueueChunk& c, uint64_t offset, const TextureDesc& d) {
    std::vector<QueueChunk::Image>& here = c.images[offset];
    for (QueueChunk::Image& m : here)
        if (m.desc == d) return ++m.users, m.used = ++c.ticks, m.texture;
    const uint64_t texture = backend_->placeInQueue(c.alloc, offset, d);
    if (!texture) return 0;
    here.push_back({d, texture, ++c.ticks, 1});
    if (++c.imageCount <= kKeptPerChunk) return texture;
    // One more than are kept: the longest unused goes, if one is unused.
    std::vector<QueueChunk::Image>* of = nullptr;
    size_t oldest = 0;
    for (auto& [at, v] : c.images)
        for (size_t i = 0; i < v.size(); ++i)
            if (!v[i].users && (!of || v[i].used < (*of)[oldest].used)) of = &v, oldest = i;
    if (of) {
        retire({{}, (*of)[oldest].texture});
        of->erase(of->begin() + std::ptrdiff_t(oldest)), --c.imageCount;
    }
    return texture;
}

void DeviceImpl::queueImageDone(QueueChunk& c, uint64_t offset, uint64_t texture) {
    for (QueueChunk::Image& m : c.images[offset])
        if (m.texture == texture) return void(--m.users);
    assert(false && "an image of the queue's memory let go that its chunk does not have");
}

void DeviceImpl::dropShare(FrameImpl& f, int i, bool undone) {
    const FrameImpl::Share s = std::exchange(f.queue_[i], {});
    if (!s.chunk) return;
    BudgetImpl* const root = f.budget_->root();
    f.budget_->leave(*s.chunk, s.charge, undone);
    if (!s.chunk->holders.empty()) return;
    FramePool::OfQueue::Turn& q = root->pool.queue[i].turns[s.chunk->turn];
    if (q.stands == s.chunk) q.stands.reset(), q.last = s.chunk->alloc.id;
    if (!s.chunk->alloc.id) return;  // never made
    std::vector<KeptImage>* kept = s.chunk->imageCount ? &keptImages_[s.chunk->alloc.id] : nullptr;
    for (const auto& [at, v] : s.chunk->images)
        for (const QueueChunk::Image& m : v) kept->push_back({at, m.desc, m.texture});
    keptCount_ += s.chunk->imageCount;
    giveChunk(root, s.chunk->alloc, FramePool::Asked{});
}

Admission DeviceImpl::admit(Budget& budget, const Reservation& r) {
    RoleScope role_(Role::Admitting);
    BudgetImpl* b = ours(budget);
    LineageScope lineage(r.retryOf, fixedShape(LineageOp::Admit, std::array<uint64_t, 8>{
        r.noLoan, r.surfaces.size(), r.scratch, r.stream, r.readback, r.textures, r.queueScratch, r.queueTextures}));
    lineage.at(b);
    if (!b) {
        Admission out;
        out.refused = TA::never();
        out.what = foreign(budget);
        return out;
    }
    inst.admissions.fetch_add(1, std::memory_order_relaxed);
    Commit c;
    Admission out = admitOnce(b, r, c);
    if (c.frame) out = makeCommitted(b, c);
    if (out.refused.waits()) inst.admissionsWaited.fetch_add(1, std::memory_order_relaxed);
    return out;
}

Admission DeviceImpl::makeCommitted(BudgetImpl* b, Commit& c) {
    BudgetImpl* root = b->root();
    Admission out;
    // The maker's exit (gpu.h, "Room"), in one hold: the rollback (what it made retired as speculative), needplan::
    // leave, the answer; the decision and the callbacks follow as the hold ends.
    //  - A limit lowered before a make (`device` false): answered against the new limit: never when the request (its
    //    bytes as asked, which nothing in the call changes) no longer fits it; otherwise a ticket on the marks at the
    //    commit, which the cut moved, so it is called at once and its retry decides afresh (a ticket on the marks after
    //    the cut and the rollback would wait for a change that may never come).
    //  - The device refused a make: a Device ticket on its commit's samples, never Never (deviceAnswer: Never is the
    //    standing refusal's, on a retry that made no entry); a call that reserved in Normal also waits for its
    //    cohort's recovery.
    const uint64_t ever = satAdd(c.total, c.frame->queueCharge());  // what its budget has to be able to hold at once
    auto undo = [&](bool device) {
        uint64_t spec = 0;
        size_t entries = 0;
        rollBackCommit(b, c, spec, entries);
        leaveMaker(c.entry, device ? needplan::Exit::Refused : needplan::Exit::Undone, spec);
        c.maker = false;
        if (!device) {
            if (!b->everFits(ever)) {
                out.refused = TA::never();
                out.what = tooLarge("a reservation of " + std::to_string(ever) + " bytes", b, ever) +
                           " (its limit was lowered before the admission's chunks were made)";
                return;
            }
            out.what = "the frame pool's limit (" + std::to_string(root->limit()) +
                       " bytes) was lowered below what it holds before the admission's chunks were made";
            // An attempt the cut undid: its entry is cleared as it leaves, so no lineage is handed back (the presented
            // one included): the retry is an arrival.
            out.refused = TA::wait(TA::ticket(needplan::roomToken(needplan::Obstacle::Bound, c.marks), id_, b, 0, c.asks));
            return;
        }
        out.refused = deviceAnswer(c.entry, c.at, b, c.asks, entries, nullptr);
        if (out.refused.never()) out.what = deviceFinal("the admission's memory was") + " (" + out.what + ")";
    };
    // An exceptional exit before the frame is published (a backend's allocate that throws, a refusal's text that cannot
    // be built, the finish's free lists) undoes the commit as a refusal would, under the lock, before the exception
    // leaves: nothing taken, reserved or charged stays behind, and the maker leaves. Nothing that follows the finish's
    // move of the frame out of the commit throws; memory a backend made before throwing is the backend's to give back.
    struct Guard {
        DeviceImpl* d;
        BudgetImpl* b;
        Commit& c;
        ~Guard() {
            if (!c.frame || c.undone) return;  // finished (the frame moved out) or undone already
            {
                DeviceLock l(d->m_);
                uint64_t spec = 0;
                size_t entries = 0;
                d->rollBackCommit(b, c, spec, entries);
                if (c.maker) d->leaveMaker(c.entry, needplan::Exit::Undone, spec), c.maker = false;
            }
            c.frame.reset();
        }
    } guard{this, b, c};
    for (int k = 0; k < Commit::kParts; ++k) {
        if (c.step[k] != needplan::Step::Fresh) continue;
        const MemKind kind = Commit::kindOf(k);
        {
            DeviceLock l(m_);
            // A limit lowered below the pool since the commit: no new chunk until the pool is within it
            // (Budget::setLimit). An external change: the call is undone.
            if (root->pool.held > root->limit()) {
                undo(false);
                break;
            }
        }
        parkAt(ParkPoint::Growth);
        Allocation a;
        const bool ok = backend_->allocate(kind, c.parts[k], a);
        if (ok) countBackendAlloc(kind);
        parkAt(ParkPoint::Made);  // testing: its answer held before the lock is taken again
        {
            DeviceLock l(m_);
            FramePool& p = root->pool;
            --p.growing, --c.growing;
            c.unmade[k] = 0;
            if (!ok) {
                p.unhold(kind, c.parts[k]);
                notePressure();
                out.what = std::string("the device refused ") + std::to_string(c.parts[k]) + " bytes of " +
                           memKindName(kind);
                undo(true);
                break;
            }
            a.kind = kind;
            ++p.chunks, ++p.made, p.textureMade += kind == MemKind::Textures;
            c.chunk[k] = a;
        }
        parkAt(ParkPoint::Claimed);  // testing: made, the call's next make not yet begun
    }
    if (c.undone) {
        c.frame.reset();  // outside the lock: its destructor takes it (finished already, it gives nothing back)
        return out;
    }
    DeviceLock l(m_);
    out.frame = finishCommit(c);
    if (c.maker) leaveMaker(c.entry, needplan::Exit::Published, 0), c.maker = false;
    return out;
}

std::shared_ptr<FrameImpl> DeviceImpl::finishCommit(Commit& c) {
    // What can throw (each arena's free list) is built before anything moves: a throw leaves the commit whole, the
    // frame still the commit's, for its caller to undo. The moves below cannot throw (the arenas were reserved).
    std::array<Arena, 4> built;
    for (int k = 0; k < 4; ++k) {
        if (!c.parts[k]) continue;
        Arena& a = built[k];
        a.alloc = c.chunk[k];
        a.alloc.speculative = false;  // taken by a commit: a refused placement's chunk is used now
        a.free[0] = a.alloc.bytes;  // a larger idle chunk lent at the bound: the frame may use all of it
        a.charge = c.parts[k];
    }
    for (int k = 0; k < 4; ++k)
        if (c.parts[k]) c.frame->arenas.push_back(std::move(built[k]));
    // A chunk of the queue's memory made: it stands from now, and an admission that waited for it is called.
    for (int i = 0; i < QueueChunk::kKinds; ++i) {
        if (c.step[4 + i] != needplan::Step::Fresh) continue;
        FramePool::OfQueue& q = c.frame->budget_->root()->pool.queue[i];
        c.frame->queue_[i].chunk->alloc = std::exchange(c.chunk[4 + i], {});
        const std::shared_ptr<QueueChunk>& made = c.frame->queue_[i].chunk;
        if (!made->stands) continue;
        q.turns[made->turn].stands = made, q.making = false;
        c.frame->budget_->marked();
    }
    return std::move(c.frame);
}

void DeviceImpl::rollBackCommit(BudgetImpl* b, Commit& c, uint64_t& spec, size_t& entries) {
    BudgetImpl* root = b->root();
    FramePool& p = root->pool;
    FrameImpl& f = *c.frame;
    for (int k = 0; k < Commit::kParts; ++k) {
        Allocation a = std::exchange(c.chunk[k], {});
        if (!a.id) continue;
        if (c.step[k] == needplan::Step::Fresh) {
            // Made for this call and never published: to its free once, speculative, a rollback's (not pressed).
            a.speculative = true;
            retirePoolChunk(root, a, false);
            spec += a.bytes, ++entries;
        } else {
            giveChunk(root, a, f.asked_);  // taken at the commit: idle again
        }
    }
    for (int k = 0; k < Commit::kParts; ++k) p.unhold(Commit::kindOf(k), std::exchange(c.unmade[k], 0));
    p.growing -= c.growing, c.growing = 0;
    for (int i = 0; i < QueueChunk::kKinds; ++i) {
        if (c.step[4 + i] == needplan::Step::Fresh && f.queue_[i].chunk->stands) p.queue[i].making = false;
        dropShare(f, i, true);
    }
    bool surfaceBack = false;
    for (auto& s : f.surfaces) {
        s->state_ = SurfaceState::Free;
        s->frame = nullptr;
        surfaceBack = true;
    }
    f.surfaces.clear();
    if (surfaceBack) surfacesFreed();
    f.reserved_ = 0, f.physical_ = 0;
    f.finished_ = true, f.released_ = true;
    f.countHolding();
    if (f.inFlight) {
        f.inFlight = false;
        if (--framesInFlight_ == 0 && idleLocked()) becameIdle();
    }
    b->rollBack(c.total);  // its charge and pool room back: a marked change for every ticket under the root
    c.undone = true;  // its frame goes outside the lock (makeCommitted)
}

// Under the lock: the memory of `kinds` that these frames have of the root's pool, each counted once. A chunk of the queue's
// memory that one of them holds is among it whoever else holds it too: it goes with its last holder, so not before they end.
uint64_t DeviceImpl::heldOf(const std::vector<std::shared_ptr<Frame>>& frames, const BudgetImpl* root, uint32_t kinds) const {
    uint64_t n = 0;
    std::vector<const void*> seen;
    const auto first = [&](const void* x) { return std::ranges::find(seen, x) == seen.end() && (seen.push_back(x), true); };
    for (const auto& frame : frames) {
        const auto* f = static_cast<const FrameImpl*>(frame.get());
        if (!f || f->dev_ != this || f->budget_->root() != root || !first(f)) continue;
        for (const Arena& a : f->arenas)
            if (kinds >> int(a.alloc.kind) & 1) n = satAdd(n, a.alloc.bytes);
        for (int i = 0; i < QueueChunk::kKinds; ++i)
            if (const QueueChunk* c = f->queue_[i].chunk.get(); c && (kinds >> int(QueueChunk::kindOf(i)) & 1) && first(c)) n = satAdd(n, c->bytes);
    }
    return n;
}

Admission DeviceImpl::admitOnce(BudgetImpl* b, const Reservation& r, Commit& c) {
    DeviceLock l(m_);
    Admission out;
    BudgetImpl* root = b->root();
    // Its share of the queue's memory (gpu.h), by QueueChunk's kinds. Where this device has no such memory it is asked for as
    // the frame's own.
    uint64_t share[QueueChunk::kKinds] = {r.queueScratch, r.queueTextures};
    Reservation own;  // of `r`, the bytes
    own.scratch = r.scratch, own.stream = r.stream, own.readback = r.readback, own.textures = r.textures;
    if (!queueOn_)
        own.scratch = satAdd(own.scratch, std::exchange(share[0], 0)), own.textures = satAdd(own.textures, std::exchange(share[1], 0));
    const std::array<uint64_t, 2> whole = queueCharge(r);
    // Each kind is one chunk of the frame pool, of the part's size class, which the budget charges (core.h, charges).
    const uint64_t total = charges::frame(own, c.parts);
    c.total = total;
    uint64_t charge[QueueChunk::kKinds], needs = total;
    for (int i = 0; i < QueueChunk::kKinds; ++i) charge[i] = share[i] ? whole[size_t(i)] : 0, needs = satAdd(needs, charge[i]);
    // What each share joins: the smallest chunk its asker's other frames hold that is large enough, else the one that stands if
    // it is; any other share comes to one that nothing is charged yet. Without loans no share joins a larger one: it has a chunk
    // of its own size, beside the one that stands (`apart`).
    std::vector<std::pair<const QueueChunk*, uint64_t>> joins;
    const QueueChunk nothing;
    bool makes = false;  // another call makes the chunk this one would need
    bool apart[QueueChunk::kKinds] = {};
    std::shared_ptr<QueueChunk> joined[QueueChunk::kKinds];
    for (int i = 0; i < QueueChunk::kKinds; ++i) {
        if (!share[i]) continue;
        const auto serves = [&](const std::shared_ptr<QueueChunk>& c) { return c && (r.noLoan ? c->bytes == charge[i] : c->bytes >= charge[i]); };
        std::shared_ptr<QueueChunk>& c = joined[i];
        for (const auto& frame : r.beside)
            if (const auto* f = static_cast<const FrameImpl*>(frame.get()); f && f->dev_ == this && f->budget_->root() == root)
                if (const auto& has = f->queue_[i].chunk; serves(has) && (!c || has->bytes < c->bytes)) c = has;
        const std::shared_ptr<QueueChunk>& stands = root->pool.queue[i].turn().stands;
        if (!c && serves(stands)) c = stands;
        apart[i] = !c && r.noLoan && stands && stands->bytes > charge[i];
        makes |= !c && !apart[i] && root->pool.queue[i].making;
        joins.push_back({c ? c.get() : &nothing, charge[i]});
    }
    c.asks = satAdd(total, b->addedAtMost(joins));
    // A wait: the obstacle met first, its ticket built in this hold (gpu.h, "Room").
    auto wait = [&](needplan::Obstacle o, bool scheduled) {
        noteAnswer(root, !scheduled);
        out.refused = o == needplan::Obstacle::Gate ? gateWait(b, c.asks) : roomWait(o, b, c.asks);
        return std::move(out);
    };
    auto never = [&](std::string why) {
        out.refused = TA::never();
        out.what = std::move(why);
        return std::move(out);
    };
    if (!b->everFits(needs))
        return never(tooLarge("a reservation of " + std::to_string(needs) + " bytes", b, needs));
    for (size_t i = 0; i < r.surfaces.size(); ++i) {
        if (!r.surfaces[i])  // nothing would ever free it: refused for good, by name
            return never("the reservation names a null surface (surface " + std::to_string(i) + ")");
        if (std::static_pointer_cast<SurfaceImpl>(r.surfaces[i])->dev_ != this)  // its state is its device's
            return never("surface '" + std::static_pointer_cast<SurfaceImpl>(r.surfaces[i])->label_ +
                         "' is another device's");
        for (size_t j = 0; j < i; ++j)
            if (r.surfaces[j] == r.surfaces[i]) return never("the reservation names one surface twice");
    }
    // Everything that can refuse but the device, before anything is taken: a busy surface, a waiting growth on its
    // chain (growths first), its chain's credit, the pool's decision for the whole request, then the gate.
    for (const auto& sf : r.surfaces)
        if (std::static_pointer_cast<SurfaceImpl>(sf)->state_ != SurfaceState::Free)
            return wait(needplan::Obstacle::Surface, false);
    const bool growthWaits = heldBehindGrowths(b, nullptr, true);
    if (growthWaits) return wait(needplan::Obstacle::Growth, false);
    // What a share larger than the chunk that stands waits for, named: the frames that hold that one, whose ends give its
    // charge and then its bytes back.
    auto held = [&] {
        std::string s;
        for (int i = 0; i < QueueChunk::kKinds; ++i)
            if (const QueueChunk* c = root->pool.queue[i].turn().stands.get(); c && share[i] && !joined[i] && c->bytes < charge[i])
                s += "; the frame's share of the queue's memory needs a " + std::string(memKindName(QueueChunk::kindOf(i))) + " chunk of " +
                     std::to_string(charge[i]) + " bytes, and " + std::to_string(c->holders.size()) + " frame(s) hold the one of " +
                     std::to_string(c->bytes) + " that stands";
        return s;
    };
    if (!b->fitsBeside(total, joins)) {
        if (const std::string h = held(); !h.empty()) out.what = "budget '" + b->name() + "' has no room for the reservation yet" + h;
        return wait(needplan::Obstacle::Budget, false);
    }
    if (makes) {
        out.what = "another frame's admission is making the chunk of the queue's memory that this one needs";
        return wait(needplan::Obstacle::Bound, true);  // that call's end marks the root
    }
    // Of each share: the chunk it joins, if there is one; else one of the idle, the last that stood unless it
    // is more than twice what is asked, or one of the share's size; else one to be made.
    struct Want {
        std::shared_ptr<QueueChunk> chunk;
        FramePool::Chunk idle;  // taken for it, and given back unless the request commits
        bool make = false;
    } want[QueueChunk::kKinds];
    uint64_t fresh[kMemKinds] = {}, taken[kMemKinds] = {}, make = 0;
    struct GiveBack {
        FramePool& p;
        Want (&want)[QueueChunk::kKinds];
        ~GiveBack() {
            for (Want& w : want)
                if (w.idle.alloc.id) p.idle.restore(w.idle);
        }
    } giveBack{root->pool, want};
    // `larger`: the last that stood may be larger than its share. True when one is.
    const auto choose = [&](bool larger) {
        FramePool& p = root->pool;
        bool any = false;
        make = 0;
        for (int i = 0; i < QueueChunk::kKinds; ++i) {
            if (!share[i]) continue;
            Want& w = want[i];
            if (w.idle.alloc.id) p.idle.restore(std::exchange(w.idle, {}));
            const FramePool::OfQueue::Turn& turn = p.queue[i].turn();
            if (joined[i]) {
                w.chunk = joined[i];
                continue;
            }
            const MemKind kind = QueueChunk::kindOf(i);
            const uint64_t most = larger && !r.noLoan ? satAdd(charge[i], charge[i]) : charge[i];
            uint64_t last = 0;  // the size of the last that stood, if it is idle and may serve
            if (turn.last)
                p.idle.forEach([&](const FramePool::Chunk& x) {
                    if (x.alloc.id == turn.last && x.alloc.kind == kind && x.alloc.bytes >= charge[i] && x.alloc.bytes <= most) last = x.alloc.bytes;
                });
            if (last) p.idle.takeId(kind, last, turn.last, w.idle);
            else p.idle.takeExact(kind, charge[i], FramePool::Asked{}, w.idle);
            any |= w.idle.alloc.bytes > charge[i];
            w.make = !w.idle.alloc.id;
            taken[size_t(kind)] = w.idle.alloc.bytes, fresh[size_t(kind)] = w.make ? charge[i] : 0, make += fresh[size_t(kind)];
        }
        return any;
    };
    // One larger than its share is taken only where the whole request fits beside it. Idle, it may go for the room of what
    // fits; taken, it would leave a request to wait that nothing else can end.
    if (choose(true) && needplan::decide(c.parts, IdleLookup{&root->pool.idle, root->pool.idle.bytes()}, root->pool.held, root->pool.retiring,
                                         root->limit(), !r.noLoan, make).outcome != needplan::Outcome::Commit)
        choose(false);
    const needplan::Plan pl = withinSystem(root, c.parts, !r.noLoan, decideRoom(root, c.parts, !r.noLoan, make), fresh, taken, r.beside);
    const uint64_t bound = root->bound();
    if (pl.outcome != needplan::Outcome::Commit) {
        out.what = pl.outcome == needplan::Outcome::Batch
                       ? "the frame pool is at its bound (" + std::to_string(bound) + " bytes): " +
                             std::to_string(pl.shortfall) + " idle bytes sent to their free for this request"
                       : "the frame pool is at its bound (" + std::to_string(bound) +
                             " bytes): its room comes back as frames finish and started frees complete";
        out.what += held();
        return wait(needplan::Obstacle::Bound, pl.outcome == needplan::Outcome::Batch);
    }
    // Fresh parts make memory: under the device's pressure only one such call at a time reserves (the gate).
    bool makesAny = make != 0;
    for (int k = 0; k < 4; ++k) makesAny |= c.parts[k] && pl.step[k] == needplan::Step::Fresh;
    if (makesAny && !gateAvailable()) {
        out.what = "the device is under memory pressure and another call is making memory: the admission waits for "
                   "the gate";
        return wait(needplan::Obstacle::Gate, false);
    }
    // A retry with nothing the gate reads moved since its lineage's refusal makes no entry: the standing refusal.
    if (makesAny && presentedHeld()) {
        out.refused = standingForValue(b, c.asks, out.what, "the admission's memory");
        noteAnswer(root, out.refused.waits());
        return out;
    }
    // The commit, atomic under this hold: exact chunks and loans taken, fresh bytes reserved in the pool's held bytes,
    // the charge on every ancestor, the surfaces held. Only the makes are left. What can throw (the frame and its
    // vectors) is made first, before anything is taken, so a throw leaves the pool and the budgets as they were; a throw
    // from its finish (the arenas' free lists) is undone as a refusal is.
    auto f = std::make_shared<FrameImpl>(this, b, ++frameSeq_);
    f->surfaces.reserve(r.surfaces.size());
    f->arenas.reserve(4);
    f->asked_ = {own.scratch, own.stream, own.readback, own.textures};
    for (int i = 0; i < QueueChunk::kKinds; ++i)
        if (share[i]) {
            Want& w = want[i];
            if (!w.chunk) {
                w.chunk = std::make_shared<QueueChunk>();
                w.chunk->bytes = w.make ? charge[i] : w.idle.alloc.bytes, w.chunk->turn = root->pool.queue[i].next, w.chunk->stands = !apart[i];
            }
            w.chunk->holders.reserve(w.chunk->holders.size() + 1);
        }
    noteAnswer(root, false);
    FramePool& p = root->pool;
    for (int k = 0; k < 4; ++k) {
        c.step[k] = pl.step[k];
        if (!c.parts[k]) continue;
        const MemKind kind = MemKind(k);
        FramePool::Chunk ch;
        bool took = true;
        switch (pl.step[k]) {
            case needplan::Step::Exact: took = p.idle.takeExact(kind, c.parts[k], f->asked_, ch); break;
            case needplan::Step::Loan: took = p.idle.takeAtLeast(kind, c.parts[k], ch); break;
            case needplan::Step::Fresh:
                c.unmade[k] = c.parts[k], ++c.growing;
                continue;
            case needplan::Step::None: took = false; break;
        }
        assert(took && "a chunk needplan::decide chose is not idle");
        (void)took;
        if (!ch.fresh) ++p.reused;
        c.chunk[k] = ch.alloc;
        c.chunk[k].speculative = false;  // taken by a commit: a refused placement's chunk is used now
    }
    for (int i = 0; i < QueueChunk::kKinds; ++i) {
        if (!share[i]) continue;
        Want& w = want[i];
        FramePool::OfQueue& q = p.queue[i];
        f->queue_[i] = {w.chunk, share[i], charge[i]};
        b->join(*w.chunk, charge[i]);
        if (joined[i] ? q.turn().stands == w.chunk : w.chunk->stands) q.next = (q.next + 1) % queueTurns_;  // not for a sibling's old one
        if (w.make) {
            c.step[4 + i] = needplan::Step::Fresh, c.parts[4 + i] = c.unmade[4 + i] = charge[i], ++c.growing;
            if (w.chunk->stands) q.making = true;
        } else if (const FramePool::Chunk from = std::exchange(w.idle, {}); from.alloc.id) {
            if (!from.fresh) ++p.reused;
            w.chunk->alloc = from.alloc, w.chunk->alloc.speculative = false;
            if (w.chunk->stands) q.turns[w.chunk->turn].stands = w.chunk;
            backend_->becomesQueue(from.alloc);
            if (auto it = keptImages_.find(from.alloc.id); it != keptImages_.end()) {
                for (const KeptImage& m : it->second) w.chunk->images[m.offset].push_back({m.desc, m.texture, ++w.chunk->ticks, 0});
                w.chunk->imageCount = it->second.size(), keptCount_ -= it->second.size();
                keptImages_.erase(it);
            }
        }
    }
    for (int k = 0; k < Commit::kParts; ++k) p.hold(Commit::kindOf(k), c.unmade[k]);
    p.growing += c.growing;
    b->charge(total);
    f->reserve(total);
    f->physical_ = total;
    f->noLoan_ = r.noLoan;
    for (auto& s : r.surfaces) {
        auto si = std::static_pointer_cast<SurfaceImpl>(s);
        si->state_ = SurfaceState::Held;
        si->frame = f.get();
        f->surfaces.push_back(si);
    }
    f->inFlight = true;
    leavingIdle();
    ++framesInFlight_;
    c.frame = f;
    c.marks = b->marksLocked();
    if (!c.growing) {
        try {
            out.frame = finishCommit(c);  // nothing to make: served under this hold
        } catch (...) {  // undone in this hold, as makeCommitted's guard undoes a commit with makes
            uint64_t spec = 0;
            size_t entries = 0;
            rollBackCommit(b, c, spec, entries);
            throw;  // the frame, finished, goes with the commit (outside the lock)
        }
        return out;
    }
    c.maker = true, c.entry = enterMaker(b, true), c.at = atCommit(b);  // a maker from this hold to its exit
    return out;
}

FrameRequest DeviceImpl::requestKey(const PassGraph& g) {
    auto list = std::make_shared<FrameRequest::Placements>();
    list->words.reserve(3 * g.slots.size());
    list->digest = shapeMix(0xcbf29ce484222325ull, 1);  // record
    auto append = [&](uint64_t v) {
        list->digest = shapeMix(list->digest, v);
        list->words.push_back(v);
    };
    for (const SlotDecl& sd : g.slots) {
        if (!placed(sd)) continue;
        const Place p = placeOf(sd);
        append(uint64_t(p.kind)), append(p.bytes), append(p.align);
        if (sd.kind == SlotKind::Texture)
            for (uint64_t v : textureWords(sd.texture)) append(v);
    }
    const std::shared_ptr<const Layout> at = layoutFor(g);
    for (const auto& c : at->block)
        for (const Layout::Block& b : c) append(b.bytes);
    return {0, 0, std::move(list)};
}

Place DeviceImpl::placeOf(const SlotDecl& sd) {
    // A texture takes the footprint the backend places it at (a transient one on apple_tile none).
    Place p;
    if (sd.kind == SlotKind::Texture) {
        p.kind = MemKind::Textures;
        const bool memoryless = (sd.texture.usage & kTexTransient) && class_ == DeviceClass::AppleTile;
        const TextureFootprint fp = memoryless ? TextureFootprint{0, 1} : backend_->footprint(sd.texture);
        p.bytes = fp.bytes, p.align = fp.align;
    } else {
        p.kind = sd.memory == Memory::Readback ? MemKind::Readback
                 : sd.memory == Memory::Stream ? MemKind::Stream
                                               : MemKind::Scratch;
        p.bytes = sd.bytes, p.align = kAlign;
    }
    return p;
}

std::vector<Place> DeviceImpl::placesOf(const PassGraph& g, const FrameImpl& f) {
    const std::shared_ptr<const Layout> at = layoutFor(g);
    return placesOf(g, *at, queuePlaces(g, *at, f));
}

std::vector<Place> DeviceImpl::placesOf(const PassGraph& g, const Layout& at, const std::vector<uint8_t>& shared) {
    std::vector<Place> out;
    for (const SlotDecl& sd : g.slots)
        if (regional(sd)) out.push_back({MemKind::Stream, sd.bytes, kAlign, true, sd.key});
    bool there[kLifeClasses * kLifeKinds] = {};
    for (size_t s = 0; s < g.slots.size(); ++s) {
        const SlotDecl& sd = g.slots[s];
        if (!placed(sd) || (!shared.empty() && shared[s])) continue;
        const int b = sharedBlock(at, g, s);
        if (b < 0) out.push_back(placeOf(sd));
        else if (!std::exchange(there[b], true)) out.push_back(placeOf(lifeKindOf(sd), at.blockOf(at.of[s], lifeKindOf(sd))));  // at its first slot, as record places it
    }
    return out;
}

std::shared_ptr<Recording> DeviceImpl::record(const std::shared_ptr<Frame>& frameIn, const PassGraph& graph,
                                              const Bindings& bindings, const GraphLabels& labels) {
    RoleScope role_(Role::Recording);
    struct InRecord {
        bool prev = tlInRecord;
        InRecord() { tlInRecord = true; }
        ~InRecord() { tlInRecord = prev; }
    } inRecord;
    ClaimScope call(this);
    std::shared_ptr<Recording> r;
    const std::shared_ptr<const Layout> layout = layoutFor(graph);  // before the device's lock: it may have to be made
    for (int attempt = 0;; ++attempt) {
        Growth need;
        r = recordOnce(frameIn, graph, bindings, labels, layout, attempt < kGrowthRetries ? &need : nullptr);
        if (!need) break;
        // A refused chunk (the device, or a lowered limit): the retry asks under the lock, where the refusal is
        // reported against the slot, the obstacle makeChunk met (Call::met), making nothing again.
        if (!makeChunk(need)) attempt = kGrowthRetries - 1;
    }
    // The call's exit (one hold): what it made and did not use goes idle, it leaves as a maker, and what makeChunk met
    // is answered now that it has left (gpu.h, "Room").
    auto ri = std::static_pointer_cast<RecordingImpl>(r);
    // A refused recording is this thread's until returned: its own answer is read without the lock. A refusal for
    // memory carries its kind (Placement or Physical); any other is final.
    const bool published = ri->state() != RecordingState::Refused;
    CallAnswer a = published ? call.finish(true, {}, false, ri.get())
                             : call.finish(false, ri->refused_, ri->refusalKind_ != RefusalKind::None, ri.get());
    if (a.composed()) {  // nothing here allocates: the report is moved in
        DeviceLock l(m_);
        ri->refused_ = a.refused(), ri->refusalKind_ = a.kind(), ri->refusal_ = a.takeWhy();
        ri->refusalShortfall_ = a.shortfall();
    }
    return r;
}

namespace {
// Whether segment `seg` of `g` has a reading use of slot `slot`, and a writing one.
bool readsIn(const PassGraph& g, uint32_t slot, uint32_t seg) {
    const SegmentDecl& sg = g.segments[seg];
    for (uint32_t l = sg.firstList; l < sg.firstList + sg.listCount; ++l)
        for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
            for (uint32_t u = g.passes[p].firstUse; u < g.passes[p].firstUse + g.passes[p].useCount; ++u)
                if (g.uses[u].slot == slot && g.uses[u].access != Access::Write) return true;
    return false;
}
bool writesIn(const PassGraph& g, uint32_t slot, uint32_t seg) {
    const SegmentDecl& sg = g.segments[seg];
    for (uint32_t l = sg.firstList; l < sg.firstList + sg.listCount; ++l)
        for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
            for (uint32_t u = g.passes[p].firstUse; u < g.passes[p].firstUse + g.passes[p].useCount; ++u)
                if (g.uses[u].slot == slot && g.uses[u].access != Access::Read) return true;
    return false;
}
}  // namespace

void DeviceImpl::queueHeadsOf(RecordingImpl& r) {
    const PassGraph& g = *r.graph;
    std::map<uint32_t, std::vector<uint64_t>> dies;  // by the segment that begins to use the memory
    uint32_t first = UINT32_MAX;
    for (uint32_t s = 0; s < g.slots.size(); ++s)
        if ((*r.inQueue)[s] && r.derived->slots[s].firstSegment >= 0) first = std::min(first, uint32_t(r.derived->slots[s].firstSegment));
    for (uint32_t s = 0; s < g.slots.size(); ++s) {
        if (!(*r.inQueue)[s] || r.derived->slots[s].firstSegment < 0) continue;
        std::vector<uint64_t>& there = dies[r.whole ? first : uint32_t(r.derived->slots[s].firstSegment)];
        if (r.slots[s].texture && !std::ranges::count(r.derived->begins, s)) there.push_back(r.slots[s].texture);
    }
    for (auto& [seg, textures] : dies)
        for (uint32_t l = g.segments[seg].firstList; l < g.segments[seg].firstList + g.segments[seg].listCount; ++l)
            if (g.lists[l].passCount) {
                r.queueHeads.push_back({g.lists[l].firstPass, std::move(textures)});
                break;
            }
}

std::shared_ptr<Recording> DeviceImpl::recordOnce(const std::shared_ptr<Frame>& frameIn, const PassGraph& graph,
                                                  const Bindings& bindings, const GraphLabels& labels,
                                                  const std::shared_ptr<const Layout>& layout, Growth* need) {
    Deferred d;
    auto r = std::make_shared<RecordingImpl>();
    {
        DeviceLock l(m_);
        r->dev = this;
        ++recordingsAlive_;
        r->id_ = ++recordingIds_;
        r->frame = std::static_pointer_cast<FrameImpl>(frameIn);
        // A call of its frame (another device's frame, or a released one, is not touched), whatever it answers.
        const FrameCall fc(*this, r->frame.get());
        if (tlCall) tlCall->facts.attempt(fc.sample());
        r->graph = std::make_shared<const PassGraph>(graph);
        r->labels = labels;
        r->derived = layout->derived;
        r->shared_ = layout->sharing;
        const PassGraph& g = *r->graph;
        const Derivation& dv = *r->derived;
        live_[r->id_] = r;
        auto refuse = [&](std::string why, bool counted = true) {
            if (counted) r->countError(LayerRule::Record, why);
            r->state_ = RecordingState::Refused;
            r->refusal_ = std::move(why);
            r->maybeDone(d);
        };
        if (r->frame && r->frame->dev_ != this) {  // its state is another device's, under that device's lock
            refuse("the frame is another device's");
            r->frame.reset();  // first: a refusal for another reason would hold it
        } else if (!dv.invalid.empty()) {
            refuse(validate(g, labels));
        } else if (!r->frame || r->frame->released_) {
            refuse("the frame is released");
        } else if (tlCall && tlCall->met == Call::Met::Cut) {
            // A limit lowered below the pool undid this call's make (makeChunk): nothing is placed again. A memory
            // refusal, physical (no growth answers it) and uncounted, as a slot's refused chunk is (the caller broke no
            // rule), whose answer and report the call's exit composes (Composer::exit).
            r->refusalKind_ = RefusalKind::Physical;
            refuse(std::string(), false);
        } else {
            r->frame->reqKey_ = r->reqKey_ = requestKey(g);  // its lineage's request: a different one replaces it
            r->frame->recs_[r->id_] = r;
            r->segs.resize(g.segments.size());
            r->ledger->recording = r->id_;
            r->ledger->serial.assign(g.segments.size(), 0);
            r->ledger->verdict.assign(g.segments.size(), Verdict::Pending);
            r->ledger->emptyAtSubmit.assign(g.segments.size(), 0);
            r->timestamps.assign(g.passes.size(), 0);
            r->timestampSerial.assign(g.passes.size(), 0);
            for (uint32_t i = 0; i < g.lists.size(); ++i) {
                auto li = std::make_unique<ListImpl>();
                li->rec = r.get(), li->index = i, li->enc.list = li.get();
                r->lists_.push_back(std::move(li));
            }
            r->slots.resize(g.slots.size());
            r->pending_ = std::make_unique<std::atomic<bool>[]>(g.slots.size());
            r->listsEnded_ = std::make_unique<std::atomic<uint32_t>[]>(g.segments.size());
            r->seeds.resize(g.slots.size());
            FrameImpl& fr = *r->frame;
            std::string why;
            // A reader of a Failed product: refused uncounted, unless the caller broke a rule too (counted, by it).
            std::string failedReader;
            // The hang rule, kept by the device of any class: under a mutation, indirect arguments only from a Stream
            // slot, which the CPU wrote.
            if (opts_.mutation != Mutation::None && !indirectHangRuleWaived_)
                for (const UseDecl& u : g.uses)
                    if ((u.stages & kStageIndirect) && g.slots[u.slot].memory != Memory::Stream)
                        why = "under a mutation, indirect arguments come only from a Stream slot (slot " +
                              r->slotName(u.slot) + ")";
            // The bindings: injective; products and surfaces as the shape needs them.
            std::set<std::pair<const void*, uint32_t>> bound;
            std::map<const SurfaceImpl*, int64_t> handOffOf;
            std::map<const ProductImpl*, std::set<uint32_t>> producedOf;  // per product produced here: its components
            for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s) {
                const SlotDecl& sd = g.slots[s];
                if (sd.own == Ownership::FrameLocal) continue;
                if (s >= bindings.slots.size()) {
                    why = "slot " + r->slotName(s) + " has no binding";
                    break;
                }
                const SlotBinding& b = bindings.slots[s];
                if (sd.own == Ownership::SharedDerived) {
                    auto p = std::static_pointer_cast<ProductImpl>(b.product);
                    if (!p || b.component >= p->comps_.size()) {
                        why = "slot " + r->slotName(s) + " is bound to no product component";
                    } else if (p->dev_ != this) {  // its state is another device's, under that device's lock
                        why = "slot " + r->slotName(s) + " is bound to product '" + p->label_ + "' of another device";
                    } else if (!bound.insert({p.get(), b.component}).second) {
                        why = "two slots are bound to component " + std::to_string(b.component) + " of product '" +
                              p->label_ + "'";
                    } else if (p->state_ == ProductState::Refused) {
                        why = "product '" + p->label_ + "' was refused: " + p->refusal_;
                    } else {
                        const ComponentDesc& c = p->comps_[b.component];
                        const bool same = c.kind == sd.kind && (sd.kind != SlotKind::Texture ? c.bytes == sd.bytes
                                                                                           : c.texture == sd.texture);
                        if (!same) why = "slot " + r->slotName(s) + " does not match component " +
                                         std::to_string(b.component) + " of product '" + p->label_ + "'";
                        else if (sd.produced && p->state_ != ProductState::Empty && p->state_ != ProductState::Failed)
                            why = "product '" + p->label_ + "' already has a producer or is complete";
                        else if (sd.produced)
                            producedOf[p.get()].insert(b.component);
                        // A reader of a product nothing has produced, or whose producer failed, has no producer to
                        // wait for: refused here (gpu.h, ProductState), uncounted when it failed (it depends on
                        // another recording's failure), counted when it is Empty (its caller could know).
                        else if (p->state_ == ProductState::Empty)
                            why = "slot " + r->slotName(s) + " reads product '" + p->label_ +
                                  "', which nothing had produced when this recording bound it: record the reader again "
                                  "behind the product's producer";
                        else if (p->state_ == ProductState::Failed && failedReader.empty())
                            failedReader = "slot " + r->slotName(s) + " reads product '" + p->label_ +
                                           "', which had failed when this recording bound it: record the reader again "
                                           "behind the product's next producer";
                    }
                } else {
                    auto sf = std::static_pointer_cast<SurfaceImpl>(b.surface);
                    if (!sf || b.plane >= sf->planes_.size()) {
                        why = "slot " + r->slotName(s) + " is bound to no surface plane";
                        continue;
                    }
                    if (sf->dev_ != this) {
                        why = "slot " + r->slotName(s) + " is bound to surface '" + sf->label_ + "' of another device";
                        continue;
                    }
                    if (!bound.insert({sf.get(), b.plane}).second) {
                        why = "two slots are bound to plane " + std::to_string(b.plane) + " of surface '" + sf->label_ + "'";
                        continue;
                    }
                    const PlaneDesc& pl = sf->planes_[b.plane];
                    // A plane matches a slot of its kind and size, or format and extent, whose usage it allows.
                    auto sameTexture = [](const TextureDesc& p, const TextureDesc& t) {
                        TextureDesc a = p, b = t;
                        a.usage = b.usage = 0;
                        return a == b && (t.usage & ~p.usage) == 0;
                    };
                    if (pl.kind != sd.kind || (sd.kind != SlotKind::Texture ? pl.bytes != sd.bytes : !sameTexture(pl.texture, sd.texture))) {
                        why = "slot " + r->slotName(s) + " does not match plane " + std::to_string(b.plane) + " of surface '" +
                              sf->label_ + "'";
                        continue;
                    }
                    const bool held = sf->frame == &fr && (sf->state_ == SurfaceState::Held ||
                                                           (sf->state_ == SurfaceState::Finished && sf->finishSerial <= delivered_));
                    if (!held) {
                        why = "surface '" + sf->label_ + "' is not held by this frame, free to write";
                        continue;
                    }
                    int64_t h = -1;
                    for (uint32_t p = 0; p < g.passes.size(); ++p)
                        if (g.passes[p].kind == PassKind::HandOff)
                            for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i)
                                if (g.uses[i].slot == s) h = p;
                    auto [it, fresh] = handOffOf.emplace(sf.get(), h);
                    if (!fresh && it->second != h)
                        why = "the planes of surface '" + sf->label_ + "' are named by different hand-offs";
                }
            }
            for (auto& [sf, h] : handOffOf)
                for (uint32_t p = 0; p < sf->planes_.size() && why.empty(); ++p)
                    if (!bound.count({sf, p}))
                        why = "plane " + std::to_string(p) + " of surface '" + sf->label_ + "' is not bound";
            // A product's components become readable together (gpu.h, Product): its producer produces every one.
            for (auto& [pr, comps] : producedOf)
                for (uint32_t c = 0; c < pr->comps_.size() && why.empty(); ++c)
                    if (!comps.count(c))
                        why = "product '" + pr->label_ + "' is produced without its component " + std::to_string(c) +
                              ": a producer binds every component of the product as produced";
            // Keys of frame-local slots are unique in a graph (validate reads no key: it is not in the shape).
            // kWholeFrame is reserved: a growth under it names the frame as a whole and refuses no slot.
            std::set<uint32_t> keys;
            for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s)
                if (g.slots[s].own == Ownership::FrameLocal && g.slots[s].key == kWholeFrame)
                    why = "slot " + r->slotName(s) + " has the key kWholeFrame, reserved for a growth of the whole frame";
                else if (g.slots[s].own == Ownership::FrameLocal && !keys.insert(g.slots[s].key).second)
                    why = "slot " + r->slotName(s) + " has a key another frame-local slot of the graph has";
            for (const SlotDecl& sd : g.slots) r->hasStructures |= sd.kind == SlotKind::Structure;
            if (!facts_.rays.enabled) {
                for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s)
                    if (g.slots[s].kind == SlotKind::Structure)
                        why = "slot " + r->slotName(s) + " holds acceleration structures, and " + rayRefusal(facts_);
                for (uint32_t p = 0; p < g.passes.size() && why.empty(); ++p)
                    if (g.passes[p].kind == PassKind::BuildStructures)
                        why = "pass " + r->passName(p) + " builds acceleration structures, and " + rayRefusal(facts_);
            }
            // The textures this recording makes (its frame-local ones), before any is made: each multisampled one's
            // format, use and count one DeviceFacts::msaa states, and none larger than the device's border.
            if (why.empty()) {
                std::string denied;
                if (const uint32_t s = deniedSlot(g, denied); !denied.empty())
                    why = "slot " + r->slotName(s) + ": " + denied;
            }
            for (uint32_t p = 0; p < g.passes.size() && why.empty(); ++p)
                if (const std::string denied = tileRefusal(facts_, g, p); !denied.empty())
                    why = "pass " + r->passName(p) + ": " + denied;
            // Carried slots: kept by the frame's previous recording, at the same size, from a writer not gone bad.
            for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s) {
                const SlotDecl& sd = g.slots[s];
                if (sd.own != Ownership::FrameLocal || !sd.carried) continue;
                auto it = fr.kept.find(sd.key);
                const uint64_t size = sd.kind != SlotKind::Texture ? sd.bytes : textureBytes(sd.texture);
                if (it == fr.kept.end() || it->second.bytes != size)
                    why = "carried slot " + r->slotName(s) + ": key " + std::to_string(sd.key) +
                          (it == fr.kept.end() ? " is not kept by the frame's previous recording" : " was kept at another size");
                else if (sd.kind == SlotKind::Structure && !it->second.structures)
                    why = "carried slot " + r->slotName(s) + ": what was kept under key " + std::to_string(sd.key) +
                          " is no acceleration structure";
                else if (it->second.lastWriter &&
                         it->second.lastWriter.verdict() == Verdict::Bad)
                    why = "carried slot " + r->slotName(s) + ": its last writer failed or was rejected";
            }
            if (why.empty() && !failedReader.empty()) {
                refuse(failedReader, false);
            } else if (!why.empty()) {
                refuse(why);
            } else {
                // Frame-local memory: the binding that can still fail for memory.
                Block* common[kLifeClasses * kLifeKinds] = {};  // the frame's own blocks that slots share, each made at its first
                RefusalKind memoryRefused = RefusalKind::None;  // Placement or Physical, when a slot's memory is
                Refusal answer;  // its answer, when built in this hold (else its call's exit builds it)
                const std::vector<uint64_t>& places = layout->offset;
                const std::vector<uint8_t> shared = queuePlaces(g, *layout, fr);
                std::vector<uint8_t> begins(g.slots.size());  // textures that begin behind others of the graph
                for (uint32_t s : dv.begins) begins[s] = 1;
                for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s) {
                    const SlotDecl& sd = g.slots[s];
                    if (sd.own != Ownership::FrameLocal) continue;
                    SlotBind& sb = r->slots[s];
                    if (regional(sd)) {
                        auto it = fr.streams.find(sd.key);
                        if (it != fr.streams.end() && it->second->bytes >= sd.bytes) sb.block = it->second;
                        else r->setPending(s, true);
                    } else if (sd.carried) {
                        sb.block = fr.kept[sd.key].block;
                    } else if (!shared.empty() && shared[s]) {
                        const std::shared_ptr<QueueChunk>& chunk = fr.queue_[sd.kind == SlotKind::Texture].chunk;
                        auto block = std::make_unique<Block>();
                        block->kind = chunk->alloc.kind, block->bytes = sd.bytes, block->memId = nextMemId();
                        block->offset = block->start = places[s], block->queue = chunk;
                        block->buffer = chunk->alloc.buffer, block->address = chunk->alloc.address + places[s];
                        block->cpu = chunk->alloc.cpu ? chunk->alloc.cpu + places[s] : nullptr;
                        fr.blocks.push_back(std::move(block));
                        sb.block = fr.blocks.back().get();
                        if (sd.kind == SlotKind::Texture && (sb.texture = queueImage(*chunk, places[s], sd.texture)))
                            sb.block->images.push_back({0, sd.texture, sb.texture});
                        if (sd.kind == SlotKind::Texture && !sb.texture) {
                            fr.blocks.pop_back(), sb.block = nullptr;
                            why = "slot " + r->slotName(s) + ": the device refused its texture in the queue's memory (budget '" +
                                  fr.budget_->name() + "'): physical memory, which no growth answers";
                            memoryRefused = RefusalKind::Physical;
                            answer = Composer::own(*this, *tlCall, deviceRefusalWithoutMaker(fr.budget_, fr.reserved_, &fr, r->reqKey_), &fr);
                            if (answer.never()) why += "; " + deviceFinal("its texture was");
                            if (answer.action() == Refusal::Action::LoansEnd) why += "; " + FrameImpl::loansEndText();
                            break;
                        }
                    } else {
                        const int with = sharedBlock(*layout, g, s);
                        std::string w;
                        AllocFail fail = AllocFail::None;
                        if (with >= 0 && common[with]) {
                            sb.block = common[with];
                        } else {
                            const Place pl = with < 0 ? placeOf(sd) : placeOf(lifeKindOf(sd), layout->blockOf(layout->of[s], lifeKindOf(sd)));
                            if (tlCall) tlCall->facts.placing(s);  // the slot a make's refusal or a cut is reported for
                            sb.block = fr.allocBlock(pl.kind, pl.bytes, w, pl.align, need, &fail, &answer, pl.many);
                            if (with >= 0) common[with] = sb.block;
                        }
                        if (!sb.block && need && *need) break;  // made outside the lock: the recording is retried
                        if (!sb.block) {
                            why = "slot " + r->slotName(s) + ": " + w + " (budget '" + fr.budget_->name() + "')";
                            memoryRefused = fail == AllocFail::Reservation || fail == AllocFail::Credit ||
                                                    fail == AllocFail::Never || fail == AllocFail::Loans
                                                ? RefusalKind::Placement
                                                : RefusalKind::Physical;
                            break;
                        }
                        fr.hold(sb.block);
                        sb.at = with < 0 ? 0 : places[s];
                        if (sd.kind == SlotKind::Texture) {
                            Allocation arena;
                            if (sb.block->arena >= 0) arena = fr.arenas[size_t(sb.block->arena)].alloc;
                            const uint64_t at = sb.block->offset + sb.at;
                            // One that another slot of the graph has, at the same place; a kept one of this place and
                            // description; else a new one (a shape the device has not served). Its contents are told dead at
                            // the head of the next submission, or where it begins behind others (Derivation::begins).
                            for (const Block::Image& i : sb.block->images)
                                if (i.offset == sb.at && i.desc == sd.texture) sb.texture = i.texture;
                            if (!sb.texture) {
                                sb.texture = takeImage(arena.id, at, sd.texture);
                                if (!sb.texture) sb.texture = backend_->placeInQueue(arena, at, sd.texture);
                                if (sb.texture) sb.block->images.push_back({sb.at, sd.texture, sb.texture});
                            }
                            if (sb.texture && !begins[s]) backend_->reuseTexture(sb.texture);
                            if (!sb.texture) {
                                why = "slot " + r->slotName(s) + ": the device refused its texture (budget '" +
                                      fr.budget_->name() + "'): physical memory, which no growth answers";
                                memoryRefused = RefusalKind::Physical;
                                answer = Composer::own(
                                    *this, *tlCall,
                                    deviceRefusalWithoutMaker(fr.budget_, fr.reserved_, &fr, r->reqKey_), &fr);
                                if (answer.never()) why += "; " + deviceFinal("its texture was");
                                if (answer.action() == Refusal::Action::LoansEnd) why += "; " + FrameImpl::loansEndText();
                                break;
                            }
                        }
                    }
                    if (sb.block) {
                        if (regional(sd) || sd.carried || sb.block->queue) fr.hold(sb.block);
                        if (sd.kind == SlotKind::Texture && sd.carried && !sb.block->images.empty()) sb.texture = sb.block->images.front().texture;
                        sb.memId = sb.block->memId, sb.buffer = sb.block->buffer, sb.address = sb.block->address + sb.at;
                        sb.cpu = sb.block->cpu ? sb.block->cpu + sb.at : nullptr, sb.offset = sb.block->start + sb.at;
                    }
                }
                if (need && *need) {
                    // Undone without a trace: the retry is a recording of its own. Nothing it binds outlives the lock
                    // (its destructor runs without one): a product's memory is copied and dropped only under the
                    // device's lock, which resize's holder count relies on. Products are bound below this point, so
                    // the resets only keep that true if the order changes.
                    for (SlotBind& sb : r->slots) {
                        if (sb.block) fr.unhold(sb.block, true), sb.block = nullptr;  // its own unwind
                        sb.mem.reset(), sb.product.reset(), sb.surface.reset();
                    }
                    forgetLive(*r);
                    --recordingsAlive_;  // never a recording: its destructor finds no device
                    r->dev = nullptr;
                    return nullptr;
                }
                if (!why.empty()) {
                    for (SlotBind& sb : r->slots)
                        if (sb.block) fr.unhold(sb.block, true), sb.block = nullptr;  // its own unwind
                    // The backstop's refusal names the graph's shortfall now, with what it placed given back, so that
                    // one grow by it (either form) converges; a physical one carries none. Only on a placement
                    // refusal: no record runs the dry run.
                    if (memoryRefused == RefusalKind::Placement) {
                        r->refusalShortfall_ = fr.shortfallOf(placesOf(g, fr));
                        why += "; the graph's shortfall is " + std::to_string(r->refusalShortfall_) +
                               " bytes (Frame::grow(graph))";
                    }
                    r->refusalKind_ = memoryRefused;
                    r->refused_ = answer;
                    r->state_ = RecordingState::Refused;
                    r->refusal_ = why;
                    r->maybeDone(d);
                } else {
                    // Its pass opens refuse for memory outside the lock (the driver's answer before refuseOnRecorder
                    // takes it): the device's state and the frame's room as this hold finds them, the baseline its
                    // Device ticket is built from then (the same-hold rule: earlier, so a return in between calls it).
                    const AtCommit at = atCommit(fr.budget_);
                    r->openBase_ = {at.returnGen, at.credits, pressureState_.cohort, freesSettled_, fc.sample()};
                    if (!shared.empty()) {
                        r->inQueue = std::make_shared<const std::vector<uint8_t>>(shared);
                        r->whole = !g.pieces;
                        queueHeadsOf(*r);
                    }
                    if (backend_->runsNoKernel()) {
                        std::vector<Location> at;
                        for (const SlotBind& sb : r->slots) at.push_back({sb.buffer, sb.offset});
                        backend_->judgePlaced({r->id_, g, dv, at, opts_.sync, opts_.mutation});
                    }
                    // Committed: products, surfaces, seeds, the frame's kept slots.
                    auto conservative = Obligations{kStageCompute | kStageVertex | kStageFragment | kStageColorTarget |
                                                        kStageDepthTarget | kStageCopy | kStageTile,
                                                    kAccWrites & ~kAccStructureWrite, 0, false, false};
                    // A product's producer is the segment holding the last write of any of its components here.
                    std::map<ProductImpl*, int32_t> lastOfProduct;
                    for (uint32_t s = 0; s < g.slots.size(); ++s)
                        if (g.slots[s].own == Ownership::SharedDerived && g.slots[s].produced) {
                            int32_t& last = lastOfProduct.try_emplace(
                                static_cast<ProductImpl*>(bindings.slots[s].product.get()), -1).first->second;
                            last = std::max(last, dv.slots[s].lastWriteSegment);
                        }
                    for (uint32_t s = 0; s < g.slots.size(); ++s) {
                        const SlotDecl& sd = g.slots[s];
                        SlotBind& sb = r->slots[s];
                        const bool structure = sd.kind == SlotKind::Structure;
                        if (structure && dv.slots[s].lastWriteSegment >= 0) sb.built = std::make_shared<StructureContents>();
                        if (sd.own == Ownership::SharedDerived) {
                            const SlotBinding& b = bindings.slots[s];
                            auto p = std::static_pointer_cast<ProductImpl>(b.product);
                            if (structure && sd.produced) p->structures[b.component] = sb.built;
                            else if (structure) sb.held = p->structures[b.component];
                            sb.product = p, sb.component = b.component, sb.mem = p->mem[b.component];
                            const Allocation& pa = sb.mem->a;
                            sb.memId = p->memIds[b.component], sb.buffer = pa.buffer, sb.address = pa.address;
                            sb.cpu = pa.cpu, sb.texture = pa.texture, sb.offset = sb.mem->offset;
                            Seed& seed = r->seeds[s];
                            seed.product = true;
                            // Its memory's first producer alone: what a later one binds, an earlier one's segment may
                            // have settled, and work in flight may still use.
                            if (sd.produced && (opts_.poison || fillsLives())) {
                                sb.fresh = !std::exchange(p->poisoned[b.component], true);
                                if (sb.fresh && opts_.poison && sb.cpu) poisonFill(sb.cpu, pa.bytes);
                            }
                            if (sd.produced) {
                                // What an earlier, failed production wrote, and what readers read meanwhile.
                                seed.obligations = p->writes[b.component];
                                seed.obligations.writeStages |= p->abandoned[b.component].writeStages;
                                seed.obligations.writeAccess |= p->abandoned[b.component].writeAccess;
                                seed.obligations.readStages = p->readerStages[b.component];
                                if (p->producer.ledger != r->ledger) {  // once per product, not per component
                                    // The generation it replaces, unless it completed, may have segments running.
                                    if (p->writesKnown && p->state_ != ProductState::Complete)
                                        for (size_t c = 0; c < p->comps_.size(); ++c) {
                                            p->abandoned[c].writeStages |= p->writes[c].writeStages;
                                            p->abandoned[c].writeAccess |= p->writes[c].writeAccess;
                                        }
                                    p->state_ = ProductState::Producing;
                                    p->producer = {r->ledger, lastOfProduct.at(p.get())};
                                    ++p->generation;
                                }
                                // Readers recorded from now on name exactly these writes.
                                for (size_t c = 0; c < p->comps_.size(); ++c)
                                    if (c == b.component) {
                                        p->writes[c].writeStages = dv.slots[s].final.writeStages;
                                        p->writes[c].writeAccess = dv.slots[s].final.writeAccess;
                                    }
                                p->writesKnown = true;
                            } else {
                                seed.obligations = p->writesKnown ? p->writes[b.component] : conservative;
                                if (structure && !p->writesKnown)
                                    seed.obligations.writeStages = kStageStructure,
                                    seed.obligations.writeAccess = kAccStructureWrite;
                                seed.obligations.readStages = 0;
                                if (p->state_ == ProductState::Producing) {
                                    sb.producedBy = p->producer;
                                    const Verdict v = p->producer.verdict();
                                    seed.writerSeen = v != Verdict::Pending;
                                } else {
                                    seed.writerSeen = true;
                                }
                                sb.productGeneration = p->generation;
                            }
                        } else if (sd.own == Ownership::EncoderSurface) {
                            const SlotBinding& b = bindings.slots[s];
                            auto sf = std::static_pointer_cast<SurfaceImpl>(b.surface);
                            sb.surface = sf, sb.plane = b.plane;
                            sb.memId = sf->memIds[b.plane], sb.buffer = sf->allocs[b.plane].buffer;
                            sb.address = sf->allocs[b.plane].address, sb.cpu = sf->allocs[b.plane].cpu;
                            sb.texture = sf->allocs[b.plane].texture;
                            sf->state_ = SurfaceState::Bound;
                            sf->finisher = {r->ledger, -1};
                            sf->finishSerial = 0;
                            if (opts_.poison && sb.cpu) poisonFill(sb.cpu, sf->allocs[b.plane].bytes);
                        } else if (sd.carried) {
                            const Kept& k = fr.kept[sd.key];
                            sb.carriedFrom = k.lastWriter;
                            sb.held = k.structures;
                            // Only a graph that overwrites it waits for the readers: a reading one passes them on.
                            if (dv.slots[s].lastWriteSegment >= 0)
                                for (const SegRef& x : k.readers)
                                    if (x.pending()) sb.carriedReaders.push_back(x);
                            Seed& seed = r->seeds[s];
                            seed.obligations = k.obligations;
                            seed.writerSeen = !k.lastWriter ||
                                              k.lastWriter.verdict() != Verdict::Pending;
                        } else if (opts_.poison && sb.cpu && !regional(sd)) {
                            poisonFill(sb.cpu, sb.block->bytes);
                        }
                    }
                    // The frame's kept slots are now this graph's.
                    std::map<uint32_t, Kept> kept;
                    for (uint32_t s = 0; s < g.slots.size(); ++s) {
                        const SlotDecl& sd = g.slots[s];
                        if (sd.own != Ownership::FrameLocal || !sd.kept) continue;
                        Kept k;
                        k.block = r->slots[s].block;
                        k.structures = r->slots[s].built ? r->slots[s].built : r->slots[s].held;
                        fr.hold(k.block);
                        k.bytes = sd.kind != SlotKind::Texture ? sd.bytes : textureBytes(sd.texture);
                        const Obligations& f = dv.slots[s].final;
                        k.obligations = {f.writeStages, f.writeAccess, f.readStages, false, false};
                        if (sd.carried) {
                            const Obligations& prior = r->seeds[s].obligations;
                            if (f.seedWrites) k.obligations.writeStages |= prior.writeStages,
                                              k.obligations.writeAccess |= prior.writeAccess;
                            if (f.seedReads) k.obligations.readStages |= prior.readStages;
                        }
                        k.lastWriter = dv.slots[s].lastWriteSegment >= 0 ? SegRef{r->ledger, dv.slots[s].lastWriteSegment}
                                                                         : r->slots[s].carriedFrom;
                        // Its readers: this graph's last reading segment, after the earlier graphs' still pending when
                        // this one leaves what they read (it carried the slot and wrote none of it).
                        if (sd.carried && dv.slots[s].lastWriteSegment < 0)
                            if (auto old = fr.kept.find(sd.key); old != fr.kept.end())
                                for (const SegRef& x : old->second.readers)
                                    if (x.pending()) k.readers.push_back(x);
                        for (int32_t seg = int32_t(g.segments.size()) - 1; seg >= 0; --seg)
                            if (readsIn(g, s, uint32_t(seg))) {
                                k.readers.push_back({r->ledger, seg});
                                break;
                            }
                        kept[sd.key] = k;
                    }
                    for (auto& [key, k] : fr.kept) fr.unhold(k.block);
                    fr.kept = std::move(kept);
                    ++fr.liveRecordings;
                    r->counted = true;
                    // An error is not refused here: a graph with no segment is done at once.
                    if (g.segments.empty()) {
                        r->state_ = RecordingState::Submitted;
                        r->maybeDone(d);
                    }
                }
            }
        }
        if (!r->live() && r->state_ != RecordingState::Done) forgetLive(*r);
        // gpu.h, Recording::lists: a recording refused at record has none (none has opened a pass: no native list).
        if (r->state_ == RecordingState::Refused) r->lists_.clear();
    }
    runAll(d);
    // The caller's handle: its last release drops the recording at once (gpu.h, Recording::drop), whatever else holds
    // the recording meanwhile (a submission in flight holds it until delivery, by its own reference).
    struct CallerHandle {
        std::shared_ptr<RecordingImpl> impl;
        ~CallerHandle() {
            if (impl) impl->callerReleased();
        }
    };
    auto handle = std::make_shared<CallerHandle>();
    handle->impl = r;
    return std::shared_ptr<Recording>(handle, r.get());
}

SubmissionState& DeviceImpl::newSubmission(std::shared_ptr<SubmissionRec> rec) {
    rec->serial = nextSerial_++;
    backend_->delivery.made.store(rec->serial, std::memory_order_release);
    auto s = std::make_unique<SubmissionState>();
    s->rec = rec;
    // An error that found nothing outstanding goes to the next submission of work (a mark runs none): it is counted
    // already, and its record gains this serial, the one change an incident takes (gpu.h, Incident).
    if (!pendingNext_.empty() && !rec->mark) {
        for (uint64_t id : pendingNext_) {
            s->incidents.push_back(id);
            if (Incident* e = heldIncident(id)) e->serials.assign(1, rec->serial), e->pendingNext = false;
        }
        pendingNext_.clear();
    }
    SubmissionState& out = *s;
    leavingIdle();
    subs_[rec->serial] = std::move(s);
    return out;
}

void DeviceImpl::headUploads(SubmissionRec& rec, SubmissionState& s, Serial serial) {
    if (queuedUploads_.empty()) return;
    if (api_ == Api::Metal) {
        Command c;
        c.kind = Command::BeginEncoder;
        c.encoder = Encoder::Compute;
        rec.head.push_back(c);
    }
    auto& inFlight = uploadsInFlight_[serial];
    bool index = false;  // an Index range among the batch's targets: its dependency reaches the index fetch
    for (Upload& u : queuedUploads_) {
        index |= u.up.target.kind == MemKind::ResidentIndex;
        u.range->uploadSerial_.store(serial, std::memory_order_release);  // its carrier (ResidentRange::uploadSerial)
        Command c;
        c.kind = Command::Upload;
        c.pass = uint32_t(rec.uploads.size());
        rec.head.push_back(c);
        rec.uploads.push_back(u.up);
        if (u.native) rec.nativeUploads.push_back(std::move(u.native));  // recorded at commit: attached, not recorded
        s.uploads.push_back(u.range);
        inFlight.push_back(u);
    }
    queuedUploads_.clear();
    if (rec.queue == 0) lowerUploadBatch(rec.head, api_, opts_.sync, opts_.mutation, index);
}

// The bookkeeping is under the device's lock; the backend's queue submission is not (NX3), only under submitM_, which
// submitters alone take (before the device's lock): serials reach the backend in the order they were given, and no
// recording thread waits on a submission in progress.
// Whether a resumed pass's attachments and area are the suspended pass's (detail::continueRenderPass).
static bool sameInstance(const std::vector<Attachment>& a, const RenderArea& aa, const std::vector<Attachment>& b,
                         const RenderArea& ba) {
    if (a.size() != b.size() || aa.x != ba.x || aa.y != ba.y || aa.width != ba.width || aa.height != ba.height)
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const Attachment &x = a[i], &y = b[i];
        if (x.use != y.use || x.level != y.level || x.layer != y.layer || x.load != y.load || x.discard != y.discard ||
            x.store != y.store || x.resolve != y.resolve || x.clearDepth != y.clearDepth || !std::equal(x.clear, x.clear + 4, y.clear))
            return false;
    }
    return true;
}

Serial DeviceImpl::submit(std::span<const SegmentRef> refs) {
    // Under Oracle, submit waits for the submission (Backend::drain). On the delivering thread (inside a segment hook or
    // a completion waiter) it would wait for the thread that has to complete it.
    const bool waitsForItself = opts_.sync == SyncMode::Oracle && (role() == Role::Delivering || tlDelivering > 0);
    if (waitsForItself && refs.empty()) return 0;  // a submission of nothing would wait for itself too; it names no one
    RoleScope role_(Role::Submitting);
    struct Timed {
        uint64_t t0 = nowNs();
        ~Timed() {
            inst.submits.fetch_add(1, std::memory_order_relaxed);
            addMax(inst.submitNs, inst.submitMaxNs, nowNs() - t0);
        }
    } timed_;
    Deferred d;
    Serial serial = 0;
    std::shared_ptr<SubmissionRec> rec;
    SubmitGate::In in(submits_);
    std::unique_lock<SubmitMutex> order = submitters(submitM_);
    {
        DeviceLockInto l(m_, d);  // what it defers runs after the submitters' lock goes
        bool refused = false;
        // Every segment first: in order, ready, and behind what it reads.
        std::map<RecordingImpl*, uint32_t> nextOf;
        std::set<std::pair<const SegLedger*, int32_t>> earlier;
        auto submitted = [&](const SegRef& w) {
            return !w || w.serial() != 0 || earlier.count({w.ledger.get(), w.seg});
        };
        // Accepted as already Invalidated (gpu.h, Outcome: the layer runs nothing for a segment it knows at submit will
        // be Invalidated): the core's state at submit says something it is bound to is failed or will never be written.
        // A dependency's segment completed Failed or Invalidated (verdict Bad), will never be submitted, or is empty
        // earlier in this submission; an earlier segment of its own recording is empty in this submission; a product it
        // reads was bound in a generation the product's state marks Failed. A dependency still in flight is not.
        std::set<std::pair<const SegLedger*, int32_t>> emptyHere;
        std::set<const SegLedger*> emptyRecordings;
        std::vector<char> emptyOf(refs.size(), 0);
        auto doomed = [&](const SegRef& w) {
            return w && (w.verdict() == Verdict::Bad || w.ledger->emptyAtSubmit[size_t(w.seg)] || w.neverSubmitted() ||
                         emptyHere.count({w.ledger.get(), w.seg}));
        };
        size_t refIndex = 0;
        for (const SegmentRef& ref : refs) {
            // The recording's own, not the caller's handle (callerReleased): what the submission holds never keeps
            // the caller's handle alive.
            auto r = ref.recording ? static_cast<RecordingImpl*>(ref.recording.get())->shared_from_this()
                                   : std::shared_ptr<RecordingImpl>();
            if (!r || r->dev != this) {  // another device's recording: its state is under that device's lock
                refused = true;
                break;
            }
            auto [it, fresh] = nextOf.emplace(r.get(), r->submittedCount);
            std::string why;
            bool empty = emptyRecordings.count(r->ledger.get()) > 0;
            const PassGraph& g = *r->graph;
            const RecordingState st = r->state_.load(std::memory_order_acquire);
            if (st == RecordingState::Submitted || st == RecordingState::Done)
                why = "segment " + std::to_string(ref.segment) + " is already submitted (every segment is)";
            else if (!r->live()) why = "the recording is no longer recording";
            else if (ref.segment >= g.segments.size())
                why = "segment " + std::to_string(ref.segment) + " is past the recording's " +
                      std::to_string(g.segments.size());
            else if (waitsForItself)
                why = "under SyncMode::Oracle a submit waits for its submission, and this one was made on the delivering "
                      "thread (in a segment hook or a completion waiter), which would have to complete it";
            else if (ref.segment != it->second) why = "segment " + std::to_string(ref.segment) + " is not the recording's next";
            else if (r->listsEnded_[ref.segment].load(std::memory_order_acquire) != g.segments[ref.segment].listCount)
                why = "segment " + std::to_string(ref.segment) + " has lists not ended";
            // What is in the queue's memory lives inside one submission: every segment is here, one after another.
            else if (r->whole && ref.segment == 0)
                for (size_t n = 0; n < g.segments.size() && why.empty(); ++n)
                    if (refIndex + n >= refs.size() || refs[refIndex + n].segment != n ||
                        refs[refIndex + n].recording.get() != ref.recording.get())
                        why = "the recording uses the queue's memory, so its " + std::to_string(g.segments.size()) +
                              " segments go in one submission, one after another (PassGraph::pieces, for segments that go apart)";
            // A resumed render pass is the suspended one: the same attachments, load and clear, store and area.
            if (why.empty() && ref.segment < g.segments.size())
                for (uint32_t li = g.segments[ref.segment].firstList + 1;
                     li < g.segments[ref.segment].firstList + g.segments[ref.segment].listCount && why.empty(); ++li)
                    if (r->resumesAt(li) && !sameInstance(r->lists_[li - 1]->suspendedAtts, r->lists_[li - 1]->suspendedArea,
                                                          r->lists_[li]->resumedAtts, r->lists_[li]->resumedArea))
                        why = "segment " + std::to_string(ref.segment) + ": list " + std::to_string(li) +
                              " resumes list " + std::to_string(li - 1) +
                              "'s render pass with other attachments or area (a resumed pass is the suspended one: "
                              "its attachments, load and clear, store and area are the same)";
            // An unguarded pool's header no fill or copy had covered when it was declared: every earlier pass is
            // recorded now (this segment's lists have ended, and every earlier segment was submitted).
            {
                TimedLock<LeafMutex> hl(r->bumpM_);  // later segments' lists may be recording beside it
                for (const RecordingImpl::OpenHeader& h : r->openHeaders)
                    if (why.empty() && r->derived->segmentOfList[r->derived->listOfPass[h.pass]] == ref.segment &&
                        !r->headerWritten(h.pass, h.slot, h.offset))
                        why = r->headerUnwritten(h);
            }
            if (r->hasStructures && why.empty()) {
                const RecordingImpl::HeldAt held = r->heldAt();
                for (uint32_t p = 0; p < g.passes.size() && why.empty(); ++p)
                    if (r->derived->segmentOfList[r->derived->listOfPass[p]] == ref.segment) why = r->unnamedStructure(p, held);
            }
            for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s) {
                const SlotFacts& f = r->derived->slots[s];
                if (!std::binary_search(f.segments.begin(), f.segments.end(), ref.segment)) continue;
                const SlotDecl& sd = g.slots[s];
                const SlotBind& sb = r->slots[s];
                if (sd.own == Ownership::SharedDerived && !sd.produced) {
                    ProductImpl& p = *sb.product;
                    const bool replaced = p.generation != sb.productGeneration;
                    // A reader of an Empty or Failed product was refused at record (gpu.h, ProductState): bound
                    // here, it was bound Complete, which it stays in that generation, or bound to a producer.
                    // Bound to a producing generation: empty once that generation is Failed in the product's state
                    // (replaced by a newer one, or Failed still) or its last write is known bad; else behind it.
                    if (sb.producedBy && (replaced || doomed(sb.producedBy) ||
                                               (failedGenerationEmpty_ && p.state_ == ProductState::Failed)))
                        empty = true;
                    else if (sb.producedBy ? !submitted(sb.producedBy) : p.state_ != ProductState::Complete)
                        why = "segment " + std::to_string(ref.segment) + " reads product '" + p.label_ +
                              "' before its producer is submitted";
                }
                // A carried slot: empty when its last write is known bad (the core holds no failed state for a write
                // still in flight; the binding holds the kept memory, so such a dependent runs, ordered, and is
                // Invalidated at its completion); else behind it.
                if (sd.own == Ownership::FrameLocal && sd.carried && sb.carriedFrom && doomed(sb.carriedFrom))
                    empty = true;
                else if (sd.own == Ownership::FrameLocal && sd.carried && !submitted(sb.carriedFrom))
                    why = "segment " + std::to_string(ref.segment) + " reads carried slot " + r->slotName(s) +
                          " before its last writer is submitted";
                // An overwrite goes after every reader of what it overwrites (the last writer's own graph's, and
                // those of graphs that carried it unwritten), in submission order, this submit's included.
                if (why.empty() && sd.own == Ownership::FrameLocal && sd.carried && writesIn(g, s, ref.segment))
                    for (const SegRef& reader : sb.carriedReaders)
                        if (!submitted(reader) && !reader.neverSubmitted()) {
                            why = "segment " + std::to_string(ref.segment) + " writes carried slot " + r->slotName(s) +
                                  " before segment " + std::to_string(reader.seg) + " of recording " +
                                  std::to_string(reader.ledger->recording) +
                                  ", which reads what the slot holds, is submitted";
                            break;
                        }
                // A carried Readback slot's bytes are read by the CPU in the hook of its last writer's segment: a
                // write of it waits for that hook to return (the CPU reads between graphs).
                if (why.empty() && sd.own == Ownership::FrameLocal && sd.carried && sb.block &&
                    sb.block->kind == MemKind::Readback && sb.carriedFrom && sb.carriedFrom.verdict() == Verdict::Pending &&
                    !sb.carriedFrom.neverSubmitted() && writesIn(g, s, ref.segment))  // never submitted: no hook to wait for
                    why = "segment " + std::to_string(ref.segment) + " of recording " + std::to_string(r->id_) +
                          " writes carried Readback slot " + r->slotName(s) + " before the onSegment hook of segment " +
                          std::to_string(sb.carriedFrom.seg) + " of recording " +
                          std::to_string(sb.carriedFrom.ledger->recording) +
                          " (its last earlier write) has returned";
            }
            if (!why.empty()) {
                // gpu.h, Device::submit: a stopped recording counts nothing and keeps its state (its stop said why); a
                // Submitted or Done one counts the error and names it, keeping its state; one still Recording is
                // Refused.
                if (st == RecordingState::Submitted || st == RecordingState::Done) {
                    // After Done, synchronous only: its onDone has been delivered, so nothing waits for it there.
                    // After Done: an incident naming the recording and no serial, which nothing delivers.
                    if (st == RecordingState::Done) {
                        Incident e = layerIncident(LayerRule::Submit, "submit: " + why);
                        e.scope = IncidentScope::Recording, e.recording = r->id_;
                        countIncident(std::move(e));
                    } else {
                        r->countError(LayerRule::Submit, "submit: " + why);
                    }
                    if (r->refusal_.empty()) r->refusal_ = "submit: " + why;
                } else {
                    r->refuse("submit: " + why, d, LayerRule::Submit);
                }
                refused = true;
                break;
            }
            ++it->second;
            earlier.insert({r->ledger.get(), int32_t(ref.segment)});
            if (empty) {
                emptyHere.insert({r->ledger.get(), int32_t(ref.segment)});
                emptyRecordings.insert(r->ledger.get());
                emptyOf[refIndex] = 1;
            }
            ++refIndex;
        }
        if (!refused) {
            rec = std::make_shared<SubmissionRec>();
            SubmissionState& s = newSubmission(rec);
            serial = rec->serial;
            headUploads(*rec, s, serial);
            if (api_ == Api::Vulkan && lastTransfer_ > waitedTransfer_) {
                if (opts_.mutation != Mutation::TransferWait || opts_.sync == SyncMode::Oracle)
                    // Everything after it may read the copies (and fetch indices from an Index range's).
                    rec->waits.push_back({lastTransfer_, transferWaitStages(transferIndex_, facts_.rays.enabled)});
                waitedTransfer_ = lastTransfer_;
                transferIndex_ = false;
            }
            for (size_t ri = 0; ri < refs.size(); ++ri) {
                const SegmentRef& ref = refs[ri];
                auto r = static_cast<RecordingImpl*>(ref.recording.get())->shared_from_this();
                const PassGraph& g = *r->graph;
                const uint32_t seg = ref.segment;
                SegState& st = r->segs[seg];
                r->ledger->serial[seg] = serial;
                st.empty = emptyOf[ri] != 0;
                SegmentRec sr;
                {
                    std::lock_guard<LeafMutex> pl(r->pinM_);
                    st.uploads = r->uploadingPins;
                    for (auto& p : r->pins) sr.pinned.push_back(p->alloc.id);
                    for (auto& g : r->groups) sr.pinnedGroups.push_back(g->allocations);
                }
                sr.recording = r->id_, sr.frame = r->frame ? r->frame->seq_ : 0, sr.segment = seg, sr.graph = r->graph;
                for (const SlotBind& sb : r->slots) sr.slotPlace.push_back({sb.buffer, sb.offset});
                sr.inQueue = r->inQueue, sr.derived = r->derived;
                for (uint32_t li = g.segments[seg].firstList; li < g.segments[seg].firstList + g.segments[seg].listCount; ++li) {
                    if (st.empty) {  // the backend never gets it: it goes with the submission's state
                        s.unrun.push_back(std::move(r->lists_[li]->nat));
                        continue;
                    }
                    sr.lists.push_back(r->lists_[li]->commands);
                    sr.native.push_back(std::move(r->lists_[li]->nat));
                }
                if (!st.empty) lowerSegmentEnd(sr.end, *r->derived, seg, opts_.sync);
                for (uint32_t sl = 0; sl < g.slots.size(); ++sl) {
                    const SlotFacts& f = r->derived->slots[sl];
                    const auto at = std::lower_bound(f.segments.begin(), f.segments.end(), seg);
                    if (at == f.segments.end() || *at != seg) continue;
                    const SlotFacts::Stages& used = f.stages[size_t(at - f.segments.begin())];
                    const SlotDecl& sd = g.slots[sl];
                    SlotBind& sb = r->slots[sl];
                    if (sd.own == Ownership::SharedDerived && !sd.produced) {
                        if (sb.producedBy) st.reads.push_back(sb.producedBy);
                        if (st.empty) continue;  // it reads nothing on the device
                        sb.product->readerStages[sb.component] |= used.all;
                    }
                    // A producer's own reads count too: a later production (a retry, at once) overwrites the memory
                    // while they may still run.
                    if (sd.own == Ownership::SharedDerived && sd.produced && sb.product && !st.empty)
                        sb.product->readerStages[sb.component] |= used.reads;
                    if (sd.own == Ownership::FrameLocal && sd.carried && sb.carriedFrom) st.reads.push_back(sb.carriedFrom);
                    if (sd.own == Ownership::EncoderSurface && sb.surface) {
                        for (uint32_t p = 0; p < g.passes.size(); ++p)
                            if (g.passes[p].kind == PassKind::HandOff &&
                                r->derived->segmentOfList[r->derived->listOfPass[p]] == seg)
                                for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i)
                                    if (g.uses[i].slot == sl) {
                                        sb.surface->state_ = SurfaceState::Finished;
                                        sb.surface->finisher = {r->ledger, int32_t(seg)};
                                        sb.surface->finishSerial = serial;
                                    }
                    }
                }
                if (!r->pendingIncidents.empty()) {
                    st.incidents = std::move(r->pendingIncidents);
                    r->pendingIncidents.clear();
                }
                if (!st.empty) rec->segments.push_back(std::move(sr));
                s.segs.push_back({r, seg});
                ++r->submittedCount;
                r->lastSerial = serial;
                if (r->submittedCount == r->segs.size() && r->live()) r->state_ = RecordingState::Submitted;
            }
            // What an empty segment would have written is settled at once, in serial order, so that what is submitted
            // after it sees it (gpu.h, Outcome): a product whose last write lies there is Failed, a slot it would have
            // kept is not kept, and its recording, with segments left, is Refused (no error: the stop says why). Its
            // events are delivered in serial order as any segment's.
            for (size_t ri = 0; ri < refs.size(); ++ri) {
                if (!emptyOf[ri]) continue;
                auto r = static_cast<RecordingImpl*>(refs[ri].recording.get())->shared_from_this();
                const uint32_t seg = refs[ri].segment;
                r->ledger->emptyAtSubmit[seg] = 1;  // its verdict at its event; its recording is poisoned there, behind
                settleBad(*r, seg);                 // its earlier segments, which complete as they would have
                if (r->live() && r->submittedCount < r->segs.size())
                    r->stop(RecordingState::Refused,
                            "segment " + std::to_string(seg) + " was invalidated at submit: what it reads failed or "
                            "will never be written",
                            d);
            }
            // A submission of empty segments alone still goes to the backend, with no lists: an ordinary submission
            // that signals its serial, delivered in serial order by whoever delivers on the device.
        }
    }
    if (rec) handToBackend(rec);
    order.unlock();
    in.leave();
    runAll(d);
    if (serial && rec && opts_.sync == SyncMode::Oracle) {
        // Under Oracle submit waits for its submission's delivery, not only its end on the device: another deliverer
        // (mark, a completion in the gap before its pump) may hold that delivery, and this pump then returns at once.
        // Never on the delivering thread: such a submit was refused above.
        backend_->drain(serial);
        pump();
        DeviceUniqueLock l(m_);
        l.unlock();  // what this hold deferred runs before it waits
        l.runTaken();
        l.lock();
        l.waitOn(cv_, [&] { return delivered_ >= serial; });
    }
    return serial;
}

void DeviceImpl::settleBad(RecordingImpl& r, uint32_t from) {
    // Slot by slot, from segment `from` of the recording on: its products fail, its kept slots go, its surfaces are not
    // given; what an earlier segment settled stays as it was. It does not touch segments submitted before `from`: those
    // complete as they would have (the recording's later segments are poisoned only where a verdict turns bad: pump).
    const PassGraph& g = *r.graph;
    for (uint32_t s = 0; s < g.slots.size(); ++s) {
        const SlotDecl& sd = g.slots[s];
        SlotBind& sb = r.slots[s];
        if (sd.own == Ownership::SharedDerived && sd.produced && sb.product && sb.product->producer.ledger == r.ledger &&
            sb.product->producer.seg >= int32_t(from)) {
            sb.product->state_ = ProductState::Failed;
        }
        if (sd.own == Ownership::FrameLocal && sd.kept && r.frame) {
            auto it = r.frame->kept.find(sd.key);
            if (it != r.frame->kept.end() && it->second.lastWriter.ledger == r.ledger && it->second.lastWriter.seg >= int32_t(from)) {
                r.frame->unhold(it->second.block);
                r.frame->kept.erase(it);
            }
        }
    }
    // A kept slot this recording carried and passed on unwritten names an earlier writer; nothing of it lies here.
}

void DeviceImpl::settleGood(RecordingImpl& r, uint32_t seg) {
    const PassGraph& g = *r.graph;
    for (uint32_t s = 0; s < g.slots.size(); ++s) {
        const SlotDecl& sd = g.slots[s];
        SlotBind& sb = r.slots[s];
        if (sd.own == Ownership::SharedDerived && sd.produced && sb.product && sb.product->producer.ledger == r.ledger &&
            sb.product->producer.seg == int32_t(seg) && sb.product->state_ == ProductState::Producing) {
            sb.product->state_ = ProductState::Complete;
            sb.product->producer = {};
        }
    }
}

void DeviceImpl::pump() {
    // Whoever pumps delivers (gpu.h, the Delivering role): the completion thread, and a caller's thread whose call
    // completes work itself (mark, Oracle).
    RoleScope role_(Role::Delivering);
    DeliveryDepth depth_;
    DeviceUniqueLock l(m_);
    if (delivering_) return;
    delivering_ = true;
    deliverer_ = std::this_thread::get_id();
    for (;;) {
        auto it = subs_.find(delivered_ + 1);
        if (it == subs_.end() || !it->second->finished) break;
        parkAt(ParkPoint::Delivery);  // testing: delivery held after the device ended it (the delivery watchdog's case)
        SubmissionState& s = *it->second;
        const Serial serial = it->first;
        {
            const uint64_t t = nowNs();
            inst.delivered.fetch_add(1, std::memory_order_relaxed);
            if (s.endedAtNs) inst.endedOnHost.fetch_add(1, std::memory_order_relaxed);
            const uint64_t ended = s.endedAtNs ? s.endedAtNs : s.finishedAtNs;
            if (ended) {
                addMax(inst.finishToDeliveryNs, inst.finishToDeliveryMaxNs, t > ended ? t - ended : 0);
                // Ended before the previous serial's delivery was over: held behind it (serial order) that long.
                if (lastDeliveredAtNs_ > ended) {
                    inst.delayedBehindEarlier.fetch_add(1, std::memory_order_relaxed);
                    addMax(inst.heldBehindEarlierNs, inst.heldBehindEarlierMaxNs, lastDeliveredAtNs_ - ended);
                }
            }
        }
        // Counted against the submission itself: its own incidents and the device's verdict, and the unscoped ones
        // counted while it is outstanding (read again after every unlocked stretch below: they belong to it).
        const auto counted = [&s] { return s.failed || !s.incidents.empty(); };
        Outcome worst = counted() ? Outcome::Failed : Outcome::Completed;
        std::vector<std::shared_ptr<RangeImpl>> settledUploads;  // let go with no lock held
        // Done with on the device: the copies' staging goes back to its pool and the budget now; the ranges themselves
        // settle with the submission's final outcome (below).
        if (auto u = uploadsInFlight_.find(serial); u != uploadsInFlight_.end()) {
            Deferred d;
            for (Upload& up : u->second) {
                resident_->credit(up.charged);
                giveStaging(up.staging);  // back to the staging pool: nothing is freed per upload
            }
            uploadsInFlight_.erase(u);
            l.unlock();
            runAll(d);
            l.lock();
            if (counted()) worst = Outcome::Failed;
        }
        // Each segment's verdict, in order, after its hook. A good verdict is provisional until the final settlement:
        // what the segment wrote (a product's Complete) is settled there, and a later segment of this submission that
        // reads it already sees the verdict.
        std::vector<size_t> good;  // indices into s.segs
        for (size_t i = 0; i < s.segs.size(); ++i) {
            auto rec = s.segs[i].rec;
            const uint32_t seg = s.segs[i].seg;
            SegState& st = rec->segs[seg];
            // A submission with an error counted against it did not complete cleanly: every segment of it failed.
            Outcome o = Outcome::Completed;
            if (counted() || !st.incidents.empty()) o = Outcome::Failed;
            else if (st.empty || rec->poisoned) o = Outcome::Invalidated;
            else {
                for (const SegRef& w : st.reads)
                    if (w && w.verdict() != Verdict::Good) o = Outcome::Invalidated;
                for (auto& r : st.uploads)
                    if (r->copyFailed) o = Outcome::Invalidated;
            }
            // The ranges it read while they were Uploading are needed no longer: a retired one goes back to its budget
            // now, not when the recording's handle goes (released below, with no lock held).
            for (auto& r : st.uploads) settledUploads.push_back(std::move(r));
            st.uploads.clear();
            st.outcome = o;
            if (o == Outcome::Failed || (o == Outcome::Invalidated && worst == Outcome::Completed)) worst = o;
            SegmentEventImpl ev;
            ev.seg = seg;
            ev.c.serial = serial, ev.c.outcome = o;
            ev.c.incidents = s.incidents;
            ev.c.incidents.insert(ev.c.incidents.end(), st.incidents.begin(), st.incidents.end());
            std::sort(ev.c.incidents.begin(), ev.c.incidents.end());
            auto hook = rec->segmentHook;
            st.inHook = true;
            if (hook) {
                l.unlock();
                struct Scope {
                    InHook prev = tlInHook;
                    Scope(const void* r, uint32_t sg) { tlInHook = {r, sg}; }
                    ~Scope() { tlInHook = prev; }
                } inHook_(rec.get(), seg);
                timedHook([&] { hook(ev); });
                hook = nullptr;  // the last copy, if the hook replaced itself: destroyed with no lock held
                l.lock();
            }
            st.inHook = false;
            // Read again under the lock: an error or a loss reported while the hook ran belongs to this submission.
            if (o != Outcome::Failed && (counted() || !st.incidents.empty())) {
                o = st.outcome = Outcome::Failed;
                worst = Outcome::Failed;
            }
            Deferred d;
            if (o != Outcome::Completed || ev.rejected) {
                rec->ledger->verdict[seg] = Verdict::Bad;
                rec->poisoned = true;  // its later segments are Invalidated
                if (ev.rejected && o == Outcome::Completed) {
                    st.outcome = Outcome::Failed;
                    worst = Outcome::Failed;  // its submission's too, over Invalidated (gpu.h, Outcome)
                }
                settleBad(*rec, seg);
                // Its onDone waits for the final settlement (below), as every recording's of this submission does.
                if (rec->live()) rec->stop(RecordingState::Refused,
                                           ev.rejected ? "segment " + std::to_string(seg) + " rejected: " + ev.reason
                                                       : "segment " + std::to_string(seg) + " " + outcomeName(o),
                                           d, false);
            } else {
                rec->ledger->verdict[seg] = Verdict::Good;  // provisional: the final settlement may fail it
                good.push_back(i);
                if (facts_.timestamps) {
                    const PassGraph& g = *rec->graph;
                    for (uint32_t li = g.segments[seg].firstList; li < g.segments[seg].firstList + g.segments[seg].listCount; ++li)
                        for (uint32_t p = g.lists[li].firstPass; p < g.lists[li].firstPass + g.lists[li].passCount; ++p)
                            if (g.passes[p].kind == PassKind::Timestamp)
                                rec->timestamps[p] = backend_->timestamp({serial, rec->id_, p}), rec->timestampSerial[p] = serial;
                }
            }
            if (!d.empty()) {
                l.unlock();
                runAll(d);
                l.lock();
            }
        }
        // The final settlement (gpu.h, SegmentEvent), under the hold that ends this delivery: from here the submission
        // leaves subs_, and nothing more is counted against it. Keyed on the incidents counted against the submission,
        // never on its worst outcome: an owner's rejection fails the submission and leaves its other recordings'
        // good segments as they were. An incident counted since a segment's verdict (a hook's, an onDone's of an
        // earlier delivery, a driver thread's message) fails every good segment, what it wrote and the copies at its head.
        Deferred final;
        const bool clean = !counted();
        if (!clean) worst = Outcome::Failed;
        for (size_t i : good) {
            auto& rec = s.segs[i].rec;
            const uint32_t seg = s.segs[i].seg;
            if (clean) {
                settleGood(*rec, seg);
                continue;
            }
            rec->segs[seg].outcome = Outcome::Failed;
            rec->ledger->verdict[seg] = Verdict::Bad;
            rec->poisoned = true;
            const PassGraph& g = *rec->graph;
            for (uint32_t li = g.segments[seg].firstList; li < g.segments[seg].firstList + g.segments[seg].listCount; ++li)
                for (uint32_t p = g.lists[li].firstPass; p < g.lists[li].firstPass + g.lists[li].passCount; ++p)
                    if (g.passes[p].kind == PassKind::Timestamp) rec->timestamps[p] = 0;  // none for a failed one
            settleBad(*rec, seg);
            if (rec->live())
                rec->stop(RecordingState::Refused,
                          "segment " + std::to_string(seg) + " Failed: an incident was counted against its submission",
                          final, false);
        }
        for (auto& r : s.uploads) {  // the copies at its head, by the same key
            if (!clean) r->copyFailed = true;
            if (r->state_ == RangeState::Uploading) r->state_ = clean ? RangeState::Published : RangeState::Failed;
        }
        for (const auto& sg : s.segs) {
            const SegState& st = sg.rec->segs[sg.seg];
            if (!st.incidents.empty()) worst = Outcome::Failed;
            ++sg.rec->settledCount;
        }
        for (const auto& sg : s.segs) sg.rec->maybeDone(final);  // onDone after the final settlement: queued, run below
        Completion c;
        c.serial = serial, c.outcome = worst, c.incidents = s.incidents;
        if (worst == Outcome::Completed && facts_.timestamps && opts_.submissionTiming)
            c.gpuStartNs = s.gpuStartNs, c.gpuEndNs = s.gpuEndNs;
        for (const auto& sg : s.segs) {  // and its recordings' incidents, which it delivered
            const SegState& st = sg.rec->segs[sg.seg];
            c.incidents.insert(c.incidents.end(), st.incidents.begin(), st.incidents.end());
        }
        std::sort(c.incidents.begin(), c.incidents.end());
        s.settled = true;
        // Its recordings' onDone, after the final settlement and before the submission counts as delivered (wait's
        // return means they have returned), with no lock held.
        if (!final.empty()) {
            l.unlock();
            runAll(final);
            l.lock();
        }
        auto waiters = std::move(s.waiters);
        // The submission's state goes with no lock held: it may hold a recording's last reference, and with it the
        // recording's hooks and what they own.
        std::unique_ptr<SubmissionState> gone = std::move(it->second);
        subs_.erase(it);
        if (idleLocked()) becameIdle();
        // The completion is published with the delivery, in the hold that moves delivered_: before it, answer() reads
        // the window by the old delivered serial, and this serial's slot is still an older one's (inside onDone above).
        keep(c);
        delivered_ = serial;
        if (heldNext_ && serial >= heldNext_) {  // the backend lets go of what it held until here: the step may free it
            heldNext_ = 0;  // found again by the step's pass over the list
            dueHeld_ = true;
            reclaimCv_.notify_all();
        }
        backend_->delivery.delivered.store(serial, std::memory_order_release);
        backend_->delivery.count.fetch_add(1, std::memory_order_relaxed);
        cv_.notify_all();
        l.unlock();
        l.runTaken();  // what this delivery deferred (a credit's waiters, a destructor's callbacks) runs now
        settledUploads.clear();  // the ranges' last handles: a destructor runs what its credit deferred as it unlocks
        for (auto& fn : waiters) timedHook([&] { fn(c); });
        waiters.clear();  // what the waiters own, with no lock held
        gone.reset();
        l.lock();
        lastDeliveredAtNs_ = nowNs();
    }
    delivering_ = false;
    cv_.notify_all();  // a close waits for it
}

void DeviceImpl::onComplete(Serial serial, std::function<void(const Completion&)> fn) {
    DeviceUniqueLock l(m_);
    if (serial <= delivered_) {
        Completion c;
        try {
            c = answer(serial);
        } catch (const SerialForgotten& e) {
            c.serial = serial, c.outcome = Outcome::Failed, c.what = e.what();
        }
        l.unlock();
        callOut(fn, c);
        return;
    }
    auto it = subs_.find(serial);
    if (it == subs_.end()) {
        Completion c;
        c.serial = serial, c.outcome = Outcome::Failed, c.what = "no such submission";
        l.unlock();
        callOut(fn, c);
        return;
    }
    it->second->waiters.push_back(std::move(fn));
}

Serial DeviceImpl::mark() {
    RoleScope role_(Role::Submitting);
    Serial serial;
    {
        DeviceLock l(m_);
        auto rec = std::make_shared<SubmissionRec>();
        rec->mark = true;
        SubmissionState& s = newSubmission(rec);
        s.finished = true;
        serial = rec->serial;
    }
    pump();
    return serial;
}

Completion DeviceImpl::wait(Serial serial) {
    DeviceUniqueLock l(m_);
    if (serial >= nextSerial_) throw SubmissionFailed(serial, Outcome::Failed, "no such submission");
    l.unlock();  // what this hold deferred runs before it waits
    l.runTaken();
    l.lock();
    l.waitOn(cv_, [&] { return delivered_ >= serial; });
    const Completion c = answer(serial);
    if (c.outcome != Outcome::Completed) {
        // Its first incident's text, as the record still holds it (gpu.h, Incident), else its own `what`.
        const std::string why = !c.incidents.empty() ? incidentText(c.incidents.front()) : c.what;
        throw SubmissionFailed(serial, c.outcome, "submission " + std::to_string(serial) + " " + outcomeName(c.outcome) +
                                                      (why.empty() ? "" : ": " + why));
    }
    return c;
}

const char* rangeStateWord(RangeState s) {
    switch (s) {
        case RangeState::Refused: return "refused";
        case RangeState::Allocated: return "allocated";
        case RangeState::Uploading: return "uploading";
        case RangeState::Published: return "published";
        case RangeState::Failed: return "failed";
        case RangeState::Retired: return "retired";
    }
    return "unknown";
}

// A creation's maker (gpu.h, "Room"): entered in its reserving hold, left in the one hold of its end, or, on an
// exceptional exit, by this guard, which gives back its reservation and what it made (speculative) as a refusal would.
struct DeviceImpl::CreationGuard {
    DeviceImpl* d;
    BudgetImpl* b;
    uint64_t charge;
    MakerEntry entry;
    std::vector<Allocation>* made = nullptr;
    bool active = false;
    uint64_t staging = 0;  // counted in stagingUsed_ from before its make
    ~CreationGuard() {
        if (!active) return;
        Deferred dd;
        {
            DeviceLock l(d->m_);
            uint64_t spec = 0;
            if (made)
                for (const Allocation& a : *made) spec += d->rollBackMade(a);
            b->rollBack(charge);
            d->stagingUsed_ -= staging;
            d->leaveMaker(entry, needplan::Exit::Undone, spec);
        }
        d->m_.settle(dd);
    }
};

// Reserved under the lock, made outside it, published under it (the threading model); nothing sees the range before it
// is returned. A kept range of its size class (the steady loop's) is taken under the lock, with no driver call.
std::shared_ptr<ResidentRange> DeviceImpl::allocate(Budget& budget, uint64_t bytes, std::string label,
                                                    Lineage retryOf, ResidentUsage usage) {
    const uint64_t size = alignUp(bytes), memory = memoryFor(bytes);  // its charge, and what the device gives it
    const bool index = usage == ResidentUsage::Index;
    const MemKind kind = index ? MemKind::ResidentIndex : MemKind::Resident;
    LineageScope lineage(retryOf, fixedShape(index ? LineageOp::AllocateIndex : LineageOp::Allocate, std::array{bytes}));
    BudgetImpl* b = nullptr;
    std::shared_ptr<RangeImpl> r;
    CreationGuard guard{this, nullptr, size, {}};
    AtCommit at;
    {
        DeviceLock l(m_);
        b = ours(budget);
        r = std::make_shared<RangeImpl>(this, b ? b : resident_.get(), bytes, std::move(label), false, usage);
        lineage.at(b);
        auto refuse = [&](std::string why, Refusal a) {
            r->state_ = RangeState::Refused;
            r->refusal_ = std::move(why);
            r->refused_ = a;
            return r;
        };
        if (!b) return refuse(foreign(budget), TA::never());
        // The budget would charge nothing for the device's smallest allocation.
        if (bytes == 0) return refuse("range '" + r->label_ + "' has no bytes", TA::never());
        if (!b->everFits(size))
            return refuse(tooLarge("range '" + r->label_ + "' of " + std::to_string(size) + " bytes", b, size),
                          TA::never());
        if (!b->fits(size))
            return refuse("refused by budget '" + b->name() + "' (" + std::to_string(b->room()) + " bytes free, " +
                              std::to_string(size) + " asked)",
                          roomWait(needplan::Obstacle::Budget, b, size));
        if (kept_.take(kind, memory, r->alloc)) {  // no driver call, no maker
            b->charge(size);
            r->charged = size;
            return r;
        }
        if (!gateAvailable())
            return refuse("the device is under memory pressure and another call is making memory: range '" +
                              r->label_ + "' waits for the gate",
                          gateWait(b, size));
        if (presentedHeld()) {
            std::string why;
            Refusal a = standingForValue(b, size, why, "range '" + r->label_ + "'");
            return refuse(std::move(why), a);
        }
        b->charge(size);  // a reservation: made outside the lock, then kept (the range's charge) or rolled back
        guard.b = b, guard.entry = enterMaker(b, false), guard.active = true;
        at = atCommit(b);
    }
    Allocation a;
    const bool ok = create(kind, SlotKind::Bytes, memory, {}, a);
    DeviceLock l(m_);
    guard.active = false;
    if (ok) {
        r->alloc = a;
        r->charged = size;
        leaveMaker(guard.entry, needplan::Exit::Published, 0);
        return r;
    }
    notePressure();
    b->rollBack(size);  // its reservation back: a marked change, no credit
    leaveMaker(guard.entry, needplan::Exit::Refused, 0);
    r->state_ = RangeState::Refused;
    r->refused_ = deviceAnswer(guard.entry, at, b, size, 0, nullptr);
    r->refusal_ = r->refused_.never() ? deviceFinal("range '" + r->label_ + "' was") : deviceRefused();
    return r;
}

std::shared_ptr<ResidentGroup> DeviceImpl::group(std::span<const std::shared_ptr<ResidentRange>> of, std::string* why) {
    std::vector<std::shared_ptr<RangeImpl>> ranges;
    ranges.reserve(of.size());
    const auto refuse = [&](std::string text) {
        if (why) *why = "a group of ranges: " + std::move(text);
        return nullptr;
    };
    if (of.empty()) return refuse("it names none");
    for (const auto& range : of) {
        auto r = std::static_pointer_cast<RangeImpl>(range);
        if (!r) return refuse("one of them is null");
        if (r->dev_ != this) return refuse("'" + r->label_ + "' is another device's");
        if (!r->alloc.id) return refuse("'" + r->label_ + "' has no memory");
        ranges.push_back(std::move(r));
    }
    return std::make_shared<GroupImpl>(this, std::move(ranges));
}

// As allocate: reserved, made (the texture and its table entry) with no lock held, published.
std::shared_ptr<ResidentRange> DeviceImpl::allocateTexture(Budget& budget, const TextureDesc& t, std::string label,
                                                           Lineage retryOf) {
    const uint64_t bytes = textureBytes(t), size = alignUp(bytes);
    LineageScope lineage(retryOf, fixedShape(LineageOp::Texture, textureWords(t)));
    BudgetImpl* b = nullptr;
    std::shared_ptr<RangeImpl> r;
    std::vector<Allocation> made;
    made.reserve(1);  // owned from its make on: nothing that can throw comes between the make and `made`
    CreationGuard guard{this, nullptr, size, {}, &made};
    AtCommit at;
    {
        DeviceLock l(m_);
        b = ours(budget);
        r = std::make_shared<RangeImpl>(this, b ? b : resident_.get(), bytes, std::move(label), true);
        lineage.at(b);
        r->desc_ = t;
        auto refuse = [&](std::string why, Refusal a) {
            r->state_ = RangeState::Refused;
            r->refusal_ = std::move(why);
            r->refused_ = a;
            return r;
        };
        if (!b) return refuse(foreign(budget), TA::never());
        // A texture of no texels: the budget would charge nothing for what the device allocates.
        if (bytes == 0) return refuse("texture '" + r->label_ + "' has no bytes", TA::never());
        if (std::string m = ownTextureRefusal(t); !m.empty())  // a texture this device makes none of
            return refuse("texture '" + r->label_ + "': " + m, TA::never());
        if (!b->everFits(size))
            return refuse(tooLarge("texture '" + r->label_ + "' of " + std::to_string(size) + " bytes", b, size),
                          TA::never());
        if (!b->fits(size))
            return refuse("refused by budget '" + b->name() + "' (" + std::to_string(b->room()) + " bytes free, " +
                              std::to_string(size) + " asked)",
                          roomWait(needplan::Obstacle::Budget, b, size));
        if (!gateAvailable())
            return refuse("the device is under memory pressure and another call is making memory: texture '" +
                              r->label_ + "' waits for the gate",
                          gateWait(b, size));
        if (presentedHeld()) {
            std::string why;
            Refusal a = standingForValue(b, size, why, "texture '" + r->label_ + "'");
            return refuse(std::move(why), a);
        }
        b->charge(size);  // a reservation: made outside the lock, then kept (the range's charge) or rolled back
        guard.b = b, guard.entry = enterMaker(b, false), guard.active = true;
        at = atCommit(b);
    }
    Allocation a;
    (void)takeRefusal();  // none left from an earlier call on this thread
    const bool ok = create(MemKind::Resident, SlotKind::Texture, bytes, t, a);
    if (ok) made.push_back(a);
    const TableIndex index = ok ? backend_->tableEntry(a) : kNoTableIndex;
    const std::string why = ok ? std::string() : takeRefusal();
    DeviceLock l(m_);
    guard.active = false;
    if (ok && index != kNoTableIndex) {
        r->alloc = a;
        r->index_ = index;
        r->charged = size;
        leaveMaker(guard.entry, needplan::Exit::Published, 0);
        return r;
    }
    // A texture with no table entry (the table full) has no name long-lived data could hold: refused like one the
    // device did not make, its memory freed (speculative: named by nothing yet), and the reclaim step asked to run, as
    // the entries it frees are what a later texture needs.
    const uint64_t spec = ok ? rollBackMade(a) : 0;
    notePressure();
    b->rollBack(size);  // as allocate
    leaveMaker(guard.entry, needplan::Exit::Refused, spec);
    r->state_ = RangeState::Refused;
    r->refused_ = deviceAnswer(guard.entry, at, b, size, ok ? 1 : 0, nullptr);
    r->refusal_ = ok                    ? "texture '" + r->label_ + "' refused: the device's resource table is full"
                  : why.empty()         ? deviceRefused()
                                        : "refused by the device: " + why;
    if (r->refused_.never()) r->refusal_ = deviceFinal("texture '" + r->label_ + "' was") + " (" + r->refusal_ + ")";
    return r;
}

std::unique_ptr<Staged> DeviceImpl::stage(const std::shared_ptr<ResidentRange>& range, Lineage retryOf) {
    RoleScope role_(Role::Committing);
    auto r = std::static_pointer_cast<RangeImpl>(range);
    LineageScope lineage(retryOf, fixedShape(LineageOp::Stage, std::array{r ? r->bytes_ : 0}));
    lineage.at(resident_.get());
    auto s = std::make_unique<StagedImpl>(this, r);
    uint64_t size = 0, charge = 0;
    CreationGuard guard{this, resident_.get(), 0, {}};
    AtCommit at;
    {
        DeviceLock l(m_);
        auto refuse = [&](std::string why, Refusal a) -> std::unique_ptr<Staged> {
            s->refusal_ = std::move(why);
            s->refused_ = a;
            return std::move(s);
        };
        // Another device's range: nothing to stage (its commit returns false), and no memory of this device's.
        if (!r || r->dev_ != this) return refuse("the range is another device's", TA::never());
        if (r->state_ != RangeState::Allocated)
            return refuse("the range is " + std::string(rangeStateWord(r->state_)) + ", not Allocated", TA::never());
        // The budget counts the copy's bytes; the pool's memory is of a few sizes (stagingClass), its rounding no budget's.
        size = stagingClass(r->bytes_);
        charge = charges::staging(r->bytes_);
        if (!resident_->everFits(charge))
            return refuse(tooLarge("a staging charge of " + std::to_string(charge) + " bytes", resident_.get(), charge),
                          TA::never());
        if (!resident_->fits(charge))  // refused: no bytes, and the range stays Allocated
            return refuse("refused by budget '" + resident_->name() + "' (" + std::to_string(resident_->room()) +
                              " bytes free, " + std::to_string(charge) + " asked)",
                          roomWait(needplan::Obstacle::Budget, resident_.get(), charge));
        if (takeStaging(size, s->alloc)) {  // from the staging pool: no driver call, no maker
            resident_->charge(charge);
            s->charged = charge;
            return s;
        }
        if (!gateAvailable())
            return refuse("the device is under memory pressure and another call is making memory: the staging "
                          "memory waits for the gate",
                          gateWait(resident_.get(), charge));
        if (presentedHeld()) {
            std::string why;
            Refusal a = standingForValue(resident_.get(), charge, why, "the staging memory");
            return refuse(std::move(why), a);
        }
        resident_->charge(charge);  // a reservation: made outside the lock, then kept or rolled back
        s->charged = charge;
        guard.charge = charge, guard.entry = enterMaker(resident_.get(), false), guard.active = true;
        // Used from here, not from when it is made: a buffer that comes back during the make would leave the loop one
        // short again, and it would make one and free one each time its uploads pass what the pool holds.
        guard.staging = size, stagingUsed_ += size;
        boundStaging();
        at = atCommit(resident_.get());
    }
    // A size the pool has none of idle: made outside the lock, and the pool's from now.
    Allocation a;
    const bool ok = backend_->allocate(MemKind::Staging, size, a);
    if (ok) countBackendAlloc(MemKind::Staging);
    parkAt(ParkPoint::Made);  // testing: its answer held before the lock is taken again
    DeviceLock l(m_);
    guard.active = false;
    if (ok) {
        a.kind = MemKind::Staging;
        s->alloc = a;
        stagingHeld_ += size, ++stagingMade_;
        leaveMaker(guard.entry, needplan::Exit::Published, 0);
        return s;
    }
    notePressure();
    stagingUsed_ -= size;
    resident_->rollBack(s->charged);  // as allocate
    leaveMaker(guard.entry, needplan::Exit::Refused, 0);
    s->refused_ = deviceAnswer(guard.entry, at, resident_.get(), s->charged, 0, nullptr);
    s->refusal_ = s->refused_.never() ? deviceFinal("the staging memory was") : deviceRefused();
    s->charged = 0;
    return s;
}

Serial DeviceImpl::flushUploads() {
    RoleScope role_(Role::Submitting);
    std::shared_ptr<SubmissionRec> rec;
    Deferred d;
    {
        SubmitGate::In in(submits_);
        std::unique_lock<SubmitMutex> order = submitters(submitM_);
        {
            DeviceLockInto l(m_, d);
            if (!queuedUploads_.empty()) {
                rec = std::make_shared<SubmissionRec>();
                SubmissionState& s = newSubmission(rec);
                headUploads(*rec, s, rec->serial);
            }
        }
        if (rec) handToBackend(rec);
    }
    runAll(d);
    return rec ? rec->serial : mark();
}

void DeviceImpl::handToBackend(const std::shared_ptr<SubmissionRec>& rec) {
    tlSubmitting = rec->serial;
    struct Submitting {  // the thread's submitting mark goes however this ends
        ~Submitting() { tlSubmitting = 0; }
    } submitting_;
    parkAt(ParkPoint::Submission);
    const uint64_t t0 = nowNs();
    try {
        backend_->submit(rec);
    } catch (...) {
        // An exception out of a backend's submit is a lost device (gpu.h), and the fault may be the layer's own: the
        // process ends here, on this thread, by the loss's line and SIGABRT (deviceLostByFault), under the submitters'
        // lock and taking no other. Nothing is allocated on the way: the exception's own text is the detail.
        const char* backend = backend_->runsNoKernel() ? "trace" : backendName(facts_.backend);
        try {
            throw;
        } catch (const std::exception& e) {
            detail::deviceLostByFault(backend, "SubmitThrew", "exception", 0, rec->serial, e.what());
        } catch (...) {
        }
        detail::deviceLostByFault(backend, "SubmitThrew", "exception", 0, rec->serial,
                                  "an exception not derived from std::exception (on Metal, an Objective-C exception)");
    }
    // The backend took the serial (core.h, submit): it wrote lastSubmitted on this thread before returning, and only
    // submit writes it, so a completion that already retired the submission leaves it in place.
    if (const Serial took = backend_->lastSubmitted.load(std::memory_order_relaxed); took < rec->serial) {
        const DeviceFacts f = backend_->facts();
        detail::stallAbort("[gpu] the %s backend (%s) returned from submit without taking serial %llu (it took %llu): "
                           "nothing would complete it: aborting\n",
                           backendName(f.backend), f.adapter.c_str(), (unsigned long long)rec->serial,
                           (unsigned long long)took);
    }
    inst.backendSubmitNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
}

// ---- Products' memory (gpu.h, "A product's memory") -----------------------------------------------------------------

// Under the lock: a place for each part, among what the root's products hold where there is one. What is to be made is
// counted at the root from here on.
void DeviceImpl::place(BudgetImpl* root, Placing& p) {
    p.root = root;
    ProductChunks& of = products_[root];
    const auto make = [&](Placing::Part& x, uint64_t bytes, bool shared) {
        Placing::Fresh f;
        f.arena.alloc.kind = x.kind, f.arena.alloc.bytes = bytes, f.shared = shared, f.apart = x.apart, f.counts = bytes;
        if (shared) f.arena.free[0] = bytes;
        root->products.held += bytes;
        x.fresh = int(p.fresh.size());
        p.fresh.push_back(std::move(f));
    };
    const auto clear = [&](uint64_t image) { return backend_->textureClear(image); };
    if (!of.pending.empty() && std::ranges::any_of(p.parts, &Placing::Part::texture)) clearPending(root);
    for (Placing::Part& x : p.parts) {
        if (x.apart) {
            x.how = OwnedAlloc::How::Apart;
            make(x, x.own, false);
            continue;
        }
        if (x.bytes <= products::kShare && !x.structure && !opts_.poison) {
            x.how = OwnedAlloc::How::Shared;
            int arena = -1;
            if (takeFit(of.shared, x.kind, x.bytes, x.align, facts_.limits.textureBorder, arena, x.offset)) {
                x.chunk = of.shared[size_t(arena)].alloc;
                continue;
            }
            for (size_t i = 0; i < p.fresh.size() && x.fresh < 0; ++i) {  // one this call makes
                if (!p.fresh[i].shared) continue;
                std::vector<Arena> one;
                one.push_back(std::move(p.fresh[i].arena));
                if (takeFit(one, x.kind, x.bytes, x.align, facts_.limits.textureBorder, arena, x.offset)) x.fresh = int(i);
                p.fresh[i].arena = std::move(one.front());
            }
            if (x.fresh >= 0) continue;
            uint64_t total = 0;
            for (const Arena& c : of.shared) total += c.alloc.kind == x.kind ? c.alloc.bytes : 0;
            const uint64_t size = products::chunkSize(x.bytes, total);
            // A kept one: of this size, or a larger, or a smaller that holds it.
            KeptMemory::Entry e;
            bool kept = false;
            for (uint64_t c = size; !kept && c <= products::kChunk; c *= 2) kept = kept_.take(x.kind, c, nullptr, clear, e);
            for (uint64_t c = size / 2; !kept && c >= std::max(products::kLeastChunk, x.bytes); c /= 2)
                kept = kept_.take(x.kind, c, nullptr, clear, e);
            if (kept) {
                if (e.image) retire({{}, e.image});
                Arena a;
                a.alloc = e.alloc, a.free[0] = e.alloc.bytes;
                of.shared.push_back(std::move(a));
                std::vector<Arena>& all = of.shared;
                (void)takeFit(all, x.kind, x.bytes, x.align, facts_.limits.textureBorder, arena, x.offset);
                x.chunk = all[size_t(arena)].alloc;
                continue;
            }
            if (const uint64_t c = sharedChunk(root, x.bytes, total); c && root->productsFit(c)) {
                make(x, c, true);
                std::vector<Arena> one;
                one.push_back(std::move(p.fresh.back().arena));
                (void)takeFit(one, x.kind, x.bytes, x.align, facts_.limits.textureBorder, arena, x.offset);
                p.fresh.back().arena = std::move(one.front());
                continue;
            }
        }
        x.how = OwnedAlloc::How::Alone;
        const uint64_t c = aloneChunk(x.own, x.texture);
        KeptMemory::Entry e;
        const TextureDesc* const same = x.texture ? &x.desc : nullptr;
        if (kept_.take(x.kind, c, same, clear, e) || (c != x.own && kept_.take(x.kind, x.own, same, clear, e))) {
            x.chunk = e.alloc, x.ahead = e.ahead;
            if (e.image && e.desc == x.desc) x.image = e.image;
            else if (e.image) retire({{}, e.image});
            continue;
        }
        make(x, root->productsFit(c) ? c : x.own, false);
    }
}

// Under the lock: the size of a new shared chunk for a component of `bytes`, beside `total` in others of its kind: the largest
// the device is not known to refuse now; 0 for none.
uint64_t DeviceImpl::sharedChunk(BudgetImpl* root, uint64_t bytes, uint64_t total) {
    ProductChunks& of = products_[root];
    if (of.refusedIn != freesBegun_) of.refused = ~uint64_t(0);
    uint64_t size = products::chunkSize(bytes, total);
    const uint64_t most = facts_.limits.maxSlotBytes;
    while (size >= of.refused || (most && size > most)) {
        size /= 2;
        if (size < std::max(products::kLeastChunk, bytes)) return 0;
    }
    return size;
}

// Under the lock: what of the chunks for such components is not there, as `p.fresh`, counted at the root. It looks, and takes
// nothing: what stands is another product's meanwhile. A place not free yet is one here: it is by the time these come.
void DeviceImpl::placeAhead(BudgetImpl* root, Placing& p) {
    p.root = root;
    ProductChunks& of = products_[root];
    std::vector<Arena> shared = of.shared;
    for (const ProductChunks::Pending& x : of.pending)
        if (const auto a = std::ranges::find(shared, x.chunk, [](const Arena& c) { return c.alloc.id; }); a != shared.end())
            giveRange(*a, x.offset, x.bytes);
    std::map<std::pair<MemKind, uint64_t>, size_t> spoken;  // of the kept chunks, by this call
    const auto kept = [&](MemKind k, uint64_t bytes) {
        size_t& n = spoken[{k, bytes}];
        return n < kept_.count(k, bytes) && ++n;
    };
    const auto make = [&](MemKind k, uint64_t bytes) {  // beside what is kept
        ProductsHeld& h = root->products;
        if (!BudgetImpl::within(satAdd(h.held - h.leaving, root->kept), bytes, root->productsHold())) return false;
        Placing::Fresh f;
        f.arena.alloc.kind = k, f.arena.alloc.bytes = f.counts = bytes;
        h.held += bytes;
        p.fresh.push_back(std::move(f));
        return true;
    };
    for (const Placing::Part& x : p.parts) {
        if (x.apart) continue;
        if (x.bytes <= products::kShare && !x.structure && !opts_.poison) {
            int arena = -1;
            uint64_t offset = 0, total = 0, size = 0;
            if (takeFit(shared, x.kind, x.bytes, x.align, facts_.limits.textureBorder, arena, offset)) continue;
            for (const Arena& c : shared) total += c.alloc.kind == x.kind ? c.alloc.bytes : 0;
            for (uint64_t c = products::kChunk; !size && c >= std::max(products::kLeastChunk, x.bytes); c /= 2)
                if (kept(x.kind, c)) size = c;
            if (!size) size = sharedChunk(root, x.bytes, total), size = size && make(x.kind, size) ? size : 0;
            if (size) {
                Arena a;
                a.alloc.kind = x.kind, a.alloc.bytes = size, a.free[0] = size;
                shared.push_back(std::move(a));
                (void)takeFit(shared, x.kind, x.bytes, x.align, facts_.limits.textureBorder, arena, offset);
                continue;
            }
        }
        const uint64_t c = aloneChunk(x.own, x.texture);
        if (!kept(x.kind, c) && (c == x.own || !kept(x.kind, x.own))) (void)make(x.kind, c);
    }
}

// With no lock held: the memory the call makes, then the images. False when the device refuses it, once every chunk it
// refused was asked for at its parts' own sizes.
bool DeviceImpl::make(Placing& p) {
    for (size_t i = 0; i < p.fresh.size(); ++i) {
        const auto ask = [&](size_t n) {
            Placing::Fresh& f = p.fresh[n];
            const uint64_t bytes = f.arena.alloc.bytes;
            const MemKind kind = f.arena.alloc.kind;
            const auto x = std::ranges::find(p.parts, int(n), &Placing::Part::fresh);
            Allocation a;
            const bool ok = f.apart && x->texture ? create(MemKind::Product, SlotKind::Texture, 0, x->desc, a)
                                                  : create(kind, SlotKind::Bytes, bytes, {}, a);
            if (ok) f.arena.alloc = a, f.made = true;
            return ok;
        };
        if (ask(i)) continue;
        const uint64_t refused = p.fresh[i].arena.alloc.bytes;
        uint64_t least = 0;
        for (const Placing::Part& x : p.parts) least += x.fresh == int(i) ? x.own : 0;
        if (p.fresh[i].apart || least >= refused) return false;
        const bool shared = p.fresh[i].shared;
        // Each at its own size instead, the first in this one's place.
        bool first = true;
        for (Placing::Part& x : p.parts) {
            if (x.fresh != int(i)) continue;
            Placing::Fresh f;
            f.arena.alloc.kind = x.kind, f.arena.alloc.bytes = x.own, f.counts = x.own;
            x.how = OwnedAlloc::How::Alone, x.offset = 0;
            if (std::exchange(first, false)) p.fresh[i] = std::move(f);
            else x.fresh = int(p.fresh.size()), p.fresh.push_back(std::move(f));
        }
        {
            DeviceLock l(m_);
            p.root->products.held -= refused - least;
            if (shared) {
                ProductChunks& of = products_[p.root];
                of.refused = of.refusedIn == freesBegun_ ? std::min(of.refused, refused) : refused, of.refusedIn = freesBegun_;
            }
        }
        if (!ask(i)) return false;
    }
    for (Placing::Part& x : p.parts) {
        if (x.fresh >= 0) x.chunk = p.fresh[size_t(x.fresh)].arena.alloc;
        if (!x.texture || x.image || x.apart) continue;
        x.image = backend_->placeTexture(x.chunk, x.offset, x.desc);
        if (!x.image) return false;
    }
    return true;
}

// Under the lock: what the call placed is its components', and its shared chunks are everyone's. Only its first line can throw.
void DeviceImpl::publish(BudgetImpl* root, Placing& p, std::span<const std::shared_ptr<OwnedAlloc>> into) {
    ProductChunks& of = products_[root];
    of.shared.reserve(of.shared.size() + p.fresh.size());
    for (size_t i = 0; i < p.parts.size(); ++i) {
        const Placing::Part& x = p.parts[i];
        OwnedAlloc& m = *into[i];
        m.how = x.how, m.offset = x.offset, m.desc = x.desc, m.bytes = x.how == OwnedAlloc::How::Shared ? x.bytes : x.own;
        m.a = m.chunk = x.chunk;
        if (x.texture && !x.apart) m.a.texture = x.image;
        if (x.how != OwnedAlloc::How::Shared) continue;
        m.a.bytes = x.bytes;
        if (m.a.address) m.a.address += x.offset;
        if (m.a.cpu) m.a.cpu += x.offset;
    }
    for (Placing::Fresh& f : p.fresh)
        if (f.shared) of.shared.push_back(std::move(f.arena));
}

// Under the lock: a call that came to nothing. What it took goes back, and what it made goes to its free, speculative:
// its bytes, for the maker's exit.
uint64_t DeviceImpl::undo(BudgetImpl* root, Placing& p) {
    uint64_t spec = 0;
    for (Placing::Part& x : p.parts) {
        const bool here = x.fresh < 0;  // in memory that was there before the call
        if (x.how == OwnedAlloc::How::None || (x.apart && here)) continue;
        if (!here) {
            if (x.image) retire({{}, x.image});
        } else if (x.how == OwnedAlloc::How::Alone) {
            keepProductChunk(root, x.chunk, x.image, x.desc, x.ahead);
        } else if (x.image) {
            letGoImage(root, x.chunk.id, x.offset, x.bytes, x.image, true), spec += x.bytes;
        } else {
            giveShare(root, x.chunk.id, x.offset, x.bytes);
        }
    }
    for (Placing::Fresh& f : p.fresh)
        if (f.made) spec += retireProduct(root, f.arena.alloc, 0, true, retired_, f.counts);
        else root->products.held -= f.counts;
    p.parts.clear(), p.fresh.clear();
    return spec;
}

void DeviceImpl::letGoProduct(OwnedAlloc& m) {
    BudgetImpl* const root = m.budget->root();
    if (m.how == OwnedAlloc::How::Apart) retireProduct(root, m.chunk, 0, false, retired_, m.bytes);
    else if (m.how == OwnedAlloc::How::Alone) keepProductChunk(root, m.chunk, m.a.texture, m.desc, false);
    else if (m.a.texture) letGoImage(root, m.chunk.id, m.offset, m.bytes, m.a.texture, false);
    else giveShare(root, m.chunk.id, m.offset, m.bytes);
}

// A share whose texture nobody uses any more: the image goes in the reclaim step. The share is free then, or as soon as
// somebody looks for a place and the backend says that nothing submitted names the image (clearPending).
void DeviceImpl::letGoImage(BudgetImpl* root, uint64_t chunk, uint64_t offset, uint64_t bytes, uint64_t image,
                            bool undone) {
    products_[root].pending.push_back({++placeIds_, chunk, offset, bytes, image, undone});
    Retired r;
    r.placed = image, r.products = root, r.place = placeIds_;
    retire(r);
}

void DeviceImpl::clearPending(BudgetImpl* root) {
    std::vector<ProductChunks::Pending>& v = products_[root].pending;
    for (size_t i = v.size(); i-- > 0;) {
        if (!backend_->textureClear(v[i].texture)) continue;
        const ProductChunks::Pending x = v[i];
        v.erase(v.begin() + std::ptrdiff_t(i));
        placeFree(root, x);
    }
}

// Its product's credit came before the place did, so the place is a credit of its own for who was refused in between. One of a
// call that came to nothing is acknowledged as the memory such a call made is: a credit would call that very call again.
void DeviceImpl::placeFree(BudgetImpl* root, const ProductChunks::Pending& x) {
    giveShare(root, x.chunk, x.offset, x.bytes);
    if (!x.undone) return root->roomCameBack();
    for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) b->deviceReleased();
    needplan::acknowledged(pressureState_, x.bytes, x.bytes);
    m_.changed();
}

void DeviceImpl::placeCleared(BudgetImpl* root, uint64_t place) {
    std::vector<ProductChunks::Pending>& v = products_[root].pending;
    const auto it = std::ranges::find(v, place, &ProductChunks::Pending::id);
    if (it == v.end()) return;  // free already
    const ProductChunks::Pending x = *it;
    v.erase(it);
    placeFree(root, x);
}

void DeviceImpl::giveShare(BudgetImpl* root, uint64_t chunk, uint64_t offset, uint64_t bytes) {
    std::vector<Arena>& v = products_[root].shared;
    const auto it = std::ranges::find_if(v, [&](const Arena& a) { return a.alloc.id == chunk; });
    assert(it != v.end() && "a share of a chunk that is gone");
    if (it == v.end()) return;
    giveRange(*it, offset, bytes);
    if (it->free.begin()->second != it->alloc.bytes) return;
    const Allocation whole = it->alloc;
    v.erase(it);
    keepProductChunk(root, whole, 0, {}, false);
}

// A chunk with no product: kept for the next, as letGo keeps a range, within what the root's products may hold.
void DeviceImpl::keepProductChunk(BudgetImpl* root, const Allocation& chunk, uint64_t image, const TextureDesc& desc, bool ahead) {
    if (deviceWaitStands()) {
        retireProduct(root, chunk, image, false, retired_);
        return;
    }
    KeptMemory::Entry e{chunk, root, 0, activeNow(), role() == Role::Other && framesInFlight_ == 0};
    e.ahead = ahead, e.image = image, e.desc = desc;
    kept_.push(e);
    root->boundKept();
    reclaimCv_.notify_all();
}

uint64_t DeviceImpl::retireProduct(BudgetImpl* root, Allocation chunk, uint64_t image, bool speculative, std::vector<Retired>& to,
                                   uint64_t counts) {
    if (image) to.push_back({{}, image});
    chunk.speculative = speculative;
    Retired r{chunk};
    r.products = root, r.counts = counts;
    root->products.leaving += r.holds();
    to.push_back(r);
    if (&to == &retired_) dueHeld_ = true, reclaimCv_.notify_all();
    return chunk.bytes;
}

// Reserved under the lock, made with no lock held, published under it (the threading model); nothing sees the product
// before it is returned.
std::shared_ptr<Product> DeviceImpl::product(Budget& budget, std::vector<ComponentDesc> comps, std::string label,
                                             Lineage retryOf) {
    LineageScope lineage(retryOf, listShape(LineageOp::Product, comps));
    Placing placing;
    for (const ComponentDesc& c : comps) placing.add(*this, c);
    std::shared_ptr<ProductImpl> p;
    BudgetImpl* b = nullptr;
    uint64_t total = 0;
    ProductCall call{this, placing};
    AtCommit at;
    const auto publishes = [&] {
        publish(b->root(), placing, p->mem);
        for (size_t i = 0; i < p->comps_.size(); ++i) {
            p->memIds[i] = nextMemId();
            p->mem[i]->budget = b, p->mem[i]->charged = charged(p->comps_[i]);
        }
    };
    {
        DeviceLock l(m_);
        b = ours(budget);
        lineage.at(b);
        p = std::make_shared<ProductImpl>(this, b ? b : derived_.get(), std::move(comps), std::move(label));
        if (!reserveProduct(*p, b, budget, total, placing)) return p;
        if (!placing.drives()) return publishes(), p;  // no driver call, no maker
        call.b = b, call.charge = total, call.entry = enterMaker(b, false), call.active = true;
        at = atCommit(b);
    }
    const bool ok = make(placing);
    DeviceLock l(m_);
    if (!ok) {
        call.leave(needplan::Exit::Refused);
        p->mem.clear();  // its wrappers, empty: nothing to free
        p->state_ = ProductState::Refused;
        p->refused_ = deviceAnswer(call.entry, at, b, total, 0, nullptr);
        p->refusal_ = p->refused_.never() ? deviceFinal("product '" + p->label_ + "' was") : deviceRefused();
        return p;
    }
    publishes();
    call.active = false;
    leaveMaker(call.entry, needplan::Exit::Published, 0);
    return p;
}

// Under the lock: a product's checks, its places, its budget charged and, where it asks the driver for anything, the gate
// passed (false, with its refusal, when it is refused).
bool DeviceImpl::reserveProduct(ProductImpl& pr, BudgetImpl* b, Budget& budget, uint64_t& total, Placing& placing) {
    ProductImpl* p = &pr;
    total = 0;
    for (const ComponentDesc& c : p->comps_) total += charged(c);
    p->writes.resize(p->comps_.size());
    p->readerStages.resize(p->comps_.size());
    p->abandoned.resize(p->comps_.size());
    p->poisoned.resize(p->comps_.size());
    p->structures.resize(p->comps_.size());
    p->memIds.resize(p->comps_.size());
    auto refuse = [&](std::string why, Refusal a) {
        p->state_ = ProductState::Refused;
        p->refusal_ = std::move(why);
        p->refused_ = a;
        p->mem.clear();
        return false;
    };
    if (!b) return refuse(foreign(budget), TA::never());
    // A component of no bytes: the budget would charge nothing for the device's smallest allocation (256 bytes).
    for (const ComponentDesc& c : p->comps_)
        if ((c.kind != SlotKind::Texture ? c.bytes : textureBytes(c.texture)) == 0)
            return refuse("component '" + c.label + "' has no bytes", TA::never());
    for (const ComponentDesc& c : p->comps_)
        if (std::string m = c.kind == SlotKind::Structure ? rayRefusal(facts_) : std::string(); !m.empty())
            return refuse("component '" + c.label + "' holds acceleration structures, and " + m, TA::never());
    for (const ComponentDesc& c : p->comps_)  // a texture this device makes none of
        if (std::string m = c.kind == SlotKind::Texture ? ownTextureRefusal(c.texture) : std::string(); !m.empty())
            return refuse("component '" + c.label + "': " + m, TA::never());
    if (!b->everFits(total))
        return refuse(tooLarge("product '" + p->label_ + "' of " + std::to_string(total) + " bytes", b, total),
                      TA::never());
    if (!b->fits(total))
        return refuse("refused by budget '" + b->name() + "'", roomWait(needplan::Obstacle::Budget, b, total));
    while (p->mem.size() < p->comps_.size()) p->mem.push_back(std::make_shared<OwnedAlloc>(this));
    place(b->root(), placing);
    if (placing.drives() && !gateAvailable()) {
        undo(b->root(), placing);
        return refuse("the device is under memory pressure and another call is making memory: product '" + p->label_ +
                          "' waits for the gate",
                      gateWait(b, total));
    }
    if (placing.drives() && presentedHeld()) {
        undo(b->root(), placing);
        std::string why;
        Refusal a = standingForValue(b, total, why, "product '" + p->label_ + "'");
        return refuse(std::move(why), a);
    }
    b->root()->products.charged += total;
    b->charge(total);  // kept, or rolled back by product, its one caller. It sends what is kept and in the way of a new chunk to its free
    return true;
}

uint64_t DeviceImpl::makeAhead(Budget& budget, std::span<const ComponentDesc> comps) {
    if (framePath(role()) || opts_.guard || !opts_.poolProducts) return 0;
    Placing placing;
    for (const ComponentDesc& c : comps) placing.add(*this, c);
    std::erase_if(placing.parts, [](const Placing::Part& x) { return x.apart || !x.bytes; });
    ProductCall call{this, placing};
    {
        DeviceLock l(m_);
        BudgetImpl* const b = ours(budget);
        if (!b || pressureState_.gated || pressure_ || deviceWaitStands() || systemLevelLocked() != SystemMemory::Normal) return 0;
        placeAhead(b->root(), placing);
        placing.parts.clear();  // what is there stays there
        if (placing.fresh.empty()) return 0;
        call.b = b, call.entry = enterMaker(b, false), call.active = true;
    }
    for (Placing::Fresh& f : placing.fresh) {
        Allocation a;
        if (!create(f.arena.alloc.kind, SlotKind::Bytes, f.arena.alloc.bytes, {}, a)) break;
        f.arena.alloc = a, f.made = true;
    }
    DeviceLock l(m_);
    BudgetImpl* const root = call.b->root();
    uint64_t made = 0;
    for (Placing::Fresh& f : placing.fresh) {
        if (!f.made) continue;
        KeptMemory::Entry e{f.arena.alloc, root, 0, activeNow()};
        e.ahead = true;
        kept_.push(e);
        f.made = false, made += f.counts, root->products.held += f.counts;  // `undo` counts it off with those not made
    }
    // One that the device refused is nobody's refusal: nothing waits for it, and nothing goes for it.
    call.leave(needplan::Exit::Undone);
    root->boundKept();
    return made;
}

// Reserved under the lock, made with no lock held, published under it (the threading model).
detail::SurfaceAnswer DeviceImpl::makeSurface(std::vector<PlaneDesc> planes, std::string label, Lineage retryOf) {
    detail::SurfaceAnswer out;
    // A plane this device makes no texture of: refused by name to the caller, for good (nothing to wait for). Nothing is
    // raised: with no recording in scope an error would reach submissions that have nothing to do with it.
    for (size_t i = 0; i < planes.size(); ++i)
        if (std::string m = planes[i].kind == SlotKind::Texture ? ownTextureRefusal(planes[i].texture) : std::string();
            !m.empty()) {
            out.refused = TA::never();
            out.what = "surface '" + label + "' plane " + std::to_string(i) + ": " + m;
            return out;
        }
    LineageScope lineage(retryOf, listShape(LineageOp::Surface, planes));
    lineage.at(surface_.get());
    uint64_t total = 0;
    for (const PlaneDesc& p : planes) total += alignUp(p.kind != SlotKind::Texture ? p.bytes : textureBytes(p.texture));
    // Owned from its make on, as product's: `made` reserved, the surface and its vectors made before the memory.
    std::vector<Allocation> made;
    made.reserve(planes.size());
    CreationGuard guard{this, surface_.get(), total, {}, &made};
    AtCommit at;
    {
        DeviceLock l(m_);
        BudgetImpl* sb = surface_.get();
        if (!sb->everFits(total)) {
            out.refused = TA::never();
            return out;
        }
        if (!sb->fits(total)) {
            out.refused = roomWait(needplan::Obstacle::Budget, sb, total);
            return out;
        }
        if (!gateAvailable()) {
            out.refused = gateWait(sb, total);
            return out;
        }
        if (presentedHeld()) {
            std::string why;
            out.refused = standingForValue(sb, total, why, "surface '" + label + "'");
            return out;
        }
        sb->charge(total);  // a reservation: made outside the lock, then kept or rolled back
        guard.entry = enterMaker(surface_.get(), false), guard.active = true;
        at = atCommit(sb);
    }
    auto sf = std::make_shared<SurfaceImpl>(this, std::move(planes), std::move(label));
    sf->allocs.reserve(sf->planes_.size()), sf->memIds.reserve(sf->planes_.size());
    for (const PlaneDesc& p : sf->planes_) {
        Allocation a;
        if (!create(MemKind::Surface, p.kind, p.bytes, p.texture, a)) break;
        made.push_back(a);
    }
    DeviceLock l(m_);
    guard.active = false;
    if (made.size() != sf->planes_.size()) {
        uint64_t spec = 0;
        for (const Allocation& a : made) spec += rollBackMade(a);  // what it made: to its free, speculative
        notePressure();
        surface_->rollBack(total);  // as allocate
        leaveMaker(guard.entry, needplan::Exit::Refused, spec);
        out.refused = deviceAnswer(guard.entry, at, surface_.get(), total, made.size(), nullptr);
        return out;
    }
    for (const Allocation& a : made) sf->allocs.push_back(a), sf->memIds.push_back(nextMemId());
    sf->charged = total;
    leaveMaker(guard.entry, needplan::Exit::Published, 0);
    out.surface = std::move(sf);
    return out;
}

// Its textures made with no lock held, then charged and published in one hold: nothing is reserved meanwhile, so no
// maker enters. What a refusal or a throw leaves goes with the surface that holds it, which has been charged nothing.
detail::SurfaceAnswer DeviceImpl::importSurface(SurfaceImport in) {
    detail::SurfaceAnswer out;
    const uint64_t bytes = alignUpSat(in.bytes);
    // Under the lock: answered with the live surface of this memory, or for want of the budget's room.
    auto answered = [&] {
        BudgetImpl* sb = surface_.get();
        if (auto it = imports_.find(in.key); it != imports_.end()) out.surface = it->second.lock();
        if (out.surface) return true;
        if (!sb->everFits(bytes)) out.refused = TA::never();
        else if (!sb->fits(bytes)) out.refused = roomWait(needplan::Obstacle::Budget, sb, bytes);
        else return false;
        return true;
    };
    {
        DeviceLock l(m_);
        if (answered()) return out;
    }
    auto sf = std::make_shared<SurfaceImpl>(this, std::move(in.planes), std::move(in.label));
    sf->allocs.reserve(sf->planes_.size()), sf->memIds.reserve(sf->planes_.size());
    for (size_t i = 0; i < sf->planes_.size(); ++i) {
        Allocation a;
        const std::string why = backend_->importPlane(in.object, i, sf->planes_[i].texture, a);
        if (!why.empty()) {
            out.refused = TA::never();
            out.what = "surface '" + sf->label_ + "' plane " + std::to_string(i) + ": " + why;
            return out;
        }
        a.kind = MemKind::Surface;
        sf->allocs.push_back(a);
    }
    DeviceLock l(m_);
    if (answered()) return out;  // imported by another call meanwhile, or its room taken
    imports_[in.key] = sf;
    sf->importKey = in.key;
    for (size_t i = 0; i < sf->allocs.size(); ++i) sf->memIds.push_back(nextMemId());
    surface_->charge(bytes);
    sf->charged = bytes;
    out.surface = std::move(sf);
    return out;
}

namespace {
// Whether a module's code asks rays: its SPIR-V declares the RayQueryKHR capability (4472). Capabilities are a module's
// first instructions, so this reads a few words.
bool asksRays(const ShaderModule& m) {
    constexpr uint32_t kOpCapability = 17, kRayQueryKHR = 4472;
    for (size_t at = 20; at + 8 <= m.spirv.size(); at += 8) {
        uint32_t w[2];
        std::memcpy(w, m.spirv.data() + at, sizeof w);
        if (w[0] != (2u << 16 | kOpCapability)) return false;
        if (w[1] == kRayQueryKHR) return true;
    }
    return false;
}
// Why an entry has no code for the device, whatever else its module holds (ShaderEntry::metalOnly), or "".
std::string lacksCode(const DeviceFacts& f, const ShaderModule& m, const std::string& entry) {
    const bool lacks = f.backend == Backend::Vulkan && std::any_of(m.entries.begin(), m.entries.end(), [&](const ShaderEntry& e) {
        return e.metalOnly && e.name == entry;
    });
    return lacks ? "module '" + m.id + "' has its entry " + entry + " in Metal's language alone (ShaderEntry::metalOnly)" : "";
}
// A value for a constant that the module lacks, by name, or "": a driver would say nothing of it.
std::string wrongConstants(const ShaderModule& m, const Constants& of) {
    for (const ConstantValue& c : of)
        if (std::ranges::find(m.constants, c.name, &ShaderConstant::name) == m.constants.end())
            return "module '" + m.id + "' has no constant " + c.name;
    for (std::size_t k = 0; k < of.size(); ++k)
        if (std::ranges::find(of.begin(), of.begin() + std::ptrdiff_t(k), of[k].name, &ConstantValue::name) != of.begin() + std::ptrdiff_t(k))
            return "constant " + of[k].name + " of module '" + m.id + "' has two values";
    return {};
}
}  // namespace

// The pointers that a pipeline of these entries is not pushed null, by offset, each once.
static PushPointers pointersOf(const ShaderModule& m, std::initializer_list<std::string_view> entries) {
    PushPointers out;
    for (const std::string_view e : entries)
        if (const PushPointers* some = pushPointersOf(m, e)) out.insert(out.end(), some->begin(), some->end());
    std::ranges::stable_sort(out, {}, &PushPointer::offset);
    const auto same = std::ranges::unique(out, {}, &PushPointer::offset);
    out.erase(same.begin(), same.end());
    return out;
}

std::shared_ptr<Pipeline> DeviceImpl::computePipeline(const ComputePipelineDesc& desc) {
    std::string error;
    std::shared_ptr<Pipeline> p;
    if (!desc.module) {
        error = "compute pipeline '" + desc.label + "': no module";
    } else if (std::string no = lacksCode(facts_, *desc.module, desc.entry); !no.empty()) {
        error = "compute pipeline '" + desc.label + "': " + no;
    } else if (std::string no = wrongConstants(*desc.module, desc.constants); !no.empty()) {
        error = "compute pipeline '" + desc.label + "': " + no;
    } else if (!facts_.rays.enabled && asksRays(*desc.module)) {
        error = "compute pipeline '" + desc.label + "': module '" + desc.module->id + "' asks rays, and " + rayRefusal(facts_);
    } else if (opts_.mutation != Mutation::None && facts_.appleGpu && !desc.module->mutationSafe) {
        // The hang rule, kept by the device: under a mutation on an Apple GPU, a module without the mark is refused.
        error = "compute pipeline '" + desc.label + "': module '" + desc.module->id +
                "' is not mutation-safe, and this device runs a mutation on an Apple GPU";
    } else {
        parkAt(ParkPoint::PipelineCreate);  // testing: a creation held in the driver
        p = backend_->computePipeline(desc, error);
    }
    if (!p && !desc.ahead) raise(layerIncident(LayerRule::Pipeline, error));
    else if (p) detail::setPush(*p, pushBytesOf(*desc.module, desc.entry), pointersOf(*desc.module, {desc.entry}));
    return p;
}

std::shared_ptr<Pipeline> DeviceImpl::renderPipeline(const RenderPipelineDesc& desc) {
    std::string error;
    std::shared_ptr<Pipeline> p;
    if (!desc.module) {
        error = "render pipeline '" + desc.label + "': no module";
    } else if (std::string no = lacksCode(facts_, *desc.module, desc.vertex) + lacksCode(facts_, *desc.module, desc.fragment); !no.empty()) {
        error = "render pipeline '" + desc.label + "': " + no;
    } else if (std::string no = wrongConstants(*desc.module, desc.constants); !no.empty()) {
        error = "render pipeline '" + desc.label + "': " + no;
    } else if (!facts_.rays.enabled && asksRays(*desc.module)) {
        error = "render pipeline '" + desc.label + "': module '" + desc.module->id + "' asks rays, and " + rayRefusal(facts_);
    } else if (opts_.mutation != Mutation::None && facts_.appleGpu && !desc.module->mutationSafe) {
        error = "render pipeline '" + desc.label + "': module '" + desc.module->id +
                "' is not mutation-safe, and this device runs a mutation on an Apple GPU";
    } else if (const uint32_t v = pushBytesOf(*desc.module, desc.vertex),
               f = desc.fragment.empty() ? 0 : pushBytesOf(*desc.module, desc.fragment);
               v != kPushBytesUnknown && f != kPushBytesUnknown && v && f && v != f) {
        // A draw pushes one block: two stages that read blocks of different sizes cannot both be given theirs.
        error = "render pipeline '" + desc.label + "': its vertex entry " + desc.vertex + " reads a pushed block of " +
                std::to_string(v) + " bytes and its fragment entry " + desc.fragment + " one of " + std::to_string(f) +
                "; a draw pushes one block";
    } else {
        parkAt(ParkPoint::PipelineCreate);  // testing: a creation held in the driver
        p = backend_->renderPipeline(desc, error);
        if (p)
            detail::setPush(*p, v == kPushBytesUnknown || f == kPushBytesUnknown ? kPushBytesUnknown : std::max(v, f),
                            pointersOf(*desc.module, {desc.vertex, desc.fragment}));
    }
    if (!p) raise(layerIncident(LayerRule::Pipeline, error));
    return p;
}

std::shared_ptr<Pipeline> DeviceImpl::tilePipeline(const TilePipelineDesc& desc) {
    std::string error;
    std::shared_ptr<Pipeline> p;
    if (!desc.module) {
        error = "tile pipeline '" + desc.label + "': no module";
    } else if (std::string no = wrongConstants(*desc.module, desc.constants); !no.empty()) {
        error = "tile pipeline '" + desc.label + "': " + no;
    } else if (!facts_.tile.pixelBytes16x16) {
        error = "tile pipeline '" + desc.label + "': the device has no tile kernels (DeviceFacts::tile)";
    } else if (opts_.mutation != Mutation::None && facts_.appleGpu && !desc.module->mutationSafe) {
        error = "tile pipeline '" + desc.label + "': module '" + desc.module->id +
                "' is not mutation-safe, and this device runs a mutation on an Apple GPU";
    } else if (desc.colors.empty() || !desc.samples) {
        error = "tile pipeline '" + desc.label + "': it names no colour attachment, or no samples";
    } else {
        parkAt(ParkPoint::PipelineCreate);  // testing: a creation held in the driver
        p = backend_->tilePipeline(desc, error);
    }
    if (!p) raise(layerIncident(LayerRule::Pipeline, error));
    else {
        detail::setPush(*p, pushBytesOf(*desc.module, desc.entry), pointersOf(*desc.module, {desc.entry}));
        detail::setTileShape(*p, desc.colors, desc.samples);
    }
    return p;
}

StructureSizes DeviceImpl::structureSizes(const StructureDesc& d) const {
    StructureSizes z;
    const RayFacts& rays = facts_.rays;
    std::string& why = z.refusal;
    why = rayRefusal(facts_);
    if (!why.empty()) return z;
    if (d.top) {
        if (!d.triangles.empty()) why = "a top-level structure has instances and no triangles";
        else if (d.refit || d.compact) why = "only a bottom-level structure is refitted or compacted";
        else if (d.instances > rays.maxInstances)
            why = std::to_string(d.instances) + " instances, more than the device's " + std::to_string(rays.maxInstances);
    } else {
        uint64_t n = 0;
        if (d.instances) why = "a bottom-level structure has triangles and no instances";
        else if (d.triangles.empty()) why = "a bottom-level structure has at least one set of triangles";
        else if (d.triangles.size() > rays.maxGeometries)
            why = std::to_string(d.triangles.size()) + " sets of triangles, more than the device's " +
                  std::to_string(rays.maxGeometries);
        for (const TriangleDesc& t : d.triangles) {
            n += t.triangles;
            if (!why.empty()) continue;
            if (!t.vertices || !t.triangles) why = "a set of no triangles, or of no vertices";
            else if (t.stride < 12 || t.stride % 4) why = "a stride of " + std::to_string(t.stride) + ": at least 12, a multiple of 4";
            else if (!t.indexed && uint64_t(t.triangles) * 3 > t.vertices) why = "fewer vertices than its triangles have, and no indices";
            else if (t.transformed && !rays.setTransforms)
                why = "a set of triangles with a transform of its own, which this device does not take (RayFacts::setTransforms)";
        }
        if (why.empty() && n > rays.maxTriangles)
            why = std::to_string(n) + " triangles, more than the device's " + std::to_string(rays.maxTriangles);
    }
    if (!why.empty()) return z;
    z = backend_->structureSizes(d);
    // So that structures placed one after another each start where one may.
    if (z.refusal.empty()) z.structure = (z.structure + rays.structureAlign - 1) / rays.structureAlign * rays.structureAlign;
    return z;
}

std::span<std::byte> DeviceImpl::slotBytes(Recording& rec, uint32_t slot) {
    DeviceLock l(m_);
    auto& r = static_cast<RecordingImpl&>(rec);
    if (slot >= r.slots.size() || !r.slots[slot].cpu) return {};
    const SlotDecl& sd = r.graph->slots[slot];
    const SlotBind& sb = r.slots[slot];
    uint64_t bytes = sd.kind != SlotKind::Texture ? sd.bytes : textureBytes(sd.texture);
    if (sb.surface) bytes = sb.surface->allocs[sb.plane].bytes;
    return {sb.cpu, bytes};
}

void DeviceImpl::backendFinished(Serial serial, std::span<const Incident> errs, uint64_t gpuStartNs,
                                 uint64_t gpuEndNs, uint64_t hostEndNs) {
    RoleScope role_(Role::Delivering);
    DeliveryDepth depth_;  // from here: the lock's release below may call back (noteReleases), before pump
    {
        DeviceLock l(m_);
        noteReleases();  // what the backend released as this submission ended (Metal: its parked removals)
        auto it = subs_.find(serial);
        if (it == subs_.end() || it->second->finished) return;
        it->second->finished = true;  // not yet settled: nothing is settled before its end
        it->second->gpuStartNs = gpuStartNs, it->second->gpuEndNs = gpuEndNs;
        it->second->finishedAtNs = nowNs();
        it->second->endedAtNs = hostEndNs;
        if (!errs.empty()) it->second->failed = true;
        for (const Incident& e : errs) countAgainst(*it->second, e);  // each its own incident (gpu.h, Incident)
    }
    parkAt(ParkPoint::Finished);  // testing: another deliverer may take this delivery in the gap
    pump();
}

void DeviceImpl::countUnscoped(Incident e) {
    // With nothing in scope: every outstanding submission of work, one incident naming them all, and the next one if
    // none is (pendingNext).
    e.scope = IncidentScope::Unscoped;
    e.recording = 0;
    e.serials.clear();
    for (auto& [serial, s] : subs_)
        if (!s->rec->mark && !s->settled) e.serials.push_back(serial);
    e.pendingNext = e.serials.empty();
    const uint64_t id = countIncident(std::move(e));
    const Incident& held = incidents_[(id - 1) % kIncidentRecord];
    for (Serial serial : held.serials) subs_[serial]->incidents.push_back(id);
    if (held.pendingNext) pendingNext_.push_back(id);
}

void DeviceImpl::raise(Incident e) {
    // Recording's fourth entry to the device's lock (the threading model): an error's path, taken with no recording leaf
    // held. The submitters' lock may be held: a backend's submit raises under it.
    assert(recordingLeavesHeld() == 0 && "an error was raised under a recording's pin or bump lock");
    DeviceLock l(m_);
    if (tlSubmitting) {  // inside the backend's submission of it, on this thread
        auto it = subs_.find(tlSubmitting);
        if (it != subs_.end() && !it->second->settled) {
            countAgainst(*it->second, std::move(e));
            return;
        }
        // Delivered already (its completion came before the backend returned): counted as one with nothing in scope.
    }
    if (tlRecording) {
        auto it = live_.find(tlRecording);
        if (auto r = it == live_.end() ? nullptr : it->second.lock()) {
            r->countIncident(std::move(e));
            return;
        }
    }
    countUnscoped(std::move(e));
}

void DeviceImpl::raiseUnscoped(Incident e) {
    DeviceLock l(m_);
    countUnscoped(std::move(e));
}

IncidentRead DeviceImpl::errors(uint64_t sinceId) const {
    DeviceLock l(m_);
    IncidentRead out;
    out.count = errors_.load(std::memory_order_relaxed);
    out.firstHeld = out.count >= kIncidentRecord ? out.count - kIncidentRecord + 1 : 1;
    if (sinceId >= out.count) return out;  // nothing after the cursor, and nothing lost (sinceId + 1 may wrap)
    const uint64_t from = std::max(sinceId + 1, out.firstHeld);
    out.lost = out.firstHeld > sinceId + 1 ? out.firstHeld - (sinceId + 1) : 0;
    for (uint64_t id = from; id <= out.count; ++id) out.incidents.push_back(incidents_[(id - 1) % kIncidentRecord]);
    return out;
}

}  // namespace

namespace {
thread_local bool tlHazardProof = false;  // inside runHazardProof's open, on this thread only
}

std::string mutationRefusal(const DeviceOptions& options) {
    if (options.mutation == Mutation::None) return {};
    if (tlHazardProof && options.mutation == Mutation::InList) return {};
    const char* v = std::getenv("PALLADION_GPU_MUTATIONS");
    if (v && std::string(v) == "1") return {};
    return std::string("a device with the mutation '") + mutationName(options.mutation) +
           "' is made only under PALLADION_GPU_MUTATIONS=1 (the battery's script)";
}

std::unique_ptr<Device> makeDevice(std::unique_ptr<BackendImpl> backend, const DeviceOptions& options, std::string* error,
                                   std::optional<DeviceClass> forced) {
    if (std::string why = mutationRefusal(options); !why.empty()) {
        if (error) *error = why;
        return nullptr;
    }
    DeviceFacts facts = backend->facts();
    if (options.guard && !backend->guards()) {
        if (error) *error = "DeviceOptions::guard: '" + facts.adapter + "' reports no access past the end of a kernel's memory";
        return nullptr;
    }
    if (const uint64_t b = facts.limits.textureBorder; b && (!std::has_single_bit(b) || b < (uint64_t(64) << 10))) {
        if (error) *error = "DeviceOptions::textureBorder: " + std::to_string(b) + " is no power of two of at least 64 KiB";
        return nullptr;
    }
    const std::optional<DeviceClass> c = forced ? forced : classOf(facts);
    if (!c) {
        if (error) *error = "the device meets no class (" + facts.fingerprint() + ")";
        return nullptr;
    }
    return std::make_unique<DeviceImpl>(std::move(backend), options, std::move(facts), *c);
}

Refusal neverRefusal() { return TA::never(); }
ExportedPlane exportPlane(Surface& surface, size_t plane) {
    // A surface's planes and memory are fixed from its make to its destruction, so they are read without the lock, and
    // the driver's call is made with none held.
    auto& sf = static_cast<SurfaceImpl&>(surface);
    ExportedPlane out;
    if (plane < sf.allocs.size() && sf.planes_[plane].kind == SlotKind::Bytes)
        out = sf.dev_->backend_->exportMemory(sf.allocs[plane]);
    if (out.fd < 0) out.what = "surface '" + sf.label_ + "' plane " + std::to_string(plane) + ": no memory was exported";
    return out;
}
Core& coreOf(Device& d) { return static_cast<DeviceImpl&>(d); }
BackendImpl& backendOf(Device& d) { return *static_cast<DeviceImpl&>(d).backend_; }
Serial freeAsReclaimed(Device& d, Allocation& a) {
    DeviceImpl::Retired r;
    r.alloc = a;
    const DeviceImpl::Retired left = static_cast<DeviceImpl&>(d).freeNow({r}).front();
    a = left.alloc;
    return left.after;
}
size_t trackedByteWrites(Recording& r) {
    auto& ri = static_cast<RecordingImpl&>(r);
    TimedLock<LeafMutex> l(ri.bumpM_);
    size_t n = 0;
    for (const auto& [slot, w] : ri.byteWrites) n += w.size();
    return n;
}

namespace {
thread_local std::string tlRefusal;  // noteRefusal's, until the core takes it
thread_local bool tlRefusalMemory = false;
}  // namespace

void noteRefusal(std::string why, bool memory) {
    tlRefusal = std::move(why);
    tlRefusalMemory = memory;
}

std::string takeRefusal(bool* memory) {
    if (memory) *memory = tlRefusalMemory;
    tlRefusalMemory = false;
    return std::exchange(tlRefusal, {});
}

uint64_t budgetUnderruns(Device& d) {
    auto& di = static_cast<DeviceImpl&>(d);
    DeviceLock l(di.m_);
    return di.budgetUnderruns_;
}

PoolView poolView(Device& d, Budget& b) {
    auto& di = static_cast<DeviceImpl&>(d);
    DeviceLock l(di.m_);
    BudgetImpl* root = static_cast<BudgetImpl*>(&b)->root();
    const FramePool& p = root->pool;
    PoolView v;
    v.limit = root->limit(), v.held = p.held;
    p.idle.forEach([&](const FramePool::Chunk& c) { v.idle.push_back({c.alloc.kind, c.alloc.bytes, c.alloc.id}); });
    for (const FramePool::Chunk& c : p.claimed) v.claimed.push_back({c.alloc.kind, c.alloc.bytes, c.alloc.id});
    for (const auto& r : di.retired_)
        if (r.pool == root) v.retiringChunks.push_back({r.alloc.kind, r.alloc.bytes, r.alloc.id});
    v.retiring = p.retiring;  // every started free of the root's, until it completes
    v.growing = p.growing;
    return v;
}

uint64_t roomMarks(Device& d, Budget& b) {
    auto& di = static_cast<DeviceImpl&>(d);
    DeviceLock l(di.m_);
    return static_cast<BudgetImpl*>(&b)->marksLocked();
}

PressureView pressureView(Device& d) {
    auto& di = static_cast<DeviceImpl&>(d);
    DeviceLock l(di.m_);
    const needplan::Pressure& p = di.pressureState_;
    return {p.gated, needplan::gateAvailable(p), di.nothingBack(0, nullptr), p.cohort, p.returnGen};
}

uint64_t waitingFrames(Device& d) {
    auto& di = static_cast<DeviceImpl&>(d);
    DeviceLock l(di.m_);
    return di.book_.count();
}

FrameWaitView frameWaitView(Frame& f) {
    auto& fi = static_cast<FrameImpl&>(f);
    DeviceLock l(fi.dev_->m_);
    FrameWaitView v;
    const DeviceImpl::StallFact s = fi.dev_->stallFact(fi);
    v.waiting = s.waits, v.told = s.told, v.lineageHeld = s.lineageHeld;
    using K = DeviceImpl::StallFact::Kind;
    if ((s.kind == K::Placement || s.kind == K::Deficit) && s.obstacle == needplan::Obstacle::Device) v.cohort = s.cohort;
    return v;
}

RoomTicket rootTicket(Device& d, Budget& b) {
    auto& di = static_cast<DeviceImpl&>(d);
    DeviceLock l(di.m_);
    return di.roomWait(needplan::Obstacle::Budget, static_cast<BudgetImpl*>(&b), 0).ticket();
}

size_t retainedReaders(Frame& f) {
    auto& fi = static_cast<FrameImpl&>(f);
    DeviceLock l(fi.dev_->m_);
    size_t n = 0;
    for (const auto& [key, k] : fi.kept) n += k.readers.size();
    for (const auto& [id, w] : fi.recs_)
        if (auto r = w.lock())
            for (const SlotBind& sb : r->slots) n += sb.carriedReaders.size();
    return n;
}

uint64_t creditsOnThisThread() { return tlCredits; }

HazardRun runHazardProof(const DeviceOptions& options,
                         const std::function<std::unique_ptr<Device>(const DeviceOptions&, std::string*)>& open) {
    HazardRun out;
    DeviceOptions o = options;
    o.mutation = Mutation::InList;
    std::unique_ptr<Device> d;
    {
        struct Permit {
            Permit() { tlHazardProof = true; }
            ~Permit() { tlHazardProof = false; }
        } permit;
        d = open(o, &out.openError);
    }
    if (!d) return out;
    out.opened = true;
    out.backend = d->facts().backend;
    out.validation = d->validationState();
    constexpr uint64_t kBytes = 4096;
    PassGraph g;
    SlotDecl f, rb;
    f.memory = Memory::Scratch, f.bytes = kBytes, f.key = 1;
    rb.memory = Memory::Readback, rb.bytes = kBytes, rb.key = 2;
    g.slots = {f, rb};
    g.uses = {{0, Access::Write, kStageCopy}, {0, Access::Read, kStageCopy}, {1, Access::Write, kStageCopy}};
    PassDecl fill, copy;
    fill.kind = PassKind::Fill, fill.firstUse = 0, fill.useCount = 1;
    copy.kind = PassKind::Copy, copy.firstUse = 1, copy.useCount = 2;
    g.passes = {fill, copy};
    g.lists = {{0, 2}};
    g.segments = {{0, 1}};
    Admission a = d->admit(d->frameBudget(), d->need(g));
    if (!a.frame) {
        out.first = "the proof's frame was not admitted: " + a.what;
    } else {
        auto r = d->record(a.frame, g);
        List* l = r->list(0);
        const bool recorded = l && l->fill(0, 0, kBytes, 1) && l->copy(1, 0, 0, kBytes) && l->end();
        const SegmentRef ref{r, 0};
        const Serial s = recorded ? d->submit({&ref, 1}) : 0;
        if (!s) {
            out.first = "the proof's graph was refused: " + r->refusal();
        } else {
            try {
                d->wait(s);
            } catch (const SubmissionFailed& e) {
                out.first = e.what();
            }
        }
        a.frame->release();
    }
    d->wait(d->mark());
    out.errors = d->errorCount();
    // The first validation message's id, as the incident record carries it (its domain's codeName).
    for (const Incident& e : d->errors(0).incidents)
        if (e.domain == IncidentDomain::Validation) {
            out.firstId = e.codeName;
            break;
        }
    return out;
}

std::string continueRenderPass(Recording& recording, uint32_t list) {
    auto& r = static_cast<RecordingImpl&>(recording);
    DeviceImpl& dev = *r.dev;
    DeviceLock l(dev.m_);
    const PassGraph& g = *r.graph;
    const auto no = [](const std::string& why) { return "continueRenderPass: " + why; };
    if (!dev.backend_->suspendsRenderPasses()) return no("this device cannot suspend and resume a render pass");
    if (dev.opts_.sync == SyncMode::Oracle)
        return no("the device runs SyncMode::Oracle, which records a dependency before every pass");
    if (dev.opts_.mutation != Mutation::None) return no("the device is mutated");
    if (r.state_.load(std::memory_order_seq_cst) != RecordingState::Recording) return no("the recording is not recording");
    if (list == 0 || list >= g.lists.size()) return no("list " + std::to_string(list) + " has no list before it");
    for (const auto& li : r.lists_)
        if (li && (li->next || li->ended)) return no("a list of the recording has opened a pass");
    if (r.derived->segmentOfList[list - 1] != r.derived->segmentOfList[list])
        return no("lists " + std::to_string(list - 1) + " and " + std::to_string(list) + " are in different segments");
    const ListDecl &a = g.lists[list - 1], &b = g.lists[list];
    const uint32_t last = a.firstPass + a.passCount - 1, first = b.firstPass;
    if (g.passes[last].kind != PassKind::Render || g.passes[first].kind != PassKind::Render)
        return no("pass " + r.passName(last) + " or pass " + r.passName(first) + " is not a Render pass");
    constexpr uint32_t kTargets = kStageColorTarget | kStageDepthTarget;
    const auto targets = [&](uint32_t p) {
        std::vector<std::pair<uint32_t, uint32_t>> t;
        const PassDecl& pd = g.passes[p];
        for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i)
            if (g.uses[i].stages & kTargets) t.push_back({g.uses[i].slot, g.uses[i].stages & kTargets});
        std::sort(t.begin(), t.end());
        return t;
    };
    if (targets(last) != targets(first))
        return no("passes " + r.passName(last) + " and " + r.passName(first) + " draw into different targets");
    // Metal: a command buffer starts no suspending pass after a resuming one, so a list that resumes and suspends is
    // the one pass.
    if (r.resumesAt(list - 1) && a.passCount > 1)
        return no("list " + std::to_string(list - 1) + " would resume and suspend in different passes");
    if (r.resumesAt(list + 1) && b.passCount > 1)
        return no("list " + std::to_string(list) + " would resume and suspend in different passes");
    if (r.resumes.empty()) r.resumes.assign(g.lists.size(), 0);
    r.resumes[list] = 1;
    return {};
}

void dispatchInNativePass(PassEncoder& e, Pipeline& p, const void* push, uint32_t pushBytes, uint32_t groups) {
    auto& pi = static_cast<PassImpl&>(e);
    if (pi.open && pi.list->nat && groups) pi.list->nat->dispatch(p, push, pushBytes, groups, 1, 1);
}

void setFailedGenerationEmpty(Device& d, bool on) {
    auto& di = static_cast<DeviceImpl&>(d);
    DeviceLock l(di.m_);
    di.failedGenerationEmpty_ = on;
}

void waiveIndirectHangRule(Device& d) {
    auto& di = static_cast<DeviceImpl&>(d);
    if (!di.backend_->runsNoKernel()) {
        std::fprintf(stderr, "palladion gpu: detail::waiveIndirectHangRule on a device that runs kernels: the hang rule "
                             "is waived only on a trace device\n");
        std::abort();
    }
    di.indirectHangRuleWaived_ = true;
}

bool deviceLockHeld(Device& d) {
    auto& di = static_cast<DeviceImpl&>(d);
    bool free = false;
    std::thread([&] { free = di.m_.tryLockElsewhere(); }).join();
    return !free;
}

void setPush(Pipeline& p, uint32_t bytes, PushPointers pointers) {
    p.pushBytes_ = bytes;
    p.pushPointers_ = std::move(pointers);
}
void setTileShape(Pipeline& p, std::vector<Format> colors, uint32_t samples) { p.tile_ = {std::move(colors), samples}; }

}  // namespace palladion::gpu::detail

#if PALLADION_GPU_PIPELINE_GUARD
namespace palladion::gpu {
// The pipeline guard (gpu.h, Pipeline): destroyed with a use outstanding, a pipeline ends the process by name, before a
// driver could run a list that names it. The registry's entry goes either way.
Pipeline::~Pipeline() {
    uint64_t count = 0;
    std::string label;
    {
        std::lock_guard<std::mutex> l(detail::guardM());
        if (auto it = detail::pipelineRegistry().find(this); it != detail::pipelineRegistry().end()) {
            count = it->second.count, label = std::move(it->second.label);
            detail::pipelineRegistry().erase(it);
        }
    }
    if (count)
        detail::stallAbort("[gpu] pipeline '%s' destroyed with %llu list(s) that used it outstanding: a recording that "
                           "used it is not done, or one of its lists is still being recorded (gpu.h, Pipeline): "
                           "aborting\n",
                           label.c_str(), (unsigned long long)count);
}
}  // namespace palladion::gpu
#endif
