// The Metal 4 backend of palladion/gpu/gpu.h: what device_mtl.mm (device, memory, pipelines, submission, completion)
// and list_mtl.mm (recorders, lists, passes, the legacy binder) share. Internal to spikes/gpulayer; Objective-C++ (ARC).
//
// Where Metal 4 meets the interface, and what this backend does (spikes/gpulayer/notes/metal.md has the evidence):
//  * Memory: an Arena is one MTLBuffer (Stream, Readback, Resident: shared storage, mapped; Scratch: private).
//    Arena::gpu is its gpuAddress. Every arena and texture joins one MTLResidencySet attached to the queue, committed
//    by the next submit after a change; an object leaves it (and is released) once the work submitted before its
//    destruction has completed.
//  * Binding: a pushed block is copied into Stream memory the list holds (chunks of its recorder's pool, returned when
//    the list's submission completed) and its address set in the recorder's MTL4ArgumentTable at every buffer index
//    the entry point declares (Slang puts a module's push blocks at buffer(0), buffer(1), ... in declaration order and
//    gives each entry all of them; the entry reads its own). Metal snapshots the table at each dispatch and draw.
//    Texture handles are gpuResourceIDs; samplers are made with supportArgumentBuffers.
//  * Recording: a list is one MTL4CommandBuffer with its own MTL4CommandAllocator, both pooled by the recorder and
//    reused once the list's submission completed. Consecutive compute passes, copies and fills share one compute
//    encoder (Metal 4 has no blit encoder); a render pass is an encoder of its own. A pass's dependency becomes an
//    intra-encoder barrier for the stages the open encoder has run. The derivation takes a barrier as global (it covers
//    every earlier write of its source stages in the list); an intra-encoder barrier covers only its own encoder, so
//    every encoder after a list's first starts with a full queue barrier (after every stage, device visibility): all
//    of the list's earlier encoders are then complete and visible, and a dependency never needs to reach past an
//    encoder change. The 2D path records one compute encoder per list and never pays it (notes/metal.md: its cost).
//  * Submission: one commit per submission. Ahead of a list whose join (ListSync::join) returns a dependency goes a
//    small command buffer whose one compute encoder holds a producer barrier (barrierAfterStages:beforeQueueStages:):
//    its first scope is everything encoded before it on the queue. The queue's MTLSharedEvent is signalled with the
//    serial after the commit; commit feedback gives the outcome and the GPU interval.
//  * Completion and the watchdog follow cpp/rhi's Metal backend (kFeedbackBound, StallClock, crash-only abort).
//  * Autorelease pools: every entry point that reaches Metal drains a pool of its own (Pool), as cpp/rhi does.
#pragma once

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "common/base.h"

namespace palladion::gpu::detail::mtl {

// What @autoreleasepool compiles to, for a pool that spans a scope (clang's ARC specification, "Runtime support").
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);
struct Pool {
    void* token = objc_autoreleasePoolPush();
    Pool() = default;
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    ~Pool() { objc_autoreleasePoolPop(token); }
};

NSString* str(const char* s);  // not autoreleased

// Device and interface-rule errors: to DeviceOptions::onError when set, else stderr; counted.
class Errors {
public:
    void report(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    uint32_t count() const { return count_.load(std::memory_order_relaxed); }
    std::function<void(const char*)> sink;

private:
    std::atomic<uint32_t> count_{0};
};

// Stage bits of the derivation (gpu::Stage) as Metal stages. Indirect arguments are read by the command that consumes
// them, so they map to the stages of both kinds of command; an encoder masks the destination to its own stages.
MTLStages mtlStages(uint32_t stages);
constexpr MTLStages kComputeEncoderStages = MTLStageDispatch | MTLStageBlit;
constexpr MTLStages kRenderEncoderStages = MTLStageVertex | MTLStageFragment;
constexpr MTLStages kEveryStage = MTLStageVertex | MTLStageFragment | MTLStageTile | MTLStageDispatch | MTLStageBlit;
constexpr Dep kFullDep{kUseAllStages, kAccAll & ~kAccHostRead, kUseAllStages, kAccAll & ~kAccHostRead};
inline MTL4VisibilityOptions visibilityOf(const Dep& d) {
    return (d.srcAccess & kAccWrites) ? MTL4VisibilityOptionDevice : MTL4VisibilityOptionNone;
}

// The argument table's buffer slots: pushed blocks and legacy groups use the low indices.
constexpr uint32_t kTableSlots = 8;
// Pushed data and legacy argument buffers: chunks of Stream memory, each held by one list until its submission
// completed.
constexpr uint64_t kPushChunkBytes = 64u << 10;
// Alignment of a pushed block in Stream memory (constant address space; see notes/metal.md for what is unsettled).
constexpr uint64_t kPushAlign = 16;

struct MtlArena final : Arena {
    id<MTLBuffer> buf;
};
struct MtlTexture final : TextureBase {
    id<MTLTexture> tex;
    bool held = false;            // handed off (CommandList::handOff), not yet taken back
    SubmitSerial heldFrom = 0;    // the submission that handed it off (0 until submitted)
};
struct MtlSampler final : Sampler {
    id<MTLSamplerState> state;
};
struct MtlComputePipeline final : ComputePipeline {
    id<MTLComputePipelineState> state;
    MTLSize threads = {1, 1, 1};
    uint32_t slots = 0;  // the buffer indices the entry point declares (bit i: [[buffer(i)]])
    // A legacy pipeline (legacy.h): the number of bindings of each group, by group index.
    std::vector<uint32_t> legacyGroups;
    bool legacy = false;
};
struct MtlRenderPipeline final : RenderPipeline {
    id<MTLRenderPipelineState> state;
    id<MTLDepthStencilState> depth;
    MTLCullMode cull = MTLCullModeNone;
    uint32_t slots = 0;  // the union of both entry points' buffer indices
};

// A submission's pass labels, as many as fit, for its GPU errors (no allocation on the submission's path).
struct PassNames {
    char text[160] = {};
    uint32_t used = 0;
    bool more = false;
    void add(const char* label);
    void add(const PassNames& other);
};

class MtlDevice;
class MtlRecorder;
class MtlList;

class MtlComputePass final : public ComputePass {
public:
    MtlList* list = nullptr;
    void dispatch(ComputePipeline*, const void* push, uint32_t pushBytes, uint32_t groupsX, uint32_t groupsY,
                  uint32_t groupsZ) override;
    void dispatchIndirect(ComputePipeline*, const void* push, uint32_t pushBytes, Region* args,
                          uint64_t offset) override;
    void end() override;
};

class MtlRenderPass final : public RenderPass {
public:
    MtlList* list = nullptr;
    MtlRenderPipeline* pipe = nullptr;
    void draw(RenderPipeline*, const void* push, uint32_t pushBytes, uint32_t vertexCount, uint32_t instanceCount,
              uint32_t firstVertex, uint32_t firstInstance) override;
    void drawIndexed(RenderPipeline*, const void* push, uint32_t pushBytes, Arena* index, uint64_t offset,
                     uint32_t indexCount, uint32_t instanceCount, int32_t baseVertex, uint32_t firstInstance) override;
    void drawIndirect(RenderPipeline*, const void* push, uint32_t pushBytes, Region* args, uint64_t offset) override;
    void end() override;

private:
    bool setPipeline(RenderPipeline*);
};

class MtlNativePass final : public NativePass {
public:
    MtlList* list = nullptr;
    void* encoder() override;
    void end() override;
};

// One group a legacy dispatch made: the object and its record, as cpp/rhi's createBindGroup makes per frame; freed when
// the list's submission completed (cpp/rhi destroys the group, and frees its arena range at completion).
struct LegacyGroup {
    std::vector<legacy::Entry> entries;
    uint64_t address = 0;
};

class MtlList final : public CommandList {
public:
    // Written by the recording thread only; a list handed to the submitter is Ended, and submitted once `serial` is set.
    enum class State : uint8_t { Free, Recording, Ended };

    MtlList(MtlDevice* d, MtlRecorder* r);
    ~MtlList() override;

    // CommandList
    ComputePass* beginCompute(const PassDesc&) override;
    RenderPass* beginRender(const RenderPassDesc&) override;
    NativePass* beginNative(const PassDesc&) override;
    void copy(Arena* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) override;
    void copy(Region* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) override;
    void copy(Texture* src, Region* dst, uint64_t dstOffset, uint32_t bytesPerRow) override;
    void fill(Region*, uint64_t offset, uint64_t size, uint32_t value) override;
    void handOff(Texture*) override;
    void takeBack(Texture*) override;
    void end() override;

    // Recorder side.
    void begin(const char* label);
    void recycle();  // its submission completed: give back its pins, push chunks and legacy groups
    void abandon();  // the recorder goes: end what is open

    // Pass side.
    StreamAlloc pushAlloc(uint64_t bytes);
    void bindPush(const void* push, uint32_t bytes, uint32_t slots);
    void setComputePipeline(MtlComputePipeline* p);
    bool passOpen(const char* call);

    MtlDevice* dev;
    MtlRecorder* rec;
    id<MTL4CommandAllocator> allocator;
    id<MTL4CommandBuffer> cmd;
    ListSync sync;
    State state = State::Free;
    std::atomic<SubmitSerial> serial{0};  // set by the submitter; read by the recorder to recycle

    // The open encoder (at most one), the Metal stages its commands run, and how many encoders the list has opened.
    id<MTL4ComputeCommandEncoder> ce;
    id<MTL4RenderCommandEncoder> re;
    MTLStages encStages = 0;
    uint32_t encoders = 0;
    MtlComputePipeline* boundCompute = nullptr;  // the open compute encoder's pipeline
    enum class Open : uint8_t { None, Compute, Render, Native } open = Open::None;

    // Pushed data: chunks taken from the recorder, the one being filled, and how far.
    std::vector<Arena*> chunks;
    size_t chunk = 0;
    uint64_t chunkUsed = 0;
    std::vector<LegacyGroup*> groups;
    std::vector<MtlTexture*> handedOff;
    std::vector<UseRec> recs;   // scratch for mergeUses
    std::vector<Use> uses;      // scratch for a render pass's attachment uses
    PassNames names;
    uint64_t passes = 0, passBarriers = 0;  // SyncCounters, added at submit

    MtlComputePass cp;
    MtlRenderPass rp;
    MtlNativePass np;

    // Encoders and barriers.
    id<MTL4ComputeCommandEncoder> computeEncoder();
    void closeEncoder();
    void barrier(id<MTL4CommandEncoder> enc, const Dep& d, MTLStages kind);
    void opened(id<MTL4CommandEncoder> enc, MTLStages kind);  // an encoder after the list's first: the full barrier
    Dep derive(std::span<const Use> uses);
    // The copy bodies (the encoder is open, the barrier recorded).
    void encodeCopy(MtlArena* src, uint64_t srcOffset, MtlArena* dst, uint64_t dstOffset, uint64_t size);
    void encodeCopy(MtlTexture* src, MtlArena* dst, uint64_t dstOffset, uint32_t bytesPerRow);
};

class MtlRecorder final : public Recorder {
public:
    explicit MtlRecorder(MtlDevice* d);
    ~MtlRecorder() override;
    CommandList* begin(const char* label) override;
    Arena* takeChunk();
    void giveChunks(std::vector<Arena*>& chunks);

    MtlDevice* dev;
    id<MTL4ArgumentTable> table;
    std::vector<std::unique_ptr<MtlList>> lists;
    std::vector<Arena*> freeChunks, allChunks;
};

class MtlBinder final : public legacy::Binder {
public:
    explicit MtlBinder(MtlDevice* d) : dev(d) {}
    ComputePipeline* createComputePipeline(const legacy::PipelineDesc&) override;
    void dispatch(ComputePass&, ComputePipeline*, std::span<const std::span<const legacy::Entry>> groups,
                  uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) override;
    MtlDevice* dev;
};

// How long a reader waits for a completed submission's commit feedback before it counts the submission as failed
// (cpp/rhi's Metal backend: 54 times the longest wait observed over its battery); the watchdog's bound must exceed it.
constexpr std::chrono::seconds kFeedbackBound{10};
constexpr std::chrono::seconds kStallBound{20};
static_assert(kStallBound > kFeedbackBound);

// Commit feedback and completion notifications, shared with the blocks Metal runs (they may outlive the device).
struct Feedback {
    std::mutex mutex;
    std::condition_variable cv;
    SubmitSerial through = 0;                    // every serial up to this one has its outcome
    std::set<SubmitSerial> early;                // with its outcome, beyond `through`
    std::vector<std::string> gpuErrors;          // not yet passed to the device's Errors
    std::map<SubmitSerial, std::string> failed;  // the submissions that failed, with their error
    std::set<SubmitSerial> closed;               // timed out: their late feedback is ignored
    uint64_t commitsIn = 0;                      // feedbacks without an error: the watchdog's progress
    std::map<SubmitSerial, std::pair<double, double>> times;  // GPU start and end, host seconds (the last kTimesKept)
    std::chrono::milliseconds bound = kFeedbackBound;
    id<MTLSharedEvent> event = nil;

    // Completion notifications, delivered in serial order by the listener's serial queue (deliver).
    std::mutex notesMutex;
    std::map<SubmitSerial, std::vector<std::function<void(SubmitOutcome)>>> notes;

    static constexpr SubmitSerial kTimesKept = 4096;
    bool reported(SubmitSerial s) const { return s <= through || early.count(s); }
    void fail(SubmitSerial s, const std::string& message);  // under `mutex`
    void report(SubmitSerial s);                            // under `mutex`
    void raise(SubmitSerial t);                             // outside `mutex`
    void close(SubmitSerial s);                             // under `mutex`
    bool outcomes(SubmitSerial after, SubmitSerial s, std::string* first = nullptr, bool firstDecides = false);
    bool failedOne(SubmitSerial s, std::string* first = nullptr) { return outcomes(s - 1, s, first, true); }
    void deliver(SubmitSerial reached);  // on the listener's queue
};

class MtlDevice final : public DeviceBase {
public:
    MtlDevice();
    ~MtlDevice() override;
    // Releasing the members autoreleases too (allocators, the residency set): the whole destruction in one pool.
    void operator delete(MtlDevice* d, std::destroying_delete_t);
    bool init(const DeviceOptions&);

    // Device
    const Caps& caps() const override { return caps_; }
    Arena* createArena(const ArenaDesc&) override;
    Region* createRegion(Arena*, uint64_t offset, uint64_t size, const char* label) override;
    Texture* createTexture(const TextureDesc&) override;
    Sampler* createSampler(const SamplerDesc&) override;
    ComputePipeline* createComputePipeline(const ComputePipelineDesc&) override;
    RenderPipeline* createRenderPipeline(const RenderPipelineDesc&) override;
    std::unique_ptr<Recorder> createRecorder() override;
    void destroy(Arena*) override;
    void destroy(Region*) override;
    void destroy(Texture*) override;
    void destroy(Sampler*) override;
    void destroy(ComputePipeline*) override;
    void destroy(RenderPipeline*) override;
    SubmitSerial submit(std::span<CommandList* const> lists) override;
    void publish() override { publishPending.store(true); }
    bool completed(SubmitSerial s) override { return s <= event.signaledValue; }
    void wait(SubmitSerial) override;
    void settle(SubmitSerial) override;
    bool failedBetween(SubmitSerial after, SubmitSerial through) override;
    void notifyCompleted(SubmitSerial, std::function<void(SubmitOutcome)> fn) override;
    SubmitSerial lastSubmitted() const override { return lastSerial.load(); }
    bool gpuTime(SubmitSerial, uint64_t& startNs, uint64_t& endNs) override;
    uint32_t errorCount() override;
    SyncCounters syncCounters() const override;
    legacy::Binder& binder() override { return binder_; }

    // Shared with list_mtl.mm.
    id<MTLLibrary> library(std::string_view msl, const char* label);
    MtlComputePipeline* makeComputePipeline(const ShaderCode&, const char* label);
    // Releases `object` (and takes `allocation` out of the residency set) once the work submitted so far completed and
    // `pins` (a Region's or Texture's: lists that declared it and are recorded or in flight) is zero; `cpu` runs then.
    void releaseLater(id<MTLAllocation> allocation, id object, std::function<void()> cpu = {},
                      const std::atomic<uint32_t>* pins = nullptr);
    void collect();
    void track(id<MTLAllocation> a);
    bool oracle() const { return sync == SyncMode::Oracle; }

    Errors errors;
    Caps caps_;
    SyncMode sync = SyncMode::Derived;
    bool debugLayer = false;  // MTL_DEBUG_LAYER=1: labels on encoders
    id<MTLDevice> device;
    id<MTL4CommandQueue> queue;
    id<MTL4Compiler> compiler;
    std::unique_ptr<MtlComputePipeline> fill32;  // the 32-bit fill, for values whose four bytes differ

private:
    bool drainFeedback(SubmitSerial upTo);
    void watch();
    id<MTL4CommandBuffer> joinCommandBuffer(const Dep& d, __strong id<MTL4CommandAllocator>& allocator);
    void savePipelineCache();
    void awaitMetalsReleases();

    MtlBinder binder_{this};
    std::mutex residencyMutex;
    id<MTLResidencySet> residency;
    bool residencyDirty = false;
    id<MTLSharedEvent> event;
    MTLSharedEventListener* listener = nil;
    std::shared_ptr<Feedback> feedback = std::make_shared<Feedback>();

    // Submission (one submitter at a time; the mutex keeps a second one correct).
    std::mutex submitMutex;
    std::atomic<SubmitSerial> lastSerial{0};
    std::atomic<SubmitSerial> committed{0};  // the watchdog's view: committed with its event signal queued
    std::atomic<bool> publishPending{false};
    struct JoinPending {
        SubmitSerial serial;
        id<MTL4CommandAllocator> allocator;
    };
    std::deque<JoinPending> joinPending;
    std::vector<id<MTL4CommandAllocator>> joinFree;
    std::vector<id<MTL4CommandBuffer>> joinCommandBuffers;

    std::mutex garbageMutex;
    struct Garbage {
        SubmitSerial serial;
        id<MTLAllocation> allocation;
        id object;
        std::function<void()> cpu;
        const std::atomic<uint32_t>* pins;
    };
    std::vector<Garbage> garbage;

    std::mutex libraryMutex;
    std::unordered_map<std::string, id<MTLLibrary>> libraries;
    id<MTL4Archive> archive;
    id<MTL4PipelineDataSetSerializer> serializer;
    MTL4CompilerTaskOptions* taskOptions;
    std::string cachePath;

    mutable std::mutex countersMutex;
    SyncCounters counters;

    std::thread watchdog;
    std::mutex watchMutex;
    std::condition_variable watchCv;
    bool watchStop = false;
};

}  // namespace palladion::gpu::detail::mtl
