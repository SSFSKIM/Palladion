// Palladion's GPU layer (C12 N2): the interface a pass author codes against, beside the pass graph it records
// (pass_graph.h). This header is the layer's interface document, as palladion/rhi/rhi.h is the RHI's: its rules bind
// (the plan docs/doperpowers/plans/2026-12-11-p1-c12-n2-gpu-layer.md, NX3, NX4 and NX8), each with the test that
// guards it; spellings may change in review, rules go to the design's writer first. Nothing under cpp/gpu includes or
// links cpp/rhi.
//
// The three carried rules (B4), as this interface keeps them:
//  1. A pass declares what it touches, and all synchronisation is derived. The declaration is the pass graph. No call
//     here names a barrier, a fence, an event, a layout or a hazard. A GPU address or a table handle reaches a pass
//     only through the use that declares it (PassEncoder::address, ::handle) or a pin (Pin::address, ::handle).
//  2. Submission never blocks, and completion is per serial. `submit` returns a serial. Completion is an event with an
//     outcome; a submission that did not complete cleanly is never taken for one that did.
//  3. The hand-off states who holds a surface when (Surface, below).
//
// Threads. Everything may be called from any thread unless said otherwise. One List is used by one thread at a time;
// different lists of a recording by different threads at once. Completion events run on the device's completion
// thread, in serial order; they must not block, and may call into the device. Nothing a recording thread does (opening,
// recording and ending passes and lists, Staged::commit) waits on a submission, an admission or a completion another
// thread has in progress: the backend's queue submission and the pool's growth run outside the device's lock, a staged
// copy is recorded on the committing thread, and a completion event runs with no lock held.
// A call is made in one of these roles (a callback takes the role of the call it makes):
//  - Admitting: admit, and the growth an admission, Frame::grow or Frame::stream causes. It may wait on nothing; a
//    frame that does not fit is an answer (wait, with Budget::whenRoom), never a block.
//  - Recording: record, every List and PassEncoder call, pin, the bump declarations, writes into slot and stream
//    memory; one thread per list, many at once. It waits on no submission, admission or completion (above).
//  - Committing: stage and Staged::commit, on the committing thread; it waits on nothing another thread has in progress.
//  - Submitting: submit, flushUploads, mark, from one or several threads; never blocking (but SyncMode::Oracle's
//    submit, which waits for its own submission).
//  - Delivering: outcomes settled and onSegment, onDone, onComplete called, in serial order, one thread at a time (the
//    completion thread; a caller's own thread only where its call completes work itself: mark, Oracle). Its callbacks
//    run with no layer lock held, must not block, and may call into the device, but neither wait nor an Oracle submit
//    (refused by name, waiting for nothing; one of no segments gives zero and counts nothing) nor reclaim (refused):
//    each would wait for the thread that has to deliver.
//  - Reclaiming: the reclaim step, on the device's reclaim thread or the caller of Device::reclaim.
//  - Owner: everything else (making and dropping handles, release, resize, registering hooks and waiters, wait,
//    closing); wait blocks, and is for tests, tools and teardown.
// Recording, Committing, Submitting and Delivering are the frame's path.
//
// Synchronisation (what the layer derives from a graph; tests/derive_test.cpp, tests/symcheck_test.cpp):
//  - Execution order is segment order, then list order, then pass order. Pass b depends on an earlier pass a exactly
//    when they share a slot and one of the two writes it, or when b's slot has memory that a's had ("Slots that share
//    memory", under Budget). Dependencies come from these only: two chains of
//    passes with no slot in common are unordered in effect and overlap as far as the driver allows. Several passes
//    that write disjoint parts of one slot are ordered Write uses of it, which costs an ordering and nothing else.
//  - On Metal a list is recorded in encoders: consecutive compute, copy and fill passes share one compute encoder, a
//    render or native pass is an encoder of its own, and a timestamp ends one; so a change of encoder kind starts a new
//    encoder. A dependency's reach ends at its encoder, so what a pass needs is stated again at its first use in each
//    encoder, which is why passes that alternate render and compute cost more barriers on Metal than on Vulkan.
//  - Inside a graph, by the obligation model cpp/rhi reached at K2.d: a declared write adds to a slot's obligations
//    and never replaces them; a read needs the writes not yet made visible to its stages; a write needs every earlier
//    write and read; completion never makes a write visible to a later reader. A barrier is over all memory, so a
//    use has none of its own where one recorded since the slot was last used (on Metal, in the same encoder) already
//    does what it needs, but for a copy or a fill on Vulkan: chains whose passes are recorded side by side (the first of each, then the second of each)
//    wait once for all. The result is a function of the graph's
//    shape (shapeOf) and the device's class, memoised by them: a graph of a shape seen before costs one lookup.
//  - Across graphs, each by one rule:
//    - a frame-local slot that is not carried: nothing (its memory is its own, and what used it before has completed);
//    - a shared-derived slot read here: a dependency at its first use (on Metal, at its first use in each encoder),
//      naming the stages that wrote the product (the product keeps them). Readers need no order among themselves;
//    - a carried slot: the frame keeps, per kept key, the slot's obligations as the earlier graph left them (its
//      writes, and the reads since); the graph's uses of the slot meet them as they meet the graph's own, so a first
//      use that reads names the writes, and a write names them all, the earlier graph's readers included. Neither is
//      a full barrier;
//    - a segment that reads a product, or a carried slot, whose last writing segment has not been submitted is refused
//      at submit (submission order puts the producer first; arranging it is N4's), but when that segment failed or will
//      never be submitted the reader is accepted and Invalidated (Outcome). A segment that writes a carried slot before
//      the slot's last writing segment and every earlier graph's segment that reads what the slot holds are submitted
//      is refused too, since no dependency orders a read that comes later in submission order (a reader whose recording
//      stopped before submitting it never runs, and does not count);
//    - resident memory: nothing after a mapped write; after a staged copy, one dependency at the head of the submission
//      that carries the upload batch, or one wait on the transfer queue;
//    - an encoder surface: the hand-off (below).
//  - Any cut is the same bytes: how a unit's work is cut into lists, segments and successive graphs with carried slots,
//    how many threads record it, what else is in the same submission, and whose segments are submitted between a
//    graph's own, never change what its passes compute. A lowering may choose cuts for speed alone.
//  - The layer orders passes, and nothing inside one. The draws or dispatches of one pass have no order among
//    themselves for memory reached by address: two of them that touch the same bytes, one writing, race (attachments
//    keep the API's primitive order). Work that must be ordered is two passes.
//  - What a Write means: at a compute or copy stage it may be partial, and the bytes it does not write stay as they
//    were; at a target stage it clears or discards the whole level and layer it is given, whatever area is drawn, so a
//    later pass that draws into part of a target and must keep the rest declares ReadWrite, which loads.
#pragma once

#include "palladion/gpu/device_class.h"
#include "palladion/gpu/pass_graph.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace palladion::gpu {

using Serial = uint64_t;  // 0 is never a submission's

// ---------------------------------------------------------------------------------------------------------------------
// Options, modes that exist for proof
// ---------------------------------------------------------------------------------------------------------------------

// Derived is the only mode for rendering. Oracle runs the same graph with a full dependency before every pass and
// between every two lists, and each submission is delivered before its submit returns: with one submitting thread, one
// submission is in flight.
enum class SyncMode : uint8_t { Derived, Oracle };

// Derived with one part removed; a device is made with one only when PALLADION_GPU_MUTATIONS=1 is set (the battery's
// script) and its options ask for it: the variable permits a mutation and never mutates a device whose
// DeviceOptions::mutation is None. Each has a witness in tests/symcheck_test.cpp.
// The hang rule, kept by the device. A device made with a mutation, of any class on any executor, refuses a pass with a
// use at kStageIndirect of anything but a Stream slot, which the CPU wrote: a negative control counts wrong pixels, and
// work whose extent the GPU's own writes decide turns a dropped edge into unbounded work or a fault, which no count
// shows, which costs a GPU for minutes and on an Apple GPU cannot be freed. The edges into and out of such a slot have
// their negative control on the CPU instead (tests/symcheck_test.cpp, SymCheckIndirect). On an Apple GPU (Metal, and
// the Vulkan-on-Metal pre-flight) it also refuses a pipeline from a module without the `mutation-safe` mark and a
// Native pass its recording call does not declare mutation-safe (List::native, NativeSafety): there a negative control
// is safe only if no loop bound, index, address or table index of a reachable kernel depends on data another pass
// writes.
enum class Mutation : uint8_t {
    None,
    InList,                  // the dependencies between passes of one list
    EarlierList,             // those a pass has on a pass of an earlier list of its graph
    Product,                 // the product dependency
    Carried,                 // the carried-slot dependency
    Upload,                  // the upload dependency
    TransferWait,            // the transfer queue's wait
    CompletionAsVisibility,  // a writer whose completion was seen is taken as visible
    QueueMemory,             // the full dependency a recording begins with before it uses the queue's memory
    SharedMemory,            // what a slot's first use waits for where others of the graph had its memory before
};
const char* mutationName(Mutation);

struct BudgetLimits {
    // Zero: a fraction of the device's memory (DeviceLimits::memoryBudget), the same whatever else holds it as the device
    // opens; a machine may cap it in machine.env. The frame budget's default is met by as much of what the system leaves
    // this process, reading by reading (Room, "The system's budget"); a limit an owner sets is not.
    // The fractions are tuning, N4's to set for production: frames a half, the other three an eighth each. They leave room
    // for what a budget does not count: resident ranges hold at most 9/8 of their limit with their size classes and kept
    // memory, and products 5/4 of theirs (Budget, "A product's memory"), so with the defaults the device holds about 0.92 of
    // its memory at most. On Vulkan the memory the CPU maps on the device, of
    // which there can be much less (10.5 GB of an L4's 24), takes streams and at most 9/8 of the resident limit. New
    // fractions keep both.
    uint64_t resident = 0, derived = 0, frame = 0, surface = 0;
};

// How long a device has nothing in flight before its idle memory is trimmed unasked (DeviceOptions::reclaimIdleMs, not
// set). Long enough that work which stops and starts again finds its memory. The same for both classes: an Apple GPU's
// memory is the machine's own, and there the system says when it is short (Budget, "Release").
constexpr uint32_t defaultReclaimIdleMs(DeviceClass) { return 600'000; }

struct DeviceOptions {
    SyncMode sync = SyncMode::Derived;
    Mutation mutation = Mutation::None;
    // Poison: every frame-local slot that is neither carried nor one of the frame's stream regions, and every surface
    // plane, is filled with `poisonPattern` at binding, a product's component as a producer first binds its memory, and
    // on every class a target Write that discards clears to the pattern instead. A test that runs twice with two
    // patterns and gets the same bytes has shown that nothing read what it did not write (rule 3's claim), and that no
    // pass leaned on a discarded target keeping its contents. Not covered:
    //  - a producer after a failed one on the same memory. It is given no fill, since what an earlier segment settled
    //    stays, so what the failed one wrote can hide what it leaves out.
    //  - a texture, frame-local or a product's component. It has no CPU view, so no fill reaches it, only the clear of a
    //    discarding target Write: a compute pass that writes part of a storage texture is not caught.
    bool poison = false;
    uint32_t poisonPattern = 0xDEADBEEFu;
    // Fill the lives: each scratch slot and frame-local texture that is not carried is filled on the GPU before its first
    // use, and one not kept after its last too, by the pattern (a texture is cleared to it as poison clears a target); a
    // product's component before its first producer's first use; and a target Write that discards clears to the pattern. Not
    // filled: under guard a slot whose size is no multiple of 4, and what only the second half of a continued render pass uses. A
    // kernel that reaches a slot by address from a pass that doesn't declare it finds the pattern there instead of what the
    // slot held, so a picture that keeps its bytes under two patterns has no such access that matters: another slot may take
    // the memory between a slot's last use and the next slot's first. For tests, and slow: the fills stand between two full
    // barriers. Vulkan alone; elsewhere it does nothing. PALLADION_GPU_FILL_LIVES=<pattern> in the environment asks for it too.
    std::optional<uint32_t> fillLives;
    // With fillLives (and then PALLADION_GPU_SHARE_MEMORY is left aside), the pattern of each slot by its name: its graph's label, which has its node or its product's in it, or
    // "slot <index>" where it has none. Asked on the threads that record, as a slot is filled: fills.h finds by it the slot
    // whose contents show though nobody wrote them.
    std::function<uint32_t(const std::string& slot)> fillOf;
    // Guard: a shader's access past the end of what it was given is an error, with the address and the shader's place,
    // and the access is not made. The layer reads its reports once the work has run, so the error counts against every
    // submission in flight then: keep one in flight to find whose it was. Each byte slot, stream region, resident range
    // and product component is a buffer of its own and of its exact size, with a gap after it, and the validation layer
    // checks every address a shader reads, writes or does an atomic at against the buffers there are. For tests: a
    // submission takes from twice to a hundred times as long, and what is placed in a frame's memory keeps a buffer
    // beside it until the frame finishes, which no budget counts. Vulkan alone, with `validation` on and a layer that has
    // the checks (src/guard_layer.h); any other device asked for it does not open. On a GPU the layer keeps 512 files open
    // for a device: the device raises the process's soft limit on open files for them, and does not open where the hard
    // one is too low. Not seen:
    //  - an access that lands in another live buffer: a wrong offset inside the range, one far enough past the end (the
    //    gap is 64 KiB) or before the start, or another slot's address;
    //  - a slot used in its frame after its last pass: its buffer lives until the frame finishes, though its place in the
    //    frame's memory is another's by then;
    //  - textures, whose access is by index, and samplers;
    //  - an exportable surface's plane past its end, where its memory has no gap.
    bool guard = false;
    // Whether slots of one graph share memory where one's passes are over before the other's begin ("Slots that share
    // memory"). Off, each lies in bytes of its own: the control in tests and timings, for the pictures are the same. Never
    // under poison or guard: Device::options says what the device took. PALLADION_GPU_SHARE_MEMORY=0 or 1 in the
    // environment sets it.
    bool shareMemory = true;
    // Whether products lie in chunks their root holds (Budget, "A product's memory"). Off, each component has memory of its own
    // that goes with it: the control in tests and timings, for the pictures are the same. PALLADION_GPU_POOL_PRODUCTS=0 or 1
    // in the environment sets it.
    bool poolProducts = true;
    // Whether Device::need gives frames a share of the queue's memory (Budget, "The queue's memory"). It takes less memory
    // and waits more: every frame's work there for the frame before it. None given: off, or on under
    // PALLADION_GPU_QUEUE_MEMORY=1 (to measure it). Never under poison or guard, whose memory is each slot's own.
    std::optional<bool> queueMemory;
    // How many chunks of each kind it has, 1 to 4, which the frames take in turn. With one, every frame's work there waits
    // for the frame before it; with more, for the one that many before, which costs as many chunks' memory. More than one is for
    // measuring alone: the frame loop reckons with one, so it asks too early for a frame that brings the next turn its chunk.
    static constexpr uint32_t kMostQueueChunks = 4;
    uint32_t queueChunks = 1;
    // Acceleration structures and ray queries (Rays, below): asked for at open, since a device opened for them enables
    // more of its driver. DeviceFacts::rays says whether it has them; one that has not opens all the same, and refuses
    // by name what needs them. Not asked for, nothing of the device differs from one that has none.
    bool rays = false;
    bool transferQueue = false;  // staged copies above the route's threshold go to the transfer queue, where one exists
    BudgetLimits budgets;
    // A directory, which is there, for the pipelines by what they are; empty: none. On Vulkan a file for each, in a folder
    // for each device and driver: written as the pipeline is made, so nothing is lost with a process that ends any way,
    // and what one process has made the next finds, those beside it too, of this build or another. When a file is read
    // its time says so, to the hour, for who takes away the ones that nobody uses. A file cut short, damaged or another
    // driver's costs what no file costs. On Metal one archive, written as the device closes.
    std::string pipelineCache;
    std::string adapter;        // pick a device by name (the CPU driver is asked for by name, never fallen to)
    // Which API: none given, Metal on macOS and Vulkan elsewhere (Vulkan on macOS is the KosmicKrisp pre-flight).
    std::optional<Backend> backend;
    // The backend's validation. Vulkan: the Khronos layer with synchronisation validation and its shader-access
    // heuristic, each error counted (Completion::errors, errorCount). Metal reads its debug layer and shader validation
    // from the environment when the process starts (MTL_DEBUG_LAYER, MTL_SHADER_VALIDATION); asked for here, a device
    // opens only with both on.
    bool validation = false;
    // The reclaim step (Budget, "Release"): the one place that frees device memory or destroys a driver object, on no
    // thread that let the memory go. With reclaimThread, it runs on a thread of the device's own: at once for what was
    // let go (its free only; frames may be in flight), at once when an admission or an allocation waits for memory it
    // could free, and to trim the idle memory once no frame has been in flight (nor any submission outstanding) for
    // reclaimIdleMs. Without, only when the owner calls Device::reclaim(), which frees by the same rules: what the
    // owner lets go of is queued and freed by no other call (the device's close apart), so an owner that never calls
    // it grows without bound.
    bool reclaimThread = true;
    std::optional<uint32_t> reclaimIdleMs;  // none given: defaultReclaimIdleMs of the device's class, as options() says
    uint32_t reclaimWarnedIdleMs = 60'000;  // at most this while the system warns that its memory is short (Release)
    // How long a range's or a product's memory or idle staging is kept for reuse without being reused, of the time the
    // device has work (Release). Long, because the budget bounds what is kept, and a loop that comes back to its most
    // uploads at once after this time pays a make on a frame's path and a free beside its submits (seen on an L4 at
    // 1 s).
    uint32_t reclaimKeptMs = 10'000;
    // Where the driver tells a budget: the system warns while the budget leaves this process less than this beyond what
    // it holds (Room, "The system's budget"). None given: 1/16 of the heap, provisional: nothing has measured it.
    std::optional<uint64_t> lowHeadroomBytes;
    // Submission timing: each Completed submission's GPU interval (Completion::gpuStartNs, gpuEndNs). Off, the interval
    // is zero and costs nothing: on Vulkan a submission then carries no timestamp write, query or command buffer of its
    // own (timing it orders its queue), and Metal reads no interval. Tests and tools that read the interval turn it on;
    // a rate is measured with it off (the plan's residue 37).
    bool submissionTiming = false;
    // DeviceLimits::textureBorder as a test gives it, a power of two of at least 64 KiB, or 0 for none, in place of the
    // device's own. A small one lets a device with little memory show what a large frame meets.
    std::optional<uint64_t> textureBorder;
    // Vulkan: how many timestamps one command list may write; those past it are not written. More only for a program that
    // times every dispatch of a frame, which may have hundreds.
    uint32_t timestampsPerList = 64;
};

// ---------------------------------------------------------------------------------------------------------------------
// Completion and errors
// ---------------------------------------------------------------------------------------------------------------------

// Refusals and Invalidated. A refusal that counts an error is for what the caller could know at the call. What depends
// on another recording's later failure or stop is never an error against the dependent: it is accepted and Invalidated.
// (A frame loop stops a job's output on a counted error; with frames in flight, a cancelled or failed frame must not
// turn its neighbours into counted errors, nor leave them waiting for something that will never be submitted.)
// A segment whose dependency failed or stopped is Invalidated: it delivers onSegment and onDone in serial order, gives
// no bytes to a capture or a readback, reports no timestamp and returns its budgets, whether or not anything ran on the
// device; what is bound to its writes is in turn Invalidated (a product it would have produced is Failed, a slot it
// would have kept is not kept). The layer may run nothing on the device for a segment it knows at submit will be
// Invalidated. Running nothing is no command buffer of a segment, no dispatch, no bytes; the layer's own initialisation
// of new images may still be recorded. A recording so stopped with segments left is Refused, with no error counted;
// refusal() names the segment. A caller's mistake in the same submit is still refused and counted (Device::submit), as
// it would be without the dependency.
enum class Outcome : uint8_t {
    Completed,
    // The device refused or faulted this submission, or an owner rejected a segment of it (SegmentEvent). A submission
    // carrying several frames' segments is Failed when any one of them is; a frame's own outcome is read from its
    // segments, not from the submission. A submission's outcome is the worst of its segments' after their hooks:
    // Failed over Invalidated over Completed.
    Failed,
    Invalidated,  // it read a product or an upload, or used a carried slot (read it or wrote it), whose last writer
                  // failed, was rejected, was invalidated or will never run (its recording stopped before submitting
                  // it); or an earlier segment of its own recording failed, was rejected or was invalidated
};
const char* outcomeName(Outcome);

// The incident record. Every error the layer counts is one incident, and Device::errorCount() is how many have been
// counted: an incident's id is errorCount() as it was counted, so ids run 1, 2, 3, ... with no gap and none counted
// twice. Every field is fixed when it is counted, but one: an incident with no scope counted while no submission was
// outstanding has pendingNext set, and gains the serial of the next submission of work made (not a mark), which carries
// it; pendingNext then clears. That is the record's only change, made once; nothing else of an incident ever changes.
//
// What it was counted against (its scope), and so who it affects:
//  - a recording (scope Recording, `recording` set, `serials` empty): a rule of this interface broken while recording,
//    or a validation message raised on a thread recording one of its lists. Delivered with the next of its segments
//    to be submitted (whose outcome it makes Failed; the recording's later segments then Invalidated; other recordings'
//    segments in that submission and the staged copies at its head untouched), or by its onDone when none is. A
//    refused submit of a Done recording is one too, delivered by nothing (Device::submit);
//  - a submission (scope Submission, one serial): raised inside submit, or the device's verdict on it (on Metal each
//    error a commit's feedback reports is an incident of its own, so a submission split into several commits can carry
//    several). Metal's window for them is bounded: the worker waits up to 10 s once it observes that submission's
//    signal, and drops non-loss feedback after that wait times out; the submission's outcome is then unknown and it
//    carries one incident of the layer's own (LayerRule::FeedbackLate) in place of what has not arrived. A dropped
//    error is never counted against another submission (a loss in it still ends the process);
//  - nothing in scope (scope Unscoped: a validation message on a driver thread, a late callback): every submission of
//    work outstanding when it is counted, listed in `serials`, each of whose completions carries its id; with none
//    outstanding, pendingNext (above). It is one incident however many submissions it stops.
enum class IncidentScope : uint8_t { Recording, Submission, Unscoped };
// What raised it.
enum class IncidentSource : uint8_t {
    Interface,   // a rule of this interface broken (domain Layer, its code a LayerRule)
    Validation,  // the backend's validation (Vulkan's Khronos layer: domain Validation)
    Backend,     // the backend could not do what was asked, or found the device's output incomplete (domain Layer)
    Device,      // the device's verdict on a submission (Metal's commit feedback; a VkResult)
    Injected,    // a test's injection (testkit, the trace device's)
};
// The code's domain: the code is the native value of that domain.
enum class IncidentDomain : uint8_t {
    Layer,               // a LayerRule
    Validation,          // a validation message's id number (Vulkan: messageIdNumber; codeName its pMessageIdName)
    Vulkan,              // a VkResult
    MetalCommandQueue,   // MTL4CommandQueueErrorDomain's MTL4CommandQueueError (Metal 4's commit feedback)
    MetalCommandBuffer,  // MTLCommandBufferErrorDomain's MTLCommandBufferError
    MetalOther,          // an NSError of another domain (its name in the text)
};
// The layer's own codes (domain Layer).
enum class LayerRule : int64_t {
    Record = 1,        // Device::record refused the graph, its bindings or its frame
    Pass = 2,          // a pass opened against its declaration or out of order, or work recorded into it refused
    Bump = 3,          // the bump helper's check (PassEncoder::bump)
    ListEnd = 4,       // a list ended with a pass open or passes not recorded
    Submit = 5,        // a segment that cannot be submitted (Device::submit)
    Pipeline = 6,      // a pipeline the device could not make
    Reclaim = 7,       // Device::reclaim called on a thread of the frame's path
    BackendRefused = 8,          // the backend could not record what was asked (a driver refused what it needs)
    FeedbackLate = 9,            // Metal: a submission's commit feedback did not arrive within its bound
    TimestampsUnwritten = 10,    // a submission's timestamps were not all written
    Injected = 11,               // a test's injection with no native code
    TurnLost = 12,               // Metal: a submission's acceleration structure builds ran out of their order
};
const char* incidentScopeName(IncidentScope);
const char* incidentSourceName(IncidentSource);
const char* incidentDomainName(IncidentDomain);
const char* layerRuleName(LayerRule);
// MTL4CommandQueueErrorTimeout's value (MTL4CommandQueue.h; the Metal backend asserts it), so a timeout is a value on
// every platform: the system ended a command buffer that ran too long.
inline constexpr int64_t kMetalCommandQueueTimeout = 1;
struct Incident {
    uint64_t id = 0;  // errorCount() as it was counted
    IncidentScope scope = IncidentScope::Unscoped;
    IncidentSource source = IncidentSource::Interface;
    IncidentDomain domain = IncidentDomain::Layer;
    int64_t code = 0;          // the domain's native value
    std::string codeName;      // its name where the domain names it (a LayerRule's, a Metal error's, a message id's)
    std::vector<Serial> serials;  // the submissions it was counted against (Submission: one; Unscoped: every one)
    uint64_t recording = 0;       // Recording: the recording's id (Recording::id)
    bool pendingNext = false;     // Unscoped, counted with none outstanding: the next submission of work will carry it
    std::string text;             // what it says, as text that names no machine
    bool metalTimeout() const {
        return domain == IncidentDomain::MetalCommandQueue && code == kMetalCommandQueueTimeout;
    }
};
// Device::errors' answer: the incidents after `sinceId` that the record still holds, in id order, and in the same answer
// what it no longer holds, so a truncated list can never be taken for a whole one.
struct IncidentRead {
    std::vector<Incident> incidents;
    uint64_t count = 0;      // errorCount() as read, under the same hold: the last id
    uint64_t firstHeld = 0;  // the oldest id the record holds (count + 1 when it holds none)
    uint64_t lost = 0;       // ids after sinceId no longer held (counted, then overwritten): none returned for them
};
// The record holds the last kIncidentRecord incidents. An owner that reads at each completion, from the last id it
// read, meets no gap unless more than kIncidentRecord incidents are counted between two of its reads. With validation
// off, the incidents counted between two completions are bounded by three terms:
//  - one per recording stopped by a rule of this interface (a recording counts at most one rule broken: it stops);
//  - one per refused call of the owner's (a submit refused against a Submitted or Done recording, a pipeline the
//    device could not make, a reclaim on the frame's path);
//  - one per commit of each submission in flight (Metal's feedback errors, one per commit: a submission is split at
//    each Timestamp pass), plus at most one of the layer's own per submission (its feedback late, or its timestamps
//    unwritten).
// So a loop whose recordings, refused calls and commits in flight between two completions number fewer than
// kIncidentRecord never meets a gap reading at each completion. With validation on, a flood of messages can pass it,
// and `lost` says so.
inline constexpr uint64_t kIncidentRecord = 4096;

struct Completion {
    Serial serial = 0;
    Outcome outcome = Outcome::Completed;
    // The ids of the incidents counted against this submission (Incident, above), ascending: its own, the unscoped ones
    // counted while it was outstanding, and its recordings' delivered with its segments. Every incident is counted
    // against a submission or a recording and delivered with a completion, and also in Device::errorCount(), which the
    // zero-error rule reads; one exception, a refusal of a Done recording's submit, is in errorCount(), the record and
    // the recording's refusal() alone (Device::submit). Read what each says with Device::errors.
    std::vector<uint64_t> incidents;
    // Why it is not Completed where no incident says so, as text that names no machine: a recording's onDone carries
    // the recording's refusal() (a rule broken, memory refused, a rejected segment, a stop); a serial the device no
    // longer holds, or never made, says that. Empty otherwise: an incident's text is in the record.
    std::string what;
    // Completed, on a device with timestamps made with DeviceOptions::submissionTiming on; else zero.
    uint64_t gpuStartNs = 0, gpuEndNs = 0;
};

// A lost device ends the process. At the first detection of a loss, on the detecting thread, the layer writes one
// reason line with a single unbuffered write to stderr and ends the process; no exit handler, static destructor or GPU
// teardown runs, no callback is called and no lock of the layer's is taken on that path, and there is no hook (crash
// only: what must be durable already is). The line:
//   [gpu] device lost: <vulkan|metal|trace> <result name> (<domain>/<code>) serial <n|unknown>: <detail>
// The detection sites, each with its death test (DeviceLoss.*, named after it, on the trace device and, where a loss
// injects without undefined behaviour, on hardware):
//  - a failed wait: the completion thread's wait for a submission fails (Vulkan: any result but success or timeout)
//    (AFailedWaitEndsTheProcess);
//  - a queue that refuses or fails a batch (Vulkan: any error of vkQueueSubmit2) (ARefusedBatchEndsTheProcess);
//  - a device fault the driver reports outside a wait or a submission (Vulkan: any error of a completion-counter read,
//    the stall watchdog's or the observer's, of a timestamp query's results, or of the close's idle wait), on whichever
//    thread reads it, idle device included (ADeviceFaultEndsTheProcess);
//  - the end-time observer's error (Vulkan: its wait fails) (AnObserverErrorEndsTheProcess);
//  - Metal's loss errors: a commit's feedback, or a command buffer's error, of a loss class, from any commit of a
//    submission split over several (AMetalLossErrorEndsTheProcess);
//  - an exception out of a backend's submit (AThrowingSubmitEndsTheProcess): the fault may be the layer's, so it ends
//    by SIGABRT after the line, for a dump.
// Every other loss ends the process: _exit(kDeviceLostExit), no signal and no core file. A loss the list misses ends at
// the stall watchdog (the backstop, not a design path). Metal's errors of other classes (Timeout among them) fail
// their submission and lose nothing.
inline constexpr int kDeviceLostExit = 86;  // outside sysexits (64-78) and the shell's 126 and up

// Thrown by Device::wait for a serial that did not complete.
struct SubmissionFailed : std::runtime_error {
    Serial serial;
    Outcome outcome;
    SubmissionFailed(Serial s, Outcome o, const std::string& what) : std::runtime_error(what), serial(s), outcome(o) {}
};

// Thrown by Device::wait for a serial too old for the device to tell how it ended (Device::wait says which).
struct SerialForgotten : std::runtime_error {
    Serial serial;
    SerialForgotten(Serial s, const std::string& what) : std::runtime_error(what), serial(s) {}
};

// ---------------------------------------------------------------------------------------------------------------------
// Memory: four classes (B5, B6)
// ---------------------------------------------------------------------------------------------------------------------
//
// | What a pass author holds                      | Class          | Made by                  | Lives until            |
// | a resident range, or a table entry            | resident       | Device::allocate under a | retired by its owner   |
// |                                               |                | budget its owner names   | and its last pin gone  |
// | a frame's slots                               | frame-local    | Device::admit, then each | the frame is released  |
// |                                               |                | recording's bindings     | and its last recording |
// |                                               |                |                          | is done                |
// | a product, with its components                | shared derived | Device::product          | dropped by its owner   |
// |                                               |                |                          | and its last pin gone  |
// | acceleration structures                       | as their slot: the frame's own, or a product's component (Rays)    |
// | a surface                                     | encoder surface| Device::surface          | the owning session ends|
//
// Resident means written once from the CPU and then immutable, whoever owns it: a package's resources, a generator's
// remembered output, a shared product the CPU wrote. None is in a graph. A table index (TableIndex) is the only name
// long-lived data may hold; an address appears only in per-frame data. Every allocation answers location(): the
// backend's buffer object and the offset in it, with address == gpuAddress(buffer) + offset (Phase 2's acceleration
// structure builds on Apple7 and Apple8 need it).

using TableIndex = uint32_t;
constexpr TableIndex kNoTableIndex = ~0u;

struct Location {
    uint64_t buffer = 0;  // the backend's buffer object (an id<MTLBuffer> or VkBuffer, as an integer)
    uint64_t offset = 0;
};

namespace detail {
struct TicketAccess;  // the core builds and judges tickets and refusals; callers only pass them back
struct LineageShape {
    uint64_t digest = 0, operation = 0;
    uint64_t fields[8] = {};  // the largest fixed shape is an admission; a list uses its count and second digest
    bool operator==(const LineageShape&) const = default;
};
}

// The obstacle a waiting refusal met (RoomTicket::obstacle, Refusal::obstacle): what kind of room its ticket waits for.
enum class RoomObstacle : uint8_t {
    None,     // no ticket: the refusal does not wait (None, OwnEvent or Never)
    Bound,    // a root's frame pool at its bound: a batch of its idle chunks to their free, or a holder's return
    Budget,   // a budget on its chain: a credit (a return, a raised limit) or a lowered limit that makes it impossible
    Device,   // the device: a non-speculative return, a credit, the cohort's recovery, or nothing able to come back;
              // the gate form's standing refusal (a retry held back at the gate, gpu.h "Room") carries it too
    Gate,     // the gate: a maker in flight or a speculative free pending under pressure
    Surface,  // a surface the reservation names is not free
    Growth,   // a growth waits on its chain, and growths go first
    Frame,    // the frame's own room (a frame-local shortage): its caller grows the frame, or a slot comes back
};

// A refusal's ticket: what a Refusal that waits carries, and the only thing Budget::whenRoom waits on (Release,
// "Room"). It names the obstacle the attempt actually met, the budget it was refused under (or, for a frame-local
// shortage, the frame) and what it sampled there. It may be kept and registered later: a registration judges it
// against the device's state then, so an event between the refusal and the registration is not missed. Empty unless it
// came from a Refusal that waits.
// Its form: plain ids and generations, trivially copyable, so that copying it touches no shared count and a Refusal,
// and an answer struct that holds no object (Frame::StreamAnswer), is trivially destructible. The ids are the device's
// identity (unique in the process), the budget's address (every budget of a device lives as long as the device), a
// frame's admission number, and the samples (marks; or the non-speculative return generation, credits and cohort; or
// the return generation; or the frame's generation) with the request's bytes. A placement's ticket (record,
// Frame::stream) also carries its frame's number and usable-local-change generation (moved by a slot coming back or the
// last readback hold dropped; not by the recording's own unwind), so its own frame's room coming back calls it too,
// judged at registration as well. A refusal for the device's own memory outside the frame's arenas (a pass's attachment
// view at open) is a Device ticket that carries no frame generation: the frame's local room cannot answer it. A device
// refusal no fresh make caused (a placed texture in an arena the frame holds, a pass's memory) is marked so: its
// request adds no charge, so a lowered limit, which revokes nothing held, never makes it impossible; every other
// ticket's request is its whole bytes.
// Budget::whenRoom resolves them under the device's lock, which it takes anyway: another device's ticket, or a frame's
// whose frame is gone, is refused there (false), keeping nothing. A frame is found by number in a table only a refusal
// that names the frame adds it to, and that only such a frame's destruction takes it out of (a flag it reads), so no
// lock and no lookup is added to a path that does not wait.
class RoomTicket {
public:
    RoomTicket() = default;
    explicit operator bool() const { return obstacle_ != 0; }  // a wait (non-empty)
    // The obstacle the attempt met first, in its entry's order of checks (None for an empty ticket).
    RoomObstacle obstacle() const { return RoomObstacle(obstacle_); }
    // The request's bytes, as the budget it was refused under charges them (0 for an empty ticket):
    //  - an admission: the most it would add to one budget on its chain. That is its frame charge (Device::frameCharge,
    //    each part at its chunk size), and what its share's charge (Device::queueCharge) is above the most that a frame there is charged already for the
    //    chunk it would join, or all of it for a chunk to be made or taken from the idle;
    //  - a creation: a range's or a texture's aligned bytes, a product's components' total, a surface's planes' total;
    //    Product::resize, the component's new aligned size; a staged copy, its staging charge;
    //  - a placement (record, Frame::stream, a readback hold): the reservation its frame needs with the placement made
    //    (the frame's reservation, plus what the new chunk, or the readback chunk's rest, adds beyond it); a device
    //    refusal at record time no fresh make caused (a placed texture, a pass's memory), the frame's reservation,
    //    which a registration judges as no new charge;
    //  - a Frame ticket: 0 (the frame's own room, which its caller grows).
    uint64_t bytes() const { return bytes_; }

private:
    friend struct detail::TicketAccess;
    uint8_t obstacle_ = 0;         // Bound, Budget, Device, Gate, Surface, Growth, Frame (0: empty)
    uint64_t device_ = 0;          // the device's identity
    const void* scope_ = nullptr;  // the budget it was refused under
    uint64_t frame_ = 0;           // a frame's admission number: a Frame ticket's frame, or a placement's (0: none)
    uint64_t sample_[3] = {};      // marks; or return generation, credits, cohort; or return generation; or frame's
    uint64_t bytes_ = 0;           // the request, for a lowered limit that makes it impossible
    uint64_t frameGen_ = 0;        // a placement's (not a Frame ticket's): its frame's usable-local-change generation
    bool noMake_ = false;          // a device refusal no fresh make caused: judged on no new charge
    uint64_t serial_ = 0;          // the refusal that recorded its frame's wait: only it wakes that record (0: none)
};

// A request's lineage at the gate (Release, "Room"): what a refusal of an admission or a creation hands back
// (Refusal::lineage) and its retry presents (Reservation::retryOf; `retryOf` of Device::allocate,
// allocateTexture, stage, product and Product::resize), so that the layer can tell a retry of the same request from an
// independent equal one, and keeps no record of either. It carries the marks the gate's decision read at the request's
// last gated entry (the device's non-speculative return generation, and its root's credits: a credit anywhere on the
// chain it is charged along), the device and the root, and the request's shape. A different operation or count is
// always an arrival. The operation and its fixed fields compare exactly: an admission's four part sizes, surface
// count and loan policy; a range's usage and bytes or texture description; a staged copy's range bytes; a resize's
// product, component and new bytes. Sizes are as asked, not as charged. For product components and planes the count
// compares exactly and the list contents (kinds and requested bytes or texture descriptions, in order) compare by
// two separately computed 64-bit hashes: the lineage stays a fixed-size, trivially copyable value whatever the list length.
// A double collision could wrongly answer Wait or even Never when nothing can come back. Its estimated chance
// per pair is 2^-128 if the hashes behave as independent uniform functions.
// Empty unless a gated entry was made. A call presenting none, or one whose device, root or shape does not match
// the call, is an arrival, not an error. A frame keeps its own lineage in the layer, with no argument: record's
// placed-slot list or Frame::stream's key and bytes, and the fresh part's kind and size, all compared exactly.
class Lineage {
public:
    Lineage() = default;
    explicit operator bool() const { return entered_; }

private:
    friend struct detail::TicketAccess;
    bool entered_ = false;
    uint64_t device_ = 0;
    const void* root_ = nullptr;
    detail::LineageShape shape_;
    uint64_t returnGen_ = 0, credits_ = 0;
};

// Why a call did not get what it asked for: the one vocabulary of every refusing entry, returned with the refusal
// itself (an accessor on the answer object, or a member of the answer struct), never side state.
// Which states each entry answers (callers rely on it):
//  - Admission::refused, ResidentRange::refused() and Staged::refused() answer only None, Wait or Never. Their tickets
//    are never Frame tickets, and the budget each was refused under (a root or a child) lives as long as its device,
//    so Budget::whenRoom on that device never answers false to one of them;
//  - Product::refused() answers None, Wait or Never; Product::resize may also answer OwnEvent(LastUnbind) and
//    OwnEvent(ProducerSettles). Their Wait tickets have the same guarantee: never Frame tickets, and the budget each
//    was refused under (the product's, a root or a child) lives as long as its device;
//  - Recording::ReadbackAnswer::refused answers only None, OwnEvent(ReadsInHook), OwnEvent(AHolderEnds) or Never,
//    never Wait;
//  - a placement (Recording::refused(), Frame::StreamAnswer::refused) answers Wait, OwnEvent(AHolderEnds),
//    OwnEvent(LoansEnd) or Never; a Frame ticket (a frame-local shortage) is the only ticket that can outlive its
//    scope, and whenRoom then answers false.
// Every Never's text (the entry's text accessor) says why the answer is final: the device's final refusal ("refused by
// the device, and nothing the device holds can come back") is told apart from a request larger than a budget can ever
// hold ("is larger than budget '<name>' can ever hold (its limit is <n> bytes)"). Never is answered only from a check
// against the state at the moment of the answer, never from a sample taken earlier in the call.
class Refusal {
public:
    enum class State : uint8_t {
        None,      // not refused
        Wait,      // refused for now: ticket() is what Budget::whenRoom waits on
        OwnEvent,  // refused, and no room event answers it: the event action() names, which the caller observes itself
        Never,     // refused for good: the same request is refused again whatever else happens
    };
    // An own event the retry meets stands over a wait met earlier in the same call: the caller's act comes first, and
    // the request it then makes meets the device afresh.
    enum class Action : uint8_t {
        None,
        LastUnbind,       // Product::resize: the last recording that binds the product's old memory is done with it
        ProducerSettles,  // Product::resize while the product is Producing: its producing submission settles
        // Recording::holdReadback: the hold is not granted and cannot be waited for (its frame's budget has no room
        // for the readback chunk's charge); the bytes stay readable until the hook returns: the caller copies or
        // consumes them there, or ends the frame.
        ReadsInHook,
        // A scope is stalled: nothing returns there unless one of the frames holding memory in it ends. The caller
        // ends one or more of them, this frame or others, by its own order. The answer is for a caller that can end
        // any frame in the scope (callers sharing a scope arbitrate among themselves), and that caller keeps two
        // conditions: (i) a survivor: at least one frame holding memory in the scope is not ended by it; (ii)
        // readmission after service: a frame it ended on this answer is not readmitted to the scope before a frame
        // that survived has been served there since (a placement, admission or grow of it answered None, or it
        // completed or was ended for another reason). It rests on the holders' contract: a frame or a readback hold
        // that holds memory and is not waiting is eventually ended or dropped by its holder without needing a
        // waiting frame to progress. A caller in which at most one frame per scope waits while holding memory can never
        // receive it (Release, "Stalls").
        AHolderEnds,
        // A placement: this frame's own loans are the obstacle; a redo admitted without loans (Reservation::noLoan)
        // does not meet it, since no chunk is lent to such a frame at its admission or for any placement after it.
        // Answered at the pool's bound and its chain's credit, and where the standing refusal would answer Never;
        // while a loan holds no block, the layer gives it back under the same lock instead.
        LoansEnd,
    };
    Refusal() = default;
    State state() const { return state_; }
    explicit operator bool() const { return state_ != State::None; }  // refused
    bool waits() const { return state_ == State::Wait; }
    bool never() const { return state_ == State::Never; }
    const RoomTicket& ticket() const { return ticket_; }  // Wait: the token; empty otherwise
    // Its ticket's (RoomTicket::obstacle, bytes): only a Wait carries a ticket, so None, OwnEvent and Never read None
    // and 0.
    RoomObstacle obstacle() const { return ticket_.obstacle(); }
    uint64_t bytes() const { return ticket_.bytes(); }
    Action action() const { return action_; }             // OwnEvent: the event; None otherwise
    // An admission's or a creation's: what its retry presents (Lineage). Empty when no gated entry was made.
    const Lineage& lineage() const { return lineage_; }

private:
    friend struct detail::TicketAccess;
    State state_ = State::None;
    Action action_ = Action::None;
    RoomTicket ticket_;
    Lineage lineage_;
};

// A budget for one class of memory. A device has one per class (resident, derived, frame, surface); a budget may be
// divided into child budgets, which is how N4 gives a job or a priority class its share (NX7). Staging memory counts
// against the resident budget until its copy has completed.
// A budget counts the bytes its owners asked for, 256-byte aligned, so what an owner adds up is what used() says and
// what the limit is compared with. The device can hold more. Resident ranges take size classes (Device::allocate), so
// what they and their kept memory (Release) hold is at most an eighth over the limit. What products hold, with the gaps,
// kept chunks and roundings, is kept within a quarter over it (Release, "A product's memory").
class Budget {
public:
    virtual ~Budget() = default;
    virtual const std::string& name() const = 0;
    virtual uint64_t limit() const = 0;
    // What new requests are held to now. For the device's frame budget, the smaller of its limit and what the system's
    // budget leaves new frames (Release, "The system's budget"): on a card that others fill it is below the limit, and an
    // owner that reckons with the limit alone finds room where an admission answers Wait. For every other budget, and
    // for a child of the frame budget, its own limit. From any thread, with no lock and no driver call. Beside a changed
    // limit it changes only as the system's budget is read: as the device opens, at each reclaim step, and once a second
    // while it is lowered. A rise is a marked change, which calls the admissions that wait under the frame budget; a fall
    // calls nobody (Reclaimed::frameBound tells it to who reclaims). It is an estimate's, not a limit: it counts the
    // memory of the GPU's own heap alone, and a frame larger than it is admitted once none but its asker's hold any.
    virtual uint64_t bound() const { return limit(); }
    // What is charged now. A root's also has what its products hold past its hold (Release, "A product's memory"): there it is
    // more than its owners add up, until they let go of so much.
    virtual uint64_t used() const = 0;
    // Changes the limit, under the device's lock, from any thread (an owner's call). Raising it is a real return: every
    // waiter under the root whose retry now gets further is answered, as a release answers it. Lowering it revokes
    // nothing held: what is charged stays charged, and new charges are refused, or wait, until the use under it is
    // within the new limit; it is a marked change all the same, so an admission waiting under it is called, and its
    // retry, if its reservation is larger than the new limit can ever hold, is answered never, as a growth waiting under
    // it that is larger is refused, as Frame::grow refuses one at once. A root's frame pool is bounded by its root's
    // limit: lowered below what the pool holds, its idle chunks beyond are freed by the reclaim step (pressure), and no
    // new chunk is made until the pool is within it, an admission's chunk not yet begun included (the admission is
    // undone and waits). No priority among sibling budgets follows from it: whoever retries first after a return is
    // served first, as before.
    virtual void setLimit(uint64_t bytes) = 0;
    // A child whose use also counts against this budget, of at most `limit` bytes.
    virtual Budget* child(std::string name, uint64_t limit) = 0;
    // The only wait (Release, "Room"): `fn` is called once, when the ticket's event has come: before this call
    // returns, on the calling thread, when it has come already (so an event between the refusal and this call is never
    // missed); else on the thread whose call made it so (a completer's, the reclaim step's caller's, or an owner's whose
    // list end, drop, resize or release gave memory back), before that call returns. Never under the layer's lock, so
    // never under a mutex some other thread's caller holds. It is short and does not block; it may call back into the
    // layer. Like every hook the layer calls (onSegment, onDone, onComplete, a growth's callback), it does not throw: a
    // throw terminates. A call means "retry now"; a spurious one is allowed: a retry refused again answers again. It
    // waits on the ticket's own scope, whichever budget of the ticket's device it is called on. False, keeping nothing,
    // for an empty ticket (a Refusal that does not wait), another device's ticket, or a Frame ticket whose frame no
    // longer exists; never for any other ticket of this device (the budget it was refused under lives as long as its
    // device). A closing device calls no waiter. Memory the device gets back from outside the layer (another process's,
    // the driver's own) is no event: a wait on the device retries on the layer's events or at its owner's pace, never
    // on that lift alone.
    virtual bool whenRoom(const RoomTicket&, std::function<void()> fn) = 0;
};

enum class RangeState : uint8_t {
    Refused,    // its budget refused it: it has no pointer, no address and no index
    Allocated,  // allocated, not yet written
    Uploading,  // its staged copy is queued or submitted
    Published,  // a mapped write its owner declared complete, or a staged copy whose submission completed
    Failed,     // its staged copy's submission failed; its readers are Invalidated
    Retired,    // its owner retired it; its memory goes when its last pin is released
};

// What a resident byte range may be read as, chosen at allocation (Device::allocate).
//  - Bytes: memory reached by address. The default, and exactly what every range was before Index existed.
//  - Index: as Bytes, and also an indexed draw's index source (PassEncoder::drawIndexed, IndexSource::Kind::Pinned).
//    Such a range is a buffer of its own, of its own kind, so the backend's index usage never lands on memory another
//    range shares: on Vulkan a VkBuffer with INDEX_BUFFER usage and its own device memory, on Metal its own MTLBuffer
//    (no usage exists there); a retired one is kept for reuse only by another Index range of its size. Every resident
//    range is already a buffer and an allocation of its own (at least 256 bytes, rounded as the driver asks), so Index
//    costs no resident memory granularity beyond Bytes. Its staged copy's dependency also reaches the index fetch
//    (kStageIndex): an indexed draw's read of it is ordered after its upload, on every route the upload takes. A Bytes
//    range's upload dependency, buffer and memory are exactly as before. An Index range read by address alone is legal.
enum class ResidentUsage : uint8_t { Bytes = 0, Index = 1 };

// Resident memory: a byte range, or a table entry (a texture or a sampler). A refused range stays absent, never present
// with old bytes, so the next frame that needs it asks again. An owner that marks a range uploaded before it is
// published is the defect this state machine removes.
class ResidentRange {
public:
    virtual ~ResidentRange() = default;
    virtual RangeState state() const = 0;
    // What it was allocated as (Bytes for a texture or a table entry).
    virtual ResidentUsage usage() const = 0;
    virtual const std::string& label() const = 0;
    virtual uint64_t bytes() const = 0;
    virtual std::string refusal() const = 0;  // Refused: why, for people (a Never's says why it is final)
    virtual Refusal refused() const = 0;      // Refused: Wait or Never; None otherwise
    // The serial of the submission that carried its staged copy: from the one that takes the copy (the next submission
    // of work made after Staged::commit, a frame's submit or flushUploads' own; or, where the transfer queue takes it
    // at once, that submission, as commit returns) and from then on, whatever the range's state. Zero before then: no
    // copy committed, or one committed and still queued (a submit refused carries nothing, so the copy waits for the
    // next). Zero means "no carrier yet", never "not staged": a range Uploading with zero is queued. It changes exactly
    // once, from zero to its carrier. The range is Published or Failed at that submission's final outcome (Staged::commit), so an owner reads
    // its verdict from that serial's completion, whichever owner's submission carried it.
    virtual Serial uploadSerial() const = 0;
    // Mapped resident memory: the CPU's pointer, for a write in place (null when the range is not mapped or has none).
    virtual std::byte* cpu() = 0;
    virtual Location location() const = 0;
    virtual TableIndex index() const = 0;  // a table entry's index once published (kNoTableIndex before, or for bytes)
    // A texture's DescriptorHandle, as Pin::handle gives it, from its allocation on (0 for bytes and where refused). For
    // an owner that writes a recording's stream before it records: what reads the handle there reads it under a pin the
    // same recording takes, of the range or of a group that names it. Once the last holder of a texture has gone, its
    // handle may be another's.
    virtual uint64_t handle() const = 0;
    // Likewise the address of a range of bytes, as Pin::address gives it (0 for a texture and where refused).
    virtual uint64_t address() const = 0;
    // A mapped write is complete: Allocated -> Published.
    virtual bool publish() = 0;
    // The owner is done with it: no new pin; its memory and its charge go when the last pin is released and no handle of
    // its owner's or of a ResidentGroup that names it is left.
    virtual void retire() = 0;
};

// Resident ranges of one device, of bytes or textures, one at least, that recordings pin together (Device::group), in an
// order that never changes. It holds them as an owner's handles do: a range retired keeps its memory and its charge while a group names it,
// though no pin of it is taken again, and one whose owner dropped every handle without retiring it can still be pinned
// through the group. So whoever retires a range lets go of the groups that name it.
class ResidentGroup {
public:
    virtual ~ResidentGroup() = default;
    virtual uint32_t size() const = 0;
};

// Mapped staging memory for one resident range's copy. Empty bytes(): refused (refused()), and the range stays as it
// was (an Allocated range's readers' pins are refused).
class Staged {
public:
    virtual ~Staged() = default;
    virtual std::span<std::byte> bytes() = 0;
    // Queues the copy; the range is Uploading from then. Queued copies are recorded ahead of every segment of the next
    // submit, or go at once to the transfer queue where the device has one and the option is on, so a reader that
    // pinned an Uploading range is always behind its copy. False when there is nothing to commit (committed already,
    // refused staging memory, or another writer won). The range follows the final outcome of the submission that
    // carried the copy (ResidentRange::uploadSerial): Published when no incident was counted against it, Failed when
    // one was, settled after that submission's final count of errors and before its hooks' onDone; never Published
    // and then Failed.
    virtual bool commit() = 0;
    // Empty bytes(): Wait (the resident budget, or the device, refused the staging memory) or Never (the range cannot
    // be staged: another device's, not Allocated, or a charge larger than the resident budget can ever hold). None
    // when bytes() is not empty.
    virtual Refusal refused() const = 0;
    virtual std::string refusal() const = 0;  // refused: why, for people (a Never's says why it is final); else empty
};

enum class ProductState : uint8_t {
    Empty,      // nothing has produced it
    Producing,  // a recording binds it `produced`; Complete or Failed at the final settlement of the submission that
                // carries the segment holding its last write (SegmentEvent)
    Complete,   // readable: immutable from then on
    Failed,     // its producing segment failed, was rejected or invalidated, or its producer stopped before
                // submitting the segment holding its last write; a later recording may produce it again
    Refused,    // its budget refused its memory
};
// A reader and a product that failed: a reader recorded while the product is Producing names that producer, so
// submitted after the producer failed it is accepted and Invalidated, and gets no bytes, whether or not a new producer
// has begun; so is one whose producer stopped before submitting the product's last write. A reader of a product that
// is Empty or Failed when it is recorded is refused at record, by the product's name, and its recording is Refused at
// once with no lists (Recording::lists): a Failed product's reader with no error counted, since that depends on another
// recording's failure (Outcome: never an error against the dependent); an Empty product's with one counted (rule
// Record), since its caller could know that nothing had produced it. In each case the owner records the reader again
// once the new producer is recorded, and submits it behind that producer. A Refused product stays Refused: a
// recording that binds it, reader or producer, is refused when recorded, with the product's refusal; its owner makes
// another.

// A shared-derived product: components produced by one recording, readable together once the submission carrying the
// segment that holds the product's last write has its final settlement (SegmentEvent).
struct ComponentDesc {
    SlotKind kind = SlotKind::Bytes;
    uint64_t bytes = 0;  // Bytes, Structure
    TextureDesc texture;
    std::string label;
};
class Product {
public:
    virtual ~Product() = default;
    virtual ProductState state() const = 0;
    // Refused: why (the budget that refused it, by name; the device; or a component of no bytes, by its label: a
    // device allocates at least 256 bytes, which a budget charging nothing could not count).
    virtual std::string refusal() const = 0;
    virtual Refusal refused() const = 0;  // Refused: Wait or Never; None otherwise
    virtual const std::string& label() const = 0;
    virtual size_t components() const = 0;
    virtual const ComponentDesc& component(size_t) const = 0;
    virtual Location location(size_t component) const = 0;
    // Failed (or Empty): a component's new size, for the next producer (an owner that sizes its retry). New memory at
    // once; the old memory goes when no recording binding it holds it any more (Recording), without waiting here, and
    // stays charged to the product's budget until then. So while a recording holds the old memory the new needs room
    // of its own, else the difference. Refused, it changes nothing:
    //  - None: resized;
    //  - OwnEvent(LastUnbind): a recording still binds the old memory and the budget has no room for both, but would
    //    have once the old memory is unbound (that last unbind credits nothing: the product still holds it, so no room
    //    event answers it; the caller observes its recordings' ends);
    //  - OwnEvent(ProducerSettles): the product is Producing (or a producer began during the resize);
    //  - Wait: the budget or the device refused the new memory (a ticket), or another resize of the product is in
    //    flight (a ticket on the root's marks, which that resize moves as it returns, however it returns, so it is
    //    called then). A resize called from a callback the first resize's return runs (a waiter it calls) finds no
    //    resize in flight: its exit has ended by then;
    //  - Never: the product is Complete or Refused, the component is a texture, the size is zero, more
    //    than the budget can ever hold, or the device's final refusal.
    virtual Refusal resize(size_t component, uint64_t bytes, Lineage retryOf = {}) = 0;
};

// An encoder surface (NX5): memory an encoder also reads, with planes in the encoder's own format (NV12 as an R8 and an
// RG8 plane, or one linear buffer with a pitch). Who holds it when (C1 FD12's rule, kept):
//   Free (the session's pool, or our ring)
//   -> Bound (a recording has it as a slot and writes it; the frame that names it in its reservation holds it)
//   -> Finished(serial) (a segment with its HandOff pass is submitted: the graph's use of it is over)
//   -> ConsumerHeld, when the frame loop gives it (give()), allowed only after that serial Completed and its segment
//      was not rejected
//   -> Free, when the consumer says it has released its input (released()).
// A HandOff pass does not give a surface to the encoder: the frame loop does, at completion, once it has judged the
// frame. A Finished surface that was not given may be bound again by a later graph of the same frame, written first,
// or returned unused, either only after its serial has completed. The renderer writes a surface only while Bound. The
// ring bounds frames in flight: a frame that ends in a surface cannot be admitted without one.
enum class SurfaceState : uint8_t { Free, Held, Bound, Finished, ConsumerHeld };
struct PlaneDesc {
    SlotKind kind = SlotKind::Texture;
    uint64_t bytes = 0;  // a linear plane's size
    TextureDesc texture;
};
class Surface {
public:
    virtual ~Surface() = default;
    virtual SurfaceState state() const = 0;
    virtual size_t planes() const = 0;
    virtual const PlaneDesc& plane(size_t) const = 0;
    virtual Serial finishedBy() const = 0;  // Finished: the serial of the segment with its hand-off
    // Gives it to the consumer: refused (false) unless Finished, that serial Completed and its segment not rejected.
    virtual bool give() = 0;
    // The consumer released its input: ConsumerHeld -> Free.
    virtual bool released() = 0;
};

namespace detail {
// Internal (the trace device's and the testkit's surfaces, made by the core): a surface, or why it was refused.
struct SurfaceAnswer {
    std::shared_ptr<Surface> surface;  // null exactly when refused
    Refusal refused;                   // Wait or Never when null
    // Why, for people, on a refusal no budget or device made: a plane DeviceFacts::msaa does not state (msaaRefusal),
    // Never, which raises no error (nothing a submission did caused it). Empty otherwise.
    std::string what;
};
}  // namespace detail

// ---------------------------------------------------------------------------------------------------------------------
// Budget, admission and growth (B17)
// ---------------------------------------------------------------------------------------------------------------------
//
// Admission is a reservation, and it precedes the graph: Device::admit returns a Frame holding the memory the
// reservation names, or says "wait"; it never blocks. A reservation is sizes by kind and, for a frame that ends in an
// encoder's surface, the surface. It may cover a frame's later graphs, so that a frame holding carried memory does not
// wait behind frames that wait on it. An admitted frame's memory is allocated (and on Metal in a committed residency
// set) before admit returns, so that what can fail for memory fails there. A frame's memory returns to the frame pool
// when the frame is released and its last recording is done.
//
// Release (the frame pool, the staging pool and the reclaim step; tests/core_test.cpp FramePool.*, the battery's
// Budget.* and SteadyFrame.*). A frame holds its memory in chunks: one per kind its reservation names, and one per
// growth that needs a new arena, never more than its reservation. An admission's chunk is made at the part's size
// rounded up, to a power of two up to 1 MiB (from 256 bytes: small parts follow a frame's content, and few sizes serve
// them all) and above it to one of eight sizes per doubling (at most 12.5% over: frames whose estimates differ slightly
// take the same chunks), and the budget charges the chunk, so a frame's reserved() may exceed what it asked for
// (Device::frameCharge is the figure) and the frame may use the rest. A growth charges its own bytes, and the chunk a
// placement makes past the admission's keeps the size it asks up to 1 MiB, the eight sizes above where the reservation
// holds them. The pool keeps a finished frame's chunks for the next frame of the same kind and size, and never holds
// more than its root budget's limit, counting a chunk whether a frame holds it or it sits idle. A frame's textures stay
// placed between frames: a slot's image is kept where it sits in its chunk and bound again by a later slot of the same
// place and description, its contents dead at that first use (a clear, a discard or a write, NX4 rule 3). Staged copies
// take their memory from a staging pool at Device::stage and return it when the copy completes.
// A frame's whole charge returns to its budget at the frame's finish (released, and its last recording done), with no
// reclaim step; the pool's idle chunks are bounded against the root's limit and are not counted in Budget::used(), so
// used() before a frame and after its finish are equal.
//
// A steady frame frees nothing and creates nothing: no thread that records, commits, submits or delivers frees device
// memory or destroys a driver object, and a frame of a shape and sizes the device has served lately makes none (one
// that uploads makes again what more frames at once used longer ago than DeviceOptions::reclaimKeptMs). Nor does a
// thread that lets go of what it owns (a range, a texture, a product, a surface, a frame), whether a frame is in flight
// or not: everything let go goes to a retire list, and the letting-go thread pays for no driver call. The memory of a
// plain resident range, or a product's chunk with nothing left in it ("A product's memory", below), is the exception to
// the list, not to the rule, unless a wait on the device stands: then it is retired like the rest and its memory returns
// to the device. Otherwise it is kept for the next allocation of its size and kind (Device::allocate, Device::product,
// Product::resize; reused, never freed on the thread either), a range's for a range and a product's for a product, and
// counts among the kept ranges the reasons below reach; a device's refusal gives them all up at the next step (Room: a
// kept range is memory that can come back). Only the reclaim step frees, and what it frees depends on what it is. What is
// retired is asked of the backend at the reclaim
// thread's next step, with frames in flight or not (nothing reuses it, so waiting gains nothing). The backend frees it
// then unless a submission still uses it; then it answers with that submission's serial, the entry is asked again once
// that serial is delivered, and the backend may answer with a later serial still: a delivery makes an entry due to be
// asked, it does not promise the release.
// Idle memory (every pool's idle chunks, the idle staging and the kept ranges) is another matter: work that pauses
// and resumes finds it again, so a step frees it for these reasons only, whether the reclaim thread runs the step or
// an owner's Device::reclaim does:
//  - a need under its own root: the chunks a refused request's batch, or a lowered limit, sent to their free (Room),
//    exactly those. A wait that idle memory cannot serve (a budget's credit, another root's bound) frees none.
//  - the device: the next step after it refuses memory, and every step while a wait on the device stands, frees every
//    root's idle chunks, all the idle staging and all the kept ranges, with no floor, so nothing idle is left beside
//    such a wait after a step.
//  - time: nothing in flight (no frame, no submission) for DeviceOptions::reclaimIdleMs, never a count of submissions.
//    Each pool is trimmed to a floor of 16 MiB, its most recently used chunks staying, and the staging and kept ranges
//    together to another.
//  - the kept memory's own bound and age, with frames in flight or not. The kept ranges are held beside what the
//    budgets are charged, so a root's, each counted as it was last charged, never exceed what its limit leaves of it
//    ("A product's memory" says what a product's chunks may come to): a
//    charge, a credit or a lowered limit that puts them past it sends the longest kept to their free at once, on no
//    thread but the reclaim step's, and no request is refused or waits for it (the device holds more than the limit
//    until that step, by what was sent). Idle staging is no budget's: with what copies hold it stays within the most
//    they held at once lately, or within 16 MiB, so that a loop's uploads find theirs again however full the resident
//    budget is. And what was kept for DeviceOptions::reclaimKeptMs without being reused goes at the next step; an idle
//    device's time does not count, so a pause ages nothing. A root with no limit is bounded by the age alone.
//  - an owner done with it: what was let go with no frame in flight, on a thread that is not admitting, recording,
//    committing, submitting or delivering, is a loop's between two frames or an owner's last use, and a pause tells
//    which. It goes once nothing has been in flight for DeviceOptions::reclaimKeptMs, or as soon as the owner itself
//    calls Device::reclaim with nothing in flight, with no floor.
//  - the system short of memory, other programs' use included, where the backend hears it (Metal: the system's memory
//    pressure, read as the device opens and followed from then; Vulkan: a budget that leaves little room is the warning
//    level, Room, "The system's budget"); the more severe where both speak. At its warning level the time above is at
//    most DeviceOptions::reclaimWarnedIdleMs. At its critical level all idle memory is freed as for a device
//    refusal, by the first reclaim step after the level arrives (none, if the level has gone by then), and while it
//    lasts the time is at most 250 ms and no floor is kept.
// The driver takes one free or submit at a time, so the frees are made one by one, and a submit that is waiting or under
// way goes before the next: it waits behind one of them at most, unless more than a 64th of the device's memory is
// waiting to be freed. Then the frees wait for no submit, so that they keep up with a loop that makes as much as it lets
// go: nothing else bounds what waits for its free. What goes for its age alone also waits for a moment with no submit, a
// few times.
// Until one of them comes, a device keeps all of it, each pool within its root's limit. A device with no reclaim
// thread is trimmed for time only by a call its owner makes after the time has passed.
// A refusal frees nothing on the refused thread, but for the batch it schedules (Room): the reclaim step frees, each
// free counted, and the room it makes wakes the waiters. A device with no reclaim thread makes progress by
// Device::reclaim, which its owner calls when an admission says "wait" and none of its frames is in flight, and
// after its own drops while a room ticket is out: there nothing let go is freed until that call (or the device's
// close), so without it the device's memory only grows, and a waiter whose room is the memory of something dropped
// (a Device ticket's, on any root) is never served. A drop's credit calls the tickets of its own root as before;
// the memory's return, which is what a wait on the device needs, comes only with the free. With a reclaim thread a
// drop under such a wait is freed at once, with no idle wait.
// The queue's memory. Scratch whose contents live inside one submission need not be each frame's own: the queue runs one
// frame's work after another's, so they may use the same bytes in turn. Such slots are placed in a chunk the pool lends
// to the queue: one of bytes and one of textures under each root (or DeviceOptions::queueChunks of each, which the frames
// take in turn, each as this text says of the one), from its start in every recording, and there a graph's slots share as
// anywhere ("Slots that share memory", below).
//  - Which slots: frame-local, neither carried nor kept, Scratch bytes or a texture (never a Structure, whose driver
//    object stays with its place). A recording that has any there is submitted whole: every segment in one
//    Device::submit, one after another, or that submit is refused by name. A graph whose segments go apart says so
//    (PassGraph::pieces), and then only the slots that one segment uses are such.
//  - What orders it: a recording that uses the queue's memory begins the first segment that does (in pieces, every
//    segment that does) behind a full dependency on everything submitted before it, and there its textures' contents
//    are dead: each leaves UNDEFINED inside that dependency. So two recordings may share the bytes in whatever order they
//    were recorded, of one frame or of two.
//  - Who holds it: a frame that reserved a share (Reservation::queueScratch, queueTextures), from its admission to its
//    finish. A graph's slots of a kind go there when the share holds them all, else into the frame's own memory, where
//    they count as any slot does (Frame::shortfall). So a recording never waits for the queue's memory.
//  - How it is made: a share no larger than the chunk that stands joins it. A larger one takes a chunk of its own size
//    class, an idle one or a new one, in the commit of its own admission (Room, below), and that chunk stands from then
//    on. The one it replaces stays with the frames that hold it. One is made at a time: an admission that needs another
//    than the chunk that stands while one is made waits as at the pool's bound, and is called as that make ends.
//    A share joins a chunk that one of its asker's other frames for the same work holds (Reservation::beside) before
//    any of this, standing or not, if it is as large: the work is then charged for one, whatever other frames come and go.
//  - What it is charged: a share is charged its size class (Device::queueCharge, Frame::queued), beside what the frame
//    reserved. The frames that hold one chunk use the same bytes in turn, so together they charge a budget only the most
//    that one of them under it is charged: the root once, however many hold it, and nothing more for a frame that joins
//    others who asked for as much. What a frame's finish leaves uncharged is credited. So a frame that holds nothing of
//    its own holds memory all the same (Stalls, below), and its end can be what a refused request waits for.
//  - When it goes: with its last holder it is an idle chunk of the pool, and what frees one frees it. The next share takes
//    the same chunk again, unless it is more than twice what is asked, or leaves no room for the rest of its request.
//  - A share may join a larger chunk than it is charged for, which is then as a loan is: where its frame alone holds that
//    chunk, and a request of the frame's would fit the pool without what is beyond its charge, the answer is
//    OwnEvent(LoansEnd).
//  - A frame admitted without loans (Reservation::noLoan) is never answered so. It joins, or takes from the idle, a chunk of
//    its share's own size class alone. Where a larger one stands, its admission takes or makes one of that size class for
//    this frame: it stands for no other share, and neither waits for another's make nor keeps one waiting. It is charged
//    as any share is, and since only frames for the same work join it, that is in full. It is idle from the frame's finish on. Under a
//    lowered limit of the system's ("The system's budget") it counts as any chunk of the frame's: with the request that asks
//    for it, then among the memory in use, and as an asker's own where that names this frame (Reservation::beside).
// A product's memory. What outlives the recording that made it (Device::product) lies in chunks that its root holds, each of
// buffers or of textures, so that a product made or let go asks nothing of the driver's memory where there is a place for it.
//  - Side by side: a component of up to 8 MiB lies in a shared chunk of its kind, at the first place that holds it as the
//    backend places it, in the oldest chunk that has one, so that the younger ones empty. A shared chunk has 32 MiB, or
//    about a quarter of what the root's shared chunks of the kind have together where that is less, from 4 MiB on, and at least
//    four times what is asked. So a few small products hold little, and one that lives on keeps a chunk that was a small
//    part of what stood beside it.
//  - Alone: a larger one has a chunk of its own size class, eight a doubling, which stays when the product goes and takes the
//    next of the class. A texture's keeps its image as well: the next one of the same description asks nothing of the driver, and
//    for another the image is made there. A structure is alone at any size, since driver objects stay with its place (Rays),
//    and under poison every component is.
//  - Apart, in memory of its own as the driver makes it: a texture that the driver requires or prefers there, one larger than
//    DeviceLimits::textureBorder, and every component without poolProducts or under DeviceOptions::guard, there at its exact
//    size.
//  - What a share costs: a buffer's is a range of the chunk's one buffer, which was made, mapped and given its address with
//    the chunk, so nothing (Product::location says where it begins). A texture's is its image and that image's views.
//  - When a place is free again: a buffer's as the product's last holder lets it go, the recordings that bound it among
//    them, since by then no work names it. A texture's once no submission not yet delivered prepares its image at its head,
//    whosever recordings that one carries: whoever looks for a place asks the backend that, and else the reclaim step that
//    destroys the image finds it. Where the place comes later than the product's credit it is a credit of its root's too
//    (Room), so that one refused in between is called.
//  - A chunk with nothing in it is kept memory (Release, above) of its kind and size: the next product that wants such a
//    chunk takes it, and it goes for kept memory's reasons. One that holds a product stays, whatever the reason.
//  - Who is charged what. A product is charged its bytes, aligned, along its budget's chain, and that is credited as its last
//    holder lets it go. No refusal and no wait is for more than those bytes against the limits: a chunk or a rounding is
//    no owner's, and a wait that only a gap's end answered would be one that nothing need end. What the root's products
//    *hold* is counted at the root alone: every chunk whole, with its gaps, its places not free yet and its class's rounding;
//    textures at the driver's size, which may be a seventh more than their bytes; and what is kept. For the derived root that
//    may come to the limit and a quarter, for another to the limit and an eighth: *its hold*, beside which stands what is on
//    its way to its free. Ranges kept on the same root count against it too.
//  - What keeps it there. What is kept goes first, the longest kept before the rest, whatever puts the root past it. While
//    the system is short of memory (its warning level, Release above) what is kept goes from the limit on, with nothing more,
//    on a Mac before a new scene's frames ask for what it had; at its critical level all of it goes. A
//    shared chunk is made only where it fits there whole, else the component is alone, and where its class doesn't fit
//    either, alone at its own size. Chunks thinned out by what was let go can still stand where new products of other
//    sizes don't fit; then the root holds more than that, and Budget::used() of the root says how much more, beside what
//    is charged (less what is charged past the limit itself, whose end brings both down). So an owner that makes room by used() lets go of as much more, and one that can let go of nothing is
//    served all the same, by its bytes: beyond that stands the device's own refusal.
//  - A refusal by the device: a call refused a larger chunk asks for the component's own size before it counts as
//    refused, and until something was freed no shared chunk as large is asked for; then it waits as any creation does (Room), and at the next step every kept chunk goes to its free. A place that
//    comes free in a chunk is no memory of the device's: the credit that goes with it calls its root's tickets, and
//    nothing calls another's. A call that came to nothing gives back the places it took; one that an image of its was in is
//    speculative memory till the image is gone, as what such a call made is, and calls nobody as a credit does.
//  - Ahead (Device::makeAhead): an owner that knows what it will ask for next, as after an edit, whose next one makes
//    the same sizes again, has the chunks made in its pause that such products would find missing. They are kept memory,
//    charged to nobody, and of all that is kept they go first. None is made that would send anything to its free, nor
//    while the device refuses memory, a wait on it stands, or the system is short (its warning level: on a Mac the memory
//    pressure that every program there adds to). It waits for nothing, and a make the device refuses is nobody's refusal.
//  - A lowered limit sends kept chunks to their free until the hold is kept; a device's refusal, a wait on the device,
//    and a system at its critical level or with its budget passed, all of them.
// Room. One rule decides a frame pool's room, for a whole request (an admission's parts, with the chunk it makes of the
// queue's memory, if it makes one; or a placement's one chunk), under the device's lock. With `held` the pool's physical bytes (every chunk lent to a frame, idle, taken by a call,
// reserved for a make, or on its way to its free), `retiring` those whose free has started and L its root's limit: each
// part takes an exact idle chunk of its shape when there is one (one its same request last held, whose kept images are
// that request's, if one of the 64 most recently used of the shape is; else the most recently used of the shape), else
// fresh memory, else (Reservation::noLoan clear: for an admission, its own; for a placement's chunk, its frame's
// admission's) the smallest larger idle chunk of its kind, lent. Commit when some combination fits: it makes nothing
// new (fresh == 0: exact matches and loans only, which a pool over a lowered limit still serves) or held + fresh <= L
// (the fewest loans first). Else Batch when retiring idle chunks it keeps none of could make one fit (its bytes neither
// idle nor kept, plus its fresh bytes, within L) and the frees already started do not: it sends exactly the shortfall
// to their free, the least recently used first but none that the others cover it without, and returns holding nothing. Else
// Wait.
// A commit is atomic: under the hold that decided it, the call takes its exact chunks and loans, counts all its fresh
// bytes in `held` (one reservation, for one call), charges its budget chain and holds its surfaces; only the makes
// are left, outside the lock, no room returned between them. Only the device refusing a make, or a limit lowered
// below the pool before a make begins, undoes it: what it took goes back idle, what it made goes to its free once
// (speculative: made and never published, its release returns nothing to a device wait), its charge and surfaces go
// back, and the change is marked for others. Undone by a lowered limit, an admission answers against the new limit:
// never when its request (its bytes as asked) no longer fits, else a ticket on its root's marks from before the cut,
// which is called at once. A placement's undo always answers that ticket: its request is its frame's room as its make
// found it, which may have come back since, so its retry decides against the new limit. Nothing is protected, assigned
// or earmarked, and no waiter holds or frees anything. Chunks go to their free for four reasons only: a batch's
// shortfall; a lowered limit's excess (Budget::setLimit); the device's refusals (pressure on every pool, spent by the
// next step, which frees every pool's idle chunks and the idle staging and kept ranges), or the system's budget passed
// (below); and the trim past the floor once the device has been idle for its time.
// The system's budget, where the driver tells one (VK_EXT_memory_budget: what the process may hold now of the heap the
// GPU's own memory comes from): it is read as the device opens and by each reclaim step, never between steps. It is met
// in four ways:
//  - A share of it: where no owner set the frame budget's limit, new frames are held to the fraction of the reading that
//    the limit is of the device's memory (a half), so that on a device others fill, frames leave the rest of what is
//    there to the other budgets. It follows each reading, down and up, and the limit holds again once the reading is
//    close to the heap's size. The other budgets have no such bound: the device's refusal is theirs.
//  - Little left: the budget is less than DeviceOptions::lowHeadroomBytes above what the process holds. That is the
//    system's warning level (Release), so an idle device's memory goes after the shorter time and a running loop's
//    stays. The reclaim thread takes a step to read it when that shorter time has passed with idle memory a trim would
//    take, and again each time it passes until the idle time itself; a device at work takes none for it.
//  - Passed: the process holds more than the budget (below).
//  - Others hold a part (the budget is more than a sixteenth under the heap's size): the device's refusal is a wait, also
//    where this process holds nothing that could come back, since they may give theirs back. Nothing tells of it but the next
//    reading, so a caller that must end sets itself a time (Outstanding::systemOthers).
// A driver whose budget is what is free and what the process holds together (NVIDIA's on Linux, read on 615.71) never
// tells a process that it is over it: there the last way never acts. It is for a driver that asks for memory back, or
// keeps a part of the heap out of its budget.
// Passed, a step frees everything idle of that heap, and from then new frames are held to what is left of it beside the
// other frames', until the frame budget's limit fits again.
// The bound, a share's or what is left (Budget::bound), counts that heap's memory alone, on a discrete GPU neither
// staging nor readback memory. While it is lowered the device's reclaim thread reads the budget once a second; on a device
// without one, each Device::reclaim its owner calls does. The bound is an
// estimate's, so it refuses nothing for good: a frame larger than it, alone or with those its asker holds for the same
// work (Reservation::beside), waits until no other frame has memory of that heap, and an admitted frame's growth goes by the limit. The budget's rise is a marked change (below).
// Refusals (the fourth form; Refusal, RoomTicket). Every refusing entry answers with a Refusal, returned with the
// refusal: None, Wait with a ticket, OwnEvent naming the caller's own event, or Never. An attempt meets its obstacles
// in its entry's order and the first one met names its ticket, which is called by that obstacle's events alone:
//  - its root's room (Bound: the frame pool's bound; Budget: its chain's credit; Surface: a busy surface; Growth: a
//    waiting growth on its chain): on a marked change under its root since the refusal (a credit; a reservation
//    released without a commit; a chunk lent, taken or being made going idle or back; device memory released and
//    acknowledged, a refused call's own included; the limit changed; the system's budget read higher, while new frames
//    are held to it; a surface freed; a growth that stops waiting), or
//    a lowered limit that makes its request impossible (its retry then answers never). What takes room is not marked
//    (a commit, a placement's reservation, a growth granted, a free started): it returns none.
//  - the device (Device: the device refused a make after the call's reservation): on a non-speculative return (memory
//    that was published, released and acknowledged), a credit under its root (since the call's commit), a lowered limit
//    that makes it impossible (never one whose call made no chunk: it adds no charge), nothing left on the device that
//    can come back (nothing held, idle, being made or on its way to its free), or once, for a call that reserved while
//    the device was not under pressure, when the device's recovery completes (below). Never on the release of memory a
//    refused or undone call made and never published (speculative): two calls that a device giving nothing more refuses
//    end in never (each on the retry that presents its lineage, the gate form below) rather than calling each other. A
//    refusal for the device's own memory that its call made no chunk for (a pass's memory, a placed texture) that
//    observed the device while a make was in flight or speculative bytes were outstanding is woken by the recovery that
//    refusal opens, which completes once no make is in flight and no speculative free is pending. A pass refused after
//    its open observed the device at its recording's commit, so any of these since that commit calls it as it
//    registers: a non-speculative return, a credit under its root, a completed recovery, or a free settled, speculative
//    or not. A pass's refusal for the device's own memory at its open (no chunk made for it) is called at registration
//    when the device completed a recovery since its recording's commit, even if a new maker has since put the device
//    under pressure again: that recovery is an event it did not see.
//  - the gate (Gate: the device is under pressure and the gate is not available): when it is, on a non-speculative
//    return, or a lowered limit that makes the request impossible.
//  - its frame (Frame: the frame's own reservation cannot hold a placement; a grow answers it): when the frame's room
//    changes (a grow granted or refused, a usable block returned to it, the last hold on a held chunk dropped) or the
//    frame is released; never on the recording's own unwind of what it placed before it was refused. A placement's
//    extra credit for a new chunk is a Budget (or Growth) refusal on its root's marks, not a Frame one.
// Device pressure. The device refusing a call that reserved under no pressure puts the device under pressure: from
// then a fresh-making call (one that makes device memory: an admission's or a placement's new chunk, a creation, a
// resize) reserves only when the gate is available (no other such call making and no speculative free pending), takes
// the gate as it reserves and gives it up as it returns, however it returns; otherwise it waits on the gate. The device
// leaves pressure on a non-speculative return, a credit under any root (owed to a gated call's return while one holds
// the gate), or a gated call publishing with no call waiting on the gate. Calls that reserved before the pressure
// finish; once none is making and no speculative free is pending, each of them the device refused is called once (the
// recovery). Uncontended makes stay concurrent: the gate costs parallelism under pressure only.
// The gate form. A retry revalidates and runs its ungated parts first (bindings, first fit, reuse, a frame-local
// return, an exact idle match). Under pressure a request makes a fresh gated entry only as its lineage's first, or once
// a mark the gate's decision reads has moved since the gated entry of its lineage the device last refused: a
// non-speculative return (E2, the device's) or a credit under its root (E3, anywhere on the chain it is charged along).
// Those two are the marks a Device ticket samples, and the gate's decision is a function of them alone: memory that
// came back is either a non-speculative return or a credit, a speculative one returns nothing a refused call could not
// have had, and gate availability and a frame-local wake give no device memory. Otherwise the request makes no entry
// and gets the standing refusal: OwnEvent(AHolderEnds) while its scope is stalled with it counted (placements); Never
// when nothing but what it holds for itself can come back (every pending free, speculative or not, counted as able to;
// a placement's own frame, its chunks and a loan it still holds, counted out); else Wait on a fresh Device ticket. A
// frame that still holds a loan never gets Never: where the answer would be Never, an unblocked loan is given back and
// the request decided again (a Wait: the loan's chunk, idle on the device, can come back), and a blocked one answers
// OwnEvent(LoansEnd); Never is judged only over a redo without loans.
// Never has this one judgement: no refusal answers Never itself, the device's included (it waits, or answers
// AHolderEnds); Never may come on a retry, and only to a retry carrying its lineage. A caller that always
// arrives fresh (presents no lineage) gets Wait by its own acts; a Wait is not a promise of room. A retry carrying its
// lineage gets the same answers whether it registered its ticket or not (a retry before its ticket is called, while a
// release it needs is pending, answers Wait, not Never).
// The lineage. A gated entry is its lineage's only once the device has refused it. A frame keeps its own in the layer:
// its waiting record, keyed by the request (operation, stream key and exact bytes or the placements' descriptors, the
// fresh part's kind and size); a different request is an arrival, and a call whose makes the device served (published,
// or made for a retry that left them unclaimed) ends the record as it leaves, so the frame's next request is one too.
// An admission or a creation has no object until it succeeds, so its caller carries it: a device refusal after a gated
// entry hands back a Lineage (Refusal::lineage), and the retry presents it (Reservation::retryOf;
// `retryOf` of Device::allocate, allocateTexture, stage, product and Product::resize). A refusal before the call
// attempts anything (held back at the gate, a room wait) hands back the lineage it presented; an attempt a lowered
// limit undid hands back none, so its retry is an arrival. One whose device, root or shape does not match the call, or
// none, is an arrival; the layer keeps no record of either, so independent equal requests stay independent.
// Memory the device gets back from outside the layer (another process's, the driver's own) is none of these: such a
// wait retries on them or at its owner's pace, never on that lift alone (a signal for it is L2's follow-up). This
// owner-paced external recovery is kept as it was: a retry held back at the gate is answered by its last entry's
// marks, so a lift alone neither lets it enter nor calls its ticket.
// Stalls (form S). A frame waits from a refusal of one of its own requests (Wait, or OwnEvent(AHolderEnds)), before
// its ticket is registered too, until the first of: its ticket resolves because room came back for it, its next call
// into the layer, its end. Neither a stall's call nor the AHolderEnds answer ends it; a retry ends it and the refusal
// it returns starts it again in the same locked step. A scope is stalled when at least two frames hold memory there,
// every frame holding memory there waits, they are linked through the obstacles that refuse them (two frames each
// waiting where only it holds are no stall), and nothing else there can give room: no maker in flight, no pending
// free, no idle memory the pool or the pressure step would use, no readback hold. An obstacle is the device, a budget
// node whose limit refuses the request (each node has its own), or a root's pool at its bound; its scope is what is
// charged through it. A waiting frame's obstacles are the ones its request meets now, as the layer knows them: the
// device refuses it while its refusal's ticket is unwoken, or while the device's refusal of its fresh chunk at a gated
// entry stands (nothing the gate reads has moved since); a refusal owed its cohort's recovery wake is no device
// obstacle until that wake has come, and the recovery's own pass judges what remains. A frame stays in a stall while
// one of its obstacles is closed with a partner holding there. After any pass of the layer's decision (the end of
// every hold that changed what a waiter could wait on), a stalled scope is reported:
//  - where every waiting frame waits to grow, the youngest registered growth is refused (Frame::grow's done(false),
//    "end this frame"); otherwise each waiting placement's ticket is called once and its next call answers
//    OwnEvent(AHolderEnds), its growths staying registered.
// The events that can form a stall no refusal's own answer reports, so that a pass must:
//  - a maker's exit;
//  - a holder's drop (a frame's end, a readback hold's drop);
//  - a growth's registration (a grow that registers behind an older growth, or a deficit's grow that no longer fits,
//    forms it at its registration);
//  - a pending free's completion: a speculative one is no E2 and wakes no device waiter, so where it was the last
//    thing keeping a scope open (a readback hold dropped, or a frame holding only credit ended, while it was pending)
//    its completion closes the scope; the reclaim step's second hold is that pass;
//  - a limit cut, for a growth registered by a direct grow (no refusal before it, so no ticket the cut wakes): a cut
//    that refuses such growths under a node only they hold closes a circle at the cut, and the cut's pass judges it.
// The events that cannot (each stall they could form is reported by a refusal's own answer or a later pass):
//  - a ticket's registration: waiting starts at the refusal;
//  - a limit cut for every other waiter: it moves the room of every frame under the cut budget that a ticket names or
//    whose call's retry has decided an answer its exit will give, which a placement's ticket samples (a placed
//    texture's included), so the cut calls it and its retry's own answer judges; a pass's refusal at its open carries
//    no frame generation (fix 5), so the cut alone does not satisfy its wake (a stall the cut closes can still report
//    to it), and it is answered at its own retry;
//  - a limit raise: a credit under its root, which only removes obstacles.
// The caller's contract for AHolderEnds is the action's (Refusal::Action::AHolderEnds), and it rests on fairness: a
// frame or a readback hold that holds memory and is not waiting is eventually ended or dropped by its holder without
// needing a waiting frame to progress.
// Progress: with finitely many arrivals, retries made when called, makes that complete and reclaim steps that run
// (fair reclaim: an owner without a reclaim thread calls Device::reclaim), a retry that neither commits nor meets an
// external change (an arrival, a frame's release, a non-speculative return, a limit or credit change) either
// schedules a batch, which strictly consumes idle chunks and leaves the request's bytes that are not idle as they
// were, or waits with nothing scheduled, which spends only its call; and under pressure each contender makes at most
// one attempt, alone under the gate, between two such changes. What can still block a request is a closed list: its
// chain's credit, physical bytes that are not idle (lent, taken, reserved), a busy surface, a waiting growth that
// comes first, the gate, the device's refusal. Among admissions and placements first retry wins: the pool keeps no
// order among their waiters, and who may overtake whom, and starvation under endless arrivals, are the caller's policy
// to gate. Growths keep an order (below): the oldest first, none overtaking an older one on a chain they share.
// This is what bounds depth in flight on a slow GPU: a frame that does not fit waits.
//
// Inside a frame, a recording's slots take the frame's memory or its share of the queue's (a transient texture counts
// nothing on apple_tile). When the recording is done its kept slots stay with the frame, and the rest return to it.
// Slots that share memory. A slot needs its memory from its first pass to its last, so slots of one graph that are over
// before others begin have the same bytes in turn, whatever their sizes, formats and uses:
//  - Which: frame-local, neither kept nor carried, Scratch bytes or a texture; never a Structure. Byte slots share with
//    byte slots and textures with textures, those in the queue's memory apart from those in the frame's own. Each such
//    group is one block, whose size and the slots' places in it follow from the graph alone (src/lives.h): so what
//    Device::need reserves, Frame::shortfall counts and record places is one figure.
//  - When one is over: passes between which the graph has no barrier may run side by side, so a slot takes over only what
//    was last used before a barrier that comes before its own first use. Sharing then adds few barriers.
//  - No texture among them lies across the device's border (DeviceLimits::textureBorder), and what that leaves free counts.
//  - What orders it: the first use of a slot waits for every use of each slot that had some of its bytes, in earlier lists
//    and segments too, and a texture leaves UNDEFINED there. Its later uses wait for them as well.
//  - What it holds as it begins is undefined, as any slot's is (rule 3). DeviceOptions::fillLives shows a kernel that
//    counts on more, or that reaches a slot from a pass that does not declare it. Nothing else of a slot changes: it has its
//    own index, place and textures, and a bump pool's header is told from every other by its slot.
//  - DeviceOptions::shareMemory turns it off. Under poison and guard every slot has bytes of its own.
//    Recording::sharedSlots counts those that share.
// A graph that needs more than the frame holds, where its slots place, is a growth (Frame::grow(graph)).
//
// Growths cannot wait on each other for ever. A growth larger than its budget could ever hold fails by name at once. A
// growth that waits is served before any new admission, placement credit or readback's rest on a chain it shares
// (Growth), the oldest frame's first: a younger growth that would fit registers and waits behind an older one on a
// chain they share. A request held behind growths is stuck while any growth it waits behind is, directly or through
// older ones: their refusing nodes are its stall obstacles beside its own (one rule, needplan::behindGrowths, which
// the layer and its model both run). When every frame that
// holds memory in a stalled scope waits to grow (Stalls, above), none can release, so the youngest registered growth is
// refused: done(false) here means "end this frame", the caller's obligation (end it or otherwise release it; a caller
// that calls again instead waits on its deficit and meets the rule again), unlike a refusal for size (a lowered limit,
// whose retry is answered Never). The rule repeats until one frame can proceed.
//
// What Metal cannot promise: commit:count: returns nothing, and a refusal for memory arrives in the commit's feedback
// (MTL4CommandQueueErrorOutOfMemory, MTL4CommandQueue.h), so "no admitted frame fails at submission" is held by the
// budget's margin and shown by test at the default budget (M3). A submission the device still refuses for memory is
// Failed, counted, and never taken for completed.

// The frame pool's kinds of memory, in Reservation's order (Reclaimed::frameBytes is indexed by them).
enum class FrameKind : uint8_t { Scratch, Stream, Readback, Textures };
constexpr size_t kFrameKinds = 4;

class Frame;

struct Reservation {
    uint64_t scratch = 0, stream = 0, readback = 0, textures = 0;
    std::vector<std::shared_ptr<Surface>> surfaces;  // the surfaces the frame ends in
    // An admission that takes an exact idle chunk or fresh memory for each part, never a larger idle chunk lent (its
    // batch's shortfall keeps the same rule: Release, "Room"). For a replay after an unwind a sibling's refusal caused:
    // a unit replayed first that borrowed the chunk its sibling's room needs would borrow it again. The pool keeps no
    // state for it; the frame does. The rule holds for the frame's whole life: a chunk a later placement needs
    // (record, Frame::stream) is exact or fresh too, so the frame never holds a chunk larger than its charge for it.
    // It therefore never meets Refusal::Action::LoansEnd, and Recording::holdReadback is never refused for a chunk's
    // uncharged rest (ReadsInHook). The cost: where a larger idle chunk would have been lent at the pool's bound, the
    // placement's decision is the batch that retires idle chunks (the reclaim step frees them, with no holder to wait
    // for) and a fresh make, or a wait on frees already started. With a limit lowered below the pool, where a loan
    // would have made nothing new, it waits as any request with no chunk to borrow does, until the pool is back
    // within its limit.
    bool noLoan = false;
    // A retry of a refused admission presents its refusal's lineage (Admission::refused.lineage()); empty: an arrival.
    Lineage retryOf = {};
    // The frame's share of the queue's memory ("The queue's memory", above): what one graph of it places there, by kind.
    // Beside the parts above, never among them, nor in total().
    uint64_t queueScratch = 0, queueTextures = 0;
    // The frames that its asker holds for the same work: a picture made of several. Where the system leaves new frames less than
    // the limit, one that is larger waits until no other frame has memory (Room, "The system's budget"), and these are no
    // others: they come back only once this one is admitted. Nor is a chunk of the queue's memory that one of them holds,
    // whoever else holds it; and a share joins such a chunk first. Read during the call alone; empty: every frame is another's.
    std::vector<std::shared_ptr<Frame>> beside = {};
    uint64_t total() const { return scratch + stream + readback + textures; }
    // Room for one more graph of the frame, whose need is `n`: the parts add up, and a share is the largest graph's, for
    // every graph begins at its start.
    void also(const Reservation& n) {
        scratch += n.scratch, stream += n.stream, readback += n.readback, textures += n.textures;
        queueScratch = queueScratch > n.queueScratch ? queueScratch : n.queueScratch;
        queueTextures = queueTextures > n.queueTextures ? queueTextures : n.queueTextures;
    }
};

// A frame's share of one chunk of the queue's memory: which chunk (0: none), what the share is charged, the chunk's own
// size, and whether the chunk stands now, for other frames' shares to join. The number is the chunk's for as long as it is
// allocated, and no other's on the device.
struct QueueShare {
    uint64_t chunk = 0, bytes = 0, size = 0;
    bool stands = false;
};

enum class Grow : uint8_t { Granted, Waiting, Refused };

// The key of a growth for the frame as a whole (Frame::grow), naming no slot or stream region: its refusal refuses no
// stream slot. Not 0, which is a slot's default key. Reserved: a graph with a frame-local slot of this key is refused
// by record, by name.
constexpr uint32_t kWholeFrame = ~uint32_t(0);

class Frame {
public:
    virtual ~Frame() = default;
    virtual uint64_t reserved() const = 0;
    virtual uint64_t used() const = 0;
    // The bytes of the chunks lent to the frame now, against reserved(): more where the pool lent a larger idle chunk
    // at its bound than the frame's charge for it (Release, above); 0 once the frame has finished. This is the figure
    // the frame loop needs for what a job holds of the pool: the chunks themselves, where reserved() is what its budget
    // charged.
    virtual uint64_t held() const = 0;
    // Its share of the queue's memory (Budget, "The queue's memory"), beside reserved(): the bytes', then the textures'. Of
    // the frames whose share is of one chunk, a budget is charged the most of their bytes, once. So what a set of frames
    // holds of a budget is the sum of their reserved(), and for each chunk the largest share among them. Empty with no
    // share, and once the frame has finished.
    virtual std::array<QueueShare, 2> queued() const = 0;
    // The CPU pointer of the frame's stream region under `key`, of at least `bytes`, before or after a graph names it.
    // A Stream slot binds to the region of its key in every graph of the frame, with no kept and no carried, and a
    // recording that names it holds it until its last submitted segment completes. A region no recording holds may move
    // when it grows; one a recording holds stays where it is for that recording, and a larger request gives a new
    // region. The caller writes it only while no submitted segment that reads it is unfinished: the layer makes no call
    // wait, and what such a segment then reads is undefined. Refused (empty bytes): Wait, its ticket the obstacle met
    // (Frame when the frame's reservation cannot hold it: grow first; Budget or Growth for a new chunk's extra credit;
    // Bound, Gate or Device for its memory), or Never (the frame released, or memory the device can never give).
    struct StreamAnswer {
        std::span<std::byte> bytes;  // empty exactly when refused
        Refusal refused;
    };
    virtual StreamAnswer stream(uint32_t key, uint64_t bytes) = 0;
    // Asks for `bytes` more of the frame's reservation, for the slot or stream region under `key` (CPU-built stream
    // data that outgrew its estimate, a pool regrown after an overflow). Granted at once, Waiting, or Refused at once
    // (larger than the budget could ever hold). A Waiting growth's `done(granted, why)` is called once, outside every
    // lock of the layer's, by the thread whose call served or refused it (the holder runs what its hold decided): the
    // completion thread when completed work ends another frame and frees its room; a thread that releases another
    // frame with nothing in flight, and so grants it (or refuses it, as below); or the grower's own thread,
    // synchronously, before grow() returns Waiting, when the wait would close a circle of frames waiting on each other
    // and the youngest's growth is refused. So `done` may run before grow() returns, on any of those threads. A refusal
    // leaves the frame with what it had, and makes every live recording of the frame whose Stream slot of `key` is not
    // yet bound Refused at once (none for kWholeFrame). `done` may be null.
    virtual Grow grow(uint32_t key, uint64_t bytes, std::function<void(bool granted, const std::string& why)> done) = 0;
    // What the stream regions of `graph` and recording it on the frame now would add beyond its slack (reserved() less
    // the bytes of the chunks it holds): a dry run, changing nothing, of what is placed in new memory for the graph's
    // frame-local slots. First the regions of its Stream slots, in the graph's order, as Frame::stream(key, the slot's
    // bytes) places each: none for a slot whose key has a region of at least its bytes on the frame. A region that is
    // outgrown gives its range back once the new one is placed, unless a recording holds it: then it stays. Then the
    // other slots, one written as it is recorded (SlotDecl::recorded) among them, as record places them; a carried slot
    // takes none. Each is placed in its kind's usable chunks, first fit,
    // at its placement alignment, among the free ranges the frame's placements leave, else in a new chunk, at the
    // reservation the figure itself would give the frame (a new chunk takes its size class where the reservation holds
    // it, else its block's size: the figure is one at which that placement needs no more). 0 when the graph and its
    // regions place as the frame is. Its cost is a walk of those slots over the frame's free ranges: meant for the path
    // a refusal or a growth takes, not for every record.
    virtual uint64_t shortfall(const PassGraph& graph) const = 0;
    // A growth for the frame as a whole (kWholeFrame) of shortfall(graph), computed under the same hold: Granted at
    // once with nothing charged when that is 0, a growth of the frame's own that waits left as it is; else Granted,
    // Waiting or Refused, the circle rule included, exactly as grow(kWholeFrame, bytes). A wait is served at the figure
    // its dry run gives under the serving hold, which may differ from the one it began with (the frame's own placements
    // may have moved: a recording done returns its slots to the frame), and Granted with nothing charged if that is 0.
    // Releasing the frame refuses it at once, while its recordings are still live too. A graph with a frame-local
    // texture the device's facts deny (msaaRefusal) is Refused at once like any other, whatever its shortfall, nothing
    // charged and `done` not called; record, which refuses the same graph, names the slot and the fact. What a grant
    // guarantees is under Device::frameCharge.
    virtual Grow grow(const PassGraph& graph, std::function<void(bool granted, const std::string& why)> done) = 0;
    // The frame's owner is done with it: its memory returns when its last recording is done.
    virtual void release() = 0;
};

struct Admission {
    std::shared_ptr<Frame> frame;  // null exactly when refused
    Refusal refused;               // Wait or Never when frame is null (Release, "Room")
    std::string what;              // why, for people (a Never's says why it is final)
};

// The reservation one graph needs where it is the whole frame and no slot shares: each as a frame places it, rounded up to 256 bytes
// (transient textures count nothing on apple_tile; carried slots are memory the frame holds already).
Reservation needOf(const PassGraph&, DeviceClass);
// The same with the slots that may share memory ("Slots that share memory") counted at the most of them that lives at once,
// pass by pass: no device's need is less, its share of the queue's memory counted with the rest.
Reservation leastOf(const PassGraph&, DeviceClass);
uint64_t textureBytes(const TextureDesc&);

// Whether a device with these facts makes a texture of `d`: empty when it has one sample (or none given), or when its
// format and use are one DeviceFacts::msaa states and that fact has its count; else the refusal by name, with the count
// asked, the format, the use and the fact that denied it. The admitted uses, exactly (no subset of one, no other bit):
//  - Depth32Float, kTexDepthTarget, with or without kTexTransient: msaa.targetDepth32Float;
//  - RGBA16Float or R32Uint, kTexColorTarget | kTexSampled: msaa.sampledTargetRGBA16Float, msaa.sampledTargetR32Uint;
//  - Depth32Float, kTexDepthTarget | kTexSampled: msaa.sampledTargetDepth32Float;
//  - RGBA32Uint, kTexColorTarget | kTexTransient: msaa.transientTargetRGBA32Uint.
// Any other multisampled texture reads "no fact states it", and one of a stated use with more than one level or layer
// names the fact, which states one of each. Standard sample locations are no part of it (MsaaFacts).
// The device refuses with it wherever a texture is made: a recording's frame-local texture slots (and a growth for its
// graph, Frame::grow), a resident texture, a product's component, a surface's plane (a slot bound to a component or plane is not checked again: a slot may bind a
// plane for part of its usage). A pass states its need with it, or with the masks, when its preset is resolved.
std::string msaaRefusal(const DeviceFacts&, const TextureDesc&);

// Why a device with these facts does not run pass `pass` of `g`, a Render pass with a tile stage: it has no tile kernels,
// or the pass's colour attachments hold more of a pixel than was measured to work at the pass's tile size
// (DeviceFacts::tile), or have another count of samples than 4. Empty for any other pass, and where it runs. Record
// refuses a graph with it. A preset picks an implementation from the facts, and never by this refusal.
std::string tileRefusal(const DeviceFacts&, const PassGraph& g, uint32_t pass);

// ---------------------------------------------------------------------------------------------------------------------
// Pipelines
// ---------------------------------------------------------------------------------------------------------------------

// A draw or dispatch takes one pushed block of at most kPushBytes on every class (Vulkan's guaranteed
// maxPushConstantsSize), whose first field is by convention the pass's root pointer. A kPassNoAddress pass has all 128
// bytes for its parameter values and its textures' handles; the layer reserves none. Draws pull vertices through
// pointers: there are no vertex buffers, bind groups or layouts. At record time the layer checks that a block is at
// most kPushBytes and, where the module records it (ShaderEntry::pushBytes), exactly the size of the block the
// pipeline's entry reads: its padded size, a multiple of its alignment, DescriptorHandle fields included, the same
// number on both targets. A caller pushes the padded block, the trailing padding included. The shader tool emits each
// block's size, alignment and top-level field offsets (palladion/shaders/<library>.h, push::<module>::<block>), and
// refuses a module whose two targets lay a block out differently, so one C++ struct mirrors it on both backends.
constexpr uint32_t kPushBytes = 128;
// A ShaderEntry's pushBytes when the module does not record it (built by a shader tool older than the record, or made
// by hand, such as trace::module): the push is then NOT checked against the shader's block. It does not mean "none":
// an entry that reads no block records 0, and only a 0-byte push passes it.
constexpr uint32_t kPushBytesUnknown = ~0u;

// A typed pointer in a pushed block: the byte its 8 bytes begin at, and its name from the block on ("kinds",
// "steps[2].overlay").
struct PushPointer {
    uint32_t offset = 0;
    std::string name;
    bool operator==(const PushPointer&) const = default;
};
using PushPointers = std::vector<PushPointer>;

// A shader module as its builder made it: code for both targets, its entry points' declared interfaces, and two marks
// the builder set. A pipeline is made from a module and one of its entry points (the design's 4.11: one source type,
// whatever its origin). A module from any builder other than the layer's shader tool has neither mark.
enum class EntryStage : uint8_t { Compute, Vertex, Fragment, Tile };  // Tile: Metal's tile kernel (TilePipelineDesc)
struct ShaderEntry {
    std::string name;
    EntryStage stage = EntryStage::Compute;
    uint32_t threads[3] = {1, 1, 1};  // compute: its threads per group
    uint32_t pushIndex = 0;           // Metal: the buffer index of the pushed block it reads
    // Metal: bit i set when its function takes buffer i, each a pushed block of the module (Slang's Metal text gives an
    // entry function every pushed block of its module, at the block's place in declaration order). The backend binds
    // the pushed block's bytes at each, so the block the entry reads is bound whichever it is. Zero: pushIndex alone.
    uint32_t pushMask = 0;
    // The bytes a caller pushes to it: the padded size of the one block its code reads (the tool reads which from the
    // entry's SPIR-V interface, which lists every global the entry uses, and refuses an entry that reads two; Metal's
    // function takes every block of the module, pushMask, and the backend binds the same bytes at each, so the block
    // read is the same one); 0 when it reads none; kPushBytesUnknown when the module does not record it.
    uint32_t pushBytes = kPushBytesUnknown;
    // The pointers of that block that must not be null: each typed pointer field, nested ones and each element of an array
    // too, that the entry's code reads (the tool follows its SPIR-V, or an entry in Metal's language by the fields its text
    // names, and where it cannot tell, a field counts as read),
    // but one its author marked `[MayBeNull]` (palladion/gpu/push.slang), which the kernel tests or reads under a flag
    // alone. A dispatch or draw that pushes one of them as zero refuses the recording, by the pass and the field: a kernel
    // that reads through it reaches memory at zero, which hangs a GPU, and no validation layer tells of it. A push that
    // ends before one of them is refused the same way (it can be, where pushBytes is not recorded). A draw's are its two
    // entries' together.
    // Not among them, so not checked: a DescriptorHandle, an address pushed as a uint64_t, a pointer in memory that the
    // push points to. Nor does the layer check a dispatch of zero groups or a draw of zero vertices, indices or instances,
    // which record nothing, a pass of PassKind::Native, whose work it does not see, or an entry with no record (nullopt):
    // one made by hand, as a package's kernels and exprnodes' are.
    std::optional<PushPointers> pointers;
    // Written in the Metal Shading Language beside the module's Slang (tools/shaders, `//! metal`): the module's SPIR-V
    // has no such entry, and a Vulkan device refuses a pipeline of it by name.
    bool metalOnly = false;
    bool operator==(const ShaderEntry&) const = default;
};
// A constant of a module (Slang: `[SpecializationConstant] const bool kName = true;`) whose value a pipeline may fix as it
// is made: the driver then compiles the code without what that value leaves out.
struct ShaderConstant {
    std::string name;
    uint32_t id = 0;  // SPIR-V's SpecId, Metal's function_constant
    enum class Type : uint8_t { Bool, Uint, Int, Float } type = Type::Bool;
    bool operator==(const ShaderConstant&) const = default;
};

struct ShaderModule {
    std::string id;  // the builder's name for it (a test names a module with no code by its own id)
    std::vector<uint8_t> spirv;  // Vulkan
    // Metal: Metal Shading Language. The Metal backend compiles every module's text as Metal 3.0, with math mode safe
    // and invariance preserved, whatever noContract says. That Apple's offline compiler, given the same options, produces
    // what the device's compiler does is not promised.
    std::string msl;
    std::vector<ShaderEntry> entries;
    // The shader tool built it with contraction pinned off (pld_gpu_shader_library ... NO_CONTRACT): in SPIR-V,
    // NoContraction on every result of the core floating-point arithmetic (negate, add, subtract, multiply, divide,
    // remainder, modulo, the vector and matrix products, dot); extended instructions (GLSL.std.450: an explicit fma,
    // mix, length) are kept and left undecorated, so how a device rounds one is its driver's. In the Metal text,
    // `#pragma METAL fp contract(off)` as the first line. Without the mark a driver may or may not contract: nothing is
    // promised either way.
    bool noContract = false;
    // The module carries `//! mutation-safe`: its author's declaration that no loop bound, index, address or table
    // index in it depends on memory the GPU wrote (the hang rule; Mutation, above).
    bool mutationSafe = false;
    std::vector<ShaderConstant> constants;
    bool operator==(const ShaderModule&) const = default;  // the whole code is compared
};

// The value a pipeline gives one of its module's constants, in its 32 bits (a bool: 0 or 1). One that it doesn't name has the
// value it is written with in the module; naming one that the module lacks, or one twice, is refused.
struct ConstantValue {
    std::string name;
    uint32_t value = 0;
    bool operator==(const ConstantValue&) const = default;
};
using Constants = std::vector<ConstantValue>;

// An entry's pushBytes; kPushBytesUnknown when the module does not describe the entry.
inline uint32_t pushBytesOf(const ShaderModule& m, std::string_view entry) {
    for (const ShaderEntry& e : m.entries)
        if (e.name == entry) return e.pushBytes;
    return kPushBytesUnknown;
}

// An entry's pointers that must not be null; null when the module does not record them or does not describe the entry.
inline const PushPointers* pushPointersOf(const ShaderModule& m, std::string_view entry) {
    for (const ShaderEntry& e : m.entries)
        if (e.name == entry) return e.pointers ? &*e.pointers : nullptr;
    return nullptr;
}

// A compute entry's threads per group, from the module's reflection; 0 when the module does not describe the entry.
inline uint32_t groupThreadsOf(const ShaderModule& m, std::string_view entry) {
    for (const ShaderEntry& e : m.entries)
        if (e.name == entry && e.stage == EntryStage::Compute) return e.threads[0] * e.threads[1] * e.threads[2];
    return 0;
}

struct ComputePipelineDesc {
    std::shared_ptr<const ShaderModule> module;
    std::string entry;
    std::string label;
    bool ahead = false;  // made before anyone asks: a refusal is no incident, for whoever needs it meets it again
    Constants constants = {};
    bool operator==(const ComputePipelineDesc&) const = default;
};
enum class BlendFactor : uint8_t { Zero, One, SrcAlpha, OneMinusSrcAlpha };
struct ColorTargetDesc {
    Format format = Format::Undefined;
    bool blend = false;
    BlendFactor src = BlendFactor::One, dst = BlendFactor::Zero;
    uint32_t writeMask = 0xF;
    bool operator==(const ColorTargetDesc&) const = default;
};
enum class CompareOp : uint8_t { Always, Less, LessEqual, Greater, GreaterEqual, Equal };
enum class CullFaces : uint8_t { None, Front, Back };  // PassEncoder::cull
struct RenderPipelineDesc {
    std::shared_ptr<const ShaderModule> module;
    std::string vertex, fragment;  // entry points; fragment empty: depth only
    std::vector<ColorTargetDesc> colors;
    Format depth = Format::Undefined;
    CompareOp depthCompare = CompareOp::Always;
    bool depthWrite = false;
    uint32_t samples = 1;
    std::string label;
    // Added to a fragment's depth before it is compared (and written): depthBias units of the last place of the greatest
    // depth in its triangle, and depthSlope times the triangle's change of depth over a pixel, the greater of its two.
    float depthBias = 0, depthSlope = 0;
    Constants constants = {};
    bool operator==(const RenderPipelineDesc&) const = default;
};
// A tile kernel's pipeline (Metal): `entry`, an entry of stage Tile, reads and writes the colour attachments of a Render
// pass in tile memory, whose formats, in the order the pass names them, and samples are these.
struct TilePipelineDesc {
    std::shared_ptr<const ShaderModule> module;
    std::string entry;
    std::vector<Format> colors;
    uint32_t samples = 1;
    std::string label;
    Constants constants = {};
    bool operator==(const TilePipelineDesc&) const = default;
};
// Made from any thread, with no layout: every pipeline of a device shares the one binding interface. Cached on disk by
// content hash where DeviceOptions::pipelineCache names a directory (on Metal not under shader validation).
// Device::computePipeline and ::renderPipeline may be called from any thread while frames are in flight: the driver's
// create call is made under no layer lock, and the device's lock is taken only to raise a refusal. The layer holds no
// lock of its own across the driver's create call, so pipelines may be created from several threads at once, beside
// recording and submission (Pipelines.ACreationHeldInTheDriverBlocksNeitherRecordingNorAnotherCreation catches a lock
// that creeps in). How far the driver itself builds in parallel is the driver's, and is reported per executor.
// The layer keeps no pipeline alive. Its owner keeps one until every recording that drew or dispatched with it is done
// (its onDone has run, or would have) and none of its lists is still being recorded (List, Recording); a recording
// done with lists ended and never submitted holds no use of it (they never run). The sanitize and thread-sanitize
// presets make a breach a named fatal of the layer (PALLADION_GPU_PIPELINE_GUARD): a pipeline destroyed while a
// recording that used it is not done, or while a list that used it is still being recorded, ends the process by name;
// release carries none of it.
// The pipeline guard: on in builds with an address or thread sanitizer (the sanitize and thread-sanitize presets).
#if !defined(PALLADION_GPU_PIPELINE_GUARD)
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define PALLADION_GPU_PIPELINE_GUARD 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define PALLADION_GPU_PIPELINE_GUARD 1
#endif
#endif
#endif
#if !defined(PALLADION_GPU_PIPELINE_GUARD)
#define PALLADION_GPU_PIPELINE_GUARD 0
#endif
class Pipeline;
namespace detail {
// The device that made it: its pushed block's bytes, and those of its pointers that must not be null.
void setPush(Pipeline&, uint32_t bytes, PushPointers);
void setTileShape(Pipeline&, std::vector<Format> colors, uint32_t samples);
}

// What a tile kernel's pipeline was made for (TilePipelineDesc), which PassEncoder::tile holds against the open pass.
struct TileShape {
    std::vector<Format> colors;
    uint32_t samples = 0;  // 0: no tile kernel's pipeline
};

class Pipeline {
public:
#if PALLADION_GPU_PIPELINE_GUARD
    virtual ~Pipeline();  // ends the process by name when a use is outstanding
#else
    virtual ~Pipeline() = default;
#endif
    virtual const std::string& label() const = 0;
    virtual const ShaderModule& module() const = 0;
    bool noContract() const { return module().noContract; }
    bool mutationSafe() const { return module().mutationSafe; }
    // A compute pipeline's threads per group (groupThreadsOf its entry); a tile kernel's: the most threads a tile may
    // give it, which the driver decides from its code; 0 for a render pipeline, or an entry the module does not describe.
    virtual uint32_t groupThreads() const = 0;
    // The bytes a dispatch or draw with it pushes (pushBytesOf its entry; a render pipeline's is the non-zero one of
    // its two entries', or 0 when neither reads a block, and one whose entries read blocks of two different non-zero
    // sizes is refused when made); kPushBytesUnknown, unchecked, when its module does not record it. Set by the device
    // that made it.
    uint32_t pushBytes() const { return pushBytes_; }
    // Those of its pointers that a dispatch or draw may not push as zero (ShaderEntry::pointers, of a render pipeline's
    // two entries together), by offset; empty where its module does not record them.
    const PushPointers& pushPointers() const { return pushPointers_; }
    const TileShape& tileShape() const { return tile_; }

private:
    friend void detail::setPush(Pipeline&, uint32_t, PushPointers);
    friend void detail::setTileShape(Pipeline&, std::vector<Format>, uint32_t);
    uint32_t pushBytes_ = kPushBytesUnknown;
    PushPointers pushPointers_;
    TileShape tile_;
};

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

// What is bound when a graph is recorded, beside the graph and never inside it: for each shared-derived slot a product
// and one of its components; for each encoder-surface slot a surface and its plane. Frame-local slots take the frame's
// memory (Device::record's frame). Checked at record, because the shape cannot show them:
//  - bindings are injective: no two slots of a graph are bound to the same product component or the same plane;
//  - a carried slot's key is one the frame's previous recording left kept (a failure, a rejection or a stop may have
//    dropped it: a kept slot whose last write lies in a segment that will never be submitted is no longer kept), at the
//    same size; a recording refused at record is not the frame's previous recording;
//  - a read-only product slot's size or description equals its component's; a produced slot's product is one nothing
//    has produced or one whose producer failed, and a graph that binds a product produced binds every component of it
//    (refused by the product's name and the component left out);
//  - every plane of a surface is named by the same HandOff pass.
struct SlotBinding {
    std::shared_ptr<Product> product;
    uint32_t component = 0;
    std::shared_ptr<Surface> surface;
    uint32_t plane = 0;
};
struct Bindings {
    std::vector<SlotBinding> slots;  // indexed like the graph's slots; frame-local slots' entries are unused
};

// Refused and Dropped are terminal and say why the recording stopped; Done is reached only from Submitted. A recording
// a segment of which failed or was rejected is Refused when it has segments not yet submitted (refusal() names the
// segment); with every segment submitted it stays Submitted, and is Done at its last segment's completion.
enum class RecordingState : uint8_t {
    Recording,  // lists open, segments being submitted
    Submitted,  // every segment submitted
    Done,       // every segment submitted, and the last of them completed
    Refused,    // a rule broken or memory refused: nothing more of it is submitted (refusal() says why)
    Dropped,    // abandoned by its owner before its last segment was submitted
};

constexpr uint32_t kNoResolve = ~0u;
struct Attachment {
    uint32_t use = 0;  // the pass's use (index into its run of uses) this attachment records
    uint32_t level = 0, layer = 0;  // the mip level and array layer it draws into
    // A Write clears to `clear` or discards (`discard`); a ReadWrite loads. Contradicting the use is refused. A Read is a depth
    // attachment that a pass compares with and that keeps what it has: it loads, does not store, and its pipelines write no
    // depth. The same use may be at the fragment stage too, whose shaders then read it as a texture.
    bool load = false, discard = false;
    float clear[4] = {0, 0, 0, 0};
    float clearDepth = 0;
    bool store = true;
    // A multisampled depth attachment's: another use of the pass, a Write at kStageDepthTarget of a one-sample
    // Depth32Float texture of the same extent, level 0 of layer 0 of which takes sample 0 of every pixel as the pass ends
    // (whatever the render area). It is no attachment of its own, and with it `store` false or a transient target loses
    // nothing. DeviceFacts::tile.depthResolve says which devices have it; the others refuse the pass by name, and so is
    // one that is continued over lists.
    uint32_t resolve = kNoResolve;
};
struct RenderArea {
    uint32_t x = 0, y = 0, width = 0, height = 0;  // width 0: the whole target
};

// The bump helper (shaders/gpu/palladion/gpu/bump.slang; the design's 4.6 as ruled on 2026-12-12; residues 31 and 35).
// A pool is a slot's words handed out to requests many threads make at once, with a header the kernel bumps: a use
// counter of one word, the capacity, and a demand counter of two words. One atomic 32-bit add per request, no loop, and
// an increment is never taken back, so no word is handed out twice whatever the sizes and however requests interleave.
// A refused thread makes no further request of that pool in that pass, writes nothing through the refused request, and
// adds what it would still have asked, once, to the demand counter (an Exact kernel; a LowerBound one adds nothing).
// Two forms, which the kernel uses and its pass declares (BumpPool::form):
//  - Unguarded (compute stages only): a request of n words is granted the words from the use counter's value before
//    its add when that value plus n is within the capacity. The pool overflowed when the use counter passed the
//    capacity (at or below it, nothing was refused and it is the length used); its demand is the use counter plus the
//    demand counter. Sound while the use counter cannot wrap: capacity + threads x largest request < 2^32, the threads
//    being every thread that can request from the pool in the recording, checked as each dispatch is recorded. The
//    load is counted per recording, from a header the graph's own fill or copy wrote whole before the pool's pass: a
//    pool bumped across recordings must be guarded, and an unguarded header in a carried slot is refused by name.
//  - Guarded (any stage; a rasterised one's invocations are the rasteriser's, and no recording call knows them): the
//    kernel reads the use counter first, by an atomic load (device scope, relaxed), and, when it is at or beyond the
//    capacity, makes no add; otherwise it makes the one add, granted when the counter before it is at most
//    capacity - n. A request refused at the read adds its size n to the demand counter; one refused after its add adds
//    only its part beyond the capacity (n when the counter before it was at or past the capacity, before + n - capacity
//    when it was below), the counter itself holding the rest. So the demand counter is non-zero exactly when a request
//    was refused, which is the overflow test (never the use counter against the capacity), and capacity + demand
//    counter is the demand: exact for an Exact kernel, at most the true demand for a LowerBound one.
//    So correctness does not rest on the use counter not wrapping: to wrap it must pass the capacity, the request that
//    took it past was counted, and the pass is condemned. The record-time check is capacity + kBumpInFlight x largest
//    request < 2^32, kBumpInFlight being the classes' stated bound on invocations in flight between a kernel's read
//    and its add: an assumption, unmeasured (tests/sync_model.h, F); a wrong one condemns a frame, never accepts a
//    wrong one.
// A pass that fails its check is refused by name. No second form stands behind the helper.
// A consumer's loops over a pool's contents are bounded independently of those contents, in every kernel of the
// layer and not only under a mutation (the hang rule): by the capacity, the target's extent or a count the CPU wrote,
// never by a link or a length read from the pool alone. A condemned pool is read by the passes that run before its
// judged segment's hook does, and this is what makes that harmless.
inline constexpr uint64_t kBumpInFlight = uint64_t(1) << 24;
enum class BumpForm : uint8_t { Unguarded, Guarded };
enum class BumpDemand : uint8_t {
    Exact,       // a refused thread adds the rest of its demand: the demand read back is a sufficient capacity
    LowerBound,  // the kernel cannot compute the rest: a refused thread adds nothing beyond its refused request, so the
                 // demand read back is at most the true one, and a retry may overflow again
};  // A pool bumped by kernels that differ is LowerBound when any of them is.
struct BumpPool {
    uint32_t use = 0;         // the pass's use (index into its run of uses) holding the pool's header
    uint64_t offset = 0;      // the header's byte offset in that use's slot; the pool is the slot and this offset
    uint32_t capacity = 0;    // the pool's words, as its header holds them
    uint32_t maxRequest = 0;  // the largest single request, in words
    // An unguarded pool's indirect dispatch's maximum thread count. It reaches the kernel in the pushed block, and the
    // kernel guards it: a thread whose index is at or beyond it returns before it touches memory (a guard
    // `mutation-safe` attests with the rest). Unused by a direct dispatch, which gives its own thread count, and by a
    // guarded pool.
    uint32_t maxThreads = 0;
    BumpForm form = BumpForm::Unguarded;
    BumpDemand demand = BumpDemand::Exact;  // the kernel's, a static property of it: for whoever sizes the retry
};
// A pool's header as read back (bump.slang's BumpCounter, word for word), judged by its form. Fixed: four 32-bit words
// in this order (used, capacity, restLo, restHi), 16 bytes.
struct BumpCounterWords {
    uint32_t used = 0;      // the use counter
    uint32_t capacity = 0;  // as written
    uint32_t restLo = 0, restHi = 0;  // the demand counter
    uint64_t rest() const { return uint64_t(restHi) << 32 | restLo; }
    bool overflowed(BumpForm f) const { return f == BumpForm::Guarded ? rest() != 0 : used > capacity; }
    // The words a retry needs: exact for an Exact kernel, never above the true demand for a LowerBound one. A guarded
    // pool that did not overflow granted every request, so its use counter is the demand.
    uint64_t demand(BumpForm f) const {
        if (f == BumpForm::Guarded) return overflowed(f) ? uint64_t(capacity) + rest() : used;
        return uint64_t(used) + rest();
    }
};
static_assert(sizeof(BumpCounterWords) == 16);

struct IndexSource;  // an indexed draw's indices (below, after Pin)
struct BottomBuild;  // a Build pass's work (Rays, below)
struct TopBuild;
struct StructurePlace;

constexpr uint32_t kCompactedSizesPerList = 1024;

// One open pass. Opening a pass records the dependency derived for it.
class PassEncoder {
public:
    virtual ~PassEncoder() = default;
    // The GPU address of the slot a declared use names (its first byte): the only way to an address for a slot. Zero
    // for a texture slot, a refused slot, or a kPassNoAddress pass. Zero (and handle() zero, location() empty, native()
    // null) once the recording has stopped: a stopped recording's pass records nothing more (Recording). A `use` that is
    // not one of the pass's refuses the recording by name, here and in handle(), location() and stream().
    virtual uint64_t address(uint32_t use) const = 0;
    // The 8-byte value a shader's DescriptorHandle<T> takes for a texture slot a use names (sampled for a Read, storage
    // for a write); for a Structure slot a Compute pass reads, the top-level structure in it, as
    // DescriptorHandle<RaytracingAccelerationStructure> takes it (Rays).
    virtual uint64_t handle(uint32_t use) const = 0;
    virtual Location location(uint32_t use) const = 0;
    // The CPU's view of the whole of a slot written as it is recorded (SlotDecl::recorded) that a use names, to write
    // until the pass ends, and not to read (it may be uncached). Passes recorded at once on several lists write parts of
    // their own. Empty for any other slot, for a refused one, and once the recording has stopped.
    virtual std::span<std::byte> stream(uint32_t use) const = 0;
    // Compute passes. A dispatch of zero groups records nothing; one past DeviceFacts::limits.maxDispatch in any
    // dimension refuses the recording (an indirect one's counts are the GPU's, and its writer keeps them in bounds).
    virtual void dispatch(Pipeline*, const void* push, uint32_t pushBytes, uint32_t x, uint32_t y = 1, uint32_t z = 1) = 0;
    // Three uint32 group counts at `offset` in the slot `use` names (a Read at kStageIndirect).
    virtual void dispatchIndirect(Pipeline*, const void* push, uint32_t pushBytes, uint32_t use, uint64_t offset) = 0;
    // Render passes. A draw's one pushed block is given to its vertex entry and to its fragment entry, on every
    // backend; either may read it, or neither.
    virtual void draw(Pipeline*, const void* push, uint32_t pushBytes, uint32_t vertices, uint32_t instances = 1) = 0;
    // Four uint32 (vertex count, instance count, first vertex, first instance) at `offset` in the slot `use` names.
    virtual void drawIndirect(Pipeline*, const void* push, uint32_t pushBytes, uint32_t use, uint64_t offset) = 0;
    // The faces that the draws after it in a Render pass leave out; None as the pass opens. A triangle shows its front where
    // its corners go counterclockwise on the screen, as a fragment's SV_IsFrontFace says it.
    virtual void cull(CullFaces) = 0;
    // `indices` uint32 indices of `source` (IndexSource), drawn as a triangle list, `instances` times: each vertex's id
    // is its index (base vertex 0, first index 0, first instance 0, no primitive restart), so a shader that reads
    // SV_VertexID sees the index value on every backend; the pushed block is given as `draw` gives it. Nothing else
    // about the pipeline differs from `draw`. Refused (a counted error, and the recording Refused, naming the pass):
    // a pass that is not a Render pass; a source of Kind::Slot (not built); a Render pass not flagged kPassIndexPinned;
    // a Pin this recording did not take, or of a range not allocated ResidentUsage::Index; an offset that is not a
    // multiple of 4 (the alignment of a uint32 index on both APIs); an offset past the range's bytes, or more indices
    // than lie between it and the range's end. Zero indices or zero instances record nothing. Index values are the
    // caller's (the layer cannot see them): each must name a vertex its shader can read, and a value above the device's
    // DeviceFacts::limits.maxDrawIndexValue is the caller's breach, with no defined result; so a mesh drawn this way
    // holds at most that value + 1 vertices, a bound its caller keeps.
    virtual void drawIndexed(Pipeline*, const void* push, uint32_t pushBytes, const IndexSource& source,
                             uint32_t indices, uint32_t instances) = 0;
    void drawIndexed(Pipeline* pipe, const void* push, uint32_t pushBytes, const IndexSource& source, uint32_t indices) {
        drawIndexed(pipe, push, pushBytes, source, indices, 1);
    }
    // A tile kernel, in a Render pass that gives a tile size (PassDecl::tileWidth): one thread for each pixel of every
    // tile of the target, after all draws of the pass recorded before it, reading and writing the colour attachments in
    // tile memory. What earlier draws wrote to device memory in the same tile it reads too (Tile's battery case). The render area does not
    // bound it. Refused by name: a pass with no tile size, a pipeline that is no tile kernel's, one made for other
    // colour formats or samples than the pass's attachments, and one that takes fewer threads than the tile has pixels.
    virtual void tile(Pipeline*, const void* push, uint32_t pushBytes) = 0;
    // Declares a pool the pass's work bumps (the bump helper, above); a refusal refuses the recording, naming the pass
    // and the pool. Refused at once: a use that is not a ReadWrite of a Bytes slot holding the header, a zero largest
    // request, a pool declared again with another capacity or form (kernels sharing a pool may differ in BumpDemand);
    // for a guarded pool, capacity + kBumpInFlight x largest request reaching 2^32; for an unguarded one, a use at any
    // stage but kStageCompute alone, a Native pass (whose dispatches the layer cannot count), or a header in a carried
    // slot (a pool bumped across recordings bumps by the guarded form). An unguarded header that no fill or copy of an
    // earlier pass of the graph writes whole (its 16 bytes) refuses the recording at the submit of the pool's segment,
    // when every earlier pass is recorded (a kernel's Write shows no byte range, and a slot's contents are undefined
    // at its first use otherwise). An unguarded pool's every dispatch that follows adds its threads (a direct one's
    // groups x its entry's threads per group; an indirect one's maxThreads) times the largest request to the pool's
    // load, summed over every dispatch and pass of the recording that declares it, and is refused unless capacity +
    // load < 2^32. A pool reset and filled again inside one recording counts as one fill; its second fill can take a
    // header of its own (another offset).
    virtual void bump(const BumpPool&) = 0;
    // Build passes (Rays, below, which says what each takes). What one call builds, and the calls of one pass, have no
    // order among themselves: a structure that needs another is built in a later pass. Refused, naming the pass and
    // what is wrong: a counted error and the recording Refused, as for a draw; but memory the driver refuses for a
    // structure's object is RefusalKind::Physical and counts none.
    virtual void buildBottom(std::span<const BottomBuild>) = 0;
    virtual void buildTop(const TopBuild&) = 0;
    // What an InstanceRecord names each of `from` by, bottom-level structures the pass Reads: 8 bytes each, in order,
    // from `offset` (a multiple of 8) of `use`, a Read of a Stream slot written as it is recorded (SlotDecl::recorded),
    // before this call returns.
    virtual void references(std::span<const StructurePlace> from, uint32_t use, uint64_t offset) = 0;
    // The bytes each of `from`, built with StructureDesc::compact, takes once compacted: a uint64 each, in order, from
    // `offset` (a multiple of 8) of `use`, a Write of a byte slot at kStageCopy (a Readback slot, normally). At most
    // kCompactedSizesPerList in one list.
    virtual void compactedSizes(std::span<const StructurePlace> from, uint32_t use, uint64_t offset) = 0;
    // A copy of `from` that takes `into.bytes`, at least its compacted size; `from` may go once this pass has run. A
    // bottom-level structure built with StructureDesc::refit can still be refitted from its copy.
    virtual void compact(const StructurePlace& from, const StructurePlace& into) = 0;
    // Native passes: the backend's own encoder (Metal: an id<MTL4RenderCommandEncoder> or id<MTL4ComputeCommandEncoder>
    // opened for the pass, the dependency already encoded; Vulkan: the VkCommandBuffer). Null on the trace device. It
    // is borrowed for the pass alone: the caller records into it until the pass's end() and never after. What it may
    // name stays alive while the list is recorded, whatever happens to the recording meanwhile (Recording), so commands
    // recorded into it after a stop are discarded with the list, never run; but a caller asking after a stop gets null.
    virtual void* native() = 0;
    virtual void end() = 0;
};

// Validation as the backend set it up, read from what it enabled and what the process has, not from the options asked
// for: what a timed row's manifest states (design section 17). Vulkan: the layers the instance was created with, and
// any the loader adds from VK_INSTANCE_LAYERS or VK_LOADER_LAYERS_ENABLE. Metal: the debug layer and shader validation
// as this process's environment has them (Metal reads them when the process starts), with the device's class.
struct ValidationState {
    bool api = false;     // API validation (Vulkan's Khronos layer; Metal's debug layer)
    bool shader = false;  // shader validation (Metal's); Vulkan's GPU-assisted validation is never enabled
    std::string detail;   // what was read
    bool on() const { return api || shader; }
};

// Recording::timestamp's answer while its bracket's check waits for later submissions to complete.
inline constexpr uint64_t kTimestampNotYet = ~uint64_t(0);

// What the recording call of a Native pass declares about the commands it records (the hang rule; Mutation, above).
// MutationSafe: no loop bound, index, address or table index of anything it runs depends on memory the GPU wrote, as
// the `mutation-safe` mark declares of a module. A record-time argument, not part of the graph: the pass's declaration
// is the same either way.
enum class NativeSafety : uint8_t { Undeclared, MutationSafe };

// One command list of a recording, recorded by one thread. The lists of a recording are recorded in any order, on any
// threads, at once (tests: Differential.DerivedEqualsOracleOnManyThreads records a segment's lists on threads of their
// own); within a list, passes are opened in graph order (Recording.PassesOpenInGraphOrderAndAsDeclared). Opening a pass
// out of order, or with record-time arguments that contradict its declaration, is refused (null, a counted error, and
// the recording Refused). Opening a pass of a recording that has stopped gives null (false for the calls that answer
// bool) and counts nothing: a cancel may race a recorder. Level, layer and area are arguments of recording and no part
// of the graph, whose use names the whole slot, so they change no dependency. Every pointer it hands out is valid until
// the pass's end().
class List {
public:
    virtual ~List() = default;
    virtual PassEncoder* compute(uint32_t pass) = 0;
    virtual PassEncoder* render(uint32_t pass, std::span<const Attachment>, RenderArea = {}) = 0;
    // Refused on a device made with a mutation on an Apple GPU unless declared MutationSafe.
    virtual PassEncoder* native(uint32_t pass, NativeSafety = NativeSafety::Undeclared) = 0;
    // A Copy pass: `size` bytes from its Read use at srcOffset to its Write use at dstOffset (texture copies: the whole
    // level `level`, rows of `bytesPerRow`; a texture whose other levels are to stay is a ReadWrite).
    virtual bool copy(uint32_t pass, uint64_t srcOffset, uint64_t dstOffset, uint64_t size, uint32_t level = 0,
                      uint32_t bytesPerRow = 0) = 0;
    // A Fill pass: `size` bytes (a multiple of 4) at `offset` (a multiple of 4) of its use, with a 32-bit value.
    virtual bool fill(uint32_t pass, uint64_t offset, uint64_t size, uint32_t value) = 0;
    virtual PassEncoder* build(uint32_t pass) = 0;  // acceleration structures (Rays)
    virtual bool handOff(uint32_t pass) = 0;
    virtual bool timestamp(uint32_t pass) = 0;
    // Closes the list; every pass of it must have been recorded: one with passes not yet recorded is refused (false, a
    // counted error, and the recording Refused).
    virtual bool end() = 0;
};

// A pin on resident memory a recording reads: taken at lookup, released when the recording's last submitted segment
// completes (at once only when it had submitted nothing). Only an Uploading or Published range can be pinned.
struct Pin {
    uint64_t address = 0;
    uint64_t handle = 0;  // a table entry's DescriptorHandle value
    TableIndex index = kNoTableIndex;
    Location location;
    // On a pin of a ResidentUsage::Index range, a value unique in the process to the recording that took it, which an
    // indexed draw checks: a kept buffer can come back to another range, and another device can give a buffer the same
    // handle, so the buffer alone does not say whose pin it is. On a device opened for rays, on a pin of any byte range
    // (a build checks it too). 0 on every other pin.
    uint64_t owner = 0;
    bool ok() const { return address != 0 || index != kNoTableIndex; }
};

// Where an indexed draw's indices come from (PassEncoder::drawIndexed): uint32 indices, read from `offset` bytes into
// the source. One form with two kinds of source, each a declared use of the pass:
//  - Pinned (built): `pin`, a pin this recording took (Recording::pin) of a range allocated ResidentUsage::Index, in a
//    pass flagged kPassIndexPinned. The layer finds the range by the pin's location (its buffer) among the recording's
//    pins, checks the pin is this recording's (Pin::owner), and takes the address and extent from the range
//    itself, never from the Pin's other fields. The read is ordered
//    after the range's upload, and the pin keeps the range until the recording's last submitted segment completes.
//  - Slot (not built; refused by name): `use`, the pass's use of a byte slot at kStageIndex, which a kernel of the same
//    frame wrote. It would be ordered after that writer as any read of a slot is (gpu.h, "Synchronisation").
struct IndexSource {
    enum class Kind : uint8_t { Pinned, Slot };
    Kind kind = Kind::Pinned;
    Pin pin;              // Pinned
    uint32_t use = 0;     // Slot
    uint64_t offset = 0;  // bytes into the range (or slot); a multiple of 4
    static IndexSource pinned(const Pin& p, uint64_t offset = 0) {
        IndexSource s;
        s.pin = p;
        s.offset = offset;
        return s;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Rays: acceleration structures, and ray queries in compute kernels
// ---------------------------------------------------------------------------------------------------------------------
//
// A capability (DeviceFacts::rays), had by a device opened with DeviceOptions::rays that supports it. On any other
// device Device::structureSizes, a graph with a Structure slot or a Build pass, a product with a Structure component
// and a pipeline whose module asks rays are each refused by name.
//
// A bottom-level structure holds triangles; a top-level one places bottom-level ones as instances. A kernel asks the
// top-level one with an inline RayQuery, through DescriptorHandle<RaytracingAccelerationStructure>, a field of its
// pushed block that PassEncoder::handle gives. Rays are asked from Compute passes only.
//
// Memory. Structures live in slots of SlotKind::Structure and nowhere else. Such a slot holds one top-level structure,
// at its start, or any number of bottom-level ones, each at a place its caller chooses (StructurePlace). So:
//  - what does not change is a product's component, built once under a key of its inputs and the build's description,
//    compacted if that is worth it, and read by every frame that names it;
//  - what is built or refitted for one frame is a frame-local slot, and so is all build scratch, always.
// A structure takes the bytes and the alignment structureSizes and DeviceFacts::rays give it, and is charged, pooled,
// kept and freed as its slot's memory is.
//
// Passes. Building, refitting, measuring and compacting are the work of Build passes
// (PassKind::BuildStructures), whose uses are:
//  - a Structure slot: a Write where structures are built or copied; a Read of what is refitted from, copied, measured
//    or named by an instance; a ReadWrite where they are refitted in place;
//  - a build's scratch: a Write of a frame-local Scratch slot;
//  - vertices, indices and transforms: a Read of a byte slot (none in Readback memory or an encoder's surface), or the pass is flagged kPassBuildPinned and names pins;
//  - instance records: a Read of a Stream slot written as it is recorded (SlotDecl::recorded), which buildTop fills, or
//    of any slot that passes of the graph filled (InstanceRecord);
//  - compacted sizes: a Write of a byte slot at kStageCopy; every other use is at kStageStructure.
// A Compute pass that asks rays Reads the top-level structure's slot at kStageCompute and, beside it, every slot that
// holds a bottom-level structure the top-level one names: the query reads those too, and nothing but the declaration
// orders it or keeps their memory. The layer refuses a segment one of whose passes leaves one out, by both names.
//
// A top-level structure holds its bottom-level ones' addresses. One kept beyond its graph (a kept slot, a product)
// stays true because the layer remembers what it names, by identity and not by address: a graph that asks rays of it is
// refused unless it binds the very products and kept slots it was built from. Another product in the same memory, or
// the same one produced again, is not that. So its owner keeps those as long as it, and a product's structure may name
// products' only. A slot written after the top-level structure was built, by its own graph or a later one, no longer
// holds what was named, whichever structure in it was written: build the top-level one again.
//
// Hits. How a structure is laid out inside may differ from build to build, and so may the order in which a query meets
// triangles that are not opaque. The nearest hit's distance does not depend on it. Which of two triangles at exactly
// that distance is reported does: a kernel whose result reads the triangle or the instance orders such a tie itself. A
// query offers each triangle that is not opaque once a ray at most, some of them past the nearest hit found in the end:
// what adds up over them must not depend on their order.
//
// Buffers. On a device opened for rays every buffer of the kinds a structure or a build may use is made for it: a
// frame's scratch and products can hold structures and feed builds, and resident ranges of either usage and Stream
// memory can feed them. So memory passes from one use to another by kind and size as it does without rays. Every such
// buffer starts at a multiple of structureAlign, and so does every slot and component in it.
//
// On Metal a structure is an object placed in a heap, not a range of a buffer, which is why it is named by place and
// never by address, why its alignment is a fact, and why no pass copies or fills it.

// Why a device with these facts has no rays, by name (empty where it has them): for a pass that states its need of them
// as its preset is resolved, and the text of every refusal above.
std::string rayRefusal(const DeviceFacts&);

// One set of triangles, as its build's size depends on it.
struct TriangleDesc {
    uint32_t vertices = 0;   // the highest index in use and one. More than there are can cost speed, or the device.
    uint32_t triangles = 0;
    uint32_t stride = 12;    // bytes from a vertex to the next, a multiple of 4; its position is its first three floats
    bool indexed = true;     // three uint32 indices a triangle; else its vertices in order
    // Its positions go through a transform of its own as it is built (TriangleData::transform): RayFacts::setTransforms.
    bool transformed = false;
    bool opaque = true;      // false: every query sees the triangle as a candidate, and says itself whether it is hit
    bool operator==(const TriangleDesc&) const = default;
};

struct StructureDesc {
    std::vector<TriangleDesc> triangles = {};  // a bottom-level structure's; the index in it is a hit's geometry index
    uint32_t instances = 0;               // a top-level structure's most instances; it has no triangles
    bool top = false;
    bool fastBuild = false;  // built sooner and traced slower
    bool refit = false;      // it may be refitted (a bottom-level one)
    bool compact = false;    // it may be compacted (a bottom-level one)
    bool operator==(const StructureDesc&) const = default;
};
// What a structure of a description takes: its own bytes, and the scratch a build and a refit of it take.
struct StructureSizes {
    uint64_t structure = 0, build = 0, refit = 0;
    std::string refusal;  // why there is none, by name (all zero then)
};

// Where a structure is: the pass's use of the slot, its first byte in the slot (a multiple of
// DeviceFacts::rays.structureAlign) and the bytes that are its own. It is named by the same offset and bytes in every
// pass and graph: those it was built or copied with.
struct StructurePlace {
    uint32_t use = 0;
    uint64_t offset = 0, bytes = 0;
};

// Where a build reads from: `offset` bytes into a byte slot the pass Reads, or into a pinned resident byte range of any
// ResidentUsage (Recording::pin; the pass flagged kPassBuildPinned).
struct BuildSource {
    enum class Kind : uint8_t { Slot, Pinned };
    Kind kind = Kind::Slot;
    uint32_t use = 0;
    Pin pin;
    uint64_t offset = 0;
    static BuildSource slot(uint32_t use, uint64_t offset = 0) {
        BuildSource s;
        s.use = use, s.offset = offset;
        return s;
    }
    static BuildSource pinned(const Pin& p, uint64_t offset = 0) {
        BuildSource s;
        s.kind = Kind::Pinned, s.pin = p, s.offset = offset;
        return s;
    }
};
struct TriangleData {
    BuildSource vertices, indices;  // offsets multiples of 4
    BuildSource transform;          // three rows of four floats (a point's w is 1), at a multiple of 16
};

// One bottom-level structure built, or refitted from one built or refitted with the same description (`refit` in it),
// whose triangles are the same but for where their vertices are. `from` may be `into` (in place, a ReadWrite use).
// Refitted again and again it traces slower as its triangles leave their first places, so refit from one at rest.
struct BottomBuild {
    const StructureDesc* desc = nullptr;
    std::span<const TriangleData> triangles;  // one a TriangleDesc, in order
    StructurePlace into;
    std::optional<StructurePlace> from;
    uint32_t scratch = 0;  // a use, and an offset in it: a multiple of DeviceFacts::rays.scratchAlign
    uint64_t scratchOffset = 0;
};

struct Instance {
    float transform[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // object to world: three rows of four
    uint32_t index = 0;   // what a hit reports as its instance (Slang: InstanceID), below 2^24
    uint8_t mask = 0xFF;  // a ray meets it when its own mask shares a bit
    enum class Opacity : uint8_t { AsBuilt, Opaque, NonOpaque };
    Opacity opacity = Opacity::AsBuilt;
    StructurePlace structure;  // a bottom-level one, of an earlier pass or graph: a Read use of this pass
};
// An instance as a Vulkan device's build reads it (VkAccelerationStructureInstanceKHR). Metal reads the same in a
// layout of its own, the transform by its columns, RayFacts::instanceBytes each. A graph whose own passes write the records
// (some thousands are sooner written by a kernel than one by one here) sizes them by that, and its kernel writes them
// through palladion.gpu.rays (shaders/gpu/palladion/gpu/rays.slang), which knows both.
struct InstanceRecord {
    float transform[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // Instance::transform
    uint32_t index = 0;      // Instance::index, and the mask in its upper 8 bits
    uint32_t flags = 0;      // in its upper 8 bits: instanceFlags
    uint64_t structure = 0;  // what PassEncoder::references writes
};
static_assert(sizeof(InstanceRecord) == 64);
// The upper 8 bits of an InstanceRecord's `flags`: both sides of a triangle are always hit.
constexpr uint32_t instanceFlags(Instance::Opacity o) {
    return 1u | (o == Instance::Opacity::Opaque ? 4u : 0u) | (o == Instance::Opacity::NonOpaque ? 8u : 0u);
}
struct TopBuild {
    const StructureDesc* desc = nullptr;
    uint32_t into = 0;  // a use: the whole slot is its own
    uint32_t scratch = 0;
    uint64_t scratchOffset = 0;
    // Where the layer writes the instances' records, before this call returns: a Stream slot written as it is recorded
    // (SlotDecl::recorded; any other is the frame's, which another recording's passes may be reading), DeviceFacts::rays
    // .instanceBytes each from an offset that is a multiple of 16.
    uint32_t records = 0;
    uint64_t recordsOffset = 0;
    std::span<const Instance> instances;  // at most desc->instances; none is a structure no ray meets
    // In place of `instances`: `count` records (InstanceRecord) that an earlier pass of the graph wrote, in any memory a pass may
    // read, whose structures are all among `named`. The layer sees no record: one that names another is the caller's
    // breach, with no defined result.
    uint32_t count = 0;
    std::span<const StructurePlace> named;  // each a Read use of this pass
};

// The event of one completed segment, inside Recording::onSegment. A segment's verdict is given when its hook returns,
// and not before (Recording::settled). What it wrote is final at its submission's final settlement, which comes after
// every hook of the submission and a last count of the incidents against it, under the hold that ends its delivery,
// and before any onDone or onComplete it delivers:
//  - with no incident counted against the submission (its own, or one with no scope counted while it was outstanding),
//    a product whose last write lies in a segment whose verdict was good is Complete, and a staged range its head
//    carried is Published;
//  - with one counted, they are Failed, and every segment of it whose verdict was good is Failed too (its onDone, and
//    the submission's completion, say so; its event, delivered before, said what was known then). Nothing goes from
//    Complete or Published to Failed: neither is reached before this point.
// So a product is complete at the final settlement of the submission carrying the segment that holds its last write,
// and a reader in another graph never waits for the rest of the producer's recording. Readers follow the rule of
// Outcome: one bound to a product that failed here is Invalidated, and a pin of a range that failed here is refused.
// After final settlement an error counted inside onDone is not the settled submission's: it is counted against what
// is still outstanding, or pending for the next submission of work (Incident, pendingNext), and the settled
// submission's completion, products and copies stay as they were settled.
//
// The guarantee for a packed submission (ruled by the composite's writer on 2026-12-14). A submission that is Failed
// with no incident counted against it was failed by an owner's rejection (reject, below), or by a recording's own
// incident delivered with its segment, which fails that segment alone. Then every segment of it whose own outcome is
// Completed, of a recording that does not depend on the rejected or failed one, is final and untouched: its verdict
// stands, what it wrote is Complete (or kept) as if it had been submitted alone, and its recording's onDone says
// Completed. A segment that depends on the rejected recording (it reads a product, or a carried slot, whose last write
// lies in the rejected segment or a later one of that recording) is not Completed: it is Invalidated, uncounted,
// whether it is in the same submission or a later one. The submission's own outcome stays Failed (the worst of its
// segments, Outcome), so a reader of the submission alone never takes it for clean.
class SegmentEvent {
public:
    virtual ~SegmentEvent() = default;
    virtual uint32_t segment() const = 0;
    // The submission's serial, outcome, errors and what, as far as delivered. Its GPU interval (gpuStartNs, gpuEndNs) is
    // zero inside the hook: it is filled after the hooks, and the Completion that wait returns for the submission
    // carries it (DeviceOptions::submissionTiming).
    virtual const Completion& completion() const = 0;
    // The owner's verdict, for a reason the layer cannot see: an overflow its own kernels reported in a Readback slot,
    // a count that did not fit. A rejected segment is as a Failed one, and both act slot by slot:
    //  - a product whose last write lies in that segment or a later one of the recording is Failed, and a kept slot
    //    whose last write lies there is no longer kept;
    //  - the recording's later segments are Invalidated and no more are submitted;
    //  - a surface finished in that segment or a later one is not given.
    // A rejection does not reach back: a product, and a kept slot, whose last write lies in a segment whose verdict was
    // given earlier stays as it was. Not rejecting is a verdict too: for an overflow private to its frame the owner rejects
    // nothing, does not give the surface, and the frame's next graph carries what was kept and writes the surface again.
    // The hooks of one submission run in the order of its segments, and a segment's outcome is settled only after the
    // hook of every earlier segment has returned. What the owner reads to size a retry after a pool overflowed is the
    // bump helper's counters (BumpCounterWords, judged by the pool's form, with its kernel's BumpDemand; above).
    // `why` need live only through the call: the first rejection of a segment copies it into the recording's refusal
    // text, so a rejection still builds that string; a later rejection of the same segment is ignored and builds none.
    virtual void reject(std::string_view why) = 0;
};

// A recording's lifetime as its lists see it: nothing a recording holds is released while one of its lists is still
// being recorded. A list is being recorded from its first opened pass until its native recording has ended or been
// discarded: at its end(), at a refusal of its end(), or when the recording's last handle goes (its lists go with it,
// their native recordings discarded first). When a segment fails or is rejected, the recording is refused or dropped,
// or a product it binds is resized, while another thread records a later list, what that drops (a kept slot, a slot's
// memory, a placed texture, the product's old memory) goes back only once every such list has finished; until then a
// pass already open records nothing more (its calls do nothing and count nothing, the stop having been counted once),
// and its end() and the list's end() touch nothing freed. The list's end() then returns false: the list will not run.
// A list of a stopped recording that is never ended keeps all of it until the recording's last handle goes.
class ReadbackHold;
// Why a Refused recording was refused, in a form its owner routes on (refusal()'s text is for people):
// - Placement: a frame-local slot found no room in the frame's reservation, or its budget had none for the new chunk
//   (the record-time charge); refusalShortfall() is the graph's shortfall then (Frame::shortfall), which one grow
//   answers (Frame::grow(graph)), the regions of the graph's Stream slots asked for before the next record, as the
//   figure places them.
// - Physical: the device or the frame pool refused memory the reservation and the budget had room for, a driver out
//   of memory at a pass's open (an attachment view) among them. No growth answers it and it carries no shortfall:
//   memory comes back as frames finish and the reclaim step frees idle chunks.
// - Other: anything else (a rule broken, a stream slot whose growth was refused, a product refused, a stop).
// None while it is not Refused.
enum class RefusalKind : uint8_t { None, Placement, Physical, Other };
class Recording {
public:
    virtual ~Recording() = default;
    virtual RecordingState state() const = 0;
    // Unique among the device's recordings; refusals name recordings by it.
    virtual uint64_t id() const = 0;
    // Whether submitted segment `segment` is settled: completed, and its onSegment hook returned (false inside it).
    // A graph that writes a carried Readback slot is submitted once the segment holding the slot's last write is.
    virtual bool settled(uint32_t segment) const = 0;
    // Refused: the rule broken, or the slot's or range's label and the budget that refused it.
    virtual std::string refusal() const = 0;
    // Refused: why, by kind (RefusalKind); None otherwise.
    virtual RefusalKind refusalKind() const = 0;
    // Refused: Wait (a memory refusal: its ticket's obstacle is the one the placement met, Frame for a local deficit
    // that a grow answers) or Never (refusalKind() Other, or memory the device can never give); None otherwise.
    virtual Refusal refused() const = 0;
    // RefusalKind::Placement: the graph's shortfall at the refusal, what one grow for it asks; 0 for any other kind.
    virtual uint64_t refusalShortfall() const = 0;
    // A recording refused at record has none: lists() is 0, and list() is null.
    virtual uint32_t lists() const = 0;
    virtual uint32_t segments() const = 0;
    // How many of its slots have bytes that another of its slots has too ("Slots that share memory").
    virtual uint32_t sharedSlots() const = 0;
    virtual List* list(uint32_t i) = 0;
    // Pins a resident range this recording's passes read, and returns its address and handle. A pin of a range that
    // is not Uploading or Published is refused: the recording becomes Refused at once, naming the range.
    virtual Pin pin(const std::shared_ptr<ResidentRange>&) = 0;
    // The same of every range of a group, at once, and returns in its order what a shader reads each by, a texture's handle
    // or the address of bytes: the group's own and valid as long as it is; none where one of them would be refused, which
    // it names. Those are good for this recording alone, as a Pin's are. Its cost does not grow with the group while
    // no range of the device has been retired since every one of the group was last found Published, and a recording keeps
    // a group once, however many of its passes pin it. It gives no Pin: a pass that asks for one, for an indexed draw or a
    // build, pins the range by itself.
    virtual std::span<const uint64_t> pin(const std::shared_ptr<ResidentGroup>&) = 0;
    // Called at the completion of each submitted segment, in segment order, on the completion thread. The segment is
    // settled when it returns, not before: a graph that carries a Readback slot this segment last wrote, and writes it,
    // is not submitted from inside the hook (nor by a thread the hook hands it to before returning) but after the hook
    // has returned: from a later event (the next segment's hook, onDone of the last one), or once settled() says so.
    // Under SyncMode::Oracle, where submit waits for its submission's delivery, a submit made while on the delivering
    // thread, including calls nested inside delivery (a hook, a completion waiter the delivery runs, or what such a
    // call runs at once, as a refused recording's onDone), would wait for the thread that has to deliver it: it is
    // refused by name and waits for nothing, whether its segments would run or be empty; one of no segments gives zero
    // and counts nothing. A completion waiter registered for a submission already delivered runs at once on the
    // registering thread, outside delivery unless that thread is delivering, so a submit from it there is accepted and
    // waits. A replaced hook's target is destroyed with no layer lock held.
    virtual void onSegment(std::function<void(SegmentEvent&)> fn) = 0;
    // Called once after the last of them: at the completion of the recording's last segment or, for one refused or
    // dropped, of the last segment it had submitted (at once when it had submitted none); after that submission's
    // final settlement (SegmentEvent). Its argument's outcome is the recording's worst, final; its incidents are those
    // counted against the recording that no submission delivered (a device's verdict on a submitted segment is on that
    // segment's event and on the submission's completion: onComplete, wait), and its `what` the recording's refusal().
    virtual void onDone(std::function<void(const Completion&)> fn) = 0;
    // The bytes of a Readback slot, only when every submission that wrote it has completed and none failed or was
    // invalidated. Readable only inside the onSegment hook of the segment that holds its last write, on the thread
    // running that hook, which is where an owner reads it to give its verdict. Empty otherwise, and empty for
    // every slot once the recording's last segment has been delivered (before its onDone hook runs), a slot its frame
    // keeps included: its memory is the frame's again, to be reused or written by a later graph. It takes the device's
    // lock for the state check and copies nothing: the span is the slot's own memory, valid only until the hook that
    // read it returns. To read the bytes later, take a hold (holdReadback), not a copy made inside the hook.
    virtual std::span<const std::byte> readback(uint32_t slot) const = 0;
    // A hold on a Readback slot's bytes past the hook: given only where readback(slot) is non-empty (inside the hook of
    // the segment holding its last write, on its thread) and the slot is not one its frame keeps (a later graph of the
    // frame may write a kept slot: its counters are read in the hook); null otherwise. It takes the frame's readback
    // chunk that holds the slot out of reuse, so slots that share a chunk are held together: nothing of the frame or of
    // a later frame is placed in it, and the whole chunk stays charged to the budget the frame was admitted under,
    // after the frame's finish too (the frame's other memory returns as before), until the last hold on it is dropped;
    // each held chunk is charged for itself, whichever is dropped first. A chunk larger than the frame's charge for it
    // (a larger idle chunk served at the pool's bound) is charged the rest as it is first held, and is not held (null)
    // when that does not fit the budget or a growth waits on its chain. So while
    // a hold lives, the frame's own later recordings cannot reuse that chunk either: one that needs readback memory is
    // refused at record unless its reservation has room beyond the held chunk or the frame grows (Frame::grow). The bytes
    // are the slot's as its segment's hook saw them: whether they are final is its submission's final outcome
    // (SegmentEvent), which its owner reads from the completion (onDone, Device::onComplete) before using them.
    // Refused (no hold): OwnEvent(ReadsInHook) when the chunk's charge does not fit its frame's budget or a growth
    // waits on its chain (the hold is not granted and cannot be waited for; the bytes stay readable until the hook
    // returns: copy or consume them there, or end the frame), or Never (not a readback slot readable here, a slot its
    // frame keeps, or its frame finished). Never Wait (Refusal).
    struct ReadbackAnswer {
        std::unique_ptr<ReadbackHold> hold;  // null exactly when refused
        Refusal refused;
    };
    virtual ReadbackAnswer holdReadback(uint32_t slot) = 0;
    // A Timestamp pass's value, in nanoseconds, once the segment that wrote it has Completed. None on a device whose
    // facts say so, before then, and for a timestamp the device refused because its bracket did not hold (on Metal the
    // queued wait that orders it timed out, and work after it started before it was written: the commit feedback's GPU
    // times show it). kTimestampNotYet while that check waits for submissions committed before this one completed
    // (on Metal, when the GPU took more than 2 s from the submission's first commit to its last timestamp): ask again
    // once they have completed.
    virtual std::optional<uint64_t> timestamp(uint32_t pass) const = 0;
    // Abandons the recording before its last segment is submitted: nothing more of it is submitted, and what it had not
    // submitted never had a serial. Its pins, slots and surfaces, and its hold on the frame's stream regions, are
    // released when its last submitted segment completes, since that segment still reads and writes them, and at once
    // only when it had submitted none. A recording whose last handle is released before it is over is dropped. A drop
    // once its last segment is submitted changes nothing.
    virtual void drop() = 0;
};

// A hold on a Readback slot's bytes (Recording::holdReadback). Its destructor is the drop, from any thread, with no lock
// of the caller's that a waiter takes: the last drop on a chunk gives it back, to the frame while the frame is not
// finished, else to its pool and its budget, as a range's release gives memory back (Budget::whenRoom's waiters are
// answered on the dropping thread, before the destructor returns). A hold outlives neither its device nor, while it
// is held, any need of its owner's for the budget's room: it is memory a waiting admission can be answered by.
class ReadbackHold {
public:
    virtual ~ReadbackHold() = default;
    virtual std::span<const std::byte> bytes() const = 0;
    virtual uint32_t slot() const = 0;
    // What the layer keeps charged for the hold, for an owner that accounts its holds: the charge is the chunk's, not
    // the hold's, so holds on slots of one chunk share it and an owner counts it once per chunk() among the holds it
    // has (two outputs of a frame in one readback chunk are one charge). Both are fixed for the hold's life and read
    // with no lock, from any thread.
    //  - chunkCharge(): the whole chunk's bytes, which is what the chunk is charged while any hold on it lives. A
    //    chunk lent beyond its frame's charge was charged the rest before this hold was granted (holdReadback), so the
    //    figure never moves after the grant.
    //  - It is charged in the budget its frame was admitted under and in every ancestor of that budget up to the
    //    root (Budget::used() of each counts it).
    //  - While the frame is not finished the charge is the frame's: it is part of Frame::reserved() and of nothing
    //    else, and dropping the last hold credits nothing (the chunk is the frame's again). The frame's finish credits
    //    its reservation less the charge of each chunk still held, so from then each of those budgets still counts
    //    exactly the sum of chunkCharge() over the distinct chunk() of the holds that live; the last drop on a chunk
    //    credits that chunk's whole charge, on the dropping thread, before the destructor returns.
    //  - chunk(): an opaque id, never 0, equal for two holds exactly when they share a chunk's charge. It is unique in
    //    the process and never reused: a chunk gets it as it is first held in a frame and keeps it while that frame
    //    has it (a chunk whose holds were all dropped and which the same frame holds again keeps its id; the same
    //    memory held later by another frame is another id).
    virtual uint64_t chunkCharge() const = 0;
    virtual uint64_t chunk() const = 0;
};

struct SegmentRef {
    std::shared_ptr<Recording> recording;
    uint32_t segment = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// The device
// ---------------------------------------------------------------------------------------------------------------------

// What one Device::reclaim call did: the memory whose release this reclaim step completed on the calling thread,
// whoever started its free (`reclaim()` always runs the step on the calling thread, whether or not the device has a
// reclaim thread). A frame's chunk going back to its root's pool when the frame finishes is not the reclaim step's work
// and is never counted: it shows as the pool's idle bytes. Freeing a chunk to the device lowers what its pool holds, and
// that is what lifts a refusal at the pool's bound. The figures cover this step, nothing more: another thread, or the
// reclaim thread, can free memory or make room between a refusal and this call, so a caller's wait stays on
// Budget::whenRoom with the refusal's ticket, and freed() == 0 does not mean that no room came back.
//  - frameBytes, stagingBytes, keptBytes, retiredBytes: non-speculative bytes this step released, by where they were
//    (a frame pool's chunk by FrameKind; idle staging; a kept resident range; anything else on the retire list).
//  - speculativeBytes: the speculative bytes this step released: memory that a refused or undone call made and never
//    published (Allocation's speculative mark), which is no return to anyone who waits on the device.
//  - deferredBytes: frame-pool chunks whose free this step started that a serial still holds (Metal parks a removal
//    under it; Vulkan memory the head of a submission still names). Not a return: the pool counts it until a later
//    step finds it released, and the room it makes then wakes Budget::whenRoom's waiters.
// What freed() means, and what a completed free calls, is freed()'s sentence below.
struct Reclaimed {
    bool allowed = false;   // false: refused on a frame-path thread (an incident counted), nothing done
    bool pressure = false;  // it newly started a qualifying free: a batch's, a lowered limit's, the device's
    uint64_t frameBytes[kFrameKinds] = {};     // frame-pool chunks released, every root's, by FrameKind
    uint64_t frameChunks = 0;                  // how many (speculative ones among them)
    uint64_t deferredBytes[kFrameKinds] = {};  // frame-pool chunks whose release waits for a serial, by FrameKind
    uint64_t stagingBytes = 0;              // idle staging memory released
    uint64_t keptBytes = 0;     // ranges' and products' memory kept for reuse, released (a kept image owns none)
    uint64_t retiredBytes = 0;  // memory on the retire list (let go on a frame's path or held by the backend) released
    uint64_t speculativeBytes = 0;  // released: memory a refused or undone call made and never published
    uint64_t frameBound = 0;  // the frame budget's bound() as the step left it, the system's budget just read; 0: not allowed
    // `freed()`: the non-speculative bytes of device memory whose release this reclaim step completed on the calling
    // thread, whoever started the free. Examples are a free this call started that the backend released at once, a
    // free a serial held that this step found due and released, and a free an earlier call sent to the retire list
    // that this step released. `reclaim()` always runs the step on the calling thread, whether or not the device has a
    // reclaim thread. This is the figure for 'memory came back during this call'. Speculative bytes (memory that a
    // refused or undone call made and never published) are counted in `speculativeBytes`, not here. `deferredBytes`
    // (frees this step started that a serial still holds) are not a return. A release completed on another thread (a
    // submission's end releasing a parked removal, or the reclaim thread's own step) counts in no figure of this call.
    // Every free this step completes, speculative or not, is acknowledged under the device lock as a marked change for
    // the roots' room tickets. The ticket calls it triggers run on the calling thread before `reclaim()` returns. A
    // ticket for a refusal by the device itself is called only by a non-speculative return, a credit, a lowered limit
    // that makes its request impossible, nothing-can-come-back, or once by its cohort's recovery. A free that counts
    // only in `speculativeBytes` therefore does not call it, but for a refusal its call made no chunk for: one that
    // observed a make in flight or those bytes outstanding, through the recovery it opened, and a pass refused after
    // its open, which any free settled since its recording's commit calls as it registers ("Room", the device's
    // obstacle).
    uint64_t freed() const {
        uint64_t n = stagingBytes + keptBytes + retiredBytes;
        for (uint64_t b : frameBytes) n += b;
        return n;
    }
    explicit operator bool() const { return allowed; }  // whether the call was allowed, not whether it freed anything
};

// What the device holds that may still come back, or is still being made (Device::outstanding), read under one hold of
// its lock. A snapshot, not a promise: a free can start, and a make begin, the moment the call returns, so a zero is a
// reading at that moment, and a later reading may differ either way.
struct Outstanding {
    uint64_t pendingFrees = 0;    // retire-list entries and frees in progress (what nothing-can-come-back counts)
    uint64_t makersInFlight = 0;  // fresh-making calls between their reservation and their exit
    uint64_t idleBytes = 0;       // every root's frame-pool chunks held by no frame
    uint64_t stagingBytes = 0;    // staging memory held, by copies in flight and idle
    uint64_t spareRanges = 0;     // memories kept for the next range or product's chunk, idle staging: a pressure step frees them
    uint64_t spareBytes = 0;      // their bytes
    // As the last reclaim step read them, where the driver tells (0: it doesn't): the size of the heap the GPU's own memory
    // comes from, what other programs hold of it (0 up to a sixteenth, which the driver keeps of an empty device too), and what
    // this process holds (0 also where a free ran beside the reading, which may still have counted what it gave back). While
    // others hold some, no refusal of the device's is final: they may give it back.
    uint64_t systemHeap = 0, systemOthers = 0, systemUsed = 0;
};

class Device {
public:
    // Closing. The owner closes a device after wait(mark()) has returned, with no call into it in flight on any thread
    // and no recording left (every handle let go). A submission not yet delivered, or a recording still alive, is fatal
    // at the close, by name, in every build; a call still in flight on another thread is the caller's error, which no
    // check sees. Every other object the device made (frames and the answers that hold them, ranges, products, staged
    // copies, surfaces and budgets) is let go before the device too: one that outlives it is the caller's error, which
    // no check sees, and a held room answer (an Admission's frame) is the usual way one does. The close waits for the
    // delivering thread to end what it still does after wait's return (onComplete callbacks, the submission's own
    // handles), as joining that thread does: do not close a device while holding a lock that its callbacks take. It
    // calls no room waiter and runs nothing deferred.
    virtual ~Device() = default;
    // Opens a device of a class (Metal or Vulkan; M2). Null, with `error`, when none meets a class.
    static std::unique_ptr<Device> create(const DeviceOptions&, std::string* error = nullptr);

    virtual DeviceClass deviceClass() const = 0;
    virtual const DeviceFacts& facts() const = 0;
    virtual const DeviceOptions& options() const = 0;

    // The four budgets.
    virtual Budget& residentBudget() = 0;
    virtual Budget& derivedBudget() = 0;
    virtual Budget& frameBudget() = 0;
    virtual Budget& surfaceBudget() = 0;

    // Admission (above). Never blocks.
    virtual Admission admit(Budget&, const Reservation&) = 0;
    // What the layer charges, as figures computed before asking, so that an owner judges fit, victims and waits by the
    // layer's own rule. Each is pure: it takes no lock, reads no budget, and may be called from any thread. Each
    // saturates at UINT64_MAX rather than wrapping, and admission and growth refuse such a figure as larger than the
    // budget could ever hold. A reservation the device would refuse still has its figure: refusal is admission's
    // answer alone.
    //
    // What admit(budget, r) charges `budget` if it admits r: each non-empty part of r (scratch, stream, readback,
    // textures) as one chunk of the frame pool's size class; surfaces add nothing (they are charged to the surface
    // budget when made), and Frame::reserved() of the admitted frame equals it. A frame whose placements of each kind
    // add up, over its life, to no more than that kind's part of r (each slot and stream region as the frame places
    // it: 256-byte aligned, at its placement alignment, a moved stream region's old place and new both), and fit in
    // its usable chunks, is charged exactly frameCharge(r) until it calls Frame::grow (growCharge), but for the
    // readback hold's top-up below. A chunk a readback hold has taken is not usable: the hold takes the whole chunk out
    // of placement, top-up or not, so two 4 KiB readbacks in a frame of an 8 KiB readback part, the first held while
    // the second is recorded, need a new chunk for the second although both fit the part. A graph recorded alone in a
    // frame admitted for need() of it is such a frame. Two ways charge more without a grow, each raising both the
    // budget's used() and reserved(): a slot or stream region that finds no room in its kind's usable chunks while the
    // frame's total still fits is placed in a new chunk, which is charged; and, however the placements stay within
    // their parts, an admission at the pool's bound may be lent an idle readback chunk larger than its part's charge,
    // and the first holdReadback on it charges the rest.
    //
    // A grant of Frame::grow(graph) means that asking for the regions of that graph's Stream slots, in its order at the
    // slots' bytes, and then recording it, places with no further budget charge, if nothing else is placed on the frame
    // and no range of it is returned between the grant's dry run and the record; physical memory can still wait or be
    // refused at the pool's bound. So a frame that records only graphs it was admitted or grown for is charged exactly
    // frameCharge(r) plus its grants, the record-time charge of a new chunk being the named exception: charged where
    // the budget has room, else the record is refused as RefusalKind::Placement, with the graph's shortfall then
    // (Recording::refusalShortfall), so that one grow by it converges. Placements on the frame between a grant and its
    // record are its owner's own calls: another recording of the frame, Frame::stream placing or moving any other
    // region, and holdReadback taking a chunk. A return in that window (a recording of the frame completing, its slots
    // coming back) can change first fit, so that the graph no longer places in what the dry run saw: the backstop's
    // refusal then carries the new shortfall, and one more grow converges unless another return lands in the new
    // window.
    virtual uint64_t frameCharge(const Reservation& r) const = 0;
    // What r's share of the queue's memory is charged beside frameCharge(r), the bytes' and the textures', where no frame
    // under the budget that holds the same chunk is charged as much already (Frame::queued).
    virtual std::array<uint64_t, 2> queueCharge(const Reservation& r) const = 0;
    // What Frame::grow(key, bytes) charges the frame's budget when granted (at once, or when its wait is served).
    virtual uint64_t growCharge(uint64_t bytes) const = 0;
    // What stage(range) charges the resident budget for a copy of `bytes`, until the copy completes. The staging
    // memory's own size class is the pool's and no budget's.
    virtual uint64_t stagingCharge(uint64_t bytes) const = 0;
    // needOf for this device: a texture as the backend places it (its size and alignment there, which needOf, knowing
    // no device, counts as the texture's bytes), never less than its bytes, and slots that share memory counted as the
    // block they share (needOf counts each slot apart, and names no share of the queue's memory: so where nothing shares,
    // need(g) >= needOf(g, class) part by part, a share counted with its kind's part).
    // Where the device has a border no texture lies across (DeviceLimits::textureBorder), the textures' part also holds
    // what record's placement of them leaves free before each, so a frame admitted for it needs no growth for them.
    // A multisampled texture the facts deny (msaaRefusal) is counted at its bytes without asking the driver, and that
    // figure is no promise it can be made: a recording that binds it is refused by name.
    virtual Reservation need(const PassGraph&) = 0;

    // Validates the graph (NX4), checks the bindings, binds its slots in the frame's memory and returns a Recording;
    // or a Recording already Refused with the rule broken (a counted error, delivered by its onDone), a frame already
    // released among them.
    virtual std::shared_ptr<Recording> record(const std::shared_ptr<Frame>&, const PassGraph&, const Bindings& = {},
                                              const GraphLabels& = {}) = 0;

    // Takes segments of one or several recordings in a stated order and makes one queue submission of them, with the
    // staged copies queued before it at its head. A recording's segments are submitted in order. Serialised by the
    // device, from any thread, never blocking (except under SyncMode::Oracle, whose submit returns once its submission
    // is delivered, its hooks returned, whichever thread delivers it; an outcome other than Completed is not thrown, as
    // wait throws it). Zero when a segment cannot be submitted. The references are looked at in order and the first
    // that cannot be submitted decides, those after it not looked at: a null recording, or one of another device, gives
    // zero, counts nothing and touches no recording (that recording stays usable on its own device). Under Oracle, a
    // submit of no segments on the delivering thread (the Delivering role, above) gives zero and counts nothing, naming
    // no recording. Of a recording that has stopped (Refused or Dropped), no error is counted and nothing changes: its
    // stop said why, and a cancel may race a submit. Otherwise an error is counted against the offending recording and
    // its refusal() names the rule; one still Recording is Refused, and a Submitted or Done one keeps its state. A Done
    // one's refusal is synchronous only: counted in errorCount() and the record (an incident naming the recording and no
    // serial) and named by refusal(), it reaches no onDone, which has been delivered (a Submitted one's reaches its onDone). A segment cannot be submitted out of order, already
    // submitted, with a list not ended, apart from the rest of a recording that uses the queue's memory whole (Budget,
    // "The queue's memory"), reading a product or carried slot whose last writing segment has not been
    // submitted (and will be: Synchronisation, above), writing a carried slot before an earlier graph's reader of what
    // it holds is submitted (Synchronisation, above), or writing a carried Readback slot before the onSegment hook of
    // the segment holding its last earlier write has returned: the CPU reads that slot there, between graphs. That
    // refusal names the slot, the refused segment and the earlier writer's segment; Recording::settled says when it
    // would pass, and a submit from inside that hook is refused.
    virtual Serial submit(std::span<const SegmentRef>) = 0;

    // `fn` is called once, on the completion thread, in serial order, after `serial` and every earlier one have
    // finished (at once, on the calling thread, for one already finished, with what wait would answer; for one wait
    // would throw SerialForgotten for, a Failed completion whose `what` says it was forgotten).
    virtual void onComplete(Serial, std::function<void(const Completion&)> fn) = 0;
    // A serial whose completion means every submission made before the call, from any thread, has finished. It costs no
    // GPU work. What a readback and a close need.
    virtual Serial mark() = 0;
    // Blocks, and throws SubmissionFailed on Failed or Invalidated. For tests, tools and teardown; nothing that
    // produces frames calls it. Its return means `serial` and every earlier one are delivered: each onSegment hook and
    // each onDone they called has returned. Their onComplete callbacks run after waiters are woken, so wait does not
    // mean those have run (onComplete itself, or a waiter's own signal, says that). wait(mark()) always returns: a lost
    // device ends the process (kDeviceLostExit) before anything could wait on it.
    // The device holds what it answers with in fixed memory, so a long-lived device holds the same however many
    // submissions it delivers:
    //  - a serial among the last 4096 delivered: its whole Completion;
    //  - an older one: Completed (no incidents, no timestamps), unless it is one of the last 4096 failures, which keep
    //    their outcome, incidents and what;
    //  - an older one at or below the newest failure dropped from those 4096: SerialForgotten (how it ended is no
    //    longer known).
    virtual Completion wait(Serial) = 0;
    // The last serial known finished (every one up to it has).
    virtual Serial finished() const = 0;

    // Resident memory: a byte range (mapped where the device maps it) or a table entry. Always a range; Refused when
    // the budget or the device refused it, or it has no bytes (a texture of no texels among them).
    // `retryOf`, on every creation: a retry presents its refusal's lineage (Refusal::lineage); empty, an arrival.
    // `usage` Index: a range an indexed draw may read its indices from (ResidentUsage); Bytes otherwise.
    // A byte range takes the size class of its bytes of the device, at most an eighth more, so that sizes which differ a
    // little find each other's kept memory (Release), and never more than the device's largest allocation
    // (DeviceLimits::maxSlotBytes) for a request within it. It is charged its aligned bytes: no request is refused or
    // waits for the rounding (Budget).
    std::shared_ptr<ResidentRange> allocate(Budget& budget, uint64_t bytes, std::string label, Lineage retryOf = {}) {
        return allocate(budget, bytes, std::move(label), retryOf, ResidentUsage::Bytes);
    }
    virtual std::shared_ptr<ResidentRange> allocate(Budget&, uint64_t bytes, std::string label, Lineage retryOf,
                                                    ResidentUsage usage) = 0;
    virtual std::shared_ptr<ResidentRange> allocateTexture(Budget&, const TextureDesc&, std::string label,
                                                           Lineage retryOf = {}) = 0;
    // A group of ranges of this device, of bytes and textures alike, each of which was given its memory; one may come more
    // than once. Null, with why, for anything else.
    virtual std::shared_ptr<ResidentGroup> group(std::span<const std::shared_ptr<ResidentRange>>, std::string* why = nullptr) = 0;
    // Mapped staging memory for a range's copy (counted against the resident budget until the copy completes). A
    // texture's: its levels from the largest, each its layers, rows from the top without padding (textureBytes).
    virtual std::unique_ptr<Staged> stage(const std::shared_ptr<ResidentRange>&, Lineage retryOf = {}) = 0;
    // Submits the queued copies alone and returns the serial that covers them (a mark() when none is queued): an owner
    // with no frame to ride, and a close, call it.
    virtual Serial flushUploads() = 0;

    // What a structure of `desc` takes (Rays), from the driver: from any thread, under no lock, the same answer each time.
    virtual StructureSizes structureSizes(const StructureDesc& desc) const = 0;

    // A product of these components under `budget` (normally the derived budget or a child of it), charged their aligned
    // bytes, a texture's as textureBytes gives them. Where they lie is Budget's, "A product's memory". A new product's memory holds what was there before, an earlier product's
    // bytes among them: a producer writes all that a reader reads, and the poison mode shows one that does not
    // (DeviceOptions::poison).
    virtual std::shared_ptr<Product> product(Budget&, std::vector<ComponentDesc>, std::string label,
                                             Lineage retryOf = {}) = 0;
    // Memory for products to come (Budget, "A product's memory", "Ahead"): makes and keeps the chunks that products of these
    // components, one a component, would have to make if they were asked for now, one after another. The bytes made; 0
    // where they would find all of it, where the root's hold has no room for more beside what it has, and where the device or
    // the system is short of memory. It makes driver calls on the calling thread, one a chunk, so it is for an owner's thread
    // in a pause: on a frame's path it makes nothing and answers 0. It promises nothing: another owner's product may take
    // what it made, and pressure frees it.
    virtual uint64_t makeAhead(Budget&, std::span<const ComponentDesc>) { return 0; }
    // Encoder surfaces are made by the encoder's session (Metal: imported from its pool; Vulkan: an exportable
    // allocation) and, for tests, by testing::surfaces (M5) and the trace device (trace.h).

    // Null, with an error counted, when the module lacks the entry or code for the device's target, when it asks rays of
    // a device not opened for them, or when a mutated
    // device on an Apple GPU is given a module without the mutation-safe mark.
    virtual std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&) = 0;
    virtual std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&) = 0;
    // Null, with an error counted, on a device without tile kernels too (DeviceFacts::tile).
    virtual std::shared_ptr<Pipeline> tilePipeline(const TilePipelineDesc&) = 0;

    // The reclaim step, on the calling thread (Budget, "Release"): what is retired is freed, what a batch or a lowered
    // limit sent to its free (Release, "Room") among it; on a device's refusal, and while a wait on the device stands,
    // everything idle too (every pool's chunks, the staging memory, the kept ranges). With nothing in flight it frees the
    // kept memory that was let go with no frame in flight too, so an owner that drops what it is done with and calls
    // this has the memory back at the device. Otherwise it leaves idle memory where it is, though nothing is in flight:
    // the call is no reason of its own to trim, what was let go beside a frame in flight stays kept until its bound or
    // its age (DeviceOptions::reclaimKeptMs), and idle memory beyond the floors goes only if DeviceOptions::reclaimIdleMs
    // has passed with nothing in flight, or the shorter time a system short of memory sets (Release). To have all kept
    // memory of a budget back at once, lower its limit and raise it again (Budget::setLimit), then call this. For an owner whose device has no reclaim thread (DeviceOptions::reclaimThread
    // false): it must call this, when an admission says "wait" and none of its frames is in flight, and after it has
    // let memory go while a room ticket is out or it wants the memory returned to the device (nothing else frees it
    // before the device closes, and a wait on the device is served by the free, not by the drop). Called on a thread
    // that is recording, committing, submitting or delivering (inside a hook), it is refused: not allowed, nothing
    // done, and an error counted. It returns once no free is in progress on another thread either (the reclaim thread's),
    // but from a room ticket's call inside a step: what outstanding() then counts as a pending free waits for a submission
    // not yet delivered, or began since. What it answers is Reclaimed, which counts this call's own releases alone.
    virtual Reclaimed reclaim() = 0;
    // What may still come back, or is still being made (Outstanding), from any thread: a snapshot under one hold of the
    // device's lock, which changes nothing.
    virtual Outstanding outstanding() const = 0;

    // Every error counted against any submission or recording since the device opened: the number of incidents, and
    // the id of the last (Incident).
    virtual uint64_t errorCount() const = 0;
    // Of the pipelines made since the device opened, how many were compiled and how many were taken as another device had
    // left them (DeviceOptions::pipelineCache). From any thread; one being made is in neither yet. `missed`: of the compiled, those
    // that the driver was given as kept and didn't find. None is the rule: a file is offered only for the pipeline it was made
    // from and to the driver that made it, so a number here says that the store doesn't work.
    struct PipelineCounts {
        uint64_t compiled = 0, kept = 0, missed = 0;
    };
    virtual PipelineCounts pipelineCounts() const { return {}; }
    // The incidents counted after `sinceId` that the record still holds, in id order, as they are now (an incident's
    // pendingNext may have been replaced by its serial since an earlier read), with what it no longer holds in the same
    // answer (IncidentRead: firstHeld, lost). From any thread; it takes the device's lock, and runs in no callback's
    // way. errors(0) reads every incident held.
    virtual IncidentRead errors(uint64_t sinceId) const = 0;
    // What a shader turns a TableIndex into a handle with (shaders/gpu/palladion/gpu/table.slang, tableHandle): on
    // Metal the address of the device's table of resource ids; on Vulkan 0, the index being the descriptor index.
    virtual uint64_t tableAddress() const = 0;
    // The DescriptorHandle<SamplerState> of a sampler (SamplerDesc), for as long as the device is open.
    virtual uint64_t samplerHandle(const SamplerDesc&) const = 0;
    // Validation as the backend set it up (ValidationState).
    virtual ValidationState validationState() const = 0;
};

}  // namespace palladion::gpu
