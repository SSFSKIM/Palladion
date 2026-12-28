// The device core: every state machine of gpu.h (budgets, admission and growth, frames, recordings, products,
// resident ranges, surfaces, uploads, submission, completion, outcome propagation and error attribution), shared by
// every backend. A backend allocates memory, records the lowered commands of a submission and reports when it ended;
// it keeps no state the interface promises anything about.
#pragma once

#include "derive.h"
#include "palladion/gpu/export.h"
#include "watchdog.h"

#include <atomic>
#include <bit>
#include <condition_variable>
#include <functional>
#include <optional>
#include <span>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace palladion::gpu::detail {

// Every piece of memory a slot, a stream region, a staging copy or a product component takes is rounded up to this.
constexpr uint64_t kAlign = 256;
inline uint64_t alignUp(uint64_t x) { return (x + kAlign - 1) & ~(kAlign - 1); }
// A sum of charges, saturating at UINT64_MAX rather than wrapping: refused as larger than a budget could ever hold.
inline uint64_t satAdd(uint64_t a, uint64_t b) { return b > UINT64_MAX - a ? UINT64_MAX : a + b; }
// alignUp, saturating at UINT64_MAX.
inline uint64_t alignUpSat(uint64_t x) { return x > UINT64_MAX - (kAlign - 1) ? UINT64_MAX : alignUp(x); }

// Where a thing of `bytes` goes at or after the offset `at` of a texture chunk (DeviceLimits::textureBorder, `border`
// here): at `at`, unless it would lie across a multiple of the border there, counted from the chunk's start; then at the
// next multiple. One larger than the border goes at a multiple. A multiple is aligned for every texture, since the
// border is a power of two no smaller than any alignment. 0: no border.
inline uint64_t clearOfBorder(uint64_t at, uint64_t bytes, uint64_t border) {
    const uint64_t past = border ? at % border : 0;
    return past && bytes > border - past ? satAdd(at, border - past) : at;
}

// The frame pool (gpu.h, "Release"): the memory frames take is made in chunks, one per kind a reservation names and one
// per growth that needs a new one, and a finished frame's chunks go back to the pool of its budget's root, not to the
// device. Only the reclaim step frees them (core.cpp).
namespace framepool {
// A chunk's size is one of few, so that frames whose parts differ take the same chunks and a steady loop makes none. Up
// to this size an admission's chunk is a power of two, from kAlign: a small part follows its frame's content and may
// change size every frame, over several doublings, and the bytes at stake are few. Above, one of kSizesPerDoubling
// sizes per doubling, at most 12.5% over.
inline constexpr uint64_t kSmall = uint64_t(1) << 20;
inline constexpr uint64_t kSizesPerDoubling = 8;
// Once the device has been idle for DeviceOptions::reclaimIdleMs, the reclaim step trims to this many bytes each root's
// idle chunks, the most recently used staying, and the idle staging and kept ranges together.
inline constexpr uint64_t kFloorBytes = uint64_t(16) << 20;
// The size class of a chunk made as a frame places a slot or a stream region, saturating at UINT64_MAX: up to kSmall
// the bytes themselves, 256-byte aligned, since a growth reserves its bytes and no rounding of them.
inline uint64_t placedSize(uint64_t bytes) {
    const uint64_t b = alignUpSat(bytes);
    if (b <= kSmall) return b;
    uint64_t top = uint64_t(1) << 63;
    while (!(b & top)) top >>= 1;
    const uint64_t step = top / kSizesPerDoubling;
    if (b > UINT64_MAX - (step - 1)) return UINT64_MAX;
    return (b + step - 1) / step * step;
}
// The size of the chunk a reservation's part of `bytes` takes, likewise.
inline uint64_t chunkSize(uint64_t bytes) {
    const uint64_t b = placedSize(bytes);
    return b && b <= kSmall ? std::bit_ceil(b) : b;
}
}  // namespace framepool

// Memory of no owner kept for reuse (gpu.h, "Release"): resident byte ranges, products' chunks, idle staging.
namespace kept {
// The size a resident byte range or a product's chunk of one component takes of the device: eight a doubling, at most 12.5%
// over, so that sizes that differ from frame to frame find what was kept. Up to 2 KiB, where the steps are the
// alignment, its bytes aligned. The rounding is no budget's: each is charged its aligned bytes, since an owner adds up
// what it asked for and compares that with the budget's limit, and a wait for room that its own rounding takes would
// never end.
inline uint64_t sizeClass(uint64_t bytes) {
    const uint64_t b = alignUpSat(bytes);
    const uint64_t step = std::max<uint64_t>(kAlign, std::bit_floor(b) / 8);
    return b > UINT64_MAX - (step - 1) ? UINT64_MAX : (b + step - 1) / step * step;
}
}  // namespace kept

// A product's memory (gpu.h, "A product's memory").
namespace products {
// A component of up to kShare lies beside others in a shared chunk; a larger one has a chunk alone.
inline constexpr uint64_t kShare = uint64_t(8) << 20;
inline constexpr uint64_t kChunk = uint64_t(32) << 20, kLeastChunk = uint64_t(4) << 20;
// A shared chunk is made for a component of `bytes` where the root's shared chunks of the kind have `total`: about a
// quarter of that, and room for four of the component.
inline uint64_t chunkSize(uint64_t bytes, uint64_t total) {
    uint64_t c = kLeastChunk;
    while (c < kChunk && (c < 4 * bytes || c * 4 <= total)) c *= 2;
    return c;
}
// What a root's products may hold beside its limit: one part in so many of it, for the derived root and for another.
inline constexpr uint64_t kDerivedMore = 4, kOtherMore = 8;
}  // namespace products

// Submits and frees at the driver, which takes one of them at a time (on an L4 a submit beside a 128 MB free took as long
// as the free, 1.8 ms against 23 us). Between two frees every submit that is waiting or under way goes first, so a submit
// waits behind one free at most, unless the frees have a backlog (DeviceImpl::freeNow). A submit costs two increments
// here.
struct SubmitGate {
    std::atomic<uint64_t> entered{0}, left{0}, yields{0};
    std::atomic<uint32_t> waiting{0};
    std::mutex m;
    std::condition_variable cv;

    // A submit, from before it asks for the submitters' lock until it has let it go.
    class In {
    public:
        explicit In(SubmitGate& g) : g_(&g) { ++g.entered; }
        ~In() { leave(); }
        In(const In&) = delete;
        In& operator=(const In&) = delete;
        void leave() {
            SubmitGate* g = std::exchange(g_, nullptr);
            if (!g) return;
            ++g->left;
            if (!g->waiting) return;
            { std::lock_guard<std::mutex> l(g->m); }  // a waiter is in its wait, or sees `left`
            g->cv.notify_all();
        }

    private:
        SubmitGate* g_;
    };
    // Before a free: until the submits that are in now have left, never those that come after, so that submits with no gap
    // between them hold no free up. `quiet` (a free nothing waits for): until none is in, or for kQuietRounds of them.
    static constexpr int kQuietRounds = 8;
    void yield(bool quiet) {
        for (int round = quiet ? kQuietRounds : 1; round; --round) {
            const uint64_t until = entered;
            if (left >= until) return;
            ++yields, ++waiting;
            {
                std::unique_lock<std::mutex> l(m);
                cv.wait(l, [&] { return left >= until; });
            }
            --waiting;
        }
    }
};

// What the layer charges a budget: the one definition that admission, Frame::grow and Device::stage charge by and
// that Device::frameCharge, growCharge and stagingCharge answer (gpu.h). Each saturates at UINT64_MAX.
namespace charges {
// The total of an admission's parts.
inline uint64_t total(const uint64_t parts[4]) {
    return satAdd(satAdd(parts[0], parts[1]), satAdd(parts[2], parts[3]));
}
// An admission: each non-empty part one chunk of the frame pool's size class, into `parts` in the order scratch,
// stream, readback, textures; surfaces nothing. The total.
inline uint64_t frame(const Reservation& r, uint64_t parts[4]) {
    const uint64_t bytes[4] = {r.scratch, r.stream, r.readback, r.textures};
    for (int k = 0; k < 4; ++k) parts[k] = bytes[k] ? framepool::chunkSize(bytes[k]) : 0;
    return total(parts);
}
// A granted growth: its bytes, 256-byte aligned (the new chunk a grown slot or region may take charges nothing more).
inline uint64_t growth(uint64_t bytes) { return alignUpSat(bytes); }
// A staged copy, on the resident budget: its bytes, 256-byte aligned. Its staging memory's size class is the pool's.
inline uint64_t staging(uint64_t bytes) { return alignUpSat(bytes); }
}  // namespace charges

// What a root's products hold, in the device's bytes, for tests and tools (gpu.h, "A product's memory"): of the whole `held`, what is
// kept and what is on its way to its free; what they are charged; how much they may hold, and how much they hold past it that
// only a product's end gives back; the shared chunks and what lies free in them; the shares whose image still stands.
struct ProductMemoryStats {
    uint64_t held = 0, kept = 0, leaving = 0, charged = 0, hold = 0, past = 0;
    uint64_t chunks = 0, chunkBytes = 0, gapBytes = 0, pending = 0;
};

// What the frame pool holds, for tests (trace.h, testkit.h): every chunk it made and has not freed, lent to frames or
// idle. The pool never holds more than its budget's root limit.
struct FramePoolStats {
    uint64_t chunks = 0, bytes = 0;          // held: lent to frames, and idle
    uint64_t idleChunks = 0, idleBytes = 0;  // held by no frame
    uint64_t made = 0, freed = 0;            // chunks the backend was asked for, and given back, since the device opened
    uint64_t reused = 0;                     // chunks a frame took from the idle ones
    uint64_t limit = 0;                      // the root budget's limit
    uint64_t bound = 0;                      // what new frames are held to: the limit, or less for the system's sake
    uint64_t textureMade = 0, textureFreed = 0;  // of made and freed, the chunks of texture memory (heaps on Metal)
};

// Delivered completions (gpu.h, Device::wait): the whole Completion of the last kWindow serials, in a ring made once,
// and the failures (Failed or Invalidated) among the last kFailures of them, in another; an older serial that is no
// retained failure completed, unless it is at or below the newest failure the second ring dropped.
namespace completions {
inline constexpr uint64_t kWindow = 4096;
inline constexpr uint64_t kFailures = 4096;
}  // namespace completions

struct CompletionStats {
    uint64_t held = 0;          // whole completions held (at most kWindow)
    uint64_t capacity = 0;      // the window's slots, made once
    uint64_t failuresHeld = 0;  // failures retained (at most kFailures)
    Serial forgotten = 0;       // a serial at or below it, and past the window, is SerialForgotten
};

// ---------------------------------------------------------------------------------------------------------------------
// Thread roles and driver calls (the plan's NX3 Budget, "A steady frame frees nothing and creates nothing")
// ---------------------------------------------------------------------------------------------------------------------

// What a thread is doing when it calls the backend: set by the device's entry points for the call's length (nested
// calls take the inner role), Other outside them. Recording, Committing, Submitting and Delivering are a frame's path:
// no thread in one of them frees device memory or destroys a driver object while a frame is in flight, and in a steady
// loop none of them (nor Admitting) makes one.
enum class Role : uint8_t { Other, Admitting, Recording, Committing, Submitting, Delivering, Reclaiming };
inline constexpr size_t kRoles = 7;
Role role();
class RoleScope {
public:
    explicit RoleScope(Role r);
    ~RoleScope();
    RoleScope(const RoleScope&) = delete;
    RoleScope& operator=(const RoleScope&) = delete;

private:
    Role prev_;
};
inline bool framePath(Role r) {
    return r == Role::Recording || r == Role::Committing || r == Role::Submitting || r == Role::Delivering;
}

// Every backend call that makes a driver object or allocates device memory (Made), destroys one or frees memory
// (Released), or changes or commits Metal's residency set (Residency), counted by the calling thread's role,
// process-wide (the trace device counts the core's calls into it: it has no driver).
// Each call names the class of what it makes or releases (testkit.h, DriverClass: the same values); a residency call
// is ResidencySet's. countEncoder: Metal's encoders begun, by role (the validation layer's tables are one an encoder).
enum class DriverOp : uint8_t { Made, Released, Residency };
enum class DriverClass : uint8_t {
    Memory, Buffer, Texture, TextureView, CommandBuffer, CommandPool, ArgumentTable, ValidationArgumentTable, PushChunk,
    QueryPool, ResidencySet, ValidationCommandBuffer, Structure,
};
inline constexpr size_t kDriverClasses = 13;
static_assert(size_t(DriverClass::Structure) + 1 == kDriverClasses, "kDriverClasses counts every class");
void countDriver(DriverOp, DriverClass, uint64_t n = 1);
void countEncoder();
struct DriverCounts {
    uint64_t made[kRoles] = {}, released[kRoles] = {}, residency[kRoles] = {};
    uint64_t madeOf[kDriverClasses][kRoles] = {}, releasedOf[kDriverClasses][kRoles] = {};
    uint64_t encoders[kRoles] = {};
};
DriverCounts driverCounts();
// The layer's own locks this thread holds now (the device's, a recording's pins and bump state, the submitters'): zero
// inside every callback the layer runs and every target it destroys (tests).
uint32_t layerLocksHeld();
void resetDriverCounts();
const char* roleName(Role);

// The reclaim step's account (core.cpp, reclaim): its runs, the frees it made to relieve pressure (zero in a steady
// loop), what waits for it, and the staging pool.
struct ReclaimStats {
    uint64_t runs = 0, pressureFrees = 0, idleFrees = 0;
    uint64_t retired = 0;                                 // objects on the retire list
    uint64_t keptImages = 0;                              // images kept placed in idle or lent chunks
    uint64_t stagingBytes = 0, stagingIdleBytes = 0;      // the staging pool: held, and held by no copy
    uint64_t stagingMade = 0, stagingReused = 0;
    uint64_t yieldedToSubmits = 0;                        // waits of a free for submits to go first
    uint32_t framesInFlight = 0;
    // What the last step read of the system's budget (BackendImpl::memoryBudget), and its heap's size; 0: it was not told.
    uint64_t systemBudget = 0, systemUsed = 0, systemHeap = 0;
};

// What the pipelined-rate row prints beside the fps (P3), process-wide since the last reset (resetInstruments):
//  - the CPU time inside Device::submit, and inside the backend's queue submission alone;
//  - waits for a device lock (the device's, a recording's pins) by the waiting thread's role, and their time;
//  - the delivering thread's account: from a submission's end reaching the core (Core::backendFinished) to its
//    delivery, the delay serial order adds (an earlier submission's hook still running), and the hooks' own time;
//  - admissions, and those that said "wait".
inline constexpr size_t kMemKinds = 10;  // MemKind's values, below
struct Instruments {
    uint64_t submits = 0, submitNs = 0, submitMaxNs = 0, backendSubmitNs = 0;
    uint64_t lockWaits[kRoles] = {}, lockWaitNs[kRoles] = {};
    uint64_t endedOnHost = 0;  // deliveries whose backend reported the host time the device ended them
    uint64_t delivered = 0, finishToDeliveryNs = 0, finishToDeliveryMaxNs = 0;
    uint64_t delayedBehindEarlier = 0;  // delivered later than its end because an earlier one was still delivering
    uint64_t heldBehindEarlierNs = 0, heldBehindEarlierMaxNs = 0;  // how long, summed and at most
    uint64_t hooks = 0, hookNs = 0, hookMaxNs = 0;
    uint64_t admissions = 0, admissionsWaited = 0;
    // The frame pool's room (gpu.h, "Release", "Room"): admission tickets called; of the admissions that retried on
    // such a call, those that waited again with no batch scheduled (the calls a targeted filter could spare); and the
    // batches scheduled.
    uint64_t ticketCalls = 0, waitsNothingScheduled = 0, batches = 0;
    // Placements of a frame admitted without loans (Reservation::noLoan) that waited or scheduled a batch where a
    // larger idle chunk would have been lent: what binding the rule for the frame's life costs.
    uint64_t loansDeclined = 0;
    // Entries of the device's lists walked over under its lock (waiting frames, a frame's recordings, budgets woken):
    // what a hold's work grows with, beyond what its call touches.
    uint64_t walkVisits = 0;
    uint64_t recordLockWaits = 0, recordLockWaitNs = 0;  // the device's lock, waited for inside Device::record
    uint64_t submitLockWaits = 0, submitLockWaitNs = 0;  // the submitters' lock, waited for
    uint64_t lockHoldMaxNs = 0;                          // the longest single hold of the device's lock (timed arm)
    bool holdsTimed = false;                             // whether holds are being timed now (timeLockHolds)
    // The device's own memory calls to its backend, by MemKind: allocations made (bytes and textures), and frees the
    // backend answered as done (once for an allocation: a free a submission holds counts when it is asked again and
    // answered 0). Of the frees, those made on a thread other than a device's own reclaim thread: an explicit
    // Device::reclaim, or a device closing. A test's direct call to the backend is not counted.
    uint64_t backendAllocs[kMemKinds] = {}, backendFrees[kMemKinds] = {};
    uint64_t backendFreesOffReclaimThread = 0;
};
Instruments instruments();
void resetInstruments();
// The instrumented arm: each outermost hold of a device's lock is timed (Instruments::lockHoldMaxNs). Off by default,
// and off on a timed arm: the clock is read only while it is on.
void timeLockHolds(bool on);
// Metal: how long the completion thread's wait for a submission's commit feedback held it (and so the frame's memory)
// after its shared event had signalled. Zero elsewhere.
struct FeedbackHold {
    uint64_t count = 0, ns = 0, maxNs = 0;
};

// Metal's residency set, for M3's first mini run: each commit timed (wall clock), with the allocations it added and
// removed. Zero elsewhere.
struct ResidencyStats {
    uint64_t commits = 0, ns = 0, maxNs = 0, added = 0, removed = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// What a backend provides
// ---------------------------------------------------------------------------------------------------------------------

// ResidentIndex: a resident byte range allocated ResidentUsage::Index (gpu.h): a buffer of its own, which the Vulkan
// backend makes with index usage; in every other way Resident's. Product: products' components of bytes and structures.
// ProductTextures: the memory that products' textures are placed in.
enum class MemKind : uint8_t {
    Scratch, Stream, Readback, Textures, Resident, Staging, Product, Surface, ResidentIndex, ProductTextures
};
static_assert(size_t(MemKind::ProductTextures) + 1 == kMemKinds);
// Memory that textures are placed in (BackendImpl::placeTexture), and no buffer.
constexpr bool holdsTextures(MemKind k) { return k == MemKind::Textures || k == MemKind::ProductTextures; }
constexpr bool productKind(MemKind k) { return k == MemKind::Product || k == MemKind::ProductTextures; }
constexpr bool residentKind(MemKind k) { return k == MemKind::Resident || k == MemKind::ResidentIndex; }
const char* memKindName(MemKind);

// The frame pool's one decision (gpu.h, "Release", "Room"): a pure function of one root's pool and one whole request,
// which the device runs for every admission and every placement (DeviceImpl::admitOnce, takeChunk) and the exhaustive
// model (tests/core_test.cpp) runs on its own states; nothing else decides. It has no kind-specific branch: a kind is
// only where the per-kind idle lookups (an exact chunk, the chunk a loan takes) look. Held: the root's physical bytes,
// every chunk it holds (lent, idle, claimed by a call, reserved for a make, on its way to its free); retiring: of
// those, the frees started; L: its limit.
namespace needplan {
// One unclaimed idle chunk: its shape and its age (larger: used more recently).
struct Idle {
    MemKind kind = MemKind::Scratch;
    uint64_t bytes = 0, age = 0;
};
enum class Step : uint8_t { None, Exact, Fresh, Loan };
enum class Outcome : uint8_t {
    Commit,  // every part has its step: exact idle chunks and loans are taken, fresh bytes reserved, all at once
    Batch,   // no combination fits now; retiring `shortfall` idle bytes the request keeps none of would make one fit
    Wait,    // neither: frees already started make the room, or what holds the room is not idle (a release's to free)
};
struct Plan {
    Outcome outcome = Outcome::Wait;
    Step step[4] = {};     // Commit and Batch: each part's step in the chosen combination
    uint64_t keep[4] = {};  // its idle chunk's bytes, for an exact part or a loan (never a victim); 0: none
    uint64_t fresh = 0;     // the combination's fresh bytes
    uint64_t shortfall = 0;  // Batch: the idle bytes to send to their free (frees started counted as room)
};
// The whole request. Per part, in any combination: an exact idle chunk of its shape when there is one, else fresh
// memory or (`loan`) the smallest idle chunk of its kind that holds it. A loan adds no physical bytes (the chunk is
// held already) and keeps its whole chunk. Commit: some combination fits, held + fresh <= L, or makes nothing (a
// limit lowered below the pool stops new chunks, not the reuse of held ones); of those, the fewest loans. Else, the
// combinations whose fit retiring idle could make (eligible: the bytes not idle or kept, plus fresh, at most L:
// reservable room counts lent, claimed and reserved chunks by their bytes and leaves idle and started frees out), each
// with shortfall (held - retiring) + fresh - L: Wait when frees started cover one (shortfall <= 0); else Batch with
// the least shortfall (then the fewest loans); Wait when none is eligible. `more`: fresh bytes that every combination
// makes, beside the parts (a chunk of the queue's memory: gpu.h). `View`: hasExact(kind, bytes);
// loanBytes(kind, bytes), the bytes of the chunk a loan would take (0: none); idleBytes().
template <class View>
Plan decide(const uint64_t parts[4], const View& v, uint64_t held, uint64_t retiring, uint64_t L, bool loan, uint64_t more = 0) {
    bool exact[4] = {};
    uint64_t loanB[4] = {}, kept = 0;
    int opt[4], nopt = 0;  // the parts with a choice (fresh or loan)
    for (int k = 0; k < 4; ++k) {
        if (!parts[k]) continue;
        if (v.hasExact(MemKind(k), parts[k])) {
            exact[k] = true, kept += parts[k];
            continue;
        }
        if (loan) loanB[k] = v.loanBytes(MemKind(k), parts[k]);
        if (loanB[k]) opt[nopt++] = k;
    }
    auto build = [&](unsigned mask, Outcome o) {
        Plan p;
        p.outcome = o;
        for (int k = 0; k < 4; ++k) {
            if (!parts[k]) continue;
            if (exact[k]) p.step[k] = Step::Exact, p.keep[k] = parts[k];
            else p.step[k] = Step::Fresh;
        }
        for (int i = 0; i < nopt; ++i)
            if (mask & (1u << i)) p.step[opt[i]] = Step::Loan, p.keep[opt[i]] = loanB[opt[i]];
        p.fresh = more;
        for (int k = 0; k < 4; ++k) p.fresh += p.step[k] == Step::Fresh ? parts[k] : 0;
        return p;
    };
    const uint64_t projected = held - std::min(held, retiring);
    const uint64_t idle = v.idleBytes();
    long commit = -1, batch = -1;
    uint64_t best = 0;
    bool covered = false;
    for (unsigned mask = 0; mask < (1u << nopt); ++mask) {
        uint64_t fresh = more, keep = kept;
        for (int k = 0; k < 4; ++k)
            if (parts[k] && !exact[k]) fresh += parts[k];
        for (int i = 0; i < nopt; ++i)
            if (mask & (1u << i)) fresh -= parts[opt[i]], keep += loanB[opt[i]];
        const int loans = __builtin_popcount(mask);
        if (!fresh || held + fresh <= L) {  // nothing new: what it takes is held already, whatever the bound
            if (commit < 0 || loans < __builtin_popcount(unsigned(commit))) commit = long(mask);
            continue;
        }
        if (projected + fresh <= L) {
            covered = true;
            continue;
        }
        const uint64_t evictable = idle > keep ? idle - keep : 0;
        if (projected - std::min(projected, evictable) + fresh > L) continue;  // not eligible
        const uint64_t s = projected + fresh - L;
        if (batch < 0 || s < best || (s == best && loans < __builtin_popcount(unsigned(batch))))
            batch = long(mask), best = s;
    }
    if (commit >= 0) return build(unsigned(commit), Outcome::Commit);
    if (covered || batch < 0) return build(0, Outcome::Wait);
    Plan p = build(unsigned(batch), Outcome::Batch);
    p.shortfall = best;
    return p;
}
// A batch's victims: idle chunks, the least recently used first, until their bytes reach the plan's shortfall; then, from
// the most recent of those back, each that the others reach it without stays; never a
// chunk the plan keeps (per kept part, the most recent idle chunk of the kept shape). Indices into `idle`.
std::vector<size_t> victims(const Plan& p, const std::vector<Idle>& idle);
// A View over a list of idle chunks (the model's).
struct IdleView {
    const std::vector<Idle>& idle;
    bool hasExact(MemKind k, uint64_t b) const {
        for (const Idle& c : idle)
            if (c.kind == k && c.bytes == b) return true;
        return false;
    }
    uint64_t loanBytes(MemKind k, uint64_t b) const {
        uint64_t best = 0;
        for (const Idle& c : idle)
            if (c.kind == k && c.bytes > b && (!best || c.bytes < best)) best = c.bytes;
        return best;
    }
    uint64_t idleBytes() const {
        uint64_t t = 0;
        for (const Idle& c : idle) t += c.bytes;
        return t;
    }
};

// ---- The fourth form: device pressure, the room token and its wake predicate (gpu.h, "Room"). The device keeps a
// Pressure under its lock and runs these on it; the exhaustive model (tests/core_test.cpp) runs the same functions on
// its own states, with each counter given as "moved since the sample" (0 or 1). Nothing else decides who may make, what
// a refusal's token samples, or when a token is called.
//  - Normal: fresh-making calls run concurrently; each joins the current cohort as it reserves.
//  - A device refusal in Normal makes the device Gated and starts the cohort's recovery. The recovery completes when no
//    maker is in flight and no speculative free is pending; its cohort's Device tokens are then called, once.
//  - Gated: a fresh-making call reserves only when the gate is available (gate free, no maker, nothing speculative
//    pending), takes the gate in that hold and leaves it on its exit; otherwise it gets a Gate token.
//  - Back to Normal: a non-speculative return (E2), a credit (E3), or a gated call publishing with no Gate token waiting.
enum class Obstacle : uint8_t { None, Bound, Budget, Device, Gate, Surface, Growth, Frame };
constexpr uint64_t kNoCohort = ~uint64_t(0);
struct Pressure {
    bool gated = false;
    bool recovering = false;   // the current cohort's recovery started and has not completed
    uint64_t cohort = 0;       // the recovery generation: what a Normal reservation joins
    uint64_t makers = 0;       // fresh-making calls between their reservation and their exit
    uint64_t pendingSpec = 0;  // speculative bytes retired and not yet acknowledged
    bool gate = false;         // a gated call holds the gate
    uint64_t returnGen = 0;    // E2: acknowledgements that returned non-speculative bytes
    // Back to Normal is owed (an E2 or E3 came while a gated call held the gate) and applied as that call leaves: a
    // gated call meets no other maker in its life, which its never-judgement rests on.
    bool normalOwed = false;
};
// Whether a fresh-making call may reserve now (judged in its asking hold).
inline bool gateAvailable(const Pressure& p) { return !p.gated || (!p.gate && p.pendingSpec == 0 && p.makers == 0); }
// A reservation that makes: its cohort (Normal) or the gate (Gated). Only when gateAvailable.
struct Entry {
    bool gated = false;
    uint64_t cohort = kNoCohort;
};
inline Entry enter(Pressure& p) {
    ++p.makers;
    if (!p.gated) return {false, p.cohort};
    p.gate = true;
    return {true, kNoCohort};
}
enum class Exit : uint8_t {
    Published,  // every make succeeded and the call published what it made
    Refused,    // the device refused a make
    Undone,     // anything else: a limit cut before a make, a later obstacle, an exception
};
// The maker's exit, in the one hold that also rolls back, retires its speculative bytes (`spec`), builds its token and
// detaches the callbacks. `gateWaiters`: whether a Gate token is registered.
inline void leave(Pressure& p, const Entry& e, Exit x, uint64_t spec, bool gateWaiters) {
    --p.makers;
    p.pendingSpec += spec;
    if (x == Exit::Refused && !p.gated) p.gated = true, p.recovering = true;
    if (x == Exit::Published && e.gated && !gateWaiters) p.gated = false;
    if (e.gated) {
        p.gate = false;
        if (p.normalOwed) p.gated = false, p.normalOwed = false;
    }
}
// Back to Normal (E2, E3): at once, or owed while a gated call holds the gate.
inline void toNormal(Pressure& p) {
    if (p.gate) p.normalOwed = true;
    else p.gated = false;
}
// Speculative bytes retired outside a maker's exit (an idle chunk that still carries the bit, trimmed).
inline void retiredSpeculative(Pressure& p, uint64_t bytes) { p.pendingSpec += bytes; }
// An acknowledgement (noteReleases): `bytes` released, `spec` of them speculative. True when it is E2.
inline bool acknowledged(Pressure& p, uint64_t bytes, uint64_t spec) {
    p.pendingSpec -= std::min(p.pendingSpec, spec);
    if (bytes <= spec) return false;
    ++p.returnGen;
    toNormal(p);
    return true;
}
// A credit under any root (E3).
inline void credited(Pressure& p) { toNormal(p); }
// The recovery's completion (each decision pass): true when it completes now, its cohort's Device tokens then called.
inline bool recover(Pressure& p) {
    if (!p.recovering || p.makers || p.pendingSpec) return false;
    p.recovering = false;
    ++p.cohort;
    return true;
}
// A matching lineage is held back at the gate until a mark the gate reads (E2, E3 under its root) moves.
// The layer compares the two generations; the model carries their movement as a bit.
inline bool lineageHeld(bool gated, bool entered, bool marksMoved) { return gated && entered && !marksMoved; }
// Finality at the standing refusal (not at a maker's refusal): no E2 or E3 since the refused gated entry,
// and nothing but what the request holds for itself can come back (E6; pending frees included).
inline bool deviceNever(const Entry& e, bool returnedSince, bool othersCanComeBack) {
    return e.gated && !returnedSince && !othersCanComeBack;
}
// The token: a value. Bound, Budget, Surface, Growth sample the root's marks; Device the return generation, the root's
// credits (both at the call's commit) and its cohort; Gate the return generation; Frame the frame's generation.
struct Token {
    Obstacle obstacle = Obstacle::None;
    uint64_t marks = 0, returnGen = 0, credits = 0, cohort = kNoCohort, frameGen = 0;
};
inline Token roomToken(Obstacle o, uint64_t marks) { return {o, marks, 0, 0, kNoCohort, 0}; }
inline Token deviceToken(const Entry& e, uint64_t returnGenAtCommit, uint64_t creditsAtCommit) {
    return {Obstacle::Device, 0, returnGenAtCommit, creditsAtCommit, e.cohort, 0};
}
inline Token gateToken(const Pressure& p) { return {Obstacle::Gate, 0, p.returnGen, 0, kNoCohort, 0}; }
inline Token frameToken(uint64_t frameGen) { return {Obstacle::Frame, 0, 0, 0, kNoCohort, frameGen}; }
// What a token is judged against, now.
struct Now {
    uint64_t marks = 0, credits = 0;  // the token's root's
    uint64_t returnGen = 0, cohort = 0;
    uint64_t frameGen = 0;
    bool available = false;    // gateAvailable
    bool nothingBack = false;  // E6: nothing held, idle, being made or pending (speculative included) on the device
    bool fits = true;          // the request can still be held by its chain (a cut can make it impossible)
    bool frameGone = false;    // a Frame token's frame closed
};
// The one wake predicate: at registration (a late one sees what it missed) and at each decision pass.
inline bool wakes(const Token& t, const Now& n) {
    switch (t.obstacle) {
        case Obstacle::None: return true;
        case Obstacle::Bound:
        case Obstacle::Budget:
        case Obstacle::Surface:
        case Obstacle::Growth: return n.marks != t.marks || !n.fits;
        case Obstacle::Device:
            return n.returnGen != t.returnGen || n.credits != t.credits ||
                   (t.cohort != kNoCohort && n.cohort != t.cohort) || n.nothingBack || !n.fits;
        case Obstacle::Gate: return n.available || n.returnGen != t.returnGen || !n.fits;
        case Obstacle::Frame: return n.frameGen != t.frameGen || n.frameGone;
    }
    return true;
}

// A device refusal no maker's exit carries (record time: a texture placed in an existing arena, the driver's
// out-of-memory at a pass's open): the device goes Gated as any device refusal does. Exposed (another maker in flight or
// speculative bytes pending hold room it may need): one cleanup opportunity, its token in the recovery that completes
// when they drain. Isolated: no recovery; the refused call's answer is judged against E6. A return to Normal owed to a
// held gate stays owed (G1).
inline bool exposedRefusal(const Pressure& p) { return p.makers || p.pendingSpec; }
inline void refusedWithoutMaker(Pressure& p, bool exposed) {
    p.gated = true;
    if (exposed) p.recovering = true;
}

// ---- Form S: a stalled scope (gpu.h, "Room"). The layer detects a stall and reports it; the caller chooses which
// frame ends. A scope is a node's credit, a root's pool or the device's physical memory. Its holders, as the device's
// lock sees them: `frames` hold memory there, and `waiting` of them wait by gpu.h's one definition (from a refusal of a
// request of their own on a room obstacle: Device, Budget, Bound, a pending grow, a frame-local deficit; until a
// runnable wake for room, their next call or their end; a frame asking now counts as waiting), `growths` of those on
// a growth or a frame-local deficit (their caller's grow answers them);
// `makers` are in flight; `pending` frees are not yet acknowledged, speculative ones included (in the device scope,
// idle chunks the pressure step owes too); `others` hold memory there without
// waiting and are not frames (a readback hold, on a live frame or outliving its frame). Stalled: at least two frames,
// every one waiting, nothing in flight, pending or held by another.
struct Scope {
    uint64_t frames = 0, waiting = 0, growths = 0, makers = 0, pending = 0, others = 0;
};
inline bool stalled(const Scope& c) {
    return c.frames >= 2 && c.waiting == c.frames && !c.makers && !c.pending && !c.others;
}
// A stalled scope where every waiting holder waits on a growth: today's circle rule refuses the youngest growth (its
// done(false)). Any other stall answers its placements' and tickets' waiters AHolderEnds, and its growths stay
// registered.
inline bool growthCircle(const Scope& c) { return stalled(c) && c.growths == c.waiting; }

// ---- Growth order (gpu.h, "Room": growths first, and none overtakes an older one on a chain meeting its own). The one
// rule for every request a registered growth can hold back: an admission, a placement's extra credit, a readback's
// rest, a new grow, and a registered growth itself (served, or judged in the stall's closure). Production (admit,
// allocBlock, Recording's readback, growLocked, serveGrowths, stallGroups) and the model (tests/room_model.cpp) call
// it; what they pass are facts, not decisions.
// `n` registered growths, 0..n-1, and the request: `self`, the growth it is, or kNotAGrowth (any other request, which a
// growth of any age on a chain meeting its own holds back). older(i, j): growth i's frame was admitted before growth
// j's. meets(i, j): growth i's chain meets growth j's (j == kNotAGrowth: the request's). inherit(i): the caller takes
// the nodes of growth i's chain whose limit refuses it now as obstacles (NoInherit: not asked).
// Held: a growth older than the request, on a chain meeting its own, is registered (the request waits on Growth, or
// registers behind it). Inherited: every growth it is held behind, directly or through growths held behind older ones
// (two chains meet exactly when they have the same root), each reported once. A request served only after them
// is stuck while any of them is: their refusing nodes are its stall obstacles beside its own.
constexpr size_t kNotAGrowth = ~size_t(0);
// The circle rule picks only among registered growths of this linked group. A local deficit waits to grow,
// but has no callback to refuse. Admission order, not registration order, determines the youngest.
template <class Registered, class Older>
size_t youngestGrowth(size_t n, Registered&& registered, Older&& older) {
    size_t y = kNotAGrowth;
    for (size_t i = 0; i < n; ++i)
        if (registered(i) && (y == kNotAGrowth || older(y, i))) y = i;
    return y;
}
struct NoInherit {
    void operator()(size_t) const {}
};
template <class Older, class Meets, class Inherit>
bool behindGrowths(size_t n, size_t self, Older&& older, Meets&& meets, Inherit&& inherit) {
    std::vector<size_t> todo;
    for (size_t i = 0; i < n; ++i)
        if (i != self && (self == kNotAGrowth || older(i, self)) && meets(i, self)) {
            if constexpr (std::is_same_v<std::decay_t<Inherit>, NoInherit>) return true;
            todo.push_back(i);
        }
    const bool held = !todo.empty();
    std::vector<bool> seen(n, false);
    for (size_t i : todo) seen[i] = true;
    while (!todo.empty()) {
        const size_t j = todo.back();
        todo.pop_back();
        inherit(j);
        for (size_t i = 0; i < n; ++i)
            if (!seen[i] && i != self && older(i, j) && meets(i, j)) seen[i] = true, todo.push_back(i);
    }
    return held;
}

// A Device refusal in a recovery cohort is owed its cleanup opportunity. Even when the last maker has
// left and nothing remains pending, the exit judges its answer before that very hold completes recovery.
// A refused record-time make can both carry that cohort and have recorded a lineage: neither is evidence yet.
inline bool deviceObstacle(Obstacle ticketKind, bool hasCohort, bool woken, bool held) {
    if (ticketKind == Obstacle::Device && hasCohort) return false;
    return (ticketKind == Obstacle::Device && !woken) || held;
}

// ---- The stall (gpu.h, "Stalls"). One locked snapshot: frames holding memory that wait (runnable wakes
// already settled), all registered growths, the counters under each budget and on the device. Frame ids
// join the two lists; older(a,b) compares ids by admission. An unregistered deficit waits for its caller's grow.
// A placement needs credit and/or a chunk (zero for a top-up or record-time make); exact means an idle match
// now. deviceRefused is evidence for this request, not an estimate of the driver's capacity: a live Device
// refusal or a matching gated refusal whose marks have not moved.
template <class Node>
struct StallWait {
    uint64_t id;
    Node node;
    uint64_t need;
    bool deficit;
    uint64_t chunk;
    bool exact, deviceRefused;
};
template <class Node>
struct StallGrowth {
    uint64_t id;
    Node node;
    uint64_t need;
};
template <class Node>
struct StallBudget {
    Node parent;  // itself for a root
    uint64_t used, limit, frames;
    bool makers, readback;
    uint64_t held;  // the pool (roots only)
    bool poolMakers, retiring;
};
struct StallDevice {
    uint64_t frames;
    bool makers, pending, readback, idle, deviceWaits;
};
struct StallGroup {
    std::vector<size_t> frames;  // indices into waits
    Scope scope;
};

enum class StallKind : uint8_t { Node, Pool, Device };
template <class Node>
struct StallObstacle {
    StallKind kind;
    Node node = {};  // ignored for Device
    bool operator==(const StallObstacle&) const = default;
};
// The model can perturb the obstacle table and the partner rule, without a second implementation of either.
struct StallRules {
    bool inheritGrowth = true, inheritCredit = true, requirePartner = true;
    template <class Node>
    void adjust(Node, std::vector<StallObstacle<Node>>&) const {}
};
template <class Node, class Budget, class Older, class Rules = StallRules>
std::vector<StallGroup> stallGroups(std::span<const StallWait<Node>> waits, std::span<const StallGrowth<Node>> growths,
                                    Budget&& budget, StallDevice device, Older&& older, Rules rules = {}) {
    using Ob = StallObstacle<Node>;
    using K = StallKind;
    const size_t n = waits.size();
    if (!n || (n < 2 && rules.requirePartner)) return {};
    auto root = [&](Node b) {
        for (;;) {
            const Node p = budget(b).parent;
            if (p == b) return b;
            b = p;
        }
    };
    auto holds = [&](Node b, Ob o) {
        if (o.kind == K::Device) return true;
        // A pool's node is the root. A node's scope is exactly its subtree.
        for (;;) {
            if (b == o.node) return true;
            const Node p = budget(b).parent;
            if (p == b) return false;
            b = p;
        }
    };

    // Build each distinct scope once. A maker or readback hold can give credit through its chain; a free
    // cannot. Idle chunks never open a pool obstacle (a useful batch would already be retiring). Idle device
    // memory opens Device only while a Device waiter, including a told frame, makes the pressure step due.
    struct Members {
        Ob ob;
        bool open;
        std::vector<size_t> holders;
    };
    std::vector<Members> scopes;
    auto scopeOf = [&](Ob o) {
        for (size_t k = 0; k < scopes.size(); ++k)
            if (scopes[k].ob == o) return k;
        Members& m = scopes.emplace_back(Members{o, false, {}});
        uint64_t total;
        if (o.kind == K::Device) {
            total = device.frames;
            m.open = device.makers || device.pending || device.readback || (device.idle && device.deviceWaits);
        } else {
            const auto b = budget(o.node);
            total = b.frames;
            m.open = b.readback || (o.kind == K::Pool ? b.poolMakers || b.retiring : b.makers);
        }
        if (!m.open) {
            for (size_t j = 0; j < n; ++j)
                if (holds(waits[j].node, o)) m.holders.push_back(j);
            m.open = m.holders.size() != total;  // at least one holder is not waiting
        }
        return scopes.size() - 1;
    };

    std::vector<Node> roots;
    for (const auto& g : growths) roots.push_back(root(g.node));
    std::vector<char> growing(n);
    std::vector<std::vector<size_t>> obstacles(n);
    std::vector<Ob> obs;
    for (size_t i = 0; i < n; ++i) {
        const auto& w = waits[i];
        size_t me = kNotAGrowth;
        for (size_t j = 0; j < growths.size(); ++j)
            if (growths[j].id == w.id) me = j;
        growing[i] = me != kNotAGrowth || w.deficit;
        const Node r = root(w.node);
        obs.clear();
        auto nodes = [&](Node node, uint64_t need) {
            if (!need) return;
            for (;;) {
                const auto b = budget(node);
                if (need > b.limit || b.used > b.limit - need) obs.push_back({K::Node, node});
                if (b.parent == node) break;
                node = b.parent;
            }
        };
        nodes(w.node, me != kNotAGrowth ? growths[me].need : w.need);
        // A registered growth waits behind older growths, a placement's credit behind every growth on
        // a chain meeting its own. An answered local deficit is not a registered growth.
        if (!growths.empty() && (me != kNotAGrowth ? rules.inheritGrowth : !w.deficit && w.need && rules.inheritCredit))
            behindGrowths(
                growths.size(), me,
                [&](size_t a, size_t b) { return older(growths[a].id, growths[b].id); },
                [&](size_t a, size_t b) { return roots[a] == (b == kNotAGrowth ? r : roots[b]); },
                [&](size_t j) { nodes(growths[j].node, growths[j].need); });
        if (!growing[i] && !w.exact) {
            const auto b = budget(r);
            if (w.chunk && (w.chunk > b.limit || b.held > b.limit - w.chunk)) obs.push_back({K::Pool, r});
            if (w.deviceRefused) obs.push_back({K::Device});
        }
        rules.adjust(r, obs);
        for (Ob o : obs) {
            const size_t k = scopeOf(o);
            const Members& m = scopes[k];
            // A requester can inherit a node off its own chain. It needs another holder there, not two
            // holders there: the requester and its partner are two frames in the resulting linked group.
            if (m.open || (rules.requirePartner && (m.holders.empty() || (m.holders.size() == 1 && m.holders[0] == i))))
                continue;
            obstacles[i].push_back(k);
        }
    }

    // Greatest fixed point: a frame needs every obstacle lifted. Drop it only if none is closed. Each drop
    // can open other frames' obstacles. Link only through scopes still closed at the fixed point.
    std::vector<char> in(n, 1);
    auto closed = [&](size_t k) {
        for (size_t j : scopes[k].holders)
            if (!in[j]) return false;
        return true;
    };
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < n; ++i) {
            if (!in[i]) continue;
            bool stays = false;
            for (size_t k : obstacles[i])
                if (closed(k)) {
                    stays = true;
                    break;
                }
            if (!stays) in[i] = 0, changed = true;
        }
    }
    std::vector<size_t> up(n);
    for (size_t i = 0; i < n; ++i) up[i] = i;
    auto find = [&](size_t i) {
        while (up[i] != i) i = up[i] = up[up[i]];
        return i;
    };
    for (size_t i = 0; i < n; ++i)
        if (in[i])
            for (size_t k : obstacles[i])
                if (closed(k))
                    for (size_t j : scopes[k].holders) up[find(j)] = find(i);
    std::vector<StallGroup> groups;
    std::vector<size_t> at(n, SIZE_MAX);
    for (size_t i = 0; i < n; ++i) {
        if (!in[i]) continue;
        const size_t r = find(i);
        if (at[r] == SIZE_MAX) at[r] = groups.size(), groups.emplace_back();
        StallGroup& g = groups[at[r]];
        g.frames.push_back(i);
        ++g.scope.frames, ++g.scope.waiting, g.scope.growths += growing[i];
    }
    return groups;
}
}  // namespace needplan

// One backend allocation. address == gpuAddress(buffer) (location().offset is relative to it).
struct Allocation {
    uint64_t id = 0;  // unique for the device's life: a memory identity
    uint64_t buffer = 0, address = 0;
    std::byte* cpu = nullptr;  // mapped kinds
    uint64_t bytes = 0;  // 0: a plane of another API's memory (BackendImpl::importPlane), whose free gives none back
    MemKind kind = MemKind::Scratch;
    // Memory a call made and never published, going to its free because that call was refused or undone: its release
    // is no memory coming back to anyone who waits (BackendImpl::releasedSpeculative). Only the core sets it; a backend
    // reads it at free() and carries it to the release. Beside `kind`, in its padding: the record's size is unchanged.
    bool speculative = false;
    uint64_t texture = 0;  // a texture allocation (BackendImpl::allocateTexture): the backend's texture object
};

// One upload of a submission's head: a staged copy into a resident range.
struct UploadRec {
    uint64_t range = 0;    // the range's allocation id (its memory identity)
    uint64_t offset = 0, bytes = 0;
    std::string label;
    Allocation staging, target;  // the copy's source (staging) and destination (the range's memory)
    bool texture = false;        // the target is a texture: the staging bytes are its level 0, rows tightly packed
    TextureDesc desc;
};

// Where and how a texture lives in an arena that holdsTextures (BackendImpl::footprint). `apart`: the driver places it in none.
struct TextureFootprint {
    uint64_t bytes = 0, align = 1;
    bool apart = false;
};

// What a pass's work names of one of its slots, as the backend records it.
struct SlotView {
    uint64_t buffer = 0, offset = 0, address = 0, bytes = 0;  // a byte slot (buffer 0: no memory)
    uint64_t texture = 0;                                      // a texture slot: the backend's texture object
    TextureDesc desc;
    bool isTexture() const { return texture != 0; }
};

const char* formatName(Format);  // for a refusal's words (names.cpp)

// One attachment of a render pass, resolved.
struct AttachmentView {
    SlotView slot;
    Attachment att;
    bool depth = false;
    bool kept = false;  // its use is a Read: the pass leaves it as it was
    // Its sample 0 written to `resolve` as the pass ends (Attachment::resolve).
    bool resolves = false;
    SlotView resolve;
    // Poison (DeviceOptions::poison, and fillLives): a Write that discards clears to the pattern instead.
    bool poisonClear = false;
    uint32_t poisonPattern = 0;
};

// A pass as the core opens it: the commands lowered for it (BeginEncoder and Barrier, then its Pass command), and what
// the backend needs to record it. Copy, Fill, HandOff and Timestamp are recorded whole by NativeList::open; Compute,
// Render and Native passes stay open for their work until NativeList::close.
struct PassOpen {
    PassKind kind = PassKind::Compute;
    uint32_t pass = 0;
    std::span<const Command> lowered;
    // Render (and a Native render pass): attachments and the render area (width 0: the whole target).
    std::vector<AttachmentView> attachments;
    RenderArea area;
    uint32_t tileWidth = 0, tileHeight = 0;  // Render: its tiles (PassDecl); 0: the driver's choice
    // Render: the pass suspends at its end (the next list resumes it), or resumes the previous list's suspended pass
    // (detail::continueRenderPass, a test-only hook): the backend begins it with the API's suspending or resuming
    // option, and nothing is recorded between the two.
    bool suspending = false, resuming = false;
    Encoder nativeEncoder = Encoder::None;  // Native: the encoder kind its uses imply
    // Copy: from `src` at srcOffset to `dst` at dstOffset, `size` bytes (texture copies: level `level`, rows of
    // `bytesPerRow`). Fill: `size` bytes of `dst` at dstOffset, of the 32-bit `value`.
    SlotView src, dst;
    std::vector<SlotView> surfaces;  // HandOff: the surfaces' slots it names
    uint64_t srcOffset = 0, dstOffset = 0, size = 0;
    uint32_t level = 0, bytesPerRow = 0, value = 0;
    // Slots filled with a pattern before the pass's work and after it, each time between two full barriers
    // (DeviceOptions::fillLives).
    struct Filled {
        SlotView slot;
        uint32_t pattern = 0;
    };
    std::vector<Filled> fillBefore, fillAfter;
    // The texture objects whose contents are dead from the lowered dependency marked Barrier::queue on: the images its
    // recording has in the queue's memory, whose transition out of UNDEFINED is that dependency's.
    std::span<const uint64_t> dead;
    // And those that begin at the one marked Barrier::begins: images in memory that other slots of the recording had before.
    std::vector<uint64_t> begins;
};

// A Build pass's work as the backend records it (gpu.h, Rays), checked and resolved by the core. A structure is a
// range of its slot's memory, named the same way (`slot`, `offset`, `bytes`, `top`) wherever it is named.
struct StructureView {
    SlotView slot;
    uint64_t offset = 0, bytes = 0;
    bool top = false;
};
// Bytes a build reads or scratches: `offset` into `slot` (a slot's memory, or a pinned range's).
struct BuildBytes {
    SlotView slot;
    uint64_t offset = 0;
    uint64_t address() const { return slot.address + offset; }
};
struct TriangleView {
    BuildBytes vertices, indices, transform;
};
struct BottomView {
    const StructureDesc* desc = nullptr;
    std::vector<TriangleView> triangles;
    StructureView into;
    std::optional<StructureView> from;  // a refit's
    BuildBytes scratch;
};
struct TopView {
    const StructureDesc* desc = nullptr;
    StructureView into;
    BuildBytes scratch, records;
    std::byte* recordsCpu = nullptr;  // where the backend writes the records; null: the graph's passes wrote `count`
    uint32_t count = 0;
    std::span<const Instance> instances;
    std::span<const StructureView> structures;  // one an instance, or all that the records may name
};

// A command list's native recording, made by the backend on the thread that records the list and used by that thread
// only. It lives until the submission that carried it has completed (the core holds it in its SegmentRec), or until the
// recording is dropped or refused before submitting it.
class NativeList {
public:
    virtual ~NativeList() = default;
    // A pass the backend cannot open (a driver refused what it needs, not a lost device) is noted (noteRefusal) and
    // left unbegun; the core refuses the recording.
    virtual void open(const PassOpen&) = 0;
    virtual void dispatch(Pipeline&, const void* push, uint32_t pushBytes, uint32_t x, uint32_t y, uint32_t z) = 0;
    virtual void dispatchIndirect(Pipeline&, const void* push, uint32_t pushBytes, const SlotView& args,
                                  uint64_t offset) = 0;
    virtual void draw(Pipeline&, const void* push, uint32_t pushBytes, uint32_t vertices, uint32_t instances) = 0;
    virtual void drawIndirect(Pipeline&, const void* push, uint32_t pushBytes, const SlotView& args,
                              uint64_t offset) = 0;
    virtual void cull(CullFaces) {}  // in a Render pass alone
    // `count` uint32 indices at `offset` bytes into `indices` (its buffer, offset and extent as the core resolved them:
    // a pinned Index range's, checked to hold them), a triangle list, base vertex, first index and first instance 0.
    virtual void drawIndexed(Pipeline&, const void* push, uint32_t pushBytes, const SlotView& indices, uint64_t offset,
                             uint32_t count, uint32_t instances) = 0;
    // The open Render pass's tile kernel, one thread a pixel of its tiles. Only a backend whose facts give tiles is asked.
    virtual void tile(Pipeline&, const void* push, uint32_t pushBytes, uint32_t width, uint32_t height) {
        (void)push, (void)pushBytes, (void)width, (void)height;
    }
    // Rays: the open Build pass's work, and the value a shader's DescriptorHandle takes for a top-level structure, which
    // the list keeps until its submission has ended. Only a backend whose facts say RayFacts::enabled is asked. What the
    // driver refuses is noted (noteRefusal), and the core refuses the recording.
    virtual void buildBottom(std::span<const BottomView>) {}
    virtual void buildTop(const TopView&) {}
    virtual void references(std::span<const StructureView>, std::byte* to) { (void)to; }  // a uint64 each
    virtual void compactedSizes(std::span<const StructureView>, const BuildBytes& to) { (void)to; }
    virtual void compact(const StructureView& from, const StructureView& into) { (void)from, (void)into; }
    virtual uint64_t structureHandle(const StructureView&) { return 0; }
    virtual void* native() = 0;  // the open Native pass's encoder or command buffer
    virtual void close() = 0;    // the open pass ends
    virtual void end() = 0;      // the list ends: every pass recorded
};

struct ListContext {
    uint64_t recording = 0;
    uint32_t list = 0;
    std::shared_ptr<const PassGraph> graph;
};

// One segment as submitted: its graph, the memory each slot is bound to, the resident memory its recording pinned,
// and the commands of each list, then those after the segment's last list.
struct SegmentRec {
    uint64_t recording = 0;
    uint64_t frame = 0;
    uint32_t segment = 0;
    std::shared_ptr<const PassGraph> graph;
    std::vector<Location> slotPlace;   // per slot: the backend buffer and offset of its memory (buffer 0: none)
    std::vector<uint64_t> pinned;      // allocation ids of the resident ranges pinned when it was submitted, one by one
    std::vector<std::shared_ptr<const std::vector<uint64_t>>> pinnedGroups;  // and of those pinned together
    std::vector<std::vector<Command>> lists;
    std::vector<Command> end;
    std::vector<std::shared_ptr<NativeList>> native;  // per list: its native recording (null on the trace device)
    // Per slot, whether it is in the queue's memory (gpu.h); null: none is. For who reads what is recorded.
    std::shared_ptr<const std::vector<uint8_t>> inQueue;
    std::shared_ptr<const Derivation> derived;  // for the same: with the dependencies that shared memory adds
};

// A staged copy recorded into a command buffer of its own at Staged::commit, on the caller's thread (NX3): a submission
// only attaches it, ahead of every segment. It gives its command buffer back when the last reference goes (after the
// submission that carried it has ended, or at once if none did).
class NativeUpload {
public:
    virtual ~NativeUpload() = default;
};

// Whose timestamp: a submission can hold several recordings, whose passes are counted from 0 in each.
struct StampKey {
    Serial serial = 0;
    uint64_t recording = 0;  // SegmentRec::recording
    uint32_t pass = 0;
    auto operator<=>(const StampKey&) const = default;
};

struct SubmissionRec {
    Serial serial = 0;
    uint32_t queue = 0;  // 0: main; 1: transfer
    bool mark = false;   // no work (Device::mark)
    // Main queue: the upload batch at its head (BeginEncoder on Metal, the copies as Command::Pass with `pass` an index
    // into `uploads`, then the upload dependency). Transfer queue: the copies alone.
    std::vector<Command> head;
    std::vector<UploadRec> uploads;
    // Main queue: the copies as recorded at commit (backends that record them), in order, which a backend attaches
    // ahead of every segment in place of recording the head's copies and dependency.
    std::vector<std::shared_ptr<NativeUpload>> nativeUploads;
    // Transfer-queue submissions this one waits for (Vulkan), each at the stages that wait (the layer's stage bits; a
    // backend records them as the wait's stage mask).
    struct Wait {
        Serial serial = 0;
        uint32_t stages = 0;
    };
    std::vector<Wait> waits;
    std::vector<SegmentRec> segments;
};

// A recording as record placed it, for a backend that judges it (BackendImpl::judgePlaced).
struct Placed {
    uint64_t recording = 0;
    const PassGraph& graph;
    const Derivation& derived;        // with the dependencies that shared memory adds
    std::span<const Location> places;  // per slot; buffer 0: not yet bound, or not the frame's
    SyncMode sync = SyncMode::Derived;
    Mutation mutation = Mutation::None;
};

class Core;

class BackendImpl {
public:
    virtual ~BackendImpl() = default;
    virtual DeviceFacts facts() const = 0;
    // True only for the trace device's backend, which runs no kernel (detail::waiveIndirectHangRule).
    virtual bool runsNoKernel() const { return false; }
    // Every recording whose frame-local slots have their memory, under the device's lock: told only where runsNoKernel.
    virtual void judgePlaced(const Placed&) {}
    // Whether it was opened to report a shader's access past the end of its memory (DeviceOptions::guard).
    virtual bool guards() const { return false; }
    // What a structure takes (Device::structureSizes), checked by the core; asked only where RayFacts::enabled.
    virtual StructureSizes structureSizes(const StructureDesc&) const { return {}; }
    // Whether it begins a render pass suspending or resuming (PassOpen::suspending, ::resuming; detail::
    // continueRenderPass): Vulkan's dynamic rendering and Metal 4 can; the trace device models it.
    virtual bool suspendsRenderPasses() const { return false; }
    // False when the device refuses the memory (a refusal after admission: the caller reports it by name). An arena
    // that holdsTextures is memory that textures are placed in (placeTexture): where the facts name a border, one
    // allocation to the core however many memories the backend makes of it.
    virtual bool allocate(MemKind, uint64_t bytes, Allocation& out) = 0;
    // A texture of its own memory (a resident texture, a surface's, a product's that lies apart): out.texture is
    // its object. By default the trace device's: `allocate` of its byte size.
    virtual bool allocateTexture(MemKind kind, const TextureDesc& d, Allocation& out) {
        return allocate(kind, textureBytes(d), out);
    }
    // A texture over plane `plane` of memory another API owns (import.h; `object` is the backend's to know: an
    // IOSurfaceRef on Metal), kept alive by the texture. `out` is its allocation, of 0 bytes: free() releases the
    // texture and no memory. Empty when made, else why this device does not take the plane.
    virtual std::string importPlane(void* object, size_t plane, const TextureDesc&, Allocation& out) {
        (void)object, (void)plane, (void)out;
        return "this device imports no memory";
    }
    // Called only by the core's reclaim step (or at shutdown), for memory no submission of the core's holds: the
    // backend keeps nothing back (the core's pools are the only ones). 0 when it is freed. Otherwise the backend still
    // needs it and nothing was freed: the serial after whose delivery it may be asked again (Vulkan: an image the head
    // of a submission that does not hold it initialises, or memory under one). Deciding and freeing are one
    // step of the backend's, so no submission can come to name it in between.
    virtual Serial free(const Allocation&) = 0;
    // Surfaces for another API (export.h): whether MemKind::Surface buffers are made exportable, and one's memory as a
    // new file descriptor (fd -1: refused by the driver, or no such memory).
    virtual ExportFacts exportFacts() const { return {}; }
    virtual ExportedPlane exportMemory(const Allocation&) { return {}; }
    // Bytes of device memory the backend has actually released, moved where the release happens (a free answered 0
    // that releases at once; Metal: a removal parked in the residency set, when it is released), by releasedHere. A
    // backend that does not move it (countsReleases false) has the core count a free answered 0 as released.
    // `released` counts every byte released, speculative ones included; `releasedSpeculative` the subset whose
    // allocation was speculative (Allocation::speculative). Each release adds to `released` first, so a reader that
    // loads `releasedSpeculative` before `released` sees speculative <= released.
    std::atomic<uint64_t> released{0};
    std::atomic<uint64_t> releasedSpeculative{0};
    // A release, counted on the thread that made it as well: that thread publishes it to the core's waiters as it
    // takes the core's lock next (DeviceImpl::noteReleases: the reclaim step, a retire's free, a submission's end),
    // so a waiter it answers is called there and not on another thread that happened to take the lock first.
    // `speculative`: the released allocation's bit; the bytes go to both counts.
    void releasedHere(uint64_t bytes, bool speculative = false) {
        released.fetch_add(bytes, std::memory_order_release);
        if (speculative) releasedSpeculative.fetch_add(bytes, std::memory_order_release);
        if (tlReleased.backend != this) tlReleased = TlReleased{this, 0, 0};
        tlReleased.bytes += bytes;
        if (speculative) tlReleased.speculative += bytes;
    }
    // This thread's releases on this backend not yet published (taken: zeroed). speculative <= bytes.
    struct Released {
        uint64_t bytes = 0, speculative = 0;
    };
    Released takeReleasedHere() {
        if (tlReleased.backend != this) return {};
        const Released r{tlReleased.bytes, tlReleased.speculative};
        tlReleased = TlReleased{nullptr, 0, 0};
        return r;
    }
    // This thread's releases on this backend not yet published, read without taking them.
    uint64_t releasedHereSoFar() const { return tlReleased.backend == this ? tlReleased.bytes : 0; }
    struct TlReleased {
        const BackendImpl* backend;
        uint64_t bytes;
        uint64_t speculative;
    };
    static inline thread_local TlReleased tlReleased{nullptr, 0, 0};
    virtual bool countsReleases() const { return false; }
    // The end of a reclaim step: the frees take effect (Metal: the residency set's removals are committed, which a
    // freed buffer leaves only then). Only the reclaim step calls it.
    virtual void reclaim() {}
    virtual ResidencyStats residencyStats() const { return {}; }
    virtual FeedbackHold feedbackHold() const { return {}; }
    // A texture placed in an arena that holdsTextures: its size and alignment there. A multisampled description the
    // facts deny (msaaRefusal) is answered with its plain bytes without asking the driver: no promise it can be made
    // (Device::need).
    virtual TextureFootprint footprint(const TextureDesc& d) { return {textureBytes(d), 1}; }
    // Makes the texture object of a texture slot placed at `offset` of `arena` (arena.id 0: a transient texture with no
    // memory, on apple_tile). 0 when the device refuses it. Released by unplaceTexture once no recording binds it.
    virtual uint64_t placeTexture(const Allocation& arena, uint64_t offset, const TextureDesc&) {
        return (arena.id << 32) + offset + 1;
    }
    // The same in a chunk of the queue's memory, which work in flight may be using: the backend initialises nothing, and
    // each recording that uses the texture tells its contents dead where it orders itself (PassOpen::dead).
    virtual uint64_t placeInQueue(const Allocation& arena, uint64_t offset, const TextureDesc& d) {
        return placeTexture(arena, offset, d);
    }
    // An idle chunk becomes the queue's: what the backend still owes the textures in it at a submission's head goes.
    virtual void becomesQueue(const Allocation&) {}
    virtual Serial unplaceTexture(uint64_t) { return 0; }  // answers as free does
    // Whether the memory of a placed texture that nobody will use again may take another now: nothing that was submitted
    // and has not ended, nor what waits for the next submission, names it. A look under the backend's lock, no driver
    // call; also under the core's. True for one unplaced already.
    virtual bool textureClear(uint64_t) { return true; }
    // A placed texture the core kept and binds again, in another frame or to another slot: its contents are dead, and
    // its first use is told so (Vulkan: a transition from UNDEFINED at the head of the next submission, as for a new
    // image; Metal: nothing more than the first use's load action, a clear or a discard, NX4 rule 3).
    virtual void reuseTexture(uint64_t) {}
    // The table entry of a resident texture (TableIndex: the Vulkan descriptor index; on Metal an entry of the layer's
    // table of resource ids), released when the texture's memory is. Called outside the core's lock, from any thread
    // allocating a resident texture at once with others: a backend hands each entry out once (under its own lock, or
    // atomically). kNoTableIndex: none left (a full table), and the core refuses the texture.
    virtual TableIndex tableEntry(const Allocation&) { return tableNext_.fetch_add(1, std::memory_order_relaxed); }
    virtual void releaseTableEntry(TableIndex) {}
    // Where a shader reads a TableIndex's handle (Device::tableAddress).
    virtual uint64_t tableAddress() const { return 0; }
    // Device::samplerHandle: by default the sampler's place in the global table's first binding, as on Vulkan.
    virtual uint64_t samplerHandle(const SamplerDesc& s) const { return samplerIndex(s); }
    virtual ValidationState validationState() const { return {}; }
    // A list's native recording; null records nothing (the trace device).
    virtual std::unique_ptr<NativeList> list(const ListContext&) { return nullptr; }
    // Starts reporting the system's memory level (Core::systemMemory), where the backend hears it: the level now, then
    // each change until shutdown. Called once, as the core is ready for it.
    virtual void watchSystemMemory() {}
    // What the system now lets this process hold of the heap the GPU's own memory comes from, what the process holds of
    // it (this device and everything else in it), which kinds of the layer's memory are of that heap (one bit a MemKind)
    // and the heap's size, where the driver tells; none where it does not. Each reclaim step asks, holding no lock.
    struct MemoryBudget {
        uint64_t budget = 0, used = 0;
        uint32_t kinds = 0;
        uint64_t heap = 0;
    };
    virtual std::optional<MemoryBudget> memoryBudget() { return std::nullopt; }
    virtual bool tellsMemoryBudget() const { return false; }  // whether memoryBudget answers; asked under the core's lock
    // Before the core's state goes: every submission made has finished and been reported, and no backend thread calls
    // into the core again.
    virtual void shutdown() {}

    // For the battery (palladion/gpu/testkit.h), not for rendering.
    enum class Hook : uint8_t {
        FailSubmission,        // the next submission is reported failed by the device (its verdict, counted)
        LoseCompletionSignal,  // the next submission never signals its completion (the watchdog's case)
        DropFeedback,          // Metal: the next submission's commit feedback is ignored (the feedback bound's case)
        LoseDevice,            // the device is lost as the next submission completes: the loss path
        LoseDeviceUnknownResult,  // as LoseDevice, learned from a wait failing with a result not named (Vulkan only)
        RefuseSubmission,         // the queue refuses the next submission's batch (Vulkan only: a loss)
        DropSubmission,           // the trace device: the next submit returns without taking its submission (the
                                  // core's take check; not in testkit.h, a defect no real backend has)
        ThrowSubmission,          // the trace device, Metal and Vulkan: the next submit throws before taking its
                                  // submission, before any commit (a submit that throws ends the process; not in
                                  // testkit.h)
        ThrowSubmissionAfterCommit,  // Metal: the next submit throws after its commits, before their completion signal
        LoseObservedEnd,  // the end-time observer's next wait fails, nothing outstanding (Vulkan only: a loss)
        LoseCounterRead,  // the next read of the completion counter outside a wait fails, nothing outstanding (Vulkan:
                          // the stall watchdog's, every 250 ms; the trace device: at once): a fault outside a wait
        FailStructure,    // Vulkan and the trace device: the next structure a Build pass makes is refused as a driver out of
                          // memory would (the recording is refused; not in testkit.h)
        FailTextureView,  // Vulkan: the next view creation, a texture's or a render pass's attachment's, fails as a
                          // driver out of memory would (the texture, or the recording, is refused; not in testkit.h)
        PoolAllocatorBeforeItsCommandBuffers,  // Metal: the next submission's completion gives each allocator back
                                               // before its command buffers, the order before the allocator's rule
    };
    // Each backend names the hooks it has in a switch with no default, and refuses every other one: a hook added here
    // is refused (and warned of, -Wswitch) until a backend names it.
    virtual bool armNext(Hook) { return false; }
    // The instrumented arm's: from now on, report the host time the device ended each submission (backendFinished's
    // hostEndNs) from an observer that is not the delivering thread, so the time is right while a hook runs. A backend
    // that reports it always (Metal's commit feedback, a running trace device) does nothing here.
    virtual void observeDeviceEnds() {}
    // Metal: the observer's stamp less the backend's own end time, per submission both timed (ns, signed; the last
    // 65,536): how late a wait-only observer's wake is, the figure Vulkan's observer cannot measure. Empty elsewhere.
    virtual std::vector<int64_t> observerLateness() const { return {}; }
    virtual uint64_t fullBarriers() const { return 0; }  // full dependencies recorded (Oracle's; none under Derived)
    virtual uint64_t bufferAddress(uint64_t) { return 0; }  // the API's address of a buffer object
    virtual std::string manifest() const { return "{}"; }  // the capability manifest (JSON)
    struct CacheStats {
        uint64_t hits = 0, misses = 0, offeredMisses = 0;  // the last: Device::PipelineCounts::missed
        uint64_t frontEnds = 0, frontEndNs = 0;
        uint64_t hitBuilds = 0, hitBuildNs = 0, missBuilds = 0, missBuildNs = 0;
        uint64_t archiveLookups = 0, archiveLookupNs = 0;
        uint64_t driverNs = 0;
        bool initialReported = false, initialAccepted = false;  // testkit::CacheStats' initial fields
        uint64_t initialBytes = 0, initialHeldBytes = 0;
    };
    virtual CacheStats cacheStats() const { return {}; }
    virtual const void* nativeHandles() const { return nullptr; }  // Vulkan: a VulkanHandles (testkit.h)
    // Records a staged copy (`lowered`: the copy as Command::Upload with `pass` 0, then its dependency) into a command
    // buffer of its own, on the calling thread (Staged::commit), concurrently with any other call. Null: the backend
    // records the head's copies at submit (the trace device).
    virtual std::shared_ptr<NativeUpload> recordUpload(const UploadRec&, std::span<const Command> lowered) {
        (void)lowered;
        return nullptr;
    }
    // Metal: a recent completed submission's commits, each its GPU start and end in host seconds (its feedback).
    virtual std::vector<std::pair<double, double>> commitTimes(Serial) const { return {}; }
    // The submissions it has recorded timing work for (Vulkan: a submission's own timestamp writes; testkit.h).
    virtual uint64_t submissionTimingWork() const { return 0; }
    // Objects removed from the residency set and still held by the backend (Metal, item G; testkit.h).
    virtual uint64_t removalsHeld() const { return 0; }
    // Command buffers it put back for reuse that were never committed (Metal; testkit.h): 0 unless a defect.
    virtual uint64_t commandBuffersRecycledUncommitted() const { return 0; }
    // The command allocator's rule (Metal under validation; testkit.h, AllocatorRule): its counts, and the testing hold
    // of the command buffers it gives back (false where there is none).
    struct AllocatorRuleCounts {
        uint64_t pooledWithLive = 0, takenWithLive = 0, waited = 0, waiting = 0;
    };
    virtual AllocatorRuleCounts allocatorRule() { return {}; }
    virtual bool holdCommandBuffers(bool) { return false; }
    // The message id of each validation error the backend raised, in the order raised, the first 16 kept (Vulkan's
    // pMessageIdName; empty elsewhere): the error's text stays as the driver gave it, its id a field beside it.
    virtual std::vector<std::string> validationErrorIds() const { return {}; }
    // Records and commits a submission; never blocks. Reports its end through Core::backendFinished. Called outside
    // the core's lock, by one submitter at a time and in serial order, concurrently with every other call of the
    // backend's (allocations, frees, lists recorded on other threads, recordUpload, the completion thread). Before it
    // returns it has taken the submission, on every path that returns: it stores the serial in
    // lastSubmitted, on the calling thread, and the core checks that it did as submit returns.
    virtual void submit(const std::shared_ptr<const SubmissionRec>&) = 0;
    // Under SyncMode::Oracle, after submit: returns once the submission has ended (Core::backendFinished called).
    virtual void drain(Serial) = 0;
    virtual std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&, std::string& error) = 0;
    virtual std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&, std::string& error) = 0;
    // Only a backend whose facts give tiles is asked.
    virtual std::shared_ptr<Pipeline> tilePipeline(const TilePipelineDesc&, std::string& error) {
        error = "the backend has no tile kernels";
        return nullptr;
    }
    // The value a shader's DescriptorHandle<T> takes for a texture object (sampled, or storage).
    virtual uint64_t textureHandle(uint64_t texture, bool storage) = 0;
    // A Timestamp pass's value, once its submission completed: 0 for none (refused), kTimestampNotYet while its check
    // waits (Recording::timestamp); asked again for one not yet, under the device's lock.
    virtual uint64_t timestamp(const StampKey&) = 0;

    Core* core = nullptr;
    // The last serial the backend took (submit, above): written only by submit, on the submitting thread, so it only
    // grows, and a completion, however fast, never moves it. The core reads it on the same thread as submit returns.
    std::atomic<Serial> lastSubmitted{0};
    // Stored by the core as it makes and delivers submissions; read by the backend's watchdog with no lock (DeliveryWatch).
    DeliveryProgress delivery;

private:
    std::atomic<TableIndex> tableNext_{0};
};

// Why a device with these options is not made before any backend opens (a mutation outside the battery's script), or
// empty.
std::string mutationRefusal(const DeviceOptions&);

// The device made over a backend (the trace device's and, from M2, Metal's and Vulkan's), of the class its facts
// report, or of `forced` (the trace device, whose test gives the class). Null, with `error`, for no class.
std::unique_ptr<Device> makeDevice(std::unique_ptr<BackendImpl>, const DeviceOptions&, std::string* error,
                                   std::optional<DeviceClass> forced = std::nullopt);

// ---------------------------------------------------------------------------------------------------------------------
// The core's entry points for backends and test hooks
// ---------------------------------------------------------------------------------------------------------------------

// How short of memory the system says it is, every program's use counted (BackendImpl::watchSystemMemory).
enum class SystemMemory : uint8_t { Normal, Warning, Critical };

class Core {
public:
    virtual ~Core() = default;
    // The system's level now, from a thread of the backend's that holds no lock of its own: what idle memory waits for
    // changes with it (gpu.h, "Release").
    virtual void systemMemory(SystemMemory) = 0;
    // A submission ended on the GPU: cleanly, or with the errors the backend found in it, each counted as an incident
    // of its own against it (the device's verdicts: on Metal each error a commit's feedback reported; a timestamp the
    // device did not write; Incident's source, domain, code, codeName and text, the rest the core's). Its GPU start
    // and end in nanoseconds where the device timed it (0: unknown). `hostEndNs`: when the device ended it, on the
    // steady clock, where the backend knows (Metal's commit feedback; a running trace device; 0: unknown), so that the
    // delivering thread's account (Instruments) counts from the end, not from when the completion thread got to it. One
    // call per completion, so a completion takes the device's lock once.
    virtual void backendFinished(Serial, std::span<const Incident> errors, uint64_t gpuStartNs = 0,
                                 uint64_t gpuEndNs = 0, uint64_t hostEndNs = 0) = 0;
    // A backend or validation error (Incident's source, domain, code, codeName and text; the core gives its id and
    // scope): counted against the submission this thread is making, else the recording whose list this thread is
    // recording, else every outstanding submission of work (and the next one if none is).
    virtual void raise(Incident error) = 0;
    // A backend's error of its own, as text (source Backend, domain Layer, LayerRule::BackendRefused), scoped as raise.
    void raise(const std::string& what) {
        Incident e;
        e.source = IncidentSource::Backend, e.domain = IncidentDomain::Layer;
        e.code = int64_t(LayerRule::BackendRefused), e.codeName = layerRuleName(LayerRule::BackendRefused);
        e.text = what;
        raise(std::move(e));
    }
    // Testing (testkit::raiseUnscoped, TraceDevice::raiseUnscoped): an error counted with no scope whatever the calling
    // thread is doing, as a validation message on a driver thread or a late callback is.
    virtual void raiseUnscoped(Incident error) = 0;
    // An encoder surface of these planes in memory the backend allocates (the trace device's; M5's testing::surfaces).
    // Refused (null): Wait (the surface budget or the device refused it: the ticket its caller passes to whenRoom) or
    // Never (more than the surface budget can ever hold, the device's final refusal, or a plane DeviceFacts::msaa does
    // not state: msaaRefusal, named in SurfaceAnswer::what, which raises no error).
    virtual SurfaceAnswer makeSurface(std::vector<PlaneDesc>, std::string label, Lineage retryOf = {}) = 0;
    // A surface over another API's memory (import.h): the live one of the same `key`, else a new one, charged `bytes`
    // to the surface budget. Refused (null): Wait (the budget's room), Never (more than the budget can ever hold), or
    // Never with SurfaceAnswer::what (a plane the backend does not take). It makes no device memory, so it passes no
    // gate and raises no pressure.
    struct SurfaceImport {
        uint64_t key = 0;  // the memory's identity, unique while the backend keeps it alive (an IOSurfaceID)
        void* object = nullptr;
        uint64_t bytes = 0;
        std::vector<PlaneDesc> planes;  // textures
        std::string label;
    };
    virtual SurfaceAnswer importSurface(SurfaceImport) = 0;
    // The CPU's view of a frame-local, product or surface slot of a recording (mapped memory; the trace device's
    // memory is all mapped): where a test writes what the GPU would have.
    virtual std::span<std::byte> slotBytes(Recording&, uint32_t slot) = 0;
    // The frame pool of the frame budget's root.
    virtual FramePoolStats framePool() const = 0;
    virtual ProductMemoryStats productMemory(const Budget&) const = 0;  // of the root it is under
    virtual CompletionStats completions() const = 0;
    virtual ReclaimStats reclaimStats() const = 0;
    // The system's memory level as the backend last reported it (BackendImpl::watchSystemMemory); none before a report.
    virtual std::optional<SystemMemory> systemMemoryHeard() const = 0;
    // For tests (testkit::park): a thread that reaches an armed point stays there until the point is released. The
    // backend's queue submission (just before BackendImpl::submit) and the device allocation of a new pool chunk; the
    // backend's pipeline creation (just before BackendImpl::computePipeline or ::renderPipeline), where only the first
    // thread to arrive is held: its test needs a second creation to pass the same point while the first is held. The
    // gap in Core::backendFinished between marking a submission finished and pumping its delivery, where another
    // deliverer (mark, another completion) may take the delivery. The other points hold every arrival.
    // Create: before a creation's driver call; Made: after it (refused or made), before the lock is taken again.
    // Freed: the reclaim step's frees made, before it takes the lock again. Driven: a creation's driver call returned,
    // before the core counts what it made.
    // Claimed: a chunk made for a call's retry (makeChunk) published under the lock, the lock released, the retry not
    // yet begun. Reserved: a placement's fresh chunk reserved in its pool (takeChunk), its make (makeChunk) not begun.
    // Exiting: a placement call's retries done (the exit armed, if anything was met), its exit's hold not yet taken.
    // GroupCheck: a group's ranges read for a pin of it, that they were all Published not yet kept.
    // PassRefused: a pass's open refused for memory by the driver, its refusal not yet recorded under the lock.
    enum class ParkPoint : uint8_t {
        Submission, Growth, Delivery, PipelineCreate, Finished, Commit, Pin, Create, Made, Freed, Driven, Claimed,
        Reserved, Exiting, PassRefused, Freeing, GroupCheck,
    };
    virtual void armPark(ParkPoint) = 0;
    virtual bool waitParked(ParkPoint, uint32_t ms) = 0;  // a thread is held there
    virtual void releasePark(ParkPoint) = 0;              // it goes on, as does any later arrival
};

// The device's core, for its backend and for tests.
Core& coreOf(Device&);
// The device's backend, for the battery's hooks and export.cpp.
BackendImpl& backendOf(Device&);
// A surface's plane from its device's backend (export.h, exportFd).
ExportedPlane exportPlane(Surface&, size_t plane);
// The answer that nothing will ever serve (Refusal::never), for a refusal made before the core is asked.
Refusal neverRefusal();
// Testing: `a` freed as the reclaim step frees a retired allocation (the backend asked, and the release counted by the
// core for a backend that does not count its own), with no lock of the layer's held. The serial the backend answered
// (0: freed), and `a` replaced by what the core keeps to ask again (none once freed). For an allocation the test made
// on the backend itself, so the core's own accounting never held it.
Serial freeAsReclaimed(Device&, Allocation& a);
// Testing: the fills' and copies' byte ranges a recording tracks for unguarded bump headers.
size_t trackedByteWrites(Recording&);
// Testing: credits past what a budget had charged (a core bug; a build with assertions aborts at the first).
uint64_t budgetUnderruns(Device&);
// A backend's reason for refusing what the calling thread asked it to make (an allocation, a texture, a view), noted on
// that thread before it answers false; the core takes it into the refusal's text. `memory`: the driver was out of
// memory, which the core reports as physical (RefusalKind::Physical) where it has no kind of its own for the refusal.
void noteRefusal(std::string why, bool memory = false);
std::string takeRefusal(bool* memory = nullptr);
// Testing: the readers of carried slots a frame retains (its kept slots' and its live recordings' bindings').
size_t retainedReaders(Frame&);
// Testing (the frame pool's room cases, tests/core_test.cpp): a root's frame pool as the layer sees it under its
// lock. `retiring`: its chunks whose free has started (the reclaim step frees them; counted as returned room by the
// decision). `growing`: chunks reserved and not yet made.
struct PoolChunkView {
    MemKind kind = MemKind::Scratch;
    uint64_t bytes = 0, id = 0;
};
struct PoolView {
    uint64_t limit = 0, held = 0, retiring = 0, growing = 0;
    std::vector<PoolChunkView> idle, claimed, retiringChunks;
};
PoolView poolView(Device&, Budget& root);
// Testing: the marked changes under a budget's root so far (gpu.h, "Release", "Room"), which call its admission
// tickets.
uint64_t roomMarks(Device&, Budget&);
// Testing: the device's pressure as the fourth form keeps it (gpu.h, "Room"): whether it is gated, whether the gate is
// available, whether nothing can come back (E6), the recoveries completed (the cohort, E5) and the non-speculative
// return generation (E2). What a harness watches to tell the bounded events that call a ticket with no memory returned.
struct PressureView {
    bool gated = false, available = true, nothingBack = false;
    uint64_t cohort = 0, returnGen = 0;
};
PressureView pressureView(Device&);
// Testing: a frame's waiting as the stall reads it: whether it waits on a refusal of its own, whether it was told (a
// stall's AHolderEnds, or called at its edge), whether the lineage of its recorded chunk is held (the gate form), and
// the recovery cohort its Device record carries (needplan::kNoCohort: none, or no Device record).
struct FrameWaitView {
    bool waiting = false, told = false, lineageHeld = false;
    uint64_t cohort = ~uint64_t(0);
};
FrameWaitView frameWaitView(Frame&);
// Testing: how many of the device's frames wait by the one definition (the stall judgement's fast path reads it).
uint64_t waitingFrames(Device&);
// Testing: a Budget ticket on `b`'s root as its marks stand now, as a refusal under `b` would give one: what a harness
// that only watches room come back waits on (Budget::whenRoom).
RoomTicket rootTicket(Device&, Budget& b);
// Testing: how many credits that made room this thread has made, on any device.
uint64_t creditsOnThisThread();
// Testing: whether any thread holds the device's lock (no callback of the layer runs under it), asked from another
// thread.
bool deviceLockHeld(Device&);
// Testing, for the symbolic checker's witnesses alone (tests/symcheck_test.cpp): a mutated device records a use at
// kStageIndirect of a slot a pass writes, which the hang rule refuses (gpu.h, Mutation), so that the checker can judge
// what the mutation drops on the way to it. Only on a trace device, which runs no kernel: on any other device it ends
// the process by name.
void waiveIndirectHangRule(Device&);
// Testing, for the life-cycle check's comparison run alone (tests/lifecycle_test.cpp): off, a reader bound to a product
// generation the product's state marks Failed is no longer empty at submit unless that generation was replaced or its
// last write is known bad, so it runs on the path a dependency found bad at completion takes.
void setFailedGenerationEmpty(Device&, bool);

// The encoder cost row's stand-in for a Native pass's own work (tests/battery/encoder_cost_test.cpp, which alone calls
// it): the list's own dispatch of `p`, `groups` wide, recorded into the open Native pass `e`'s borrowed encoder exactly
// as PassEncoder::dispatch records it (the pushed block bound through the list's table), and unchecked.
void dispatchInNativePass(PassEncoder& e, Pipeline& p, const void* push, uint32_t pushBytes, uint32_t groups);

// The encoder cost row's arm for a boundary inside a suspended render pass (tests/battery/encoder_cost_test.cpp; item
// B.1 of the plan's M3, on the coordinator's four conditions): list `list`'s first pass resumes the render pass that
// list `list - 1`'s last pass suspends, as one pass drawn from two command buffers. Called on a fresh recording,
// before any of its lists opens a pass. Empty when accepted, else why not, by name: a device that cannot (or runs
// Oracle, or is mutated), no list before it, the two lists in different segments, either pass not a Render pass,
// different targets, a list resuming and suspending that is not one pass. Then the core refuses, by name, a
// dependency that would be recorded between the two (what the instance orders itself, target writes before target
// accesses, is dropped) when the resuming pass opens, and a resumption whose attachments or area differ from the
// suspended pass's (the same pass: its load and clear are the instance's) at the segment's submit; nothing refused
// reaches a driver's queue. Not part of gpu.h: the derivation and the list interface do not know it.
std::string continueRenderPass(Recording&, uint32_t list);

// testkit::hazardProof's run, which only it calls: `open` makes one device with `options` and the in-list mutation,
// permitted without PALLADION_GPU_MUTATIONS for that one call on this thread; the run records and submits one fixed
// graph on it (a fill of 4 KiB, then a copy of it to a Readback slot, in one list, their dependency dropped), waits,
// and closes the device. No other graph runs on it and the device does not outlive the call.
struct HazardRun {
    bool opened = false;
    std::string openError;       // !opened: why
    Backend backend = Backend::Vulkan;  // the device's (its facts)
    ValidationState validation;         // as the device reported it
    uint64_t errors = 0;         // counted on the device by the run
    std::string first;           // the first error's text (the submission's failure), if any
    std::string firstId;         // the first validation error's message id, where the backend gives one
};
HazardRun runHazardProof(const DeviceOptions& options,
                         const std::function<std::unique_ptr<Device>(const DeviceOptions&, std::string*)>& open);

}  // namespace palladion::gpu::detail
