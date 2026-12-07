// Palladion S3 follow-up, workstream apple-tile: capability and semantics probe for tile-memory passes on Apple
// GPUs through the Metal 4 API only (MTL4CommandQueue, MTL4Compiler, MTL4RenderPassDescriptor,
// MTL4TileRenderPipelineDescriptor). Standalone on purpose, so it also builds on a machine without cmake:
//   clang++ -std=c++20 -fobjc-arc -O1 tile_probe.mm -framework Metal -framework Foundation -o tile_probe
//
//   tile_probe facts                         device limits as the API reports them
//   tile_probe implicit <attachments> <samples> [tile]   N RGBA32Uint colour attachments (16 B per sample each), memoryless, read and
//                                            written by a fragment function through [[color(n), raster_order_group(0)]] and read per
//                                            sample by a tile kernel; reports the tile size and whether every word survived
//   tile_probe explicit <bytes> <samples> [tile] [attachments]   the same with an explicit imageblock of that many bytes per sample,
//                                            optionally beside that many implicit attachments (tile = width * 100 + height, 0 = default)
//   tile_probe depthkill <samples>           do the colour outputs and tile writes of a fragment that writes its own depth and then
//                                            fails the depth test reach tile memory?
//   tile_probe rate <samples>                how often a fragment function runs per pixel, by variant (see the table it prints)
//   tile_probe numcolors <samples>           get_num_colors() after pixel-rate and after sample-rate writes
//   tile_probe halfround                     float -> half: attachment store against a cast in the shader and the CPU's two rounding modes
//   tile_probe hoist                         is sample-independent work run once per pixel or once per sample? (timed: run it alone)
// Every subcommand is its own process, so a debug-layer assertion (MTL_DEBUG_LAYER=1) ends one experiment only.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr uint32_t W = 256, H = 128;

struct Ctx {
    id<MTLDevice> dev;
    id<MTL4CommandQueue> queue;
    id<MTL4Compiler> compiler;
    id<MTLResidencySet> residency;
    id<MTLSharedEvent> event;
    id<MTL4CommandAllocator> allocator;
    id<MTL4CommandBuffer> cmd;
    id<MTL4ArgumentTable> table;
    uint64_t serial = 0;
    __block uint32_t gpuErrors = 0;

    Ctx() {
        dev = MTLCreateSystemDefaultDevice();
        if (!dev || ![dev supportsFamily:MTLGPUFamilyMetal4]) { fprintf(stderr, "no Metal 4 device\n"); exit(2); }
        NSError* err = nil;
        queue = [dev newMTL4CommandQueue];
        compiler = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err];
        residency = [dev newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
        [queue addResidencySet:residency];
        event = [dev newSharedEvent];
        allocator = [dev newCommandAllocator];
        cmd = [dev newCommandBuffer];
        MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
        ad.maxBufferBindCount = 8;
        ad.maxTextureBindCount = 8;
        ad.initializeBindings = YES;
        table = [dev newArgumentTableWithDescriptor:ad error:&err];
        if (!queue || !compiler || !table) { fprintf(stderr, "setup failed: %s\n", err.localizedDescription.UTF8String); exit(2); }
    }
    id<MTLLibrary> library(const std::string& src) {
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [NSString stringWithUTF8String:src.c_str()];
        MTLCompileOptions* co = [MTLCompileOptions new];
        co.mathMode = MTLMathModeSafe;
        ld.options = co;
        NSError* err = nil;
        id<MTLLibrary> lib = [compiler newLibraryWithDescriptor:ld error:&err];
        if (!lib) { printf("RESULT compile-error: %s\n", err.localizedDescription.UTF8String); exit(1); }
        return lib;
    }
    static MTL4LibraryFunctionDescriptor* fn(id<MTLLibrary> lib, const char* name) {
        MTL4LibraryFunctionDescriptor* f = [MTL4LibraryFunctionDescriptor new];
        f.library = lib;
        f.name = [NSString stringWithUTF8String:name];
        return f;
    }
    id<MTLTexture> texture(MTLPixelFormat f, uint32_t samples, MTLStorageMode mode, MTLTextureUsage usage, uint32_t w = W, uint32_t h = H) {
        MTLTextureDescriptor* td = [MTLTextureDescriptor new];
        td.textureType = samples > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
        td.pixelFormat = f;
        td.width = w;
        td.height = h;
        td.sampleCount = samples;
        td.usage = usage;
        td.storageMode = mode;
        id<MTLTexture> t = [dev newTextureWithDescriptor:td];
        if (!t) { printf("RESULT texture-creation-failed format=%lu samples=%u mode=%lu\n", (unsigned long)f, samples, (unsigned long)mode); exit(1); }
        if (mode != MTLStorageModeMemoryless) [residency addAllocation:t];
        return t;
    }
    id<MTLBuffer> buffer(uint64_t size) {
        id<MTLBuffer> b = [dev newBufferWithLength:size options:MTLResourceStorageModeShared];
        memset(b.contents, 0, size);
        [residency addAllocation:b];
        return b;
    }
    void begin() {
        [residency commit];
        [allocator reset];
        [cmd beginCommandBufferWithAllocator:allocator];
    }
    double lastMs = 0;   // wall clock from commit to completion of the last submission
    void end() {
        [cmd endCommandBuffer];
        MTL4CommitOptions* opts = [MTL4CommitOptions new];
        uint32_t* errs = &gpuErrors;
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> fb) {
            if (fb.error) { fprintf(stderr, "[gpu error] %s\n", fb.error.localizedDescription.UTF8String); __atomic_add_fetch(errs, 1, __ATOMIC_RELAXED); }
        }];
        id<MTL4CommandBuffer> cmds[1] = {cmd};
        const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
        [queue commit:cmds count:1 options:opts];
        [queue signalEvent:event value:++serial];
        while (![event waitUntilSignaledValue:serial timeoutMS:20000]) fprintf(stderr, "waiting...\n");
        lastMs = (CFAbsoluteTimeGetCurrent() - t0) * 1e3;
        usleep(20000);   // feedback handlers run on their own queue
    }
};

const char* kCommon = R"msl(
#include <metal_stdlib>
#include <metal_imageblocks>
using namespace metal;
struct VOut { float4 pos [[position]]; };
// Vertices of every probe draw live in one buffer: 0..2 a triangle covering the target, 3..5 its left half
// (the edge x = W/2 + 0.5 px splits the four samples of one pixel column), 6..8 a diagonal half.
[[vertex]] VOut vsTri(uint vid [[vertex_id]], const device float4* verts [[buffer(0)]]) { VOut o; o.pos = verts[vid]; return o; }
)msl";

std::string implicitStructs(int n, bool rog) {
    std::string s = "struct FbIn {";
    for (int i = 0; i < n; ++i) s += " uint4 c" + std::to_string(i) + " [[color(" + std::to_string(i) + ")" + (rog ? ", raster_order_group(0)" : "") + "]];";
    s += " };\nstruct FbOut {";
    for (int i = 0; i < n; ++i) s += " uint4 c" + std::to_string(i) + " [[color(" + std::to_string(i) + ")]];";
    s += " };\nstruct FbBlk {";
    for (int i = 0; i < n; ++i) s += " uint4 c" + std::to_string(i) + " [[color(" + std::to_string(i) + ")]];";
    s += " };\n";
    return s;
}

struct Pass {
    Ctx& c;
    MTL4RenderPassDescriptor* pd;
    id<MTL4RenderCommandEncoder> re;
    id<MTLBuffer> verts;
    Pass(Ctx& ctx) : c(ctx) {
        pd = [MTL4RenderPassDescriptor new];
        verts = c.buffer(16 * 9);
        float* v = static_cast<float*>(verts.contents);
        const float mid = (float(W / 2) + 0.5f) / float(W) * 2.0f - 1.0f;
        const float tri[9][4] = {{-1, -1, 0.5f, 1}, {3, -1, 0.5f, 1}, {-1, 3, 0.5f, 1},        // whole target
                                 {-1, -1, 0.5f, 1}, {mid, -1, 0.5f, 1}, {-1, 1e4f, 0.5f, 1},   // left of x = W/2 + 0.5 (nearly vertical edge)
                                 {-1, -1, 0.5f, 1}, {1, -1, 0.5f, 1}, {-1, 1, 0.5f, 1}};       // below the diagonal
        memcpy(v, tri, sizeof tri);
        // the "left half" triangle's slanted edge is replaced by an exact vertical one: a quad would need two triangles, so
        // the probe only relies on rows near the top, where the edge is within 1e-4 px of x = W/2 + 0.5
    }
    uint32_t defaultTileW = 0, defaultTileH = 0;   // what Metal chose when the descriptor left the tile size at 0
    void begin() {
        c.begin();
        re = [c.cmd renderCommandEncoderWithDescriptor:pd];
        if (pd.tileWidth == 0) {
            // The debug layer validates dispatchThreadsPerTile against the descriptor's tile size, not the encoder's: a
            // descriptor that leaves it at 0 cannot dispatch a threadgroupSizeMatchesTileSize pipeline. Ask, then state it.
            defaultTileW = uint32_t(re.tileWidth);
            defaultTileH = uint32_t(re.tileHeight);
            [re endEncoding];
            pd.tileWidth = defaultTileW;
            pd.tileHeight = defaultTileH;
            re = [c.cmd renderCommandEncoderWithDescriptor:pd];
        }
        [re setArgumentTable:c.table atStages:MTLRenderStageVertex | MTLRenderStageFragment | MTLRenderStageTile];
        [c.table setAddress:verts.gpuAddress atIndex:0];
        [re setViewport:(MTLViewport){0, 0, double(W), double(H), 0, 1}];
    }
    void draw(id<MTLRenderPipelineState> p, uint32_t firstVertex) {
        [re setRenderPipelineState:p];
        [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:firstVertex vertexCount:3 instanceCount:1 baseInstance:0];
    }
    void dispatch(id<MTLRenderPipelineState> tile) {
        [re setRenderPipelineState:tile];
        [re dispatchThreadsPerTile:MTLSizeMake(re.tileWidth, re.tileHeight, 1)];
    }
    void end() {
        [re endEncoding];
        c.end();
    }
};

id<MTLRenderPipelineState> renderPipeline(Ctx& c, id<MTLLibrary> lib, const char* fs, const std::vector<MTLPixelFormat>& formats, uint32_t samples, const char* what) {
    MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
    pd.vertexFunctionDescriptor = Ctx::fn(lib, "vsTri");
    pd.fragmentFunctionDescriptor = Ctx::fn(lib, fs);
    pd.rasterSampleCount = samples;
    pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
    for (size_t i = 0; i < formats.size(); ++i) pd.colorAttachments[i].pixelFormat = formats[i];
    NSError* err = nil;
    id<MTLRenderPipelineState> p = [c.compiler newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&err];
    if (!p) { printf("RESULT %s render-pipeline-rejected: %s\n", what, err.localizedDescription.UTF8String); exit(1); }
    return p;
}
id<MTLRenderPipelineState> tilePipeline(Ctx& c, id<MTLLibrary> lib, const char* kernel, const std::vector<MTLPixelFormat>& formats, uint32_t samples, const char* what) {
    MTL4TileRenderPipelineDescriptor* pd = [MTL4TileRenderPipelineDescriptor new];
    pd.tileFunctionDescriptor = Ctx::fn(lib, kernel);
    pd.rasterSampleCount = samples;
    pd.threadgroupSizeMatchesTileSize = YES;
    for (size_t i = 0; i < formats.size(); ++i) pd.colorAttachments[i].pixelFormat = formats[i];
    NSError* err = nil;
    id<MTLRenderPipelineState> p = [c.compiler newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&err];
    if (!p) { printf("RESULT %s tile-pipeline-rejected: %s\n", what, err.localizedDescription.UTF8String); exit(1); }
    return p;
}

std::vector<uint32_t> readR32(id<MTLTexture> t) {
    std::vector<uint32_t> px(size_t(W) * H);
    [t getBytes:px.data() bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
    return px;
}

int facts(Ctx& c) {
    id<MTLDevice> d = c.dev;
    printf("device=\"%s\" apple7=%d apple8=%d apple9=%d apple10=%d metal4=%d\n", d.name.UTF8String, [d supportsFamily:MTLGPUFamilyApple7], [d supportsFamily:MTLGPUFamilyApple8],
           [d supportsFamily:MTLGPUFamilyApple9], [d supportsFamily:MTLGPUFamilyApple10], [d supportsFamily:MTLGPUFamilyMetal4]);
    printf("rasterOrderGroupsSupported=%d programmableSamplePositionsSupported=%d maxThreadgroupMemoryLength=%lu maxBufferLength=%llu hasUnifiedMemory=%d\n",
           d.areRasterOrderGroupsSupported, d.areProgrammableSamplePositionsSupported, (unsigned long)d.maxThreadgroupMemoryLength, (unsigned long long)d.maxBufferLength, d.hasUnifiedMemory);
    printf("supportsTextureSampleCount 2=%d 4=%d 8=%d; recommendedMaxWorkingSetSize=%llu MiB\n", [d supportsTextureSampleCount:2], [d supportsTextureSampleCount:4], [d supportsTextureSampleCount:8],
           (unsigned long long)(d.recommendedMaxWorkingSetSize >> 20));
    NSOperatingSystemVersion v = NSProcessInfo.processInfo.operatingSystemVersion;
    printf("os=%ld.%ld.%ld\n", (long)v.majorVersion, (long)v.minorVersion, (long)v.patchVersion);
    return 0;
}

// N RGBA32Uint attachments. Draw 1 covers every pixel and adds (sample + 1) * (word + 1) to every word, draw 2 does it again.
// The kernel reads every word of every sample and writes, per pixel, the number of words that hold the expected value.
int implicit(Ctx& c, int n, uint32_t samples, uint32_t tile, bool explicitLayout, int bytes) {
    std::string src = kCommon;
    std::vector<MTLPixelFormat> formats;
    int words = 0;
    if (!explicitLayout) {
        words = n * 4;
        src += implicitStructs(n, true);
        src += "[[fragment]] FbOut fsAdd(FbIn fb, uint sid [[sample_id]]) { FbOut o; uint k = sid + 1;\n";
        for (int i = 0; i < n; ++i) src += "  o.c" + std::to_string(i) + " = fb.c" + std::to_string(i) + " + k * uint4(" + std::to_string(i * 4 + 1) + "," + std::to_string(i * 4 + 2) + "," + std::to_string(i * 4 + 3) + "," + std::to_string(i * 4 + 4) + ");\n";
        src += "  return o; }\n";
        src += "kernel void tkCheck(imageblock<FbBlk, imageblock_layout_implicit> blk, ushort2 lid [[thread_position_in_threadgroup]], ushort2 gid [[thread_position_in_grid]],\n"
               "                   texture2d<uint, access::write> dst [[texture(0)]], texture2d<uint, access::write> info [[texture(1)]]) {\n"
               "  uint good = 0; uint ns = blk.get_num_samples();\n"
               "  for (uint s = 0; s < ns; ++s) { FbBlk f = blk.read(lid, s, imageblock_data_rate::sample); uint k = 2 * (s + 1);\n";
        for (int i = 0; i < n; ++i) src += "    { uint4 e = k * uint4(" + std::to_string(i * 4 + 1) + "," + std::to_string(i * 4 + 2) + "," + std::to_string(i * 4 + 3) + "," + std::to_string(i * 4 + 4) + "); good += uint(f.c" + std::to_string(i) + ".x == e.x) + uint(f.c" + std::to_string(i) + ".y == e.y) + uint(f.c" + std::to_string(i) + ".z == e.z) + uint(f.c" + std::to_string(i) + ".w == e.w); }\n";
        src += "  }\n  dst.write(uint4(good), uint2(gid));\n"
               "  info.write(uint4(uint(blk.get_width()) | (uint(blk.get_height()) << 8) | (ns << 16) | (uint(blk.get_num_colors(lid)) << 24)), uint2(gid)); }\n";
        formats.assign(size_t(n), MTLPixelFormatRGBA32Uint);
    } else {
        // Explicit layout of `bytes` per sample, optionally beside n implicit RGBA32Uint attachments (separate storage).
        words = bytes / 4;
        const std::string nw = std::to_string(words);
        src += "struct IB { uint w [[raster_order_group(0)]][" + nw + "]; };\n";
        src += implicitStructs(n, true);
        std::string fbArg = n ? ", FbIn fb" : "", fbAdd, fbChk;
        for (int i = 0; i < n; ++i) {
            const std::string ci = "c" + std::to_string(i), e = "uint4(" + std::to_string(i * 4 + 1) + "," + std::to_string(i * 4 + 2) + "," + std::to_string(i * 4 + 3) + "," + std::to_string(i * 4 + 4) + ")";
            fbAdd += " o." + ci + " = fb." + ci + " + k * " + e + ";";
            fbChk += " { uint4 e = 2 * (s + 1) * " + e + "; uint4 v = f." + ci + "; good += uint(v.x == e.x) + uint(v.y == e.y) + uint(v.z == e.z) + uint(v.w == e.w); }";
        }
        src += "struct IBOut { IB ib [[imageblock_data]];";
        for (int i = 0; i < n; ++i) src += " uint4 c" + std::to_string(i) + " [[color(" + std::to_string(i) + ")]];";
        src += " };\n";
        src += "[[fragment]] IBOut fsAdd(IB ib [[imageblock_data]], uint sid [[sample_id]]" + fbArg + ") { IBOut o; uint k = sid + 1; for (uint i = 0; i < " + nw + "; ++i) o.ib.w[i] = ib.w[i] + k * (i + 1);" + fbAdd + " return o; }\n";
        src += "kernel void tkClear(imageblock<IB, imageblock_layout_explicit> blk, ushort2 lid [[thread_position_in_threadgroup]]) {\n"
               "  uint ns = blk.get_num_samples(); for (uint s = 0; s < ns; ++s) { threadgroup_imageblock IB* p = blk.data(lid, s, imageblock_data_rate::sample); for (uint i = 0; i < " + nw + "; ++i) p->w[i] = 0; } }\n";
        src += std::string("kernel void tkCheck(imageblock<IB, imageblock_layout_explicit> blk,") + (n ? " imageblock<FbBlk, imageblock_layout_implicit> fbk," : "") +
               " ushort2 lid [[thread_position_in_threadgroup]], ushort2 gid [[thread_position_in_grid]],\n"
               "                   texture2d<uint, access::write> dst [[texture(0)]], texture2d<uint, access::write> info [[texture(1)]]) {\n"
               "  uint good = 0; uint ns = blk.get_num_samples();\n"
               "  for (uint s = 0; s < ns; ++s) { threadgroup_imageblock IB* p = blk.data(lid, s, imageblock_data_rate::sample); for (uint i = 0; i < " + nw + "; ++i) good += uint(p->w[i] == 2 * (s + 1) * (i + 1));\n" +
               (n ? "    FbBlk f = fbk.read(lid, s, imageblock_data_rate::sample);" + fbChk + "\n" : "") +
               "  }\n  dst.write(uint4(good), uint2(gid));\n"
               "  info.write(uint4(uint(blk.get_width()) | (uint(blk.get_height()) << 8) | (ns << 16) | (uint(blk.get_num_colors(lid)) << 24)), uint2(gid)); }\n";
        formats.assign(size_t(n), MTLPixelFormatRGBA32Uint);
        words += n * 4;
    }
    id<MTLLibrary> lib = c.library(src);
    id<MTLRenderPipelineState> pAdd = renderPipeline(c, lib, "fsAdd", formats, samples, "fsAdd");
    id<MTLRenderPipelineState> pCheck = tilePipeline(c, lib, "tkCheck", formats, samples, "tkCheck");
    id<MTLRenderPipelineState> pClear = explicitLayout ? tilePipeline(c, lib, "tkClear", formats, samples, "tkClear") : nil;
    printf("pipeline imageblockSampleLength: fragment=%lu tile=%lu; imageblockMemoryLength(16x16)=%lu (32x16)=%lu (32x32)=%lu\n", (unsigned long)pAdd.imageblockSampleLength,
           (unsigned long)pCheck.imageblockSampleLength, (unsigned long)[pCheck imageblockMemoryLengthForDimensions:MTLSizeMake(16, 16, 1)],
           (unsigned long)[pCheck imageblockMemoryLengthForDimensions:MTLSizeMake(32, 16, 1)], (unsigned long)[pCheck imageblockMemoryLengthForDimensions:MTLSizeMake(32, 32, 1)]);

    Pass p(c);
    id<MTLTexture> dst = c.texture(MTLPixelFormatR32Uint, 1, MTLStorageModeShared, MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead);
    id<MTLTexture> info = c.texture(MTLPixelFormatR32Uint, 1, MTLStorageModeShared, MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead);
    for (size_t i = 0; i < formats.size(); ++i) {
        p.pd.colorAttachments[i].texture = c.texture(formats[i], samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget);
        p.pd.colorAttachments[i].loadAction = MTLLoadActionClear;
        p.pd.colorAttachments[i].clearColor = MTLClearColorMake(0, 0, 0, 0);
        p.pd.colorAttachments[i].storeAction = MTLStoreActionDontCare;
    }
    if (explicitLayout) {
        p.pd.imageblockSampleLength = pCheck.imageblockSampleLength;
        if (formats.empty()) {
            p.pd.defaultRasterSampleCount = samples;
            p.pd.renderTargetWidth = W;
            p.pd.renderTargetHeight = H;
        }
    }
    if (tile) { p.pd.tileWidth = tile / 100; p.pd.tileHeight = tile % 100; }   // tile argument = width * 100 + height
    p.begin();
    [c.table setTexture:dst.gpuResourceID atIndex:0];
    [c.table setTexture:info.gpuResourceID atIndex:1];
    const uint32_t tw = uint32_t(p.re.tileWidth), th = uint32_t(p.re.tileHeight);
    if (pClear) p.dispatch(pClear);
    p.draw(pAdd, 0);
    p.draw(pAdd, 0);
    p.dispatch(pCheck);
    p.end();
    auto good = readR32(dst), inf = readR32(info);
    uint64_t full = 0;
    for (uint32_t g : good) full += g == uint32_t(words) * samples;
    printf("RESULT %s words/sample=%d (%d B) samples=%u tile=%ux%u (default %ux%u) imageblock=%ux%u samples=%u numColors=%u | pixels with every word intact: %llu of %u | gpuErrors=%u\n",
           explicitLayout ? "explicit" : "implicit", words, words * 4, samples, tw, th, p.defaultTileW, p.defaultTileH, inf[0] & 255, (inf[0] >> 8) & 255, (inf[0] >> 16) & 255, inf[0] >> 24, (unsigned long long)full, W * H, c.gpuErrors);
    return full == uint64_t(W) * H && c.gpuErrors == 0 ? 0 : 1;
}

// The depth attachment is cleared to 0.5 and tested GreaterEqual without writes. The fragment writes its own depth: 0.25 on the
// left half (fails), 0.75 on the right half (passes). It adds 1 to a colour attachment through framebuffer fetch and to a device
// counter. If outputs of a fragment that fails the late depth test are dropped, the left half stays 0.
int depthKill(Ctx& c, uint32_t samples) {
    std::string src = kCommon;
    src += R"msl(
struct FbIn { uint4 c0 [[color(0), raster_order_group(0)]]; };
struct FbOut { uint4 c0 [[color(0)]]; float depth [[depth(any)]]; };
struct FbBlk { uint4 c0 [[color(0)]]; };
[[fragment]] FbOut fsDepth(FbIn fb, float4 pos [[position]], uint sid [[sample_id]], device atomic_uint* counter [[buffer(1)]]) {
    FbOut o; o.c0 = fb.c0 + uint4(1, sid + 1, 0, 0); o.depth = pos.x < 128.0 ? 0.25 : 0.75;
    atomic_fetch_add_explicit(counter, 1, memory_order_relaxed);
    return o; }
kernel void tkOut(imageblock<FbBlk, imageblock_layout_implicit> blk, ushort2 lid [[thread_position_in_threadgroup]], ushort2 gid [[thread_position_in_grid]],
                  texture2d<uint, access::write> dst [[texture(0)]]) {
    uint sum = 0; uint ns = blk.get_num_samples();
    for (uint s = 0; s < ns; ++s) sum += blk.read(lid, s, imageblock_data_rate::sample).c0.x;
    dst.write(uint4(sum), uint2(gid)); }
)msl";
    id<MTLLibrary> lib = c.library(src);
    std::vector<MTLPixelFormat> formats{MTLPixelFormatRGBA32Uint};
    MTL4RenderPipelineDescriptor* rpd = [MTL4RenderPipelineDescriptor new];
    id<MTLRenderPipelineState> pDepth = renderPipeline(c, lib, "fsDepth", formats, samples, "fsDepth");
    id<MTLRenderPipelineState> pOut = tilePipeline(c, lib, "tkOut", formats, samples, "tkOut");
    (void)rpd;
    Pass p(c);
    id<MTLTexture> dst = c.texture(MTLPixelFormatR32Uint, 1, MTLStorageModeShared, MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead);
    id<MTLBuffer> counter = c.buffer(16);
    p.pd.colorAttachments[0].texture = c.texture(MTLPixelFormatRGBA32Uint, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget);
    p.pd.colorAttachments[0].loadAction = MTLLoadActionClear;
    p.pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
    p.pd.depthAttachment.texture = c.texture(MTLPixelFormatDepth32Float, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget);
    p.pd.depthAttachment.loadAction = MTLLoadActionClear;
    p.pd.depthAttachment.clearDepth = 0.5;
    p.pd.depthAttachment.storeAction = MTLStoreActionDontCare;
    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    dd.depthCompareFunction = MTLCompareFunctionGreaterEqual;
    dd.depthWriteEnabled = NO;
    id<MTLDepthStencilState> ds = [c.dev newDepthStencilStateWithDescriptor:dd];
    p.begin();
    [c.table setTexture:dst.gpuResourceID atIndex:0];
    [c.table setAddress:counter.gpuAddress atIndex:1];
    [p.re setDepthStencilState:ds];
    p.draw(pDepth, 0);
    p.draw(pDepth, 0);
    p.dispatch(pOut);
    p.end();
    auto px = readR32(dst);
    uint64_t left = 0, right = 0, leftBad = 0, rightBad = 0;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            uint32_t v = px[size_t(y) * W + x];
            if (x < 128) { left += v; leftBad += v != 0; } else { right += v; rightBad += v != 2 * samples; }
        }
    const uint32_t count = *static_cast<uint32_t*>(counter.contents);
    printf("RESULT depthkill samples=%u: failing half: %llu pixels changed (expected 0); passing half: %llu pixels wrong (expected 0, every sample +2) | fragment invocations=%u = %.2f per pixel per draw | gpuErrors=%u\n",
           samples, (unsigned long long)leftBad, (unsigned long long)rightBad, count, double(count) / double(W * H * 2), c.gpuErrors);
    return leftBad == 0 && rightBad == 0 && c.gpuErrors == 0 ? 0 : 1;
}

// How many times does a fragment function run per pixel? Each variant counts its invocations in a device buffer.
int rate(Ctx& c, uint32_t samples) {
    struct Variant { const char* name; const char* body; bool color; bool depth; bool fbRead; };
    const Variant variants[] = {
        {"colour write only", "struct O { uint4 c0 [[color(0)]]; };\n[[fragment]] O fsV(device atomic_uint* n [[buffer(1)]]) { atomic_fetch_add_explicit(n, 1, memory_order_relaxed); O o; o.c0 = uint4(1); return o; }", true, false, false},
        {"no attachment written, depth attached read-only (as the first-round per-pixel A-buffer build)", "[[fragment]] void fsV(device atomic_uint* n [[buffer(1)]]) { atomic_fetch_add_explicit(n, 1, memory_order_relaxed); }", false, true, false},
        {"colour attachment, function returns void", "[[fragment]] void fsV(device atomic_uint* n [[buffer(1)]]) { atomic_fetch_add_explicit(n, 1, memory_order_relaxed); }", true, false, false},
        {"colour write + sample_mask input", "struct O { uint4 c0 [[color(0)]]; };\n[[fragment]] O fsV(uint m [[sample_mask]], device atomic_uint* n [[buffer(1)]]) { atomic_fetch_add_explicit(n, 1, memory_order_relaxed); O o; o.c0 = uint4(m); return o; }", true, false, false},
        {"framebuffer fetch [[color(0)]], counter before the read is used", "struct O { uint4 c0 [[color(0)]]; };\n[[fragment]] O fsV(uint4 fb [[color(0), raster_order_group(0)]], device atomic_uint* n [[buffer(1)]]) { atomic_fetch_add_explicit(n, 1, memory_order_relaxed); O o; o.c0 = fb + 1; return o; }", true, false, true},
        {"framebuffer fetch + early_fragment_tests", "struct O { uint4 c0 [[color(0)]]; };\n[[fragment, early_fragment_tests]] O fsV(uint4 fb [[color(0), raster_order_group(0)]], device atomic_uint* n [[buffer(1)]]) { atomic_fetch_add_explicit(n, 1, memory_order_relaxed); O o; o.c0 = fb + 1; return o; }", true, true, true},
        {"device write guarded by sample_id == ctz(sample_mask)", "struct O { uint4 c0 [[color(0)]]; };\n[[fragment]] O fsV(uint s [[sample_id]], uint m [[sample_mask]], device atomic_uint* n [[buffer(1)]]) { if (s == ctz(m)) atomic_fetch_add_explicit(n, 1, memory_order_relaxed); O o; o.c0 = uint4(m); return o; }", true, false, false},
        {"sample_id input", "struct O { uint4 c0 [[color(0)]]; };\n[[fragment]] O fsV(uint s [[sample_id]], device atomic_uint* n [[buffer(1)]]) { atomic_fetch_add_explicit(n, 1, memory_order_relaxed); O o; o.c0 = uint4(s); return o; }", true, false, false},
    };
    int rc = 0;
    for (const Variant& v : variants) {
        std::string src = std::string(kCommon) + v.body;
        id<MTLLibrary> lib = c.library(src);
        std::vector<MTLPixelFormat> formats;
        if (v.color) formats.push_back(MTLPixelFormatRGBA32Uint);
        id<MTLRenderPipelineState> p0 = renderPipeline(c, lib, "fsV", formats, samples, v.name);
        Pass p(c);
        id<MTLBuffer> counter = c.buffer(16);
        if (v.color) {
            p.pd.colorAttachments[0].texture = c.texture(MTLPixelFormatRGBA32Uint, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget);
            p.pd.colorAttachments[0].loadAction = MTLLoadActionClear;
            p.pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
        }
        if (v.depth) {
            p.pd.depthAttachment.texture = c.texture(MTLPixelFormatDepth32Float, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget);
            p.pd.depthAttachment.loadAction = MTLLoadActionClear;
            p.pd.depthAttachment.clearDepth = 0.0;
            p.pd.depthAttachment.storeAction = MTLStoreActionDontCare;
        }
        if (!v.color && !v.depth) { p.pd.defaultRasterSampleCount = samples; p.pd.renderTargetWidth = W; p.pd.renderTargetHeight = H; }
        MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
        dd.depthCompareFunction = v.depth ? MTLCompareFunctionGreaterEqual : MTLCompareFunctionAlways;
        dd.depthWriteEnabled = NO;
        id<MTLDepthStencilState> ds = [c.dev newDepthStencilStateWithDescriptor:dd];
        p.begin();
        [c.table setAddress:counter.gpuAddress atIndex:1];
        [p.re setDepthStencilState:ds];
        p.draw(p0, 0);   // every pixel fully covered
        p.end();
        const uint32_t full = *static_cast<uint32_t*>(counter.contents);
        *static_cast<uint32_t*>(counter.contents) = 0;
        p.begin();
        [c.table setAddress:counter.gpuAddress atIndex:1];
        [p.re setDepthStencilState:ds];
        p.draw(p0, 6);   // the lower-left half: W*H/2 pixels, about W diagonal pixels partly covered
        p.end();
        const uint32_t diag = *static_cast<uint32_t*>(counter.contents);
        printf("RESULT rate samples=%u | %-95s | full cover: %.3f invocations per pixel | diagonal half: %u invocations for %u covered-pixel centres\n", samples, v.name,
               double(full) / double(W * H), diag, W * H / 2);
        rc |= c.gpuErrors != 0;
    }
    return rc;
}

// get_num_colors() of the implicit imageblock after (a) a pixel-rate write covering every pixel, (b) a second pixel-rate triangle
// covering the lower-left half (its diagonal edge leaves partly covered pixels), (c) a sample-rate write covering every pixel.
int numColors(Ctx& c, uint32_t samples) {
    std::string src = kCommon;
    src += R"msl(
struct O { uint4 c0 [[color(0)]]; };
struct FbBlk { uint4 c0 [[color(0)]]; };
[[fragment]] O fsPixel(float4 pos [[position]]) { O o; o.c0 = uint4(7); return o; }
[[fragment]] O fsPixel2(float4 pos [[position]]) { O o; o.c0 = uint4(9); return o; }
[[fragment]] O fsSampleSame(uint4 fb [[color(0), raster_order_group(0)]]) { O o; o.c0 = fb + 1; return o; }
[[fragment]] O fsSampleDiffer(uint sid [[sample_id]]) { O o; o.c0 = uint4(sid); return o; }
kernel void tkColors(imageblock<FbBlk, imageblock_layout_implicit> blk, ushort2 lid [[thread_position_in_threadgroup]], ushort2 gid [[thread_position_in_grid]],
                     texture2d<uint, access::write> dst [[texture(0)]]) {
    uint n = blk.get_num_colors(lid);
    uint masks = 0; for (uint i = 0; i < n; ++i) masks |= uint(blk.get_color_coverage_mask(lid, i)) << (4 * i);
    dst.write(uint4(n | (masks << 8)), uint2(gid)); }
)msl";
    id<MTLLibrary> lib = c.library(src);
    std::vector<MTLPixelFormat> formats{MTLPixelFormatRGBA32Uint};
    id<MTLRenderPipelineState> pPixel = renderPipeline(c, lib, "fsPixel", formats, samples, "fsPixel");
    id<MTLRenderPipelineState> pPixel2 = renderPipeline(c, lib, "fsPixel2", formats, samples, "fsPixel2");
    id<MTLRenderPipelineState> pSame = renderPipeline(c, lib, "fsSampleSame", formats, samples, "fsSampleSame");
    id<MTLRenderPipelineState> pDiffer = renderPipeline(c, lib, "fsSampleDiffer", formats, samples, "fsSampleDiffer");
    id<MTLRenderPipelineState> pColors = tilePipeline(c, lib, "tkColors", formats, samples, "tkColors");
    const char* names[] = {"pixel-rate write, full cover", "+ pixel-rate write, diagonal half", "framebuffer-fetch write of equal values, full cover", "sample-rate write of differing values, full cover"};
    for (int step = 0; step < 4; ++step) {
        Pass p(c);
        id<MTLTexture> dst = c.texture(MTLPixelFormatR32Uint, 1, MTLStorageModeShared, MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead);
        p.pd.colorAttachments[0].texture = c.texture(MTLPixelFormatRGBA32Uint, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget);
        p.pd.colorAttachments[0].loadAction = MTLLoadActionClear;
        p.pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
        p.begin();
        [c.table setTexture:dst.gpuResourceID atIndex:0];
        p.draw(pPixel, 0);
        if (step == 1) p.draw(pPixel2, 6);
        if (step == 2) p.draw(pSame, 0);
        if (step == 3) p.draw(pDiffer, 0);
        p.dispatch(pColors);
        p.end();
        auto px = readR32(dst);
        uint64_t hist[9] = {};
        uint32_t exampleMask = 0;
        for (uint32_t v : px) { hist[std::min<uint32_t>(v & 255, 8)]++; if ((v & 255) > 1 && !exampleMask) exampleMask = v >> 8; }
        printf("RESULT numcolors samples=%u | %-52s | pixels by get_num_colors: 1:%llu 2:%llu 3:%llu 4:%llu other:%llu | example coverage masks of a multi-colour pixel: 0x%x | gpuErrors=%u\n",
               samples, names[step], (unsigned long long)hist[1], (unsigned long long)hist[2], (unsigned long long)hist[3], (unsigned long long)hist[4],
               (unsigned long long)(hist[0] + hist[5] + hist[6] + hist[7] + hist[8]), exampleMask, c.gpuErrors);
    }
    return c.gpuErrors != 0;
}

// Is the whole fragment function run per sample, or only the part that depends on per-sample values (MSL spec 5.5:
// "The implementation may decide to only execute the code that depends on the per-sample values to execute per-sample")?
// Every variant does the same sample-independent work (a loop of transcendental functions seeded by the pixel position) and
// differs only in what follows it. GPU cost is read from the wall clock of one submission over a 1024x1024 target, at 1x and 4x.
int hoist(Ctx& c) {
    const uint32_t TW = 1024, TH = 1024;
    const char* heavy = "  float a = pos.x * 0.001 + pos.y * 0.002; for (int i = 0; i < 1536; ++i) a = sin(a * 1.7 + float(i)) + cos(a * 0.3);\n";
    struct Variant { const char* name; std::string src; bool depth; };
    const std::string head = std::string(kCommon) + "struct O { float4 c0 [[color(0)]]; };\nstruct OD { float4 c0 [[color(0)]]; float depth [[depth(any)]]; };\n";
    const Variant variants[] = {
        {"pixel rate: colour write only", head + "[[fragment]] O fsV(float4 pos [[position]]) {\n" + heavy + "  O o; o.c0 = float4(a); return o; }", false},
        {"sample_id used after the work", head + "[[fragment]] O fsV(float4 pos [[position]], uint sid [[sample_id]]) {\n" + heavy + "  O o; o.c0 = float4(a + float(sid)); return o; }", false},
        {"framebuffer fetch used after the work", head + "[[fragment]] O fsV(float4 pos [[position]], float4 fb [[color(0), raster_order_group(0)]]) {\n" + heavy + "  O o; o.c0 = fb + float4(a); return o; }", false},
        {"device-memory write after the work", head + "[[fragment]] O fsV(float4 pos [[position]], device atomic_uint* n [[buffer(1)]]) {\n" + heavy + "  atomic_fetch_add_explicit(n, 1, memory_order_relaxed); O o; o.c0 = float4(a); return o; }", false},
        {"depth output (constant) after the work", head + "[[fragment]] OD fsV(float4 pos [[position]]) {\n" + heavy + "  OD o; o.c0 = float4(a); o.depth = 0.5; return o; }", true},
        {"depth output per sample + fetch after the work", head + "[[fragment]] OD fsV(float4 pos [[position]], uint sid [[sample_id]], float4 fb [[color(0), raster_order_group(0)]]) {\n" + heavy + "  OD o; o.c0 = fb + float4(a); o.depth = 0.5 + 0.01 * float(sid); return o; }", true},
    };
    for (const Variant& v : variants) {
        double ms[2] = {0, 0};
        for (int k = 0; k < 2; ++k) {
            const uint32_t samples = k ? 4 : 1;
            id<MTLLibrary> lib = c.library(v.src);
            id<MTLRenderPipelineState> p0 = renderPipeline(c, lib, "fsV", {MTLPixelFormatRGBA16Float}, samples, v.name);
            Pass p(c);
            id<MTLBuffer> counter = c.buffer(16);
            p.pd.colorAttachments[0].texture = c.texture(MTLPixelFormatRGBA16Float, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget, TW, TH);
            p.pd.colorAttachments[0].loadAction = MTLLoadActionClear;
            p.pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
            if (v.depth) {
                p.pd.depthAttachment.texture = c.texture(MTLPixelFormatDepth32Float, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget, TW, TH);
                p.pd.depthAttachment.loadAction = MTLLoadActionClear;
                p.pd.depthAttachment.clearDepth = 0.0;
                p.pd.depthAttachment.storeAction = MTLStoreActionDontCare;
            }
            MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
            dd.depthCompareFunction = v.depth ? MTLCompareFunctionGreaterEqual : MTLCompareFunctionAlways;
            dd.depthWriteEnabled = NO;
            id<MTLDepthStencilState> ds = [c.dev newDepthStencilStateWithDescriptor:dd];
            double best = 1e30;
            for (int rep = 0; rep < 6; ++rep) {
                p.begin();
                [p.re setViewport:(MTLViewport){0, 0, double(TW), double(TH), 0, 1}];
                [c.table setAddress:counter.gpuAddress atIndex:1];
                [p.re setDepthStencilState:ds];
                p.draw(p0, 0);
                p.end();
                if (rep > 0) best = std::min(best, c.lastMs);
            }
            ms[k] = best;
        }
        printf("RESULT hoist | %-48s | 1x: %7.2f ms | 4x: %7.2f ms | ratio %.2f\n", v.name, ms[0], ms[1], ms[1] / ms[0]);
    }
    return c.gpuErrors != 0;
}

// How does a float become a half? (a) written to an RGBA16Float attachment, (b) cast to half in the shader, against
// the CPU's round-to-nearest-even and round-toward-zero conversions of the same 32-bit value.
int halfRound(Ctx& c, uint32_t samples) {
    std::string src = kCommon;
    src += R"msl(
struct O { float4 c0 [[color(0)]]; uint4 c1 [[color(1)]]; };
[[fragment]] O fsHalf(float4 pos [[position]]) {
    float v = (pos.x * 0.37f + pos.y * 1.13f) * 0.0123f + pos.x * pos.y * 3.1e-5f;
    O o; o.c0 = float4(v, v * 7.3f, v * 0.011f, 1.0f);
    o.c1 = uint4(as_type<uint>(v), uint(as_type<ushort>(half(v))), as_type<uint>(v * 7.3f), uint(as_type<ushort>(half(v * 7.3f))));
    return o; }
)msl";
    id<MTLLibrary> lib = c.library(src);
    id<MTLRenderPipelineState> p0 = renderPipeline(c, lib, "fsHalf", {MTLPixelFormatRGBA16Float, MTLPixelFormatRGBA32Uint}, samples, "fsHalf");
    Pass p(c);
    id<MTLTexture> t0 = c.texture(MTLPixelFormatRGBA16Float, 1, MTLStorageModeShared, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    id<MTLTexture> t1 = c.texture(MTLPixelFormatRGBA32Uint, 1, MTLStorageModeShared, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    id<MTLTexture> m0 = samples > 1 ? c.texture(MTLPixelFormatRGBA16Float, samples, MTLStorageModeMemoryless, MTLTextureUsageRenderTarget) : nil;
    (void)m0;
    p.pd.colorAttachments[0].texture = t0;
    p.pd.colorAttachments[1].texture = t1;
    for (int i = 0; i < 2; ++i) { p.pd.colorAttachments[i].loadAction = MTLLoadActionClear; p.pd.colorAttachments[i].storeAction = MTLStoreActionStore; }
    p.begin();
    p.draw(p0, 0);
    p.end();
    std::vector<uint16_t> h(size_t(W) * H * 4);
    std::vector<uint32_t> u(size_t(W) * H * 4);
    [t0 getBytes:h.data() bytesPerRow:W * 8 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
    [t1 getBytes:u.data() bytesPerRow:W * 16 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
    auto toHalf = [](uint32_t x, bool nearest) -> uint16_t {
        const uint32_t sign = (x >> 16) & 0x8000u, m = x & 0x7FFFFFu;
        const int e = int((x >> 23) & 0xFFu) - 112;
        if (e >= 31) return uint16_t(sign | 0x7C00u);
        if (e <= 0) {
            if (e < -10) return uint16_t(sign);
            const uint32_t mm = m | 0x800000u, shift = uint32_t(14 - e);
            uint32_t r = mm >> shift;
            const uint32_t rem = mm & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
            if (nearest && (rem > halfway || (rem == halfway && (r & 1u)))) r++;
            return uint16_t(sign | r);
        }
        uint32_t r = (uint32_t(e) << 10) | (m >> 13);
        const uint32_t rem = m & 0x1FFFu;
        if (nearest && (rem > 0x1000u || (rem == 0x1000u && (r & 1u)))) r++;
        return uint16_t(sign | r);
    };
    uint64_t n = 0, storeNearest = 0, storeTrunc = 0, castNearest = 0, castTrunc = 0, storeEqCast = 0;
    for (size_t i = 0; i < size_t(W) * H; ++i)
        for (int k = 0; k < 2; ++k) {
            const uint32_t bits = u[i * 4 + k * 2];
            const uint16_t cast = uint16_t(u[i * 4 + k * 2 + 1]), store = h[i * 4 + k];
            n++;
            storeNearest += store == toHalf(bits, true);
            storeTrunc += store == toHalf(bits, false);
            castNearest += cast == toHalf(bits, true);
            castTrunc += cast == toHalf(bits, false);
            storeEqCast += store == cast;
        }
    printf("RESULT halfround: %llu values | attachment store == nearest-even: %llu, == toward-zero: %llu | shader cast == nearest-even: %llu, == toward-zero: %llu | store == cast: %llu\n",
           (unsigned long long)n, (unsigned long long)storeNearest, (unsigned long long)storeTrunc, (unsigned long long)castNearest, (unsigned long long)castTrunc, (unsigned long long)storeEqCast);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        setvbuf(stdout, nullptr, _IOLBF, 0);
        Ctx c;
        std::string cmd = argc > 1 ? argv[1] : "facts";
        auto arg = [&](int i, int def) { return argc > i ? atoi(argv[i]) : def; };
        if (cmd == "facts") return facts(c);
        if (cmd == "implicit") return implicit(c, arg(2, 4), uint32_t(arg(3, 4)), uint32_t(arg(4, 0)), false, 0);
        if (cmd == "explicit") return implicit(c, arg(5, 0), uint32_t(arg(3, 4)), uint32_t(arg(4, 0)), true, arg(2, 32));
        if (cmd == "depthkill") return depthKill(c, uint32_t(arg(2, 4)));
        if (cmd == "rate") return rate(c, uint32_t(arg(2, 4)));
        if (cmd == "numcolors") return numColors(c, uint32_t(arg(2, 4)));
        if (cmd == "hoist") return hoist(c);
        if (cmd == "halfround") return halfRound(c, 1);
        fprintf(stderr, "unknown subcommand\n");
        return 2;
    }
}
