// Palladion S3 spike — the Metal 4 backend's capability manifest (S3_MTL_MANIFEST=1).
// Two parts: what the device reports (families, limits, feature properties), and run-time probes: tiny MSL kernels
// and fragment functions compiled through an MTL4Compiler with the backend's options (MTLMathModeSafe,
// preserveInvariance) and, where they compile, run once on the device with their result checked. A probe line reads
// "probe <name>: compile=<ok|FAIL> run=<ok|FAIL|-> <what was checked>". Sources for what each family promises: Apple's
// Metal Feature Set Tables (developer.apple.com/metal/Metal-Feature-Set-Tables.pdf) and the Metal Shading Language
// specification 4.1 (developer.apple.com/metal/Metal-Shading-Language-Specification.pdf); see the notes file.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace rhi {
namespace {

#define P(...) fprintf(stderr, "[metal4][manifest] " __VA_ARGS__)

const char* kCommon = R"MSL(
#include <metal_stdlib>
using namespace metal;
struct VOut { float4 pos [[position]]; uint inst [[flat]]; };
// Full-screen triangle at depth 0.75; the instance index reaches the fragment function.
vertex VOut vsFull(uint vid [[vertex_id]], uint iid [[instance_id]]) {
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    VOut o;
    o.pos = float4(p * 2.0 - 1.0, 0.75, 1.0);
    o.inst = iid;
    return o;
}
)MSL";

// ---- compute probes
const char* kHalf = R"MSL(
// buf[0] = 2048, buf[1] = 3, buf[2] = bits of 131008.0f (twice the largest half)
kernel void kHalf(device uint* buf [[buffer(0)]], uint tid [[thread_position_in_grid]]) {
    if (tid != 0) return;
    half a = half(buf[0]);
    half b = a + half(1);              // binary16: 2049 rounds to 2048 (ties to even); binary32 would keep 2049
    b = b + half(1);                   // binary16: 2048 again; binary32: 2050 (exact in half: 0x6801)
    half k = half(buf[1]);
    half4 v = half4(1.0h, 2.0h, 3.0h, 4.0h) * k;
    half d = dot(v, v);                // 270, exact
    half o = half(as_type<float>(buf[2]));   // overflows to +inf in binary16
    half2 pk = half2(d, half(0.5));
    buf[8] = uint(as_type<ushort>(b));
    buf[9] = uint(as_type<ushort>(d));
    buf[10] = uint(as_type<ushort>(o));
    buf[11] = as_type<uint>(pk);
}
)MSL";

const char* kSimd = R"MSL(
kernel void kSimd(device uint* out [[buffer(0)]], uint tid [[thread_position_in_grid]], uint lane [[thread_index_in_simdgroup]],
                  uint w [[threads_per_simdgroup]]) {
    uint s = simd_sum(lane + 1u);
    uint pre = simd_prefix_exclusive_sum(1u);
    uint shf = simd_shuffle(lane * 10u, ushort((lane + 1u) % w));
    simd_vote v = simd_ballot((lane & 1u) != 0u);
    ulong bal = static_cast<simd_vote::vote_t>(v);
    uint qs = quad_sum(lane);
    uint qx = quad_shuffle_xor(lane, ushort(1));
    uint b = tid * 8u;
    out[b + 0] = w; out[b + 1] = lane; out[b + 2] = s; out[b + 3] = pre; out[b + 4] = shf;
    out[b + 5] = uint(bal); out[b + 6] = qs; out[b + 7] = qx;
}
)MSL";

const char* kAtomic64 = R"MSL(
kernel void kAtomic64(device atomic_ulong* a [[buffer(0)]], uint tid [[thread_position_in_grid]]) {
    ulong v = (ulong(tid) << 32) | ulong(0xFFFFFFFFu - tid);
    atomic_max_explicit(&a[0], v, memory_order_relaxed);
    atomic_min_explicit(&a[1], v, memory_order_relaxed);
}
)MSL";

const char* kAtomic64Add = R"MSL(
kernel void kAtomic64Add(device atomic_ulong* a [[buffer(0)]], uint tid [[thread_position_in_grid]]) {
    atomic_fetch_add_explicit(&a[0], ulong(1), memory_order_relaxed);
}
)MSL";

// ---- fragment probes (16x16 or 64x64 targets; the vertex function is kCommon's)
const char* kSimdFrag = R"MSL(
fragment void fSimd(VOut in [[stage_in]], device uint* out [[buffer(0)]], uint lane [[thread_index_in_simdgroup]],
                    uint w [[threads_per_simdgroup]]) {
    uint2 p = uint2(in.pos.xy);
    uint b = (p.y * 16u + p.x) * 6u;
    uint n = simd_sum(1u);
    ulong act = static_cast<simd_vote::vote_t>(simd_active_threads_mask());
    uint pre = simd_prefix_exclusive_sum(1u);
    uint sh = simd_shuffle(p.x + 100u * p.y, ushort(lane));
    out[b + 0] = (n == popcount(act)) ? 1u : 0u;
    out[b + 1] = quad_shuffle_xor(p.x, ushort(1));
    out[b + 2] = quad_shuffle_xor(p.y, ushort(2));
    out[b + 3] = w;
    out[b + 4] = pre < n ? 1u : 0u;
    out[b + 5] = (sh == p.x + 100u * p.y) ? 1u : 0u;
}
)MSL";

const char* kEft = R"MSL(
[[early_fragment_tests]] fragment half4 fEarly(VOut in [[stage_in]], device atomic_uint* c [[buffer(0)]]) {
    atomic_fetch_add_explicit(&c[0], 1u, memory_order_relaxed);
    return half4(1.0h);
}
fragment half4 fLate(VOut in [[stage_in]], device atomic_uint* c [[buffer(0)]]) {
    atomic_fetch_add_explicit(&c[1], 1u, memory_order_relaxed);
    return half4(1.0h);
}
)MSL";

const char* kRog = R"MSL(
// Order-dependent read-modify-write per pixel: v = v * 3 + layer + 1, one full-screen triangle per instance.
fragment void fRog(VOut in [[stage_in]], device uint* buf [[buffer(0), raster_order_group(0)]]) {
    uint2 p = uint2(in.pos.xy);
    uint i = p.y * 64u + p.x;
    uint v = buf[i];
    buf[i] = v * 3u + in.inst + 1u;
}
fragment void fNoRog(VOut in [[stage_in]], device uint* buf [[buffer(0)]]) {
    uint2 p = uint2(in.pos.xy);
    uint i = p.y * 64u + p.x;
    uint v = buf[i];
    buf[i] = v * 3u + in.inst + 1u;
}
)MSL";

const char* kImageblock = R"MSL(
// Explicit imageblock layout: a per-pixel count and an order-dependent hash, both in a raster order group.
struct IB { uint n [[raster_order_group(0)]]; uint h [[raster_order_group(0)]]; };
struct IBOut { IB b [[imageblock_data]]; };
fragment IBOut fIbClear(VOut in [[stage_in]]) { IBOut o; o.b.n = 0u; o.b.h = 0u; return o; }
fragment IBOut fIbAcc(VOut in [[stage_in]], IB b [[imageblock_data]]) {
    IBOut o;
    o.b.n = b.n + 1u;
    o.b.h = b.h * 3u + in.inst + 1u;
    return o;
}
fragment void fIbRead(VOut in [[stage_in]], IB b [[imageblock_data]], device uint* out [[buffer(0)]]) {
    uint2 p = uint2(in.pos.xy);
    uint i = (p.y * 32u + p.x) * 2u;
    out[i] = b.n;
    out[i + 1] = b.h;
}
// Tile function: reads the same imageblock for every pixel of the tile.
kernel void tIbRead(imageblock<IB, imageblock_layout_explicit> blk, ushort2 lid [[thread_position_in_threadgroup]],
                    uint2 gid [[thread_position_in_grid]], device uint* out [[buffer(0)]]) {
    threadgroup_imageblock IB* b = blk.data(lid);
    out[2048u + gid.y * 32u + gid.x] = b->n;
}
)MSL";

struct Harness {
    id<MTLDevice> dev;
    id<MTL4Compiler> comp;
    id<MTL4CommandQueue> queue;
    id<MTLResidencySet> rs;
    id<MTL4CommandAllocator> alloc;
    id<MTL4CommandBuffer> cb;
    id<MTL4ArgumentTable> table;
    id<MTLSharedEvent> ev;
    uint64_t evv = 0;
    std::string err;

    bool init(id<MTLDevice> d, id<MTL4Compiler> c) {
        dev = d;
        comp = c;
        NSError* e = nil;
        queue = [dev newMTL4CommandQueue];
        rs = [dev newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&e];
        alloc = [dev newCommandAllocator];
        cb = [dev newCommandBuffer];
        MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
        ad.maxBufferBindCount = 4;
        ad.maxTextureBindCount = 0;
        ad.maxSamplerStateBindCount = 0;
        table = [dev newArgumentTableWithDescriptor:ad error:&e];
        ev = [dev newSharedEvent];
        return queue && rs && alloc && cb && table && ev;
    }
    static std::string firstLines(NSError* e) {
        if (!e) return "unknown error";
        std::string s = e.localizedDescription.UTF8String;
        for (auto& ch : s) if (ch == '\n') ch = ' ';
        return s.size() > 300 ? s.substr(0, 300) + "..." : s;
    }
    id<MTLLibrary> library(const char* body) {
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [NSString stringWithFormat:@"%s%s", kCommon, body];
        MTLCompileOptions* co = [MTLCompileOptions new];
        co.mathMode = MTLMathModeSafe;
        co.preserveInvariance = YES;
        ld.options = co;
        ld.name = @"manifest probe";
        NSError* e = nil;
        id<MTLLibrary> l = [comp newLibraryWithDescriptor:ld error:&e];
        err = l ? "" : firstLines(e);
        return l;
    }
    static MTL4LibraryFunctionDescriptor* fn(id<MTLLibrary> l, const char* name) {
        MTL4LibraryFunctionDescriptor* f = [MTL4LibraryFunctionDescriptor new];
        f.library = l;
        f.name = [NSString stringWithUTF8String:name];
        return f;
    }
    id<MTLComputePipelineState> compute(id<MTLLibrary> l, const char* name) {
        MTL4ComputePipelineDescriptor* pd = [MTL4ComputePipelineDescriptor new];
        pd.computeFunctionDescriptor = fn(l, name);
        NSError* e = nil;
        id<MTLComputePipelineState> p = [comp newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e];
        err = p ? "" : firstLines(e);
        return p;
    }
    id<MTLRenderPipelineState> render(id<MTLLibrary> l, const char* fs, MTLPixelFormat color) {
        MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
        pd.vertexFunctionDescriptor = fn(l, "vsFull");
        pd.fragmentFunctionDescriptor = fn(l, fs);
        pd.rasterSampleCount = 1;
        pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
        if (color != MTLPixelFormatInvalid) pd.colorAttachments[0].pixelFormat = color;
        NSError* e = nil;
        id<MTLRenderPipelineState> p = [comp newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e];
        err = p ? "" : firstLines(e);
        return p;
    }
    id<MTLRenderPipelineState> tile(id<MTLLibrary> l, const char* name) {
        MTL4TileRenderPipelineDescriptor* pd = [MTL4TileRenderPipelineDescriptor new];
        pd.tileFunctionDescriptor = fn(l, name);
        pd.rasterSampleCount = 1;
        pd.threadgroupSizeMatchesTileSize = YES;
        NSError* e = nil;
        id<MTLRenderPipelineState> p = [comp newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e];
        err = p ? "" : firstLines(e);
        return p;
    }
    id<MTLBuffer> buffer(size_t bytes) {
        id<MTLBuffer> b = [dev newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        memset(b.contents, 0, bytes);
        [rs addAllocation:b];
        return b;
    }
    id<MTLTexture> texture(MTLPixelFormat f, uint32_t w, uint32_t h) {
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget;
        td.storageMode = MTLStorageModePrivate;
        id<MTLTexture> t = [dev newTextureWithDescriptor:td];
        [rs addAllocation:t];
        return t;
    }
    void begin() {
        [rs commit];
        [alloc reset];
        [cb beginCommandBufferWithAllocator:alloc];
        [cb useResidencySet:rs];
    }
    bool submit() {
        [cb endCommandBuffer];
        __block bool gpuErr = false;
        __block std::string* errp = &err;
        MTL4CommitOptions* o = [MTL4CommitOptions new];
        [o addFeedbackHandler:^(id<MTL4CommitFeedback> fb) {
            if (fb.error) { gpuErr = true; *errp = fb.error.localizedDescription.UTF8String; }
        }];
        id<MTL4CommandBuffer> cbs[1] = {cb};
        [queue commit:cbs count:1 options:o];
        [queue signalEvent:ev value:++evv];
        if (![ev waitUntilSignaledValue:evv timeoutMS:20000]) { err = "timeout"; return false; }
        return !gpuErr;
    }
    bool dispatch(id<MTLComputePipelineState> p, id<MTLBuffer> b, uint32_t threads, uint32_t tg) {
        begin();
        id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [table setAddress:b.gpuAddress atIndex:0];
        [ce setComputePipelineState:p];
        [ce setArgumentTable:table];
        [ce dispatchThreads:MTLSizeMake(threads, 1, 1) threadsPerThreadgroup:MTLSizeMake(tg, 1, 1)];
        [ce endEncoding];
        return submit();
    }
};

std::string hex64(uint64_t v) { char b[24]; snprintf(b, sizeof b, "0x%016llx", (unsigned long long)v); return b; }
const char* okFail(bool b) { return b ? "ok" : "FAIL"; }

void probeHalf(Harness& h) {
    id<MTLLibrary> l = h.library(kHalf);
    id<MTLComputePipelineState> p = l ? h.compute(l, "kHalf") : nil;
    if (!p) { P("probe half-arithmetic: compile=FAIL (%s)\n", h.err.c_str()); return; }
    id<MTLBuffer> b = h.buffer(64);
    uint32_t* u = (uint32_t*)b.contents;
    float big = 131008.0f;
    u[0] = 2048; u[1] = 3; memcpy(&u[2], &big, 4);
    bool run = h.dispatch(p, b, 1, 1);
    const uint32_t chain = u[8], dot = u[9], ovf = u[10], packed = u[11];
    const bool isHalf = chain == 0x6800, isFloat = chain == 0x6801;
    P("probe half-arithmetic: compile=ok run=%s 2048+1+1 -> 0x%04x (%s) dot(half4)=0x%04x (%s, want 0x5c38) overflow=0x%04x (%s) half2 packing=0x%08x (%s, want 0x38005c38)\n",
      okFail(run), chain, isHalf ? "binary16 arithmetic" : isFloat ? "computed in binary32" : "unexpected", dot, okFail(dot == 0x5c38), ovf, okFail(ovf == 0x7c00), packed,
      okFail(packed == 0x38005c38u));
}

void probeSimd(Harness& h, uint32_t& widthOut) {
    id<MTLLibrary> l = h.library(kSimd);
    id<MTLComputePipelineState> p = l ? h.compute(l, "kSimd") : nil;
    if (!p) { P("probe simd-compute: compile=FAIL (%s)\n", h.err.c_str()); return; }
    widthOut = uint32_t(p.threadExecutionWidth);
    const uint32_t N = 64;
    id<MTLBuffer> b = h.buffer(N * 8 * 4);
    bool run = h.dispatch(p, b, N, N);
    const uint32_t* o = (const uint32_t*)b.contents;
    uint32_t bad[7] = {};
    for (uint32_t t = 0; t < N; ++t) {
        const uint32_t* r = o + t * 8;
        uint32_t w = r[0], lane = r[1];
        if (w == 0 || w > 64) { bad[0]++; continue; }
        if (r[2] != w * (w + 1) / 2) bad[1]++;
        if (r[3] != lane) bad[2]++;
        if (r[4] != ((lane + 1) % w) * 10) bad[3]++;
        uint64_t want = 0;
        for (uint32_t k = 1; k < w; k += 2) want |= 1ull << k;
        if (r[5] != uint32_t(want)) bad[4]++;
        if (r[6] != 4 * (lane & ~3u) + 6) bad[5]++;
        if (r[7] != (lane ^ 1u)) bad[6]++;
    }
    P("probe simd-compute: compile=ok run=%s threads_per_simdgroup=%u pipeline.threadExecutionWidth=%lu maxTotalThreadsPerThreadgroup=%lu | mismatches over %u threads: "
      "simd_sum=%u simd_prefix_exclusive_sum=%u simd_shuffle=%u simd_ballot=%u quad_sum=%u quad_shuffle_xor=%u\n",
      okFail(run), o[0], (unsigned long)p.threadExecutionWidth, (unsigned long)p.maxTotalThreadsPerThreadgroup, N, bad[1], bad[2], bad[3], bad[4], bad[5], bad[6]);
}

void probeAtomic64(Harness& h) {
    id<MTLLibrary> l = h.library(kAtomic64);
    id<MTLComputePipelineState> p = l ? h.compute(l, "kAtomic64") : nil;
    if (!p) {
        P("probe atomic64-minmax (atomic_ulong atomic_max_explicit/atomic_min_explicit, device memory): compile=FAIL (%s)\n", h.err.c_str());
    } else {
        id<MTLBuffer> b = h.buffer(16);
        uint64_t* a = (uint64_t*)b.contents;
        a[0] = 0;
        a[1] = ~0ull;
        const uint32_t N = 1024;
        bool run = h.dispatch(p, b, N, 256);
        const uint64_t wantMax = (uint64_t(N - 1) << 32) | (0xFFFFFFFFu - (N - 1)), wantMin = 0xFFFFFFFFull;
        P("probe atomic64-minmax (atomic_ulong atomic_max_explicit/atomic_min_explicit, device memory): compile=ok run=%s max=%s (%s) min=%s (%s)%s\n", okFail(run),
          hex64(a[0]).c_str(), okFail(a[0] == wantMax), hex64(a[1]).c_str(), okFail(a[1] == wantMin), run ? "" : (" gpu error: " + h.err).c_str());
    }
    l = h.library(kAtomic64Add);
    p = l ? h.compute(l, "kAtomic64Add") : nil;
    P("probe atomic64-add (atomic_fetch_add_explicit on atomic_ulong; MSL 4.1 6.16.4.6 lists only max/min for ulong): compile=%s%s%s\n", p ? "ok" : "FAIL", p ? "" : " (",
      p ? "" : (h.err + ")").c_str());
}

void probeSimdFragment(Harness& h) {
    id<MTLLibrary> l = h.library(kSimdFrag);
    id<MTLRenderPipelineState> p = l ? h.render(l, "fSimd", MTLPixelFormatR8Unorm) : nil;
    if (!p) { P("probe simd-fragment: compile=FAIL (%s)\n", h.err.c_str()); return; }
    const uint32_t W = 16;
    id<MTLBuffer> b = h.buffer(W * W * 6 * 4);
    id<MTLTexture> t = h.texture(MTLPixelFormatR8Unorm, W, W);
    h.begin();
    MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
    pd.colorAttachments[0].texture = t;
    pd.colorAttachments[0].loadAction = MTLLoadActionClear;
    pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
    id<MTL4RenderCommandEncoder> re = [h.cb renderCommandEncoderWithDescriptor:pd];
    [h.table setAddress:b.gpuAddress atIndex:0];
    [re setRenderPipelineState:p];
    [re setArgumentTable:h.table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [re endEncoding];
    bool run = h.submit();
    const uint32_t* o = (const uint32_t*)b.contents;
    uint32_t bad[5] = {}, width = o[3];
    for (uint32_t y = 0; y < W; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            const uint32_t* r = o + (y * W + x) * 6;
            if (r[0] != 1) bad[0]++;
            if (r[1] != (x ^ 1u)) bad[1]++;
            if (r[2] != (y ^ 1u)) bad[2]++;
            if (r[4] != 1) bad[3]++;
            if (r[5] != 1) bad[4]++;
        }
    P("probe simd-fragment: compile=ok run=%s threads_per_simdgroup=%u | mismatches over %u pixels: simd_sum==popcount(active)=%u quad_shuffle_xor(x,1)==x^1=%u "
      "quad_shuffle_xor(y,2)==y^1=%u simd_prefix_exclusive_sum=%u simd_shuffle(own lane)=%u\n",
      okFail(run), width, W * W, bad[0], bad[1], bad[2], bad[3], bad[4]);
}

void probeEarlyTests(Harness& h) {
    id<MTLLibrary> l = h.library(kEft);
    id<MTLRenderPipelineState> pe = l ? h.render(l, "fEarly", MTLPixelFormatR8Unorm) : nil;
    if (!pe) { P("probe early-fragment-tests: compile=FAIL (%s)\n", h.err.c_str()); return; }
    id<MTLRenderPipelineState> pl = h.render(l, "fLate", MTLPixelFormatR8Unorm);
    const uint32_t W = 16;
    id<MTLBuffer> b = h.buffer(16);
    id<MTLTexture> t = h.texture(MTLPixelFormatR8Unorm, W, W), d = h.texture(MTLPixelFormatDepth32Float, W, W);
    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    dd.depthCompareFunction = MTLCompareFunctionLess;   // the triangle is at 0.75, the buffer cleared to 0.25: every fragment fails
    dd.depthWriteEnabled = NO;
    id<MTLDepthStencilState> ds = [h.dev newDepthStencilStateWithDescriptor:dd];
    h.begin();
    MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
    pd.colorAttachments[0].texture = t;
    pd.colorAttachments[0].loadAction = MTLLoadActionClear;
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    pd.depthAttachment.texture = d;
    pd.depthAttachment.loadAction = MTLLoadActionClear;
    pd.depthAttachment.clearDepth = 0.25;
    pd.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTL4RenderCommandEncoder> re = [h.cb renderCommandEncoderWithDescriptor:pd];
    [h.table setAddress:b.gpuAddress atIndex:0];
    [re setArgumentTable:h.table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
    [re setDepthStencilState:ds];
    [re setRenderPipelineState:pe];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [re setRenderPipelineState:pl];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [re endEncoding];
    bool run = h.submit();
    const uint32_t* c = (const uint32_t*)b.contents;
    P("probe early-fragment-tests: compile=ok run=%s [[early_fragment_tests]] invocations behind the depth buffer=%u (want 0: %s) | without the attribute=%u of %u "
      "(the fragment function runs before the test when it has side effects)\n",
      okFail(run), c[0], okFail(c[0] == 0), c[1], W * W);
}

void probeRog(Harness& h, bool rogSupported) {
    id<MTLLibrary> l = h.library(kRog);
    id<MTLRenderPipelineState> pr = l ? h.render(l, "fRog", MTLPixelFormatR8Unorm) : nil;
    if (!pr) { P("probe raster-order-groups: compile=FAIL (%s) device.rasterOrderGroupsSupported=%d\n", h.err.c_str(), rogSupported); return; }
    id<MTLRenderPipelineState> pn = h.render(l, "fNoRog", MTLPixelFormatR8Unorm);
    const uint32_t W = 64, K = 64;
    uint32_t want = 0;
    for (uint32_t k = 0; k < K; ++k) want = want * 3u + k + 1u;
    uint32_t bad[2] = {};
    bool runOk[2] = {};
    for (int v = 0; v < 2; ++v) {
        id<MTLBuffer> b = h.buffer(W * W * 4);
        id<MTLTexture> t = h.texture(MTLPixelFormatR8Unorm, W, W);
        h.begin();
        MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
        pd.colorAttachments[0].texture = t;
        pd.colorAttachments[0].loadAction = MTLLoadActionClear;
        pd.colorAttachments[0].storeAction = MTLStoreActionDontCare;
        id<MTL4RenderCommandEncoder> re = [h.cb renderCommandEncoderWithDescriptor:pd];
        [h.table setAddress:b.gpuAddress atIndex:0];
        [re setArgumentTable:h.table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
        [re setRenderPipelineState:v == 0 ? pr : pn];
        [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:K];
        [re endEncoding];
        runOk[v] = h.submit();
        const uint32_t* o = (const uint32_t*)b.contents;
        for (uint32_t i = 0; i < W * W; ++i) bad[v] += o[i] != want;
    }
    P("probe raster-order-groups (device buffer [[raster_order_group(0)]], %u ordered read-modify-writes per pixel): compile=ok run=%s pixels wrong=%u of %u (want 0: %s) | "
      "control without the attribute: run=%s pixels wrong=%u | device.rasterOrderGroupsSupported=%d\n",
      K, okFail(runOk[0]), bad[0], W * W, okFail(bad[0] == 0), okFail(runOk[1]), bad[1], rogSupported);
}

void probeImageblock(Harness& h) {
    id<MTLLibrary> l = h.library(kImageblock);
    if (!l) { P("probe imageblocks: compile=FAIL (%s)\n", h.err.c_str()); return; }
    id<MTLRenderPipelineState> pc = h.render(l, "fIbClear", MTLPixelFormatInvalid);
    std::string e1 = h.err;
    id<MTLRenderPipelineState> pa = h.render(l, "fIbAcc", MTLPixelFormatInvalid);
    std::string e2 = h.err;
    id<MTLRenderPipelineState> pr = h.render(l, "fIbRead", MTLPixelFormatInvalid);
    std::string e3 = h.err;
    id<MTLRenderPipelineState> pt = h.tile(l, "tIbRead");
    std::string e4 = h.err;
    if (!pc || !pa || !pr) { P("probe imageblocks: compile=FAIL (clear: %s | accumulate: %s | read: %s)\n", e1.c_str(), e2.c_str(), e3.c_str()); return; }
    const uint32_t W = 32, K = 16;
    id<MTLBuffer> b = h.buffer((2048 + W * W) * 4);
    h.begin();
    MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
    pd.renderTargetWidth = W;
    pd.renderTargetHeight = W;
    pd.defaultRasterSampleCount = 1;
    pd.imageblockSampleLength = pc.imageblockSampleLength;
    pd.tileWidth = 32;    // explicit, or the debug layer sees a 0x0 tile for dispatchThreadsPerTile
    pd.tileHeight = 32;
    id<MTL4RenderCommandEncoder> re = [h.cb renderCommandEncoderWithDescriptor:pd];
    [h.table setAddress:b.gpuAddress atIndex:0];
    [re setArgumentTable:h.table atStages:MTLRenderStageVertex | MTLRenderStageFragment | MTLRenderStageTile];
    [re setRenderPipelineState:pc];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [re setRenderPipelineState:pa];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:K];
    [re setRenderPipelineState:pr];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    if (pt) {
        [re setRenderPipelineState:pt];
        [re dispatchThreadsPerTile:MTLSizeMake(re.tileWidth, re.tileHeight, 1)];
    }
    NSUInteger tw = re.tileWidth, th = re.tileHeight;
    [re endEncoding];
    bool run = h.submit();
    uint32_t want = 0;
    for (uint32_t k = 0; k < K; ++k) want = want * 3u + k + 1u;
    const uint32_t* o = (const uint32_t*)b.contents;
    uint32_t badN = 0, badH = 0, badT = 0;
    for (uint32_t i = 0; i < W * W; ++i) {
        badN += o[i * 2] != K;
        badH += o[i * 2 + 1] != want;
        if (pt) badT += o[2048 + i] != K;
    }
    P("probe imageblocks (explicit layout, %u-byte sample, %u accumulating draws in raster order group 0): compile=ok run=%s tile=%lux%lu imageblockSampleLength=%lu "
      "count wrong=%u ordered hash wrong=%u of %u pixels (want 0: %s) | tile function reading the imageblock: %s%s\n",
      uint32_t(pc.imageblockSampleLength), K, okFail(run), (unsigned long)tw, (unsigned long)th, (unsigned long)pc.imageblockSampleLength, badN, badH, W * W,
      okFail(badN == 0 && badH == 0), pt ? "compile=ok wrong=" : "compile=FAIL ", pt ? std::to_string(badT).c_str() : ("(" + e4 + ")").c_str());
}

} // namespace

void printMetal4Manifest(id<MTLDevice> device, id<MTL4Compiler> compiler) {
    // The first round's lines, unchanged.
    MTLSamplePosition pos[4];
    [device getDefaultSamplePositions:pos count:4];
    fprintf(stderr, "[metal4][manifest] default 4x sample positions: (%.4f,%.4f) (%.4f,%.4f) (%.4f,%.4f) (%.4f,%.4f)\n", pos[0].x, pos[0].y, pos[1].x, pos[1].y, pos[2].x, pos[2].y,
            pos[3].x, pos[3].y);
    const uint64_t freq = [device queryTimestampFrequency];
    fprintf(stderr, "[metal4][manifest] Apple GPU family: apple7=%d apple8=%d apple9=%d metal4=%d; maxBufferLength=%llu; timestampFrequency=%llu Hz\n",
            [device supportsFamily:MTLGPUFamilyApple7], [device supportsFamily:MTLGPUFamilyApple8], [device supportsFamily:MTLGPUFamilyApple9],
            [device supportsFamily:MTLGPUFamilyMetal4], (unsigned long long)device.maxBufferLength, (unsigned long long)freq);

    // ---- what the device reports
    NSOperatingSystemVersion os = [NSProcessInfo processInfo].operatingSystemVersion;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const bool mac2 = [device supportsFamily:MTLGPUFamilyMac2];
#pragma clang diagnostic pop
    P("device %s architecture=%s macOS %ld.%ld.%ld families: apple7=%d apple8=%d apple9=%d apple10=%d apple11=%d metal3=%d metal4=%d mac2=%d\n", device.name.UTF8String,
      device.architecture.name.UTF8String, (long)os.majorVersion, (long)os.minorVersion, (long)os.patchVersion, [device supportsFamily:MTLGPUFamilyApple7],
      [device supportsFamily:MTLGPUFamilyApple8], [device supportsFamily:MTLGPUFamilyApple9], [device supportsFamily:MTLGPUFamilyApple10],
      [device supportsFamily:MTLGPUFamilyApple11], [device supportsFamily:MTLGPUFamilyMetal3], [device supportsFamily:MTLGPUFamilyMetal4], mac2);
    P("samples supportsTextureSampleCount: 1=%d 2=%d 4=%d 8=%d 16=%d programmableSamplePositions=%d\n", [device supportsTextureSampleCount:1], [device supportsTextureSampleCount:2],
      [device supportsTextureSampleCount:4], [device supportsTextureSampleCount:8], [device supportsTextureSampleCount:16], device.programmableSamplePositionsSupported);
    P("binding argumentBuffersSupport=tier%d maxArgumentBufferSamplerCount=%lu readWriteTextureSupport=tier%d (argument tables: 31 buffers, 128 textures, 16 samplers per stage on "
      "Apple7+, Feature Set Tables p.8)\n",
      int(device.argumentBuffersSupport) + 1, (unsigned long)device.maxArgumentBufferSamplerCount, int(device.readWriteTextureSupport));
    P("fragment ordering rasterOrderGroupsSupported=%d | shaderBarycentricCoordinates=%d pullModelInterpolation=%d\n", device.rasterOrderGroupsSupported,
      device.supportsShaderBarycentricCoordinates, device.supportsPullModelInterpolation);
    P("formats supports32BitFloatFiltering=%d supports32BitMSAA=%d queryTextureLOD=%d BCTextureCompression=%d\n", device.supports32BitFloatFiltering,
      device.supports32BitMSAA, device.supportsQueryTextureLOD, device.supportsBCTextureCompression);
    const MTLSize mt = device.maxThreadsPerThreadgroup;
    P("compute maxThreadsPerThreadgroup=%lux%lux%lu maxThreadgroupMemoryLength=%lu\n", (unsigned long)mt.width, (unsigned long)mt.height, (unsigned long)mt.depth,
      (unsigned long)device.maxThreadgroupMemoryLength);
    P("memory hasUnifiedMemory=%d recommendedMaxWorkingSetSize=%.1f GiB maxBufferLength=%.1f GiB sparseTileSizeInBytes=%lu placementSparse=%d\n", device.hasUnifiedMemory,
      device.recommendedMaxWorkingSetSize / 1073741824.0, device.maxBufferLength / 1073741824.0, (unsigned long)device.sparseTileSizeInBytes, device.supportsPlacementSparse);
    P("other functionPointers=%d (render %d) raytracing=%d (render %d) dynamicLibraries=%d renderDynamicLibraries=%d primitiveMotionBlur=%d\n", device.supportsFunctionPointers,
      device.supportsFunctionPointersFromRender, device.supportsRaytracing, device.supportsRaytracingFromRender, device.supportsDynamicLibraries,
      device.supportsRenderDynamicLibraries, device.supportsPrimitiveMotionBlur);

    // 8x multisampling: whether a texture and a pipeline at 8 samples can be created for the formats the renderer uses.
    if ([device supportsTextureSampleCount:8]) {
        std::string s;
        const struct { const char* name; MTLPixelFormat f; } fs[] = {{"rgba16float", MTLPixelFormatRGBA16Float}, {"rg16uint", MTLPixelFormatRG16Uint}, {"r8unorm", MTLPixelFormatR8Unorm},
                                                                     {"rg32float", MTLPixelFormatRG32Float},     {"r32uint", MTLPixelFormatR32Uint},  {"depth32float", MTLPixelFormatDepth32Float}};
        for (auto& f : fs) {
            MTLTextureDescriptor* td = [MTLTextureDescriptor new];
            td.textureType = MTLTextureType2DMultisample;
            td.pixelFormat = f.f;
            td.width = td.height = 64;
            td.sampleCount = 8;
            td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            td.storageMode = MTLStorageModePrivate;
            id<MTLTexture> t = [device newTextureWithDescriptor:td];
            s += std::string(" ") + f.name + "=" + (t ? "yes" : "NO");
        }
        P("8x multisampled render-target textures:%s\n", s.c_str());
    }

    // ---- run-time probes
    Harness h;
    if (!h.init(device, compiler)) { P("probe harness could not be created\n"); return; }
    uint32_t simdWidth = 0;
    probeHalf(h);
    probeSimd(h, simdWidth);
    probeSimdFragment(h);
    probeAtomic64(h);
    probeEarlyTests(h);
    probeRog(h, device.rasterOrderGroupsSupported);
    probeImageblock(h);
}

} // namespace rhi
