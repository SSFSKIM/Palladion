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
//    frame's memory is resident before admit returns), and so does a texture over an imported IOSurface's plane
//    (import.h), whose memory is not the device's. Its removals and their commit happen only in the core's reclaim
//    step (free, then reclaim), never on a frame's path; each commit is timed (residencyStats). The backend keeps
//    nothing back: the core's pools recycle memory.
//  * Rays (gpu.h, "Rays"). On a device opened for them an allocation of a kind that may hold structures (rayMemory) is a
//    placement heap with one buffer over the whole of it, in private storage, which alone takes structures: the CPU
//    does not see that memory, as on a discrete GPU, and all else of it is as before. A structure is an
//    MTLAccelerationStructure placed in that heap at its slot's bytes, a handle with no memory of its own
//    (src/structures.h). The heap alone joins the residency set, and with it whatever is placed there. A structure's
//    reference in an instance record and in a pushed block is its gpuResourceID. Queries run on the Metal 4 queue like any kernel. Builds cannot below Apple9 ("Metal Feature Set
//    Tables", address-driven acceleration structure builds), so on every family what a Build pass records goes into a
//    command buffer of a second queue of Metal's older kind, which ends the list's own as a Timestamp pass does
//    (Piece::built); consecutive Build passes share one, and one that records nothing for the GPU takes none. The CPU
//    puts it in its place among the commits: a submission with builds is committed by the completion thread once all
//    before it have ended (keepsBack), part by part, the builds' command buffer only when the Metal 4 queue's work
//    before it has ended and what follows only when the builds have completed (commit). So nothing overlaps it and no
//    barrier crosses it, however late the device is. No wait is queued on either queue for it: Metal lets a queued
//    wait go after 4 to 5 s by its own clock, counted from when it was queued (src/brackets.h), and a device that did
//    not serve the process for that long (5.7 to 6.3 s measured on the mini's M2 Pro, at a still drawn after other
//    scenes in one daemon) let the builds and the work after them run together. Each submission's GPU times are still
//    held to the order (brackets::Turns), and one that broke it fails.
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
#include "../src/structures.h"
#include "../src/watchdog.h"
#include "palladion/gpu/import.h"

#import <CoreVideo/CVPixelBuffer.h>
#import <IOSurface/IOSurfaceRef.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <objc/runtime.h>
#include <sys/sysctl.h>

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

// A loss-class error ends the process on the thread that sees it (gpu.h, kDeviceLostExit); the domain and code always
// printed.
[[noreturn]] void metalLost(const char* name, FeedbackDomain d, long code, Serial serial, const char* detail) {
    const char* domain = d == FeedbackDomain::Queue           ? "MTL4CommandQueueErrorDomain"
                         : d == FeedbackDomain::CommandBuffer ? "MTLCommandBufferErrorDomain"
                                                              : "other";
    deviceLost("metal", name, domain, code, serial, detail);
}

// The suffix of a failure's text: when the error's feedback arrived after its commit, and that commit's GPU start and
// end relative to the commit ("never started": no start reported), so a Timeout shows whether the system ended it
// after seconds or at once, and whether it ever ran. A test hook's error has no feedback, and says so.
template <class Error> std::string errorTiming(const Error& e, double committedAt) {
    if (e.injected) return "; injected, so no feedback timing";
    if (e.at <= 0 || committedAt <= 0) return "";
    char b[160];
    if (e.start <= 0)
        std::snprintf(b, sizeof b, "; its feedback %.3f s after the commit; that commit never started",
                      e.at - committedAt);
    else
        std::snprintf(b, sizeof b,
                      "; its feedback %.3f s after the commit; that commit ran on the GPU from +%.3f s to +%.3f s",
                      e.at - committedAt, e.start - committedAt, e.end - committedAt);
    return b;
}

// The incident record's domain of a feedback's error (gpu.h, IncidentDomain).
IncidentDomain incidentDomainOf(FeedbackDomain d) {
    return d == FeedbackDomain::Queue           ? IncidentDomain::MetalCommandQueue
           : d == FeedbackDomain::CommandBuffer ? IncidentDomain::MetalCommandBuffer
                                                : IncidentDomain::MetalOther;
}
static_assert(MTL4CommandQueueErrorTimeout == kMetalCommandQueueTimeout, "gpu.h's kMetalCommandQueueTimeout");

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

// kStageStructure has none here: no build runs on this queue, and its place among the commits orders it (commit).
MTLStages mtlStages(uint32_t s) {
    MTLStages m = 0;
    if (s & kStageCompute) m |= MTLStageDispatch;
    if (s & kStageVertex) m |= MTLStageVertex;
    if (s & (kStageFragment | kStageColorTarget | kStageDepthTarget)) m |= MTLStageFragment;
    if (s & kStageCopy) m |= MTLStageBlit | MTLStageDispatch;
    if (s & kStageIndirect) m |= MTLStageDispatch | MTLStageVertex;
    if (s & kStageTile) m |= MTLStageTile;
    // An index fetch counts as vertex work. MTLStages documents no stage for it: MTLStageVertex is "all vertex shader
    // stage work in a render pass" (MTLCommandEncoder.h), and MTLRenderStageVertex "all vertex work prior to
    // rasterization" (MTLRenderCommandEncoder.h); neither names index buffers, and Apple's barrier articles are silent.
    // The evidence is the validated run and the battery's upload-then-first-command case (Indexed.*) on the mini. It
    // records no new call: the upload barrier already names the vertex stage.
    if (s & kStageIndex) m |= MTLStageVertex;
    return m;
}

MTLPixelFormat toMtl(Format f) {
    switch (f) {
        case Format::R8Unorm: return MTLPixelFormatR8Unorm;
        case Format::RG8Unorm: return MTLPixelFormatRG8Unorm;
        case Format::RGBA8Unorm: return MTLPixelFormatRGBA8Unorm;
        case Format::RGBA8UnormSrgb: return MTLPixelFormatRGBA8Unorm_sRGB;
        case Format::BGRA8Unorm: return MTLPixelFormatBGRA8Unorm;
        case Format::R16Unorm: return MTLPixelFormatR16Unorm;
        case Format::RG16Unorm: return MTLPixelFormatRG16Unorm;
        case Format::R16Float: return MTLPixelFormatR16Float;
        case Format::RG16Float: return MTLPixelFormatRG16Float;
        case Format::RGBA16Float: return MTLPixelFormatRGBA16Float;
        case Format::R32Uint: return MTLPixelFormatR32Uint;
        case Format::RG32Uint: return MTLPixelFormatRG32Uint;
        case Format::RGBA32Uint: return MTLPixelFormatRGBA32Uint;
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

// The memory that may hold a structure, on a device opened for rays (as Vulkan's rayUsage).
bool rayMemory(MemKind k) { return k == MemKind::Scratch || k == MemKind::Product; }

struct MtlStructure {  // src/structures.h
    ~MtlStructure() { countDriver(DriverOp::Released, DriverClass::Structure); }
    id<MTLAccelerationStructure> object;
    uint64_t id = 0;  // its gpuResourceID
};

struct MtlMem {
    id<MTLBuffer> buffer;  // or
    id<MTLHeap> heap;      // an arena of MemKind::Textures; or both, the buffer over the whole heap (rayMemory)
    MemKind kind = MemKind::Scratch;
    uint64_t size = 0;
};
struct MtlTex {
    id<MTLTexture> texture;
    TextureDesc desc;
    bool resident = false;  // in the residency set on its own (not placed in a heap, not memoryless)
    Serial dying = 0;       // a placed texture unplaced under a flight: held until this serial, fixed at the first ask
};

class MtlPipe final : public Pipeline {
public:
    const std::string& label() const override { return label_; }
    const ShaderModule& module() const override { return *module_; }
    uint32_t groupThreads() const override {
        return compute ? uint32_t(threads.width * threads.height * threads.depth) : tileThreads;
    }
    std::shared_ptr<const ShaderModule> module_;
    std::string label_;
    id<MTLComputePipelineState> compute;
    id<MTLRenderPipelineState> render;
    id<MTLDepthStencilState> depth;
    float bias = 0, slope = 0;  // RenderPipelineDesc::depthBias, depthSlope
    MTLSize threads = {1, 1, 1};
    uint32_t tileThreads = 0;  // a tile kernel's: the most threads its tile may have
    uint32_t slots = 0;  // the buffer indices its entry points take
};

struct Piece {
    id<MTL4CommandBuffer> cmd;  // nil for one of builds
    bool timestamp = false;  // a Timestamp pass ended it: later work waits for it (the file's header comment)
    bool empty = false;      // nothing encoded in it: not committed (a commit's GPU times are of work it holds)
    bool committed = false;  // submit committed it: only then is it reused (an empty one never is)
    id<MTLCommandBuffer> built = nil;  // what Build passes recorded, in place of `cmd` (the file's header comment, Rays)
};

class MtlList final : public NativeList {
public:
    MtlList(MtlBackend& b);
    ~MtlList() override;
    // Its allocator, command buffers, table and push chunks back to the pools, once the device has ended the submission
    // that ran it (the completion, as on Vulkan): its destruction then gives none of them back. `allocatorFirst`:
    // testing, the order before the allocator's rule (MtlBackend::poolAllocator).
    void giveBack(bool allocatorFirst = false);
    void open(const PassOpen&) override;
    void dispatch(Pipeline&, const void*, uint32_t, uint32_t, uint32_t, uint32_t) override;
    void dispatchIndirect(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t) override;
    void draw(Pipeline&, const void*, uint32_t, uint32_t, uint32_t) override;
    void drawIndirect(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t) override;
    void cull(CullFaces) override;
    void tile(Pipeline&, const void*, uint32_t, uint32_t width, uint32_t height) override;
    void drawIndexed(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t, uint32_t, uint32_t) override;
    void* native() override { return nativeOpen ? (__bridge void*)encoder : nullptr; }
    void close() override { nativeOpen = false; }
    void end() override;
    void buildBottom(std::span<const BottomView>) override;
    void buildTop(const TopView&) override;
    void references(std::span<const StructureView>, std::byte* to) override;
    void compactedSizes(std::span<const StructureView>, const BuildBytes& to) override;
    void compact(const StructureView& from, const StructureView& into) override;
    uint64_t structureHandle(const StructureView&) override;
    // The object over a structure's range, held by the list; null (noted) when the device makes none.
    MtlStructure* structure(const StructureView&);
    // The open Build pass's encoder, on the command buffer of builds, which it begins (ending the list's own) where the
    // pass before it was not one.
    id<MTLAccelerationStructureCommandEncoder> buildEncoder();
    void endBuildEncoder();
    void endBuilds();  // the command buffer of builds, into `pieces`
    void dropUncommitted();  // of `pieces`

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
    bool encoded = false;    // `cmd` holds work: more than an encoder that a Build pass opened for its barriers alone
    std::vector<std::pair<uint32_t, uint32_t>> timestamps;  // (pass, entry)
    ListStructures<MtlStructure> structures;                // the objects its commands name
    id<MTLCommandBuffer> built;                             // open between Build passes: `cmd` is nil meanwhile
    id<MTLAccelerationStructureCommandEncoder> building;    // a Build pass's
    id<MTLFence> buildsFence;                               // what each of those leaves for the next; the list's own, for
                                                            // `built` holds nothing that it names
};

class MtlBackend final : public BackendImpl {
public:
    ~MtlBackend() override;
    bool init(const DeviceOptions&, std::string* error);

    DeviceFacts facts() const override { return facts_; }
    bool allocate(MemKind, uint64_t bytes, Allocation& out) override;
    bool allocateTexture(MemKind, const TextureDesc&, Allocation& out) override;
    std::string importPlane(void* object, size_t plane, const TextureDesc&, Allocation& out) override;
    Serial free(const Allocation&) override;
    void reclaim() override;
    FeedbackHold feedbackHold() const override {
        std::lock_guard<std::mutex> hl(holdM);
        return hold;
    }
    void observeDeviceEnds() override;
    void watchSystemMemory() override;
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
    StructureSizes structureSizes(const StructureDesc&) const override;
    std::shared_ptr<MtlStructure> structureOver(const StructureView&);
    bool rays() const { return facts_.rays.enabled; }
    bool suspendsRenderPasses() const override { return true; }  // MTL4RenderEncoderOptionSuspending, ...Resuming
    void submit(const std::shared_ptr<const SubmissionRec>&) override;
    void drain(Serial) override;
    std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&, std::string& error) override;
    std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&, std::string& error) override;
    std::shared_ptr<Pipeline> tilePipeline(const TilePipelineDesc&, std::string& error) override;
    uint64_t textureHandle(uint64_t texture, bool storage) override;
    uint64_t timestamp(const StampKey&) override;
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
            case Hook::PoolAllocatorBeforeItsCommandBuffers: armAllocatorFirst = true; return true;
            case Hook::DropSubmission: return false;  // the trace device's
            case Hook::LoseDeviceUnknownResult:
            case Hook::RefuseSubmission:
            case Hook::LoseObservedEnd:
            case Hook::LoseCounterRead:
            case Hook::FailTextureView: return false;  // Vulkan's
            case Hook::FailStructure:
                armStructureFail = facts_.rays.enabled;
                return armStructureFail;
        }
        return false;
    }
    uint64_t fullBarriers() const override { return full.load(); }
    uint64_t bufferAddress(uint64_t buffer) override { return buffer ? bufferOf(buffer).gpuAddress : 0; }
    std::string manifest() const override { return manifest_; }
    ValidationState validationState() const override { return validationRead; }
    uint64_t tableAddress() const override { return resourceTable.gpuAddress; }
    uint64_t samplerHandle(const SamplerDesc& s) const override { return samplers[samplerIndex(s)].gpuResourceID._impl; }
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
    // A command buffer, pooled or new, begun with `a` (and, under validation, recorded as begun from it).
    id<MTL4CommandBuffer> beginCommandBuffer(id<MTL4CommandAllocator> a);
    id<MTL4ArgumentTable> takeTable(bool render);
    id<MTLBuffer> takeChunk();
    // The pieces' command buffers (each begun from `a`), then `a`, the table and the chunks, back to the pools; the
    // caller's pieces are emptied. A caller holding another reference to one of them lets it go before it calls.
    void giveBack(id<MTL4CommandAllocator> a, std::vector<Piece>&, id<MTL4ArgumentTable>, std::vector<id<MTLBuffer>>&,
                  bool allocatorFirst = false);
    uint32_t takeTimestamp();
    void giveBackTimestamps(const std::vector<std::pair<uint32_t, uint32_t>>& entries);  // (pass, entry)
    void countBarrier(const Barrier& br) {
        if (br.full) full.fetch_add(1);  // the Oracle's, by its mark, never by value
    }

    id<MTLDevice> device;
    id<MTL4CommandQueue> queue;
    id<MTLCommandQueue> builds;  // of a device opened for rays (the file's header comment)
    // What the Metal 4 queue signals when its work before a command buffer of builds has ended, and the last value
    // asked of it (commit).
    id<MTLSharedEvent> stepEvent;
    std::atomic<uint64_t> stepAt{0};
    id<MTL4Compiler> compiler;
    id<MTLComputePipelineState> fill32, tsWait;
    id<MTL4CounterHeap> tsHeaps[kTimestampHeaps];
    id<MTLEvent> tsEvent;
    bool apiValidation = false;
    bool submissionTiming = false;  // DeviceOptions::submissionTiming: off, no interval is read from the feedback
    bool countsReleases() const override { return true; }  // at once, or as its parked removal is released
    uint64_t removalsHeld() const override {
        std::lock_guard<std::mutex> pl(parkM);
        uint64_t n = 0;
        for (const Parked& x : parked) n += x.objects.size();
        return n;
    }
    uint64_t commandBuffersRecycledUncommitted() const override {
        std::lock_guard<std::mutex> l(m);
        return recycledUncommitted;
    }
    AllocatorRuleCounts allocatorRule() override {
        std::lock_guard<std::mutex> l(m);
        if (!settling.empty()) settleAllocators();  // as the next take would: `waiting` is those whose buffers live now
        return {pooledWithLive, takenWithLive, allocatorWaits, settling.size()};
    }
    bool holdCommandBuffers(bool on) override {
        std::vector<id<MTL4CommandBuffer>> go;
        {
            std::lock_guard<std::mutex> l(m);
            if (!freeCommandBuffers.keepsNothing()) return false;  // nothing recorded without validation
            holding = on;
            if (!on) go.swap(held);
        }
        Pool pool;
        go.clear();  // released outside the lock; the allocators that waited for them go back at the next take
        return true;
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
        // One error a commit's feedback reported: each is an incident of its own (gpu.h, Incident).
        struct Error {
            std::string description;  // NSError's localizedDescription
            std::string domainName;   // NSError's domain, as Metal names it
            FeedbackDomain domain = FeedbackDomain::None;  // and its code (classifyFeedback)
            long code = 0;
            double at = 0, start = 0, end = 0;  // host seconds: its arrival, and its commit's GPU start and end (0: none)
            int commit = -1;                    // which of the submission's commits reported it (-1: none, injected)
            bool injected = false;              // a test hook's: no feedback carried it
        };
        struct Commits {
            uint32_t left = 0;
            bool dropped = false;
            std::vector<Error> errors;  // in the order their feedback arrived
            double committedAt = 0;     // host seconds
            double start = 0, end = 0;  // host seconds
            std::vector<std::pair<double, double>> times;  // per commit, its GPU start and end (0: not reported)
            std::vector<uint8_t> built;                    // per commit, whether it is one of builds
        };
        std::map<Serial, Commits> pending;
        uint64_t commitsIn = 0;
        std::atomic<uint64_t> ended{0};  // commits: how a long submission gets on (watch)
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
    // asks: through the completion of every submission committed before the removal's commit (the last one submitted
    // then), so that no committed buffer still running (nor Apple's GPU validation, which walks the heaps at a commit)
    // meets an object released while a set named it; with nothing in flight then, at once, at the end of the reclaim
    // step that committed it. Never longer: a release that waited for a later submission would keep memory the core
    // was told is free (item G of the plan's M3, a defensive order, not a claimed fix of the crash another lane saw).
    // `removing` under resM (its removal not yet committed); `parked` under parkM (committed, by the last serial
    // submitted at its commit). The close releases what is left.
    //
    // And the core is told the truth about it (core.h, BackendImpl::free): an allocation freed while a submission is in
    // flight is answered as held, by the serial its removal is parked under, so the core counts it freed (and wakes
    // whoever waits for its bytes) only once that serial has ended and its objects are released. `heldFrees` (under
    // parkM): each such allocation's serial, provisional (the last submitted at its free) until its removal's commit
    // parks it (`removingHeld`, under resM, names those of the uncommitted removal); asked again once the core has
    // delivered that serial, free answers 0 if it has ended, else the serial its removal is parked under.
    // Known by the allocation's id, unique for the device's life (nextId), a texture's as a buffer's: never by a
    // texture's wrapper address, which its first free destroys and a later texture may be given.
    using FreeKey = uint64_t;
    static FreeKey freeKey(const Allocation& a) { return a.id; }
    // Each removal's bytes are counted released (BackendImpl::released) once, when its objects are: the allocation's
    // bytes, whatever objects it removed (a buffer and its heap).
    std::vector<id> removing;
    uint64_t removingBytes = 0;
    uint64_t removingSpeculative = 0;  // of removingBytes, a speculative allocation's (Allocation::speculative)
    uint64_t removingTextures = 0;  // textures among `removing`: Released(Texture) is counted as they are released
    std::vector<FreeKey> removingHeld;
    mutable std::mutex parkM;
    struct Parked {
        Serial at = 0;
        std::vector<id> objects;
        uint64_t bytes = 0;
        uint64_t textures = 0;  // textures among `objects` (counted as released when they are)
        uint64_t speculativeBytes = 0;  // of `bytes`, a speculative allocation's (released as such)
    };
    std::vector<Parked> parked;
    std::map<FreeKey, Serial> heldFrees;
    // The last serial whose end this backend has seen: set, and what it ends released, before the core is told
    // (complete), so a held free asked again after its delivery finds its objects gone. doneSerial follows the core's
    // backendFinished (drain's order).
    std::atomic<Serial> endedSerial{0};
    // Under resM, after its removal: whether this free is answered held, and by which serial. With work in flight it is
    // held, provisionally by the last serial submitted, settled at the removal's commit (removingHeld). With none, the
    // removal is committed here, under the same hold, so the answer rests on the serial at its commit: a submission
    // published between an idle answer and a later commit would park the objects under it while the core, told 0,
    // counted the memory free (D6). One residency commit per idle free (off the frame's path) buys that.
    Serial answerFree(const Allocation& a) {
        const Serial last = lastSubmitted.load();
        if (last > endedSerial.load()) {
            std::lock_guard<std::mutex> pl(parkM);
            heldFrees[freeKey(a)] = last;
            removingHeld.push_back(freeKey(a));
            return last;
        }
        const Serial at = commitResidency();
        if (at <= endedSerial.load()) return 0;  // released at the end of this reclaim step
        std::lock_guard<std::mutex> pl(parkM);
        heldFrees[freeKey(a)] = at;
        return at;
    }
    // An allocation answered held, asked again: 0 once its serial has ended (its objects released then), else that
    // serial. False: not one of them (a first free).
    bool askedAgain(const Allocation& a, Serial& answer) {
        std::lock_guard<std::mutex> pl(parkM);
        auto it = heldFrees.find(freeKey(a));
        if (it == heldFrees.end()) return false;
        if (it->second <= endedSerial.load()) {
            heldFrees.erase(it);
            answer = 0;
        } else {
            answer = it->second;
        }
        return true;
    }
    // A completed submission releases what it claimed, outside every lock (their deallocation may take a while).
    void releaseParked(Serial done) {
        std::vector<Parked> go;
        {
            std::lock_guard<std::mutex> pl(parkM);
            auto it = std::partition(parked.begin(), parked.end(), [&](const Parked& x) { return x.at > done; });
            go.assign(std::make_move_iterator(it), std::make_move_iterator(parked.end()));
            parked.erase(it, parked.end());
        }
        if (go.empty()) return;
        uint64_t bytes = 0, textures = 0, spec = 0;
        for (const Parked& x : go) bytes += x.bytes, textures += x.textures, spec += x.speculativeBytes;
        {
            Pool pool;
            go.clear();
        }
        if (textures) countDriver(DriverOp::Released, DriverClass::Texture, textures);  // as on Vulkan: destroyed now
        if (bytes > spec) releasedHere(bytes - spec, false);  // after the objects went
        if (spec) releasedHere(spec, true);
    }
    uint64_t resAdded = 0, resRemoved = 0;  // since the last commit
    ResidencyStats resStats;
    // Under resM: adds `a` to the residency set and commits it (an allocation is resident before it is handed out).
    // The allocation of a texture of its own in the residency set, `bytes` of it the device's memory.
    void publishTexture(id<MTLTexture> t, const TextureDesc& d, uint64_t bytes, Allocation& out);
    void addResident(id<MTLAllocation> a) {
        [residency addAllocation:a];
        countDriver(DriverOp::Residency, DriverClass::ResidencySet);
        ++resAdded;
        residencyDirty = true;
        commitResidency();
    }
    // Under resM: the set's changes committed, timed (wall clock), with what they added and removed. Returns the serial
    // what it removed is parked under (the last submitted after the commit; 0 when there was nothing to commit). The
    // fence pairs with submit's, after its store of lastSubmitted and before its queue commits: either this load sees
    // that serial, or that submission's commits see the set without what this commit removed.
    Serial commitResidency() {
        if (!residencyDirty) return 0;
        const auto t0 = std::chrono::steady_clock::now();
        [residency commit];
        std::atomic_thread_fence(std::memory_order_seq_cst);
        const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        countDriver(DriverOp::Residency, DriverClass::ResidencySet);
        ++resStats.commits, resStats.ns += ns, resStats.maxNs = std::max(resStats.maxNs, ns);
        resStats.added += resAdded, resStats.removed += resRemoved;
        resAdded = resRemoved = 0;
        residencyDirty = false;
        const Serial at = lastSubmitted.load();
        if (!removing.empty()) {
            std::lock_guard<std::mutex> pl(parkM);
            for (const FreeKey& k : removingHeld)  // the serial they are released after, as their next answer
                if (auto it = heldFrees.find(k); it != heldFrees.end()) it->second = std::max(it->second, at);
            removingHeld.clear();
            parked.push_back({at, std::move(removing), removingBytes, removingTextures, removingSpeculative});
            removing.clear(), removingBytes = 0, removingTextures = 0, removingSpeculative = 0;
        }
        return at;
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
    // PALLADION_GPU_FIGURES=1 (watchdog.h, figuresAsked): a line for each library and pipeline as it is made.
    const bool figuresOn = figuresAsked();
    void printFigures(const ShaderModule& m, const std::string& what, const Constants& of, uint64_t ns, uint64_t threads = 0, uint64_t shared = 0) const {
        if (!figuresOn) return;
        std::string line = "[gpu][metal] figures " + m.id + " " + what;
        for (const ConstantValue& c : of) line += " " + c.name + "=" + std::to_string(c.value);
        line += ": made in " + std::to_string((ns + 500000) / 1000000) + " ms of " + std::to_string(m.msl.size()) + " bytes;";
        if (threads) line += " Most Threads=" + std::to_string(threads) + "; Shared Memory Size=" + std::to_string(shared) + ";";
        std::fprintf(stderr, "%s\n", line.c_str());
    }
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
    // The structures' objects, by the buffer over their heap; a leaf lock.
    struct HeapStructures {
        id<MTLHeap> heap;
        BufferStructures<MtlStructure> made;
    };
    std::mutex structuresM;
    std::unordered_map<uint64_t, HeapStructures> structures;  // under structuresM
    uint64_t structureUses = 0;                               // under structuresM: BufferStructures::Entry::used
    std::atomic<bool> armStructureFail{false};  // testing (Hook::FailStructure): the next structure's object
    std::unordered_map<uint64_t, std::unique_ptr<MtlTex>> textures;  // by texture id (its address)
    id<MTLBuffer> resourceTable;  // the table of resource ids (TableIndex)
    id<MTLSamplerState> samplers[kSamplers];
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
    // The allocator's rule (poolAllocator), under m: under validation, each allocator's command buffers begun since it
    // was last taken, weakly (so whether one still lives, whoever holds it); the allocators given back while one did,
    // which wait to be pooled; its counts (testkit::allocatorRule); and the testing hold (testkit::holdCommandBuffers):
    // while `holding`, each command buffer given back is kept in `held` too, as Metal may keep one.
    std::unordered_map<uint64_t, std::vector<__weak id<MTL4CommandBuffer>>> begunFrom;
    std::vector<id<MTL4CommandAllocator>> settling;
    uint64_t pooledWithLive = 0, takenWithLive = 0, allocatorWaits = 0;
    bool holding = false;
    std::vector<id<MTL4CommandBuffer>> held;
    bool armAllocatorFirst = false;  // testing (Hook::PoolAllocatorBeforeItsCommandBuffers): the next submission's
    uint32_t liveFrom(id<MTL4CommandAllocator> a);
    void poolAllocator(id<MTL4CommandAllocator> a, bool now);
    void settleAllocators();
    std::vector<uintptr_t> commitCheck;  // submit's (one submitter at a time): a commit's command buffers, sorted
    Objects<id<MTL4ArgumentTable>> freeTables[2] = {Objects<id<MTL4ArgumentTable>>("metal argument tables"),
                                                    Objects<id<MTL4ArgumentTable>>("metal render argument tables")};
    Objects<id<MTLBuffer>> freeChunks{"metal push chunks"};
    uint32_t tsCurrent = 0, tsUsed[kTimestampHeaps] = {}, tsLive[kTimestampHeaps] = {};
    uint64_t tsEventValue = 0;
    // Command buffers committed at once: a run of them, ending at a piece a timestamp ended or before one of builds.
    struct Commit {
        std::vector<id<MTL4CommandBuffer>> cmds;
        bool timestamp = false;  // ends at one
        id<MTLCommandBuffer> built;  // or a command buffer of builds, alone
    };
    struct Flight {
        // A submission kept back (keepsBack): the completion thread commits these once all before it have ended, a
        // command buffer of builds in its place among them (commit).
        bool kept = false;       // under m; false again once they are committed
        std::vector<Commit> commits;
        bool lose = false;       // testing: its completion signal (armNext)
        Serial serial = 0;
        std::shared_ptr<const SubmissionRec> rec;
        id<MTL4CommandAllocator> headAllocator;
        std::vector<Piece> head;
        uint32_t borrowed = 0;  // the head's first pieces: staged copies' command buffers, which ~MtlUpload gives back
        Inject inject = Inject::None;  // testing: the error its feedback is taken to carry (armNext)
        bool allocatorFirst = false;   // testing: its gives in the order before the allocator's rule (armNext)
    };
    void commit(Serial, const std::vector<Commit>&, bool lose);
    std::atomic<SystemMemory> systemLevel{SystemMemory::Normal};  // as last heard (watchSystemMemory)
    bool keepsBack(const std::vector<Commit>&) const;  // under m
    void retire(Flight&&);   // gives a finished flight's pieces back; no lock held
    std::deque<Flight> flights;
    std::map<StampKey, uint64_t> stampsDone;
    // The bracket check (src/brackets.h): each submission from its commit, with its timestamps' raw values (whose,
    // value in ns, commit index) until it is settled; kept without timestamps only while an older one is unsettled.
    struct Tracked {
        brackets::Submission sub;
        std::vector<StampKey> stamps;
        std::vector<uint64_t> values;
        bool settled = false;
    };
    std::map<Serial, Tracked> tracked;
    std::map<Serial, std::vector<std::pair<double, double>>> recentTimes;  // the last 64 completed (testkit's hook)
    double longestPart = 0, longestSubmission = 0;  // under m: a commit's time on the GPU, and a submission's (the periodic lines)
    void settleBrackets();  // under m
    brackets::Turns turns;  // the completion thread's: whether builds ran in their place, by the commits' GPU times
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
    // The system's memory pressure (watchSystemMemory): the source, on a queue of its own, and its end's signal.
    dispatch_source_t memorySource;
    dispatch_semaphore_t memorySourceEnded;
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
    for (uint32_t i = 0; i < kSamplers; ++i) {
        const SamplerDesc d = samplerAt(i);
        const auto wrap = [](Wrap w) {
            return w == Wrap::Clamp ? MTLSamplerAddressModeClampToEdge
                                    : w == Wrap::Repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeMirrorRepeat;
        };
        MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
        sd.magFilter = d.squares ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        sd.minFilter = MTLSamplerMinMagFilterLinear;
        sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = wrap(d.u), sd.tAddressMode = wrap(d.v);
        sd.maxAnisotropy = 16;
        sd.supportArgumentBuffers = YES;
        samplers[i] = [device newSamplerStateWithDescriptor:sd];
        if (!samplers[i]) return fail("no sampler");
    }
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
    {
        // MsaaFacts. Metal has no per-format query, so a format's counts are sampleCounts (supportsTextureSampleCount:,
        // format-blind) where Apple's pixel-format table gives the format MSAA, and Color for a colour format, in the
        // device's family: "Metal Feature Set Tables" (developer.apple.com/metal/Metal-Feature-Set-Tables.pdf, the
        // edition of 2026-10-23), "Texture capabilities by pixel format", read for Apple2 to Apple11. Its rows:
        //   RGBA16Float   "All" (Color and MSAA among them) from Apple2;
        //   R32Uint       Color from Apple2, MSAA from Apple7 (Apple6 has none);
        //   Depth32Float  MSAA from Apple2;
        //   RGBA32Uint    Color from Apple2, MSAA from Apple7.
        // The table states shader reads for every format ("All graphics and compute kernels can read or sample a
        // texture with any pixel format"), so a sampled target's mask is its target's; and memoryless render targets
        // from Apple2, so targetDepth32Float holds memoryless too. apple_tile is Apple7 or later, so on every device of
        // the class all four are sampleCounts; the battery proves each combined creation.
        constexpr struct {
            Format format;
            uint32_t msaaFrom;  // the first Apple family whose row has MSAA (and Color, for a colour format)
        } kTable[] = {{Format::RGBA16Float, 2}, {Format::R32Uint, 7}, {Format::Depth32Float, 2}, {Format::RGBA32Uint, 7}};
        const auto counts = [&](Format f) -> uint32_t {
            for (const auto& row : kTable)
                if (row.format == f) return F.appleFamily >= row.msaaFrom ? F.sampleCounts : 1u;
            return 0;
        };
        F.msaa.targetDepth32Float = counts(Format::Depth32Float);
        F.msaa.sampledTargetRGBA16Float = counts(Format::RGBA16Float);
        F.msaa.sampledTargetR32Uint = counts(Format::R32Uint);
        F.msaa.sampledTargetDepth32Float = counts(Format::Depth32Float);
        F.msaa.transientTargetRGBA32Uint = counts(Format::RGBA32Uint);
        // What a tile was measured to hold at 4 samples, on an Apple7 and an Apple8 (TileFacts).
        if (F.appleFamily >= 7 && (F.sampleCounts & 4u))
            F.tile = {.pixelBytes16x16 = 512, .pixelBytes32x16 = 128, .depthResolve = true};
        // The standard 4x positions (Vulkan's standard sample locations), compared with the default ones as cpp/rhi
        // compares them; a device without 4x has none to compare and states false.
        static const float kStd[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
        MTLSamplePosition pos[4] = {};
        bool standard = (F.sampleCounts & 4) != 0;
        if (standard) [device getDefaultSamplePositions:pos count:4];
        for (int i = 0; i < 4; ++i) standard = standard && pos[i].x == kStd[i][0] && pos[i].y == kStd[i][1];
        F.msaa.standardSampleLocations = standard;
    }
    F.rays.supported = device.supportsRaytracing;
    if (F.rays.supported && opt.rays) {
        // A list not yet submitted holds its command buffers of builds: far more of them than Metal's default of 64.
        builds = [device newCommandQueueWithMaxCommandBufferCount:4096];
        if (!builds) return fail("no command queue for acceleration structure builds");
        stepEvent = [device newSharedEvent];
        if (!stepEvent) return fail("no event for acceleration structure builds");
        [builds addResidencySet:residency];
        F.rays.enabled = true;
        F.rays.structureAlign = uint32_t(std::max<NSUInteger>(256, [device heapAccelerationStructureSizeAndAlignWithSize:1].align));
        F.rays.scratchAlign = 256;  // Metal states none
        F.rays.instanceBytes = sizeof(MTLIndirectAccelerationStructureInstanceDescriptor);
        // The standard limits, as Apple documents them beside MTLAccelerationStructureUsageExtendedLimits (which costs
        // speed); Metal has no query for them.
        F.rays.maxGeometries = 1u << 24;
        F.rays.maxTriangles = 1ull << 28;
        F.rays.maxInstances = 1ull << 24;
    }
    F.encoderInterop = kInteropVideoToolbox;
    F.timestamps = freq != 0;
    F.limits.maxSlotBytes = device.maxBufferLength;
    F.limits.textureBorder = opt.textureBorder.value_or(0);  // none known: textures share one heap whatever a test asks
    // Metal has no query for it: Apple's feature set tables give 16384 px for Apple7 to Apple9 (cpp/rhi's reading).
    F.limits.maxTextureExtent = 16384;
    for (auto& d : F.limits.maxDispatch) d = kMetalMaxDispatch;  // device_class.h: none tighter confirmed
    F.limits.maxDrawIndexValue = kMaxDrawIndexValue;  // device_class.h: no query; one below the restart sentinel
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
          << ",\"sampleCounts\":" << F.sampleCounts << ",\"msaa\":{\"targetDepth32Float\":" << F.msaa.targetDepth32Float
          << ",\"sampledTargetRGBA16Float\":" << F.msaa.sampledTargetRGBA16Float
          << ",\"sampledTargetR32Uint\":" << F.msaa.sampledTargetR32Uint
          << ",\"sampledTargetDepth32Float\":" << F.msaa.sampledTargetDepth32Float
          << ",\"transientTargetRGBA32Uint\":" << F.msaa.transientTargetRGBA32Uint
          << ",\"standardSampleLocations\":" << (F.msaa.standardSampleLocations ? "true" : "false") << "}"
          << ",\"rays\":{\"supported\":" << (F.rays.supported ? "true" : "false") << ",\"enabled\":"
          << (F.rays.enabled ? "true" : "false") << ",\"structureAlign\":" << F.rays.structureAlign << "}"
          << ",\"apiValidation\":" << (apiValidation ? "true" : "false")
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
        // submission is left to complete, and the set goes below.
        removing.clear(), removingHeld.clear(), removingBytes = 0, removingSpeculative = 0;
        parked.clear(), heldFrees.clear();
        structures.clear();
        mems.clear();
        textures.clear();
        libraries.clear();
        held.clear(), settling.clear(), begunFrom.clear();
        freeAllocators.clear();
        freeCommandBuffers.clear();
        freeTables[0].clear();
        freeTables[1].clear();
        freeChunks.clear();
        for (auto& h : tsHeaps) h = nil;
        archive = nil, serializer = nil, taskOptions = nil;
        fill32 = nil, tsWait = nil, tsEvent = nil, event = nil, resourceTable = nil;
        for (size_t k = 0; k < std::size(samplers); ++k) samplers[k] = nil;
        stepEvent = nil, builds = nil;
        residency = nil, compiler = nil, queue = nil, device = nil;
    }
}

void MtlBackend::shutdown() {
    if (memorySource) {
        dispatch_source_cancel(memorySource);
        dispatch_semaphore_wait(memorySourceEnded, DISPATCH_TIME_FOREVER);
        memorySource = nil;
    }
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

// The source reports changes only, and only once it is registered, which dispatch_activate does not wait for: the level
// the system is at already is read in the registration handler, so no change falls between the two. The handlers run one
// at a time on the source's queue; once its cancellation is signalled (shutdown) none runs again. A read that fails
// reports nothing, and the device then hears the first change.
void MtlBackend::watchSystemMemory() {
    dispatch_queue_t q = dispatch_queue_create("palladion.gpu.system-memory", DISPATCH_QUEUE_SERIAL);
    dispatch_source_t s = dispatch_source_create(
        DISPATCH_SOURCE_TYPE_MEMORYPRESSURE, 0,
        DISPATCH_MEMORYPRESSURE_NORMAL | DISPATCH_MEMORYPRESSURE_WARN | DISPATCH_MEMORYPRESSURE_CRITICAL, q);
    if (!s) return;
    const auto report = [this](unsigned long level) {
        const SystemMemory now = level & DISPATCH_MEMORYPRESSURE_CRITICAL ? SystemMemory::Critical
                                 : level & DISPATCH_MEMORYPRESSURE_WARN   ? SystemMemory::Warning
                                                                          : SystemMemory::Normal;
        systemLevel.store(now), core->systemMemory(now);
    };
    memorySourceEnded = dispatch_semaphore_create(0);
    dispatch_semaphore_t ended = memorySourceEnded;
    __unsafe_unretained dispatch_source_t self = s;  // the source keeps its handler: no cycle
    dispatch_source_set_event_handler(s, ^{ report(dispatch_source_get_data(self)); });
    dispatch_source_set_cancel_handler(s, ^{ dispatch_semaphore_signal(ended); });
    dispatch_semaphore_t opened = dispatch_semaphore_create(0);
    dispatch_source_set_registration_handler(s, ^{
        int level = 0;  // the values are the source's: 1 normal, 2 warning, 4 critical
        size_t size = sizeof level;
        if (sysctlbyname("kern.memorystatus_vm_pressure_level", &level, &size, nullptr, 0) == 0)
            report((unsigned long)level);
        dispatch_semaphore_signal(opened);
    });
    memorySource = s;
    dispatch_activate(s);
    // The device opens knowing its level. Bounded: a registration that is late, or never comes, costs no open device.
    dispatch_semaphore_wait(opened, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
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
    } else if (rays() && rayMemory(kind)) {
        // A structure is made in a private heap only (a shared one makes none: the mini, macOS 27.0).
        const MTLResourceOptions options = MTLResourceStorageModePrivate | MTLResourceHazardTrackingModeUntracked;
        MTLHeapDescriptor* hd = [MTLHeapDescriptor new];
        hd.type = MTLHeapTypePlacement;
        hd.resourceOptions = options;
        hd.size = [device heapBufferSizeAndAlignWithLength:size options:options].size;
        mem.heap = [device newHeapWithDescriptor:hd];
        mem.buffer = [mem.heap newBufferWithLength:size options:options offset:0];
        if (!mem.buffer) return false;
        if (mem.buffer.gpuAddress % facts_.rays.structureAlign) {
            std::fprintf(stderr, "palladion gpu: a buffer for acceleration structures starts at 0x%llx, no multiple of %u\n",
                         (unsigned long long)mem.buffer.gpuAddress, facts_.rays.structureAlign);
            std::abort();
        }
        {
            std::lock_guard<std::mutex> sl(structuresM);
            structures[toId(mem.buffer)].heap = mem.heap;
        }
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
        out.cpu = mem.heap ? nullptr : static_cast<std::byte*>(mem.buffer.contents);  // private: not mapped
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
    publishTexture(t, d, textureBytes(d), out);
    return true;
}

void MtlBackend::publishTexture(id<MTLTexture> t, const TextureDesc& d, uint64_t bytes, Allocation& out) {
    {
        std::lock_guard<std::mutex> rl(resM);
        addResident(t);
    }
    auto x = std::make_unique<MtlTex>(MtlTex{t, d, true});
    out.id = ++nextId;
    out.texture = reinterpret_cast<uint64_t>(x.get());
    out.buffer = toId(t);
    out.bytes = bytes;
    std::lock_guard<std::mutex> l(m);
    textures[out.texture] = std::move(x);
}

// newTextureWithDescriptor:iosurface:plane: (MTLDevice.h). Shared storage: the CPU and the encoder read what the GPU
// wrote after completion, as with every buffer here (MTLStorageModeShared, MTLResource.h: coherent at command buffer
// boundaries). What the call would assert on under the debug layer is asked first, so it is a refusal by name.
std::string MtlBackend::importPlane(void* object, size_t plane, const TextureDesc& d, Allocation& out) {
    Pool pool;
    IOSurfaceRef io = static_cast<IOSurfaceRef>(object);
    const uint32_t most = facts_.limits.maxTextureExtent;
    if (!d.width || !d.height || d.width > most || d.height > most)
        return std::to_string(d.width) + "x" + std::to_string(d.height) + " texels: this device's textures are 1 to " +
               std::to_string(most) + " a side";
    const size_t row = IOSurfaceGetBytesPerRowOfPlane(io, plane);
    const NSUInteger align = [device minimumLinearTextureAlignmentForPixelFormat:toMtl(d.format)];
    if (align && row % align)
        return "rows of " + std::to_string(row) + " bytes, which this device takes only in multiples of " +
               std::to_string(align);
    countDriver(DriverOp::Made, DriverClass::Texture);
    id<MTLTexture> t = [device newTextureWithDescriptor:textureDescriptor(d, MTLStorageModeShared)
                                              iosurface:io
                                                  plane:plane];
    if (!t) return "Metal makes no texture over it";
    // A texture does not keep its IOSurface (cpp/media's finding), whose id names the surface while it lives (the core's
    // key), so it is made to: the reference goes with the texture, wherever that is let go.
    static const char kMemory = 0;
    objc_setAssociatedObject(t, &kMemory, (__bridge id)io, OBJC_ASSOCIATION_RETAIN);
    publishTexture(t, d, 0, out);
    return {};
}

Serial MtlBackend::free(const Allocation& a) {
    Pool pool;
    if (Serial answer = 0; askedAgain(a, answer)) return answer;
    if (a.texture) {
        std::unique_ptr<MtlTex> t;
        {
            std::lock_guard<std::mutex> l(m);
            auto it = textures.find(a.texture);
            if (it == textures.end()) return 0;
            t = std::move(it->second);
            textures.erase(it);
        }
        if (t->resident) {
            std::lock_guard<std::mutex> rl(resM);
            [residency removeAllocation:t->texture];
            removing.push_back(t->texture);  // released after the removal's commit and what was in flight then
            t.reset();  // its only reference is now `removing`'s, before answerFree can publish the removal
            removingBytes += a.bytes;
            if (a.speculative) removingSpeculative += a.bytes;
            ++removingTextures;  // Released(Texture) counted when it is released (releaseParked)
            countDriver(DriverOp::Residency, DriverClass::ResidencySet);
            ++resRemoved;
            residencyDirty = true;
            return answerFree(a);
        }
        t.reset();  // released at once
        countDriver(DriverOp::Released, DriverClass::Texture);
        releasedHere(a.bytes, a.speculative);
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
    if (mem.buffer && mem.heap) {  // its structures' objects first: nothing in flight names them any more
        HeapStructures gone;
        std::lock_guard<std::mutex> sl(structuresM);
        if (auto it = structures.find(toId(mem.buffer)); it != structures.end()) gone = std::move(it->second), structures.erase(it);
    }
    // It leaves the residency set at the reclaim step's commit (reclaim), and its memory then.
    countDriver(DriverOp::Released, DriverClass::Memory);
    std::lock_guard<std::mutex> rl(resM);
    if (mem.buffer) removing.push_back(mem.buffer);
    if (mem.buffer && !mem.heap) [residency removeAllocation:mem.buffer];
    if (mem.heap) [residency removeAllocation:mem.heap], removing.push_back(mem.heap);
    removingBytes += a.bytes;
    if (a.speculative) removingSpeculative += a.bytes;
    countDriver(DriverOp::Residency, DriverClass::ResidencySet);
    ++resRemoved;
    residencyDirty = true;
    return answerFree(a);
}

// The end of the core's reclaim step: the removals committed (the only commit that removes). Everything removed was
// used only by completed work.
void MtlBackend::reclaim() {
    Pool pool;
    {
        std::lock_guard<std::mutex> rl(resM);
        commitResidency();
    }
    releaseParked(endedSerial.load());  // what no submission still in flight was committed with goes now
}

TextureFootprint MtlBackend::footprint(const TextureDesc& d) {
    // A multisampled description the facts deny never reaches the driver (an assertion under the debug layer): its
    // plain bytes, and the recording that binds it is refused by name (msaaRefusal).
    if (!msaaRefusal(facts_, d).empty()) return {textureBytes(d), 1};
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

// A placed texture is never in the residency set (its heap is), and no Metal submission's head names it, so nothing
// the GPU runs reaches it; still, no texture object is destroyed under a flight on any backend, and Released(Texture)
// means its destruction, as on Vulkan. With work in flight it is answered held, by the last serial submitted at this
// first ask, fixed then (a later submission does not extend it, so the core's retry ends under a steady stream). The
// core asks again with the same id, the wrapper's address (keepHeld): so the wrapper stays in `textures`, marked
// dying, until that retry finds its serial ended and releases it; its address cannot be given to a texture placed
// meanwhile, and the retry releases exactly this one. Its heap holds its memory, so holding it holds no more.
Serial MtlBackend::unplaceTexture(uint64_t id) {
    Pool pool;
    std::unique_ptr<MtlTex> t;  // released outside the lock
    {
        std::lock_guard<std::mutex> l(m);
        auto it = textures.find(id);
        if (it == textures.end()) return 0;
        if (!it->second->dying) {
            const Serial last = lastSubmitted.load();
            if (last > endedSerial.load()) return it->second->dying = last;
        } else if (it->second->dying > endedSerial.load()) {
            return it->second->dying;
        }
        t = std::move(it->second);
        textures.erase(it);
    }
    t.reset();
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
        // The front end takes most of its time over the texture classes of <metal_stdlib>, and from 3.1 on they grow with
        // each version: the engine's 175 modules took 57.6 s on an M2 Pro at the default version, and 12.5 s at this one,
        // from which it makes the same arithmetic. A module that needs a later one would name it.
        co.languageVersion = MTLLanguageVersion3_0;
        ld.options = co;
        ld.name = str(mod.id);
        NSError* err = nil;
        const uint64_t t0 = nowNs();
        lib = [compiler newLibraryWithDescriptor:ld error:&err];
        const uint64_t ns = nowNs() - t0;
        ++frontEnds, frontEndNs += ns;
        printFigures(mod, "library", {}, ns);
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

// A library's function, with the pipeline's values for its module's constants.
MTL4FunctionDescriptor* functionOf(id<MTLLibrary> lib, const ShaderModule& m, const std::string& entry, const Constants& of) {
    MTL4LibraryFunctionDescriptor* fd = [MTL4LibraryFunctionDescriptor new];
    fd.library = lib, fd.name = str(entry);
    if (m.constants.empty()) return fd;  // one that reads any is specialised, though every value be the module's own
    MTLFunctionConstantValues* values = [MTLFunctionConstantValues new];
    for (const ConstantValue& c : of) {
        const auto it = std::ranges::find(m.constants, c.name, &ShaderConstant::name);
        if (it == m.constants.end()) continue;  // the core has refused it
        const bool on = c.value != 0;
        switch (it->type) {
            case ShaderConstant::Type::Bool: [values setConstantValue:&on type:MTLDataTypeBool atIndex:it->id]; break;
            case ShaderConstant::Type::Uint: [values setConstantValue:&c.value type:MTLDataTypeUInt atIndex:it->id]; break;
            case ShaderConstant::Type::Int: [values setConstantValue:&c.value type:MTLDataTypeInt atIndex:it->id]; break;
            case ShaderConstant::Type::Float: [values setConstantValue:&c.value type:MTLDataTypeFloat atIndex:it->id]; break;
        }
    }
    MTL4SpecializedFunctionDescriptor* sd = [MTL4SpecializedFunctionDescriptor new];
    sd.functionDescriptor = fd, sd.constantValues = values;
    return sd;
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
    MTL4ComputePipelineDescriptor* pd = [MTL4ComputePipelineDescriptor new];
    pd.label = str(d.label);
    pd.computeFunctionDescriptor = functionOf(lib, mod, d.entry, d.constants);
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
    const uint64_t ns = nowNs() - t0;
    ++(hit ? hitBuilds : missBuilds), (hit ? hitBuildNs : missBuildNs) += ns;
    if (s) printFigures(mod, "compute " + d.entry, d.constants, ns, s.maxTotalThreadsPerThreadgroup, s.staticThreadgroupMemoryLength);
    if (!s) {
        error = "compute pipeline '" + d.label + "' rejected: " + (err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    // Shader validation takes about twice a kernel's own group memory. One that has no room with it, and has room of itself, is made
    // without: it would stop the process at its first dispatch.
    const uint64_t room = device.maxThreadgroupMemoryLength;
    if (validationRead.shader && s.staticThreadgroupMemoryLength > room) {
        MTL4PipelineOptions* plain = [MTL4PipelineOptions new];
        plain.shaderValidation = MTLShaderValidationDisabled;
        pd.options = plain;
        id<MTLComputePipelineState> own = [compiler newComputePipelineStateWithDescriptor:pd compilerTaskOptions:taskOptions error:&err];
        if (own && own.staticThreadgroupMemoryLength <= room) {
            static std::mutex telling;
            static std::set<std::string> told;
            if (const std::scoped_lock lock(telling); told.insert(d.label).second)
                std::fprintf(stderr, "palladion gpu: '%s' runs without shader validation, with which its groups take %llu bytes of the GPU's %llu (%llu without)\n",
                             d.label.c_str(), (unsigned long long)s.staticThreadgroupMemoryLength, (unsigned long long)room, (unsigned long long)own.staticThreadgroupMemoryLength);
            s = own;
        }
    }
    if (s.staticThreadgroupMemoryLength > room) {
        error = "compute pipeline '" + d.label + "': its groups take " + std::to_string(s.staticThreadgroupMemoryLength) + " bytes of memory, and this GPU has " + std::to_string(room);
        return nullptr;
    }
    // A kernel of many registers may be given fewer lanes a group than the GPU's most.
    if (const uint64_t lanes = uint64_t(e->threads[0]) * e->threads[1] * e->threads[2]; lanes > s.maxTotalThreadsPerThreadgroup) {
        error = "compute pipeline '" + d.label + "': its groups have " + std::to_string(lanes) + " threads, and this GPU gives it at most " +
                std::to_string(s.maxTotalThreadsPerThreadgroup);
        return nullptr;
    }
    auto p = std::make_shared<MtlPipe>();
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
    pd.vertexFunctionDescriptor = functionOf(lib, mod, d.vertex, d.constants);
    if (!d.fragment.empty()) pd.fragmentFunctionDescriptor = functionOf(lib, mod, d.fragment, d.constants);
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
    const uint64_t ns = nowNs() - t0;
    ++(hit ? hitBuilds : missBuilds), (hit ? hitBuildNs : missBuildNs) += ns;
    if (s) printFigures(mod, d.vertex + " " + d.fragment, d.constants, ns);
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
    p->module_ = d.module, p->label_ = d.label, p->render = s;
    p->depth = [device newDepthStencilStateWithDescriptor:dd];
    p->bias = d.depthBias, p->slope = d.depthSlope;
    p->slots = entrySlots(*ve) | (fe != mod.entries.end() ? entrySlots(*fe) : 0u);
    return p;
}

std::shared_ptr<Pipeline> MtlBackend::tilePipeline(const TilePipelineDesc& d, std::string& error) {
    Pool pool;
    const ShaderModule& mod = *d.module;
    const std::string what = "tile pipeline '" + d.label + "'";
    auto e = std::find_if(mod.entries.begin(), mod.entries.end(),
                          [&](const ShaderEntry& x) { return x.name == d.entry && x.stage == EntryStage::Tile; });
    if (e == mod.entries.end()) {
        error = what + ": module '" + mod.id + "' has no tile entry '" + d.entry + "'";
        return nullptr;
    }
    id<MTLLibrary> lib = library(mod, error);
    if (!lib) {
        error = what + ": " + error;
        return nullptr;
    }
    MTL4TileRenderPipelineDescriptor* pd = [MTL4TileRenderPipelineDescriptor new];
    pd.label = str(d.label);
    pd.tileFunctionDescriptor = functionOf(lib, mod, d.entry, d.constants);
    pd.rasterSampleCount = d.samples;
    pd.threadgroupSizeMatchesTileSize = YES;
    for (size_t i = 0; i < d.colors.size(); ++i) pd.colorAttachments[i].pixelFormat = toMtl(d.colors[i]);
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
    const uint64_t ns = nowNs() - t0;
    ++(hit ? hitBuilds : missBuilds), (hit ? hitBuildNs : missBuildNs) += ns;
    if (s) printFigures(mod, "tile " + d.entry, d.constants, ns, s.maxTotalThreadsPerThreadgroup);
    if (!s) {
        error = what + " rejected: " + (err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    auto p = std::make_shared<MtlPipe>();
    p->module_ = d.module, p->label_ = d.label, p->render = s;
    p->tileThreads = uint32_t(s.maxTotalThreadsPerThreadgroup);
    p->slots = entrySlots(*e);
    return p;
}

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

id<MTL4CommandAllocator> MtlBackend::takeAllocator() {
    std::lock_guard<std::mutex> l(m);
    if (!settling.empty()) settleAllocators();
    id<MTL4CommandAllocator> a = freeAllocators.take();
    if (!a) return countDriver(DriverOp::Made, DriverClass::CommandPool), [device newCommandAllocator];
    // The rule's check at the other door, before the reset: none begun from it lives (testkit::allocatorRule).
    if (auto it = begunFrom.find(ObjKey{}(a)); it != begunFrom.end()) {
        takenWithLive += liveFrom(a) != 0;
        it->second.clear();
    }
    [a reset];
    return a;
}
id<MTL4CommandBuffer> MtlBackend::beginCommandBuffer(id<MTL4CommandAllocator> a) {
    id<MTL4CommandBuffer> c;
    {
        std::lock_guard<std::mutex> l(m);
        c = freeCommandBuffers.take();
        if (!c) {
            countDriver(DriverOp::Made, freeCommandBuffers.keepsNothing() ? DriverClass::ValidationCommandBuffer
                                                                          : DriverClass::CommandBuffer);
            c = [device newCommandBuffer];
        }
        if (freeCommandBuffers.keepsNothing()) begunFrom[ObjKey{}(a)].push_back(c);
    }
    [c beginCommandBufferWithAllocator:a];
    return c;
}

// The allocator's rule. An allocator goes into the pool, whose next take resets it, only once no command buffer begun
// from it lives: Metal 4 asks that every command buffer with memory from an allocator be complete before its reset
// (MTL4CommandAllocator reset), and the validation layer keeps state on a command buffer until it goes (as on a reused
// one, the note at keepNothing above), so here each is gone first. The giver releases its own references before it
// gives (giveBack); one held past that (Metal's own, or a submit still returning) makes the allocator wait in
// `settling`, held and looked at again at each take, for as long as it takes: never pooled, nor released, while one
// lives (testkit::allocatorRule counts the waits). Without validation nothing is recorded: a command
// buffer goes back to its own pool, complete, and is begun again only from an allocator taken later, as Metal
// documents. `now`: testing (Hook::PoolAllocatorBeforeItsCommandBuffers), the order before this rule, pooled at once.
uint32_t MtlBackend::liveFrom(id<MTL4CommandAllocator> a) {
    auto it = begunFrom.find(ObjKey{}(a));
    if (it == begunFrom.end()) return 0;
    uint32_t n = 0;
    for (const auto& c : it->second) n += c != nil;
    return n;
}
void MtlBackend::poolAllocator(id<MTL4CommandAllocator> a, bool now) {
    if (!now && liveFrom(a)) {
        ++allocatorWaits;
        settling.push_back(a);
        return;
    }
    pooledWithLive += liveFrom(a) != 0;  // testing (testkit::allocatorRule): only the hook
    freeAllocators.give(a);  // its record stays until its next take, which checks it again
}
void MtlBackend::settleAllocators() {
    for (size_t i = 0; i < settling.size();) {
        if (liveFrom(settling[i])) {
            ++i;
            continue;
        }
        freeAllocators.give(settling[i]);
        settling.erase(settling.begin() + ptrdiff_t(i));
    }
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
                          std::vector<id<MTLBuffer>>& chunks, bool allocatorFirst) {
    bool released = false;  // under validation the pool keeps no command buffer: they go here, before the allocator
    {
        std::lock_guard<std::mutex> l(m);
        if (a && allocatorFirst) poolAllocator(a, true);  // testing: the order before the allocator's rule
        for (Piece& p : pieces) {
            if (p.built) continue;
            recycledUncommitted += !p.committed;  // testing (testkit::commandBuffersRecycledUncommitted): stays 0
            if (!freeCommandBuffers.give(p.cmd)) countDriver(DriverOp::Released, DriverClass::ValidationCommandBuffer);
            if (holding) held.push_back(p.cmd);  // testing (testkit::holdCommandBuffers): as Metal may keep one
        }
        if (t && !apiValidation) freeTables[0].give(t);  // a list's table serves either kind of encoder
        for (id<MTLBuffer> c : chunks) freeChunks.give(c);
        released = freeCommandBuffers.keepsNothing();
        if (a && !allocatorFirst && !released) poolAllocator(a, false);  // its command buffers are in their pool now
    }
    // The caller's last references to the command buffers the pool did not keep: released here, outside the lock,
    // before the allocator whose memory they were encoded into goes back (poolAllocator).
    pieces.clear();
    if (a && !allocatorFirst && released) {
        std::lock_guard<std::mutex> l(m);
        poolAllocator(a, false);
    }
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
    cmd = b.beginCommandBuffer(allocator);
    if (!b.apiValidation) table = b.takeTable(false);
}

void MtlList::dropUncommitted() {
    std::erase_if(pieces, [](const Piece& p) { return !p.committed; });
}

MtlList::~MtlList() {
    Pool pool;
    if (!ended) end();
    // A command buffer never committed (a list refused or dropped, or a submitted list's empty piece, which submit
    // skips) is not given back: it is released here, before its allocator goes back, as cpp/rhi reuses a command buffer
    // only once committed. When this backend reused dropped lists' ended, never committed command buffers, the next
    // list's first commit ran zero-length and its timestamp read unwritten (the mini, gate run 20261212-043330): the
    // suspected cause, which Timestamps.AListNeverSubmittedGivesItsEntriesBack confirms or refutes.
    cmd = nil;  // the last piece's, which `pieces` holds: none stays here once the allocator is back
    dropUncommitted();
    b.giveBack(allocator, pieces, b.apiValidation ? nil : table, chunks);
    allocator = nil;
    if (b.apiValidation && table) countDriver(DriverOp::Released, DriverClass::ValidationArgumentTable);
    // Its timestamp entries go back here, whether or not it was submitted: a list refused or dropped before submission
    // holds them as one in flight does (the completion read them, if it was submitted, before letting it go).
    if (!timestamps.empty()) b.giveBackTimestamps(timestamps);
}

void MtlList::giveBack(bool allocatorFirst) {
    if (!ended) return;
    Pool pool;
    structures.clear();
    cmd = nil;  // as ~MtlList
    dropUncommitted();  // released, not reused (as ~MtlList)
    b.giveBack(allocator, pieces, b.apiValidation ? nil : table, chunks, allocatorFirst);
    if (b.apiValidation && table) countDriver(DriverOp::Released, DriverClass::ValidationArgumentTable);
    allocator = nil, table = nil;
    pieces.clear(), chunks.clear();
}

void MtlList::endEncoder() {
    if (encoder) [encoder endEncoding];
    encoder = nil;
    kind = Encoder::None;
    nativeOpen = false;
}

void MtlList::beginEncoder(Encoder k, const PassOpen& po) {
    endEncoder();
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
            x.storeAction = (a.att.store || a.kept) && t.storageMode != MTLStorageModeMemoryless ? MTLStoreActionStore
                                                                                      : MTLStoreActionDontCare;
            const TextureDesc& d = a.slot.desc;
            if (id<MTLTexture> to = a.resolves ? b.tex(a.resolve.texture) : nil) {
                x.resolveTexture = to;
                x.storeAction = x.storeAction == MTLStoreActionStore ? MTLStoreActionStoreAndMultisampleResolve
                                                                     : MTLStoreActionMultisampleResolve;
                pd.depthAttachment.depthResolveFilter = MTLMultisampleDepthResolveFilterSample0;
            }
            if (a.depth) {
                pd.depthAttachment.clearDepth =
                    a.poisonClear ? double(a.poisonPattern & 0xFFFFu) / 65535.0 : double(a.att.clearDepth);
            } else {
                MTLClearColor c = MTLClearColorMake(a.att.clear[0], a.att.clear[1], a.att.clear[2], a.att.clear[3]);
                if (a.poisonClear) {
                    // The pattern as the target's clear value (Vulkan's poisonClear, the same values).
                    const uint32_t p = a.poisonPattern;
                    if (d.format == Format::R32Uint || d.format == Format::RG32Uint || d.format == Format::RGBA32Uint) {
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
        // Stated: a tile kernel is dispatched with this size, and Metal's own choice is not known here.
        if (po.tileWidth) pd.tileWidth = po.tileWidth, pd.tileHeight = po.tileHeight;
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
        const MTLRenderStages reads = MTLRenderStageVertex | MTLRenderStageFragment | (po.tileWidth ? MTLRenderStageTile : 0);
        if (table) [re setArgumentTable:table atStages:reads];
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
        if (!after && br.dep.srcStages == kStageStructure) return;  // the builds' turn came between
        if (!after) after = own;
        [encoder barrierAfterEncoderStages:after beforeEncoderStages:before visibilityOptions:vis];
    }
}

id<MTL4ComputeCommandEncoder> MtlList::computeEncoder() {
    if (kind != Encoder::Compute) {
        // After builds, which ended the encoder that the derivation counts on; it opens one ahead of all else.
        PassOpen none;
        beginEncoder(Encoder::Compute, none);
    }
    encoded = true;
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
    cmd = b.beginCommandBuffer(allocator);
    encoded = false;
    timestamps.push_back({pass, entry});
}

void MtlList::open(const PassOpen& po) {
    Pool pool;
    endBuildEncoder();
    if (po.kind != PassKind::BuildStructures) endBuilds();
    // After another Build pass, which the encoder's own barrier orders (buildEncoder), there is no encoder of the
    // Metal 4 queue to say it in; what follows the builds begins one anew, committed once they have completed.
    for (const Command& c : po.lowered) {
        if (built) break;
        if (c.kind == Command::BeginEncoder) beginEncoder(c.encoder, po);
        else if (c.kind == Command::Barrier) barrier(c.barrier);
    }
    // Builds are committed once everything before them has ended, so barriers alone ahead of them are not committed:
    // such a commit's GPU times are of nothing, and were seen past the start of what came after it.
    if (po.kind != PassKind::BuildStructures && encoder) encoded = true;
    switch (po.kind) {
        case PassKind::Compute:
        case PassKind::Render:
        case PassKind::BuildStructures: break;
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
        case PassKind::HandOff: break;  // completion makes the writes visible outside (import.h)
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
    [re setDepthBias:mp.bias slopeScale:mp.slope clamp:0];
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
    [re setDepthBias:mp.bias slopeScale:mp.slope clamp:0];
    bindPush(push, bytes, mp.slots);
    [re drawPrimitives:MTLPrimitiveTypeTriangle indirectBuffer:bufferOf(a.buffer).gpuAddress + a.offset + offset];
}
void MtlList::tile(Pipeline& p, const void* push, uint32_t bytes, uint32_t width, uint32_t height) {
    Pool pool;
    auto& mp = static_cast<MtlPipe&>(p);
    if (kind != Encoder::Render) return;
    id<MTL4RenderCommandEncoder> re = (id<MTL4RenderCommandEncoder>)encoder;
    [re setRenderPipelineState:mp.render];
    bindPush(push, bytes, mp.slots);
    [re dispatchThreadsPerTile:MTLSizeMake(width, height, 1)];
}
void MtlList::cull(CullFaces faces) {
    if (kind != Encoder::Render) return;
    [(id<MTL4RenderCommandEncoder>)encoder setCullMode:faces == CullFaces::Front  ? MTLCullModeFront
                                                       : faces == CullFaces::Back ? MTLCullModeBack
                                                                                  : MTLCullModeNone];
}
// The index buffer is resident from its allocation until the reclaim after its last pin (addResident; reclaim). Its
// address is 4-aligned and its length holds `count` indices (the core's checks).
void MtlList::drawIndexed(Pipeline& p, const void* push, uint32_t bytes, const SlotView& indices, uint64_t offset,
                          uint32_t count, uint32_t instances) {
    Pool pool;
    auto& mp = static_cast<MtlPipe&>(p);
    if (kind != Encoder::Render) return;
    id<MTL4RenderCommandEncoder> re = (id<MTL4RenderCommandEncoder>)encoder;
    [re setRenderPipelineState:mp.render];
    [re setDepthStencilState:mp.depth];
    [re setDepthBias:mp.bias slopeScale:mp.slope clamp:0];
    bindPush(push, bytes, mp.slots);
    [re drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                   indexCount:count
                    indexType:MTLIndexTypeUInt32
                  indexBuffer:bufferOf(indices.buffer).gpuAddress + indices.offset + offset
            indexBufferLength:uint64_t(count) * 4
                instanceCount:instances];
}

// ---- Rays (gpu.h, "Rays") -------------------------------------------------------------------------------------------

namespace {
using MtlInstance = MTLIndirectAccelerationStructureInstanceDescriptor;
// A kernel writes the same words (shaders/gpu/palladion/gpu/rays.slang).
static_assert(sizeof(MtlInstance) == 72 && offsetof(MtlInstance, transformationMatrix) == 0 &&
              offsetof(MtlInstance, options) == 48 && offsetof(MtlInstance, mask) == 52 &&
              offsetof(MtlInstance, intersectionFunctionTableOffset) == 56 && offsetof(MtlInstance, userID) == 60 &&
              offsetof(MtlInstance, accelerationStructureID) == 64 && sizeof(MTLResourceID) == 8);
static_assert(MTLAccelerationStructureInstanceOptionDisableTriangleCulling == 1 &&
              MTLAccelerationStructureInstanceOptionOpaque == 4 && MTLAccelerationStructureInstanceOptionNonOpaque == 8,
              "gpu.h's instanceFlags");

MTLAccelerationStructureUsage usageOf(const StructureDesc& d) {
    return (d.refit ? MTLAccelerationStructureUsageRefit : MTLAccelerationStructureUsageNone) |
           (d.fastBuild ? MTLAccelerationStructureUsagePreferFastBuild : MTLAccelerationStructureUsageNone);
}
// What a description says, with the data a build reads (`data`) or none, for its sizes.
MTLPrimitiveAccelerationStructureDescriptor* bottomDescriptor(const StructureDesc& d, const std::vector<TriangleView>* data) {
    NSMutableArray* sets = [NSMutableArray arrayWithCapacity:d.triangles.size()];
    for (size_t i = 0; i < d.triangles.size(); ++i) {
        const TriangleDesc& t = d.triangles[i];
        MTLAccelerationStructureTriangleGeometryDescriptor* g = [MTLAccelerationStructureTriangleGeometryDescriptor new];
        g.vertexFormat = MTLAttributeFormatFloat3;
        g.vertexStride = t.stride;
        g.indexType = MTLIndexTypeUInt32;
        g.triangleCount = t.triangles;
        g.opaque = t.opaque;
        // A query is offered a triangle that is not opaque once a ray at most (as Vulkan's NO_DUPLICATE_ANY_HIT).
        g.allowDuplicateIntersectionFunctionInvocation = NO;
        if (data) {
            const TriangleView& v = (*data)[i];
            g.vertexBuffer = bufferOf(v.vertices.slot.buffer);
            g.vertexBufferOffset = v.vertices.slot.offset + v.vertices.offset;
            if (t.indexed) {
                g.indexBuffer = bufferOf(v.indices.slot.buffer);
                g.indexBufferOffset = v.indices.slot.offset + v.indices.offset;
            }
        }
        [sets addObject:g];
    }
    MTLPrimitiveAccelerationStructureDescriptor* p = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    p.geometryDescriptors = sets;
    p.usage = usageOf(d);
    return p;
}
MTLInstanceAccelerationStructureDescriptor* topDescriptor(const StructureDesc& d, uint32_t count) {
    MTLInstanceAccelerationStructureDescriptor* p = [MTLInstanceAccelerationStructureDescriptor descriptor];
    p.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeIndirect;
    p.instanceDescriptorStride = sizeof(MtlInstance);
    p.instanceCount = count;
    p.usage = usageOf(d);
    return p;
}
}  // namespace

StructureSizes MtlBackend::structureSizes(const StructureDesc& d) const {
    Pool pool;
    const MTLAccelerationStructureSizes z = [device
        accelerationStructureSizesWithDescriptor:d.top ? (MTLAccelerationStructureDescriptor*)topDescriptor(d, d.instances)
                                                       : bottomDescriptor(d, nullptr)];
    // What it takes of its heap.
    const uint64_t placed = [device heapAccelerationStructureSizeAndAlignWithSize:z.accelerationStructureSize].size;
    // A refit is a build here (buildBottom), and takes the scratch of one.
    return {placed, z.buildScratchBufferSize, d.refit ? z.buildScratchBufferSize : 0, {}};
}

// Made with no lock held, then published; a thread that lost the race lets its own go.
std::shared_ptr<MtlStructure> MtlBackend::structureOver(const StructureView& v) {
    const StructureKey key{v.slot.offset + v.offset, v.bytes, v.top};
    id<MTLHeap> heap;
    {
        std::lock_guard<std::mutex> l(structuresM);
        HeapStructures& h = structures[v.slot.buffer];
        if (auto it = h.made.of.find(key); it != h.made.of.end()) {
            it->second.used = ++structureUses;
            return it->second.s;
        }
        heap = h.heap;
    }
    // testing (FailStructure): refused as a device out of memory would be; Metal is not called.
    id<MTLAccelerationStructure> object =
        armStructureFail.exchange(false) ? nil : [heap newAccelerationStructureWithSize:key.bytes offset:key.offset];
    if (!object) {
        noteRefusal("an acceleration structure (Metal made none in its heap)", true);
        return nullptr;
    }
    countDriver(DriverOp::Made, DriverClass::Structure);
    auto made = std::make_shared<MtlStructure>();
    made->object = object, made->id = object.gpuResourceID._impl;
    std::vector<std::shared_ptr<MtlStructure>> gone;  // let go of after the lock
    std::lock_guard<std::mutex> l(structuresM);
    BufferStructures<MtlStructure>& bs = structures[v.slot.buffer].made;
    auto& e = bs.of.emplace(key, BufferStructures<MtlStructure>::Entry{made, 0}).first->second;
    e.used = ++structureUses;
    const std::shared_ptr<MtlStructure> s = e.s;
    if (bs.of.size() >= bs.sweepAt) bs.sweep(gone);
    return s;
}

MtlStructure* MtlList::structure(const StructureView& v) {
    return structures.find(v, [&] { return b.structureOver(v); });
}

uint64_t MtlList::structureHandle(const StructureView& v) {
    // Slang 2026.23.1's DescriptorHandle<RaytracingAccelerationStructure> is, in Metal, the structure's resource id.
    Pool pool;
    const MtlStructure* s = structure(v);
    return s ? s->id : 0;
}

id<MTLAccelerationStructureCommandEncoder> MtlList::buildEncoder() {
    if (building) return building;
    const bool first = !built;
    if (first) {
        endEncoder();
        [cmd endCommandBuffer];
        pieces.push_back({cmd, false, !encoded});
        cmd = nil, encoded = false;
        built = [b.builds commandBufferWithUnretainedReferences];  // the list and its frame hold what it names
    }
    countEncoder();
    building = [built accelerationStructureCommandEncoder];
    // A Build pass after another: all of that one first.
    if (!first) [building waitForFence:buildsFence];
    return building;
}
void MtlList::endBuildEncoder() {
    if (building) {
        if (!buildsFence) buildsFence = [b.device newFence];
        [building updateFence:buildsFence];
    }
    [building endEncoding];
    building = nil;
}
void MtlList::endBuilds() {
    if (!built) return;
    endBuildEncoder();
    Piece p;
    p.built = built;
    pieces.push_back(p);
    built = nil;
    cmd = b.beginCommandBuffer(allocator);
}

void MtlList::buildBottom(std::span<const BottomView> builds) {
    Pool pool;
    std::vector<const MtlStructure*> objects;
    for (const BottomView& v : builds) {
        objects.push_back(structure(v.into));
        if (!objects.back()) return;  // noted: the core refuses the recording
    }
    // What a frame refits (`from`) is built anew: no way of refitting on this queue was found that never leaves a structure
    // with holes that rays go through. Seven refitted from one, on the mini's M2 Pro with macOS 27.0, in runs of
    // SceneRaysGpu.TheLoopsFramesMeetWhatEachMeetsAlone: copied and then refitted in place, 40 of 1,693 failed with fences between
    // the encoders, 19 of 1,488 with an event's signal and wait, 52 of 2,000 with an encoder for each; refitted straight into their
    // own places behind a fence, none of 2,723, and then one of another test's, in a single run of its suite. Built anew none of
    // 1,704 did. At 1080p and 8 steps a formula's surface takes 17 to 26 ms so, and 10 refitted.
    id<MTLAccelerationStructureCommandEncoder> e = buildEncoder();
    for (size_t i = 0; i < builds.size(); ++i) {
        const BottomView& v = builds[i];
        [e buildAccelerationStructure:objects[i]->object
                           descriptor:bottomDescriptor(*v.desc, &v.triangles)
                        scratchBuffer:bufferOf(v.scratch.slot.buffer)
                  scratchBufferOffset:v.scratch.slot.offset + v.scratch.offset];
    }
}

void MtlList::buildTop(const TopView& v) {
    Pool pool;
    const MtlStructure* s = nullptr;
    for (size_t i = 0; i < v.instances.size(); ++i) {
        const Instance& in = v.instances[i];
        // Instances of one mesh mostly follow one another.
        if (!s || !samePlace(v.structures[i], v.structures[i - 1])) s = structure(v.structures[i]);
        if (!s) return;  // noted
        MtlInstance r{};
        for (int row = 0; row < 3; ++row)  // by columns: Metal takes a matrix by its rows from Apple9 on
            for (int column = 0; column < 4; ++column)
                r.transformationMatrix.columns[column].elements[row] = in.transform[4 * row + column];
        r.options = MTLAccelerationStructureInstanceOptions(instanceFlags(in.opacity));
        r.mask = in.mask;
        r.userID = in.index;
        std::memcpy(&r.accelerationStructureID, &s->id, 8);
        std::memcpy(v.recordsCpu + i * sizeof r, &r, sizeof r);
    }
    if (!v.recordsCpu)
        for (const StructureView& x : v.structures)
            if (!structure(x)) return;  // noted; the list keeps each until its submission has ended
    const MtlStructure* into = structure(v.into);
    if (!into) return;
    MTLInstanceAccelerationStructureDescriptor* d = topDescriptor(*v.desc, v.count);
    d.instanceDescriptorBuffer = bufferOf(v.records.slot.buffer);
    d.instanceDescriptorBufferOffset = v.records.slot.offset + v.records.offset;
    [buildEncoder() buildAccelerationStructure:into->object
                                    descriptor:d
                                 scratchBuffer:bufferOf(v.scratch.slot.buffer)
                           scratchBufferOffset:v.scratch.slot.offset + v.scratch.offset];
}

void MtlList::references(std::span<const StructureView> from, std::byte* to) {
    Pool pool;
    for (const StructureView& v : from) {
        const MtlStructure* s = structure(v);
        if (!s) return;
        std::memcpy(to, &s->id, 8), to += 8;
    }
}

void MtlList::compactedSizes(std::span<const StructureView> from, const BuildBytes& to) {
    Pool pool;
    uint64_t at = to.slot.offset + to.offset;
    for (const StructureView& v : from) {
        const MtlStructure* s = structure(v);
        if (!s) return;
        [buildEncoder() writeCompactedAccelerationStructureSize:s->object
                                                       toBuffer:bufferOf(to.slot.buffer)
                                                         offset:at
                                                   sizeDataType:MTLDataTypeULong];
        at += 8;
    }
}

void MtlList::compact(const StructureView& from, const StructureView& into) {
    Pool pool;
    const MtlStructure *s = structure(from), *d = structure(into);
    if (!s || !d) return;
    [buildEncoder() copyAndCompactAccelerationStructure:s->object toAccelerationStructure:d->object];
}

void MtlList::end() {
    Pool pool;
    endBuilds();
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
        cmd = nil;  // one never committed goes here, before its allocator
        std::vector<id<MTLBuffer>> none;
        b.giveBack(allocator, pieces, nil, none);
        allocator = nil;
    }
    void giveBack(bool allocatorFirst = false) {  // as MtlList::giveBack; one never committed stays for the destructor
        if (!committed) return;
        Pool pool;
        std::vector<Piece> pieces{{cmd, false, false, true}};
        cmd = nil;
        id<MTL4CommandAllocator> a = allocator;
        allocator = nil;
        committed = false;
        std::vector<id<MTLBuffer>> none;
        b.giveBack(a, pieces, nil, none, allocatorFirst);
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
    u->cmd = beginCommandBuffer(u->allocator);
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
            if (!before) continue;  // builds alone wait for it: their turn comes after this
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
                uint64_t at = 0;
                for (uint32_t i = 0; i < std::max(1u, u.desc.levels) * std::max(1u, u.desc.layers); ++i) {
                    const uint32_t layer = i % std::max(1u, u.desc.layers), level = i / std::max(1u, u.desc.layers);
                    const uint32_t w = std::max(1u, u.desc.width >> level), h = std::max(1u, u.desc.height >> level);
                    const uint64_t row = w * texelBytes(u.desc.format);
                    [ce copyFromBuffer:bufferOf(u.staging.buffer)
                               sourceOffset:at
                          sourceBytesPerRow:row
                        sourceBytesPerImage:row * h
                                 sourceSize:MTLSizeMake(w, h, 1)
                                  toTexture:t
                           destinationSlice:layer
                           destinationLevel:level
                          destinationOrigin:MTLOriginMake(0, 0, 0)];
                    at += row * h;
                }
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
    Pool pool;
    Flight f;
    f.serial = rec->serial;
    f.rec = rec;
    // The head: the staged copies recorded at commit (NX3), attached in order; else the upload batch, on a compute
    // encoder of its own, and the producer barrier after it.
    bool hasHead = false;
    for (const Command& c : rec->head) hasHead |= c.kind == Command::Upload || c.kind == Command::Barrier;
    for (const auto& n : rec->nativeUploads) f.head.push_back({static_cast<MtlUpload&>(*n).cmd, false});
    f.borrowed = uint32_t(f.head.size());
    if (hasHead && rec->nativeUploads.empty()) {
        f.headAllocator = takeAllocator();
        id<MTL4CommandBuffer> hc = beginCommandBuffer(f.headAllocator);
        id<MTL4ComputeCommandEncoder> ce = [hc computeCommandEncoder];
        recordCopies(ce, rec->head, rec->uploads);
        [ce endEncoding];
        [hc endCommandBuffer];
        f.head.push_back({hc, false});
    }
    std::vector<Commit> commits(1);
    Tracked t;  // the bracket check's record: which commit each timestamp ends
    for (Piece& p : f.head) commits.back().cmds.push_back(p.cmd), p.committed = true;
    for (const auto& n : rec->nativeUploads) static_cast<MtlUpload&>(*n).committed = true;
    for (const SegmentRec& s : rec->segments)
        for (const auto& n : s.native) {
            if (!n) continue;
            MtlList& list = static_cast<MtlList&>(*n);
            size_t stamp = 0;
            for (Piece& p : list.pieces) {
                if (p.built) {
                    if (commits.back().cmds.empty()) commits.pop_back();
                    commits.push_back({.built = p.built});
                    p.committed = true;
                    commits.emplace_back();
                    continue;
                }
                if (!p.empty) commits.back().cmds.push_back(p.cmd), p.committed = true;
                if (p.timestamp) {
                    t.stamps.push_back({rec->serial, s.recording, list.timestamps[stamp++].first});
                    t.sub.stampCommits.push_back(uint32_t(commits.size() - 1));
                    commits.back().timestamp = true;
                    commits.emplace_back();
                }
            }
        }
    if (commits.back().cmds.empty()) commits.pop_back();
    // One command buffer at two places of one commit is a pool defect (the debug layer stops on it; without it the
    // object would be begun and committed twice): a named fatal on every run. A sort of the commit's addresses, n log n
    // in its command buffers (one per list piece and staged copy), into a list kept across submissions (one submitter
    // at a time), so nothing is allocated once warmed.
    for (const auto& c : commits) {
        commitCheck.clear();
        for (id<MTL4CommandBuffer> x : c.cmds) commitCheck.push_back(uintptr_t((__bridge void*)x));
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
        f.allocatorFirst = std::exchange(armAllocatorFirst, false);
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
        for (const Commit& x : commits) c.built.push_back(x.built != nil);
        c.committedAt = committedAt;
        if (f.inject == Inject::Loss) {
            Feedback::Error e;
            e.domain = FeedbackDomain::Queue, e.code = MTL4CommandQueueErrorAccessRevoked, e.injected = true;
            e.domainName = "MTL4CommandQueueErrorDomain";
            e.description = "injected by the test hook (testkit::Hook::LoseDevice)";
            c.errors.push_back(std::move(e));
        }
    }
    const Serial serial = rec->serial;
    // Before its commits: a removal committed from here on is parked under this serial or a later one, so it outlives
    // every commit of this submission (item G), whichever of the two commits comes first.
    lastSubmitted.store(serial, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_seq_cst);  // pairs with commitResidency's (D6)
    if (throwAt == Throw::BeforeCommit) throw std::runtime_error("the Metal submit threw before its commit (testing: ThrowSubmission)");
    bool kept;
    {
        std::lock_guard<std::mutex> l(m);
        f.kept = kept = keepsBack(commits);
        if (kept) {
            f.commits = std::move(commits), f.lose = lose;
            flights.push_back(std::move(f));
        }
    }
    if (!kept) {
        commit(serial, commits, lose);
        if (throwAt == Throw::AfterCommit)
            throw std::runtime_error("the Metal submit threw after its commit (testing: ThrowSubmissionAfterCommit)");
        commits.clear();  // this submit's references to the command buffers, gone before the completion can give them back
        std::lock_guard<std::mutex> l(m);
        flights.push_back(std::move(f));
    }
    cv.notify_all();
}

// A submission with builds is not queued behind the others: the completion thread commits it when they have ended
// (commit puts its builds in their place by the CPU, which takes a thread that may wait), and so is whatever comes after
// it meanwhile, in its order. The price is the queue's idle moment between two such submissions and two hand-overs to
// the CPU a command buffer of builds; an order that rests on a queued wait is not had for less, since Metal lets such a
// wait go by its own clock (the file's header comment, Rays).
bool MtlBackend::keepsBack(const std::vector<Commit>& commits) const {
    if (!flights.empty() && flights.back().kept) return true;
    return std::any_of(commits.begin(), commits.end(), [](const Commit& c) { return c.built != nil; });
}

void MtlBackend::commit(Serial serial, const std::vector<Commit>& commits, bool lose) {
    const bool timing = submissionTiming;
    const std::shared_ptr<Feedback> fb = feedback;
    // What a commit's end says, on Metal's thread: its error, if it has one, and its GPU start and end.
    const auto ended = [fb, serial, timing](size_t i, NSError* e, double start, double end) {
        const auto domainOf = [&] {
            return [e.domain isEqualToString:MTL4CommandQueueErrorDomain]   ? FeedbackDomain::Queue
                   : [e.domain isEqualToString:MTLCommandBufferErrorDomain] ? FeedbackDomain::CommandBuffer
                                                                            : FeedbackDomain::Other;
        };
        // A loss from any commit of the submission ends the process here, as it arrives, before any lock, lookup or
        // formatting: whatever an earlier commit reported, however late (past the feedback's bound, its entry gone),
        // and whoever holds the feedback lock (gpu.h, kDeviceLostExit).
        if (e)
            if (const FeedbackClass k = classifyFeedback(domainOf(), long(e.code)); k.lost)
                metalLost(k.name, domainOf(), long(e.code), serial, "a commit's feedback reported a loss");
        std::lock_guard<std::mutex> l(fb->m);
        auto it = fb->pending.find(serial);
        if (it == fb->pending.end() || it->second.dropped) return;
        if (e) {  // every commit's error, each its own incident
            Feedback::Error x;
            x.description = e.localizedDescription.UTF8String ? e.localizedDescription.UTF8String : "";
            x.domainName = e.domain.UTF8String ? e.domain.UTF8String : "";
            x.domain = domainOf();
            x.code = long(e.code);
            x.at = hostSeconds();  // as it arrives, not as the completion thread reads it
            x.start = start, x.end = end;
            x.commit = int(i);
            it->second.errors.push_back(std::move(x));
        }
        if (i < it->second.times.size()) it->second.times[i] = {start, end};
        if (timing) {  // the submission's interval (DeviceOptions::submissionTiming); per-commit times always
            if (start > 0 && (it->second.start == 0 || start < it->second.start)) it->second.start = start;
            it->second.end = std::max(it->second.end, end);
        }
        if (it->second.left) --it->second.left;
        ++fb->commitsIn, fb->ended.fetch_add(1, std::memory_order_relaxed);
        fb->cv.notify_all();
    };
    // Whether work of the Metal 4 queue may still run: what was committed before this submission, where the caller is
    // not the completion thread with all of it ended, and this submission's own commits there.
    bool working = true;
    for (size_t i = 0; i < commits.size(); ++i) {
        if (id<MTLCommandBuffer> built = commits[i].built) {
            // In its place by the CPU (the file's header comment, Rays): the queue's work before it has ended when the
            // event has the value asked here, and what follows is committed only once it has completed. Both waits are
            // this thread's, and neither runs out. A device that ends nothing is the watchdog's.
            if (working) {
                const uint64_t at = ++stepAt;
                [queue signalEvent:stepEvent value:at];
                while (![stepEvent waitUntilSignaledValue:at timeoutMS:100]) {}
                working = false;
            }
            [built addCompletedHandler:^(id<MTLCommandBuffer> r) {
              @autoreleasepool {
                  ended(i, r.error, r.GPUStartTime, r.GPUEndTime);
              }
            }];
            [built commit];
            [built waitUntilCompleted];
            continue;
        }
        working = true;
        MTL4CommitOptions* opts = [MTL4CommitOptions new];
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> r) {
          @autoreleasepool {  // on Metal's thread, which has none: r.error is autoreleased
              ended(i, r.error, r.GPUStartTime, r.GPUEndTime);
          }
        }];
        [queue commit:commits[i].cmds.data() count:commits[i].cmds.size() options:opts];
        if (commits[i].timestamp) {
            // Nothing after the timestamp starts before its sample is written (the file's header comment).
            std::lock_guard<std::mutex> l(m);
            [queue signalEvent:tsEvent value:++tsEventValue];
            [queue waitForEvent:tsEvent value:tsEventValue];
        }
    }
    if (!lose) [queue signalEvent:event value:serial];  // testing: a lost completion signal (the watchdog's case)
}

void MtlBackend::drain(Serial serial) {
    std::unique_lock<std::mutex> l(m);
    cv.wait(l, [&] { return doneSerial.load() >= serial || stopping; });
}

uint64_t MtlBackend::timestamp(const StampKey& k) {
    std::lock_guard<std::mutex> l(m);
    if (auto it = stampsDone.find(k); it != stampsDone.end()) return it->second;
    auto t = tracked.find(k.serial);
    return t != tracked.end() && !t->second.settled ? kTimestampNotYet : 0;
}

// Settles every completed submission with timestamps whose check can be made, oldest first, then lets go of what no
// unsettled one needs (src/brackets.h).
void MtlBackend::settleBrackets() {
    Serial oldestOpen = ~Serial(0);
    for (auto it = tracked.begin(); it != tracked.end(); ++it) {
        Tracked& t = it->second;
        if (t.settled || t.stamps.empty()) continue;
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
        for (size_t i = 0; i < t.stamps.size(); ++i)
            if (!(*refused)[i] && t.values[i]) stampsDone[t.stamps[i]] = t.values[i];
        t.settled = true;
    }
    for (auto it = tracked.begin(); it != tracked.end() && it->first < oldestOpen;)
        it = it->second.sub.complete && (it->second.settled || it->second.stamps.empty()) ? tracked.erase(it)
                                                                                           : std::next(it);
    while (stampsDone.size() > 4096) stampsDone.erase(stampsDone.begin());
}

void MtlBackend::complete() {
    for (;;) {
        Pool pool;
        Flight* f = nullptr;
        {
            std::unique_lock<std::mutex> l(m);
            cv.wait(l, [&] { return stopping || !flights.empty(); });
            if (flights.empty()) return;
            f = &flights.front();
        }
        const Serial serial = f->serial;
        if (f->kept) {  // read here alone while it is true; all before it have ended
            const double now = hostSeconds();
            {
                std::lock_guard<std::mutex> l(m);
                brackets::Submission& x = tracked[serial].sub;
                x.committedAt = now, x.doneAtCommit = doneSerial.load();
            }
            {
                std::lock_guard<std::mutex> l(feedback->m);
                feedback->pending[serial].committedAt = now;
            }
            commit(serial, f->commits, f->lose);
            f->commits.clear();
            std::lock_guard<std::mutex> l(m);
            f->kept = false;  // what is submitted from here on follows it in the queue
        }
        // A loss reported by any pending submission's feedback (an injected one: the feedback handler ends the process
        // on a real one as it arrives) ends the process here: the queue is one, and a revoked queue may never signal
        // the event. Under feedback->m; the map holds the submissions in flight.
        const auto endOnLoss = [this] {
            for (const auto& [at, p] : feedback->pending)
                for (const Feedback::Error& e : p.errors)
                    if (const FeedbackClass k = classifyFeedback(e.domain, e.code); k.lost)
                        metalLost(k.name, e.domain, e.code, at, e.description.c_str());
        };
        while (![event waitUntilSignaledValue:serial timeoutMS:100]) {
            std::lock_guard<std::mutex> l(feedback->m);
            endOnLoss();
        }
        // Its commits' feedback, up to the bound (cpp/rhi K2.g: a submission whose outcome is unknown is failed).
        // How long this wait holds the submission (and its frame's memory) after the event signalled: FeedbackHold.
        const auto signalled = std::chrono::steady_clock::now();
        Feedback::Commits c;
        bool late = false;
        {
            std::unique_lock<std::mutex> l(feedback->m);
            auto& p = feedback->pending[serial];
            late = !feedback->cv.wait_for(l, kFeedbackBound, [&] {
                endOnLoss();
                return p.left == 0 && !p.dropped;
            });
            c = p;
            feedback->pending.erase(serial);
        }
        {
            const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - signalled).count());
            std::lock_guard<std::mutex> hl(holdM);
            ++hold.count, hold.ns += ns, hold.maxNs = std::max(hold.maxNs, ns);
        }
        // The feedback's errors, each classified and each its own incident (gpu.h, Incident); an armed verdict
        // replaces them at the classification's input.
        if (f->inject == Inject::Verdict) {
            Feedback::Error e;
            e.domain = FeedbackDomain::Queue, e.code = MTL4CommandQueueErrorInternal, e.injected = true;
            e.domainName = "MTL4CommandQueueErrorDomain";
            e.description = "injected by the test hook (testkit::Hook::FailSubmission)";
            c.errors.assign(1, std::move(e));
        }
        std::vector<Incident> errs;
        for (const Feedback::Error& e : c.errors) {
            const FeedbackClass verdict = classifyFeedback(e.domain, e.code);
            Incident x;
            x.source = e.injected ? IncidentSource::Injected : IncidentSource::Device;
            x.domain = incidentDomainOf(e.domain), x.code = int64_t(e.code), x.codeName = verdict.name;
            // The commit that reported it, by its place among the submission's (a Timestamp pass ends one).
            const std::string which = e.commit < 0 ? std::string()
                                                   : " (commit " + std::to_string(e.commit + 1) + " of " +
                                                         std::to_string(c.times.size()) + ")";
            x.text = std::string("metal command buffer") + which + ": " + verdict.name +
                     (e.domain == FeedbackDomain::Other ? " (" + e.domainName + ")" : std::string()) + ": " +
                     e.description + errorTiming(e, c.committedAt);
            errs.push_back(std::move(x));
        }
        if (late) {  // its outcome is unknown: an incident of the layer's own
            Incident x;
            x.source = IncidentSource::Backend, x.domain = IncidentDomain::Layer;
            x.code = int64_t(LayerRule::FeedbackLate), x.codeName = layerRuleName(LayerRule::FeedbackLate);
            x.text = "submission " + std::to_string(serial) + ": its commit feedback did not arrive within " +
                     std::to_string(kFeedbackBound.count()) + " s, so its outcome is unknown";
            errs.push_back(std::move(x));
        }
        if (rays() && !late && !turns.kept(c.committedAt, c.times, c.built) && errs.empty()) {
            Incident x;
            x.source = IncidentSource::Backend, x.domain = IncidentDomain::Layer;
            x.code = int64_t(LayerRule::TurnLost), x.codeName = layerRuleName(LayerRule::TurnLost);
            x.text = "submission " + std::to_string(serial) +
                     ": its acceleration structure builds did not run in their place among its other work (by the GPU's "
                     "times of its commits)";
            errs.push_back(std::move(x));
        }
        const bool failed = !errs.empty();
        // Its timestamps, read before the core reads them at delivery.
        std::vector<std::pair<StampKey, uint32_t>> entries;
        for (const SegmentRec& s : f->rec->segments)
            for (const auto& n : s.native)
                if (n)
                    for (auto [pass, e] : static_cast<MtlList&>(*n).timestamps)
                        entries.push_back({{serial, s.recording, pass}, e});
        {
            // Read, then given out only once their brackets are checked (settleBrackets): none for a failed one.
            std::lock_guard<std::mutex> l(m);
            Tracked& t = tracked[serial];
            std::map<StampKey, uint64_t> read;
            size_t unwritten = 0;
            for (const auto& [key, e] : entries) {
                NSData* d = [tsHeaps[e / kHeapEntries] resolveCounterRange:NSMakeRange(e % kHeapEntries, 1)];
                uint64_t v = 0;
                if (d.length >= sizeof(MTL4TimestampHeapEntry))
                    v = static_cast<const MTL4TimestampHeapEntry*>(d.bytes)->timestamp;
                unwritten += v == 0;  // an invalidated entry reads 0: never written (cpp/rhi's rule, carried)
                read[key] = v && !failed ? uint64_t(double(v) * nsPerTick) : 0;
            }
            // A submission whose timestamps were not all written publishes none of them, and the device reports it
            // (an error counted against the submission, which still completes): a bracket check that holds says
            // nothing about an entry Metal never wrote.
            if (unwritten && !failed) {
                Incident x;
                x.source = IncidentSource::Backend, x.domain = IncidentDomain::Layer;
                x.code = int64_t(LayerRule::TimestampsUnwritten);
                x.codeName = layerRuleName(LayerRule::TimestampsUnwritten);
                x.text = std::to_string(unwritten) + " of the " + std::to_string(entries.size()) +
                       " timestamps of submission " + std::to_string(serial) + " were not written";
                errs.push_back(std::move(x));
                for (auto& [key, v] : read) v = 0;
            }
            t.values.clear();
            for (const StampKey& key : t.stamps) t.values.push_back(read.count(key) ? read[key] : 0);
            t.sub.times = c.times, t.sub.built = c.built;
            t.sub.complete = true;
            recentTimes[serial] = c.times;
            double from = 0, to = 0;
            for (const auto& [start, end] : c.times)
                if (start > 0) from = from > 0 ? std::min(from, start) : start, to = std::max(to, end), longestPart = std::max(longestPart, end - start);
            longestSubmission = std::max(longestSubmission, to - from);
            while (recentTimes.size() > 64) recentTimes.erase(recentTimes.begin());
            if (failed) t.stamps.clear(), t.values.clear(), t.settled = true;  // none; its times still count for others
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
        // Its command buffers, allocators, tables and push chunks go back before the core is told it ended, as on
        // Vulkan: a loop whose slot comes back with the delivery then holds at most its depth's, never one frame's more.
        {
            std::vector<Piece> head;
            id<MTL4CommandAllocator> headAllocator = nil;
            {
                std::lock_guard<std::mutex> l(m);
                head = std::move(f->head);
                headAllocator = f->headAllocator;
                f->headAllocator = nil;
                head.erase(head.begin(), head.begin() + f->borrowed);  // ~MtlUpload's, given back with the uploads
                f->head.clear(), f->borrowed = 0;
            }
            std::vector<id<MTLBuffer>> none;
            giveBack(headAllocator, head, nil, none, f->allocatorFirst);
            headAllocator = nil;
            if (f->rec) {
                for (const auto& n : f->rec->nativeUploads) static_cast<MtlUpload&>(*n).giveBack(f->allocatorFirst);
                for (const SegmentRec& s : f->rec->segments)
                    for (const auto& n : s.native)
                        if (n) static_cast<MtlList&>(*n).giveBack(f->allocatorFirst);
            }
        }
        // What its end releases goes before the core is told: a held free the core asks again after this delivery
        // finds its objects gone (heldFrees).
        endedSerial.store(serial);
        releaseParked(serial);
        core->backendFinished(serial, errs, submissionTiming ? uint64_t(c.start * 1e9) : 0,
                              submissionTiming ? uint64_t(c.end * 1e9) : 0, hostEnd);
        Flight done;
        {
            std::lock_guard<std::mutex> l(m);
            done = std::move(flights.front());
            flights.pop_front();
            doneSerial = serial;
        }
        retire(std::move(done));
        cv.notify_all();
    }
}

void MtlBackend::retire(Flight&& done) {
    std::vector<id<MTLBuffer>> none;
    done.head.erase(done.head.begin(), done.head.begin() + done.borrowed);  // ~MtlUpload gives those back
    giveBack(done.headAllocator, done.head, nil, none);
    done.rec.reset();  // its lists: their allocators, command buffers, tables and chunks go back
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
        if (watch.observe(delivery, ended, now, line, sizeof line, "metal", kStallBound, processCpuNs(),
                          feedback->ended.load(std::memory_order_relaxed)))
            stallAbort("%s%s", systemLevel.load() == SystemMemory::Normal
                                   ? ""
                                   : "[gpu][metal] the machine is short of memory: what a frame reads is on its disk part of the time. A smaller "
                                     "picture or fewer steps of a shutter need less, and so does a machine with less else open\n",
                       line);
        if (lines && watch.periodic(delivery, now, line, sizeof line, "metal")) {
            watchdogWrite(line, std::strlen(line));
            double part, whole;
            {
                std::lock_guard<std::mutex> lm(m);
                part = longestPart, whole = longestSubmission;
            }
            const int n = std::snprintf(line, sizeof line, "[gpu][metal] so far the longest submission took %.2f s, the longest commit %.2f s\n", whole, part);
            watchdogWrite(line, size_t(n));
        }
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

namespace palladion::gpu {

// The planes read from the IOSurface itself; what this device's Metal does not take is the backend's to say (importPlane).
ImportedSurface importSurface(Device& d, IOSurfaceRef memory, std::string label) {
    ImportedSurface out;
    auto never = [&](const std::string& why) {
        out.refused = detail::neverRefusal();
        out.what = "surface '" + label + "': " + why;
        return out;
    };
    if (!(d.facts().encoderInterop & kInteropVideoToolbox)) return never("this device imports no IOSurface");
    if (!memory) return never("no IOSurface");
    const OSType format = IOSurfaceGetPixelFormat(memory);
    const bool ten = format == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange;
    if (!ten && format != kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange &&
        format != kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) {
        std::string name;
        for (int shift = 24; shift >= 0; shift -= 8) {
            const char c = char(format >> shift & 0xff);
            name += c >= 0x20 && c < 0x7f ? c : '?';
        }
        return never("an IOSurface of pixel format '" + name + "' (" + std::to_string(format) +
                     "); it takes '420v', '420f' and 'x420'");
    }
    if (const size_t n = IOSurfaceGetPlaneCount(memory); n != 2)
        return never("an IOSurface of " + std::to_string(n) + " planes, not two");
    detail::Core::SurfaceImport in;
    const Format formats[] = {ten ? Format::R16Unorm : Format::R8Unorm, ten ? Format::RG16Unorm : Format::RG8Unorm};
    const size_t width = IOSurfaceGetWidth(memory), height = IOSurfaceGetHeight(memory);
    for (size_t i = 0; i < 2; ++i) {
        // The format's planes, which the IOSurface's maker states apart from it.
        const size_t w = i ? (width + 1) / 2 : width, h = i ? (height + 1) / 2 : height, element = (i + 1) * (ten ? 2 : 1);
        const size_t pw = IOSurfaceGetWidthOfPlane(memory, i), ph = IOSurfaceGetHeightOfPlane(memory, i);
        const size_t pe = IOSurfaceGetBytesPerElementOfPlane(memory, i), row = IOSurfaceGetBytesPerRowOfPlane(memory, i);
        if (!w || !h || pw != w || ph != h || pe != element || row < w * element)
            return never("plane " + std::to_string(i) + " is " + std::to_string(pw) + "x" + std::to_string(ph) + " of " +
                         std::to_string(pe) + "-byte elements in rows of " + std::to_string(row) + " bytes, where an IOSurface of " +
                         std::to_string(width) + "x" + std::to_string(height) + " has " + std::to_string(w) + "x" +
                         std::to_string(h) + " of " + std::to_string(element));
        PlaneDesc p;
        p.texture.format = formats[i];
        p.texture.width = uint32_t(IOSurfaceGetWidthOfPlane(memory, i));
        p.texture.height = uint32_t(IOSurfaceGetHeightOfPlane(memory, i));
        p.texture.usage = kTexSampled | kTexStorage | kTexColorTarget | kTexCopySrc | kTexCopyDst;
        in.planes.push_back(p);
    }
    in.key = IOSurfaceGetID(memory), in.object = memory, in.bytes = IOSurfaceGetAllocSize(memory);
    in.label = std::move(label);
    detail::SurfaceAnswer a = detail::coreOf(d).importSurface(std::move(in));
    out.surface = std::move(a.surface), out.refused = std::move(a.refused), out.what = std::move(a.what);
    return out;
}

}  // namespace palladion::gpu
