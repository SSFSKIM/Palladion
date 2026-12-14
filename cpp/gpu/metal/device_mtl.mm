// The Metal 4 backend of the GPU layer (gpu.h): MTL4CommandQueue and its family only, on an Apple GPU of family Apple7
// or later (apple_tile). Written from the macOS SDK's Metal headers (MTL4*.h); carried from cpp/rhi's Metal backend
// (src/metal/device_mtl.mm, rewritten, since cpp/gpu links nothing of cpp/rhi) and ported from spike B's
// (c516caa7f:spikes/gpulayer/src/metal).
//
// How the layer's nouns meet Metal 4:
//  * Memory. Every byte allocation is one MTLBuffer in shared storage (unified memory: mapped, and the CPU reads GPU
//    writes after completion, MTLStorageModeShared in MTLResource.h; the checker's M6). An arena of MemKind::Textures
//    is a placement heap (MTLHeapTypePlacement, MTLHeap.h) in private storage, and a frame's texture is placed in it
//    (newTextureWithDescriptor:offset:, its size and alignment from heapTextureSizeAndAlignWithDescriptor:). A
//    transient texture is memoryless (tile memory). Every buffer, heap and texture joins one MTLResidencySet attached
//    to the queue (a Metal 4 command buffer makes nothing resident), committed at once when it is made (an admitted
//    frame's memory is resident before admit returns). Its removals and their commit happen only in the core's reclaim
//    step (free, then reclaim), never on a frame's path; each commit is timed (residencyStats). The backend keeps
//    nothing back: the core's pools recycle memory.
//  * Binding. A pushed block is copied into shared memory the list holds and its address set in the list's
//    MTL4ArgumentTable at every buffer index its entry point takes (ShaderEntry::pushMask: Slang gives an entry every
//    pushed block of its module). Metal snapshots the table at each dispatch and draw (MTL4ArgumentTable.h), so one
//    table serves a list; under the debug layer every encoder gets a fresh one with nothing bound, so that the layer
//    can see a binding a pass leaves unset (cpp/rhi's finding). A texture's handle is its gpuResourceID; a resident
//    texture's table index is its entry in the device's table of resource ids.
//  * Recording. A list is MTL4CommandBuffers recorded from one MTL4CommandAllocator of its own, both returned once its
//    submission completed (an allocator's memory is reusable only then: MTL4CommandAllocator.h). The derivation says
//    where encoders begin (Command::BeginEncoder): consecutive compute passes, copies and fills share one compute
//    encoder (Metal 4 has no blit encoder: copies and fills are MTL4ComputeCommandEncoder's); a render or native pass is
//    an encoder of its own. Its barriers are encoded as lowered: Consumer as barrierAfterQueueStages:beforeStages:,
//    Encoder as barrierAfterEncoderStages:beforeEncoderStages:, each with device visibility when the source writes
//    (MTL4VisibilityOptionDevice; the checker's M4) and its destination masked to the encoder's own stages.
//  * Stages. The layer's copy stage is Blit and Dispatch: a fill whose four bytes differ is a dispatch of the device's
//    32-bit fill kernel (fillBuffer:range:value: writes one byte value, MTL4ComputeCommandEncoder.h), so the fill's
//    dependencies cover both. Indirect arguments are read by the command that consumes them: Dispatch and Vertex.
//  * Timestamps (cpp/rhi's scheme, carried): a timestamp the command buffer writes does not wait for the encoders before
//    it, so a Timestamp pass records an encoder of its own (a queue barrier after every writer stage, a one-thread
//    dispatch it holds back, a precise timestamp after it) and ends its command buffer; submit commits that piece alone
//    and puts a queue event signal and wait after it (MTL4CommandQueue.h: the signal follows all GPU work before it,
//    the wait holds back all GPU work after it), so nothing recorded after the timestamp starts before it is written.
//    A queued wait times out (about 4 s) and then releases that work silently, so each timestamp is checked against
//    the GPU times in the commit feedback before it is given out (src/brackets.h): refused when its bracket broke,
//    kTimestampNotYet while the check waits for later submissions.
//  * Submission and completion. One submission is the head (the upload batch, its producer barrier) and its lists'
//    command buffers, committed in order (one commit per timestamp piece, plus the rest), then a signal of the queue's
//    MTLSharedEvent with the serial. A completion thread waits for each serial in order, then for the commit feedback
//    of every commit of it (MTL4CommitFeedback: its error and GPU interval), up to kFeedbackBound; a feedback that does
//    not arrive within it fails the submission (cpp/rhi K2.g). A watchdog thread aborts when nothing moves with work
//    outstanding (kStallBound).
//  * Autorelease pools: every entry point that reaches Metal drains a pool of its own (cpp/rhi's finding: Metal and the
//    driver autorelease objects on the recording thread, and with no pool they are never released).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "../src/backends.h"
#include "../src/brackets.h"
#include "../src/pools.h"
#include "../src/watchdog.h"

#include <mach/mach_time.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);

namespace palladion::gpu::detail {
namespace {

struct Pool {
    void* token = objc_autoreleasePoolPush();
    Pool() = default;
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    ~Pool() { objc_autoreleasePoolPop(token); }
};

// How long the completion thread waits for a completed submission's commit feedback before it fails the submission
// (cpp/rhi's bound, carried with its measurement: the longest wait seen was 184.5 ms at a load average near 200).
constexpr std::chrono::seconds kFeedbackBound{10};
static_assert(kStallBound > kFeedbackBound);

constexpr uint32_t kTimestampHeaps = 4, kHeapEntries = 256;

// A commit feedback's error as the completion thread reads it: its domain and code. Metal 4's commits report
// MTL4CommandQueueErrorDomain; MTLCommandBufferErrorDomain is read too, at no cost.
enum class FeedbackDomain : uint8_t { None, Queue, CommandBuffer, Other };
// Testing (armNext): the error a submission's feedback is taken to carry, so the classification below runs under the
// case. LoseDevice: AccessRevoked, written into the submission's feedback as it is committed, as a revoked queue
// reports it, where the completion thread finds it while an earlier submission is still running. FailSubmission:
// Internal, in place of what its own feedback reported once it is in.
enum class Inject : uint8_t { None, Verdict, Loss };
struct FeedbackClass {
    bool failed = false, lost = false;
    const char* name = "";  // the code's name, carried into the failure's text
};
// What a feedback's error means (the macOS 27.2 SDK: MTL4CommandQueue.h's MTL4CommandQueueError, MTLCommandBuffer.h's
// MTLCommandBufferError). AccessRevoked ("the system revokes GPU access because it's responsible for too many timeouts
// or hangs"), NotPermitted ("a process doesn't have access to a GPU device") and DeviceRemoved (deprecated: "cannot
// occur on Apple Silicon"; its value, not its name, so no deprecation warning) end the device for this process: a
// loss. Every other code is a verdict on its own submission alone, as before.
FeedbackClass classifyFeedback(FeedbackDomain d, long code) {
    if (d == FeedbackDomain::None) return {};
    if (d == FeedbackDomain::Queue) switch (code) {
            case MTL4CommandQueueErrorAccessRevoked: return {true, true, "MTL4CommandQueueErrorAccessRevoked"};
            case MTL4CommandQueueErrorNotPermitted: return {true, true, "MTL4CommandQueueErrorNotPermitted"};
            case 4: return {true, true, "MTL4CommandQueueErrorDeviceRemoved"};
            case MTL4CommandQueueErrorTimeout: return {true, false, "MTL4CommandQueueErrorTimeout"};
            case MTL4CommandQueueErrorOutOfMemory: return {true, false, "MTL4CommandQueueErrorOutOfMemory"};
            case MTL4CommandQueueErrorInternal: return {true, false, "MTL4CommandQueueErrorInternal"};
            default: return {true, false, "MTL4CommandQueueError (an unnamed code)"};
        }
    if (d == FeedbackDomain::CommandBuffer) switch (code) {
            case MTLCommandBufferErrorAccessRevoked: return {true, true, "MTLCommandBufferErrorAccessRevoked"};
            case MTLCommandBufferErrorNotPermitted: return {true, true, "MTLCommandBufferErrorNotPermitted"};
            case 11: return {true, true, "MTLCommandBufferErrorDeviceRemoved"};
            case MTLCommandBufferErrorTimeout: return {true, false, "MTLCommandBufferErrorTimeout"};
            case MTLCommandBufferErrorPageFault: return {true, false, "MTLCommandBufferErrorPageFault"};
            case MTLCommandBufferErrorOutOfMemory: return {true, false, "MTLCommandBufferErrorOutOfMemory"};
            case MTLCommandBufferErrorInvalidResource: return {true, false, "MTLCommandBufferErrorInvalidResource"};
            case MTLCommandBufferErrorStackOverflow: return {true, false, "MTLCommandBufferErrorStackOverflow"};
            case MTLCommandBufferErrorInternal: return {true, false, "MTLCommandBufferErrorInternal"};
            default: return {true, false, "MTLCommandBufferError (an unnamed code)"};
        }
    return {true, false, "an error of another domain"};
}

// The suffix of a failure's text: when the error's feedback arrived after its commit, and that commit's GPU start and
// end relative to the commit ("never started": no start reported), so a Timeout shows whether the system ended it
// after seconds or at once, and whether it ever ran. A test hook's error has no feedback, and says so.
template <class Commits> std::string errorTiming(const Commits& c) {
    if (c.injected) return "; injected, so no feedback timing";
    if (c.errorAt <= 0 || c.committedAt <= 0) return "";
    char b[160];
    if (c.errorStart <= 0)
        std::snprintf(b, sizeof b, "; its feedback %.3f s after the commit; that commit never started",
                      c.errorAt - c.committedAt);
    else
        std::snprintf(b, sizeof b,
                      "; its feedback %.3f s after the commit; that commit ran on the GPU from +%.3f s to +%.3f s",
                      c.errorAt - c.committedAt, c.errorStart - c.committedAt, c.errorEnd - c.committedAt);
    return b;
}

// Host time in seconds, the clock of MTL4CommitFeedback's GPUStartTime and GPUEndTime.
double hostSeconds() {
    static const double secondsPerTick = [] {
        mach_timebase_info_data_t tb{};
        mach_timebase_info(&tb);
        return double(tb.numer) / double(tb.denom) * 1e-9;
    }();
    return double(mach_absolute_time()) * secondsPerTick;
}
constexpr uint32_t kTimestampsInFlight = (kTimestampHeaps - 1) * kHeapEntries;
constexpr uint64_t kPushChunk = 64u << 10;
constexpr uint32_t kTableSlots = 31;     // the argument table's buffer indices
constexpr uint32_t kResourceTable = 1u << 16;  // entries of the table of resource ids

constexpr MTLStages kWriterStages = MTLStageVertex | MTLStageFragment | MTLStageTile | MTLStageDispatch | MTLStageBlit;
constexpr MTLStages kComputeStages = MTLStageDispatch | MTLStageBlit;
constexpr MTLStages kRenderStages = MTLStageVertex | MTLStageFragment | MTLStageTile;

MTLStages mtlStages(uint32_t s) {
    MTLStages m = 0;
    if (s & kStageCompute) m |= MTLStageDispatch;
    if (s & kStageVertex) m |= MTLStageVertex;
    if (s & (kStageFragment | kStageColorTarget | kStageDepthTarget)) m |= MTLStageFragment;
    if (s & kStageCopy) m |= MTLStageBlit | MTLStageDispatch;
    if (s & kStageIndirect) m |= MTLStageDispatch | MTLStageVertex;
    if (s & kStageTile) m |= MTLStageTile;
    return m;
}

MTLPixelFormat toMtl(Format f) {
    switch (f) {
        case Format::R8Unorm: return MTLPixelFormatR8Unorm;
        case Format::RG8Unorm: return MTLPixelFormatRG8Unorm;
        case Format::RGBA8Unorm: return MTLPixelFormatRGBA8Unorm;
        case Format::BGRA8Unorm: return MTLPixelFormatBGRA8Unorm;
        case Format::R16Unorm: return MTLPixelFormatR16Unorm;
        case Format::RG16Unorm: return MTLPixelFormatRG16Unorm;
        case Format::R16Float: return MTLPixelFormatR16Float;
        case Format::RG16Float: return MTLPixelFormatRG16Float;
        case Format::RGBA16Float: return MTLPixelFormatRGBA16Float;
        case Format::R32Uint: return MTLPixelFormatR32Uint;
        case Format::R32Float: return MTLPixelFormatR32Float;
        case Format::RG32Float: return MTLPixelFormatRG32Float;
        case Format::RGBA32Float: return MTLPixelFormatRGBA32Float;
        case Format::Depth32Float: return MTLPixelFormatDepth32Float;
        case Format::Undefined: break;
    }
    return MTLPixelFormatInvalid;
}
uint64_t texelBytes(Format f) {
    TextureDesc one;
    one.format = f, one.width = one.height = 1;
    return textureBytes(one);
}

MTLTextureDescriptor* textureDescriptor(const TextureDesc& d, MTLStorageMode storage) {
    MTLTextureDescriptor* td = [MTLTextureDescriptor new];
    const bool array = d.layers > 1, ms = d.samples > 1;
    td.textureType = ms ? (array ? MTLTextureType2DMultisampleArray : MTLTextureType2DMultisample)
                        : (array ? MTLTextureType2DArray : MTLTextureType2D);
    td.pixelFormat = toMtl(d.format);
    td.width = std::max(1u, d.width);
    td.height = std::max(1u, d.height);
    td.arrayLength = std::max(1u, d.layers);
    td.mipmapLevelCount = std::max(1u, d.levels);
    td.sampleCount = std::max(1u, d.samples);
    td.storageMode = storage;
    td.hazardTrackingMode = MTLHazardTrackingModeUntracked;
    MTLTextureUsage u = 0;
    if (d.usage & kTexSampled) u |= MTLTextureUsageShaderRead;
    if (d.usage & kTexStorage) u |= MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    if (d.usage & (kTexColorTarget | kTexDepthTarget)) u |= MTLTextureUsageRenderTarget;
    td.usage = u ? u : MTLTextureUsageShaderRead;
    return td;
}

NSString* str(const std::string& s) { return [[NSString alloc] initWithUTF8String:s.c_str()]; }
std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char ch : s) {
        if (ch == '"' || ch == '\\') o += '\\', o += ch;
        else if (uint8_t(ch) < 0x20) o += ' ';
        else o += ch;
    }
    return o;
}

template <class T>
uint64_t toId(T obj) {
    return uint64_t(reinterpret_cast<uintptr_t>((__bridge void*)obj));
}
id<MTLBuffer> bufferOf(uint64_t x) { return (__bridge id<MTLBuffer>)reinterpret_cast<void*>(uintptr_t(x)); }

// The 32-bit fill for values whose four bytes differ, pushed like any dispatch (spike B's, ported).
constexpr const char* kFill32Msl = R"msl(#include <metal_stdlib>
using namespace metal;
struct PldFill { device uint* dst; uint count; uint value; };
[[kernel]] void pld_gpu_fill32(uint i [[thread_position_in_grid]], constant PldFill* p [[buffer(0)]]) {
    if (i < p->count) p->dst[i] = p->value;
}
[[kernel]] void pld_gpu_timestamp_wait() {}
)msl";

class MtlBackend;

struct MtlMem {
    id<MTLBuffer> buffer;  // or
    id<MTLHeap> heap;      // an arena of MemKind::Textures
    MemKind kind = MemKind::Scratch;
    uint64_t size = 0;
};
struct MtlTex {
    id<MTLTexture> texture;
    TextureDesc desc;
    bool resident = false;  // in the residency set on its own (not placed in a heap, not memoryless)
};

// After a loss, a pipeline let go is not released: its objects are parked here until the backend's teardown releases
// them (the queue may still run work that uses it).
struct MtlPipeYard {
    std::mutex m;
    bool lost = false;
    std::vector<id> parked;
};

class MtlPipe final : public Pipeline {
public:
    ~MtlPipe() override {
        if (!yard) return;
        std::lock_guard<std::mutex> l(yard->m);
        if (!yard->lost) return;
        if (compute) yard->parked.push_back(compute);
        if (render) yard->parked.push_back(render);
        if (depth) yard->parked.push_back(depth);
    }
    std::shared_ptr<MtlPipeYard> yard;
    const std::string& label() const override { return label_; }
    const ShaderModule& module() const override { return *module_; }
    uint32_t groupThreads() const override {
        return compute ? uint32_t(threads.width * threads.height * threads.depth) : 0;
    }
    std::shared_ptr<const ShaderModule> module_;
    std::string label_;
    id<MTLComputePipelineState> compute;
    id<MTLRenderPipelineState> render;
    id<MTLDepthStencilState> depth;
    MTLSize threads = {1, 1, 1};
    uint32_t slots = 0;  // the buffer indices its entry points take
};

struct Piece {
    id<MTL4CommandBuffer> cmd;
    bool timestamp = false;  // a Timestamp pass ended it: later work waits for it (the file's header comment)
    bool empty = false;      // nothing encoded in it: not committed (a commit's GPU times are of work it holds)
    bool committed = false;  // submit committed it: only then is it reused (an empty one never is)
};

class MtlList final : public NativeList {
public:
    MtlList(MtlBackend& b);
    ~MtlList() override;
    void open(const PassOpen&) override;
    void dispatch(Pipeline&, const void*, uint32_t, uint32_t, uint32_t, uint32_t) override;
    void dispatchIndirect(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t) override;
    void draw(Pipeline&, const void*, uint32_t, uint32_t, uint32_t) override;
    void drawIndirect(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t) override;
    void* native() override { return nativeOpen ? (__bridge void*)encoder : nullptr; }
    void close() override { nativeOpen = false; }
    void end() override;

    void beginEncoder(Encoder kind, const PassOpen&);
    void endEncoder();
    void barrier(const Barrier&);
    void bindPush(const void* push, uint32_t bytes, uint32_t slots);
    id<MTL4ComputeCommandEncoder> computeEncoder();
    void writeTimestamp(uint32_t pass);
    void fill(const SlotView& dst, uint64_t offset, uint64_t size, uint32_t value);

    MtlBackend& b;
    id<MTL4CommandAllocator> allocator;
    id<MTL4CommandBuffer> cmd;
    std::vector<Piece> pieces;  // ended, in order (the last is `cmd` once end() has run)
    id<MTL4CommandEncoder> encoder;
    Encoder kind = Encoder::None;
    id<MTL4ArgumentTable> table;
    std::vector<id<MTLBuffer>> chunks;
    uint64_t chunkUsed = kPushChunk;
    bool nativeOpen = false, ended = false;
    bool encoded = false;    // an encoder was opened in `cmd`
    std::vector<std::pair<uint32_t, uint32_t>> timestamps;  // (pass, entry)
};

class MtlBackend final : public BackendImpl {
public:
    ~MtlBackend() override;
    bool init(const DeviceOptions&, std::string* error);

    DeviceFacts facts() const override { return facts_; }
    bool allocate(MemKind, uint64_t bytes, Allocation& out) override;
    bool allocateTexture(MemKind, const TextureDesc&, Allocation& out) override;
    Serial free(const Allocation&) override;
    void reclaim() override;
    FeedbackHold feedbackHold() const override {
        std::lock_guard<std::mutex> hl(holdM);
        return hold;
    }
    void observeDeviceEnds() override;
    std::vector<int64_t> observerLateness() const override {
        std::lock_guard<std::mutex> ll(lateM);
        return lateness;
    }
    ResidencyStats residencyStats() const override {
        std::lock_guard<std::mutex> rl(resM);
        return resStats;
    }
    std::shared_ptr<NativeUpload> recordUpload(const UploadRec&, std::span<const Command> lowered) override;
    // The head's copies and dependencies (Command::Upload, Command::Barrier) on compute encoder `ce`.
    void recordCopies(id<MTL4ComputeCommandEncoder> ce, std::span<const Command> cmds, std::span<const UploadRec> ups);
    TextureFootprint footprint(const TextureDesc&) override;
    uint64_t placeTexture(const Allocation& arena, uint64_t offset, const TextureDesc&) override;
    Serial unplaceTexture(uint64_t) override;
    TableIndex tableEntry(const Allocation&) override;
    void releaseTableEntry(TableIndex) override;
    std::unique_ptr<NativeList> list(const ListContext&) override { return std::make_unique<MtlList>(*this); }
    bool suspendsRenderPasses() const override { return true; }  // MTL4RenderEncoderOptionSuspending, ...Resuming
    void submit(const std::shared_ptr<const SubmissionRec>&) override;
    void submitThrew(const std::shared_ptr<const SubmissionRec>&, const std::string& what) override;
    void drain(Serial) override;
    std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&, std::string& error) override;
    std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&, std::string& error) override;
    uint64_t textureHandle(uint64_t texture, bool storage) override;
    uint64_t timestamp(Serial, uint32_t pass) override;
    void shutdown() override;
    bool armNext(Hook h) override {
        std::lock_guard<std::mutex> l(m);
        switch (h) {
            case Hook::FailSubmission: armFail = true; return true;
            case Hook::LoseCompletionSignal: armLose = true; return true;
            case Hook::DropFeedback: armDrop = true; return true;
            case Hook::LoseDevice: armLoseDevice = true; return true;
            case Hook::ThrowSubmission: armThrow = Throw::BeforeCommit; return true;
            case Hook::ThrowSubmissionAfterCommit: armThrow = Throw::AfterCommit; return true;
            case Hook::DropSubmission: return false;  // the trace device's
            case Hook::LoseDeviceUnknownResult:
            case Hook::RefuseSubmission:
            case Hook::LoseObservedEnd: return false;  // Vulkan's
        }
        return false;
    }
    uint64_t fullBarriers() const override { return full.load(); }
    uint64_t bufferAddress(uint64_t buffer) override { return buffer ? bufferOf(buffer).gpuAddress : 0; }
    std::string manifest() const override { return manifest_; }
    ValidationState validationState() const override { return validationRead; }
    uint64_t tableAddress() const override { return resourceTable.gpuAddress; }
    CacheStats cacheStats() const override {
        CacheStats c;
        c.hits = cacheHits.load(), c.misses = cacheMisses.load();
        c.frontEnds = frontEnds.load(), c.frontEndNs = frontEndNs.load();
        c.hitBuilds = hitBuilds.load(), c.hitBuildNs = hitBuildNs.load();
        c.missBuilds = missBuilds.load(), c.missBuildNs = missBuildNs.load();
        c.archiveLookups = archiveLookups.load(), c.archiveLookupNs = archiveLookupNs.load();
        return c;
    }
    std::vector<std::pair<double, double>> commitTimes(Serial s) const override {
        std::lock_guard<std::mutex> l(m);
        auto it = recentTimes.find(s);
        return it == recentTimes.end() ? std::vector<std::pair<double, double>>{} : it->second;
    }

    // Shared with the lists. A texture's id is its MtlTex's address, so a list finds it without a lock (NX3); the core
    // names a texture only while it lives.
    static id<MTLTexture> tex(uint64_t texture) {
        return texture ? reinterpret_cast<MtlTex*>(texture)->texture : nil;
    }
    id<MTL4CommandAllocator> takeAllocator();
    id<MTL4CommandBuffer> takeCommandBuffer();
    id<MTL4ArgumentTable> takeTable(bool render);
    id<MTLBuffer> takeChunk();
    void giveBack(id<MTL4CommandAllocator>, std::vector<Piece>&, id<MTL4ArgumentTable>, std::vector<id<MTLBuffer>>&);
    uint32_t takeTimestamp();
    void giveBackTimestamps(const std::vector<std::pair<uint32_t, uint32_t>>& entries);  // (pass, entry)
    void countBarrier(const Barrier& br) {
        if (br.full) full.fetch_add(1);  // the Oracle's, by its mark, never by value
    }

    id<MTLDevice> device;
    id<MTL4CommandQueue> queue;
    id<MTL4Compiler> compiler;
    id<MTLComputePipelineState> fill32, tsWait;
    id<MTL4CounterHeap> tsHeaps[kTimestampHeaps];
    id<MTLEvent> tsEvent;
    bool apiValidation = false;
    bool submissionTiming = false;  // DeviceOptions::submissionTiming: off, no interval is read from the feedback
    uint64_t commandBuffersRecycledUncommitted() const override {
        std::lock_guard<std::mutex> l(m);
        return recycledUncommitted;
    }
    ValidationState validationRead;
    double nsPerTick = 1.0;

private:
    void complete();
    void watch();
    id<MTLLibrary> library(const ShaderModule&, std::string& error);

    struct Feedback {
        std::mutex m;
        std::condition_variable cv;
        struct Commits {
            uint32_t left = 0;
            bool dropped = false;
            std::string error;             // the first error's description
            FeedbackDomain domain = FeedbackDomain::None;  // and its domain and code (classifyFeedback)
            long code = 0;
            // Host seconds: the commit, and the first error's arrival with its commit's GPU start and end (0: none).
            double committedAt = 0, errorAt = 0, errorStart = 0, errorEnd = 0;
            bool injected = false;  // the error is a test hook's: no feedback carried it
            double start = 0, end = 0;  // host seconds
            std::vector<std::pair<double, double>> times;  // per commit, its GPU start and end (0: not reported)
        };
        std::map<Serial, Commits> pending;
        uint64_t commitsIn = 0;
    };
    std::shared_ptr<Feedback> feedback = std::make_shared<Feedback>();

    DeviceFacts facts_;
    std::string manifest_;
    // `m` guards the maps, pools and flights, and is held only for their own operations: never across a call that makes
    // or releases memory, a commit or a call into the core. resM guards the residency set, whose commit can take a
    // while; no list takes it.
    mutable std::mutex m, resM, holdM;
    FeedbackHold hold;  // under holdM
    id<MTLResidencySet> residency;
    bool residencyDirty = false;
    // The lifetime rule (binding): an object named by a residency-set removal that is not yet committed stays alive
    // until that commit has returned. The SDK headers state neither that a residency set retains its allocations nor
    // how long a removed one must live, so the backend holds the reference itself. It keeps it longer than the rule
    // asks, through the completion of the next submission committed after the removal, so that no queue commit (nor
    // Apple's GPU validation, which walks the heaps at a commit) meets an object released while a set named it. A
    // defensive order (item G of the plan's M3), not a claimed fix of the crash another lane saw.
    // `removing` under resM (its removal not yet committed); `removed` and `parked` under parkM (committed; then
    // claimed by the next submission, whose completion releases them). The close releases what is left.
    std::vector<id> removing;
    std::mutex parkM;
    std::vector<id> removed;
    std::vector<std::pair<Serial, std::vector<id>>> parked;
    // A submission about to be committed claims every removal committed before it (under parkM).
    void claimRemoved(Serial serial) {
        std::lock_guard<std::mutex> pl(parkM);
        if (!removed.empty()) parked.emplace_back(serial, std::move(removed)), removed.clear();
    }
    // A completed submission releases what it claimed, outside every lock (their deallocation may take a while).
    void releaseParked(Serial done) {
        std::vector<std::pair<Serial, std::vector<id>>> go;
        {
            std::lock_guard<std::mutex> pl(parkM);
            auto it = std::partition(parked.begin(), parked.end(), [&](const auto& x) { return x.first > done; });
            go.assign(std::make_move_iterator(it), std::make_move_iterator(parked.end()));
            parked.erase(it, parked.end());
        }
        Pool pool;
        go.clear();
    }
    uint64_t resAdded = 0, resRemoved = 0;  // since the last commit
    ResidencyStats resStats;
    // Under resM: adds `a` to the residency set and commits it (an allocation is resident before it is handed out).
    void addResident(id<MTLAllocation> a) {
        [residency addAllocation:a];
        countDriver(DriverOp::Residency, DriverClass::ResidencySet);
        ++resAdded;
        residencyDirty = true;
        commitResidency();
    }
    // Under resM: the set's changes committed, timed (wall clock), with what they added and removed.
    void commitResidency() {
        if (!residencyDirty) return;
        const auto t0 = std::chrono::steady_clock::now();
        [residency commit];
        const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        countDriver(DriverOp::Residency, DriverClass::ResidencySet);
        ++resStats.commits, resStats.ns += ns, resStats.maxNs = std::max(resStats.maxNs, ns);
        resStats.added += resAdded, resStats.removed += resRemoved;
        resAdded = resRemoved = 0;
        residencyDirty = false;
        if (!removing.empty()) {
            std::lock_guard<std::mutex> pl(parkM);
            removed.insert(removed.end(), std::make_move_iterator(removing.begin()),
                           std::make_move_iterator(removing.end()));
            removing.clear();
        }
    }
    id<MTLSharedEvent> event;
    id<MTL4Archive> archive;
    id<MTL4PipelineDataSetSerializer> serializer;
    MTL4CompilerTaskOptions* taskOptions;
    std::string cachePath;
    std::atomic<uint64_t> cacheHits{0}, cacheMisses{0}, full{0};
    // testkit::CacheStats' costs (the device's own fill kernel, compiled at open, is not among them: a client's
    // warming counts the client's modules). archiveLookupNs sums the archive's lookups, hits and misses alike, and is
    // disjoint from hitBuildNs and missBuildNs: a hit costs its lookup plus its build by the compiler.
    std::atomic<uint64_t> frontEnds{0}, frontEndNs{0}, hitBuilds{0}, hitBuildNs{0}, missBuilds{0}, missBuildNs{0};
    std::atomic<uint64_t> archiveLookups{0}, archiveLookupNs{0};
    // A module's library, by module id: compiled once per device whatever the threads asking. The first asker compiles
    // with no lock held; an asker for the same module waits for that compile (bounded by it), one for another module
    // does not; a failed compile is not kept, and every waiter gets its error.
    struct LibraryCompile {
        std::mutex m;
        std::condition_variable cv;
        bool done = false;
        id<MTLLibrary> lib = nil;
        std::string error;
    };
    std::map<std::string, std::shared_ptr<LibraryCompile>> libraries;
    std::atomic<uint64_t> nextId{0};
    std::unordered_map<uint64_t, MtlMem> mems;
    std::unordered_map<uint64_t, std::unique_ptr<MtlTex>> textures;  // by texture id (its address)
    id<MTLBuffer> resourceTable;  // the table of resource ids (TableIndex)
    // The free lists (src/pools.h: a second give is a named fatal), all under m.
    struct ObjKey {
        uint64_t operator()(id o) const { return uint64_t(uintptr_t((__bridge void*)o)); }
    };
    template <class T>
    using Objects = HandlePool<T, ObjKey>;
    IndexPool freeEntries{"metal resource table entries"};
    Objects<id<MTL4CommandAllocator>> freeAllocators{"metal command allocators"};
    Objects<id<MTL4CommandBuffer>> freeCommandBuffers{"metal command buffers"};
    uint64_t recycledUncommitted = 0;  // under m
    std::vector<uintptr_t> commitCheck;  // submit's (one submitter at a time): a commit's command buffers, sorted
    Objects<id<MTL4ArgumentTable>> freeTables[2] = {Objects<id<MTL4ArgumentTable>>("metal argument tables"),
                                                    Objects<id<MTL4ArgumentTable>>("metal render argument tables")};
    Objects<id<MTLBuffer>> freeChunks{"metal push chunks"};
    uint32_t tsCurrent = 0, tsUsed[kTimestampHeaps] = {}, tsLive[kTimestampHeaps] = {};
    uint64_t tsEventValue = 0;
    struct Flight {
        Serial serial = 0;
        std::shared_ptr<const SubmissionRec> rec;
        id<MTL4CommandAllocator> headAllocator;
        std::vector<Piece> head;
        uint32_t borrowed = 0;  // the head's first pieces: staged copies' command buffers, which ~MtlUpload gives back
        Inject inject = Inject::None;  // testing: the error its feedback is taken to carry (armNext)
        // Whether a commit of it reached the queue: set as the first commit returns, so a flight made after the loss,
        // or one whose submit threw before committing, says false (the close waits only for committed ones).
        bool committed = false;
        bool signalled = false;  // the shared event's signal of its serial is on the queue, after its commits
    };
    // After a loss nothing native is released or returned to a pool until teardown: a lost device's flights, kept
    // whole (the graveyard), and what giveBack and the pipelines would give back (lostParked). The close waits for the
    // queue once, up to the feedback's bound (reap), and releases all of it in one place. The graveyard is the
    // completion thread's alone, and the close's after it is joined; `lostParked` is under m.
    std::vector<Flight> graveyard;
    std::vector<id> lostParked;
    std::shared_ptr<MtlPipeYard> yard = std::make_shared<MtlPipeYard>();
    void retire(Flight&&);   // gives a finished flight's pieces back, or keeps it in the graveyard; no lock held
    void reap(bool wait);    // gives back the graveyard's ended flights (all of them, after a bounded wait, if `wait`)
    void lose(const std::string& what);  // the completion thread's, on a feedback that means the device is lost
    void abandon(Serial);                // under m
    std::string lostWhat;  // under m, with `lost`
    bool dropGives = false;  // under m: set by the close when a lost device's work outlived the bound (reap)
    bool lost = false;     // under m: set as the completion thread learns of it; what is submitted after fails
    // A submit threw (submitThrew): the loss is marked there, and the completion thread runs the loss routine (lose) as
    // it next looks. `thrown`: what the throwing submit held, under m.
    std::atomic<bool> loseAsked{false};
    Flight thrown;
    void submitInto(const std::shared_ptr<const SubmissionRec>&, Flight&);  // submit's body
    // Under m: the loss is published (`lost`, the pipelines' yard): from here nothing native is released (giveBack and the
    // yard park) and what is submitted is not committed. The first one's text stays.
    void markLost(const std::string& what) {
        if (!lost) lostWhat = what;
        lost = true;
        std::lock_guard<std::mutex> yl(yard->m);
        yard->lost = true;
    }
    std::deque<Flight> flights;
    std::map<std::pair<Serial, uint32_t>, uint64_t> stampsDone;
    // The bracket check (src/brackets.h): each submission from its commit, with its timestamps' raw values (pass,
    // value in ns, commit index) until it is settled; kept without timestamps only while an older one is unsettled.
    struct Tracked {
        brackets::Submission sub;
        std::vector<uint32_t> passes;
        std::vector<uint64_t> values;
        bool settled = false;
    };
    std::map<Serial, Tracked> tracked;
    std::map<Serial, std::vector<std::pair<double, double>>> recentTimes;  // the last 64 completed (testkit's hook)
    void settleBrackets();  // under m
    bool armFail = false, armLose = false, armDrop = false, armLoseDevice = false;
    enum class Throw : uint8_t { None, BeforeCommit, AfterCommit };
    Throw armThrow = Throw::None;  // testing (Hook::ThrowSubmission, ThrowSubmissionAfterCommit): submit throws there
    std::atomic<Serial> doneSerial{0};
    std::condition_variable cv;
    bool stopping = false;
    std::thread completer, watchdog;
    // The watchdog's own: it waits on these, never on `m` or the feedback's lock, so the path that decides to abort
    // takes no lock the completion thread or a submitter can hold.
    std::mutex watchM;
    std::condition_variable watchCv;
    bool watchStop = false;
    // The observer of device ends (observeDeviceEnds; the instrumented arm): a thread that only waits on the shared
    // event and stamps the host clock as each serial's value arrives, taking no lock of the layer's and calling
    // nothing of the core. Its stamp replaces nothing: backendFinished keeps carrying the commit feedback's end, and
    // the stamp is kept beside it, so the observer's lateness (stamp less that end) is measured here, the figure
    // Vulkan's observer cannot give. Off unless asked. It waits on the event alone (level-triggered: no wake can be
    // lost between a submit and its wait), so submit carries nothing of it.
    EndStamps<4096> endStamps;
    std::atomic<bool> observerOn{false}, obsStop{false};
    std::mutex obsM;  // starting and joining it
    std::thread observer;
    void observe();
    mutable std::mutex lateM;     // a leaf: the completion thread appends, a test reads
    std::vector<int64_t> lateness;  // the last 65,536
};

// ---------------------------------------------------------------------------------------------------------------------
// Opening
// ---------------------------------------------------------------------------------------------------------------------

bool MtlBackend::init(const DeviceOptions& opt, std::string* error) {
    submissionTiming = opt.submissionTiming;
    Pool pool;
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    device = MTLCreateSystemDefaultDevice();
    if (!device) return fail("no Metal device in this session");
    if (![device supportsFamily:MTLGPUFamilyMetal4]) return fail(std::string(device.name.UTF8String) + " lacks Metal 4");
    auto envOn = [](const char* v) {
        const char* x = std::getenv(v);
        return x && std::strcmp(x, "1") == 0;
    };
    apiValidation = envOn("MTL_DEBUG_LAYER");
    {
        // Validation as this process has it: any value but "0" counts (Metal reads these when the process starts), and
        // the device's class is recorded beside them (the debug layer wraps the device).
        auto envSet = [](const char* v) -> std::string {
            const char* x = std::getenv(v);
            return x ? x : "";
        };
        const std::string layer = envSet("MTL_DEBUG_LAYER"), shader = envSet("MTL_SHADER_VALIDATION");
        const std::string cls = NSStringFromClass([device class]).UTF8String;
        // The debug layer wraps the device in a class of its own ("...Debug..."): that counts as well as the
        // environment, whichever shows it.
        validationRead.api = (!layer.empty() && layer != "0") || cls.find("Debug") != std::string::npos;
        validationRead.shader = !shader.empty() && shader != "0";
        validationRead.detail = "MTL_DEBUG_LAYER=" + (layer.empty() ? std::string("(unset)") : layer) +
                                "; MTL_SHADER_VALIDATION=" + (shader.empty() ? std::string("(unset)") : shader) +
                                "; device class " + cls;
    }
    // Under any validation the device states (validationRead, which the timed rows read too), every command buffer is
    // fresh: none is pooled for reuse. Metal's validation layer keeps a heap-usage table on an MTL4CommandBuffer across
    // reuse, and at a later commit it messages a heap released since: a fault in the tool on a legal sequence (Apple
    // documents reuse). A local standalone of fifteen cases showed it: reuse faults in every order tried, a fresh
    // buffer per commit never does, and reuse without validation (with zombies on) is clean. Without validation the
    // pool serves, and HeapChurn's unvalidated arm runs that path.
    if (validationRead.on()) freeCommandBuffers.keepNothing();
    if (opt.validation && !(apiValidation && envOn("MTL_SHADER_VALIDATION")))
        return fail("validation asked for, and MTL_DEBUG_LAYER=1 and MTL_SHADER_VALIDATION=1 are not both set for this "
                    "process (Metal reads them when the process starts)");
    NSError* err = nil;
    queue = [device newMTL4CommandQueue];
    MTL4CompilerDescriptor* cd = [MTL4CompilerDescriptor new];
    // Shader validation instruments every pipeline, and an archive of instrumented binaries does not load again: the
    // cache is off under it (cpp/rhi's finding).
    if (!opt.pipelineCache.empty() && !envOn("MTL_SHADER_VALIDATION")) {
        std::string key = std::string(device.name.UTF8String) + "-" +
                          NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String;
        for (char& c : key)
            if (!std::isalnum(static_cast<unsigned char>(c))) c = '-';
        cachePath = opt.pipelineCache + "/metal-" + key + ".mtl4archive";
        NSURL* url = [NSURL fileURLWithPath:str(cachePath)];
        if ([NSFileManager.defaultManager fileExistsAtPath:url.path]) {
            archive = [device newArchiveWithURL:url error:&err];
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
    if (!queue || !compiler || !residency)
        return fail(std::string("queue, compiler or residency set: ") +
                    (err ? err.localizedDescription.UTF8String : "failed"));
    [queue addResidencySet:residency];
    event = [device newSharedEvent];
    tsEvent = [device newEvent];
    resourceTable = [device newBufferWithLength:kResourceTable * 8 options:MTLResourceStorageModeShared];
    freeEntries.limit(0, kResourceTable);
    {
        std::lock_guard<std::mutex> rl(resM);
        addResident(resourceTable);
    }
    id<MTLLibrary> lib = [device newLibraryWithSource:@(kFill32Msl) options:nil error:&err];
    if (lib) {
        id<MTLFunction> f = [lib newFunctionWithName:@"pld_gpu_fill32"];
        id<MTLFunction> w = [lib newFunctionWithName:@"pld_gpu_timestamp_wait"];
        fill32 = f ? [device newComputePipelineStateWithFunction:f error:&err] : nil;
        tsWait = w ? [device newComputePipelineStateWithFunction:w error:&err] : nil;
    }
    if (!fill32 || !tsWait)
        return fail(std::string("the layer's own kernels: ") + (err ? err.localizedDescription.UTF8String : "failed"));
    const uint64_t freq = [device queryTimestampFrequency];
    nsPerTick = freq ? 1e9 / double(freq) : 1.0;

    DeviceFacts& F = facts_;
    F.backend = Backend::Metal;
    F.adapter = device.name.UTF8String;
    F.driver = std::string("macOS ") + NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String;
    F.apiVersion = 4;
    F.appleGpu = true;
    for (uint32_t fam = 7; fam <= 10; ++fam)
        if ([device supportsFamily:MTLGPUFamily(int(MTLGPUFamilyApple1) + int(fam) - 1)]) F.appleFamily = fam;
    F.requiredFeatures = true;
    F.executor = Executor::Hardware;
    F.unifiedMemory = device.hasUnifiedMemory;
    F.deviceLocalMapped = true;
    F.deviceLocalMappedBytes = device.recommendedMaxWorkingSetSize;
    F.subgroupSize = 32;  // a SIMD group on every Apple GPU
    F.sampleCounts = 1u | ([device supportsTextureSampleCount:2] ? 2u : 0u) |
                     ([device supportsTextureSampleCount:4] ? 4u : 0u) | ([device supportsTextureSampleCount:8] ? 8u : 0u);
    F.encoderInterop = kInteropVideoToolbox;
    F.timestamps = freq != 0;
    F.limits.maxSlotBytes = device.maxBufferLength;
    // Metal has no query for it: Apple's feature set tables give 16384 px for Apple7 to Apple9 (cpp/rhi's reading).
    F.limits.maxTextureExtent = 16384;
    for (auto& d : F.limits.maxDispatch) d = kMetalMaxDispatch;  // device_class.h: none tighter confirmed
    F.limits.timestampsPerSubmission = F.timestamps ? kHeapEntries : 0;
    F.limits.timestampsInFlight = F.timestamps ? kTimestampsInFlight : 0;
    F.limits.memoryBudget = device.recommendedMaxWorkingSetSize;
    {
        std::ostringstream o;
        o << "{\"backend\":\"metal\",\"adapter\":\"" << jsonEscape(F.adapter) << "\",\"driver\":\"" << jsonEscape(F.driver)
          << "\",\"appleFamily\":" << F.appleFamily << ",\"families\":{";
        bool first = true;
        for (uint32_t fam = 1; fam <= 10; ++fam) {
            o << (first ? "" : ",") << "\"Apple" << fam
              << "\":" << ([device supportsFamily:MTLGPUFamily(int(MTLGPUFamilyApple1) + int(fam) - 1)] ? "true" : "false");
            first = false;
        }
        o << ",\"Metal4\":true},\"unifiedMemory\":" << (F.unifiedMemory ? "true" : "false")
          << ",\"recommendedMaxWorkingSetSize\":" << device.recommendedMaxWorkingSetSize
          << ",\"maxBufferLength\":" << device.maxBufferLength << ",\"timestampFrequency\":" << freq
          << ",\"sampleCounts\":" << F.sampleCounts << ",\"apiValidation\":" << (apiValidation ? "true" : "false")
          << ",\"validation\":{\"api\":" << (validationRead.api ? "true" : "false")
          << ",\"shader\":" << (validationRead.shader ? "true" : "false") << ",\"detail\":\""
          << jsonEscape(validationRead.detail) << "\"}"
          << ",\"class\":\"" << (F.appleFamily >= 7 ? "apple_tile" : "none") << "\"}";
        manifest_ = o.str();
    }
    completer = std::thread([this] { complete(); });
    watchdog = std::thread([this] { watch(); });
    return true;
}

MtlBackend::~MtlBackend() {
    shutdown();
    @autoreleasepool {
        reap(true);  // a lost device's flights whose work had not been seen to end
        // Serialised only when this device built a pipeline the archive it loaded lacked (with none loaded, every build
        // is a miss): each serialisation leaves a staging folder in Apple's cache that nothing reclaims (one a process,
        // the mini's PipelineCache.ASerialiseInAPrivateCacheFolderIsCounted), so an all-hit process writes nothing
        // and the archive it loaded stays. Every pipeline goes through the serializer, hits included, so a process
        // with both writes both; what the old archive held and this process did not build is not kept, as before.
        if (serializer && !cachePath.empty() && cacheMisses.load() > 0) {
            // Written beside, then moved over the old archive: a reader never sees half of one. Only an error's code is
            // printed: its description can name the file.
            NSString* tmp = [NSString stringWithFormat:@"%s.%d.tmp", cachePath.c_str(), getpid()];
            NSError* err = nil;
            const bool written = [serializer serializeAsArchiveAndFlushToURL:[NSURL fileURLWithPath:tmp] error:&err];
            if (!written || std::rename(tmp.UTF8String, cachePath.c_str()) != 0) {
                std::remove(tmp.UTF8String);
                std::fprintf(stderr, "[gpu][metal] pipeline cache not saved (error %ld)\n",
                             written ? long(errno) : err ? long(err.code) : 0L);
            }
        }
        // Released inside this pool: their deallocation autoreleases. The removals still held (item G) go first: no
        // submission is left to complete, and the set goes below. Then what a loss parked, after reap's wait.
        removing.clear();
        removed.clear();
        parked.clear();
        lostParked.clear();
        {
            std::lock_guard<std::mutex> yl(yard->m);
            yard->parked.clear();
            yard->lost = false;  // a pipeline that outlives the backend is released by its owner, as before
        }
        mems.clear();
        textures.clear();
        libraries.clear();
        freeAllocators.clear();
        freeCommandBuffers.clear();
        freeTables[0].clear();
        freeTables[1].clear();
        freeChunks.clear();
        for (auto& h : tsHeaps) h = nil;
        archive = nil, serializer = nil, taskOptions = nil;
        fill32 = nil, tsWait = nil, tsEvent = nil, event = nil, resourceTable = nil;
        residency = nil, compiler = nil, queue = nil, device = nil;
    }
}

void MtlBackend::shutdown() {
    {
        std::unique_lock<std::mutex> l(m);
        if (stopping) return;
        cv.wait(l, [&] { return flights.empty(); });
        stopping = true;
    }
    cv.notify_all();
    if (completer.joinable()) completer.join();
    {
        std::lock_guard<std::mutex> wl(watchM);
        watchStop = true;
    }
    watchCv.notify_all();
    if (watchdog.joinable()) watchdog.join();
    obsStop = true;  // the observer's wait is bounded at 100 ms
    {
        std::lock_guard<std::mutex> ol(obsM);
        if (observer.joinable()) observer.join();
    }
}

void MtlBackend::observeDeviceEnds() {
    std::lock_guard<std::mutex> ol(obsM);
    if (observer.joinable() || obsStop) return;
    observerOn = true;
    observer = std::thread([this] { observe(); });
}

// As Vulkan's (device_vk.cpp, VkBackend::observe): it waits on the event for the next serial, made or not, 100 ms at a
// time and looks at the stop flag between waits; the close joins it before the event goes. A serial it did not stamp
// has no stamp, and nothing waits for one.
void MtlBackend::observe() {
    Serial next = doneSerial.load() + 1;
    while (!obsStop.load()) {
        uint64_t value = 0;
        @autoreleasepool {
            if (![event waitUntilSignaledValue:next timeoutMS:100]) continue;
            value = event.signaledValue;
        }
        const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
        if (value < next) value = next;
        for (Serial s = next; s <= value; ++s) endStamps.put(s, now);
        next = value + 1;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------------------------------------------------

bool MtlBackend::allocate(MemKind kind, uint64_t bytes, Allocation& out) {
    Pool pool;
    const uint64_t size = std::max<uint64_t>(bytes, 256);
    MtlMem mem;
    // Made outside `m`; joins the residency set under resM.
    countDriver(DriverOp::Made, DriverClass::Memory);
    if (kind == MemKind::Textures) {
        MTLHeapDescriptor* hd = [MTLHeapDescriptor new];
        hd.type = MTLHeapTypePlacement;
        hd.storageMode = MTLStorageModePrivate;
        hd.hazardTrackingMode = MTLHazardTrackingModeUntracked;
        hd.size = size;
        mem.heap = [device newHeapWithDescriptor:hd];
        if (!mem.heap) return false;
        std::lock_guard<std::mutex> rl(resM);
        addResident(mem.heap);
    } else {
        mem.buffer = [device newBufferWithLength:size
                                         options:MTLResourceStorageModeShared | MTLResourceHazardTrackingModeUntracked];
        if (!mem.buffer) return false;
        std::lock_guard<std::mutex> rl(resM);
        addResident(mem.buffer);
    }
    mem.kind = kind, mem.size = size;
    out.id = ++nextId;
    if (mem.buffer) {
        out.buffer = toId(mem.buffer);
        out.address = mem.buffer.gpuAddress;
        out.cpu = static_cast<std::byte*>(mem.buffer.contents);
    }
    out.bytes = bytes;
    std::lock_guard<std::mutex> l(m);
    mems[out.id] = mem;
    return true;
}

bool MtlBackend::allocateTexture(MemKind, const TextureDesc& d, Allocation& out) {
    Pool pool;
    if (toMtl(d.format) == MTLPixelFormatInvalid) return false;
    countDriver(DriverOp::Made, DriverClass::Texture);
    id<MTLTexture> t = [device newTextureWithDescriptor:textureDescriptor(d, MTLStorageModePrivate)];
    if (!t) return false;
    {
        std::lock_guard<std::mutex> rl(resM);
        addResident(t);
    }
    auto x = std::make_unique<MtlTex>(MtlTex{t, d, true});
    out.id = ++nextId;
    out.texture = reinterpret_cast<uint64_t>(x.get());
    out.buffer = toId(t);
    out.bytes = textureBytes(d);
    std::lock_guard<std::mutex> l(m);
    textures[out.texture] = std::move(x);
    return true;
}

Serial MtlBackend::free(const Allocation& a) {
    Pool pool;
    {
        std::lock_guard<std::mutex> l(m);
        if (lost) return kHeldUntilTeardown;  // after a loss nothing is released before the close
    }
    if (a.texture) {
        std::unique_ptr<MtlTex> t;
        {
            std::lock_guard<std::mutex> l(m);
            auto it = textures.find(a.texture);
            if (it == textures.end()) return 0;
            t = std::move(it->second);
            textures.erase(it);
        }
        countDriver(DriverOp::Released, DriverClass::Texture);
        if (t->resident) {
            std::lock_guard<std::mutex> rl(resM);
            [residency removeAllocation:t->texture];
            removing.push_back(t->texture);  // released after the removal's commit and the next submission
            countDriver(DriverOp::Residency, DriverClass::ResidencySet);
            ++resRemoved;
            residencyDirty = true;
        }
        return 0;
    }
    MtlMem mem;
    {
        std::lock_guard<std::mutex> l(m);
        auto it = mems.find(a.id);
        if (it == mems.end()) return 0;
        mem = it->second;
        mems.erase(it);
    }
    // It leaves the residency set at the reclaim step's commit (reclaim), and its memory then.
    countDriver(DriverOp::Released, DriverClass::Memory);
    std::lock_guard<std::mutex> rl(resM);
    if (mem.buffer) [residency removeAllocation:mem.buffer], removing.push_back(mem.buffer);
    if (mem.heap) [residency removeAllocation:mem.heap], removing.push_back(mem.heap);
    countDriver(DriverOp::Residency, DriverClass::ResidencySet);
    ++resRemoved;
    residencyDirty = true;
    return 0;
}

// The end of the core's reclaim step: the removals committed (the only commit that removes). Everything removed was
// used only by completed work.
void MtlBackend::reclaim() {
    Pool pool;
    std::lock_guard<std::mutex> rl(resM);
    commitResidency();
}

TextureFootprint MtlBackend::footprint(const TextureDesc& d) {
    Pool pool;
    const MTLSizeAndAlign sa = [device heapTextureSizeAndAlignWithDescriptor:textureDescriptor(d, MTLStorageModePrivate)];
    return {sa.size, std::max<uint64_t>(1, sa.align)};
}

uint64_t MtlBackend::placeTexture(const Allocation& arena, uint64_t offset, const TextureDesc& d) {
    Pool pool;
    if (toMtl(d.format) == MTLPixelFormatInvalid) return 0;
    id<MTLTexture> t;
    countDriver(DriverOp::Made, DriverClass::Texture);
    if (!arena.id) {
        // A transient texture: tile memory only (MTLStorageModeMemoryless), nothing to make resident.
        t = [device newTextureWithDescriptor:textureDescriptor(d, MTLStorageModeMemoryless)];
    } else {
        id<MTLHeap> heap;
        {
            std::lock_guard<std::mutex> l(m);
            auto it = mems.find(arena.id);
            if (it == mems.end() || !it->second.heap) return 0;
            heap = it->second.heap;
        }
        t = [heap newTextureWithDescriptor:textureDescriptor(d, MTLStorageModePrivate) offset:offset];
    }
    if (!t) return 0;
    auto x = std::make_unique<MtlTex>(MtlTex{t, d, false});
    const uint64_t id = reinterpret_cast<uint64_t>(x.get());
    std::lock_guard<std::mutex> l(m);
    textures[id] = std::move(x);
    return id;
}

Serial MtlBackend::unplaceTexture(uint64_t id) {
    Pool pool;
    std::unique_ptr<MtlTex> t;  // released outside the lock
    std::lock_guard<std::mutex> l(m);
    if (lost) return kHeldUntilTeardown;  // after a loss nothing is released before the close
    auto it = textures.find(id);
    if (it == textures.end()) return 0;
    t = std::move(it->second);
    textures.erase(it);
    countDriver(DriverOp::Released, DriverClass::Texture);
    return 0;
}

TableIndex MtlBackend::tableEntry(const Allocation& a) {
    std::lock_guard<std::mutex> l(m);
    auto t = textures.find(a.texture);
    if (t == textures.end()) return kNoTableIndex;
    const TableIndex i = freeEntries.take(kNoTableIndex);
    if (i == kNoTableIndex) return kNoTableIndex;
    static_cast<uint64_t*>(resourceTable.contents)[i] = t->second->texture.gpuResourceID._impl;
    return i;
}

void MtlBackend::releaseTableEntry(TableIndex i) {
    std::lock_guard<std::mutex> l(m);
    freeEntries.give(i);
}

uint64_t MtlBackend::textureHandle(uint64_t texture, bool) {
    // DescriptorHandle<T> is the texture's MTLResourceID on Metal (Slang 2026.23.1's Metal target).
    id<MTLTexture> t = tex(texture);
    return t ? t.gpuResourceID._impl : 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pipelines
// ---------------------------------------------------------------------------------------------------------------------

namespace {
uint64_t nowNs() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}
}  // namespace

id<MTLLibrary> MtlBackend::library(const ShaderModule& mod, std::string& error) {
    std::shared_ptr<LibraryCompile> c;
    bool compiles = false;
    {
        std::lock_guard<std::mutex> l(m);
        auto& slot = libraries[mod.id];
        if (!slot) slot = std::make_shared<LibraryCompile>(), compiles = true;
        c = slot;
    }
    if (!compiles) {
        std::unique_lock<std::mutex> l(c->m);
        c->cv.wait(l, [&] { return c->done; });  // bounded by the one compile in flight
        if (!c->lib) error = c->error;
        return c->lib;
    }
    id<MTLLibrary> lib = nil;
    std::string why;
    if (mod.msl.empty()) {
        why = "module '" + mod.id + "' has no Metal Shading Language";
    } else {
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [[NSString alloc] initWithBytes:mod.msl.data() length:mod.msl.size() encoding:NSUTF8StringEncoding];
        MTLCompileOptions* co = [MTLCompileOptions new];
        co.mathMode = MTLMathModeSafe;  // results must not depend on reassociation
        co.preserveInvariance = YES;
        ld.options = co;
        ld.name = str(mod.id);
        NSError* err = nil;
        const uint64_t t0 = nowNs();
        lib = [compiler newLibraryWithDescriptor:ld error:&err];
        ++frontEnds, frontEndNs += nowNs() - t0;
        if (!lib)
            why = "module '" + mod.id + "' does not compile: " + (err ? err.localizedDescription.UTF8String : "unknown");
    }
    if (!lib) {  // not kept: a later asker compiles again
        std::lock_guard<std::mutex> l(m);
        auto it = libraries.find(mod.id);
        if (it != libraries.end() && it->second == c) libraries.erase(it);
    }
    {
        std::lock_guard<std::mutex> l(c->m);
        c->lib = lib, c->error = why, c->done = true;
    }
    c->cv.notify_all();
    if (!lib) error = why;
    return lib;
}

uint32_t entrySlots(const ShaderEntry& e) { return e.pushMask ? e.pushMask : 1u << e.pushIndex; }

std::shared_ptr<Pipeline> MtlBackend::computePipeline(const ComputePipelineDesc& d, std::string& error) {
    Pool pool;
    const ShaderModule& mod = *d.module;
    auto e = std::find_if(mod.entries.begin(), mod.entries.end(),
                          [&](const ShaderEntry& x) { return x.name == d.entry && x.stage == EntryStage::Compute; });
    if (e == mod.entries.end()) {
        error = "compute pipeline '" + d.label + "': module '" + mod.id + "' has no compute entry '" + d.entry + "'";
        return nullptr;
    }
    id<MTLLibrary> lib = library(mod, error);
    if (!lib) {
        error = "compute pipeline '" + d.label + "': " + error;
        return nullptr;
    }
    MTL4LibraryFunctionDescriptor* fd = [MTL4LibraryFunctionDescriptor new];
    fd.library = lib;
    fd.name = str(d.entry);
    MTL4ComputePipelineDescriptor* pd = [MTL4ComputePipelineDescriptor new];
    pd.label = str(d.label);
    pd.computeFunctionDescriptor = fd;
    NSError* err = nil;
    bool hit = false;
    if (serializer) {
        const uint64_t a0 = nowNs();
        hit = [archive newComputePipelineStateWithDescriptor:pd error:nil] != nil;
        ++archiveLookups, archiveLookupNs += nowNs() - a0;
        ++(hit ? cacheHits : cacheMisses);
    }
    const uint64_t t0 = nowNs();
    id<MTLComputePipelineState> s = [compiler newComputePipelineStateWithDescriptor:pd
                                                               compilerTaskOptions:taskOptions
                                                                             error:&err];
    ++(hit ? hitBuilds : missBuilds), (hit ? hitBuildNs : missBuildNs) += nowNs() - t0;
    if (!s) {
        error = "compute pipeline '" + d.label + "' rejected: " + (err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    auto p = std::make_shared<MtlPipe>();
    p->yard = yard;
    p->module_ = d.module, p->label_ = d.label, p->compute = s;
    p->threads = MTLSizeMake(e->threads[0], e->threads[1], e->threads[2]);
    p->slots = entrySlots(*e);
    return p;
}

std::shared_ptr<Pipeline> MtlBackend::renderPipeline(const RenderPipelineDesc& d, std::string& error) {
    Pool pool;
    const ShaderModule& mod = *d.module;
    auto find = [&](const std::string& n, EntryStage s) {
        return std::find_if(mod.entries.begin(), mod.entries.end(),
                            [&](const ShaderEntry& x) { return x.name == n && x.stage == s; });
    };
    auto ve = find(d.vertex, EntryStage::Vertex), fe = find(d.fragment, EntryStage::Fragment);
    if (ve == mod.entries.end() || (!d.fragment.empty() && fe == mod.entries.end())) {
        error = "render pipeline '" + d.label + "': module '" + mod.id + "' lacks its entry points";
        return nullptr;
    }
    id<MTLLibrary> lib = library(mod, error);
    if (!lib) {
        error = "render pipeline '" + d.label + "': " + error;
        return nullptr;
    }
    MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
    pd.label = str(d.label);
    MTL4LibraryFunctionDescriptor* vf = [MTL4LibraryFunctionDescriptor new];
    vf.library = lib, vf.name = str(d.vertex);
    pd.vertexFunctionDescriptor = vf;
    if (!d.fragment.empty()) {
        MTL4LibraryFunctionDescriptor* ff = [MTL4LibraryFunctionDescriptor new];
        ff.library = lib, ff.name = str(d.fragment);
        pd.fragmentFunctionDescriptor = ff;
    }
    pd.rasterSampleCount = std::max(1u, d.samples);
    pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
    static const MTLBlendFactor bf[] = {MTLBlendFactorZero, MTLBlendFactorOne, MTLBlendFactorSourceAlpha,
                                        MTLBlendFactorOneMinusSourceAlpha};
    for (size_t i = 0; i < d.colors.size(); ++i) {
        const ColorTargetDesc& c = d.colors[i];
        MTL4RenderPipelineColorAttachmentDescriptor* a = pd.colorAttachments[i];
        a.pixelFormat = toMtl(c.format);
        a.blendingState = c.blend ? MTL4BlendStateEnabled : MTL4BlendStateDisabled;
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = bf[size_t(c.src)];
        a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = bf[size_t(c.dst)];
        a.rgbBlendOperation = a.alphaBlendOperation = MTLBlendOperationAdd;
        MTLColorWriteMask wm = MTLColorWriteMaskNone;
        if (c.writeMask & 1) wm |= MTLColorWriteMaskRed;
        if (c.writeMask & 2) wm |= MTLColorWriteMaskGreen;
        if (c.writeMask & 4) wm |= MTLColorWriteMaskBlue;
        if (c.writeMask & 8) wm |= MTLColorWriteMaskAlpha;
        a.writeMask = wm;
    }
    NSError* err = nil;
    bool hit = false;
    if (serializer) {
        const uint64_t a0 = nowNs();
        hit = [archive newRenderPipelineStateWithDescriptor:pd error:nil] != nil;
        ++archiveLookups, archiveLookupNs += nowNs() - a0;
        ++(hit ? cacheHits : cacheMisses);
    }
    const uint64_t t0 = nowNs();
    id<MTLRenderPipelineState> s = [compiler newRenderPipelineStateWithDescriptor:pd
                                                             compilerTaskOptions:taskOptions
                                                                           error:&err];
    ++(hit ? hitBuilds : missBuilds), (hit ? hitBuildNs : missBuildNs) += nowNs() - t0;
    if (!s) {
        error = "render pipeline '" + d.label + "' rejected: " + (err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    static const MTLCompareFunction cmp[] = {MTLCompareFunctionAlways, MTLCompareFunctionLess,
                                             MTLCompareFunctionLessEqual, MTLCompareFunctionGreater,
                                             MTLCompareFunctionGreaterEqual, MTLCompareFunctionEqual};
    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    if (d.depth != Format::Undefined) {
        dd.depthCompareFunction = cmp[size_t(d.depthCompare)];
        dd.depthWriteEnabled = d.depthWrite;
    }
    auto p = std::make_shared<MtlPipe>();
    p->yard = yard;
    p->module_ = d.module, p->label_ = d.label, p->render = s;
    p->depth = [device newDepthStencilStateWithDescriptor:dd];
    p->slots = entrySlots(*ve) | (fe != mod.entries.end() ? entrySlots(*fe) : 0u);
    return p;
}

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

id<MTL4CommandAllocator> MtlBackend::takeAllocator() {
    std::lock_guard<std::mutex> l(m);
    id<MTL4CommandAllocator> a = freeAllocators.take();
    if (!a) return countDriver(DriverOp::Made, DriverClass::CommandPool), [device newCommandAllocator];
    [a reset];
    return a;
}
id<MTL4CommandBuffer> MtlBackend::takeCommandBuffer() {
    std::lock_guard<std::mutex> l(m);
    if (id<MTL4CommandBuffer> c = freeCommandBuffers.take()) return c;
    countDriver(DriverOp::Made,
                freeCommandBuffers.keepsNothing() ? DriverClass::ValidationCommandBuffer : DriverClass::CommandBuffer);
    return [device newCommandBuffer];
}
id<MTL4ArgumentTable> MtlBackend::takeTable(bool render) {
    if (!apiValidation) {
        std::lock_guard<std::mutex> l(m);
        if (id<MTL4ArgumentTable> t = freeTables[render ? 1 : 0].take()) return t;
    }
    MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
    ad.maxBufferBindCount = kTableSlots;
    ad.initializeBindings = YES;
    NSError* err = nil;
    countDriver(DriverOp::Made, apiValidation ? DriverClass::ValidationArgumentTable : DriverClass::ArgumentTable);
    id<MTL4ArgumentTable> t = [device newArgumentTableWithDescriptor:ad error:&err];
    if (!t) core->raise(std::string("metal: no argument table: ") + (err ? err.localizedDescription.UTF8String : "failed"));
    return t;
}
id<MTLBuffer> MtlBackend::takeChunk() {
    {
        std::lock_guard<std::mutex> l(m);
        if (id<MTLBuffer> c = freeChunks.take()) return c;
    }
    countDriver(DriverOp::Made, DriverClass::PushChunk);
    id<MTLBuffer> c = [device newBufferWithLength:kPushChunk
                                          options:MTLResourceStorageModeShared | MTLResourceHazardTrackingModeUntracked];
    if (c) {
        std::lock_guard<std::mutex> rl(resM);
        addResident(c);
    }
    return c;
}
void MtlBackend::giveBack(id<MTL4CommandAllocator> a, std::vector<Piece>& pieces, id<MTL4ArgumentTable> t,
                          std::vector<id<MTLBuffer>>& chunks) {
    std::lock_guard<std::mutex> l(m);
    if (dropGives) return;  // the close, after a lost device's work did not signal: released by their holders, not kept
    if (lost) {  // after a loss nothing goes back to be used again: parked until the close
        if (a) lostParked.push_back(a);
        for (Piece& p : pieces) lostParked.push_back(p.cmd);
        if (t) lostParked.push_back(t);
        for (id<MTLBuffer> c : chunks) lostParked.push_back(c);
        return;
    }
    if (a) freeAllocators.give(a);
    for (Piece& p : pieces) {
        recycledUncommitted += !p.committed;  // testing (testkit::commandBuffersRecycledUncommitted): stays 0
        if (!freeCommandBuffers.give(p.cmd)) countDriver(DriverOp::Released, DriverClass::ValidationCommandBuffer);
    }
    if (t && !apiValidation) freeTables[0].give(t);  // a list's table serves either kind of encoder
    for (id<MTLBuffer> c : chunks) freeChunks.give(c);
}

void MtlBackend::giveBackTimestamps(const std::vector<std::pair<uint32_t, uint32_t>>& entries) {
    std::lock_guard<std::mutex> l(m);
    for (auto [pass, e] : entries) --tsLive[e / kHeapEntries];
}

uint32_t MtlBackend::takeTimestamp() {
    std::lock_guard<std::mutex> l(m);
    uint32_t live = 0;
    for (uint32_t x : tsLive) live += x;
    if (live >= kTimestampsInFlight) return ~0u;
    if (tsHeaps[tsCurrent] && tsUsed[tsCurrent] == kHeapEntries) {
        const uint32_t next = (tsCurrent + 1) % kTimestampHeaps;
        if (tsLive[next]) return ~0u;  // still read by a submission in flight (the bound above keeps this rare)
        tsCurrent = next;
        if (tsHeaps[next]) [tsHeaps[next] invalidateCounterRange:NSMakeRange(0, kHeapEntries)];
        tsUsed[next] = 0;
    }
    if (!tsHeaps[tsCurrent]) {
        MTL4CounterHeapDescriptor* hd = [MTL4CounterHeapDescriptor new];
        hd.type = MTL4CounterHeapTypeTimestamp;
        hd.count = kHeapEntries;
        NSError* err = nil;
        tsHeaps[tsCurrent] = [device newCounterHeapWithDescriptor:hd error:&err];
        if (!tsHeaps[tsCurrent]) return ~0u;
        [tsHeaps[tsCurrent] invalidateCounterRange:NSMakeRange(0, kHeapEntries)];
    }
    ++tsLive[tsCurrent];
    return tsCurrent * kHeapEntries + tsUsed[tsCurrent]++;
}

MtlList::MtlList(MtlBackend& backend) : b(backend) {
    Pool pool;
    allocator = b.takeAllocator();
    cmd = b.takeCommandBuffer();
    [cmd beginCommandBufferWithAllocator:allocator];
    if (!b.apiValidation) table = b.takeTable(false);
}

MtlList::~MtlList() {
    Pool pool;
    if (!ended) {
        endEncoder();
        [cmd endCommandBuffer];
        pieces.push_back({cmd, false});
    }
    // A command buffer never committed (a list refused or dropped, or a submitted list's empty piece, which submit
    // skips) is not given back: it is released here, before its allocator goes back, as cpp/rhi reuses a command buffer
    // only once committed. When this backend reused dropped lists' ended, never committed command buffers, the next
    // list's first commit ran zero-length and its timestamp read unwritten (the mini, gate run 20261212-043330): the
    // suspected cause, which Timestamps.AListNeverSubmittedGivesItsEntriesBack confirms or refutes.
    std::erase_if(pieces, [](const Piece& p) { return !p.committed; });
    b.giveBack(allocator, pieces, b.apiValidation ? nil : table, chunks);
    if (b.apiValidation && table) countDriver(DriverOp::Released, DriverClass::ValidationArgumentTable);
    // Its timestamp entries go back here, whether or not it was submitted: a list refused or dropped before submission
    // holds them as one in flight does (the completion read them, if it was submitted, before letting it go).
    if (!timestamps.empty()) b.giveBackTimestamps(timestamps);
}

void MtlList::endEncoder() {
    if (encoder) [encoder endEncoding];
    encoder = nil;
    kind = Encoder::None;
    nativeOpen = false;
}

void MtlList::beginEncoder(Encoder k, const PassOpen& po) {
    endEncoder();
    encoded = true;
    countEncoder();
    if (b.apiValidation) {  // a fresh one: nothing left bound by another pass; the last one's reference goes
        if (table) countDriver(DriverOp::Released, DriverClass::ValidationArgumentTable);
        table = b.takeTable(k == Encoder::Render);
    }
    if (k == Encoder::Render) {
        MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
        uint32_t color = 0, w = 0, h = 0;
        for (const AttachmentView& a : po.attachments) {
            id<MTLTexture> t = b.tex(a.slot.texture);
            if (!t) continue;
            MTLRenderPassAttachmentDescriptor* x = a.depth ? (MTLRenderPassAttachmentDescriptor*)pd.depthAttachment
                                                           : (MTLRenderPassAttachmentDescriptor*)pd.colorAttachments[color++];
            x.texture = t;
            x.level = a.att.level;
            x.slice = a.att.layer;
            x.loadAction = a.att.load ? MTLLoadActionLoad
                           : (a.att.discard && !a.poisonClear) ? MTLLoadActionDontCare
                                                               : MTLLoadActionClear;
            x.storeAction = a.att.store && t.storageMode != MTLStorageModeMemoryless ? MTLStoreActionStore
                                                                                      : MTLStoreActionDontCare;
            const TextureDesc& d = a.slot.desc;
            if (a.depth) {
                pd.depthAttachment.clearDepth =
                    a.poisonClear ? double(a.poisonPattern & 0xFFFFu) / 65535.0 : double(a.att.clearDepth);
            } else {
                MTLClearColor c = MTLClearColorMake(a.att.clear[0], a.att.clear[1], a.att.clear[2], a.att.clear[3]);
                if (a.poisonClear) {
                    // The pattern as the target's clear value (Vulkan's poisonClear, the same values).
                    const uint32_t p = a.poisonPattern;
                    if (d.format == Format::R32Uint) {
                        c = MTLClearColorMake(double(p), double(p), double(p), double(p));
                    } else if (d.format == Format::R32Float || d.format == Format::RG32Float ||
                               d.format == Format::RGBA32Float) {
                        float v;
                        std::memcpy(&v, &p, 4);
                        if (v != v) v = 0.5f;
                        c = MTLClearColorMake(v, v, v, v);
                    } else {
                        c = MTLClearColorMake((p & 0xFF) / 255.0, ((p >> 8) & 0xFF) / 255.0, ((p >> 16) & 0xFF) / 255.0,
                                              ((p >> 24) & 0xFF) / 255.0);
                    }
                }
                pd.colorAttachments[color - 1].clearColor = c;
            }
            w = std::max(1u, d.width >> a.att.level), h = std::max(1u, d.height >> a.att.level);
        }
        MTL4RenderEncoderOptions options = MTL4RenderEncoderOptionNone;
        if (po.suspending) options |= MTL4RenderEncoderOptionSuspending;
        if (po.resuming) options |= MTL4RenderEncoderOptionResuming;
        id<MTL4RenderCommandEncoder> re = [cmd renderCommandEncoderWithDescriptor:pd options:options];
        encoder = re;
        [re setViewport:MTLViewport{0, 0, double(w), double(h), 0, 1}];
        MTLScissorRect sc{0, 0, w, h};
        if (po.area.width) sc = {po.area.x, po.area.y, po.area.width, po.area.height};
        [re setScissorRect:sc];
        [re setCullMode:MTLCullModeNone];
        [re setFrontFacingWinding:MTLWindingCounterClockwise];
        if (table) [re setArgumentTable:table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
    } else {
        id<MTL4ComputeCommandEncoder> ce = [cmd computeCommandEncoder];
        encoder = ce;
        if (table) [ce setArgumentTable:table];
    }
    kind = k;
}

void MtlList::barrier(const Barrier& br) {
    if (!encoder) return;
    const MTLStages own = kind == Encoder::Render ? kRenderStages : kComputeStages;
    const MTL4VisibilityOptions vis = (br.dep.srcAccess & kAccWrites) ? MTL4VisibilityOptionDevice : MTL4VisibilityOptionNone;
    MTLStages before = mtlStages(br.dep.dstStages) & own;
    if (!before) before = own;
    b.countBarrier(br);
    if (br.kind == Barrier::Consumer) {
        const MTLStages after = br.dep == kFullDep ? kWriterStages : mtlStages(br.dep.srcStages);
        if (after) [encoder barrierAfterQueueStages:after beforeStages:before visibilityOptions:vis];
    } else if (br.kind == Barrier::Encoder) {
        MTLStages after = mtlStages(br.dep.srcStages) & own;
        if (!after) after = own;
        [encoder barrierAfterEncoderStages:after beforeEncoderStages:before visibilityOptions:vis];
    }
}

id<MTL4ComputeCommandEncoder> MtlList::computeEncoder() {
    if (kind != Encoder::Compute) {
        // Not expected: the derivation opens a compute encoder ahead of every copy and fill.
        PassOpen none;
        beginEncoder(Encoder::Compute, none);
    }
    return (id<MTL4ComputeCommandEncoder>)encoder;
}

void MtlList::bindPush(const void* push, uint32_t bytes, uint32_t slots) {
    if (!bytes || !push || !table) return;
    uint64_t off = (chunkUsed + 15) & ~uint64_t(15);  // a pushed block's alignment in the constant address space
    // Room for a whole pushed block after it: every buffer index an entry takes is bound here, and Metal's validation
    // checks each against the largest block the entry's module declares.
    if (chunks.empty() || off + kPushBytes > kPushChunk) {
        id<MTLBuffer> c = b.takeChunk();
        if (!c) {
            b.core->raise("metal: no memory for pushed data");
            return;
        }
        chunks.push_back(c);
        off = 0;
    }
    id<MTLBuffer> c = chunks.back();
    std::memcpy(static_cast<std::byte*>(c.contents) + off, push, bytes);
    chunkUsed = off + bytes;
    for (uint32_t s = slots; s; s &= s - 1) [table setAddress:c.gpuAddress + off atIndex:NSUInteger(__builtin_ctz(s))];
}

void MtlList::fill(const SlotView& dst, uint64_t offset, uint64_t size, uint32_t value) {
    id<MTL4ComputeCommandEncoder> ce = computeEncoder();
    const uint8_t b0 = uint8_t(value);
    if (value == uint32_t(b0) * 0x01010101u) {
        [ce fillBuffer:bufferOf(dst.buffer) range:NSMakeRange(dst.offset + offset, size) value:b0];
        return;
    }
    struct {
        uint64_t dst;
        uint32_t count, value;
    } push{bufferOf(dst.buffer).gpuAddress + dst.offset + offset, uint32_t(size / 4), value};
    [ce setComputePipelineState:b.fill32];
    bindPush(&push, sizeof push, 1u);
    [ce dispatchThreadgroups:MTLSizeMake((push.count + 63) / 64, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
}

void MtlList::writeTimestamp(uint32_t pass) {
    endEncoder();
    if (!b.facts().timestamps) return;
    const uint32_t entry = b.takeTimestamp();
    if (entry == ~0u) {
        b.core->raise("metal: a Timestamp pass beyond the timestamps in flight (DeviceLimits::timestampsInFlight)");
        return;
    }
    id<MTL4ComputeCommandEncoder> ce = [cmd computeCommandEncoder];
    [ce barrierAfterQueueStages:kWriterStages beforeStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionNone];
    [ce setComputePipelineState:b.tsWait];
    [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [ce writeTimestampWithGranularity:MTL4TimestampGranularityPrecise
                             intoHeap:b.tsHeaps[entry / kHeapEntries]
                              atIndex:entry % kHeapEntries];
    [ce endEncoding];
    [cmd endCommandBuffer];
    pieces.push_back({cmd, true});
    cmd = b.takeCommandBuffer();
    [cmd beginCommandBufferWithAllocator:allocator];
    encoded = false;
    timestamps.push_back({pass, entry});
}

void MtlList::open(const PassOpen& po) {
    Pool pool;
    for (const Command& c : po.lowered) {
        if (c.kind == Command::BeginEncoder) beginEncoder(c.encoder, po);
        else if (c.kind == Command::Barrier) barrier(c.barrier);
    }
    switch (po.kind) {
        case PassKind::Compute:
        case PassKind::Render: break;
        case PassKind::Native: nativeOpen = encoder != nil; break;
        case PassKind::Copy: {
            id<MTL4ComputeCommandEncoder> ce = computeEncoder();
            const SlotView &s = po.src, &d = po.dst;
            if (!s.isTexture() && !d.isTexture()) {
                [ce copyFromBuffer:bufferOf(s.buffer)
                         sourceOffset:s.offset + po.srcOffset
                             toBuffer:bufferOf(d.buffer)
                    destinationOffset:d.offset + po.dstOffset
                                 size:po.size];
                break;
            }
            const SlotView& tv = s.isTexture() ? s : d;
            id<MTLTexture> t = b.tex(tv.texture);
            if (!t) break;
            const uint32_t w = std::max(1u, tv.desc.width >> po.level), h = std::max(1u, tv.desc.height >> po.level);
            const uint64_t row = po.bytesPerRow ? po.bytesPerRow : w * texelBytes(tv.desc.format);
            if (s.isTexture()) {
                [ce copyFromTexture:t
                             sourceSlice:0
                             sourceLevel:po.level
                            sourceOrigin:MTLOriginMake(0, 0, 0)
                              sourceSize:MTLSizeMake(w, h, 1)
                                toBuffer:bufferOf(d.buffer)
                       destinationOffset:d.offset + po.dstOffset
                  destinationBytesPerRow:row
                destinationBytesPerImage:row * h];
            } else {
                [ce copyFromBuffer:bufferOf(s.buffer)
                           sourceOffset:s.offset + po.srcOffset
                      sourceBytesPerRow:row
                    sourceBytesPerImage:row * h
                             sourceSize:MTLSizeMake(w, h, 1)
                              toTexture:t
                       destinationSlice:0
                       destinationLevel:po.level
                      destinationOrigin:MTLOriginMake(0, 0, 0)];
            }
            break;
        }
        case PassKind::Fill: fill(po.dst, po.dstOffset, po.size, po.value); break;
        case PassKind::HandOff: break;  // encoder surfaces are M5's
        case PassKind::Timestamp: writeTimestamp(po.pass); break;
    }
}

void MtlList::dispatch(Pipeline& p, const void* push, uint32_t bytes, uint32_t x, uint32_t y, uint32_t z) {
    Pool pool;
    auto& mp = static_cast<MtlPipe&>(p);
    id<MTL4ComputeCommandEncoder> ce = computeEncoder();
    [ce setComputePipelineState:mp.compute];
    bindPush(push, bytes, mp.slots);
    [ce dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:mp.threads];
}
void MtlList::dispatchIndirect(Pipeline& p, const void* push, uint32_t bytes, const SlotView& a, uint64_t offset) {
    Pool pool;
    auto& mp = static_cast<MtlPipe&>(p);
    id<MTL4ComputeCommandEncoder> ce = computeEncoder();
    [ce setComputePipelineState:mp.compute];
    bindPush(push, bytes, mp.slots);
    [ce dispatchThreadgroupsWithIndirectBuffer:bufferOf(a.buffer).gpuAddress + a.offset + offset
                         threadsPerThreadgroup:mp.threads];
}
void MtlList::draw(Pipeline& p, const void* push, uint32_t bytes, uint32_t vertices, uint32_t instances) {
    Pool pool;
    auto& mp = static_cast<MtlPipe&>(p);
    if (kind != Encoder::Render) return;
    id<MTL4RenderCommandEncoder> re = (id<MTL4RenderCommandEncoder>)encoder;
    [re setRenderPipelineState:mp.render];
    [re setDepthStencilState:mp.depth];
    bindPush(push, bytes, mp.slots);
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:vertices instanceCount:instances];
}
void MtlList::drawIndirect(Pipeline& p, const void* push, uint32_t bytes, const SlotView& a, uint64_t offset) {
    Pool pool;
    auto& mp = static_cast<MtlPipe&>(p);
    if (kind != Encoder::Render) return;
    id<MTL4RenderCommandEncoder> re = (id<MTL4RenderCommandEncoder>)encoder;
    [re setRenderPipelineState:mp.render];
    [re setDepthStencilState:mp.depth];
    bindPush(push, bytes, mp.slots);
    [re drawPrimitives:MTLPrimitiveTypeTriangle indirectBuffer:bufferOf(a.buffer).gpuAddress + a.offset + offset];
}

void MtlList::end() {
    Pool pool;
    endEncoder();
    [cmd endCommandBuffer];
    pieces.push_back({cmd, false, !encoded});
    cmd = nil;
    ended = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Submission and completion
// ---------------------------------------------------------------------------------------------------------------------

// A staged copy's command buffer, recorded at commit (NX3). The submission that carries it holds it; its allocator and
// command buffer go back when the last reference goes (after that submission has ended, or at once if none did).
class MtlUpload final : public NativeUpload {
public:
    MtlUpload(MtlBackend& b) : b(b) {}
    // Its one owner: submit commits its command buffer in the head but keeps it out of what the completion gives back.
    // One never committed is released, not reused, as a list's is.
    ~MtlUpload() override {
        Pool pool;
        std::vector<Piece> pieces;
        if (committed) pieces.push_back({cmd, false, false, true});
        std::vector<id<MTLBuffer>> none;
        b.giveBack(allocator, pieces, nil, none);
    }
    MtlBackend& b;
    id<MTL4CommandAllocator> allocator;
    id<MTL4CommandBuffer> cmd;
    std::atomic<bool> committed{false};
};

std::shared_ptr<NativeUpload> MtlBackend::recordUpload(const UploadRec& up, std::span<const Command> lowered) {
    Pool pool;
    auto u = std::make_shared<MtlUpload>(*this);
    u->allocator = takeAllocator();
    u->cmd = takeCommandBuffer();
    [u->cmd beginCommandBufferWithAllocator:u->allocator];
    id<MTL4ComputeCommandEncoder> ce = [u->cmd computeCommandEncoder];
    recordCopies(ce, lowered, {&up, 1});
    [ce endEncoding];
    [u->cmd endCommandBuffer];
    return u;
}

void MtlBackend::recordCopies(id<MTL4ComputeCommandEncoder> ce, std::span<const Command> cmds,
                              std::span<const UploadRec> ups) {
    for (const Command& c : cmds) {
        if (c.kind == Command::Barrier) {
            countBarrier(c.barrier);
            const MTLStages after = c.barrier.dep == kFullDep ? kWriterStages : mtlStages(c.barrier.dep.srcStages);
            const MTLStages before = mtlStages(c.barrier.dep.dstStages);
            if (c.barrier.kind == Barrier::Producer)
                [ce barrierAfterStages:after beforeQueueStages:before visibilityOptions:MTL4VisibilityOptionDevice];
            else if (c.barrier.kind == Barrier::Consumer)
                [ce barrierAfterQueueStages:after
                               beforeStages:before & kComputeStages
                          visibilityOptions:MTL4VisibilityOptionDevice];
        } else if (c.kind == Command::Upload) {
            const UploadRec& u = ups[c.pass];
            if (u.texture) {
                id<MTLTexture> t = tex(u.target.texture);
                if (!t) continue;
                const uint32_t w = std::max(1u, u.desc.width), h = std::max(1u, u.desc.height);
                const uint64_t row = w * texelBytes(u.desc.format);
                for (uint32_t layer = 0; layer < std::max(1u, u.desc.layers); ++layer)
                    [ce copyFromBuffer:bufferOf(u.staging.buffer)
                               sourceOffset:row * h * layer
                          sourceBytesPerRow:row
                        sourceBytesPerImage:row * h
                                 sourceSize:MTLSizeMake(w, h, 1)
                                  toTexture:t
                           destinationSlice:layer
                           destinationLevel:0
                          destinationOrigin:MTLOriginMake(0, 0, 0)];
            } else {
                [ce copyFromBuffer:bufferOf(u.staging.buffer)
                         sourceOffset:0
                             toBuffer:bufferOf(u.target.buffer)
                    destinationOffset:u.offset
                                 size:u.bytes];
            }
        }
    }
}

void MtlBackend::submit(const std::shared_ptr<const SubmissionRec>& rec) {
    Flight f;
    f.serial = rec->serial;
    f.rec = rec;
    try {
        submitInto(rec, f);
    } catch (...) {
        // What it holds may be on the queue already (a commit made before the throw): kept for submitThrew, so no last
        // reference to an allocator or command buffer the GPU may still run is dropped on the way out. A commit that
        // reached the queue gets its serial's signal behind it, so the close's wait for it ends when its work does,
        // not at the feedback's bound.
        if (f.committed && !f.signalled) {
            try {
                [queue signalEvent:event value:rec->serial];
                f.signalled = true;
            } catch (...) {  // the queue's own failure: the close waits for it up to the bound
            }
        }
        std::lock_guard<std::mutex> l(m);
        thrown = std::move(f);
        throw;
    }
}

void MtlBackend::submitInto(const std::shared_ptr<const SubmissionRec>& rec, Flight& f) {
    Pool pool;
    {
        // Nothing is committed to a lost device: the completion thread fails it. Whether Metal would fail a commit
        // after a revocation is not observed; the layer makes it so by not committing.
        std::lock_guard<std::mutex> l(m);
        if (lost) {
            lastSubmitted.store(rec->serial, std::memory_order_relaxed);
            flights.push_back(std::move(f));
            cv.notify_all();
            return;
        }
    }
    // The head: the staged copies recorded at commit (NX3), attached in order; else the upload batch, on a compute
    // encoder of its own, and the producer barrier after it.
    bool hasHead = false;
    for (const Command& c : rec->head) hasHead |= c.kind == Command::Upload || c.kind == Command::Barrier;
    for (const auto& n : rec->nativeUploads) f.head.push_back({static_cast<MtlUpload&>(*n).cmd, false});
    f.borrowed = uint32_t(f.head.size());
    if (hasHead && rec->nativeUploads.empty()) {
        f.headAllocator = takeAllocator();
        id<MTL4CommandBuffer> hc = takeCommandBuffer();
        [hc beginCommandBufferWithAllocator:f.headAllocator];
        id<MTL4ComputeCommandEncoder> ce = [hc computeCommandEncoder];
        recordCopies(ce, rec->head, rec->uploads);
        [ce endEncoding];
        [hc endCommandBuffer];
        f.head.push_back({hc, false});
    }
    // The commits: runs of command buffers, each ending at a piece a timestamp ended.
    std::vector<std::vector<id<MTL4CommandBuffer>>> commits(1);
    std::vector<bool> afterTimestamp(1, false);
    Tracked t;  // the bracket check's record: which commit each timestamp ends
    for (Piece& p : f.head) commits.back().push_back(p.cmd), p.committed = true;
    for (const auto& n : rec->nativeUploads) static_cast<MtlUpload&>(*n).committed = true;
    for (const SegmentRec& s : rec->segments)
        for (const auto& n : s.native) {
            if (!n) continue;
            MtlList& list = static_cast<MtlList&>(*n);
            size_t stamp = 0;
            for (Piece& p : list.pieces) {
                if (!p.empty) commits.back().push_back(p.cmd), p.committed = true;
                if (p.timestamp) {
                    t.passes.push_back(list.timestamps[stamp++].first);
                    t.sub.stampCommits.push_back(uint32_t(commits.size() - 1));
                    afterTimestamp.back() = true;
                    commits.emplace_back();
                    afterTimestamp.push_back(false);
                }
            }
        }
    if (commits.back().empty()) commits.pop_back(), afterTimestamp.pop_back();
    // One command buffer at two places of one commit is a pool defect (the debug layer stops on it; without it the
    // object would be begun and committed twice): a named fatal on every run. A sort of the commit's addresses, n log n
    // in its command buffers (one per list piece and staged copy), into a list kept across submissions (one submitter
    // at a time), so nothing is allocated once warmed.
    for (const auto& c : commits) {
        commitCheck.clear();
        for (id<MTL4CommandBuffer> x : c) commitCheck.push_back(uintptr_t((__bridge void*)x));
        std::sort(commitCheck.begin(), commitCheck.end());
        if (auto at = std::adjacent_find(commitCheck.begin(), commitCheck.end()); at != commitCheck.end())
            poolFatal("metal commit", "committed at two places of one commit", *at);
    }
    bool lose, drop;
    Throw throwAt;
    const double committedAt = hostSeconds();
    {
        std::lock_guard<std::mutex> l(m);
        f.inject = std::exchange(armLoseDevice, false) ? Inject::Loss
                   : std::exchange(armFail, false)     ? Inject::Verdict
                                                       : Inject::None;
        lose = std::exchange(armLose, false);
        drop = std::exchange(armDrop, false);
        throwAt = std::exchange(armThrow, Throw::None);
        t.sub.serial = rec->serial;
        t.sub.committedAt = committedAt;
        t.sub.doneAtCommit = doneSerial.load();
        tracked[rec->serial] = std::move(t);
    }
    {
        std::lock_guard<std::mutex> l(feedback->m);
        auto& c = feedback->pending[rec->serial];
        c.left = uint32_t(commits.size());
        c.dropped = drop;
        c.times.assign(commits.size(), {0.0, 0.0});
        c.committedAt = committedAt;
        if (f.inject == Inject::Loss)
            c.domain = FeedbackDomain::Queue, c.code = MTL4CommandQueueErrorAccessRevoked, c.injected = true,
            c.error = "injected by the test hook (testkit::Hook::LoseDevice)";
    }
    const Serial serial = rec->serial;
    const bool timing = submissionTiming;
    claimRemoved(serial);  // what free() removed stays alive until this submission completes
    if (throwAt == Throw::BeforeCommit) throw std::runtime_error("the Metal submit threw before its commit (testing: ThrowSubmission)");
    for (size_t i = 0; i < commits.size(); ++i) {
        std::shared_ptr<Feedback> fb = feedback;
        MTL4CommitOptions* opts = [MTL4CommitOptions new];
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> r) {
          @autoreleasepool {  // on Metal's thread, which has none: r.error is autoreleased
              std::lock_guard<std::mutex> l(fb->m);
              auto it = fb->pending.find(serial);
              if (it == fb->pending.end() || it->second.dropped) return;
              if (NSError* e = r.error; e && it->second.error.empty()) {
                  it->second.error = e.localizedDescription.UTF8String;
                  const bool queueErr = [e.domain isEqualToString:MTL4CommandQueueErrorDomain];
                  const bool bufferErr = [e.domain isEqualToString:MTLCommandBufferErrorDomain];
                  it->second.domain = queueErr    ? FeedbackDomain::Queue
                                      : bufferErr ? FeedbackDomain::CommandBuffer
                                                  : FeedbackDomain::Other;
                  it->second.code = long(e.code);
                  it->second.errorAt = hostSeconds();  // as it arrives, not as the completion thread reads it
                  it->second.errorStart = r.GPUStartTime, it->second.errorEnd = r.GPUEndTime;
              }
              if (i < it->second.times.size()) it->second.times[i] = {r.GPUStartTime, r.GPUEndTime};
              if (timing) {  // the submission's interval (DeviceOptions::submissionTiming); per-commit times always
                  if (r.GPUStartTime > 0 && (it->second.start == 0 || r.GPUStartTime < it->second.start))
                      it->second.start = r.GPUStartTime;
                  it->second.end = std::max(it->second.end, r.GPUEndTime);
              }
              if (it->second.left) --it->second.left;
              ++fb->commitsIn;
              fb->cv.notify_all();
          }
        }];
        [queue commit:commits[i].data() count:commits[i].size() options:opts];
        f.committed = true;
        if (afterTimestamp[i]) {
            // Nothing after the timestamp starts before its sample is written (the file's header comment).
            std::lock_guard<std::mutex> l(m);
            [queue signalEvent:tsEvent value:++tsEventValue];
            [queue waitForEvent:tsEvent value:tsEventValue];
        }
    }
    if (throwAt == Throw::AfterCommit)
        throw std::runtime_error("the Metal submit threw after its commit (testing: ThrowSubmissionAfterCommit)");
    if (!lose) [queue signalEvent:event value:serial], f.signalled = true;  // testing: a lost completion signal
    f.committed = true;
    {
        std::lock_guard<std::mutex> l(m);
        lastSubmitted.store(serial, std::memory_order_relaxed);
        flights.push_back(std::move(f));
    }
    cv.notify_all();
}

// A submit that threw (core.h): the device is lost. The submission is taken if submit had not taken it, with what the
// throwing submit held and whether a commit of it reached the queue: its record and lists are kept, as a lost device's
// flight whose work may still run, until the close (the graveyard). The completion thread then runs the loss routine
// (lose), never this thread: it holds the front flight outside the lock. What submit's frame held of Objective-C objects
// leaks on the way out (this file is not built with -fobjc-arc-exceptions), which is acceptable: the device is
// terminal from here.
void MtlBackend::submitThrew(const std::shared_ptr<const SubmissionRec>& rec, const std::string& what) {
    {
        std::lock_guard<std::mutex> l(m);
        const bool present = std::any_of(flights.begin(), flights.end(), [&](const Flight& x) { return x.serial == rec->serial; });
        Flight f = std::move(thrown);  // what the throwing submit held: its allocator and command buffers, kept
        thrown = Flight{};
        if (!present) {  // committed as far as its commits got (Flight::committed)
            f.serial = rec->serial;
            f.rec = rec;
            if (lastSubmitted.load(std::memory_order_relaxed) < rec->serial)
                lastSubmitted.store(rec->serial, std::memory_order_relaxed);
            flights.push_back(std::move(f));
        } else {  // taken already (the push threw after it): what it held is parked until the close
            if (f.headAllocator) lostParked.push_back(f.headAllocator);
            for (Piece& p : f.head) lostParked.push_back(p.cmd);
        }
        if (!lost) loseAsked = true;  // a loss already published has run, or will run, its routine
        markLost(what);
    }
    cv.notify_all();
}

void MtlBackend::drain(Serial serial) {
    std::unique_lock<std::mutex> l(m);
    cv.wait(l, [&] { return doneSerial.load() >= serial || stopping; });
}

uint64_t MtlBackend::timestamp(Serial serial, uint32_t pass) {
    std::lock_guard<std::mutex> l(m);
    if (auto it = stampsDone.find({serial, pass}); it != stampsDone.end()) return it->second;
    auto t = tracked.find(serial);
    return t != tracked.end() && !t->second.settled ? kTimestampNotYet : 0;
}

// Settles every completed submission with timestamps whose check can be made, oldest first, then lets go of what no
// unsettled one needs (src/brackets.h).
void MtlBackend::settleBrackets() {
    Serial oldestOpen = ~Serial(0);
    for (auto it = tracked.begin(); it != tracked.end(); ++it) {
        Tracked& t = it->second;
        if (t.settled || t.passes.empty()) continue;
        if (!t.sub.complete) {
            oldestOpen = std::min(oldestOpen, it->first);
            continue;
        }
        std::vector<const brackets::Submission*> later;
        for (auto x = std::next(it); x != tracked.end(); ++x)
            if (brackets::concerns(t.sub, x->second.sub)) later.push_back(&x->second.sub);
        const auto refused = brackets::refused(t.sub, later);
        if (!refused) {
            oldestOpen = std::min(oldestOpen, it->first);
            continue;
        }
        for (size_t i = 0; i < t.passes.size(); ++i)
            if (!(*refused)[i] && t.values[i]) stampsDone[{it->first, t.passes[i]}] = t.values[i];
        t.settled = true;
    }
    for (auto it = tracked.begin(); it != tracked.end() && it->first < oldestOpen;)
        it = it->second.sub.complete && (it->second.settled || it->second.passes.empty()) ? tracked.erase(it)
                                                                                           : std::next(it);
    while (stampsDone.size() > 4096) stampsDone.erase(stampsDone.begin());
}

void MtlBackend::complete() {
    for (;;) {
        Pool pool;
        Flight* f = nullptr;
        bool isLost, runLoss = false;
        std::string why;
        {
            std::unique_lock<std::mutex> l(m);
            cv.wait(l, [&] { return stopping || !flights.empty(); });
            if (flights.empty()) return;
            f = &flights.front();
            isLost = lost, why = lostWhat;
            if (loseAsked.exchange(false)) runLoss = true, why = lostWhat;
        }
        if (runLoss) {  // a submit threw (submitThrew): the loss routine, here
            lose(why);
            continue;
        }
        reap(false);
        const Serial serial = f->serial;
        if (isLost) {  // made after the loss (never committed), or committed as the loss was learned: failed
            core->backendFinished(serial, true, why);
            {
                std::lock_guard<std::mutex> l(feedback->m);
                feedback->pending.erase(serial);
            }
            Flight done;
            {
                std::lock_guard<std::mutex> l(m);
                abandon(serial);
                done = std::move(flights.front());
                flights.pop_front();
                doneSerial = serial;
            }
            retire(std::move(done));
            cv.notify_all();
            continue;
        }
        // A loss reported by any pending submission's feedback ends both waits: the queue is one, and a revoked queue
        // may never signal the event (a revocation after the head's last commit leaves its own feedback clean). Under
        // feedback->m; the map holds the submissions in flight.
        const auto reportedLoss = [this]() -> const Feedback::Commits* {
            for (const auto& [s, p] : feedback->pending)
                if (classifyFeedback(p.domain, p.code).lost) return &p;
            return nullptr;
        };
        while (![event waitUntilSignaledValue:serial timeoutMS:100]) {
            if (loseAsked.load()) break;  // a submit threw: the loss routine runs at the top
            std::lock_guard<std::mutex> l(feedback->m);
            if (reportedLoss()) break;
        }
        if (loseAsked.load()) continue;
        // Its commits' feedback, up to the bound (cpp/rhi K2.g: a submission whose outcome is unknown is failed).
        // How long this wait holds the submission (and its frame's memory) after the event signalled: FeedbackHold.
        const auto signalled = std::chrono::steady_clock::now();
        Feedback::Commits c, elsewhere;  // elsewhere: a later submission's feedback that reported a loss
        bool late = false;
        {
            std::unique_lock<std::mutex> l(feedback->m);
            auto& p = feedback->pending[serial];
            late = !feedback->cv.wait_for(l, kFeedbackBound,
                                          [&] { return (p.left == 0 && !p.dropped) || reportedLoss(); });
            c = p;
            if (const Feedback::Commits* x = reportedLoss()) elsewhere = *x;
            feedback->pending.erase(serial);
        }
        {
            const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - signalled).count());
            std::lock_guard<std::mutex> hl(holdM);
            ++hold.count, hold.ns += ns, hold.maxNs = std::max(hold.maxNs, ns);
        }
        // The feedback's error, classified; an armed verdict replaces it at the classification's input.
        if (f->inject == Inject::Verdict)
            c.domain = FeedbackDomain::Queue, c.code = MTL4CommandQueueErrorInternal, c.injected = true,
            c.error = "injected by the test hook (testkit::Hook::FailSubmission)";
        if (!classifyFeedback(c.domain, c.code).lost && classifyFeedback(elsewhere.domain, elsewhere.code).lost)
            c = elsewhere;
        const FeedbackClass verdict = classifyFeedback(c.domain, c.code);
        if (verdict.lost) {
            lose(std::string("the Metal device was lost (") + verdict.name + ": " + c.error + ")" + errorTiming(c));
            continue;
        }
        std::string what;
        bool failed = false;
        if (verdict.failed || !c.error.empty())
            failed = true,
            what = std::string("metal command buffer: ") + verdict.name + ": " + c.error + errorTiming(c);
        if (late) {
            failed = true;
            what = "submission " + std::to_string(serial) + ": its commit feedback did not arrive within " +
                   std::to_string(kFeedbackBound.count()) + " s, so its outcome is unknown";
        }
        // Its timestamps, read before the core reads them at delivery.
        std::vector<std::pair<uint32_t, uint32_t>> entries;
        for (const SegmentRec& s : f->rec->segments)
            for (const auto& n : s.native)
                if (n) entries.insert(entries.end(), static_cast<MtlList&>(*n).timestamps.begin(),
                                      static_cast<MtlList&>(*n).timestamps.end());
        {
            // Read, then given out only once their brackets are checked (settleBrackets): none for a failed one.
            std::lock_guard<std::mutex> l(m);
            Tracked& t = tracked[serial];
            std::map<uint32_t, uint64_t> byPass;
            size_t unwritten = 0;
            for (auto [pass, e] : entries) {
                NSData* d = [tsHeaps[e / kHeapEntries] resolveCounterRange:NSMakeRange(e % kHeapEntries, 1)];
                uint64_t v = 0;
                if (d.length >= sizeof(MTL4TimestampHeapEntry))
                    v = static_cast<const MTL4TimestampHeapEntry*>(d.bytes)->timestamp;
                unwritten += v == 0;  // an invalidated entry reads 0: never written (cpp/rhi's rule, carried)
                byPass[pass] = v && !failed ? uint64_t(double(v) * nsPerTick) : 0;
            }
            // A submission whose timestamps were not all written publishes none of them, and the device reports it
            // (an error counted against the submission, which still completes): a bracket check that holds says
            // nothing about an entry Metal never wrote.
            if (unwritten && !failed) {
                what = std::to_string(unwritten) + " of the " + std::to_string(entries.size()) +
                       " timestamps of submission " + std::to_string(serial) + " were not written";
                for (auto& [pass, v] : byPass) v = 0;
            }
            t.values.clear();
            for (uint32_t pass : t.passes) t.values.push_back(byPass.count(pass) ? byPass[pass] : 0);
            t.sub.times = c.times;
            t.sub.complete = true;
            recentTimes[serial] = c.times;
            while (recentTimes.size() > 64) recentTimes.erase(recentTimes.begin());
            if (failed) t.passes.clear(), t.values.clear(), t.settled = true;  // none; its times still count for others
            settleBrackets();
        }
        // The feedback's host times are seconds of the host clock steady_clock reads (mach absolute time).
        if (observerOn.load(std::memory_order_relaxed) && c.end > 0)
            if (const uint64_t stamp = endStamps.get(serial)) {
                std::lock_guard<std::mutex> ll(lateM);
                if (lateness.size() == 65536) lateness.erase(lateness.begin(), lateness.begin() + 4096);
                lateness.push_back(int64_t(stamp) - int64_t(uint64_t(c.end * 1e9)));
            }
        // The host end is the feedback's; when the feedback gave none and the observer is on, the earlier of its stamp
        // and this thread's sight of the signal, as on Vulkan.
        uint64_t hostEnd = c.end > 0 ? uint64_t(c.end * 1e9) : 0;
        if (hostEnd == 0 && observerOn.load(std::memory_order_relaxed)) {
            const uint64_t sight = uint64_t(
                std::chrono::duration_cast<std::chrono::nanoseconds>(signalled.time_since_epoch()).count());
            const uint64_t stamp = endStamps.get(serial);
            hostEnd = stamp && stamp < sight ? stamp : sight;
        }
        core->backendFinished(serial, failed, what, submissionTiming ? uint64_t(c.start * 1e9) : 0,
                              submissionTiming ? uint64_t(c.end * 1e9) : 0, hostEnd);
        Flight done;
        {
            std::lock_guard<std::mutex> l(m);
            done = std::move(flights.front());
            flights.pop_front();
            doneSerial = serial;
        }
        retire(std::move(done));
        releaseParked(serial);
        cv.notify_all();
    }
}

void MtlBackend::retire(Flight&& done) {
    bool isLost;
    {
        std::lock_guard<std::mutex> l(m);
        isLost = lost;
    }
    // After a loss, kept whole until teardown; before, kept while its work may still run: nothing of it is reused.
    if (isLost || (done.committed && event.signaledValue < done.serial)) {
        graveyard.push_back(std::move(done));
        return;
    }
    std::vector<id<MTLBuffer>> none;
    done.head.erase(done.head.begin(), done.head.begin() + done.borrowed);  // ~MtlUpload gives those back
    giveBack(done.headAllocator, done.head, nil, none);
    done.rec.reset();  // its lists: their allocators, command buffers, tables and chunks go back
}

void MtlBackend::reap(bool wait) {
    if (graveyard.empty()) return;
    // Taken off the graveyard first: retire puts a flight back on it (still running, or the device lost meanwhile),
    // which must not grow the vector being walked.
    std::vector<Flight> all;
    all.swap(graveyard);
    if (!wait) {  // after a loss nothing is given back before the close
        bool isLost;
        {
            std::lock_guard<std::mutex> l(m);
            isLost = lost;
        }
        for (Flight& x : all)
            if (!isLost && event.signaledValue >= x.serial) retire(std::move(x));
            else graveyard.push_back(std::move(x));
        return;
    }
    // The close: the queue's work is waited for once, up to the feedback's bound, and every flight kept (a lost
    // device's, or one whose work was still running) is released here, in one place, outside m, not through retire.
    // Only a committed flight can signal: one made after the loss never reached the queue.
    Serial last = 0;
    for (const Flight& x : all)
        if (x.committed) last = std::max(last, x.serial);
    const auto until = std::chrono::steady_clock::now() + kFeedbackBound;
    while (event.signaledValue < last && std::chrono::steady_clock::now() < until)
        [event waitUntilSignaledValue:last timeoutMS:100];
    size_t outlived = 0;
    for (const Flight& x : all) outlived += x.committed && event.signaledValue < x.serial;
    if (outlived) {
        // Their work may still run: their command buffers, allocators, tables and chunks are released, never reset or
        // pooled (giveBack gives nothing from here; only the close comes here, after the completion thread is joined).
        std::fprintf(stderr,
                     "[gpu][metal] the close waited %lld s for %zu submissions of a lost device that did not signal: "
                     "their command buffers are released, not reused\n",
                     (long long)kFeedbackBound.count(), outlived);
        std::lock_guard<std::mutex> l(m);
        dropGives = true;
    }
    all.clear();
}

// A failed submission's bracket entry, read no further (under m): nothing of a lost device's is given out.
void MtlBackend::abandon(Serial serial) {
    if (auto it = tracked.find(serial); it != tracked.end()) {
        it->second.passes.clear(), it->second.values.clear();
        it->second.sub.complete = true, it->second.settled = true;
    }
    settleBrackets();
}

// A feedback whose error ends the device (classifyFeedback): as Vulkan's VK_ERROR_DEVICE_LOST (device_vk.cpp). From
// here every submission fails without being committed. The flights outstanding leave together and the core fails
// every one of them at once (backendLost): nothing waits for a feedback that may never come, so the delivery watchdog
// has nothing to end. Their command buffers are given back only once the shared event shows their work ended (the
// graveyard): an injected loss's work still runs. A close after a real loss waits once, up to kFeedbackBound, for work
// that may never signal, then releases the graveyard's command buffers whether or not the event signalled: right for a
// revoked queue, and it rests on the classification taking only those three codes as a loss. Not observed by us: a
// real revocation, whether Metal fails a commit made after one, and whether the shared event signals on a revoked
// queue.
void MtlBackend::lose(const std::string& what) {
    std::deque<Flight> gone;
    {
        std::lock_guard<std::mutex> l(m);
        markLost(what);
        doneSerial = lastSubmitted.load(std::memory_order_relaxed);
        gone.swap(flights);
        for (const Flight& x : gone) abandon(x.serial);
    }
    {
        std::lock_guard<std::mutex> l(feedback->m);
        for (const Flight& x : gone) feedback->pending.erase(x.serial);
    }
    core->backendLost(what);
    for (Flight& x : gone) retire(std::move(x));
    cv.notify_all();
}

void MtlBackend::watch() {
    // The bound is on delivery (DeliveryWatch). What the device has ended is the shared event's value, read with no lock.
    DeliveryWatch watch;
    const bool lines = deliveryLinesAsked();
    std::unique_lock<std::mutex> l(watchM);
    while (!watchCv.wait_for(l, std::chrono::milliseconds(250), [&] { return watchStop; })) {
        uint64_t ended = 0;
        @autoreleasepool {
            ended = std::max<uint64_t>(event.signaledValue, doneSerial.load());
        }
        char line[1024];
        const auto now = DeliveryWatch::Clock::now();
        if (watch.observe(delivery, ended, now, line, sizeof line, "metal")) stallAbort("%s", line);
        if (lines && watch.periodic(delivery, now, line, sizeof line, "metal")) watchdogWrite(line, std::strlen(line));
    }
}

}  // namespace

std::unique_ptr<BackendImpl> makeMetalBackend(const DeviceOptions& opt, std::string* error) {
    @autoreleasepool {
        auto b = std::make_unique<MtlBackend>();
        if (!b->init(opt, error)) return nullptr;
        return b;
    }
}

}  // namespace palladion::gpu::detail
