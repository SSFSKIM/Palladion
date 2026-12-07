// battery.resolve's Metal 4 tile variant, through the native seam: the scene's samples live in a memoryless 4x
// attachment, and a tile kernel in the same render pass resolves them from the imageblock into the storage texture,
// writing from the tile stage (S3 F9: the writer stages include MTLStageTile).
#include "variants.h"

#include "palladion/rhi/metal/native.h"

namespace battery {
namespace {

constexpr NSUInteger kTile = 16;  // stated in the pass descriptor (S3 F4: the debug layer checks the dispatch against it)

const char* kTileSource = R"msl(
#include <metal_stdlib>
using namespace metal;
struct Samples {
    float4 c [[color(0)]];
};
// The mean of the four samples' codes, rounded in integers: the shared variant's csResolve.
kernel void tkResolve(imageblock<Samples, imageblock_layout_implicit> blk,
                      ushort2 lid [[thread_position_in_threadgroup]], uint2 gid [[thread_position_in_grid]],
                      texture2d<float, access::write> out [[texture(0)]]) {
    uint4 sum = 0;
    for (ushort s = 0; s < 4; ++s) sum += uint4(round(blk.read(lid, s, imageblock_data_rate::sample).c * 255.0));
    out.write(float4((sum + 2) / 4) / 255.0, gid);
}
)msl";

MTL4LibraryFunctionDescriptor* function(id<MTLLibrary> lib, const char* name) {
    MTL4LibraryFunctionDescriptor* f = [MTL4LibraryFunctionDescriptor new];
    f.library = lib;
    f.name = [NSString stringWithUTF8String:name];
    return f;
}

class TileResolve final : public ResolveVariant {
public:
    TileResolve(Device& d, const ResolveScene& s) : dev_(d), scene_(s) {
        id<MTLDevice> device = metal::device(d);
        id<MTL4Compiler> compiler = metal::compiler(d);
        NSError* err = nil;
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [NSString stringWithUTF8String:kTileSource];
        ld.name = @"battery.resolve.tile";
        id<MTLLibrary> tileLib = [compiler newLibraryWithDescriptor:ld error:&err];
        // The scene's own functions, from the shared module: the samples are the shared variant's.
        MTL4RenderPipelineDescriptor* rd = [MTL4RenderPipelineDescriptor new];
        rd.label = @"battery.resolve.tile scene";
        rd.vertexFunctionDescriptor = function(metal::library(s.module, "vsScene"), "vsScene");
        rd.fragmentFunctionDescriptor = function(metal::library(s.module, "fsScene"), "fsScene");
        rd.rasterSampleCount = 4;
        rd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
        rd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        scene_pso_ = [compiler newRenderPipelineStateWithDescriptor:rd compilerTaskOptions:nil error:&err];
        if (tileLib) {
            MTL4TileRenderPipelineDescriptor* td = [MTL4TileRenderPipelineDescriptor new];
            td.label = @"battery.resolve.tile resolve";
            td.tileFunctionDescriptor = function(tileLib, "tkResolve");
            td.rasterSampleCount = 4;
            td.threadgroupSizeMatchesTileSize = YES;
            td.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            tile_pso_ = [compiler newRenderPipelineStateWithDescriptor:td compilerTaskOptions:nil error:&err];
        }
        MTLTextureDescriptor* md = [MTLTextureDescriptor new];
        md.textureType = MTLTextureType2DMultisample;
        md.pixelFormat = MTLPixelFormatRGBA8Unorm;
        md.width = md.height = kResolveSize;
        md.sampleCount = 4;
        md.usage = MTLTextureUsageRenderTarget;
        md.storageMode = MTLStorageModeMemoryless;  // no allocation: nothing to make resident
        samples_ = [device newTextureWithDescriptor:md];
        MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
        ad.maxBufferBindCount = 1;
        ad.maxTextureBindCount = 1;
        table_ = [device newArgumentTableWithDescriptor:ad error:&err];
        if (!scene_pso_ || !tile_pso_ || !samples_ || !table_)
            metal::reportError(d, err ? err.localizedDescription.UTF8String : "battery.resolve tile: setup failed");
    }
    ~TileResolve() override {
        for (id o : {(id)scene_pso_, (id)tile_pso_, (id)samples_, (id)table_}) metal::releaseLater(dev_, nil, o);
    }
    bool ok() const { return scene_pso_ && tile_pso_ && samples_ && table_; }

    void record(CommandEncoder* enc, BindGroup* sceneGroup, Buffer* uniform) override {
        const NativeUse uses[] = {{nullptr, uniform, Access::Read, kNativeVertex | kNativeFragment},
                                  {nullptr, scene_.tris, Access::Read, kNativeVertex},
                                  {scene_.out, nullptr, Access::Write, kNativeTile}};
        NativePass* np = enc->beginNativePass({uses, "resolve tile"});
        if (!np) return;
        @autoreleasepool {  // the pass's own Metal calls (native.h)
            MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
            pd.colorAttachments[0].texture = samples_;
            pd.colorAttachments[0].loadAction = MTLLoadActionClear;
            pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
            pd.colorAttachments[0].clearColor = MTLClearColorMake(32 / 255.0, 16 / 255.0, 8 / 255.0, 1.0);
            pd.renderTargetWidth = pd.renderTargetHeight = kResolveSize;
            pd.tileWidth = pd.tileHeight = kTile;
            id<MTL4RenderCommandEncoder> re = [metal::commandBuffer(np) renderCommandEncoderWithDescriptor:pd];
            if (!dropNativeBarrier) metal::beginEncoder(np, re);
            [table_ setAddress:metal::bindGroupAddress(sceneGroup) atIndex:0];
            [table_ setTexture:metal::texture(scene_.out).gpuResourceID atIndex:0];
            [re setArgumentTable:table_ atStages:MTLRenderStageVertex | MTLRenderStageFragment | MTLRenderStageTile];
            [re setViewport:(MTLViewport){0, 0, double(kResolveSize), double(kResolveSize), 0, 1}];
            [re setRenderPipelineState:scene_pso_];
            [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:scene_.vertexCount];
            [re setRenderPipelineState:tile_pso_];
            [re dispatchThreadsPerTile:MTLSizeMake(kTile, kTile, 1)];
            [re endEncoding];
        }
        np->end();
    }

private:
    Device& dev_;
    ResolveScene scene_;
    id<MTLRenderPipelineState> scene_pso_, tile_pso_;
    id<MTLTexture> samples_;
    id<MTL4ArgumentTable> table_;
};

const char* kTileWriteSource = R"msl(
#include <metal_stdlib>
using namespace metal;
struct DiffUniforms {
    uint4 p;  // x: seed, z: spin iterations, w: 0
};
// differential.slang's csWrite, from the tile stage: word i of the target, after the spin.
kernel void tkWrite(uint2 gid [[thread_position_in_grid]], constant DiffUniforms& u [[buffer(0)]],
                    device uint* data [[buffer(1)]]) {
    uint acc = u.p.x;
    for (uint i = 0; i < u.p.z; ++i) acc = acc * 1664525u + 1013904223u;
    uint at = gid.y * 128u + gid.x;
    data[at ^ (acc & u.p.w)] = (at * 2654435761u) ^ u.p.x ^ acc;
}
)msl";
constexpr NSUInteger kWriteSide = 128;

class MtlTileWriter final : public TileWriter {
public:
    explicit MtlTileWriter(Device& d) : dev_(d) {
        id<MTLDevice> device = metal::device(d);
        id<MTL4Compiler> compiler = metal::compiler(d);
        NSError* err = nil;
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [NSString stringWithUTF8String:kTileWriteSource];
        ld.name = @"differential.tile";
        id<MTLLibrary> lib = [compiler newLibraryWithDescriptor:ld error:&err];
        if (lib) {
            MTL4TileRenderPipelineDescriptor* td = [MTL4TileRenderPipelineDescriptor new];
            td.label = @"differential tile write";
            td.tileFunctionDescriptor = function(lib, "tkWrite");
            td.rasterSampleCount = 1;
            td.threadgroupSizeMatchesTileSize = YES;
            td.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            pso_ = [compiler newRenderPipelineStateWithDescriptor:td compilerTaskOptions:nil error:&err];
        }
        MTLTextureDescriptor* md = [MTLTextureDescriptor new];
        md.pixelFormat = MTLPixelFormatRGBA8Unorm;
        md.width = md.height = kWriteSide;
        md.usage = MTLTextureUsageRenderTarget;
        md.storageMode = MTLStorageModeMemoryless;
        attachment_ = [device newTextureWithDescriptor:md];
        MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
        ad.maxBufferBindCount = 2;
        table_ = [device newArgumentTableWithDescriptor:ad error:&err];
        if (!pso_ || !attachment_ || !table_)
            metal::reportError(d, err ? err.localizedDescription.UTF8String : "differential tile write: setup failed");
    }
    ~MtlTileWriter() override {
        for (id o : {(id)pso_, (id)attachment_, (id)table_}) metal::releaseLater(dev_, nil, o);
    }
    bool ok() const { return pso_ && attachment_ && table_; }

    bool record(CommandEncoder* enc, Buffer* uniforms, Buffer* target, bool runs) override {
        const NativeUse uses[] = {{nullptr, uniforms, Access::Read, kNativeTile},
                                  {nullptr, target, Access::Write, kNativeTile}};
        NativePass* np = enc->beginNativePass({uses, "differential tile write"});
        if (!np) return false;
        MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
        pd.colorAttachments[0].texture = attachment_;
        pd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
        pd.renderTargetWidth = pd.renderTargetHeight = kWriteSide;
        pd.tileWidth = pd.tileHeight = kTile;
        id<MTL4RenderCommandEncoder> re = [metal::commandBuffer(np) renderCommandEncoderWithDescriptor:pd];
        metal::beginEncoder(np, re);
        [table_ setAddress:metal::buffer(uniforms).gpuAddress atIndex:0];
        [table_ setAddress:metal::buffer(target).gpuAddress atIndex:1];
        [re setArgumentTable:table_ atStages:MTLRenderStageTile];
        if (runs) {
            [re setRenderPipelineState:pso_];
            [re dispatchThreadsPerTile:MTLSizeMake(kTile, kTile, 1)];
        }
        [re endEncoding];
        np->end();
        return true;
    }

private:
    Device& dev_;
    id<MTLRenderPipelineState> pso_;
    id<MTLTexture> attachment_;
    id<MTL4ArgumentTable> table_;
};

}  // namespace

std::unique_ptr<TileWriter> makeTileWriter(Device& d) {
    if (d.caps().backend != Backend::Metal || !d.caps().tileMemory) return nullptr;
    auto w = std::make_unique<MtlTileWriter>(d);
    if (!w->ok()) return nullptr;
    return w;
}

std::unique_ptr<ResolveVariant> makeTileResolve(Device& d, const ResolveScene& s) {
    if (d.caps().backend != Backend::Metal || !d.caps().tileMemory) return nullptr;
    @autoreleasepool {  // the variant's own Metal calls (native.h)
        auto v = std::make_unique<TileResolve>(d, s);
        if (!v->ok()) return nullptr;
        return v;
    }
}

bool nativeCopyWithinMetal(CommandEncoder* enc, Buffer* b, uint64_t src, uint64_t dst, uint64_t size) {
    const NativeUse uses[] = {{nullptr, b, Access::Write, kNativeCopy}};
    NativePass* np = enc->beginNativePass({uses, "native copy within a buffer"});
    if (!np) return false;
    @autoreleasepool {  // the pass's own Metal calls (native.h)
        id<MTL4ComputeCommandEncoder> ce = [metal::commandBuffer(np) computeCommandEncoder];
        metal::beginEncoder(np, ce);
        [ce copyFromBuffer:metal::buffer(b) sourceOffset:src toBuffer:metal::buffer(b) destinationOffset:dst size:size];
        [ce endEncoding];
    }
    np->end();
    return true;
}

}  // namespace battery
