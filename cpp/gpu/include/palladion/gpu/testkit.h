// The GPU battery's harness (pld_gpu_testkit, linked by GPU tests only; the plan's "What this child gives other
// children's tests"): a device of the executor the process was started for, under validation; the zero-error check;
// a case run under SyncMode::Derived and SyncMode::Oracle and compared; the poison mode's two runs; the capability
// manifest; and, for the battery, the backend's test hooks. cpp/gpu/testkit/run_battery.sh runs a test binary over
// the executors of its host, one process each, with the battery's watchdog and its refusal to start behind an earlier
// process of its own.
//
// It makes no mutated device: a mutation (gpu.h, Mutation) is the battery's own, under PALLADION_GPU_MUTATIONS=1,
// which only that script sets, with kernels that carry the mutation-safe mark.
#pragma once

#include "palladion/gpu/gpu.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace palladion::gpu::testkit {

// The executor this process runs on, as run_battery.sh names it in PALLADION_GPU_EXECUTOR: "metal", "kosmickrisp"
// (Vulkan on macOS), "vulkan" (a Linux GPU) or "lavapipe" (the CPU driver, M4). Unset: the host's default ("metal" on
// macOS, "vulkan" elsewhere). "trace-apple" and "trace-vulkan" are no GPU: a trace device of that class whose
// submissions complete on their own (trace::TraceDevice::running), on which a GPU test's flow runs on the CPU (its
// recordings, submissions, refusals, outcomes and memory) and nothing it computes is checked (runsKernels).
std::string executor();
// Whether the device runs kernels, as the device itself states it (the trace device's backend says it runs none): a
// case checks the bytes it reads back only where it does.
bool runsKernels(const Device&);
// Whether the device is in the guard mode (gpu.h, DeviceOptions::guard), which makes and frees a buffer for every slot,
// range and component: a case that counts those calls says nothing there.
bool guards(const Device&);
inline constexpr const char* kGuarded = "the guard mode makes and frees a buffer for every slot";
// A case that compares bytes a kernel, fill or copy writes against what the CPU knows they must be declares it
// (PLD_GPU_COMPARES_KERNEL_BYTES): on a device that runs no kernels it is a reported skip with this reason, and
// run_battery.sh, whose executors all run kernels, fails a run in which any case skipped for it.
inline constexpr const char* kRunsNoKernels = "this executor runs no kernels";
#define PLD_GPU_COMPARES_KERNEL_BYTES(device) \
    if (!::palladion::gpu::testkit::runsKernels(device)) GTEST_SKIP() << ::palladion::gpu::testkit::kRunsNoKernels
// Whether the executor runs on an Apple GPU (Metal, or KosmicKrisp): where the hang rule binds.
bool appleGpu();

// The options of a device of this process's executor, under its validation: Vulkan's Khronos layer with
// synchronisation validation and its shader-access heuristic, or Metal's debug layer and shader validation (read from
// the environment when the process started). PALLADION_GPU_API_VALIDATION_ONLY=1 (the script's pipeline-cache run on
// Metal) leaves the API's checks and asks for none of shaders: no shader validation on Metal, no guard on Vulkan, whose
// layer checks shaders for the guard alone. PALLADION_GPU_NO_VALIDATION=1 (the script's cost run) asks for none at all.
DeviceOptions options();
// A device of this process's executor with `o` (its backend, adapter and validation set from options() unless the
// caller set them). Null, with `why`, when none opens. The first device a process opens prints its header: the device,
// driver and API version as the device reports them.
std::unique_ptr<Device> open(DeviceOptions o = options(), std::string* why = nullptr);
// Opens one with `opts` as `dev`, or skips the test (fails it under PALLADION_REQUIRE_GPU=1, which the script sets).
#define PLD_GPU_OPEN(dev, opts)                                                          \
    std::string dev##Why_;                                                               \
    auto dev = ::palladion::gpu::testkit::open((opts), &dev##Why_);                      \
    if (!dev) {                                                                          \
        if (::palladion::gpu::testkit::required()) FAIL() << "no device: " << dev##Why_; \
        GTEST_SKIP() << "no device: " << dev##Why_;                                      \
    }                                                                                    \
    ::palladion::gpu::testkit::Drained dev##Drained_(dev)
// What a device opened by a test needs before it closes, after the case's recordings went: a wait for a mark, so a case
// that ends early, at a failed assertion, closes as the contract asks (gpu.h, Device) and reports its own failure. A
// failed mark is reported, unless the case has failed already (its own failure is the one to read).
void drain(std::unique_ptr<Device>& d);
// drain() as the guard's destructor runs it: declared after the device (PLD_GPU_OPEN declares one), or after any
// `std::unique_ptr<Device>` a test opens itself.
struct Drained {
    explicit Drained(std::unique_ptr<Device>& d) : d_(d) {}
    ~Drained() { drain(d_); }
    Drained(const Drained&) = delete;
    Drained& operator=(const Drained&) = delete;
    std::unique_ptr<Device>& d_;
};
bool required();

// The zero-error rule: no error counted on the device since it opened.
::testing::AssertionResult noErrors(const Device&);

// The directory the script gives for artifacts (PALLADION_GPU_ARTIFACTS/<executor>, created), or empty.
std::string artifacts();
// The capability manifest of the device (JSON: the backend's facts, features and limits, and its class), written to
// artifacts()/manifest-<kind>.json when there is a directory, <kind> the run's validation as the device reports it
// (shader-validation, api-validation, no-validation).
std::string manifest(Device&);
void writeManifest(Device&);
// The reason the manifest's exclusions give for `name` (what the executor cannot do that a case would test), or
// empty. A case that needs it skips naming it.
std::string exclusion(Device&, const std::string& name);

// A frame for `graph` alone: its need on this device, admitted on the frame budget. Null, with an ADD_FAILURE, when
// it is not admitted.
std::shared_ptr<Frame> admit(Device&, const PassGraph&);

// What a case captures: the bytes of the slots it reads back, in an order the case fixes.
using Captures = std::vector<std::vector<uint8_t>>;
// A case: records and submits its work on the device it is given, waits, and returns what it read back.
using Case = std::function<Captures(Device&)>;
// The case run on a device under Derived and on one under Oracle (each with `base`'s other options), compared
// capture by capture; each device ends with zero errors, the Derived one recorded no full dependency and the Oracle one
// some, and on each the case captured something, with a nonzero byte (else the comparison would be vacuous).
::testing::AssertionResult derivedEqualsOracle(const Case&, DeviceOptions base = options());
// The case run twice under the poison mode with two patterns. Equal when nothing read what it did not write and no
// pass leaned on a discarded target; `equal` says which.
::testing::AssertionResult poisonRuns(const Case&, bool& equal, DeviceOptions base = options());
// A short account of the first difference between two captures, or empty.
std::string difference(const Captures& a, const Captures& b);

// Timed rows (design section 17): the device's validation as the backend set it up, for every timing line ("validation
// off", or "validation ON (api, shader: <what was read>)"), and the refusal a row measured without validation makes
// when its device validates anyway (the case fails, so the process exits non-zero).
std::string validationTag(const Device&);
::testing::AssertionResult unvalidated(const Device&);

// Whether validation opened with `options` in this process reports a hazard: it opens one device of its own with
// `options` and the in-list mutation (permitted for this call alone; no PALLADION_GPU_MUTATIONS needed), records and
// submits a fill of 4 KiB then a copy of it with their dependency dropped, and closes the device. Vulkan: Proven only
// when the first error counted there is a synchronisation hazard by its message id (`id`, SYNC-HAZARD-...), its text
// as the driver gave it in `what`; NotProven otherwise, `what` saying why (the device did not open, no API validation,
// no error counted, or an error of another kind, its id and text quoted). Metal: NoHazardTracking (Metal 4's debug
// layer tracks no hazards), `what` the device's validation; that is not a proof. Its limit: it vouches for a device
// opened with these options in this process; the caller's own device is vouched for by its validationState(), which
// the caller prints beside this.
struct HazardProof {
    enum State { Proven, NoHazardTracking, NotProven } state = NotProven;
    uint64_t errors = 0;  // counted on the proof's device
    std::string id;       // the first validation error's message id (Vulkan), empty if none
    std::string what;
};
HazardProof hazardProof(const DeviceOptions& options);
const char* hazardProofStateName(HazardProof::State);

// The backend's test hooks, for the battery (not for rendering).
// The loss hooks end the process (gpu.h, kDeviceLostExit): only a death test arms them. LoseDevice: the device is lost
// as the next submission completes, as the completion thread learns of a real loss (Metal: its feedback carries a
// loss-class error). LoseDeviceUnknownResult: the same, learned from a wait whose result is an error other than the
// device's loss by name (Vulkan: VK_ERROR_UNKNOWN). RefuseSubmission: the queue refuses the next submission's batch,
// as a driver out of memory would. LoseObservedEnd: the end-time observer's next wait fails (Vulkan, with the
// observer on; the trace device: at once, on a thread of its own). LoseCounterRead: the next read of the device's
// completion counter outside any wait fails, with nothing outstanding (Vulkan: the stall watchdog's read; the trace
// device: at once, on a thread of its own), a fault outside a wait or a submission.
// PoolAllocatorBeforeItsCommandBuffers (Metal): the next submission's completion gives each command allocator back
// before its command buffers, the order before the allocator's rule, for that rule's check (allocatorRule) to see.
enum class Hook : uint8_t { FailSubmission, LoseCompletionSignal, DropFeedback, LoseDevice, LoseDeviceUnknownResult,
                            RefuseSubmission, LoseObservedEnd, LoseCounterRead, PoolAllocatorBeforeItsCommandBuffers };
bool armNext(Device&, Hook);                   // the next submission; false where the backend has no such hook
// The instrumented arm: the device reports when each submission ended on it, in the host's clock, while a hook runs too
// (Vulkan: a thread of its own that waits on the completion signal and stamps the clock; Metal and the trace device
// report it always). Off by default, so a timed arm carries no observer.
void observeDeviceEnds(Device&);
// Metal, with the observer on: its stamp less the backend's own end time (commit feedback), per submission, ns: how
// late a wait-only observer's wake is (the row's distribution on the mini). Empty elsewhere.
std::vector<int64_t> observerLateness(Device&);
// A point in the layer where a thread is held while the test watches the others (NX3: nothing a recording thread does
// waits on another thread's submission, admission or completion): inside the backend's queue submission, and inside
// the device allocation of a new pool chunk (an admission or a slot that grows the pool). Every backend has them.
// PipelineCreate: Device::computePipeline or ::renderPipeline, just before the driver's create call. Only the first
// thread to arrive is held there, so that a second creation can be shown to pass beside it; the other points hold every
// arrival.
enum class Park : uint8_t { Submission, Growth, PipelineCreate };
void park(Device&, Park);                       // the next thread to reach it is held there
bool parked(Device&, Park, uint32_t ms);        // a thread is held there (false: none reached it within ms)
void unpark(Device&, Park);                     // it goes on, as does any thread that reaches it later
uint64_t fullBarriers(Device&);                // full dependencies the backend recorded
uint64_t bufferAddress(Device&, uint64_t buffer);  // the API's GPU address of a backend buffer object
struct CacheStats {
    uint64_t hits = 0, misses = 0;
    // What making pipelines cost, the backend's host clock around each driver call (two clock reads a creation, off a
    // frame's path; nothing else runs when no test reads them). The front end: Metal's library compiles of a module's
    // source (once per module per device: the device keeps the library) or Vulkan's shader-module creations (once per
    // pipeline: the module is not kept). The back end: the pipeline-state creations, split by whether the cache the
    // device opened with had the pipeline (every one a miss without a cache; on Metal the archive's lookup, which
    // decides it, timed apart). driverNs: Vulkan's creation feedback, the driver's own duration of each pipeline
    // creation, summed (0 on Metal). The cache-hit bit is the VkPipelineCache's own: a driver's disk cache (NVIDIA's)
    // shows as a miss with a small driverNs, so driverNs is the figure that exposes a warm driver cache. On Metal
    // archiveLookupNs (hits and misses alike) is disjoint from the builds' times. The counters are sums written from
    // any thread (pipelines are made beside live frames, under no layer lock): read them once creations are done, not
    // as a snapshot while they run.
    uint64_t frontEnds = 0, frontEndNs = 0;
    uint64_t hitBuilds = 0, hitBuildNs = 0, missBuilds = 0, missBuildNs = 0;
    uint64_t archiveLookups = 0, archiveLookupNs = 0;
    uint64_t driverNs = 0;
    // What the pipelines made so far found in their files, as the backend reports it (Vulkan; Metal and the trace device
    // report none: initialReported false), summed over them. initialBytes: the bytes read and offered to the driver (0:
    // no file). initialHeldBytes: the size of their caches (vkGetPipelineCacheData) once made with them.
    // initialAccepted: the driver took them, vkCreatePipelineCache succeeding with them and each cache holding more than
    // its header (a driver may make an empty cache from data it finds incompatible and still succeed; refused, the
    // pipeline falls back to an empty cache, which is otherwise silent). What the device does is the same either way.
    bool initialReported = false, initialAccepted = false;
    uint64_t initialBytes = 0, initialHeldBytes = 0;
};
CacheStats pipelineCacheStats(Device&);  // pipelines found in, and missing from, the cache the device opened with
// The frame pool of the frame budget (gpu.h, "Release"): the chunks it holds, lent to frames and idle; the chunks it
// asked the device for, gave back, and lent again; its bound (the frame budget's limit); of those made and given back,
// the chunks of texture memory (heaps on Metal; the rest are buffers).
struct FramePool {
    uint64_t chunks = 0, bytes = 0, idleChunks = 0, idleBytes = 0, made = 0, freed = 0, reused = 0, limit = 0;
    uint64_t textureMade = 0, textureFreed = 0;
};
FramePool framePool(Device&);
// What the products of a root hold (gpu.h, "A product's memory"), in the device's bytes, `budget` being the root or one under
// it: of the whole `held`, what is kept and what is on its way to its free; what they are charged; how much they may hold, and
// how much they hold past it that only a product's end gives back; the shared chunks and what lies free in them; and the places
// whose image still stands.
struct ProductMemory {
    uint64_t held = 0, kept = 0, leaving = 0, charged = 0, hold = 0, past = 0;
    uint64_t chunks = 0, chunkBytes = 0, gapBytes = 0, pending = 0;
};
ProductMemory productMemory(Device&, const Budget& budget);
// Driver calls by the calling thread's role (the plan's NX3 Budget, "A steady frame frees nothing and creates
// nothing"): made (a driver object created or device memory allocated), released (destroyed or freed) and residency
// (Metal's set changed or committed), process-wide since the last reset. On a trace device, the core's calls into it.
enum class Role : uint8_t { Other, Admitting, Recording, Committing, Submitting, Delivering, Reclaiming };
inline constexpr size_t kRoles = 7;
// Each count is of a class. ValidationArgumentTable: Metal under its API validation layer takes a fresh argument table
// for each encoder and never pools it (a pooled one carries another pass's bindings, which the layer reports), so
// there one is made for each encoder begun; ArgumentTable: the pooled ones otherwise. ValidationCommandBuffer: Metal
// under any validation takes a fresh command buffer for each it records and never pools it (the layer's defect on a
// reused one: freshCommandBuffers, device_mtl.mm); CommandBuffer: the pooled ones otherwise. ResidencySet: Metal's set
// changed or committed (the residency counts). Structure: Vulkan's object over an acceleration structure's range. A trace device counts Memory (allocate and free) and Texture (place
// and unplace): it has no driver, so nothing of the other classes and no encoders.
enum class DriverClass : uint8_t {
    Memory, Buffer, Texture, TextureView, CommandBuffer, CommandPool, ArgumentTable, ValidationArgumentTable, PushChunk,
    QueryPool, ResidencySet, ValidationCommandBuffer, Structure,
};
inline constexpr size_t kDriverClasses = 13;
static_assert(size_t(DriverClass::Structure) + 1 == kDriverClasses, "kDriverClasses counts every class");
const char* driverClassName(DriverClass);
struct DriverCounts {
    uint64_t made[kRoles] = {}, released[kRoles] = {}, residency[kRoles] = {};  // every class
    uint64_t madeOf[kDriverClasses][kRoles] = {}, releasedOf[kDriverClasses][kRoles] = {};
    uint64_t encoders[kRoles] = {};  // Metal's encoders begun; zero on other backends
    // Made, released and residency on a frame's path (recording, committing, submitting, delivering) and admitting.
    uint64_t onFramePath() const;
    uint64_t madeOnFramePath(DriverClass) const;
    uint64_t releasedOnFramePath(DriverClass) const;
    uint64_t encodersOnFramePath() const;
    uint64_t onFramePathExcept(DriverClass) const;  // every other class's made and released, and residency
    // Every class's made and released but the validation-only ones (ValidationArgumentTable, ValidationCommandBuffer),
    // and residency: what a steady loop's frame path holds at zero on every device.
    uint64_t onFramePathExceptValidation() const;
    std::string describe() const;  // every nonzero count, by class and role
};
DriverCounts driverCounts();
void resetDriverCounts();
// The reclaim step (gpu.h, "Release"): its runs, the frees it made to relieve pressure (zero in a steady loop) and at
// idle, the retire list, the images kept placed, the staging pool, and the frames in flight now.
struct Reclaim {
    uint64_t runs = 0, pressureFrees = 0, idleFrees = 0, retired = 0, keptImages = 0;
    uint64_t stagingBytes = 0, stagingIdleBytes = 0, stagingMade = 0, stagingReused = 0;
    uint32_t framesInFlight = 0;
};
Reclaim reclaim(Device&);
// What the pipelined-rate row prints beside the fps, process-wide since the last reset: CPU time inside submit (and
// the backend's queue submission alone), waits for a device lock by role, the delivering thread's delay from a
// submission's end reaching the layer to its delivery (and how often an earlier one's delivery held it), the hooks'
// time, and admissions that said "wait".
// What a backend allocation is for: a frame pool's chunk by its kind (Scratch, Stream, Readback, Textures), a resident
// byte range, a staging buffer, a product's component, a surface's image, a resident index range.
enum class MemoryKind : uint8_t { Scratch, Stream, Readback, Textures, Resident, Staging, Product, Surface, ResidentIndex, ProductTextures };
inline constexpr size_t kMemoryKinds = 10;
struct Instruments {
    uint64_t submits = 0, submitNs = 0, submitMaxNs = 0, backendSubmitNs = 0;
    uint64_t lockWaits[kRoles] = {}, lockWaitNs[kRoles] = {};
    uint64_t endedOnHost = 0;  // deliveries whose backend reported the host time the device ended them
    uint64_t delivered = 0, finishToDeliveryNs = 0, finishToDeliveryMaxNs = 0, delayedBehindEarlier = 0;
    uint64_t heldBehindEarlierNs = 0, heldBehindEarlierMaxNs = 0;  // how long, summed and at most
    uint64_t hooks = 0, hookNs = 0, hookMaxNs = 0;
    uint64_t admissions = 0, admissionsWaited = 0;
    // The frame pool's room (gpu.h, "Release", "Room"): admission tickets called; retries on such a call that waited
    // again with no batch scheduled; batches scheduled.
    uint64_t ticketCalls = 0, waitsNothingScheduled = 0, batches = 0;
    // Placements of a frame admitted without loans (Reservation::noLoan) that waited or scheduled a batch where a
    // larger idle chunk would have been lent: what binding the rule for the frame's life costs.
    uint64_t loansDeclined = 0;
    // Entries of the device's lists walked over under its lock (waiting frames, a frame's recordings, budgets woken):
    // what a hold's work grows with, beyond what its call touches.
    uint64_t walkVisits = 0;
    uint64_t recordLockWaits = 0, recordLockWaitNs = 0;  // the device's lock inside record (not in lockWaits[Recording])
    uint64_t submitLockWaits = 0, submitLockWaitNs = 0;  // the submitters' lock
    uint64_t lockHoldMaxNs = 0;                          // the longest single hold of the device's lock, timed arm only
    bool holdsTimed = false;
    // The device's own memory calls to its backend, by kind of memory: allocations made (byte ranges and textures)
    // and frees done (once for an allocation: a free that a submission in flight holds counts when that ends and the
    // free is done). A steady job after its warm-up makes none of either. Indexed by MemoryKind. What a test asks of
    // a backend directly is not counted.
    uint64_t backendAllocs[kMemoryKinds] = {}, backendFrees[kMemoryKinds] = {};
    // Of the frees, those made on a thread other than a device's own reclaim thread: an explicit Device::reclaim, or
    // a device closing. No drop of an owner's frees on the dropping thread.
    uint64_t backendFreesOffReclaimThread = 0;
    uint64_t backendAllocsTotal() const {
        uint64_t n = 0;
        for (uint64_t v : backendAllocs) n += v;
        return n;
    }
    uint64_t backendFreesTotal() const {
        uint64_t n = 0;
        for (uint64_t v : backendFrees) n += v;
        return n;
    }
};
Instruments instruments();
void resetInstruments();
// The instrumented arm (holds timed; reads a clock at every outermost hold of the device's lock): on only for a row
// that says it carried it.
void timeLockHolds(bool on);
// Metal: how long the completion thread's wait for a commit's feedback held a submission after its shared event had
// signalled (zero elsewhere).
struct FeedbackHold {
    uint64_t count = 0, ns = 0, maxNs = 0;
};
FeedbackHold feedbackHold(Device&);
// Metal's residency set: its commits, timed (wall clock), and the allocations they added and removed. Zero elsewhere.
struct Residency {
    uint64_t commits = 0, ns = 0, maxNs = 0, added = 0, removed = 0;
};
Residency residency(Device&);
// The CPU's view of a frame-local, product or surface slot of a recording while it binds it (mapped memory; empty
// otherwise): where a case looks at memory no submission of its own reads back (the poison a refused pass never
// replaced).
std::span<std::byte> slotBytes(Device&, Recording&, uint32_t slot);
// An error raised on this thread as a backend raises one (gpu.h, Incident): counted against the submission or the
// recording this thread is making, else with no scope, against every outstanding submission, or the next one if none
// is.
void raise(Device&, const std::string& what);
// An error counted with no scope whatever this thread is doing (source Injected, LayerRule::Injected), as a validation
// message on a driver thread or a late callback is: from any thread, a hook's included (gpu.h, Incident, pendingNext).
void raiseUnscoped(Device&, const std::string& what);
// Surfaces of one plane each, of `format` and extent, in memory the device allocates (no encoder session; M5's
// testing::surfaces adds the encoder's own memory): the class's state machine, with the case as the consumer.
std::vector<std::shared_ptr<Surface>> surfaces(Device&, Format, uint32_t width, uint32_t height, uint32_t count);
// Metal: the commits of a recently completed submission, in order, each its GPU start and end in host seconds (from its
// commit feedback; 0 where Metal reported none). Empty elsewhere, and for a submission long done.
std::vector<std::pair<double, double>> commitTimes(Device&, Serial);
// The submissions the device has recorded timing work of their own for (Vulkan: a submission's two timestamp writes,
// their query set and command buffers; DeviceOptions::submissionTiming). Zero elsewhere.
uint64_t submissionTimingWork(Device&);
// The command buffers the device put back for reuse that were never committed (Metal; 0 elsewhere): a reused one that
// was never committed runs its next commit zero-length.
uint64_t commandBuffersRecycledUncommitted(Device&);
// The command allocator's rule (Metal under validation; zeros elsewhere): an allocator goes back for reuse, which
// resets it, only once no command buffer begun from it lives (Metal asks each to be complete before the reset; the
// device waits for each to go). pooledWithLive: allocators put back for reuse while one lived; takenWithLive:
// allocators taken for reuse while one lived (both 0 but for Hook::PoolAllocatorBeforeItsCommandBuffers); waited:
// allocators that waited after the device let their command buffers go; waiting: those waiting now, after the device
// puts back every one whose command buffers have all gone, as its next take would.
struct AllocatorRule {
    uint64_t pooledWithLive = 0, takenWithLive = 0, waited = 0, waiting = 0;
};
AllocatorRule allocatorRule(Device&);
// Metal under validation: while on, the device keeps a reference of its own to each command buffer it gives back, as
// Metal may hold one past the completion, so their allocators wait; off lets them go. False elsewhere.
bool holdCommandBuffers(Device&, bool on);
// Objects removed from the residency set that the device still holds (Metal, item G; 0 elsewhere): released once the
// work submitted before their removal's commit has completed, at once when none was in flight.
uint64_t removalsHeld(Device&);

// Vulkan: the objects a Native pass records against (the validation control's classic descriptor set). Null on Metal.
struct VulkanObjects {
    void* instance = nullptr;        // VkInstance
    void* physicalDevice = nullptr;  // VkPhysicalDevice
    void* device = nullptr;          // VkDevice
    uint32_t queueFamily = 0;
};
const VulkanObjects* vulkanObjects(Device&);

}  // namespace palladion::gpu::testkit
