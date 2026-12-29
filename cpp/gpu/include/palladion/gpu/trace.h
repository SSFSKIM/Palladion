// The trace device (pld_gpu_trace, linked by tests only): a Device of a class, facts and budgets the test gives, with
// every state machine of gpu.h behind it (the same core the Metal and Vulkan devices run) and nothing run. It is
// this layer's CPU tests' device and other children's (the plan's "What this child gives other children's tests").
//
// The test plays the GPU: it completes submissions itself, in submission order, with an outcome it chooses; it writes
// the bytes a slot holds (a Readback slot's, before the completion that makes them readable); and it makes pipelines
// from any ShaderModule, the shader tool's included, reading only its description (entries, threads per group, the
// pushed block's size) and never its code: a compute pipeline's groupThreads is its entry's and a render pipeline's
// is 0, and a pushed block is checked against a tool-built module's recorded size as on any device. Its memory is host
// memory, so a test can read and write every slot.
// It cannot see what a kernel does: a wrong load action or a read of unwritten bytes shows only on a GPU under the
// poison mode.
#pragma once

#include "palladion/gpu/gpu.h"

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace palladion::gpu::detail {
enum class MemKind : uint8_t;
enum class SystemMemory : uint8_t;
struct SubmissionRec;
}

namespace palladion::gpu::trace {

// Facts a device of the class would report: an Apple8 Metal device, or a Vulkan 1.3 device with the required features,
// each with timestamps, 8 GiB of memory budget and no transfer queue. Its values are no contract: read a device's
// facts() for what it reports.
DeviceFacts factsFor(DeviceClass);
// On the trace device a texture's footprint is its bytes (textureBytes, alignment 1), so need(g).textures ==
// needOf(g, cls).textures, and need(g) == needOf(g, cls). On any device need(g) >= needOf(g, cls), part by part:
// need counts each texture at the larger of what the backend places and its bytes, since no API promises a driver's
// size is at least the texels' bytes. A device given a texture border (DeviceOptions::textureBorder, or the facts') has
// need count what its borders leave free too.
// Default budgets (DeviceOptions::budgets unset) are fractions of the facts' memory budget, which are tuning. What a
// test may rely on, with factsFor's facts: a frame budget of at least 256 MiB, and resident, derived and surface
// budgets of at least 64 MiB each.

// A module with no code, named by the test's own id, with one compute, vertex and fragment entry each ("main", "vs",
// "fs").
std::shared_ptr<const ShaderModule> module(std::string id, bool noContract = false, bool mutationSafe = false);

class TraceDevice {
public:
    ~TraceDevice();
    // A device of `cls`, reporting `facts` (factsFor(cls) when not given), under `options` (its budgets included).
    static std::unique_ptr<TraceDevice> create(DeviceClass cls, const DeviceOptions& options = {});
    // `systemBudget`: what the system lets the process hold as the device opens (memoryBudget below; none: not told).
    static std::unique_ptr<TraceDevice> create(DeviceClass cls, const DeviceFacts& facts, const DeviceOptions& options,
                                               std::optional<uint64_t> systemBudget = {});

    // A device of `cls` whose submissions complete on their own, cleanly and in order, on a thread of the device's,
    // each at the earliest `latencyUs` after it was made (so that a submission made soon after another finds it in
    // flight): for running a GPU test's flow on the CPU, where nothing it computes is checked (testkit::open under
    // PALLADION_GPU_EXECUTOR=trace-apple or trace-vulkan). armNext(FailSubmission) is the one test hook it has.
    static std::unique_ptr<Device> running(DeviceClass cls, const DeviceOptions& options = {}, uint32_t latencyUs = 200);

    Device& device() { return *device_; }
    Device* operator->() { return device_.get(); }

    // Submissions made and not yet completed by the test, oldest first (marks complete on their own).
    std::vector<Serial> pending() const;
    // Completes the oldest pending submission, which must be `serial` when one is named (false otherwise, and nothing
    // happens): cleanly, or failed with the device's verdict `what` (counted as one error against it). Completion
    // events run on this thread, inside the call.
    bool complete(Serial serial = 0, bool failed = false, const std::string& what = {});
    // The same with the device's verdicts as the test gives them, each counted as an incident of its own against it
    // (Incident: its source, domain, code, codeName and text; none: cleanly), as Metal's commit feedback reports one
    // per commit's error. A timeout is domain MetalCommandQueue, code kMetalCommandQueueTimeout.
    bool complete(Serial serial, std::vector<Incident> errors);
    // Completes every pending submission cleanly, in order.
    void completeAll();
    // A device fault the driver reports outside a wait or a submission: the process ends (gpu.h, kDeviceLostExit).
    [[noreturn]] void lose(const std::string& what);
    // A validation message raised on this thread: counted against the recording whose list this thread is recording,
    // else every outstanding submission, and the next one if none is.
    void raise(const std::string& what);
    // An error counted with no scope, whatever this thread is doing (source Injected, LayerRule::Injected): as a
    // validation message on a driver thread or a late callback is counted, against every submission of work
    // outstanding, or the next one if none is (Incident, pendingNext). From any thread, a hook's included.
    void raiseUnscoped(const std::string& what);
    // A validation message the backend raises as it closes, after the core has gone (as a Vulkan layer reports what
    // vkDestroyDevice finds). It must find no core named: `reachedCore` counts those that did (the core's state is
    // gone by then), `routedAway` those the backend reported on its own. `seen` outlives the device.
    struct AtClose {
        uint64_t reachedCore = 0, routedAway = 0;
    };
    void raiseAtClose(std::shared_ptr<AtClose> seen);

    // The bytes of slot `slot` of a recording (a frame-local slot, a product's component or a surface's plane): where
    // the test writes what the GPU would have.
    std::span<std::byte> bytes(Recording&, uint32_t slot);

    // Test surfaces: `count` surfaces of one plane each, of `format` and extent, with the test as their consumer.
    std::vector<std::shared_ptr<Surface>> surfaces(Format format, uint32_t width, uint32_t height, uint32_t count);
    // A surface of these planes, or why it was refused (a Wait's ticket is what to pass to the surface budget's
    // whenRoom; a plane DeviceFacts::msaa does not state is a Never, named in `what`).
    detail::SurfaceAnswer surface(std::vector<PlaneDesc> planes, std::string label, Lineage retryOf = {});
    // A surface over memory another API owns (Core::importSurface), of identity `key` and `bytes`: this device makes
    // nothing for it. The planes over such memory now alive, retired ones included until the reclaim step frees them;
    // and whether the device takes any (true: the default).
    detail::SurfaceAnswer importSurface(uint64_t key, uint64_t bytes, std::vector<PlaneDesc> planes, std::string label);
    uint64_t importedPlanes() const;
    void takeImports(bool);

    // Every submission made, in the order made (marks are none: they reach no backend).
    std::vector<Serial> submitted() const;
    // What submission `serial` carried, as the backend was given it (for tests that include the layer's internals).
    std::shared_ptr<const detail::SubmissionRec> submission(Serial serial) const;
    // Backend allocations alive now, and made since the device opened.
    uint64_t liveAllocations() const;
    uint64_t allocationsMade() const;
    // Frees of an allocation that is not alive (never made, or freed already): a core bug; tests check it is zero.
    uint64_t badFrees() const;
    // Frees and unplacings of an object (an allocation, a texture) that a list's native recording names while that list
    // is still being recorded, or is in flight (submitted and not completed): the lifetime rule of gpu.h (Recording)
    // broken, a core bug; tests check it is zero. The trace device's native lists note the objects their passes'
    // slots name and the allocations an 8-byte word of a pushed block addresses. The last one, described.
    uint64_t lifetimeViolations() const;
    std::string lastLifetimeViolation() const;
    // Every recording is judged as its slots get their memory (cpp/gpu/trace/sharing.h): no two slots that live at once have
    // bytes in common, and where one takes over another's, each of its uses waits for each of the other's. A fault ends the
    // process by name, whatever the test looks at; on a device made with a mutation it is counted here instead. `pairs`: the
    // pairs of slots with bytes in common, so that a test can say it judged some.
    struct Sharing {
        uint64_t recordings = 0, pairs = 0, faults = 0;
        std::string last;
    };
    Sharing sharing() const;
    // Native lists not yet destroyed, wherever they are held (a recording, a submission, a record this device keeps).
    uint64_t nativeListsAlive() const;
    // The delivery watchdog the GPU backends always run, on from this call with `bound`: a submission made and not
    // delivered, with no delivery progress for the bound, aborts the process by name (gpu.h, "Nothing blocks without
    // bound"); and, where PALLADION_GPU_DELIVERY_LINES=1 asks, its periodic line every `every`. Once per device.
    void watchDelivery(std::chrono::milliseconds bound, std::chrono::milliseconds every = std::chrono::seconds(60));
    // Every indexed draw a native list of this device was given (PassEncoder::drawIndexed), in the order recorded: the
    // recording and pass, the index buffer (the trace's buffer is its allocation id), its address and extent as the core
    // resolved them, the byte offset into it, the count and the instances.
    struct IndexedDraw {
        uint64_t recording = 0;
        uint32_t pass = 0;
        uint64_t buffer = 0, address = 0, bytes = 0, offset = 0;
        uint32_t count = 0, instances = 0;
    };
    std::vector<IndexedDraw> indexedDraws() const;
    // How many draws and dispatches the native lists of this device were given, by their pipelines' labels. An indirect one
    // counts too, though its arguments, which no kernel wrote here, would run nothing.
    std::map<std::string, uint64_t> commands() const;
    // Every pass at which a recording began to use the queue's memory (gpu.h, "The queue's memory"), in the order recorded:
    // the recording and pass, and the texture objects whose contents it said are dead there, inside its full dependency.
    struct QueueHead {
        uint64_t recording = 0;
        uint32_t pass = 0;
        std::vector<uint64_t> dead;
    };
    std::vector<QueueHead> queueHeads() const;
    // Every pass whose own barrier began textures in memory that others of the recording had before (gpu.h, "Slots that
    // share memory"), told as a head is.
    std::vector<QueueHead> begins() const;
    // What the backend's allocation behind a live resident byte range was made as (ResidentUsage::Index: the kind the
    // Vulkan backend gives index usage); none for a range with no live allocation (refused, or freed).
    std::optional<ResidentUsage> usageOf(const ResidentRange&) const;
    // Testing: every texture's footprint as this device places it is `bytes` (0: its bytes), as a driver's may be.
    void scriptFootprint(uint64_t bytes);
    // Every texture the core had the device make in an arena (BackendImpl::placeTexture), in order: the arena's
    // allocation, the offset in it and the footprint. One the core kept and bound again is not made again.
    struct TexturePlace {
        uint64_t arena = 0, offset = 0, bytes = 0;
    };
    std::vector<TexturePlace> texturePlaces() const;
    // Allocations of `kind` the core asked for while its thread held a lock of the layer's (the threading model makes
    // an owner's creating calls outside the device's lock).
    uint64_t allocationsUnderLock(detail::MemKind kind) const;
    // Frees the core made while its thread held a lock of the layer's (the model frees outside the device's lock).
    uint64_t freesUnderLock() const;
    // Textures placed in arenas (texture slots) and not yet unplaced.
    uint64_t placedTextures() const;
    // What the device reports as its validation (ValidationState; none by default).
    void setValidationState(const ValidationState&);
    // What the backend answers for a timestamp, as a Metal bracket check would: held, kTimestampNotYet (its check waits
    // for later submissions); refused, none; neither (the default), a value made from its serial and pass.
    void timestampChecks(bool held, bool refused = false);
    // The device grants `count` more allocations and refuses every one after (~0: all; the default).
    void refuseAllocationsAfter(uint64_t count);
    // Testing: the device places `count` more textures in arenas (BackendImpl::placeTexture) and refuses every one
    // after (~0: all; the default), as a driver out of memory refuses an image in memory it already has.
    void refuseTexturePlacementsAfter(uint64_t count);
    // Testing: the device opens `count` more passes and refuses every one after for memory (~0: none refused; the
    // default), or the next `refusals` (one or more) and then none, as a driver out of memory refuses a pass's attachment
    // views (detail::NativeList::open).
    void refusePassOpensAfter(uint64_t count, uint64_t refusals = ~uint64_t(0));
    // Testing: every free and unplacing answers `until` (does nothing) while submission `until` has not completed, as
    // a backend whose own queued work still names what it was asked to free answers (BackendImpl::free); 0 ends it.
    // `until` is a submission's serial: with a mark's, which completes nothing here, reclaim() asks again for ever.
    // And how many it answered so.
    void holdFrees(Serial until);
    uint64_t heldFrees() const;
    // Testing: every free of memory takes this long on the thread that makes it, as a driver's does (0: none, the default).
    void slowFrees(std::chrono::microseconds each);
    // Testing, as Metal parks a removal (device_mtl.mm, releaseParked): like holdFrees, but the device itself releases
    // each memory it answered held when submission `until` completes, on the completing thread, and a free asked again
    // after that only acknowledges the release (answers 0, releasing nothing). A parked free keeps its allocation's
    // `speculative` bit through to that release, which counts it apart (BackendImpl::releasedHere). 0 ends it.
    void parkFrees(Serial until);
    // Testing: the backend counts none of its releases (BackendImpl::countsReleases false), so the core counts a free
    // the backend answered 0 as released, as it does for a backend that cannot see its releases; off (the default),
    // the backend counts each one as its free releases it.
    void releasesCountedByCore(bool on);
    // The resident textures' table holds at most `count` live entries (~0: no bound; the default): a texture asking for
    // one past them is answered kNoTableIndex, as a full table answers. And the entries live now.
    void capTableEntries(uint64_t count);
    uint64_t tableEntriesLive() const;
    // The device refuses an allocation that would take the bytes of its live allocations past `bytes` (~0: none; the
    // default): a device whose memory is shared with others. And those bytes now.
    void capMemory(uint64_t bytes);
    // Testing: the system says it is this short of memory, as Metal's backend hears it (Core::systemMemory).
    void systemMemory(detail::SystemMemory);
    // Testing: the system lets this process hold `bytes` of device memory (none: it does not say, the default), as
    // Vulkan's backend reads it (BackendImpl::memoryBudget). What the process holds of it is budgetedBytes(): of the
    // live allocations all but the staging, stream and readback memory, which is the host's as on a discrete GPU. `then`
    // runs once, on the thread of the next reading, between the reading and its use. `heap` is the size of the heap, a
    // part of which unused counts as little left (DeviceOptions::lowHeadroomBytes).
    void memoryBudget(std::optional<uint64_t> bytes, uint64_t heap = 0);
    uint64_t budgetedBytes() const;
    void onMemoryBudgetRead(std::function<void()> then);
    uint64_t liveBytes() const;
    // Testing a caller's exceptional exit: the device's allocation after `allocations` more succeed throws
    // std::bad_alloc instead of answering (~0: never; the default), once.
    void throwOnAllocate(uint64_t allocations);
    // The frame pool of the frame budget (gpu.h, "Release"): the chunks it holds, lent to frames and idle, and the
    // chunks it asked the device for and gave back.
    struct FramePool {
        uint64_t chunks = 0, bytes = 0, idleChunks = 0, idleBytes = 0, made = 0, freed = 0, reused = 0, limit = 0;
        uint64_t bound = 0;  // what new frames are held to (detail::FramePoolStats)
    };
    FramePool framePool() const;
    // Texture objects of frame slots: alive now, made since the device opened, and kept ones bound again (each told
    // that its contents are dead: BackendImpl::reuseTexture).
    struct Textures {
        uint64_t live = 0, made = 0, reused = 0;
    };
    Textures textures() const;

private:
    struct Backend;
    friend struct TraceList;
    TraceDevice() = default;
    Backend* backend_ = nullptr;  // owned by device_
    std::unique_ptr<Device> device_;
};

}  // namespace palladion::gpu::trace
