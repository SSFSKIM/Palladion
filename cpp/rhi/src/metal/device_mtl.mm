// The Metal 4 backend (C1 FD7): MTL4CommandQueue and its family only, written against the macOS 27 SDK headers.
//
// Where Metal 4 differs from the interface, and what this file does:
//  * Command memory: an MTL4CommandBuffer is reusable once committed, its MTL4CommandAllocator only after the GPU
//    finished the work recorded from it; both are pooled and recycled by SubmitSerial.
//  * Completion: the queue signals one MTLSharedEvent with each SubmitSerial; wait blocks on it, notifyCompleted is an
//    MTLSharedEventListener on a serial dispatch queue. GPU errors arrive through commit feedback and are counted.
//  * Residency: command buffers retain nothing and make nothing resident, so every allocation joins one
//    MTLResidencySet attached to the queue, and leaves it (and is released) once the work submitted before its
//    destruction has completed.
//  * Binding: a bind group is 8 bytes per binding in one arena buffer (an MTLResourceID or a GPU address): the
//    argument-buffer struct Slang emits for a ParameterBlock (S3 Metal rule 6, checked by tools/shaders). setBindGroup
//    writes the struct's address into buffer slot <group> of an MTL4ArgumentTable; vertex buffers take slots 20 and up.
//  * Synchronisation is derived (detail::derive, without layouts): a pass or copy opens with at most one consumer queue
//    barrier, after the stages its uses depend on and before the stages of those uses, with device visibility when
//    a write must become visible (an execution barrier when only reads must be waited for), and none when nothing is
//    pending. Uploads run in a command buffer committed ahead of the encoder, behind the barrier they need. A queue
//    barrier waits for every earlier encoder at those stages, so it narrows by stage, not by resource. The oracle
//    mode keeps K2.a's form: a barrier after every stage that can write, before every pass and copy, and submit waits.
//    There is no copy queue (a second queue has no engine of its own on Apple GPUs): Queue::Copy encoders run here.
//  * Pipeline state Metal keeps on the encoder (depth-stencil state, cull mode, winding) lives in the RHI pipeline
//    and is applied by setPipeline; threads per threadgroup come from the module's generated entry points.
//  * Copies and fills run on a compute encoder (Metal 4 has no blit encoder).
//  * Timestamps: a timestamp the command buffer writes (writeTimestampIntoHeap) does not wait for the encoders before it
//    (they run concurrently unless a barrier orders them): a pass after other work in flight read a fifth of its
//    duration, a 12 ms load in the third of three submissions in flight 5 ms. A queue barrier does not hold back a
//    timestamp either, only the stages after it. So writeTimestamp records an encoder of its own: a queue barrier after
//    every writer stage, a one-thread dispatch it holds back, a timestamp of that encoder, which waits for the
//    encoder's dispatch. It is written once everything recorded and submitted before it has completed. Nothing
//    recorded after it may start before the sample is written: Metal says an encoder's timestamp "doesn't delay any
//    subsequent work" and assigns its write to no stage, so no barrier covers it (one after the dispatch held later
//    encoders back only for the dispatch). The timestamp therefore ends its command buffer, and submit puts a queue
//    event signal and wait after that command buffer: the signal follows "all GPU work prior to this point", the
//    wait holds back "any future GPU work" (MTL4CommandQueue.h), so later work starts once the sample is written.
//    Without any of this a render pass after a timestamp ran beside the compute pass before it, outside the pair. The
//    timestamps live in kTimestampHeaps counter heaps of kHeapEntries per device, filled in turn: a
//    process holds at most 32 counter heaps (macOS 27, any size), so a heap per encoder ran out with about 32
//    submissions in flight, and Metal then reported errors. Metal allows invalidating a heap's entries only while no
//    GPU work uses the heap (MTL4Counters.h, invalidateCounterRange), so a heap is invalidated, and filled again from
//    its start, only once every submission that wrote into it has been collected; writeTimestamp refuses past
//    kTimestampsInFlight, which keeps the next heap free. An entry still invalid when its submission completes was not
//    written: the submission's timestamps are then not published, and the error is reported. The queue's wait after a
//    timestamp times out after about 4 s (rhi.h, writeTimestamp), so each command buffer's commit feedback keeps its
//    GPU start and end (Feedback::tracked) and readTimestamps refuses a timestamp when a command buffer committed
//    after it started before the work up to it had ended (settleBrackets). A pass longer than that cannot be
//    bracketed; if one must be, the candidate is
//    k queued waits in a row on the one value, with this check behind them, once the k - 1 extra waits' cost is
//    measured.
//  * Autorelease pools: the caller needs none (rhi.h). Metal and the driver autorelease objects on the recording
//    thread (encoders, labels, a released device's allocators; inside draws and dispatches under the validation
//    layers), and with no pool in place they are never released, so every call that reaches Metal drains a pool of
//    its own (Pool), the calls recording into a pass included: a push and a pop cost about 9 ns. No pool outlives the
//    call that pushed it, so pools nest whatever the caller does between calls (two devices, an onError sink that
//    calls back in). The blocks Metal runs on its threads drain one too: commit feedback in the block, completion
//    notifications by their queue.
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurfaceRef.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>

#include "../common.h"
#include "../staging.h"
#include "palladion/rhi/metal/native.h"
#include "test_hooks.h"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <thread>
#include <unordered_map>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <set>
#include <string>
#include <vector>

// What @autoreleasepool compiles to (clang's ARC specification, "Runtime support"), for a pool that spans a scope.
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);

namespace palladion::rhi::detail {
namespace {

// An autorelease pool around one entry point's work (the file's header comment).
struct Pool {
    void* token = objc_autoreleasePoolPush();
    Pool() = default;
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    ~Pool() { objc_autoreleasePoolPop(token); }
};

// How long a reader waits for a completed submission's commit feedback before it counts the submission as failed
// (Device::wait, failedBetween, notifyCompleted's outcome, mapRead; C1 K2.g). The longest a reader waited for feedback
// it found not yet in, over the conformance battery (M1 Max, debug layer and shader validation): 12.8 ms over about
// 2,000 such waits at load average 14 to 25 (2026-12-07), 184.5 ms over about 1,650 at load average 184 to 213
// (2026-12-08). Those are observed reader waits, not the signal-to-feedback latency; no run reached the bound, which
// is 54 times the longest. A bound reached is a finding (its error names it), not a knob.
constexpr std::chrono::seconds kFeedbackBound{10};
// The device's watchdog (rhi.h, Device::wait) aborts after kStallBound without progress; the feedback bound, which the
// watchdog itself applies to what the event proves finished, must act first.
static_assert(kStallBound > kFeedbackBound);

// The longest a reader has waited for feedback in this process, and how many waits there were, for measuring the
// bound: printed when a device is destroyed under PALLADION_RHI_FEEDBACK_STATS=1.
std::atomic<int64_t> gFeedbackDelayMaxNs{0};
std::atomic<uint64_t> gFeedbackWaits{0};
void noteFeedbackDelay(std::chrono::steady_clock::duration d) {
    const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
    gFeedbackWaits.fetch_add(1, std::memory_order_relaxed);
    int64_t m = gFeedbackDelayMaxNs.load(std::memory_order_relaxed);
    while (ns > m && !gFeedbackDelayMaxNs.compare_exchange_weak(m, ns, std::memory_order_relaxed)) {}
}

constexpr NSUInteger kVertexSlotBase = 20;  // argument-table buffer slots 0..3 hold bind groups, 20.. vertex buffers
static_assert(kVertexSlotBase + kMaxVertexBuffers <= 31);
constexpr uint64_t kBindArenaBytes = 4ull << 20;
// The device's timestamp heaps (the file's header comment), filled in turn, and the bounds writeTimestamp keeps
// (Caps::maxTimestampsPerSubmission, Caps::maxTimestampsInFlight; why they are this low: rhi.h at writeTimestamp).
// A heap is reused only once none of its entries is in flight, and a live heap after the current one means more
// than (kTimestampHeaps - 1) * kHeapEntries entries in flight, so the in-flight bound refuses before a heap is
// needed that is still in use.
constexpr uint32_t kTimestampHeaps = 4;
constexpr uint32_t kHeapEntries = 256;
constexpr uint32_t kTimestampsPerSubmission = 256;
constexpr uint32_t kTimestampsInFlight = (kTimestampHeaps - 1) * kHeapEntries;  // 768
// No queued wait times out sooner than this after it is queued (seconds): the shortest release measured is 3.9 s
// (rhi.h at writeTimestamp). settleBrackets rests on it, and the rhi-gpu-hang job checks a wait still holds at 1.5
// times it (test_hooks.h queuedWaitHolds).
constexpr double kQueuedWaitHolds = 2.0;

// Host time in seconds, the clock of Metal's GPU start and end times (MTL4CommitFeedback).
double hostTime() {
    static const double secondsPerTick = [] {
        mach_timebase_info_data_t tb{};
        mach_timebase_info(&tb);
        return double(tb.numer) / double(tb.denom) * 1e-9;
    }();
    return double(mach_absolute_time()) * secondsPerTick;
}
// Every stage a pass, copy or native pass can write from (a native pass's tile kernel included).
constexpr MTLStages kWriterStages = MTLStageVertex | MTLStageFragment | MTLStageTile | MTLStageDispatch | MTLStageBlit;

MTLPixelFormat toMtl(Format f) {
    switch (f) {
        case Format::R8Unorm: return MTLPixelFormatR8Unorm;
        case Format::RG8Unorm: return MTLPixelFormatRG8Unorm;
        case Format::RGBA8Unorm: return MTLPixelFormatRGBA8Unorm;
        case Format::RGBA8UnormSrgb: return MTLPixelFormatRGBA8Unorm_sRGB;
        case Format::BGRA8Unorm: return MTLPixelFormatBGRA8Unorm;
        case Format::RGBA8Uint: return MTLPixelFormatRGBA8Uint;
        case Format::R16Uint: return MTLPixelFormatR16Uint;
        case Format::RG16Uint: return MTLPixelFormatRG16Uint;
        case Format::R16Float: return MTLPixelFormatR16Float;
        case Format::RG16Float: return MTLPixelFormatRG16Float;
        case Format::RGBA16Float: return MTLPixelFormatRGBA16Float;
        case Format::R16Unorm: return MTLPixelFormatR16Unorm;
        case Format::RG16Unorm: return MTLPixelFormatRG16Unorm;
        case Format::R32Uint: return MTLPixelFormatR32Uint;
        case Format::R32Float: return MTLPixelFormatR32Float;
        case Format::RG32Float: return MTLPixelFormatRG32Float;
        case Format::RGBA32Float: return MTLPixelFormatRGBA32Float;
        case Format::Depth32Float: return MTLPixelFormatDepth32Float;
        case Format::Undefined: break;
    }
    return MTLPixelFormatInvalid;
}
MTLCompareFunction toMtl(CompareOp c) {
    switch (c) {
        case CompareOp::Never: return MTLCompareFunctionNever;
        case CompareOp::Less: return MTLCompareFunctionLess;
        case CompareOp::Equal: return MTLCompareFunctionEqual;
        case CompareOp::LessEqual: return MTLCompareFunctionLessEqual;
        case CompareOp::Greater: return MTLCompareFunctionGreater;
        case CompareOp::NotEqual: return MTLCompareFunctionNotEqual;
        case CompareOp::GreaterEqual: return MTLCompareFunctionGreaterEqual;
        case CompareOp::Always: break;
    }
    return MTLCompareFunctionAlways;
}
MTLBlendFactor toMtl(BlendFactor f) {
    switch (f) {
        case BlendFactor::Zero: return MTLBlendFactorZero;
        case BlendFactor::One: return MTLBlendFactorOne;
        case BlendFactor::SrcAlpha: return MTLBlendFactorSourceAlpha;
        case BlendFactor::OneMinusSrcAlpha: return MTLBlendFactorOneMinusSourceAlpha;
        case BlendFactor::DstAlpha: return MTLBlendFactorDestinationAlpha;
        case BlendFactor::OneMinusDstAlpha: break;
    }
    return MTLBlendFactorOneMinusDestinationAlpha;
}
MTLBlendOperation toMtl(BlendOp o) {
    return o == BlendOp::Add ? MTLBlendOperationAdd : o == BlendOp::Min ? MTLBlendOperationMin : MTLBlendOperationMax;
}
MTLVertexFormat toMtl(VertexFormat f) {
    switch (f) {
        case VertexFormat::Float: return MTLVertexFormatFloat;
        case VertexFormat::Float2: return MTLVertexFormatFloat2;
        case VertexFormat::Float3: return MTLVertexFormatFloat3;
        case VertexFormat::Float4: return MTLVertexFormatFloat4;
        case VertexFormat::Uint: return MTLVertexFormatUInt;
        case VertexFormat::Uint2: return MTLVertexFormatUInt2;
        case VertexFormat::Uint4: break;
    }
    return MTLVertexFormatUInt4;
}
NSString* str(const char* s) { return [[NSString alloc] initWithUTF8String:s ? s : ""]; }  // not autoreleased

class MtlDev;

struct MtlTex final : TextureBase {
    id<MTLTexture> tex;        // the texture, or the view
    uint64_t encoderUse = 0;   // a root's
    SyncState sync;            // a root's
    std::pair<IOSurfaceID, uint32_t> plane{};  // an imported root's IOSurface (by its global id) and plane
};
struct MtlBuf final : Buffer {
    id<MTLBuffer> buf;
    SyncState sync;
};
SyncState& stateOf(const Use& u) {
    return u.texture ? static_cast<MtlTex*>(u.texture)->sync : static_cast<MtlBuf*>(u.buffer)->sync;
}
MTLStages mtlStages(uint32_t s) {
    MTLStages m = 0;
    if (s & (kUseVertexInput | kUseVertexShader)) m |= MTLStageVertex;
    if (s & (kUseFragmentShader | kUseColorAttachment | kUseDepthAttachment)) m |= MTLStageFragment;
    if (s & kUseComputeShader) m |= MTLStageDispatch;
    if (s & (kUseCopy | kUseClear)) m |= MTLStageBlit;
    if (s & kUseTile) m |= MTLStageTile;
    return m;
}
// What one queue barrier at the start of an encoder waits for (Metal 4 barriers are encoded on the encoder they gate).
struct MtlBarrier {
    MTLStages after = 0, before = 0;
    bool visible = false;
    void encode(id<MTL4CommandEncoder> enc) const {
        if (!after) return;
        [enc barrierAfterQueueStages:after
                        beforeStages:before
                   visibilityOptions:visible ? MTL4VisibilityOptionDevice : MTL4VisibilityOptionNone];
    }
};
struct MtlSamp final : Sampler {
    id<MTLSamplerState> sampler;
};
struct MtlLayout final : LayoutBase {};
struct MtlGroup final : GroupBase {
    MTLGPUAddress address = 0;
    uint64_t offset = 0, slots = 0;
};
struct MtlModule final : ModuleBase {
    id<MTLLibrary> library;                       // every entry point, or
    std::vector<id<MTLLibrary>> entryLibraries;   // one per entry point (the SPIRV-Cross route)
    id<MTLLibrary> libraryOf(const char* entry) const {
        if (!entryLibraries.empty())
            for (size_t i = 0; i < entries.size(); ++i)
                if (std::strcmp(entries[i].name, entry) == 0) return entryLibraries[i];
        return library;
    }
};
struct MtlRPipe final : RenderPipelineBase {
    id<MTLRenderPipelineState> state;
    id<MTLDepthStencilState> depth;
    MTLCullMode cull = MTLCullModeNone;
    float depthBias = 0, depthBiasSlope = 0, depthBiasClamp = 0;
};
struct MtlCPipe final : ComputePipelineBase {
    id<MTLComputePipelineState> state;
    MTLSize threads = {1, 1, 1};
};

struct MtlEnc;

// A native pass: the encoder's command buffer, and the barrier its declaration derived, which every encoder the pass
// opens begins with (palladion/rhi/metal/native.h).
struct MtlNative final : NativePass {
    MtlEnc* enc = nullptr;
    MtlBarrier barrier;
    bool open = false;
    void end() override;
};

struct MtlRPass final : RenderPass {
    MtlEnc* enc = nullptr;
    id<MTL4RenderCommandEncoder> re;
    MtlRPipe* pipe = nullptr;
    id<MTL4ArgumentTable> table;  // MtlDev::passTable
    MTLGPUAddress indexAddress = 0;
    uint64_t indexLength = 0;
    MTLIndexType indexType = MTLIndexTypeUInt32;
    void setPipeline(RenderPipeline*) override;
    void setBindGroup(uint32_t, BindGroup*) override;
    void setVertexBuffer(uint32_t, Buffer*, uint64_t) override;
    void setIndexBuffer(Buffer*, IndexType, uint64_t) override;
    void setViewport(float x, float y, float w, float h, float minDepth, float maxDepth) override {
        Pool pool;
        [re setViewport:(MTLViewport){x, y, w, h, minDepth, maxDepth}];
    }
    void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) override {
        Pool pool;
        [re setScissorRect:(MTLScissorRect){x, y, w, h}];
    }
    void draw(uint32_t, uint32_t, uint32_t, uint32_t) override;
    void drawIndexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t) override;
    void end() override;
};
struct MtlCPass final : ComputePass {
    MtlEnc* enc = nullptr;
    id<MTL4ComputeCommandEncoder> ce;
    MtlCPipe* pipe = nullptr;
    id<MTL4ArgumentTable> table;  // MtlDev::passTable
    void setPipeline(ComputePipeline*) override;
    void setBindGroup(uint32_t, BindGroup*) override;
    void dispatch(uint32_t, uint32_t, uint32_t) override;
    void end() override;
};

// The labels of a submission's passes, in order, as many as fit, for its GPU errors: a fixed buffer, so naming them
// allocates nothing on the submission's path (one bounded copy a pass).
struct PassNames {
    std::array<char, 160> text{};  // "a, b, c", NUL-terminated
    uint32_t used = 0;             // characters before the NUL
    bool more = false;             // a label did not fit; none after it is added
    void add(const char* label) {
        if (!label || !*label || more) return;
        const size_t n = std::strlen(label), at = used + (used ? 2 : 0);
        if (at + n + 1 > text.size()) {
            more = true;
            return;
        }
        if (used) std::memcpy(text.data() + used, ", ", 2);
        std::memcpy(text.data() + at, label, n + 1);
        used = uint32_t(at + n);
    }
};

struct MtlEnc final : CommandEncoder {
    MtlDev* dev = nullptr;
    uint64_t encoderId = 0;  // also its batch (detail::derive)
    bool copyOnly = false;
    id<MTL4CommandBuffer> cmd;
    id<MTL4CommandAllocator> allocator;
    MtlRPass rp;
    MtlCPass cp;
    MtlNative np;
    PassRules rules;
    std::vector<uint32_t> timestamps;  // their entries, heap * kHeapEntries + index, in writeTimestamp order
    uint32_t timestampCount = 0;
    std::vector<id<MTL4CommandBuffer>> ended;  // command buffers a timestamp ended, in order, before `cmd`
    PassNames passNames;                       // for GPU errors
    void noteLabel(const char* label) { passNames.add(label); }
    std::vector<Buffer*> readbackWrites;       // detail::noteReadbackWrites
    std::vector<Buffer*> readbackWholes;       // of those, the ones a copy or clear wrote all of (noteReadbackWrite)
    std::vector<MtlTex*> handedOff;  // stamped with the serial at submit
    std::vector<MtlTex*> takenBack;  // reacquiring until submitted
    // Tables' settling (detail::releaseTables): the command buffer being recorded, a device-wide id that a timestamp's
    // split replaces (coverage), and this submission's record, stamped with its serial at submit (outcomes; null
    // until a pass settles a table).
    uint64_t cmdId = 0;
    std::shared_ptr<TableSettle> tableSettle;

    Errors& errors();
    // Ends the open pass's Metal encoder, if any (a pass left open at submit, or at the device's destruction).
    void closePass() {
        if (rp.re) [rp.re endEncoding];
        if (cp.ce) [cp.ce endEncoding];
        rp.re = nil;
        cp.ce = nil;
        np.open = false;
        rules.end();
    }
    bool outsidePass(const char* call) {
        if (!rules.active()) return true;
        errors().report("%s inside pass '%s'", call, rules.label());
        return false;
    }
    bool passAllowed(const char* call) {
        if (!copyOnly) return true;
        errors().report("%s on a copy-queue encoder, which records copies only", call);
        return false;
    }
    // The barrier admitted `uses` need (derived, or the oracle's before `stages`); marks the textures as used by this
    // encoder and clears `uses`.
    MtlBarrier plan(std::vector<Use>& uses, MTLStages stages);
    // Opens `enc` with that barrier.
    void barrier(id<MTL4CommandEncoder> enc, std::vector<Use>& uses, MTLStages stages) {
        plan(uses, stages).encode(enc);
    }
    // Tables' settling (detail::releaseTables): before a pass's uses are appended, the stages whose settling has been
    // confirmed become synced; once it is admitted, the producer barrier, encoded by settleTables(enc, ...) once the
    // encoder is open.
    void confirmTables(std::span<BindGroup* const> groups);
    Dependency releaseTables(std::span<BindGroup* const> groups, uint32_t stages);
    void settleTables(id<MTL4CommandEncoder> enc, const Dependency& release);
    // admitUses, and the readback buffers the admitted uses write (their writer is the submission).
    bool admit(std::vector<Use>& uses, const char* label) {
        if (!admitUses(errors(), uses, stateOf, label, false)) return false;
        noteReadbackWrites(readbackWrites, uses);
        return true;
    }
    // A compute encoder for a copy, or nil when its uses are refused (admitUses).
    id<MTL4ComputeCommandEncoder> copyEncoder(const char* label, std::vector<Use>& uses) {
        if (!admit(uses, label)) return nil;
        id<MTL4ComputeCommandEncoder> ce = [cmd computeCommandEncoder];
        ce.label = str(label);
        noteLabel(label);
        barrier(ce, uses, MTLStageBlit);
        return ce;
    }
    RenderPass* beginRenderPass(const RenderPassDesc&) override;
    ComputePass* beginComputePass(const ComputePassDesc&) override;
    void copyTextureToBuffer(Texture*, Buffer*, uint64_t, uint32_t) override;
    void copyBufferToBuffer(Buffer*, uint64_t, Buffer*, uint64_t, uint64_t) override;
    void clearBuffer(Buffer*, uint64_t, uint64_t) override;
    uint32_t writeTimestamp() override;
    NativePass* beginNativePass(const NativePassDesc&) override;
    void handOff(Texture*) override;
    void handOff(Buffer*) override;
    void takeBack(Texture*) override;
    void takeBack(Buffer*) override;
};

class MtlDev final : public DeviceBase {
public:
    Errors errors;
    Caps caps_;
    SyncMode sync = SyncMode::Derived;
    bool oracle() const { return sync == SyncMode::Oracle; }
    mutable std::mutex countersMutex;
    SyncCounters counters;
    template <class F>
    void tally(F&& fn) {
        std::lock_guard lock(countersMutex);
        fn(counters);
    }
    // The consumer barrier `d` asks for (counted).
    MtlBarrier plan(const Derived& d);
    // Derived uploads: their batch and what they need around them.
    uint64_t uploadBatch = 0;
    UploadSync uploadSync;
    id<MTLDevice> device;
    id<MTL4CommandQueue> queue;
    id<MTL4Compiler> compiler;
    // The pipeline cache (DeviceOptions::pipelineCache): the archive the last device wrote, and the serializer that
    // captures every pipeline this device creates for the next one. The serializer captures only what the compiler
    // builds, so a pipeline found in the archive is also built through the compiler, which looks it up there
    // (taskOptions) rather than compiling it: the archive written holds every pipeline of the device's life.
    id<MTL4Archive> archive;
    id<MTL4PipelineDataSetSerializer> serializer;
    MTL4CompilerTaskOptions* taskOptions;
    std::string cachePath;
    std::atomic<uint64_t> cacheHits{0}, cacheMisses{0};
    id<MTLResidencySet> residency;
    bool residencyDirty = false;
    id<MTLSharedEvent> event;
    MTLSharedEventListener* listener = nil;
    id<MTL4ArgumentTable> renderTable, computeTable;
    id<MTLBuffer> bindArena;
    uint64_t bindArenaUsed = 0;
    std::map<uint64_t, uint64_t> freeBindRanges;  // offset -> slots, coalesced, all below bindArenaUsed
    // Returns a range to the free list, merged with its neighbours, or to the top of the arena when it reaches it.
    void freeBindRange(uint64_t offset, uint64_t slots) {
        auto next = freeBindRanges.lower_bound(offset);
        if (next != freeBindRanges.end() && offset + slots * 8 == next->first) {
            slots += next->second;
            next = freeBindRanges.erase(next);
        }
        if (next != freeBindRanges.begin()) {
            auto prev = std::prev(next);
            if (prev->first + prev->second * 8 == offset) {
                offset = prev->first;
                slots += prev->second;
                freeBindRanges.erase(prev);
            }
        }
        if (offset + slots * 8 == bindArenaUsed)
            bindArenaUsed = offset;
        else
            freeBindRanges[offset] = slots;
    }
    double nsPerTick = 1.0;

    SubmitSerial lastSerial = 0;
    // The watchdog's view of lastSerial, stored once a submission is committed and its event signal queued.
    std::atomic<SubmitSerial> committed{0};
    std::thread watchdog;
    std::mutex watchMutex;
    std::condition_variable watchCv;
    bool watchStop = false;
    // The device's watchdog thread (kStallBound), independent of any caller: it applies the feedback bound to the
    // serials the completion event proves finished, and aborts when nothing moves with work outstanding.
    void watch() {
        using Clock = std::chrono::steady_clock;
        SubmitSerial proven = 0;
        Clock::time_point provenAt{};
        StallClock stall;
        std::unique_lock lock(watchMutex);
        while (!watchCv.wait_for(lock, std::chrono::milliseconds(250), [&] { return watchStop; })) {
            Pool pool;
            const SubmitSerial sub = committed.load();
            const SubmitSerial done = std::min<SubmitSerial>(event.signaledValue, sub);
            SubmitSerial through, raiseTo = 0;
            uint64_t commits;
            const Clock::time_point now = Clock::now();
            {
                std::lock_guard fl(feedback->mutex);
                through = feedback->through;
                commits = feedback->commitsIn;
                // The feedback bound for serials the event proved finished: their outcome is a failure once it passes.
                if (proven && through >= proven) proven = 0;
                if (!proven && done > through) proven = done, provenAt = now;
                if (proven && now - provenAt >= feedback->bound) {
                    feedback->close(proven);
                    raiseTo = through = feedback->through;
                    proven = 0;
                }
            }
            if (raiseTo) {
                feedback->raise(raiseTo);
                feedback->cv.notify_all();
            }
            // Progress: a completion, a submission's outcome, or any commit's feedback (each count only grows, so their
            // sum moves when any does).
            const bool outstanding = std::min(done, through) < sub;
            if (stall.observe(done + through + commits, outstanding, now)) {
                stallAbort("[rhi][metal] watchdog: submission %llu on the device's queue is outstanding with no progress "
                           "observed for %.1f s (completed through %llu, outcomes through %llu, last submitted %llu; "
                           "bound %lld s): aborting (crash-only)\n",
                           (unsigned long long)(std::min(done, through) + 1),
                           std::chrono::duration<double>(stall.stalled()).count(), (unsigned long long)done,
                           (unsigned long long)through, (unsigned long long)sub, (long long)kStallBound.count());
            }
        }
    }
    uint32_t unsettled = 0;  // submissions with timestamps whose brackets are not yet settled (settleBrackets)
    uint64_t encoderIds = 0;
    // One texture per IOSurface plane at a time, so one SyncState tracks its bytes. A destroyed import's state passes
    // to the next import of the plane until the work it knew of has completed.
    // Keyed by the surface's id: two IOSurfaceRefs of one surface (a lookup through its Mach port) are one surface.
    std::map<std::pair<IOSurfaceID, uint32_t>, MtlTex*> livePlanes;
    struct RetiredPlane {
        SyncState sync;
        uint64_t encoderUse;
        SubmitSerial until;
    };
    std::map<std::pair<IOSurfaceID, uint32_t>, RetiredPlane> retiredPlanes;
    uint64_t scopes = 0;  // one per Metal encoder whose barrier derive plans (derive's `scope`)
    // How Metal 4's barriers order work (Ordering): a consumer barrier orders only the encoder `scope`, and a use
    // belongs to the next submission (the open encoder's, which its uploads join).
    Ordering ordering(uint64_t scope) const { return {scope, nextSerial(), event.signaledValue, mutationOf(sync)}; }
    MtlEnc* open = nullptr;

    struct Pending {
        SubmitSerial serial;
        id<MTL4CommandAllocator> allocator, uploadAllocator;
        std::vector<uint32_t> timestamps;  // MtlEnc::timestamps
        bool ranNothing = false;           // a submission that runs nothing (refusedUpload): its timestamps unwritten
        // Under validation (freshCommandBuffers), its committed command buffers, released when it is collected, before
        // its allocators go back (poolAllocator); empty otherwise.
        std::vector<id<MTL4CommandBuffer>> commandBuffers;
        bool allocatorFirst = false;  // testing (test::poolAllocatorBeforeItsCommandBuffers): checked as the old order
    };
    std::deque<Pending> pending;
    std::vector<id<MTL4CommandAllocator>> freeAllocators;
    std::vector<id<MTL4CommandBuffer>> freeCommandBuffers;
    // Under any validation (the debug layer or shader validation, which wrap command buffers in objects of their own),
    // every command buffer is fresh and none is pooled: the layer keeps state on a command buffer until it goes, so a
    // pooled one would stay alive past its allocator's reset (the allocator's rule, poolAllocator), and cpp/gpu found
    // reuse itself faulting in the layer (its device_mtl.mm, at keepNothing). Without validation they are pooled.
    bool freshCommandBuffers = false;
    // The command allocator's rule (poolAllocator). Under freshCommandBuffers: each allocator's command buffers begun
    // since it was last taken, weakly (so whether one still lives, whoever holds it); the allocators collected while
    // one did, which wait here to be pooled; the rule's counts (test::allocatorRule); and the testing hold
    // (test::holdCommandBuffers), which keeps each command buffer a collected submission lets go, as Metal may.
    // `settling` is declared before `held` so the destruction releases the held command buffers first.
    std::unordered_map<const void*, std::vector<__weak id<MTL4CommandBuffer>>> begunFrom;
    std::vector<id<MTL4CommandAllocator>> settling;
    std::vector<id<MTL4CommandBuffer>> held;
    bool holding = false;
    bool armAllocatorFirst = false;  // testing: the next submission's (test::poolAllocatorBeforeItsCommandBuffers)
    uint64_t pooledWithLive = 0, takenWithLive = 0, allocatorWaits = 0;
    uint32_t liveFrom(__unsafe_unretained id<MTL4CommandAllocator> a) {
        auto it = begunFrom.find((__bridge const void*)a);
        if (it == begunFrom.end()) return 0;
        uint32_t n = 0;
        for (const auto& c : it->second) n += c != nil;
        return n;
    }
    // An allocator for a new recording, reset: pooled, or new. Under validation the rule is checked at this door too:
    // an allocator taken while a command buffer begun from it lives is counted (takenWithLive; only the testing hook).
    id<MTL4CommandAllocator> takeAllocator() {
        if (!settling.empty()) settleAllocators();
        if (freeAllocators.empty()) return [device newCommandAllocator];
        id<MTL4CommandAllocator> a = freeAllocators.back();
        freeAllocators.pop_back();
        if (freshCommandBuffers) {
            if (auto it = begunFrom.find((__bridge const void*)a); it != begunFrom.end()) {
                takenWithLive += liveFrom(a) != 0;
                it->second.clear();
            }
        }
        [a reset];
        return a;
    }
    // Begins `c` with `a`, recorded against `a` under validation.
    void begin(id<MTL4CommandBuffer> c, id<MTL4CommandAllocator> a) {
        if (freshCommandBuffers) begunFrom[(__bridge const void*)a].push_back(c);
        [c beginCommandBufferWithAllocator:a];
    }
    // A command buffer done with by its recording (committed, or taken and never begun): pooled without validation;
    // under it kept by the submission (`keep`, released when collected) or let go.
    void giveCommandBuffer(id<MTL4CommandBuffer> c, std::vector<id<MTL4CommandBuffer>>* keep) {
        if (!freshCommandBuffers) freeCommandBuffers.push_back(c);
        else if (keep) keep->push_back(c);
    }
    // The allocator's rule. A command allocator goes into the pool, whose next take resets it, only after its
    // submission's GPU work completed (collect) and, under validation, once no command buffer begun from it lives:
    // Metal 4 asks that every command buffer with memory from an allocator be complete before its reset
    // (MTL4CommandAllocator reset), and the validation layer keeps state on a command buffer until it goes, so here
    // each is gone first. The collected submission releases its own references before it pools (collect); one held
    // past that (Metal's own, or a native pass's caller's) makes the allocator wait in `settling`, held and looked at
    // again at each take, for as long as it takes: never pooled, nor released, while one lives. Without validation
    // nothing is recorded and nothing waits: a command buffer goes back to its own pool once committed and is begun
    // again only from an allocator taken later, as Metal documents.
    void poolAllocator(id<MTL4CommandAllocator> a) {
        if (freshCommandBuffers && liveFrom(a)) {
            ++allocatorWaits;
            settling.push_back(a);
            return;
        }
        freeAllocators.push_back(a);  // its record stays until its next take, which checks it again
    }
    void settleAllocators() {
        for (size_t i = 0; i < settling.size();) {
            if (liveFrom(settling[i])) {
                ++i;
                continue;
            }
            freeAllocators.push_back(settling[i]);
            settling.erase(settling.begin() + ptrdiff_t(i));
        }
    }
    // The timestamp heaps (the file's header comment), each made when first filled. Entries are taken in recording
    // order from `tsCurrent`; `live` counts those of submissions not yet collected (the open encoder's included).
    struct TsHeap {
        id<MTL4CounterHeap> heap;
        uint32_t used = 0, live = 0;
    };
    TsHeap tsHeaps[kTimestampHeaps];
    uint32_t tsCurrent = 0;
    id<MTLEvent> tsEvent;  // signalled and awaited on the queue after each command buffer a timestamp ends
    uint64_t tsEventValue = 0;
    id<MTLComputePipelineState> tsWait;  // the one-thread dispatch a timestamp waits behind
    // The next free entry (heap * kHeapEntries + index), or ~0u with the error reported.
    uint32_t takeTimestamp();
    id<MTL4CommandBuffer> takeCommandBuffer() {
        if (freeCommandBuffers.empty()) return [device newCommandBuffer];
        id<MTL4CommandBuffer> c = freeCommandBuffers.back();
        freeCommandBuffers.pop_back();
        return c;
    }
    TimestampHistory timestamps;

    struct Upload {
        id<MTLBuffer> staging;
        uint64_t stagingOffset;
        id<MTLBuffer> buffer;  // or
        id<MTLTexture> texture;  // the root texture, at
        uint32_t level, slice;
        uint64_t offset, size;
        uint32_t bytesPerRow, width, height;
        Dependency after;  // derived: on an earlier copy of this batch (srcStages 0: none)
    };
    void addUpload(Upload, const Use&, SyncState&);
    std::vector<Upload> uploads;
    using StagingChunk = StagingPool<id<MTLBuffer>>::Chunk;
    StagingPool<id<MTLBuffer>> staging;  // the upload staging pool (src/staging.h)
    bool allocStaging(StagingChunk&, uint64_t request);
    void releaseStaging(StagingChunk&);

    struct Garbage {
        SubmitSerial serial;
        id<MTLAllocation> allocation;  // leaves the residency set
        id object;                     // released
    };
    std::deque<Garbage> garbage;

    bool apiValidation = false;  // the debug layer (MTL_DEBUG_LAYER=1), with or without shader validation
    // The argument table a pass binds through. One per device and kind of pass, except under the debug layer, where
    // each pass gets a fresh one with every binding unset: Metal would otherwise run a pass on a binding an earlier
    // pass left in the shared table, and the debug layer, which reports a slot the pass's functions read but nothing
    // set, could never see a pass that leaves one unset (about 0.2-0.7 us a pass, measured; none outside the layer).
    // Null, with an error, when the debug layer's fresh table cannot be made: the pass is then refused.
    id<MTL4ArgumentTable> passTable(bool render, const char* pass);
    uint32_t failTables = 0;  // test::failArgumentTables
    id<MTL4ArgumentTable> newTable(bool render, NSError** err);
    bool init(const DeviceOptions&);
    bool checkManifest();
    // Releasing the members autoreleases too (command allocators, the residency set), after the destructor's body:
    // a destroying delete puts the whole destruction inside one pool.
    void operator delete(MtlDev* d, std::destroying_delete_t) {
        Pool pool;
        d->~MtlDev();
        ::operator delete(d);
    }
    ~MtlDev() override {
        // A recording abandoned: nothing of it is submitted. Its command buffer and allocator may be a completed
        // submission's, recycled, so they are kept until Metal's releases have been awaited, and released last here.
        __attribute__((objc_precise_lifetime)) id<MTL4CommandBuffer> abandonedCmd;
        __attribute__((objc_precise_lifetime)) id<MTL4CommandAllocator> abandonedAllocator;
        __attribute__((objc_precise_lifetime)) NSArray* abandonedEnded;  // the command buffers its timestamps ended
        if (open) {
            open->closePass();
            [open->cmd endCommandBuffer];
            abandonedCmd = open->cmd;
            abandonedAllocator = open->allocator;
            abandonedEnded = [NSArray arrayWithObjects:open->ended.data() count:open->ended.size()];
            if (open->tableSettle) open->tableSettle->abandoned = true;  // never submitted: no serial
            delete open;
            open = nullptr;
        }
        if (lastSerial) settle(lastSerial);
        drainFeedback(lastSerial);  // the GPU errors of every submission
        if (watchdog.joinable()) {
            {
                std::lock_guard lock(watchMutex);
                watchStop = true;
            }
            watchCv.notify_all();
            watchdog.join();
        }
        if (const char* v = std::getenv("PALLADION_RHI_FEEDBACK_STATS"); v && *v == '1')
            std::fprintf(stderr, "[rhi][metal] feedback waits %llu, longest %.3f ms\n",
                         (unsigned long long)gFeedbackWaits.load(), double(gFeedbackDelayMaxNs.load()) / 1e6);
        collect();
        // A device that never submitted is awaited too: Metal's submission queue can still hold its command queue (an
        // open pass's device, measured at load). Its counts settle within a few microseconds, 0.7 ms with a pass open.
        if (!apiValidation) awaitMetalsReleases(abandonedCmd, abandonedAllocator, CFIndex(abandonedEnded.count));
        if (serializer && !cachePath.empty()) {
            // Written beside, then moved over the old archive: a reader never sees half of one.
            NSString* tmp = [NSString stringWithFormat:@"%s.%d.tmp", cachePath.c_str(), getpid()];
            NSError* err = nil;
            // A failed write or move keeps the old archive. Only the error's code is printed: its description can
            // name the temporary file.
            const bool written = [serializer serializeAsArchiveAndFlushToURL:[NSURL fileURLWithPath:tmp] error:&err];
            if (!written || std::rename(tmp.UTF8String, cachePath.c_str()) != 0) {
                const long code = written ? long(errno) : err ? long(err.code) : 0L;
                std::remove(tmp.UTF8String);
                std::fprintf(stderr, "[rhi][metal] pipeline cache not saved: %s failed (error %ld)\n",
                             written ? "replacing it" : "writing it", code);
            }
        }
    }

    // Metal's completion and submission queues drop their holds on the queue, the command allocators and the residency
    // set in blocks that can run after the completion `wait` saw. A block holding the last reference would deallocate
    // the object on Metal's thread with no pool in place, where its dealloc autoreleases (the pools test caught it under
    // load, on those three kinds of object only). So the destructor waits, up to 2 s, until only the device's own
    // references remain: one on each object, the queue's on the residency set, and an ended, never committed command
    // buffer's on its allocator (retain counts measured idle on macOS 27). Its release is then the last, inside the
    // destroying delete's pool. Command buffers are not polled: none was seen freed on Metal's threads, and a native
    // caller's pool may hold one (palladion/rhi/metal/native.h returns them autoreleased). The counts are a hint only:
    // past the bound the device goes on, and a count that drops early releases as before. Under the debug layer the
    // device holds the layer's wrappers, whose counts do not show Metal's holds on the objects inside them (and with
    // shader validation the layer's own holds on the allocators, which never drop, would spend the whole bound), so
    // there it is not awaited and the race remains.
    void awaitMetalsReleases(__unsafe_unretained id<MTL4CommandBuffer> abandonedCmd,
                             __unsafe_unretained id<MTL4CommandAllocator> abandonedAllocator, CFIndex abandonedEnded) {
        auto count = [](__unsafe_unretained id o) { return o ? CFGetRetainCount((__bridge CFTypeRef)o) : CFIndex(0); };
        auto held = [&] {
            if (count(queue) > 1 || count(residency) > (queue ? 2 : 1)) return true;
            for (size_t i = 0; i < freeAllocators.size(); ++i)
                if (count(freeAllocators[i]) > 1) return true;
            // The destructor's reference, the abandoned command buffer's, and those of the command buffers its
            // timestamps ended (each ended, never committed).
            return count(abandonedAllocator) > (abandonedCmd ? 2 : 1) + abandonedEnded;
        };
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (held() && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::microseconds(100));
    }

    // Commit feedback (GPU errors) arrives on a Metal thread after the submission completes, one per commit (a
    // submission whose timestamps end command buffers is several), each naming its SubmitSerial. The handlers share
    // this state with the device and own it with it, so a handler that arrives after a drain gave up (or after the
    // device is gone) touches nothing else; the errors it carries reach `errors` at the next drain. A submission's outcome (C1 K2.g) is known once all its commits'
    // feedback is in: the shared event can be signalled before the feedback arrives, so a reader waits for it.
    struct Feedback {
        std::mutex mutex;
        std::condition_variable cv;
        SubmitSerial through = 0;                     // every serial up to this one has its outcome
        std::set<SubmitSerial> early;                 // with its outcome, beyond `through`
        std::vector<std::string> gpuErrors;           // not yet passed to `errors`
        std::map<SubmitSerial, std::string> failed;   // the submissions that failed, with their first error
        std::set<SubmitSerial> injected;              // testing::failSubmission, for its first commit's feedback
        std::set<SubmitSerial> firstIn;               // split, with the first commit's feedback in, not yet reported
        std::set<SubmitSerial> closed;                // timed out: their late feedback is ignored
        std::set<SubmitSerial> dropped;               // testing::dropFeedback: their feedback is ignored
        uint64_t commitsIn = 0;                       // commits whose feedback arrived: the watchdog's progress
        // kFeedbackBound, unless the test hook that makes feedback count as lost (loseFeedbackFrom) shortens it with
        // the drain's wait, so that a lost feedback closes its serial as a drain gives up on it.
        std::chrono::milliseconds bound = kFeedbackBound;
        // The completion event, raised from the CPU to `through` (below). Set before the first submission.
        id<MTLSharedEvent> event = nil;
        bool reported(SubmitSerial s) const { return s <= through || early.count(s); }
        void fail(SubmitSerial s, const std::string& message) {  // under `mutex`
            if (failed.emplace(s, message).second) gpuErrors.push_back(message);
        }
        void report(SubmitSerial s) {  // under `mutex`: s's outcome is known
            if (s > through) early.insert(s);
            while (early.erase(through + 1)) ++through;
        }
        // Every serial up to `through` has finished, completed or failed, so the completion event may stand at
        // `through` (C1 K2.g): a fault that loses the queue's own signal then still completes the submission, for
        // completed(), settle(), notifyCompleted() and take-backs alike. Metal ignores a value at or below the event's
        // (measured on macOS 27: a CPU set or a queue signal below it leaves it unchanged), so the queue's own later
        // signal cannot lower it. Outside `mutex`.
        void raise(SubmitSerial t) {
            if (event && event.signaledValue < t) event.signaledValue = t;
        }
        // The time-out, once kFeedbackBound has passed (every caller: the watchdog, a reader's wait, a range): each
        // serial in (through, s] still without an outcome becomes a failure, final, so no later call waits for it
        // again, and its late feedback is ignored. It closes the gaps and nothing else: a serial whose outcome is in
        // (up to `through`, or in `early`) is never closed or failed by it. through + 1 never has its outcome (report
        // takes in every known one as soon as the gap before it closes), so each step closes one gap, and report then
        // passes the outcomes already in after it. Under `mutex`.
        void close(SubmitSerial s) {
            while (through < s) {
                const SubmitSerial x = through + 1;
                fail(x, "submission " + std::to_string(x) + ": its commit feedback did not arrive within " +
                            std::to_string(bound.count()) + " ms, so its outcome is unknown");
                closed.insert(x);
                firstIn.erase(x);
                // Its GPU times that did not arrive stay unknown (0) for good: the bracket check refuses the
                // timestamps that need them, and no longer holds itself, and the tracking after it, open.
                if (auto t = tracked.find(x); t != tracked.end())
                    t->second.reported = uint32_t(t->second.times.size());
                report(x);
            }
        }
        // Waits, up to kFeedbackBound, until every serial up to s has its outcome (s has completed); then closes the
        // ones still without. True if any serial in (after, s] failed; with `first`, the first such failure. With
        // `firstDecides`, for one serial's outcome (after = s - 1, Device::wait), its first error decides it at once
        // (C1 K2.g): that outcome is final, and fail() keeps only the first error, already queued for the sink. A
        // range waits for every outcome in it, so each failure in it reaches the sink before failedBetween answers.
        bool outcomes(SubmitSerial after, SubmitSerial s, std::string* first = nullptr, bool firstDecides = false) {
            SubmitSerial raiseTo = 0;
            bool hit = false;
            {
                std::unique_lock lock(mutex);
                auto decided = [&] {
                    if (through >= s) return true;
                    if (!firstDecides) return false;
                    const auto f = failed.upper_bound(after);
                    return f != failed.end() && f->first <= s;
                };
                if (!decided()) {
                    const auto start = std::chrono::steady_clock::now();
                    if (!cv.wait_for(lock, bound, decided)) {
                        close(s);
                        raiseTo = through;
                    }
                    noteFeedbackDelay(std::chrono::steady_clock::now() - start);
                }
                const auto f = failed.upper_bound(after);
                hit = f != failed.end() && f->first <= s;
                if (hit && first) *first = f->second;
            }
            if (raiseTo) {
                raise(raiseTo);
                cv.notify_all();
            }
            return hit;
        }
        std::optional<std::string> outcome(SubmitSerial s) {
            std::string f;
            if (!outcomes(s - 1, s, &f, true)) return std::nullopt;
            return f;
        }
        // What readTimestamps' bracket check reads (settleBrackets). A submission that wrote timestamps commits a
        // piece per timestamp plus the last (submit), and every piece holds GPU work. Kept for a submission with
        // timestamps until they leave `timestamps` (collect), and for any other while one with timestamps committed
        // before it is not settled (it may have started inside that one's brackets).
        struct Tracked {
            SubmitSerial doneAtCommit = 0;  // the latest serial the GPU had completed when this one was committed
            double committedAt = 0;         // host time, in seconds, of its first commit
            uint32_t timestamps = 0;
            std::vector<std::pair<double, double>> times;  // each commit's GPU start and end (host time; 0 unknown)
            uint32_t reported = 0;                         // commits whose feedback arrived
            std::vector<bool> refused;                     // once settled: per timestamp
            bool settled = false;
        };
        std::map<SubmitSerial, Tracked> tracked;
    };
    std::shared_ptr<Feedback> feedback = std::make_shared<Feedback>();
    std::chrono::milliseconds feedbackWait{10'000};  // how long a drain waits (a test hook shortens it)
    // False when a feedback did not arrive within feedbackWait (reported).
    bool drainFeedback(SubmitSerial upTo) {
        std::vector<std::string> gpuErrors;
        bool arrived;
        {
            std::unique_lock lock(feedback->mutex);
            arrived = feedback->cv.wait_for(lock, feedbackWait, [&] { return feedback->through >= upTo; });
            gpuErrors.swap(feedback->gpuErrors);
        }
        for (const std::string& e : gpuErrors) errors.report("metal command buffer: %s", e.c_str());
        if (!arrived)
            errors.report("metal: commit feedback for submissions up to %llu did not arrive", (unsigned long long)upTo);
        return arrived;
    }
    bool failedBetween(SubmitSerial after, SubmitSerial through) override {
        if (through <= after) return false;
        settle(through);
        const bool hit = feedback->outcomes(after, through);
        if (hit) drainFeedback(0);
        return hit;
    }
    SubmitSerial lastSubmitted() const override { return lastSerial; }
    std::optional<std::string> failure(SubmitSerial s) override {
        std::optional<std::string> f = feedback->outcome(s);
        if (f) drainFeedback(0);  // its error reaches the sink before the caller learns of it
        if (f) *f = "metal command buffer: " + *f;
        return f;
    }
    void injectFailure(SubmitSerial s) override {
        {
            std::lock_guard lock(feedback->mutex);
            // Its first commit's feedback carries it (the handler), wherever that arrives among the submission's
            // commits; once that one is in, or the outcome is, it is marked now.
            if (feedback->reported(s) || feedback->firstIn.count(s))
                feedback->fail(s, "submission " + std::to_string(s) + ": injected failure");
            else
                feedback->injected.insert(s);
        }
        feedback->cv.notify_all();
    }
    Errors& errorSink() override { return errors; }
    // A refused upload (C1 K2.i; rhi.h, writeBuffer): the next submit commits nothing and its submission fails. Its
    // message.
    std::optional<std::string> refusedUpload;
    void refuseUpload(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char text[512];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(text, sizeof text, fmt, ap);
        va_end(ap);
        errors.report("%s", text);
        if (!refusedUpload) refusedUpload = text;
    }
    // A submission that runs nothing: failed, its outcome known at once (no commit, so no feedback to wait for).
    void failNothingRun(SubmitSerial s) {
        const std::string message = "submission " + std::to_string(s) + ": runs nothing: an upload it would have " +
                                    "carried was refused (" + *refusedUpload + ")";
        errors.report("metal: %s", message.c_str());
        SubmitSerial through;
        {
            std::lock_guard lock(feedback->mutex);
            feedback->failed.emplace(s, message);
            feedback->report(s);
            through = feedback->through;
        }
        if (through) feedback->raise(through);
        feedback->cv.notify_all();
    }
    std::vector<Buffer*> uploadReadbacks;  // readback buffers the queued uploads write (SyncState::uploadedBy)
    std::vector<Buffer*> uploadWholes;     // of those, the ones an upload writes all of (noteReadbackWrite)
    std::set<SubmitSerial> lostSignals;  // testing::loseCompletionSignal: submit signals no event for these
    // test::holdPiece: the queue waits on `event` reaching `value` before submission `serial`'s command buffer `piece`
    struct HeldPiece {
        SubmitSerial serial = 0;
        uint32_t piece = 0;
        id<MTLSharedEvent> event = nil;
        uint64_t value = 0;
        bool separate = false;  // an empty commit between the earlier piece's queue operations and the wait
    } heldPiece;
    void loseCompletionSignal(SubmitSerial s) override { lostSignals.insert(s); }
    void dropFeedback(SubmitSerial s) override {
        std::lock_guard lock(feedback->mutex);
        feedback->dropped.insert(s);
    }

    const Caps& caps() const override { return caps_; }
    void track(id<MTLAllocation> a) {
        [residency addAllocation:a];
        residencyDirty = true;
    }
    SubmitSerial nextSerial() const { return lastSerial + 1; }

    Texture* createTexture(const TextureDesc&) override;
    Texture* createTextureView(Texture*, const TextureViewDesc&) override;
    Texture* importTexture(const TextureDesc&, const ExternalImage&) override;
    Buffer* createBuffer(const BufferDesc&) override;
    ExportedMemory exportMemory(Buffer* b) override {
        errors.report("exportMemory: buffer '%s': Metal exports no memory (hand off an imported surface)",
                      b ? b->desc.label : "(null)");
        return {};
    }
    int exportTimeline() override {
        errors.report("exportTimeline: Metal hands off on the CPU, after completion");
        return -1;
    }
    PipelineCacheStats pipelineCacheStats() const override { return {cacheHits.load(), cacheMisses.load()}; }
    Sampler* createSampler(const SamplerDesc&) override;
    BindGroupLayout* createBindGroupLayout(const BindGroupLayoutDesc& d) override {
        if (!checkLayoutDesc(errors, d)) return nullptr;
        auto info = std::make_shared<LayoutInfo>();
        info->entries.assign(d.entries.begin(), d.entries.end());
        auto* l = new MtlLayout;
        l->info = std::move(info);
        return l;
    }
    BindGroup* createBindGroup(const BindGroupDesc&) override;
    ShaderModule* createShaderModule(const ShaderModuleDesc&) override;
    RenderPipeline* createRenderPipeline(const RenderPipelineDesc&) override;
    ComputePipeline* createComputePipeline(const ComputePipelineDesc&) override;

    void destroy(Texture* t) override {
        if (!t) return;
        auto* x = static_cast<MtlTex*>(t);
        if (x->sync.held || x->sync.reacquiring) {
            errors.report("destroy: texture '%s' is handed off (take it back and submit that first)", t->desc.label);
            return;
        }
        if (x->views) {
            errors.report("destroy: texture '%s' still has %u views (destroy them first)", t->desc.label, x->views);
            return;
        }
        if (x->root != x) {
            --x->root->views;
            garbage.push_back({nextSerial(), nil, x->tex});  // a view: no allocation of its own
        } else {
            if (x->imported) {
                livePlanes.erase(x->plane);
                retiredPlanes[x->plane] = {x->sync, x->encoderUse, nextSerial()};
            }
            garbage.push_back({nextSerial(), x->tex, nil});
        }
        delete x;
    }
    void destroy(Buffer* b) override {
        if (!b) return;
        auto* x = static_cast<MtlBuf*>(b);
        garbage.push_back({nextSerial(), x->buf, nil});
        if (open) std::erase(open->readbackWrites, b), std::erase(open->readbackWholes, b);
        std::erase(uploadReadbacks, b);
        std::erase(uploadWholes, b);
        delete x;
    }
    void destroy(Sampler* s) override {
        if (!s) return;
        auto* x = static_cast<MtlSamp*>(s);
        garbage.push_back({nextSerial(), nil, x->sampler});
        delete x;
    }
    void destroy(BindGroupLayout* l) override { delete static_cast<MtlLayout*>(l); }
    void destroy(BindGroup* g) override {
        if (!g) return;
        auto* x = static_cast<MtlGroup*>(g);
        // The arena range is reused only after the work that may read it completed.
        pendingRanges.push_back({nextSerial(), {x->offset, x->slots}});
        delete x;
    }
    std::deque<std::pair<SubmitSerial, std::pair<uint64_t, uint64_t>>> pendingRanges;
    void destroy(ShaderModule* m) override {
        if (!m) return;
        auto* x = static_cast<MtlModule*>(m);
        garbage.push_back({nextSerial(), nil, x->library});
        delete x;
    }
    void destroy(RenderPipeline* p) override {
        if (!p) return;
        auto* x = static_cast<MtlRPipe*>(p);
        garbage.push_back({nextSerial(), nil, x->state});
        delete x;
    }
    void destroy(ComputePipeline* p) override {
        if (!p) return;
        auto* x = static_cast<MtlCPipe*>(p);
        garbage.push_back({nextSerial(), nil, x->state});
        delete x;
    }

    // Copies an upload into the staging pool: the chunk and offset, or nil (the upload is refused).
    std::pair<id<MTLBuffer>, uint64_t> stage(const void* data, uint64_t size);
    void writeBuffer(Buffer*, uint64_t, const void*, uint64_t) override;
    void writeTexture(Texture*, const void*, uint32_t) override;

    CommandEncoder* beginCommands(Queue) override;
    SubmitSerial submit(CommandEncoder*) override;
    bool completed(SubmitSerial s) override { return s <= event.signaledValue; }
    // Without waiting, what is known of submission s's outcome (detail::confirmTables rests on both facts):
    // - Succeeded only once every command buffer of it ran: the event has passed s, and Feedback::report(s), which
    //   runs once the feedback of every one of its commits is in (a timestamp splits it into several), with no error
    //   in any (the first error of any commit fails it at once, before the others are in: Failed from then on).
    // - Never forgotten while the device lives: `through` only rises and `failed` only grows (a time-out fails a
    //   serial, final), so a submitted serial's outcome, once known, stays known; there is no unknown to answer (the
    //   test hook loseFeedbackFrom alone clears outcomes that arrived out of order).
    SettleOutcome outcome(SubmitSerial s) {
        const bool done = completed(s);
        std::lock_guard lock(feedback->mutex);
        if (feedback->failed.count(s)) return SettleOutcome::Failed;
        return done && feedback->reported(s) ? SettleOutcome::Succeeded : SettleOutcome::Pending;
    }
    void settle(SubmitSerial s) override {
        Pool pool;
        // The event reaches s by the queue's signal or, once every serial up to s has its outcome, from the CPU
        // (Feedback::raise), so a lost signal does not strand this. What can never reach it (a fault that loses both,
        // or a failed submission's later commits stranded behind a lost timestamp event) the watchdog ends.
        for (uint32_t waited = 1; ![event waitUntilSignaledValue:s timeoutMS:1000]; ++waited)
            if (waited % 60 == 0)
                std::fprintf(stderr, "[rhi][metal] still waiting for submission %llu\n", (unsigned long long)s);
    }
    // Completion, or the first error feedback of any of s's command buffers (C1 K2.g): a failed submission is known
    // before its other commits finish. The event is polled in short slices, which cost nothing while it is signalled
    // (the wait returns at once); the watchdog bounds the whole.
    void awaitOutcome(SubmitSerial s) override {
        Pool pool;
        for (uint32_t slices = 1; ![event waitUntilSignaledValue:s timeoutMS:2]; ++slices) {
            {
                std::lock_guard lock(feedback->mutex);
                if (feedback->failed.count(s)) return;
            }
            if (slices % 30000 == 0)
                std::fprintf(stderr, "[rhi][metal] still waiting for submission %llu\n", (unsigned long long)s);
        }
    }
    void notifyCompleted(SubmitSerial s, std::function<void(SubmitOutcome)> fn) override {
        Pool pool;
        std::shared_ptr<Feedback> fbState = feedback;  // the block may outlive the device
        [event notifyListener:listener
                      atValue:s
                        block:^(id<MTLSharedEvent>, uint64_t) {
                          // The failure reaches the sink at the device's next drain (errorCount, wait, destruction).
                          fn(fbState->outcome(s) ? SubmitOutcome::Failed : SubmitOutcome::Completed);
                        }];
    }
    void collect();

    const void* mapRead(Buffer* b) override {
        if (!b || !(b->desc.usage & kBufReadback)) {
            errors.report("mapRead: buffer '%s' was not created with readback usage", b ? b->desc.label : "(null)");
            return nullptr;
        }
        if (refuseRead(static_cast<MtlBuf*>(b)->sync, b->desc.label)) return nullptr;
        return static_cast<MtlBuf*>(b)->buf.contents;
    }
    bool readTimestamps(SubmitSerial s, std::span<uint64_t> out) override {
        Pool pool;
        std::fill(out.begin(), out.end(), 0);  // until read: a refused or unread entry reads 0 (rhi.h)
        if (!caps_.timestamps) return false;
        if (!completed(s)) {
            errors.report("readTimestamps: submission %llu has not completed", (unsigned long long)s);
            return false;
        }
        if (refuseTimestamps(s)) return false;
        collect();
        if (!timestamps.read(s, out)) {
            errors.report("readTimestamps: submission %llu has no %zu timestamps (or they expired)",
                          (unsigned long long)s, out.size());
            return false;
        }
        if (out.empty()) return true;
        // The bracket check (rhi.h, writeTimestamp), on the feedback of every submission that has completed. The
        // submission's own is kept as long as its timestamps are, so it is missing only when a feedback never
        // arrived, which drainFeedback has reported. A feedback that did not arrive is an error counted, so every entry
        // reads 0 (rhi.h), not kTimestampNotYet, nor the figures read above.
        if (!drainFeedback(std::min<SubmitSerial>(event.signaledValue, lastSerial))) {
            std::fill(out.begin(), out.end(), 0);
            return false;
        }
        settleBrackets();
        std::lock_guard lock(feedback->mutex);
        const auto t = feedback->tracked.find(s);
        if (t == feedback->tracked.end() || t->second.reported < t->second.times.size()) {
            std::fill(out.begin(), out.end(), 0);
            errors.report("readTimestamps: submission %llu: its command buffers' GPU times are missing, so its "
                          "timestamps' brackets cannot be checked",
                          (unsigned long long)s);
            return false;
        }
        // A refused timestamp is not an error of the device or the caller (rhi.h): it reads 0, and is not counted.
        // Until a later submission the check needs has completed, the others read kTimestampNotYet.
        const Feedback::Tracked& r = t->second;
        const std::vector<bool> refused = r.settled ? r.refused : brokenBrackets(r.times);
        bool all = true;
        for (size_t i = 0; i < out.size(); ++i)
            if (refused[i] || !r.settled) out[i] = refused[i] ? 0 : kTimestampNotYet, all = false;
        return all;
    }
    // Timestamp i ends piece i (submit): its bracket held if no command buffer committed after it, its submission's
    // or a later one's (`after`: their earliest start, 0 if one is unknown), started on the GPU before every piece up
    // to it had ended. Every piece holds GPU work, so a time of 0 is one Metal did not report, and a timestamp that
    // needs it is refused too. A start equal to an end is in order.
    static std::vector<bool> brokenBrackets(std::span<const std::pair<double, double>> pieces,
                                            double after = std::numeric_limits<double>::infinity()) {
        const size_t n = pieces.size();
        std::vector<double> laterStart(n, 0.0);  // the earliest start of a command buffer after piece i (0: unknown)
        double least = after;
        for (size_t j = n; j-- > 1;) {
            least = pieces[j].first > 0 && least > 0 ? std::min(least, pieces[j].first) : 0.0;
            laterStart[j - 1] = least;
        }
        std::vector<bool> broken(n - 1, false);
        double endSoFar = 0;  // the latest end of a piece up to i (-1: one is unknown)
        for (size_t i = 0; i + 1 < n; ++i) {
            endSoFar = pieces[i].second > 0 && endSoFar >= 0 ? std::max(endSoFar, pieces[i].second) : -1.0;
            broken[i] = endSoFar < 0 || laterStart[i] <= 0 || laterStart[i] < endSoFar;
        }
        return broken;
    }
    // Settles every submission with timestamps whose check can be made (readTimestamps). Once the GPU has completed
    // it, the work that may have started inside its brackets is known: its own later pieces, and the submissions
    // committed before it completed. When its last timestamp was written within kQueuedWaitHolds of its first commit,
    // none of its queued waits can have timed out before then, so no later submission started inside a bracket and
    // only its own pieces are checked; otherwise each such submission's feedback is needed first.
    void settleBrackets() {
        const SubmitSerial done = event.signaledValue;
        std::lock_guard lock(feedback->mutex);
        auto& all = feedback->tracked;
        SubmitSerial oldestOpen = ~SubmitSerial(0);
        unsettled = 0;
        for (auto it = all.begin(); it != all.end(); ++it) {
            Feedback::Tracked& r = it->second;
            if (!r.timestamps || r.settled) continue;
            const auto open = [&] {
                oldestOpen = std::min(oldestOpen, it->first);
                ++unsettled;
            };
            if (it->first > done || r.reported < r.times.size()) {
                open();
                continue;
            }
            double lastEnd = 0;
            for (uint32_t i = 0; i < r.timestamps; ++i) lastEnd = std::max(lastEnd, r.times[i].second);
            double after = std::numeric_limits<double>::infinity();
            if (!(lastEnd > 0 && lastEnd - r.committedAt < kQueuedWaitHolds)) {
                bool pending = false;
                for (auto later = std::next(it); later != all.end() && later->second.doneAtCommit < it->first;
                     ++later) {
                    if (later->second.reported < later->second.times.size()) {
                        pending = true;
                        break;
                    }
                    for (const auto& time : later->second.times)
                        after = time.first > 0 ? std::min(after, time.first) : 0.0;
                }
                if (pending) {
                    open();
                    continue;
                }
            }
            r.refused = brokenBrackets(r.times, after);
            r.settled = true;
        }
        // A submission without timestamps is kept only for those committed before it that are not settled.
        for (auto it = all.begin(); it != all.end() && it->first < oldestOpen;)
            it = it->second.timestamps ? std::next(it) : all.erase(it);
    }
    // Includes the GPU errors of every submission that has completed (waits for their feedback, never for the GPU).
    uint32_t errorCount() override {
        drainFeedback(std::min<SubmitSerial>(event.signaledValue, lastSerial));
        return errors.count();
    }
    SyncCounters syncCounters() const override {
        std::lock_guard lock(countersMutex);
        return counters;
    }
};

Errors& MtlEnc::errors() { return dev->errors; }

id<MTL4ArgumentTable> MtlDev::newTable(bool render, NSError** err) {
    MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
    ad.maxBufferBindCount = render ? 31 : kMaxBindGroups;  // render: the groups, then vertex buffers from slot 20
    ad.initializeBindings = YES;
    return [device newArgumentTableWithDescriptor:ad error:err];
}

id<MTL4ArgumentTable> MtlDev::passTable(bool render, const char* pass) {
    if (!apiValidation) return render ? renderTable : computeTable;
    NSError* err = nil;
    id<MTL4ArgumentTable> t = failTables > 0 ? (--failTables, nil) : newTable(render, &err);
    if (!t)  // the shared table would hide a slot the pass leaves unset, which the debug layer is there to catch
        errors.report("pass '%s': no argument table of its own under the debug layer (%s)", pass ? pass : "",
                      err ? err.localizedDescription.UTF8String : "allocation failed");
    return t;
}

bool MtlDev::init(const DeviceOptions& opt) {
    errors.sink = opt.onError;
    sync = opt.sync;
    device = MTLCreateSystemDefaultDevice();
    if (!device) {
        std::fprintf(stderr, "[rhi][metal] no Metal device in this session\n");
        return false;
    }
    if (![device supportsFamily:MTLGPUFamilyMetal4]) {
        std::fprintf(stderr, "[rhi][metal] %s does not support Metal 4\n", device.name.UTF8String);
        return false;
    }
    auto envOn = [](const char* v) { const char* x = std::getenv(v); return x && std::strcmp(x, "1") == 0; };
    apiValidation = envOn("MTL_DEBUG_LAYER");
    caps_.validation = apiValidation && envOn("MTL_SHADER_VALIDATION");
    {
        // Any validation layer, however it shows: a switch set to anything but 0 (Metal's own reading is looser than
        // envOn's), or a device wrapped in a debug class. A safety decision, apart from caps_.validation.
        auto envSet = [](const char* v) { const char* x = std::getenv(v); return x && *x && std::strcmp(x, "0") != 0; };
        const bool wrapped = std::strstr(NSStringFromClass([device class]).UTF8String, "Debug") != nullptr;
        freshCommandBuffers = apiValidation || envSet("MTL_DEBUG_LAYER") || envSet("MTL_SHADER_VALIDATION") || wrapped;
    }
    if (opt.validation && !caps_.validation)
        std::fprintf(stderr, "[rhi][metal] validation requested, but MTL_DEBUG_LAYER=1 and MTL_SHADER_VALIDATION=1 are "
                             "not both set for this process\n");
    NSError* err = nil;
    queue = [device newMTL4CommandQueue];
    MTL4CompilerDescriptor* cd = [MTL4CompilerDescriptor new];
    // Shader validation instruments every pipeline, and an archive of instrumented binaries does not load again
    // ("not compatible with current OS"): the cache is off under it. API validation alone (MTL_DEBUG_LAYER) keeps it.
    if (opt.pipelineCache && *opt.pipelineCache && !envOn("MTL_SHADER_VALIDATION")) {
        // One archive per GPU and OS build (pipeline binaries are not portable beyond them).
        std::string key = device.name.UTF8String;
        key += std::string("-") + NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String;
        for (char& c : key)
            if (!std::isalnum(static_cast<unsigned char>(c))) c = '-';
        cachePath = std::string(opt.pipelineCache) + "/metal-" + key + ".mtl4archive";
        NSURL* url = [NSURL fileURLWithPath:str(cachePath.c_str())];
        if ([NSFileManager.defaultManager fileExistsAtPath:url.path]) {
            archive = [device newArchiveWithURL:url error:&err];
            if (!archive)
                std::fprintf(stderr, "[rhi][metal] pipeline cache unreadable, ignored (error %ld)\n",
                             err ? long(err.code) : 0L);  // its description names the file
            err = nil;
            if (archive) {
                taskOptions = [MTL4CompilerTaskOptions new];
                taskOptions.lookupArchives = @[ archive ];
            }
        }
        MTL4PipelineDataSetSerializerDescriptor* sd = [MTL4PipelineDataSetSerializerDescriptor new];
        sd.configuration = MTL4PipelineDataSetSerializerConfigurationCaptureBinaries;
        serializer = [device newPipelineDataSetSerializerWithDescriptor:sd];
        cd.pipelineDataSetSerializer = serializer;
    }
    compiler = [device newCompilerWithDescriptor:cd error:&err];
    residency = [device newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
    if (!queue || !compiler || !residency) {
        std::fprintf(stderr, "[rhi][metal] queue, compiler or residency set: %s\n",
                     err ? err.localizedDescription.UTF8String : "failed");
        return false;
    }
    [queue addResidencySet:residency];
    event = [device newSharedEvent];
    feedback->event = event;
    watchdog = std::thread([this] { watch(); });
    // Each notification drains a pool, whatever Metal runs on the queue around the block.
    listener = [[MTLSharedEventListener alloc]
        initWithDispatchQueue:dispatch_queue_create("palladion.rhi.metal.completion",
                                                    dispatch_queue_attr_make_with_autorelease_frequency(
                                                        DISPATCH_QUEUE_SERIAL, DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM))];

    bindArena = [device newBufferWithLength:kBindArenaBytes options:MTLResourceStorageModeShared];
    bindArena.label = @"rhi bind groups";
    track(bindArena);
    renderTable = newTable(true, &err);
    computeTable = newTable(false, &err);
    if (!renderTable || !computeTable) {
        std::fprintf(stderr, "[rhi][metal] argument tables: %s\n", err ? err.localizedDescription.UTF8String : "failed");
        return false;
    }
    const uint64_t freq = [device queryTimestampFrequency];
    nsPerTick = freq ? 1e9 / double(freq) : 1.0;

    caps_.backend = Backend::Metal;
    caps_.adapter = device.name.UTF8String;
    caps_.driverVersion = std::string("macOS ") + NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String;
    caps_.timestamps = freq != 0;
    caps_.maxTimestampsPerSubmission = kTimestampsPerSubmission;
    caps_.maxTimestampsInFlight = kTimestampsInFlight;
    caps_.sampleCounts = 1u | ([device supportsTextureSampleCount:2] ? 2u : 0u) |
                         ([device supportsTextureSampleCount:4] ? 4u : 0u) |
                         ([device supportsTextureSampleCount:8] ? 8u : 0u);
    caps_.maxStorageBufferBindingSize = device.maxBufferLength;
    // Metal has no query for it. Apple's Metal feature set tables ("Maximum 2D texture width and height",
    // developer.apple.com/metal/Metal-Feature-Set-Tables.pdf, as of 2026-12) give 16384 px for Apple3 to Apple9, and
    // every Metal 4 GPU is Apple7 or later (the manifest requires it). They give Apple10 and Apple11 32768 px, which is
    // not claimed: no device we have is one, so it is untested, and a figure too large costs more than one too small (a
    // larger descriptor fails Metal's own assertion, which ends the process: 16385 on the M1 Max).
    caps_.maxTextureDimension2D = 16384;
    caps_.postDepthCoverage = true;  // [[sample_mask, post_depth_coverage]] on every Metal 4 (Apple silicon) GPU
    caps_.tileMemory = [device supportsFamily:MTLGPUFamilyApple4];
    caps_.externalImages = true;
    caps_.subgroupSize = 32;  // a SIMD group on every Apple GPU
    caps_.maxArrayCount = 1u << 16;
    caps_.spirvCrossMsl = opt.spirvCrossMsl;
    return checkManifest();
}

// The capability manifest (Caps::manifest): what the renderer's passes need of the device, checked; what else differs
// by device, recorded.
bool MtlDev::checkManifest() {
    bool ok = true;
    auto entry = [&](const char* name, std::string value, bool required, bool have) {
        caps_.manifest.emplace_back(name, value);
        if (required && !have) {
            std::fprintf(stderr, "[rhi][metal] %s lacks %s (%s)\n", caps_.adapter.c_str(), name, value.c_str());
            ok = false;
        }
    };
    auto yes = [](bool b) { return std::string(b ? "yes" : "no"); };
    const bool apple7 = [device supportsFamily:MTLGPUFamilyApple7];
    entry("family.metal4", "yes", true, true);
    entry("family.apple7", yes(apple7), true, apple7);
    entry("family.apple8", yes([device supportsFamily:MTLGPUFamilyApple8]), false, true);
    entry("family.apple9", yes([device supportsFamily:MTLGPUFamilyApple9]), false, true);
    entry("family.apple10", yes([device supportsFamily:MTLGPUFamilyApple10]), false, true);
    entry("samples.4x", yes(caps_.sampleCounts & 4), true, caps_.sampleCounts & 4);
    entry("samples.8x", yes(caps_.sampleCounts & 8), false, true);
    // The standard 4x positions (Vulkan's "standard sample locations"), which the shaders rely on.
    static const float kStd[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    MTLSamplePosition pos[4] = {};
    bool standard = caps_.sampleCounts & 4;
    if (standard) [device getDefaultSamplePositions:pos count:4];
    std::string positions;
    for (int i = 0; i < 4; ++i) {
        standard = standard && pos[i].x == kStd[i][0] && pos[i].y == kStd[i][1];
        char b[48];
        std::snprintf(b, sizeof b, "%s(%g,%g)", i ? " " : "", double(pos[i].x), double(pos[i].y));
        positions += b;
    }
    entry("samples.4x.standard_positions", positions, true, standard);
    entry("tile_pipelines", yes(caps_.tileMemory), true, caps_.tileMemory);
    entry("raster_order_groups", yes(device.areRasterOrderGroupsSupported), true, device.areRasterOrderGroupsSupported);
    entry("post_depth_coverage", "yes", true, true);
    entry("simd_group_size", std::to_string(caps_.subgroupSize), true, true);
    entry("simd_group_functions", yes(apple7), true, apple7);
    entry("argument_buffers.tier", device.argumentBuffersSupport == MTLArgumentBuffersTier2 ? "2" : "1", true,
          device.argumentBuffersSupport == MTLArgumentBuffersTier2);
    entry("max_threadgroup_memory", std::to_string(device.maxThreadgroupMemoryLength), false, true);
    entry("max_buffer_length", std::to_string(device.maxBufferLength), false, true);
    entry("max_texture_dimension_2d", std::to_string(caps_.maxTextureDimension2D), false, true);
    entry("unified_memory", yes(device.hasUnifiedMemory), false, true);
    entry("timestamps", yes(caps_.timestamps), false, true);
    entry("iosurface_import", "yes", false, true);
    entry("shader_route", caps_.spirvCrossMsl ? "spirv-cross" : "slang", false, true);
    // What validation the environment turned on: "api+shader" (Caps::validation), "api" (the debug layer alone), "off".
    entry("validation", caps_.validation ? "api+shader" : apiValidation ? "api" : "off", false, true);
    // For timing, include a wrapped device and shader-only instrumentation
    // without changing the battery's validation contract above.
    const auto instrumented = [](const char* key) {
        const char* value = std::getenv(key);
        return value && *value && std::strcmp(value, "0") != 0;
    };
    const bool api = instrumented("MTL_DEBUG_LAYER") || [NSStringFromClass([device class]) containsString:@"Debug"];
    const bool shader = instrumented("MTL_SHADER_VALIDATION");
    entry("validation_layers", api ? (shader ? "api+shader" : "api") : (shader ? "shader" : "off"), false, true);
    return ok;
}

MTLTextureType textureType(TextureDimension dim, uint32_t samples) {
    switch (dim) {
        case TextureDimension::D2: return samples > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
        case TextureDimension::D2Array: return MTLTextureType2DArray;
        case TextureDimension::Cube: break;
    }
    return MTLTextureTypeCube;
}
MTLTextureUsage textureUsage(uint32_t usage) {
    MTLTextureUsage u = 0;
    if (usage & kTexRenderAttachment) u |= MTLTextureUsageRenderTarget;
    if (usage & (kTexSampled | kTexStorage)) u |= MTLTextureUsageShaderRead;
    if (usage & kTexStorage) u |= MTLTextureUsageShaderWrite;
    return u;
}

Texture* MtlDev::createTexture(const TextureDesc& d) {
    Pool pool;
    if (!checkTextureDesc(errors, d, caps_)) return nullptr;
    MTLTextureDescriptor* td = [MTLTextureDescriptor new];
    td.textureType = textureType(d.dimension, d.sampleCount);
    td.pixelFormat = toMtl(d.format);
    td.width = d.width;
    td.height = d.height;
    td.sampleCount = d.sampleCount;
    td.mipmapLevelCount = d.mipLevels;
    td.arrayLength = d.dimension == TextureDimension::D2Array ? d.arrayLayers : 1;
    td.usage = textureUsage(d.usage);
    td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td];
    if (!tex) {
        errors.report("texture '%s': creation failed", d.label);
        return nullptr;
    }
    tex.label = str(d.label);
    track(tex);
    auto* t = new MtlTex;
    t->desc = d;
    t->tex = tex;
    return t;
}

Texture* MtlDev::createTextureView(Texture* parent, const TextureViewDesc& v) {
    Pool pool;
    auto* p = static_cast<MtlTex*>(parent);
    if (!p || !checkTextureViewDesc(errors, *p, v)) return nullptr;
    id<MTLTexture> view = [p->tex newTextureViewWithPixelFormat:p->tex.pixelFormat
                                                    textureType:textureType(v.dimension, p->desc.sampleCount)
                                                         levels:NSMakeRange(v.baseMip, v.mipLevels)
                                                         slices:NSMakeRange(v.baseLayer, v.arrayLayers)];
    if (!view) {
        errors.report("texture view '%s': creation failed", v.label);
        return nullptr;
    }
    view.label = str(v.label);
    auto* t = new MtlTex;
    t->desc = viewDesc(*p, v);
    t->root = p;
    t->baseMip = v.baseMip;
    t->baseLayer = v.baseLayer;
    t->tex = view;
    ++p->views;
    return t;
}

Texture* MtlDev::importTexture(const TextureDesc& d, const ExternalImage& e) {
    Pool pool;
    auto surface = static_cast<IOSurfaceRef>(e.ioSurface);
    if (!checkTextureDesc(errors, d, caps_)) return nullptr;
    const size_t planes = surface ? IOSurfaceGetPlaneCount(surface) : 0;
    const size_t w = !surface ? 0 : planes ? IOSurfaceGetWidthOfPlane(surface, e.plane) : IOSurfaceGetWidth(surface);
    const size_t h = !surface ? 0 : planes ? IOSurfaceGetHeightOfPlane(surface, e.plane) : IOSurfaceGetHeight(surface);
    if (!surface || e.plane >= std::max<size_t>(planes, 1) || d.sampleCount != 1 || d.mipLevels != 1 ||
        d.dimension != TextureDimension::D2 || w != d.width || h != d.height) {
        errors.report("importTexture '%s': needs an IOSurface plane of the texture's size (%ux%u), one sample, one mip",
                      d.label, d.width, d.height);
        return nullptr;
    }
    const std::pair<IOSurfaceID, uint32_t> key{IOSurfaceGetID(surface), e.plane};
    if (auto live = livePlanes.find(key); live != livePlanes.end()) {
        errors.report("importTexture '%s': plane %u of this surface is already imported as '%s' (one texture per "
                      "plane at a time)", d.label, e.plane, live->second->desc.label);
        return nullptr;
    }
    MTLTextureDescriptor* td = [MTLTextureDescriptor new];
    td.textureType = MTLTextureType2D;
    td.pixelFormat = toMtl(d.format);
    td.width = d.width;
    td.height = d.height;
    td.usage = textureUsage(d.usage);
    td.storageMode = MTLStorageModeShared;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td iosurface:surface plane:e.plane];
    if (!tex) {
        errors.report("importTexture '%s': Metal refused the surface's format or usage", d.label);
        return nullptr;
    }
    tex.label = str(d.label);
    track(tex);
    auto* t = new MtlTex;
    t->desc = d;
    t->tex = tex;
    t->imported = true;
    t->plane = key;
    if (auto r = retiredPlanes.find(key); r != retiredPlanes.end()) {
        t->sync = r->second.sync;
        t->encoderUse = r->second.encoderUse;
        retiredPlanes.erase(r);
    }
    livePlanes[key] = t;
    return t;
}

Buffer* MtlDev::createBuffer(const BufferDesc& d) {
    Pool pool;
    if (!checkBufferDesc(errors, d)) return nullptr;
    // Unified memory: shared storage serves uploads, GPU use and readback alike.
    id<MTLBuffer> buf = [device newBufferWithLength:d.size options:MTLResourceStorageModeShared];
    if (!buf) {
        errors.report("buffer '%s' (%llu bytes): creation failed", d.label, (unsigned long long)d.size);
        return nullptr;
    }
    buf.label = str(d.label);
    track(buf);
    auto* b = new MtlBuf;
    b->desc = d;
    b->buf = buf;
    return b;
}

Sampler* MtlDev::createSampler(const SamplerDesc& d) {
    Pool pool;
    if (!checkSamplerDesc(errors, d)) return nullptr;
    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = d.minFilter == Filter::Linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
    sd.magFilter = d.magFilter == Filter::Linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
    auto mode = [](AddressMode m) {
        return m == AddressMode::Repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
    };
    sd.sAddressMode = mode(d.addressU);
    sd.tAddressMode = mode(d.addressV);
    sd.rAddressMode = mode(d.addressW);
    sd.mipFilter = d.mipFilter == Filter::Linear ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNearest;
    sd.lodMinClamp = d.minLod;
    sd.lodMaxClamp = d.maxLod;
    if (d.comparison) sd.compareFunction = toMtl(d.compare);
    sd.supportArgumentBuffers = YES;  // referenced through its MTLResourceID
    sd.label = str(d.label);
    auto* s = new MtlSamp;
    s->sampler = [device newSamplerStateWithDescriptor:sd];
    return s;
}

BindGroup* MtlDev::createBindGroup(const BindGroupDesc& d) {
    Pool pool;
    auto* g = new MtlGroup;
    if (!fillGroup(errors, d, g, caps_.maxArrayCount)) {
        delete g;
        return nullptr;
    }
    const uint32_t slots = argumentSlots(*g->layout);
    collect();
    auto it = std::find_if(freeBindRanges.begin(), freeBindRanges.end(), [&](auto& r) { return r.second >= slots; });
    if (it != freeBindRanges.end()) {  // the first that fits; the rest of it stays free
        g->offset = it->first;
        const uint64_t rest = it->second - slots;
        freeBindRanges.erase(it);
        if (rest) freeBindRanges[g->offset + uint64_t(slots) * 8] = rest;
    } else {
        if (bindArenaUsed + uint64_t(slots) * 8 > kBindArenaBytes) {
            errors.report("bind group '%s': the bind-group arena is full", d.label);
            delete g;
            return nullptr;
        }
        g->offset = bindArenaUsed;
        bindArenaUsed += uint64_t(slots) * 8;
    }
    g->slots = slots;
    auto* p = reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(bindArena.contents) + g->offset);
    std::memset(p, 0, size_t(slots) * 8);
    for (const BindGroupEntry& e : d.entries) {
        const uint32_t slot = argumentSlot(*g->layout, e.binding) + e.arrayElement;
        if (e.buffer)
            p[slot] = static_cast<MtlBuf*>(e.buffer)->buf.gpuAddress + e.offset;
        else if (e.texture)
            p[slot] = static_cast<MtlTex*>(e.texture)->tex.gpuResourceID._impl;
        else if (e.sampler)
            p[slot] = static_cast<MtlSamp*>(e.sampler)->sampler.gpuResourceID._impl;
    }
    g->address = bindArena.gpuAddress + g->offset;
    markTables(*g, stateOf);  // only once the group exists: a refused group freezes nothing
    return g;
}

ShaderModule* MtlDev::createShaderModule(const ShaderModuleDesc& d) {
    Pool pool;
    const bool perEntry = !d.codePerEntry.empty();
    if (perEntry ? d.codePerEntry.size() != d.entryPoints.size() : d.code.empty()) {
        errors.report("shader module '%s': no Metal Shading Language for this backend (a //! targets spirv module)",
                      d.label);
        return nullptr;
    }
    auto compile = [&](std::string_view text, const char* name) -> id<MTLLibrary> {
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
        MTLCompileOptions* co = [MTLCompileOptions new];
        co.mathMode = MTLMathModeSafe;  // results must not depend on reassociation
        co.preserveInvariance = YES;
        ld.options = co;
        ld.name = str(name);
        NSError* err = nil;
        id<MTLLibrary> lib = [compiler newLibraryWithDescriptor:ld error:&err];
        if (!lib)
            errors.report("shader module '%s' does not compile: %s", name,
                          err ? err.localizedDescription.UTF8String : "unknown");
        return lib;
    };
    auto* m = new MtlModule;
    if (perEntry) {
        for (size_t i = 0; i < d.entryPoints.size(); ++i) {
            const std::string name = std::string(d.label) + "." + d.entryPoints[i].name;
            id<MTLLibrary> lib = compile(d.codePerEntry[i], name.c_str());
            if (!lib) {
                delete m;
                return nullptr;
            }
            m->entryLibraries.push_back(lib);
        }
    } else {
        m->library = compile(std::string_view(reinterpret_cast<const char*>(d.code.data()), d.code.size()), d.label);
        if (!m->library) {
            delete m;
            return nullptr;
        }
    }
    m->copyEntries(d.entryPoints);
    return m;
}

MTL4LibraryFunctionDescriptor* function(MtlModule* m, const char* name) {
    MTL4LibraryFunctionDescriptor* f = [MTL4LibraryFunctionDescriptor new];
    f.library = m->libraryOf(name);
    f.name = str(name);
    return f;
}

RenderPipeline* MtlDev::createRenderPipeline(const RenderPipelineDesc& d) {
    Pool pool;
    auto* vs = static_cast<MtlModule*>(d.vertex.module);
    auto* fs = static_cast<MtlModule*>(d.fragment.module);
    const ShaderEntryPoint* ve = vs ? vs->find(d.vertex.entryPoint) : nullptr;
    const ShaderEntryPoint* fe = fs ? fs->find(d.fragment.entryPoint) : nullptr;
    if (!ve || ve->stage != kStageVertex || (fs && (!fe || fe->stage != kStageFragment)) ||
        d.bindGroupLayouts.size() > kMaxBindGroups || d.vertexBuffers.size() > kMaxVertexBuffers) {
        errors.report("render pipeline '%s': entry points not found in their modules, or too many groups or buffers",
                      d.label);
        return nullptr;
    }
    if (!checkEntryBindings(errors, d.label, *ve, d.bindGroupLayouts) ||
        (fe && !checkEntryBindings(errors, d.label, *fe, d.bindGroupLayouts)))
        return nullptr;
    MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
    pd.label = str(d.label);
    pd.vertexFunctionDescriptor = function(vs, d.vertex.entryPoint);
    if (fs) pd.fragmentFunctionDescriptor = function(fs, d.fragment.entryPoint);
    pd.rasterSampleCount = d.sampleCount;
    pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
    if (!d.vertexBuffers.empty()) {
        MTLVertexDescriptor* vd = [MTLVertexDescriptor new];
        for (uint32_t i = 0; i < d.vertexBuffers.size(); ++i) {
            const VertexBufferLayout& l = d.vertexBuffers[i];
            const NSUInteger slot = kVertexSlotBase + i;
            vd.layouts[slot].stride = l.stride;
            vd.layouts[slot].stepFunction =
                l.stepMode == StepMode::Instance ? MTLVertexStepFunctionPerInstance : MTLVertexStepFunctionPerVertex;
            vd.layouts[slot].stepRate = 1;
            for (const VertexAttribute& a : l.attributes) {
                vd.attributes[a.location].format = toMtl(a.format);
                vd.attributes[a.location].offset = a.offset;
                vd.attributes[a.location].bufferIndex = slot;
            }
        }
        pd.vertexDescriptor = vd;
    }
    for (uint32_t i = 0; i < d.colorTargets.size(); ++i) {
        const ColorTargetState& c = d.colorTargets[i];
        MTL4RenderPipelineColorAttachmentDescriptor* a = pd.colorAttachments[i];
        a.pixelFormat = toMtl(c.format);
        a.blendingState = c.blendEnabled ? MTL4BlendStateEnabled : MTL4BlendStateDisabled;
        a.sourceRGBBlendFactor = toMtl(c.color.src);
        a.destinationRGBBlendFactor = toMtl(c.color.dst);
        a.rgbBlendOperation = toMtl(c.color.op);
        a.sourceAlphaBlendFactor = toMtl(c.alpha.src);
        a.destinationAlphaBlendFactor = toMtl(c.alpha.dst);
        a.alphaBlendOperation = toMtl(c.alpha.op);
        MTLColorWriteMask wm = MTLColorWriteMaskNone;
        if (c.writeMask & 1) wm |= MTLColorWriteMaskRed;
        if (c.writeMask & 2) wm |= MTLColorWriteMaskGreen;
        if (c.writeMask & 4) wm |= MTLColorWriteMaskBlue;
        if (c.writeMask & 8) wm |= MTLColorWriteMaskAlpha;
        a.writeMask = wm;
    }
    NSError* err = nil;
    if (serializer)
        ++([archive newRenderPipelineStateWithDescriptor:pd error:nil] ? cacheHits : cacheMisses);
    id<MTLRenderPipelineState> state = [compiler newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:taskOptions
                                                                                error:&err];
    if (!state) {
        errors.report("render pipeline '%s' rejected: %s", d.label, err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    auto* p = new MtlRPipe;
    p->state = state;
    p->layouts = layoutRefs(d.bindGroupLayouts);
    for (const VertexBufferLayout& l : d.vertexBuffers) p->vertexStrides.push_back(l.stride);
    p->sampleCount = d.sampleCount;
    p->depthWrite = d.depth.format != Format::Undefined && d.depth.writeEnabled;
    p->usedGroups = usedGroups(*ve) | (fe ? usedGroups(*fe) : 0u);
    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    if (d.depth.format != Format::Undefined) {
        dd.depthCompareFunction = toMtl(d.depth.compare);
        dd.depthWriteEnabled = d.depth.writeEnabled;
    }
    p->depth = [device newDepthStencilStateWithDescriptor:dd];
    p->cull = d.cullMode == CullMode::None ? MTLCullModeNone : d.cullMode == CullMode::Back ? MTLCullModeBack : MTLCullModeFront;
    p->depthBias = d.depth.depthBias;
    p->depthBiasSlope = d.depth.depthBiasSlopeScale;
    p->depthBiasClamp = d.depth.depthBiasClamp;
    return p;
}

ComputePipeline* MtlDev::createComputePipeline(const ComputePipelineDesc& d) {
    Pool pool;
    auto* cs = static_cast<MtlModule*>(d.compute.module);
    const ShaderEntryPoint* e = cs ? cs->find(d.compute.entryPoint) : nullptr;
    if (!e || e->stage != kStageCompute || d.bindGroupLayouts.size() > kMaxBindGroups) {
        errors.report("compute pipeline '%s': no compute entry point '%s' in its module", d.label, d.compute.entryPoint);
        return nullptr;
    }
    if (!checkEntryBindings(errors, d.label, *e, d.bindGroupLayouts)) return nullptr;
    MTL4ComputePipelineDescriptor* pd = [MTL4ComputePipelineDescriptor new];
    pd.label = str(d.label);
    pd.computeFunctionDescriptor = function(cs, d.compute.entryPoint);
    NSError* err = nil;
    if (serializer)
        ++([archive newComputePipelineStateWithDescriptor:pd error:nil] ? cacheHits : cacheMisses);
    id<MTLComputePipelineState> state = [compiler newComputePipelineStateWithDescriptor:pd
                                                                   compilerTaskOptions:taskOptions
                                                                                 error:&err];
    if (!state) {
        errors.report("compute pipeline '%s' rejected: %s", d.label, err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    auto* p = new MtlCPipe;
    p->state = state;
    p->layouts = layoutRefs(d.bindGroupLayouts);
    p->usedGroups = usedGroups(*e);
    p->threads = MTLSizeMake(e->threadsPerGroup[0], e->threadsPerGroup[1], e->threadsPerGroup[2]);
    return p;
}

// ---------------------------------------------------------------------------------------------------------------------
// Uploads and submission
// ---------------------------------------------------------------------------------------------------------------------

bool MtlDev::allocStaging(StagingChunk& c, uint64_t request) {
    if (stagingAllocationFails()) return false;  // testing::failStagingAllocations
    if (c.size > device.maxBufferLength) c.size = request;  // the rounding, not the request, is over
    if (c.size > device.maxBufferLength) return false;
    id<MTLBuffer> b = [device newBufferWithLength:c.size options:MTLResourceStorageModeShared];
    if (!b) return false;
    b.label = @"rhi upload staging";
    track(b);
    c.native = b;
    c.mapped = static_cast<uint8_t*>(b.contents);
    c.bytes = b.allocatedSize;
    tally([&](SyncCounters& k) { ++k.stagingChunks, k.stagingBytesHeld += c.bytes; });
    return true;
}

void MtlDev::releaseStaging(StagingChunk& c) {
    [residency removeAllocation:c.native];
    residencyDirty = true;
    c.native = nil;
    tally([&](SyncCounters& k) { ++k.stagingChunksFreed, k.stagingBytesHeld -= c.bytes; });
}

std::pair<id<MTLBuffer>, uint64_t> MtlDev::stage(const void* data, uint64_t size) {
    const uint64_t aligned = (size + 15) & ~uint64_t(15);
    if (!staging.fits(aligned)) collect();
    const auto slice = staging.take(
        aligned,
        [&](StagingChunk& c, uint64_t request, bool retry) {
            // The chunks just released leave the residency set only when it is committed: commit it before trying
            // again, so their memory can back the new chunk. Every chunk removed was read only by completed work.
            if (retry && residencyDirty) {
                [residency commit];
                residencyDirty = false;
            }
            return allocStaging(c, request);
        },
        [&](StagingChunk& c) { releaseStaging(c); });
    if (!slice.chunk) return {nil, 0};
    std::memcpy(slice.chunk->mapped + slice.offset, data, size);
    return {slice.chunk->native, slice.offset};
}

void MtlDev::addUpload(Upload u, const Use& use, SyncState& st) {
    u.after = {};
    if (!oracle()) {
        if (!uploadBatch) uploadBatch = ++encoderIds;
        UploadSync one;
        deriveUpload(one, use, uploadBatch, open ? open->encoderId : 0, noLayouts, st, ordering(0));
        for (const Dependency& m : one.leading.memory) uploadSync.leading.add(m);
        uploadSync.trailing.merge(one.trailing);
        u.after = one.intra;
    }
    uploads.push_back(u);
}

void MtlDev::writeBuffer(Buffer* b, uint64_t offset, const void* data, uint64_t size) {
    Pool pool;
    if (!checkWriteBuffer(errors, b, offset, size) || size == 0) return;
    auto* x = static_cast<MtlBuf*>(b);
    if (!checkUploadTarget(errors, x->sync, b->desc.label)) return;
    // With nothing in flight and no upload queued, shared memory is written directly.
    if (uploads.empty() && completed(lastSerial)) {
        std::memcpy(static_cast<uint8_t*>(x->buf.contents) + offset, data, size);
        // A CPU write, not a GPU one: when it covers the whole buffer, nothing a failed submission wrote is left.
        if (offset == 0 && size == b->desc.size) x->sync.writtenBy = x->sync.uploadedBy = x->sync.coveredFrom = 0;
        return;
    }
    auto [chunk, chunkOffset] = stage(data, size);
    if (!chunk) {
        refuseUpload("writeBuffer: buffer '%s': the upload of %llu bytes is refused, its staging memory not allocated",
                     b->desc.label, (unsigned long long)size);
        return;
    }
    addUpload({chunk, chunkOffset, x->buf, nil, 0, 0, offset, size, 0, 0, 0, {}}, uploadUse(b), x->sync);
    if ((b->desc.usage & kBufReadback) && std::find(uploadReadbacks.begin(), uploadReadbacks.end(), b) == uploadReadbacks.end())
        uploadReadbacks.push_back(b);
    if ((b->desc.usage & kBufReadback) && offset == 0 && size == b->desc.size) uploadWholes.push_back(b);
}

void MtlDev::writeTexture(Texture* t, const void* data, uint32_t bytesPerRow) {
    Pool pool;
    if (!checkWriteTexture(errors, t, bytesPerRow)) return;
    auto* v = static_cast<MtlTex*>(t);
    auto* x = static_cast<MtlTex*>(v->root);
    if (!checkUploadTarget(errors, x->sync, t->desc.label)) return;
    if (open && x->encoderUse == open->encoderId) {
        errors.report("writeTexture: texture '%s' is already used by the encoder being recorded", t->desc.label);
        return;
    }
    const uint64_t size = uint64_t(bytesPerRow) * t->desc.height;
    auto [chunk, chunkOffset] = stage(data, size);
    if (!chunk) {
        refuseUpload("writeTexture: texture '%s': the upload of %llu bytes is refused, its staging memory not "
                     "allocated", t->desc.label, (unsigned long long)size);
        return;
    }
    addUpload({chunk, chunkOffset, nil, x->tex, v->baseMip, v->baseLayer, 0, size, bytesPerRow, t->desc.width,
               t->desc.height, {}},
              uploadUse(t), x->sync);
}

CommandEncoder* MtlDev::beginCommands(Queue queue) {
    Pool pool;
    if (open) {
        errors.report("beginCommands while another encoder is being recorded (submit it first)");
        return nullptr;
    }
    collect();
    auto* e = new MtlEnc;
    e->dev = this;
    e->encoderId = ++encoderIds;
    e->cmdId = ++encoderIds;
    e->copyOnly = queue == Queue::Copy;
    e->rp.enc = e;
    e->cp.enc = e;
    e->allocator = takeAllocator();
    e->cmd = takeCommandBuffer();
    begin(e->cmd, e->allocator);
    open = e;
    return e;
}

SubmitSerial MtlDev::submit(CommandEncoder* ce) {
    Pool pool;
    auto* e = static_cast<MtlEnc*>(ce);
    if (!e || e != open) {
        errors.report("submit of an encoder this device is not recording");
        return 0;
    }
    if (e->rules.active()) {
        errors.report("submit with pass '%s' still open", e->rules.label());
        e->closePass();
    }
    // Tracked for the bracket check (settleBrackets): a submission with timestamps, and any other while one with
    // timestamps is not settled. Its last command buffer gets GPU work of its own, so every commit's feedback carries
    // GPU times.
    // An upload refused since the last submit (C1 K2.i): this submission commits nothing (neither the uploads nor the
    // encoder's command buffers) and fails; the queue still signals its serial after the work before it.
    const bool nothingRun = refusedUpload.has_value();
    const bool track = !nothingRun && (!e->ended.empty() || unsettled > 0);
    if (track) {
        id<MTL4ComputeCommandEncoder> ce = [e->cmd computeCommandEncoder];
        ce.label = @"rhi timestamp tail";
        [ce setComputePipelineState:tsWait];
        [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [ce endEncoding];
    }
    [e->cmd endCommandBuffer];
    const SubmitSerial serial = ++lastSerial;
    id<MTL4CommandBuffer> cmds[2];  // the next commit's: the uploads' and one of the encoder's
    NSUInteger count = 0;
    id<MTL4CommandAllocator> uploadAllocator = nil;
    std::vector<id<MTL4CommandBuffer>> kept;  // under validation, its committed command buffers (Pending)
    if (!uploads.empty() && nothingRun) {
        uploads.clear();
        for (Buffer* b : uploadReadbacks) {  // they would have ridden this one
            static_cast<MtlBuf*>(b)->sync.uploadedBy = serial;
            noteReadbackWrite(static_cast<MtlBuf*>(b)->sync, serial, std::ranges::find(uploadWholes, b) != uploadWholes.end());
        }
        uploadReadbacks.clear();
        uploadWholes.clear();
        uploadBatch = 0;
        uploadSync = {};
        staging.submitted(serial);
    } else if (!uploads.empty()) {
        uploadAllocator = takeAllocator();
        id<MTL4CommandBuffer> uc = takeCommandBuffer();
        begin(uc, uploadAllocator);
        id<MTL4ComputeCommandEncoder> be = [uc computeCommandEncoder];
        be.label = @"rhi uploads";
        tally([](SyncCounters& k) { ++k.stagedSubmissions; });
        if (oracle()) {
            [be barrierAfterQueueStages:kWriterStages beforeStages:MTLStageBlit visibilityOptions:MTL4VisibilityOptionDevice];
            tally([](SyncCounters& k) { ++k.barriers, ++k.fullBarriers; });
        } else {
            plan(uploadSync.leading).encode(be);
        }
        const bool dropped = sync == SyncMode::DropBarriers;
        for (size_t i = 0; i < uploads.size(); ++i) {
            const Upload& u = uploads[i];
            if (!oracle()) {
                // Within the uploads' encoder (a queue barrier would order only earlier encoders' work); the set's
                // producers of earlier submissions are ordered before every copy by the leading barrier already.
                Derived after;
                if (u.after.srcStages) after.add(u.after);
                if (const MtlBarrier b = plan(after); b.after)
                    [be barrierAfterEncoderStages:b.after
                              beforeEncoderStages:b.before
                                visibilityOptions:b.visible ? MTL4VisibilityOptionDevice : MTL4VisibilityOptionNone];
            } else {
                // A later upload overlapping an earlier one (a buffer range, or the same whole texture) waits for it.
                bool after = false;
                for (size_t j = 0; j < i && !after; ++j)
                    after = (u.buffer && uploads[j].buffer == u.buffer && uploads[j].offset < u.offset + u.size &&
                             u.offset < uploads[j].offset + uploads[j].size) ||
                            (u.texture && uploads[j].texture == u.texture && uploads[j].level == u.level &&
                             uploads[j].slice == u.slice);
                if (after) {
                    [be barrierAfterEncoderStages:MTLStageBlit
                              beforeEncoderStages:MTLStageBlit
                                visibilityOptions:MTL4VisibilityOptionDevice];
                    tally([](SyncCounters& k) { ++k.barriers, ++k.memoryDependencies; });
                }
            }
            if (u.buffer)
                [be copyFromBuffer:u.staging sourceOffset:u.stagingOffset toBuffer:u.buffer destinationOffset:u.offset size:u.size];
            else
                [be copyFromBuffer:u.staging
                           sourceOffset:u.stagingOffset
                      sourceBytesPerRow:u.bytesPerRow
                    sourceBytesPerImage:u.size
                             sourceSize:MTLSizeMake(u.width, u.height, 1)
                              toTexture:u.texture
                       destinationSlice:u.slice
                       destinationLevel:u.level
                      destinationOrigin:MTLOriginMake(0, 0, 0)];
        }
        // Before the open encoder's earlier uses of what was uploaded (they run after the uploads).
        if (!oracle() && !dropped && uploadSync.trailing.srcStages) {
            [be barrierAfterStages:mtlStages(uploadSync.trailing.srcStages)
                 beforeQueueStages:mtlStages(uploadSync.trailing.dstStages)
                 visibilityOptions:MTL4VisibilityOptionDevice];
            tally([](SyncCounters& k) { ++k.barriers, ++k.memoryDependencies; });
        }
        [be endEncoding];
        [uc endCommandBuffer];
        uploads.clear();
        for (Buffer* b : uploadReadbacks) {  // they ride this one
            static_cast<MtlBuf*>(b)->sync.uploadedBy = serial;
            noteReadbackWrite(static_cast<MtlBuf*>(b)->sync, serial, std::ranges::find(uploadWholes, b) != uploadWholes.end());
        }
        uploadReadbacks.clear();
        uploadWholes.clear();
        uploadBatch = 0;
        uploadSync = {};
        cmds[count++] = uc;
        giveCommandBuffer(uc, &kept);
        staging.submitted(serial);
    }
    if (residencyDirty) {
        [residency commit];
        residencyDirty = false;
    }
    // One commit, or with timestamps one per command buffer a timestamp ended plus the last: the serial's feedback
    // has arrived once every commit's has (Metal delivers them as they become available, in no promised order).
    const uint32_t commits = uint32_t(e->ended.size()) + 1;
    std::shared_ptr<std::atomic<uint32_t>> left =
        commits > 1 ? std::make_shared<std::atomic<uint32_t>>(commits) : nullptr;
    if (track) {
        std::lock_guard lock(feedback->mutex);
        Feedback::Tracked& r = feedback->tracked[serial];
        r.doneAtCommit = event.signaledValue;
        r.committedAt = hostTime();
        r.timestamps = uint32_t(e->ended.size());
        r.times.assign(commits, {0.0, 0.0});
        if (r.timestamps) ++unsettled;
    }
    uint32_t piece = 0;
    auto commit = [&] {
        // The block's own copies (it captures a C++ reference as a reference): it may outlive the device.
        std::shared_ptr<Feedback> fbState = feedback;
        std::shared_ptr<std::atomic<uint32_t>> remaining = left;
        const PassNames names = e->passNames;
        const SubmitSerial ser = serial;
        const uint32_t index = piece++;
        MTL4CommitOptions* opts = [MTL4CommitOptions new];
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> fb) {
          @autoreleasepool {  // on Metal's thread, which has none: fb.error is autoreleased
              SubmitSerial through = 0;
              {
                  std::lock_guard lock(fbState->mutex);
                  // A serial closed after the bound keeps its outcome; a dropped one (the test hook) never reports.
                  if (fbState->closed.count(ser) || fbState->dropped.count(ser)) return;
                  // The first error of any of its commits fails the submission at once (C1 K2.g): wait throws then,
                  // though its other commits may still be running. A test's injected failure is the first commit's
                  // (piece 0's) error, wherever its feedback arrives among the others. Error feedback is not the
                  // watchdog's progress (it neither starts nor satisfies the stall clock); a commit that ran cleanly is.
                  const bool injectedNow = index == 0 && fbState->injected.erase(ser) > 0;
                  if (NSError* error = fb.error)
                      fbState->fail(ser, "submission " + std::to_string(ser) +
                                             (names.text[0] ? std::string(" (passes ") + names.text.data() +
                                                                  (names.more ? ", ...)" : ")")
                                                            : std::string()) +
                                             ": " + error.localizedDescription.UTF8String);
                  else if (injectedNow)
                      fbState->fail(ser, "submission " + std::to_string(ser) + ": injected failure");
                  else
                      ++fbState->commitsIn;
                  if (auto p = fbState->tracked.find(ser); p != fbState->tracked.end()) {
                      p->second.times[index] = {fb.GPUStartTime, fb.GPUEndTime};
                      ++p->second.reported;
                  }
                  // Its outcome is complete once every commit's feedback is in; until then a failure is already known.
                  if (!remaining || remaining->fetch_sub(1) == 1) {
                      fbState->firstIn.erase(ser);
                      fbState->report(ser);
                      through = fbState->through;
                  } else if (index == 0) {
                      fbState->firstIn.insert(ser);
                  }
              }
              if (through) fbState->raise(through);
              fbState->cv.notify_all();  // a waiter for its outcome, which a first error already decides
          }
        }];
        if (heldPiece.event && heldPiece.serial == ser && heldPiece.piece == index) {
            if (heldPiece.separate) {
                id<MTL4CommandBuffer> sep = [device newCommandBuffer];
                begin(sep, e->allocator);
                [sep endCommandBuffer];
                [queue commit:&sep count:1];
                if (freshCommandBuffers) kept.push_back(sep);  // as the submission's others (not pooled without)
            }
            [queue waitForEvent:heldPiece.event value:heldPiece.value];
            heldPiece = {};
        }
        [queue commit:cmds count:count options:opts];
        count = 0;
    };
    // Each command buffer a timestamp ended: nothing after it starts before its sample is written (header comment;
    // writeTimestamp made the event).
    if (nothingRun) {
        failNothingRun(serial);  // its command buffers are let go uncommitted
    } else {
        for (id<MTL4CommandBuffer> c : e->ended) {
            cmds[count++] = c;
            commit();
            [queue signalEvent:tsEvent value:++tsEventValue];
            [queue waitForEvent:tsEvent value:tsEventValue];
            giveCommandBuffer(c, &kept);
        }
        cmds[count++] = e->cmd;
        commit();
    }
    for (Buffer* b : e->readbackWrites) {
        static_cast<MtlBuf*>(b)->sync.writtenBy = serial;
        noteReadbackWrite(static_cast<MtlBuf*>(b)->sync, serial, std::ranges::find(e->readbackWholes, b) != e->readbackWholes.end());
    }
    if (!lostSignals.erase(serial)) [queue signalEvent:event value:serial];
    committed.store(serial);
    if (!nothingRun) giveCommandBuffer(e->cmd, &kept);  // reusable once committed (pooled without validation)
    pending.push_back({serial, e->allocator, uploadAllocator, std::move(e->timestamps), nothingRun, std::move(kept),
                       std::exchange(armAllocatorFirst, false)});
    for (MtlTex* t : e->handedOff) t->sync.heldFrom = serial;
    if (e->tableSettle) e->tableSettle->serial = serial;
    for (MtlTex* t : e->takenBack) t->sync.reacquiring = false;
    refusedUpload.reset();
    open = nullptr;
    delete e;
    if (oracle()) settle(serial);  // one frame in flight
    return serial;
}

MtlBarrier MtlDev::plan(const Derived& d) {
    MtlBarrier b;
    if (!d.barrier() || sync == SyncMode::DropBarriers) return b;
    SyncCounters k;
    for (const Dependency& m : d.memory) {
        b.after |= mtlStages(m.srcStages);
        b.before |= mtlStages(m.dstStages);
        b.visible = b.visible || m.srcAccess;
        (m.srcAccess ? k.memoryDependencies : k.executionDependencies)++;
    }
    if (!b.after) return b;
    std::lock_guard lock(countersMutex);
    ++counters.barriers;
    counters.memoryDependencies += k.memoryDependencies;
    counters.executionDependencies += k.executionDependencies;
    return b;
}

MtlBarrier MtlEnc::plan(std::vector<Use>& uses, MTLStages stages) {
    dev->tally([](SyncCounters& k) { ++k.passes; });
    for (const Use& u : uses)
        if (u.texture) static_cast<MtlTex*>(u.texture)->encoderUse = encoderId;
    MtlBarrier b;
    if (dev->oracle()) {
        b = {kWriterStages, stages, true};
        dev->tally([](SyncCounters& k) { ++k.barriers, ++k.fullBarriers; });
    } else {
        Derived d;
        derive(d, uses, 0, encoderId, true, noLayouts, stateOf, dev->ordering(++dev->scopes));  // one encoder each
        b = dev->plan(d);
    }
    uses.clear();
    return b;
}

void MtlDev::collect() {
    const SubmitSerial done = event.signaledValue;
    while (!pending.empty() && pending.front().serial <= done) {
        Pending& p = pending.front();
        if (p.ranNothing) {
            for (uint32_t t : p.timestamps) --tsHeaps[t / kHeapEntries].live;  // never written, never read
        } else if (!p.timestamps.empty()) {
            std::vector<uint64_t> ns(p.timestamps.size());
            const NSUInteger entry = [device sizeOfCounterHeapEntry:MTL4CounterHeapTypeTimestamp];
            size_t missing = 0;
            // Runs of consecutive entries of one heap, resolved together.
            for (size_t i = 0; i < p.timestamps.size();) {
                const uint32_t h = p.timestamps[i] / kHeapEntries, first = p.timestamps[i] % kHeapEntries;
                size_t n = 1;
                while (i + n < p.timestamps.size() && p.timestamps[i + n] == p.timestamps[i] + n &&
                       (first + n) < kHeapEntries)
                    ++n;
                NSData* data = [tsHeaps[h].heap resolveCounterRange:NSMakeRange(first, n)];
                for (size_t k = 0; k < n; ++k) {
                    MTL4TimestampHeapEntry te{};
                    if (data && (k + 1) * entry <= data.length)
                        std::memcpy(&te, static_cast<const uint8_t*>(data.bytes) + k * entry, sizeof te);
                    missing += te.timestamp == 0;  // an invalidated entry reads 0: never written
                    ns[i + k] = uint64_t(double(te.timestamp) * nsPerTick);
                }
                tsHeaps[h].live -= uint32_t(n);
                i += n;
            }
            SubmitSerial unread = p.serial;  // whose tracking goes with its timestamps
            if (missing)
                errors.report("readTimestamps: %zu of the %zu timestamps of submission %llu were not written", missing,
                              ns.size(), (unsigned long long)p.serial);
            else
                unread = timestamps.add(p.serial, std::move(ns));
            if (unread) {
                std::lock_guard lock(feedback->mutex);
                feedback->tracked.erase(unread);
            }
        }
        // Its command buffers first, then its allocators (poolAllocator). The hook's submission has the rule's check
        // run where the order before the rule pooled them, before its command buffers go, and counted; they are then
        // pooled by the rule all the same, so no allocator the hook saw live reaches a later take on the shared device.
        if (p.allocatorFirst) {
            pooledWithLive += liveFrom(p.allocator) != 0;
            if (p.uploadAllocator) pooledWithLive += liveFrom(p.uploadAllocator) != 0;
        }
        if (holding) held.insert(held.end(), p.commandBuffers.begin(), p.commandBuffers.end());  // testing
        p.commandBuffers.clear();
        poolAllocator(p.allocator);
        if (p.uploadAllocator) poolAllocator(p.uploadAllocator);
        pending.pop_front();
    }
    staging.collect(done, lastSerial, [&](StagingChunk& c) { releaseStaging(c); });
    while (!pendingRanges.empty() && pendingRanges.front().first <= done) {
        freeBindRange(pendingRanges.front().second.first, pendingRanges.front().second.second);
        pendingRanges.pop_front();
    }
    for (auto r = retiredPlanes.begin(); r != retiredPlanes.end();)
        r = r->second.until <= done ? retiredPlanes.erase(r) : std::next(r);
    while (!garbage.empty() && garbage.front().serial <= done) {
        if (garbage.front().allocation) {
            [residency removeAllocation:garbage.front().allocation];
            residencyDirty = true;
        }
        garbage.pop_front();
    }
    if (unsettled) settleBrackets();
}

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

void MtlEnc::confirmTables(std::span<BindGroup* const> groups) {
    detail::confirmTables(groups, [this](SubmitSerial s) { return dev->outcome(s); });
}
Dependency MtlEnc::releaseTables(std::span<BindGroup* const> groups, uint32_t stages) {
    if (dev->oracle()) {  // a full barrier, with device visibility, before every encoder orders every earlier write
        markTablesSynced(groups, stages);
        return {};
    }
    return detail::releaseTables(groups, stages, stateOf, cmdId, tableSettle);
}
void MtlEnc::settleTables(id<MTL4CommandEncoder> enc, const Dependency& release) {
    if (!release.srcStages || dev->sync == SyncMode::DropBarriers) return;
    [enc barrierAfterStages:mtlStages(release.srcStages)
          beforeQueueStages:mtlStages(release.dstStages)
          visibilityOptions:MTL4VisibilityOptionDevice];
    dev->tally([](SyncCounters& k) { ++k.barriers, ++k.memoryDependencies; });
}

RenderPass* MtlEnc::beginRenderPass(const RenderPassDesc& d) {
    Pool pool;
    if (!outsidePass("beginRenderPass") || !passAllowed("beginRenderPass")) return nullptr;
    const uint32_t before = errors().count();
    rules.beginRender(errors(), d);
    id<MTL4ArgumentTable> table = errors().count() == before ? dev->passTable(true, d.label) : nil;
    if (!table) {
        rules.end();
        return nullptr;
    }
    std::vector<Use> uses;
    confirmTables(d.bindGroups);
    appendRenderPassUses(uses, d, cmdId);
    if (!admit(uses, d.label)) {
        rules.end();
        return nullptr;
    }
    const Dependency release = releaseTables(d.bindGroups, kStageVertex | kStageFragment);
    MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
    for (size_t i = 0; i < d.color.size(); ++i) {
        const ColorAttachment& c = d.color[i];
        MTLRenderPassColorAttachmentDescriptor* a = pd.colorAttachments[i];
        a.texture = static_cast<MtlTex*>(c.texture)->tex;
        a.loadAction = c.load == LoadOp::Clear ? MTLLoadActionClear : c.load == LoadOp::Load ? MTLLoadActionLoad : MTLLoadActionDontCare;
        a.clearColor = MTLClearColorMake(c.clear[0], c.clear[1], c.clear[2], c.clear[3]);
        if (c.resolveTarget) {
            a.resolveTexture = static_cast<MtlTex*>(c.resolveTarget)->tex;
            a.storeAction = c.store == StoreOp::Store ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionMultisampleResolve;
        } else {
            a.storeAction = c.store == StoreOp::Store ? MTLStoreActionStore : MTLStoreActionDontCare;
        }
    }
    if (d.depth.texture) {
        MTLRenderPassDepthAttachmentDescriptor* a = pd.depthAttachment;
        a.texture = static_cast<MtlTex*>(d.depth.texture)->tex;
        a.loadAction = d.depth.readOnly || d.depth.load == LoadOp::Load ? MTLLoadActionLoad
                       : d.depth.load == LoadOp::Clear                  ? MTLLoadActionClear
                                                                        : MTLLoadActionDontCare;
        a.storeAction = d.depth.readOnly || d.depth.store == StoreOp::Store ? MTLStoreActionStore : MTLStoreActionDontCare;
        a.clearDepth = d.depth.clear;
    }
    rp.re = [cmd renderCommandEncoderWithDescriptor:pd];
    rp.re.label = str(d.label);
    noteLabel(d.label);
    rp.pipe = nullptr;
    rp.indexAddress = 0;
    barrier(rp.re, uses, MTLStageVertex | MTLStageFragment);
    settleTables(rp.re, release);
    rp.table = table;
    [rp.re setArgumentTable:rp.table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
    return &rp;
}

ComputePass* MtlEnc::beginComputePass(const ComputePassDesc& d) {
    Pool pool;
    if (!outsidePass("beginComputePass") || !passAllowed("beginComputePass")) return nullptr;
    const uint32_t before = errors().count();
    rules.beginCompute(errors(), d);
    id<MTL4ArgumentTable> table = errors().count() == before ? dev->passTable(false, d.label) : nil;
    if (!table) {
        rules.end();
        return nullptr;
    }
    std::vector<Use> uses;
    confirmTables(d.bindGroups);
    appendComputePassUses(uses, d, cmdId);
    if (!admit(uses, d.label)) {
        rules.end();
        return nullptr;
    }
    const Dependency release = releaseTables(d.bindGroups, kStageCompute);
    cp.ce = [cmd computeCommandEncoder];
    cp.ce.label = str(d.label);
    noteLabel(d.label);
    cp.pipe = nullptr;
    barrier(cp.ce, uses, MTLStageDispatch);
    settleTables(cp.ce, release);
    cp.table = table;
    [cp.ce setArgumentTable:cp.table];
    return &cp;
}

void MtlEnc::copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    Pool pool;
    if (!outsidePass("copyTextureToBuffer") || !checkCopyTextureToBuffer(errors(), src, dst, dstOffset, bytesPerRow) ||
        (copyOnly && !checkCopyQueueTextureToBuffer(errors(), src, dstOffset)))
        return;
    std::vector<Use> uses = {copySourceUse(src), copyDestinationUse(dst)};
    id<MTL4ComputeCommandEncoder> ce = copyEncoder("copyTextureToBuffer", uses);
    if (!ce) return;
    auto* view = static_cast<MtlTex*>(src);
    [ce copyFromTexture:static_cast<MtlTex*>(view->root)->tex
                     sourceSlice:view->baseLayer
                     sourceLevel:view->baseMip
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(src->desc.width, src->desc.height, 1)
                        toBuffer:static_cast<MtlBuf*>(dst)->buf
               destinationOffset:dstOffset
          destinationBytesPerRow:bytesPerRow
        destinationBytesPerImage:uint64_t(bytesPerRow) * src->desc.height];
    [ce endEncoding];
    if (copiesWhole(src, dst, dstOffset, bytesPerRow)) readbackWholes.push_back(dst);
}

void MtlEnc::copyBufferToBuffer(Buffer* src, uint64_t so, Buffer* dst, uint64_t dso, uint64_t size) {
    Pool pool;
    if (!outsidePass("copyBufferToBuffer") || !checkCopyBufferToBuffer(errors(), src, so, dst, dso, size)) return;
    std::vector<Use> uses = {copySourceUse(src), copyDestinationUse(dst)};
    id<MTL4ComputeCommandEncoder> ce = copyEncoder("copyBufferToBuffer", uses);
    if (!ce) return;
    [ce copyFromBuffer:static_cast<MtlBuf*>(src)->buf sourceOffset:so toBuffer:static_cast<MtlBuf*>(dst)->buf destinationOffset:dso size:size];
    [ce endEncoding];
    if (dso == 0 && size == dst->desc.size) readbackWholes.push_back(dst);
}

void MtlEnc::clearBuffer(Buffer* b, uint64_t offset, uint64_t size) {
    Pool pool;
    if (!outsidePass("clearBuffer") || !checkClearBuffer(errors(), b, offset, size)) return;
    std::vector<Use> uses = {clearUse(b)};
    id<MTL4ComputeCommandEncoder> ce = copyEncoder("clearBuffer", uses);
    if (!ce) return;
    [ce fillBuffer:static_cast<MtlBuf*>(b)->buf range:NSMakeRange(offset, size) value:0];
    [ce endEncoding];
    if (offset == 0 && size == b->desc.size) readbackWholes.push_back(b);
}

uint32_t MtlDev::takeTimestamp() {
    NSError* err = nil;
    if (!tsWait) {
        id<MTLLibrary> lib = [device newLibraryWithSource:@"kernel void pld_rhi_timestamp_wait() {}" options:nil error:&err];
        id<MTLFunction> fn = [lib newFunctionWithName:@"pld_rhi_timestamp_wait"];
        tsWait = fn ? [device newComputePipelineStateWithFunction:fn error:&err] : nil;
        if (!tsWait) {
            errors.report("writeTimestamp: its pipeline: %s", err ? err.localizedDescription.UTF8String : "failed");
            return ~0u;
        }
    }
    auto inFlight = [&] {
        uint32_t n = 0;
        for (const TsHeap& h : tsHeaps) n += h.live;
        return n;
    };
    if (inFlight() >= kTimestampsInFlight) collect();
    if (inFlight() >= kTimestampsInFlight) {
        errors.report("writeTimestamp: more than %u timestamps in flight (Caps::maxTimestampsInFlight)",
                      kTimestampsInFlight);
        return ~0u;
    }
    if (tsHeaps[tsCurrent].heap && tsHeaps[tsCurrent].used == kHeapEntries) {
        // On to the next heap, which no submission in flight uses (the bound above: kTimestampsInFlight), so it may be
        // invalidated.
        const uint32_t next = (tsCurrent + 1) % kTimestampHeaps;
        tsCurrent = next;
        if (tsHeaps[next].heap) [tsHeaps[next].heap invalidateCounterRange:NSMakeRange(0, kHeapEntries)];
        tsHeaps[next].used = 0;
    }
    TsHeap& h = tsHeaps[tsCurrent];
    if (!h.heap) {
        MTL4CounterHeapDescriptor* hd = [MTL4CounterHeapDescriptor new];
        hd.type = MTL4CounterHeapTypeTimestamp;
        hd.count = kHeapEntries;
        h.heap = [device newCounterHeapWithDescriptor:hd error:&err];
        if (!h.heap) {
            errors.report("writeTimestamp: counter heap: %s (a process holds at most 32 counter heaps and a"
                          " device takes up to %u as its timestamps need them, so %u devices can each hold all"
                          " of theirs)",
                          err ? err.localizedDescription.UTF8String : "failed", kTimestampHeaps, 32 / kTimestampHeaps);
            return ~0u;
        }
        [h.heap invalidateCounterRange:NSMakeRange(0, kHeapEntries)];
    }
    ++h.live;
    return tsCurrent * kHeapEntries + h.used++;
}

uint32_t MtlEnc::writeTimestamp() {
    Pool pool;
    if (!dev->caps_.timestamps || copyOnly || !outsidePass("writeTimestamp")) return ~0u;
    if (timestampCount == kTimestampsPerSubmission) {
        errors().report("writeTimestamp: more than %u timestamps in one submission (Caps::maxTimestampsPerSubmission)",
                        kTimestampsPerSubmission);
        return ~0u;
    }
    // What ending the command buffer needs, before anything is claimed or ended: the next command buffer, and the
    // event submit orders later work with.
    if (!dev->tsEvent) dev->tsEvent = [dev->device newEvent];
    id<MTL4CommandBuffer> next = dev->tsEvent ? dev->takeCommandBuffer() : nil;
    if (!next) {
        errors().report("writeTimestamp: no %s for the work after it", dev->tsEvent ? "command buffer" : "event");
        return ~0u;
    }
    const uint32_t entry = dev->takeTimestamp();
    if (entry == ~0u) {
        dev->giveCommandBuffer(next, nullptr);  // never begun
        return ~0u;
    }
    timestamps.push_back(entry);
    // Not a synchronisation of resources (no SyncCounters): it orders the encoders around the timestamp.
    id<MTL4ComputeCommandEncoder> ce = [cmd computeCommandEncoder];
    ce.label = @"rhi timestamp";
    [ce barrierAfterQueueStages:kWriterStages beforeStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionNone];
    [ce setComputePipelineState:dev->tsWait];
    [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [ce writeTimestampWithGranularity:MTL4TimestampGranularityPrecise
                             intoHeap:dev->tsHeaps[entry / kHeapEntries].heap
                              atIndex:entry % kHeapEntries];
    [ce endEncoding];
    // The command buffer ends here; submit holds later work behind its completion (the file's header comment).
    [cmd endCommandBuffer];
    ended.push_back(cmd);
    cmd = next;
    cmdId = ++dev->encoderIds;  // a table settled before it is covered after it only once confirmed
    dev->begin(cmd, allocator);
    return timestampCount++;
}

NativePass* MtlEnc::beginNativePass(const NativePassDesc& d) {
    if (!outsidePass("beginNativePass") || !passAllowed("beginNativePass")) return nullptr;
    std::vector<Use> uses;
    if (!appendNativeUses(errors(), uses, d, true) || !admit(uses, d.label))
        return nullptr;
    rules.beginNative(d);
    noteLabel(d.label);
    // The oracle waits before every stage a native pass can use.
    np.barrier = plan(uses, MTLStageVertex | MTLStageFragment | MTLStageTile | MTLStageDispatch | MTLStageBlit);
    np.enc = this;
    np.open = true;
    return &np;
}
void MtlNative::end() {
    if (!open) {
        enc->errors().report("NativePass::end without an open native pass");
        return;
    }
    open = false;
    enc->rules.end();
}

void MtlEnc::handOff(Texture* t) {
    auto* x = t ? static_cast<MtlTex*>(t) : nullptr;
    if (!outsidePass("handOff") || !passAllowed("handOff")) return;
    if (!x || !x->imported || x->sync.held) {
        errors().report("handOff: texture '%s' is not an imported surface the renderer holds", t ? t->desc.label : "(null)");
        return;
    }
    x->sync.held = true;
    x->sync.heldFrom = 0;
    handedOff.push_back(x);
}
void MtlEnc::handOff(Buffer* b) {
    errors().report("handOff: buffer '%s': Metal hands off imported surfaces only", b ? b->desc.label : "(null)");
}
void MtlEnc::takeBack(Texture* t) {
    auto* x = t ? static_cast<MtlTex*>(t) : nullptr;
    if (!outsidePass("takeBack") || !passAllowed("takeBack")) return;
    if (!x || !x->sync.held || !x->sync.heldFrom || !dev->completed(x->sync.heldFrom)) {
        errors().report("takeBack: texture '%s' is not handed off by a submission that has completed",
                        t ? t->desc.label : "(null)");
        return;
    }
    // Everything before the hand-off has completed, so nothing is pending on it.
    retire(x->sync.now);
    x->sync.held = false;
    x->sync.heldFrom = 0;
    x->sync.reacquiring = true;  // until this encoder is submitted, as on Vulkan: uploads run before the encoder
    takenBack.push_back(x);
}
void MtlEnc::takeBack(Buffer* b) {
    errors().report("takeBack: buffer '%s': Metal hands off imported surfaces only", b ? b->desc.label : "(null)");
}

void MtlRPass::setPipeline(RenderPipeline* p) {
    Pool pool;
    auto* next = static_cast<MtlRPipe*>(p);
    if (!next) {
        enc->errors().report("pass '%s': setPipeline(null)", enc->rules.label());
        return;
    }
    if (!enc->rules.setRenderPipeline(enc->errors(), next)) return;
    pipe = next;
    [re setRenderPipelineState:pipe->state];
    [re setDepthStencilState:pipe->depth];
    [re setDepthBias:pipe->depthBias slopeScale:pipe->depthBiasSlope clamp:pipe->depthBiasClamp];
    [re setCullMode:pipe->cull];
    [re setFrontFacingWinding:MTLWindingCounterClockwise];
}
void MtlRPass::setBindGroup(uint32_t index, BindGroup* g) {
    Pool pool;
    if (!enc->rules.setBindGroup(enc->errors(), index, g)) return;
    [table setAddress:static_cast<MtlGroup*>(g)->address atIndex:index];
}
void MtlRPass::setVertexBuffer(uint32_t slot, Buffer* b, uint64_t offset) {
    Pool pool;
    if (!enc->rules.setVertexBuffer(enc->errors(), slot, b, offset)) return;
    [table setAddress:static_cast<MtlBuf*>(b)->buf.gpuAddress + offset atIndex:kVertexSlotBase + slot];
}
void MtlRPass::setIndexBuffer(Buffer* b, IndexType t, uint64_t offset) {
    Pool pool;
    if (!enc->rules.setIndexBuffer(enc->errors(), b, offset)) return;
    indexAddress = static_cast<MtlBuf*>(b)->buf.gpuAddress + offset;
    indexLength = b->desc.size - offset;
    indexType = t == IndexType::Uint16 ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32;
}
void MtlRPass::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    Pool pool;
    if (!enc->rules.draw(enc->errors(), false)) return;
    if (!vertexCount || !instanceCount) return;  // nothing to draw: Vulkan records a no-op, Metal refuses the call
    [re drawPrimitives:MTLPrimitiveTypeTriangle
           vertexStart:firstVertex
           vertexCount:vertexCount
         instanceCount:instanceCount
          baseInstance:firstInstance];
}
void MtlRPass::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                           uint32_t firstInstance) {
    Pool pool;
    if (!enc->rules.draw(enc->errors(), true)) return;
    if (!indexCount || !instanceCount) return;  // as draw
    const uint64_t stride = indexType == MTLIndexTypeUInt16 ? 2 : 4;
    [re drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                   indexCount:indexCount
                    indexType:indexType
                  indexBuffer:indexAddress + firstIndex * stride
            indexBufferLength:indexLength - firstIndex * stride
                instanceCount:instanceCount
                   baseVertex:baseVertex
                 baseInstance:firstInstance];
}
void MtlRPass::end() {
    Pool pool;
    if (!re) {
        enc->errors().report("RenderPass::end without an open render pass");
        return;
    }
    [re endEncoding];
    re = nil;
    enc->rules.end();
}

void MtlCPass::setPipeline(ComputePipeline* p) {
    Pool pool;
    auto* next = static_cast<MtlCPipe*>(p);
    if (!next) {  // refused: the pass keeps the pipeline it had, as its rules do
        enc->errors().report("pass '%s': setPipeline(null)", enc->rules.label());
        return;
    }
    pipe = next;
    enc->rules.setComputePipeline(pipe);
    [ce setComputePipelineState:pipe->state];
}
void MtlCPass::setBindGroup(uint32_t index, BindGroup* g) {
    Pool pool;
    if (!enc->rules.setBindGroup(enc->errors(), index, g)) return;
    [table setAddress:static_cast<MtlGroup*>(g)->address atIndex:index];
}
void MtlCPass::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    Pool pool;
    if (!enc->rules.dispatch(enc->errors())) return;
    if (!x || !y || !z) return;  // nothing to run: Vulkan records a no-op, Metal refuses the call
    [ce dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:pipe->threads];
}
void MtlCPass::end() {
    Pool pool;
    if (!ce) {
        enc->errors().report("ComputePass::end without an open compute pass");
        return;
    }
    [ce endEncoding];
    ce = nil;
    enc->rules.end();
}

}  // namespace

std::unique_ptr<Device> createMetalDevice(const DeviceOptions& opt) {
    @autoreleasepool {
        auto d = std::make_unique<MtlDev>();
        if (!d->init(opt)) return nullptr;
        return d;
    }
}

}  // namespace palladion::rhi::detail

// Test-only hooks (test_hooks.h).
namespace palladion::rhi::metal::test {

void waitOnQueue(Device& d, id<MTLSharedEvent> event, uint64_t value) {
    @autoreleasepool {
        [static_cast<detail::MtlDev&>(d).queue waitForEvent:event value:value];
    }
}

void failArgumentTables(Device& d, uint32_t n) { static_cast<detail::MtlDev&>(d).failTables = n; }

void holdPiece(Device& d, SubmitSerial s, uint32_t piece, id<MTLSharedEvent> event, uint64_t value, bool separate) {
    static_cast<detail::MtlDev&>(d).heldPiece = {s, piece, event, value, separate};
}

size_t commandBuffersHeld(Device& d) {
    auto& m = static_cast<detail::MtlDev&>(d);
    size_t kept = 0;  // under validation, the submissions' not yet collected
    for (const auto& p : m.pending) kept += p.commandBuffers.size();
    return m.freeCommandBuffers.size() + kept + (m.open ? 1 + m.open->ended.size() : 0);
}

AllocatorRule allocatorRule(Device& d) {
    detail::Pool pool;
    auto& m = static_cast<detail::MtlDev&>(d);
    m.collect();
    if (!m.settling.empty()) m.settleAllocators();
    return {m.freshCommandBuffers, m.pooledWithLive, m.takenWithLive, m.allocatorWaits, m.settling.size()};
}

bool holdCommandBuffers(Device& d, bool on) {
    detail::Pool pool;
    auto& m = static_cast<detail::MtlDev&>(d);
    if (!m.freshCommandBuffers) return false;
    m.holding = on;
    if (!on) m.held.clear();
    return true;
}

bool poolAllocatorBeforeItsCommandBuffers(Device& d) {
    auto& m = static_cast<detail::MtlDev&>(d);
    if (!m.freshCommandBuffers) return false;
    m.armAllocatorFirst = true;
    return true;
}

std::vector<std::pair<double, double>> pieceTimes(Device& d, SubmitSerial s) {
    auto& m = static_cast<detail::MtlDev&>(d);
    m.drainFeedback(s);
    std::lock_guard lock(m.feedback->mutex);
    auto p = m.feedback->tracked.find(s);
    return p == m.feedback->tracked.end() ? std::vector<std::pair<double, double>>{} : p->second.times;
}

int tableOutcome(Device& d, SubmitSerial s) { return int(static_cast<detail::MtlDev&>(d).outcome(s)); }

uint32_t commitsReported(Device& d, SubmitSerial s) {
    auto& m = static_cast<detail::MtlDev&>(d);
    std::lock_guard lock(m.feedback->mutex);
    auto p = m.feedback->tracked.find(s);
    return p == m.feedback->tracked.end() ? 0u : p->second.reported;
}

double committedAt(Device& d, SubmitSerial s) {
    auto& m = static_cast<detail::MtlDev&>(d);
    std::lock_guard lock(m.feedback->mutex);
    auto p = m.feedback->tracked.find(s);
    return p == m.feedback->tracked.end() ? 0.0 : p->second.committedAt;
}

double queuedWaitHolds() { return detail::kQueuedWaitHolds; }

void loseFeedbackFrom(Device& d, SubmitSerial s, std::chrono::milliseconds wait) {
    auto& m = static_cast<detail::MtlDev&>(d);
    std::lock_guard lock(m.feedback->mutex);
    m.feedback->through = std::min(m.feedback->through, s - 1);
    m.feedback->early.clear();
    m.feedback->bound = wait;
    m.feedbackWait = wait;
}

bool setPieceTimes(Device& d, SubmitSerial s, std::span<const std::pair<double, double>> times, bool arrived) {
    auto& m = static_cast<detail::MtlDev&>(d);
    m.drainFeedback(s);
    std::lock_guard lock(m.feedback->mutex);
    auto p = m.feedback->tracked.find(s);
    if (p == m.feedback->tracked.end() || p->second.times.size() != times.size()) return false;
    p->second.times.assign(times.begin(), times.end());
    p->second.reported = arrived ? uint32_t(times.size()) : 0;
    for (auto q = m.feedback->tracked.begin(); q != m.feedback->tracked.end() && q->first <= s; ++q)
        q->second.settled = false;  // checked again at the next read
    return true;
}

}  // namespace palladion::rhi::metal::test

// The native seam (palladion/rhi/metal/native.h).
namespace palladion::rhi::metal {
using detail::MtlDev;
using detail::Pool;

id<MTLDevice> device(Device& d) { return static_cast<MtlDev&>(d).device; }
id<MTL4Compiler> compiler(Device& d) { return static_cast<MtlDev&>(d).compiler; }
id<MTLTexture> texture(Texture* t) { return t ? static_cast<detail::MtlTex*>(t)->tex : nil; }
id<MTLBuffer> buffer(Buffer* b) { return b ? static_cast<detail::MtlBuf*>(b)->buf : nil; }
MTLGPUAddress bindGroupAddress(BindGroup* g) { return g ? static_cast<detail::MtlGroup*>(g)->address : 0; }
id<MTLLibrary> library(ShaderModule* m, const char* entryPoint) {
    return m ? static_cast<detail::MtlModule*>(m)->libraryOf(entryPoint) : nil;
}
NSUInteger vertexBufferSlot(uint32_t slot) { return detail::kVertexSlotBase + slot; }

id<MTL4CommandBuffer> commandBuffer(NativePass* p) {
    auto* n = static_cast<detail::MtlNative*>(p);
    return n && n->open ? n->enc->cmd : nil;
}
void beginEncoder(NativePass* p, id<MTL4CommandEncoder> encoder) {
    Pool pool;
    auto* n = static_cast<detail::MtlNative*>(p);
    if (!n || !n->open) return;
    n->barrier.encode(encoder);
}

void makeResident(Device& d, id<MTLAllocation> a) {
    Pool pool;
    static_cast<MtlDev&>(d).track(a);
}
void releaseLater(Device& d, id<MTLAllocation> allocation, id object) {
    auto& m = static_cast<MtlDev&>(d);
    m.garbage.push_back({m.nextSerial(), allocation, object});
}
void reportError(Device& d, const char* message) { static_cast<MtlDev&>(d).errors.report("native pass: %s", message); }

}  // namespace palladion::rhi::metal
