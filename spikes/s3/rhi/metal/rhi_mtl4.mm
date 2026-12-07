// Palladion S3 spike — hand-written Metal 4 backend for rhi.h (MTL4CommandQueue family only; no MTLCommandQueue).
// Written against the macOS 27 SDK headers (Metal.framework/Headers/MTL4*.h) and Apple's Metal 4 articles
// ("Understanding the Metal 4 core API", "Resource synchronization" and its barrier articles).
//
// Where Metal 4 differs from the interface's WebGPU shape, and what this file does about it:
//  * command allocators: an MTL4CommandBuffer is reusable at once, its MTL4CommandAllocator only after the GPU
//    finished the work recorded from it. One allocator per encoder, recycled by SubmitSerial.
//  * completion: there is no completion handler on MTL4CommandBuffer. The queue signals one MTLSharedEvent with
//    the SubmitSerial after each commit; wait() blocks on it. GPU errors arrive through commit feedback.
//  * residency: Metal 4 command buffers retain nothing and make nothing resident. Every resource is added to one
//    MTLResidencySet attached to the queue; destruction is deferred by serial.
//  * binding: a bind group is 8 bytes per binding in one arena buffer (texture/sampler MTLResourceID, or buffer
//    gpuAddress) — exactly the argument-buffer struct both Slang's Metal target and SPIRV-Cross emit for a
//    ParameterBlock / descriptor set. setBindGroup writes that struct's address into slot <group> of an
//    MTL4ArgumentTable; vertex buffers go into slots kVertexSlotBase+. Metal reads an argument table when a draw
//    is encoded, so one table per stage set is rebound freely between draws.
//  * synchronisation: Metal 4 tracks no hazards. Each pass starts with a consumer queue barrier (after every stage
//    of earlier passes, before this pass's stages), which implements "everything a pass wrote is visible to every
//    later pass". Intra-pass barriers on fragment stages do not exist on Apple GPUs, matching the interface rule
//    that a pass never reads what it writes.
//  * pipelines: depth/stencil state, cull mode and winding are encoder state, not pipeline state, and a render
//    pipeline does not name its depth format; they are stored in the RHI pipeline and applied by setPipeline.
//  * compute: threads-per-threadgroup is a dispatch argument, not shader state (ComputePipelineDesc carries it).
//  * blits live on the compute encoder (copies, fills); there is no blit encoder.
//  * external images (enc-mac): a texture over an IOSurface plane is an ordinary MTLAllocation: it joins the residency
//    set and the pass-boundary barriers like any texture, its storage is shared, and Metal 4 command buffers do not retain
//    it (the RHI texture does). Completion callbacks come from an MTLSharedEventListener on the submission event.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "../rhi.h"
#include "sync_mtl4.h"
#include "rhi_mtl4_native.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace rhi {
void printMetal4Manifest(id<MTLDevice>, id<MTL4Compiler>);
namespace {

constexpr NSUInteger kVertexSlotBase = 20;     // argument-table buffer slots 20.. hold vertex buffers; 0..3 hold bind groups
constexpr NSUInteger kTimestampsPerHeap = 256;   // one counter heap per range of 256 indices (frames in flight own one each)
constexpr NSUInteger kTimestampHeaps = Device::kMaxTimestampIndex / kTimestampsPerHeap;
constexpr uint64_t kBindArenaBytes = 4u << 20;
// draws workstream: push constants. Metal 4 encoders have no setBytes; the push block is copied into a shared
// chunk owned by the encoder (recycled by SubmitSerial) and its GPU address goes into argument-table slot
// kPushConstantSlot, which Metal snapshots with the draw. 16-byte alignment: Apple's feature-set tables give a 4-byte
// minimum constant-buffer offset alignment for Apple7+; 16 keeps float4 members naturally aligned.
constexpr uint64_t kPushChunkBytes = 4u << 20;
constexpr uint64_t kPushAlign = 16;
constexpr uint32_t kMaxPushBytes = 4096;   // Apple's setBytes limit, kept as the interface's bound (the ring has none)

MTLPixelFormat toMtl(Format f) {
    switch (f) {
        case Format::R8Unorm: return MTLPixelFormatR8Unorm;
        case Format::RGBA8Unorm: return MTLPixelFormatRGBA8Unorm;
        case Format::RGBA8UnormSrgb: return MTLPixelFormatRGBA8Unorm_sRGB;
        case Format::RGBA8Uint: return MTLPixelFormatRGBA8Uint;
        case Format::R16Uint: return MTLPixelFormatR16Uint;
        case Format::RG16Uint: return MTLPixelFormatRG16Uint;
        case Format::R16Float: return MTLPixelFormatR16Float;
        case Format::RG16Float: return MTLPixelFormatRG16Float;
        case Format::RGBA16Float: return MTLPixelFormatRGBA16Float;
        case Format::R32Uint: return MTLPixelFormatR32Uint;
        case Format::R32Float: return MTLPixelFormatR32Float;
        case Format::RG32Float: return MTLPixelFormatRG32Float;
        case Format::RGBA32Float: return MTLPixelFormatRGBA32Float;
        case Format::Depth32Float: return MTLPixelFormatDepth32Float;
        case Format::BGRA8Unorm: return MTLPixelFormatBGRA8Unorm;
        case Format::RG8Unorm: return MTLPixelFormatRG8Unorm;
        case Format::R16Unorm: return MTLPixelFormatR16Unorm;
        case Format::RG16Unorm: return MTLPixelFormatRG16Unorm;
        default: return MTLPixelFormatInvalid;
    }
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
        default: return MTLCompareFunctionAlways;
    }
}
MTLBlendFactor toMtl(BlendFactor f) {
    switch (f) {
        case BlendFactor::Zero: return MTLBlendFactorZero;
        case BlendFactor::One: return MTLBlendFactorOne;
        case BlendFactor::SrcAlpha: return MTLBlendFactorSourceAlpha;
        case BlendFactor::OneMinusSrcAlpha: return MTLBlendFactorOneMinusSourceAlpha;
        case BlendFactor::DstAlpha: return MTLBlendFactorDestinationAlpha;
        default: return MTLBlendFactorOneMinusDestinationAlpha;
    }
}
MTLBlendOperation toMtl(BlendOp o) { return o == BlendOp::Add ? MTLBlendOperationAdd : o == BlendOp::Min ? MTLBlendOperationMin : MTLBlendOperationMax; }

struct MtlTextureImpl : Texture { id<MTLTexture> tex; uint64_t bytes = 0; mtlsync::State sync; };
struct MtlBufferImpl : Buffer { id<MTLBuffer> buf; mtlsync::State sync; };
struct MtlSamplerImpl : Sampler { id<MTLSamplerState> sampler; };
struct MtlBindGroupLayoutImpl : BindGroupLayout { uint32_t slotCount = 0; std::vector<uint32_t> slotOf; };   // slotOf[binding]: first argument-buffer slot
// res: what the group lets a shader touch (state, written?, visibility), for SyncMode::Derived / Fences.
// Resource tables (BindGroupLayoutEntry::count > 1) are read-only and left out (draws workstream's rule).
struct MtlBindGroupImpl : BindGroup {
    MTLGPUAddress address = 0; uint64_t arenaOffset = 0; uint32_t slotCount = 0;
    struct Res { mtlsync::State* st; bool write; uint32_t visibility; };
    std::vector<Res> res;
};
struct MtlShaderModuleImpl : ShaderModule { id<MTLLibrary> library; NSString* entry; };
struct MtlRenderPipelineImpl : RenderPipeline {
    id<MTLRenderPipelineState> state;
    id<MTLDepthStencilState> depthState;
    MTLCullMode cull = MTLCullModeNone;
    float bias[3] = {0, 0, 0};   // constant, slope, clamp
};
struct MtlComputePipelineImpl : ComputePipeline { id<MTLComputePipelineState> state; MTLSize threads; };

class MtlDeviceImpl;
struct MtlEncoderImpl;
struct MtlPushChunk { id<MTLBuffer> buf; uint8_t* cpu = nullptr; MTLGPUAddress gpu = 0; };

struct MtlRenderPassImpl final : RenderPass {
    MtlEncoderImpl* enc = nullptr;
    id<MTL4RenderCommandEncoder> re;
    id<MTL4ArgumentTable> table;
    MTLGPUAddress indexAddress = 0;
    uint64_t indexLength = 0;
    MTLIndexType indexType = MTLIndexTypeUInt32;
    std::vector<BindGroup*> declared;   // SyncMode != Full
    void checkDeclared(BindGroup* g);
    void setPipeline(RenderPipeline* p) override {
        auto* pi = static_cast<MtlRenderPipelineImpl*>(p);
        [re setRenderPipelineState:pi->state];
        [re setDepthStencilState:pi->depthState];
        [re setCullMode:pi->cull];
        [re setFrontFacingWinding:MTLWindingCounterClockwise];
        [re setDepthBias:pi->bias[0] slopeScale:pi->bias[1] clamp:pi->bias[2]];
    }
    void setBindGroup(uint32_t index, BindGroup* g) override {
        checkDeclared(g);
        [table setAddress:static_cast<MtlBindGroupImpl*>(g)->address atIndex:index];
    }
    void setVertexBuffer(uint32_t slot, Buffer* b, uint64_t offset) override {
        [table setAddress:static_cast<MtlBufferImpl*>(b)->buf.gpuAddress + offset atIndex:kVertexSlotBase + slot];
    }
    void setIndexBuffer(Buffer* b, IndexType t, uint64_t offset) override {
        auto* x = static_cast<MtlBufferImpl*>(b);
        indexAddress = x->buf.gpuAddress + offset;
        indexLength = x->desc.size - offset;
        indexType = t == IndexType::Uint16 ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32;
    }
    void setViewport(float x, float y, float w, float h, float minDepth, float maxDepth) override {
        [re setViewport:(MTLViewport){x, y, w, h, minDepth, maxDepth}];
    }
    void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) override { [re setScissorRect:(MTLScissorRect){x, y, w, h}]; }
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override {
        [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:firstVertex vertexCount:vertexCount instanceCount:instanceCount baseInstance:firstInstance];
    }
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance) override {
        uint64_t stride = indexType == MTLIndexTypeUInt16 ? 2 : 4;
        [re drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                       indexCount:indexCount
                        indexType:indexType
                      indexBuffer:indexAddress + firstIndex * stride
                indexBufferLength:indexLength - firstIndex * stride
                    instanceCount:instanceCount
                       baseVertex:baseVertex
                     baseInstance:firstInstance];
    }
    void setPushConstants(const void* data, uint32_t bytes) override;   // draws workstream
    void end() override;
};

struct MtlComputePassImpl final : ComputePass {
    MtlEncoderImpl* enc = nullptr;
    id<MTL4ComputeCommandEncoder> ce;
    id<MTL4ArgumentTable> table;
    MTLSize threads = {1, 1, 1};
    std::vector<BindGroup*> declared;   // SyncMode != Full
    void checkDeclared(BindGroup* g);
    void setPipeline(ComputePipeline* p) override {
        auto* pi = static_cast<MtlComputePipelineImpl*>(p);
        [ce setComputePipelineState:pi->state];
        threads = pi->threads;
    }
    void setBindGroup(uint32_t index, BindGroup* g) override {
        checkDeclared(g);
        [table setAddress:static_cast<MtlBindGroupImpl*>(g)->address atIndex:index];
    }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override { [ce dispatchThreadgroups:(MTLSize){x, y, z} threadsPerThreadgroup:threads]; }
    void end() override;
};

struct MtlEncoderImpl final : CommandEncoder {
    MtlDeviceImpl* dev = nullptr;
    id<MTL4CommandBuffer> cmd;
    id<MTL4CommandAllocator> allocator;
    MtlRenderPassImpl rp;
    MtlComputePassImpl cp;
    SyncMode sync = SyncMode::Full;
    int queue = 0;   // 0 main, 1 copy, 2 compute (rhi-caps: extra queues)
    mtlsync::Batch batch;
    uint64_t pass = 0;   // SyncMode::Fences: id of the pass being encoded

    // SyncMode != Full: what a pass touches -> barrier or fence waits at its start; fence update at its end.
    static MTLStages stagesOf(uint32_t vis) {
        MTLStages s = 0;
        if (vis & kStageVertex) s |= MTLStageVertex;
        if (vis & kStageFragment) s |= MTLStageFragment;
        if (vis & kStageCompute) s |= MTLStageDispatch;
        return s;
    }
    void useGroups(std::span<BindGroup* const> groups, uint32_t stageMask) {
        for (BindGroup* g : groups)
            for (const auto& r : static_cast<MtlBindGroupImpl*>(g)->res)
                if (MTLStages st = stagesOf(r.visibility & stageMask)) batch.add(r.st, st, r.write);
    }
    void syncBegin(id<MTL4CommandEncoder> enc);
    void syncEnd(id<MTL4CommandEncoder> enc, MTLStages stages);
    std::vector<MtlPushChunk> pushChunks;   // draws workstream: push-constant storage written by this encoder
    uint64_t pushUsed = kPushChunkBytes;
    MTLGPUAddress pushData(const void* data, uint32_t bytes);

    RenderPass* beginRenderPass(const RenderPassDesc& d) override;
    ComputePass* beginComputePass(const char* label) override;
    ComputePass* beginComputePass(const ComputePassDesc& d) override;
    id<MTL4ComputeCommandEncoder> blitEncoder();
    void endBlit(id<MTL4ComputeCommandEncoder> ce) {
        syncEnd(ce, MTLStageBlit);
        [ce endEncoding];
    }
    void copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) override {
        auto* t = static_cast<MtlTextureImpl*>(src);
        batch.add(&t->sync, MTLStageBlit, false);
        batch.add(&static_cast<MtlBufferImpl*>(dst)->sync, MTLStageBlit, true);
        id<MTL4ComputeCommandEncoder> ce = blitEncoder();
        [ce copyFromTexture:t->tex
                sourceSlice:0
                sourceLevel:0
               sourceOrigin:MTLOriginMake(0, 0, 0)
                 sourceSize:MTLSizeMake(t->desc.width, t->desc.height, 1)
                   toBuffer:static_cast<MtlBufferImpl*>(dst)->buf
          destinationOffset:dstOffset
     destinationBytesPerRow:bytesPerRow
   destinationBytesPerImage:uint64_t(bytesPerRow) * t->desc.height];
        endBlit(ce);
    }
    void copyBufferToBuffer(Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size) override {
        batch.add(&static_cast<MtlBufferImpl*>(src)->sync, MTLStageBlit, false);
        batch.add(&static_cast<MtlBufferImpl*>(dst)->sync, MTLStageBlit, true);
        id<MTL4ComputeCommandEncoder> ce = blitEncoder();
        [ce copyFromBuffer:static_cast<MtlBufferImpl*>(src)->buf sourceOffset:srcOffset toBuffer:static_cast<MtlBufferImpl*>(dst)->buf destinationOffset:dstOffset size:size];
        endBlit(ce);
    }
    void clearBuffer(Buffer* buf, uint64_t offset, uint64_t size) override {
        batch.add(&static_cast<MtlBufferImpl*>(buf)->sync, MTLStageBlit, true);
        id<MTL4ComputeCommandEncoder> ce = blitEncoder();
        [ce fillBuffer:static_cast<MtlBufferImpl*>(buf)->buf range:NSMakeRange(offset, size) value:0];
        endBlit(ce);
    }
    void writeTimestamp(uint32_t index) override;
};

// MTLStageTile: a native pass may write device memory from tile kernels (rhi_mtl4_native.h).
constexpr MTLStages kAllWriterStages = MTLStageVertex | MTLStageFragment | MTLStageTile | MTLStageDispatch | MTLStageBlit;

class MtlDeviceImpl final : public Device {
public:
    Caps caps_;
    id<MTLDevice> device;
    id<MTL4CommandQueue> queue;
    id<MTL4Compiler> compiler;
    id<MTLResidencySet> residency;
    bool residencyDirty = false;
    id<MTLSharedEvent> event;
    MTLSharedEventListener* listener = nil;
    id<MTL4CounterHeap> tsHeap;      // == tsHeaps[0]
    id<MTL4CounterHeap> tsHeaps[kTimestampHeaps];
    double tsNsPerTick = 1.0;
    id<MTLBuffer> bindArena;
    uint64_t bindArenaUsed = 0;
    std::vector<std::pair<uint64_t, uint32_t>> freeBindSlots;   // (offset, slotCount) of destroyed bind groups
    id<MTL4ArgumentTable> renderTable, computeTable;
    SubmitSerial lastSerial = 0, completedSerial = 0;
    uint32_t errors = 0;
    MemoryStats stats;
    SyncMode sync = SyncMode::Full;
    std::vector<id<MTLFence>> fences;   // SyncMode::Fences: pass p owns fences[p % size]
    uint64_t passCounter = 0;
    mtlsync::Counters syncCounters;

    struct Busy { id<MTL4CommandAllocator> allocator; SubmitSerial serial; int queue = 0; };
    // rhi-caps: extra queues (1 copy, 2 compute), each a second MTL4CommandQueue with its own shared event; serials
    // are one counter across queues. Cross-queue order comes only from Device::submit's waitFor (event waits).
    struct ExtraQ {
        bool on = false;
        id<MTL4CommandQueue> queue;
        id<MTLSharedEvent> event;
        SubmitSerial last = 0, completed = 0;
        std::deque<SubmitSerial> serials;
    } xq[3];
    SubmitSerial lastMain = 0;
    int queueOf(SubmitSerial s) const {
        for (int q = 1; q < 3; ++q) for (SubmitSerial x : xq[q].serials) if (x == s) return q;
        return 0;
    }
    SubmitSerial completedOf(int q) const { return q ? xq[q].completed : completedSerial; }
    bool doneAll(SubmitSerial s) const {
        if (completedSerial < s && completedSerial < lastMain) return false;
        for (int q = 1; q < 3; ++q) if (xq[q].on && xq[q].completed < s && xq[q].completed < xq[q].last) return false;
        return true;
    }
    std::deque<Busy> busyAllocators;
    std::vector<id<MTL4CommandAllocator>> freeAllocators;
    std::vector<id<MTL4CommandBuffer>> freeCommandBuffers;
    struct Garbage { SubmitSerial serial; id<MTLAllocation> resource; };
    std::deque<Garbage> garbage;
    std::vector<MtlPushChunk> freePushChunks;                       // draws workstream
    std::deque<std::pair<MtlPushChunk, SubmitSerial>> busyPushChunks;
    MtlPushChunk takePushChunk() {
        if (!freePushChunks.empty()) {
            MtlPushChunk c = freePushChunks.back();
            freePushChunks.pop_back();
            return c;
        }
        MtlPushChunk c;
        // Default (cached) CPU mapping: write-combined made recording 100k pushes 1.9x slower on the M1 Max (15.3 vs 8.1 ms).
        c.buf = [device newBufferWithLength:kPushChunkBytes options:MTLResourceStorageModeShared];
        c.buf.label = @"rhi push constants";
        c.cpu = static_cast<uint8_t*>(c.buf.contents);
        c.gpu = c.buf.gpuAddress;
        track(c.buf);
        return c;
    }
    struct Upload { id<MTLBuffer> staging; id<MTLBuffer> dst; uint64_t offset, size; };
    std::vector<Upload> uploads;
    id<MTL4CommandBuffer> uploadCmd;

    explicit MtlDeviceImpl(const DeviceOptions& opt) {
        sync = opt.sync;
        device = MTLCreateSystemDefaultDevice();
        if (!device || ![device supportsFamily:MTLGPUFamilyMetal4]) { fprintf(stderr, "[metal4] this device does not support Metal 4\n"); abort(); }
        NSError* err = nil;
        queue = [device newMTL4CommandQueue];
        compiler = [device newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err];
        if (!queue || !compiler) { fprintf(stderr, "[metal4] queue/compiler creation failed: %s\n", err.localizedDescription.UTF8String); abort(); }
        residency = [device newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
        [queue addResidencySet:residency];
        event = [device newSharedEvent];
        uploadCmd = [device newCommandBuffer];
        if (sync == SyncMode::Fences)
            for (int i = 0; i < 256; ++i) fences.push_back([device newFence]);
        for (int q = 1; q < 3; ++q) {
            if (!(q == 1 ? opt.copyQueue : opt.computeQueue)) continue;
            if (sync == SyncMode::Fences) { fprintf(stderr, "[metal4] extra queues need --sync derived or full (fences are per queue)\n"); abort(); }
            xq[q].on = true;
            xq[q].queue = [device newMTL4CommandQueue];
            [xq[q].queue addResidencySet:residency];
            xq[q].event = [device newSharedEvent];
        }

        MTL4CounterHeapDescriptor* hd = [MTL4CounterHeapDescriptor new];
        hd.type = MTL4CounterHeapTypeTimestamp;
        hd.count = kTimestampsPerHeap;
        for (NSUInteger i = 0; i < kTimestampHeaps; ++i) {
            tsHeaps[i] = [device newCounterHeapWithDescriptor:hd error:&err];
            [tsHeaps[i] invalidateCounterRange:NSMakeRange(0, kTimestampsPerHeap)];
        }
        tsHeap = tsHeaps[0];
        uint64_t freq = [device queryTimestampFrequency];
        tsNsPerTick = freq ? 1e9 / double(freq) : 1.0;

        bindArena = [device newBufferWithLength:kBindArenaBytes options:MTLResourceStorageModeShared];
        bindArena.label = @"rhi bind-group arena";
        [residency addAllocation:bindArena];
        residencyDirty = true;

        MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
        ad.maxBufferBindCount = 31;
        ad.maxTextureBindCount = 0;
        ad.maxSamplerStateBindCount = 0;
        ad.initializeBindings = YES;
        renderTable = [device newArgumentTableWithDescriptor:ad error:&err];
        ad.maxBufferBindCount = kMaxBindGroups;
        computeTable = [device newArgumentTableWithDescriptor:ad error:&err];
        if (!renderTable || !computeTable) { fprintf(stderr, "[metal4] argument table creation failed: %s\n", err.localizedDescription.UTF8String); abort(); }

        caps_.backend = "metal4";
        caps_.adapter = std::string(device.name.UTF8String) + (getenv("MTL_DEBUG_LAYER") ? " +MTL_DEBUG_LAYER" : "") + (getenv("MTL_SHADER_VALIDATION") ? " +MTL_SHADER_VALIDATION" : "");
        caps_.timestamps = tsHeap != nil && opt.timestamps;
        caps_.float32Blend = true;       // Apple GPUs blend 32-bit float targets
        caps_.rg32FloatMsaa = true;
        caps_.maxStorageBufferBindingSize = device.maxBufferLength;
        caps_.maxColorAttachmentBytesPerSample = 0;
        // Native fragment capabilities of the follow-up variants. Apple7 (M1) and Apple8 (M2) are the devices these were
        // verified on (spikes/s3/notes/gen-transp.md); Metal has no sample-granular interlock.
        caps_.postDepthCoverage = [device supportsFamily:MTLGPUFamilyApple7];
        caps_.interlockPixel = device.rasterOrderGroupsSupported;
        caps_.interlockSample = false;
        caps_.subgroupFragment = [device supportsFamily:MTLGPUFamilyApple7];
        caps_.int64Atomics = false;
        caps_.copyQueue = xq[1].on;
        caps_.computeQueue = xq[2].on;
        {   // Multisample counts: the device's own answer for 2/4/8/16; with S3_MTL_MANIFEST containing "create", a 64x64
            // multisampled texture of each forward-target format is also created at 8x (and 4x) to see whether the device accepts it.
            const char* mf = getenv("S3_MTL_MANIFEST");
            caps_.sampleCounts = 1 | ([device supportsTextureSampleCount:4] ? 4 : 0) | ([device supportsTextureSampleCount:8] ? 8 : 0);
            if (mf) {
                fprintf(stderr, "[metal4][manifest] samples supportsTextureSampleCount: 1=%d 2=%d 4=%d 8=%d 16=%d; caps.sampleCounts=0x%x (8x %s)\n", [device supportsTextureSampleCount:1],
                        [device supportsTextureSampleCount:2], [device supportsTextureSampleCount:4], [device supportsTextureSampleCount:8], [device supportsTextureSampleCount:16],
                        caps_.sampleCounts, (caps_.sampleCounts & 8) ? "available" : "absent");
                if ([device supportsTextureSampleCount:8]) {
                    MTLSamplePosition p8[8];
                    [device getDefaultSamplePositions:p8 count:8];
                    fprintf(stderr, "[metal4][manifest] samples default 8x positions:");
                    for (auto& q : p8) fprintf(stderr, " (%.4f,%.4f)", q.x, q.y);
                    fprintf(stderr, "\n");
                }
            }
            if (mf && strstr(mf, "create")) {
                for (uint32_t count : {4u, 8u})
                    for (Format f : {Format::RGBA16Float, Format::RG16Uint, Format::R8Unorm, Format::Depth32Float, Format::RG32Float, Format::R32Uint}) {
                        MTLTextureDescriptor* td = [MTLTextureDescriptor new];
                        td.textureType = MTLTextureType2DMultisample;
                        td.pixelFormat = toMtl(f);
                        td.width = td.height = 64;
                        td.sampleCount = count;
                        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                        td.storageMode = MTLStorageModePrivate;
                        id<MTLTexture> t = nil;
                        NSString* why = @"";
                        @try { t = [device newTextureWithDescriptor:td]; } @catch (NSException* ex) { why = ex.reason; }
                        fprintf(stderr, "[metal4][manifest] samples create %ux %-12s %s %s\n", count, formatInfo(f).name, t ? "created" : "REJECTED", why.UTF8String);
                    }
            }
        }
        caps_.maxPushConstantBytes = kMaxPushBytes;   // draws workstream
        // Apple's feature-set tables: 1M textures per stage from an argument buffer (Apple6+); the bind-group arena
        // (kBindArenaBytes / 8 slots, shared by every bind group) is the tighter bound here.
        caps_.maxBindingArrayCount = device.argumentBuffersSupport == MTLArgumentBuffersTier2 ? uint32_t(kBindArenaBytes / 8 / 2) : 0;
        if (getenv("S3_MTL_MANIFEST")) printMetal4Manifest(device, compiler);   // rhi/metal/manifest_mtl4.mm
        if (getenv("S3_MTL_MANIFEST"))
            fprintf(stderr, "[metal4][manifest] draws: push constants: ring chunks of %llu bytes, slot %u\n", (unsigned long long)kPushChunkBytes, kPushConstantSlot);
    }

    ~MtlDeviceImpl() override {
        wait(lastMain);
        for (int q = 1; q < 3; ++q) if (xq[q].on) wait(xq[q].last);
        if (getenv("S3_SYNC_STATS"))
            fprintf(stderr, "[metal4][sync] mode=%s passes=%llu without-sync=%llu barriers=%llu fence-waits=%llu fence-updates=%llu fallback-barriers=%llu\n",
                    sync == SyncMode::Full ? "full" : sync == SyncMode::Derived ? "derived" : "fences", (unsigned long long)syncCounters.passes,
                    (unsigned long long)syncCounters.passesWithoutSync, (unsigned long long)syncCounters.barriers, (unsigned long long)syncCounters.fenceWaits,
                    (unsigned long long)syncCounters.fenceUpdates, (unsigned long long)syncCounters.fallbackBarriers);
    }

    const Caps& caps() const override { return caps_; }

    void track(id<MTLAllocation> a) {
        [residency addAllocation:a];
        residencyDirty = true;
    }

    Texture* createTexture(const TextureDesc& d) override {
        auto* t = new MtlTextureImpl;
        t->desc = d;
        MTLTextureDescriptor* td = [MTLTextureDescriptor new];
        td.textureType = d.sampleCount > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
        td.pixelFormat = toMtl(d.format);
        td.width = d.width;
        td.height = d.height;
        td.sampleCount = d.sampleCount;
        td.mipmapLevelCount = 1;
        MTLTextureUsage u = 0;
        if (d.usage & kTexRenderAttachment) u |= MTLTextureUsageRenderTarget;
        if (d.usage & (kTexSampled | kTexCopySrc)) u |= MTLTextureUsageShaderRead;
        if (d.usage & kTexStorage) u |= MTLTextureUsageShaderWrite;
        td.usage = u;
        // Uploaded textures are written from the CPU through shared storage; everything else is GPU-private.
        td.storageMode = (d.usage & kTexCopyDst) ? MTLStorageModeShared : MTLStorageModePrivate;
        t->tex = [device newTextureWithDescriptor:td];
        if (!t->tex) { fprintf(stderr, "[metal4] texture '%s' creation failed\n", d.label); abort(); }
        t->tex.label = [NSString stringWithUTF8String:d.label];
        track(t->tex);
        t->bytes = uint64_t(d.width) * d.height * d.sampleCount * formatInfo(d.format).bytesPerTexel;
        stats.textureBytes += t->bytes;
        stats.peakTextureBytes = std::max(stats.peakTextureBytes, stats.textureBytes);
        return t;
    }

    Texture* importTexture(const TextureDesc& d, const ExternalImage& x) override {
        if (!x.handle || d.sampleCount != 1) return nullptr;
        // Metal accepts a texture whose format does not match the plane's layout (a packed 10-bit plane as R16Unorm) and
        // renders garbage without an error, so the layout is checked here: size, and bytes per texel of the plane's
        // element (a compressed plane's element is a block of elementWidth x elementHeight texels).
        IOSurfaceRef s = (IOSurfaceRef)x.handle;
        const size_t planes = IOSurfaceGetPlaneCount(s);
        if (planes ? x.plane >= planes : x.plane != 0) { fprintf(stderr, "[metal4] import of '%s': no plane %u\n", d.label, x.plane); errors++; return nullptr; }
        const size_t pw = planes ? IOSurfaceGetWidthOfPlane(s, x.plane) : IOSurfaceGetWidth(s), ph = planes ? IOSurfaceGetHeightOfPlane(s, x.plane) : IOSurfaceGetHeight(s);
        const size_t bpe = planes ? IOSurfaceGetBytesPerElementOfPlane(s, x.plane) : IOSurfaceGetBytesPerElement(s);
        const size_t ew = planes ? IOSurfaceGetElementWidthOfPlane(s, x.plane) : IOSurfaceGetElementWidth(s);
        const size_t eh = planes ? IOSurfaceGetElementHeightOfPlane(s, x.plane) : IOSurfaceGetElementHeight(s);
        if (pw != d.width || ph != d.height || !ew || !eh || bpe != size_t(formatInfo(d.format).bytesPerTexel) * ew * eh) {
            fprintf(stderr, "[metal4] import of '%s': plane %u is %zux%zu with %zu bytes per %zux%zu element, not %s %ux%u\n", d.label, x.plane, pw, ph, bpe, ew, eh,
                    formatInfo(d.format).name, d.width, d.height);
            errors++;
            return nullptr;
        }
        auto* t = new MtlTextureImpl;
        t->desc = d;
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:toMtl(d.format) width:d.width height:d.height mipmapped:NO];
        MTLTextureUsage u = 0;
        if (d.usage & kTexRenderAttachment) u |= MTLTextureUsageRenderTarget;
        if (d.usage & (kTexSampled | kTexCopySrc)) u |= MTLTextureUsageShaderRead;
        if (d.usage & kTexStorage) u |= MTLTextureUsageShaderWrite;
        td.usage = u;
        td.storageMode = MTLStorageModeShared;   // IOSurface memory is CPU-visible; Apple GPUs render into it directly
        t->tex = [device newTextureWithDescriptor:td iosurface:(IOSurfaceRef)x.handle plane:x.plane];
        if (!t->tex) {
            fprintf(stderr, "[metal4] import of '%s' (plane %u, %s %ux%u) failed\n", d.label, x.plane, formatInfo(d.format).name, d.width, d.height);
            delete t;
            errors++;
            return nullptr;
        }
        t->tex.label = [NSString stringWithUTF8String:d.label];
        track(t->tex);
        t->bytes = 0;   // the memory belongs to the image's owner
        return t;
    }

    Buffer* createBuffer(const BufferDesc& d) override {
        auto* b = new MtlBufferImpl;
        b->desc = d;
        // Unified memory: shared storage serves uploads, GPU use and readback alike.
        b->buf = [device newBufferWithLength:std::max<uint64_t>(d.size, 4) options:MTLResourceStorageModeShared];
        if (!b->buf) { fprintf(stderr, "[metal4] buffer '%s' (%llu bytes) creation failed\n", d.label, (unsigned long long)d.size); abort(); }
        b->buf.label = [NSString stringWithUTF8String:d.label];
        track(b->buf);
        stats.bufferBytes += d.size;
        stats.peakBufferBytes = std::max(stats.peakBufferBytes, stats.bufferBytes);
        return b;
    }

    Sampler* createSampler(const SamplerDesc& d) override {
        auto* s = new MtlSamplerImpl;
        MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
        sd.minFilter = d.minFilter == Filter::Linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        sd.magFilter = d.magFilter == Filter::Linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        sd.sAddressMode = d.addressU == AddressMode::Repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        sd.tAddressMode = d.addressV == AddressMode::Repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        sd.supportArgumentBuffers = YES;   // required for a sampler referenced through its MTLResourceID
        s->sampler = [device newSamplerStateWithDescriptor:sd];
        return s;
    }

    BindGroupLayout* createBindGroupLayout(const BindGroupLayoutDesc& d) override {
        auto* l = new MtlBindGroupLayoutImpl;
        l->entries.assign(d.entries.begin(), d.entries.end());
        // A binding's slot is its field index plus the extra slots of the array bindings before it (Slang lays an
        // array of N resources out as N consecutive 8-byte slots of the argument-buffer struct).
        uint32_t maxBinding = 0;
        for (auto& e : d.entries) maxBinding = std::max(maxBinding, e.binding);
        l->slotOf.assign(maxBinding + 1, 0);
        for (auto& e : d.entries) {
            uint32_t extra = 0;
            for (auto& f : d.entries) if (f.binding < e.binding) extra += f.count - 1;
            l->slotOf[e.binding] = e.binding + extra;
            l->slotCount = std::max(l->slotCount, e.binding + extra + e.count);
        }
        return l;
    }

    BindGroup* createBindGroup(const BindGroupDesc& d) override {
        auto* g = new MtlBindGroupImpl;
        auto* l = static_cast<MtlBindGroupLayoutImpl*>(d.layout);
        g->slotCount = l->slotCount;
        bool reused = false;
        for (size_t i = 0; i < freeBindSlots.size(); ++i) {
            if (freeBindSlots[i].second == l->slotCount) {
                g->arenaOffset = freeBindSlots[i].first;
                freeBindSlots.erase(freeBindSlots.begin() + long(i));
                reused = true;
                break;
            }
        }
        if (!reused) {
            g->arenaOffset = bindArenaUsed;
            bindArenaUsed += uint64_t(l->slotCount) * 8;
            if (bindArenaUsed > kBindArenaBytes) { fprintf(stderr, "[metal4] bind-group arena exhausted\n"); abort(); }
        }
        uint64_t* slots = reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(bindArena.contents) + g->arenaOffset);
        if (l->slotCount > 1 && d.entries.size() < l->slotCount) memset(slots, 0, uint64_t(l->slotCount) * 8);   // partially bound tables
        for (auto& e : d.entries) {
            for (auto& le : l->entries) {
                if (le.binding != e.binding || le.count > 1) continue;
                if (e.buffer) g->res.push_back({&static_cast<MtlBufferImpl*>(e.buffer)->sync, le.type == BindingType::StorageBuffer, le.visibility});
                else if (e.texture) g->res.push_back({&static_cast<MtlTextureImpl*>(e.texture)->sync, le.type == BindingType::StorageTexture, le.visibility});
            }
            uint64_t& slot = slots[l->slotOf[e.binding] + e.arrayElement];
            if (e.buffer) slot = static_cast<MtlBufferImpl*>(e.buffer)->buf.gpuAddress + e.offset;
            else if (e.texture) slot = static_cast<MtlTextureImpl*>(e.texture)->tex.gpuResourceID._impl;
            else slot = static_cast<MtlSamplerImpl*>(e.sampler)->sampler.gpuResourceID._impl;
        }
        g->address = bindArena.gpuAddress + g->arenaOffset;
        return g;
    }

    ShaderModule* createShaderModule(const ShaderModuleDesc& d) override {
        auto* m = new MtlShaderModuleImpl;
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [[NSString alloc] initWithBytes:d.code.data() length:d.code.size() encoding:NSUTF8StringEncoding];
        MTLCompileOptions* co = [MTLCompileOptions new];
        co.mathMode = MTLMathModeSafe;       // no fast-math: results must not depend on reassociation
        co.preserveInvariance = YES;
        ld.options = co;
        ld.name = [NSString stringWithUTF8String:d.label];
        NSError* err = nil;
        m->library = [compiler newLibraryWithDescriptor:ld error:&err];
        if (!m->library) {
            fprintf(stderr, "[metal4] shader '%s' failed to compile:\n%s\n", d.label, err.localizedDescription.UTF8String);
            errors++;
            delete m;
            return nullptr;
        }
        m->entry = [NSString stringWithUTF8String:d.entryPoint];
        return m;
    }

    static MTL4LibraryFunctionDescriptor* fn(ShaderModule* s) {
        auto* m = static_cast<MtlShaderModuleImpl*>(s);
        MTL4LibraryFunctionDescriptor* f = [MTL4LibraryFunctionDescriptor new];
        f.library = m->library;
        f.name = m->entry;
        return f;
    }

    RenderPipeline* createRenderPipeline(const RenderPipelineDesc& d) override {
        auto* p = new MtlRenderPipelineImpl;
        MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
        pd.label = [NSString stringWithUTF8String:d.label];
        pd.vertexFunctionDescriptor = fn(d.vertex);
        pd.fragmentFunctionDescriptor = fn(d.fragment);
        pd.rasterSampleCount = d.sampleCount;
        pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
        if (!d.vertexBuffers.empty()) {
            MTLVertexDescriptor* vd = [MTLVertexDescriptor new];
            for (uint32_t i = 0; i < d.vertexBuffers.size(); ++i) {
                const auto& l = d.vertexBuffers[i];
                vd.layouts[kVertexSlotBase + i].stride = l.stride;
                vd.layouts[kVertexSlotBase + i].stepFunction = l.stepMode == StepMode::Instance ? MTLVertexStepFunctionPerInstance : MTLVertexStepFunctionPerVertex;
                vd.layouts[kVertexSlotBase + i].stepRate = 1;
                for (auto& a : l.attributes) {
                    vd.attributes[a.location].format = a.format == VertexFormat::Float2 ? MTLVertexFormatFloat2 : a.format == VertexFormat::Float3 ? MTLVertexFormatFloat3
                                                     : a.format == VertexFormat::Float4 ? MTLVertexFormatFloat4 : MTLVertexFormatUInt;
                    vd.attributes[a.location].offset = a.offset;
                    vd.attributes[a.location].bufferIndex = kVertexSlotBase + i;
                }
            }
            pd.vertexDescriptor = vd;
        }
        for (uint32_t i = 0; i < d.colorTargets.size(); ++i) {
            const auto& c = d.colorTargets[i];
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
        p->state = [compiler newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&err];
        if (!p->state) {
            fprintf(stderr, "[metal4] render pipeline '%s' rejected: %s\n", d.label, err.localizedDescription.UTF8String);
            delete p;
            return nullptr;
        }
        MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
        if (d.depth.format != Format::Undefined) {
            dd.depthCompareFunction = toMtl(d.depth.compare);
            dd.depthWriteEnabled = d.depth.writeEnabled;
        }
        p->depthState = [device newDepthStencilStateWithDescriptor:dd];
        p->cull = d.cullMode == CullMode::None ? MTLCullModeNone : d.cullMode == CullMode::Back ? MTLCullModeBack : MTLCullModeFront;
        p->bias[0] = d.depth.biasConstant; p->bias[1] = d.depth.biasSlope; p->bias[2] = d.depth.biasClamp;
        return p;
    }

    ComputePipeline* createComputePipeline(const ComputePipelineDesc& d) override {
        auto* p = new MtlComputePipelineImpl;
        MTL4ComputePipelineDescriptor* pd = [MTL4ComputePipelineDescriptor new];
        pd.label = [NSString stringWithUTF8String:d.label];
        pd.computeFunctionDescriptor = fn(d.compute);
        NSError* err = nil;
        p->state = [compiler newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&err];
        if (!p->state) {
            fprintf(stderr, "[metal4] compute pipeline '%s' rejected: %s\n", d.label, err.localizedDescription.UTF8String);
            delete p;
            return nullptr;
        }
        p->threads = MTLSizeMake(d.threadsPerGroup[0], d.threadsPerGroup[1], d.threadsPerGroup[2]);
        return p;
    }

    void destroy(Texture* t) override {
        auto* x = static_cast<MtlTextureImpl*>(t);
        stats.textureBytes -= x->bytes;
        garbage.push_back({lastSerial, x->tex});
        delete x;
    }
    void destroy(Buffer* b) override {
        auto* x = static_cast<MtlBufferImpl*>(b);
        stats.bufferBytes -= x->desc.size;
        garbage.push_back({lastSerial, x->buf});
        delete x;
    }
    void destroy(BindGroup* g) override {
        wait(lastMain);
        for (int q = 1; q < 3; ++q) if (xq[q].on) wait(xq[q].last);
        auto* x = static_cast<MtlBindGroupImpl*>(g);
        freeBindSlots.push_back({x->arenaOffset, x->slotCount});
        delete x;
    }

    void writeBuffer(Buffer* b, uint64_t offset, const void* data, uint64_t size) override {
        auto* x = static_cast<MtlBufferImpl*>(b);
        collect();
        if (completedSerial == lastSerial) {   // nothing in flight: write through shared memory
            memcpy(static_cast<uint8_t*>(x->buf.contents) + offset, data, size);
            return;
        }
        // Something in flight may still read the old contents: stage, and copy on the GPU timeline ahead of the next submit.
        id<MTLBuffer> staging = [device newBufferWithBytes:data length:size options:MTLResourceStorageModeShared];
        track(staging);
        uploads.push_back({staging, x->buf, offset, size});
    }

    void writeTexture(Texture* t, const void* data, uint32_t bytesPerRow) override {
        auto* x = static_cast<MtlTextureImpl*>(t);
        wait(lastSerial);
        [x->tex replaceRegion:MTLRegionMake2D(0, 0, x->desc.width, x->desc.height) mipmapLevel:0 withBytes:data bytesPerRow:bytesPerRow];
    }

    CommandEncoder* beginCommands(QueueKind k) override {
        int q = k == QueueKind::Copy ? 1 : k == QueueKind::Compute ? 2 : 0;
        if (q && !xq[q].on) return nullptr;
        auto* e = static_cast<MtlEncoderImpl*>(beginCommands());
        e->queue = q;
        return e;
    }

    CommandEncoder* beginCommands() override {
        collect();
        auto* e = new MtlEncoderImpl;
        e->dev = this;
        e->sync = sync;
        if (!freeAllocators.empty()) {
            e->allocator = freeAllocators.back();
            freeAllocators.pop_back();
            [e->allocator reset];
        } else {
            e->allocator = [device newCommandAllocator];
        }
        if (!freeCommandBuffers.empty()) {
            e->cmd = freeCommandBuffers.back();
            freeCommandBuffers.pop_back();
        } else {
            e->cmd = [device newCommandBuffer];
        }
        [e->cmd beginCommandBufferWithAllocator:e->allocator];
        return e;
    }

    SubmitSerial submit(CommandEncoder* ce) override { return submit(ce, {}); }
    SubmitSerial submit(CommandEncoder* ce, std::span<const SubmitSerial> waitFor) override {
        auto* e = static_cast<MtlEncoderImpl*>(ce);
        [e->cmd endCommandBuffer];
        if (residencyDirty) {
            [residency commit];
            residencyDirty = false;
        }
        SubmitSerial serial = ++lastSerial;
        id<MTL4CommandQueue> target = e->queue ? xq[e->queue].queue : queue;
        for (SubmitSerial w : waitFor) {
            int q = queueOf(w);
            if (q == e->queue) continue;
            [target waitForEvent:(q ? xq[q].event : event) value:w];
        }
        id<MTL4CommandBuffer> cmds[2];
        NSUInteger count = 0;
        id<MTL4CommandAllocator> uploadAllocator = nil;
        if (!uploads.empty() && e->queue == 0) {   // uploads ride with the next main-queue submission
            uploadAllocator = freeAllocators.empty() ? [device newCommandAllocator] : freeAllocators.back();
            if (!freeAllocators.empty()) { freeAllocators.pop_back(); [uploadAllocator reset]; }
            [uploadCmd beginCommandBufferWithAllocator:uploadAllocator];
            id<MTL4ComputeCommandEncoder> be = [uploadCmd computeCommandEncoder];
            [be barrierAfterQueueStages:kAllWriterStages beforeStages:MTLStageBlit visibilityOptions:MTL4VisibilityOptionDevice];
            for (auto& u : uploads) {
                [be copyFromBuffer:u.staging sourceOffset:0 toBuffer:u.dst destinationOffset:u.offset size:u.size];
                garbage.push_back({serial, u.staging});
            }
            // Derived / Fences: passes declare nothing about uploads, so the uploads are made visible to all later work.
            if (sync != SyncMode::Full) [be barrierAfterStages:MTLStageBlit beforeQueueStages:kAllWriterStages visibilityOptions:MTL4VisibilityOptionDevice];
            [be endEncoding];
            [uploadCmd endCommandBuffer];
            uploads.clear();
            cmds[count++] = uploadCmd;
        }
        cmds[count++] = e->cmd;
        MTL4CommitOptions* opts = [MTL4CommitOptions new];
        uint32_t* errPtr = &errors;
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> fb) {
            if (fb.error) {
                fprintf(stderr, "[metal4][gpu error] %s\n", fb.error.localizedDescription.UTF8String);
                __atomic_add_fetch(errPtr, 1, __ATOMIC_RELAXED);
            }
        }];
        [target commit:cmds count:count options:opts];
        if (e->queue) {
            [target signalEvent:xq[e->queue].event value:serial];
            xq[e->queue].last = serial;
            xq[e->queue].serials.push_back(serial);
        } else {
            [queue signalEvent:event value:serial];
            lastMain = serial;
        }
        busyAllocators.push_back({e->allocator, serial, e->queue});
        if (uploadAllocator) busyAllocators.push_back({uploadAllocator, serial});
        for (auto& c : e->pushChunks) busyPushChunks.push_back({c, serial});
        freeCommandBuffers.push_back(e->cmd);   // a Metal 4 command buffer is reusable as soon as it is committed
        delete e;
        return serial;
    }

    void wait(SubmitSerial s) override {
        if (int q = queueOf(s)) {
            while (![xq[q].event waitUntilSignaledValue:s timeoutMS:60000]) fprintf(stderr, "[metal4] still waiting for submission %llu\n", (unsigned long long)s);
            collect();
            return;
        }
        if (s > lastMain) { collect(); return; }   // an extra queue's serial, already complete (and forgotten)
        if (s > completedSerial) {
            while (![event waitUntilSignaledValue:s timeoutMS:60000]) fprintf(stderr, "[metal4] still waiting for submission %llu\n", (unsigned long long)s);
            completedSerial = std::max<SubmitSerial>(completedSerial, event.signaledValue);
        }
        collect();
    }

    void notifyCompleted(SubmitSerial s, std::function<void()> fn) override {
        if (!listener) listener = [[MTLSharedEventListener alloc] initWithDispatchQueue:dispatch_queue_create("rhi.metal4.completion", DISPATCH_QUEUE_SERIAL)];
        [event notifyListener:listener atValue:s block:^(id<MTLSharedEvent>, uint64_t) { fn(); }];
    }

    void collect() {
        completedSerial = std::max<SubmitSerial>(completedSerial, event.signaledValue);
        for (int q = 1; q < 3; ++q) {
            if (!xq[q].on) continue;
            xq[q].completed = std::max<SubmitSerial>(xq[q].completed, xq[q].event.signaledValue);
            while (!xq[q].serials.empty() && xq[q].serials.front() <= xq[q].completed) xq[q].serials.pop_front();
        }
        while (!busyAllocators.empty() && busyAllocators.front().serial <= completedOf(busyAllocators.front().queue)) {
            freeAllocators.push_back(busyAllocators.front().allocator);
            busyAllocators.pop_front();
        }
        while (!busyPushChunks.empty() && busyPushChunks.front().second <= completedSerial) {
            freePushChunks.push_back(busyPushChunks.front().first);
            busyPushChunks.pop_front();
        }
        while (!garbage.empty() && doneAll(garbage.front().serial)) {
            [residency removeAllocation:garbage.front().resource];
            residencyDirty = true;
            garbage.pop_front();
        }
    }

    const void* mapRead(Buffer* b) override { return static_cast<MtlBufferImpl*>(b)->buf.contents; }
    void unmap(Buffer*) override {}

    bool readTimestamps(std::span<uint64_t> out) override { return readTimestamps(0, out); }
    // A range lies in one heap. The heap is invalidated once read: invalidation is immediate on the CPU timeline
    // and needs the heap idle, which it is once the submissions that wrote it have completed.
    bool readTimestamps(uint32_t first, std::span<uint64_t> out) override {
        if (!tsHeap || first % kTimestampsPerHeap + out.size() > kTimestampsPerHeap || first / kTimestampsPerHeap >= kTimestampHeaps) return false;
        id<MTL4CounterHeap> heap = tsHeaps[first / kTimestampsPerHeap];
        NSData* data = [heap resolveCounterRange:NSMakeRange(first % kTimestampsPerHeap, out.size())];
        [heap invalidateCounterRange:NSMakeRange(0, kTimestampsPerHeap)];
        NSUInteger entry = [device sizeOfCounterHeapEntry:MTL4CounterHeapTypeTimestamp];
        if (!data || data.length < entry * out.size()) return false;
        const uint8_t* bytes = static_cast<const uint8_t*>(data.bytes);
        for (size_t i = 0; i < out.size(); ++i) {
            MTL4TimestampHeapEntry e;
            memcpy(&e, bytes + i * entry, sizeof e);
            out[i] = uint64_t(double(e.timestamp) * tsNsPerTick);
        }
        return true;
    }

    MemoryStats memoryStats() override {
        MemoryStats s = stats;
        s.driverBytes = device.currentAllocatedSize;
        return s;
    }
    uint32_t errorCount() override { return __atomic_load_n(&errors, __ATOMIC_RELAXED); }
};

RenderPass* MtlEncoderImpl::beginRenderPass(const RenderPassDesc& d) {
    MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
    for (size_t i = 0; i < d.color.size(); ++i) {
        const auto& c = d.color[i];
        MTLRenderPassColorAttachmentDescriptor* a = pd.colorAttachments[i];
        a.texture = static_cast<MtlTextureImpl*>(c.texture)->tex;
        a.loadAction = c.load == LoadOp::Clear ? MTLLoadActionClear : c.load == LoadOp::Load ? MTLLoadActionLoad : MTLLoadActionDontCare;
        a.clearColor = MTLClearColorMake(c.clear[0], c.clear[1], c.clear[2], c.clear[3]);
        if (c.resolveTarget) {
            a.resolveTexture = static_cast<MtlTextureImpl*>(c.resolveTarget)->tex;
            a.storeAction = c.store == StoreOp::Store ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionMultisampleResolve;
        } else {
            a.storeAction = c.store == StoreOp::Store ? MTLStoreActionStore : MTLStoreActionDontCare;
        }
    }
    if (d.depth.texture) {
        MTLRenderPassDepthAttachmentDescriptor* a = pd.depthAttachment;
        a.texture = static_cast<MtlTextureImpl*>(d.depth.texture)->tex;
        a.loadAction = d.depth.readOnly ? MTLLoadActionLoad : d.depth.load == LoadOp::Clear ? MTLLoadActionClear : d.depth.load == LoadOp::Load ? MTLLoadActionLoad : MTLLoadActionDontCare;
        a.storeAction = (d.depth.readOnly || d.depth.store == StoreOp::Store) ? MTLStoreActionStore : MTLStoreActionDontCare;
        a.clearDepth = d.depth.clear;
    }
    rp = MtlRenderPassImpl{};
    rp.enc = this;
    rp.re = [cmd renderCommandEncoderWithDescriptor:pd];
    rp.re.label = [NSString stringWithUTF8String:d.label];
    rp.table = dev->renderTable;
    if (sync == SyncMode::Full) {
        // Everything earlier passes wrote must be complete before this pass's stages touch it.
        [rp.re barrierAfterQueueStages:kAllWriterStages beforeStages:MTLStageVertex | MTLStageFragment visibilityOptions:MTL4VisibilityOptionDevice];
    } else {
        // Attachment loads, stores and depth tests are fragment-stage work on Apple GPUs.
        for (const auto& c : d.color) {
            batch.add(&static_cast<MtlTextureImpl*>(c.texture)->sync, MTLStageFragment, true);
            if (c.resolveTarget) batch.add(&static_cast<MtlTextureImpl*>(c.resolveTarget)->sync, MTLStageFragment, true);
        }
        if (d.depth.texture) batch.add(&static_cast<MtlTextureImpl*>(d.depth.texture)->sync, MTLStageFragment, !d.depth.readOnly);
        useGroups(d.bindGroups, kStageVertex | kStageFragment);
        rp.declared.assign(d.bindGroups.begin(), d.bindGroups.end());
        syncBegin(rp.re);
    }
    [rp.re setArgumentTable:rp.table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
    return &rp;
}
MTLGPUAddress MtlEncoderImpl::pushData(const void* data, uint32_t bytes) {
    pushUsed = (pushUsed + kPushAlign - 1) & ~(kPushAlign - 1);
    if (pushUsed + bytes > kPushChunkBytes) {
        pushChunks.push_back(dev->takePushChunk());
        pushUsed = 0;
    }
    const MtlPushChunk& c = pushChunks.back();
    memcpy(c.cpu + pushUsed, data, bytes);
    MTLGPUAddress a = c.gpu + pushUsed;
    pushUsed += bytes;
    return a;
}
void MtlRenderPassImpl::setPushConstants(const void* data, uint32_t bytes) { [table setAddress:enc->pushData(data, bytes) atIndex:kPushConstantSlot]; }
void MtlRenderPassImpl::end() {
    enc->syncEnd(re, MTLStageVertex | MTLStageFragment);
    [re endEncoding];
    re = nil;
}

void MtlEncoderImpl::syncBegin(id<MTL4CommandEncoder> e) {
    if (sync == SyncMode::Derived) batch.emitBarrier(e, dev->syncCounters);
    else if (sync == SyncMode::Fences) {
        pass = ++dev->passCounter;
        batch.emitFences(e, pass, dev->fences, dev->syncCounters);
    }
}
void MtlEncoderImpl::syncEnd(id<MTL4CommandEncoder> e, MTLStages stages) {
    if (sync != SyncMode::Fences) return;
    [e updateFence:dev->fences[pass % dev->fences.size()] afterEncoderStages:stages];
    dev->syncCounters.fenceUpdates++;
}
void MtlRenderPassImpl::checkDeclared(BindGroup* g) {
    if (enc->sync != SyncMode::Full && std::find(declared.begin(), declared.end(), g) == declared.end()) {
        __atomic_add_fetch(&enc->dev->errors, 1, __ATOMIC_RELAXED);
        fprintf(stderr, "[metal4][sync] render pass sets a bind group it did not declare (RenderPassDesc::bindGroups)\n");
    }
}
void MtlComputePassImpl::checkDeclared(BindGroup* g) {
    if (enc->sync != SyncMode::Full && std::find(declared.begin(), declared.end(), g) == declared.end()) {
        __atomic_add_fetch(&enc->dev->errors, 1, __ATOMIC_RELAXED);
        fprintf(stderr, "[metal4][sync] compute pass sets a bind group it did not declare (ComputePassDesc::bindGroups)\n");
    }
}

ComputePass* MtlEncoderImpl::beginComputePass(const char* label) {
    ComputePassDesc d;
    d.label = label;
    return beginComputePass(d);
}
ComputePass* MtlEncoderImpl::beginComputePass(const ComputePassDesc& d) {
    cp = MtlComputePassImpl{};
    cp.enc = this;
    cp.ce = [cmd computeCommandEncoder];
    cp.ce.label = [NSString stringWithUTF8String:d.label];
    cp.table = dev->computeTable;
    if (sync == SyncMode::Full) {
        [cp.ce barrierAfterQueueStages:kAllWriterStages beforeStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionDevice];
    } else {
        useGroups(d.bindGroups, kStageCompute);
        cp.declared.assign(d.bindGroups.begin(), d.bindGroups.end());
        syncBegin(cp.ce);
    }
    [cp.ce setArgumentTable:cp.table];
    return &cp;
}
void MtlComputePassImpl::end() {
    enc->syncEnd(ce, MTLStageDispatch);
    [ce endEncoding];
    ce = nil;
}

// The copy's operands were added to `batch` by the caller.
id<MTL4ComputeCommandEncoder> MtlEncoderImpl::blitEncoder() {
    id<MTL4ComputeCommandEncoder> ce = [cmd computeCommandEncoder];
    if (sync == SyncMode::Full) {
        [ce barrierAfterQueueStages:kAllWriterStages beforeStages:MTLStageBlit visibilityOptions:MTL4VisibilityOptionDevice];
        batch = mtlsync::Batch{};
    } else {
        syncBegin(ce);
    }
    return ce;
}

void MtlEncoderImpl::writeTimestamp(uint32_t index) {
    if (!dev->tsHeap || index >= kTimestampHeaps * kTimestampsPerHeap) return;
    [cmd writeTimestampIntoHeap:dev->tsHeaps[index / kTimestampsPerHeap] atIndex:index % kTimestampsPerHeap];
}

} // namespace

std::unique_ptr<Device> createMetal4Device(const DeviceOptions& opt) { return std::make_unique<MtlDeviceImpl>(opt); }

// ---- the seam for backend-specific passes (rhi_mtl4_native.h) ----------------------------------------------------
namespace mtl4 {
id<MTLDevice> device(Device* d) { return static_cast<MtlDeviceImpl*>(d)->device; }
id<MTL4Compiler> compiler(Device* d) { return static_cast<MtlDeviceImpl*>(d)->compiler; }
void makeResident(Device* d, id<MTLAllocation> a) { static_cast<MtlDeviceImpl*>(d)->track(a); }
void reportError(Device* d, const char* message) {
    fprintf(stderr, "[metal4][native pass] %s\n", message);
    __atomic_add_fetch(&static_cast<MtlDeviceImpl*>(d)->errors, 1, __ATOMIC_RELAXED);
}
id<MTL4CommandBuffer> commandBuffer(CommandEncoder* e) { return static_cast<MtlEncoderImpl*>(e)->cmd; }
MTLStages barrierStages() { return kAllWriterStages; }
id<MTLTexture> texture(Texture* t) { return static_cast<MtlTextureImpl*>(t)->tex; }
id<MTLBuffer> buffer(Buffer* b) { return static_cast<MtlBufferImpl*>(b)->buf; }
MTLGPUAddress bindGroupAddress(BindGroup* g) { return static_cast<MtlBindGroupImpl*>(g)->address; }
id<MTLLibrary> library(ShaderModule* m) { return static_cast<MtlShaderModuleImpl*>(m)->library; }
NSString* entryPoint(ShaderModule* m) { return static_cast<MtlShaderModuleImpl*>(m)->entry; }
NSUInteger vertexBufferSlot(uint32_t slot) { return kVertexSlotBase + slot; }
} // namespace mtl4

} // namespace rhi
