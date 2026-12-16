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

#include <algorithm>
#include <cassert>
#include <atomic>
#include <cstdio>
#include <exception>
#include <cstdlib>
#include <cstring>
#include <array>
#include <map>
#include <set>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <thread>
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
    std::atomic<uint64_t> recordLockWaits{0}, recordLockWaitNs{0}, submitLockWaits{0}, submitLockWaitNs{0};
    std::atomic<uint64_t> lockHoldMaxNs{0};
    std::atomic<bool> timeHolds{false};  // the instrumented arm: the device's lock's holds are timed
};
InstrumentCounters inst;
thread_local bool tlInRecord = false;  // inside Device::record: its lock waits are counted apart from Recording's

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
    o.recordLockWaits = inst.recordLockWaits, o.recordLockWaitNs = inst.recordLockWaitNs;
    o.submitLockWaits = inst.submitLockWaits, o.submitLockWaitNs = inst.submitLockWaitNs;
    o.lockHoldMaxNs = inst.lockHoldMaxNs, o.holdsTimed = inst.timeHolds.load();
    return o;
}

void timeLockHolds(bool on) { inst.timeHolds.store(on, std::memory_order_relaxed); }

void resetInstruments() {
    for (auto* a : {&inst.submits, &inst.submitNs, &inst.submitMaxNs, &inst.backendSubmitNs, &inst.delivered,
                    &inst.finishToDeliveryNs, &inst.finishToDeliveryMaxNs, &inst.delayedBehindEarlier,
                    &inst.heldBehindEarlierNs, &inst.heldBehindEarlierMaxNs, &inst.hooks,
                    &inst.hookNs, &inst.hookMaxNs, &inst.admissions, &inst.admissionsWaited, &inst.walkVisits, &inst.endedOnHost, &inst.recordLockWaits,
                    &inst.recordLockWaitNs, &inst.submitLockWaits, &inst.submitLockWaitNs, &inst.lockHoldMaxNs})
        a->store(0);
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
    }
    return "unknown";
}

namespace needplan {
uint64_t total(const Demand& d) {
    uint64_t t = d.room;
    for (uint64_t b : d.parts) t += b;
    return t;
}

std::vector<bool> matches(const Demand& d, const std::vector<Idle>& idle) {
    std::vector<bool> m(idle.size(), false);
    for (size_t k = 0; k < 4; ++k) {
        if (!d.parts[k]) continue;
        long best = -1;
        for (size_t i = 0; i < idle.size(); ++i)
            if (size_t(idle[i].kind) == k && idle[i].bytes == d.parts[k] && (best < 0 || idle[i].age > idle[size_t(best)].age))
                best = long(i);
        if (best >= 0) m[size_t(best)] = true;
    }
    return m;
}

uint64_t missing(const Demand& d, const std::vector<Idle>& idle) {
    uint64_t t = total(d);
    const std::vector<bool> m = matches(d, idle);
    for (size_t i = 0; i < idle.size(); ++i)
        if (m[i]) t -= idle[i].bytes;
    return t;
}

bool eligible(const Demand& d, uint64_t H, uint64_t I, uint64_t L) {
    const uint64_t base = H > I ? H - I : 0;
    return d.credit && base + total(d) <= L;
}

bool fits(const Demand& d, const std::vector<Idle>& idle, uint64_t H, uint64_t L) { return H + missing(d, idle) <= L; }

long victim(size_t d, const std::vector<Demand>& needs, const std::vector<Idle>& idle) {
    const std::vector<bool> own = matches(needs[d], idle);
    long best = -1;
    int bestClass = 2;
    for (size_t i = 0; i < idle.size(); ++i) {
        if (own[i]) continue;
        bool others = false;  // a shape another open need asks for
        for (size_t j = 0; j < needs.size() && !others; ++j)
            if (j != d && size_t(idle[i].kind) < 4 && needs[j].parts[size_t(idle[i].kind)] == idle[i].bytes) others = true;
        const int c = others ? 1 : 0;
        if (best < 0 || c < bestClass || (c == bestClass && idle[i].age < idle[size_t(best)].age))
            best = long(i), bestClass = c;
    }
    return best;
}

Inputs inputs(uint64_t held, uint64_t retiring, uint64_t limit, const std::vector<PoolChunk>& chunks,
              const std::vector<NeedState>& needs) {
    Inputs in;
    in.H = held - std::min(held, retiring), in.L = limit;
    for (size_t i = 0; i < chunks.size(); ++i) {
        const PoolChunk& c = chunks[i];
        if (c.claimed) continue;  // a call out takes it for its retry: not idle until the call returns
        in.idle.push_back({c.kind, c.bytes, c.age});
        in.at.push_back(i);
        in.I += c.bytes;
    }
    for (const NeedState& n : needs) {
        Demand d;
        d.room = n.room;
        for (size_t k = 0; k < 4; ++k) d.parts[k] = n.parts[k];
        d.credit = n.credit;
        d.drives = n.armed || n.always || n.sleeping;
        in.needs.push_back(d);
    }
    return in;
}

Plan plan(const Inputs& in) {
    const std::vector<Demand>& needs = in.needs;
    Plan out;
    out.fit.assign(needs.size(), false);
    std::vector<size_t> at(in.idle.size());  // the live chunks' indices into `idle`
    for (size_t i = 0; i < in.idle.size(); ++i) at[i] = i;
    std::vector<Idle> live = in.idle;
    uint64_t H = in.H, I = in.I;
    const uint64_t L = in.L;
    for (size_t n = 0; n < needs.size(); ++n) {
        while (!fits(needs[n], live, H, L) && needs[n].drives && eligible(needs[n], H, I, L)) {
            const long v = victim(n, needs, live);
            if (v < 0) break;  // not reached while eligible: its matches alone would fit it
            const uint64_t b = live[size_t(v)].bytes;
            out.victims.push_back(at[size_t(v)]);
            live.erase(live.begin() + v), at.erase(at.begin() + v);
            H -= std::min(H, b), I -= std::min(I, b);
        }
    }
    // Judged in the final state: a need whose fit a later need's victim made hold is disarmed too.
    for (size_t n = 0; n < needs.size(); ++n) out.fit[n] = fits(needs[n], live, H, L);
    return out;
}
}  // namespace needplan

// A need (gpu.h, "Release", "Needs"): what its owner's refused request states under a budget. The owner holds it (a
// NeedHandle, a refused recording, a frame); the device keeps it weakly, so it is open exactly while its owner holds it.
// Nothing is protected for it: the planner (DeviceImpl::plan) retires idle chunks in its way while it drives. Written
// only under the device's lock.
struct NeedRec {
    const void* budget = nullptr;  // the budget (BudgetImpl) it was refused on: a handle is presented only there
    const void* root = nullptr;    // that budget's root, whose pool keeps it
    uint64_t room = 0;             // a growth's: bytes of room under the bound, of any kind
    uint64_t parts[4] = {};        // chunks by kind (scratch, stream, readback, textures): their size class; 0: none
    uint64_t charge = 0;           // what its budget chain must still credit (an admission's or a growth's; 0: charged)
    bool armed = false;            // a real refusal's batch: it drives until its projected fit first holds
    bool always = false;           // it drives while open (a waiting growth, whose callback sleeps while it waits)
};
struct NeedAccess {
    static std::shared_ptr<NeedRec>& rec(NeedHandle& h) { return h.rec_; }
    static const std::shared_ptr<NeedRec>& rec(const NeedHandle& h) { return h.rec_; }
};

namespace {


class DeviceImpl;
class RecordingImpl;
class FrameImpl;
class ProductImpl;
class SurfaceImpl;
class RangeImpl;
class BudgetImpl;

// A chunk the frame pool has to make before a call can go on: made outside the device's lock (NX3), then the call is
// retried and takes it.
struct Growth {
    BudgetImpl* root = nullptr;
    MemKind kind = MemKind::Scratch;
    uint64_t size = 0;
    uint64_t credits = 0;   // its root's credits when the admission that needs it sampled them
    uint64_t live = 0;  // the device's live bytes around the attempt (DeviceImpl::Sample), its own chunk not yet made
    explicit operator bool() const { return size != 0; }
};

using Deferred = std::vector<std::function<void()>>;

// A call's own callbacks, made under the lock and run by the call after unlocking. A callback does not throw (gpu.h):
// a throw terminates here, at the throw.
void runAll(Deferred& d) noexcept {
    // The threading model's own check, on in every build with assertions (the sanitize presets): a callback, and the
    // destruction of what it captured, run with no lock of the layer's held on this thread.
    assert((d.empty() || layerLocksHeld() == 0) && "a callback ran under a lock of the layer's");
    for (auto& f : d) f();
    d.clear();
}
// A hook or waiter called directly, under the same rule.
template <class F, class... A>
void callOut(F& f, A&... a) noexcept {
    assert(layerLocksHeld() == 0 && "a callback ran under a lock of the layer's");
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
    // The two waits the threading model allows on the device's lock (wait(serial) and the reclaim thread's) go through
    // here: a hold that waits has nothing deferred, run already or never made (asserted in builds with assertions).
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

// The frame pool of a root budget (core.h, framepool): the chunks frames under it took, lent or idle. `held` is never
// more than the root's limit: a frame's chunks are never more than its reservation, which the budget charged, and idle
// chunks are freed before a new chunk would pass the limit.
struct FramePool {
    struct Chunk {
        Allocation alloc;
        bool fresh = false;  // made for a call's retry (makeChunk), which takes it: no reuse
        uint64_t age = 0;    // when it went idle (the pool's count): the reclaim step keeps the most recent
    };
    // The idle chunks, by kind and size, each shape's oldest first: an admission's lookup is a search of the shapes,
    // never a walk of every idle chunk (a burst's chunks stay idle until the reclaim step frees them).
    class Idle {
    public:
        void push(const Allocation& a, bool fresh) {
            shapes_[{int(a.kind), a.bytes}].push_back({a, fresh, ++age_});
            ++count_, bytes_ += a.bytes;
        }
        // The most recent idle chunk of exactly this kind and size.
        bool takeExact(MemKind kind, uint64_t size, Chunk& out) { return take(shapes_.find({int(kind), size}), out); }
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
        // Whether takeExact and takeAtLeast would find one (decide()'s dry run).
        bool hasExact(MemKind kind, uint64_t size) const {
            auto it = shapes_.find({int(kind), size});
            return it != shapes_.end() && !it->second.empty();
        }
        bool hasAtLeast(MemKind kind, uint64_t size) const {
            auto it = shapes_.lower_bound({int(kind), size});
            return it != shapes_.end() && it->first.first == int(kind) && !it->second.empty();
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
    // Chunks counted in `held` while they are made outside the lock (makeChunk): room that can come back (canComeBack),
    // as the grower's frame goes, or at once if the device refuses the chunk (decide() sees `held` fall).
    uint64_t growing = 0;
    uint64_t made = 0, freed = 0, reused = 0;
    uint64_t textureMade = 0, textureFreed = 0;  // of made and freed, the chunks of texture memory
    uint64_t backendHeld = 0;  // its chunks on the retire list that the backend held until a serial (not teardown)
    // The open needs under this root (gpu.h, "Release", "Needs"), kept weakly: one whose owner let it go is gone (and
    // pruned as the list is read). Pressure is no state of its own: DeviceImpl::unserved computes it from these, the
    // idle chunks and the frees started.
    std::vector<std::weak_ptr<NeedRec>> needs;
    // Of `held`, the chunks whose free has started (on the retire list, or taken by a reclaim step): counted as
    // returned room by a need.
    uint64_t retiring = 0;
    // Chunks made outside the lock for a call's retry (makeChunk), counted in `held` and outside the idle set, so that
    // no other call takes them and no reclaim step frees them: the retry takes its own (DeviceImpl::takeChunk), and a
    // call that leaves one unused publishes it idle as it returns (ClaimScope).
    std::vector<Chunk> claimed;
};

class BudgetImpl final : public Budget {
public:
    BudgetImpl(DeviceImpl* d, std::string name, uint64_t limit, BudgetImpl* parent)
        : dev_(d), name_(std::move(name)), limit_(limit), parent_(parent) {}
    const std::string& name() const override { return name_; }
    uint64_t limit() const override;
    void setLimit(uint64_t bytes) override;
    uint64_t used() const override;
    Budget* child(std::string name, uint64_t limit) override;
    uint64_t roomEpoch() const override;
    void whenRoom(uint64_t since, std::function<void()> fn) override;

    // Under the device's lock.
    bool fits(uint64_t bytes) const {
        for (const BudgetImpl* b = this; b; b = b->parent_)
            if (b->used_ + bytes > b->lim()) return false;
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
    }
    // Memory came back (credit): the root's epoch moves (Budget::roomEpoch), and decide() answers the waiters once the
    // hold ends; their calls run on the crediting thread once it releases the lock, before its call returns. A credit
    // past what is charged is a core bug: it aborts a build with assertions, and is counted (budgetUnderruns) and
    // clamped otherwise.
    void credit(uint64_t bytes);
    // A rollback's: what the caller itself had reserved goes back, and no epoch moves (it is no return to anyone who
    // sampled before the reservation; decide() still answers whoever was refused while it held the bytes).
    void creditQuiet(uint64_t bytes);
    // A real return under the root: memory or a surface back to it (`credits` moves too), or device memory the backend
    // released (deviceReleased: the epoch only). The epoch is Budget::roomEpoch.
    void roomCameBack();
    void surfaceFreed();  // a surface back to Free: the epoch moves, the credits (memory back) do not
    void deviceReleased();
    uint64_t creditsLocked() const { return root()->credits_; }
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
    uint64_t epochLocked() const { return root()->epoch_; }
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
    FramePool pool;  // a root's: the memory of the frames admitted under it

private:
    DeviceImpl* dev_;
    std::string name_;
    // Written under the device's lock (setLimit), read by limit() with none: atomic.
    std::atomic<uint64_t> limit_;
    uint64_t lim() const { return limit_.load(std::memory_order_relaxed); }
    BudgetImpl* parent_;
    uint64_t used_ = 0;
    uint64_t holding_ = 0, subtreeHolding_ = 0;
    std::vector<std::unique_ptr<BudgetImpl>> children_;
    uint64_t epoch_ = 0;    // a root's: Budget::roomEpoch (shifted by kTicketBits in what the API returns)
    uint64_t credits_ = 0;  // a root's: the returns of budget memory to it (a device refusal's waiter's; no surface)

};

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

// A frame-local slot as record places it (DeviceImpl::placeOf): its kind, and its bytes and alignment as the backend
// places it (a transient texture on apple_tile takes none).
struct Place {
    MemKind kind = MemKind::Scratch;
    uint64_t bytes = 0, align = kAlign;
};

// Why FrameImpl::allocBlock placed nothing: the frame's reservation, or its budget for the record-time charge, had no
// room (a growth answers it); or the device or the frame pool refused the chunk (physical: no growth answers it).
enum class AllocFail : uint8_t { None, Reservation, Physical, Bound };  // Bound: the frame pool's (a need)

// Placement's one definition, shared by FrameImpl::allocBlock and the dry run of a growth for a graph
// (FrameImpl::placeAt). A block takes the first free range, in a usable arena of its kind, that holds it at an
// offset aligned as the backend places it (what lies before that offset stays free); the range is taken from `arenas`.
bool takeFit(std::vector<Arena>& arenas, MemKind kind, uint64_t size, uint64_t align, int& arena, uint64_t& offset) {
    for (size_t a = 0; a < arenas.size(); ++a) {
        if (arenas[a].alloc.kind != kind || arenas[a].held()) continue;  // a held chunk takes nothing new
        std::map<uint64_t, uint64_t>& free = arenas[a].free;
        for (auto it = free.begin(); it != free.end(); ++it) {
            const uint64_t start = it->first, len = it->second;
            const uint64_t at0 = (start + align - 1) / align * align;
            if (at0 + size > start + len) continue;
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
// Else a new chunk: of the block's size class where the reservation still holds that much beyond the frame's arenas,
// else of the block's size.
uint64_t newChunk(uint64_t size, uint64_t physical, uint64_t reserved) {
    const uint64_t chunk = framepool::chunkSize(size);
    return satAdd(physical, chunk) > reserved ? size : chunk;
}

// A piece of a frame's memory that a slot or a stream region takes. Held by the recordings that bind it and, while it
// is kept or the current region of its key, by the frame; it returns to the frame when no one holds it.
struct Block {
    MemKind kind = MemKind::Scratch;
    int arena = -1;  // -1: no memory (a transient texture on apple_tile, an empty slot)
    uint64_t offset = 0, bytes = 0, charged = 0;
    uint64_t memId = 0;
    uint64_t buffer = 0, address = 0;
    std::byte* cpu = nullptr;
    int holders = 0;
    uint32_t key = 0;     // a stream region's key
    uint64_t texture = 0;  // a texture slot's object (BackendImpl::placeTexture), released with the block
    TextureDesc desc;
};

struct Kept {
    Block* block = nullptr;
    uint64_t bytes = 0;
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

class RangeImpl final : public ResidentRange {
public:
    RangeImpl(DeviceImpl* d, BudgetImpl* b, uint64_t bytes, std::string label, bool texture)
        : dev_(d), budget_(b), bytes_(bytes), label_(std::move(label)), texture_(texture) {}
    ~RangeImpl() override;
    RangeState state() const override;
    const std::string& label() const override { return label_; }
    uint64_t bytes() const override { return bytes_; }
    std::string refusal() const override;
    uint64_t roomEpoch() const override { return ticket_.load(std::memory_order_acquire); }
    std::byte* cpu() override { return alloc.cpu; }
    Location location() const override { return {alloc.buffer, 0}; }
    TableIndex index() const override;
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
    // Read without the lock by a recording thread's pin (NX3: recording takes no lock a submit, an admission or a
    // completion holds); written under it.
    std::atomic<RangeState> state_{RangeState::Allocated};
    std::string refusal_;
    std::atomic<uint64_t> ticket_{0};  // its refusal's (Budget::whenRoom)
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

class StagedImpl final : public Staged {
public:
    StagedImpl(DeviceImpl* d, std::shared_ptr<RangeImpl> r) : dev_(d), range_(std::move(r)) {}
    ~StagedImpl() override;
    std::span<std::byte> bytes() override { return alloc.cpu ? std::span<std::byte>{alloc.cpu, range_->bytes_} : std::span<std::byte>{}; }
    bool commit() override;
    uint64_t roomEpoch() const override { return ticket_; }

    DeviceImpl* dev_;
    std::shared_ptr<RangeImpl> range_;
    Allocation alloc;
    uint64_t charged = 0;
    uint64_t ticket_ = 0;  // its refusal's (Budget::whenRoom)
};

// One generation of a product component's memory, which every recording binding it holds as long as it holds the
// product (SlotBind::mem): a resize retires the old generation through those recordings. It stays charged to its budget
// until it goes, freed and credited under the device's lock when the last of them lets it go (RecordingImpl::
// releaseHeld), or at once when none binds it.
struct OwnedAlloc {
    OwnedAlloc(DeviceImpl* d, const Allocation& al) : dev(d), a(al) {}
    ~OwnedAlloc();
    DeviceImpl* dev;
    Allocation a;
    BudgetImpl* budget = nullptr;
    uint64_t charged = 0;
};

class ProductImpl final : public Product {
public:
    ProductImpl(DeviceImpl* d, BudgetImpl* b, std::vector<ComponentDesc> c, std::string label)
        : dev_(d), budget_(b), comps_(std::move(c)), label_(std::move(label)) {}
    ~ProductImpl() override;
    ProductState state() const override;
    uint64_t roomEpoch() const override { return ticket_.load(std::memory_order_acquire); }
    std::atomic<uint64_t> ticket_{0};  // its refusal's (Budget::whenRoom)
    std::string refusal() const override;
    const std::string& label() const override { return label_; }
    size_t components() const override { return comps_.size(); }
    const ComponentDesc& component(size_t i) const override { return comps_[i]; }
    Location location(size_t i) const override;
    bool resize(size_t component, uint64_t bytes) override;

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
    std::span<std::byte> stream(uint32_t key, uint64_t bytes) override;
    Grow grow(uint32_t key, uint64_t bytes, std::function<void(bool, const std::string&)> done) override;
    uint64_t shortfall(const PassGraph& graph) const override;
    Grow grow(const PassGraph& graph, std::function<void(bool, const std::string&)> done) override;
    void release() override;

    std::span<std::byte> streamOnce(uint32_t key, uint64_t bytes, Growth* need);  // takes the lock

    // Under the lock.
    std::vector<std::shared_ptr<RecordingImpl>> liveOfFrame();
    // Every live recording of the frame whose Stream slot of `key` waits for a region is Refused at once.
    void refuseStreams(uint32_t key, const std::string& why, Deferred& d);
    // need: where a new chunk is needed, it is named there instead of made (made outside the lock; the caller retries).
    // fail: why nothing was placed, when it was not (a chunk named in `need` is neither).
    Block* allocBlock(MemKind kind, uint64_t bytes, std::string& why, uint64_t align = kAlign, Growth* need = nullptr,
                      AllocFail* fail = nullptr);
    void hold(Block* b) { ++b->holders; }
    void unhold(Block* b);
    void maybeFinish(Deferred& d);  // released and no recording live: everything returns to the budget
    // Under the lock: its reservation grows (the budget's holding tally counts it from its first byte), and whether a
    // growth waits (the device's list of waiting frames, in admission order).
    void reserve(uint64_t bytes);
    void setWaiting(bool on);
    // Under the lock: a growth of `size`, charged as it is (Frame::grow's rules); `places`, for a growth for a graph,
    // are the slots whose dry run a served wait reruns.
    Grow growLocked(uint32_t key, uint64_t size, std::vector<Place> places,
                    std::function<void(bool, const std::string&)>& done, Deferred& d);
    // Under the lock, changing nothing: allocBlock's placement of `places`, in order, against the frame as it is, at a
    // reservation of `reservedAt`: what its arenas' bytes and its used bytes would then reach (`top`), and the least
    // reservation above `reservedAt` at which a choice of newChunk's would change (`next`; UINT64_MAX: none).
    struct PlaceTrial {
        uint64_t top = 0, next = UINT64_MAX;
    };
    PlaceTrial placeAt(const std::vector<Place>& places, uint64_t reservedAt) const;
    // Under the lock: Frame::shortfall of `places`.
    uint64_t shortfallOf(const std::vector<Place>& places) const;

    DeviceImpl* dev_;
    BudgetImpl* budget_;
    uint64_t seq_;  // admission order: a frame's age
    uint64_t reserved_ = 0, used_ = 0;
    uint64_t physical_ = 0;  // the bytes of its arenas: never more than reserved_ (the pool's bound rests on it)
    std::vector<Arena> arenas;
    std::vector<std::unique_ptr<Block>> blocks;
    std::unordered_map<uint32_t, Block*> streams;  // the current region per key
    std::map<uint32_t, Kept> kept;                 // what the latest recording left kept
    std::vector<std::shared_ptr<SurfaceImpl>> surfaces;
    int liveRecordings = 0;
    // Its recordings not yet done, by id (liveOfFrame walks these, never the device's every live recording).
    std::map<uint64_t, std::weak_ptr<RecordingImpl>> recs_;
    bool released_ = false, finished_ = false;
    bool inFlight = false;  // admitted and not finished (DeviceImpl::framesInFlight_)
    bool waiting = false;  // a growth waits
    // Its needs (gpu.h, "Release", "Needs"): a waiting growth's room past the pool's bound, while it waits; a stream
    // region refused at the bound, until a later region is placed or the frame finishes.
    std::shared_ptr<NeedRec> growNeed_, streamNeed_;
    MemKind boundKind_ = MemKind::Scratch;  // allocBlock's last refusal at the pool's bound: the chunk it asked for
    uint64_t boundBytes_ = 0;
    uint64_t waitBytes = 0;
    uint32_t waitKey = 0;
    bool waitForGraph = false;      // the waiting growth is for a graph: served at its dry run's figure then
    std::vector<Place> waitPlaces;  // that graph's slots
    std::function<void(bool, const std::string&)> waitDone;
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
    std::byte* cpu = nullptr;
    uint64_t texture = 0;  // a texture slot's object
    SegRef carriedFrom;  // a carried slot: its last writer when it was bound
    std::vector<SegRef> carriedReaders;  // a carried slot this graph writes: the pending readers it waits for
    SegRef producedBy;   // a product read here: its producer when bound (empty: Complete then)
    uint64_t productGeneration = 0;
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
    void dispatch(Pipeline*, const void*, uint32_t pushBytes, uint32_t, uint32_t, uint32_t) override;
    void dispatchIndirect(Pipeline*, const void*, uint32_t pushBytes, uint32_t use, uint64_t) override;
    void draw(Pipeline*, const void*, uint32_t pushBytes, uint32_t, uint32_t) override;
    void drawIndirect(Pipeline*, const void*, uint32_t pushBytes, uint32_t use, uint64_t) override;
    void bump(const BumpPool&) override;
    void* native() override;
    void end() override;

    bool check(Pipeline*, uint32_t pushBytes, int indirectUse, const char* call, const uint32_t* groups = nullptr);
    // The bump helper's check at a dispatch; `groups` null for an indirect one.
    bool bumpLoad(Pipeline&, const uint32_t* groups, const char* call);
    SlotView view(uint32_t use) const;

    ListImpl* list = nullptr;
    uint32_t pass = 0;
    bool open = false;
    std::vector<BumpPool> pools;  // declared by bump() since the pass opened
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
    bool end() override;

    // Opens `pass` if it is the list's next and of `kind` and `check` passes; else refuses (a counted error, the
    // recording Refused). Then the backend records it: `fill` completes what it is given. No lock (NX3).
    bool open(uint32_t pass, PassKind kind, const char* call, const std::function<std::string()>& check = {},
              const std::function<void(PassOpen&)>& fill = {});

    RecordingImpl* rec = nullptr;
    uint32_t index = 0;
    uint32_t next = 0;  // the next pass to open, relative to the list's first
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
    std::shared_ptr<NeedRec> need_;  // refused at the frame pool's bound: its need, open while the recording is held
    ~RecordingImpl() override;
    RecordingState state() const override;
    uint64_t id() const override { return id_; }
    bool settled(uint32_t segment) const override;
    std::string refusal() const override;
    RefusalKind refusalKind() const override;
    uint64_t refusalShortfall() const override;
    uint32_t lists() const override { return uint32_t(lists_.size()); }
    uint32_t segments() const override { return uint32_t(segs.size()); }
    List* list(uint32_t i) override { return i < lists_.size() ? lists_[i].get() : nullptr; }
    Pin pin(const std::shared_ptr<ResidentRange>&) override;
    void onSegment(std::function<void(SegmentEvent&)> fn) override;
    void onDone(std::function<void(const Completion&)> fn) override;
    std::span<const std::byte> readback(uint32_t slot) const override;
    std::span<const std::byte> readbackLocked(uint32_t slot) const;  // under the device's lock
    std::unique_ptr<ReadbackHold> holdReadback(uint32_t slot) override;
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
    std::shared_ptr<FrameImpl> frame;
    bool counted = false;  // counted among the frame's live recordings
    std::shared_ptr<const PassGraph> graph;
    GraphLabels labels;
    std::shared_ptr<const Derivation> derived;
    std::atomic<RecordingState> state_{RecordingState::Recording};
    std::string refusal_;
    RefusalKind refusalKind_ = RefusalKind::None;  // set where record refuses for memory: Placement or Physical
    uint64_t refusalShortfall_ = 0;
    std::vector<SlotBind> slots;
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
    Admission admit(Budget&, const Reservation&, NeedHandle need) override;
    uint64_t frameCharge(const Reservation& r) const override {
        uint64_t parts[4];
        return charges::frame(r, parts);
    }
    uint64_t growCharge(uint64_t bytes) const override { return charges::growth(bytes); }
    uint64_t stagingCharge(uint64_t bytes) const override { return charges::staging(bytes); }
    Reservation need(const PassGraph&) override;
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>&, const PassGraph&, const Bindings&,
                                      const GraphLabels&) override;
    Serial submit(std::span<const SegmentRef>) override;
    void onComplete(Serial, std::function<void(const Completion&)> fn) override;
    Serial mark() override;
    Completion wait(Serial) override;
    Serial finished() const override;
    std::shared_ptr<ResidentRange> allocate(Budget&, uint64_t bytes, std::string label) override;
    std::shared_ptr<ResidentRange> allocateTexture(Budget&, const TextureDesc&, std::string label) override;
    std::unique_ptr<Staged> stage(const std::shared_ptr<ResidentRange>&) override;
    Serial flushUploads() override;
    std::shared_ptr<Product> product(Budget&, std::vector<ComponentDesc>, std::string label) override;
    bool reserveProduct(ProductImpl& p, BudgetImpl* b, Budget& budget, uint64_t& total);
    std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&) override;
    std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&) override;
    uint64_t errorCount() const override { return errors_.load(); }
    uint64_t budgetUnderruns_ = 0;  // credits past what a budget had charged (BudgetImpl::credit), under the lock
    size_t recordingsAlive_ = 0;    // recordings made and not yet destroyed (a closing device's check), under the lock
    uint64_t tableAddress() const override { return backend_->tableAddress(); }
    ValidationState validationState() const override { return backend_->validationState(); }

    void backendFinished(Serial, std::span<const Incident> errors, uint64_t gpuStartNs, uint64_t gpuEndNs,
                         uint64_t hostEndNs) override;
    using Core::raise;
    void raise(Incident e) override;
    void raiseUnscoped(Incident e) override;
    IncidentRead errors(uint64_t sinceId) const override;
    std::shared_ptr<Surface> makeSurface(std::vector<PlaneDesc>, std::string label, uint64_t* ticket) override;
    std::span<std::byte> slotBytes(Recording&, uint32_t slot) override;

    // Under the lock.
    SubmissionState& newSubmission(std::shared_ptr<SubmissionRec> rec);
    void serveGrowths(Deferred& d);
    // Whether record places a frame-local slot in new memory of the frame's: not a Stream slot (bound to its stream
    // region) nor a carried one (the frame keeps it).
    static bool placed(const SlotDecl& sd) {
        return sd.own == Ownership::FrameLocal && !(sd.kind == SlotKind::Bytes && sd.memory == Memory::Stream) &&
               !sd.carried;
    }
    // Such a slot as record places it, and a graph's such slots in record's order (Frame::shortfall's dry run).
    Place placeOf(const SlotDecl& sd);
    std::vector<Place> placesOf(const PassGraph& g);
    void checkGrowthCircles(Deferred& d);

    // ---- Waiting (gpu.h, Budget::whenRoom) ----------------------------------------------------------------------
    // One function, decide(), answers every waiter: run under the lock as a hold that changed something a waiter could
    // wait on ends (DeviceMutex::changed), it walks only the registered waiters (and the frames whose growth waits) and
    // answers each grant (its retry gets further now), never (nothing outstanding can change its answer) or stays,
    // calling only those answered grant or never, once each. A waiter is registered with what it waits for: the record
    // its refusal left (a ticket: kRecordTicket and the record's sequence number, which does not wrap), or, for a bare
    // roomEpoch() (the epoch shifted by kTicketBits, kRecordTicket clear), any real return under its root (the epoch
    // moving). No call reaches a waiter by a rollback, an own refusal or another root's change unless its own predicate
    // now holds. A record is not consumed by its registration (two callbacks on one ticket each wait on it); one the
    // ring has since reused, or of another root, is answered "retry now" (called at once): the retry's refusal leaves
    // a fresh ticket. Never silently another wait.
    static constexpr int kTicketBits = 16;
    static constexpr uint64_t kRecordTicket = uint64_t(1) << 63;
    enum class Why : uint8_t { Budget, Bound, Surface, Growth, Device };
    struct Need {
        BudgetImpl* budget = nullptr;  // where it was refused
        Why why = Why::Budget;
        bool admission = false;  // an admission's (its retry can answer never); else a creation's (it cannot)
        uint64_t bytes = 0;      // a creation's, on its budget's chain
        uint64_t parts[4] = {};  // an admission's chunks, by kind (scratch, stream, readback, textures)
        std::vector<std::weak_ptr<SurfaceImpl>> surfaces;
        // Why::Device: the device's live bytes when the device refused (Sample: the larger of what they were before
        // the attempt left the lock and right after the refusing driver call, so a release landing in between is not
        // already counted out), less what the attempt made itself and gives back; and its root's credits, sampled
        // before the attempt left the lock. Answered when the device holds less, or memory came back to the root (a
        // retry may find it idle, or the reclaim step frees it: an owner without a reclaim thread reclaims then). A
        // rollback (made and freed by a refused attempt) leaves the live bytes as they were: it answers no one.
        uint64_t device = 0, credits = 0;
        // An admission's: its owner's need (a registered ticket of it sleeping drives it: DeviceImpl::plan), and
        // whether its retry may be lent a larger idle chunk (Reservation::noLoan clear).
        std::weak_ptr<NeedRec> rec;
        bool loan = true;
    };
    struct Waiter {
        BudgetImpl* root = nullptr;
        uint64_t epoch = 0;
        bool generic = true;
        Need need;
        std::function<void()> fn;
    };
    enum class Answer : uint8_t { Stays, Grant, Never };
    // A refusal's record, and the value its caller passes to whenRoom.
    uint64_t ticket(BudgetImpl* b, Need n);
    void registerWaiter(BudgetImpl* b, uint64_t since, std::function<void()> fn);
    // What dry answers found staying on the device's refusal, for decide() and registerWaiter to press the device with
    // (never a dry answer itself): any such wait, and the roots of admissions among them.
    struct DeviceStays {
        bool any = false;
        std::vector<const BudgetImpl*> roots;
    };
    // Dry: they change nothing. `stop`: an admission's first obstacle in the pool's half when it stays there.
    Answer answer(const Waiter& w, DeviceStays* stays = nullptr, needplan::Obstacle* stop = nullptr);
    Answer admissionAnswer(const Need& n, DeviceStays* stays = nullptr, needplan::Obstacle* stop = nullptr);
    void decide();
    // A registered admission ticket that stays at the pool's bound, called anyway (needplan::callsAtBound).
    bool callsAtBound(const Waiter& w, needplan::Obstacle stop) const;
    static void decideHook(void* d) { static_cast<DeviceImpl*>(d)->decide(); }
    std::vector<Waiter> waiters_;
    static constexpr size_t kNeeds = 1024;  // the latest refusals' records: a ring (an older ticket answers "retry now")
    std::vector<Need> needs_ = std::vector<Need>(kNeeds);
    std::vector<uint64_t> needIds_ = std::vector<uint64_t>(kNeeds, 0);
    uint64_t needSeq_ = 0;
    void settleBad(RecordingImpl& r, uint32_t fromSeg);
    void settleGood(RecordingImpl& r, uint32_t seg);
    void headUploads(SubmissionRec& rec, SubmissionState& s, Serial serial);
    // ---- Memory the device takes and gives back (the plan's NX3 Budget: "A steady frame frees nothing and creates
    // nothing"). Every device allocation is made by the caller (outside the lock where it can wait); a refusal is not
    // retried here: it marks pressure, the reclaim step frees idle memory, and the caller waits for room. Every free goes
    // through `retire`: at once on an owner's thread with no frame in flight (an idle point), else to the retire list,
    // which only the reclaim step frees. Under the lock.
    struct Retired {
        Allocation alloc;                    // its memory (id 0: none)
        uint64_t placed = 0;                 // a placed texture object (a kept image)
        TableIndex entry = kNoTableIndex;    // a resident texture's table entry
        // The backend still held it when last asked (BackendImpl::free): not asked again before this serial is
        // delivered. 0: free it at the next step.
        Serial after = 0;
        BudgetImpl* pool = nullptr;  // a frame pool's chunk: its root, whose pool counts the chunk until it is freed
        bool staging = false;        // an idle staging buffer: counted in stagingHeld_ until it is freed
        bool pressed = false;  // a pool's chunk sent to its free for an unserved need (Reclaimed::pressure)
    };
    // What a Why::Device wait answers from (Need): the device's live bytes and the root's credits, sampled under the
    // lock before an attempt leaves it to make memory, the live bytes raised to what they are right after its driver
    // call (create, makeChunk, stage).
    struct Sample {
        uint64_t live = 0, credits = 0;
    };
    bool allocateNow(MemKind k, SlotKind kind, uint64_t bytes, const TextureDesc& t, Allocation& out) {
        const bool ok = kind == SlotKind::Bytes ? backend_->allocate(k, bytes, out) : backend_->allocateTexture(k, t, out);
        if (!ok) return notePressure(), false;
        out.kind = k;
        made_ += out.bytes;
        return true;
    }
    bool alloc(MemKind k, uint64_t bytes, Allocation& out) { return allocateNow(k, SlotKind::Bytes, bytes, {}, out); }
    // An owner's object's memory, made with no lock of the layer's held (the threading model: a creating driver call
    // is made outside the device's lock): the caller reserved its budget under the lock before, and publishes the
    // result under it after (on a refusal: notePressure, and the reservation credited back).
    // `at`: its live bytes raised to what they are right after the driver call (Sample), made or refused.
    bool create(MemKind k, SlotKind kind, uint64_t bytes, const TextureDesc& t, Allocation& out, Sample& at) {
        assert(layerLocksHeld() == 0 && "a creating driver call under a lock of the layer's");
        parkAt(ParkPoint::Create);  // testing: a reservation held while its memory is made
        const bool ok = kind == SlotKind::Bytes ? backend_->allocate(k, bytes, out) : backend_->allocateTexture(k, t, out);
        parkAt(ParkPoint::Driven);  // testing: made by the driver, not yet counted
        if (ok) out.kind = k, made_ += out.bytes;
        at.live = std::max(at.live, liveNow());
        parkAt(ParkPoint::Made);  // testing: its answer held before the lock is taken again
        return ok;
    }
    // At once (an idle point on an owner's thread), else to the retire list. A resident byte range retired on a frame's
    // path is kept for the next allocation of its size (the steady loop that replaces a range each frame).
    void retire(Retired r);
    void keepHeld(const Retired& r);
    void freeAlloc(const Allocation& a) { retire({a}); }
    bool freesHere() const { return role() == Role::Other && framesInFlight_ == 0; }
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
    // ---- Needs (gpu.h, "Release", "Needs"). Under the lock.
    static constexpr MemKind kPoolKinds[4] = {MemKind::Scratch, MemKind::Stream, MemKind::Readback, MemKind::Textures};
    // The open needs under `root`, in the order they opened; the closed (their owners gone) pruned.
    static std::vector<std::shared_ptr<NeedRec>> openNeeds(BudgetImpl* root) {
        std::vector<std::shared_ptr<NeedRec>> out;
        auto& v = root->pool.needs;
        size_t keep = 0;
        for (size_t i = 0; i < v.size(); ++i)
            if (auto n = v[i].lock()) out.push_back(std::move(n)), v[keep++] = v[i];
        v.resize(keep);
        return out;
    }
    // A pool's chunk to its free (the retire list, which only the reclaim step frees), counted as started.
    // `pressed`: a qualifying free (a driving need's, a lowered limit's): Reclaimed::pressure for the call that asks it
    // first.
    void retirePoolChunk(BudgetImpl* root, const Allocation& a, bool pressed) {
        retireImagesOf(a.id, retired_);
        Retired x{a};
        x.pool = root, x.pressed = pressed;
        retired_.push_back(x);
        root->pool.retiring += a.bytes;
        poolRetired_ = true;
        reclaimCv_.notify_all();
    }
    // A real refusal opens or restates `rec`'s need under `root` and arms its batch; the planner runs as the lock is
    // let go (decide()).
    void openNeed(BudgetImpl* root, const std::shared_ptr<NeedRec>& rec) {
        auto& v = root->pool.needs;
        bool known = false;
        for (const auto& w : v) known |= !w.owner_before(rec) && !rec.owner_before(w);
        if (!known) v.push_back(rec);
        rec->armed = true;
        m_.changed();
    }
    // A need of one chunk (a placement's, a stream region's: charged already), owned by the caller's holder: `rec`
    // restated, or a new one.
    std::shared_ptr<NeedRec> chunkNeed(BudgetImpl* budget, MemKind kind, uint64_t bytes, std::shared_ptr<NeedRec> rec) {
        if (!rec) rec = std::make_shared<NeedRec>();
        *rec = NeedRec{};
        rec->budget = budget, rec->root = budget->root();
        if (size_t(kind) < 4) rec->parts[size_t(kind)] = bytes;
        openNeed(budget->root(), rec);
        return rec;
    }
    // A growth that waits: its frame's need of room (its bytes), driving while it waits. Defined after FrameImpl.
    void growthNeed(FrameImpl& f);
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
            if (p.idle.takeId(a.kind, a.bytes, a.id, c)) retirePoolChunk(root, c.alloc, true);
        }
    }
    // The planner for one root (needplan::plan, gpu.h "Release", "Needs"): its open needs, each driving while its batch
    // is armed, while it is a waiting growth's, or while its owner's registered ticket sleeps (`sleeping`); victims to
    // their free; a need whose projected fit held is disarmed.
    void plan(BudgetImpl* root, const std::vector<const NeedRec*>& sleeping);
    // Every root: its limit's excess, then its plan. Run at the outer lock boundary (decide()), before any callback.
    void planAll();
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
    // Whether takeClaimed would find one, changing nothing.
    bool hasClaimed(const BudgetImpl* root, MemKind kind, uint64_t size, bool atLeast) const {
        if (!tlClaims) return false;
        for (const Claim& c : *tlClaims) {
            if (c.root != root) continue;
            for (const FramePool::Chunk& x : root->pool.claimed)
                if (x.alloc.id == c.id && x.alloc.kind == kind && (atLeast ? x.alloc.bytes >= size : x.alloc.bytes == size))
                    return true;
        }
        return false;
    }
    // A chunk this thread's call took or made, kept for its retry: outside the idle set until the call returns.
    bool claim(BudgetImpl* root, const Allocation& a) {
        if (!tlClaims || !a.id) return false;
        root->pool.claimed.push_back({a, true, 0});
        tlClaims->push_back({root, a.id});
        return true;
    }
    // What a call's claims left unused goes idle as the call returns: room for whoever waits (decide()).
    void unclaim(std::vector<Claim>& mine) {
        DeviceLock l(m_);
        for (const Claim& c : mine) {
            FramePool& p = c.root->pool;
            for (size_t j = 0; j < p.claimed.size(); ++j)
                if (p.claimed[j].alloc.id == c.id) {
                    const Allocation a = p.claimed[j].alloc;
                    p.claimed.erase(p.claimed.begin() + std::ptrdiff_t(j));
                    giveChunk(c.root, a, true);
                    break;
                }
        }
        mine.clear();
        m_.changed();
    }
    // A call that may make chunks for its retries (admit, record, Frame::stream): its claims, published at its end.
    class ClaimScope {
    public:
        explicit ClaimScope(DeviceImpl* d) : d_(d), prev_(tlClaims) { tlClaims = &mine_; }
        ~ClaimScope() {
            tlClaims = prev_;
            if (!mine_.empty()) d_->unclaim(mine_);
        }
        ClaimScope(const ClaimScope&) = delete;
        ClaimScope& operator=(const ClaimScope&) = delete;

    private:
        DeviceImpl* d_;
        std::vector<Claim>* prev_;
        std::vector<Claim> mine_;
    };
    // Pool chunks put on the retire list since the reclaim step last took it: the reclaim thread runs a step for them.
    bool poolRetired_ = false;
    // Staging memory (the staging pool): taken at Device::stage on the caller's thread, returned at the copy's
    // completion; idle staging is no budget's, trimmed by the reclaim step.
    static uint64_t stagingClass(uint64_t bytes);
    bool takeStaging(uint64_t size, Allocation& out);  // from the pool (under the lock)
    // A resident byte range retired on a frame's path, kept for the next range of its size (under the lock).
    bool takeSpare(MemKind k, uint64_t bytes, Allocation& out) {
        auto it = spare_.find({int(k), bytes});
        if (it == spare_.end()) return false;
        out = it->second;
        spare_.erase(it);
        return true;
    }
    void giveStaging(const Allocation& a);
    // Kept images (frame-local textures stay placed): by the chunk they sit in (0: a memoryless one), then by place and
    // description. A kept image is undefined at its next use (BackendImpl::reuseTexture).
    struct KeptImage {
        uint64_t offset = 0;
        TextureDesc desc;
        uint64_t texture = 0;
    };
    static constexpr size_t kKeptPerChunk = 32;  // the oldest beyond it is retired
    uint64_t takeImage(uint64_t chunk, uint64_t offset, const TextureDesc& d);
    void keepImage(uint64_t chunk, uint64_t offset, const TextureDesc& d, uint64_t texture);
    void retireImagesOf(uint64_t chunk, std::vector<Retired>& out);
    // The frame pool (under the lock). takeChunk: an idle chunk of the kind and size; else a new one while the pool's
    // bound allows (named as a Growth, made outside the lock, when the caller can leave it); else, at the bound, an idle
    // chunk of the kind that is larger; else none, pressure marked (the caller waits for room). giveChunk: a finished
    // frame's chunk goes idle. Only the reclaim step frees an idle chunk.
    static constexpr int kGrowthRetries = 8;  // then a call makes its chunk under the lock (another took them each time)
    // `loan` clear: an exact idle chunk or fresh memory only (Reservation::noLoan). The decision is
    // needplan::admission's for the one part; refused, `stop` says what stopped it (the bound, or the device).
    bool takeChunk(BudgetImpl* root, MemKind kind, uint64_t size, Allocation& out, Growth* need = nullptr,
                   bool loan = true, needplan::Obstacle* stop = nullptr);
    // A step needplan::admission decided for one part, taken: its chunk, or a fresh one (named as a Growth when the
    // caller can leave the lock for it). False: a growth to make, or the device refused (pressure is marked).
    bool takeStep(BudgetImpl* root, MemKind kind, uint64_t size, needplan::Step step, Allocation& out, Growth* need);
    // The chunks an admission under `root` may take (needplan::admission's View): this thread's call's own claims, and
    // the idle set.
    struct TakeView {
        const DeviceImpl* d;
        const BudgetImpl* root;
        bool hasExact(MemKind k, uint64_t b) const { return d->hasClaimed(root, k, b, false) || root->pool.idle.hasExact(k, b); }
        bool hasAtLeast(MemKind k, uint64_t b) const { return d->hasClaimed(root, k, b, true) || root->pool.idle.hasAtLeast(k, b); }
    };
    // An admission's need (`rec`, made when null) stated or restated in place: its whole rounded request, its
    // incremental charge, armed by this refusal.
    void stateAdmission(BudgetImpl* b, const Reservation& r, std::shared_ptr<NeedRec>& rec) {
        uint64_t parts[4];
        const uint64_t total = charges::frame(r, parts);
        if (!rec) rec = std::make_shared<NeedRec>();
        *rec = NeedRec{};
        rec->budget = b, rec->root = b->root(), rec->charge = total;
        for (int j = 0; j < 4; ++j) rec->parts[j] = parts[j];
        openNeed(b->root(), rec);
    }
    // `made`: the chunk's allocation id when it is made (an admission's own, OwnChunk).
    // `made`: the chunk's allocation id when it is made (an admission's own, OwnChunk). A refusal raises g.live (Sample).
    bool makeChunk(Growth& g, uint64_t* made = nullptr);
    // A chunk an admission made for itself, idle until its retry takes it. Refused by the device, the admission rolls
    // back those still idle (rollBackOwn): they are no room that comes back for it, and the device's memory goes
    // back at once, not at a reclaim step whose free would answer it again with nothing gained (D12).
    struct OwnChunk {
        MemKind kind = MemKind::Scratch;
        uint64_t size = 0, id = 0;
    };
    // Its bytes given back; `entries`: how many it put on the retire list (its own refusal's canComeBack counts them out).
    uint64_t rollBackOwn(BudgetImpl* root, std::vector<OwnChunk>& mine, size_t* entries = nullptr);
    // `rec`: the owner's need, opened or restated when the admission waits (`stated` set then).
    Admission admitOnce(BudgetImpl* b, const Reservation& r, Growth* need, std::vector<OwnChunk>* mine,
                        std::shared_ptr<NeedRec>* rec, bool* stated);
    Sample sampleLocked(BudgetImpl* b) const { return {liveNow(), b->creditsLocked()}; }
    // The device's memory the core holds: what it made (counted where it is made, on any thread), less what the
    // threads that released it have published (noteReleases), so a grant rests only on memory that is really free and
    // is made on the thread whose release made it (BackendImpl::releasedHere).
    std::atomic<uint64_t> made_{0}, published_{0};
    uint64_t liveNow() const {
        const uint64_t m = made_.load(std::memory_order_relaxed), g = published_.load(std::memory_order_relaxed);
        return m > g ? m - g : 0;
    }
    // What a refused attempt made itself, given back. Its live bytes leave the device as they were before the attempt,
    // so its release answers no one that sampled before it was made (its own wait counts it out: `own`); for a waiter
    // that sampled while it was held, its release is memory back.
    void rollBack(const Allocation& a) { freeAlloc(a); }
    bool deviceReturned(const Need& n) const { return liveNow() < n.device; }
    // Under the lock, for a wait the device refuses that stays: pressure while memory a pressure step frees now is
    // there (any root's idle chunks, the kept ranges and staging, retired objects due now), so the reclaim thread frees
    // it even with frames open; none for a chunk or an entry the backend holds until a serial (the delivery that makes
    // it due marks the list and wakes the step).
    void pressForDevice() {
        for (const BudgetImpl* x : {resident_.get(), derived_.get(), frame_.get(), surface_.get()})
            if (!x->pool.idle.empty()) return notePressure();
        if (!spare_.empty()) return notePressure();
        for (const Retired& r : retired_)
            if (takeable(r)) return notePressure();
    }
    // For waits that stay on the device's refusal (decide(), registerWaiter; never a dry run): an admission's root
    // holding an idle chunk or one the backend holds is the device's mark; any such wait, pressForDevice.
    void pressDevice(const DeviceStays& s) {
        if (!s.any) return;
        for (const BudgetImpl* x : s.roots)
            if (!x->pool.idle.empty() || heldChunkLocked(x)) return notePressure();
        pressForDevice();
    }
    Need admissionNeed(const Reservation& r, Why why, const Sample& at, uint64_t own = 0) const;
    // A creation's refusal (a range, a texture range, a staged copy, a product, a surface): by its budget, or by the
    // device after its reservation (`own`: what it made itself and gives back, counted out of the device's bytes).
    // `at`: as the attempt sampled it (a refusal by the budget is sampled where it is refused).
    uint64_t creationTicket(BudgetImpl* b, uint64_t bytes, Why why, const Sample& at, uint64_t own = 0) {
        Need n;
        n.why = why, n.bytes = bytes;
        // Raised to the live bytes now, at registration under the lock: memory another call's driver made before this
        // attempt's samples but counted only since is in the bound (its release then answers this wait). The ratchet: called
        // again only when live falls strictly below this bound, which counts the attempt's own rollback out, so a
        // rollback-only exchange ends (the pressure world's rollback-only count checks it).
        const uint64_t live = std::max(at.live, liveNow());
        n.device = live > own ? live - own : 0;
        n.credits = at.credits;
        return ticket(b, std::move(n));
    }
    // Under the lock: what the backend has actually released (a free answered and released at once, or a parked one
    // when it is released) as the threads that released it published it, so a grant on the device rests only on memory
    // that is really free, and is made on the thread whose release made it (BackendImpl::releasedHere).
    // Under the lock: this thread's releases since it last published are a return (decide() answers on them). Called
    // by every thread that releases, as it takes the lock after its release.
    void noteReleases() {
        const uint64_t own = backend_->takeReleasedHere();
        if (!own) return;
        published_.fetch_add(own, std::memory_order_relaxed);
        for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) b->deviceReleased();
    }
    std::shared_ptr<Recording> recordOnce(const std::shared_ptr<Frame>&, const PassGraph&, const Bindings&,
                                          const GraphLabels&, Growth* need);
    void giveChunk(BudgetImpl* root, const Allocation& a, bool fresh = false);
    // The reclaim step: retired objects freed; at an idle point the pools trimmed to their floors; under a root's
    // pressure every idle chunk of its pool, and under the device's every pool's and all idle staging, freed (counted).
    // Called without the lock. What it freed (gpu.h, Reclaimed).
    Reclaimed reclaimStep(bool idle);
    bool idleLocked() const { return framesInFlight_ == 0 && subs_.empty(); }
    // `device`: for a refusal by the device, whose memory any root's frames, ranges, products and surfaces hold.
    // `own`: entries of the retire list that are the caller's own rollback (rollBackOwn), no room for it.
    bool canComeBack(BudgetImpl* b, bool device, size_t own = 0) const;
    void becameIdle() {
        idleSince_ = std::chrono::steady_clock::now();
        idleStepDone_ = false;
        reclaimCv_.notify_all();
    }
    bool reclaimWorkLocked() const;  // something the idle step would free
    void reclaimLoop();
    FramePoolStats framePool() const override;
    CompletionStats completions() const override;
    ReclaimStats reclaimStats() const override;
    Reclaimed reclaim() override;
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
        if ((p == ParkPoint::PipelineCreate || p == ParkPoint::Commit || p == ParkPoint::Pin || p == ParkPoint::Growth ||
             p == ParkPoint::Create || p == ParkPoint::Made || p == ParkPoint::Driven) &&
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
    Park parks_[12];  // by ParkPoint
    // The reclaim step's state (under the lock).
    std::vector<Retired> retired_;
    Serial heldNext_ = 0;  // the smallest `after` of what the backend held (0: none): its delivery wakes the reclaim step
    // Frees taken off the lists and not yet published (a reclaim step's, an owner's at an idle point): memory that can
    // come back (canComeBack) while their lock is let go.
    uint64_t freesInProgress_ = 0;
    std::multimap<std::pair<int, uint64_t>, Allocation> spare_;  // idle staging and kept resident ranges, by (kind, bytes)
    uint64_t stagingHeld_ = 0, stagingIdle_ = 0, stagingMade_ = 0, stagingReused_ = 0;
    std::unordered_map<uint64_t, std::vector<KeptImage>> keptImages_;
    uint64_t keptCount_ = 0;
    uint32_t framesInFlight_ = 0;
    std::chrono::steady_clock::time_point idleSince_ = std::chrono::steady_clock::now();
    bool pressure_ = false, stopping_ = false;
    bool idleStepDone_ = false;  // the reclaim step has run in the current idle period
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
    std::atomic<uint64_t> errors_{0};
    uint64_t memIds_ = 0;
    uint64_t recordingIds_ = 0;
    uint64_t frameSeq_ = 0;
    // The frames whose growth waits, by admission order (oldest first). The one list of frames the device keeps: no
    // walk on the frame's path or in an admission depends on how many frames a caller still references (the threading
    // model, "How much work a hold does"); with none waiting, a finish and an admission visit none.
    std::map<uint64_t, FrameImpl*> waiting_;
    // A walk of the waiting frames, counted (Instruments::walkVisits).
    template <class F>
    void forWaiting(F&& f) {
        if (waiting_.empty()) return;  // the frame's path with no waiter: no walk, and no counter touched
        inst.walkVisits.fetch_add(waiting_.size(), std::memory_order_relaxed);
        for (auto& [seq, w] : waiting_) f(w);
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
    // The incident record (gpu.h): the last kIncidentRecord, at (id - 1) % kIncidentRecord, made once.
    std::vector<Incident> incidents_ = std::vector<Incident>(kIncidentRecord);
    // Unscoped incidents counted with no submission of work outstanding: the next one made carries them (pendingNext).
    std::vector<uint64_t> pendingNext_;
    std::unordered_map<uint64_t, std::weak_ptr<RecordingImpl>> live_;  // live recordings by id
    void forgetLive(RecordingImpl& r);  // out of live_ and its frame's list (under the lock)
    TableIndex tableNext_ = 0;
};

// ---- Budget ---------------------------------------------------------------------------------------------------------

uint64_t BudgetImpl::used() const {
    DeviceLock l(dev_->m_);
    return used_;
}

thread_local uint64_t tlCredits = 0;  // creditsOnThisThread (testing)

void BudgetImpl::credit(uint64_t bytes) {
    if (!bytes) return;
    creditQuiet(bytes);
    roomCameBack();
}

void BudgetImpl::creditQuiet(uint64_t bytes) {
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
    dev_->m_.changed();
}

uint64_t BudgetImpl::limit() const { return lim(); }

void BudgetImpl::setLimit(uint64_t bytes) {
    DeviceLock l(dev_->m_);  // its release answers the waiters this changes (decide), on this thread
    const bool raised = bytes > lim();
    limit_.store(bytes, std::memory_order_relaxed);
    if (raised) roomCameBack();  // a real return: room under the root
    else dev_->m_.changed();     // an admission now larger than it can ever hold is answered never
    // The root's pool is bounded by its limit: its excess is freed (DeviceImpl::trimToLimit, as decide() plans).
}

void BudgetImpl::roomCameBack() {
    ++root()->epoch_, ++root()->credits_;
    dev_->m_.changed();
}

void BudgetImpl::surfaceFreed() {
    ++root()->epoch_;
    dev_->m_.changed();
}

void BudgetImpl::deviceReleased() {
    ++root()->epoch_;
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

uint64_t BudgetImpl::roomEpoch() const {
    DeviceLock l(dev_->m_);
    return epochLocked() << DeviceImpl::kTicketBits;
}

void BudgetImpl::whenRoom(uint64_t since, std::function<void()> fn) {
    DeviceLock l(dev_->m_);
    if (dev_->m_.closing()) return dev_->m_.defer(std::move(fn));  // discarded: a closing device calls no waiter
    dev_->registerWaiter(this, since, std::move(fn));
}

uint64_t DeviceImpl::ticket(BudgetImpl* b, Need n) {
    n.budget = b;
    const uint64_t seq = ++needSeq_;  // never 0; 2^63 refusals do not happen
    needs_[seq % kNeeds] = std::move(n);
    needIds_[seq % kNeeds] = seq;
    return kRecordTicket | seq;
}

void DeviceImpl::registerWaiter(BudgetImpl* b, uint64_t since, std::function<void()> fn) {
    Waiter w;
    w.root = b->root();
    w.fn = std::move(fn);
    if (since & kRecordTicket) {
        const uint64_t seq = since & ~kRecordTicket;
        const size_t slot = seq % kNeeds;
        // Its record gone (the ring reused its slot) or another root's: retry now, never another wait.
        if (needIds_[slot] != seq || !needs_[slot].budget || needs_[slot].budget->root() != w.root)
            return m_.defer(std::move(w.fn));
        w.need = needs_[slot];  // kept: another registration with the ticket waits on it too
        w.generic = false;
    } else {
        w.epoch = since >> kTicketBits;  // the "already moved" test compares epochs only
    }
    // Answered now, against the state now: room that came back between the refusal and this call is not missed.
    DeviceStays stays;
    if (answer(w, &stays) != Answer::Stays) return m_.defer(std::move(w.fn));
    pressDevice(stays);
    waiters_.push_back(std::move(w));
    m_.changed();  // a sleeping ticket drives its owner's need (late registration included): the planner runs
}

DeviceImpl::Answer DeviceImpl::answer(const Waiter& w, DeviceStays* stays, needplan::Obstacle* stop) {
    if (w.generic) return w.root->epochLocked() != w.epoch ? Answer::Grant : Answer::Stays;
    const Need& n = w.need;
    if (n.admission) return admissionAnswer(n, stays, stop);
    if (!n.budget->fits(n.bytes)) return Answer::Stays;
    if (n.why == Why::Device && !deviceReturned(n) && n.budget->creditsLocked() == n.credits) {
        if (stays) stays->any = true;
        return Answer::Stays;
    }
    return Answer::Grant;
}

// An admission's retry, dry: the checks admitOnce makes, in its order, changing nothing, its pool's half
// needplan::admission's decision (the real one's). Grant when it would get a frame or make a chunk the device may give;
// never when it is blocked at the pool's bound or by the device and nothing under its root can come back (canComeBack,
// as admitOnce answers); else it stays.
DeviceImpl::Answer DeviceImpl::admissionAnswer(const Need& n, DeviceStays* stays, needplan::Obstacle* stop) {
    // Larger than its budget could ever hold (a limit lowered since it was told to wait: Budget::setLimit): never.
    if (!n.budget->everFits(charges::total(n.parts))) return Answer::Never;
    for (const auto& w : n.surfaces)
        if (auto sf = w.lock(); sf && sf->state_ != SurfaceState::Free) return Answer::Stays;
    bool growthWaits = false;
    forWaiting([&](FrameImpl* f) { growthWaits |= f->budget_->sharesChain(n.budget); });
    if (growthWaits) return Answer::Stays;
    if (!n.budget->fits(charges::total(n.parts))) return Answer::Stays;
    BudgetImpl* root = n.budget->root();
    const FramePool& p = root->pool;
    const bool deviceGives = n.why != Why::Device || deviceReturned(n) || root->creditsLocked() != n.credits;
    const needplan::Decision d = needplan::admission(n.parts, p.idle, p.held, root->limit(), n.loan, deviceGives);
    if (d.obstacle == needplan::Obstacle::None) return Answer::Grant;
    const bool device = d.obstacle == needplan::Obstacle::Device;
    if (!canComeBack(n.budget, device)) return Answer::Never;
    if (stop) *stop = d.obstacle;
    // At the bound its owner's live need (Admission::need) drives the planner; with none stating it, decide() calls
    // the ticket so that its retry states one (needplan::callsAtBound). Under a refusing device (any root's, then)
    // decide() presses the device.
    if (device && stays) stays->any = true, stays->roots.push_back(root);
    return Answer::Stays;
}

void DeviceImpl::decide() {
    // Its cost, with G frames whose growth waits and A admissions waiting: G squared plus A times G (serving the
    // growths and deciding their circles walks the waiting growths against each other; each admission's dry run walks
    // them for one sharing its chain), each times a chain's depth, plus the other waiters (and an admission's parts'
    // shapes and its surfaces), plus each root's plan (its open needs times its idle chunks, per victim); never the
    // frames or the flights.
    Deferred d;
    // Growths first (a grant plans its room before its need drops: serveGrowths), then every root's plan, then the
    // waiters, answered against the plan's retirements (a grant rests on real held bytes, never on a started free).
    serveGrowths(d);
    checkGrowthCircles(d);
    planAll();
    DeviceStays stays;
    for (size_t i = 0; i < waiters_.size();) {
        // Every registration is answered: a ticket stopped at the pool's bound whose owner holds no live need stating
        // its request is called when the need its retry would state would drive (needplan::callsAtBound). The call is
        // a "retry now" and consumes the ticket; the dry answer only reports the obstacle.
        needplan::Obstacle stop = needplan::Obstacle::None;
        const Waiter& w = waiters_[i];
        if (answer(w, &stays, &stop) == Answer::Stays && !callsAtBound(w, stop)) {
            ++i;
            continue;
        }
        d.push_back(std::move(waiters_[i].fn));
        waiters_[i] = std::move(waiters_.back());
        waiters_.pop_back();
    }
    pressDevice(stays);
    m_.defer(d);
}

bool DeviceImpl::callsAtBound(const Waiter& w, needplan::Obstacle stop) const {
    if (stop != needplan::Obstacle::Bound) return false;
    const Need& n = w.need;
    const std::shared_ptr<NeedRec> rec = n.rec.lock();
    bool holds = rec && rec->budget == n.budget && !rec->room;  // a live need stating this request
    for (int k = 0; holds && k < 4; ++k) holds = rec->parts[k] == n.parts[k];
    const FramePool& p = n.budget->root()->pool;
    return needplan::callsAtBound(stop, holds, n.parts, true, p.idle, p.held - std::min(p.held, p.retiring),
                                  p.idle.bytes(), n.budget->root()->limit());
}

void DeviceImpl::plan(BudgetImpl* root, const std::vector<const NeedRec*>& sleeping) {
    FramePool& p = root->pool;
    trimToLimit(root);
    if (p.needs.empty()) return;
    const std::vector<std::shared_ptr<NeedRec>> recs = openNeeds(root);
    if (recs.empty()) return;
    std::vector<needplan::NeedState> ns(recs.size());
    for (size_t i = 0; i < recs.size(); ++i) {
        const NeedRec& r = *recs[i];
        needplan::NeedState& n = ns[i];
        n.room = r.room;
        for (size_t k = 0; k < 4; ++k) n.parts[k] = r.parts[k];
        n.credit = !r.charge || static_cast<BudgetImpl*>(const_cast<void*>(r.budget))->fits(r.charge);
        n.armed = r.armed, n.always = r.always;
        n.sleeping = std::find(sleeping.begin(), sleeping.end(), &r) != sleeping.end();
    }
    std::vector<needplan::PoolChunk> chunks;
    std::vector<Allocation> allocs;
    p.idle.forEach([&](const FramePool::Chunk& c) {
        chunks.push_back({c.alloc.kind, c.alloc.bytes, c.age, false, c.fresh});
        allocs.push_back(c.alloc);
    });
    for (const FramePool::Chunk& c : p.claimed) chunks.push_back({c.alloc.kind, c.alloc.bytes, 0, true, true}), allocs.push_back(c.alloc);
    const needplan::Inputs in = needplan::inputs(p.held, p.retiring, root->limit(), chunks, ns);
    const needplan::Plan pl = needplan::plan(in);
    for (size_t v : pl.victims) {
        FramePool::Chunk c;
        const Allocation& a = allocs[in.at[v]];
        if (p.idle.takeId(a.kind, a.bytes, a.id, c)) retirePoolChunk(root, c.alloc, true);
    }
    for (size_t i = 0; i < recs.size(); ++i)
        if (pl.fit[i]) recs[i]->armed = false;
}

void DeviceImpl::planAll() {
    std::vector<const NeedRec*> sleeping;
    for (const Waiter& w : waiters_)
        if (auto r = w.need.rec.lock()) sleeping.push_back(r.get());
    for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) plan(b, sleeping);
}

// ---- Frames ---------------------------------------------------------------------------------------------------------

FrameImpl::~FrameImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        released_ = true;
        maybeFinish(d);
        assert(finished_ && !waiting && "a frame destroyed unfinished, or on the device's waiting list");
    }
    dev_->m_.settle(d);
}

void FrameImpl::reserve(uint64_t bytes) {
    if (!bytes) return;
    if (reserved_ == 0 && !finished_) budget_->holdingChanged(+1);
    reserved_ += bytes;
}

void FrameImpl::setWaiting(bool on) {
    if (on == waiting) return;
    waiting = on;
    if (!on) waitForGraph = false, waitPlaces.clear(), growNeed_.reset();  // its need closes with the wait
    dev_->m_.changed();
    if (on) dev_->waiting_.emplace(seq_, this);
    else dev_->waiting_.erase(seq_);
}

uint64_t FrameImpl::reserved() const {
    DeviceLock l(dev_->m_);
    return reserved_;
}

void DeviceImpl::growthNeed(FrameImpl& f) {
    BudgetImpl* root = f.budget_->root();
    if (!f.waiting || f.released_ || !f.waitBytes) {
        f.growNeed_.reset();
        return;
    }
    const bool known = f.growNeed_ && f.growNeed_->room == f.waitBytes;
    if (!f.growNeed_) f.growNeed_ = std::make_shared<NeedRec>();
    NeedRec& n = *f.growNeed_;
    n.budget = f.budget_, n.root = root, n.room = f.waitBytes, n.charge = f.waitBytes, n.always = true;
    if (!known) openNeed(root, f.growNeed_);
}

uint64_t FrameImpl::held() const {
    DeviceLock l(dev_->m_);
    uint64_t bytes = 0;
    for (const Arena& a : arenas) bytes += a.alloc.bytes;
    return bytes;
}

uint64_t FrameImpl::used() const {
    DeviceLock l(dev_->m_);
    return used_;
}

Block* FrameImpl::allocBlock(MemKind kind, uint64_t bytes, std::string& why, uint64_t align, Growth* need,
                             AllocFail* fail) {
    const uint64_t size = alignUp(bytes);
    align = std::max<uint64_t>(align, kAlign);
    if (used_ + size > reserved_) {
        why = "the frame has " + std::to_string(reserved_ - used_) + " bytes free and needs " + std::to_string(size) +
              " (grow it: Frame::grow)";
        if (fail) *fail = AllocFail::Reservation;
        return nullptr;
    }
    auto b = std::make_unique<Block>();
    b->kind = kind, b->bytes = bytes, b->charged = size, b->memId = dev_->nextMemId();
    if (size > 0) {
        // First fit in an arena of the kind (takeFit); else a new arena of the kind, inside the reservation (newChunk).
        int arena = -1;
        uint64_t offset = 0;
        if (takeFit(arenas, kind, size, align, arena, offset)) b->arena = arena, b->offset = offset;
        if (b->arena < 0) {
            // Where the frame's arenas already hold the whole reservation (its room is in an arena of another kind, or
            // in free ranges none of which holds the block), the budget is charged what the new chunk adds, so that a
            // frame's arenas are never more than its reservation (the pool's bound rests on it): the record-time
            // charge, the backstop that a growth for the graph (Frame::grow(graph)) makes unneeded. With no room for
            // that, or a growth waiting on the budget, the slot is refused and its owner grows the frame.
            const uint64_t chunk = newChunk(size, physical_, reserved_);
            const uint64_t extra = physical_ + chunk > reserved_ ? physical_ + chunk - reserved_ : 0;
            if (extra) {
                bool waits = false;
                dev_->forWaiting([&](FrameImpl* w) { waits |= w->budget_->sharesChain(budget_); });
                if (waits || !budget_->fits(extra)) {
                    why = "the frame's arenas hold its whole reservation and a new " + std::string(memKindName(kind)) +
                          " arena of " + std::to_string(size) + " bytes does not fit budget '" + budget_->name() +
                          "' (grow it: Frame::grow)";
                    if (fail) *fail = AllocFail::Reservation;
                    return nullptr;
                }
            }
            Arena ar;
            needplan::Obstacle stop = needplan::Obstacle::None;
            if (!dev_->takeChunk(budget_->root(), kind, chunk, ar.alloc, need, true, &stop)) {
                if (need && *need) return nullptr;  // made outside the lock, then the caller retries
                BudgetImpl* root = budget_->root();
                const bool bound = stop == needplan::Obstacle::Bound;
                why = bound ? "the frame pool is at its bound (" + std::to_string(root->limit()) +
                                  " bytes) with no chunk of " + memKindName(kind) + " that holds " +
                                  std::to_string(chunk) + " bytes: physical memory, which no growth answers"
                            : "the device refused " + std::to_string(chunk) + " bytes of " + memKindName(kind) +
                                  ": physical memory, which no growth answers";
                if (bound) boundKind_ = kind, boundBytes_ = chunk;
                if (fail) *fail = bound ? AllocFail::Bound : AllocFail::Physical;
                return nullptr;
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
    }
    used_ += size;
    blocks.push_back(std::move(b));
    return blocks.back().get();
}

void FrameImpl::unhold(Block* b) {
    if (--b->holders > 0) return;
    // Kept placed where it sits, for a later frame's slot of its place and description (a chunk's images go when the
    // reclaim step frees the chunk).
    if (b->texture) dev_->keepImage(b->arena >= 0 ? arenas[size_t(b->arena)].alloc.id : 0, b->offset, b->desc, b->texture);
    if (b->arena >= 0) {
        Arena& a = arenas[size_t(b->arena)];
        auto it = a.free.emplace(b->offset, b->charged).first;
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
    if (inFlight) {
        inFlight = false;
        if (--dev_->framesInFlight_ == 0 && dev_->idleLocked()) dev_->becameIdle();
    }
    // The frame's needs close with it, before its chunks go back (a chunk let go under a need still open would go to
    // its free for it).
    growNeed_.reset(), streamNeed_.reset();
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
            a.hold->charged = std::min(a.charge, reserved_ - stillHeld);
            stillHeld += a.hold->charged;
            budget_->holdingChanged(+1);
            continue;
        }
        if (a.hold) a.hold->frame = nullptr;  // dropped already: nothing holds it
        dev_->giveChunk(budget_->root(), a.alloc);
    }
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
    // A surface back to Free is a return whether or not bytes are credited below (a frame of surfaces only reserves
    // none): decide() answers whoever waits for it, on any root; the epoch moves for a bare roomEpoch() waiter. It is
    // no memory: a waiter for the device's (its credits) is not answered by it.
    if (surfaceBack) dev_->frame_->surfaceFreed(), budget_->surfaceFreed();
    if (waiting) {
        setWaiting(false);
        // Moved, never copied: a copy of what it captured would be destroyed here, under the lock.
        if (waitDone) d.push_back([done = std::move(waitDone)] { done(false, "the frame was released"); });
        waitDone = nullptr;
    }
    if (reserved_) budget_->holdingChanged(-1);  // it leaves the device's tallies at its finish
    budget_->credit(reserved_ - stillHeld);
    reserved_ = 0;
    dev_->m_.changed();  // decide() serves the growths and decides the circles as the hold ends
}

std::span<std::byte> FrameImpl::stream(uint32_t key, uint64_t bytes) {
    RoleScope role_(Role::Recording);
    DeviceImpl::ClaimScope claims(dev_);
    for (int attempt = 0;; ++attempt) {
        Growth need;
        std::span<std::byte> out = streamOnce(key, bytes, attempt < DeviceImpl::kGrowthRetries ? &need : nullptr);
        if (!need) return out;
        if (!dev_->makeChunk(need)) return {};  // the device refused the chunk
    }
}

std::span<std::byte> FrameImpl::streamOnce(uint32_t key, uint64_t bytes, Growth* need) {
    DeviceLock l(dev_->m_);
    if (released_) return {};
    auto it = streams.find(key);
    Block* cur = it == streams.end() ? nullptr : it->second;
    // The current region when it is large enough; else a new one. A region no recording holds moves (it is
    // returned); one a recording holds stays where it is for that recording.
    if (cur && cur->bytes >= bytes) return {cur->cpu, cur->bytes};
    std::string why;
    AllocFail fail = AllocFail::None;
    Block* b = allocBlock(MemKind::Stream, bytes, why, kAlign, need, &fail);
    if (!b) {
        if (fail == AllocFail::Bound) streamNeed_ = dev_->chunkNeed(budget_, boundKind_, boundBytes_, streamNeed_);
        return {};
    }
    streamNeed_.reset();  // a region placed: the frame's stream need closes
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
            sb.memId = b->memId, sb.buffer = b->buffer, sb.address = b->address, sb.cpu = b->cpu, sb.offset = b->offset;
            r->setPending(s, false);  // after the binding: a pass that reads the flag clear reads the binding
        }
    }
    return {b->cpu, b->bytes};
}

Grow FrameImpl::grow(uint32_t key, uint64_t bytes, std::function<void(bool, const std::string&)> done) {
    RoleScope role_(Role::Recording);
    Deferred d;
    Grow result = Grow::Refused;
    {
        DeviceLock l(dev_->m_);
        if (!released_ && !waiting) result = growLocked(key, charges::growth(bytes), {}, done, d);
    }
    runAll(d);
    return result;
}

uint64_t FrameImpl::shortfall(const PassGraph& graph) const {
    RoleScope role_(Role::Recording);
    DeviceLock l(dev_->m_);
    if (released_) return 0;
    return shortfallOf(dev_->placesOf(graph));
}

Grow FrameImpl::grow(const PassGraph& graph, std::function<void(bool, const std::string&)> done) {
    RoleScope role_(Role::Recording);
    Deferred d;
    Grow result = Grow::Refused;
    {
        DeviceLock l(dev_->m_);
        if (!released_) {
            std::vector<Place> places = dev_->placesOf(graph);
            const uint64_t size = shortfallOf(places);
            // None short: granted at once, nothing charged, a growth waiting on the budget not overtaken (nothing is
            // taken from it) and the frame's own waiting growth left as it is. Else refused while the frame's growth
            // waits, as the byte form is.
            if (!size) result = Grow::Granted;
            else if (!waiting) result = growLocked(kWholeFrame, size, std::move(places), done, d);
        }
    }
    runAll(d);
    return result;
}

Grow FrameImpl::growLocked(uint32_t key, uint64_t size, std::vector<Place> places,
                           std::function<void(bool, const std::string&)>& done, Deferred& d) {
    if (!budget_->everFits(satAdd(reserved_, size))) {
        refuseStreams(key, "a growth of " + std::to_string(size) + " bytes is larger than budget '" + budget_->name() +
                               "' could ever hold",
                      d);
        return Grow::Refused;
    }
    bool olderWaits = false;
    dev_->forWaiting([&](FrameImpl* w) { olderWaits |= w->budget_->sharesChain(budget_); });
    if (!olderWaits && budget_->fits(size)) {
        budget_->charge(size);
        reserve(size);
        return Grow::Granted;
    }
    setWaiting(true), waitBytes = size, waitKey = key;
    waitForGraph = !places.empty(), waitPlaces = std::move(places);
    dev_->growthNeed(*this);
    // A refusal by the circle rule also refuses the stream slots that wait for it. The frame is held weakly: a frame
    // whose handles all go is released, which refuses the growth (and a frame gone has no recordings left to refuse
    // streams of).
    std::weak_ptr<FrameImpl> weak = shared_from_this();
    waitDone = [weak, key, done](bool granted, const std::string& why) {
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
    // decide() serves it, or refuses it by the circle rule, as this hold ends (I17).
    return Grow::Waiting;
}

FrameImpl::PlaceTrial FrameImpl::placeAt(const std::vector<Place>& places, uint64_t reservedAt) const {
    std::vector<Arena> sim = arenas;  // a copy: the dry run takes its ranges from the copy's free lists
    uint64_t physical = physical_, used = used_;
    PlaceTrial t;
    for (const Place& p : places) {
        const uint64_t size = alignUpSat(p.bytes);
        if (size == 0) continue;
        used = satAdd(used, size);
        int arena = -1;
        uint64_t offset = 0;
        if (takeFit(sim, p.kind, size, std::max<uint64_t>(p.align, kAlign), arena, offset)) continue;
        const uint64_t chunk = newChunk(size, physical, reservedAt);
        // A block given its size where its size class is larger would take the class at a reservation of this much.
        if (chunk == size && framepool::chunkSize(size) > size)
            t.next = std::min(t.next, satAdd(physical, framepool::chunkSize(size)));
        Arena ar;
        ar.alloc.kind = p.kind;
        if (chunk > size) ar.free[size] = chunk - size;  // the block takes the chunk's head
        physical = satAdd(physical, chunk);
        sim.push_back(std::move(ar));
    }
    t.top = std::max(physical, used);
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
        dev_->m_.changed();  // a released frame no longer closes a circle
        // Its growth for a graph is refused now, not served while its recordings finish: record() refuses a released
        // frame, so no grant could be used. Moved, never copied: a copy of what it captured would be destroyed here.
        if (waiting && waitForGraph) {
            setWaiting(false);
            if (waitDone) d.push_back([done = std::move(waitDone)] { done(false, "the frame was released"); });
            waitDone = nullptr;
        }
        maybeFinish(d);
    }
    runAll(d);
}

void DeviceImpl::serveGrowths(Deferred& d) {
    // Oldest frame first: a waiting growth that fits is granted; one that does not blocks the younger ones on its
    // chain, which may not overtake it.
    if (waiting_.empty()) return;
    std::vector<FrameImpl*> waiters;  // in admission order; a grant takes one off the list below
    forWaiting([&](FrameImpl* w) { waiters.push_back(w); });
    std::vector<BudgetImpl*> blocked;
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
        if (!f->budget_->everFits(satAdd(f->reserved_, f->waitBytes))) {
            f->setWaiting(false);
            std::string why = "a growth of " + std::to_string(f->waitBytes) + " bytes is larger than budget '" +
                              f->budget_->name() + "' could ever hold";
            if (f->waitDone) d.push_back([done = std::move(f->waitDone), why = std::move(why)] { done(false, why); });
            f->waitDone = nullptr;
            continue;
        }
        bool behind = false;
        for (BudgetImpl* b : blocked) behind |= b->sharesChain(f->budget_);
        if (behind || !f->budget_->fits(f->waitBytes)) {
            blocked.push_back(f->budget_);
            growthNeed(*f);
            continue;
        }
        // Its room target counts at grant, before its need drops with the wait: the root's plan with it (its chain has
        // the credit still, before the charge).
        growthNeed(*f);
        plan(f->budget_->root(), {});
        f->budget_->charge(f->waitBytes);
        f->reserve(f->waitBytes);
        f->setWaiting(false);
        if (f->waitDone) d.push_back([done = std::move(f->waitDone)] { done(true, ""); });
        f->waitDone = nullptr;
    }
}

void DeviceImpl::checkGrowthCircles(Deferred& d) {
    if (waiting_.empty()) return;
    // For each budget that blocks a waiting growth (on its chain, where the growth does not fit): when every frame
    // holding memory on it (it and the budgets under it: the tallies) waits to grow and is not released, none can give
    // that budget room, and the youngest of them is refused for good. A frame on an ancestor or a sibling frees no room
    // here. Its cost: the waiting frames, squared, times their chain's depth.
    std::vector<FrameImpl*> ws;
    forWaiting([&](FrameImpl* f) { ws.push_back(f); });
    for (FrameImpl* f : ws)
        for (BudgetImpl* b = f->budget_; b; b = b->parent()) {
            if (b->usedLocked() + f->waitBytes <= b->limit()) continue;  // not blocked here
            const uint64_t holding = b->subtreeHolding();
            FrameImpl* youngest = nullptr;
            uint64_t stuck = 0;
            for (FrameImpl* g : ws)
                if (g->waiting && g->reserved_ && !g->released_ && b->holds(g->budget_)) ++stuck, youngest = g;
            if (!holding || stuck != holding || !youngest) continue;
            youngest->setWaiting(false);
            std::string why = "every frame holding memory on budget '" + b->name() +
                              "' waits to grow: the youngest's growth is refused";
            if (youngest->waitDone)
                d.push_back([done = std::move(youngest->waitDone), why = std::move(why)] { done(false, why); });
            youngest->waitDone = nullptr;
            return;  // decide() runs again: the rule repeats until one frame can proceed
        }
}

// ---- Resident ranges ------------------------------------------------------------------------------------------------

RangeImpl::~RangeImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        dev_->retire({alloc, 0, index_});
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

TableIndex RangeImpl::index() const {
    DeviceLock l(dev_->m_);
    return texture_ && state_ == RangeState::Published ? index_ : kNoTableIndex;
}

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
        lowerUploadBatch(lowered, dev_->api_, dev_->opts_.sync, dev_->opts_.mutation);
        native = dev_->backend_->recordUpload(up, lowered);
    }
    if (transfer) {
        // At once, on the transfer queue: a submission of its own, made here.
        std::shared_ptr<SubmissionRec> rec;
        Deferred d;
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
                charged = 0;
            }
        }
        if (!gone) dev_->handToBackend(rec);
        order.unlock();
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

OwnedAlloc::~OwnedAlloc() {
    Deferred d;
    {
        DeviceLock l(dev->m_);
        dev->freeAlloc(a);  // to the retire list on a frame's path (the reclaim step frees it)
        if (budget) budget->credit(charged);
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
    return i < mem.size() ? Location{mem[i]->a.buffer, 0} : Location{};
}

bool ProductImpl::resize(size_t i, uint64_t bytes) {
    // Reserved under the lock, made outside it, published under it (the threading model). Meanwhile the product is
    // marked resizing (a second resize is refused) and its component is unchanged; what changed in between (a recording
    // that bound it, or began producing it) is read again before the new memory is published.
    uint64_t now = 0;
    bool wasHeld = false;
    {
        DeviceLock l(dev_->m_);
        if (i >= comps_.size() || comps_[i].kind != SlotKind::Bytes || bytes == 0 || resizing_) return false;
        if (state_ != ProductState::Failed && state_ != ProductState::Empty) return false;
        // The old generation is retired without waiting: freed and credited now unless a recording binds it, else when
        // the last recording binding it releases what it holds, which is after every list of it that may name the
        // memory has ended or been discarded and every segment of it that ran has completed (gpu.h, Recording). Held,
        // it stays charged, so the new generation needs room of its own; unheld, room for the difference. Without it,
        // the resize is refused (all copies of `mem` are made and dropped under the lock, so the count is exact).
        const uint64_t old = alignUp(comps_[i].bytes);
        now = alignUp(bytes);
        wasHeld = mem[i].use_count() > 1;
        const uint64_t need = wasHeld ? now : now > old ? now - old : 0;
        if (need && !budget_->fits(need)) return false;
        budget_->charge(now);  // reserved; the old generation's charge goes with it (OwnedAlloc)
        resizing_ = true;
    }
    Allocation a;
    DeviceImpl::Sample at;  // no wait follows its refusal (a resize answers false)
    const bool ok = dev_->create(MemKind::Product, SlotKind::Bytes, bytes, {}, a, at);
    DeviceLock l(dev_->m_);
    resizing_ = false;
    const bool held = mem[i].use_count() > 1;
    // Refused by the device, or no longer a resize that holds: a producer began, or a recording bound the old generation
    // and the budget cannot hold both.
    if (!ok || (state_ != ProductState::Failed && state_ != ProductState::Empty) ||
        (held && !wasHeld && !budget_->fits(0))) {
        if (ok) dev_->freeAlloc(a);
        else dev_->notePressure();
        budget_->creditQuiet(now);  // a rollback: no return to anyone who sampled before it
        return false;
    }
    auto fresh = std::make_shared<OwnedAlloc>(dev_, a);
    fresh->budget = budget_, fresh->charged = now;
    mem[i] = std::move(fresh);
    memIds[i] = dev_->nextMemId();
    comps_[i].bytes = bytes;
    // New memory: nothing wrote it and nothing reads it.
    writes[i] = {};
    readerStages[i] = 0;
    abandoned[i] = {};
    return true;
}

// ---- Surfaces -------------------------------------------------------------------------------------------------------

SurfaceImpl::~SurfaceImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        for (const Allocation& a : allocs) dev_->freeAlloc(a);
        dev_->surface_->credit(charged);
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
    // An admission may wait for this surface alone: decide() answers it (no memory came back: no credits).
    dev_->frame_->surfaceFreed();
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
        if (state() != RecordingState::Refused && refusalKind_ == RefusalKind::None) refusalKind_ = kind;
        if (counted) refuse(std::move(why), d, rule);
        else refuseMemory(std::move(why), d);
    }
    runAll(d);
}

std::string RecordingImpl::refusal() const {
    DeviceLock l(dev->m_);
    return refusal_;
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
    {
        TimedLock<LeafMutex> l(pinM_);
        gonePins.swap(pins);
        goneUploading.swap(uploadingPins);
    }
    gonePins.clear();
    goneUploading.clear();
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
    if (!r || r->retired || (st != RangeState::Uploading && st != RangeState::Published)) {
        std::string why = "range '" + (r ? r->label_ : std::string("?")) + "' cannot be pinned: ";
        if (r && st == RangeState::Refused) why += r->refusal_;
        else if (r && st == RangeState::Failed) why += "its upload failed";
        else if (r && r->retired) why += "it is retired";
        else why += "it is neither uploading nor published";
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
    }
    p.address = r->alloc.address;
    p.location = {r->alloc.buffer, 0};
    if (r->texture_) {
        p.index = r->index_;
        p.handle = dev->backend_->textureHandle(r->alloc.texture, false);
    }
    return p;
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
    const Completion c = doneCompletion;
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
    ReadbackHoldImpl(DeviceImpl* d, std::shared_ptr<ChunkHold> h, std::span<const std::byte> b, uint32_t slot)
        : dev_(d), hold_(std::move(h)), bytes_(b), slot_(slot) {}
    ~ReadbackHoldImpl() override;
    std::span<const std::byte> bytes() const override { return bytes_; }
    uint32_t slot() const override { return slot_; }

private:
    DeviceImpl* dev_;
    std::shared_ptr<ChunkHold> hold_;
    std::span<const std::byte> bytes_;
    uint32_t slot_;
};

std::unique_ptr<ReadbackHold> RecordingImpl::holdReadback(uint32_t slot) {
    DeviceLock l(dev->m_);
    const std::span<const std::byte> b = readbackLocked(slot);
    if (b.empty()) return nullptr;
    // A slot its frame keeps: a later graph of the frame may write it (gpu.h, Recording::holdReadback).
    if (graph->slots[slot].kept) return nullptr;
    const Block* blk = slots[slot].block;
    if (!blk || blk->arena < 0 || !frame || frame->finished_) return nullptr;
    Arena& a = frame->arenas[size_t(blk->arena)];
    // The whole chunk is charged while it is held: a chunk larger than the frame's charge for it (served at the pool's
    // bound) is charged the rest now, or not held when the budget has no room for it, or a growth waits on its chain.
    if (a.charge < a.alloc.bytes) {
        const uint64_t rest = a.alloc.bytes - a.charge;
        bool waits = false;
        dev->forWaiting([&](FrameImpl* w) { waits |= w->budget_->sharesChain(frame->budget_); });
        if (waits || !frame->budget_->fits(rest)) return nullptr;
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
    return std::make_unique<ReadbackHoldImpl>(dev, a.hold, b, slot);
}

ReadbackHoldImpl::~ReadbackHoldImpl() {
    Deferred d;
    {
        DeviceLock l(dev_->m_);
        // The last drop of a chunk whose frame has finished: the chunk goes to its pool and its charge to the budget,
        // a real return (its waiters are answered as this hold ends, on this thread). While the frame lives, the
        // chunk is the frame's again.
        if (--hold_->holds == 0 && !hold_->frame && hold_->budget) {
            BudgetImpl* b = hold_->budget;
            dev_->giveChunk(b->root(), hold_->alloc);
            b->holdingChanged(-1);
            b->credit(hold_->charged);
            hold_->budget = nullptr, hold_->charged = 0;
        } else if (hold_->holds == 0 && hold_->frame && hold_->frame->waitForGraph) {
            // The chunk takes placements again: the frame's growth for a graph is served at its figure now.
            dev_->m_.changed();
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
    if (timestamps[pass] == kTimestampNotYet) timestamps[pass] = dev->backend_->timestamp(timestampSerial[pass], pass);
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
    if (!open || !r.live() || use >= pd.useCount || (pd.flags & kPassNoAddress)) return 0;
    const uint32_t slot = r.graph->uses[pd.firstUse + use].slot;
    if (r.graph->slots[slot].kind != SlotKind::Bytes) return 0;
    return r.slots[slot].address;
}

uint64_t PassImpl::handle(uint32_t use) const {
    RecordingImpl& r = *list->rec;
    const PassDecl& pd = r.graph->passes[pass];
    if (!open || !r.live() || use >= pd.useCount) return 0;
    const UseDecl& u = r.graph->uses[pd.firstUse + use];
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
    if (!open || !r.live() || use >= pd.useCount || (pd.flags & kPassNoAddress)) return {};
    const SlotBind& sb = r.slots[r.graph->uses[pd.firstUse + use].slot];
    return {sb.buffer, sb.offset};
}

bool PassImpl::check(Pipeline* p, uint32_t pushBytes, int indirectUse, const char* call, const uint32_t* groups) {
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
    else if (indirectUse >= 0 && (uint32_t(indirectUse) >= pd.useCount ||
                                  !(r.graph->uses[pd.firstUse + uint32_t(indirectUse)].stages & kStageIndirect)))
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
    if (!check(p, pushBytes, -1, "dispatch", groups.data()) || !bumpLoad(*p, groups.data(), "dispatch") || !list->nat) return;
    if (x && y && z) list->nat->dispatch(*p, push, pushBytes, x, y, z);
}
void PassImpl::dispatchIndirect(Pipeline* p, const void* push, uint32_t pushBytes, uint32_t use, uint64_t offset) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, int(use), "dispatchIndirect") || !bumpLoad(*p, nullptr, "dispatchIndirect") || !list->nat)
        return;
    list->nat->dispatchIndirect(*p, push, pushBytes, view(use), offset);
}
void PassImpl::draw(Pipeline* p, const void* push, uint32_t pushBytes, uint32_t vertices, uint32_t instances) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, -1, "draw") || !list->nat) return;
    if (vertices && instances) list->nat->draw(*p, push, pushBytes, vertices, instances);
}
void PassImpl::drawIndirect(Pipeline* p, const void* push, uint32_t pushBytes, uint32_t use, uint64_t offset) {
    RoleScope role_(Role::Recording);
    if (!check(p, pushBytes, int(use), "drawIndirect") || !list->nat) return;
    list->nat->drawIndirect(*p, push, pushBytes, view(use), offset);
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
    enc.open = kind == PassKind::Compute || kind == PassKind::Render || kind == PassKind::Native;
    tlRecording = r.id_;
    if (nat) {
        PassOpen po;
        po.kind = kind, po.pass = pass;
        po.lowered = std::span<const Command>(commands.data() + from, commands.size() - from);
        if (kind == PassKind::Native) {
            uint32_t st = 0;
            for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) st |= g.uses[i].stages;
            po.nativeEncoder = st & (kStageVertex | kStageFragment | kStageColorTarget | kStageDepthTarget | kStageTile)
                                   ? Encoder::Render
                                   : Encoder::Compute;
        }
        if (fill) fill(po);
        po.suspending = suspending, po.resuming = resuming;
        (void)takeRefusal();  // none left from an earlier call on this thread
        nat->open(po);
        bool memory = false;
        if (std::string why = takeRefusal(&memory); !why.empty()) {  // the pass is not begun: nothing more is recorded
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
        for (const Attachment& x : a) {
            if (x.use >= pd.useCount) return "an attachment names use " + std::to_string(x.use) + ", which it has not";
            const UseDecl& u = g.uses[pd.firstUse + x.use];
            if (!(u.stages & (kStageColorTarget | kStageDepthTarget)))
                return "an attachment names use " + std::to_string(x.use) + ", which is at no target stage";
            if (seen[x.use]++) return "two attachments name use " + std::to_string(x.use);
            if (u.access == Access::Write && x.load) return "an attachment loads where its use is a Write";
            // A resuming pass is the suspended one continued: its load and clear are the instance's, applied once.
            if (u.access != Access::Write && !x.load && !resumes)
                return "an attachment clears or discards where its use reads";
            if (u.access == Access::Read && x.store) return "an attachment stores where its use is a Read";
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
        for (const Attachment& x : a) {
            const UseDecl& u = g.uses[pd.firstUse + x.use];
            AttachmentView v;
            v.slot = enc.view(x.use);
            v.att = x;
            v.depth = (u.stages & kStageDepthTarget) != 0;
            v.poisonClear = rec->dev->opts_.poison && u.access == Access::Write && x.discard;
            v.poisonPattern = rec->dev->opts_.poisonPattern;
            po.attachments.push_back(v);
        }
    });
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

bool ListImpl::handOff(uint32_t pass) { return open(pass, PassKind::HandOff, "handOff"); }
bool ListImpl::timestamp(uint32_t pass) { return open(pass, PassKind::Timestamp, "timestamp"); }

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
    // The default total is a fraction of what the device reports: a half for frames, an eighth each for the rest.
    const uint64_t total = facts_.limits.memoryBudget ? facts_.limits.memoryBudget : (uint64_t(4) << 30);
    auto pick = [](uint64_t set, uint64_t dflt) { return set ? set : dflt; };
    resident_ = std::make_unique<BudgetImpl>(this, "resident", pick(o.budgets.resident, total / 8), nullptr);
    derived_ = std::make_unique<BudgetImpl>(this, "derived", pick(o.budgets.derived, total / 8), nullptr);
    frame_ = std::make_unique<BudgetImpl>(this, "frame", pick(o.budgets.frame, total / 2), nullptr);
    surface_ = std::make_unique<BudgetImpl>(this, "surface", pick(o.budgets.surface, total / 8), nullptr);
    m_.onRelease(&DeviceImpl::decideHook, this);
    window_.resize(completions::kWindow);
    failures_.resize(completions::kFailures);
    if (opts_.reclaimThread) reclaimer_ = std::thread([this] { reclaimLoop(); });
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
    for (auto& [k, a] : spare_) all.push_back({a});
    spare_.clear();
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

bool DeviceImpl::takeChunk(BudgetImpl* root, MemKind kind, uint64_t size, Allocation& out, Growth* need, bool loan,
                           needplan::Obstacle* stop) {
    uint64_t parts[4] = {};
    parts[size_t(kind)] = size;
    const needplan::Decision d = needplan::admission(parts, TakeView{this, root}, root->pool.held, root->limit(), loan, true);
    if (d.obstacle == needplan::Obstacle::Bound) {  // the caller waits for room; its owner's need drives the planner
        if (stop) *stop = needplan::Obstacle::Bound;
        return false;
    }
    if (takeStep(root, kind, size, d.step[size_t(kind)], out, need)) return true;
    if (stop && !(need && *need)) *stop = needplan::Obstacle::Device;
    return false;
}

bool DeviceImpl::takeStep(BudgetImpl* root, MemKind kind, uint64_t size, needplan::Step step, Allocation& out,
                          Growth* need) {
    FramePool& p = root->pool;
    FramePool::Chunk c;
    auto take = [&] {
        out = c.alloc;
        if (!c.fresh) ++p.reused;
        return true;
    };
    switch (step) {
        case needplan::Step::Exact:  // this call's own (made for this retry), else the idle one used most recently
            if (takeClaimed(root, kind, size, 0, c) || p.idle.takeExact(kind, size, c)) return take();
            break;
        case needplan::Step::Loan:  // at the bound: the smallest of its kind that holds it, this call's own first
            if (takeClaimed(root, kind, size, 0, c, true) || p.idle.takeAtLeast(kind, size, c)) return take();
            break;
        case needplan::Step::Fresh:
            if (need) {
                p.held += size;  // counted from now: no other growth takes the room while this one is made
                ++p.growing;
                *need = {root, kind, size};
                return false;
            }
            parkAt(ParkPoint::Growth);
            if (!alloc(kind, size, out)) return false;  // refused: pressure is marked
            p.held += size, ++p.chunks, ++p.made, p.textureMade += kind == MemKind::Textures;
            return true;
        case needplan::Step::None: break;
    }
    assert(false && "a step needplan::admission decided found nothing to take");
    return false;
}

bool DeviceImpl::makeChunk(Growth& g, uint64_t* made) {
    parkAt(ParkPoint::Growth);
    Allocation a;
    const bool ok = backend_->allocate(g.kind, g.size, a);
    if (ok) made_ += a.bytes;
    g.live = std::max(g.live, liveNow());
    parkAt(ParkPoint::Made);  // testing: its answer held before the lock is taken again
    {
        DeviceLock l(m_);
        FramePool& p = g.root->pool;
        --p.growing;
        if (!ok) {
            // The room it held in the pool comes back: decide() answers an admission told to wait beside it (its dry
            // run now fits), and not the grower, whose answer waits for the device (admit).
            p.held -= g.size;
            notePressure();
            m_.changed();
            return false;
        }
        // Made: its chunk is the grower's, whose retry takes it; no one else is answered by it (no change marked).
        a.kind = g.kind;
        ++p.chunks, ++p.made, p.textureMade += g.kind == MemKind::Textures;
        // The retry's, outside the idle set: no other call takes it and no reclaim step frees it (ClaimScope).
        if (!claim(g.root, a)) giveChunk(g.root, a, true);
        if (made) *made = a.id;
    }
    parkAt(ParkPoint::Claimed);  // testing: published, its retry not yet begun
    return true;
}

void DeviceImpl::giveChunk(BudgetImpl* root, const Allocation& a, bool fresh) {
    if (!a.id) return;
    m_.changed();  // idle memory under the root: the planner runs as the lock is let go (decide())
    root->pool.idle.push(a, fresh);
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

// Few sizes, so that the copies of a steady loop find theirs: powers of two from 64 KiB to 1 MiB, then the frame
// pool's eight sizes per doubling (at most 12.5% over).
uint64_t DeviceImpl::stagingClass(uint64_t bytes) {
    const uint64_t b = alignUp(std::max<uint64_t>(bytes, 1));
    if (b > framepool::kExactUpTo) return framepool::chunkSize(b);
    uint64_t c = uint64_t(64) << 10;
    while (c < b) c <<= 1;
    return c;
}

bool DeviceImpl::takeStaging(uint64_t size, Allocation& out) {
    auto it = spare_.find({int(MemKind::Staging), size});
    if (it == spare_.end()) return false;
    out = it->second;
    spare_.erase(it);
    stagingIdle_ -= size;
    ++stagingReused_;
    return true;
}

void DeviceImpl::giveStaging(const Allocation& a) {
    if (!a.id) return;
    spare_.emplace(std::make_pair(int(MemKind::Staging), a.bytes), a);
    stagingIdle_ += a.bytes;
    if (idleLocked()) reclaimCv_.notify_all();
}

// ---- Retiring and the reclaim step ----------------------------------------------------------------------------------

void DeviceImpl::retire(Retired r) {
    if (!r.alloc.id && !r.placed && r.entry == kNoTableIndex) return;
    // At an idle point an owner's drop is freed at once, but once its hold of the lock is released (a freeing driver call
    // runs under no lock of the layer's): deferred like a callback. A closing device runs nothing deferred, so its are
    // kept below and freed by the destructor.
    if (freesHere() && !m_.closing()) {
        ++freesInProgress_;  // counted as able to come back until it is published
        return m_.defer([this, r] {
            const std::vector<Retired> left = freeNow({r});
            DeviceLock l(m_);
            --freesInProgress_;
            m_.changed();  // no longer in progress (canComeBack)
            noteReleases();  // memory came back where the backend released it (its reclaim's parked removals too)
            if (left[0].after) return keepHeld(left[0]);
        });
    }
    if (r.alloc.id && !r.alloc.texture && r.alloc.kind == MemKind::Resident && r.entry == kNoTableIndex) {
        spare_.emplace(std::make_pair(int(MemKind::Resident), r.alloc.bytes), r.alloc);
    } else {
        retired_.push_back(r);
    }
    reclaimCv_.notify_all();
}

std::vector<DeviceImpl::Retired> DeviceImpl::freeNow(const std::vector<Retired>& rs) {
    RoleScope role_(Role::Reclaiming);
    std::vector<Retired> left = rs;  // each one's parts the backend still holds
    for (Retired& r : left) r.after = 0;  // asked again now: only this answer counts
    for (Retired& r : left)
        if (r.placed) {
            r.after = backend_->unplaceTexture(r.placed);
            if (!r.after) r.placed = 0;
        }
    for (Retired& r : left)
        if (r.entry != kNoTableIndex) backend_->releaseTableEntry(r.entry), r.entry = kNoTableIndex;
    for (Retired& r : left)
        if (r.alloc.id) {
            const Serial s = backend_->free(r.alloc);
            r.after = std::max(r.after, s);
            if (!s && !backend_->countsReleases()) backend_->releasedHere(r.alloc.bytes);
            if (!s) r.alloc = {};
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
    if (pressure_ || poolRetired_) return true;
    for (const Retired& r : retired_)
        if (takeable(r)) return true;
    uint64_t spare = 0;
    for (const auto& [k, a] : spare_) spare += a.bytes;
    if (spare > framepool::kFloorBytes) return true;
    for (const BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) {
        uint64_t idle = 0;
        idle += b->pool.idle.bytes();
        if (idle > framepool::kFloorBytes) return true;
    }
    return false;
}

static_assert(size_t(MemKind::Scratch) == size_t(FrameKind::Scratch) &&
                  size_t(MemKind::Stream) == size_t(FrameKind::Stream) &&
                  size_t(MemKind::Readback) == size_t(FrameKind::Readback) &&
                  size_t(MemKind::Textures) == size_t(FrameKind::Textures) && kFrameKinds == 4,
              "a frame pool's chunk's MemKind indexes Reclaimed::frameBytes");

Reclaimed DeviceImpl::reclaimStep(bool idle) {
    RoleScope role_(Role::Reclaiming);
    Reclaimed out;
    out.allowed = true;
    std::vector<Retired> todo;
    // Where each entry of `todo` came from, for what it counts as (gpu.h, Reclaimed): a frame pool's chunk
    // (Retired::pool) and idle staging (Retired::staging) count as themselves wherever they came from; a kept range as
    // kept; the rest of the retire list as retired.
    enum class From : uint8_t { Retired, Kept };
    std::vector<From> from;
    bool pressureStep = false;
    Deferred d;
    {
        DeviceLock l(m_);
        const bool pressure = std::exchange(pressure_, false);  // the device's: every pool's, spent by this step
        idle = idle && idleLocked();
        poolRetired_ = false;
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
            todo.push_back(r), from.push_back(From::Retired);
        }
        retired_.swap(stay);
        // Idle chunks: every one under the device's pressure, at an idle point those beyond the floor (the most
        // recently used stay). Nothing is protected for a need (gpu.h, "Release", "Needs").
        for (BudgetImpl* b : {resident_.get(), derived_.get(), frame_.get(), surface_.get()}) {
            FramePool& p = b->pool;
            if (!pressure && !idle) continue;
            uint64_t kept = 0;
            for (const FramePool::Chunk& c : p.idle.takeAll()) {  // the most recent first
                const Allocation a = c.alloc;
                if (!pressure && kept + a.bytes <= framepool::kFloorBytes) {
                    kept += a.bytes;
                    p.idle.restore(c);
                    continue;
                }
                retireImagesOf(a.id, todo);
                from.resize(todo.size(), From::Kept);  // its kept images (no memory of their own)
                Retired chunk{a};
                chunk.pool = b;  // counted in the pool until it is freed (below)
                chunk.pressed = pressure;
                p.retiring += a.bytes;
                todo.push_back(chunk), from.push_back(From::Retired);
            }
        }
        // Idle staging and kept ranges: freed under the device's pressure, else trimmed to the floor at an idle point
        // (a root's mark is no reason: they are no pool's, and freeing them lifts no bound).
        if (pressure || idle) {
            uint64_t kept = 0;
            for (auto it = spare_.begin(); it != spare_.end();) {
                const Allocation a = it->second;
                if (!pressure && kept + a.bytes <= framepool::kFloorBytes) {
                    kept += a.bytes;
                    ++it;
                    continue;
                }
                Retired x{a};
                x.pressed = pressure;
                if (a.kind == MemKind::Staging) stagingIdle_ -= a.bytes, x.staging = true;  // held until it is freed
                it = spare_.erase(it);
                todo.push_back(x), from.push_back(From::Kept);
            }
        }
        // A pressure step is one that starts a qualifying free (a driving need's, a lowered limit's, the device's mark):
        // an entry asked again (Retired::after set) is an acknowledgement, another call's (gpu.h, Reclaimed).
        for (const Retired& r : todo) pressureStep |= r.pressed && r.after == 0;
        if (!todo.empty()) ++freesInProgress_;
    }
    // Images before the chunks they sit in, entries, then memory (freeNow's order), outside the lock.
    std::vector<Retired> left;
    if (!todo.empty()) left = freeNow(todo);
    parkAt(ParkPoint::Freed);  // testing: its frees made, the lock not yet taken again
    {
        DeviceLock l(m_);
        if (!todo.empty()) --freesInProgress_, m_.changed();
        // Only what was freed counts and makes room: what the backend still holds goes back on the retire list, and a
        // pool's chunk (an idle staging buffer) stays counted in its pool until it is freed. What this call counts is
        // only what it started freeing (gpu.h, Reclaimed): an entry asked before (Retired::after set when it was taken)
        // is another call's, acknowledged here and counted by no figure; one the backend holds after this call's first
        // ask is deferred (a frame pool's chunk, by kind).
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
                p.held -= r.alloc.bytes, --p.chunks, ++p.freed, p.textureFreed += r.alloc.kind == MemKind::Textures;
                p.retiring -= std::min(p.retiring, r.alloc.bytes);
            }
            if (r.staging) stagingHeld_ -= r.alloc.bytes;
            if (!started) continue;
            if (r.pool) out.frameBytes[size_t(r.alloc.kind)] += bytes, ++out.frameChunks;
            else if (r.staging) out.stagingBytes += bytes;
            else if (from[i] == From::Kept) out.keptBytes += bytes;
            else out.retiredBytes += bytes;
        }
        (pressureStep ? pressureFrees_ : idleFrees_) += freed;
        ++reclaimRuns_;
        if (idle) idleStepDone_ = true;
        // Device memory came back where the backend released it; a pool's held count fell (decide() answers both).
        if (freed) m_.changed();
        noteReleases();
    }
    runAll(d);
    out.pressure = pressureStep;
    return out;
}

void DeviceImpl::reclaimLoop() {
    DeviceUniqueLock l(m_);
    while (!stopping_) {
        // A held free that is due runs now, idle or not; a root's held mark only when something under it is idle (a
        // mark with nothing to free runs no step: the chunk that goes idle under it wakes this thread).
        if (pressure_ || dueHeldLocked() || poolRetired_) {
            const bool idle = idleLocked();
            l.unlock();
            l.runTaken();
            reclaimStep(idle);
            l.lock();
            continue;
        }
        if (idleLocked() && (!idleStepDone_ || reclaimWorkLocked())) {
            const auto due = idleSince_ + std::chrono::milliseconds(opts_.reclaimIdleMs);
            if (std::chrono::steady_clock::now() >= due) {
                l.unlock();
                l.runTaken();
                reclaimStep(true);
                l.lock();
                continue;
            }
            l.waitUntil(reclaimCv_, due);
            continue;
        }
        l.waitOn(reclaimCv_);
    }
}

ReclaimStats DeviceImpl::reclaimStats() const {
    DeviceLock l(m_);
    ReclaimStats st;
    st.runs = reclaimRuns_, st.pressureFrees = pressureFrees_, st.idleFrees = idleFrees_;
    st.retired = retired_.size(), st.keptImages = keptCount_;
    st.stagingBytes = stagingHeld_, st.stagingIdleBytes = stagingIdle_;
    st.stagingMade = stagingMade_, st.stagingReused = stagingReused_;
    st.framesInFlight = framesInFlight_;
    return st;
}

Reclaimed DeviceImpl::reclaim() {
    if (framePath(role())) {
        raise(layerIncident(LayerRule::Reclaim,
                            "Device::reclaim called on a thread that is recording, committing, submitting or delivering"));
        return {};
    }
    bool idle;
    {
        DeviceLock l(m_);
        idle = idleLocked();
    }
    return reclaimStep(idle);
}

FramePoolStats DeviceImpl::framePool() const {
    DeviceLock l(m_);
    const FramePool& p = frame_->pool;
    FramePoolStats st;
    st.chunks = p.chunks, st.bytes = p.held, st.made = p.made, st.freed = p.freed, st.reused = p.reused;
    st.textureMade = p.textureMade, st.textureFreed = p.textureFreed;
    st.limit = frame_->limit();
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

Reservation DeviceImpl::need(const PassGraph& g) {
    Reservation r = needOf(g, class_);
    r.textures = 0;
    for (const SlotDecl& sd : g.slots) {
        if (sd.own != Ownership::FrameLocal || sd.carried || sd.kind != SlotKind::Texture) continue;
        if ((sd.texture.usage & kTexTransient) && class_ == DeviceClass::AppleTile) continue;
        const TextureFootprint fp = backend_->footprint(sd.texture);
        // At least its bytes, so need >= needOf part by part (no API promises a driver's size is at least the texels').
        // Placed at its alignment: at most align - 1 bytes before it stay free in the arena.
        r.textures += alignUp(std::max(fp.bytes, textureBytes(sd.texture))) + (std::max<uint64_t>(fp.align, kAlign) - kAlign);
    }
    return r;
}

Admission DeviceImpl::admit(Budget& budget, const Reservation& r, NeedHandle presented) {
    RoleScope role_(Role::Admitting);
    BudgetImpl* b = ours(budget);
    // The owner's open need, presented by its retry (gpu.h, NeedHandle): this admission's to restate or consume.
    std::shared_ptr<NeedRec> rec = std::move(NeedAccess::rec(presented));
    if (!b || (rec && rec->budget != b)) {
        Admission out;
        out.never = true;
        out.what = !b ? foreign(budget)
                      : "a need presented to an admission on budget '" + budget.name() +
                            "' is another budget's (a defect of its owner's: a need is presented only where it was "
                            "refused)";
        NeedAccess::rec(out.need) = std::move(rec);  // given back as it was
        return out;
    }
    inst.admissions.fetch_add(1, std::memory_order_relaxed);
    // Served, the presented need is consumed (dropped here: it closes); refused, a wait or never, it comes back in the
    // answer, restated when the pool's bound or the device refused (admitOnce, or the device's refusal below). A handle
    // that comes back is always an open need: dropping it is its owner's.
    auto counted = [&](Admission a, bool) {
        if (!a.frame && !a.never) inst.admissionsWaited.fetch_add(1, std::memory_order_relaxed);
        if (!a.frame && rec) NeedAccess::rec(a.need) = std::move(rec);
        return a;
    };
    std::vector<OwnChunk> mine;
    ClaimScope claims(this);  // what it makes for its retries is its own until it returns
    for (int attempt = 0;; ++attempt) {
        Growth need;
        bool stated = false;
        Admission out = admitOnce(b, r, attempt < kGrowthRetries ? &need : nullptr, &mine, &rec, &stated);
        if (!need) {
            // A chunk it made for itself that its retry left unused (stopped at a busy surface, a growth or its
            // budget) is idle room: decide() answers whoever waits for it (D11).
            if (!out.frame && !mine.empty()) {
                DeviceLock l(m_);
                m_.changed();
            }
            return counted(std::move(out), stated);
        }
        uint64_t made = 0;
        if (makeChunk(need, &made)) {
            mine.push_back({need.kind, need.size, made});
        } else {
            DeviceLock l(m_);
            size_t entries = 0;
            const uint64_t own = rollBackOwn(b->root(), mine, &entries);
            // What it made for itself goes back at once (rollBackOwn), a rollback: no room for it or anyone else.
            // Room that came back while the chunk was asked for outside the lock (the epoch moved since admitOnce) is
            // no reason to answer never; and the wait's record is answered against the state now (registerWaiter), so
            // that room is not missed either.
            const uint64_t since = out.roomEpoch >> kTicketBits;
            out = {};
            out.what = std::string("the device refused ") + std::to_string(need.size) + " bytes of " +
                       memKindName(need.kind);
            out.never = b->epochLocked() == since && !canComeBack(b, true, entries);
            // A retry that carries a need restates it in place (M5), never included; an initial device refusal opens
            // none.
            if (rec) stateAdmission(b, r, rec);
            if (!out.never) {
                Need n = admissionNeed(r, Why::Device, {need.live, need.credits}, own);
                n.rec = rec;
                n.loan = !r.noLoan;
                out.roomEpoch = ticket(b, std::move(n));
            } else {
                out.roomEpoch = b->epochLocked() << kTicketBits;
            }
            return counted(std::move(out), true);
        }
    }
}

uint64_t DeviceImpl::rollBackOwn(BudgetImpl* root, std::vector<OwnChunk>& mine, size_t* entries) {
    FramePool& p = root->pool;
    uint64_t bytes = 0;
    size_t n = 0;
    for (const OwnChunk& o : mine) {  // its own, made for this admission: a rollback, so no need's (not pressed)
        FramePool::Chunk c;
        // Its own, still claimed (outside the idle set); else published idle and taken by another since.
        if (!takeClaimed(root, o.kind, o.size, o.id, c) && !p.idle.takeId(o.kind, o.size, o.id, c)) continue;
        // To the retire list, counted in its pool until the reclaim step frees it: no room that comes back for it
        // (counted out of its canComeBack and of its wait's live bytes), but for another.
        bytes += c.alloc.bytes, ++n;
        Retired x{c.alloc};
        x.pool = root;
        p.retiring += c.alloc.bytes;
        retired_.push_back(x);
        poolRetired_ = true;
    }
    if (!mine.empty()) reclaimCv_.notify_all();
    mine.clear();
    if (entries) *entries = n;
    return bytes;
}

// Whether memory under `b`'s root can come back (a frame's, or what the reclaim step can free): a refusal by the
// device then is a wait, not a refusal for good.
bool DeviceImpl::canComeBack(BudgetImpl* b, bool device, size_t own) const {
    if (b->root()->usedLocked() != 0 || b->root()->pool.growing || !spare_.empty() || freesInProgress_) return true;
    // The device's memory another root holds comes back to the device as its frames finish and its owners release
    // (D13): the reclaim step then frees it, under the pressure the waiter keeps marked (admissionAnswer).
    if (device)
        for (const BudgetImpl* x : {resident_.get(), derived_.get(), frame_.get(), surface_.get()})
            if (x->usedLocked() != 0 || x->pool.growing) return true;
    // What the reclaim step can free, and what the backend still holds until a submission ends.
    if (retired_.size() > own) return true;
    for (const BudgetImpl* x : {resident_.get(), derived_.get(), frame_.get(), surface_.get()})
        if (!x->pool.idle.empty() || !x->pool.claimed.empty()) return true;
    return false;
}

DeviceImpl::Need DeviceImpl::admissionNeed(const Reservation& r, Why why, const Sample& at, uint64_t own) const {
    Need n;
    n.credits = at.credits;
    n.why = why;
    n.admission = true;
    charges::frame(r, n.parts);
    for (const auto& sf : r.surfaces)
        if (sf) n.surfaces.push_back(std::static_pointer_cast<SurfaceImpl>(sf));
    const uint64_t live = std::max(at.live, liveNow());  // as creationTicket: raised to now, under the lock; the ratchet
    n.device = live > own ? live - own : 0;
    return n;
}

Admission DeviceImpl::admitOnce(BudgetImpl* b, const Reservation& r, Growth* need, std::vector<OwnChunk>* mine,
                                std::shared_ptr<NeedRec>* rec, bool* stated) {
    DeviceLock l(m_);
    Admission out;
    out.roomEpoch = b->epochLocked() << kTicketBits;
    Sample at = sampleLocked(b);
    uint64_t own = 0;  // what it made itself and gave back (rollBackOwn), counted out of a device wait
    // Each kind is one chunk of the frame pool, of the part's size class, which the budget charges (core.h, charges).
    uint64_t parts[4];
    const uint64_t total = charges::frame(r, parts);
    // A wait states the owner's need (gpu.h, "Release", "Needs"), opened or restated in place: every chunk the request
    // asks of the pool, whatever the wait's cause (a budget's or a growth's wait is the pool's next, once that clears;
    // the planner lets an ineligible need drive nothing). An initial device refusal opens none; one of a retry that
    // carries a need restates it (a handle that comes back is always an open need).
    auto wait = [&](Why why) {
        if (rec && (why != Why::Device || *rec)) {
            stateAdmission(b, r, *rec);
            if (stated) *stated = true;
        }
        Need n = admissionNeed(r, why, at, own);
        if (rec) n.rec = *rec;
        n.loan = !r.noLoan;
        out.roomEpoch = ticket(b, std::move(n));
        return std::move(out);
    };
    if (!b->everFits(total)) {
        out.never = true;
        out.what = "a reservation of " + std::to_string(total) + " bytes is larger than budget '" + b->name() +
                   "' could ever hold";
        return out;
    }
    for (size_t i = 0; i < r.surfaces.size(); ++i) {
        if (!r.surfaces[i]) {  // nothing would ever free it: refused for good, by name
            out.never = true;
            out.what = "the reservation names a null surface (surface " + std::to_string(i) + ")";
            return out;
        }
        if (std::static_pointer_cast<SurfaceImpl>(r.surfaces[i])->dev_ != this) {  // its state is under its device's lock
            out.never = true;
            out.what = "surface '" + std::static_pointer_cast<SurfaceImpl>(r.surfaces[i])->label_ + "' is another device's";
            return out;
        }
        for (size_t j = 0; j < i; ++j)
            if (r.surfaces[j] == r.surfaces[i]) {
                out.never = true;
                out.what = "the reservation names one surface twice";
                return out;
            }
    }
    // Only once the whole list is this device's, each once (a wait's record names every surface, which decide() reads
    // under this device's lock): a busy one is a wait.
    for (const auto& sf : r.surfaces)
        if (std::static_pointer_cast<SurfaceImpl>(sf)->state_ != SurfaceState::Free) return wait(Why::Surface);
    bool growthWaits = false;  // growths first
    forWaiting([&](FrameImpl* w) { growthWaits |= w->budget_->sharesChain(b); });
    if (growthWaits) return wait(Why::Growth);
    if (!b->fits(total)) return wait(Why::Budget);
    auto f = std::make_shared<FrameImpl>(this, b, ++frameSeq_);
    const MemKind kinds[4] = {MemKind::Scratch, MemKind::Stream, MemKind::Readback, MemKind::Textures};
    // The pool's half: needplan::admission decides each part's step and the first obstacle (the dry answer's own).
    const needplan::Decision dec =
        needplan::admission(parts, TakeView{this, b->root()}, b->root()->pool.held, b->root()->limit(), !r.noLoan, true);
    for (int k = 0; k < 4; ++k) {
        if (!parts[k]) continue;
        Arena a;
        const bool bound = dec.obstacle == needplan::Obstacle::Bound && dec.at == k;
        if (bound || !takeStep(b->root(), kinds[k], parts[k], dec.step[k], a.alloc, need)) {
            // What it took goes back idle: for the retry when the chunk is made outside the lock; else the admission
            // waits (the device refused, or the pool is at its bound with no idle chunk that serves).
            // A chunk it took for a kind before this one stays the call's for that retry (ClaimScope), on every path.
            const bool retry = !bound && need && *need;
            for (Arena& x : f->arenas)
                if (!(retry && claim(b->root(), x.alloc))) giveChunk(b->root(), x.alloc, retry);
            f->arenas.clear();
            if (retry) {
                need->credits = at.credits, need->live = at.live;  // what a refusal of it waits from (admit)
                return out;
            }
            out.what = bound ? std::string("the frame pool is at its bound (") + std::to_string(b->root()->limit()) +
                                   " bytes) with no idle chunk of " + memKindName(kinds[k]) + " that holds " +
                                   std::to_string(parts[k]) + " bytes: the reclaim step frees idle chunks"
                             : std::string("the device refused ") + std::to_string(parts[k]) + " bytes of " +
                                   memKindName(kinds[k]);
            // Refused by the device: what it made itself goes back (rollBackOwn). A wait when memory under this
            // budget's root may come back; never when nothing could then answer it.
            if (!bound) at.live = std::max(at.live, liveNow());  // its chunk refused under the lock just now
            size_t entries = 0;
            if (!bound && mine) own = rollBackOwn(b->root(), *mine, &entries);
            out.never = !canComeBack(b, !bound, entries);
            if (!out.never) return wait(bound ? Why::Bound : Why::Device);
            if (rec && *rec) {  // refused for good, a presented need comes back restated: still open
                stateAdmission(b, r, *rec);
                if (stated) *stated = true;
            }
            return out;
        }
        a.free[0] = a.alloc.bytes;  // a larger idle chunk served at the bound: the frame may use all of it
        a.charge = parts[k];
        f->arenas.push_back(std::move(a));
    }
    b->charge(total);
    f->reserve(total);
    f->physical_ = total;
    for (auto& s : r.surfaces) {
        auto si = std::static_pointer_cast<SurfaceImpl>(s);
        si->state_ = SurfaceState::Held;
        si->frame = f.get();
        f->surfaces.push_back(si);
    }
    f->inFlight = true;
    ++framesInFlight_;
    out.frame = f;
    return out;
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
        p.kind = sd.memory == Memory::Readback ? MemKind::Readback : MemKind::Scratch;
        p.bytes = sd.bytes, p.align = kAlign;
    }
    return p;
}

std::vector<Place> DeviceImpl::placesOf(const PassGraph& g) {
    std::vector<Place> out;
    for (const SlotDecl& sd : g.slots)
        if (placed(sd)) out.push_back(placeOf(sd));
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
    ClaimScope claims(this);
    for (int attempt = 0;; ++attempt) {
        Growth need;
        auto r = recordOnce(frameIn, graph, bindings, labels, attempt < kGrowthRetries ? &need : nullptr);
        if (!need) return r;
        // A refused chunk: the retry asks under the lock, where the refusal is reported against the slot.
        if (!makeChunk(need)) attempt = kGrowthRetries - 1;
    }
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

std::shared_ptr<Recording> DeviceImpl::recordOnce(const std::shared_ptr<Frame>& frameIn, const PassGraph& graph,
                                                  const Bindings& bindings, const GraphLabels& labels, Growth* need) {
    Deferred d;
    auto r = std::make_shared<RecordingImpl>();
    {
        DeviceLock l(m_);
        r->dev = this;
        ++recordingsAlive_;
        r->id_ = ++recordingIds_;
        r->frame = std::static_pointer_cast<FrameImpl>(frameIn);
        r->graph = std::make_shared<const PassGraph>(graph);
        r->labels = labels;
        r->derived = Memo::process().get(graph, api_);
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
        } else {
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
                        const bool same = c.kind == sd.kind && (sd.kind == SlotKind::Bytes ? c.bytes == sd.bytes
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
                    if (pl.kind != sd.kind || (sd.kind == SlotKind::Bytes ? pl.bytes != sd.bytes : !sameTexture(pl.texture, sd.texture))) {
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
            // Carried slots: kept by the frame's previous recording, at the same size, from a writer not gone bad.
            for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s) {
                const SlotDecl& sd = g.slots[s];
                if (sd.own != Ownership::FrameLocal || !sd.carried) continue;
                auto it = fr.kept.find(sd.key);
                const uint64_t size = sd.kind == SlotKind::Bytes ? sd.bytes : textureBytes(sd.texture);
                if (it == fr.kept.end() || it->second.bytes != size)
                    why = "carried slot " + r->slotName(s) + ": key " + std::to_string(sd.key) +
                          (it == fr.kept.end() ? " is not kept by the frame's previous recording" : " was kept at another size");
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
                std::vector<Block*> taken;
                RefusalKind memoryRefused = RefusalKind::None;  // Placement or Physical, when a slot's memory is
                for (uint32_t s = 0; s < g.slots.size() && why.empty(); ++s) {
                    const SlotDecl& sd = g.slots[s];
                    if (sd.own != Ownership::FrameLocal) continue;
                    SlotBind& sb = r->slots[s];
                    if (sd.kind == SlotKind::Bytes && sd.memory == Memory::Stream) {
                        auto it = fr.streams.find(sd.key);
                        if (it != fr.streams.end() && it->second->bytes >= sd.bytes) sb.block = it->second;
                        else r->setPending(s, true);
                    } else if (sd.carried) {
                        sb.block = fr.kept[sd.key].block;
                    } else {
                        const Place pl = placeOf(sd);
                        std::string w;
                        AllocFail fail = AllocFail::None;
                        sb.block = fr.allocBlock(pl.kind, pl.bytes, w, pl.align, need, &fail);
                        if (!sb.block && need && *need) break;  // made outside the lock: the recording is retried
                        if (!sb.block) {
                            why = "slot " + r->slotName(s) + ": " + w + " (budget '" + fr.budget_->name() + "')";
                            // At the pool's bound: the refused recording owns the need, open while it is held.
                            if (fail == AllocFail::Bound)
                                r->need_ = chunkNeed(fr.budget_, fr.boundKind_, fr.boundBytes_, nullptr);
                            memoryRefused =
                                fail == AllocFail::Reservation ? RefusalKind::Placement : RefusalKind::Physical;
                            break;
                        }
                        taken.push_back(sb.block);
                        if (sd.kind == SlotKind::Texture) {
                            Allocation arena;
                            if (sb.block->arena >= 0) arena = fr.arenas[size_t(sb.block->arena)].alloc;
                            sb.block->desc = sd.texture;
                            // A kept image of this place and description, told its contents are dead; else a new one
                            // (a shape the device has not served).
                            sb.block->texture = takeImage(arena.id, sb.block->offset, sd.texture);
                            if (sb.block->texture) backend_->reuseTexture(sb.block->texture);
                            else sb.block->texture = backend_->placeTexture(arena, sb.block->offset, sd.texture);
                            if (!sb.block->texture) {
                                why = "slot " + r->slotName(s) + ": the device refused its texture (budget '" +
                                      fr.budget_->name() + "'): physical memory, which no growth answers";
                                memoryRefused = RefusalKind::Physical;
                                break;
                            }
                        }
                    }
                    if (sb.block) {
                        fr.hold(sb.block);
                        sb.memId = sb.block->memId, sb.buffer = sb.block->buffer, sb.address = sb.block->address;
                        sb.cpu = sb.block->cpu, sb.offset = sb.block->offset, sb.texture = sb.block->texture;
                    }
                }
                if (need && *need) {
                    // Undone without a trace: the retry is a recording of its own. Nothing it binds outlives the lock
                    // (its destructor runs without one): a product's memory is copied and dropped only under the
                    // device's lock, which resize's holder count relies on. Products are bound below this point, so
                    // the resets only keep that true if the order changes.
                    for (SlotBind& sb : r->slots) {
                        if (sb.block) fr.unhold(sb.block), sb.block = nullptr;
                        sb.mem.reset(), sb.product.reset(), sb.surface.reset();
                    }
                    forgetLive(*r);
                    --recordingsAlive_;  // never a recording: its destructor finds no device
                    r->dev = nullptr;
                    return nullptr;
                }
                if (!why.empty()) {
                    for (SlotBind& sb : r->slots)
                        if (sb.block) fr.unhold(sb.block), sb.block = nullptr;
                    // The backstop's refusal names the graph's shortfall now, with what it placed given back, so that
                    // one grow by it (either form) converges; a physical one carries none. Only on a placement
                    // refusal: no record runs the dry run.
                    if (memoryRefused == RefusalKind::Placement) {
                        r->refusalShortfall_ = fr.shortfallOf(placesOf(g));
                        why += "; the graph's shortfall is " + std::to_string(r->refusalShortfall_) +
                               " bytes (Frame::grow(graph))";
                    }
                    r->refusalKind_ = memoryRefused;
                    r->state_ = RecordingState::Refused;
                    r->refusal_ = why;
                    r->maybeDone(d);
                } else {
                    // Committed: products, surfaces, seeds, the frame's kept slots.
                    auto conservative = Obligations{kStageCompute | kStageVertex | kStageFragment | kStageColorTarget |
                                                        kStageDepthTarget | kStageCopy | kStageTile,
                                                    kAccWrites, 0, false, false};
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
                        if (sd.own == Ownership::SharedDerived) {
                            const SlotBinding& b = bindings.slots[s];
                            auto p = std::static_pointer_cast<ProductImpl>(b.product);
                            sb.product = p, sb.component = b.component, sb.mem = p->mem[b.component];
                            const Allocation& pa = sb.mem->a;
                            sb.memId = p->memIds[b.component], sb.buffer = pa.buffer, sb.address = pa.address;
                            sb.cpu = pa.cpu, sb.texture = pa.texture;
                            Seed& seed = r->seeds[s];
                            seed.product = true;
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
                            if (opts_.poison && sb.cpu) {
                                const uint32_t pat = opts_.poisonPattern;
                                for (uint64_t i = 0; i + 4 <= sf->allocs[b.plane].bytes; i += 4) std::memcpy(sb.cpu + i, &pat, 4);
                            }
                        } else if (sd.carried) {
                            const Kept& k = fr.kept[sd.key];
                            sb.carriedFrom = k.lastWriter;
                            // Only a graph that overwrites it waits for the readers: a reading one passes them on.
                            if (dv.slots[s].lastWriteSegment >= 0)
                                for (const SegRef& x : k.readers)
                                    if (x.pending()) sb.carriedReaders.push_back(x);
                            Seed& seed = r->seeds[s];
                            seed.obligations = k.obligations;
                            seed.writerSeen = !k.lastWriter ||
                                              k.lastWriter.verdict() != Verdict::Pending;
                        } else if (opts_.poison && sb.cpu && !(sd.kind == SlotKind::Bytes && sd.memory == Memory::Stream)) {
                            const uint32_t pat = opts_.poisonPattern;
                            for (uint64_t i = 0; i + 4 <= sb.block->bytes; i += 4) std::memcpy(sb.cpu + i, &pat, 4);
                        }
                    }
                    // The frame's kept slots are now this graph's.
                    std::map<uint32_t, Kept> kept;
                    for (uint32_t s = 0; s < g.slots.size(); ++s) {
                        const SlotDecl& sd = g.slots[s];
                        if (sd.own != Ownership::FrameLocal || !sd.kept) continue;
                        Kept k;
                        k.block = r->slots[s].block;
                        fr.hold(k.block);
                        k.bytes = sd.kind == SlotKind::Bytes ? sd.bytes : textureBytes(sd.texture);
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
    for (Upload& u : queuedUploads_) {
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
    if (rec.queue == 0) lowerUploadBatch(rec.head, api_, opts_.sync, opts_.mutation);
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
            x.store != y.store || x.clearDepth != y.clearDepth || !std::equal(x.clear, x.clear + 4, y.clear))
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
                    rec->waits.push_back({lastTransfer_, kStagesAll});  // everything after it may read the copy
                waitedTransfer_ = lastTransfer_;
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
                }
                sr.recording = r->id_, sr.frame = r->frame ? r->frame->seq_ : 0, sr.segment = seg, sr.graph = r->graph;
                for (const SlotBind& sb : r->slots) sr.slotPlace.push_back({sb.buffer, sb.offset});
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
                    if (!std::binary_search(f.segments.begin(), f.segments.end(), seg)) continue;
                    const SlotDecl& sd = g.slots[sl];
                    SlotBind& sb = r->slots[sl];
                    if (sd.own == Ownership::SharedDerived && !sd.produced) {
                        if (sb.producedBy) st.reads.push_back(sb.producedBy);
                        if (st.empty) continue;  // it reads nothing on the device
                        uint32_t stages = 0;
                        for (uint32_t p = 0; p < g.passes.size(); ++p)
                            if (r->derived->segmentOfList[r->derived->listOfPass[p]] == seg)
                                for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i)
                                    if (g.uses[i].slot == sl) stages |= g.uses[i].stages;
                        sb.product->readerStages[sb.component] |= stages;
                    }
                    // A producer's own reads count too: a later production (a retry, at once) overwrites the memory
                    // while they may still run.
                    if (sd.own == Ownership::SharedDerived && sd.produced && sb.product && !st.empty) {
                        uint32_t stages = 0;
                        for (uint32_t p = 0; p < g.passes.size(); ++p)
                            if (r->derived->segmentOfList[r->derived->listOfPass[p]] == seg)
                                for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i)
                                    if (g.uses[i].slot == sl && g.uses[i].access != Access::Write)
                                        stages |= g.uses[i].stages;
                        sb.product->readerStages[sb.component] |= stages;
                    }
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
                                rec->timestamps[p] = backend_->timestamp(serial, p), rec->timestampSerial[p] = serial;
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

// Reserved under the lock, made outside it, published under it (the threading model); nothing sees the range before it
// is returned. A kept range of the size (the steady loop's) is taken under the lock, with no driver call.
std::shared_ptr<ResidentRange> DeviceImpl::allocate(Budget& budget, uint64_t bytes, std::string label) {
    const uint64_t size = alignUp(bytes);
    BudgetImpl* b = nullptr;
    std::shared_ptr<RangeImpl> r;
    Sample at;
    {
        DeviceLock l(m_);
        b = ours(budget);
        r = std::make_shared<RangeImpl>(this, b ? b : resident_.get(), bytes, std::move(label), false);
        if (!b) {
            r->state_ = RangeState::Refused;
            r->refusal_ = foreign(budget);
            return r;
        }
        if (bytes == 0) {  // the budget would charge nothing for the device's smallest allocation
            r->state_ = RangeState::Refused;
            r->refusal_ = "range '" + r->label_ + "' has no bytes";
            return r;
        }
        if (!b->fits(size)) {
            r->state_ = RangeState::Refused;
            r->refusal_ = "refused by budget '" + b->name() + "' (" + std::to_string(b->room()) + " bytes free, " +
                          std::to_string(size) + " asked)";
            r->ticket_ = creationTicket(b, size, Why::Budget, sampleLocked(b));
            return r;
        }
        b->charge(size);  // a reservation: made outside the lock, then kept or rolled back
        r->charged = size;
        if (takeSpare(MemKind::Resident, bytes, r->alloc)) return r;
        at = sampleLocked(b);
    }
    Allocation a;
    const bool ok = create(MemKind::Resident, SlotKind::Bytes, bytes, {}, a, at);
    DeviceLock l(m_);
    if (ok) {
        r->alloc = a;
    } else {
        notePressure();
        b->creditQuiet(size);  // a rollback: no return to the caller, decide() answers whoever its bytes refused
        r->charged = 0;
        r->state_ = RangeState::Refused;
        r->refusal_ = "refused by the device";
        r->ticket_ = creationTicket(b, size, Why::Device, at);
    }
    return r;
}

// As allocate: reserved, made (the texture and its table entry) with no lock held, published.
std::shared_ptr<ResidentRange> DeviceImpl::allocateTexture(Budget& budget, const TextureDesc& t, std::string label) {
    const uint64_t bytes = textureBytes(t), size = alignUp(bytes);
    BudgetImpl* b = nullptr;
    std::shared_ptr<RangeImpl> r;
    Sample at;
    {
        DeviceLock l(m_);
        b = ours(budget);
        r = std::make_shared<RangeImpl>(this, b ? b : resident_.get(), bytes, std::move(label), true);
        r->desc_ = t;
        if (!b) {
            r->state_ = RangeState::Refused;
            r->refusal_ = foreign(budget);
            return r;
        }
        if (bytes == 0) {  // a texture of no texels: the budget would charge nothing for what the device allocates
            r->state_ = RangeState::Refused;
            r->refusal_ = "texture '" + r->label_ + "' has no bytes";
            return r;
        }
        if (!b->fits(size)) {
            r->state_ = RangeState::Refused;
            r->refusal_ = "refused by budget '" + b->name() + "' (" + std::to_string(b->room()) + " bytes free, " +
                          std::to_string(size) + " asked)";
            r->ticket_ = creationTicket(b, size, Why::Budget, sampleLocked(b));
            return r;
        }
        b->charge(size);  // a reservation: made outside the lock, then kept or rolled back
        r->charged = size;
        at = sampleLocked(b);
    }
    Allocation a;
    (void)takeRefusal();  // none left from an earlier call on this thread
    const bool made = create(MemKind::Resident, SlotKind::Texture, bytes, t, a, at);
    const TableIndex index = made ? backend_->tableEntry(a) : kNoTableIndex;
    const std::string why = made ? std::string() : takeRefusal();
    DeviceLock l(m_);
    if (made && index != kNoTableIndex) {
        r->alloc = a;
        r->index_ = index;
    } else {
        // A texture with no table entry (the table full) has no name long-lived data could hold: refused like one the
        // device did not make, its memory freed (named by nothing yet: at once, outside the lock, or at the reclaim
        // step), and the reclaim step asked to run, as the entries it frees are what a later texture needs.
        if (made) rollBack(a);
        notePressure();
        b->creditQuiet(size);  // a rollback (allocate)
        r->charged = 0;
        r->state_ = RangeState::Refused;
        r->refusal_ = made          ? "texture '" + r->label_ + "' refused: the device's resource table is full"
                      : why.empty() ? std::string("refused by the device")
                                    : "refused by the device: " + why;
        // What it made itself is freed, and counted out of its wait (R1).
        r->ticket_ = creationTicket(b, size, Why::Device, at, made ? a.bytes : 0);
    }
    return r;
}

std::unique_ptr<Staged> DeviceImpl::stage(const std::shared_ptr<ResidentRange>& range) {
    RoleScope role_(Role::Committing);
    auto r = std::static_pointer_cast<RangeImpl>(range);
    auto s = std::make_unique<StagedImpl>(this, r);
    uint64_t size = 0;
    Sample at;
    {
        DeviceLock l(m_);
        // Another device's range: nothing to stage (its commit returns false), and no memory of this device's.
        if (!r || r->dev_ != this || r->state_ != RangeState::Allocated) return s;
        // The budget counts the copy's bytes; the pool's memory is of a few sizes (stagingClass), its rounding no budget's.
        size = stagingClass(r->bytes_);
        const uint64_t charge = charges::staging(r->bytes_);
        if (!resident_->fits(charge)) {  // refused: no bytes, and the range stays Allocated
            s->ticket_ = creationTicket(resident_.get(), charge, Why::Budget, sampleLocked(resident_.get()));
            return s;
        }
        resident_->charge(charge);  // a reservation: made outside the lock, then kept or rolled back
        s->charged = charge;
        if (takeStaging(size, s->alloc)) return s;  // from the staging pool
        at = sampleLocked(resident_.get());
    }
    // A size the pool has none of idle: made outside the lock, and the pool's from now.
    Allocation a;
    const bool ok = backend_->allocate(MemKind::Staging, size, a);
    if (ok) made_ += a.bytes;
    at.live = std::max(at.live, liveNow());
    parkAt(ParkPoint::Made);  // testing: its answer held before the lock is taken again
    Deferred d;
    {
        DeviceLock l(m_);
        if (ok) {
            a.kind = MemKind::Staging;
            s->alloc = a;
            stagingHeld_ += size, ++stagingMade_;
        } else {
            notePressure();
            resident_->creditQuiet(s->charged);  // a rollback (allocate)
            s->ticket_ = creationTicket(resident_.get(), s->charged, Why::Device, at);
            s->charged = 0;
        }
    }
    runAll(d);
    return s;
}

Serial DeviceImpl::flushUploads() {
    RoleScope role_(Role::Submitting);
    std::shared_ptr<SubmissionRec> rec;
    Deferred d;
    {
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

// Reserved under the lock, made with no lock held, published under it (the threading model); nothing sees the product
// before it is returned.
std::shared_ptr<Product> DeviceImpl::product(Budget& budget, std::vector<ComponentDesc> comps, std::string label) {
    std::shared_ptr<ProductImpl> p;
    BudgetImpl* b = nullptr;
    uint64_t total = 0;
    Sample at;
    {
        DeviceLock l(m_);
        b = ours(budget);
        p = std::make_shared<ProductImpl>(this, b ? b : derived_.get(), std::move(comps), std::move(label));
        if (!reserveProduct(*p, b, budget, total)) return p;
        at = sampleLocked(b);
    }
    std::vector<Allocation> made;
    for (const ComponentDesc& c : p->comps_) {
        Allocation a;
        if (!create(MemKind::Product, c.kind, c.bytes, c.texture, a, at)) break;
        made.push_back(a);
    }
    DeviceLock l(m_);
    if (made.size() != p->comps_.size()) {
        uint64_t own = 0;
        for (const Allocation& a : made) own += a.bytes, rollBack(a);
        notePressure();
        b->creditQuiet(total);  // a rollback (allocate); what it made is freed, and counted out of its wait
        p->state_ = ProductState::Refused;
        p->refusal_ = "refused by the device";
        p->ticket_ = creationTicket(b, total, Why::Device, at, own);
        return p;
    }
    for (size_t i = 0; i < made.size(); ++i) {
        const ComponentDesc& c = p->comps_[i];
        p->mem.push_back(std::make_shared<OwnedAlloc>(this, made[i]));
        p->memIds[i] = nextMemId();
        p->mem[i]->budget = b, p->mem[i]->charged = alignUp(c.kind == SlotKind::Bytes ? c.bytes : textureBytes(c.texture));
    }
    return p;
}

// Under the lock: a product's checks, and its budget reserved (false, with its refusal, when it is refused).
bool DeviceImpl::reserveProduct(ProductImpl& pr, BudgetImpl* b, Budget& budget, uint64_t& total) {
    ProductImpl* p = &pr;
    total = 0;
    for (const ComponentDesc& c : p->comps_) total += alignUp(c.kind == SlotKind::Bytes ? c.bytes : textureBytes(c.texture));
    p->writes.resize(p->comps_.size());
    p->readerStages.resize(p->comps_.size());
    p->abandoned.resize(p->comps_.size());
    p->memIds.resize(p->comps_.size());
    if (!b) {
        p->state_ = ProductState::Refused;
        p->refusal_ = foreign(budget);
        return false;
    }
    // A component of no bytes: the budget would charge nothing for the device's smallest allocation (256 bytes).
    for (const ComponentDesc& c : p->comps_)
        if ((c.kind == SlotKind::Bytes ? c.bytes : textureBytes(c.texture)) == 0) {
            p->state_ = ProductState::Refused;
            p->refusal_ = "component '" + c.label + "' has no bytes";
            return false;
        }
    if (!b->fits(total)) {
        p->state_ = ProductState::Refused;
        p->refusal_ = "refused by budget '" + b->name() + "'";
        p->ticket_ = creationTicket(b, total, Why::Budget, sampleLocked(b));
        return false;
    }
    b->charge(total);  // a reservation, kept or rolled back by product, its one caller
    return true;
}

// Reserved under the lock, made with no lock held, published under it (the threading model).
std::shared_ptr<Surface> DeviceImpl::makeSurface(std::vector<PlaneDesc> planes, std::string label, uint64_t* ticket) {
    uint64_t total = 0;
    for (const PlaneDesc& p : planes) total += alignUp(p.kind == SlotKind::Bytes ? p.bytes : textureBytes(p.texture));
    Sample at;
    {
        DeviceLock l(m_);
        at = sampleLocked(surface_.get());
        if (!surface_->fits(total)) {
            if (ticket) *ticket = creationTicket(surface_.get(), total, Why::Budget, at);
            return nullptr;
        }
        surface_->charge(total);  // a reservation: made outside the lock, then kept or rolled back
    }
    std::vector<Allocation> made;
    for (const PlaneDesc& p : planes) {
        Allocation a;
        if (!create(MemKind::Surface, p.kind, p.bytes, p.texture, a, at)) break;
        made.push_back(a);
    }
    DeviceLock l(m_);
    if (made.size() != planes.size()) {
        uint64_t own = 0;
        for (const Allocation& a : made) own += a.bytes, rollBack(a);
        notePressure();
        surface_->creditQuiet(total);  // a rollback (allocate); what it made is freed, and counted out of its wait
        if (ticket) *ticket = creationTicket(surface_.get(), total, Why::Device, at, own);
        return nullptr;
    }
    auto sf = std::make_shared<SurfaceImpl>(this, std::move(planes), std::move(label));
    for (const Allocation& a : made) sf->allocs.push_back(a), sf->memIds.push_back(nextMemId());
    sf->charged = total;
    return sf;
}

std::shared_ptr<Pipeline> DeviceImpl::computePipeline(const ComputePipelineDesc& desc) {
    std::string error;
    std::shared_ptr<Pipeline> p;
    if (!desc.module) {
        error = "compute pipeline '" + desc.label + "': no module";
    } else if (opts_.mutation != Mutation::None && facts_.appleGpu && !desc.module->mutationSafe) {
        // The hang rule, kept by the device: under a mutation on an Apple GPU, a module without the mark is refused.
        error = "compute pipeline '" + desc.label + "': module '" + desc.module->id +
                "' is not mutation-safe, and this device runs a mutation on an Apple GPU";
    } else {
        parkAt(ParkPoint::PipelineCreate);  // testing: a creation held in the driver
        p = backend_->computePipeline(desc, error);
    }
    if (!p) raise(layerIncident(LayerRule::Pipeline, error));
    else detail::setPushBytes(*p, pushBytesOf(*desc.module, desc.entry));
    return p;
}

std::shared_ptr<Pipeline> DeviceImpl::renderPipeline(const RenderPipelineDesc& desc) {
    std::string error;
    std::shared_ptr<Pipeline> p;
    if (!desc.module) {
        error = "render pipeline '" + desc.label + "': no module";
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
            detail::setPushBytes(*p, v == kPushBytesUnknown || f == kPushBytesUnknown ? kPushBytesUnknown : std::max(v, f));
    }
    if (!p) raise(layerIncident(LayerRule::Pipeline, error));
    return p;
}

std::span<std::byte> DeviceImpl::slotBytes(Recording& rec, uint32_t slot) {
    DeviceLock l(m_);
    auto& r = static_cast<RecordingImpl&>(rec);
    if (slot >= r.slots.size() || !r.slots[slot].cpu) return {};
    const SlotDecl& sd = r.graph->slots[slot];
    const SlotBind& sb = r.slots[slot];
    uint64_t bytes = sd.kind == SlotKind::Bytes ? sd.bytes : textureBytes(sd.texture);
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
    const std::optional<DeviceClass> c = forced ? forced : classOf(facts);
    if (!c) {
        if (error) *error = "the device meets no class (" + facts.fingerprint() + ")";
        return nullptr;
    }
    return std::make_unique<DeviceImpl>(std::move(backend), options, std::move(facts), *c);
}

Core& coreOf(Device& d) { return static_cast<DeviceImpl&>(d); }
BackendImpl& backendOf(Device& d) { return *static_cast<DeviceImpl&>(d).backend_; }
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
    for (const auto& w : p.needs) {
        const auto rec = w.lock();
        if (!rec) continue;
        const uint64_t owner = reinterpret_cast<uintptr_t>(rec.get());
        if (rec->room) v.needs.push_back({owner, true, MemKind::Scratch, rec->room});
        for (size_t k = 0; k < 4; ++k)
            if (rec->parts[k]) v.needs.push_back({owner, false, DeviceImpl::kPoolKinds[k], rec->parts[k]});
    }
    return v;
}

uint64_t needOwner(const Admission& a) {
    const auto& rec = NeedAccess::rec(a.need);
    return rec ? reinterpret_cast<uintptr_t>(rec.get()) : 0;
}

Admission admitPresenting(Device& d, Budget& b, const Reservation& r, Admission& previous) {
    return d.admit(b, r, std::move(previous.need));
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

void setPushBytes(Pipeline& p, uint32_t bytes) { p.pushBytes_ = bytes; }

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
